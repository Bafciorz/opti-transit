-- =============================================================================
-- Lokalny zestaw danych testowych (Warszawa) do testowania API w Postmanie
-- Bezpieczny do wielokrotnego uruchamiania (idempotentny)
-- =============================================================================

-- 1. Przewoźnik
INSERT INTO public.gtfs_agency (agency_id, agency_name, agency_url, agency_timezone, agency_lang)
VALUES ('1', 'ZTM Warszawa', 'https://www.wtp.waw.pl', 'Europe/Warsaw', 'pl')
ON CONFLICT (agency_id) DO NOTHING;

-- 2. Linie (tramwaje, autobus, metro)
INSERT INTO public.gtfs_routes (route_id, agency_id, route_short_name, route_long_name, route_type, route_color, route_text_color)
VALUES
    ('17',  '1', '17',  'PKP Służewiec - Winnica', 0, 'B60000', 'FFFFFF'),
    ('18',  '1', '18',  'PKP Służewiec - Żerań FSO', 0, 'B60000', 'FFFFFF'),
    ('503', '1', '503', 'Natolin Płn. - Konwiktorska', 3, '880E4F', 'FFFFFF'),
    ('M2',  '1', 'M2',  'Bemowo - Bródno', 1, 'C62828', 'FFFFFF')
ON CONFLICT (route_id) DO UPDATE SET route_long_name = EXCLUDED.route_long_name;

-- 3. Przystanki (prawdziwe współrzędne GPS w Warszawie)
INSERT INTO public.gtfs_stops (stop_id, stop_name, stop_code, platform_code, stop_lat, stop_lon, location_type, wheelchair_boarding, zone_id, town_name, street_name)
VALUES
    ('700901', 'Centrum',             '01', '01', 52.2301, 21.0115, 0, 1, '1', 'Warszawa', 'ul. Marszałkowska'),
    ('700907', 'Centrum',             '07', '07', 52.2295, 21.0128, 0, 1, '1', 'Warszawa', 'Al. Jerozolimskie'),
    ('700201', 'Dw. Centralny',       '01', '01', 52.2289, 21.0033, 0, 1, '1', 'Warszawa', 'Al. Jerozolimskie'),
    ('701406', 'Metro Świętokrzyska', '06', '06', 52.2355, 21.0085, 0, 1, '1', 'Warszawa', 'ul. Marszałkowska'),
    ('701101', 'Rondo Radosława',     '01', '01', 52.2557, 20.9818, 0, 1, '1', 'Warszawa', 'Al. Jana Pawła II'),
    ('100301', 'Dw. Wileński',        '01', '01', 52.2543, 21.0355, 0, 1, '1', 'Warszawa', 'Al. Solidarności'),
    ('701302', 'Pl. Wilsona',         '02', '02', 52.2693, 20.9862, 0, 1, '1', 'Warszawa', 'ul. Słowackiego')
ON CONFLICT (stop_id) DO UPDATE SET stop_name = EXCLUDED.stop_name, street_name = EXCLUDED.street_name;

-- 4. Geometria tras (shapes) do rysowania na mapie
INSERT INTO public.gtfs_shapes (shape_id, shape_pt_sequence, shape_pt_lat, shape_pt_lon, shape_dist_traveled)
VALUES
    ('SHP_18_0', 1, 52.2301, 21.0115,    0.0),
    ('SHP_18_0', 2, 52.2328, 21.0101,  320.0),
    ('SHP_18_0', 3, 52.2355, 21.0085,  640.0),
    ('SHP_18_0', 4, 52.2402, 21.0058, 1210.0),
    ('SHP_18_0', 5, 52.2446, 21.0019, 1780.0),

    ('SHP_17_0', 1, 52.2289, 21.0033,    0.0),
    ('SHP_17_0', 2, 52.2331, 20.9983,  580.0),
    ('SHP_17_0', 3, 52.2435, 20.9935, 1820.0),
    ('SHP_17_0', 4, 52.2557, 20.9818, 3400.0),

    ('SHP_M2_0', 1, 52.2355, 21.0085,    0.0),
    ('SHP_M2_0', 2, 52.2369, 21.0176,  660.0),
    ('SHP_M2_0', 3, 52.2400, 21.0315, 1680.0),
    ('SHP_M2_0', 4, 52.2543, 21.0355, 3300.0)
ON CONFLICT (shape_id, shape_pt_sequence) DO NOTHING;

-- 5. Kalendarz kursowania (gtfs_calendar_dates — aktywna usługa WD na dzisiaj)
INSERT INTO public.gtfs_calendar_dates (service_id, date, exception_type)
VALUES ('WD', CURRENT_DATE, 1)
ON CONFLICT (service_id, date) DO UPDATE SET exception_type = EXCLUDED.exception_type;

-- 6. Kursy (trips)
INSERT INTO public.gtfs_trips (trip_id, route_id, service_id, shape_id, trip_headsign, direction_id, wheelchair_accessible)
VALUES
    ('TRIP_18_MORNING',  '18',  'WD', 'SHP_18_0', 'Żerań FSO',    0, 1),
    ('TRIP_18_EVENING1', '18',  'WD', 'SHP_18_0', 'Żerań FSO',    0, 1),
    ('TRIP_18_EVENING2', '18',  'WD', 'SHP_18_0', 'Żerań FSO',    0, 1),
    ('TRIP_17_EVENING1', '17',  'WD', 'SHP_17_0', 'Winnica',      0, 1),
    ('TRIP_503_EVENING', '503', 'WD', NULL,       'Konwiktorska', 0, 1),
    ('TRIP_M2_EVENING',  'M2',  'WD', 'SHP_M2_0', 'Bródno',       0, 1)
ON CONFLICT (trip_id) DO UPDATE SET trip_headsign = EXCLUDED.trip_headsign;

-- 6. Rozkład jazdy (stop_times) — godziny poranne i wieczorne (aż do 23:45), żeby zawsze było widać odjazdy
INSERT INTO public.gtfs_stop_times (trip_id, stop_sequence, stop_id, arrival_time, departure_time)
VALUES
    -- Kurs poranny linii 18
    ('TRIP_18_MORNING',  1, '700901', '08:30:00', '08:30:00'),
    ('TRIP_18_MORNING',  2, '701406', '08:32:00', '08:32:00'),

    -- Kursy wieczorne linii 18 (z Centrum 01)
    ('TRIP_18_EVENING1', 1, '700901', '19:35:00', '19:35:00'),
    ('TRIP_18_EVENING1', 2, '701406', '19:38:00', '19:38:00'),

    ('TRIP_18_EVENING2', 1, '700901', '21:15:00', '21:15:00'),
    ('TRIP_18_EVENING2', 2, '701406', '21:18:00', '21:18:00'),

    -- Kurs linii 17 (Dw. Centralny -> Rondo Radosława -> Pl. Wilsona)
    ('TRIP_17_EVENING1', 1, '700201', '19:40:00', '19:40:00'),
    ('TRIP_17_EVENING1', 2, '700901', '19:44:00', '19:44:00'),
    ('TRIP_17_EVENING1', 3, '701101', '19:56:00', '19:56:00'),
    ('TRIP_17_EVENING1', 4, '701302', '20:03:00', '20:03:00'),

    -- Kurs linii 503 (z Centrum 07)
    ('TRIP_503_EVENING', 1, '700907', '20:10:00', '20:10:00'),
    ('TRIP_503_EVENING', 2, '701406', '20:15:00', '20:15:00'),

    -- Kurs M2 (Świętokrzyska -> Dw. Wileński)
    ('TRIP_M2_EVENING',  1, '701406', '23:30:00', '23:30:00'),
    ('TRIP_M2_EVENING',  2, '100301', '23:38:00', '23:38:00')
ON CONFLICT (trip_id, stop_sequence) DO NOTHING;

-- 7. Pozycje pojazdów na żywo (świeże znaczniki NOW() — wyczyść poprzednie testowe przed wstawieniem)
DELETE FROM public.vehicle_positions WHERE vehicle_id LIKE 'TEST_%';

INSERT INTO public.vehicle_positions (time, fetched_at, vehicle_id, route_id, brigade, latitude, longitude, vehicle_label)
VALUES
    -- Starsza i nowsza pozycja tego samego pojazdu (test DISTINCT ON - API zwróci tylko nowszą!)
    (NOW() - INTERVAL '3 minutes',  NOW(), 'TEST_V_18_01',  '18',  '05', 52.2302, 21.0114, '18/05'),
    (NOW() - INTERVAL '20 seconds', NOW(), 'TEST_V_18_01',  '18',  '05', 52.2328, 21.0101, '18/05'),

    -- Aktywne pojazdy linii 17 i 503
    (NOW() - INTERVAL '45 seconds', NOW(), 'TEST_V_17_02',  '17',  '02', 52.2435, 20.9935, '17/02'),
    (NOW() - INTERVAL '1 minute',   NOW(), 'TEST_V_503_01', '503', '01', 52.2298, 21.0150, '503/01'),

    -- Nieaktywny / przestarzały sygnał (30 min temu — domyślnie odfiltrowany przy maxAgeMinutes=5)
    (NOW() - INTERVAL '30 minutes', NOW(), 'TEST_V_STALE',  '18',  '99', 52.2500, 21.0000, '18/99');

-- 8. Metadane feedu
INSERT INTO public.feed_metadata (feed_version, feed_publisher_name, routes_count, stops_count, trips_count, stop_times_count)
VALUES ('local-seed-v1', 'Opti-Transit Local Seed', 4, 7, 6, 14);
