#include <iostream>
#include <vector>
#include <string>
#include <chrono>
#include <thread>
#include <mutex>
#include <algorithm>
#include <cmath>
#include <sstream>
#include <iomanip>
#include <random>
#include <fstream>
#include "mini_http.hpp"

struct DataPoint {
    int id;
    double x;
    double y;
    int cluster;
};

struct BenchmarkResult {
    int points_count;
    int iterations;
    int threads_used;
    double k_means_time_ms;
    double total_time_ms;
    double throughput_ops_sec;
    std::string language;
    std::vector<std::pair<double, double>> centroids;
};

// Thread-safe state for storing last result
std::mutex g_stateMutex;
BenchmarkResult g_lastResult{0, 0, 0, 0.0, 0.0, 0.0, "C++20", {}};

std::string readFileContents(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) return "";
    std::ostringstream ss;
    ss << file.rdbuf();
    return ss.str();
}

// Multi-threaded K-Means clustering algorithm
BenchmarkResult runKMeansParallel(int num_points, int k, int iterations, int num_threads) {
    if (num_threads <= 0) num_threads = std::max(1, (int)std::thread::hardware_concurrency());
    if (k <= 0) k = 3;
    if (iterations <= 0) iterations = 15;

    auto start_total = std::chrono::high_resolution_clock::now();

    // 1. Generate deterministic synthetic dataset
    std::vector<DataPoint> points(num_points);
    std::mt19937 rng(42);
    std::uniform_real_distribution<double> dist_x(0.0, 1000.0);
    std::uniform_real_distribution<double> dist_y(0.0, 1000.0);

    for (int i = 0; i < num_points; ++i) {
        points[i] = {i, dist_x(rng), dist_y(rng), 0};
    }

    // 2. Initialize Centroids
    std::vector<std::pair<double, double>> centroids(k);
    for (int i = 0; i < k; ++i) {
        centroids[i] = {points[i * (num_points / k)].x, points[i * (num_points / k)].y};
    }

    auto start_kmeans = std::chrono::high_resolution_clock::now();

    // 3. Iterative clustering with parallel assignment
    for (int iter = 0; iter < iterations; ++iter) {
        // Parallel assignment phase
        int chunk_size = (num_points + num_threads - 1) / num_threads;
        std::vector<std::thread> workers;

        for (int t = 0; t < num_threads; ++t) {
            int start_idx = t * chunk_size;
            int end_idx = std::min(num_points, start_idx + chunk_size);
            if (start_idx >= end_idx) continue;

            workers.emplace_back([&points, &centroids, start_idx, end_idx, k]() {
                for (int i = start_idx; i < end_idx; ++i) {
                    double best_dist = 1e18;
                    int best_cluster = 0;
                    for (int c = 0; c < k; ++c) {
                        double dx = points[i].x - centroids[c].first;
                        double dy = points[i].y - centroids[c].second;
                        double dist = dx * dx + dy * dy;
                        if (dist < best_dist) {
                            best_dist = dist;
                            best_cluster = c;
                        }
                    }
                    points[i].cluster = best_cluster;
                }
            });
        }

        for (auto& w : workers) {
            if (w.joinable()) w.join();
        }

        // Update centroids phase
        std::vector<double> sum_x(k, 0.0);
        std::vector<double> sum_y(k, 0.0);
        std::vector<int> counts(k, 0);

        for (int i = 0; i < num_points; ++i) {
            int c = points[i].cluster;
            sum_x[c] += points[i].x;
            sum_y[c] += points[i].y;
            counts[c]++;
        }

        for (int c = 0; c < k; ++c) {
            if (counts[c] > 0) {
                centroids[c].first = sum_x[c] / counts[c];
                centroids[c].second = sum_y[c] / counts[c];
            }
        }
    }

    auto end_kmeans = std::chrono::high_resolution_clock::now();
    auto end_total = std::chrono::high_resolution_clock::now();

    double kmeans_ms = std::chrono::duration<double, std::milli>(end_kmeans - start_kmeans).count();
    double total_ms = std::chrono::duration<double, std::milli>(end_total - start_total).count();
    double ops_sec = (double(num_points) * iterations * k) / (kmeans_ms / 1000.0);

    return BenchmarkResult{
        num_points,
        iterations,
        num_threads,
        kmeans_ms,
        total_ms,
        ops_sec,
        "C++20 (GCC/MinGW)",
        centroids
    };
}

// Simple JSON helper
std::string toJson(const BenchmarkResult& res) {
    std::ostringstream ss;
    ss << std::fixed << std::setprecision(3);
    ss << "{\n";
    ss << "  \"language\": \"" << res.language << "\",\n";
    ss << "  \"points_count\": " << res.points_count << ",\n";
    ss << "  \"iterations\": " << res.iterations << ",\n";
    ss << "  \"threads_used\": " << res.threads_used << ",\n";
    ss << "  \"k_means_time_ms\": " << res.k_means_time_ms << ",\n";
    ss << "  \"total_time_ms\": " << res.total_time_ms << ",\n";
    ss << "  \"throughput_ops_sec\": " << res.throughput_ops_sec << ",\n";
    ss << "  \"centroids\": [\n";
    for (size_t i = 0; i < res.centroids.size(); ++i) {
        ss << "    {\"x\": " << res.centroids[i].first << ", \"y\": " << res.centroids[i].second << "}";
        if (i + 1 < res.centroids.size()) ss << ",";
        ss << "\n";
    }
    ss << "  ]\n";
    ss << "}";
    return ss.str();
}

int extractIntParam(const std::string& query, const std::string& key, int defaultVal) {
    size_t pos = query.find(key + "=");
    if (pos == std::string::npos) return defaultVal;
    pos += key.length() + 1;
    size_t end = query.find('&', pos);
    std::string valStr = (end == std::string::npos) ? query.substr(pos) : query.substr(pos, end - pos);
    try {
        return std::stoi(valStr);
    } catch (...) {
        return defaultVal;
    }
}

void httpHandler(const HttpRequest& req, std::string& status, std::string& contentType, std::string& body) {
    std::cout << "[C++ Engine] " << req.method << " " << req.path << std::endl;

    // Serve Frontend on root or /index.html
    if (req.path == "/" || req.path == "/index.html") {
        std::string html = readFileContents("C:\\Users\\makxim\\Desktop\\cpp_rust\\frontend\\index.html");
        if (html.empty()) {
            html = readFileContents("..\\frontend\\index.html");
        }
        if (!html.empty()) {
            status = "200 OK";
            contentType = "text/html; charset=utf-8";
            body = html;
            return;
        }
    }

    if (req.path == "/api/status") {
        status = "200 OK";
        contentType = "application/json";
        body = "{\"status\": \"online\", \"engine\": \"C++20 High-Performance Compute Server\"}";
        return;
    }

    if (req.path.rfind("/api/run", 0) == 0) {
        int points = extractIntParam(req.path, "points", 200000);
        int clusters = extractIntParam(req.path, "clusters", 5);
        int iters = extractIntParam(req.path, "iters", 15);
        int threads = extractIntParam(req.path, "threads", std::thread::hardware_concurrency());

        BenchmarkResult res = runKMeansParallel(points, clusters, iters, threads);

        {
            std::lock_guard<std::mutex> lock(g_stateMutex);
            g_lastResult = res;
        }

        status = "200 OK";
        contentType = "application/json";
        body = toJson(res);
        return;
    }

    if (req.path == "/api/last") {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        status = "200 OK";
        contentType = "application/json";
        body = toJson(g_lastResult);
        return;
    }

    status = "404 Not Found";
    contentType = "application/json";
    body = "{\"error\": \"Route not found\"}";
}

int main() {
    int port = 8081;
    std::cout << "=============================================\n";
    std::cout << "  C++ High-Performance Clustering Server     \n";
    std::cout << "  Listening on http://localhost:" << port << "\n";
    std::cout << "  Frontend available at http://localhost:" << port << "\n";
    std::cout << "=============================================\n";

    MiniHttpServer server(port, httpHandler);
    server.run();

    return 0;
}
