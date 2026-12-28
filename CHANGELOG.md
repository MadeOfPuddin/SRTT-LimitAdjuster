# Changelog

## 1.0.2 (2026-12-28)

- **Added cars in the garage are found by name.** The game saves them by
  number, and the numbers of added cars change when you add, remove or reorder
  car mods. Garage cars then turned into other cars, with wrong parts, which
  could crash the game. Their names are now stored in `sr3save_XX.garage`.
- Garage cars whose mod isn't installed are kept with the save and come back
  with the mod.
- A car that is listed in `vehicles.xtbl` but whose files are missing is left
  out, with a line in the log. Before, every added car after it was lost too.
- **Clothing stores can sell DLC clothing.** Mods can list items and outfits of
  the DLC tables in `customization_stores.xtbl`. They appear in the store for
  players who own the DLC, also when the base tables contain them. Before, such
  an item was missing and such an outfit crashed the game at the start.
- An outfit of a DLC you don't own no longer hides the outfits listed after it
  in that store. Names that don't exist are left out, with a line in the log.
- **Clothing rewards can name the stores that sell them.** Once unlocked, the
  game sells a `Clothes` or `Outfit` reward in every clothing store. With a
  `<Stores>` list in `unlockables.xtbl` only the listed stores do. The player
  still gets the clothing itself.
- **DLC rewards can be something to earn.** The game gives DLC content by a list
  in the exe, whatever `unlockables.xtbl` says. With
  `<Auto_Unlock>Never</Auto_Unlock>` an entry isn't given by itself any more, so
  a mod can put it on a respect level or make it a mission reward. Players who
  don't own the DLC don't see the entry.
- **More rewards for activities.** An activity has two reward slots, and the
  first of most types uses both. With `<Extra_Rewards>` it can give any number
  more, on the same end screen. Finishing all activities of a type can give 16
  unlockables instead of 3. A save that has them behind it gets new ones
  silently when you load it.
- **Missing rewards for finishing all activities of a type are made up for.** Some
  saves have, for example, all of Super Ethical Reality Climax done, but no
  Mascots. The end screen of the last one adds what the game leaves out, and
  saves that are past it get it when you load them.
- **Unlockables that mods add to a respect level reach saves past that level.**
  The game only hands them out at the moment of levelling up, so they stayed
  locked for good. Now they become available when you load the save: with a
  price you can buy them, without one you get them. The log lists them.
- **Room for 132 added cars.** The vehicle table was big enough, but the memory
  for the cars' data wasn't: with many added cars the game crashed while it
  started. That memory is now 4 MB instead of 246 KB, and the one for vehicle
  files 2 MB instead of 448 KB. The game can't take more than 132 added cars, so
  the readme now says 253 vehicles instead of 256. Cars past that are left out,
  with a line in the log.
- **More room for added clothing.** The memory for the records of clothing,
  outfits and stores is now 2 MB instead of 384 KB, which was over 90% full with
  a big clothing mod.
- **DLC and added cars can be gang vehicles.** Mods can list them under
  `gang_vehicles` in `gang_customization.xtbl`. Before, such a car crashed the
  game when a world loaded. The cars you chose are saved by name, so they stay
  the same when your car mods change.
- **The gang uses the vehicles and the gang sign you choose.** The original game
  saves both choices, but the vehicles only drive around as ordinary traffic,
  and nobody uses the sign. Now they appear in Saints colours, and gang members
  greet and answer with the sign. Two new settings turn this off:
  `ChosenGangVehicles` and `ChosenGangSign`.
- **Gang styles 20 -> 127, gang signs 127 -> 255.** Styles past the 20th were
  lost without a message, the DLC's first. With 128 signs or more the game hung
  while loading a world. There is nothing to set in the ini.
- **Lines per player voice 1,350 -> 4,096, recordings 1,950 -> 4,096.** Mods can
  add many more spoken lines to the player's voices. Lines past the limit were
  left out without a message, and a voice with too many recordings stayed
  silent. There is nothing to set in the ini.
- **Script memory 8 MB -> 16 MB.** The menus, the HUD and the missions share it,
  and mods with big menus fill it up. There is nothing to set in the ini.
- **More damage types to resist.** Unlockables with `<Damage_Resist>` can also
  protect from the ammo flags and ammo names of `ammo.xtbl`, for example `laser`
  or `Stun Charge`, not only from the game's five sources.
- **AI behaviours 44 -> 126, their weapon entries 140 -> 2,048.** The game's own
  table has 44 and 139, so every behaviour a mod added was left out without a
  message. There is nothing to set in the ini.
- **Room for characters with bigger textures.** The memory per character (2 MB)
  and per close-up version (2.5 MB, 95% used by the game itself) now grows to
  what the installed mods need, up to 8 MB and 16 MB. This needs the Packfile
  Loader 1.0.2; without it, set `CharacterSlotKB` and `CharacterCloseupKB`.
- **Up to 47 MB less memory used.** The memory per streamed vehicle starts at the
  game's 2 MB instead of 3 MB, and is raised when an installed car needs more.
  An existing `LimitAdjuster.ini` keeps its value: set `VehicleSlotKB=2048` to
  get this too. Without the Packfile Loader, set 3072 if a big car vanishes as
  it spawns.
- **Radio cues: the highest possible value is 32,767, not 65,520.** The game can't
  use more.
- A gang member or gang sign you chose from a mod that isn't installed any more
  no longer crashes the game when it saves. The slot goes back to random Saints,
  the sign to the first one.
- The plus in the menus also marks taunts and compliments that mods add,
  and gang styles, members, signs and vehicles in the gang customization. DLC
  gang styles get the DLC symbol there.
- Unlockables of the DLC tables can be on a respect level. Before, the game
  dropped them, because it reads the levels before the DLC.
- The log says when a weapon in `spawn_info_ranks.xtbl` is left out: the name
  isn't in the base `weapons.xtbl`, or the character has no animations for it.
- Existing saves get the car names the next time you save. Do that before you
  change your car mods.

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
