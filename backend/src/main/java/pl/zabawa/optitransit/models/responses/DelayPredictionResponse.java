package pl.zabawa.optitransit.models.responses;

import lombok.AllArgsConstructor;
import lombok.Builder;
import lombok.Data;
import lombok.NoArgsConstructor;

@Data
@Builder
@NoArgsConstructor
@AllArgsConstructor
public class DelayPredictionResponse {

    private String tripId;
    private String stopId;
    private Integer stopSequence;
    private String serviceDate;
    private String routeId;
    private Integer routeType;
    private String scheduledArrival;
    private String scheduledDeparture;
    private Integer predictedDelaySec;
    private Double rawPredictedDelaySec;
    private String predictedArrival;
    private String predictedDeparture;
    private boolean supported;
    private String reason;
}
