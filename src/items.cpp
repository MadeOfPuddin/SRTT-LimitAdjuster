// items.cpp -- item preload memory, items_3d table, items_inventory lookup cap + its fixes
//
// ITEM PRELOAD: FUN_005D42D0 (memory setup, platform 0 = PC)
//   0x005D537A  C7 44 24 1C 00 00 0A 00   mov [esp+0x1c], 0xA0000   cpu size (640 KB)
//   0x005D5382  C7 44 24 24 00 00 CC 00   mov [esp+0x24], 0xCC0000  gpu size (12.75 MB)
//   Only the imm32s change. Allocator 7 = DAT_05F449F0[7]: outer +0x48 = cpu mempool
//   (vtable 0x011275CC), its +0x50 = gpu mempool (vtable 0x01120ACC); +0x3C size, +0x44 used.
//
// ITEMS_3D: FUN_00903D30 stores every items_3d <Item> in a static table, 430 (0x1AE) x 0xB8 at
//   0x059FD118 (count 0x059FD10C), and silently skips the rest. Live globals follow at
//   0x05A10630, so the table is MOVED to a buffer of [Items] Items3D entries: 29 code operands +
//   the cap at 0x00903DE2. The static initialiser 0x010060E0 is not patched (CEG): entries are
//   initialised here, +0x04 again by a mid hook at the start of the items load FUN_008F97E0
//   (0x05ED21E4 is set by another static initialiser after DllMain), which also re-asserts the cap.
//
// ITEMS_INVENTORY: the by-name lookup FUN_008DBAB0 stops at 110 (0x6E, "cmp edi,0x6E / jl" at
//   0x008DBB17); the parser FUN_008DB860 has no bound. The lookup is bounded by the live count
//   0x05912310 instead, with INV_FALLBACK as an extra ceiling (memory past the real
//   entries is used by other systems -- index ~2500 is not clean).
//   Fixes that keep failed allocations safe:
//   - items_inventory writer: Name allocation (FUN_00A73AF0, ret 0x008DB908) failed -> the entry
//     is not marked used (0x008DB926 "or [ebp],1" skipped), instead of a NULL-named live entry.
//   - weapons.xtbl writer FUN_00B821F0: FUN_00B81060 returned 0 (0x00B822C4) -> the slot is not
//     marked populated (jump to 0x00B822E0), instead of a nameless "ghost" weapon.
//   - pool release FUN_00DB95A0 called with NULL (0x00DB95DB, ecx = object) -> jump to its
//     epilogue 0x00DB9659 (after EnterCriticalSection, before the body): a no-op, not a crash.
//   The shared ~4.3 MB string pool behind those allocations is NOT raised (both tries
//   crashed).

#include "common.h"
#include "safetyhook.hpp"

// ---- item preload ---------------------------------------------------------------
static const DWORD ADDR_CPU_MOV = 0x005D537A;
static const DWORD ADDR_GPU_MOV = 0x005D5382;
static const BYTE BYTES_CPU_MOV[] = {0xC7, 0x44, 0x24, 0x1C, 0x00, 0x00, 0x0A, 0x00};
static const BYTE BYTES_GPU_MOV[] = {0xC7, 0x44, 0x24, 0x24, 0x00, 0x00, 0xCC, 0x00};
static const DWORD CPU_OLD = 0xA0000, GPU_OLD = 0xCC0000;
static const DWORD ALLOCATORS = 0x05F449F0;         // allocator registry, index = type
static const DWORD ITEM_PRELOAD = 7;
static const DWORD VT_CPU_POOL = 0x011275CC, VT_GPU_POOL = 0x01120ACC;

static DWORD SizeFromIni(const char* key, DWORD defKB, DWORD oldSize, DWORD maxSize)
{
    DWORD size = (DWORD)IniInt("Items", key, defKB) * 1024;
    if (size < oldSize) size = oldSize;
    if (size > maxSize) size = maxSize;
    return (size + 0xFFF) & ~0xFFFu;
}

// cpu / gpu pool of allocator 7: false while it doesn't exist (startup, other layouts)
static bool ReadPool(DWORD pool, DWORD vt, DWORD& used, DWORD& cap)
{
    if (!Readable(pool, 0x48) || Read32(pool) != vt) return false;
    cap = Read32(pool + 0x3C);
    used = Read32(pool + 0x44);
    return cap != 0;
}
static DWORD CpuPool()
{
    DWORD outer = Read32(ALLOCATORS + ITEM_PRELOAD * 4);
    return Readable(outer, 0x4C) ? Read32(outer + 0x48) : 0;
}
static bool CpuUsage(DWORD& used, DWORD& cap) { return ReadPool(CpuPool(), VT_CPU_POOL, used, cap); }
static bool GpuUsage(DWORD& used, DWORD& cap)
{
    DWORD inner = CpuPool();
    return Readable(inner, 0x54) && Read32(inner) == VT_CPU_POOL && ReadPool(Read32(inner + 0x50), VT_GPU_POOL, used, cap);
}

// [Auto] "item preload cpu" / "gpu" (bytes, 2026-10-20; loader: prim sums of items_preload_containers.asm_pc + 16 B
// alignment each = a safe over-estimate, only Permanent items load): grows the imm32s while FUN_005D42D0 hasn't run
// (same "setup done" test as the close-up pool below: vehicle component cpu pool buffer still 0).
static const DWORD CPU_MAX = 0x1000000, GPU_MAX = 0x4000000;
static const DWORD PRELOAD_SETUP_DONE = 0x0489CD1C + 0x38;
static DWORD PreloadCpuCap() { return Read32(ADDR_CPU_MOV + 4); }
static DWORD PreloadGpuCap() { return Read32(ADDR_GPU_MOV + 4); }
static DWORD PreloadGrow(DWORD at, DWORD want, DWORD max)
{
    DWORD cap = Read32(at);
    if (want <= cap || Read32(PRELOAD_SETUP_DONE)) return cap;
    if (want > max) want = max;
    want = (want + 0xFFF) & ~0xFFFu;
    Write32(at, want);
    return want;
}
static DWORD PreloadCpuGrow(DWORD want) { return PreloadGrow(ADDR_CPU_MOV + 4, want, CPU_MAX); }
static DWORD PreloadGpuGrow(DWORD want) { return PreloadGrow(ADDR_GPU_MOV + 4, want, GPU_MAX); }

static void InstallPreload()
{
    DWORD cpu = SizeFromIni("PreloadCpuKB", 1024, CPU_OLD, CPU_MAX);     // cap 16 MB
    DWORD gpu = SizeFromIni("PreloadGpuKB", 28672, GPU_OLD, GPU_MAX);    // cap 64 MB
    if (!Matches(ADDR_CPU_MOV, BYTES_CPU_MOV, sizeof BYTES_CPU_MOV) || !Matches(ADDR_GPU_MOV, BYTES_GPU_MOV, sizeof BYTES_GPU_MOV))
    {
        Log("  item preload: unexpected bytes at 0x%08X / 0x%08X -- sizes left vanilla", ADDR_CPU_MOV, ADDR_GPU_MOV);
        return;
    }
    if (cpu != CPU_OLD) Write32(ADDR_CPU_MOV + 4, cpu);
    if (gpu != GPU_OLD) Write32(ADDR_GPU_MOV + 4, gpu);
    AddUsage("item preload cpu", CpuUsage, true);
    AddUsage("item preload gpu", GpuUsage, true);
    AddAuto("item preload cpu", PreloadCpuGrow, PreloadCpuCap, CPU_MAX);
    AddAuto("item preload gpu", PreloadGpuGrow, PreloadGpuCap, GPU_MAX);
    Log("  item preload: cpu %u KB (vanilla %u), gpu %u KB (vanilla %u)", cpu / 1024, CPU_OLD / 1024, gpu / 1024, GPU_OLD / 1024);
}

// ---- failed container allocations (diagnostic) ----------------------------------------
static const DWORD ADDR_ALLOC_FAIL = 0x00DB76FB;    // 8B 4E 30 51 68 80 D7 24 01: ESI = container
static const BYTE BYTES_ALLOC_FAIL[] = {0x8B, 0x4E, 0x30, 0x51, 0x68, 0x80, 0xD7, 0x24, 0x01};
static SafetyHookMid g_FailHook;

static void AllocFailMid(SafetyHookContext& ctx)
{
    DWORD name = Readable(ctx.esi + 0x30, 4) ? Read32(ctx.esi + 0x30) : 0;
    char buf[80] = "?";
    if (Readable(name, 1)) _snprintf(buf, sizeof buf - 1, "%s", (const char*)name);
    DWORD cu = 0, cc = 0, gu = 0, gc = 0;
    CpuUsage(cu, cc);
    GpuUsage(gu, gc);
    Log("CONTAINER ALLOC FAILED: '%s' (container 0x%08X) -- no room in its allocator (item preload cpu %u/%u, gpu %u/%u)",
        buf, ctx.esi, cu, cc, gu, gc);
}

// ---- items_3d table move ------------------------------------------------------------
static const Op ITEM_OPS[] = {
    {0x00896F1C, 0x059FD118}, {0x008F98DC, 0x059FD14C}, {0x008F98E6, 0x059FD150}, {0x008F98FC, 0x059FD150},
    {0x008F9906, 0x059FD134}, {0x008F9915, 0x059FD150}, {0x008F9924, 0x059FD150}, {0x008F9935, 0x059FD14C},
    {0x008FA902, 0x059FD130}, {0x008FA959, 0x059FD130}, {0x008FA9E6, 0x059FD130}, {0x008FAA49, 0x059FD130},
    {0x008FC135, 0x059FD11C}, {0x008FC2E4, 0x059FD14C}, {0x008FC2F2, 0x059FD150}, {0x008FC308, 0x059FD150},
    {0x008FC312, 0x059FD134}, {0x008FC321, 0x059FD150}, {0x008FC330, 0x059FD150}, {0x008FC341, 0x059FD14C},
    {0x008FC39A, 0x059FD134}, {0x008FDB53, 0x059FD130}, {0x008FDC98, 0x059FD144}, {0x00903AB7, 0x059FD118},
    {0x00903C4D, 0x059FD118}, {0x00903C8A, 0x059FD118}, {0x00903DFC, 0x059FD118}, {0x00904402, 0x059FD130},
    {0x009044EA, 0x059FD130},
};
static const DWORD ITEM_TABLE = 0x059FD118, ITEM_COUNT = 0x059FD10C, ITEM_SIZE = 0xB8, ITEM_OLD = 0x1AE;
static const DWORD ADDR_ITEM_CAP = 0x00903DE2;      // imm32 of "cmp ebp, 0x1AE" at 0x00903DE0
static const DWORD INVALID_HASH = 0x05ED21E4;       // the game's "no hash" value
static const DWORD ADDR_ITEMS_LOAD = 0x008F97E0;    // FUN_008F97E0: items_inventory + items_3d load
static const BYTE BYTES_ITEMS_LOAD[] = {0x6A, 0xFF, 0x68, 0x28, 0x1B, 0xFE, 0x00, 0x64, 0xA1};

static BYTE* g_Items;
static DWORD g_ItemCap;
static SafetyHookMid g_ItemsLoadHook;
static bool g_ItemsFilled;

static const DWORD ITEM_MAX = 16384;               // reserved once; [Auto] grows within it
static void FillRange(DWORD from, DWORD to, bool hashOnly)
{
    DWORD inv = Read32(INVALID_HASH);
    for (DWORD i = from; i < to; i++)
    {
        BYTE* e = g_Items + i * ITEM_SIZE;
        *(DWORD*)(e + 0x04) = inv;
        if (!hashOnly) *(DWORD*)(e + 0x88) = *(DWORD*)(e + 0x8C) = 0xFFFFFFFF;
    }
}
static void FillEntries(bool hashOnly) { FillRange(0, g_ItemCap, hashOnly); }

static void InventoryLoadStart();

static void ItemsLoadMid(SafetyHookContext&)
{
    InventoryLoadStart();
    if (!g_Items)
        return;
    if (!g_ItemsFilled && Read32(ITEM_COUNT) == 0)
    {
        FillEntries(true);
        g_ItemsFilled = true;
        Log("items_3d: load starting, %u entries initialised (no-hash 0x%08X)", g_ItemCap, Read32(INVALID_HASH));
    }
    DWORD cap = Read32(ADDR_ITEM_CAP);
    if (cap != g_ItemCap)
    {
        Log("items_3d: cap at 0x%08X was changed to %u by another mod -- reset to %u", ADDR_ITEM_CAP, cap, g_ItemCap);
        Write32(ADDR_ITEM_CAP, g_ItemCap);
    }
}

static bool Items3DUsage(DWORD& used, DWORD& cap)
{
    used = Read32(ITEM_COUNT);
    cap = Read32(ADDR_ITEM_CAP);
    return used != 0;
}

// [Auto]: more entries before the items load (the table is empty until FUN_008F97E0 runs)
static DWORD Items3DCap() { return g_Items ? g_ItemCap : Read32(ADDR_ITEM_CAP); }
static DWORD Items3DGrow(DWORD want)
{
    if (!g_Items || want <= g_ItemCap || Read32(ITEM_COUNT) != 0) return Items3DCap();
    if (want > ITEM_MAX) want = ITEM_MAX;
    if (!VirtualAlloc(g_Items, want * ITEM_SIZE, MEM_COMMIT, PAGE_READWRITE)) return g_ItemCap;
    DWORD old = g_ItemCap;
    FillRange(old, want, false);             // as at install (the load hook refills +4 of all)
    g_ItemCap = want;
    Write32(ADDR_ITEM_CAP, want);
    return want;
}

static void InstallItems3D()
{
    DWORD cap = (DWORD)IniInt("Items", "Items3D", 2048);
    if (cap <= ITEM_OLD)
    {
        Log("  items_3d: Items3D=%u -> table left in place (430 entries)", cap);
        AddUsage("items_3d", Items3DUsage);
        return;
    }
    if (cap > ITEM_MAX) cap = ITEM_MAX;
    if (!CheckOps("items_3d", ITEM_OPS, COUNT(ITEM_OPS)))
        return;
    if (!Matches(ADDR_ITEM_CAP - 2, "\x81\xFD", 2) || Read32(ADDR_ITEM_CAP) != ITEM_OLD)
    {
        Log("  items_3d: unexpected cap at 0x%08X (%u) -- table NOT moved", ADDR_ITEM_CAP, Read32(ADDR_ITEM_CAP));
        return;
    }
    if (!Matches(ADDR_ITEMS_LOAD, BYTES_ITEMS_LOAD, sizeof BYTES_ITEMS_LOAD))
    {
        Log("  items_3d: unexpected bytes at 0x%08X -- table NOT moved", ADDR_ITEMS_LOAD);
        return;
    }
    if (Read32(ITEM_COUNT) != 0)
    {
        Log("  items_3d: table already holds %u entries -- NOT moved", Read32(ITEM_COUNT));
        return;
    }
    g_Items = TableAlloc(ITEM_MAX * ITEM_SIZE, ITEM_SIZE, false);
    if (g_Items && !VirtualAlloc(g_Items, cap * ITEM_SIZE, MEM_COMMIT, PAGE_READWRITE))
    {
        TableFree(g_Items);
        g_Items = nullptr;
    }
    if (!g_Items)
    {
        Log("  items_3d: could not allocate %u bytes -- NOT moved", cap * ITEM_SIZE);
        return;
    }
    g_ItemCap = cap;
    FillEntries(false);
    if (auto r = safetyhook::MidHook::create((void*)ADDR_ITEMS_LOAD, ItemsLoadMid))
        g_ItemsLoadHook = std::move(*r);
    else
    {
        Log("  items_3d: load hook failed (error %d) -- NOT moved", (int)r.error().type);
        TableFree(g_Items);
        g_Items = nullptr;
        return;
    }
    MoveOps(ITEM_OPS, COUNT(ITEM_OPS), ITEM_TABLE, (DWORD)g_Items);
    Write32(ADDR_ITEM_CAP, cap);
    AddUsage("items_3d", Items3DUsage);
    AddAuto("items_3d", Items3DGrow, Items3DCap, ITEM_MAX);
    Log("  items_3d: table moved 0x%08X -> 0x%08X, %u -> %u entries (%u operands + cap 0x%08X)",
        ITEM_TABLE, (DWORD)g_Items, ITEM_OLD, cap, (unsigned)COUNT(ITEM_OPS), ADDR_ITEM_CAP);
}

// ---- items_inventory table + lookup cap ------------------------------------------------
// TABLE (2026-10-10): 110 (0x6E) records x 0x34 at 0x05912340 (+0x30 bit 0 = used, +4 hash; live
//   count 0x05912310). Live globals follow at 0x059139A0, so it is MOVED to a buffer of
//   [Items] ItemsInventory (max 250: slot numbers are u8 in places, FUN_008DB800 / co-op message
//   0x00600423): 9 operands in FUN_008DB600 clear-all, FUN_008DB800 record->slot, FUN_008DB820
//   slot->record, FUN_008DB860 parser, FUN_008DBAB0 lookup by name, FUN_008DBB50 find by hash and
//   the save-load scan at 0x008DBEA0, their two loop end pointers (= end + 4) and the clear-all
//   byte bound 0x1658 at 0x008DB61A. The parser itself has no bound. The static initialiser
//   0x010046B0 (+4 = *0x05ED21E0 for each entry) is not patched (CEG): the new entries get the
//   same here and again at the start of the items load (FUN_008F97E0, as items_3d).
//   The only other 110 bound is the vanilla weapon framework unload (0x00B8265D, clears 94..109),
//   which content_weapons.cpp replaces. Other mods read the base from
//   the operand at 0x008DB806 and the slot count from 0x008DB61A / 0x34.
// LOOKUP: the by-name lookup FUN_008DBAB0 stops at 110 ("cmp edi,0x6E / jl" at 0x008DBB17). With
//   the table moved it scans the whole new table (unused entries are skipped by the used flag),
//   so init-time lookups also see items past the DLC slots. Without the move it is bounded by the
//   live count, with INV_FALLBACK as an extra ceiling (memory past the vanilla
//   table is used by other systems).
static const DWORD ADDR_INV_HOOKSITE = 0x008DBB17;  // 83 FF 6E 7C CC: cmp edi,0x6E / jl 0x008DBAE8
static const BYTE BYTES_INV_HOOKSITE[] = {0x83, 0xFF, 0x6E, 0x7C, 0xCC};
static const DWORD INV_LOOP_CONTINUE = 0x008DBAE8;
static const DWORD INV_LOOP_EXIT = 0x008DBB1C;
static const DWORD INV_LIVE_COUNT = 0x05912310;     // entries the parser wrote
static const DWORD INV_OLD = 110;
static const DWORD INV_TABLE = 0x05912340, INV_SIZE = 0x34, INV_MAX = 250;
static const DWORD INV_OLD_END4 = 0x0591399C;       // table end + 4 (loop end pointers)
static const DWORD ADDR_INV_BYTES = 0x008DB61A;     // cmp eax, 0x1658 (110 * 0x34) in FUN_008DB600
static const DWORD INV_NO_HASH = 0x05ED21E0;        // what the static initialiser stores at +4
static const Op INV_OPS[] = {
    {0x008DB612, 0x05912370}, {0x008DB806, 0x05912340}, {0x008DB829, 0x05912370}, {0x008DB835, 0x05912340},
    {0x008DB89E, 0x05912370}, {0x008DBAE4, 0x05912340}, {0x008DBB59, 0x05912344}, {0x008DBEA6, 0x05912344},
    {0x008DBECF, 0x05912340},
};
static const DWORD INV_END_OPS[] = { 0x008DBB74, 0x008DBEBF };   // = 0x0591399C
static const DWORD INV_FALLBACK = 500;             // lookup ceiling when the table could not be moved (clean up to ~600)
static DWORD g_InvCap = INV_OLD;
static DWORD g_InvMoved;                            // 1 = own table: the lookup scans all of it
static BYTE* g_Inv;
static DWORD g_InvSlots;
static bool g_InvFilled;

// replaces "cmp edi,0x6E / jl" (edi = loop index; eax is dead here on both paths)
__declspec(naked) static void InvLimitStub()
{
    __asm {
        cmp g_InvMoved, 0
        jne cap_only
        mov eax, INV_LIVE_COUNT
        cmp edi, dword ptr [eax]
        jge do_exit
    cap_only:
        cmp edi, g_InvCap
        jge do_exit
        mov eax, INV_LOOP_CONTINUE
        jmp eax
    do_exit:
        mov eax, INV_LOOP_EXIT
        jmp eax
    }
}

static bool InvUsage(DWORD& used, DWORD& cap)
{
    used = Read32(INV_LIVE_COUNT);
    cap = g_InvMoved ? g_InvSlots : INV_OLD;   // the table's real size (not the lookup ceiling)
    return used != 0;
}

static void FillInventory()
{
    DWORD h = Read32(INV_NO_HASH);
    for (DWORD i = 0; i < g_InvSlots; i++)
        *(DWORD*)(g_Inv + i * INV_SIZE + 4) = h;
}

static void InventoryLoadStart()
{
    if (g_Inv && !g_InvFilled && Read32(INV_LIVE_COUNT) == 0)
    {
        FillInventory();
        g_InvFilled = true;
        Log("items_inventory: load starting, %u entries initialised (no-hash 0x%08X)", g_InvSlots, Read32(INV_NO_HASH));
    }
}

// moves the table; false = left in place (logged)
static bool MoveInventory(DWORD n)
{
    if (!CheckOps("items_inventory", INV_OPS, COUNT(INV_OPS)))
        return false;
    for (DWORD a : INV_END_OPS)
        if (Read32(a) != INV_OLD_END4)
        {
            Log("  items_inventory: loop end 0x%08X = 0x%08X, expected 0x%08X -- table NOT moved", a, Read32(a), INV_OLD_END4);
            return false;
        }
    if (!Matches(ADDR_INV_BYTES - 1, "\x3D", 1) || Read32(ADDR_INV_BYTES) != INV_OLD * INV_SIZE)
    {
        Log("  items_inventory: unexpected clear-all bound at 0x%08X -- table NOT moved", ADDR_INV_BYTES);
        return false;
    }
    if (!g_ItemsLoadHook && !Matches(ADDR_ITEMS_LOAD, BYTES_ITEMS_LOAD, sizeof BYTES_ITEMS_LOAD))
    {
        Log("  items_inventory: unexpected bytes at 0x%08X -- table NOT moved", ADDR_ITEMS_LOAD);
        return false;
    }
    if (Read32(INV_LIVE_COUNT) != 0)
    {
        Log("  items_inventory: table already holds %u entries -- NOT moved", Read32(INV_LIVE_COUNT));
        return false;
    }
    g_Inv = TableAlloc(INV_MAX * INV_SIZE, INV_SIZE);
    if (!g_Inv)
    {
        Log("  items_inventory: could not allocate %u bytes -- NOT moved", INV_MAX * INV_SIZE);
        return false;
    }
    g_InvSlots = n;
    FillInventory();
    if (!g_ItemsLoadHook)
    {
        if (auto r = safetyhook::MidHook::create((void*)ADDR_ITEMS_LOAD, ItemsLoadMid))
            g_ItemsLoadHook = std::move(*r);
        else
        {
            Log("  items_inventory: load hook failed (error %d) -- NOT moved", (int)r.error().type);
            TableFree(g_Inv);
            g_Inv = nullptr;
            return false;
        }
    }
    MoveOps(INV_OPS, COUNT(INV_OPS), INV_TABLE, (DWORD)g_Inv);
    for (DWORD a : INV_END_OPS)
        Write32(a, (DWORD)g_Inv + n * INV_SIZE + 4);
    Write32(ADDR_INV_BYTES, n * INV_SIZE);
    Log("  items_inventory: table moved 0x%08X -> 0x%08X, %u -> %u slots (%u operands, 2 loop ends, clear-all bound)",
        INV_TABLE, (DWORD)g_Inv, INV_OLD, n, (unsigned)COUNT(INV_OPS));
    return true;
}

// [Auto] "items_inventory" (2026-10-12): the buffer holds INV_MAX slots; growing rewrites the loop
// ends, the clear-all bound and the lookup ceiling, only before the parser has written an entry
// (the parser itself has no bound: more entries than slots would run past the table)
static DWORD InvCapacity() { return g_InvSlots; }
static DWORD InvGrow(DWORD want)
{
    if (!g_Inv || !g_InvMoved || want <= g_InvSlots || Read32(INV_LIVE_COUNT) != 0) return g_InvSlots;
    if (want > INV_MAX) want = INV_MAX;
    for (DWORD a : INV_END_OPS)
        Write32(a, (DWORD)g_Inv + want * INV_SIZE + 4);
    Write32(ADDR_INV_BYTES, want * INV_SIZE);
    g_InvSlots = want;
    g_InvCap = want;
    FillInventory();
    return want;
}

static void InstallInventory()
{
    DWORD slots = (DWORD)IniInt("Items", "ItemsInventory", 250);
    if (slots > INV_MAX) slots = INV_MAX;
    if (slots <= INV_OLD)
    {
        Log("  items_inventory: vanilla (110)");
        return;
    }
    bool moved = MoveInventory(slots);
    if (!moved)
        Log("  items_inventory: table stays at 110 slots");
    if (!Matches(ADDR_INV_HOOKSITE, BYTES_INV_HOOKSITE, sizeof BYTES_INV_HOOKSITE))
    {
        Log("  items_inventory: unexpected bytes at 0x%08X -- lookup left at 110", ADDR_INV_HOOKSITE);
        return;
    }
    g_InvMoved = moved ? 1 : 0;
    g_InvCap = moved ? slots : INV_FALLBACK;
    BYTE jmp[5] = {0xE9};
    *(int*)(jmp + 1) = (int)((DWORD)&InvLimitStub - (ADDR_INV_HOOKSITE + 5));
    WriteCode(ADDR_INV_HOOKSITE, jmp, 5);
    AddUsage("items_inventory", InvUsage);
    if (moved)
        AddAuto("items_inventory", InvGrow, InvCapacity, INV_MAX);
    if (moved)
        Log("  items_inventory: lookup 110 -> the whole table (%u slots, stub at 0x%08X)", slots, ADDR_INV_HOOKSITE);
    else
        Log("  items_inventory: lookup %u -> live count, at most %u (stub at 0x%08X)", INV_OLD, INV_FALLBACK, ADDR_INV_HOOKSITE);
}

// ---- allocation failure fixes --------------------------------------------------------
static const DWORD ADDR_NAME_ALLOC_RET = 0x008DB908;   // after CALL FUN_00A73AF0: eax = name or 0
static const DWORD ADDR_MARK_USED = 0x008DB926;        // or dword ptr [ebp],1
static const DWORD ADDR_MARK_USED_SKIP = 0x008DB92A;
static const DWORD ADDR_WEAPON_BUILD_RET = 0x00B822C4; // after CALL FUN_00B81060: eax = 1 / 0
static const DWORD ADDR_WEAPON_MARK_SKIP = 0x00B822E0; // "get next xtbl element"
static const DWORD ADDR_RELEASE_NULL_CHECK = 0x00DB95DB;    // xor edx,edx right after mov ecx,[esp+0x24]
static const DWORD ADDR_RELEASE_SAFE_EPILOGUE = 0x00DB9659;
static const BYTE BYTES_MARK_USED[] = {0x83, 0x4D, 0x00, 0x01};
static const BYTE BYTES_RELEASE_NULL_CHECK[] = {0x33, 0xD2};

static bool g_LastNameAllocFailed;
static char g_DummyName[8];      // handed out instead of a failed name: later code may write to it
static SafetyHookMid g_NameAllocHook, g_MarkUsedHook, g_WeaponBuildHook, g_ReleaseGuardHook;
static volatile LONG g_NameFails, g_WeaponFails, g_NullReleases;

static void NameAllocMid(SafetyHookContext& ctx)
{
    g_LastNameAllocFailed = ctx.eax == 0;
    if (ctx.eax == 0)
    {
        ctx.eax = (uintptr_t)g_DummyName;
        if (InterlockedIncrement(&g_NameFails) <= 20)
            Log("items_inventory: name allocation failed -- entry skipped (shared string pool full)");
    }
}

static void MarkUsedMid(SafetyHookContext& ctx)
{
    if (g_LastNameAllocFailed)
    {
        ctx.eip = ADDR_MARK_USED_SKIP;     // leave the "used" flag clear for this entry
        g_LastNameAllocFailed = false;
    }
}

static void WeaponBuildMid(SafetyHookContext& ctx)
{
    if (ctx.eax == 0)
    {
        ctx.eip = ADDR_WEAPON_MARK_SKIP;   // slot stays free; the next xtbl weapon retries it
        if (InterlockedIncrement(&g_WeaponFails) <= 20)
            Log("weapons: a weapon record could not be built (allocation failed) -- skipped");
    }
}

static void ReleaseGuardMid(SafetyHookContext& ctx)
{
    if (ctx.ecx == 0)
    {
        ctx.eip = ADDR_RELEASE_SAFE_EPILOGUE;
        if (InterlockedIncrement(&g_NullReleases) <= 5)
            Log("pool release with NULL object -- ignored (engine bug, would have crashed)");
    }
}

static void Mid(SafetyHookMid& h, DWORD addr, safetyhook::MidHookFn fn, const char* what)
{
    if (auto r = safetyhook::MidHook::create((void*)addr, fn))
        h = std::move(*r);
    else
        Log("  %s: hook at 0x%08X failed (error %d)", what, addr, (int)r.error().type);
}

static void InstallFixes()
{
    if (Read8(ADDR_NAME_ALLOC_RET - 5) != 0xE8 ||!Matches(ADDR_MARK_USED, BYTES_MARK_USED, sizeof BYTES_MARK_USED)
        || Read8(ADDR_WEAPON_BUILD_RET - 5) != 0xE8 || !Matches(ADDR_RELEASE_NULL_CHECK, BYTES_RELEASE_NULL_CHECK, 2))
    {
        Log("  allocation failure fixes: unexpected bytes at a hook site -- NOT installed");
        return;
    }
    Mid(g_NameAllocHook, ADDR_NAME_ALLOC_RET, NameAllocMid, "items_inventory writer");
    Mid(g_MarkUsedHook, ADDR_MARK_USED, MarkUsedMid, "items_inventory writer");
    Mid(g_WeaponBuildHook, ADDR_WEAPON_BUILD_RET, WeaponBuildMid, "weapons writer");
    Mid(g_ReleaseGuardHook, ADDR_RELEASE_NULL_CHECK, ReleaseGuardMid, "pool release guard");
    Log("  allocation failure fixes: items_inventory writer %d/%d, weapons writer %d, pool release guard %d",
        (int)(bool)g_NameAllocHook, (int)(bool)g_MarkUsedHook, (int)(bool)g_WeaponBuildHook, (int)(bool)g_ReleaseGuardHook);
}

// ---- weapon upgrade arena (2026-10-10, crash at boot) --------------------
// weapon_upgrades.xtbl (FUN_00B7B210 / FUN_00B75A50) allocates every upgrade record (0x14 bytes +
// its data, FUN_00B75940 / FUN_00B75860) and each upgrade's record-pointer array from the bump
// allocator @ 0x0489D348 (+0x38 block, +0x3C size, +0x44 used; reset before each parse). Its block
// is a fixed 0x3000 bytes carved from the permanent heap 0x0489CA20 in FUN_005D3440 (push at
// 0x005D3D2C, stores at 0x005D3D66 / 0x005D3D6C). Full -> NULL -> memcpy to 0 at 0x00EA6C2A
// (caller 0x00B7B3E1). The parent heap is shared by dozens of systems, so it isn't asked for more:
// the game's 12 KB stays carved out unused, and a mid hook right after the block store points the
// object at our own buffer; the size store's imm32 is patched before the hook copies it.
static const DWORD UPG_OBJ = 0x0489D348, UPG_OLD = 0x3000;
static const DWORD ADDR_UPG_BASE = 0x005D3D66;     // 89 3D 80 D3 89 04            mov [0x0489D380], edi
static const DWORD ADDR_UPG_SIZE = 0x005D3D6C;     // C7 05 84 D3 89 04 00 30 00 00 mov [0x0489D384], 0x3000
static const BYTE BYTES_UPG_BASE[] = {0x89, 0x3D, 0x80, 0xD3, 0x89, 0x04};
static const BYTE BYTES_UPG_SIZE[] = {0xC7, 0x05, 0x84, 0xD3, 0x89, 0x04, 0x00, 0x30, 0x00, 0x00};
static BYTE* g_UpgBuf;
static DWORD g_UpgSize;
static SafetyHookMid g_UpgHook;

static void UpgradeArenaMid(SafetyHookContext&)
{
    // runs before the size store (patched to g_UpgSize): the game just stored its 12 KB block
    *(DWORD*)(UPG_OBJ + 0x38) = (DWORD)g_UpgBuf;
    Log("weapon upgrade arena: %u KB at %08X (game's %u KB block left unused)", g_UpgSize / 1024, (DWORD)g_UpgBuf, UPG_OLD / 1024);
}

// [Auto] "weapon upgrade bytes" (2026-12-22): until the game set the arena up (its block pointer is still 0). The hook's
// copy of the size store holds the old size, so the hook is taken off, the store patched and the hook put back.
static const DWORD UPG_MAX = 0x1000000;
static DWORD UpgradeCap() { return g_UpgSize; }
static DWORD UpgradeGrow(DWORD want)
{
    if (!g_UpgHook || want <= g_UpgSize || Read32(UPG_OBJ + 0x38)) return g_UpgSize;
    if (want > UPG_MAX) want = UPG_MAX;
    want = (want + 0xFFF) & ~0xFFFu;
    BYTE* b = (BYTE*)VirtualAlloc(nullptr, want, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!b) return g_UpgSize;
    g_UpgHook = {};
    if (Read8(ADDR_UPG_SIZE) != 0xC7)
    {
        Log("  weapon upgrades: hook at 0x%08X did not come off", ADDR_UPG_SIZE);
        VirtualFree(b, 0, MEM_RELEASE);
        return g_UpgSize;
    }
    Write32(ADDR_UPG_SIZE + 6, want);
    BYTE* old = g_UpgBuf;
    g_UpgBuf = b;
    g_UpgSize = want;
    Mid(g_UpgHook, ADDR_UPG_SIZE, UpgradeArenaMid, "weapon upgrades");
    if (!g_UpgHook)
    {
        Write32(ADDR_UPG_SIZE + 6, UPG_OLD);        // no base swap -> the game's own block and size
        g_UpgSize = UPG_OLD;
    }
    VirtualFree(old, 0, MEM_RELEASE);
    return g_UpgSize;
}

static bool UpgradeUsage(DWORD& used, DWORD& cap)
{
    cap = Read32(UPG_OBJ + 0x3C);
    used = Read32(UPG_OBJ + 0x44);
    return cap != 0;
}

static void InstallUpgradeArena()
{
    DWORD size = (DWORD)IniInt("Items", "WeaponUpgradesKB", 64) * 1024;
    AddUsage("weapon upgrades", UpgradeUsage, true);
    if (size <= UPG_OLD)
    {
        Log("  weapon upgrades: vanilla %u KB", UPG_OLD / 1024);
        return;
    }
    if (size > 0x1000000) size = 0x1000000;    // 16 MB cap
    size = (size + 0xFFF) & ~0xFFFu;
    if (!Matches(ADDR_UPG_BASE, BYTES_UPG_BASE, sizeof BYTES_UPG_BASE) || !Matches(ADDR_UPG_SIZE, BYTES_UPG_SIZE, sizeof BYTES_UPG_SIZE))
    {
        Log("  weapon upgrades: unexpected bytes at 0x%08X / 0x%08X -- left at %u KB", ADDR_UPG_BASE, ADDR_UPG_SIZE, UPG_OLD / 1024);
        return;
    }
    g_UpgBuf = (BYTE*)VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!g_UpgBuf)
    {
        Log("  weapon upgrades: no memory for %u KB -- left at %u KB", size / 1024, UPG_OLD / 1024);
        return;
    }
    g_UpgSize = size;
    Write32(ADDR_UPG_SIZE + 6, size);
    Mid(g_UpgHook, ADDR_UPG_SIZE, UpgradeArenaMid, "weapon upgrades");
    if (!g_UpgHook)
    {
        Write32(ADDR_UPG_SIZE + 6, UPG_OLD);   // no base swap -> keep the matching size
        return;
    }
    AddAuto("weapon upgrade bytes", UpgradeGrow, UpgradeCap, UPG_MAX);
    Log("  weapon upgrades: %u KB -> %u KB (own buffer at %08X, set at 0x%08X)", UPG_OLD / 1024, size / 1024, (DWORD)g_UpgBuf, ADDR_UPG_SIZE);
}

// ---- weapon close-up pool ([Items] WeaponCloseupGpuKB / CpuKB, 2026-10-17) -------------------------------------------
// FUN_005D42D0 sets up the "weapon high res gpu" allocator (id 0x11, name 0x01127DC4): a mempool with a cpu block
// "push 0x4000" (0x005D44BD) + stored size [esp+0x368] (0x005D4508) and a gpu block "push 0x190000" (0x005D4503) +
// [esp+0x37C] (0x005D4541). Every weapon close-up (<mesh>_high, asm container type 6) streams into it; a set that
// doesn't fit fails SILENTLY (store / held gun keep the low-res look): vanilla max DroneComputer_high 1,575,616 B
// gpu, a mod's 3 x 1024 DXT5 set (4,194,288) never loaded. Both sizes follow the ini; [Auto]
// "weapon close-up gpu" / "cpu" (bytes, loader: the biggest type-6 container + alignment) grows them while
// FUN_005D3AC0 hasn't set the pools up (vehicle component pool +0x38 still 0). 4 imm32s, CEG-clear.
static const DWORD WC_GPU_PUSH = 0x005D4504, WC_GPU_SIZE = 0x005D4548, WC_CPU_PUSH = 0x005D44BE, WC_CPU_SIZE = 0x005D450F;
static const DWORD WC_GPU_OLD = 0x190000, WC_CPU_OLD = 0x4000, WC_GPU_MAX = 0x4000000, WC_CPU_MAX = 0x400000;
static const DWORD WC_SETUP_DONE = 0x0489CD1C + 0x38;   // vehicle component cpu pool buffer (same setup function)
static DWORD WcSet(DWORD push, DWORD size, DWORD v, DWORD old, DWORD max)
{
    if (v < old) v = old;
    if (v > max) v = max;
    v = (v + 0xFFFF) & ~0xFFFFu;
    Write32(push, v);
    Write32(size, v);
    return v;
}
static DWORD WcGpuCap() { return Read32(WC_GPU_PUSH); }
static DWORD WcCpuCap() { return Read32(WC_CPU_PUSH); }
static DWORD WcGpuGrow(DWORD want)
{
    if (want <= WcGpuCap() || Read32(WC_SETUP_DONE)) return WcGpuCap();
    return WcSet(WC_GPU_PUSH, WC_GPU_SIZE, want, WC_GPU_OLD, WC_GPU_MAX);
}
static DWORD WcCpuGrow(DWORD want)
{
    if (want <= WcCpuCap() || Read32(WC_SETUP_DONE)) return WcCpuCap();
    return WcSet(WC_CPU_PUSH, WC_CPU_SIZE, want, WC_CPU_OLD, WC_CPU_MAX);
}
static void InstallCloseup()
{
    if (Read32(WC_GPU_PUSH) != WC_GPU_OLD || Read32(WC_GPU_SIZE) != WC_GPU_OLD || Read32(WC_CPU_PUSH) != WC_CPU_OLD
        || Read32(WC_CPU_SIZE) != WC_CPU_OLD)
    {
        Log("  weapon close-up pool: unexpected code in FUN_005D42D0 -- left at gpu %u / cpu %u KB", WC_GPU_OLD / 1024, WC_CPU_OLD / 1024);
        return;
    }
    DWORD gpu = WcSet(WC_GPU_PUSH, WC_GPU_SIZE, (DWORD)IniInt("Items", "WeaponCloseupGpuKB", 6144) * 1024, WC_GPU_OLD, WC_GPU_MAX);
    DWORD cpu = WcSet(WC_CPU_PUSH, WC_CPU_SIZE, (DWORD)IniInt("Items", "WeaponCloseupCpuKB", 64) * 1024, WC_CPU_OLD, WC_CPU_MAX);
    AddAuto("weapon close-up gpu", WcGpuGrow, WcGpuCap, WC_GPU_MAX);
    AddAuto("weapon close-up cpu", WcCpuGrow, WcCpuCap, WC_CPU_MAX);
    Log("  weapon close-up pool: gpu %u -> %u KB, cpu %u -> %u KB (one weapon close-up set must fit)", WC_GPU_OLD / 1024,
        gpu / 1024, WC_CPU_OLD / 1024, cpu / 1024);
}

void InstallItems()
{
    InstallPreload();
    InstallItems3D();
    InstallInventory();
    InstallFixes();
    InstallUpgradeArena();
    InstallCloseup();
    if (IniInt("Diag", "FailedAllocs", 1))
    {
        if (!Matches(ADDR_ALLOC_FAIL, BYTES_ALLOC_FAIL, sizeof BYTES_ALLOC_FAIL))
            Log("  failed allocs log: unexpected bytes at 0x%08X -- not hooked", ADDR_ALLOC_FAIL);
        else
            Mid(g_FailHook, ADDR_ALLOC_FAIL, AllocFailMid, "failed allocs log");
    }
}
