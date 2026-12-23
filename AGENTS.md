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
  `vaultsync.rs` (here: `lv_vault_merge_conflicts` in `src/core/vault.c`).
- No secrets in the repository. The Google Drive key is a build-time secret
  (`LEWD_VAULT_GOOGLE_TV_CLIENT_ID` / `_SECRET`, repository secrets for CI).

## Checking your work

- `sh tests/run.sh`: the vault core against the golden vaults, the site readers, fuzzing, the GIF
  and picture decoders (the picture test needs libpng, libjpeg-turbo and libwebp's headers), the app's
  condition variables, the memory card's upkeep, the video player on a made-up Vita
  (`tests/player_test.c`; needs FFmpeg and its libraries), the downloads against
  `tests/net/stand_in.py` (needs libcurl), and the Wi-Fi page in Chromium against
  `tests/wifi/stand_in.py` (needs node and Playwright). What's missing is skipped, and said.
- `.github/workflows/screenshots.yml` (run by hand, on any branch with a build) runs that branch's latest
  VPKs in Vita3K: screenshots with the golden vault and a video playing, and the test kit's own video and
  save tests.
- The VPKs (the app, and the test kit with `-DLV_TESTKIT=ON`) are built by
  `.github/workflows/vita.yml` in VitaSDK's Docker image; `docs/GUIDE.md`, "Building it", has the commands.
