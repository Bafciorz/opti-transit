package pl.zabawa.optitransit.endpoints;

import io.swagger.v3.oas.annotations.Operation;
import io.swagger.v3.oas.annotations.Parameter;
import io.swagger.v3.oas.annotations.responses.ApiResponse;
import io.swagger.v3.oas.annotations.responses.ApiResponses;
import io.swagger.v3.oas.annotations.tags.Tag;
import org.springframework.http.ResponseEntity;
import org.springframework.web.bind.annotation.GetMapping;
import org.springframework.web.bind.annotation.RequestMapping;
import org.springframework.web.bind.annotation.RequestParam;
import pl.zabawa.optitransit.models.responses.DelayModelHealthResponse;
import pl.zabawa.optitransit.models.responses.DelayPredictionResponse;

@Tag(name = "Delays", description = "Endpoints for ML-based transit delay predictions (ONNX Runtime)")
@RequestMapping("/api/v1/delays")
public interface DelayEndpoint {

    @Operation(
            summary = "Check ML delay prediction model status and metadata",
            description = "Returns ONNX model load status (UP, DOWN, DISABLED) along with embedded opti_meta diagnostic fields."
    )
    @ApiResponses(value = {
            @ApiResponse(responseCode = "200", description = "Model is loaded or intentionally disabled"),
            @ApiResponse(responseCode = "503", description = "Model is enabled but failed to load")
    })
    @GetMapping("/health")
    ResponseEntity<DelayModelHealthResponse> checkDelayModelHealth();

    @Operation(
            summary = "Predict delay in seconds for a specific trip and stop",
            description = "Computes the 34 GTFS-based features and runs ONNX Runtime inference for trams (route_type=0) and buses (route_type=3). Returns 0 s for unsupported modes or stop_sequence=0."
    )
    @ApiResponses(value = {
            @ApiResponse(responseCode = "200", description = "Prediction computed"),
            @ApiResponse(responseCode = "400", description = "Invalid date format or missing parameters"),
            @ApiResponse(responseCode = "404", description = "Trip stop not found in GTFS schedule"),
            @ApiResponse(responseCode = "503", description = "Delay prediction model is unavailable or disabled")
    })
    @GetMapping("/predict")
    ResponseEntity<DelayPredictionResponse> predictDelay(
            @Parameter(description = "GTFS Trip ID", example = "2026-12-17:18:PcS:05:0812", required = true)
            @RequestParam String tripId,
            @Parameter(description = "GTFS Stop ID", example = "700901", required = true)
            @RequestParam String stopId,
            @Parameter(description = "Service date in YYYY-MM-DD format (defaults to current Warsaw date)", example = "2026-12-17")
            @RequestParam(required = false) String date,
            @Parameter(description = "Optional GTFS stop_sequence to disambiguate repeated stops on a loop", example = "12")
            @RequestParam(required = false) Integer stopSequence
    );
}
