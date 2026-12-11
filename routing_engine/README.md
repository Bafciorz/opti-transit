# Opti-Transit — Routing Engine (Graf Warstwowy CSR + Time-Dependent A\*)

Moduł w C++20 realizujący budowę **Grafu Warstwowego Zależnego od Czasu** w płaskich strukturach **CSR (Compressed Sparse Row)** na podstawie rozkładu GTFS Static z bazy PostgreSQL (`opti_transit_pipeline`) oraz wielowariantowe wyszukiwanie tras po nazwie/ID przystanku (**Warstwowy Time-Dependent A\***).

Szczegółowa dokumentacja algorytmu, filtrów i instrukcja użytkowania znajduje się w [`ROUTING_ALGORITHM.md`](ROUTING_ALGORITHM.md).

## Struktura katalogu

```text
routing_engine/
├── CMakeLists.txt
├── Dockerfile
├── ROUTING_ALGORITHM.md   # Dokumentacja techniczna algorytmu, filtrów i API
├── include/opti/
│   ├── graph.hpp          # TransitGraph, Node, Edge, grupy przystankowe CSR, DelaySnapshot
│   ├── gtfs_data.hpp      # Struktury wejściowe dla tabel GTFS
│   ├── pg_loader.hpp      # Konfiguracja i loader PostgreSQL (libpq)
│   ├── graph_builder.hpp  # Interfejs GraphBuilder (etapy budowy grafu i grup)
│   ├── router.hpp         # TransitRouter, RouteQuery, RoutingResponse, CLI parser
│   └── http_server.hpp    # GraphStore i wielowątkowy serwer HTTP/1.1 (--serve)
├── src/
│   ├── graph.cpp          # TransitGraph::validate() + normalizacja nazw przystanków
│   ├── pg_loader.cpp      # Transakcja REPEATABLE READ READ ONLY + strumieniowy odczyt gtfs_stop_times
│   ├── graph_builder.cpp  # Budowa Parteru, grup przystanków, Pięter, CSR połączeń, siatki WALK
│   ├── router.cpp         # Warstwowy Time-Dependent A*, obsługa dni tygodnia, grupowanie linii
│   ├── http_server.cpp    # REST API (/health, /route, /stops/search, /reload)
│   └── main.cpp           # CLI + tryb --interactive + tryb serwera HTTP (--serve)
└── tests/
    ├── test_graph_builder.cpp
    ├── test_router.cpp
    ├── test_http_server.cpp
    └── benchmark_router.cpp
```

## Budowanie lokalne (CMake + C++20)

```bash
cmake -S routing_engine -B routing_engine/build -DCMAKE_BUILD_TYPE=Release
cmake --build routing_engine/build -j
ctest --test-dir routing_engine/build --output-on-failure
./routing_engine/build/opti_routing_benchmark
```

## Uruchomienie przeciwko bazie `opti_transit_pipeline`

Zmienne środowiskowe (domyślne wartości zgodne z `data_pipeline/db.py`):
- `DB_HOST` (domyślnie `localhost`)
- `DB_PORT` (domyślnie `5432`)
- `DB_NAME` (domyślnie `opti_transit_pipeline`)
- `DB_USER` (domyślnie `postgres`)
- `DB_PASSWORD` (domyślnie `postgres`)

```bash
# Statystyki grafu:
./routing_engine/build/opti_graph_builder_cli

# Wyszukanie oficjalnych nazw przystanków:
./routing_engine/build/opti_graph_builder_cli --find-stop "wiatraczna"

# Wyszukanie trasy dla bieżącej daty i godziny z wykluczeniem kolei i metra:
./routing_engine/build/opti_graph_builder_cli --from "Centrum" --to "Krucza" --exclude rail,metro

# Tryb interaktywny (graf w RAM ładowany raz; obsługuje też komendę 'search <fraza>'):
./routing_engine/build/opti_graph_builder_cli --interactive

# Tryb serwera HTTP REST dla backendu Spring Boot (domyślnie port $PORT lub 8081):
./routing_engine/build/opti_graph_builder_cli --serve
```

Lub przez Docker (buduje obraz, uruchamia testy `ctest` i uruchamia CLI / serwer HTTP):

```bash
docker build -t opti-transit-routing ./routing_engine
docker run --rm --network host -e DB_HOST=localhost -e DB_NAME=opti_transit_pipeline -e PORT=8081 opti-transit-routing --serve
```
