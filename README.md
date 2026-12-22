<div align="center">

# RE3 Speedrun

**A speedrun edition of the original Resident Evil 3 (1999) on PC.**<br>
Timer, splits, run history, replays, video recording and settings, all inside the game.

[**Download the latest version**](https://github.com/bluefeyz/RE3-Speedrun-bluefeyz/releases/latest) · [Install](#install) · [Keys](#in-game-keys-default-all-can-be-changed-in-the-hotkeys-menu) · [Buy me a coffee ☕](https://ko-fi.com/bluefeyz)

<img src="docs/title.png" width="640" alt="Main menu with the SPEEDRUN button and its shortcuts">

</div>

## Why this project

Resident Evil 3 is my childhood game. I want speedrunning it to be easy: one install, no external tools to set up, everything a runner needs already in the game. And I want it to still feel like RE3, so the menus use the game's own fonts, sounds and pictures, and everything on screen can be moved, resized or hidden.

## What you get

- **Timer**: the game's own time (IGT), with splits by section and comparison to your PB.
- **Run history**: every run is kept, finished or not. Name them, search a section, delete what you don't need.
- **Two kinds of replay**
  - *Rebuild*: the game engine plays your run again, with the same zombies and the same luck. Always on, very light.
  - *Record video*: one MP4 of the full run, picture and game sound. Watch it in the game or open its folder. Optional.
- **SPEEDRUN menu**: a real page of the main menu, no external window.
- **Controls**: up to 4 keys for each game action, and import of your keys from another RE3 folder.
- **HUD editor**: health and boss bars, timer, FPS and pressed keys, placed where you want.
- **Smooth 60 FPS**, **16:9 stretch**, **GL Tool**, and **Skip intro** to start right on the main menu.

<div align="center">
<img src="docs/menus.png" width="760" alt="The in-game menus: speedrun menu, options, replay modes, controls, hotkeys and HUD editor">
</div>

## HD textures (in development)

I am also working on a faithful HD version of the backgrounds, foreground objects and characters: sharper, without redrawing the original art. The in-game switch (`U`) is already there, but **the texture pack itself is not included in the download yet**.

<div align="center">
<img src="docs/hd-car.jpg" width="760" alt="Same scene with HD off and HD on"><br>
<img src="docs/hd-shop.jpg" width="760" alt="Shop window with HD off and HD on"><br>
<img src="docs/hd-bar.jpg" width="500" alt="Bar Jack with HD textures">
</div>

## Requirements

1. **Resident Evil 3 PC, Simplified Chinese version** (its text displays faster, which matters in a speedrun). Any folder or exe name works: the installer finds the right exe. The game is not included here: you need your own copy.
2. **Classic REbirth for RE3, version 1.0.3**: [download it from classicrebirth.com](https://classicrebirth.com/index.php/download/resident-evil-3-classic-rebirth/) and leave the zip (`re3cr-....zip`) in your Downloads folder, no need to unzip it. The installer takes what it needs from it.
3. **Windows 10 or 11**. Game sound in recorded videos needs Windows 10 version 2004 or later.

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

## In-game keys (default, all can be changed in the HOTKEYS menu)
| Key | Action |
|---|---|
| M | Speedrun menu (main menu) |
| V | Record video on/off |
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
Your runs, PB, keys and settings are created on your own PC when you play (`_hd_outils\timer`, `runs` folder). Your videos go to `RE3 Speedrun Videos` in the game folder. Nothing of yours is uploaded, and this repository ships none.

## Uninstall
Copy `ddraw.dll` and `config.ini` back from `_backup_speedrun`, then delete `_hd_outils` and `BIOHAZARD (R) 3 Speedrun.exe`.

## For developers
- `src/timer`: the in-game mod (`re3timer.dll`, build with `build.bat`, Visual Studio Build Tools x86)
- `src/patch_ddraw`: scripts that patch Classic REbirth's `ddraw.dll`
- `tools/make_patch.py`: makes `files/ddraw.patch` from the original and patched `ddraw.dll`
- To publish a new version: update the files, raise `version.txt`, sign with `tools/sign_release.ps1 <private key>` (the key is never in this repository), push to `main`.

## Support the project

The mod is free. If it helps your runs and you want to say thanks, you can [buy me a coffee on Ko-fi ☕](https://ko-fi.com/bluefeyz).

Ideas and bugs are welcome in [Issues](https://github.com/bluefeyz/RE3-Speedrun-bluefeyz/issues).

## Credits

- [Classic REbirth](https://classicrebirth.com/), which makes the PC version run on modern Windows and on which this mod is built.
- Resident Evil 3 is a game by Capcom. This is a fan project, not affiliated with or endorsed by Capcom.
