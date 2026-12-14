#!/usr/bin/env python3
"""QA del catalogo di traduzione di DinoLinux.

Controlla, per ogni lingua in i18n/locales/:
  - chiavi mancanti rispetto a en_US
  - chiavi in piu'
  - valori vuoti o solo spazi
  - placeholder diversi da en_US ({nome})
  - stringhe duplicate dentro la stessa lingua
  - chiavi duplicate nel file JSON
  - _meta incompleto
  - file dei mockup con testo non collegato al catalogo

Uso:
  python i18n/tools/validate.py            # controlli
  python i18n/tools/validate.py --strict   # i duplicati diventano errori
Esce con 1 se trova errori.
"""

from __future__ import annotations

import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
LOCALES = ROOT / "i18n" / "locales"
SOURCE = "en_US"
PLACEHOLDER = re.compile(r"\{([a-zA-Z0-9_]+)\}")
META_FIELDS = ("locale", "language", "native", "dir", "fallback", "formats")


class DuplicateKey(Exception):
    pass


def no_duplicates(pairs):
    seen = {}
    for key, value in pairs:
        if key in seen:
            raise DuplicateKey(key)
        seen[key] = value
    return seen


def load(path: Path) -> dict:
    with path.open(encoding="utf-8") as fh:
        return json.load(fh, object_pairs_hook=no_duplicates)


def flat(data: dict) -> dict[str, str]:
    out = {}
    for group, messages in data.items():
        if group == "_meta":
            continue
        if not isinstance(messages, dict):
            raise ValueError(f"gruppo non valido: {group}")
        for key, value in messages.items():
            if not isinstance(value, str):
                raise ValueError(f"valore non stringa: {group}.{key}")
            out[f"{group}.{key}"] = value
    return out


def placeholders(text: str) -> set[str]:
    return set(PLACEHOLDER.findall(text))


def check_locale(code: str, data: dict, source: dict) -> list[str]:
    errors = []
    meta = data.get("_meta", {})
    for field in META_FIELDS:
        if field not in meta:
            errors.append(f"manca _meta.{field}")
    if meta.get("locale") != code:
        errors.append(f"_meta.locale deve essere {code}, e' {meta.get('locale')!r}")
    if meta.get("dir") not in ("ltr", "rtl"):
        errors.append(f"_meta.dir non valido: {meta.get('dir')!r}")
    if meta.get("fallback") != SOURCE:
        errors.append(f"_meta.fallback deve essere {SOURCE}")

    keys = flat(data)
    for key in sorted(source):
        if key not in keys:
            errors.append(f"chiave mancante: {key}")
    for key in sorted(keys):
        if key not in source:
            errors.append(f"chiave in piu': {key}")
    for key, value in keys.items():
        if not value.strip():
            errors.append(f"valore vuoto: {key}")
        if key in source:
            want, got = placeholders(source[key]), placeholders(value)
            if want != got:
                errors.append(
                    f"placeholder errati in {key}: attesi {sorted(want)}, trovati {sorted(got)}"
                )
        if "\ufffd" in value:
            errors.append(f"carattere non valido in {key}")

    seen = {}
    for key, value in keys.items():
        if not value.strip():
            continue
        if value in seen:
            errors.append(f"stringa duplicata: {seen[value]} e {key} = {value!r}")
        else:
            seen[value] = key
    return errors


def check_mockups() -> list[str]:
    errors = []
    pages = sorted((ROOT / "branding").rglob("*.html"))
    for page in pages:
        text = page.read_text(encoding="utf-8")
        rel = page.relative_to(ROOT)
        if 'lang="it"' in text or "lang='it'" in text:
            errors.append(f"{rel}: lang=\"it\" fisso")
        # Pagine di documentazione, non schermate di sistema.
        if page.name == "preview.html" or {"wallpaper", "compare"} <= set(rel.parts):
            continue
        if "i18n.js" not in text:
            errors.append(f"{rel}: manca branding/web/i18n.js")
    return errors


def main() -> int:
    strict = "--strict" in sys.argv
    source = flat(load(LOCALES / SOURCE / "messages.json"))
    problems = 0
    locales = sorted(p.name for p in LOCALES.iterdir() if p.is_dir())
    print(f"catalogo: {len(source)} chiavi, {len(locales)} lingue")
    for code in locales:
        path = LOCALES / code / "messages.json"
        if not path.is_file():
            print(f"[errore] {code}: messages.json mancante")
            problems += 1
            continue
        try:
            data = load(path)
            errors = check_locale(code, data, source)
        except (DuplicateKey, ValueError, json.JSONDecodeError) as exc:
            print(f"[errore] {code}: {exc}")
            problems += 1
            continue
        blocked = [e for e in errors if strict or not e.startswith("stringa duplicata")]
        if blocked:
            problems += len(blocked)
            for err in blocked:
                print(f"[errore] {code}: {err}")
        else:
            notes = len(errors)
            print(f"[ok] {code}" + (f" ({notes} duplicati)" if notes else ""))
    for err in check_mockups():
        print(f"[errore] mockup: {err}")
        problems += 1
    if problems:
        print(f"\n{problems} problemi trovati.")
        return 1
    print("\nnessun problema.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
