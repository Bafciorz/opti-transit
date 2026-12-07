package pl.zabawa.optitransit.clients;

import lombok.RequiredArgsConstructor;
import lombok.extern.slf4j.Slf4j;
import org.springframework.stereotype.Component;
import org.springframework.web.client.ResourceAccessException;
import org.springframework.web.client.RestClient;
import org.springframework.web.client.RestClientResponseException;
import pl.zabawa.optitransit.exceptions.ErrorCode;
import pl.zabawa.optitransit.exceptions.OptiTransitException;
import pl.zabawa.optitransit.models.requests.RoutePlanRequest;
import pl.zabawa.optitransit.models.responses.RoutePlanResponse;
import pl.zabawa.optitransit.models.responses.RoutingEngineHealthResponse;

@Slf4j
@Component
@RequiredArgsConstructor
public class RoutingEngineClient {

    private final RestClient routingEngineRestClient;
    private final RoutingEngineErrorParser errorParser;

    public RoutePlanResponse planRoute(RoutePlanRequest request) {
        try {
            RoutePlanResponse response = routingEngineRestClient.get()
                    .uri(uriBuilder -> {
                        uriBuilder.path("/route")
                                .queryParam("from", request.getFrom())
                                .queryParam("to", request.getTo());
                        if (request.getDate() != null && !request.getDate().isBlank()) {
                            uriBuilder.queryParam("date", request.getDate());
                        }
                        if (request.getTime() != null && !request.getTime().isBlank()) {
                            uriBuilder.queryParam("time", request.getTime());
                        }
                        if (request.getExcludeModes() != null && !request.getExcludeModes().isEmpty()) {
                            uriBuilder.queryParam("exclude", String.join(",", request.getExcludeModes()));
                        }
                        if (request.getMaxTransfers() != null) {
                            uriBuilder.queryParam("max_transfers", request.getMaxTransfers());
                        }
                        if (request.getMinTransferSec() != null) {
                            uriBuilder.queryParam("min_transfer_sec", request.getMinTransferSec());
                        }
                        if (request.getMaxWalkSec() != null) {
                            uriBuilder.queryParam("max_walk_sec", request.getMaxWalkSec());
                        }
                        if (request.getMaxResults() != null) {
                            uriBuilder.queryParam("max_results", request.getMaxResults());
                        }
                        if (request.getExpandStopGroups() != null) {
                            uriBuilder.queryParam("expand_stop_groups", request.getExpandStopGroups());
                        }
                        return uriBuilder.build();
                    })
                    .retrieve()
                    .body(RoutePlanResponse.class);

            if (response == null) {
                throw new OptiTransitException(
                        ErrorCode.ROUTING_ENGINE_UNAVAILABLE,
                        "Routing engine returned an empty response."
                );
            }
            if (!response.isOk()) {
                throw errorParser.parseLogicalError(response.getErrorMessage());
            }
            return response;
        } catch (RestClientResponseException ex) {
            log.warn("Routing engine returned HTTP {}: {}", ex.getStatusCode(), ex.getResponseBodyAsString());
            throw errorParser.parseHttpError(ex);
        } catch (ResourceAccessException ex) {
            log.error("Unable to reach routing engine: {}", ex.getMessage());
            throw errorParser.parseConnectionError(ex);
        }
    }

    public RoutingEngineHealthResponse checkHealth() {
        try {
            RoutingEngineHealthResponse body = routingEngineRestClient.get()
                    .uri("/health")
                    .retrieve()
                    .body(RoutingEngineHealthResponse.class);

            if (body == null || body.getStatus() == null || body.getStatus().isBlank()) {
                return RoutingEngineHealthResponse.builder()
                        .status("UP")
                        .build();
            }
            return body;
        } catch (RestClientResponseException | ResourceAccessException ex) {
            log.warn("Routing engine health check failed: {}", ex.getMessage());
            return RoutingEngineHealthResponse.builder()
                    .status("DOWN")
                    .details(ex.getMessage())
                    .build();
        }
    }
}
