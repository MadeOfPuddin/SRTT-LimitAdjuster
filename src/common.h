// common.h -- shared helpers of LimitAdjuster (see srtt_limit_adjuster.cpp)
#pragma once
#include <windows.h>
#include <cstddef>

extern char g_IniPath[MAX_PATH];

void Log(const char* fmt, ...);
int IniInt(const char* section, const char* key, int def);

inline DWORD Read32(DWORD addr) { return *(DWORD*)addr; }
inline BYTE Read8(DWORD addr) { return *(BYTE*)addr; }
void WriteCode(DWORD addr, const void* data, size_t n);
inline void Write32(DWORD addr, DWORD v) { WriteCode(addr, &v, 4); }
inline void Write8(DWORD addr, BYTE v) { WriteCode(addr, &v, 1); }
inline bool Matches(DWORD addr, const void* b, size_t n) { return memcmp((void*)addr, b, n) == 0; }
bool Readable(DWORD addr, DWORD n);

// moved, indexed tables: >= 2 zeroed records in front of the base (a failed lookup reading record -1 stays harmless);
// commit = false reserves only (commit later with VirtualAlloc(base.., MEM_COMMIT)). Free with TableFree(base).
BYTE* TableAlloc(DWORD bytes, DWORD recordSize, bool commit = true);
void TableFree(void* base);

// a code operand that addresses a table (vanilla value); moved by (new base - old base)
struct Op { DWORD at, value; };
bool CheckOps(const char* what, const Op* ops, size_t n);   // every op holds its vanilla value
void MoveOps(const Op* ops, size_t n, DWORD oldBase, DWORD newBase);
#define COUNT(a) (sizeof(a) / sizeof(*(a)))

// Usage report: each limit registers a reader; the poller logs "used / capacity" when it changes.
// read() returns false while the structure doesn't exist yet. bytes = log in bytes, change step 1 KB.
// When to warn: from 90%; only when full (filled once with something of known size, so nearly full is fine); never (the
// game replaces the oldest entry when it is full).
enum UsageWarn { WARN_90, WARN_FULL, WARN_NEVER };
typedef bool (*UsageFn)(DWORD& used, DWORD& capacity);
void AddUsage(const char* name, UsageFn read, bool bytes = false, UsageWarn warn = WARN_90);

// Auto-sizing ([Auto], 2026-10-11): PackfileLoader counts what the installed content needs
// (base + DLC + mods, after its merge, still before any game code runs) and calls the export
// SrttLimits_Need(name, count). Each growable limit registers here; grow(wanted) raises the
// capacity to at least `wanted` (the table address never changes) and returns the capacity it
// has afterwards -- unchanged when the game already uses the table. The ini values stay the
// minimum; `max` is the engine / encoding ceiling. grow = nullptr: never raised, the count is only
// logged (the game reuses the entries).
typedef DWORD (*GrowFn)(DWORD wanted);
typedef DWORD (*CapFn)();
void AddAuto(const char* name, GrowFn grow, CapFn current, DWORD max);
extern "C" __declspec(dllexport) DWORD __cdecl SrttLimits_Need(const char* name, DWORD count);

void InstallDiag();             // diag.cpp: [Diag] ContainerFails, GameMessages

// limit groups (one file each), all run from DllMain
void InstallUnlocks();          // unlocks.cpp: unlockables, unlock save, main homies, phone list
void InstallItems();            // items.cpp: item preload memory, items_3d, items_inventory + writer fixes
void InstallAudio();            // audio.cpp: sound banks, radio cues, Mixtape tracks + names
void InstallVehicles();         // vehicles.cpp: vehicle table
void InstallSimLookups();       // sim_lookups.cpp: [Diag] SimLookups
void InstallCustomization();    // customization.cpp: containers pool, customization names, cloth sims
void InstallInterface();        // interface.cpp: interface bitmap images + their name pool
void InstallTexts();           // texts.cpp: memory of the string tables
void InstallStores();           // stores.cpp: store preview camera views (item_cust_cameras.xtbl)
void InstallCoop();            // coop.cpp: co-op world item replication (items_3d index bits)
void CoopItemCount(DWORD count);   // coop.cpp: [Auto] "items_3d" also sets the index width
void InstallSlots();           // slots.cpp: customization slot types 24 -> 32
void InstallCharacterSlots();  // vehicles.cpp: memory of one streamed character / close-up (after InstallSlots)
void InstallCharacters();      // characters.cpp: character table + name map + names pool, definitions linker
void InstallGangStyles();      // gangstyles.cpp: gang styles 20 -> 127
void InstallCheats();
void InstallGarage();           // garage.cpp: DLC / added cars in the garage past the save's 20
void InstallAnimGroups();
void InstallPersonalities();   // personalities.cpp: ai_personalities 20 -> [Characters] Personalities
void InstallBehaviors();       // behaviors.cpp: ai_behavior.xtbl 44 / 140 -> 126 / 2048
void InstallRanks();           // ranks.cpp: spawn_info_ranks 55 -> [Characters] SpawnRanks (no bound in the game)
void InstallAnimProps();       // animprops.cpp: animation properties records + name hash 6500 -> [Anim] AnimProperties
void InstallEffects();         // effects.cpp: explosion / effect / vfx tables      // animgroups.cpp: anim groups past the compiled-in 34 + parent link guard          // cheats.cpp: cheat table, unlocked / pending lists, save cap

// customization.cpp: string pools (vtable 0x011223EC; +0x38 buffer, +0x3C size, +0x44 used)
bool PoolUsage(DWORD obj, DWORD& used, DWORD& cap);
// replaces one pool's buffer with `size` bytes (at its static initialiser or, if that already ran
// and the pool is empty, at once)
bool RedirectStringPool(const char* what, DWORD obj, DWORD oldBuf, DWORD oldSize, DWORD size);
// [Auto] for a redirected string pool: a bigger buffer while no string is in it (2026-12-22). `max` in bytes.
DWORD StringPoolSize(DWORD obj);
DWORD StringPoolGrow(DWORD obj, DWORD want);
template <DWORD OBJ> DWORD StringPoolSizeT() { return StringPoolSize(OBJ); }
template <DWORD OBJ> DWORD StringPoolGrowT(DWORD want) { return StringPoolGrow(OBJ, want); }
template <DWORD OBJ> void AddAutoStringPool(const char* name, DWORD max)
{
    if (StringPoolSize(OBJ)) AddAuto(name, StringPoolGrowT<OBJ>, StringPoolSizeT<OBJ>, max);
}

// E9 jmp from `at` to `to`, the rest of `len` bytes NOPed
void WriteJmp(DWORD at, const void* to, size_t len);
// E8 call target of the call at `at` (0 if not a call)
DWORD CallTarget(DWORD at);

// cloth sim registry of customization.cpp, for content_sims.cpp and other plugins; capacity 0 = off
extern "C" __declspec(dllexport) int __cdecl SrttLimits_SimFind(const char* key);
extern "C" __declspec(dllexport) DWORD __cdecl SrttLimits_SimData(int index);
extern "C" __declspec(dllexport) DWORD __cdecl SrttLimits_SimCount();
extern "C" __declspec(dllexport) DWORD __cdecl SrttLimits_SimCapacity();
