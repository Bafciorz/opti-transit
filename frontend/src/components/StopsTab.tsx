import { useCallback, useEffect, useState, type FormEvent } from 'react';
import {
  fetchNearbyStops,
  fetchSampleStops,
  fetchShapePoints,
  fetchStopById,
  fetchStopDepartures,
  fetchTripShape,
  searchStops,
} from '../api/endpoints';
import type { DepartureDto, NearbyStopDto, StopDto } from '../api/types';
import {
  currentWarsawDateInput,
  currentWarsawTimeInput,
  formatStopLabel,
  normalizeHexColor,
} from '../utils/format';
import type { MapPolylineSegment, MapTransferPoint } from './TransitMap';

interface StopsTabProps {
  externalSelectedStopId?: string | null;
  nearbyRequest?: { lat: number; lon: number; seq: number } | null;
  onStopsLoaded: (stops: Array<StopDto | NearbyStopDto>, selectedId?: string | null) => void;
  onFocusMap: (lat: number, lon: number, zoom?: number) => void;
  onRenderTripShape: (polylines: MapPolylineSegment[], points: MapTransferPoint[]) => void;
  onUseStopInPlanner: (role: 'from' | 'to', stopValue: string) => void;
}

export function StopsTab({
  externalSelectedStopId,
  nearbyRequest,
  onStopsLoaded,
  onFocusMap,
  onRenderTripShape,
  onUseStopInPlanner,
}: StopsTabProps) {
  const [query, setQuery] = useState<string>('');
  const [directStopId, setDirectStopId] = useState<string>('');
  const [radiusMeters, setRadiusMeters] = useState<number>(600);
  const [shapeIdInput, setShapeIdInput] = useState<string>('');

  const [stops, setStops] = useState<Array<StopDto | NearbyStopDto>>([]);
  const [selectedStop, setSelectedStop] = useState<StopDto | null>(null);
  const [departures, setDepartures] = useState<DepartureDto[]>([]);
  const [depDate, setDepDate] = useState<string>(currentWarsawDateInput);
  const [depTime, setDepTime] = useState<string>(currentWarsawTimeInput);

  const [loadingList, setLoadingList] = useState<boolean>(false);
  const [loadingDetails, setLoadingDetails] = useState<boolean>(false);
  const [error, setError] = useState<string | null>(null);

  const inspectStopById = useCallback(
    async (stopId: string, d?: string, t?: string) => {
      if (!stopId) {
        return;
      }
      setLoadingDetails(true);
      setError(null);
      try {
        const [stopInfo, deps] = await Promise.all([
          fetchStopById(stopId),
          fetchStopDepartures(stopId, {
            date: d ?? depDate,
            time: t ?? depTime,
            limit: 20,
          }),
        ]);
        setSelectedStop(stopInfo);
        setDepartures(deps);
        onStopsLoaded(stops, stopInfo.id);
        if (typeof stopInfo.latitude === 'number' && typeof stopInfo.longitude === 'number') {
          onFocusMap(stopInfo.latitude, stopInfo.longitude, 16);
        }
      } catch (err) {
        setError(err instanceof Error ? err.message : 'Nie udalo sie pobrac przystanku');
      } finally {
        setLoadingDetails(false);
      }
    },
    [depDate, depTime, onFocusMap, onStopsLoaded, stops]
  );

  // Obsluga klikniecia przystanku na mapie
  useEffect(() => {
    if (externalSelectedStopId && externalSelectedStopId !== selectedStop?.id) {
      void inspectStopById(externalSelectedStopId);
    }
  }, [externalSelectedStopId, inspectStopById, selectedStop?.id]);

  // Obsluga "Szukaj przystankow w poblizu kliknietego punktu na mapie"
  useEffect(() => {
    if (!nearbyRequest) {
      return;
    }
    const run = async () => {
      setLoadingList(true);
      setError(null);
      try {
        const list = await fetchNearbyStops(nearbyRequest.lat, nearbyRequest.lon, radiusMeters, 20);
        setStops(list);
        onStopsLoaded(list, selectedStop?.id ?? null);
        onFocusMap(nearbyRequest.lat, nearbyRequest.lon, 15);
      } catch (err) {
        setError(err instanceof Error ? err.message : 'Blad wyszukiwania pobliskich przystankow');
      } finally {
        setLoadingList(false);
      }
    };
    void run();
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [nearbyRequest?.seq]);

  const handleSearchByName = async (e: FormEvent) => {
    e.preventDefault();
    const trimmed = query.trim();
    setLoadingList(true);
    setError(null);
    try {
      const list = trimmed ? await searchStops(trimmed, 25) : await fetchSampleStops(25);
      setStops(list);
      onStopsLoaded(list, selectedStop?.id ?? null);
      const first = list.find((s) => typeof s.latitude === 'number' && typeof s.longitude === 'number');
      if (first && typeof first.latitude === 'number' && typeof first.longitude === 'number') {
        onFocusMap(first.latitude, first.longitude, 14);
      }
    } catch (err) {
      setError(err instanceof Error ? err.message : 'Blad pobierania listy przystankow');
    } finally {
      setLoadingList(false);
    }
  };

  const handleGeolocationNearby = () => {
    if (!navigator.geolocation) {
      setError('Przegladarka nie obsluguje geolokalizacji — kliknij dowolny punkt na mapie.');
      return;
    }
    setLoadingList(true);
    setError(null);
    navigator.geolocation.getCurrentPosition(
      async (pos) => {
        try {
          const list = await fetchNearbyStops(
            pos.coords.latitude,
            pos.coords.longitude,
            radiusMeters,
            20
          );
          setStops(list);
          onStopsLoaded(list, selectedStop?.id ?? null);
          onFocusMap(pos.coords.latitude, pos.coords.longitude, 15);
        } catch (err) {
          setError(err instanceof Error ? err.message : 'Blad pobierania przystankow w poblizu');
        } finally {
          setLoadingList(false);
        }
      },
      () => {
        setLoadingList(false);
        setError('Brak dostepu do GPS — kliknij dowolny punkt na mapie, aby wyszukac w poblizu.');
      }
    );
  };

  const handleDrawTrip = async (tripId: string, fallbackColor?: string | null) => {
    setError(null);
    try {
      const shape = await fetchTripShape(tripId);
      if (!shape.points || shape.points.length < 2) {
        setError(`Brak punktow geometrii dla kursu ${tripId}.`);
        return;
      }
      onRenderTripShape(
        [
          {
            id: `trip-${tripId}`,
            positions: shape.points.map((p) => [p.latitude, p.longitude]),
            color: normalizeHexColor(shape.routeColor ?? fallbackColor, '#2563eb'),
            label: `Kurs ${shape.routeShortName || ''} -> ${shape.headsign || ''} (${shape.shapeId})`,
          },
        ],
        []
      );
    } catch (err) {
      setError(err instanceof Error ? err.message : 'Nie udalo sie pobrac geometrii kursu');
    }
  };

  const handleDrawByShapeId = async (e: FormEvent) => {
    e.preventDefault();
    const id = shapeIdInput.trim();
    if (!id) {
      return;
    }
    setError(null);
    try {
      const pts = await fetchShapePoints(id);
      if (pts.length < 2) {
        setError(`Shape ${id} nie zawiera wystarczajacej liczby punktow.`);
        return;
      }
      onRenderTripShape(
        [
          {
            id: `shape-${id}`,
            positions: pts.map((p) => [p.latitude, p.longitude]),
            color: '#0d9488',
            label: `GTFS Shape: ${id}`,
          },
        ],
        []
      );
    } catch (err) {
      setError(err instanceof Error ? err.message : 'Nie znaleziono podanego shapeId');
    }
  };

  return (
    <div className="tab-panel">
      <form onSubmit={(e) => void handleSearchByName(e)} className="form-stack">
        <label className="field-label">Szukaj przystankow po nazwie (puste = probka z bazy)</label>
        <div className="inline-group">
          <input
            type="text"
            value={query}
            placeholder="np. Centrum, Rondo ONZ..."
            onChange={(e) => setQuery(e.target.value)}
          />
          <button type="submit" className="btn-primary" disabled={loadingList}>
            {loadingList ? '...' : 'Szukaj'}
          </button>
        </div>
      </form>

      <div className="row-2col" style={{ marginTop: 8 }}>
        <div>
          <label className="field-label">Promien /nearby (m)</label>
          <input
            type="number"
            min={100}
            max={5000}
            step={100}
            value={radiusMeters}
            onChange={(e) => setRadiusMeters(Number(e.target.value))}
          />
        </div>
        <div style={{ display: 'flex', alignItems: 'flex-end' }}>
          <button type="button" className="btn-small full-width" onClick={handleGeolocationNearby}>
            Blisko mojego GPS
          </button>
        </div>
      </div>
      <div className="muted" style={{ fontSize: 12, marginTop: 4 }}>
        Wskazowka: kliknij dowolne miejsce na mapie, aby wyszukac przystanki wokół tego punktu.
      </div>

      <details className="advanced-details" style={{ marginTop: 8 }}>
        <summary>Pobierz bezpośrednio po stop_id lub shape_id</summary>
        <div className="form-stack" style={{ marginTop: 8 }}>
          <div className="inline-group">
            <input
              type="text"
              value={directStopId}
              placeholder="GTFS stop_id (np. 700901)"
              onChange={(e) => setDirectStopId(e.target.value)}
            />
            <button
              type="button"
              className="btn-small"
              onClick={() => void inspectStopById(directStopId.trim())}
            >
              Pobierz przystanek
            </button>
          </div>
          <form onSubmit={(e) => void handleDrawByShapeId(e)} className="inline-group">
            <input
              type="text"
              value={shapeIdInput}
              placeholder="GTFS shapeId (np. SHP_18_0)"
              onChange={(e) => setShapeIdInput(e.target.value)}
            />
            <button type="submit" className="btn-small">
              Rysuj shape
            </button>
          </form>
        </div>
      </details>

      {error && <div className="alert-error">{error}</div>}

      {stops.length > 0 && (
        <div className="stops-list-box">
          <div className="section-title">Znalezione przystanki ({stops.length})</div>
          <ul className="stops-list">
            {stops.map((s) => (
              <li
                key={s.id}
                className={`stop-list-item ${selectedStop?.id === s.id ? 'stop-active' : ''}`}
              >
                <button
                  type="button"
                  className="stop-select-btn"
                  onClick={() => void inspectStopById(s.id)}
                >
                  <strong>{formatStopLabel(s)}</strong>
                  <span className="muted">
                    ID: {s.id}
                    {'distanceMeters' in s && typeof s.distanceMeters === 'number'
                      ? ` · ${Math.round(s.distanceMeters)} m`
                      : ''}
                  </span>
                </button>
              </li>
            ))}
          </ul>
        </div>
      )}

      {loadingDetails && <div className="muted" style={{ marginTop: 10 }}>Ladowanie odjazdow...</div>}

      {selectedStop && !loadingDetails && (
        <div className="stop-details-card">
          <div className="stop-details-header">
            <div>
              <strong>{formatStopLabel(selectedStop)}</strong>
              <div className="muted">
                ID: {selectedStop.id}
                {selectedStop.townName ? ` · ${selectedStop.townName}` : ''}
                {typeof selectedStop.latitude === 'number' && typeof selectedStop.longitude === 'number'
                  ? ` · (${selectedStop.latitude.toFixed(4)}, ${selectedStop.longitude.toFixed(4)})`
                  : ''}
              </div>
            </div>
          </div>

          <div className="inline-group" style={{ marginTop: 8 }}>
            <button
              type="button"
              className="btn-small"
              onClick={() => onUseStopInPlanner('from', selectedStop.name)}
            >
              Ustaw jako Skąd
            </button>
            <button
              type="button"
              className="btn-small"
              onClick={() => onUseStopInPlanner('to', selectedStop.name)}
            >
              Ustaw jako Dokąd
            </button>
          </div>

          <div className="departures-filter">
            <input type="date" value={depDate} onChange={(e) => setDepDate(e.target.value)} />
            <input type="time" value={depTime} onChange={(e) => setDepTime(e.target.value)} />
            <button
              type="button"
              className="btn-small"
              onClick={() => void inspectStopById(selectedStop.id, depDate, depTime)}
            >
              Odswiez
            </button>
          </div>

          <div className="section-title">Najblizsze odjazdy ({departures.length})</div>
          {departures.length === 0 ? (
            <div className="muted">Brak odjazdow o podanej porze.</div>
          ) : (
            <table className="departures-table">
              <thead>
                <tr>
                  <th>Linia</th>
                  <th>Kierunek</th>
                  <th>Odjazd</th>
                  <th>Trasa</th>
                </tr>
              </thead>
              <tbody>
                {departures.map((d, i) => {
                  const bg = normalizeHexColor(d.routeColor, '#1d4ed8');
                  const fg = normalizeHexColor(d.routeTextColor, '#ffffff');
                  return (
                    <tr key={`${d.tripId || d.line}-${d.departureTime}-${i}`}>
                      <td>
                        <span className="line-badge" style={{ backgroundColor: bg, color: fg }}>
                          {d.line}
                        </span>
                      </td>
                      <td>{d.headsign || '—'}</td>
                      <td>
                        <strong>{d.departureTime}</strong>
                        {typeof d.minutesToDeparture === 'number' && (
                          <div className="muted" style={{ fontSize: 11 }}>
                            {d.minutesToDeparture >= 0 ? `za ${d.minutesToDeparture} min` : ''}
                          </div>
                        )}
                      </td>
                      <td>
                        {d.tripId ? (
                          <button
                            type="button"
                            className="btn-tiny"
                            onClick={() => void handleDrawTrip(d.tripId!, d.routeColor)}
                            title={`tripId: ${d.tripId}`}
                          >
                            Mapa
                          </button>
                        ) : (
                          '—'
                        )}
                      </td>
                    </tr>
                  );
                })}
              </tbody>
            </table>
          )}
        </div>
      )}
    </div>
  );
}
