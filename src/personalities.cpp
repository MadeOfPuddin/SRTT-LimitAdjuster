// personalities.cpp -- AI personalities (ai_personalities.xtbl <Personality>), [Characters] Personalities (2026-10-20)
//
// Static 20 x 0x20 at 0x047BFAD0, BYTE count 0x047BFAC8. FUN_005067D0 stops at "cmp byte [count], 0x14" (imm8 at
// 0x00506826); vanilla has 17. The index is a BYTE everywhere (character +0x314,
// definitions +0x2C / +0x38, spawn ranks, ...); the accessors FUN_00506650 / 00506B40 / 00506BB0 / 00506BF0 return
// record 0 for an index >= count. The by-name finder FUN_00506B70 returns 0x14 for "not found" and seven callers
// compare against the constant byte 0x0111ABA9 (= 0x14): with more than 20 records 20 is a real index, so both
// become 0xFF (never a valid index, count <= 255). No other code indexes per-personality arrays (scan of every
// +0x314 load, 2026-10-20). Moved: 12 operands (the static initialiser 0x00FF0336 is left alone: CEG range; it
// fills the old table, whose 20 records are copied here). Table allocated for PE_MAX, [Auto] "ai personalities"
// (loader: <Personality> count) raises the bound while none is loaded. All sites CEG-clear (windows.txt).

#include "common.h"

static const DWORD PE_TABLE = 0x047BFAD0, PE_SIZE = 0x20, PE_OLD = 20, PE_MAX = 255;
static const DWORD PE_COUNT = 0x047BFAC8, PE_CAP = 0x00506826, PE_NOTFOUND = 0x00506BA9, PE_INVALID = 0x0111ABA9;
static const Op PE_OPS[] = {
    {0x0050665D, PE_TABLE}, {0x00506669, PE_TABLE}, {0x00506812, PE_TABLE + 6}, {0x00506B53, PE_TABLE},
    {0x00506B5F, PE_TABLE}, {0x00506B9C, PE_TABLE}, {0x00506BC3, PE_TABLE}, {0x00506BD9, PE_TABLE},
    {0x00506C03, PE_TABLE}, {0x00506C1A, PE_TABLE},
};
static BYTE* g_PeTable;
static DWORD g_PeCap;

static bool PeUsage(DWORD& used, DWORD& cap) { used = Read8(PE_COUNT); cap = g_PeCap ? g_PeCap : PE_OLD; return used != 0; }
static DWORD PeCap() { return g_PeCap; }
static DWORD PeGrow(DWORD want)
{
    if (want <= g_PeCap || Read8(PE_COUNT)) return g_PeCap;
    g_PeCap = want > PE_MAX ? PE_MAX : want;
    Write8(PE_CAP, (BYTE)g_PeCap);
    return g_PeCap;
}

void InstallPersonalities()
{
    AddUsage("ai personalities", PeUsage);
    DWORD n = (DWORD)IniInt("Characters", "Personalities", 64);
    if (n > PE_MAX) n = PE_MAX;
    if (n <= PE_OLD)
    {
        Log("  ai personalities: vanilla %u", PE_OLD);
        return;
    }
    if (!CheckOps("ai personalities", PE_OPS, COUNT(PE_OPS)) || Read8(PE_CAP) != PE_OLD || Read8(PE_NOTFOUND) != PE_OLD
        || Read8(PE_INVALID) != PE_OLD || Read8(PE_NOTFOUND - 1) != 0xB0)
    {
        Log("  ai personalities: unexpected code -- left at %u", PE_OLD);
        return;
    }
    if (Read8(PE_COUNT))
    {
        Log("  ai personalities: already loaded (%u) -- left at %u", Read8(PE_COUNT), PE_OLD);
        return;
    }
    g_PeTable = TableAlloc(PE_MAX * PE_SIZE, PE_SIZE);
    if (!g_PeTable)
    {
        Log("  ai personalities: could not allocate the table -- left at %u", PE_OLD);
        return;
    }
    memcpy(g_PeTable, (void*)PE_TABLE, PE_OLD * PE_SIZE);
    for (DWORD i = PE_OLD; i < PE_MAX; i++) *(DWORD*)(g_PeTable + i * PE_SIZE) = *(DWORD*)PE_TABLE;
    MoveOps(PE_OPS, COUNT(PE_OPS), PE_TABLE, (DWORD)g_PeTable);
    Write8(PE_NOTFOUND, 0xFF);
    Write8(PE_INVALID, 0xFF);
    g_PeCap = n;
    Write8(PE_CAP, (BYTE)n);
    AddAuto("ai personalities", PeGrow, PeCap, PE_MAX);
    Log("  ai personalities: %u -> %u (table at 0x%08X, %u operands; not-found index 0x14 -> 0xFF)", PE_OLD, n,
        (DWORD)g_PeTable, (unsigned)COUNT(PE_OPS));
}
