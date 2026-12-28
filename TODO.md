# To do: hand-over

For whoever goes on with this branch (`claude/trusting-heisenberg-5s4jvx`) without having seen the work so far.
Delete this file when the branch is merged. `AGENTS.md` has the rules, `docs/GUIDE.md` how the app works; read both
first. State of 2026-12-28.

## Where things stand

The owner tried the previous version (`main`) on a real Vita and sent one long list of wishes. All of them are coded on
this branch; what's left is checking, the guide, the builds and handing over the VPK. Nothing on this branch has run on a
real Vita, nor been built for one or run in the emulator since `main`.

Commits since `main`, oldest first:

1. Library and previews: previews of 12 s with no crossfade, kept on the card, made only once the thumbnails are there;
   the held item's menu; rows for Continue watching / reading; evener card shapes; quicker D-pad and stick; the LiveArea's
   heart; Settings' girl; the Wi-Fi check; the hold for 2x; loops at once.
2. Player: videos that state too low an H.264 level, or that the system player never shows (Hentaigasm).
3. Episodes: wide pictures fetched beforehand, sharp banners, upright cards in the sections, line icons, the window for Play.
4. Six more sources, their speed measured, the fastest first; sources that don't answer go to the end, still on.
5. Comics: the next source by itself in the reader, tall strips cut, page edges, no sounds while reading.
6. Debrid: torrents by the user's own TorBox or Real-Debrid key.

## To do, in this order

### 1. Debrid: finish checking
- [ ] Code: `src/core/debrid.c` (both services), `BK_DEBRID` in `src/core/booru.c` (the list's reader, `lv_torrent_name`,
      `lv_torrent_never`), `ef_ready` in `src/screens/episodes.c`, the key in `src/screens/vbrowse.c` (`debrid_key_*`),
      `src/screens/ep_sources.c`, `src/screens/wifi.c`, `tools/wifi_page.html` (after a change:
      `python3 tools/embed-wifi-page.py`).
- [ ] `tests/debrid_test.c` passes (made-up services). Still to be seen on screen: the row in the sources' window with
      and without a key, a show played through it, and the message while the service is still fetching a torrent.
- [ ] Many torrents are MKV with HEVC at 1080p, which the Vita converts first: the list puts 720p and H.264 ahead.
- [ ] It has never met a real account. Say so to the owner; ask them to try it.
- [ ] Add `torrents_parse` and `lv_strips_cut` to `tests/scarce_read_test.c` (memory failing).

### 2. The whole test round
- [ ] `sh tests/run.sh` (all parts: vault, readers, fuzz, images, player, buffer, net, stream, drive, wifi). Since `main`
      only the core, reader, image, net and comics' page tests have been run; player, buffer, fuzz, stream, drive and
      wifi haven't.
- [ ] Never skip or switch off a test to get it green.

### 3. The guide (`docs/GUIDE.md`), short and true
- [ ] Previews: no crossfade, about 12 s of a video in the Library and 7.5 s in the Browser, kept on the card.
- [ ] The held item's menu; the finger held on the right half for 2x; the Library's rows (`src/screens/carry_on.c`), the
      favourites' All; names when the Browser's kind changes.
- [ ] Episodes: `src/screens/ep_play.c` (the window for Play), `src/screens/ep_sources.c` (order, speed check, Fastest
      first), searching by all of a show's names, three sources at a time, silent sources to the end, `CARD_SITES`,
      Debrid and where its key is kept.
- [ ] Comics: the reader's hop to the next source, strips measured (first 6 KB) and cut, no sounds while reading.
- [ ] The files' list at its end, and `AGENTS.md`'s list of tests (`debrid`).

### 4. Builds
- [ ] Run `.github/workflows/vita.yml` on this branch, then `.github/workflows/screenshots.yml` (the emulator); fix what
      fails. Look at the screenshots.
- [ ] The VPK must hold no Google key (`tests/run.sh` looks for one).

### 5. Hand over
- [ ] Send the owner `LewdVault.vpk`, with an honest list of what couldn't be done (below), and that it's untested on a
      real Vita.
- [ ] Push only to this branch. `main`, a pull request or a new release only when the owner asks.

## What to tell the owner

- **Previews 10x faster: not reached.** Measured on ten videos at a simulated 20 Mbit/s: all moving after 3.9 s instead of
  7.9 s, 16.0 MB instead of 21.9. Why not more: boorus have no smaller copy of a video, so ten first moments are about
  2 MB and ten whole previews about 11 MB, which alone is 2.3 s at 40 Mbit/s; and the Vita has one decoder for all of them.
  Their 40 seconds couldn't be reproduced.
- **A preview of the episode on the chosen poster: not done**, as the video would have to be found on a source first. The
  wide picture is there at once instead.
- **Hentaigasm:** its newest entries are often only trailers of 1 or 2 minutes.
- **"Couldn't be read" on MangaDistrict:** its pages are strips up to 10,000 pixels tall that don't say so.
- **Comics' sources** are ordered by speed only when "Fastest first" is switched on.
- **Sites asked for that can't be used:**
  - behind a browser check: hentai222.com, hentaicity.it.com, hentaifreak.org, oppai.stream;
  - the player guards its file: r34tube.com, uncensoredhentai.xxx, hentaiyes.com, hentaifox.tv, zhentube.com,
    hentaitube.online, hentais.tube, watchhentai.net, hentaiastra.com, e-hentaiplay.com, underhentai.net;
  - streams in HLS pieces, which the player doesn't play: hanimu.tv, hent-tv.com, hentaverse.com, hentai.yoga;
  - no video of its own to stream: okioto.net, xanimeporn.com, h-suki.com, fapforfun.net;
  - hentaidb.xyz: used as the catalogue; as a video source left out, its rules bar automated downloads.
  - Added: HentaiSea, AnimeSex, HentaiPlay, Hentai Uncensored, HentaiPRN (slow, so off), Rule34s. MioHentai was there.

## Standing wishes of the owner

- Short and strict answers; ask when something's unclear; a percentage now and then during long work.
- Never load the next video ahead, nor suggest it. The video being watched comes first.
- No Google key in the repository or in a build: everyone enters their own in the app.
- The filter for anything involving minors is always on, for every source, and can't be switched off. Other categories
  aren't hidden: the owner does that by hand.
- Nothing below 60 pictures a second in the interface, and an animation for whatever changes.
- Clips aren't in Continue watching; they loop, and start from the beginning unless they're over a minute long.
- Offered, not answered yet: publishing as v1.1; new screenshots in the README (they show the old look).
