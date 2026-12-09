package pl.zabawa.optitransit.endpoints.controllers;

import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.extension.ExtendWith;
import org.mockito.InjectMocks;
import org.mockito.Mock;
import org.mockito.junit.jupiter.MockitoExtension;
import org.springframework.http.ResponseEntity;
import pl.zabawa.optitransit.models.dtos.VehiclePositionDto;
import pl.zabawa.optitransit.services.VehicleService;

import java.util.List;

import static org.junit.jupiter.api.Assertions.*;
import static org.mockito.Mockito.when;

@ExtendWith(MockitoExtension.class)
class VehicleControllerTest {

    @Mock
    private VehicleService vehicleService;

    @InjectMocks
    private VehicleController vehicleController;

    @Test
    void getLiveVehicles_ShouldReturn200WithVehicleList() {
        VehiclePositionDto dto = VehiclePositionDto.builder()
                .vehicleId("V/17/1")
                .routeShortName("17")
                .latitude(52.23)
                .longitude(21.01)
                .build();
        when(vehicleService.getLiveVehicles("17", null, null, null, null, 5, 200))
                .thenReturn(List.of(dto));

        ResponseEntity<List<VehiclePositionDto>> response =
                vehicleController.getLiveVehicles("17", null, null, null, null, 5, 200);

        assertEquals(200, response.getStatusCode().value());
        assertNotNull(response.getBody());
        assertEquals(1, response.getBody().size());
        assertEquals("V/17/1", response.getBody().get(0).getVehicleId());
    }
}
