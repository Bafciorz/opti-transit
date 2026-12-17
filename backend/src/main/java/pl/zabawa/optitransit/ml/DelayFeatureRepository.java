package pl.zabawa.optitransit.ml;

import lombok.RequiredArgsConstructor;
import org.springframework.jdbc.core.namedparam.MapSqlParameterSource;
import org.springframework.jdbc.core.namedparam.NamedParameterJdbcTemplate;
import org.springframework.stereotype.Repository;

import java.time.LocalDate;
import java.util.*;

@Repository
@RequiredArgsConstructor
public class DelayFeatureRepository {

    private static final String TRIP_STOPS_SQL = """
            SELECT
                st.trip_id,
                st.stop_sequence,
                st.stop_id,
                st.arrival_time,
                st.departure_time,
                st.pickup_type,
                st.shape_dist_traveled,
                t.route_id,
                t.service_id,
                t.direction_id,
                r.route_type,
                s.stop_lat,
                s.stop_lon
            FROM public.gtfs_stop_times st
            JOIN public.gtfs_trips t ON t.trip_id = st.trip_id
            JOIN public.gtfs_routes r ON r.route_id = t.route_id
            JOIN public.gtfs_stops s ON s.stop_id = st.stop_id
            WHERE st.trip_id IN (:tripIds)
            ORDER BY st.trip_id, st.stop_sequence
            """;

    private static final String STOPS_PER_HOUR_SQL = """
            SELECT
                st.stop_id,
                CAST(LEFT(st.arrival_time, POSITION(':' IN st.arrival_time) - 1) AS INTEGER) AS raw_hour,
                COUNT(*) AS stop_count
            FROM public.gtfs_stop_times st
            JOIN public.gtfs_trips t ON t.trip_id = st.trip_id
            JOIN public.gtfs_calendar_dates cd
              ON cd.service_id = t.service_id
             AND cd.date = :calendarDate
             AND cd.exception_type = 1
            WHERE st.stop_id IN (:stopIds)
              AND POSITION(':' IN st.arrival_time) > 1
            GROUP BY st.stop_id, CAST(LEFT(st.arrival_time, POSITION(':' IN st.arrival_time) - 1) AS INTEGER)
            """;

    private final NamedParameterJdbcTemplate jdbcTemplate;

    public Map<String, List<TripStopRow>> findTripStopsByTripIds(Collection<String> tripIds) {
        if (tripIds == null || tripIds.isEmpty()) {
            return Map.of();
        }
        MapSqlParameterSource params = new MapSqlParameterSource("tripIds", tripIds);
        Map<String, List<TripStopRow>> grouped = new LinkedHashMap<>();

        jdbcTemplate.query(TRIP_STOPS_SQL, params, rs -> {
            TripStopRow row = new TripStopRow(
                    rs.getString("trip_id"),
                    rs.getInt("stop_sequence"),
                    rs.getString("stop_id"),
                    rs.getString("arrival_time"),
                    rs.getString("departure_time"),
                    rs.getObject("pickup_type", Integer.class),
                    rs.getObject("shape_dist_traveled", Double.class),
                    rs.getString("route_id"),
                    rs.getString("service_id"),
                    rs.getObject("direction_id", Integer.class),
                    rs.getInt("route_type"),
                    rs.getDouble("stop_lat"),
                    rs.getDouble("stop_lon")
            );
            grouped.computeIfAbsent(row.tripId(), ignored -> new ArrayList<>()).add(row);
        });
        return grouped;
    }

    public Map<StopHourKey, Integer> findStopsPerHour(Collection<String> stopIds, LocalDate calendarDate) {
        if (stopIds == null || stopIds.isEmpty() || calendarDate == null) {
            return Map.of();
        }
        MapSqlParameterSource params = new MapSqlParameterSource()
                .addValue("stopIds", stopIds)
                .addValue("calendarDate", calendarDate);
        Map<StopHourKey, Integer> counts = new HashMap<>();

        jdbcTemplate.query(STOPS_PER_HOUR_SQL, params, rs -> {
            String stopId = rs.getString("stop_id");
            int rawHour = rs.getInt("raw_hour");
            int count = rs.getInt("stop_count");
            int normalizedHour = Math.floorMod(rawHour, 24);
            counts.merge(new StopHourKey(stopId, normalizedHour), count, Integer::sum);
        });
        return counts;
    }

    public record TripStopRow(
            String tripId,
            int stopSequence,
            String stopId,
            String arrivalTime,
            String departureTime,
            Integer pickupType,
            Double shapeDistTraveled,
            String routeId,
            String serviceId,
            Integer directionId,
            int routeType,
            double stopLat,
            double stopLon
    ) {
    }

    public record StopHourKey(String stopId, int hour) {
    }
}
