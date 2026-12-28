// content_levels.cpp -- level rewards added by mods, for saves that are past the level
//
// Saints Row: The Third (SaintsRowTheThird_DX11.exe, no-ASLR retail build).
// respect_levels.xtbl lists the unlockables of each respect level. The game hands them out in one place only: FUN_009DADC0
// (respect earned) calls FUN_0060DC80(level) at the moment a level is reached. A save keeps three bits per unlockable, by
// name hash; loading first clears every entry (FUN_0071E9A0) and then sets the bits of the hashes the save has
// (FUN_0071EAE0). So an unlockable that a mod adds to a level the save is past is neither available nor bought, and stays
// locked for good, also after saving again.
//
// Here every load ends with the levels the player has reached: what is still locked goes through FUN_0071BAA0, the
// function the level-up uses. With a price it can be bought, without one it is given; the level-up's sound and message are
// in FUN_0060DC80 and stay out. What is available or bought already isn't touched, so a save without additions loads as
// before, and neither does DLC content the player doesn't own.
//
// The level is stored from 0 (0 = "1" on the screen) and is also the record number. A level-up to N hands out record N, so
// record 0 is never handed out and is left out here as well.
//
// Hook: the load handler of the last save section (data pointer, section table 0x0118F268: 20 bytes each, save, load,
// co-op client save, load, version; driver FUN_00B97B60). By then the respect and both unlock sections are loaded. A co-op
// client loads its own respect and unlocks through the same handlers. The handlers' second argument is 0 when a mission
// restarts from a checkpoint: that puts back a state from this session, nothing to catch up on. A new game loads nothing.
//
// respect_levels.xtbl is read right after the base unlockables, seconds before the DLC tables, and the parser drops every
// name it doesn't find (FUN_0071BA40). So unlockables of the DLC tables could never be on a level. The names are kept, and
// after every DLC load / unload the lists are written again with what is in the table then.
//
// Level record, 0x64 bytes, from 0x048B78D8: +8 hashes, +0xC room for (20), +0x10 their number. Unlockable, 0x100 bytes: +0 name hash, +0xE0
// unlocked, +0xE1 available, +0xF0 price, +0xF8 is DLC, +0xFC owner byte, +0xFD unlocked but not owned (taken away while loading).

#include "content.h"
#include <map>

static const DWORD SECTION_LAST = 0x0118F4D8, FN_LAST = 0x00B95CB0;     // load handler of section 31
static const DWORD LEVELS = 0x048B78D8, LEVEL_COUNT = 0x048B78C0, LEVEL_SIZE = 0x64;
static const DWORD PLAYER = 0x05A3637C, PLAYER_LEVEL = 0x1ED8;
static const DWORD OP_TABLE = 0x0071A4F2, UNLOCK_COUNT = 0x04929C9C, UNLOCK_SIZE = 0x100;
static const DWORD OP_QUEUE = 0x0071BB59, QUEUE_COUNT = 0x04929690;     // what is given, one entry per frame
static const DWORD CALL_FIND = 0x0060DEC6, FN_FIND = 0x0071BA40;        // respect_levels.xtbl: name -> hash
static const DWORD NO_HASH = 0x05ED21E4;

typedef void (__cdecl* LoadFn)(BYTE*, DWORD);
typedef void (__cdecl* UnlockFn)(const DWORD*, DWORD, DWORD);
typedef bool (__cdecl* OwnedFn)(BYTE);
static const UnlockFn Unlock = (UnlockFn)0x0071BAA0;
static const OwnedFn Owned = (OwnedFn)0x004821F0;

static std::map<DWORD, std::string> g_Names;                // for the log: the table keeps only hashes
static std::map<DWORD, std::vector<std::string>> g_LevelNames;  // record number -> all names, in the table's order

static void __cdecl FindHook(DWORD* hash, const char* name)
{
    ((void (__cdecl*)(DWORD*, const char*))FN_FIND)(hash, name);
    if (!name) return;
    if (*hash != Read32(NO_HASH)) g_Names[*hash] = name;
    DWORD level = Read32(LEVEL_COUNT);                      // counted up after the level
    if (!g_LevelNames.empty() && level < g_LevelNames.rbegin()->first) g_LevelNames.clear();    // the table is read again
    g_LevelNames[level].push_back(name);
}

void RefillLevels(bool log)
{
    std::string missing;
    for (auto& level : g_LevelNames)
    {
        DWORD rec = LEVELS + level.first * LEVEL_SIZE, n = 0, room = Read32(rec + 0xC);
        DWORD* hashes = (DWORD*)Read32(rec + 8);
        for (const std::string& name : level.second)
        {
            DWORD hash;
            ((void (__cdecl*)(DWORD*, const char*))FN_FIND)(&hash, name.c_str());
            if (hash == Read32(NO_HASH)) { missing += (missing.empty() ? "" : ", ") + name; continue; }
            g_Names[hash] = name;
            if (n < room) hashes[n++] = hash;
            else Log("level rewards: WARNING no room for %s on level %u (%u at most)", name.c_str(), level.first + 1, room);
        }
        *(DWORD*)(rec + 0x10) = n;
    }
    if (log && !missing.empty()) Log("level rewards: left out, not in any loaded table or the DLC isn't owned: %s", missing.c_str());
}

static BYTE* FindUnlockable(DWORD hash)
{
    BYTE* e = (BYTE*)Read32(OP_TABLE);
    for (DWORD n = Read32(UNLOCK_COUNT); n; n--, e += UNLOCK_SIZE)
        if (*(DWORD*)e == hash) return e;
    return nullptr;
}

static void CatchUp()
{
    DWORD player = Read32(PLAYER);
    if (!player) return;
    int level = *(int*)(player + PLAYER_LEVEL), count = (int)Read32(LEVEL_COUNT);
    DWORD queued = Read32(QUEUE_COUNT);
    std::string buy, given;
    int notOwned = 0;
    for (int i = 1; i <= level && i < count; i++)
    {
        DWORD rec = LEVELS + i * LEVEL_SIZE;
        const DWORD* hashes = (const DWORD*)Read32(rec + 8);
        for (int k = 0, n = (int)Read32(rec + 0x10); k < n; k++)
        {
            BYTE* e = FindUnlockable(hashes[k]);
            if (!e || e[0xE0] || e[0xE1] || e[0xFD]) continue;
            if (*(DWORD*)(e + 0xF8) == 1 && !Owned(e[0xFC])) { notOwned++; continue; }
            Unlock(&hashes[k], 0, 0);
            auto name = g_Names.find(hashes[k]);
            char text[160];
            if (name != g_Names.end()) _snprintf(text, sizeof text, "%s (level %d)", name->second.c_str(), i + 1);
            else _snprintf(text, sizeof text, "0x%08X (level %d)", hashes[k], i + 1);
            text[sizeof text - 1] = 0;
            std::string& list = *(DWORD*)(e + 0xF0) ? buy : given;
            list += (list.empty() ? "" : ", ") + std::string(text);
        }
    }
    // The game takes the first entry of the queue and moves the last one into its place. Several steps of one upgrade can
    // be waiting here, and the one given last counts, so the rest is turned around: first, last, ..., second = by level.
    DWORD* q = (DWORD*)Read32(OP_QUEUE);
    DWORD end = Read32(QUEUE_COUNT);
    for (DWORD a = queued ? queued : 1, b = end; a + 1 < b; a++, b--)
    {
        DWORD x = q[a];
        q[a] = q[b - 1];
        q[b - 1] = x;
    }
    if (!buy.empty()) Log("level rewards: the save is at level %d, new since then and now on sale: %s", level + 1, buy.c_str());
    if (!given.empty()) Log("level rewards: the save is at level %d, new since then and now given: %s", level + 1, given.c_str());
    if (notOwned) Log("level rewards: %d of DLC that isn't owned left locked", notOwned);
}

static void SafeCatchUp()
{
    __try { CatchUp(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { Log("level rewards: EXCEPTION 0x%08X", GetExceptionCode()); }
    __try { ActivityCatchUp(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { Log("activity rewards: EXCEPTION 0x%08X", GetExceptionCode()); }
}

static void __cdecl LoadLast(BYTE* save, DWORD full)
{
    ((LoadFn)FN_LAST)(save, full);
    if ((BYTE)full) SafeCatchUp();
}

void InstallLevelRewards()
{
    static const BYTE QUEUE_STORE[] = {0x89, 0x34, 0x85};               // mov [eax*4 + queue], esi
    if (Read32(SECTION_LAST) != FN_LAST || !Matches(OP_QUEUE - 3, QUEUE_STORE, sizeof QUEUE_STORE))
    {
        Log("  level rewards: unexpected code (another mod?) -- NOT patched, rewards added to levels a save is past stay locked");
        return;
    }
    if (CallTarget(CALL_FIND) == FN_FIND) Write32(CALL_FIND + 1, (DWORD)FindHook - (CALL_FIND + 5));
    Write32(SECTION_LAST, (DWORD)LoadLast);
    Log("  level rewards: what mods add to a respect level also reaches saves that are past it");
}
