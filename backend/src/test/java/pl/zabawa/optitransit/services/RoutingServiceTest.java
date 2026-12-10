package pl.zabawa.optitransit.services;

import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.extension.ExtendWith;
import org.mockito.ArgumentCaptor;
import org.mockito.InjectMocks;
import org.mockito.Mock;
import org.mockito.junit.jupiter.MockitoExtension;
import pl.zabawa.optitransit.clients.RoutingEngineClient;
import pl.zabawa.optitransit.exceptions.ErrorCode;
import pl.zabawa.optitransit.exceptions.OptiTransitException;
import pl.zabawa.optitransit.models.dtos.JourneyDto;
import pl.zabawa.optitransit.models.dtos.RouteLegDto;
import pl.zabawa.optitransit.models.entities.RouteEntity;
import pl.zabawa.optitransit.models.entities.StopEntity;
import pl.zabawa.optitransit.models.requests.RoutePlanRequest;
import pl.zabawa.optitransit.models.responses.RoutePlanResponse;
import pl.zabawa.optitransit.repositories.RouteRepository;
import pl.zabawa.optitransit.repositories.StopRepository;

import java.util.List;

import static org.junit.jupiter.api.Assertions.*;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.anyCollection;
import static org.mockito.ArgumentMatchers.anyIterable;
import static org.mockito.Mockito.*;

@ExtendWith(MockitoExtension.class)
class RoutingServiceTest {

    @Mock
    private RoutingEngineClient routingEngineClient;

    @Mock
    private StopRepository stopRepository;

    @Mock
    private RouteRepository routeRepository;

    @InjectMocks
    private RoutingService routingService;

    @Test
    void planRoute_ShouldSanitizeParamsAndEnrichStopCoordinatesAndRouteColors() {
        RouteLegDto leg = RouteLegDto.builder()
                .type("TRANSIT")
                .mode("TRAM")
                .routeShortName("18")
                .fromStopId("701308")
                .toStopId("701406")
                .build();
        RoutePlanResponse engineResponse = RoutePlanResponse.builder()
                .ok(true)
                .originLabel("Centrum")
                .destinationLabel("Metro Świętokrzyska")
                .journeys(List.of(JourneyDto.builder().tag("FASTEST").legs(List.of(leg)).build()))
                .build();

        when(routingEngineClient.planRoute(any())).thenReturn(engineResponse);
        when(stopRepository.findAllById(anyIterable())).thenReturn(List.of(
                StopEntity.builder().id("701308").name("Centrum").latitude(52.2301).longitude(21.0115).build(),
                StopEntity.builder().id("701406").name("Metro Świętokrzyska").latitude(52.2355).longitude(21.0085).build()
        ));
        when(routeRepository.findByShortNameIn(anyCollection())).thenReturn(List.of(
                RouteEntity.builder().id("18").shortName("18").routeType(0).routeColor("B60000").routeTextColor("FFFFFF").build()
        ));

        RoutePlanRequest request = RoutePlanRequest.builder()
                .from("  Centrum  ")
                .to("  Metro Świętokrzyska ")
                .excludeModes(List.of("RAIL, metro", "rail"))
                .maxTransfers(99)
                .maxResults(50)
                .build();

        RoutePlanResponse result = routingService.planRoute(request);

        ArgumentCaptor<RoutePlanRequest> captor = ArgumentCaptor.forClass(RoutePlanRequest.class);
        verify(routingEngineClient).planRoute(captor.capture());
        RoutePlanRequest sent = captor.getValue();
        assertEquals("Centrum", sent.getFrom());
        assertEquals("Metro Świętokrzyska", sent.getTo());
        assertEquals(List.of("rail", "metro"), sent.getExcludeModes());
        assertEquals(10, sent.getMaxTransfers());
        assertEquals(10, sent.getMaxResults());

        RouteLegDto enrichedLeg = result.getJourneys().get(0).getLegs().get(0);
        assertEquals(52.2301, enrichedLeg.getFromLatitude());
        assertEquals(21.0115, enrichedLeg.getFromLongitude());
        assertEquals(52.2355, enrichedLeg.getToLatitude());
        assertEquals(21.0085, enrichedLeg.getToLongitude());
        assertEquals("#B60000", enrichedLeg.getRouteColor());
        assertEquals("#FFFFFF", enrichedLeg.getRouteTextColor());
    }

    @Test
    void planRoute_WhenOriginBlank_ShouldThrowInvalidRoutingParameterException() {
        RoutePlanRequest request = RoutePlanRequest.builder()
                .from("   ")
                .to("Centrum")
                .build();

        OptiTransitException ex = assertThrows(
                OptiTransitException.class,
                () -> routingService.planRoute(request)
        );
        assertEquals(ErrorCode.INVALID_ROUTING_PARAMETER, ex.getErrorCode());
        verifyNoInteractions(routingEngineClient);
    }

    @Test
    void planRoute_WhenUnsupportedExcludeMode_ShouldThrowUnsupportedTransportMode() {
        RoutePlanRequest request = RoutePlanRequest.builder()
                .from("Centrum")
                .to("Krucza")
                .excludeModes(List.of("ferry"))
                .build();

        OptiTransitException ex = assertThrows(
                OptiTransitException.class,
                () -> routingService.planRoute(request)
        );
        assertEquals(ErrorCode.UNSUPPORTED_TRANSPORT_MODE, ex.getErrorCode());
        assertEquals("ferry", ex.getDetails().get("rejectedMode"));
        verifyNoInteractions(routingEngineClient);
    }

    @Test
    void planRoute_WhenClientThrowsRouteNotFound_ShouldPropagate() {
        when(routingEngineClient.planRoute(any()))
                .thenThrow(new OptiTransitException(ErrorCode.ROUTE_NOT_FOUND, "Brak polaczen dla podanych filtrow"));

        RoutePlanRequest request = RoutePlanRequest.builder()
                .from("Centrum")
                .to("Krucza")
                .build();

        OptiTransitException ex = assertThrows(
                OptiTransitException.class,
                () -> routingService.planRoute(request)
        );
        assertEquals(ErrorCode.ROUTE_NOT_FOUND, ex.getErrorCode());
    }
}
