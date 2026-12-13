import { useEffect, useRef, useState } from 'react';
import { searchStops } from '../api/endpoints';
import type { StopDto } from '../api/types';
import { formatStopLabel } from '../utils/format';

interface StopAutocompleteProps {
  label: string;
  value: string;
  placeholder?: string;
  onChange: (newValue: string) => void;
  onSelectStop?: (stop: StopDto) => void;
}

export function StopAutocomplete({
  label,
  value,
  placeholder,
  onChange,
  onSelectStop,
}: StopAutocompleteProps) {
  const [suggestions, setSuggestions] = useState<StopDto[]>([]);
  const [open, setOpen] = useState(false);
  const [loading, setLoading] = useState(false);
  const containerRef = useRef<HTMLDivElement | null>(null);
  const suppressNextFetchRef = useRef(false);

  useEffect(() => {
    const handleOutsideClick = (e: MouseEvent) => {
      if (containerRef.current && !containerRef.current.contains(e.target as Node)) {
        setOpen(false);
      }
    };
    document.addEventListener('mousedown', handleOutsideClick);
    return () => document.removeEventListener('mousedown', handleOutsideClick);
  }, []);

  useEffect(() => {
    if (suppressNextFetchRef.current) {
      suppressNextFetchRef.current = false;
      return;
    }

    const trimmed = value.trim();
    if (trimmed.length < 2) {
      setSuggestions([]);
      return;
    }

    const controller = new AbortController();
    const timer = window.setTimeout(async () => {
      setLoading(true);
      try {
        const results = await searchStops(trimmed, 10, controller.signal);
        setSuggestions(results);
      } catch {
        if (!controller.signal.aborted) {
          setSuggestions([]);
        }
      } finally {
        if (!controller.signal.aborted) {
          setLoading(false);
        }
      }
    }, 250);

    return () => {
      window.clearTimeout(timer);
      controller.abort();
    };
  }, [value]);

  const handlePickGroupName = (stop: StopDto) => {
    suppressNextFetchRef.current = true;
    onChange(stop.name);
    onSelectStop?.(stop);
    setOpen(false);
  };

  const handlePickExactStopId = (stop: StopDto) => {
    suppressNextFetchRef.current = true;
    onChange(stop.id);
    onSelectStop?.(stop);
    setOpen(false);
  };

  return (
    <div className="autocomplete-field" ref={containerRef}>
      <label className="field-label">{label}</label>
      <div className="autocomplete-input-wrap">
        <input
          type="text"
          value={value}
          placeholder={placeholder ?? 'Nazwa przystanku lub stop_id...'}
          onFocus={() => setOpen(true)}
          onChange={(e) => {
            onChange(e.target.value);
            setOpen(true);
          }}
        />
        {value && (
          <button
            type="button"
            className="clear-btn"
            title="Wyczysc"
            onClick={() => {
              onChange('');
              setSuggestions([]);
            }}
          >
            ×
          </button>
        )}
      </div>

      {open && (loading || suggestions.length > 0) && (
        <ul className="autocomplete-dropdown">
          {loading && <li className="autocomplete-hint">Szukanie przystankow...</li>}
          {!loading &&
            suggestions.map((stop) => (
              <li key={stop.id} className="autocomplete-item">
                <button
                  type="button"
                  className="autocomplete-main-btn"
                  onClick={() => handlePickGroupName(stop)}
                  title="Wybierz nazwe zespolu przystankowego"
                >
                  <strong>{formatStopLabel(stop)}</strong>
                  <span className="muted">
                    {stop.townName ? `${stop.townName} · ` : ''}ID: {stop.id}
                  </span>
                </button>
                <button
                  type="button"
                  className="btn-tiny"
                  onClick={() => handlePickExactStopId(stop)}
                  title="Uzyj dokladnego identyfikatora tego slupka (stop_id)"
                >
                  tylko ID
                </button>
              </li>
            ))}
        </ul>
      )}
    </div>
  );
}
