# Lewd Vault for PS Vita: the guide

The PC app's library, full view and slideshow, and a Browser for booru sites, made native for the
Vita (C, vita2d). It opens the same vault as the PC, Untraceable ones included, writes
views and hearts back into its `views.csv`, and saves what you find in the Browser into it, sized
for the Vita.

It is a separate program from the Tauri app: the Vita has no web engine an app can use, so the page
can't run there. `src/core/vault.c` reads the vault the way the [main Lewd Vault app](https://github.com/Mousyexp/Lewd-Vault)'s
`src-tauri/src/lib.rs` does, and
`src/core/lvcrypt.c` is the Untraceable format of `crypt.rs`, written again in C. Both are tested
against `tests/fixtures` (`sh tests/run.sh`), the main repository's golden vaults (its
`src-tauri/tests/fixtures`, copied here byte for byte). The same script also feeds the site and comic readers
and the vault's files cut-short and scrambled copies (`tests/fuzz_test.c`), and runs the GIF decoder
(`tests/gif_test.c`) and the picture decoder (`tests/image_test.c`: JPEG, PNG, WebP) on saved files,
checking their pixels, then on thousands of broken copies: none may crash (they're also run under
AddressSanitizer). The picture test needs libpng, libjpeg-turbo and libwebp's headers; without them it's
skipped and says so.

## Installing

Needs a Vita (or PS TV) with HENkaku/Ensō, and VitaShell.

1. Get `Lewd.Vault.Vita.vpk` (Actions → Build PS Vita → the run's **LewdVault-vpk** artifact, or a
   release).
2. Copy it to the Vita (VitaShell: SELECT starts its FTP server; or USB) and install it from VitaShell.
3. Open it. With no vault on the card yet, **✕ Start a new vault on this Vita** makes an empty one
   (`ux0:data/LewdVault/My Vault`, in the same format as the PC's, so the PC can open it
   later); fill it from the Browser and Comics. No PC needed.
4. Or, to use the PC app's vault: copy its folder into **`ux0:data/LewdVault/`**. That's the
   `Image Vault data` folder from the PC (or `data.temp` for an Untraceable vault), so it ends up as,
   for example, `ux0:data/LewdVault/Image Vault data/index.csv`; △ on the first screen looks again.
   `uma0:` and `imc0:` work too. Several vaults side by side give a picker. □ gets one from Google
   Drive instead. In the picker, △ (or a tap on a vault's folder) chooses how that vault looks: six
   folder designs and eight colours, with a small lock on an Untraceable one. The looks are kept in
   `ux0:data/LWDV00001/vault_looks.txt`, never in the vault.

The app keeps its own settings and a thumbnail cache in `ux0:data/LWDV00001/` (the Title ID). An
Untraceable vault's cached thumbnails are encrypted with its key, like everything else of it. The
cache keeps itself in bounds: a vault's cards take 384 MB at most, the ones longest unseen going first, and
other vaults' 192 MB together; the Browser's previews are added up a while after a vault opens, and past
384 MB the oldest go until they're under 300 MB (each vault's `tints.txt` stays; a thumbnail that went is made again
when it's next wanted).

## Using it

Lately added, in brief: GIFs play in the Browser; video sound up to 150% (Settings › Video volume);
pinch the Browser's cards bigger or smaller, as the Library's; a Save pill always at the foot of a
picture in the Browser, and a **Saves** pane at its right edge (what's coming, how big, how fast);
a resolution rank (S+ down to C) beside the back button in both full views; **Rear touchpad**
(Settings): each half of the back scrolls, swipes, sets the volume, zooms or does nothing, and a sign
at the top left says when it's touched; **Orientation** (Settings, and the full views' size window):
landscape (at first), Auto (tall pictures and videos upright, wide ones across) or portrait (all of them
upright); the right stick
flicked across changes tab; the stats page has graphs; the calculator disguise is left with SELECT
(through the PIN pad when there's a PIN); the PIN pad shows as many dots as the PIN has. Pinching
zooms towards the fingers. In the Browser's grid, △ or a finger held on a card lifts it with **Save**
and **Find similar**; a site's 5xx is asked again by itself (and there's Try again). The left stick
is the D-pad on every page and in every window (Settings, the save's pages, the details). In the full views and the
comic reader it goes to the next one or the one before (a picture zoomed in it moves, a tall page it scrolls), and the
right stick moves along a video. Held up or down in the Library's or the Browser's grid, stick or D-pad, the page goes
on by itself: evenly for a second and a half, then faster and faster, softly (`src/app/hold.c`); after a scroll the D-pad starts from what's in view. The video browser hides rows that repeat a row above (a source that sorts them all alike), and
each row ends in an **All** tile: the whole category in the Browser. The long-form sources' rows
are genres (New, Uncensored, MILF, Elf, Maid, Big breasts, Harem, Romance: each a search on the site;
one with nothing, or the same as another, isn't shown; a row's repeats are one card). **Your own
source** (the finder's Videos side, △): a site, the tags to ask it for and a name. The little anime
girls of the PC (`decor/`, from `art/decor` by `tools/make-decor.py`; the welcome
page's four, `gym`, `wink`, `devil` and `shorts`, from hand-made cutouts of art by noezero (gym,
devil, shorts) and fusuke (wink), turned rose by `tools/make-decor-cutouts.py`) wait by empty
screens and peek from Settings' corner, in the accent's colour; tap one and she hops (Settings ›
Decorations). The one in Settings swings her arm up to her eye and back: `tools/make-girl.py` made a picture for each of
the screen's, from her drawings, at the very size she's shown; how fast she goes at each moment is in the sheet itself (`tools/make-girl.py paced`), a way there takes 78 pictures of the screen. She stops at the peace sign only; with her arm down she turns at once. The sign at the top left also says when a save starts, ends or fails, and Google Drive
syncs. Corners are rounder; the header buttons, messages, Settings'
chosen row and the edge tabs are glass, and Settings' rows slide in.

| | Touch | Buttons |
|---|---|---|
| Library | tap a mode (All, Pictures, Videos, Comics) or a category chip; tap a card; drag to scroll; hold a card for its quick actions; drag the right edge to fly through the months | D-pad/stick; ✕ open (hold: quick actions); L/R the mode; △ sort; □ filters; START slideshow; ○ next tab (in a book: back to the shelf) |
| Full view | swipe for the next; pinch to zoom; double-tap zoom (or Milked: Settings); the filmstrip at the bottom: swipe over it to run through them, as far as the finger goes and on after a flick, or tap one; pull up for details | ←/→, L/R or the left stick next; ✕ zoom; △ details (↑↓ choose, ←→ change: stars, level, category, tags, delete); □ Milked; START slideshow; ○ back |
| A slideshow | tap for its controls, and tap those; swipe for the next or the one before | ✕ stop, go on; □ Milked; △ held the next level (no session: details); ←/→ the one before, the next; ○ leave |
| A video | tap the bar to jump; drag it, the picture following, over a strip of seven frames along the video | ✕ play/pause; the right stick moves along it, the picture following; ←/→ 10 s back or on; ↑ 2× (its sound at twice the speed, as high as it was: `src/media/stretch.h`) / 4× (no sound); ↓ loop on or off, the pill under the bar (off: it stops at its end); L/R the next or the one before (an episode: they only ask, and no swipe leaves it) |
| Browser | tap the site button (the tabs), Filter, the sort, the search box; tap a card | L/R previous/next site; △ sort; □ filter; START the site list; ✕ open; ○ next tab |
| Browser's full view | swipe; pinch; tap Save; pull up for details, tap a tag to search it | ←/→ or the left stick next; □ save; △ details; ✕ zoom or play/pause; ○ back |
| Anywhere | | SELECT covers the screen with a lock screen: wallpaper, date, a big clock and widgets (again to come back); ○ in the Library, Browser and Settings goes round those three |

Settings, in sections (Appearance, Playback, Privacy, Sync and sources, Library): search the Library, video
volume, interface sounds, **Theme** (the accent: the vault's own, any of ten for the Vita, or **Custom**:
✕ opens a colour wheel, touch it or ←→ hue, ↑↓ colourfulness, L/R brightness), **Background** (dark,
black for OLED screens, midnight, plum), **Sound pack** (Bubbly to begin with, or the Vita's own, Soft and Retro (8-bit), made by `tools/make-sound-packs.py`), what a double tap does, the glow behind pictures, Google
Drive, another vault, clearing the thumbnail cache. While Theme or Background is chosen, a small
Library at the right shows it in those colours.

Videos, in both full views: a play/pause button in the middle with ten seconds back and on either side,
the bar at the foot (every part that's here lighter, the time left in a pill); a double
tap at the left or right third skips ten seconds back or on, (a tap on their buttons, and ←/→, light up the button itself instead: never two circles)
that side swelling with light, the arrow going round, three
marks running out ahead and what's been skipped lit on the bar, two notes with it; more of them add
up, the seconds rolling, each a step higher; the controls stay as they were, shown or not. Paused, the picture of the new place comes at once, and it stays paused. A finger held on the right half, in the Library's videos and the Browser's, plays at 2x until it's lifted; the controls may be there (they go), and it needn't be quite still (up to 30 px). Swipe a picture or
video down to close it: it follows the finger, smaller, and flies back into its card. An episode
(a long video) shows its card while it loads or is paused: its name, length and site, and ♥ Favorite
/ ↓ Offline as big buttons.

In **All**, a row over the grid: **Continue watching** (episodes stopped part way, the last watched first: each as wide as its
picture's shape makes it, its show and episode under it, how far as a bar along its foot; no clips). It scrolls away with the
page, ↑ from the first row goes into it. Pinch the
Library with two fingers to make the cards a size bigger or smaller (the three sizes of Filters' Card
size, whose button stands beside the filters': its nine tiles go together into four and one, and the cards set out in a wave from it). On the Comics shelf each book has its spine, its pages' edges and a bar for how far it's been read.

The tab bar: its capsule stretches from tab to tab, and each icon does what's its own when it's pressed (the Library's cards are
shuffled, the compass' needle swings round, the Slideshow's play turns to a stop and back, the cog turns; the cards and the play are done in 0.3 and 0.4 s: `nav_act` in
`src/app/tabbar.c`); the Library shows how many came in from the
Browser since it was looked at; the Browser has a ring while a save, an offline copy or a conversion
is going; hold Library for the Comics shelf, hold Browser for Favourites. A new tab slides in from its
side; sheets spring open. Search: your recent searches on the site as chips; after typing,
"Did you mean" offers the tags the last word could be (from the results and past searches);
**≈ Similar** in either full view's details (✕ there) searches for what that one is most about.
**Three fingers tapped together** (all at once, kept still, lifted quickly) bring up the calculator
cover at once, as SELECT does (the Vita has no share button: this is the panic button, and the
first welcome card says so). The very first start shows one card in four steps: the vault, the
gestures, Wi-Fi transfer, and a few choices (PIN lock, save quality, rear touchpad, decorations,
battery saver). Each step has its number big beside its title, a row of step circles (done ones
checked), and 3D buttons that sink when pressed and spring back with a flash and a ring of light; on
the right the accent fades in from the window's edge, one of four girls standing still on it.
Everything on it is sized for a thumb (rows 52 px, the buttons 56 px; a page dot tapped goes to
its card). The vault list after it has the same glass and drifting colours, its rows coming in one
after another.

**What moves, and how.** Everything goes by the screen's own 60 pictures a second, at fractions of a
pixel while it moves and on whole pixels at rest.
- **Pages:** tabs go over sideways; a page opened comes up as the one before grows past it and fades, and
  going back is the same the other way round; Your stats opens from its button in a circle, slowly off and
  gliding to its end, its parts carried in by it, and closes back into the button, which springs; the loading
  screen is gone through, or its full heart flies over and becomes the PIN screen's, its bar breaking into the
  PIN's dots; the cover lifts off, and after the PIN pad or the calculator the page rises out of the dark. Windows spring in over their page, which blurs, what's in them one thing after another, and
  leave the way they came.
- **Grids** (Library, Browser, videos, favourites, comics): cards glide to their new places after a delete,
  an Undo, another order, filter or card size; new ones come in, gone ones shrink away; a pressed one sinks,
  the chosen one lifts, and the ring stretches from one to the next. A list pulled past its end gives a
  little and springs back; a card still loading shows its shape with a light passing over it.
- **The full view:** the picture grows out of its card and flies back into it over the live page; pictures
  lie side by side under the finger; zoom and flings glide on; the sharp picture comes up over the quick
  one; the filmstrip and the header follow. The videos' page, Favourites and comics do the same.
- **Episodes, Comics and JAV:** the page comes in one part after another; the banner is pushed on by the next one, or drawn on by a finger (below); a poster, or the banner itself,
  flies to its place on the show's page and back (`ep_flight` in `src/screens/episodes.c`); a comic's cover comes up out of its card or the banner.
- **The player:** play is drawn out into pause; skips add up in one sign; bar, volume and speed are on
  springs; buffering is a ring that fills; the seek preview goes dark, with a ring, where nothing's here yet.
- **A page asked for anew** says so in a pill: three balls hop until it's here, then they're drawn into a check.
- **Settings:** the chosen row's light glides, switches stretch, values roll, the storage ring is swept
  round, a row that asks twice turns red with a line running out. Theme and background glide between colours.
- **What's switched on answers at once** (`src/app/spark.c`, all of it drawn, nothing longer than half a second): a favourite's heart is squeezed, jumps up and throws out small ones; a plus turns and is
  drawn into a tick; a save's arrow falls into its tray, the ring round it shows how far it is, and it ends in a tick; a switch stretches as it goes over, a tick in its knob.
- **Only under a finger:** a card touched lights up and sinks, and lets go when it's let go of (`touch_film`); the cards of a row hang on the finger, a little apart, and close up again; a row
  or a page drawn past its end glows at its edge (`edge_light`), a banner drawn down grows. No ripples: nothing is waited for.
- **Milked** (`src/app/milk.c`; the lists' `appreciations`, as the PC's app has them): a heart of glass in the full view's top row, fuller the more often; given one more it fills to the brim, runs over and drips, its
  count rolling. By □, a double tap or a held card's window a large one does so over the picture. Heard with it: `sounds/milk.wav`, the same in every sound pack. Put together of four icons (`milk_glass`, `milk_in`, `milk_run`, `milk_drop`), what's in it a strip with a wave for its top.
- **The Library's kinds:** the chosen one's lens is larger than its place and flows to the next: drawn out thin, a drop left behind on a neck that's drawn in, too far, and back.
- **And:** a favourite's heart bursts into small ones; PIN digits fly into their dots, and those
  into the heart; a wrong one flashes red; the calculator's keys light up; messages have an icon in front
  (done, a problem, something going, a heart); a save's button turns into its check.

The girls of the Library and the welcome page keep still on purpose; the others breathe and float a little.

**Modes** (the switch beside the title, or L / R): **All** (everything, a comic once: its cover, marked COMIC with its pages, opening the book, ○ back to All), **Pictures** (pictures and GIFs, not
comics' pages), **Videos**, and **Comics**: a shelf of books, one card each (the page chosen as its
cover on the PC, else its first page; its pages counted). A book is a collection whose pages are marked as a comic: the category Comics, Manga,
Doujinshi, Webtoon or Manhwa, or one of those words as a tag, so comics made on the PC or synced
from Drive show up as they are. A book opens at its first page, or at the page after the one last
looked at; its pages run in order ("page 2" before "page 10"); ○ goes back to the shelf. **Tall pages**
(a webtoon's strips, taller than 2.2 times their width) are shown at the screen's width from their top
and scroll down: drag, flick, the stick, or ↑↓ a screenful at a time (↓ at the foot: the next page).
The Manga reader does the same.

**The Library's tools** (`src/screens/library_tools.c`): Filters (□) for the kind, NSFW up to, stars,
smart albums (Never opened, Forgotten, Long videos, Most loved, 1 star, Continue watching), a
collection (✕ opens **Collections**: a card each, its cover and how many it holds; L / R go through
them), the card size, the tags panel (✕ adds a tag, □ excludes it) and saved filters. Hold a card
for its quick actions: stars, the level dial, category, select (then △ for many at once) and delete
(into the vault's `_trash`, as the PC does for an Untraceable vault). A delete (one card, the ones
chosen, or Clean up's) is held back for five seconds: a glass pill says "Moved to the trash" with an
**Undo** (tap it, or △), and the items come back where they were. Only then are the index written and
the files moved, and the PC and Drive told; if the app stops in between, nothing was deleted. Edits go into `index.csv` a
moment after the last one, after the day's backup in `_app/backups`.

**Milestones.** The first thing saved, the 10th and the 50th, and every achievement Your stats keeps
(fifteen: Collector, Hoarder, a week and a month in a row, Regular, Well milked, Ten hours, Organised,
Seen it all, Night owl, Curator (50 tags), Bookworm (10 comics), Explorer (saved from 5 sites) and
Film buff (50 videos)) each get a glass card the first time they're reached, each with its own
entrance: hearts rising from a beating badge, confetti, a drop with ripples, a hand of cards fanned,
tiles piling up, seven days orbiting, fireworks, a blinking eye with rays, a burst of hearts, a coin
flip with falling sand, tags flying in, a sweep of light, a night sky with a shooting star, a
constellation drawing itself, pages riffled, a radar sweep, a film strip running. Gone after five
seconds or a tap. Once ever (kept in the config); what a vault already had when it was opened isn't
celebrated.

**Sounds by screen.** The interface sounds take on each screen's flavour: softer and lower where
something is being looked at (the viewer, the reader, the slideshow), quicker and brighter with
shorter tails in the Browser (`src/media/sfx.c`, pitch, level and smoothing per voice).

**More sound.** Every voice can be pitched, delayed, glided and faded in. An on/off goes up a step
when it turns on and down when it turns off; reaching the end of a list or grid gives a soft bump;
quick scrolling plays lighter, quieter ticks; each PIN digit is a note, a right PIN a chord and a
wrong one two low notes; holding a card or ✕ swells a rising tone until the long press fires; each
achievement has its own little tune; saving several things in a row climbs a scale; and something
that can't be done (the end of a page, nothing to fix) gives a soft "nope" instead of an error.

**The slideshow** (the Slideshow tab, `src/screens/slideshow.c`) is the PC's: a session climbs the NSFW levels, the
first stage up to a level, then one level at a time, each for some minutes, with slides from slow to
faster and faster (Gentle, Standard and Fast are the PC's presets), and what's above the level reached
is locked in the Library until the session gets there. Only time with the app open counts; a session
left for six hours ends. Simple is the old one (a few seconds each, shuffled or not). Both have motion
(slow pan, slow zoom, breathing), a fade from one to the next and a sleep timer. Its page is one
screen: a card on the left (a few of the pictures, the kind as a four-way switch, what it will do, the
levels as a bar, Start), the settings as tiles on the right, two across, each value big with ‹ ›.
↑↓ go through them, ←→ change one (tap a tile's left or right half), ✕ or START starts.
As it runs (`src/screens/slide_bar.c`) the picture has the screen: a thin line at its foot is the slide's time, and in
a session a small disc in the corner says the level, its ring the level's time. A tap or a button brings up the rest
for a few seconds: all the levels as one bar with a heart where the time is, when the next one comes, and what the
buttons do, as they look on the pad (they can be tapped): **✕** stops all of its time and lets it go on, **□** Milked,
**△** held for half a second goes on to the next level (with no session: the details, else under the i), **○** leaves,
← brings back the slides seen before. A new level comes to the middle and goes back to its corner. The time waits as
well while the picture is zoomed in or its details are open; a clip stays for whole rounds of itself. A moving slide's
edges are drawn by how much of each pixel they cover (`draw_place` in `src/app/flight.c`): they glide as the picture does,
instead of going a pixel at a time.

**Reading comics** (`src/screens/reader.c`): a book from the Library and a chapter from the Comics tab are read
the same way, as the reading options say. They're in Settings (Comics) and in the reader (△, or Options
at the top): **Reading** pages one at a time, or a continuous strip scrolled down; **Two pages**
(landscape, pages one at a time) two pages side by side, turned a spread at a time, optionally with the
cover alone (wide scans and the last page show alone); **Orientation**
landscape, or portrait with the Vita on its side (right edge up: the D-pad turns with it); **Page turn**
slide, fade, zoom or none; **Direction** left to right, or right to left for manga; **Taps** the sides
turn pages, anywhere turns to the next, or taps only show the controls; **Double tap** zoom or nothing;
**Rear touchpad** a swipe turns pages, or nothing. Reading, Direction and Two pages changed in the
reader belong to that book ("this book"), kept for it; in Settings they're the default for the rest
(`DATA/book_modes.tsv`). In the Comics tab, □ saves the chapter.

A page grows out of its card, or out of its book's cover, and goes back into it: with ○, pulled down by the
finger (landscape, a page that fits the screen) or pinched small. In the Browser the cover stands for the
page until it's here. A tall page starts at its top; in a strip L and R go from page top to page top; two
pages are zoomed as one; a tap while zoomed shows the controls; a line at the foot says how far it is.

Pages are there when they're turned to (`src/screens/comic_pages.c`): the page shown and up to six round it, more of
them the way it's read, are kept as pictures, made by two threads. A book's page (its card rested on or touched for a
moment) is made before it's opened. From a site, up to three pages come at once over connections that stay open. The
page shown goes first: until it's nearly here it has the Wi-Fi to itself, and it's drawn from the top as it comes. Its
small picture, where the site has one, stands in for it meanwhile. A page that broke off goes on where it stopped, and a
page turned past is let go of. The list of a book's pages is asked for while its page is looked at, the next chapter's
near the end of this one. Saving a chapter fetches three pages at a time, one while you read or watch something.

**Viewing pictures and videos** (`src/screens/viewopt.c`): how the full views (the Library's and the Browser's)
show what's open. **Size** (one for pictures and one for videos; over either, only its own is offered): fit to the screen, fill it (cropped),
its original size (each of its pixels a screen pixel; the sharper copy is loaded), or fit the width;
a video can also be stretched to fill. **Orientation**: landscape, or portrait with the Vita on its
side (as the comic reader turns it; swipes and drags turn with it). A picture bigger than the screen
is moved with a drag or the stick, and a swipe past its edge goes on to the next. They're in Settings
(Playback) and in the full view: the size button at the top, or ↑ on a picture.

The Filters and Order lists have an icon for each row.

**Order** (△ or its button: a list): newest, oldest, most viewed, least viewed, recently viewed, most
time spent, top rated (the stars), most milked, shuffle, for you, largest files. Shuffle and
For you keep the order they made until they're chosen again.

**PIN lock** (Settings, `src/screens/pin.c`): a PIN pad when the app starts, and, if chosen, when the Vita
wakes. A decoy PIN opens another vault on the card instead, and changes nothing about the lock or which
vault opens next time. Wrong tries are told after the next right one; after five it waits 30 s between
tries (digits typed meanwhile are tried when it ends; OK with nothing typed is no try). It locks the app; an Untraceable vault is what keeps the files themselves safe. **Your stats**
shows what's in the vault and how it's been looked at. The **rear touchpad** scrolls the Library and
the Browser, and a swipe across it moves through the full view.

**Hide it** (SELECT, anywhere): a lock screen with a clock, or (Settings) a calculator that really calculates;
the PIN and = gets back in, or with no PIN, holding the display for a second. **Touch lock**: hold L
and R for a second and touch and buttons do nothing (for the time chosen, or until L and R are held
again) while a picture, video or slideshow carries on (`src/screens/privacy.c`). **Clean up** (Settings) shows
the Library one at a time, the least looked-at first: a card that turns as it's dragged, a video playing on it (without its
sound), the side it's going to glowing. Swipe left (or ←) to let go, right (or →) to keep, up (or ↑) for Milked, △ takes the last one back;
the next ones' pictures and moving previews are ready before they're there. The ones let go go into the vault's `_trash` at the end, after asking. **Health check** finds
items whose file is missing and counts for items that are gone, and puts them right; it looks beside the
screen, a few seconds for a big vault, and offers nothing for a folder it couldn't read (`src/screens/clean.c`).

**Continue watching**: an episode (10 minutes or more, as the Library tells them from clips) left part-way starts where it stopped. Clips, here
and in the Browser, always start from their beginning and go round and round; only one swiped away from and come back to within two minutes
goes on from where it was, and a pop-up says so ("Carrying on from 0:42", and beside it **From the start**; `src/screens/next_up.c`). After a sleep everything goes on from where it was, a streamed
episode too (`web_woke` in `src/screens/web.c`). The row and its smart album have only episodes. The places are kept in the
vault's `_app/kv/resume.json`, the same file the PC's Videos tab keeps, so it carries on across the two.

## The Browser

The first time the Browser opens, a small window over the blurred Browser sets it up in five steps: a picture site, a clips
source, the episodes, the comics, and extras. Each asks one thing, and what most won't need is folded away. Of the sites two
rows are there, **More** unfolds the rest. For the episodes and the comics the app picks: **Choose the best for me** (△, or ✕ as the step opens) measures the
sources and puts the best first ("Best order", below), which goes on while you do, and once the window's closed; **Choose it myself** unfolds
them all. The episodes' step also asks **JAV films too?**, No unless it's changed. The extras are two folded rows: **Debrid** (its key, typed in or sent from a phone; the best order is then made once
more, with it) and the **order of pictures**. ✕ goes on, or does what the arrows are on; ○ folds what's unfolded, then goes back; L / R or a tap on
the step bar jumps. It's saved in `config.txt` (`bsetup`, `bclip`, `bep`, `bcomic`) and never asked again.

Anime and hentai boorus: Danbooru, Yande.re, Konachan, Xbooru, Hypnohub, Safebooru, Sakugabooru,
Gelbooru, and Xbooru's and Danbooru's comics, read through their JSON APIs (Gelbooru without a key by its own pages, as a browser would get them, clips too); and **image sites** that
aren't boorus, marked IMAGE SITE in the sites window after the boorus: **E-Shuushuu** (anime art; its
own API, a search word looked up as its tag number first), **booru.io** (anime and hentai art, one
page of 50 a search), **4chan /h/** (the board's catalog: its threads' pictures, 40 a page, a search
matched against a thread's subject and text) and seven **booru.org** boards (All Girl, HGoon,
MyFapBooru, Censored, Dominatrix, Blacked, DrunkenPumken: their HTML list, each post's page read for
its picture), and three more (`src/core/pic_sites.h`): **Nozomi** (its index files, read in parts), **Kusowanka** and **Pixiv** (what it shows to who isn't
signed in: nothing for adults, its pictures at the size of its pages). Each is a kind of its own in `src/core/booru.c` (`BK_ESHUU`, `BK_BOORUIO`, `BK_4CHAN`,
`BK_BOORUORG`), with
tests against saved answers (the same four kinds of site as the desktop's Discover: `src/core/booru.c`), so no web page
loads. The grid is the Library's; the site button is the tab bar (L/R step through it), Filter picks
the ratings (General, Sensitive, Questionable, Explicit), the search and which category saves go into,
and the sort is Latest, Hot (where the site has it), Top or Random. More results load as you scroll.
A list that can't be had, here or on the videos' and comics' pages, is asked for again by itself a second
later, then after two, three and four, and as soon as the Wi-Fi is back; **Try again** stands beside it.
The site button opens the sites window (`tools/make-site-icons.mjs` draws its icons). It has three
tabs (L / R), each in pages of eighteen tiles (the arrows and dots at the top, or a swipe sideways): **Comics** (MangaDex, E-Hentai and the sources below: covers, a book's chapters, and a reader that turns
pages with ←/→, a tap at either side or a swipe, L / R for the chapters, ✕ to zoom; `src/core/manga.c`,
`src/screens/manga_ui.c`; △ or **Save chapter** puts the chapter, or the whole E-Hentai gallery, into the
vault as a comic: its pages as they are, the category Comics, the book's tags and `comic`, one
collection, so it's a book in the Library's Comics mode). Each comic source's tile says what it has:
**MANGA** (MangaDex: manga of all kinds), **H MANGA** (E-Hentai, HentaiFox, AsmHentai, HentaiEra,
nhentai.xxx, HentaiZap, HentaiEnvy, 3Hentai, HentaiHand, HentaiRox, HentaiManga, ComicPorn, EAHentai, HenTalk, 2Hentai: doujinshi and hentai manga, one gallery a
book), **H WEBTOON** (Manhwa18, HentaiWebtoon, MangaDistrict, Manga18fx, ManhwaDen, Hentai20, Hentai18, Omega Scans, TOONTOP, RawDEX: adult webtoons, a series with its chapters, read as one continuous strip) or **SHORT
COMICS** (Multporn, FreeAdultComix: short adult comics on one page). They're read from the sites'
own pages as a browser would get them (`LV_MSRC` in `src/core/manga.c`; those built unlike the others in `src/core/manga_more.h`), a chapter that costs money there left out, with the app's own User-Agent; a
gallery tagged as something never shown isn't opened (its own tags, not its "related" ones). A webtoon's chapter can come as a few strips, each 700 x 20,000 pixels or more: it's never decoded whole.
Where the page gives a strip's size, it's read as bands of about a page's shape (`#lvband=` in its
address): the strip is downloaded once and cut top to bottom in one pass (`lv_decode_bands` in
`src/media/image.c`), each band kept as a small JPEG for the last two strips, and the reader asks for one band
at a time; Save keeps the bands as the chapter's pages. Where the page doesn't give it (MangaDistrict), the strip's own
first bytes are asked. Comics are always 18+ (there's no switch). Where each book was left (its chapter and page) is kept
(`comic_progress.tsv`): a book shows **Continue** (or R), and the top of a source's list has a
**Continue reading** row of the books left part way, from any source: their covers, with a ring for
how far (or the page, in a chapter), the chapter or "Page x of y" under each. **↓ All** on a book with
chapters saves every chapter not in the vault yet, one after another, each a comic of its own.
MangaDex
chapters only published officially elsewhere have no pages on MangaDex: when a book has no English
chapter to read there, its chapters in every language are listed instead. Sites behind a Cloudflare
check (nhentai.net, IMHentai, Hentai2Read, Toonily, ...), ones that are only a JavaScript app, and ones
of AI-made comics aren't offered. **Pictures**, the sites, and **Videos**. Each
tab ends in **+**, the **source finder**: it reads the lists other booru tools keep (gallery-dl's
supported sites, the `booru` library's sites.json, Grabber's site lists: `src/core/discover.c`), keeps the
sites of the kinds the Browser reads, leaves out what's never offered (sites for minors, furry,
pony and real-people boorus), then asks each one as the Browser would: does it answer, and how many of
its latest 40 are videos. One press adds a site, or a video source (□ in the switcher removes one
you added; "Type an address" adds any booru by hand). The lists know few sites the app doesn't have
already: most of what turns up are the video sources (AIBooru, Hypnohub, Safebooru, ...). The Manga
tab says why it can't offer more: each reader site is a program of its own. **Videos**, the video sources: a
clip source opens as a grid, an episode source becomes the Episodes page's main one, a comic source the Comics page's (from a
source's own list: that source's list).

**Episodes.** What's on the page comes from **hentaidb.xyz**'s catalogue, not from a video site: a
banner over the whole screen that scrolls away with the page (popular shows; none that isn't out yet), sections to choose from (Home, New, Popular,
Favourites, then genres; L and R go through them), rows of upright posters, and **Continue watching** with
how much is left. The chosen poster opens in place into a wide card with the show's logo or its lettered name on it; the
others stay as they are. With a finger, the first tap opens a card, the second its show. A show's page has
its poster, story and buttons at the left and its episodes at the right. Search looks through the names in the
catalogue; one it hasn't got can be searched for on the main source. Hold a card still (or △ on it) for its quick
actions, **Hide** among them (`ux0:data/LWDV00001/vb_hidden.txt`).

**Categories** (the button before the sections; ← from Home) lists every category the catalogue's shows have, by how
many each has or by name: ✕ opens one as a section of its own, □ or its eye hides it, and then no show that has it is
on the page (`episode_hidden.txt`, this Vita's own). **Hidden** lists what's hidden, single shows too, to be shown
again. Several names for one thing count as one (`tag_name` in `src/core/shows.c`). What's never shown isn't in the
list and can't be switched on.

**Where an episode comes from.** One source is the **main** one, the others are **backups**: the button at
the top left opens them, to be put in order (L, R), switched on or off (✕), or browsed on their own (□).
A show opened is looked for on the main source; what it hasn't got, on the backups that are on, in
their order; and if an episode's on none of them, **Search the other sources** asks those that are off.
A show is looked for by its names, then by parts of them, four searches at most a source (`LV_SHOW_ASKS`: a fifth found
next to nothing), on three sources at once; one that says nothing goes to the end of the
list, still on, and one that answers with a page that checks the browser is said to do so, not to lack the show. **Sources** on the show's page (△ on an episode) says which have it, plays another's, and looks on.
**Play** on a card stays on the page: a small window says how the search goes and grows into the player
(`src/screens/ep_play.c`).
**1080p only when there's nothing smaller**: before an episode plays (or once it's been chosen on its page for a moment) the header of its file is read, two or three
pieces of 16 KB (`lv_media_facts_far`; 0.3 to 1.5 s in December 2026), and nothing else of it. At 1080p or more, the other sources that are on
are asked too, in their order, and the first that has it at 720p or less is taken, which starts sooner over the Vita's Wi-Fi and is easy to decode. If none has, or none
says so within ten seconds, the 1080p one plays. A file that's gone, or doesn't come, gives way to another source's in the same
way (`lv_episode_rank` in `src/core/shows.c`, `sp_less` in `src/screens/episodes.c`). It's looked at for each episode, not by source: HentaiSea, Hentai Uncensored, HentaiPRN
and HentaiOcean have some at 1080p and some at 480p. A torrent goes by its name. A source chosen by hand plays whatever its size, and the size stands beside each.
Where one page names several sizes of a video, it's 720p, as sharp as the Vita's screen, else 480p (`cards_file`, `lv_kvs_video` in `src/core/booru.c`); HentaiCity's page names only
its copy for phones, so its 720p file beside that is asked for, then its 480p one (`lv_video_fallback`).
**Dubbed episodes are never chosen by themselves.** Three things tell one: its title or address (dub, dubbed, dublado... as whole words, `lv_dub_named` in
`src/core/shows.c`), the language its file names for its sound (MP4's `mdhd`, WebM's and MKV's Language: `LvMedia.lang` in `src/core/mediainfo.c`; "eng" isn't taken for a dub, as many
files say so wrongly), and a file with two sounds plays the Japanese one (`src/media/sound_of.h`). A dub stands in the sources' list, marked, and plays only when it's chosen there; where there's
nothing else, it says so. Of Hentai Moon's videos 194 were listened to: the two dubs among them, both Russian, say so in their files.
**Best order** (△) in the sources' list does the ordering: those that are on are measured, a
little of a video from each, unless they were today; the one that's best by how much of the catalogue it has and how fast it is becomes the main one, the others follow in the same way
(`lv_source_worth`; the shares, measured in December 2026, are in `SHOWS_FIRST` and `COMICS_FIRST` in `src/screens/episodes.c`, and
stand beside each one's speed). Those that are off stay off. Debrid with a key takes part: its speed is that of a file the service has for trying
it (`lv_debrid_sample`), so nothing goes into the account; only TorBox and Real-Debrid have one, the others count as middling. Real-Debrid, AllDebrid and Debrid-Link don't say what they have ready, so their share counts half. **Keep the best first** has it done
by itself once a week; one moved by hand, or a main one chosen by hand, switches that off. **Check speed** measures them all again (`src/screens/ep_sources.c`). One that didn't answer is asked
again the next time the app's open, and when none did, that's put down to the Wi-Fi and not to them. HentaiSea, AnimeSex, HentaiPlay, Hentai Uncensored, HentaiPRN and
Rule34s are read by one reader, `CARD_SITES` in `src/core/booru.c`. **Hentai.yoga** (`BK_HYOGA`: a card of its search page for each episode, its MP4 beside its picture; that page shows eight at most, so a longer show's come off the show's own page) and
**Hanimu** (`BK_HANIMU`: its API for other programs, hanimu.tv/api/v1) have no tags that say whose episode has a minor in it, so they've no list to look through (`lv_site_shows_only`):
they're only asked for a show the catalogue knows by its tags and lets through, and an episode's name, address and description go through the words after that. Hanimu lists more shows than any other
without a key, but its server sent no more than the first seconds of any of ten episodes tried in December 2026: it's off to begin with, and gives way to the next source when nothing comes. A source's
answers are kept for as long as the app runs. Favourite shows, the sources' order and what's being watched are kept on
this Vita (`episode_favs.tsv`, `episode_sources.txt`, `watching.tsv` in `ux0:data/LWDV00001`), not in the
vault, and nothing's written of what's watched in Untraceable (`src/screens/episodes.c`).

**JAV films** (`src/core/jav.c`, `src/screens/jav.c`) are there only once they're switched on: in the first set-up, or the **JAV films** row over the episode sources (`jav=1` in `config.txt`).
They have a section of their own, **JAV**, beside Home on the Episodes page as soon as they're switched on, saying what it's doing until the first films are there, with its own banner and rows (popular, new, then kinds), and are never among the other shows. Which films there are comes from Eporner's
search by the studios' labels, most watched first, and JAVGG's lists of the week's, the month's and the newest; what each is, from its page on **JAV Database**: name, who's in it, kinds, length, cover (the front half of the jacket on a poster, all of it on the wide card).
Over five hundred of them come with the app (`decor/jav_start.tsv`: the 930 most watched, read and filtered beforehand by the same code, `tools/jav-start.sh`; of those that are never shown it holds the code only), so every row is full the first time the page is opened,
a kind with fewer than six has no row, and the posters each row begins with are fetched onto the card beforehand, once nothing else is on its way (`jav_covers`). The rest are read only while nothing else is (`jav_waits`: no picture for a second, nobody going about the page), one at a time, 40 new ones a time; with the JAV tab open all of them (1800 known at most).
**Nothing on the page changes its place while it's looked at:** what's new joins the catalogue only once the tab is left, behind what's there, also in the row of new ones (`LV_JAV_LATE`), and has the place it's due from the app's next start on (`lv_jav_place`: right behind the nearest that's watched more).
What was read here is kept in `jav_db.tsv` and joins the catalogue as that's read. Nothing is shown before that page has been read, as its words are what the filter goes by, more strictly than anywhere else (`lv_jav_never`: school and uniform kinds too, as these are real people);
what it hasn't got isn't shown. A film plays from **Eporner** (in 480p first: the 720p one of a whole film is 2 to 4 GB), from **JAVGG** (the newest films, 720p in pieces; the player on its page is asked where, `javgg_video` in `src/screens/web.c`),
and, with a key, from **Debrid**: sukebei's torrents asked for by the film's code. Debrid is asked by itself for a film,
wherever it stands among the episodes' sources. What was read is kept in `jav_db.tsv`, not in Untraceable.

**What's new, and what isn't out:** the catalogue says when a show came into it (the number behind its poster's address) and how long each episode is. An episode under 200 seconds is a trailer
(`lv_cat_soon` in `src/core/shows.c`): such a show isn't on the banner nor in New or Popular, and its page says **Not out yet, only a trailer**. A source whose video of an episode is under
170 seconds (`LV_BRIEF`) comes after every other, says **Only a trailer**, and isn't kept as watched.

**A picture for each episode:** many a site has one picture for all episodes of a show. That's noticed by what they look like (64 bits of each, `lv_look_of`; `sp_twins` in `src/screens/episodes.c`): such a source's
pictures count for nothing, and others are asked. Where nobody has better, each episode in sight gets one out of its own video (`src/media/shot.c`): its header and the one keyframe at a third of it, 200 to 600 KB, one after
the other, kept on the card like any other. Not from Debrid, not in Battery saver, and not where memory is short.

**Subtitles** (`src/core/subs.c`, `src/screens/subs.c`): HStream has them as ASS and Hentaverse as WebVTT, a file beside the video. They're drawn over the picture, white with a dark edge; **CC** over the bar and
Settings › Subtitles switch them. An episode saved for offline has them kept with it on this Vita (not in the vault, and not in Untraceable).

**Debrid** finds episodes among sukebei.nyaa.si's anime torrents and plays them through your own
**TorBox**, **Real-Debrid**, **AllDebrid**, **Premiumize** or **Debrid-Link** account: the Vita sends the torrent's address to the service, which fetches it and gives a
link to the video. **It needs that account's API key, and without one it isn't used at all**: its row has one amber
button, **Add key**, where the others have their switch, it can't be the main source, and no search, not even one of all sources, asks it (`es_locked` in
`src/screens/episodes.c`). Its window (`src/screens/debrid_ui.c`) opens from **Settings › Debrid**, from the **Debrid** button in the episode sources' window, with ✕ on its row there (□ once there's a key), and from the
Browser's first window; it has episodes only, so the comic sources' window has no such button. On its left are the five services, each with a key of its own; the chosen one's is used. On its right:
that one's key (typed there or sent from a phone, the Wi-Fi transfer page's code leading to the right box; looked at by the service, changed, checked again or removed), a switch for **using Debrid** at all (the key stays; as the main source it leaves its place to the next) and what's wanted of the torrents
(`lv_torrent_wish` in `src/core/booru.c`): **What's taken first** (best for the Vita, quality then seeders or size, most seeders, largest, smallest), the **Qualities** left out, the **Largest file** an episode may be,
the language its **Subtitles** are first wanted in, **uncensored** ones first or only, **HEVC, AV1 and 10-bit** last, never or as any other, **Only what's ready** (what the service would have to fetch isn't shown;
a service that doesn't say beforehand is asked, and it's passed over and left out of the account again when it hasn't got it), and how long one that isn't ready is waited for. They're in `config.txt` (`debrid=`), and take effect as the window's shut.
**While a torrent is being fetched** the player waits for it and says what the service is doing, how far it is and how fast (a bar that slides to and fro as long as that isn't known), and the
video starts by itself the moment it's there (`debrid_wait`, `src/screens/web.c`). □ tries another source, ○ leaves; the service goes on fetching it, so it's ready the next time.
The window and the row say whose account it is, its plan and how many days it has left; a key that isn't taken (**KEY REFUSED**) or an account without
a paid plan (**NO PAID PLAN**) locks the source again, which is noticed the next time the app's open or as soon as the service refuses something.
The keys are kept on this Vita's card only (`debrid_keys.txt`; the chosen one's also with the other sites' keys, its service before it: `tb:`, `rd:`, `ad:`, `pm:`, `dl:`). What's likely to play well comes first (720p, H.264), and what TorBox or Premiumize has
ready before the rest; a torrent it would have to fetch first comes after every source that plays at once. Such a one is waited for in the
player, with how much of it is there, as long as it gets further, and starts by itself. Nothing's put into an
account for a preview or a speed check (`src/core/debrid.c`). Wherever an episode's said to be by Debrid (its row on the show's page, **Where to watch**,
Quick play, the player and its waiting box), the line under it says which torrent it truly is: "sukebei.nyaa.si · Group · 1080p · 52 seeders", or
the torrent's number for one that's gone on with (`lv_torrent_from`).

**The catalogue** is kept whole on the card (`shows_db.tsv`; fetched anew after a week), so looking through it sends
no name anywhere; its posters are asked for two screens ahead of what's in sight (`er_later`), and those of all other rows are fetched onto the card while nothing else is on its way (`ep_far_ask`); they come as WebP 160 wide, about 8 KB each (320 or 480 where they're shown
larger). A show with a never-shown word among its tags or in its story is left out of it. **AniList**, its
adult anime only, has the wide banners, scores and stories, and **HentaiMama**'s search is for shows it
hasn't got: both are sent the show's name and nothing else, and a match counts only if the names are nearly
the same (`LV_SHOW_SAME`; season numbers must agree). The
answers are kept in `ux0:data/LWDV00001/shows2.tsv` (not in Untraceable). Settings, **Banners and stories** turns
those two and the pictures below off (`src/core/shows.c`, `src/screens/shows.c`).

**Pictures from elsewhere** (only pictures; names, scores, tags and stories stay the catalogue's and AniList's). AniList has a banner for a quarter of the
popular shows and an eighth of the rest. The others get one, in this order: a 960x540 still of an episode from **hstream.moe**, one from **HentaiOcean** (up to 1920x1080, the newest episodes
first), from **HentaiWorld** (1280x720) or **HentaiPlay** (704x400), one from the show's page on
**HentaiMama** if it's wide enough, a still of its first episode on **Hentai Moon** (up to 854x480) or **HentaiSea** (480x270), which have most of the old ones, the catalogue's own picture where that's a wide one, and last one made of the poster. Of the 48 newest shows
37 have a wide picture that way (22 without the three), of the 57 most popular 56; of all 833 it was 490 before Hentai Moon and HentaiSea were asked, and of 60 of the rest those two had 47 (December 2026). A poster that turns out to be a wide picture, or that
can't be had, is replaced by AniList's cover or hstream.moe's. No show's name is sent to hstream.moe to find out what it has: its list of all episodes (47 KB) and HentaiMama's of its shows (27 KB) are read
once a week (`shows_hs.tsv`, `shows_hm.tsv`), HentaiOcean's each day (7 KB, `shows_ho.tsv`), HentaiWorld's and HentaiPlay's (`shows_hw.tsv`, 0.4 MB; `shows_hp.tsv`) once a week too, and looked through here;
only the pictures themselves, and, for a show nobody else has a picture of, HentaiMama's page and a search on the two video sites, are asked for. One that nobody had a picture of is looked for again after three days.
It's a thread of its own, so a banner waits for nobody's answer: the first source that's known gives it, and one that can't be had makes room for the next. What was found is
kept in `show_pics2.tsv`.
**The banner over the page takes only pictures drawn to be banners** (`show_proper`, `cat_proper`): AniList's, or that of what the show goes on from or was made of (about 3 of 10 popular ones have one). No still, no
poster: a section where nobody has one shows popular shows that do, and while AniList is being asked its place is held. Posters are left for when AniList can't be reached, or is off in Settings. The banner's next picture and the one before are made ahead, and the connections the first pictures come over are opened while the catalogue's still being read.

**TMDB key** (Settings, `src/screens/tmdb_ui.c`): with the user's own free key for The Movie Database, a show whose logo isn't known otherwise has it looked up there (`src/core/tmdb.c`, asked for by the picture threads:
`tmdb_next` in `src/app/netpics.c`). It's searched for by its first two names; taken is only what's animated, has exactly one of its names, is of the same year give or take one, and has no never-shown word in its own names; then its
logo in English, else without a language, else in Japanese (PNG only). Asked is only about shows the catalogue lets through, and that there's none is kept for a month. The key is in `tmdb_key.txt`, goes to api.themoviedb.org only, and a refused one isn't used again till it's changed.
Written from what's publicly known of TMDB's API (their site asks not to be read by programs like the one that wrote this), and tried against made-up answers only.

**The banner's title is the show's own logo**, clear round its letters, in place of its name in the app's font (`ep_name` in `src/screens/episodes.c`, `src/core/logos.c`, `src/media/mark.c`). There's no list of
them that may be read without a key of its own, so they come from three places: 19 that were looked at one by one (`KNOWN`: from the shows' own websites; the comics they were made of have them too), a show's
website where AniList names one of the kind AnimeFesta's shows have, and a comic's own page on Manta or Tappytoon (33 of 395 popular ones, December 2026). A name, its logo or its lettering, is asked for after every picture in sight has been, two logos at a time at most. **A card's is asked for in the very frame a button is pressed**, before the ring has got there, one more at a time if need be; and those of the
cards round it at the same time, crosshair-wise: right, left, below and above, the way it's going first (`ep_names_near`). With the D-pad held no logo is looked up on the way, and one not here after 40 frames makes room for the lettering, which is made meanwhile. A logo is trimmed to its letters, fitted into 448x118, and given a light rim where
it's too dark for the page; a poster or a photo is refused. One in Japanese letters has the name small beside it.
**For all others the title is lettered** (`src/media/letter.c`): one of fourteen faces that goes with the show's genres, the same each time, its lines set to each other's width, in the strongest colour of its own banner
(`lv_tint_of`), with an outline, some with a side or a slant. That's the app's own work, not the show's logo. A name in letters the faces haven't got, or too long to be read, stays plain text.
**The banner goes on after six seconds** (`HERO_STAY`): the next picture comes in over the one before, which is left behind at a third of its speed and goes dark; the words are out first and in last. The pill of
the one shown fills as its time goes by. A finger takes it along; let go of past 30 %, or flicked, it goes on, else back (`hero_pull`).

**An episode's own still** (`sp_pic` in `src/screens/episodes.c`). What the sites have for their episodes differs (December 2026): stills 320 to 1280 across on Hentai Moon,
HentaiMama, HentaiPlay, HentaiSea, HentaiCity and Hentai Uncensored, 192 on Hentaigasm, and only upright posters on MioHentai, HentaiWorld, HentaiPRN and HentaiOcean
(`lv_still_worth` in `src/core/shows.c`). So **hstream.moe's of that very episode** comes first (960x540, for 26 % of the catalogue's episodes): its address is made of the show's
name, so it's there before any source has answered. Where hstream.moe hasn't the show, HentaiOcean's still of the episode, at an address made the same way. Then the source's own; where that's only a poster, one more source that's on and has real stills is asked for the show (one at a
time, three at most, not in Battery saver). Of the episodes found, 39 % had a cropped poster before; now about 5 % have one, made into a wide picture instead of cut to its middle.
The stills of the show that's chosen on the page are fetched before it's opened, and the next four rows' before they're scrolled to; the sources' own are kept by address for the last 60 shows (`episode_stills.tsv`, not in Untraceable),
so they're there at once the next time too. Until one's here its row shows the show's own picture, and the still fades up out of that.
A card that stays chosen for half a second has its show looked for already (`ep_look_ahead`): on the main source and, where neither that nor hstream.moe has real stills, on the first
that has. The page then opens with its episodes and their stills. Pages alone are read for it, no video and nothing of a debrid service; it's given up when another card is chosen, and it isn't done
in Battery saver or for a banner that goes on by itself. Whether hstream.moe has a show by its own name is known from its list, without a question (`cat_told`): where it hasn't, the source with
real stills is asked right beside the main one, before AniList has said the show's other names. What AniList says is given out at once, and each of HentaiMama's answers as it comes (`shows_got`).

**Comics.** The same page for comics (`episodes.c` draws both; what's the comics' own is in `src/screens/comics.c`). Its
catalogue is **AniList**'s adult manga and webtoons (`src/core/comics.c`), with their names, covers, banners, stories, scores and
categories. One without a banner has the wide picture its publisher's own page names, 720x330 to 1200x600: TOPTOON's, Toomics', the French, German, Spanish and Thai editions of Lezhin, Delitoon, Bomtoon's Taiwanese one,
Comic Days, Young Jump, Young Magazine, Gangan Online, GANMA! and WeComics (`lv_comic_page`; the Korean Bomtoon and Lezhin's own show theirs only to who's signed in). The page's address comes with AniList's answer, and it's read only as the comic is
about to be shown (`LV_WIDE_OF`, `src/app/netpics.c`); a publisher's own sign isn't taken for a picture (`lv_wide_of`). Of the 50 trending ones 43 have a wide picture (28 a banner), of the 50 most popular 47, of the 50 from Korea 46; the newest have none anywhere (December 2026).
The banner over the page shows only comics that have one, the trending first. The rest, and any whose wide picture hasn't come within half a second, show a landscape piece of their own cover, cut where the faces are likely to be
(`src/media/cut.h`: skin tones, sooner near the top; 0.3 ms on a PC); the banner fades in over it. The catalogue isn't fetched whole: the home page's rows are three questions, asked again after twelve hours (they're on the
card meanwhile, `comics_0.tsv` to `comics_2.tsv`, not in Untraceable), a section brings fifty more as it's scrolled, a search is
AniList's own; at most 24 questions a minute.
**The first opening of each session is watched over** for half a minute (`cm_net`), as Comics has closed the app on a real Vita and never did here. What every thread is at, where the page has got to and how much memory is left are written
on the card as they change (`src/core/trail.c`, `comics_trail.txt`; of an address only the site), and taken away again if nothing happens. Should it close the app, the next start says so in a window with those lines and the Vita's own (`src/screens/closed_ui.c`),
and Comics opens with a step less: with plain names, no logos or lettering (1); without its banner too (2); without the sites, AniList's rows alone (3); as the main source's own list (4). A step more is tried a week later, or all of it with □ in that window.
Where an app before this one was closed by it, it begins with step 3 and has one more each time it's come back to after a good look (four seconds at least), or at the next start. The titles come last: Comics had been fine till those came.
**Featured**, after the trending ones, are the comics Omega Scans and MangaDistrict show on their front pages, with the wide pictures made for that (1080x400 to 3000x1600; `lv_comics_front`): asked twice a day,
kept in `comics_3.tsv`; at home the banner over the page shows one of them after each trending one. Each opens on its own site.
**What it hasn't got**, doujinshi above all, has rows of its own: **New on …** between the home page's rows, for the sources that
are on; all of them in the section **On the sources**, where a row's **See all** opens that source's whole list; and in a search,
what each source found. Such a book opens on its source's own page; a series that the catalogue has by the very same name opens the
catalogue's, with that source asked first.
**Where a comic is read**: a main source and backups, as with episodes (`comic_sources.txt`), with the same **Best order**. A comic's page has its cover, story and
buttons at the left, its chapters at the right, or on a gallery site the books of it (its name at the book's beginning). It's
looked for by all its names, on one source after another until one has all of it; L and R go through those that have it, △ shows every
source, asks one that hasn't been, or searches by hand (□). When a chapter's pages can't be had, the reader goes on to the
next source that has it by itself. The place is kept with the source it was read on, and found again on
another by the chapter's number. Favourites are in `comic_favs.tsv`, a site's own books among the Browser's; what's hidden is in
`comic_hidden.txt`. What's never shown is looked for in names, categories and stories here, and more strictly than in a site's own
list: the page is the app's own choice of what to offer.

**Clips** come from the boorus' videos and from sites of their own (`src/core/clip_sites.h`): **Rule34.xyz** (its hentai, longer ones, 2D and Genshin Impact; its JSON answers a POST, tags and all, so what's never shown isn't in the list to begin with),
**Redgifs** (a token for the session, as its own page gets one), **Eporner**, and seven GIF sites that have their GIFs as MP4 or WebM: PornoGifs, GifPornTube, ThatPervert, HardcoreGify, HentaiGifz, Whentai and
Free-Hentai. **HentaiGif** has moving WebPs and **PornGifs** GIFs: neither is a video, so they play as GIFs do (`src/media/webpanim.c`, `app/gifplay.c`). XGifsBR isn't in: hardly any of its GIFs says who it shows, and characters who are minors in their shows are among those that do. Rule34Video is gone: its certificate is broken for everybody (December 2026). What a list doesn't say, the video's own page does,
whose tags are checked again. **Check sources** in the sites window asks every source of the tab, four at a time, and
moves the ones that don't answer to the end, greyed; one that fails while it's shown offers the next of its own kind, clips after clips (`src_next_offer`) (the button sits centred between the tabs' pill
and the ✕). Each site keeps its own order, time span and ratings (`site_prefs.txt` in the app's data):
going back to a site brings back how it was last searched. hanime.tv and MissAV are listed but locked: both only answer after a
Cloudflare browser check, which an app can't pass. Sakugabooru brings anime animation clips; Xbooru Comics and Danbooru Comics are those sites' comic pages. Gelbooru and Rule34 are there too, with your account's API key (Filter → API key: the user ID and the
key from the site's My Account → Options). As on the desktop, posts tagged as sexual content involving
minors are never shown or searched for.

The search box opens the search sheet: type a search, bookmark it, the tags most found in the results
so far (✕ adds one, □ leaves it out), recent searches and bookmarks (on any site). Filter also has
**Top of** (today, this week, this month: Danbooru's `age:`, e621's `date:`, Moebooru's `date:>=`),
**Hidden tags** (posts with any of them never show), and **Saves**: Vita size, or the original at full
size.

**Light on the network and the card.** The grid loads each site's small preview (150-360 px), the full
view its sample (~850-1500 px, made for screens), never the original. Cards that would stretch their small
preview by more than an eighth in the largest layout (by more than half in the others) get the site's larger one
once the screen's at rest and every card in sight has its small one (`preview_larger`, `ask_larger` in
`src/screens/web.c`): the site's middle size where it has one (Danbooru's 720 px, a video site's still from the
player), else the sample, which the full view then takes from the card. Two at a time, at most 2 MB each, none in
Battery saver or while memory's short. Saving keeps a JPEG sample as it
is when it fits 1920 x 1088 (a Vita screen at 2x zoom) and otherwise makes one at that size; PNG and
WebP become JPEG (the format the Vita decodes fastest). A Konachan wallpaper saved this way is 758 KB
where the original is 22 MB. Its thumbnail is a JPEG as tall as the largest cards (288 rows), its
row is *appended* to `index.csv` (the file isn't rewritten), and in an Untraceable vault all of it is
encrypted. GIFs and videos are saved as they are. A preview that's a GIF or an animated WebP itself shows its
first frame; one that can't be had or read is made from the sample, then from the file (`preview_other`). Saved posts carry a ✓ in the grid and aren't saved
twice. The items are ordinary vault items (the PC opens them too), just Vita-sized.

HTTPS is checked against Mozilla's roots (`cacert.pem`, from curl.se) and, for sites that don't send
their whole chain, Mozilla's intermediates (`intermediates.pem`, from CCADB, as Firefox ships them):
both made by `tools/make-certs.py` into `certs.bin`, each certificate's bytes and its subject's hash.
A real Vita gives a process only so many of the system's own locks, and OpenSSL takes one per certificate it holds (they cost the
system nothing any more: "On a real Vita"), so the list is never loaded whole: each connection's store asks for an issuer by name and gets just that
one, made then (`src/core/net.c`). The test kit's Diagnostics say how it went. The app has its
own `inet_pton` (`src/core/net.c`): the Vita C library's answers -1 for a host name, which libcurl takes
for "an IP address" and then sends no server name (SNI) in its TLS hello, which most sites refuse.
A name the network can't or won't look up is asked for over HTTPS at Cloudflare (1.1.1.1), then Google (8.8.8.8), their certificates checked as any other's, and the site is
then reached by the address they give, its own certificate checked by its name: they learn that name and nothing else, and only when the network's own look-up failed.

**Favourites and long videos.** A long video (8 minutes or more, or from a source of whole episodes:
**HStream** (720p, its own tags), **Hentaverse** and **HentaiBros**, **HentaiWorld**, **HentaiCloud**, **HentaiCity**, **Hentaigasm**, **MioHentai** (its lists from the site's own JSON) and **HentaiMama** (its MP4, 720p where the player names one, found when played: the episode's players asked for, then its player's page read) (each episode's own page read before it's shown:
its title, description, categories or tags checked against the never-shown words, its MP4 found
there; the answers kept for the session), Hentai Episodes and Uncensored Episodes (xvideos' hentai
search of 10 minutes and longer), **Hentai Moon** (a KVS site: a video's page names its MP4s, its cookie going along with the file)) gets two buttons in the full view instead of Save: **♥ Favorite** keeps
only its link (□), **↓ Offline** downloads it into the vault (START; asked while it's still coming, the
save goes on with its download). A comic's page has the same two (□ and △). The **Favourites**
screen (the ♥ in the Library's Videos and Comics modes) lists them, a tab each: Play or Read, Make
available offline, Remove (`src/screens/favs.c`, `ux0:data/LWDV00001/favorites.tsv`). Signed in to Google
Drive, the list is **shared both ways** by every Vita on the same Google account: when the screen
opens, with its ↻ button or SELECT, and after each vault sync. It's kept as `favorites.tsv` in a
**Lewd Vault (Vita)** folder of its own in Drive (not in the vault's folder: the vault's format doesn't
change), merged with the list both last agreed on (`src/core/favmerge.c`): one added on either side is
kept, one removed on either side goes; up to 2,000 of them.

**The next episode.** Nothing is swiped to by accident: sideways a finger moves along the episode, L and R ask first. In the last twenty seconds a window comes up with the next one's
picture, its show, name and number, and a ring counting down (eight seconds at least): ✕ plays it now, ○ stays (`src/screens/next_up.c`). Only its picture is fetched before that.

**Picking up where you left off.** A Browser episode closed more than 10 seconds in (and more
than 10 from its end) starts there next time (`ux0:data/LWDV00001/web_resume.tsv`, by the post's address, the
last 200, each with the video's length for the catalogue's progress bars); while it's still
downloading, once that far has come.


**Offline copies are as sharp as the screen.** The long-form sources' files are 480p to 720p already. A booru keeps only its
original: up to 720p it's taken as it is; when it's bigger and Settings › Video conversion is turned on (it starts off; with it
off, such a video stays a favourite), the Vita (which can't re-encode video) hands its address to a
**conversion service** with your own API key, CloudConvert, FreeConvert or Rendi, tried in that order,
which makes an H.264/AAC MP4 of at most 960 pixels each way (960 x 540, or 540 x 960 for a tall one) the Vita then downloads into the vault (`src/core/conv.c`). Add keys
in Settings › Video conversion, or paste them on the Wi-Fi transfer page (they're long); they're kept
in `ux0:data/LWDV00001/convert_keys.txt` only, and the service sees the video's address. With no key,
such a video stays a favourite.

**Smooth motion** (Settings, Playback). **Even**, as it comes: only the video's own pictures, whole and sharp, each up for as evenly long as the screen's 59.94 a second allow; where one gives way to the next
within a screen the two are drawn mixed, by how much of it is each one's. **Off**: as they were made. (Pictures made up between them smeared and stuttered on a real Vita: that choice is gone.) With Even a video at a whole
rate is played a thousandth slower, sound and all, so its pictures fall on the screen's own beat (at 60 one was left out every 17 seconds). Let go of 2x or 4x, a video slows down through the
few pictures it had decoded for that, never standing still on one (`sw_slows` in `src/media/video.c`).

**The Vita has one video chip.** The player on screen has it, streamed or saved: one that's closing, or one made ready ahead, gives it up first (`chip_take`, `src/media/video.c`). A streamed video begun without
it was on the processor, too slow for 2x, and turned that down. A video the chip refuses is only tried on the processor where that keeps up. One whose sound goes on while no new picture comes is begun again
from there by itself (`sw_watch`).

**Videos play as they download.** The file goes straight to the card (`src/media/stream.c`) and its player
reads it as it comes (`lv_video_open_growing` in `src/media/video.c`).
- **When it starts:** as soon as what's here and the speed the rest comes at say that it won't run dry, by
  the video's own table of where each second lies in the file (`src/media/ahead.h`): about a second into a
  good line, later when it comes slower than it plays or in bursts. When it does run dry, sound and picture
  stop together under a ring that fills ("Buffering 40%"), and the next start is a little more careful.
- **Anywhere at once:** a jump asks for what's missing there, from the nearest key frame on; the bar shows
  every part that's here. An MP4 whose index is at its end has that fetched first. The Vita's own player jumps
  like that too: it's only sent on once what it will ask for is here (`av_step` in `src/media/video.c`).
- **Bigger than its room** (over 1.5 GB, or than what's free on the card): a part of it is kept, 60 % of that ahead of where it's being watched, and moves along with it (`roll_place`): what's furthest from there
  gives its place up. From 64 MB of room on; only its saving needs room for all of it.
- **Connections:** one, and a second only where it's needed and brings more. One that falls silent is
  replaced after 1.5 to 6 seconds, the sooner the less there's left to play.
- **Broken off:** it's asked for again by itself, after 5 seconds, 10, 20 … ("Trying again in 4 s"), or as
  soon as the Wi-Fi is back, and goes on where it stopped. A video's address that has run out is read again
  from its page.

**Videos in pieces (HLS)**, an address ending in `.m3u8`, play like any other: `src/media/hls.c` reads the list, takes the biggest size up to 720p that the Vita's hardware decodes and the original
sound, and gives every piece a place in one long file, wider than the piece can be; what's left over is filled with the format's own empty packets, made as they're read, so they take nothing on the card. So
the length and every second's place are known from the start, and a jump asks for that piece next. Up to four come at once; one that falls silent gives its line to another and is asked for again, and a
piece that never comes ends it with "The site sends nothing", after 25 seconds without a byte at the video's beginning (there are other sources) and 60 later. A slow one isn't silent, and time without Wi-Fi or asleep doesn't count. A piece under a key the list itself names (AES-128) is opened
with it; a list that wants a licence (DRM) isn't played. Saved, it becomes a proper MP4 with the same pictures and sound, made as it's written (`src/media/remux.c`), so nothing of an Untraceable vault is on the
card in the clear. These have no moving preview on their cards.

Only a site that sends nothing but whole files can't be jumped ahead in: the place asked for is kept and the
video plays on once it has come that far, with how much is missing (it's asked for a part again now and then: one
such answer isn't taken for good). Before it's opened, nothing of a video is fetched but what its card's moving preview takes
(below). Four files are kept: the video shown, the two before it
and the one being saved. So going back plays at once, and a video left part way goes on downloading from
where it stopped. The Vita stays awake while one runs; last time's files are deleted from the card at the
start.

**Saves run in the background**, one after another, up to sixteen waiting, and give way to whatever you
watch meanwhile; a video can be saved while it still downloads, and what's here of it isn't fetched again.
A chapter's pages are fetched while the ones before are written. A page that doesn't come is asked for up to
four times, a few seconds apart, and lost Wi-Fi waited for (two minutes at most); six in a row that never
came, and it stops asking. It says when some are missing, and the same comic saved again fetches just those.

**Hide AI-made**, a switch in the Browser's Filter (off to begin with), leaves out what's AI-made on every source: by its tags on the boorus, by its
title on the video sites and among the comics (`lv_hide_ai`). Your favourites stay as they are.

The one filter that isn't a setting: anything involving minors is never shown. A page that's left out as a whole, by that, by your ratings, your hidden
tags, Hide AI-made or English only, isn't the end of a list: the page after it is asked for (eight such in a row at most), and its site isn't taken for one that doesn't answer.

## Wi-Fi transfer

Settings → Wi-Fi transfer: while that screen is open, the Vita serves a small page at
`http://<its address>:8080` (shown, with a QR code for a phone). Pick or drop pictures and videos on it
from a phone or PC on the same Wi-Fi; each goes onto the card and into the vault (the Browser's save
category, or "Wi-Fi"), with a card-sized thumbnail for pictures, encrypted in an Untraceable vault.
The screen also shows a pair code, new each time it opens. With it, the Lewd Vault desktop app (Add →
PS Vita) lists the vault, gets items from it and sends items to it with their category, levels, tags
and collection; an item already there is not taken twice. Without the code nothing in the vault can be
read from outside; after ten wrong codes none is taken until the screen opens again. The page needs
no app: **Browse the vault** on it takes the same code, shows the items as thumbnails (search, a
category list) and downloads the ones picked. While a phone or PC has the page open, the screen shows
which (from its browser), and says so when it leaves; leaving the screen stops the server and the page
says the Vita stopped answering (`src/screens/wifi.c`; the page is `tools/wifi_page.html`, and the one for a Google Drive
key `tools/drive_page.html`, both with `tools/page.css`, made into `src/screens/wifi_page.h` by `tools/embed-wifi-page.py`).

The page sends in 4 MB pieces: a cut connection carries on from what the Vita has (`/upload-at`), and
up to four browsers are served at once. **Details** set a category, tags, the NSFW level and stars for
what's sent; a dropped or chosen folder becomes a collection. Browse downloads one file each, or
**As one ZIP** (made in the browser). On a phone the page can be added to the home screen.

**The desktop app** finds the Vita (it answers `LVVITA?` on UDP 8081 while the screen is open) and
syncs with it: `/sync/state` gives this vault's `edits.csv`, `deleted.csv`, `views.csv`, places in
videos and `favorites.tsv`; `/sync/apply` takes what the PC worked out (details, deletions, counts,
places, its favourites, merged with ours against `DATA/fav_pc_base.tsv`); `/sync/health` lists files
missing from the card, items without a thumbnail and items in twice. Each is made on its connection's own
thread, the changes to the vault a few at a time between two frames (`src/screens/wifi_sync.c`,
`src/core/pcsync.c`). An answer that would have something missing (no memory, the card not reading) isn't
given: the PC would take what isn't in it for deleted here. Videos without a length (sent from the PC) get it, and their size, from their file's
header in the background (`src/core/mediainfo.c`), so Clips and Episodes tell them apart.

## From Vita to Vita

The Wi-Fi button in the Library's or the Browser's header → **Another Vita** (`src/screens/near.c`), on both: one on **Receive**, the other on **Send**, with what's to go: what was picked (also **Send them to
another Vita…** in the sheet for what's picked), what the Library shows (a book on the shelf stands for all its pages), or all of it. The sender finds the others that wait by themselves, each with a number of four figures that's
also on its own screen; choosing one asks there, and nothing goes before somebody has said yes on it.

- **Over the Wi-Fi both are on**, the first choice: the one that takes has the transfer's server on, for this alone. **Vita to Vita, without Wi-Fi** is chosen by itself when there's none: the Vita's own window joins the two
  (ad hoc). Bluetooth isn't used: a Vita has it for pads and headsets only, and it would take ten times as long.
- **What goes along:** tags, levels, stars, categories, collections, where it's from, when it was added, and its small picture. Not how often milked or viewed: that's each Vita's own.
- **What's there already isn't sent** (the same name, added at the same moment). A file goes in pieces of 4 MB: when the connection breaks it's tried for a minute and a half and carried on where it was, also on another day.
- Files go over the network as they are, as with the page: into an Untraceable vault they're encrypted there. An unfinished one is `incoming-*.part` in the app's folder until it's carried on, a week at most.

How the two talk is in `src/core/near.c` (its test: `tests/near_test.c`). The way over Wi-Fi was tried between two emulators; ad hoc, which the emulator hasn't got, on no real Vita yet.

## The Wi-Fi check

The Wi-Fi button in the Library's or the Browser's header → Wi-Fi check: a window over the page that measures the
connection as it opens and shows

- **how fast it is**, down and up: right then while it's measured, then the average, the best second and what it usually
  is; and how soon a request is answered. A check takes about ten seconds and as many megabytes as fit in them (at
  20 Mbit/s about 17), to and from Cloudflare's speed test (`speed.cloudflare.com`). ✕ checks again, ○ closes it and
  stops a check;
- **what comes and goes right now**, the last twenty seconds of it on a graph: everything the app loads and sends;
- **how long things take to load**, on average over about the last thirty of each: a video until its first picture (one
  made ready for the Vita first doesn't count), a picture until it's shown, a preview, a list of posts, a comic's page;
- **how well the router is heard**, and whether the **Wi-Fi Turbo** plugin is there, by the list of plugins the Vita
  loads (`ux0:tai/config.txt`, or `ur0:tai/config.txt` where there is none): on, switched off, or not installed.

One of the girls says what it comes to (not with Settings › Decorations off, or in the battery saver).

## The LiveArea

The logo is the zipper heart, `logo.png`: `tools/make-logo.py` cuts it out of `tools/logo-src.webp`
and brings it round to the app's rose and plum; it also makes the loading heart (`splash.png`), the
logo itself at the loading screen's size, which the screen shows dark and fills from the bottom. The bubble (`icon0.png`) and the
cover (`pic0.png`) are made from the logo by `tools/make-livearea.py`.

The page behind the bubble (`sce_sys/livearea/contents`, drawn by `tools/make-livearea.mjs`): the picture with the
app's name, and the big heart, which starts the app when it's tapped. It's style `ad0`, the one without a gate, so
without the system's Start rectangle: it has one frame, 840×414 at the page's foot, and the frame's picture is the
heart, no larger than it's to be seen (the system draws its selection round that picture), with the target `psla:eboot` (`psla:` is the app itself, what follows only a word it's told). A new page shows
once the VPK was installed again; `content-rev` in `template.xml` goes up with each change. (There were two frames
that opened a vault straight away, by `psgm:play`; a real Vita never passed those links on, so they're gone.)

## Google Drive

Settings → Google Drive keeps the vault in step with the **Lewd Vault** folder the PC syncs to Google
Drive (Settings → Storage → Google Drive over the web): both ways, with `src-tauri/src/gdrive.rs`'s
rules (`src/core/drive_sync.c`). Changes go to the other side; a file is only deleted on one side when the other
deleted it and it hadn't changed since, and never on a first sync. More than twenty, and more than half of a side:
it's asked about first (Drive keeps what goes in its trash for 30 days, the Vita in the vault's `_trash`). So is
putting a second vault of this Vita's together with a folder that goes with another one (`drive/folders.txt` says which).
When both sides changed a loose file, the later one to sync keeps Drive's beside its own as `<name> (from Drive)`. An
Untraceable vault syncs with **Lewd Vault (encrypted)** and must have the same password. On a Vita with no vault yet, □ in
the picker gets one from Drive. What didn't go through is listed with its reason, and tried again by the next sync.

**By itself** (a switch there, off at first): the open vault, once it was synced by hand, about 20 seconds after it's
opened or the Vita woke, two minutes after something in it changed (five after the last one, at the soonest), and every
20 minutes for what other devices did (`synced_auto` in `src/app/synced.c`). Only while nobody touches anything, nothing
plays, saves or transfers and Battery saver is off. Mostly it's one question to Drive: are the lists there still the ones
the last sync left (`nothing_new` in `src/core/drive_sync.c`)? A whole one comes when they aren't, when something changed
here, and every six hours; new views and places alone wait for an hour. It never answers a question, makes a folder or
fills an emptied one: it stops until a sync by hand. After a failure it waits 5, 15, then 60 minutes.

**The lists** (`index.csv`, `views.csv`, the two logs, where videos were left) are never copied over one another
(`src/core/fold.c`): ours, Drive's and what both had after the last sync are put together, row by row and detail by
detail: the later edit of each counts, views of both sides add up, a deletion takes the item it was meant for, and
two new items with one number each get their own (a number is claimed in Drive before anything goes up under it). Drive's
are looked at again right before ours go up, and the whole is done over if they changed. `src/core/lists_card.c` puts
the outcome on the card in steps, noted beforehand (`_app/cache/drive/`), so that the power may go at any moment.
An open vault stays open: what came is put into it a few items a frame (`src/app/synced.c`).

What can't be seen isn't gone: with too little memory, a card that doesn't read, an answer cut off or
changes of ours not on the card yet, the sync stops before it does anything ("Nothing was changed").
Every transfer is checked by its md5 before it counts, up and down; a big one goes on where it broke off, even after
the app was closed. Small files go in one request each, up to four at a time, each with an id asked for beforehand, so
that one whose answer got lost isn't there twice. A file that was only renamed or moved isn't sent again. No Wi-Fi, or
a Google that's too busy, is waited out for ten minutes. A file it replaces steps aside until the new one is in its place.
Its transfers make way for a video being watched. Folders more than eleven deep are left alone.

**The key.** No build carries one, so everyone who uses this puts in their own: nobody's limits are shared, and there's
nothing of anybody's to be copied out of the app. It's free. The Vita's Google Drive page shows a QR code and an address:
the page behind it (`tools/drive_page.html`, served by the Wi-Fi transfer's server for as long as it's asked for) has the
steps, takes the key and shows how the sign-in goes. It asks for the six digits on the Vita's screen, which the QR code
brings along. The steps:

1. [Make a project](https://console.cloud.google.com/projectcreate) in Google Cloud. Who syncs a PC already takes that
   key's project instead: the `drive.file` scope only shows a key the files made by its own project.
2. [Turn on the Google Drive API](https://console.cloud.google.com/apis/library/drive.googleapis.com).
3. [Fill in the app's details](https://console.cloud.google.com/auth/overview): any name, your address, **External**.
4. [Publish app](https://console.cloud.google.com/auth/audience). In "Testing" Google signs the Vita out every 7 days.
5. [Create client](https://console.cloud.google.com/auth/clients), type **TVs and Limited Input devices** (the only one the
   device sign-in takes). The secret is shown only then: copy both, or download the file.

Then paste both on that page or choose the file; or type them on the Vita; or put them, or that file's text, in
`ux0:data/LWDV00001/google.txt` (`drive_key_from` takes any of these). Google deletes a client that isn't used for six
months. **Signing in** is Google's sign-in for TVs: the Vita, and that page, show a short code; type it at
google.com/device and allow it.

The key and the sign-in stay in `ux0:data/LWDV00001/drive/`, what was in step last in each vault's `_app/cache/drive/`.
It can be tried without Google: `tests/drive_mock.py` is a stand-in for the parts of Google it uses, and a
debug build talks to it when `ux0:data/LWDV00001/debug_drive.txt` holds its address.

## What plays

- Pictures: WebP, JPEG, PNG (decoded at screen size; zoom goes to 1920 px), and AVIF, which some comics' pages are (`src/media/avif.c`: FFmpeg's AV1 decoder).
- Videos with **H.264** (MP4/M4V/MOV, MKV, AVI, FLV, TS) are read by FFmpeg and decoded by the Vita's hardware
  (sceAvcdec, as the open-source Vita players do it), up to 1080p, wide or upright; an MP4 that can't be
  played so, or a build without the app's own FFmpeg, uses the system player (sceAvPlayer).
- Every other kind the sites have is decoded in software, on all three cores: **VP8, VP9 and AV1** (WebM, MKV, MP4),
  **HEVC**, H.264 the hardware doesn't take (ten bits, bigger than 1080p), and the older ones: MPEG-4 (DivX, Xvid),
  H.263, MPEG-1 and -2, WMV, VC-1, VP3 to VP7, Theora, Motion JPEG. What cameras, editors and old computers left in such files
  as well: DV, ProRes, DNxHD, RealVideo, Sorenson, Indeo, Cinepak, HuffYUV, Ut Video, QuickTime's and Microsoft's early ones,
  Flash screen recordings. With AAC, MP3, Opus, Vorbis, FLAC, AC-3, DTS, TrueHD, WMA, AMR, ALAC, PCM and the rest of
  their time's sounds. Smooth as it is up to about 480p (by its instructions counted on a PC, not timed on a Vita).
- **Made smaller as it's decoded.** What's bigger than the screen has any use for (1080p: half; 4K: a quarter each way) is
  brought to that size in one go as it leaves the decoder (`src/media/less.h`), ten bits and full colour too, and the older
  kinds (MPEG-1, -2 and -4, WMV1, FLV, H.263, Motion JPEG) aren't even decoded at full size.
- **More than there's time for:** the pictures nothing else is decoded from are left out, evenly.
- What's **too heavy** even so (4K, full HD of sixty a second in VP9) is made ready first: decoded
  once as fast as that goes, each picture made as big as the screen shows it, and put on the card as a light file, which
  plays from when the rest will be made in time ("Getting it ready for the Vita · 40%"). It's kept in
  `ux0:data/LWDV00001/ready` (256 MB at most, the oldest go first), so the next time it starts at once. Of a vault
  with a password it's encrypted with that vault's key; with an Untraceable one open nothing browsed is kept.
- GIFs show their preview clip (`_app/clips`); one without it (saved on the Vita, mostly) plays its own file, opened and
  on its card. A video that can't be played at all (its reason is said) shows its clip too.
- An Untraceable vault's files, videos included, are decrypted as they're read and never written
  out plain. Copies saved for offline go into it encrypted; a Browser video that plays while it
  downloads has to be a plain file on the card, so with an Untraceable vault open it's deleted as
  soon as nothing uses it (its view closed, the app put away, the vault locked).

Not on the Vita: adding your own files, Reddit/Bing, Chat.

## Building it

With VitaSDK (`$VITASDK` set) and its packages (vita2d, libwebp, libjpeg-turbo, libpng, FFmpeg; the
`vitasdk/vitasdk` Docker image has them all; for smooth video and quick pictures, FFmpeg and libjpeg-turbo as the
app wants them: below):

```bash
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=$VITASDK/share/vita.toolchain.cmake
```

```bash
cmake --build build
```

which makes `build/LewdVault.vpk`. `.github/workflows/vita.yml` does the same in CI. Add
`-DCMAKE_C_FLAGS=-DLV_DEBUG` for a build that logs to `ux0:data/LWDV00001/log.txt` and, for testing
in an emulator, reads a password from `debug_password.txt` there and an HTTP proxy from
`debug_proxy.txt` (with its authority in `debug_ca.pem`).

Testing in Vita3K works for the library, pictures, the Untraceable unlock, video (H.264 through its
stand-in for the hardware, VP8, VP9, MPEG-4) and the Browser (searching, previews, the full view,
saving). How smoothly H.264 plays on a Vita it can't tell: its decoder is the PC's. Its sceAvPlayer
stand-in can't play MP4 (it hangs or crashes the emulator), and its NEON emulation garbles WebP
*encoding* and zlib's unpacking: the thumbnail cache checks every thumbnail it writes by reading it
back, and if a compressed download ever fails to unpack the app asks for plain ones from then on. It
gets NEON's `vsubhn` wrong too, which FFmpeg's `simple_idct` ends on: whatever is decoded with that
(MPEG-1/2/4, DV, a copy made ready) shows green stripes there. The very same code run by qemu gives the
right picture, to the bit. None of that should happen on a Vita. What does matter on both: no `vita2d_wait_rendering_done()` while a
frame is being drawn. It isn't allowed there, and Vita3K loses what the frame had drawn so far.

## Speed

**Layout and gestures.** The Library's and the Browser's headers are one row of large buttons (the
Library: the modes, a category list, Filters, the sort, a Wi-Fi light that is green online and red
not; the Browser: the site, the search, Filter, the sort, the light). Scrolling down tucks the header
away and shrinks the tab bar to its icons; scrolling up brings them back. A sideways flick across the
grid changes the Library's mode or the Browser's site. The left stick and the D-pad tuck and bring back the
bar at once, with the row they go to (`chrome_lead`). The **tags sidebar** opens from the small arrow
at the right edge or a swipe in from it (a tap on a tag searches for it, a swipe left on it leaves it
out, a tap on a search word takes it away); a drag down the right edge is still the month scrubber.
**Save** in the Browser's full view opens the **save page**: a step a screen (how explicit, 0-10;
the category, or a new one; stars and whether to keep the site's tags), then an overview whose rows
go back to their step, and Save (Save now on every step).

**Scrolling never waits.** Cards whose picture isn't here yet show a loading ring; pictures are
decoded on other cores and put on the GPU at most 3 ms a frame; a flung grid asks at once for the cards
where it will stop (the slowing is the same each frame, so that place is known as the fling starts)
and none of the ones flown past, and otherwise the next screenful is fetched in the direction it's
going. A card still loading is its picture's own colour once that picture has been seen (its
thumbnail's average, kept by id in the vault's cache folder as `tints.txt`; never written for an
Untraceable vault), and the picture fades up from it.

**The Library's cards are there before they're wanted.** What takes a Vita long is its memory card: opening a file
takes longer than reading a small one. So the cards' copies don't lie in a file each: they're put together on a *shelf*
(`src/core/shelf.c`: batches of up to 4 MB in `ux0:data/LWDV00001/shelf`, encrypted for an Untraceable vault), a
screen's in a read or two, and the last ones read stay in memory (20 MB of it at most). Three threads decode them. With
nothing left to do they go on with the screens before and after the one shown, three quarters of it the way the page
is going (`src/app/ahead.c`: up to 36 MB, only while 40 MB more is free, given back when memory runs short or the
Library's left), so a page scrolled or flung only copies them into their sheet: 3 ms of a frame at most for those in sight, and for the rows after
them a millisecond, so that a row coming into view costs that frame nothing. What the Library shows first is noted;
the next time the vault's opened those cards are decoded while its lists are read. With all of that done and the page
still, the cards further down that have no copy yet get one. The first moment of each moving preview lies on the shelf as
well, all of a page's come at once, and the rest of each is read while that plays. The copies are the same pictures as
before, decoded in the same way; the ones an earlier version kept (`cards/`) are taken over as they're met, and that
folder goes three weeks later.

**Memory, with a margin.** Never right up to a limit: the C heap is 128 MB (measured in use: a few MB,
~30 MB while a big picture is decoded) and a big decode that would take it past 95% is made at the
screen's size instead; textures keep 8 MB of video memory and 16 MB of main memory free, going to main
memory when video memory is short, and not made at all rather than crash (`tex_new` in `src/app/base.c`;
a big picture's memory isn't cleared before the picture goes in: `tex_raw`).

The highlight ring that follows the buttons hides once the screen is touched, and comes back with the
next button press or push of the stick.

The tab bar is a pill floating over the bottom, with icons in the manner of iOS's symbols
(`tools/make-ui-icons.mjs`, drawn at exactly their size); buttons, chips and rows are at least 36 px
high and every touch target has a few pixels of slack.

**Every video in sight moves.** The Vita decodes one video at a time, so the cards don't play theirs: twelve
seconds of each in the Library, seven and a half in the Browser (from a tenth of the way in; all of a short one), thirty
pictures a second, are taken once, as fast as they decode, and shown one and a half times as fast, round and round, each
picture as big as its card shows it. `src/media/small.h` makes them small, `src/media/blocks.c` compresses them the way the GPU reads them, half a byte a
pixel, and `src/media/reel.c` keeps them on the memory card (`loops7`, up to 384 MB, the Library's; `loops7w`, up to 128 MB, the Browser's, so that browsing never pushes the
Library's out; encrypted for an Untraceable vault). A video that's saved has its own made right then, before anything else's.
The seven frames over a video's bar are made along with it (`src/app/strips.c`), one small JPEG a video in `strips` (48 MB at most, with the vault's key), so they're there when the bar's touched; a streamed one's are kept as they come.
A video that moves is then a picture drawn. It goes back to a picture that looks like the one after its last, with no
crossfade. In memory they lie in leaves,
textures of 1024 by 1024 with so many pictures each, 56 MB of them at most and only while there's plenty left: each video
in sight has its share of them (`src/app/loops.c`).
One thread reads what's kept, another makes what isn't, while the page is still and nothing plays, and drops it the
moment a video's opened: the first moment of each video in sight first (twelve pictures, played to and fro), then each of them whole, then a few of those
further down, so that they're there when you get to them. One that couldn't be made is tried again, later each time; a
video whose decoder needs more memory than there is to spare (4K without the hardware) stays still, until it's been played once and has its light copy; one during which memory gets short is tried again later, each time later still (`loops_short`). Settings,
Playback, **Moving previews**: all in sight, or only the chosen one, and why one couldn't be made; none in Battery saver.

**In the Browser too** (`src/screens/web_loops.c`), with a little of each video fetched for it: the few seconds its site
made for its own cards, where it names them (HentaiCity, HentaiWorld, XVideos: some hundred KB), else a part
of the video itself, at most 6 MB and mostly one or two, half a megabyte at a time and only a little ahead of what's being
made. **The first moment of each comes first, from memory** (`src/media/heads.c`): as soon as the list is there, the first
48 KB of each site's own clip, or the first 160 KB of a video, eight at once and on connections kept open, and the first
pictures are made from that without a file; the pages that have to be read for it are too. The next twelve cards the
way the page is going are fetched and made as well, so they move when they come into sight. The rest of each follows, a site's own clip
from memory too; the others' from the card, two at once, begun once every card in sight has its first moment (up to fourteen such parts are kept
there, and opened, such a video goes on from there). What the quick way can't read goes the other way from its start. All of it stops the moment a video or a picture is opened, and gives way to whatever plays or is saved. What was made
once is read from the card the next time; with an Untraceable vault it's only kept in memory, and what was fetched is
deleted. Where a site tells a video's tags on its own page only, that page is read first: one that's never shown doesn't
move, and its still goes as well.

**A card held** in the Library (`src/screens/held.c`) lifts out of the grid, larger, over a panel with its stars, level,
category and what else there is to do; a video plays there from its start.

**A finger held on the right half** of a playing video (not on its bar or a button) plays it twice as fast until it's lifted; it may drift up to 30 px, and the controls, if they're there, go.

**The rows above the Library's grid**: Continue watching and Continue reading also have what was left part way in the
Browser (`src/screens/carry_on.c`), with a crossed-out save sign, as it isn't in the vault. The favourites' row ends in
**All** when there are more than twenty.

**A video's card has its video's shape**, a portrait one's too. Most video sites don't say a video's size
(`guess` in `src/core/booru.h`): the Browser, the Videos page and the favourites take it from its preview, black or
blurred bars at the sides cut off (`side_bars` in `src/app/netpics.c`), and lay the page out anew with what's looked
at staying where it is. In the Library it's read from the file (`src/core/mediainfo.c`), for new saves and, in the
background, once for every video, since older saves have a made-up size (`dur_fill_tick` in
`src/screens/library_tools.c`; `video_sizes.bin` says which have been read).

**The turtle on a card** in the Browser: a video of 1080p or more, which is heavy for the Vita, and how large it is
(1080p, 1440p, 4K; `lv_post_res` in `src/core/booru.c`). A board says a file's size; where a site doesn't, the video
itself does once it's been opened, for its preview (which keeps it) or to be watched. A site the app plays a smaller
version of has no turtle for the large one.

**Categories** (the button beside the modes): a window with everything and the smart collections as tiles along its top, and under them your categories, three across, the ones with
the most in them first, each with a picture (one that's liked and looked at) and how many it has, counted with the mode and the filters as they are (`draw_cats_sheet` in `src/screens/library_tools.c`).

**Smart collections** (first in the categories' window): Unseen, Milked this month, Most viewed (in
that order), Short clips (GIFs and videos of 30 s or less) and New this week, kept up to date as the
vault changes. **Find duplicates** (Settings, Library): each thumbnail made into a fingerprint (a
difference hash), the ones that all but match grouped; the sharpest is kept, ✕ sends the rest to the
vault's trash (`src/screens/dupes.c`). **Choosing many** (hold a card): a sideways drag paints the choice over
the cards it crosses; △ gives stars, the level, a category, a tag, Milked, a collection, a slideshow
of just them, all or none, or the trash. The Slideshow page keeps **your own** settings under a name
(+ Save or R; a tap or L to use one, held to let it go).

**Each part on its own.** The app's parts (the Library, its full view, the Browser and its full view,
the video browser, Comics, Favourites, Settings) each hold what they show: textures, a screen buffer or
three, connections. Held and not drawn, that costs no time, so a part that's been left keeps it, and
coming back is instant; but they mustn't add up to too little room for what comes next. So when
memory gets short (checked six times a second), every part not on screen gives its memory back at
once (`janitor` and `release_hidden` in `src/app/memory.c`), the Library's own thumbnails too: off screen for
three frames or more, the GPU is done with their textures, so they're freed there and then. Before
something big is made (a picture at twice the screen, the system's video player) the room is made first
(`make_room`), and a texture that finds no room gets the others let go and is tried once more. If
memory is still short with every other part let go, the part on screen drops what it keeps just in
case (the full view's neighbours, the Browser's picture fetched ahead and the one behind, the spare
video frames) and nothing is fetched ahead for ten seconds (`shed_here`, `lean`). Their
lists stay, so coming back only fetches what's on screen. A debug build's `debug_lowmem.txt` in the
data folder makes memory always short, to test it. A
connection nobody has used for a minute is closed (`src/core/net.c`),
and the Wi-Fi server stops with its page. The sites' tiles and other small textures live in main memory,
in 4 KiB pages, not a 256 KiB granule of video memory each (fifty icons and forty site tiles were ~22 MB
of it; the icons share one sheet now). Debug builds log what's held at every change of screen (`res`
lines in the log).

**Videos have memory of their own** (`src/media/vmem.c`): the 26 MB of main memory the Vita keeps in one
piece, which nothing else in the app uses. The H.264 hardware's block and the frames live there, as
brightness and half-size colour (NV12, a third of RGBA; the GPU works the colours out), and stay from one
video to the next. So a video opens however full the video memory is, and leaves it to the pictures. The
hardware is asked once a run, with two tiny pictures, whether it can write there and in that form
(`avc_check` in `src/media/video.c`); if not, frames are RGBA in video memory, as before. A player whose
thread doesn't stop in time (a memory card that hangs) gives the hardware and this memory back at once, the
rest when it does (`lv_video_reap`): it used to keep them for good, and every video after it stuttered in
the system's own player until the app was started again.

**The memory card is left to the video.** The card does one thing at a time, and a folder on it has no
index: opening a file, asking its size or removing it reads the folder through as far as that file. So the
copies the app keeps (the cards made to size, 384 MB at most, in `ux0:data/LWDV00001/cards`; the Browser's
pictures, 96 MB, in `previews`) are shared out among many small folders. Each folder's oldest go when it's
past its share, 25 seconds after a start, one at a time with a rest before each, and none while a video is
open (`src/core/card.h`, `card_rest` in `src/app/base.c`). Files' sizes (Settings, a Drive sync) come from
reading each folder once, never one by one. Before, a full cache lost thousands of files in one go soon
after each start, and the card was busy with that whatever was playing.

**What runs beside a video gives way to it.** A save's file is written into the vault's `_app` first
(`coming-0.part`: a sync passes it over, and what's left of one is cleared when the vault is opened)
without the vault being held, then moved to its place and noted in `index.csv` in a moment
(`vault_bring_in` in `src/app/writer.c`). The vault used to be held for the whole copy, up to a minute
for a big video: no picture of the Library came meanwhile, and the app stood still once something was
rated or deleted. Such copies and a sync's checksums read the card 128 KB and more at a time, not the C
library's 1 KB, and at most 4 MB a second while a video is open (`lv_file_rest`). Over Wi-Fi, a save or
a sync takes a quarter of a megabyte a second at most while the video you watch is still coming
(`lv_http_set_later`), and the grid's previews wait until it's all here.

**Smooth, frame after frame.** Motion counts the screen's own frames, 60 a second, whether the app drew each
of them or not (`src/app/motion.c`, its curves and springs in `src/app/curves.h`): a frame that took two moves
things twice as far, nothing stalls or runs slow. A part of a page is moved, grown or faded as one (`GROUP`):
the matrix every vita2d draw goes through anyway is changed, so it costs nothing and can move by fractions of
a pixel. The page before, a window's blurred page and what a full view leaves behind are a copy of the frame
on show, made by the DMA (`src/app/turns.c`). Nothing slow is done on the drawing thread: once the app is up
it opens no file (what it needs from the card comes through `src/app/kept.c`, what it changes goes to the
writer), starts no connection and waits for no job. The network's base starts on a thread of its own at launch (the online light
shows offline until it's up), threads are made by a helper (`src/app/aside.c`: small jobs go to three that stay, there from the app's start; bigger ones get a thread a helper makes), the large textures that come and go with the pages are kept for the next one, made and given back by a helper (`src/app/bigs.c`), sounds and the sites' icons are read
beside the screen, the font's letters at the sizes used most and the app's icons under the loading screen, and
pictures that come in are put in a few at a time, none once a frame has spent 5 ms (`frame_busy`), the rest the
next frame.

**What every frame asks, it asks cheaply.** Each frame is drawn anew, so whatever's the same as in the last one is kept, not
worked out again. A poster with round corners is a strip and four see-through rows of points: made once for its size and
its crop, they're drawn wherever the card is (`src/media/rounded.h`, `draw_cover_round` in `src/app/pools.c`). What a card asks of its show
(its poster, its key, how far it's been watched, its lettered name) is found by where the show's text lies in the
catalogue, for as long as that catalogue is loaded, instead of its address being written out and hashed (`ep_pic`, `show_key`, `ew_at`
in `src/screens/episodes.c`), as a source is by its number (`es_vsrc`). A genre's row is looked for only till it's full. `fmaxf`, `floorf`
and the like are a few instructions where they're used (`src/core/quick.h`): the C library's are calls. A show's wide
picture, its blur and shade go four values at a time (`src/media/wide.c`, `src/media/four.h`). All of it to the bit what it was:
`tests/quick_test.c`, `tests/rounded_test.c` and `tests/wide_test.c` hold it against the way it was first written.

**Webtoon strips in a small budget.** A strip (700 x 23,000 pixels) is cut into page-sized bands
without ever being decoded whole: a JPEG a row at a time (a progressive one's coefficients, which
libjpeg keeps for the whole picture, are held compressed in RAM by our own backing store, ~7 MB
instead of ~50), a WebP a few bands per pass, a PNG in one pass (`lv_decode_bands` in `src/media/image.c`).

The drawing thread has the first CPU core to itself (every worker is pinned to the other two), the
clocks are set at launch to the highest a game is given (CPU 444, bus 222, GPU 222, GPU crossbar
166 MHz; not overclocked; the battery saver keeps them at the system's usual). Anything that takes a while
shows a loading circle. `index.csv`, `views.csv` and the app's own files are written by a writer
thread (for `index.csv` the drawing thread only takes a pointer to each row, the writer makes the
text: the vault's strings never change or go while it's open), videos are opened and closed on a thread of their
own, textures are freed three frames after they're let go instead of waiting for the GPU, and at
most six thumbnails a frame become textures. What a big vault takes long to go through (a search, the PC's
changes, the achievements) is gone through a few milliseconds a frame. Gradients are one stretched ramp, not a rectangle per
line. Debug builds log each screen's frame times (`perf ...` in `log.txt`); they were checked in Vita3K
pinned to one core and throttled to a quarter of it with a cgroup.

**Sharp at every size.** What's on screen is made at the size it's drawn, not stretched to it.
- A card's picture is made to that card's own size and drawn pixel for pixel, from a few sheets of video
  memory (`src/app/tray.c`). Making a picture smaller, each new pixel is a weighted sum of the old ones
  round it (`src/media/resize.c`): averaged in blocks, lines came out soft, and thick here and thin there.
- The full view's picture and a comic's page come at the size they're shown. Zoomed in, or small above
  its details, the picture is made again at that size once it has rested there a moment (`Fine` in
  `src/app/pools.c`).
- Letters, icons, discs and round corners are drawn once at the very size they're used, onto one sheet, and
  copied from there, so a line of text is one draw (`src/app/ink.c`). Shades, glows and rings are smooth
  shapes, not see-through boxes on top of one another (`src/app/light.c`).

Tuned for the Cortex-A9 (and checked against the optimisation guide the port was given):
`-O3 -mcpu=cortex-a9 -mfpu=neon`, unused code dropped at link time; sorting and filtering read a
32-byte record per item (one line of the cache) instead of its strings; the index's strings stay in the file's
own text, read once and cut up where it lies (`lv_csv_take`), not in thousands of small allocations; thumbnails decode on three threads of their own at card size and are kept
as small JPEGs (what's in "The Library's cards are there before they're wanted"); circles and round corners are one textured quad each instead of 100-triangle fans; no
per-frame work grows with the size of the vault; `app/` and `screens/` are compiled inside `main.c` (one unit, so
the compiler inlines across them); textures are only freed after the frame that may still draw them.

**Light on the battery.** Nothing runs in the background that the app doesn't need: no logs, trails
or watchers in the app (those are the test kit's). Every page is drawn sixty times a second, touched or not; only with
the battery saver on does an idle one make do with thirty. A window opened again over the same screen reuses its blur.

**Battery low.** The first time the battery is at 15% or less and not charging (looked at every ten
seconds), a glass card says so, with a little battery and the percentage. It goes after seven
seconds or with a tap, ✕ or ○, and doesn't come back in that run. Nothing else changes: the app
runs just as fast.

**Battery saver** (Settings · Appearance, its first row, with a leaf by a battery; also on the
first start's last card; off unless chosen). The clocks go to the system's usual steps (CPU 333,
bus 222, GPU and crossbar 111 MHz), the decorations and the glow behind pictures are hidden,
a page where nothing's pressed, touched, moving or playing for three quarters of a second is drawn every other beat
(every beat again the moment anything moves), and nothing is fetched ahead. Turned off, it's all back at once.

**Icons.** The small marks in glass bubbles (Settings' section headers, the first start's kickers)
are their own 18 px filled glyphs with their details cut out, drawn at that size; icons that pop or
beat are scaled only while they move, so at rest every one is sharp. No ring goes out from the video
player's play/pause any more.

**The buttons in a hint** are drawn as the ones on the Vita: ✕ blue, ○ red, △ green and □ pink, each on its dark disc,
L and R as the shoulder buttons, START and SELECT as their pills, and the D-pad with the arms that are meant lit. Any
text can hold them, as one character each, at whatever size it's written in: ✕ ○ △ □, Ⓛ Ⓡ, Ⓢ (START), Ⓔ (SELECT),
↔ ↕ ⇦ ⇧ ⇨ ⇩ (the D-pad). ← → ↑ ↓ stay plain arrows (`pad_of` in `src/app/ink.c`).

Every error message has a red alert mark and a small shake; lock and unlock messages have their own
marks. Settings has an icon on every row (red on the ones that delete); the health check, the
duplicates finder, Google Drive, the Viewing panel (a little picture of each size and orientation),
the stats' headings and the touch-lock pill have theirs; empty screens show a big mark in a floating
glass circle. All are in one sheet (`ui/icons.png`, by `tools/make-ui-icons.mjs`), from which the app
makes each at exactly the size it draws.

## On a real Vita

- **Drawing:** vita2d starts each frame's vertices at the start of one pool while the GPU may still be
  drawing the frame before (two can be queued), which garbled shapes. Each frame now starts in its own
  third of the 4 MB pool, in turn. Textures are freed three frames after their last use (or after
  `vita2d_wait_rendering_done()`). The frame waits for vblank with `sceDisplayWaitVblankStartCB()`.
  Every drawing call refuses a coordinate that isn't a number or is absurdly far off.
- **Lean:** nothing runs that isn't needed. Network threads start when the Browser, Drive and so on
  are first used, not at launch or when a vault opens. The sound mixer sleeps until a sound plays.
  Each frame's hand-offs from the workers are skipped without locking when nothing is waiting. What's
  left out is looked for once per post as it's read, never per frame. A rounded box is one draw (`stretched` in `app/text.c`), and so is each mark of the video
  controls, drawn once into a small picture as the app starts (`Mark` in `screens/video_controls.c`).
- **Threads waiting for each other:** the app has its own condition variables (`core/cond.c`). VitaSDK's
  lose a wake-up now and then (a save hung until something else woke its thread), and wake every
  waiting thread 2,000 times a second, about ten of them all the while a video plays.
- **Locks:** the app has its own mutexes and read-write locks too (`core/locks.c`), for all its libraries as well. VitaSDK's take a
  semaphore of the system's each, a read-write lock three, and OpenSSL has dozens of those for every connection it holds open. A
  process gets only so many (Vita3K gives any number), and with none left VitaSDK's lock says nothing and lets two threads in at
  once: that closed the app as Comics connected to its twenty sites. The app's are a number in memory; a mutex takes a
  semaphore only once a thread has had to wait at it, and does without if there's none. The test kit counts the system's objects
  (`core/objects.c`, "objects:" in its log), and gives out no more than the number in `ux0:data/LWDV00001/objects.txt`.
- **Threads, and which goes first:** every thread is made through `core/threads.c`, the libraries' own
  too. The app's jobs run on the second and third cores, after everything else; FFmpeg's decoders on all
  three, after the drawing; a video's sound first of all, then its pictures. VitaSDK's pthreads start each
  one ahead of the drawing, on any core.
- **A picture is on its way from the touch:** a finger resting on a card (or the ring, for a third of a second) has its
  picture fetched in the Browser and read in the Library, before the full view opens; never a video. In the Browser a
  JPEG is decoded while it's still arriving (`pic_get` in `screens/web.c`).
- **What threads share:** the vault is only changed on the drawing thread, with its lock (`vmx`) held; the
  others hold it to read, a few dozen items at a time (`Walk` in `app/vault_state.c`). The drawing thread
  doesn't wait for a job's lock frame after frame: held just then, it's the next frame's (`lock_now`). Taken
  in this order: `ixmx` (index.csv), `vmx`, then `smx` (the writer's) or `mx` (the pictures'). A flag that says
  something else is ready is set and read with `flag_set` and `flag_get` (`core/threads.h`): the Vita's cores
  see each other's writes in any order. No `__thread`: VitaSDK gives all threads the same copy.
- **When memory, the card or the power fails:** nothing's left out silently or taken for gone. A list is
  written whole beside the old one (`.part`), which steps aside (`.old`) and comes back if the power went in
  between (`lv_write_mend`). What the card refuses is kept and tried again, after 2 seconds up to a minute; a
  deleted item's file waits until the list without it is there. A file of the app's that can't be read isn't
  written over (kept as `<name>.unread` when it stays so), and a vault whose lists can't be read isn't opened.
  `tests/scarce_test.c` makes every single allocation and card access fail in turn, `tests/scarce_read_test.c`
  every allocation of the sites' readers: a post, or a chapter's pages, come whole or not at all.
- **The video player:** the sound is the clock. Pictures are decoded ahead on threads of their own
  and each is shown on the screen its time falls on (`media/pace.h`). Before it falls behind, VP8 and VP9
  are decoded without smoothing the blocks' edges, and a download beside them comes slower as long as what's
  here lasts; behind, pictures nothing else needs aren't decoded at all; after a seek, sound and picture
  start together. H.264 hardware that breaks down in the middle of a video is started again, the picture
  going on from the next key frame.
- **Sixty pictures a second.** At 720p the hardware takes about as long for a picture as a screen lasts: a little
  over it, and leaving out what came too late made 60 a second into 15 uneven ones. How long it takes is measured, and
  where that's more than there is time for, every other picture is shown, evenly, the ones nothing else needs not
  decoded at all (`LvThin` in `media/pace.h`): every other one, or only those others are decoded from. The next such video starts
  that way, and a 1080p one of sixty a second from its first picture on. Settings › Video player says how many different pictures
  a second the last video showed on the screen ("60 fps seen").
- **1080p, and other shapes.** The way games start the H.264 hardware takes 1280 x 720 at most. The system's own programs
  start the same hardware in two other ways (`AVC_WAY` in `media/video.c`), and other players for the Vita play 1080p by
  one of them, at up to about 40 pictures a second. So what the first way turns down is tried on those, each looked over
  first with two test pictures of that size (`media/avc_big.h`). Nobody can say what they do on every Vita, so while one is
  tried for the first time there's a note of it on the card (`video.txt`): if the app went down with it, that way isn't used
  again, until Settings › Video player is switched. A decoder of that size needs some 20 MB of video memory,
  which the app makes room for (`lv_video_wants`).
- **Too heavy to decode in time.** How long a picture takes is guessed from its kind and size, measured on its first ones, and
  weighed against how long it's up (`LvLoad` in `media/pace.h`): it's played as it is, or with every other picture where
  leaving those out is enough, or made ready first (`media/ready.c`), which is a player's download like any other
  (`LvGrow`): what's made is played while the rest comes. The biggest pieces of a decoder's memory come from beside the
  app's heap (`media/bigmem.c`): a 4K picture is 12 MB, and eight of them are kept. Which pictures nothing else is
  decoded from is read from the file (`media/spare.h`).
- **Whose time a picture has:** a video with B-frames is sent to the H.264 hardware in another order than it's
  shown in, and how the hardware hands its pictures back isn't written down anywhere: in the order they're shown or
  as they're decoded, with their own times on them or not. Taken for the wrong one, a video jumps ahead, back and
  on again several times a second under perfect sound. So the hardware is tried once a run with 17 tiny pictures,
  each its own grey (`avc_order_in`; `media/avc_steps.h`), and each picture gets its time by what that showed
  (`media/avc_times.h`); a picture is only shown once none before it can still come (`pics_sure`), and never one
  from before the one that's up. Settings › Video player says what was found, and what the last video was, what decoded it
  and how long a picture took. (Vita3K always hands them over in the order shown.)
- **What the hardware still holds at a key frame.** It keeps a few pictures back, and at a key frame that starts
  afresh (a skip lands on one, and encoders put one in at a cut or where everything moves) it may let those go.
  The times left waiting for them then went to the pictures after them: ahead, back and on again, worse with each
  key frame. So what it holds is asked for before every such frame and at the end (`sceAvcdecDecodeStop`), and
  thrown away at a skip, times and all (`sceAvcdecDecodeFlush`, or a new decoder); whether it does either is
  tried out in the same test (`avc_rest`, `avc_clear`). The four digits in Settings are those answers.
- **Touch** (`src/app/touch.c`): every report since the last frame is looked at, in its own time, so a tap within a
  slow frame counts; each finger is followed by itself, so two thumbs can tap in turn, and a hand resting on the
  edge is left out once another finger comes. What a held finger does calls `touch_used()`, or its lifting is a tap.
- **An item on the screen twice** (Continue watching, and the grid) has one picture, made for the bigger of the two
  (`card_wants_h` in `src/app/pools.c`).
- **Network:** the Net module, `sceNetInit` (its 2 MB buffer static), then `sceNetCtlInit`, quickly
  and only when something needs it. libcurl and OpenSSL (seconds on a cold start) start on the first
  worker thread that fetches, never on the drawing thread. No SceSsl/SceHttp module is loaded. Each request first
  checks `sceNetCtlInetGetState`: with no Wi-Fi it fails at once ("Offline"). TLS is libcurl with
  OpenSSL and the bundled Mozilla certificates (`certs.bin`), with verification always on. A certificate
  that looks expired or not yet valid gets a message to set the Vita's date and time. Connections belong to
  nobody: a request takes one that's open to its site already, whichever thread made it, up to eight are kept
  for a minute, and a site's address for a quarter of an hour. Previews come up to six at a time, a list's
  connection is made while the list is still being read, and what's no longer wanted is let go of at once.
  Connect times out at 12 s. A picture's asked for 6 s at first; a place that took longer is asked again with 40 (`lv_many_wait`), one such at a time, and what else there is of it stands in till it's there. A connection from before that stays silent is given up after 4 to 10 s, or when it
  breaks before anything arrives, and the request, if it only reads, made once more on a new one. Downloads go
  to `.part` files, which are removed on failure; one that breaks off part way is gone on with from where it
  was, up to five times in a row that bring nothing.
- **Sleep:** the power callback, or the wall clock jumping more than 5 s between frames, starts every
  connection afresh, stops the videos and restarts Wi-Fi transfer. As the app's put away, its main loop writes
  what's changed and the callback waits for that, 0.6 s at most.
- **Power:** `sceKernelPowerTick` keeps the Vita awake while a video plays, a slideshow runs or anything
  downloads. While an offline copy, a chapter or a conversion is being saved, the PS button is held
  (`sceShellUtilLock`) and comes back the moment it's done.
- **Memory:** a 128 MB heap, kept under 95%. Textures go in video memory while 8 MB of it stays free
  (counted in its 256 KiB granules), else in main memory while 16 MB stays free.
- **VPK:** TITLEID `LWDV00001`, VERSION `01.00`, an UNSAFE self; `icon0` 128×128, `pic0` 960×544,
  the LiveArea's `bg` 840×500 and `heart` 304×272 (the only one with see-through colours), all 8-bit indexed PNGs.

## When it crashes

At its next start the app reads what the Vita wrote down of it and shows it once, in a window over the first page; Settings, App data, **Closed by itself** opens it again. It
has the line of the report: which thread, why, and where in the code (`app+1A2B3C`, counted from the start of the program: `src/core/dump.c`,
`src/app/closed.c`), and, if it was in Comics' first half minute, what each thread was at (`src/core/trail.c`). With the ELF of the same build (`LewdVault-symbols`): `arm-vita-eabi-addr2line -f -e LewdVault 0x81000000+...`.

The Vita writes a dump to `ux0:data/psp2core-*.psp2dmp`. The address it crashed at (its PC, shown by
the system's crash dialog or a dump parser such as vita-parse-core) turns into a line of the source
with the build's ELF, from the same build as the VPK:

```
arm-vita-eabi-addr2line -f -e build/LewdVault <PC address>
```

A debug build (`-DLV_DEBUG`) also writes `ux0:data/LWDV00001/log.txt`, with each screen's frame
times (`perf ...`) and any step over 4 ms (`pt ...`).

## The test kit

A separate VPK for testing, **Lewd Vault Test** (`LWDT00001`, so it installs beside the app and
uses the same vault, settings and data folder). Built by CI as the `LewdVault-test-kit-vpk` artifact,
or by hand:

```
cmake -S . -B build-test -DLV_TESTKIT=ON -DCMAKE_TOOLCHAIN_FILE=$VITASDK/share/vita.toolchain.cmake && cmake --build build-test
```

It opens on a menu (`src/app/testkit.c`): **Open the app normally** (the app as usual, a line of live
numbers at the top: frames a second, each frame's work, the heap, free main and video memory; every
button press and tap logged), **Run every test**, or one of them: the Library scrolling, the full view
going through pictures (how long each takes to be sharp), the Browser (first page, first previews,
scrolling), the video browser, Comics (a MangaDex list, book, chapters, pages), webtoon strips (cut
times, memory held), memory (every part made to give its memory back, then visited again), the
network (every source asked once: answer, time, size), the memory card (16 MB written and read, the
vault's files read), video formats (sample clips in the VPK: H.264 in MKV and AVI, MPEG-4 AVI, VP9
WebM, each opened and its pictures a second counted), Google Drive (signed in: the Favourites both
ways and a small report up), locks (six threads at one lock of each kind, at
the C library's list of open files, and at files of their own: are two ever let in at once?) and a stress run (five tours of every screen, memory after each). The app drives
itself through the real screens; ○ and △ together stop a test. The settings are put back after.

Each run writes a report to `ux0:data/LWDV00001/reports/`: the console (firmware, model, clocks,
battery), memory, the vault, each test's numbers (frames a second, frame length average, p95, p99,
worst, late frames, work per frame, the heap and memory at their lowest; the aim is 60 frames a
second, and each measure says whether it was HELD, 99% of frames on time, or MISSED, and whether the
work or the drawing was the cause) and the log's last lines. The live numbers go red under 58 fps.
Reports can be read from a PC on the same Wi-Fi: open the app's Wi-Fi transfer page and go to
`/reports`. With a web address in `ux0:data/LWDV00001/report_url.txt` (a Discord webhook, or anything
that takes a POST) each report is also sent there as it's written; the address stays on the card,
never in the repository. Signed in to Google Drive (Settings › Google Drive in the app), each report
also goes up to **Lewd Vault (Vita) › Test reports** in your Drive.

Freezes: a thread of the test kit's own watches the drawing thread, and each time it stops for more
than half a second notes where (the last marked step), on which screen and for how long, in
`ux0:data/LWDV00001/freezes.txt` (the last 30) and in the report, beside a table of the slowest steps
by screen. The app itself has none of this.

**The strict kit** (`-DLV_STRICT=ON` too, or `strict` ticked when the workflow's run by hand; `src/core/strict.c`): slower, and it writes down in `log.txt` (`strict: …`), once for each place, what an emulator lets pass and a Vita stops at:
addresses that aren't aligned, null, or outside their array (the compiler's own checks); textures and corners in memory the GPU hasn't got, or that's taken from it while it may still draw; memory used after it was given back, never filled
in, or written past its end; threads that have used half their stack. Locks that are only tried are refused one time in six, and threads held up before one in twenty they take, so that things happen in other orders than usual. With `ux0:data/LWDV00001/strict.txt` holding `SECONDS ONE_IN LEAST` one in so many of the pieces of memory asked for, of so many bytes or more, isn't given, from that second on.

Crashes: where the app is (the test, its step, the screen) is kept in `testkit_marker.txt` as it
goes, and the previous run's log is kept as `log-prev.txt`. A run that ended without saying it was put
away (the PS button) is a crash: at the next start a crash report is written (where it was, the
system's own dumps in `ux0:data`, the last 200 lines of its log), and sent if there's an address.

## Files

The code is in four folders under `src/`. `core/` and `media/` are compiled on their own. `main.c`, with
`app/` and `screens/`, is one translation unit: `main.c` `#include`s their files in a fixed order (a file
uses what comes before it; the few things used earlier are declared ahead) and ends with `main()`.

| Where | What it is |
|---|---|
| `src/main.c` | The system headers, the order of the parts below, and `main()`: start-up and the frame loop |
| **`src/core/`** | **No drawing; tested on a PC (`tests/run.sh`)** |
| `core/vault.c` | `index.csv` / `views.csv`, finding files, thumbnails (packs too), the sync logs and the fold of a Drive sync's copies |
| `core/lvcrypt.c` | The Untraceable format: SHA-256, PBKDF2, ChaCha20, "LVX1" files |
| `core/booru.c`, `core/json.c` | The sites' searches and answers; a small JSON reader |
| `core/quick.h` | `fmaxf`, `fminf`, `floorf`, `ceilf` and `roundf` as a few instructions each |
| `core/manga.c` | Comics: MangaDex, E-Hentai and the other sources (`LV_MSRC`) |
| `core/discover.c` | The source finder's readers of the booru lists |
| `core/conv.c` | Conversions (Settings › Convert) |
| `core/debrid.c` | TorBox, Real-Debrid, AllDebrid, Premiumize and Debrid-Link: a torrent's video by the user's own account, and whether that account can be used |
| `core/tmdb.c` | A show's logo looked up at The Movie Database, by the user's own key |
| `core/shows.c` | The shows' catalogue (hentaidb.xyz), which video is which show's episode, what AniList and HentaiMama say of a show, and its pictures from hstream.moe and HentaiMama |
| `core/comics.c` | The comics' catalogue: what's asked of AniList, its answers made small, which book on a site is which comic; the wide pictures on two sites' front pages |
| `core/jav.c` | The JAV films: their codes, which there are, what JAV Database says of each, and what's never shown |
| `core/subs.c` | Subtitles: ASS, WebVTT and SRT read into lines with their times |
| `core/net.c` | libcurl over the Vita's network |
| `core/shelf.c` | The Library's kept cards, many in a file, read a screenful at a time |
| `core/card.c` | The memory card gone easy on: the copies kept on it, their upkeep, files' sizes |
| `core/cond.c`, `core/threads.c`, `core/threads.h` | Condition variables, in place of the pthread library's; where each thread runs, and which goes first; flags between threads |
| `core/locks.c` | Mutexes and read-write locks that take none of the system's few semaphores, in place of the pthread library's |
| `core/dump.c`, `app/closed.c`, `screens/closed_ui.c` | What the Vita writes down when the app closes by itself, read at the next start: its window, and one line in Settings |
| `core/trail.c` | What each thread was at last, on the card as it goes |
| `core/objects.c` | The test kit's: the system's objects counted, and no more given out than a real Vita has |
| `core/files.c` | The C library's list of open files, locked: without it two threads opening files at the same moment could get the same one |
| `core/drive.c`, `core/drive_files.c`, `core/drive_sync.c`, `core/md5.c` | Google Drive: the sign-in; its files and folders, transfers checked and gone on with; the sync |
| `core/fold.c`, `core/lists.c`, `core/lists_card.c`, `core/smap.h` | Two devices' lists made one, against what both had last; that with a Drive that others write to as well; its outcome put on the card in steps, whatever happens |
| `core/favmerge.c` | Two-way Favourites (two lists and the last agreed one made one) |
| `core/pcsync.c` | What the desktop app sends in a sync, read and made a few changes at a time |
| **`src/media/`** | **Pictures, videos, sounds** |
| `media/image.c`, `media/avif.c`, `media/resize.c` | WebP/JPEG/PNG/AVIF to pixels at the size they're shown; making a picture smaller, sharp |
| `media/video.c`, `media/pace.h`, `media/h264_sps.h` | FFmpeg with the H.264 hardware or its own decoders, else sceAvPlayer; when each picture is shown, and what's mixed; the H.264 header reader |
| `media/ready.c`, `media/spare.h`, `media/less.h`, `media/bigmem.c` | A video too heavy for the Vita made into a light one; which pictures can be left out; a picture made a half or a quarter of its size; the decoders' big memory |
| `media/vmem.c`, `media/avc_four.h`, `media/avc_big.h` | The memory videos play in; the pictures the H.264 hardware is tried with, tiny and of 1080p |
| `media/hls.c`, `media/remux.c` | A video that comes in pieces as one long file; the same as an MP4 for the vault |
| `media/stream.c`, `media/ahead.h` | The Browser's videos as they download: the four files kept, what's fetched next, a little of those whose cards move; whether what's here is enough to play on |
| `media/shot.c` | One picture out of a far video, and which pictures are the same |
| `media/mark.c`, `media/letter.c` | A show's own logo made to fit a banner; a name lettered for one that has none (FreeType) |
| `media/wide.c`, `media/four.h`, `media/rounded.h` | A show's wide picture made of its poster, and its shade; a pixel's four values at once; the points of a picture with round corners, and those kept |
| `media/heads.c` | The first bytes of the videos on the Browser's cards, in memory: which come first, on which connection, and when they're let go of |
| `media/sfx.c`, `media/quiet.c` | The sound engine and its packs; whether the Vita's volume is all the way down: then silence is sent, not sound turned down to a crackle (a Bluetooth headset has a volume of its own) |
| `media/small.h`, `blocks.c`, `reel.c` | The moving previews: a video's picture made card-sized, compressed the way the GPU reads it, and how they're kept on the card |
| **`src/app/`** | **The app's shared parts, in the order they're included** |
| `app/base.c` | The debug log, memory and textures (`tex_new`), worker threads, the layout constants |
| `app/motion.c`, `app/curves.h` | The clock everything moves by, springs and curves, parts moved as one |
| `app/turns.c`, `app/cards.c`, `app/flight.c` | One page giving way to another, windows and their blur; the grids' cards gliding; a picture's way out of its card and back |
| `app/ink.c`, `app/icon_table.h`, `app/light.c` | Letters, icons, discs and round corners, each made once at the size it's drawn; shades, glows and rings |
| `app/theme.c`, `app/text.c`, `app/grid.c` | Colours; text; the justified grid |
| `app/config.c`, `app/vault_state.c` | The app's settings (`config.txt`); the vault open and what the Library shows |
| `app/speed.c`, `screens/wifi_check.c` | What comes and goes over the Wi-Fi, load times, the check itself; its window |
| `app/ahead.c` | The Library's cards decoded before they're wanted, and the shelf their copies lie on |
| `app/pictures.c`, `app/tray.c`, `app/pools.c`, `app/thumb_cache.c` | Pictures decoded off the drawing thread; the grids' pictures in their sheets; screen buffers and the finer copy of the picture shown; the thumbnail cache |
| `app/input.c`, `app/hold.c`, `app/screens.c` | Buttons, sticks, the keyboard; lists gone through with a direction held; the screens and notices |
| `app/writer.c`, `app/kept.c`, `app/undo.c` | Files written off the drawing thread, a new item's way into the vault; the app's small files read beside it; a delete held back for Undo |
| `app/netpics.c` | The pages' pictures from the network: two threads, up to six at once, their copies on the card |
| `app/achievements.c` | Milestones and achievements |
| `app/icons.c`, `app/qr.c`, `app/tabbar.c`, `app/widgets.c`, `app/spark.c`, `app/milk.c`, `app/decor.c` | Icons, QR codes, the tab bar, shared widgets, what answers a touch or a switch (hearts, ticks, glows), the anime girls |
| `app/lifecycle.c`, `app/accent.c`, `app/memory.c` | Suspend and resume; the accent from a picture; memory given back by parts left |
| `app/gifplay.c`, `src/third_party/gifdec.c` | Animated GIFs in the full views and for the cards, and any GIF's first frame (gifdec: public domain) |
| `app/loops.c`, `screens/web_loops.c` | The videos moving on their cards; what's fetched for the Browser's |
| `app/debug.c`, `app/testkit.c` | Debug builds' freeze detector; the test kit (`-DLV_TESTKIT=ON`): its menu, tests, reports, crash reports |
| **`src/screens/`** | **One file (or a few) per screen** |
| `screens/picker.c`, `screens/unlock.c`, `screens/onboarding.c` | The vault picker and look chooser; the password and loading screen; the welcome cards |
| `screens/library.c`, `screens/library_tools.c` | The Library: its rows and grid; its modes, filters, tags panel, saved filters, quick actions, selecting many, editing |
| `screens/viewer.c`, `viewer_nav.c`, `viewer_draw.c`, `filmstrip.c`, `video_controls.c` | The full view: opening, the hero card, drawing and input, the strip of previews under it, the video controls and scrub strip |
| `screens/viewopt.c`, `screens/reader.c`, `screens/comic_pages.c` | Viewing options (fit, fill, original, fit width, stretch; orientation); the comic reader; its pages, fetched, read and decoded ahead |
| `screens/slideshow.c`, `slide_bar.c` | The slideshow's sessions and plan, Continue watching; its time and controls as it runs |
| `screens/settings.c`, `screens/cover.c`, `screens/rear.c` | Settings; the cover clock; the rear touchpad |
| `screens/web.c`, `screens/own_tags.c`, `screens/browser_setup.c` | The Browser's screens and threads; your own tags (picked on the save page); what it asks at its first start |
| `screens/vbrowse.c`, `screens/shows.c`, `screens/episodes.c` | The video sources; the shows' catalogue, fetched and kept; the Episodes page, which the comics share |
| `screens/ep_play.c`, `screens/ep_sources.c` | Play's window; the sources' list and their speed, for episodes and comics |
| `screens/debrid_ui.c` | Debrid's key: its window, what the service says of it, and the label where there's none |
| `screens/comics.c` | The Comics page's rows and sources, and a comic's page |
| `screens/held.c`, `screens/carry_on.c` | A card held in the Library; what was left part way in the Browser, for the Library's rows |
| `screens/manga_ui.c`, `screens/favs.c` | Comics' covers, chapters and reader; Favourites |
| `screens/pin.c`, `screens/privacy.c` | The PIN lock (and decoy PIN) and the stats page; the calculator disguise and touch lock |
| `screens/clean.c`, `screens/dupes.c` | Clean up and the health check; duplicates |
| `core/near.c`, `screens/near.c` | From Vita to Vita: the sender's calls; its window, finding, asking, receiving |
| `screens/wifi.c`, `screens/wifi_sync.c`, `app/synced.c`, `screens/drive_ui.c`, `screens/livearea.c` | Wi-Fi transfer and the desktop app's sync; what a Drive sync brings put into the open vault, a few items a frame, and syncs that come by themselves; the Google Drive screen; the LiveArea's frames |
| `src/third_party/qrcodegen.*` | Project Nayuki's QR code generator (MIT, its notice in the file) |
| `tests/` | `run.sh`: the core against the golden vaults, the site readers against saved answers (`tests/booru/`, `tests/manga/`, `tests/discover/`, `tests/conv/`), the GIF and picture decoders against saved files (`tests/gif/`, `tests/image/`), and broken copies of all of them |
| `tests/player_test.c`, `tests/pace_test.c` | The video player on a made-up Vita (`tests/player/`), its picture checked against its sound with videos made for it (`player_media.sh`); its pacing |
| `tests/logos_test.c`, `tests/tmdb_test.c`, `tests/letter_test.c` | Where a show's logo is to be had, on made-up pages and answers; made-up logos fitted, posters refused, every face lettering short, long and impossible names, broken files |
| `tests/quick_test.c`, `tests/rounded_test.c`, `tests/wide_test.c` | The small sums against the C library's; round corners and shows' wide pictures against how they were first made, to the bit |
| `tests/debrid_test.c` | The torrents' list, and both services on made-up answers |
| `tests/pages_test.c` | A comic's pages: which come first, on a made-up site and card where everything goes wrong |
| `tests/net_test.c`, `tests/stream_test.c`, `tests/heads_test.c` | The downloads, and the first bytes for the cards, against a site that breaks off, is busy or expires (`tests/net/stand_in.py`) |
| `tests/hls_test.c`, `tests/remux_test.c` | Videos in pieces: their lists, places, keys and sound, with some made for it (`tests/hls_media.sh`); the MP4 made of one |
| `tests/buffer_test.c` | When a video starts, stops and goes on: made-up videos on made-up lines, in made-up time |
| `tests/fold_test.c` | Two devices' lists put together: made-up histories of up to three devices, on lists alone and on a real folder; memory and card failing |
| `tests/drive_test.c`, `tests/drive_mock.py` | The Drive sync against a stand-in for Google's sign-in and Drive (which a debug build in Vita3K can use too): what goes wrong at Google, Wi-Fi, memory, card and power gone at any moment, made-up weeks of two and three devices (`LV_ALL=1`: at every place) |
| `tests/scarce_test.c`, `tests/scarce_read_test.c`, `tests/scarce.h` | The vault, the logs and the syncs with every allocation and card access failing in turn; the site readers with every allocation |
| `tests/blocks_test.c`, `tests/reel_test.c` | The moving previews' pictures: made small, compressed for the GPU and back; kept on the card and read back, cut off and damaged ones too |
| `tests/mediainfo_test.c` | Videos' lengths and sizes from their headers |
| `tests/motion_test.c` | The curves and springs: the same path however many frames are drawn |
| `tests/cond_test.c` | The condition variables, with threads held up where it hurts: no wake-up lost |
| `tests/locks_test.c` | The locks, with the system's semaphores and with none left: never two threads in at once, nobody left waiting |
| `tests/dump_test.c` | The Vita's report of an app that closed: a made-up one, another app's, damaged ones |
| `tests/trail_test.c` | What each thread was at: written by many at once, read back, never more of an address than its site |
| `tools/jav-start.sh`, `tools/jav-start.c` | The JAV films that come with the app (`decor/jav_start.tsv`) |
| `tests/files_test.c` | The list of open files: no file to two threads at once |
| `tests/card_test.c` | The memory card's upkeep, on a made-up card that counts what it's asked to do |
| `tests/shelf_test.c`, `tests/ahead_test.c` | The shelf (several threads at it, memory and card failing, damaged files, a key); the cards decoded ahead: the nearest first, within their memory, each handed over once and none past the end of their list, and vaults opened and closed meanwhile |
| `tools/make-ui-icons.mjs`, `tools/make-site-icons.mjs` | The tab bar's and buttons' icons (`ui/`); the sites window's icons (`sites/`) |
| `tools/make-livearea.py`, `tools/make-livearea.mjs` | The bubble, cover art and splash; the LiveArea page (Chromium via Playwright) |
| `font.ttf` | DejaVu Sans; the Vita's own font is used for Japanese |
| `tools/fonts/` | Nunito ExtraBold (`title.ttf`), what titles and headings are set in (`title()` in `src/app/text.c`; a letter it hasn't is DejaVu's), and Great Vibes (`script.ttf`), the logo's; both SIL OFL. `letters/`: the fourteen faces of the banners' names, cut down to Latin letters and renamed; who made each, and their licences (OFL 1.1, Apache 2.0), in `letters/LICENSES.txt` |
| `cacert.pem`, `intermediates.pem`, `certs.bin` | Mozilla's roots and intermediates (MPL-2.0); `certs.bin` made from them by `tools/make-certs.py` |

The Title ID `LWDV00001` is where the Vita keeps the app and its data: don't change it.

## Borrowed with thanks

- **VitaMediaDeck** (github.com/spyro-98/VitaMediaDeck, GPL-3.0), used with its author's permission:
  how the system video player's memory is handed out (zeroed, the frames' too), and the way it plays
  videos: the app's own FFmpeg build (`tools/build-ffmpeg.sh`, after its `tools/build-ffmpeg-vita-hw.sh`)
  reading MP4s, the picture decoded by the Vita's H.264 hardware and shown frame by frame on the
  app's own clock instead of through the system player (`src/media/video.c`).
- **The PS Vita in the README's banner**: Evan-Amos's photo `PlayStation-Vita-1101-FL.png` from Wikimedia
  Commons (public domain), with the vault picker put on its screen.

## Building FFmpeg and the JPEG library

`sh tools/build-jpeg.sh` builds libjpeg-turbo 2.1.5 with its NEON code into `deps/jpeg`: VitaSDK's own is built
without it, and takes about half as long again for each picture. (Its source comes from Ubuntu's archive, checked by
its hash, or from `deps/libjpeg-turbo-2.1.5.tar.gz`.) CMake uses it when it's there.

`sh tools/build-ffmpeg.sh` (with `VITASDK` set) builds VitaSDK's FFmpeg 9.0.2, with the same options
and the MP4/MOV reader and the other kinds of video added, into `deps/ffmpeg` (not in the repository). What FFmpeg has for
a 32-bit ARM in plain C only, and a Vita needs quick, comes from `tools/ffmpeg`: HEVC's motion and all of its ten bits, and H.264's
ten bits, in NEON, to the bit the same pictures (by its own `checkasm`, and whole files compared): 39 % fewer instructions
for ten-bit H.264, 19 to 23 % for ten-bit HEVC, 5 to 7 % for eight-bit. FFmpeg
has no AV1 decoder of its own: `tools/build-dav1d.sh`, which it calls, builds dav1d 1.4.1 for it (its source from
Ubuntu's archive, checked by its hash; or put `dav1d-1.4.1.tar.xz` into `deps`). CMake uses it when it's there (MP4s
then play through FFmpeg and the H.264 hardware), else VitaSDK's own (MP4s through the system player, no WebMs). The
CI workflow builds it once and keeps it. Its `-ffast-math` needs the `-fno-finite-math-only` beside it: without that, the
check for infinity falls out of FFmpeg's `av_ts_make_time_string2()`, which then writes a time of 0 with two billion
digits. An FLV that starts at 0 (or whatever else has to be searched for its streams) froze its player and the maker of
the Library's previews for minutes. A PC's `printf` refuses at once, so `tests/run.sh` can't see it: `screenshots.yml`
with `video: flv` does.
