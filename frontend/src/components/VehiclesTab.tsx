import { useCallback, useEffect, useRef, useState } from 'react';
import { fetchLiveVehicles } from '../api/endpoints';
import type { MapBoundingBox, VehiclePositionDto } from '../api/types';
import { formatRelativeAge, normalizeHexColor } from '../utils/format';

interface VehiclesTabProps {
  mapBounds: MapBoundingBox | null;
  enabled: boolean;
  onToggleEnabled: (enabled: boolean) => void;
  onVehiclesLoaded: (vehicles: VehiclePositionDto[]) => void;
  onFocusVehicle: (lat: number, lon: number) => void;
}

export function VehiclesTab({
  mapBounds,
  enabled,
  onToggleEnabled,
  onVehiclesLoaded,
  onFocusVehicle,
}: VehiclesTabProps) {
  const [routeId, setRouteId] = useState<string>('');
  const [useMapBounds, setUseMapBounds] = useState<boolean>(true);
  const [maxAgeMinutes, setMaxAgeMinutes] = useState<number>(5);
  const [limit, setLimit] = useState<number>(250);
  const [autoRefresh, setAutoRefresh] = useState<boolean>(true);

  const [vehicles, setVehicles] = useState<VehiclePositionDto[]>([]);
  const [loading, setLoading] = useState<boolean>(false);
  const [lastUpdated, setLastUpdated] = useState<string | null>(null);
  const [error, setError] = useState<string | null>(null);

  const boundsRef = useRef<MapBoundingBox | null>(mapBounds);
  boundsRef.current = mapBounds;

  const loadVehicles = useCallback(async () => {
    setLoading(true);
    setError(null);
    try {
      const bbox = useMapBounds ? boundsRef.current : null;
      const data = await fetchLiveVehicles({
        routeId: routeId.trim() || undefined,
        minLat: bbox?.minLat,
        maxLat: bbox?.maxLat,
        minLon: bbox?.minLon,
        maxLon: bbox?.maxLon,
        maxAgeMinutes,
        limit,
      });
      setVehicles(data);
      onVehiclesLoaded(data);
      setLastUpdated(new Date().toLocaleTimeString('pl-PL'));
    } catch (err) {
      setError(err instanceof Error ? err.message : 'Blad pobierania pozycji pojazdow');
    } finally {
      setLoading(false);
    }
  }, [limit, maxAgeMinutes, onVehiclesLoaded, routeId, useMapBounds]);

  useEffect(() => {
    if (!enabled) {
      setVehicles([]);
      onVehiclesLoaded([]);
      return;
    }
    void loadVehicles();

    if (!autoRefresh) {
      return;
    }
    const timer = window.setInterval(() => {
      void loadVehicles();
    }, 15000);

    return () => window.clearInterval(timer);
  }, [enabled, autoRefresh, loadVehicles, onVehiclesLoaded]);

  return (
    <div className="tab-panel">
      <div className="form-stack">
        <label className="checkbox-label highlight-toggle">
          <input
            type="checkbox"
            checked={enabled}
            onChange={(e) => onToggleEnabled(e.target.checked)}
          />
          <strong>Pokaz pojazdy GPS na zywo na mapie</strong>
        </label>

        <div>
          <label className="field-label">Filtruj po linii (routeId, opcjonalnie)</label>
          <input
            type="text"
            value={routeId}
            placeholder="np. 17, 503, 180 (puste = wszystkie)"
            onChange={(e) => setRouteId(e.target.value)}
          />
        </div>

        <div className="row-2col">
          <div>
            <label className="field-label">Maks. wiek GPS (min)</label>
            <input
              type="number"
              min={1}
              max={60}
              value={maxAgeMinutes}
              onChange={(e) => setMaxAgeMinutes(Number(e.target.value))}
            />
          </div>
          <div>
            <label className="field-label">Limit pojazdow (1-1000)</label>
            <input
              type="number"
              min={1}
              max={1000}
              step={50}
              value={limit}
              onChange={(e) => setLimit(Number(e.target.value))}
            />
          </div>
        </div>

        <label className="checkbox-label">
          <input
            type="checkbox"
            checked={useMapBounds}
            onChange={(e) => setUseMapBounds(e.target.checked)}
          />
          Tylko w aktualnym obszarze widocznym na mapie (bounding box)
        </label>

        <label className="checkbox-label">
          <input
            type="checkbox"
            checked={autoRefresh}
            onChange={(e) => setAutoRefresh(e.target.checked)}
          />
          Automatyczne odswiezanie co 15 sekund
        </label>

        <button
          type="button"
          className="btn-primary"
          disabled={!enabled || loading}
          onClick={() => void loadVehicles()}
        >
          {loading ? 'Pobieranie pozycji...' : 'Odswiez pozycje teraz'}
        </button>
      </div>

      {error && <div className="alert-error">{error}</div>}

      {enabled && (
        <div className="results-section">
          <div className="muted" style={{ marginBottom: 8 }}>
            Aktywne pojazdy: <strong>{vehicles.length}</strong>
            {lastUpdated ? ` · ostatnie pobranie: ${lastUpdated}` : ''}
          </div>

          <ul className="vehicles-list">
            {vehicles.slice(0, 60).map((v) => {
              const bg = normalizeHexColor(v.routeColor, v.routeType === 0 ? '#dc2626' : '#7c3aed');
              const fg = normalizeHexColor(v.routeTextColor, '#ffffff');
              return (
                <li key={v.vehicleId} className="vehicle-list-item">
                  <button
                    type="button"
                    className="stop-select-btn"
                    onClick={() => onFocusVehicle(v.latitude, v.longitude)}
                  >
                    <span>
                      <span className="line-badge" style={{ backgroundColor: bg, color: fg }}>
                        {v.routeShortName || v.routeId || '?'}
                      </span>{' '}
                      {v.brigade ? `Bryg. ${v.brigade}` : ''}{' '}
                      <span className="muted">#{v.vehicleLabel || v.vehicleId}</span>
                    </span>
                    <span className="muted">{formatRelativeAge(v.time || v.fetchedAt)}</span>
                  </button>
                </li>
              );
            })}
          </ul>
        </div>
      )}
    </div>
  );
}
