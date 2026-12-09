package pl.zabawa.optitransit.endpoints.controllers;

import lombok.RequiredArgsConstructor;
import org.springframework.http.ResponseEntity;
import org.springframework.web.bind.annotation.RestController;
import pl.zabawa.optitransit.endpoints.VehicleEndpoint;
import pl.zabawa.optitransit.models.dtos.VehiclePositionDto;
import pl.zabawa.optitransit.services.VehicleService;

import java.util.List;

@RestController
@RequiredArgsConstructor
public class VehicleController implements VehicleEndpoint {

    private final VehicleService vehicleService;

    @Override
    public ResponseEntity<List<VehiclePositionDto>> getLiveVehicles(
            String routeId,
            Double minLat,
            Double maxLat,
            Double minLon,
            Double maxLon,
            int maxAgeMinutes,
            int limit
    ) {
        return ResponseEntity.ok(vehicleService.getLiveVehicles(
                routeId, minLat, maxLat, minLon, maxLon, maxAgeMinutes, limit
        ));
    }
}
