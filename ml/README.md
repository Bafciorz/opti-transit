# Opti-Transit — Moduł ML (predykcja opóźnień)

Moduł odpowiedzialny za pobieranie archiwalnych danych GPS i rozkładów GTFS z serwera VPS, ekstrakcję rzeczywistych opóźnień (`delay_sec`) oraz trenowanie modelu **XGBoost**.

> **Ważne:** katalog `ml/data/` oraz pliki `*.parquet` i `*.zip` są ignorowane w [`.gitignore`](./.gitignore) — **nie commitujemy danych do Gita**. Na nowym komputerze/laptopie dane odtwarzasz jedną komendą skryptu [`scripts/fetch_data.py`](./scripts/fetch_data.py).

---

## 1. Wymagania

- **Do pobierania danych (`fetch_data.py`)**: dowolny Python 3.10+ (bez zewnętrznych bibliotek) + systemowy klient `ssh` z dostępem do VPS.
- **Do notebooka i treningu**: środowisko Python/Conda z pakietami:
  ```bash
  pip install duckdb pyarrow pandas numpy xgboost scikit-learn matplotlib jupyter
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
├── ml_opoznienia.ipynb            # Eksploracja, ekstrakcja opóźnień i trening XGBoost
├── scripts/
│   └── fetch_data.py              # Pobieranie danych z VPS
└── data/                          # (ignorowane przez Git)
    ├── date=YYYY-MM-DD/
    │   └── hour=HH.parquet        # Surowe pingi GPS (co ~15 s, czas w UTC)
    ├── gtfs_static/
    │   └── warsaw_YYYY-MM-DD.zip  # Dzienne snapshoty rozkładu GTFS
    └── processed/
        ├── delays_YYYY-MM-DD.parquet   # Wyliczone opóźnienia przystankowe (delay_sec)
        ├── train_features.parquet      # Zbiór cech treningowych
        └── test_features.parquet       # Zbiór cech testowych
```
