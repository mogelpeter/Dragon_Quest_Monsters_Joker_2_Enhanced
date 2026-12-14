# Analysis

Findings about the game binary. Europe release, game code `CJRP`, header version 0, 128 MiB. Nothing of the game itself is in this repository.

## Programs

| Part | RAM address | Size | Notes |
|---|---|---|---|
| ARM9 | `0x02000000`, entry `0x02000800` | `0x89F40` stored, `0xD5878` unpacked | BLZ-compressed, Nitro SDK `0x04027539` |
| ARM9 autoload ITCM | `0x01FF8000` | `0x7780` + bss `0x240` | at offset `0xCE080` of the unpacked ARM9 |
| ARM9 autoload | `0x027E0000` | `0x60` + bss `0x20` | at offset `0xD5800` |
| ARM7 | `0x02380000`, entry `0x02380000` | `0x27130` | stored as is |

## Overlays

All six ARM9 overlays are BLZ-compressed and load at the same address, `0x021C5DC0`, so exactly one of them can be in memory at a time.

| ID | Size | BSS | Static initialisers |
|---|---|---|---|
| 0 | `0x5D680` | `0x187C0` | `0x0222162C` - `0x02221630` |
| 1 | `0x4CF00` | `0x1AAC0` | `0x02211160` - `0x02211164` |
| 2 | `0x1CA0` | `0x20` | `0x021C7A48` - `0x021C7A60` |
| 3 | `0xD0C0` | `0x5540` | `0x021D28BC` - `0x021D28CC` |
| 4 | `0x3B320` | `0x6A80` | `0x021FF560` - `0x021FF564` |
| 5 | `0x35A0` | `0x960` | `0x021C8B3C` - `0x021C8B40` |

Overlays 0, 1, 4 and 5 have an empty initialiser table (only the terminating 0); 2 has five initialisers and 3 has three.

Consequence for the recompiler: code is lifted per overlay, and the dispatcher picks a block in the overlay range by the program counter **and** the overlay that is currently loaded.

## ARM and Thumb

Rough count of function prologues (`push {..., lr}`) by bit pattern. Data that happens to match is counted too, so these are indications, not function counts.

| Part | ARM | Thumb | `blx` immediate (ARM to Thumb) |
|---|---|---|---|
| ARM9 | 2914 | 1373 | 951 |
| overlay 0 | 1577 | 92 | 1 |
| overlay 1 | 1510 | 103 | 0 |
| overlay 4 | 936 | 932 | 483 |
| overlays 2, 3, 5 | 235 | 8 | 5 |
| ARM7 | 623 | 12 | 2 |

Thumb is a large part of ARM9 and overlay 4, so the recompiler needs to translate Thumb code, not only ARM.

## Recompiler

One C function per basic block, returning the next address (bit 0 set = Thumb). ARM and Thumb blocks have separate tables, so code that is found in the wrong state is never reached. Overlays are separate modules with their own tables.

Differences between the CPUs that matter: `LDR` / `LDM` / `POP` into `pc` switch between ARM and Thumb on the ARM9 (ARMv5TE) but not on the ARM7 (ARMv4T); `BLX` exists only on the ARM9. `MOV pc` / `ADD pc` never switch.

Thumb `switch` statements (133 of them, in ARM9 and overlay 4) are `cmp` / `bhi` / `add r, r` / `add r, pc` / `ldrh` / `lsl` / `asr` / `add pc, r` followed by a table of halfword offsets.

The SDK wraps BIOS calls as `swi n; bx lr` (41 Thumb wrappers in ARM9 and ARM7): the lifted `SWI` leaves the caller's `lr` alone.

Instructions lifted at the moment (includes data taken for code):

| Module | ARM | Thumb |
|---|---|---|
| ARM9 | 147920 | 107811 |
| overlays 0-5 | 201497 | 67568 |
| ARM7 | 37589 | 1299 |

## Code that changes itself

Overlay 2 holds functions that are stored scrambled in the ROM. While the game runs they are decrypted in place, called and encrypted again (the usual shape of a DS copy protection). Static translation cannot follow that, so overlay 2 is not lifted: the runtime's interpreter executes whatever is in memory, unchanged, like an emulator does. Nothing is decrypted ahead of time and no check is removed.

What the check asks the hardware, seen while running: it runs once shortly after the start, reads the card below 0x8000 (a real card redirects such reads) and takes checksums of the answers. The runtime redirects them the same way, and the check ends in its passing branch; with the redirect switched off it ends in the failing one, without any visible effect in the first scenes. It wrote outside its own area only to the stack. So the fix for trouble from this check is accurate hardware, never a change to the game. Up to the first save from the menu (airship, crash, wreck) and through the first fights and scouting after it the card is not read that way again while playing. **Continue runs the same check again** (the same six reads, when the saved game is loaded); whether anything later does too is not known. Its result goes into one word of main RAM (`0x020E1338`, in both releases), which differs between a passing and a failing run in that word only, by bit `0x400`: `0x8159` / `0x8559` at the start, `0x505B` / `0x545B` at Continue (the other bits are not the same at the two places).

Reported by others (not reproduced here, and about the Japanese releases): on flashcarts, characters on the airship disappear later in the story, or the screen stays white, while emulators do not show it ([nds-bootstrap issue](https://github.com/ahezard/nds-bootstrap/issues/229), [forum thread](https://www.romulation.org/forum/threads/dragon-quest-monsters-joker-2-j-anti-piracy-thread.40417/), [translation project](https://github.com/p0chilla/DQMJ2Pro_Translation_FR)). This fits a start-up check whose result is only acted on much later.

The same interpreter runs any instruction the lifter did not find.

## Saved game

The chip is a 64 KiB EEPROM (2-byte addresses, 128-byte pages). One save of `0x6994` bytes sits at its start: a `0x90` byte header and `0x6904` bytes of data.

| Header offset | Content |
|---|---|
| `0x00` | `SYN` and a zero byte |
| `0x04` | chip size, `0x10000` |
| `0x08` | length of the save, `0x6994` |
| `0x88` | 32-bit sum of the data's words |
| `0x8C` | 32-bit sum of the header's first `0x8C` bytes |

The game reads the header at the start. A header that fails the check is reported as a corrupted log and cleared; New Game clears it too. The data is gathered from four RAM blocks, in this order: `0x021AF118` (`0x3F3C` bytes, with the story flags at `+0x3E70`), `0x021AC750` (`0x34`, the save place), `0x021AD77C` (`0x199C`), `0x021AC784` (`0xFF8`). The public [save editor](https://www.woodus.com/den/games/dqm5ds/save_data_editor.php) names many fields inside the data.

## Soft reset

The game restarts itself (for example from the corrupted-log message back to the title): it reads the ARM9 program from the card again, from `0x8000` on, and its start code unpacks it. The "packed" mark it looks at lies in the first 16 KiB, which are not read again, and the start code never clears it. So the runtime has to start from the program as the card holds it, not from the unpacked copy the recompiler works on.

## File system

3851 files, 3850 in the root directory and one under `dwc/` (Nintendo Wi-Fi Connection). Most common types: `.a` (1560), `.e` (531), `.m` (429), `.md` (237), `.pos`, `.scrn`, `.ca`, `.nsbmd` / `.nsbtx` (Nitro 3D models and textures). Sound is in `sound_data.sdat`, battle and synthesis tables are `*Tbl.bin`. The formats of the game's own types are not decoded yet.

## Open questions

- How the game loads overlays (needed for the dispatcher hook).
- Which Thumb regions are Nintendo SDK libraries (Wi-Fi code in particular).
- How much of the program is found by the lifter.

## Game files (what `tools/dqmpack` reads and writes)

- **ASH** (compression): `ASH\0`, unpacked size (u32), two words the game does not check (`0x64` and a number), then tokens from offset 16.
  A flag byte with bit 0 clear: `flag >> 1` literal bytes follow. Bit 0 set: with the next byte a u16 `v`; copy `(v >> 12) + 3` bytes from
  `max(0, out - 0x800) + ((v >> 1) & 0x7FF)`.
- **FPK** (archive): `FPK\0`, count (u32), per file a 32 byte name, offset and size (u32); files aligned to 4 bytes. Files may be ASH.
- **Character set:** u16 code points at `0x020C6F62` (the same in `CJRP` and `CJRE`): `A` is byte `0x0D`, `a` is `0x27`. `E0`, `E1`, `E4`
  prefix a second byte (table index `0xE6`, `0x118`, `0x2AF` plus it); `E3 xx` are codes (`E3 1B` ends a text, `E3 15` new line,
  `E3 1C n` colour).
- **Message files** (`msg_*.binA`, `message*.binA`): FPK of one part per language, texts one after the other, each ended by `E3 1B`.
- **Scripts** (`SCR\0`, in the `.e` archives): 1024 u32 entry points (`0xFFFFFFFF`: none), then instructions. Opcodes `0x400`-`0x41D` have
  fixed sizes; below `0x400` the second word is the size. `0x47` says a text, `0x87` sets the speaker's name; what follows the text's end
  mark is padding, not always zeros. `0x409`, `0x40A`, `0x40C`-`0x40E` hold an absolute target in their second operand, `0x400` a
  relative one.
- **Tables:** `BtlEnmyPrm2.bin` 8 + 1400 x 100 bytes (species at 0, HP, MP, attack, defence, agility, wisdom as u16 from 48),
  `ItemTbl.bin` 8 + 256 x 88, `SkillTbl.bin` 8 + 85 x 180, `LevelUpTbl.bin` rows of 100 u32, `SkillPointTbl.bin` 100 bytes.
- **Pictures:** `D16\0`, width, height (u16), 15 bit pixels. Model textures are the `TEX0` block of `BMD0` / `BTX0` files (formats 1-4, 6
  and 7 are handled, not the 4x4 compressed one). The second monster of a saved team has its nickname at `0x021AF118 + 0x1F0` in memory.

