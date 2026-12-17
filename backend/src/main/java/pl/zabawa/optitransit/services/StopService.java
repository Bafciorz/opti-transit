package pl.zabawa.optitransit.services;

import lombok.RequiredArgsConstructor;
import org.springframework.data.domain.PageRequest;
import org.springframework.stereotype.Service;
import pl.zabawa.optitransit.exceptions.ErrorCode;
import pl.zabawa.optitransit.exceptions.OptiTransitException;
import pl.zabawa.optitransit.ml.DelayFeatureBuilder;
import pl.zabawa.optitransit.ml.DelayPrediction;
import pl.zabawa.optitransit.ml.DelayPredictionService;
import pl.zabawa.optitransit.ml.DelayQuery;
import pl.zabawa.optitransit.models.dtos.DepartureDto;
import pl.zabawa.optitransit.models.dtos.NearbyStopDto;
import pl.zabawa.optitransit.models.dtos.StopDto;
import pl.zabawa.optitransit.models.entities.StopEntity;
import pl.zabawa.optitransit.repositories.StopRepository;
import pl.zabawa.optitransit.repositories.StopTimeRepository;

import java.time.LocalDate;
import java.time.LocalTime;
import java.time.ZoneId;
import java.time.format.DateTimeFormatter;
import java.time.format.DateTimeParseException;
import java.util.ArrayList;
import java.util.List;
import java.util.Map;
import java.util.OptionalInt;
import java.util.regex.Pattern;

@Service
@RequiredArgsConstructor
public class StopService {

    private static final ZoneId WARSAW_ZONE = ZoneId.of("Europe/Warsaw");
    private static final Pattern TIME_PATTERN = Pattern.compile("^([0-2]?\\d):([0-5]\\d)(?::([0-5]\\d))?$");

    private final StopRepository stopRepository;
    private final StopTimeRepository stopTimeRepository;
    private final DelayPredictionService delayPredictionService;

    public List<StopDto> searchStops(String query, int limit) {
        if (query == null || query.isBlank()) {
            return List.of();
        }
        int sanitizedLimit = Math.clamp(limit, 1, 50);
        PageRequest pageRequest = PageRequest.of(0, sanitizedLimit);

        return stopRepository.findByNameContainingIgnoreCase(query.trim(), pageRequest)
                .stream()
                .map(this::mapToDto)
                .toList();
    }

    public StopDto getStopById(String id) {
        return stopRepository.findById(id)
                .map(this::mapToDto)
                .orElseThrow(() -> new OptiTransitException(
                        ErrorCode.STOP_NOT_FOUND,
                        "Stop with ID '" + id + "' was not found.",
                        Map.of("stopId", id)
                ));
    }

    public List<StopDto> getAllStops(int limit) {
        int sanitizedLimit = Math.clamp(limit, 1, 100);
        return stopRepository.findAll(PageRequest.of(0, sanitizedLimit))
                .stream()
                .map(this::mapToDto)
                .toList();
    }

    public List<NearbyStopDto> getNearbyStops(double lat, double lon, double radiusMeters, int limit) {
        validateCoordinates(lat, lon);
        double sanitizedRadius = Math.clamp(radiusMeters, 50.0, 10000.0);
        int sanitizedLimit = Math.clamp(limit, 1, 50);

        List<StopRepository.NearbyStopProjection> nearbyStops = stopRepository.findNearbyStops(
                lat,
                lon,
                sanitizedRadius,
                sanitizedLimit
        );

        return nearbyStops.stream()
                .map(this::mapToNearbyDto)
                .toList();
    }

    public List<DepartureDto> getDepartures(String stopId, String date, String time, int limit) {
        if (!stopRepository.existsById(stopId)) {
            throw new OptiTransitException(
                    ErrorCode.STOP_NOT_FOUND,
                    "Stop with ID '" + stopId + "' was not found.",
                    Map.of("stopId", stopId)
            );
        }

        LocalDate effectiveDate = resolveEffectiveDate(date);
        String effectiveTime = resolveEffectiveTime(time);
        int sanitizedLimit = Math.clamp(limit, 1, 50);

        List<StopTimeRepository.DepartureProjection> departures = stopTimeRepository.findUpcomingDepartures(
                stopId,
                effectiveDate,
                effectiveTime,
                sanitizedLimit
        );

        if (departures.isEmpty()) {
            return List.of();
        }

        List<DelayQuery> delayQueries = new ArrayList<>(departures.size());
        for (StopTimeRepository.DepartureProjection p : departures) {
            delayQueries.add(DelayQuery.byStopSequence(
                    p.getTripId(),
                    p.getStopId(),
                    p.getStopSequence(),
                    p.getDepartureTime()
            ));
        }
        Map<DelayQuery, DelayPrediction> predictions = delayPredictionService.predictBatchSafe(
                delayQueries,
                effectiveDate,
                effectiveDate
        );

        List<DepartureDto> result = new ArrayList<>(departures.size());
        for (int i = 0; i < departures.size(); i++) {
            DelayPrediction prediction = predictions.get(delayQueries.get(i));
            result.add(mapToDepartureDto(departures.get(i), effectiveTime, prediction));
        }
        return result;
    }

    private void validateCoordinates(double lat, double lon) {
        if (Double.isNaN(lat) || Double.isNaN(lon) || lat < -90.0 || lat > 90.0 || lon < -180.0 || lon > 180.0) {
            throw new OptiTransitException(
                    ErrorCode.INVALID_COORDINATES,
                    "Coordinates out of range: lat must be in [-90, 90] and lon in [-180, 180].",
                    Map.of("lat", lat, "lon", lon)
            );
        }
    }

    private LocalDate resolveEffectiveDate(String date) {
        if (date == null || date.isBlank()) {
            return LocalDate.now(WARSAW_ZONE);
        }
        String trimmed = date.trim();
        try {
            return LocalDate.parse(trimmed, DateTimeFormatter.ISO_LOCAL_DATE);
        } catch (DateTimeParseException ex) {
            throw new OptiTransitException(
                    ErrorCode.INVALID_DATE_FORMAT,
                    "Invalid date format: '" + trimmed + "'. Expected YYYY-MM-DD.",
                    Map.of("date", trimmed)
            );
        }
    }

    private String resolveEffectiveTime(String time) {
        if (time == null || time.isBlank()) {
            return LocalTime.now(WARSAW_ZONE).format(DateTimeFormatter.ofPattern("HH:mm:ss"));
        }
        String trimmed = time.trim();
        var matcher = TIME_PATTERN.matcher(trimmed);
        if (!matcher.matches()) {
            throw new OptiTransitException(
                    ErrorCode.INVALID_TIME_FORMAT,
                    "Invalid time format: '" + trimmed + "'. Expected HH:mm or HH:mm:ss.",
                    Map.of("time", trimmed)
            );
        }
        String hours = matcher.group(1).length() == 1 ? "0" + matcher.group(1) : matcher.group(1);
        String minutes = matcher.group(2);
        String seconds = matcher.group(3) != null ? matcher.group(3) : "00";
        return hours + ":" + minutes + ":" + seconds;
    }

    private NearbyStopDto mapToNearbyDto(StopRepository.NearbyStopProjection projection) {
        return NearbyStopDto.builder()
                .id(projection.getId())
                .name(projection.getName())
                .code(projection.getCode())
                .platformCode(projection.getPlatformCode())
                .latitude(projection.getLatitude())
                .longitude(projection.getLongitude())
                .townName(projection.getTownName())
                .wheelchairBoarding(projection.getWheelchairBoarding())
                .distanceMeters(projection.getDistanceMeters())
                .build();
    }

    private DepartureDto mapToDepartureDto(
            StopTimeRepository.DepartureProjection projection,
            String effectiveTime,
            DelayPrediction prediction
    ) {
        String rawColor = projection.getRouteColor();
        String formattedColor = (rawColor != null && !rawColor.isBlank())
                ? (rawColor.startsWith("#") ? rawColor : "#" + rawColor)
                : "#000000";

        String rawTextColor = projection.getRouteTextColor();
        String formattedTextColor = (rawTextColor != null && !rawTextColor.isBlank())
                ? (rawTextColor.startsWith("#") ? rawTextColor : "#" + rawTextColor)
                : "#FFFFFF";

        long minutesToDeparture = calculateMinutesToDeparture(effectiveTime, projection.getDepartureTime());

        Integer predictedDelaySec = null;
        String predictedDepartureTime = null;
        Long predictedMinutesToDeparture = null;
        if (prediction != null) {
            predictedDelaySec = prediction.delaySec();
            predictedDepartureTime = DelayFeatureBuilder.shiftGtfsTime(projection.getDepartureTime(), predictedDelaySec);
            OptionalInt currentSec = DelayFeatureBuilder.parseGtfsTimeToSeconds(effectiveTime);
            OptionalInt depSec = DelayFeatureBuilder.parseGtfsTimeToSeconds(projection.getDepartureTime());
            if (currentSec.isPresent() && depSec.isPresent()) {
                long diffSec = (long) depSec.getAsInt() + predictedDelaySec - currentSec.getAsInt();
                predictedMinutesToDeparture = Math.max(0L, Math.round(diffSec / 60.0));
            }
        }

        return DepartureDto.builder()
                .line(projection.getLine())
                .headsign(projection.getHeadsign())
                .routeType(projection.getRouteType())
                .routeColor(formattedColor)
                .routeTextColor(formattedTextColor)
                .departureTime(projection.getDepartureTime())
                .minutesToDeparture(minutesToDeparture)
                .wheelchairAccessible(projection.getWheelchairAccessible() != null && projection.getWheelchairAccessible() == 1)
                .tripId(projection.getTripId())
                .stopId(projection.getStopId())
                .predictedDelaySec(predictedDelaySec)
                .predictedDepartureTime(predictedDepartureTime)
                .predictedMinutesToDeparture(predictedMinutesToDeparture)
                .build();
    }

    private long calculateMinutesToDeparture(String currentTimeStr, String departureTimeStr) {
        try {
            long currentMinutes = parseTimeToMinutes(currentTimeStr);
            long departureMinutes = parseTimeToMinutes(departureTimeStr);
            long diff = departureMinutes - currentMinutes;
            return Math.max(0, diff);
        } catch (Exception e) {
            return 0;
        }
    }

    private long parseTimeToMinutes(String timeStr) {
        if (timeStr == null || timeStr.isBlank()) {
            return 0;
        }
        String[] parts = timeStr.split(":");
        long hours = Long.parseLong(parts[0]);
        long minutes = parts.length > 1 ? Long.parseLong(parts[1]) : 0;
        return hours * 60 + minutes;
    }

    private StopDto mapToDto(StopEntity entity) {
        return StopDto.builder()
                .id(entity.getId())
                .name(entity.getName())
                .code(entity.getCode())
                .platformCode(entity.getPlatformCode())
                .latitude(entity.getLatitude())
                .longitude(entity.getLongitude())
                .townName(entity.getTownName())
                .wheelchairBoarding(entity.getWheelchairBoarding())
                .build();
    }
}
