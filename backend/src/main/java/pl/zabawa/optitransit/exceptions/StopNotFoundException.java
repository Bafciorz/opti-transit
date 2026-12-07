package pl.zabawa.optitransit.exceptions;

import java.util.Map;

public class StopNotFoundException extends OptiTransitException {

    public StopNotFoundException(String message) {
        super(ErrorCode.STOP_NOT_FOUND, message);
    }

    public StopNotFoundException(String message, Map<String, Object> details) {
        super(ErrorCode.STOP_NOT_FOUND, message, details);
    }
}
