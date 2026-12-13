# Roadmap

Rule: this file is updated in the same commit as every finished step. A step is only Done when it is built and verified.

Last updated: 2026-12-13

## At a glance

| # | Step | State |
|---|---|---|
| 1 | ROM extractor and first analysis | Done |
| 2 | Recompiler: ARM and Thumb to C, ARM9 + ARM7 | Done |
| 3 | Overlays: lift each one, dispatch by loaded overlay | Lifted; dispatch open |
| 4 | Runtime: CPUs, memory, IO, card, save | Open |
| 5 | Picture: 2D engines, 3D engine | Open |
| 6 | Sound | Open |
| 7 | Window, input, menu | Open |
| 8 | Installer for your own ROM | Open |
| 9 | Play-through check | Open |
| 10 | Enhancements: higher resolution, HD text, widescreen, cheats, mods, snapshots | Open |

## Done

1. `tools/ndsx` reads a ROM, unpacks the compressed ARM9 and all six overlays, and extracts the file system. Findings in [ANALYSIS.md](ANALYSIS.md).
2. `tools/armlift` translates ARM9, all six overlays and ARM7 (ARM and Thumb state) to C; `scripts/build.bat` compiles the result. The instruction translation was compared with an emulator on random instructions and states, for both CPUs, without differences.

## Not verified yet

- The USA release.
- Whether the programs run: there is no runtime yet.
- Whether the lifter finds all code. What it misses shows up only when the game runs, so the runtime needs a fallback that reports it.
- Coprocessor, `SWI` and status register instructions (not part of the comparison).
