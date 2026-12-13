// Typy 1:1 odpowiadajace DTO i odpowiedziom backendu Spring Boot (Swagger / OpenAPI v3)

export interface ApiErrorPayload {
  code?: string;
  status?: number;
  error?: string;
  message?: string;
  path?: string;
  timestamp?: string;
  details?: Record<string, unknown> | null;
}

export interface RoutingEngineHealthResponse {
  status: string;
  details?: string | null;
}

export interface StopDto {
  id: string;
  name: string;
  code?: string | null;
  platformCode?: string | null;
  latitude?: number | null;
  longitude?: number | null;
  townName?: string | null;
  wheelchairBoarding?: number | null;
}

export interface NearbyStopDto extends StopDto {
  distanceMeters?: number | null;
}

export interface DepartureDto {
  line: string;
  headsign?: string | null;
  routeType?: number | null;
  routeColor?: string | null;
  routeTextColor?: string | null;
  departureTime: string;
  minutesToDeparture?: number | null;
  wheelchairAccessible?: boolean | null;
  tripId?: string | null;
  stopId?: string | null;
}

export interface ShapePointDto {
  sequence: number;
  latitude: number;
  longitude: number;
  distTraveled?: number | null;
}

export interface TripShapeResponse {
  tripId: string;
  shapeId: string;
  routeId?: string | null;
  routeShortName?: string | null;
  routeColor?: string | null;
  routeTextColor?: string | null;
  headsign?: string | null;
  points: ShapePointDto[];
}

export interface LegAlternativeDto {
  route: string;
  departure: string;
  arrival: string;
}

export interface RouteLegDto {
  type: string; // np. "TRANSIT" lub "WALK"
  mode?: string | null; // np. "bus", "tram", "metro", "rail", "walk"
  routeShortName?: string | null;
  routeColor?: string | null;
  routeTextColor?: string | null;
  tripId?: string | null;
  headsign?: string | null;
  fromStopId?: string | null;
  fromStopName?: string | null;
  fromLatitude?: number | null;
  fromLongitude?: number | null;
  toStopId?: string | null;
  toStopName?: string | null;
  toLatitude?: number | null;
  toLongitude?: number | null;
  departure?: string | null;
  arrival?: string | null;
  durationSec?: number | null;
  stopsPassed?: number | null;
  totalAlternativesInWindow?: number | null;
  alternatives?: LegAlternativeDto[] | null;
}

export interface JourneyDto {
  tag?: string | null;
  departure: string;
  arrival: string;
  durationSec?: number | null;
  walkSec?: number | null;
  transfers?: number | null;
  legs: RouteLegDto[];
}

export interface RoutingStatsDto {
  nodesVisited?: number | null;
  relaxations?: number | null;
  searchTimeMs?: number | null;
  [key: string]: unknown;
}

export interface RoutePlanResponse {
  ok: boolean;
  errorMessage?: string | null;
  effectiveDate?: string | null;
  weekday?: string | null;
  matchedCalendarDate?: string | null;
  calendarFallbackUsed?: boolean;
  effectiveDeparture?: string | null;
  originLabel?: string | null;
  originStopCount?: number | null;
  destinationLabel?: string | null;
  destinationStopCount?: number | null;
  stats?: RoutingStatsDto | null;
  journeys: JourneyDto[];
}

export type TransportMode = 'tram' | 'metro' | 'rail' | 'bus';

export interface RoutePlanParams {
  from: string;
  to: string;
  date?: string;
  time?: string;
  exclude?: TransportMode[];
  maxTransfers?: number;
  minTransferSec?: number;
  maxWalkSec?: number;
  maxResults?: number;
  expandStopGroups?: boolean;
}

export interface VehiclePositionDto {
  vehicleId: string;
  routeId?: string | null;
  routeShortName?: string | null;
  routeType?: number | null;
  routeColor?: string | null;
  routeTextColor?: string | null;
  brigade?: string | null;
  latitude: number;
  longitude: number;
  vehicleLabel?: string | null;
  time?: string | null;
  fetchedAt?: string | null;
}

export interface VehicleQueryParams {
  routeId?: string;
  minLat?: number;
  maxLat?: number;
  minLon?: number;
  maxLon?: number;
  maxAgeMinutes?: number;
  limit?: number;
}

export interface MapBoundingBox {
  minLat: number;
  maxLat: number;
  minLon: number;
  maxLon: number;
}
