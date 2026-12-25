// characters.cpp -- character.xtbl table, its name map and names pool, the definitions linker
// (2026-10-12, [Characters])
//
// CHARACTERS: FUN_00BE8240 loads character.xtbl (+ dlc1..3_character.xtbl appended by the DLC
//   frameworks); FUN_00BE7C80 adds one entry and stops at "cmp [0x05EA4108], 0x1D4" (468, imm32
//   at 0x00BE7C9A). Records 0x54 at 0x05EA4120 (static room for 500, +4 = name hash, set to the
//   no-hash value *0x05ED21E4 by the static initialiser 0x0100F840 -- not patched, CEG), count
//   0x05EA4108, base-game count 0x05EA410C. 10 operands reach the table (base, +4, +8, +0x24 and
//   base - 0x54 in the DLC unload FUN_00BE7170); index <-> record only through FUN_00BE64D0 /
//   FUN_00BE77A0 (bounded by the live count, one UI caller each; no co-op / save index).
//   Moved to a buffer for CH_MAX, the cap set to [Characters] Characters.
// NAME MAP: hash -> record map object 0x05EAE680 (500 entries: buckets +8, next +0x7D8, keys
//   +0xFA8, values +0x1778; template methods shared with other maps). Used only by 5 finds
//   (FUN_00BE66A0 thiscall(key, bucket) -> slot / -1), one insert (FUN_00BE7B30(key, &value)),
//   one remove (FUN_00BE6530(key), DLC unload) and 5 value reads [slot*4 + 0x05EAFDF8]. Those calls
//   go to our own map (any size), the value reads to our values array. The game's object stays
//   (static constructor / destructor), unused.
// NAMES POOL: string pool "char_preset_sp" 0x05EAE530 (10 KB at 0x05EA1908, static initialiser
//   0x0100F860; vanilla ~7.8 KB of names) -> [Characters] CharacterNamesKB via RedirectStringPool.
// DEBUG MENU "Select a human to drop" (FUN_00BE75E0): copies every name into a 500-entry stack array
//   -> both count loads clamped to 500.
// DEFINITIONS: FUN_00BE8240 links each new character to its definition with a per-definition
//   counter array on the stack (0x640 bytes = 400 definitions, index = (def - *0x05E9FB78) / 0xEC);
//   definition 400+ would write past it. Its memset call (0x00BE82AC) and the indexed lea
//   (0x00BE82EB) use our array of DEF_MAX counters instead. The definition array itself is
//   allocated by count.
// DEFINITION POOLS (character_definitions.xtbl + dlc1..3; parser FUN_00BE2D70), both nearly full with the DLC:
//   strings "char_info_sp" 0x05E9FB80 (20 KB at 0x05E9AB70, static initialiser 0x0100F780): names, models, morphs,
//     anim sets, heads and props, each stored once. When it is full FUN_00DB5500 returns null, and the parser hashes
//     the null name of the next definition: a crash while the game starts. -> DEFSTR_SIZE via RedirectStringPool.
//   data "char_info data pool" 0x05E9FBE0 (32 KB at 0x05E92B70, static initialiser 0x0100F800): heads and props of the
//     base game's table. A full pool returns null as well. Its buffer is swapped right before its first use, at the
//     call 0x00BE3D8A of the table's loader FUN_00BE3A30: the initialiser has run by then and the pool is empty.
//   Both are filled once and never emptied. A definition takes about 65 bytes of strings and 105 of data.

#include "common.h"
#include <mutex>
#include <unordered_map>
#include <vector>

static const DWORD CH_OLD_BASE = 0x05EA4120, CH_SIZE = 0x54, CH_OLD = 0x1D4, CH_MAX = 4096;
static const DWORD CH_COUNT = 0x05EA4108;
static const DWORD CH_CAP_AT = 0x00BE7C9A;            // imm32 of cmp dword [0x05EA4108], 0x1D4
static const DWORD NO_HASH = 0x05ED21E4;
static const Op CH_OPS[] = {
    {0x00BE64E7, 0x05EA4120}, {0x00BE689C, 0x05EA4144}, {0x00BE7186, 0x05EA40CC}, {0x00BE7265, 0x05EA4124},
    {0x00BE72A7, 0x05EA4120}, {0x00BE75F4, 0x05EA4120}, {0x00BE77FE, 0x05EA4120}, {0x00BE7919, 0x05EA4120},
    {0x00BE7CE8, 0x05EA4120}, {0x00BE82C3, 0x05EA4128},
};
static const DWORD MAP_VALUES = 0x05EAFDF8;
static const Op MAP_VALUE_OPS[] = {
    {0x00BE757C, MAP_VALUES}, {0x00BE75CF, MAP_VALUES}, {0x00BE767E, MAP_VALUES}, {0x00BE7911, MAP_VALUES},
    {0x00BE7D28, MAP_VALUES},
};
static const DWORD FN_MAP_FIND = 0x00BE66A0, FN_MAP_INSERT = 0x00BE7B30, FN_MAP_REMOVE = 0x00BE6530;
static const DWORD MAP_FIND_CALLS[] = { 0x00BE756F, 0x00BE75C2, 0x00BE7671, 0x00BE7905, 0x00BE7D1B };
static const DWORD MAP_INSERT_CALL = 0x00BE7D3D, MAP_REMOVE_CALL = 0x00BE7193;

static const DWORD NAMES_OBJ = 0x05EAE530, NAMES_BUF = 0x05EA1908, NAMES_OLD = 0x2800;

static const DWORD DROP_LOAD1 = 0x00BE75E0, DROP_LOAD2 = 0x00BE7618;   // 8B 15 08 41 EA 05: mov edx, [count]
static const BYTE BYTES_DROP_LOAD[] = {0x8B, 0x15, 0x08, 0x41, 0xEA, 0x05};
static const DWORD DROP_MAX = 500;

static const DWORD DEF_MEMSET_CALL = 0x00BE82AC, FN_MEMSET = 0x00EA67D0;
static const DWORD DEF_LEA = 0x00BE82EB;              // 8D 4C 84 10 8B 01: lea ecx,[esp+eax*4+0x10] / mov eax,[ecx]
static const BYTE BYTES_DEF_LEA[] = {0x8D, 0x4C, 0x84, 0x10, 0x8B, 0x01};
static const DWORD DEF_LEA_BACK = 0x00BE82F1;
static const BYTE BYTES_DEF_FRAME[] = {0x81, 0xEC, 0x40, 0x06, 0x00, 0x00};   // 0x00BE8240 sub esp, 0x640
static const DWORD DEF_MAX = 0x10000;

static const DWORD DEFSTR_OBJ = 0x05E9FB80, DEFSTR_BUF = 0x05E9AB70, DEFSTR_OLD = 0x5000, DEFSTR_SIZE = 0x80000;
static const DWORD DEFDATA_OBJ = 0x05E9FBE0, DEFDATA_BUF = 0x05E92B70, DEFDATA_OLD = 0x8000, DEFDATA_SIZE = 0x80000;
static const DWORD DEFDATA_LOAD_CALL = 0x00BE3D8A, FN_DEF_LOAD = 0x00BE3A30;
static const BYTE BYTES_DEFDATA_ECX[] = {0xB9, 0xE0, 0xFB, 0xE9, 0x05};       // 0x00BE3D85: mov ecx, 0x05E9FBE0

static BYTE* g_Chars;
static DWORD g_CharCap;
static bool g_Filled;

// ---- own name map ------------------------------------------------------------------
static DWORD* g_MapValues;                     // the game reads values[slot] directly
static std::unordered_map<DWORD, int> g_MapSlot;
static std::vector<int> g_MapFree;
static int g_MapNext;
static std::mutex g_MapLock;

static void FillHashes()
{
    if (g_Filled) return;
    g_Filled = true;
    DWORD h = Read32(NO_HASH), n = Read32(CH_COUNT);
    for (DWORD i = n; i < CH_MAX; i++)
        *(DWORD*)(g_Chars + i * CH_SIZE + 4) = h;
}

// thiscall(map; key, bucket) -> slot / -1, RET 8
static int __fastcall MapFind(void*, void*, DWORD key, DWORD)
{
    std::lock_guard<std::mutex> lk(g_MapLock);
    auto it = g_MapSlot.find(key);
    return it == g_MapSlot.end() ? -1 : it->second;
}

// thiscall(map; key, &value) -> bool, RET 8
static bool __fastcall MapInsert(void*, void*, DWORD key, const DWORD* value)
{
    FillHashes();
    std::lock_guard<std::mutex> lk(g_MapLock);
    int slot;
    auto it = g_MapSlot.find(key);
    if (it != g_MapSlot.end())
        slot = it->second;
    else if (!g_MapFree.empty())
    {
        slot = g_MapFree.back();
        g_MapFree.pop_back();
    }
    else if (g_MapNext < (int)CH_MAX)
        slot = g_MapNext++;
    else
        return false;
    g_MapSlot[key] = slot;
    g_MapValues[slot] = *value;
    return true;
}

// thiscall(map; key), RET 4
static void __fastcall MapRemove(void*, void*, DWORD key)
{
    std::lock_guard<std::mutex> lk(g_MapLock);
    auto it = g_MapSlot.find(key);
    if (it == g_MapSlot.end()) return;
    g_MapValues[it->second] = 0;
    g_MapFree.push_back(it->second);
    g_MapSlot.erase(it);
}

// ---- debug menu clamp + definitions counters ------------------------------------------
__declspec(naked) static void DropLoad1()
{
    __asm {
        mov edx, CH_COUNT
        mov edx, dword ptr [edx]
        cmp edx, DROP_MAX
        jle ok
        mov edx, DROP_MAX
    ok:
        push DROP_LOAD1 + 6
        ret
    }
}
__declspec(naked) static void DropLoad2()
{
    __asm {
        mov edx, CH_COUNT
        mov edx, dword ptr [edx]
        cmp edx, DROP_MAX
        jle ok
        mov edx, DROP_MAX
    ok:
        push DROP_LOAD2 + 6
        ret
    }
}

static DWORD* g_DefCounters;

static void* __cdecl DefMemset(void* dst, int, size_t)
{
    memset(g_DefCounters, 0, DEF_MAX * 4);
    return dst;
}

// eax = definition index; replaces lea ecx,[esp+eax*4+0x10] / mov eax,[ecx]
__declspec(naked) static void DefLea()
{
    __asm {
        cmp eax, DEF_MAX
        jb inside
        xor eax, eax                          // impossible index: share counter 0 (never written past the array)
    inside:
        mov ecx, g_DefCounters
        lea ecx, [ecx + eax * 4]
        mov eax, dword ptr [ecx]
        push DEF_LEA_BACK
        ret
    }
}

// ---- definition pools ------------------------------------------------------------------
static BYTE* g_DefData;

static void __cdecl SwapDefData()
{
    if (Read32(DEFDATA_OBJ + 0x38) == (DWORD)g_DefData) return;
    if (Read32(DEFDATA_OBJ + 0x38) != DEFDATA_BUF || Read32(DEFDATA_OBJ + 0x3C) != DEFDATA_OLD || Read32(DEFDATA_OBJ + 0x44))
    {
        Log("character definition data: unexpected buffer %08X / size %u / used %u -- NOT raised", Read32(DEFDATA_OBJ + 0x38),
            Read32(DEFDATA_OBJ + 0x3C), Read32(DEFDATA_OBJ + 0x44));
        return;
    }
    *(DWORD*)(DEFDATA_OBJ + 0x38) = (DWORD)g_DefData;
    *(DWORD*)(DEFDATA_OBJ + 0x3C) = DEFDATA_SIZE;
}

// in place of the call of FUN_00BE3A30 (ecx = pool, arguments on the stack)
__declspec(naked) static void DefLoad()
{
    __asm {
        push ecx
        push edx
        call SwapDefData
        pop edx
        pop ecx
        push FN_DEF_LOAD
        ret
    }
}

static bool DefStrUsage(DWORD& used, DWORD& cap) { return PoolUsage(DEFSTR_OBJ, used, cap); }
static bool DefDataUsage(DWORD& used, DWORD& cap) { return PoolUsage(DEFDATA_OBJ, used, cap); }

static void InstallDefinitionPools()
{
    AddUsage("character definition names", DefStrUsage, true);
    AddUsage("character definition data", DefDataUsage, true);
    RedirectStringPool("character definition names", DEFSTR_OBJ, DEFSTR_BUF, DEFSTR_OLD, DEFSTR_SIZE);
    if (!Matches(DEFDATA_LOAD_CALL - 5, BYTES_DEFDATA_ECX, sizeof BYTES_DEFDATA_ECX) || CallTarget(DEFDATA_LOAD_CALL) != FN_DEF_LOAD)
    {
        Log("  character definition data: unexpected code at 0x%08X -- NOT raised", DEFDATA_LOAD_CALL);
        return;
    }
    g_DefData = (BYTE*)VirtualAlloc(nullptr, DEFDATA_SIZE, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!g_DefData)
    {
        Log("  character definition data: allocation failed -- NOT raised");
        return;
    }
    Write32(DEFDATA_LOAD_CALL + 1, (DWORD)DefLoad - (DEFDATA_LOAD_CALL + 5));
    Log("  character definition data: %u KB -> %u KB (before its first use, call 0x%08X)", DEFDATA_OLD / 1024,
        DEFDATA_SIZE / 1024, DEFDATA_LOAD_CALL);
}

// ---- usage / auto --------------------------------------------------------------------
static bool CharUsage(DWORD& used, DWORD& cap) { used = Read32(CH_COUNT); cap = g_CharCap ? g_CharCap : CH_OLD; return used != 0; }
static bool CharNamesUsage(DWORD& used, DWORD& cap) { return PoolUsage(NAMES_OBJ, used, cap); }
static DWORD CharCap() { return g_CharCap; }
static DWORD CharGrow(DWORD want)
{
    if (!g_Chars || want <= g_CharCap || Read32(CH_COUNT) != 0) return g_CharCap;
    if (want > CH_MAX) want = CH_MAX;
    Write32(CH_CAP_AT, want);
    g_CharCap = want;
    return want;
}

static bool CallsTo(const DWORD* sites, size_t n, DWORD target)
{
    for (size_t i = 0; i < n; i++)
        if (CallTarget(sites[i]) != target) return false;
    return true;
}

static void InstallDefinitions()
{
    if (!Matches(0x00BE8240, BYTES_DEF_FRAME, sizeof BYTES_DEF_FRAME) || CallTarget(DEF_MEMSET_CALL) != FN_MEMSET
        || !Matches(DEF_LEA, BYTES_DEF_LEA, sizeof BYTES_DEF_LEA))
    {
        Log("  character definitions: unexpected code in FUN_00BE8240 -- linker left vanilla (400)");
        return;
    }
    g_DefCounters = (DWORD*)TableAlloc(DEF_MAX * 4, 4);
    if (!g_DefCounters) { Log("  character definitions: allocation failed -- vanilla"); return; }
    Write32(DEF_MEMSET_CALL + 1, (DWORD)DefMemset - (DEF_MEMSET_CALL + 5));
    WriteJmp(DEF_LEA, DefLea, sizeof BYTES_DEF_LEA);
    Log("  character definitions: linker counters 400 -> %u (stack array replaced: memset 0x%08X, index 0x%08X)",
        DEF_MAX, DEF_MEMSET_CALL, DEF_LEA);
}

void InstallCharacters()
{
    InstallDefinitions();
    InstallDefinitionPools();

    DWORD kb = (DWORD)IniInt("Characters", "CharacterNamesKB", 64);
    AddUsage("character names pool", CharNamesUsage, true);
    if (kb * 1024 > NAMES_OLD)
    {
        if (kb > 4096) kb = 4096;
        RedirectStringPool("character names pool", NAMES_OBJ, NAMES_BUF, NAMES_OLD, kb * 1024);
        AddAutoStringPool<NAMES_OBJ>("character names", 4096 * 1024);
    }

    DWORD n = (DWORD)IniInt("Characters", "Characters", 1024);
    if (n > CH_MAX) n = CH_MAX;
    AddUsage("characters", CharUsage);
    if (n <= CH_OLD)
    {
        Log("  characters: vanilla %u", CH_OLD);
        return;
    }
    static const BYTE capInsn[] = {0x81, 0x3D, 0x08, 0x41, 0xEA, 0x05};
    if (!CheckOps("characters", CH_OPS, COUNT(CH_OPS)) || !CheckOps("character map", MAP_VALUE_OPS, COUNT(MAP_VALUE_OPS)))
        return;
    if (!Matches(CH_CAP_AT - 6, capInsn, sizeof capInsn) || Read32(CH_CAP_AT) != CH_OLD
        || !CallsTo(MAP_FIND_CALLS, COUNT(MAP_FIND_CALLS), FN_MAP_FIND) || CallTarget(MAP_INSERT_CALL) != FN_MAP_INSERT
        || CallTarget(MAP_REMOVE_CALL) != FN_MAP_REMOVE
        || !Matches(DROP_LOAD1, BYTES_DROP_LOAD, sizeof BYTES_DROP_LOAD) || !Matches(DROP_LOAD2, BYTES_DROP_LOAD, sizeof BYTES_DROP_LOAD))
    {
        Log("  characters: unexpected code (cap / map calls / debug menu) -- NOT raised");
        return;
    }
    if (Read32(CH_COUNT) != 0)
    {
        Log("  characters: table already holds %u entries -- NOT raised", Read32(CH_COUNT));
        return;
    }
    g_Chars = TableAlloc(CH_MAX * CH_SIZE, CH_SIZE);
    g_MapValues = (DWORD*)TableAlloc(CH_MAX * 4, 4);
    if (!g_Chars || !g_MapValues)
    {
        Log("  characters: allocation failed -- NOT raised");
        return;
    }
    g_CharCap = n;
    MoveOps(CH_OPS, COUNT(CH_OPS), CH_OLD_BASE, (DWORD)g_Chars);
    MoveOps(MAP_VALUE_OPS, COUNT(MAP_VALUE_OPS), MAP_VALUES, (DWORD)g_MapValues);
    for (DWORD a : MAP_FIND_CALLS)
        Write32(a + 1, (DWORD)MapFind - (a + 5));
    Write32(MAP_INSERT_CALL + 1, (DWORD)MapInsert - (MAP_INSERT_CALL + 5));
    Write32(MAP_REMOVE_CALL + 1, (DWORD)MapRemove - (MAP_REMOVE_CALL + 5));
    WriteJmp(DROP_LOAD1, DropLoad1, 6);
    WriteJmp(DROP_LOAD2, DropLoad2, 6);
    Write32(CH_CAP_AT, n);
    AddAuto("characters", CharGrow, CharCap, CH_MAX);
    Log("  characters: %u -> %u at 0x%08X (%u operands, cap 0x%08X; name map %u finds / insert / remove -> own map, "
        "%u value reads; debug drop menu clamped to %u)", CH_OLD, n, (DWORD)g_Chars, (unsigned)COUNT(CH_OPS), CH_CAP_AT,
        (unsigned)COUNT(MAP_FIND_CALLS), (unsigned)COUNT(MAP_VALUE_OPS), DROP_MAX);
}
