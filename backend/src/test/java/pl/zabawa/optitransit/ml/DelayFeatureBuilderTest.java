package pl.zabawa.optitransit.ml;

import org.junit.jupiter.api.Test;

import java.time.LocalDate;
import java.util.List;
import java.util.Map;

import static org.junit.jupiter.api.Assertions.*;

class DelayFeatureBuilderTest {

    private final DelayFeatureBuilder builder = new DelayFeatureBuilder();

    private DelayModelMetadata sampleMetadata() {
        return DelayModelMetadata.builder()
                .schemaVersion(1)
                .serviceCodes(List.of("PcS", "PtS", "SbS", "NdS"))
                .timeBucketEdges(List.of(6, 10, 15, 19))
                .globalPrior(86.0f)
                .teEncoders(Map.of(
                        "te_route_dir", Map.of("18|0", 110.5f),
                        "te_route_dir_srv", Map.of("18|0|PcS", 120.25f),
                        "te_route_dir_bucket", Map.of("18|0|0|1", 130.0f),
                        "te_stop_group", Map.of("7002|0", 95.0f),
                        "te_stop_group_bucket", Map.of("7002|0|0|1", 105.0f),
                        "te_stop_id", Map.of("700201", 99.0f)
                ))
                .build();
    }

    @Test
    void build_ShouldPopulateAll34FeaturesMatchingContract() {
        // Thursday 2026-12-17 -> dow_idx = 3, not weekend, not special day
        LocalDate date = LocalDate.of(2026, 12, 17);
        DelayFeatureRow row = new DelayFeatureRow(
                "2026-12-17:18:PcS:05:0800",
                5,
                20,
                "700201",
                "08:15:00",
                "08:15:30",
                8 * 3600 + 15 * 60,
                8 * 3600,
                0,
                3.0,
                "18",
                "2026-12-17:PcS",
                0,
                0,
                52.2318, // PKiN -> dist_center_km = 0, left bank = 0
                21.0060,
                true
        );

        float[] f = builder.build(row, date, 24, sampleMetadata());

        assertEquals(34, f.length);
        assertEquals(8.0f, f[0]);
        assertEquals(495.0f, f[1]);
        assertEquals((float) Math.sin(2.0 * Math.PI * 495.0 / 1440.0), f[2], 1e-6f);
        assertEquals((float) Math.cos(2.0 * Math.PI * 495.0 / 1440.0), f[3], 1e-6f);
        assertEquals((float) Math.sin(2.0 * Math.PI * 3.0 / 7.0), f[4], 1e-6f);
        assertEquals((float) Math.cos(2.0 * Math.PI * 3.0 / 7.0), f[5], 1e-6f);
        assertEquals(0.0f, f[6]); // is_weekend
        assertEquals(0.0f, f[7]); // is_special_day
        assertEquals(0.0f, f[8]); // route_type (tram)
        assertEquals(0.0f, f[9]); // direction_id
        assertEquals(0.0f, f[10]); // pickup_type
        assertEquals(5.0f, f[11]); // stop_sequence
        assertEquals(20.0f, f[12]); // max_stop_seq
        assertEquals(0.25f, f[13], 1e-6f); // stop_progress
        assertEquals(3.0f, f[14], 1e-6f); // shape_dist_traveled
        assertEquals(0.6f, f[15], 1e-6f); // avg_stop_spacing_km
        assertEquals(15.0f, f[16], 1e-6f); // scheduled_elapsed_min
        assertEquals(12.0f, f[17], 1e-6f); // 3.0 km / 0.25 h = 12 km/h
        assertEquals(52.2318f, f[18], 1e-5f);
        assertEquals(21.0060f, f[19], 1e-5f);
        assertEquals(0.0f, f[20], 1e-4f); // PKiN distance
        assertEquals(0.0f, f[21]); // left bank
        assertEquals(1.0f, f[22]); // crosses Vistula
        assertEquals(24.0f, f[23]); // stops_per_hour
        assertEquals(1.0f, f[24]); // srv_PcS
        assertEquals(0.0f, f[25]); // srv_PtS
        assertEquals(0.0f, f[26]); // srv_SbS
        assertEquals(0.0f, f[27]); // srv_NdS
        assertEquals(110.5f, f[28]);
        assertEquals(120.25f, f[29]);
        assertEquals(130.0f, f[30]);
        assertEquals(95.0f, f[31]);
        assertEquals(105.0f, f[32]);
        assertEquals(99.0f, f[33]);
    }

    @Test
    void build_ShouldHandleNightTripsMissingValuesAndUnknownTeKeys() {
        // Sunday with unknown route/stop/serviceCode and arrival >= 24:00:00
        LocalDate sunday = LocalDate.of(2026, 12, 20);
        DelayFeatureRow row = new DelayFeatureRow(
                "2026-12-20:N99:CUSTOM:01:2450",
                0,
                0,
                "999901",
                "25:10:00",
                "25:10:00",
                25 * 3600 + 10 * 60,
                25 * 3600 + 10 * 60,
                null,
                null,
                "N99",
                "2026-12-20:CUSTOM",
                null,
                3,
                52.2480, // Praga Północ -> right bank
                21.0450,
                false
        );

        float[] f = builder.build(row, sunday, 2, sampleMetadata());

        assertEquals(1.0f, f[0]); // 25 % 24 = 1
        assertEquals(70.0f, f[1]); // 1 * 60 + 10
        assertEquals(1.0f, f[6]); // is_weekend
        assertEquals(-1.0f, f[9]); // direction_id null -> -1
        assertEquals(0.0f, f[10]); // pickup_type null -> 0
        assertTrue(Float.isNaN(f[13])); // stop_progress when max_stop_seq == 0
        assertEquals(0.0f, f[14]); // shape_dist_traveled null -> 0.0
        assertTrue(Float.isNaN(f[15])); // avg_stop_spacing_km when stop_sequence == 0
        assertEquals(0.0f, f[16]); // elapsed_min = 0
        assertTrue(Float.isNaN(f[17])); // scheduled_speed_kmh when elapsed_min <= 0.5
        assertEquals(1.0f, f[21]); // right bank
        assertEquals(0.0f, f[24]);
        assertEquals(0.0f, f[25]);
        assertEquals(0.0f, f[26]);
        assertEquals(0.0f, f[27]);
        for (int i = 28; i <= 33; i++) {
            assertEquals(86.0f, f[i], "Expected globalPrior fallback at index " + i);
        }
    }

    @Test
    void build_ShouldCapScheduledSpeedAt80AndMarkWeekdaySundayScheduleAsSpecialDay() {
        LocalDate wednesday = LocalDate.of(2026, 12, 16);
        DelayFeatureRow row = new DelayFeatureRow(
                "2026-12-16:503:NdS:01:1200",
                2,
                10,
                "700201",
                "12:02:00",
                "12:02:00",
                12 * 3600 + 120,
                12 * 3600,
                1,
                10.0, // 10 km in 2 min = 300 km/h -> capped at 80
                "503",
                "2026-12-16:NdS",
                1,
                3,
                52.23,
                21.01,
                false
        );

        float[] f = builder.build(row, wednesday, 5, sampleMetadata());

        assertEquals(1.0f, f[7]); // weekday with NdS -> special day
        assertEquals(80.0f, f[17]); // capped at 80 km/h
        assertEquals(1.0f, f[27]); // srv_NdS
    }

    @Test
    void helperMethods_ShouldMatchVistulaHolidaysBucketsAndTimeShifting() {
        assertEquals(0, DelayFeatureBuilder.isRightBank(52.2297, 21.0122)); // Centrum (left)
        assertEquals(1, DelayFeatureBuilder.isRightBank(52.2546, 21.0355)); // Dw. Wileński (right)

        assertTrue(DelayFeatureBuilder.isSpecialDate(LocalDate.of(2026, 11, 11)));
        assertTrue(DelayFeatureBuilder.isSpecialDate(LocalDate.of(2026, 12, 24)));
        assertTrue(DelayFeatureBuilder.isSpecialDate(LocalDate.of(2027, 3, 28))); // Easter Sunday 2027
        assertTrue(DelayFeatureBuilder.isSpecialDate(LocalDate.of(2027, 5, 27))); // Corpus Christi 2027
        assertFalse(DelayFeatureBuilder.isSpecialDate(LocalDate.of(2026, 12, 17)));

        DelayModelMetadata meta = sampleMetadata();
        assertEquals(0, meta.timeBucket(0));
        assertEquals(0, meta.timeBucket(5));
        assertEquals(1, meta.timeBucket(6));
        assertEquals(2, meta.timeBucket(10));
        assertEquals(3, meta.timeBucket(15));
        assertEquals(4, meta.timeBucket(19));
        assertEquals(4, meta.timeBucket(23));

        assertEquals("24:02:15", DelayFeatureBuilder.shiftGtfsTime("23:59:45", 150));
        assertEquals("00:00:00", DelayFeatureBuilder.shiftGtfsTime("00:00:30", -120));
        assertEquals("PcS", DelayFeatureBuilder.extractServiceCode("2026-12-17:PcS", null));
        assertEquals("PtS", DelayFeatureBuilder.extractServiceCode(null, "2026-12-18:18:PtS:05:0812"));
    }
}
