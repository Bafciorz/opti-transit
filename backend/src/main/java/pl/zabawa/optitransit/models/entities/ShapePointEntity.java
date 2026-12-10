package pl.zabawa.optitransit.models.entities;

import jakarta.persistence.Column;
import jakarta.persistence.EmbeddedId;
import jakarta.persistence.Entity;
import jakarta.persistence.Table;
import lombok.*;

@Entity
@Table(name = "gtfs_shapes", schema = "public")
@Getter
@Setter
@NoArgsConstructor
@AllArgsConstructor
@Builder
@ToString
@EqualsAndHashCode(onlyExplicitlyIncluded = true)
public class ShapePointEntity {

    @EmbeddedId
    @EqualsAndHashCode.Include
    private ShapePointId id;

    @Column(name = "shape_pt_lat", nullable = false)
    private Double latitude;

    @Column(name = "shape_pt_lon", nullable = false)
    private Double longitude;

    @Column(name = "shape_dist_traveled")
    private Double distTraveled;
}
