package pl.zabawa.optitransit.models.dtos;

import com.fasterxml.jackson.annotation.JsonAlias;
import com.fasterxml.jackson.annotation.JsonIgnoreProperties;
import lombok.AllArgsConstructor;
import lombok.Builder;
import lombok.Data;
import lombok.NoArgsConstructor;

import java.util.List;

@Data
@Builder
@NoArgsConstructor
@AllArgsConstructor
@JsonIgnoreProperties(ignoreUnknown = true)
public class RouteLegDto {

    private String type;
    private String mode;

    @JsonAlias("route_short_name")
    private String routeShortName;

    private String routeColor;
    private String routeTextColor;

    @JsonAlias("trip_id")
    private String tripId;

    private String headsign;

    @JsonAlias("from_stop_id")
    private String fromStopId;

    @JsonAlias("from_stop_name")
    private String fromStopName;

    private Double fromLatitude;
    private Double fromLongitude;

    @JsonAlias("to_stop_id")
    private String toStopId;

    @JsonAlias("to_stop_name")
    private String toStopName;

    private Double toLatitude;
    private Double toLongitude;

    private String departure;
    private String arrival;
    private Integer predictedDepartureDelaySec;
    private Integer predictedArrivalDelaySec;
    private String predictedDeparture;
    private String predictedArrival;

    @JsonAlias("duration_sec")
    private Integer durationSec;

    @JsonAlias("stops_passed")
    private Integer stopsPassed;

    @JsonAlias("total_alternatives_in_window")
    private Integer totalAlternativesInWindow;

    private List<LegAlternativeDto> alternatives;
}
