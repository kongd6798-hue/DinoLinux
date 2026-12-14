// Rasterise the branding SVGs into PNG.
// Usage: node scripts/brand/render.mjs
// Dependency: @resvg/resvg-js (npm i @resvg/resvg-js)
import { readFileSync, writeFileSync, mkdirSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const here = dirname(fileURLToPath(import.meta.url));
const root = join(here, "..", "..");
const brand = join(root, "branding");

let Resvg;
try {
  ({ Resvg } = await import("@resvg/resvg-js"));
} catch {
  const { createRequire } = await import("node:module");
  const require = createRequire(import.meta.url);
  ({ Resvg } = require(process.env.RESVG_PATH || "@resvg/resvg-js"));
}

function render(svgPath, outPath, width) {
  const svg = readFileSync(svgPath, "utf8");
  const png = new Resvg(svg, {
    fitTo: { mode: "width", value: width },
    background: "transparent",
  })
    .render()
    .asPng();
  mkdirSync(dirname(outPath), { recursive: true });
  writeFileSync(outPath, png);
  console.log(`PNG ${outPath.slice(root.length + 1)} (${width}px)`);
}

const logo = join(brand, "logo");

// Horizontal logo.
render(join(logo, "dinolinux-logo.svg"), join(logo, "png", "dinolinux-logo-1024.png"), 1024);
render(join(logo, "dinolinux-logo.svg"), join(logo, "png", "dinolinux-logo-512.png"), 512);
render(join(logo, "dinolinux-logo-dark.svg"), join(logo, "png", "dinolinux-logo-dark-1024.png"), 1024);
render(join(logo, "dinolinux-logo-mono.svg"), join(logo, "png", "dinolinux-logo-mono-1024.png"), 1024);

// Compact mark.
for (const size of [1024, 512, 256, 128, 64, 48, 32]) {
  render(join(logo, "dinolinux-mark.svg"), join(logo, "png", `dinolinux-mark-${size}.png`), size);
}

// Application icon and favicon.
for (const size of [512, 256, 128, 64, 48, 32]) {
  render(join(logo, "dinolinux-icon.svg"), join(logo, "png", `dinolinux-icon-${size}.png`), size);
}
render(join(logo, "favicon.svg"), join(logo, "png", "favicon-32.png"), 32);
render(join(logo, "favicon.svg"), join(logo, "png", "favicon-16.png"), 16);

// Wallpaper: 1080p, 1440p, 4K.
const walls = [
  ["dinolinux-dark", "dark"],
  ["dinolinux-light", "light"],
];
for (const [file] of walls) {
  for (const w of [1920, 2560, 3840]) {
    const h = (w / 16) * 9;
    render(join(brand, "wallpaper", `${file}.svg`), join(brand, "wallpaper", "png", `${file}-${w}x${h}.png`), w);
  }
}

// Wallpapers for GRUB and splash.
render(join(brand, "wallpaper", "dinolinux-dark.svg"), join(brand, "boot", "grub", "background.png"), 1920);
render(join(brand, "boot", "splash", "splash.svg"), join(brand, "boot", "splash", "splash-1920x1080.png"), 1920);
