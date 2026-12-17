package pl.zabawa.optitransit.ml;

import ai.onnxruntime.OnnxTensor;
import ai.onnxruntime.OrtEnvironment;
import ai.onnxruntime.OrtException;
import ai.onnxruntime.OrtSession;
import com.fasterxml.jackson.databind.ObjectMapper;
import jakarta.annotation.PostConstruct;
import jakarta.annotation.PreDestroy;
import lombok.RequiredArgsConstructor;
import lombok.extern.slf4j.Slf4j;
import org.springframework.core.io.Resource;
import org.springframework.core.io.ResourceLoader;
import org.springframework.stereotype.Service;
import pl.zabawa.optitransit.config.DelayModelProperties;
import pl.zabawa.optitransit.exceptions.ErrorCode;
import pl.zabawa.optitransit.exceptions.OptiTransitException;
import pl.zabawa.optitransit.ml.DelayFeatureRepository.StopHourKey;
import pl.zabawa.optitransit.ml.DelayFeatureRepository.TripStopRow;
import pl.zabawa.optitransit.models.responses.DelayModelHealthResponse;
import pl.zabawa.optitransit.models.responses.DelayPredictionResponse;

import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.time.LocalDate;
import java.time.ZoneId;
import java.time.format.DateTimeFormatter;
import java.time.format.DateTimeParseException;
import java.util.*;

@Slf4j
@Service
@RequiredArgsConstructor
public class DelayPredictionService {

    private static final ZoneId WARSAW_ZONE = ZoneId.of("Europe/Warsaw");
    private static final String META_KEY = "opti_meta";
    private static final String DEFAULT_INPUT_NAME = "input";

    private final DelayModelProperties properties;
    private final DelayFeatureRepository featureRepository;
    private final DelayFeatureBuilder featureBuilder;
    private final ObjectMapper objectMapper;
    private final ResourceLoader resourceLoader;

    private volatile OrtEnvironment environment;
    private volatile OrtSession session;
    private volatile DelayModelMetadata metadata;
    private volatile String inputName = DEFAULT_INPUT_NAME;
    private volatile String loadError;

    @PostConstruct
    public void init() {
        if (!properties.isEnabled()) {
            log.info("Delay prediction model is disabled (ml.delay-model.enabled=false).");
            return;
        }
        try {
            loadModel();
        } catch (Exception | UnsatisfiedLinkError ex) {
            this.loadError = ex.getClass().getSimpleName() + ": " + ex.getMessage();
            closeSessionQuietly();
            log.error("Failed to load ONNX delay prediction model from '{}'. Delay predictions will be skipped.",
                    properties.getPath(), ex);
        }
    }

    private void loadModel() throws IOException, OrtException {
        String rawPath = properties.getPath();
        if (rawPath == null || rawPath.isBlank()) {
            this.loadError = "Model path (ml.delay-model.path) is blank.";
            log.warn("{}", this.loadError);
            return;
        }

        OrtEnvironment env = OrtEnvironment.getEnvironment();
        OrtSession createdSession;

        try (OrtSession.SessionOptions options = new OrtSession.SessionOptions()) {
            options.setOptimizationLevel(OrtSession.SessionOptions.OptLevel.ALL_OPT);
            if (properties.getIntraOpNumThreads() > 0) {
                options.setIntraOpNumThreads(properties.getIntraOpNumThreads());
            }

            if (rawPath.startsWith("classpath:")) {
                Resource resource = resourceLoader.getResource(rawPath);
                if (!resource.exists()) {
                    this.loadError = "Model resource not found: " + rawPath;
                    log.warn("{}", this.loadError);
                    return;
                }
                try (InputStream is = resource.getInputStream()) {
                    createdSession = env.createSession(is.readAllBytes(), options);
                }
            } else {
                Path modelPath = rawPath.startsWith("file:")
                        ? resourceLoader.getResource(rawPath).getFile().toPath()
                        : Path.of(rawPath);
                if (!Files.isRegularFile(modelPath)) {
                    this.loadError = "Model file not found: " + modelPath.toAbsolutePath().normalize();
                    log.warn("{}", this.loadError);
                    return;
                }
                createdSession = env.createSession(modelPath.toAbsolutePath().normalize().toString(), options);
            }
        }

        try {
            Map<String, String> customMetadata = createdSession.getMetadata().getCustomMetadata();
            String metaJson = customMetadata != null ? customMetadata.get(META_KEY) : null;
            if (metaJson == null || metaJson.isBlank()) {
                throw new IllegalStateException("ONNX model is missing required custom metadata key '" + META_KEY + "'.");
            }

            DelayModelMetadata parsedMeta = objectMapper.readValue(metaJson, DelayModelMetadata.class);
            if (parsedMeta.getFeatureCols() != null
                    && parsedMeta.getFeatureCols().size() != DelayFeatureBuilder.FEATURE_COUNT) {
                throw new IllegalStateException("Expected " + DelayFeatureBuilder.FEATURE_COUNT
                        + " features in opti_meta, got " + parsedMeta.getFeatureCols().size() + ".");
            }
            if (parsedMeta.getSchemaVersion() != DelayFeatureBuilder.EXPECTED_SCHEMA_VERSION) {
                log.warn("Delay model schema_version={} differs from expected={}.",
                        parsedMeta.getSchemaVersion(), DelayFeatureBuilder.EXPECTED_SCHEMA_VERSION);
            }

            Set<String> inputNames = createdSession.getInputNames();
            String resolvedInputName = inputNames.contains(DEFAULT_INPUT_NAME)
                    ? DEFAULT_INPUT_NAME
                    : inputNames.iterator().next();

            this.environment = env;
            this.session = createdSession;
            this.metadata = parsedMeta;
            this.inputName = resolvedInputName;
            this.loadError = null;

            log.info("Loaded ONNX delay prediction model from '{}' (schemaVersion={}, trainedAt={}, bestIteration={}, globalPrior={}, input={}).",
                    rawPath,
                    parsedMeta.getSchemaVersion(),
                    parsedMeta.getTrainedAt(),
                    parsedMeta.getBestIteration(),
                    parsedMeta.getGlobalPrior(),
                    resolvedInputName);
        } catch (Exception ex) {
            try {
                createdSession.close();
            } catch (Exception closeEx) {
                log.debug("Failed to close ONNX session after initialization error.", closeEx);
            }
            throw ex;
        }
    }

    @PreDestroy
    public void destroy() {
        closeSessionQuietly();
    }

    private void closeSessionQuietly() {
        OrtSession current = this.session;
        this.session = null;
        this.metadata = null;
        if (current != null) {
            try {
                current.close();
            } catch (Exception ex) {
                log.warn("Error closing ONNX session.", ex);
            }
        }
    }

    public boolean isReady() {
        return session != null && metadata != null && environment != null;
    }

    public DelayModelMetadata getMetadata() {
        return metadata;
    }

    public DelayModelHealthResponse checkHealth() {
        if (!properties.isEnabled()) {
            return DelayModelHealthResponse.builder()
                    .status("DISABLED")
                    .enabled(false)
                    .modelPath(properties.getPath())
                    .details("Disabled via ml.delay-model.enabled=false.")
                    .build();
        }
        DelayModelMetadata meta = this.metadata;
        if (!isReady() || meta == null) {
            return DelayModelHealthResponse.builder()
                    .status("DOWN")
                    .enabled(true)
                    .modelPath(properties.getPath())
                    .details(loadError != null ? loadError : "ONNX model is not initialized.")
                    .build();
        }
        return DelayModelHealthResponse.builder()
                .status("UP")
                .enabled(true)
                .modelPath(properties.getPath())
                .schemaVersion(meta.getSchemaVersion())
                .trainedAt(meta.getTrainedAt())
                .objective(meta.getObjective())
                .exactOnly(meta.getExactOnly())
                .featureCount(meta.getFeatureCols() != null ? meta.getFeatureCols().size() : DelayFeatureBuilder.FEATURE_COUNT)
                .bestIteration(meta.getBestIteration())
                .globalPrior(meta.getGlobalPrior())
                .testMetrics(meta.getTestMetrics())
                .build();
    }

    /**
     * Batch prediction wrapper that degrades gracefully (returns an empty map) when the model
     * is unavailable or an unexpected database/inference error occurs.
     */
    public Map<DelayQuery, DelayPrediction> predictBatchSafe(
            Collection<DelayQuery> queries,
            LocalDate serviceDate,
            LocalDate calendarDate
    ) {
        if (!isReady() || queries == null || queries.isEmpty() || serviceDate == null) {
            return Map.of();
        }
        try {
            return predictBatch(queries, serviceDate, calendarDate);
        } catch (Exception ex) {
            log.warn("Delay batch prediction failed ({} queries, date={}): {}",
                    queries.size(), serviceDate, ex.getMessage(), ex);
            return Map.of();
        }
    }

    public Map<DelayQuery, DelayPrediction> predictBatch(
            Collection<DelayQuery> queries,
            LocalDate serviceDate,
            LocalDate calendarDate
    ) throws OrtException {
        DelayModelMetadata meta = this.metadata;
        if (!isReady() || meta == null || queries == null || queries.isEmpty() || serviceDate == null) {
            return Map.of();
        }

        LocalDate effectiveCalendarDate = calendarDate != null ? calendarDate : serviceDate;
        List<DelayQuery> uniqueQueries = new ArrayList<>();
        Set<DelayQuery> seen = new HashSet<>();
        Set<String> tripIds = new LinkedHashSet<>();

        for (DelayQuery q : queries) {
            if (q == null || q.tripId() == null || q.tripId().isBlank()
                    || q.stopId() == null || q.stopId().isBlank()) {
                continue;
            }
            if (seen.add(q)) {
                uniqueQueries.add(q);
                tripIds.add(q.tripId());
            }
        }
        if (uniqueQueries.isEmpty()) {
            return Map.of();
        }

        Map<String, List<TripStopRow>> stopsByTrip = featureRepository.findTripStopsByTripIds(tripIds);
        if (stopsByTrip.isEmpty()) {
            return Map.of();
        }

        Map<String, TripSummary> summaryByTrip = new HashMap<>(stopsByTrip.size());
        for (Map.Entry<String, List<TripStopRow>> entry : stopsByTrip.entrySet()) {
            TripSummary summary = summarizeTrip(entry.getValue());
            if (summary != null) {
                summaryByTrip.put(entry.getKey(), summary);
            }
        }

        Map<DelayQuery, DelayPrediction> results = new LinkedHashMap<>();
        List<PendingScoring> toScore = new ArrayList<>();
        Set<String> stopIdsForLoad = new LinkedHashSet<>();

        for (DelayQuery q : uniqueQueries) {
            List<TripStopRow> tripStops = stopsByTrip.get(q.tripId());
            TripSummary summary = summaryByTrip.get(q.tripId());
            if (tripStops == null || summary == null) {
                continue;
            }

            TripStopRow matched = resolveTripStopRow(tripStops, q);
            if (matched == null) {
                continue;
            }

            OptionalInt arrSecOpt = DelayFeatureBuilder.parseGtfsTimeToSeconds(matched.arrivalTime());
            if (arrSecOpt.isEmpty()) {
                continue;
            }

            DelayFeatureRow featureRow = new DelayFeatureRow(
                    matched.tripId(),
                    matched.stopSequence(),
                    summary.maxStopSeq(),
                    matched.stopId(),
                    matched.arrivalTime(),
                    matched.departureTime(),
                    arrSecOpt.getAsInt(),
                    summary.tripStartSec(),
                    matched.pickupType(),
                    matched.shapeDistTraveled(),
                    matched.routeId(),
                    matched.serviceId(),
                    matched.directionId(),
                    matched.routeType(),
                    matched.stopLat(),
                    matched.stopLon(),
                    summary.tripCrossesVistula()
            );

            if (!DelayFeatureBuilder.isSupportedRouteType(matched.routeType())) {
                results.put(q, DelayPrediction.zeroFallback("UNSUPPORTED_ROUTE_TYPE", featureRow));
                continue;
            }
            if (matched.stopSequence() == 0) {
                results.put(q, DelayPrediction.zeroFallback("FIRST_STOP", featureRow));
                continue;
            }

            toScore.add(new PendingScoring(q, featureRow));
            stopIdsForLoad.add(matched.stopId());
        }

        if (!toScore.isEmpty()) {
            Map<StopHourKey, Integer> stopsPerHourMap = featureRepository.findStopsPerHour(
                    stopIdsForLoad,
                    effectiveCalendarDate
            );

            float[][] features = new float[toScore.size()][DelayFeatureBuilder.FEATURE_COUNT];
            for (int i = 0; i < toScore.size(); i++) {
                DelayFeatureRow row = toScore.get(i).featureRow();
                int hour = Math.floorMod(row.arrivalSec() / 3600, 24);
                int stopsPerHour = stopsPerHourMap.getOrDefault(new StopHourKey(row.stopId(), hour), 0);
                features[i] = featureBuilder.build(row, serviceDate, stopsPerHour, meta);
            }

            float[] rawPredictions = runInference(features);
            for (int i = 0; i < toScore.size(); i++) {
                PendingScoring item = toScore.get(i);
                results.put(item.query(), DelayPrediction.predicted(rawPredictions[i], item.featureRow()));
            }
        }

        return results;
    }

    public DelayPredictionResponse predictSingle(String tripId, String stopId, String dateStr, Integer stopSequence) {
        LocalDate serviceDate = parseServiceDate(dateStr);
        if (!isReady()) {
            throw new OptiTransitException(
                    ErrorCode.DELAY_MODEL_UNAVAILABLE,
                    properties.isEnabled()
                            ? "Delay prediction model is unavailable: " + (loadError != null ? loadError : "not loaded")
                            : "Delay prediction model is disabled."
            );
        }

        String normalizedTripId = tripId != null ? tripId.trim() : "";
        String normalizedStopId = stopId != null ? stopId.trim() : "";
        if (normalizedTripId.isEmpty() || normalizedStopId.isEmpty()) {
            throw new OptiTransitException(
                    ErrorCode.MISSING_REQUEST_PARAMETER,
                    "Both 'tripId' and 'stopId' must be non-empty."
            );
        }

        DelayQuery query = new DelayQuery(normalizedTripId, normalizedStopId, stopSequence, null, true);
        Map<DelayQuery, DelayPrediction> predictions;
        try {
            predictions = predictBatch(List.of(query), serviceDate, serviceDate);
        } catch (OrtException ex) {
            throw new OptiTransitException(
                    ErrorCode.INTERNAL_SERVER_ERROR,
                    "Failed to run delay prediction inference.",
                    Map.of("tripId", normalizedTripId, "stopId", normalizedStopId),
                    ex
            );
        }

        DelayPrediction prediction = predictions.get(query);
        if (prediction == null) {
            Map<String, Object> details = new LinkedHashMap<>();
            details.put("tripId", normalizedTripId);
            details.put("stopId", normalizedStopId);
            if (stopSequence != null) {
                details.put("stopSequence", stopSequence);
            }
            throw new OptiTransitException(
                    ErrorCode.TRIP_NOT_FOUND,
                    "Stop '" + normalizedStopId + "' on trip '" + normalizedTripId + "' was not found in GTFS schedule.",
                    details
            );
        }

        DelayFeatureRow row = prediction.featureRow();
        int delaySec = prediction.delaySec();
        double rawRounded = Math.round(prediction.rawDelaySec() * 100.0) / 100.0;

        return DelayPredictionResponse.builder()
                .tripId(row.tripId())
                .stopId(row.stopId())
                .stopSequence(row.stopSequence())
                .serviceDate(serviceDate.toString())
                .routeId(row.routeId())
                .routeType(row.routeType())
                .scheduledArrival(row.arrivalTime())
                .scheduledDeparture(row.departureTime())
                .predictedDelaySec(delaySec)
                .rawPredictedDelaySec(rawRounded)
                .predictedArrival(DelayFeatureBuilder.shiftGtfsTime(row.arrivalTime(), delaySec))
                .predictedDeparture(DelayFeatureBuilder.shiftGtfsTime(row.departureTime(), delaySec))
                .supported(prediction.supported())
                .reason(prediction.reason())
                .build();
    }

    public float[] runInference(float[][] features) throws OrtException {
        OrtEnvironment env = this.environment;
        OrtSession currentSession = this.session;
        if (env == null || currentSession == null) {
            throw new IllegalStateException("ONNX delay prediction session is not initialized.");
        }
        int batchSize = features.length;
        if (batchSize == 0) {
            return new float[0];
        }
        try (OnnxTensor inputTensor = OnnxTensor.createTensor(env, features);
             OrtSession.Result result = currentSession.run(Map.of(this.inputName, inputTensor))) {
            Object rawOutput = result.get(0).getValue();
            float[] output = new float[batchSize];
            if (rawOutput instanceof float[][] matrix) {
                for (int i = 0; i < batchSize; i++) {
                    output[i] = matrix[i][0];
                }
                return output;
            }
            if (rawOutput instanceof float[] flat) {
                System.arraycopy(flat, 0, output, 0, batchSize);
                return output;
            }
            throw new IllegalStateException("Unexpected ONNX output tensor type: "
                    + (rawOutput == null ? "null" : rawOutput.getClass().getName()));
        }
    }

    private LocalDate parseServiceDate(String dateStr) {
        if (dateStr == null || dateStr.isBlank()) {
            return LocalDate.now(WARSAW_ZONE);
        }
        String trimmed = dateStr.trim();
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

    private TripSummary summarizeTrip(List<TripStopRow> stops) {
        if (stops == null || stops.isEmpty()) {
            return null;
        }
        int maxStopSeq = 0;
        int minArrSec = Integer.MAX_VALUE;
        boolean sawLeft = false;
        boolean sawRight = false;

        for (TripStopRow stop : stops) {
            if (stop.stopSequence() > maxStopSeq) {
                maxStopSeq = stop.stopSequence();
            }
            OptionalInt arrSec = DelayFeatureBuilder.parseGtfsTimeToSeconds(stop.arrivalTime());
            if (arrSec.isPresent() && arrSec.getAsInt() < minArrSec) {
                minArrSec = arrSec.getAsInt();
            }
            if (DelayFeatureBuilder.isRightBank(stop.stopLat(), stop.stopLon()) == 1) {
                sawRight = true;
            } else {
                sawLeft = true;
            }
        }
        if (minArrSec == Integer.MAX_VALUE) {
            return null;
        }
        return new TripSummary(maxStopSeq, minArrSec, sawLeft && sawRight);
    }

    private TripStopRow resolveTripStopRow(List<TripStopRow> tripStops, DelayQuery query) {
        List<TripStopRow> candidates = new ArrayList<>();
        for (TripStopRow stop : tripStops) {
            if (query.stopId().equals(stop.stopId())) {
                if (query.stopSequence() != null && stop.stopSequence() == query.stopSequence()) {
                    return stop;
                }
                candidates.add(stop);
            }
        }
        if (query.stopSequence() != null || candidates.isEmpty()) {
            return null;
        }
        if (candidates.size() == 1) {
            return candidates.get(0);
        }

        OptionalInt targetSecOpt = DelayFeatureBuilder.parseGtfsTimeToSeconds(query.targetTime());
        if (targetSecOpt.isPresent()) {
            int targetSec = targetSecOpt.getAsInt();
            TripStopRow best = null;
            int bestDiff = Integer.MAX_VALUE;
            for (TripStopRow candidate : candidates) {
                String candidateTime = query.matchDeparture() ? candidate.departureTime() : candidate.arrivalTime();
                OptionalInt candidateSecOpt = DelayFeatureBuilder.parseGtfsTimeToSeconds(candidateTime);
                if (candidateSecOpt.isEmpty()) {
                    continue;
                }
                int diff = Math.abs(candidateSecOpt.getAsInt() - targetSec);
                if (diff < bestDiff || (diff == bestDiff && !query.matchDeparture())) {
                    bestDiff = diff;
                    best = candidate;
                }
            }
            if (best != null) {
                return best;
            }
        }
        return query.matchDeparture() ? candidates.get(0) : candidates.get(candidates.size() - 1);
    }

    private record TripSummary(int maxStopSeq, int tripStartSec, boolean tripCrossesVistula) {
    }

    private record PendingScoring(DelayQuery query, DelayFeatureRow featureRow) {
    }
}
