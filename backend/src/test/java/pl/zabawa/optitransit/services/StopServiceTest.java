package pl.zabawa.optitransit.services;

import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.extension.ExtendWith;
import org.mockito.InjectMocks;
import org.mockito.Mock;
import org.mockito.junit.jupiter.MockitoExtension;
import pl.zabawa.optitransit.exceptions.ErrorCode;
import pl.zabawa.optitransit.exceptions.OptiTransitException;
import pl.zabawa.optitransit.ml.DelayPrediction;
import pl.zabawa.optitransit.ml.DelayPredictionService;
import pl.zabawa.optitransit.ml.DelayQuery;
import pl.zabawa.optitransit.models.dtos.DepartureDto;
import pl.zabawa.optitransit.models.dtos.StopDto;
import pl.zabawa.optitransit.models.entities.StopEntity;
import pl.zabawa.optitransit.repositories.StopRepository;
import pl.zabawa.optitransit.repositories.StopTimeRepository;

import java.time.LocalDate;
import java.util.List;
import java.util.Map;
import java.util.Optional;

import static org.junit.jupiter.api.Assertions.*;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.eq;
import static org.mockito.Mockito.*;

@ExtendWith(MockitoExtension.class)
class StopServiceTest {

    @Mock
    private StopRepository stopRepository;

    @Mock
    private StopTimeRepository stopTimeRepository;

    @Mock
    private DelayPredictionService delayPredictionService;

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
                () -> stopService.getDepartures("missing", "2026-12-10", "08:30", 10)
        );

        assertEquals(ErrorCode.STOP_NOT_FOUND, ex.getErrorCode());
        verifyNoInteractions(stopTimeRepository);
    }

    @Test
    void getDepartures_WhenInvalidDateFormat_ShouldThrowInvalidDateFormat() {
        when(stopRepository.existsById("700901")).thenReturn(true);

        OptiTransitException ex = assertThrows(
                OptiTransitException.class,
                () -> stopService.getDepartures("700901", "10-12-2026", "08:30", 10)
        );

        assertEquals(ErrorCode.INVALID_DATE_FORMAT, ex.getErrorCode());
        verifyNoInteractions(stopTimeRepository);
    }

    @Test
    void getDepartures_WhenInvalidTimeFormat_ShouldThrowInvalidTimeFormat() {
        when(stopRepository.existsById("700901")).thenReturn(true);

        OptiTransitException ex = assertThrows(
                OptiTransitException.class,
                () -> stopService.getDepartures("700901", "2026-12-10", "not-a-time", 10)
        );

        assertEquals(ErrorCode.INVALID_TIME_FORMAT, ex.getErrorCode());
        verifyNoInteractions(stopTimeRepository);
    }

    @Test
    void getDepartures_WhenShortTimeAndExplicitDateGiven_ShouldNormalizeAndPassDate() {
        LocalDate expectedDate = LocalDate.of(2026, 12, 10);
        when(stopRepository.existsById("700901")).thenReturn(true);
        when(stopTimeRepository.findUpcomingDepartures("700901", expectedDate, "08:30:00", 10)).thenReturn(List.of());

        var result = stopService.getDepartures("700901", "2026-12-10", "8:30", 10);

        assertTrue(result.isEmpty());
        verify(stopTimeRepository).findUpcomingDepartures(eq("700901"), eq(expectedDate), eq("08:30:00"), eq(10));
    }

    @Test
    void getDepartures_WhenDateIsNull_ShouldDefaultToCurrentWarsawDate() {
        when(stopRepository.existsById("700901")).thenReturn(true);
        when(stopTimeRepository.findUpcomingDepartures(eq("700901"), any(LocalDate.class), eq("08:30:00"), eq(10)))
                .thenReturn(List.of());

        var result = stopService.getDepartures("700901", null, "08:30", 10);

        assertTrue(result.isEmpty());
        verify(stopTimeRepository).findUpcomingDepartures(eq("700901"), any(LocalDate.class), eq("08:30:00"), eq(10));
    }

    @Test
    void getDepartures_ShouldEnrichWithPredictedDelayAndShiftedTime() {
        LocalDate date = LocalDate.of(2026, 12, 17);
        when(stopRepository.existsById("700901")).thenReturn(true);

        StopTimeRepository.DepartureProjection projection = mock(StopTimeRepository.DepartureProjection.class);
        when(projection.getLine()).thenReturn("18");
        when(projection.getHeadsign()).thenReturn("Żerań FSO");
        when(projection.getRouteType()).thenReturn(0);
        when(projection.getRouteColor()).thenReturn("B60000");
        when(projection.getRouteTextColor()).thenReturn("FFFFFF");
        when(projection.getDepartureTime()).thenReturn("08:35:00");
        when(projection.getWheelchairAccessible()).thenReturn(1);
        when(projection.getTripId()).thenReturn("2026-12-17:18:PcS:05:0812");
        when(projection.getStopId()).thenReturn("700901");
        when(projection.getStopSequence()).thenReturn(12);

        when(stopTimeRepository.findUpcomingDepartures("700901", date, "08:30:00", 10))
                .thenReturn(List.of(projection));

        DelayQuery expectedQuery = DelayQuery.byStopSequence("2026-12-17:18:PcS:05:0812", "700901", 12, "08:35:00");
        when(delayPredictionService.predictBatchSafe(List.of(expectedQuery), date, date))
                .thenReturn(Map.of(expectedQuery, DelayPrediction.predicted(125.4f, null)));

        List<DepartureDto> result = stopService.getDepartures("700901", "2026-12-17", "08:30", 10);

        assertEquals(1, result.size());
        DepartureDto dto = result.get(0);
        assertEquals(125, dto.getPredictedDelaySec());
        assertEquals("08:37:05", dto.getPredictedDepartureTime());
        assertEquals(7L, dto.getPredictedMinutesToDeparture());
    }
}
