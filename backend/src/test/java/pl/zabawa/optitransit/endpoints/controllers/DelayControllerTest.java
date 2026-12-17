package pl.zabawa.optitransit.endpoints.controllers;

import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.extension.ExtendWith;
import org.mockito.InjectMocks;
import org.mockito.Mock;
import org.mockito.junit.jupiter.MockitoExtension;
import org.springframework.http.ResponseEntity;
import pl.zabawa.optitransit.ml.DelayPredictionService;
import pl.zabawa.optitransit.models.responses.DelayModelHealthResponse;
import pl.zabawa.optitransit.models.responses.DelayPredictionResponse;

import static org.junit.jupiter.api.Assertions.*;
import static org.mockito.Mockito.when;

@ExtendWith(MockitoExtension.class)
class DelayControllerTest {

    @Mock
    private DelayPredictionService delayPredictionService;

    @InjectMocks
    private DelayController delayController;

    @Test
    void checkHealth_WhenUpOrDisabled_ShouldReturn200() {
        when(delayPredictionService.checkHealth()).thenReturn(
                DelayModelHealthResponse.builder().status("UP").enabled(true).schemaVersion(1).build()
        );
        ResponseEntity<DelayModelHealthResponse> up = delayController.checkDelayModelHealth();
        assertEquals(200, up.getStatusCode().value());
        assertEquals("UP", up.getBody().getStatus());

        when(delayPredictionService.checkHealth()).thenReturn(
                DelayModelHealthResponse.builder().status("DISABLED").enabled(false).build()
        );
        ResponseEntity<DelayModelHealthResponse> disabled = delayController.checkDelayModelHealth();
        assertEquals(200, disabled.getStatusCode().value());
    }

    @Test
    void checkHealth_WhenDown_ShouldReturn503() {
        when(delayPredictionService.checkHealth()).thenReturn(
                DelayModelHealthResponse.builder().status("DOWN").enabled(true).details("File not found").build()
        );
        ResponseEntity<DelayModelHealthResponse> down = delayController.checkDelayModelHealth();
        assertEquals(503, down.getStatusCode().value());
    }

    @Test
    void predictDelay_ShouldReturn200() {
        DelayPredictionResponse expected = DelayPredictionResponse.builder()
                .tripId("T1")
                .stopId("700201")
                .predictedDelaySec(75)
                .supported(true)
                .build();
        when(delayPredictionService.predictSingle("T1", "700201", "2026-12-17", 5)).thenReturn(expected);

        ResponseEntity<DelayPredictionResponse> response = delayController.predictDelay("T1", "700201", "2026-12-17", 5);
        assertEquals(200, response.getStatusCode().value());
        assertEquals(75, response.getBody().getPredictedDelaySec());
    }
}
