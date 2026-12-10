package pl.zabawa.optitransit.services;

import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.extension.ExtendWith;
import org.mockito.InjectMocks;
import org.mockito.Mock;
import org.mockito.junit.jupiter.MockitoExtension;
import pl.zabawa.optitransit.exceptions.ErrorCode;
import pl.zabawa.optitransit.exceptions.OptiTransitException;
import pl.zabawa.optitransit.models.dtos.ShapePointDto;
import pl.zabawa.optitransit.models.entities.RouteEntity;
import pl.zabawa.optitransit.models.entities.ShapePointEntity;
import pl.zabawa.optitransit.models.entities.ShapePointId;
import pl.zabawa.optitransit.models.entities.TripEntity;
import pl.zabawa.optitransit.models.responses.TripShapeResponse;
import pl.zabawa.optitransit.repositories.RouteRepository;
import pl.zabawa.optitransit.repositories.ShapeRepository;
import pl.zabawa.optitransit.repositories.TripRepository;

import java.util.List;
import java.util.Optional;

import static org.junit.jupiter.api.Assertions.*;
import static org.mockito.Mockito.*;

@ExtendWith(MockitoExtension.class)
class ShapeServiceTest {

    @Mock
    private TripRepository tripRepository;

    @Mock
    private RouteRepository routeRepository;

    @Mock
    private ShapeRepository shapeRepository;

    @InjectMocks
    private ShapeService shapeService;

    @Test
    void getShapeByTripId_WhenFound_ShouldReturnTripShapeResponse() {
        TripEntity trip = TripEntity.builder()
                .id("TRIP_18")
                .routeId("18")
                .shapeId("SHP_18")
                .headsign("Żerań FSO")
                .build();
        RouteEntity route = RouteEntity.builder()
                .id("18")
                .shortName("18")
                .routeColor("B60000")
                .routeTextColor("FFFFFF")
                .build();
        ShapePointEntity pt1 = ShapePointEntity.builder()
                .id(new ShapePointId("SHP_18", 1))
                .latitude(52.2301)
                .longitude(21.0115)
                .distTraveled(0.0)
                .build();
        ShapePointEntity pt2 = ShapePointEntity.builder()
                .id(new ShapePointId("SHP_18", 2))
                .latitude(52.2355)
                .longitude(21.0085)
                .distTraveled(650.0)
                .build();

        when(tripRepository.findById("TRIP_18")).thenReturn(Optional.of(trip));
        when(shapeRepository.findByIdShapeIdOrderByIdSequenceAsc("SHP_18")).thenReturn(List.of(pt1, pt2));
        when(routeRepository.findById("18")).thenReturn(Optional.of(route));

        TripShapeResponse response = shapeService.getShapeByTripId("TRIP_18");

        assertEquals("TRIP_18", response.getTripId());
        assertEquals("SHP_18", response.getShapeId());
        assertEquals("18", response.getRouteShortName());
        assertEquals("#B60000", response.getRouteColor());
        assertEquals("#FFFFFF", response.getRouteTextColor());
        assertEquals("Żerań FSO", response.getHeadsign());
        assertEquals(2, response.getPoints().size());
        assertEquals(1, response.getPoints().get(0).getSequence());
        assertEquals(2, response.getPoints().get(1).getSequence());
    }

    @Test
    void getShapeByTripId_WhenTripMissing_ShouldThrowTripNotFound() {
        when(tripRepository.findById("missing")).thenReturn(Optional.empty());

        OptiTransitException ex = assertThrows(
                OptiTransitException.class,
                () -> shapeService.getShapeByTripId("missing")
        );

        assertEquals(ErrorCode.TRIP_NOT_FOUND, ex.getErrorCode());
    }

    @Test
    void getShapeByTripId_WhenTripHasNoShapeId_ShouldThrowShapeNotFound() {
        when(tripRepository.findById("TRIP_NO_SHAPE")).thenReturn(Optional.of(
                TripEntity.builder().id("TRIP_NO_SHAPE").routeId("18").shapeId(null).build()
        ));

        OptiTransitException ex = assertThrows(
                OptiTransitException.class,
                () -> shapeService.getShapeByTripId("TRIP_NO_SHAPE")
        );

        assertEquals(ErrorCode.SHAPE_NOT_FOUND, ex.getErrorCode());
    }

    @Test
    void getShapePoints_WhenEmpty_ShouldThrowShapeNotFound() {
        when(shapeRepository.findByIdShapeIdOrderByIdSequenceAsc("UNKNOWN")).thenReturn(List.of());

        OptiTransitException ex = assertThrows(
                OptiTransitException.class,
                () -> shapeService.getShapePoints("UNKNOWN")
        );

        assertEquals(ErrorCode.SHAPE_NOT_FOUND, ex.getErrorCode());
    }

    @Test
    void getShapePoints_WhenFound_ShouldReturnOrderedPoints() {
        when(shapeRepository.findByIdShapeIdOrderByIdSequenceAsc("SHP_1")).thenReturn(List.of(
                ShapePointEntity.builder().id(new ShapePointId("SHP_1", 1)).latitude(52.2).longitude(21.0).build()
        ));

        List<ShapePointDto> points = shapeService.getShapePoints("SHP_1");

        assertEquals(1, points.size());
        assertEquals(52.2, points.get(0).getLatitude());
    }
}
