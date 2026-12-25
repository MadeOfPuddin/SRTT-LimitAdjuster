// effects.cpp -- explosion, effect and vfx tables, decals ([Effects])
//
// EXPLOSIONS: FUN_0058F060 (explosions.xtbl from FUN_0058F580, DLC from the framework handler
//   FUN_0058F7D0, appended) has NO bound: 0xEC records at the static 0x047D6BC0 (count 0x047D6B04),
//   room for exactly 100 -- the next array is the ACTIVE explosions (0x047DC7F0, 32 x 0x2F0). On
//   10-14 the content was 101 (the 101st definition overlapped active slot 0). Three operands
//   (parser + the name lookup FUN_0058F710). No pointer -> index conversion (no co-op / save index).
// EFFECTS: FUN_005C3650 parses effects.xtbl (base: FUN_005CD360, once, from game init) and the DLC
//   effects (framework handler FUN_005C3CA0; each DLC starts at its first entry's Info_Slot_Index:
//   606 / 627 / 652) into 0x98 records at 0x04844148 (675 = 0x2A3). At 675 the parser STOPS (rest of
//   the file lost). 12 operands, 7 index bounds "cmp x, 0x2A3", the flag-clear byte bound 0x190C8
//   (FUN_005C2E70), the DLC unload FUN_005C3EC0 (slots 606.. for 0x45 entries). Name -> slot set
//   0x012ECBA8 (open addressing: +4 capacity 1350, +8 slots, +0xC count) -- plain data, grown
//   with the table. Records get many defaults from the static initialiser 0x00FF31A0 (not patched,
//   CEG): the new slots are copies of the old, never-used record 0, made right before the base load
//   (call 0x005D171C -> FUN_005CD360).
// VFX: vfx.xtbl records 0xB8 at 0x0485D210 (count 0x0484413C), static room 600, NO bound in the
//   parser (FUN_005C29A0). 14 operands; the DLC unload walks slots 600 down to 529 (vanilla vfx count;
//   NOTE: base-table mod vfx at 529+ are removed by a DLC unload too -- vanilla behaviour, kept).
// All three tables are reserved for their maximum and committed as needed (addresses never move);
// [Auto] "explosions" / "effects" / "vfx" from the loader's counts.

#include "common.h"
#include <cstring>

static BYTE* Reserve(DWORD bytes, DWORD record) { return TableAlloc(bytes, record, false); }
static bool Commit(BYTE* base, DWORD bytes) { return VirtualAlloc(base, bytes, MEM_COMMIT, PAGE_READWRITE) != nullptr; }

static void FillFrom(BYTE* table, DWORD size, DWORD from, DWORD to, DWORD templ)
{
    for (DWORD i = from; i < to; i++) memcpy(table + i * size, (void*)templ, size);
}

// ---- explosions ----------------------------------------------------------------------
static const DWORD EX_OLD_BASE = 0x047D6BC0, EX_SIZE = 0xEC, EX_OLD = 100, EX_MAX = 4096, EX_COUNT = 0x047D6B04;
static const Op EX_OPS[] = { {0x0058F0EE, 0x047D6BC0}, {0x0058F724, 0x047D6BE0}, {0x0058F742, 0x047D6BC0} };
static const DWORD EX_LOAD_CALL = 0x005D1A05, FN_EX_LOAD = 0x0058F580;
static BYTE* g_Ex;
static DWORD g_ExCap, g_ExFilled;

static void ExFill()
{
    if (g_ExFilled < g_ExCap) { FillFrom(g_Ex, EX_SIZE, g_ExFilled, g_ExCap, EX_OLD_BASE); g_ExFilled = g_ExCap; }
}
static void __cdecl ExLoadHook()
{
    ExFill();
    Log("explosions: %u slots ready at %08X", g_ExCap, (DWORD)g_Ex);
    ((void(__cdecl*)())FN_EX_LOAD)();
}
static DWORD ExCap() { return g_ExCap; }
static DWORD ExGrow(DWORD want)
{
    if (!g_Ex || want <= g_ExCap || Read32(EX_COUNT) != 0) return g_ExCap;
    if (want > EX_MAX) want = EX_MAX;
    if (!Commit(g_Ex, want * EX_SIZE)) return g_ExCap;
    g_ExCap = want;
    return want;
}
static bool ExUsage(DWORD& used, DWORD& cap) { used = Read32(EX_COUNT); cap = g_ExCap ? g_ExCap : EX_OLD; return used != 0; }

static void InstallExplosions()
{
    DWORD n = (DWORD)IniInt("Effects", "Explosions", 256);
    if (n > EX_MAX) n = EX_MAX;
    AddUsage("explosions", ExUsage);
    if (n <= EX_OLD) { Log("  explosions: vanilla %u (the table has no bound: more entries overwrite the active explosions)", EX_OLD); return; }
    if (!CheckOps("explosions", EX_OPS, COUNT(EX_OPS))) return;
    if (CallTarget(EX_LOAD_CALL) != FN_EX_LOAD || Read32(EX_COUNT) != 0)
    {
        Log("  explosions: unexpected code at 0x%08X or table in use -- NOT moved", EX_LOAD_CALL);
        return;
    }
    if (!(g_Ex = Reserve(EX_MAX * EX_SIZE, EX_SIZE)) || !Commit(g_Ex, n * EX_SIZE)) { Log("  explosions: allocation failed -- NOT moved"); return; }
    g_ExCap = n;
    MoveOps(EX_OPS, COUNT(EX_OPS), EX_OLD_BASE, (DWORD)g_Ex);
    Write32(EX_LOAD_CALL + 1, (DWORD)ExLoadHook - (EX_LOAD_CALL + 5));
    AddAuto("explosions", ExGrow, ExCap, EX_MAX);
    Log("  explosions: %u -> %u at 0x%08X (3 operands; slots filled from the old record 0 at load, call 0x%08X)",
        EX_OLD, n, (DWORD)g_Ex, EX_LOAD_CALL);
}

// ---- effects + vfx ---------------------------------------------------------------------
static const DWORD EF_OLD_BASE = 0x04844148, EF_SIZE = 0x98, EF_OLD = 0x2A3, EF_MAX = 4096;
static const DWORD EF_COUNT = 0x04844138, EF_LOADED_FLAG = 0x04895EF0;
static const Op EF_OPS[] = {
    {0x005C2E82, 0x048441D1}, {0x005C2EB7, 0x04844148}, {0x005C2EE6, 0x04844148}, {0x005C2F87, 0x04844148},
    {0x005C2FD7, 0x04844148}, {0x005C3704, 0x04844148}, {0x005C373A, 0x04844148}, {0x005C3C02, 0x04844148},
    {0x005C3C73, 0x04844148}, {0x005C3F17, 0x0485A9A1}, {0x005C3F49, 0x04844148}, {0x005C3FB0, 0x04844148},
};
// "cmp reg, 0x2A3" (instruction address; the imm32 is found in its bytes)
static const DWORD EF_BOUNDS[] = { 0x005C2EA9, 0x005C2F79, 0x005C2FC9, 0x005C36EA, 0x005C3F25, 0x005C3FA2, 0x005CCE43 };
static const DWORD EF_BYTE_BOUND = 0x005C2E8C;        // cmp eax, 0x190C8 (imm32)
static const DWORD EF_UNLOAD_COUNT = 0x005C3F1C;      // mov ebx, 0x45 (imm32): slots 606 .. 674
static const DWORD EF_DLC_FIRST = 606;
static const DWORD EF_MAP = 0x012ECBA8;               // +4 capacity, +8 slots, +0xC count
static const DWORD EF_MAP_OLD_CAP = 0x546;

static const DWORD VX_OLD_BASE = 0x0485D210, VX_SIZE = 0xB8, VX_OLD = 0x258, VX_MAX = 4096, VX_COUNT = 0x0484413C;
static const Op VX_OPS[] = {
    {0x005C2A35, 0x0485D210}, {0x005C2F18, 0x0485D210}, {0x005C2F36, 0x0485D210}, {0x005C2FAB, 0x0485D210},
    {0x005C2FFB, 0x0485D210}, {0x005C323F, 0x0485D2A4}, {0x005C3365, 0x0485D2A0}, {0x005C3431, 0x0485D210},
    {0x005C3ECC, 0x048781E4}, {0x005C3F0B, 0x04874EDC}, {0x005CCCBF, 0x0485D2A0}, {0x005CCD1F, 0x0485D2A0},
    {0x005CCEFD, 0x0485D2A4}, {0x005CCF99, 0x0485D2A4},
};
static const DWORD VX_UNLOAD_SLOT = 0x005C3EC7;       // mov edi, 0x258 (imm32): the first slot the unload looks at
static const DWORD VX_UNLOAD_PTR = 0x005C3ECC;        // mov esi, slot 600 + 0x94
static const DWORD FX_LOAD_CALL = 0x005D171C, FN_FX_LOAD = 0x005CD360;

static BYTE* g_Ef;
static BYTE* g_Vx;
static DWORD* g_MapSlots;
static DWORD g_EfCap, g_VxCap, g_EfFilled, g_VxFilled;

static DWORD g_BoundImm[COUNT(EF_BOUNDS)];      // imm32 addresses, found once at install

static DWORD BoundImm(DWORD insn)
{
    for (DWORD k = 1; k <= 3; k++)
        if (Read32(insn + k) == EF_OLD) return insn + k;
    return 0;
}

static void SetEffectCap(DWORD n)
{
    for (DWORD a : g_BoundImm) Write32(a, n);
    Write32(EF_BYTE_BOUND, n * EF_SIZE);
    Write32(EF_UNLOAD_COUNT, n - EF_DLC_FIRST);
    // name set: 2 x slots, only while empty
    DWORD mapCap = n * 2 > EF_MAP_OLD_CAP ? n * 2 : EF_MAP_OLD_CAP;
    if (g_MapSlots && Read32(EF_MAP + 0xC) == 0 && mapCap != Read32(EF_MAP + 4))
    {
        for (DWORD i = 0; i < mapCap; i++) g_MapSlots[i] = 0x7FFFFFFF;
        *(DWORD*)(EF_MAP + 8) = (DWORD)g_MapSlots;
        *(DWORD*)(EF_MAP + 4) = mapCap;
    }
    g_EfCap = n;
}

static void SetVfxCap(DWORD n)
{
    Write32(VX_UNLOAD_SLOT, n);
    Write32(VX_UNLOAD_PTR, (DWORD)g_Vx + n * VX_SIZE + 0x94);
    g_VxCap = n;
}

static void __cdecl FxLoadHook()
{
    if (g_Ef && g_EfFilled < g_EfCap) { FillFrom(g_Ef, EF_SIZE, g_EfFilled, g_EfCap, EF_OLD_BASE); g_EfFilled = g_EfCap; }
    if (g_Vx && g_VxFilled < g_VxCap) { FillFrom(g_Vx, VX_SIZE, g_VxFilled, g_VxCap, VX_OLD_BASE); g_VxFilled = g_VxCap; }
    Log("effects: %u effect slots at %08X, %u vfx slots at %08X ready", g_EfCap, (DWORD)g_Ef, g_VxCap, (DWORD)g_Vx);
    ((void(__cdecl*)())FN_FX_LOAD)();
}

static bool FxStarted() { return Read8(EF_LOADED_FLAG) != 0 || Read32(EF_COUNT) != 0 || Read32(VX_COUNT) != 0; }
static DWORD EfCap() { return g_EfCap; }
static DWORD EfGrow(DWORD want)
{
    if (!g_Ef || want <= g_EfCap || FxStarted()) return g_EfCap;
    if (want > EF_MAX) want = EF_MAX;
    if (!Commit(g_Ef, want * EF_SIZE)) return g_EfCap;
    SetEffectCap(want);
    return want;
}
static DWORD VxCap() { return g_VxCap; }
static DWORD VxGrow(DWORD want)
{
    if (!g_Vx || want <= g_VxCap || FxStarted()) return g_VxCap;
    if (want > VX_MAX) want = VX_MAX;
    if (!Commit(g_Vx, want * VX_SIZE)) return g_VxCap;
    SetVfxCap(want);
    return want;
}
static bool EfUsage(DWORD& used, DWORD& cap) { used = Read32(EF_COUNT); cap = g_EfCap ? g_EfCap : EF_OLD; return used != 0; }
static bool VxUsage(DWORD& used, DWORD& cap) { used = Read32(VX_COUNT); cap = g_VxCap ? g_VxCap : VX_OLD; return used != 0; }

static void InstallEffectTables()
{
    DWORD ne = (DWORD)IniInt("Effects", "Effects", 1024), nv = (DWORD)IniInt("Effects", "VFX", 1024);
    if (ne > EF_MAX) ne = EF_MAX;
    if (nv > VX_MAX) nv = VX_MAX;
    AddUsage("effects (slots used incl. DLC gaps)", EfUsage);
    AddUsage("vfx", VxUsage);
    if (ne <= EF_OLD && nv <= VX_OLD) { Log("  effects: vanilla (675 effects, 600 vfx)"); return; }
    if (ne < EF_OLD) ne = EF_OLD;
    if (nv < VX_OLD) nv = VX_OLD;
    if (!CheckOps("effects", EF_OPS, COUNT(EF_OPS)) || !CheckOps("vfx", VX_OPS, COUNT(VX_OPS))) return;
    bool ok = CallTarget(FX_LOAD_CALL) == FN_FX_LOAD && Read32(EF_BYTE_BOUND) == EF_OLD * EF_SIZE
              && Read32(EF_UNLOAD_COUNT) == EF_OLD - EF_DLC_FIRST && Read32(VX_UNLOAD_SLOT) == VX_OLD
              && Read32(EF_MAP + 4) == EF_MAP_OLD_CAP;
    for (size_t i = 0; i < COUNT(EF_BOUNDS); i++) ok = ok && (g_BoundImm[i] = BoundImm(EF_BOUNDS[i])) != 0;
    if (!ok || FxStarted())
    {
        Log("  effects: unexpected code / data or tables in use -- NOT moved");
        return;
    }
    g_Ef = Reserve(EF_MAX * EF_SIZE, EF_SIZE);
    g_Vx = Reserve(VX_MAX * VX_SIZE, VX_SIZE);
    g_MapSlots = (DWORD*)TableAlloc(EF_MAX * 2 * 4, 4);
    if (!g_Ef || !g_Vx || !g_MapSlots || !Commit(g_Ef, ne * EF_SIZE) || !Commit(g_Vx, nv * VX_SIZE))
    {
        Log("  effects: allocation failed -- NOT moved");
        return;
    }
    MoveOps(EF_OPS, COUNT(EF_OPS), EF_OLD_BASE, (DWORD)g_Ef);
    MoveOps(VX_OPS, COUNT(VX_OPS), VX_OLD_BASE, (DWORD)g_Vx);
    SetEffectCap(ne);
    SetVfxCap(nv);
    Write32(FX_LOAD_CALL + 1, (DWORD)FxLoadHook - (FX_LOAD_CALL + 5));
    AddAuto("effects", EfGrow, EfCap, EF_MAX);
    AddAuto("vfx", VxGrow, VxCap, VX_MAX);
    Log("  effects: %u -> %u at 0x%08X (%u operands, %u bounds, unload, name set %u); vfx: %u -> %u at 0x%08X (%u operands, unload)",
        EF_OLD, ne, (DWORD)g_Ef, (unsigned)COUNT(EF_OPS), (unsigned)COUNT(EF_BOUNDS) + 1, Read32(EF_MAP + 4),
        VX_OLD, nv, (DWORD)g_Vx, (unsigned)COUNT(VX_OPS));
}

// ---- explosion damage targets ------------------------------------------------------------
// FUN_005913F0 (explosion damage, called from 0x00593308 / 0x00593DFB / 0x005944FB, ecx + edx + 5 stack
// args, caller cleans) gets its targets from FUN_005905C0 (only caller 0x00591440): AABB query
// FUN_0075C350(min, max, buf, 64, 0x2E, 0, 0) into a 64 x 8-byte handle array on FUN_005913F0's stack
// ([esp+0x154] / loop start [esp+0x150]), then appends the directly hit object if count < 64. A big
// radius (Nukamingo 100 m = 200 m box) fills the 64 with whatever is in the box and nearby peds / cars
// are never damaged. The query honours any max (its collector stops at the count).
// Raise: the 3 calls go through XqWrap, which puts an N-entry buffer on the stack right above the
// copied args (= the callee's [ebp+0x1C]; reentrant and thread-safe like the vanilla array); the two
// leas use [ebp+0x1C]; the query call passes max N; the append check compares with N.
static const DWORD XQ_FN = 0x005913F0, XQ_QUERY_FN = 0x005905C0, XQ_AABB_FN = 0x0075C350;
static const DWORD XQ_CALLS[] = { 0x00593308, 0x00593DFB, 0x005944FB };
static const DWORD XQ_LEA_A = 0x00591422, XQ_LEA_B = 0x005914C0;   // lea eax,[esp+0x154] / lea ecx,[esp+0x150]
static const DWORD XQ_QUERY_CALL = 0x005906F0, XQ_QUERY_CAP = 0x005906A5;  // 6A 2E 6A 40
static const DWORD XQ_APPEND = 0x00590864, XQ_APPEND_ON = 0x00590872, XQ_APPEND_OFF = 0x005908B4;
static const DWORD XQ_OLD = 64, XQ_MAX = 4096;
static DWORD g_XqN = XQ_OLD, g_XqBytes, g_XqPeak;

__declspec(naked) static void XqWrap()
{
    __asm {
        push ebp
        mov ebp, esp
        mov eax, g_XqBytes
    xq_probe:                          // touch every page of the buffer (stack guard page)
        cmp eax, 0x1000
        jbe xq_last
        sub esp, 0x1000
        test dword ptr [esp], eax
        sub eax, 0x1000
        jmp xq_probe
    xq_last:
        sub esp, eax
        test dword ptr [esp], eax
        push dword ptr [ebp + 0x18]
        push dword ptr [ebp + 0x14]
        push dword ptr [ebp + 0x10]
        push dword ptr [ebp + 0x0C]
        push dword ptr [ebp + 0x08]
        mov eax, XQ_FN
        call eax
        mov esp, ebp
        pop ebp
        ret
    }
}

__declspec(naked) static void XqQueryStub()
{
    __asm {
        push ebp                       // cdecl (min, max, buf, max count, 0x2E, 0, 0) -> eax = objects found
        mov ebp, esp
        push dword ptr [ebp + 0x20]
        push dword ptr [ebp + 0x1C]
        push dword ptr [ebp + 0x18]
        push g_XqN                     // instead of the pushed 64
        push dword ptr [ebp + 0x10]
        push dword ptr [ebp + 0x0C]
        push dword ptr [ebp + 0x08]
        mov eax, XQ_AABB_FN
        call eax
        cmp eax, g_XqPeak              // the peak is taken here: the filter after this call shrinks the list, so a
        jbe xq_np                      // query that was cut off at the limit would no longer look full
        mov g_XqPeak, eax
    xq_np:
        mov esp, ebp
        pop ebp
        ret
    }
}

__declspec(naked) static void XqAppendStub()
{
    __asm {
        mov ecx, dword ptr [esi]
        mov edx, dword ptr [ebp + 0x0C]
        test edx, edx
        je xq_off
        cmp ecx, g_XqN
        jae xq_off
        push XQ_APPEND_ON
        ret
    xq_off:
        push XQ_APPEND_OFF
        ret
    }
}

// Fixed at the ini value, vanilla by default (it doesn't grow while playing). The engine's work grows with the
// square of the count, so it is only raised by hand, for mods with very large explosions.
static bool XqUsage(DWORD& used, DWORD& cap) { used = g_XqPeak; cap = g_XqN; return used != 0; }

static void InstallExplosionTargets()
{
    DWORD n = (DWORD)IniInt("Effects", "ExplosionTargets", XQ_OLD);
    if (n > XQ_MAX) n = XQ_MAX;
    AddUsage("explosion targets (most in one explosion)", XqUsage);
    if (n <= XQ_OLD) { Log("  explosion targets: vanilla %u", XQ_OLD); return; }
    static const BYTE leaA[] = { 0x8D, 0x84, 0x24, 0x54, 0x01, 0x00, 0x00 }, leaB[] = { 0x8D, 0x8C, 0x24, 0x50, 0x01, 0x00, 0x00 };
    static const BYTE cap[] = { 0x6A, 0x2E, 0x6A, 0x40 };
    static const BYTE app[] = { 0x8B, 0x55, 0x0C, 0x85, 0xD2, 0x74, 0x49, 0x8B, 0x0E, 0x83, 0xF9, 0x40, 0x73, 0x42 };
    bool ok = Matches(XQ_LEA_A, leaA, sizeof(leaA)) && Matches(XQ_LEA_B, leaB, sizeof(leaB))
              && Matches(XQ_QUERY_CAP, cap, sizeof(cap)) && Matches(XQ_APPEND, app, sizeof(app))
              && CallTarget(XQ_QUERY_CALL) == XQ_AABB_FN && CallTarget(0x00591440) == XQ_QUERY_FN;
    for (DWORD a : XQ_CALLS) ok = ok && CallTarget(a) == XQ_FN;
    if (!ok) { Log("  explosion targets: unexpected code -- NOT raised"); return; }
    g_XqN = n;
    g_XqBytes = (n * 8 + 15) & ~15u;
    static const BYTE newA[] = { 0x8D, 0x45, 0x1C, 0x90, 0x90, 0x90, 0x90 }, newB[] = { 0x8D, 0x4D, 0x1C, 0x90, 0x90, 0x90, 0x90 };
    WriteCode(XQ_LEA_A, newA, sizeof(newA));
    WriteCode(XQ_LEA_B, newB, sizeof(newB));
    Write32(XQ_QUERY_CALL + 1, (DWORD)XqQueryStub - (XQ_QUERY_CALL + 5));
    WriteJmp(XQ_APPEND, XqAppendStub, sizeof(app));
    for (DWORD a : XQ_CALLS) Write32(a + 1, (DWORD)XqWrap - (a + 5));
    Log("  explosion targets: %u -> %u per explosion (stack buffer %u bytes, 3 calls, 2 leas, query max, append check)",
        XQ_OLD, n, g_XqBytes);
}

// ---- decals (tyre marks, bullet holes, blood) ------------------------------------------------
// Pool: a renderer factory record at 0x0474AAA8: +0x10 object size 0xE0, +0x14 init FUN_00E75340, +0x1C capacity, then
//   used / peak / free list / memory. FUN_00E2AF00 adds up size x capacity of all factories, allocates that and runs the
//   inits, so a bigger capacity set before it is all the pool needs. With one free slot left FUN_00E758D0 removes the
//   oldest decal.
// Drawing: every visible decal is a 16-byte entry in ONE list (static 0x060FDC80, 0x200 entries), filled by FUN_00E6DB30 /
//   FUN_00E6DB90 (from worker threads) / FUN_00E6DD10 and clamped by FUN_00E6D6D0; a full list drops decals for that frame.
//   The sort and the draw loop (FUN_004CB600) go by the count, in batches of up to 0x100.
// Each decal also takes one of the 2048 entries of the handle map at 0x060A3010. When that is full a new decal has no handle
//   (FUN_00E5A290 -> 0xFFFF, FUN_00E5A900 and FUN_00E5A350 do nothing): it cannot be removed early by its owner, only by age.
static const DWORD DECAL_CAP = 0x0474AAC4, DECAL_USED = 0x0474AAC8, DECAL_MEMORY = 0x0474AAD8, DECAL_SIZE = 0x0474AAB8;
static const DWORD DECAL_OLD = 0x100, DECAL_LIST_OLD = 0x200, DECAL_MAX = 4096;
static const Op DECAL_LIST = {0x00E6E556, 0x060FDC80};          // the constructor's list address
static const DWORD DECAL_LIST_N[] = {0x00E6D70E, 0x00E6D71A, 0x00E6DB48, 0x00E6DBA9, 0x00E6DBBD, 0x00E6DBC4, 0x00E6DBD0, 0x00E6DD3F};

static bool DecalUsage(DWORD& used, DWORD& cap) { used = Read32(DECAL_USED); cap = Read32(DECAL_CAP); return Read32(DECAL_MEMORY) != 0; }

static void InstallDecals()
{
    DWORD n = (DWORD)IniInt("Effects", "Decals", 1536);
    if (n > DECAL_MAX) n = DECAL_MAX;
    AddUsage("decals", DecalUsage, false, WARN_NEVER);
    if (n <= DECAL_OLD) { Log("  decals: vanilla %u", DECAL_OLD); return; }
    bool ok = Read32(DECAL_CAP) == DECAL_OLD && Read32(DECAL_SIZE) == 0xE0 && CheckOps("decals", &DECAL_LIST, 1);
    for (DWORD a : DECAL_LIST_N) ok = ok && Read32(a) == DECAL_LIST_OLD;
    if (!ok || Read32(DECAL_MEMORY)) { Log("  decals: unexpected code / data or pool in use -- NOT raised"); return; }
    DWORD list = n > DECAL_LIST_OLD ? n : DECAL_LIST_OLD;
    BYTE* mem = TableAlloc(list * 0x10, 0x10);
    if (!mem) { Log("  decals: allocation failed -- NOT raised"); return; }
    Write32(DECAL_LIST.at, (DWORD)mem);
    for (DWORD a : DECAL_LIST_N) Write32(a, list);
    Write32(DECAL_CAP, n);
    Log("  decals: %u -> %u, draw list %u -> %u at 0x%08X", DECAL_OLD, n, DECAL_LIST_OLD, list, (DWORD)mem);
}

void InstallEffects()
{
    InstallExplosions();
    InstallEffectTables();
    InstallExplosionTargets();
    InstallDecals();
}
