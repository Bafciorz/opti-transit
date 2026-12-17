package pl.zabawa.optitransit.services;

import lombok.RequiredArgsConstructor;
import org.springframework.stereotype.Service;
import pl.zabawa.optitransit.clients.RoutingEngineClient;
import pl.zabawa.optitransit.exceptions.ErrorCode;
import pl.zabawa.optitransit.exceptions.OptiTransitException;
import pl.zabawa.optitransit.ml.DelayFeatureBuilder;
import pl.zabawa.optitransit.ml.DelayPrediction;
import pl.zabawa.optitransit.ml.DelayPredictionService;
import pl.zabawa.optitransit.ml.DelayQuery;
import pl.zabawa.optitransit.models.dtos.JourneyDto;
import pl.zabawa.optitransit.models.dtos.RouteLegDto;
import pl.zabawa.optitransit.models.entities.RouteEntity;
import pl.zabawa.optitransit.models.entities.StopEntity;
import pl.zabawa.optitransit.models.requests.RoutePlanRequest;
import pl.zabawa.optitransit.models.responses.RoutePlanResponse;
import pl.zabawa.optitransit.models.responses.RoutingEngineHealthResponse;
import pl.zabawa.optitransit.repositories.RouteRepository;
import pl.zabawa.optitransit.repositories.StopRepository;

import java.time.LocalDate;
import java.time.ZoneId;
import java.time.format.DateTimeParseException;
import java.util.*;
import java.util.function.Function;
import java.util.stream.Collectors;

@Service
@RequiredArgsConstructor
public class RoutingService {

    private static final Set<String> VALID_MODES = Set.of("tram", "metro", "rail", "bus");
    private static final ZoneId WARSAW_ZONE = ZoneId.of("Europe/Warsaw");
    private static final int MIN_SAFE_TRANSFER_SEC = 60;

    private final RoutingEngineClient routingEngineClient;
    private final StopRepository stopRepository;
    private final RouteRepository routeRepository;
    private final DelayPredictionService delayPredictionService;

    public RoutePlanResponse planRoute(RoutePlanRequest request) {
        RoutePlanRequest sanitized = validateAndSanitize(request);
        RoutePlanResponse response = routingEngineClient.planRoute(sanitized);
        enrichJourneys(response, sanitized.getMinTransferSec());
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

    private void enrichJourneys(RoutePlanResponse response, Integer minTransferSec) {
        if (response.getJourneys() == null || response.getJourneys().isEmpty()) {
            return;
        }

        Set<String> stopIds = new HashSet<>();
        Set<String> routeShortNames = new HashSet<>();
        Set<DelayQuery> delayQueries = new LinkedHashSet<>();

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
                if ("TRANSIT".equalsIgnoreCase(leg.getType())) {
                    if (leg.getRouteShortName() != null && !leg.getRouteShortName().isBlank()) {
                        routeShortNames.add(leg.getRouteShortName());
                    }
                    if (leg.getTripId() != null && !leg.getTripId().isBlank()) {
                        if (leg.getFromStopId() != null && !leg.getFromStopId().isBlank()) {
                            delayQueries.add(DelayQuery.forDeparture(leg.getTripId(), leg.getFromStopId(), leg.getDeparture()));
                        }
                        if (leg.getToStopId() != null && !leg.getToStopId().isBlank()) {
                            delayQueries.add(DelayQuery.forArrival(leg.getTripId(), leg.getToStopId(), leg.getArrival()));
                        }
                    }
                }
            }
        }

        Map<String, StopEntity> stopsById = stopIds.isEmpty()
                ? Map.of()
                : stopRepository.findAllById(stopIds).stream()
                        .collect(Collectors.toMap(StopEntity::getId, Function.identity()));

        Map<String, RouteEntity> routesByShortName = routeShortNames.isEmpty()
                ? Map.of()
                : routeRepository.findByShortNameIn(routeShortNames).stream()
                        .collect(Collectors.toMap(RouteEntity::getShortName, Function.identity(), (first, ignored) -> first));

        Map<DelayQuery, DelayPrediction> predictions = Map.of();
        if (!delayQueries.isEmpty()) {
            LocalDate serviceDate = parseDateOrDefault(response.getEffectiveDate(), LocalDate.now(WARSAW_ZONE));
            LocalDate calendarDate = parseDateOrDefault(response.getMatchedCalendarDate(), serviceDate);
            predictions = delayPredictionService.predictBatchSafe(delayQueries, serviceDate, calendarDate);
        }

        int transferBufferSec = Math.max(MIN_SAFE_TRANSFER_SEC, minTransferSec != null ? minTransferSec : 0);

        for (JourneyDto journey : response.getJourneys()) {
            if (journey.getLegs() == null) {
                continue;
            }
            RouteLegDto prevTransitLeg = null;
            int walkBetweenSec = 0;
            Integer lastTransitArrivalDelay = null;
            boolean hasAnyTransferDelayInfo = false;
            boolean tightTransfer = false;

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
                if ("TRANSIT".equalsIgnoreCase(leg.getType())) {
                    if (leg.getRouteShortName() != null) {
                        RouteEntity route = routesByShortName.get(leg.getRouteShortName());
                        if (route != null) {
                            leg.setRouteColor(formatHexColor(route.getRouteColor(), "#000000"));
                            leg.setRouteTextColor(formatHexColor(route.getRouteTextColor(), "#FFFFFF"));
                        }
                    }

                    if (!predictions.isEmpty() && leg.getTripId() != null && !leg.getTripId().isBlank()) {
                        DelayPrediction depPred = predictions.get(
                                DelayQuery.forDeparture(leg.getTripId(), leg.getFromStopId(), leg.getDeparture()));
                        if (depPred != null) {
                            leg.setPredictedDepartureDelaySec(depPred.delaySec());
                            leg.setPredictedDeparture(DelayFeatureBuilder.shiftGtfsTime(leg.getDeparture(), depPred.delaySec()));
                        }
                        DelayPrediction arrPred = predictions.get(
                                DelayQuery.forArrival(leg.getTripId(), leg.getToStopId(), leg.getArrival()));
                        if (arrPred != null) {
                            leg.setPredictedArrivalDelaySec(arrPred.delaySec());
                            leg.setPredictedArrival(DelayFeatureBuilder.shiftGtfsTime(leg.getArrival(), arrPred.delaySec()));
                            lastTransitArrivalDelay = arrPred.delaySec();
                        }
                    }

                    if (prevTransitLeg != null
                            && (prevTransitLeg.getPredictedArrivalDelaySec() != null
                                || leg.getPredictedDepartureDelaySec() != null)) {
                        hasAnyTransferDelayInfo = true;
                        OptionalInt prevArr = DelayFeatureBuilder.parseGtfsTimeToSeconds(prevTransitLeg.getArrival());
                        OptionalInt nextDep = DelayFeatureBuilder.parseGtfsTimeToSeconds(leg.getDeparture());
                        if (prevArr.isPresent() && nextDep.isPresent()) {
                            int prevDelay = prevTransitLeg.getPredictedArrivalDelaySec() != null
                                    ? prevTransitLeg.getPredictedArrivalDelaySec() : 0;
                            int nextDelay = leg.getPredictedDepartureDelaySec() != null
                                    ? leg.getPredictedDepartureDelaySec() : 0;
                            long slackSec = (long) (nextDep.getAsInt() + nextDelay)
                                    - (prevArr.getAsInt() + prevDelay)
                                    - walkBetweenSec;
                            if (slackSec < transferBufferSec) {
                                tightTransfer = true;
                            }
                        }
                    }

                    prevTransitLeg = leg;
                    walkBetweenSec = 0;
                } else if ("WALK".equalsIgnoreCase(leg.getType()) && prevTransitLeg != null && leg.getDurationSec() != null) {
                    walkBetweenSec += leg.getDurationSec();
                }
            }

            if (lastTransitArrivalDelay != null) {
                journey.setPredictedArrivalDelaySec(lastTransitArrivalDelay);
                journey.setPredictedArrival(DelayFeatureBuilder.shiftGtfsTime(journey.getArrival(), lastTransitArrivalDelay));
            }
            if (hasAnyTransferDelayInfo) {
                journey.setTightTransferWarning(tightTransfer);
            }
        }
    }

    private LocalDate parseDateOrDefault(String rawDate, LocalDate fallback) {
        if (rawDate == null || rawDate.isBlank()) {
            return fallback;
        }
        try {
            return LocalDate.parse(rawDate.trim());
        } catch (DateTimeParseException ex) {
            return fallback;
        }
    }

    private String formatHexColor(String rawColor, String fallback) {
        if (rawColor == null || rawColor.isBlank()) {
            return fallback;
        }
        String trimmed = rawColor.trim();
        return trimmed.startsWith("#") ? trimmed : "#" + trimmed;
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
