// unlocks.cpp -- unlockables, unlockable save, main homie pool, phone contact list
//
// 1. Unlockable table: 384 (0x180) entries x 0x100 at 0x04929CF0 (count 0x04929C9C) for base +
//    patch + every DLC + mods; extra entries are silently dropped (FUN_0071DBA0). Moved to
//    UNLOCK_NEW = 700 entries, the most the save can hold (see 2). 64 operands in
//    0x0071A4F2..0x0071EB5F (including 0x0071CAD2 = table[-1] in the DLC unload loop) and six
//    "< 0x180" checks. The pending-unlock queue 0x04929698 (also 0x180) moves with it: the
//    "unlock everything" paths queue one entry per unlockable. 0x04929694 is both "base + patch
//    count" (absolute operands, left alone) and queue[-1] (indexed operands, moved).
//
// 2. Unlockable save (replaces FUN_0071C980, cdecl, 2 callers). A save holds two sections of 350
//    hashes + three bitsets each: A = the base entries, B = patch + DLC + hashes from the save
//    the table doesn't know (the "pen", 0x04941CF0). Vanilla writes base entries past 350 over
//    the section's bitsets and drops the pen once count >= 350. Here A gets base [0, 350), B gets
//    patch + DLC, then base entries past 350, then the pen. No format change.
//
// 3. Main homie pool: 28 (0x1C) records x 0x180 at 0x056B4D00; homies.xtbl entries without a
//    Framework go there, past 28 the loader (FUN_007E5760, cmp at 0x007E581B) stops. Moved to
//    [Homies] MainHomies (28..127): 43 operands + the cap imm8. The phone contact list
//    0x0571CC28 (0x18 per entry, 45 = hitman + 28 + 16, no bound check) moves with it, sized
//    1 + MainHomies + 16: 23 operands. The DLC pool (16) is NOT changed: DLC homie states are
//    saved in a 16-entry area.
//
// The exe's static initialisers of these arrays (0x00FFAA70, 0x00FFCB90, 0x00FFDDD0, 0x0101B370)
// are NOT patched (Steam CEG kills the game): the new arrays are built here instead.

#include "common.h"

// ---- 1. unlockable table + queue -----------------------------------------------
static const DWORD UNLOCK_TABLE = 0x04929CF0, UNLOCK_SIZE = 0x100, UNLOCK_OLD = 0x180;
static const DWORD UNLOCK_NEW = 700;                     // = 2 save sections x 350
static const DWORD UNLOCK_COUNT = 0x04929C9C, UNLOCK_BASE_COUNT = 0x04929C98;
static const DWORD QUEUE = 0x04929698;
static const DWORD INVALID_HASH = 0x05ED21E4;            // the game's "no hash" value

static const Op UNL_OPS[] = {
    {0x0071A4F2, 0x04929CF0}, {0x0071A531, 0x04929DD0}, {0x0071A620, 0x04929DD2}, {0x0071A643, 0x04929CF4},
    {0x0071A69E, 0x04929DD8}, {0x0071B6C8, 0x04929CF0}, {0x0071B719, 0x04929CF0}, {0x0071B74E, 0x04929DD4},
    {0x0071B75D, 0x04929CF0}, {0x0071B77D, 0x04929DDC}, {0x0071B783, 0x04929CF0}, {0x0071B7F1, 0x04929CF0},
    {0x0071B84F, 0x04929CF0}, {0x0071B960, 0x04929DE4}, {0x0071BA70, 0x04929CF0}, {0x0071BAC6, 0x04929CF0},
    {0x0071BBBC, 0x04929CF0}, {0x0071BBFC, 0x04929CF0}, {0x0071BC3C, 0x04929CF0}, {0x0071BC7C, 0x04929CF0},
    {0x0071BCBC, 0x04929CF0}, {0x0071BD0A, 0x04929CF0}, {0x0071BD4C, 0x04929CF0}, {0x0071BD8C, 0x04929CF0},
    {0x0071BDCC, 0x04929CF0}, {0x0071BE0C, 0x04929CF0}, {0x0071BE48, 0x04929CF4}, {0x0071BE55, 0x04929CF8},
    {0x0071BE6E, 0x04929D0C}, {0x0071BE80, 0x04929D20}, {0x0071BE92, 0x04929D34}, {0x0071BEA4, 0x04929D48},
    {0x0071BEB6, 0x04929D5C}, {0x0071BEC8, 0x04929D70}, {0x0071BEDA, 0x04929D84}, {0x0071BEEC, 0x04929D98},
    {0x0071BF11, 0x04929CF4}, {0x0071BF1A, 0x04929CF8}, {0x0071BF4C, 0x04929CF0}, {0x0071BFA3, 0x04929DFC},
    {0x0071C085, 0x04929CF4}, {0x0071C10E, 0x04929DD0}, {0x0071C1D6, 0x04929DD0}, {0x0071C24E, 0x04929DD0},
    {0x0071C316, 0x04929DD0}, {0x0071C3ED, 0x04929D20}, {0x0071C424, 0x04929CF8}, {0x0071C474, 0x04929CF8},
    {0x0071C4D0, 0x04929CF0}, {0x0071C5E2, 0x04929DD8}, {0x0071C68F, 0x04929DC4}, {0x0071C9BD, 0x04929DD0},
    {0x0071CAD2, 0x04929BF0}, // DLC unload: lea eax,[idx*0x100 + table - 0x100]
    {0x0071CB32, 0x04929CF0}, {0x0071CC1E, 0x04929CF0}, {0x0071CD02, 0x04929DEC}, {0x0071CD92, 0x04929CF4},
    {0x0071CE30, 0x04929CF0}, {0x0071D0B0, 0x04929CF0}, {0x0071DC57, 0x04929CF0}, {0x0071DC7F, 0x04929CF0},
    {0x0071E92B, 0x04929CF0}, {0x0071E9AE, 0x04929DD1}, {0x0071EB5F, 0x04929CF0},
};
static const Op QUEUE_OPS[] = {
    {0x0071B333, 0x04929698}, {0x0071B893, 0x04929698}, {0x0071B8AB, 0x04929698}, {0x0071BB59, 0x04929698},
    {0x0071CE5B, 0x04929698}, {0x0071CEF0, 0x04929698}, {0x0071CF3B, 0x04929698}, {0x0071D0DB, 0x04929698},
    {0x0071D170, 0x04929698}, {0x0071D1BB, 0x04929698}, {0x0071EAB5, 0x04929698}, {0x0071EAD8, 0x04929698},
    {0x0071B8A3, 0x04929694}, {0x0071EACC, 0x04929694}, // [n*4 + queue - 4] = last element
};
// imm32 of "cmp ..., 0x180"
static const DWORD UNL_CAPS[] = { 0x0071A4E5, 0x0071A615, 0x0071B845, 0x0071C4C1, 0x0071DBE6, 0x0071DC70 };
static const DWORD QUEUE_CAPS[] = { 0x0071B32A, 0x0071BB50, 0x0071CE52, 0x0071CEE7, 0x0071CF32,
                                    0x0071D0D2, 0x0071D167, 0x0071D1B2 };

__declspec(align(16)) static BYTE g_Unlocks[UNLOCK_NEW * UNLOCK_SIZE];
static DWORD g_Queue[UNLOCK_NEW];

static bool UnlockUsage(DWORD& used, DWORD& cap)
{
    cap = Read32(0x0071DC70);
    used = Read32(UNLOCK_COUNT);
    return used != 0;
}

static bool InstallUnlockables()
{
    if (!CheckOps("unlockables", UNL_OPS, COUNT(UNL_OPS)) || !CheckOps("unlock queue", QUEUE_OPS, COUNT(QUEUE_OPS)))
        return false;
    for (DWORD a : UNL_CAPS) if (Read32(a) != UNLOCK_OLD) { Log("  unlockables: cap 0x%08X = 0x%X, NOT patched", a, Read32(a)); return false; }
    for (DWORD a : QUEUE_CAPS) if (Read32(a) != UNLOCK_OLD) { Log("  unlock queue: cap 0x%08X = 0x%X, NOT patched", a, Read32(a)); return false; }
    if (Read32(UNLOCK_COUNT) != 0) { Log("  unlockables: table already loaded (%u entries), NOT patched", Read32(UNLOCK_COUNT)); return false; }

    DWORD T = (DWORD)g_Unlocks, Q = (DWORD)g_Queue;
    // The exe's static initialiser (0x00FFAA70) fills hash, +0xC8, +0xCC with the invalid hash;
    // the new table is filled here (0x05ED21E4 may still be 0 now -- it is set by another static
    // initialiser -- in which case the first table load fills the hash again).
    MoveOps(UNL_OPS, COUNT(UNL_OPS), UNLOCK_TABLE, T);
    MoveOps(QUEUE_OPS, COUNT(QUEUE_OPS), QUEUE, Q);
    for (DWORD a : UNL_CAPS) Write32(a, UNLOCK_NEW);
    for (DWORD a : QUEUE_CAPS) Write32(a, UNLOCK_NEW);
    for (DWORD i = 0; i < UNLOCK_NEW; i++)
    {
        BYTE* e = g_Unlocks + i * UNLOCK_SIZE;
        *(DWORD*)e = *(DWORD*)(e + 0xC8) = *(DWORD*)(e + 0xCC) = Read32(INVALID_HASH);
    }
    AddUsage("unlockables", UnlockUsage);
    Log("  unlockables: %u -> %u entries, table at 0x%08X, queue at 0x%08X (%u operands + %u caps)",
        UNLOCK_OLD, UNLOCK_NEW, T, Q, (unsigned)(COUNT(UNL_OPS) + COUNT(QUEUE_OPS)),
        (unsigned)(COUNT(UNL_CAPS) + COUNT(QUEUE_CAPS)));
    return true;
}

// ---- 2. unlockable save ----------------------------------------------------------
static const DWORD SAVE_FN = 0x0071C980;
static const BYTE SAVE_FN_BYTES[] = { 0x8A, 0x54, 0x24, 0x14, 0x8B, 0x0D, 0x98, 0x9C, 0x92, 0x04 };
static const DWORD SECTION = 0x15E;                      // hashes per save section
static const DWORD PEN = 0x04941CF0;                     // +0 count, +4 hashes, +0x600/0x610/0x620 bit buffers

static void SetBit(BYTE* bits, DWORD i, bool on)
{
    BYTE m = (BYTE)(1 << (i & 7));
    if (on) bits[i >> 3] |= m; else bits[i >> 3] &= ~m;
}
static bool GetBit(const BYTE* bits, DWORD i) { return (bits[i >> 3] >> (i & 7)) & 1; }

// Same signature and per-entry bits as FUN_0071C980; b0..b2 point at {data, size} buffers.
static void __cdecl SaveUnlocks(DWORD* hashes, BYTE** b0, BYTE** b1, BYTE** b2, char dlcSection)
{
    BYTE* table = (BYTE*)Read32(0x0071A4F2);
    DWORD base = Read32(UNLOCK_BASE_COUNT), count = Read32(UNLOCK_COUNT);
    DWORD j = 0, dropped = 0;
    auto put = [&](DWORD hash, bool u0, bool u1, bool u2) {
        if (j >= SECTION) { dropped++; return; }
        hashes[j] = hash;
        SetBit(*b0, j, u0); SetBit(*b1, j, u1); SetBit(*b2, j, u2);
        j++;
    };
    auto entry = [&](DWORD i) {
        BYTE* e = table + i * UNLOCK_SIZE;
        put(*(DWORD*)e, e[0xE0] || e[0xFD], e[0xE1] || e[0xFD], e[0xE2] != 0);
    };
    if (!dlcSection)
    {
        for (DWORD i = 0; i < base && i < SECTION; i++) entry(i);
        Log("save section A: base %u -> %u written", base, j);
        return;
    }
    for (DWORD i = base; i < count; i++) entry(i);       // patch + DLC, as vanilla
    for (DWORD i = SECTION; i < base; i++) entry(i);     // base entries that didn't fit in A
    DWORD pen = Read32(PEN);
    const DWORD* penHash = (const DWORD*)(PEN + 4);
    const BYTE *p0 = *(BYTE**)(PEN + 0x600), *p1 = *(BYTE**)(PEN + 0x610), *p2 = *(BYTE**)(PEN + 0x620);
    for (DWORD k = 0; k < pen && k < SECTION; k++)       // unknown hashes kept from the loaded save
        put(penHash[k], GetBit(p0, k), GetBit(p1, k), GetBit(p2, k));
    Log("save section B: base %u, total %u, kept unknown %u -> %u written%s", base, count,
        pen, j, dropped ? " -- some entries did NOT fit" : "");
    if (dropped) Log("save: %u unlockable entries dropped (both 350-entry save sections full)", dropped);
}

static bool InstallSave()
{
    if (!Matches(SAVE_FN, SAVE_FN_BYTES, sizeof SAVE_FN_BYTES))
    {
        Log("  save fix: FUN_0071C980 differs, NOT hooked");
        return false;
    }
    BYTE jmp[5] = { 0xE9 };
    *(int*)(jmp + 1) = (int)((DWORD)&SaveUnlocks - (SAVE_FN + 5));
    WriteCode(SAVE_FN, jmp, 5);
    Log("  save fix: FUN_0071C980 replaced (base entries past 350 go to the DLC section, unknown hashes kept)");
    return true;
}

// ---- 3. main homie pool + phone contact list ------------------------------------
static const DWORD HOMIE_POOL = 0x056B4D00, HOMIE_SIZE = 0x180, HOMIE_OLD = 0x1C, HOMIE_MAX = 127;
static const DWORD HOMIE_DLC = 16;
static const DWORD HOMIE_COUNT = 0x056B4CD8, HOMIE_TOTAL = 0x056B4CD4;
static const DWORD HOMIE_CAP = 0x007E581D;               // cmp eax, 0x1C (imm8)
static const DWORD INVALID_HASH_HOMIE = 0x05ED21E0;      // what the record constructor stores at +0x20

static const Op HOMIE_OPS[] = {
    {0x007E4AE9, 0x056B4D00}, {0x007E4B61, 0x056B4D00}, {0x007E4B8A, 0x056B4D00}, {0x007E4BC9, 0x056B4D00},
    {0x007E4BFD, 0x056B4D00}, {0x007E4C27, 0x056B4D00}, {0x007E4D0A, 0x056B4D00}, {0x007E4D2A, 0x056B4D00},
    {0x007E4E25, 0x056B4D20}, {0x007E4E9F, 0x056B4D00}, {0x007E4EDA, 0x056B4D00}, {0x007E4F0E, 0x056B4D00},
    {0x007E4FB1, 0x056B4D00}, {0x007E502D, 0x056B4D00}, {0x007E514F, 0x056B4D00}, {0x007E548D, 0x056B4D20},
    {0x007E54E0, 0x056B4D00}, {0x007E55D3, 0x056B4D00}, {0x007E567D, 0x056B4D00}, {0x007E582C, 0x056B4D00},
    {0x007E5F00, 0x056B4D00}, {0x007E5F28, 0x056B4D00}, {0x007E64CE, 0x056B4D00}, {0x007E67EF, 0x056B4D00},
    {0x007E6C4C, 0x056B4D00}, {0x007E6C71, 0x056B4D00}, {0x007E6DDB, 0x056B4D00}, {0x007E6EE6, 0x056B4D78},
    {0x007E702F, 0x056B4D00}, {0x007E707F, 0x056B4D00}, {0x007E70AF, 0x056B4D00}, {0x007E70D4, 0x056B4D00},
    {0x007E71F5, 0x056B4D00}, {0x007E7497, 0x056B4D00}, {0x007E75DF, 0x056B4D00}, {0x007E7658, 0x056B4D00},
    {0x007E7850, 0x056B4D00}, {0x007E7A41, 0x056B4D00}, {0x007E7B11, 0x056B4D00}, {0x007E7B4C, 0x056B4D00},
    {0x007E7B86, 0x056B4D00}, {0x007E7F77, 0x056B4D00}, {0x007E7F95, 0x056B4D00},
};

static const DWORD PAD_LIST = 0x0571CC28, PAD_SIZE = 0x18, PAD_OLD = 45;
static const Op PAD_OPS[] = {
    {0x0083C47A, 0x0571CC32}, {0x0083C483, 0x0571CC28}, {0x0083C48C, 0x0571CC2C}, {0x0083C495, 0x0571CC3C},
    {0x0083C4AE, 0x0571CC38}, {0x0083C4BD, 0x0571CC31}, {0x0083C4C4, 0x0571CC30}, {0x0083C506, 0x0571CC32},
    {0x0083C54B, 0x0571CC28}, {0x0083C559, 0x0571CC2C}, {0x0083C566, 0x0571CC3C}, {0x0083C56F, 0x0571CC38},
    {0x0083C5AE, 0x0571CC31}, {0x0083C5BC, 0x0571CC31}, {0x0083C5C5, 0x0571CC30}, {0x0083C5DB, 0x0571CC32},
    {0x0083C5E3, 0x0571CC30}, {0x0083C5EA, 0x0571CC31}, {0x0083C608, 0x0571CC32}, {0x0083C60E, 0x0571CC30},
    {0x0083C615, 0x0571CC31}, {0x0083CA20, 0x0571CC28}, {0x0083CE56, 0x0571CC28},
};

__declspec(align(16)) static BYTE g_Homies[HOMIE_MAX * HOMIE_SIZE];
__declspec(align(16)) static BYTE g_Pad[(1 + HOMIE_MAX + HOMIE_DLC) * PAD_SIZE];
static DWORD g_HomieCap = HOMIE_OLD;

static bool HomieUsage(DWORD& used, DWORD& cap)
{
    cap = g_HomieCap;
    used = Read32(HOMIE_COUNT);
    return Read32(HOMIE_TOTAL) != 0;
}

static void InitHomies(DWORD from, DWORD n)
{
    for (DWORD i = from; i < n; i++)                     // = record constructor FUN_007E5730
    {
        BYTE* r = g_Homies + i * HOMIE_SIZE;
        *(DWORD*)(r + 0x20) = Read32(INVALID_HASH_HOMIE);
        *(DWORD*)(r + 0xFC) = 0;
        *(DWORD*)(r + 0xF8) = 0x1E;
        *(BYTE**)(r + 0xF4) = r + 0x100;
    }
}
static void InitPad(DWORD from, DWORD n)
{
    for (DWORD i = from; i < n; i++)
        g_Pad[i * PAD_SIZE + 0xB] = 1;                   // = initialiser 0x00FFDDD0 (other fields 0)
}

// [Auto] "main homies" (2026-10-12): both arrays are static for HOMIE_MAX; growing initialises the
// new records / phone entries and raises the imm8 cap, only before homies.xtbl is loaded
static bool g_PadMoved;
static DWORD HomieCap() { return g_HomieCap; }
static DWORD HomieGrow(DWORD want)
{
    if (!g_PadMoved || want <= g_HomieCap || Read32(HOMIE_TOTAL) != 0) return g_HomieCap;
    if (want > HOMIE_MAX) want = HOMIE_MAX;
    InitHomies(g_HomieCap, want);
    InitPad(1 + g_HomieCap + HOMIE_DLC, 1 + want + HOMIE_DLC);
    Write8(HOMIE_CAP, (BYTE)want);
    g_HomieCap = want;
    return want;
}

static bool InstallHomieSave();

static bool InstallHomiePool(DWORD n)
{
    if (!CheckOps("homies", HOMIE_OPS, COUNT(HOMIE_OPS)))
        return false;
    if (Read8(HOMIE_CAP) != HOMIE_OLD || Read8(HOMIE_CAP - 2) != 0x83)
    {
        Log("  homies: loader cap byte unexpected, NOT patched");
        return false;
    }
    if (Read32(HOMIE_TOTAL) != 0) { Log("  homies: already loaded (%u), NOT patched", Read32(HOMIE_TOTAL)); return false; }
    if (!InstallHomieSave()) return false;
    InitHomies(0, n);
    MoveOps(HOMIE_OPS, COUNT(HOMIE_OPS), HOMIE_POOL, (DWORD)g_Homies);
    Write8(HOMIE_CAP, (BYTE)n);
    g_HomieCap = n;
    AddUsage("main homies", HomieUsage);
    Log("  homies: main pool %u -> %u at 0x%08X (%u operands + cap)", HOMIE_OLD, n, (DWORD)g_Homies,
        (unsigned)COUNT(HOMIE_OPS));
    return true;
}

// ---- homies in a save ------------------------------------------------------------
// A save has room for 28 main homies (+0x4334: name hash, state), followed by their number (+0x4414, word), a flag
// (+0x4416, word) and four player fields: total respect +0x4418, respect within the level +0x441C, respect level
// +0x4420 and +0x4424 (0 in every save seen). The writer FUN_00B96A00 stores ALL main homies without a bound: the 29th
// replaces the number and the total respect, the 30th and 31st the other fields, and the reader FUN_00B994E0 then runs
// off the end of the save: a crash while it loads.
//   save  at most 28 are written, those with a state other than 0 first. State 0 is what every homie starts with
//         (callable once unlocked, FUN_007E64F0), so nothing is lost with a homie that is left out
//   load  homies missing in the save go back to state 0 (else they'd keep the state of the game played before).
//         A save that was already damaged that way loads again: its number is taken as 28 and the total respect is
//         added up from the level; respect that was overwritten starts at 0 within its level
// The save buffer itself is never changed when loading: garage.cpp recognises saves by their content.
// Hooked: the handler pointers in the save-section table (entry = save, load, co-op client save, load, version).
static const DWORD SECTION_PLAYER_LOAD = 0x0118F280, FN_PLAYER_LOAD = 0x00B96BF0;
static const DWORD SECTION_HOMIES = 0x0118F2B8, FN_HOMIES_SAVE = 0x00B96A00, FN_HOMIES_LOAD = 0x00B994E0;
static const DWORD FN_HOMIE_STATE = 0x007E50D0;          // cdecl (record, state)
static const DWORD FN_LEVEL_RESPECT = 0x0060DBD0;        // cdecl (level) -> respect needed to finish it
static const DWORD SAVE_HOMIES = 0x4334, SAVE_HOMIE_COUNT = 0x4414;
static const int SAVE_HOMIE_MAX = 28, RESPECT_LEVELS = 50;
typedef void (__cdecl* SectionFn)(BYTE*, DWORD);

static bool HomieCountDamaged(const BYTE* save)
{
    short n = *(const short*)(save + SAVE_HOMIE_COUNT);
    return n < 0 || n > SAVE_HOMIE_MAX;
}

static void __cdecl SaveHomies(BYTE* save, DWORD arg)
{
    DWORD n = Read32(HOMIE_COUNT);
    if (n <= SAVE_HOMIE_MAX)
    {
        ((SectionFn)FN_HOMIES_SAVE)(save, arg);
        return;
    }
    static BYTE all[SAVE_HOMIES + (HOMIE_MAX + 1) * 8];   // the game's list with all of them; states are right, the
    ((SectionFn)FN_HOMIES_SAVE)(all, arg);                // flag has replaced half of the 29th hash
    int out = 0;
    for (int pass = 0; pass < 2; pass++)
        for (DWORD i = 0; i < n && i < HOMIE_MAX && out < SAVE_HOMIE_MAX; i++)
        {
            DWORD state = *(DWORD*)(all + SAVE_HOMIES + i * 8 + 4);
            if ((state != 0) != (pass == 0)) continue;
            DWORD* o = (DWORD*)(save + SAVE_HOMIES + out++ * 8);
            o[0] = *(DWORD*)(g_Homies + i * HOMIE_SIZE + 0x20);
            o[1] = state;
        }
    *(WORD*)(save + SAVE_HOMIE_COUNT) = (WORD)out;
    *(WORD*)(save + SAVE_HOMIE_COUNT + 2) = *(WORD*)(all + SAVE_HOMIE_COUNT + 2);
}

static void __cdecl LoadHomies(BYTE* save, DWORD arg)
{
    WORD stored = *(WORD*)(save + SAVE_HOMIE_COUNT);
    if (HomieCountDamaged(save)) *(WORD*)(save + SAVE_HOMIE_COUNT) = SAVE_HOMIE_MAX;
    int n = *(short*)(save + SAVE_HOMIE_COUNT);
    for (DWORD i = 0; i < Read32(HOMIE_COUNT) && i < HOMIE_MAX; i++)
    {
        BYTE* r = g_Homies + i * HOMIE_SIZE;
        bool found = false;
        for (int k = 0; k < n && !found; k++)
            found = *(DWORD*)(save + SAVE_HOMIES + k * 8) == *(DWORD*)(r + 0x20);
        if (!found) ((void (__cdecl*)(BYTE*, DWORD))FN_HOMIE_STATE)(r, 0);
    }
    ((SectionFn)FN_HOMIES_LOAD)(save, arg);
    *(WORD*)(save + SAVE_HOMIE_COUNT) = stored;
}

static void __cdecl LoadPlayer(BYTE* save, DWORD arg)     // runs before LoadHomies
{
    if (!HomieCountDamaged(save))
    {
        ((SectionFn)FN_PLAYER_LOAD)(save, arg);
        return;
    }
    auto need = (int (__cdecl*)(int))FN_LEVEL_RESPECT;
    int* f = (int*)(save + SAVE_HOMIE_COUNT + 4);        // total, within the level, level, unknown
    int stored[4];
    memcpy(stored, f, sizeof stored);
    if (f[2] < 0 || f[2] > RESPECT_LEVELS) f[2] = 0;
    if (f[1] < 0 || f[1] >= need(f[2])) f[1] = 0;
    f[0] = f[1];
    for (int i = 0; i < f[2]; i++) f[0] += need(i);
    f[3] = 0;
    Log("homies: this save was damaged by more than %d homies: respect level %d with %d respect loaded, check it in the game",
        SAVE_HOMIE_MAX, f[2], f[1]);
    ((SectionFn)FN_PLAYER_LOAD)(save, arg);
    memcpy(f, stored, sizeof stored);
}

// false = the pool must stay at what a save can hold
static bool InstallHomieSave()
{
    if (Read32(SECTION_PLAYER_LOAD) != FN_PLAYER_LOAD || Read32(SECTION_HOMIES) != FN_HOMIES_SAVE
        || Read32(SECTION_HOMIES + 4) != FN_HOMIES_LOAD || Read32(SECTION_HOMIES + 8) || Read32(SECTION_HOMIES + 12))
    {
        Log("  homies: unexpected save handlers at 0x%08X / 0x%08X -- homies NOT raised", SECTION_PLAYER_LOAD, SECTION_HOMIES);
        return false;
    }
    Write32(SECTION_PLAYER_LOAD, (DWORD)LoadPlayer);
    Write32(SECTION_HOMIES, (DWORD)SaveHomies);
    Write32(SECTION_HOMIES + 4, (DWORD)LoadHomies);
    Log("  homies: a save keeps the %d it has room for, those in use first", SAVE_HOMIE_MAX);
    return true;
}

static bool InstallPhoneList(DWORD n)
{
    if (!CheckOps("phone list", PAD_OPS, COUNT(PAD_OPS)))
        return false;
    InitPad(0, n);
    MoveOps(PAD_OPS, COUNT(PAD_OPS), PAD_LIST, (DWORD)g_Pad);
    g_PadMoved = true;
    AddAuto("main homies", HomieGrow, HomieCap, HOMIE_MAX);
    Log("  phone list: %u -> %u entries at 0x%08X (%u operands)", PAD_OLD, n, (DWORD)g_Pad, (unsigned)COUNT(PAD_OPS));
    return true;
}

void InstallUnlocks()
{
    bool unl = IniInt("Unlockables", "Enabled", 1) != 0;
    int n = IniInt("Homies", "MainHomies", 64);
    if (n < (int)HOMIE_OLD) n = HOMIE_OLD;
    if (n > (int)HOMIE_MAX) n = HOMIE_MAX;

    if (!unl)
        Log("  unlockables: vanilla (Enabled=0)");
    else if (InstallUnlockables())
        InstallSave();
    // the phone list must hold hitman + every main homie + 16 DLC homies, so it always follows the pool
    if (n == (int)HOMIE_OLD)
        Log("  homies: MainHomies=%u = vanilla", HOMIE_OLD);
    else if (InstallHomiePool((DWORD)n))
        InstallPhoneList(1 + (DWORD)n + HOMIE_DLC);
}
