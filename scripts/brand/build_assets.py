#!/usr/bin/env python3
"""Genera i file SVG dell'identita' visiva DinoLinux.

Il wordmark e' convertito in tracciati (path) con Inter SemiBold: gli SVG
finali non dipendono da font installati.

Uso:  python scripts/brand/build_assets.py
Serve: fontTools (pip install fonttools). Il font Inter si scarica in
scripts/brand/.cache/ alla prima esecuzione.
"""
from __future__ import annotations

import pathlib
import urllib.request

from fontTools.pens.boundsPen import BoundsPen
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont

ROOT = pathlib.Path(__file__).resolve().parents[2]
BRAND = ROOT / "branding"
CACHE = pathlib.Path(__file__).resolve().parent / ".cache"
FONT_URL = (
    "https://raw.githubusercontent.com/google/fonts/main/ofl/inter/"
    "Inter%5Bopsz%2Cwght%5D.ttf"
)
FONT_FILE = CACHE / "Inter-var.ttf"

INK = "#161B22"
INK_SOFT = "#1B222C"
BONE = "#F4F1EA"
AMBER = "#E8A33D"
TEAL = "#2F6E6E"

# --- Il marchio: un'impronta di dinosauro con un nodo digitale. -------------
# Tre dita, un cuscinetto, un quadrato ruotato sopra il dito centrale.
MARK_TOES = [
    "M32 33.5V10",
    "M25.5 33.5 17.5 17",
    "M38.5 33.5 46.5 17",
]
MARK_PAD = (
    "M32 34.6c-5.6 0-9.4 2.7-9.4 6.1 0 3.4 3.9 5.4 9.4 5.4"
    "s9.4-2 9.4-5.4c0-3.4-3.8-6.1-9.4-6.1z"
)


def mark(color: str, accent: str, width: float = 7.0, node: bool = True) -> str:
    toes = "".join(
        f'<path d="{d}"/>' for d in MARK_TOES
    )
    parts = [
        f'<g fill="none" stroke="{color}" stroke-width="{width}" '
        f'stroke-linecap="round" stroke-linejoin="round">{toes}</g>',
        f'<path d="{MARK_PAD}" fill="{color}"/>',
    ]
    if node:
        parts.append(
            f'<rect x="29.4" y="1.2" width="5.2" height="5.2" rx="1.2" '
            f'transform="rotate(45 32 4.3)" fill="{accent}"/>'
        )
    return "".join(parts)


def load_wordmark(text: str = "DinoLinux", weight: int = 620) -> tuple[str, float, float]:
    """Ritorna (path, larghezza, altezza) con maiuscola normalizzata a 1000."""
    if not FONT_FILE.exists():
        CACHE.mkdir(parents=True, exist_ok=True)
        print(f"scarico {FONT_URL}")
        urllib.request.urlretrieve(FONT_URL, FONT_FILE)

    font = TTFont(FONT_FILE)
    font = instantiateVariableFont(font, {"wght": weight, "opsz": 32})
    glyphset = font.getGlyphSet()
    cmap = font.getBestCmap()
    upm = font["head"].unitsPerEm

    cap = font["OS/2"].sCapHeight or int(upm * 0.727)
    scale = 1000.0 / cap
    tracking = -0.012 * upm

    pen = SVGPathPen(glyphset)
    total = 0.0
    for ch in text:
        name = cmap[ord(ch)]
        glyph = glyphset[name]
        advance = glyph.width
        # y del font verso l'alto: lo SVG cresce verso il basso.
        tpen = TransformPen(pen, (scale, 0, 0, -scale, total * scale, 0))
        glyph.draw(tpen)
        total += advance + tracking
    path = pen.getCommands()

    bounds = BoundsPen(glyphset)
    total = 0.0
    for ch in text:
        name = cmap[ord(ch)]
        glyph = glyphset[name]
        tpen = TransformPen(bounds, (scale, 0, 0, -scale, total * scale, 0))
        glyph.draw(tpen)
        total += glyph.width + tracking
    x0, y0, x1, y1 = bounds.bounds
    width = x1 - x0
    height = y1 - y0
    # Sposto il tracciato in modo che il bordo sinistro sia a 0.
    shifted = SVGPathPen(glyphset)
    total = 0.0
    for ch in text:
        name = cmap[ord(ch)]
        glyph = glyphset[name]
        tpen = TransformPen(
            shifted, (scale, 0, 0, -scale, (total - x0 / scale) * scale, 0)
        )
        glyph.draw(tpen)
        total += glyph.width + tracking
    return shifted.getCommands(), width, height


def write(path: pathlib.Path, text: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8")
    print(f"scritto {path.relative_to(ROOT)}")


def main() -> None:
    d, w, h = load_wordmark()
    print(f"wordmark: {w:.0f} x {h:.0f} (unita' con maiuscola 1000)")

    # --- Logo orizzontale: marchio + wordmark --------------------------------
    gap = 18
    cap = 42.0
    baseline = 53.5
    wm_w = w * cap / 1000.0
    total_w = 64 + gap + wm_w
    vb = f"0 0 {total_w:.1f} 64"

    def lockup(mark_fg: str, text_fg: str) -> str:
        return (
            f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{vb}" '
            f'width="{total_w:.0f}" height="64" role="img" '
            f'aria-label="DinoLinux">\n'
            f"  <!-- Marchio: impronta fossile con nodo digitale. -->\n"
            f"  <g>{mark(mark_fg, AMBER)}</g>\n"
            f"  <g transform=\"translate({64 + gap} {baseline}) scale({cap / 1000:.6f})\">\n"
            f'    <path d="{d}" fill="{text_fg}"/>\n'
            f"  </g>\n</svg>\n"
        )

    write(BRAND / "logo" / "dinolinux-logo.svg", lockup(INK, INK))
    write(BRAND / "logo" / "dinolinux-logo-dark.svg", lockup(BONE, BONE))

    # Monocromatico: un solo colore, ereditato da currentColor.
    mono = (
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{vb}" '
        f'width="{total_w:.0f}" height="64" role="img" '
        f'aria-label="DinoLinux" color="{INK}">\n'
        f'  <g color="currentColor">{mark("currentColor", "currentColor")}</g>\n'
        f'  <g transform="translate({64 + gap} {baseline}) scale({cap / 1000:.6f})">\n'
        f'    <path d="{d}" fill="currentColor"/>\n'
        f"  </g>\n</svg>\n"
    )
    write(BRAND / "logo" / "dinolinux-logo-mono.svg", mono)

    # --- Marchio compatto ----------------------------------------------------
    write(
        BRAND / "logo" / "dinolinux-mark.svg",
        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64" '
        'width="64" height="64" role="img" aria-label="DinoLinux">\n'
        f"  {mark(INK, AMBER)}\n</svg>\n",
    )
    write(
        BRAND / "logo" / "dinolinux-mark-mono.svg",
        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64" '
        'width="64" height="64" role="img" aria-label="DinoLinux">\n'
        f"  {mark('currentColor', 'currentColor')}\n</svg>\n",
    )
    write(
        BRAND / "logo" / "dinolinux-mark-dark.svg",
        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64" '
        'width="64" height="64" role="img" aria-label="DinoLinux">\n'
        f"  {mark(BONE, AMBER)}\n</svg>\n",
    )

    # --- Icona applicazione (squircle) --------------------------------------
    icon = (
        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 512 512" '
        'width="512" height="512" role="img" aria-label="DinoLinux">\n'
        "  <defs>\n"
        '    <linearGradient id="bg" x1="0" y1="0" x2="1" y2="1">\n'
        f'      <stop offset="0" stop-color="{INK_SOFT}"/>\n'
        '      <stop offset="1" stop-color="#0E1319"/>\n'
        "    </linearGradient>\n"
        "  </defs>\n"
        '  <rect width="512" height="512" rx="112" fill="url(#bg)"/>\n'
        '  <rect x="1" y="1" width="510" height="510" rx="111" fill="none" '
        'stroke="#FFFFFF" stroke-opacity="0.07" stroke-width="2"/>\n'
        f'  <g transform="translate(26 26) scale(7.1875)">{mark(AMBER, BONE)}</g>\n'
        "</svg>\n"
    )
    write(BRAND / "logo" / "dinolinux-icon.svg", icon)

    # --- Favicon: marchio semplificato, leggibile a 16 px -------------------
    fav = (
        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 32 32" '
        'width="32" height="32">\n'
        f'  <rect width="32" height="32" rx="7" fill="{INK}"/>\n'
        f'  <g transform="translate(0.6 0.6) scale(0.48125)">'
        f'{mark(AMBER, BONE, width=8.4)}</g>\n'
        "</svg>\n"
    )
    write(BRAND / "logo" / "favicon.svg", fav)

    # --- Wallpaper: dinosauro geometrico ------------------------------------
    # Un Parasaurolophus a basso poligono sul lato destro: e' la firma del
    # sistema. Silhouette riconoscibile, colori della palette, nessun dettaglio
    # infantile. Logo, marchio, palette, slogan e tipografia restano invariati.
    AMBER_DEEP = "#C97F22"
    strata = [
        "M-80 812C260 742 520 878 880 828S1560 700 2000 764",
        "M-80 878C300 800 560 936 920 884S1580 760 2000 824",
        "M-80 944C340 860 600 994 960 940S1600 820 2000 884",
    ]
    # Corpo, collo, testa, cresta e zampe: poligoni uniti dallo stesso colore.
    dino_shapes = [
        # zampe: prima del tronco, che ne copre l'attacco
        "M320 398 L362 402 L356 442 L368 488 L332 492 L324 446 L314 420 Z",
        "M534 404 L576 408 L582 456 L596 500 L558 504 L548 450 L538 424 Z",
        # coda lunga
        "M610 320 L680 336 L760 354 L795 362 L795 382 L700 380 L640 368 "
        "L610 358 Z",
        # tronco
        "M300 310 L380 284 L480 282 L560 300 L610 320 L600 390 L470 410 "
        "L370 400 L310 368 Z",
        # collo largo e curvo
        "M318 312 L288 288 L250 230 L222 186 L188 168 L168 190 L200 232 "
        "L238 290 L276 342 L310 368 Z",
        # testa con muso arrotondato, senza cresta
        "M188 168 L166 160 L140 166 L128 180 L136 194 L158 198 L182 192 "
        "L196 180 Z",
    ]
    # Bordi: dorso, coda, collo, cresta, ventre, zampe. Stile wireframe.
    dino_edges = [
        "M300 310 L380 284 L480 282 L560 300",
        "M610 320 L680 336 L760 354 L795 362",
        "M310 368 L276 342 L238 290 L200 232 L168 190",
        "M128 180 L140 166 L166 160 L188 168",
        "M128 180 L136 194 L158 198 L182 192",
        "M370 400 L470 410 L600 390",
        "M320 398 L314 422 L324 446 L332 492",
        "M540 408 L548 450 L558 504",
    ]
    # Facce interne: pochi segmenti, per il look low poly e fossile.
    dino_facets = [
        "M300 310 L470 410",
        "M480 282 L470 410",
        "M560 300 L600 390",
        "M680 336 L680 376",
        "M760 354 L760 382",
        "M288 288 L276 342",
        "M250 230 L238 290",
        "M360 380 L420 396",
    ]

    def dino(fill: str, edge: str, facet: str, node: str) -> str:
        lines = ['  <g transform="translate(1010 420) scale(1.22)">']
        lines.append(
            f'    <ellipse cx="470" cy="512" rx="260" ry="18" fill="{edge}" '
            'fill-opacity="0.07"/>'
        )
        lines.append(
            f'    <g fill="{fill}" stroke="{fill}" stroke-width="6" '
            'stroke-linejoin="round">'
        )
        lines += [f'      <path d="{d}"/>' for d in dino_shapes]
        lines.append("    </g>")
        lines.append(
            f'    <g fill="none" stroke="{edge}" stroke-width="2.4" '
            'stroke-linecap="round" stroke-linejoin="round" '
            'stroke-opacity="0.72">'
        )
        lines += [f'      <path d="{d}"/>' for d in dino_edges]
        lines.append("    </g>")
        lines.append(
            f'    <g fill="none" stroke="{facet}" stroke-width="1.2" '
            'stroke-linecap="round" stroke-opacity="0.42">'
        )
        lines += [f'      <path d="{d}"/>' for d in dino_facets]
        lines.append("    </g>")

        lines.append("  </g>")
        return "\n".join(lines) + "\n"

    dark = "\n".join(
        [
            '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1920 1080" '
            'width="1920" height="1080">',
            "  <defs>",
            '    <linearGradient id="bg" x1="0" y1="0" x2="1" y2="1">',
            '      <stop offset="0" stop-color="#10161E"/>',
            '      <stop offset="1" stop-color="#1A222C"/>',
            "    </linearGradient>",
            '    <linearGradient id="dinoFill" x1="0" y1="0" x2="1" y2="0.8">',
            f'      <stop offset="0" stop-color="{AMBER}" stop-opacity="0.26"/>',
            f'      <stop offset="1" stop-color="{TEAL}" stop-opacity="0.20"/>',
            "    </linearGradient>",
            '    <radialGradient id="glow" cx="0.5" cy="0.5" r="0.5">',
            f'      <stop offset="0" stop-color="{AMBER}" stop-opacity="0.20"/>',
            f'      <stop offset="1" stop-color="{AMBER}" stop-opacity="0"/>',
            "    </radialGradient>",
            "  </defs>",
            '  <rect width="1920" height="1080" fill="url(#bg)"/>',
            '  <ellipse cx="1500" cy="240" rx="760" ry="540" fill="url(#glow)"/>',
            f'  <g fill="none" stroke="{TEAL}" stroke-opacity="0.30" '
            'stroke-width="2">',
            *[f'    <path d="{p}"/>' for p in strata],
            "  </g>",
            dino("url(#dinoFill)", AMBER, TEAL, AMBER),
            f'  <rect x="120" y="120" width="4" height="132" rx="2" '
            f'fill="{AMBER}"/>',
            "</svg>",
            "",
        ]
    )
    write(BRAND / "wallpaper" / "dinolinux-dark.svg", dark)

    light = "\n".join(
        [
            '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1920 1080" '
            'width="1920" height="1080">',
            "  <defs>",
            '    <linearGradient id="bg" x1="0" y1="0" x2="1" y2="1">',
            f'      <stop offset="0" stop-color="{BONE}"/>',
            '      <stop offset="1" stop-color="#E9E3D6"/>',
            "    </linearGradient>",
            '    <linearGradient id="dinoFill" x1="0" y1="0" x2="1" y2="0.8">',
            f'      <stop offset="0" stop-color="{TEAL}" stop-opacity="0.18"/>',
            f'      <stop offset="1" stop-color="{AMBER}" stop-opacity="0.20"/>',
            "    </linearGradient>",
            "  </defs>",
            '  <rect width="1920" height="1080" fill="url(#bg)"/>',
            f'  <g fill="none" stroke="{TEAL}" stroke-opacity="0.22" '
            'stroke-width="2">',
            *[f'    <path d="{p}"/>' for p in strata],
            "  </g>",
            dino("url(#dinoFill)", AMBER_DEEP, INK, AMBER),
            f'  <rect x="120" y="120" width="4" height="132" rx="2" '
            f'fill="{AMBER}"/>',
            "</svg>",
            "",
        ]
    )
    write(BRAND / "wallpaper" / "dinolinux-light.svg", light)

    # --- Splash di avvio -----------------------------------------------------
    splash = (
        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1920 1080" '
        'width="1920" height="1080">\n'
        f'  <rect width="1920" height="1080" fill="{INK}"/>\n'
        f'  <g transform="translate(720 392) scale(4)">'
        f'{mark(AMBER, BONE)}</g>\n'
        f'  <g transform="translate(960 690) translate({-wm_w * 0.8 / 2:.1f} 0) '
        f'scale({0.8 * cap / 1000:.6f})">\n'
        f'    <path d="{d}" fill="{BONE}"/>\n'
        "  </g>\n"
        f'  <rect x="860" y="820" width="200" height="3" rx="1.5" '
        f'fill="{AMBER}" fill-opacity="0.85"/>\n'
        "</svg>\n"
    )
    write(BRAND / "boot" / "splash" / "splash.svg", splash)

    # --- Icona per il tema GRUB (marchio su fondo scuro, senza testo) --------
    grub_logo = (
        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 256 256" '
        'width="256" height="256">\n'
        f'  <g transform="translate(64 64) scale(2)">{mark(AMBER, BONE)}</g>\n'
        "</svg>\n"
    )
    write(BRAND / "boot" / "grub" / "assets" / "mark.svg", grub_logo)


if __name__ == "__main__":
    main()
