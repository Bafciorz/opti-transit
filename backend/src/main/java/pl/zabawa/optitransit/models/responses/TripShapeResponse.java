package pl.zabawa.optitransit.models.responses;

import lombok.AllArgsConstructor;
import lombok.Builder;
import lombok.Data;
import lombok.NoArgsConstructor;
import pl.zabawa.optitransit.models.dtos.ShapePointDto;

import java.util.List;

@Data
@Builder
@NoArgsConstructor
@AllArgsConstructor
public class TripShapeResponse {

    private String tripId;
    private String shapeId;
    private String routeId;
    private String routeShortName;
    private String routeColor;
    private String routeTextColor;
    private String headsign;
    private List<ShapePointDto> points;
}
