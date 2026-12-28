// garage.cpp -- DLC / added cars in the garage: past the 20 a save has room for, and added cars by name
//
// Garage records of vehicle slots >= 0x68 (DLC + added cars) have their own part of a save: a count at
// +0x191D8 and 0x70-byte records at +0x191DC, room for 20. FUN_00B95870 writes the first 20 but stores
// the number of ALL matching records, so with more the vanilla loader (FUN_00B99DC0 -> FUN_005F6760 per
// record) reads past the array: phantom cars of slot 0 that can crash the garage menu, and the cars past
// 20 are gone.
//
// The save keeps its format and its 20 records. The others go to sr3save_XX.garage next to it, through
// the same Steam storage calls the game uses for its saves (so also Steam Cloud, GOG).
//   save  the stored count is capped at 20 (without this plugin the save loads with those 20 cars) and the
//         records past 20 are remembered; when the game has written the save file, they are written too
//   load  the count is capped, the game loads its 20, then the others are added with FUN_005F6760
// A .garage file names its save by size + CRC32. A save copied to another slot finds its file under the
// old name as well.
//
// A record names its car and variant only by number. The numbers of added cars (slot 121 on) follow the order the
// mods load in, so they change when a mod is added, removed or moved. The .garage file therefore also holds the
// name hashes behind every number used in the save, and loading looks up today's numbers. A car that isn't
// installed (or has no such variant) is kept out of the garage and stored in the file until it is back.
// A save without these names loads by number, like in the unmodified game.
//
//   save=<size>:<crc32>                      the save this file belongs to
//   rec=<record>                             a car past the 20
//   name=<slot>:<variant>:<car>:<variant>    what these numbers meant when the save was made (hashes)
//   gang=<0..2>:<car>                        a chosen gang vehicle that is an added car (content_gangcars.cpp)
//   away=<record>:<car>:<variant>:<shown>    a car that isn't installed; shown = the variant the menu names
//
// The game also restores checkpoints from a buffer that never becomes a file, and a buffer is written by
// another thread later. So the records are remembered per buffer content, not as "the last ones".
//
// Hooked: the handler pointers of save section 28 (0x0118F498: save, load, and the two used by a co-op
// client), the call that writes a save file (0x00B9555B), the one that reads it (0x00B941B7) and the one that
// empties the garage when a world is loaded, before a save is applied (0x007073B9; also for a new game).

#include "content.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

static const DWORD SECTION = 0x0118F498;              // save-section table entry 28: save, load, co-op client save, load
static const DWORD HANDLERS[4] = {0x00B98770, 0x00B99DC0, 0x00B98B40, 0x00B9A080};
static const DWORD CALL_WRITE = 0x00B9555B, CALL_READ = 0x00B941B7, CALL_CLEAR = 0x007073B9;
static const DWORD FN_ADD_RECORD = 0x005F6760;        // cdecl (out*, list*, save record*), 0 = no room in the garage
static const DWORD GARAGE_LIST = 0x048A92A0;          // first record (ring, next at +0x7C), +4 count
static const DWORD IAT_REMOTE_STORAGE = 0x0101F5D0;
static const DWORD OFS_VERSION = 0x11D88;             // garage records exist if > 7
static const DWORD OFS_COUNT = 0x191D8, OFS_RECORDS = 0x191DC;
static const DWORD SAVE_FILE_SIZE = 0x1A8E8;
static const DWORD JOB_SLOT = 0x64, JOB_BUFFER = 0xC4;
static const int REC_SIZE = 0x70, IN_SAVE = 20, SAVE_SLOTS = 24;
static const WORD FIRST_DLC_SLOT = 0x68, FIRST_ADDED_SLOT = 121;

typedef std::array<BYTE, REC_SIZE> Rec;
typedef std::vector<Rec> Recs;
struct Name { WORD slot, variant; DWORD car, name; };           // hashes of the car's and the variant's name
struct Away { Rec rec; DWORD car, variant, shown; };
struct Extra { Recs past; std::vector<Name> names; std::vector<Away> away; GangCars gang; };   // what a .garage file holds

static std::mutex g_Lock;

// ---- records -------------------------------------------------------------------------------------------
static WORD RecSlot(const BYTE* r) { return *(const WORD*)(r + 0xC); }
static WORD RecVariant(const BYTE* r) { return *(const WORD*)(r + 0xE); }
static WORD RecShown(const BYTE* r) { return *(const WORD*)(r + 0x10); }   // variant whose name the menu shows, 0xFFFF = none
static DWORD RecCustomLen(const BYTE* r) { return *(const DWORD*)(r + 4); }
// as an unlock hands it out (FUN_005F6870), never driven or customized
static bool FreshGrant(const BYTE* r) { return RecCustomLen(r) == 0 && r[0x6C] == 0x89 && RecSlot(r) >= FIRST_ADDED_SLOT; }

// a garage record -> its save record, as FUN_00B95870 writes it
static Rec Serialize(const BYTE* g)
{
    Rec r{};
    BYTE* o = r.data();
    DWORD len = *(const DWORD*)(g + 0x50);
    if (len > 0x39) len = 0x39;
    *(DWORD*)(o + 0x00) = *(const DWORD*)(g + 0x08);  // serial
    *(DWORD*)(o + 0x04) = len;                        // customization length
    *(DWORD*)(o + 0x08) = *(const DWORD*)(g + 0x74);
    *(DWORD*)(o + 0x0C) = *(const DWORD*)(g + 0x0E);  // slot, variant
    *(WORD*)(o + 0x10) = *(const WORD*)(g + 0x12);
    o[0x12] = g[0x14];
    memcpy(o + 0x13, g + 0x54, 0x20);
    memcpy(o + 0x33, g + 0x15, len);
    o[0x6C] = g[0x0C];                                // flags
    return r;
}

template <class F> static void EachGarageRecord(F f)
{
    DWORD head = Read32(GARAGE_LIST), rec = head;
    for (int guard = 0; rec && guard < 4096; guard++)
    {
        f((const BYTE*)rec);
        rec = Read32(rec + 0x7C);
        if (rec == head) break;
    }
}

// The game adds a record at the end. Serial numbers count up, so a car that is back belongs in front of the first
// DLC / added car with a higher one.
static void PutInPlace(DWORD rec)
{
    DWORD head = Read32(GARAGE_LIST), at = 0;
    EachGarageRecord([&](const BYTE* g)
    {
        if (!at && *(const WORD*)(g + 0xE) >= FIRST_DLC_SLOT && *(const DWORD*)(g + 8) > *(const DWORD*)(rec + 8)) at = (DWORD)g;
    });
    if (!at || at == rec) return;
    auto prev = [](DWORD r) -> DWORD& { return *(DWORD*)(r + 0x78); };
    auto next = [](DWORD r) -> DWORD& { return *(DWORD*)(r + 0x7C); };
    next(prev(rec)) = next(rec);
    prev(next(rec)) = prev(rec);
    prev(rec) = prev(at);
    next(rec) = at;
    next(prev(at)) = rec;
    prev(at) = rec;
    if (at == head) *(DWORD*)GARAGE_LIST = rec;
}

static bool InGarage(const BYTE* r)
{
    bool found = false;
    EachGarageRecord([&](const BYTE* g)
    {
        found |= *(const DWORD*)(g + 8) == *(const DWORD*)r;
        found |= FreshGrant(r) && *(const WORD*)(g + 0xE) == RecSlot(r) && *(const WORD*)(g + 0x10) == RecVariant(r)
                 && *(const DWORD*)(g + 0x50) == 0;
    });
    return found;
}

// ---- names ---------------------------------------------------------------------------------------------
// Vehicle info: +0x18 name hash, +0x24 number of variants, +0x28 variants (0x78 bytes: +4 name hash, +0xC number)
static const BYTE* CarInfo(DWORD slot)                // null: no car in this slot
{
    return slot < 0xFFFF ? ((const BYTE*(__cdecl*)(DWORD))0x00AC0970)(slot) : nullptr;
}
static DWORD CarHash(const BYTE* info) { return *(const DWORD*)(info + 0x18); }

static DWORD VariantHash(const BYTE* info, WORD variant)    // 0: no such variant
{
    const BYTE* v = *(const BYTE* const*)(info + 0x28);
    for (DWORD i = *(const DWORD*)(info + 0x24); v && i--; v += 0x78)
        if (*(const WORD*)(v + 0xC) == variant) return *(const DWORD*)(v + 4);
    return 0;
}

// today's numbers of a name, 0xFFFF = none; `was` wins if it still has that name
static WORD FindVariant(const BYTE* info, DWORD hash, WORD was)
{
    if (VariantHash(info, was) == hash) return was;
    const BYTE* v = *(const BYTE* const*)(info + 0x28);
    for (DWORD i = *(const DWORD*)(info + 0x24); v && i--; v += 0x78)
        if (*(const DWORD*)(v + 4) == hash) return *(const WORD*)(v + 0xC);
    return 0xFFFF;
}

static WORD FindCar(DWORD hash, WORD was)
{
    const BYTE* info = CarInfo(was);
    if (info && CarHash(info) == hash) return was;
    DWORD slots = Read32(0x00AC0976);                 // the table's size, as vehicles.cpp left it
    for (DWORD s = FIRST_ADDED_SLOT; s < slots && s < 0xFFFF; s++)
        if ((info = CarInfo(s)) != nullptr && CarHash(info) == hash) return (WORD)s;
    return 0xFFFF;
}

static const Name* FindName(const std::vector<Name>& names, WORD slot, WORD variant)
{
    for (const Name& n : names)
        if (n.slot == slot && n.variant == variant) return &n;
    return nullptr;
}

static void AddName(std::vector<Name>& names, WORD slot, WORD variant)
{
    if (slot < FIRST_ADDED_SLOT || FindName(names, slot, variant)) return;
    const BYTE* info = CarInfo(slot);
    DWORD v = info ? VariantHash(info, variant) : 0;
    if (v && CarHash(info)) names.push_back({slot, variant, CarHash(info), v});
}

// gives the record the numbers its car has now; false = the car or its variant isn't installed
static bool Renumber(Away& a)
{
    BYTE* r = a.rec.data();
    WORD slot = FindCar(a.car, RecSlot(r));
    const BYTE* info = CarInfo(slot);
    WORD variant = info ? FindVariant(info, a.variant, RecVariant(r)) : 0xFFFF;
    if (variant == 0xFFFF) return false;
    WORD shown = RecShown(r);
    if (shown != 0xFFFF)
    {
        if (a.shown) shown = FindVariant(info, a.shown, shown);
        if (!a.shown || shown == 0xFFFF) shown = variant;
    }
    *(WORD*)(r + 0xC) = slot;
    *(WORD*)(r + 0xE) = variant;
    *(WORD*)(r + 0x10) = shown;
    return true;
}

// false = no name known for this record: it stays as it is
static bool Named(const BYTE* r, const std::vector<Name>& names, Away& out)
{
    const Name* n = RecSlot(r) >= FIRST_ADDED_SLOT ? FindName(names, RecSlot(r), RecVariant(r)) : nullptr;
    if (!n) return false;
    const Name* s = FindName(names, RecSlot(r), RecShown(r));
    memcpy(out.rec.data(), r, REC_SIZE);
    out.car = n->car;
    out.variant = n->name;
    out.shown = s ? s->name : 0;
    return true;
}

static std::vector<Away> g_Away;                      // cars of the current game that aren't installed (game thread)

// ---- which records belong to which save buffer ---------------------------------------------------------
static DWORD Crc32(const BYTE* p, DWORD n)
{
    static DWORD table[256];
    static std::once_flag once;
    std::call_once(once, []
    {
        for (DWORD i = 0; i < 256; i++)
        {
            DWORD c = i;
            for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320 & (0 - (c & 1)));
            table[i] = c;
        }
    });
    DWORD c = 0xFFFFFFFF;
    while (n--) c = (c >> 8) ^ table[(c ^ *p++) & 0xFF];
    return ~c;
}

struct Known { std::vector<DWORD> save; Extra extra; };
static std::vector<Known> g_Known;                    // oldest first; every save made or read, also those without extras

static void Remember(const BYTE* buf, Extra extra)
{
    const DWORD* d = (const DWORD*)buf;
    Known k{std::vector<DWORD>(d, d + SAVE_FILE_SIZE / 4), std::move(extra)};
    std::lock_guard<std::mutex> lk(g_Lock);
    for (size_t i = 0; i < g_Known.size(); i++)
        if (g_Known[i].save == k.save)
        {
            g_Known.erase(g_Known.begin() + i);
            break;
        }
    if (g_Known.size() >= 16) g_Known.erase(g_Known.begin());
    g_Known.push_back(std::move(k));
}

// The game still fills in other parts of a buffer after Remember, so: the same garage records and the
// fewest differences in the rest, the newest of equals
static Extra Recall(const BYTE* buf)
{
    std::lock_guard<std::mutex> lk(g_Lock);
    const Known* best = nullptr;
    DWORD bestDiff = 0;
    for (size_t i = g_Known.size(); i-- > 0;)
    {
        const Known& k = g_Known[i];
        if (memcmp((const BYTE*)k.save.data() + OFS_COUNT, buf + OFS_COUNT, OFS_RECORDS - OFS_COUNT + IN_SAVE * REC_SIZE)) continue;
        DWORD diff = 0;
        for (DWORD d = 0; d < SAVE_FILE_SIZE / 4; d++) diff += k.save[d] != ((const DWORD*)buf)[d];
        if (!best || diff < bestDiff) { best = &k; bestDiff = diff; }
    }
    return best ? best->extra : Extra{};
}

// ---- save section 28 -----------------------------------------------------------------------------------
typedef void (__cdecl* Handler)(BYTE*, DWORD);

static void Save(Handler game, BYTE* buf, DWORD arg)
{
    game(buf, arg);
    if (!buf) return;
    // the writer's order; it has updated every record from its car on the way
    Extra e{};
    int n = 0;
    EachGarageRecord([&](const BYTE* g)
    {
        WORD slot = *(const WORD*)(g + 0xE);
        if (slot < FIRST_DLC_SLOT) return;
        if (++n > IN_SAVE) e.past.push_back(Serialize(g));
        AddName(e.names, slot, *(const WORD*)(g + 0x10));
        AddName(e.names, slot, *(const WORD*)(g + 0x12));
    });
    int& count = *(int*)(buf + OFS_COUNT);
    if (count <= IN_SAVE) e.past.clear();             // the handler gave up before the garage
    else count = IN_SAVE;
    e.away = g_Away;
    e.gang = GangCarsOf(buf);
    Remember(buf, std::move(e));
}

static void Load(Handler game, BYTE* buf, DWORD arg, bool client)
{
    g_Away.clear();
    if (!buf || *(const DWORD*)(buf + OFS_VERSION) <= 7)
    {
        game(buf, arg);
        if (buf) GangCarsLoaded({}, client);
        return;
    }
    Extra e = Recall(buf);
    GangCarsLoaded(e.gang, client);                   // their section comes before this one
    // changed for the game's loader only: a checkpoint buffer is loaded again later
    static BYTE original[OFS_RECORDS - OFS_COUNT + IN_SAVE * REC_SIZE];
    memcpy(original, buf + OFS_COUNT, sizeof original);
    int stored = *(int*)(buf + OFS_COUNT), n = stored < 0 ? 0 : stored > IN_SAVE ? IN_SAVE : stored, doubles = 0;
    if (stored > IN_SAVE)
        Log("garage: this save was made without the Limit Adjuster and holds %d of its %d DLC / added cars", IN_SAVE, stored);
    BYTE* recs = buf + OFS_RECORDS;
    int moved = 0, back = 0;
    // to today's numbers; false = not installed, now in g_Away
    auto renumber = [&](BYTE* r)
    {
        Away a;
        if (!Named(r, e.names, a)) return true;
        if (!Renumber(a)) { g_Away.push_back(a); return false; }
        if (memcmp(r + 0xC, a.rec.data() + 0xC, 4)) moved++;
        memcpy(r, a.rec.data(), REC_SIZE);
        return true;
    };
    for (int i = 0; i < n; i++)
    {
        BYTE* r = recs + i * REC_SIZE;
        if (renumber(r)) continue;
        memmove(r, r + REC_SIZE, (n - i - 1) * REC_SIZE);
        n--, i--;
    }
    // An added car whose garage unlock is marked Is_DLC is granted again on every load
    for (int i = 0; i < n; i++)
    {
        BYTE* r = recs + i * REC_SIZE;
        bool twice = false;
        for (int j = 0; FreshGrant(r) && j < i && !twice; j++)
        {
            const BYTE* q = recs + j * REC_SIZE;
            twice = RecSlot(q) == RecSlot(r) && RecVariant(q) == RecVariant(r) && RecCustomLen(q) == 0;
        }
        if (!twice) continue;
        memmove(r, r + REC_SIZE, (n - i - 1) * REC_SIZE);
        n--, i--, doubles++;
    }
    *(int*)(buf + OFS_COUNT) = n;
    game(buf, arg);
    memcpy(buf + OFS_COUNT, original, sizeof original);

    typedef int(__cdecl* AddFn)(void*, DWORD, BYTE*);
    int added = 0, full = 0;
    for (Rec& r : e.past)
    {
        if (!renumber(r.data())) continue;
        if (InGarage(r.data())) { doubles++; continue; }
        if (((AddFn)FN_ADD_RECORD)(nullptr, GARAGE_LIST, r.data())) added++;
        else full++;
    }
    int past = added;
    for (Away a : e.away)
    {
        Away now = a;
        if (!Renumber(now)) { g_Away.push_back(a); continue; }
        if (InGarage(now.rec.data())) { doubles++; continue; }
        DWORD rec = 0;
        if (!((AddFn)FN_ADD_RECORD)(&rec, GARAGE_LIST, now.rec.data())) { g_Away.push_back(a); continue; }   // full: next time
        if (rec) PutInPlace(rec);
        added++, back++;
    }
    if (added || full || doubles)
        Log("garage: %d DLC / added cars loaded, %d of them past the %d of the save%s", n + added, past, IN_SAVE,
            doubles ? ", cars granted twice removed" : "");
    if (moved) Log("garage: the order of the added cars has changed since this save: %d found again by name", moved);
    if (back) Log("garage: %d cars are back, their mod is installed again", back);
    if (!g_Away.empty())
        Log("garage: %u cars aren't installed (or the garage is full): kept for this save until they can come back", (unsigned)g_Away.size());
    if (full) Log("garage: WARNING: no room in the garage for %d more", full);
}

static Handler g_Game[4];
static void __cdecl Save0(BYTE* b, DWORD a) { Save(g_Game[0], b, a); }
static void __cdecl Load0(BYTE* b, DWORD a) { Load(g_Game[1], b, a, false); }
static void __cdecl Save1(BYTE* b, DWORD a) { Save(g_Game[2], b, a); }
static void __cdecl Load1(BYTE* b, DWORD a) { Load(g_Game[3], b, a, true); }

// ---- sr3save_XX.garage ---------------------------------------------------------------------------------
// ISteamRemoteStorage as the game calls it: +0 FileWrite, +4 GetFileSize, +8 FileRead, +0xC FileExists
struct Storage
{
    void* rs;
    Storage()
    {
        typedef void* (__cdecl* Fn)();
        Fn f = *(Fn*)IAT_REMOTE_STORAGE;
        rs = f ? f() : nullptr;
    }
    void* Fn(int i) const { return (*(void***)rs)[i]; }
    bool Write(const char* name, const std::string& s) const
    {
        return ((bool(__fastcall*)(void*, void*, const char*, const void*, int))Fn(0))(rs, nullptr, name, s.data(), (int)s.size());
    }
    bool Exists(const char* name) const { return rs && ((bool(__fastcall*)(void*, void*, const char*))Fn(3))(rs, nullptr, name); }
    std::string Read(const char* name) const
    {
        if (!Exists(name)) return {};
        int n = ((int(__fastcall*)(void*, void*, const char*))Fn(1))(rs, nullptr, name);
        if (n <= 0 || n > 0x100000) return {};
        std::string s(n, 0);
        int got = ((int(__fastcall*)(void*, void*, const char*, void*, int))Fn(2))(rs, nullptr, name, &s[0], n);
        return got == n ? s : std::string();
    }
};

static void FileName(char (&out)[32], int slot) { _snprintf(out, sizeof out, "sr3save_%.2i.garage", slot); }

static std::string SaveId(const BYTE* data, DWORD size)
{
    char id[32];
    _snprintf(id, sizeof id, "save=%08X:%08X", size, Crc32(data, size));
    return id;
}

static bool ParseRecord(const char* hex, Rec& r)
{
    for (int i = 0; i < REC_SIZE * 2; i++)
    {
        char c = hex[i];
        int v = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (v < 0) return false;
        r[i / 2] = (BYTE)(i & 1 ? r[i / 2] | v : v << 4);
    }
    return RecCustomLen(r.data()) <= 0x39 && RecSlot(r.data()) >= FIRST_DLC_SLOT;
}

static std::string Hex(const Rec& r)
{
    std::string s;
    for (BYTE b : r)
    {
        s += "0123456789ABCDEF"[b >> 4];
        s += "0123456789ABCDEF"[b & 15];
    }
    return s;
}

// false: the text isn't the file of that save
static bool ParseFile(const std::string& text, const std::string& id, Extra& out)
{
    const size_t HEX = REC_SIZE * 2;
    bool ours = false;
    out = Extra{};
    for (size_t at = 0; at < text.size();)
    {
        size_t end = text.find_first_of("\r\n", at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        if (_stricmp(line.c_str(), id.c_str()) == 0) ours = true;
        Rec r{};
        if (line.size() == 4 + REC_SIZE * 2 && line.compare(0, 4, "rec=") == 0 && ParseRecord(line.c_str() + 4, r))
            out.past.push_back(r);
        unsigned slot, variant, car, name;
        Away a{};
        if (sscanf(line.c_str(), "gang=%u:%8x", &slot, &car) == 2 && slot < 3) out.gang.car[slot] = car;
        if (sscanf(line.c_str(), "name=%4x:%4x:%8x:%8x", &slot, &variant, &car, &name) == 4)
            out.names.push_back({(WORD)slot, (WORD)variant, car, name});
        else if (line.size() > 5 + HEX && line.compare(0, 5, "away=") == 0 && ParseRecord(line.c_str() + 5, a.rec)
                 && sscanf(line.c_str() + 5 + HEX, ":%8lx:%8lx:%8lx", &a.car, &a.variant, &a.shown) == 3)
            out.away.push_back(a);
    }
    if (!ours) out = Extra{};
    return ours;
}

// after the game's FileWrite of a save (result 0 = written), on its save thread
static void __cdecl SaveFileWritten(const BYTE* job, int result)
{
    if (result != 0) return;
    int slot = *(const int*)(job + JOB_SLOT);
    const BYTE* data = *(const BYTE* const*)(job + JOB_BUFFER);
    if (!data || slot < 0 || slot > 99) return;
    Extra e = Recall(data);
    bool empty = e.past.empty() && e.names.empty() && e.away.empty() && !(e.gang.car[0] | e.gang.car[1] | e.gang.car[2]);
    char name[32];
    FileName(name, slot);
    Storage st;
    if (empty && !st.Exists(name)) return;            // an older file is emptied, but none is made for nothing
    char head[400];
    _snprintf(head, sizeof head, "; LimitAdjuster.asi: the DLC / added garage cars of sr3save_%.2i.sr3s_pc past the %d it has room for,\n"
              "; the names of its added cars and gang vehicles, and cars whose mod isn't installed. Keep it together with that save.\n", slot, IN_SAVE);
    std::string text = head + SaveId(data, SAVE_FILE_SIZE) + "\n";
    for (const Rec& r : e.past) text += "rec=" + Hex(r) + "\n";
    char line[64];
    for (const Name& n : e.names)
    {
        _snprintf(line, sizeof line, "name=%04X:%04X:%08lX:%08lX\n", n.slot, n.variant, n.car, n.name);
        text += line;
    }
    for (int i = 0; i < 3; i++)
    {
        if (!e.gang.car[i]) continue;
        _snprintf(line, sizeof line, "gang=%d:%08lX\n", i, e.gang.car[i]);
        text += line;
    }
    for (const Away& a : e.away)
    {
        _snprintf(line, sizeof line, ":%08lX:%08lX:%08lX\n", a.car, a.variant, a.shown);
        text += "away=" + Hex(a.rec) + line;
    }
    unsigned past = (unsigned)e.past.size(), away = (unsigned)e.away.size();
    bool ok = st.rs && st.Write(name, text);
    if (!ok) Log("garage: WARNING: %s could not be written, %u cars won't be in this save", name, past + away);
    else if (past) Log("garage: %d DLC / added cars saved, %u of them in %s", IN_SAVE + (int)past, past, name);
    if (ok && away) Log("garage: %u cars that aren't installed kept in %s", away, name);
}

static DWORD g_WriteCall, g_ReadCall;

static void __declspec(naked) WriteStub()             // for FUN_00B94EA0(): esi = job, returns eax
{
    __asm {
        call dword ptr [g_WriteCall]
        push eax
        push eax
        push esi
        call SaveFileWritten
        add esp, 8
        pop eax
        ret
    }
}

static DWORD __cdecl ReadSave(BYTE** out, int* entry, int* size, void* alloc)   // for FUN_00B94FC0, -1 = ok
{
    DWORD r = ((DWORD(__cdecl*)(BYTE**, int*, int*, void*))g_ReadCall)(out, entry, size, alloc);
    if (r != 0xFFFFFFFF || !*out || *size < (int)SAVE_FILE_SIZE) return r;
    const BYTE* data = *out;
    Extra e{};
    int count = *(const int*)(data + OFS_COUNT);
    std::string id = SaveId(data, *size);
    Storage st;
    char name[32];
    FileName(name, *entry);
    bool found = ParseFile(st.Read(name), id, e), other = !found && st.Exists(name);
    for (int s = 0; s < SAVE_SLOTS && !found; s++)
    {
        FileName(name, s);
        found = s != *entry && ParseFile(st.Read(name), id, e);
    }
    if (!found && other && count > 0)
        Log("garage: sr3save_%.2i.garage belongs to another save: only the %d DLC / added cars in the save are loaded, by number",
            *entry, count < IN_SAVE ? count : IN_SAVE);
    Remember(data, std::move(e));
    return r;
}

static DWORD g_ClearCall;
static void __cdecl ForgetAway() { g_Away.clear(); }
static void __declspec(naked) ClearStub()             // FUN_005F61E0, fastcall
{
    __asm {
        pushad
        call ForgetAway
        popad
        jmp dword ptr [g_ClearCall]
    }
}

// ---- install -------------------------------------------------------------------------------------------
static void WriteCall(DWORD at, const void* to)
{
    Write32(at + 1, (DWORD)to - (at + 5));
}

void InstallGarage()
{
    for (int i = 0; i < 4; i++)
        if (Read32(SECTION + i * 4) != HANDLERS[i])
        {
            Log("  garage: save handler 0x%08X = 0x%08X, expected 0x%08X -- another plugin takes care of the garage, NOT patched",
                SECTION + i * 4, Read32(SECTION + i * 4), HANDLERS[i]);
            return;
        }
    // another plugin may have redirected these calls: it stays in between
    g_WriteCall = CallTarget(CALL_WRITE);
    g_ReadCall = CallTarget(CALL_READ);
    g_ClearCall = CallTarget(CALL_CLEAR);
    if (!g_WriteCall || !g_ReadCall || !g_ClearCall)
    {
        Log("  garage: no call at 0x%08X / 0x%08X / 0x%08X -- unknown build or another mod, NOT patched", CALL_WRITE, CALL_READ, CALL_CLEAR);
        return;
    }
    void* const ours[4] = {(void*)Save0, (void*)Load0, (void*)Save1, (void*)Load1};
    for (int i = 0; i < 4; i++) g_Game[i] = (Handler)HANDLERS[i];
    WriteCall(CALL_WRITE, (const void*)WriteStub);
    WriteCall(CALL_READ, (const void*)ReadSave);
    WriteCall(CALL_CLEAR, (const void*)ClearStub);
    WriteCode(SECTION, ours, sizeof ours);
    Log("  DLC / added cars kept in the garage: %d -> all, added cars found by name", IN_SAVE);
}
