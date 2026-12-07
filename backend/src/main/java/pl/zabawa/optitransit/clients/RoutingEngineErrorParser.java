package pl.zabawa.optitransit.clients;

import com.fasterxml.jackson.databind.ObjectMapper;
import lombok.RequiredArgsConstructor;
import org.springframework.stereotype.Component;
import org.springframework.web.client.ResourceAccessException;
import org.springframework.web.client.RestClientResponseException;
import pl.zabawa.optitransit.exceptions.ErrorCode;
import pl.zabawa.optitransit.exceptions.OptiTransitException;

import java.net.SocketTimeoutException;
import java.util.HashMap;
import java.util.Locale;
import java.util.Map;
import java.util.Optional;

@Component
@RequiredArgsConstructor
public class RoutingEngineErrorParser {

    private final ObjectMapper objectMapper;

    public OptiTransitException parseHttpError(RestClientResponseException ex) {
        Optional<RoutingEngineErrorPayload> payloadOpt = tryReadPayload(ex.getResponseBodyAsString());

        if (ex.getStatusCode().is4xxClientError()) {
            if (payloadOpt.isPresent()) {
                return mapPayloadToException(payloadOpt.get());
            }
            return new OptiTransitException(
                    ErrorCode.INVALID_ROUTING_PARAMETER,
                    "Routing engine rejected request: " + ex.getStatusText()
            );
        }

        String serverMessage = payloadOpt
                .map(RoutingEngineErrorPayload::getErrorMessage)
                .filter(msg -> !msg.isBlank())
                .orElse("Routing engine failed with HTTP status " + ex.getStatusCode().value());
        return new OptiTransitException(ErrorCode.ROUTING_ENGINE_UNAVAILABLE, serverMessage, ex);
    }

    public OptiTransitException parseLogicalError(String errorMessage) {
        return mapPayloadToException(RoutingEngineErrorPayload.builder()
                .ok(false)
                .errorMessage(errorMessage)
                .build());
    }

    public OptiTransitException parseConnectionError(ResourceAccessException ex) {
        if (isTimeout(ex)) {
            return new OptiTransitException(
                    ErrorCode.ROUTING_ENGINE_TIMEOUT,
                    "Routing engine timed out while computing the route.",
                    ex
            );
        }
        return new OptiTransitException(
                ErrorCode.ROUTING_ENGINE_UNAVAILABLE,
                "Routing engine is currently unavailable.",
                ex
        );
    }

    private OptiTransitException mapPayloadToException(RoutingEngineErrorPayload payload) {
        String message = (payload.getErrorMessage() != null && !payload.getErrorMessage().isBlank())
                ? payload.getErrorMessage()
                : OptiTransitException.defaultMessageFor(ErrorCode.INVALID_ROUTING_PARAMETER);

        String normalizedMsg = message.toLowerCase(Locale.ROOT);
        String code = payload.getErrorCode() != null ? payload.getErrorCode().toUpperCase(Locale.ROOT) : "";

        Map<String, Object> details = new HashMap<>();
        if (payload.getSuggestions() != null && !payload.getSuggestions().isEmpty()) {
            details.put("suggestions", payload.getSuggestions());
        }

        ErrorCode resolvedCode = resolveErrorCode(code, normalizedMsg);
        return new OptiTransitException(resolvedCode, message, details);
    }

    private ErrorCode resolveErrorCode(String code, String normalizedMsg) {
        if ("STOP_NOT_FOUND".equals(code)
                || normalizedMsg.contains("nie znaleziono przystanku")
                || normalizedMsg.contains("stop not found")
                || normalizedMsg.contains("nieznany przystanek")) {
            return ErrorCode.STOP_NOT_FOUND;
        }

        if ("ROUTE_NOT_FOUND".equals(code)
                || "NO_ROUTE_FOUND".equals(code)
                || normalizedMsg.contains("brak polaczen")
                || normalizedMsg.contains("brak połączeń")
                || normalizedMsg.contains("nie znaleziono trasy")
                || normalizedMsg.contains("no route")) {
            return ErrorCode.ROUTE_NOT_FOUND;
        }

        if ("UNSUPPORTED_TRANSPORT_MODE".equals(code)
                || normalizedMsg.contains("tryb")
                || normalizedMsg.contains("mode")) {
            return ErrorCode.UNSUPPORTED_TRANSPORT_MODE;
        }

        return ErrorCode.INVALID_ROUTING_PARAMETER;
    }

    private Optional<RoutingEngineErrorPayload> tryReadPayload(String responseBody) {
        if (responseBody == null || responseBody.isBlank()) {
            return Optional.empty();
        }
        try {
            return Optional.of(objectMapper.readValue(responseBody, RoutingEngineErrorPayload.class));
        } catch (Exception ignored) {
            return Optional.empty();
        }
    }

    private boolean isTimeout(Throwable throwable) {
        Throwable current = throwable;
        while (current != null) {
            if (current instanceof SocketTimeoutException) {
                return true;
            }
            current = current.getCause();
        }
        return false;
    }
}
