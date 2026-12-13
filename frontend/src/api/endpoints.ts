import { apiGet } from './client';
import type {
  DepartureDto,
  NearbyStopDto,
  RoutePlanParams,
  RoutePlanResponse,
  RoutingEngineHealthResponse,
  ShapePointDto,
  StopDto,
  TripShapeResponse,
  VehiclePositionDto,
  VehicleQueryParams,
} from './types';

// --- Routing ---

export function fetchRoutingHealth(signal?: AbortSignal): Promise<RoutingEngineHealthResponse> {
  return apiGet<RoutingEngineHealthResponse>('/api/v1/routes/health', undefined, signal);
}

export function fetchRoutePlan(params: RoutePlanParams, signal?: AbortSignal): Promise<RoutePlanResponse> {
  return apiGet<RoutePlanResponse>(
    '/api/v1/routes/plan',
    {
      from: params.from,
      to: params.to,
      date: params.date,
      time: params.time,
      exclude: params.exclude,
      maxTransfers: params.maxTransfers,
      minTransferSec: params.minTransferSec,
      maxWalkSec: params.maxWalkSec,
      maxResults: params.maxResults,
      expandStopGroups: params.expandStopGroups,
    },
    signal
  );
}

// --- Shapes ---

export function fetchTripShape(tripId: string, signal?: AbortSignal): Promise<TripShapeResponse> {
  return apiGet<TripShapeResponse>(`/api/v1/trips/${encodeURIComponent(tripId)}/shape`, undefined, signal);
}

export function fetchShapePoints(shapeId: string, signal?: AbortSignal): Promise<ShapePointDto[]> {
  return apiGet<ShapePointDto[]>(`/api/v1/shapes/${encodeURIComponent(shapeId)}`, undefined, signal);
}

// --- Stops ---

export function searchStops(query: string, limit = 10, signal?: AbortSignal): Promise<StopDto[]> {
  return apiGet<StopDto[]>('/api/v1/stops/search', { query, limit }, signal);
}

export function fetchNearbyStops(
  lat: number,
  lon: number,
  radiusMeters = 600,
  limit = 15,
  signal?: AbortSignal
): Promise<NearbyStopDto[]> {
  return apiGet<NearbyStopDto[]>('/api/v1/stops/nearby', { lat, lon, radiusMeters, limit }, signal);
}

export function fetchStopById(id: string, signal?: AbortSignal): Promise<StopDto> {
  return apiGet<StopDto>(`/api/v1/stops/${encodeURIComponent(id)}`, undefined, signal);
}

export function fetchSampleStops(limit = 20, signal?: AbortSignal): Promise<StopDto[]> {
  return apiGet<StopDto[]>('/api/v1/stops', { limit }, signal);
}

export function fetchStopDepartures(
  id: string,
  options?: { date?: string; time?: string; limit?: number },
  signal?: AbortSignal
): Promise<DepartureDto[]> {
  return apiGet<DepartureDto[]>(
    `/api/v1/stops/${encodeURIComponent(id)}/departures`,
    {
      date: options?.date,
      time: options?.time,
      limit: options?.limit ?? 15,
    },
    signal
  );
}

// --- Vehicles ---

export function fetchLiveVehicles(
  params?: VehicleQueryParams,
  signal?: AbortSignal
): Promise<VehiclePositionDto[]> {
  return apiGet<VehiclePositionDto[]>(
    '/api/v1/vehicles',
    {
      routeId: params?.routeId,
      minLat: params?.minLat !== undefined ? Number(params.minLat.toFixed(5)) : undefined,
      maxLat: params?.maxLat !== undefined ? Number(params.maxLat.toFixed(5)) : undefined,
      minLon: params?.minLon !== undefined ? Number(params.minLon.toFixed(5)) : undefined,
      maxLon: params?.maxLon !== undefined ? Number(params.maxLon.toFixed(5)) : undefined,
      maxAgeMinutes: params?.maxAgeMinutes ?? 5,
      limit: params?.limit ?? 250,
    },
    signal
  );
}
