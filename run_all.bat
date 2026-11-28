@echo off
chcp 65001 >nul
echo ========================================================
echo     Запуск C++ vs Rust Dual High-Performance Suite
echo ========================================================
echo.

echo [1/3] Запуск C++ Engine (http://localhost:8081)...
start "C++ Engine (8081)" cmd /k "cd /d C:\Users\makxim\Desktop\cpp_rust\cpp_app && cpp_server.exe"

echo [2/3] Запуск Rust Engine (http://localhost:8082)...
start "Rust Engine (8082)" cmd /k "cd /d C:\Users\makxim\Desktop\cpp_rust\rust_app && target\release\rust_cluster_engine.exe"

timeout /t 2 /nobreak >nul

echo [3/3] Открытие фронтенда прямо через HTTP-порт сервера...
start http://localhost:8081/

echo.
echo Все сервисы успешно запущены!
echo Фронтенд открыт по адресу http://localhost:8081/ (также доступен на http://localhost:8082/)
pause
