# RE3-Speedrun-bluefeyz

Speedrun edition of Resident Evil 3 (1999): built-in IGT timer with splits, run history and room replays, live HD toggle, 60 FPS mode, GL Tool and customizable HUD, all set in-game.

This repository only contains the mod files. You need your own copy of the game.

## Requirements
- Resident Evil 3 PC, Japanese SourceNext executable (`BIOHAZARD(R) 3 PC.exe`)
- Classic REbirth for RE3 **1.0.3.0** (`ddraw.dll`) installed in the same folder

## Install
1. Download this repository (green **Code** button > **Download ZIP**) and unzip it.
2. Close the game, then double-click **`Install RE3 Speedrun.bat`**.
3. Pick your RE3 folder and click **Install**.
4. Launch the game with the **RE3 Speedrun** shortcut on your desktop.

The installer only changes what the mod needs:
- patches your own `ddraw.dll` (the original is saved in `_backup_speedrun`)
- adds `_hd_outils\timer`
- sets REbirth to start the game directly (`config.ini`, original saved too)
- creates `BIOHAZARD (R) 3 Speedrun.exe` next to the original exe

## Update
Run the installer again and click **Check for updates**. It downloads the latest version from this page and updates your folder. Your keys, HUD layout, settings, PB and run history are kept.

## In-game keys (default, all can be changed in the HUD editor)
| Key | Action |
|---|---|
| T | Timer: tap to show/hide, hold 1 s to reset |
| I | SRT: health / boss bars |
| O | FPS counter |
| Y | Pressed keys display |
| U | HD textures on/off |
| K | Smooth 60 FPS |
| G | GL Tool (main menu) |
| L | Run history (main menu): every run, finished or not; N to rename; full-run or section replays |
| H | Help (main menu) |
| P | HUD editor (positions, sizes, hotkeys) |
| F9 | Back to menu, timer resets |

Before a run (difficulty / costume screens) you can choose HD, 60 FPS, GL Tool, SRT and Timer. Your choices are saved.

## Uninstall
Copy `ddraw.dll` and `config.ini` back from `_backup_speedrun`, then delete `_hd_outils` and `BIOHAZARD (R) 3 Speedrun.exe`.

## For developers
- `src/timer`: the in-game mod (`re3timer.dll`, build with `build.bat`, Visual Studio Build Tools x86)
- `src/patch_ddraw`: scripts that patch Classic REbirth's `ddraw.dll`
- `tools/make_patch.py`: makes `files/ddraw.patch` from the original and patched `ddraw.dll`
- To publish a new version: update the files, raise `version.txt`, push to `main`.
