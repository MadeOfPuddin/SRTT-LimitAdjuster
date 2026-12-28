// customization.cpp -- containers pool, customization names pool, cloth sim registry
// (mods' .sim_pc files are registered by PackfileLoader)
//
// CONTAINERS POOL (the ~1420 customize_item crash): FUN_005D3440 creates the permanent
//   "containers" allocator @ 0x0489CAC0 with a fixed 0xD0000-byte block. Every always-loaded asm
//   (customize_item, vfx, morphs...) puts its container + primitive records there; full ->
//   NULL -> write to [0+0x14] at 0x00DD78E2. Two imm32s: PUSH at 0x005D34EB, MOV [0x0489CAFC] at
//   0x005D352B. Pool objects: +0x38 block, +0x3C size, +0x44 used.
//
// CUSTOMIZATION NAMES ("player_customization_sp" string pool @ 0x05A94700, vtable 0x011223EC):
//   bump allocator over the fixed 0xB400-byte buffer 0x05A6F9C0 set up by the static
//   initialiser 0x0100AB9A (not patched, CEG). Full -> NULL mesh name -> _stricmp(NULL) crash
//   0xC0000417 at 0x00EAE5C2 (2026-10-10). Bigger heap buffer: the pool is repointed if the
//   initialiser already ran and the pool is empty, else a mid hook in FUN_00DB4CA0 (0x00DB4CD3,
//   mov [esi+0x38],ecx / mov [esi+0x3C],edx) swaps ecx/edx for this object.
//
// CLOTH SIMS: the game's registry (hash map @ 0x04953880) holds 384, vanilla fills 376. Its
//   only users: insert FUN_0073F980, find FUN_0073EF90 and the lookup's value load
//   MOV EBX,[EDX*4+0x04954488] at 0x00741315. Replacing insert + find and repointing that load
//   moves every sim into this table. Matching = the game's compare (case-insensitive name).
//   Used by sim_lookups.cpp and PackfileLoader:
//     int   SrttLimits_SimFind(const char* key)  index, -1 = not registered (key = name w/o ext)
//     DWORD SrttLimits_SimData(int index)        the registered sim data pointer
//     DWORD SrttLimits_SimCount() / SrttLimits_SimCapacity()  (capacity 0 = registry not active)

#include "common.h"
#include "safetyhook.hpp"
#include <mutex>
#include <string>
#include <unordered_map>

// ---- containers pool ----------------------------------------------------------
static const DWORD CONT_POOL_OLD = 0xD0000;
static const DWORD ADDR_POOL_PUSH = 0x005D34EB;     // 68 00 00 0D 00         push 0xD0000 (block size)
static const DWORD ADDR_POOL_MOV = 0x005D352B;      // C7 05 FC CA 89 04 ...  mov [0x0489CAFC], 0xD0000
static const BYTE BYTES_POOL_PUSH[] = {0x68, 0x00, 0x00, 0x0D, 0x00};
static const BYTE BYTES_POOL_MOV[] = {0xC7, 0x05, 0xFC, 0xCA, 0x89, 0x04, 0x00, 0x00, 0x0D, 0x00};
static const DWORD CONT_POOL_OBJ = 0x0489CAC0;

bool PoolUsage(DWORD obj, DWORD& used, DWORD& cap)
{
    cap = Read32(obj + 0x3C);
    used = Read32(obj + 0x44);
    return cap != 0;
}
static bool ContainersUsage(DWORD& used, DWORD& cap) { return PoolUsage(CONT_POOL_OBJ, used, cap); }

// [Auto] "containers pool" / "preload pool" (bytes, 2026-12-22): both sizes are read once, by the function that
// allocates the block; until then (block pointer still 0) the two imm32s of each can grow
static const DWORD CONT_POOL_MAX = 0x2000000;     // 32 MB, far beyond any need
static DWORD PoolImmGrow(DWORD obj, DWORD push, DWORD mov, DWORD want, DWORD max)
{
    DWORD cur = Read32(push + 1);
    if (want <= cur || Read32(obj + 0x38)) return cur;
    want = (want + 0xFFF) & ~0xFFFu;
    if (want > max) want = max;
    Write32(push + 1, want);
    Write32(mov + 6, want);
    return want;
}
static DWORD ContPoolCap() { return Read32(ADDR_POOL_PUSH + 1); }
static DWORD ContPoolGrow(DWORD want) { return PoolImmGrow(CONT_POOL_OBJ, ADDR_POOL_PUSH, ADDR_POOL_MOV, want, CONT_POOL_MAX); }

static void InstallContainerPool()
{
    DWORD size = (DWORD)IniInt("Customization", "ContainerPoolKB", 2048) * 1024;
    if (size < CONT_POOL_OLD) size = CONT_POOL_OLD;
    if (size > CONT_POOL_MAX) size = CONT_POOL_MAX;
    size = (size + 0xFFF) & ~0xFFFu;
    AddUsage("containers pool", ContainersUsage, true);
    if (!Matches(ADDR_POOL_PUSH, BYTES_POOL_PUSH, sizeof BYTES_POOL_PUSH) || !Matches(ADDR_POOL_MOV, BYTES_POOL_MOV, sizeof BYTES_POOL_MOV))
    {
        Log("  containers pool: unexpected bytes at 0x%08X / 0x%08X -- left at %u KB", ADDR_POOL_PUSH, ADDR_POOL_MOV, CONT_POOL_OLD / 1024);
        return;
    }
    if (size == CONT_POOL_OLD)
    {
        Log("  containers pool: vanilla %u KB", CONT_POOL_OLD / 1024);
        return;
    }
    Write32(ADDR_POOL_PUSH + 1, size);
    Write32(ADDR_POOL_MOV + 6, size);
    AddAuto("containers pool", ContPoolGrow, ContPoolCap, CONT_POOL_MAX);
    Log("  containers pool: %u KB -> %u KB", CONT_POOL_OLD / 1024, size / 1024);
}

// ---- preload pool (2026-10-10) ----------------------------------------------------
// The permanent "preload" allocator @ 0x0489F84C holds the always-loaded packfiles whole:
// preload_anim.vpp_pc (FUN_0070F100, 17.4 MB: every preloaded animation) + preload_rigs (FUN_0070EFE0;
// registered base cloth sims point into it), interface_startup / preload_items / preload_effects only
// with the flag 0x0489AC6C (and 0x0489AC70 / 0x012EFC14). FUN_005D42D0 allocates its block with a fixed
// size (CRT, align 4) and stores the same size in the object (+0x3C): two imm32s, as the containers
// pool. Vanilla 0x11EF000 (17.9 MB); peak 18,181,364 bytes used (live 10-15) = 97% of vanilla.
static const DWORD PRELOAD_POOL_OLD = 0x11EF000;
static const DWORD ADDR_PRELOAD_PUSH = 0x005D42DC;   // 68 00 F0 1E 01                  push 0x11EF000
static const DWORD ADDR_PRELOAD_MOV = 0x005D4319;    // C7 05 88 F8 89 04 00 F0 1E 01   mov [0x0489F888], 0x11EF000
static const BYTE BYTES_PRELOAD_PUSH[] = {0x68, 0x00, 0xF0, 0x1E, 0x01};
static const BYTE BYTES_PRELOAD_MOV[] = {0xC7, 0x05, 0x88, 0xF8, 0x89, 0x04, 0x00, 0xF0, 0x1E, 0x01};

static const DWORD PRELOAD_POOL_OBJ = 0x0489F84C, PRELOAD_POOL_MAX = 0x4000000;   // 64 MB
static DWORD PreloadPoolCap() { return Read32(ADDR_PRELOAD_PUSH + 1); }
static DWORD PreloadPoolGrow(DWORD want) { return PoolImmGrow(PRELOAD_POOL_OBJ, ADDR_PRELOAD_PUSH, ADDR_PRELOAD_MOV, want, PRELOAD_POOL_MAX); }

static void InstallPreloadPool()
{
    DWORD size = (DWORD)IniInt("Customization", "PreloadPoolKB", 24576) * 1024;
    if (size < PRELOAD_POOL_OLD) size = PRELOAD_POOL_OLD;
    if (size > PRELOAD_POOL_MAX) size = PRELOAD_POOL_MAX;
    size = (size + 0xFFF) & ~0xFFFu;
    if (!Matches(ADDR_PRELOAD_PUSH, BYTES_PRELOAD_PUSH, sizeof BYTES_PRELOAD_PUSH) || !Matches(ADDR_PRELOAD_MOV, BYTES_PRELOAD_MOV, sizeof BYTES_PRELOAD_MOV))
    {
        Log("  preload pool: unexpected bytes at 0x%08X / 0x%08X -- left at %u KB", ADDR_PRELOAD_PUSH, ADDR_PRELOAD_MOV, PRELOAD_POOL_OLD / 1024);
        return;
    }
    if (size == PRELOAD_POOL_OLD)
    {
        Log("  preload pool: vanilla %u KB", PRELOAD_POOL_OLD / 1024);
        return;
    }
    Write32(ADDR_PRELOAD_PUSH + 1, size);
    Write32(ADDR_PRELOAD_MOV + 6, size);
    AddAuto("preload pool", PreloadPoolGrow, PreloadPoolCap, PRELOAD_POOL_MAX);
    Log("  preload pool: %u KB -> %u KB", PRELOAD_POOL_OLD / 1024, size / 1024);
}

// ---- customization names string pool --------------------------------------------
static const DWORD CUSTSTR_OBJ = 0x05A94700, CUSTSTR_VT = 0x011223EC, CUSTSTR_BUF = 0x05A6F9C0, CUSTSTR_OLD = 0xB400;
static const DWORD ADDR_STRPOOL_INIT_SET = 0x00DB4CD3;
static const BYTE BYTES_STRPOOL_INIT_SET[] = {0x89, 0x4E, 0x38, 0x89, 0x56, 0x3C};
static SafetyHookMid g_CustStrInitHook;

// pools whose buffer is ours: the mid hook in the shared initialiser FUN_00DB4CA0 hands it out (esi = pool object),
// or it was put into the object because that initialiser had already run
struct PoolRedirect { DWORD obj; BYTE* buf; DWORD size; };
static PoolRedirect g_PoolRedirects[8];
static int g_PoolRedirectN;

static void CustStrInitMid(SafetyHookContext& c)
{
    for (int i = 0; i < g_PoolRedirectN; i++)
        if (c.esi == g_PoolRedirects[i].obj)
        {
            c.ecx = (uintptr_t)g_PoolRedirects[i].buf;
            c.edx = g_PoolRedirects[i].size;
        }
}

DWORD StringPoolSize(DWORD obj)
{
    for (int i = 0; i < g_PoolRedirectN; i++)
        if (g_PoolRedirects[i].obj == obj) return g_PoolRedirects[i].size;
    return 0;
}

// The pool object only knows its buffer (+0x38) and size (+0x3C); strings are handed out as pointers into the buffer.
// So the buffer can be swapped as long as the pool holds no string: in the redirect if the initialiser hasn't run,
// and in the object as well if it has. (The old buffer has never been written to by then.)
DWORD StringPoolGrow(DWORD obj, DWORD want)
{
    for (int i = 0; i < g_PoolRedirectN; i++)
    {
        PoolRedirect& p = g_PoolRedirects[i];
        if (p.obj != obj) continue;
        bool built = Read32(obj) == CUSTSTR_VT;
        if (want <= p.size || (built && (Read32(obj + 0x38) != (DWORD)p.buf || Read32(obj + 0x44) || Read32(obj + 0x54))))
            return p.size;
        want = (want + 0xFFF) & ~0xFFFu;
        BYTE* buf = (BYTE*)VirtualAlloc(nullptr, want, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!buf) return p.size;
        BYTE* old = p.buf;
        p.buf = buf;
        p.size = want;
        if (built)
        {
            *(DWORD*)(obj + 0x38) = (DWORD)buf;
            *(DWORD*)(obj + 0x3C) = want;
        }
        VirtualFree(old, 0, MEM_RELEASE);
        return want;
    }
    return 0;
}

// one string pool (vtable CUSTSTR_VT) to `size`: repointed if its static initialiser already ran
// (and it is still empty), else replaced at the initialiser through the shared mid hook
bool RedirectStringPool(const char* what, DWORD obj, DWORD oldBuf, DWORD oldSize, DWORD size)
{
    bool built = Read32(obj) == CUSTSTR_VT;
    if (built && (Read32(obj + 0x38) != oldBuf || Read32(obj + 0x3C) != oldSize))
    {
        Log("  %s: unexpected buffer %08X / size %u -- left alone", what, Read32(obj + 0x38), Read32(obj + 0x3C));
        return false;
    }
    if (built && (Read32(obj + 0x44) || Read32(obj + 0x54)))
    {
        Log("  %s: already in use (%u bytes) -- left at %u KB", what, Read32(obj + 0x44), oldSize / 1024);
        return false;
    }
    if (!built && !g_CustStrInitHook && !Matches(ADDR_STRPOOL_INIT_SET, BYTES_STRPOOL_INIT_SET, sizeof BYTES_STRPOOL_INIT_SET))
    {
        Log("  %s: unexpected bytes at 0x%08X -- vanilla", what, ADDR_STRPOOL_INIT_SET);
        return false;
    }
    BYTE* buf = (BYTE*)VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!buf || g_PoolRedirectN >= (int)COUNT(g_PoolRedirects))
    {
        Log("  %s: allocation of %u KB failed -- vanilla", what, size / 1024);
        return false;
    }
    if (built)
    {
        *(DWORD*)(obj + 0x38) = (DWORD)buf;
        *(DWORD*)(obj + 0x3C) = size;
        g_PoolRedirects[g_PoolRedirectN++] = {obj, buf, size};      // for StringPoolGrow
        Log("  %s: %u KB -> %u KB (repointed, initialiser already ran)", what, oldSize / 1024, size / 1024);
        return true;
    }
    g_PoolRedirects[g_PoolRedirectN++] = {obj, buf, size};
    if (!g_CustStrInitHook)
    {
        auto r = safetyhook::MidHook::create((void*)ADDR_STRPOOL_INIT_SET, CustStrInitMid);
        if (!r)
        {
            g_PoolRedirectN--;
            Log("  %s: hook failed (error %d) -- vanilla", what, (int)r.error().type);
            return false;
        }
        g_CustStrInitHook = std::move(*r);
    }
    Log("  %s: %u KB -> %u KB (at its initialiser, hook 0x%08X)", what, oldSize / 1024, size / 1024, ADDR_STRPOOL_INIT_SET);
    return true;
}

static bool NamesUsage(DWORD& used, DWORD& cap) { return Read32(CUSTSTR_OBJ) == CUSTSTR_VT && PoolUsage(CUSTSTR_OBJ, used, cap); }

static void InstallCustomizationNames()
{
    DWORD size = (DWORD)IniInt("Customization", "CustomizationNamesKB", 256) * 1024;
    AddUsage("customization names pool", NamesUsage, true);
    if (size <= CUSTSTR_OLD)
    {
        Log("  customization names pool: vanilla %u KB", CUSTSTR_OLD / 1024);
        return;
    }
    if (size > 0x1000000) size = 0x1000000;
    RedirectStringPool("customization names pool", CUSTSTR_OBJ, CUSTSTR_BUF, CUSTSTR_OLD, size);
    AddAutoStringPool<CUSTSTR_OBJ>("customization names", 0x1000000);
}

// ---- cloth sim registry ---------------------------------------------------------
static const DWORD SIM_N = 0x180;
static const DWORD ADDR_SIM_INSERT = 0x0073F980;     // thiscall(map, char* name, void** value) -> 1/0, RET 8
static const DWORD ADDR_SIM_FIND = 0x0073EF90;       // thiscall(map, char* key, u16 hash) -> u16 index / 0xFFFF, RET 8
static const DWORD ADDR_SIM_VALUE_LOAD = 0x00741315; // 8B 1C 95 <disp32 0x04954488>
static const BYTE BYTES_SIM_INSERT[] = {0x55, 0x8B, 0x6C, 0x24, 0x08, 0x56, 0x55, 0x8B, 0xF1};
static const BYTE BYTES_SIM_FIND[] = {0x0F, 0xB7, 0x44, 0x24, 0x08, 0x53, 0x55, 0x56};
static const BYTE BYTES_SIM_VALUE_LOAD[] = {0x8B, 0x1C, 0x95, 0x88, 0x44, 0x95, 0x04};

static DWORD g_SimCap;                 // 0 = registry not active
static char (*g_SimNames)[0x40];
static DWORD* g_SimValues;             // the lookup reads these through the patched load
static volatile LONG g_SimCount;
static std::mutex g_SimLock;
static std::unordered_map<std::string, WORD> g_SimIndex;   // lowercased name -> index
static SafetyHookInline g_SimInsertHook, g_SimFindHook;

// the registry reserves room for SIM_MAX and commits as it fills (2026-10-11: [Customization]
// ClothSims is the starting size; a full registry grows by SIM_STEP instead of refusing)
static const DWORD SIM_MAX = 0xFFF0, SIM_STEP = 1024;    // indices are u16, 0xFFFF = not found
static bool SimCommit(DWORD cap)
{
    return VirtualAlloc(g_SimNames, cap * 0x40, MEM_COMMIT, PAGE_READWRITE)
        && VirtualAlloc(g_SimValues, cap * 4, MEM_COMMIT, PAGE_READWRITE);
}

static std::string Lower(const char* s)
{
    std::string r(s);
    for (auto& c : r) c = (char)tolower((unsigned char)c);
    return r;
}

// replaces FUN_0073F980 (the original is never called)
static DWORD __fastcall SimInsertDetour(void* /*map*/, void*, const char* name, void** value)
{
    if (!name) return 0;
    DWORD data = value ? (DWORD)*value : 0;
    const char* why = nullptr;
    DWORD i;
    {
        std::lock_guard<std::mutex> lk(g_SimLock);
        std::string key = Lower(name);
        i = (DWORD)g_SimCount;
        if (g_SimIndex.count(key))
            why = "name already registered";       // vanilla: an existing name isn't replaced
        else if (i >= g_SimCap)
        {
            DWORD grown = g_SimCap + SIM_STEP > SIM_MAX ? SIM_MAX : g_SimCap + SIM_STEP;
            if (grown > g_SimCap && SimCommit(grown))
            {
                Log("cloth sims: registry grown %u -> %u", g_SimCap, grown);
                g_SimCap = grown;
            }
            else
                why = "REGISTRY FULL (65520 is the engine ceiling)";
        }
        if (!why)
        {
            strncpy(g_SimNames[i], name, 0x3F);    // vanilla keeps 0x40 chars of the name
            g_SimNames[i][0x3F] = 0;
            g_SimValues[i] = data;
            g_SimIndex[key] = (WORD)i;
            InterlockedIncrement(&g_SimCount);
        }
    }
    if (why)
        Log("cloth sim '%s' NOT registered: %s (%u/%u)", name, why, (DWORD)g_SimCount, g_SimCap);
    return why ? 0 : 1;
}

// replaces FUN_0073EF90: the stored name must equal the key (case-insensitive), as vanilla
static DWORD __fastcall SimFindDetour(void* /*map*/, void*, const char* key, DWORD /*hash*/)
{
    if (!key) return 0xFFFF;
    std::lock_guard<std::mutex> lk(g_SimLock);
    auto it = g_SimIndex.find(Lower(key));
    return it == g_SimIndex.end() ? 0xFFFF : it->second;
}

extern "C" __declspec(dllexport) int __cdecl SrttLimits_SimFind(const char* key)
{
    if (!g_SimCap || !key) return -1;
    std::lock_guard<std::mutex> lk(g_SimLock);
    auto it = g_SimIndex.find(Lower(key));
    return it == g_SimIndex.end() ? -1 : (int)it->second;
}
extern "C" __declspec(dllexport) DWORD __cdecl SrttLimits_SimData(int index)
{
    return g_SimCap && index >= 0 && index < (int)g_SimCount ? g_SimValues[index] : 0;
}
extern "C" __declspec(dllexport) DWORD __cdecl SrttLimits_SimCount() { return (DWORD)g_SimCount; }
extern "C" __declspec(dllexport) DWORD __cdecl SrttLimits_SimCapacity() { return g_SimCap; }

static bool SimUsage(DWORD& used, DWORD& cap) { used = (DWORD)g_SimCount; cap = g_SimCap; return used != 0; }

static void InstallSimRegistry()
{
    int cap = IniInt("Customization", "ClothSims", 4096);
    if (cap <= (int)SIM_N)
    {
        Log("  cloth sims: vanilla registry (384)");
        return;
    }
    if (cap > (int)SIM_MAX) cap = (int)SIM_MAX;
    if (!Matches(ADDR_SIM_INSERT, BYTES_SIM_INSERT, sizeof BYTES_SIM_INSERT)
        || !Matches(ADDR_SIM_FIND, BYTES_SIM_FIND, sizeof BYTES_SIM_FIND)
        || !Matches(ADDR_SIM_VALUE_LOAD, BYTES_SIM_VALUE_LOAD, sizeof BYTES_SIM_VALUE_LOAD))
    {
        Log("  cloth sims: unexpected bytes at a patch site -- vanilla registry kept");
        return;
    }
    g_SimNames = (char(*)[0x40])TableAlloc(SIM_MAX * 0x40, 0x40, false);
    g_SimValues = (DWORD*)TableAlloc(SIM_MAX * 4, 4, false);
    if (!g_SimNames || !g_SimValues || !SimCommit((DWORD)cap))
    {
        Log("  cloth sims: out of memory -- vanilla registry kept");
        return;
    }
    g_SimCap = (DWORD)cap;             // before the hooks go live: the insert detour checks it
    auto ins = safetyhook::InlineHook::create((void*)ADDR_SIM_INSERT, (void*)SimInsertDetour);
    auto fnd = safetyhook::InlineHook::create((void*)ADDR_SIM_FIND, (void*)SimFindDetour);
    if (!ins || !fnd)
    {
        g_SimCap = 0;
        Log("  cloth sims: hook failed -- vanilla registry kept");
        return;
    }
    g_SimInsertHook = std::move(*ins);
    g_SimFindHook = std::move(*fnd);
    Write32(ADDR_SIM_VALUE_LOAD + 3, (DWORD)g_SimValues);   // the lookup reads our values
    AddUsage("cloth sims", SimUsage);
    Log("  cloth sims: registry 384 -> %u", g_SimCap);
}

// ---- container registry (2026-10-14, [Customization] ContainerRegistry) --------------------------
// Every streamable container (stream_grid cells, customize_item, ui_images, characters, vehicles,
// weapons, vfx, missions...) is registered by name in ONE hash map @ 0x05ED8868: +0 vtable 0x0124D0E0,
// +4 u16 free head, +6 u16 bucket[9000], +0x4656 u16 next[N], +0x8CA8 u32 key[N], +0x11948 u32
// value[N] (N = 9000; vanilla ~6.7k declared, 7.1k in-world with mods). Moved to our own map with the
// 9000 buckets kept (every "push 0x2328" = key % 9000 and the bucket loops stay) and N entries:
// next stays at +0x4656, keys at KX = align4(0x4656 + 2N), values at VX = KX + 4N. 48 sites: 7 key and
// 9 value displacements (find / insert / remove FUN_006CE180 / FUN_00DB3E00 / FUN_00DB60D0 ..., the
// stream load FUN_00DB4290 incl. its 0x8CA0 size) and 30 absolute operands (map base, buckets, keys,
// values; FUN_007B5910, FUN_00856A60, FUN_00DB7770 ...). The static constructor (0x01017520 ->
// FUN_00DB38F0) / destructor keep building the old map -- not patched (CEG; a patched constructor
// would also overrun the old map): ours is built here. Entry links are u16 (0xFFFF = none) -> max 65534.
static const DWORD CONT_MAP = 0x05ED8868, CONT_BUCKETS = 0x2328, CONT_OLD = 0x2328, CONT_MAX = 0xFFF0;
static const DWORD CONT_VTABLE = 0x0124D0E0, CONT_NEXT = 0x4656, CONT_OLD_KX = 0x8CA8, CONT_OLD_VX = 0x11948;
static const DWORD PRELOAD_POOL = 0x0489F84C;
enum ContKind { C_REL_KEYS, C_REL_VALUES, C_REL_VALUES_SIZE, C_ABS_BASE, C_ABS_BUCKETS, C_ABS_KEYS, C_ABS_VALUES };
struct ContSite { DWORD at, old; ContKind kind; };
static const ContSite CONT_SITES[] = {
    {0x006CE00E, 0x00008CA8, C_REL_KEYS}, {0x006CE1AA, 0x00008CA8, C_REL_KEYS}, {0x006CF072, 0x00008CA8, C_REL_KEYS},
    {0x006CF0A0, 0x00008CA8, C_REL_KEYS}, {0x006CFEF7, 0x00008CA8, C_REL_KEYS}, {0x00DB3E70, 0x00008CA8, C_REL_KEYS},
    {0x00DB611E, 0x00008CA8, C_REL_KEYS},
    {0x006CF00D, 0x00011948, C_REL_VALUES}, {0x006CFECA, 0x00011948, C_REL_VALUES}, {0x006CFEEA, 0x00011948, C_REL_VALUES},
    {0x006CFF45, 0x00011948, C_REL_VALUES}, {0x00DB4348, 0x00011948, C_REL_VALUES}, {0x00DB7470, 0x00011948, C_REL_VALUES},
    {0x00DB429A, 0x00011948, C_REL_VALUES}, {0x00DB42A8, 0x00011948, C_REL_VALUES}, {0x00DB42E3, 0x00011948, C_REL_VALUES},
    {0x00DB42DD, 0x00008CA0, C_REL_VALUES_SIZE}, {0x00DB42F3, 0x00008CA0, C_REL_VALUES_SIZE},
    {0x006D0895, 0x05ED8868, C_ABS_BASE}, {0x006D08A6, 0x05ED8868, C_ABS_BASE}, {0x007B593F, 0x05ED8868, C_ABS_BASE},
    {0x007B5AB1, 0x05ED8868, C_ABS_BASE}, {0x007B5AD6, 0x05ED8868, C_ABS_BASE}, {0x00856B58, 0x05ED8868, C_ABS_BASE},
    {0x00856C1E, 0x05ED8868, C_ABS_BASE}, {0x00856C43, 0x05ED8868, C_ABS_BASE}, {0x00DB4397, 0x05ED8868, C_ABS_BASE},
    {0x00DB43C9, 0x05ED8868, C_ABS_BASE}, {0x00DB778C, 0x05ED8868, C_ABS_BASE}, {0x00DB77D9, 0x05ED8868, C_ABS_BASE},
    {0x00DB7A84, 0x05ED8868, C_ABS_BASE}, {0x00DB821B, 0x05ED8868, C_ABS_BASE}, {0x00DB8234, 0x05ED8868, C_ABS_BASE},
    {0x00DB826E, 0x05ED8868, C_ABS_BASE}, {0x00DB854D, 0x05ED8868, C_ABS_BASE},
    {0x00856B1C, 0x05ED886E, C_ABS_BUCKETS}, {0x00856B39, 0x05ED886E, C_ABS_BUCKETS},
    {0x007B5AA6, 0x05EE1510, C_ABS_KEYS}, {0x00856B40, 0x05EE1510, C_ABS_KEYS}, {0x00856C13, 0x05EE1510, C_ABS_KEYS},
    {0x007B5A99, 0x05EEA1B0, C_ABS_VALUES}, {0x007B5AF6, 0x05EEA1B0, C_ABS_VALUES}, {0x00856B78, 0x05EEA1B0, C_ABS_VALUES},
    {0x00856C06, 0x05EEA1B0, C_ABS_VALUES}, {0x00856C63, 0x05EEA1B0, C_ABS_VALUES}, {0x00DB77A8, 0x05EEA1B0, C_ABS_VALUES},
    {0x00DB77F6, 0x05EEA1B0, C_ABS_VALUES}, {0x00DB8569, 0x05EEA1B0, C_ABS_VALUES},
};
static DWORD g_ContMap = CONT_MAP, g_ContN = CONT_OLD;

static bool ContainerMapUsage(DWORD& used, DWORD& cap)
{
    const WORD* next = (const WORD*)(g_ContMap + CONT_NEXT);
    WORD i = *(const WORD*)(g_ContMap + 4);
    DWORD free = 0;
    while (i != 0xFFFF && i < g_ContN && free <= g_ContN)
    {
        free++;
        i = next[i];
    }
    cap = g_ContN;
    used = free > g_ContN ? 0 : g_ContN - free;   // free list loops = map not constructed yet
    return used != 0;
}

static void LayoutContainers(DWORD b, DWORD n)
{
    BYTE* m = (BYTE*)b;
    DWORD kx = (CONT_NEXT + 2 * n + 3) & ~3u, vx = kx + 4 * n;
    memset(m, 0, vx + 4 * n);
    // = the constructor FUN_00DB38F0 for n entries: empty buckets, free list 0 -> 1 -> ... -> n-1
    *(DWORD*)m = CONT_VTABLE;
    *(WORD*)(m + 4) = 0;
    memset(m + 6, 0xFF, CONT_BUCKETS * 2);
    WORD* next = (WORD*)(m + CONT_NEXT);
    for (DWORD i = 0; i < n; i++) next[i] = (WORD)(i + 1 < n ? i + 1 : 0xFFFF);
    for (const ContSite& s : CONT_SITES)
    {
        DWORD v = 0;
        switch (s.kind)
        {
        case C_REL_KEYS:        v = kx; break;
        case C_REL_VALUES:      v = vx; break;
        case C_REL_VALUES_SIZE: v = 4 * n; break;
        case C_ABS_BASE:        v = b; break;
        case C_ABS_BUCKETS:     v = b + 6; break;
        case C_ABS_KEYS:        v = b + kx; break;
        case C_ABS_VALUES:      v = b + vx; break;
        }
        Write32(s.at, v);
    }
    g_ContMap = b;
    g_ContN = n;
}

// [Auto] "containers": the map starts at the engine maximum (2026-12-22), so there is nothing to grow. Still
// registered, so that the loader's count is checked against it.
static DWORD ContainerCap() { return g_ContN; }
static DWORD ContainerGrow(DWORD) { return g_ContN; }

static void InstallContainerRegistry()
{
    DWORD n = (DWORD)IniInt("Customization", "ContainerRegistry", CONT_MAX);
    if (n <= CONT_OLD) { Log("  container registry: vanilla %u", CONT_OLD); return; }
    n = CONT_MAX;                   // every raised value (older inis: 16384): the full map is only 664 KB
    for (const ContSite& s : CONT_SITES)
        if (Read32(s.at) != s.old)
        {
            Log("  container registry: 0x%08X = 0x%08X, expected 0x%08X -- NOT moved", s.at, Read32(s.at), s.old);
            return;
        }
    DWORD kx = (CONT_NEXT + 2 * n + 3) & ~3u, vx = kx + 4 * n;
    BYTE* m = (BYTE*)VirtualAlloc(nullptr, vx + 4 * n, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!m) { Log("  container registry: allocation failed -- NOT moved"); return; }
    LayoutContainers((DWORD)m, n);
    AddAuto("containers", ContainerGrow, ContainerCap, CONT_MAX);
    Log("  container registry: %u -> %u entries at %p (%u KB; 9000 buckets kept, keys +0x%X, values +0x%X; %u sites)",
        CONT_OLD, n, m, (vx + 4 * n) / 1024, kx, vx, (unsigned)COUNT(CONT_SITES));
}
static bool PreloadPoolUsage(DWORD& used, DWORD& cap) { return PoolUsage(PRELOAD_POOL, used, cap); }

// ---- customization compositing layers + normals (2026-10-12) ----------------------------
// FUN_009FBCC0 parses customization_normals.xtbl into 8 x 0x20 records at 0x05A5B780 (count
// 0x05A946D8, "cmp eax, 8" imm8 at 0x009FBD35 -- the 9th entry jumps PAST the compositing load) and
// then customization_compositing.xtbl into 600 (0x258) x 0x44 records at 0x05A5B880 (count
// 0x05A946D4, "cmp ecx, 0x258" at 0x009FC129, the rest silently dropped). Vanilla 8/8 and 374.
// Both tables are moved to buffers sized for the engine-safe maximum (normals 127: imm8 compare;
// compositing 4096) so [Auto] only rewrites the caps: 3 normals + 66 compositing operands (all
// base + field; readers loop the 32-bit counts). The names / strings of both go to the string pool
// 0x05A94760 (40 KB at 0x05A657E0, static initialiser 0x0100AC20) -> [Customization] CompositingNamesKB.
// No operand lies in a CEG-hashed window (ceg_audit/windows.txt, checked 2026-10-12).
static const Op NORMAL_OPS[] = { {0x009F8959, 0x05A5B780}, {0x009F8987, 0x05A5B780}, {0x009FBD4C, 0x05A5B780} };
static const Op COMP_OPS[] = {
    {0x0082FACC, 0x05A5B8A4}, {0x0082FAEE, 0x05A5B888}, {0x0082FDED, 0x05A5B8A4}, {0x0082FE20, 0x05A5B888},
    {0x00832226, 0x05A5B880}, {0x008322E4, 0x05A5B8A4}, {0x00833A42, 0x05A5B8C0}, {0x00833AB2, 0x05A5B880},
    {0x008341A2, 0x05A5B8C0}, {0x00834211, 0x05A5B8C0}, {0x008342A1, 0x05A5B8A4}, {0x00834324, 0x05A5B8A4},
    {0x0083437A, 0x05A5B8B8}, {0x008345B2, 0x05A5B8A4}, {0x00834873, 0x05A5B880}, {0x008349DF, 0x05A5B8A4},
    {0x00834A52, 0x05A5B8A4}, {0x00834B4C, 0x05A5B8B8}, {0x00834BEF, 0x05A5B8C0}, {0x00835F33, 0x05A5B8A4},
    {0x009F8AAC, 0x05A5B8A1}, {0x009F8AB4, 0x05A5B880}, {0x009F8B01, 0x05A5B8A1}, {0x009F8B09, 0x05A5B880},
    {0x009F8B6E, 0x05A5B8A1}, {0x009F8B76, 0x05A5B880}, {0x009F8BA0, 0x05A5B880}, {0x009F8D48, 0x05A5B89C},
    {0x009F8E0A, 0x05A5B8A1}, {0x009F8F50, 0x05A5B880}, {0x009F8FFF, 0x05A5B8A0}, {0x009F9032, 0x05A5B8A0},
    {0x009F932F, 0x05A5B884}, {0x009F9362, 0x05A5B8C0}, {0x009F936A, 0x05A5B880}, {0x009F93CB, 0x05A5B8A4},
    {0x009F9A12, 0x05A5B8C0}, {0x009F9E63, 0x05A5B880}, {0x009F9E9A, 0x05A5B880}, {0x009F9F08, 0x05A5B880},
    {0x009FA10D, 0x05A5B8A0}, {0x009FA114, 0x05A5B880}, {0x009FA47E, 0x05A5B8A0}, {0x009FA485, 0x05A5B880},
    {0x009FA4E0, 0x05A5B8A0}, {0x009FA4E7, 0x05A5B880}, {0x009FA91C, 0x05A5B8A0}, {0x009FAA31, 0x05A5B8A4},
    {0x009FAA39, 0x05A5B880}, {0x009FAA8C, 0x05A5B8A4}, {0x009FAA94, 0x05A5B880}, {0x009FABAC, 0x05A5B880},
    {0x009FAC10, 0x05A5B8A4}, {0x009FAC17, 0x05A5B880}, {0x009FAD98, 0x05A5B884}, {0x009FAF4F, 0x05A5B884},
    {0x009FAF8E, 0x05A5B8C0}, {0x009FB8E3, 0x05A5B884}, {0x009FB917, 0x05A5B884}, {0x009FB950, 0x05A5B884},
    {0x009FC147, 0x05A5B880}, {0x009FDCCD, 0x05A5B880}, {0x009FDD8F, 0x05A5B8C0}, {0x009FDE4D, 0x05A5B8C0},
    {0x00BDC558, 0x05A5B880}, {0x00BDDB9E, 0x05A5B880},
};
static const DWORD NORMAL_OLD_BASE = 0x05A5B780, NORMAL_SIZE = 0x20, NORMAL_OLD = 8, NORMAL_MAX = 127;
static const DWORD COMP_OLD_BASE = 0x05A5B880, COMP_SIZE = 0x44, COMP_OLD = 0x258, COMP_MAX = 4096;
static const DWORD NORMAL_COUNT = 0x05A946D8, COMP_COUNT = 0x05A946D4;
static const DWORD NORMAL_CAP_AT = 0x009FBD35, COMP_CAP_AT = 0x009FC129;
static const BYTE BYTES_NORMAL_CAP[] = {0x83, 0xF8, 0x08};                 // cmp eax, 8
static const BYTE BYTES_COMP_CAP[] = {0x81, 0xF9, 0x58, 0x02, 0x00, 0x00};  // cmp ecx, 0x258
static const DWORD COMPSTR_OBJ = 0x05A94760, COMPSTR_BUF = 0x05A657E0, COMPSTR_OLD = 0xA000;
static DWORD g_Normals, g_Layers;      // 0 = not moved

static bool NormalUsage(DWORD& used, DWORD& cap) { used = Read32(NORMAL_COUNT); cap = g_Normals ? g_Normals : NORMAL_OLD; return used != 0; }
static bool LayerUsage(DWORD& used, DWORD& cap) { used = Read32(COMP_COUNT); cap = g_Layers ? g_Layers : COMP_OLD; return used != 0; }
static bool CompNamesUsage(DWORD& used, DWORD& cap) { return Read32(COMPSTR_OBJ) == CUSTSTR_VT && PoolUsage(COMPSTR_OBJ, used, cap); }

// [Auto]: only the caps change (the buffers hold the maximum); before the tables are parsed
static DWORD NormalCap() { return g_Normals; }
static DWORD LayerCap() { return g_Layers; }
static DWORD NormalGrow(DWORD want)
{
    if (want <= g_Normals || Read32(NORMAL_COUNT) || Read32(COMP_COUNT)) return g_Normals;
    g_Normals = want > NORMAL_MAX ? NORMAL_MAX : want;
    Write8(NORMAL_CAP_AT + 2, (BYTE)g_Normals);
    return g_Normals;
}
static DWORD LayerGrow(DWORD want)
{
    if (want <= g_Layers || Read32(COMP_COUNT)) return g_Layers;
    g_Layers = want > COMP_MAX ? COMP_MAX : want;
    Write32(COMP_CAP_AT + 2, g_Layers);
    return g_Layers;
}

static void InstallCompositing()
{
    DWORD normals = (DWORD)IniInt("Customization", "Normals", 16);
    DWORD layers = (DWORD)IniInt("Customization", "CompositingLayers", 1200);
    DWORD names = (DWORD)IniInt("Customization", "CompositingNamesKB", 128) * 1024;
    if (normals < NORMAL_OLD) normals = NORMAL_OLD;
    if (normals > NORMAL_MAX) normals = NORMAL_MAX;
    if (layers < COMP_OLD) layers = COMP_OLD;
    if (layers > COMP_MAX) layers = COMP_MAX;
    if (names > 0x1000000) names = 0x1000000;
    AddUsage("customization normals", NormalUsage);
    AddUsage("compositing layers", LayerUsage);
    AddUsage("compositing names pool", CompNamesUsage, true);
    if (names > COMPSTR_OLD)
    {
        RedirectStringPool("compositing names pool", COMPSTR_OBJ, COMPSTR_BUF, COMPSTR_OLD, names);
        AddAutoStringPool<COMPSTR_OBJ>("compositing names", 0x1000000);
    }

    if (!CheckOps("customization normals", NORMAL_OPS, COUNT(NORMAL_OPS)) || !CheckOps("compositing layers", COMP_OPS, COUNT(COMP_OPS)))
        return;
    if (!Matches(NORMAL_CAP_AT, BYTES_NORMAL_CAP, sizeof BYTES_NORMAL_CAP) || !Matches(COMP_CAP_AT, BYTES_COMP_CAP, sizeof BYTES_COMP_CAP))
    {
        Log("  compositing: unexpected caps at 0x%08X / 0x%08X -- tables NOT moved", NORMAL_CAP_AT, COMP_CAP_AT);
        return;
    }
    if (Read32(NORMAL_COUNT) || Read32(COMP_COUNT))
    {
        Log("  compositing: tables already parsed -- NOT moved");
        return;
    }
    BYTE* nt = TableAlloc(NORMAL_MAX * NORMAL_SIZE, NORMAL_SIZE);
    BYTE* ct = TableAlloc(COMP_MAX * COMP_SIZE, COMP_SIZE);
    if (!nt || !ct)
    {
        if (nt) TableFree(nt);
        if (ct) TableFree(ct);
        Log("  compositing: could not allocate the tables -- NOT moved");
        return;
    }
    MoveOps(NORMAL_OPS, COUNT(NORMAL_OPS), NORMAL_OLD_BASE, (DWORD)nt);
    MoveOps(COMP_OPS, COUNT(COMP_OPS), COMP_OLD_BASE, (DWORD)ct);
    g_Normals = normals;
    g_Layers = layers;
    Write8(NORMAL_CAP_AT + 2, (BYTE)normals);
    Write32(COMP_CAP_AT + 2, layers);
    AddAuto("customization normals", NormalGrow, NormalCap, NORMAL_MAX);
    AddAuto("compositing layers", LayerGrow, LayerCap, COMP_MAX);
    Log("  compositing: normals %u -> %u at 0x%08X, layers %u -> %u at 0x%08X (%u + %u operands, caps 0x%08X / 0x%08X)",
        NORMAL_OLD, normals, (DWORD)nt, COMP_OLD, layers, (DWORD)ct, (unsigned)COUNT(NORMAL_OPS), (unsigned)COUNT(COMP_OPS),
        NORMAL_CAP_AT, COMP_CAP_AT);
}

// ---- obscured VIDs pool (2026-10-12) -------------------------------------------------------
// FUN_009FC810 parses every customization item's <Obscured_VIDs> (one byte per <Obscured_VID>, per wear
// option, count = s16 at record +0x3C, list at +0x48) out of ONE shared static pool of 10000 (0x2710)
// bytes at 0x05A7ADC0, next free 0x05A946D0 (lea 0x009FC867 / 0x009FC8A4, caps "cmp ecx, 0x2710"
// 0x009FC857 / "cmp eax, 0x2710" 0x009FC891, one per branch). A full pool gives the item a NULL list
// but keeps its count -> the fill loop writes through NULL = crash while the items load. Vanilla 3182
// + DLC 427 + mods. Moved to a buffer reserved for VID_MAX ([Customization] ObscuredVIDs); [Auto]
// "obscured VIDs" only rewrites the caps, before the items load. DLC unload resets the next-free value
// (FUN_009FC490..), unaffected. The obscured SLOT pool (1500 -> 4096) is moved by slots.cpp.
static const DWORD VID_OLD_BASE = 0x05A7ADC0, VID_OLD = 0x2710, VID_MAX = 0x100000, VID_NEXT = 0x05A946D0;
static const Op VID_OPS[] = { {0x009FC869, 0x05A7ADC0}, {0x009FC8A6, 0x05A7ADC0} };
static const DWORD VID_CAPS[] = { 0x009FC859, 0x009FC892 };     // imm32 of the two "cmp reg, 0x2710"
static const BYTE BYTES_VID_CAP1[] = {0x81, 0xF9, 0x10, 0x27, 0x00, 0x00};
static const BYTE BYTES_VID_CAP2[] = {0x3D, 0x10, 0x27, 0x00, 0x00};
static DWORD g_Vids;                   // 0 = not moved

static bool VidUsage(DWORD& used, DWORD& cap) { used = Read32(VID_NEXT); cap = g_Vids ? g_Vids : VID_OLD; return used != 0; }
static DWORD VidCap() { return g_Vids; }
static DWORD VidGrow(DWORD want)
{
    if (want <= g_Vids || Read32(VID_NEXT)) return g_Vids;
    g_Vids = want > VID_MAX ? VID_MAX : want;
    for (DWORD a : VID_CAPS) Write32(a, g_Vids);
    return g_Vids;
}

static void InstallObscuredVids()
{
    DWORD n = (DWORD)IniInt("Customization", "ObscuredVIDs", 32768);
    if (n > VID_MAX) n = VID_MAX;
    AddUsage("obscured VIDs", VidUsage);
    if (n <= VID_OLD)
    {
        Log("  obscured VIDs: vanilla %u", VID_OLD);
        return;
    }
    if (!CheckOps("obscured VIDs", VID_OPS, COUNT(VID_OPS))) return;
    if (!Matches(VID_CAPS[0] - 2, BYTES_VID_CAP1, sizeof BYTES_VID_CAP1) || !Matches(VID_CAPS[1] - 1, BYTES_VID_CAP2, sizeof BYTES_VID_CAP2))
    {
        Log("  obscured VIDs: unexpected caps at 0x%08X / 0x%08X -- NOT moved", VID_CAPS[0], VID_CAPS[1]);
        return;
    }
    if (Read32(VID_NEXT))
    {
        Log("  obscured VIDs: pool already in use -- NOT moved");
        return;
    }
    BYTE* buf = TableAlloc(VID_MAX, 1, false);
    if (!buf || !VirtualAlloc(buf, VID_MAX, MEM_COMMIT, PAGE_READWRITE))
    {
        Log("  obscured VIDs: could not allocate %u KB -- NOT moved", VID_MAX / 1024);
        return;
    }
    MoveOps(VID_OPS, COUNT(VID_OPS), VID_OLD_BASE, (DWORD)buf);
    g_Vids = n;
    for (DWORD a : VID_CAPS) Write32(a, n);
    AddAuto("obscured VIDs", VidGrow, VidCap, VID_MAX);
    Log("  obscured VIDs: %u -> %u at 0x%08X (2 operands, caps 0x%08X / 0x%08X)", VID_OLD, n, (DWORD)buf, VID_CAPS[0], VID_CAPS[1]);
}

// ---- clothing records --------------------------------------------------------------------
// Pool 0x0489D398 "cust data": the base clothing and outfit tables, and per world the stores, hair and gang lists. 0x60000
// bytes from FUN_005D3440 (malloc: push 0x005D3958, size stored at 0x005D3993).
static const DWORD CUSTDATA_POOL = 0x0489D398, CUSTDATA_PUSH = 0x005D3958, CUSTDATA_STORE = 0x005D3993;
static const DWORD CUSTDATA_OLD = 0x60000, CUSTDATA_NEW = 0x200000;
static bool CustDataUsage(DWORD& used, DWORD& cap) { return PoolUsage(CUSTDATA_POOL, used, cap); }
static void InstallCustData()
{
    static const BYTE PUSH[] = {0x68, 0x00, 0x00, 0x06, 0x00}, STORE[] = {0xC7, 0x05, 0xD4, 0xD3, 0x89, 0x04, 0x00, 0x00, 0x06, 0x00};
    AddUsage("clothing records memory", CustDataUsage, true);
    if (!Matches(CUSTDATA_PUSH, PUSH, sizeof PUSH) || !Matches(CUSTDATA_STORE, STORE, sizeof STORE))
    {
        Log("  clothing records: unexpected code at 0x%08X / 0x%08X -- NOT raised", CUSTDATA_PUSH, CUSTDATA_STORE);
        return;
    }
    Write32(CUSTDATA_PUSH + 1, CUSTDATA_NEW);
    Write32(CUSTDATA_STORE + 6, CUSTDATA_NEW);
    Log("  clothing records memory: %u -> %u KB", CUSTDATA_OLD / 1024, CUSTDATA_NEW / 1024);
}

void InstallCustomization()
{
    InstallCustData();
    AddUsage("containers (registry)", ContainerMapUsage);
    InstallContainerRegistry();
    AddUsage("preload pool", PreloadPoolUsage, true);
    InstallContainerPool();
    InstallPreloadPool();
    InstallCustomizationNames();
    InstallSimRegistry();
    InstallCompositing();
    InstallObscuredVids();
}
