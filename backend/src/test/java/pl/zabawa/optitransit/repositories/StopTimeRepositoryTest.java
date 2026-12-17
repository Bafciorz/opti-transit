package pl.zabawa.optitransit.repositories;

import org.junit.jupiter.api.Test;
import org.springframework.beans.factory.annotation.Autowired;
import org.springframework.boot.test.autoconfigure.orm.jpa.DataJpaTest;
import org.springframework.boot.test.autoconfigure.orm.jpa.TestEntityManager;
import pl.zabawa.optitransit.models.entities.*;

import java.time.LocalDate;
import java.util.List;

import static org.junit.jupiter.api.Assertions.assertEquals;

@DataJpaTest
class StopTimeRepositoryTest {

    @Autowired
    private TestEntityManager entityManager;

    @Autowired
    private StopTimeRepository stopTimeRepository;

    @Test
    void findUpcomingDepartures_ShouldFilterByActiveCalendarDateOnly() {
        LocalDate targetDate = LocalDate.of(2026, 12, 10);
        LocalDate otherDate = LocalDate.of(2026, 12, 11);

        entityManager.persist(RouteEntity.builder()
                .id("162")
                .shortName("162")
                .routeType(3)
                .routeColor("880077")
                .routeTextColor("FFFFFF")
                .build());

        entityManager.persist(CalendarDateEntity.builder()
                .id(CalendarDateId.builder().serviceId("SVC_TODAY").date(targetDate).build())
                .exceptionType(1)
                .build());
        entityManager.persist(CalendarDateEntity.builder()
                .id(CalendarDateId.builder().serviceId("SVC_TOMORROW").date(otherDate).build())
                .exceptionType(1)
                .build());
        entityManager.persist(CalendarDateEntity.builder()
                .id(CalendarDateId.builder().serviceId("SVC_REMOVED").date(targetDate).build())
                .exceptionType(2)
                .build());

        entityManager.persist(TripEntity.builder()
                .id("TRIP_TODAY")
                .routeId("162")
                .serviceId("SVC_TODAY")
                .headsign("Al. Witosa")
                .wheelchairAccessible(1)
                .build());
        entityManager.persist(TripEntity.builder()
                .id("TRIP_TOMORROW")
                .routeId("162")
                .serviceId("SVC_TOMORROW")
                .headsign("Al. Witosa")
                .wheelchairAccessible(1)
                .build());
        entityManager.persist(TripEntity.builder()
                .id("TRIP_REMOVED")
                .routeId("162")
                .serviceId("SVC_REMOVED")
                .headsign("Al. Witosa")
                .wheelchairAccessible(1)
                .build());

        entityManager.persist(StopTimeEntity.builder()
                .id(StopTimeId.builder().tripId("TRIP_TODAY").stopSequence(1).build())
                .stopId("100301")
                .arrivalTime("18:13:00")
                .departureTime("18:13:00")
                .build());
        entityManager.persist(StopTimeEntity.builder()
                .id(StopTimeId.builder().tripId("TRIP_TOMORROW").stopSequence(1).build())
                .stopId("100301")
                .arrivalTime("18:13:00")
                .departureTime("18:13:00")
                .build());
        entityManager.persist(StopTimeEntity.builder()
                .id(StopTimeId.builder().tripId("TRIP_REMOVED").stopSequence(1).build())
                .stopId("100301")
                .arrivalTime("18:13:00")
                .departureTime("18:13:00")
                .build());

        entityManager.flush();

        List<StopTimeRepository.DepartureProjection> departures =
                stopTimeRepository.findUpcomingDepartures("100301", targetDate, "18:12:00", 10);

        assertEquals(1, departures.size());
        assertEquals("TRIP_TODAY", departures.get(0).getTripId());
        assertEquals("162", departures.get(0).getLine());
        assertEquals("18:13:00", departures.get(0).getDepartureTime());
        assertEquals(1, departures.get(0).getStopSequence());
    }
}
