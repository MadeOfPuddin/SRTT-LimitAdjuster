// audio.cpp -- sound banks, radio cue table, Mixtape track list + names, sounds per media bank, media bank size,
// lines and recordings per player voice
//
// SOUND BANKS: AUDIOLIB_MAX_SOUNDBANKS (vanilla 0x223 = 547) = audio_banks.xtbl entries (base +
//   DLC + mods); when full FUN_0048B730 prints "Bump AUDIOLIB_MAX_SOUNDBANKS!" and drops the bank.
//   1. Bank pool (FUN_0048E190, from audio init FUN_0048DA50): entries N*0x5C, links N*4, state
//      bytes N carved from a linear arena over 0x06671950 (0xCF43 = 547*0x61). Patched: arena
//      buffer + size and the five 547-derived imm32s; the buffer is ours.
//   2. Name map at 0x0667E8A0 (+0 vtable, +4 free head u16, +6 buckets u16[547], +0x44C next
//      u16[547], +0x894 keys u32[547], +0x1120 values u32[547]). Buckets stay 547 (key % 547);
//      the map is MOVED with keys at KX = 0x44C + 2N, values at VX = KX + 4N: 47 absolute
//      operands, esi-relative displacements and the sizes in the vtable load method. The old
//      static map stays (its static init and atexit dtor touch it, harmlessly).
//
// RADIO (added stations need these):
//   1. Cue table: every <Cue> of every station is registered by name hash in 0x047C3218, 925
//      (0x39D) x 20 bytes (FUN_0055B630; count word 0x047C7A5C). Vanilla uses 915; stations
//      store u16 indexes. Moved: 30 base/field operands, clear-loop end at 0x0055EFFF, init
//      memset size at 0x0055DFA5, limit at 0x0055B631.
//   2. Mixtape list (playlist_artist_track.xtbl, FUN_0083D130): 145 (0x91) x 12 bytes at
//      0x0571E0E0, count 0x0571E7B0. Moved: 6 operands + limit 0x0083D186.
//   3. Track names string pool 0x0571E840 (buffer 0x0571D0E0, 0x1000 bytes): its static
//      constructor's push immediates (0x00FFDE95 buffer, 0x00FFDE90 size) are patched -- the one
//      static-init patch (in use since 2026-10-04, no CEG kill) -- and if
//      the constructor already ran with an empty pool the object is repointed.

#include "common.h"

// ---- sound banks ----------------------------------------------------------------
static const DWORD VANILLA_BANKS = 0x223;
static const DWORD MAP_VTABLE = 0x012A4174;
static const DWORD POOL_PTR = 0x06671910;           // -> pool struct (0x066718F0)
static const DWORD MAP_BUCKET_COUNT = 0x223;         // unchanged

enum Kind { MAP_BASE, MAP_FREE, MAP_BUCKETS, MAP_NEXT, MAP_KEYS, MAP_VALUES,
            REL_KEYS, REL_VALUES, REL_VALUES_SIZE,
            ARENA_BUF, ARENA_SIZE, POOL_ENTRIES_SIZE, POOL_LINKS_SIZE, POOL_COUNT };
struct Site { DWORD addr, old; Kind kind; };

static const Site SITES[] = {
    // name map: absolute operands (raw scan of 0x00489000..0x00496000)
    {0x00489B4E, 0x0667E8A0, MAP_BASE},   {0x00489B6A, 0x0667F9C0, MAP_VALUES},
    {0x00489B80, 0x0667E8A0, MAP_BASE},   {0x00489B9C, 0x0667F9C0, MAP_VALUES},
    {0x0048B5F8, 0x0667E8A0, MAP_BASE},   {0x0048B616, 0x0667F9C0, MAP_VALUES},
    {0x0048B651, 0x0667E8A0, MAP_BASE},   {0x0048B66F, 0x0667F9C0, MAP_VALUES},
    {0x0048B7DF, 0x0667E8A0, MAP_BASE},
    {0x0048C0AF, 0x0667E8A0, MAP_BASE},   {0x0048C0CE, 0x0667F9C0, MAP_VALUES},
    {0x0048C744, 0x0667E8A0, MAP_BASE},   {0x0048C764, 0x0667F9C0, MAP_VALUES},
    {0x0048C914, 0x0667E8A0, MAP_BASE},   {0x0048C938, 0x0667F9C0, MAP_VALUES},
    {0x0048C9BF, 0x0667E8A0, MAP_BASE},   {0x0048C9E3, 0x0667F9C0, MAP_VALUES},
    {0x0048CA90, 0x0667E8A0, MAP_BASE},   {0x0048CAB4, 0x0667F9C0, MAP_VALUES},
    {0x0048CB64, 0x0667E8A0, MAP_BASE},   {0x0048CB88, 0x0667F9C0, MAP_VALUES},
    {0x0048D120, 0x0667E8A0, MAP_BASE},   {0x0048D144, 0x0667F9C0, MAP_VALUES},
    {0x0048D230, 0x0667E8A0, MAP_BASE},   {0x0048D254, 0x0667F9C0, MAP_VALUES},
    {0x0048D32F, 0x0667E8A0, MAP_BASE},   {0x0048D353, 0x0667F9C0, MAP_VALUES},
    {0x0048D401, 0x0667E8A0, MAP_BASE},   {0x0048D425, 0x0667F9C0, MAP_VALUES},
    {0x0048D4CF, 0x0667E8A0, MAP_BASE},   {0x0048D4F3, 0x0667F9C0, MAP_VALUES},
    {0x0048D5A1, 0x0667E8A0, MAP_BASE},   {0x0048D5C5, 0x0667F9C0, MAP_VALUES},
    {0x0048D693, 0x0667E8A0, MAP_BASE},   {0x0048D6B7, 0x0667F9C0, MAP_VALUES},
    {0x00495C95, 0x0667E8A0, MAP_BASE},   {0x00495CB1, 0x0667F9C0, MAP_VALUES},
    // FUN_0048E470 (remove by key, absolute addressing)
    {0x0048E492, 0x0667E8A6, MAP_BUCKETS}, {0x0048E4B1, 0x0667E8A0, MAP_BASE},
    {0x0048E4BB, 0x0667F134, MAP_KEYS},    {0x0048E4C4, 0x0667E8A0, MAP_BASE},
    {0x0048E4D5, 0x0667ECEC, MAP_NEXT},    {0x0048E4F5, 0x0667ECEC, MAP_NEXT},
    {0x0048E509, 0x0667E8A6, MAP_BUCKETS}, {0x0048E519, 0x0667ECEC, MAP_NEXT},
    {0x0048E520, 0x0667E8A4, MAP_FREE},    {0x0048E52A, 0x0667E8A4, MAP_FREE},
    // esi-relative: FUN_0048EAD0 find (keys), FUN_0048EB30 alloc node (keys), FUN_0048E570 set value
    {0x0048EAFA, 0x00000894, REL_KEYS},    {0x0048EB9F, 0x00000894, REL_KEYS},
    {0x0048E5A7, 0x00001120, REL_VALUES},
    // FUN_0048E5D0 (vtable +0xC, load from stream: header 0x1120, then values 0x88C)
    {0x0048E5DA, 0x00001120, REL_VALUES},  {0x0048E5E8, 0x00001120, REL_VALUES},
    {0x0048E623, 0x00001120, REL_VALUES},
    {0x0048E61D, 0x0000088C, REL_VALUES_SIZE}, {0x0048E633, 0x0000088C, REL_VALUES_SIZE},
    // bank pool: arena in FUN_0048DA50, arrays in FUN_0048E190
    {0x0048DA8D, 0x0000CF43, ARENA_SIZE},  {0x0048DA92, 0x06671950, ARENA_BUF},
    {0x0048E19F, 0x0000C494, POOL_ENTRIES_SIZE},
    {0x0048E1B8, 0x0000088C, POOL_LINKS_SIZE},
    {0x0048E1D1, 0x00000223, POOL_COUNT},  // push count (state bytes)
    {0x0048E1E8, 0x00000223, POOL_COUNT},  // mov [0x06671908], count
    {0x0048E220, 0x00000223, POOL_COUNT},  // init loop bound
};

// opcode bytes right before some operands (guards against a different exe / another mod)
struct Guard { DWORD addr; BYTE b[4]; int n; };
static const Guard GUARDS[] = {
    {0x0048EAF7, {0x8B, 0x84, 0x9E}, 3}, {0x0048EB9C, {0x89, 0xBC, 0x8E}, 3},
    {0x0048E5A4, {0x89, 0x8C, 0x96}, 3}, {0x0048DA8C, {0x68}, 1}, {0x0048DA91, {0x68}, 1},
    {0x0048E19E, {0x68}, 1}, {0x0048E1B7, {0x68}, 1}, {0x0048E1D0, {0x68}, 1},
    {0x0048E1E2, {0xC7, 0x05}, 2}, {0x0048E21E, {0x81, 0xFE}, 2},
};

// registered banks = pool count - free count (u16 at pool +0x1E)
static bool BankUsage(DWORD& used, DWORD& cap)
{
    DWORD pool = *(volatile DWORD*)POOL_PTR;
    if (!pool) return false;
    cap = *(volatile DWORD*)(pool + 0x18);
    used = cap - *(volatile WORD*)(pool + 0x1E);
    return cap != 0;
}

// [Auto] "sound banks" (2026-10-12): the arena and the name map are reserved for BANK_MAX; the
// layout (keys at 0x44C + 2N, values at keys + 4N, pool sizes) is written for N and can be written
// again for a bigger N until audio init (FUN_0048DA50 / FUN_0048E190) has created the pool
static const DWORD BANK_MAX = 8192;
static BYTE* g_BankArena;
static BYTE* g_BankMap;
static DWORD g_Banks;

static void LayoutBanks(DWORD n)
{
    DWORD arenaSize = n * 0x5C + n * 4 + n;       // entries + links + state bytes (+ slack below)
    DWORD kx = 0x44C + 2 * n, vx = kx + 4 * n;
    BYTE* map = g_BankMap;
    // initialise the map like FUN_0048EDC0 + constructor: buckets empty, free list 0..n-1
    memset(map, 0, vx + 4 * n);
    *(DWORD*)map = MAP_VTABLE;
    *(WORD*)(map + 4) = 0;
    memset(map + 6, 0xFF, MAP_BUCKET_COUNT * 2);
    WORD* next = (WORD*)(map + 0x44C);
    for (DWORD i = 0; i < n; i++) next[i] = (WORD)(i + 1 < n ? i + 1 : 0xFFFF);

    DWORD m = (DWORD)map;
    for (const Site& s : SITES)
    {
        DWORD v = 0;
        switch (s.kind)
        {
        case MAP_BASE:          v = m; break;
        case MAP_FREE:          v = m + 4; break;
        case MAP_BUCKETS:       v = m + 6; break;
        case MAP_NEXT:          v = m + 0x44C; break;
        case MAP_KEYS:          v = m + kx; break;
        case MAP_VALUES:        v = m + vx; break;
        case REL_KEYS:          v = kx; break;
        case REL_VALUES:        v = vx; break;
        case REL_VALUES_SIZE:   v = 4 * n; break;
        case ARENA_BUF:         v = (DWORD)g_BankArena; break;
        case ARENA_SIZE:        v = arenaSize + 64; break;
        case POOL_ENTRIES_SIZE: v = n * 0x5C; break;
        case POOL_LINKS_SIZE:   v = n * 4; break;
        case POOL_COUNT:        v = n; break;
        }
        Write32(s.addr, v);
    }
    g_Banks = n;
}

static DWORD BankCap() { return g_Banks; }
static DWORD BankGrow(DWORD want)
{
    // the pool pointer is set by audio init; the map's free head moves with the first insert
    if (!g_BankMap || want <= g_Banks || *(volatile DWORD*)POOL_PTR || *(WORD*)(g_BankMap + 4) != 0) return g_Banks;
    if (want > BANK_MAX) want = BANK_MAX;
    LayoutBanks((want + 3) & ~3u);
    return g_Banks;
}

static void InstallSoundBanks()
{
    DWORD n = (DWORD)IniInt("Audio", "SoundBanks", 1024);
    if (n < VANILLA_BANKS) n = VANILLA_BANKS;
    if (n > BANK_MAX) n = BANK_MAX;               // indices are u16 with 0xFFFF as "none"
    n = (n + 3) & ~3u;                            // keeps every array 4-aligned
    AddUsage("sound banks", BankUsage);
    if (n <= VANILLA_BANKS) { Log("  sound banks: vanilla %u", VANILLA_BANKS); return; }

    for (const Site& s : SITES)
        if (Read32(s.addr) != s.old)
        {
            Log("  sound banks: 0x%08X = 0x%08X, expected 0x%08X -- different exe or another mod; NOT patched",
                s.addr, Read32(s.addr), s.old);
            return;
        }
    for (const Guard& g : GUARDS)
        if (!Matches(g.addr, g.b, g.n))
        {
            Log("  sound banks: unexpected opcode at 0x%08X -- NOT patched", g.addr);
            return;
        }

    if (!(g_BankArena = TableAlloc(BANK_MAX * 0x61 + 64, 0x61))
        || !(g_BankMap = TableAlloc(0x44C + 10 * BANK_MAX, 4)))
    {
        Log("  sound banks: VirtualAlloc failed -- NOT patched");
        return;
    }
    LayoutBanks(n);
    AddAuto("sound banks", BankGrow, BankCap, BANK_MAX);
    DWORD kx = 0x44C + 2 * n;
    Log("  sound banks: %u -> %u; %u sites patched; pool arena %u bytes at %p, name map %u bytes at %p (keys +0x%X, values +0x%X)",
        VANILLA_BANKS, n, (unsigned)COUNT(SITES), n * 0x61 + 64, g_BankArena, kx + 8 * n, g_BankMap, kx, kx + 4 * n);
}

// ---- radio ----------------------------------------------------------------------
static const DWORD CUE_TABLE = 0x047C3218, CUE_SIZE = 20, CUE_OLD = 0x39D, CUE_COUNT = 0x047C7A5C;
static const DWORD CUE_OPERANDS[] = {
    0x0055B5E4, 0x0055B65C, 0x0055B68B, 0x0055BF8F, 0x0055C09D, 0x0055C192,
    0x0055C5CB, 0x0055C759, 0x0055C7CC, 0x0055C80D, 0x0055C8B3, 0x0055CC7E,
    0x0055CCD4, 0x0055D04A, 0x0055D0B6, 0x0055D0E3, 0x0055D0F0, 0x0055D16B,
    0x0055D1A8, 0x0055DFAD, 0x0055E18C, 0x0055E426, 0x0055E458, 0x0055E45F,
    0x0055E788, 0x0055E7A9, 0x0055EC77, 0x0055EC9D, 0x0055EFF1, 0x0055F7E8,
};
static const DWORD CUE_LOOP_END = 0x0055EFFF, CUE_MEMSET = 0x0055DFA5, CUE_LIMIT = 0x0055B631;

static const DWORD TRACK_TABLE = 0x0571E0E0, TRACK_SIZE = 12, TRACK_OLD = 0x91, TRACK_COUNT = 0x0571E7B0;
static const DWORD TRACK_OPERANDS[] = { 0x0083D19B, 0x0083D1DC, 0x0083D207, 0x0083D28A, 0x0083D3A1, 0x0083D3BC };
static const DWORD TRACK_LIMIT = 0x0083D186;

static const DWORD NAMES = 0x0571E840, NAMES_BUF = 0x0571D0E0, NAMES_OLD = 0x1000;
static const DWORD NAMES_CTOR_SIZE = 0x00FFDE90, NAMES_CTOR_BUF = 0x00FFDE95;

// every operand must point into the table's first entry; then each is moved
static bool Relocate(const char* what, DWORD base, DWORD entry, const DWORD* ops, size_t n, DWORD table)
{
    for (size_t i = 0; i < n; i++)
    {
        DWORD v = Read32(ops[i]);
        if (v < base || v >= base + entry)
        {
            Log("  %s: operand 0x%08X = 0x%08X, expected the table -- unknown build, NOT patched", what, ops[i], v);
            return false;
        }
    }
    for (size_t i = 0; i < n; i++)
        Write32(ops[i], table + (Read32(ops[i]) - base));
    return true;
}

static BYTE* Alloc(DWORD bytes, DWORD record = 1) { return TableAlloc(bytes, record); }

static bool CueUsage(DWORD& used, DWORD& cap) { used = *(WORD*)CUE_COUNT; cap = Read32(CUE_LIMIT); return used != 0; }
static bool TrackUsage(DWORD& used, DWORD& cap) { used = Read32(TRACK_COUNT); cap = Read32(TRACK_LIMIT); return used != 0; }
static bool NamesUsage(DWORD& used, DWORD& cap) { used = Read32(NAMES + 0x44); cap = Read32(NAMES + 0x3C); return cap != 0; }

// [Auto] (2026-10-12): both tables are allocated for their maximum; growing rewrites the limits
// (cues: + clear-loop end + init memset) while nothing is registered yet. The loader counts the
// distinct <Cue>s of the stations in radio_stations.xtbl (another plugin
// can ask for more of them before radio init) and the <Track>s of the Mixtape list.
// The ini values stay the floor (other runtime additions).
static const DWORD CUE_MAX = 0x7FFF, TRACK_MAX = 8192;
static BYTE* g_CueTable;
static BYTE* g_TrackTable;
static DWORD CueCap() { return Read32(CUE_LIMIT); }
static DWORD CueGrow(DWORD want)
{
    DWORD cur = Read32(CUE_LIMIT);
    if (!g_CueTable || want <= cur || *(WORD*)CUE_COUNT != 0) return cur;
    if (want > CUE_MAX) want = CUE_MAX;
    Write32(CUE_LOOP_END, (DWORD)g_CueTable + 0xC + want * CUE_SIZE);
    Write32(CUE_MEMSET, want * CUE_SIZE);
    Write32(CUE_LIMIT, want);
    return want;
}
static DWORD TrackCap() { return Read32(TRACK_LIMIT); }
static DWORD TrackGrow(DWORD want)
{
    DWORD cur = Read32(TRACK_LIMIT);
    if (!g_TrackTable || want <= cur || Read32(TRACK_COUNT) != 0) return cur;
    if (want > TRACK_MAX) want = TRACK_MAX;
    Write32(TRACK_LIMIT, want);
    return want;
}

// [Auto] "Mixtape names" (bytes, 2026-12-22): a bigger buffer while the pool holds no string -- through the constructor
// operands if the constructor hasn't run, else in the object
static const DWORD NAMES_MAX = 0x100000;
static BYTE* g_TrackNames;
static DWORD g_TrackNamesSize;
static DWORD MixNamesCap() { return g_TrackNamesSize; }
static DWORD MixNamesGrow(DWORD want)
{
    if (!g_TrackNames || want <= g_TrackNamesSize) return g_TrackNamesSize;
    DWORD buf = Read32(NAMES + 0x38);
    if (buf && (buf != (DWORD)g_TrackNames || Read32(NAMES + 0x44) || Read32(NAMES + 0x54))) return g_TrackNamesSize;
    if (want > NAMES_MAX) want = NAMES_MAX;
    want = (want + 0xFFF) & ~0xFFFu;
    BYTE* b = Alloc(want);
    if (!b) return g_TrackNamesSize;
    Write32(NAMES_CTOR_SIZE, want);
    Write32(NAMES_CTOR_BUF, (DWORD)b);
    if (buf)
    {
        *(DWORD*)(NAMES + 0x38) = (DWORD)b;
        *(DWORD*)(NAMES + 0x3C) = want;
    }
    TableFree(g_TrackNames);
    g_TrackNames = b;
    g_TrackNamesSize = want;
    return want;
}

static void InstallRadio()
{
    DWORD cues = (DWORD)IniInt("Audio", "RadioCues", 2048);
    DWORD tracks = (DWORD)IniInt("Audio", "MixtapeTracks", 512);
    DWORD names = (DWORD)IniInt("Audio", "MixtapeNamesKB", 16) * 1024;
    if (cues > CUE_MAX) cues = CUE_MAX;           // cue indexes are signed 16 bit (FUN_0055CC60 refuses negatives)
    if (tracks > TRACK_MAX) tracks = TRACK_MAX;
    if (names > NAMES_MAX) names = NAMES_MAX;

    if (cues <= CUE_OLD)
        Log("  radio cues: vanilla %u", CUE_OLD);
    else if (Read32(CUE_LOOP_END) != CUE_TABLE + CUE_OLD * CUE_SIZE + 0xC || Read32(CUE_MEMSET) != CUE_OLD * CUE_SIZE
             || Read32(CUE_LIMIT) != CUE_OLD)
        Log("  radio cues: loop end / memset / limit unexpected, NOT patched");
    else if (BYTE* t = Alloc(CUE_MAX * CUE_SIZE + 0x10, CUE_SIZE))
    {
        if (Relocate("radio cues", CUE_TABLE, CUE_SIZE, CUE_OPERANDS, COUNT(CUE_OPERANDS), (DWORD)t))
        {
            g_CueTable = t;
            Write32(CUE_LOOP_END, (DWORD)t + 0xC + cues * CUE_SIZE);
            Write32(CUE_MEMSET, cues * CUE_SIZE);
            Write32(CUE_LIMIT, cues);
            Log("  radio cues: %u -> %u, table at 0x%08X (%u operands)", CUE_OLD, cues, (DWORD)t,
                (unsigned)COUNT(CUE_OPERANDS) + 3);
        }
    }
    AddUsage("radio cues", CueUsage);
    if (g_CueTable) AddAuto("radio cues", CueGrow, CueCap, CUE_MAX);

    if (tracks <= TRACK_OLD)
        Log("  Mixtape tracks: vanilla %u", TRACK_OLD);
    else if (Read32(TRACK_LIMIT) != TRACK_OLD)
        Log("  Mixtape tracks: limit 0x%08X unexpected, NOT patched", Read32(TRACK_LIMIT));
    else if (BYTE* t = Alloc(TRACK_MAX * TRACK_SIZE, TRACK_SIZE))
    {
        if (Relocate("Mixtape tracks", TRACK_TABLE, TRACK_SIZE, TRACK_OPERANDS, COUNT(TRACK_OPERANDS), (DWORD)t))
        {
            g_TrackTable = t;
            if (Read32(TRACK_COUNT) != 0)
                Log("  Mixtape tracks: WARNING list already parsed (%u entries)", Read32(TRACK_COUNT));
            Write32(TRACK_LIMIT, tracks);
            Log("  Mixtape tracks: %u -> %u, table at 0x%08X (%u operands)", TRACK_OLD, tracks, (DWORD)t,
                (unsigned)COUNT(TRACK_OPERANDS) + 1);
        }
    }
    AddUsage("Mixtape tracks", TrackUsage);
    if (g_TrackTable) AddAuto("Mixtape tracks", TrackGrow, TrackCap, TRACK_MAX);

    if (names <= NAMES_OLD)
        Log("  Mixtape names: vanilla %u bytes", NAMES_OLD);
    else if (Read32(NAMES_CTOR_SIZE) != NAMES_OLD || Read32(NAMES_CTOR_BUF) != NAMES_BUF)
        Log("  Mixtape names: constructor operands unexpected, NOT patched");
    else if (BYTE* b = Alloc(names))
    {
        Write32(NAMES_CTOR_SIZE, names);
        Write32(NAMES_CTOR_BUF, (DWORD)b);
        const char* how = "constructor patched (not run yet)";
        g_TrackNames = b;
        g_TrackNamesSize = names;
        AddAuto("Mixtape names", MixNamesGrow, MixNamesCap, NAMES_MAX);
        if (Read32(NAMES + 0x38) == NAMES_BUF && Read32(NAMES + 0x3C) == NAMES_OLD)
        {
            if (Read32(NAMES + 0x44) == 0)
            {
                *(DWORD*)(NAMES + 0x38) = (DWORD)b;
                *(DWORD*)(NAMES + 0x3C) = names;
                how = "constructor had run, pool object repointed";
            }
            else
                how = "constructor had run and the pool is in use: NOT repointed";
        }
        Log("  Mixtape names: %u -> %u bytes, buffer at 0x%08X, %s", NAMES_OLD, names, (DWORD)b, how);
    }
    AddUsage("Mixtape names", NamesUsage, true);
}

// ---- streamed media per bank (2026-10-10) ----------------------------------------------
// FUN_00552830 (audio init callback) creates the stream slot allocators with
// FUN_0048A420(this, alloc, slots, maxMedia, bufSize, ?, name): Weapons 0x047CFBD8 (via
// FUN_0048AFC0: 0x20 slots, 0x18 media), PC_Vehicles 0x047C2DD8 (1 slot, 0x0F media), ...
// maxMedia sizes the allocator header ((n-1)*0x10+0x2C, +0xA4) and each slot's media map (+0x2C,
// u16, FUN_0048B500); FUN_00489FC0 rejects a whole media bank with more files ("Soundbank %s has
// %d lookup files. Expected 1 to max of %d.") and none of its streamed sounds play. Vanilla's
// biggest wep_*_media hold exactly 24. All buffers are allocated at runtime from the counts (no
// static arrays); the values are push imm8 (max 127).
static const DWORD ADDR_WEP_MEDIA = 0x00552840, ADDR_WEP_SLOTS = 0x00552842, ADDR_VEH_MEDIA = 0x00552858;
static const DWORD WEP_ALLOC = 0x047CFBD8;          // +0xC ready flag, +8 slots, +0xA4 media per bank
static const DWORD VEH_ALLOC = 0x047C2DD8;          // the same class, "PC_Vehicles": the player's vehicle bank (veh_*)
static DWORD g_WepMedia, g_WepSlots;

static DWORD WINAPI StreamCheck(LPVOID)
{
    for (int t = 0; t < 600; t++)                   // until audio init ran (5 min max)
    {
        Sleep(500);
        if (Read8(WEP_ALLOC + 0xC))
        {
            Log("weapon stream allocator ready: %u slots, %u media per bank", Read32(WEP_ALLOC + 8), Read32(WEP_ALLOC + 0xA4));
            return 0;
        }
    }
    Log("WARNING: the weapon stream allocator did not initialise (streamed weapon sounds won't play) -- "
        "lower [Audio] WeaponMediaPerBank / WeaponStreamBanks");
    return 0;
}

// [Auto]: the biggest wep_*_media bank of the mods, before audio init reads the push
static DWORD WepMediaCap() { return Read8(ADDR_WEP_MEDIA + 1); }
static DWORD WepMediaGrow(DWORD want)
{
    if (want <= WepMediaCap() || Read8(WEP_ALLOC + 0xC)) return WepMediaCap();
    if (want > 127) want = 127;
    Write8(ADDR_WEP_MEDIA + 1, (BYTE)want);
    g_WepMedia = want;
    return want;
}

// [Auto] (2026-12-22): "weapon stream banks" = every wep_*_media bank there is (a loaded one is never unloaded);
// "vehicle media per bank" = the biggest veh_*_media bank of the mods. Before the audio init has read the pushes.
static DWORD WepSlotsCap() { return Read8(ADDR_WEP_SLOTS + 1); }
static DWORD WepSlotsGrow(DWORD want)
{
    if (want <= WepSlotsCap() || Read8(WEP_ALLOC + 0xC)) return WepSlotsCap();
    if (want > 127) want = 127;
    Write8(ADDR_WEP_SLOTS + 1, (BYTE)want);
    g_WepSlots = want;
    return want;
}
static DWORD VehMediaCap() { return Read8(ADDR_VEH_MEDIA + 1); }
static DWORD VehMediaGrow(DWORD want)
{
    if (want <= VehMediaCap() || Read8(VEH_ALLOC + 0xC)) return VehMediaCap();
    if (want > 127) want = 127;
    Write8(ADDR_VEH_MEDIA + 1, (BYTE)want);
    return want;
}

static void InstallStreamMedia()
{
    struct Push { DWORD at; BYTE old; const char* key; int def; DWORD* store; const char* what; };
    Push pushes[] = {
        {ADDR_WEP_MEDIA, 0x18, "WeaponMediaPerBank", 48, &g_WepMedia, "weapon media per bank"},
        {ADDR_WEP_SLOTS, 0x20, "WeaponStreamBanks", 32, &g_WepSlots, "weapon stream banks"},
        {ADDR_VEH_MEDIA, 0x0F, "VehicleMediaPerBank", 15, nullptr, "vehicle media per bank"},
    };
    for (auto& p : pushes)
        if (Read8(p.at) != 0x6A || Read8(p.at + 1) != p.old)
        {
            Log("  stream media: unexpected bytes at 0x%08X -- NOT patched", p.at);
            return;
        }
    bool any = false;
    for (auto& p : pushes)
    {
        int v = IniInt("Audio", p.key, p.def);
        if (v < p.old) v = p.old;
        if (v > 127) v = 127;                       // push imm8 is sign-extended
        if (p.store) *p.store = (DWORD)v;
        if (v == p.old) continue;
        Write8(p.at + 1, (BYTE)v);
        any = true;
        Log("  %s: %u -> %d", p.what, p.old, v);
    }
    if (!any)
        Log("  stream media: vanilla (weapons 24 media / 32 banks, vehicles 15 media)");
    AddAuto("weapon media per bank", WepMediaGrow, WepMediaCap, 127);
    AddAuto("weapon stream banks", WepSlotsGrow, WepSlotsCap, 127);
    AddAuto("vehicle media per bank", VehMediaGrow, VehMediaCap, 127);
    CreateThread(nullptr, 0, StreamCheck, nullptr, 0, nullptr);
}

// ---- where a sound starts in its bank (2026-12-23) -------------------------------------
// Of every sound in a *_media bank the game keeps 12 bytes: +0 bank id, +4 size, +8 u16 first sector (0x800 bytes),
// +0xA u8 sectors of lip movement data in front of the audio (the "lead"; at most 8, FUN_00492C40), +0xB u8 table from
// soundboot. 16 bits of sectors = a sound must start before 128 MB. Here +8 becomes one u32: bits 0..19 first sector,
// 20..23 lead, 24..31 as before; so sounds can start anywhere below 2 GB. More is no use: FUN_00DAC130, the seek of
// every read, refuses positions with the top bit set. What was always there keeps its meaning, no memory is added.
//   Writers: FUN_0048BF80 (banks loaded at boot) and FUN_00489F40 (banks loaded into a slot): three operations each,
//   replaced by ones of the same length in total: the first sector is stored as 32 bits, then lead << 4 is ORed into +0xA.
//   Reader: only FUN_00492CE0 (once for the lead, once for the audio). FUN_004922E0 copies the 12 bytes as they are.
// The loader asks with SrttLimits_Need("media bank sectors", 0) how far it may fill a bank.
static const DWORD MEDIA_SECTORS_OLD = 0x10000, MEDIA_SECTORS = 0x100000;
static DWORD g_MediaSectors = MEDIA_SECTORS_OLD;
static DWORD MediaSectorsCap() { return g_MediaSectors; }
static DWORD MediaSectorsGrow(DWORD) { return g_MediaSectors; }      // raised at the start or not at all

static const DWORD LEAD_BACK = 0x00492D5D, LEAD_NONE = 0x00492D65, AUDIO_BACK = 0x00492D76;

static void __declspec(naked) CaveLead()        // 0x00492D42: ecx = record; -> eax lead bytes, ecx where it starts, edi
{
    __asm
    {
        movzx eax, byte ptr [ecx + 0x0A]
        and eax, 0xF0
        shl eax, 7
        mov byte ptr [esp + 0x38], 1
        test eax, eax
        jz none
        mov ecx, [ecx + 8]
        mov edi, [esp + 0x30]
        and ecx, 0x000FFFFF
        shl ecx, 11
        jmp dword ptr [LEAD_BACK]
    none:
        jmp dword ptr [LEAD_NONE]
    }
}

static void __declspec(naked) CaveAudio()       // 0x00492D67: ecx = record; ebp += where its audio starts (eax, edx free)
{
    __asm
    {
        mov edx, [ecx + 8]
        mov eax, edx
        and edx, 0x000FFFFF
        shl edx, 11
        shr eax, 9
        and eax, 0x00007800
        add ebp, edx
        add ebp, eax
        jmp dword ptr [AUDIO_BACK]
    }
}

static void InstallMediaSectors()
{
    struct Patch { DWORD at; BYTE n, old[14], now[14]; };
    static const Patch WRITERS[] = {
        {0x0048BF9F, 5, {0x66, 0x89, 0x4C, 0x24, 0x08}, {0x89, 0x4C, 0x24, 0x08, 0x90}},    // mov [esp+8], cx  -> ecx
        // shr eax, 11 / cmp [0x0475B6BA], 0 / mov [esp+A], al -> shr eax, 7 / or [esp+A], al / cmp: a jz on the cmp follows, and or
        // sets the flags too
        {0x0048BFB2, 14, {0xC1, 0xE8, 0x0B, 0x80, 0x3D, 0xBA, 0xB6, 0x75, 0x04, 0x00, 0x88, 0x44, 0x24, 0x0A},
                         {0xC1, 0xE8, 0x07, 0x08, 0x44, 0x24, 0x0A, 0x80, 0x3D, 0xBA, 0xB6, 0x75, 0x04, 0x00}},
        {0x00489F7A, 5, {0x66, 0x89, 0x4C, 0x24, 0x14}, {0x89, 0x4C, 0x24, 0x14, 0x90}},    // mov [esp+14], cx -> ecx
        {0x00489F8C, 3, {0xC1, 0xE9, 0x0B}, {0xC1, 0xE9, 0x07}},                            // shr ecx, 11      -> 7
        {0x00489F8F, 4, {0x88, 0x4C, 0x24, 0x16}, {0x08, 0x4C, 0x24, 0x16}},                // mov [esp+16], cl -> or
    };
    static const BYTE LEAD[27] = {0x0F, 0xB6, 0x41, 0x0A, 0xC1, 0xE0, 0x0B, 0xC6, 0x44, 0x24, 0x38, 0x01, 0x85, 0xC0, 0x74, 0x13,
                                  0x0F, 0xB7, 0x49, 0x08, 0x8B, 0x7C, 0x24, 0x30, 0xC1, 0xE1, 0x0B};
    static const BYTE AUDIO[15] = {0x0F, 0xB6, 0x41, 0x0A, 0x0F, 0xB7, 0x51, 0x08, 0x03, 0xC2, 0xC1, 0xE0, 0x0B, 0x03, 0xE8};
    // neighbours of the patched operations
    static const BYTE BETWEEN1[] = {0xC1, 0xE9, 0x0B}, BETWEEN2[] = {0x88, 0x4C, 0x24, 0x0B};
    bool ok = Matches(0x00492D42, LEAD, sizeof LEAD) && Matches(0x00492D67, AUDIO, sizeof AUDIO)
              && Matches(0x0048BF9C, BETWEEN1, 3) && Matches(0x0048BFC0, BETWEEN2, 4) && Matches(0x00489F73, BETWEEN1, 3);
    for (auto& p : WRITERS) ok = ok && Matches(p.at, p.old, p.n);
    if (!ok)
        Log("  media bank size: unexpected code -- NOT patched, sounds must start in the first 128 MB of a bank");
    else
    {
        for (auto& p : WRITERS) WriteCode(p.at, p.now, p.n);
        WriteJmp(0x00492D42, (const void*)CaveLead, 7);      // two instructions; the rest up to LEAD_BACK is dead then
        WriteJmp(0x00492D67, (const void*)CaveAudio, sizeof AUDIO);
        g_MediaSectors = MEDIA_SECTORS;
        Log("  media bank size: 128 MB -> 2048 MB (sound positions of 16 -> 20 bits)");
    }
    AddAuto("media bank sectors", MediaSectorsGrow, MediaSectorsCap, MEDIA_SECTORS);
}

// ---- lines and recordings per player voice ------------------------------------------------
// A character that talks needs two files: the line map voc_<name>.lm_pc (which recordings a line has) and the media bank
// voc_<name>_media. Both go into slots, five kinds of them: 12-byte records at 0x012F8DF4 {u32 bytes for the line map's
// entries, s16 recordings, s16 lines, s8 slots, s8 kind}; the first is the player's: 34200, 1950, 1350, 2 slots.
// FUN_0070A5D0 allocates the slots once. A bank with more recordings is rejected whole (FUN_00489FC0), lines past the
// room are left out without a message (FUN_00495D30). The unmodded game has up to 1893 recordings.
// - The tables come from the pool 0x0491E528 "persona voice", 0xFDC00 bytes (set up by the call 0x0070A7A8). It gets a
//   buffer of its own with room for the raise. One more recording costs 0x10 + 0x14 per slot, one more line 0x10 per slot.
// - The entries of a line take 1 byte (2 with several recordings) + 6 per recording: 4096 with one each fit in the 34200.
// - The line map is read whole into one buffer (0x06538300, allocated by FUN_00495A00 unless there is one) and must be
//   smaller than it: 0x11800 bytes, set at 0x00553AA1. A line takes 0x10 bytes there and each of its recordings too.
static const DWORD VOICE_REC = 0x012F8DF4, VOICE_POOL = 0x0491E528, VOICE_POOL_OLD = 0xFDC00;
static const DWORD CALL_VOICE_POOL = 0x0070A7A8, FN_SUB_POOL = 0x00DB1440;
static const DWORD LINE_MAP_BUF = 0x06538300, OP_LINE_MAP = 0x00553AA1, LINE_MAP_OLD = 0x11800;
static const DWORD PLAYER_VOICE = 0x0490C718;           // +0x9C.. media slots, +0xD8 line slots, +0xDC number, +0xE0 ready
static const DWORD VOICE_LINES = 4096, VOICE_SOUNDS = 4096, LINE_MAP_SIZE = 0x24000;
static const DWORD VOICE_POOL_SPARE = 0x40000;          // the persona tables are in the pool too; the game leaves 4 KB free
static BYTE* g_VoicePool;
static DWORD g_VoicePoolSize;

// replaces a thiscall that takes the buffer from another pool; +0x90 = set buffer, size, name, alignment, flag
static void __fastcall HookVoicePool(DWORD* pool, void*, void*, DWORD, const char* name, DWORD align, DWORD flag)
{
    typedef void(__thiscall* InitFn)(void*, void*, DWORD, const char*, DWORD, DWORD);
    ((InitFn)Read32(*pool + 0x90))(pool, g_VoicePool, g_VoicePoolSize, name, align, flag);
}

static bool VoicePoolUsage(DWORD& used, DWORD& cap)
{
    used = Read32(VOICE_POOL + 0x44);
    cap = Read32(VOICE_POOL + 0x3C);
    return used != 0;
}
// the fullest of the player's slots
static bool VoiceSoundUsage(DWORD& used, DWORD& cap)
{
    if (!Read8(PLAYER_VOICE + 0xE0)) return false;
    used = 0;
    cap = Read32(PLAYER_VOICE + 0xA4);
    for (DWORD i = 0; i < Read32(PLAYER_VOICE + 8); i++)
    {
        DWORD n = *(WORD*)(Read32(PLAYER_VOICE + 0xA0) + i * 0x40 + 0x18);
        if (n > used) used = n;
    }
    return used != 0;
}
static bool VoiceLineUsage(DWORD& used, DWORD& cap)
{
    if (!Read8(PLAYER_VOICE + 0xE0)) return false;
    used = cap = 0;
    for (DWORD i = 0; i < Read32(PLAYER_VOICE + 0xDC); i++)
    {
        DWORD slot = Read32(PLAYER_VOICE + 0xD8) + i * 0x20, map = Read32(slot);
        if (Read32(slot + 0x10) != 3) continue;         // 3 = loaded
        cap = *(WORD*)(map + 4);
        const WORD* next = (const WORD*)Read32(map + 0xC);
        DWORD free = 0;
        for (WORD n = *(WORD*)(map + 0x18); n < cap && free < cap; n = next[n]) free++;
        if (cap - free > used) used = cap - free;
    }
    return used != 0;
}

static void InstallVoices()
{
    static const BYTE RECORD[10] = {0x98, 0x85, 0, 0, 0x9E, 0x07, 0x46, 0x05, 2, 0};
    static const BYTE LINE_MAP[8] = {0xC7, 0x44, 0x24, 0x34, 0x00, 0x18, 0x01, 0x00};
    if (!Matches(VOICE_REC, RECORD, sizeof RECORD) || !Matches(OP_LINE_MAP, LINE_MAP, sizeof LINE_MAP)
        || Read8(CALL_VOICE_POOL - 0xF) != 0x68 || Read32(CALL_VOICE_POOL - 0xE) != VOICE_POOL_OLD
        || CallTarget(CALL_VOICE_POOL) != FN_SUB_POOL || Read32(LINE_MAP_BUF) || Read32(VOICE_POOL + 0x44))
    {
        Log("  player voices: unexpected code -- NOT raised");
        return;
    }
    const DWORD slots = RECORD[8];
    g_VoicePoolSize = (VOICE_POOL_OLD + (VOICE_SOUNDS - 1950) * (0x10 + 0x14 * slots) + (VOICE_LINES - 1350) * 0x10 * slots
                       + VOICE_POOL_SPARE + 0xFFF) & ~0xFFFu;
    BYTE* lineMap = (BYTE*)VirtualAlloc(nullptr, LINE_MAP_SIZE, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    g_VoicePool = (BYTE*)VirtualAlloc(nullptr, g_VoicePoolSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!lineMap || !g_VoicePool)
    {
        if (lineMap) VirtualFree(lineMap, 0, MEM_RELEASE);
        if (g_VoicePool) VirtualFree(g_VoicePool, 0, MEM_RELEASE);
        Log("  player voices: no memory -- NOT raised");
        return;
    }
    *(DWORD*)LINE_MAP_BUF = (DWORD)lineMap;
    Write32(OP_LINE_MAP + 4, LINE_MAP_SIZE);
    const int rel = (int)((DWORD)HookVoicePool - (CALL_VOICE_POOL + 5));
    WriteCode(CALL_VOICE_POOL + 1, &rel, 4);
    const WORD room[2] = {(WORD)VOICE_SOUNDS, (WORD)VOICE_LINES};
    WriteCode(VOICE_REC + 4, room, 4);
    Log("  player voices: lines 1350 -> %u, recordings 1950 -> %u (voice pool %u -> %u KB, line maps %u -> %u KB)", VOICE_LINES,
        VOICE_SOUNDS, VOICE_POOL_OLD / 1024, g_VoicePoolSize / 1024, LINE_MAP_OLD / 1024, LINE_MAP_SIZE / 1024);
    AddUsage("player voice lines", VoiceLineUsage);
    AddUsage("player voice recordings", VoiceSoundUsage);
    AddUsage("voice pool", VoicePoolUsage, true, WARN_FULL);
}

void InstallAudio()
{
    InstallSoundBanks();
    InstallRadio();
    InstallStreamMedia();
    InstallMediaSectors();
    InstallVoices();
}
