package pl.zabawa.optitransit.endpoints;

import io.swagger.v3.oas.annotations.Operation;
import io.swagger.v3.oas.annotations.Parameter;
import io.swagger.v3.oas.annotations.responses.ApiResponse;
import io.swagger.v3.oas.annotations.responses.ApiResponses;
import io.swagger.v3.oas.annotations.tags.Tag;
import org.springframework.http.ResponseEntity;
import org.springframework.web.bind.annotation.GetMapping;
import org.springframework.web.bind.annotation.PathVariable;
import org.springframework.web.bind.annotation.RequestMapping;
import pl.zabawa.optitransit.models.dtos.ShapePointDto;
import pl.zabawa.optitransit.models.responses.TripShapeResponse;

import java.util.List;

@Tag(name = "Shapes", description = "Endpoints for retrieving GTFS route and trip polyline geometry for map rendering")
@RequestMapping("/api/v1")
public interface ShapeEndpoint {

    @Operation(
            summary = "Get polyline geometry for a specific trip",
            description = "Returns ordered GPS coordinates and route styling metadata for the given GTFS trip_id (can be taken from /api/v1/routes/plan or /api/v1/stops/{id}/departures)."
    )
    @ApiResponses(value = {
            @ApiResponse(responseCode = "200", description = "Successfully retrieved trip shape"),
            @ApiResponse(responseCode = "404", description = "Trip or its shape geometry not found")
    })
    @GetMapping("/trips/{tripId}/shape")
    ResponseEntity<TripShapeResponse> getShapeByTripId(
            @Parameter(description = "GTFS Trip ID", example = "2026-12-09:18:PtS:05:0812")
            @PathVariable String tripId
    );

    @Operation(
            summary = "Get polyline geometry points by GTFS shape ID",
            description = "Returns ordered GPS points from gtfs_shapes for the given shape_id."
    )
    @ApiResponses(value = {
            @ApiResponse(responseCode = "200", description = "Successfully retrieved shape points"),
            @ApiResponse(responseCode = "404", description = "Shape not found")
    })
    @GetMapping("/shapes/{shapeId}")
    ResponseEntity<List<ShapePointDto>> getShapePoints(
            @Parameter(description = "GTFS Shape ID", example = "SHP_18_0")
            @PathVariable String shapeId
    );
}
