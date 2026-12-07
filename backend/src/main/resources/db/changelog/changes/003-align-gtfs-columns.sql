--liquibase formatted sql
--changeset opti-transit:003-align-gtfs-columns

-- Dopasowanie kolumn gtfs_stops i gtfs_trips do schematu data_pipeline/sql/schema.sql
ALTER TABLE gtfs_stops ADD COLUMN IF NOT EXISTS location_type INT DEFAULT 0;
ALTER TABLE gtfs_stops ADD COLUMN IF NOT EXISTS parent_station TEXT;
ALTER TABLE gtfs_stops ADD COLUMN IF NOT EXISTS zone_id TEXT;
ALTER TABLE gtfs_stops ADD COLUMN IF NOT EXISTS stop_name_stem TEXT;
ALTER TABLE gtfs_stops ADD COLUMN IF NOT EXISTS street_name TEXT;

ALTER TABLE gtfs_trips ADD COLUMN IF NOT EXISTS shape_id TEXT;
