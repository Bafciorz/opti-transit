package pl.zabawa.optitransit.models.entities;

import jakarta.persistence.*;
import lombok.*;

import java.time.Instant;

@Entity
@Table(name = "vehicle_positions", schema = "public")
@Getter
@Setter
@NoArgsConstructor
@AllArgsConstructor
@Builder
@ToString
@EqualsAndHashCode(onlyExplicitlyIncluded = true)
public class VehiclePositionEntity {

    @EmbeddedId
    @EqualsAndHashCode.Include
    private VehiclePositionId id;

    @Column(name = "fetched_at", nullable = false)
    private Instant fetchedAt;

    @Column(name = "route_id")
    private String routeId;

    @Column(name = "brigade")
    private String brigade;

    @Column(name = "trip_id")
    private String tripId;

    @Column(name = "latitude", nullable = false)
    private Double latitude;

    @Column(name = "longitude", nullable = false)
    private Double longitude;

    @Column(name = "vehicle_label")
    private String vehicleLabel;
}
