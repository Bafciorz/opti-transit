package pl.zabawa.optitransit.models.entities;

import jakarta.persistence.Column;
import jakarta.persistence.Embeddable;
import lombok.*;

import java.io.Serializable;
import java.time.Instant;

@Embeddable
@Getter
@Setter
@NoArgsConstructor
@AllArgsConstructor
@Builder
@EqualsAndHashCode
@ToString
public class VehiclePositionId implements Serializable {

    @Column(name = "vehicle_id", nullable = false)
    private String vehicleId;

    @Column(name = "time", nullable = false)
    private Instant time;
}
