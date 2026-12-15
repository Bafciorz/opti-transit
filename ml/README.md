# Opti-Transit — Moduł ML (predykcja opóźnień)

Moduł odpowiedzialny za pobieranie archiwalnych danych GPS i rozkładów GTFS z serwera VPS, ekstrakcję rzeczywistych opóźnień (`delay_sec`) oraz trenowanie modelu **XGBoost**.

> **Ważne:** katalog `ml/data/` oraz pliki `*.parquet` i `*.zip` są ignorowane w [`.gitignore`](./.gitignore) — **nie commitujemy danych do Gita**. Na nowym komputerze/laptopie dane odtwarzasz jedną komendą skryptu [`scripts/fetch_data.py`](./scripts/fetch_data.py).

---

## 1. Wymagania

- **Do pobierania danych (`fetch_data.py`)**: dowolny Python 3.10+ (bez zewnętrznych bibliotek) + systemowy klient `ssh` z dostępem do VPS.
- **Do notebooka, treningu i eksportu ONNX**: środowisko Python/Conda z pakietami:
  ```bash
  pip install duckdb pyarrow pandas numpy xgboost scikit-learn onnxmltools onnxruntime matplotlib jupyter
  ```

---

## 2. Pobieranie danych z VPS (`scripts/fetch_data.py`)

Uruchamiaj w **Terminalu / PowerShellu** (nie przyciskiem *Run* w IDE, jeśli Twoje SSH pyta o hasło lub hasło do klucza).

### Podgląd dostępnych dni na serwerze
```powershell
python ml/scripts/fetch_data.py --list
```

### Pierwsze pobranie na nowym komputerze / laptopie (całe archiwum + ostatnie 24h z bazy)
```powershell
python ml/scripts/fetch_data.py --all --include-live-db
```

### Codzienne / cotygodniowe dociąganie nowych czystych dni (z `trip_id` + `warsaw_YYYY-MM-DD.zip`)
```powershell
# Tylko zamknięte dni w archiwum Parquet (z pasującym warsaw_YYYY-MM-DD.zip):
python ml/scripts/fetch_data.py

# Razem z bieżącymi danymi (<24h) z PostgreSQL (read-only, niczego nie usuwa z bazy):
python ml/scripts/fetch_data.py --include-live-db
```

### Inne przydatne warianty
```powershell
# Podgląd co i ile MB zostanie pobrane (bez transferu)
python ml/scripts/fetch_data.py --all --dry-run

# Tylko konkretne dni
python ml/scripts/fetch_data.py --dates 2026-12-13 2026-12-14 --include-live-db

# Wszystkie dni od wskazanej daty włącznie
python ml/scripts/fetch_data.py --from-date 2026-12-07 --include-live-db

# Tylko Parquety (bez 100 MB zipów GTFS) albo tylko zipy GTFS
python ml/scripts/fetch_data.py --no-gtfs
python ml/scripts/fetch_data.py --gtfs-only

# Wymuś ponowne pobranie mimo istnienia lokalnych plików
python ml/scripts/fetch_data.py --force
```

### Konfiguracja SSH (opcjonalnie)
Domyślnie skrypt łączy się z `ubuntu@opti-transit.duckdns.org` i kontenerem `opti-transit-dev-data-pipeline`. Jeśli łączysz się inaczej:
```powershell
python ml/scripts/fetch_data.py --host ubuntu@TWOJ_IP -i C:\Users\TWOJ_USER\.ssh\id_ed25519 --list
```
Możesz też ustawić na stałe zmienną środowiskową `OPTI_SSH_HOST`.

> Skrypt jest w pełni **read-only** dla VPS (nie usuwa nic z PostgreSQL ani z `/app/data/archive`), strumieniuje pliki jednym archiwum `tar` bez zostawiania śmieci na serwerze i przy kolejnych uruchomieniach automatycznie pomija niezmienione pliki, które masz już lokalnie.

---

## 3. Struktura katalogu `ml/`

```text
ml/
├── .gitignore
├── README.md
├── ml_opoznienia.ipynb            # Eksploracja, ekstrakcja opóźnień, trening XGBoost i eksport ONNX
├── models/
│   └── delay_model.onnx           # Gotowy, samowystarczalny model ONNX (z zaszytym opti_meta)
├── scripts/
│   └── fetch_data.py              # Pobieranie danych z VPS
└── data/                          # (ignorowane przez Git)
    ├── date=YYYY-MM-DD/
    │   └── hour=HH.parquet        # Surowe pingi GPS (co ~15 s, czas w UTC)
    ├── gtfs_static/
    │   └── warsaw_YYYY-MM-DD.zip  # Dzienne snapshoty rozkładu GTFS
    └── processed/
        └── delays_YYYY-MM-DD.parquet   # Wyliczone opóźnienia przystankowe (delay_sec)
```

---

## 4. Kontrakt modelu ONNX (`models/delay_model.onnx`)

Model `ml/models/delay_model.onnx` jest **jednym, samowystarczalnym plikiem** — zawiera zarówno drzewa XGBoosta, jak i słowniki Target Encodingu oraz konfigurację cech zaszytą w metadanych (`opti_meta`). Wszystkie 34 cechy wejściowe da się wyliczyć wyłącznie z tabel `gtfs_*` w PostgreSQL oraz daty i godziny kursu.

### 4.1. Interfejs ONNX i metadane `opti_meta`

- **Tensor wejściowy**: nazwa `"input"`, typ `float32`, kształt `[N, 34]` (obsługuje batchowanie dowolnej liczby przystanków naraz; na CPU 100 000 predykcji trwa ~0,9 s).
- **Tensor wyjściowy**: nazwa `"variable"` (indeks `0`), typ `float32`, kształt `[N, 1]` — przewidywane opóźnienie w **sekundach** (`delay_sec = actual_time - scheduled_time`; wartości dodatnie = spóźnienie, ujemne = przyspieszenie).
- **Metadane w pliku**: klucz `"opti_meta"` w `session.getMetadata().getCustomMetadata()` (UTF-8 JSON):
  - `schema_version` (`int`) — wersja kontraktu (`1`),
  - `feature_cols` (`string[34]`) — dokładna kolejność 34 cech,
  - `service_codes` (`string[4]`) — kolejność kolumn One-Hot: `["PcS", "PtS", "SbS", "NdS"]`,
  - `time_bucket_edges` (`int[4]`) — progi przedziałów godzinowych dla TE: `[6, 10, 15, 19]`,
  - `global_prior` (`float`) — globalna mediana opóźnienia z treningu (fallback, gdy klucza nie ma w słowniku TE; w v1: `86.0`),
  - `te_encoders` (`map<string, map<string, float>>`) — 6 słowników Target Encodingu (`te_route_dir`, `te_route_dir_srv`, `te_route_dir_bucket`, `te_stop_group`, `te_stop_group_bucket`, `te_stop_id`),
  - `trained_at`, `objective`, `exact_only`, `train_dates`, `val_dates`, `test_dates`, `best_iteration`, `test_metrics` — informacje diagnostyczne.

#### Integracja w Javie (Spring Boot / ONNX Runtime)

Zależność w `backend/pom.xml`:
```xml
<dependency>
    <groupId>com.microsoft.onnxruntime</groupId>
    <artifactId>onnxruntime</artifactId>
    <version>1.20.0</version>
</dependency>
```

Szkic inicjalizacji i inferencji (jedna współdzielona instancja `OrtEnvironment` i `OrtSession` jako singleton Springa — `OrtSession.run()` jest thread-safe):
```java
OrtEnvironment env = OrtEnvironment.getEnvironment();
OrtSession session = env.createSession(modelBytes, new OrtSession.SessionOptions());

String metaJson = session.getMetadata().getCustomMetadata().get("opti_meta");
// Parsuj metaJson (Jackson) -> global_prior, time_bucket_edges, service_codes, te_encoders

// features: float[batchSize][34]
try (OnnxTensor input = OnnxTensor.createTensor(env, features);
     OrtSession.Result result = session.run(Map.of("input", input))) {
    float[][] preds = (float[][]) result.get(0).getValue(); // preds[i][0] = delay_sec
}
```

> **Uwaga (Docker / Alpine):** natywna biblioteka `onnxruntime` pod Linuxa wymaga **glibc**. Jeśli obraz produkcyjny backendu używa `eclipse-temurin:25-jre-alpine` (musl), ładowanie rzuci `UnsatisfiedLinkError` — należy zmienić obraz runtime na bazujący na Debian/Ubuntu, np. `eclipse-temurin:25-jre-noble`.

---

### 4.2. Dokładna kolejność 34 cech wejściowych (`float32[34]`)

Oznaczenia bazowe dla wiersza `(trip_id, stop_sequence)` w dniu kursowania `service_date` (czas lokalny `Europe/Warsaw`):
- `arr_sec` — `gtfs_stop_times.arrival_time` przeliczone na sekundy od `00:00:00` dnia `service_date` (obsługuje kursy nocne `>= 24:00:00`, np. `25:10:00` = `90600` s),
- `trip_start_sec` — `MIN(arr_sec)` dla danego `trip_id`,
- `dow_idx` — dzień tygodnia daty `service_date` w zakresie `0..6` (`0` = poniedziałek, ..., `6` = niedziela, tj. `LocalDate.getDayOfWeek().getValue() - 1`),
- `service_code` — sufiks po `:` z `gtfs_trips.service_id` (np. `2026-12-14:PcS` -> `PcS`; równoważnie 3. segment `trip_id`),
- `stop_group` — pierwsze 4 znaki `stop_id` (kod zespołu przystankowego ZTM, np. `700201` -> `7002`).

| Indeks | Nazwa cechy | Zakres / typ | Wzór / źródło (`gtfs_*` w PostgreSQL) |
|---:|---|---|---|
| `0` | `hour` | `0..23` | `(arr_sec / 3600) % 24` (godzina zegarowa `scheduled_time`) |
| `1` | `minute_of_day` | `0..1439` | `hour * 60 + ((arr_sec % 3600) / 60)` |
| `2` | `time_sin` | `[-1, 1]` | `sin(2 * PI * minute_of_day / 1440.0)` |
| `3` | `time_cos` | `[-1, 1]` | `cos(2 * PI * minute_of_day / 1440.0)` |
| `4` | `dow_sin` | `[-1, 1]` | `sin(2 * PI * dow_idx / 7.0)` |
| `5` | `dow_cos` | `[-1, 1]` | `cos(2 * PI * dow_idx / 7.0)` |
| `6` | `is_weekend` | `0` lub `1` | `1` jeśli `dow_idx >= 5` (sobota/niedziela), inaczej `0` |
| `7` | `is_special_day` | `0` lub `1` | `1` jeśli święto ustawowe lub dzień roboczy (`dow_idx <= 4`) z rozkładem `NdS`/`SbS`, inaczej `0` |
| `8` | `route_type` | `0` lub `3` | `gtfs_routes.route_type` (`0` = tramwaj, `3` = autobus) |
| `9` | `direction_id` | `0`, `1`, `-1` | `COALESCE(gtfs_trips.direction_id, -1)` |
| `10` | `pickup_type` | `0..3` | `COALESCE(gtfs_stop_times.pickup_type, 0)` |
| `11` | `stop_sequence` | `>= 0` | `gtfs_stop_times.stop_sequence` |
| `12` | `max_stop_seq` | `>= 0` | `MAX(stop_sequence)` w ramach tego samego `trip_id` |
| `13` | `stop_progress` | `[0, 1]` | `stop_sequence / (double) max_stop_seq` (`Float.NaN` jeśli `max_stop_seq == 0`) |
| `14` | `shape_dist_traveled` | `>= 0` [km] | `COALESCE(gtfs_stop_times.shape_dist_traveled, 0.0)` (w warszawskim GTFS jednostką są **km**) |
| `15` | `avg_stop_spacing_km` | `>= 0` [km] | `shape_dist_traveled / stop_sequence` (`Float.NaN` jeśli `stop_sequence == 0`) |
| `16` | `scheduled_elapsed_min` | `>= 0` [min] | `max((arr_sec - trip_start_sec) / 60.0, 0.0)` |
| `17` | `scheduled_speed_kmh` | `[0, 80]` lub `NaN` | jeśli `elapsed_min > 0.5`: `min(shape_dist_traveled / (elapsed_min / 60.0), 80.0)`, inaczej `Float.NaN` |
| `18` | `stop_lat` | `~52.0..52.5` | `gtfs_stops.stop_lat` |
| `19` | `stop_lon` | `~20.7..21.4` | `gtfs_stops.stop_lon` |
| `20` | `dist_center_km` | `>= 0` [km] | `sqrt(((stop_lat - 52.2318) * 111.32)^2 + ((stop_lon - 21.0060) * 111.32 * cos(radians(52.2318)))^2)` (od PKiN) |
| `21` | `is_right_bank` | `0` lub `1` | `1` jeśli przystanek leży na prawym brzegu Wisły (patrz funkcja poniżej), inaczej `0` |
| `22` | `trip_crosses_vistula` | `0` lub `1` | `1` jeśli kurs ma przystanki po obu stronach Wisły (`MIN(is_right_bank) != MAX(is_right_bank)`), inaczej `0` |
| `23` | `stops_per_hour` | `>= 0` | liczba rozkładowych zatrzymań (`COUNT(*)`) na tym `stop_id` w tej samej godzinie `hour` w dniu `service_date` |
| `24` | `srv_PcS` | `0` lub `1` | `1.0` jeśli `service_code.equals("PcS")` (pon–czw), inaczej `0.0` |
| `25` | `srv_PtS` | `0` lub `1` | `1.0` jeśli `service_code.equals("PtS")` (piątek), inaczej `0.0` |
| `26` | `srv_SbS` | `0` lub `1` | `1.0` jeśli `service_code.equals("SbS")` (sobota), inaczej `0.0` |
| `27` | `srv_NdS` | `0` lub `1` | `1.0` jeśli `service_code.equals("NdS")` (niedziela/święto), inaczej `0.0` |
| `28` | `te_route_dir` | float [s] | `te("te_route_dir", "{route_id}\|{direction_id}")` |
| `29` | `te_route_dir_srv` | float [s] | `te("te_route_dir_srv", "{route_id}\|{direction_id}\|{service_code}")` |
| `30` | `te_route_dir_bucket` | float [s] | `te("te_route_dir_bucket", "{route_id}\|{direction_id}\|{is_weekend}\|{bucket}")` |
| `31` | `te_stop_group` | float [s] | `te("te_stop_group", "{stop_group}\|{route_type}")` |
| `32` | `te_stop_group_bucket` | float [s] | `te("te_stop_group_bucket", "{stop_group}\|{route_type}\|{is_weekend}\|{bucket}")` |
| `33` | `te_stop_id` | float [s] | `te("te_stop_id", "{stop_id}")` |

#### Reguły pomocnicze

1. **Lookup Target Encodingu (`28..33`) i `bucket`**:
   ```java
   int bucket = 0; // odpowiednik np.digitize(hour, time_bucket_edges) -> 0..4
   for (int edge : meta.timeBucketEdges) {
       if (hour >= edge) bucket++;
   }

   // Dla każdej z 6 cech TE: jeśli klucza nie ma w słowniku, użyj meta.globalPrior
   float teVal = meta.teEncoders.get(encoderName).getOrDefault(key, meta.globalPrior);
   ```
   Dla domyślnych progów `[6, 10, 15, 19]`: `0` = `0..5`, `1` = `6..9`, `2` = `10..14`, `3` = `15..18`, `4` = `19..23`.

2. **Prawy brzeg Wisły (`is_right_bank`, indeks `21`)** — 9-odcinkowa łamana nurtu Wisły w Warszawie:
   ```java
   static int isRightBank(double lat, double lon) {
       double riverLon;
       if      (lat < 52.160) riverLon = 21.195 + (lat - 52.100) / (52.160 - 52.100) * (21.148 - 21.195);
       else if (lat < 52.218) riverLon = 21.148 + (lat - 52.160) / (52.218 - 52.160) * (21.073 - 21.148);
       else if (lat < 52.226) riverLon = 21.073 + (lat - 52.218) / (52.226 - 52.218) * (21.049 - 21.073);
       else if (lat < 52.235) riverLon = 21.049 + (lat - 52.226) / (52.235 - 52.226) * (21.042 - 21.049);
       else if (lat < 52.240) riverLon = 21.042 + (lat - 52.235) / (52.240 - 52.235) * (21.036 - 21.042);
       else if (lat < 52.260) riverLon = 21.036 + (lat - 52.240) / (52.260 - 52.240) * (21.011 - 21.036);
       else if (lat < 52.283) riverLon = 21.011 + (lat - 52.260) / (52.283 - 52.260) * (20.996 - 21.011);
       else if (lat < 52.316) riverLon = 20.996 + (lat - 52.283) / (52.316 - 52.283) * (20.935 - 20.996);
       else                   riverLon = 20.935 + (lat - 52.316) / (52.360 - 52.316) * (20.895 - 20.935);
       return lon > riverLon ? 1 : 0;
   }
   ```

3. **Przypadki brzegowe**:
   - **Zakres środków transportu**: model był trenowany wyłącznie na danych GPS **tramwajów (`route_type = 0`) i autobusów (`route_type = 3`)**. Dla metra (`1`) i kolei/SKM (`2`) nie wywołuj modelu (zwróć `0` s).
   - **Przystanek początkowy (`stop_sequence == 0`)**: w treningu wykluczono postój na pętli (`stop_sequence > 0`), więc dla przystanku startowego kursu można zwrócić `0` s (albo użyć modelu z `avg_stop_spacing_km = Float.NaN`, `scheduled_speed_kmh = Float.NaN`).
   - **Brakujące wartości (`Float.NaN`)**: ONNX/XGBoost natywnie obsługuje `Float.NaN` (np. dla `scheduled_speed_kmh`, gdy `elapsed_min <= 0.5`). Nie zamieniaj `NaN` na `0.0`.
   - **Nieznana linia / przystanek / `service_code`**: słowniki TE automatycznie używają `global_prior`, a wszystkie cztery `srv_*` ustawiane są na `0.0`.

---

## 5. Retrenowanie i podmiana wag

Gdy na VPS zbierze się więcej czystych dni (`exact_trip_id`, docelowo >= 14 pełnych dni):

1. Pobierz nowe dane:
   ```powershell
   python ml/scripts/fetch_data.py --all --include-live-db
   ```
2. W [`ml_opoznienia.ipynb`](./ml_opoznienia.ipynb) przelicz brakujące dni do `data/processed/delays_YYYY-MM-DD.parquet`.
3. W komórce konfiguracyjnej (komórka 10) przełącz `EXACT_ONLY = True` (gdy masz już wystarczająco dużo czystych dni) i uruchom komórki 10–18.
4. Nowy plik nadpisze `ml/models/delay_model.onnx` (z automatycznie zaktualizowanymi słownikami `opti_meta`) — wystarczy go scommitować i podmienić w backendzie bez zmian w kodzie Javy.
