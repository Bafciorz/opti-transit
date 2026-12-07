package pl.zabawa.optitransit.clients;

import com.fasterxml.jackson.databind.ObjectMapper;
import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;
import org.springframework.http.HttpMethod;
import org.springframework.http.HttpStatus;
import org.springframework.http.MediaType;
import org.springframework.test.web.client.MockRestServiceServer;
import org.springframework.web.client.RestClient;
import pl.zabawa.optitransit.exceptions.ErrorCode;
import pl.zabawa.optitransit.exceptions.RouteNotFoundException;
import pl.zabawa.optitransit.exceptions.RoutingEngineUnavailableException;
import pl.zabawa.optitransit.exceptions.StopNotFoundException;
import pl.zabawa.optitransit.models.dtos.JourneyDto;
import pl.zabawa.optitransit.models.dtos.RouteLegDto;
import pl.zabawa.optitransit.models.requests.RoutePlanRequest;
import pl.zabawa.optitransit.models.responses.RoutePlanResponse;
import pl.zabawa.optitransit.models.responses.RoutingEngineHealthResponse;

import java.util.List;

import static org.hamcrest.Matchers.containsString;
import static org.junit.jupiter.api.Assertions.*;
import static org.springframework.test.web.client.match.MockRestRequestMatchers.method;
import static org.springframework.test.web.client.match.MockRestRequestMatchers.requestTo;
import static org.springframework.test.web.client.response.MockRestResponseCreators.withStatus;
import static org.springframework.test.web.client.response.MockRestResponseCreators.withSuccess;

class RoutingEngineClientTest {

    private MockRestServiceServer mockServer;
    private RoutingEngineClient client;
    private ObjectMapper objectMapper;

    @BeforeEach
    void setUp() {
        objectMapper = new ObjectMapper();
        RestClient.Builder builder = RestClient.builder().baseUrl("http://localhost:8081");
        mockServer = MockRestServiceServer.bindTo(builder).build();
        RoutingEngineErrorParser errorParser = new RoutingEngineErrorParser(objectMapper);
        client = new RoutingEngineClient(builder.build(), errorParser);
    }

    @Test
    void planRoute_ShouldDeserializeCppRoutingEngineJsonAndSerializeCamelCase() throws Exception {
        String cppJson = """
                {
                  "ok": true,
                  "error_message": "",
                  "effective_date": "2026-12-04",
                  "weekday": "Piatek",
                  "matched_calendar_date": "2026-12-04",
                  "calendar_fallback_used": false,
                  "effective_departure": "08:30:00",
                  "origin_label": "Centrum",
                  "origin_stop_count": 10,
                  "destination_label": "Dw. Wileński",
                  "destination_stop_count": 9,
                  "stats": {
                    "elapsed_ms": 68.490,
                    "search_passes": 4,
                    "states_settled": 40974,
                    "edges_relaxed": 152300
                  },
                  "journeys": [
                    {
                      "tag": "FASTEST",
                      "departure": "08:30:00",
                      "arrival": "08:43:00",
                      "duration_sec": 780,
                      "walk_sec": 48,
                      "transfers": 1,
                      "legs": [
                        {
                          "type": "TRANSIT",
                          "mode": "TRAM",
                          "route_short_name": "18",
                          "trip_id": "2026-12-04:18:PtS:05:0812",
                          "headsign": "Żerań FSO",
                          "from_stop_id": "701308",
                          "from_stop_name": "Centrum",
                          "to_stop_id": "701406",
                          "to_stop_name": "Metro Świętokrzyska",
                          "departure": "08:30:00",
                          "arrival": "08:32:00",
                          "duration_sec": 120,
                          "stops_passed": 1,
                          "total_alternatives_in_window": 2,
                          "alternatives": [
                            {"route": "4", "departure": "08:34:00", "arrival": "08:36:00"}
                          ]
                        }
                      ]
                    }
                  ]
                }
                """;

        mockServer.expect(requestTo(containsString("http://localhost:8081/route")))
                .andExpect(requestTo(containsString("from=Centrum")))
                .andExpect(requestTo(containsString("exclude=rail,metro")))
                .andExpect(requestTo(containsString("max_transfers=2")))
                .andExpect(method(HttpMethod.GET))
                .andRespond(withSuccess(cppJson, MediaType.APPLICATION_JSON));

        RoutePlanRequest request = RoutePlanRequest.builder()
                .from("Centrum")
                .to("Dw. Wileński")
                .date("2026-12-04")
                .time("08:30")
                .excludeModes(List.of("rail", "metro"))
                .maxTransfers(2)
                .maxResults(4)
                .expandStopGroups(true)
                .build();

        RoutePlanResponse response = client.planRoute(request);

        mockServer.verify();
        assertTrue(response.isOk());
        assertEquals("2026-12-04", response.getEffectiveDate());
        assertEquals("Centrum", response.getOriginLabel());
        assertEquals(10, response.getOriginStopCount());
        assertNotNull(response.getStats());
        assertEquals(68.490, response.getStats().getElapsedMs());
        assertEquals(1, response.getJourneys().size());

        JourneyDto journey = response.getJourneys().get(0);
        assertEquals("FASTEST", journey.getTag());
        assertEquals(780, journey.getDurationSec());
        assertEquals(48, journey.getWalkSec());
        assertEquals(1, journey.getTransfers());

        RouteLegDto leg = journey.getLegs().get(0);
        assertEquals("TRANSIT", leg.getType());
        assertEquals("TRAM", leg.getMode());
        assertEquals("18", leg.getRouteShortName());
        assertEquals("701308", leg.getFromStopId());
        assertEquals(1, leg.getAlternatives().size());
        assertEquals("4", leg.getAlternatives().get(0).getRoute());

        String serializedForFrontend = objectMapper.writeValueAsString(response);
        assertTrue(serializedForFrontend.contains("\"effectiveDate\":\"2026-12-04\""));
        assertTrue(serializedForFrontend.contains("\"routeShortName\":\"18\""));
        assertFalse(serializedForFrontend.contains("\"effective_date\""));
    }

    @Test
    void planRoute_WhenEngineReportsUnknownStop_ShouldThrowStopNotFoundExceptionWithSuggestions() {
        String errorJson = """
                {
                  "ok": false,
                  "error_message": "Nie znaleziono przystanku: ZlyPrzystanek",
                  "suggestions": ["Centrum", "Centrum Onkologii"]
                }
                """;

        mockServer.expect(requestTo(containsString("/route")))
                .andExpect(method(HttpMethod.GET))
                .andRespond(withStatus(HttpStatus.BAD_REQUEST)
                        .contentType(MediaType.APPLICATION_JSON)
                        .body(errorJson));

        RoutePlanRequest request = RoutePlanRequest.builder()
                .from("ZlyPrzystanek")
                .to("Centrum")
                .build();

        StopNotFoundException ex = assertThrows(
                StopNotFoundException.class,
                () -> client.planRoute(request)
        );
        assertEquals(ErrorCode.STOP_NOT_FOUND, ex.getErrorCode());
        assertEquals("Nie znaleziono przystanku: ZlyPrzystanek", ex.getMessage());
        assertEquals(List.of("Centrum", "Centrum Onkologii"), ex.getDetails().get("suggestions"));
    }

    @Test
    void planRoute_WhenEngineReturnsOkFalseWithNoRoute_ShouldThrowRouteNotFoundException() {
        String errorJson = """
                {
                  "ok": false,
                  "error_message": "Brak polaczen dla podanych filtrow"
                }
                """;

        mockServer.expect(requestTo(containsString("/route")))
                .andExpect(method(HttpMethod.GET))
                .andRespond(withSuccess(errorJson, MediaType.APPLICATION_JSON));

        RoutePlanRequest request = RoutePlanRequest.builder()
                .from("Centrum")
                .to("Krucza")
                .build();

        RouteNotFoundException ex = assertThrows(
                RouteNotFoundException.class,
                () -> client.planRoute(request)
        );
        assertEquals(ErrorCode.ROUTE_NOT_FOUND, ex.getErrorCode());
        assertEquals("Brak polaczen dla podanych filtrow", ex.getMessage());
    }

    @Test
    void planRoute_WhenEngineReturns500_ShouldThrowRoutingEngineUnavailableException() {
        mockServer.expect(requestTo(containsString("/route")))
                .andExpect(method(HttpMethod.GET))
                .andRespond(withStatus(HttpStatus.INTERNAL_SERVER_ERROR).body("Internal failure"));

        RoutePlanRequest request = RoutePlanRequest.builder()
                .from("Centrum")
                .to("Krucza")
                .build();

        RoutingEngineUnavailableException ex = assertThrows(
                RoutingEngineUnavailableException.class,
                () -> client.planRoute(request)
        );
        assertEquals(ErrorCode.ROUTING_ENGINE_UNAVAILABLE, ex.getErrorCode());
    }

    @Test
    void checkHealth_WhenEngineReturns200_ShouldReturnHealthResponse() {
        mockServer.expect(requestTo("http://localhost:8081/health"))
                .andExpect(method(HttpMethod.GET))
                .andRespond(withSuccess("{\"status\":\"ok\"}", MediaType.APPLICATION_JSON));

        RoutingEngineHealthResponse health = client.checkHealth();

        assertEquals("ok", health.getStatus());
    }

    @Test
    void checkHealth_WhenEngineReturns503_ShouldReturnDownStatus() {
        mockServer.expect(requestTo("http://localhost:8081/health"))
                .andExpect(method(HttpMethod.GET))
                .andRespond(withStatus(HttpStatus.SERVICE_UNAVAILABLE));

        RoutingEngineHealthResponse health = client.checkHealth();

        assertEquals("DOWN", health.getStatus());
    }
}
