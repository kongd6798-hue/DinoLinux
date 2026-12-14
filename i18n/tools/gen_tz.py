#!/usr/bin/env python3
"""Genera l'elenco completo delle zone IANA per DinoLinux.

Legge il database tzdata del sistema (modulo zoneinfo) e scrive:
  i18n/tz/timezones.json  elenco + gruppi per area (per l'interfaccia)
  i18n/tz/timezones.txt   una zona per riga (per gli script shell)
  i18n/tz/regions.tsv     paese, lingua, tastiera, timezone, formati

Uso: python i18n/tools/gen_tz.py
"""

from __future__ import annotations

import json
import sys
import zoneinfo
from datetime import date
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "i18n" / "tz"


def tzdata_version() -> str:
    try:
        from importlib.metadata import version

        return "tzdata " + version("tzdata")
    except Exception:
        return "tzdata del sistema"


def main() -> int:
    zones = sorted(zoneinfo.available_timezones())
    if not zones:
        print("nessuna zona IANA disponibile", file=sys.stderr)
        return 1
    areas: dict[str, list[str]] = {}
    for zone in zones:
        area = zone.split("/")[0] if "/" in zone else "Other"
        areas.setdefault(area, []).append(zone)
    data = {
        "source": tzdata_version(),
        "generated": date.today().isoformat(),
        "count": len(zones),
        "default": "UTC",
        "zones": zones,
        "areas": dict(sorted(areas.items())),
    }
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / "timezones.json").write_text(
        json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
    )
    (OUT / "timezones.txt").write_text("\n".join(zones) + "\n", encoding="utf-8")

    regions = json.loads((OUT / "regions.json").read_text(encoding="utf-8"))
    rows = ["# code\tlocale\tkeyboard\ttimezone\tdate\ttime"]
    for country in regions["countries"]:
        rows.append(
            "\t".join(
                [
                    country["code"],
                    country["locale"],
                    country["keyboard"],
                    country["timezone"],
                    country["date"],
                    country["time"],
                ]
            )
        )
    (OUT / "regions.tsv").write_text("\n".join(rows) + "\n", encoding="utf-8")

    print(f"{len(zones)} zone, {len(areas)} aree -> i18n/tz/")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
