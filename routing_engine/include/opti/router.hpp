#pragma once

#include "opti/graph.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace opti::routing {

struct RouteQuery {
    std::string from_stop;          // nazwa przystanku (np. "Centrum", "Centrum 04") lub stop_id
    std::string to_stop;
    bool expand_stop_groups = true; // domyślnie rozwija na cały zespół przystankowy

    // Data "YYYY-MM-DD" (puste "" => bieżąca lokalna data systemowa)
    std::string date;
    // Czas odjazdu w sekundach od północy (< 0 => bieżąca lokalna godzina systemowa)
    int32_t departure_time_sec = -1;

    // Filtry tras
    uint8_t allowed_modes_mask = MODE_TRAM | MODE_METRO | MODE_RAIL | MODE_BUS;
    uint8_t max_transfers = 3;
    uint32_t min_transfer_sec = 0;
    uint32_t max_walk_sec = 1200;
    uint32_t transfer_penalty_sec = 180;

    // Opcje wyszukiwania
    bool use_astar = true;
    uint32_t max_results = 4;
    uint32_t max_leg_alternatives = 5;
    uint32_t leg_alternatives_window_sec = 600;
};

struct LegAlternative {
    std::string route_id;
    std::string route_short_name;
    std::string trip_id;
    std::string trip_headsign;
    uint8_t mode_bit = 0;
    uint32_t from_stop_idx = 0;
    uint32_t to_stop_idx = 0;
    int64_t departure_sec = 0;
    int64_t arrival_sec = 0;
    int16_t dep_delay_sec = 0;
    int16_t arr_delay_sec = 0;
};

enum class LegType : uint8_t {
    WALK = 0,
    TRANSIT = 1
};

struct RouteLeg {
    LegType type = LegType::WALK;
    uint8_t mode_bit = 0;

    uint32_t from_stop_idx = 0;
    uint32_t to_stop_idx = 0;
    std::string from_stop_id;
    std::string from_stop_name;
    std::string from_stop_code;
    std::string to_stop_id;
    std::string to_stop_name;
    std::string to_stop_code;

    int64_t departure_sec = 0;
    int64_t arrival_sec = 0;
    int16_t dep_delay_sec = 0;
    int16_t arr_delay_sec = 0;
    uint32_t duration_sec = 0;

    // Pola wypełnione dla LegType::TRANSIT
    std::string route_id;
    std::string route_short_name;
    std::string trip_id;
    std::string trip_headsign;
    uint32_t trip_internal_id = INVALID_IDX;
    uint32_t num_stops_passed = 0;

    // Równoległe linie jadące tym samym korytarzem w krótkim oknie czasowym
    std::vector<LegAlternative> alternatives;
    uint32_t total_alternatives_in_window = 0;
};

enum class JourneyTag : uint8_t {
    FASTEST = 0,
    DIRECT = 1,
    FEWER_TRANSFERS = 2,
    ALTERNATIVE_CORRIDOR = 3,
    NEXT_DEPARTURE = 4,
    WALK_ONLY = 5
};

struct Journey {
    JourneyTag tag = JourneyTag::FASTEST;
    int64_t departure_sec = 0;
    int64_t arrival_sec = 0;
    uint32_t total_duration_sec = 0;
    uint32_t total_walk_sec = 0;
    uint32_t transfers = 0;
    int64_t generalized_cost_sec = 0;
    std::vector<RouteLeg> legs;
};

struct SearchStats {
    uint64_t states_settled = 0;
    uint64_t edges_relaxed = 0;
    uint32_t search_passes = 0;
    double elapsed_ms = 0.0;
};

struct ResolvedEndpointInfo {
    bool ok = false;
    std::string matched_label;
    std::vector<uint32_t> stops;
    std::vector<std::string> suggestions;
};

struct StopSearchResult {
    uint32_t group_id = 0;
    std::string group_name;
    std::string town_name;
    uint32_t active_stop_count = 0;
    uint32_t total_stop_count = 0;
    uint8_t modes_mask = 0;
    std::vector<std::string> sample_stop_ids;
};

struct RoutingResponse {
    bool ok = true;
    std::string error_message;
    std::string effective_date;
    std::string matched_calendar_date;
    uint8_t weekday = 0; // 0 = Niedziela, 1 = Poniedziałek, ..., 6 = Sobota
    bool calendar_fallback_used = false;
    uint32_t effective_departure_sec = 0;

    ResolvedEndpointInfo resolved_origin;
    ResolvedEndpointInfo resolved_destination;
    std::vector<Journey> journeys;
    SearchStats stats;
};

// Bufor wielokrotnego użytku z mechanizmem epok (brak kosztownego memset między zapytaniami)
struct RouterWorkspace {
    uint32_t epoch = 0;
    uint32_t heur_epoch = 0;

    std::vector<uint32_t> seen_epoch;
    std::vector<uint32_t> closed_epoch;
    std::vector<int64_t> best_g;
    std::vector<int64_t> best_arr;
    std::vector<uint32_t> best_walk;
    std::vector<uint32_t> best_conn;
    std::vector<int32_t> best_day_shift;
    std::vector<uint32_t> parent_state;
    std::vector<uint8_t> parent_edge_type;

    std::vector<uint32_t> stop_heur_epoch;
    std::vector<int64_t> stop_heur_val;

    std::vector<uint8_t> active_services_prev;
    std::vector<uint8_t> active_services_curr;
    std::vector<uint8_t> active_services_next;

    std::vector<uint8_t> blocked_routes;
    std::vector<uint8_t> blocked_first_trips;
    std::vector<uint8_t> is_target_stop;

    void prepare_state_arrays(size_t total_states);
    void prepare_stop_arrays(uint32_t num_stops, size_t num_routes, size_t num_trips = 0);
};

class TransitRouter {
public:
    static ResolvedEndpointInfo resolve_stop(
        const TransitGraph& graph,
        const std::string& stop_query,
        bool expand_group = true
    );

    static std::vector<StopSearchResult> search_stops(
        const TransitGraph& graph,
        const std::string& query,
        size_t limit = 15
    );

    static RoutingResponse find_routes(
        const TransitGraph& graph,
        const RouteQuery& query,
        const DelaySnapshot* delays = nullptr,
        RouterWorkspace* workspace = nullptr
    );
};

// Pomocnicze funkcje czasu i daty systemowej
std::string current_local_date_iso();
uint32_t current_local_time_sec();
std::string weekday_name_pl(uint8_t weekday);

// Formatowanie czasu w sekundach (obsługuje wartości ujemne oraz >= 86400)
std::string format_time_hms(int64_t seconds_from_midnight);
std::string mode_bit_to_name(uint8_t mode_bit);
std::string journey_tag_to_string(JourneyTag tag);

// Formatowanie odpowiedzi tekstowej (styl Jakdojade) i JSON
std::string format_routing_response_text(
    const TransitGraph& graph,
    const RouteQuery& query,
    const RoutingResponse& response
);
std::string format_routing_response_json(
    const TransitGraph& graph,
    const RouteQuery& query,
    const RoutingResponse& response
);
std::string format_stop_search_text(
    const std::string& query,
    const std::vector<StopSearchResult>& results
);
std::string format_stop_search_json(
    const std::string& query,
    const std::vector<StopSearchResult>& results
);

// Parser parametrów CLI używany przez main.cpp (wspierany też w testach jednostkowych)
struct CliRouteArgs {
    bool run_route = false;
    bool interactive = false;
    bool output_json = false;
    bool help_requested = false;
    bool serve_http = false;
    uint16_t http_port = 0;
    std::string find_stop_query;
    RouteQuery query;
    std::string error;
};

CliRouteArgs parse_cli_route_args(int argc, const char* const* argv);
std::string cli_usage_text();

} // namespace opti::routing
