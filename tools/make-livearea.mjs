// The LiveArea page (sce_sys/livearea/contents/): bg.png (840 x 500), the picture with its title along the
// bottom in a script face (Great Vibes, SIL OFL: tools/fonts), and heart.png, the logo (logo.png, the zipper
// heart) that starts the app when it's tapped.
// Style ad0 has no gate, so no Start rectangle, and one frame, 840 x 414 along the page's foot (from its row 86).
// The heart's picture is no larger than the heart, so that the system's selection goes round just that, and lies at the
// frame's top: the Vita puts it in the frame's middle, valign="top" or not, so template.xml moves it up by y="71", which is
// (FRAME.height - PIC.height) / 2 (y counts upwards). Its shadow and its glow are in the background.
// Rendered by Chromium (Playwright); the system wants 8-bit palette PNGs, made by libimagequant.
//   pip install pillow imagequant; node tools/make-livearea.mjs
import { createRequire } from 'node:module';
import { execFileSync } from 'node:child_process';
import { readFileSync, mkdirSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
const { chromium } = createRequire(import.meta.url)('playwright');
const root = join(dirname(fileURLToPath(import.meta.url)), '..');
const out = join(root, 'sce_sys', 'livearea', 'contents');
mkdirSync(out, { recursive: true });
const heart = 'data:image/png;base64,' + readFileSync(join(root, 'logo.png')).toString('base64');
const script = 'data:font/ttf;base64,' + readFileSync(join(root, 'tools', 'fonts', 'GreatVibes-Regular.ttf')).toString('base64');

// bokeh: the same soft flecks every time
let seed = 21;
const rnd = () => ((seed = (seed * 16807) % 2147483647) / 2147483647);
const flecks = Array.from({ length: 34 }, () => {
  const r = 4 + rnd() * 22, x = rnd() * 840, y = rnd() * 500, a = 0.05 + rnd() * 0.16;
  return `<circle cx="${x.toFixed(1)}" cy="${y.toFixed(1)}" r="${r.toFixed(1)}" fill="#ffa0c0" opacity="${a.toFixed(2)}"/>`;
}).join('');

// the frame, and the heart's picture at its top; the heart drawn 312 wide: 294 x 260 to be seen, its middle where it always was
const FRAME = { x: 0, y: 86, width: 840, height: 414 }, PIC = { x: 268, y: FRAME.y, width: 304, height: 272 };
const logo = `<image href="${heart}" x="264.3" y="65.4" width="312" height="312"/>`;
const scene = (layer) => `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 840 500" width="840" height="500">
<defs>
  <radialGradient id="sky" cx=".5" cy=".42" r=".8"><stop offset="0" stop-color="#9c3a64"/><stop offset=".45" stop-color="#4a1a38"/><stop offset="1" stop-color="#170b16"/></radialGradient>
  <radialGradient id="halo" cx=".5" cy=".5" r=".5"><stop offset="0" stop-color="#ff6f9c" stop-opacity=".6"/><stop offset=".45" stop-color="#ff6f9c" stop-opacity=".42"/><stop offset="1" stop-color="#ff6f9c" stop-opacity="0"/></radialGradient>
  <filter id="ts"><feDropShadow dx="0" dy="2" stdDeviation="2" flood-color="#000" flood-opacity=".6"/></filter>
  <filter id="shade" x="-20%" y="-20%" width="140%" height="150%"><feGaussianBlur in="SourceAlpha" stdDeviation="13"/><feOffset dy="11"/><feComponentTransfer><feFuncA type="linear" slope=".5"/></feComponentTransfer></filter>
</defs>
<style>@font-face { font-family: 'Great Vibes'; src: url(${script}); }</style>
${layer === 'heart' ? logo : `<rect width="840" height="500" fill="url(#sky)"/>
${flecks}
<circle cx="420" cy="222" r="262" fill="url(#halo)"/>
<g filter="url(#shade)">${logo}</g>
<text x="420" y="440" text-anchor="middle" font-family="Great Vibes" font-size="92" word-spacing="18" fill="#fff5f8" filter="url(#ts)">Lewd Vault</text>`}
</svg>`;

const browser = await chromium.launch();
const page = await browser.newPage({ viewport: { width: 840, height: 500 } });
const shot = async (layer, name, clip) => {
  await page.setContent(`<body style="margin:0;background:transparent">${scene(layer)}</body>`);
  await page.evaluate(() => document.fonts.ready);
  await page.waitForTimeout(300);
  const p = join(out, name);
  await page.screenshot({ path: p, clip, omitBackground: layer === 'heart' });
  // (the system's own format: an 8-bit palette, with see-through colours in it only for the heart)
  execFileSync('python3', ['-c', `import sys, imagequant; from PIL import Image
q = imagequant.quantize_pil_image(Image.open(sys.argv[1]).convert('RGBA'), dithering_level=1.0, max_colors=256)
im = Image.frombytes('P', q.size, q.tobytes()); im.putpalette(q.getpalette(sys.argv[2]), sys.argv[2])
im.save(sys.argv[1], optimize=True)`, p, layer === 'heart' ? 'RGBA' : 'RGB']);
};
await shot('page', 'bg.png', { x: 0, y: 0, width: 840, height: 500 });
await shot('heart', 'heart.png', PIC);
await browser.close();
console.log('LiveArea pictures made');
