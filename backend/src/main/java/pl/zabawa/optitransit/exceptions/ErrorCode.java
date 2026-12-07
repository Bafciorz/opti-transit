package pl.zabawa.optitransit.exceptions;

import lombok.Getter;
import lombok.RequiredArgsConstructor;
import org.springframework.http.HttpStatus;

@Getter
@RequiredArgsConstructor
public enum ErrorCode {

    STOP_NOT_FOUND(HttpStatus.NOT_FOUND, "Requested stop was not found."),
    ROUTE_NOT_FOUND(HttpStatus.NOT_FOUND, "No route found for the given criteria."),
    INVALID_ROUTING_PARAMETER(HttpStatus.BAD_REQUEST, "Invalid routing request parameter."),
    UNSUPPORTED_TRANSPORT_MODE(HttpStatus.BAD_REQUEST, "Unsupported transport mode specified."),
    MISSING_REQUEST_PARAMETER(HttpStatus.BAD_REQUEST, "Required request parameter is missing."),
    INVALID_PARAMETER_TYPE(HttpStatus.BAD_REQUEST, "Request parameter has an invalid type."),
    ROUTING_ENGINE_UNAVAILABLE(HttpStatus.SERVICE_UNAVAILABLE, "Routing engine is currently unavailable."),
    ROUTING_ENGINE_TIMEOUT(HttpStatus.GATEWAY_TIMEOUT, "Routing engine did not respond in time."),
    INTERNAL_SERVER_ERROR(HttpStatus.INTERNAL_SERVER_ERROR, "An unexpected server error occurred.");

    private final HttpStatus httpStatus;
    private final String defaultMessage;
}
