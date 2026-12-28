// content_stores.cpp -- clothing store rows for items and outfits of the DLC tables
//
// Saints Row: The Third (SaintsRowTheThird_DX11.exe, no-ASLR retail build).
// The game fills the clothing stores once: FUN_00829B80 (base tables, at start) calls the parser
// FUN_00829690 (customization_stores.xtbl). The dlcN_customization_* tables come seconds later, in the main menu
// (FUN_00481940 -> FUN_004819D0 runs the load handlers of every content type, "customize_item" = FUN_008214A0, then
// "customize_item_key" = FUN_00822120, which writes the pack ids of DLC content in the BASE tables). So the parser
// - doesn't know anything from the DLC tables: an item leaves an empty row, an outfit reads address 0x78 (crash);
// - takes nobody for an owner: DLC content of the base tables (Is_DLC) is left out for owners too;
// - doesn't go on to the next row after an outfit that isn't owned, so the rest of them is lost.
//
// Here the rows are read once, kept by name, and the stores are filled from them
// - in place of FUN_00829690 (call 0x00829C2E): base content;
// - after every DLC load (call 0x00481960; the packs count as loaded only once FUN_004819D0 is through);
// - before / after a DLC unload (call 0x00481980 -> FUN_00481BB0): first emptied, because the DLC records and their
//   memory go away, then filled again with what is left.
// Who may buy what stays the game's own check: FUN_004821F0(owner byte).
//
// Store record, 0x133C bytes, array *(0x056E2F18), count *(0x056E2F1C): +0 name, +4 allow_wardrobe, +8 -> +0x13C if
// it has items, +0xC item count (max 255), +0x10 outfits (max 73), +0x138 outfit count, +0x13C items of 0xC bytes
// {item, variants, variant count}. The store menu goes the other way: every variant (+0x28, count +0x68) and outfit
// (+0x20, count +0x60) lists the stores that sell it (FUN_00820910 / FUN_00820950), 16 at most. Only the parser writes
// these lists, so they can be emptied at any time. The records stay where they are: the game keeps pointers to them.
// Item 0x7C bytes: +0x2C variants (0x70 bytes, +0xC name), +0x30 their number, +0x78 owner byte.
// Outfit: +4 name hash, +0x6C set = made by the player, +0x70 next (ring from *(0x056E2F38)), +0x78 owner byte.
//
// store_weapons.xtbl needs nothing: FUN_00816ED0 reads it with every world (FUN_00707140), after the DLC weapons, and
// FUN_00815670 asks for the owner each time the store opens.
//
// Clothing that comes from an unlockable (Clothes, Outfit) is given to the player, and then sold by EVERY clothing store:
// the menu FUN_0082CC20 goes through all unlocked entries and adds their items (FUN_0071BE30, calls 0x0082D02F) and outfit
// (FUN_0071BF00, calls 0x0082CDCE and 0x0082D03B). An entry of unlockables.xtbl can name its stores instead,
// in <Type><Clothes> (next to <Items>, for all of them) or <Type><Outfit>:
//     <Stores><Store>Lets_Pretend</Store><Store>Planet_Saints</Store></Stores>
// Then only those sell it; an empty list = none does. What the unlock gives stays the same. The tag is read at the end of the
// parser's loop (call 0x0071DC9D, next <Unlockable>), the menu's store is *(0x057072C0).

#include "content.h"
#include <cstring>
#include <map>

static const DWORD CALL_PARSE = 0x00829C2E, FN_PARSE = 0x00829690;
static const DWORD CALL_LOAD = 0x00481960, CALL_FIRST_LOAD = 0x0048194F, FN_LOAD = 0x004819D0;
static const DWORD CALL_UNLOAD = 0x00481980, FN_UNLOAD = 0x00481BB0;
static const DWORD STORES = 0x056E2F18, STORE_COUNT = 0x056E2F1C, ITEM_COUNT = 0x056E2F08, OUTFITS = 0x056E2F38;
static const DWORD OP_ITEMS = 0x00829852;               // add eax, item table
static const DWORD OP_NAMES = 0x0082983F;               // mov ecx, item names (name -> number)
static const DWORD STORE_SIZE = 0x133C, ITEM_SIZE = 0x7C, VARIANT_SIZE = 0x70;
static const DWORD CALL_NEXT = 0x0071DC9D, FN_NEXT = 0x00DAFBE0;
static const DWORD CALL_OUTFIT = 0x0082CDCE, CALL_OUTFIT_ITEMS = 0x0082D03B, FN_OUTFIT = 0x0071BF00;
static const DWORD CALL_ITEMS = 0x0082D02F, FN_ITEMS = 0x0071BE30;
static const DWORD OP_UNLOCKABLES = 0x0071A4F2, MENU_STORE = 0x057072C0;
static const DWORD MAX_ITEMS = 255, MAX_OUTFITS = 73, MAX_SELLERS = 16;

typedef void* (__cdecl* OpenFn)(const char*, void*, int);
typedef void* (__cdecl* FirstFn)(void*, const char*);
typedef void* (__cdecl* NextFn)(void*, void*, const char*);
typedef const char* (__cdecl* TextFn)(void*, const char*);
typedef bool (__cdecl* FlagFn)(void*, const char*);
typedef void (__cdecl* CloseFn)(void*);
typedef int (__cdecl* StricmpFn)(const char*, const char*);
typedef bool (__cdecl* OwnedFn)(BYTE);
typedef short (__thiscall* FindFn)(DWORD, const char*);
typedef DWORD* (__thiscall* HashFn)(DWORD*, const char*, DWORD, DWORD);
static const OpenFn XmlOpen = (OpenFn)0x00DB0B90;
static const FirstFn XmlFirst = (FirstFn)0x00DAFBD0;
static const NextFn XmlNext = (NextFn)0x00DAFBE0;
static const TextFn XmlText = (TextFn)0x00DAFC00;
static const FlagFn XmlFlag = (FlagFn)0x00DB09C0;
static const CloseFn XmlClose = (CloseFn)0x00DAFBC0;
static const StricmpFn SameName = (StricmpFn)0x00EAE598;    // the game's stricmp
static const OwnedFn Owned = (OwnedFn)0x004821F0;
static const FindFn FindName = (FindFn)0x00DB4E90;
static const HashFn NameHash = (HashFn)0x00DA2A90;

struct ItemRow { std::string item; std::vector<std::string> variants; };        // no variants = all of them
struct StoreRows
{
    std::string name;
    std::vector<ItemRow> items;
    std::vector<std::string> outfits;
    std::vector<std::vector<DWORD>> sold;       // what the item rows of the record point to
};
static std::vector<StoreRows> g_Stores;

static std::string Text(void* node, const char* tag)
{
    const char* s = XmlText(node, tag);
    return s ? s : "";
}

static void ReadRows(void* table)
{
    for (void* st = XmlFirst(table, "Store"); st; st = XmlNext(table, st, "Store"))
    {
        g_Stores.emplace_back();
        StoreRows& s = g_Stores.back();
        s.name = Text(st, "Name");
        void* list = XmlFirst(st, "Items");
        for (void* r = XmlFirst(list, "Store_Item"); r; r = XmlNext(list, r, "Store_Item"))
        {
            s.items.push_back({Text(r, "Item"), {}});
            void* variants = XmlFirst(r, "Variants");
            for (void* v = XmlFirst(variants, "Item_Variant"); v; v = XmlNext(variants, v, "Item_Variant"))
                s.items.back().variants.push_back(Text(v, "Variant"));
        }
        list = XmlFirst(st, "Outfits");
        for (void* r = XmlFirst(list, "Outfit_Element"); r; r = XmlNext(list, r, "Outfit_Element"))
            s.outfits.push_back(Text(r, "Outfit"));
    }
}

static DWORD FindItem(const std::string& name)
{
    int n = FindName(Read32(OP_NAMES), name.c_str());
    return n < 0 ? 0 : Read32(OP_ITEMS) + n * ITEM_SIZE;
}

static DWORD FindOutfit(const std::string& name)
{
    DWORD hash, head = Read32(OUTFITS);
    NameHash(&hash, name.c_str(), 0, ~0u);
    for (DWORD o = head; o;)
    {
        // a reused record of the player's own outfits still has the hash of the outfit it was before
        if (Read32(o + 4) == hash && !Read32(o + 0x6C)) return o;
        o = Read32(o + 0x70);
        if (o == head) break;
    }
    return 0;
}

// adds the store to the list of a variant / outfit; false = the list is full
static bool AddSeller(DWORD list, DWORD count, DWORD store)
{
    DWORD& n = *(DWORD*)count;
    for (DWORD i = 0; i < n; i++)
        if (Read32(list + i * 4) == store) return true;
    if (n >= MAX_SELLERS) return false;
    ((DWORD*)list)[n++] = store;
    return true;
}

static void EmptyStores()
{
    DWORD items = Read32(OP_ITEMS), count = Read32(ITEM_COUNT);
    for (DWORD i = 0; i < count; i++)
    {
        DWORD v = Read32(items + i * ITEM_SIZE + 0x2C), n = Read32(items + i * ITEM_SIZE + 0x30);
        for (DWORD k = 0; v && k < n; k++) *(DWORD*)(v + k * VARIANT_SIZE + 0x68) = 0;
    }
    DWORD head = Read32(OUTFITS);
    for (DWORD o = head; o;)
    {
        *(DWORD*)(o + 0x60) = 0;
        o = Read32(o + 0x70);
        if (o == head) break;
    }
    for (size_t i = 0; i < g_Stores.size(); i++)
    {
        DWORD store = Read32(STORES) + i * STORE_SIZE;
        *(DWORD*)(store + 8) = *(DWORD*)(store + 0xC) = *(DWORD*)(store + 0x138) = 0;
        g_Stores[i].sold.clear();
    }
}

struct Report
{
    int items = 0, outfits = 0, notOwned = 0;
    std::string unknown, variants, full;        // names of the current store
    static void Add(std::string& list, const std::string& name) { list += (list.empty() ? "" : ", ") + ("\"" + name + "\""); }
};

static void FillItems(StoreRows& s, DWORD store, Report& r)
{
    s.sold.reserve(MAX_ITEMS);                  // the record points into it
    DWORD& count = *(DWORD*)(store + 0xC);
    struct Entry { DWORD item, variants, count; }* rows = (Entry*)(store + 0x13C);
    for (const ItemRow& row : s.items)
    {
        DWORD item = FindItem(row.item);
        if (!item) { Report::Add(r.unknown, row.item); continue; }
        if (!Owned(Read8(item + 0x78))) { r.notOwned++; continue; }
        std::vector<DWORD> sold;
        DWORD v = Read32(item + 0x2C), n = Read32(item + 0x30);
        if (row.variants.empty())
            for (DWORD k = 0; k < n; k++) sold.push_back(v + k * VARIANT_SIZE);
        for (const std::string& name : row.variants)
        {
            DWORD k = 0;
            while (k < n && SameName((const char*)Read32(v + k * VARIANT_SIZE + 0xC), name.c_str()) != 0) k++;
            if (k < n) sold.push_back(v + k * VARIANT_SIZE);
            else Report::Add(r.variants, row.item + " / " + name);
        }
        if (sold.empty()) continue;
        // an item listed twice shares one row
        DWORD at = 0;
        while (at < count && rows[at].item != item) at++;
        if (at == count)
        {
            if (count >= MAX_ITEMS) { Report::Add(r.full, row.item); continue; }
            s.sold.emplace_back();
            rows[count++].item = item;
            r.items++;
        }
        std::vector<DWORD>& all = s.sold[at];
        bool room = true;
        for (DWORD x : sold)
        {
            bool have = false;
            for (DWORD y : all) have |= x == y;
            if (have) continue;
            if (AddSeller(x + 0x28, x + 0x68, store)) all.push_back(x);
            else room = false;
        }
        if (!room) Report::Add(r.full, row.item);
        rows[at].variants = (DWORD)all.data();
        rows[at].count = all.size();
    }
    if (count) *(DWORD*)(store + 8) = store + 0x13C;
}

static void FillOutfits(const StoreRows& s, DWORD store, Report& r)
{
    DWORD& count = *(DWORD*)(store + 0x138);
    DWORD* rows = (DWORD*)(store + 0x10);
    for (const std::string& name : s.outfits)
    {
        DWORD o = FindOutfit(name);
        if (!o) { Report::Add(r.unknown, name); continue; }
        if (!Owned(Read8(o + 0x78))) { r.notOwned++; continue; }
        bool have = false;
        for (DWORD i = 0; i < count; i++) have |= rows[i] == o;
        if (have) continue;
        if (count >= MAX_OUTFITS || !AddSeller(o + 0x20, o + 0x60, store)) { Report::Add(r.full, name); continue; }
        rows[count++] = o;
        r.outfits++;
    }
}

static void FillStores(const char* when, bool dlcLoaded)
{
    if (g_Stores.empty()) return;
    EmptyStores();
    Report r;
    for (size_t i = 0; i < g_Stores.size(); i++)
    {
        StoreRows& s = g_Stores[i];
        DWORD store = Read32(STORES) + i * STORE_SIZE;
        r.unknown.clear(); r.variants.clear(); r.full.clear();
        FillItems(s, store, r);
        FillOutfits(s, store, r);
        if (!r.unknown.empty())
            Log(dlcLoaded ? "clothing stores: %s: not in any loaded table, left out: %s" : "clothing stores: %s: not in the base tables: %s",
                s.name.c_str(), r.unknown.c_str());
        if (!r.variants.empty())
            Log("clothing stores: %s: unknown variants, left out: %s", s.name.c_str(), r.variants.c_str());
        if (!r.full.empty())
            Log("clothing stores: %s: WARNING no room for %s (a store holds %u items and %u outfits, and %u stores can sell the same one)",
                s.name.c_str(), r.full.c_str(), MAX_ITEMS, MAX_OUTFITS, MAX_SELLERS);
    }
    Log("clothing stores: %s: %d items and %d outfits on sale, %d rows of DLC that isn't %s", when, r.items, r.outfits, r.notOwned,
        dlcLoaded ? "owned" : "loaded");
}

// ---------------------------------------------------------------- <Stores> of an unlockable

struct UnlockStores { std::string name; std::vector<std::string> stores; };
static std::map<DWORD, UnlockStores> g_UnlockStores;    // by name hash

static void* __cdecl NextUnlockable(void* table, void* node, const char* tag)
{
    if (node && SameName(Text(node, "Auto_Unlock").c_str(), "Never") == 0)
    {
        std::string name = Text(node, "Name");
        DWORD hash;
        NameHash(&hash, name.c_str(), 0, ~0u);
        NeverAutoUnlock(hash, name);
    }
    void* type = node ? XmlFirst(node, "Type") : nullptr;
    void* list = nullptr;
    for (const char* kind : {"Clothes", "Outfit"})
        // merged tables can have the element twice: the game's own (it reads the first) and one with only the list
        for (void* t = type ? XmlFirst(type, kind) : nullptr; t && !list; t = XmlNext(type, t, kind)) list = XmlFirst(t, "Stores");
    if (list)
    {
        UnlockStores u;
        u.name = Text(node, "Name");
        for (void* s = XmlFirst(list, "Store"); s; s = XmlNext(list, s, "Store")) u.stores.push_back(Text(s, nullptr));
        DWORD hash;
        NameHash(&hash, u.name.c_str(), 0, ~0u);
        g_UnlockStores[hash] = u;
    }
    return XmlNext(table, node, tag);
}

// false = the entry names its stores and the one that is open isn't among them
static bool SoldHere(DWORD index)
{
    if (g_UnlockStores.empty()) return true;
    auto u = g_UnlockStores.find(Read32(Read32(OP_UNLOCKABLES) + index * 0x100));
    DWORD store = Read32(MENU_STORE);
    if (u == g_UnlockStores.end() || !store) return true;
    for (const std::string& name : u->second.stores)
        if (SameName(*(const char**)store, name.c_str()) == 0) return true;
    return false;
}

static DWORD __cdecl OutfitHook(DWORD index)
{
    return SoldHere(index) ? ((DWORD(__cdecl*)(DWORD))FN_OUTFIT)(index) : 0;
}

static DWORD __cdecl ItemsHook(DWORD index, DWORD* hashes)
{
    return SoldHere(index) ? ((DWORD(__cdecl*)(DWORD, DWORD*))FN_ITEMS)(index, hashes) : 0;
}

static void ReportUnlockStores()
{
    std::string all;
    for (auto& u : g_UnlockStores)
    {
        all += (all.empty() ? "" : ", ") + u.second.name;
        for (const std::string& name : u.second.stores)
        {
            bool known = false;
            for (const StoreRows& s : g_Stores) known |= SameName(s.name.c_str(), name.c_str()) == 0;
            if (!known) Log("clothing stores: unlockable %s: there is no store \"%s\"", u.second.name.c_str(), name.c_str());
        }
    }
    if (!all.empty()) Log("clothing stores: unlockables with their own <Stores>: %s", all.c_str());
}

// a fault costs the stores' content, not the game
static void SafeFill(const char* when, bool dlcLoaded)
{
    __try { FillStores(when, dlcLoaded); }
    __except (EXCEPTION_EXECUTE_HANDLER) { Log("clothing stores: EXCEPTION 0x%08X %s", GetExceptionCode(), when); }
}

static bool __cdecl ParseStores(const char* file)
{
    void* table = XmlOpen(file, nullptr, 0);
    if (!table) return false;
    g_Stores.clear();
    ReadRows(table);
    DWORD n = g_Stores.size();
    BYTE* records = n ? TableAlloc(n * STORE_SIZE, STORE_SIZE) : nullptr;
    if (!records) { n = 0; g_Stores.clear(); }
    void* st = XmlFirst(table, "Store");
    for (DWORD i = 0; i < n; i++, st = XmlNext(table, st, "Store"))
    {
        *(const char**)(records + i * STORE_SIZE) = g_Stores[i].name.c_str();
        records[i * STORE_SIZE + 4] = XmlFlag(XmlFirst(st, "Flags"), "allow_wardrobe");
    }
    XmlClose(table);
    *(DWORD*)STORES = (DWORD)records;
    *(DWORD*)STORE_COUNT = n;
    SafeFill("at the start", false);
    return true;
}

// FUN_00829690: file name in EAX, one cdecl argument (memory pool, not needed here)
__declspec(naked) static void ParseThunk()
{
    __asm {
        push eax
        call ParseStores
        add esp, 4
        ret
    }
}

// the first time the game goes through the packs twice in a row; the entries have to be complete for both
static void __cdecl FirstLoadHook()
{
    ShowUnownedUnlocks();
    ((void(__cdecl*)())FN_LOAD)();              // LoadHook follows at once
}

static void __cdecl LoadHook()
{
    ShowUnownedUnlocks();
    ((void(__cdecl*)())FN_LOAD)();
    ApplyAutoUnlocks(true);
    RefillLevels(true);
    SafeFill("with the DLC", true);
    ReportUnlockStores();
}

static void __cdecl UnloadHook()
{
    __try { EmptyStores(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { Log("clothing stores: EXCEPTION 0x%08X before the DLC unload", GetExceptionCode()); }
    ShowUnownedUnlocks();
    ((void(__cdecl*)())FN_UNLOAD)();
    ApplyAutoUnlocks(false);
    RefillLevels(false);
    SafeFill("DLC unloaded", false);
}

void InstallClothingStores()
{
    static const struct { DWORD at, target; void* hook; } CALLS[] = {
        {CALL_PARSE, FN_PARSE, (void*)ParseThunk}, {CALL_LOAD, FN_LOAD, (void*)LoadHook}, {CALL_UNLOAD, FN_UNLOAD, (void*)UnloadHook}};
    static const BYTE ADD_ITEMS = 0x05, MOV_NAMES = 0xB9;       // opcodes in front of the two operands
    bool ok = Read8(OP_ITEMS - 1) == ADD_ITEMS && Read8(OP_NAMES - 1) == MOV_NAMES;
    for (auto& c : CALLS) ok = ok && CallTarget(c.at) == c.target;
    if (!ok)
    {
        Log("  clothing stores: unexpected code (another mod?) -- NOT patched, rows for DLC clothing don't work");
        return;
    }
    for (auto& c : CALLS) Write32(c.at + 1, (DWORD)c.hook - (c.at + 5));
    Log("  clothing stores: rows can name items and outfits of the DLC tables");

    static const struct { DWORD at, target; void* hook; } UNLOCKS[] = {
        {CALL_NEXT, FN_NEXT, (void*)NextUnlockable}, {CALL_OUTFIT, FN_OUTFIT, (void*)OutfitHook},
        {CALL_FIRST_LOAD, FN_LOAD, (void*)FirstLoadHook},
        {CALL_OUTFIT_ITEMS, FN_OUTFIT, (void*)OutfitHook}, {CALL_ITEMS, FN_ITEMS, (void*)ItemsHook}};
    for (auto& c : UNLOCKS) ok = ok && CallTarget(c.at) == c.target;
    if (!ok)
    {
        Log("  clothing stores: unexpected code (another mod?) -- <Stores> and <Auto_Unlock>Never of unlockables NOT patched");
        return;
    }
    for (auto& c : UNLOCKS) Write32(c.at + 1, (DWORD)c.hook - (c.at + 5));
    Log("  clothing stores: unlockables can name the stores that sell them (<Stores>)");
    Log("  auto unlock: <Auto_Unlock>Never</Auto_Unlock> works for DLC unlockables");
}
