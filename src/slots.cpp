// slots.cpp -- customization slot TYPES 24 -> 32 ([Customization] ClothingSlots, 2026-10-12)
//
// The game knows 24 slot types (body, head hair, ... parachute; list 0x0130F790, followed by the race
// names), parsed from customization_slots.xtbl by FUN_009FBAF0 (FUN_00DB0A20 name lookup; unknown names
// are dropped). Everything sized by them (audit 2026-10-12):
//   slot records 24 x 0x14 @ 0x05A6F7E0 (loops end at 0x05A6F9D0, getter FUN_009FC6B0 "cmp 0x17")
//   per player [2]: stream state 24 x 12 + counter @ 0x05A45360 (imul 0x124, counter +0x120),
//     dirty flags 24 dwords @ 0x05A455A8 (stride 0x60 = lea [p+p*2] + shl 5 / lea [i+x*8]),
//     worn list 24 x 0x4C @ 0x056D7EA0 + its copy @ 0x056D7050 (imul 0x720 / lea [p+p*2] + [i+x*8] * 0x4C)
//   store preview per slot 24 x 0x4C @ 0x05706B50, slot bitsets 3 bytes (0x056DD660/664, local in
//   FUN_0082D2B0), ~30 slot loops / bounds, FUN_008246B0's stack lists (24 worn entries), a 24-byte
//   stack array in FUN_009F0560 (write-only, NOPed), slot objects 48 x 0x84 @ 0x05A45688 (2 per slot),
//   item instances 64 x 0x224 @ 0x05A48CA0 (FUN_009EF0C0, no NULL check in FUN_009F03B0), the player's
//   slot buffers "cust slots cpu/gpu" (0x70000 / 0x700000, FUN_005D3860 area); the co-op player's come from
//   "coop_player cpu/gpu" (same sizes, FUN_005D42D0 at 0x005D4F28.., used by FUN_009F1200).
// Slot buffers ([Customization] SlotBufferPercent): every slot's CPU_Size / GPU_Size (after the game's x1.125)
// is scaled once, after the slots table is parsed and before FUN_009EF800 / FUN_009F1200 carve the buffers
// out of the pools; it is lowered (logged) if the scaled total would not fit CustSlotsCpuKB / CustSlotsGpuKB.
// Co-op (2026-10-12): worn clothing travels as a count byte + per item name hash, wear option, variant and
// colours (FUN_009F1350 -> FUN_0088C420, 51 bits + 8 per colour, whole list <= 0x240 bytes or nothing is sent;
// 32 items worst case ~490), read by FUN_009F1D30 -> FUN_008246B0. No slot numbers go over the network (the
// slot is the receiver's own item table); the handlers only pass slot 0 / -1. FUN_008246B0's three callers
// (save load x2, co-op) are redirected to clamp the list to 32 (its stack lists hold 32).
// All 382 operand sites are generated into slots_sites.h with their whole original
// instruction, verified before anything is written. Per-player tables get room for 40 (lea x3 -> x5 is a
// one-byte SIB change); slots stay at 32 because the local slot bitset in FUN_0082D2B0 has 4 bytes room.
// Saves keep worn / owned clothing as item name hashes (no slot number), the appearance struct holds 128
// worn entries -> no save change. New slots are NOT part of outfits (FUN_008295D0: an outfit record holds 19
// items, vanilla uses up to 17).
// New slot names: a <Slot> in customization_slots.xtbl with a name the game doesn't know gets the next free
// index 24..31 (call redirect at 0x009FBB36); items name it in <Slot> like any vanilla slot.
// Obscured slots (2026-10-12): items hide other slots through their <Obscured_slots> list (parsed per wear
// option by FUN_009FC710 into the shared pool 0x05A92F50, 1500 dwords, next free 0x05A946C0; record +0x3A
// count, +0x44 list), e.g. 61 tops hide "long chain". A new slot names the slot(s) it hides with in its
// customization_slots.xtbl entry: <Obscured_Like>long chain</Obscured_Like>, up to 4 (ignored by the game;
// read here from the Name node's siblings while the slot registers). The list parse call 0x009FCF4D is redirected:
// after the game's parse, every list that holds such a slot gets the new slot appended (the list is the
// pool's last allocation, so it grows in place; the game's own auto rules right after do the same).
// The pool itself moves to 4096 (3 lea operands + caps 0x5DC / 0x5DB in FUN_009FC710 / FUN_009FC980; ~1334
// used with added clothing on 2026-10-12, and a full pool leaves an item with a count but a NULL list =
// crash in the readers). Usage line "obscured slot lists".
// None of the sites lies in a CEG-hashed window (ceg_audit\windows.txt, checked 2026-10-12).

#include "common.h"
#include "slots_sites.h"
#include <cstdio>
#include <cstring>

static const DWORD NS = 32, PC = 40;                    // slots, per-player capacity
static const DWORD OLD_N = 24;
static const DWORD NAMES_OLD = 0x0130F790, REC_OLD = 0x05A6F7E0, PS_OLD = 0x05A45360, PD_OLD = 0x05A455A8;
static const DWORD W_OLD = 0x056D7EA0, W2_OLD = 0x056D7050, PV_OLD = 0x05706B50, PV_OLD_END = 0x05707270;
static const DWORD REC = 0x14, WREC = 0x4C, PSREC = 12, PS_STRIDE = PSREC * PC + 4;
static const DWORD SOBJ_N = 72, SOBJ_SIZE = 0x84, INST_N = 128, INST_SIZE = 0x224;

// redirected calls: {call site, original target}
static const DWORD CALL_NAME_LOOKUP = 0x009FBB36, FN_NAME_LOOKUP = 0x00DB0A20;   // slots table parse
static const DWORD CALL_POOLS_INIT = 0x009EC9FF, FN_POOLS_INIT = 0x009F0860;     // pcust pools / buffers
static const DWORD CALL_DIRTY_CLEAR = 0x009F443C, FN_MEMSET = 0x00EA67D0;        // memset(player dirty, 0, 0x60)
static const DWORD CALLS_APPLY_WORN[] = { 0x009F1E01, 0x00B96515, 0x00B9A3B2 }, FN_APPLY_WORN = 0x008246B0;
static const DWORD FN_VECTOR_CTOR = 0x00EA8578, INST_CTOR = 0x009EEDC0, INST_DTOR = 0x009EEDE0;

static const char* g_Names[NS];
static char g_NewNames[NS - OLD_N][64];
static char g_Unused[NS - OLD_N][24];
__declspec(align(16)) static BYTE g_Rec[NS * REC];
__declspec(align(16)) static BYTE g_PS[2 * PS_STRIDE];
__declspec(align(16)) static BYTE g_PD[2 * 4 * PC];
__declspec(align(16)) static BYTE g_W[2 * PC * WREC];
__declspec(align(16)) static BYTE g_W2[2 * PC * WREC];
__declspec(align(16)) static BYTE g_PV[NS * WREC];
__declspec(align(16)) static BYTE g_Bits1[8], g_Bits2[8];
__declspec(align(16)) static BYTE g_SObj[SOBJ_N * SOBJ_SIZE];
static BYTE* g_Inst;
static DWORD g_Registered = OLD_N;     // used indexes (vanilla list = 24)
static DWORD g_CpuPool, g_GpuPool, g_Percent = 100;

// <Obscured_Like>: new slot index -> the slot names it is hidden with (resolved at item parse time)
static char g_LikeNames[NS - OLD_N][4][64];
static int g_LikeCount[NS - OLD_N];
static const DWORD CALL_OBSCURED = 0x009FCF4D, FN_OBSCURED = 0x009FC710;
static const DWORD OBS_NEXT = 0x05A946C0, OBS_CAP = 4096;    // pool moved from 0x05A92F50 (1500 dwords, ~1334 used 10-12)
__declspec(align(16)) static DWORD g_Obs[OBS_CAP];
static volatile LONG g_ObsAdded;

static DWORD NewValue(const SlotSite& s, bool& ok)
{
    ok = true;
    switch (s.table)
    {
    case ST_NAMES: return (DWORD)g_Names + (s.a - NAMES_OLD);
    case ST_REC: return (DWORD)g_Rec + (s.a - REC_OLD);
    case ST_RECEND: return (DWORD)g_Rec + 0x10 + NS * REC;           // vanilla 0x05A6F9D0 = base + 0x10 + 24 * 0x14
    case ST_PS:
    {
        DWORD off = s.a - PS_OLD;
        if (off == PSREC * OLD_N) return (DWORD)g_PS + PSREC * PC;  // the per-player counter
        if (off < PSREC * OLD_N) return (DWORD)g_PS + off;
        break;
    }
    case ST_PD: return (DWORD)g_PD + (s.a - PD_OLD);
    case ST_W: return (DWORD)g_W + (s.a - W_OLD);
    case ST_W2: return (DWORD)g_W2 + (s.a - W2_OLD);
    case ST_PV: return (DWORD)g_PV + (s.a - PV_OLD);
    case ST_PVEND: return (DWORD)g_PV + NS * WREC + (s.a - PV_OLD_END);
    case ST_BITS1: return (DWORD)g_Bits1;
    case ST_BITS2: return (DWORD)g_Bits2;
    case ST_SOBJ: return (DWORD)g_SObj;
    case ST_SOBJEND: return (DWORD)g_SObj + SOBJ_N * SOBJ_SIZE;
    case ST_INST: return (DWORD)g_Inst;
    case ST_INSTEND: return (DWORD)g_Inst + INST_N * INST_SIZE;
    case ST_OBS: return (DWORD)g_Obs;
    }
    ok = false;
    return 0;
}

// [Customization] CustSlotsCpuKB / CustSlotsGpuKB: the IMM32 sites generated with b = 0
static DWORD PoolValue(const SlotSite& s) { return s.a == 0x70000 ? g_CpuPool : g_GpuPool; }

static bool CallsTo(DWORD at, DWORD fn) { return Read8(at) == 0xE8 && at + 5 + Read32(at + 1) == fn; }
static void RedirectCall(DWORD at, void* fn) { Write32(at + 1, (DWORD)fn - (at + 5)); }

// FUN_00DB0A20(list, count, xml node, flag) for the slots table: an unknown <Name> gets a free index
typedef int(__cdecl* NameLookupFn)(const char** list, int count, void* node, int flag);
static int __cdecl SlotNameLookup(const char** list, int count, void* node, int flag)
{
    int r = ((NameLookupFn)FN_NAME_LOOKUP)(list, count, node, flag);
    if (r >= 0 || !node) return r;
    const char* name = *(const char**)((BYTE*)node + 0xC);
    if (!name || !*name) return r;
    if (g_Registered >= NS)
    {
        Log("customization slot '%s' NOT added: all %u slots in use", name, NS);
        return r;
    }
    DWORD i = g_Registered++;
    strncpy(g_NewNames[i - OLD_N], name, 63);
    g_Names[i] = g_NewNames[i - OLD_N];
    // xml node {name, next sibling, first child, text}: the Name node's siblings are the slot's fields
    for (const BYTE* n = *(const BYTE**)((const BYTE*)node + 4); n; n = *(const BYTE**)(n + 4))
    {
        const char* tag = *(const char**)n;
        const char* txt = *(const char**)(n + 0xC);
        if (tag && txt && *txt && !_stricmp(tag, "Obscured_Like") && g_LikeCount[i - OLD_N] < 4)
        {
            strncpy(g_LikeNames[i - OLD_N][g_LikeCount[i - OLD_N]++], txt, 63);
            Log("customization slot '%s': hidden wherever '%s' is", name, txt);
        }
    }
    Log("customization slot '%s' added as slot %u", name, i);
    return (int)i;
}

static int SlotIndex(const char* name)
{
    for (DWORD i = 0; i < g_Registered; i++)
        if (g_Names[i] && !_stricmp(g_Names[i], name)) return (int)i;
    return -1;
}

// after FUN_009FC710(rec; eax = xml node, [esp+8] = node): append aliased new slots to the record's list
static void __cdecl ObscuredAlias(BYTE* rec)
{
    short& count = *(short*)(rec + 0x3A);
    DWORD*& list = *(DWORD**)(rec + 0x44);
    if (!list || count <= 0) return;
    for (DWORD ns = OLD_N; ns < g_Registered; ns++)
        for (int k = 0; k < g_LikeCount[ns - OLD_N]; k++)
        {
            int like = SlotIndex(g_LikeNames[ns - OLD_N][k]);
            if (like < 0) continue;
            bool has = false, hit = false;
            for (int j = 0; j < count; j++)
            {
                has |= list[j] == ns;
                hit |= list[j] == (DWORD)like;
            }
            if (!hit || has) continue;
            DWORD next = Read32(OBS_NEXT);
            if (g_Obs + next != list + count || next >= OBS_CAP)
            {
                Log("clothing slots: obscured list not extendable (pool %u / %u) -- slot %u not added", next, OBS_CAP, ns);
                return;
            }
            list[count++] = ns;
            *(DWORD*)OBS_NEXT = next + 1;
            InterlockedIncrement(&g_ObsAdded);
            break;
        }
}

__declspec(naked) static void ObscuredHook()
{
    __asm {
        push dword ptr [esp + 8]
        push dword ptr [esp + 8]
        mov ecx, FN_OBSCURED
        call ecx                    // eax (the xml node) passes through
        add esp, 8
        push dword ptr [esp + 4]
        call ObscuredAlias
        add esp, 4
        ret
    }
}

static bool ObscuredUsage(DWORD& used, DWORD& cap) { used = Read32(OBS_NEXT); cap = OBS_CAP; return used != 0; }

// memset of one player's dirty flags (vanilla 0x60 = 24 dwords; the call's size argument is fixed)
static void* __cdecl DirtyClear(void* dst, int val, size_t)
{
    return memset(dst, val, 4 * PC);
}

// FUN_009F0860 (pcust pools, buffers): the bigger item instance pool is constructed first (the game's
// static initialiser built the old one; its objects register with the engine, so not in DllMain)
// player slot buffers out of a pool as FUN_009EF800 does: cpu 16-, gpu 128-aligned per slot (not npc only)
static void BufferNeed(DWORD& cpu, DWORD& gpu)
{
    cpu = gpu = 0;
    for (DWORD i = 0; i < NS; i++)
    {
        const BYTE* r = g_Rec + i * REC;
        if (*(const DWORD*)r & 2) continue;
        cpu = (cpu + *(const DWORD*)(r + 4) + 15) & ~15u;
        gpu = (gpu + *(const DWORD*)(r + 8) + 127) & ~127u;
    }
}

static void ScaleBuffers()
{
    DWORD cpu0, gpu0, cpu, gpu;
    BufferNeed(cpu0, gpu0);
    DWORD pct = g_Percent;
    static DWORD base[NS][2];
    for (DWORD i = 0; i < NS; i++)
    {
        base[i][0] = *(DWORD*)(g_Rec + i * REC + 4);
        base[i][1] = *(DWORD*)(g_Rec + i * REC + 8);
    }
    for (;; pct = pct - 5 < 100 ? 100 : pct - 5)
    {
        for (DWORD i = 0; i < NS; i++)
        {
            *(DWORD*)(g_Rec + i * REC + 4) = (DWORD)((unsigned long long)base[i][0] * pct / 100);
            *(DWORD*)(g_Rec + i * REC + 8) = (DWORD)((unsigned long long)base[i][1] * pct / 100);
        }
        BufferNeed(cpu, gpu);
        if ((cpu <= g_CpuPool && gpu <= g_GpuPool) || pct <= 100) break;
    }
    Log("clothing slots: buffers %u%% (asked %u%%): cpu %u -> %u KB of %u, gpu %u -> %u KB of %u (player + co-op player each)",
        pct, g_Percent, cpu0 / 1024, cpu / 1024, g_CpuPool / 1024, gpu0 / 1024, gpu / 1024, g_GpuPool / 1024);
    if (cpu > g_CpuPool || gpu > g_GpuPool)
        Log("clothing slots: WARNING the slots need more than CustSlotsCpuKB / CustSlotsGpuKB -- raise them");
}

typedef void(__cdecl* PoolsInitFn)(DWORD arg);
typedef void(__stdcall* VectorCtorFn)(void* p, DWORD size, int count, void* ctor, void* dtor);
static BYTE* g_InstBlock;
static void __cdecl PoolsInit(DWORD arg)
{
    static bool built;
    if (!built)
    {
        ((VectorCtorFn)FN_VECTOR_CTOR)(g_InstBlock, INST_SIZE, INST_N, (void*)INST_CTOR, (void*)INST_DTOR);
        built = true;
        ScaleBuffers();
    }
    ((PoolsInitFn)FN_POOLS_INIT)(arg);
}

// FUN_008246B0(cust, worn list, count, flag): at most 32 entries (its stack lists)
typedef char(__cdecl* ApplyWornFn)(DWORD cust, DWORD list, int count, int flag);
static char __cdecl ApplyWorn(DWORD cust, DWORD list, int count, int flag)
{
    if (count > (int)NS)
    {
        Log("clothing slots: worn list of %d items cut to %u", count, NS);
        count = NS;
    }
    return ((ApplyWornFn)FN_APPLY_WORN)(cust, list, count, flag);
}

static bool SlotUsage(DWORD& used, DWORD& cap) { used = g_Registered; cap = NS; return true; }

void InstallSlots()
{
    DWORD want = (DWORD)IniInt("Customization", "ClothingSlots", NS);
    if (want <= OLD_N)
    {
        Log("  clothing slots: vanilla 24");
        return;
    }
    g_CpuPool = (DWORD)IniInt("Customization", "CustSlotsCpuKB", 1536) * 1024;
    g_GpuPool = (DWORD)IniInt("Customization", "CustSlotsGpuKB", 16384) * 1024;
    g_Percent = (DWORD)IniInt("Customization", "SlotBufferPercent", 150);
    if (g_Percent < 100) g_Percent = 100;
    if (g_Percent > 400) g_Percent = 400;
    if (g_CpuPool < 0x70000) g_CpuPool = 0x70000;
    if (g_GpuPool < 0x700000) g_GpuPool = 0x700000;
    if (g_CpuPool > 0x1000000) g_CpuPool = 0x1000000;
    if (g_GpuPool > 0x4000000) g_GpuPool = 0x4000000;
    g_CpuPool &= ~0xFFFu;
    g_GpuPool &= ~0xFFFu;

    // 1. every site must still be the vanilla instruction
    int bad = 0;
    for (const SlotSite& s : SLOT_SITES)
        if (!Matches(s.at, s.orig, s.len))
        {
            if (bad++ < 8) Log("  clothing slots: unexpected bytes at 0x%08X", s.at);
        }
    for (DWORD c : CALLS_APPLY_WORN)
        if (!CallsTo(c, FN_APPLY_WORN)) { Log("  clothing slots: unexpected call at 0x%08X", c); bad++; }
    if (!CallsTo(CALL_OBSCURED, FN_OBSCURED)) { Log("  clothing slots: unexpected call at 0x%08X", CALL_OBSCURED); bad++; }
    if (!CallsTo(CALL_NAME_LOOKUP, FN_NAME_LOOKUP) || !CallsTo(CALL_POOLS_INIT, FN_POOLS_INIT) || !CallsTo(CALL_DIRTY_CLEAR, FN_MEMSET))
    {
        Log("  clothing slots: unexpected call at 0x%08X / 0x%08X / 0x%08X", CALL_NAME_LOOKUP, CALL_POOLS_INIT, CALL_DIRTY_CLEAR);
        bad++;
    }
    if (bad)
    {
        Log("  clothing slots: %d site(s) differ from the vanilla exe -- NOTHING patched (24 slots)", bad);
        return;
    }
    // the slot table must not be parsed yet (FUN_009FBAF0 runs from FUN_009EC9B0 at game init)
    for (DWORD i = 0; i < OLD_N * REC; i++)
        if (Read8(REC_OLD + i))
        {
            Log("  clothing slots: slot table already loaded -- NOTHING patched (24 slots)");
            return;
        }

    // 2. tables
    for (DWORD i = 0; i < OLD_N; i++) g_Names[i] = (const char*)Read32(NAMES_OLD + 4 * i);
    for (DWORD i = OLD_N; i < NS; i++)
    {
        sprintf(g_Unused[i - OLD_N], "<srtt free slot %u>", i);   // never matches an xtbl name
        g_Names[i] = g_Unused[i - OLD_N];
    }
    g_InstBlock = TableAlloc(INST_N * INST_SIZE, INST_SIZE);
    if (!g_InstBlock)
    {
        Log("  clothing slots: out of memory -- NOTHING patched (24 slots)");
        return;
    }
    g_Inst = g_InstBlock;

    // 3. patch
    for (const SlotSite& s : SLOT_SITES)
    {
        bool ok = true;
        switch (s.kind)
        {
        case SK_MOVE: { DWORD v = NewValue(s, ok); if (ok) Write32(s.at + s.off, v); break; }
        case SK_IMM32: Write32(s.at + s.off, s.b ? s.b : PoolValue(s)); break;
        case SK_IMM8: Write8(s.at + s.off, (BYTE)s.b); break;
        case SK_SIB: Write8(s.at + s.off, (BYTE)s.b); break;
        case SK_RAW: WriteCode(s.at, s.raw, s.len); break;
        }
        if (!ok) Log("  clothing slots: site 0x%08X has no new value (table %d) -- left vanilla", s.at, s.table);
    }
    RedirectCall(CALL_NAME_LOOKUP, (void*)SlotNameLookup);
    RedirectCall(CALL_POOLS_INIT, (void*)PoolsInit);
    RedirectCall(CALL_DIRTY_CLEAR, (void*)DirtyClear);
    for (DWORD c : CALLS_APPLY_WORN) RedirectCall(c, (void*)ApplyWorn);
    RedirectCall(CALL_OBSCURED, (void*)ObscuredHook);
    AddUsage("obscured slot lists", ObscuredUsage);
    AddUsage("customization slots", SlotUsage);
    // [Auto] (2026-10-12): the loader reports the total <Obscured_slot> count; the pool is
    // a static OBS_CAP array, so it can't grow -- a bigger need only logs the ceiling WARNING
    AddAuto("obscured slots", [](DWORD) -> DWORD { return OBS_CAP; }, []() -> DWORD { return OBS_CAP; }, OBS_CAP);
    Log("  clothing slots: 24 -> %u (%u sites; per-player tables %u; slot objects %u, item instances %u; cust slots + coop_player pools %u / %u KB; buffers %u%%; obscured lists %u)",
        NS, (unsigned)COUNT(SLOT_SITES), PC, SOBJ_N, INST_N, g_CpuPool / 1024, g_GpuPool / 1024, g_Percent, OBS_CAP);
}
