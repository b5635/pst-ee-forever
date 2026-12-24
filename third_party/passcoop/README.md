# PSTEE-PassCoop (vendored, unchanged)

Planescape: Torment Passenger Co-op 1.0.0 by prwockle, MIT licence (`LICENSE.txt`).
Upstream: https://github.com/prwockle/PSTEE-PassCoop (the repo holds the README; these files come from its
release zip `PSTEE_PassCoop_1.0`, dated 2026-12-21).

What Forever uses it for (docs/MULTIPLAYER_PLAN.md):

| File | Used by |
|---|---|
| `src/patch_exe.ps1` | reference only: its five byte patches are applied in memory by `src/modules/mp` (manifest in `src/engine/symbols.h`, bytes in `src/modules/mp/mp_patches.h`) |
| `src/build_ui.ps1`, `src/mp_ui.ps1`, `src/lua/mp_logic.lua`, `src/make_placeholder.ps1` | run unchanged by `tools/mp/build_mp_menu.ps1`, which keeps only the menus and Lua they add (`data/mp/mp_ui.menu`) and the placeholder portrait. The edits to PST's own UI.MENU are made at run time by `src/modules/mp/mp_menu.h`, so the game's UI.MENU on disk is never replaced |

Not taken: the installer, the second-window helpers, the no-combat-music add-on, `copy_saves.ps1`.
Keep these files unchanged so an upstream update is a plain copy; put Forever's changes in `tools/mp` or `src/modules/mp`.
