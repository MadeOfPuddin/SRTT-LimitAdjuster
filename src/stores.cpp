// stores.cpp -- store preview cameras (item_cust_cameras.xtbl, 2026-10-11)
//
// item_cust_cameras.xtbl is parsed by FUN_0080A600(table, xtbl, &rows, max rows) (called from
// FUN_0080A900 at load and FUN_0080A930, the console's table refresh) into ONE fixed row at
// 0x056D28F8: 46 (0x2E) views x 0x3C {+0 distance, +4 cam_heading, +8 subj_heading, +0xC pitch,
// +0x10 height, +0x14 FOV, +0x18 snap, SD copy at +0x1C, name hash +0x38}, view count at +0xAC8
// (0x056D33C0), row name hash at +0xACC; row stride 0xAD0. Only HD views count (a <standard_def>
// view fills the SD half of its HD view). The 47th HD view makes the parser give up (returns
// false, every later view lost). Vanilla uses 42 HD, so four added weapons fill it.
// The readers (FUN_0080AA10 / FUN_0080ADA0 area: "weapon default" lookup by name hash) scan
// [0, count) of 0x056D28F8 with the count read from 0x056D33C0.
// The same parser also fills two other camera tables (0x056D3690 and the dynamic 0xA0-row one
// at 0x00A99E7A) with the 0xAD0 layout, so it is NOT patched: item_cust_cameras gets a COPY of it
// (0x2FB bytes, only CALL rel32s leave it -> relocated, every jump is internal) whose limit
// operands use the new size, and its two calls are pointed at the copy. The limit compare
// "cmp dword [ebp+0xAC8], 0x2E" (imm8) becomes "cmp byte [ebp+N*0x3C], N" in the copy: count
// never passes N, so the low byte equals N exactly when the row is full -> max 255 views.
// The table moves to a buffer of [Stores] CameraViews views (+ count + row hash). The exe's
// static initialiser 0x00FFD3A0 (invalid hashes into the old row) is not touched; the parser
// writes every hash it reads, the readers only look at [0, count).
// Other mods find the table through *(DWORD*)0x0080AA51, its count through *(DWORD*)0x0080AA42.

#include "common.h"

static const DWORD CAM_OLD_BASE = 0x056D28F8, CAM_VIEW = 0x3C, CAM_OLD = 0x2E, CAM_MAX = 255;
static const DWORD CAM_OLD_COUNT = CAM_OLD_BASE + 0xAC8;
static const DWORD FN_PARSE = 0x0080A600, PARSE_LEN = 0x2FB;
static const DWORD CALLS_PARSE[] = { 0x0080A91C, 0x0080A966 };   // item_cust_cameras load / refresh

// table base pushes + reader bases (moved with the table) and the readers' count operands
static const Op CAM_BASE_OPS[] = { {0x0080A918, CAM_OLD_BASE}, {0x0080A962, CAM_OLD_BASE},
                                   {0x0080AA51, CAM_OLD_BASE}, {0x0080ADD5, CAM_OLD_BASE} };
static const Op CAM_COUNT_OPS[] = { {0x0080AA42, CAM_OLD_COUNT}, {0x0080ADC6, CAM_OLD_COUNT} };

// the parser's CALL rel32s (offsets into FUN_0080A600); everything else in it is position-free
static const WORD PARSE_CALLS[] = { 0x036, 0x076, 0x08B, 0x09E, 0x0AD, 0x0D6, 0x105, 0x11A, 0x14B, 0x15F,
                                    0x190, 0x19F, 0x1AE, 0x1BD, 0x1CC, 0x1DB, 0x1ED, 0x24A, 0x27E, 0x29A,
                                    0x2AE, 0x2BC, 0x2D0, 0x2DE, 0x2F2 };
// limit operands in the parser: {offset of the instruction, its vanilla bytes}
struct Site { WORD off; BYTE len; BYTE b[7]; };
static const Site S_STRIDE = { 0x05F, 6, {0x69, 0xED, 0xD0, 0x0A, 0x00, 0x00} };          // imul ebp,ebp,0xAD0
static const Site S_HASH   = { 0x098, 6, {0x89, 0x85, 0xCC, 0x0A, 0x00, 0x00} };          // mov [ebp+0xACC],eax
static const Site S_CLEAR  = { 0x0B7, 6, {0xC7, 0x85, 0xC8, 0x0A, 0x00, 0x00} };          // mov [ebp+0xAC8],0
static const Site S_FULL   = { 0x0EB, 7, {0x83, 0xBD, 0xC8, 0x0A, 0x00, 0x00, 0x2E} };    // cmp [ebp+0xAC8],0x2E
static const Site S_COUNTS[] = {
    { 0x11F, 6, {0x8B, 0x85, 0xC8, 0x0A, 0x00, 0x00} },   // mov eax,[ebp+0xAC8]
    { 0x13E, 6, {0x3B, 0x8D, 0xC8, 0x0A, 0x00, 0x00} },   // cmp ecx,[ebp+0xAC8]
    { 0x25B, 6, {0xFF, 0x85, 0xC8, 0x0A, 0x00, 0x00} },   // inc [ebp+0xAC8]
};

static BYTE* g_CamTable;
static DWORD g_CamViews;
static BYTE* g_Parse;

static bool SiteOk(const Site& s) { return Matches(FN_PARSE + s.off, s.b, s.len); }

static bool CamUsage(DWORD& used, DWORD& cap)
{
    cap = g_CamViews ? g_CamViews : CAM_OLD;
    used = Read32(g_CamViews ? (DWORD)g_CamTable + g_CamViews * CAM_VIEW : CAM_OLD_COUNT);
    return used != 0;
}

// FUN_0080A600 itself is never patched; both copies are made from it
static bool ParserIntact(const char* what)
{
    for (WORD o : PARSE_CALLS)
        if (Read8(FN_PARSE + o) != 0xE8)
        {
            Log("  %s: parser call +0x%03X not found -- NOT raised", what, o);
            return false;
        }
    bool ok = SiteOk(S_STRIDE) && SiteOk(S_HASH) && SiteOk(S_CLEAR) && SiteOk(S_FULL);
    for (const Site& s : S_COUNTS) ok = ok && SiteOk(s);
    // the parser's last instruction: ret (0xC3) at +0x2FA
    if (!ok || Read8(FN_PARSE + PARSE_LEN - 1) != 0xC3)
    {
        Log("  %s: parser FUN_0080A600 differs from vanilla -- NOT raised", what);
        return false;
    }
    return true;
}

static bool CheckCode()
{
    for (DWORD c : CALLS_PARSE)
        if (Read8(c) != 0xE8 || c + 5 + Read32(c + 1) != FN_PARSE)
        {
            Log("  store cameras: unexpected code at %08X -- NOT raised", c);
            return false;
        }
    if (!ParserIntact("store cameras")) return false;
    return CheckOps("store cameras", CAM_BASE_OPS, COUNT(CAM_BASE_OPS))
        && CheckOps("store cameras", CAM_COUNT_OPS, COUNT(CAM_COUNT_OPS));
}

// the copy's limit operands for n views (row = n views, count, row hash)
static void SetParserSize(BYTE* p, DWORD n)
{
    DWORD count = n * CAM_VIEW;
    *(DWORD*)(p + S_STRIDE.off + 2) = count + 8;
    *(DWORD*)(p + S_HASH.off + 2) = count + 4;
    *(DWORD*)(p + S_CLEAR.off + 2) = count;
    for (const Site& s : S_COUNTS) *(DWORD*)(p + s.off + 2) = count;
    p[S_FULL.off] = 0x80;                       // cmp dword .., imm8  ->  cmp byte .., imm8
    *(DWORD*)(p + S_FULL.off + 2) = count;
    p[S_FULL.off + 6] = (BYTE)n;
}

// copy of FUN_0080A600 with the CALLs relocated and the limit operands for n views
static BYTE* BuildParser(DWORD n)
{
    BYTE* p = (BYTE*)VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!p) return nullptr;
    memcpy(p, (void*)FN_PARSE, PARSE_LEN);
    for (WORD o : PARSE_CALLS)
    {
        DWORD target = FN_PARSE + o + 5 + Read32(FN_PARSE + o + 1);
        *(DWORD*)(p + o + 1) = target - ((DWORD)p + o + 5);
    }
    SetParserSize(p, n);
    DWORD old;
    VirtualProtect(p, 0x1000, PAGE_EXECUTE_READ, &old);
    FlushInstructionCache(GetCurrentProcess(), p, PARSE_LEN);
    return p;
}

// [Auto]: the table always has room for CAM_MAX views; growing moves the count / row hash slots
// (at views * 0x3C), so it is only done before item_cust_cameras is parsed (count still 0)
static DWORD CamCap() { return g_CamViews ? g_CamViews : CAM_OLD; }
static DWORD CamGrow(DWORD want)
{
    if (!g_CamViews || want <= g_CamViews) return CamCap();
    if (want > CAM_MAX) want = CAM_MAX;
    DWORD oldCount = (DWORD)g_CamTable + g_CamViews * CAM_VIEW;
    if (Read32(oldCount) != 0 || Read32(oldCount + 4) != 0) return g_CamViews;
    DWORD old;
    if (!VirtualProtect(g_Parse, 0x1000, PAGE_READWRITE, &old)) return g_CamViews;
    SetParserSize(g_Parse, want);
    VirtualProtect(g_Parse, 0x1000, PAGE_EXECUTE_READ, &old);
    FlushInstructionCache(GetCurrentProcess(), g_Parse, PARSE_LEN);
    for (const Op& o : CAM_COUNT_OPS) Write32(o.at, (DWORD)g_CamTable + want * CAM_VIEW);
    g_CamViews = want;
    return want;
}

static void InstallStoreCameras()
{
    DWORD n = (DWORD)IniInt("Stores", "CameraViews", 255);
    if (n > CAM_MAX) n = CAM_MAX;
    AddUsage("store camera views", CamUsage);
    if (n <= CAM_OLD)
    {
        Log("  store cameras: vanilla %u views", CAM_OLD);
        return;
    }
    if (!CheckCode()) return;
    if (!(g_CamTable = TableAlloc(CAM_MAX * CAM_VIEW + 8, CAM_VIEW)))
    {
        Log("  store cameras: could not allocate %u bytes -- NOT raised", CAM_MAX * CAM_VIEW + 8);
        return;
    }
    if (!(g_Parse = BuildParser(n)))
    {
        TableFree(g_CamTable);
        g_CamTable = nullptr;
        Log("  store cameras: could not allocate the parser copy -- NOT raised");
        return;
    }
    g_CamViews = n;
    MoveOps(CAM_BASE_OPS, COUNT(CAM_BASE_OPS), CAM_OLD_BASE, (DWORD)g_CamTable);
    for (const Op& o : CAM_COUNT_OPS) Write32(o.at, (DWORD)g_CamTable + n * CAM_VIEW);
    for (DWORD c : CALLS_PARSE) Write32(c + 1, (DWORD)g_Parse - (c + 5));
    AddAuto("store camera views", CamGrow, CamCap, CAM_MAX);
    Log("  store cameras: %u -> %u views at 0x%08X (parser copy at 0x%08X, %u operands, %u calls)", CAM_OLD, n,
        (DWORD)g_CamTable, (DWORD)g_Parse, (unsigned)(COUNT(CAM_BASE_OPS) + COUNT(CAM_COUNT_OPS)),
        (unsigned)COUNT(CALLS_PARSE));
}

// ---- vehicle tuning cameras (vehicle_cust_cameras_new.xtbl, 2026-10-11) -------------------------
// FUN_00A99E20 (via the thunk 0x00A99F80, loaded on demand) gets a 0x6C200 arena from the common
// page pool ("vehicle_customization_camera_data", push 0x00A99E20), takes 0x6C200 from it
// (push 0x00A99E46) into *(0x05BBAA10) and parses the table with FUN_0080A600(table, xtbl,
// &rows 0x05BBAA14, 0xA0 max rows) (push 0x00A99E69, call 0x00A99E7A): 160 sets x 0xAD0 rows of
// 46 HD views each (SD views take no slot). FUN_00A99FD0 finds a vehicle's set by
// row hash (+0xACC, stride 0xAD0) and its two callers FUN_00A9A080 / FUN_00A9A420 loop the views
// up to the count at +0xAC8. Vanilla has 96 sets;
// mods can bring the fullest one to 40 HD. Raised: the call goes to a second parser copy sized for VehicleCameraViews,
// the rows / arena sizes for VehicleCameraSets, and the 9 row offsets of the lookup and the loops.
// [Auto] grows both while the table isn't loaded (*(0x05BBAA10) == 0). FUN_00A99EC0 releases it.
// The arena comes from the common page pool, so the defaults stay small (56 views: +96 KB).
static const DWORD VCAM_SIZE1 = 0x00A99E20, VCAM_SIZE2 = 0x00A99E46, VCAM_ROWS_PUSH = 0x00A99E69, VCAM_CALL = 0x00A99E7A;
static const DWORD VCAM_TABLE = 0x05BBAA10, VCAM_ROWS = 0x05BBAA14;
static const DWORD VCAM_OLD_SETS = 0xA0, VCAM_MAX_SETS = 1024;
struct RowSite { DWORD at; BYTE len; BYTE b[7]; int kind; };   // kind 0 count +0xAC8, 1 hash +0xACC, 2 row size 0xAD0
static const RowSite VCAM_SITES[] = {
    {0x00A9A008, 6, {0x8D, 0x8F, 0xCC, 0x0A, 0x00, 0x00}, 1},          // lea ecx,[edi+0xACC]
    {0x00A9A015, 6, {0x81, 0xC1, 0xD0, 0x0A, 0x00, 0x00}, 2},          // add ecx,0xAD0
    {0x00A9A047, 6, {0x8D, 0x8F, 0xCC, 0x0A, 0x00, 0x00}, 1},
    {0x00A9A055, 6, {0x81, 0xC1, 0xD0, 0x0A, 0x00, 0x00}, 2},
    {0x00A9A065, 6, {0x69, 0xC0, 0xD0, 0x0A, 0x00, 0x00}, 2},          // imul eax,eax,0xAD0
    {0x00A9A0C3, 7, {0x83, 0xB8, 0xC8, 0x0A, 0x00, 0x00, 0x00}, 0},    // cmp dword [eax+0xAC8],0
    {0x00A9A3C1, 6, {0x3B, 0x88, 0xC8, 0x0A, 0x00, 0x00}, 0},          // cmp ecx,[eax+0xAC8]
    {0x00A9A46A, 7, {0x83, 0xB8, 0xC8, 0x0A, 0x00, 0x00, 0x00}, 0},
    {0x00A9A647, 6, {0x3B, 0x88, 0xC8, 0x0A, 0x00, 0x00}, 0},
};
static const BYTE BYTES_VCAM_SIZE[] = {0x68, 0x00, 0xC2, 0x06, 0x00};
static const BYTE BYTES_VCAM_ROWS[] = {0x68, 0xA0, 0x00, 0x00, 0x00};

static BYTE* g_VParse;
static DWORD g_VViews, g_VSets;     // 0 = not raised

static DWORD VRow(DWORD views) { return views * CAM_VIEW + 8; }

// every size-dependent operand for `views` per set and `sets` rows
static void VcamApply(DWORD views, DWORD sets)
{
    DWORD old;
    VirtualProtect(g_VParse, 0x1000, PAGE_READWRITE, &old);
    SetParserSize(g_VParse, views);
    VirtualProtect(g_VParse, 0x1000, PAGE_EXECUTE_READ, &old);
    FlushInstructionCache(GetCurrentProcess(), g_VParse, PARSE_LEN);
    DWORD count = views * CAM_VIEW, row = VRow(views);
    for (const RowSite& r : VCAM_SITES)
        Write32(r.at + 2, r.kind == 0 ? count : r.kind == 1 ? count + 4 : row);
    Write32(VCAM_SIZE1 + 1, sets * row);
    Write32(VCAM_SIZE2 + 1, sets * row);
    Write32(VCAM_ROWS_PUSH + 1, sets);
    g_VViews = views;
    g_VSets = sets;
}

static bool VcamSetsUsage(DWORD& used, DWORD& cap)
{
    if (!Read32(VCAM_TABLE)) return false;
    used = Read32(VCAM_ROWS);
    cap = g_VSets ? g_VSets : VCAM_OLD_SETS;
    return true;
}
static bool VcamViewsUsage(DWORD& used, DWORD& cap)
{
    DWORD t = Read32(VCAM_TABLE), n = Read32(VCAM_ROWS);
    DWORD views = g_VViews ? g_VViews : CAM_OLD;
    if (!t || !n) return false;
    used = 0;
    for (DWORD i = 0; i < n; i++)
    {
        DWORD c = Read32(t + i * VRow(views) + views * CAM_VIEW);
        if (c > used) used = c;
    }
    cap = views;
    return true;
}

static DWORD VcamViewsCap() { return g_VViews; }
static DWORD VcamSetsCap() { return g_VSets; }
static DWORD VcamViewsGrow(DWORD want)
{
    if (want <= g_VViews || Read32(VCAM_TABLE)) return g_VViews;
    VcamApply(want > CAM_MAX ? CAM_MAX : want, g_VSets);
    return g_VViews;
}
static DWORD VcamSetsGrow(DWORD want)
{
    if (want <= g_VSets || Read32(VCAM_TABLE)) return g_VSets;
    VcamApply(g_VViews, want > VCAM_MAX_SETS ? VCAM_MAX_SETS : want);
    return g_VSets;
}

static void InstallVehicleCameras()
{
    DWORD views = (DWORD)IniInt("Stores", "VehicleCameraViews", 56);
    DWORD sets = (DWORD)IniInt("Stores", "VehicleCameraSets", 160);
    if (views < CAM_OLD) views = CAM_OLD;
    if (views > CAM_MAX) views = CAM_MAX;
    if (sets < VCAM_OLD_SETS) sets = VCAM_OLD_SETS;
    if (sets > VCAM_MAX_SETS) sets = VCAM_MAX_SETS;
    AddUsage("vehicle camera sets", VcamSetsUsage);
    AddUsage("vehicle camera views (fullest set)", VcamViewsUsage);
    if (Read8(VCAM_CALL) != 0xE8 || VCAM_CALL + 5 + Read32(VCAM_CALL + 1) != FN_PARSE
        || !Matches(VCAM_SIZE1, BYTES_VCAM_SIZE, 5) || !Matches(VCAM_SIZE2, BYTES_VCAM_SIZE, 5)
        || !Matches(VCAM_ROWS_PUSH, BYTES_VCAM_ROWS, 5))
    {
        Log("  vehicle cameras: unexpected code at 0x%08X..0x%08X -- NOT raised", VCAM_SIZE1, VCAM_CALL);
        return;
    }
    for (const RowSite& r : VCAM_SITES)
        if (!Matches(r.at, r.b, r.len))
        {
            Log("  vehicle cameras: unexpected bytes at 0x%08X -- NOT raised", r.at);
            return;
        }
    if (!ParserIntact("vehicle cameras")) return;
    if (Read32(VCAM_TABLE) != 0)
    {
        Log("  vehicle cameras: table already loaded -- NOT raised");
        return;
    }
    if (!(g_VParse = BuildParser(views)))
    {
        Log("  vehicle cameras: could not allocate the parser copy -- NOT raised");
        return;
    }
    VcamApply(views, sets);
    Write32(VCAM_CALL + 1, (DWORD)g_VParse - (VCAM_CALL + 5));
    AddAuto("vehicle camera views", VcamViewsGrow, VcamViewsCap, CAM_MAX);
    AddAuto("vehicle camera sets", VcamSetsGrow, VcamSetsCap, VCAM_MAX_SETS);
    Log("  vehicle cameras: %u -> %u sets, %u -> %u views per set (parser copy at 0x%08X, %u row operands, arena %u KB)",
        VCAM_OLD_SETS, sets, CAM_OLD, views, (DWORD)g_VParse, (unsigned)COUNT(VCAM_SITES), sets * VRow(views) / 1024);
}

void InstallStores()
{
    InstallStoreCameras();
    InstallVehicleCameras();
}
