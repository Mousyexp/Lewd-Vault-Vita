// The page that takes a Google Drive key (tools/drive_page.html) in Chromium against stand_in.py, or the app itself: the key
// pasted, swapped, from Google's file, a wrong one, a wrong code, how the sign-in goes, no from Google and again, the page
// thrown away meanwhile (as phones do). node key_test.mjs <playwright module> <url> <dir> [the Vita's code, 123456]
import fs from 'fs';
import path from 'path';
const [pw, url, dir, pair = '123456'] = process.argv.slice(2);
const pwm = await import(pw), chromium = pwm.chromium || pwm.default.chromium;
let fails = 0;
const check = (ok, what) => { if (!ok) { console.log('FAIL ' + what); fails++; } };
const ID = '123-standin.apps.googleusercontent.com', SECRET = 'GOCSPX-not-a-key';
const b = await chromium.launch(), errs = [], went = [];
const ctx = await b.newContext({ viewport: { width: 390, height: 780 }, deviceScaleFactor: 2, hasTouch: true, isMobile: true });
await ctx.grantPermissions(['clipboard-read', 'clipboard-write'], { origin: new URL(url).origin });
await ctx.route(/^https:/, r => { went.push(r.request().url()); return r.fulfill({ contentType: 'text/html', body: 'Google' }); }); // (no real Google)
const open = async at => { const p = await ctx.newPage(); p.on('pageerror', e => errs.push(e.message)); await p.goto(at); return p; };
let shots = 0;
const shot = async p => { if (process.env.SHOTS) await p.screenshot({ path: path.join(process.env.SHOTS, `key-${++shots}.png`), fullPage: true }); };
const until = async (p, f, ms = 8000) => { for (let t = 0; t < ms; t += 100) { if (await f()) return true; await p.waitForTimeout(100); } return false; };
const says = async p => (await p.textContent('#msg')).trim();
const both = async p => [await p.inputValue('#id'), await p.inputValue('#secret')];
const ours = v => v[0] === ID && v[1] === SECRET;

let p = await open(url);
await p.waitForTimeout(400);
check(await p.isVisible('#pair'), 'without the code in its address it asks for it');
check(await p.evaluate(() => document.documentElement.scrollWidth <= innerWidth), 'it fits a phone');
await shot(p);
// its links open beside it, and what's been done is marked
const n = (await p.$$('#steps a')).length;
check(n >= 5, `${n} steps with a link`);
for (let k = 0; k < 2; k++) { const [tab] = await Promise.all([ctx.waitForEvent('page'), (await p.$$('#steps a'))[k].click()]); await tab.waitForLoadState(); await tab.close(); }
await p.waitForTimeout(600);
check(went.length === 2 && went.every(u => u.startsWith('https://console.cloud.google.com/')), 'they go to Google: ' + went.join(' '));
check((await p.$$('#steps li.did')).length === 2 && (await p.$$('#steps li.now')).length === 1, 'the steps done are marked');
// the key, however it's put in
await p.fill('#id', `Client ID ${ID} Client secret ${SECRET}`);
check(ours(await both(p)), 'both pasted into one field');
await p.fill('#id', ''); await p.fill('#secret', '');
await p.fill('#id', SECRET); await p.fill('#secret', ID);
check(ours(await both(p)), 'put in the wrong way round: ' + await both(p));
await p.fill('#id', ''); await p.fill('#secret', '');
const file = path.join(dir, 'client_secret.json');
fs.writeFileSync(file, JSON.stringify({ installed: { client_id: ID, project_id: 'mine', client_secret: SECRET } }));
await p.setInputFiles('#file', file);
check(await until(p, async () => ours(await both(p))), "from Google's file: " + await says(p));
fs.writeFileSync(file, 'something else');
await p.setInputFiles('#file', file);
check(await until(p, async () => (await says(p)).includes('no key in that file')), 'another file: ' + await says(p));
// what can't be right isn't sent
await p.fill('#id', 'nobody@example.com'); await p.click('#save');
check((await says(p)).includes('no Client ID'), 'an odd ID: ' + await says(p));
await p.fill('#id', ID); await p.fill('#secret', ''); await p.click('#save');
check((await says(p)).includes('secret is missing'), 'no secret: ' + await says(p));
await p.fill('#secret', SECRET); await p.click('#save');
check((await says(p)).includes('6 digits'), 'no code: ' + await says(p));
await p.fill('#code', pair === '000000' ? '111111' : '000000'); await p.click('#save');
check(await until(p, async () => /wrong/i.test(await says(p))) && await p.isVisible('#pair'), 'a wrong code: ' + await says(p));
check(!(await p.isVisible('#sign')), 'nothing goes on with a wrong code');
await shot(p);
// thrown away: what was filled in is there again
await p.reload();
check(ours(await both(p)) && (await p.$$('#steps li.did')).length === 2, 'filled in still after a reload: ' + await both(p));
// saved: Google's asked, and says no; then again
const google = async v => { if (process.env.MOCK) await fetch(`${process.env.MOCK}/debug/google?key=${v}`); };
await google(0);
await p.fill('#code', pair.slice(0, 3) + ' ' + pair.slice(3)); await p.click('#save');
check(await until(p, () => p.isVisible('#sign')), 'how it goes is shown: ' + await says(p));
check(await until(p, async () => (await p.$('#again')) !== null, 20000), 'Google said no');
await shot(p);
await google(1);
await p.click('#again');
check(await until(p, async () => (await p.$('#go')) !== null, 15000), 'the code is shown');
check((await p.textContent('.code')).trim() === 'WXYZ-ABCD' && !(await p.isVisible('#how')), 'it is the one: ' + await p.textContent('#sign'));
await shot(p);
// thrown away in the middle of it, and opened by the address in the QR code
const q = await open(`${url}?code=${pair}`);
check(await until(q, async () => (await q.$('#go')) !== null, 3000), 'another one goes on where it is');
await q.close();
if (await p.$('#go')) {
  const [tab] = await Promise.all([ctx.waitForEvent('page'), p.click('#go')]);
  await tab.waitForLoadState();
  check(tab.url().startsWith('https://www.google.com/device'), "it opens Google's page: " + tab.url());
  await tab.close();
  await p.bringToFront();
  check(await p.evaluate(() => navigator.clipboard.readText()) === 'WXYZ-ABCD', 'the code is copied');
}
check(await until(p, async () => /signed in/.test(await p.textContent('#sign')), 30000), 'signed in: ' + await p.textContent('#sign'));
check(await p.evaluate(() => !sessionStorage.getItem('secret') && !sessionStorage.getItem('id')), "the key isn't kept here");
await shot(p);
check(!errs.length, 'no errors on the page: ' + errs.join('; '));
await b.close();
console.log(fails ? `key page: ${fails} failed` : 'key page: all passed');
process.exit(fails ? 1 : 0);
