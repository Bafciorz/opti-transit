package pl.zabawa.optitransit.exceptions;

import java.util.Map;

public class InvalidRoutingParameterException extends OptiTransitException {

    public InvalidRoutingParameterException(String message) {
        super(ErrorCode.INVALID_ROUTING_PARAMETER, message);
    }

    public InvalidRoutingParameterException(ErrorCode errorCode, String message, Map<String, Object> details) {
        super(errorCode, message, details);
    }
}
