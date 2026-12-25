// animprops.cpp -- animation properties table ([Anim] Animations, 2026-10-15)
//
// Every animation takes two records, both made by FUN_0049A110 (one per <Anim_file> of anim_files.xtbl) and by the
// anim set loader FUN_0049A3A0 (animations the sets name but anim_files doesn't list):
//
// 1. "animation properties" -- RAISED here: 0x44 bytes, static 6500 (0x1964) at 0x0627F948, count 0x06538358, caps
//    "cmp eax, 0x1964 / jge" at 0x0049A17E / 0x0049A5F3 (full = the animation silently gets no properties: no
//    triggers / flags / preload info). Name lookup: uint_hash_table<animation_properties*, 6500> at 0x066A8800
//    {+0 vtable 0x012A5774 (static init 0x00FEE7A0; atexit 0x01019940 sets the base 0x012A578C), +4 free head, +8
//    buckets[N], next[N], keys[N], values[N]} (..0x066C1E48); its methods (reset FUN_004A3F40, insert FUN_004A3FC0 /
//    FUN_004A4080, find FUN_004A40E0 with a virtual compare, stream load FUN_004A3F90 / FUN_004A4000; only this object
//    uses them) have N built into this-relative offsets (0x6598 next, 0xCB28 keys, 0x130B8 values, 0x6590 / 0xCB24
//    sizes) and every lookup pushes the bucket count 0x1964 for FUN_00DAF4A0 (mixer + signed idiv; the mixer's last
//    xor clears the sign bit, so buckets are never negative). 148 sites (animprops_sites.h: 50
//    record + 68 hash operands, 30 size constants; the static init / atexit vtable writes are left alone -- CEG).
// 2. anim FILE records -- NOT raised, and they must not be: 0x24 bytes, 7500 (0x1D4C) at 0x0647E440, count
//    0x06315C78, name hash 15000 open-addressed slots at 0x06460F80, 8-byte trigger list pool 7500 at 0x0646F9E0
//    (count 0x06315C74; raised separately below). 7500 is also an ID-SPACE BOUNDARY: FUN_0049B390 (anim set entry search) treats ids < 0x1D4C as
//    anim file indexes (entry +8) and ids from 0x1D4C up to [0x06538390] (= [0x067B6E1C], set by FUN_004B8A10) as a
//    second kind (entry +0xC), 0x2711 = special; 0x0049E485 / the FUN_00569860 loop use the same bound. Moving the
//    file records to 8192 (10-15, animfiles_sites.h, 112 sites) made ids 7500..8191 count as files: run-to-stop and
//    other set animations stopped matching (e.g. running on after a sprint). So files stay
//    at 7500, and properties beyond 7500 would be useless (every animation needs a file record): AP_MAX = 7500.
//
// Vanilla anim_files.xtbl holds 5968 animations; with mods 5993 (10-15): properties 6164 (95% of 6500), files 6216.
// The table moves to buffers allocated for AP_MAX; [Anim] Animations = N (6501..7500); [Auto] "animations" (loader:
// <Anim_file> count) rewrites the sites while no record exists yet. The resets run again at anim init (both reset the
// new table); it is also done here. None of the sites lies in a CEG-hashed window (ceg_audit\windows.txt, 2026-10-15).

#include "common.h"
#include "animprops_sites.h"

static const DWORD AP_REC = 0x0627F948, AP_SIZE = 0x44, AP_OLD = 0x1964, AP_MAX = 0x8000;   // allocation
static DWORD g_ApCeil = 7500;   // properties ceiling: 7500, or the extended file total (animext.cpp)
bool InstallAnimExt(DWORD& totalFiles);
static const DWORD AP_HASH = 0x066A8800, AP_COUNT = 0x06538358, AP_VTABLE = 0x012A5774;
static const DWORD FN_AP_RESET = 0x004A3F40;
static const DWORD AF_OLD = 7500, AF_COUNT = 0x06315C78, AF_POOL8_COUNT = 0x06315C74;
static BYTE* g_ApRec;
static BYTE* g_ApHash;
static DWORD g_ApN;          // 0 = not moved

static DWORD SiteValue(const AnimPropSite& s, DWORD n)
{
    switch (s.kind)
    {
    case K_REC: return (DWORD)g_ApRec + (s.old - AP_REC);
    case K_HASH:
    {
        DWORD off = s.old - AP_HASH;
        if (off < 8) return (DWORD)g_ApHash + off;
        DWORD k = (off - 8) / (4 * AP_OLD), rem = (off - 8) % (4 * AP_OLD);
        return (DWORD)g_ApHash + 8 + k * 4 * n + (rem ? 4 * (n - 1) : 0);
    }
    case K_N: return n;
    case K_4N: return 4 * n;
    case K_8_4N: return 8 + 4 * n;
    case K_4_8N: return 4 + 8 * n;
    case K_8_8N: return 8 + 8 * n;
    case K_8_12N: return 8 + 12 * n;
    }
    return s.old;
}

// every site for n, then the game's own reset of the (empty) table
static void ApApply(DWORD n)
{
    for (const AnimPropSite& s : ANIMPROP_SITES) Write32(s.at, SiteValue(s, n));
    g_ApN = n;
    *(DWORD*)g_ApHash = AP_VTABLE;
    ((void(__cdecl*)())FN_AP_RESET)();
}

static bool ApUsage(DWORD& used, DWORD& cap) { used = Read32(AP_COUNT); cap = g_ApN ? g_ApN : AP_OLD; return used != 0; }
static bool AfUsage(DWORD& used, DWORD& cap) { used = Read32(AF_COUNT); cap = AF_OLD; return used != 0; }
static DWORD g_TlCap;        // trigger list pool capacity, 0 = not moved
static bool AfPoolUsage(DWORD& used, DWORD& cap) { used = Read32(AF_POOL8_COUNT); cap = g_TlCap ? g_TlCap : AF_OLD; return used != 0; }
static DWORD ApCap() { return g_ApN; }
static DWORD ApGrow(DWORD want)
{
    if (want <= g_ApN || Read32(AP_COUNT)) return g_ApN;
    ApApply(want > g_ApCeil ? g_ApCeil : want);
    return g_ApN;
}

// animext.cpp grew the extended file ids: every file needs a properties record
void AnimPropsFilesGrown(DWORD files)
{
    if (files > g_ApCeil) g_ApCeil = files > AP_MAX ? AP_MAX : files;
    if (g_ApRec && g_ApN < g_ApCeil && !Read32(AP_COUNT)) ApApply(g_ApCeil);
}

// ---- trigger list pool ([Anim] TriggerLists, 2026-10-15) -----------------------------------------------------------
// Every <Trigger> of anim_files.xtbl (named event at a frame: foot plants, eject brass, dest correction...) is one
// 8-byte entry {trigger name index, time} in a pool of 7500 at 0x0646F9E0 (count 0x06315C74, reset by FUN_004A8110);
// FUN_004B6B10 appends (cap "cmp ebx, 0x1D4C" at 0x004B6B17, entry "lea ecx, [ebx*8 + pool]" at 0x004B6B67) and the
// anim file record keeps {+0x14 count, +0x18 pointer} -- entries are only reached through that pointer, the index is
// no id (unlike the file records' 7500). Full = the trigger is silently dropped. 7232 used with mods (10-15).
// Two operands, CEG-clear; [Auto] "animation triggers" (loader: <Trigger> count) grows it while the pool is empty.
static const DWORD TL_CAP = 0x004B6B19, TL_BASE = 0x004B6B6A, TL_POOL = 0x0646F9E0, TL_MAX = 65536;
static BYTE* g_TlPool;
static DWORD TlCap() { return g_TlCap; }
static DWORD TlGrow(DWORD want)
{
    if (want <= g_TlCap || Read32(AF_POOL8_COUNT)) return g_TlCap;
    g_TlCap = want > TL_MAX ? TL_MAX : want;
    Write32(TL_CAP, g_TlCap);
    return g_TlCap;
}
static void InstallTriggerLists()
{
    DWORD n = (DWORD)IniInt("Anim", "TriggerLists", 16384);
    if (n > TL_MAX) n = TL_MAX;
    if (n <= AF_OLD)
    {
        Log("  animation triggers: vanilla %u", AF_OLD);
        return;
    }
    if (Read32(TL_CAP) != AF_OLD || Read32(TL_BASE) != TL_POOL)
    {
        Log("  animation triggers: unexpected code at 0x%08X / 0x%08X -- left at %u", TL_CAP, TL_BASE, AF_OLD);
        return;
    }
    if (Read32(AF_POOL8_COUNT))
    {
        Log("  animation triggers: already in use (%u) -- left at %u", Read32(AF_POOL8_COUNT), AF_OLD);
        return;
    }
    g_TlPool = TableAlloc(TL_MAX * 8, 8);
    if (!g_TlPool)
    {
        Log("  animation triggers: could not allocate the pool -- left at %u", AF_OLD);
        return;
    }
    Write32(TL_BASE, (DWORD)g_TlPool);
    Write32(TL_CAP, n);
    g_TlCap = n;
    AddAuto("animation triggers", TlGrow, TlCap, TL_MAX);
    Log("  animation triggers: %u -> %u (pool at 0x%08X)", AF_OLD, n, (DWORD)g_TlPool);
}

// ---- "anim table" heap ([Anim] AnimTableHeapKB) ---------------------------------------
// FUN_005D3440 (memory setup) gives the "anim table" mempool (object 0x0489D2A8, name 0x01127690) a fixed 0xC0000 =
// 768 KB block: "push 0xC0000" (0x005D3C66, CRT aligned alloc FUN_005D3E00) + stored size "mov [0x0489D2E4], 0xC0000"
// (0x005D3CA4). Every anim table (anim_files / anim_groups / plym / plyf ... xtbl) is parsed in it (FUN_00DB0B90 with
// heap [0x06538374]); a table that doesn't fit fails to parse and the anim system comes up EMPTY: every character
// A-poses, mod anims "without an anim_files entry" (10-18: merged anim_files.xtbl 2,613,321 B / 6043 files still
// loaded, 2,663,523 B / 6162 didn't). Both imm32s follow the ini (vanilla 768, max 65536 KB). CEG-clear (no window
// within 8 KB).
// Usage: the pool object's +0x44 (used) / +0x3C (size). [Auto] "anim table heap" (bytes, loader: merged anim_files.xtbl
// size x 0.32 + 64 KB -- the 10-18 fit / fail sizes put the need at ~0.30 x the file) grows it while the pool block is
// not allocated yet (+0x38 = 0x0489D2E0 still 0).
static const DWORD ATH_PUSH = 0x005D3C67, ATH_SIZE = 0x005D3CAA, ATH_OLD = 0xC0000, ATH_MAX = 0x4000000;
static const DWORD ATH_POOL = 0x0489D2A8;
static bool AthUsage(DWORD& used, DWORD& cap) { return PoolUsage(ATH_POOL, used, cap); }
static DWORD AthCap() { return Read32(ATH_PUSH); }
static DWORD AthGrow(DWORD want)
{
    if (want <= AthCap() || Read32(ATH_POOL + 0x38)) return AthCap();
    DWORD v = want > ATH_MAX ? ATH_MAX : (want + 0xFFFF) & ~0xFFFFu;
    Write32(ATH_PUSH, v);
    Write32(ATH_SIZE, v);
    return v;
}
static void InstallAnimTableHeap()
{
    if (Read32(ATH_PUSH) != ATH_OLD || Read32(ATH_SIZE) != ATH_OLD || Read8(ATH_PUSH - 1) != 0x68)
    {
        Log("  anim table heap: unexpected code at 0x%08X / 0x%08X -- left at %u KB", ATH_PUSH, ATH_SIZE, ATH_OLD / 1024);
        return;
    }
    AddUsage("anim table heap", AthUsage, true);
    AddAuto("anim table heap", AthGrow, AthCap, ATH_MAX);
    DWORD v = (DWORD)IniInt("Anim", "AnimTableHeapKB", 4096) * 1024;
    if (v < ATH_OLD) v = ATH_OLD;
    if (v > ATH_MAX) v = ATH_MAX;
    v = (v + 0xFFFF) & ~0xFFFFu;
    if (v == ATH_OLD)
    {
        Log("  anim table heap: vanilla %u KB", ATH_OLD / 1024);
        return;
    }
    Write32(ATH_PUSH, v);
    Write32(ATH_SIZE, v);
    Log("  anim table heap: %u -> %u KB (every anim table xtbl is parsed in it)", ATH_OLD / 1024, v / 1024);
}

// ---- "xml startup pool" ([Anim] XmlStartupPoolKB, 2026-10-18) ------------------------------------------------------------
// The REAL cause of the 10-18 A-pose: the startup xtbl parse pool. FUN_005CFE40 creates it ("push 0x500000" = 5 MB at
// 0x005CFE47, imm 0x005CFE48 -> FUN_00A73020 -> FUN_00A72F30, object [0x0489AF90]) and FUN_005D2058 frees it again after
// startup. The parser's error text (live, 0x05F10050): 'anim_files.xtbl (line 5995): Mempool "xml startup pool cpu"
// not large enough - unable to allocate!' -- the merged anim_files.xtbl (2,663,523 B, 6162 files) needs ~2 x its size.
// A failed parse leaves the anim system empty (all A-pose). Temporary memory -> sized generously; [Auto] "xml startup
// pool" (loader: anim_files size x 2.5 + 1 MB) grows it while the pool doesn't exist yet. 1 imm32, CEG-clear.
static const DWORD XSP_PUSH = 0x005CFE48, XSP_OLD = 0x500000, XSP_MAX = 0x10000000, XSP_OBJ = 0x0489AF90;
static DWORD XspCap() { return Read32(XSP_PUSH); }
static DWORD XspGrow(DWORD want)
{
    if (want <= XspCap() || Read32(XSP_OBJ)) return XspCap();
    Write32(XSP_PUSH, want > XSP_MAX ? XSP_MAX : (want + 0xFFFF) & ~0xFFFFu);
    return XspCap();
}
static void InstallXmlStartupPool()
{
    if (Read32(XSP_PUSH) != XSP_OLD || Read8(XSP_PUSH - 1) != 0x68)
    {
        Log("  xml startup pool: unexpected code at 0x%08X -- left at %u KB", XSP_PUSH, XSP_OLD / 1024);
        return;
    }
    AddAuto("xml startup pool", XspGrow, XspCap, XSP_MAX);
    DWORD v = (DWORD)IniInt("Anim", "XmlStartupPoolKB", 16384) * 1024;
    if (v < XSP_OLD) v = XSP_OLD;
    if (v > XSP_MAX) v = XSP_MAX;
    v = (v + 0xFFFF) & ~0xFFFFu;
    if (v == XSP_OLD)
    {
        Log("  xml startup pool: vanilla %u KB", XSP_OLD / 1024);
        return;
    }
    Write32(XSP_PUSH, v);
    Log("  xml startup pool: %u -> %u KB (startup xtbl parsing; freed after startup)", XSP_OLD / 1024, v / 1024);
}

// ---- anim sounds ([Anim] AnimSounds) ---------------------------------------------
// Every <Sound> of anim_files.xtbl is a 28-byte entry in a static table of 1600 at 0x06226E60 (..0x06231D60), with NO
// bound: the parse code (FUN_00499xxx) takes [0x06538328] + the anim record's count byte (+0x2A) as the index ("lea edi,
// [edi*4 + 0x6226E60]" at 0x00499BAD), stores the run start in the record (+0x3C, "lea esi, [esi*4 + 0x6226E60]" at
// 0x00499CD0) and advances [0x06538328]. Entry 1601 overwrote the "v_anim data pool" header at 0x06231D68 -> crash at
// world load (0x0049DBAB, with 1602 sounds). The game's 1581 + mods filled it to 1596-1600.
// Moved: address space reserved for AS_MAX entries, the first N committed (base never moves, [Auto] "animation sounds"
// -- loader: <Sound> count -- commits more while [0x06538328] is 0); an overflow past N now faults at the write
// instead of corrupting the next object. 2 base operands (CEG-clear; no other code refers to the table: entries are
// reached through the record's +0x3C pointer).
static const DWORD AS_OPS[] = {0x00499BB0, 0x00499CD3};
static const DWORD AS_OLD_BASE = 0x06226E60, AS_SIZE = 28, AS_OLD = 1600, AS_MAX = 65536, AS_COUNT = 0x06538328;
static BYTE* g_AsTable;
static DWORD g_AsCap;
static bool AsUsage(DWORD& used, DWORD& cap) { used = Read32(AS_COUNT); cap = g_AsCap ? g_AsCap : AS_OLD; return used != 0; }
static DWORD AsCap() { return g_AsCap; }
static bool AsCommit(DWORD n)
{
    return VirtualAlloc(g_AsTable, ((AS_SIZE * n) + 0xFFF) & ~0xFFFu, MEM_COMMIT, PAGE_READWRITE) != nullptr;
}
static DWORD AsGrow(DWORD want)
{
    if (want <= g_AsCap || Read32(AS_COUNT)) return g_AsCap;
    if (want > AS_MAX) want = AS_MAX;
    if (AsCommit(want)) g_AsCap = want;
    return g_AsCap;
}
static void InstallAnimSounds()
{
    AddUsage("animation sounds", AsUsage);
    DWORD n = (DWORD)IniInt("Anim", "AnimSounds", 8192);
    if (n > AS_MAX) n = AS_MAX;
    if (n <= AS_OLD)
    {
        Log("  animation sounds: vanilla %u (no bound: a %uth sound overwrites the v_anim data pool)", AS_OLD, AS_OLD + 1);
        return;
    }
    for (DWORD at : AS_OPS)
        if (Read32(at) != AS_OLD_BASE)
        {
            Log("  animation sounds: operand 0x%08X = 0x%08X, expected 0x%08X -- left at %u", at, Read32(at), AS_OLD_BASE, AS_OLD);
            return;
        }
    if (Read32(AS_COUNT))
    {
        Log("  animation sounds: already in use (%u) -- left at %u", Read32(AS_COUNT), AS_OLD);
        return;
    }
    g_AsTable = TableAlloc(AS_SIZE * AS_MAX, AS_SIZE, false);
    if (!g_AsTable || !AsCommit(n))
    {
        if (g_AsTable) TableFree(g_AsTable);
        g_AsTable = nullptr;
        Log("  animation sounds: could not allocate -- left at %u", AS_OLD);
        return;
    }
    for (DWORD at : AS_OPS) Write32(at, (DWORD)g_AsTable);
    g_AsCap = n;
    AddAuto("animation sounds", AsGrow, AsCap, AS_MAX);
    Log("  animation sounds: %u -> %u (table at 0x%08X, room reserved for %u; past the cap the write faults)", AS_OLD, n,
        (DWORD)g_AsTable, AS_MAX);
}

void InstallAnimProps()
{
    InstallTriggerLists();
    InstallAnimSounds();
    InstallXmlStartupPool();
    InstallAnimTableHeap();
    DWORD files = 0;
    bool ext = InstallAnimExt(files);              // experimental extended anim file ids
    if (ext) g_ApCeil = files;
    DWORD n = (DWORD)IniInt("Anim", "Animations", 7500);
    if (ext && n < files) n = files;              // every file needs a properties record
    if (n > g_ApCeil) n = g_ApCeil;
    AddUsage("animation properties", ApUsage);
    if (!ext)
    {
        AddUsage("animation files", AfUsage);
        AddAuto("animation files", nullptr, []() { return AF_OLD; }, 0);
    }
    AddUsage("animation triggers", AfPoolUsage);
    if (n <= AP_OLD)
    {
        Log("  animations: vanilla (properties %u, files %u)", AP_OLD, AF_OLD);
        return;
    }
    for (const AnimPropSite& s : ANIMPROP_SITES)
        if (Read32(s.at) != s.old)
        {
            Log("  animations: operand 0x%08X = 0x%08X, expected 0x%08X -- NOT moved", s.at, Read32(s.at), s.old);
            return;
        }
    if (Read32(AP_COUNT))
    {
        Log("  animations: table already in use (%u) -- NOT moved", Read32(AP_COUNT));
        return;
    }
    g_ApRec = TableAlloc(AP_MAX * AP_SIZE, AP_SIZE);
    g_ApHash = TableAlloc(8 + 16 * AP_MAX, 4);
    if (!g_ApRec || !g_ApHash)
    {
        if (g_ApRec) TableFree(g_ApRec);
        if (g_ApHash) TableFree(g_ApHash);
        g_ApRec = g_ApHash = nullptr;
        Log("  animations: could not allocate the table -- NOT moved");
        return;
    }
    ApApply(n);
    AddAuto("animations", ApGrow, ApCap, g_ApCeil);
    Log("  animations: properties %u -> %u (records at 0x%08X, hash at 0x%08X, %u sites; anim files stay at %u: id-space"
        " bound)", AP_OLD, n, (DWORD)g_ApRec, (DWORD)g_ApHash, (unsigned)COUNT(ANIMPROP_SITES), AF_OLD);
}
