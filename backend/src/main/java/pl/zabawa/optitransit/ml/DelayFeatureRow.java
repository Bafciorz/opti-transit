package pl.zabawa.optitransit.ml;

public record DelayFeatureRow(
        String tripId,
        int stopSequence,
        int maxStopSeq,
        String stopId,
        String arrivalTime,
        String departureTime,
        int arrivalSec,
        int tripStartSec,
        Integer pickupType,
        Double shapeDistTraveled,
        String routeId,
        String serviceId,
        Integer directionId,
        int routeType,
        double stopLat,
        double stopLon,
        boolean tripCrossesVistula
) {
}
