import type { ApiErrorPayload } from './types';

const RAW_BASE_URL = (import.meta.env?.VITE_API_BASE_URL as string | undefined) ?? '';
export const API_BASE_URL = RAW_BASE_URL.replace(/\/+$/, '');

export class ApiClientError extends Error {
  readonly status: number;
  readonly code?: string;
  readonly details?: Record<string, unknown> | null;

  constructor(message: string, status: number, code?: string, details?: Record<string, unknown> | null) {
    super(message);
    this.name = 'ApiClientError';
    this.status = status;
    this.code = code;
    this.details = details;
  }
}

export type QueryValue = string | number | boolean | undefined | null | Array<string | number>;

export function buildUrl(path: string, query?: Record<string, QueryValue>, baseUrl: string = API_BASE_URL): string {
  const normalizedPath = path.startsWith('/') ? path : `/${path}`;
  const params = new URLSearchParams();

  if (query) {
    for (const [key, value] of Object.entries(query)) {
      if (value === undefined || value === null || value === '') {
        continue;
      }
      if (Array.isArray(value)) {
        for (const item of value) {
          if (item !== '' && item !== undefined && item !== null) {
            params.append(key, String(item));
          }
        }
      } else {
        params.append(key, String(value));
      }
    }
  }

  const queryString = params.toString();
  return `${baseUrl}${normalizedPath}${queryString ? `?${queryString}` : ''}`;
}

export async function apiGet<T>(
  path: string,
  query?: Record<string, QueryValue>,
  signal?: AbortSignal
): Promise<T> {
  const url = buildUrl(path, query);
  const response = await fetch(url, {
    method: 'GET',
    headers: {
      Accept: 'application/json',
    },
    signal,
  });

  if (!response.ok) {
    let payload: ApiErrorPayload | null = null;
    try {
      payload = (await response.json()) as ApiErrorPayload;
    } catch {
      // brak ciala JSON (np. 502 z reverse proxy)
    }
    const msg =
      payload?.message ||
      payload?.error ||
      `Blad HTTP ${response.status} (${response.statusText || url})`;
    throw new ApiClientError(msg, response.status, payload?.code, payload?.details);
  }

  return (await response.json()) as T;
}
