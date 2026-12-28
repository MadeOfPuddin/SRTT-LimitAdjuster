// content.h -- [Content]: what the game needs to use content that mods add (cars, weapons, effects, animation groups...).
// The Packfile Loader only loads and merges files. What has to be read
// from the mods' files comes from the loader before the game starts, through the exports in content.cpp.
#pragma once
#include "common.h"
#include <string>
#include <vector>

void InstallNewVehicles();        // content_vehicles.cpp
void InstallNewWeapons();         // content_weapons.cpp
void InstallAddedEffects();       // content_effects.cpp: AddedEffects
void InstallAnimGroupContent();   // content_animgroups.cpp
void InstallChassisCrush();       // content_crush.cpp
void InstallClothingStores();     // content_stores.cpp
void InstallLevelRewards();       // content_levels.cpp
void NeverAutoUnlock(DWORD hash, const std::string& name);    // content_autounlock.cpp, called by content_stores.cpp
void ShowUnownedUnlocks();
void ApplyAutoUnlocks(bool log);
void RefillLevels(bool log);      // content_levels.cpp, after every DLC load / unload
void InstallActivityRewards();    // content_activities.cpp
void ActivityCatchUp();           // ... when a save is loaded, called by content_levels.cpp
void InstallGangCars();           // content_gangcars.cpp
struct GangCars { DWORD car[3]; };   // name hashes of the chosen gang vehicles, 0 = found by number
GangCars GangCarsOf(const BYTE* save);
void GangCarsLoaded(const GangCars& saved, bool client);
void InstallGangFixes();          // content_gangfix.cpp: ChosenGangVehicles, ChosenGangSign
void InstallDamageTypes();        // content_resist.cpp: ammo flags and names in <Damage_Resist>
void InstallAddedIcons();         // content_icons.cpp: ContentSymbols, AddedItemIcons, DlcIcons

void SetCrushers(const std::vector<std::string>& names);
void SetAddedNames(const char* list, const std::vector<std::string>& names);
