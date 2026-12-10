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
import pl.zabawa.optitransit.models.dtos.VehiclePositionDto;

import java.util.List;

@Tag(name = "Vehicles", description = "Endpoints for live public transit vehicle GPS positions")
@RequestMapping("/api/v1/vehicles")
public interface VehicleEndpoint {

    @Operation(
            summary = "Get latest live vehicle GPS positions",
            description = "Returns the most recent position of each active vehicle within the specified time window, optionally filtered by line/route ID or map bounding box."
    )
    @ApiResponses(value = {
            @ApiResponse(responseCode = "200", description = "Successfully retrieved live vehicle positions"),
            @ApiResponse(responseCode = "400", description = "Invalid bounding box coordinates")
    })
    @GetMapping
    ResponseEntity<List<VehiclePositionDto>> getLiveVehicles(
            @Parameter(description = "Optional route/line ID to filter vehicles (e.g. '17', '503')", example = "17")
            @RequestParam(required = false) String routeId,
            @Parameter(description = "Bounding box south latitude", example = "52.20")
            @RequestParam(required = false) Double minLat,
            @Parameter(description = "Bounding box north latitude", example = "52.26")
            @RequestParam(required = false) Double maxLat,
            @Parameter(description = "Bounding box west longitude", example = "20.96")
            @RequestParam(required = false) Double minLon,
            @Parameter(description = "Bounding box east longitude", example = "21.06")
            @RequestParam(required = false) Double maxLon,
            @Parameter(description = "Maximum age of GPS signal in minutes (1-60, default 5)", example = "5")
            @RequestParam(defaultValue = "5") int maxAgeMinutes,
            @Parameter(description = "Maximum number of vehicles to return (1-1000, default 200)", example = "200")
            @RequestParam(defaultValue = "200") int limit
    );
}
