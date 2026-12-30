# AGENTS.md

Notes for anyone (person or AI) working in this repository. Keep it short and true.

## What this is

Lewd Vault for PS Vita: a native viewer (C, vita2d, a VPK) for the vault folder of the main
[Lewd Vault](https://github.com/Mousyexp/Lewd-Vault) app (Windows). `docs/GUIDE.md` covers
the features, building it and the code layout. `src/core` and `src/media` compile on their own;
`src/main.c` `#include`s `src/app/*.c` and `src/screens/*.c` in a fixed order (one translation unit),
so order matters there.

## Rules

- **The vault format must not change.** `index.csv`/`views.csv` (BOM, CRLF), the `_app/` layout, the
  file names and the `LVX1` encryption are shared with the PC. `tests/fixtures` holds
  the main repository's golden vaults byte for byte (`-text` in `.gitattributes`); when they change
  there, copy them here again. The main repository's `docs/VAULT_FORMAT.md` is the contract; the
  sync logs (`_app/deleted.csv`, `_app/edits.csv`) and the fold of a Drive sync's copies follow its
  `vaultsync.rs` (here: `src/core/fold.c` during a sync; `lv_vault_merge_conflicts` in `src/core/vault.c`
  for copies left beside the lists).
- **The drawing thread opens no file, starts no connection and waits for no job**; it alone changes the
  loaded vault, holding `vmx`. How threads tell each other things: `docs/GUIDE.md`, "On a real Vita".
- No secrets in the repository, and none in a build: for Google Drive everyone puts their own Google Cloud
  key into the app (`docs/GUIDE.md`, "Google Drive"). `tests/run.sh` looks for one that slipped in.

## Checking your work

- `sh tests/run.sh`: the vault core against the golden vaults, the site readers, the JAV films' and the list of them that comes with the app (`tests/jav_test.c`: a new source must pass its word filter too; when the filter's words change, `sh tools/jav-start.sh` makes that list anew), subtitles (`tests/subs_test.c`), where shows' logos are (`tests/logos_test.c`, `tests/tmdb_test.c`), the Debrid services (`tests/debrid_test.c`), from one Vita to another (`tests/near_test.c`), fuzzing, the GIF
  and picture decoders and the loading of a comic's pages (both need libpng, libjpeg-turbo and libwebp's headers), logos and lettered names (`tests/letter_test.c`; FreeType too), shows' wide pictures, round corners and the small sums
  (`tests/wide_test.c`, `tests/rounded_test.c`, `tests/quick_test.c`: to the bit what they were first written as), what the
  interface moves by, the fingers on the screen, what the Wi-Fi check goes by, the app's condition variables and locks (`tests/locks_test.c`), the Vita's report of an app that closed (`tests/dump_test.c`) and what each thread was at (`tests/trail_test.c`), the jobs and threads begun aside (`tests/aside_test.c`) and those that mustn't hold up the drawing (`tests/threads_test.c`), the list of open files (`tests/files_test.c`), the memory card's upkeep, the Library's kept cards and those decoded ahead
  (`tests/shelf_test.c`, `tests/ahead_test.c`), the memory small pictures are cut from (`tests/pieces_test.c`), the large textures kept from page to page (`tests/bigs_test.c`), the vault and the syncs with
  memory and card failing at every place (`tests/scarce_test.c`), the site readers with memory failing
  (`tests/scarce_read_test.c`), when a streamed video starts and stops
  (`tests/buffer_test.c`), videos that come in pieces (`tests/hls_test.c`, `tests/remux_test.c`), a picture out of a far video (`tests/shot_test.c`), how a video's pictures are made
  smaller (`tests/less_test.c`), sound at twice the speed (`tests/stretch_test.c`), moving WebPs (`tests/webpanim_test.c`), the video player on a made-up Vita
  (`tests/player_test.c`; needs FFmpeg and its libraries), two devices' lists put together
  (`tests/fold_test.c`), the downloads, and the first bytes for the Browser's cards, against
  `tests/net/stand_in.py` and the Drive sync against `tests/drive_mock.py` (need libcurl), and the two
  pages the Vita serves in Chromium against `tests/wifi/stand_in.py` (needs node and Playwright). What's missing is skipped,
  and said.
- `.github/workflows/screenshots.yml` (run by hand, on any branch with a build) runs that branch's latest
  VPKs in Vita3K: screenshots with the golden vault and a video playing, and the test kit's own video and
  save tests.
- `tools/ffmpeg/*.c` (NEON code FFmpeg lacks, put in by `tools/build-ffmpeg.sh`): to the bit what FFmpeg's C comes to.
  After a change there: build FFmpeg for an ARM Linux with it, and `checkasm --test=hevc_pel` (`hevc_deblock`, `hevc_sao`,
  `h264qpel`, `h264chroma`, `h264dsp`) under `qemu-arm-static`, and compare `-f framemd5` of a few files with one without it.
- The VPKs (the app, and the test kit with `-DLV_TESTKIT=ON`) are built by
  `.github/workflows/vita.yml` in VitaSDK's Docker image; `docs/GUIDE.md`, "Building it", has the commands.
