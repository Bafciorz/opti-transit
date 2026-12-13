export function formatDuration(seconds?: number | null): string {
  if (seconds === undefined || seconds === null || Number.isNaN(seconds)) {
    return '—';
  }
  const totalMin = Math.round(seconds / 60);
  if (totalMin < 60) {
    return `${totalMin} min`;
  }
  const hours = Math.floor(totalMin / 60);
  const mins = totalMin % 60;
  return mins > 0 ? `${hours} h ${mins} min` : `${hours} h`;
}

export function normalizeHexColor(color?: string | null, fallback = '#2563eb'): string {
  if (!color) {
    return fallback;
  }
  const trimmed = color.trim().replace(/^#/, '');
  if (/^[0-9a-fA-F]{6}$/.test(trimmed) || /^[0-9a-fA-F]{3}$/.test(trimmed)) {
    return `#${trimmed}`;
  }
  return fallback;
}

export function formatStopLabel(stop: { name: string; code?: string | null; platformCode?: string | null }): string {
  const suffix = stop.code || stop.platformCode;
  return suffix ? `${stop.name} ${suffix}` : stop.name;
}

export function formatRelativeAge(isoInstant?: string | null, nowMs: number = Date.now()): string {
  if (!isoInstant) {
    return 'brak danych';
  }
  const parsed = Date.parse(isoInstant);
  if (Number.isNaN(parsed)) {
    return isoInstant;
  }
  const diffSec = Math.max(0, Math.round((nowMs - parsed) / 1000));
  if (diffSec < 60) {
    return `${diffSec} s temu`;
  }
  const diffMin = Math.floor(diffSec / 60);
  return `${diffMin} min temu`;
}

export function currentWarsawDateInput(): string {
  const now = new Date();
  const year = now.getFullYear();
  const month = String(now.getMonth() + 1).padStart(2, '0');
  const day = String(now.getDate()).padStart(2, '0');
  return `${year}-${month}-${day}`;
}

export function currentWarsawTimeInput(): string {
  const now = new Date();
  const hours = String(now.getHours()).padStart(2, '0');
  const minutes = String(now.getMinutes()).padStart(2, '0');
  return `${hours}:${minutes}`;
}
