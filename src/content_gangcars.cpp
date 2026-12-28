// content_gangcars.cpp -- DLC and added cars as gang vehicles; more gang signs; choices that are no longer installed
//
// gang_customization.xtbl (gang_vehicles) lists the cars the player can choose for the gang. FUN_00838290 reads it at game
// init, before DLC and added cars are registered: FUN_00AC1530(name) returns NULL for them, the parser stores that, and
// the sort at the next world load (FUN_00838CC0 -> FUN_00838080) reads the car's text at NULL + 0x432.
//
// Here the names are kept, and the list is filled in again before every world load. By then all cars are registered.
// Left out, each with a line in the log:
//   - names that aren't registered (mod or DLC not installed, or a typing error) and cars of a DLC the player doesn't own
//   - cars without a variant "saints": the menu previews exactly that one and takes no input until it is loaded
//   - more than 127 cars per group or 128 in all: FUN_00838080 and FUN_00838CC0 count in signed bytes
//
// The three chosen cars are pointers at 0x05708970. The game saves them as one byte each, the number in the vehicle table.
// Numbers of added cars (slot 121 on) change with the installed mods, so garage.cpp also saves their name hashes and hands
// them back after loading. While a chosen car isn't installed the slot has the car of a new game, and the name stays with
// the save. The menu can't show an empty slot (FUN_008393C0 -> FUN_00A94DB0 reads NULL + 0x24): no slot is left NULL.

//
// Gang signs (Gang_Signs in the same table): FUN_00837F90 sorts them by text and counts in signed bytes, so with 128 or more
// the world load never ends. Here they are sorted instead: 255, the count and the number in a save are one byte.
//
// Gang members: the save has the name hashes of four looks. A look that isn't installed any more is loaded as NULL, and the
// next save reads NULL + 4 (FUN_00838E40). Such a slot becomes "random" of the generic Saints, like the game does it for the
// DLC's looks (FUN_00839090). A sign number past the end of the list becomes the sign of a new game.

#include "content.h"
#include <algorithm>
#include <set>

static const DWORD CALL_PARSE_NAME = 0x0083853C;     // FUN_00838290: info* FUN_00AC1530(name), one per listed car
static const DWORD CALL_WORLD_LOAD = 0x00707459;     // FUN_00707140 -> FUN_00838CC0: sorts the lists, sets the choices of a new game
static const DWORD SLOT_COOP = 0x0116CD68;           // co-op message handlers: the host's choices (FUN_00839120)
static const DWORD FN_CAR_BY_NAME = 0x00AC1530, FN_WORLD_LOAD = 0x00838CC0, FN_COOP = 0x00839120;
static const DWORD FN_CAR_BY_SLOT = 0x00AC0970, FN_CAR_SLOT = 0x00AC0C10, FN_VARIANT = 0x00A94DB0, FN_PACK_OK = 0x00BC01B0;
static const DWORD CHOSEN = 0x05708970;              // info*[3]
static const DWORD DEFAULTS = 0x05708988;            // BYTE[3], vehicle slots
static const DWORD GROUPS = 0x0570897C, GROUP_COUNT = 0x05708985;      // 0x14 each: +0 info**, +4 number of cars
static const DWORD CLIENT_CHOICE = 0x05D1501C;       // a co-op client's own choices, as in the save block
static const DWORD SAVE_BLOCK = 0x2B68, OFS_CHOICE = 0x23;             // BYTE[3], vehicle slots
static const DWORD LOOKS = 0x0570894C, STYLES = 0x0570895C;        // character*[4], style*[4]
static const DWORD FN_LOOK = 0x00BE7590, FN_STYLE = 0x00BE7500, FN_TEXT = 0x008491C0;    // by name; wchar_t* (text name, 0)
static const DWORD SIGN = 0x0570896C, SIGNS = 0x05708980, SIGN_COUNT = 0x05708986, SIGN_DEFAULT = 0x0570898B;   // 8 bytes each: +0 text name, +4 action
static const DWORD SIGN_ORDER = 0x05708148;          // int[], as sorted for the menu; room for 512
static const DWORD MAX_IN_GROUP = 127, MAX_CARS = 128, FIRST_ADDED_SLOT = 121;

static std::vector<std::string> g_Names;                 // in the order of the table
static std::vector<DWORD> g_Sizes;                   // cars per group, as parsed
static struct { DWORD car, slot; } g_Missing[3];     // a chosen car that isn't installed, and the slot number that stands in for it

static BYTE* CarBySlot(DWORD slot) { return ((BYTE*(__cdecl*)(DWORD))FN_CAR_BY_SLOT)(slot); }
static DWORD CarSlot(const void* info) { return ((DWORD(__cdecl*)(const void*))FN_CAR_SLOT)(info) & 0xFFFF; }
static DWORD CarHash(const BYTE* info) { return *(const DWORD*)(info + 0x18); }
static DWORD& Chosen(int i) { return ((DWORD*)CHOSEN)[i]; }

static BYTE* __cdecl HookParseName(const char* name)
{
    g_Names.push_back(name ? name : "");
    return ((BYTE*(__cdecl*)(const char*))FN_CAR_BY_NAME)(name);
}

static void LeftOut(const std::string& name, const char* why)
{
    static std::set<std::string> logged;
    if (logged.insert(name).second) Log("gang vehicles: %s left out: %s", name.c_str(), why);
}

static void FillLists()
{
    DWORD groups = Read8(GROUP_COUNT), table = Read32(GROUPS), all = 0;
    if (!table || !groups) return;
    if (g_Sizes.empty())
        for (DWORD g = 0; g < groups; g++) g_Sizes.push_back(Read32(table + g * 0x14 + 4));
    std::set<const BYTE*> seen;
    size_t at = 0;
    DWORD added = 0;
    for (DWORD g = 0; g < groups; g++)
    {
        BYTE** cars = *(BYTE***)(table + g * 0x14);
        DWORD n = 0;
        for (DWORD i = 0; i < g_Sizes[g] && at < g_Names.size(); i++)
        {
            const std::string& name = g_Names[at++];
            BYTE* info = ((BYTE*(__cdecl*)(const char*))FN_CAR_BY_NAME)(name.c_str());
            if (!info) LeftOut(name, "no such car (is its mod or DLC installed?)");
            else if (!((char(__cdecl*)(int, int, int))FN_PACK_OK)(info[0x1C], 1, 0)) LeftOut(name, "its DLC isn't available");
            else if ((((DWORD(__cdecl*)(const BYTE*, const char*))FN_VARIANT)(info, "saints") & 0xFFFF) == 0xFFFF)
                LeftOut(name, "it has no variant named \"saints\"");
            else if (seen.count(info)) continue;     // listed by two mods
            else if (n >= MAX_IN_GROUP || all >= MAX_CARS) LeftOut(name, "the list is full");
            else
            {
                seen.insert(info);
                cars[n++] = info;
                all++;
                if (CarSlot(info) >= 104) added++;
            }
        }
        *(DWORD*)(table + g * 0x14 + 4) = n;
    }
    static DWORD logged = ~0u;
    if (logged != all) Log("gang vehicles: %u cars to choose from, %u of them DLC / added cars", all, added);
    logged = all;
}

// the car a new game has in this slot, else the first of the list
static DWORD StandIn(int i)
{
    if (BYTE* info = CarBySlot(Read8(DEFAULTS + i))) return (DWORD)info;
    DWORD table = Read32(GROUPS);
    for (DWORD g = 0; table && g < Read8(GROUP_COUNT); g++)
        if (Read32(table + g * 0x14 + 4)) return *(DWORD*)Read32(table + g * 0x14);
    return 0;
}

static void NoEmptySlot()
{
    for (int i = 0; i < 3; i++) if (!Chosen(i)) Chosen(i) = StandIn(i);
}

static void NoMissingLook()
{
    DWORD random = ((DWORD(__cdecl*)(const char*))FN_LOOK)("npc_questionmark"), generic = ((DWORD(__cdecl*)(const char*))FN_STYLE)("generic");
    if (!random || !generic) return;
    for (DWORD i = 0; i < 4; i++)
    {
        DWORD &look = *(DWORD*)(LOOKS + i * 4), &style = *(DWORD*)(STYLES + i * 4);
        if (look && (style || look != random)) continue;
        Log("gang members: the look chosen in slot %u isn't installed: random Saints instead", i + 1);
        look = random;
        style = generic;
    }
    DWORD signs = Read32(SIGNS), at = Read32(SIGN) - signs;
    if (signs && at >= Read8(SIGN_COUNT) * 8u)
    {
        Log("gang sign: the chosen one (number %u) isn't installed", at / 8 + 1);
        *(DWORD*)SIGN = signs + Read8(SIGN_DEFAULT) * 8;
    }
}

static void SortSigns(DWORD count)
{
    std::vector<std::pair<std::wstring, int>> signs;
    for (DWORD i = 0; i < count; i++)
    {
        const wchar_t* text = ((const wchar_t*(__cdecl*)(DWORD, int))FN_TEXT)(Read32(Read32(SIGNS) + i * 8), 0);
        signs.push_back({text ? text : L"", (int)i});
    }
    std::sort(signs.begin(), signs.end());
    for (DWORD i = 0; i < count; i++) ((int*)SIGN_ORDER)[i] = signs[i].second;
}

static void __cdecl HookWorldLoad()
{
    BYTE signs = Read8(SIGN_COUNT);
    *(BYTE*)SIGN_COUNT = 0;                          // for the game's own sort only
    memset(g_Missing, 0, sizeof g_Missing);
    FillLists();
    ((void(__cdecl*)())FN_WORLD_LOAD)();
    *(BYTE*)SIGN_COUNT = signs;
    SortSigns(signs);
    NoEmptySlot();
}

static void __cdecl HookCoop(DWORD a, DWORD b, DWORD c, DWORD d)
{
    ((void(__cdecl*)(DWORD, DWORD, DWORD, DWORD))FN_COOP)(a, b, c, d);
    NoEmptySlot();                                   // the host may have cars and looks that aren't installed here
    NoMissingLook();
}

// ---- for garage.cpp ------------------------------------------------------------------------------------
static bool g_On;

GangCars GangCarsOf(const BYTE* save)                // the names behind the numbers of a save made just now
{
    GangCars out{};
    for (int i = 0; g_On && i < 3; i++)
    {
        DWORD slot = save[SAVE_BLOCK + OFS_CHOICE + i];
        const BYTE* info = slot >= FIRST_ADDED_SLOT ? CarBySlot(slot) : nullptr;
        if (g_Missing[i].car && slot == g_Missing[i].slot) out.car[i] = g_Missing[i].car;     // still the stand-in
        else if (info) out.car[i] = CarHash(info);
    }
    return out;
}

// The game has loaded its choices by number. client: a co-op client keeps its own ones aside, the live ones are the host's
void GangCarsLoaded(const GangCars& saved, bool client)
{
    if (!g_On) return;
    memset(g_Missing, 0, sizeof g_Missing);
    NoMissingLook();
    for (int i = 0; i < 3; i++)
    {
        BYTE& aside = *(BYTE*)(CLIENT_CHOICE + OFS_CHOICE + i);
        DWORD was = client ? aside : CarSlot((void*)Chosen(i)), info = client ? (DWORD)CarBySlot(was) : Chosen(i);
        if (!saved.car[i])
        {
            if (!info) info = StandIn(i);
        }
        else if (!info || CarHash((BYTE*)info) != saved.car[i])
        {
            info = 0;
            DWORD slots = Read32(0x00AC0976);        // the table's size, as vehicles.cpp left it
            for (DWORD s = FIRST_ADDED_SLOT; s < slots && s < 0xFF && !info; s++)
                if (BYTE* c = CarBySlot(s)) if (CarHash(c) == saved.car[i]) info = (DWORD)c;
            if (info) Log("gang vehicles: the car chosen in slot %d has another number now, found by name", i + 1);
            else
            {
                info = StandIn(i);
                g_Missing[i] = {saved.car[i], CarSlot((void*)info)};
                Log("gang vehicles: the car chosen in slot %d isn't installed: another one stands in until it is back", i + 1);
            }
        }
        if (client) aside = (BYTE)CarSlot((void*)info);
        else Chosen(i) = info;
    }
}

void InstallGangCars()
{
    if (CallTarget(CALL_PARSE_NAME) != FN_CAR_BY_NAME || CallTarget(CALL_WORLD_LOAD) != FN_WORLD_LOAD || Read32(SLOT_COOP) != FN_COOP)
    {
        Log("  gang vehicles: unexpected code at %08X / %08X / %08X, not installed", CALL_PARSE_NAME, CALL_WORLD_LOAD, SLOT_COOP);
        return;
    }
    Write32(CALL_PARSE_NAME + 1, (DWORD)HookParseName - (CALL_PARSE_NAME + 5));
    Write32(CALL_WORLD_LOAD + 1, (DWORD)HookWorldLoad - (CALL_WORLD_LOAD + 5));
    Write32(SLOT_COOP, (DWORD)HookCoop);
    g_On = true;
    Log("  gang vehicles: gang_customization.xtbl may list DLC and added cars; the chosen ones are saved by name");
    Log("  gang signs: 127 -> 255; looks of gang members that aren't installed any more are replaced");
}
