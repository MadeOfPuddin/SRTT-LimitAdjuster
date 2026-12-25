// animgroups.cpp -- anim groups past the compiled-in 34 (2026-10-14, [Anim])
//
// The anim system's group set is compiled in: FUN_005D0FA0 builds the anim init block (copied to
// 0x067B5E10 by FUN_004B4460) with group count 0x22 = 34 at +0x1004 (0x067B6E14) and the names
// pointer 0x012FA0D8 at +0x1008 (0x067B6E18). FUN_004B8A10 copies the count to 0x0653838C, the
// group records (0xC each) are allocated from it in FUN_0049D280, and FUN_004B8A40 links parents
// from anim_groups.xtbl -- which can't add groups: a Name not in the list made it write
// records[count] (past the heap array), an unknown Parent stored a pointer past it.
// Everything else follows the count (per-group state / action buffers, melee per-group move
// lists FUN_00982900, anim set loaders FUN_0049A3A0) and finds groups by name (FUN_004B8BF0;
// weapons keep the index as a dword).
//
// Here: the only call of FUN_004B8A10 (0x0073E030, anim init) first reads the merged
// anim_groups.xtbl with the game's own XML functions (as FUN_004B8A40 does) and builds a names
// array = the 34 built-in names (indices unchanged) + every new <Name> (the count follows the content;
// [Anim] AnimGroups only caps it, default = the 4096 ceiling);
// count + pointer in the init block are replaced, then FUN_004B8A10 runs. Guard: the parent link
// write in FUN_004B8A40 (0x004B8BAF) is skipped when the group or its parent isn't a known group.

#include "common.h"
#include <string>
#include <vector>

static const DWORD CALL_COPY_COUNT = 0x0073E030, FN_COPY_COUNT = 0x004B8A10;
static const DWORD BLOCK_COUNT = 0x067B6E14, BLOCK_NAMES = 0x067B6E18;
static const DWORD OLD_COUNT = 0x22, OLD_NAMES = 0x012FA0D8;
static const DWORD GROUP_COUNT = 0x0653838C, GROUP_RECORDS = 0x06538394;
static const DWORD XML_SLOT = 0x067B6214;          // anim_groups.xtbl in the init block
static const DWORD FN_XML_OPEN = 0x00DB0B90, FN_XML_FIRST = 0x00DAFBD0, FN_XML_TEXT = 0x00DAFC00,
                   FN_XML_NEXT = 0x00DAFBE0, FN_XML_CLOSE = 0x00DAFBC0;
static const DWORD GUARD_AT = 0x004B8BAF, GUARD_BACK = 0x004B8BB4, GUARD_SKIP = 0x004B8BC4;
static const BYTE BYTES_GUARD[] = {0xA1, 0x94, 0x83, 0x53, 0x06};   // mov eax, [0x06538394]
static const DWORD MAX_GROUPS = 4096;      // names array (16 KB); the count follows the content

static DWORD g_Cap;
static std::vector<std::string> g_Extra;
static const char** g_Names;
static DWORD g_Count;
static volatile LONG g_Skipped;

typedef void* (__cdecl* XmlOpenFn)(DWORD slot, int, int);
typedef void* (__cdecl* XmlFirstFn)(void* node, const char* name);
typedef const char* (__cdecl* XmlTextFn)(void* node, const char* name);
typedef void* (__cdecl* XmlNextFn)(void* doc, void* node, const char* name);
typedef void (__cdecl* XmlCloseFn)(void* doc);

static int Find(const char* n)
{
    for (DWORD i = 0; i < g_Count; i++)
        if (!_stricmp(g_Names[i], n)) return (int)i;
    return -1;
}

// names = built-in + new ones (also callable offline: SrttLimits_AnimGroupsAdd)
static void AddName(const char* n)
{
    if (!n || !*n || Find(n) >= 0) return;
    if (g_Count >= g_Cap)
    {
        Log("anim groups: '%s' not added -- [Anim] AnimGroups=%u is full  WARNING", n, g_Cap);
        return;
    }
    g_Extra.push_back(n);
    g_Names[g_Count++] = nullptr;
    // pointers into g_Extra move when it grows: refresh all extra name pointers
    for (DWORD i = 0; i < g_Extra.size(); i++) g_Names[OLD_COUNT + i] = g_Extra[i].c_str();
}

static void Publish()
{
    *(DWORD*)BLOCK_COUNT = g_Count;
    *(DWORD*)BLOCK_NAMES = (DWORD)g_Names;
}

static void __cdecl CopyCountHook()
{
    DWORD before = g_Count;
    __try
    {
        if (void* doc = ((XmlOpenFn)FN_XML_OPEN)(XML_SLOT, 0, 1))
        {
            for (void* e = ((XmlFirstFn)FN_XML_FIRST)(doc, "Anim_Group"); e; e = ((XmlNextFn)FN_XML_NEXT)(doc, e, "Anim_Group"))
                AddName(((XmlTextFn)FN_XML_TEXT)(e, "Name"));
            ((XmlCloseFn)FN_XML_CLOSE)(doc);
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { Log("anim groups: EXCEPTION 0x%08X reading anim_groups.xtbl", GetExceptionCode()); }
    Publish();
    Log("anim groups: %u built-in + %u from anim_groups.xtbl = %u (capacity %u)%s", OLD_COUNT, g_Count - OLD_COUNT,
        g_Count, g_Cap, g_Count > before ? "" : " (unchanged)");
    for (DWORD i = before; i < g_Count; i++) Log("  anim group %u: %s", i, g_Names[i]);
    ((void(__cdecl*)())FN_COPY_COUNT)();
}

// replaces "mov eax, [records]" before the parent link write: edi = group, esi = parent index
__declspec(naked) static void GuardStub()
{
    __asm {
        push eax
        mov eax, GROUP_COUNT
        mov eax, dword ptr [eax]
        cmp edi, eax
        jae skip
        cmp esi, eax
        jae skip
        pop eax
        mov eax, GROUP_RECORDS
        mov eax, dword ptr [eax]
        push GUARD_BACK
        ret
    skip:
        pop eax
        lock inc g_Skipped
        mov esi, dword ptr [esp + 0x10]       // what the skipped block restores (the xml doc)
        push GUARD_SKIP
        ret
    }
}

// CO-OP (checked 2026-10-14): the only anim group index sent between players is the Lua "set anim
// group" message (sender FUN_00A5D7B0: name -> index, message 0x43 / 0x17 = u16 character handle +
// u32 index; receiver FUN_00A28680 stores it at character +0x178 and FUN_0049DAC0 without a bound).
// A partner with other anim groups could send an index past ours -> the receiver maps it to 0
// (Default); -1 (the game's own "unknown name") passes. No save code uses anim group indexes.
static const DWORD RECV_AT = 0x00A286CE, RECV_BACK = 0x00A286D8;
static const BYTE BYTES_RECV[] = {0x8B, 0x7C, 0x24, 0x0C, 0x89, 0xB8, 0x78, 0x01, 0x00, 0x00};
static volatile LONG g_RecvClamped;

// replaces "mov edi, [esp+0xC] / mov [eax+0x178], edi" (eax = character anim state)
__declspec(naked) static void RecvStub()
{
    __asm {
        mov edi, dword ptr [esp + 0xC]
        cmp edi, -1
        je store
        push eax
        mov eax, GROUP_COUNT
        cmp edi, dword ptr [eax]
        pop eax
        jb store
        xor edi, edi
        lock inc g_RecvClamped
        mov dword ptr [esp + 0xC], edi
    store:
        mov dword ptr [eax + 0x178], edi
        push RECV_BACK
        ret
    }
}
static bool RecvUsage(DWORD& used, DWORD& cap) { used = (DWORD)g_RecvClamped; cap = 0; return used != 0; }

static bool GroupUsage(DWORD& used, DWORD& cap) { used = Read32(GROUP_COUNT); cap = g_Cap; return used != 0; }
static bool SkipUsage(DWORD& used, DWORD& cap)
{
    used = (DWORD)g_Skipped; cap = 0;
    return used != 0;                         // only logged once an entry was skipped
}

// offline check (selftest): add names as if they came from the xtbl and publish
extern "C" __declspec(dllexport) DWORD __cdecl SrttLimits_AnimGroupsAdd(const char* name)
{
    if (!g_Names) return 0;
    AddName(name);
    Publish();
    return g_Count;
}

void InstallAnimGroups()
{
    DWORD n = (DWORD)IniInt("Anim", "AnimGroups", MAX_GROUPS);
    if (n > MAX_GROUPS) n = MAX_GROUPS;
    bool guardOk = Matches(GUARD_AT, BYTES_GUARD, sizeof BYTES_GUARD)
                   && Read8(GUARD_SKIP) == 0x68 && Read32(GUARD_SKIP + 1) == 0x012A5E38;   // push "Anim_Group"
    if (guardOk)
    {
        WriteJmp(GUARD_AT, GuardStub, sizeof BYTES_GUARD);
        AddUsage("anim group parent links skipped (unknown name)", SkipUsage);
        Log("  anim groups: parent link guard at 0x%08X", GUARD_AT);
    }
    else
        Log("  anim groups: unexpected code at 0x%08X -- parent link guard NOT installed", GUARD_AT);
    if (Matches(RECV_AT, BYTES_RECV, sizeof BYTES_RECV))
    {
        WriteJmp(RECV_AT, RecvStub, sizeof BYTES_RECV);
        AddUsage("co-op anim group indexes out of range (set to Default)", RecvUsage);
        Log("  anim groups: co-op receiver guard at 0x%08X", RECV_AT);
    }
    else
        Log("  anim groups: unexpected code at 0x%08X -- co-op receiver guard NOT installed", RECV_AT);
    if (n <= OLD_COUNT)
    {
        Log("  anim groups: vanilla %u", OLD_COUNT);
        return;
    }
    if (CallTarget(CALL_COPY_COUNT) != FN_COPY_COUNT || Read32(OLD_NAMES) == 0)
    {
        Log("  anim groups: unexpected code at 0x%08X -- NOT raised", CALL_COPY_COUNT);
        return;
    }
    g_Names = (const char**)TableAlloc(n * 4, 4);
    if (!g_Names) { Log("  anim groups: allocation failed -- NOT raised"); return; }
    for (DWORD i = 0; i < OLD_COUNT; i++) g_Names[i] = *(const char**)(OLD_NAMES + i * 4);
    g_Count = OLD_COUNT;
    g_Cap = n;
    g_Extra.reserve(n);
    Write32(CALL_COPY_COUNT + 1, (DWORD)CopyCountHook - (CALL_COPY_COUNT + 5));
    AddUsage("anim groups", GroupUsage);
    Log("  anim groups: %u -> up to %u (names from anim_groups.xtbl at anim init, call 0x%08X)", OLD_COUNT, n, CALL_COPY_COUNT);
}
