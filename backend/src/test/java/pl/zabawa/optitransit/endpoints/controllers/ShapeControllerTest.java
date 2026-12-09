package pl.zabawa.optitransit.endpoints.controllers;

import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.extension.ExtendWith;
import org.mockito.InjectMocks;
import org.mockito.Mock;
import org.mockito.junit.jupiter.MockitoExtension;
import org.springframework.http.ResponseEntity;
import pl.zabawa.optitransit.models.dtos.ShapePointDto;
import pl.zabawa.optitransit.models.responses.TripShapeResponse;
import pl.zabawa.optitransit.services.ShapeService;

import java.util.List;

import static org.junit.jupiter.api.Assertions.*;
import static org.mockito.Mockito.when;

@ExtendWith(MockitoExtension.class)
class ShapeControllerTest {

    @Mock
    private ShapeService shapeService;

    @InjectMocks
    private ShapeController shapeController;

    @Test
    void getShapeByTripId_ShouldReturn200() {
        TripShapeResponse expected = TripShapeResponse.builder()
                .tripId("TRIP_18")
                .shapeId("SHP_18")
                .points(List.of())
                .build();
        when(shapeService.getShapeByTripId("TRIP_18")).thenReturn(expected);

        ResponseEntity<TripShapeResponse> response = shapeController.getShapeByTripId("TRIP_18");

        assertEquals(200, response.getStatusCode().value());
        assertNotNull(response.getBody());
        assertEquals("SHP_18", response.getBody().getShapeId());
    }

    @Test
    void getShapePoints_ShouldReturn200() {
        when(shapeService.getShapePoints("SHP_18")).thenReturn(List.of(
                ShapePointDto.builder().sequence(1).latitude(52.23).longitude(21.01).build()
        ));

        ResponseEntity<List<ShapePointDto>> response = shapeController.getShapePoints("SHP_18");

        assertEquals(200, response.getStatusCode().value());
        assertNotNull(response.getBody());
        assertEquals(1, response.getBody().size());
    }
}
