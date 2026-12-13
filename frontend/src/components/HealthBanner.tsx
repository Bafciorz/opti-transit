import { useCallback, useEffect, useState } from 'react';
import { fetchRoutingHealth } from '../api/endpoints';
import type { RoutingEngineHealthResponse } from '../api/types';

export function HealthBanner() {
  const [health, setHealth] = useState<RoutingEngineHealthResponse | null>(null);
  const [error, setError] = useState<string | null>(null);
  const [loading, setLoading] = useState<boolean>(true);

  const checkHealth = useCallback(async () => {
    setLoading(true);
    setError(null);
    try {
      const res = await fetchRoutingHealth();
      setHealth(res);
    } catch (err) {
      setHealth(null);
      setError(err instanceof Error ? err.message : 'Brak polaczenia z API');
    } finally {
      setLoading(false);
    }
  }, []);

  useEffect(() => {
    void checkHealth();
  }, [checkHealth]);

  const isUp =
    !error &&
    health !== null &&
    ['ok', 'up', 'healthy', 'ready'].includes((health.status || '').toLowerCase());

  return (
    <div className={`health-banner ${loading ? 'health-loading' : isUp ? 'health-ok' : 'health-err'}`}>
      <div className="health-info">
        <span className="health-dot" />
        <strong>Routing Engine:</strong>{' '}
        {loading ? (
          <span>Sprawdzanie...</span>
        ) : error ? (
          <span title={error}>Niedostepny ({error})</span>
        ) : (
          <span title={health?.details ?? ''}>
            {health?.status ?? 'OK'}
            {health?.details ? ` — ${health.details}` : ''}
          </span>
        )}
      </div>
      <button type="button" className="btn-small" onClick={() => void checkHealth()} disabled={loading}>
        Odswiez
      </button>
    </div>
  );
}
