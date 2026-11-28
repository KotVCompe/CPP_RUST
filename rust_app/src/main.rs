use std::fs;
use std::io::{Read, Write};
use std::net::{TcpListener, TcpStream};
use std::sync::{Arc, Mutex};
use std::time::Instant;

use rand::rngs::StdRng;
use rand::{Rng, SeedableRng};
use rayon::prelude::*;
use serde::{Deserialize, Serialize};

#[derive(Clone, Copy, Debug, Serialize, Deserialize)]
pub struct Point {
    pub id: usize,
    pub x: f64,
    pub y: f64,
    pub cluster: usize,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct Centroid {
    pub x: f64,
    pub y: f64,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct BenchmarkResult {
    pub language: String,
    pub points_count: usize,
    pub iterations: usize,
    pub threads_used: usize,
    pub k_means_time_ms: f64,
    pub total_time_ms: f64,
    pub throughput_ops_sec: f64,
    pub centroids: Vec<Centroid>,
}

pub fn run_kmeans_parallel(
    num_points: usize,
    k: usize,
    iterations: usize,
    threads: usize,
) -> BenchmarkResult {
    let threads = if threads == 0 {
        rayon::current_num_threads()
    } else {
        threads
    };

    let thread_pool = rayon::ThreadPoolBuilder::new()
        .num_threads(threads)
        .build()
        .unwrap_or_else(|_| rayon::ThreadPoolBuilder::new().build().unwrap());

    thread_pool.install(|| {
        let start_total = Instant::now();

        // 1. Generate synthetic dataset with deterministic RNG
        let mut rng = StdRng::seed_from_u64(42);
        let mut points: Vec<Point> = (0..num_points)
            .map(|i| Point {
                id: i,
                x: rng.gen_range(0.0..1000.0),
                y: rng.gen_range(0.0..1000.0),
                cluster: 0,
            })
            .collect();

        // 2. Initialize Centroids safely
        let mut centroids: Vec<Centroid> = (0..k)
            .map(|i| {
                let idx = (i * (num_points / k)).min(num_points - 1);
                Centroid {
                    x: points[idx].x,
                    y: points[idx].y,
                }
            })
            .collect();

        let start_kmeans = Instant::now();

        // 3. Iterative clustering with Rust Rayon data-parallelism
        for _ in 0..iterations {
            // Data-race free parallel assignment
            points.par_iter_mut().for_each(|p| {
                let mut best_dist = f64::INFINITY;
                let mut best_cluster = 0;
                for (c_idx, c) in centroids.iter().enumerate() {
                    let dx = p.x - c.x;
                    let dy = p.y - c.y;
                    let dist = dx * dx + dy * dy;
                    if dist < best_dist {
                        best_dist = dist;
                        best_cluster = c_idx;
                    }
                }
                p.cluster = best_cluster;
            });

            // Parallel reduction to compute centroid sums & counts safely
            let (sums_x, sums_y, counts) = points.par_iter().fold(
                || (vec![0.0f64; k], vec![0.0f64; k], vec![0usize; k]),
                |(mut sx, mut sy, mut sc), p| {
                    let c = p.cluster;
                    if c < k {
                        sx[c] += p.x;
                        sy[c] += p.y;
                        sc[c] += 1;
                    }
                    (sx, sy, sc)
                },
            ).reduce(
                || (vec![0.0f64; k], vec![0.0f64; k], vec![0usize; k]),
                |(mut sx1, mut sy1, mut sc1), (sx2, sy2, sc2)| {
                    for i in 0..k {
                        sx1[i] += sx2[i];
                        sy1[i] += sy2[i];
                        sc1[i] += sc2[i];
                    }
                    (sx1, sy1, sc1)
                },
            );

            // Update centroids
            for c in 0..k {
                if counts[c] > 0 {
                    centroids[c].x = sums_x[c] / counts[c] as f64;
                    centroids[c].y = sums_y[c] / counts[c] as f64;
                }
            }
        }

        let kmeans_duration = start_kmeans.elapsed();
        let total_duration = start_total.elapsed();

        let kmeans_ms = kmeans_duration.as_secs_f64() * 1000.0;
        let total_ms = total_duration.as_secs_f64() * 1000.0;
        let ops_sec = (num_points as f64 * iterations as f64 * k as f64) / (kmeans_duration.as_secs_f64());

        BenchmarkResult {
            language: "Rust 2021 (Rayon multi-threaded, Zero-Cost Concurrency)".to_string(),
            points_count: num_points,
            iterations,
            threads_used: threads,
            k_means_time_ms: (kmeans_ms * 1000.0).round() / 1000.0,
            total_time_ms: (total_ms * 1000.0).round() / 1000.0,
            throughput_ops_sec: (ops_sec * 1000.0).round() / 1000.0,
            centroids,
        }
    })
}

fn parse_query_param(query: &str, key: &str, default: usize) -> usize {
    for part in query.split('&') {
        let mut kv = part.split('=');
        if let (Some(k), Some(v)) = (kv.next(), kv.next()) {
            if k == key {
                if let Ok(parsed) = v.parse::<usize>() {
                    return parsed;
                }
            }
        }
    }
    default
}

fn load_frontend_html() -> Option<String> {
    fs::read_to_string(r"C:\Users\makxim\Desktop\cpp_rust\frontend\index.html")
        .or_else(|_| fs::read_to_string(r"..\frontend\index.html"))
        .ok()
}

fn handle_connection(mut stream: TcpStream, last_res: Arc<Mutex<Option<BenchmarkResult>>>) {
    let mut buffer = [0u8; 8192];
    if let Ok(bytes_read) = stream.read(&mut buffer) {
        if bytes_read == 0 {
            return;
        }

        let request_str = String::from_utf8_lossy(&buffer[..bytes_read]);
        let mut lines = request_str.lines();
        let first_line = lines.next().unwrap_or("");
        let mut parts = first_line.split_whitespace();
        let method = parts.next().unwrap_or("");
        let path = parts.next().unwrap_or("");

        println!("[Rust Engine] {} {}", method, path);

        if method == "OPTIONS" {
            let response = "HTTP/1.1 204 No Content\r\n\
                Access-Control-Allow-Origin: *\r\n\
                Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n\
                Access-Control-Allow-Headers: Content-Type\r\n\
                Content-Length: 0\r\n\r\n";
            let _ = stream.write_all(response.as_bytes());
            return;
        }

        // Serve Frontend on root or /index.html
        if path == "/" || path == "/index.html" {
            if let Some(html) = load_frontend_html() {
                let response = format!(
                    "HTTP/1.1 200 OK\r\n\
                    Content-Type: text/html; charset=utf-8\r\n\
                    Access-Control-Allow-Origin: *\r\n\
                    Content-Length: {}\r\n\
                    Connection: close\r\n\r\n\
                    {}",
                    html.as_bytes().len(),
                    html
                );
                let _ = stream.write_all(response.as_bytes());
                return;
            }
        }

        let (status, content_type, body) = if path == "/api/status" {
            (
                "200 OK",
                "application/json",
                r#"{"status": "online", "engine": "Rust Safe Multi-threaded Clustering Engine"}"#.to_string(),
            )
        } else if path.starts_with("/api/run") {
            let query = path.split('?').nth(1).unwrap_or("");
            let points = parse_query_param(query, "points", 200000);
            let clusters = parse_query_param(query, "clusters", 5);
            let iters = parse_query_param(query, "iters", 15);
            let threads = parse_query_param(query, "threads", rayon::current_num_threads());

            let result = run_kmeans_parallel(points, clusters, iters, threads);

            {
                let mut guard = last_res.lock().unwrap();
                *guard = Some(result.clone());
            }

            let json = serde_json::to_string_pretty(&result).unwrap_or_default();
            ("200 OK", "application/json", json)
        } else if path == "/api/last" {
            let guard = last_res.lock().unwrap();
            if let Some(ref res) = *guard {
                let json = serde_json::to_string_pretty(res).unwrap_or_default();
                ("200 OK", "application/json", json)
            } else {
                ("404 Not Found", "application/json", r#"{"error": "No benchmark has been run yet"}"#.to_string())
            }
        } else {
            ("404 Not Found", "application/json", r#"{"error": "Not Found"}"#.to_string())
        };

        let response = format!(
            "HTTP/1.1 {}\r\n\
            Content-Type: {}; charset=utf-8\r\n\
            Access-Control-Allow-Origin: *\r\n\
            Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n\
            Access-Control-Allow-Headers: Content-Type\r\n\
            Content-Length: {}\r\n\
            Connection: close\r\n\r\n\
            {}",
            status,
            content_type,
            body.as_bytes().len(),
            body
        );

        let _ = stream.write_all(response.as_bytes());
    }
}

fn main() {
    let port = 8082;
    let addr = format!("0.0.0.0:{}", port);
    let listener = TcpListener::bind(&addr).expect("Failed to bind Rust server socket");

    println!("=============================================");
    println!("  Rust High-Performance Clustering Server   ");
    println!("  Listening on http://localhost:{}", port);
    println!("  Frontend available at http://localhost:{}", port);
    println!("  Using Rayon thread pool: {} cores", rayon::current_num_threads());
    println!("=============================================");

    let last_result = Arc::new(Mutex::new(None::<BenchmarkResult>));

    for stream in listener.incoming() {
        match stream {
            Ok(stream) => {
                let last_res_clone = Arc::clone(&last_result);
                std::thread::spawn(move || {
                    handle_connection(stream, last_res_clone);
                });
            }
            Err(e) => {
                eprintln!("Connection failed: {}", e);
            }
        }
    }
}
