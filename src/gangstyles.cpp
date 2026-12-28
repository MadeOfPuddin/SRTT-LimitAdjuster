// gangstyles.cpp -- gang styles (character_customization_categories.xtbl + dlc2_char_cust_cats.xtbl)
//
// The styles of the gang menu (Bikers, Mascots, ...): 0xC bytes each at 0x05EAE590 (+0 name hash, +4 text hash, +8 pack, +9 flags),
// static room for 20, 18 used with the DLC. FUN_00BE8350 stops at the 21st: every later one is lost without a message, the
// DLC's first, because the base table loads before them. The next object starts right behind the table, so it moves to our
// buffer. The count is compared with a signed imm8: 127 at most.
// Name map 0x05EB05C8 (20 entries: hash -> style; template methods shared with other maps): three finds, one insert, one
// remove and four value accesses. They go to our own map; the game's object stays unused.
// A save holds name hashes, so its format doesn't change. The static initialiser 0x0100F8E0 (name hashes of the old table) is
// left alone (Steam CEG).

#include "common.h"

static const DWORD OLD_BASE = 0x05EAE590, OLD = 20, MAX_STYLES = 127, STYLE_SIZE = 0xC;
static const DWORD COUNT_AT = 0x05EA4110, CAP_AT = 0x00BE83E6;       // cmp dword [count], 14h
static const BYTE BYTES_CAP[] = {0x83, 0x3D, 0x10, 0x41, 0xEA, 0x05, 0x14};
static const Op TABLE_OPS[] = {
    {0x0080FA06, 0x05EAE590}, {0x00838C3F, 0x05EAE599}, {0x00838DEC, 0x05EAE599}, {0x00838E6F, 0x05EAE590}, {0x00838F0D, 0x05EAE590},
    {0x00838F48, 0x05EAE590}, {0x00838F85, 0x05EAE590}, {0x00838FC2, 0x05EAE590}, {0x00BE6A4D, 0x05EAE590}, {0x00BE6A65, 0x05EAE590},
    {0x00BE6B23, 0x05EAE590}, {0x00BE6B3B, 0x05EAE590}, {0x00BE6BCB, 0x05EAE598}, {0x00BE7209, 0x05EAE584}, {0x00BE7210, 0x05EAE584},
    {0x00BE72FA, 0x05EAE598}, {0x00BE77E6, 0x05EAE590}, {0x00BE8417, 0x05EAE590},
};
static const DWORD OLD_VALUES = 0x05EB06C0;
static const Op VALUE_OPS[] = {{0x00BE74E9, OLD_VALUES}, {0x00BE753C, OLD_VALUES}, {0x00BE8443, OLD_VALUES}, {0x00BE8461, OLD_VALUES}};
static const DWORD FN_FIND = 0x00BE6700, FN_INSERT = 0x00BE7460, FN_REMOVE = 0x00BE6610;
static const DWORD FIND_CALLS[] = {0x00BE74DC, 0x00BE752F, 0x00BE8436}, INSERT_CALL = 0x00BE8454, REMOVE_CALL = 0x00BE721A;

static BYTE* g_Styles;
static DWORD g_Keys[MAX_STYLES], g_Values[MAX_STYLES];      // the game accesses values[slot] itself
static bool g_Used[MAX_STYLES];

// thiscall(map; key, bucket) -> slot / -1, RET 8
static int __fastcall Find(void*, void*, DWORD key, DWORD)
{
    for (int i = 0; i < (int)MAX_STYLES; i++) if (g_Used[i] && g_Keys[i] == key) return i;
    return -1;
}

// thiscall(map; key) -> the new slot, -1 = full or already there, RET 4
static int __fastcall Insert(void*, void*, DWORD key)
{
    if (Find(nullptr, nullptr, key, 0) >= 0) return -1;
    for (int i = 0; i < (int)MAX_STYLES; i++)
        if (!g_Used[i])
        {
            g_Used[i] = true;
            g_Keys[i] = key;
            g_Values[i] = 0;
            return i;
        }
    return -1;
}

// thiscall(map; key), RET 4
static void __fastcall Remove(void*, void*, DWORD key)
{
    int i = Find(nullptr, nullptr, key, 0);
    if (i >= 0) g_Used[i] = false, g_Values[i] = 0;
}

static bool StyleUsage(DWORD& used, DWORD& cap) { used = Read32(COUNT_AT); cap = MAX_STYLES; return used != 0; }

void InstallGangStyles()
{
    if (!CheckOps("gang styles", TABLE_OPS, COUNT(TABLE_OPS)) || !CheckOps("gang styles", VALUE_OPS, COUNT(VALUE_OPS))) return;
    bool ok = Matches(CAP_AT - 6, BYTES_CAP, sizeof BYTES_CAP) && CallTarget(INSERT_CALL) == FN_INSERT && CallTarget(REMOVE_CALL) == FN_REMOVE;
    for (DWORD at : FIND_CALLS) ok = ok && CallTarget(at) == FN_FIND;
    if (!ok)
    {
        Log("  gang styles: unexpected code, NOT raised");
        return;
    }
    g_Styles = TableAlloc(MAX_STYLES * STYLE_SIZE, STYLE_SIZE);
    if (!g_Styles)
    {
        Log("  gang styles: allocation failed, NOT raised");
        return;
    }
    MoveOps(TABLE_OPS, COUNT(TABLE_OPS), OLD_BASE, (DWORD)g_Styles);
    MoveOps(VALUE_OPS, COUNT(VALUE_OPS), OLD_VALUES, (DWORD)g_Values);
    for (DWORD at : FIND_CALLS) Write32(at + 1, (DWORD)Find - (at + 5));
    Write32(INSERT_CALL + 1, (DWORD)Insert - (INSERT_CALL + 5));
    Write32(REMOVE_CALL + 1, (DWORD)Remove - (REMOVE_CALL + 5));
    Write8(CAP_AT, (BYTE)MAX_STYLES);
    AddUsage("gang styles", StyleUsage);
    Log("  gang styles: %u -> %u, table at 0x%08X", OLD, MAX_STYLES, (DWORD)g_Styles);
}
