package pl.zabawa.optitransit.exceptions;

import lombok.Getter;
import org.springframework.http.HttpStatus;

import java.util.Collections;
import java.util.Map;

@Getter
public class OptiTransitException extends RuntimeException {

    private final ErrorCode errorCode;
    private final Map<String, Object> details;

    public OptiTransitException(ErrorCode errorCode) {
        this(errorCode, defaultMessageFor(errorCode), Collections.emptyMap(), null);
    }

    public OptiTransitException(ErrorCode errorCode, String message) {
        this(errorCode, message, Collections.emptyMap(), null);
    }

    public OptiTransitException(ErrorCode errorCode, String message, Map<String, Object> details) {
        this(errorCode, message, details, null);
    }

    public OptiTransitException(ErrorCode errorCode, String message, Throwable cause) {
        this(errorCode, message, Collections.emptyMap(), cause);
    }

    public OptiTransitException(ErrorCode errorCode, String message, Map<String, Object> details, Throwable cause) {
        super(message != null && !message.isBlank() ? message : defaultMessageFor(errorCode), cause);
        this.errorCode = errorCode;
        this.details = details == null ? Collections.emptyMap() : Collections.unmodifiableMap(details);
    }

    public HttpStatus getHttpStatus() {
        return resolveHttpStatus(errorCode);
    }

    public static HttpStatus resolveHttpStatus(ErrorCode errorCode) {
        return switch (errorCode) {
            case STOP_NOT_FOUND, ROUTE_NOT_FOUND, TRIP_NOT_FOUND, SHAPE_NOT_FOUND -> HttpStatus.NOT_FOUND;
            case INVALID_ROUTING_PARAMETER,
                 UNSUPPORTED_TRANSPORT_MODE,
                 INVALID_COORDINATES,
                 INVALID_DATE_FORMAT,
                 INVALID_TIME_FORMAT,
                 MISSING_REQUEST_PARAMETER,
                 INVALID_PARAMETER_TYPE -> HttpStatus.BAD_REQUEST;
            case ROUTING_ENGINE_UNAVAILABLE, DELAY_MODEL_UNAVAILABLE -> HttpStatus.SERVICE_UNAVAILABLE;
            case ROUTING_ENGINE_TIMEOUT -> HttpStatus.GATEWAY_TIMEOUT;
            case INTERNAL_SERVER_ERROR -> HttpStatus.INTERNAL_SERVER_ERROR;
        };
    }

    public static String defaultMessageFor(ErrorCode errorCode) {
        return switch (errorCode) {
            case STOP_NOT_FOUND -> "Requested stop was not found.";
            case ROUTE_NOT_FOUND -> "No route found for the given criteria.";
            case TRIP_NOT_FOUND -> "Requested trip was not found.";
            case SHAPE_NOT_FOUND -> "Requested route shape geometry was not found.";
            case INVALID_ROUTING_PARAMETER -> "Invalid routing request parameter.";
            case UNSUPPORTED_TRANSPORT_MODE -> "Unsupported transport mode specified.";
            case INVALID_COORDINATES -> "Latitude or longitude is out of valid range.";
            case INVALID_DATE_FORMAT -> "Date must be formatted as YYYY-MM-DD.";
            case INVALID_TIME_FORMAT -> "Time must be formatted as HH:mm or HH:mm:ss.";
            case MISSING_REQUEST_PARAMETER -> "Required request parameter is missing.";
            case INVALID_PARAMETER_TYPE -> "Request parameter has an invalid type.";
            case ROUTING_ENGINE_UNAVAILABLE -> "Routing engine is currently unavailable.";
            case ROUTING_ENGINE_TIMEOUT -> "Routing engine did not respond in time.";
            case DELAY_MODEL_UNAVAILABLE -> "Delay prediction model is currently unavailable.";
            case INTERNAL_SERVER_ERROR -> "An unexpected server error occurred.";
        };
    }
}
