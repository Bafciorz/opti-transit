#!/usr/bin/env python3
"""Download Parquet vehicle positions and GTFS static snapshots from the Opti-Transit VPS.

Uses Python standard library + system `ssh` only (no extra Python dependencies).
Files are streamed as a single tar archive over SSH directly into `ml/data/`
without leaving temporary files on the VPS.

Examples:
    # Check what dates and GTFS zips are available on the VPS
    python ml/scripts/fetch_data.py --list

    # Download all ML-ready days (days with a matching warsaw_YYYY-MM-DD.zip)
    python ml/scripts/fetch_data.py

    # Also include the last ~24-36h currently in PostgreSQL (read-only, --no-delete)
    python ml/scripts/fetch_data.py --include-live-db

    # Download specific dates only
    python ml/scripts/fetch_data.py --dates 2026-12-13 2026-12-14 --include-live-db

    # Download everything archived since a given date
    python ml/scripts/fetch_data.py --from-date 2026-12-12
"""

from __future__ import annotations

import argparse
import base64
import json
import os
import re
import subprocess
import sys
import tarfile
import zlib
from pathlib import Path
from typing import Any

if sys.platform == "win32":
    try:
        sys.stdout.reconfigure(encoding="utf-8")
        sys.stderr.reconfigure(encoding="utf-8")
    except Exception:
        pass

DEFAULT_HOST = os.environ.get("OPTI_SSH_HOST", "ubuntu@opti-transit.duckdns.org")
DEFAULT_CONTAINER = os.environ.get("OPTI_PIPELINE_CONTAINER", "opti-transit-dev-data-pipeline")
DEFAULT_REMOTE_ARCHIVE = "/app/data/archive"
DEFAULT_OUTPUT_DIR = Path(__file__).resolve().parent.parent / "data"

DATE_RE = re.compile(r"^\d{4}-\d{2}-\d{2}$")
CONTAINER_RE = re.compile(r"^[A-Za-z0-9_.-]+$")


def format_size(num_bytes: int) -> str:
    size = float(num_bytes)
    for unit in ("B", "KB", "MB", "GB"):
        if size < 1024.0 or unit == "GB":
            return f"{size:.1f} {unit}" if unit != "B" else f"{int(size)} B"
        size /= 1024.0
    return f"{size:.1f} GB"


def build_ssh_base(host: str, port: int | None, identity: str | None) -> list[str]:
    interactive = sys.stdin.isatty()
    cmd = [
        "ssh",
        "-o",
        "ConnectTimeout=10",
        "-o",
        "StrictHostKeyChecking=accept-new",
        "-o",
        f"BatchMode={'no' if interactive else 'yes'}",
    ]
    if port is not None:
        cmd.extend(["-p", str(port)])
    if identity:
        cmd.extend(["-i", identity])
    cmd.append(host)
    return cmd


def build_container_python_cmd(container: str, python_source: str) -> str:
    if not CONTAINER_RE.match(container):
        raise ValueError(f"Nieprawidłowa nazwa kontenera: {container!r}")
    compressed = zlib.compress(python_source.encode("utf-8"), level=9)
    encoded = base64.b64encode(compressed).decode("ascii")
    return (
        f'docker exec {container} python -c '
        f'"exec(__import__(\'zlib\').decompress(__import__(\'base64\').b64decode(\'{encoded}\')))"'
    )


def fetch_remote_inventory(
    ssh_base: list[str],
    container: str,
    remote_archive: str,
    check_live_db: bool = False,
) -> dict[str, Any]:
    remote_script = f"""
import json
from datetime import timedelta
from pathlib import Path

root = Path({remote_archive!r})
parquet = {{}}
gtfs_static = {{}}
live_db_dates = []

if root.exists():
    for entry in sorted(root.iterdir()):
        if entry.is_dir() and entry.name.startswith("date="):
            d = entry.name[5:]
            files = {{
                f.name: f.stat().st_size
                for f in sorted(entry.glob("*.parquet"))
                if f.is_file()
            }}
            if files:
                parquet[d] = files

    gtfs_dir = root / "gtfs_static"
    if gtfs_dir.exists():
        for f in sorted(gtfs_dir.glob("warsaw_*.zip")):
            if f.is_file():
                gtfs_static[f.name] = f.stat().st_size

if {check_live_db!r}:
    from db import get_connection
    with get_connection() as conn:
        with conn.cursor() as cur:
            cur.execute(
                "SELECT (MIN(time) AT TIME ZONE 'Europe/Warsaw')::date, "
                "(MAX(time) AT TIME ZONE 'Europe/Warsaw')::date "
                "FROM vehicle_positions"
            )
            row = cur.fetchone()
            if row and row[0] and row[1]:
                cur_d, end_d = row[0], row[1]
                while cur_d <= end_d:
                    live_db_dates.append(cur_d.isoformat())
                    cur_d += timedelta(days=1)

print(json.dumps({{
    "parquet": parquet,
    "gtfs_static": gtfs_static,
    "live_db_dates": live_db_dates,
}}))
"""
    cmd = ssh_base + [build_container_python_cmd(container, remote_script)]
    proc = subprocess.run(cmd, stdout=subprocess.PIPE, check=False)
    if proc.returncode != 0:
        hint = ""
        if not sys.stdin.isatty():
            hint = (
                "\nPodpowiedź: uruchomiłeś skrypt bez interaktywnego terminala (np. przycisk Run w PyCharmie). "
                "Jeśli SSH wymaga hasła/klucza, odpal go w zakładce Terminal lub podaj klucz przez -i."
            )
        raise RuntimeError(
            f"Nie udało się połączyć z VPS lub odczytać archiwum (kod wyjścia: {proc.returncode}).{hint}"
        )
    raw = proc.stdout.decode("utf-8", errors="replace").strip()
    if not raw:
        raise RuntimeError("VPS zwrócił pustą odpowiedź przy listowaniu archiwum.")
    return json.loads(raw)


def gtfs_date_from_filename(name: str) -> str | None:
    m = re.match(r"^warsaw_(\d{4}-\d{2}-\d{2})\.zip$", name)
    return m.group(1) if m else None


def local_file_size(output_dir: Path, relpath: str) -> int | None:
    local_path = output_dir.joinpath(*relpath.split("/"))
    return local_path.stat().st_size if local_path.is_file() else None


def local_file_matches(output_dir: Path, relpath: str, remote_size: int) -> bool:
    return local_file_size(output_dir, relpath) == remote_size


def print_inventory(inventory: dict[str, Any], output_dir: Path) -> None:
    parquet: dict[str, dict[str, int]] = inventory.get("parquet", {})
    gtfs_static: dict[str, int] = inventory.get("gtfs_static", {})
    live_dates = set(inventory.get("live_db_dates", []))
    gtfs_dates = {
        d: name
        for name in gtfs_static
        if (d := gtfs_date_from_filename(name)) is not None
    }
    all_dates = sorted(set(parquet.keys()) | set(gtfs_dates.keys()) | live_dates)

    print(f"Archiwum na VPS (lokalny cel: {output_dir})\n")
    print(f"{'DATA':<12} {'PARQUET':<14} {'ROZMIAR':>10} {'GTFS ZIP':>11} {'LOKALNIE':>14}")
    print("-" * 67)

    total_parquet_bytes = 0
    for d in all_dates:
        files = parquet.get(d, {})
        day_bytes = sum(files.values())
        total_parquet_bytes += day_bytes

        if files and d in live_dates:
            pq_col = f"{len(files)} + live DB"
        elif files:
            pq_col = f"{len(files)} plików"
        elif d in live_dates:
            pq_col = "tylko live DB"
        else:
            pq_col = "-"
        size_col = format_size(day_bytes) if files else "-"

        zip_name = gtfs_dates.get(d)
        zip_col = format_size(gtfs_static[zip_name]) if zip_name else "-"

        local_pq = sum(
            1 for fname, sz in files.items()
            if local_file_matches(output_dir, f"date={d}/{fname}", sz)
        )
        local_zip = bool(
            zip_name and local_file_matches(output_dir, f"gtfs_static/{zip_name}", gtfs_static[zip_name])
        )
        if files and local_pq == len(files) and (not zip_name or local_zip) and d not in live_dates:
            loc_col = "OK"
        elif local_pq > 0 or local_zip:
            loc_col = f"częściowo ({local_pq}/{len(files)})"
        else:
            loc_col = "brak"

        print(f"{d:<12} {pq_col:<14} {size_col:>10} {zip_col:>11} {loc_col:>14}")

    total_zip_bytes = sum(gtfs_static.values())
    print("-" * 67)
    print(
        f"Razem: {len(parquet)} dni Parquet ({format_size(total_parquet_bytes)}), "
        f"{len(gtfs_static)} snapshotów GTFS ({format_size(total_zip_bytes)})."
    )


def resolve_target_dates(args: argparse.Namespace, inventory: dict[str, Any]) -> list[str]:
    parquet_dates = set(inventory.get("parquet", {}).keys())
    gtfs_dates = {
        d
        for name in inventory.get("gtfs_static", {})
        if (d := gtfs_date_from_filename(name)) is not None
    }
    live_dates = set(inventory.get("live_db_dates", []))
    all_dates = sorted(parquet_dates | gtfs_dates | live_dates)

    if args.dates:
        for d in args.dates:
            if not DATE_RE.match(d):
                raise ValueError(f"Nieprawidłowy format daty (wymagany YYYY-MM-DD): {d}")
        return sorted(set(args.dates))

    if args.all:
        return all_dates

    if args.from_date:
        if not DATE_RE.match(args.from_date):
            raise ValueError(f"Nieprawidłowy format --from-date (wymagany YYYY-MM-DD): {args.from_date}")
        return [d for d in all_dates if d >= args.from_date]

    # Default: only ML-ready days that have a matching daily GTFS zip snapshot
    if gtfs_dates:
        return sorted(gtfs_dates)

    # Fallback if no GTFS snapshots exist yet: take the latest available day
    return all_dates[-1:] if all_dates else []


def safe_target_path(output_dir: Path, member_name: str) -> Path:
    parts = [p for p in member_name.replace("\\", "/").split("/") if p not in ("", ".")]
    if not parts or any(p == ".." for p in parts) or member_name.startswith(("/", "\\")):
        raise ValueError(f"Niebezpieczna ścieżka w archiwum tar: {member_name!r}")
    target = (output_dir / Path(*parts)).resolve()
    root = output_dir.resolve()
    if root not in target.parents and target != root:
        raise ValueError(f"Ścieżka wychodzi poza katalog docelowy: {member_name!r}")
    return target


def collect_local_parquet_sizes(output_dir: Path, dates: list[str]) -> dict[str, int]:
    sizes: dict[str, int] = {}
    for d in dates:
        day_dir = output_dir / f"date={d}"
        if day_dir.is_dir():
            for f in day_dir.glob("*.parquet"):
                if f.is_file():
                    sizes[f"date={d}/{f.name}"] = f.stat().st_size
    return sizes


def stream_and_extract(
    ssh_base: list[str],
    container: str,
    remote_archive: str,
    output_dir: Path,
    archive_relpaths: list[str],
    live_db_dates: list[str],
    local_live_sizes: dict[str, int],
) -> tuple[int, int]:
    """Stream selected files from the container as a single tar archive and extract atomically."""
    payload = {
        "remote_archive": remote_archive,
        "archive_relpaths": archive_relpaths,
        "live_db_dates": live_db_dates,
        "local_live_sizes": local_live_sizes,
    }
    payload_json = json.dumps(payload)

    remote_script = f"""
import json, shutil, subprocess, sys, tarfile, tempfile
from pathlib import Path

cfg = json.loads({payload_json!r})
archive_root = Path(cfg["remote_archive"])
archive_relpaths = list(cfg["archive_relpaths"])
live_db_dates = list(cfg["live_db_dates"])
local_live_sizes = dict(cfg["local_live_sizes"])

tmp_dir = None
try:
    files_to_send = {{}}

    for rel in archive_relpaths:
        p = archive_root / rel
        if p.is_file():
            files_to_send[rel] = p

    if live_db_dates:
        tmp_dir = Path(tempfile.mkdtemp(prefix="ml_fetch_"))
        # Pre-seed existing archived hours for live dates so archiver.py merges & deduplicates overlaps
        for d in live_db_dates:
            src_day = archive_root / f"date={{d}}"
            if src_day.is_dir():
                shutil.copytree(src_day, tmp_dir / f"date={{d}}", dirs_exist_ok=True)

        print("[VPS] Eksportuję bieżące wiersze z PostgreSQL (--no-delete)...", file=sys.stderr, flush=True)
        subprocess.run(
            [
                sys.executable,
                "archiver.py",
                "archive",
                "--older-than-hours",
                "0",
                "--no-delete",
                "--archive-dir",
                str(tmp_dir),
            ],
            stdout=sys.stderr,
            check=True,
        )

        for d in live_db_dates:
            day_dir = tmp_dir / f"date={{d}}"
            if day_dir.is_dir():
                for f in sorted(day_dir.glob("*.parquet")):
                    if f.is_file():
                        rel = f"date={{d}}/{{f.name}}"
                        if local_live_sizes.get(rel) != f.stat().st_size:
                            files_to_send[rel] = f

    with tarfile.open(fileobj=sys.stdout.buffer, mode="w|") as tar:
        for rel in sorted(files_to_send.keys()):
            tar.add(files_to_send[rel], arcname=rel, recursive=False)
    sys.stdout.buffer.flush()
finally:
    if tmp_dir and tmp_dir.exists():
        shutil.rmtree(tmp_dir, ignore_errors=True)
"""

    output_dir.mkdir(parents=True, exist_ok=True)
    cmd = ssh_base + [build_container_python_cmd(container, remote_script)]
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE)
    assert proc.stdout is not None

    extracted_count = 0
    extracted_bytes = 0
    tar_error: Exception | None = None

    try:
        with tarfile.open(fileobj=proc.stdout, mode="r|") as tar:
            for member in tar:
                if not member.isfile():
                    continue
                target = safe_target_path(output_dir, member.name)
                target.parent.mkdir(parents=True, exist_ok=True)
                tmp_target = target.with_name(target.name + ".part")

                src = tar.extractfile(member)
                if src is None:
                    continue

                written = 0
                with open(tmp_target, "wb") as dst:
                    while True:
                        chunk = src.read(1024 * 1024)
                        if not chunk:
                            break
                        dst.write(chunk)
                        written += len(chunk)

                os.replace(tmp_target, target)
                extracted_count += 1
                extracted_bytes += written
                print(f"  [{extracted_count}] {member.name} ({format_size(written)})")
    except tarfile.TarError as exc:
        tar_error = exc
    finally:
        proc.stdout.close()
        ret = proc.wait()

    if ret != 0:
        raise RuntimeError(f"Strumieniowanie danych z VPS zakończyło się błędem (kod wyjścia: {ret}).")
    if tar_error is not None:
        raise RuntimeError(f"Błąd odczytu strumienia tar z VPS: {tar_error}") from tar_error

    return extracted_count, extracted_bytes


def parse_args(argv: list[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Pobiera archiwum Parquet i snapshoty GTFS (warsaw_YYYY-MM-DD.zip) z VPS do ml/data/."
    )
    parser.add_argument(
        "--host",
        default=DEFAULT_HOST,
        help=f"Host SSH w formacie user@adres (domyślnie: {DEFAULT_HOST} lub env OPTI_SSH_HOST)",
    )
    parser.add_argument("-p", "--port", type=int, default=None, help="Opcjonalny port SSH")
    parser.add_argument("-i", "--identity", default=None, help="Opcjonalna ścieżka do klucza prywatnego SSH")
    parser.add_argument(
        "--container",
        default=DEFAULT_CONTAINER,
        help=f"Nazwa kontenera data-pipeline na VPS (domyślnie: {DEFAULT_CONTAINER})",
    )
    parser.add_argument(
        "-o",
        "--output-dir",
        type=Path,
        default=DEFAULT_OUTPUT_DIR,
        help=f"Lokalny katalog docelowy (domyślnie: {DEFAULT_OUTPUT_DIR})",
    )
    parser.add_argument(
        "--list",
        action="store_true",
        help="Tylko wypisz dostępne daty i snapshoty GTFS na VPS",
    )
    parser.add_argument(
        "--dates",
        nargs="+",
        metavar="YYYY-MM-DD",
        help="Konkretne daty do pobrania (np. --dates 2026-12-13 2026-12-14)",
    )
    parser.add_argument(
        "--from-date",
        metavar="YYYY-MM-DD",
        help="Pobierz wszystkie dostępne dni od wskazanej daty włącznie",
    )
    parser.add_argument(
        "--all",
        action="store_true",
        help="Pobierz wszystkie dni z archiwum (również starsze bez GTFS zip)",
    )
    parser.add_argument(
        "--include-live-db",
        action="store_true",
        help="Dorzuć bieżące wiersze (<24h) z PostgreSQL na VPS (read-only, bez kasowania z bazy)",
    )
    parser.add_argument("--no-gtfs", action="store_true", help="Pomiń pobieranie plików warsaw_*.zip")
    parser.add_argument("--gtfs-only", action="store_true", help="Pobierz tylko pliki warsaw_*.zip")
    parser.add_argument(
        "--force",
        action="store_true",
        help="Pobierz ponownie nawet jeśli plik już istnieje lokalnie w tym samym rozmiarze",
    )
    parser.add_argument(
        "--dry-run",
        action="store_true",
        help="Pokaż co zostałoby pobrane bez transferu plików",
    )
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv if argv is not None else sys.argv[1:])

    if args.no_gtfs and args.gtfs_only:
        print("Błąd: nie można użyć jednocześnie --no-gtfs i --gtfs-only.", file=sys.stderr)
        return 2

    ssh_base = build_ssh_base(args.host, args.port, args.identity)
    print(f"Sprawdzam archiwum na {args.host} ({args.container})...")
    inventory = fetch_remote_inventory(
        ssh_base,
        args.container,
        DEFAULT_REMOTE_ARCHIVE,
        check_live_db=(args.list or args.include_live_db),
    )

    if args.list:
        print_inventory(inventory, args.output_dir)
        return 0

    target_dates = resolve_target_dates(args, inventory)
    if not target_dates:
        print("Brak dat spełniających kryteria do pobrania.")
        return 0

    parquet_inv: dict[str, dict[str, int]] = inventory.get("parquet", {})
    gtfs_inv: dict[str, int] = inventory.get("gtfs_static", {})
    remote_live_dates = set(inventory.get("live_db_dates", []))

    live_db_dates = (
        [d for d in target_dates if d in remote_live_dates]
        if (args.include_live_db and not args.gtfs_only)
        else []
    )
    live_db_date_set = set(live_db_dates)

    archive_relpaths: list[str] = []
    skipped_count = 0
    estimated_bytes = 0
    missing_parquet_dates: list[str] = []

    for d in target_dates:
        if not args.gtfs_only and d not in live_db_date_set:
            day_files = parquet_inv.get(d, {})
            if not day_files:
                missing_parquet_dates.append(d)
            else:
                for fname, size in sorted(day_files.items()):
                    rel = f"date={d}/{fname}"
                    if not args.force and local_file_matches(args.output_dir, rel, size):
                        skipped_count += 1
                    else:
                        archive_relpaths.append(rel)
                        estimated_bytes += size

        if not args.no_gtfs:
            zip_name = f"warsaw_{d}.zip"
            if zip_name in gtfs_inv:
                rel = f"gtfs_static/{zip_name}"
                size = gtfs_inv[zip_name]
                if not args.force and local_file_matches(args.output_dir, rel, size):
                    skipped_count += 1
                else:
                    archive_relpaths.append(rel)
                    estimated_bytes += size

    print(f"Wybrane daty: {', '.join(target_dates)}")
    if skipped_count:
        print(f"Pominięto {skipped_count} niezmienionych plików obecnych już lokalnie.")

    if missing_parquet_dates and not args.include_live_db and not args.gtfs_only:
        print(
            f"Uwaga: {', '.join(missing_parquet_dates)} nie mają jeszcze plików w archiwum Parquet "
            "(świeże dane <24h są w PostgreSQL — dodaj --include-live-db, żeby pobrać je od razu)."
        )

    if not archive_relpaths and not live_db_dates:
        print("Wszystkie wybrane pliki są już aktualne lokalnie.")
        return 0

    if args.dry_run:
        print("\n[DRY RUN] Pliki z archiwum do pobrania:")
        for rel in archive_relpaths:
            print(f"  - {rel}")
        if live_db_dates:
            print(f"[DRY RUN] Dodatkowo eksport live z PostgreSQL dla dat: {', '.join(live_db_dates)}")
        print(f"Szacowany rozmiar z archiwum: {format_size(estimated_bytes)}")
        return 0

    print(
        f"Pobieram do {args.output_dir} "
        f"(z archiwum: {len(archive_relpaths)} plików / {format_size(estimated_bytes)}"
        + (f", + live PostgreSQL dla {', '.join(live_db_dates)}" if live_db_dates else "")
        + ")..."
    )

    local_live_sizes = (
        {} if args.force else collect_local_parquet_sizes(args.output_dir, live_db_dates)
    )

    count, total_bytes = stream_and_extract(
        ssh_base=ssh_base,
        container=args.container,
        remote_archive=DEFAULT_REMOTE_ARCHIVE,
        output_dir=args.output_dir,
        archive_relpaths=archive_relpaths,
        live_db_dates=live_db_dates,
        local_live_sizes=local_live_sizes,
    )

    if count == 0:
        print("\nWszystkie pliki (łącznie z live PostgreSQL) są już aktualne lokalnie.")
    else:
        print(f"\nGotowe! Zapisano {count} plików ({format_size(total_bytes)}) w {args.output_dir}")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except KeyboardInterrupt:
        print("\nPrzerwano przez użytkownika.", file=sys.stderr)
        raise SystemExit(130)
    except Exception as exc:
        print(f"Błąd: {exc}", file=sys.stderr)
        raise SystemExit(1)
