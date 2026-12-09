package pl.zabawa.optitransit.services;

import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.extension.ExtendWith;
import org.mockito.InjectMocks;
import org.mockito.Mock;
import org.mockito.junit.jupiter.MockitoExtension;
import pl.zabawa.optitransit.exceptions.ErrorCode;
import pl.zabawa.optitransit.exceptions.OptiTransitException;
import pl.zabawa.optitransit.models.dtos.VehiclePositionDto;
import pl.zabawa.optitransit.repositories.VehiclePositionRepository;

import java.time.Instant;
import java.util.List;

import static org.junit.jupiter.api.Assertions.*;
import static org.mockito.ArgumentMatchers.*;
import static org.mockito.Mockito.*;

@ExtendWith(MockitoExtension.class)
class VehicleServiceTest {

    @Mock
    private VehiclePositionRepository vehiclePositionRepository;

    @InjectMocks
    private VehicleService vehicleService;

    @Test
    void getLiveVehicles_ShouldReturnFormattedVehicleDtos() {
        VehiclePositionRepository.LiveVehicleProjection projection = mock(VehiclePositionRepository.LiveVehicleProjection.class);
        Instant now = Instant.now();
        when(projection.getVehicleId()).thenReturn("V/17/1");
        when(projection.getRouteId()).thenReturn("17");
        when(projection.getRouteShortName()).thenReturn("17");
        when(projection.getRouteType()).thenReturn(0);
        when(projection.getRouteColor()).thenReturn("B60000");
        when(projection.getRouteTextColor()).thenReturn("FFFFFF");
        when(projection.getBrigade()).thenReturn("05");
        when(projection.getLatitude()).thenReturn(52.2301);
        when(projection.getLongitude()).thenReturn(21.0115);
        when(projection.getVehicleLabel()).thenReturn("17/05");
        when(projection.getTime()).thenReturn(now);
        when(projection.getFetchedAt()).thenReturn(now);

        when(vehiclePositionRepository.findLatestVehicles(any(), eq("17"), eq(52.20), eq(52.26), eq(20.96), eq(21.06), eq(200)))
                .thenReturn(List.of(projection));

        List<VehiclePositionDto> result = vehicleService.getLiveVehicles(
                " 17 ", 52.20, 52.26, 20.96, 21.06, 5, 200
        );

        assertEquals(1, result.size());
        VehiclePositionDto dto = result.get(0);
        assertEquals("V/17/1", dto.getVehicleId());
        assertEquals("17", dto.getRouteShortName());
        assertEquals("#B60000", dto.getRouteColor());
        assertEquals("#FFFFFF", dto.getRouteTextColor());
    }

    @Test
    void getLiveVehicles_WhenPartialBoundingBox_ShouldThrowInvalidCoordinates() {
        OptiTransitException ex = assertThrows(
                OptiTransitException.class,
                () -> vehicleService.getLiveVehicles(null, 52.20, 52.26, null, null, 5, 200)
        );

        assertEquals(ErrorCode.INVALID_COORDINATES, ex.getErrorCode());
        verifyNoInteractions(vehiclePositionRepository);
    }

    @Test
    void getLiveVehicles_WhenMinGreaterThanMax_ShouldThrowInvalidCoordinates() {
        OptiTransitException ex = assertThrows(
                OptiTransitException.class,
                () -> vehicleService.getLiveVehicles(null, 52.30, 52.20, 20.96, 21.06, 5, 200)
        );

        assertEquals(ErrorCode.INVALID_COORDINATES, ex.getErrorCode());
        verifyNoInteractions(vehiclePositionRepository);
    }

    @Test
    void getLiveVehicles_WhenOutOfRangeCoordinates_ShouldThrowInvalidCoordinates() {
        OptiTransitException ex = assertThrows(
                OptiTransitException.class,
                () -> vehicleService.getLiveVehicles(null, -95.0, 52.20, 20.96, 21.06, 5, 200)
        );

        assertEquals(ErrorCode.INVALID_COORDINATES, ex.getErrorCode());
        verifyNoInteractions(vehiclePositionRepository);
    }
}
