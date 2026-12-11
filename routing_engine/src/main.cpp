#include "opti/graph_builder.hpp"
#include "opti/http_server.hpp"
#include "opti/pg_loader.hpp"
#include "opti/router.hpp"

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {

std::atomic<bool> g_shutdown_requested{false};

void handle_shutdown_signal(int) {
    g_shutdown_requested.store(true);
}

uint16_t resolve_http_port(uint16_t cli_port) {
    if (cli_port > 0) {
        return cli_port;
    }
    if (const char* env_port = std::getenv("PORT")) {
        try {
            size_t idx = 0;
            const std::string raw(env_port);
            const long val = std::stol(raw, &idx);
            if (!raw.empty() && idx == raw.size() && val >= 1 && val <= 65535) {
                return static_cast<uint16_t>(val);
            }
        } catch (const std::exception&) {
        }
    }
    return 8081;
}

void print_graph_stats(
    const opti::routing::TransitGraph& graph,
    const opti::routing::GraphBuildStats& stats,
    long long build_ms
) {
    using namespace opti::routing;
    const double mem_mb = static_cast<double>(
        graph.nodes.size() * sizeof(Node) +
        graph.first_edge.size() * sizeof(uint32_t) +
        graph.edges.size() * sizeof(Edge) +
        graph.transit_edges.size() * sizeof(TransitEdgeMeta) +
        graph.connections.size() * sizeof(TripConnection) +
        graph.trip_first_ref.size() * sizeof(uint32_t) +
        graph.trip_conn_indices.size() * sizeof(uint32_t)
    ) / (1024.0 * 1024.0);

    std::cout << "[opti-routing] Graf zbudowany i zwalidowany poprawnie w " << build_ms << " ms\n"
              << "  - Wierzcholki Parter: " << stats.parter_nodes
              << " (grupy przystankowe: " << graph.num_stop_groups << ")\n"
              << "  - Wierzcholki Pietra: " << stats.floor_nodes
              << " (wzorcow tras: " << graph.num_patterns << ")\n"
              << "  - Krawedzie BOARD:    " << stats.board_edges << "\n"
              << "  - Krawedzie ALIGHT:   " << stats.alight_edges << "\n"
              << "  - Krawedzie WALK:     " << stats.walk_edges << "\n"
              << "  - Krawedzie TRANSIT:  " << stats.transit_edges << "\n"
              << "  - Polaczenia (conn):  " << stats.connections << "\n"
              << "  - Kursy zaladowane:   " << stats.trips_loaded
              << " (pominiete: " << stats.trips_skipped << ")\n"
              << "  - Fizyczne odcinki:   " << stats.physical_segments << "\n"
              << "  - Szacowany RAM CSR:  " << mem_mb << " MB\n";
}

std::shared_ptr<const opti::routing::TransitGraph> load_and_build_graph(
    const opti::routing::PgConnectionConfig& cfg,
    uint64_t version,
    bool require_non_empty_stops,
    opti::routing::GraphBuildStats* stats_out,
    std::string* error_out
) {
    using namespace opti::routing;
    try {
        std::cout << "[opti-routing] Laczenie z PostgreSQL: "
                  << cfg.host << ":" << cfg.port << "/" << cfg.dbname << "\n";

        const auto t0 = std::chrono::steady_clock::now();
        PostgresGtfsLoader loader(cfg);
        GtfsDataset dataset = loader.load_dataset();
        const auto t1 = std::chrono::steady_clock::now();

        std::cout << "[opti-routing] Wczytano z DB: stops=" << dataset.stops.size()
                  << ", routes=" << dataset.routes.size()
                  << ", trips=" << dataset.trips.size()
                  << ", stop_times=" << dataset.stop_times.size()
                  << ", calendar_dates=" << dataset.calendar_dates.size()
                  << " (" << std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count() << " ms)\n";

        if (require_non_empty_stops && dataset.stops.empty()) {
            if (error_out) {
                *error_out = "Database has no stops yet (waiting for GTFS pipeline sync)";
            }
            return nullptr;
        }

        GraphBuildStats local_stats;
        GraphBuildOptions opts;
        opts.version = version;
        auto graph = std::make_shared<TransitGraph>(GraphBuilder::build(dataset, opts, &local_stats));
        const auto t2 = std::chrono::steady_clock::now();

        std::string validation_error;
        if (!graph->validate(&validation_error)) {
            if (error_out) {
                *error_out = "Graph validation failed: " + validation_error;
            }
            return nullptr;
        }

        print_graph_stats(*graph, local_stats, std::chrono::duration_cast<std::chrono::milliseconds>(t2 - t1).count());
        if (stats_out) {
            *stats_out = local_stats;
        }
        return graph;
    } catch (const std::exception& ex) {
        if (error_out) {
            *error_out = ex.what();
        }
        return nullptr;
    }
}

std::vector<std::string> split_shell_tokens(const std::string& line) {
    std::vector<std::string> tokens;
    std::string cur;
    bool in_quotes = false;
    char quote_char = '\0';

    for (size_t i = 0; i < line.size(); ++i) {
        const char ch = line[i];
        if (in_quotes) {
            if (ch == quote_char) {
                in_quotes = false;
            } else {
                cur.push_back(ch);
            }
        } else {
            if (ch == '"' || ch == '\'') {
                in_quotes = true;
                quote_char = ch;
            } else if (ch == ' ' || ch == '\t') {
                if (!cur.empty()) {
                    tokens.push_back(std::move(cur));
                    cur.clear();
                }
            } else {
                cur.push_back(ch);
            }
        }
    }
    if (!cur.empty()) {
        tokens.push_back(std::move(cur));
    }
    return tokens;
}

} // namespace

int main(int argc, char** argv) {
    using namespace opti::routing;

    const CliRouteArgs cli = parse_cli_route_args(argc, argv);
    if (cli.help_requested) {
        std::cout << cli_usage_text();
        return 0;
    }
    if (!cli.error.empty()) {
        std::cerr << "[opti-routing] Blad argumentow: " << cli.error << "\n\n"
                  << cli_usage_text();
        return 1;
    }

    try {
        const auto cfg = PgConnectionConfig::from_env();

        if (cli.serve_http) {
            std::signal(SIGINT, handle_shutdown_signal);
            std::signal(SIGTERM, handle_shutdown_signal);

            const uint16_t port = resolve_http_port(cli.http_port);
            GraphStore store("Graph is still loading");
            std::atomic<uint64_t> next_version{1};

            HttpServerOptions server_opts;
            server_opts.bind_address = "0.0.0.0";
            server_opts.port = port;
            server_opts.reload_cb = [&]() -> ReloadResult {
                GraphBuildStats stats;
                std::string err;
                const uint64_t ver = next_version.fetch_add(1);
                auto new_graph = load_and_build_graph(cfg, ver, true, &stats, &err);
                if (!new_graph) {
                    return ReloadResult{
                        .ok = false,
                        .message = err.empty() ? "Reload failed" : err
                    };
                }
                const uint32_t groups = new_graph->num_stop_groups;
                store.set_ready(new_graph);
                return ReloadResult{
                    .ok = true,
                    .message = "Graph reloaded successfully",
                    .stops = stats.parter_nodes,
                    .groups = groups,
                    .connections = stats.connections,
                    .version = ver
                };
            };

            RoutingHttpServer server(store, std::move(server_opts));
            server.start_background();
            std::cout << "[opti-routing] Serwer HTTP nasluchuje na http://0.0.0.0:" << server.bound_port()
                      << " (/health, /route, /stops/search, /reload)\n"
                      << std::flush;

            while (!g_shutdown_requested.load()) {
                GraphBuildStats stats;
                std::string err;
                const uint64_t ver = next_version.fetch_add(1);
                auto graph = load_and_build_graph(cfg, ver, true, &stats, &err);
                if (graph) {
                    store.set_ready(graph);
                    std::cout << "[opti-routing] Graf gotowy — endpoint /health zwraca 200 OK.\n" << std::flush;
                    break;
                }
                store.set_loading(err.empty() ? "Waiting for GTFS data in database" : err);
                std::cerr << "[opti-routing] Graf jeszcze niegotowy (" << err
                          << ") — ponowna proba za 5 s...\n";
                for (int tick = 0; tick < 50 && !g_shutdown_requested.load(); ++tick) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                }
            }

            while (!g_shutdown_requested.load() && server.is_running()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            std::cout << "\n[opti-routing] Zatrzymywanie serwera HTTP...\n";
            server.stop();
            return 0;
        }

        GraphBuildStats stats;
        std::string load_err;
        auto graph_ptr = load_and_build_graph(cfg, 1, false, &stats, &load_err);
        if (!graph_ptr) {
            std::cerr << "[opti-routing] BLAD ladowania lub walidacji grafu: " << load_err << "\n";
            return 2;
        }
        const TransitGraph& graph = *graph_ptr;

        RouterWorkspace ws;

        if (!cli.find_stop_query.empty()) {
            const auto found = TransitRouter::search_stops(graph, cli.find_stop_query);
            if (cli.output_json) {
                std::cout << format_stop_search_json(cli.find_stop_query, found);
            } else {
                std::cout << "\n" << format_stop_search_text(cli.find_stop_query, found);
            }
            return 0;
        }

        if (cli.run_route) {
            const RoutingResponse resp = TransitRouter::find_routes(graph, cli.query, nullptr, &ws);
            if (cli.output_json) {
                std::cout << format_routing_response_json(graph, cli.query, resp);
            } else {
                std::cout << "\n" << format_routing_response_text(graph, cli.query, resp);
            }
            return resp.ok ? 0 : 3;
        }

        if (cli.interactive) {
            std::cout << "\n[opti-routing] Tryb interaktywny. Podaj argumenty jak dla CLI "
                      << "(np. --from \"Centrum\" --to \"Dworzec Centralny\" --time 08:30),\n"
                      << "wyszukaj przystanek komenda 'search <fraza>' / 'find <fraza>' albo wpisz 'exit':\n";
            std::string line;
            while (std::cout << "\nopti> " && std::getline(std::cin, line)) {
                if (line == "exit" || line == "quit" || line == "q") {
                    break;
                }
                if (line.empty()) {
                    continue;
                }
                auto tokens = split_shell_tokens(line);
                if (tokens.empty()) {
                    continue;
                }
                if (tokens[0] == "search" || tokens[0] == "find" || tokens[0] == "stops") {
                    std::string q_str;
                    for (size_t ti = 1; ti < tokens.size(); ++ti) {
                        if (!q_str.empty()) q_str.push_back(' ');
                        q_str += tokens[ti];
                    }
                    const auto found = TransitRouter::search_stops(graph, q_str);
                    std::cout << format_stop_search_text(q_str, found);
                    continue;
                }
                std::vector<const char*> fake_argv;
                fake_argv.push_back("opti_graph_builder_cli");
                for (const auto& t : tokens) {
                    fake_argv.push_back(t.c_str());
                }
                const CliRouteArgs sub_cli = parse_cli_route_args(
                    static_cast<int>(fake_argv.size()),
                    fake_argv.data()
                );
                if (!sub_cli.error.empty()) {
                    std::cout << "Blad: " << sub_cli.error << "\n";
                    continue;
                }
                if (sub_cli.help_requested) {
                    std::cout << cli_usage_text();
                    continue;
                }
                if (!sub_cli.find_stop_query.empty()) {
                    const auto found = TransitRouter::search_stops(graph, sub_cli.find_stop_query);
                    if (sub_cli.output_json) {
                        std::cout << format_stop_search_json(sub_cli.find_stop_query, found);
                    } else {
                        std::cout << format_stop_search_text(sub_cli.find_stop_query, found);
                    }
                    continue;
                }
                if (!sub_cli.run_route) {
                    std::cout << "Podaj co najmniej --from i --to lub uzyj 'search <fraza>'.\n";
                    continue;
                }
                const RoutingResponse resp = TransitRouter::find_routes(
                    graph, sub_cli.query, nullptr, &ws
                );
                if (sub_cli.output_json) {
                    std::cout << format_routing_response_json(graph, sub_cli.query, resp);
                } else {
                    std::cout << format_routing_response_text(graph, sub_cli.query, resp);
                }
            }
        }

        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "[opti-routing] Wyjatek krytyczny: " << ex.what() << "\n";
        return 1;
    }
}
