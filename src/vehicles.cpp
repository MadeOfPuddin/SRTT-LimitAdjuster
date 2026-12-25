// vehicles.cpp -- vehicle table
//
// The vehicle info table holds 132 (0x84) slots x 0xB80 at 0x05BCFD50 (base game 0..103, DLC
// 104..120, added cars 121+). Moved to [Vehicles] Slots (132..256): 44
// operands in 0x00AC08F2..0x00AC2ED5 (all in the vehicle-info module), 28 slot bounds "0x84"
// (imm32, one in FUN_00AAE950) and 2 byte bounds "0x84 * 0xB80". The base pointer is handed to
// FUN_00AC8970(base, count*, variants*) by FUN_00AC1140; that call (0x00AC115E) is redirected:
// the new slots are initialised like the static constructor 0x0100D510 does for the old table
// (that one and the old table are left alone -- Steam CEG), then the new table is passed on.
// 256 is the maximum: slots are u16 everywhere, but FUN_00ACD530 collects at most 132 added
// names per pass (stack buffer), so slots past 252 can't be filled anyway.
// content_vehicles.cpp reads the slot count from the bound at 0x00AC0976.
// [Auto] "vehicles" (2026-10-12): the loader counts the slots the cars take (max(121, 104 + DLC
// cars) + main cars past the vanilla 104); the bounds grow up to 256 before the table is set.
//
// EXTERNALIZED VEHICLE COMPONENTS (2026-10-11): FUN_005D3AC0
// loads vehicles_preload's externalized_components (always_loaded_veh + .cvcomp/.gvcomp + pegs:
// wheels, ...) whole into two fixed pools. CPU: buffer = FUN_005D3E00(0x10000, 1, 0x80)
// (aligned CRT malloc, push at 0x005D3AE7), pool object 0x0489CD1C (+0x38 buffer, +0x3C size =
// "mov [0x0489CD58], 0x10000" at 0x005D3B3C, +0x44 used). GPU: buffer = FUN_005D3E00(0x902000, 0,
// 0x80) (push 0x005D3AF7), handed to the pool object *(0x0489CD6C) by its init (vtable +0x90,
// push 0x902000 at 0x005D3B9B). Too small = the whole load fails silently and the first car
// with a wheel crashes. [Vehicles] ExternalizedCpuKB / GpuKB.
// Same code page as the containers pool sizes (customization.cpp).

#include "common.h"

static const Op VT_OPS[] = {
    {0x00AC08F2, 0x05BD05C4}, {0x00AC08FB, 0x05BCFD70}, {0x00AC0907, 0x05BCFD78}, {0x00AC093F, 0x05BCFD50},
    {0x00AC094E, 0x05BCFD78}, {0x00AC098D, 0x05BD05C4}, {0x00AC0996, 0x05BCFD50}, {0x00AC09B9, 0x05BD05C4},
    {0x00AC09C2, 0x05BCFD50}, {0x00AC09F9, 0x05BD05C4}, {0x00AC0A02, 0x05BCFD50}, {0x00AC0A39, 0x05BD05C4},
    {0x00AC0A42, 0x05BCFD50}, {0x00AC0B4A, 0x05BD05C4}, {0x00AC0B53, 0x05BCFD50}, {0x00AC0C1D, 0x05BCFD50},
    {0x00AC0C74, 0x05BCFD50}, {0x00AC0CBD, 0x05BD05C4}, {0x00AC0DEA, 0x05BD05C4}, {0x00AC0DF3, 0x05BCFD50},
    {0x00AC1058, 0x05BD05C4}, {0x00AC1061, 0x05BCFD50}, {0x00AC150A, 0x05BD05C4}, {0x00AC1513, 0x05BCFD50},
    {0x00AC1565, 0x05BD05C4}, {0x00AC156E, 0x05BCFD50}, {0x00AC16A2, 0x05BD05C4}, {0x00AC16AD, 0x05BCFD68},
    {0x00AC16F3, 0x05BD05C4}, {0x00AC1709, 0x05BCFD68}, {0x00AC176A, 0x05BD05C4}, {0x00AC1777, 0x05BCFD50},
    {0x00AC193F, 0x05BD05C4}, {0x00AC1948, 0x05BCFD50}, {0x00AC1A00, 0x05BD05C4}, {0x00AC1A0D, 0x05BCFD50},
    {0x00AC1AAF, 0x05BD05C4}, {0x00AC1ABC, 0x05BCFD50}, {0x00AC1C20, 0x05BD05C4}, {0x00AC1C2D, 0x05BCFD50},
    {0x00AC1CE2, 0x05BD05C4}, {0x00AC1CEF, 0x05BCFD50}, {0x00AC2ECC, 0x05BD05C4}, {0x00AC2ED5, 0x05BCFD50},
};
static const DWORD VT_BOUNDS[] = {   // imm32 = 0x84 (slot count)
    0x00AC0976, 0x00AC09A5, 0x00AC09E5, 0x00AC0A25, 0x00AC0B36, 0x00AC0C35,
    0x00AC0C8C, 0x00AC0CA6, 0x00AC0DD6, 0x00AC1044, 0x00AC1097, 0x00AC14F6,
    0x00AC1551, 0x00AC157D, 0x00AC16D8, 0x00AC1752, 0x00AC1860, 0x00AC192A,
    0x00AC19E6, 0x00AC1A97, 0x00AC1C06, 0x00AC1CCA, 0x00AC2EB5, 0x00AC89ED,
    0x00ACA66C, 0x00ACD4A9, 0x00ACD8C4, 0x00AAE95F,
};
static const DWORD VT_BYTE_BOUNDS[] = { 0x00AC0925, 0x00AC16BC };   // imm32 = 0x84 * 0xB80
static const DWORD VT_OLD_BASE = 0x05BCFD50, VT_ENTRY = 0xB80, VT_OLD = 0x84, VT_MAX = 256;
static const DWORD CALL_SET_TABLE = 0x00AC115E;  // FUN_00AC1140 -> FUN_00AC8970(base, count*, variants*)
static const DWORD FN_SET_TABLE = 0x00AC8970;
static const DWORD FN_INIT_ENTRY = 0x00AC0E90;   // thiscall, the static constructor's per-slot init

static BYTE* g_VehTable;
static DWORD g_Slots;
static DWORD* g_VehCount;

typedef void (__thiscall* InitEntryFn)(void*);
typedef void (__cdecl* SetTableFn)(void*, void*, void*);

static void __cdecl HookSetTable(void* oldBase, void* count, void* variants)
{
    for (DWORD i = 0; i < g_Slots; i++)
        ((InitEntryFn)FN_INIT_ENTRY)(g_VehTable + i * VT_ENTRY);
    ((SetTableFn)FN_SET_TABLE)(g_VehTable, count, variants);
    g_VehCount = (DWORD*)count;
    Log("vehicle table: %u slots at %08X (was %u at %08X)", g_Slots, (DWORD)g_VehTable, VT_OLD, (DWORD)oldBase);
}

// [Auto] (2026-10-12): the buffer always holds VT_MAX slots; growing rewrites the bounds only,
// before FUN_00AC1140 hands the table to the game (the set-table hook stores the count pointer)
static DWORD VehicleCap() { return g_Slots; }
static DWORD VehicleGrow(DWORD want)
{
    if (!g_VehTable || g_VehCount || want <= g_Slots) return g_Slots;
    if (want > VT_MAX) want = VT_MAX;
    for (DWORD a : VT_BOUNDS)
        Write32(a, want);
    for (DWORD a : VT_BYTE_BOUNDS)
        Write32(a, want * VT_ENTRY);
    g_Slots = want;
    return want;
}

static bool VehicleUsage(DWORD& used, DWORD& cap)
{
    if (!g_VehCount || !Readable((DWORD)g_VehCount, 4)) return false;
    used = *g_VehCount;
    cap = g_Slots;
    return used != 0 && used <= 0x10000;
}

static void InstallVehicleTable()
{
    DWORD n = (DWORD)IniInt("Vehicles", "Slots", 256);
    if (n > VT_MAX) n = VT_MAX;
    if (n <= VT_OLD)
    {
        Log("  vehicle table: vanilla %u slots", VT_OLD);
        return;
    }
    if (!CheckOps("vehicle table", VT_OPS, COUNT(VT_OPS)))
        return;
    for (DWORD a : VT_BOUNDS)
        if (Read32(a) != VT_OLD)
        {
            Log("  vehicle table: bound %08X = 0x%X, expected 0x84 -- NOT raised", a, Read32(a));
            return;
        }
    for (DWORD a : VT_BYTE_BOUNDS)
        if (Read32(a) != VT_OLD * VT_ENTRY)
        {
            Log("  vehicle table: bound %08X != 0x5EE00 -- NOT raised", a);
            return;
        }
    BYTE* c = (BYTE*)CALL_SET_TABLE;
    if (c[0] != 0xE8 || CALL_SET_TABLE + 5 + *(int*)(c + 1) != FN_SET_TABLE)
    {
        Log("  vehicle table: unexpected code at %08X -- NOT raised", CALL_SET_TABLE);
        return;
    }
    g_VehTable = TableAlloc(VT_MAX * VT_ENTRY, VT_ENTRY);
    if (!g_VehTable)
    {
        Log("  vehicle table: could not allocate %u bytes -- NOT raised", VT_MAX * VT_ENTRY);
        return;
    }
    g_Slots = n;
    MoveOps(VT_OPS, COUNT(VT_OPS), VT_OLD_BASE, (DWORD)g_VehTable);
    for (DWORD a : VT_BOUNDS)
        Write32(a, n);
    for (DWORD a : VT_BYTE_BOUNDS)
        Write32(a, n * VT_ENTRY);
    Write32(CALL_SET_TABLE + 1, (DWORD)HookSetTable - (CALL_SET_TABLE + 5));
    AddUsage("vehicles", VehicleUsage);
    AddAuto("vehicles", VehicleGrow, VehicleCap, VT_MAX);
    Log("  vehicle table: %u -> %u slots at 0x%08X (%u operands, %u bounds, set-table call 0x%08X)", VT_OLD, n,
        (DWORD)g_VehTable, (unsigned)COUNT(VT_OPS), (unsigned)(COUNT(VT_BOUNDS) + COUNT(VT_BYTE_BOUNDS)), CALL_SET_TABLE);
}

// ---- externalized vehicle components pools ----------------------------------------------
static const DWORD VC_CPU_PUSH = 0x005D3AE7, VC_CPU_MOV = 0x005D3B3C, VC_GPU_PUSH = 0x005D3AF7, VC_GPU_INIT = 0x005D3B9B;
static const BYTE BYTES_VC_CPU_PUSH[] = {0x68, 0x00, 0x00, 0x01, 0x00};
static const BYTE BYTES_VC_CPU_MOV[] = {0xC7, 0x05, 0x58, 0xCD, 0x89, 0x04, 0x00, 0x00, 0x01, 0x00};
static const BYTE BYTES_VC_GPU_PUSH[] = {0x68, 0x00, 0x20, 0x90, 0x00};
static const DWORD VC_CPU_OLD = 0x10000, VC_GPU_OLD = 0x902000;
static const DWORD VC_CPU_POOL = 0x0489CD1C, VC_GPU_POOL_PTR = 0x0489CD6C;

static bool VcPool(DWORD obj, DWORD& used, DWORD& cap)
{
    if (!Readable(obj, 0x48)) return false;
    cap = Read32(obj + 0x3C);
    used = Read32(obj + 0x44);
    return cap != 0 && used <= cap;
}
static bool VcCpuUsage(DWORD& used, DWORD& cap) { return VcPool(VC_CPU_POOL, used, cap); }
static bool VcGpuUsage(DWORD& used, DWORD& cap) { return VcPool(Read32(VC_GPU_POOL_PTR), used, cap); }

static DWORD VcSize(const char* key, DWORD defKB, DWORD old, DWORD maxSize)
{
    DWORD size = (DWORD)IniInt("Vehicles", key, defKB) * 1024;
    if (size < old) size = old;
    if (size > maxSize) size = maxSize;
    return (size + 0xFFF) & ~0xFFFu;
}

// [Auto] (bytes, from the loader's merged externalized_components): only before FUN_005D3AC0 has
// set the pools up (cpu pool buffer +0x38 = 0x0489CD54 still 0); both operands of a pool change
static const DWORD VC_CPU_MAX = 0x1000000, VC_GPU_MAX = 0x8000000;
static DWORD VcCpuCap() { return Read32(VC_CPU_PUSH + 1); }
static DWORD VcGpuCap() { return Read32(VC_GPU_PUSH + 1); }
static DWORD VcGrow(DWORD want, DWORD push, DWORD second, DWORD max)
{
    DWORD cur = Read32(push + 1);
    if (want <= cur || Read32(VC_CPU_POOL + 0x38) != 0) return cur;
    want = (want + 0xFFF) & ~0xFFFu;
    if (want > max) want = max;
    Write32(push + 1, want);
    Write32(second, want);
    return want;
}
static DWORD VcCpuGrow(DWORD want) { return VcGrow(want, VC_CPU_PUSH, VC_CPU_MOV + 6, VC_CPU_MAX); }
static DWORD VcGpuGrow(DWORD want) { return VcGrow(want, VC_GPU_PUSH, VC_GPU_INIT + 1, VC_GPU_MAX); }

static void InstallVehicleComponents()
{
    DWORD cpu = VcSize("ExternalizedCpuKB", 256, VC_CPU_OLD, VC_CPU_MAX);
    DWORD gpu = VcSize("ExternalizedGpuKB", 16384, VC_GPU_OLD, VC_GPU_MAX);
    AddUsage("vehicle components cpu", VcCpuUsage, true);
    AddUsage("vehicle components gpu", VcGpuUsage, true);
    if (!Matches(VC_CPU_PUSH, BYTES_VC_CPU_PUSH, sizeof BYTES_VC_CPU_PUSH)
        || !Matches(VC_CPU_MOV, BYTES_VC_CPU_MOV, sizeof BYTES_VC_CPU_MOV)
        || !Matches(VC_GPU_PUSH, BYTES_VC_GPU_PUSH, sizeof BYTES_VC_GPU_PUSH)
        || !Matches(VC_GPU_INIT, BYTES_VC_GPU_PUSH, sizeof BYTES_VC_GPU_PUSH))
    {
        Log("  vehicle components: unexpected bytes at 0x%08X..0x%08X -- pools left vanilla", VC_CPU_PUSH, VC_GPU_INIT);
        return;
    }
    AddAuto("vehicle components cpu", VcCpuGrow, VcCpuCap, VC_CPU_MAX);
    AddAuto("vehicle components gpu", VcGpuGrow, VcGpuCap, VC_GPU_MAX);
    if (cpu == VC_CPU_OLD && gpu == VC_GPU_OLD)
    {
        Log("  vehicle components: vanilla pools (cpu 64 KB, gpu %u KB)", VC_GPU_OLD / 1024);
        return;
    }
    Write32(VC_CPU_PUSH + 1, cpu);
    Write32(VC_CPU_MOV + 6, cpu);
    Write32(VC_GPU_PUSH + 1, gpu);
    Write32(VC_GPU_INIT + 1, gpu);
    Log("  vehicle components: cpu %u -> %u KB, gpu %u -> %u KB (pushes 0x%08X / 0x%08X, size 0x%08X, init 0x%08X)",
        VC_CPU_OLD / 1024, cpu / 1024, VC_GPU_OLD / 1024, gpu / 1024, VC_CPU_PUSH, VC_GPU_PUSH, VC_CPU_MOV, VC_GPU_INIT);
}

// ---- vehicle stream slots (2026-10-15) ----------------------------------------------------------
// FUN_005D42D0 (PC branch, platform 0): every streamed vehicle container (cpu + gpu + 0x80 per prim) must fit ONE
// slot of the "Vehicle slots" allocator (20 x {cpu 2 MB, gpu 0}); FUN_00DDB4F0 -> FUN_00DDAF50 finds none for a bigger
// one and returns 0 silently -> the stream fails and the vehicle object is deleted ~10-20 ms after spawning (seen
// with 107,273 + 2,013,440 bytes). The slot size is esi = 0x200000 (0x005D5347), which ALSO sizes the 25
// "Character slots" GPU (entry {0x14000, esi, 25}, the layout-5 split 25 x esi at 0x005D56ED); totals: vehicles
// [esp+0x10] = 0x2800000 (0x005D535E, 20 x), character GPU eax = 0x3200000 (0x005D5351, 25 x); tuning shop "Vehicle
// Fully Cust slots" esi = 0x400000 total / eax = 0x200000 per slot (0x005D58E8 / 0x005D58ED). All five imm32s follow
// [Vehicles] VehicleSlotKB (master blocks are CRT allocations sized from them). Not in CEG windows (checked 10-15).
static const DWORD VS_SLOT = 0x005D5347, VS_CHAR_GPU = 0x005D5351, VS_VEH_TOTAL = 0x005D535E;
static const DWORD VS_FC_TOTAL = 0x005D58E8, VS_FC_SLOT = 0x005D58ED;
static const BYTE BYTES_VS_SLOT[] = {0xBE, 0x00, 0x00, 0x20, 0x00};                          // mov esi, 0x200000
static const BYTE BYTES_VS_CHAR_GPU[] = {0xB8, 0x00, 0x00, 0x20, 0x03};                      // mov eax, 0x3200000
static const BYTE BYTES_VS_VEH_TOTAL[] = {0xC7, 0x44, 0x24, 0x10, 0x00, 0x00, 0x80, 0x02};   // mov [esp+0x10], 0x2800000
static const BYTE BYTES_VS_FC_TOTAL[] = {0xBE, 0x00, 0x00, 0x40, 0x00};                      // mov esi, 0x400000
static const BYTE BYTES_VS_FC_SLOT[] = {0xB8, 0x00, 0x00, 0x20, 0x00};                       // mov eax, 0x200000
static const DWORD VS_OLD = 0x200000, VS_MAX = 0x800000;

static void VsWrite(DWORD s)
{
    Write32(VS_SLOT + 1, s);
    Write32(VS_CHAR_GPU + 1, 25 * s);
    Write32(VS_VEH_TOTAL + 4, 20 * s);
    Write32(VS_FC_TOTAL + 1, 2 * s);
    Write32(VS_FC_SLOT + 1, s);
}
static DWORD VsRound(DWORD s)
{
    if (s < VS_OLD) s = VS_OLD;
    if (s > VS_MAX) s = VS_MAX;
    return (s + 0xFFFF) & ~0xFFFFu;
}
// [Auto] (bytes, from the loader: the biggest vehicle container's cpu + gpu + 0x80 per prim): FUN_005D42D0 runs from
// FUN_005D3AC0 (0x005D3DB8) after that has set the component pools up -> same guard as VcGrow
static DWORD VsCap() { return Read32(VS_SLOT + 1); }
static DWORD VsGrow(DWORD want)
{
    DWORD cur = Read32(VS_SLOT + 1);
    if (want <= cur || Read32(VC_CPU_POOL + 0x38) != 0) return cur;
    VsWrite(VsRound(want));
    return Read32(VS_SLOT + 1);
}

static void InstallVehicleSlots()
{
    DWORD s = VsRound((DWORD)IniInt("Vehicles", "VehicleSlotKB", 3072) * 1024);
    if (!Matches(VS_SLOT, BYTES_VS_SLOT, sizeof BYTES_VS_SLOT) || !Matches(VS_CHAR_GPU, BYTES_VS_CHAR_GPU, sizeof BYTES_VS_CHAR_GPU)
        || !Matches(VS_VEH_TOTAL, BYTES_VS_VEH_TOTAL, sizeof BYTES_VS_VEH_TOTAL)
        || !Matches(VS_FC_TOTAL, BYTES_VS_FC_TOTAL, sizeof BYTES_VS_FC_TOTAL) || !Matches(VS_FC_SLOT, BYTES_VS_FC_SLOT, sizeof BYTES_VS_FC_SLOT))
    {
        Log("  vehicle slots: unexpected bytes in FUN_005D42D0 -- left at %u KB", VS_OLD / 1024);
        return;
    }
    AddAuto("vehicle slot", VsGrow, VsCap, VS_MAX);
    if (s == VS_OLD)
    {
        Log("  vehicle slots: vanilla %u KB per vehicle (cpu + gpu)", VS_OLD / 1024);
        return;
    }
    VsWrite(s);
    Log("  vehicle slots: %u -> %u KB per vehicle (cpu + gpu; 20 slots %u MB, tuning shop 2 slots; character slot gpu follows: 25 x %u KB)",
        VS_OLD / 1024, s / 1024, 20 * s / 0x100000, s / 1024);
}

void InstallVehicles()
{
    InstallVehicleTable();
    InstallVehicleComponents();
    InstallVehicleSlots();
}
