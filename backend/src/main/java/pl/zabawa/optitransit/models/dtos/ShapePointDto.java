package pl.zabawa.optitransit.models.dtos;

import lombok.AllArgsConstructor;
import lombok.Builder;
import lombok.Data;
import lombok.NoArgsConstructor;

@Data
@Builder
@NoArgsConstructor
@AllArgsConstructor
public class ShapePointDto {

    private Integer sequence;
    private Double latitude;
    private Double longitude;
    private Double distTraveled;
}
