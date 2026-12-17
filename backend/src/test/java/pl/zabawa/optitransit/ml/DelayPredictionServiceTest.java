package pl.zabawa.optitransit.ml;

import com.fasterxml.jackson.databind.ObjectMapper;
import org.junit.jupiter.api.Assumptions;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.extension.ExtendWith;
import org.mockito.Mock;
import org.mockito.junit.jupiter.MockitoExtension;
import org.springframework.core.io.DefaultResourceLoader;
import pl.zabawa.optitransit.config.DelayModelProperties;
import pl.zabawa.optitransit.exceptions.ErrorCode;
import pl.zabawa.optitransit.exceptions.OptiTransitException;
import pl.zabawa.optitransit.ml.DelayFeatureRepository.StopHourKey;
import pl.zabawa.optitransit.ml.DelayFeatureRepository.TripStopRow;
import pl.zabawa.optitransit.models.responses.DelayModelHealthResponse;

import java.nio.file.Files;
import java.nio.file.Path;
import java.time.LocalDate;
import java.util.List;
import java.util.Map;

import static org.junit.jupiter.api.Assertions.*;
import static org.mockito.ArgumentMatchers.anyCollection;
import static org.mockito.ArgumentMatchers.eq;
import static org.mockito.Mockito.when;

@ExtendWith(MockitoExtension.class)
class DelayPredictionServiceTest {

    @Mock
    private DelayFeatureRepository featureRepository;

    private final DelayFeatureBuilder featureBuilder = new DelayFeatureBuilder();
    private final ObjectMapper objectMapper = new ObjectMapper();
    private final DefaultResourceLoader resourceLoader = new DefaultResourceLoader();

    private DelayPredictionService createService(boolean enabled, String path) {
        DelayModelProperties props = new DelayModelProperties();
        props.setEnabled(enabled);
        props.setPath(path);
        return new DelayPredictionService(props, featureRepository, featureBuilder, objectMapper, resourceLoader);
    }

    @Test
    void init_WhenDisabled_ShouldReportDisabledAndReturnEmptyBatch() {
        DelayPredictionService service = createService(false, "../ml/models/delay_model.onnx");
        service.init();
        try {
            assertFalse(service.isReady());
            DelayModelHealthResponse health = service.checkHealth();
            assertEquals("DISABLED", health.getStatus());
            assertFalse(health.isEnabled());

            DelayQuery q = DelayQuery.forDeparture("T1", "700101", "08:00:00");
            assertTrue(service.predictBatchSafe(List.of(q), LocalDate.of(2026, 12, 17), null).isEmpty());

            OptiTransitException ex = assertThrows(
                    OptiTransitException.class,
                    () -> service.predictSingle("T1", "700101", "2026-12-17", null)
            );
            assertEquals(ErrorCode.DELAY_MODEL_UNAVAILABLE, ex.getErrorCode());
        } finally {
            service.destroy();
        }
    }

    @Test
    void init_WhenModelFileMissing_ShouldDegradeGracefully() {
        DelayPredictionService service = createService(true, "non-existent/delay_model.onnx");
        service.init();
        try {
            assertFalse(service.isReady());
            DelayModelHealthResponse health = service.checkHealth();
            assertEquals("DOWN", health.getStatus());
            assertTrue(health.isEnabled());
            assertNotNull(health.getDetails());
        } finally {
            service.destroy();
        }
    }

    @Test
    void realOnnxModel_ShouldLoadMetadataAndRunBatchInference() throws Exception {
        Path modelPath = Path.of("../ml/models/delay_model.onnx");
        Assumptions.assumeTrue(Files.isRegularFile(modelPath), "Skipping: delay_model.onnx not found at " + modelPath);

        DelayPredictionService service = createService(true, modelPath.toString());
        service.init();
        try {
            assertTrue(service.isReady(), "Expected ONNX model to load cleanly: " + service.checkHealth().getDetails());
            DelayModelHealthResponse health = service.checkHealth();
            assertEquals("UP", health.getStatus());
            assertEquals(1, health.getSchemaVersion());
            assertEquals(34, health.getFeatureCount());
            assertEquals(86.0f, health.getGlobalPrior());

            LocalDate date = LocalDate.of(2026, 12, 17);
            TripStopRow busStart = new TripStopRow("T_BUS", 0, "100101", "08:00:00", "08:00:00", 0, 0.0,
                    "102", "2026-12-17:PcS", 0, 3, 52.2300, 21.0100);
            TripStopRow busMid = new TripStopRow("T_BUS", 5, "700201", "08:15:00", "08:15:00", 0, 4.2,
                    "102", "2026-12-17:PcS", 0, 3, 52.2500, 21.0400);
            TripStopRow metroMid = new TripStopRow("T_METRO", 3, "500101", "08:10:00", "08:10:00", 0, 2.0,
                    "M1", "2026-12-17:PcS", 0, 1, 52.2300, 21.0100);

            when(featureRepository.findTripStopsByTripIds(anyCollection())).thenReturn(Map.of(
                    "T_BUS", List.of(busStart, busMid),
                    "T_METRO", List.of(metroMid)
            ));
            when(featureRepository.findStopsPerHour(anyCollection(), eq(date))).thenReturn(Map.of(
                    new StopHourKey("700201", 8), 18
            ));

            DelayQuery qFirst = DelayQuery.byStopSequence("T_BUS", "100101", 0, "08:00:00");
            DelayQuery qBus = DelayQuery.byStopSequence("T_BUS", "700201", 5, "08:15:00");
            DelayQuery qMetro = DelayQuery.byStopSequence("T_METRO", "500101", 3, "08:10:00");

            Map<DelayQuery, DelayPrediction> preds1 = service.predictBatch(List.of(qFirst, qBus, qMetro), date, date);
            Map<DelayQuery, DelayPrediction> preds2 = service.predictBatch(List.of(qBus), date, date);

            DelayPrediction pFirst = preds1.get(qFirst);
            assertNotNull(pFirst);
            assertFalse(pFirst.supported());
            assertEquals("FIRST_STOP", pFirst.reason());
            assertEquals(0, pFirst.delaySec());

            DelayPrediction pMetro = preds1.get(qMetro);
            assertNotNull(pMetro);
            assertFalse(pMetro.supported());
            assertEquals("UNSUPPORTED_ROUTE_TYPE", pMetro.reason());
            assertEquals(0, pMetro.delaySec());

            DelayPrediction pBus = preds1.get(qBus);
            assertNotNull(pBus);
            assertTrue(pBus.supported());
            assertNull(pBus.reason());
            assertTrue(Float.isFinite(pBus.rawDelaySec()));
            assertTrue(pBus.delaySec() >= -600 && pBus.delaySec() <= 3600,
                    "Unexpected delay prediction: " + pBus.delaySec());
            assertEquals(pBus.rawDelaySec(), preds2.get(qBus).rawDelaySec(), 1e-4f);

            when(featureRepository.findTripStopsByTripIds(anyCollection())).thenReturn(Map.of());
            OptiTransitException notFound = assertThrows(
                    OptiTransitException.class,
                    () -> service.predictSingle("MISSING", "700201", "2026-12-17", null)
            );
            assertEquals(ErrorCode.TRIP_NOT_FOUND, notFound.getErrorCode());
        } finally {
            service.destroy();
        }
    }
}
