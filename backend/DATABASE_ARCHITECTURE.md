# Architektura bazy danych — Backend (`opti_transit_pipeline` + schematy `public` i `backend`)

## Dlaczego 1 baza i 2 schematy zamiast 2 osobnych baz?

Wcześniej na jednym kontenerze PostgreSQL (`backend-db:5432`) istniały 2 osobne bazy:
- `opti_transit_pipeline` — zasilana przez `data_pipeline` (prawdziwe dane GTFS Static/Realtime) i czytana przez `routing_engine` (C++),
- `opti_transit_backend` — używana przez Spring Boota + Liquibase (puste tabele `gtfs_*`).

Przez to backend nie widział danych ładowanych przez `data_pipeline`, a utrzymywanie dwóch osobnych baz w Spring Boocie wymagałoby konfiguracji dwóch `DataSource`, dwóch `EntityManagerFactory`, dwóch `TransactionManager`ów oraz uniemożliwiałoby natywne `JOIN`-y między tabelami aplikacyjnymi a tabelami GTFS.

**Decyzja:** korzystamy z **jednej wspólnej bazy `opti_transit_pipeline`** z podziałem na **dwa osobne schematy PostgreSQL**:

```mermaid
flowchart TB
    subgraph PG["PostgreSQL: baza opti_transit_pipeline"]
        S1["Schemat: public\n(własność data_pipeline)\ngtfs_stops, gtfs_routes, gtfs_trips,\ngtfs_stop_times, gtfs_shapes,\ngtfs_calendar_dates, vehicle_positions, feed_metadata"]
        S2["Schemat: backend\n(własność Spring Boot + Liquibase)\ndatabasechangelog, app_status,\nprzyszłe tabele aplikacyjne"]
    end

    DP["data-pipeline (Python)"] -->|"zapis + Blue-Green swap"| S1
    RE["routing-engine (C++)"] -->|"odczyt GTFS"| S1
    BE["backend (Spring Boot)"] -->|"odczyt GTFS (read-only)"| S1
    BE <-->|"Liquibase + zapis"| S2
```

---

## Podział odpowiedzialności

### 1. Schemat `public` — własność `data_pipeline`
- Zarządzany wyłącznie przez [`data_pipeline/sql/schema.sql`](../data_pipeline/sql/schema.sql) oraz codzienny **Blue-Green table swap** w `data_pipeline/loaders/gtfs_static.py`.
- Zero zmian po stronie `data_pipeline` (Python) i `routing_engine` (C++).
- Backend Spring Boot traktuje te tabele jako **read-only**:
  - wszystkie encje GTFS/realtime mają jawnie `@Table(..., schema = "public")`,
  - natywne zapytania w `StopRepository` i `StopTimeRepository` używają prefiksu `public.gtfs_*`,
  - na profilu `dev` ustawiono `spring.jpa.hibernate.ddl-auto=none`, więc Hibernate nigdy nie zmodyfikuje tabel `data_pipeline`,
  - z Liquibase usunięto migracje tworzące tabele `gtfs_*`, aby uniknąć jakichkolwiek kolizji z Blue-Green swapem.

### 2. Schemat `backend` — własność Spring Boota i Liquibase
- Skonfigurowany w `application-dev.properties` i `application-local.properties`:
  - `spring.liquibase.default-schema=${DB_BACKEND_SCHEMA:backend}`
  - `spring.liquibase.liquibase-schema=${DB_BACKEND_SCHEMA:backend}`
- Klasa [`LiquibaseSchemaInitializer.java`](src/main/java/pl/zabawa/optitransit/config/LiquibaseSchemaInitializer.java) automatycznie wykonuje `CREATE SCHEMA IF NOT EXISTS backend` przed startem Liquibase (zweryfikowane testem integracyjnym `LiquibaseSchemaInitializerTest`).
- Dzięki temu `databasechangelog`, `databasechangeloglock`, `app_status` oraz przyszłe tabele backendowe są całkowicie odseparowane od schematu `public`.

---

## Zasady na przyszłość (ważne przy dodawaniu nowych tabel)

1. **Zawsze kwalifikuj nazwy tabel schematem `backend.` w plikach SQL Liquibase:**
   ```sql
   CREATE TABLE IF NOT EXISTS backend.moja_tabela (
       ...
   );
   ```
   *(Przy `--liquibase formatted sql` sam `default-schema` dotyczy tabel kontrolnych Liquibase, ale surowy SQL bez prefiksu trafiłby do domyślnego `public`.)*
2. **Nie dodawaj kluczy obcych (`FOREIGN KEY`) z tabel w `backend.*` do `public.gtfs_*`:**
   - Podczas Blue-Green swapu `data_pipeline` wykonuje `DROP TABLE gtfs_*_old CASCADE`.
   - Zamiast `REFERENCES public.gtfs_stops(stop_id)` przechowuj zwykłe `stop_id TEXT` / `route_id TEXT`.
3. **W encjach JPA dla nowych tabel backendowych** dopisuj `@Table(name = "...", schema = "backend")`.

---

## Wdrożenie na serwerze DEV (`docker-compose.dev.yml`)

- W [`docker-compose.dev.yml`](../docker-compose.dev.yml) zaktualizowano `POSTGRES_DB`, `healthcheck` oraz `DB_NAME` kontenera `backend` na `opti_transit_pipeline` (+ dodano `DB_BACKEND_SCHEMA=backend` i `ROUTING_ENGINE_URL`).
- Na już działającym serwerze DEV (z istniejącym wolumenem `dev_db_data`) baza `opti_transit_pipeline` już istnieje (utworzył ją wcześniej `data-pipeline`), a schemat `backend` oraz tabele Liquibase utworzą się **automatycznie** przy pierwszym restarcie kontenera `backend`.
- *(Opcjonalnie)* Starą, nieużywaną bazę `opti_transit_backend` można kiedyś usunąć ręcznie na DEV, ale nie przeszkadza w działaniu aplikacji.
