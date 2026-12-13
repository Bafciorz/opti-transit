import { useEffect, useState, type FormEvent } from 'react';
import { fetchRoutePlan, fetchTripShape } from '../api/endpoints';
import type { JourneyDto, RouteLegDto, RoutePlanResponse, TransportMode } from '../api/types';
import {
  currentWarsawDateInput,
  currentWarsawTimeInput,
  formatDuration,
  normalizeHexColor,
} from '../utils/format';
import { StopAutocomplete } from './StopAutocomplete';
import type { MapPolylineSegment, MapTransferPoint } from './TransitMap';

interface RoutePlannerTabProps {
  fromValue: string;
  toValue: string;
  onChangeFrom: (val: string) => void;
  onChangeTo: (val: string) => void;
  onRenderRouteOnMap: (polylines: MapPolylineSegment[], points: MapTransferPoint[]) => void;
}

const ALL_MODES: Array<{ value: TransportMode; label: string }> = [
  { value: 'bus', label: 'Autobus (bus)' },
  { value: 'tram', label: 'Tramwaj (tram)' },
  { value: 'metro', label: 'Metro (metro)' },
  { value: 'rail', label: 'Kolej / SKM (rail)' },
];

export function RoutePlannerTab({
  fromValue,
  toValue,
  onChangeFrom,
  onChangeTo,
  onRenderRouteOnMap,
}: RoutePlannerTabProps) {
  const [date, setDate] = useState<string>(currentWarsawDateInput);
  const [time, setTime] = useState<string>(currentWarsawTimeInput);
  const [excludedModes, setExcludedModes] = useState<TransportMode[]>([]);
  const [maxTransfers, setMaxTransfers] = useState<number>(3);
  const [minTransferSec, setMinTransferSec] = useState<number>(0);
  const [maxWalkSec, setMaxWalkSec] = useState<number>(1200);
  const [maxResults, setMaxResults] = useState<number>(4);
  const [expandStopGroups, setExpandStopGroups] = useState<boolean>(true);

  const [loading, setLoading] = useState<boolean>(false);
  const [shapeLoading, setShapeLoading] = useState<boolean>(false);
  const [error, setError] = useState<string | null>(null);
  const [planResult, setPlanResult] = useState<RoutePlanResponse | null>(null);
  const [selectedJourneyIdx, setSelectedJourneyIdx] = useState<number>(0);

  const toggleExcludeMode = (mode: TransportMode) => {
    setExcludedModes((prev) =>
      prev.includes(mode) ? prev.filter((m) => m !== mode) : [...prev, mode]
    );
  };

  // Po wyborze wariantu podrozy dociagamy ksztalty (shapes) z /api/v1/trips/{tripId}/shape
  useEffect(() => {
    if (!planResult || !planResult.journeys || planResult.journeys.length === 0) {
      return;
    }
    const journey = planResult.journeys[selectedJourneyIdx];
    if (!journey) {
      return;
    }

    let cancelled = false;
    const loadJourneyGeometry = async (j: JourneyDto) => {
      setShapeLoading(true);
      const segments: MapPolylineSegment[] = [];
      const points: MapTransferPoint[] = [];

      const legs = j.legs || [];
      await Promise.all(
        legs.map(async (leg: RouteLegDto, idx: number) => {
          const isWalk =
            (leg.type || '').toUpperCase() === 'WALK' ||
            (leg.mode || '').toLowerCase() === 'walk';
          const color = isWalk
            ? '#6b7280'
            : normalizeHexColor(leg.routeColor, leg.mode === 'tram' ? '#dc2626' : '#2563eb');
          const legLabel = isWalk
            ? `Pieszo: ${leg.fromStopName || ''} -> ${leg.toStopName || ''}`
            : `Linia ${leg.routeShortName || leg.mode || ''}: ${leg.fromStopName || ''} -> ${leg.toStopName || ''}`;

          if (!isWalk && leg.tripId) {
            try {
              const tripShape = await fetchTripShape(leg.tripId);
              if (tripShape.points && tripShape.points.length >= 2) {
                // Jesli znamy wspolrzedne przystanku poczatkowego i koncowego odcinka,
                // przycinamy shape kursu do odcinka miedzy najblizszymi punktami
                let pts = tripShape.points.map(
                  (p) => [p.latitude, p.longitude] as [number, number]
                );
                if (
                  typeof leg.fromLatitude === 'number' &&
                  typeof leg.fromLongitude === 'number' &&
                  typeof leg.toLatitude === 'number' &&
                  typeof leg.toLongitude === 'number'
                ) {
                  pts = slicePolylineBetweenStops(
                    pts,
                    [leg.fromLatitude, leg.fromLongitude],
                    [leg.toLatitude, leg.toLongitude]
                  );
                }
                segments.push({
                  id: `leg-${idx}-${leg.tripId}`,
                  positions: pts,
                  color: normalizeHexColor(tripShape.routeColor ?? leg.routeColor, color),
                  dashed: false,
                  label: legLabel,
                });
                return;
              }
            } catch {
              // Fallback do odcinka prostego miedzy przystankami jesli brak shape w bazie
            }
          }

          if (
            typeof leg.fromLatitude === 'number' &&
            typeof leg.fromLongitude === 'number' &&
            typeof leg.toLatitude === 'number' &&
            typeof leg.toLongitude === 'number'
          ) {
            segments.push({
              id: `leg-fallback-${idx}`,
              positions: [
                [leg.fromLatitude, leg.fromLongitude],
                [leg.toLatitude, leg.toLongitude],
              ],
              color,
              dashed: isWalk,
              label: legLabel,
            });
          }
        })
      );

      legs.forEach((leg, idx) => {
        if (typeof leg.fromLatitude === 'number' && typeof leg.fromLongitude === 'number') {
          points.push({
            lat: leg.fromLatitude,
            lon: leg.fromLongitude,
            label: `${idx === 0 ? 'Start' : 'Przesiadka'}: ${leg.fromStopName || leg.fromStopId || ''}`,
            kind: idx === 0 ? 'origin' : 'transfer',
          });
        }
        if (
          idx === legs.length - 1 &&
          typeof leg.toLatitude === 'number' &&
          typeof leg.toLongitude === 'number'
        ) {
          points.push({
            lat: leg.toLatitude,
            lon: leg.toLongitude,
            label: `Cel: ${leg.toStopName || leg.toStopId || ''}`,
            kind: 'destination',
          });
        }
      });

      if (!cancelled) {
        onRenderRouteOnMap(segments, points);
        setShapeLoading(false);
      }
    };

    void loadJourneyGeometry(journey);
    return () => {
      cancelled = true;
    };
  }, [planResult, selectedJourneyIdx, onRenderRouteOnMap]);

  const handleSubmit = async (e: FormEvent) => {
    e.preventDefault();
    const fromTrim = fromValue.trim();
    const toTrim = toValue.trim();
    if (!fromTrim || !toTrim) {
      setError('Podaj przystanek poczatkowy i docelowy.');
      return;
    }

    setLoading(true);
    setError(null);
    setPlanResult(null);

    try {
      const response = await fetchRoutePlan({
        from: fromTrim,
        to: toTrim,
        date: date || undefined,
        time: time || undefined,
        exclude: excludedModes.length > 0 ? excludedModes : undefined,
        maxTransfers,
        minTransferSec,
        maxWalkSec,
        maxResults,
        expandStopGroups,
      });

      setPlanResult(response);
      setSelectedJourneyIdx(0);
      if (!response.ok && response.errorMessage) {
        setError(response.errorMessage);
      } else if (!response.journeys || response.journeys.length === 0) {
        onRenderRouteOnMap([], []);
      }
    } catch (err) {
      onRenderRouteOnMap([], []);
      setError(err instanceof Error ? err.message : 'Blad podczas wyznaczania trasy');
    } finally {
      setLoading(false);
    }
  };

  const handleSwap = () => {
    const tmp = fromValue;
    onChangeFrom(toValue);
    onChangeTo(tmp);
  };

  return (
    <div className="tab-panel">
      <form onSubmit={(e) => void handleSubmit(e)} className="form-stack">
        <div className="quick-presets">
          <span className="muted">Przyklady:</span>
          <button
            type="button"
            className="btn-tiny"
            onClick={() => {
              onChangeFrom('Centrum');
              onChangeTo('Dw. Wileński');
            }}
          >
            Centrum → Dw. Wileński
          </button>
          <button
            type="button"
            className="btn-tiny"
            onClick={() => {
              onChangeFrom('Metro Politechnika');
              onChangeTo('Pl. Wilsona');
            }}
          >
            Politechnika → Pl. Wilsona
          </button>
        </div>

        <StopAutocomplete
          label="Skad (from)"
          value={fromValue}
          placeholder="np. Centrum lub 701301"
          onChange={onChangeFrom}
        />

        <div className="swap-row">
          <button type="button" className="btn-small" onClick={handleSwap}>
            ⇅ Zamien kierunek
          </button>
        </div>

        <StopAutocomplete
          label="Dokad (to)"
          value={toValue}
          placeholder="np. Dw. Wileński"
          onChange={onChangeTo}
        />

        <div className="row-2col">
          <div>
            <label className="field-label">Data</label>
            <input type="date" value={date} onChange={(e) => setDate(e.target.value)} />
          </div>
          <div>
            <label className="field-label">Godzina odjazdu</label>
            <div className="inline-group">
              <input type="time" value={time} onChange={(e) => setTime(e.target.value)} />
              <button
                type="button"
                className="btn-tiny"
                onClick={() => {
                  setDate(currentWarsawDateInput());
                  setTime(currentWarsawTimeInput());
                }}
              >
                Teraz
              </button>
            </div>
          </div>
        </div>

        <fieldset className="checkbox-fieldset">
          <legend>Wyklucz srodki transportu (exclude)</legend>
          <div className="checkbox-grid">
            {ALL_MODES.map((m) => (
              <label key={m.value} className="checkbox-label">
                <input
                  type="checkbox"
                  checked={excludedModes.includes(m.value)}
                  onChange={() => toggleExcludeMode(m.value)}
                />
                {m.label}
              </label>
            ))}
          </div>
        </fieldset>

        <details className="advanced-details">
          <summary>Parametry zaawansowane silnika C++</summary>
          <div className="advanced-grid">
            <div>
              <label className="field-label">Maks. przesiadek (0-10)</label>
              <input
                type="number"
                min={0}
                max={10}
                value={maxTransfers}
                onChange={(e) => setMaxTransfers(Number(e.target.value))}
              />
            </div>
            <div>
              <label className="field-label">Bufor przesiadki (sek)</label>
              <input
                type="number"
                min={0}
                max={3600}
                step={30}
                value={minTransferSec}
                onChange={(e) => setMinTransferSec(Number(e.target.value))}
              />
            </div>
            <div>
              <label className="field-label">Maks. spacer (sek)</label>
              <input
                type="number"
                min={0}
                max={7200}
                step={60}
                value={maxWalkSec}
                onChange={(e) => setMaxWalkSec(Number(e.target.value))}
              />
            </div>
            <div>
              <label className="field-label">Maks. wariantow (1-10)</label>
              <input
                type="number"
                min={1}
                max={10}
                value={maxResults}
                onChange={(e) => setMaxResults(Number(e.target.value))}
              />
            </div>
            <label className="checkbox-label full-span">
              <input
                type="checkbox"
                checked={expandStopGroups}
                onChange={(e) => setExpandStopGroups(e.target.checked)}
              />
              Rozszerz nazwe na caly zespol przystankowy (expandStopGroups)
            </label>
          </div>
        </details>

        <button type="submit" className="btn-primary" disabled={loading}>
          {loading ? 'Wyznaczanie trasy...' : 'Szukaj polaczenia'}
        </button>
      </form>

      {error && <div className="alert-error">{error}</div>}

      {planResult && (
        <div className="results-section">
          <div className="plan-meta">
            <div>
              <strong>{planResult.originLabel || fromValue}</strong> →{' '}
              <strong>{planResult.destinationLabel || toValue}</strong>
            </div>
            <div className="muted">
              Data rozkladu: {planResult.effectiveDate || date}
              {planResult.weekday ? ` (${planResult.weekday})` : ''}
              {planResult.effectiveDeparture ? ` · start od ${planResult.effectiveDeparture}` : ''}
            </div>
            {planResult.calendarFallbackUsed && (
              <div className="alert-warn">
                Uwaga: uzyto zastepczego dnia kalendarza GTFS ({planResult.matchedCalendarDate}).
              </div>
            )}
            {shapeLoading && <div className="muted">Dociaganie geometrii trasy na mape...</div>}
          </div>

          {planResult.journeys && planResult.journeys.length > 0 ? (
            <div className="journey-list">
              {planResult.journeys.map((j, idx) => {
                const isSelected = idx === selectedJourneyIdx;
                return (
                  <div
                    key={`${j.departure}-${j.arrival}-${idx}`}
                    className={`journey-card ${isSelected ? 'journey-selected' : ''}`}
                    onClick={() => setSelectedJourneyIdx(idx)}
                  >
                    <div className="journey-header">
                      <div>
                        <strong>
                          {j.departure} → {j.arrival}
                        </strong>{' '}
                        <span className="journey-duration">({formatDuration(j.durationSec)})</span>
                      </div>
                      {j.tag && <span className="tag-badge">{j.tag}</span>}
                    </div>
                    <div className="journey-sub muted">
                      Przesiadki: {j.transfers ?? 0} · Pieszo: {formatDuration(j.walkSec)}
                    </div>

                    <ol className="leg-list">
                      {(j.legs || []).map((leg, legIdx) => {
                        const isWalk =
                          (leg.type || '').toUpperCase() === 'WALK' ||
                          (leg.mode || '').toLowerCase() === 'walk';
                        const bg = isWalk
                          ? '#6b7280'
                          : normalizeHexColor(leg.routeColor, '#2563eb');
                        const fg = isWalk
                          ? '#ffffff'
                          : normalizeHexColor(leg.routeTextColor, '#ffffff');
                        return (
                          <li key={legIdx} className="leg-item">
                            <div className="leg-top">
                              <span
                                className="line-badge"
                                style={{ backgroundColor: bg, color: fg }}
                              >
                                {isWalk ? 'PIESZO' : leg.routeShortName || leg.mode || 'KURS'}
                              </span>
                              {leg.headsign && (
                                <span className="leg-headsign">→ {leg.headsign}</span>
                              )}
                              <span className="muted leg-time">
                                {formatDuration(leg.durationSec)}
                                {typeof leg.stopsPassed === 'number' && !isWalk
                                  ? ` (${leg.stopsPassed} przyst.)`
                                  : ''}
                              </span>
                            </div>
                            <div className="leg-stops">
                              <div>
                                {leg.departure ? <strong>{leg.departure}</strong> : null}{' '}
                                {leg.fromStopName || leg.fromStopId}
                              </div>
                              <div>
                                {leg.arrival ? <strong>{leg.arrival}</strong> : null}{' '}
                                {leg.toStopName || leg.toStopId}
                              </div>
                            </div>
                            {leg.alternatives && leg.alternatives.length > 0 && (
                              <div className="leg-alternatives muted">
                                Alternatywy:{' '}
                                {leg.alternatives
                                  .slice(0, 3)
                                  .map((a) => `${a.route} (${a.departure})`)
                                  .join(', ')}
                              </div>
                            )}
                          </li>
                        );
                      })}
                    </ol>
                  </div>
                );
              })}
            </div>
          ) : (
            <div className="muted">Brak znalezionych polaczen dla podanych kryteriow.</div>
          )}
        </div>
      )}
    </div>
  );
}

function distSq(a: [number, number], b: [number, number]): number {
  const dLat = a[0] - b[0];
  const dLon = a[1] - b[1];
  return dLat * dLat + dLon * dLon;
}

function slicePolylineBetweenStops(
  points: Array<[number, number]>,
  from: [number, number],
  to: [number, number]
): Array<[number, number]> {
  if (points.length < 2) {
    return points;
  }
  let startIdx = 0;
  let bestStart = Number.POSITIVE_INFINITY;
  for (let i = 0; i < points.length; i++) {
    const d = distSq(points[i], from);
    if (d < bestStart) {
      bestStart = d;
      startIdx = i;
    }
  }

  let endIdx = points.length - 1;
  let bestEnd = Number.POSITIVE_INFINITY;
  for (let i = startIdx; i < points.length; i++) {
    const d = distSq(points[i], to);
    if (d < bestEnd) {
      bestEnd = d;
      endIdx = i;
    }
  }

  if (endIdx <= startIdx) {
    return points;
  }
  return points.slice(startIdx, endIdx + 1);
}
