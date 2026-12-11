#include "opti/router.hpp"
#include "opti/graph_builder.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <iomanip>
#include <limits>
#include <queue>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace opti::routing {

namespace {

constexpr int64_t kInfCost = std::numeric_limits<int64_t>::max() / 4;
constexpr double kHeuristicSlackMeters = 1000.0;
constexpr double kMaxSpeedRailOrMetroMps = 32.0;
constexpr double kMaxSpeedSurfaceMps = 22.0;
constexpr int64_t kDelaySearchMarginSec = 600;
constexpr int64_t kMaxExtraArrivalSec = 1800;
constexpr int64_t kLegAltMaxExtraArrSec = 300;
constexpr int64_t kWalkFixedPenaltySec = 60; // stały próg niechęci do rozpoczęcia spaceru

enum ParentEdgeKind : uint8_t {
    PE_ROOT = 0,
    PE_WALK = 1,
    PE_BOARD = 2,
    PE_TRANSIT = 3,
    PE_ALIGHT = 4
};

struct HeapItem {
    int64_t f_cost = 0;
    int64_t g_cost = 0;
    uint32_t state = 0;

    bool operator>(const HeapItem& other) const noexcept {
        if (f_cost != other.f_cost) {
            return f_cost > other.f_cost;
        }
        if (g_cost != other.g_cost) {
            return g_cost > other.g_cost;
        }
        return state > other.state;
    }
};

struct CalendarDaySet {
    int32_t shift_sec = 0;
    const std::vector<uint8_t>* active_mask = nullptr;
    bool all_active = false;
};

struct SearchParamsInternal {
    std::vector<uint32_t> origin_stops;
    std::vector<uint32_t> destination_stops;
    int64_t query_dep_sec = 0;
    uint8_t allowed_modes_mask = 0x0F;
    uint8_t max_transfers = 3;
    uint32_t min_transfer_sec = 0;
    uint32_t max_walk_sec = 1200;
    uint32_t transfer_penalty_sec = 180;
    double v_max_mps = kMaxSpeedRailOrMetroMps;
    bool use_astar = true;
    int64_t pareto_horizon_sec = kMaxExtraArrivalSec;
    bool filter_blocked_first_trips = false;
    const DelaySnapshot* delays = nullptr;
    CalendarDaySet days[3];
    int num_days = 0;
};

std::tm get_local_tm() {
    const std::time_t now = std::time(nullptr);
    std::tm tm_out{};
#ifdef _WIN32
    localtime_s(&tm_out, &now);
#else
    localtime_r(&now, &tm_out);
#endif
    return tm_out;
}

bool parse_iso_date(
    const std::string& date_str,
    std::chrono::sys_days* sys_days_out,
    uint8_t* weekday_out
) {
    int y = 0;
    int m = 0;
    int d = 0;
    if (std::sscanf(date_str.c_str(), "%d-%d-%d", &y, &m, &d) != 3) {
        return false;
    }
    const std::chrono::year_month_day ymd{
        std::chrono::year{y},
        std::chrono::month{static_cast<unsigned>(m)},
        std::chrono::day{static_cast<unsigned>(d)}
    };
    if (!ymd.ok()) {
        return false;
    }
    const std::chrono::sys_days sd{ymd};
    if (sys_days_out) {
        *sys_days_out = sd;
    }
    if (weekday_out) {
        *weekday_out = static_cast<uint8_t>(std::chrono::weekday{sd}.c_encoding());
    }
    return true;
}

std::string format_sys_days_iso(std::chrono::sys_days sd) {
    const std::chrono::year_month_day ymd{sd};
    std::ostringstream oss;
    oss << std::setfill('0')
        << std::setw(4) << static_cast<int>(ymd.year()) << "-"
        << std::setw(2) << static_cast<unsigned>(ymd.month()) << "-"
        << std::setw(2) << static_cast<unsigned>(ymd.day());
    return oss.str();
}

// Dopasowuje rozkład na zadany dzień z dokładnym rozpoznaniem dnia tygodnia (Pon-Pt / Sob / Ndz)
bool resolve_service_mask_for_date(
    const TransitGraph& graph,
    const std::string& date_str,
    std::vector<uint8_t>& mask_out,
    std::string* matched_date_out,
    bool* fallback_used_out
) {
    if (fallback_used_out) {
        *fallback_used_out = false;
    }
    if (matched_date_out) {
        *matched_date_out = date_str;
    }
    if (graph.calendar.active_services_by_date.empty()) {
        return true; // Brak kalendarza w grafie (np. minimalne testy) -> wszystkie kursy aktywne
    }

    mask_out.assign(graph.service_ids.size(), 0);
    auto exact_it = graph.calendar.active_services_by_date.find(date_str);
    if (exact_it != graph.calendar.active_services_by_date.end() && !exact_it->second.empty()) {
        for (uint32_t svc_idx : exact_it->second) {
            if (svc_idx < mask_out.size()) {
                mask_out[svc_idx] = 1;
            }
        }
        return false;
    }

    // Fallback: data poza zakresem feedu -> najbliższy dzień o tym samym dniu tygodnia
    std::chrono::sys_days target_sd{};
    uint8_t target_wd = 0;
    if (!parse_iso_date(date_str, &target_sd, &target_wd)) {
        return false;
    }

    const std::vector<uint32_t>* best_exact_wd_svcs = nullptr;
    std::string best_exact_wd_date;
    int64_t best_exact_wd_diff = std::numeric_limits<int64_t>::max();

    const std::vector<uint32_t>* best_workday_svcs = nullptr;
    std::string best_workday_date;
    int64_t best_workday_diff = std::numeric_limits<int64_t>::max();

    const bool target_is_workday = (target_wd >= 1 && target_wd <= 5);

    for (const auto& [cand_date, svcs] : graph.calendar.active_services_by_date) {
        if (svcs.empty()) {
            continue;
        }
        std::chrono::sys_days cand_sd{};
        uint8_t cand_wd = 0;
        if (!parse_iso_date(cand_date, &cand_sd, &cand_wd)) {
            continue;
        }
        const int64_t diff = std::abs((cand_sd - target_sd).count());
        if (cand_wd == target_wd) {
            if (diff < best_exact_wd_diff || (diff == best_exact_wd_diff && cand_date > best_exact_wd_date)) {
                best_exact_wd_diff = diff;
                best_exact_wd_svcs = &svcs;
                best_exact_wd_date = cand_date;
            }
        } else if (target_is_workday && cand_wd >= 1 && cand_wd <= 5) {
            if (diff < best_workday_diff || (diff == best_workday_diff && cand_date > best_workday_date)) {
                best_workday_diff = diff;
                best_workday_svcs = &svcs;
                best_workday_date = cand_date;
            }
        }
    }

    const std::vector<uint32_t>* chosen = best_exact_wd_svcs ? best_exact_wd_svcs : best_workday_svcs;
    const std::string& chosen_date = best_exact_wd_svcs ? best_exact_wd_date : best_workday_date;
    if (chosen != nullptr) {
        for (uint32_t svc_idx : *chosen) {
            if (svc_idx < mask_out.size()) {
                mask_out[svc_idx] = 1;
            }
        }
        if (matched_date_out) {
            *matched_date_out = chosen_date;
        }
        if (fallback_used_out) {
            *fallback_used_out = true;
        }
    }
    return false;
}

std::string strip_leading_zeros(std::string_view token) {
    size_t i = 0;
    while (i + 1 < token.size() && token[i] == '0') {
        ++i;
    }
    return std::string(token.substr(i));
}

std::string strip_leading_metro_str(std::string_view norm_name) {
    constexpr std::string_view kPrefix = "metro ";
    if (norm_name.size() > kPrefix.size() && norm_name.substr(0, kPrefix.size()) == kPrefix) {
        return std::string(norm_name.substr(kPrefix.size()));
    }
    return std::string(norm_name);
}

uint32_t pick_best_group_candidate(
    const TransitGraph& graph,
    const std::vector<uint32_t>& candidates
) {
    uint32_t best_g = candidates.front();
    bool best_has_active = false;
    bool best_is_warsaw = false;
    uint32_t best_active = 0;
    uint32_t best_size = 0;

    for (uint32_t g : candidates) {
        const uint32_t begin = graph.group_first_stop[g];
        const uint32_t end = graph.group_first_stop[g + 1];
        const uint32_t sz = end - begin;
        uint32_t active_cnt = 0;
        bool is_warsaw = false;
        for (uint32_t pos = begin; pos < end; ++pos) {
            const uint32_t s = graph.group_stop_indices[pos];
            if (s < graph.stop_is_active.size() && graph.stop_is_active[s] != 0) {
                ++active_cnt;
            }
            if (normalize_stop_query(graph.stop_towns[s]) == "warszawa") {
                is_warsaw = true;
            }
        }
        const bool has_active = (active_cnt > 0);
        const bool better =
            (has_active != best_has_active) ? has_active :
            (is_warsaw != best_is_warsaw) ? is_warsaw :
            (active_cnt != best_active) ? (active_cnt > best_active) :
            (sz > best_size);
        if (better) {
            best_g = g;
            best_has_active = has_active;
            best_is_warsaw = is_warsaw;
            best_active = active_cnt;
            best_size = sz;
        }
    }
    return best_g;
}

std::vector<std::string_view> split_norm_tokens(std::string_view text) {
    std::vector<std::string_view> tokens;
    size_t pos = 0;
    while (pos < text.size()) {
        const size_t sp = text.find(' ', pos);
        if (sp == std::string_view::npos) {
            if (pos < text.size()) {
                tokens.push_back(text.substr(pos));
            }
            break;
        }
        if (sp > pos) {
            tokens.push_back(text.substr(pos, sp - pos));
        }
        pos = sp + 1;
    }
    return tokens;
}

bool all_tokens_match(std::string_view needle_norm, std::string_view haystack_norm) {
    if (needle_norm.empty() || haystack_norm.empty()) {
        return false;
    }
    const auto q_toks = split_norm_tokens(needle_norm);
    const auto h_toks = split_norm_tokens(haystack_norm);
    if (q_toks.empty() || h_toks.empty()) {
        return false;
    }
    for (std::string_view qt : q_toks) {
        bool ok = false;
        for (std::string_view ht : h_toks) {
            if (ht == qt || (qt.size() >= 3 && ht.rfind(qt, 0) == 0)) {
                ok = true;
                break;
            }
        }
        if (!ok) {
            return false;
        }
    }
    return true;
}

size_t common_prefix_len(std::string_view a, std::string_view b) {
    const size_t n = std::min(a.size(), b.size());
    size_t i = 0;
    while (i < n && a[i] == b[i]) {
        ++i;
    }
    return i;
}

size_t levenshtein_bounded(std::string_view a, std::string_view b, size_t max_dist) {
    const size_t n = a.size();
    const size_t m = b.size();
    if ((n > m ? n - m : m - n) > max_dist) {
        return max_dist + 1;
    }
    if (n == 0) {
        return m;
    }
    if (m == 0) {
        return n;
    }
    std::vector<size_t> prev(m + 1);
    std::vector<size_t> curr(m + 1);
    for (size_t j = 0; j <= m; ++j) {
        prev[j] = j;
    }
    for (size_t i = 1; i <= n; ++i) {
        curr[0] = i;
        size_t row_min = curr[0];
        for (size_t j = 1; j <= m; ++j) {
            const size_t cost = (a[i - 1] == b[j - 1]) ? 0 : 1;
            curr[j] = std::min({prev[j] + 1, curr[j - 1] + 1, prev[j - 1] + cost});
            row_min = std::min(row_min, curr[j]);
        }
        if (row_min > max_dist) {
            return max_dist + 1;
        }
        std::swap(prev, curr);
    }
    return prev[m];
}

std::string format_suggestions_suffix(const std::vector<std::string>& suggestions) {
    if (suggestions.empty()) {
        return "";
    }
    std::string out = " (Czy chodzilo Ci o: ";
    for (size_t i = 0; i < suggestions.size(); ++i) {
        if (i > 0) {
            out += ", ";
        }
        out += "'";
        out += suggestions[i];
        out += "'";
    }
    out += "?)";
    return out;
}

std::vector<uint32_t> expand_group_stops(const TransitGraph& graph, uint32_t group_id) {
    const uint32_t begin = graph.group_first_stop[group_id];
    const uint32_t end = graph.group_first_stop[group_id + 1];
    return std::vector<uint32_t>(
        graph.group_stop_indices.begin() + begin,
        graph.group_stop_indices.begin() + end
    );
}

inline int64_t effective_dep(
    const TransitGraph& graph,
    const DelaySnapshot* delays,
    uint32_t conn_idx,
    int32_t day_shift_sec
) {
    int64_t t = static_cast<int64_t>(graph.connections[conn_idx].scheduled_dep) + day_shift_sec;
    if (delays) {
        t += delays->values[conn_idx].dep_delay_sec;
    }
    return t;
}

inline int64_t effective_arr(
    const TransitGraph& graph,
    const DelaySnapshot* delays,
    uint32_t conn_idx,
    int32_t day_shift_sec
) {
    const int64_t dep = effective_dep(graph, delays, conn_idx, day_shift_sec);
    int64_t arr = static_cast<int64_t>(graph.connections[conn_idx].scheduled_arr) + day_shift_sec;
    if (delays) {
        arr += delays->values[conn_idx].arr_delay_sec;
    }
    return std::max(dep, arr);
}

inline bool is_service_active(const CalendarDaySet& day, uint32_t service_idx) {
    if (day.all_active) {
        return true;
    }
    return day.active_mask && service_idx < day.active_mask->size() && (*day.active_mask)[service_idx] != 0;
}

// Wspólne przeszukiwanie okna rozkładowego po (D-1, D, D+1) dla BOARD oraz leg.alternatives
template <typename Fn>
void scan_board_window(
    const TransitGraph& graph,
    const SearchParamsInternal& params,
    uint32_t transit_edge_idx,
    int64_t ready_time_sec,
    int64_t& upper_dep_cutoff_sec,
    const std::vector<uint8_t>* blocked_trips,
    Fn&& on_candidate
) {
    const TransitEdgeMeta& meta = graph.transit_edges[transit_edge_idx];
    const auto begin_it = graph.connections.begin() + meta.first_conn;
    const auto end_it = graph.connections.begin() + meta.last_conn;
    const int64_t margin = params.delays ? kDelaySearchMarginSec : 0;

    for (int d_i = 0; d_i < params.num_days; ++d_i) {
        const CalendarDaySet& day = params.days[d_i];
        if (day.shift_sec < 0 && ready_time_sec >= 8 * 3600) {
            continue;
        }
        if (day.shift_sec > 0 && ready_time_sec < 20 * 3600) {
            continue;
        }

        const int64_t target_sched = ready_time_sec - day.shift_sec - margin;
        auto it = begin_it;
        if (target_sched > 0) {
            const uint32_t key = static_cast<uint32_t>(
                std::min<int64_t>(target_sched, std::numeric_limits<uint32_t>::max())
            );
            it = std::lower_bound(begin_it, end_it, key, [](const TripConnection& c, uint32_t val) {
                return c.scheduled_dep < val;
            });
        }

        for (; it != end_it; ++it) {
            const uint32_t c_idx = static_cast<uint32_t>(it - graph.connections.begin());
            const TripConnection& conn = *it;
            if (static_cast<int64_t>(conn.scheduled_dep) + day.shift_sec - margin > upper_dep_cutoff_sec) {
                break;
            }
            if (day.shift_sec < 0 && conn.scheduled_dep < 82800) {
                continue;
            }
            if (conn.can_board == 0 || !is_service_active(day, conn.service_idx)) {
                continue;
            }
            if (blocked_trips && conn.trip_internal_id < blocked_trips->size() &&
                (*blocked_trips)[conn.trip_internal_id] != 0) {
                continue;
            }
            const int64_t dep = effective_dep(graph, params.delays, c_idx, day.shift_sec);
            if (dep < ready_time_sec || dep > upper_dep_cutoff_sec) {
                continue;
            }
            on_candidate(c_idx, day.shift_sec, dep);
        }
    }
}

struct BoardCandidate {
    bool found = false;
    uint32_t conn_idx = INVALID_IDX;
    int32_t day_shift_sec = 0;
    int64_t dep_sec = 0;
    int64_t arr_sec = 0;
};

BoardCandidate find_earliest_board_connection(
    const TransitGraph& graph,
    const SearchParamsInternal& params,
    uint32_t transit_edge_idx,
    int64_t ready_time_sec,
    const std::vector<uint8_t>* blocked_trips
) {
    BoardCandidate best;
    best.arr_sec = kInfCost;
    int64_t cutoff = kInfCost;

    scan_board_window(
        graph,
        params,
        transit_edge_idx,
        ready_time_sec,
        cutoff,
        blocked_trips,
        [&](uint32_t c_idx, int32_t shift, int64_t dep) {
            const int64_t arr = effective_arr(graph, params.delays, c_idx, shift);
            if (!best.found || arr < best.arr_sec || (arr == best.arr_sec && dep < best.dep_sec)) {
                best.found = true;
                best.conn_idx = c_idx;
                best.day_shift_sec = shift;
                best.dep_sec = dep;
                best.arr_sec = arr;
                cutoff = best.arr_sec - 1;
            }
        }
    );
    return best;
}

bool was_trip_catchable_at_stop(
    const TransitGraph& graph,
    const SearchParamsInternal& params,
    uint32_t prev_stop_idx,
    uint32_t pattern_idx,
    uint32_t trip_internal_id,
    int64_t prev_ready_sec,
    int64_t boarded_dep_sec
) {
    const int64_t margin = params.delays ? kDelaySearchMarginSec : 0;
    for (uint32_t e = graph.first_edge[prev_stop_idx]; e < graph.first_edge[prev_stop_idx + 1]; ++e) {
        const Edge& edge = graph.edges[e];
        if (edge.type != EdgeType::BOARD) {
            continue;
        }
        const uint32_t pf0 = edge.target_node;
        if (graph.nodes[pf0].pattern_idx != pattern_idx) {
            continue;
        }
        uint32_t te_idx = INVALID_IDX;
        for (uint32_t fe = graph.first_edge[pf0]; fe < graph.first_edge[pf0 + 1]; ++fe) {
            if (graph.edges[fe].type == EdgeType::BOARDED_TRANSIT) {
                te_idx = graph.edges[fe].payload;
                break;
            }
        }
        if (te_idx == INVALID_IDX) {
            continue;
        }
        const TransitEdgeMeta& meta = graph.transit_edges[te_idx];
        const auto begin_it = graph.connections.begin() + meta.first_conn;
        const auto end_it = graph.connections.begin() + meta.last_conn;
        for (int d_i = 0; d_i < params.num_days; ++d_i) {
            const CalendarDaySet& day = params.days[d_i];
            if (day.shift_sec < 0 && prev_ready_sec >= 8 * 3600) {
                continue;
            }
            if (day.shift_sec > 0 && boarded_dep_sec < 20 * 3600) {
                continue;
            }
            const int64_t target_sched = prev_ready_sec - day.shift_sec - margin;
            auto it = begin_it;
            if (target_sched > 0) {
                const uint32_t key = static_cast<uint32_t>(
                    std::min<int64_t>(target_sched, std::numeric_limits<uint32_t>::max())
                );
                it = std::lower_bound(begin_it, end_it, key, [](const TripConnection& c, uint32_t val) {
                    return c.scheduled_dep < val;
                });
            }
            for (; it != end_it; ++it) {
                if (static_cast<int64_t>(it->scheduled_dep) + day.shift_sec - margin > boarded_dep_sec) {
                    break;
                }
                if (it->trip_internal_id != trip_internal_id || it->can_board == 0 ||
                    !is_service_active(day, it->service_idx)) {
                    continue;
                }
                const uint32_t c_idx = static_cast<uint32_t>(it - graph.connections.begin());
                const int64_t dep = effective_dep(graph, params.delays, c_idx, day.shift_sec);
                if (dep >= prev_ready_sec && dep <= boarded_dep_sec) {
                    return true;
                }
            }
        }
    }
    return false;
}

std::string build_trip_signature(const Journey& j) {
    if (j.legs.empty()) {
        return "EMPTY";
    }
    std::ostringstream oss;
    bool has_transit = false;
    for (const auto& leg : j.legs) {
        if (leg.type == LegType::TRANSIT) {
            has_transit = true;
            oss << leg.trip_id << "@" << leg.departure_sec
                << ":" << leg.from_stop_id << "->" << leg.to_stop_id << "|";
        }
    }
    if (!has_transit) {
        oss << "WALK_ONLY:" << j.legs.front().from_stop_id << "->" << j.legs.back().to_stop_id;
    }
    return oss.str();
}

std::string json_escape(std::string_view input) {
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

struct SinglePassResult {
    std::vector<Journey> pareto_journeys;
    uint64_t states_settled = 0;
    uint64_t edges_relaxed = 0;
};

SinglePassResult run_layered_astar_pass(
    const TransitGraph& graph,
    const SearchParamsInternal& params,
    RouterWorkspace& ws
) {
    SinglePassResult result;
    const uint32_t num_stops = graph.num_stops;
    const uint32_t total_nodes = static_cast<uint32_t>(graph.nodes.size());
    const uint32_t max_legs = static_cast<uint32_t>(params.max_transfers) + 1;
    const uint32_t num_leg_layers = max_legs + 1;
    const size_t parter_state_count = static_cast<size_t>(num_stops) * num_leg_layers * 2;
    const size_t floor_state_count = static_cast<size_t>(total_nodes - num_stops) * max_legs;

    ws.prepare_state_arrays(parter_state_count + floor_state_count);
    if (ws.epoch >= std::numeric_limits<uint32_t>::max() - 1) {
        std::fill(ws.seen_epoch.begin(), ws.seen_epoch.end(), 0);
        std::fill(ws.closed_epoch.begin(), ws.closed_epoch.end(), 0);
        ws.epoch = 0;
    }
    if (ws.heur_epoch >= std::numeric_limits<uint32_t>::max() - 1) {
        std::fill(ws.stop_heur_epoch.begin(), ws.stop_heur_epoch.end(), 0);
        ws.heur_epoch = 0;
    }
    const uint32_t ep = ++ws.epoch;
    const uint32_t h_ep = ++ws.heur_epoch;

    auto parter_state = [&](uint32_t stop_idx, uint32_t legs, uint32_t sub) -> uint32_t {
        return static_cast<uint32_t>((static_cast<size_t>(stop_idx) * num_leg_layers + legs) * 2 + sub);
    };
    auto floor_state = [&](uint32_t floor_node, uint32_t legs) -> uint32_t {
        return static_cast<uint32_t>(
            parter_state_count + static_cast<size_t>(floor_node - num_stops) * max_legs + (legs - 1)
        );
    };
    auto state_to_node = [&](uint32_t s) -> uint32_t {
        if (s < parter_state_count) {
            return static_cast<uint32_t>(s / (num_leg_layers * 2));
        }
        return num_stops + static_cast<uint32_t>((s - parter_state_count) / max_legs);
    };
    auto state_to_legs = [&](uint32_t s) -> uint32_t {
        if (s < parter_state_count) {
            return static_cast<uint32_t>((s / 2) % num_leg_layers);
        }
        return static_cast<uint32_t>(((s - parter_state_count) % max_legs) + 1);
    };

    auto get_heuristic = [&](uint32_t node_idx) -> int64_t {
        if (!params.use_astar) {
            return 0;
        }
        const uint32_t s_idx = graph.nodes[node_idx].stop_idx;
        if (ws.stop_heur_epoch[s_idx] == h_ep) {
            return ws.stop_heur_val[s_idx];
        }
        int64_t min_h = kInfCost;
        const double lat = graph.nodes[s_idx].lat;
        const double lon = graph.nodes[s_idx].lon;
        for (uint32_t dst_idx : params.destination_stops) {
            const double dist = GraphBuilder::haversine_meters(
                lat, lon, graph.nodes[dst_idx].lat, graph.nodes[dst_idx].lon
            );
            const double eff_dist = std::max(0.0, dist - kHeuristicSlackMeters);
            min_h = std::min(min_h, static_cast<int64_t>(std::floor(eff_dist / params.v_max_mps)));
        }
        if (min_h >= kInfCost) {
            min_h = 0;
        }
        ws.stop_heur_epoch[s_idx] = h_ep;
        ws.stop_heur_val[s_idx] = min_h;
        return min_h;
    };

    std::fill(ws.is_target_stop.begin(), ws.is_target_stop.end(), 0);
    for (uint32_t dst_idx : params.destination_stops) {
        if (dst_idx < num_stops) {
            ws.is_target_stop[dst_idx] = 1;
        }
    }

    std::priority_queue<HeapItem, std::vector<HeapItem>, std::greater<HeapItem>> pq;

    auto try_relax = [&](
        uint32_t next_s,
        uint32_t next_node,
        int64_t next_g,
        int64_t next_arr,
        uint32_t next_walk,
        uint32_t next_conn,
        int32_t next_shift,
        uint32_t prev_s,
        uint8_t edge_kind
    ) {
        if (ws.seen_epoch[next_s] == ep) {
            if (next_g > ws.best_g[next_s]) {
                return;
            }
            if (next_g == ws.best_g[next_s]) {
                if (next_arr > ws.best_arr[next_s]) {
                    return;
                }
                if (next_arr == ws.best_arr[next_s] && next_walk >= ws.best_walk[next_s]) {
                    return;
                }
            }
        }
        ws.seen_epoch[next_s] = ep;
        ws.best_g[next_s] = next_g;
        ws.best_arr[next_s] = next_arr;
        ws.best_walk[next_s] = next_walk;
        ws.best_conn[next_s] = next_conn;
        ws.best_day_shift[next_s] = next_shift;
        ws.parent_state[next_s] = prev_s;
        ws.parent_edge_type[next_s] = edge_kind;
        pq.push(HeapItem{next_g + get_heuristic(next_node), next_g, next_s});
    };

    for (uint32_t orig_idx : params.origin_stops) {
        if (orig_idx < num_stops) {
            try_relax(
                parter_state(orig_idx, 0, 0),
                orig_idx,
                0,
                params.query_dep_sec,
                0,
                INVALID_IDX,
                0,
                INVALID_IDX,
                PE_ROOT
            );
        }
    }

    std::vector<uint32_t> best_target_state_by_legs(num_leg_layers, INVALID_IDX);
    std::vector<int64_t> best_target_g_by_legs(num_leg_layers, kInfCost);
    std::vector<int64_t> best_target_arr_by_legs(num_leg_layers, kInfCost);
    std::vector<uint32_t> best_target_walk_by_legs(num_leg_layers, std::numeric_limits<uint32_t>::max());
    int64_t global_best_g = kInfCost;

    while (!pq.empty()) {
        const HeapItem top = pq.top();
        pq.pop();

        const uint32_t s = top.state;
        if (ws.closed_epoch[s] == ep || ws.seen_epoch[s] != ep || top.g_cost > ws.best_g[s]) {
            continue;
        }
        if (global_best_g < kInfCost && top.f_cost > global_best_g + params.pareto_horizon_sec) {
            break;
        }

        ws.closed_epoch[s] = ep;
        ++result.states_settled;

        const uint32_t node_idx = state_to_node(s);
        const uint32_t legs = state_to_legs(s);
        const int64_t cur_g = ws.best_g[s];
        const int64_t cur_arr = ws.best_arr[s];
        const uint32_t cur_walk = ws.best_walk[s];

        if (node_idx < num_stops) {
            const uint32_t sub = s & 1U;
            if (ws.is_target_stop[node_idx]) {
                const bool better = cur_g < best_target_g_by_legs[legs] ||
                    (cur_g == best_target_g_by_legs[legs] &&
                     (cur_arr < best_target_arr_by_legs[legs] ||
                      (cur_arr == best_target_arr_by_legs[legs] && cur_walk < best_target_walk_by_legs[legs])));
                if (better) {
                    best_target_g_by_legs[legs] = cur_g;
                    best_target_arr_by_legs[legs] = cur_arr;
                    best_target_walk_by_legs[legs] = cur_walk;
                    best_target_state_by_legs[legs] = s;
                    global_best_g = std::min(global_best_g, cur_g);
                }
            }

            for (uint32_t e = graph.first_edge[node_idx]; e < graph.first_edge[node_idx + 1]; ++e) {
                const Edge& edge = graph.edges[e];
                ++result.edges_relaxed;

                if (edge.type == EdgeType::WALK) {
                    if (sub == 1U || cur_walk + edge.payload > params.max_walk_sec) {
                        continue;
                    }
                    const int64_t w_sec = static_cast<int64_t>(edge.payload);
                    const int64_t w_cost = 2 * w_sec + kWalkFixedPenaltySec;
                    try_relax(
                        parter_state(edge.target_node, legs, 1U),
                        edge.target_node,
                        cur_g + w_cost,
                        cur_arr + w_sec,
                        cur_walk + edge.payload,
                        INVALID_IDX,
                        0,
                        s,
                        PE_WALK
                    );
                } else if (edge.type == EdgeType::BOARD) {
                    if (legs >= max_legs) {
                        continue;
                    }
                    const uint32_t f0 = edge.target_node;
                    const Node& f0_node = graph.nodes[f0];
                    if ((f0_node.mode_bit & params.allowed_modes_mask) == 0) {
                        continue;
                    }
                    const uint32_t r_idx = graph.pattern_route_idx[f0_node.pattern_idx];
                    if (r_idx < ws.blocked_routes.size() && ws.blocked_routes[r_idx] != 0) {
                        continue;
                    }

                    uint32_t f1 = INVALID_IDX;
                    uint32_t te_idx = INVALID_IDX;
                    for (uint32_t fe = graph.first_edge[f0]; fe < graph.first_edge[f0 + 1]; ++fe) {
                        if (graph.edges[fe].type == EdgeType::BOARDED_TRANSIT) {
                            f1 = graph.edges[fe].target_node;
                            te_idx = graph.edges[fe].payload;
                            break;
                        }
                    }
                    if (f1 == INVALID_IDX || te_idx == INVALID_IDX) {
                        continue;
                    }

                    const int64_t ready_t = cur_arr + (legs > 0 ? static_cast<int64_t>(params.min_transfer_sec) : 0);
                    const std::vector<uint8_t>* blocked_trips =
                        (legs == 0 && params.filter_blocked_first_trips) ? &ws.blocked_first_trips : nullptr;
                    const BoardCandidate cand = find_earliest_board_connection(
                        graph, params, te_idx, ready_t, blocked_trips
                    );
                    if (!cand.found) {
                        continue;
                    }
                    if (sub == 1U && ws.parent_edge_type[s] == PE_WALK && ws.parent_state[s] != INVALID_IDX) {
                        const uint32_t prev_s = ws.parent_state[s];
                        const uint32_t prev_stop = state_to_node(prev_s);
                        const int64_t prev_ready = ws.best_arr[prev_s]
                            + (legs > 0 ? static_cast<int64_t>(params.min_transfer_sec) : 0);
                        const uint32_t trip_int = graph.connections[cand.conn_idx].trip_internal_id;
                        if (was_trip_catchable_at_stop(
                                graph, params, prev_stop, f0_node.pattern_idx, trip_int, prev_ready, cand.dep_sec
                            )) {
                            continue;
                        }
                    }

                    const int64_t t_pen = (legs > 0) ? static_cast<int64_t>(params.transfer_penalty_sec) : 0;
                    try_relax(
                        floor_state(f1, legs + 1),
                        f1,
                        cur_g + (cand.arr_sec - cur_arr) + t_pen,
                        cand.arr_sec,
                        cur_walk,
                        cand.conn_idx,
                        cand.day_shift_sec,
                        s,
                        PE_BOARD
                    );
                }
            }
        } else {
            const uint32_t conn_idx = ws.best_conn[s];
            if (conn_idx == INVALID_IDX) {
                continue;
            }
            const TripConnection& prev_conn = graph.connections[conn_idx];
            const int32_t shift = ws.best_day_shift[s];

            for (uint32_t e = graph.first_edge[node_idx]; e < graph.first_edge[node_idx + 1]; ++e) {
                const Edge& edge = graph.edges[e];
                ++result.edges_relaxed;

                if (edge.type == EdgeType::ALIGHT) {
                    if (prev_conn.can_alight == 0) {
                        continue;
                    }
                    const uint16_t alight_sec = graph.nodes[node_idx].alight_sec;
                    try_relax(
                        parter_state(edge.target_node, legs, 0U),
                        edge.target_node,
                        cur_g + static_cast<int64_t>(alight_sec),
                        cur_arr + static_cast<int64_t>(alight_sec),
                        cur_walk,
                        conn_idx,
                        shift,
                        s,
                        PE_ALIGHT
                    );
                } else if (edge.type == EdgeType::BOARDED_TRANSIT) {
                    const uint32_t next_conn_idx = prev_conn.next_conn_idx;
                    if (next_conn_idx == INVALID_IDX) {
                        continue;
                    }
                    const int64_t next_arr = std::max(
                        cur_arr,
                        effective_arr(graph, params.delays, next_conn_idx, shift)
                    );
                    try_relax(
                        floor_state(edge.target_node, legs),
                        edge.target_node,
                        cur_g + (next_arr - cur_arr),
                        next_arr,
                        cur_walk,
                        next_conn_idx,
                        shift,
                        s,
                        PE_TRANSIT
                    );
                }
            }
        }
    }

    // Rekonstrukcja kandydatów dla każdej warstwy przesiadek i filtracja dominacji Pareto
    std::vector<Journey> transit_candidates;
    std::vector<Journey> walk_only;

    for (uint32_t legs = 0; legs <= max_legs; ++legs) {
        const uint32_t target_s = best_target_state_by_legs[legs];
        if (target_s == INVALID_IDX) {
            continue;
        }

        std::vector<RouteLeg> rev_legs;
        uint32_t cur_s = target_s;
        while (cur_s != INVALID_IDX) {
            const uint8_t p_type = ws.parent_edge_type[cur_s];
            const uint32_t p_s = ws.parent_state[cur_s];

            if (p_type == PE_ROOT) {
                break;
            } else if (p_type == PE_WALK) {
                const uint32_t to_stop = state_to_node(cur_s);
                const uint32_t from_stop = state_to_node(p_s);
                const int64_t dep = ws.best_arr[p_s];
                const int64_t arr = ws.best_arr[cur_s];
                RouteLeg w_leg;
                w_leg.type = LegType::WALK;
                w_leg.from_stop_idx = from_stop;
                w_leg.to_stop_idx = to_stop;
                w_leg.from_stop_id = graph.stop_ids[from_stop];
                w_leg.from_stop_name = graph.stop_names[from_stop];
                w_leg.from_stop_code = graph.stop_codes[from_stop];
                w_leg.to_stop_id = graph.stop_ids[to_stop];
                w_leg.to_stop_name = graph.stop_names[to_stop];
                w_leg.to_stop_code = graph.stop_codes[to_stop];
                w_leg.departure_sec = dep;
                w_leg.arrival_sec = arr;
                w_leg.duration_sec = static_cast<uint32_t>(std::max<int64_t>(0, arr - dep));
                rev_legs.push_back(std::move(w_leg));
                cur_s = p_s;
            } else if (p_type == PE_ALIGHT) {
                const uint32_t alight_stop = state_to_node(cur_s);
                uint32_t floor_s = p_s;
                uint32_t first_floor_node = INVALID_IDX;
                uint32_t first_conn_idx = INVALID_IDX;
                const uint32_t last_floor_node = state_to_node(floor_s);
                const uint32_t last_conn_idx = ws.best_conn[floor_s];
                const int32_t shift = ws.best_day_shift[floor_s];
                uint32_t segs = 0;

                while (floor_s != INVALID_IDX) {
                    ++segs;
                    first_floor_node = state_to_node(floor_s);
                    first_conn_idx = ws.best_conn[floor_s];
                    if (ws.parent_edge_type[floor_s] == PE_BOARD) {
                        cur_s = ws.parent_state[floor_s];
                        break;
                    }
                    floor_s = ws.parent_state[floor_s];
                }
                (void)first_floor_node;

                const uint32_t board_stop = state_to_node(cur_s);
                const TripConnection& c_first = graph.connections[first_conn_idx];
                const uint32_t trip_id_int = c_first.trip_internal_id;
                const uint32_t route_idx = graph.trip_route_idx[trip_id_int];

                RouteLeg t_leg;
                t_leg.type = LegType::TRANSIT;
                t_leg.mode_bit = graph.nodes[last_floor_node].mode_bit;
                t_leg.from_stop_idx = board_stop;
                t_leg.to_stop_idx = alight_stop;
                t_leg.from_stop_id = graph.stop_ids[board_stop];
                t_leg.from_stop_name = graph.stop_names[board_stop];
                t_leg.from_stop_code = graph.stop_codes[board_stop];
                t_leg.to_stop_id = graph.stop_ids[alight_stop];
                t_leg.to_stop_name = graph.stop_names[alight_stop];
                t_leg.to_stop_code = graph.stop_codes[alight_stop];
                t_leg.departure_sec = effective_dep(graph, params.delays, first_conn_idx, shift);
                t_leg.arrival_sec = effective_arr(graph, params.delays, last_conn_idx, shift);
                if (params.delays) {
                    t_leg.dep_delay_sec = params.delays->values[first_conn_idx].dep_delay_sec;
                    t_leg.arr_delay_sec = params.delays->values[last_conn_idx].arr_delay_sec;
                }
                t_leg.duration_sec = static_cast<uint32_t>(
                    std::max<int64_t>(0, t_leg.arrival_sec - t_leg.departure_sec)
                );
                t_leg.route_id = graph.route_ids[route_idx];
                t_leg.route_short_name = graph.route_short_names[route_idx].empty()
                    ? graph.route_ids[route_idx]
                    : graph.route_short_names[route_idx];
                t_leg.trip_id = (trip_id_int < graph.trip_base_ids.size() && !graph.trip_base_ids[trip_id_int].empty())
                    ? graph.trip_base_ids[trip_id_int]
                    : graph.trip_ids[trip_id_int];
                t_leg.trip_headsign = graph.trip_headsigns[trip_id_int];
                t_leg.trip_internal_id = trip_id_int;
                t_leg.num_stops_passed = segs;
                rev_legs.push_back(std::move(t_leg));
            } else {
                break;
            }
        }

        std::reverse(rev_legs.begin(), rev_legs.end());

        Journey j;
        j.legs = std::move(rev_legs);
        j.transfers = (legs > 0) ? (legs - 1) : 0;
        j.total_walk_sec = ws.best_walk[target_s];
        j.generalized_cost_sec = best_target_g_by_legs[legs];

        if (j.legs.empty()) {
            const uint32_t s_stop = state_to_node(target_s);
            RouteLeg zero_leg;
            zero_leg.type = LegType::WALK;
            zero_leg.from_stop_idx = s_stop;
            zero_leg.to_stop_idx = s_stop;
            zero_leg.from_stop_id = graph.stop_ids[s_stop];
            zero_leg.from_stop_name = graph.stop_names[s_stop];
            zero_leg.from_stop_code = graph.stop_codes[s_stop];
            zero_leg.to_stop_id = graph.stop_ids[s_stop];
            zero_leg.to_stop_name = graph.stop_names[s_stop];
            zero_leg.to_stop_code = graph.stop_codes[s_stop];
            zero_leg.departure_sec = params.query_dep_sec;
            zero_leg.arrival_sec = params.query_dep_sec;
            j.legs.push_back(std::move(zero_leg));
        }

        j.departure_sec = j.legs.front().departure_sec;
        j.arrival_sec = j.legs.back().arrival_sec;
        j.total_duration_sec = static_cast<uint32_t>(
            std::max<int64_t>(0, j.arrival_sec - j.departure_sec)
        );
        if (legs == 0) {
            j.tag = JourneyTag::WALK_ONLY;
            walk_only.push_back(std::move(j));
        } else {
            j.tag = (j.transfers == 0) ? JourneyTag::DIRECT : JourneyTag::FEWER_TRANSFERS;
            transit_candidates.push_back(std::move(j));
        }
    }

    std::sort(
        transit_candidates.begin(),
        transit_candidates.end(),
        [](const Journey& a, const Journey& b) {
            return a.transfers != b.transfers ? a.transfers < b.transfers : a.arrival_sec < b.arrival_sec;
        }
    );

    int64_t best_arr_so_far = kInfCost;
    std::vector<Journey> pareto_transit;
    for (auto& tj : transit_candidates) {
        if (tj.arrival_sec < best_arr_so_far) {
            best_arr_so_far = tj.arrival_sec;
            pareto_transit.push_back(std::move(tj));
        }
    }
    std::sort(
        pareto_transit.begin(),
        pareto_transit.end(),
        [](const Journey& a, const Journey& b) {
            return a.arrival_sec != b.arrival_sec ? a.arrival_sec < b.arrival_sec : a.transfers < b.transfers;
        }
    );
    for (auto& tj : pareto_transit) {
        result.pareto_journeys.push_back(std::move(tj));
    }
    for (auto& wj : walk_only) {
        result.pareto_journeys.push_back(std::move(wj));
    }

    return result;
}

void populate_leg_alternatives(
    const TransitGraph& graph,
    const RouteQuery& query,
    const SearchParamsInternal& params,
    Journey& journey
) {
    if (query.max_leg_alternatives == 0 || query.leg_alternatives_window_sec == 0) {
        return;
    }

    size_t transit_leg_count = 0;
    for (const auto& leg : journey.legs) {
        if (leg.type == LegType::TRANSIT) {
            ++transit_leg_count;
        }
    }
    if (transit_leg_count == 0) {
        return;
    }

    std::unordered_set<uint32_t> dest_stop_set(
        params.destination_stops.begin(),
        params.destination_stops.end()
    );

    for (size_t li = 0; li < journey.legs.size(); ++li) {
        RouteLeg& leg = journey.legs[li];
        if (leg.type != LegType::TRANSIT) {
            continue;
        }

        const std::vector<uint32_t>* start_stops_ptr = nullptr;
        std::vector<uint32_t> single_start;
        std::unordered_set<uint32_t> end_stops;
        int64_t ready_at_s = params.query_dep_sec;
        int64_t latest_arr = leg.arrival_sec + kLegAltMaxExtraArrSec;

        if (transit_leg_count == 1) {
            start_stops_ptr = &params.origin_stops;
            end_stops = dest_stop_set;
        } else {
            if (li > 0) {
                const RouteLeg& prev_leg = journey.legs[li - 1];
                ready_at_s = prev_leg.arrival_sec + static_cast<int64_t>(query.min_transfer_sec)
                    + (prev_leg.type == LegType::TRANSIT ? 15 : 0);
            }
            ready_at_s = std::min(leg.departure_sec, ready_at_s);
            single_start.push_back(leg.from_stop_idx);
            start_stops_ptr = &single_start;
            end_stops.insert(leg.to_stop_idx);

            if (li + 1 < journey.legs.size()) {
                const int64_t next_limit = journey.legs[li + 1].departure_sec - 15
                    - static_cast<int64_t>(query.min_transfer_sec);
                latest_arr = std::min(latest_arr, next_limit);
            }
        }

        int64_t max_dep = leg.departure_sec + static_cast<int64_t>(query.leg_alternatives_window_sec);
        std::unordered_map<uint32_t, LegAlternative> best_per_route;
        uint32_t total_count = 0;

        for (uint32_t s_idx : *start_stops_ptr) {
            for (uint32_t e = graph.first_edge[s_idx]; e < graph.first_edge[s_idx + 1]; ++e) {
                const Edge& edge = graph.edges[e];
                if (edge.type != EdgeType::BOARD) {
                    continue;
                }
                const uint32_t f0 = edge.target_node;
                const Node& f0_node = graph.nodes[f0];
                if ((f0_node.mode_bit & params.allowed_modes_mask) == 0) {
                    continue;
                }
                const uint32_t r_idx = graph.pattern_route_idx[f0_node.pattern_idx];

                uint32_t first_te = INVALID_IDX;
                uint32_t cur_f = f0;
                uint32_t matched_hops = 0;
                uint32_t matched_to_stop = INVALID_IDX;

                for (uint32_t hop = 1; hop <= 80; ++hop) {
                    uint32_t next_f = INVALID_IDX;
                    uint32_t te = INVALID_IDX;
                    for (uint32_t fe = graph.first_edge[cur_f]; fe < graph.first_edge[cur_f + 1]; ++fe) {
                        if (graph.edges[fe].type == EdgeType::BOARDED_TRANSIT) {
                            next_f = graph.edges[fe].target_node;
                            te = graph.edges[fe].payload;
                            break;
                        }
                    }
                    if (next_f == INVALID_IDX) {
                        break;
                    }
                    if (hop == 1) {
                        first_te = te;
                    }
                    const uint32_t next_stop = graph.nodes[next_f].stop_idx;
                    if (end_stops.contains(next_stop)) {
                        for (uint32_t ae = graph.first_edge[next_f]; ae < graph.first_edge[next_f + 1]; ++ae) {
                            if (graph.edges[ae].type == EdgeType::ALIGHT) {
                                matched_hops = hop;
                                matched_to_stop = next_stop;
                                break;
                            }
                        }
                        if (matched_hops > 0) {
                            break;
                        }
                    }
                    cur_f = next_f;
                }

                if (matched_hops == 0 || first_te == INVALID_IDX) {
                    continue;
                }

                scan_board_window(
                    graph,
                    params,
                    first_te,
                    ready_at_s,
                    max_dep,
                    nullptr,
                    [&](uint32_t c0_idx, int32_t shift, int64_t dep) {
                        uint32_t c_end = c0_idx;
                        int64_t arr = effective_arr(graph, params.delays, c0_idx, shift);
                        for (uint32_t step = 1; step < matched_hops; ++step) {
                            c_end = graph.connections[c_end].next_conn_idx;
                            if (c_end == INVALID_IDX) {
                                return;
                            }
                            arr = std::max(arr, effective_arr(graph, params.delays, c_end, shift));
                        }
                        if (graph.connections[c_end].can_alight == 0 || arr > latest_arr) {
                            return;
                        }

                        const uint32_t trip_int = graph.connections[c0_idx].trip_internal_id;
                        if (leg.trip_internal_id != INVALID_IDX
                                ? (trip_int == leg.trip_internal_id)
                                : (graph.trip_ids[trip_int] == leg.trip_id)) {
                            return;
                        }
                        ++total_count;

                        const std::string& r_id = graph.route_ids[r_idx];
                        if (r_id == leg.route_id) {
                            return;
                        }

                        const std::string& r_short = graph.route_short_names[r_idx];
                        LegAlternative alt;
                        alt.route_id = r_id;
                        alt.route_short_name = r_short.empty() ? r_id : r_short;
                        alt.trip_id = (trip_int < graph.trip_base_ids.size() && !graph.trip_base_ids[trip_int].empty())
                            ? graph.trip_base_ids[trip_int]
                            : graph.trip_ids[trip_int];
                        alt.trip_headsign = graph.trip_headsigns[trip_int];
                        alt.mode_bit = f0_node.mode_bit;
                        alt.from_stop_idx = s_idx;
                        alt.to_stop_idx = matched_to_stop;
                        alt.departure_sec = dep;
                        alt.arrival_sec = arr;
                        if (params.delays) {
                            alt.dep_delay_sec = params.delays->values[c0_idx].dep_delay_sec;
                            alt.arr_delay_sec = params.delays->values[c_end].arr_delay_sec;
                        }

                        auto existing = best_per_route.find(r_idx);
                        if (existing == best_per_route.end() ||
                            alt.arrival_sec < existing->second.arrival_sec ||
                            (alt.arrival_sec == existing->second.arrival_sec &&
                             alt.departure_sec < existing->second.departure_sec)) {
                            best_per_route[r_idx] = std::move(alt);
                        }
                    }
                );
            }
        }

        std::vector<LegAlternative> sorted_alts;
        sorted_alts.reserve(best_per_route.size());
        for (auto& [_, alt] : best_per_route) {
            sorted_alts.push_back(std::move(alt));
        }
        std::sort(
            sorted_alts.begin(),
            sorted_alts.end(),
            [](const LegAlternative& a, const LegAlternative& b) {
                if (a.arrival_sec != b.arrival_sec) {
                    return a.arrival_sec < b.arrival_sec;
                }
                if (a.departure_sec != b.departure_sec) {
                    return a.departure_sec < b.departure_sec;
                }
                return a.route_short_name < b.route_short_name;
            }
        );
        if (sorted_alts.size() > query.max_leg_alternatives) {
            sorted_alts.resize(query.max_leg_alternatives);
        }
        leg.alternatives = std::move(sorted_alts);
        leg.total_alternatives_in_window = total_count;
    }
}

void block_route_by_id_or_short(
    const TransitGraph& graph,
    const std::string& id_or_short,
    std::vector<uint8_t>& blocked
) {
    for (size_t r = 0; r < graph.route_ids.size(); ++r) {
        if (graph.route_ids[r] == id_or_short ||
            (!graph.route_short_names[r].empty() && graph.route_short_names[r] == id_or_short)) {
            blocked[r] = 1;
        }
    }
}

} // namespace

void RouterWorkspace::prepare_state_arrays(size_t total_states) {
    if (seen_epoch.size() < total_states) {
        seen_epoch.assign(total_states, 0);
        closed_epoch.assign(total_states, 0);
        best_g.assign(total_states, 0);
        best_arr.assign(total_states, 0);
        best_walk.assign(total_states, 0);
        best_conn.assign(total_states, INVALID_IDX);
        best_day_shift.assign(total_states, 0);
        parent_state.assign(total_states, INVALID_IDX);
        parent_edge_type.assign(total_states, 0);
    }
}

void RouterWorkspace::prepare_stop_arrays(uint32_t num_stops, size_t num_routes, size_t num_trips) {
    if (stop_heur_epoch.size() < num_stops) {
        stop_heur_epoch.assign(num_stops, 0);
        stop_heur_val.assign(num_stops, 0);
    }
    if (is_target_stop.size() < num_stops) {
        is_target_stop.assign(num_stops, 0);
    }
    if (blocked_routes.size() < num_routes) {
        blocked_routes.assign(num_routes, 0);
    }
    if (blocked_first_trips.size() < num_trips) {
        blocked_first_trips.assign(num_trips, 0);
    }
}

std::string current_local_date_iso() {
    const std::tm tm_now = get_local_tm();
    char buf[32];
    if (std::strftime(buf, sizeof(buf), "%Y-%m-%d", &tm_now) == 0) {
        return "1970-01-01";
    }
    return std::string(buf);
}

uint32_t current_local_time_sec() {
    const std::tm tm_now = get_local_tm();
    return static_cast<uint32_t>(tm_now.tm_hour * 3600 + tm_now.tm_min * 60 + tm_now.tm_sec);
}

std::string weekday_name_pl(uint8_t weekday) {
    switch (weekday) {
        case 0: return "Niedziela";
        case 1: return "Poniedzialek";
        case 2: return "Wtorek";
        case 3: return "Sroda";
        case 4: return "Czwartek";
        case 5: return "Piatek";
        case 6: return "Sobota";
        default: return "Nieznany";
    }
}

ResolvedEndpointInfo TransitRouter::resolve_stop(
    const TransitGraph& graph,
    const std::string& stop_query,
    bool expand_group
) {
    ResolvedEndpointInfo info;
    if (stop_query.empty()) {
        return info;
    }

    // 1. Dokładne dopasowanie po GTFS stop_id
    auto id_it = graph.stop_id_to_idx.find(stop_query);
    if (id_it != graph.stop_id_to_idx.end()) {
        const uint32_t s_idx = id_it->second;
        const uint32_t g_id = graph.stop_group_id[s_idx];
        info.ok = true;
        if (expand_group) {
            info.stops = expand_group_stops(graph, g_id);
            info.matched_label = graph.group_names[g_id] + " (grupa z " + stop_query + ")";
        } else {
            info.stops.push_back(s_idx);
            info.matched_label = graph.stop_names[s_idx].empty() ? stop_query : graph.stop_names[s_idx];
        }
        return info;
    }

    const std::string norm_q = normalize_stop_query(stop_query);
    if (norm_q.empty()) {
        return info;
    }
    const std::string stem_q = canonical_stop_stem(stop_query);

    // 2a. Dokładne dopasowanie po znormalizowanej nazwie zespołu przystankowego
    auto grp_it = graph.normalized_name_to_groups.find(norm_q);
    if (grp_it != graph.normalized_name_to_groups.end() && !grp_it->second.empty()) {
        const uint32_t g_id = pick_best_group_candidate(graph, grp_it->second);
        info.ok = true;
        info.stops = expand_group_stops(graph, g_id);
        info.matched_label = graph.group_names[g_id];
        return info;
    }

    // 2b. Dokładne dopasowanie po kanonicznym rdzeniu nazwy (np. "Rondo Wiatraczna" -> "Wiatraczna", "Warszawa Centralna" -> "Dw. Centralny")
    if (!stem_q.empty()) {
        auto stem_it = graph.canonical_stem_to_groups.find(stem_q);
        if (stem_it != graph.canonical_stem_to_groups.end() && !stem_it->second.empty()) {
            const uint32_t g_id = pick_best_group_candidate(graph, stem_it->second);
            info.ok = true;
            info.stops = expand_group_stops(graph, g_id);
            info.matched_label = graph.group_names[g_id];
            return info;
        }
    }

    // 3. Dopasowanie "<nazwa przystanku> <numer słupka>" (np. "Centrum 04" lub "Rondo Wiatraczna 03")
    const size_t last_space = norm_q.rfind(' ');
    if (last_space != std::string::npos && last_space + 1 < norm_q.size()) {
        const std::string base_part = norm_q.substr(0, last_space);
        const std::string code_part = strip_leading_zeros(norm_q.substr(last_space + 1));
        const std::string base_stem = canonical_stop_stem(base_part);

        const std::vector<uint32_t>* candidate_groups = nullptr;
        auto base_it = graph.normalized_name_to_groups.find(base_part);
        if (base_it != graph.normalized_name_to_groups.end() && !base_it->second.empty()) {
            candidate_groups = &base_it->second;
        } else if (!base_stem.empty()) {
            auto stem_it = graph.canonical_stem_to_groups.find(base_stem);
            if (stem_it != graph.canonical_stem_to_groups.end() && !stem_it->second.empty()) {
                candidate_groups = &stem_it->second;
            }
        }

        std::vector<uint32_t> matched_stops;
        if (candidate_groups != nullptr) {
            for (uint32_t g_id : *candidate_groups) {
                for (uint32_t pos = graph.group_first_stop[g_id]; pos < graph.group_first_stop[g_id + 1]; ++pos) {
                    const uint32_t s = graph.group_stop_indices[pos];
                    const std::string sc = strip_leading_zeros(normalize_stop_query(graph.stop_codes[s]));
                    std::string id_tail;
                    if (graph.stop_ids[s].size() >= 2) {
                        id_tail = strip_leading_zeros(graph.stop_ids[s].substr(graph.stop_ids[s].size() - 2));
                    }
                    if ((!sc.empty() && sc == code_part) || (!id_tail.empty() && id_tail == code_part)) {
                        matched_stops.push_back(s);
                    }
                }
            }
        }
        if (!matched_stops.empty()) {
            info.ok = true;
            if (expand_group) {
                const uint32_t g_id = graph.stop_group_id[matched_stops.front()];
                info.stops = expand_group_stops(graph, g_id);
                info.matched_label = graph.group_names[g_id] + " (grupa)";
            } else {
                info.stops = std::move(matched_stops);
                info.matched_label = stop_query;
            }
            return info;
        }
    }

    // 4. Fallback: dopasowanie prefiksowe, tokenowe lub podciąg nazwy / rdzenia grupy
    std::vector<uint32_t> prefix_matches;
    std::vector<uint32_t> token_matches;
    std::vector<uint32_t> substr_matches;
    const std::string stripped_q = strip_leading_metro_str(norm_q);

    for (uint32_t g = 0; g < graph.num_stop_groups; ++g) {
        const std::string gn = normalize_stop_query(graph.group_names[g]);
        const std::string gn_stripped = strip_leading_metro_str(gn);
        const std::string gstem = canonical_stop_stem(graph.group_names[g]);
        if (gn.rfind(norm_q, 0) == 0 ||
            gn_stripped.rfind(stripped_q, 0) == 0 ||
            (!stem_q.empty() && gstem.rfind(stem_q, 0) == 0)) {
            prefix_matches.push_back(g);
        } else if ((!stem_q.empty() && all_tokens_match(stem_q, gstem)) ||
                   all_tokens_match(norm_q, gn)) {
            token_matches.push_back(g);
        } else if (gn.find(norm_q) != std::string::npos ||
                   gn_stripped.find(stripped_q) != std::string::npos ||
                   (!stem_q.empty() && gstem.find(stem_q) != std::string::npos)) {
            substr_matches.push_back(g);
        }
    }

    const auto& chosen_pool = !prefix_matches.empty()
        ? prefix_matches
        : (!token_matches.empty() ? token_matches : substr_matches);
    if (!chosen_pool.empty()) {
        const uint32_t g_id = pick_best_group_candidate(graph, chosen_pool);
        info.ok = true;
        info.stops = expand_group_stops(graph, g_id);
        info.matched_label = graph.group_names[g_id];
        return info;
    }

    // 5. Brak trafienia: wygeneruj do 5 najbliższych podpowiedzi
    for (const auto& cand : search_stops(graph, stop_query, 5)) {
        info.suggestions.push_back(cand.group_name);
    }
    return info;
}

std::vector<StopSearchResult> TransitRouter::search_stops(
    const TransitGraph& graph,
    const std::string& query,
    size_t limit
) {
    std::vector<StopSearchResult> results;
    if (limit == 0 || graph.num_stop_groups == 0) {
        return results;
    }

    bool has_any_active = false;
    for (uint8_t act : graph.stop_is_active) {
        if (act != 0) {
            has_any_active = true;
            break;
        }
    }

    const std::string norm_q = normalize_stop_query(query);
    const std::string stem_q = canonical_stop_stem(query);
    const auto q_tokens = split_norm_tokens(stem_q.empty() ? norm_q : stem_q);

    struct RankedGroup {
        int score = 0;
        bool is_warsaw = false;
        uint32_t active_count = 0;
        uint32_t total_count = 0;
        uint32_t group_id = 0;
        std::string town_name;
    };
    std::vector<RankedGroup> ranked;

    for (uint32_t g = 0; g < graph.num_stop_groups; ++g) {
        const uint32_t begin = graph.group_first_stop[g];
        const uint32_t end = graph.group_first_stop[g + 1];
        const uint32_t total_cnt = end - begin;
        uint32_t active_cnt = 0;
        bool is_warsaw = false;
        std::string best_town;

        for (uint32_t pos = begin; pos < end; ++pos) {
            const uint32_t s = graph.group_stop_indices[pos];
            if (s < graph.stop_is_active.size() && graph.stop_is_active[s] != 0) {
                ++active_cnt;
            }
            const std::string& town = graph.stop_towns[s];
            if (!town.empty()) {
                if (normalize_stop_query(town) == "warszawa") {
                    is_warsaw = true;
                    best_town = town;
                } else if (best_town.empty()) {
                    best_town = town;
                }
            }
        }
        if (has_any_active && active_cnt == 0) {
            continue;
        }

        int score = 0;
        if (norm_q.empty()) {
            score = 100;
        } else {
            const std::string gn = normalize_stop_query(graph.group_names[g]);
            const std::string gstem = canonical_stop_stem(graph.group_names[g]);
            if (gn == norm_q) {
                score = 11000;
            } else if (!stem_q.empty() && gstem == stem_q) {
                score = 10000;
            } else if (gn.rfind(norm_q, 0) == 0 || (!stem_q.empty() && gstem.rfind(stem_q, 0) == 0)) {
                score = 8000;
            } else if (all_tokens_match(norm_q, gn) || (!stem_q.empty() && all_tokens_match(stem_q, gstem))) {
                score = 6500;
            } else if (gn.find(norm_q) != std::string::npos ||
                       (!stem_q.empty() && gstem.find(stem_q) != std::string::npos)) {
                score = 5000;
            } else if (norm_q.find(gn) != std::string::npos ||
                       (!gstem.empty() && stem_q.find(gstem) != std::string::npos)) {
                score = 4000;
            } else {
                // Dopasowanie częściowych tokenów oraz rozmyty Levenshtein dla literówek
                int matched_tok = 0;
                const auto h_tokens = split_norm_tokens(gstem);
                for (std::string_view qt : q_tokens) {
                    for (std::string_view ht : h_tokens) {
                        if (ht == qt || (qt.size() >= 3 && ht.find(qt) != std::string_view::npos)) {
                            ++matched_tok;
                            break;
                        }
                    }
                }
                if (matched_tok > 0) {
                    score = 3200 + matched_tok * 300;
                } else if (!stem_q.empty() && !gstem.empty()) {
                    const size_t max_d = (stem_q.size() >= 7) ? 2 : 1;
                    const size_t ed = levenshtein_bounded(stem_q, gstem, max_d);
                    if (ed <= max_d) {
                        score = 3000 - static_cast<int>(ed) * 600;
                    } else {
                        const size_t pref = common_prefix_len(stem_q, gstem);
                        if (pref >= 4) {
                            score = 1500 + static_cast<int>(pref) * 100;
                        }
                    }
                }
            }
        }

        if (score > 0) {
            ranked.push_back(RankedGroup{
                .score = score,
                .is_warsaw = is_warsaw,
                .active_count = active_cnt,
                .total_count = total_cnt,
                .group_id = g,
                .town_name = best_town
            });
        }
    }

    std::sort(
        ranked.begin(),
        ranked.end(),
        [&](const RankedGroup& a, const RankedGroup& b) {
            if (a.score != b.score) {
                return a.score > b.score;
            }
            if (a.is_warsaw != b.is_warsaw) {
                return a.is_warsaw > b.is_warsaw;
            }
            if (a.active_count != b.active_count) {
                return a.active_count > b.active_count;
            }
            if (a.total_count != b.total_count) {
                return a.total_count > b.total_count;
            }
            return graph.group_names[a.group_id] < graph.group_names[b.group_id];
        }
    );

    if (ranked.size() > limit) {
        ranked.resize(limit);
    }

    results.reserve(ranked.size());
    for (const RankedGroup& rg : ranked) {
        StopSearchResult item;
        item.group_id = rg.group_id;
        item.group_name = graph.group_names[rg.group_id];
        item.town_name = rg.town_name;
        item.active_stop_count = rg.active_count;
        item.total_stop_count = rg.total_count;

        const uint32_t begin = graph.group_first_stop[rg.group_id];
        const uint32_t end = graph.group_first_stop[rg.group_id + 1];
        for (uint32_t pos = begin; pos < end; ++pos) {
            const uint32_t s = graph.group_stop_indices[pos];
            const bool is_act = (s < graph.stop_is_active.size() && graph.stop_is_active[s] != 0);
            if (is_act && item.sample_stop_ids.size() < 4) {
                item.sample_stop_ids.push_back(graph.stop_ids[s]);
            }
            for (uint32_t e = graph.first_edge[s]; e < graph.first_edge[s + 1]; ++e) {
                const Edge& edge = graph.edges[e];
                if (edge.type == EdgeType::BOARD) {
                    item.modes_mask |= graph.nodes[edge.target_node].mode_bit;
                }
            }
        }
        if (item.sample_stop_ids.empty()) {
            for (uint32_t pos = begin; pos < end && item.sample_stop_ids.size() < 4; ++pos) {
                item.sample_stop_ids.push_back(graph.stop_ids[graph.group_stop_indices[pos]]);
            }
        }
        results.push_back(std::move(item));
    }
    return results;
}

RoutingResponse TransitRouter::find_routes(
    const TransitGraph& graph,
    const RouteQuery& query,
    const DelaySnapshot* delays,
    RouterWorkspace* external_ws
) {
    const auto t_start = std::chrono::steady_clock::now();

    RoutingResponse response;
    if (delays != nullptr &&
        (delays->graph_version != graph.version || delays->values.size() != graph.connections.size())) {
        response.ok = false;
        response.error_message = "Niezgodny DelaySnapshot (wersja grafu lub rozmiar connections)";
        return response;
    }

    response.effective_date = query.date.empty() ? current_local_date_iso() : query.date;
    response.effective_departure_sec = (query.departure_time_sec < 0)
        ? current_local_time_sec()
        : static_cast<uint32_t>(query.departure_time_sec);

    std::chrono::sys_days target_sd{};
    if (!parse_iso_date(response.effective_date, &target_sd, &response.weekday)) {
        response.ok = false;
        response.error_message = "Niepoprawny format daty (oczekiwano YYYY-MM-DD): " + response.effective_date;
        return response;
    }

    response.resolved_origin = resolve_stop(graph, query.from_stop, query.expand_stop_groups);
    if (!response.resolved_origin.ok) {
        response.ok = false;
        response.error_message = "Nie znaleziono przystanku poczatkowego: " + query.from_stop
            + format_suggestions_suffix(response.resolved_origin.suggestions);
        return response;
    }

    response.resolved_destination = resolve_stop(graph, query.to_stop, query.expand_stop_groups);
    if (!response.resolved_destination.ok) {
        response.ok = false;
        response.error_message = "Nie znaleziono przystanku koncowego: " + query.to_stop
            + format_suggestions_suffix(response.resolved_destination.suggestions);
        return response;
    }

    RouterWorkspace local_ws;
    RouterWorkspace& ws = external_ws ? *external_ws : local_ws;
    ws.prepare_stop_arrays(graph.num_stops, graph.route_ids.size(), graph.trip_ids.size());

    SearchParamsInternal params;
    params.origin_stops = response.resolved_origin.stops;
    params.destination_stops = response.resolved_destination.stops;
    params.query_dep_sec = static_cast<int64_t>(response.effective_departure_sec);
    params.allowed_modes_mask = query.allowed_modes_mask;
    params.max_transfers = std::min<uint8_t>(query.max_transfers, 10);
    params.min_transfer_sec = query.min_transfer_sec;
    params.max_walk_sec = query.max_walk_sec;
    params.transfer_penalty_sec = query.transfer_penalty_sec;
    params.use_astar = query.use_astar;
    params.pareto_horizon_sec = (query.max_results > 1) ? kMaxExtraArrivalSec : 0;
    params.delays = delays;
    params.v_max_mps = ((query.allowed_modes_mask & (MODE_METRO | MODE_RAIL)) != 0)
        ? kMaxSpeedRailOrMetroMps
        : kMaxSpeedSurfaceMps;

    // Dobór rozkładów dla D-1, D, D+1 z rozpoznaniem dnia tygodnia i fallbackiem
    const std::string prev_date = format_sys_days_iso(target_sd - std::chrono::days{1});
    const std::string next_date = format_sys_days_iso(target_sd + std::chrono::days{1});
    const bool prev_all = resolve_service_mask_for_date(graph, prev_date, ws.active_services_prev, nullptr, nullptr);
    const bool curr_all = resolve_service_mask_for_date(
        graph, response.effective_date, ws.active_services_curr,
        &response.matched_calendar_date, &response.calendar_fallback_used
    );
    const bool next_all = resolve_service_mask_for_date(graph, next_date, ws.active_services_next, nullptr, nullptr);

    params.days[0] = CalendarDaySet{-86400, &ws.active_services_prev, prev_all};
    params.days[1] = CalendarDaySet{0, &ws.active_services_curr, curr_all};
    params.days[2] = CalendarDaySet{86400, &ws.active_services_next, next_all};
    params.num_days = 3;

    std::fill(ws.blocked_routes.begin(), ws.blocked_routes.end(), 0);

    // Przebieg 1: główny front Pareto
    SinglePassResult pass1 = run_layered_astar_pass(graph, params, ws);
    ++response.stats.search_passes;
    response.stats.states_settled += pass1.states_settled;
    response.stats.edges_relaxed += pass1.edges_relaxed;

    std::vector<Journey> collected;
    std::unordered_set<std::string> seen_signatures;
    auto add_journey = [&](Journey&& j, JourneyTag tag) -> bool {
        if (!seen_signatures.insert(build_trip_signature(j)).second) {
            return false;
        }
        j.tag = tag;
        collected.push_back(std::move(j));
        return true;
    };

    int64_t fastest_arr = kInfCost;
    int64_t fastest_dep = kInfCost;
    bool has_fastest_transit = false;

    for (auto& j : pass1.pareto_journeys) {
        populate_leg_alternatives(graph, query, params, j);
        if (j.tag != JourneyTag::WALK_ONLY && !has_fastest_transit) {
            fastest_arr = j.arrival_sec;
            fastest_dep = j.departure_sec;
            has_fastest_transit = true;
            add_journey(std::move(j), JourneyTag::FASTEST);
        } else if (j.tag == JourneyTag::WALK_ONLY) {
            add_journey(std::move(j), JourneyTag::WALK_ONLY);
        } else {
            add_journey(std::move(j), j.transfers == 0 ? JourneyTag::DIRECT : JourneyTag::FEWER_TRANSFERS);
        }
    }

    // Przebieg 2+: alternatywne korytarze (kumulatywnie blokujemy główne linie z już znalezionych korytarzy)
    if (query.max_results > 1 && has_fastest_transit && collected.size() < query.max_results) {
        const size_t corridor_budget = (query.max_results <= 4) ? 1 : ((query.max_results <= 7) ? 2 : 3);
        const auto& primary = collected.front();
        size_t t_legs = 0;
        for (const auto& leg : primary.legs) {
            if (leg.type == LegType::TRANSIT) {
                ++t_legs;
                block_route_by_id_or_short(graph, leg.route_id, ws.blocked_routes);
                for (const auto& alt : leg.alternatives) {
                    block_route_by_id_or_short(graph, alt.route_id, ws.blocked_routes);
                }
            }
        }

        for (size_t c_pass = 0; c_pass < corridor_budget && collected.size() < query.max_results; ++c_pass) {
            SearchParamsInternal pass2_params = params;
            pass2_params.pareto_horizon_sec = 0;
            SinglePassResult pass2 = run_layered_astar_pass(graph, pass2_params, ws);
            ++response.stats.search_passes;
            response.stats.states_settled += pass2.states_settled;
            response.stats.edges_relaxed += pass2.edges_relaxed;

            auto has_valid_corridor = [&]() {
                for (const auto& cj : pass2.pareto_journeys) {
                    if (cj.tag != JourneyTag::WALK_ONLY && cj.arrival_sec <= fastest_arr + kMaxExtraArrivalSec) {
                        return true;
                    }
                }
                return false;
            };

            if (c_pass == 0 && !has_valid_corridor() && t_legs == 1) {
                std::fill(ws.blocked_routes.begin(), ws.blocked_routes.end(), 0);
                for (const auto& leg : primary.legs) {
                    if (leg.type == LegType::TRANSIT) {
                        block_route_by_id_or_short(graph, leg.route_id, ws.blocked_routes);
                    }
                }
                pass2 = run_layered_astar_pass(graph, pass2_params, ws);
                ++response.stats.search_passes;
                response.stats.states_settled += pass2.states_settled;
                response.stats.edges_relaxed += pass2.edges_relaxed;
            }

            bool added_corridor = false;
            for (auto& j : pass2.pareto_journeys) {
                if (j.tag != JourneyTag::WALK_ONLY && j.arrival_sec <= fastest_arr + kMaxExtraArrivalSec) {
                    populate_leg_alternatives(graph, query, params, j);
                    for (const auto& leg : j.legs) {
                        if (leg.type == LegType::TRANSIT) {
                            block_route_by_id_or_short(graph, leg.route_id, ws.blocked_routes);
                        }
                    }
                    if (add_journey(std::move(j), JourneyTag::ALTERNATIVE_CORRIDOR)) {
                        added_corridor = true;
                        break;
                    }
                }
            }
            if (!added_corridor) {
                break;
            }
        }
    }

    // Przebieg 3+: późniejsze odjazdy (z blokowaniem już użytych kursów startowych, aby nie gonić ich pieszo)
    if (query.max_results > 1 && has_fastest_transit) {
        std::fill(ws.blocked_routes.begin(), ws.blocked_routes.end(), 0);
        std::fill(ws.blocked_first_trips.begin(), ws.blocked_first_trips.end(), 0);
        auto mark_first_trip = [&](const Journey& j) {
            for (const auto& leg : j.legs) {
                if (leg.type == LegType::TRANSIT) {
                    uint32_t t_idx = leg.trip_internal_id;
                    if (t_idx == INVALID_IDX) {
                        auto t_it = graph.trip_id_to_internal.find(leg.trip_id);
                        if (t_it != graph.trip_id_to_internal.end()) {
                            t_idx = t_it->second;
                        }
                    }
                    if (t_idx < ws.blocked_first_trips.size()) {
                        ws.blocked_first_trips[t_idx] = 1;
                    }
                    break;
                }
            }
        };
        for (const auto& j : collected) {
            mark_first_trip(j);
        }

        int64_t cursor_dep = fastest_dep + 60;
        const uint32_t max_next_passes = std::min<uint32_t>(query.max_results, 16);

        for (uint32_t p = 0; p < max_next_passes && collected.size() < query.max_results; ++p) {
            if (cursor_dep > params.query_dep_sec + 7200) {
                break;
            }
            SearchParamsInternal next_params = params;
            next_params.query_dep_sec = cursor_dep;
            next_params.pareto_horizon_sec = 0;
            next_params.filter_blocked_first_trips = true;

            SinglePassResult pass_t = run_layered_astar_pass(graph, next_params, ws);
            ++response.stats.search_passes;
            response.stats.states_settled += pass_t.states_settled;
            response.stats.edges_relaxed += pass_t.edges_relaxed;

            int64_t next_jump_dep = cursor_dep + 180;
            bool added_any = false;
            for (auto& j : pass_t.pareto_journeys) {
                if (j.tag == JourneyTag::WALK_ONLY) {
                    continue;
                }
                if (j.departure_sec >= cursor_dep) {
                    next_jump_dep = std::max(next_jump_dep, j.departure_sec + 120);
                }
                populate_leg_alternatives(graph, query, next_params, j);
                mark_first_trip(j);
                if (add_journey(std::move(j), JourneyTag::NEXT_DEPARTURE)) {
                    added_any = true;
                    break;
                }
            }
            if (!added_any && pass_t.pareto_journeys.empty()) {
                break;
            }
            cursor_dep = next_jump_dep;
        }
    }

    std::sort(
        collected.begin(),
        collected.end(),
        [](const Journey& a, const Journey& b) {
            auto rank = [](JourneyTag t) -> int {
                switch (t) {
                    case JourneyTag::FASTEST: return 0;
                    case JourneyTag::DIRECT:
                    case JourneyTag::FEWER_TRANSFERS: return 1;
                    case JourneyTag::ALTERNATIVE_CORRIDOR: return 2;
                    case JourneyTag::NEXT_DEPARTURE: return 3;
                    case JourneyTag::WALK_ONLY: return 4;
                }
                return 5;
            };
            if (rank(a.tag) != rank(b.tag)) {
                return rank(a.tag) < rank(b.tag);
            }
            return a.arrival_sec != b.arrival_sec
                ? a.arrival_sec < b.arrival_sec
                : a.generalized_cost_sec < b.generalized_cost_sec;
        }
    );

    if (collected.size() > query.max_results) {
        collected.resize(query.max_results);
    }
    response.journeys = std::move(collected);

    const auto t_end = std::chrono::steady_clock::now();
    response.stats.elapsed_ms = std::chrono::duration<double, std::milli>(t_end - t_start).count();
    return response;
}

std::string format_time_hms(int64_t seconds_from_midnight) {
    const bool negative = seconds_from_midnight < 0;
    const int64_t abs_sec = negative ? -seconds_from_midnight : seconds_from_midnight;
    std::ostringstream oss;
    if (negative) {
        oss << "-";
    }
    oss << std::setfill('0') << std::setw(2) << (abs_sec / 3600) << ":"
        << std::setw(2) << ((abs_sec % 3600) / 60) << ":"
        << std::setw(2) << (abs_sec % 60);
    return oss.str();
}

std::string mode_bit_to_name(uint8_t mode_bit) {
    switch (mode_bit) {
        case MODE_TRAM: return "TRAM";
        case MODE_METRO: return "METRO";
        case MODE_RAIL: return "RAIL";
        case MODE_BUS: return "BUS";
        default: return "UNKNOWN";
    }
}

std::string journey_tag_to_string(JourneyTag tag) {
    switch (tag) {
        case JourneyTag::FASTEST: return "FASTEST";
        case JourneyTag::DIRECT: return "DIRECT";
        case JourneyTag::FEWER_TRANSFERS: return "FEWER_TRANSFERS";
        case JourneyTag::ALTERNATIVE_CORRIDOR: return "ALTERNATIVE_CORRIDOR";
        case JourneyTag::NEXT_DEPARTURE: return "NEXT_DEPARTURE";
        case JourneyTag::WALK_ONLY: return "WALK_ONLY";
    }
    return "FASTEST";
}

std::string format_routing_response_text(
    const TransitGraph& graph,
    const RouteQuery& query,
    const RoutingResponse& response
) {
    (void)graph;
    std::ostringstream oss;
    oss << "=== Opti-Transit Route Search ===\n";
    if (!response.ok) {
        oss << "BLAD: " << response.error_message << "\n";
        return oss.str();
    }

    oss << "Start: " << response.resolved_origin.matched_label
        << " (" << response.resolved_origin.stops.size() << " slupkow)\n"
        << "Cel:   " << response.resolved_destination.matched_label
        << " (" << response.resolved_destination.stops.size() << " slupkow)\n"
        << "Data:  " << response.effective_date << " (" << weekday_name_pl(response.weekday) << ")";
    if (response.calendar_fallback_used) {
        oss << " [rozklad z " << response.matched_calendar_date << "]";
    }
    oss << " | Odjazd od: " << format_time_hms(response.effective_departure_sec)
        << " | Max przesiadek: " << static_cast<int>(query.max_transfers) << "\n"
        << "Czas obliczen: " << std::fixed << std::setprecision(2) << response.stats.elapsed_ms << " ms"
        << " (przebiegi=" << response.stats.search_passes
        << ", stany=" << response.stats.states_settled << ")\n";

    if (response.journeys.empty()) {
        oss << "\nBrak polaczen spelniajacych zadane kryteria.\n";
        return oss.str();
    }

    for (size_t i = 0; i < response.journeys.size(); ++i) {
        const Journey& j = response.journeys[i];
        oss << "\n[" << (i + 1) << "] [" << journey_tag_to_string(j.tag) << "] "
            << format_time_hms(j.departure_sec) << " -> " << format_time_hms(j.arrival_sec)
            << " (" << (j.total_duration_sec / 60) << " min " << (j.total_duration_sec % 60) << " s"
            << ", przesiadki: " << j.transfers
            << ", spacer: " << j.total_walk_sec << " s)\n";

        for (const auto& leg : j.legs) {
            if (leg.type == LegType::WALK) {
                oss << "    WALK   " << format_time_hms(leg.departure_sec)
                    << " -> " << format_time_hms(leg.arrival_sec)
                    << " | " << leg.from_stop_name << " (" << leg.from_stop_id << ")"
                    << " -> " << leg.to_stop_name << " (" << leg.to_stop_id << ")"
                    << " [" << leg.duration_sec << " s]\n";
            } else {
                oss << "    " << std::left << std::setw(6) << mode_bit_to_name(leg.mode_bit)
                    << " linia " << leg.route_short_name;
                if (!leg.trip_headsign.empty()) {
                    oss << " (-> " << leg.trip_headsign << ")";
                }
                oss << " | " << format_time_hms(leg.departure_sec)
                    << " -> " << format_time_hms(leg.arrival_sec)
                    << " | " << (leg.from_stop_name.empty() ? leg.from_stop_id : leg.from_stop_name)
                    << " [" << leg.from_stop_id << "]"
                    << " -> " << (leg.to_stop_name.empty() ? leg.to_stop_id : leg.to_stop_name)
                    << " [" << leg.to_stop_id << "]"
                    << " (" << leg.num_stops_passed << " odc.)\n";

                if (!leg.alternatives.empty()) {
                    oss << "           alternatywy na tym odcinku: ";
                    for (size_t a = 0; a < leg.alternatives.size(); ++a) {
                        if (a > 0) {
                            oss << ", ";
                        }
                        oss << leg.alternatives[a].route_short_name << " ("
                            << format_time_hms(leg.alternatives[a].departure_sec) << "->"
                            << format_time_hms(leg.alternatives[a].arrival_sec) << ")";
                    }
                    if (leg.total_alternatives_in_window > leg.alternatives.size()) {
                        oss << " [+" << (leg.total_alternatives_in_window - leg.alternatives.size())
                            << " kolejnych kursow]";
                    }
                    oss << "\n";
                }
            }
        }
    }
    return oss.str();
}

std::string format_routing_response_json(
    const TransitGraph& graph,
    const RouteQuery& query,
    const RoutingResponse& response
) {
    (void)graph;
    (void)query;
    std::ostringstream oss;
    oss << "{\n"
        << "  \"ok\": " << (response.ok ? "true" : "false") << ",\n"
        << "  \"error_message\": \"" << json_escape(response.error_message) << "\",\n"
        << "  \"effective_date\": \"" << json_escape(response.effective_date) << "\",\n"
        << "  \"weekday\": \"" << json_escape(weekday_name_pl(response.weekday)) << "\",\n"
        << "  \"matched_calendar_date\": \"" << json_escape(response.matched_calendar_date) << "\",\n"
        << "  \"calendar_fallback_used\": " << (response.calendar_fallback_used ? "true" : "false") << ",\n"
        << "  \"effective_departure\": \"" << format_time_hms(response.effective_departure_sec) << "\",\n"
        << "  \"origin_label\": \"" << json_escape(response.resolved_origin.matched_label) << "\",\n"
        << "  \"origin_stop_count\": " << response.resolved_origin.stops.size() << ",\n"
        << "  \"destination_label\": \"" << json_escape(response.resolved_destination.matched_label) << "\",\n"
        << "  \"destination_stop_count\": " << response.resolved_destination.stops.size() << ",\n"
        << "  \"stats\": {\n"
        << "    \"elapsed_ms\": " << std::fixed << std::setprecision(3) << response.stats.elapsed_ms << ",\n"
        << "    \"search_passes\": " << response.stats.search_passes << ",\n"
        << "    \"states_settled\": " << response.stats.states_settled << ",\n"
        << "    \"edges_relaxed\": " << response.stats.edges_relaxed << "\n"
        << "  },\n"
        << "  \"journeys\": [\n";

    for (size_t ji = 0; ji < response.journeys.size(); ++ji) {
        const Journey& j = response.journeys[ji];
        oss << "    {\n"
            << "      \"tag\": \"" << journey_tag_to_string(j.tag) << "\",\n"
            << "      \"departure\": \"" << format_time_hms(j.departure_sec) << "\",\n"
            << "      \"arrival\": \"" << format_time_hms(j.arrival_sec) << "\",\n"
            << "      \"duration_sec\": " << j.total_duration_sec << ",\n"
            << "      \"walk_sec\": " << j.total_walk_sec << ",\n"
            << "      \"transfers\": " << j.transfers << ",\n"
            << "      \"legs\": [\n";

        for (size_t li = 0; li < j.legs.size(); ++li) {
            const RouteLeg& l = j.legs[li];
            oss << "        {\n"
                << "          \"type\": \"" << (l.type == LegType::WALK ? "WALK" : "TRANSIT") << "\",\n"
                << "          \"mode\": \"" << (l.type == LegType::WALK ? "WALK" : mode_bit_to_name(l.mode_bit)) << "\",\n"
                << "          \"route_short_name\": \"" << json_escape(l.route_short_name) << "\",\n"
                << "          \"trip_id\": \"" << json_escape(l.trip_id) << "\",\n"
                << "          \"headsign\": \"" << json_escape(l.trip_headsign) << "\",\n"
                << "          \"from_stop_id\": \"" << json_escape(l.from_stop_id) << "\",\n"
                << "          \"from_stop_name\": \"" << json_escape(l.from_stop_name) << "\",\n"
                << "          \"to_stop_id\": \"" << json_escape(l.to_stop_id) << "\",\n"
                << "          \"to_stop_name\": \"" << json_escape(l.to_stop_name) << "\",\n"
                << "          \"departure\": \"" << format_time_hms(l.departure_sec) << "\",\n"
                << "          \"arrival\": \"" << format_time_hms(l.arrival_sec) << "\",\n"
                << "          \"duration_sec\": " << l.duration_sec << ",\n"
                << "          \"stops_passed\": " << l.num_stops_passed << ",\n"
                << "          \"total_alternatives_in_window\": " << l.total_alternatives_in_window << ",\n"
                << "          \"alternatives\": [";
            for (size_t ai = 0; ai < l.alternatives.size(); ++ai) {
                if (ai > 0) {
                    oss << ", ";
                }
                oss << "{\"route\": \"" << json_escape(l.alternatives[ai].route_short_name)
                    << "\", \"departure\": \"" << format_time_hms(l.alternatives[ai].departure_sec)
                    << "\", \"arrival\": \"" << format_time_hms(l.alternatives[ai].arrival_sec) << "\"}";
            }
            oss << "]\n        }" << (li + 1 < j.legs.size() ? "," : "") << "\n";
        }
        oss << "      ]\n    }" << (ji + 1 < response.journeys.size() ? "," : "") << "\n";
    }
    oss << "  ]\n}\n";
    return oss.str();
}

std::string format_modes_mask_list(uint8_t mask) {
    std::string out;
    auto add = [&](std::string_view m) {
        if (!out.empty()) {
            out += ",";
        }
        out.append(m);
    };
    if (mask & MODE_METRO) add("METRO");
    if (mask & MODE_RAIL) add("RAIL");
    if (mask & MODE_TRAM) add("TRAM");
    if (mask & MODE_BUS) add("BUS");
    return out.empty() ? "-" : out;
}

std::string format_stop_search_text(
    const std::string& query,
    const std::vector<StopSearchResult>& results
) {
    std::ostringstream oss;
    oss << "=== Wyszukiwanie przystankow: \"" << query << "\" (" << results.size() << ") ===\n";
    if (results.empty()) {
        oss << "Brak pasujacych zespolow przystankowych.\n";
        return oss.str();
    }
    for (size_t i = 0; i < results.size(); ++i) {
        const auto& r = results[i];
        oss << "  " << (i + 1) << ". " << r.group_name;
        if (!r.town_name.empty()) {
            oss << " [" << r.town_name << "]";
        }
        oss << " | slupki: " << r.active_stop_count << "/" << r.total_stop_count
            << " | tryby: " << format_modes_mask_list(r.modes_mask)
            << " | id: ";
        for (size_t j = 0; j < r.sample_stop_ids.size(); ++j) {
            if (j > 0) oss << ",";
            oss << r.sample_stop_ids[j];
        }
        oss << "\n";
    }
    return oss.str();
}

std::string format_stop_search_json(
    const std::string& query,
    const std::vector<StopSearchResult>& results
) {
    std::ostringstream oss;
    oss << "{\n"
        << "  \"query\": \"" << json_escape(query) << "\",\n"
        << "  \"count\": " << results.size() << ",\n"
        << "  \"results\": [\n";
    for (size_t i = 0; i < results.size(); ++i) {
        const auto& r = results[i];
        oss << "    {\n"
            << "      \"group_id\": " << r.group_id << ",\n"
            << "      \"name\": \"" << json_escape(r.group_name) << "\",\n"
            << "      \"town_name\": \"" << json_escape(r.town_name) << "\",\n"
            << "      \"active_stops\": " << r.active_stop_count << ",\n"
            << "      \"total_stops\": " << r.total_stop_count << ",\n"
            << "      \"modes\": \"" << format_modes_mask_list(r.modes_mask) << "\",\n"
            << "      \"sample_stop_ids\": [";
        for (size_t j = 0; j < r.sample_stop_ids.size(); ++j) {
            if (j > 0) oss << ", ";
            oss << "\"" << json_escape(r.sample_stop_ids[j]) << "\"";
        }
        oss << "]\n    }" << (i + 1 < results.size() ? "," : "") << "\n";
    }
    oss << "  ]\n}\n";
    return oss.str();
}

CliRouteArgs parse_cli_route_args(int argc, const char* const* argv) {
    CliRouteArgs args;
    auto need_val = [&](int& i, const std::string& flag) -> std::string {
        if (i + 1 >= argc) {
            args.error = "Brak wartosci dla flagi: " + flag;
            return "";
        }
        return std::string(argv[++i]);
    };

    auto parse_int_val = [&](const std::string& raw, const std::string& flag, int* out) -> bool {
        try {
            size_t parsed_chars = 0;
            const int val = std::stoi(raw, &parsed_chars);
            if (parsed_chars != raw.size()) {
                args.error = "Niepoprawna wartosc liczbowa dla " + flag + ": " + raw;
                return false;
            }
            *out = val;
            return true;
        } catch (const std::exception&) {
            args.error = "Niepoprawna wartosc liczbowa dla " + flag + ": " + raw;
            return false;
        }
    };

    for (int i = 1; i < argc; ++i) {
        const std::string flag = argv[i];
        if (flag == "--help" || flag == "-h") {
            args.help_requested = true;
            return args;
        } else if (flag == "--interactive" || flag == "-i") {
            args.interactive = true;
        } else if (flag == "--serve") {
            args.serve_http = true;
        } else if (flag == "--port") {
            int p = 0;
            if (!parse_int_val(need_val(i, flag), flag, &p) || p < 1 || p > 65535) {
                if (args.error.empty()) {
                    args.error = "--port musi byc z zakresu 1..65535";
                }
                return args;
            }
            args.http_port = static_cast<uint16_t>(p);
        } else if (flag == "--json") {
            args.output_json = true;
        } else if (flag == "--dijkstra") {
            args.query.use_astar = false;
        } else if (flag == "--no-group") {
            args.query.expand_stop_groups = false;
        } else if (flag == "--from") {
            args.query.from_stop = need_val(i, flag);
            args.run_route = true;
        } else if (flag == "--to") {
            args.query.to_stop = need_val(i, flag);
            args.run_route = true;
        } else if (flag == "--find-stop" || flag == "--search") {
            args.find_stop_query = need_val(i, flag);
        } else if (flag == "--date") {
            args.query.date = need_val(i, flag);
        } else if (flag == "--time") {
            const std::string t_str = need_val(i, flag);
            try {
                args.query.departure_time_sec = static_cast<int32_t>(
                    GraphBuilder::parse_gtfs_time(t_str.size() == 5 ? t_str + ":00" : t_str)
                );
            } catch (const std::exception&) {
                args.error = "Niepoprawny format --time (uzyj HH:MM lub HH:MM:SS): " + t_str;
                return args;
            }
        } else if (flag == "--max-transfers") {
            int v = 0;
            if (!parse_int_val(need_val(i, flag), flag, &v) || v < 0 || v > 10) {
                if (args.error.empty()) {
                    args.error = "--max-transfers musi byc z zakresu 0..10";
                }
                return args;
            }
            args.query.max_transfers = static_cast<uint8_t>(v);
        } else if (flag == "--max-results") {
            int v = 0;
            if (!parse_int_val(need_val(i, flag), flag, &v)) {
                return args;
            }
            args.query.max_results = static_cast<uint32_t>(std::max(1, v));
        } else if (flag == "--min-transfer-sec") {
            int v = 0;
            if (!parse_int_val(need_val(i, flag), flag, &v)) {
                return args;
            }
            args.query.min_transfer_sec = static_cast<uint32_t>(std::max(0, v));
        } else if (flag == "--max-walk-sec") {
            int v = 0;
            if (!parse_int_val(need_val(i, flag), flag, &v)) {
                return args;
            }
            args.query.max_walk_sec = static_cast<uint32_t>(std::max(0, v));
        } else if (flag == "--exclude") {
            std::stringstream ss(need_val(i, flag));
            std::string item;
            while (std::getline(ss, item, ',')) {
                const std::string norm = normalize_stop_query(item);
                if (norm == "tram") {
                    args.query.allowed_modes_mask &= static_cast<uint8_t>(~MODE_TRAM);
                } else if (norm == "metro") {
                    args.query.allowed_modes_mask &= static_cast<uint8_t>(~MODE_METRO);
                } else if (norm == "rail" || norm == "kolej" || norm == "skm") {
                    args.query.allowed_modes_mask &= static_cast<uint8_t>(~MODE_RAIL);
                } else if (norm == "bus" || norm == "autobus") {
                    args.query.allowed_modes_mask &= static_cast<uint8_t>(~MODE_BUS);
                } else if (!norm.empty()) {
                    args.error = "Nieznany typ transportu w --exclude: " + item;
                    return args;
                }
            }
        } else {
            args.error = "Nieznana opcja CLI: " + flag;
            return args;
        }

        if (!args.error.empty()) {
            return args;
        }
    }

    if (args.run_route && (args.query.from_stop.empty() || args.query.to_stop.empty())) {
        args.error = "Podaj jednoczesnie --from oraz --to";
    }
    return args;
}

std::string cli_usage_text() {
    return
        "Uzycie:\n"
        "  opti_graph_builder_cli [opcje wyszukiwania trasy]\n\n"
        "Bez podania --from/--to lub --interactive program laduje graf z DB i wypisuje statystyki.\n\n"
        "Opcje wyszukiwania:\n"
        "  --from <id|nazwa>          Przystanek poczatkowy (np. '701304', 'Centrum', 'Lotnisko Chopina')\n"
        "  --to <id|nazwa>            Przystanek koncowy\n"
        "  --find-stop <fraza>        Wyszukaj oficjalne nazwy zespołów przystankowych w grafie (alias: --search)\n"
        "  --date <YYYY-MM-DD>        Data podrozy (domyslnie biezaca data + rozpoznanie dnia tygodnia)\n"
        "  --time <HH:MM[:SS]>        Godzina odjazdu (domyslnie aktualna godzina systemowa)\n"
        "  --max-transfers <0..10>    Maksymalna liczba przesiadek (domyslnie 3)\n"
        "  --exclude <lista>          Wykluczone srodki: tram,metro,rail,bus (np. --exclude rail,metro)\n"
        "  --max-results <N>          Liczba proponowanych tras (domyslnie 4)\n"
        "  --min-transfer-sec <S>     Dodatkowy bufor przesiadkowy w sekundach (domyslnie 0)\n"
        "  --max-walk-sec <S>         Maksymalny laczny czas spaceru (domyslnie 1200)\n"
        "  --no-group                 Nie rozwijaj stop_id na caly zespol przystankowy\n"
        "  --dijkstra                 Wylacz heurystyke A* (czysta Dijkstra)\n"
        "  --json                     Wynik w formacie JSON\n"
        "  --interactive              Tryb interaktywny (laduje graf raz, przyjmuje zapytania ze stdin)\n"
        "  --serve                    Uruchom serwer HTTP REST (/health, /route, /stops/search, /reload)\n"
        "  --port <1..65535>          Port serwera HTTP (domyslnie $PORT lub 8081)\n";
}

} // namespace opti::routing
