import { useEffect, useRef } from 'react';
import * as L from 'leaflet';
import 'leaflet/dist/leaflet.css';
import type { MapBoundingBox, NearbyStopDto, StopDto, VehiclePositionDto } from '../api/types';
import { formatRelativeAge, formatStopLabel, normalizeHexColor } from '../utils/format';

export interface MapPolylineSegment {
  id: string;
  positions: Array<[number, number]>;
  color: string;
  dashed?: boolean;
  label?: string;
}

export interface MapTransferPoint {
  lat: number;
  lon: number;
  label: string;
  kind: 'origin' | 'destination' | 'transfer';
}

interface TransitMapProps {
  polylines: MapPolylineSegment[];
  transferPoints: MapTransferPoint[];
  stops: Array<StopDto | NearbyStopDto>;
  selectedStopId?: string | null;
  vehicles: VehiclePositionDto[];
  focusPoint?: { lat: number; lon: number; zoom?: number; seq: number } | null;
  clickedPoint?: { lat: number; lon: number } | null;
  onMapClick: (lat: number, lon: number) => void;
  onBoundsChange: (bbox: MapBoundingBox) => void;
  onSelectStop: (stopId: string) => void;
  onUsePointAsNearby: (lat: number, lon: number) => void;
}

const WARSAW_CENTER: [number, number] = [52.2297, 21.0122];

function escapeHtml(text: string): string {
  return text
    .replace(/&/g, '&amp;')
    .replace(/</g, '&lt;')
    .replace(/>/g, '&gt;')
    .replace(/"/g, '&quot;');
}

export function TransitMap({
  polylines,
  transferPoints,
  stops,
  selectedStopId,
  vehicles,
  focusPoint,
  clickedPoint,
  onMapClick,
  onBoundsChange,
  onSelectStop,
  onUsePointAsNearby,
}: TransitMapProps) {
  const containerRef = useRef<HTMLDivElement | null>(null);
  const mapRef = useRef<L.Map | null>(null);
  const polylinesLayerRef = useRef<L.LayerGroup | null>(null);
  const stopsLayerRef = useRef<L.LayerGroup | null>(null);
  const vehiclesLayerRef = useRef<L.LayerGroup | null>(null);
  const clickLayerRef = useRef<L.LayerGroup | null>(null);

  const onMapClickRef = useRef(onMapClick);
  onMapClickRef.current = onMapClick;
  const onBoundsChangeRef = useRef(onBoundsChange);
  onBoundsChangeRef.current = onBoundsChange;
  const onSelectStopRef = useRef(onSelectStop);
  onSelectStopRef.current = onSelectStop;
  const onUsePointAsNearbyRef = useRef(onUsePointAsNearby);
  onUsePointAsNearbyRef.current = onUsePointAsNearby;

  // Inicjalizacja mapy Leaflet
  useEffect(() => {
    if (!containerRef.current || mapRef.current) {
      return;
    }

    const map = L.map(containerRef.current, {
      center: WARSAW_CENTER,
      zoom: 12,
    });

    L.tileLayer('https://{s}.tile.openstreetmap.org/{z}/{x}/{y}.png', {
      maxZoom: 19,
      attribution: '&copy; <a href="https://www.openstreetmap.org/copyright">OpenStreetMap</a>',
    }).addTo(map);

    polylinesLayerRef.current = L.layerGroup().addTo(map);
    stopsLayerRef.current = L.layerGroup().addTo(map);
    vehiclesLayerRef.current = L.layerGroup().addTo(map);
    clickLayerRef.current = L.layerGroup().addTo(map);

    const emitBounds = () => {
      const b = map.getBounds();
      onBoundsChangeRef.current({
        minLat: b.getSouth(),
        maxLat: b.getNorth(),
        minLon: b.getWest(),
        maxLon: b.getEast(),
      });
    };

    map.on('moveend', emitBounds);
    map.on('click', (e: L.LeafletMouseEvent) => {
      onMapClickRef.current(e.latlng.lat, e.latlng.lng);
    });

    emitBounds();
    mapRef.current = map;

    return () => {
      map.remove();
      mapRef.current = null;
    };
  }, []);

  // Rysowanie polilinii tras i punktow przesiadkowych
  useEffect(() => {
    const layer = polylinesLayerRef.current;
    const map = mapRef.current;
    if (!layer || !map) {
      return;
    }

    layer.clearLayers();
    const allLatLngs: L.LatLngExpression[] = [];

    for (const seg of polylines) {
      if (seg.positions.length < 2) {
        continue;
      }
      const line = L.polyline(seg.positions, {
        color: seg.color,
        weight: seg.dashed ? 4 : 6,
        opacity: 0.9,
        dashArray: seg.dashed ? '8, 8' : undefined,
      });
      if (seg.label) {
        line.bindPopup(escapeHtml(seg.label));
      }
      line.addTo(layer);
      for (const pt of seg.positions) {
        allLatLngs.push(pt);
      }
    }

    for (const tp of transferPoints) {
      const bg =
        tp.kind === 'origin' ? '#16a34a' : tp.kind === 'destination' ? '#dc2626' : '#1d4ed8';
      const marker = L.circleMarker([tp.lat, tp.lon], {
        radius: tp.kind === 'transfer' ? 6 : 8,
        color: '#ffffff',
        weight: 2,
        fillColor: bg,
        fillOpacity: 1,
      });
      marker.bindPopup(`<strong>${escapeHtml(tp.label)}</strong>`);
      marker.addTo(layer);
      allLatLngs.push([tp.lat, tp.lon]);
    }

    if (allLatLngs.length >= 2) {
      const bounds = L.latLngBounds(allLatLngs);
      map.fitBounds(bounds, { padding: [40, 40], maxZoom: 15 });
    }
  }, [polylines, transferPoints]);

  // Rysowanie przystankow z zakladki Przystanki
  useEffect(() => {
    const layer = stopsLayerRef.current;
    if (!layer) {
      return;
    }
    layer.clearLayers();

    for (const stop of stops) {
      if (stop.latitude === null || stop.latitude === undefined || stop.longitude === null || stop.longitude === undefined) {
        continue;
      }
      const isSelected = stop.id === selectedStopId;
      const distText =
        'distanceMeters' in stop && typeof stop.distanceMeters === 'number'
          ? ` (${Math.round(stop.distanceMeters)} m)`
          : '';

      const marker = L.circleMarker([stop.latitude, stop.longitude], {
        radius: isSelected ? 9 : 6,
        color: isSelected ? '#111827' : '#ffffff',
        weight: 2,
        fillColor: isSelected ? '#f59e0b' : '#0284c7',
        fillOpacity: 0.95,
      });

      const popupDiv = document.createElement('div');
      popupDiv.innerHTML = `
        <div><strong>${escapeHtml(formatStopLabel(stop))}</strong>${escapeHtml(distText)}</div>
        <div style="font-size:12px;color:#555;margin:2px 0 6px;">ID: ${escapeHtml(stop.id)}</div>
      `;
      const btn = document.createElement('button');
      btn.type = 'button';
      btn.className = 'map-popup-btn';
      btn.textContent = 'Pokaz odjazdy z tego przystanku';
      btn.onclick = () => onSelectStopRef.current(stop.id);
      popupDiv.appendChild(btn);

      marker.bindPopup(popupDiv);
      marker.addTo(layer);
    }
  }, [stops, selectedStopId]);

  // Rysowanie pojazdow GPS na zywo
  useEffect(() => {
    const layer = vehiclesLayerRef.current;
    if (!layer) {
      return;
    }
    layer.clearLayers();

    for (const v of vehicles) {
      if (typeof v.latitude !== 'number' || typeof v.longitude !== 'number') {
        continue;
      }
      const bg = normalizeHexColor(v.routeColor, v.routeType === 0 ? '#dc2626' : '#7c3aed');
      const fg = normalizeHexColor(v.routeTextColor, '#ffffff');
      const label = escapeHtml(v.routeShortName || v.routeId || '?');

      const icon = L.divIcon({
        className: 'vehicle-div-icon',
        html: `<span class="vehicle-pill" style="background:${bg};color:${fg}">${label}</span>`,
        iconSize: [34, 20],
        iconAnchor: [17, 10],
      });

      const marker = L.marker([v.latitude, v.longitude], { icon });
      marker.bindPopup(`
        <div>
          <strong>Linia ${label}</strong>
          ${v.brigade ? ` · Brygada ${escapeHtml(v.brigade)}` : ''}
          <div style="font-size:12px;color:#444;margin-top:4px;">
            Pojazd: ${escapeHtml(v.vehicleLabel || v.vehicleId)}<br/>
            Sygnal GPS: ${escapeHtml(formatRelativeAge(v.time || v.fetchedAt))}
          </div>
        </div>
      `);
      marker.addTo(layer);
    }
  }, [vehicles]);

  // Punkt klikniety na mapie
  useEffect(() => {
    const layer = clickLayerRef.current;
    if (!layer) {
      return;
    }
    layer.clearLayers();
    if (!clickedPoint) {
      return;
    }

    const marker = L.circleMarker([clickedPoint.lat, clickedPoint.lon], {
      radius: 6,
      color: '#111827',
      weight: 2,
      fillColor: '#facc15',
      fillOpacity: 0.9,
    });

    const popupDiv = document.createElement('div');
    popupDiv.innerHTML = `
      <div style="font-size:12px;margin-bottom:6px;">
        Wspolrzedne: <strong>${clickedPoint.lat.toFixed(5)}, ${clickedPoint.lon.toFixed(5)}</strong>
      </div>
    `;
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.className = 'map-popup-btn';
    btn.textContent = 'Szukaj przystankow w poblizu';
    btn.onclick = () => onUsePointAsNearbyRef.current(clickedPoint.lat, clickedPoint.lon);
    popupDiv.appendChild(btn);

    marker.bindPopup(popupDiv).addTo(layer).openPopup();
  }, [clickedPoint]);

  // Przesuniecie widoku mapy na zadany punkt
  useEffect(() => {
    if (!focusPoint || !mapRef.current) {
      return;
    }
    mapRef.current.setView([focusPoint.lat, focusPoint.lon], focusPoint.zoom ?? 15);
  }, [focusPoint]);

  return <div className="transit-map-container" ref={containerRef} />;
}
