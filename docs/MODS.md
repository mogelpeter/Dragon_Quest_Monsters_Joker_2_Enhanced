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
