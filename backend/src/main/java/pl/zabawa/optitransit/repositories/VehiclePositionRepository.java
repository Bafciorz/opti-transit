package pl.zabawa.optitransit.repositories;

import org.springframework.data.jpa.repository.JpaRepository;
import org.springframework.data.jpa.repository.Query;
import org.springframework.data.repository.query.Param;
import org.springframework.stereotype.Repository;
import pl.zabawa.optitransit.models.entities.VehiclePositionEntity;
import pl.zabawa.optitransit.models.entities.VehiclePositionId;

import java.time.Instant;
import java.util.List;

@Repository
public interface VehiclePositionRepository extends JpaRepository<VehiclePositionEntity, VehiclePositionId> {

    @Query(value = """
            SELECT
                latest.vehicle_id AS vehicleId,
                latest.route_id AS routeId,
                COALESCE(r.route_short_name, latest.route_id) AS routeShortName,
                r.route_type AS routeType,
                COALESCE(r.route_color, '000000') AS routeColor,
                COALESCE(r.route_text_color, 'FFFFFF') AS routeTextColor,
                latest.brigade AS brigade,
                latest.latitude AS latitude,
                latest.longitude AS longitude,
                latest.vehicle_label AS vehicleLabel,
                latest.time AS time,
                latest.fetched_at AS fetchedAt
            FROM (
                SELECT DISTINCT ON (vp.vehicle_id)
                    vp.vehicle_id,
                    vp.route_id,
                    vp.brigade,
                    vp.latitude,
                    vp.longitude,
                    vp.vehicle_label,
                    vp.time,
                    vp.fetched_at
                FROM public.vehicle_positions vp
                WHERE vp.time >= :since
                  AND (CAST(:routeId AS TEXT) IS NULL OR LOWER(vp.route_id) = LOWER(CAST(:routeId AS TEXT)))
                ORDER BY vp.vehicle_id, vp.time DESC
            ) latest
            LEFT JOIN public.gtfs_routes r ON latest.route_id = r.route_id
            WHERE (CAST(:minLat AS DOUBLE PRECISION) IS NULL OR latest.latitude >= CAST(:minLat AS DOUBLE PRECISION))
              AND (CAST(:maxLat AS DOUBLE PRECISION) IS NULL OR latest.latitude <= CAST(:maxLat AS DOUBLE PRECISION))
              AND (CAST(:minLon AS DOUBLE PRECISION) IS NULL OR latest.longitude >= CAST(:minLon AS DOUBLE PRECISION))
              AND (CAST(:maxLon AS DOUBLE PRECISION) IS NULL OR latest.longitude <= CAST(:maxLon AS DOUBLE PRECISION))
            ORDER BY latest.time DESC
            LIMIT :limit
            """, nativeQuery = true)
    List<LiveVehicleProjection> findLatestVehicles(
            @Param("since") Instant since,
            @Param("routeId") String routeId,
            @Param("minLat") Double minLat,
            @Param("maxLat") Double maxLat,
            @Param("minLon") Double minLon,
            @Param("maxLon") Double maxLon,
            @Param("limit") int limit
    );

    interface LiveVehicleProjection {
        String getVehicleId();
        String getRouteId();
        String getRouteShortName();
        Integer getRouteType();
        String getRouteColor();
        String getRouteTextColor();
        String getBrigade();
        Double getLatitude();
        Double getLongitude();
        String getVehicleLabel();
        Instant getTime();
        Instant getFetchedAt();
    }
}
