# Roadmap

Rule: this file is updated in the same commit as every finished step. A step is only Done when it is built and verified.

Last updated: 2026-12-13

## At a glance

| # | Step | State |
|---|---|---|
| 1 | ROM extractor and first analysis | Done |
| 2 | Recompiler: ARM and Thumb to C, ARM9 + ARM7 | Done |
| 3 | Overlays: lift each one, dispatch by loaded overlay | Done |
| 4 | Runtime: CPUs, memory, IO, card, save | New game into the intro; saving not verified |
| 5 | Picture: 2D engines, 3D engine | Title, name entry, intro scenes; the rest not checked |
| 6 | Sound | Mixer in place, level checked, not listened to |
| 7 | Window, input, menu | Window and input in place, not played by hand yet; menu and settings open |
| 8 | Installer for your own ROM | Open |
| 9 | Play-through check | Open |
| 10 | Enhancements: higher resolution, HD text, widescreen, cheats, mods, snapshots | Open |

## Done

1. `tools/ndsx` reads a ROM, unpacks the compressed ARM9 and all six overlays, and extracts the file system. Findings in [ANALYSIS.md](ANALYSIS.md).
2. `tools/armlift` translates ARM9, all six overlays and ARM7 (ARM and Thumb state) to C; `scripts/build.bat` compiles the result. The instruction translation was compared with an emulator on random instructions and states, for both CPUs, without differences.
3. Overlays: the dispatcher picks the blocks of the overlay that is in memory.
4. Runtime (`src/core`): both CPUs with interrupts, timers, DMA, IPC, game card, 2D and 3D engines, and an interpreter for code without a lifted block. The game boots to its title menu; a new game goes through the name entry into the 3D intro with its dialogue.

## Not verified yet

- The USA release.
- Anything after the first intro scenes. The game's card check at the start passes; the later story part where others report that a failed check shows (airship) has not been reached, nor has a repeat of the check been seen.
- Saving: a new game writes to the save chip, but no saved game has been made and loaded again.
- The window on a real screen: controls, sound and frame pacing were only run with dummy devices.
- Whether the lifter finds all code. What it misses is interpreted and reported.
- Coprocessor, `SWI` and status register instructions (not part of the comparison).
