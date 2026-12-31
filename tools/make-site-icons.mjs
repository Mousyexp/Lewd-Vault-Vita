// The site switcher's icons (sites/<key>.png, 112 x 112): modern app icons, each an iOS-style
// squircle in a two-tone gradient of the site's colour with a bold white monogram (or a glyph), a soft
// light across its top; and add.png, the "+" tile that adds a site. Drawn as SVG, rendered by Chromium
// (Playwright) at twice the size, then made smaller with Pillow (smooth edges).
//   node tools/make-site-icons.mjs [key ...]
import { createRequire } from 'node:module';
import { execFileSync } from 'node:child_process';
import { mkdirSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
const { chromium } = createRequire(import.meta.url)('playwright');
const root = join(dirname(fileURLToPath(import.meta.url)), '..');

// key: [light, dark, the monogram (or a glyph's name)]
const SITES = {
  danbooru: ['#e0a062', '#7a4420', 'D'],
  yandere: ['#ff86b0', '#b8305f', 'Y'],
  konachan: ['#7d96ff', '#3646bd', 'K'],
  xcomics: ['#ffb84a', '#c2560f', 'XC'],
  xbooru: ['#ffd25c', '#d47414', 'X'],
  tbib: ['#a8adbd', '#454959', 'TB'],
  hypnohub: ['#bd8bff', '#5422a6', '@spiral'],
  safebooru: ['#a9d2ff', '#5274d4', 'S'],
  dancomics: ['#d79a5c', '#6b3a1a', 'DC'],
  mangadex: ['#ff8a5c', '#c4321a', 'MD'],
  ehentai: ['#c2505c', '#4f0e18', 'EH'],
  gelbooru: ['#5a9bff', '#123ba6', 'G'],
  rule34: ['#5fd27a', '#17642a', '34'],
  sakugabooru: ['#ff7a6a', '#b11f2b', '作'],
  rule34video: ['#ff5f7e', '#7a1030', 'R34'],
  r34anime: ['#ff9ad0', '#8a2a6a', 'R34'],
  eshuushuu: ['#7fd3ff', '#1f6fb5', 'ES'],
  booruio: ['#9aa7ff', '#3a3f9e', 'io'],
  xvideos: ['#ff6a5c', '#8a1414', 'EP'],
  hentaiworld: ['#ffb36b', '#c2410c', 'HW'],
  hentaicloud: ['#8fd0ff', '#2563eb', 'HC'],
  hentaicity: ['#c084fc', '#6b21a8', 'HC'],
  hentaifox: ['#ff9f43', '#c0392b', 'HF'],
  asmhentai: ['#5dade2', '#1b4f72', 'AH'],
  hentaiera: ['#f78fb3', '#8e2453', 'HE'],
  nhentaixxx: ['#ed4c67', '#5c0f1f', 'NH'],
  hentaizap: ['#fdcb6e', '#b8590a', 'HZ'],
  hentaienvy: ['#55efc4', '#0b6e57', 'HV'],
  '3hentai': ['#a29bfe', '#3d2c8d', '3H'],
  hentaihand: ['#fab1a0', '#a3361f', 'HH'],
  manhwa18: ['#74b9ff', '#2d3fa0', '18'],
  hentaiwebtoon: ['#e056fd', '#5f1a7a', 'HW'],
  mangadistrict: ['#81ecec', '#13626b', 'DS'],
  multporn: ['#ff7675', '#7a1616', 'MP'],
  freeadultcomix: ['#ffeaa7', '#a3691a', 'FA'],
  hentairox: ['#ff8fab', '#9d174d', 'HR'],
  hentaimanga: ['#fdba74', '#9a3412', 'HM'],
  manga18fx: ['#67e8f9', '#155e75', 'FX'],
  manhwaden: ['#86efac', '#166534', 'MD'],
  hanime: ['#ff5aa8', '#8c1a5a', 'h'],
  missav: ['#ff8a4a', '#a3300e', 'M'],
  hentaimoon: ['#ffe08a', '#b7791f', 'HM'],
  hentaigasm: ['#ff7eb6', '#9d174d', 'HG'],
  miohentai: ['#8fd3ff', '#1e4fa3', 'MIO'],
  rule34xyz: ['#5ee0a0', '#0f5a3c', 'R34'],
  redgifs: ['#ff6b6b', '#8f0f1d', 'RG'],
  eporner: ['#ffa24a', '#9a3a08', 'EP'],
  pornogifs: ['#ff9ac0', '#a01d5c', 'PG'],
  gifporntube: ['#8fb4ff', '#24409a', 'GT'],
  freehentai: ['#8ee6ff', '#12648a', 'FH'],
  thatpervert: ['#ffd27a', '#8a5310', 'TP'],
  hardcoregify: ['#d08bff', '#54209a', 'HG'],
  hentaigifz: ['#7fe8b0', '#17694a', 'GZ'],
  whentai: ['#ffb0a0', '#a5341f', 'W'],
  hentaigif: ['#ff9fc0', '#b01e4e', 'HG'],
  porngifs: ['#ff6a5a', '#3a0d10', 'PG'],
  hentaimama: ['#ffb3c7', '#b0204e', 'MA'],
  hentaisea: ['#7fe7f0', '#0f5f8a', 'HS'],
  animesex: ['#ffb199', '#b8325a', 'AS'],
  hentaiplay: ['#d6a4ff', '#5b2a9d', 'HP'],
  hentaiuncensored: ['#ffd166', '#c2410c', 'HU'],
  hentaiprn: ['#ff9a9e', '#8a1538', 'PR'],
  debrid: ['#7ee8c4', '#0f6b5c', 'DB'],
  rule34s: ['#9af0c0', '#1f6f54', '34'],
  '4chan': ['#9be38f', '#2f7a2b', '4'],
  allgirl: ['#ffb3d9', '#b83280', 'AG'],
  hgoon: ['#f6ad55', '#9c4221', 'HG'],
  myfapbooru: ['#fc8181', '#9b2c2c', 'MF'],
  censored: ['#cbd5e0', '#4a5568', 'C'],
  dominatrix: ['#b794f4', '#44337a', 'D'],
  blacked: ['#718096', '#1a202c', 'B'],
  drunkenpumken: ['#fbd38d', '#c05621', 'DP'],
  comicporn: ['#fbb6ce', '#97266d', 'CP'],
  hstream: ['#5aa9e6', '#b3143c', 'HS'],
  hentaverse: ['#ff8a4c', '#3a3f4b', 'HV'],
  hentaibros: ['#8fdcff', '#1d3f9e', 'HB'],
  hanimu: ['#c4a5ff', '#2a2140', 'HN'],
  javgg: ['#ff7f9f', '#5b1230', 'JG'],
  hentaiyoga: ['#ffb27a', '#7a2f6b', 'HY'],
  nozomi: ['#d5dae6', '#5a6379', 'N'],
  kusowanka: ['#5a86ff', '#7a1fa0', 'KW'],
  pixiv: ['#4cc0ff', '#0070c9', 'P'],
  hentai20: ['#ffd9a8', '#a8552a', 'H20'],
  hentai18: ['#ff6f9f', '#3a0716', 'H18'],
  omegascans: ['#e6cf7a', '#1e3a2a', 'Ω'],
  toontop: ['#a78bfa', '#5b21b6', 'T'],
  eahentai: ['#8ed0ff', '#2c5a9e', 'EA'],
  '2hentai': ['#8df0c8', '#127a5a', '2H'],
  hentalk: ['#d0d3da', '#26282e', 'TK'],
  rawdex: ['#7fb2ff', '#0c1220', 'RD'],
  jav: ['#ff8ab5', '#8a0f4a', 'JAV'],
  add: ['#3a2f3c', '#241c26', '@plus'],
};

// a squircle (superellipse, n = 5): the iOS icon's continuous corners
const squircle = (cx, cy, r) => {
  const pts = [];
  for (let k = 0; k < 96; k++) {
    const t = (k / 96) * Math.PI * 2, c = Math.cos(t), s = Math.sin(t);
    pts.push([cx + Math.sign(c) * Math.abs(c) ** 0.4 * r, cy + Math.sign(s) * Math.abs(s) ** 0.4 * r]);
  }
  return 'M' + pts.map(p => p.map(v => v.toFixed(2)).join(' ')).join(' L') + ' Z';
};
const spiral = () => {
  let d = '';
  for (let k = 0; k <= 200; k++) {
    const t = k / 200 * Math.PI * 5.4, r = 5 + t * 4.4;
    d += (k ? ' L' : 'M') + (112 + Math.cos(t) * r).toFixed(1) + ' ' + (112 + Math.sin(t) * r).toFixed(1);
  }
  return `<path d="${d}" fill="none" stroke="#fff" stroke-width="15" stroke-linecap="round"/>`;
};
const glyph = (mono) => {
  if (mono === '@spiral') return spiral();
  if (mono === '@plus') return `<path d="M112 70 V154 M70 112 H154" stroke="#fff" stroke-opacity=".85" stroke-width="16" stroke-linecap="round"/>`;
  const cjk = /[　-鿿]/.test(mono);
  const size = cjk ? 112 : mono.length > 2 && /\d|JAV/.test(mono) ? 84 : mono.length > 1 ? 104 : 132;
  return `<text x="112" y="${cjk ? 152 : 112 + size * 0.36}" text-anchor="middle" font-family="${cjk ? 'IPAGothic' : 'Inter Display'}" font-weight="900" font-size="${size}" letter-spacing="${mono.length > 1 ? -6 : 0}" fill="#fff">${mono}</text>`;
};
const icon = (key, [a, b, mono]) => {
  const add = key === 'add';
  return `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 224 224" width="224" height="224">
  <defs>
    <linearGradient id="g" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="${a}"/><stop offset="1" stop-color="${b}"/></linearGradient>
    <radialGradient id="l" cx=".28" cy=".05" r=".85"><stop offset="0" stop-color="#fff" stop-opacity=".42"/><stop offset=".55" stop-color="#fff" stop-opacity=".06"/><stop offset="1" stop-color="#fff" stop-opacity="0"/></radialGradient>
    <clipPath id="c"><path d="${squircle(112, 112, 104)}"/></clipPath>
    <filter id="s" x="-20%" y="-20%" width="140%" height="140%"><feDropShadow dx="0" dy="4" stdDeviation="5" flood-color="#000" flood-opacity=".28"/></filter>
  </defs>
  <path d="${squircle(112, 112, 104)}" fill="url(#g)"/>
  <g clip-path="url(#c)"><rect width="224" height="224" fill="url(#l)"/><circle cx="196" cy="214" r="80" fill="#000" opacity=".08"/></g>
  ${add ? `<path d="${squircle(112, 112, 96)}" fill="none" stroke="#fff" stroke-opacity=".35" stroke-width="5" stroke-dasharray="14 12"/>` : `<path d="${squircle(112, 112, 102.5)}" fill="none" stroke="#fff" stroke-opacity=".22" stroke-width="3"/>`}
  <g clip-path="url(#c)"><g filter="url(#s)">${glyph(mono)}</g></g>
</svg>`;
};

mkdirSync(join(root, 'sites'), { recursive: true });
const browser = await chromium.launch();
const page = await browser.newPage({ viewport: { width: 224, height: 224 } });
// (keys given on the command line: only those made)
const only = process.argv.slice(2);
let made = 0;
for (const [key, spec] of Object.entries(SITES)) {
  if (only.length && !only.includes(key)) continue;
  made++;
  await page.setContent(`<body style="margin:0;background:transparent">${icon(key, spec)}</body>`);
  await page.waitForTimeout(50);
  const big = join(root, 'sites', `${key}.big.png`);
  await page.screenshot({ path: big, omitBackground: true, clip: { x: 0, y: 0, width: 224, height: 224 } });
  execFileSync('python3', ['-c', 'from PIL import Image; import os, sys; Image.open(sys.argv[1]).resize((112, 112), Image.LANCZOS).save(sys.argv[2], optimize=True); os.remove(sys.argv[1])', big, join(root, 'sites', `${key}.png`)]);
}
await browser.close();
console.log(`made ${made} icons in sites/`);
