package pl.zabawa.optitransit.ml;

public record DelayQuery(
        String tripId,
        String stopId,
        Integer stopSequence,
        String targetTime,
        boolean matchDeparture
) {
    public static DelayQuery byStopSequence(String tripId, String stopId, Integer stopSequence, String departureTime) {
        return new DelayQuery(tripId, stopId, stopSequence, departureTime, true);
    }

    public static DelayQuery forDeparture(String tripId, String stopId, String departureTime) {
        return new DelayQuery(tripId, stopId, null, departureTime, true);
    }

    public static DelayQuery forArrival(String tripId, String stopId, String arrivalTime) {
        return new DelayQuery(tripId, stopId, null, arrivalTime, false);
    }
}
