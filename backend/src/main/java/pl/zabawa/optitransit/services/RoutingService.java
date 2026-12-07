package pl.zabawa.optitransit.services;

import lombok.RequiredArgsConstructor;
import org.springframework.stereotype.Service;
import pl.zabawa.optitransit.clients.RoutingEngineClient;
import pl.zabawa.optitransit.exceptions.ErrorCode;
import pl.zabawa.optitransit.exceptions.OptiTransitException;
import pl.zabawa.optitransit.models.dtos.JourneyDto;
import pl.zabawa.optitransit.models.dtos.RouteLegDto;
import pl.zabawa.optitransit.models.entities.StopEntity;
import pl.zabawa.optitransit.models.requests.RoutePlanRequest;
import pl.zabawa.optitransit.models.responses.RoutePlanResponse;
import pl.zabawa.optitransit.models.responses.RoutingEngineHealthResponse;
import pl.zabawa.optitransit.repositories.StopRepository;

import java.util.*;
import java.util.function.Function;
import java.util.stream.Collectors;

@Service
@RequiredArgsConstructor
public class RoutingService {

    private static final Set<String> VALID_MODES = Set.of("tram", "metro", "rail", "bus");

    private final RoutingEngineClient routingEngineClient;
    private final StopRepository stopRepository;

    public RoutePlanResponse planRoute(RoutePlanRequest request) {
        RoutePlanRequest sanitized = validateAndSanitize(request);
        RoutePlanResponse response = routingEngineClient.planRoute(sanitized);
        enrichStopCoordinates(response);
        return response;
    }

    public RoutingEngineHealthResponse checkHealth() {
        return routingEngineClient.checkHealth();
    }

    private RoutePlanRequest validateAndSanitize(RoutePlanRequest request) {
        if (request == null) {
            throw new OptiTransitException(ErrorCode.INVALID_ROUTING_PARAMETER, "Routing request must not be null.");
        }
        if (request.getFrom() == null || request.getFrom().isBlank()) {
            throw new OptiTransitException(ErrorCode.INVALID_ROUTING_PARAMETER, "Origin stop ('from') must not be empty.");
        }
        if (request.getTo() == null || request.getTo().isBlank()) {
            throw new OptiTransitException(ErrorCode.INVALID_ROUTING_PARAMETER, "Destination stop ('to') must not be empty.");
        }

        List<String> normalizedExcludes = normalizeExcludeModes(request.getExcludeModes());

        return RoutePlanRequest.builder()
                .from(request.getFrom().trim())
                .to(request.getTo().trim())
                .date(trimToNull(request.getDate()))
                .time(trimToNull(request.getTime()))
                .excludeModes(normalizedExcludes)
                .maxTransfers(clampNullable(request.getMaxTransfers(), 0, 10))
                .minTransferSec(clampNullable(request.getMinTransferSec(), 0, 3600))
                .maxWalkSec(clampNullable(request.getMaxWalkSec(), 0, 7200))
                .maxResults(clampNullable(request.getMaxResults(), 1, 10))
                .expandStopGroups(request.getExpandStopGroups())
                .build();
    }

    private List<String> normalizeExcludeModes(List<String> excludeModes) {
        if (excludeModes == null || excludeModes.isEmpty()) {
            return List.of();
        }
        List<String> normalized = new ArrayList<>();
        for (String raw : excludeModes) {
            if (raw == null || raw.isBlank()) {
                continue;
            }
            for (String token : raw.split(",")) {
                String mode = token.trim().toLowerCase(Locale.ROOT);
                if (mode.isEmpty()) {
                    continue;
                }
                if (!VALID_MODES.contains(mode)) {
                    throw new OptiTransitException(
                            ErrorCode.UNSUPPORTED_TRANSPORT_MODE,
                            "Unsupported transport mode in 'exclude': '" + mode + "'. Allowed values: tram, metro, rail, bus.",
                            Map.of("rejectedMode", mode, "allowedModes", List.of("tram", "metro", "rail", "bus"))
                    );
                }
                if (!normalized.contains(mode)) {
                    normalized.add(mode);
                }
            }
        }
        return normalized;
    }

    private void enrichStopCoordinates(RoutePlanResponse response) {
        if (response.getJourneys() == null || response.getJourneys().isEmpty()) {
            return;
        }

        Set<String> stopIds = new HashSet<>();
        for (JourneyDto journey : response.getJourneys()) {
            if (journey.getLegs() == null) {
                continue;
            }
            for (RouteLegDto leg : journey.getLegs()) {
                if (leg.getFromStopId() != null && !leg.getFromStopId().isBlank()) {
                    stopIds.add(leg.getFromStopId());
                }
                if (leg.getToStopId() != null && !leg.getToStopId().isBlank()) {
                    stopIds.add(leg.getToStopId());
                }
            }
        }

        if (stopIds.isEmpty()) {
            return;
        }

        Map<String, StopEntity> stopsById = stopRepository.findAllById(stopIds).stream()
                .collect(Collectors.toMap(StopEntity::getId, Function.identity()));

        if (stopsById.isEmpty()) {
            return;
        }

        for (JourneyDto journey : response.getJourneys()) {
            if (journey.getLegs() == null) {
                continue;
            }
            for (RouteLegDto leg : journey.getLegs()) {
                StopEntity fromStop = stopsById.get(leg.getFromStopId());
                if (fromStop != null) {
                    leg.setFromLatitude(fromStop.getLatitude());
                    leg.setFromLongitude(fromStop.getLongitude());
                }
                StopEntity toStop = stopsById.get(leg.getToStopId());
                if (toStop != null) {
                    leg.setToLatitude(toStop.getLatitude());
                    leg.setToLongitude(toStop.getLongitude());
                }
            }
        }
    }

    private String trimToNull(String value) {
        if (value == null || value.isBlank()) {
            return null;
        }
        return value.trim();
    }

    private Integer clampNullable(Integer value, int min, int max) {
        if (value == null) {
            return null;
        }
        return Math.clamp(value, min, max);
    }
}
