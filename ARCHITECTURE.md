# Полная системная архитектура: C++ Engine vs Rust Engine

Данный документ описывает внутреннее устройство, потоковые модели, управление памятью и сетевой стек обоих приложений.

---

## 1. Общая топология системы

```mermaid
flowchart TD
    subgraph Client ["Клиентский уровень (Web Frontend)"]
        UI["Интерактивный дашборд (HTML5 Canvas + Vanilla JS)"]
        Control["Панель управления (Точки, Кластеры, Потоки)"]
    end

    subgraph Transport ["Транспортный уровень (HTTP / REST API)"]
        HTTP_CPP["REST API: http://localhost:8081"]
        HTTP_RUST["REST API: http://localhost:8082"]
    end

    subgraph CPPEngine ["C++20 High-Performance Compute Engine"]
        WinSock["WinSock2 Non-blocking Socket Listener"]
        MemCPP["Ручное выделение: std::vector<DataPoint> в куче"]
        ThreadsCPP["std::thread Worker Pool (ручное разделение чанков)"]
        KMeansCPP["K-Means Core: сырые указатели & ручная редукция"]
        StateCPP["std::mutex + g_lastResult"]
    end

    subgraph RustEngine ["Rust High-Performance Safe Engine"]
        TcpRust["std::net::TcpListener (Thread-per-connection)"]
        MemRust["RAII & Safe Vec<Point> (Zero-cost Ownership)"]
        Rayon["Rayon Work-Stealing ThreadPool (par_iter_mut)"]
        KMeansRust["K-Means Core: Data-race free reduction (fold/reduce)"]
        StateRust["Arc<Mutex<Option<BenchmarkResult>>>"]
    end

    UI -->|Параллельные HTTP запросы /api/run| HTTP_CPP
    UI -->|Параллельные HTTP запросы /api/run| HTTP_RUST

    HTTP_CPP --> WinSock --> MemCPP --> ThreadsCPP --> KMeansCPP --> StateCPP
    HTTP_RUST --> TcpRust --> MemRust --> Rayon --> KMeansRust --> StateRust
```

---

## 2. Архитектурное сравнение компонентов

### А. Модель многопоточности и параллелизма

```mermaid
sequenceDiagram
    autonumber
    actor User as Frontend
    participant Rust as Rust Engine (Rayon)
    participant CPP as C++ Engine (std::thread)

    Note over User, CPP: Старт одновременного бенчмарка (300,000 точек, 15 итераций)
    User->>Rust: GET /api/run?points=300000
    User->>CPP: GET /api/run?points=300000

    rect rgb(30, 45, 60)
        Note over CPP: C++: Ручной расчет индексов (start/end)<br/>Создание N std::thread на каждый шаг<br/>Синхронизация через thread.join()<br/>Риск Data Race при записи в общие центроиды
        CPP->>CPP: Ручная агрегация сумм (sum_x, sum_y)
    end

    rect rgb(50, 30, 20)
        Note over Rust: Rust: Work-Stealing пул потоков Rayon<br/>par_iter_mut() с гарантией отсутствия гонок<br/>Параллельная редукция .fold().reduce()<br/>Компилятор гарантирует Send + Sync
        Rust->>Rust: Безблокировочная безопасная редукция
    end

    CPP-->>User: JSON Response (время, ops/sec, центроиды)
    Rust-->>User: JSON Response (время, ops/sec, центроиды)
    User->>User: Отрисовка на Canvas и сравнительный анализ
```

---

## 3. Сравнительная матрица архитектурных слоёв

| Архитектурный слой | C++20 Реализация | Rust 2021 Реализация | Почему подход Rust превосходит C++ |
| :--- | :--- | :--- | :--- |
| **Сетевой ввод-вывод (I/O)** | Низкоуровневый `WinSock2` API, ручные структуры `sockaddr_in`, `WSAStartup`/`WSACleanup` | Идиоматичный `std::net::TcpListener`, RAII сокеты, автоматическое закрытие дескрипторов | В Rust сокет освобождается детерминированно при выходе из области видимости. В C++ забытый `closesocket()` приводит к утечке дескрипторов ОС. |
| **Память и данные** | `std::vector<DataPoint>` с сырыми указателями на буфер | `Vec<Point>` со строгим контролем владения (`Ownership`) | В C++ случайный доступ по невалидному индексу `p[i]` не проверяется в релизе и приводит к UB / Segfault. В Rust итераторы проверяют границы или оптимизируются с доказательством валидности. |
| **Пул потоков** | Ручной чанкинг и порождение `std::thread` на каждую фазу, ручной `join()` | `Rayon Work-Stealing Pool`, автоматически адаптирующий нагрузку между ядрами процессора | Rayon перераспределяет задачи динамически (work stealing), исключая простаивание ядер. В C++ ручное деление чанков часто приводит к неравномерной загрузке ядер. |
| **Редукция данных (Aggregation)** | Векторы `sum_x`, `sum_y`, `counts` заполняются вручную, риск пропущенных локов | Функциональная редукция через `fold()` и `reduce()` без разделяемой изменяемой памяти | В Rust изменяемое разделяемое состояние (`shared mutable state`) отвергается компилятором. Гонки данных невозможны. |
| **Сериализация JSON** | Ручная конкатенация строк через `std::ostringstream` | Строго типизированная сериализация на базе процедурных макросов `serde` / `serde_json` | Исключены ошибки форматирования JSON, опечатки в ключах и утечки памяти строк. |
| **Управление зависимостями** | Прямая линковка системных библиотек (`-lws2_32`), чувствительность к версии заголовочных файлов MinGW | Декларативный `Cargo.toml` с `crates.io`, фиксированный `Cargo.lock` | В Rust сборка воспроизводима на любой машине одной командой `cargo build`. В C++ требуется совпадение тулчейнов, системных include-путей и ABI компилятора. |
