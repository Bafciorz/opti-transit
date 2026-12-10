package pl.zabawa.optitransit.endpoints.controllers;

import lombok.RequiredArgsConstructor;
import org.springframework.http.ResponseEntity;
import org.springframework.web.bind.annotation.RestController;
import pl.zabawa.optitransit.endpoints.StopEndpoint;
import pl.zabawa.optitransit.models.dtos.DepartureDto;
import pl.zabawa.optitransit.models.dtos.NearbyStopDto;
import pl.zabawa.optitransit.models.dtos.StopDto;
import pl.zabawa.optitransit.services.StopService;

import java.util.List;

@RestController
@RequiredArgsConstructor
public class StopController implements StopEndpoint {

    private final StopService stopService;

    @Override
    public ResponseEntity<List<StopDto>> searchStops(String query, int limit) {
        return ResponseEntity.ok(stopService.searchStops(query, limit));
    }

    @Override
    public ResponseEntity<List<NearbyStopDto>> getNearbyStops(double lat, double lon, double radiusMeters, int limit) {
        return ResponseEntity.ok(stopService.getNearbyStops(lat, lon, radiusMeters, limit));
    }

    @Override
    public ResponseEntity<StopDto> getStopById(String id) {
        return ResponseEntity.ok(stopService.getStopById(id));
    }

    @Override
    public ResponseEntity<List<StopDto>> getAllStops(int limit) {
        return ResponseEntity.ok(stopService.getAllStops(limit));
    }

    @Override
    public ResponseEntity<List<DepartureDto>> getDepartures(String id, String date, String time, int limit) {
        return ResponseEntity.ok(stopService.getDepartures(id, date, time, limit));
    }
}
