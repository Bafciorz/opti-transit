package pl.zabawa.optitransit.models.entities;

import jakarta.persistence.Column;
import jakarta.persistence.EmbeddedId;
import jakarta.persistence.Entity;
import jakarta.persistence.Table;
import lombok.*;

@Entity
@Table(name = "gtfs_calendar_dates", schema = "public")
@Getter
@Setter
@NoArgsConstructor
@AllArgsConstructor
@Builder
@ToString
@EqualsAndHashCode(onlyExplicitlyIncluded = true)
public class CalendarDateEntity {

    @EmbeddedId
    @EqualsAndHashCode.Include
    private CalendarDateId id;

    @Column(name = "exception_type", nullable = false)
    private Integer exceptionType;
}
