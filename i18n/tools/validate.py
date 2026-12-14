#!/usr/bin/env python3
"""QA for the DinoLinux translation catalogue.

Checks, for every language in i18n/locales/:
  - keys missing compared with en_US
  - extra keys
  - empty values or whitespace only
  - placeholders different from en_US ({name})
  - duplicate strings inside the same language
  - duplicate keys in the JSON file
  - incomplete _meta
  - mockup files with text not linked to the catalogue

Usage:
  python i18n/tools/validate.py            # checks
  python i18n/tools/validate.py --strict   # duplicates become errors
Exits with 1 when it finds errors.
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
            raise ValueError(f"invalid group: {group}")
        for key, value in messages.items():
            if not isinstance(value, str):
                raise ValueError(f"non-string value: {group}.{key}")
            out[f"{group}.{key}"] = value
    return out


def placeholders(text: str) -> set[str]:
    return set(PLACEHOLDER.findall(text))


def check_locale(code: str, data: dict, source: dict) -> list[str]:
    errors = []
    meta = data.get("_meta", {})
    for field in META_FIELDS:
        if field not in meta:
            errors.append(f"missing _meta.{field}")
    if meta.get("locale") != code:
        errors.append(f"_meta.locale must be {code}, is {meta.get('locale')!r}")
    if meta.get("dir") not in ("ltr", "rtl"):
        errors.append(f"invalid _meta.dir: {meta.get('dir')!r}")
    if meta.get("fallback") != SOURCE:
        errors.append(f"_meta.fallback must be {SOURCE}")

    keys = flat(data)
    for key in sorted(source):
        if key not in keys:
            errors.append(f"missing key: {key}")
    for key in sorted(keys):
        if key not in source:
            errors.append(f"extra key: {key}")
    for key, value in keys.items():
        if not value.strip():
            errors.append(f"empty value: {key}")
        if key in source:
            want, got = placeholders(source[key]), placeholders(value)
            if want != got:
                errors.append(
                    f"wrong placeholders in {key}: expected {sorted(want)}, found {sorted(got)}"
                )
        if "\ufffd" in value:
            errors.append(f"invalid character in {key}")

    seen = {}
    for key, value in keys.items():
        if not value.strip():
            continue
        if value in seen:
            errors.append(f"duplicate string: {seen[value]} and {key} = {value!r}")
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
            errors.append(f"{rel}: hard-coded lang=\"it\"")
        # Documentation pages, not system screens.
        if page.name == "preview.html" or {"wallpaper", "compare"} <= set(rel.parts):
            continue
        if "i18n.js" not in text:
            errors.append(f"{rel}: branding/web/i18n.js is missing")
    return errors


def main() -> int:
    strict = "--strict" in sys.argv
    source = flat(load(LOCALES / SOURCE / "messages.json"))
    problems = 0
    locales = sorted(p.name for p in LOCALES.iterdir() if p.is_dir())
    print(f"catalogue: {len(source)} keys, {len(locales)} languages")
    for code in locales:
        path = LOCALES / code / "messages.json"
        if not path.is_file():
            print(f"[error] {code}: messages.json missing")
            problems += 1
            continue
        try:
            data = load(path)
            errors = check_locale(code, data, source)
        except (DuplicateKey, ValueError, json.JSONDecodeError) as exc:
            print(f"[error] {code}: {exc}")
            problems += 1
            continue
        blocked = [e for e in errors if strict or not e.startswith("duplicate string")]
        if blocked:
            problems += len(blocked)
            for err in blocked:
                print(f"[error] {code}: {err}")
        else:
            notes = len(errors)
            print(f"[ok] {code}" + (f" ({notes} duplicates)" if notes else ""))
    for err in check_mockups():
        print(f"[error] mockup: {err}")
        problems += 1
    if problems:
        print(f"\n{problems} problems found.")
        return 1
    print("\nno problems.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
