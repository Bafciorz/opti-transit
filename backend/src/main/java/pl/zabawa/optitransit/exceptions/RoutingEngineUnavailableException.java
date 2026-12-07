package pl.zabawa.optitransit.exceptions;

public class RoutingEngineUnavailableException extends OptiTransitException {

    public RoutingEngineUnavailableException(ErrorCode errorCode, String message, Throwable cause) {
        super(errorCode, message, cause);
    }

    public RoutingEngineUnavailableException(String message, Throwable cause) {
        super(ErrorCode.ROUTING_ENGINE_UNAVAILABLE, message, cause);
    }

    public RoutingEngineUnavailableException(String message) {
        super(ErrorCode.ROUTING_ENGINE_UNAVAILABLE, message);
    }
}
