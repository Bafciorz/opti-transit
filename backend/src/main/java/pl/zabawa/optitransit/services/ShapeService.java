package pl.zabawa.optitransit.services;

import lombok.RequiredArgsConstructor;
import org.springframework.stereotype.Service;
import pl.zabawa.optitransit.exceptions.ErrorCode;
import pl.zabawa.optitransit.exceptions.OptiTransitException;
import pl.zabawa.optitransit.models.dtos.ShapePointDto;
import pl.zabawa.optitransit.models.entities.RouteEntity;
import pl.zabawa.optitransit.models.entities.ShapePointEntity;
import pl.zabawa.optitransit.models.entities.TripEntity;
import pl.zabawa.optitransit.models.responses.TripShapeResponse;
import pl.zabawa.optitransit.repositories.RouteRepository;
import pl.zabawa.optitransit.repositories.ShapeRepository;
import pl.zabawa.optitransit.repositories.TripRepository;

import java.util.List;
import java.util.Map;

@Service
@RequiredArgsConstructor
public class ShapeService {

    private final TripRepository tripRepository;
    private final RouteRepository routeRepository;
    private final ShapeRepository shapeRepository;

    public TripShapeResponse getShapeByTripId(String tripId) {
        TripEntity trip = tripRepository.findById(tripId)
                .orElseThrow(() -> new OptiTransitException(
                        ErrorCode.TRIP_NOT_FOUND,
                        "Trip with ID '" + tripId + "' was not found.",
                        Map.of("tripId", tripId)
                ));

        if (trip.getShapeId() == null || trip.getShapeId().isBlank()) {
            throw new OptiTransitException(
                    ErrorCode.SHAPE_NOT_FOUND,
                    "Trip '" + tripId + "' does not have an assigned route shape.",
                    Map.of("tripId", tripId)
            );
        }

        List<ShapePointDto> points = getShapePoints(trip.getShapeId());
        RouteEntity route = routeRepository.findById(trip.getRouteId()).orElse(null);

        return TripShapeResponse.builder()
                .tripId(trip.getId())
                .shapeId(trip.getShapeId())
                .routeId(trip.getRouteId())
                .routeShortName(route != null ? route.getShortName() : trip.getRouteId())
                .routeColor(formatHexColor(route != null ? route.getRouteColor() : null, "#000000"))
                .routeTextColor(formatHexColor(route != null ? route.getRouteTextColor() : null, "#FFFFFF"))
                .headsign(trip.getHeadsign())
                .points(points)
                .build();
    }

    public List<ShapePointDto> getShapePoints(String shapeId) {
        List<ShapePointEntity> entities = shapeRepository.findByIdShapeIdOrderByIdSequenceAsc(shapeId);
        if (entities.isEmpty()) {
            throw new OptiTransitException(
                    ErrorCode.SHAPE_NOT_FOUND,
                    "Shape geometry with ID '" + shapeId + "' was not found.",
                    Map.of("shapeId", shapeId)
            );
        }
        return entities.stream()
                .map(this::mapToDto)
                .toList();
    }

    private ShapePointDto mapToDto(ShapePointEntity entity) {
        return ShapePointDto.builder()
                .sequence(entity.getId().getSequence())
                .latitude(entity.getLatitude())
                .longitude(entity.getLongitude())
                .distTraveled(entity.getDistTraveled())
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
