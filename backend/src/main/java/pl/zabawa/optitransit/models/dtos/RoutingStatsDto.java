package pl.zabawa.optitransit.models.dtos;

import com.fasterxml.jackson.annotation.JsonAlias;
import com.fasterxml.jackson.annotation.JsonIgnoreProperties;
import lombok.AllArgsConstructor;
import lombok.Builder;
import lombok.Data;
import lombok.NoArgsConstructor;

@Data
@Builder
@NoArgsConstructor
@AllArgsConstructor
@JsonIgnoreProperties(ignoreUnknown = true)
public class RoutingStatsDto {

    @JsonAlias("elapsed_ms")
    private Double elapsedMs;

    @JsonAlias("search_passes")
    private Integer searchPasses;

    @JsonAlias("states_settled")
    private Long statesSettled;

    @JsonAlias("edges_relaxed")
    private Long edgesRelaxed;
}
