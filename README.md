# Super Mario World SNES — iOS Port

A native iOS port of **Super Mario World** (Super Nintendo, USA v1.0),
built on [snesrecomp](https://github.com/RetroPortingToolKit/snesrecomp),
the SNES static-recompilation framework. The game runs on iPhone in
landscape, with the original 4:3 picture untouched in the center and all
touch controls living in the sidebars — nothing is stretched and no
gameplay is ever covered.

> **Bring your own ROM.** No ROM is included in this repository or in the
> IPA, and no ROM-derived generated code is committed. You must legally own
> a copy of the game and import your own dump on first launch.

- **Bundle ID:** `com.supermarioworld.snes`
- **IPA name:** `SuperMarioWorldSNES.ipa` (unsigned — sign with your own method)
- **App version:** `1.0` — the actual game revision (USA v1.0), not an
  invented app version. The build number increments per CI run.
- **Platform:** iPhone, landscape only, iOS 15+

## Status

Early development. The port uses the same iOS shell as the Killer Instinct,
Contra III and Secret of Mana SNES ports: sidebar touch controls, settings,
cheats, controllers, Mario/Luigi 2P and haptics. The USA ROM is
probe-verified (LoROM, 512 KiB, 2 KiB battery SRAM, checksum valid) and
code generation produces an LLE-first seed; iOS/device verification is
ongoing — see [Known limits](#known-limits).

## Features

### Display

- Exact **4:3 gameplay in the center**, nearest-neighbor, never stretched,
  cropped or covered by controls.
- The SNES shell sidebars fill the rest of the screen edge to edge — no
  black borders, no inset. Extra screen width goes to the sidebars.
- **Sidebar styles:** White (light-grey SNES shell), Dark (dark grey), or
  None (pure black bars, floating buttons only). Cycle with **SIDEBAR** in
  SET.
- Optional **CRT filter** (scanlines + aperture grille, center picture
  only) in SET.

### Touch controls

Real SNES shapes, smooth vector-drawn at display resolution — not pixels:

- **Left sidebar:** D-pad (charcoal cross in a circular dish, arrow
  markers, center pivot), **L** shoulder, angled **Select** pill, **CHEAT**
  button.
- **Right sidebar:** **X / Y / A / B** diamond, **R** shoulder, angled
  **Start** pill, **SET** button, **TOUCH P1/P2** seat switch.
- **Pad styles:** **US** (concave lavender X/Y, convex purple A/B) or
  **PAL/Japan** (X blue, A red, Y green, B yellow) — same shapes, color
  only. Switch with **PAD STYLE** in SET; works in every sidebar style.
- **Button letters** in Noto Sans Display ExtraBold, centered on every
  button and menu item, auto-fitted so long labels never overflow.
- **Press animation:** buttons sink, darken and lose their shadow;
  CHEAT/SET/TOUCH flash purple. The **D-pad tilts** toward the pressed
  direction instead of just highlighting.
- **Swipe between buttons** (default **ON**): slide your finger across
  buttons and each one presses as you cross it — no need to lift and tap.
  Toggle with **SWIPE BTNS** in SET. A haptic tick fires on button change
  while swiping.
- Multi-touch: every finger is tracked separately, D-pad diagonals work.
  **B** jumps, **A** spin-jumps, **Y/X** run / hold items, **L/R** scroll
  the camera.
- **Button opacity** slider (20–100%) in SET, applies to all controls and
  menus in every sidebar style.
- **Edit layout** mode in SET: drag each control group (CHEAT, SET, L, R,
  D-pad, Select, Start, TOUCH, ABXY cluster) anywhere inside its sidebar —
  groups are clamped so they can never enter or cover the gameplay.
  **DONE** returns to settings, **RESET** restores default positions.
- All settings and layout positions persist between launches
  (`smw_settings.ini`).

### Controllers and 2P

- Bluetooth / wired gamepads work through SDL (MFi, Xbox, PlayStation and
  more), two seats — **Mario and Luigi alternate turns** in the game's own
  2-player mode.
- **TOUCH P1/P2** switches which player the touch controls drive, so one
  player can use touch and the other a controller.

### Saves

- The cartridge's **2 KiB battery SRAM** works: save files persist between
  launches. SRAM is flushed atomically (tmp + rename, one backup revision)
  whenever it changes, so an in-game save survives the app being killed —
  not just a clean exit.

### Haptics

- **Button haptics:** light impact on every button press (and on swipe
  button changes).
- **Hit haptics:** heavy impact when Mario/Luigi loses a powerup or a life.
- Both toggle separately in SET (**BTN HAPTIC** / **HIT HAPTIC**).

### Settings (SET button)

| Setting | What it does |
|---|---|
| CRT FILTER | Scanlines + aperture grille over the gameplay |
| BTN HAPTIC | Haptic tick on button presses |
| HIT HAPTIC | Haptic thump when a hit lands |
| SIDEBAR | White / Dark / None sidebar style |
| PAD STYLE | US purple/lavender or PAL colorful buttons |
| OPACITY | Button opacity slider, 20–100% |
| SWIPE BTNS | Swipe-between-buttons on/off (default on) |
| EDIT LAYOUT | Drag control groups to custom positions |
| TOUCH P1-2 | Which player touch controls drive |
| LOCAL 2P ALT | Informational: both seats always live, turns alternate |

**BACK** (top of either sidebar) closes the menu back to the controls.

### Cheats (CHEAT button)

Tap a cheat to toggle it. **BACK** closes the menu.

Accuracy first: every address below was cross-checked against the
SMWCentral RAM map plus published Pro Action Replay / Game Genie lists,
with known list mislabels fixed (for example, `$7E0DBE` is the *current*
player's lives, not Luigi's, and 99 lives is internal value `$62` because
lives are stored as count−1). Only RAM freezes are implemented as
per-frame pokes. Cheats that only exist as Game Genie / ROM patches are
listed but **inert** — they are not faked with a wrong RAM address.

RAM-freeze cheats (each verified in live gameplay in this build —
address frozen and effect observed in WRAM traces/captures):

- **INF LIVES** — current player's lives frozen (`$7E0DBE`)
- **99 LIVES** — lives frozen at 99 (`$7E0DBE = $62`)
- **INF COINS** — coins frozen at 99 (`$7E0DBF = $63`)
- **STAR POWER** — permanent star invincibility (`$7E1490 = $FF`); pits
  and lava still kill
- **INVINCIBLE** — permanent post-hit i-frames (`$7E1497 = $FF`); Mario
  flashes and passes through enemies but does not kill them
- **ALWAYS SUPER / ALWAYS CAPE / ALWAYS FIRE** — powerup frozen
  (`$7E0019 = 1/2/3`); last one selected wins
- **INF TIME** — timer frozen at 999 (`$7E0F31–$7E0F33`)
- **CARRY YOSHI** — Yoshi is carried over level transitions
  (`$7E0DC1 = 1`); this preserves Yoshi, it does not spawn one
- **PLAY AS LUIGI** — character byte set to Luigi (`$7E0DB3 = 1`); applied
  once in game (map/level), since poking it on the title screen wedges
  the title demo

Inert entries (ROM-patch-only cheats, not claimed as working):
**KEEP POWERUP**, **DRAGON 1UP**, **STAR WARP**, **YOSHI SAFE**,
**YOSHI FLY**.

## Boot log

Every launch rewrites **`SNES.log`** in the app's Documents folder
(truncated fresh each boot, stage lines flushed as they happen), so a
crash can be diagnosed from the latest session's last stage.

## ROM import

No ROM ships in the IPA. On first launch the app shows a clear
**"No ROM imported"** screen (never a black screen) with an **Import ROM**
button:

1. Tap **Import ROM** and pick your own Super Mario World dump in Files.
2. It is copied into the app's Documents directory as
   `SuperMarioWorld.sfc`. Later launches boot straight into the game.

You can also copy the ROM into **Files → On My iPhone → Super Mario
World** before launching and it is auto-detected. A wrong-revision ROM
gets an on-screen message saying so, with another chance to import.

### Exact ROM required

Only one revision is supported — **Super Mario World USA v1.0**:

| | |
|---|---|
| Mapping | LoROM |
| Region | USA |
| Coprocessor | none |
| SRAM | 2 KiB battery |
| Size | 512 KiB (524,288 bytes headerless) |
| CRC32 (headerless) | `b19ed489` |
| SHA-256 (headerless) | `0838e531fe22c077528febe14cb3ff7c492f1f5fa8de354192bdff7137c27f5b` |

Both file types are accepted:

- **`.sfc`** — headerless dump, used as-is.
- **`.smc`** — headered dump (524,800 bytes); the 512-byte copier header
  is stripped automatically on import.

Anything else is refused with an on-screen message instead of booting
wrong. The Japanese, European and Super Mario All-Stars versions are not
supported.

## How it runs: interpreter build

`src/gen/` (the recompiled C) is derived from the player's ROM, so it is
never committed and the release build never sees a ROM. The shipped IPA is
built with `-DSMW_INTERPRETER_ONLY=ON`: empty AOT dispatch tables and no
setup-host gate, so the imported ROM executes on snesrecomp's interpreter
tier.

A private build can link real AOT code instead: generate `src/gen/`
locally from your own ROM with `tools/regen.sh` and build with
`SMW_INTERPRETER_ONLY=OFF`. It is not required to play. Promoting more
code to AOT through `recomp/symbols.toml` is future performance work.

## Download

Grab the latest **`SuperMarioWorldSNES.ipa`** from the
[Releases](https://github.com/SquirtleDev/SuperMarioWorldSNES/releases)
page. Sign/install it with your own method, launch, and import your ROM
(see [ROM import](#rom-import)).

The IPA is unsigned, arm64, bundle ID `com.supermarioworld.snes`, display
name "Super Mario World", version 1.0, landscape only. No ROM is included.

## Building locally (development)

```sh
git submodule update --init --recursive   # or: sh scripts/fetch-deps.sh
bash tools/regen.sh --rom /path/to/SuperMarioWorld.sfc
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/SuperMarioWorldSNESRecomp /path/to/SuperMarioWorld.sfc
```

`tools/regen.sh` verifies the ROM against the digests above, generates
`src/gen/*.c`, and re-syncs `recomp/funcs.h`. The ROM never has to live in
the repository; `.gitignore` blocks ROMs and `src/gen/` from ever being
committed. `SMW_SIDEBAR=1` enables the sidebar touch controls on desktop
for testing.

## Project layout

| Path | What lives there |
|---|---|
| `src/main.c` | Host entry, iOS `SDL_RunApp` routing, default config |
| `src/smw_features.c` | Sidebar controls, menus, cheats, settings, layout editor, SRAM flush |
| `src/smw_font.h` | Embedded ExtraBold letter atlas (no runtime font) |
| `ios/` | Info.plist, ROM import UI, haptics bridge, icon generator, present/platform stubs |
| `recomp/` | Analysis input: `bank*.cfg`, `symbols.toml`, `funcs.h` |
| `rom_identity.txt` | ROM digests read by build and regen |
| `scripts/fetch-deps.sh` | Clones pinned snesrecomp + recomp-ui (see `framework_pins.txt`) |
| `tools/regen.sh` | ROM → generated C pipeline (local only) |
| `src/gen/` | Generated C from your ROM. Never committed |

## Known limits

- **Early development.** Not yet device-verified end to end; expect rough
  edges until the first tested release.
- **Interpreter-only release build.** The IPA runs the interpreter tier;
  AOT promotion is future performance work.
- **Cheats.** The 11 RAM-freeze cheats are verified in live gameplay;
  ROM-patch-only cheats (keep powerup, dragon-coin 1-UP, Star World warp,
  Yoshi invincible/fly) are inert and not claimed.
- **No online play.** Local alternating 2P only — no rollback netplay.
- **No widescreen.** The 4:3 picture is exact; sidebars use the extra
  width. No stretching, ever.
- **No save states or rewind**, by design. Battery SRAM saves work.
- Very narrow screens scale sidebar controls down horizontally rather than
  covering gameplay.

## Credits

- [snesrecomp](https://github.com/RetroPortingToolKit/snesrecomp) — the
  SNES static-recompilation framework this port is built on (65816 → C
  translation, SNES hardware runtime, interpreter tier, SDL host).
- [recomp-ui](https://github.com/RetroPortingToolKit/recomp-ui) — desktop
  launcher used by local builds.
- SDL3 — windowing, input, controllers, Metal presentation on iOS.
- Super Mario World is a trademark of Nintendo. This is an unofficial fan
  port; no game data is distributed.

## License

This project's own source is under the license in [`LICENSE`](LICENSE).
The framework carries its own terms — see `snesrecomp/LICENSE` and
`snesrecomp/THIRD_PARTY_ATTRIBUTION.md`. Neither covers the game data,
which is not distributed here.
