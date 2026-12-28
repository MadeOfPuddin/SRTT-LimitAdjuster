// ranks.cpp -- spawn ranks (spawn_info_ranks.xtbl <Rank>), [Characters] SpawnRanks (2026-10-15)
//
// Static 55 x 0x698 at 0x05EB1A20 (0x18 header + 8 x 0xD0 per-team elements; the static initialiser 0x0100FA00 runs
// the element ctor FUN_00BE86F0, which only zeroes +0xCC / +0xCD -> zeroed memory is a constructed table), count
// 0x05EB1998. FUN_00BE8FD0 clears 0x16AA8 (= 55 ranks) and appends every <Rank> with NO cap: the game's own
// spawn_info_ranks.xtbl (patch_compressed) already has 55, so a 56th was written over 0x05EC84C8 = the game's TLS
// index -> TlsGetValue failed -> AV 0x0079EC1D on the next save load (seen with one added rank).
// A parallel per-rank x team byte table [55][8] at 0x05EB07D0 (rotation counters, FUN_00BE94xx) moves too.
// Both go to buffers allocated for SR_MAX; 9 rank operands (+ the static-init one 0x0100FA08, left alone: CEG; it
// builds the old, now unused table), the clear size, 2 counter operands. The loader still appends uncapped, so the
// capacity is kept generous and [Auto] "spawn ranks" (loader: <Rank> count) grows it while no rank is loaded.
// All sites CEG-clear (ceg_audit\windows.txt, 2026-10-15).

//
// Weapons of a rank (<weapon_loadout_elm>: melee, firearm, thrown): the parser takes any weapon of the base table, also
// added ones, and drops a name it doesn't find without a word (the DLC tables load later). When a character spawns,
// FUN_009D2A90 leaves out a weapon the character has no animation for (FUN_009B9A60). Both are written to the log.

#include "common.h"
#include <set>
#include <string>

static const DWORD SR_TABLE = 0x05EB1A20, SR_SIZE = 0x698, SR_OLD = 55, SR_MAX = 1024;
static const DWORD SR_COUNT = 0x05EB1998, SR_CLEAR = 0x00BE8FDB, SR_ROT = 0x05EB07D0;
static const Op SR_OPS[] = {
    {0x00BE89C2, SR_TABLE}, {0x00BE89E8, SR_TABLE}, {0x00BE89F9, SR_TABLE}, {0x00BE8A8F, SR_TABLE}, {0x00BE8FE2, SR_TABLE},
    {0x00BE906B, SR_TABLE}, {0x00BE9089, SR_TABLE}, {0x00BE90A5, SR_TABLE}, {0x00BE94E7, SR_TABLE},
};
static const Op SR_ROT_OPS[] = {{0x00BE9500, SR_ROT}, {0x00BE9513, SR_ROT}};
static BYTE* g_SrTable;
static BYTE* g_SrRot;
static DWORD g_SrCap;

static bool SrUsage(DWORD& used, DWORD& cap) { used = Read32(SR_COUNT); cap = g_SrCap ? g_SrCap : SR_OLD; return used != 0; }
static DWORD SrCap() { return g_SrCap; }
static DWORD SrGrow(DWORD want)
{
    if (want <= g_SrCap || Read32(SR_COUNT)) return g_SrCap;
    g_SrCap = want > SR_MAX ? SR_MAX : want;
    Write32(SR_CLEAR, g_SrCap * SR_SIZE);
    return g_SrCap;
}

static const DWORD CALL_FIND_WEAPON[] = {0x00BE9290, 0x00BE92BE, 0x00BE92EC}, FN_FIND_WEAPON = 0x00B800B0;
static const DWORD CALL_CAN_USE = 0x009D2BC5, FN_CAN_USE = 0x009B9A60;

static bool FirstTime(const std::string& what)
{
    static std::set<std::string> seen;
    return seen.insert(what).second;
}

static void* __cdecl FindWeapon(const char* name)
{
    void* weapon = ((void*(__cdecl*)(const char*))FN_FIND_WEAPON)(name);
    if (!weapon && name && *name && FirstTime(name))
        Log("spawn ranks: weapon \"%s\" isn't in the base weapons.xtbl -- left out", name);
    return weapon;
}

static bool __cdecl CanUse(BYTE* character, const char** weapon)
{
    bool ok = ((bool(__cdecl*)(BYTE*, const char**))FN_CAN_USE)(character, weapon);
    if (ok) return true;
    DWORD info = *(DWORD*)(character + 0xF0);
    const char* rank = info ? **(const char***)(info + 0x28) : "?";
    if (FirstTime(std::string(rank) + "/" + *weapon))
        Log("spawn ranks: %s can't use %s: the character has no animations for this kind of weapon", rank, *weapon);
    return false;
}

static void InstallRankLog()
{
    bool ok = CallTarget(CALL_CAN_USE) == FN_CAN_USE;
    for (DWORD at : CALL_FIND_WEAPON) ok = ok && CallTarget(at) == FN_FIND_WEAPON;
    if (!ok) { Log("  spawn ranks: unexpected code -- weapons that are left out aren't logged"); return; }
    for (DWORD at : CALL_FIND_WEAPON) Write32(at + 1, (DWORD)FindWeapon - (at + 5));
    Write32(CALL_CAN_USE + 1, (DWORD)CanUse - (CALL_CAN_USE + 5));
}

void InstallRanks()
{
    InstallRankLog();
    AddUsage("spawn ranks", SrUsage);
    DWORD n = (DWORD)IniInt("Characters", "SpawnRanks", 256);
    if (n > SR_MAX) n = SR_MAX;
    if (n <= SR_OLD)
    {
        Log("  spawn ranks: vanilla %u (no bound: a %uth rank overwrites the game's TLS index)", SR_OLD, SR_OLD + 1);
        return;
    }
    if (!CheckOps("spawn ranks", SR_OPS, COUNT(SR_OPS)) || !CheckOps("spawn rank counters", SR_ROT_OPS, COUNT(SR_ROT_OPS))
        || Read32(SR_CLEAR) != SR_OLD * SR_SIZE)
    {
        Log("  spawn ranks: unexpected code -- left at %u", SR_OLD);
        return;
    }
    if (Read32(SR_COUNT))
    {
        Log("  spawn ranks: already loaded (%u) -- left at %u", Read32(SR_COUNT), SR_OLD);
        return;
    }
    g_SrTable = TableAlloc(SR_MAX * SR_SIZE, SR_SIZE);
    g_SrRot = TableAlloc(SR_MAX * 8, 8);
    if (!g_SrTable || !g_SrRot)
    {
        if (g_SrTable) TableFree(g_SrTable);
        if (g_SrRot) TableFree(g_SrRot);
        g_SrTable = g_SrRot = nullptr;
        Log("  spawn ranks: could not allocate the table -- left at %u", SR_OLD);
        return;
    }
    MoveOps(SR_OPS, COUNT(SR_OPS), SR_TABLE, (DWORD)g_SrTable);
    MoveOps(SR_ROT_OPS, COUNT(SR_ROT_OPS), SR_ROT, (DWORD)g_SrRot);
    g_SrCap = n;
    Write32(SR_CLEAR, n * SR_SIZE);
    AddAuto("spawn ranks", SrGrow, SrCap, SR_MAX);
    Log("  spawn ranks: %u -> %u (table at 0x%08X, rotation counters at 0x%08X; %u + %u operands)", SR_OLD, n,
        (DWORD)g_SrTable, (DWORD)g_SrRot, (unsigned)COUNT(SR_OPS), (unsigned)COUNT(SR_ROT_OPS));
}
