# SRTT Limit Adjuster

Raises the engine limits of **Saints Row: The Third** (Steam or GOG,
DX10/DX11 mode), so mods can add more weapons, cars, clothes, sounds,
effects and animations than the game has room for.

Many of the game's tables are full or nearly full with the DLC installed.
Going past one usually means a crash, a corrupted save or content that is
silently missing. This plugin gives those tables more room while the game
starts. No game file is changed.

It also contains what the game needs to use content that mods add: slots
for added cars and weapons, their reload animations, and vehicles that crush
cars. The Packfile Loader loads the files themselves.

On its own it adds no content. The SRTT Packfile Loader works without it for
smaller mods, but needs it for bigger ones and for added cars and weapons.

## New in 1.0.1

**Update if you use 1.0.0.** With 29 or more homies, 1.0.0 can damage your
save: the game overwrites your respect in it, and loading it can crash. 1.0.1
fixes that, a crash at start with a few added characters, and makes room for
more interface screens. All changes are in `CHANGELOG.md`.

## Requirements

- Saints Row: The Third, Steam or GOG version, started in **DX10/DX11 mode**
  (`SaintsRowTheThird_DX11.exe`). With any other exe it does nothing except
  write "UNSUPPORTED GAME EXE" to its log.
- [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader)
  (`dinput8.dll` in the game folder, tested with 9.7.1).
- Recommended: the
  [SRTT Packfile Loader](https://github.com/MadeOfPuddin/SRTT-PackfileLoader),
  which loads the mods. It counts what they need at every start, and this
  plugin raises its limits to fit.

## Installation

1. Install the Ultimate ASI Loader: put its `dinput8.dll` in the game
   folder (the folder holding `SaintsRowTheThird_DX11.exe`).
2. Copy everything inside `game_folder\` from this download into the game
   folder: `LimitAdjuster.asi` and `LimitAdjuster.ini`.
3. Start the game once and look at `LimitAdjuster.log` in the game
   folder. It should end its first part with `install done`.

The ASI loader's `scripts\` or `plugins\` folder works too. Keep the `.asi`
and the `.ini` together. The log is written next to them.

Back up your saves before you start adding content with mods.

## What it raises

"Default" is the value in the shipped ini. "Auto" says whether a limit goes
above that without you editing the ini:

- **with the loader**: raised at every start if your mods need more. Only
  works when the SRTT Packfile Loader is installed too, because it does the
  counting.
- **always**: gets more room whenever it fills up while you play, with or
  without the loader.
- empty: stays at the value in the ini.

| Limit | Vanilla | Default | Maximum | Auto |
|---|---|---|---|---|
| Unlockables | 384 | 700 | 700 | |
| Homies (`homies`) | 28 | 127 | 127 | |
| Items (`items_3d`) | 430 | 2,048 | 16,384 | with the loader |
| Inventory items (`items_inventory`) | 110 | 250 | 250 | |
| Sound banks | 547 | 1,024 | 8,192 | with the loader |
| Radio cues | 925 | 2,048 | 65,520 | with the loader |
| Mixtape tracks | 145 | 512 | 8,192 | with the loader |
| Streamed sounds per weapon bank | 24 | 48 | 127 | with the loader |
| Weapon sound banks loaded at once | 32 | 64 | 127 | with the loader |
| Streamed sounds per vehicle bank | 15 | 15 | 127 | with the loader |
| Size of a bank with audio | 128 MB | 2 GB | 2 GB | |
| Vehicles | 132 | 256 | 256 | |
| DLC and added cars in the garage | 20 | all | all | |
| Memory per streamed vehicle | 2 MB | 3 MB | 8 MB | with the loader |
| Clothing slot types | 24 | 32 | 32 | |
| Cloth physics files | 384 | 4,096 | 65,520 | always |
| Compositing layers | 600 | 1,200 | 4,096 | with the loader |
| Streamable containers | 9,000 | 65,520 | 65,520 | |
| Weapon store camera views | 46 | 255 | 255 | |
| Characters | 468 | 1,024 | 4,096 | with the loader |
| Names in `character_definitions` | 20 KB | 512 KB | 512 KB | |
| Heads and props in `character_definitions` | 32 KB | 512 KB | 512 KB | |
| Spawn ranks | 55 | 256 | 1,024 | with the loader |
| AI personalities | 20 | 64 | 255 | with the loader |
| Cheats | 200 | 400 | 4,096 | with the loader |
| Animation groups | 34 | 4,096 | 4,096 | |
| Animations | 6,500 | 7,500 | 7,500 | |
| Animation triggers | 7,500 | 16,384 | 65,536 | with the loader |
| Animation sounds | 1,600 | 8,192 | 65,536 | with the loader |
| Explosions | 100 | 256 | 4,096 | with the loader |
| Effects | 675 | 1,024 | 4,096 | with the loader |
| VFX | 600 | 1,024 | 4,096 | with the loader |
| Objects damaged per explosion | 64 | 64 | 4,096 | |
| Decals (bullet holes, blood, tyre marks) | 256 | 1,536 | 4,096 | |
| UI images | 1,664 | 2,048 | 2,304 | with the loader |
| Names of UI screens and their scripts | 12 KB | 64 KB | 64 KB | |
| Texts of the game / of the DLC | 1088 KB / 50 KB | 1088 KB / 50 KB | 64 MB each | with the loader |

If a mod has very large explosions that leave nearby people or cars unharmed,
raise `[Effects] ExplosionTargets` in the ini, for example to 1024.

It also enlarges the memory pools and name lists behind these tables (with
the loader, these are raised to fit as well), the colour-grading memory and the
UI element pools, which get more room whenever they fill up while you play. The
ini explains every setting.

With the loader it also makes room for the mod packfiles themselves (the
game's 27 slots are all in use) and for the interface textures mods add.

It fixes four vanilla bugs along the way: base-game unlockables past 350
corrupting the save, DLC and added cars past 20 lost from the garage, more
than 400 character definitions overwriting the stack, and inventory / weapon
entries left broken when memory runs out.

## DLC and added cars in the garage

A save has room for 20 garage cars that are DLC or added cars. With more, the
vanilla game loses the rest and can fill the garage with cars you never
owned. This plugin keeps all of them, with or without the loader. There is
nothing to set up.

The save itself still holds the first 20. The others are in a small file
next to it, `sr3save_XX.garage` (`XX` is the number of the save). If you copy
or back up a save, take that file with it.

Without this plugin, or without that file, the save still loads, with its 20
DLC and added cars. Saving then without the plugin drops the others for good.

The number of cars the garage holds in all is unchanged. "Your garage is
full" still appears at 64 stored cars (cars you were given as a reward don't
count).

## Content added by mods

Content that mods add works without any settings:

- **Cars** added to `vehicles.xtbl` load after the DLC cars. Cheats, spawn
  groups and notoriety spawns can use them.
- **Weapons** added to `weapons.xtbl` / `items_inventory.xtbl` are no longer
  overwritten by the DLC weapons.
- **Effects** added to `effects.xtbl` and `vfx.xtbl` load as well.
- **Animation groups** added by mods work like the built-in group they are
  based on, including reloads. Dual-wielded weapons can have their own reload
  animations.
- **Vehicles** a mod marks with `Chassis_Can_Crush` crush cars like tanks do.
- **A plus in the menus** marks what mods add: clothing, outfits, hair, cars,
  weapons and rims, in stores, wardrobe, garage, weapon cache and the phone's
  vehicle list.
- **The DLC symbol** also appears on DLC hair, weapons and cars in the phone's
  list, where the game doesn't show it.

`[Content]` in the ini has a setting for each: `AddedItemIcons` for the plus,
`DlcIcons` for the DLC symbol. `ContentSymbols` sets where they appear: `all`
menus, only where the `game` shows DLC symbols itself, or `off`.

## Settings

`LimitAdjuster.ini` is read when the game starts. Setting a limit to its
vanilla value (or lower) leaves it alone, except that some limits can still
be raised when your mods need more. `[Auto] Enabled=0` stops the
loader from raising any. The defaults use more memory than the vanilla game.

## Co-op

Both players should use the same content mods. There is nothing to set up.

Items on the ground are sent to the other player as a number that only
reaches 511. When your mods bring the total number of items past 512, the
Limit Adjuster sends a bigger number, so both players then need the Limit
Adjuster and the Packfile Loader. With fewer items nothing changes, and
players without the Limit Adjuster can join.

Without the Packfile Loader, set `[Coop] ItemIndexBits=16` on both PCs for
such mods.

## The log

`LimitAdjuster.log` first lists what was raised, then how full each limit
gets while you play, for example `vehicles: 144 / 256 used`.

| Log says | Meaning |
|---|---|
| `UNSUPPORTED GAME EXE` | DX9 mode or another game build. Start the game in DX10/DX11 mode. |
| `NOT patched`, `NOT raised` | Another mod already changed that part of the game. That limit stays as it was. |
| `WARNING: over 90% full`, `FULL` | Raise that limit in the ini. |
| `decals` full, without a warning | Normal. The game removes the oldest decal when it needs room. |
| the same for `animation files` | Normal, also without mods. The game loads animations as you play and reuses freed entries once all 7,500 are taken. |
| `another plugin takes care of the garage` | Another plugin already keeps the garage cars past 20. Only one of them does it. |
| `this save was damaged by more than 28 homies` | The save was made with 1.0.0. It loads, but check your respect. If it is wrong, load an older save. |
| `belongs to another save` | The `.garage` file doesn't match the save, so only its 20 DLC and added cars were loaded. |
| `more than the engine ceiling` | Your mods need more than the game can handle. Remove some. |

No log at all means the ASI loader didn't load the `.asi`. Check that
`dinput8.dll` is the Ultimate ASI Loader and sits next to the exe.

`[Diag]` has more logging for mod makers, off by default: `SimLookups`
(items without a registered physics file), `ContainerFails` (containers that
failed to load) and `GameMessages` (the engine's own messages).

For crashes, set `[Diag] CrashLog=1`, reproduce the crash and include the
log in your report.

## Uninstalling

Remove the mods that need raised limits first, or the game may crash. Then
delete `LimitAdjuster.asi`, `LimitAdjuster.ini` and `LimitAdjuster.log`.
Your saves keep working, each with 20 of its DLC and added garage cars.

## Known limitations

- Other plugins that raise the same limits conflict with this one. Use one.
- A save keeps at most 200 unlocked cheats.
- A save has room for the status of 28 homies, and those in use come first.
  The others start fresh after loading and can still be called once unlocked.
- `[Anim] AnimFiles` (more than 7,500 animation files) is experimental and
  off by default.
- The garage still holds 64 stored cars.
- Saves store garage cars by slot number, not by name. If you remove, replace
  or reorder mods that add cars, added cars in your garage can turn into other
  added cars, with wrong parts or colors, and that may crash the game. Before you
  change those mods, take the added cars out of the garage and save. Adding a
  car that loads after the others is safe. Added weapons are stored by name,
  so they aren't affected.
- Cars that went missing from a save before this plugin was installed can't
  be brought back.

## For mod makers

With the Packfile Loader installed there is nothing to do. A plugin can also
report a need itself, before the game's code starts (from `DllMain`), through
the exported function `DWORD __cdecl SrttLimits_Need(const char* name, DWORD count)`.
It returns the resulting capacity, or 0 for an unknown name. The names are
the ones in the log's `auto:` lines.

The game's tables move when they grow, so don't hard-code their addresses.
The header comment of `src\srtt_limit_adjuster.cpp` lists where to read the
current ones.

## Building from source

Needs Visual Studio 2022 (or its Build Tools) with the C++ x86 tools.
Making the release zip and running the test scripts also needs Python 3.

```
build.bat                -> build\LimitAdjuster.asi
build.bat selftest       -> also the offline checks (usage in tests\run_selftest.py)
python make_release.py   -> builds, then dist\SRTT-LimitAdjuster_v<version>\ and its .zip
```

## License

MIT, see [LICENSE](LICENSE). Includes
[safetyhook](https://github.com/cursey/safetyhook) (Boost Software License
1.0) and [Zydis/Zycore](https://github.com/zyantific/zydis) (MIT); see
[THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md).

Made by MadeOfPuddin with Claude. Ideas, direction and in-game testing by MadeOfPuddin.
