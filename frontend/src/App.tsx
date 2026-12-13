import { useCallback, useState } from 'react';
import type { MapBoundingBox, NearbyStopDto, StopDto, VehiclePositionDto } from './api/types';
import { HealthBanner } from './components/HealthBanner';
import { RoutePlannerTab } from './components/RoutePlannerTab';
import { StopsTab } from './components/StopsTab';
import {
  TransitMap,
  type MapPolylineSegment,
  type MapTransferPoint,
} from './components/TransitMap';
import { VehiclesTab } from './components/VehiclesTab';
import './App.css';

type ActiveTab = 'routes' | 'stops' | 'vehicles';

export function App() {
  const [activeTab, setActiveTab] = useState<ActiveTab>('routes');

  // Stan formularza trasy trzymany wyzej, zeby mozna bylo ustawiac Start/Cel z zakladki Przystanki
  const [fromStop, setFromStop] = useState<string>('Centrum');
  const [toStop, setToStop] = useState<string>('Dw. Wileński');

  // Warstwy mapy
  const [polylines, setPolylines] = useState<MapPolylineSegment[]>([]);
  const [transferPoints, setTransferPoints] = useState<MapTransferPoint[]>([]);
  const [stopsOnMap, setStopsOnMap] = useState<Array<StopDto | NearbyStopDto>>([]);
  const [selectedStopId, setSelectedStopId] = useState<string | null>(null);
  const [vehiclesEnabled, setVehiclesEnabled] = useState<boolean>(false);
  const [vehicles, setVehicles] = useState<VehiclePositionDto[]>([]);
  const [mapBounds, setMapBounds] = useState<MapBoundingBox | null>(null);
  const [clickedPoint, setClickedPoint] = useState<{ lat: number; lon: number } | null>(null);
  const [nearbyRequest, setNearbyRequest] = useState<{
    lat: number;
    lon: number;
    seq: number;
  } | null>(null);
  const [focusPoint, setFocusPoint] = useState<{
    lat: number;
    lon: number;
    zoom?: number;
    seq: number;
  } | null>(null);

  const handleRenderRoute = useCallback(
    (segments: MapPolylineSegment[], points: MapTransferPoint[]) => {
      setPolylines(segments);
      setTransferPoints(points);
    },
    []
  );

  const handleStopsLoaded = useCallback(
    (list: Array<StopDto | NearbyStopDto>, activeId?: string | null) => {
      setStopsOnMap(list);
      if (activeId !== undefined) {
        setSelectedStopId(activeId);
      }
    },
    []
  );

  const handleFocusMap = useCallback((lat: number, lon: number, zoom = 15) => {
    setFocusPoint((prev) => ({ lat, lon, zoom, seq: (prev?.seq ?? 0) + 1 }));
  }, []);

  const handleSelectStopFromMap = useCallback((stopId: string) => {
    setSelectedStopId(stopId);
    setActiveTab('stops');
  }, []);

  const handleUsePointAsNearby = useCallback((lat: number, lon: number) => {
    setActiveTab('stops');
    setNearbyRequest((prev) => ({ lat, lon, seq: (prev?.seq ?? 0) + 1 }));
  }, []);

  const handleUseStopInPlanner = useCallback((role: 'from' | 'to', stopValue: string) => {
    if (role === 'from') {
      setFromStop(stopValue);
    } else {
      setToStop(stopValue);
    }
    setActiveTab('routes');
  }, []);

  return (
    <div className="app-shell">
      <aside className="sidebar">
        <header className="sidebar-header">
          <div className="brand-row">
            <h1>Opti-Transit</h1>
            <button
              type="button"
              className="btn-tiny"
              onClick={() => {
                setPolylines([]);
                setTransferPoints([]);
                setClickedPoint(null);
              }}
              title="Wyczysc narysowana trase z mapy"
            >
              Wyczysc mape
            </button>
          </div>
          <HealthBanner />
          <nav className="tabs-nav">
            <button
              type="button"
              className={activeTab === 'routes' ? 'tab-btn active' : 'tab-btn'}
              onClick={() => setActiveTab('routes')}
            >
              Trasa
            </button>
            <button
              type="button"
              className={activeTab === 'stops' ? 'tab-btn active' : 'tab-btn'}
              onClick={() => setActiveTab('stops')}
            >
              Przystanki
            </button>
            <button
              type="button"
              className={activeTab === 'vehicles' ? 'tab-btn active' : 'tab-btn'}
              onClick={() => setActiveTab('vehicles')}
            >
              Pojazdy Live {vehiclesEnabled ? `(${vehicles.length})` : ''}
            </button>
          </nav>
        </header>

        <div className="sidebar-content">
          <div style={{ display: activeTab === 'routes' ? 'block' : 'none' }}>
            <RoutePlannerTab
              fromValue={fromStop}
              toValue={toStop}
              onChangeFrom={setFromStop}
              onChangeTo={setToStop}
              onRenderRouteOnMap={handleRenderRoute}
            />
          </div>

          <div style={{ display: activeTab === 'stops' ? 'block' : 'none' }}>
            <StopsTab
              externalSelectedStopId={selectedStopId}
              nearbyRequest={nearbyRequest}
              onStopsLoaded={handleStopsLoaded}
              onFocusMap={handleFocusMap}
              onRenderTripShape={handleRenderRoute}
              onUseStopInPlanner={handleUseStopInPlanner}
            />
          </div>

          <div style={{ display: activeTab === 'vehicles' ? 'block' : 'none' }}>
            <VehiclesTab
              mapBounds={mapBounds}
              enabled={vehiclesEnabled}
              onToggleEnabled={setVehiclesEnabled}
              onVehiclesLoaded={setVehicles}
              onFocusVehicle={(lat, lon) => handleFocusMap(lat, lon, 16)}
            />
          </div>
        </div>
      </aside>

      <main className="map-area">
        <TransitMap
          polylines={polylines}
          transferPoints={transferPoints}
          stops={stopsOnMap}
          selectedStopId={selectedStopId}
          vehicles={vehicles}
          focusPoint={focusPoint}
          clickedPoint={clickedPoint}
          onMapClick={(lat, lon) => setClickedPoint({ lat, lon })}
          onBoundsChange={setMapBounds}
          onSelectStop={handleSelectStopFromMap}
          onUsePointAsNearby={handleUsePointAsNearby}
        />
      </main>
    </div>
  );
}
