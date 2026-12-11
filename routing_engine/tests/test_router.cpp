#include "opti/graph_builder.hpp"
#include "opti/router.hpp"

#include <cassert>
#include <iostream>
#include <iterator>
#include <random>
#include <string>
#include <vector>

using namespace opti::routing;

namespace {

std::string to_hms(uint32_t sec) {
    return format_time_hms(static_cast<int64_t>(sec));
}

void test_stop_group_expansion_and_no_group_flag() {
    GtfsDataset ds;
    ds.stops = {
        {"metro-centrum-1", 52.2300, 21.0100, "Metro Centrum", "01", "ST_MC", "Warszawa"},
        {"metro-centrum-4", 52.2306, 21.0108, "Metro Centrum", "04", "ST_MC", "Warszawa"},
        {"przystanek-alfa-1", 52.2500, 21.0300, "Przystanek Alfa", "01", "ST_ALFA", "Warszawa"},
        {"przystanek-alfa-3", 52.2508, 21.0309, "Przystanek Alfa", "03", "ST_ALFA", "Warszawa"},
        {"szkolna-pias", 52.0730, 21.0260, "Szkolna", "01", "", "Piaseczno"},
        {"szkolna-leg", 52.3980, 20.9310, "Szkolna", "01", "", "Legionowo"},
    };
    ds.routes = {
        {"M1", "M1", 1},
        {"175", "175", 3},
    };
    ds.trips = {
        {"T_FAST", "M1", "WK", 0, "Przystanek Alfa"},
        {"T_SLOW", "175", "WK", 0, "Przystanek Alfa"},
    };
    ds.stop_times = {
        {"T_FAST", 1, "metro-centrum-1", "08:05:00", "08:05:00", 0, 0},
        {"T_FAST", 2, "przystanek-alfa-3", "08:11:00", "08:11:00", 0, 0},
        {"T_SLOW", 1, "metro-centrum-4", "08:02:00", "08:02:00", 0, 0},
        {"T_SLOW", 2, "przystanek-alfa-1", "08:25:00", "08:25:00", 0, 0},
    };
    ds.calendar_dates = {{"WK", "2026-12-04", 1}};

    TransitGraph g = GraphBuilder::build(ds);
    assert(g.validate());

    RouteQuery q;
    q.from_stop = "metro-centrum-4";
    q.to_stop = "przystanek-alfa-1";
    q.date = "2026-12-04";
    q.departure_time_sec = 8 * 3600;

    RoutingResponse resp = TransitRouter::find_routes(g, q);
    assert(resp.ok);
    assert(!resp.journeys.empty());
    assert(resp.resolved_origin.stops.size() == 2);
    assert(resp.resolved_destination.stops.size() == 2);
    const Journey& best = resp.journeys.front();
    assert(best.legs.size() == 1);
    assert(best.legs[0].from_stop_id == "metro-centrum-1");
    assert(best.legs[0].to_stop_id == "przystanek-alfa-3");
    assert(best.legs[0].route_short_name == "M1");

    // Z wylaczona ekspansja grupy (--no-group) musi pojechac dokladnie z -4 na -1
    RouteQuery q_strict = q;
    q_strict.expand_stop_groups = false;
    q_strict.max_walk_sec = 0;
    RoutingResponse resp_strict = TransitRouter::find_routes(g, q_strict);
    assert(resp_strict.ok);
    assert(!resp_strict.journeys.empty());
    assert(resp_strict.journeys.front().legs[0].from_stop_id == "metro-centrum-4");
    assert(resp_strict.journeys.front().legs[0].to_stop_id == "przystanek-alfa-1");
    assert(resp_strict.journeys.front().legs[0].route_short_name == "175");
}

void test_stop_resolution_variants() {
    GtfsDataset ds;
    ds.stops = {
        {"700101", 52.2350, 21.0080, "Metro Świętokrzyska", "01", "ST_SW", "Warszawa"},
        {"700102", 52.2354, 21.0086, "Metro Świętokrzyska", "02", "ST_SW", "Warszawa"},
        {"700201", 52.2200, 21.0150, "Metro Politechnika", "01", "ST_POL", "Warszawa"},
    };
    ds.routes = {{"M1", "M1", 1}};
    ds.trips = {{"T1", "M1", "WK", 0, "Kabaty"}};
    ds.stop_times = {
        {"T1", 1, "700101", "09:00:00", "09:00:00", 0, 0},
        {"T1", 2, "700201", "09:04:00", "09:04:00", 0, 0},
    };
    ds.calendar_dates = {{"WK", "2026-12-04", 1}};

    TransitGraph g = GraphBuilder::build(ds);
    assert(g.validate());

    assert(TransitRouter::resolve_stop(g, "Metro Świętokrzyska").stops.size() == 2);
    assert(TransitRouter::resolve_stop(g, "metro swietokrzyska").stops.size() == 2);
    assert(TransitRouter::resolve_stop(g, "swietokrzyska").stops.size() == 2);
    assert(TransitRouter::resolve_stop(g, "Politechnika").stops.size() == 1);
    assert(TransitRouter::resolve_stop(g, "Metro Świętokrzyska 02", false).stops.size() == 1);
    assert(TransitRouter::resolve_stop(g, "Metro Świętokrzyska 2", false).stops[0] == g.stop_id_to_idx.at("700102"));
}

void test_one_stop_dense_corridor_grouping() {
    GtfsDataset ds;
    ds.stops = {
        {"100101", 52.2300, 21.0100, "Centrum", "01", "ST_C", "Warszawa"},
        {"100103", 52.2305, 21.0105, "Centrum", "03", "ST_C", "Warszawa"},
        {"100201", 52.2315, 21.0180, "Krucza", "01", "ST_K", "Warszawa"},
        {"100203", 52.2318, 21.0183, "Krucza", "03", "ST_K", "Warszawa"},
    };

    std::vector<std::string> bus_lines = {"111", "116", "128", "175", "503", "518"};
    std::vector<std::string> tram_lines = {"7", "9"};
    for (const auto& l : bus_lines) {
        ds.routes.push_back({l, l, 3});
    }
    for (const auto& l : tram_lines) {
        ds.routes.push_back({l, l, 0});
    }

    for (size_t i = 0; i < bus_lines.size(); ++i) {
        const std::string tid = "TB_" + bus_lines[i];
        ds.trips.push_back({tid, bus_lines[i], "WK", 0, "Krucza"});
        const uint32_t dep = 8 * 3600 + 60 + static_cast<uint32_t>(i) * 45;
        ds.stop_times.push_back({tid, 1, "100101", to_hms(dep), to_hms(dep), 0, 0});
        ds.stop_times.push_back({tid, 2, "100201", to_hms(dep + 90), to_hms(dep + 90), 0, 0});
    }
    for (size_t i = 0; i < tram_lines.size(); ++i) {
        const std::string tid = "TT_" + tram_lines[i];
        ds.trips.push_back({tid, tram_lines[i], "WK", 0, "Krucza"});
        const uint32_t dep = 8 * 3600 + 80 + static_cast<uint32_t>(i) * 60;
        ds.stop_times.push_back({tid, 1, "100103", to_hms(dep), to_hms(dep), 0, 0});
        ds.stop_times.push_back({tid, 2, "100203", to_hms(dep + 85), to_hms(dep + 85), 0, 0});
    }
    ds.calendar_dates = {{"WK", "2026-12-04", 1}};

    TransitGraph g = GraphBuilder::build(ds);
    assert(g.validate());

    RouteQuery q;
    q.from_stop = "Centrum";
    q.to_stop = "Krucza";
    q.date = "2026-12-04";
    q.departure_time_sec = 8 * 3600;
    q.max_results = 4;
    q.max_leg_alternatives = 5;

    RoutingResponse resp = TransitRouter::find_routes(g, q);
    assert(resp.ok);
    assert(!resp.journeys.empty());

    const Journey& main_j = resp.journeys.front();
    assert(main_j.tag == JourneyTag::FASTEST);
    assert(main_j.legs.size() == 1);
    assert(main_j.legs[0].alternatives.size() == 5);
    assert(main_j.legs[0].total_alternatives_in_window == 7);
    assert(resp.journeys.size() <= 4);
}

void test_mode_filtering() {
    GtfsDataset ds;
    ds.stops = {
        {"A", 52.2300, 21.0100, "Start", "01", "", "Warszawa"},
        {"B", 52.2800, 21.0500, "Koniec", "01", "", "Warszawa"},
    };
    ds.routes = {
        {"M1", "M1", 1},
        {"S1", "S1", 2},
        {"9", "9", 0},
        {"503", "503", 3},
    };
    ds.trips = {
        {"T_M1", "M1", "WK", 0, "B"},
        {"T_S1", "S1", "WK", 0, "B"},
        {"T_9", "9", "WK", 0, "B"},
        {"T_503", "503", "WK", 0, "B"},
    };
    ds.stop_times = {
        {"T_M1", 1, "A", "08:00:00", "08:00:00", 0, 0},
        {"T_M1", 2, "B", "08:05:00", "08:05:00", 0, 0},
        {"T_S1", 1, "A", "08:00:00", "08:00:00", 0, 0},
        {"T_S1", 2, "B", "08:08:00", "08:08:00", 0, 0},
        {"T_9", 1, "A", "08:00:00", "08:00:00", 0, 0},
        {"T_9", 2, "B", "08:12:00", "08:12:00", 0, 0},
        {"T_503", 1, "A", "08:00:00", "08:00:00", 0, 0},
        {"T_503", 2, "B", "08:16:00", "08:16:00", 0, 0},
    };
    ds.calendar_dates = {{"WK", "2026-12-04", 1}};

    TransitGraph g = GraphBuilder::build(ds);

    RouteQuery q;
    q.from_stop = "Start";
    q.to_stop = "Koniec";
    q.date = "2026-12-04";
    q.departure_time_sec = 8 * 3600;
    q.max_results = 1;

    assert(TransitRouter::find_routes(g, q).journeys[0].legs[0].route_short_name == "M1");

    q.allowed_modes_mask = MODE_TRAM | MODE_RAIL | MODE_BUS;
    assert(TransitRouter::find_routes(g, q).journeys[0].legs[0].route_short_name == "S1");

    q.allowed_modes_mask = MODE_TRAM | MODE_BUS;
    assert(TransitRouter::find_routes(g, q).journeys[0].legs[0].route_short_name == "9");

    q.allowed_modes_mask = MODE_BUS;
    assert(TransitRouter::find_routes(g, q).journeys[0].legs[0].route_short_name == "503");

    q.allowed_modes_mask = 0;
    assert(TransitRouter::find_routes(g, q).journeys.empty());
}

void test_transfer_limits_and_pareto_front() {
    GtfsDataset ds;
    ds.stops = {
        {"S0", 52.2000, 21.0000, "S0", "01", "", "Warszawa"},
        {"S1", 52.2200, 21.0200, "S1", "01", "", "Warszawa"},
        {"S2", 52.2400, 21.0400, "S2", "01", "", "Warszawa"},
        {"S3", 52.2600, 21.0600, "S3", "01", "", "Warszawa"},
    };
    ds.routes = {
        {"DIRECT", "DIRECT", 3},
        {"L1", "L1", 3},
        {"L2", "L2", 1},
        {"L3", "L3", 3},
        {"L12", "L12", 3},
    };
    ds.trips = {
        {"TD", "DIRECT", "WK", 0, "S3"},
        {"T1", "L1", "WK", 0, "S1"},
        {"T2", "L2", "WK", 0, "S2"},
        {"T3", "L3", "WK", 0, "S3"},
        {"T12", "L12", "WK", 0, "S3"},
    };
    ds.stop_times = {
        {"TD", 1, "S0", "08:00:00", "08:00:00", 0, 0},
        {"TD", 2, "S3", "08:35:00", "08:35:00", 0, 0},
        {"T1", 1, "S0", "08:00:00", "08:00:00", 0, 0},
        {"T1", 2, "S1", "08:04:00", "08:04:00", 0, 0},
        {"T2", 1, "S1", "08:06:00", "08:06:00", 0, 0},
        {"T2", 2, "S2", "08:10:00", "08:10:00", 0, 0},
        {"T3", 1, "S2", "08:12:00", "08:12:00", 0, 0},
        {"T3", 2, "S3", "08:15:00", "08:15:00", 0, 0},
        {"T12", 1, "S1", "08:06:00", "08:06:00", 0, 0},
        {"T12", 2, "S3", "08:22:00", "08:22:00", 0, 0},
    };
    ds.calendar_dates = {{"WK", "2026-12-04", 1}};

    TransitGraph g = GraphBuilder::build(ds);

    RouteQuery q;
    q.from_stop = "S0";
    q.to_stop = "S3";
    q.date = "2026-12-04";
    q.departure_time_sec = 8 * 3600;
    q.max_results = 5;

    q.max_transfers = 0;
    RoutingResponse r0 = TransitRouter::find_routes(g, q);
    assert(r0.journeys.size() == 1);
    assert(r0.journeys[0].transfers == 0);
    assert(r0.journeys[0].arrival_sec == 8 * 3600 + 35 * 60);

    q.max_transfers = 1;
    RoutingResponse r1 = TransitRouter::find_routes(g, q);
    assert(r1.journeys.size() == 2);
    assert(r1.journeys[0].transfers == 1 && r1.journeys[0].arrival_sec == 8 * 3600 + 22 * 60);
    assert(r1.journeys[1].transfers == 0 && r1.journeys[1].arrival_sec == 8 * 3600 + 35 * 60);

    q.max_transfers = 2;
    RoutingResponse r2 = TransitRouter::find_routes(g, q);
    assert(r2.journeys.size() == 3);
    assert(r2.journeys[0].transfers == 2 && r2.journeys[0].arrival_sec == 8 * 3600 + 15 * 60);
    assert(r2.journeys[1].transfers == 1 && r2.journeys[1].arrival_sec == 8 * 3600 + 22 * 60);
    assert(r2.journeys[2].transfers == 0 && r2.journeys[2].arrival_sec == 8 * 3600 + 35 * 60);
}

void test_midnight_calendar_pickup_and_delays() {
    GtfsDataset ds;
    ds.stops = {
        {"N1", 52.2300, 21.0100, "N1", "01", "", "Warszawa"},
        {"N2", 52.2400, 21.0200, "N2", "01", "", "Warszawa"},
        {"N3", 52.2500, 21.0300, "N3", "01", "", "Warszawa"},
    };
    ds.routes = {
        {"N44", "N44", 3},
        {"N99", "N99", 3},
    };
    ds.trips = {
        {"T_NIGHT_PREV", "N44", "SVC_PREV", 0, "N3"},
        {"T_NO_PICKUP", "N99", "SVC_CURR", 0, "N3"},
        {"T_CURR_ALT", "N99", "SVC_CURR", 0, "N3"},
    };
    ds.stop_times = {
        {"T_NIGHT_PREV", 1, "N1", "24:25:00", "24:25:00", 0, 0},
        {"T_NIGHT_PREV", 2, "N2", "24:32:00", "24:32:00", 0, 0},
        {"T_NIGHT_PREV", 3, "N3", "24:40:00", "24:40:00", 0, 0},
        {"T_NO_PICKUP", 1, "N1", "00:21:00", "00:21:00", 1, 0},
        {"T_NO_PICKUP", 2, "N3", "00:30:00", "00:30:00", 0, 0},
        {"T_CURR_ALT", 1, "N1", "00:35:00", "00:35:00", 0, 0},
        {"T_CURR_ALT", 2, "N3", "00:50:00", "00:50:00", 0, 0},
    };
    ds.calendar_dates = {
        {"SVC_PREV", "2026-12-03", 1},
        {"SVC_CURR", "2026-12-04", 1},
    };

    TransitGraph g = GraphBuilder::build(ds);
    assert(g.validate());

    RouteQuery q;
    q.from_stop = "N1";
    q.to_stop = "N3";
    q.date = "2026-12-04";
    q.departure_time_sec = 20 * 60;
    q.max_results = 1;

    RoutingResponse r_sched = TransitRouter::find_routes(g, q);
    assert(!r_sched.journeys.empty());
    assert(r_sched.journeys[0].legs[0].trip_id == "T_NIGHT_PREV");
    assert(r_sched.journeys[0].legs[0].departure_sec == 25 * 60);
    assert(r_sched.journeys[0].legs[0].arrival_sec == 40 * 60);

    DelaySnapshot delays;
    delays.graph_version = g.version;
    delays.values.resize(g.connections.size());
    const uint32_t night_id = g.trip_id_to_internal.at("T_NIGHT_PREV");
    for (uint32_t r = g.trip_first_ref[night_id]; r < g.trip_first_ref[night_id + 1]; ++r) {
        const uint32_t c_idx = g.trip_conn_indices[r];
        delays.values[c_idx].dep_delay_sec = 1200;
        delays.values[c_idx].arr_delay_sec = 1200;
    }

    RoutingResponse r_delayed = TransitRouter::find_routes(g, q, &delays);
    assert(!r_delayed.journeys.empty());
    assert(r_delayed.journeys[0].legs[0].trip_id == "T_CURR_ALT");
    assert(r_delayed.journeys[0].legs[0].arrival_sec == 50 * 60);
}

void test_default_local_datetime_and_weekday_calendar() {
    GtfsDataset ds;
    ds.stops = {
        {"A", 52.2300, 21.0100, "A", "01", "", "Warszawa"},
        {"B", 52.2500, 21.0300, "B", "01", "", "Warszawa"},
    };
    ds.routes = {
        {"R_WK", "100", 3},
        {"R_SAT", "200", 3},
        {"R_SUN", "300", 3},
        {"R_SAT_NIGHT", "N200", 3},
    };
    ds.trips = {
        {"T_WK", "R_WK", "SVC_WK", 0, "B"},
        {"T_SAT", "R_SAT", "SVC_SAT", 0, "B"},
        {"T_SUN", "R_SUN", "SVC_SUN", 0, "B"},
        {"T_SAT_NIGHT", "R_SAT_NIGHT", "SVC_SAT", 0, "B"},
    };
    ds.stop_times = {
        {"T_WK", 1, "A", "09:00:00", "09:00:00", 0, 0},
        {"T_WK", 2, "B", "09:10:00", "09:10:00", 0, 0},
        {"T_SAT", 1, "A", "09:00:00", "09:00:00", 0, 0},
        {"T_SAT", 2, "B", "09:12:00", "09:12:00", 0, 0},
        {"T_SUN", 1, "A", "09:00:00", "09:00:00", 0, 0},
        {"T_SUN", 2, "B", "09:15:00", "09:15:00", 0, 0},
        {"T_SAT_NIGHT", 1, "A", "24:25:00", "24:25:00", 0, 0},
        {"T_SAT_NIGHT", 2, "B", "24:40:00", "24:40:00", 0, 0},
    };
    ds.calendar_dates = {
        {"SVC_WK", "2026-11-30", 1},  // Poniedzialek
        {"SVC_SAT", "2026-12-05", 1}, // Sobota
        {"SVC_SUN", "2026-12-06", 1}, // Niedziela
    };

    TransitGraph g = GraphBuilder::build(ds);
    assert(g.validate());

    // 1. Domyslna biezaca data i godzina systemowa
    {
        RouteQuery q_now;
        q_now.from_stop = "A";
        q_now.to_stop = "B";
        const RoutingResponse r_now = TransitRouter::find_routes(g, q_now);
        assert(r_now.ok);
        assert(r_now.effective_date == current_local_date_iso());
        assert(r_now.effective_departure_sec <= 86400);
        assert(r_now.weekday <= 6);
    }

    // 2. Dokladna niedziela w kalendarzu (2026-12-06) -> linia 300, bez fallbacku
    {
        RouteQuery q;
        q.from_stop = "A";
        q.to_stop = "B";
        q.date = "2026-12-06";
        q.departure_time_sec = 8 * 3600 + 50 * 60;
        const RoutingResponse r = TransitRouter::find_routes(g, q);
        assert(r.ok && !r.journeys.empty());
        assert(r.weekday == 0);
        assert(!r.calendar_fallback_used);
        assert(r.matched_calendar_date == "2026-12-06");
        assert(r.journeys[0].legs[0].route_short_name == "300");
    }

    // 3. Przyszla niedziela spoza zakresu (2026-12-20) -> rozpoznaje niedziele -> fallback do 2026-12-06
    {
        RouteQuery q;
        q.from_stop = "A";
        q.to_stop = "B";
        q.date = "2026-12-20";
        q.departure_time_sec = 8 * 3600 + 50 * 60;
        const RoutingResponse r = TransitRouter::find_routes(g, q);
        assert(r.ok && !r.journeys.empty());
        assert(r.weekday == 0);
        assert(r.calendar_fallback_used);
        assert(r.matched_calendar_date == "2026-12-06");
        assert(r.journeys[0].legs[0].route_short_name == "300");
    }

    // 4. Przyszla sobota spoza zakresu (2026-12-19) -> linia 200
    {
        RouteQuery q;
        q.from_stop = "A";
        q.to_stop = "B";
        q.date = "2026-12-19";
        q.departure_time_sec = 8 * 3600 + 50 * 60;
        const RoutingResponse r = TransitRouter::find_routes(g, q);
        assert(r.ok && !r.journeys.empty());
        assert(r.weekday == 6);
        assert(r.calendar_fallback_used);
        assert(r.matched_calendar_date == "2026-12-05");
        assert(r.journeys[0].legs[0].route_short_name == "200");
    }

    // 5. Przyszla sroda (2026-12-16) -> rozklad dnia powszedniego (2026-11-30, linia 100)
    {
        RouteQuery q;
        q.from_stop = "A";
        q.to_stop = "B";
        q.date = "2026-12-16";
        q.departure_time_sec = 8 * 3600 + 50 * 60;
        const RoutingResponse r = TransitRouter::find_routes(g, q);
        assert(r.ok && !r.journeys.empty());
        assert(r.weekday == 3);
        assert(r.calendar_fallback_used);
        assert(r.matched_calendar_date == "2026-11-30");
        assert(r.journeys[0].legs[0].route_short_name == "100");
    }

    // 6. Noc z soboty na niedziele (2026-12-20 00:20) -> lapie sobotni kurs nocny 24:25 z D-1!
    {
        RouteQuery q;
        q.from_stop = "A";
        q.to_stop = "B";
        q.date = "2026-12-20";
        q.departure_time_sec = 20 * 60;
        const RoutingResponse r = TransitRouter::find_routes(g, q);
        assert(r.ok && !r.journeys.empty());
        assert(r.journeys[0].legs[0].route_short_name == "N200");
    }

    // 7. Feed tylko powszedni NIE moze podstawic dnia roboczego za niedziele!
    {
        GtfsDataset ds_wk_only = ds;
        ds_wk_only.calendar_dates = {{"SVC_WK", "2026-11-30", 1}};
        TransitGraph g_wk = GraphBuilder::build(ds_wk_only);

        RouteQuery q;
        q.from_stop = "A";
        q.to_stop = "B";
        q.date = "2026-12-06"; // Niedziela
        q.departure_time_sec = 8 * 3600;
        const RoutingResponse r = TransitRouter::find_routes(g_wk, q);
        assert(r.ok);
        assert(!r.calendar_fallback_used);
        assert(r.journeys.empty());
    }
}

void test_astar_dijkstra_equivalence_100_queries() {
    GtfsDataset ds;
    constexpr int kGrid = 8;
    for (int y = 0; y < kGrid; ++y) {
        for (int x = 0; x < kGrid; ++x) {
            const double lat = 52.20 + y * 0.004;
            const double lon = 21.00 + x * 0.006;
            const std::string g_name = "W_" + std::to_string(y) + "_" + std::to_string(x);
            ds.stops.push_back({
                "S_" + std::to_string(y) + "_" + std::to_string(x) + "_1",
                lat, lon, g_name, "01", "P_" + g_name, "Warszawa"
            });
            ds.stops.push_back({
                "S_" + std::to_string(y) + "_" + std::to_string(x) + "_2",
                lat + 0.0005, lon + 0.0007, g_name, "02", "P_" + g_name, "Warszawa"
            });
        }
    }

    for (int r = 0; r < kGrid; ++r) {
        ds.routes.push_back({"B_" + std::to_string(r), "B" + std::to_string(r), 3});
        ds.routes.push_back({"T_" + std::to_string(r), "T" + std::to_string(r), 0});
    }
    ds.routes.push_back({"M1", "M1", 1});
    ds.routes.push_back({"SKM", "S1", 2});

    int trip_seq = 0;
    for (int wave = 0; wave < 6; ++wave) {
        const uint32_t base_t = 7 * 3600 + static_cast<uint32_t>(wave) * 15 * 60;
        for (int y = 0; y < kGrid; ++y) {
            const std::string tid = "TB_" + std::to_string(++trip_seq);
            ds.trips.push_back({tid, "B_" + std::to_string(y), "WK", 0, "East"});
            for (int x = 0; x < kGrid; ++x) {
                const uint32_t t_arr = base_t + static_cast<uint32_t>(x) * 140 - (x > 0 && x % 4 == 0 ? 140 : 0);
                ds.stop_times.push_back({
                    tid, x + 1, "S_" + std::to_string(y) + "_" + std::to_string(x) + "_1",
                    to_hms(t_arr), to_hms(t_arr), 0, 0
                });
            }
        }
        for (int x = 0; x < kGrid; ++x) {
            const std::string tid = "TT_" + std::to_string(++trip_seq);
            ds.trips.push_back({tid, "T_" + std::to_string(x), "WK", 0, "North"});
            for (int y = 0; y < kGrid; ++y) {
                const uint32_t t_arr = base_t + 120 + static_cast<uint32_t>(y) * 130;
                ds.stop_times.push_back({
                    tid, y + 1, "S_" + std::to_string(y) + "_" + std::to_string(x) + "_2",
                    to_hms(t_arr), to_hms(t_arr), 0, 0
                });
            }
        }
        {
            const std::string tid = "TM_" + std::to_string(++trip_seq);
            ds.trips.push_back({tid, "M1", "WK", 0, "Diag"});
            for (int k = 0; k < kGrid; ++k) {
                const uint32_t t_arr = base_t + 60 + static_cast<uint32_t>(k) * 55;
                ds.stop_times.push_back({
                    tid, k + 1, "S_" + std::to_string(k) + "_" + std::to_string(k) + "_1",
                    to_hms(t_arr), to_hms(t_arr), 0, 0
                });
            }
        }
    }
    ds.calendar_dates = {{"WK", "2026-12-04", 1}};

    TransitGraph g = GraphBuilder::build(ds);
    assert(g.validate());

    std::mt19937 rng(42);
    std::uniform_int_distribution<int> coord_dist(0, kGrid - 1);
    std::uniform_int_distribution<uint32_t> time_dist(7 * 3600, 8 * 3600);
    std::uniform_int_distribution<int> trans_dist(0, 3);
    std::uniform_int_distribution<int> mode_dist(0, 2);

    RouterWorkspace ws;
    for (int i = 0; i < 100; ++i) {
        const int y1 = coord_dist(rng);
        const int x1 = coord_dist(rng);
        const int y2 = coord_dist(rng);
        const int x2 = coord_dist(rng);

        RouteQuery q;
        q.from_stop = "W_" + std::to_string(y1) + "_" + std::to_string(x1);
        q.to_stop = "W_" + std::to_string(y2) + "_" + std::to_string(x2);
        q.date = "2026-12-04";
        q.departure_time_sec = static_cast<int32_t>(time_dist(rng));
        q.max_transfers = static_cast<uint8_t>(trans_dist(rng));
        q.transfer_penalty_sec = 0;
        q.max_results = 1;

        const int m_choice = mode_dist(rng);
        if (m_choice == 1) {
            q.allowed_modes_mask = MODE_TRAM | MODE_BUS;
        } else if (m_choice == 2) {
            q.allowed_modes_mask = MODE_BUS | MODE_METRO;
        }

        q.use_astar = true;
        const RoutingResponse r_astar = TransitRouter::find_routes(g, q, nullptr, &ws);
        q.use_astar = false;
        const RoutingResponse r_dijk = TransitRouter::find_routes(g, q, nullptr, &ws);

        assert(r_astar.journeys.size() == r_dijk.journeys.size());
        if (!r_astar.journeys.empty()) {
            assert(r_astar.journeys.front().arrival_sec == r_dijk.journeys.front().arrival_sec);
            assert(r_astar.journeys.front().generalized_cost_sec == r_dijk.journeys.front().generalized_cost_sec);
        }
    }
}

void test_cli_parser_and_formatters() {
    const char* argv[] = {
        "opti_graph_builder_cli",
        "--from", "Centrum",
        "--to", "Krucza",
        "--date", "2026-12-06",
        "--time", "08:15",
        "--max-transfers", "1",
        "--exclude", "rail,metro",
        "--max-results", "3",
        "--json"
    };
    const CliRouteArgs parsed = parse_cli_route_args(static_cast<int>(std::size(argv)), argv);
    assert(parsed.error.empty());
    assert(parsed.run_route);
    assert(parsed.output_json);
    assert(parsed.query.from_stop == "Centrum");
    assert(parsed.query.to_stop == "Krucza");
    assert(parsed.query.date == "2026-12-06");
    assert(parsed.query.departure_time_sec == 8 * 3600 + 15 * 60);
    assert(parsed.query.max_transfers == 1);
    assert(parsed.query.allowed_modes_mask == (MODE_TRAM | MODE_BUS));
    assert(parsed.query.max_results == 3);

    GtfsDataset ds;
    ds.stops = {
        {"S1", 52.2300, 21.0100, "Centrum", "01", "", "Warszawa"},
        {"S2", 52.2315, 21.0180, "Krucza", "01", "", "Warszawa"},
    };
    ds.routes = {{"9", "9", 0}};
    ds.trips = {{"T9", "9", "SUN", 0, "Goclawek"}};
    ds.stop_times = {
        {"T9", 1, "S1", "08:16:00", "08:16:00", 0, 0},
        {"T9", 2, "S2", "08:18:00", "08:18:00", 0, 0},
    };
    ds.calendar_dates = {{"SUN", "2026-12-06", 1}};
    TransitGraph g = GraphBuilder::build(ds);
    const RoutingResponse resp = TransitRouter::find_routes(g, parsed.query);
    assert(resp.ok && !resp.journeys.empty());

    const std::string text_out = format_routing_response_text(g, parsed.query, resp);
    assert(text_out.find("Niedziela") != std::string::npos);
    assert(text_out.find("TRAM") != std::string::npos);

    const std::string json_out = format_routing_response_json(g, parsed.query, resp);
    assert(json_out.find("\"ok\": true") != std::string::npos);
    assert(json_out.find("\"weekday\": \"Niedziela\"") != std::string::npos);
    assert(json_out.find("\"route_short_name\": \"9\"") != std::string::npos);
}

void test_metro_frequencies_and_ztm_hubs() {
    GtfsDataset ds;
    ds.stops = {
        {"328201", 52.1320, 21.0650, "Metro Kabaty", "01", "", "Warszawa"},
        {"3282M:P1", 52.1320, 21.0652, "Kabaty", "A1", "3282M", ""}, // brak town_name jak w warsaw.zip
        {"100301", 52.2545, 21.0352, "Dw. Wileński", "01", "", "Warszawa"},
        {"1003M:P2", 52.2543, 21.0350, "Dworzec Wileński", "C15", "1003M", ""},
    };
    ds.routes = {
        {"M1", "M1", 1},
    };
    ds.trips = {
        {"M1:PcM:WIL", "M1", "PcM", 0, "Dworzec Wileński"},
    };
    ds.stop_times = {
        {"M1:PcM:WIL", 0, "3282M:P1", "00:00:00", "00:00:00", 0, 0},
        {"M1:PcM:WIL", 1, "1003M:P2", "00:25:00", "00:25:00", 0, 0},
    };
    ds.frequencies = {
        {"M1:PcM:WIL", "05:00:00", "24:00:00", 180, 0},
    };
    ds.calendar_dates = {
        {"PcM", "2026-12-04", 1},
    };

    TransitGraph g = GraphBuilder::build(ds);
    assert(g.validate());

    // Dw. Wilenski i Dworzec Wilenski musza trafic do tej samej grupy co 1003M:P2
    assert(g.stop_group_id[g.stop_id_to_idx.at("100301")] == g.stop_group_id[g.stop_id_to_idx.at("1003M:P2")]);
    assert(g.stop_group_id[g.stop_id_to_idx.at("328201")] == g.stop_group_id[g.stop_id_to_idx.at("3282M:P1")]);

    for (uint32_t dep_sec : {9 * 3600U, 18 * 3600U + 15 * 60U}) {
        RouteQuery q;
        q.from_stop = "Metro Kabaty";
        q.to_stop = "Dworzec Wileński";
        q.date = "2026-12-04";
        q.departure_time_sec = static_cast<int32_t>(dep_sec);
        q.max_results = 2;

        const RoutingResponse r = TransitRouter::find_routes(g, q);
        assert(r.ok && !r.journeys.empty());
        assert(r.journeys[0].legs.size() == 1);
        assert(r.journeys[0].legs[0].mode_bit == MODE_METRO);
        assert(r.journeys[0].legs[0].route_short_name == "M1");
        assert(r.journeys[0].legs[0].departure_sec == static_cast<int64_t>(dep_sec));
        assert(r.journeys[0].legs[0].arrival_sec == static_cast<int64_t>(dep_sec) + 25 * 60);
    }
}

void test_no_useless_walk_to_next_stop_on_n44() {
    GtfsDataset ds;
    ds.stops = {
        {"700201", 52.2280, 21.0030, "Dw. Centralny", "01", "", "Warszawa"},
        {"700101", 52.2298, 21.0032, "Emilii Plater", "01", "", "Warszawa"}, // ~200 m dalej (~160 s WALK)
        {"605901", 52.2900, 20.9300, "Metro Młociny", "01", "", "Warszawa"},
    };
    ds.routes = {
        {"N44", "N44", 3},
    };
    ds.trips = {
        {"N44_1", "N44", "WK", 0, "Metro Młociny"},
        {"N44_2", "N44", "WK", 0, "Metro Młociny"},
    };
    ds.stop_times = {
        {"N44_1", 1, "700201", "00:25:00", "00:25:00", 0, 0},
        {"N44_1", 2, "700101", "00:26:00", "00:26:00", 0, 0},
        {"N44_1", 3, "605901", "00:50:00", "00:50:00", 0, 0},
        {"N44_2", 1, "700201", "00:55:00", "00:55:00", 0, 0},
        {"N44_2", 2, "700101", "00:56:00", "00:56:00", 0, 0},
        {"N44_2", 3, "605901", "01:20:00", "01:20:00", 0, 0},
    };
    ds.calendar_dates = {{"WK", "2026-12-04", 1}};

    TransitGraph g = GraphBuilder::build(ds);
    assert(g.validate());

    RouteQuery q;
    q.from_stop = "Dw. Centralny";
    q.to_stop = "Metro Młociny";
    q.date = "2026-12-04";
    q.departure_time_sec = 20 * 60; // 00:20:00
    q.max_results = 4;

    const RoutingResponse resp = TransitRouter::find_routes(g, q);
    assert(resp.ok && resp.journeys.size() == 2);
    for (const auto& j : resp.journeys) {
        assert(j.total_walk_sec == 0);
        assert(j.legs.size() == 1);
        assert(j.legs[0].type == LegType::TRANSIT);
        assert(j.legs[0].from_stop_name == "Dw. Centralny");
        assert(j.legs[0].to_stop_name == "Metro Młociny");
    }
    assert(resp.journeys[0].departure_sec == 25 * 60);
    assert(resp.journeys[1].departure_sec == 55 * 60);
}

void test_unified_hubs_colloquial_prefixes_and_stop_search() {
    GtfsDataset ds;
    ds.stops = {
        {"404071", 52.169472, 20.978252, "Lotnisko Chopina", "71", "", "Warszawa"},
        {"420001", 52.172074, 20.973369, "Lotnisko Chopina - Odloty", "01", "", "Warszawa"},
        {"420102", 52.170675, 20.973780, "Lotnisko Chopina - Przyloty", "02", "", "Warszawa"},
        {"4919",   52.169639, 20.975179, "Warszawa Lotnisko Chopina", "", "", "Warszawa"},
        {"200801", 52.244200, 21.084600, "Wiatraczna", "01", "", "Warszawa"},
        {"200803", 52.244400, 21.084900, "Wiatraczna", "03", "", "Warszawa"},
        {"102801", 52.250600, 21.050700, "Dw. Wschodni (Kijowska)", "01", "", "Warszawa"},
        {"212002", 52.249100, 21.052800, "Dw. Wschodni (Lubelska)", "02", "", "Warszawa"},
        {"2900",   52.251503, 21.052143, "Warszawa Wschodnia", "", "", "Warszawa"},
        {"700201", 52.228700, 21.003300, "Dw. Centralny", "01", "", "Warszawa"},
        {"7900",   52.228765, 21.002869, "Warszawa Centralna", "", "", "Warszawa"},
    };
    ds.routes = {
        {"175", "175", 3},
        {"9",   "9",   0},
        {"188", "188", 3},
        {"S2",  "S2",  2},
    };
    ds.trips = {
        {"T175", "175", "WK", 0, "Dw. Centralny"},
        {"TS2",  "S2",  "WK", 0, "Warszawa Wschodnia"},
        {"T188", "188", "WK", 0, "Wiatraczna"},
        {"T9",   "9",   "WK", 0, "Dw. Centralny"},
        {"T7",   "9",   "WK", 0, "Dw. Wschodni"},
    };
    ds.stop_times = {
        {"T175", 1, "420001", "08:10:00", "08:10:00", 0, 0},
        {"T175", 2, "700201", "08:35:00", "08:35:00", 0, 0},
        {"TS2",  1, "4919",   "08:12:00", "08:12:00", 0, 0},
        {"TS2",  2, "7900",   "08:31:00", "08:31:00", 0, 0},
        {"TS2",  3, "2900",   "08:38:00", "08:38:00", 0, 0},
        {"T188", 1, "420001", "08:05:00", "08:05:00", 0, 0},
        {"T188", 2, "200801", "08:40:00", "08:40:00", 0, 0},
        {"T9",   1, "200803", "08:15:00", "08:15:00", 0, 0},
        {"T9",   2, "700201", "08:33:00", "08:33:00", 0, 0},
        {"T7",   1, "102801", "08:20:00", "08:20:00", 0, 0},
        {"T7",   2, "212002", "08:22:00", "08:22:00", 0, 0},
    };
    ds.calendar_dates = {{"WK", "2026-12-04", 1}};

    TransitGraph g = GraphBuilder::build(ds);
    assert(g.validate());

    // 1. Wszystkie warianty Lotniska Chopina rozwiążą się na ten sam pełny węzeł i znajdą trasę
    for (const std::string& airport_q : {"Lotnisko Chopina", "Lotnisko Chopina - Odloty", "Lotnisko Chopina Odloty", "Warszawa Lotnisko Chopina"}) {
        RouteQuery q;
        q.from_stop = airport_q;
        q.to_stop = "Warszawa Centralna";
        q.date = "2026-12-04";
        q.departure_time_sec = 8 * 3600;
        const RoutingResponse r = TransitRouter::find_routes(g, q);
        assert(r.ok && !r.journeys.empty());
        assert(r.resolved_origin.matched_label == "Lotnisko Chopina");
        assert(r.resolved_origin.stops.size() == 4);
        assert(r.resolved_destination.matched_label == "Dw. Centralny");
        assert(r.journeys.front().legs.front().route_short_name == "S2");
    }

    // 2. "Rondo Wiatraczna" -> "Wiatraczna" oraz "Rondo Wiatraczna 03" (--no-group)
    {
        RouteQuery q;
        q.from_stop = "Rondo Wiatraczna";
        q.to_stop = "Dw. Centralny";
        q.date = "2026-12-04";
        q.departure_time_sec = 8 * 3600;
        const RoutingResponse r = TransitRouter::find_routes(g, q);
        assert(r.ok && !r.journeys.empty());
        assert(r.resolved_origin.matched_label == "Wiatraczna");
        assert(r.journeys.front().legs.front().route_short_name == "9");

        const auto single_pole = TransitRouter::resolve_stop(g, "Rondo Wiatraczna 03", false);
        assert(single_pole.ok && single_pole.stops.size() == 1);
        assert(single_pole.stops[0] == g.stop_id_to_idx.at("200803"));
    }

    // 3. "Dworzec Wschodni" i "Warszawa Wschodnia" ujednolicone na "Dw. Wschodni"
    {
        const auto r1 = TransitRouter::resolve_stop(g, "Dworzec Wschodni");
        const auto r2 = TransitRouter::resolve_stop(g, "Warszawa Wschodnia");
        assert(r1.ok && r2.ok);
        assert(r1.matched_label == "Dw. Wschodni");
        assert(r2.matched_label == "Dw. Wschodni");
        assert(r1.stops.size() == 3 && r2.stops.size() == 3);
    }

    // 4. search_stops oraz podpowiedzi przy literówce
    {
        const auto s_wiatraczna = TransitRouter::search_stops(g, "rondo wiatraczna");
        assert(!s_wiatraczna.empty());
        assert(s_wiatraczna.front().group_name == "Wiatraczna");

        const auto s_chopina = TransitRouter::search_stops(g, "lotnisko");
        assert(!s_chopina.empty());
        assert(s_chopina.front().group_name == "Lotnisko Chopina");

        RouteQuery q_typo;
        q_typo.from_stop = "Wiatrzczna";
        q_typo.to_stop = "Dw. Centralny";
        const RoutingResponse r_typo = TransitRouter::find_routes(g, q_typo);
        assert(!r_typo.ok);
        assert(!r_typo.resolved_origin.suggestions.empty());
        assert(r_typo.error_message.find("Czy chodzilo Ci o:") != std::string::npos);
        assert(r_typo.error_message.find("Wiatraczna") != std::string::npos);
    }

    // 5. CLI parser --find-stop
    {
        const char* argv[] = {"opti_graph_builder_cli", "--find-stop", "Wiatraczna", "--json"};
        const CliRouteArgs parsed = parse_cli_route_args(static_cast<int>(std::size(argv)), argv);
        assert(parsed.error.empty());
        assert(!parsed.run_route);
        assert(parsed.output_json);
        assert(parsed.find_stop_query == "Wiatraczna");
    }

    // 6. CLI parser --serve --port oraz walidacja zlego portu
    {
        const char* argv_srv[] = {"opti_graph_builder_cli", "--serve", "--port", "9090"};
        const CliRouteArgs parsed_srv = parse_cli_route_args(static_cast<int>(std::size(argv_srv)), argv_srv);
        assert(parsed_srv.error.empty());
        assert(parsed_srv.serve_http);
        assert(parsed_srv.http_port == 9090);

        const char* argv_bad[] = {"opti_graph_builder_cli", "--serve", "--port", "70000"};
        const CliRouteArgs parsed_bad = parse_cli_route_args(static_cast<int>(std::size(argv_bad)), argv_bad);
        assert(!parsed_bad.error.empty());
    }
}

void test_frequency_trip_base_id_and_scaled_results() {
    GtfsDataset ds;
    ds.stops = {
        {"1001M:P1", 52.2300, 21.0100, "Metro Centrum", "P1", "1001M", "Warszawa"},
        {"1002M:P1", 52.2540, 21.0350, "Dworzec Wileński", "P1", "1002M", "Warszawa"},
        {"100101",   52.2302, 21.0103, "Centrum", "01", "", "Warszawa"},
        {"100201",   52.2542, 21.0353, "Dw. Wileński", "01", "", "Warszawa"},
    };
    ds.routes = {
        {"M2",  "M2",  1},
        {"160", "160", 3},
        {"190", "190", 3},
        {"26",  "26",  0},
    };
    ds.trips = {
        {"M2:PtM2n:BRO", "M2", "WK", 0, "Bródno"},
        {"T160", "160", "WK", 0, "Dw. Wileński"},
        {"T190", "190", "WK", 0, "Dw. Wileński"},
        {"T26",  "26",  "WK", 0, "Dw. Wileński"},
    };
    ds.stop_times = {
        {"M2:PtM2n:BRO", 1, "1001M:P1", "00:00:00", "00:00:00", 0, 0},
        {"M2:PtM2n:BRO", 2, "1002M:P1", "00:08:00", "00:08:00", 0, 0},
        {"T160", 1, "100101", "08:01:00", "08:01:00", 0, 0},
        {"T160", 2, "100201", "08:15:00", "08:15:00", 0, 0},
        {"T190", 1, "100101", "08:02:00", "08:02:00", 0, 0},
        {"T190", 2, "100201", "08:16:00", "08:16:00", 0, 0},
        {"T26",  1, "100101", "08:03:00", "08:03:00", 0, 0},
        {"T26",  2, "100201", "08:17:00", "08:17:00", 0, 0},
    };
    ds.frequencies = {
        {"M2:PtM2n:BRO", "08:00:00", "09:30:00", 300, 0},
    };
    ds.calendar_dates = {{"WK", "2026-12-11", 1}};

    TransitGraph g = GraphBuilder::build(ds);
    assert(g.validate());

    RouteQuery q;
    q.from_stop = "Centrum";
    q.to_stop = "Dw. Wileński";
    q.date = "2026-12-11";
    q.departure_time_sec = 8 * 3600;
    q.max_results = 8;

    const RoutingResponse resp = TransitRouter::find_routes(g, q);
    assert(resp.ok);
    assert(resp.journeys.size() >= 6);
    assert(resp.journeys.front().legs.front().route_short_name == "M2");
    // Wszystkie kursy taktowe M2 musza zwracac bazowe trip_id z gtfs_trips (bez @sekund)
    for (const auto& j : resp.journeys) {
        for (const auto& l : j.legs) {
            if (l.route_short_name == "M2") {
                assert(l.trip_id == "M2:PtM2n:BRO");
            }
        }
    }
}

} // namespace

int main() {
    test_stop_group_expansion_and_no_group_flag();
    test_stop_resolution_variants();
    test_one_stop_dense_corridor_grouping();
    test_mode_filtering();
    test_transfer_limits_and_pareto_front();
    test_midnight_calendar_pickup_and_delays();
    test_default_local_datetime_and_weekday_calendar();
    test_astar_dijkstra_equivalence_100_queries();
    test_cli_parser_and_formatters();
    test_metro_frequencies_and_ztm_hubs();
    test_no_useless_walk_to_next_stop_on_n44();
    test_unified_hubs_colloquial_prefixes_and_stop_search();
    test_frequency_trip_base_id_and_scaled_results();

    std::cout << "All TransitRouter tests passed (including 100 A* vs Dijkstra optimality checks)!\n";
    return 0;
}
