package pl.zabawa.optitransit.endpoints.controllers;

import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.extension.ExtendWith;
import org.mockito.InjectMocks;
import org.mockito.Mock;
import org.mockito.junit.jupiter.MockitoExtension;
import org.springframework.http.ResponseEntity;
import pl.zabawa.optitransit.models.responses.RoutePlanResponse;
import pl.zabawa.optitransit.models.responses.RoutingEngineHealthResponse;
import pl.zabawa.optitransit.services.RoutingService;

import java.util.List;

import static org.junit.jupiter.api.Assertions.*;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.Mockito.when;

@ExtendWith(MockitoExtension.class)
class RoutingControllerTest {

    @Mock
    private RoutingService routingService;

    @InjectMocks
    private RoutingController routingController;

    @Test
    void planRoute_ShouldReturn200WithRoutePlanResponse() {
        RoutePlanResponse expected = RoutePlanResponse.builder()
                .ok(true)
                .originLabel("Centrum")
                .destinationLabel("Dw. Wileński")
                .journeys(List.of())
                .build();
        when(routingService.planRoute(any())).thenReturn(expected);

        ResponseEntity<RoutePlanResponse> response = routingController.planRoute(
                "Centrum", "Dw. Wileński", "2026-12-07", "08:30",
                List.of("rail"), 3, 0, 1200, 4, true
        );

        assertEquals(200, response.getStatusCode().value());
        assertNotNull(response.getBody());
        assertEquals("Centrum", response.getBody().getOriginLabel());
    }

    @Test
    void checkRoutingEngineHealth_WhenUp_ShouldReturn200() {
        when(routingService.checkHealth()).thenReturn(
                RoutingEngineHealthResponse.builder().status("ok").build()
        );

        ResponseEntity<RoutingEngineHealthResponse> response = routingController.checkRoutingEngineHealth();

        assertEquals(200, response.getStatusCode().value());
        assertNotNull(response.getBody());
        assertEquals("ok", response.getBody().getStatus());
    }

    @Test
    void checkRoutingEngineHealth_WhenDown_ShouldReturn503() {
        when(routingService.checkHealth()).thenReturn(
                RoutingEngineHealthResponse.builder().status("DOWN").details("Connection refused").build()
        );

        ResponseEntity<RoutingEngineHealthResponse> response = routingController.checkRoutingEngineHealth();

        assertEquals(503, response.getStatusCode().value());
        assertNotNull(response.getBody());
        assertEquals("DOWN", response.getBody().getStatus());
    }
}
