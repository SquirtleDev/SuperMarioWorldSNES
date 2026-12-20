# recomp/

Analysis input for Super Mario World. `tools/regen.sh` reads this directory and
writes `src/gen/` (ROM-derived, git-ignored, never committed).

| File | Owner | Notes |
|---|---|---|
| `bank*.cfg` | you, plus generated blocks | Created by regen once the ROM is probed; none exist in the skeleton |
| `symbols.toml` | you | Progressive name map; empty until the ROM is verified |
| `funcs.h` | generated | Re-synced by `tools/regen.sh` — do not hand-edit |

Expected ROM: Super Mario World USA, headerless 524,288 bytes, LoROM, 2 KiB battery SRAM, no special chip, CRC32 `b19ed489`, SHA-256
`0838e531fe22c077528febe14cb3ff7c492f1f5fa8de354192bdff7137c27f5b`
(see `rom_identity.txt`). A headered `.smc` copy (512-byte copier header)
verifies after stripping.

Nothing here is copied from any other Super Mario World recompilation project;
analysis starts from the supplied ROM with snesrecomp.
