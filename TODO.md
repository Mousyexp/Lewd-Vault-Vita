# To do: hand-over

For whoever goes on with this branch (`claude/zen-volta-ok8ova`, which has all of `claude/trusting-heisenberg-5s4jvx`)
without having seen the work so far.
Delete this file when the branch is merged. `AGENTS.md` has the rules, `docs/GUIDE.md` how the app works; read both
first. State of 2026-12-31.

## Where things stand

The owner tried the previous version (`main`) on a real Vita and sent one long list of wishes. All of them are coded on
this branch, built by CI, and tried in the emulator. Nothing on it has run on a real Vita yet.

Commits since `main`, oldest first:

1. Library and previews: previews of 12 s with no crossfade, kept on the card, made only once the thumbnails are there;
   the held item's menu; rows for Continue watching / reading; evener card shapes; quicker D-pad and stick; the LiveArea's
   heart; Settings' girl; the Wi-Fi check; the hold for 2x; loops at once.
2. Player: videos that state too low an H.264 level, or that the system player never shows (Hentaigasm).
3. Episodes: wide pictures fetched beforehand, sharp banners, upright cards in the sections, line icons, the window for Play.
4. Six more sources, their speed measured, the fastest first; sources that don't answer go to the end, still on.
5. Comics: the next source by itself in the reader, tall strips cut, page edges, no sounds while reading.
6. Debrid: torrents by the user's own account's key (five services by now: 10).
7. The Vita's buttons drawn as they are in every hint; Check speed and the sites added by hand put right.
8. Episodes' sources reviewed and measured: Hentai Moon's episodes numbered right, pages that check the browser said to be
   that, four searches a source at most, speed weighed by how much a source has, HentaiOcean on at first.
9. Clips: the cards' previews made from the first KB of each video, in memory (`src/media/heads.c`), the next cards' too.
10. Debrid locked and labelled until its API key is there (`src/screens/debrid_ui.c`): one window for the key, which is
    checked with the service; a torrent that has to be fetched first is waited for, with how far it is.
11. Google Drive: a deleted item that came back after a stopped sync (`about` in `src/core/fold.c`).
12. **Best order** for the episode and comic sources (`best_ask` in `src/screens/ep_sources.c`), in their lists and in the Browser's
    first window: five steps, what most won't need folded away (a source chosen by hand, Debrid's key, the pictures' order). How much of the catalogue the comic sites have was measured for it.
    AsmHentai searched for in English found nothing: its own English list, and each book's language, now.
13. **Hide AI-made**, a switch in the Browser's Filter (off to begin with; it was always hidden before). A page of which everything is
    left out no longer ends a list, nor makes its site look like one that doesn't answer (`lv_left_out`, `lv_ms_left_out`).
14. Under every "Debrid": the torrent the episode truly comes from (`lv_torrent_from` in `src/core/booru.c`): its site, who put it
    there, how sharp it is, how many share it.
15. Episodes' pictures, and only those, from three places (AniList, hstream.moe, HentaiMama: `src/screens/shows.c`); the next
    banner is made ahead.
16. The Library's cards and moving previews are there before they're wanted (`src/core/shelf.c`, `src/app/ahead.c`); the cards'
    wave when the grid's filled anew is over in a fifth of a second.
17. A rare crash at the start, there in every version before: two threads opening files at the same moment could get the same one
    from the C library, which doesn't lock its list. It does now (`src/core/files.c`, by the linker's `--wrap`). The test kit's
    **Locks: six threads** tries it.
18. A second one, also there before: more decoded pictures at once than their list had places for, as a vault opened (`done_put` and
    `done_back` in `src/app/ahead.c`; tried by `tests/ahead_test.c`). The Library's quicker cards had made it likelier.
19. **Every kind of video at its own full rate.** What's bigger than the
    screen is made smaller as it leaves the decoder (`src/media/less.h`), older kinds aren't decoded at full size, and
    HEVC and ten-bit H.264 have NEON code of our own in FFmpeg (`tools/ffmpeg`). 35 more kinds of video and 32 of sound open.
20. **An FLV, MPG or TS that starts at 0** held up the player, whatever was opened after it and the Library's previews for a minute or
    more, on every Vita and in every version before: `-ffast-math` took a check out of FFmpeg (`tools/build-ffmpeg.sh`).
21. **Episodes: 1080p only when no source has it smaller** (`sp_less` in `src/screens/episodes.c`, `lv_episode_rank` in `src/core/shows.c`).
22. **Episodes' stills**: hstream.moe's first, then a source with real stills, posters last; fetched before the page's opened (`sp_pic`, `sp_seek`).
    Where hstream.moe has none: the chosen card's show is looked for at its sources before the page is opened (`ep_look_ahead`).
    Measured on made-up sites, a show hstream.moe hasn't: its stills 3.1 s after the page before, 1.2 s now when it's opened a second after
    its card is chosen, on the first frame when that's been looked at for some seconds. A show it has: on the first frame.
23. A 4K video in the vault had the Library's previews made over and over again, none ever there (`loops_short` in
    `src/app/loops.c`, `lv_big_spare` in `src/media/bigmem.c`).
24. After the owner's first days with it on a real Vita: 2x and 4x smooth, loop on or off under the bar, the D-pad's ten seconds with a bar that
    doesn't jitter, a Library video that goes on after a sleep, the LiveArea's heart up. Previews that go on softly, show all of an upright video
    and are made as it's saved (`src/app/loops.c`); sharper files and conversions. Episodes and Comics open without a missed screen (`cat_make`);
    no page at thirty a second while nobody touches it. The save's page by D-pad and stick. Clean up anew (`src/screens/clean.c`).
25. Wide pictures for most new episodes and comics (`pics_main` in `src/screens/shows.c`, `LV_WIDE_OF`), Hentai Moon's old uploads last (`lv_old_moon`).
26. The drawing thread makes no thread any more while a page opens or is used (`src/app/aside.c`): in the emulator the Wi-Fi light alone cost up to
    70 ms every second and a half, on every page. A banner goes into its texture in slices. Clean up: one push, one item, however long it's held.
    A clip the video chip won't take (upright 720x1280) gets its moving preview too.
27. What a page needs is there before it's opened: the memory of the Library's first previews, of a sheet of posters and of six banners, made under the loading
    screen (`slabs_ready`, `cat_room`); Episodes' and Comics' threads begun, and what the card keeps for them read, while the Browser's idle (`pages_ready`; nobody goes online
    before the page is opened). In the emulator, on made-up sites: opened for the first time, Episodes misses one screen (39 ms) instead of five (60, 36, 34, 18 and 14 ms); after that every
    change between Pictures, Episodes, Comics and the Library is under 10 ms. The stars not given in a save's steps can be seen.
28. After the owner's second round with it on a real Vita (`e7df18c` and after): made-up pictures were what smeared and stuttered, so Smooth motion is **Even** (the video's own
    pictures) or off; episodes can't be swiped away from, a window near the end offers the next one with a countdown (`src/screens/next_up.c`); a streamed
    episode goes on after a sleep (`web_woke`); clips forget their place. Dubs are never chosen by themselves (`LvMedia.lang`, `lv_dub_named`, `src/media/sound_of.h`). Names the network won't
    look up are asked for over HTTPS (Hentaigasm). Clip sources: Rule34.xyz, Redgifs, Eporner and seven GIF sites, in place of Rule34Video. A landscape picture for every comic
    (`src/media/cut.h`). A new window for the Library's categories; Settings' rows, the nav bar's icons, the card size's button.
29. After the owner's third round with it on a real Vita (`366c3cf` and after). Player: Made-up 60 is gone; upright videos taller than the video chip's own player takes evenly play in ours
    (720x1056); clips loop where they stopped before; a finger held for 2x as it was; a double tap leaves the controls alone; a skip while paused shows its place at once and stays; nothing begun for a skip can hold the
    drawing up (`src/core/threads.c`); the frames over the bar are kept on the card (`src/app/strips.c`). Browser: the source button's one width with a fade, the kinds at one place on all pages and 13 % wider (the Library's
    too), titles like Settings', the saved label a tick alone, a Debrid button, one key label, comics' covers less round. Rule34.xyz's list comes with its tags, so nothing in it is refused later. HentaiGif
    and PornGifs, moving WebPs (`src/media/webpanim.c`). Banners: only real ones over the page, ten more publishers' for comics, stills of old shows from Hentai Moon and HentaiSea.
30. The owner's list of some seventy sites (`5ca3a4a` and after), each looked at the way the app would reach it (HTTP/1.1, its own name). In: eight comic sources (`src/core/manga_more.h`), HStream, Hentaverse and
    HentaiBros for episodes, Nozomi, Kusowanka and Pixiv for pictures, Gelbooru without a key (`src/core/pic_sites.h`); AVIF pages; subtitles (`src/screens/subs.c`); **JAV films** as an option (`src/core/jav.c`), through
    Debrid too; the Featured comics with the wide pictures of Omega Scans' and MangaDistrict's front pages. The word filter knows Chinese, Japanese and Korean words. Settings' girl turns at once with her arm down.
31. Motion, logos and what a press answers with (`3c2739c` and after). The banner over Episodes, Comics and JAV has the show's own logo where one's to be had (`src/core/logos.c`, trimmed and fitted in `src/media/mark.c`), else its name
    lettered for it in one of 14 faces by its genres, in its banner's colour (`src/media/letter.c`); it moves on every 6 s instead of 9, one picture sliding over the other, and follows a finger. The banner or card pressed becomes the page of the
    show, a row's still the player's picture, a cover the comic's page, and back. Hearts burst, a plus and a save's arrow turn into a tick, switches write one (`src/app/spark.c`). For a finger only: a light on the card held, cards that
    lean apart as a row is drawn past its end, a glow at that end, the banner stretching as the page is drawn down.
32. Settings › Debrid and Settings › TMDB key (`20627d9` and after). Debrid's window has five services, each with its own key, and what's wanted of the torrents (`lv_torrent_wish`); a TMDB key gives more shows their real logo
    (`src/core/tmdb.c`). And 60 fps after 31: the memory of small pictures, banners and logos is taken once, before it's needed (`lots` in `src/app/base.c`, `src/media/pieces.h`), headings' letters are drawn beforehand, nothing's
    given back only to be taken again. Nothing looks different. The test kit's log now says what each part of a frame costs (`parts`), what the GPU is given (`gpu`) and which letters are drawn late.
    Sheets and banners go from page to page instead of back to the system, a helper makes and gives back the rest (`src/app/bigs.c`); the moving previews' memory, Settings' girl and every thread a page wants are a helper's too. Debrid
    can be switched off in its window with its key kept. In the emulator, on one tour through the pages: 44 frames over 16 ms before, 9 after: 4 as the app starts, 5 the first time a page is opened, when the emulator also translates its code.

33. The owner's list of 2026-12-29, after 965b78a (`682eb4d` and after). Sound at twice the speed, at its own pitch (`src/media/stretch.h`; it was left out because the sound is the player's clock). A torrent Debrid hasn't got yet is
    waited for in the player, with how far it is, and plays by itself (`debrid_wait` in `src/screens/web.c`). JAV's tab is there as it's switched on. **The catalogue's "d" is an episode's length in seconds**, not its age in days as was
    thought: sixty-second trailers looked like the newest episodes and filled the banner, which shows popular shows now; a trailer is said to be one and never plays as an episode. Pictures of episodes out of their videos where every
    source has the same one for all (`src/media/shot.c`). The right PIN waits for its own file alone. The kinds in the Browser stay put, no count in the Library's top row, play signs in the full view's strip, Settings' icons, breathing
    and peace sign. **From Vita to Vita** (`src/screens/near.c`, `src/core/near.c`).
34. **Comics crashes on the owner's Vita as its tab is opened** (build of 965b78a; not in the emulator, whatever was tried). The strict test kit (`LV_STRICT`, `strict` in `vita.yml`) finds what the emulator lets pass: addresses that
    aren't aligned, arrays' ends, memory used after it's given back or not filled in, what the GPU's given, the threads' stacks. Ask the owner for the newest `ux0:data/psp2core-*` if it still does; `LewdVault-symbols` of the same
    build says which line it is. Tried without finding it: a Vita's old files of Comics' (every version's `comics_*.tsv`, favourites, sixty begun ones), broken ones, locks refused and threads held up at random, AniList's own answers with all their covers and the publishers' own pages and logos,
    the lettering of 469 real names (memory checked; 31 KB of its 512 KB stack),
    the vector loads that want 16 or 32 bytes' alignment (all their fixed addresses have it). (The emulator lacks the JPEG library's `vsubhn`: covers look dotted there, and its log is full of "PC:"; not the app's doing.) Till then there's a net
    under it (`cm_net` in `src/screens/comics.c`): after two openings in a row that closed the app it's opened the plain way, and says how far it got. When the cause is found and put right, `CM_NET` goes up by one. **Found: 39.**
35. **What it was first taken for (39 is what it was): the system's semaphores used up** (it goes up to 2). VitaSDK's locks take one each, a read-write lock three, OpenSSL has dozens for every connection. Counted by the test
    kit (`src/core/objects.c`) on made-up sites: 160 of the system's objects in the Library, 1184 on Comics, up to 1856 on Episodes with JAV on. The app has its own locks now (`src/core/locks.c`). Not tried on a real Vita; should it still close,
    Settings, App data, **Closed by itself** says where (`src/core/dump.c`).
36. **Episodes slow, posters that never came** (the owner, build of 5c03eca): JAV's lists and films, up to 1250 of them, were read three at a time beside the posters. Now only while nothing else is on its way, and 240 till its tab is opened;
    logos and lettering after every picture in sight; a picture nothing has come of for 6 s is asked for again.
37. **Episodes as quick as it gets, nothing looking different** (the owner, after aaa5d55; `docs/GUIDE.md`, "What every frame asks, it asks cheaply"). In the emulator's test kit, one after the other on the same made-up shows: 2.7 ms a
    frame before, 1.8 after; the threads that make its pictures have 27 % less to do. Pictures of the pages before and after are the same but for what moves by itself (the ring's breathing, the heart, the banner's dot). How much it is on
    a real Vita isn't known: the emulator doesn't go by its processor's speed. What's left is spread thinly: letters, the page itself, the GPU's calls.
38. **JAV full at once and in a steady order; titles there before the ring is; Comics watched over** (the owner, after 4e89d52). JAV comes with 569 films ready to show, its posters are fetched beforehand, and nothing changes its place while it's looked at. A card's
    logo or lettering is asked for as the button is pressed, and those right, left, below and above. **Comics still closes the app on the owner's Vita**, now after its title is there: with real answers, real covers and the strict test kit it doesn't here, nor
    with names found over HTTPS. So the app writes down what it's at, shows that in a window at its next start, and opens Comics with less each time; the owner thinks it's the custom titles (it was fine till those came),
    so they're the last of four steps, a step more each time the tab's come back to: which one closes it says what it is. The VPK handed over (30 Dec) is 142c87c, built in Docker with the workflow's own commands; GitHub's run 52836744118 of the
    same commit has every symbol at the same address, so its `LewdVault-symbols` serves. **Ask for that step and a photo of that window**, and look up its `app+...` there.

39. **Comics' crash found**, by the owner's photo of what the app says of it (30004 at app+DFE4C, in `ep_build_feats`): until the comics' lists are here, the banner took its shows from the rows, "Continue reading" too, whose
    places are those of what's being read, not of the catalogue. With more being read than there were comics yet, it looked past the catalogue's end. In since `c9b899d` (29 Dec 03:10, so in the build of 04:06), before the custom titles'
    (`3c2739c`, 13:19); told of nowhere sooner as it takes a list of what's being read, and an emulator lets it pass. `feat_put` looks now; `CM_NET` is 4, so everything's there again at once.
    From the same message: **2x on streamed videos, and one picture that stays** (`34b6155`: two players at once, the chip with the one that wasn't on screen; `tests/player_test.c`, `streams`, `still_closing`, `unlucky_first`);
    films bigger than their room (`src/media/stream.c`, `roll_`); **JAVGG** as a JAV source, Eporner in 480p first (it failed on size alone); a smaller title on the opened card; posters two screens ahead.
    Of the owner's eight JAV sites: javgg.net and javdatabase.com are in; missav.ws asks for a browser check, sextb.net's `robots.txt` bars programs of this kind, jav.guru's closes its players' addresses, javseen.tv leads to other sites only;
    xidol.net and ivworld.net never (children). XVideos had none of 24 films whole. JAVGG's older films (behind some 1200 newer ones) are only at players that lock what they answer.
    The VPK handed over (31 Dec) is 3f92e8f, built with VitaSDK's Docker image. In Vita3K: a film from a made-up JAVGG and a three-hour one
    from a made-up Eporner play, 2× on a stream works, also after leaving and coming back. Still open: Comics on the owner's Vita (Vita3K doesn't
    mind the bad read, so only the Vita can tell).
40. **After "it's perfect now"** (the owner, on 3f92e8f): a few adjustments. **Pictures that never came** in Continue watching: hstream.moe needs some 20 s for a picture it hasn't made
    yet (measured on the show named), and was let go of after 6, each time anew. Asked again it's given 40 (`lv_many_wait`), and the poster stands in; a kept copy that no longer reads is fetched
    again. **2x in the Library**: any drift of the finger, and the controls being there, kept it from starting. **Milked** in place of the heart (`src/app/milk.c`; the lists' columns stay as they are, the PC
    reads them). The peace sign 20 % slower (one picture a frame, made by `tools/make-girl.py paced`); Settings without the ring; the 10 s skip; the Library's kinds.

## To do, in this order

### 1. Debrid: done but for a real account
- [ ] All five services tested only against made-up ones, and the real torrent list: the key's check, its refusal, an account without a
      paid plan, a torrent that's there and one that has to be fetched first. Tell the owner, and ask them to try it with
      their own key. The same for the TMDB key.

### 2. Tests: `sh tests/run.sh` passes, all parts
- [x] Played through in the emulator (offline): both ways an older version's sites can be numbered, the Library with its
      Continue rows, Episodes with a show's page, its menu and Play's window, the sources' lists with Debrid's row, the player.
- [x] And of the last round, on made-up sites: the first set-up's JAV question, the JAV page, a film from Eporner and one from Debrid, subtitles and CC, the Featured comics, Settings' girl.
- [ ] Not tried: a comic's page with real pages, anything with a real account.

### 3. The guide (`docs/GUIDE.md`): done

### 4. Builds
- [x] `.github/workflows/vita.yml` (all tests, both VPKs) passes on commit ec90469; only this list has changed since. Tried in the emulator with made-up sites: Hentai.yoga plays, a video in pieces plays, jumps ahead to what isn't there yet, and is saved as an MP4 that decodes whole. Of the last round, on made-up shows and comics: the banner's logos and lettering, its turn, a finger across it and down, the way into a show's page and back from the banner and from a card, a film's, a comic's; hearts, switches, tags and saves.
- [x] What `.github/workflows/screenshots.yml` does (h264, flv, the test kit) passes with that build when done by hand, step for step. The workflow itself
      couldn't on 2026-12-29: it fails as it fetches Vita3K. Run it once that's back.
- [x] The VPK must hold no Google key (`tests/run.sh` looks for one).

### 5. Hand over
- [x] Sent to the owner `LewdVault.vpk`, with an honest list of what couldn't be done (below), and that it's untested on a
      real Vita.
- [ ] Push only to this branch. `main`, a pull request or a new release only when the owner asks.

## What to tell the owner

- **Logos:** there's no open source of them that the app may use without a key: fanart.tv checks the browser, TMDB's rules and robots.txt keep programs without a key out (with the owner's own TMDB key in Settings the app asks there too: 32). In the app: 19 shows (and the comics they come from) looked up one by one, new shows whose
  own website shows its logo (AnimeFesta's), and comics on Manta and Tappytoon (33 of 395 popular ones). All the others get lettering made for them. With a TMDB key of the owner's own, more could come from there: offered.
- **How long a real Vita's decoders take can't be known here**: Settings › Video player says it of the last video, with how many a second were seen. Ask for that line if one isn't smooth.
- **The app standing still after a ten-second skip** couldn't be made to happen here: what could have held the drawing up was taken out of its way. Ask whether it still does.
- **Rule34.xyz's filter for minors stays**, as with every source: what it catches is left out of the list now instead of being refused when it's opened, and what it caught by mistake is let through.
- **XGifsBR isn't in** (looked at again 2026-12-29, the names of its latest 500 posts): most are filmed or of grown-ups, but some name characters who are minors in their shows (Teen Titans, Kim Possible, Bart and Lisa Simpson),
  and of 85 drawn ones only 15 say who it is. With nothing for the filter to go by, it stays out.
- **Asked for on 2026-12-29 and not usable**, looked at a second time the same day with the app's own connection (from a data centre; a home's Wi-Fi may fare better with the first two):
  - 403, "blocked": atsu.moe, hanime1.me, manga18.club, haho.moe, amateursubs.com;
  - 403 with a check of the browser (`cf-mitigated: challenge`, DDoS-Guard): imhentai.xxx, toonily.com, muchohentai.com, toonhey.net, hiperdex.tv, hotcomics.io, manhwah.com, manhwaread.com, akuma.moe, yabai.si, hentairead.com, doujinshi.info,
    missav.ws, sextb.net, javgg.net, pixiv.perennialte.ch; koakuma.moe, koakuma.si and niyaniya.moe have a step of their own. Nine of them let an older kind of TLS through: that's getting past their check, so it isn't in the app;
  - atsu.moe, imhentai.xxx, sextb.net, pawchive.pw and 2hentai.com tell AI tools not to fetch (robots.txt), so no more than that was looked at;
  - guard their player or reader: hentaifox.tv (nhplayer.com's address is signed and runs out; the app gets 403), jav.guru (seven players behind addresses its robots.txt closes to programs, tokens and a CAPTCHA), hentainexus.com (its page list is encrypted),
    underhentai.net (only links: Mega, encrypted, and Nyaa's torrents, which Debrid searches already), oreno3d.com (only links to iwara.tv, whose API checks the browser), mmani.com (its lists answer 403 to anything but its own pages);
  - hent-tv.com: HLS, which plays now, but its player gets the address from `/api/`, which its robots.txt closes to programs;
  - files the player can't stream: henvids.com (AV1, for which the Vita has no decoder), oppai.stream (4K only), sakuracircle.com and panda.chaika.moe (torrents, archives), javseen.tv (file hosts);
  - hentaigamecg.com: no tags at all. Checked against VNDB's: of 123 of its 506 games 69 are known there, 52 of them with a school, a child or somebody younger in their tags, and one of the 17 left has a pupil in its very title. Tags of
    others aren't enough; it could go in with a list of games somebody has looked through one by one;
  - pawchive.pw: no tags, and the above;
  - **xidol.net and ivworld.net: never.** Junior idols are real children;
  - no source of its own: moeview.app, booruview.com, pixiv.pictures, gel.nadeko.net (fronts for sites that are in), wholesomelist.com, the two sleazyfork scripts, fapservice.com; hdoujin.com has no search and is in Thai;
  - no answer: dojindb.net; behind an age page: adultcomic.dbsearch.net; the Zoho sheet can't be read by a program.
- **New on 2026-12-29:** Hentai.yoga, third among the episodes' sources (46 of 71 shows; H.264, 720p, their index first, 287 MB in 7.4 s from here. It answers about 40 requests a minute, then 429 for the rest of it: another source takes over), and Hanimu, off (53 of 71 shows, but none of ten episodes got further than its first
  seconds from here: most pieces its server has to fetch first never came. Ask the owner how it does on a home's Wi-Fi; if it's well, give it its share in `SHOWS_FIRST`, 71, and a place further up).
- **Wide pictures of comics:** hentai18.net and hentaiera.com have covers only (350 across).
- **Banners over the page:** 3 of 10 popular shows have a proper one, 8 of 10 popular comics. A section without one shows others that have it. The newest comics have none anywhere.

- **Hentai Moon isn't a dubbed source**: of 194 of its videos listened to, 2 were dubbed (Russian), and both say so in their files, which is looked at now before one plays.
  An English dub whose file and title don't say so can't be told; none was found.
- **Hentaigasm's "host" error**: its site and certificates are fine from here; what was left is the name look-up, which some networks refuse for such sites. Asked for over HTTPS now. Not provable
  from here: ask the owner.
- **Clip sites asked for that aren't in:** cartoonpornvideos.com and tiava.com (link to other sites, mostly Eporner, which is in); xgifsbr.com (above); wetgif.com, tophentaigallery.com, npns.fr, gifyporn.com, hentaiporns.net (a handful of files each); truyen-hentai.com (shows Reddit's and Redgifs'); cartoonporn.to (comics);
  xxxhentaipics.com (404); r34.app (a front for the same boorus); anihen.pro (articles); luscious.net (its API refuses).
- **Wide pictures:** of all 833 shows about 9 of 10 have one now instead of 6 (measured on 60 of those without), of the 50 trending comics 43 instead of 36. The others
  have none on any source that could be read: their poster is shown.
- **Opening Episodes for the first time: one screen is still missed in the emulator** (39 ms). Each part of it is slow that once and under 2 ms from then on, as code the emulator translates
  when it's first run; a real Vita needn't do that, but it couldn't be measured on one.
- **Files saved or converted before stay as they were**: sharper only once they're saved again.
- **A phone's upright video** (turned by a note in its file) has an upright preview, but lies on its side in the full player; upright files from the sites play upright.
- **What's still made ready before it plays** (with how far it is): 4K where no picture can be left out, ProRes at 1080p, big lossless
  files.
- **Episodes' stills**: hstream.moe has them for about a quarter of all episodes, the sources for most others; about 5 % have only a poster (39 % before).
  An episode that's only there at 1080p may take up to ten seconds longer to start: a smaller one is looked for first.
- **How large the sources' videos are** (December 2026, by the headers of 6 shows each): Hentai Moon and HentaiMama 480p, Hentaigasm and MioHentai 720p,
  HentaiWorld 480p or 720p, HentaiCity 720p since its larger file is asked for, HentaiCloud 360p to 480p, HentaiPlay 400p to 576p; HentaiSea 360p to 1080p, Hentai Uncensored 480p to 1080p,
  HentaiPRN 408p to 1080p, HentaiOcean mostly 1080p. AnimeSex says 1080p; it couldn't be measured (its browser check).
- **Previews 10x faster: reached for scrolling, not for the first page.** Measured in the emulator on a made-up site
  (20 Mbit/s, 0.12 s an answer), against commit f5321e8, two or three runs each. Scrolling down three pages: all 27 cards
  move at once, instead of 9 (a video site) or 6 (a booru) of 27. The first page, from its last thumbnail on: the first
  card moves after 0.24 to 0.77 s instead of 0.84 to 1.70, all nine after 1.6 to 2.2 s instead of 3.1 (a video site) and
  4.3 to 8.6 (a booru). What's left is new connections and one decoder for nine cards. The cards further down are fetched
  ahead, so a page of a booru takes about a fifth more data. Not measured on a real Vita; the owner's 40 seconds
  couldn't be reproduced.
- **The Library 10x faster: reached for the cards while scrolling, not for everything.** Measured in the emulator with a made-up memory
  card (8 ms to open a file, 12 MB/s) and a vault of 540, against commit 0279814. Flung through the Library, 1.3 to 1.7 % of the
  grid is empty on average instead of 13 to 29 %. Another card size: complete after 0.33 s instead of 0.77. The Videos tab: its stills after
  0.35 s instead of 0.87 to 1.73, half of its previews move after 0.45 s instead of 1.1, all after 1.2 instead of 2.4 to 4.7. After a
  scroll there half of them move after 0.8 s instead of 1.0, the last ones as before. Opening the vault takes as long as it did.
  The first time after the update is as before: the copies are put together then. The pictures are the same, byte for byte.
- **A preview of the episode on the chosen poster: not done**, as the video would have to be found on a source first. The
  wide picture is there at once instead.
- **Hentaigasm:** its newest entries are often only trailers of 1 or 2 minutes.
- **"Couldn't be read" on MangaDistrict:** its pages are strips up to 10,000 pixels tall that don't say so.
- **Comics' sources** are kept in the best order only once that was asked for (or "Keep the best first" is switched on).
- **What the never-shown filter leaves out** (December 2026, the first three pages of every source): nothing on 40 of the 55 that answered, 1 to 6
  posts on 13, 21 of 180 on HentaiSea, 32 of 120 on AIBooru; no source was left without results by it.
- **How much of the comics' catalogue the sources have** (December 2026; 120 of the page's comics, 70 of the home page's and 50 from further on;
  all of a comic counts as one, a part of it as that part): Manga18fx and Manhwa18 60 %, MangaDistrict 57 %, MangaDex 36 %, HentaiFox 18 %, AsmHentai 16 %, HentaiZap,
  HentaiRox and HentaiEnvy 15 %, 3Hentai 11 %, ManhwaDen 10 %, E-Hentai 8 %, the others 1 % or less. HentaiHand couldn't be measured: it turned every request
  down (from a data centre). Multporn, E-Hentai and the gallery sites have thousands of short comics that the catalogue hasn't got.
- **How much of the catalogue the sources have** (December 2026; a sample of 240 shows, 211 of them displayed, weighed as
  the catalogue is; matched by name, no video played; give or take 4 points). At least one episode of a show / all of them:
  the nine that are on at first 92 % / 85 % (popular shows 98 / 96, the newest 87 / 77), all twelve 92 / 86, those that are on
  and Debrid 99 / 90. One by one: Debrid 90 / 81, Hentai Moon 71 / 32, MioHentai 59 / 49, HentaiMama 51 / 49, HentaiPlay
  47 / 42, HentaiSea 44 / 37, Hentaigasm 28 / 24, HentaiCity 22 / 18, HentaiPRN 20 / 17, HentaiWorld 19 / 17, HentaiOcean
  15 / 14, Hentai Uncensored 12 / 5, HentaiCloud 9 / 6. AnimeSex couldn't be measured: it answers with a page that
  checks the browser half the time (from a data centre; a home's Wi-Fi may fare better).
- **What the review saved:** a whole show takes about 2.7 s and 11 requests to look up, instead of 3.2 s and 12.7. Playing
  one episode is as quick as it was.
- **Your own list of sources stays as it is:** HentaiOcean is worth switching on by hand.
- **Sites asked for that can't be used:**
  - behind a browser check: hentai222.com, hentaicity.it.com, hentaifreak.org, oppai.stream;
  - the player guards its file: r34tube.com, uncensoredhentai.xxx, hentaiyes.com, hentaifox.tv, zhentube.com,
    hentaitube.online, hentais.tube, watchhentai.net, hentaiastra.com, e-hentaiplay.com, underhentai.net;
  - no video of its own to stream: okioto.net, xanimeporn.com, h-suki.com, fapforfun.net;
  - hentaidb.xyz: used as the catalogue; as a video source left out, its rules bar automated downloads.
  - Added: HentaiSea, AnimeSex, HentaiPlay, Hentai Uncensored, HentaiPRN (slow, so off), Rule34s. MioHentai was there.

## Standing wishes of the owner

- Short and strict answers; ask when something's unclear; a percentage now and then during long work.
- Never load the next video ahead, nor suggest it. The video being watched comes first.
- No Google key in the repository or in a build: everyone enters their own in the app.
- The filter for anything involving minors is always on, for every source, and can't be switched off. Nothing else is
  hidden without saying so: AI-made has its switch in the Filter, off to begin with.
- Nothing below 60 pictures a second in the interface, and an animation for whatever changes.
- Clips aren't in Continue watching; they loop, and start from the beginning; only one swiped away from and come back to goes on from where it was.
- No dub is ever chosen by itself. Episodes are never left by a swipe.
- Offered, not answered yet: publishing as v1.1; new screenshots in the README (they show the old look).
