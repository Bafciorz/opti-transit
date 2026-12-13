import { describe, expect, it } from 'vitest';
import { ApiClientError, buildUrl } from '../api/client';
import { formatDuration, formatRelativeAge, formatStopLabel, normalizeHexColor } from '../utils/format';

describe('buildUrl', () => {
  it('builds relative path without empty parameters', () => {
    const url = buildUrl(
      '/api/v1/routes/plan',
      {
        from: 'Centrum',
        to: 'Dw. Wilenski',
        date: '',
        time: undefined,
        maxTransfers: 3,
      },
      ''
    );
    expect(url).toBe('/api/v1/routes/plan?from=Centrum&to=Dw.+Wilenski&maxTransfers=3');
  });

  it('appends repeated parameters for arrays such as exclude', () => {
    const url = buildUrl(
      '/api/v1/routes/plan',
      {
        from: 'A',
        to: 'B',
        exclude: ['rail', 'tram'],
      },
      'http://158.69.178.165:8080'
    );
    expect(url).toBe('http://158.69.178.165:8080/api/v1/routes/plan?from=A&to=B&exclude=rail&exclude=tram');
  });
});

describe('ApiClientError', () => {
  it('preserves status code and backend error code', () => {
    const err = new ApiClientError('Stop not found', 404, 'STOP_NOT_FOUND', { stopId: '999' });
    expect(err.status).toBe(404);
    expect(err.code).toBe('STOP_NOT_FOUND');
    expect(err.details).toEqual({ stopId: '999' });
  });
});

describe('format helpers', () => {
  it('formats seconds into minutes and hours', () => {
    expect(formatDuration(420)).toBe('7 min');
    expect(formatDuration(3900)).toBe('1 h 5 min');
    expect(formatDuration(null)).toBe('—');
  });

  it('normalizes GTFS hex colors with or without leading hash', () => {
    expect(normalizeHexColor('FF0000')).toBe('#FF0000');
    expect(normalizeHexColor('#00aa55')).toBe('#00aa55');
    expect(normalizeHexColor('invalid', '#123456')).toBe('#123456');
  });

  it('formats stop label with platform/stop code', () => {
    expect(formatStopLabel({ name: 'Centrum', code: '01' })).toBe('Centrum 01');
    expect(formatStopLabel({ name: 'Metro Politechnika' })).toBe('Metro Politechnika');
  });

  it('formats relative GPS signal age', () => {
    const now = Date.parse('2026-12-13T17:00:30Z');
    expect(formatRelativeAge('2026-12-13T17:00:05Z', now)).toBe('25 s temu');
    expect(formatRelativeAge('2026-12-13T16:58:00Z', now)).toBe('2 min temu');
  });
});
