# Mods

A mod changes files of the game (pictures, texts, models, maps, battle data, sounds) without touching your ROM. The game reads its files
from the ROM's file system; a mod puts its own file in the place of a file of the same path. Turn mods on and off in
**Game > Mods...** (Shift+F4). Changes take effect when the game is started again (the window offers it).

## Where mods go

```
mods/                       made at the first start, in the game's folder (beside dqm.sav)
  my-mod/                   one folder per mod; the folder name is the mod's id
    mod.ini
    data/
      title_logo_P.pal      replaces the game's file title_logo_P.pal
```

The paths under `data/` are the game's own paths, the same as in `extracted/data/`: copy a file from there into your mod, change it, done.
Upper and lower case do not matter. A file under `data/` that the game does not have is ignored (the list says how many). Code (the
programs and overlays) cannot be changed by a mod.

## mod.ini

```ini
name = Bigger logo
version = 1.0
author = Your name
description = One line about what the mod changes. More description lines are joined.
# optional:
game = CJRP, CJRE      # the release it is made for: CJRP / EU / Europe, CJRE / USA / US, or any (default)
needs = 0.1.0          # the lowest version of this program it works with
priority = 0           # load order: lower first; of two mods changing a file, the later one wins
```

Only `name` is needed (it defaults to the folder name); a folder without `mod.ini` is listed but not loaded.

## Making a mod with dqmpack

`dqmpack` lies beside the game's program in the installed game (it is built with it). It turns texts, battle tables and pictures into files
you can edit, and packs what you changed into a mod. It only reads the folder `extracted`; the game's files stay as they are. The folders `extracted` and `mods` lie one level above the
`game` folder. In a command prompt in the `game` folder:

```
dqmpack texts         ..\extracted texts.txt
dqmpack texts-pack    ..\extracted texts.txt ..\mods\my-mod
dqmpack tables        ..\extracted tables
dqmpack tables-pack   ..\extracted tables ..\mods\my-mod
dqmpack pictures      ..\extracted pictures m000
dqmpack pictures-pack ..\extracted pictures ..\mods\my-mod
```

Only what you changed goes into the mod: files with changed lines, values or pixels. Start the game again to see it.

**Texts.** One line a text: `number = text` under a `[file/part]` line. Dialogue is in the `d###.e` parts, names and menus in `msg_*` and
`message*`; the last letter of a part's name is the language (E English, F French, I Italian, S Spanish, D German, J Japanese).
`{..}` are the game's codes and stay (`{e315}` is a new line). A line may get longer: the script's jumps follow. Only letters the game has
can be used.

**Tables** (tab separated, any spreadsheet): `BtlEnmyPrm2` (enemies: species, HP, MP, attack, defence, agility, wisdom and the rest by
offset), `ItemTbl`, `SkillTbl`, `LevelUpTbl` (experience per level, one curve a row), `SkillPointTbl`. Change values, not rows or columns.
Columns named `at<number>` are values whose meaning is not known: change them only to find out.

**Pictures.** The textures of 3D models (monsters are the `m###.m` files; the last argument of `pictures` picks files by name, without it
all are written) and the 16 bit backgrounds (`.d16`). Keep the size and the file name. A palette PNG keeps its colour numbers, and
changed palette colours are taken over (textures that share a palette change together); other pictures are matched to the texture's
colours.

Not covered: the 2D tiles of menus (`.chr` / `.scrn`), the monster icons, compressed 4x4 textures, sounds. New files cannot be added,
only existing ones replaced.
