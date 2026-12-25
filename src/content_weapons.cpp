// content_weapons.cpp -- added weapons
//
// Saints Row: The Third (SaintsRowTheThird_DX11.exe, no-ASLR retail build).
// Lets weapons added to the vanilla weapons.xtbl / items_inventory.xtbl (the
// packfile loader appends new entries after the vanilla ones) keep their
// records. Same problem as the added cars (content_vehicles.cpp): the DLC tables load into FIXED
// slots right after the vanilla entries, so anything appended to a base table is overwritten.
//
// Facts (2026-10-10):
// - Base items_inventory: FUN_008DB860(pool, "items_inventory.xtbl", "main", 0) from
//   FUN_008F97E0. 94 vanilla <Table> entries -> slots 0..93. Records 0x34 bytes at 0x05912340,
//   +0x30 bit 0 = used, live count 0x05912310 (items.cpp bounds lookups by it).
// - Base weapons: FUN_00B82320 counts Framework=="main" entries (+12 spare) = capacity
//   0x05CE2280, allocates 0x7EC-byte records (ptr 0x05CE227C), then FUN_00B821F0(file in EAX,
//   start slot in ECX, pool, "main", reload) -> 82 vanilla entries, slots 0..81.
// - DLC: the "weapon" framework handler (table 0x01190680: load FUN_00B82440 @+8, unload
//   FUN_00B82640 @+0xC) loads dlcN_items_inventory / dlcN_weapons from their first entry's
//   Info_Slot_Index: inventory dlc2 94, dlc3 101 (used 94..103); weapons dlc2 82, dlc3 89
//   (used 82..91). An appended base entry (the LMG: inventory 94, weapon 82) is overwritten.
// - The vanilla unload clears inventory 94..109 and weapons [capacity-12, capacity).
//
// What this ASI does (CALL rel32 retargets + 2 handler-table slots; all checked first,
// nothing is patched if one differs):
// - 0x008DB8C6 / 0x00B82271: the parsers' Framework-filter _stricmp. For the base pass
//   (filter = the literal "main" @ 0x0112088C) the N-th <Table> entry with N >= the vanilla
//   count is written from slot 104 (inventory) / 92 (weapons) on: the slot pointer (EBP) and,
//   for weapons, the slot counter are moved. Vanilla and DLC slots are unchanged; the added
//   entries exist from init on, so weapon_upgrades (parsed at init by weapon name) and every
//   other init-time lookup find them. Before the DLC load the DLC slots are empty; every reader
//   checks the used flag.
// - 0x008DB871 / 0x00B82202: the parsers' file open (FUN_00DB0B90) -> reset the entry counter.
// - [0x0119068C] unload: the vanilla clear restricted to the DLC slots (inventory 94..103,
//   weapons 82..91); identical to vanilla when nothing is added.
// - [0x01190688] load: original, then links added weapons to their inventory records
//   (weapon +0x5C; the init lookup can't see inventory slot 104+ yet) and logs them.
// Limits: the vanilla inventory table has 110 slots (save scan 0x008DBEBE, clear-all
// 0x008DB619, lookup bound) -> 6 added inventory items (104..109); LimitAdjuster [Items]
// ItemsInventory moves it (250 slots -> 146 added items). Weapon capacity grows
// with every added "main" entry by itself. Indexes are u8 (FUN_008DB800 / FUN_00B808C0).
//
//
// Log lines are prefixed "new weapons:".

#include "content.h"
#include <cstdio>
#include <cstring>

#define GAME(T, a) ((T)(a))

// ---- addresses
static const DWORD FN_STRICMP      = 0x00EAE598;
static const DWORD FN_OPEN_XTBL    = 0x00DB0B90;
static const DWORD FN_INV_GET      = 0x008DB820;   // cdecl(slot) -> record or 0
static const DWORD FN_INV_CLEAR    = 0x008DB840;   // cdecl(record)
static const DWORD FN_INV_FIND     = 0x008DBAB0;   // cdecl(name) -> record or 0 (scans up to the live count)
static const DWORD FN_WPN_LOAD     = 0x00B82440;
static const DWORD FN_WPN_UNLOAD   = 0x00B82640;
static const DWORD CALL_INV_FILTER = 0x008DB8C6;
static const DWORD CALL_INV_OPEN   = 0x008DB871;
static const DWORD CALL_WPN_FILTER = 0x00B82271;
static const DWORD CALL_WPN_OPEN   = 0x00B82202;
static const DWORD SLOT_WPN_LOAD   = 0x01190688;
static const DWORD SLOT_WPN_UNLOAD = 0x0119068C;
static const DWORD STR_MAIN        = 0x0112088C;   // "main", the base passes' filter

static const DWORD INV_STRIDE = 0x34, INV_COUNT = 0x05912310;
static const int   INV_VANILLA = 94, INV_DLC_END = 104, INV_FIRST_ADDED = 104;
// The table (vanilla 110 slots at 0x05912340) may be moved and enlarged by LimitAdjuster
// ([Items] ItemsInventory): base = the operand of FUN_008DB800 (sub ecx, base), slots = the byte
// bound of the clear-all FUN_008DB600 (cmp eax, n * 0x34).
static DWORD InvBase() { return *(DWORD*)0x008DB806; }
static DWORD InvFlags() { return InvBase() + 0x30; }
static int InvSlots()
{
    DWORD n = *(DWORD*)0x008DB61A / INV_STRIDE;
    return n >= 110 && n <= 255 ? (int)n : 110;
}
static const DWORD WPN_PTR = 0x05CE227C, WPN_CAP = 0x05CE2280, WPN_COUNT = 0x05CE2284, WPN_STRIDE = 0x7EC;
static const int   WPN_VANILLA = 82, WPN_DLC_FIRST = 82, WPN_FIRST_ADDED = 92;

typedef int (__cdecl* StricmpFn)(const char*, const char*);
typedef void* (__cdecl* InvGetFn)(int);
typedef void (__cdecl* InvClearFn)(void*);
typedef void (__cdecl* HandlerFn)(void*);
typedef void* (__cdecl* InvFindFn)(const char*);

static int g_InvIdx, g_WpnIdx;          // <Table> entry index within the current parse
static int g_InvMoved, g_WpnMoved;

// ---- filters
static int __cdecl InvFilter(const char* filter, const char* fw, DWORD* pEbp)
{
    int idx = g_InvIdx++;
    int r = GAME(StricmpFn, FN_STRICMP)(filter, fw);
    if (r == 0 && (DWORD)filter == STR_MAIN && idx >= INV_VANILLA)
    {
        DWORD want = InvFlags() + INV_FIRST_ADDED * INV_STRIDE;
        if (*pEbp < want)
        {
            Log("new weapons: items_inventory: base entry %d (after the vanilla %d) -> slot %d instead of %d",
                idx, INV_VANILLA, INV_FIRST_ADDED, (int)((*pEbp - InvFlags()) / INV_STRIDE));
            *pEbp = want;
            g_InvMoved++;
        }
        int slot = (int)((*pEbp - InvFlags()) / INV_STRIDE);
        if (slot >= InvSlots())
            Log("new weapons: items_inventory: WARNING added entry %d lands in slot %d, past the table's %d slots (raise LimitAdjuster [Items] ItemsInventory)",
                idx, slot, InvSlots());
    }
    return r;
}

static int __cdecl WpnFilter(const char* filter, const char* fw, DWORD* pEbp, DWORD* pSlot)
{
    int idx = g_WpnIdx++;
    int r = GAME(StricmpFn, FN_STRICMP)(filter, fw);
    if (r == 0 && (DWORD)filter == STR_MAIN && idx >= WPN_VANILLA && *pSlot < (DWORD)WPN_FIRST_ADDED)
    {
        Log("new weapons: weapons: base entry %d (after the vanilla %d) -> slot %d instead of %u (capacity %u)",
            idx, WPN_VANILLA, WPN_FIRST_ADDED, *pSlot, *(DWORD*)WPN_CAP);
        *pSlot = WPN_FIRST_ADDED;
        *pEbp = WPN_FIRST_ADDED * WPN_STRIDE;
        g_WpnMoved++;
    }
    return r;
}

// 0x008DB8C6: push eax (framework); push ecx (filter); call _stricmp. EBP = current record +0x30.
__declspec(naked) static void ThunkInvFilter()
{
    __asm {
        push ebp                    // [esp+8] filter, [esp+0xC] framework
        mov eax, esp                // &saved ebp
        push eax
        push dword ptr [esp + 0x10] // framework
        push dword ptr [esp + 0x10] // filter
        call InvFilter
        add esp, 0xC
        pop ebp
        ret
    }
}

// 0x00B82271: push eax (framework); push esi (filter); call _stricmp. EBP = slot * 0x7EC,
// slot counter at [loop esp + 0x10] = [entry esp + 0x1C] = [esp + 0x20] after push ebp.
__declspec(naked) static void ThunkWpnFilter()
{
    __asm {
        push ebp
        mov eax, esp                // &saved ebp
        lea ecx, [esp + 0x20]       // &slot counter
        push ecx
        push eax
        push dword ptr [esp + 0x14] // framework (orig [esp+0xC] -> +8 after the two pushes)
        push dword ptr [esp + 0x14] // filter    (orig [esp+0x8] -> +0xC after three pushes)
        call WpnFilter
        add esp, 0x10
        pop ebp
        ret
    }
}

__declspec(naked) static void ThunkInvOpen()
{
    __asm {
        mov g_InvIdx, 0
        mov eax, FN_OPEN_XTBL
        jmp eax
    }
}

__declspec(naked) static void ThunkWpnOpen()
{
    __asm {
        mov g_WpnIdx, 0
        mov eax, FN_OPEN_XTBL
        jmp eax
    }
}

// ---- framework handlers
static void LogAdded(const char* when)
{
    for (int s = INV_FIRST_ADDED; s < InvSlots(); s++)
        if (*(BYTE*)(InvFlags() + s * INV_STRIDE) & 1)
            Log("new weapons: %s: inventory slot %d = %s", when, s, *(const char**)(InvBase() + s * INV_STRIDE));
    BYTE* w = *(BYTE**)WPN_PTR;
    DWORD cap = *(DWORD*)WPN_CAP;
    for (DWORD s = WPN_FIRST_ADDED; w && s < cap; s++)
        if (*(DWORD*)(w + s * WPN_STRIDE + 0x18) & 4)
            Log("new weapons: %s: weapon slot %u = %s", when, s, *(const char**)(w + s * WPN_STRIDE));
    Log("new weapons: %s: inventory count %u, weapons %u / capacity %u", when, *(DWORD*)INV_COUNT, *(DWORD*)WPN_COUNT, cap);
}

// weapon record +0x5C = its items_inventory record, looked up by name in FUN_00B81060 (0x00B8112F).
// At init the inventory lookup scans only up to the live count,
// which doesn't reach the added items at 104+ until the DLC items fill 94..103 -> NULL ("Weapon
// parse can't find matching entry"; store crash at 0x00815939). Resolved here.
static void LinkAddedInventory()
{
    BYTE* w = *(BYTE**)WPN_PTR;
    DWORD cap = *(DWORD*)WPN_CAP;
    for (DWORD s = WPN_FIRST_ADDED; w && s < cap; s++)
    {
        BYTE* r = w + s * WPN_STRIDE;
        if (!(*(DWORD*)(r + 0x18) & 4) || *(void**)(r + 0x5C))
            continue;
        const char* name = *(const char**)r;
        void* inv = name ? GAME(InvFindFn, FN_INV_FIND)(name) : nullptr;
        *(void**)(r + 0x5C) = inv;
        Log("new weapons: weapon slot %u %s: inventory record %s (%08X)", s, name ? name : "?", inv ? "linked" : "NOT FOUND", (DWORD)inv);
    }
}

static void __cdecl HookWpnLoad(void* frameworks)
{
    GAME(HandlerFn, FN_WPN_LOAD)(frameworks);
    __try { LinkAddedInventory(); LogAdded("after the DLC weapon load"); }
    __except (EXCEPTION_EXECUTE_HANDLER) { Log("new weapons: exception after the DLC weapon load"); }
}

// vanilla FUN_00B82640 limited to the DLC slots (inventory 94..103, weapons 82..91)
static void __cdecl HookWpnUnload(void*)
{
    for (int s = INV_VANILLA; s < INV_DLC_END; s++)
        if (void* r = GAME(InvGetFn, FN_INV_GET)(s))
            GAME(InvClearFn, FN_INV_CLEAR)(r);
    BYTE* w = *(BYTE**)WPN_PTR;
    DWORD cap = *(DWORD*)WPN_CAP;
    for (DWORD s = WPN_DLC_FIRST; w && s < (DWORD)WPN_FIRST_ADDED && s < cap; s++)
    {
        DWORD* fl = (DWORD*)(w + s * WPN_STRIDE + 0x18);
        if (*fl & 4)
        {
            *fl &= ~4u;
            (*(DWORD*)WPN_COUNT)--;
        }
    }
    Log("new weapons: DLC weapons unloaded (inventory %d..%d, weapons %d..%d); added entries kept",
        INV_VANILLA, INV_DLC_END - 1, WPN_DLC_FIRST, WPN_FIRST_ADDED - 1);
}

struct CallPatch { DWORD site, target; void* hook; const char* what; };
struct PtrPatch { DWORD slot, target; void* hook; const char* what; };

static bool CallOk(const CallPatch& c)
{
    BYTE* p = (BYTE*)c.site;
    return !IsBadReadPtr(p, 5) && p[0] == 0xE8 && c.site + 5 + *(int*)(p + 1) == c.target;
}

void InstallNewWeapons()
{
    const CallPatch calls[] = {
        {CALL_INV_FILTER, FN_STRICMP, (void*)ThunkInvFilter, "items_inventory filter"},
        {CALL_INV_OPEN, FN_OPEN_XTBL, (void*)ThunkInvOpen, "items_inventory open"},
        {CALL_WPN_FILTER, FN_STRICMP, (void*)ThunkWpnFilter, "weapons filter"},
        {CALL_WPN_OPEN, FN_OPEN_XTBL, (void*)ThunkWpnOpen, "weapons open"},
    };
    const PtrPatch ptrs[] = {
        {SLOT_WPN_LOAD, FN_WPN_LOAD, (void*)HookWpnLoad, "weapon framework load"},
        {SLOT_WPN_UNLOAD, FN_WPN_UNLOAD, (void*)HookWpnUnload, "weapon framework unload"},
    };
    bool ok = !IsBadReadPtr((void*)STR_MAIN, 5) && memcmp((void*)STR_MAIN, "main", 5) == 0;
    if (!ok)
        Log("  new weapons: unexpected string at %08X (not \"main\")", STR_MAIN);
    for (auto& c : calls)
        if (!CallOk(c)) { Log("  new weapons: unexpected code at %08X (%s)", c.site, c.what); ok = false; }
    for (auto& p : ptrs)
        if (IsBadReadPtr((void*)p.slot, 4) || *(DWORD*)p.slot != p.target)
        {
            Log("  new weapons: unexpected handler at %08X (%s): %08X", p.slot, p.what, IsBadReadPtr((void*)p.slot, 4) ? 0 : *(DWORD*)p.slot);
            ok = false;
        }
    if (!ok)
    {
        Log("  new weapons: nothing patched (different exe or another mod changed these sites)");
        return;
    }
    for (auto& c : calls)
        Write32(c.site + 1, (DWORD)c.hook - (c.site + 5));
    for (auto& p : ptrs)
        Write32(p.slot, (DWORD)p.hook);
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    Log("  new weapons: added base-table weapons go to weapon slot %d+ / inventory slot %d+ (after the DLC slots); %u calls + %u handlers patched",
        WPN_FIRST_ADDED, INV_FIRST_ADDED, (unsigned)(sizeof calls / sizeof *calls), (unsigned)(sizeof ptrs / sizeof *ptrs));
}

