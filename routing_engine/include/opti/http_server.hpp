#pragma once

#include "opti/graph.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace opti::routing {

// Bezpieczny wątkowo zasobnik niemutowalnego grafu z atomową podmianą snapshotu
class GraphStore {
public:
    explicit GraphStore(std::string initial_details = "Graph is still loading");

    void set_ready(std::shared_ptr<const TransitGraph> graph);
    void set_loading(std::string details);

    std::pair<std::shared_ptr<const TransitGraph>, std::string> snapshot() const;
    uint64_t current_version() const;

private:
    mutable std::shared_mutex mutex_;
    std::shared_ptr<const TransitGraph> graph_;
    std::string status_details_;
};

struct ReloadResult {
    bool ok = false;
    std::string message;
    uint32_t stops = 0;
    uint32_t groups = 0;
    uint32_t connections = 0;
    uint64_t version = 0;
};

struct HttpServerOptions {
    std::string bind_address = "0.0.0.0";
    uint16_t port = 8081;
    size_t worker_threads = 0; // 0 = automatycznie (clamp 4..16 wg rdzeni CPU)
    size_t max_queue_size = 256;
    int listen_backlog = 128;
    int io_timeout_sec = 5;
    std::function<ReloadResult()> reload_cb;
};

// Lekki wielowątkowy serwer HTTP/1.1 oparty o czyste gniazda POSIX
class RoutingHttpServer {
public:
    RoutingHttpServer(GraphStore& store, HttpServerOptions options = {});
    ~RoutingHttpServer();

    RoutingHttpServer(const RoutingHttpServer&) = delete;
    RoutingHttpServer& operator=(const RoutingHttpServer&) = delete;

    // Otwiera i binduje gniazdo nasłuchujące oraz uruchamia pulę wątków roboczych
    void start();

    // Uruchamia pętlę akceptującą w wątku w tle (wywołuje start() jeśli nie było wołane)
    void start_background();

    // Uruchamia pętlę akceptującą na bieżącym wątku aż do wywołania stop()
    void run_blocking();

    // Bezpiecznie zatrzymuje serwer i czeka na zakończenie wątków
    void stop();

    uint16_t bound_port() const noexcept { return bound_port_; }
    bool is_running() const noexcept { return running_.load(); }

private:
    struct HttpResponse {
        int status_code = 200;
        std::string status_text = "OK";
        std::string body;
    };

    void accept_loop();
    void worker_loop();
    void handle_client(int client_fd);
    HttpResponse dispatch_request(
        const std::string& method,
        const std::string& path,
        const std::string& raw_query
    );

    GraphStore& store_;
    HttpServerOptions options_;

    mutable std::mutex lifecycle_mutex_;
    std::mutex reload_mutex_;
    std::mutex queue_mutex_;
    std::condition_variable queue_cv_;
    std::deque<int> client_queue_;
    std::vector<std::thread> workers_;
    std::thread accept_thread_;

    int listen_fd_ = -1;
    uint16_t bound_port_ = 0;
    std::atomic<bool> started_{false};
    std::atomic<bool> running_{false};
};

} // namespace opti::routing
