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

export interface DelayModelHealthResponse {
  status: 'UP' | 'DOWN' | 'DISABLED' | string;
  enabled: boolean;
  modelPath?: string | null;
  schemaVersion?: number | null;
  trainedAt?: string | null;
  objective?: string | null;
  exactOnly?: boolean | null;
  featureCount?: number | null;
  bestIteration?: number | null;
  globalPrior?: number | null;
  testMetrics?: Record<string, number> | null;
  details?: string | null;
}

export interface DelayPredictionResponse {
  tripId: string;
  stopId: string;
  stopSequence: number;
  serviceDate: string;
  routeId?: string | null;
  routeType: number;
  scheduledArrival?: string | null;
  scheduledDeparture?: string | null;
  predictedDelaySec: number;
  rawPredictedDelaySec: number;
  predictedArrival?: string | null;
  predictedDeparture?: string | null;
  supported: boolean;
  reason?: string | null;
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
  predictedDelaySec?: number | null;
  predictedDepartureTime?: string | null;
  predictedMinutesToDeparture?: number | null;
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
  predictedArrivalDelaySec?: number | null;
  predictedArrival?: string | null;
  tightTransferWarning?: boolean | null;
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
  predictedDepartureDelaySec?: number | null;
  predictedArrivalDelaySec?: number | null;
  predictedDeparture?: string | null;
  predictedArrival?: string | null;
  durationSec?: number | null;
  stopsPassed?: number | null;
  totalAlternativesInWindow?: number | null;
  alternatives?: LegAlternativeDto[] | null;
}

export interface JourneyDto {
  tag?: string | null;
  departure: string;
  arrival: string;
  predictedArrivalDelaySec?: number | null;
  predictedArrival?: string | null;
  tightTransferWarning?: boolean | null;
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
