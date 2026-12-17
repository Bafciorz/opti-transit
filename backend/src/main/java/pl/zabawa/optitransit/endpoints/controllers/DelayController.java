package pl.zabawa.optitransit.endpoints.controllers;

import lombok.RequiredArgsConstructor;
import org.springframework.http.HttpStatus;
import org.springframework.http.ResponseEntity;
import org.springframework.web.bind.annotation.RestController;
import pl.zabawa.optitransit.endpoints.DelayEndpoint;
import pl.zabawa.optitransit.ml.DelayPredictionService;
import pl.zabawa.optitransit.models.responses.DelayModelHealthResponse;
import pl.zabawa.optitransit.models.responses.DelayPredictionResponse;

@RestController
@RequiredArgsConstructor
public class DelayController implements DelayEndpoint {

    private final DelayPredictionService delayPredictionService;

    @Override
    public ResponseEntity<DelayModelHealthResponse> checkDelayModelHealth() {
        DelayModelHealthResponse health = delayPredictionService.checkHealth();
        if ("DOWN".equalsIgnoreCase(health.getStatus())) {
            return ResponseEntity.status(HttpStatus.SERVICE_UNAVAILABLE).body(health);
        }
        return ResponseEntity.ok(health);
    }

    @Override
    public ResponseEntity<DelayPredictionResponse> predictDelay(
            String tripId,
            String stopId,
            String date,
            Integer stopSequence
    ) {
        return ResponseEntity.ok(delayPredictionService.predictSingle(tripId, stopId, date, stopSequence));
    }
}
