package pl.zabawa.optitransit.services;

import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.extension.ExtendWith;
import org.mockito.InjectMocks;
import org.mockito.Mock;
import org.mockito.junit.jupiter.MockitoExtension;
import pl.zabawa.optitransit.exceptions.ErrorCode;
import pl.zabawa.optitransit.exceptions.OptiTransitException;
import pl.zabawa.optitransit.models.dtos.StopDto;
import pl.zabawa.optitransit.models.entities.StopEntity;
import pl.zabawa.optitransit.repositories.StopRepository;
import pl.zabawa.optitransit.repositories.StopTimeRepository;

import java.util.List;
import java.util.Optional;

import static org.junit.jupiter.api.Assertions.*;
import static org.mockito.ArgumentMatchers.eq;
import static org.mockito.Mockito.*;

@ExtendWith(MockitoExtension.class)
class StopServiceTest {

    @Mock
    private StopRepository stopRepository;

    @Mock
    private StopTimeRepository stopTimeRepository;

    @InjectMocks
    private StopService stopService;

    @Test
    void getStopById_WhenFound_ShouldReturnDto() {
        when(stopRepository.findById("700901")).thenReturn(Optional.of(
                StopEntity.builder().id("700901").name("Centrum").latitude(52.23).longitude(21.01).build()
        ));

        StopDto result = stopService.getStopById("700901");

        assertEquals("700901", result.getId());
        assertEquals("Centrum", result.getName());
    }

    @Test
    void getStopById_WhenMissing_ShouldThrowStopNotFound() {
        when(stopRepository.findById("missing")).thenReturn(Optional.empty());

        OptiTransitException ex = assertThrows(
                OptiTransitException.class,
                () -> stopService.getStopById("missing")
        );

        assertEquals(ErrorCode.STOP_NOT_FOUND, ex.getErrorCode());
        assertEquals("missing", ex.getDetails().get("stopId"));
    }

    @Test
    void getNearbyStops_WhenInvalidCoordinates_ShouldThrowInvalidCoordinates() {
        OptiTransitException ex = assertThrows(
                OptiTransitException.class,
                () -> stopService.getNearbyStops(120.0, 21.01, 500.0, 10)
        );

        assertEquals(ErrorCode.INVALID_COORDINATES, ex.getErrorCode());
        verifyNoInteractions(stopRepository);
    }

    @Test
    void getDepartures_WhenStopMissing_ShouldThrowStopNotFound() {
        when(stopRepository.existsById("missing")).thenReturn(false);

        OptiTransitException ex = assertThrows(
                OptiTransitException.class,
                () -> stopService.getDepartures("missing", "08:30", 10)
        );

        assertEquals(ErrorCode.STOP_NOT_FOUND, ex.getErrorCode());
        verifyNoInteractions(stopTimeRepository);
    }

    @Test
    void getDepartures_WhenInvalidTimeFormat_ShouldThrowInvalidTimeFormat() {
        when(stopRepository.existsById("700901")).thenReturn(true);

        OptiTransitException ex = assertThrows(
                OptiTransitException.class,
                () -> stopService.getDepartures("700901", "not-a-time", 10)
        );

        assertEquals(ErrorCode.INVALID_TIME_FORMAT, ex.getErrorCode());
        verifyNoInteractions(stopTimeRepository);
    }

    @Test
    void getDepartures_WhenShortTimeGiven_ShouldNormalizeToSeconds() {
        when(stopRepository.existsById("700901")).thenReturn(true);
        when(stopTimeRepository.findUpcomingDepartures("700901", "08:30:00", 10)).thenReturn(List.of());

        var result = stopService.getDepartures("700901", "8:30", 10);

        assertTrue(result.isEmpty());
        verify(stopTimeRepository).findUpcomingDepartures(eq("700901"), eq("08:30:00"), eq(10));
    }
}
