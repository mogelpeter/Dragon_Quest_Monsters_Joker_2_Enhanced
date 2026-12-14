# Roadmap

Rule: this file is updated in the same commit as every finished step. A step is only Done when it is built and verified.

Last updated: 2026-12-14

## At a glance

| # | Step | State |
|---|---|---|
| 1 | ROM extractor and first analysis | Done |
| 2 | Recompiler: ARM and Thumb to C, ARM9 + ARM7 | Done |
| 3 | Overlays: lift each one, dispatch by loaded overlay | Done |
| 4 | Runtime: CPUs, memory, IO, card, save | New game through the crash to saving from the menu; loading and soft reset work |
| 5 | Picture: 2D engines, 3D engine | Title, name entry, intro scenes; the rest not checked |
| 6 | Sound | Mixer in place, level checked, not listened to |
| 7 | Window, input, menu | Done; not clicked or played by hand yet |
| 8 | Installer for your own ROM | Done on Windows; a PC without the build tools not tried |
| 8b | Release system: versions, source-only release zip, updater script | Done; nothing published |
| 8c | USA release | Done as far as the European one, to the first scouted monster |
| 9 | Play-through check | Airship, crash, first fights and first scouted monster done; the rest of the story not played |
| 10 | Enhancements: higher resolution, widescreen, cheats, mods, snapshots, save tools, HD text, mod tools (10a to 10i) | Done |
| 10a | Window panels and controls editor | Done |
| 10b | Save safety: protection, backups, slots, export / import | Done |
| 10c | Cheats | Done; most codes not tried one by one |
| 10d | Snapshots (save states) | Done |
| 10e | Bug report and update check | Done; the download not possible yet (private repository) |
| 10f | Sharper 3D and widescreen | Done; in battle not looked at |
| 10g | Mods (replacing game files) | Done |
| 10h | HD text | Done in dialogues, menus, status and battle; other screens not looked at |
| 10i | Mod tools (`dqmpack`: texts, battle tables, textures and backgrounds) | Done; 2D menu tiles, icons and adding new content not covered |

## Done

1. `tools/ndsx` reads a ROM, unpacks the compressed ARM9 and all six overlays, and extracts the file system. Findings in [ANALYSIS.md](ANALYSIS.md).
2. `tools/armlift` translates ARM9, all six overlays and ARM7 (ARM and Thumb state) to C; `scripts/build.bat` compiles the result. The instruction translation was compared with an emulator on random instructions and states, for both CPUs, without differences.
3. Overlays: the dispatcher picks the blocks of the overlay that is in memory.
4. Runtime (`src/core`): both CPUs with interrupts, timers, DMA, IPC, game card, 2D and 3D engines, and an interpreter for code without a lifted block. The game boots to its title menu; a new game goes through the name entry into the 3D intro with its dialogue and on to free movement aboard the airship.
5. Saved games: the format is known, a save with the state of a running game loads through Continue, and a corrupted one is rejected by the game and cleared on the chip.
6. Soft reset: the game restarts itself and comes back to the title.
7. Window: menu bar (reset, pause, fast forward, volume, language, screenshot, layout, window size, scaling, fullscreen, controls help), `settings.ini`, keys and gamepad buttons in `controls.ini`. With several ROMs in `roms\`, the one the game was built from is used. Settings, menu choices, screenshot and reset were run with dummy devices; the menu bar was seen in a real window.
8. Installer: `Install.bat` opens a setup window that takes your ROM (Europe or USA, others are refused), installs missing build tools, builds the game into a folder of your choice, adds shortcuts and an uninstaller that can keep the save. Run on a clean copy of the sources: installed, started, uninstalled.

9. Releases: the version is in `VERSION` and the window title; `python release/make_release.py` builds a source-only zip and refuses anything holding game data (`--publish` makes a GitHub release, only on request). `installer/update.ps1` builds a new version beside the running one and swaps it in, keeping the old one, the ROM, the save and the settings.

10. USA release (`CJRE`): builds and runs like the European one; the card check passes, a saved game loads through Continue, soft reset works. The game is in English there, so the language menu is off.

11. In-window panels (DQ-style, keyboard, gamepad, mouse) and the controls editor (F1): every DS button gets a key and a gamepad button, written to `controls.ini`.

12. Saves: the file is written only once the game has finished writing, and a broken save never replaces a good one (it goes to `.refused`). Backups at every start and before a restore or import (F8 lists and restores, newest 20 kept), five save slots, export and import (`.sav`, DeSmuME `.dsv`).

13. Cheats (F4): the community codes for both releases are built in (no copy check bypass, no Wi-Fi bypass, no backlight codes). Codes that change program code work: the changed pages run from memory in the interpreter. Verified with the money code and the instant message code, also across a soft reset.

14. Snapshots: F5 takes, F7 loads, Shift+F5 lists eight slots, three automatic ones (every five minutes of play) and "Undo load", with previews. A snapshot taken in the intro and loaded into a fresh run gives the same memory and pictures 1500 frames later. They never change the save file. Fixed: a snapshot taken just after a high note had ended was refused as not made by the game.

15. Bug report (F10): one zip with both screens, a snapshot, the save, the settings and facts about the PC, no names or folders; the player posts it on Discord or GitHub. Update check at the start (can be turned off): a newer release is offered in a strip and installed by `installer\update.ps1` while the game runs. Snapshot files with values the game never makes are refused.

16. Graphics: Enhanced mode draws the 3D at 2x, 4x or 8x the DS resolution; widescreen shows one screen large and the other small in a corner (size, opacity, auto-hide).

17. Mods: folders in `mods\` whose files take the place of the game's files at the card, with a list to turn them on and off ([MODS.md](MODS.md)). The ROM is never changed.

18. Play-through (Europe): from a new game through the crew's errands on the airship, the crash, the walk back to the wreck and the monster pen to the first save from the game's own menu, which loads again through Continue. No unlifted code, and the card is only read for the check at the start. Found and fixed on the way: touch did nothing (the last byte of every SPI transfer was lost, so the game dropped the console settings with the touch calibration, and positions were 32 pixels off), and the snapshot fault named in item 14.

19. First fights (Europe): back out of the wreck to the island, Rory's lesson, a battle won with its level up, a monster scouted, a save with both monsters from the menu that loads again through Continue. Snapshots taken in battle load into a fresh run and the fight goes on. No unlifted code. Continue runs the game's card check a second time, and it passes there too ([ANALYSIS.md](ANALYSIS.md)).

20. HD text (Graphics > HD text): the letters the game draws are drawn again at 4 times the DS size, or the 3D resolution, from a system font, with the game's colours and outline ([HD-TEXT.md](HD-TEXT.md)). The game runs bit for bit the same. Looked at: dialogue, the field menu, status and tactics, the battle menu and monster names, in the European release; the dialogue also in the American one. Drawing it costs about 2 ms a frame at 8x.

21. Mod tools (`tools/dqmpack`, installed beside the game): every text to one file and back (longer dialogue moves the script's jumps), the battle tables as `.tsv`, model textures and 16 bit backgrounds as PNG ([MODS.md](MODS.md); the formats in [ANALYSIS.md](ANALYSIS.md)). Exports packed without a change write nothing; with every line changed, all lines read back as written (but 95 debug lines ending in half a code). In the game: a changed dialogue line and a recoloured monster texture show.

## Not verified yet

- Publishing a release, and the updater's download: the repository is private, so without signing in the download does not work yet.
- The USA release past the first scouted monster (up to there it was replayed like the European one).
- The story past the first scouted monster: synthesis, bosses, the other islands. The card check passes at the start and at Continue; whether the game repeats it anywhere later is not known.
- Touch: a tap in the monster pen lands on what it touches. The title menu and the name entry did not react to taps (not compared with a console), and no mouse click in the window was tried.
- The installer on a PC without the build tools (winget installs, SDL3 download), drag and drop, the shortcuts and the Add/Remove entry. Linux has no installer.
- The system's file boxes for export and import.
- The other cheat codes one by one, in battle and in the menus they change.
- Whether later versions can load snapshots taken now.
- The Discord and GitHub buttons of the bug report, and an update from a real release.
- The window in use: controls, gamepad, rebound keys, sound and frame pacing were only run with dummy devices; no menu item was clicked by hand, and the message boxes and fullscreen were not seen on screen.
- Whether the lifter finds all code. What it misses is interpreted and reported.
- Coprocessor, `SWI` and status register instructions (not part of the comparison).
