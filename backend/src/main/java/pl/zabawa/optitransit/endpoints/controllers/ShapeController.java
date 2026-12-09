package pl.zabawa.optitransit.endpoints.controllers;

import lombok.RequiredArgsConstructor;
import org.springframework.http.ResponseEntity;
import org.springframework.web.bind.annotation.RestController;
import pl.zabawa.optitransit.endpoints.ShapeEndpoint;
import pl.zabawa.optitransit.models.dtos.ShapePointDto;
import pl.zabawa.optitransit.models.responses.TripShapeResponse;
import pl.zabawa.optitransit.services.ShapeService;

import java.util.List;

@RestController
@RequiredArgsConstructor
public class ShapeController implements ShapeEndpoint {

    private final ShapeService shapeService;

    @Override
    public ResponseEntity<TripShapeResponse> getShapeByTripId(String tripId) {
        return ResponseEntity.ok(shapeService.getShapeByTripId(tripId));
    }

    @Override
    public ResponseEntity<List<ShapePointDto>> getShapePoints(String shapeId) {
        return ResponseEntity.ok(shapeService.getShapePoints(shapeId));
    }
}
