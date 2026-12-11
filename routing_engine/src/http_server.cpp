#include "opti/http_server.hpp"
#include "opti/graph_builder.hpp"
#include "opti/router.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace opti::routing {

namespace {

std::string json_escape_http(std::string_view input) {
    std::string out;
    out.reserve(input.size() + 8);
    for (char ch : input) {
        switch (ch) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(ch) < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned char>(ch));
                    out += buf;
                } else {
                    out.push_back(ch);
                }
                break;
        }
    }
    return out;
}

std::string trim_ascii(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) {
        s.remove_prefix(1);
    }
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) {
        s.remove_suffix(1);
    }
    return std::string(s);
}

std::string to_lower_ascii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char ch : s) {
        out.push_back(static_cast<char>(std::tolower(ch)));
    }
    return out;
}

int hex_val(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

std::string url_decode_query(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '+') {
            out.push_back(' ');
        } else if (s[i] == '%' && i + 2 < s.size()) {
            const int hi = hex_val(s[i + 1]);
            const int lo = hex_val(s[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>((hi << 4) | lo));
                i += 2;
                continue;
            }
            out.push_back(s[i]);
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

using QueryParams = std::vector<std::pair<std::string, std::string>>;

QueryParams parse_query_string(std::string_view raw_query) {
    QueryParams params;
    size_t pos = 0;
    while (pos < raw_query.size()) {
        const size_t amp = raw_query.find('&', pos);
        const std::string_view pair = (amp == std::string_view::npos)
            ? raw_query.substr(pos)
            : raw_query.substr(pos, amp - pos);

        if (!pair.empty()) {
            const size_t eq = pair.find('=');
            if (eq == std::string_view::npos) {
                params.emplace_back(url_decode_query(pair), "");
            } else {
                params.emplace_back(
                    url_decode_query(pair.substr(0, eq)),
                    url_decode_query(pair.substr(eq + 1))
                );
            }
        }
        if (amp == std::string_view::npos) {
            break;
        }
        pos = amp + 1;
    }
    return params;
}

const std::string* find_last_param(const QueryParams& params, std::string_view name) {
    for (auto it = params.rbegin(); it != params.rend(); ++it) {
        if (it->first == name) {
            return &it->second;
        }
    }
    return nullptr;
}

bool parse_strict_int_range(const std::string& raw, int min_v, int max_v, int* out) {
    if (raw.empty()) {
        return false;
    }
    try {
        size_t idx = 0;
        const long long val = std::stoll(raw, &idx, 10);
        if (idx != raw.size() || val < min_v || val > max_v) {
            return false;
        }
        *out = static_cast<int>(val);
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

bool is_valid_iso_date(const std::string& date_str) {
    if (date_str.size() != 10 || date_str[4] != '-' || date_str[7] != '-') {
        return false;
    }
    for (size_t i = 0; i < date_str.size(); ++i) {
        if (i == 4 || i == 7) {
            continue;
        }
        if (!std::isdigit(static_cast<unsigned char>(date_str[i]))) {
            return false;
        }
    }
    int y = 0;
    int m = 0;
    int d = 0;
    if (std::sscanf(date_str.c_str(), "%4d-%2d-%2d", &y, &m, &d) != 3) {
        return false;
    }
    const std::chrono::year_month_day ymd{
        std::chrono::year{y},
        std::chrono::month{static_cast<unsigned>(m)},
        std::chrono::day{static_cast<unsigned>(d)}
    };
    return ymd.ok();
}

bool parse_strict_time_sec(const std::string& t_str, int32_t* out_sec) {
    int h = 0;
    int m = 0;
    int s = 0;
    if (t_str.size() == 5) {
        if (t_str[2] != ':' ||
            !std::isdigit(static_cast<unsigned char>(t_str[0])) ||
            !std::isdigit(static_cast<unsigned char>(t_str[1])) ||
            !std::isdigit(static_cast<unsigned char>(t_str[3])) ||
            !std::isdigit(static_cast<unsigned char>(t_str[4]))) {
            return false;
        }
        h = (t_str[0] - '0') * 10 + (t_str[1] - '0');
        m = (t_str[3] - '0') * 10 + (t_str[4] - '0');
    } else if (t_str.size() == 8) {
        if (t_str[2] != ':' || t_str[5] != ':') {
            return false;
        }
        for (size_t idx : {size_t{0}, size_t{1}, size_t{3}, size_t{4}, size_t{6}, size_t{7}}) {
            if (!std::isdigit(static_cast<unsigned char>(t_str[idx]))) {
                return false;
            }
        }
        h = (t_str[0] - '0') * 10 + (t_str[1] - '0');
        m = (t_str[3] - '0') * 10 + (t_str[4] - '0');
        s = (t_str[6] - '0') * 10 + (t_str[7] - '0');
    } else {
        return false;
    }

    if (h < 0 || h > 47 || m < 0 || m >= 60 || s < 0 || s >= 60) {
        return false;
    }
    *out_sec = static_cast<int32_t>(h * 3600 + m * 60 + s);
    return true;
}

std::string build_error_json(
    std::string_view error_code,
    std::string_view error_message,
    const std::vector<std::string>& suggestions = {}
) {
    std::ostringstream oss;
    oss << "{\n"
        << "  \"ok\": false,\n";
    if (!error_code.empty()) {
        oss << "  \"error_code\": \"" << json_escape_http(error_code) << "\",\n";
    }
    oss << "  \"error_message\": \"" << json_escape_http(error_message) << "\"";
    if (!suggestions.empty()) {
        oss << ",\n  \"suggestions\": [";
        for (size_t i = 0; i < suggestions.size(); ++i) {
            if (i > 0) {
                oss << ", ";
            }
            oss << "\"" << json_escape_http(suggestions[i]) << "\"";
        }
        oss << "]";
    }
    oss << "\n}\n";
    return oss.str();
}

bool send_all(int fd, const char* data, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        int flags = 0;
#ifdef MSG_NOSIGNAL
        flags = MSG_NOSIGNAL;
#endif
        const ssize_t n = ::send(fd, data + sent, len - sent, flags);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (n == 0) {
            return false;
        }
        sent += static_cast<size_t>(n);
    }
    return true;
}

void ignore_sigpipe_once() {
    static const bool ignored = []() {
        std::signal(SIGPIPE, SIG_IGN);
        return true;
    }();
    (void)ignored;
}

} // namespace

GraphStore::GraphStore(std::string initial_details)
    : status_details_(std::move(initial_details)) {}

void GraphStore::set_ready(std::shared_ptr<const TransitGraph> graph) {
    std::unique_lock<std::shared_mutex> lock(mutex_);
    graph_ = std::move(graph);
    status_details_.clear();
}

void GraphStore::set_loading(std::string details) {
    std::unique_lock<std::shared_mutex> lock(mutex_);
    status_details_ = std::move(details);
}

std::pair<std::shared_ptr<const TransitGraph>, std::string> GraphStore::snapshot() const {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    return {graph_, status_details_};
}

uint64_t GraphStore::current_version() const {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    return graph_ ? graph_->version : 0ULL;
}

RoutingHttpServer::RoutingHttpServer(GraphStore& store, HttpServerOptions options)
    : store_(store), options_(std::move(options)) {
    if (options_.worker_threads == 0) {
        const unsigned hw = std::thread::hardware_concurrency();
        const size_t clamped = std::clamp<size_t>(hw == 0 ? 4 : hw, 4, 16);
        options_.worker_threads = clamped;
    }
    if (options_.max_queue_size < 16) {
        options_.max_queue_size = 16;
    }
}

RoutingHttpServer::~RoutingHttpServer() {
    stop();
}

void RoutingHttpServer::start() {
    ignore_sigpipe_once();

    std::lock_guard<std::mutex> lock(lifecycle_mutex_);
    if (started_.load()) {
        return;
    }

    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        throw std::runtime_error(std::string("socket() failed: ") + std::strerror(errno));
    }

    int opt = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(options_.port);
    if (options_.bind_address.empty() || options_.bind_address == "0.0.0.0") {
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
    } else if (::inet_pton(AF_INET, options_.bind_address.c_str(), &addr.sin_addr) != 1) {
        ::close(fd);
        throw std::runtime_error("Invalid bind_address: " + options_.bind_address);
    }

    if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        const std::string err = std::strerror(errno);
        ::close(fd);
        throw std::runtime_error("bind() failed on port " + std::to_string(options_.port) + ": " + err);
    }

    if (::listen(fd, options_.listen_backlog) < 0) {
        const std::string err = std::strerror(errno);
        ::close(fd);
        throw std::runtime_error("listen() failed: " + err);
    }

    sockaddr_in bound_addr{};
    socklen_t bound_len = sizeof(bound_addr);
    if (::getsockname(fd, reinterpret_cast<sockaddr*>(&bound_addr), &bound_len) == 0) {
        bound_port_ = ntohs(bound_addr.sin_port);
    } else {
        bound_port_ = options_.port;
    }

    listen_fd_ = fd;
    running_.store(true);
    started_.store(true);

    workers_.reserve(options_.worker_threads);
    for (size_t i = 0; i < options_.worker_threads; ++i) {
        workers_.emplace_back([this]() { worker_loop(); });
    }
}

void RoutingHttpServer::start_background() {
    start();
    std::lock_guard<std::mutex> lock(lifecycle_mutex_);
    if (!accept_thread_.joinable() && running_.load()) {
        accept_thread_ = std::thread([this]() { accept_loop(); });
    }
}

void RoutingHttpServer::run_blocking() {
    start();
    accept_loop();
}

void RoutingHttpServer::stop() {
    std::thread accept_to_join;
    std::vector<std::thread> workers_to_join;
    int fd_to_close = -1;

    {
        std::lock_guard<std::mutex> lock(lifecycle_mutex_);
        if (!started_.load() && listen_fd_ < 0) {
            return;
        }
        running_.store(false);
        started_.store(false);
        fd_to_close = listen_fd_;
        listen_fd_ = -1;
        accept_to_join = std::move(accept_thread_);
        workers_to_join = std::move(workers_);
    }

    if (fd_to_close >= 0) {
        ::shutdown(fd_to_close, SHUT_RDWR);
        ::close(fd_to_close);
    }
    queue_cv_.notify_all();

    if (accept_to_join.joinable()) {
        accept_to_join.join();
    }
    for (auto& w : workers_to_join) {
        if (w.joinable()) {
            w.join();
        }
    }

    std::lock_guard<std::mutex> qlock(queue_mutex_);
    while (!client_queue_.empty()) {
        ::close(client_queue_.front());
        client_queue_.pop_front();
    }
}

void RoutingHttpServer::accept_loop() {
    while (running_.load()) {
        const int lfd = listen_fd_;
        if (lfd < 0) {
            break;
        }

        pollfd pfd{};
        pfd.fd = lfd;
        pfd.events = POLLIN;
        const int pr = ::poll(&pfd, 1, 200);
        if (pr < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        if (pr == 0 || (pfd.revents & POLLIN) == 0) {
            continue;
        }

        sockaddr_in client_addr{};
        socklen_t client_len = sizeof(client_addr);
        const int client_fd = ::accept(lfd, reinterpret_cast<sockaddr*>(&client_addr), &client_len);
        if (client_fd < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
                continue;
            }
            if (!running_.load()) {
                break;
            }
            continue;
        }

        bool accepted = false;
        {
            std::lock_guard<std::mutex> qlock(queue_mutex_);
            if (running_.load() && client_queue_.size() < options_.max_queue_size) {
                client_queue_.push_back(client_fd);
                accepted = true;
            }
        }
        if (accepted) {
            queue_cv_.notify_one();
        } else {
            const std::string body = build_error_json(
                "ROUTING_ENGINE_UNAVAILABLE",
                "Server request queue is full"
            );
            std::ostringstream hdr;
            hdr << "HTTP/1.1 503 Service Unavailable\r\n"
                << "Content-Type: application/json; charset=utf-8\r\n"
                << "Content-Length: " << body.size() << "\r\n"
                << "Connection: close\r\n\r\n"
                << body;
            const std::string raw = hdr.str();
            send_all(client_fd, raw.data(), raw.size());
            ::close(client_fd);
        }
    }
}

void RoutingHttpServer::worker_loop() {
    while (true) {
        int client_fd = -1;
        {
            std::unique_lock<std::mutex> qlock(queue_mutex_);
            queue_cv_.wait(qlock, [this]() {
                return !running_.load() || !client_queue_.empty();
            });
            if (!running_.load() && client_queue_.empty()) {
                return;
            }
            client_fd = client_queue_.front();
            client_queue_.pop_front();
        }
        if (client_fd >= 0) {
            handle_client(client_fd);
        }
    }
}

void RoutingHttpServer::handle_client(int client_fd) {
    struct FdGuard {
        int fd;
        ~FdGuard() {
            if (fd >= 0) {
                ::close(fd);
            }
        }
    } guard{client_fd};

    int nodelay = 1;
    ::setsockopt(client_fd, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));

    timeval tv{};
    tv.tv_sec = std::max(1, options_.io_timeout_sec);
    tv.tv_usec = 0;
    ::setsockopt(client_fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    ::setsockopt(client_fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    constexpr size_t kMaxHeaderBytes = 32768;
    std::string req_buf;
    req_buf.reserve(2048);
    char chunk[2048];
    size_t header_end = std::string::npos;

    while (req_buf.size() < kMaxHeaderBytes) {
        const ssize_t n = ::recv(client_fd, chunk, sizeof(chunk), 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return;
        }
        if (n == 0) {
            break;
        }
        req_buf.append(chunk, static_cast<size_t>(n));
        header_end = req_buf.find("\r\n\r\n");
        if (header_end != std::string::npos) {
            break;
        }
        const size_t lf_end = req_buf.find("\n\n");
        if (lf_end != std::string::npos) {
            header_end = lf_end;
            break;
        }
    }

    HttpResponse resp;
    std::string method;

    if (header_end == std::string::npos && req_buf.size() >= kMaxHeaderBytes) {
        resp = {400, "Bad Request", build_error_json("INVALID_ROUTING_PARAMETER", "HTTP request headers too large")};
    } else if (req_buf.empty()) {
        return;
    } else {
        const size_t line_end = req_buf.find('\n');
        std::string req_line = (line_end == std::string::npos)
            ? req_buf
            : req_buf.substr(0, line_end);
        if (!req_line.empty() && req_line.back() == '\r') {
            req_line.pop_back();
        }

        std::istringstream ls(req_line);
        std::string target;
        std::string version;
        if (!(ls >> method >> target >> version)) {
            resp = {400, "Bad Request", build_error_json("INVALID_ROUTING_PARAMETER", "Malformed HTTP request line")};
        } else {
            const size_t q_pos = target.find('?');
            const std::string path = (q_pos == std::string::npos) ? target : target.substr(0, q_pos);
            const std::string raw_query = (q_pos == std::string::npos) ? "" : target.substr(q_pos + 1);
            try {
                resp = dispatch_request(method, path, raw_query);
            } catch (const std::exception& ex) {
                resp = {500, "Internal Server Error", build_error_json("", ex.what())};
            } catch (...) {
                resp = {500, "Internal Server Error", build_error_json("", "Unexpected internal error")};
            }
        }
    }

    std::ostringstream wire;
    wire << "HTTP/1.1 " << resp.status_code << " " << resp.status_text << "\r\n"
         << "Content-Type: application/json; charset=utf-8\r\n"
         << "Content-Length: " << resp.body.size() << "\r\n"
         << "Connection: close\r\n\r\n";
    if (method != "HEAD") {
        wire << resp.body;
    }
    const std::string raw_out = wire.str();
    send_all(client_fd, raw_out.data(), raw_out.size());
}

RoutingHttpServer::HttpResponse RoutingHttpServer::dispatch_request(
    const std::string& method,
    const std::string& path,
    const std::string& raw_query
) {
    const bool is_get_or_head = (method == "GET" || method == "HEAD");

    if (path == "/health") {
        if (!is_get_or_head) {
            return {405, "Method Not Allowed", build_error_json("INVALID_ROUTING_PARAMETER", "Use GET /health")};
        }
        auto [graph, details] = store_.snapshot();
        if (!graph || graph->num_stops == 0) {
            const std::string msg = details.empty() ? "Graph is still loading" : details;
            return {
                503,
                "Service Unavailable",
                std::string("{\n  \"status\": \"DOWN\",\n  \"details\": \"") + json_escape_http(msg) + "\"\n}\n"
            };
        }
        return {200, "OK", "{\n  \"status\": \"ok\"\n}\n"};
    }

    if (path == "/route") {
        if (!is_get_or_head) {
            return {405, "Method Not Allowed", build_error_json("INVALID_ROUTING_PARAMETER", "Use GET /route")};
        }
        auto [graph, details] = store_.snapshot();
        if (!graph || graph->num_stops == 0) {
            const std::string msg = details.empty() ? "Graph is still loading" : details;
            return {
                503,
                "Service Unavailable",
                build_error_json("ROUTING_ENGINE_UNAVAILABLE", msg)
            };
        }

        const QueryParams params = parse_query_string(raw_query);
        RouteQuery query;

        const std::string* from_p = find_last_param(params, "from");
        const std::string* to_p = find_last_param(params, "to");
        query.from_stop = from_p ? trim_ascii(*from_p) : "";
        query.to_stop = to_p ? trim_ascii(*to_p) : "";

        if (query.from_stop.empty()) {
            return {
                400,
                "Bad Request",
                build_error_json("INVALID_ROUTING_PARAMETER", "Missing required query parameter 'from'")
            };
        }
        if (query.to_stop.empty()) {
            return {
                400,
                "Bad Request",
                build_error_json("INVALID_ROUTING_PARAMETER", "Missing required query parameter 'to'")
            };
        }

        if (const std::string* date_p = find_last_param(params, "date")) {
            const std::string d = trim_ascii(*date_p);
            if (!d.empty()) {
                if (!is_valid_iso_date(d)) {
                    return {
                        400,
                        "Bad Request",
                        build_error_json(
                            "INVALID_ROUTING_PARAMETER",
                            "Invalid 'date' parameter (expected YYYY-MM-DD): " + d
                        )
                    };
                }
                query.date = d;
            }
        }

        if (const std::string* time_p = find_last_param(params, "time")) {
            const std::string t = trim_ascii(*time_p);
            if (!t.empty()) {
                int32_t t_sec = -1;
                if (!parse_strict_time_sec(t, &t_sec)) {
                    return {
                        400,
                        "Bad Request",
                        build_error_json(
                            "INVALID_ROUTING_PARAMETER",
                            "Invalid 'time' parameter (expected HH:MM or HH:MM:SS): " + t
                        )
                    };
                }
                query.departure_time_sec = t_sec;
            }
        }

        // Wykluczenia środków transportu (obsługuje zarówno ?exclude=rail,metro jak i powtórzone ?exclude=...)
        for (const auto& [k, v] : params) {
            if (k != "exclude") {
                continue;
            }
            std::stringstream ss(v);
            std::string item;
            while (std::getline(ss, item, ',')) {
                const std::string norm = normalize_stop_query(item);
                if (norm.empty()) {
                    continue;
                }
                if (norm == "tram") {
                    query.allowed_modes_mask &= static_cast<uint8_t>(~MODE_TRAM);
                } else if (norm == "metro") {
                    query.allowed_modes_mask &= static_cast<uint8_t>(~MODE_METRO);
                } else if (norm == "rail" || norm == "kolej" || norm == "skm") {
                    query.allowed_modes_mask &= static_cast<uint8_t>(~MODE_RAIL);
                } else if (norm == "bus" || norm == "autobus") {
                    query.allowed_modes_mask &= static_cast<uint8_t>(~MODE_BUS);
                } else {
                    return {
                        400,
                        "Bad Request",
                        build_error_json(
                            "UNSUPPORTED_TRANSPORT_MODE",
                            "Unsupported transport mode in 'exclude': " + trim_ascii(item)
                        )
                    };
                }
            }
        }

        if (const std::string* p = find_last_param(params, "max_transfers")) {
            const std::string s = trim_ascii(*p);
            if (!s.empty()) {
                int v = 0;
                if (!parse_strict_int_range(s, 0, 10, &v)) {
                    return {
                        400,
                        "Bad Request",
                        build_error_json("INVALID_ROUTING_PARAMETER", "Parameter 'max_transfers' must be in range 0..10")
                    };
                }
                query.max_transfers = static_cast<uint8_t>(v);
            }
        }

        if (const std::string* p = find_last_param(params, "min_transfer_sec")) {
            const std::string s = trim_ascii(*p);
            if (!s.empty()) {
                int v = 0;
                if (!parse_strict_int_range(s, 0, 3600, &v)) {
                    return {
                        400,
                        "Bad Request",
                        build_error_json("INVALID_ROUTING_PARAMETER", "Parameter 'min_transfer_sec' must be in range 0..3600")
                    };
                }
                query.min_transfer_sec = static_cast<uint32_t>(v);
            }
        }

        if (const std::string* p = find_last_param(params, "max_walk_sec")) {
            const std::string s = trim_ascii(*p);
            if (!s.empty()) {
                int v = 0;
                if (!parse_strict_int_range(s, 0, 7200, &v)) {
                    return {
                        400,
                        "Bad Request",
                        build_error_json("INVALID_ROUTING_PARAMETER", "Parameter 'max_walk_sec' must be in range 0..7200")
                    };
                }
                query.max_walk_sec = static_cast<uint32_t>(v);
            }
        }

        if (const std::string* p = find_last_param(params, "max_results")) {
            const std::string s = trim_ascii(*p);
            if (!s.empty()) {
                int v = 0;
                if (!parse_strict_int_range(s, 1, 25, &v)) {
                    return {
                        400,
                        "Bad Request",
                        build_error_json("INVALID_ROUTING_PARAMETER", "Parameter 'max_results' must be in range 1..25")
                    };
                }
                query.max_results = static_cast<uint32_t>(v);
            }
        }

        if (const std::string* p = find_last_param(params, "expand_stop_groups")) {
            const std::string s = to_lower_ascii(trim_ascii(*p));
            if (!s.empty()) {
                if (s == "true" || s == "1") {
                    query.expand_stop_groups = true;
                } else if (s == "false" || s == "0") {
                    query.expand_stop_groups = false;
                } else {
                    return {
                        400,
                        "Bad Request",
                        build_error_json(
                            "INVALID_ROUTING_PARAMETER",
                            "Parameter 'expand_stop_groups' must be 'true' or 'false'"
                        )
                    };
                }
            }
        }

        thread_local RouterWorkspace ws;
        const RoutingResponse resp = TransitRouter::find_routes(*graph, query, nullptr, &ws);

        if (!resp.resolved_origin.ok) {
            return {
                404,
                "Not Found",
                build_error_json(
                    "STOP_NOT_FOUND",
                    resp.error_message,
                    resp.resolved_origin.suggestions
                )
            };
        }
        if (!resp.resolved_destination.ok) {
            return {
                404,
                "Not Found",
                build_error_json(
                    "STOP_NOT_FOUND",
                    resp.error_message,
                    resp.resolved_destination.suggestions
                )
            };
        }
        if (!resp.ok) {
            return {
                400,
                "Bad Request",
                build_error_json("INVALID_ROUTING_PARAMETER", resp.error_message)
            };
        }
        if (resp.journeys.empty()) {
            return {
                404,
                "Not Found",
                build_error_json("ROUTE_NOT_FOUND", "Brak polaczen dla podanych filtrow")
            };
        }

        return {200, "OK", format_routing_response_json(*graph, query, resp)};
    }

    if (path == "/stops/search") {
        if (!is_get_or_head) {
            return {405, "Method Not Allowed", build_error_json("INVALID_ROUTING_PARAMETER", "Use GET /stops/search")};
        }
        auto [graph, details] = store_.snapshot();
        if (!graph || graph->num_stops == 0) {
            const std::string msg = details.empty() ? "Graph is still loading" : details;
            return {
                503,
                "Service Unavailable",
                build_error_json("ROUTING_ENGINE_UNAVAILABLE", msg)
            };
        }
        const QueryParams params = parse_query_string(raw_query);
        const std::string* q_p = find_last_param(params, "query");
        if (!q_p) {
            q_p = find_last_param(params, "q");
        }
        const std::string q_str = q_p ? trim_ascii(*q_p) : "";

        int limit = 15;
        if (const std::string* lim_p = find_last_param(params, "limit")) {
            const std::string s = trim_ascii(*lim_p);
            if (!s.empty() && !parse_strict_int_range(s, 1, 50, &limit)) {
                return {
                    400,
                    "Bad Request",
                    build_error_json("INVALID_ROUTING_PARAMETER", "Parameter 'limit' must be in range 1..50")
                };
            }
        }

        const auto results = TransitRouter::search_stops(*graph, q_str, static_cast<size_t>(limit));
        return {200, "OK", format_stop_search_json(q_str, results)};
    }

    if (path == "/reload") {
        if (method != "POST") {
            return {405, "Method Not Allowed", build_error_json("INVALID_ROUTING_PARAMETER", "Use POST /reload")};
        }
        if (!options_.reload_cb) {
            return {
                501,
                "Not Implemented",
                build_error_json("ROUTING_ENGINE_UNAVAILABLE", "Reload callback is not configured")
            };
        }
        std::lock_guard<std::mutex> rlock(reload_mutex_);
        const ReloadResult res = options_.reload_cb();
        if (!res.ok) {
            return {
                500,
                "Internal Server Error",
                build_error_json("ROUTING_ENGINE_UNAVAILABLE", res.message)
            };
        }
        std::ostringstream oss;
        oss << "{\n"
            << "  \"ok\": true,\n"
            << "  \"message\": \"" << json_escape_http(res.message) << "\",\n"
            << "  \"version\": " << res.version << ",\n"
            << "  \"stops\": " << res.stops << ",\n"
            << "  \"groups\": " << res.groups << ",\n"
            << "  \"connections\": " << res.connections << "\n"
            << "}\n";
        return {200, "OK", oss.str()};
    }

    return {
        404,
        "Not Found",
        build_error_json("INVALID_ROUTING_PARAMETER", "Unknown endpoint: " + path)
    };
}

} // namespace opti::routing
