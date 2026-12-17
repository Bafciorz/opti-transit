package pl.zabawa.optitransit.ml;

import com.fasterxml.jackson.annotation.JsonIgnoreProperties;
import com.fasterxml.jackson.annotation.JsonProperty;
import lombok.AllArgsConstructor;
import lombok.Builder;
import lombok.Data;
import lombok.NoArgsConstructor;

import java.util.List;
import java.util.Map;

@Data
@Builder
@NoArgsConstructor
@AllArgsConstructor
@JsonIgnoreProperties(ignoreUnknown = true)
public class DelayModelMetadata {

    public static final List<String> DEFAULT_SERVICE_CODES = List.of("PcS", "PtS", "SbS", "NdS");
    public static final List<Integer> DEFAULT_TIME_BUCKET_EDGES = List.of(6, 10, 15, 19);

    @JsonProperty("schema_version")
    private int schemaVersion;

    @JsonProperty("trained_at")
    private String trainedAt;

    private String objective;

    @JsonProperty("exact_only")
    private Boolean exactOnly;

    @JsonProperty("drop_special_days")
    private Boolean dropSpecialDays;

    @JsonProperty("feature_cols")
    private List<String> featureCols;

    @JsonProperty("service_codes")
    private List<String> serviceCodes;

    @JsonProperty("time_bucket_edges")
    private List<Integer> timeBucketEdges;

    @JsonProperty("global_prior")
    private float globalPrior;

    @JsonProperty("te_encoders")
    private Map<String, Map<String, Float>> teEncoders;

    @JsonProperty("train_dates")
    private List<String> trainDates;

    @JsonProperty("val_dates")
    private List<String> valDates;

    @JsonProperty("test_dates")
    private List<String> testDates;

    @JsonProperty("best_iteration")
    private Integer bestIteration;

    @JsonProperty("test_metrics")
    private Map<String, Double> testMetrics;

    public List<String> resolvedServiceCodes() {
        return (serviceCodes != null && !serviceCodes.isEmpty()) ? serviceCodes : DEFAULT_SERVICE_CODES;
    }

    public List<Integer> resolvedTimeBucketEdges() {
        return (timeBucketEdges != null && !timeBucketEdges.isEmpty()) ? timeBucketEdges : DEFAULT_TIME_BUCKET_EDGES;
    }

    public int timeBucket(int hour) {
        int bucket = 0;
        for (int edge : resolvedTimeBucketEdges()) {
            if (hour >= edge) {
                bucket++;
            }
        }
        return bucket;
    }

    public float lookupTe(String encoderName, String key) {
        if (teEncoders == null || encoderName == null || key == null) {
            return globalPrior;
        }
        Map<String, Float> encoder = teEncoders.get(encoderName);
        if (encoder == null) {
            return globalPrior;
        }
        Float value = encoder.get(key);
        return value != null ? value : globalPrior;
    }
}
