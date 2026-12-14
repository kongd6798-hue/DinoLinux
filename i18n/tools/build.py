#!/usr/bin/env python3
"""Compila il catalogo di DinoLinux per il sistema.

Legge i18n/locales/<lingua>/messages.json e scrive in out/locale/:
  <lingua>.json   catalogo completo (per GUI e strumenti)
  <lingua>.sh     catalogo per la shell, con en_US come base
  index.json      elenco delle lingue con nome nativo e direzione

Uso: python i18n/tools/build.py
"""

from __future__ import annotations

import json
import shlex
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
LOCALES = ROOT / "i18n" / "locales"
OUT = ROOT / "out" / "locale"
SOURCE = "en_US"


def load(code: str) -> dict:
    with (LOCALES / code / "messages.json").open(encoding="utf-8") as fh:
        return json.load(fh)


def shell_name(key: str) -> str:
    return "DINO_MSG_" + key.replace(".", "_").replace("-", "_")


def compile_shell(data: dict) -> str:
    lines = ["# Generato da i18n/tools/build.py. Non modificare a mano."]
    meta = data["_meta"]
    lines.append(f"DINO_LANG={shlex.quote(meta['locale'])}")
    lines.append(f"DINO_LANG_NAME={shlex.quote(meta['native'])}")
    lines.append(f"DINO_TEXT_DIR={shlex.quote(meta['dir'])}")
    for group, messages in data.items():
        if group == "_meta":
            continue
        for key, value in messages.items():
            lines.append(f"{shell_name(group + '.' + key)}={shlex.quote(value)}")
    return "\n".join(lines) + "\n"


def main() -> int:
    if not (LOCALES / SOURCE / "messages.json").is_file():
        print(f"manca {SOURCE}/messages.json", file=sys.stderr)
        return 1
    OUT.mkdir(parents=True, exist_ok=True)
    index = []
    for path in sorted(LOCALES.iterdir()):
        if not (path / "messages.json").is_file():
            continue
        data = load(path.name)
        meta = data["_meta"]
        (OUT / f"{path.name}.json").write_text(
            json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
        )
        (OUT / f"{path.name}.sh").write_text(
            compile_shell(data), encoding="utf-8"
        )
        index.append(
            {
                "locale": meta["locale"],
                "language": meta["language"],
                "native": meta["native"],
                "dir": meta["dir"],
            }
        )
    (OUT / "index.json").write_text(
        json.dumps({"default": SOURCE, "languages": index}, ensure_ascii=False, indent=2)
        + "\n",
        encoding="utf-8",
    )
    print(f"compilate {len(index)} lingue in {OUT.relative_to(ROOT)}/")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
