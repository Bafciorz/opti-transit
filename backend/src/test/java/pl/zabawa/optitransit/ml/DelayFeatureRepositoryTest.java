package pl.zabawa.optitransit.ml;

import org.junit.jupiter.api.Test;
import org.springframework.beans.factory.annotation.Autowired;
import org.springframework.boot.test.autoconfigure.orm.jpa.DataJpaTest;
import org.springframework.boot.test.autoconfigure.orm.jpa.TestEntityManager;
import org.springframework.context.annotation.Import;
import pl.zabawa.optitransit.models.entities.*;

import java.time.LocalDate;
import java.util.List;
import java.util.Map;

import static org.junit.jupiter.api.Assertions.*;

@DataJpaTest
@Import(DelayFeatureRepository.class)
class DelayFeatureRepositoryTest {

    @Autowired
    private TestEntityManager entityManager;

    @Autowired
    private DelayFeatureRepository repository;

    @Test
    void findTripStopsAndStopsPerHour_ShouldReturnOrderedRowsAndWrapNightHours() {
        LocalDate targetDate = LocalDate.of(2026, 12, 17);
        LocalDate otherDate = LocalDate.of(2026, 12, 18);

        entityManager.persist(RouteEntity.builder().id("18").shortName("18").routeType(0).build());
        entityManager.persist(StopEntity.builder().id("700101").name("Start").latitude(52.23).longitude(21.01).build());
        entityManager.persist(StopEntity.builder().id("700201").name("End").latitude(52.25).longitude(21.04).build());

        entityManager.persist(CalendarDateEntity.builder()
                .id(CalendarDateId.builder().serviceId("2026-12-17:PcS").date(targetDate).build())
                .exceptionType(1)
                .build());
        entityManager.persist(CalendarDateEntity.builder()
                .id(CalendarDateId.builder().serviceId("2026-12-17:REMOVED").date(targetDate).build())
                .exceptionType(2)
                .build());
        entityManager.persist(CalendarDateEntity.builder()
                .id(CalendarDateId.builder().serviceId("2026-12-18:PtS").date(otherDate).build())
                .exceptionType(1)
                .build());

        entityManager.persist(TripEntity.builder()
                .id("T1").routeId("18").serviceId("2026-12-17:PcS").directionId(0).build());
        entityManager.persist(TripEntity.builder()
                .id("T_NIGHT").routeId("18").serviceId("2026-12-17:PcS").directionId(1).build());
        entityManager.persist(TripEntity.builder()
                .id("T_REMOVED").routeId("18").serviceId("2026-12-17:REMOVED").directionId(0).build());
        entityManager.persist(TripEntity.builder()
                .id("T_OTHER_DAY").routeId("18").serviceId("2026-12-18:PtS").directionId(0).build());

        entityManager.persist(StopTimeEntity.builder()
                .id(StopTimeId.builder().tripId("T1").stopSequence(0).build())
                .stopId("700101").arrivalTime("00:10:00").departureTime("00:10:00")
                .pickupType(0).shapeDistTraveled(0.0).build());
        entityManager.persist(StopTimeEntity.builder()
                .id(StopTimeId.builder().tripId("T1").stopSequence(1).build())
                .stopId("700201").arrivalTime("00:20:00").departureTime("00:20:30")
                .pickupType(2).shapeDistTraveled(2.45).build());
        entityManager.persist(StopTimeEntity.builder()
                .id(StopTimeId.builder().tripId("T_NIGHT").stopSequence(1).build())
                .stopId("700101").arrivalTime("24:35:00").departureTime("24:35:00")
                .pickupType(null).shapeDistTraveled(null).build());
        entityManager.persist(StopTimeEntity.builder()
                .id(StopTimeId.builder().tripId("T_REMOVED").stopSequence(1).build())
                .stopId("700101").arrivalTime("00:15:00").departureTime("00:15:00").build());
        entityManager.persist(StopTimeEntity.builder()
                .id(StopTimeId.builder().tripId("T_OTHER_DAY").stopSequence(1).build())
                .stopId("700101").arrivalTime("00:25:00").departureTime("00:25:00").build());
        entityManager.flush();

        var tripStops = repository.findTripStopsByTripIds(List.of("T1", "T_NIGHT"));
        assertEquals(2, tripStops.get("T1").size());
        assertEquals(0, tripStops.get("T1").get(0).stopSequence());
        assertEquals(1, tripStops.get("T1").get(1).stopSequence());
        assertEquals(2, tripStops.get("T1").get(1).pickupType());
        assertEquals(2.45, tripStops.get("T1").get(1).shapeDistTraveled());
        assertNull(tripStops.get("T_NIGHT").get(0).pickupType());
        assertNull(tripStops.get("T_NIGHT").get(0).shapeDistTraveled());

        Map<DelayFeatureRepository.StopHourKey, Integer> load =
                repository.findStopsPerHour(List.of("700101", "700201"), targetDate);

        // 700101: T1 at 00:10 + T_NIGHT at 24:35 (wrapped to hour 0) = 2; removed & other day excluded
        assertEquals(2, load.get(new DelayFeatureRepository.StopHourKey("700101", 0)));
        assertEquals(1, load.get(new DelayFeatureRepository.StopHourKey("700201", 0)));
    }
}
