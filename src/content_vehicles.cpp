// content_vehicles.cpp -- added vehicles
//
// Saints Row: The Third (SaintsRowTheThird_DX11.exe, no-ASLR retail build) --
// lets vehicles registered by a DLC framework be named in the tables
// the game parses at init: cheats.xtbl, spawn_info_groups.xtbl and
// notoriety_spawn.xtbl. Moved here from PackfileLoader on 2026-12-22.
//
// Why: those tables are parsed once during game init (FUN_005D0FA0), before
// the DLC frameworks register their vehicles (handler FUN_00ACD980, called
// through the framework handler table at 0x011906D8 by the async DLC
// content manager). A framework car's name therefore resolves to slot 0xFFFF:
//   - cheats (FUN_006F9F80): the Vehicle_Variant lookup FUN_00A94DB0 is
//     then called with a NULL vehicle and crashes at 0x00A94DD1;
//   - spawn groups (FUN_00BE9B90 -> FUN_00ACA440 -> FUN_00AC18F0) and
//     notoriety spawns (FUN_008EC300): the entry is left 0xFFFFFFFF
//     (never spawned).
//
// What this does:
//   1. CALL FUN_00A94DB0 at 0x006FA025 -> null-safe wrapper (no crash).
//   2. Records every entry whose vehicle didn't resolve at init:
//        cheats         CALL FUN_00AC18D0 at 0x006F9FE9 (name),
//                       CALL FUN_00A94DB0 at 0x006FA025 (variant),
//                       CALL FUN_006F9F80 at 0x006FA81A (the entry);
//        spawn groups   CALL FUN_00ACA440 at 0x00BE9E0C (EBX = destination);
//        notoriety      CALL FUN_00AC18D0 at 0x008ECAC6 (ESI = entry; the
//                       entry keeps its own name strings at +0x10/+0x14).
//   3. Framework handler table: load 0x011906D8 (FUN_00ACD980) and unload
//      0x011906DC (FUN_00AC8990) are wrapped. After every load the recorded
//      entries are resolved exactly as the game's parsers do it; before an
//      unload (which clears slots 104..131) they are set back to unresolved.
// Entries that resolved at init are never touched, so vanilla data is
// unchanged. Unresolved cheats drop nothing (FUN_006F77C0 shows a message
// for slot 0xFFFF), unresolved spawns are skipped -- same as vanilla.
//   4. Added cars without a DLC or tag (2026-10-09): a mod appends
//      new cars to the VANILLA vehicles.xtbl / vehicle_cameras.xtbl /
//      unlockables.xtbl / vehicle_containers.asm_pc (no <Framework> field, so
//      they are "main" entries like the base cars). An appended main car would
//      take slot 104 at init (DLC1's start) and break DLC1, so:
//      - init: the two vehicle-name collectors (stricmp calls at 0x00ACE774 in
//        FUN_00ACE700, 0x00ACD5C5 in FUN_00ACD530) only take the first 104
//        <Vehicle> entries of vehicles.xtbl when the filter is "main" (the
//        vanilla table has exactly 104; an appended main car always broke DLC1);
//      - after the DLC vehicles load, the wrapped handler calls FUN_00ACD980
//        once more with a fake framework record "main" whose no-prefix flag
//        (+0x103 & 4, FUN_004828E0 / FUN_00482940) makes it read the vanilla
//        file names; in that pass the collectors take only entries 104+, and
//        the start slot (CALL FUN_00DAFFE0 at 0x00ACDAF0, Info_Slot_Index) is
//        max(121, last DLC slot + 1) -> the same slots as in dlc3 before;
//      - unlockables: the garage unlocks are rejected at init (FUN_0071A9A0:
//        car not registered yet); a second FUN_0071DCF0 pass with the same
//        record re-reads unlockables.xtbl ("main"): every loaded entry is
//        skipped as a duplicate (name hash), the garage unlocks now parse.
//      The record is never in the DLC registry: no packfile mount, no Steam
//      ownership check, no save package bit, no string table. Unlockables
//      slot: load 0x01190778 (FUN_0071DCF0), unload 0x0119077C (FUN_0071CAB0).
//      Once per load/unload cycle.
//   5. The vehicle table raise (132 -> 256 slots, 2026-10-10) moved to
//      LimitAdjuster.asi (vehicles.cpp) the same day; this ASI reads the
//      slot count from the patched bound at 0x00AC0976 (SlotCount()).
//
//
// Log lines are prefixed "new vehicles:".
// The vehicle table raise (132 -> 256) is LimitAdjuster.asi's [Vehicles] Slots.

#include "content.h"
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <set>
#include <string>

// game functions (all cdecl unless noted)
static const DWORD FN_NAME_TO_SLOT   = 0x00AC18D0; // u16 (const char* name)
static const DWORD FN_SLOT_INFO      = 0x00AC0970; // info* (u16 slot), NULL when empty
static const DWORD FN_VARIANT        = 0x00A94DB0; // u16 (info*, const char* variant)
static const DWORD FN_RESOLVE_PAIR   = 0x00AC18F0; // void (u32* out, name, variant, char check_pack)
static const DWORD FN_PACK_OK        = 0x00BC01B0; // char (u8 pack, 1, 0)
static const DWORD FN_XML_TEXT       = 0x00DAFC00; // const char* (node, key)
static const DWORD FN_XML_OPT_TEXT   = 0x00DAFC30; // const char* (node, key) or NULL
static const DWORD FN_SPAWN_VEHICLE  = 0x00ACA440; // u32* (u32* out, node, key, variant key, char)
static const DWORD FN_CHEAT_VEHICLES = 0x006F9F80; // __stdcall (entry, node)
static const DWORD FN_FW_LOAD        = 0x00ACD980; // framework vehicles load
static const DWORD FN_FW_UNLOAD      = 0x00AC8990; // framework vehicles unload
static const DWORD FN_UNLOCK_LOAD    = 0x0071DCF0; // framework unlockables load
static const DWORD FN_UNLOCK_UNLOAD  = 0x0071CAB0; // framework unlockables unload
static const DWORD FN_STRICMP        = 0x00EAE598; // int (a, b)
static const DWORD FN_XML_INT        = 0x00DAFFE0; // void (int* out, node, key)
static const DWORD FN_XML_FIRST      = 0x00DAFBD0; // node (parent, tag)
static const DWORD FN_FILE_EXISTS    = 0x00DAD2C0; // char (const char* file name)
static const DWORD FN_XML_NEXT       = 0x00DAFBE0; // node (parent, node, tag)

// call sites (E8 rel32) and table slots
static const DWORD CALL_CHEAT_NAME     = 0x006F9FE9; // -> FN_NAME_TO_SLOT
static const DWORD CALL_CHEAT_VARIANT  = 0x006FA025; // -> FN_VARIANT
static const DWORD CALL_CHEAT_VEHICLES = 0x006FA81A; // -> FN_CHEAT_VEHICLES
static const DWORD CALL_SPAWN_VEHICLE  = 0x00BE9E0C; // -> FN_SPAWN_VEHICLE
static const DWORD CALL_NOTORIETY_NAME = 0x008ECAC6; // -> FN_NAME_TO_SLOT
static const DWORD SLOT_FW_LOAD        = 0x011906D8; // -> FN_FW_LOAD
static const DWORD SLOT_FW_UNLOAD      = 0x011906DC; // -> FN_FW_UNLOAD
static const DWORD SLOT_UNLOCK_LOAD    = 0x01190778; // -> FN_UNLOCK_LOAD
static const DWORD SLOT_UNLOCK_UNLOAD  = 0x0119077C; // -> FN_UNLOCK_UNLOAD
static const DWORD CALL_HEAVY_FILTER   = 0x00ACE774; // -> FN_STRICMP (FUN_00ACE700: ESI node, EBP doc)
static const DWORD CALL_LIST_FILTER    = 0x00ACD5C5; // -> FN_STRICMP (FUN_00ACD530: ESI node, EDI doc)
static const DWORD CALL_START_SLOT     = 0x00ACDAF0; // -> FN_XML_INT (FUN_00ACD980: Info_Slot_Index)

// fake framework record (layout of FUN_00482640's records, 0x108 bytes)
static const char  ADDED_NAME[]   = "main";   // record name = entry filter (added cars have no <Framework>)
static const DWORD REC_SIZE       = 0x108;
static const DWORD REC_OFS_NAME   = 0x80;     // char[0x40], also the entry filter
static const DWORD REC_OFS_NAME2  = 0xC0;
static const DWORD REC_OFS_ID     = 0x101;    // unlockables skip 0 / 0xFF
static const DWORD REC_OFS_ORDER  = 0x102;
static const DWORD REC_OFS_FLAGS  = 0x103;    // 2 registered, 4 no file prefix
static const BYTE  ADDED_ID       = 0x40;     // DLC ids are 0x0C..0x2D
static const BYTE  ADDED_ORDER    = 0x60;     // after every DLC (max 0x52, cap 0x63)
static const DWORD FIRST_DLC_SLOT = 104;
// Vehicle table slots: LimitAdjuster.asi raises 132 (0x84) and patches every bound,
// so read one of them (the first slot loop bound in the vehicle-info module).
static const DWORD VT_SLOTS_OPERAND = 0x00AC0976;
static DWORD SlotCount()
{
    DWORD n = *(DWORD*)VT_SLOTS_OPERAND;
    return n >= 0x84 && n <= 0x1000 ? n : 0x84;
}
static const int   VANILLA_VEHICLES = 104;    // <Vehicle> entries of the vanilla vehicles.xtbl
static const DWORD FIRST_ADDED_SLOT = 121;    // after dlc3's 119/120 (the slots the cars had in dlc3)

// data layout
static const DWORD CHEAT_DROP_HANDLER = 0x006F77C0; // cheat entry +0x70 for vehicle drops
static const DWORD CHEAT_OFS_HANDLER  = 0x70;
static const DWORD CHEAT_OFS_SLOT     = 0x7C;       // u16 slot, u16 variant
static const DWORD CHEAT_OFS_NAME     = 0x05;       // char[0x21] cheat name
static const DWORD NOTO_OFS_SLOT      = 0x04;       // u16 slot, u16 variant
static const DWORD NOTO_OFS_NAME      = 0x10;       // char* vehicle name
static const DWORD NOTO_OFS_VARIANT   = 0x14;       // char* variant name
static const DWORD INFO_OFS_PACK      = 0x1C;       // u8 owning pack

typedef unsigned (__cdecl* NameToSlotFn)(const char*);
typedef BYTE* (__cdecl* SlotInfoFn)(unsigned);
typedef unsigned (__cdecl* VariantFn)(BYTE*, const char*);
typedef void (__cdecl* ResolvePairFn)(DWORD*, const char*, const char*, int);
typedef char (__cdecl* PackOkFn)(int, int, int);
typedef const char* (__cdecl* XmlTextFn)(void*, const char*);
typedef DWORD* (__cdecl* SpawnVehicleFn)(DWORD*, void*, const char*, const char*, int);
typedef void (__stdcall* CheatVehiclesFn)(BYTE*, void*);
typedef void (__cdecl* HandlerFn)(void*);

#define GAME(T, a) ((T)(a))

enum Kind { K_CHEAT, K_SPAWN, K_NOTORIETY };
static const char* const KIND_NAMES[] = { "cheat", "spawn group", "notoriety" };

struct Pending
{
    Kind kind;
    BYTE* dst;          // cheat entry / spawn u32 / notoriety entry
    char name[64];      // copies (cheat, spawn); notoriety reads the entry
    char variant[64];
    int flag;           // spawn: FN_RESOLVE_PAIR's pack check
    DWORD state;        // last value written / found (for the log)
};
static Pending g_P[4096];
static int g_N;
static char g_CheatName[64], g_CheatVariant[64];
static DWORD g_SpawnDst, g_NotorietyEntry;
static CRITICAL_SECTION g_Lock;

static void Copy(char* dst, const char* src)
{
    dst[0] = 0;
    if (src)
        _snprintf(dst, 63, "%s", src), dst[63] = 0;
}

static const char* NameOf(const Pending& p)
{
    if (p.kind == K_NOTORIETY)
        return *(const char**)(p.dst + NOTO_OFS_NAME);
    return p.name;
}

static const char* VariantOf(const Pending& p)
{
    if (p.kind == K_NOTORIETY)
        return *(const char**)(p.dst + NOTO_OFS_VARIANT);
    return p.variant[0] ? p.variant : nullptr;
}

static void Add(Kind kind, BYTE* dst, const char* name, const char* variant, int flag)
{
    for (int i = 0; i < g_N; i++)
        if (g_P[i].dst == dst && g_P[i].kind == kind)
            return;
    if (g_N == (int)(sizeof g_P / sizeof *g_P))
    {
        Log("new vehicles: too many unresolved entries, %s %s not recorded", KIND_NAMES[kind], name ? name : "?");
        return;
    }
    Pending& p = g_P[g_N++];
    p.kind = kind;
    p.dst = dst;
    Copy(p.name, name);
    Copy(p.variant, variant);
    p.flag = flag;
    p.state = 0xFFFFFFFF;
    if (kind == K_CHEAT)
        Log("new vehicles: init: cheat '%s' -> %s %s unresolved, recorded", (const char*)(dst + CHEAT_OFS_NAME), NameOf(p),
            VariantOf(p) ? VariantOf(p) : "(any variant)");
    else
        Log("new vehicles: init: %s entry %08X -> %s %s unresolved, recorded", KIND_NAMES[kind], (DWORD)dst, NameOf(p),
            VariantOf(p) ? VariantOf(p) : "");
}

// ---- parse-time hooks
static unsigned __cdecl HookCheatName(const char* name)
{
    Copy(g_CheatName, name);
    return GAME(NameToSlotFn, FN_NAME_TO_SLOT)(name);
}

static unsigned __cdecl HookCheatVariant(BYTE* info, const char* variant)
{
    Copy(g_CheatVariant, variant);
    if (!info)
        return 0xFFFF;              // vanilla dereferences NULL here (0x00A94DD1)
    return GAME(VariantFn, FN_VARIANT)(info, variant);
}

static void __stdcall HookCheatVehicles(BYTE* entry, void* node)
{
    g_CheatName[0] = g_CheatVariant[0] = 0;
    GAME(CheatVehiclesFn, FN_CHEAT_VEHICLES)(entry, node);
    if (*(DWORD*)(entry + CHEAT_OFS_HANDLER) == CHEAT_DROP_HANDLER &&
        *(WORD*)(entry + CHEAT_OFS_SLOT) == 0xFFFF && g_CheatName[0])
        Add(K_CHEAT, entry, g_CheatName, g_CheatVariant[0] ? g_CheatVariant : nullptr, 0);
}

static DWORD* __cdecl HookSpawnVehicle(DWORD* out, void* node, const char* key, const char* varKey, int flag)
{
    BYTE* dst = (BYTE*)g_SpawnDst;
    GAME(SpawnVehicleFn, FN_SPAWN_VEHICLE)(out, node, key, varKey, flag);
    if (*out == 0xFFFFFFFF)
    {
        const char* name = GAME(XmlTextFn, FN_XML_TEXT)(node, key);
        if (name && *name)
        {
            const char* variant = varKey ? GAME(XmlTextFn, FN_XML_OPT_TEXT)(node, varKey) : nullptr;
            Add(K_SPAWN, dst, name, variant, flag & 0xFF);
        }
    }
    return out;
}

static unsigned __cdecl HookNotorietyName(const char* name)
{
    unsigned s = GAME(NameToSlotFn, FN_NAME_TO_SLOT)(name);
    if ((s & 0xFFFF) == 0xFFFF)
        Add(K_NOTORIETY, (BYTE*)g_NotorietyEntry, nullptr, nullptr, 0);
    return s;
}

// The destination of a spawn group vehicle is in EBX at 0x00BE9E0C
// (lea ebx,[ecx+eax*4]); the notoriety entry is in ESI at 0x008ECAC6.
__declspec(naked) static void SpawnVehicleStub()
{
    __asm
    {
        mov g_SpawnDst, ebx
        jmp HookSpawnVehicle
    }
}

__declspec(naked) static void NotorietyNameStub()
{
    __asm
    {
        mov g_NotorietyEntry, esi
        jmp HookNotorietyName
    }
}

// ---- resolution after the frameworks load
static DWORD ResolveOne(Pending& p)
{
    NameToSlotFn nameToSlot = GAME(NameToSlotFn, FN_NAME_TO_SLOT);
    SlotInfoFn slotInfo = GAME(SlotInfoFn, FN_SLOT_INFO);
    VariantFn variantOf = GAME(VariantFn, FN_VARIANT);
    switch (p.kind)
    {
    case K_CHEAT:   // as FUN_006F9F80
    {
        WORD* w = (WORD*)(p.dst + CHEAT_OFS_SLOT);
        unsigned s = nameToSlot(p.name) & 0xFFFF;
        w[0] = (WORD)s;
        w[1] = 0xFFFF;
        if (s != 0xFFFF && p.variant[0])
            if (BYTE* info = slotInfo(s))
                w[1] = (WORD)variantOf(info, p.variant);
        return *(DWORD*)w;
    }
    case K_SPAWN:   // as FUN_00ACA440
        GAME(ResolvePairFn, FN_RESOLVE_PAIR)((DWORD*)p.dst, p.name, p.variant[0] ? p.variant : nullptr, p.flag);
        return *(DWORD*)p.dst;
    case K_NOTORIETY:   // as FUN_008EC300 (which aborts the team on a bad vehicle; here it stays unresolved)
    {
        WORD* w = (WORD*)(p.dst + NOTO_OFS_SLOT);
        *(DWORD*)w = 0xFFFFFFFF;
        unsigned s = nameToSlot(NameOf(p)) & 0xFFFF;
        if (s == 0xFFFF)
            return 0xFFFFFFFF;
        BYTE* info = slotInfo(s);
        if (!info || !GAME(PackOkFn, FN_PACK_OK)(info[INFO_OFS_PACK], 1, 0))
            return 0xFFFFFFFF;
        w[0] = (WORD)s;
        w[1] = 0;
        unsigned v = variantOf(info, VariantOf(p)) & 0xFFFF;
        if (v != 0xFFFF)
            w[1] = (WORD)v;
        return *(DWORD*)w;
    }
    }
    return 0xFFFFFFFF;
}

static void Unresolve(Pending& p)
{
    switch (p.kind)
    {
    case K_CHEAT:     *(DWORD*)(p.dst + CHEAT_OFS_SLOT) = 0xFFFFFFFF; break;
    case K_SPAWN:     *(DWORD*)p.dst = 0xFFFFFFFF; break;
    case K_NOTORIETY: *(DWORD*)(p.dst + NOTO_OFS_SLOT) = 0xFFFFFFFF; break;
    }
}

static void ResolveAll()
{
    for (int i = 0; i < g_N; i++)
    {
        Pending& p = g_P[i];
        DWORD v = ResolveOne(p);
        if (v != p.state)
        {
            const char* var = VariantOf(p);
            if (v == 0xFFFFFFFF || (v & 0xFFFF) == 0xFFFF)
                Log("new vehicles: %s %s %s: still not registered", KIND_NAMES[p.kind], NameOf(p), var ? var : "");
            else
                Log("new vehicles: %s %s %s: resolved to slot %u variant %d", KIND_NAMES[p.kind], NameOf(p), var ? var : "",
                    v & 0xFFFF, (short)(v >> 16));
            p.state = v;
        }
    }
}

// ---- the added cars: one more loader call with a fake framework record
typedef int (__cdecl* StricmpFn)(const char*, const char*);
typedef void* (__cdecl* XmlFirstFn)(void*, const char*);
typedef void* (__cdecl* XmlNextFn)(void*, void*, const char*);
typedef void (__cdecl* XmlIntFn)(int*, void*, const char*);
static volatile bool g_SecondPass;          // inside our own FUN_00ACD980 call

static int VehicleIndex(void* doc, void* node)
{
    int i = 0;
    for (void* n = GAME(XmlFirstFn, FN_XML_FIRST)(doc, "Vehicle"); n; n = GAME(XmlNextFn, FN_XML_NEXT)(doc, n, "Vehicle"), i++)
        if (n == node)
            return i;
    return -1;
}

// An added car needs <name>_veh.xtbl and <name>.xtbl. If they are missing (the car's own mod was removed, but a table
// that lists it is still there), the game takes another car's file in its place and crashes on it, which would lose
// every added car after this one too. Such a car is left out instead.
static bool HasFiles(void* node)
{
    const char* name = ((const char*(__cdecl*)(void*, const char*))FN_XML_TEXT)(node, "Name");
    if (!name || !*name) return false;
    for (const char* format : {"%s_veh.xtbl", "%s.xtbl"})
    {
        char file[0x101];
        _snprintf(file, sizeof file, format, name);
        file[sizeof file - 1] = 0;
        if (((char(__cdecl*)(const char*))FN_FILE_EXISTS)(file)) continue;
        static std::set<std::string> logged;
        if (logged.insert(name).second)
            Log("new vehicles: WARNING: %s is listed in vehicles.xtbl, but %s is missing (is the car's mod removed?): this car is left out", name, file);
        return false;
    }
    return true;
}

// Both collectors ask for every <Vehicle> in order. FUN_00ACD530 copies the names into a stack buffer for 132 (0x84) of
// them without a check, so an added car past the 132nd is left out.
static const int MAX_ADDED = 132;
static bool HasRoom(int index, void* node)
{
    static int last = -1, taken;
    if (index <= last) taken = 0;               // the next collector starts at the first entry
    last = index;
    if (index < VANILLA_VEHICLES || !HasFiles(node)) return false;
    if (taken++ < MAX_ADDED) return true;
    const char* name = ((const char*(__cdecl*)(void*, const char*))FN_XML_TEXT)(node, "Name");
    static std::set<std::string> logged;
    if (logged.insert(name).second)
        Log("new vehicles: WARNING: %s is left out: the game has room for %d added cars", name, MAX_ADDED);
    return false;
}

// stricmp(filter, entry framework) of the vehicle-name collectors: 0 = take the entry
static int __cdecl HookVehicleFilter(const char* filter, const char* fw, void* doc, void* node)
{
    int r = GAME(StricmpFn, FN_STRICMP)(filter, fw);
    if (r != 0 || _stricmp(filter, "main"))
        return r;
    int i = VehicleIndex(doc, node);
    if (i < 0)
        return r;
    if (g_SecondPass) return HasRoom(i, node) ? 0 : 1;
    return i < VANILLA_VEHICLES ? 0 : 1;   // init: the vanilla 104 only; 2nd pass: the added ones only
}

__declspec(naked) static void HeavyFilterStub()     // ESI node, EBP doc
{
    __asm
    {
        mov eax, [esp + 4]
        mov ecx, [esp + 8]
        push esi
        push ebp
        push ecx
        push eax
        call HookVehicleFilter
        add esp, 16
        ret
    }
}

__declspec(naked) static void ListFilterStub()      // ESI node, EDI doc
{
    __asm
    {
        mov eax, [esp + 4]
        mov ecx, [esp + 8]
        push esi
        push edi
        push ecx
        push eax
        call HookVehicleFilter
        add esp, 16
        ret
    }
}

static DWORD g_StartSlot;
static void __cdecl HookStartSlot(int* out, void* node, const char* key)
{
    if (!g_SecondPass)
    {
        GAME(XmlIntFn, FN_XML_INT)(out, node, key);
        return;
    }
    *out = (int)g_StartSlot;
}

static BYTE g_AddedRec[REC_SIZE];
static void* g_AddedItems[1] = { g_AddedRec };
static struct { void** items; int cap; int count; } g_AddedList = { g_AddedItems, 1, 1 };  // as FUN_004816C0 builds
static bool g_AddedVehicles, g_AddedUnlocks;    // loaded since the last unload

static void InitAddedRecord()
{
    memcpy(g_AddedRec + REC_OFS_NAME, ADDED_NAME, sizeof ADDED_NAME);
    memcpy(g_AddedRec + REC_OFS_NAME2, ADDED_NAME, sizeof ADDED_NAME);
    g_AddedRec[0x100] = ADDED_ID;
    g_AddedRec[REC_OFS_ID] = ADDED_ID;
    g_AddedRec[REC_OFS_ORDER] = ADDED_ORDER;
    g_AddedRec[REC_OFS_FLAGS] = 2 | 4;
}

static int RegisteredDlcSlots()
{
    int n = 0;
    for (DWORD s = FIRST_DLC_SLOT; s < SlotCount(); s++)
        if (GAME(SlotInfoFn, FN_SLOT_INFO)(s))
            n++;
    return n;
}

static void LoadAddedVehicles(void* frameworks)
{
    if (g_AddedVehicles || frameworks == &g_AddedList)
        return;
    g_AddedVehicles = true;
    int before = RegisteredDlcSlots();
    g_StartSlot = FIRST_ADDED_SLOT;
    for (DWORD s = FIRST_DLC_SLOT; s < SlotCount(); s++)
        if (GAME(SlotInfoFn, FN_SLOT_INFO)(s) && s + 1 > g_StartSlot)
            g_StartSlot = s + 1;
    g_SecondPass = true;
    __try { GAME(HandlerFn, FN_FW_LOAD)(&g_AddedList); }
    __except (EXCEPTION_EXECUTE_HANDLER) { Log("new vehicles: exception while loading the added vehicles"); }
    g_SecondPass = false;
    int after = RegisteredDlcSlots();
    Log("new vehicles: added vehicles (vehicles.xtbl entries after the vanilla %d): %d registered from slot %u (DLC + added slots used: %d -> %d)",
        VANILLA_VEHICLES, after - before, g_StartSlot, before, after);
}

static void __cdecl HookUnlockLoad(void* frameworks)
{
    GAME(HandlerFn, FN_UNLOCK_LOAD)(frameworks);
    if (g_AddedUnlocks || frameworks == &g_AddedList)
        return;
    g_AddedUnlocks = true;
    __try { GAME(HandlerFn, FN_UNLOCK_LOAD)(&g_AddedList); }
    __except (EXCEPTION_EXECUTE_HANDLER) { Log("new vehicles: exception while loading the added unlockables"); return; }
    Log("new vehicles: added unlockables: unlockables.xtbl read again, entries rejected at init (cars not registered yet) now loaded");
}

static void __cdecl HookUnlockUnload(void* frameworks)
{
    g_AddedUnlocks = false;         // the unload truncates every DLC-loaded unlockable, ours included
    GAME(HandlerFn, FN_UNLOCK_UNLOAD)(frameworks);
}

static void __cdecl HookFrameworkLoad(void* frameworks)
{
    GAME(HandlerFn, FN_FW_LOAD)(frameworks);
    LoadAddedVehicles(frameworks);
    EnterCriticalSection(&g_Lock);
    __try { ResolveAll(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { Log("new vehicles: exception while resolving"); }
    LeaveCriticalSection(&g_Lock);
}

static void __cdecl HookFrameworkUnload(void* frameworks)
{
    EnterCriticalSection(&g_Lock);
    for (int i = 0; i < g_N; i++)
        Unresolve(g_P[i]);
    if (g_N)
        Log("new vehicles: frameworks unloading: %d recorded entries set back to unresolved", g_N);
    for (int i = 0; i < g_N; i++)
        g_P[i].state = 0xFFFFFFFF;
    LeaveCriticalSection(&g_Lock);
    g_AddedVehicles = false;        // the unload clears slots 104..131, the added cars' too
    GAME(HandlerFn, FN_FW_UNLOAD)(frameworks);
}

// ---- install
struct CallPatch { DWORD site, target; void* hook; const char* what; };
struct PtrPatch { DWORD slot, target; void* hook; const char* what; };

static bool CallOk(const CallPatch& c)
{
    BYTE* p = (BYTE*)c.site;
    return !IsBadReadPtr(p, 5) && p[0] == 0xE8 && c.site + 5 + *(int*)(p + 1) == c.target;
}

void InstallNewVehicles()
{
    InitializeCriticalSection(&g_Lock);

    const CallPatch calls[] = {
        { CALL_CHEAT_NAME, FN_NAME_TO_SLOT, (void*)HookCheatName, "cheat vehicle name" },
        { CALL_CHEAT_VARIANT, FN_VARIANT, (void*)HookCheatVariant, "cheat vehicle variant" },
        { CALL_CHEAT_VEHICLES, FN_CHEAT_VEHICLES, (void*)HookCheatVehicles, "cheat vehicle action" },
        { CALL_SPAWN_VEHICLE, FN_SPAWN_VEHICLE, (void*)SpawnVehicleStub, "spawn group vehicle" },
        { CALL_NOTORIETY_NAME, FN_NAME_TO_SLOT, (void*)NotorietyNameStub, "notoriety vehicle" },
        { CALL_HEAVY_FILTER, FN_STRICMP, (void*)HeavyFilterStub, "vehicle parse filter" },
        { CALL_LIST_FILTER, FN_STRICMP, (void*)ListFilterStub, "vehicle list filter" },
        { CALL_START_SLOT, FN_XML_INT, (void*)HookStartSlot, "framework start slot" },
    };
    const PtrPatch ptrs[] = {
        { SLOT_FW_LOAD, FN_FW_LOAD, (void*)HookFrameworkLoad, "framework vehicles load" },
        { SLOT_FW_UNLOAD, FN_FW_UNLOAD, (void*)HookFrameworkUnload, "framework vehicles unload" },
        { SLOT_UNLOCK_LOAD, FN_UNLOCK_LOAD, (void*)HookUnlockLoad, "framework unlockables load" },
        { SLOT_UNLOCK_UNLOAD, FN_UNLOCK_UNLOAD, (void*)HookUnlockUnload, "framework unlockables unload" },
    };
    InitAddedRecord();
    // all or nothing: another executable or another mod's hook -> leave the game alone
    for (const CallPatch& c : calls)
        if (!CallOk(c))
        {
            Log("  new vehicles: unexpected code at %08X (%s: not CALL %08X), not installed", c.site, c.what, c.target);
            return;
        }
    for (const PtrPatch& p : ptrs)
        if (IsBadReadPtr((void*)p.slot, 4) || *(DWORD*)p.slot != p.target)
        {
            Log("  new vehicles: unexpected value at %08X (%s: not %08X), not installed", p.slot, p.what, p.target);
            return;
        }
    DWORD old;
    for (const CallPatch& c : calls)
    {
        VirtualProtect((void*)c.site, 5, PAGE_EXECUTE_READWRITE, &old);
        *(int*)(c.site + 1) = (int)((DWORD)c.hook - (c.site + 5));
        VirtualProtect((void*)c.site, 5, old, &old);
    }
    for (const PtrPatch& p : ptrs)
    {
        VirtualProtect((void*)p.slot, 4, PAGE_READWRITE, &old);
        *(DWORD*)p.slot = (DWORD)p.hook;
        VirtualProtect((void*)p.slot, 4, old, &old);
    }
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    Log("  new vehicles: added vehicles load after the DLC ones; cheats / spawn groups / notoriety spawns may name them");
}

