// interface.cpp -- interface bitmap images (the named images of the UI bitmap sheets, 2026-10-10)
//
// Every <Properties> entry of every sheet listed in bitmap_sheets.xtbl (ui_bms_*.xtbl) becomes one
// entry of a fixed table: 0x680 (1664) x 0x18 {name, sheet, x, y, w, h} at 0x06190908, count at
// 0x0619B10C. FUN_00E902F0 (per-sheet loader) stops adding at 0x680 -- images past it silently
// don't exist (vanilla uses ~1600 plus the DLC sheets). The table is reached through 25 operands
// in the image module 0x00E8FB4D..0x00E904E3 (base + the five field offsets) and bounded by one
// "cmp [count], 0x680" at 0x00E903D0. Moved to [Interface] Images.
// Each image name is also copied into the "Bitmap Image Names" string pool (0x0619B110): 48 KB
// allocated in FUN_00E90580 and handed to the pool by FUN_00DB4CA0(buffer, size, name) at
// 0x00E905FA; a full pool gives the image a NULL name. That call is redirected to a buffer of
// [Interface] ImageNamesKB.
// The name -> index hash map (0x0474B1A8) has 0xA80 slots for sheets (max 0x180) and images, so
// images are capped at 0xA80 - 0x180 = 2304.
// Other plugins can read the table base from the patched operand *(DWORD*)0x00E8FBB6.

#include "common.h"
#include <cstdio>
#include <cstring>

static const Op IM_OPS[] = {
    {0x00E8FB50, 0x06190918}, {0x00E8FB5A, 0x0619091C}, {0x00E8FBB6, 0x06190908}, {0x00E8FBE5, 0x06190908},
    {0x00E8FC05, 0x06190908}, {0x00E8FCE2, 0x0619090C}, {0x00E8FDA5, 0x0619090C}, {0x00E8FDD0, 0x06190914},
    {0x00E8FDE7, 0x06190910}, {0x00E8FE5A, 0x0619090C}, {0x00E8FEB4, 0x06190910}, {0x00E8FEBB, 0x06190910},
    {0x00E8FED1, 0x06190918}, {0x00E8FEE1, 0x06190918}, {0x00E8FEF3, 0x06190914}, {0x00E8FF09, 0x06190914},
    {0x00E8FF1D, 0x0619091C}, {0x00E8FF2D, 0x0619091C}, {0x00E9029B, 0x06190908}, {0x00E90409, 0x06190908},
    {0x00E9042E, 0x0619090C}, {0x00E9045A, 0x06190910}, {0x00E90486, 0x06190914}, {0x00E904B2, 0x06190918},
    {0x00E904E6, 0x0619091C},
};
static const DWORD IM_OLD_BASE = 0x06190908, IM_ENTRY = 0x18, IM_OLD = 0x680, IM_MAX = 0xA80 - 0x180;
static const DWORD IM_COUNT = 0x0619B10C;
static const DWORD IM_BOUND = 0x00E903D6;        // cmp dword ptr [0x0619B10C], 0x680 (imm32)
static const DWORD CALL_POOL_INIT = 0x00E905FA;  // FUN_00E90580 -> FUN_00DB4CA0(buffer, size, name)
static const DWORD FN_POOL_INIT = 0x00DB4CA0;
static const DWORD NAME_POOL = 0x0619B110;       // string pool object: +0x3C size, +0x44 used
static const DWORD NAMES_OLD = 0xC000;

static BYTE* g_ImageTable;
static DWORD g_Images;
static BYTE* g_Names;
static DWORD g_NamesSize;

typedef void(__thiscall* PoolInitFn)(void* pool, void* buffer, DWORD size, const char* name);

// replaces the thiscall at 0x00E905FA (ecx = pool; the game's own 48 KB buffer stays unused)
static void __fastcall HookPoolInit(void* pool, void*, void* buffer, DWORD size, const char* name)
{
    ((PoolInitFn)FN_POOL_INIT)(pool, g_Names, g_NamesSize, name);
    Log("interface image names: %u KB at %08X (was %u KB at %08X)", g_NamesSize / 1024, (DWORD)g_Names,
        size / 1024, (DWORD)buffer);
}

// [Auto] "image names" (bytes, 2026-12-22): a bigger buffer until the game's pool set-up took ours
static const DWORD NAMES_MAX = 0x1000000;
static DWORD ImageNamesCap() { return g_NamesSize; }
static DWORD ImageNamesGrow(DWORD want)
{
    if (!g_Names || want <= g_NamesSize || Read32(NAME_POOL + 0x3C)) return g_NamesSize;
    if (want > NAMES_MAX) want = NAMES_MAX;
    want = (want + 0xFFF) & ~0xFFFu;
    BYTE* b = (BYTE*)VirtualAlloc(nullptr, want, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!b) return g_NamesSize;
    VirtualFree(g_Names, 0, MEM_RELEASE);
    g_Names = b;
    g_NamesSize = want;
    return want;
}

static bool ImageUsage(DWORD& used, DWORD& cap)
{
    used = Read32(IM_COUNT);
    cap = g_Images ? g_Images : IM_OLD;
    return used != 0;
}

// [Auto]: the table always has room for IM_MAX; only the bound grows, before any sheet loads
static DWORD ImageCap() { return g_Images ? g_Images : IM_OLD; }
static DWORD ImageGrow(DWORD want)
{
    if (!g_Images || want <= g_Images || Read32(IM_COUNT) != 0) return ImageCap();
    if (want > IM_MAX) want = IM_MAX;
    Write32(IM_BOUND, want);
    g_Images = want;
    return want;
}

static bool NameUsage(DWORD& used, DWORD& cap)
{
    used = Read32(NAME_POOL + 0x44);
    cap = Read32(NAME_POOL + 0x3C);
    return cap != 0;
}

// ---- interface slot ([Interface] UiSlotKB, 2026-10-24) -------------------------------------------------------------
// FUN_005D42D0 sets up allocator 20 "Interface slots": ONE block of 0x85000 (544,768) cpu bytes (+ 0x400 gpu), bump-
// allocated by FUN_00DB1640 from the 2 MB interface cpu pool 0x0489E7BC (buffer: aligned malloc "push 0x200000" imm32
// 0x005D5B0E, size: "mov [0x0489E7F8], 0x200000" imm32 0x005D5B6F; ~504 KB of it stays free in vanilla). A UI
// container that doesn't fit doesn't load: a merged hud.str2_pc of 545,941 cpu = NO HUD at all
// (~543,600 still loaded). Three imm32s carry the slot size (0x005D5CEA / 0x005D5D27 / 0x005D5D54); the 2 MB pool
// grows by the same amount (both imm32s) so everything else in it keeps its room. (10-24 first build grew the 0xC20000
// GPU buffer's second use instead -> the 2 MB pool ran out right after the slot -> null write 0x00DB58A3 at boot.) [Auto] "interface slot" (bytes,
// loader: biggest UI container's cpu + 16 per prim) grows it while FUN_005D42D0 hasn't run. CEG-clear.
static const DWORD UI_SLOT_OPS[] = {0x005D5CEA, 0x005D5D27, 0x005D5D54};
static const DWORD UI_POOL_PUSH = 0x005D5B0E, UI_POOL_SIZE = 0x005D5B6F, UI_SLOT_OLD = 0x85000, UI_POOL_OLD = 0x200000,
                   UI_SLOT_MAX = 0x1000000;
static const DWORD UI_POOL = 0x0489E7BC;                    // mempool: +0x3C size, +0x44 used
static const DWORD UI_SETUP_DONE = 0x0489CD1C + 0x38;       // vehicle component cpu pool buffer (same set-up function)
static DWORD g_VintExtra;                                  // bytes the vint element pools add to the 2 MB pool
// Other room in the pool ([Interface] PoolExtraKB, 2026-11-03): the slot and vint raises only add what they take, so the
// pool kept vanilla's ~200 KB for everything else (94.7% full in play). PoolExtraKB (default 1024) is added on top. The
// pool is filled while the game starts and hardly changes after that (12-22 log: 1.2 MB stays free).
static DWORD g_PoolExtra;
static DWORD UiSlotCap() { return Read32(UI_SLOT_OPS[0]); }
static DWORD UiSlotSet(DWORD v)
{
    if (v < UI_SLOT_OLD) v = UI_SLOT_OLD;
    if (v > UI_SLOT_MAX) v = UI_SLOT_MAX;
    v = (v + 0xFFF) & ~0xFFFu;
    for (DWORD at : UI_SLOT_OPS) Write32(at, v);
    Write32(UI_POOL_PUSH, UI_POOL_OLD + (v - UI_SLOT_OLD) + g_VintExtra + g_PoolExtra);
    Write32(UI_POOL_SIZE, UI_POOL_OLD + (v - UI_SLOT_OLD) + g_VintExtra + g_PoolExtra);
    return v;
}
static DWORD UiSlotGrow(DWORD want)
{
    if (want <= UiSlotCap() || Read32(UI_SETUP_DONE)) return UiSlotCap();
    return UiSlotSet(want);
}
static bool UiPoolUsage(DWORD& used, DWORD& cap)
{
    if (!Readable(UI_POOL, 0x48)) return false;
    cap = Read32(UI_POOL + 0x3C);
    used = Read32(UI_POOL + 0x44);
    return cap != 0;
}
static void InstallUiSlot()
{
    AddUsage("interface pool", UiPoolUsage, true);
    DWORD kb = (DWORD)IniInt("Interface", "UiSlotKB", 1024);
    for (DWORD at : UI_SLOT_OPS)
        if (Read32(at) != UI_SLOT_OLD)
        {
            Log("  interface slot: operand 0x%08X = 0x%X, expected 0x85000 -- NOT raised", at, Read32(at));
            return;
        }
    if (Read8(UI_POOL_PUSH - 1) != 0x68 || Read32(UI_POOL_PUSH) != UI_POOL_OLD || Read32(UI_POOL_SIZE - 5) != 0x89E7F805
        || Read32(UI_POOL_SIZE) != UI_POOL_OLD)
    {
        Log("  interface slot: unexpected pool size code at 0x%08X / 0x%08X -- NOT raised", UI_POOL_PUSH - 1, UI_POOL_SIZE - 6);
        return;
    }
    g_PoolExtra = (DWORD)IniInt("Interface", "PoolExtraKB", 1024) * 1024;
    if (g_PoolExtra > 0x1000000) g_PoolExtra = 0x1000000;
    g_PoolExtra = (g_PoolExtra + 0xFFF) & ~0xFFFu;
    DWORD v = UiSlotSet(kb * 1024);
    AddAuto("interface slot", UiSlotGrow, UiSlotCap, UI_SLOT_MAX);
    Log("  interface slot: %u -> %u KB (interface pool %u -> %u KB; one UI container, e.g. hud.str2_pc, must fit)",
        UI_SLOT_OLD / 1024, v / 1024, UI_POOL_OLD / 1024, Read32(UI_POOL_PUSH) / 1024);
}

// ---- vint element pools ([Interface] Vint<Type>, 2026-10-24) -------------------------------------------------------
// Every vint element type has a FIXED pool, built by its factory's registration in the vint init (called from
// 0x00E91DD0, at runtime): count pushed as an immediate, count x element size taken from the 2 MB interface cpu pool
// [0x061B7AE8] = 0x0489E7BC; factory +4 free list, +8 used list, +0xC used, +0x10 capacity, +0x14 array. An empty free
// list makes create / clone return NULL -- no heap fallback. Seen as crash 0x008F5808: bitmap_circle 100 / 100
// (HUD mods with many radial rings) -> a cloned object indicator came out without its
// circle children and FUN_008F4DC0 read through the NULL. Counts in that crash dump: tween 712/1157, animation 265/513,
// group 371/921, clip 5/32, bitmap 901/1500, text 242/500, video 0/2, sr2_map 1/3, bitmap_circle 100/100,
// document 90/400, gradient 0/5. bitmap_circle's count is "push 0x64" (imm8) at 0x00EA2FA9 -> a cave pushes
// VINT_POOLS below; the 2 MB pool grows by the extra elements (0xE0 each). Every pool's use is logged.
// All pools start at [Interface] Vint<Type> (default 2 x vanilla, circles 512). imm32 counts are patched in place, imm8
// ones (clip, video, sr2_map, circles) get a generated stub "push n / mov ecx, factory / jmp back". point has no pool
// (count 0) and stays.
//
// And they grow while playing (2026-12-22). All factories
// share vtable +4 "create" FUN_00E9DCE0: it takes the first element of the free ring (+4) and links it into the used ring
// (+8). With an empty free ring VintGrow first links a new block in: own VirtualAlloc memory, each element built by the
// type's own constructor, as the factory's set-up does. Elements are only reached through the rings, their parents and the
// handle hash; the two vtable functions that calculate with the array (+0x14) and capacity (+0x10) have no caller, and
// those fields stay as they are. The rings have no lock in the game either (UI thread only).
// The start sizes are fixed (no ini settings). [Interface] UiElements=0: vanilla sizes,
// nothing grows. Gradients: neither raised nor grown.
//
// Three functions copy tweens / animations into a list on the stack that is as long as the VANILLA pool and has no bound:
//   FUN_00E9D3C0 every running tween, 1158 entries; FUN_00E9D820 every animation, 513 entries -> own buffers
//   FUN_00E9D790 the tweens of one animation, 1157 entries -> bounded (it can call itself through a tween's callback)
// One more overwrites the return address. Raising the two pools needs these fixes, so without them both stay vanilla.
struct VintPool { const char* name; DWORD push, factory, old, size, def, ctorPush, ctor; };
static const VintPool VINT_POOLS[] = {
    {"vint tweens", 0x00E9D315, 0x0474B910, 1157, 0x118, 2314, 0x00E9D110, 0x00E9BF50},
    {"vint animations", 0x00E9DCB5, 0x0474BA40, 513, 0x6C, 1026, 0x00E9DBD0, 0x00E9D6C0},
    {"vint groups", 0x00E9EF29, 0x0474BB88, 921, 0xA0, 1842, 0x00E9EE30, 0x00E9EC20},
    {"vint clips", 0x00E9F4E9, 0x0474BC78, 32, 0xAC, 64, 0x00E9F3F0, 0x00E9F000},
    {"vint bitmaps", 0x00E9FB69, 0x0474BDA0, 1500, 0xD8, 3000, 0x00E9FA70, 0x00E9F600},
    {"vint texts", 0x00EA1539, 0x0474C100, 500, 0x110, 1000, 0x00EA13B0, 0x00EA12A0},
    {"vint videos", 0x00EA23B9, 0x0474C358, 2, 0x110, 2, 0x00EA22C0, 0x00EA1B40},
    {"vint sr2 maps", 0x00EA28A9, 0x0474C438, 3, 0xA8, 3, 0x00EA27B0, 0x00EA2490},
    {"vint bitmap circles", 0x00EA2FA9, 0x0474C5A8, 100, 0xE0, 512, 0x00EA2EB0, 0x00EA29A0},
    {"vint documents", 0x00EA34D9, 0x0474C664, 400, 0xA8, 800, 0x00EA31E0, 0x00EA3110},
    // NEVER raised: raising it (stub at 0x00EA3E79) makes the game ExitProcess(0) ~15 s into start (10-24 bisect: every
    // other pool raised fine, + gradients 5 -> 10 alone quit; likely a CEG hidden range). Used 0 / 5 in every run.
    {"vint gradients", 0x00EA3E79, 0x0474C7F8, 5, 0x118, 5, 0, 0},
};
static const int VINT_N = (int)COUNT(VINT_POOLS);
static const DWORD VINT_MAX = 16384;
static const DWORD VINT_CREATE = 0x00E9DCE0;                // mov eax, [ecx+4] / push esi / xor esi, esi (6 bytes)
static bool g_VintGrows[VINT_N], g_VintFull[VINT_N];
static DWORD g_VintAdded[VINT_N];                           // elements in the grown blocks
template <int I> static bool VintUsage(DWORD& used, DWORD& cap)
{
    DWORD f = VINT_POOLS[I].factory;
    cap = Read32(f + 0x10) + g_VintAdded[I];
    used = Read32(f + 0xC);
    return Read32(f + 0x14) != 0;
}
static const UsageFn VINT_USAGE[] = {VintUsage<0>, VintUsage<1>, VintUsage<2>, VintUsage<3>, VintUsage<4>, VintUsage<5>,
                                     VintUsage<6>, VintUsage<7>, VintUsage<8>, VintUsage<9>, VintUsage<10>};
static_assert(COUNT(VINT_USAGE) == COUNT(VINT_POOLS), "one reader per pool");

// the free ring of `factory` is empty: half the pool again, at least what fits 64 KB
static void __cdecl VintGrow(DWORD factory)
{
    int i = 0;
    while (i < VINT_N && VINT_POOLS[i].factory != factory) i++;
    if (i == VINT_N || !g_VintGrows[i] || !Read32(factory + 0x14)) return;
    const VintPool& p = VINT_POOLS[i];
    DWORD have = Read32(factory + 0x10) + g_VintAdded[i];
    DWORD n = have / 2 > 0x10000 / p.size ? have / 2 : 0x10000 / p.size;
    if (n > VINT_MAX - have) n = VINT_MAX - have;
    BYTE* block = have < VINT_MAX ? (BYTE*)VirtualAlloc(nullptr, n * p.size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE) : nullptr;
    if (!block)
    {
        if (!g_VintFull[i]) Log("%s: %u in use and no room for more  WARNING: FULL", p.name, have);
        g_VintFull[i] = true;
        return;
    }
    for (DWORD k = 0; k < n; k++)
    {
        BYTE* e = block + k * p.size;
        ((void(__thiscall*)(void*))p.ctor)(e);
        *(BYTE**)(e + 0x14) = block + (k + 1) % n * p.size;         // next
        *(BYTE**)(e + 0x18) = block + (k + n - 1) % n * p.size;     // previous
    }
    *(BYTE**)(factory + 4) = block;
    g_VintAdded[i] += n;
    Log("%s: all %u in use, grown to %u", p.name, have, have + n);
}

static DWORD g_VintCreateBack = VINT_CREATE + 6;
static void __declspec(naked) VintCreateStub()              // ecx = factory
{
    __asm {
        cmp dword ptr [ecx + 4], 0
        jne go
        push ecx
        push ecx
        call VintGrow
        add esp, 4
        pop ecx
    go:
        mov eax, [ecx + 4]
        push esi
        xor esi, esi
        jmp dword ptr [g_VintCreateBack]
    }
}

static DWORD g_TweenList[VINT_MAX], g_AnimList[VINT_MAX];
static const DWORD CHILD_LIST = 0x00E9D7B8;
enum { CHILD_LIST_MAX = 1157 };
static DWORD g_ChildListBack = CHILD_LIST + 5;
static void __declspec(naked) ChildListStub()               // esi = tween, edi = entries so far
{
    __asm {
        cmp edi, CHILD_LIST_MAX
        jae full
        mov [esp + edi * 4 + 8], esi
        inc edi
    full:
        jmp dword ptr [g_ChildListBack]
    }
}

static bool FixVintLists()
{
    static const DWORD TWEEN_AT = 0x00E9D401, ANIM_AT = 0x00E9D82E, ANIM_LIST = 0x061CA59C, ANIM_COUNT = 0x061CA5A0;
    static const BYTE tween[] = {0x8D, 0x84, 0x24, 0x18, 0x06, 0x00, 0x00};         // lea eax, [esp+0x618]
    static const BYTE child[] = {0x89, 0x74, 0xBC, 0x08, 0x47};                     // mov [esp+edi*4+8], esi / inc edi
    // lea eax, [esp] / push edx / mov [list], eax / mov dword ptr [count], 0
    static const BYTE anim[] = {0x8D, 0x04, 0x24, 0x52, 0xA3, 0x9C, 0xA5, 0x1C, 0x06, 0xC7, 0x05, 0xA0, 0xA5, 0x1C, 0x06, 0, 0, 0, 0};
    if (!Matches(TWEEN_AT, tween, sizeof tween) || !Matches(ANIM_AT, anim, sizeof anim) || !Matches(CHILD_LIST, child, sizeof child))
        return false;
    BYTE t[sizeof tween] = {0xB8, 0, 0, 0, 0, 0x90, 0x90};                          // mov eax, own list
    *(DWORD*)(t + 1) = (DWORD)g_TweenList;
    WriteCode(TWEEN_AT, t, sizeof t);
    BYTE a[sizeof anim] = {0x52, 0xC7, 0x05, 0, 0, 0, 0, 0, 0, 0, 0,                // push edx / mov dword ptr [list], own list
                           0x83, 0x25, 0, 0, 0, 0, 0x00, 0x90};                     // and dword ptr [count], 0
    *(DWORD*)(a + 3) = ANIM_LIST;
    *(DWORD*)(a + 7) = (DWORD)g_AnimList;
    *(DWORD*)(a + 13) = ANIM_COUNT;
    WriteCode(ANIM_AT, a, sizeof a);
    WriteJmp(CHILD_LIST, ChildListStub, sizeof child);
    return true;
}

static void InstallVintPools()
{
    static const BYTE create[] = {0x8B, 0x41, 0x04, 0x56, 0x33, 0xF6};
    for (int i = 0; i < VINT_N; i++) AddUsage(VINT_POOLS[i].name, VINT_USAGE[i]);
    if (!IniInt("Interface", "UiElements", 1))
    {
        Log("  vint pools: vanilla (UiElements=0)");
        return;
    }
    BYTE* stubs = (BYTE*)VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    DWORD nStub = 0, raised = 0, growing = 0;
    bool lists = FixVintLists(), hook = Matches(VINT_CREATE, create, sizeof create);
    if (!lists) Log("  vint tweens / animations: unexpected code in the per-frame lists -- NOT raised");
    if (!hook) Log("  vint pools: unexpected code at 0x%08X -- they do NOT grow while playing", VINT_CREATE);
    for (int i = 0; i < VINT_N; i++)
    {
        const VintPool& p = VINT_POOLS[i];
        if (!p.ctor || (i < 2 && !lists)) continue;         // gradients; tweens, animations
        DWORD n = p.def;
        // the set-up's "push constructor / push edi / lea ebx, [eax+4] / push element size"
        DWORD size = Read8(p.ctorPush + 9) == 0x6A ? Read8(p.ctorPush + 10) : Read32(p.ctorPush + 10);
        if (hook && Read8(p.ctorPush) == 0x68 && Read32(p.ctorPush + 1) == p.ctor && size == p.size)
        {
            g_VintGrows[i] = true;
            growing++;
        }
        else if (hook)
            Log("  %s: unexpected code at 0x%08X -- does NOT grow while playing", p.name, p.ctorPush);
        if (n <= p.old) continue;
        bool imm8 = Read8(p.push) == 0x6A;
        bool ok = imm8 ? Read8(p.push + 1) == p.old && Read8(p.push + 2) == 0xB9 && Read32(p.push + 3) == p.factory
                       : Read8(p.push) == 0x68 && Read32(p.push + 1) == p.old && Read8(p.push + 5) == 0xB9;
        if (!ok || (imm8 && (!stubs || nStub + 16 > 0x1000)))
        {
            Log("  %s: unexpected code at 0x%08X -- left at %u", p.name, p.push, p.old);
            continue;
        }
        if (imm8)
        {
            BYTE* st = stubs + nStub;
            st[0] = 0x68; *(DWORD*)(st + 1) = n;                                  // push n
            st[5] = 0xB9; *(DWORD*)(st + 6) = p.factory;                          // mov ecx, factory
            st[10] = 0xE9; *(DWORD*)(st + 11) = (p.push + 7) - (DWORD)(st + 15);  // jmp back
            nStub += 16;
            WriteJmp(p.push, st, 7);
        }
        else
            Write32(p.push + 1, n);
        g_VintExtra += (n - p.old) * p.size;
        raised++;
        Log("  %s: %u -> %u", p.name, p.old, n);
    }
    if (growing) WriteJmp(VINT_CREATE, VintCreateStub, sizeof create);
    g_VintExtra = (g_VintExtra + 0xFFF) & ~0xFFFu;
    if (raised || growing)
        Log("  vint pools: %u raised (+%u bytes of the interface pool), %u grow while playing", raised, g_VintExtra, growing);
}

// ---- colour-grading LUT memory ([Graphics] LutKB, 2026-10-25) --------------------------------------------------------
// FUN_005D42D0 mallocs ONE block for memory type 0x29 "LUT" (push 0x30000 at 0x005D5F60, imm32 0x005D5F61) and hands the
// same block to the gpu heap [0x0489F940] vtable+0x90 as "lut gpu" (push 0x30000 at 0x005D6005, imm32 0x005D6006) -- both
// imm32s must change together. One LUT container = ~116 B cpu (its own 0x400 block) + a 131,072 B gvbm, so vanilla
// 0x30000 holds exactly ONE resident LUT; a second fails (status 5 / "Memory fail"). A mod that fades
// between two (e.g. by time of day) needs both. Default 384 KB = 3 LUTs. CEG-clear.
static const DWORD LUT_MALLOC = 0x005D5F61, LUT_POOL = 0x005D6006, LUT_OLD = 0x30000, LUT_MAX = 0x1000000;
// The type's CPU side is a separate "lut cpu" mempool 0x0489F8F0 of 0x400 bytes (push 0x400 at 0x005D5F48 = bump from the
// 11 MB general cpu pool 0x0489CA20, + its size "mov [0x0489F92C], 0x400" at 0x005D5FAE). Every LUT's cvbm header
// (~120 B, 16-aligned = 128) lives there, so it holds 8: the 9th LUT failed at "1 MB" with LutKB 2048.
// Sized with the gpu side: 128 B per 128 KB LUT + 512, min 0x400.
static const DWORD LUTC_PUSH = 0x005D5F49, LUTC_SIZE = 0x005D5FB4, LUTC_OLD = 0x400;
static void LutSet(DWORD v)
{
    Write32(LUT_MALLOC, v);
    Write32(LUT_POOL, v);
    DWORD c = ((v / 0x20000) * 0x80 + 0x200 + 0xFF) & ~0xFFu;
    if (c < LUTC_OLD) c = LUTC_OLD;
    Write32(LUTC_PUSH, c);
    Write32(LUTC_SIZE, c);
}
static bool LutUsage(DWORD& used, DWORD& cap)
{
    DWORD heap = Read32(0x0489F940);
    if (!heap || !Readable(heap, 0x48)) return false;
    cap = Read32(heap + 0x3C);
    used = Read32(heap + 0x44);
    return cap != 0 && cap < 0x10000000 && used <= cap;
}
// [Auto] "lut gpu" (bytes, 2026-10-26): a plugin that keeps LUTs of its own resident asks for them, + 4 x 128 KB for
// the game's own TOD / scripted / pause LUTs and slack -- the heap is a STACK, a free drops everything above the
// freed block. Grows both imm32s while FUN_005D42D0 hasn't run.
static DWORD LutCap() { return Read32(LUT_POOL); }
static DWORD LutGrow(DWORD want)
{
    if (want <= LutCap() || Read32(0x0489CD1C + 0x38)) return LutCap();
    if (want > LUT_MAX) want = LUT_MAX;
    want = (want + 0xFFFF) & ~0xFFFFu;
    LutSet(want);
    return want;
}
static void InstallLut()
{
    AddUsage("lut gpu", LutUsage, true);
    DWORD v = (DWORD)IniInt("Graphics", "LutKB", 384) * 1024;
    if (v > LUT_MAX) v = LUT_MAX;
    v = (v + 0xFFF) & ~0xFFFu;
    if (v <= LUT_OLD) { Log("  lut memory: vanilla %u KB (one resident LUT)", LUT_OLD / 1024); return; }
    if (Read8(LUT_MALLOC - 1) != 0x68 || Read32(LUT_MALLOC) != LUT_OLD || Read8(LUT_POOL - 1) != 0x68 || Read32(LUT_POOL) != LUT_OLD
        || Read8(LUTC_PUSH - 1) != 0x68 || Read32(LUTC_PUSH) != LUTC_OLD || Read32(LUTC_SIZE - 4) != 0x0489F92C
        || Read32(LUTC_SIZE) != LUTC_OLD)
    {
        Log("  lut memory: unexpected code at 0x%08X / 0x%08X -- left at %u KB", LUT_MALLOC - 1, LUT_POOL - 1, LUT_OLD / 1024);
        return;
    }
    LutSet(v);
    AddAuto("lut gpu", LutGrow, LutCap, LUT_MAX);
    Log("  lut memory: %u -> %u KB (%u resident 128 KB LUTs; block 0x%08X + gpu heap size 0x%08X; lut cpu headers %u B)",
        LUT_OLD / 1024, v / 1024, v / 0x20000, LUT_MALLOC, LUT_POOL, Read32(LUTC_SIZE));
}

// ---- names of the interface documents -------------------------------------------------------
// String pool "UI String Pool" 0x0564F078: names of every vint document, its scripts, bitmaps and the documents it uses,
// each stored once. FUN_007B2650 allocates 12000 bytes for it at the first load of the documents and sets it up through
// the shared initialiser; the unmodded game leaves ~240 of them. A new document takes about 60. The names stay until
// the game exits. The pool gets our buffer instead (RedirectStringPool), the game's block stays unused.
static const DWORD DOCSTR_OBJ = 0x0564F078, DOCSTR_OLD = 12000, DOCSTR_SIZE = 0x10000;
static bool DocNamesUsage(DWORD& used, DWORD& cap) { return PoolUsage(DOCSTR_OBJ, used, cap); }

static void InstallDocumentNames()
{
    AddUsage("interface document names", DocNamesUsage, true);
    RedirectStringPool("interface document names", DOCSTR_OBJ, 0, DOCSTR_OLD, DOCSTR_SIZE);
}

// ---- script memory: 8 -> 16 MB -------------------------------------------------------------------------------------
// All Lua scripts (interface and missions) share one heap: a dlmalloc (FUN_00E7D1F0) whose "more core" FUN_00E7C810 hands
// out one fixed block (base 0x06187964, size 0x06187968, end of the part in use 0x0618796C, which only grows). When it
// is used up, scripts fail with "not enough memory". FUN_005D3440 allocates the block (aligned malloc, push), stores its
// size in the pool 0x0489D620, takes all of it from the pool again (push) and hands it to the heap by FUN_00E7C7E0 (push):
// four imm32s. FUN_00E7C2C0 compares what is in use with the size: above 60% it collects garbage a step at a time, above
// 80% everything at every call. Both scale with the size.
static const DWORD SCRIPT_OPS[] = {0x005D3C07, 0x005D3C47, 0x005D3DC1, 0x005D3DC9};
static const DWORD SCRIPT_OLD = 0x800000, SCRIPT_NEW = 0x1000000;
static const DWORD SCRIPT_BASE = 0x06187964, SCRIPT_SIZE = 0x06187968, SCRIPT_TOP = 0x0618796C;
static bool ScriptUsage(DWORD& used, DWORD& cap)
{
    const DWORD base = Read32(SCRIPT_BASE), top = Read32(SCRIPT_TOP);
    cap = Read32(SCRIPT_SIZE);
    used = top > base ? top - base : 0;
    return base && used;
}
static void InstallScriptMemory()
{
    AddUsage("script memory (peak)", ScriptUsage, true);
    static const BYTE STORE[] = {0xC7, 0x05, 0x5C, 0xD6, 0x89, 0x04};       // mov [0x0489D65C], imm32
    bool ok = Matches(SCRIPT_OPS[1] - sizeof STORE, STORE, sizeof STORE);
    for (DWORD at : SCRIPT_OPS) ok = ok && Read32(at) == SCRIPT_OLD && (at == SCRIPT_OPS[1] || Read8(at - 1) == 0x68);
    if (!ok || CallTarget(0x005D3DD8) != 0x00E7C7E0)
    {
        Log("  script memory: unexpected code at 0x%08X..0x%08X -- NOT raised", SCRIPT_OPS[0], SCRIPT_OPS[3]);
        return;
    }
    for (DWORD at : SCRIPT_OPS) Write32(at, SCRIPT_NEW);
    Log("  script memory: %u -> %u KB", SCRIPT_OLD / 1024, SCRIPT_NEW / 1024);
}

void InstallInterface()
{
    InstallScriptMemory();
    InstallLut();
    InstallVintPools();
    InstallUiSlot();
    InstallDocumentNames();
    DWORD n = (DWORD)IniInt("Interface", "Images", 2048);
    DWORD kb = (DWORD)IniInt("Interface", "ImageNamesKB", 128);
    if (n > IM_MAX) n = IM_MAX;
    if (kb > NAMES_MAX / 1024) kb = NAMES_MAX / 1024;
    bool images = n > IM_OLD, names = kb * 1024 > NAMES_OLD;
    if (!images && !names)
    {
        Log("  interface images: vanilla %u images, %u KB names", IM_OLD, NAMES_OLD / 1024);
        return;
    }
    if (images)
    {
        if (!CheckOps("interface images", IM_OPS, COUNT(IM_OPS)))
            images = false;
        else if (Read32(IM_BOUND) != IM_OLD)
        {
            Log("  interface images: bound %08X = 0x%X, expected 0x680 -- NOT raised", IM_BOUND, Read32(IM_BOUND));
            images = false;
        }
        else if (!(g_ImageTable = TableAlloc(IM_MAX * IM_ENTRY, IM_ENTRY)))
        {
            Log("  interface images: could not allocate %u bytes -- NOT raised", IM_MAX * IM_ENTRY);
            images = false;
        }
        if (images)
        {
            g_Images = n;
            MoveOps(IM_OPS, COUNT(IM_OPS), IM_OLD_BASE, (DWORD)g_ImageTable);
            Write32(IM_BOUND, n);
            Log("  interface images: %u -> %u at 0x%08X (%u operands, bound 0x%08X)", IM_OLD, n,
                (DWORD)g_ImageTable, (unsigned)COUNT(IM_OPS), IM_BOUND);
        }
    }
    if (names)
    {
        BYTE* c = (BYTE*)CALL_POOL_INIT;
        if (c[0] != 0xE8 || CALL_POOL_INIT + 5 + *(int*)(c + 1) != FN_POOL_INIT)
            Log("  interface image names: unexpected code at %08X -- NOT raised", CALL_POOL_INIT);
        else if (!(g_Names = (BYTE*)VirtualAlloc(nullptr, kb * 1024, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)))
            Log("  interface image names: could not allocate %u KB -- NOT raised", kb);
        else
        {
            g_NamesSize = kb * 1024;
            Write32(CALL_POOL_INIT + 1, (DWORD)HookPoolInit - (CALL_POOL_INIT + 5));
            AddAuto("image names", ImageNamesGrow, ImageNamesCap, NAMES_MAX);
            Log("  interface image names: %u -> %u KB (pool set-up call 0x%08X)", NAMES_OLD / 1024, kb, CALL_POOL_INIT);
        }
    }
    AddUsage("interface images", ImageUsage);
    if (g_Images) AddAuto("interface images", ImageGrow, ImageCap, IM_MAX);
    AddUsage("interface image names", NameUsage, true);
}
