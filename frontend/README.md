# Opti-Transit Frontend

Funkcjonalny interfejs webowy (React 19 + TypeScript + Vite + Leaflet) zintegrowany ze wszystkimi endpointami backendu Opti-Transit:

- **Routing (`/api/v1/routes/plan`, `/api/v1/routes/health`)** — wyszukiwanie połączeń komunikacji miejskiej z filtrami środków transportu i parametrami silnika C++ Time-Dependent A*.
- **Shapes (`/api/v1/trips/{tripId}/shape`, `/api/v1/shapes/{shapeId}`)** — rysowanie geometrii tras kursów i przesiadek na mapie OpenStreetMap.
- **Stops (`/api/v1/stops`, `/search`, `/nearby`, `/{id}`, `/{id}/departures`)** — wyszukiwanie przystanków po nazwie, wokół punktu na mapie / GPS oraz tablica najbliższych odjazdów.
- **Vehicles (`/api/v1/vehicles`)** — podgląd pozycji GPS pojazdów na żywo z odświeżaniem co 15 s i filtrowaniem po linii oraz obszarze mapy.

## Uruchomienie lokalne (tryb deweloperski)

```bash
cd frontend
npm install
npm run dev
```

Domyślnie `vite.config.ts` przekierowuje zapytania `/api/*` bezpośrednio do serwera DEV (`http://158.69.178.165:8080`). Aby przełączyć proxy na lokalny backend Spring Boot:

```bash
VITE_DEV_PROXY_TARGET=http://localhost:8080 npm run dev
```

## Budowanie obrazu Docker

```bash
docker build -t opti-transit-frontend ./frontend
```

Kontener produkcyjny działa na `nginx:1.27-alpine` (port `80`), udostępnia healthcheck pod `/healthz` i przekierowuje `/api/*` bezpośrednio do kontenera `http://backend:8080` w sieci Dockerowej (`opti-network` / `opti_net`).
