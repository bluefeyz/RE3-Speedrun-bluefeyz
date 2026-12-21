# RE3-Speedrun-bluefeyz

Speedrun edition of Resident Evil 3 (1999): built-in IGT timer with splits, run history and room replays, live HD toggle, 60 FPS mode, GL Tool and customizable HUD, all set in-game.

This repository only contains the mod files. You need your own copy of the game.

## Requirements
- Resident Evil 3 PC, **Simplified Chinese** version (its text displays faster, which matters in a speedrun). Any folder name or exe name works: the installer finds the right exe.
- Classic REbirth for RE3 **1.0.3**: download it from classicrebirth.com and leave the zip (`re3cr-....zip`) in your Downloads folder. The installer takes `ddraw.dll` from it (REbirth is not redistributed here).

## Install
**Easiest:** download `RE3-Speedrun-x.y.z-Setup.exe` from [Releases](https://github.com/bluefeyz/RE3-Speedrun-bluefeyz/releases/latest), close the game and run it, then go to step 3.

Or by hand:
1. Download this repository (green **Code** button > **Download ZIP**) and unzip it.
2. Close the game, then double-click **`Install RE3 Speedrun.bat`**.
3. Pick your RE3 folder and click **Install**.
4. Launch the game with the **RE3 Speedrun** shortcut on your desktop.

The installer only changes what the mod needs:
- patches your own `ddraw.dll` (the original is saved in `_backup_speedrun`)
- adds `_hd_outils\timer`
- creates `config.ini` if the folder has none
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
| L | Run history (main menu): every run, finished or not; N to rename, Del to delete a run, C to clear all (asks Y/N); full-run or section replays rebuilt by the game engine (same zombies and same luck as the run, for runs recorded since 1.0.4) |
| J | Controls (main menu): up to 4 keys per game action, saved in the game's `config.ini`; I imports keys from another RE3 folder |
| N | Stretch: 16:9 picture (fullscreen) or 16:9 window |
| H | Help (main menu) |
| P | HUD editor (positions, sizes, hotkeys) |
| F9 | Back to menu (press twice, as REbirth asks); the run is kept in the history |

Before a run (difficulty / costume screens) you can choose HD, 60 FPS, GL Tool, SRT and Timer. Your choices are saved.

## Safety
- Download RE3 Speedrun only from this page.
- Every release is signed by the author. The updater checks the signature and every file before installing anything; if one file was changed by someone else, it installs nothing.
- The installer only writes inside your RE3 folder, plus a desktop shortcut and the remembered folder path.

## Your data
Your runs, PB, keys and settings are created on your own PC when you play (`_hd_outils\timer`, `runs` folder). Nothing of yours is uploaded, and this repository ships none.

## Uninstall
Copy `ddraw.dll` and `config.ini` back from `_backup_speedrun`, then delete `_hd_outils` and `BIOHAZARD (R) 3 Speedrun.exe`.

## For developers
- `src/timer`: the in-game mod (`re3timer.dll`, build with `build.bat`, Visual Studio Build Tools x86)
- `src/patch_ddraw`: scripts that patch Classic REbirth's `ddraw.dll`
- `tools/make_patch.py`: makes `files/ddraw.patch` from the original and patched `ddraw.dll`
- To publish a new version: update the files, raise `version.txt`, sign with `tools/sign_release.ps1 <private key>` (the key is never in this repository), push to `main`.
