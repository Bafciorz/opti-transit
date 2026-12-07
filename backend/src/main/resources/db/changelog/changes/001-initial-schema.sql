--liquibase formatted sql
--changeset opti-transit:001-init-schema

-- Tabele zarządzane przez backend w dedykowanym schemacie `backend`.
-- Tabele GTFS (gtfs_*, vehicle_positions, feed_metadata) należą do schematu `public`
-- i są zarządzane przez data_pipeline (Blue-Green table swap).
CREATE SCHEMA IF NOT EXISTS backend;

CREATE TABLE IF NOT EXISTS backend.app_status (
    id BIGSERIAL PRIMARY KEY,
    service_name VARCHAR(100) NOT NULL,
    status VARCHAR(50) NOT NULL,
    created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);
