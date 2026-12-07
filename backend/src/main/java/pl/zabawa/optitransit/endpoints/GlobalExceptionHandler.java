package pl.zabawa.optitransit.endpoints;

import jakarta.servlet.http.HttpServletRequest;
import lombok.extern.slf4j.Slf4j;
import org.springframework.http.ResponseEntity;
import org.springframework.web.bind.MissingServletRequestParameterException;
import org.springframework.web.bind.annotation.ExceptionHandler;
import org.springframework.web.bind.annotation.RestControllerAdvice;
import org.springframework.web.method.annotation.MethodArgumentTypeMismatchException;
import pl.zabawa.optitransit.exceptions.ApiError;
import pl.zabawa.optitransit.exceptions.ErrorCode;
import pl.zabawa.optitransit.exceptions.OptiTransitException;

import java.time.Instant;
import java.util.Map;

@Slf4j
@RestControllerAdvice
public class GlobalExceptionHandler {

    @ExceptionHandler(OptiTransitException.class)
    public ResponseEntity<ApiError> handleOptiTransitException(
            OptiTransitException ex,
            HttpServletRequest request
    ) {
        ErrorCode errorCode = ex.getErrorCode();
        return buildResponse(errorCode, ex.getMessage(), request.getRequestURI(), ex.getDetails());
    }

    @ExceptionHandler(MissingServletRequestParameterException.class)
    public ResponseEntity<ApiError> handleMissingParameter(
            MissingServletRequestParameterException ex,
            HttpServletRequest request
    ) {
        String message = "Required parameter '" + ex.getParameterName() + "' is missing.";
        return buildResponse(
                ErrorCode.MISSING_REQUEST_PARAMETER,
                message,
                request.getRequestURI(),
                Map.of("parameter", ex.getParameterName())
        );
    }

    @ExceptionHandler(MethodArgumentTypeMismatchException.class)
    public ResponseEntity<ApiError> handleTypeMismatch(
            MethodArgumentTypeMismatchException ex,
            HttpServletRequest request
    ) {
        String expectedType = ex.getRequiredType() != null ? ex.getRequiredType().getSimpleName() : "valid value";
        String message = "Parameter '" + ex.getName() + "' must be of type " + expectedType + ".";
        return buildResponse(
                ErrorCode.INVALID_PARAMETER_TYPE,
                message,
                request.getRequestURI(),
                Map.of("parameter", ex.getName(), "rejectedValue", String.valueOf(ex.getValue()))
        );
    }

    @ExceptionHandler(Exception.class)
    public ResponseEntity<ApiError> handleUnexpectedException(
            Exception ex,
            HttpServletRequest request
    ) {
        log.error("Unhandled exception on {}", request.getRequestURI(), ex);
        return buildResponse(
                ErrorCode.INTERNAL_SERVER_ERROR,
                OptiTransitException.defaultMessageFor(ErrorCode.INTERNAL_SERVER_ERROR),
                request.getRequestURI(),
                Map.of()
        );
    }

    private ResponseEntity<ApiError> buildResponse(
            ErrorCode errorCode,
            String message,
            String path,
            Map<String, Object> details
    ) {
        var httpStatus = OptiTransitException.resolveHttpStatus(errorCode);
        ApiError body = ApiError.builder()
                .code(errorCode.name())
                .status(httpStatus.value())
                .error(httpStatus.getReasonPhrase())
                .message(message)
                .path(path)
                .timestamp(Instant.now())
                .details(details == null || details.isEmpty() ? null : details)
                .build();
        return ResponseEntity.status(httpStatus).body(body);
    }
}
