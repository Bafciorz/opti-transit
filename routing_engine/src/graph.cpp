#include "opti/graph.hpp"

#include <cctype>
#include <sstream>

namespace opti::routing {

std::string normalize_stop_query(std::string_view text) {
    std::string out;
    out.reserve(text.size());

    auto append_space = [&]() {
        if (!out.empty() && out.back() != ' ') {
            out.push_back(' ');
        }
    };

    for (size_t i = 0; i < text.size(); ++i) {
        const unsigned char b0 = static_cast<unsigned char>(text[i]);
        if (b0 < 0x80) {
            if (std::isalnum(b0)) {
                out.push_back(static_cast<char>(std::tolower(b0)));
            } else {
                append_space();
            }
            continue;
        }

        // Dekodowanie dwubajtowych polskich znaków UTF-8 (U+0080..U+07FF)
        if ((b0 & 0xE0) == 0xC0 && i + 1 < text.size()) {
            const unsigned char b1 = static_cast<unsigned char>(text[i + 1]);
            const uint32_t cp = (static_cast<uint32_t>(b0 & 0x1F) << 6) |
                                 static_cast<uint32_t>(b1 & 0x3F);
            ++i;
            char mapped = 0;
            switch (cp) {
                case 0x0104: // Ą
                case 0x0105: // ą
                    mapped = 'a';
                    break;
                case 0x0106: // Ć
                case 0x0107: // ć
                    mapped = 'c';
                    break;
                case 0x0118: // Ę
                case 0x0119: // ę
                    mapped = 'e';
                    break;
                case 0x0141: // Ł
                case 0x0142: // ł
                    mapped = 'l';
                    break;
                case 0x0143: // Ń
                case 0x0144: // ń
                    mapped = 'n';
                    break;
                case 0x00D3: // Ó
                case 0x00F3: // ó
                    mapped = 'o';
                    break;
                case 0x015A: // Ś
                case 0x015B: // ś
                    mapped = 's';
                    break;
                case 0x0179: // Ź
                case 0x017A: // ź
                case 0x017B: // Ż
                case 0x017C: // ż
                    mapped = 'z';
                    break;
                default:
                    break;
            }
            if (mapped != 0) {
                out.push_back(mapped);
            } else {
                append_space();
            }
            continue;
        }

        // Inne wielobajtowe znaki UTF-8 traktujemy jako separator
        if ((b0 & 0xF0) == 0xE0 && i + 2 < text.size()) {
            i += 2;
        } else if ((b0 & 0xF8) == 0xF0 && i + 3 < text.size()) {
            i += 3;
        }
        append_space();
    }

    while (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }

    // Normalizacja typowych skrótów nazw przystanków (np. "Dworzec" == "Dw.", "Plac" == "Pl.")
    if (out.empty()) {
        return out;
    }
    std::string norm;
    norm.reserve(out.size());
    size_t pos = 0;
    while (pos < out.size()) {
        const size_t next_sp = out.find(' ', pos);
        const std::string_view tok = (next_sp == std::string::npos)
            ? std::string_view(out).substr(pos)
            : std::string_view(out).substr(pos, next_sp - pos);

        std::string_view rep = tok;
        if (tok == "dworzec") {
            rep = "dw";
        } else if (tok == "plac") {
            rep = "pl";
        } else if (tok == "aleja" || tok == "aleje") {
            rep = "al";
        } else if (tok == "osiedle") {
            rep = "os";
        } else if (tok == "generala") {
            rep = "gen";
        } else if (tok == "ksiedza") {
            rep = "ks";
        } else if (tok == "cmentarz") {
            rep = "cm";
        }

        if (!norm.empty()) {
            norm.push_back(' ');
        }
        norm.append(rep);

        if (next_sp == std::string::npos) {
            break;
        }
        pos = next_sp + 1;
    }
    return norm;
}

std::string canonical_stop_stem(std::string_view text) {
    // 1. Usunięcie dopisków w nawiasach okrągłych, np. "(Kijowska)", "(Peron 9)"
    std::string no_parens;
    no_parens.reserve(text.size());
    int depth = 0;
    for (char ch : text) {
        if (ch == '(') {
            ++depth;
        } else if (ch == ')') {
            if (depth > 0) {
                --depth;
            }
        } else if (depth == 0) {
            no_parens.push_back(ch);
        }
    }

    // 2. Jeśli występuje separator " - ", utnij wyłącznie sufiksy terminalne/peronowe
    std::string base = no_parens;
    const size_t dash_pos = no_parens.find(" - ");
    if (dash_pos != std::string::npos) {
        const std::string_view left(no_parens.data(), dash_pos);
        const std::string_view right(no_parens.data() + dash_pos + 3, no_parens.size() - dash_pos - 3);
        const std::string norm_right = normalize_stop_query(right);
        const size_t sp = norm_right.find(' ');
        const std::string_view first_tok = (sp == std::string::npos)
            ? std::string_view(norm_right)
            : std::string_view(norm_right.data(), sp);
        if (first_tok.empty() ||
            first_tok == "odloty" ||
            first_tok == "przyloty" ||
            first_tok == "peron" ||
            first_tok == "dworzec" ||
            first_tok == "dw" ||
            first_tok == "petla" ||
            first_tok == "stacja") {
            base = std::string(left);
        }
    }

    // 3. Normalizacja i tokenizacja
    const std::string norm = normalize_stop_query(base);
    if (norm.empty()) {
        return "";
    }
    std::vector<std::string> tokens;
    size_t pos = 0;
    while (pos < norm.size()) {
        const size_t next_sp = norm.find(' ', pos);
        const std::string_view tok = (next_sp == std::string::npos)
            ? std::string_view(norm).substr(pos)
            : std::string_view(norm).substr(pos, next_sp - pos);
        if (!tok.empty()) {
            tokens.emplace_back(tok);
        }
        if (next_sp == std::string::npos) {
            break;
        }
        pos = next_sp + 1;
    }

    // 4. Obsługa zapytań typu "Lotnisko Chopina Odloty" bez myślnika
    if (tokens.size() >= 2 && (tokens.back() == "odloty" || tokens.back() == "przyloty")) {
        tokens.pop_back();
    }

    // 5. Usunięcie prefiksów rodzaju obiektu / miasta (dopóki zostaje rdzeń)
    auto is_prefix_tok = [](std::string_view t) {
        return t == "metro" || t == "pkp" || t == "wkd" || t == "skm" ||
               t == "dw" || t == "warszawa" || t == "stacja" ||
               t == "rondo" || t == "pl" || t == "przystanek";
    };
    while (tokens.size() > 1 && is_prefix_tok(tokens.front())) {
        tokens.erase(tokens.begin());
    }

    // 6. Ujednolicenie końcówek przymiotnikowych dworców i stacji kolejowych
    std::string out;
    for (size_t i = 0; i < tokens.size(); ++i) {
        std::string& t = tokens[i];
        if (t.size() >= 6) {
            if (t.ends_with("nia")) {
                t.pop_back();
            } else if (t.ends_with("ska")) {
                t.back() = 'i';
            } else if (t.ends_with("lna")) {
                t.back() = 'y';
            }
        }
        if (i > 0) {
            out.push_back(' ');
        }
        out.append(t);
    }
    return out;
}

bool TransitGraph::validate(std::string* error_out) const {
    auto fail = [&](const std::string& msg) {
        if (error_out) {
            *error_out = msg;
        }
        return false;
    };

    if (first_edge.size() != nodes.size() + 1) {
        return fail("first_edge.size() must equal nodes.size() + 1");
    }
    if (!first_edge.empty() && first_edge.back() != edges.size()) {
        return fail("first_edge.back() must equal edges.size()");
    }
    if (num_stops > nodes.size()) {
        return fail("num_stops exceeds nodes.size()");
    }

    // Sprawdź spójność Parteru vs Pięter
    for (uint32_t i = 0; i < nodes.size(); ++i) {
        if (i < num_stops) {
            if (nodes[i].pattern_idx != INVALID_IDX) {
                return fail("Parter node has non-INVALID pattern_idx");
            }
            if (nodes[i].stop_idx != i) {
                return fail("Parter node stop_idx mismatch");
            }
        } else {
            if (nodes[i].pattern_idx == INVALID_IDX) {
                return fail("Floor node has INVALID pattern_idx");
            }
            if (nodes[i].stop_idx >= num_stops) {
                return fail("Floor node stop_idx out of range");
            }
        }

        if (first_edge[i] > first_edge[i + 1]) {
            return fail("first_edge is not monotonically non-decreasing");
        }

        uint32_t transit_out_count = 0;
        for (uint32_t e = first_edge[i]; e < first_edge[i + 1]; ++e) {
            const Edge& edge = edges[e];
            if (edge.target_node >= nodes.size()) {
                return fail("Edge target_node out of range");
            }
            switch (edge.type) {
                case EdgeType::BOARD:
                    if (i >= num_stops || edge.target_node < num_stops) {
                        return fail("BOARD edge must go from Parter to Floor");
                    }
                    break;
                case EdgeType::ALIGHT:
                    if (i < num_stops || edge.target_node >= num_stops) {
                        return fail("ALIGHT edge must go from Floor to Parter");
                    }
                    break;
                case EdgeType::WALK:
                    if (i >= num_stops || edge.target_node >= num_stops) {
                        return fail("WALK edge must connect Parter to Parter");
                    }
                    if (edge.payload == 0) {
                        return fail("WALK edge has 0 duration");
                    }
                    break;
                case EdgeType::BOARDED_TRANSIT:
                    if (i < num_stops || edge.target_node < num_stops) {
                        return fail("BOARDED_TRANSIT edge must connect Floor to Floor");
                    }
                    if (edge.payload >= transit_edges.size()) {
                        return fail("BOARDED_TRANSIT payload out of transit_edges bounds");
                    }
                    ++transit_out_count;
                    break;
            }
        }

        if (transit_out_count > 1) {
            return fail("Floor node has more than one outgoing BOARDED_TRANSIT edge");
        }
    }

    // Sprawdź krawędzie rozkładowe i posortowanie TripConnection
    for (size_t te = 0; te < transit_edges.size(); ++te) {
        const auto& meta = transit_edges[te];
        if (meta.first_conn >= meta.last_conn || meta.last_conn > connections.size()) {
            std::ostringstream oss;
            oss << "Invalid TransitEdgeMeta range at index " << te;
            return fail(oss.str());
        }
        if (meta.physical_segment_id >= segments.size()) {
            return fail("TransitEdgeMeta physical_segment_id out of range");
        }
        for (uint32_t c = meta.first_conn; c < meta.last_conn; ++c) {
            const auto& conn = connections[c];
            if (conn.scheduled_arr < conn.scheduled_dep) {
                return fail("TripConnection has scheduled_arr < scheduled_dep");
            }
            if (conn.trip_internal_id >= trip_ids.size()) {
                return fail("TripConnection trip_internal_id out of range");
            }
            if (c + 1 < meta.last_conn && connections[c + 1].scheduled_dep < conn.scheduled_dep) {
                return fail("TripConnection array is not sorted by scheduled_dep");
            }
            if (conn.next_conn_idx != INVALID_IDX) {
                if (conn.next_conn_idx >= connections.size()) {
                    return fail("TripConnection next_conn_idx out of range");
                }
                const auto& next_conn = connections[conn.next_conn_idx];
                if (next_conn.trip_internal_id != conn.trip_internal_id) {
                    return fail("next_conn_idx points to a different trip_internal_id");
                }
                if (next_conn.scheduled_dep < conn.scheduled_arr) {
                    return fail("next_conn_idx departs before previous segment arrival");
                }
            }
        }
    }

    // Sprawdź płaski CSR indeksów kursów
    if (trip_first_ref.size() != trip_ids.size() + 1) {
        return fail("trip_first_ref.size() must equal trip_ids.size() + 1");
    }
    if (!trip_first_ref.empty() && trip_first_ref.back() != trip_conn_indices.size()) {
        return fail("trip_first_ref.back() must equal trip_conn_indices.size()");
    }
    for (uint32_t t = 0; t < trip_ids.size(); ++t) {
        if (trip_first_ref[t] >= trip_first_ref[t + 1]) {
            return fail("Every loaded trip must have at least one connection");
        }
        for (uint32_t r = trip_first_ref[t]; r < trip_first_ref[t + 1]; ++r) {
            uint32_t c_idx = trip_conn_indices[r];
            if (c_idx >= connections.size()) {
                return fail("trip_conn_indices entry out of range");
            }
            if (connections[c_idx].trip_internal_id != t) {
                return fail("trip_conn_indices entry belongs to wrong trip");
            }
        }
    }

    // Sprawdź spójność słowników i CSR grup przystankowych
    if (stop_ids.size() != num_stops ||
        stop_names.size() != num_stops ||
        stop_codes.size() != num_stops ||
        stop_towns.size() != num_stops ||
        stop_group_id.size() != num_stops ||
        stop_is_active.size() != num_stops) {
        return fail("Stop metadata vectors must match num_stops");
    }
    for (const auto& [stem, gids] : canonical_stem_to_groups) {
        (void)stem;
        for (uint32_t gid : gids) {
            if (gid >= num_stop_groups) {
                return fail("canonical_stem_to_groups contains out-of-range group id");
            }
        }
    }
    if (group_first_stop.size() != static_cast<size_t>(num_stop_groups) + 1) {
        return fail("group_first_stop.size() must equal num_stop_groups + 1");
    }
    if (!group_first_stop.empty() && group_first_stop.back() != group_stop_indices.size()) {
        return fail("group_first_stop.back() must equal group_stop_indices.size()");
    }
    if (group_stop_indices.size() != num_stops) {
        return fail("group_stop_indices.size() must equal num_stops");
    }
    if (group_names.size() != num_stop_groups) {
        return fail("group_names.size() must equal num_stop_groups");
    }
    for (uint32_t g = 0; g < num_stop_groups; ++g) {
        if (group_first_stop[g] >= group_first_stop[g + 1]) {
            return fail("Every stop group must contain at least one stop");
        }
        for (uint32_t pos = group_first_stop[g]; pos < group_first_stop[g + 1]; ++pos) {
            const uint32_t s_idx = group_stop_indices[pos];
            if (s_idx >= num_stops || stop_group_id[s_idx] != g) {
                return fail("Stop group CSR mismatch");
            }
        }
    }
    if (pattern_route_idx.size() != num_patterns) {
        return fail("pattern_route_idx.size() must equal num_patterns");
    }
    for (uint32_t r_idx : pattern_route_idx) {
        if (r_idx >= route_ids.size()) {
            return fail("pattern_route_idx entry out of route_ids range");
        }
    }
    if (trip_base_ids.size() != trip_ids.size() ||
        trip_route_idx.size() != trip_ids.size() ||
        trip_headsigns.size() != trip_ids.size()) {
        return fail("trip_base_ids/trip_route_idx/trip_headsigns size mismatch");
    }
    for (uint32_t r_idx : trip_route_idx) {
        if (r_idx >= route_ids.size()) {
            return fail("trip_route_idx entry out of route_ids range");
        }
    }

    return true;
}

} // namespace opti::routing
