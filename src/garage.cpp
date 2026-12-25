// garage.cpp -- DLC / added cars in the garage past the 20 a save has room for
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
// The game also restores checkpoints from a buffer that never becomes a file, and a buffer is written by
// another thread later. So the records are remembered per buffer content, not as "the last ones".
//
// Hooked: the handler pointers of save section 28 (0x0118F498: save, load, and the two used by a co-op
// client), the call that writes a save file (0x00B9555B) and the one that reads it (0x00B941B7).

#include "common.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

static const DWORD SECTION = 0x0118F498;              // save-section table entry 28: save, load, co-op client save, load
static const DWORD HANDLERS[4] = {0x00B98770, 0x00B99DC0, 0x00B98B40, 0x00B9A080};
static const DWORD CALL_WRITE = 0x00B9555B, CALL_READ = 0x00B941B7;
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

static std::mutex g_Lock;

// ---- records -------------------------------------------------------------------------------------------
static WORD RecSlot(const BYTE* r) { return *(const WORD*)(r + 0xC); }
static WORD RecVariant(const BYTE* r) { return *(const WORD*)(r + 0xE); }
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

struct Known { std::vector<DWORD> save; Recs past; };
static std::vector<Known> g_Known;                    // oldest first; only saves with a full garage part

static bool HasPast(const BYTE* buf) { return *(const int*)(buf + OFS_COUNT) >= IN_SAVE; }

static void Remember(const BYTE* buf, const Recs& past)
{
    if (!HasPast(buf)) return;
    const DWORD* d = (const DWORD*)buf;
    Known k{std::vector<DWORD>(d, d + SAVE_FILE_SIZE / 4), past};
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
static Recs Recall(const BYTE* buf)
{
    if (!HasPast(buf)) return {};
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
    return best ? best->past : Recs();
}

// ---- save section 28 -----------------------------------------------------------------------------------
typedef void (__cdecl* Handler)(BYTE*, DWORD);

static void Save(Handler game, BYTE* buf, DWORD arg)
{
    game(buf, arg);
    if (!buf) return;
    // the writer's order; it has updated every record from its car on the way
    Recs past;
    int n = 0;
    EachGarageRecord([&](const BYTE* g)
    {
        if (*(const WORD*)(g + 0xE) >= FIRST_DLC_SLOT && ++n > IN_SAVE) past.push_back(Serialize(g));
    });
    int& count = *(int*)(buf + OFS_COUNT);
    if (count <= IN_SAVE) past.clear();               // the handler gave up before the garage
    else count = IN_SAVE;
    Remember(buf, past);
}

static void Load(Handler game, BYTE* buf, DWORD arg)
{
    if (!buf || *(const DWORD*)(buf + OFS_VERSION) <= 7)
    {
        game(buf, arg);
        return;
    }
    Recs past = Recall(buf);
    // changed for the game's loader only: a checkpoint buffer is loaded again later
    static BYTE original[OFS_RECORDS - OFS_COUNT + IN_SAVE * REC_SIZE];
    memcpy(original, buf + OFS_COUNT, sizeof original);
    int stored = *(int*)(buf + OFS_COUNT), n = stored < 0 ? 0 : stored > IN_SAVE ? IN_SAVE : stored, doubles = 0;
    if (stored > IN_SAVE)
        Log("garage: this save was made without the Limit Adjuster and holds %d of its %d DLC / added cars", IN_SAVE, stored);
    // An added car whose garage unlock is marked Is_DLC is granted again on every load
    BYTE* recs = buf + OFS_RECORDS;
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

    int added = 0, full = 0;
    for (Rec& r : past)
    {
        if (InGarage(r.data())) { doubles++; continue; }
        if (((int(__cdecl*)(void*, DWORD, BYTE*))FN_ADD_RECORD)(nullptr, GARAGE_LIST, r.data())) added++;
        else full++;
    }
    if (added || full || doubles)
        Log("garage: %d DLC / added cars loaded, %d of them past the %d of the save%s", n + added, added, IN_SAVE,
            doubles ? ", cars granted twice removed" : "");
    if (full) Log("garage: WARNING: no room in the garage for %d more", full);
}

static Handler g_Game[4];
static void __cdecl Save0(BYTE* b, DWORD a) { Save(g_Game[0], b, a); }
static void __cdecl Load0(BYTE* b, DWORD a) { Load(g_Game[1], b, a); }
static void __cdecl Save1(BYTE* b, DWORD a) { Save(g_Game[2], b, a); }
static void __cdecl Load1(BYTE* b, DWORD a) { Load(g_Game[3], b, a); }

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

// false: the text isn't the file of that save
static bool ParseFile(const std::string& text, const std::string& id, Recs& out)
{
    bool ours = false;
    out.clear();
    for (size_t at = 0; at < text.size();)
    {
        size_t end = text.find_first_of("\r\n", at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        if (_stricmp(line.c_str(), id.c_str()) == 0) ours = true;
        Rec r{};
        if (line.size() == 4 + REC_SIZE * 2 && line.compare(0, 4, "rec=") == 0 && ParseRecord(line.c_str() + 4, r))
            out.push_back(r);
    }
    if (!ours) out.clear();
    return ours;
}

// after the game's FileWrite of a save (result 0 = written), on its save thread
static void __cdecl SaveFileWritten(const BYTE* job, int result)
{
    if (result != 0) return;
    int slot = *(const int*)(job + JOB_SLOT);
    const BYTE* data = *(const BYTE* const*)(job + JOB_BUFFER);
    if (!data || slot < 0 || slot > 99) return;
    Recs past = Recall(data);
    char name[32];
    FileName(name, slot);
    Storage st;
    if (past.empty() && !st.Exists(name)) return;     // an older file is emptied, but none is made for nothing
    char head[256];
    _snprintf(head, sizeof head, "; LimitAdjuster.asi: the DLC / added garage cars of sr3save_%.2i.sr3s_pc past the %d it has room for.\n"
              "; Keep it together with that save.\n", slot, IN_SAVE);
    std::string text = head + SaveId(data, SAVE_FILE_SIZE) + "\n";
    for (const Rec& r : past)
    {
        text += "rec=";
        for (BYTE b : r)
        {
            text += "0123456789ABCDEF"[b >> 4];
            text += "0123456789ABCDEF"[b & 15];
        }
        text += "\n";
    }
    bool ok = st.rs && st.Write(name, text);
    if (!ok) Log("garage: WARNING: %s could not be written, %u cars won't be in this save", name, (unsigned)past.size());
    else if (!past.empty()) Log("garage: %d DLC / added cars saved, %u of them in %s", IN_SAVE + (int)past.size(), (unsigned)past.size(), name);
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
    Recs past;
    int count = *(const int*)(data + OFS_COUNT);
    if (count == IN_SAVE)
    {
        std::string id = SaveId(data, *size);
        Storage st;
        char name[32];
        FileName(name, *entry);
        bool found = ParseFile(st.Read(name), id, past), other = !found && st.Exists(name);
        for (int s = 0; s < SAVE_SLOTS && !found; s++)
        {
            FileName(name, s);
            found = s != *entry && ParseFile(st.Read(name), id, past);
        }
        if (!found && other)
            Log("garage: sr3save_%.2i.garage belongs to another save: only the %d DLC / added cars in the save are loaded", *entry, IN_SAVE);
    }
    Remember(data, past);
    return r;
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
    if (!g_WriteCall || !g_ReadCall)
    {
        Log("  garage: no call at 0x%08X / 0x%08X -- unknown build or another mod, NOT patched", CALL_WRITE, CALL_READ);
        return;
    }
    void* const ours[4] = {(void*)Save0, (void*)Load0, (void*)Save1, (void*)Load1};
    for (int i = 0; i < 4; i++) g_Game[i] = (Handler)HANDLERS[i];
    WriteCall(CALL_WRITE, (const void*)WriteStub);
    WriteCall(CALL_READ, (const void*)ReadSave);
    WriteCode(SECTION, ours, sizeof ours);
    Log("  DLC / added cars kept in the garage: %d -> all", IN_SAVE);
}
