# Super Mario World iOS

Landscape app, bundle ID `com.supermarioworld.snes`. Gameplay stays exact 4:3 in
the center; smooth SNES sidebar touch controls and the settings menu live
in the sidebars (`src/smw_features.c`, auto-enabled on iOS, `SMW_SIDEBAR=1`
elsewhere). No widescreen/stretch, no covered gameplay, no pixelated
mode, no Liquid Glass.

- Touch: D-pad + L/Select/CHEAT (left sidebar), ABXY + R/Start/SET/
  TOUCH P1/P2 (right sidebar). Sidebar style White/Dark/None, US/PAL pad
  colors, opacity slider, drag-to-position layout editor, swipe between
  buttons (default on), ExtraBold centered letters, press sink/darken,
  D-pad tilt. BACK on either sidebar closes settings.
- Controllers: both seats live for Mario/Luigi alternating 2P; TOUCH P1/P2 cycles which player the sidebar drives.
- Settings: CRT filter, button haptics, sidebar/pad style, opacity,
  swipe, edit layout, touch seat. Persisted in `smw_settings.ini`.
- ROM import: first launch shows a clear no-ROM screen with an Import
  ROM button (document picker, `.sfc`/`.smc`). The pick is copied to
  Documents/`SuperMarioWorld.sfc`; a 512-byte copier header is stripped before
  the host verifies CRC32 `b19ed489` / SHA-256
  `0838e531fe22c077528febe14cb3ff7c492f1f5fa8de354192bdff7137c27f5b`
  (USA v1.0, headerless 524,288 bytes, LoROM). Wrong revision gets an
  on-screen message and re-import, never a black screen. A ROM dropped
  into Files > On My iPhone > Super Mario World is auto-detected.
- CI: `-DSMW_INTERPRETER_ONLY=ON` links empty dispatch tables
  (`ios/interpreter_dispatch.c`) so the imported ROM runs on the
  interpreter tier; no ROM and no `src/gen/` in CI. The Build SNES IPA
  workflow packages the unsigned `SuperMarioWorldSNES.ipa` and publishes it to
  GitHub Releases. App icon is the user-chosen yellow Mario/Yoshi globe cover,
  embedded in `ios/make_icon.py`.
- Status: USA ROM probe-verified and code generation seeded; app
  version 1.0 (actual game revision). iOS device/touch performance and
  cheat in-game verification pending.
