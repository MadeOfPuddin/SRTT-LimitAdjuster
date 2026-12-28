// content_activities.cpp -- more rewards for activities
//
// Saints Row: The Third (SaintsRowTheThird_DX11.exe, no-ASLR retail build).
// An activity (_a_*.xtbl) has two unlockables per level (Reward, Reward2; at most 6 levels), a type of activity
// (activity_types.xtbl <Unlockables>, given when all of the type are done) has three. The first activity of most types uses
// both of its own, so a mod can't add anything there.
//
// 1. <Extra_Rewards> of an <Activity>: any number of unlockables, given when its last open level is done, on the same
//    end screen:
//        <Activity><Name>_A_ES_NE_01</Name>
//            <Extra_Rewards><Unlockable>name</Unlockable>...</Extra_Rewards></Activity>
//    Read where the parser FUN_0061B750 asks for <Levels> (call 0x0061B9AF), kept here by the activity's name hash. The end
//    screen's list is filled by FUN_0061A510 (call 0x0061A8A4; list in EAX: +0xC hashes, +0x40C their number, room for 256;
//    activity in EDI), the other path, e.g. for a co-op client, gives them one by one in FUN_0061ABC0 (call 0x005E85A5).
// 2. The list of a type gets room for 16: its pointer and size (+0x54, +0x58 of the type record) are changed before
//    activity_types.xtbl is read (call 0x00616ED0). The constructor FUN_00617880 set them to 3 inside the record.
// 3. The game gives the rewards of a type when its count of done activities (+0x50) becomes the total (+0x4C), which
//    FUN_00616530 counted while the tables were read. That can miss the last activity (Reality Climax: no rewards after all
//    six). So the end screen also gets them when all activities of the type that are in the world are done.
// 4. A save that has the activity or all of a type behind it gets what it doesn't have yet when it is loaded, silently.
//
// Activity: +0x194 name hash, +0x1A0 levels, vtable +8 = type (0..18). Done levels: FUN_00616130(&hash) on 0x048BAF58 ->
// record with +8 bits (this game), +9 bits (co-op client). All activities: 0x048BA208 (number 0x048BA100) and 0x048BA108
// (number 0x048BA064). Type records: 0x94 bytes from 0x048BA388, +0x5C number of unlockables.

#include "content.h"
#include <map>

static const DWORD CALL_LEVELS = 0x0061B9AF, FN_FIRST = 0x00DAFBD0;
static const DWORD CALL_END = 0x0061A8A4, FN_END = 0x0061A510;
static const DWORD CALL_CLIENT = 0x005E85A5, FN_CLIENT = 0x0061ABC0;
static const DWORD CALL_TYPES = 0x00616ED0, FN_TYPES = 0x00616530;
static const DWORD TYPES = 0x048BA388, TYPE_SIZE = 0x94, TYPE_COUNT = 19, TYPE_ROOM = 16;
static const DWORD DONE_TABLE = 0x048BAF58, FN_DONE = 0x00616130;
static const DWORD LISTS[2][2] = {{0x048BA208, 0x048BA100}, {0x048BA108, 0x048BA064}};
static const DWORD OP_TABLE = 0x0071A4F2, UNLOCK_COUNT = 0x04929C9C, UNLOCK_SIZE = 0x100;
static const DWORD TYPE_DROPS_LAST = 0x11;              // FUN_0061A510 leaves out its last one in one case

typedef void* (__cdecl* FirstFn)(void*, const char*);
typedef void* (__cdecl* NextFn)(void*, void*, const char*);
typedef const char* (__cdecl* TextFn)(void*, const char*);
typedef DWORD* (__thiscall* HashFn)(DWORD*, const char*, DWORD, DWORD);
typedef BYTE* (__thiscall* DoneFn)(DWORD, const DWORD*);
typedef void (__cdecl* UnlockFn)(const DWORD*, DWORD, DWORD);
typedef bool (__cdecl* OwnedFn)(BYTE);
typedef int (__thiscall* TypeFn)(BYTE*);
static const FirstFn XmlFirst = (FirstFn)FN_FIRST;
static const NextFn XmlNext = (NextFn)0x00DAFBE0;
static const TextFn XmlText = (TextFn)0x00DAFC00;
static const HashFn NameHash = (HashFn)0x00DA2A90;
static const DoneFn DoneRecord = (DoneFn)FN_DONE;
static const UnlockFn Unlock = (UnlockFn)0x0071BAA0;
static const OwnedFn Owned = (OwnedFn)0x004821F0;

struct Extra { std::string name; std::vector<DWORD> hashes; };
static std::map<DWORD, Extra> g_Extra;                  // by name hash of the activity
static DWORD g_TypeLists[TYPE_COUNT][TYPE_ROOM];

static DWORD Hash(const char* name)
{
    DWORD h;
    NameHash(&h, name, 0, ~0u);
    return h;
}

// an entry the player can still get
static bool Open(DWORD hash)
{
    BYTE* e = (BYTE*)Read32(OP_TABLE);
    for (DWORD n = Read32(UNLOCK_COUNT); n; n--, e += UNLOCK_SIZE)
        if (*(DWORD*)e == hash) return !e[0xE0] && !e[0xFD] && (*(DWORD*)(e + 0xF8) != 1 || Owned(e[0xFC]));
    return false;
}

static bool Exists(DWORD hash)
{
    BYTE* e = (BYTE*)Read32(OP_TABLE);
    for (DWORD n = Read32(UNLOCK_COUNT); n; n--, e += UNLOCK_SIZE)
        if (*(DWORD*)e == hash) return true;
    return false;
}

static void ReadExtra(void* activity)
{
    const char* text = activity ? XmlText(activity, "Name") : nullptr;
    if (!text || !*text) return;
    DWORD key = Hash(text);
    g_Extra.erase(key);
    void* list = XmlFirst(activity, "Extra_Rewards");
    if (!list) return;
    Extra x;
    x.name = text;
    std::string missing;
    for (void* u = XmlFirst(list, "Unlockable"); u; u = XmlNext(list, u, "Unlockable"))
    {
        const char* name = XmlText(u, nullptr);
        if (!name || !*name) continue;
        DWORD h = Hash(name);
        if (Exists(h)) x.hashes.push_back(h);
        else missing += (missing.empty() ? "" : ", ") + std::string(name);
    }
    if (!missing.empty()) Log("activity rewards: %s: left out, not in any loaded table or the DLC isn't owned: %s", x.name.c_str(), missing.c_str());
    if (x.hashes.empty()) return;
    Log("activity rewards: %s: %u extra", x.name.c_str(), (unsigned)x.hashes.size());
    g_Extra[key] = x;
}

static void* __cdecl LevelsHook(void* activity, const char* tag)
{
    ReadExtra(activity);
    return XmlFirst(activity, tag);
}

static bool AllDone(BYTE* activity, bool client = false)
{
    DWORD levels = *(DWORD*)(activity + 0x1A0);
    BYTE* r = DoneRecord(DONE_TABLE, (DWORD*)(activity + 0x194));
    if (!r || !levels || levels > 6) return false;
    BYTE all = (BYTE)((1 << levels) - 1);
    return ((r[8] | (client ? r[9] : 0)) & all) == all;
}

static const Extra* ExtraOf(BYTE* activity)
{
    auto x = g_Extra.find(*(DWORD*)(activity + 0x194));
    return x == g_Extra.end() ? nullptr : &x->second;
}

static DWORD TypeOf(BYTE* activity) { return (DWORD)((TypeFn)(*(DWORD**)activity)[2])(activity); }

// how many activities each type has in the world, and how many of them are done
static void CountTypes(DWORD* all, DWORD* done)
{
    for (auto& l : LISTS)
        for (DWORD i = 0, n = Read32(l[1]); i < n && i < 64; i++)
        {
            BYTE* a = (BYTE*)Read32(l[0] + i * 4);
            DWORD type = a ? TypeOf(a) : TYPE_COUNT;
            if (type >= TYPE_COUNT) continue;
            all[type]++;
            done[type] += AllDone(a);
        }
}

static bool g_WasDone;
static void __cdecl BeforeEnd(BYTE* activity) { g_WasDone = AllDone(activity); }
static void __cdecl AfterEnd(BYTE* activity, BYTE* list)
{
    if (g_WasDone || !AllDone(activity)) return;
    DWORD& count = *(DWORD*)(list + 0x40C);
    auto add = [&](DWORD h) {
        for (DWORD i = 0; i < count; i++) if (((DWORD*)(list + 0xC))[i] == h) return 0;
        if (count >= 200 || !Open(h)) return 0;
        ((DWORD*)(list + 0xC))[count++] = h;
        return 1;
    };
    if (const Extra* x = ExtraOf(activity)) for (DWORD h : x->hashes) add(h);

    DWORD type = TypeOf(activity), all[TYPE_COUNT] = {}, done[TYPE_COUNT] = {};
    if (type >= TYPE_COUNT) return;
    CountTypes(all, done);
    BYTE* r = (BYTE*)(TYPES + type * TYPE_SIZE);
    DWORD n = *(DWORD*)(r + 0x5C);
    int added = 0;
    if (all[type] && done[type] == all[type] && type != TYPE_DROPS_LAST && n <= TYPE_ROOM)
        for (DWORD i = 0; i < n; i++) added += add((*(DWORD**)(r + 0x54))[i]);
    Log("activity rewards: %u of %u done of type %u (the game's count: %u of %u), %d rewards added that the game left out", done[type],
        all[type], type, *(DWORD*)(r + 0x50), *(DWORD*)(r + 0x4C), added);
}

// FUN_0061A510: list in EAX, activity in EDI, level on the stack (cdecl)
__declspec(naked) static void EndHook()
{
    __asm {
        push eax                    // list
        push edi
        call BeforeEnd
        add esp, 4
        mov eax, [esp]
        push dword ptr [esp + 8]    // level
        mov ecx, FN_END
        call ecx
        add esp, 4
        push edi                    // the list is below it
        call AfterEnd
        add esp, 8
        ret
    }
}

static void __cdecl ClientHook(BYTE* start)
{
    BYTE* activity = start ? *(BYTE**)(start + 0x164) : nullptr;
    bool was = !activity || AllDone(activity);
    ((void(__cdecl*)(BYTE*))FN_CLIENT)(start);
    const Extra* x = was ? nullptr : ExtraOf(activity);
    if (!x || !AllDone(activity, true)) return;
    for (DWORD h : x->hashes)
        if (Open(h)) Unlock(&h, 1, 0);
}

static void __cdecl RoomForTypes()
{
    for (DWORD i = 0; i < TYPE_COUNT; i++)
    {
        BYTE* t = (BYTE*)(TYPES + i * TYPE_SIZE);
        if (*(DWORD*)(t + 0x58) != 3) continue;         // done already
        *(DWORD**)(t + 0x54) = g_TypeLists[i];
        *(DWORD*)(t + 0x58) = TYPE_ROOM;
    }
}

__declspec(naked) static void TypesHook()
{
    __asm {
        pushad
        call RoomForTypes
        popad
        mov eax, FN_TYPES
        jmp eax
    }
}

// after a save is loaded (content_levels.cpp)
void ActivityCatchUp()
{
    DWORD all[TYPE_COUNT] = {}, done[TYPE_COUNT] = {};
    int given = 0;
    CountTypes(all, done);
    auto give = [&](DWORD h) { if (Open(h)) { Unlock(&h, 1, 1); given++; } };
    for (auto& l : LISTS)
        for (DWORD i = 0, n = Read32(l[1]); i < n && i < 64; i++)
        {
            BYTE* a = (BYTE*)Read32(l[0] + i * 4);
            if (!a) continue;
            const Extra* x = AllDone(a) ? ExtraOf(a) : nullptr;
            if (x) for (DWORD h : x->hashes) give(h);
        }
    for (DWORD t = 0; t < TYPE_COUNT; t++)
    {
        BYTE* r = (BYTE*)(TYPES + t * TYPE_SIZE);
        DWORD n = *(DWORD*)(r + 0x5C);
        if (!all[t] || done[t] != all[t] || t == TYPE_DROPS_LAST || n > TYPE_ROOM) continue;
        for (DWORD i = 0; i < n; i++) give((*(DWORD**)(r + 0x54))[i]);
    }
    if (given) Log("activity rewards: %d new since this save finished their activities, given silently", given);
}

void InstallActivityRewards()
{
    static const struct { DWORD at, target; void* hook; } CALLS[] = {
        {CALL_LEVELS, FN_FIRST, (void*)LevelsHook}, {CALL_END, FN_END, (void*)EndHook},
        {CALL_CLIENT, FN_CLIENT, (void*)ClientHook}, {CALL_TYPES, FN_TYPES, (void*)TypesHook}};
    for (auto& c : CALLS)
        if (CallTarget(c.at) != c.target)
        {
            Log("  activity rewards: unexpected code (another mod?) -- NOT patched, 2 per activity and 3 per type");
            return;
        }
    for (auto& c : CALLS) Write32(c.at + 1, (DWORD)c.hook - (c.at + 5));
    Log("  activity rewards: <Extra_Rewards> per activity, %u instead of 3 per type", TYPE_ROOM);
}
