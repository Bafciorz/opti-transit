package pl.zabawa.optitransit.models.responses;

import lombok.AllArgsConstructor;
import lombok.Builder;
import lombok.Data;
import lombok.NoArgsConstructor;

import java.util.Map;

@Data
@Builder
@NoArgsConstructor
@AllArgsConstructor
public class DelayModelHealthResponse {

    private String status;
    private boolean enabled;
    private String modelPath;
    private Integer schemaVersion;
    private String trainedAt;
    private String objective;
    private Boolean exactOnly;
    private Integer featureCount;
    private Integer bestIteration;
    private Float globalPrior;
    private Map<String, Double> testMetrics;
    private String details;
}
