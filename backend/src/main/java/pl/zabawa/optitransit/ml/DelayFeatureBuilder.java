package pl.zabawa.optitransit.ml;

import org.springframework.stereotype.Component;

import java.time.LocalDate;
import java.time.Month;
import java.util.List;
import java.util.OptionalInt;
import java.util.Set;

/**
 * Builds the 34-element float32 feature vector expected by ml/models/delay_model.onnx
 * (schema_version = 1, see ml/README.md section 4.2).
 */
@Component
public class DelayFeatureBuilder {

    public static final int FEATURE_COUNT = 34;
    public static final int EXPECTED_SCHEMA_VERSION = 1;
    public static final Set<Integer> SUPPORTED_ROUTE_TYPES = Set.of(0, 3); // 0 = tram, 3 = bus

    private static final double PKIN_LAT = 52.2318;
    private static final double PKIN_LON = 21.0060;
    private static final double KM_PER_DEGREE = 111.32;
    private static final double COS_PKIN_LAT = Math.cos(Math.toRadians(PKIN_LAT));

    public float[] build(DelayFeatureRow row, LocalDate serviceDate, int stopsPerHour, DelayModelMetadata meta) {
        float[] f = new float[FEATURE_COUNT];

        int arrSec = row.arrivalSec();
        int hour = Math.floorMod(arrSec / 3600, 24);
        int minuteOfDay = hour * 60 + ((arrSec % 3600) / 60);
        int dowIdx = serviceDate.getDayOfWeek().getValue() - 1; // 0 = Monday .. 6 = Sunday
        int isWeekend = dowIdx >= 5 ? 1 : 0;

        String serviceCode = extractServiceCode(row.serviceId(), row.tripId());
        int isSpecialDay = (isSpecialDate(serviceDate)
                || (dowIdx <= 4 && ("NdS".equals(serviceCode) || "SbS".equals(serviceCode)))) ? 1 : 0;

        int routeType = row.routeType();
        int directionId = row.directionId() != null ? row.directionId() : -1;
        int pickupType = row.pickupType() != null ? row.pickupType() : 0;
        int stopSeq = row.stopSequence();
        int maxStopSeq = row.maxStopSeq();

        float stopProgress = maxStopSeq == 0 ? Float.NaN : (float) ((double) stopSeq / maxStopSeq);
        double shapeDistKm = row.shapeDistTraveled() != null ? row.shapeDistTraveled() : 0.0;
        float avgStopSpacingKm = stopSeq == 0 ? Float.NaN : (float) (shapeDistKm / stopSeq);

        double elapsedMin = Math.max((arrSec - row.tripStartSec()) / 60.0, 0.0);
        float scheduledSpeedKmh = elapsedMin > 0.5
                ? (float) Math.min(shapeDistKm / (elapsedMin / 60.0), 80.0)
                : Float.NaN;

        double stopLat = row.stopLat();
        double stopLon = row.stopLon();
        double dLatKm = (stopLat - PKIN_LAT) * KM_PER_DEGREE;
        double dLonKm = (stopLon - PKIN_LON) * KM_PER_DEGREE * COS_PKIN_LAT;
        float distCenterKm = (float) Math.sqrt(dLatKm * dLatKm + dLonKm * dLonKm);
        int isRightBank = isRightBank(stopLat, stopLon);

        // 0..7: time & calendar
        f[0] = hour;
        f[1] = minuteOfDay;
        f[2] = (float) Math.sin(2.0 * Math.PI * minuteOfDay / 1440.0);
        f[3] = (float) Math.cos(2.0 * Math.PI * minuteOfDay / 1440.0);
        f[4] = (float) Math.sin(2.0 * Math.PI * dowIdx / 7.0);
        f[5] = (float) Math.cos(2.0 * Math.PI * dowIdx / 7.0);
        f[6] = isWeekend;
        f[7] = isSpecialDay;

        // 8..17: route & schedule tightness
        f[8] = routeType;
        f[9] = directionId;
        f[10] = pickupType;
        f[11] = stopSeq;
        f[12] = maxStopSeq;
        f[13] = stopProgress;
        f[14] = (float) shapeDistKm;
        f[15] = avgStopSpacingKm;
        f[16] = (float) elapsedMin;
        f[17] = scheduledSpeedKmh;

        // 18..23: spatial, Vistula & stop load
        f[18] = (float) stopLat;
        f[19] = (float) stopLon;
        f[20] = distCenterKm;
        f[21] = isRightBank;
        f[22] = row.tripCrossesVistula() ? 1.0f : 0.0f;
        f[23] = stopsPerHour;

        // 24..27: service_code one-hot (PcS, PtS, SbS, NdS)
        List<String> serviceCodes = meta.resolvedServiceCodes();
        for (int i = 0; i < Math.min(4, serviceCodes.size()); i++) {
            f[24 + i] = serviceCodes.get(i).equals(serviceCode) ? 1.0f : 0.0f;
        }

        // 28..33: target encoding lookups
        int bucket = meta.timeBucket(hour);
        String routeId = row.routeId() != null ? row.routeId() : "";
        String stopId = row.stopId() != null ? row.stopId() : "";
        String stopGroup = stopId.length() <= 4 ? stopId : stopId.substring(0, 4);

        f[28] = meta.lookupTe("te_route_dir", routeId + "|" + directionId);
        f[29] = meta.lookupTe("te_route_dir_srv", routeId + "|" + directionId + "|" + serviceCode);
        f[30] = meta.lookupTe("te_route_dir_bucket", routeId + "|" + directionId + "|" + isWeekend + "|" + bucket);
        f[31] = meta.lookupTe("te_stop_group", stopGroup + "|" + routeType);
        f[32] = meta.lookupTe("te_stop_group_bucket", stopGroup + "|" + routeType + "|" + isWeekend + "|" + bucket);
        f[33] = meta.lookupTe("te_stop_id", stopId);

        return f;
    }

    public static boolean isSupportedRouteType(int routeType) {
        return SUPPORTED_ROUTE_TYPES.contains(routeType);
    }

    /**
     * 9-segment polyline approximating the Vistula river in Warsaw (1 = right bank, 0 = left bank).
     */
    public static int isRightBank(double lat, double lon) {
        double riverLon;
        if (lat < 52.160) {
            riverLon = 21.195 + (lat - 52.100) / (52.160 - 52.100) * (21.148 - 21.195);
        } else if (lat < 52.218) {
            riverLon = 21.148 + (lat - 52.160) / (52.218 - 52.160) * (21.073 - 21.148);
        } else if (lat < 52.226) {
            riverLon = 21.073 + (lat - 52.218) / (52.226 - 52.218) * (21.049 - 21.073);
        } else if (lat < 52.235) {
            riverLon = 21.049 + (lat - 52.226) / (52.235 - 52.226) * (21.042 - 21.049);
        } else if (lat < 52.240) {
            riverLon = 21.042 + (lat - 52.235) / (52.240 - 52.235) * (21.036 - 21.042);
        } else if (lat < 52.260) {
            riverLon = 21.036 + (lat - 52.240) / (52.260 - 52.240) * (21.011 - 21.036);
        } else if (lat < 52.283) {
            riverLon = 21.011 + (lat - 52.260) / (52.283 - 52.260) * (20.996 - 21.011);
        } else if (lat < 52.316) {
            riverLon = 20.996 + (lat - 52.283) / (52.316 - 52.283) * (20.935 - 20.996);
        } else {
            riverLon = 20.935 + (lat - 52.316) / (52.360 - 52.316) * (20.895 - 20.935);
        }
        return lon > riverLon ? 1 : 0;
    }

    public static String extractServiceCode(String serviceId, String tripId) {
        if (serviceId != null && !serviceId.isBlank()) {
            int colonIdx = serviceId.lastIndexOf(':');
            if (colonIdx >= 0 && colonIdx + 1 < serviceId.length()) {
                return serviceId.substring(colonIdx + 1).trim();
            }
            return serviceId.trim();
        }
        if (tripId != null && !tripId.isBlank()) {
            String[] parts = tripId.split(":");
            if (parts.length >= 3) {
                return parts[2].trim();
            }
        }
        return "";
    }

    public static boolean isSpecialDate(LocalDate date) {
        Month month = date.getMonth();
        int day = date.getDayOfMonth();
        if ((month == Month.JANUARY && (day == 1 || day == 6))
                || (month == Month.MAY && (day == 1 || day == 3))
                || (month == Month.AUGUST && day == 15)
                || (month == Month.NOVEMBER && (day == 1 || day == 11))
                || (month == Month.DECEMBER && day >= 24)) {
            return true;
        }
        LocalDate easter = computeEasterSunday(date.getYear());
        return date.equals(easter)
                || date.equals(easter.plusDays(1))
                || date.equals(easter.plusDays(49))
                || date.equals(easter.plusDays(60));
    }

    private static LocalDate computeEasterSunday(int year) {
        int a = year % 19;
        int b = year / 100;
        int c = year % 100;
        int d = b / 4;
        int e = b % 4;
        int f = (b + 8) / 25;
        int g = (b - f + 1) / 3;
        int h = (19 * a + b - d - g + 15) % 30;
        int i = c / 4;
        int k = c % 4;
        int l = (32 + 2 * e + 2 * i - h - k) % 7;
        int m = (a + 11 * h + 22 * l) / 451;
        int month = (h + l - 7 * m + 114) / 31;
        int day = ((h + l - 7 * m + 114) % 31) + 1;
        return LocalDate.of(year, month, day);
    }

    public static OptionalInt parseGtfsTimeToSeconds(String timeStr) {
        if (timeStr == null || timeStr.isBlank()) {
            return OptionalInt.empty();
        }
        String[] parts = timeStr.trim().split(":");
        if (parts.length < 2 || parts.length > 3) {
            return OptionalInt.empty();
        }
        try {
            int hours = Integer.parseInt(parts[0]);
            int minutes = Integer.parseInt(parts[1]);
            int seconds = parts.length == 3 ? Integer.parseInt(parts[2]) : 0;
            if (hours < 0 || minutes < 0 || minutes > 59 || seconds < 0 || seconds > 59) {
                return OptionalInt.empty();
            }
            return OptionalInt.of(hours * 3600 + minutes * 60 + seconds);
        } catch (NumberFormatException ex) {
            return OptionalInt.empty();
        }
    }

    public static String formatGtfsSeconds(int totalSeconds) {
        int clamped = Math.max(0, totalSeconds);
        int hours = clamped / 3600;
        int minutes = (clamped % 3600) / 60;
        int seconds = clamped % 60;
        return String.format("%02d:%02d:%02d", hours, minutes, seconds);
    }

    public static String shiftGtfsTime(String timeStr, int deltaSeconds) {
        OptionalInt parsed = parseGtfsTimeToSeconds(timeStr);
        if (parsed.isEmpty()) {
            return null;
        }
        return formatGtfsSeconds(parsed.getAsInt() + deltaSeconds);
    }
}
