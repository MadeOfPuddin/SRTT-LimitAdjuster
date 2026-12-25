# Changelog

## 1.0.1 (2026-12-25)

- **Fixes damaged saves with more than 28 homies.** A save has room for 28.
  The game writes all of them, so with 29 or more (possible since 1.0.0) they
  overwrote the respect in the save, and loading it could crash. Now at
  most 28 are written, the ones in use first; the others stay callable.
  Damaged saves load again, but respect that was overwritten can't be brought
  back: load an older save if you have one.
- Fixes a crash while the game starts when mods add a few characters
  (`character_definitions.xtbl`). The memory for the names in that table is
  now 512 KB instead of 20 KB, and for its heads and props 512 KB instead of
  32 KB. Both were almost full in the unmodded game with its DLC. There is
  nothing to set in the ini.
- Mods can add more interface screens: the memory for the names of screens and
  their scripts is now 64 KB instead of 12 KB, which was 98% full.
- The log shows how full all three are.

## 1.0.0 (2026-12-25)

First public release.

- Raises the table, slot and memory limits listed in the README.
- With the SRTT Packfile Loader installed, most limits are raised at every
  start to what the installed mods need (`[Auto]`).
- The UI element pools get more room whenever they fill up while playing.
- The memory for in-game texts grows when mods bring more than fits.
- Makes room for the Packfile Loader's mod packfiles and interface textures.
- Added cars, weapons and effects get slots after the DLC's instead of being
  overwritten. Added animation groups work, including their reloads.
- Keeps every DLC and added car in the garage. The game's saves only have
  room for 20, the others go to a small file next to the save.
- Vehicles marked with `Chassis_Can_Crush` crush cars like tanks do.
- A plus in the menus marks clothing, hair, cars, weapons and rims that mods
  add (`[Content] AddedItemIcons`). DLC hair, weapons and phone vehicles get
  the game's DLC symbol (`DlcIcons`). `ContentSymbols` sets which menus.
- The number of objects one explosion can damage can be raised in the ini.
- Bullet holes, blood and tyre marks no longer disappear early: 1,536 at the
  same time instead of 256.
- Every limit's use is logged while playing, with a warning above 90%.
- Optional extra logging for mod makers (`[Diag]`).
- Fixes for unlockable saves, character definitions and failed item
  allocations.
- Co-op item numbers get wider by themselves when mods bring the game past
  512 items.
- Checks the game exe before patching. The Steam and GOG
  `SaintsRowTheThird_DX11.exe` are supported; anything else is left alone.
