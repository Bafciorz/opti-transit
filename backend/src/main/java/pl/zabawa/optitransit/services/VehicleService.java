package pl.zabawa.optitransit.services;

import lombok.RequiredArgsConstructor;
import org.springframework.stereotype.Service;
import pl.zabawa.optitransit.exceptions.ErrorCode;
import pl.zabawa.optitransit.exceptions.OptiTransitException;
import pl.zabawa.optitransit.models.dtos.VehiclePositionDto;
import pl.zabawa.optitransit.repositories.VehiclePositionRepository;

import java.time.Instant;
import java.time.temporal.ChronoUnit;
import java.util.List;
import java.util.Map;

@Service
@RequiredArgsConstructor
public class VehicleService {

    private final VehiclePositionRepository vehiclePositionRepository;

    public List<VehiclePositionDto> getLiveVehicles(
            String routeId,
            Double minLat,
            Double maxLat,
            Double minLon,
            Double maxLon,
            int maxAgeMinutes,
            int limit
    ) {
        validateBoundingBox(minLat, maxLat, minLon, maxLon);

        String normalizedRouteId = (routeId != null && !routeId.isBlank()) ? routeId.trim() : null;
        int sanitizedMaxAge = Math.clamp(maxAgeMinutes, 1, 60);
        int sanitizedLimit = Math.clamp(limit, 1, 1000);
        Instant since = Instant.now().minus(sanitizedMaxAge, ChronoUnit.MINUTES);

        return vehiclePositionRepository.findLatestVehicles(
                        since,
                        normalizedRouteId,
                        minLat,
                        maxLat,
                        minLon,
                        maxLon,
                        sanitizedLimit
                )
                .stream()
                .map(this::mapToDto)
                .toList();
    }

    private void validateBoundingBox(Double minLat, Double maxLat, Double minLon, Double maxLon) {
        boolean anyPresent = minLat != null || maxLat != null || minLon != null || maxLon != null;
        if (!anyPresent) {
            return;
        }
        boolean allPresent = minLat != null && maxLat != null && minLon != null && maxLon != null;
        if (!allPresent) {
            throw new OptiTransitException(
                    ErrorCode.INVALID_COORDINATES,
                    "All four bounding box parameters (minLat, maxLat, minLon, maxLon) must be provided together."
            );
        }
        if (isInvalidLat(minLat) || isInvalidLat(maxLat) || isInvalidLon(minLon) || isInvalidLon(maxLon)) {
            throw new OptiTransitException(
                    ErrorCode.INVALID_COORDINATES,
                    "Bounding box coordinates out of range: lat in [-90, 90], lon in [-180, 180].",
                    Map.of("minLat", minLat, "maxLat", maxLat, "minLon", minLon, "maxLon", maxLon)
            );
        }
        if (minLat > maxLat || minLon > maxLon) {
            throw new OptiTransitException(
                    ErrorCode.INVALID_COORDINATES,
                    "Invalid bounding box: minLat must be <= maxLat and minLon must be <= maxLon.",
                    Map.of("minLat", minLat, "maxLat", maxLat, "minLon", minLon, "maxLon", maxLon)
            );
        }
    }

    private boolean isInvalidLat(double lat) {
        return Double.isNaN(lat) || lat < -90.0 || lat > 90.0;
    }

    private boolean isInvalidLon(double lon) {
        return Double.isNaN(lon) || lon < -180.0 || lon > 180.0;
    }

    private VehiclePositionDto mapToDto(VehiclePositionRepository.LiveVehicleProjection p) {
        return VehiclePositionDto.builder()
                .vehicleId(p.getVehicleId())
                .routeId(p.getRouteId())
                .routeShortName(p.getRouteShortName())
                .routeType(p.getRouteType())
                .routeColor(formatHexColor(p.getRouteColor(), "#000000"))
                .routeTextColor(formatHexColor(p.getRouteTextColor(), "#FFFFFF"))
                .brigade(p.getBrigade())
                .latitude(p.getLatitude())
                .longitude(p.getLongitude())
                .vehicleLabel(p.getVehicleLabel())
                .time(p.getTime())
                .fetchedAt(p.getFetchedAt())
                .build();
    }

    private String formatHexColor(String rawColor, String fallback) {
        if (rawColor == null || rawColor.isBlank()) {
            return fallback;
        }
        String trimmed = rawColor.trim();
        return trimmed.startsWith("#") ? trimmed : "#" + trimmed;
    }
}
