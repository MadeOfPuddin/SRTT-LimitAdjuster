// cheats.cpp -- cheats.xtbl table, unlocked / pending lists, co-op join sync, save cap
// (2026-10-12, [Cheats])
//
// TABLE: FUN_006FA930 parses cheats.xtbl with FUN_006FA890(table 0x048FE7C8, &count 0x048FE778,
//   max, name); push max = 0xC8 (200) at 0x006FA936. The parser memsets max * 0x84 and stops at
//   max. Records 0x84 (+0 / +2 flags, +5 name, +0x28 name hash, +0x6C unlock group byte, +0x70
//   handler, +0x74 / +0x7C data). 28 operands (base, +2, +0x28, +0x6C, +0x74) in 0x006F7670..
//   0x006FA941, two index bounds "cmp ecx, 0xC8" (0x006F8360, 0x006F8440). The static vector
//   constructor 0x00FFA280 / destructor 0x0101AA30 (ctor only sets +0x28 to no-hash, which the
//   parse overwrites) keep the old table -- not patched (CEG).
//   Unknown hash: FUN_006F7E60 indexes record -1 -> the moved table has a spare record in front of it.
// UNLOCKED LIST: 200 record pointers at 0x048FE450, count 0x048FE770 (22 operands); one entry per
//   unlocked cheat (deduplicated by FUN_006F7EB0) -> sized like the table.
// PENDING LIST: co-op cheat hashes received before the cheats are ready (FUN_006F9A40), 200 dwords
//   at 0x04904EE8 (count 0x048FE780, appended without a bound; 6 operands incl. base - 4; static
//   initialiser 0x00FFA310 not patched).
// CO-OP JOIN SYNC: FUN_006F8030 collects the hashes of the active cheats into a 200-dword stack
//   array (rep stosd 0xC8 at 0x006F8043, store 0x006F8071, read 0x006F8146) without a bound ->
//   three jumps to our array. Messages carry hashes only (no indexes).
// SAVE: FUN_006F7610 (call 0x00B95AFC) writes the unlocked cheats' hashes to save +0xD0 and the count
//   to +0xCC; the next save field is at +0x3F0 = room for 200. Replaced by our writer that keeps the
//   first 200 (unlocked cheats past 200 are not saved: logged). FUN_006F8B80 (load) is unchanged.

#include "common.h"

static const DWORD CT_OLD_BASE = 0x048FE7C8, CT_SIZE = 0x84, CT_OLD = 200, CT_MAX = 4096;
static const DWORD CT_COUNT = 0x048FE778, CT_UNLOCKED_COUNT = 0x048FE770;
static const DWORD CT_MAX_PUSH = 0x006FA936;            // 68 C8 00 00 00
static const DWORD CT_BOUNDS[] = { 0x006F8360, 0x006F8440 };   // 81 F9 C8 00 00 00
static const Op CT_OPS[] = {
    {0x006F769C, 0x048FE834}, {0x006F7E74, 0x048FE7F0}, {0x006F7E92, 0x048FE834}, {0x006F7EF7, 0x048FE7F0},
    {0x006F7F25, 0x048FE834}, {0x006F7F45, 0x048FE7C8}, {0x006F805F, 0x048FE7CA}, {0x006F81AD, 0x048FE7F0},
    {0x006F81CF, 0x048FE834}, {0x006F8282, 0x048FE7F0}, {0x006F82A4, 0x048FE834}, {0x006F82AB, 0x048FE834},
    {0x006F8348, 0x048FE7F0}, {0x006F8373, 0x048FE7C8}, {0x006F8428, 0x048FE7F0}, {0x006F8453, 0x048FE7C8},
    {0x006F8700, 0x048FE7F0}, {0x006F871C, 0x048FE7C8}, {0x006F87A1, 0x048FE7F0}, {0x006F883D, 0x048FE83C},
    {0x006F8BE4, 0x048FE7F0}, {0x006F8C06, 0x048FE834}, {0x006F99AF, 0x048FE7F0}, {0x006F99CB, 0x048FE7C8},
    {0x006F9A9E, 0x048FE7F0}, {0x006F9ABF, 0x048FE7C8}, {0x006FA421, 0x048FE83C}, {0x006FA941, 0x048FE7C8},
};
static const DWORD UL_OLD = 0x048FE450;
static const Op UL_OPS[] = {
    {0x006F706F, UL_OLD}, {0x006F708F, UL_OLD}, {0x006F70AF, UL_OLD}, {0x006F70CF, UL_OLD},
    {0x006F70FF, UL_OLD}, {0x006F711F, UL_OLD}, {0x006F713F, UL_OLD}, {0x006F762A, UL_OLD},
    {0x006F7ED3, UL_OLD}, {0x006F7F4C, UL_OLD}, {0x006F7F6F, UL_OLD}, {0x006F7F9F, UL_OLD},
    {0x006F7FD2, UL_OLD}, {0x006F7FF0, UL_OLD}, {0x006F800A, UL_OLD}, {0x006F8503, UL_OLD},
    {0x006F8543, UL_OLD}, {0x006F8596, UL_OLD}, {0x006F85D5, UL_OLD}, {0x006F8636, UL_OLD},
    {0x006F8675, UL_OLD}, {0x006F8BC6, UL_OLD},
};
static const DWORD PD_OLD = 0x04904EE8;
static const Op PD_OPS[] = {
    {0x006F86FB, 0x04904EE8}, {0x006F9AEF, 0x04904EE8}, {0x006F9B13, 0x04904EE8}, {0x006F9B26, 0x04904EE4},
    {0x006F9B2D, 0x04904EE8}, {0x006F9B34, 0x04904EE4},
};
// FUN_006F8030 (co-op join sync)
static const DWORD JS_FILL = 0x006F8043, JS_FILL_BACK = 0x006F804E;
static const BYTE BYTES_JS_FILL[] = {0xB9, 0xC8, 0x00, 0x00, 0x00, 0x8D, 0x7C, 0x24, 0x10, 0xF3, 0xAB};
static const DWORD JS_STORE = 0x006F8071, JS_STORE_BACK = 0x006F8076;
static const BYTE BYTES_JS_STORE[] = {0x89, 0x74, 0x94, 0x10, 0x42};
static const DWORD JS_READ = 0x006F8146, JS_READ_BACK = 0x006F814E;
static const BYTE BYTES_JS_READ[] = {0x8B, 0x44, 0xBC, 0x10, 0x89, 0x44, 0x24, 0x0C};
// save
static const DWORD SAVE_CALL = 0x00B95AFC, FN_SAVE_WRITE = 0x006F7610, FN_UNLOCK_GROUP_OK = 0x004821F0;
static const DWORD SAVE_ROOM = 200;

static BYTE* g_Cheats;
static DWORD* g_Unlocked;
static DWORD* g_Pending;
static DWORD* g_JoinBuf;
static DWORD g_CheatCap;
static volatile LONG g_SaveClampLogged;

__declspec(naked) static void JoinFill()
{
    __asm {
        mov ecx, g_CheatCap
        mov edi, g_JoinBuf
        rep stosd
        push JS_FILL_BACK
        ret
    }
}
__declspec(naked) static void JoinStore()
{
    __asm {
        push eax
        mov eax, g_JoinBuf
        mov dword ptr [eax + edx * 4], esi
        pop eax
        inc edx
        push JS_STORE_BACK
        ret
    }
}
__declspec(naked) static void JoinRead()
{
    __asm {
        mov eax, g_JoinBuf
        mov eax, dword ptr [eax + edi * 4]
        mov dword ptr [esp + 0xC], eax
        push JS_READ_BACK
        ret
    }
}

// FUN_006F7610 with the save's 200 entries as the limit: cdecl(DWORD* out) -> count written
static DWORD __cdecl SaveWrite(DWORD* out)
{
    DWORD n = Read32(CT_UNLOCKED_COUNT);
    if ((int)n <= 0) return n;
    DWORD m = n > SAVE_ROOM ? SAVE_ROOM : n;
    if (n > SAVE_ROOM && !InterlockedExchange(&g_SaveClampLogged, 1))
        Log("cheats: %u unlocked, the save keeps the first %u (the rest stay locked after loading)  WARNING", n, SAVE_ROOM);
    for (DWORD i = 0; i < m; i++)
    {
        BYTE* rec = (BYTE*)g_Unlocked[i];
        if (rec && ((bool(__cdecl*)(DWORD))FN_UNLOCK_GROUP_OK)(rec[0x6C]))
            out[i] = *(DWORD*)(rec + 0x28);
    }
    return m;
}

static bool CheatUsage(DWORD& used, DWORD& cap) { used = Read32(CT_COUNT); cap = g_CheatCap ? g_CheatCap : CT_OLD; return used != 0; }
static bool UnlockedUsage(DWORD& used, DWORD& cap) { used = Read32(CT_UNLOCKED_COUNT); cap = SAVE_ROOM; return used != 0; }
static DWORD CheatCap() { return g_CheatCap; }
static void SetCap(DWORD n)
{
    Write32(CT_MAX_PUSH + 1, n);
    for (DWORD a : CT_BOUNDS) Write32(a + 2, n);
    g_CheatCap = n;
}
static DWORD CheatGrow(DWORD want)
{
    if (!g_Cheats || want <= g_CheatCap || Read32(CT_COUNT) != 0) return g_CheatCap;
    if (want > CT_MAX) want = CT_MAX;
    SetCap(want);
    return want;
}

void InstallCheats()
{
    DWORD n = (DWORD)IniInt("Cheats", "Cheats", 400);
    if (n > CT_MAX) n = CT_MAX;
    AddUsage("cheats", CheatUsage);
    AddUsage("cheats unlocked (save keeps 200)", UnlockedUsage);
    if (n <= CT_OLD)
    {
        Log("  cheats: vanilla %u", CT_OLD);
        return;
    }
    static const BYTE push200[] = {0x68, 0xC8, 0x00, 0x00, 0x00};
    static const BYTE cmp200[] = {0x81, 0xF9, 0xC8, 0x00, 0x00, 0x00};
    if (!CheckOps("cheats", CT_OPS, COUNT(CT_OPS)) || !CheckOps("cheats unlocked list", UL_OPS, COUNT(UL_OPS))
        || !CheckOps("cheats pending list", PD_OPS, COUNT(PD_OPS)))
        return;
    bool ok = Matches(CT_MAX_PUSH, push200, sizeof push200) && CallTarget(SAVE_CALL) == FN_SAVE_WRITE
              && Matches(JS_FILL, BYTES_JS_FILL, sizeof BYTES_JS_FILL) && Matches(JS_STORE, BYTES_JS_STORE, sizeof BYTES_JS_STORE)
              && Matches(JS_READ, BYTES_JS_READ, sizeof BYTES_JS_READ);
    for (DWORD a : CT_BOUNDS) ok = ok && Matches(a, cmp200, sizeof cmp200);
    if (!ok)
    {
        Log("  cheats: unexpected code (max / bounds / join sync / save call) -- NOT raised");
        return;
    }
    if (Read32(CT_COUNT) != 0)
    {
        Log("  cheats: table already holds %u entries -- NOT raised", Read32(CT_COUNT));
        return;
    }
    // one spare record BEFORE the table (2026-10-19): FUN_006F7E60 (phone cheat entry, 'already unlocked?')
    // reads record -1's +0x6C when the typed hash is unknown. In vanilla that is static memory in front of
    // 0x048FE7C8; at a VirtualAlloc base it is unmapped -> AV 0x006F7E90 ('giveferdelance'). Its +0x6C
    // = 0xFF (no unlock group) answers 'not unlocked', so FUN_006F7EB0 runs and returns 'not found'.
    BYTE* ctBlock = (BYTE*)VirtualAlloc(nullptr, (CT_MAX + 1) * CT_SIZE, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (ctBlock)
    {
        ctBlock[0x6C] = 0xFF;
        g_Cheats = ctBlock + CT_SIZE;
    }
    g_Unlocked = (DWORD*)TableAlloc(CT_MAX * 4, 4);
    g_Pending = (DWORD*)VirtualAlloc(nullptr, (CT_MAX + 1) * 4, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    g_JoinBuf = (DWORD*)TableAlloc(CT_MAX * 4, 4);
    if (!g_Cheats || !g_Unlocked || !g_Pending || !g_JoinBuf)
    {
        Log("  cheats: allocation failed -- NOT raised");
        return;
    }
    // pending list base: one spare dword before it (the game reads base - 4 with index >= 1)
    DWORD pending = (DWORD)(g_Pending + 1);
    MoveOps(CT_OPS, COUNT(CT_OPS), CT_OLD_BASE, (DWORD)g_Cheats);
    MoveOps(UL_OPS, COUNT(UL_OPS), UL_OLD, (DWORD)g_Unlocked);
    MoveOps(PD_OPS, COUNT(PD_OPS), PD_OLD, pending);
    WriteJmp(JS_FILL, JoinFill, sizeof BYTES_JS_FILL);
    WriteJmp(JS_STORE, JoinStore, sizeof BYTES_JS_STORE);
    WriteJmp(JS_READ, JoinRead, sizeof BYTES_JS_READ);
    Write32(SAVE_CALL + 1, (DWORD)SaveWrite - (SAVE_CALL + 5));
    SetCap(n);
    AddAuto("cheats", CheatGrow, CheatCap, CT_MAX);
    Log("  cheats: %u -> %u at 0x%08X (%u + %u + %u operands, max push 0x%08X, 2 bounds; join sync array, save writer "
        "0x%08X keeps %u)", CT_OLD, n, (DWORD)g_Cheats, (unsigned)COUNT(CT_OPS), (unsigned)COUNT(UL_OPS),
        (unsigned)COUNT(PD_OPS), CT_MAX_PUSH, SAVE_CALL, SAVE_ROOM);
}
