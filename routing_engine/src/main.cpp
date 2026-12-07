#include "opti/graph_builder.hpp"
#include "opti/pg_loader.hpp"
#include "opti/router.hpp"

#include <chrono>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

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

        GraphBuildStats stats;
        TransitGraph graph = GraphBuilder::build(dataset, GraphBuildOptions{}, &stats);
        const auto t2 = std::chrono::steady_clock::now();

        std::string validation_error;
        if (!graph.validate(&validation_error)) {
            std::cerr << "[opti-routing] BLAD walidacji grafu: " << validation_error << "\n";
            return 2;
        }

        const double mem_mb = static_cast<double>(
            graph.nodes.size() * sizeof(Node) +
            graph.first_edge.size() * sizeof(uint32_t) +
            graph.edges.size() * sizeof(Edge) +
            graph.transit_edges.size() * sizeof(TransitEdgeMeta) +
            graph.connections.size() * sizeof(TripConnection) +
            graph.trip_first_ref.size() * sizeof(uint32_t) +
            graph.trip_conn_indices.size() * sizeof(uint32_t)
        ) / (1024.0 * 1024.0);

        std::cout << "[opti-routing] Graf zbudowany i zwalidowany poprawnie w "
                  << std::chrono::duration_cast<std::chrono::milliseconds>(t2 - t1).count() << " ms\n"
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
