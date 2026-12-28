// content_icons.cpp -- [Content] ContentSymbols, AddedItemIcons, DlcIcons: symbols in the game's menus: clothing stores +
// wardrobe, garage, phone vehicle list, hair, weapon store / cache, rim grid, taunts + compliments, gang customization. A plus on what mods add, the game's fleur on DLC.
//
// What counts as added: names in the tables the game loads (merged) that the game's own base and DLC tables don't have;
// the Packfile Loader reports them (SrttLimits_Names). Changed vanilla entries are not marked. Rims: icons of the components
// that the merged vehicle_wheel_groups offer and the game's don't.
// Taunts and compliments: rows of customizable_action.xtbl after the game's own ones, where the loader puts new rows. The
// script's id is the row number within its kind (FUN_00833BF0). The DLCs have none.
// Gang customization: styles, looks and signs the same way (character_customization_categories.xtbl, character.xtbl,
// gang_customization.xtbl); of styles and looks the DLCs' rows come after all base ones. Vehicles: by name, as in the garage.
// DLC: the game marks clothing and garage rows itself. Phone vehicles, hair and weapons don't get its DLC flag; here it is
// looked up (weapons: the loader's "dlc weapons" list).
//
// How: the UI scripts are patched as they load (luaL_loadbuffer, after every mod's own changes and for every package's
// copy). Each list row asks srtt_symbol(kind, id, ...) and is flagged like a DLC row (is_dlc), a plus also with srtt_added;
// the lists' own DLC handling does the rest. A script that doesn't have the expected lines is loaded as it is.
// Insertions stay on their line, so line numbers in Lua errors stay right.
//
// The plus is the one the game shows over somebody who can be revived (ui_target_icon_revive, 42x42) at half its size,
// which is about as big as the DLC symbol (27x28). The lists' icons have scale 1 and auto_offset "c", so it stays centred.
//
// Addresses (Steam / GOG DX11): only read, except the luaL_loadbuffer hook.

#include "content.h"
#include "safetyhook.hpp"
#include <set>
#include <string>
#include <unordered_set>
#include <vector>

static const DWORD ADDR_LUA_LOADBUFFER = 0x00FCF890;   // cdecl (L, buf, size, name) -> 0 ok
typedef double(__cdecl* ToNumberFn)(void*, int);
typedef int(__cdecl* ToBooleanFn)(void*, int);
typedef const char*(__cdecl* ToStringFn)(void*, int, size_t*);
typedef void(__cdecl* PushNumberFn)(void*, double);
typedef void(__cdecl* PushCClosureFn)(void*, int(__cdecl*)(void*), int);
typedef void(__cdecl* SetFieldFn)(void*, int, const char*);
typedef void(__cdecl* SetTopFn)(void*, int);
static const ToNumberFn LuaToNumber = (ToNumberFn)0x00E02360;
static const ToBooleanFn LuaToBoolean = (ToBooleanFn)0x00E023E0;
static const ToStringFn LuaToString = (ToStringFn)0x00E02410;
static const PushNumberFn LuaPushNumber = (PushNumberFn)0x00E025A0;
static const PushCClosureFn LuaPushCClosure = (PushCClosureFn)0x00E026F0;
static const SetFieldFn LuaSetField = (SetFieldFn)0x00E02A30;
static const SetTopFn LuaSetTop = (SetTopFn)0x00E02060;
static const int LUA_GLOBALSINDEX = -10002;

typedef BYTE*(__cdecl* ByIdFn)(int);
static const ByIdFn ItemById = (ByIdFn)0x00820FA0;       // customization item (0x7C each): +0x0C name hash
static const ByIdFn VehicleByType = (ByIdFn)0x00AC0970;  // vehicle info: +0x18 name hash (of the 23-char name)
static const DWORD ADDR_OUTFIT_LIST = 0x056E2F38;        // circular: +0x04 name hash, +0x64 flags, +0x70 next
static const DWORD ADDR_GARAGE = 0x048A9020, ADDR_GARAGE_COUNT = 0x048A92C0;     // records: +0x0E WORD type
static const DWORD ADDR_PHONE_CARS = 0x0571C9A8, ADDR_PHONE_CARS_COUNT = 0x0571CC18;
static const DWORD ADDR_HAIR = 0x05707DE0, ADDR_HAIR_COUNT = 0x05707DE4;         // pointer to item*[]
static const DWORD ADDR_WEAPON_CATS = 0x01304A88;        // char*[9]
static const DWORD ADDR_STORE_WEAPONS = 0x056D5BB0, ADDR_CACHE_WEAPONS = 0x056D55C8;   // info*[cat * 20 + id]: +0 name

enum Kind { K_CLOTHING = 1, K_OUTFIT, K_GARAGE, K_PHONE, K_WEAPON, K_HAIR, K_RIM, K_TAUNT, K_COMPLIMENT, K_STYLE, K_LOOK, K_SIGN, K_GANGCAR, K_END };
static const int OWN_TAUNTS = 26, OWN_COMPLIMENTS = 30;      // in the game's customizable_action.xtbl
static const int OWN_STYLES = 16, OWN_LOOKS = 382, OWN_SIGNS = 56;     // in the game's base tables
static const DWORD BASE_STYLES = 0x05EA4114, BASE_LOOKS = 0x05EA410C;   // loaded from the base tables, added ones too
static const DWORD SIGN_ORDER = 0x05708148, SIGN_COUNT = 0x05708986;   // int[]: table row of each row in the menu; byte
static const DWORD GANG_GROUPS = 0x0570897C, GANG_GROUP_COUNT = 0x05708985;    // 0x14 each: info*[], number, +8 locked; byte
static const DWORD GANG_ORDER_GROUP = 0x05708048, GANG_ORDER_CAR = 0x05707F48;  // char[]: group and car of each row, sorted
static std::unordered_set<DWORD> g_Items, g_Outfits, g_Vehicles, g_Weapons, g_Rims;
static std::unordered_set<DWORD> g_DlcWeapons;           // the game's own
enum ListMode { M_ALL, M_GAME, M_OFF };
static int g_Mode = M_ALL;                               // ContentSymbols
static bool g_Plus = true, g_Dlc = true;                 // AddedItemIcons, DlcIcons
static safetyhook::InlineHook g_LoadHook;

// ---- what mods added (from the loader) ------------------------------------------------------------
static std::string LowerOf(std::string s)
{
    for (char& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

static DWORD NameHash(const std::string& s)       // the game's FUN_00DA2A90(name, 0, -1)
{
    DWORD c = 0;
    for (char ch : LowerOf(s))
    {
        c ^= (BYTE)ch;
        for (int k = 0; k < 8; k++) c = (c & 1) ? (c >> 1) ^ 0xEDB88320 : c >> 1;
    }
    return c;
}

void SetAddedNames(const char* list, const std::vector<std::string>& names)
{
    struct { const char* name; std::unordered_set<DWORD>* set; size_t cut; } LISTS[] = {
        {"items", &g_Items, 0}, {"outfits", &g_Outfits, 0}, {"vehicles", &g_Vehicles, 23}, {"weapons", &g_Weapons, 0},
        {"rims", &g_Rims, 0}, {"dlc weapons", &g_DlcWeapons, 0}};
    for (auto& l : LISTS)
        if (_stricmp(l.name, list) == 0)
        {
            l.set->clear();
            for (auto& n : names) l.set->insert(NameHash(l.cut ? n.substr(0, l.cut) : n));
        }
}

// ---- Lua helpers ---------------------------------------------------------------------------------
static bool HasName(const std::unordered_set<DWORD>& set, const char* name) { return set.count(NameHash(name)) != 0; }

enum What { W_GAME, W_ADDED, W_DLC };      // W_DLC only where the game's own list doesn't get the DLC flag

static int CarOf(BYTE* info)
{
    if (!info) return W_GAME;
    if (g_Vehicles.count(*(DWORD*)(info + 0x18))) return W_ADDED;
    return *(BYTE*)(info + 0x1C) != 0xFF ? W_DLC : W_GAME;      // what the garage list gets as is_dlc (FUN_005F9FC0)
}

static int CarIn(DWORD list, DWORD countAddr, int id)
{
    // the engine hands the row to the script BEFORE it raises the count (FUN_005F9FC0, FUN_0083CC20), so while the
    // list is being filled the row's id == count; its record is already in the list
    if (id < 0 || id > *(int*)countAddr) return W_GAME;
    BYTE* rec = ((BYTE**)list)[id];
    BYTE* info = rec ? VehicleByType(*(WORD*)(rec + 0x0E)) : nullptr;
    return CarOf(info);
}

static int TableRow(int id, int own, DWORD baseCount)
{
    if (id < own) return W_GAME;
    return id < *(int*)baseCount ? W_ADDED : W_DLC;
}

// a row of the gang vehicle menu, which leaves out locked groups (FUN_00838710, FUN_00839630)
static BYTE* GangCar(int id)
{
    BYTE* groups = *(BYTE**)GANG_GROUPS;
    int all = 0;
    for (int g = 0; g < *(BYTE*)GANG_GROUP_COUNT; g++) all += *(int*)(groups + g * 0x14 + 4);
    for (int i = 0, row = 0; i < all; i++)
    {
        BYTE* group = groups + ((char*)GANG_ORDER_GROUP)[i] * 0x14;
        if (group[8] != 1 && row++ == id) return (*(BYTE***)group)[((char*)GANG_ORDER_CAR)[i]];
    }
    return nullptr;
}

static int Classify(int kind, double value, const char* category, bool cache)
{
    int id = (int)value;
    __try
    {
        switch (kind)
        {
        case K_CLOTHING:
        {
            BYTE* item = id >= 0 ? ItemById(id) : nullptr;
            return item && g_Items.count(*(DWORD*)(item + 0x0C)) ? W_ADDED : W_GAME;
        }
        case K_OUTFIT:
        {
            BYTE *head = *(BYTE**)ADDR_OUTFIT_LIST, *o = head;
            for (int n = 0, guard = 0; o && guard < 4096; guard++)
            {
                DWORD flags = *(DWORD*)(o + 0x64);
                if (flags && !(flags & 0x10) && n++ == id) return g_Outfits.count(*(DWORD*)(o + 0x04)) ? W_ADDED : W_GAME;
                o = *(BYTE**)(o + 0x70);
                if (o == head) break;
            }
            return W_GAME;
        }
        case K_GARAGE: return CarIn(ADDR_GARAGE, ADDR_GARAGE_COUNT, id);
        case K_PHONE: return CarIn(ADDR_PHONE_CARS, ADDR_PHONE_CARS_COUNT, id);
        case K_WEAPON:
        {
            if (!category || id < 0 || id >= 20) return W_GAME;
            for (int c = 0; c < 9; c++)
            {
                const char* name = ((const char**)ADDR_WEAPON_CATS)[c];
                if (!name || _stricmp(name, category) != 0) continue;
                const char** info = ((const char***)(cache ? ADDR_CACHE_WEAPONS : ADDR_STORE_WEAPONS))[c * 20 + id];
                if (!info || !*info) return W_GAME;
                return HasName(g_Weapons, *info) ? W_ADDED : HasName(g_DlcWeapons, *info) ? W_DLC : W_GAME;
            }
            return W_GAME;
        }
        case K_HAIR:
        {
            BYTE** list = *(BYTE***)ADDR_HAIR;
            if (!list || id < 0 || id >= *(int*)ADDR_HAIR_COUNT || !list[id]) return W_GAME;
            if (g_Items.count(*(DWORD*)(list[id] + 0x0C))) return W_ADDED;
            return *(BYTE*)(list[id] + 0x78) != 0xFF ? W_DLC : W_GAME;
        }
        case K_RIM: return g_Rims.count((DWORD)(__int64)value) ? W_ADDED : W_GAME;    // image name hash, signed or not
        case K_TAUNT: return id >= OWN_TAUNTS ? W_ADDED : W_GAME;
        case K_COMPLIMENT: return id >= OWN_COMPLIMENTS ? W_ADDED : W_GAME;
        case K_STYLE: return TableRow(id, OWN_STYLES, BASE_STYLES);
        case K_LOOK: return TableRow(id, OWN_LOOKS, BASE_LOOKS);
        case K_SIGN: return id >= 0 && id < *(BYTE*)SIGN_COUNT && ((int*)SIGN_ORDER)[id] >= OWN_SIGNS ? W_ADDED : W_GAME;
        case K_GANGCAR: return CarOf(GangCar(id));
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        static bool logged;
        if (!logged) { logged = true; Log("added items: fault while looking up kind %d id %d -- not marked", kind, id); }
    }
    return W_GAME;
}

enum Symbol { S_KEEP, S_PLUS, S_DLC, S_NONE };     // S_KEEP: as the game has it, S_NONE: also no DLC symbol of the game's

static int SymbolFor(int kind, int what)
{
    bool gameList = kind == K_CLOTHING || kind == K_OUTFIT || kind == K_GARAGE;      // the game shows its DLC symbol here
    if (g_Mode == M_OFF) return S_NONE;
    if (g_Mode == M_GAME && !gameList) return S_KEEP;
    if (what == W_ADDED && g_Plus) return S_PLUS;
    if (!g_Dlc) return S_NONE;
    return what == W_DLC && !gameList ? S_DLC : S_KEEP;
}

// srtt_symbol(kind, id [, category, cache]) -> Symbol
static int __cdecl LuaSymbol(void* L)
{
    int kind = (int)LuaToNumber(L, 1), symbol = S_KEEP;
    if (kind >= 1 && kind < K_END)
        symbol = SymbolFor(kind, Classify(kind, LuaToNumber(L, 2), kind == K_WEAPON ? LuaToString(L, 3, nullptr) : nullptr,
                                          kind == K_WEAPON && LuaToBoolean(L, 4)));
    static bool logged[K_END][2];                 // the first row of each kind and symbol goes to the log
    if ((symbol == S_PLUS || symbol == S_DLC) && !logged[kind][symbol == S_DLC])
    {
        static const char* NAMES[] = {"", "clothing", "outfits", "garage", "phone vehicles", "weapons", "hair", "rims", "taunts", "compliments", "gang styles",
                                      "gang members", "gang signs", "gang vehicles"};
        logged[kind][symbol == S_DLC] = true;
        Log("added items: marked in the menus: %s%s", NAMES[kind], symbol == S_DLC ? " (DLC)" : "");
    }
    LuaPushNumber(L, symbol);
    return 1;
}

// ---- script patches ------------------------------------------------------------------------------
// puts code in front of the closing "end" of a top-level function, on that line
static bool AtFunctionEnd(std::string& s, const char* function, const std::string& code)
{
    size_t f = s.find(std::string("function ") + function + "(");
    if (f == std::string::npos || (f && s[f - 1] != '\n')) return false;
    size_t next = s.find("\nfunction ", f), e = f;
    do
    {
        e = s.find("\nend", e + 1);
        if (e == std::string::npos || (next != std::string::npos && e > next)) return false;
    } while (e + 4 < s.size() && !strchr(" \t\r\n", s[e + 4]));
    s.insert(e + 1, code + " ");
    return true;
}

static bool After(std::string& s, const char* anchor, const std::string& code, size_t from = 0, size_t* at = nullptr)
{
    size_t p = s.find(anchor, from);
    if (p == std::string::npos) return false;
    s.insert(p + strlen(anchor), code);
    if (at) *at = p + strlen(anchor) + code.size();
    return true;
}

static std::string RowCode(const std::string& row, const std::string& args)
{
    return "local srtt_r = " + row + " if srtt_r ~= nil then local srtt_s = srtt_symbol(" + args + ") "
           "if srtt_s == 1 then srtt_r.is_dlc = true srtt_r.srtt_added = true elseif srtt_s == 2 then srtt_r.is_dlc = true "
           "elseif srtt_s == 3 then srtt_r.is_dlc = false end end";
}

// the weapon grid learns its category only when it is drawn. A script that mixes categories in one grid can give a row its
// own: srtt_added_cat
static const char* WEAPON_ROW =
    "local srtt_r = Weapon_grid_data[grid_idx] if srtt_r ~= nil then srtt_r.srtt_added_weapon = true "
    "srtt_r.srtt_added_cache = Store_weapon_is_cache end";

// The mark is a copy of the grid's background bitmap, beside the button in the grid's group (top left corner of the cell).
// Copies stay with the original's parent: vint_object_clone looks for another parent only in the document whose script is
// running, and the grid is in a different one. So the original has to be a child of the grid's group itself. (The line of a
// category title isn't: such marks belong to the title, which is hidden, and every title drawn later copies them along.)
static const char* GRID_MARK =
    "local srtt_m = button_data.srtt_added == true and 1 or 0 "
    "if button_data.srtt_added_weapon then srtt_m = srtt_symbol(5, button_data.id, "
    "button_data.srtt_added_cat or self.data[cat_index].category, button_data.srtt_added_cache) end "
    "if srtt_m == 1 or srtt_m == 2 then "
    "local srtt_o = Vdo_base_object:clone(self.bg.handle) "
    "local srtt_h = (self.button_w < self.button_h and self.button_w or self.button_h) * 0.5 - 13 "
    "local srtt_z = srtt_m == 1 and 0.5 or 1 "
    "srtt_o:set_image(srtt_m == 1 and \"ui_target_icon_revive\" or \"ui_store_icon_dlc\") "
    "srtt_o:set_property(\"auto_offset\", \"c\") srtt_o:set_scale(srtt_z, srtt_z) srtt_o:set_color(1, 1, 1) "
    "srtt_o:set_alpha(1) srtt_o:set_depth(-8) srtt_o:set_anchor(new_x - srtt_h, new_y - srtt_h) srtt_o:set_visible(true) "
    "if self.srtt_marks == nil then self.srtt_marks = {} end self.srtt_marks[#self.srtt_marks + 1] = srtt_o end ";

static const char* GRID_CLEAN =
    " if self.srtt_marks ~= nil then for i = 1, #self.srtt_marks do self.srtt_marks[i]:object_destroy() end self.srtt_marks = nil end";

static const char* LIST_PLUS = "button.icon1:set_image(\"ui_target_icon_revive\") button.icon1:set_scale(0.5, 0.5) end";
static const char* LIST_DLC = "button:set_icon(BUTTON_TOGGLE_ICON_TYPE_DLC, BUTTON_TOGGLE_ICON_TYPE_NONE)";

// the patched script in out, or false: not one of ours / not the expected lines
static bool PatchScript(const std::string& in, std::string& out, const char*& what)
{
    struct Row { const char* script; const char* function; const char* row; const char* args; };
    static const Row ROWS[] = {
        {"clothing", "store_clothing_item_add", "Store_common_sub_menu[menu_idx]", "is_outfit == true and 2 or 1, item_id"},
        {"garage", "garage_populate_car_list", "item", "3, id"},
        {"phone vehicles", "cell_phone_garage_populate", "Garage_list_data[idx]", "4, vehicle_index"},
        {"hair", "store_character_hair_item_add", "item", "6, hair_item"},
        {"rims", "store_vehicle_populate_rim_grid", "item", "7, image_crc"},
        {"taunts", "store_character_movement_add_item", "item",
         "item.anim_grp == \"taunt_style\" and 8 or item.anim_grp == \"compliment_style\" and 9 or 0, id"},
        {"gang", "store_gang_category_add", "new_item", "10, id"},
        {"gang", "store_gang_character_add", "new_item", "11, id"},
        {"gang", "store_gang_sign_add", "new_item", "12, new_item.id"},
        {"gang", "store_gang_vehicle_add", "new_item", "13, new_item.id"},
    };
    out = in;
    what = nullptr;
    if (in.find("srtt_symbol(") != std::string::npos) return false;      // already patched
    for (auto& r : ROWS)
        if (AtFunctionEnd(out, r.function, RowCode(r.row, r.args))) what = r.script;
    if (AtFunctionEnd(out, "store_weapon_grid_add_items", WEAPON_ROW))
    {
        AtFunctionEnd(out, "store_weapon_grid_add_thrown_items", WEAPON_ROW);
        what = "weapons";
    }
    if (what) return true;

    if (in.find("function Vdo_mega_list:draw_single_item(") != std::string::npos)
    {
        size_t at = 0;
        what = "list";
        // a new row; a locked or bought one gets the game's own icon right after this. Then: the highlight leaves a row
        return After(out, LIST_DLC, std::string(" if item.srtt_added == true and not item.is_locked and "
                                                "(item.equipped ~= nil or not item.is_purchased) then ") + LIST_PLUS, 0, &at)
            && After(out, LIST_DLC, std::string(" if self.data[idx].srtt_added == true then ") + LIST_PLUS, at);
    }
    if (in.find("function Vdo_grid_list:draw_items(") != std::string::npos)
    {
        size_t p = out.find("self.prev_title = button_data.title");
        what = "grid";
        if (p == std::string::npos) return false;
        out.insert(p, GRID_MARK);
        return After(out, "function Vdo_grid_list:cleanup()", GRID_CLEAN);
    }
    return false;
}

static int __cdecl LoadBufferDetour(void* L, const char* buf, size_t size, const char* name)
{
    bool noPlus = !g_Plus || (g_Items.empty() && g_Outfits.empty() && g_Vehicles.empty() && g_Weapons.empty() && g_Rims.empty());
    bool nothing = g_Mode == M_GAME && g_Dlc && noPlus;      // then the menus are as the game has them
    if (nothing || !L || !buf || size < 64 || size > 4000000 || buf[0] == 0x1B)
        return g_LoadHook.ccall<int>(L, buf, size, name);
    std::string out;
    const char* what;
    bool ok = PatchScript(std::string(buf, size), out, what);
    static std::set<std::string> logged;          // the UI thread only
    if (what && logged.insert(std::string(what) + (ok ? "+" : "-")).second)
        Log(ok ? "added items: %s script patched" : "added items: the %s script has unexpected lines -- not patched", what);
    if (!ok) return g_LoadHook.ccall<int>(L, buf, size, name);

    LuaPushCClosure(L, LuaSymbol, 0);
    LuaSetField(L, LUA_GLOBALSINDEX, "srtt_symbol");
    int r = g_LoadHook.ccall<int>(L, out.c_str(), out.size(), name);
    if (r == 0) return 0;
    const char* msg = LuaToString(L, -1, nullptr);
    Log("added items: patched %s script doesn't load (%s) -- using the original", what, msg ? msg : "?");
    LuaSetTop(L, -2);
    return g_LoadHook.ccall<int>(L, buf, size, name);
}

// ---- install -------------------------------------------------------------------------------------
void InstallAddedIcons()
{
    static const char* MODES[] = {"all", "game", "off"};
    char mode[16];
    GetPrivateProfileStringA("Content", "ContentSymbols", "all", mode, sizeof(mode), g_IniPath);
    g_Mode = M_ALL;
    for (int m = M_ALL; m <= M_OFF; m++)
        if (_stricmp(mode, MODES[m]) == 0) g_Mode = m;
    g_Plus = IniInt("Content", "AddedItemIcons", 1) != 0;
    g_Dlc = IniInt("Content", "DlcIcons", 1) != 0;
    static const struct { DWORD addr; BYTE b[8]; } CHECKS[] = {
        {ADDR_LUA_LOADBUFFER, {0x83, 0xEC, 0x08, 0x8B, 0x44, 0x24, 0x10, 0x8B}},   // or a JMP of another mod's hook
        {0x00E02360, {0x8B, 0x44, 0x24, 0x08, 0x8B, 0x4C, 0x24, 0x04}},
        {0x00E023E0, {0x8B, 0x44, 0x24, 0x08, 0x8B, 0x4C, 0x24, 0x04}},
        {0x00E025A0, {0x8B, 0x44, 0x24, 0x04, 0xDD, 0x44, 0x24, 0x08}},
    };
    for (auto& c : CHECKS)
    {
        bool hooked = c.addr == ADDR_LUA_LOADBUFFER && *(BYTE*)c.addr == 0xE9;
        if (!hooked && !Matches(c.addr, c.b, sizeof(c.b)))
        {
            Log("  added items: unexpected code at 0x%08X -- no symbols in the menus", c.addr);
            return;
        }
    }
    auto h = safetyhook::InlineHook::create((void*)ADDR_LUA_LOADBUFFER, (void*)&LoadBufferDetour);
    if (!h) { Log("  added items: luaL_loadbuffer hook failed -- no symbols in the menus"); return; }
    g_LoadHook = std::move(*h);
    Log("  added items: symbols in the menus: ContentSymbols=%s, AddedItemIcons=%d, DlcIcons=%d", MODES[g_Mode], g_Plus, g_Dlc);
}

// Offline test: symbol of a kind and class (enum What) with the given settings
extern "C" __declspec(dllexport) int __cdecl OfflineSymbol(int mode, int plus, int dlc, int kind, int what)
{
    g_Mode = mode; g_Plus = plus != 0; g_Dlc = dlc != 0;
    return SymbolFor(kind, what);
}

// Offline test: class (enum What) of a menu row
extern "C" __declspec(dllexport) int __cdecl OfflineClass(int kind, int id) { return Classify(kind, id, nullptr, false); }

// Offline test: patches a script file as the game would get it. -> 1 patched, 0 left as it is
extern "C" __declspec(dllexport) int __cdecl OfflineAddedPatch(const char* inPath, const char* outPath)
{
    std::string in, out;
    FILE* f = fopen(inPath, "rb");
    if (!f) return -1;
    char b[4096];
    for (size_t n; (n = fread(b, 1, sizeof(b), f)) > 0;) in.append(b, n);
    fclose(f);
    const char* what;
    if (!PatchScript(in, out, what)) return 0;
    f = fopen(outPath, "wb");
    if (!f) return -1;
    fwrite(out.data(), 1, out.size(), f);
    fclose(f);
    return 1;
}
