#include "opti/graph_builder.hpp"
#include "opti/router.hpp"

#include <algorithm>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <random>
#include <sstream>
#include <string>
#include <vector>

using namespace opti::routing;

namespace {

std::string hms(uint32_t sec) {
    return format_time_hms(static_cast<int64_t>(sec));
}

// Generator syntetycznej sieci o skali Warszawy (~7 450 slupkow, ~2 200 zespolow, ~300 linii)
GtfsDataset generate_warsaw_scale_dataset(std::vector<std::string>& group_names_out) {
    GtfsDataset ds;
    std::mt19937 rng(20261204);

    // Siatka 47x47 = 2 209 zespolow przystankowych na obszarze Warszawy (~25x25 km)
    constexpr int kGrid = 47;
    constexpr double kLatMin = 52.12;
    constexpr double kLatStep = 0.22 / (kGrid - 1);
    constexpr double kLonMin = 20.88;
    constexpr double kLonStep = 0.34 / (kGrid - 1);

    ds.stops.reserve(kGrid * kGrid * 4);
    group_names_out.reserve(kGrid * kGrid);

    for (int gy = 0; gy < kGrid; ++gy) {
        for (int gx = 0; gx < kGrid; ++gx) {
            const int g_num = gy * kGrid + gx;
            const std::string g_name = "Zespol_" + std::to_string(gy) + "_" + std::to_string(gx);
            group_names_out.push_back(g_name);

            const double base_lat = kLatMin + gy * kLatStep;
            const double base_lon = kLonMin + gx * kLonStep;
            const int posts = (gx % 3 == 0 && gy % 3 == 0) ? 4 : 3;

            for (int p = 1; p <= posts; ++p) {
                std::ostringstream sid;
                sid << std::setfill('0') << std::setw(4) << (1000 + g_num) << std::setw(2) << p;
                ds.stops.push_back(StopRow{
                    .stop_id = sid.str(),
                    .stop_lat = base_lat + (p - 1) * 0.00035,
                    .stop_lon = base_lon + ((p % 2) * 0.00045),
                    .stop_name = g_name,
                    .stop_code = "0" + std::to_string(p),
                    .parent_station = (posts == 4 ? "ST_" + g_name : ""),
                    .town_name = "Warszawa"
                });
            }
        }
    }

    auto stop_id_at = [&](int gy, int gx, int post) -> std::string {
        const int g_num = gy * kGrid + gx;
        std::ostringstream sid;
        sid << std::setfill('0') << std::setw(4) << (1000 + g_num) << std::setw(2) << post;
        return sid.str();
    };

    // 2 linie metra (route_type = 1), 4 linie SKM (2), 30 linii tramwajowych (0), ~260 autobusowych (3)
    struct LineSpec {
        std::string route_id;
        int32_t route_type;
        int interval_sec;
        int seg_sec;
        std::vector<std::string> stops;
    };
    std::vector<LineSpec> lines;
    lines.reserve(300);

    // Metro M1 (pionowa), M2 (pozioma)
    {
        LineSpec m1{"M1", 1, 180, 75, {}};
        for (int gy = 2; gy < kGrid - 2; gy += 2) {
            m1.stops.push_back(stop_id_at(gy, kGrid / 2, 1));
        }
        lines.push_back(std::move(m1));

        LineSpec m2{"M2", 1, 210, 75, {}};
        for (int gx = 2; gx < kGrid - 2; gx += 2) {
            m2.stops.push_back(stop_id_at(kGrid / 2, gx, 2));
        }
        lines.push_back(std::move(m2));
    }

    // 4 linie kolei SKM
    for (int r = 0; r < 4; ++r) {
        LineSpec skm{"S" + std::to_string(r + 1), 2, 900, 95, {}};
        for (int k = 1; k < kGrid - 1; k += 3) {
            const int gy = (r < 2) ? k : (kGrid - 1 - k);
            const int gx = (r % 2 == 0) ? k : std::min(kGrid - 2, k + 6);
            skm.stops.push_back(stop_id_at(gy, gx, 1));
        }
        lines.push_back(std::move(skm));
    }

    // 30 linii tramwajowych (siatka wschod-zachod i polnoc-poludnie)
    for (int t = 0; t < 30; ++t) {
        LineSpec tram{"T" + std::to_string(t + 1), 0, 420, 90, {}};
        if (t < 15) {
            const int gy = 4 + t * 2;
            for (int gx = 3; gx < kGrid - 3; gx += 2) {
                tram.stops.push_back(stop_id_at(gy, gx, 2));
            }
        } else {
            const int gx = 4 + (t - 15) * 2;
            for (int gy = 3; gy < kGrid - 3; gy += 2) {
                tram.stops.push_back(stop_id_at(gy, gx, 2));
            }
        }
        lines.push_back(std::move(tram));
    }

    // 264 linie autobusowe (w tym wspolne gęste korytarze 1-przystankowe)
    std::uniform_int_distribution<int> len_dist(12, 26);
    std::uniform_int_distribution<int> start_dist(1, kGrid - 3);
    for (int b = 0; b < 264; ++b) {
        LineSpec bus{"B" + std::to_string(100 + b), 3, (b < 40 ? 360 : 600), 100, {}};
        int gy = start_dist(rng);
        int gx = start_dist(rng);
        const int len = len_dist(rng);
        const int dir_y = (b % 3 == 0) ? 1 : ((b % 3 == 1) ? 0 : -1);
        const int dir_x = (b % 2 == 0) ? 1 : -1;

        for (int s = 0; s < len; ++s) {
            if (gy < 0 || gy >= kGrid || gx < 0 || gx >= kGrid) {
                break;
            }
            const int post = (s % 2 == 0) ? 1 : 3;
            bus.stops.push_back(stop_id_at(gy, gx, post));
            if (s % 2 == 0) {
                gx += dir_x;
            } else {
                gy += dir_y;
            }
        }
        if (bus.stops.size() >= 4) {
            lines.push_back(std::move(bus));
        }
    }

    ds.routes.reserve(lines.size());
    size_t trip_counter = 0;
    for (const auto& line : lines) {
        ds.routes.push_back(RouteRow{line.route_id, line.route_id, line.route_type});
        // Kursy w oknie 06:00 - 11:00 w obu kierunkach
        for (int dir = 0; dir < 2; ++dir) {
            for (uint32_t start = 6 * 3600; start <= 11 * 3600; start += static_cast<uint32_t>(line.interval_sec)) {
                const std::string tid = line.route_id + "_" + std::to_string(dir) + "_" + std::to_string(++trip_counter);
                ds.trips.push_back(TripRow{tid, line.route_id, "WK", dir, line.route_id + " -> K"});
                uint32_t cur_t = start + (dir * 90);
                const size_t n = line.stops.size();
                for (size_t k = 0; k < n; ++k) {
                    const size_t s_idx = (dir == 0) ? k : (n - 1 - k);
                    ds.stop_times.push_back(StopTimeRow{
                        tid, static_cast<int32_t>(k + 1), line.stops[s_idx],
                        hms(cur_t), hms(cur_t), 0, 0
                    });
                    cur_t += static_cast<uint32_t>(line.seg_sec);
                }
            }
        }
    }
    ds.calendar_dates = {{"WK", "2026-12-04", 1}};
    return ds;
}

struct BenchSummary {
    std::string label;
    double avg_ms = 0.0;
    double p50_ms = 0.0;
    double p95_ms = 0.0;
    double max_ms = 0.0;
    double avg_states = 0.0;
    size_t found_count = 0;
};

BenchSummary run_bench_scenario(
    const TransitGraph& graph,
    const std::string& label,
    const std::vector<RouteQuery>& queries
) {
    RouterWorkspace ws;
    std::vector<double> times;
    times.reserve(queries.size());
    double total_states = 0.0;
    size_t found = 0;

    for (const auto& q : queries) {
        const RoutingResponse resp = TransitRouter::find_routes(graph, q, nullptr, &ws);
        times.push_back(resp.stats.elapsed_ms);
        total_states += static_cast<double>(resp.stats.states_settled);
        if (!resp.journeys.empty()) {
            ++found;
        }
    }

    std::sort(times.begin(), times.end());
    const double sum = std::accumulate(times.begin(), times.end(), 0.0);
    BenchSummary s;
    s.label = label;
    s.avg_ms = sum / static_cast<double>(times.size());
    s.p50_ms = times[times.size() / 2];
    s.p95_ms = times[std::min(times.size() - 1, (times.size() * 95) / 100)];
    s.max_ms = times.back();
    s.avg_states = total_states / static_cast<double>(queries.size());
    s.found_count = found;
    return s;
}

} // namespace

int main() {
    std::vector<std::string> group_names;
    const auto t0 = std::chrono::steady_clock::now();
    GtfsDataset ds = generate_warsaw_scale_dataset(group_names);
    const auto t1 = std::chrono::steady_clock::now();

    GraphBuildStats stats;
    TransitGraph graph = GraphBuilder::build(ds, GraphBuildOptions{}, &stats);
    const auto t2 = std::chrono::steady_clock::now();

    std::string err;
    if (!graph.validate(&err)) {
        std::cerr << "Validation failed: " << err << "\n";
        return 1;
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

    std::cout << "=== Benchmark skali Warszawy ===\n"
              << "Generacja danych: " << std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count() << " ms\n"
              << "Budowa grafu CSR: " << std::chrono::duration_cast<std::chrono::milliseconds>(t2 - t1).count() << " ms\n"
              << "Parter: " << stats.parter_nodes << " slupkow (" << graph.num_stop_groups << " grup)\n"
              << "Pietra: " << stats.floor_nodes << " wezlow (" << graph.num_patterns << " patternow)\n"
              << "Krawedzie WALK: " << stats.walk_edges << ", TRANSIT: " << stats.transit_edges << "\n"
              << "Polaczenia (TripConnection): " << stats.connections << "\n"
              << "Szacowany RAM CSR: " << std::fixed << std::setprecision(2) << mem_mb << " MB\n\n";

    std::mt19937 rng(99);
    std::uniform_int_distribution<size_t> g_dist(0, group_names.size() - 1);
    std::uniform_int_distribution<uint32_t> dep_dist(7 * 3600 + 1800, 9 * 3600 + 1800);

    auto make_queries = [&](size_t count, int min_dist_m, int max_dist_m, uint8_t modes, uint8_t max_tr, uint32_t max_res, bool astar) {
        std::vector<RouteQuery> out;
        out.reserve(count);
        while (out.size() < count) {
            const size_t i1 = g_dist(rng);
            const size_t i2 = g_dist(rng);
            if (i1 == i2) {
                continue;
            }
            const auto ep1 = TransitRouter::resolve_stop(graph, group_names[i1]);
            const auto ep2 = TransitRouter::resolve_stop(graph, group_names[i2]);
            if (!ep1.ok || !ep2.ok) {
                continue;
            }
            const double d = GraphBuilder::haversine_meters(
                graph.nodes[ep1.stops[0]].lat, graph.nodes[ep1.stops[0]].lon,
                graph.nodes[ep2.stops[0]].lat, graph.nodes[ep2.stops[0]].lon
            );
            if (d < min_dist_m || d > max_dist_m) {
                continue;
            }
            RouteQuery q;
            q.from_stop = group_names[i1];
            q.to_stop = group_names[i2];
            q.date = "2026-12-04";
            q.departure_time_sec = static_cast<int32_t>(dep_dist(rng));
            q.allowed_modes_mask = modes;
            q.max_transfers = max_tr;
            q.max_results = max_res;
            q.use_astar = astar;
            out.push_back(std::move(q));
        }
        return out;
    };

    const auto q_short_astar = make_queries(50, 300, 1200, 0x0F, 3, 4, true);
    auto q_short_dijk = q_short_astar;
    for (auto& q : q_short_dijk) q.use_astar = false;

    const auto q_med_astar = make_queries(50, 3000, 7000, 0x0F, 3, 4, true);
    auto q_med_dijk = q_med_astar;
    for (auto& q : q_med_dijk) q.use_astar = false;

    const auto q_long_astar = make_queries(50, 12000, 22000, 0x0F, 3, 4, true);
    auto q_long_dijk = q_long_astar;
    for (auto& q : q_long_dijk) q.use_astar = false;

    auto q_long_single_astar = q_long_astar;
    for (auto& q : q_long_single_astar) {
        q.max_results = 1;
    }
    auto q_long_single_dijk = q_long_single_astar;
    for (auto& q : q_long_single_dijk) q.use_astar = false;

    auto q_no_rail_metro = q_med_astar;
    for (auto& q : q_no_rail_metro) q.allowed_modes_mask = MODE_TRAM | MODE_BUS;

    auto q_direct_only = q_med_astar;
    for (auto& q : q_direct_only) q.max_transfers = 0;

    auto q_one_transfer = q_med_astar;
    for (auto& q : q_one_transfer) q.max_transfers = 1;

    const std::vector<BenchSummary> rows = {
        run_bench_scenario(graph, "Krotka 0.3-1.2km (A*, 4 warianty)", q_short_astar),
        run_bench_scenario(graph, "Krotka 0.3-1.2km (Dijkstra, 4 war.)", q_short_dijk),
        run_bench_scenario(graph, "Srednia 3-7km (A*, 4 warianty)", q_med_astar),
        run_bench_scenario(graph, "Srednia 3-7km (Dijkstra, 4 war.)", q_med_dijk),
        run_bench_scenario(graph, "Dluga 12-22km (A*, 4 warianty)", q_long_astar),
        run_bench_scenario(graph, "Dluga 12-22km (Dijkstra, 4 war.)", q_long_dijk),
        run_bench_scenario(graph, "Dluga 12-22km (A*, 1 przebieg)", q_long_single_astar),
        run_bench_scenario(graph, "Dluga 12-22km (Dijkstra, 1 przeb.)", q_long_single_dijk),
        run_bench_scenario(graph, "Srednia bez Metro/Kolej (A*)", q_no_rail_metro),
        run_bench_scenario(graph, "Srednia max_transfers=1 (A*)", q_one_transfer),
        run_bench_scenario(graph, "Srednia max_transfers=0 (A*)", q_direct_only),
    };

    std::cout << "| Scenariusz (50 zapytan) | Avg [ms] | P50 [ms] | P95 [ms] | Max [ms] | Avg stany | Znalezione |\n"
              << "|---|---:|---:|---:|---:|---:|---:|\n";
    for (const auto& r : rows) {
        std::cout << "| " << r.label
                  << " | " << std::setw(6) << r.avg_ms
                  << " | " << std::setw(6) << r.p50_ms
                  << " | " << std::setw(6) << r.p95_ms
                  << " | " << std::setw(6) << r.max_ms
                  << " | " << std::setw(9) << static_cast<uint64_t>(r.avg_states)
                  << " | " << r.found_count << "/50 |\n";
    }

    return 0;
}
