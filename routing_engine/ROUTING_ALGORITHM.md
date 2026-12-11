# Opti-Transit — Algorytm Wyszukiwania Połączeń (`TransitRouter`)

Dokumentacja techniczna oraz instrukcja użytkowania silnika wyszukiwania tras komunikacji miejskiej w module `routing_engine` (C++20).

---

## 1. Model danych i graf warstwowy CSR

Algorytm działa bezpośrednio na niemutowalnym grafie [`TransitGraph`](include/opti/graph.hpp) przechowywanym w płaskich tablicach **CSR (Compressed Sparse Row)**.

```text
               BOARD (Parter -> Piętro)
  [Parter: słupek u] ─────────────────────► [Piętro: pattern p, poz. k]
     │         ▲                                        │
     │ WALK    │ ALIGHT (koszt: 15s / 45s / 60s)        │ BOARDED_TRANSIT (TransitEdgeMeta)
     ▼         └────────────────────────────────────────▼
  [Parter: słupek v]                        [Piętro: pattern p, poz. k+1]
```

### Warstwy grafu
1. **Parter (`nodes[0 .. num_stops - 1]`)** — fizyczne słupki przystankowe (`gtfs_stops`).
   - Współrzędne `lat`/`lon` w `gtfs_stops` służą wyłącznie wewnętrznie do wyznaczania przesiadek pieszych `WALK` (siatka przestrzenna `<= 350 m`, `1.25 m/s`) oraz dopuszczalnej heurystyki A\*. Sam router **nie** przyjmuje współrzędnych na wejściu — geolokalizacja i dobór najbliższego przystanku z pinezki są po stronie backendu.
   - Krawędzie `BOARD` prowadzą do wierzchołków Piętra (jeśli `pickup_type != 1`).
2. **Piętra (`nodes[num_stops .. nodes.size() - 1]`)** — stany „w pojeździe” pogrupowane wg unikalnej sekwencji przystanków, linii, kierunku oraz flag `can_board`/`can_alight` (`PatternKey`).
   - Każdy wierzchołek Piętra pamięta `mode_bit` (`MODE_TRAM`, `MODE_METRO`, `MODE_RAIL`, `MODE_BUS`) oraz koszt zejścia `alight_sec` (`60 s` Metro, `45 s` Kolej, `15 s` Bus/Tram).
   - Krawędź `BOARDED_TRANSIT` wskazuje przedział `[first_conn, last_conn)` w tablicy `connections` posortowanej rosnąco po `scheduled_dep`.
   - Każde `TripConnection` posiada indeks `next_conn_idx` do kolejnego odcinka tego samego kursu, dzięki czemu jazda kolejnymi przystankami tym samym pojazdem kosztuje **$O(1)$**.
   - **Kursy częstotliwościowe (`gtfs_frequencies` / `frequencies.txt`)**: linie kursujące wg taktu (m.in. **Metro M1 i M2**) są ładowane z tabeli `gtfs_frequencies` i rozwijane w `GraphBuilder::build` na konkretne odjazdy na jednym wspólnym wzorcu (`PatternKey`).

### Grupy przystankowe (zespoły przystankowe)
W warszawskim GTFS `stop_id` oznacza pojedynczy słupek (np. `701301`, `701304`) lub peron metra (`7013M:P1`), natomiast wejścia (`location_type != 0`) są odfiltrowywane już na etapie ładowania SQL. Podczas budowy grafu (`GraphBuilder::build`) słupki są łączone algorytmem Union-Find do płaskiego CSR grup (`stop_group_id`, `group_first_stop`, `group_stop_indices`, `group_names`):
- po wspólnym `parent_station` (perony stacji metra / kolei),
- po wspólnym **4-cyfrowym kodzie zespołu ZTM** (`100301` $\leftrightarrow$ `1003M:P2` w promieniu `<= 600 m` — łączy perony metra ze słupkami naziemnymi mimo różnic w nazwach typu `"Kabaty"` vs `"Metro Kabaty"` lub `"Dworzec Wileński"` vs `"Dw. Wileński"`),
- po parze `(town_name, stop_name)` w promieniu `<= 600 m` (zapobiega sklejaniu identycznych nazw w różnych miejscowościach, np. „Szkolna” w Piasecznie vs w Legionowie),
- po parze `(town_name, nazwa bez prefiksu "Metro ")` w promieniu `<= 350 m` (łączy np. naziemne słupki „Centrum” ze stacją „Metro Centrum”),
- po **kanonicznym rdzeniu nazwy** (`canonical_stop_stem`) w promieniu `<= 500 m` — łączy wieloczłonowe węzły o różnych wariantach nazw, m.in. `"Lotnisko Chopina"` (z martwym słupkiem technicznym `404071`) + `"Lotnisko Chopina - Odloty"` + `"Lotnisko Chopina - Przyloty"` + `"Warszawa Lotnisko Chopina"`, `"Dw. Wschodni (Kijowska)"` + `"(Lubelska)"` + `"Warszawa Wschodnia"`, `"Dw. Centralny"` + `"Warszawa Centralna"`, `"Dw. Zachodni"` + `"Warszawa Zachodnia (Peron 9)"`, `"PKP Służewiec"` + `"Warszawa Służewiec"`,
- dla dużych zespołów przesiadkowych (odległości wewnątrz grupy `350 m < d <= 600 m`) generowane są także brakujące krawędzie `WALK` pomiędzy słupkami węzła,
- przy wyborze nazwy grupy (`group_names`) głosują najpierw **aktywne słupki** (`stop_is_active`, czyli mające `BOARD`/`ALIGHT` — martwe słupki techniczne ZTM o kodach `71..73` nie wygrywają już z głównym węzłem) i usuwane są zbędne dopiski terminalne/nawiasowe tam, gdzie słupki mają różne sufiksy (np. `"Lotnisko Chopina"` zamiast `"Lotnisko Chopina - Odloty"`).
- normalizacja nazw (`normalize_stop_query` + `canonical_stop_stem`) ujednolica skróty (`dworzec` $\to$ `dw`, `plac` $\to$ `pl`, `aleja`/`aleje` $\to$ `al`, `osiedle` $\to$ `os`, `generala` $\to$ `gen`, `ksiedza` $\to$ `ks`, `cmentarz` $\to$ `cm`), usuwa opcjonalne prefiksy potoczne (`Metro`, `Rondo`, `PKP`, `WKD`, `SKM`, `Dw.`, `Pl.`, `Warszawa`, `Stacja`), sufiksy terminalne (`- Odloty`, `- Przyloty`, `(Peron 9)`) oraz różnice rodzaju przymiotnikowego (`Warszawa Centralna` $\leftrightarrow$ `Dw. Centralny`, `Warszawa Wschodnia` $\leftrightarrow$ `Dw. Wschodni`).

Przy zapytaniu `metro-centrum-4 -> przystanek-alfa-1` (domyślnie `expand_stop_groups = true`) algorytm startuje równolegle ze **wszystkich** słupków zespołu `Metro Centrum` (koszt startowy `0 s`) i kończy na **dowolnym** słupku zespołu `Przystanek Alfa`.

Obsługiwane formaty wejściowe nazw (`TransitRouter::resolve_stop`):
1. Dokładne `stop_id` (np. `"701304"`, `"metro-centrum-4"`),
2. Nazwa zespołu z polskimi znakami lub bez (np. `"Metro Świętokrzyska"`, `"metro swietokrzyska"`, `"swietokrzyska"`),
3. Kanoniczny rdzeń / potoczne warianty nazw (np. `"Rondo Wiatraczna"` $\to$ `"Wiatraczna"`, `"Lotnisko Chopina"` / `"Lotnisko Chopina Odloty"`, `"Warszawa Centralna"` $\to$ `"Dw. Centralny"`, `"Dworzec Wschodni"` $\to$ `"Dw. Wschodni"`),
4. Nazwa (lub rdzeń) + numer słupka (np. `"Metro Świętokrzyska 02"`, `"Rondo Wiatraczna 03"`),
5. Prefiks, dopasowanie wszystkich tokenów lub podciąg nazwy, a przy braku trafienia — podpowiedzi `"Czy chodzilo Ci o: ...?"` oparte na `TransitRouter::search_stops`.

---

## 2. Algorytm wyszukiwania: Warstwowy Time-Dependent A\*

Rdzeń zaimplementowany w [`TransitRouter`](include/opti/router.hpp) ([`router.cpp`](src/router.cpp)) to **Label-Setting Warstwowy Time-Dependent A\*** z reużywalnym buforem pamięci `RouterWorkspace` (mechanizm epok `epoch` eliminuje kosztowne zerowanie tablic między zapytaniami).

### 2.1. Przestrzeń stanów
Dla limitu przesiadek `max_transfers` ($\text{max\_legs} = \text{max\_transfers} + 1$):
- **Stany Parteru**: `(stop_idx, legs_used, sub_state)`, gdzie `sub_state ∈ {READY_WALK (0), AFTER_WALK (1)}`:
  - rozdzielenie `READY_WALK` (start / wyjście `ALIGHT` z pojazdu) od `AFTER_WALK` (po przejściu `WALK`) blokuje nierealistyczne łańcuchy `WALK -> WALK -> WALK` bez błędnego przycinania legalnych ścieżek.
- **Stany Piętra**: `(floor_node, legs_used)` z zapisanym `best_conn[state]` i `best_day_shift[state]`:
  - przejście przez `BOARD` wyszukuje najbliższy aktywny kurs dający najwcześniejszy przyjazd na następny przystanek wzorca,
  - dalsza jazda po Piętrze przez `BOARDED_TRANSIT` podąża po `connections[conn_idx].next_conn_idx` w $O(1)$ — gwarantuje to pozostanie w tym samym pojeździe.

### 2.2. Koszt uogólniony, unikanie zbędnych spacerów i dopuszczalna heurystyka A\*
Minimalizowany koszt całkowitoliczbowy:
$$\text{cost} = (\text{arrival\_time} - t_{\text{start}}) + P_{\text{transfer}} \cdot \text{transfers} + \sum_{w \in \text{WALK}} (w + 60\text{ s})$$
- Domyślnie `transfer_penalty_sec = 180 s` (zapobiega absurdalnym przesiadkom dla zyskania kilkunastu sekund).
- **Kara dyskomfortu pieszego (`w + 60 s`) oraz zakaz „gonienia” tego samego kursu**: zapobiegają bezsensownemu podchodzeniu pieszo na sąsiedni przystanek podczas oczekiwania na ten sam pojazd (gdy można na niego spokojnie poczekać w miejscu startu). Dodatkowo w przebiegach `NEXT_DEPARTURE` pierwsze użyte kursy są blokowane w `blocked_first_trips`, aby wyszukiwarka nie proponowała „dogonienia” kursu z poprzedniej karty.
- Dopuszczalna heurystyka A\* wyliczana leniwie per fizyczny przystanek `stop_idx`:
  $$h(s) = \min_{t \in \text{targets}} \left\lfloor \frac{\max(0,\; \text{haversine}(s, t) - 1000\text{ m})}{v_{\max}} \right\rfloor$$
  - $v_{\max} = 32.0\text{ m/s}$ gdy dozwolone jest Metro lub Kolej; $22.0\text{ m/s}$ gdy aktywne są wyłącznie Tramwaje/Autobusy.
  - Bufor `1000 m` gwarantuje dopuszczalność nawet na odcinkach GTFS zaokrąglonych do pełnych minut (`0 s` czasu przejazdu).
  - Ustawienie `use_astar = false` (lub flaga `--dijkstra`) wyłącza heurystykę ($h = 0$) do weryfikacji optymalności.

### 2.3. Domyślna data/godzina, rozpoznawanie dnia tygodnia i opóźnienia ML
- **Domyślne wartości**: jeśli `RouteQuery::date` jest puste (`""`), silnik pobiera **aktualną lokalną datę systemową** (`current_local_date_iso()`). Jeśli `departure_time_sec < 0`, pobiera **aktualną lokalną godzinę systemową** (`current_local_time_sec()`).
- **Rozpoznawanie dnia tygodnia (`Pon–Pt / Sobota / Niedziela`)**:
  - Dla zadanego dnia `D` (oraz sąsiednich `D-1` i `D+1` na potrzeby kursów nocnych `24:00:00+` z dnia poprzedniego) silnik sprawdza dokładną datę w `gtfs_calendar_dates`.
  - Jeśli data wykracza poza załadowany w bazie przedział dat (np. przyszła niedziela), uruchamiany jest **fallback po dniu tygodnia** (`calendar_fallback_used = true`): dopasowywany jest najbliższy dzień o **identycznym dniu tygodnia** (Niedziela -> Niedziela, Sobota -> Sobota, dzień roboczy -> dzień roboczy; rozkład powszedni **nigdy** nie jest podstawiany za sobotę lub niedzielę).
- **Opóźnienia ML (`DelaySnapshot`)**: przekazanie `const DelaySnapshot*` przełącza czasy odjazdów/przyjazdów na `scheduled + delay` i automatycznie poszerza okno wyszukiwania o margines przyspieszeń/wyprzedzeń (`600 s`).

---

## 3. Alternatywy podróży i problem gęstego korytarza 1-przystankowego

Gdy na jednym odcinku kursuje wiele linii co kilkadziesiąt sekund, zwrócenie wielu niemal identycznych kart z tej samej minuty utrudniałoby wybór. Silnik rozwiązuje to trójstopniowo:

1. **Front Pareto (Przebieg 1)**: w jednym przebiegu A\* wyznaczane są niezdominowane trasy dla różnych liczb przesiadek (`FASTEST`, `DIRECT`, `FEWER_TRANSFERS`, `WALK_ONLY`).
2. **Grupowanie równoważnych linii na odcinku (`RouteLeg::alternatives`)**:
   - Dla każdego odcinka `TRANSIT` wyszukiwane są równoległe linie jadące tym samym odcinkiem (dla podróży 1-odcinkowej — pomiędzy wszystkimi słupkami grupy startowej i docelowej) w oknie `leg_alternatives_window_sec` (domyślnie `600 s`), nieopóźniające przyjazdu o więcej niż `300 s`.
   - Najszybsze unikalne linie (do `max_leg_alternatives = 5`) trafiają do `leg.alternatives`, a `total_alternatives_in_window` zlicza wszystkie pasujące kursy w oknie.
3. **Dywersyfikacja korytarza i późniejsze odjazdy (Przebieg 2 i 3+)**:
   - Gdy `max_results > 1`, Przebieg 2+ (`ALTERNATIVE_CORRIDOR`) kumulatywnie blokuje główne linie wcześniejszych tras, szukając alternatywnych korytarzy w akceptowalnym oknie czasu przyjazdu (`1` dla `max_results <= 4`, `2` dla `5..7`, `3` dla `>= 8`), a Przebieg 3+ (`NEXT_DEPARTURE`) wyznacza późniejsze odjazdy (skalowane do `min(max_results, 16)` w oknie `2 h`).
   - Dla kursów częstotliwościowych (`gtfs_frequencies`, np. Metro M1/M2) w polach `trip_id` zwracane jest bazowe `trip_id` z tabeli `gtfs_trips`, dzięki czemu backend poprawnie pobiera geometrię kształtu trasy (`/api/v1/shapes/trips/{tripId}`).

---

## 4. Dostępne filtry i parametry `RouteQuery`

| Pole `RouteQuery` | Domyślna wartość | Działanie |
|---|---:|---|
| `from_stop`, `to_stop` | `""` | Nazwa przystanku / zespołu (z/bez polskich znaków), `"nazwa + nr słupka"` lub `stop_id` |
| `expand_stop_groups` | `true` | Automatyczne rozwijanie słupka na cały zespół przystankowy |
| `date` | `""` | Data `"YYYY-MM-DD"` (puste = bieżąca data lokalna) |
| `departure_time_sec` | `-1` | Czas odjazdu w s od północy (`< 0` = bieżąca godzina lokalna) |
| `allowed_modes_mask` | `0x0F` | Maska bitowa `MODE_TRAM \| MODE_METRO \| MODE_RAIL \| MODE_BUS` (filtr w $O(1)$) |
| `max_transfers` | `3` | Maksymalna liczba przesiadek (`0..10`) |
| `min_transfer_sec` | `0` | Dodatkowy bufor czasowy przesiadek ponad `alight_sec + WALK` |
| `max_walk_sec` | `1200` | Limit łącznego czasu dojścia pieszego w trasie (sekundy) |
| `transfer_penalty_sec` | `180` | Kara w koszcie uogólnionym za każdą przesiadkę |
| `use_astar` | `true` | `true` = A\* z heurystyką Haversine, `false` = czysta Dijkstra |
| `max_results` | `4` | Maksymalna liczba zwracanych propozycji podróży (`1` = tylko najszybsza) |
| `max_leg_alternatives` | `5` | Maksymalna liczba równoległych linii w `RouteLeg::alternatives` |
| `leg_alternatives_window_sec` | `600` | Okno wyszukiwania równoległych kursów na odcinku (sekundy) |

---

## 5. Budowanie, testy i instrukcja użycia

### Budowanie lokalne (CMake + C++20, tryb Release)
```bash
cmake -S routing_engine -B routing_engine/build -DCMAKE_BUILD_TYPE=Release
cmake --build routing_engine/build -j
ctest --test-dir routing_engine/build --output-on-failure
```

### Uruchomienie benchmarku skali Warszawy
```bash
./routing_engine/build/opti_routing_benchmark
```

### Użycie CLI na żywej bazie PostgreSQL (`opti_transit_pipeline`)
*(Wymaga `libpq-dev` podczas kompilacji lokalnej lub obrazu Docker `routing_engine/Dockerfile`.)*

```bash
# Domyślne wyszukanie dla aktualnej daty (z rozpoznaniem dnia tygodnia) i bieżącej godziny:
./routing_engine/build/opti_graph_builder_cli --from "Metro Centrum" --to "Dworzec Centralny"

# Zapytanie na konkretną niedzielę i godzinę, wykluczenie kolei oraz metra:
./routing_engine/build/opti_graph_builder_cli \
  --from 701304 --to 700201 --date 2026-12-06 --time 17:15 \
  --exclude rail,metro --max-transfers 1

# Ścisłe zapytanie bez rozwijania grup słupków + wyjście JSON:
./routing_engine/build/opti_graph_builder_cli \
  --from "Centrum 04" --to "Krucza 01" --no-group --json

# Wyszukanie oficjalnych nazw zespołów przystankowych w załadowanym grafie:
./routing_engine/build/opti_graph_builder_cli --find-stop "wiatraczna"
./routing_engine/build/opti_graph_builder_cli --find-stop "lotnisko" --json

# Tryb interaktywny (ładuje graf z PostgreSQL raz i obsługuje kolejne zapytania + komendę 'search <fraza>'):
./routing_engine/build/opti_graph_builder_cli --interactive
# wewnątrz opti> search wiatraczna
# wewnątrz opti> --from "Rondo Wiatraczna" --to "Lotnisko Chopina" --time 08:30

# Tryb serwera HTTP REST (dla Spring Boot / Docker Compose, nasłuch na 0.0.0.0:$PORT, domyślnie 8081):
./routing_engine/build/opti_graph_builder_cli --serve
```

### Tryb serwera HTTP REST (`--serve`)
- `GET /health` — zwraca `200 OK {"status": "ok"}` po załadowaniu grafu (z `num_stops > 0`) lub `503 Service Unavailable {"status": "DOWN", "details": "..."}` podczas ładowania albo oczekiwania na zapełnienie bazy przez `data-pipeline`.
- `GET /route?from=...&to=...&date=...&time=...&exclude=...&max_transfers=...&min_transfer_sec=...&max_walk_sec=...&max_results=...&expand_stop_groups=...` — zwraca JSON identyczny z `format_routing_response_json` lub ustrukturyzowany błąd (`400` `INVALID_ROUTING_PARAMETER` / `UNSUPPORTED_TRANSPORT_MODE`, `404` `STOP_NOT_FOUND` z `suggestions[]` / `ROUTE_NOT_FOUND`, `503` `ROUTING_ENGINE_UNAVAILABLE`).
- `GET /stops/search?query=...&limit=15` — wyszukiwanie oficjalnych nazw zespołów przystankowych.
- `POST /reload` — przeładowuje graf z PostgreSQL w tle i atomowo podmienia go w pamięci bez zatrzymywania aktywnych zapytań `/route`.

Przez Docker (gdy lokalnie nie ma `libpq-dev`):
```bash
docker build -t opti-transit-routing ./routing_engine
docker run --rm -it --network host -e DB_HOST=localhost -e DB_NAME=opti_transit_pipeline \
  opti-transit-routing --interactive
```

### Przykład użycia z poziomu C++ API
```cpp
#include "opti/graph_builder.hpp"
#include "opti/router.hpp"

using namespace opti::routing;

RouterWorkspace ws; // jeden bufor per wątek roboczy

RouteQuery q;
q.from_stop = "metro-centrum-4";
q.to_stop = "przystanek-alfa-1";
// date = "" oraz departure_time_sec = -1 => bieżąca data i godzina systemowa
q.allowed_modes_mask = MODE_TRAM | MODE_BUS; // wykluczenie metra i kolei
q.max_transfers = 2;

const RoutingResponse resp = TransitRouter::find_routes(graph, q, nullptr, &ws);
std::cout << format_routing_response_text(graph, q, resp);
```

---

## 6. Zmierzone wyniki wydajności (benchmark skali Warszawy)

Pomiary wykonane w trybie `Release` (`g++ 15.2.0`) przez `opti_routing_benchmark` na syntetycznej sieci miejskiej (6 883 słupków, 2 209 zespołów przystankowych, 594 patterny, 332 892 połączenia `TripConnection`, 10.06 MB RAM CSR):

| Scenariusz (50 zapytań) | Avg [ms] | P50 [ms] | P95 [ms] | Max [ms] | Avg stany |
|---|---:|---:|---:|---:|---:|
| Krótka 0.3–1.2 km (A\*, 4 warianty) | 2.22 | 1.19 | 8.71 | 10.93 | 13 538 |
| Krótka 0.3–1.2 km (Dijkstra, 4 war.) | 2.34 | 1.40 | 8.84 | 11.04 | 15 245 |
| Średnia 3–7 km (A\*, 4 warianty) | 5.17 | 4.80 | 12.07 | 12.69 | 31 765 |
| Średnia 3–7 km (Dijkstra, 4 war.) | 5.59 | 5.40 | 12.99 | 14.21 | 36 464 |
| Długa 12–22 km (A\*, 4 warianty) | 6.18 | 6.58 | 13.94 | 23.76 | 38 492 |
| Długa 12–22 km (Dijkstra, 4 war.) | 6.39 | 6.54 | 14.48 | 23.97 | 43 385 |
| Długa 12–22 km (A\*, 1 przebieg) | 1.78 | 1.60 | 4.87 | 5.24 | 10 955 |
| Długa 12–22 km (Dijkstra, 1 przeb.) | 1.89 | 1.85 | 4.77 | 5.06 | 12 645 |
| Średnia bez Metro/Kolej (A\*) | 4.50 | 4.11 | 9.78 | 10.59 | 28 196 |
| Średnia `max_transfers=1` (A\*) | 0.45 | 0.29 | 1.46 | 2.52 | 3 696 |
| Średnia `max_transfers=0` (A\*) | 0.02 | 0.02 | 0.04 | 0.11 | 129 |

---

## 7. Format zwracanej odpowiedzi JSON (`--json` / `format_routing_response_json`)

```json
{
  "ok": true,
  "error_message": "",
  "effective_date": "2026-12-04",
  "weekday": "Piatek",
  "matched_calendar_date": "2026-12-04",
  "calendar_fallback_used": false,
  "effective_departure": "08:30:00",
  "origin_label": "Centrum",
  "origin_stop_count": 10,
  "destination_label": "Dw. Wileński",
  "destination_stop_count": 9,
  "stats": {
    "elapsed_ms": 68.490,
    "search_passes": 4,
    "states_settled": 40974,
    "edges_relaxed": 152300
  },
  "journeys": [
    {
      "tag": "FASTEST",
      "departure": "08:30:00",
      "arrival": "08:43:00",
      "duration_sec": 780,
      "walk_sec": 48,
      "transfers": 1,
      "legs": [
        {
          "type": "TRANSIT",
          "mode": "TRAM",
          "route_short_name": "18",
          "trip_id": "2026-12-04:18:PtS:05:0812",
          "headsign": "Żerań FSO",
          "from_stop_id": "701308",
          "from_stop_name": "Centrum",
          "to_stop_id": "701406",
          "to_stop_name": "Metro Świętokrzyska",
          "departure": "08:30:00",
          "arrival": "08:32:00",
          "duration_sec": 120,
          "stops_passed": 1,
          "total_alternatives_in_window": 2,
          "alternatives": [
            {"route": "4", "departure": "08:34:00", "arrival": "08:36:00"}
          ]
        },
        {
          "type": "WALK",
          "mode": "WALK",
          "route_short_name": "",
          "trip_id": "",
          "headsign": "",
          "from_stop_id": "701406",
          "from_stop_name": "Metro Świętokrzyska",
          "to_stop_id": "7014M:P2",
          "to_stop_name": "Świętokrzyska",
          "departure": "08:32:15",
          "arrival": "08:33:03",
          "duration_sec": 48,
          "stops_passed": 0,
          "total_alternatives_in_window": 0,
          "alternatives": []
        },
        {
          "type": "TRANSIT",
          "mode": "METRO",
          "route_short_name": "M2",
          "trip_id": "M2:PtM2n:BRO@30900",
          "headsign": "Bródno",
          "from_stop_id": "7014M:P2",
          "from_stop_name": "Świętokrzyska",
          "to_stop_id": "1003M:P2",
          "to_stop_name": "Dworzec Wileński",
          "departure": "08:35:00",
          "arrival": "08:43:00",
          "duration_sec": 480,
          "stops_passed": 4,
          "total_alternatives_in_window": 0,
          "alternatives": []
        }
      ]
    }
  ]
}
```

### Znaczenie głównych pól
- **Nagłówek odpowiedzi**: `ok`, `error_message`, `effective_date`, `weekday`, `matched_calendar_date`, `calendar_fallback_used`, `effective_departure`, `origin_label`/`origin_stop_count`, `destination_label`/`destination_stop_count`, `stats` (`elapsed_ms`, `search_passes`, `states_settled`, `edges_relaxed`).
- **Element `journeys[]`**:
  - `tag`: `"FASTEST"`, `"DIRECT"`, `"FEWER_TRANSFERS"`, `"ALTERNATIVE_CORRIDOR"`, `"NEXT_DEPARTURE"` lub `"WALK_ONLY"`.
  - `departure`, `arrival`, `duration_sec`, `walk_sec`, `transfers`.
- **Element `legs[]`**:
  - `type`: `"TRANSIT"` lub `"WALK"`; `mode`: `"TRAM"`, `"METRO"`, `"RAIL"`, `"BUS"` lub `"WALK"`.
  - `route_short_name`, `trip_id`, `headsign`, `from_stop_id`/`from_stop_name`, `to_stop_id`/`to_stop_name`, `departure`, `arrival`, `duration_sec`, `stops_passed`.
  - `total_alternatives_in_window` oraz `alternatives[]`: inne linie obsługujące ten sam odcinek w oknie `leg_alternatives_window_sec` (bez zapychania głównej listy `journeys[]`).

