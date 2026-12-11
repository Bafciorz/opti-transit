#include "opti/graph_builder.hpp"
#include "opti/http_server.hpp"
#include "opti/router.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <cassert>
#include <cstring>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace opti::routing;

namespace {

struct HttpClientReply {
    int status_code = 0;
    std::string headers;
    std::string body;
};

HttpClientReply send_http_request(
    uint16_t port,
    const std::string& method,
    const std::string& target
) {
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        throw std::runtime_error("client socket() failed");
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    ::inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        ::close(fd);
        throw std::runtime_error("client connect() failed");
    }

    const std::string req = method + " " + target + " HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n";
    size_t sent = 0;
    while (sent < req.size()) {
        const ssize_t n = ::send(fd, req.data() + sent, req.size() - sent, 0);
        if (n <= 0) {
            ::close(fd);
            throw std::runtime_error("client send() failed");
        }
        sent += static_cast<size_t>(n);
    }

    std::string raw;
    char buf[4096];
    while (true) {
        const ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
        if (n <= 0) {
            break;
        }
        raw.append(buf, static_cast<size_t>(n));
    }
    ::close(fd);

    const size_t sep = raw.find("\r\n\r\n");
    assert(sep != std::string::npos);

    HttpClientReply reply;
    reply.headers = raw.substr(0, sep);
    reply.body = raw.substr(sep + 4);

    const size_t sp1 = reply.headers.find(' ');
    assert(sp1 != std::string::npos);
    reply.status_code = std::stoi(reply.headers.substr(sp1 + 1, 3));
    return reply;
}

std::shared_ptr<const TransitGraph> build_test_graph(uint64_t version) {
    GtfsDataset ds;
    ds.stops = {
        {"701308",   52.2300, 21.0100, "Centrum", "08", "", "Warszawa"},
        {"7013M:P1", 52.2302, 21.0103, "Metro Centrum", "P1", "7013M", "Warszawa"},
        {"701406",   52.2355, 21.0085, "Metro Świętokrzyska", "06", "", "Warszawa"},
        {"7014M:P2", 52.2356, 21.0087, "Świętokrzyska", "P2", "7014M", ""},
        {"1003M:P2", 52.2543, 21.0350, "Dworzec Wileński", "P2", "1003M", ""},
        {"100301",   52.2545, 21.0352, "Dw. Wileński", "01", "", "Warszawa"},
        {"999901",   52.3500, 21.2500, "Odlegly Brzeg", "01", "", "Warszawa"},
    };
    ds.routes = {
        {"18", "18", 0},
        {"M2", "M2", 1},
        {"160", "160", 3},
    };
    ds.trips = {
        {"T18", "18", "WK", 0, "Żerań FSO"},
        {"M2:PtM2n:BRO", "M2", "WK", 0, "Bródno"},
        {"T160", "160", "WK", 0, "Dw. Wileński"},
    };
    ds.stop_times = {
        {"T18", 1, "701308", "08:30:00", "08:30:00", 0, 0},
        {"T18", 2, "701406", "08:32:00", "08:32:00", 0, 0},
        {"M2:PtM2n:BRO", 1, "7014M:P2", "00:00:00", "00:00:00", 0, 0},
        {"M2:PtM2n:BRO", 2, "1003M:P2", "00:08:00", "00:08:00", 0, 0},
        {"T160", 1, "701308", "08:31:00", "08:31:00", 0, 0},
        {"T160", 2, "100301", "08:50:00", "08:50:00", 0, 0},
    };
    ds.frequencies = {
        {"M2:PtM2n:BRO", "08:00:00", "12:00:00", 180, 0},
    };
    ds.calendar_dates = {{"WK", "2026-12-09", 1}};

    return std::make_shared<TransitGraph>(
        GraphBuilder::build(ds, GraphBuildOptions{.version = version})
    );
}

void test_http_server_contract_and_concurrency() {
    GraphStore store("Graph is still loading");
    std::atomic<bool> fail_next_reload{false};

    HttpServerOptions opts;
    opts.bind_address = "127.0.0.1";
    opts.port = 0; // efemeryczny wolny port
    opts.worker_threads = 6;
    opts.reload_cb = [&]() -> ReloadResult {
        if (fail_next_reload.load()) {
            return ReloadResult{.ok = false, .message = "Simulated DB failure"};
        }
        auto g2 = build_test_graph(store.current_version() + 1);
        store.set_ready(g2);
        return ReloadResult{
            .ok = true,
            .message = "Reloaded",
            .stops = g2->num_stops,
            .groups = g2->num_stop_groups,
            .connections = static_cast<uint32_t>(g2->connections.size()),
            .version = g2->version
        };
    };

    RoutingHttpServer server(store, std::move(opts));
    server.start_background();
    const uint16_t port = server.bound_port();
    assert(port > 0);

    // 1. Gdy graf jeszcze sie laduje -> 503
    {
        const auto h = send_http_request(port, "GET", "/health");
        assert(h.status_code == 503);
        assert(h.headers.find("Content-Type: application/json; charset=utf-8") != std::string::npos);
        assert(h.body.find("\"status\": \"DOWN\"") != std::string::npos);

        const auto r = send_http_request(port, "GET", "/route?from=Centrum&to=Dw.%20Wile%C5%84ski");
        assert(r.status_code == 503);
        assert(r.body.find("\"error_code\": \"ROUTING_ENGINE_UNAVAILABLE\"") != std::string::npos);
    }

    // 2. Zaladowanie grafu -> /health 200 OK
    store.set_ready(build_test_graph(1));
    {
        const auto h = send_http_request(port, "GET", "/health");
        assert(h.status_code == 200);
        assert(h.body.find("\"status\": \"ok\"") != std::string::npos);

        const auto hh = send_http_request(port, "HEAD", "/health");
        assert(hh.status_code == 200);
        assert(hh.body.empty());
    }

    // 3. Poprawne zapytanie /route z URL-encoded UTF-8 i parametrami Spring Boota
    {
        const auto r = send_http_request(
            port,
            "GET",
            "/route?from=Centrum&to=Dw.%20Wile%C5%84ski&date=2026-12-09&time=08:30"
            "&max_transfers=3&min_transfer_sec=0&max_walk_sec=1200&max_results=4&expand_stop_groups=true"
        );
        assert(r.status_code == 200);
        assert(r.body.find("\"ok\": true") != std::string::npos);
        assert(r.body.find("\"origin_label\": \"Centrum\"") != std::string::npos);
        assert(r.body.find("\"destination_label\": \"Dw. Wileński\"") != std::string::npos);
        assert(r.body.find("\"trip_id\": \"M2:PtM2n:BRO\"") != std::string::npos);
        assert(r.body.find("M2:PtM2n:BRO@") == std::string::npos);
    }

    // 4. Wykluczenie metra i kolei -> znajduje bezposredni autobus 160
    {
        const auto r = send_http_request(
            port,
            "GET",
            "/route?from=Centrum&to=Dw.%20Wile%C5%84ski&date=2026-12-09&time=08:30&exclude=rail,metro"
        );
        assert(r.status_code == 200);
        assert(r.body.find("\"route_short_name\": \"160\"") != std::string::npos);
        assert(r.body.find("\"mode\": \"METRO\"") == std::string::npos);
    }

    // 5. STOP_NOT_FOUND (404 + suggestions)
    {
        const auto r = send_http_request(port, "GET", "/route?from=Centrmm&to=Dw.%20Wile%C5%84ski");
        assert(r.status_code == 404);
        assert(r.body.find("\"ok\": false") != std::string::npos);
        assert(r.body.find("\"error_code\": \"STOP_NOT_FOUND\"") != std::string::npos);
        assert(r.body.find("\"suggestions\": [") != std::string::npos);
        assert(r.body.find("Centrum") != std::string::npos);
    }

    // 6. ROUTE_NOT_FOUND (404)
    {
        const auto r = send_http_request(
            port,
            "GET",
            "/route?from=Centrum&to=Odlegly%20Brzeg&date=2026-12-09&time=08:30"
        );
        assert(r.status_code == 404);
        assert(r.body.find("\"ok\": false") != std::string::npos);
        assert(r.body.find("\"error_code\": \"ROUTE_NOT_FOUND\"") != std::string::npos);
    }

    // 7. Walidacja blednych parametrow (400)
    {
        const auto r_mode = send_http_request(port, "GET", "/route?from=Centrum&to=Dw.%20Wile%C5%84ski&exclude=ferry");
        assert(r_mode.status_code == 400);
        assert(r_mode.body.find("\"error_code\": \"UNSUPPORTED_TRANSPORT_MODE\"") != std::string::npos);

        const auto r_miss = send_http_request(port, "GET", "/route?to=Centrum");
        assert(r_miss.status_code == 400);
        assert(r_miss.body.find("\"error_code\": \"INVALID_ROUTING_PARAMETER\"") != std::string::npos);

        const auto r_date = send_http_request(port, "GET", "/route?from=Centrum&to=Dw.%20Wile%C5%84ski&date=2026-99-99");
        assert(r_date.status_code == 400);
        assert(r_date.body.find("\"error_code\": \"INVALID_ROUTING_PARAMETER\"") != std::string::npos);

        const auto r_time = send_http_request(port, "GET", "/route?from=Centrum&to=Dw.%20Wile%C5%84ski&time=ab:cd");
        assert(r_time.status_code == 400);
        assert(r_time.body.find("\"error_code\": \"INVALID_ROUTING_PARAMETER\"") != std::string::npos);

        const auto r_tr = send_http_request(port, "GET", "/route?from=Centrum&to=Dw.%20Wile%C5%84ski&max_transfers=99");
        assert(r_tr.status_code == 400);

        const auto r_grp = send_http_request(port, "GET", "/route?from=Centrum&to=Dw.%20Wile%C5%84ski&expand_stop_groups=maybe");
        assert(r_grp.status_code == 400);
    }

    // 8. /stops/search i POST /reload
    {
        const auto s = send_http_request(port, "GET", "/stops/search?query=wile%C5%84ski&limit=5");
        assert(s.status_code == 200);
        assert(s.body.find("\"Dw. Wileński\"") != std::string::npos);

        const auto rl_ok = send_http_request(port, "POST", "/reload");
        assert(rl_ok.status_code == 200);
        assert(rl_ok.body.find("\"version\": 2") != std::string::npos);
        assert(store.current_version() == 2);

        fail_next_reload.store(true);
        const auto rl_fail = send_http_request(port, "POST", "/reload");
        assert(rl_fail.status_code == 500);
        // Stary graf musi pozostac aktywny
        assert(store.current_version() == 2);
        const auto h = send_http_request(port, "GET", "/health");
        assert(h.status_code == 200);
    }

    // 9. Test rownolegly (16 watkow x 6 zapytan naraz)
    {
        std::vector<std::thread> clients;
        clients.reserve(16);
        for (int t = 0; t < 16; ++t) {
            clients.emplace_back([&, t]() {
                for (int k = 0; k < 6; ++k) {
                    const std::string q = (t % 2 == 0)
                        ? "/route?from=Centrum&to=Dw.%20Wile%C5%84ski&date=2026-12-09&time=08:30"
                        : "/route?from=Centrum&to=Dw.%20Wile%C5%84ski&date=2026-12-09&time=08:30&exclude=rail,metro";
                    const auto r = send_http_request(port, "GET", q);
                    assert(r.status_code == 200);
                    assert(r.body.find("\"ok\": true") != std::string::npos);
                }
            });
        }
        for (auto& c : clients) {
            c.join();
        }
    }

    server.stop();
}

} // namespace

int main() {
    test_http_server_contract_and_concurrency();
    std::cout << "All HTTP server tests passed (including 16-thread concurrency check)!\n";
    return 0;
}
