package pl.zabawa.optitransit.models.requests;

import lombok.AllArgsConstructor;
import lombok.Builder;
import lombok.Data;
import lombok.NoArgsConstructor;

import java.util.List;

@Data
@Builder
@NoArgsConstructor
@AllArgsConstructor
public class RoutePlanRequest {

    private String from;
    private String to;
    private String date;
    private String time;
    private List<String> excludeModes;
    private Integer maxTransfers;
    private Integer minTransferSec;
    private Integer maxWalkSec;
    private Integer maxResults;
    private Boolean expandStopGroups;
}
