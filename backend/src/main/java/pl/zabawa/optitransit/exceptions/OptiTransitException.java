package pl.zabawa.optitransit.exceptions;

import lombok.Getter;

import java.util.Collections;
import java.util.Map;

@Getter
public abstract class OptiTransitException extends RuntimeException {

    private final ErrorCode errorCode;
    private final Map<String, Object> details;

    protected OptiTransitException(ErrorCode errorCode, String message) {
        this(errorCode, message, Collections.emptyMap(), null);
    }

    protected OptiTransitException(ErrorCode errorCode, String message, Map<String, Object> details) {
        this(errorCode, message, details, null);
    }

    protected OptiTransitException(ErrorCode errorCode, String message, Throwable cause) {
        this(errorCode, message, Collections.emptyMap(), cause);
    }

    protected OptiTransitException(ErrorCode errorCode, String message, Map<String, Object> details, Throwable cause) {
        super(message != null && !message.isBlank() ? message : errorCode.getDefaultMessage(), cause);
        this.errorCode = errorCode;
        this.details = details == null ? Collections.emptyMap() : Collections.unmodifiableMap(details);
    }
}
