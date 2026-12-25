// animext.cpp -- EXPERIMENTAL extended anim file ids ([Anim] AnimFiles, 2026-10-16)
//
// Anim file ids share one number space with other anim ids (FUN_0049B390): < 7500 = anim file index (set entry
// +8), 7500..[0x06538390] (7589 live) = compiled-in actions (entry +0xC, 792 immediates in .text, 7 in CEG
// windows -> unmovable), .. 7603 ([0x067B6E34]) = sub-lists, 10001 / 10002 = specials, everything else = entry +4
// keys (name hashes). Raising the file cap past 7500 made ids 7500.. count as files (sprint run-on, 10-15).
// Here the file record table becomes SPARSE: ids 0..7499 as before, a gap, then extra files at AE_EXT (10240) ..
// AE_EXT + extra - 1 (kept <= 0x7FFF so 16-bit fields hold them). The gap records are never allocated.
//   - records / name-hash slots move (animfiles_sites.h groups "records" + "slots"; the trigger list pool is
//     animprops.cpp's), sized for CAP = AE_EXT + extra;
//   - allocators (inline 0x0049A1CE / 0x0049A657, FUN_004B6100): a cave jumps the count from ExtStart (7500) to
//     AE_EXT before the cap compare (the cap operand is inside the replaced bytes);
//   - decoders 0x0049B3A7 (FUN_0049B390) / 0x0049E485: caves send ids AE_EXT..CAP-1 down the file path first.
// Risks: (1) any code that passes a non-file id (action / special) through an "id < count" check now gets a zeroed
// gap record instead of "invalid"; (2) an entry +4 hash equal to an
// extended id would be read as a file id (odds ~ keys x range / 2^32). All sites CEG-clear (ceg_audit\windows.txt, 2026-10-16).

#include "common.h"
#include "animfiles_sites.h"

static const DWORD AE_REC = 0x0647E440, AE_SIZE = 0x24, AE_OLD = 7500, AE_EXT = 0x2800, AE_IDMAX = 0x8000;
static const DWORD AE_COUNT = 0x06315C78;
static DWORD g_AeExtStart = AE_OLD;   // count at which allocation jumps to AE_EXT
static DWORD g_AeExt = AE_EXT;
static DWORD g_AeCap;                 // exclusive id bound (= record table size)
static DWORD g_AeExtra;               // extended files
// NIBBLE (2026-10-24): anim set KEYS occupy 0x2820..0x7FA0, always multiples of 16 (logged 10-24, 139 distinct, none
// odd). Extended file n uses the n-th id >= AE_EXT that is NOT a multiple of 16, so file ids never equal a key.
static const DWORD AE_EXTMAX = (AE_IDMAX - AE_EXT) / 16 * 15;    // 21120 extended files fit below 0x8000
static DWORD AeId(DWORD n) { return AE_EXT + n / 15 * 16 + n % 15 + 1; }
static DWORD AeFilesBelow(DWORD c) { return c <= AE_EXT ? 0 : (c - AE_EXT) - (c - AE_EXT + 15) / 16; }
static BYTE* g_AeRec;
static BYTE* g_AeSlots;
static DWORD g_AeS;

// ---- caves -------------------------------------------------------------------------------------------------------
static DWORD r_A1 = 0x0049A1D8, r_A2 = 0x0049A661, r_A3 = 0x004B610C;
static DWORD r_D1File = 0x0049B3AF, r_D1Other = 0x0049B3ED, r_D2Cont = 0x0049E48D, r_D2Skip = 0x0049E4C3;

// mov eax, [count] / cmp eax, cap  (inline allocators 1 and 2)
static void __declspec(naked) CaveAlloc1()
{
    __asm {
        mov eax, dword ptr ds:[0x06315C78]
        cmp eax, g_AeExtStart
        jne ext
        mov eax, g_AeExt
        mov dword ptr ds:[0x06315C78], eax
    ext:
        cmp eax, g_AeExt                       // extended ids skip the multiples of 16 (anim set keys)
        jb done
        test al, 15
        jnz done
        inc eax
        mov dword ptr ds:[0x06315C78], eax
    done:
        cmp eax, g_AeCap
        jmp dword ptr [r_A1]
    }
}
static void __declspec(naked) CaveAlloc2()
{
    __asm {
        mov eax, dword ptr ds:[0x06315C78]
        cmp eax, g_AeExtStart
        jne ext
        mov eax, g_AeExt
        mov dword ptr ds:[0x06315C78], eax
    ext:
        cmp eax, g_AeExt                       // extended ids skip the multiples of 16 (anim set keys)
        jb done
        test al, 15
        jnz done
        inc eax
        mov dword ptr ds:[0x06315C78], eax
    done:
        cmp eax, g_AeCap
        jmp dword ptr [r_A2]
    }
}
// FUN_004B6100: mov ecx, [count] / cmp ecx, cap
static void __declspec(naked) CaveAlloc3()
{
    __asm {
        mov ecx, dword ptr ds:[0x06315C78]
        cmp ecx, g_AeExtStart
        jne ext
        mov ecx, g_AeExt
        mov dword ptr ds:[0x06315C78], ecx
    ext:
        cmp ecx, g_AeExt                       // extended ids skip the multiples of 16 (anim set keys)
        jb done
        test cl, 15
        jnz done
        inc ecx
        mov dword ptr ds:[0x06315C78], ecx
    done:
        cmp ecx, g_AeCap
        jmp dword ptr [r_A3]
    }
}
// KEYS (2026-10-24): an id of 7603 and up that isn't a special is an anim set entry KEY (entry +4, any value). Up to
// 10-24 the decoders took every id in AE_EXT..CAP as a file -> a key in 10240..21271 played an empty file record (player
// slides on weapon switch / start moving, then a sped-up anim; happened with the file count < 7500, i.e. no extended id
// allocated at all). Now only ids below the live count (= allocated) are files; everything else keeps the vanilla key
// path. Ids that land in AE_EXT..IDMAX but are NOT allocated are logged ("anim ext key ids") with their caller, so the
// extended range can be moved clear of real keys.
// statistics of the key ids seen in AE_EXT..IDMAX (logged when they change): lowest, highest, distinct (bitmap),
// distinct ones that are NOT multiples of 16 (10-24: the first 64 were all 0x2800 + 16k), plus the first callers
static DWORD g_KeyBits[(0x8000 - 0x2800) / 32];
static volatile LONG g_KeyDistinct, g_KeyOdd, g_KeyMin = 0x7FFFFFFF, g_KeyMax;
static DWORD g_KeyFrom[8];
static void __stdcall NoteKey(DWORD id, DWORD from)
{
    DWORD i = id - 0x2800, bit = 1u << (i & 31);
    if (g_KeyBits[i >> 5] & bit) return;
    if (InterlockedOr((volatile LONG*)&g_KeyBits[i >> 5], (LONG)bit) & bit) return;
    InterlockedIncrement(&g_KeyDistinct);
    if (id & 15) InterlockedIncrement(&g_KeyOdd);
    for (LONG m = g_KeyMin; (LONG)id < m && InterlockedCompareExchange(&g_KeyMin, (LONG)id, m) != m; m = g_KeyMin) {}
    for (LONG m = g_KeyMax; (LONG)id > m && InterlockedCompareExchange(&g_KeyMax, (LONG)id, m) != m; m = g_KeyMax) {}
    for (int k = 0; k < 8; k++)
        if (g_KeyFrom[k] == from) break;
        else if (!g_KeyFrom[k]) { g_KeyFrom[k] = from; break; }
}
static LONG g_KeyLoggedN = -1;
static bool KeyUsage(DWORD& used, DWORD& cap)
{
    LONG n = g_KeyDistinct;
    if (n != g_KeyLoggedN && n)
    {
        g_KeyLoggedN = n;
        Log("anim ext keys: %d distinct ids in 0x2800..0x7FFF, lowest %d (0x%X), highest %d (0x%X), %d not a multiple of 16;"
            " callers %08X %08X %08X %08X %08X %08X", n, g_KeyMin, g_KeyMin, g_KeyMax, g_KeyMax, g_KeyOdd, g_KeyFrom[0],
            g_KeyFrom[1], g_KeyFrom[2], g_KeyFrom[3], g_KeyFrom[4], g_KeyFrom[5]);
    }
    used = (DWORD)n;
    cap = 0x8000 - 0x2800;
    return true;
}
// FUN_0049B390: cmp edi, 7500 / jge other kinds; [esp+0x10] = FUN_0049B390's return address
static void __declspec(naked) CaveDecode1()
{
    __asm {
        cmp edi, 0x1D4C
        jl file
        cmp edi, g_AeExt
        jl other
        cmp edi, 0x8000                       // AE_IDMAX
        jge other
        cmp edi, dword ptr ds:[0x06315C78]
        jge key
        test edi, 15
        jnz file
    key:
        pushad
        push dword ptr [esp + 0x30]
        push edi
        call NoteKey
        popad
    other:
        cmp edi, 0x1D4C                       // flags as the original "cmp edi, 7500 / jge" left them
        jmp dword ptr [r_D1Other]
    file:
        jmp dword ptr [r_D1File]
    }
}
// 0x0049E485: cmp ebx, 7500 / jge skip
static void __declspec(naked) CaveDecode2()
{
    __asm {
        cmp ebx, 0x1D4C
        jl cont
        cmp ebx, g_AeExt
        jl skip
        cmp ebx, dword ptr ds:[0x06315C78]
        jge skip
        test ebx, 15
        jz skip
    cont:
        jmp dword ptr [r_D2Cont]
    skip:
        jmp dword ptr [r_D2Skip]
    }
}

// first record with +4 == 0 among ids 0..ExtStart-1 and AE_EXT..CAP-1, else -1 (ecx / edx kept for the callers)
static DWORD __stdcall AeFindFree()
{
    for (DWORD i = 0; i < g_AeExtStart; i++)
        if (!*(DWORD*)(g_AeRec + AE_SIZE * i + 4)) return i;
    for (DWORD i = AE_EXT; i < g_AeCap; i++)
        if ((i & 15) && !*(DWORD*)(g_AeRec + AE_SIZE * i + 4)) return i;
    return 0xFFFFFFFF;
}
static DWORD r_S1 = 0x0049A1E2, r_S2 = 0x0049A66B;
static void __declspec(naked) CaveScan1()   // edi = index -> 0x0049A1E2 (cmp edi, -1 / jne found / not found)
{
    __asm {
        push ecx
        push edx
        call AeFindFree
        pop edx
        pop ecx
        mov edi, eax
        jmp dword ptr [r_S1]
    }
}
static void __declspec(naked) CaveScan2()   // esi = index -> 0x0049A66B
{
    __asm {
        push ecx
        push edx
        call AeFindFree
        pop edx
        pop ecx
        mov esi, eax
        jmp dword ptr [r_S2]
    }
}
static void __declspec(naked) CaveScan3()   // FUN_004B6100's tail: eax = index, ret
{
    __asm {
        push ecx
        push edx
        call AeFindFree
        pop edx
        pop ecx
        ret
    }
}
static const BYTE B_S1[] = {0x33, 0xFF, 0xB8, 0x44, 0xE4, 0x47, 0x06};   // xor edi, edi / mov eax, 0x0647E444
static const BYTE B_S2[] = {0x33, 0xF6, 0xB8, 0x44, 0xE4, 0x47, 0x06};   // xor esi, esi / mov eax, 0x0647E444
static const BYTE B_S3[] = {0x33, 0xC0, 0xB9, 0x44, 0xE4, 0x47, 0x06};   // xor eax, eax / mov ecx, 0x0647E444

static const BYTE B_A1[] = {0xA1, 0x78, 0x5C, 0x31, 0x06, 0x3D, 0x4C, 0x1D, 0x00, 0x00};
static const BYTE B_A3[] = {0x8B, 0x0D, 0x78, 0x5C, 0x31, 0x06, 0x81, 0xF9, 0x4C, 0x1D, 0x00, 0x00};
static const BYTE B_D1[] = {0x81, 0xFF, 0x4C, 0x1D, 0x00, 0x00, 0x7D, 0x3E};
static const BYTE B_D2[] = {0x81, 0xFB, 0x4C, 0x1D, 0x00, 0x00, 0x7D, 0x36};

// ---- the moved tables ----------------------------------------------------------------------------------------------
static bool DivMagicX(DWORD d, DWORD& m, BYTE& sh)
{
    for (BYTE s = 0; s <= 16; s++)
    {
        unsigned long long p = 1ull << (32 + s), mm = (p + d - 1) / d;
        if (mm > 0xFFFFFFFFull) continue;
        if (mm * d - p <= (1ull << s)) { m = (DWORD)mm; sh = s; return true; }
    }
    return false;
}
// FREE_SCAN (2026-10-22): with every id taken the allocators reuse the first record whose +4 (name hash) is 0 --
// three inline scans 0..CAP (0x0049A1EB / 0x0049A674 / 0x004B6118) that would hand out the zeroed gap ids 7500..
// (= actions; seen: table FULL at runtime 10-21 23:06). They are replaced by AeFindFree (real ids only); their record
// operands are inside the bypassed loops (a 7-byte jmp at each start; nothing else jumps into them), so the site
// table leaves them alone.
static bool InFreeScan(DWORD at)
{
    return (at >= 0x0049A1EB && at < 0x0049A207) || (at >= 0x0049A674 && at < 0x0049A695) || (at >= 0x004B6118 && at < 0x004B6135);
}
static bool SiteMoved(const AnimFileSite& s)
{
    if (InFreeScan(s.at)) return false;
    if (s.kind == F_POOL8) return false;                                  // trigger list pool: animprops.cpp
    if (s.kind == F_N)                                                    // caps: only the reset loop count here
        return s.at == 0x004A8176;
    return true;
}
static DWORD SiteVal(const AnimFileSite& s, DWORD magic, BYTE shift)
{
    switch (s.kind)
    {
    case F_REC: return (DWORD)g_AeRec + (s.old - AE_REC);
    case F_REC_END: return (DWORD)g_AeRec + AE_SIZE * g_AeCap + 4;
    case F_SLOT: return (DWORD)g_AeSlots;
    case F_N: return g_AeCap;
    case F_RECBYTES: return AE_SIZE * g_AeCap;
    case F_SLOTBYTES: return 4 * g_AeS;
    case F_S: return g_AeS;
    case F_MAGIC: return magic;
    case F_SHIFT8: return shift;
    }
    return s.old;
}

static bool AeUsage(DWORD& used, DWORD& cap)
{
    DWORD c = Read32(AE_COUNT);
    used = c > g_AeExtStart ? g_AeExtStart + AeFilesBelow(c) : c;   // real files: no gap, no key ids
    cap = g_AeExtStart + g_AeExtra;
    return c != 0;
}

// (re)builds the record / slot tables for `extra` extended ids and points every site at them; the old tables (if any)
// are freed. Only while no file is allocated (count 0). Returns the number of sites written, 0 = allocation failed.
static DWORD AeBuild(DWORD extra)
{
    if (extra > AE_EXTMAX) extra = AE_EXTMAX;
    if (!extra) extra = 1;
    DWORD cap = AeId(extra - 1) + 1, slotsN = 2 * (g_AeExtStart + extra), magic = 0;
    BYTE shift = 0;
    while (!DivMagicX(slotsN, magic, shift)) slotsN++;
    BYTE* rec = TableAlloc(AE_SIZE * cap + 0x1000, AE_SIZE);
    BYTE* slots = TableAlloc(4 * slotsN, 4);
    if (!rec || !slots)
    {
        if (rec) TableFree(rec);
        if (slots) TableFree(slots);
        return 0;
    }
    memset(slots, 0xFF, 4 * slotsN);
    // gap records stay ZEROED = what a freed record looks like (a state the game handles). 10-21's GAP_USED marked
    // them +4 = 0xFFFFFFFF instead -- a state vanilla never has -- and cutscene loads hung (10-22 A/B). The free-record
    // scans skip the gap instead (FREE_SCAN below).
    BYTE *oldRec = g_AeRec, *oldSlots = g_AeSlots;
    g_AeRec = rec;
    g_AeSlots = slots;
    g_AeCap = cap;
    g_AeExtra = extra;
    g_AeS = slotsN;
    DWORD sites = 0;
    for (const AnimFileSite& s : ANIMFILE_SITES)
    {
        if (!SiteMoved(s)) continue;
        if (s.kind == F_SHIFT8) Write8(s.at, (BYTE)SiteVal(s, magic, shift));
        else Write32(s.at, SiteVal(s, magic, shift));
        sites++;
    }
    if (oldRec) TableFree(oldRec);
    if (oldSlots) TableFree(oldSlots);
    return sites;
}

// [Auto] "animation files" (2026-10-22; loader: every distinct .anim_pc the game can stream = pack entries + asm
// primitives; the table fills at runtime as anims stream in, 6494 at boot -> 8000 FULL in 3 min on 10-21): rebuilds
// the tables bigger while no file is allocated; animprops.cpp raises the properties to the same total.
void AnimPropsFilesGrown(DWORD files);
static DWORD AeFiles() { return g_AeCap ? g_AeExtStart + g_AeExtra : 0; }
static DWORD AeGrow(DWORD want)
{
    DWORD have = AeFiles();
    if (want <= have || Read32(AE_COUNT)) return have;
    DWORD extra = want - g_AeExtStart;
    if (!AeBuild(extra)) return have;
    Log("  animation files: grown to %u (ids %u..%u, records 0x%08X, hash slots %u)", AeFiles(), AE_EXT, g_AeCap - 1,
        (DWORD)g_AeRec, g_AeS);
    AnimPropsFilesGrown(AeFiles());
    return AeFiles();
}

// returns true when the file tables were extended (animprops.cpp then raises the properties to the same total)
bool InstallAnimExt(DWORD& totalFiles)
{
    DWORD want = (DWORD)IniInt("Anim", "AnimFiles", AE_OLD);
    if (want <= AE_OLD)
    {
        Log("  animation files: vanilla %u (no extended ids)", AE_OLD);
        return false;
    }
    DWORD extra = want - AE_OLD;
    if (extra > AE_EXTMAX) extra = AE_EXTMAX;
    for (const AnimFileSite& s : ANIMFILE_SITES)
        if ((s.kind == F_SHIFT8 ? Read8(s.at) : Read32(s.at)) != s.old && s.kind != F_POOL8 && s.at != 0x004B6B19)
        {
            Log("  animation files: operand 0x%08X = 0x%08X, expected 0x%08X -- NOT extended", s.at, Read32(s.at), s.old);
            return false;
        }
    if (!Matches(0x0049A1CE, B_A1, sizeof B_A1) || !Matches(0x0049A657, B_A1, sizeof B_A1)
        || !Matches(0x004B6100, B_A3, sizeof B_A3) || !Matches(0x0049B3A7, B_D1, sizeof B_D1) || !Matches(0x0049E485, B_D2, sizeof B_D2)
        || !Matches(0x0049A1EB, B_S1, sizeof B_S1) || !Matches(0x0049A674, B_S2, sizeof B_S2) || !Matches(0x004B6118, B_S3, sizeof B_S3))
    {
        Log("  animation files: unexpected allocator / decoder bytes -- NOT extended");
        return false;
    }
    if (Read32(AE_COUNT))
    {
        Log("  animation files: already in use (%u) -- NOT extended", Read32(AE_COUNT));
        return false;
    }
    DWORD sites = AeBuild(extra);
    if (!sites)
    {
        Log("  animation files: could not allocate -- NOT extended");
        return false;
    }
    WriteJmp(0x0049A1CE, (const void*)CaveAlloc1, sizeof B_A1);
    WriteJmp(0x0049A657, (const void*)CaveAlloc2, sizeof B_A1);
    WriteJmp(0x004B6100, (const void*)CaveAlloc3, sizeof B_A3);
    WriteJmp(0x0049B3A7, (const void*)CaveDecode1, sizeof B_D1);
    WriteJmp(0x0049E485, (const void*)CaveDecode2, sizeof B_D2);
    WriteJmp(0x0049A1EB, (const void*)CaveScan1, sizeof B_S1);
    WriteJmp(0x0049A674, (const void*)CaveScan2, sizeof B_S2);
    WriteJmp(0x004B6118, (const void*)CaveScan3, sizeof B_S3);
    AddUsage("animation files", AeUsage);
    AddUsage("anim ext key ids", KeyUsage);
    AddAuto("animation files", AeGrow, AeFiles, AE_OLD + AE_EXTMAX);
    totalFiles = AE_OLD + extra;
    Log("  animation files: EXTENDED (experimental): ids 0..%u + %u..%u = %u files (gap %u..%u never allocated); records"
        " 0x%08X, hash slots %u at 0x%08X; %u sites + 8 caves", AE_OLD - 1, AE_EXT, g_AeCap - 1, totalFiles, AE_OLD,
        AE_EXT - 1, (DWORD)g_AeRec, g_AeS, (DWORD)g_AeSlots, sites);
    return true;
}
