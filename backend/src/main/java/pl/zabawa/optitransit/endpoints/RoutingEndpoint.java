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
import pl.zabawa.optitransit.models.responses.RoutePlanResponse;
import pl.zabawa.optitransit.models.responses.RoutingEngineHealthResponse;

import java.util.List;

@Tag(name = "Routing", description = "Endpoints for planning public transit routes via the C++ routing engine")
@RequestMapping("/api/v1/routes")
public interface RoutingEndpoint {

    @Operation(
            summary = "Plan public transit routes between two stops",
            description = "Queries the C++ Time-Dependent A* routing engine and returns multiple route variants (FASTEST, DIRECT, FEWER_TRANSFERS, etc.) enriched with stop coordinates when available."
    )
    @ApiResponses(value = {
            @ApiResponse(responseCode = "200", description = "Successfully calculated routes"),
            @ApiResponse(responseCode = "400", description = "Invalid routing parameters or unsupported transport mode"),
            @ApiResponse(responseCode = "404", description = "Stop or route not found"),
            @ApiResponse(responseCode = "503", description = "Routing engine is unavailable"),
            @ApiResponse(responseCode = "504", description = "Routing engine timed out")
    })
    @GetMapping("/plan")
    ResponseEntity<RoutePlanResponse> planRoute(
            @Parameter(description = "Origin stop name or GTFS stop_id", example = "Centrum", required = true)
            @RequestParam String from,
            @Parameter(description = "Destination stop name or GTFS stop_id", example = "Dw. Wileński", required = true)
            @RequestParam String to,
            @Parameter(description = "Travel date in YYYY-MM-DD format (defaults to current date)", example = "2026-12-07")
            @RequestParam(required = false) String date,
            @Parameter(description = "Departure time in HH:mm or HH:mm:ss format (defaults to current time)", example = "08:30")
            @RequestParam(required = false) String time,
            @Parameter(description = "Transport modes to exclude (comma-separated or repeated: tram, metro, rail, bus)", example = "rail")
            @RequestParam(required = false) List<String> exclude,
            @Parameter(description = "Maximum number of transfers (0-10)", example = "3")
            @RequestParam(defaultValue = "3") Integer maxTransfers,
            @Parameter(description = "Minimum transfer buffer in seconds", example = "0")
            @RequestParam(defaultValue = "0") Integer minTransferSec,
            @Parameter(description = "Maximum walking duration in seconds", example = "1200")
            @RequestParam(defaultValue = "1200") Integer maxWalkSec,
            @Parameter(description = "Maximum number of route variants to return (1-10)", example = "4")
            @RequestParam(defaultValue = "4") Integer maxResults,
            @Parameter(description = "Expand stop names to entire stop groups/hubs", example = "true")
            @RequestParam(defaultValue = "true") Boolean expandStopGroups
    );

    @Operation(
            summary = "Check routing engine availability",
            description = "Returns the health status of the C++ routing engine HTTP service."
    )
    @ApiResponses(value = {
            @ApiResponse(responseCode = "200", description = "Routing engine is up and ready"),
            @ApiResponse(responseCode = "503", description = "Routing engine is down or unreachable")
    })
    @GetMapping("/health")
    ResponseEntity<RoutingEngineHealthResponse> checkRoutingEngineHealth();
}
