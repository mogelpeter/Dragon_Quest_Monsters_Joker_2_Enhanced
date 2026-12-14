<div align="center">

# Dragon Quest Monsters: Joker 2 Enhanced

**The Nintendo DS game as a native program for your PC, built from your own cartridge dump.**

[![Release](https://img.shields.io/github/v/release/mogelpeter/Dragon_Quest_Monsters_Joker_2_Enhanced?style=flat-square&color=2b6cb0&include_prereleases)](https://github.com/mogelpeter/Dragon_Quest_Monsters_Joker_2_Enhanced/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/mogelpeter/Dragon_Quest_Monsters_Joker_2_Enhanced/total?style=flat-square&color=2f855a)](https://github.com/mogelpeter/Dragon_Quest_Monsters_Joker_2_Enhanced/releases)
[![License: GPL-3.0-or-later](https://img.shields.io/badge/license-GPL--3.0--or--later-718096?style=flat-square)](LICENSE)
[![Platform](https://img.shields.io/badge/platform-Windows%2010%20%7C%2011-4a5568?style=flat-square)](#install-windows)
[![Status](https://img.shields.io/badge/status-early%20development-b7791f?style=flat-square)](docs/ROADMAP.md)
[![Written in](https://img.shields.io/badge/written%20in-Rust%20%2B%20C-b7791f?style=flat-square)](#how-it-works)
[![Discord](https://img.shields.io/badge/Discord-join%20the%20server-5865F2?style=flat-square&logo=discord&logoColor=white)](https://discord.gg/Vb48qwrg9B)
[![Discord user](https://img.shields.io/badge/Discord-%40mogelpeter-5865F2?style=flat-square&logo=discord&logoColor=white)](https://discord.gg/Vb48qwrg9B)

[Download](https://github.com/mogelpeter/Dragon_Quest_Monsters_Joker_2_Enhanced/releases/latest) &nbsp;|&nbsp; [Install](#install-windows) &nbsp;|&nbsp; [Status](#status) &nbsp;|&nbsp; [How it works](#how-it-works) &nbsp;|&nbsp; [Analysis](docs/ANALYSIS.md) &nbsp;|&nbsp; [Roadmap](docs/ROADMAP.md)

</div>

---

A static recompilation of *Dragon Quest Monsters: Joker 2* (Europe `CJRP` and USA `CJRE`): the goal is to translate the game's own ARM code to C, compile it for your PC and put a modern window around it.

## Status

**Early development, not played through.** The translated game boots in its own window. In tests it plays from a new game through the airship and the crash to the first fights, scouts a monster, saves from the game's menu and loads again. Nothing of the story after that has been checked, and the window and sound have not been tried by hand. See the [roadmap](docs/ROADMAP.md).

## Extras

Menu bar and in-window panels: controls editor (F1), cheats (F4), snapshots (F5 / F7 / Shift+F5), mods (Shift+F4, see [MODS.md](docs/MODS.md)), save backups (F8), bug report (F10), sharper 3D, [HD text](docs/HD-TEXT.md) and widescreen, save slots, export and import of the save.

## Install (Windows)

Download or clone this repository and double-click `Install.bat`. The setup window asks for your ROM (the European `CJRP` or the USA `CJRE` release) and a folder, installs free build tools if they are missing (Visual Studio C++ build tools, Rust, LLVM, SDL3) and builds the game from your ROM. Nothing from the game is downloaded.

## How it works

1. `tools/ndsx` reads your `.nds` file locally and writes the unpacked programs and files to `extracted/` (never part of this repository).
2. `tools/armlift` turns those programs (ARM and Thumb code, ARM9, ARM7 and the overlays) into C; `scripts\build.bat` compiles it.
3. The runtime in `src/core` provides the DS hardware they expect, `src/app` the window.

```
cargo run --release -p ndsx -- "path/to/your game.nds"
scripts\build.bat
build\dqm.exe
```

Needs Rust, LLVM clang and, for the window, the SDL3 VC development package (`SDL3_DIR`, or unpacked to `deps\sdl3\SDL3-3.4.22`). Started like this, the program takes the files from `extracted\`, the ROM in `roms\` it was built from and saves to `dqm.sav`. The menu bar holds the settings (kept in `settings.ini`), screenshots go to `screenshots\`.

| DS | Keyboard | Gamepad |
|---|---|---|
| D-pad | arrow keys | D-pad, left stick |
| A / B / X / Y | X / Z / S / A | by position, as on the DS |
| L / R | Q / W | shoulder buttons |
| Start / Select | Enter / Backspace | Start / Back |
| Touch screen | left mouse button | |

These are the defaults; keys and buttons can be changed in the game (Help > Controls, F1) or in `controls.ini`.

P pauses, holding Tab fast-forwards, M mutes, F2 changes the layout (stacked, side by side, widescreen), F3 the window size, F9 swaps the screens, F11 switches fullscreen, F12 takes a screenshot, F10 makes a bug report, F5 takes a snapshot, F7 loads it (Shift+F5: all of them), F4 opens the cheat list, F8 lists the save backups, Ctrl+R resets.

Your save is `dqm.sav` (slots 2 to 5: `dqm-slot2.sav` ...). A backup goes to `backups\` at every start.

The ROM and everything made from it are never part of this repository. You need a dump of **your own** cartridge.
