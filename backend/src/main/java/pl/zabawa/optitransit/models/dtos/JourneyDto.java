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
public class JourneyDto {

    private String tag;
    private String departure;
    private String arrival;
    private Integer predictedArrivalDelaySec;
    private String predictedArrival;
    private Boolean tightTransferWarning;

    @JsonAlias("duration_sec")
    private Integer durationSec;

    @JsonAlias("walk_sec")
    private Integer walkSec;

    private Integer transfers;
    private List<RouteLegDto> legs;
}
