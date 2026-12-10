package pl.zabawa.optitransit.models.entities;

import jakarta.persistence.Column;
import jakarta.persistence.Embeddable;
import lombok.*;

import java.io.Serializable;
import java.time.LocalDate;

@Embeddable
@Getter
@Setter
@NoArgsConstructor
@AllArgsConstructor
@Builder
@EqualsAndHashCode
@ToString
public class CalendarDateId implements Serializable {

    @Column(name = "service_id", nullable = false)
    private String serviceId;

    @Column(name = "date", nullable = false)
    private LocalDate date;
}
