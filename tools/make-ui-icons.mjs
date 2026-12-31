// The app's icons: white glyphs, in the manner of iOS's symbols (rounded 2 px strokes; a filled variant for
// a selected tab), laid out on a square of 24. All in one sheet, ui/icons.png, each once, four times that
// size: how much of each pixel it covers. The app makes the exact size it draws from there (src/app/ink.c)
// and tints it, so nothing is ever stretched; most are drawn at 24 px, their lines whole pixels. Also
// written: src/app/icon_table.h, the names, sizes and places. Rendered by Chromium (Playwright).
//   node tools/make-ui-icons.mjs
import { createRequire } from 'node:module';
import { mkdirSync, writeFileSync } from 'node:fs';
import { deflateSync, inflateSync } from 'node:zlib';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
const { chromium } = createRequire(import.meta.url)('playwright');
const root = join(dirname(fileURLToPath(import.meta.url)), '..');
mkdirSync(join(root, 'ui'), { recursive: true });

const S = 'fill="none" stroke="#fff" stroke-width="1.9" stroke-linecap="round" stroke-linejoin="round"';
const F = 'fill="#fff"';
const Sw = (w) => S.replace('1.9', w); // (the stroke at another width: an attribute given twice keeps its first)
// a gear: 8 rounded teeth around a ring
const gear = (fill) => {
  const pts = [];
  for (let k = 0; k < 16; k++) {
    const a0 = (k / 16) * Math.PI * 2 - Math.PI / 16 * 0.55, a1 = (k / 16) * Math.PI * 2 + Math.PI / 16 * 0.55;
    const r = k % 2 ? 7.4 : 9.6;
    pts.push([12 + Math.cos(a0) * r, 12 + Math.sin(a0) * r], [12 + Math.cos(a1) * r, 12 + Math.sin(a1) * r]);
  }
  const d = 'M' + pts.map(p => p.map(v => v.toFixed(2)).join(' ')).join(' L') + ' Z';
  return fill ? `<path d="${d} M12 8.6 a3.4 3.4 0 1 0 0.01 0 Z" ${F} fill-rule="evenodd"/>`
              : `<path d="${d}" ${S}/><circle cx="12" cy="12" r="3.2" ${S}/>`;
};
// the Slideshow's icon with its play (a triangle, a corner of a square drawn into one point) as far as u on its way to a stop, turning a quarter
const stopping = (u) => {
  const from = [[10.2, 9.2], [15, 12], [15, 12], [10.2, 14.8]], to = [[9.1, 9.1], [14.9, 9.1], [14.9, 14.9], [9.1, 14.9]], a = u * Math.PI / 2;
  const p = from.map((f, k) => f.map((v, i) => v + (to[k][i] - v) * u - 12)).map(([x, y]) => [12 + x * Math.cos(a) - y * Math.sin(a), 12 + x * Math.sin(a) + y * Math.cos(a)]);
  return `<path d="M5.9 5 h12.2 a3.4 3.4 0 0 1 3.4 3.4 v7.2 a3.4 3.4 0 0 1 -3.4 3.4 h-12.2 a3.4 3.4 0 0 1 -3.4 -3.4 v-7.2 a3.4 3.4 0 0 1 3.4 -3.4 Z M${p.map((q) => q.map((v) => v.toFixed(2)).join(' ')).join(' L')} Z" ${F} fill-rule="evenodd"/>`;
};
const ICONS = {
  // the tab bar
  photos: `<rect x="5.5" y="3.5" width="15" height="12" rx="2.6" ${S} opacity=".55"/><rect x="2.5" y="7" width="16" height="13" rx="2.8" ${S}/><path d="M5 17.5 l4 -4.2 l3 3 l2 -2 l3 3.2" ${S}/><circle cx="8" cy="11.2" r="1.3" ${F}/>`,
  photos_fill: `<rect x="5.5" y="3.5" width="15" height="12" rx="2.6" ${F} opacity=".5"/><path d="M5.3 7 h10.9 a2.8 2.8 0 0 1 2.8 2.8 v7.4 a2.8 2.8 0 0 1 -2.8 2.8 h-10.9 a2.8 2.8 0 0 1 -2.8 -2.8 v-7.4 a2.8 2.8 0 0 1 2.8 -2.8 Z M5 17.5 l4 -4.2 l3 3 l2 -2 l3 3.2 Z M8 9.9 a1.3 1.3 0 1 0 0.01 0 Z" ${F} fill-rule="evenodd"/>`,
  // the Library's tab: three cards fanned out, a heart on the front one (the vault's own)
  library: `<path d="M10.6 4.2 L18.4 3.1 a2.4 2.4 0 0 1 2.7 2 l1.5 10.6 a2.4 2.4 0 0 1 -2 2.7 L18.6 18.7" ${S} opacity=".6"/><rect x="3" y="6.5" width="13.6" height="15" rx="2.8" ${S}/><path d="M9.8 18 C7.6 16.5 6.8 15.4 6.8 14.2 C6.8 13.3 7.5 12.6 8.3 12.6 C8.9 12.6 9.4 12.9 9.8 13.4 C10.2 12.9 10.7 12.6 11.3 12.6 C12.1 12.6 12.8 13.3 12.8 14.2 C12.8 15.4 12 16.5 9.8 18 Z" ${F}/>`,
  library_fill: `<path d="M10.6 4.2 L18.4 3.1 a2.4 2.4 0 0 1 2.7 2 l1.5 10.6 a2.4 2.4 0 0 1 -2 2.7 L18.6 18.7" ${S} opacity=".6"/><path d="M5.8 6.5 h8 a2.8 2.8 0 0 1 2.8 2.8 v9.4 a2.8 2.8 0 0 1 -2.8 2.8 h-8 a2.8 2.8 0 0 1 -2.8 -2.8 v-9.4 a2.8 2.8 0 0 1 2.8 -2.8 Z M9.8 18 C7.6 16.5 6.8 15.4 6.8 14.2 C6.8 13.3 7.5 12.6 8.3 12.6 C8.9 12.6 9.4 12.9 9.8 13.4 C10.2 12.9 10.7 12.6 11.3 12.6 C12.1 12.6 12.8 13.3 12.8 14.2 C12.8 15.4 12 16.5 9.8 18 Z" ${F} fill-rule="evenodd"/>`,
  compass: `<circle cx="12" cy="12" r="9.3" ${S}/><path d="M15.6 8.4 L13.3 13.3 L8.4 15.6 L10.7 10.7 Z" ${S}/><circle cx="12" cy="12" r="1" ${F}/>`,
  compass_fill: `<path d="M12 2.7 a9.3 9.3 0 1 0 0.01 0 Z M15.6 8.4 L13.3 13.3 L8.4 15.6 L10.7 10.7 Z" ${F} fill-rule="evenodd"/><path d="M15.6 8.4 L13.3 13.3 L10.7 10.7 Z" ${F} opacity=".45"/>`,
  play: `<rect x="2.5" y="5" width="19" height="14" rx="3.4" ${S}/><path d="M10.2 9.2 v5.6 l4.8 -2.8 Z" ${F}/>`,
  play_fill: `<path d="M5.9 5 h12.2 a3.4 3.4 0 0 1 3.4 3.4 v7.2 a3.4 3.4 0 0 1 -3.4 3.4 h-12.2 a3.4 3.4 0 0 1 -3.4 -3.4 v-7.2 a3.4 3.4 0 0 1 3.4 -3.4 Z M10.2 9.2 v5.6 l4.8 -2.8 Z" ${F} fill-rule="evenodd"/>`,
  gear: gear(false),
  gear_fill: gear(true),
  // (what they do when they're pressed, src/app/tabbar.c: the Library's cards one by one, each in the middle, upright: the front one, the
  //  back one's outline, and what the front one hides of that; the Slideshow's play turning to a stop, in steps)
  nav_card: `<path d="M8 4.5 h8 a2.8 2.8 0 0 1 2.8 2.8 v9.4 a2.8 2.8 0 0 1 -2.8 2.8 h-8 a2.8 2.8 0 0 1 -2.8 -2.8 v-9.4 a2.8 2.8 0 0 1 2.8 -2.8 Z M12 16 C9.8 14.5 9 13.4 9 12.2 C9 11.3 9.7 10.6 10.5 10.6 C11.1 10.6 11.6 10.9 12 11.4 C12.4 10.9 12.9 10.6 13.5 10.6 C14.3 10.6 15 11.3 15 12.2 C15 13.4 14.2 14.5 12 16 Z" ${F} fill-rule="evenodd"/>`,
  nav_back: `<path d="M8.6 4.5 H16.4 a2.4 2.4 0 0 1 2.4 2.4 V17.1 a2.4 2.4 0 0 1 -2.4 2.4 H16" ${S}/>`,
  nav_hid: `<path d="M8.6 4.5 H7.6 a2.4 2.4 0 0 0 -2.4 2.4 V17.1 a2.4 2.4 0 0 0 2.4 2.4 H16" ${S}/>`,
  ...Object.fromEntries(Array.from({ length: 10 }, (_, k) => [`nav_stop${k}`, stopping((k + 1) / 10)])),
  // small ones
  search: `<circle cx="10.5" cy="10.5" r="6.3" ${S}/><path d="M15.2 15.2 L20.5 20.5" ${S} stroke-width="2.3"/>`,
  sliders: `<path d="M3.5 7 h17 M3.5 12 h17 M3.5 17 h17" ${S}/><circle cx="8" cy="7" r="2.1" ${F}/><circle cx="15.5" cy="12" r="2.1" ${F}/><circle cx="10" cy="17" r="2.1" ${F}/>`,
  sort: `<path d="M8 19 V5 M4.5 8.5 L8 5 L11.5 8.5 M16 5 V19 M12.5 15.5 L16 19 L19.5 15.5" ${S}/>`,
  back: `<path d="M15 4.5 L7.5 12 L15 19.5" ${S} stroke-width="2.4"/>`,
  heart: `<path d="M12 20 C5.5 15.5 2.8 12.4 2.8 8.7 C2.8 6 4.9 4 7.5 4 C9.4 4 11 5.1 12 6.6 C13 5.1 14.6 4 16.5 4 C19.1 4 21.2 6 21.2 8.7 C21.2 12.4 18.5 15.5 12 20 Z" ${S}/>`,
  heart_fill: `<path d="M12 20 C5.5 15.5 2.8 12.4 2.8 8.7 C2.8 6 4.9 4 7.5 4 C9.4 4 11 5.1 12 6.6 C13 5.1 14.6 4 16.5 4 C19.1 4 21.2 6 21.2 8.7 C21.2 12.4 18.5 15.5 12 20 Z" ${F}/>`,
  info: `<circle cx="12" cy="12" r="9.3" ${S}/><path d="M12 11 v6" ${S} stroke-width="2.2"/><circle cx="12" cy="7.6" r="1.25" ${F}/>`,
  plus: `<path d="M12 4.5 V19.5 M4.5 12 H19.5" ${S} stroke-width="2.3"/>`,
  check: `<path d="M4.8 12.6 L9.6 17.3 L19.2 6.8" ${Sw(2.6)}/>`,
  xmark: `<path d="M6 6 L18 18 M18 6 L6 18" ${S} stroke-width="2.3"/>`,
  more: `<circle cx="5.5" cy="12" r="1.8" ${F}/><circle cx="12" cy="12" r="1.8" ${F}/><circle cx="18.5" cy="12" r="1.8" ${F}/>`,
  film: `<rect x="3" y="4" width="18" height="16" rx="2.8" ${S}/><path d="M7.5 4 V20 M16.5 4 V20 M3 9.3 H7.5 M3 14.7 H7.5 M16.5 9.3 H21 M16.5 14.7 H21" ${S}/>`,
  book: `<path d="M12 6.5 C9.8 4.9 6.8 4.4 3 4.6 V18.6 C6.8 18.4 9.8 18.9 12 20.5 C14.2 18.9 17.2 18.4 21 18.6 V4.6 C17.2 4.4 14.2 4.9 12 6.5 Z M12 6.5 V20.5" ${S}/>`,
  wifi: `<path d="M2.6 9.2 C8 4.2 16 4.2 21.4 9.2 M5.6 12.6 C9.4 9.2 14.6 9.2 18.4 12.6 M8.7 16 C10.6 14.4 13.4 14.4 15.3 16" ${S} stroke-width="2.3"/>`,
  tag: `<path d="M3.5 4.8 V11 L12.8 20.3 L20.3 12.8 L11 3.5 H4.8 Z" ${S}/><circle cx="8" cy="8" r="1.5" ${F}/>`,
  chev_l: `<path d="M14.5 5 L7.5 12 L14.5 19" ${S} stroke-width="2.6"/>`,
  chev_r: `<path d="M9.5 5 L16.5 12 L9.5 19" ${S} stroke-width="2.6"/>`,
  loop: `<path d="M4 11.4 V10 A3.9 3.9 0 0 1 7.9 6.1 H19.2 M16.2 2.9 L19.4 6.1 L16.2 9.3 M20 12.6 V14 A3.9 3.9 0 0 1 16.1 17.9 H4.8 M7.8 14.7 L4.6 17.9 L7.8 21.1" ${S}/>`,
  refresh: `<path d="M19.5 12 A7.5 7.5 0 1 1 16.8 6.2 M17.5 2.8 V6.8 H13.5" ${S}/>`,
  // the filter and order lists, the comic reader's options (22 px)
  flame: `<path d="M12 2.8 C13.2 6.4 17.8 8.6 17.8 14 A5.8 5.8 0 0 1 6.2 14 C6.2 11.2 7.8 9.6 9 8.4 C9.2 10.4 10.1 11.6 11.2 12 C10.6 8.8 11.2 5.4 12 2.8 Z" ${S}/>`,
  // the catalogue's row headings and Night owl: a crescent moon with a star; a calendar page; a crown
  moon: `<path d="M15.6 3.6 A8.6 8.6 0 1 0 20.4 15.2 A7 7 0 0 1 15.6 3.6 Z" ${S}/><path d="M19.8 5.6 l0.5 1.1 l1.1 0.5 l-1.1 0.5 l-0.5 1.1 l-0.5 -1.1 l-1.1 -0.5 l1.1 -0.5 Z" ${F}/>`,
  calendar: `<rect x="3.2" y="4.8" width="17.6" height="15.6" rx="3" ${S}/><path d="M3.2 9.6 H20.8 M8 3 v3.4 M16 3 v3.4" ${S}/><circle cx="8" cy="13.4" r="1.1" ${F}/><circle cx="12" cy="13.4" r="1.1" ${F}/><circle cx="16" cy="13.4" r="1.1" ${F}/><circle cx="8" cy="17" r="1.1" ${F}/><circle cx="12" cy="17" r="1.1" ${F}/>`,
  crown: `<path d="M3.6 8 L7.6 12.2 L12 5.2 L16.4 12.2 L20.4 8 L18.8 17.6 H5.2 Z" ${S}/><path d="M5.6 20.2 H18.4" ${S}/><circle cx="3.6" cy="7.4" r="1.3" ${F}/><circle cx="12" cy="4.6" r="1.3" ${F}/><circle cx="20.4" cy="7.4" r="1.3" ${F}/>`,
  star: `
<path d="M12 3.2 L14.6 8.7 L20.6 9.4 L16.1 13.5 L17.3 19.5 L12 16.5 L6.7 19.5 L7.9 13.5 L3.4 9.4 L9.4 8.7 Z" ${S}/>`,
  album: `<rect x="3" y="6.5" width="18" height="13.5" rx="2.6" ${S}/><path d="M6 3.8 h12" ${S}/><path d="M7.5 15.5 l3 -3.2 l2.3 2.3 l1.6 -1.6 l2.6 2.6" ${S}/>`,
  stack: `<rect x="3" y="8.5" width="14" height="11.5" rx="2.4" ${S}/><path d="M6.5 5.5 h11 a2.5 2.5 0 0 1 2.5 2.5 v9" ${S}/>`,
  grid: `<rect x="3.5" y="3.5" width="7" height="7" rx="1.8" ${S}/><rect x="13.5" y="3.5" width="7" height="7" rx="1.8" ${S}/><rect x="3.5" y="13.5" width="7" height="7" rx="1.8" ${S}/><rect x="13.5" y="13.5" width="7" height="7" rx="1.8" ${S}/>`,
  bookmark: `<path d="M6.5 3.5 h11 v17 l-5.5 -4.2 l-5.5 4.2 Z" ${S}/>`,
  save_off: `<path d="M12 3.5 V6.6 M12 12.6 V14.5 M7.5 10 L12 14.5 L13.4 13.1 M4.5 17 V20 H18.4 M19.5 17 V17.6 M4 4 L20.6 20.6" ${S}/>`,
  save: `<path d="M12 3.5 V14.5 M7.5 10 L12 14.5 L16.5 10 M4.5 17 V20 H19.5 V17" ${S}/>`,
  eraser: `<path d="M4.2 15.2 L12.8 6.6 a2 2 0 0 1 2.8 0 l3.4 3.4 a2 2 0 0 1 0 2.8 L12 19.8 H8.8 L4.2 15.2 Z M9 10.4 L15.8 17.2 M12 19.8 H20" ${S}/>`,
  newest: `<circle cx="12" cy="12" r="8.6" ${S}/><path d="M12 7.2 V12 L15.2 14" ${S}/><circle cx="19" cy="5" r="2.6" ${F}/>`,
  oldest: `<path d="M7 3.5 h10 M7 20.5 h10 M8 3.5 C8 9 16 9 16 12 C16 15 8 15 8 20.5 M16 3.5 C16 9 8 9 8 12" ${S}/>`,
  eye: `<path d="M2.5 12 C5 7 8.3 5.2 12 5.2 C15.7 5.2 19 7 21.5 12 C19 17 15.7 18.8 12 18.8 C8.3 18.8 5 17 2.5 12 Z" ${S}/><circle cx="12" cy="12" r="3.2" ${S}/>`,
  eye_off: `<path d="M2.5 12 C5 7 8.3 5.2 12 5.2 C15.7 5.2 19 7 21.5 12 C19 17 15.7 18.8 12 18.8 C8.3 18.8 5 17 2.5 12 Z" ${S} opacity=".55"/><path d="M4 4 L20 20" ${S}/>`,
  history: `<path d="M3.8 12 A8.2 8.2 0 1 0 6.2 6.2 M3.5 3.5 V7.5 H7.5" ${S}/><path d="M12 7.8 V12 L14.8 13.8" ${S}/>`,
  hourglass: `<path d="M6.5 3.5 h11 M6.5 20.5 h11 M7.5 3.5 C7.5 9 12 9.5 12 12 C12 14.5 7.5 15 7.5 20.5 M16.5 3.5 C16.5 9 12 9.5 12 12 C12 14.5 16.5 15 16.5 20.5" ${S}/><path d="M9.5 19 h5 l-2.5 -3 Z" ${F}/>`,
  shuffle: `<path d="M3 7 h3.5 c4 0 6 10 10 10 H21 M3 17 h3.5 c1.6 0 2.8 -1.6 3.8 -3.4 M13.7 10.4 C14.7 8.6 15.9 7 17.5 7 H21 M18.5 4.5 L21 7 L18.5 9.5 M18.5 14.5 L21 17 L18.5 19.5" ${S}/>`,
  sparkle: `<path d="M11 3 Q11.8 10.2 18.5 11 Q11.8 11.8 11 19 Q10.2 11.8 3.5 11 Q10.2 10.2 11 3 Z" ${S}/><path d="M18.5 15.5 Q18.8 18.2 21 18.5 Q18.8 18.8 18.5 21 Q18.2 18.8 16 18.5 Q18.2 18.2 18.5 15.5 Z" ${F}/>`,
  pages: `<rect x="3" y="4.5" width="8" height="15" rx="1.8" ${S}/><rect x="13" y="4.5" width="8" height="15" rx="1.8" ${S}/>`,
  scroll: `<rect x="6" y="2.8" width="12" height="18.4" rx="2.2" ${S}/><path d="M6 9.5 h12 M6 15 h12" ${S}/>`,
  rotate: `<rect x="3" y="9" width="12" height="11" rx="2" ${S}/><path d="M13 3.5 A7.5 7.5 0 0 1 20.5 11 M18 8.8 L20.5 11.3 L22.8 8.6" ${S}/>`,
  swipe: `<path d="M4 12 h12 M12 7.5 L16.5 12 L12 16.5" ${S}/><path d="M19.5 5 V19" ${S} opacity=".6"/>`,
  direction: `<path d="M3.5 8 H18 M14.5 4.5 L18 8 L14.5 11.5 M20.5 16 H6 M9.5 12.5 L6 16 L9.5 19.5" ${S}/>`,
  tap: `<circle cx="12" cy="9" r="5.2" ${S} opacity=".55"/><circle cx="12" cy="9" r="2" ${F}/><path d="M12 14.5 V21 M9.2 18.4 L12 21 L14.8 18.4" ${S}/>`,
  zoom: `<circle cx="10.5" cy="10.5" r="6.5" ${S}/><path d="M15.5 15.5 L20.5 20.5 M8 10.5 h5 M10.5 8 v5" ${S}/>`,
  touchpad: `<rect x="3" y="5" width="18" height="14" rx="4" ${S}/><circle cx="9" cy="12" r="1.7" ${F}/><circle cx="15" cy="12" r="1.7" ${F}/>`,
  // the Library's "All": a bento of tiles (one tall, two small) with a sparkle in the tall one
  all: `<path d="M5.4 3 h4.2 a2.6 2.6 0 0 1 2.6 2.6 v12.8 a2.6 2.6 0 0 1 -2.6 2.6 h-4.2 a2.6 2.6 0 0 1 -2.6 -2.6 v-12.8 a2.6 2.6 0 0 1 2.6 -2.6 Z M7.5 6.8 Q8 11.3 10.6 12 Q8 12.7 7.5 17.2 Q7 12.7 4.4 12 Q7 11.3 7.5 6.8 Z" ${F} fill-rule="evenodd"/><rect x="15" y="3.4" width="6" height="7" rx="2.1" ${S}/><rect x="15" y="13.6" width="6" height="7" rx="2.1" ${S}/>`,
  // the Library's stats corner: three bars rising
  stats: `<path d="M5 20 V13.5 M12 20 V8.5 M19 20 V4" ${S} stroke-width="2.6"/>`,
  // the Browser's kinds: Clips (a rounded play mark) and Episodes (a film camera)
  clip: `<path d="M8.2 5.6 Q8.2 4 9.6 4.8 L18.6 10.6 Q20 11.5 18.6 12.4 L9.6 18.2 Q8.2 19 8.2 17.4 Z" ${S}/>`,
  camera: `<rect x="2.5" y="7" width="13" height="11" rx="2.6" ${S}/><path d="M15.5 11 L20.4 8.2 Q21.5 7.6 21.5 8.9 V16.1 Q21.5 17.4 20.4 16.8 L15.5 14 Z" ${S}/><circle cx="6.2" cy="4.6" r="2" ${S}/><circle cx="11.6" cy="4.6" r="2" ${S}/>`,
  image: `<rect x="3" y="4.5" width="18" height="15" rx="2.8" ${S}/><path d="M5.5 17 l4.5 -4.6 l3.2 3.2 l2.2 -2.2 l3.2 3.4" ${S}/><circle cx="8.6" cy="9.2" r="1.4" ${F}/>`,
  // the Browser's four kinds, filled and with more to them (the sources window's tabs at 36 px, the
  // Browser's top row at 28): Pictures, Clips, Episodes, Comics. A mask cuts the details out.
  kind_image: `<defs><mask id="m"><rect width="24" height="24" fill="#fff"/><path d="M4.6 18.7 l4.7 -5.1 l3.3 3.4 l2.5 -2.5 l3.9 4.2 Z" fill="#000"/><circle cx="8.4" cy="10.7" r="1.7" fill="#000"/></mask></defs><rect x="6" y="2.6" width="15.6" height="12.4" rx="2.6" ${F} opacity=".45"/><rect x="2.4" y="6.4" width="16.6" height="14.4" rx="2.9" ${F} mask="url(#m)"/>`,
  kind_clip: `<defs><mask id="m"><rect width="24" height="24" fill="#fff"/><path d="M9.9 7.6 Q9.9 6.3 11 6.9 L16 9.9 Q17.1 10.6 16 11.3 L11 14.3 Q9.9 14.9 9.9 13.6 Z" fill="#000"/><rect x="6.2" y="17.2" width="11.6" height="1.7" rx=".85" fill="#000"/></mask></defs><rect x="3" y="2.6" width="18" height="18.8" rx="5" ${F} mask="url(#m)"/><circle cx="10.2" cy="18.05" r="1.5" ${F}/>`,
  kind_camera: `<defs><mask id="m"><rect width="24" height="24" fill="#fff"/><circle cx="6.1" cy="5" r=".9" fill="#000"/><circle cx="11.9" cy="5" r=".9" fill="#000"/><rect x="4.6" y="11" width="7" height="1.6" rx=".8" fill="#000"/><circle cx="13.4" cy="11.8" r=".9" fill="#000"/></mask></defs><g mask="url(#m)"><circle cx="6.1" cy="5" r="2.6" ${F}/><circle cx="11.9" cy="5" r="2.6" ${F}/><rect x="2.4" y="8.2" width="13.6" height="11" rx="2.6" ${F}/></g><path d="M16.8 11.4 L20.4 9 Q21.6 8.3 21.6 9.7 V17.7 Q21.6 19.1 20.4 18.4 L16.8 16 Z" ${F}/>`,
  kind_book: `<defs><mask id="m"><rect width="24" height="24" fill="#fff"/><path d="M4.8 8.4 Q7.4 8.3 9.4 9.1 M4.8 11.4 Q7.4 11.3 9.4 12.1 M4.8 14.4 Q7.4 14.3 9.4 15.1 M14.6 9.1 Q16.6 8.3 19.2 8.4 M14.6 12.1 Q16.6 11.3 19.2 11.4" fill="none" stroke="#000" stroke-width="1.15" stroke-linecap="round"/></mask></defs><g mask="url(#m)"><path d="M11.3 6.2 C9 4.8 6.2 4.3 2.5 4.5 V18.8 C6.2 18.6 9 19.1 11.3 20.4 Z" ${F}/><path d="M12.7 6.2 C15 4.8 17.8 4.3 21.5 4.5 V18.8 C17.8 18.6 15 19.1 12.7 20.4 Z" ${F}/></g><path d="M17.6 4.6 V9.4 L18.7 8.5 L19.8 9.4 V4.5" ${F} opacity=".55"/>`,
  // a padlock: the PIN (filled, its keyhole cut through, a light along its top; the shackle a ring)
  lock: `<defs><mask id="m"><rect width="24" height="24" fill="#fff"/><path d="M12 13 a1.9 1.9 0 0 1 1.1 3.45 L13.6 19 h-3.2 l.5 -2.55 A1.9 1.9 0 0 1 12 13 Z" fill="#000"/></mask></defs><path d="M7.6 10 V7.4 a4.4 4.4 0 0 1 8.8 0 V10" ${Sw(2.2)}/><rect x="4" y="9.6" width="16" height="12" rx="3.2" ${F} mask="url(#m)"/>`,
  // the battery saver: a leaf (its vein and side veins cut out) over a battery, two bars of charge in it;
  // the battery's outline opens round the leaf
  eco: `<defs><mask id="m"><rect width="24" height="24" fill="#fff"/><path d="M4.2 18.8 Q8 15.4 8.8 7.6 M6.1 16.2 L4.2 14.4 M7.5 13.4 L5.2 11.6 M7.9 12.9 L10 12" fill="none" stroke="#000" stroke-width="1.05" stroke-linecap="round"/></mask></defs><path d="M2.8 19.6 C0.2 13.4 3.4 6.6 10 3.8 C12.4 10.6 10 17.2 2.8 19.6 Z" ${F} mask="url(#m)"/><path d="M12.6 7.2 H17.4 a2.3 2.3 0 0 1 2.3 2.3 V14.5 a2.3 2.3 0 0 1 -2.3 2.3 H9.6" ${S}/><rect x="13.4" y="9.5" width="2" height="5" rx=".7" ${F}/><rect x="16.2" y="9.5" width="2" height="5" rx=".7" ${F} opacity=".55"/><rect x="20.7" y="10.2" width="1.9" height="3.6" rx=".8" ${F}/>`,
  // the bin: a delete waiting for its Undo (a lid with a handle, a filled can with three slots cut down it)
  trash: `<defs><mask id="m"><rect width="24" height="24" fill="#fff"/><path d="M9.6 10.4 V17.6 M12 10.4 V17.6 M14.4 10.4 V17.6" stroke="#000" stroke-width="1.3" stroke-linecap="round"/></mask></defs><path d="M3.8 6.4 H20.2 M9.4 6.2 V4.6 a1.3 1.3 0 0 1 1.3 -1.3 h2.6 a1.3 1.3 0 0 1 1.3 1.3 V6.2" ${S}/><path d="M5.6 8.4 H18.4 L17.4 19.4 a2.4 2.4 0 0 1 -2.4 2.2 H9 a2.4 2.4 0 0 1 -2.4 -2.2 Z" ${F} mask="url(#m)"/>`,
  // Undo: an arrow curling back
  undo: `<path d="M8.2 8.2 H14.6 a5.2 5.2 0 0 1 0 10.4 H8.4" ${Sw(2.2)}/><path d="M11.6 4.6 L8 8.2 L11.6 11.8" ${Sw(2.2)}/>`,
  // the Settings sections' and the first start's small marks (18 px, drawn as they are in a glass
  // bubble: filled, their details cut out, so they read at that size)
  // the kinds of shows and comics, before a row's name and in the sections' bar (thinner lines: there's more to each)
  g_fantasy: `<path d="M20.8 3.2 L20.2 7.4 L9.8 17.6 L6.4 14.2 L16.6 3.8 Z M17.6 6.4 L9.4 14.6 M4.6 12.6 L11.4 19.4 M7.2 16.8 L4 20" ${Sw(1.6)}/><circle cx="3.4" cy="20.6" r="1.4" ${F}/>`,
  g_romance: `<path d="M9.4 18.6 C4.6 15.2 2.4 12.7 2.4 9.7 C2.4 7.3 4.1 5.6 6.2 5.6 C7.7 5.6 8.8 6.4 9.5 7.6 C10.2 6.4 11.4 5.6 12.8 5.6 C15 5.6 16.6 7.3 16.6 9.7 C16.6 12.7 14.3 15.2 9.4 18.6 Z" ${Sw(1.6)}/><path d="M4.9 9.6 C5 8.5 5.7 7.9 6.6 7.9" ${Sw(1.4)}/><path d="M17.9 20.6 C15.6 19 14.6 17.9 14.6 16.6 M17.9 20.6 C20.4 18.9 21.6 17.6 21.6 16 C21.6 14.7 20.7 13.8 19.6 13.8 C18.8 13.8 18.2 14.2 17.8 14.9" ${Sw(1.5)}/>`,
  g_comedy: `<path d="M6.4 9.6 C6.6 6.3 8.9 4.6 12 4.6 C15.1 4.6 17.4 6.3 17.6 9.6 C17.8 15.4 15.4 19.8 12 19.8 C8.6 19.8 6.2 15.4 6.4 9.6 Z" ${Sw(1.5)}/><path d="M6.6 8 C4.6 6.2 2.2 7.4 2.6 9.4 C1.2 10.4 1.6 12.8 3.4 13 C3.8 14.6 5.8 14.8 6.9 13.6 M17.4 8 C19.4 6.2 21.8 7.4 21.4 9.4 C22.8 10.4 22.4 12.8 20.6 13 C20.2 14.6 18.2 14.8 17.1 13.6" ${Sw(1.5)}/><circle cx="12" cy="12.2" r="1.7" ${F}/><path d="M9.3 8.2 V10 M14.7 8.2 V10 M8.8 14.9 C10.4 17.3 13.6 17.3 15.2 14.9 Z" ${Sw(1.5)}/><path d="M10.6 4.6 L12 1.8 L13.4 4.6" ${Sw(1.4)}/>`,
  g_harem: `<circle cx="12" cy="8.4" r="3.1" ${Sw(1.6)}/><path d="M6.6 20 C6.6 16.2 8.7 13.9 12 13.9 C15.3 13.9 17.4 16.2 17.4 20 Z" ${Sw(1.6)}/><path d="M7.6 11.2 A2.5 2.5 0 1 1 8.2 6.6 M4.9 18 H1.9 C1.9 15 3.5 13.2 6 13.1 M16.4 11.2 A2.5 2.5 0 1 0 15.8 6.6 M19.1 18 H22.1 C22.1 15 20.5 13.2 18 13.1" ${Sw(1.5)}/><path d="M9.6 3.6 L10.4 2 L12 3.2 L13.6 2 L14.4 3.6" ${Sw(1.3)}/>`,
  g_milf: `<path d="M7.2 2.8 H16.8 C17.6 8.6 16.2 13 12 13 C7.8 13 6.4 8.6 7.2 2.8 Z M12 13 V20.8 M8.2 21 H15.8" ${Sw(1.6)}/><path d="M7.2 7.4 C9 6.4 10.6 8.4 12.4 7.6 C14 6.9 15.2 7 16.8 7.6 C16.8 10.6 15.2 12.4 12 12.4 C8.8 12.4 7.2 10.4 7.2 7.4 Z" ${F} opacity=".7"/>`,
  g_maids: `<path d="M20.6 2.8 L12.2 11.4 M9.7 10.2 L13.6 14 L11.9 15.8 C10.5 18.6 7.7 20.9 3.2 21 C3.1 16.4 5.4 13.4 8 11.9 Z M8.1 11.8 L12 15.7 M6.1 14.4 C6.4 16 5.6 18.2 4.9 19.3 M9 15.4 C8.8 17 7.6 18.7 6.7 19.6" ${Sw(1.5)}/><path d="M18.4 14.4 V18 M16.6 16.2 H20.2" ${Sw(1.4)}/>`,
  g_vanilla: `<path d="M14 11.4 C11.8 9.2 11.8 6 14.4 3.4 C16.2 5.4 16.4 7.6 15.6 9.6 C17.4 8.2 19.6 8 21.6 9 C20.6 11.8 18.2 13.4 15.6 12.6 C17 14.2 17.2 16 16.4 17.8 C14 17 12.8 14.6 13.4 12.4 C11.2 13 9 12.4 7.8 10.6 C9.8 9.4 12 9.6 14 11.4 Z" ${Sw(1.4)}/><path d="M11 13.6 C8.2 15.6 5.4 18.2 2.6 21.2 M8 12.8 C6 14.4 3.8 16.4 2.2 18.4" ${Sw(1.7)}/>`,
  g_yuri: `<circle cx="8.4" cy="8.2" r="5" ${Sw(1.6)}/><circle cx="15.6" cy="8.2" r="5" ${Sw(1.6)}/><path d="M8.4 13.2 V21.2 M5.4 17.4 H11 M15.6 13.2 V21.2 M13 17.4 H18.6" ${Sw(1.6)}/>`,
  g_monsters: `<path d="M6.6 9.4 C6.8 5.8 9 3.8 12 3.8 C15 3.8 17.2 5.8 17.4 9.4 L22.2 7 C21.8 10.6 20 13 17.2 13.6 C16.6 17.6 14.6 20.6 12 20.6 C9.4 20.6 7.4 17.6 6.8 13.6 C4 13 2.2 10.6 1.8 7 Z" ${Sw(1.5)}/><path d="M8.7 9.4 L10.9 10.7 M15.3 9.4 L13.1 10.7 M12 11.6 L11 13.4 H13" ${Sw(1.4)}/><path d="M8.9 15.4 C10.8 16.5 13.2 16.5 15.1 15.4 M10 15.9 V14.3 M14 15.9 V14.3" ${Sw(1.4)}/>`,
  g_office: `<rect x="4.4" y="4.4" width="15.2" height="10.8" rx="1.8" ${Sw(1.6)}/><path d="M1.8 18.8 H22.2 L20.6 15.2 H3.4 Z M10 17.2 H14" ${Sw(1.5)}/><path d="M7.4 11.8 L9.8 9.2 L11.8 10.8 L15.6 7.4" ${Sw(1.4)}/>`,
  g_elves: `<path d="M3.2 20.8 L12.6 11.4 M4.9 19.1 L6.6 20.6" ${Sw(1.9)}/><path d="M15.6 3 L16.9 6.7 L20.6 8 L16.9 9.3 L15.6 13 L14.3 9.3 L10.6 8 L14.3 6.7 Z" ${Sw(1.5)}/><path d="M7.4 3.4 V6.4 M5.9 4.9 H8.9 M20 14.6 V17.6 M18.5 16.1 H21.5" ${Sw(1.4)}/><circle cx="9.4" cy="9.4" r=".9" ${F}/><circle cx="15.4" cy="17.4" r=".9" ${F}/>`,
  g_nurses: `<path d="M9 2.8 H15 V8.6 H20.8 V14.6 H15 V20.8 H9 V14.6 H3.2 V8.6 H9 Z" ${Sw(1.5)}/><path d="M12 5.4 V18.4 M14 6.6 C14 8.6 10 8.4 10 10.6 C10 12.8 14 12.4 14 14.6 C14 16.4 11.4 16.4 10.6 17.6" ${Sw(1.3)}/><circle cx="13.7" cy="6.3" r=".95" ${F}/>`,
  g_action: `<path d="M12.6 2.4 L14.2 7 L18.6 4.4 L17.4 9 L22.2 9.8 L18.2 12.6 L21.4 16.6 L16.6 16 L16.4 20.8 L12.8 17.4 L9.4 21.6 L8.6 16.8 L3.6 18.2 L6 13.8 L1.8 11.4 L6.6 9.8 L4.4 5.2 L9.4 7 Z" ${Sw(1.5)}/><path d="M12.4 9 L13.2 11 L15.4 11.6 L13.4 12.8 L13 15 L11.4 13.4 L9.2 13.6 L10.4 11.8 L9.6 9.8 L11.6 10.4 Z" ${F}/>`,
  g_supernatural: `<path d="M5 12.4 C5 7.2 7.8 4.8 12 4.8 C16.2 4.8 19 7.2 19 12.4 M7.2 10.4 C7.2 16 9.6 19.4 12 19.4 C14.4 19.4 16.8 16 16.8 10.4 M7.2 10.8 C9.2 10.6 10.4 9.4 10.8 7.8 C12 9.8 14.4 10.8 16.8 10.8 M5 12.4 C4.6 15.4 4.2 17.8 3.2 20.2 C5.4 20.2 7 19.2 8 17.6 M19 12.4 C19.4 15.4 19.8 17.8 20.8 20.2 C18.6 20.2 17 19.2 16 17.6" ${Sw(1.4)}/><path d="M8.7 12.4 C10 12 11 12.8 11.1 14.2 C9.8 14.4 8.8 13.8 8.7 12.4 Z M15.3 12.4 C14 12 13 12.8 12.9 14.2 C14.2 14.4 15.2 13.8 15.3 12.4 Z" ${F}/><path d="M11.2 16.9 H12.8 M9 5.2 C8.6 3.8 7.8 3 6.6 2.8 M15 5.2 C15.4 3.8 16.2 3 17.4 2.8" ${Sw(1.3)}/><circle cx="6" cy="2.7" r="1.2" ${F}/><circle cx="18" cy="2.7" r="1.2" ${F}/>`,
  g_horror: `<path d="M4.6 20.4 V11 C4.6 6 7.8 3 12 3 C16.2 3 19.4 6 19.4 11 V20.4 L16.9 18.2 L14.5 20.6 L12 18.2 L9.5 20.6 L7.1 18.2 Z" ${Sw(1.6)}/><ellipse cx="9.3" cy="10" rx="1.2" ry="1.7" ${F}/><ellipse cx="14.7" cy="10" rx="1.2" ry="1.7" ${F}/><ellipse cx="12" cy="14.2" rx="1.3" ry="1.6" ${Sw(1.3)}/>`,
  g_scifi: `<path d="M2.4 8.2 H4.2 V6.6 H13.4 L15.4 8.2 H18.4 V11.6 H15.4 L13.4 13.2 H9.8 L8.6 19.8 H4 L5.6 13.2 H4.2 V11.4 H2.4 Z M9.8 13.2 C10 15.4 11.4 16 13 15.4 V13.2 M7.4 8.6 V11.2 M9.8 8.6 V11.2 M12.2 8.6 V11.2" ${Sw(1.4)}/><path d="M20.2 9.9 H22.4 M19.8 7 L21.4 5.4 M19.8 12.8 L21.4 14.4" ${Sw(1.5)}/>`,
  g_webtoons: `<rect x="6.2" y="2.4" width="11.6" height="19.2" rx="2.4" ${Sw(1.6)}/><path d="M8.8 6 H15.2 V9.6 H8.8 Z M8.8 12 H15.2 M8.8 14.6 H13" ${Sw(1.4)}/><path d="M12 16.6 V19.4 M10.8 18.3 L12 19.5 L13.2 18.3" ${Sw(1.3)}/>`,
  g_manga: `<rect x="3.6" y="3" width="16.8" height="18" rx="2" ${Sw(1.6)}/><path d="M3.6 10.4 L20.4 8.4 M11 9.6 L12.8 21 M12 15.4 L20.4 14.6" ${Sw(1.5)}/><path d="M6.4 6.4 H9.2" ${Sw(1.4)}/>`,
  g_netorare: `<path d="M12 20.4 C5.6 16 2.8 12.9 2.8 9.2 C2.8 6.4 4.9 4.4 7.4 4.4 C9.3 4.4 11 5.5 12 7.2 C13 5.5 14.7 4.4 16.6 4.4 C19.1 4.4 21.2 6.4 21.2 9.2 C21.2 12.9 18.4 16 12 20.4 Z" ${Sw(1.6)}/><path d="M12 7.2 L9.8 10.4 L13.6 12.6 L10.8 15.4 L12 20.2" ${Sw(1.5)}/>`,
  g_isekai: `<path d="M12 2.6 C16.4 2.6 19 6.8 19 12 C19 17.2 16.4 21.4 12 21.4 C7.6 21.4 5 17.2 5 12 C5 6.8 7.6 2.6 12 2.6 Z" ${Sw(1.6)}/><path d="M12.4 6 C15 6.2 16 9 15.6 12.2 C15.2 15.6 12.6 17.6 10.4 16.2 C8.4 14.8 8.4 11 10.4 9.6 C12.2 8.4 13.8 10 13.2 12 C12.9 13 12.1 13.3 11.6 12.8" ${Sw(1.5)}/><path d="M2.4 6.4 V8.8 M1.2 7.6 H3.6 M21.4 15.4 V17.8 M20.2 16.6 H22.6" ${Sw(1.3)}/>`,
  g_femdom: `<path d="M3.6 17.4 L2.4 7.4 L7.6 11.4 L12 4.6 L16.4 11.4 L21.6 7.4 L20.4 17.4 Z M4.2 20.6 H19.8" ${Sw(1.6)}/><circle cx="12" cy="14.2" r="1.3" ${F}/><circle cx="7.4" cy="14.6" r=".9" ${F}/><circle cx="16.6" cy="14.6" r=".9" ${F}/>`,
  g_drama: `<path d="M2.8 4.6 C6 5.8 9.6 5.8 12.8 4.6 C13.8 11 11.8 15.4 7.8 16.6 C3.8 15.4 1.8 11 2.8 4.6 Z M14.8 8.4 C17 8.8 19 8.6 21.2 7.8 C22.2 14.2 20.2 18.4 16.2 19.6 C14.2 19 12.7 17.6 11.8 15.6" ${Sw(1.5)}/><path d="M5.4 8.6 H6.8 M8.8 8.6 H10.2 M5.6 11.4 C7 13 8.6 13 10 11.4 M15.4 11.8 H16.4 M18.4 11.6 H19.4 M15 16 C16.2 14.4 17.8 14.3 19 15.4" ${Sw(1.4)}/>`,
  sec_sliders: `<defs><mask id="m"><rect width="24" height="24" fill="#fff"/><circle cx="8.5" cy="6" r="4.6" fill="#000"/><circle cx="16" cy="12" r="4.6" fill="#000"/><circle cx="11" cy="18" r="4.6" fill="#000"/></mask></defs><g mask="url(#m)"><path d="M3 6 H21 M3 12 H21 M3 18 H21" stroke="#fff" stroke-width="2.2" stroke-linecap="round" opacity=".45"/><path d="M3 6 H8 M3 12 H15.5 M3 18 H10.5" stroke="#fff" stroke-width="2.2" stroke-linecap="round"/></g><circle cx="8.5" cy="6" r="3.1" ${F}/><circle cx="16" cy="12" r="3.1" ${F}/><circle cx="11" cy="18" r="3.1" ${F}/>`,
  sec_play: `<defs><mask id="m"><rect width="24" height="24" fill="#fff"/><path d="M10 7.6 Q10 6.4 11.1 7 L15.4 9.6 Q16.4 10.2 15.4 10.8 L11.1 13.4 Q10 14 10 12.8 Z" fill="#000"/><rect x="5.6" y="16.4" width="12.8" height="1.6" rx=".8" fill="#000" opacity=".55"/><rect x="5.6" y="16.4" width="6" height="1.6" rx=".8" fill="#000"/></mask></defs><rect x="2.6" y="3.2" width="18.8" height="17.6" rx="4.6" ${F} mask="url(#m)"/>`,
  sec_lock: `<defs><mask id="m"><rect width="24" height="24" fill="#fff"/><path d="M12 12.8 a2 2 0 0 1 1.15 3.6 L13.7 19.2 h-3.4 l.55 -2.8 A2 2 0 0 1 12 12.8 Z" fill="#000"/></mask></defs><path d="M7.4 10 V7.4 a4.6 4.6 0 0 1 9.2 0 V10" ${Sw(2.5)}/><rect x="3.6" y="9.4" width="16.8" height="12.4" rx="3.4" ${F} mask="url(#m)"/>`,
  sec_wifi: `<path d="M2.8 9.4 a13 13 0 0 1 18.4 0 M5.9 12.6 a8.6 8.6 0 0 1 12.2 0 M9 15.8 a4.2 4.2 0 0 1 6 0" ${Sw(2.5)}/><circle cx="12" cy="19.2" r="2" ${F}/>`,
  sec_photos: `<defs><mask id="m"><rect width="24" height="24" fill="#fff"/><path d="M4.6 18.7 l4.7 -5.1 l3.3 3.4 l2.5 -2.5 l3.9 4.2 Z" fill="#000"/><circle cx="8.4" cy="10.7" r="1.8" fill="#000"/></mask></defs><rect x="6" y="2.4" width="15.8" height="12.6" rx="2.8" ${F} opacity=".45"/><rect x="2.2" y="6.2" width="17" height="14.8" rx="3" ${F} mask="url(#m)"/>`,
  sec_book: `<defs><mask id="m"><rect width="24" height="24" fill="#fff"/><path d="M4.8 9 Q7.4 8.9 9.4 9.7 M4.8 12.4 Q7.4 12.3 9.4 13.1 M14.6 9.7 Q16.6 8.9 19.2 9 M14.6 13.1 Q16.6 12.3 19.2 12.4" fill="none" stroke="#000" stroke-width="1.3" stroke-linecap="round"/></mask></defs><g mask="url(#m)"><path d="M11.2 6 C8.9 4.6 6 4.1 2.2 4.3 V19 C6 18.8 8.9 19.3 11.2 20.7 Z" ${F}/><path d="M12.8 6 C15.1 4.6 18 4.1 21.8 4.3 V19 C18 18.8 15.1 19.3 12.8 20.7 Z" ${F}/></g>`,
  sec_xmark: `<defs><mask id="m"><rect width="24" height="24" fill="#fff"/><path d="M8.6 8.6 L15.4 15.4 M15.4 8.6 L8.6 15.4" stroke="#000" stroke-width="2.4" stroke-linecap="round"/></mask></defs><circle cx="12" cy="12" r="9.8" ${F} mask="url(#m)"/>`,
  sec_heart: `<defs><mask id="m"><rect width="24" height="24" fill="#fff"/><path d="M6.2 9 Q6.6 6.9 8.6 6.6" fill="none" stroke="#000" stroke-width="1.5" stroke-linecap="round" opacity=".6"/></mask></defs><path d="M12 20.6 C5.2 16 2.4 12.6 2.4 8.7 C2.4 5.8 4.6 3.6 7.4 3.6 C9.4 3.6 11 4.7 12 6.3 C13 4.7 14.6 3.6 16.6 3.6 C19.4 3.6 21.6 5.8 21.6 8.7 C21.6 12.6 18.8 16 12 20.6 Z" ${F} mask="url(#m)"/>`,
  sec_swipe: `<circle cx="12" cy="12" r="6.4" ${F} opacity=".3"/><circle cx="12" cy="12" r="3.6" ${F}/><path d="M5.8 8.2 L2.6 12 L5.8 15.8 M18.2 8.2 L21.4 12 L18.2 15.8" ${Sw(2.3)}/>`,
};

// ---- messages, Settings' rows, the health check, Drive, the viewing sizes (22 px) ----
const ray = (n, r0, r1) => Array.from({ length: n }, (_, k) => { const a = k / n * Math.PI * 2; return `M${(12 + Math.cos(a) * r0).toFixed(2)} ${(12 + Math.sin(a) * r0).toFixed(2)} L${(12 + Math.cos(a) * r1).toFixed(2)} ${(12 + Math.sin(a) * r1).toFixed(2)}`; }).join(' ');
const starPts = (cx, cy, ro, ri) => 'M' + Array.from({ length: 10 }, (_, k) => { const a = -Math.PI / 2 + k * Math.PI / 5, r = k % 2 ? ri : ro; return `${(cx + Math.cos(a) * r).toFixed(2)} ${(cy + Math.sin(a) * r).toFixed(2)}`; }).join(' L') + ' Z';
const DOC = 'M6 3 h8 l4.5 4.5 V19 a2 2 0 0 1 -2 2 H6 a2 2 0 0 1 -2 -2 V5 a2 2 0 0 1 2 -2 Z M14 3 v4.5 h4.5';
const FRAME = `<rect x="2.5" y="4.5" width="19" height="15" rx="2.6" ${S}/>`;
Object.assign(ICONS, {
  alert: `<path d="M10.3 4.6 a2 2 0 0 1 3.4 0 l7.6 13.2 a2 2 0 0 1 -1.7 3 H4.4 a2 2 0 0 1 -1.7 -3 Z" ${S}/><path d="M12 9.6 v4.6" ${Sw(2.3)}/><circle cx="12" cy="17.4" r="1.25" ${F}/>`,
  unlock: `<rect x="5" y="10.5" width="14" height="10" rx="2.6" ${S}/><path d="M8.2 10.5 V7.4 a3.9 3.9 0 0 1 7.5 -1.4" ${S}/><circle cx="12" cy="15.5" r="1.3" ${F}/>`,
  speaker: `<path d="M3.8 9.4 h3.6 L12.4 5.4 v13.2 L7.4 14.6 H3.8 Z" ${S}/><path d="M15.6 9 a4.2 4.2 0 0 1 0 6 M18.3 6.4 a7.8 7.8 0 0 1 0 11.2" ${S}/>`,
  bell: `<path d="M6 16.4 V11 a6 6 0 0 1 12 0 v5.4 l1.6 1.8 H4.4 Z" ${S}/><path d="M10 20.4 a2.2 2.2 0 0 0 4 0" ${S}/>`,
  note: `<path d="M9 18 V5.6 L19 3.6 V16" ${S}/><circle cx="6.8" cy="18" r="2.4" ${F}/><circle cx="16.8" cy="16" r="2.4" ${F}/>`,
  cloud: `<path d="M7.2 18.6 h10.3 a4 4 0 0 0 .6 -7.95 A6 6 0 0 0 6.6 9.3 A4.7 4.7 0 0 0 7.2 18.6 Z" ${S}/>`,
  key: `<circle cx="7.4" cy="12" r="4" ${S}/><path d="M11.4 12 H21 M17.4 12 v3.2 M20.4 12 v2.4" ${S}/>`,
  phone: `<rect x="6.5" y="2.8" width="11" height="18.4" rx="2.6" ${S}/><path d="M10.5 18 h3" ${S}/>`,
  stopc: `<circle cx="12" cy="12" r="9.3" ${S}/><rect x="8.6" y="8.6" width="6.8" height="6.8" rx="1.4" ${F}/>`,
  signout: `<path d="M13.5 4.5 H7 a2.5 2.5 0 0 0 -2.5 2.5 v10 a2.5 2.5 0 0 0 2.5 2.5 h6.5" ${S}/><path d="M10.5 12 H20.5 M17 8.5 L20.5 12 L17 15.5" ${S}/>`,
  calc: `<rect x="5" y="2.8" width="14" height="18.4" rx="2.8" ${S}/><rect x="8" y="5.8" width="8" height="3.6" rx="1" ${F}/>` + [[9, 13.2], [12, 13.2], [15, 13.2], [9, 17], [12, 17], [15, 17]].map(([x, y]) => `<circle cx="${x}" cy="${y}" r="1.05" ${F}/>`).join(''),
  tlock: `<rect x="2.5" y="5" width="19" height="14" rx="3" ${S}/><rect x="9" y="11.2" width="6" height="4.8" rx="1.2" ${F}/><path d="M10.2 11.2 V9.8 a1.8 1.8 0 0 1 3.6 0 V11.2" ${Sw(1.5)}/>`,
  pulse: `<path d="M2.5 12.5 H7 L9.3 7 L13 18 L15.4 11 L16.8 12.5 H21.5" ${S}/>`,
  palette: `<path d="M12 3 a9 9 0 1 0 0 18 c1.3 0 1.9 -1 1.4 -2.1 c-.6 -1.3 .3 -2.6 1.7 -2.6 H17.5 a3.6 3.6 0 0 0 3.5 -3.7 C21 7 17 3 12 3 Z" ${S}/><circle cx="7.6" cy="11.4" r="1.35" ${F}/><circle cx="9.6" cy="7.3" r="1.35" ${F}/><circle cx="14.4" cy="7.2" r="1.35" ${F}/>`,
  layers: `<path d="M12 4 L21 8.8 L12 13.6 L3 8.8 Z" ${S}/><path d="M3 12.8 L12 17.6 L21 12.8" ${S}/>`,
  convert: `<path d="M4 8.5 H18 M14.5 5 L18 8.5 L14.5 12 M20 15.5 H6 M9.5 12 L6 15.5 L9.5 19" ${S}/>`,
  folder: `<path d="M3 7.2 a2.2 2.2 0 0 1 2.2 -2.2 h4 l2 2.3 h7.6 a2.2 2.2 0 0 1 2.2 2.2 v8.3 a2.2 2.2 0 0 1 -2.2 2.2 H5.2 A2.2 2.2 0 0 1 3 15.8 Z" ${S}/>`,
  textsize: `<path d="M3.2 19 L8.4 5 L13.6 19 M5.2 14 H11.6" ${S}/><circle cx="17.6" cy="15.8" r="2.9" ${S}/><path d="M20.5 12.6 V19" ${S}/>`,
  drop: `<path d="M12 3.2 C12 3.2 5.8 10 5.8 14.2 a6.2 6.2 0 0 0 12.4 0 C18.2 10 12 3.2 12 3.2 Z" ${S}/><path d="M9 14.6 a3 3 0 0 0 3 3" ${S}/>`,
  sdcard: `<path d="M8 3 h8.5 a2 2 0 0 1 2 2 v14 a2 2 0 0 1 -2 2 h-9 a2 2 0 0 1 -2 -2 V6 Z" ${S}/><path d="M9.6 6.6 v3 M12 6.6 v3 M14.4 6.6 v3" ${S}/>`,
  glow: `<circle cx="12" cy="12" r="3.8" ${F}/><path d="${ray(8, 6.6, 9.4)}" ${S}/>`,
  hash: `<path d="M9.6 4 L7.6 20 M16.4 4 L14.4 20 M4.6 9 H20 M4 15 H19.4" ${S}/>`,
  file_x: `<path d="${DOC}" ${S}/><path d="M9.4 12.2 l4.6 4.6 M14 12.2 l-4.6 4.6" ${S}/>`,
  orphan: `<path d="${DOC}" ${S}/><path d="M9.9 11.6 a2.1 2.1 0 1 1 2.8 2 c-.5 .2 -.7 .6 -.7 1.1" ${S}/><circle cx="12" cy="17.6" r="1.1" ${F}/>`,
  ruler: `<rect x="2.5" y="8" width="19" height="8" rx="1.8" ${S}/><path d="M6.5 8 v3 M10 8 v4.5 M13.5 8 v3 M17 8 v4.5" ${S}/>`,
  vf_fit: `${FRAME}<rect x="8.6" y="6.6" width="6.8" height="10.8" rx="1" ${F}/>`,
  vf_fill: `${FRAME}<rect x="4.6" y="6.6" width="14.8" height="10.8" rx="1" ${F} opacity=".35"/><path d="M8 9.6 L5.6 7.6 M16 9.6 L18.4 7.6 M8 14.4 L5.6 16.4 M16 14.4 L18.4 16.4" ${Sw(1.6)}/>`,
  vf_orig: `${FRAME}<rect x="9.6" y="9.6" width="4.8" height="4.8" rx=".8" ${F}/>`,
  vf_width: `${FRAME}<rect x="4.6" y="9" width="14.8" height="6" rx="1" ${F}/>`,
  vf_stretch: `${FRAME}<rect x="4.6" y="6.6" width="14.8" height="10.8" rx="1" ${F} opacity=".35"/><path d="M6.6 12 H17.4 M9 9.8 L6.6 12 L9 14.2 M15 9.8 L17.4 12 L15 14.2" ${Sw(1.6)}/>`,
  vo_land: `<rect x="2.5" y="6.5" width="19" height="11" rx="2.6" ${S}/><circle cx="18.4" cy="12" r="1" ${F}/>`,
  vo_port: `<rect x="6.5" y="2.5" width="11" height="19" rx="2.6" ${S}/><circle cx="12" cy="18.4" r="1" ${F}/>`,
});
// ---- the big marks of empty screens (56 px, thin strokes) ----
const T = Sw(1.15);
Object.assign(ICONS, {
  big_search: `<circle cx="10.5" cy="10.5" r="6.3" ${T}/><path d="M15.2 15.2 L20.5 20.5" ${Sw(1.6)}/><path d="M7.6 8.6 a3.4 3.4 0 0 1 2.6 -1.8" ${T} opacity=".6"/>`,
  big_heart: `<path d="M12 20 C5.5 15.5 2.8 12.4 2.8 8.7 C2.8 6 4.9 4 7.5 4 C9.4 4 11 5.1 12 6.6 C13 5.1 14.6 4 16.5 4 C19.1 4 21.2 6 21.2 8.7 C21.2 12.4 18.5 15.5 12 20 Z" ${T}/><path d="M6 8.4 a2 2 0 0 1 1.8 -1.9" ${T} opacity=".6"/>`,
  big_check: `<circle cx="12" cy="12" r="9.3" ${T}/><path d="M7.6 12.3 L10.6 15.2 L16.6 9" ${Sw(1.5)}/>`,
  big_stack: `<rect x="7" y="3" width="13" height="13" rx="2.4" ${T} opacity=".55"/><rect x="4" y="7" width="13" height="13" rx="2.4" ${T}/><path d="M6.6 17.4 l3 -3 l2.2 2.2 l1.6 -1.6 l2 2" ${T}/>`,
  big_tray: `<path d="M3 13.5 L5.6 5.6 a1.6 1.6 0 0 1 1.5 -1.1 h9.8 a1.6 1.6 0 0 1 1.5 1.1 L21 13.5 V18 a2 2 0 0 1 -2 2 H5 a2 2 0 0 1 -2 -2 Z" ${T}/><path d="M3 13.5 h5 l1.4 2.4 h5.2 l1.4 -2.4 h5" ${T}/>`,
  big_book: `<path d="M12 6.5 C9.8 4.9 6.8 4.4 3 4.6 V18.6 C6.8 18.4 9.8 18.9 12 20.5 C14.2 18.9 17.2 18.4 21 18.6 V4.6 C17.2 4.4 14.2 4.9 12 6.5 Z M12 6.5 V20.5" ${T}/>`,
});
// ---- a vault's own folder in the picker: six designs, tinted with its colour (40 px; 72 px for the
// chooser's preview). Filled, their details cut out ----
const FOLD = 'M2.5 6.5 a2.3 2.3 0 0 1 2.3 -2.3 h4.6 l2.2 2.4 h7.6 a2.3 2.3 0 0 1 2.3 2.3 v9.8 a2.3 2.3 0 0 1 -2.3 2.3 H4.8 a2.3 2.3 0 0 1 -2.3 -2.3 Z';
const cut = (inner) => `<defs><mask id="m"><rect width="24" height="24" fill="#fff"/>${inner}</mask></defs>`;
const LIP = '<path d="M2.5 9.4 H21.5" stroke="#000" stroke-width="1.1"/>';
const FDS = {
  fd_classic: `${cut(LIP)}<path d="${FOLD}" ${F} mask="url(#m)"/>`,
  fd_round: `<path d="M2.5 6.6 a2.4 2.4 0 0 1 2.4 -2.4 h4.4 l2.2 2.2 h7.6 a2.4 2.4 0 0 1 2.4 2.4 v3 H2.5 Z" ${F} opacity=".55"/><rect x="2.5" y="8.6" width="19" height="11.6" rx="3.4" ${F}/><rect x="4.5" y="9.6" width="15" height="2.6" rx="1.3" fill="#fff" opacity=".35"/>`,
  fd_open: `<path d="M2.5 6.5 a2.3 2.3 0 0 1 2.3 -2.3 h4.6 l2.2 2.4 h6.6 a2.3 2.3 0 0 1 2.3 2.3 v.8 H2.5 Z" ${F} opacity=".5"/><path d="M5.6 9.6 H21.9 a1.1 1.1 0 0 1 1 1.5 L20.3 19 a1.7 1.7 0 0 1 -1.6 1.2 H3.2 a1.1 1.1 0 0 1 -1 -1.5 L4 10.8 a1.7 1.7 0 0 1 1.6 -1.2 Z" ${F}/>`,
  fd_heart: `${cut(LIP + '<path d="M12 17.6 C9 15.6 8 14.3 8 12.9 C8 11.9 8.8 11.1 9.8 11.1 C10.7 11.1 11.4 11.6 12 12.3 C12.6 11.6 13.3 11.1 14.2 11.1 C15.2 11.1 16 11.9 16 12.9 C16 14.3 15 15.6 12 17.6 Z" fill="#000"/>')}<path d="${FOLD}" ${F} mask="url(#m)"/>`,
  fd_star: `${cut(LIP + `<path d="${starPts(12, 14.2, 4, 1.7)}" fill="#000" stroke="#000" stroke-width=".5" stroke-linejoin="round"/>`)}<path d="${FOLD}" ${F} mask="url(#m)"/>`,
  fd_stack: `<path d="${FOLD}" ${F} opacity=".42" transform="translate(1.6 -1.9) scale(.93)"/>${cut('<path d="M2.5 11 H19.8" stroke="#000" stroke-width="1.1"/>')}<path d="${FOLD}" ${F} mask="url(#m)" transform="translate(0 1.4) scale(.92)"/>`,
};
for (const [k, v] of Object.entries(FDS)) { ICONS[k] = v; ICONS[k + '_l'] = v; }
for (const k of ['kind_image', 'kind_clip', 'kind_camera', 'kind_book']) ICONS[k + '_l'] = ICONS[k];
// (the heart of the big ones, a tap's and the PIN pad's: rounder, filling its square)
ICONS.heart_big = `<path d="M12 23.9 C11.49 20.14 1.31 15.29 1.31 10.5 C1.31 7.39 3.37 4.82 6.74 4.82 C8.85 4.82 10.39 5.51 12 8.63 C13.61 5.51 15.15 4.82 17.26 4.82 C20.63 4.82 22.69 7.39 22.69 10.5 C22.69 15.29 12.51 20.14 12 23.9 Z" ${F}/>`;
// (the size each is drawn at when nothing else is said: 24 for most)
// ---- a video that's heavy going for the Vita: a turtle (20 px), its body and the shell over it, a green each ----
ICONS.turtle = `<defs><mask id="m"><rect width="24" height="24" fill="#fff"/><circle cx="21" cy="9.6" r=".9" fill="#000"/></mask></defs><g ${F} mask="url(#m)"><ellipse cx="20.1" cy="9.9" rx="3.2" ry="3"/><path d="M15 16.4 V12.6 Q17.6 12.4 17.7 9.4 L23.1 11 Q21.9 16.4 17.4 16.4 Z"/><rect x="3.5" y="14" width="4.5" height="6.2" rx="2"/><rect x="11.9" y="14" width="4.5" height="6.2" rx="2"/><path d="M3.2 13 L.3 17 L4 16.8 Z"/><path d="M2.9 15.4 C2.9 9.6 5.8 5.6 10.1 5.6 C14.4 5.6 17.3 9.6 17.3 15.4 Z"/></g>`;
ICONS.turtle_shell = `<defs><mask id="m"><rect width="24" height="24" fill="#fff"/><g fill="none" stroke="#000"><path d="M10.1 7.5 L13.1 9.2 V12.5 L10.1 14.2 L7.1 12.5 V9.2 Z" stroke-width="1.05" stroke-linejoin="round"/><path d="M7.1 9.2 L5.2 8.1 M13.1 9.2 L15 8.1 M7.1 12.5 L4.6 13.9 M13.1 12.5 L15.6 13.9" stroke-width=".95"/></g></mask></defs><path d="M1.8 16 C1.8 9.2 5.3 4.6 10.1 4.6 C14.9 4.6 18.4 9.2 18.4 16 Z" ${F} mask="url(#m)"/>`;

// ---- Milked: a thick heart of glass, what's in it swaying, over the rim in a long drip and falling. Whole, and its pieces (src/app/milk.c) ----
const MH = 'M12 20 C5.5 15.5 2.8 12.4 2.8 8.7 C2.8 6 4.9 4 7.5 4 C9.4 4 11 5.1 12 6.6 C13 5.1 14.6 4 16.5 4 C19.1 4 21.2 6 21.2 8.7 C21.2 12.4 18.5 15.5 12 20 Z';
const MT = 'transform="translate(.84 1.2) scale(.93)"';
// (the drip: narrow where it comes out, round and heavy at its end)
const DRIP = 'M16.7 12.6 a1.2 1.2 0 0 1 2.4 0 C19.1 15 19.2 16.4 19.6 18.6 A1.75 1.75 0 1 1 16.2 18.6 C16.6 16.4 16.7 15 16.7 12.6 Z';
ICONS.milk_glass = `<g ${MT}><path d="${MH}" ${Sw(2.4)}/></g>`;
ICONS.milk_in = `<g ${MT}><path d="${MH}" ${F}/></g>`;
ICONS.milk_run = `<path d="${DRIP}" ${F}/>`;
ICONS.milk_drop = `<path d="M12 3 C14.6 7.6 17.6 11 17.6 14.6 a5.6 5.6 0 0 1 -11.2 0 C6.4 11 9.4 7.6 12 3 Z" ${F}/>`;
ICONS.milked = `<defs><mask id="m"><rect x="-2" y="-2" width="28" height="28" fill="#fff"/><path d="${DRIP}" fill="#000" stroke="#000" stroke-width="2"/></mask><mask id="n"><path ${MT} d="${MH}" fill="#fff" stroke="#000" stroke-width="4"/></mask></defs><g mask="url(#m)"><g ${MT}><path d="${MH}" ${Sw(1.9)}/></g></g><path mask="url(#n)" d="M2 10.4 C5 7.6 8.2 7.8 11 10 S17.4 12.2 22 7.4 V22 H2 Z" ${F}/><path d="${DRIP}" ${F}/><path d="M17.9 21.4 c.7 1 1 1.4 1 1.8 a1 .9 0 0 1 -2 0 c0 -.4 .3 -.8 1 -1.8 Z" ${F}/>`;

const SIZE = { heart_big: 96, milk_glass: 48, milk_in: 48, milk_run: 48, milk_drop: 24, turtle: 20, turtle_shell: 20 };
for (const k of ['library', 'library_fill', 'photos', 'photos_fill', 'compass', 'compass_fill', 'play', 'play_fill', 'gear', 'gear_fill', 'nav_card', 'nav_back', 'nav_hid', ...Array.from({ length: 10 }, (_, k) => `nav_stop${k}`)]) SIZE[k] = 30; // (the tab bar's)
for (const k of Object.keys(ICONS)) {
  if (k.startsWith('big_')) SIZE[k] = 56;
  if (k.startsWith('sec_')) SIZE[k] = 18;
  if (k.startsWith('g_')) SIZE[k] = 22;
  if (k.startsWith('fd_')) SIZE[k] = k.endsWith('_l') ? 72 : 40;
  if (k.startsWith('kind_')) SIZE[k] = k.endsWith('_l') ? 36 : 30;
}

// ---- the sheet ----
const CELL = 96, COLS = 12;
const names = Object.keys(ICONS).sort(), drawn = [...new Set(names.map((n) => ICONS[n]))];
const w = COLS * CELL, h = Math.ceil(drawn.length / COLS) * CELL;
const browser = await chromium.launch();
const page = await browser.newPage({ viewport: { width: w, height: h } });
await page.setContent('<body style="margin:0;background:#000">' + drawn.map((d, k) =>
  // (a mask is found by its id: each icon's own)
  `<svg style="position:absolute;left:${(k % COLS) * CELL}px;top:${Math.floor(k / COLS) * CELL}px" xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" width="${CELL}" height="${CELL}">${d.replaceAll('id="m"', `id="m${k}"`).replaceAll('url(#m)', `url(#m${k})`)}</svg>`).join('') + '</body>');
const shot = await page.screenshot();
await browser.close();

// (white on black: a pixel's brightness is how much of it is covered. Kept as a grey PNG, a third the size)
const chunks = [];
let ihdr;
for (let at = 8; at < shot.length;) {
  const n = shot.readUInt32BE(at), type = shot.toString('latin1', at + 4, at + 8), body = shot.subarray(at + 8, at + 8 + n);
  if (type === 'IHDR') ihdr = body;
  if (type === 'IDAT') chunks.push(body);
  at += n + 12;
}
const bpp = ihdr[9] === 6 ? 4 : 3, raw = inflateSync(Buffer.concat(chunks)), px = Buffer.alloc(w * h * bpp);
if (ihdr.readUInt32BE(0) !== w || ihdr.readUInt32BE(4) !== h || ihdr[8] !== 8 || (ihdr[9] !== 6 && ihdr[9] !== 2)) throw new Error('an unexpected screenshot');
for (let y = 0; y < h; y++) {
  const f = raw[y * (w * bpp + 1)];
  for (let x = 0; x < w * bpp; x++) {
    const v = raw[y * (w * bpp + 1) + 1 + x], a = x >= bpp ? px[y * w * bpp + x - bpp] : 0, b = y ? px[(y - 1) * w * bpp + x] : 0, c = x >= bpp && y ? px[(y - 1) * w * bpp + x - bpp] : 0;
    const p = a + b - c, pa = Math.abs(p - a), pb = Math.abs(p - b), pc = Math.abs(p - c);
    px[y * w * bpp + x] = v + [0, a, b, (a + b) >> 1, pa <= pb && pa <= pc ? a : pb <= pc ? b : c][f];
  }
}
const grey = Buffer.alloc((w + 1) * h);
for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
  const v = px[(y * w + x) * bpp], up = y ? px[((y - 1) * w + x) * bpp] : 0;
  if (x === 0) grey[y * (w + 1)] = 2; // (each row as what changed from the one above)
  grey[y * (w + 1) + 1 + x] = v - up;
}
const crcs = Array.from({ length: 256 }, (_, n) => { for (let k = 0; k < 8; k++) n = n & 1 ? 0xedb88320 ^ (n >>> 1) : n >>> 1; return n >>> 0; });
const chunk = (type, body) => {
  const t = Buffer.concat([Buffer.from(type, 'latin1'), body]), n = Buffer.alloc(4), c = Buffer.alloc(4);
  let crc = 0xffffffff;
  for (const v of t) crc = crcs[(crc ^ v) & 255] ^ (crc >>> 8);
  n.writeUInt32BE(body.length); c.writeUInt32BE((crc ^ 0xffffffff) >>> 0);
  return Buffer.concat([n, t, c]);
};
const head = Buffer.alloc(13);
head.writeUInt32BE(w, 0); head.writeUInt32BE(h, 4); head[8] = 8; // (8 bits, grey)
writeFileSync(join(root, 'ui', 'icons.png'), Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', head), chunk('IDAT', deflateSync(grey, { level: 9 })), chunk('IEND', Buffer.alloc(0))]));

writeFileSync(join(root, 'src', 'app', 'icon_table.h'), `// Made by tools/make-ui-icons.mjs, with ui/icons.png: each icon's name, the size it's drawn at when nothing
// else is said, and its cell in the sheet (ICON_CELL px, ICON_COLS to a row). In order of their names.
#define ICON_CELL ${CELL}
#define ICON_COLS ${COLS}
#define ICON_CELLS ${drawn.length}
static const struct { const char *name; unsigned char px, cell; } ICONS[] = {
${names.map((n) => `  {"${n}", ${SIZE[n] || 24}, ${drawn.indexOf(ICONS[n])}},`).join('\n')}
};
#define NICONS ((int)(sizeof ICONS / sizeof *ICONS))
`);
console.log(`${names.length} icons, ${drawn.length} drawings in ui/icons.png`);
