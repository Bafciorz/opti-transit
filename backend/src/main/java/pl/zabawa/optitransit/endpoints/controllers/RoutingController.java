package pl.zabawa.optitransit.endpoints.controllers;

import lombok.RequiredArgsConstructor;
import org.springframework.http.HttpStatus;
import org.springframework.http.ResponseEntity;
import org.springframework.web.bind.annotation.RestController;
import pl.zabawa.optitransit.endpoints.RoutingEndpoint;
import pl.zabawa.optitransit.models.requests.RoutePlanRequest;
import pl.zabawa.optitransit.models.responses.RoutePlanResponse;
import pl.zabawa.optitransit.models.responses.RoutingEngineHealthResponse;
import pl.zabawa.optitransit.services.RoutingService;

import java.util.List;

@RestController
@RequiredArgsConstructor
public class RoutingController implements RoutingEndpoint {

    private final RoutingService routingService;

    @Override
    public ResponseEntity<RoutePlanResponse> planRoute(
            String from,
            String to,
            String date,
            String time,
            List<String> exclude,
            Integer maxTransfers,
            Integer minTransferSec,
            Integer maxWalkSec,
            Integer maxResults,
            Boolean expandStopGroups
    ) {
        RoutePlanRequest request = RoutePlanRequest.builder()
                .from(from)
                .to(to)
                .date(date)
                .time(time)
                .excludeModes(exclude)
                .maxTransfers(maxTransfers)
                .minTransferSec(minTransferSec)
                .maxWalkSec(maxWalkSec)
                .maxResults(maxResults)
                .expandStopGroups(expandStopGroups)
                .build();

        return ResponseEntity.ok(routingService.planRoute(request));
    }

    @Override
    public ResponseEntity<RoutingEngineHealthResponse> checkRoutingEngineHealth() {
        RoutingEngineHealthResponse health = routingService.checkHealth();
        if ("DOWN".equalsIgnoreCase(health.getStatus())) {
            return ResponseEntity.status(HttpStatus.SERVICE_UNAVAILABLE).body(health);
        }
        return ResponseEntity.ok(health);
    }
}
