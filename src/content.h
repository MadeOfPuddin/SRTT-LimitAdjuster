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
void InstallAddedIcons();         // content_icons.cpp: ContentSymbols, AddedItemIcons, DlcIcons

void SetCrushers(const std::vector<std::string>& names);
void SetAddedNames(const char* list, const std::vector<std::string>& names);
