package pl.zabawa.optitransit.ml;

public record DelayPrediction(
        int delaySec,
        float rawDelaySec,
        boolean supported,
        String reason,
        DelayFeatureRow featureRow
) {
    public static DelayPrediction predicted(float rawDelaySec, DelayFeatureRow row) {
        return new DelayPrediction(Math.round(rawDelaySec), rawDelaySec, true, null, row);
    }

    public static DelayPrediction zeroFallback(String reason, DelayFeatureRow row) {
        return new DelayPrediction(0, 0.0f, false, reason, row);
    }
}
