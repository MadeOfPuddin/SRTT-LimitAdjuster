// selftest_inject.cpp -- offline check of LimitAdjuster (not shipped).
//
// selftest_run.exe starts a COPY of SaintsRowTheThird_DX11.exe suspended in a run folder (no ASI
// loader), so Windows maps the real image at 0x00400000 and the game's own code never starts. A
// remote thread loads this DLL; its test thread loads the modules listed in <run>\modules.txt
// (in order, from the run folder, each with its own ini there), then by <run>\mode.txt:
//   test  -- runs the game's own functions against the moved / raised structures 
//            (unlockables, sound banks, added vehicles, ...)
//   dump  -- writes the code + data image 0x00401000..0x01020000 to <run>\image.bin (compared by
//            compare_images.py: old ASIs vs adjuster must change the same bytes)
// Output: <run>\selftest.log; exit code 0 = ok.

#include <windows.h>
#include <utility>
#include <cmath>
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <cstddef>
#include <cstdlib>
#include <initializer_list>

static char g_Run[MAX_PATH];
static FILE* g_Out;
static int g_Fail;

static void Out(const char* fmt, ...)
{
    va_list a; va_start(a, fmt); vfprintf(g_Out, fmt, a); va_end(a);
    fflush(g_Out);
}
#define CHECK(c, ...) do { if (!(c)) { g_Fail++; Out("FAIL line %d: ", __LINE__); Out(__VA_ARGS__); Out("\n"); } } while (0)

template <class T> static T& At(DWORD a) { return *(T*)a; }
static const DWORD INVALID = 0xDEADBEEF;

// thiscall / stdcall / cdecl alike: the stack is restored from ebx afterwards
static DWORD Call(DWORD fn, DWORD ecxv, int n, const DWORD* args)
{
    DWORD r;
    __asm {
        push ebx
        push esi
        mov ebx, esp
        mov esi, args
        mov eax, n
    pushloop:
        test eax, eax
        jz go
        dec eax
        push dword ptr [esi + eax * 4]
        jmp pushloop
    go:
        mov ecx, ecxv
        mov eax, fn
        call eax
        mov esp, ebx
        mov r, eax
        pop esi
        pop ebx
    }
    return r;
}
static DWORD C0(DWORD fn) { return Call(fn, 0, 0, nullptr); }
static DWORD C1(DWORD fn, DWORD a) { return Call(fn, 0, 1, &a); }

// ---- unlockables, save, homies, phone list -------
static void TestUnlocks()
{
    Out("-- unlockables / homies\n");
    DWORD T = At<DWORD>(0x0071A4F2);
    CHECK(T != 0x04929CF0, "table not moved");
    CHECK(At<DWORD>(0x0071DC70) == 700, "cap %u", At<DWORD>(0x0071DC70));
    CHECK(At<DWORD>(T) == INVALID && At<DWORD>(T + 699 * 0x100 + 0xC8) == INVALID
          && At<DWORD>(T + 699 * 0x100 + 0xCC) == INVALID, "700 entries not filled");
    CHECK(At<DWORD>(0x00FFAA77) == 0x17F && At<DWORD>(0x00FFAA7C) == 0x04929DBC, "static initialiser patched");

    const DWORD BASE = 400, NONDLC = 420, COUNT = 500;
    for (DWORD i = 0; i < COUNT; i++)
    {
        BYTE* e = (BYTE*)(T + i * 0x100);
        *(DWORD*)e = 0x1000 + i;
        *(DWORD*)(e + 4) = (i % 7 == 0) ? 0x30 : 1;
        e[0xE0] = (i % 3 == 0); e[0xE1] = (i % 5 == 0) || e[0xE0]; e[0xE2] = (i % 2 == 0); e[0xFD] = (i == 451);
    }
    At<DWORD>(0x04929C98) = BASE; At<DWORD>(0x04929694) = NONDLC; At<DWORD>(0x04929C9C) = COUNT;
    CHECK(C1(0x0071A520, 600) == 0, "a520(600) past count");
    CHECK(C1(0x0071A520, 450) == 1 && C1(0x0071A520, 451) == 0, "a520 reads the new table");
    CHECK((C1(0x0071A4E0, 455) & 0xFF) == 1, "a4e0(455) past 384");
    CHECK((C1(0x0071A4E0, 699) & 0xFF) == 0 && (C1(0x0071A4E0, 700) & 0xFF) == 0, "a4e0 bounds");

    // save (our FUN_0071C980), pen with 3 unknown hashes
    static BYTE pb0[0x2C], pb1[0x2C], pb2[0x2C];
    At<DWORD>(0x04941CF0) = 3;
    At<DWORD>(0x04941CF4) = 0xAAAA0000; At<DWORD>(0x04941CF8) = 0xAAAA0001; At<DWORD>(0x04941CFC) = 0xAAAA0002;
    pb0[0] = 0x5; pb2[0] = 0x2;
    At<BYTE*>(0x04941CF0 + 0x600) = pb0; At<BYTE*>(0x04941CF0 + 0x610) = pb1; At<BYTE*>(0x04941CF0 + 0x620) = pb2;
    struct Sec { DWORD h[0x15E + 8]; BYTE b[3][0x2C + 8]; BYTE* p[3]; };
    static Sec A, B;
    for (int k = 0; k < 3; k++) { A.p[k] = A.b[k]; B.p[k] = B.b[k]; }
    for (int k = 0; k < 8; k++) A.h[0x15E + k] = B.h[0x15E + k] = 0x77777777;
    auto save = (void(__cdecl*)(DWORD*, BYTE**, BYTE**, BYTE**, char))0x0071C980;
    save(A.h, &A.p[0], &A.p[1], &A.p[2], 0);
    save(B.h, &B.p[0], &B.p[1], &B.p[2], 1);
    auto bit = [](BYTE* b, DWORD i) { return (b[i >> 3] >> (i & 7)) & 1; };
    bool okA = true;
    for (DWORD i = 0; i < 350; i++)
    {
        BYTE* e = (BYTE*)(T + i * 0x100);
        okA &= A.h[i] == 0x1000 + i && bit(A.b[0], i) == (e[0xE0] || e[0xFD]) && bit(A.b[1], i) == (e[0xE1] || e[0xFD])
               && bit(A.b[2], i) == (e[0xE2] != 0);
    }
    CHECK(okA, "section A content");
    CHECK(A.h[0x15E] == 0x77777777 && A.b[0][0x2C] == 0 && A.b[0][0x2B] >> 6 == 0, "section A overflow");
    bool okB = true;
    for (DWORD j = 0; j < 150; j++)
    {
        DWORD i = j < 100 ? BASE + j : 350 + (j - 100);
        BYTE* e = (BYTE*)(T + i * 0x100);
        okB &= B.h[j] == 0x1000 + i && bit(B.b[0], j) == (e[0xE0] || e[0xFD]) && bit(B.b[1], j) == (e[0xE1] || e[0xFD])
               && bit(B.b[2], j) == (e[0xE2] != 0);
    }
    CHECK(okB, "section B entries");
    CHECK(B.h[150] == 0xAAAA0000 && B.h[151] == 0xAAAA0001 && B.h[152] == 0xAAAA0002 && B.h[153] == 0, "pen hashes");
    CHECK(bit(B.b[0], 150) == 1 && bit(B.b[0], 151) == 0 && bit(B.b[0], 152) == 1 && bit(B.b[2], 151) == 1
          && bit(B.b[2], 150) == 0 && bit(B.b[1], 150) == 0, "pen bits");
    CHECK(B.h[0x15E] == 0x77777777, "section B overflow");

    // DLC unload (0x0071CAB0): entries [420, 500) -> invalid, count -> 420
    C0(0x0071CAB0);
    CHECK(At<DWORD>(0x04929C9C) == NONDLC, "unload count %u", At<DWORD>(0x04929C9C));
    CHECK(At<DWORD>(T + 419 * 0x100) == 0x1000 + 419 && At<DWORD>(T + 420 * 0x100) == INVALID
          && At<DWORD>(T + 499 * 0x100) == INVALID && At<DWORD>(T + 500 * 0x100) == INVALID, "unload range");

    // queue push past 384 (FUN_0071B320, ecx = entry)
    for (DWORD i = 0; i < 690; i++) Call(0x0071B320, T + i * 0x100, 0, nullptr);
    for (int i = 0; i < 12; i++) Call(0x0071B320, T, 0, nullptr);
    CHECK(At<DWORD>(0x04929690) == 700, "queue count %u", At<DWORD>(0x04929690));
    CHECK(At<DWORD>(0x04929698) == 0 && At<DWORD>(0x04929C94) == 0, "old queue touched");
    DWORD Q = At<DWORD>(0x0071B333);
    CHECK(At<DWORD>(Q + 500 * 4) == T + 500 * 0x100 && At<DWORD>(Q + 699 * 4) == T, "queue content");
    CHECK(At<DWORD>(0x0071B8A3) == Q - 4 && At<DWORD>(0x0071EACC) == Q - 4, "queue[-1] operands");
    CHECK(At<DWORD>(0x0071CAB9) == 0x04929694 && At<DWORD>(0x0071E981) == 0x04929694, "absolute 0x04929694 kept");

    // homies (test ini: MainHomies=64)
    DWORD H = At<DWORD>(0x007E4B61);
    CHECK(H != 0x056B4D00, "homie pool not moved");
    CHECK(At<BYTE>(0x007E581D) == 64 && At<BYTE>(0x00FFCB9B) == 0x1C && At<DWORD>(0x00FFCBA2) == 0x056B4D00
          && At<BYTE>(0x0101B376) == 0x1C, "homie cap patched, ctor/dtor vanilla");
    CHECK(At<DWORD>(H + 63 * 0x180 + 0xF8) == 0x1E && At<DWORD>(H + 63 * 0x180 + 0xF4) == H + 63 * 0x180 + 0x100,
          "64 records constructed");
    At<DWORD>(0x056B4CD8) = 50; At<DWORD>(0x056B4CDC) = 3; At<DWORD>(0x056B4CD4) = 53;
    CHECK(C1(0x007E4B40, 0) == H && C1(0x007E4B40, 40) == H + 40 * 0x180, "homie index -> record (main)");
    CHECK(C1(0x007E4B40, 51) == 0x056B7700 + 0x180, "homie index -> record (DLC)");
    CHECK(C1(0x007E4B40, 53) == 0, "homie index past total");
    CHECK(C1(0x007E4AE0, H + 40 * 0x180) == 40 && C1(0x007E4AE0, 0x056B7700 + 2 * 0x180) == 52, "homie record -> index");
    CHECK((int)C1(0x007E4AE0, 0x056B7700 + 3 * 0x180) == -1, "unknown record -> -1");
    DWORD P = At<DWORD>(0x0083CE56);
    CHECK(P != 0x0571CC28 && At<BYTE>(P + 0xB) == 1 && At<BYTE>(P + 80 * 0x18 + 0xB) == 1 && At<BYTE>(P + 81 * 0x18 + 0xB) == 0,
          "81 phone entries initialised");
    CHECK(At<DWORD>(0x00FFDDD1) == 0x2C && At<DWORD>(0x00FFDDD6) == 0x0571CC30, "phone initialiser patched");
}

// ---- sound banks ---------------------------
static DWORD g_Map, g_Values;

static bool MapInsert(DWORD key, DWORD value)   // FUN_0048E570 thiscall(key, &value)
{
    DWORD args[2] = { key, (DWORD)&value };
    return (BYTE)Call(0x0048E570, g_Map, 2, args) != 0;
}
static WORD MapFind(DWORD key)   // as the callers: eax = key % 547, esi = map, push key, call 0x0048EAD0
{
    DWORD m = g_Map, b = key % 547; WORD r;
    __asm {
        push ebx
        push esi
        mov ebx, esp
        mov esi, m
        push key
        mov eax, b
        mov edx, 0x0048EAD0
        call edx
        mov esp, ebx
        mov r, ax
        pop esi
        pop ebx
    }
    return r;
}

static void TestSoundBanks()
{
    Out("-- sound banks\n");
    g_Map = At<DWORD>(0x0048B7DF);
    g_Values = At<DWORD>(0x00489B6A);
    CHECK(g_Map != 0x0667E8A0, "name map not moved");
    C0(0x0048DA50);
    DWORD pool = At<DWORD>(0x06671910);
    DWORD count = At<DWORD>(pool + 0x18);
    WORD freeN = At<WORD>(pool + 0x1E);
    Out("pool count %u free %u\n", count, freeN);
    CHECK(count == 1024 && freeN == count, "pool count %u free %u", count, freeN);
    DWORD taken = 0;
    for (DWORD i = 0; i < count; i++)
        if ((C1(0x0048E9E0, pool) & 0xFFFF) < count) taken++;
    CHECK(taken == count && At<WORD>(pool + 0x1E) == 0, "pool take %u, free %u", taken, At<WORD>(pool + 0x1E));
    DWORD ok = 0;
    for (DWORD i = 0; i < count; i++) ok += MapInsert(0x1000 + i * 7919, 0xA0000000 + i);
    CHECK(ok == count && !MapInsert(0xDEADBEEF, 1), "map inserts %u", ok);
    DWORD found = 0;
    for (DWORD i = 0; i < count; i++)
    {
        WORD idx = MapFind(0x1000 + i * 7919);
        if (idx != 0xFFFF && ((DWORD*)g_Values)[idx] == 0xA0000000 + i) found++;
    }
    CHECK(found == count, "map found %u", found);
    for (DWORD i = 0; i < count; i += 2) C1(0x0048E470, 0x1000 + i * 7919);
    DWORD gone = 0, kept = 0;
    for (DWORD i = 0; i < count; i++)
    {
        WORD idx = MapFind(0x1000 + i * 7919);
        if (i % 2 == 0) gone += idx == 0xFFFF; else kept += idx != 0xFFFF && ((DWORD*)g_Values)[idx] == 0xA0000000 + i;
    }
    CHECK(gone == count / 2 && kept == count / 2, "map remove: gone %u kept %u", gone, kept);
}

// ---- vehicles ---------------------------
static DWORD CallTarget(DWORD site);
static void TestVehicles()
{
    Out("-- vehicle table\n");
    // vehicle stream slots (2 MB, grown to 0x350000 by TestAuto): total 20 x / tuning shop
    CHECK(At<DWORD>(0x005D5362) == 20 * 0x350000 && At<DWORD>(0x005D58E9) == 2 * 0x350000 && At<DWORD>(0x005D58EE) == 0x350000,
          "vehicle slots %X / %X / %X", At<DWORD>(0x005D5362), At<DWORD>(0x005D58E9), At<DWORD>(0x005D58EE));
    // externalized vehicle component pools: cpu 256 KB, gpu 16 MB
    CHECK(At<DWORD>(0x005D3AE8) == 0x51000 && At<DWORD>(0x005D3B42) == 0x51000          // grown by TestAuto
          && At<DWORD>(0x005D3AF8) == 0x1600000 && At<DWORD>(0x005D3B9C) == 0x1600000,
          "vehicle component pools %X / %X / %X / %X", At<DWORD>(0x005D3AE8), At<DWORD>(0x005D3B42),
          At<DWORD>(0x005D3AF8), At<DWORD>(0x005D3B9C));
    // clothing memory: what is allocated = the size that is stored
    CHECK(At<DWORD>(0x005D3959) == 0x200000 && At<DWORD>(0x005D3999) == 0x200000, "clothing memory %X / %X", At<DWORD>(0x005D3959), At<DWORD>(0x005D3999));
    // memory of the vehicles' records: 2 MB, and 4 MB of our own for the DLC tables + added cars
    CHECK(At<DWORD>(0x005D39B9) == 0x200000 && At<DWORD>(0x005D39F9) == 0x200000 && At<DWORD>(0x005D3795) == 0x400000,
          "vehicle memory %X / %X / %X", At<DWORD>(0x005D39B9), At<DWORD>(0x005D39F9), At<DWORD>(0x005D3795));
    const DWORD poolArgs[4] = {0x400000, 4, 0, 0};
    BYTE* pool = (BYTE*)Call(CallTarget(0x005D3759), 0x0489CA20, 4, poolArgs);
    MEMORY_BASIC_INFORMATION mi;
    CHECK(pool && VirtualQuery(pool, &mi, sizeof mi) && mi.RegionSize >= 0x400000 && mi.Protect == PAGE_READWRITE, "dlc memory %p", pool);
    const DWORD OLD = 0x05BCFD50, E = 0xB80, N = 256;
    DWORD T = At<DWORD>(0x00AC0996);
    CHECK(T != OLD && (T & 0xF) == 0, "table not moved (%08X)", T);
    CHECK(At<DWORD>(0x00AC08F2) == T + 0x874 && At<DWORD>(0x00AC16AD) == T + 0x18 && At<DWORD>(0x00AC0907) == T + 0x28,
          "field operands not moved");
    CHECK(At<DWORD>(0x00AC0976) == N && At<DWORD>(0x00ACD4A9) == N && At<DWORD>(0x00AAE95F) == N, "slot bounds not raised");
    CHECK(At<DWORD>(0x00AC0925) == N * E && At<DWORD>(0x00AC16BC) == N * E, "byte bounds not raised");
    DWORD target = 0x00AC115E + 5 + At<int>(0x00AC115F);
    CHECK(target != 0x00AC8970, "set-table call not hooked");
    ((void(__cdecl*)(DWORD, DWORD, DWORD))target)(OLD, 0x05BCA460, 0x05BCA464);
    CHECK(At<DWORD>(0x05C340B4) == T && At<DWORD>(0x05C340B8) == 0x05BCA460, "table pointer %08X", At<DWORD>(0x05C340B4));
    CHECK(At<DWORD>(T + 0x18) == INVALID && At<DWORD>(T + 255 * E + 0x18) == INVALID &&
          At<DWORD>(T + 200 * E + 0x9B8) == INVALID, "new slots not initialised by FUN_00AC0E90");
    const DWORD slots[] = { 5, 131, 132, 200, 255 };
    for (DWORD sl : slots)
    {
        At<DWORD>(T + sl * E + 0x874) |= 0x80;
        At<DWORD>(T + sl * E + 0x18) = 0x1000 + sl;
    }
    At<DWORD>(0x05BCA460) = 5;
    for (DWORD sl : slots)
        CHECK(C1(0x00AC0970, sl) == T + sl * E, "FUN_00AC0970(%u)", sl);
    CHECK(!C1(0x00AC0970, 7) && !C1(0x00AC0970, 256) && !C1(0x00AC0970, 0xFFFF), "FUN_00AC0970 of empty / out-of-range slots");
    CHECK(C1(0x00AC0C10, T + 200 * E) == 200, "FUN_00AC0C10 slot 200");
    CHECK((C1(0x00AC0C10, T + 256 * E) & 0xFFFF) == 0xFFFF, "FUN_00AC0C10 past the end");
    DWORD h = 0x1000 + 255, bad = 0x999;
    CHECK((C1(0x00AC1690, (DWORD)&h) & 0xFFFF) == 255, "FUN_00AC1690 hash of slot 255");
    CHECK((C1(0x00AC1690, (DWORD)&bad) & 0xFFFF) == 0xFFFF, "FUN_00AC1690 unknown hash");
    C0(0x00AAE950);
    C1(0x00AC8990, 0);
    CHECK(C1(0x00AC0970, 5) && !C1(0x00AC0970, 131) && !C1(0x00AC0970, 132) && !C1(0x00AC0970, 200) && !C1(0x00AC0970, 255),
          "unload didn't clear 104..255");
    CHECK(At<DWORD>(0x05BCA460) == 1, "count after unload %u", At<DWORD>(0x05BCA460));
}

// ---- items, radio, pools: operand checks --------------------------------------------------
static void TestItems()
{
    Out("-- items\n");
    CHECK(At<DWORD>(0x005D537E) == 1024 * 1024 && At<DWORD>(0x005D5386) == 0x1F79000, "item preload sizes (gpu grown by TestAuto) %X / %X",
          At<DWORD>(0x005D537E), At<DWORD>(0x005D5386));
    DWORD T = At<DWORD>(0x00903DFC);
    CHECK(T != 0x059FD118 && At<DWORD>(0x00903DE2) == 16384, "items_3d (grown by TestAuto) not moved (%08X, cap %u)", T, At<DWORD>(0x00903DE2));
    CHECK(At<DWORD>(0x008F98DC) == T + 0x34 && At<DWORD>(0x00896F1C) == T && At<DWORD>(0x009044EA) == T + 0x18,
          "items_3d field operands");
    CHECK(At<DWORD>(T + 2047 * 0xB8 + 0x88) == 0xFFFFFFFF && At<DWORD>(T + 2047 * 0xB8 + 4) == INVALID, "items_3d entries not initialised");
    CHECK(At<BYTE>(0x008DBB17) == 0xE9, "items_inventory lookup not redirected");
    // items_inventory table: 250 slots, exercised with the game's own functions past slot 110
    {
        const DWORD S = 0x34, N = 250;
        DWORD B = At<DWORD>(0x008DB806);
        CHECK(B != 0x05912340, "inventory table not moved");
        CHECK(At<DWORD>(0x008DB61A) == N * S && At<DWORD>(0x008DBB74) == B + N * S + 4 && At<DWORD>(0x008DBEBF) == B + N * S + 4,
              "inventory bounds");
        CHECK(At<DWORD>(B + 249 * S + 4) == 0xDEADBEEF, "inventory entries not initialised");
        static char nm[] = "SelftestItem";
        At<DWORD>(B + 200 * S) = (DWORD)nm;              // +0 name
        At<DWORD>(B + 200 * S + 4) = 0x1234ABCD;          // +4 hash
        At<DWORD>(B + 200 * S + 0x30) |= 1;               // used
        At<DWORD>(B + 249 * S + 0x30) |= 1;
        CHECK(C1(0x008DB820, 200) == B + 200 * S && C1(0x008DB820, 201) == 0, "slot -> record past 110");
        CHECK((C1(0x008DB800, B + 200 * S) & 0xFF) == 200, "record -> slot past 110");
        DWORD h = 0x1234ABCD;
        CHECK(C1(0x008DBB50, (DWORD)&h) == 200, "find by hash past 110 (%d)", (int)C1(0x008DBB50, (DWORD)&h));
        CHECK(C1(0x008DBAB0, (DWORD)"selftestitem") == B + 200 * S, "lookup by name past 110 (%08X)", C1(0x008DBAB0, (DWORD)"selftestitem"));
        C0(0x008DB600);                                   // clear-all
        CHECK(!(At<DWORD>(B + 249 * S + 0x30) & 1) && !(At<DWORD>(B + 200 * S + 0x30) & 1), "clear-all didn't reach slot 249");
        CHECK(At<DWORD>(0x05912340 + 0x30) == 0, "old table touched");
    }
    static const DWORD fixes[] = { 0x008DB908, 0x008DB926, 0x00B822C4, 0x00DB95DB };
    for (DWORD a : fixes)
        CHECK(At<BYTE>(a) == 0xE9, "fix hook missing at %08X", a);
}

static void TestRadio()
{
    Out("-- radio\n");
    const DWORD ops[] = { 0x0055B5E4, 0x0055B65C, 0x0055C759, 0x0055F7E8 };
    for (DWORD a : ops)
        CHECK(At<DWORD>(a) < 0x047C3218 || At<DWORD>(a) >= 0x047C3218 + 0x39D * 20, "cue operand %08X not moved", a);
    CHECK(At<DWORD>(0x0055B631) == 2090 && At<DWORD>(0x0055DFA5) == 2090 * 20, "cue limit / memset (grown by TestAuto)");
    CHECK(At<DWORD>(0x0083D186) == 512 && At<DWORD>(0x0083D19B) != 0x0571E0E0, "Mixtape tracks");
    CHECK(At<DWORD>(0x00FFDE90) == 0x100000 && At<DWORD>(0x00FFDE95) != 0x0571D0E0, "Mixtape names ctor (grown by TestAuto)");
    CHECK(At<BYTE>(0x00552841) == 76 && At<BYTE>(0x00552843) == 127 && At<BYTE>(0x00552859) == 127, "stream media pushes");
}

static void TestCustomization()
{
    Out("-- customization\n");
    CHECK(At<DWORD>(0x005D34EC) == 0x2000000 && At<DWORD>(0x005D3531) == 0x2000000, "containers pool (grown by TestAuto)");
    CHECK(At<DWORD>(0x005D42DD) == 0x4000000 && At<DWORD>(0x005D431F) == 0x4000000, "preload pool %X / %X",
          At<DWORD>(0x005D42DD), At<DWORD>(0x005D431F));
    // weapon upgrade arena: mid hook (jmp) on the size store; the block store before it untouched
    CHECK(At<BYTE>(0x005D3D6C) == 0xE9 && At<BYTE>(0x005D3D66) == 0x89 && At<DWORD>(0x005D3D2D) == 0x3000,
          "weapon upgrades hook %02X / %02X / %X", At<BYTE>(0x005D3D6C), At<BYTE>(0x005D3D66), At<DWORD>(0x005D3D2D));
    // the static initialiser's call: FUN_00DB4CA0 thiscall(obj; buf, size, name)
    DWORD args[3] = { 0x05A6F9C0, 0xB400, (DWORD)"player_customization_sp" };
    Call(0x00DB4CA0, 0x05A94700, 3, args);
    CHECK(At<DWORD>(0x05A94700 + 0x38) != 0x05A6F9C0 && At<DWORD>(0x05A94700 + 0x3C) == 0x51000,
          "names pool buffer %08X size %X", At<DWORD>(0x05A94700 + 0x38), At<DWORD>(0x05A94700 + 0x3C));
    // compositing names pool through the same shared initialiser hook (static initialiser 0x0100AC20's call)
    DWORD cargs[3] = { 0x05A657E0, 0xA000, (DWORD)"customization compositing" };
    Call(0x00DB4CA0, 0x05A94760, 3, cargs);
    CHECK(At<DWORD>(0x05A94760 + 0x38) != 0x05A657E0 && At<DWORD>(0x05A94760 + 0x3C) == 0x1000000,
          "compositing names pool buffer %08X size %X", At<DWORD>(0x05A94760 + 0x38), At<DWORD>(0x05A94760 + 0x3C));
    // compositing / normals tables moved: every operand keeps its field offset from the new base
    DWORD cb = At<DWORD>(0x00832226), nb = At<DWORD>(0x009FBD4C);
    CHECK(cb != 0x05A5B880 && nb != 0x05A5B780 && At<DWORD>(0x0082FACC) == cb + 0x24 && At<DWORD>(0x00833A42) == cb + 0x40
          && At<DWORD>(0x009F8E0A) == cb + 0x21 && At<DWORD>(0x009F8959) == nb && At<DWORD>(0x00BDDB9E) == cb,
          "compositing tables %08X / %08X", cb, nb);
    CHECK(At<BYTE>(4095 * 0x44 + cb) == 0 && At<BYTE>(126 * 0x20 + nb) == 0, "compositing tables not writable to the end");

    // cloth sims through the game's insert / find and the lookup's value load
    HMODULE m = GetModuleHandleA("LimitAdjuster.asi");
    auto find = m ? (int(__cdecl*)(const char*))GetProcAddress(m, "SrttLimits_SimFind") : nullptr;
    auto cnt = m ? (DWORD(__cdecl*)())GetProcAddress(m, "SrttLimits_SimCount") : nullptr;
    auto cap = m ? (DWORD(__cdecl*)())GetProcAddress(m, "SrttLimits_SimCapacity") : nullptr;
    CHECK(find && cnt && cap && cap() == 4096, "sim exports");
    if (!find || !cnt || !cap) return;
    // past the starting 4096 the registry grows by itself (1024 at a time), the values never move
    const DWORD N = 5200;
    static char names[N][16];
    DWORD ok = 0, valuesBefore = At<DWORD>(0x00741318);
    for (DWORD i = 0; i < N; i++)
    {
        sprintf(names[i], "Sim_%04u", i);
        DWORD value = 0x70000000 + i, pv = (DWORD)&value;
        DWORD a[2] = { (DWORD)names[i], pv };
        ok += (BYTE)Call(0x0073F980, 0x04953880, 2, a);
    }
    CHECK(ok == N && cnt() == N && cap() == 6144 && At<DWORD>(0x00741318) == valuesBefore,
          "sim inserts %u (count %u, capacity %u, values %08X -> %08X)", ok, cnt(), cap(), valuesBefore, At<DWORD>(0x00741318));
    DWORD dupv = 1, a2[2] = { (DWORD)"sim_0005", (DWORD)&dupv };
    CHECK((BYTE)Call(0x0073F980, 0x04953880, 2, a2) == 0, "duplicate sim accepted");
    DWORD values = At<DWORD>(0x00741318), right = 0;
    for (DWORD i = 0; i < N; i += 7)
    {
        char key[16]; sprintf(key, "SIM_%04u", i);
        DWORD fa[2] = { (DWORD)key, 0 };
        DWORD idx = Call(0x0073EF90, 0x04953880, 2, fa) & 0xFFFF;
        right += idx != 0xFFFF && ((DWORD*)values)[idx] == 0x70000000 + i && find(key) == (int)idx;
    }
    CHECK(right == (N + 6) / 7, "sim find + value load: %u right", right);
    DWORD fa[2] = { (DWORD)"no_such_sim", 0 };
    CHECK((Call(0x0073EF90, 0x04953880, 2, fa) & 0xFFFF) == 0xFFFF && find("no_such_sim") == -1, "unknown sim found");
}

// ---- added content (new vehicles / new weapons / mod sims): hooks in place --------------------
static DWORD CallTarget(DWORD site) { return At<BYTE>(site) == 0xE8 ? site + 5 + At<int>(site + 1) : 0; }

static void Poke(DWORD at, const void* b, size_t n)
{
    DWORD old;
    VirtualProtect((void*)at, n, PAGE_EXECUTE_READWRITE, &old);
    memcpy((void*)at, b, n);
    VirtualProtect((void*)at, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void*)at, n);
}

// the crushing rule's three layer choices, run in the game's own code with a made-up vehicle: each stub enters at
// the hooked address with the layer the game picks for a normal car and leaves right after the layer was stored
static BYTE g_FakeCar[0x2000], g_FakeCarInfo[0x100];
static DWORD g_LayerIn, g_LayerOut, g_LayerSp, g_LayerArray[2];
static __declspec(naked) void ChassisDone() { __asm { mov g_LayerOut, ebx } __asm { mov esp, g_LayerSp } __asm { popad } __asm { ret } }
static __declspec(naked) void PartsDone() { __asm { mov g_LayerOut, ecx } __asm { mov esp, g_LayerSp } __asm { popad } __asm { ret } }
static __declspec(naked) void RunChassisLayer()
{
    __asm {
        pushad
        mov g_LayerSp, esp
        push 0
        push 1234h
        push offset g_FakeCar
        push 0
        sub esp, 14h
        mov eax, g_LayerIn
        mov ecx, 00ABA4C5h
        jmp ecx
    }
}
static __declspec(naked) void RunPartsLayer()
{
    __asm {
        pushad
        mov g_LayerSp, esp
        sub esp, 20h
        mov dword ptr [esp + 1Ch], 1234h
        lea eax, g_LayerArray
        mov [esp + 14h], eax
        mov ebp, offset g_FakeCar
        mov eax, g_LayerIn
        mov ecx, 00AB944Fh
        jmp ecx
    }
}
static __declspec(naked) void RunWheelsLayer()
{
    __asm {
        pushad
        mov g_LayerSp, esp
        mov ebp, offset g_FakeCar
        mov ebx, 1234h
        xor esi, esi
        mov eax, g_LayerIn
        mov ecx, 00ABCF07h
        jmp ecx
    }
}
// collision off and on again: the game's own code from its tank test to the argument it passes on (cl)
static __declspec(naked) void WheelsAgainDone() { __asm { mov g_LayerOut, ecx } __asm { mov esp, g_LayerSp } __asm { popad } __asm { ret } }
static __declspec(naked) void RunWheelsAgain()
{
    __asm {
        pushad
        mov g_LayerSp, esp
        mov esi, offset g_FakeCar
        mov ebx, 1
        mov ecx, 00ABDC45h
        jmp ecx
    }
}
static DWORD Layer(void (*run)(), const char* car, DWORD in)
{
    memset(g_FakeCarInfo, 0, 0x18);
    strncpy((char*)g_FakeCarInfo, car, 0x18);
    *(DWORD*)(g_FakeCar + 0xBF4) = (DWORD)g_FakeCarInfo;
    g_LayerIn = in;
    g_LayerOut = 0;
    run();
    return g_LayerOut;
}
static void TestCrush(void (__cdecl* names)(const char*, const char*))
{
    Out("-- crushing cars: collision layers\n");
    struct { DWORD at; void (*done)(); } ends[] = {{0x00ABA4D2, ChassisDone}, {0x00AB945E, PartsDone}, {0x00ABCF19, ChassisDone}, {0x00ABDC57, WheelsAgainDone}};
    for (auto& e : ends)
    {
        BYTE jmp[5] = {0xE9};
        *(DWORD*)(jmp + 1) = (DWORD)e.done - (e.at + 5);
        Poke(e.at, jmp, 5);
    }
    g_LayerArray[0] = (DWORD)&g_LayerArray[1];
    names("crushers", "truck_2dr_monster01\n");
    struct { void (*run)(); const char* what; DWORD in, crusher; } sites[] = {
        {RunChassisLayer, "chassis", 0x5E, 0x5C}, {RunChassisLayer, "chassis, special", 0x3E, 0x5C}, {RunPartsLayer, "parts", 0x67, 0x5C},
        {RunPartsLayer, "parts, special", 0x71, 0x5C}, {RunWheelsLayer, "wheels", 0x54, 0x55}};
    for (auto& s : sites)
    {
        DWORD a = Layer(s.run, "truck_2dr_monster01", s.in), b = Layer(s.run, "car_2dr_sports01", s.in);
        CHECK(a == (0x12340000 | s.crusher), "%s of a crushing car: layer %08X, expected %02X", s.what, a, s.crusher);
        CHECK(b == (0x12340000 | s.in), "%s of a normal car: layer %08X, expected %02X", s.what, b, s.in);
    }
    DWORD a = Layer(RunWheelsAgain, "truck_2dr_monster01", 0), b = Layer(RunWheelsAgain, "car_2dr_sports01", 0);
    CHECK(a == 1 && b == 0, "collision back on: tank wheels %u for a crushing car, %u for a normal one", a, b);
}

static void TestAddedContent()
{
    Out("-- new vehicles / new weapons / mod sims\n");
    struct { DWORD site, vanilla; } calls[] = {
        {0x006F9FE9, 0x00AC18D0}, {0x006FA025, 0x00A94DB0}, {0x006FA81A, 0x006F9F80}, {0x00BE9E0C, 0x00ACA440},
        {0x008ECAC6, 0x00AC18D0}, {0x00ACE774, 0x00EAE598}, {0x00ACD5C5, 0x00EAE598}, {0x00ACDAF0, 0x00DAFFE0},
        {0x008DB8C6, 0x00EAE598}, {0x008DB871, 0x00DB0B90}, {0x00B82271, 0x00EAE598}, {0x00B82202, 0x00DB0B90},
    };
    HMODULE m = GetModuleHandleA("LimitAdjuster.asi");   // the added-content hooks live there since 2026-12-22
    CHECK(m != nullptr, "LimitAdjuster.asi not loaded");
    CHECK(GetModuleHandleA("PackfileLoader.asi") != nullptr, "PackfileLoader.asi not loaded");
    DWORD lo = (DWORD)m, hi = lo + 0x400000;
    for (auto& c : calls)
    {
        DWORD t = CallTarget(c.site);
        CHECK(t && t != c.vanilla && t >= lo && t < hi, "call %08X -> %08X (not into the adjuster)", c.site, t);
    }
    struct { DWORD slot, vanilla; } ptrs[] = {
        {0x011906D8, 0x00ACD980}, {0x011906DC, 0x00AC8990}, {0x01190778, 0x0071DCF0}, {0x0119077C, 0x0071CAB0},
        {0x01190688, 0x00B82440}, {0x0119068C, 0x00B82640},
    };
    for (auto& p : ptrs)
        CHECK(At<DWORD>(p.slot) != p.vanilla && At<DWORD>(p.slot) >= lo && At<DWORD>(p.slot) < hi, "handler %08X = %08X", p.slot, At<DWORD>(p.slot));
    // mid hooks: dual reload (start, restore, offhand gun), dual brass, mod group reload, crushing layers (chassis,
    // parts, wheels). All always on: the test ini still has the removed switches at 0
    static const DWORD HOOKS[] = {0x009C406A, 0x009C4317, 0x009C4273, 0x0099B57C, 0x009CD1C0, 0x009C0E4F, 0x00ABA4C5, 0x00AB944F, 0x00ABCF07, 0x00ABDC4B};
    for (DWORD a : HOOKS)
        CHECK(At<BYTE>(a) == 0xE9, "content hook missing at %08X: %02X", a, At<BYTE>(a));
    CHECK(At<BYTE>(0x0070F026) == 0x53 && At<BYTE>(0x0070F120) == 0xE8, "mods' sims / anims are the loader's, and it has no mods here");

    // the loader's reports (it has no mods here, so nothing was reported yet)
    auto packs = (int(__cdecl*)(DWORD, DWORD, DWORD))GetProcAddress(m, "SrttLimits_ModPackfiles");
    auto gpu = (DWORD(__cdecl*)(DWORD))GetProcAddress(m, "SrttLimits_InterfaceTextures");
    auto slots = (int(__cdecl*)(int, int))GetProcAddress(m, "SrttLimits_EffectSlots");
    auto names = (void(__cdecl*)(const char*, const char*))GetProcAddress(m, "SrttLimits_Names");
    CHECK(packs && gpu && slots && names, "content exports missing");
    if (!packs || !gpu || !slots || !names) return;
    CHECK(At<DWORD>(0x005D075E) == 0x8000 && At<DWORD>(0x005D0766) == 0x1B && At<DWORD>(0x005D0776) == 0xB8000, "packfile limits not vanilla before");
    CHECK(packs(1000, 5, 0x12345) == 1 && At<DWORD>(0x005D075E) == 0x8000 + 1000 && At<DWORD>(0x005D0766) == 0x1B + 5
          && At<DWORD>(0x005D0776) == 0xB8000 + 0x20000, "packfile limits %X %X %X", At<DWORD>(0x005D075E), At<DWORD>(0x005D0766), At<DWORD>(0x005D0776));
    CHECK(gpu(0x10001) == 0xC40000 && At<DWORD>(0x005D5B24) == 0xC40000 && At<DWORD>(0x005D5BC1) == 0xC40000, "interface gpu pool %X", At<DWORD>(0x005D5B24));
    CHECK(gpu(1) == 0 && At<DWORD>(0x005D5B24) == 0xC40000, "interface gpu pool raised twice");
    CHECK(slots(670, 610) >= 675, "effect slots %d", slots(670, 610));
    TestCrush(names);
    names("crushers", "");
    names("unknown", "x");
    CHECK(At<BYTE>(0x007412C0) == 0xE9 && At<BYTE>(0x00DB7D80) == 0xE9 && At<BYTE>(0x00DE2750) == 0xE9, "diagnostic hooks missing");
}

// ---- store cameras (item_cust_cameras.xtbl): the parser copy on a fake xtbl DOM ---------------
// xml node {name, next sibling, first child, text} (FUN_00DC92E0 / FUN_00DC9320 / +0xC)
struct XNode { const char* name; XNode* next; XNode* child; const char* text; };
static XNode g_Nodes[8192];
static int g_NodeN;
static char g_Texts[2048][16];
static int g_TextN;
static XNode* NewNode(const char* name, const char* text = nullptr)
{
    XNode* n = &g_Nodes[g_NodeN++];
    *n = { name, nullptr, nullptr, text };
    return n;
}
static XNode* AddChild(XNode* parent, XNode* c)
{
    XNode** p = &parent->child;
    while (*p) p = &(*p)->next;
    return *p = c;
}
static const char* Text(const char* fmt, int i)
{
    char* t = g_Texts[g_TextN++];
    snprintf(t, 16, fmt, i);
    return t;
}
// item_cust_cameras with `hd` HD views "view_<i>" (distance = i + 0.5) + SD views for views 3 and hd-1
static XNode* BuildCameras(int hd)
{
    g_NodeN = g_TextN = 0;
    XNode* root = NewNode("root");
    XNode* cam = AddChild(root, NewNode("camera"));
    AddChild(cam, NewNode("Name", "placeholder"));
    XNode* list = AddChild(cam, NewNode("camera_view_list"));
    auto view = [&](int i, bool sd) {
        XNode* v = AddChild(list, NewNode("camera_view"));
        AddChild(v, NewNode("Name", Text("view_%d", i)));
        AddChild(v, NewNode("distance", Text(sd ? "%d.25" : "%d.5", i)));
        AddChild(v, NewNode("height", "1"));
        if (sd) AddChild(v, NewNode("standard_def", "1"));
    };
    for (int i = 0; i < hd; i++) view(i, false);
    view(3, true);
    view(hd - 1, true);
    return root;
}
// vehicle_cust_cameras_new-like: `sets` <camera> sets "set_<s>", each with `hd` HD views + 1 SD view
static XNode* BuildVehicleCameras(int sets, int hd)
{
    g_NodeN = g_TextN = 0;
    XNode* root = NewNode("root");
    for (int c = 0; c < sets; c++)
    {
        XNode* cam = AddChild(root, NewNode("camera"));
        AddChild(cam, NewNode("Name", Text("set_%d", c)));
        XNode* list = AddChild(cam, NewNode("camera_view_list"));
        for (int i = 0; i <= hd; i++)
        {
            XNode* v = AddChild(list, NewNode("camera_view"));
            AddChild(v, NewNode("Name", Text("view_%d", i < hd ? i : 0)));
            AddChild(v, NewNode("distance", Text("%d.5", c)));
            if (i == hd) AddChild(v, NewNode("standard_def", "1"));
        }
    }
    return root;
}

// FUN_00DAFB50 (the parser's xtbl close): releases through a vtable of 0x05ED881C unless 0x04732108 == -1
static void __fastcall FakeRelease(void*, void*, DWORD, DWORD, DWORD) {}
static DWORD g_FakeVt[0x20];
static DWORD g_FakeObj = (DWORD)g_FakeVt;
static DWORD Hash(const char* s)
{
    DWORD h[4] = {};
    DWORD a[3] = { (DWORD)s, 0, 0xFFFFFFFF };
    return *(DWORD*)Call(0x00DA2A90, (DWORD)h, 3, a);
}
static bool Parse(DWORD fn, DWORD table, XNode* root)
{
    g_FakeVt[0x60 / 4] = (DWORD)FakeRelease;
    At<DWORD>(0x04732108) = 0;
    At<DWORD>(0x05ED881C) = (DWORD)&g_FakeObj;
    DWORD rows = 0;
    DWORD a[4] = { table, (DWORD)root, (DWORD)&rows, 1 };
    return (Call(fn, 0, 4, a) & 0xFF) != 0;
}

static void TestStores()
{
    Out("-- store cameras\n");
    DWORD table = At<DWORD>(0x0080AA51), countAt = At<DWORD>(0x0080AA42);
    DWORD parse = CallTarget(0x0080A91C);
    DWORD n = (countAt - table) / 0x3C;
    CHECK(table != 0x056D28F8 && n == 255, "table %08X count %08X (%u views; TestAuto grows 100 -> 255)", table, countAt, n);
    CHECK(At<DWORD>(0x0080A918) == table && At<DWORD>(0x0080A962) == table && At<DWORD>(0x0080ADD5) == table
          && At<DWORD>(0x0080ADC6) == countAt, "an operand still points to the old table");
    CHECK(parse && parse != 0x0080A600 && CallTarget(0x0080A966) == parse, "parser calls %08X / %08X",
          parse, CallTarget(0x0080A966));
    // the copy calls the same functions as the original
    static const WORD calls[] = { 0x036, 0x076, 0x08B, 0x09E, 0x0AD, 0x0D6, 0x105, 0x11A, 0x14B, 0x15F, 0x190,
                                  0x19F, 0x1AE, 0x1BD, 0x1CC, 0x1DB, 0x1ED, 0x24A, 0x27E, 0x29A, 0x2AE, 0x2BC,
                                  0x2D0, 0x2DE, 0x2F2 };
    int diff = 0;
    for (WORD o : calls) diff += CallTarget(parse + o) != CallTarget(0x0080A600 + o);
    CHECK(diff == 0, "%d relocated calls differ", diff);
    // player_cust_cameras_new keeps the original (vehicle_cust_cameras_new has its own copy, below)
    CHECK(CallTarget(0x0080B46C) == 0x0080A600 && CallTarget(0x0080B4C6) == 0x0080A600,
          "player camera table no longer uses the original parser");

    // copy: 255 HD views fit, all stored with their name hash, SD copies on the right view
    bool ok = Parse(parse, table, BuildCameras(255));
    DWORD cnt = At<DWORD>(countAt);
    CHECK(ok && cnt == 255, "255 views: parse %d, count %u", ok, cnt);
    int bad = 0;
    for (int i = 0; i < 255; i++)
    {
        char nm[16]; snprintf(nm, 16, "view_%d", i);
        float d = At<float>(table + i * 0x3C);
        bad += At<DWORD>(table + i * 0x3C + 0x38) != Hash(nm) || d != i + 0.5f;
    }
    CHECK(bad == 0, "%d views stored wrong", bad);
    CHECK(At<float>(table + 3 * 0x3C + 0x1C) == 3.25f && At<float>(table + 254 * 0x3C + 0x1C) == 254.25f
          && At<float>(table + 4 * 0x3C + 0x1C) != 0.0f,
          "SD views not on their HD views");
    CHECK(At<DWORD>(countAt + 4) == Hash("placeholder"), "row name hash at %08X", countAt + 4);
    // 256 is refused like vanilla refuses 47
    ok = Parse(parse, table, BuildCameras(256));
    CHECK(!ok && At<DWORD>(countAt) == 255, "256 views: parse %d, count %u", ok, At<DWORD>(countAt));
    // a smaller table re-parses (console refresh)
    ok = Parse(parse, table, BuildCameras(50));
    CHECK(ok && At<DWORD>(countAt) == 50, "re-parse 50: %d, count %u", ok, At<DWORD>(countAt));

    // the original parser is unchanged (vanilla 0xAD0 row: 46 fit, 47 refused)
    static BYTE row[0xAD0];
    ok = Parse(0x0080A600, (DWORD)row, BuildCameras(46));
    CHECK(ok && *(DWORD*)(row + 0xAC8) == 46, "original, 46 views: %d, count %u", ok, *(DWORD*)(row + 0xAC8));
    ok = Parse(0x0080A600, (DWORD)row, BuildCameras(47));
    CHECK(!ok, "original took 47 views");
    Out("store cameras: %u views at %08X, parser copy %08X\n", n, table, parse);

    // vehicle tuning cameras: TestAuto grew them to 66 views / 220 sets; 3 sets of 60 HD + 1 SD parse
    // through the second copy into the new row layout; the 9 row operands follow
    DWORD vparse = CallTarget(0x00A99E7A), views = 66, vrow = 66 * 0x3C + 8;
    CHECK(vparse && vparse != 0x0080A600 && vparse != parse, "vehicle camera parser %08X", vparse);
    CHECK(At<DWORD>(0x00A99E6A) == 220 && At<DWORD>(0x00A99E21) == 220 * vrow && At<DWORD>(0x00A99E47) == 220 * vrow,
          "vehicle camera rows %u / arena %X %X", At<DWORD>(0x00A99E6A), At<DWORD>(0x00A99E21), At<DWORD>(0x00A99E47));
    CHECK(At<DWORD>(0x00A9A00A) == views * 0x3C + 4 && At<DWORD>(0x00A9A017) == vrow && At<DWORD>(0x00A9A067) == vrow
          && At<DWORD>(0x00A9A0C5) == views * 0x3C && At<DWORD>(0x00A9A649) == views * 0x3C, "vehicle camera vrow operands");
    {
        static BYTE vt[3 * (66 * 0x3C + 8)];
        g_FakeVt[0x60 / 4] = (DWORD)FakeRelease;
        At<DWORD>(0x04732108) = 0;
        At<DWORD>(0x05ED881C) = (DWORD)&g_FakeObj;
        DWORD rows = 0, a[4] = { (DWORD)vt, (DWORD)BuildVehicleCameras(3, 60), (DWORD)&rows, 220 };
        bool okp = (Call(vparse, 0, 4, a) & 0xFF) != 0;
        int badv = 0;
        for (int c = 0; c < 3; c++)
        {
            BYTE* r = vt + c * vrow;
            char nm[16]; snprintf(nm, 16, "set_%d", c);
            badv += *(DWORD*)(r + views * 0x3C) != 60 || *(DWORD*)(r + views * 0x3C + 4) != Hash(nm)
                    || *(float*)(r + 59 * 0x3C) != c + 0.5f;
        }
        CHECK(okp && rows == 3 && badv == 0, "vehicle cameras parse %d, rows %u, %d sets wrong", okp, rows, badv);
    }
}

static void SetJmp(DWORD at, void* to, BYTE* keep);
// ---- clothing store rows (content_stores.cpp) ----------------------------------------------
// A small customization world: base items b0.., a DLC item in the base table (item "base_dlc", outfit "base_dlc_outfit", pack 5 owned),
// a DLC table that only exists between FakeDlcLoad and FakeDlcUnload (pack 5 owned, pack 6 not). The game's own name
// lookup, hash, ownership check, store lookup and menu filters run on it.
static const DWORD CS_NAMES = 0x05706AD8, CS_ITEMS = 0x056E2F48, CS_COUNT = 0x056E2F08, CS_OUTFITS = 0x056E2F38;
static const int CS_BASE = 300;
struct CsName { const char* name; short index, pad; };
static CsName g_CsNames[CS_BASE + 20];
static CsName* g_CsBucket = g_CsNames;
static BYTE g_CsVariants[CS_BASE + 20][2 * 0x70];
static BYTE g_CsOutfits[100][0x7C];
static char g_CsText[CS_BASE + 20][16];
static XNode* g_CsRoot;
static int g_CsClosed;
static void CsItem(const char* name, BYTE owner)
{
    DWORD n = At<DWORD>(CS_COUNT)++, item = CS_ITEMS + n * 0x7C;
    memset((void*)item, 0, 0x7C);
    memset(g_CsVariants[n], 0, sizeof g_CsVariants[n]);
    At<const char*>(item + 8) = name;
    At<DWORD>(item + 0x2C) = (DWORD)g_CsVariants[n];
    At<DWORD>(item + 0x30) = 2;
    At<const char*>((DWORD)g_CsVariants[n] + 0xC) = "red";
    At<const char*>((DWORD)g_CsVariants[n] + 0x70 + 0xC) = "blue";
    At<BYTE>(item + 0x78) = owner;
    g_CsNames[n] = {name, (short)n, 0};
    g_CsNames[n + 1] = {nullptr, -1, 0};
}
static int g_CsOutfitN;
static DWORD CsOutfit(const char* name, BYTE owner)
{
    DWORD o = (DWORD)g_CsOutfits[g_CsOutfitN++], head = At<DWORD>(CS_OUTFITS);
    // +0x60 keeps what the last use of the record left, as in the game
    At<const char*>(o) = name;
    At<DWORD>(o + 4) = Hash(name);
    At<BYTE>(o + 0x78) = owner;
    if (!head) At<DWORD>(CS_OUTFITS) = At<DWORD>(o + 0x70) = At<DWORD>(o + 0x74) = o;
    else
    {
        DWORD last = At<DWORD>(head + 0x74);
        At<DWORD>(last + 0x70) = At<DWORD>(head + 0x74) = o;
        At<DWORD>(o + 0x70) = head;
        At<DWORD>(o + 0x74) = last;
    }
    return o;
}
static void CsWorld()
{
    memset(g_CsOutfits, 0, sizeof g_CsOutfits);
    g_CsOutfitN = 0;
    At<DWORD>(CS_COUNT) = At<DWORD>(CS_OUTFITS) = 0;
    At<int>(CS_NAMES + 0x60) = 1;
    At<CsName**>(CS_NAMES + 0x64) = &g_CsBucket;
    for (int i = 0; i < CS_BASE; i++)
    {
        snprintf(g_CsText[i], 16, "b%d", i);
        CsItem(g_CsText[i], 0xFF);
    }
    CsItem("base_dlc", 0);
    CsOutfit("base_outfit", 0xFF);
    CsOutfit("base_dlc_outfit", 0);
    CsOutfit("base_outfit2", 0xFF);
    memset((void*)0x061FEBE8, 0, 0x106F8);
}
static void __cdecl FakeDlcLoad()
{
    CsItem("dlc_item", 5);
    CsItem("dlc_not_owned", 6);
    CsOutfit("dlc_outfit", 5);
    CsOutfit("dlc_outfit_not_owned", 6);
    DWORD mine = CsOutfit("reused", 0xFF);              // the player's own outfit in a record a DLC outfit had before
    At<DWORD>(mine + 0x6C) = 1;
    At<BYTE>(CS_ITEMS + CS_BASE * 0x7C + 0x78) = 5;     // the key handler: pack ids for the base table's DLC content
    At<BYTE>((DWORD)g_CsOutfits[1] + 0x78) = 5;
    At<BYTE>(0x061FEBE8 + 5 * 0x108 + 0x101) = 5;       // known + loaded, last
    At<BYTE>(0x061FEBE8 + 5 * 0x108 + 0x103) = 3;
    At<BYTE>(0x061FEBE8 + 6 * 0x108 + 0x103) = 1;
}
static bool g_CsEmptied;
static void __cdecl FakeDlcUnload()
{
    g_CsEmptied = At<DWORD>((DWORD)g_CsVariants[0] + 0x68) == 0 && At<DWORD>((DWORD)g_CsOutfits[3] + 0x60) == 0
                  && At<DWORD>(At<DWORD>(0x056E2F18) + 0xC) == 0;
    At<DWORD>(CS_COUNT) = CS_BASE + 1;
    g_CsNames[CS_BASE + 1] = {nullptr, -1, 0};
    memset(g_CsVariants[CS_BASE + 1], 0xDD, sizeof g_CsVariants[0] * 2);    // the DLC pool is gone
    g_CsOutfitN = 3;
    DWORD head = (DWORD)g_CsOutfits[0];
    At<DWORD>(head + 0x74) = (DWORD)g_CsOutfits[2];
    At<DWORD>((DWORD)g_CsOutfits[2] + 0x70) = head;
    At<BYTE>(CS_ITEMS + CS_BASE * 0x7C + 0x78) = 0;
    At<BYTE>((DWORD)g_CsOutfits[1] + 0x78) = 0;
    At<BYTE>(0x061FEBE8 + 5 * 0x108 + 0x101) = At<BYTE>(0x061FEBE8 + 5 * 0x108 + 0x103) = 0;
}
static XNode* __cdecl FakeOpen(const char*, void*, int) { return g_CsRoot; }
static void __cdecl FakeClose(void*) { g_CsClosed++; }
static void __cdecl FakeNothing() {}
static BYTE g_CsPool[0x40000];
static DWORD g_CsPoolAt;
static void* __fastcall CsPoolAlloc(void*, void*, DWORD size, DWORD, DWORD, DWORD)
{
    void* p = g_CsPool + g_CsPoolAt;
    g_CsPoolAt += (size + 15) & ~15u;
    return p;
}
static XNode* CsStore(const char* name)
{
    XNode* st = AddChild(g_CsRoot, NewNode("Store"));
    AddChild(st, NewNode("Name", name));
    AddChild(st, NewNode("Items"));
    AddChild(st, NewNode("Outfits"));
    return st;
}
static void CsSell(XNode* st, const char* item, const char* variant = nullptr)
{
    XNode* r = AddChild(st->child->next, NewNode("Store_Item"));
    AddChild(r, NewNode("Item", item));
    XNode* v = AddChild(r, NewNode("Variants"));
    if (variant) AddChild(AddChild(v, NewNode("Item_Variant")), NewNode("Variant", variant));
}
static void CsSellOutfit(XNode* st, const char* outfit)
{
    AddChild(AddChild(st->child->next->next, NewNode("Outfit_Element")), NewNode("Outfit", outfit));
}
static bool CsSold(const char* store, const char* item, int variant = 0)       // through the store menu's filter
{
    DWORD a[2] = {C1(0x00820E40, (DWORD)store), 0};
    WORD n = (WORD)Call(0x00DB4E90, CS_NAMES, 1, (DWORD*)&item);
    if (!a[0] || n == 0xFFFF) return false;
    a[1] = At<DWORD>(CS_ITEMS + n * 0x7C + 0x2C) + variant * 0x70;
    return (Call(0x00820910, 0, 2, a) & 0xFF) != 0;
}
static bool CsSoldOutfit(const char* store, int outfit)
{
    DWORD a[2] = {C1(0x00820E40, (DWORD)store), (DWORD)g_CsOutfits[outfit]};
    return a[0] && (Call(0x00820950, 0, 2, a) & 0xFF) != 0;
}
static int CsTry(DWORD fn, DWORD arg)
{
    __try { C1(fn, arg); return 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 1; }
}
// <Stores> of an unlockable: read by the patched parser loop, then the game's own menu function FUN_0082CC20 fills the
// lists of store "A" and "B". One entry with an outfit, one with clothes, unlocked, with and without the tag.
static BYTE g_MsSlots[3][0x44], g_MsCats[2][0x40], g_MsStyles[8][12], g_MsPlayer[0x3000];
static DWORD g_MsSlotList[1];
static DWORD __cdecl MsPlayer() { return (DWORD)g_MsPlayer; }
static DWORD __cdecl MsCats() { return 2; }
static DWORD __cdecl MsCat(DWORD i) { return (DWORD)g_MsCats[i]; }
static DWORD __cdecl MsYes() { return 1; }
static DWORD __cdecl MsNo() { return 0; }
static void MsOpen(const char* store, bool& item, bool& outfit)
{
    DWORD rec = store ? C1(0x00820E40, (DWORD)store) : 0, it = CS_ITEMS + 0 * 0x7C;
    At<DWORD>(0x057072C0) = rec;                        // what the menu's callers do
    At<DWORD>(0x057072C4) = 0;
    At<DWORD>(it + 0x5C) = 0;
    At<DWORD>((DWORD)g_CsOutfits[0] + 0x64) = 0;
    DWORD a[3] = {rec, 0, 1};
    Call(0x0082CC20, 0, 3, a);
    item = At<DWORD>(it + 0x5C) != 0;
    outfit = At<DWORD>((DWORD)g_CsOutfits[0] + 0x64) != 0;
}
// <Auto_Unlock>Never: the game's own function writes what the packs give into the entries (FUN_0071CC90)
static BYTE* g_AuEntry;
static int g_AuLoads, g_AuHashes;
static bool g_AuSwapped;
static void __cdecl AuDlcLoad()
{
    g_AuLoads++;
    if (!g_AuSwapped) g_AuHashes += *(DWORD*)g_AuEntry == Hash("n_owned") && *(DWORD*)(g_AuEntry + 0x100) == Hash("n_not_owned");
    if (At<BYTE>(0x047586CF) == 0)
    {
        FakeDlcLoad();
        memset(g_AuEntry + 0x400, 0, 0x100);            // an unlockable of a DLC table
        *(DWORD*)(g_AuEntry + 0x400) = Hash("n_dlc");
        *(DWORD*)(g_AuEntry + 0x404) = 0x10;
        g_AuEntry[0x4FC] = 0xFF;
        At<DWORD>(0x04929C9C) = 5;
    }
    At<BYTE>(0x061FEBE8 + 5 * 0x108 + 0x101) = 5;
    At<BYTE>(0x061FEBE8 + 5 * 0x108 + 0x103) |= 2;
    static DWORD packs[2] = {0x061FEBE8 + 5 * 0x108, 0x061FEBE8 + 6 * 0x108};
    static DWORD list[3] = {(DWORD)packs, 2, 2};
    C1(0x0071CC90, (DWORD)list);
}
static void TestAutoUnlock(DWORD next)
{
    Out("-- unlockables that aren't given by themselves\n");
    DWORD table = At<DWORD>(0x0071A4F2), count = At<DWORD>(0x04929C9C), none = At<DWORD>(0x05ED21E4);
    static BYTE saved[5][0x100];
    memcpy(saved, (void*)table, sizeof saved);
    static const struct { const char* name; DWORD pack, dlc; } ENTRIES[4] = {
        {"n_owned", 5, 1}, {"n_not_owned", 6, 1}, {"n_base", 5, 2}, {"n_plain", 5, 1}};
    static DWORD registry[4][4];
    DWORD keepReg[3];
    memcpy(keepReg, (void*)0x05D478B8, 12);
    BYTE* e = g_AuEntry = (BYTE*)table;
    memset(e, 0, sizeof saved);
    for (int i = 0; i < 4; i++)
    {
        *(DWORD*)(e + i * 0x100) = Hash(ENTRIES[i].name);
        *(DWORD*)(e + i * 0x100 + 4) = 0x10;
        *(DWORD*)(e + i * 0x100 + 0xC8) = 0x7E570000 + i;                   // its title
        *(DWORD*)(e + i * 0x100 + 0xF8) = ENTRIES[i].dlc;
        e[i * 0x100 + 0xFC] = ENTRIES[i].dlc == 1 ? 0 : 0xFF;
        DWORD r[4] = {ENTRIES[i].pack, 1, ENTRIES[i].dlc, Hash(ENTRIES[i].name)};
        memcpy(registry[i], r, 16);
    }
    At<DWORD>(0x04929C9C) = 4;
    At<DWORD>(0x05D478B8) = (DWORD)registry; At<DWORD>(0x05D478BC) = At<DWORD>(0x05D478C0) = 4;
    auto hash = [&](int i) { return *(DWORD*)(e + i * 0x100); };
    auto kind = [&](int i) { return *(DWORD*)(e + i * 0x100 + 0xF4); };

    BYTE keep[5];
    SetJmp(0x004819D0, (void*)AuDlcLoad, keep);
    CsWorld();
    At<BYTE>(0x047586CF) = 0;
    C0(0x00481940);                                     // without the tag: the pack gives its content
    CHECK(kind(0) == 1 && kind(2) == 1 && kind(3) == 1 && kind(1) == 0 && hash(1) == Hash("n_not_owned"), "no tag: %u %u %u %u", kind(0), kind(1), kind(2), kind(3));
    DWORD arg = 0;
    Call(0x00481980, 0, 1, &arg);

    *(DWORD*)(e + 0x400) = none;                        // the entry of the DLC table
    At<DWORD>(0x04929C9C) = 4;

    XNode* list = NewNode("Table");
    for (int i = 0; i < 4; i++)
    {
        XNode* u = AddChild(list, NewNode("Unlockable"));
        AddChild(u, NewNode("Name", ENTRIES[i].name));
        if (i < 3) AddChild(u, NewNode("Auto_Unlock", i ? "Never" : "never"));
        else AddChild(u, NewNode("Auto_Unlock", "Silently"));
    }
    for (int i = 0; i < 4; i++) { e[i * 0x100 + 0xFC] = ENTRIES[i].dlc == 1 ? 0 : 0xFF; *(DWORD*)(e + i * 0x100 + 0xF4) = 0; }
    for (XNode* u = list->child; u;)
    {
        DWORD a[3] = {(DWORD)list, (DWORD)u, (DWORD)"Unlockable"};
        u = (XNode*)Call(next, 0, 3, a);
    }
    CHECK(hash(0) == Hash("n_owned") && hash(1) == Hash("n_not_owned") && hash(2) == Hash("n_base") && hash(3) == Hash("n_plain"), "base table read: entries hidden before the game sorts them");
    // every name still on the entry it came with
    auto right = [&]() {
        for (DWORD i = 0; i < At<DWORD>(0x04929C9C); i++)
        {
            DWORD k = *(DWORD*)(e + i * 0x100 + 0xC8) - 0x7E570000, h = *(DWORD*)(e + i * 0x100);
            if (k < 4 && h != none && h != Hash(ENTRIES[k].name)) return false;
        }
        return true;
    };

    // the game's own parser reads the levels now, before the DLC
    static BYTE levels[3 * 0x64];
    DWORD levelCount = At<DWORD>(0x048B78C0);
    memcpy(levels, (void*)0x048B78D8, sizeof levels);
    static DWORD rewards[3][20];
    for (int i = 0; i < 3; i++)
    {
        At<DWORD>(0x048B78D8 + i * 0x64 + 8) = (DWORD)rewards[i];
        At<DWORD>(0x048B78D8 + i * 0x64 + 0xC) = 20;
    }
    g_CsRoot = NewNode("root");
    XNode* lv = AddChild(AddChild(g_CsRoot, NewNode("respect_levels")), NewNode("levels"));
    for (int i = 0; i < 3; i++)
    {
        XNode* l = AddChild(lv, NewNode("respect_level"));
        AddChild(l, NewNode("Rank", "HUD_RANK")); AddChild(l, NewNode("Respect", "100"));
        XNode* u = AddChild(l, NewNode("Unlockables"));
        if (i == 1) for (const char* n : {"n_plain", "n_owned", "n_not_owned", "n_dlc", "n_base", "n_typo"}) AddChild(u, NewNode("Unlockable", n));
        if (i == 2) for (int k = 0; k < 22; k++) AddChild(u, NewNode("Unlockable", k ? "n_plain" : "n_owned"));
    }
    BYTE keepText[5];
    SetJmp(0x008491C0, (void*)MsNo, keepText);          // the rank's text, no string tables here
    C0(0x0060DDC0);
    memcpy((void*)0x008491C0, keepText, 5);
    auto level = [&](int i) { return At<DWORD>(0x048B78D8 + i * 0x64 + 0x10); };
    CHECK(At<DWORD>(0x048B78C0) == 3 && level(1) == 4 && rewards[1][0] == Hash("n_plain") && rewards[1][3] == Hash("n_base"), "game's parser: %u levels, %u rewards", At<DWORD>(0x048B78C0), level(1));

    for (int round = 0; round < 3; round++)
    {
        g_AuLoads = g_AuHashes = 0;
        At<BYTE>(0x047586CF) = round == 0;              // the first time the game goes through the packs twice
        C0(0x00481940);
        CHECK(g_AuLoads == (round == 0 ? 2 : 1) && g_AuHashes == g_AuLoads, "round %d: entries hidden while the DLC loads (%d of %d)", round, g_AuHashes, g_AuLoads);
        CHECK(hash(0) == Hash("n_owned") && e[0xFC] == 5 && kind(0) == 0, "round %d: owned: kind %u, pack %u", round, kind(0), e[0xFC]);
        CHECK(hash(1) == none, "round %d: DLC that isn't owned can be found", round);
        CHECK(hash(2) == Hash("n_base") && kind(2) == 0, "round %d: base content: kind %u", round, kind(2));
        CHECK(kind(3) == 1, "round %d: entry without Never: kind %u", round, kind(3));
        CHECK(level(0) == 0 && level(1) == 4 && rewards[1][0] == Hash("n_plain") && rewards[1][1] == Hash("n_owned") && rewards[1][2] == Hash("n_dlc")
              && rewards[1][3] == Hash("n_base"), "round %d: level has %u rewards", round, level(1));
        CHECK(level(2) == 20 && rewards[2][0] == Hash("n_owned"), "round %d: full level: %u", round, level(2));
        DWORD h = Hash("n_owned"), h2 = Hash("n_not_owned"), a[3] = {(DWORD)&h, 0, 0};
        e[0xF0] = e[0x1F0] = 1;                         // with a price: a level-up makes it available
        Call(0x0071BAA0, 0, 3, a);
        a[0] = (DWORD)&h2;
        Call(0x0071BAA0, 0, 3, a);
        CHECK(e[0xE1] == 1 && e[0x1E1] == 0, "round %d: level-up: owned %u, not owned %u", round, e[0xE1], e[0x1E1]);
        e[0xE1] = 0;
        *(DWORD*)(e + 0x400) = none;                    // the DLC table's entry goes
        At<DWORD>(0x04929C9C) = 4;
        Call(0x00481980, 0, 1, &arg);
        CHECK(level(1) == 2 && rewards[1][1] == Hash("n_base"), "round %d: after the unload: %u rewards", round, level(1));
        CHECK(kind(0) == 0 && kind(2) == 0, "round %d: after the unload: %u %u", round, kind(0), kind(2));
        // both DLC entries are hidden now; change places as sorting would
        CHECK(hash(0) == none && hash(1) == none, "round %d: not hidden after the unload", round);
        BYTE x[0x100];
        memcpy(x, e, 0x100); memcpy(e, e + 0x100, 0x100); memcpy(e + 0x100, x, 0x100);
        At<BYTE>(0x047586CF) = 1;
        g_AuEntry = e;
        g_AuSwapped = true;
        C0(0x00481940);
        CHECK(right() && hash(1) == Hash("n_owned") && hash(0) == none, "round %d: names on the wrong entries after moving them", round);
        *(DWORD*)(e + 0x400) = none;
        At<DWORD>(0x04929C9C) = 4;
        Call(0x00481980, 0, 1, &arg);
        memcpy(x, e, 0x100); memcpy(e, e + 0x100, 0x100); memcpy(e + 0x100, x, 0x100);
        g_AuSwapped = false;
    }
    memcpy((void*)0x004819D0, keep, 5);
    memcpy((void*)0x05D478B8, keepReg, 12);
    memcpy((void*)0x048B78D8, levels, sizeof levels);
    At<DWORD>(0x048B78C0) = levelCount;
    memcpy((void*)table, saved, sizeof saved);
    At<DWORD>(0x04929C9C) = count;
}

// extra rewards of activities (content_activities.cpp): the game's own "done" lookup, the end screen's list function faked
static BYTE g_ArAct[2][0x1F0], g_ArList[0x500];
static DWORD g_ArVt[3];
static int __fastcall ArType(BYTE*, void*) { return 6; }
static void ArSetDone(int i, BYTE bits, BYTE client = 0)
{
    BYTE* r = (BYTE*)(0x048BAF58 + 4 + i * 0xC);
    *(DWORD*)r = *(DWORD*)(g_ArAct[i] + 0x194);
    r[8] = bits;
    r[9] = client;
}
static DWORD ArDone(BYTE* activity) { DWORD a = (DWORD)(activity + 0x194); return Call(0x00616130, 0x048BAF58, 1, &a); }
static DWORD __cdecl ArNothing() { return 0; }
static void C1c(DWORD fn, DWORD self) { Call(fn, self, 0, nullptr); }
static void ArCatchUp()                                 // the load handler of the last save section, without a player
{
    BYTE keep[2][5];
    DWORD player = At<DWORD>(0x05A3637C);
    At<DWORD>(0x05A3637C) = 0;
    SetJmp(0x00B95CB0, (void*)ArNothing, keep[0]);
    ((void(__cdecl*)(BYTE*, DWORD))At<DWORD>(0x0118F4D8))(nullptr, 1);
    memcpy((void*)0x00B95CB0, keep[0], 5);
    At<DWORD>(0x05A3637C) = player;
}
static void __cdecl ArEnd(BYTE* list, BYTE* activity, DWORD level)      // what FUN_0061A510 does with the list
{
    BYTE* r = (BYTE*)ArDone(activity);
    bool was = r[8] >> level & 1;
    r[8] |= 1 << level;
    *(DWORD*)(list + 0x40C) = 0;
    if (!was) for (DWORD h : {Hash("vanilla1"), Hash("vanilla2")}) ((DWORD*)(list + 0xC))[(*(DWORD*)(list + 0x40C))++] = h;
}
__declspec(naked) static void ArFakeEnd()
{
    __asm {
        push dword ptr [esp + 4]
        push edi
        push eax
        call ArEnd
        add esp, 12
        ret
    }
}
static void __cdecl ArFakeClient(BYTE*) { *(BYTE*)(0x048BAF58 + 4 + 9) |= 3; }
static void ArFinish(DWORD fn, int i, DWORD level)
{
    BYTE* act = g_ArAct[i];
    BYTE* list = g_ArList;
    __asm {
        push edi
        mov edi, act
        mov eax, list
        push level
        call fn
        add esp, 4
        pop edi
    }
}
static void TestActivityRewards()
{
    Out("-- extra rewards of activities\n");
    DWORD levels = CallTarget(0x0061B9AF), end = CallTarget(0x0061A8A4), client = CallTarget(0x005E85A5), types = CallTarget(0x00616ED0);
    CHECK(levels != 0x00DAFBD0 && end != 0x0061A510 && client != 0x0061ABC0 && types != 0x00616530, "calls not patched");
    if (levels == 0x00DAFBD0) return;
    DWORD table = At<DWORD>(0x0071A4F2), count = At<DWORD>(0x04929C9C);
    static BYTE saved[5][0x100], doneTable[0x618], typeTable[19 * 0x94], lists[0x210];
    memcpy(saved, (void*)table, sizeof saved);
    memcpy(doneTable, (void*)0x048BAF58, sizeof doneTable);
    memcpy(typeTable, (void*)0x048BA388, sizeof typeTable);
    memcpy(lists, (void*)0x048BA060, sizeof lists);
    BYTE* e = (BYTE*)table;
    memset(e, 0, sizeof saved);
    static const char* NAMES[5] = {"x1", "x2", "x_have", "x_not_owned", "t_new"};
    for (int i = 0; i < 5; i++) { *(DWORD*)(e + i * 0x100) = Hash(NAMES[i]); *(DWORD*)(e + i * 0x100 + 4) = 0x10; e[i * 0x100 + 0xFC] = 0xFF; }
    e[0x2E0] = 1;
    *(DWORD*)(e + 0x3F8) = 1; e[0x3FC] = 0;
    At<DWORD>(0x04929C9C) = 5;

    // the parser asks for the levels
    XNode* a = NewNode("Activity");
    AddChild(a, NewNode("Name", "_A_X_01"));
    XNode* lv = AddChild(a, NewNode("Levels"));
    XNode* x = AddChild(a, NewNode("Extra_Rewards"));
    for (const char* n : {"x1", "x_have", "typo", "x_not_owned", "x2"}) AddChild(x, NewNode("Unlockable", n));
    DWORD args[2] = {(DWORD)a, (DWORD)"Levels"};
    CHECK(Call(levels, 0, 2, args) == (DWORD)lv, "levels");

    // two levels, the type has two activities
    memset((void*)0x048BAF58, 0, sizeof doneTable);
    At<DWORD>(0x048BAF58 + 4 + 0x300) = 2;
    memset(g_ArAct, 0, sizeof g_ArAct);
    g_ArVt[2] = (DWORD)ArType;
    for (int i = 0; i < 2; i++)
    {
        *(DWORD*)g_ArAct[i] = (DWORD)g_ArVt;
        *(DWORD*)(g_ArAct[i] + 0x194) = Hash(i ? "_A_X_02" : "_A_X_01");
        *(DWORD*)(g_ArAct[i] + 0x1A0) = i ? 1 : 2;
        ArSetDone(i, 0);
    }
    BYTE keep[3][5];
    SetJmp(0x0101E3A0, (void*)ArNothing, keep[2]);      // the copy protection's check inside FUN_0071BAA0
    SetJmp(0x0061A510, (void*)ArFakeEnd, keep[0]);
    SetJmp(0x0061ABC0, (void*)ArFakeClient, keep[1]);
    auto listed = [&](int i) { return ((DWORD*)(g_ArList + 0xC))[i]; };
    auto n = [&]() { return *(DWORD*)(g_ArList + 0x40C); };
    ArFinish(end, 0, 0);
    CHECK(n() == 2, "first level: %u rewards", n());
    ArFinish(end, 0, 1);
    CHECK(n() == 4 && listed(0) == Hash("vanilla1") && listed(2) == Hash("x1") && listed(3) == Hash("x2"), "last level: %u rewards", n());
    ArFinish(end, 0, 1);
    CHECK(n() == 0, "played again: %u rewards", n());
    ArFinish(end, 1, 0);
    CHECK(n() == 2, "activity without extra rewards: %u", n());

    // co-op client: its own bits, one by one
    DWORD queue = At<DWORD>(0x0071BB59), queued = At<DWORD>(0x04929690);
    At<DWORD>(0x04929690) = 0;
    static BYTE start[0x170];
    *(BYTE**)(start + 0x164) = g_ArAct[0];
    ArSetDone(0, 0);
    C1(client, (DWORD)start);
    CHECK(At<DWORD>(0x04929690) == 2 && ((DWORD*)queue)[0] == table && ((DWORD*)queue)[1] == table + 0x100, "client: %u given", At<DWORD>(0x04929690));
    e[0xE1] = e[0x1E1] = 0;

    // room for more per type
    BYTE keepTypes[5];
    SetJmp(0x00616530, (void*)MsNo, keepTypes);
    for (int i = 0; i < 19; i++) C1c(0x00617880, 0x048BA388 + i * 0x94);     // the constructor, no static initialisers here
    DWORD targs[2] = {0, 0};
    Call(types, 0, 2, targs);
    memcpy((void*)0x00616530, keepTypes, 5);
    DWORD rec = 0x048BA388 + 6 * 0x94;
    CHECK(At<DWORD>(rec + 0x58) == 16 && At<DWORD>(rec + 0x54) != rec + 0x60, "types: room for %u", At<DWORD>(rec + 0x58));

    for (int i = 0; i < 5; i++) ((DWORD*)At<DWORD>(rec + 0x54))[i] = Hash(i == 4 ? "t_new" : "x_have");
    At<DWORD>(rec + 0x5C) = 5;
    At<DWORD>(0x048BA100) = 1; At<DWORD>(0x048BA208) = (DWORD)g_ArAct[0];
    At<DWORD>(0x048BA064) = 1; At<DWORD>(0x048BA108) = (DWORD)g_ArAct[1];

    // the last one of a type, where the game's own count is off (the fake adds nothing for the type)
    ArSetDone(0, 1); ArSetDone(1, 0);
    ArFinish(end, 1, 0);
    CHECK(n() == 2, "type: another one is open: %u rewards", n());
    ArSetDone(0, 1); ArSetDone(1, 1);
    ArFinish(end, 0, 1);
    CHECK(n() == 5 && listed(4) == Hash("t_new"), "type: last one done: %u rewards", n());
    ArFinish(end, 0, 1);
    CHECK(n() == 0, "type: played again: %u rewards", n());
    ArSetDone(0, 3); ArSetDone(1, 0);
    ((DWORD*)At<DWORD>(rec + 0x54))[3] = Hash("vanilla1");
    ArFinish(end, 1, 0);
    CHECK(n() == 3 && listed(2) == Hash("t_new"), "type: on the list already: %u rewards", n());

    At<DWORD>(0x048BA100) = At<DWORD>(0x048BA064) = 0;
    ArSetDone(1, 0);
    ArFinish(end, 1, 0);
    CHECK(n() == 2, "type: no activities in the world: %u rewards", n());
    At<DWORD>(0x048BA100) = At<DWORD>(0x048BA064) = 1;

    // loading a save: silently, only what is done
    auto load = [&](BYTE first, BYTE second) {
        At<DWORD>(0x04929690) = 0;
        for (int i = 0; i < 5; i++) e[i * 0x100 + 0xE1] = 0;
        ArSetDone(0, first); ArSetDone(1, second);
        ArCatchUp();
        return At<DWORD>(0x04929690);
    };
    CHECK(load(1, 1) == 0, "save, one level open: %u given", At<DWORD>(0x04929690));
    CHECK(load(3, 0) == 2, "save, one activity done: %u given", At<DWORD>(0x04929690));
    CHECK(load(3, 1) == 3, "save, all of the type done: %u given", At<DWORD>(0x04929690));

    memcpy((void*)0x0061A510, keep[0], 5);
    memcpy((void*)0x0061ABC0, keep[1], 5);
    memcpy((void*)0x0101E3A0, keep[2], 5);
    memcpy((void*)table, saved, sizeof saved);
    memcpy((void*)0x048BAF58, doneTable, sizeof doneTable);
    memcpy((void*)0x048BA388, typeTable, sizeof typeTable);
    memcpy((void*)0x048BA060, lists, sizeof lists);
    At<DWORD>(0x04929C9C) = count;
    At<DWORD>(0x04929690) = queued;
}

static void TestUnlockStores(DWORD parse, DWORD pool)
{
    Out("-- stores named by unlockables\n");
    DWORD next = CallTarget(0x0071DC9D), table = At<DWORD>(0x0071A4F2), count = At<DWORD>(0x04929C9C);
    CHECK(next != 0x00DAFBE0 && CallTarget(0x0082CDCE) != 0x0071BF00 && CallTarget(0x0082D03B) == CallTarget(0x0082CDCE)
          && CallTarget(0x0082D02F) != 0x0071BE30, "calls not patched");
    if (next == 0x00DAFBE0) return;
    CsWorld();
    g_NodeN = g_TextN = 0;
    g_CsRoot = NewNode("Table");
    CsStore("A"); CsStore("B");
    C1(parse, pool);

    static const struct { DWORD at; void* to; } FAKES[] = {
        {0x009D99C0, (void*)MsPlayer}, {0x00820320, (void*)MsCats}, {0x00820330, (void*)MsCat}, {0x00820980, (void*)MsYes},
        {0x009DA5D0, (void*)MsNo}, {0x0082A030, (void*)MsYes}};
    BYTE keep[sizeof FAKES / sizeof *FAKES][5];
    for (int i = 0; i < int(sizeof FAKES / sizeof *FAKES); i++) SetJmp(FAKES[i].at, FAKES[i].to, keep[i]);
    memset(g_MsCats, 0, sizeof g_MsCats);
    memset(g_MsSlots, 0, sizeof g_MsSlots);
    g_MsSlotList[0] = (DWORD)g_MsSlots[0];
    At<DWORD>((DWORD)g_MsCats[0] + 0x20) = (DWORD)g_MsSlotList;
    At<DWORD>((DWORD)g_MsCats[0] + 0x24) = 1;
    At<BYTE>((DWORD)g_MsCats[1] + 0x28) = 1;            // the outfits
    for (int i = 0; i < 3; i++)
    {
        At<DWORD>((DWORD)g_CsOutfits[i] + 0x18) = (DWORD)g_MsStyles[i];
        At<DWORD>((DWORD)g_CsOutfits[i] + 0x1C) = 1;
    }

    static BYTE saved[2][0x100];
    memcpy(saved, (void*)table, sizeof saved);
    DWORD none = At<DWORD>(0x05ED21E4);
    BYTE* e = (BYTE*)table;
    memset(e, 0, 0x200);
    *(DWORD*)e = Hash("t_outfit"); *(DWORD*)(e + 4) = 0x1B; *(DWORD*)(e + 8) = (DWORD)g_CsOutfits[0]; e[0xE0] = 1;
    BYTE* c = e + 0x100;
    *(DWORD*)c = Hash("t_clothes"); *(DWORD*)(c + 4) = 7; c[0xE0] = 1;
    for (int i = 0; i < 9; i++) *(DWORD*)(c + 8 + i * 20) = none;
    *(DWORD*)(c + 8) = At<DWORD>(CS_ITEMS + 0xC) = Hash("b0");
    At<DWORD>(0x04929C9C) = 2;

    bool item, outfit;
    for (const char* s : {"A", "B"})
    {
        MsOpen(s, item, outfit);
        CHECK(item && outfit, "no tag, store %s: item %d, outfit %d", s, item, outfit);
    }
    // the parser's loop: the table keeps being read, the tag is picked up on the way
    auto entry = [&](const char* name, std::initializer_list<const char*> stores, bool inType = true) {
        XNode* list = NewNode("Table");
        XNode* u = AddChild(list, NewNode("Unlockable"));
        AddChild(u, NewNode("Name", name));
        const char* kind = name[2] == 'o' ? "Outfit" : "Clothes";
        XNode* where = u;
        if (inType)
        {
            XNode* type = AddChild(u, NewNode("Type"));
            where = AddChild(type, NewNode(kind));
            AddChild(where, name[2] == 'o' ? NewNode("Outfit", "base_outfit") : NewNode("Items"));
            if (name[2] == 'c') where = AddChild(type, NewNode(kind));      // a second element, as merging leaves it
        }
        XNode* s = AddChild(where, NewNode("Stores"));
        for (const char* x : stores) AddChild(s, NewNode("Store", x));
        XNode* after = AddChild(list, NewNode("Unlockable"));
        AddChild(after, NewNode("Name", "plain"));
        DWORD a[3] = {(DWORD)list, (DWORD)u, (DWORD)"Unlockable"};
        CHECK(Call(next, 0, 3, a) == (DWORD)after, "%s: next entry", name);
        a[1] = (DWORD)after;
        CHECK(Call(next, 0, 3, a) == 0, "%s: end of the table", name);
    };
    entry("t_outfit", {"B"}, false);
    MsOpen("A", item, outfit); CHECK(item && outfit, "tag outside <Type> was read: %d %d", item, outfit);
    entry("t_outfit", {"a"});                           // names as in the game: capitals don't matter
    MsOpen("A", item, outfit); CHECK(item && outfit, "outfit only in A, store A: %d %d", item, outfit);
    MsOpen("B", item, outfit); CHECK(item && !outfit, "outfit only in A, store B: %d %d", item, outfit);
    entry("t_clothes", {"nowhere", "B"});
    MsOpen("A", item, outfit); CHECK(!item && outfit, "clothes only in B, store A: %d %d", item, outfit);
    MsOpen("B", item, outfit); CHECK(item && !outfit, "clothes only in B, store B: %d %d", item, outfit);
    entry("t_outfit", {"A", "B"});
    MsOpen("B", item, outfit); CHECK(item && outfit, "outfit in both, store B: %d %d", item, outfit);
    entry("t_outfit", {});
    MsOpen("A", item, outfit); CHECK(!item && !outfit, "empty list, store A: %d %d", item, outfit);
    entry("t_outfit", {"A"});
    e[0xE0] = 0;
    MsOpen("A", item, outfit); CHECK(!outfit, "still locked, but on sale");
    C0(0x00481940);                                     // logs the entries and the unknown store

    memcpy((void*)table, saved, sizeof saved);
    At<DWORD>(0x04929C9C) = count;
    At<DWORD>(0x057072C0) = 0;
    for (int i = 0; i < int(sizeof FAKES / sizeof *FAKES); i++) memcpy((void*)FAKES[i].at, keep[i], 5);
}

static void TestClothingStores()
{
    Out("-- clothing stores\n");
    static const struct { DWORD at; void* to; } FAKES[] = {
        {0x00DB0B90, (void*)FakeOpen}, {0x00DAFBC0, (void*)FakeClose}, {0x004819D0, (void*)FakeDlcLoad},
        {0x00481BB0, (void*)FakeDlcUnload}, {0x004818D0, (void*)FakeNothing}, {0x004819A0, (void*)FakeNothing}};
    BYTE keep[sizeof FAKES / sizeof *FAKES][5];
    for (int i = 0; i < int(sizeof FAKES / sizeof *FAKES); i++) SetJmp(FAKES[i].at, FAKES[i].to, keep[i]);
    static DWORD poolVt[0x20], pool = (DWORD)poolVt;
    poolVt[0x38 / 4] = (DWORD)CsPoolAlloc;

    // what the game's own parser does with such rows (the reason for all this)
    CsWorld();
    g_NodeN = g_TextN = 0;
    g_CsRoot = NewNode("Table");
    XNode* st = CsStore("A");
    CsSellOutfit(st, "base_outfit");
    CsSellOutfit(st, "base_dlc_outfit");
    CsSellOutfit(st, "base_outfit2");
    CsSell(st, "b0"); CsSell(st, "dlc_item"); CsSell(st, "b1");
    CHECK(CsTry(0x00829690, (DWORD)&pool) == 0, "game's parser failed on known names");
    DWORD rec = At<DWORD>(0x056E2F18);
    CHECK(At<DWORD>(rec + 0x138) == 1 && !CsSoldOutfit("A", 2), "game's parser: %u outfits after one that isn't owned", At<DWORD>(rec + 0x138));
    CHECK(At<DWORD>(rec + 0xC) == 3 && At<DWORD>(rec + 0x13C + 0xC) == 0, "game's parser: %u items, second %08X", At<DWORD>(rec + 0xC), At<DWORD>(rec + 0x148));
    CsSellOutfit(CsStore("B"), "dlc_outfit");
    CHECK(CsTry(0x00829690, (DWORD)&pool) == 1, "game's parser takes an unknown outfit");

    // the same rows and more through the patched calls
    DWORD parse = CallTarget(0x00829C2E);
    CHECK(parse != 0x00829690 && CallTarget(0x00481960) != 0x004819D0 && CallTarget(0x00481980) != 0x00481BB0
          && CallTarget(0x0048194F) != 0x004819D0, "calls not patched");
    if (parse == 0x00829690) return;
    CsWorld();
    g_NodeN = g_TextN = 0;
    g_CsRoot = NewNode("Table");
    st = CsStore("A");
    CsSellOutfit(st, "dlc_outfit"); CsSellOutfit(st, "base_outfit"); CsSellOutfit(st, "dlc_outfit_not_owned");
    CsSellOutfit(st, "base_dlc_outfit"); CsSellOutfit(st, "nonsense"); CsSellOutfit(st, "base_outfit2"); CsSellOutfit(st, "reused");
    CsSell(st, "b0"); CsSell(st, "dlc_item"); CsSell(st, "nonsense"); CsSell(st, "dlc_not_owned"); CsSell(st, "base_dlc");
    CsSell(st, "b1", "BLUE"); CsSell(st, "b1", "green"); CsSell(st, "b0", "red");
    AddChild(AddChild(st, NewNode("flags")), NewNode("Flag", "allow_wardrobe"));
    st = CsStore("B");
    CsSell(st, "dlc_item", "red"); CsSellOutfit(st, "dlc_outfit");
    CsStore("empty");
    int closed = g_CsClosed;
    CHECK((C1(parse, (DWORD)&pool) & 0xFF) == 1 && g_CsClosed == closed + 1, "parse");
    rec = At<DWORD>(0x056E2F18);
    CHECK(At<DWORD>(0x056E2F1C) == 3 && C1(0x00820E40, (DWORD)"b") == rec + 0x133C && !C1(0x00820E40, (DWORD)"C"), "%u stores", At<DWORD>(0x056E2F1C));
    CHECK(At<BYTE>(rec + 4) == 1 && At<BYTE>(rec + 0x133C + 4) == 0, "allow_wardrobe");
    auto baseOnly = [&](const char* when) {
        CHECK(At<DWORD>(rec + 0xC) == 2 && At<DWORD>(rec + 0x138) == 2 && At<DWORD>(rec + 8) == rec + 0x13C, "%s: %u items, %u outfits", when,
              At<DWORD>(rec + 0xC), At<DWORD>(rec + 0x138));
        CHECK(At<DWORD>(rec + 0x133C + 0xC) == 0 && At<DWORD>(rec + 0x133C + 8) == 0 && At<DWORD>(rec + 0x133C + 0x138) == 0, "%s: store B not empty", when);
        CHECK(CsSold("A", "b0") && CsSold("A", "b0", 1) && !CsSold("A", "b1", 0) && CsSold("A", "b1", 1) && !CsSold("B", "b0")
              && !CsSold("A", "base_dlc") && !CsSold("A", "b2"), "%s: wrong items on sale", when);
        CHECK(CsSoldOutfit("A", 0) && !CsSoldOutfit("A", 1) && CsSoldOutfit("A", 2), "%s: wrong outfits on sale", when);
    };
    baseOnly("start");
    for (int round = 0; round < 40; round++)            // more rounds than a seller list has room for
    {
        C0(0x00481940);                                 // the game's DLC load
        CHECK(At<DWORD>(rec + 0xC) == 4 && At<DWORD>(rec + 0x138) == 4, "round %d: %u items, %u outfits", round, At<DWORD>(rec + 0xC), At<DWORD>(rec + 0x138));
        CHECK(CsSold("A", "dlc_item") && CsSold("A", "dlc_item", 1) && CsSold("B", "dlc_item") && !CsSold("B", "dlc_item", 1)
              && CsSold("A", "base_dlc") && !CsSold("A", "dlc_not_owned") && CsSold("A", "b0") && CsSold("A", "b1", 1), "round %d: wrong items", round);
        CHECK(CsSoldOutfit("A", 0) && CsSoldOutfit("A", 1) && CsSoldOutfit("A", 2) && CsSoldOutfit("A", 3) && CsSoldOutfit("B", 3)
              && !CsSoldOutfit("A", 4) && !CsSoldOutfit("A", 5), "round %d: wrong outfits", round);
        int bad = 0;                                    // every row is complete, both directions agree
        for (DWORD s = 0; s < 3; s++)
            for (DWORD i = 0, r = rec + s * 0x133C; i < At<DWORD>(r + 0xC); i++)
            {
                DWORD* row = (DWORD*)(r + 0x13C + i * 0xC);
                bad += !row[0] || !row[2];
                for (DWORD k = 0; k < row[2]; k++)
                {
                    DWORD a[2] = {r, At<DWORD>(row[1] + k * 4)};
                    bad += (Call(0x00820910, 0, 2, a) & 0xFF) != 1;
                }
            }
        CHECK(bad == 0, "round %d: %d bad rows", round, bad);
        DWORD arg = 0;
        g_CsEmptied = false;
        Call(0x00481980, 0, 1, &arg);                   // ... and unload
        CHECK(g_CsEmptied, "round %d: DLC unloaded with the stores still full", round);
        CHECK(At<DWORD>(0x056E2F18) == rec && !CsSold("A", "dlc_item"), "round %d: after the unload", round);
        baseOnly("unloaded");
    }

    // limits: 255 items, 73 outfits per store, 16 stores per item
    CsWorld();
    g_NodeN = g_TextN = 0;
    g_CsRoot = NewNode("Table");
    static char name[80][16];
    for (int i = 0; i < 80; i++) { snprintf(name[i], 16, "o%d", i); CsOutfit(name[i], 0xFF); }
    st = CsStore("full");
    for (int i = 0; i < 260; i++) CsSell(st, g_CsText[i]);
    for (int i = 0; i < 80; i++) CsSellOutfit(st, name[i]);
    static char stores[17][16];
    for (int i = 0; i < 17; i++) { snprintf(stores[i], 16, "s%d", i); st = CsStore(stores[i]); CsSell(st, "b290"); CsSellOutfit(st, "base_outfit"); }
    C1(parse, (DWORD)&pool);
    rec = At<DWORD>(0x056E2F18);
    CHECK(At<DWORD>(rec + 0xC) == 255 && CsSold("full", "b254") && !CsSold("full", "b255"), "full store: %u items", At<DWORD>(rec + 0xC));
    CHECK(At<DWORD>(rec + 0x138) == 73 && CsSoldOutfit("full", 3 + 72) && !CsSoldOutfit("full", 3 + 73), "full store: %u outfits", At<DWORD>(rec + 0x138));
    CHECK(At<BYTE>(rec + 0x133C) != 0 && At<DWORD>(rec + 0x133C + 0xC) == 1, "the store after the full one was overwritten");
    CHECK(CsSold("s15", "b290") && !CsSold("s16", "b290") && At<DWORD>((DWORD)g_CsVariants[290] + 0x68) == 16
          && At<DWORD>((DWORD)g_CsVariants[290] + 0x6C) == 0, "16 stores per item");
    CHECK(At<DWORD>((DWORD)g_CsOutfits[0] + 0x60) == 16 && At<DWORD>((DWORD)g_CsOutfits[0] + 0x64) == 0, "16 stores per outfit");

    TestUnlockStores(parse, (DWORD)&pool);
    TestAutoUnlock(CallTarget(0x0071DC9D));
    TestActivityRewards();
    rec = At<DWORD>(0x056E2F18);

    // a table that is missing
    g_CsRoot = nullptr;
    CHECK((C1(parse, (DWORD)&pool) & 0xFF) == 0 && At<DWORD>(0x056E2F18) == rec, "missing table");
    for (int i = 0; i < int(sizeof FAKES / sizeof *FAKES); i++) memcpy((void*)FAKES[i].at, keep[i], 5);
}

// <run>\stores.txt, if it is there: a real game's tables as lines "I name owner variant|variant", "O name owner",
// (owner 255 or a pack id; DLC table content after a line "D"), "S store", "i item", "o outfit" (tabs between fields).
// "= store items outfits" at the end: what has to be on sale with packs 1..3 owned
static void TestRealStores()
{
    char path[MAX_PATH];
    snprintf(path, MAX_PATH, "%s\\stores.txt", g_Run);
    FILE* f = fopen(path, "r");
    if (!f) return;
    Out("-- clothing stores, real tables\n");
    static struct { char kind, a[100]; int owner, variants; } rows[3000];
    int n = 0, dlc = 0;
    char line[300];
    while (n < 3000 && fgets(line, sizeof line, f))
    {
        line[strcspn(line, "\r\n")] = 0;
        char* p = strtok(line, "\t");
        if (!p) continue;
        auto& r = rows[n++];
        r.kind = *p;
        if ((p = strtok(nullptr, "\t"))) strncpy(r.a, p, 99);
        if ((p = strtok(nullptr, "\t"))) r.owner = atoi(p);
        if ((p = strtok(nullptr, "\t"))) r.variants = atoi(p);
    }
    fclose(f);
    static CsName names[1000];
    static CsName* bucket = names;
    static BYTE variants[1000][40 * 0x70], outfits[200][0x7C];
    int outfitN = 0;
    auto item = [&](decltype(rows[0])& r) {
        DWORD k = At<DWORD>(CS_COUNT)++, at = CS_ITEMS + k * 0x7C;
        memset((void*)at, 0, 0x7C);
        At<DWORD>(at + 0x2C) = (DWORD)variants[k];
        At<DWORD>(at + 0x30) = r.variants;
        At<BYTE>(at + 0x78) = (BYTE)r.owner;
        names[k] = {r.a, (short)k, 0};
        names[k + 1] = {nullptr, -1, 0};
    };
    auto outfit = [&](decltype(rows[0])& r) {
        DWORD o = (DWORD)outfits[outfitN++], head = At<DWORD>(CS_OUTFITS);
        At<DWORD>(o + 4) = Hash(r.a);
        At<BYTE>(o + 0x78) = (BYTE)r.owner;
        if (!head) { At<DWORD>(CS_OUTFITS) = At<DWORD>(o + 0x70) = At<DWORD>(o + 0x74) = o; return; }
        DWORD last = At<DWORD>(head + 0x74);
        At<DWORD>(last + 0x70) = At<DWORD>(head + 0x74) = o;
        At<DWORD>(o + 0x70) = head;
        At<DWORD>(o + 0x74) = last;
    };
    At<DWORD>(CS_COUNT) = At<DWORD>(CS_OUTFITS) = 0;
    At<CsName**>(CS_NAMES + 0x64) = &bucket;
    memset((void*)0x061FEBE8, 0, 0x106F8);
    g_NodeN = g_TextN = 0;
    g_CsRoot = NewNode("Table");
    XNode* st = nullptr;
    int i = 0;
    for (; i < n && rows[i].kind != 'D'; i++) if (rows[i].kind == 'I') item(rows[i]); else outfit(rows[i]);
    dlc = i;
    for (i = 0; i < n; i++)
        if (rows[i].kind == 'S') st = CsStore(rows[i].a);
        else if (rows[i].kind == 'i') CsSell(st, rows[i].a);
        else if (rows[i].kind == 'o') CsSellOutfit(st, rows[i].a);
    BYTE keep[5][5];
    static const DWORD at[] = {0x00DB0B90, 0x00DAFBC0, 0x004819D0, 0x004818D0, 0x004819A0};
    void* to[] = {(void*)FakeOpen, (void*)FakeClose, (void*)FakeNothing, (void*)FakeNothing, (void*)FakeNothing};
    for (int k = 0; k < 5; k++) SetJmp(at[k], to[k], keep[k]);
    C1(CallTarget(0x00829C2E), 0);
    for (i = dlc; i < n; i++) if (rows[i].kind == 'I') item(rows[i]); else if (rows[i].kind == 'O') outfit(rows[i]);
    for (DWORD k = 0; k < At<DWORD>(CS_COUNT); k++)      // the base tables' DLC content gets its pack id, here always 1
        if (!At<BYTE>(CS_ITEMS + k * 0x7C + 0x78)) At<BYTE>(CS_ITEMS + k * 0x7C + 0x78) = 1;
    for (int k = 0; k < outfitN; k++) if (!outfits[k][0x78]) outfits[k][0x78] = 1;
    for (DWORD p = 1; p <= 3; p++)
    {
        At<BYTE>(0x061FEBE8 + p * 0x108 + 0x101) = (BYTE)p;
        At<BYTE>(0x061FEBE8 + p * 0x108 + 0x103) = 3;
    }
    C0(0x00481940);
    for (int k = 0; k < 5; k++) memcpy((void*)at[k], keep[k], 5);
    for (i = 0; i < n; i++)
        if (rows[i].kind == '=')
        {
            DWORD s = C1(0x00820E40, (DWORD)rows[i].a);
            CHECK(s && At<int>(s + 0xC) == rows[i].owner && At<int>(s + 0x138) == rows[i].variants, "%s: %d items, %d outfits, expected %d, %d",
                  rows[i].a, s ? At<int>(s + 0xC) : -1, s ? At<int>(s + 0x138) : -1, rows[i].owner, rows[i].variants);
        }
    Out("%u items, %d outfits, %u stores\n", At<DWORD>(CS_COUNT), outfitN, At<DWORD>(0x056E2F1C));
}

// ---- co-op world item index bits (coop.cpp) ------------------------------------------------
// bit stream object (FUN_008802A0 clears it): +0 buffer, +4 capacity (bytes), +8 bytes written,
// +0xC byte holding the open write bits, +0x10 write bit (u8), +0x14 bytes read, +0x18 byte holding
// the open read bits, +0x1C read bit (u8), +0x20 end in bits (set by every write)
static void TestCoop()
{
    Out("-- co-op item index\n");
    BYTE wr = At<BYTE>(0x00896D56), wp = At<BYTE>(0x00896D5A), rr = At<BYTE>(0x00896EF7), rp = At<BYTE>(0x00896EFD);
    CHECK(wr == 16 && wp == 16 && rr == 16 && rp == 16, "room / bits operands %u %u / %u %u", wr, wp, rr, rp);
    CHECK(At<BYTE>(0x00896D54) == 0x83 && At<BYTE>(0x00896D59) == 0x6A && At<BYTE>(0x00896EF5) == 0x83
          && At<BYTE>(0x00896EFC) == 0x6A, "instruction bytes changed");
    CHECK(CallTarget(0x00896D62) == 0x008800F0 && CallTarget(0x00896F0A) == 0x008801D0, "bit calls moved");
    // the message's order around the field (1 byte flags, 4 byte value, index, then 16-bit fields),
    // written and read with the game's stream functions and the patched widths
    static BYTE buf[0x3C];
    DWORD s[9] = {};
    memset(buf, 0xCC, sizeof buf);
    s[0] = (DWORD)buf; s[1] = sizeof buf;
    BYTE flags = 0x0D; DWORD value = 0x80002, index = 0x1ABC, extra = 0x1234;
    DWORD a[2];
    a[0] = (DWORD)&flags; a[1] = 1; Call(0x00880020, (DWORD)s, 2, a);
    a[0] = (DWORD)&value; a[1] = 4; Call(0x00880020, (DWORD)s, 2, a);
    a[0] = (DWORD)&index; a[1] = wp; Call(0x008800F0, (DWORD)s, 2, a);
    a[0] = (DWORD)&extra; a[1] = 16; Call(0x008800F0, (DWORD)s, 2, a);
    DWORD bits = s[8];
    BYTE flags2 = 0; DWORD value2 = 0; WORD index2 = 0, extra2 = 0;
    struct { WORD w; BYTE guard[2]; } dst = { 0, {0x5A, 0x5A} };
    a[0] = (DWORD)&flags2; a[1] = 1; Call(0x00880090, (DWORD)s, 2, a);
    a[0] = (DWORD)&value2; a[1] = 4; Call(0x00880090, (DWORD)s, 2, a);
    a[0] = (DWORD)&dst.w; a[1] = rp; Call(0x008801D0, (DWORD)s, 2, a);
    a[0] = (DWORD)&extra2; a[1] = 16; Call(0x008801D0, (DWORD)s, 2, a);
    index2 = dst.w;
    CHECK(flags2 == flags && value2 == value && index2 == index && extra2 == extra,
          "round trip: flags %02X value %X index %X extra %X", flags2, value2, index2, extra2);
    CHECK(dst.guard[0] == 0x5A && dst.guard[1] == 0x5A, "reader wrote past the u16");
    CHECK(bits == (1 + 4 + 2 + 2) * 8, "stream end %u bits", bits);
    // vanilla width for comparison: 9 bits lose the high part (0x1ABC -> 0x0BC)
    memset(s, 0, sizeof s); s[0] = (DWORD)buf; s[1] = sizeof buf;
    a[0] = (DWORD)&index; a[1] = 9; Call(0x008800F0, (DWORD)s, 2, a);
    WORD v9 = 0;
    a[0] = (DWORD)&v9; a[1] = 9; Call(0x008801D0, (DWORD)s, 2, a);
    CHECK(v9 == (index & 0x1FF), "9-bit read %X", v9);
    Out("co-op item index: %u bits, 0x%X round-trips (%u bits written; 9 bits would give 0x%X)\n", wp, index2,
        bits, v9);
}

// ---- characters (characters.cpp): moved table, own name map through the game's lookups -----------
static void TestCharacters()
{
    Out("-- characters\n");
    const DWORD S = 0x54, CNT = 0x05EA4108;
    DWORD T = At<DWORD>(0x00BE64E7);
    CHECK(T != 0x05EA4120 && At<DWORD>(0x00BE7186) == T - 0x54 && At<DWORD>(0x00BE82C3) == T + 8
          && At<DWORD>(0x00BE7265) == T + 4 && At<DWORD>(0x00BE689C) == T + 0x24, "character operands (T %08X)", T);
    CHECK(At<DWORD>(0x00BE7C9A) == 1100, "cap %u (TestAuto grows 1024 -> 1100)", At<DWORD>(0x00BE7C9A));
    // index -> record (FUN_00BE64D0) past 500
    At<DWORD>(CNT) = 1050;
    CHECK(C1(0x00BE64D0, 1049) == T + 1049 * S && C1(0x00BE64D0, 1050) == 0, "FUN_00BE64D0 past 500");
    // name map: insert through the redirected call, look up with the game's FUN_00BE7550 (reads values[])
    DWORD ins = CallTarget(0x00BE7D3D), rem = CallTarget(0x00BE7193), fnd = CallTarget(0x00BE756F);
    CHECK(ins && ins != 0x00BE7B30 && rem && rem != 0x00BE6530 && fnd && fnd != 0x00BE66A0
          && CallTarget(0x00BE7D1B) == fnd && CallTarget(0x00BE7905) == fnd, "map calls %08X %08X %08X", ins, rem, fnd);
    int bad = 0;
    for (DWORD i = 0; i < 1050; i++)
    {
        DWORD v = T + i * S, args[2] = { 0x70000000 + i * 7, (DWORD)&v };
        bad += (Call(ins, 0x05EAE680, 2, args) & 0xFF) != 1;
    }
    CHECK(bad == 0, "%d inserts failed", bad);
    bad = 0;
    for (DWORD i = 0; i < 1050; i++)
        bad += C1(0x00BE7550, 0x70000000 + i * 7) != T + i * S;
    CHECK(bad == 0, "%d lookups through FUN_00BE7550 wrong", bad);
    DWORD key = 0x70000000 + 1000 * 7;
    Call(rem, 0x05EAE680, 1, &key);
    CHECK(C1(0x00BE7550, key) == 0 && C1(0x00BE7550, 0x70000000 + 999 * 7) == T + 999 * S, "remove");
    CHECK(C1(0x00BE7550, 0x12345) == 0, "unknown key");
    At<DWORD>(CNT) = 0;
    // names pool through the shared initialiser hook (the static initialiser's call)
    DWORD pargs[3] = { 0x05EA1908, 0x2800, (DWORD)"char_preset_sp" };
    Call(0x00DB4CA0, 0x05EAE530, 3, pargs);
    CHECK(At<DWORD>(0x05EAE530 + 0x38) != 0x05EA1908 && At<DWORD>(0x05EAE530 + 0x3C) == 0x400000,
          "names pool %08X / %X", At<DWORD>(0x05EAE530 + 0x38), At<DWORD>(0x05EAE530 + 0x3C));
    // debug drop menu clamps, definitions linker redirects
    CHECK(At<BYTE>(0x00BE75E0) == 0xE9 && At<BYTE>(0x00BE7618) == 0xE9 && At<BYTE>(0x00BE75E5) == 0x90, "drop menu jumps");
    CHECK(CallTarget(0x00BE82AC) != 0x00EA67D0 && At<BYTE>(0x00BE82EB) == 0xE9 && At<BYTE>(0x00BE82F0) == 0x90
          && At<BYTE>(0x00BE82F1) == 0x3B, "definitions linker");
}

// ---- cheats (cheats.cpp) ----------------------------------------------------------------------
static void TestCheats()
{
    Out("-- cheats\n");
    const DWORD S = 0x84, CNT = 0x048FE778, UCNT = 0x048FE770;
    DWORD T = At<DWORD>(0x006FA941), L = At<DWORD>(0x006F706F), P = At<DWORD>(0x006F9AEF);
    CHECK(T != 0x048FE7C8 && At<DWORD>(0x006F7E74) == T + 0x28 && At<DWORD>(0x006F805F) == T + 2
          && At<DWORD>(0x006F769C) == T + 0x6C && At<DWORD>(0x006FA421) == T + 0x74, "table operands (T %08X)", T);
    CHECK(L != 0x048FE450 && At<DWORD>(0x006F8BC6) == L, "unlocked list %08X", L);
    CHECK(P != 0x04904EE8 && At<DWORD>(0x006F9B26) == P - 4 && At<DWORD>(0x006F86FB) == P, "pending list %08X", P);
    CHECK(At<DWORD>(0x006FA937) == 550, "parser max %u (TestAuto 400 -> 550)", At<DWORD>(0x006FA937));
    // unlocked getter past 200
    BYTE* rec = (BYTE*)(T + 500 * S);
    rec[0] = 0x77;
    At<DWORD>(UCNT) = 520;
    At<DWORD>(L + 510 * 4) = (DWORD)rec;
    CHECK((C1(0x006F7080, 510) & 0xFF) == 0x77, "FUN_006F7080 index 510");
    // save writer keeps 200: entries 0..249 unlocked, out buffer of 260 with a sentinel tail
    for (DWORD i = 0; i < 250; i++)
    {
        BYTE* r = (BYTE*)(T + i * S);
        r[0x6C] = 0xFF;                       // FUN_004821F0(0xFF) = always allowed
        *(DWORD*)(r + 0x28) = 0x6000 + i;
        At<DWORD>(L + i * 4) = (DWORD)r;
    }
    At<DWORD>(UCNT) = 250;
    static DWORD out[260];
    for (DWORD& o : out) o = 0xAAAAAAAA;
    DWORD sw = CallTarget(0x00B95AFC);
    DWORD n = sw && sw != 0x006F7610 ? C1(sw, (DWORD)out) : 0;
    CHECK(n == 200 && out[0] == 0x6000 && out[199] == 0x6000 + 199 && out[200] == 0xAAAAAAAA, "save writer: %u, %X %X %X",
          n, out[0], out[199], out[200]);
    At<DWORD>(UCNT) = 0;
    // co-op join sync (FUN_006F8030): 300 active cheats -> bool, count, 300 hashes through the game's stream
    for (DWORD i = 0; i < 300; i++)
    {
        BYTE* r = (BYTE*)(T + i * S);
        r[1] = 1; r[2] = 0;
        *(DWORD*)(r + 0x28) = 0x9000 + i;
    }
    At<DWORD>(CNT) = 300;
    static BYTE buf[2000];
    DWORD s[9] = {};
    s[0] = (DWORD)buf; s[1] = sizeof buf;
    C1(0x006F8030, (DWORD)s);
    DWORD cnt = 0, h0 = 0, h299 = 0, a[2];
    BYTE flag = 0;
    a[0] = (DWORD)&flag; Call(0x004D3420, (DWORD)s, 1, a);
    a[0] = (DWORD)&cnt; a[1] = 4; Call(0x00880090, (DWORD)s, 2, a);
    for (DWORD i = 0; i < 300 && i < cnt; i++)
    {
        DWORD h = 0;
        a[0] = (DWORD)&h; a[1] = 4; Call(0x00880090, (DWORD)s, 2, a);
        if (i == 0) h0 = h;
        if (i == 299) h299 = h;
    }
    CHECK(cnt == 300 && h0 == 0x9000 && h299 == 0x9000 + 299, "join sync: count %u, first %X, last %X", cnt, h0, h299);
    At<DWORD>(CNT) = 0;
    memset((void*)T, 0, 300 * S);
}

// ---- anim groups (animgroups.cpp): names array past the compiled-in 34, name lookups, guard -----------
static void TestAnimGroups()
{
    Out("-- anim groups\n");
    CHECK(CallTarget(0x0073E030) && CallTarget(0x0073E030) != 0x004B8A10, "count copy call not redirected");
    CHECK(At<BYTE>(0x004B8BAF) == 0xE9 && At<BYTE>(0x004B8BB4) == 0x8D, "parent link guard jump");
    HMODULE m = GetModuleHandleA("LimitAdjuster.asi");
    auto add = m ? (DWORD(__cdecl*)(const char*))GetProcAddress(m, "SrttLimits_AnimGroupsAdd") : nullptr;
    CHECK(add != nullptr, "SrttLimits_AnimGroupsAdd export");
    if (!add) return;
    // as if anim_groups.xtbl had: Bow (built-in), PepperSpray (built-in, other case), two new groups, a duplicate
    add("Bow"); add("PepperSpray"); add("SRTT_TestA"); add("srtt_testa"); DWORD n = add("SRTT_TestB");
    CHECK(n == 36 && At<DWORD>(0x067B6E14) == 36 && At<DWORD>(0x067B6E18) != 0x012FA0D8, "names: count %u", n);
    // FUN_004B8A10 would copy the count (it also builds the states table, which needs the files): do its copy
    At<DWORD>(0x0653838C) = At<DWORD>(0x067B6E14);
    DWORD p = C1(0x004B8BF0, (DWORD)"pistol"), a = C1(0x004B8BF0, (DWORD)"SRTT_TestA"), b = C1(0x004B8BF0, (DWORD)"srtt_testb"),
          g = C1(0x004B8BF0, (DWORD)"Genki"), x = C1(0x004B8BF0, (DWORD)"nope");
    CHECK(p == 2 && g == 33 && a == 34 && b == 35 && x == 0xFFFFFFFF, "FUN_004B8BF0: pistol %d genki %d A %d B %d nope %d",
          (int)p, (int)g, (int)a, (int)b, (int)x);
    At<DWORD>(0x0653838C) = 0;
    // co-op receiver guard (FUN_00A28680): jmp over "mov edi,[esp+0xC] / mov [eax+0x178],edi", next insn kept
    CHECK(At<BYTE>(0x00A286CE) == 0xE9 && At<BYTE>(0x00A286D7) == 0x90 && At<BYTE>(0x00A286D8) == 0x8B,
          "co-op receiver guard bytes");
    // crash log (test ini CrashLog=1): an IsBadReadPtr probe faults inside kernel32 -> must not be logged
    BOOL bad = IsBadReadPtr((void*)1, 4);
    char path[MAX_PATH], line[512];
    snprintf(path, MAX_PATH, "%s\\LimitAdjuster.log", g_Run);
    int exc = 0, on = 0;
    if (FILE* f = fopen(path, "r"))
    {
        while (fgets(line, sizeof line, f))
        {
            exc += strstr(line, "EXCEPTION C0000005") != nullptr;
            on += strstr(line, "IsBad*Ptr probe functions ignored") != nullptr;
        }
        fclose(f);
    }
    CHECK(bad && on == 1 && exc == 0, "IsBadReadPtr probe: result %d, filter line %d, logged exceptions %d", bad, on, exc);
}

// ---- animations (animprops.cpp): properties records + uint hash moved (7500, grown by TestAuto) ----
static void TestAnimProps()
{
    Out("-- animation properties\n");
    const DWORD N = 7500;                           // grown by TestAuto (ceiling)
    DWORD rec = At<DWORD>(0x00499F27), h = At<DWORD>(0x00499ED9);
    CHECK(rec != 0x0627F948 && h != 0x066A8800 && At<DWORD>(h) == 0x012A5774, "not moved: rec %08X hash %08X", rec, h);
    // every size / offset form of N
    CHECK(At<DWORD>(0x0049A17F) == N && At<DWORD>(0x0049A5F4) == N && At<DWORD>(0x004A4088) == N, "caps / modulo");
    CHECK(At<DWORD>(0x004A3F41) == 4 * N && At<DWORD>(0x004A3F64) == 8 + 4 * N && At<DWORD>(0x004A3F7B) == 4 + 8 * N
          && At<DWORD>(0x004A40C2) == 8 + 8 * N && At<DWORD>(0x004A3FF2) == 8 + 12 * N && At<DWORD>(0x004A3F4B) == h + 8
          && At<DWORD>(0x004A3F73) == h && At<DWORD>(0x004A3F83) == h + 8 + 4 * N + 4 * (N - 1),
          "hash method operands");
    CHECK(At<DWORD>(0x00499F2F) == rec && At<DWORD>(0x0049A07B) == rec, "record operands");
    // reset, fill all N via insert FUN_004A3FC0 (thiscall key, &value; keys = the game's name hash FUN_00DA2920),
    // one more fails, then the game's lookup by name FUN_004AB020 (bucket, chain, vtable compare, value)
    C0(0x004A3F40);
    CHECK(At<DWORD>(h + 4) == 0 && At<DWORD>(h + 8) == 0xFFFFFFFF && At<DWORD>(h + 8 + 4 * N - 4) == 0xFFFFFFFF
          && At<DWORD>(h + 8 + 4 * N) == 1 && At<DWORD>(h + 8 + 8 * N - 4) == 0xFFFFFFFF, "reset");
    static char names[7500][16];
    DWORD ok = 0;
    for (DWORD i = 0; i < N; i++)
    {
        snprintf(names[i], 16, "srtt_ap_%u", i);
        DWORD ha[2] = {(DWORD)names[i], 0};
        DWORD v = 0xA0000000 + i, a[2] = {Call(0x00DA2920, 0, 2, ha), (DWORD)&v};
        ok += (BYTE)Call(0x004A3FC0, h, 2, a);
    }
    DWORD more[2] = {0x12345, 0}, mv = 1;
    more[1] = (DWORD)&mv;
    BYTE full = (BYTE)Call(0x004A3FC0, h, 2, more);
    CHECK(ok == N && !full, "insert: %u of %u, extra %d", ok, N, full);
    DWORD right = 0;
    for (DWORD i = 0; i < N; i++) right += C1(0x004AB020, (DWORD)names[i]) == 0xA0000000 + i;
    CHECK(right == N && C1(0x004AB020, (DWORD)"srtt_ap_none") == 0, "lookup by name: %u of %u", right, N);
    C0(0x004A3F40);
}

// ---- animation trigger list pool (animprops.cpp): the game's append FUN_004B6B10 past 7500 ----
// FUN_004B6B10: esi = anim file record (+0x14 count, +0x18 list), ecx = time (frames), [esp+4] = trigger name index
static BYTE AddTrigger(DWORD rec, DWORD frame, DWORD name)
{
    BYTE r;
    __asm {
        push esi
        push name
        mov esi, rec
        mov ecx, frame
        mov eax, 0x004B6B10
        call eax
        mov r, al
        pop esi
    }
    return r;
}
static void TestTriggers()
{
    Out("-- animation triggers\n");
    const DWORD CAP = 22000;                        // grown by TestAuto
    DWORD pool = At<DWORD>(0x004B6B6A);
    CHECK(pool != 0x0646F9E0 && At<DWORD>(0x004B6B19) == CAP, "not moved: pool %08X cap %u", pool, At<DWORD>(0x004B6B19));
    // 400 records x 20 triggers = 8000 entries: every list contiguous in the new pool, duplicates refused
    static BYTE recs[400][0x24];
    memset(recs, 0, sizeof recs);
    DWORD ok = 0;
    for (DWORD r = 0; r < 400; r++)
        for (DWORD t = 0; t < 20; t++) ok += AddTrigger((DWORD)recs[r], t * 3, t % 5);
    BYTE dup = AddTrigger((DWORD)recs[399], 57, 4);   // same name + frame as t = 19
    DWORD good = 0;
    for (DWORD r = 0; r < 400; r++)
        good += *(DWORD*)(recs[r] + 0x14) == 20 && *(DWORD*)(recs[r] + 0x18) == pool + r * 20 * 8;
    CHECK(ok == 8000 && dup == 1 && good == 400 && At<DWORD>(0x06315C74) == 8000,
          "append: %u ok, dup %d, lists %u, count %u", ok, dup, good, At<DWORD>(0x06315C74));
    // full: the last entry fits, the next is refused
    static BYTE last[0x24];
    memset(last, 0, sizeof last);
    At<DWORD>(0x06315C74) = CAP - 1;
    BYTE a = AddTrigger((DWORD)last, 1, 1), b = AddTrigger((DWORD)last, 2, 2);
    CHECK(a == 1 && b == 0 && At<DWORD>(0x06315C74) == CAP && *(DWORD*)(last + 0x18) == pool + (CAP - 1) * 8,
          "full: last %d, over %d", a, b);
    At<DWORD>(0x06315C74) = 0;
}

// ---- EXPERIMENTAL extended anim file ids (animext.cpp), run mode "ext" (ini AnimFiles=9000) ----
// FUN_0049B390(edx = set, ecx = first entry, id, 0, 0) -> entry index or -1
static int SetFind(DWORD set, DWORD id)
{
    int r;
    __asm {
        push 0
        push 0
        push id
        mov edx, set
        xor ecx, ecx
        mov eax, 0x0049B390
        call eax
        add esp, 0xc
        mov r, eax
    }
    return r;
}
// NIBBLE: extended file n = the n-th id >= 0x2800 that isn't a multiple of 16 (anim set keys are)
static DWORD XId(DWORD n) { return 0x2800 + n / 15 * 16 + n % 15 + 1; }
static void TestAnimExt()
{
    Out("-- extended anim file ids\n");
    CHECK(At<BYTE>(0x0049A1CE) == 0xE9 && At<BYTE>(0x0049A657) == 0xE9 && At<BYTE>(0x004B6100) == 0xE9
          && At<BYTE>(0x0049B3A7) == 0xE9 && At<BYTE>(0x0049E485) == 0xE9, "caves");
    DWORD rec = At<DWORD>(0x004998FD);
    CHECK(rec != 0x0647E440 && At<DWORD>(0x004A8176) == XId(1499) + 1 && At<DWORD>(0x004A8129) == 0x24 * (XId(1499) + 1),
          "records %08X", rec);
    // 7600 names through find-or-add FUN_004B62B0: ids 0..7499, then 10240..10339; lookups agree
    static char names[7600][16];
    DWORD ok = 0, found = 0;
    for (DWORD i = 0; i < 7600; i++)
    {
        snprintf(names[i], 16, "srtt_ext_%u", i);
        DWORD want = i < 7500 ? i : XId(i - 7500);
        DWORD a[3] = {(DWORD)names[i], 0, 0};
        ok += Call(0x004B62B0, 0, 3, a) == want;
    }
    for (DWORD i = 0; i < 7600; i++)
    {
        DWORD want = i < 7500 ? i : XId(i - 7500);
        DWORD ha[2] = {(DWORD)names[i], 0};
        found += C1(0x004AA5F0, Call(0x00DA2920, 0, 2, ha)) == want;
    }
    CHECK(ok == 7600 && found == 7600 && At<DWORD>(0x06315C78) == XId(99) + 1, "alloc %u, lookup %u, count %u", ok, found,
          At<DWORD>(0x06315C78));
    // FUN_004A98A0's bound check accepts an extended id (record exists), rejects past the count
    // decoder: a set with an extended file entry, a normal file entry and an action entry
    static BYTE entries[3][0x84];
    static BYTE set[0x60];
    memset(entries, 0, sizeof entries);
    memset(set, 0, sizeof set);
    *(DWORD*)(entries[0] + 8) = 0x2800 + 42; entries[0][0x80] = 1;
    *(DWORD*)(entries[1] + 8) = 123;        entries[1][0x80] = 1;
    *(DWORD*)(entries[2] + 0xC) = 7505;     entries[2][0x80] = 1;
    At<DWORD>(0x06538390) = 7589;                   // action id top (set at anim init; 7589 live 10-16)
    *(DWORD*)(set + 0x48) = 3;
    *(DWORD*)(set + 0x4C) = (DWORD)entries;
    int e0 = SetFind((DWORD)set, 0x2800 + 42), e1 = SetFind((DWORD)set, 123), e2 = SetFind((DWORD)set, 7505),
        miss = SetFind((DWORD)set, 0x2800 + 43);
    CHECK(e0 == 0 && e1 == 1 && e2 == 2 && miss == -1, "decoder: ext %d file %d action %d miss %d", e0, e1, e2, miss);
    // KEYS: an entry +4 key inside the extended range but past the allocated ids (count 0x2800 + 100) is a key, not a
    // file (the player-slide bug, 10-24): entry 3 key 0x2800 + 1000 is found through the key path
    static BYTE kentries[4][0x84];
    memcpy(kentries, entries, sizeof entries);
    memset(kentries[3], 0, 0x84);
    *(DWORD*)(kentries[3] + 4) = 0x2800 + 0x40; kentries[3][0x80] = 1;     // multiple of 16, below the count
    At<DWORD>(0x067B6E34) = 7603;
    *(DWORD*)(set + 0x48) = 4;
    *(DWORD*)(set + 0x4C) = (DWORD)kentries;
    int ek = SetFind((DWORD)set, 0x2800 + 0x40);
    CHECK(ek == 3, "decoder: key in the extended range %d", ek);
    At<DWORD>(0x067B6E34) = 0;
    At<DWORD>(0x06538390) = 0;
    // FREE_SCAN: gap records stay zeroed; the three free-record scans are caves; a FULL table reuses a freed real
    // record (FUN_004B6100's scan) and never hands out a gap id (7500..10239 = actions)
    DWORD cap = XId(1499) + 1;
    CHECK(At<DWORD>(rec + 0x24 * 7500 + 4) == 0 && At<DWORD>(rec + 0x24 * (0x2800 - 1) + 4) == 0
          && At<BYTE>(0x0049A1EB) == 0xE9 && At<BYTE>(0x0049A674) == 0xE9 && At<BYTE>(0x004B6118) == 0xE9,
          "gap records / scan caves: %X %X %02X %02X %02X rec0 %X", At<DWORD>(rec + 0x24 * 7500 + 4), At<DWORD>(rec + 0x24 * (0x2800 - 1) + 4), At<BYTE>(0x0049A1EB), At<BYTE>(0x0049A674), At<BYTE>(0x004B6118), At<DWORD>(rec + 4));
    for (DWORD i = 0x2800 + 100; i < cap; i++) At<DWORD>(rec + 0x24 * i + 4) = 0x5EED0000 + i;
    At<DWORD>(0x06315C78) = cap;
    DWORD full = C0(0x004B6100);
    At<DWORD>(rec + 0x24 * 7000 + 4) = 0;
    DWORD reuse = C0(0x004B6100);
    At<DWORD>(rec + 0x24 * 7000 + 4) = 1;
    At<DWORD>(rec + 0x24 * (0x2800 + 1234) + 4) = 0;
    DWORD reuseExt = C0(0x004B6100);
    CHECK(full == 0xFFFFFFFF && reuse == 7000 && reuseExt == 0x2800 + 1234, "full table: none %X, freed %u, freed ext %X",
          full, reuse, reuseExt);
    // clean up the file tables
    memset((void*)rec, 0, 0x24 * cap);
    memset((void*)At<DWORD>(0x004A8140), 0xFF, 4 * At<DWORD>(0x004AA626));
    At<DWORD>(0x06315C78) = 0;
    At<DWORD>(0x04758900) = 0;
    // [Auto] "animation files": 9000 -> 12000 needed + 10% = 13200 (new tables, every site, properties follow);
    // refused while a file is allocated; then 7600 names allocate as before (ids 10240.. in the new table)
    HMODULE m = GetModuleHandleA("LimitAdjuster.asi");
    auto need = m ? (DWORD(__cdecl*)(const char*, DWORD))GetProcAddress(m, "SrttLimits_Need") : nullptr;
    CHECK(need != nullptr, "SrttLimits_Need");
    if (!need) return;
    At<DWORD>(0x06315C78) = 1;
    CHECK(need("animation files", 12000) == 9000, "anim files grown while in use");
    At<DWORD>(0x06315C78) = 0;
    DWORD c = need("animation files", 12000);
    DWORD rec2 = At<DWORD>(0x004998FD);
    CHECK(c == 13200 && rec2 != rec && At<DWORD>(0x004A8176) == XId(13200 - 7500 - 1) + 1
          && At<DWORD>(0x004A8129) == 0x24 * (XId(13200 - 7500 - 1) + 1) && At<BYTE>(0x0049A1EB) == 0xE9
          && need("animations", 1) == 13200, "anim files grow: %u, records %08X", c, rec2);
    ok = 0;
    for (DWORD i = 0; i < 7600; i++)
    {
        DWORD want = i < 7500 ? i : XId(i - 7500);
        DWORD a[3] = {(DWORD)names[i], 0, 0};
        ok += Call(0x004B62B0, 0, 3, a) == want;
    }
    CHECK(ok == 7600 && At<DWORD>(0x06315C78) == XId(99) + 1, "alloc after grow %u", ok);
    memset((void*)rec2, 0, 0x24 * 7500);
    memset((void*)(rec2 + 0x24 * 0x2800), 0, 0x24 * (XId(13200 - 7500 - 1) + 1 - 0x2800));
    memset((void*)At<DWORD>(0x004A8140), 0xFF, 4 * At<DWORD>(0x004AA626));
    At<DWORD>(0x06315C78) = 0;
    At<DWORD>(0x04758900) = 0;
}

// ---- ai personalities (personalities.cpp): table moved, accessors past 20, not-found = 0xFF ----
static void TestPersonalities()
{
    Out("-- ai personalities\n");
    DWORD t = At<DWORD>(0x0050665D);
    CHECK(t != 0x047BFAD0 && At<DWORD>(0x00506669) == t && At<DWORD>(0x00506812) == t + 6 && At<DWORD>(0x00506B9C) == t
          && At<DWORD>(0x00506C1A) == t, "not moved: %08X", t);
    CHECK(At<BYTE>(0x00506BA9) == 0xFF && At<BYTE>(0x0111ABA9) == 0xFF && At<BYTE>(0x00506826) >= 64, "not-found / cap bytes");
    // FUN_00506650(index): record for index < count, else record 0
    At<BYTE>(0x047BFAC8) = 200;
    DWORD right = 0;
    for (DWORD i = 0; i < 200; i++) right += C1(0x00506650, i) == t + i * 0x20;
    CHECK(right == 200 && C1(0x00506650, 0xFF) == t, "accessor: %u of 200", right);
    // FUN_00506B40(character): index byte at +0x314
    static BYTE ch[0x400];
    ch[0x314] = 150;
    CHECK(C1(0x00506B40, (DWORD)ch) == t + 150 * 0x20, "character accessor");
    // FUN_00506B70(name): unknown -> 0xFF (was 0x14 = a real index now)
    CHECK((BYTE)C1(0x00506B70, (DWORD)"srtt no such personality") == 0xFF, "not-found index");
    At<BYTE>(0x047BFAC8) = 0;
}

static const wchar_t* __cdecl GangText(const char* name, int);
static const char* __cdecl SameText(const char* s);
// ---- AI behaviours (behaviors.cpp): the game's own reader, finder and choice on made-up tables ----
static XNode* g_BhRoot;
static XNode* __cdecl BhOpen(const char*, void*, int) { return g_BhRoot; }
static DWORD __cdecl BhZero() { return 0; }
static void ReadBehaviors(int n, int weapons, int special)
{
    static char names[130][8];
    const char* const* classes = (const char* const*)0x0118CDF8;
    g_NodeN = 0;
    g_BhRoot = NewNode("Table");
    for (int i = 0; i < n; i++)
    {
        snprintf(names[i], 8, "B%03d", i);
        XNode* b = AddChild(g_BhRoot, NewNode("Behavior"));
        AddChild(b, NewNode("Name", names[i]));
        AddChild(b, NewNode("combat_aggression", "4"));
        XNode* h = AddChild(b, NewNode("Human_Description"));
        for (int k = 0; k < weapons; k++) AddChild(AddChild(h, NewNode("human_elm")), NewNode("Weapon_Class", classes[i == special ? 13 : 0]));
        AddChild(b, NewNode("Actions"));
        AddChild(b, NewNode("Goals"));
    }
    At<DWORD>(0x04768F70) = 0;
    Call(0x004F1920, 0, 0, nullptr);
}
static void TestBehaviors()
{
    Out("-- ai behaviours\n");
    enum : DWORD { COUNT_B = 0x04768DC8, COUNT_W = 0x047635C0 };
    const DWORD t = At<DWORD>(0x004F2493), w = At<DWORD>(0x004F1A5D);
    CHECK(t != 0x047635C8 && w != 0x04762D00 && At<BYTE>(0x004F198B) == 127 && At<DWORD>(0x004F1A46) == 2048, "not raised: %08X %08X", t, w);
    static const struct { DWORD at; void* to; } FAKES[] = {
        {0x00DB0B90, (void*)BhOpen}, {0x00DAFBC0, (void*)FakeClose}, {0x004F1420, (void*)BhZero}, {0x004F1780, (void*)BhZero},
        {0x0096E960, (void*)BhZero}, {0x009B9740, (void*)BhZero}, {0x00941300, (void*)BhZero}};
    const int F = sizeof FAKES / sizeof *FAKES;
    BYTE keep[F][5];
    for (int i = 0; i < F; i++) SetJmp(FAKES[i].at, FAKES[i].to, keep[i]);
    static BYTE human[0x2000], state[0x100], info[0x40];
    At<DWORD>((DWORD)human + 0x1DA8) = (DWORD)state;
    At<DWORD>((DWORD)human + 0xF0) = (DWORD)info;
    DWORD& at = At<DWORD>((DWORD)human + 0x31C);
    auto name = [&](DWORD i) { return (const char*)(t + i * 0x200 + 4); };

    ReadBehaviors(44, 3, -1);                           // as in the game: nothing is added
    CHECK(At<DWORD>(COUNT_B) == 44 && At<DWORD>(COUNT_W) == 132 && !strcmp(name(43), "B043"), "44: %u / %u", At<DWORD>(COUNT_B), At<DWORD>(COUNT_W));
    ReadBehaviors(60, 5, 55);
    CHECK(At<DWORD>(COUNT_B) == 61 && At<DWORD>(COUNT_W) == 300, "60: %u / %u", At<DWORD>(COUNT_B), At<DWORD>(COUNT_W));
    int wrong = 0;
    for (DWORD i = 0; i < 60; i++)
    {
        const DWORD at2 = i < 44 ? i : i + 1;
        char n[8];
        snprintf(n, 8, "B%03u", i);
        if (strcmp(name(at2), n) || At<DWORD>(t + at2 * 0x200) != at2 || C1(0x004F15C0, (DWORD)n) != at2) wrong++;
        for (DWORD k = 0; k < 5; k++) if (At<DWORD>(w + (i * 5 + k) * 0x10 + 0xC) != t + at2 * 0x200) wrong++;
    }
    CHECK(!wrong, "%d records or entries in the wrong place", wrong);
    CHECK(!*name(44) && (At<BYTE>(t + 44 * 0x200 + 0x1FF) & 1) && C1(0x004F15C0, (DWORD)"no such") == 44, "number 44 isn't kept free");
    // FUN_004F2470 (human, number): the behaviour itself; 44 and numbers past the end: the best one for the weapon
    auto set = [&](DWORD n) { DWORD a[2] = {(DWORD)human, n}; at = 0; return Call(0x004F2470, 0, 2, a) & 0xFF; };
    CHECK(set(43) == 1 && at == t + 43 * 0x200 && set(50) == 1 && at == t + 50 * 0x200 && At<DWORD>((DWORD)state + 0xE4) == 50, "set by number");
    CHECK(set(44) == 0 && at == t + 56 * 0x200 && set(61) == 0 && at == t + 56 * 0x200, "none: %08X, not record 56", at);
    // FUN_004F15A0 (human, number): the pointer only
    auto point = [&](DWORD n) { DWORD a[2] = {(DWORD)human, n}; at = 1; Call(0x004F15A0, 0, 2, a); return at; };
    CHECK(point(60) == t + 60 * 0x200 && point(44) == 1 && point(61) == 1 && point(2) == t + 0x400, "pointer by number");
    ReadBehaviors(130, 1, -1);                          // too many: the rest is left out
    CHECK(At<DWORD>(COUNT_B) == 127 && !strcmp(name(126), "B125"), "130: %u", At<DWORD>(COUNT_B));
    for (int i = 0; i < F; i++) memcpy((void*)FAKES[i].at, keep[i], 5);
    At<DWORD>(COUNT_B) = At<DWORD>(COUNT_W) = 0;
}

// ---- damage types from ammo.xtbl in <Damage_Resist> (content_resist.cpp): the game's own reader, then a hit at each place ----
static DWORD g_DrPlayer, g_DrEdi, g_DrEbp, g_DrCall;
static float g_DrFactor;
static DWORD __cdecl DrPlayer() { return g_DrPlayer; }
static void __declspec(naked) DrHit()                   // FUN_009DCDD0(player, 0) as the three places call it
{
    __asm
    {
        pushad
        mov edi, g_DrEdi
        mov ebp, g_DrEbp
        push 0
        push g_DrPlayer
        call g_DrCall
        add esp, 8
        fstp g_DrFactor
        popad
        ret
    }
}
static void TestDamageTypes()
{
    Out("-- damage types\n");
    CHECK(CallTarget(0x0071D764) != 0x0071ADE0 && CallTarget(0x00968DCE) != 0x009DCDD0 && CallTarget(0x0096AA08) != 0x009DCDD0
          && CallTarget(0x0096ADFF) != 0x009DCDD0, "not patched");
    static const struct { DWORD at; void* to; } FAKES[] = {
        {0x008491C0, (void*)GangText}, {0x00A73AF0, (void*)SameText}, {0x009D99C0, (void*)DrPlayer}};
    BYTE keep[3][5];
    for (int i = 0; i < 3; i++) SetJmp(FAKES[i].at, FAKES[i].to, keep[i]);
    const DWORD table = At<DWORD>(0x0071A4F2), oldCount = At<DWORD>(0x04929C9C), oldAmmo = At<DWORD>(0x05CD39EC), oldAmmoN = At<DWORD>(0x05CD39E8);
    static BYTE saved[8 * 0x100], player[0x3000];
    memcpy(saved, (void*)table, sizeof saved);
    // ammo {name, hash, flags}
    static DWORD ammo[4][12];
    static const char* const AMMO[] = {"XM25 Laser", "Stun Charge", "Bullet Pistol", "Bullet Incendiary"};
    static const DWORD BITS[] = {0x60C, 8, 0xC, 0x10C};
    for (int i = 0; i < 4; i++)
    {
        const DWORD a[3] = {(DWORD)AMMO[i], 0, 0xFFFFFFFF};
        ammo[i][0] = (DWORD)AMMO[i]; Call(0x00DA2A90, (DWORD)&ammo[i][1], 3, a); ammo[i][2] = BITS[i];
    }
    At<DWORD>(0x05CD39EC) = (DWORD)ammo; At<DWORD>(0x05CD39E8) = 4;
    static const struct { const char *source, *percent; } ALL[] = {
        {"laser", "50"}, {"Laser", "80"}, {"Stun Charge", "100"}, {"penetrating", "50"}, {"bullet", "10"}, {"typo", "90"}, {"incendiary", "25"}};
    const int N = sizeof ALL / sizeof *ALL;
    for (int i = 0; i < N; i++)
    {
        g_NodeN = 0;
        XNode* u = NewNode("Unlockable");
        XNode* d = AddChild(AddChild(u, NewNode("Type")), NewNode("Damage_Resist"));
        AddChild(d, NewNode("Source", ALL[i].source)); AddChild(d, NewNode("Resist_Percent", ALL[i].percent));
        AddChild(u, NewNode("DisplayName", "x")); AddChild(u, NewNode("Description", "x")); AddChild(u, NewNode("Category", "Damage"));
        AddChild(AddChild(u, NewNode("Image_Source")), NewNode("Filename", "x.tga")); AddChild(u, NewNode("Price", "1"));
        BYTE* record = (BYTE*)table + i * 0x100;
        memset(record, 0xCC, 0x100);
        const DWORD a[3] = {(DWORD)"test", (DWORD)u, 0};
        Call(0x0071D390, (DWORD)record, 3, a);
        CHECK(*(int*)(record + 4) == 9 && *(int*)(record + 8) == (i == 4 ? 0 : -1) && !record[0xE0], "'%s': kind %d, source %d", ALL[i].source,
              *(int*)(record + 4), *(int*)(record + 8));
    }
    At<DWORD>(0x04929C9C) = N;
    g_DrPlayer = (DWORD)player;
    for (int i = 0; i < 5; i++) ((float*)(player + 0x2758))[i] = 1;
    static BYTE weapon[0x200], frame[0x40];
    static DWORD hit[2];
    hit[0] = (DWORD)weapon;
    *(DWORD*)(frame + 0x24) = (DWORD)weapon;
    auto take = [&](DWORD site, int a)                  // a = ammo, -1 = none
    {
        *(DWORD*)(weapon + 0x110) = a < 0 ? 0 : (DWORD)ammo[a];
        g_DrCall = CallTarget(site);
        g_DrEdi = site == 0x00968DCE ? (DWORD)hit : (DWORD)weapon;
        g_DrEbp = (DWORD)frame;
        DrHit();
        return g_DrFactor;
    };
    auto near_ = [](float a, float b) { return fabsf(a - b) < 0.0001f; };
    CHECK(take(0x00968DCE, 0) == 1, "nothing unlocked: %g", g_DrFactor);
    for (int i = 0; i < N; i++) ((BYTE*)table)[i * 0x100 + 0xE0] = i != 1;
    for (DWORD site : {0x00968DCEu, 0x0096AA08u, 0x0096ADFFu})
    {
        CHECK(near_(take(site, 0), 0.25f), "%08X laser: %g", site, g_DrFactor);          // laser 50 % x penetrating 50 %
        CHECK(near_(take(site, 1), 0), "%08X stun gun: %g", site, g_DrFactor);
        CHECK(near_(take(site, 2), 1), "%08X pistol: %g", site, g_DrFactor);
        CHECK(near_(take(site, 3), 0.75f), "%08X incendiary: %g", site, g_DrFactor);
        CHECK(near_(take(site, -1), 1), "%08X no ammo: %g", site, g_DrFactor);
    }
    ((BYTE*)table)[1 * 0x100 + 0xE0] = 1;               // the higher level counts, not both
    CHECK(near_(take(0x00968DCE, 0), 0.1f), "laser 80 %%: %g", g_DrFactor);
    ((float*)(player + 0x2758))[0] = 0.5f;              // on top of the game's own bullet resistance
    CHECK(near_(take(0x00968DCE, 0), 0.05f) && near_(take(0x00968DCE, 2), 0.5f), "with bullet 50 %%: %g", g_DrFactor);
    *(DWORD*)(frame + 0x24) = 0;
    CHECK(near_(take(0x0096ADFF, 0), 0.5f), "explosion without a weapon: %g", g_DrFactor);
    memcpy((void*)table, saved, sizeof saved);
    At<DWORD>(0x04929C9C) = oldCount; At<DWORD>(0x05CD39EC) = oldAmmo; At<DWORD>(0x05CD39E8) = oldAmmoN;
    for (int i = 0; i < 3; i++) memcpy((void*)FAKES[i].at, keep[i], 5);
}

// ---- spawn ranks (ranks.cpp): table + rotation counters moved; the game's lookup by name over 300 ranks ----
static DWORD __cdecl RankNo() { return 0; }
static void TestRanks()
{
    Out("-- spawn ranks\n");
    {
        DWORD find = CallTarget(0x00BE9290), use = CallTarget(0x009D2BC5);
        CHECK(find != 0x00B800B0 && CallTarget(0x00BE92BE) == find && CallTarget(0x00BE92EC) == find && use != 0x009B9A60, "rank log not patched");
        CHECK(C1(find, (DWORD)"no_such_weapon") == 0 && C1(find, 0) == 0, "unknown rank weapon");
        static const char* rank = "Test Rank";
        static const char* shield = "RiotShield";
        static const char* gun = "test_gun";
        static BYTE info[0x40], who[0x100];
        *(const char***)(info + 0x28) = &rank;
        *(BYTE**)(who + 0xF0) = info;
        DWORD a[2] = {(DWORD)who, (DWORD)&shield};
        CHECK((Call(use, 0, 2, a) & 0xFF) == 1, "rank weapon that every character can use");
        BYTE keep[5];
        SetJmp(0x009B9A60, (void*)RankNo, keep);
        a[1] = (DWORD)&gun;
        CHECK((Call(use, 0, 2, a) & 0xFF) == 0 && (Call(use, 0, 2, a) & 0xFF) == 0, "rank weapon without animations");
        memcpy((void*)0x009B9A60, keep, 5);
    }
    DWORD t = At<DWORD>(0x00BE89C2), rot = At<DWORD>(0x00BE9500);
    CHECK(t != 0x05EB1A20 && rot != 0x05EB07D0 && At<DWORD>(0x00BE94E7) == t && At<DWORD>(0x00BE9513) == rot
          && At<DWORD>(0x00BE8FE2) == t && At<DWORD>(0x0100FA08) == 0x05EB1A38, "not moved: table %08X rot %08X", t, rot);
    // FUN_00BE89B0(name): rank whose +0 name matches (stricmp), else the table base
    static char names[300][16];
    for (DWORD i = 0; i < 300; i++)
    {
        snprintf(names[i], 16, "srtt_rank_%u", i);
        *(DWORD*)(t + i * 0x698) = (DWORD)names[i];
    }
    At<DWORD>(0x05EB1998) = 300;
    DWORD right = 0;
    for (DWORD i = 0; i < 300; i++) right += C1(0x00BE89B0, (DWORD)names[i]) == t + i * 0x698;
    CHECK(right == 300 && C1(0x00BE89B0, (DWORD)"srtt_rank_none") == t, "rank lookup: %u of 300", right);
    At<DWORD>(0x05EB1998) = 0;
    memset((void*)t, 0, 300 * 0x698);
}

// ---- explosions / effects / vfx (effects.cpp): the game's getters past the old room ---------------
static void TestEffects()
{
    Out("-- explosions / effects / vfx\n");
    // explosions: name lookup FUN_0058F710(&hash) past 100 (TestAuto grew 256 -> 330)
    DWORD X = At<DWORD>(0x0058F0EE);
    CHECK(X != 0x047D6BC0 && At<DWORD>(0x0058F724) == X + 0x20 && At<DWORD>(0x0058F742) == X, "explosion operands");
    CHECK(CallTarget(0x005D1A05) && CallTarget(0x005D1A05) != 0x0058F580, "explosion load call not redirected");
    At<DWORD>(0x047D6B04) = 320;
    At<DWORD>(X + 310 * 0xEC + 0x20) = 0x5EED0310;
    DWORD h = 0x5EED0310, bad = 0x12345;
    CHECK(C1(0x0058F710, (DWORD)&h) == X + 310 * 0xEC && C1(0x0058F710, (DWORD)&bad) == 0, "explosion lookup past 100");
    At<DWORD>(0x047D6B04) = 0;
    // effects: cap 1210 (TestAuto 1024 -> 1210) in every bound, getter + flag clear past 675
    DWORD E = At<DWORD>(0x005C2EB7), cap = At<DWORD>(0x005C36EC);
    CHECK(E != 0x04844148 && cap == 1210 && At<DWORD>(0x005C2EAA) == cap && At<DWORD>(0x005C3FA3) == cap
          && At<DWORD>(0x005C3F27) == cap && At<DWORD>(0x005CCE45) == cap, "effect bounds (cap %u)", cap);
    CHECK(At<DWORD>(0x005C2E8C) == cap * 0x98 && At<DWORD>(0x005C3F1C) == cap - 606 && At<DWORD>(0x005C3F17) == E + 606 * 0x98 + 0x89,
          "effect byte bound / unload");
    CHECK(At<DWORD>(0x012ECBAC) == cap * 2 && At<DWORD>(0x012ECBB0) != 0x012ECBBC
          && At<DWORD>(At<DWORD>(0x012ECBB0) + (cap * 2 - 1) * 4) == 0x7FFFFFFF, "effect name set %u", At<DWORD>(0x012ECBAC));
    At<BYTE>(E + 1200 * 0x98 + 0x89) |= 2;
    CHECK(C1(0x005C2EA0, 1200) == E + 1200 * 0x98 && C1(0x005C2EA0, 1210) == 0, "effect getter past 675");
    C0(0x005C2E70);                                       // clears the loaded flag on every slot
    CHECK(C1(0x005C2EA0, 1200) == 0, "flag clear didn't reach slot 1200");
    // vfx: getter FUN_005C2F00 by the live count; unload start = cap
    DWORD V = At<DWORD>(0x005C2F18), vcap = At<DWORD>(0x005C3EC7);
    CHECK(V != 0x0485D210 && vcap == 1210 && At<DWORD>(0x005C3ECC) == V + vcap * 0xB8 + 0x94
          && At<DWORD>(0x005C3F0B) == V + 529 * 0xB8 + 0x94, "vfx operands / unload (cap %u)", vcap);
    At<DWORD>(0x0484413C) = 1100;
    CHECK(C1(0x005C2F00, 1050) == V + 1050 * 0xB8 && C1(0x005C2F00, 1100) == 0, "vfx getter past 600");
    At<DWORD>(0x0484413C) = 0;
    CHECK(CallTarget(0x005D171C) && CallTarget(0x005D171C) != 0x005CD360, "effect load call not redirected");
    // explosion damage targets: 3 calls -> one wrapper, leas -> [ebp+0x1C], query call + append check stubs
    DWORD W = CallTarget(0x00593308);
    CHECK(W && W != 0x005913F0 && CallTarget(0x00593DFB) == W && CallTarget(0x005944FB) == W, "explosion damage calls wrapped");
    CHECK(At<DWORD>(0x00591422) == 0x901C458D && At<DWORD>(0x005914C0) == 0x901C4D8D, "explosion target leas");
    CHECK(CallTarget(0x005906F0) && CallTarget(0x005906F0) != 0x0075C350 && CallTarget(0x00591440) == 0x005905C0, "explosion query call");
    CHECK(At<BYTE>(0x00590864) == 0xE9 && At<BYTE>(0x00590871) == 0x90, "explosion append check jmp");
}

// ---- container registry (customization.cpp): the game's insert / find / remove past 9000 ---------------
static void TestContainers()
{
    Out("-- container registry\n");
    DWORD M = At<DWORD>(0x00DB778C);
    CHECK(M != 0x05ED8868 && At<DWORD>(0x00856B1C) == M + 6 && At<DWORD>(M) == 0x0124D0E0, "registry moved (%08X)", M);
    const DWORD N = 40000;                          // past 32767: the indexes are unsigned 16-bit
    static char names[N][24];
    int fail = 0, dup = 0;
    for (DWORD i = 0; i < N; i++)
    {
        snprintf(names[i], 24, "selftest_cont_%u", i);
        DWORD a = (DWORD)names[i];
        DWORD idx = Call(0x00DB3E00, M, 1, &a) & 0xFFFF;     // insert -> entry index
        if (idx == 0xFFFF) { fail++; continue; }
        DWORD vx = At<DWORD>(0x00DB77A8) - M;                   // values offset from the patched operand
        if (At<DWORD>(M + vx + idx * 4)) dup++;
        At<DWORD>(M + vx + idx * 4) = 0x50000000 + i;
    }
    CHECK(fail == 0 && dup == 0, "insert: %d failed, %d reused slots", fail, dup);
    int bad = 0;
    for (DWORD i = 0; i < N; i += 7)
        bad += C1(0x00DB7770, (DWORD)names[i]) != 0x50000000 + i;
    CHECK(bad == 0, "%d lookups through FUN_00DB7770 wrong", bad);
    DWORD a = (DWORD)names[11000];
    Call(0x00DB60D0, M, 1, &a);                                 // remove
    CHECK(C1(0x00DB7770, (DWORD)names[11000]) == 0 && C1(0x00DB7770, (DWORD)names[10999]) == 0x50000000 + 10999,
          "remove past 9000");
}

// ---- auto-sizing of the memory pools, name lists, container registry, stream banks (2026-12-22) ----
// each: enough / refused while in use / grown / ceiling; the later tests run the game's code on the results
typedef DWORD(__cdecl* NeedFn)(const char*, DWORD);
static const DWORD STR_VT = 0x011223EC;                 // vtable of the string pools (customization.cpp CUSTSTR_VT)

static void CheckImmPool(NeedFn need, const char* name, DWORD obj, DWORD immA, DWORD immB, DWORD enough, DWORD start,
                         DWORD more, DWORD grown, DWORD max)
{
    CHECK(need(name, enough) == start && At<DWORD>(immA) == start && At<DWORD>(immB) == start, "%s enough", name);
    At<DWORD>(obj + 0x38) = 1;                          // the game allocated the block
    CHECK(need(name, more) == start && At<DWORD>(immA) == start, "%s grown after set-up", name);
    At<DWORD>(obj + 0x38) = 0;
    DWORD c = need(name, more);
    CHECK(c == grown && At<DWORD>(immA) == grown && At<DWORD>(immB) == grown, "%s grow: %X", name, c);
    c = need(name, max + 0x1000000);
    CHECK(c == max && At<DWORD>(immA) == max && At<DWORD>(immB) == max, "%s ceiling: %X", name, c);
}

static bool WritableTo(DWORD buf, DWORD size)
{
    return buf && !IsBadWritePtr((void*)buf, 1) && !IsBadWritePtr((void*)(buf + size - 1), 1);
}

// The pools of character_definitions.xtbl, set up and filled by the game's own functions. The loader of the table
// is replaced by one that takes the memory a big table needs, through the game's allocator.
static DWORD g_DefLoads, g_DefArgs, g_DefFails;
static DWORD __cdecl FakeDefLoad(DWORD pool, DWORD a, DWORD b, DWORD c)
{
    g_DefLoads++;
    g_DefArgs += pool == 0x05E9FBE0 && a == 0x01193C80 && b == 0x0112088C && c == 0;
    for (int i = 0; i < 4000; i++)
    {
        DWORD args[4] = { 105, 0, 0, 0 }, p = Call(0x00DB1640, pool, 4, args);
        if (!p || !WritableTo(p, 105)) g_DefFails++;
        else memset((void*)p, 0xCC, 105);
    }
    return 0;
}
__declspec(naked) static void FakeDefLoadStub()         // ecx = pool, 3 stack arguments, caller cleans up
{
    __asm {
        push dword ptr [esp + 12]
        push dword ptr [esp + 12]
        push dword ptr [esp + 12]
        push ecx
        call FakeDefLoad
        add esp, 16
        ret
    }
}

// gang styles: the game's loader and lookups, a base table past the old 20 and a DLC table that comes and goes
static DWORD __cdecl StyleText(const char*) { return 1; }
static void __fastcall StylePool(void*, void*, DWORD, DWORD, DWORD) {}
static void TestGangStyles()
{
    Out("-- gang styles\n");
    static const struct { DWORD at; void* to; } FAKES[] = {
        {0x00DB0B90, (void*)FakeOpen}, {0x00DAFB50, (void*)FakeClose}, {0x00848FB0, (void*)StyleText}, {0x00DB4BD0, (void*)StylePool}};
    BYTE keep[4][5];
    for (int i = 0; i < 4; i++) SetJmp(FAKES[i].at, FAKES[i].to, keep[i]);
    XNode* root = g_CsRoot;
    DWORD chars = At<DWORD>(0x05EA4108), base = At<DWORD>(0x05EA410C);
    At<DWORD>(0x05EA4108) = At<DWORD>(0x05EA410C) = 0;
    static char names[130][16];
    auto table = [&](int from, int to, const char* framework)
    {
        g_NodeN = 0;
        g_CsRoot = NewNode("Table");
        for (int i = from; i < to; i++)
        {
            snprintf(names[i], 16, "style%d", i);
            XNode* c = AddChild(g_CsRoot, NewNode("category"));
            AddChild(c, NewNode("Name", names[i])); AddChild(c, NewNode("Display_name", "x"));
            if (i % 2) AddChild(AddChild(c, NewNode("Flags")), NewNode("Flag", "locked"));
            if (framework) AddChild(c, NewNode("Framework", framework));
        }
        DWORD a[2] = {(DWORD)"x.xtbl", (DWORD)(framework ? framework : "main")};
        Call(0x00BE8350, 0, 2, a);
    };
    auto find = [](int i) { return C1(0x00BE7500, (DWORD)names[i]); };
    const DWORD T = At<DWORD>(0x00BE8417);
    CHECK(T != 0x05EAE590, "table not moved");
    table(0, 40, nullptr);
    table(40, 42, "dlc2");
    CHECK(At<DWORD>(0x05EA4110) == 42 && At<DWORD>(0x05EA4114) == 40, "%u styles, %u base", At<DWORD>(0x05EA4110), At<DWORD>(0x05EA4114));
    int wrong = 0;
    for (int i = 0; i < 42; i++)
    {
        DWORD h = Hash(names[i]), s = T + i * 0xC;
        wrong += find(i) != s || C1(0x00BE74C0, h) != s || At<DWORD>(s) != h || (At<BYTE>(s + 9) & 1) != i % 2;
    }
    CHECK(!wrong, "%d styles wrong", wrong);
    C1(0x00838C30, Hash(names[41]));                    // unlock
    CHECK(!(At<BYTE>(T + 41 * 0xC + 9) & 1) && (At<BYTE>(T + 39 * 0xC + 9) & 1), "unlocked the wrong style");
    C0(0x00BE7170);                                     // DLC unload
    CHECK(At<DWORD>(0x05EA4110) == 40 && !find(40) && !find(41) && find(39) == T + 39 * 0xC, "DLC unload: %u", At<DWORD>(0x05EA4110));
    table(40, 42, "dlc2");
    CHECK(find(41) == T + 41 * 0xC, "DLC loaded again");
    table(42, 130, "dlc3");
    CHECK(At<DWORD>(0x05EA4110) == 127 && find(126) == T + 126 * 0xC && !find(127), "full: %u", At<DWORD>(0x05EA4110));
    C0(0x00BE7170);
    g_CsRoot = root;
    At<DWORD>(0x05EA4108) = chars; At<DWORD>(0x05EA410C) = base;
    for (int i = 0; i < 4; i++) memcpy((void*)FAKES[i].at, keep[i], 5);
}

static void TestDefinitionPools()
{
    Out("-- character definition pools\n");
    const DWORD STR = 0x05E9FB80, DATA = 0x05E9FBE0;
    // strings
    DWORD init[3] = { 0x05E9AB70, 0x5000, 0x01193D24 };
    Call(0x00DB4CA0, STR, 3, init);
    At<DWORD>(STR) = STR_VT;
    CHECK(At<DWORD>(STR + 0x38) != 0x05E9AB70 && At<DWORD>(STR + 0x3C) == 0x80000, "definition names %08X / %X",
          At<DWORD>(STR + 0x38), At<DWORD>(STR + 0x3C));
    static DWORD at[2000];
    int bad = 0;
    char name[64];
    for (int i = 0; i < 2000; i++)
    {
        snprintf(name, sizeof name, "npc_selftest_definition_name_%04d", i);
        DWORD args[3] = { (DWORD)name, 0, 0 };
        at[i] = Call(0x00DB5500, STR, 3, args);
        bad += !at[i];
    }
    CHECK(bad == 0, "%d definition names without room", bad);
    CHECK(At<DWORD>(STR + 0x44) > 0x5000, "names use only %u bytes", At<DWORD>(STR + 0x44));
    for (int i = 0; i < 2000 && !bad; i++)
    {
        snprintf(name, sizeof name, "npc_selftest_definition_name_%04d", i);
        bad += strcmp((char*)at[i], name) != 0;
    }
    DWORD used = At<DWORD>(STR + 0x44), again[3] = { (DWORD)name, 0, 0 };
    CHECK(bad == 0 && Call(0x00DB5500, STR, 3, again) == at[1999] && At<DWORD>(STR + 0x44) == used, "names damaged / stored twice");
    // data: set up like the static initialiser 0x0100F800 does it, then the game's call
    DWORD mem[5] = { 0x05E92B70, 0x8000, 0x01193D34, 1, 0 };
    Call(0x00DB1400, DATA, 5, mem);
    At<DWORD>(DATA) = 0x01120ACC;
    DWORD stub = CallTarget(0x00BE3D8A);
    CHECK(stub && stub != 0x00BE3A30, "definition data call %08X", stub);
    BYTE keep[5];
    memcpy(keep, (void*)0x00BE3A30, 5);
    DWORD prot;
    VirtualProtect((void*)0x00BE3A30, 5, PAGE_EXECUTE_READWRITE, &prot);
    At<BYTE>(0x00BE3A30) = 0xE9;
    At<DWORD>(0x00BE3A31) = (DWORD)FakeDefLoadStub - 0x00BE3A35;
    __asm {
        push esi
        push 0
        push 0x0112088C
        push 0x01193C80
        mov ecx, 0x05E9FBE0
        call stub
        add esp, 12
        pop esi
    }
    memcpy((void*)0x00BE3A30, keep, 5);
    VirtualProtect((void*)0x00BE3A30, 5, prot, &prot);
    CHECK(g_DefLoads == 1 && g_DefArgs == 1, "definition loader calls %u, right arguments %u", g_DefLoads, g_DefArgs);
    CHECK(At<DWORD>(DATA + 0x38) != 0x05E92B70 && At<DWORD>(DATA + 0x3C) == 0x80000 && g_DefFails == 0
          && At<DWORD>(DATA + 0x44) == 4000 * 105, "definition data %08X / %X, used %u, %u failed", At<DWORD>(DATA + 0x38),
          At<DWORD>(DATA + 0x3C), At<DWORD>(DATA + 0x44), g_DefFails);
}

// Homies past the 28 a save has room for, through the handlers in the save-section table: the game's own writer and
// reader behind them. The player's reader is replaced by one that notes the respect it is given.
static int g_SeenRespect[4];
static void __cdecl FakePlayerLoad(BYTE* save, DWORD) { memcpy(g_SeenRespect, save + 0x4418, sizeof g_SeenRespect); }

static void TestHomieSave()
{
    Out("-- homies in a save\n");
    const DWORD COUNT_ = 0x056B4CD8, TOTAL = 0x056B4CD4, ROOM = 0x4334;
    typedef void (__cdecl* Fn)(BYTE*, DWORD);
    Fn load_player = At<Fn>(0x0118F280), save = At<Fn>(0x0118F2B8), load = At<Fn>(0x0118F2BC);
    CHECK((DWORD)save != 0x00B96A00 && (DWORD)load != 0x00B994E0 && (DWORD)load_player != 0x00B96BF0, "save handlers");
    DWORD base = At<DWORD>(0x007E4E9F);
    DWORD keepCount = At<DWORD>(COUNT_), keepTotal = At<DWORD>(TOTAL);
    static BYTE keep[40 * 0x180], buf[0x1AA00], orig[0x1AA00];
    memcpy(keep, (void*)base, sizeof keep);
    auto rec = [&](int i, int o) -> DWORD& { return At<DWORD>(base + i * 0x180 + o); };
    auto fill = [&](int n)
    {
        for (int i = 0; i < 40; i++) { rec(i, 0x20) = 0x51000001 + i * 0x01010101; rec(i, 0xBC) = 0; }
        At<DWORD>(COUNT_) = At<DWORD>(TOTAL) = n;
    };
    auto count = [&] { return (int)*(short*)(buf + 0x4414); };
    // 40 homies, some of the last ones in use
    fill(40);
    rec(2, 0xBC) = 1; rec(27, 0xBC) = 6; rec(28, 0xBC) = 6; rec(33, 0xBC) = 1; rec(39, 0xBC) = 6;
    memset(buf, 0xA5, sizeof buf);
    save(buf, 0);
    bool clean = true;
    for (int i = 0; i < (int)sizeof buf; i++)
        if ((i < (int)ROOM || i >= 0x4418) && buf[i] != 0xA5) clean = false;
    CHECK(clean && count() == 28, "homies written outside their room, count %d", count());
    // back: the ones in use keep their state, a homie that isn't in the save starts fresh
    for (int i = 0; i < 40; i++) rec(i, 0xBC) = 1;
    load(buf, 0);
    int bad = 0;
    for (int i = 0; i < 40; i++)
        bad += rec(i, 0xBC) != (DWORD)(i == 2 || i == 33 ? 1 : i == 27 || i == 28 || i == 39 ? 6 : 0);
    CHECK(bad == 0, "%d homie states wrong after loading", bad);
    // 28: exactly what the game writes
    fill(28);
    rec(5, 0xBC) = 6;
    memset(buf, 0, sizeof buf);
    memset(orig, 0, sizeof orig);
    save(buf, 0);
    ((Fn)0x00B96A00)(orig, 0);
    CHECK(!memcmp(buf, orig, sizeof buf) && count() == 28, "28 homies written differently");
    // a save the game's writer has damaged with 31: loads, its respect is made sensible, the buffer stays as it is
    fill(31);
    rec(28, 0xBC) = rec(29, 0xBC) = rec(30, 0xBC) = 6;
    memset(buf, 0, sizeof buf);
    ((Fn)0x00B96A00)(buf, 0);
    CHECK(count() < 0 || count() > 28, "count %d not damaged", count());
    memcpy(orig, buf, sizeof buf);
    BYTE jump[5];
    memcpy(jump, (void*)0x00B96BF0, 5);
    DWORD prot;
    VirtualProtect((void*)0x00B96BF0, 5, PAGE_EXECUTE_READWRITE, &prot);
    At<BYTE>(0x00B96BF0) = 0xE9;
    At<DWORD>(0x00B96BF1) = (DWORD)FakePlayerLoad - 0x00B96BF5;
    for (int i = 0; i < 50; i++) At<DWORD>(0x048B78DC + i * 100) = 2000 + i * 100;
    load_player(buf, 0);
    int total = 0;
    for (int i = 0; i < 6; i++) total += 2000 + i * 100;
    CHECK(g_SeenRespect[0] == total && g_SeenRespect[1] == 0 && g_SeenRespect[2] == 6 && g_SeenRespect[3] == 0,
          "damaged respect: %d / %d / %d / %d", g_SeenRespect[0], g_SeenRespect[1], g_SeenRespect[2], g_SeenRespect[3]);
    load(buf, 0);
    CHECK(!memcmp(buf, orig, sizeof buf), "the save buffer was changed while loading");
    // a good one passes through untouched
    *(short*)(buf + 0x4414) = 25;
    int good[4] = { 4678, 333, 2, 0 };
    memcpy(buf + 0x4418, good, sizeof good);
    load_player(buf, 0);
    CHECK(!memcmp(g_SeenRespect, good, sizeof good), "respect of a good save changed");
    memcpy((void*)0x00B96BF0, jump, 5);
    VirtualProtect((void*)0x00B96BF0, 5, prot, &prot);
    memcpy((void*)base, keep, sizeof keep);
    At<DWORD>(COUNT_) = keepCount;
    At<DWORD>(TOTAL) = keepTotal;
}

// ---- level rewards for saves past the level (content_levels.cpp) -----------------------------
// A save is loaded with the game's own functions: every entry cleared, then the bits of the hashes the save has; after
// that the patched handler of the last save section.
static void __cdecl FakeCheck() {}
static int g_LastLoads;
static void __cdecl FakeLastLoad() { g_LastLoads++; }
static void TestLevelRewards()
{
    Out("-- level rewards\n");
    const DWORD LEVELS = 0x048B78D8, COUNT_ = 0x048B78C0, ENTRIES = 0x04929C9C, QUEUED = 0x04929690, SECTION31 = 0x0118F4D8;
    CHECK(At<DWORD>(SECTION31) != 0x00B95CB0 && CallTarget(0x0060DEC6) != 0x0071BA40, "not patched");
    if (At<DWORD>(SECTION31) == 0x00B95CB0) return;
    DWORD table = At<DWORD>(0x0071A4F2), queue = At<DWORD>(0x0071BB59);
    BYTE keep[5], keepLast[5];
    SetJmp(0x0101E3A0, (void*)FakeCheck, keep);         // the copy protection's check inside FUN_0071BAA0
    SetJmp(0x00837EE0, (void*)FakeLastLoad, keepLast);  // what the last section loads needs the running game
    static BYTE player[0x3000];
    DWORD keepPlayer = At<DWORD>(0x05A3637C);
    At<DWORD>(0x05A3637C) = (DWORD)player;

    // entries: 0..9 the game's own, 10.. added ones
    enum { OLD0, OLD1, OLD2, OLD3, OLD4, OWNED_BOUGHT = 5, FIRST_LEVEL = 10, SALE2, FREE2, FREE3, FREE4, FREE5, SALE4, SALE5, NOT_OWNED, TAKEN, HIGH_, N };
    static const char* const NAMES[N] = {"old0", "old1", "old2", "old3", "old4", "bought", "x6", "x7", "x8", "x9", "first_level", "sale2",
                                         "free_step1", "free_step2", "free_step3", "free_step4", "sale4", "sale5", "not_owned", "taken", "high"};
    auto e = [&](int i) { return (BYTE*)(table + i * 0x100); };
    static BYTE keepTable[N * 0x100];
    memcpy(keepTable, e(0), sizeof keepTable);
    DWORD keepCount = At<DWORD>(ENTRIES);
    memset(e(0), 0, N * 0x100);
    for (int i = 0; i < N; i++)
    {
        *(DWORD*)e(i) = Hash(NAMES[i]);
        *(DWORD*)(e(i) + 4) = 0xD;                      // a kind that does nothing when given
        *(DWORD*)(e(i) + 0xF0) = 9999;
        e(i)[0xFC] = 0xFF;
    }
    for (int i = FREE2; i <= FREE5; i++) *(DWORD*)(e(i) + 0xF0) = 0;
    *(DWORD*)(e(NOT_OWNED) + 0xF8) = *(DWORD*)(e(TAKEN) + 0xF8) = 1;
    e(NOT_OWNED)[0xFC] = e(TAKEN)[0xFC] = 0;
    At<DWORD>(ENTRIES) = N;

    // levels 1..6 (records 0..5), the hashes through the patched lookup of the table's parser
    static DWORD lists[6][20];
    static BYTE keepLevels[6 * 0x64];
    memcpy(keepLevels, (void*)LEVELS, sizeof keepLevels);
    DWORD keepLevelCount = At<DWORD>(COUNT_);
    auto find = (void (__cdecl*)(DWORD*, const char*))CallTarget(0x0060DEC6);
    auto level = [&](int r, std::initializer_list<const char*> names)
    {
        DWORD rec = LEVELS + r * 0x64, n = 0;
        for (const char* s : names)
        {
            DWORD h = 0;
            find(&h, s);
            CHECK((h == INVALID) == !strcmp(s, "nonsense"), "lookup of %s", s);
            if (h != INVALID) lists[r][n++] = h;
        }
        At<DWORD>(rec + 8) = (DWORD)lists[r];
        At<DWORD>(rec + 0xC) = 20;
        At<DWORD>(rec + 0x10) = n;
    };
    level(0, {"first_level"});
    level(1, {"old1", "sale2", "free_step1", "nonsense"});
    level(2, {"old2", "bought", "free_step2", "not_owned"});
    level(3, {"old3", "sale4", "free_step3", "sale2", "taken"});
    level(4, {"old4", "sale5", "free_step4"});
    level(5, {"high"});
    At<DWORD>(COUNT_) = 6;
    lists[3][19] = 0x12345678;                          // of a mod that is gone: no entry has it
    At<DWORD>(LEVELS + 3 * 0x64 + 0x10) = 20;

    // the save: what the game's level-ups up to a level leave behind, hashes only of what was known then
    typedef void (__cdecl* LoadFn)(BYTE*, DWORD);
    static BYTE save[0x1AA00];
    struct Bits { BYTE* p; DWORD size; void* owner; BYTE x[4]; };
    auto clear = [&] { C0(0x0071E9A0); };
    auto load = [&](int stored, bool addedKnown, bool allGiven, DWORD full)
    {
        static DWORD hashes[350];
        static BYTE bits[3][0x2C];
        memset(bits, 0, sizeof bits);
        for (int i = 0; i < 350; i++) hashes[i] = INVALID;
        auto set = [&](int i, bool u, bool a, bool n)
        {
            hashes[i] = *(DWORD*)e(i);
            if (u) bits[0][i >> 3] |= 1 << (i & 7);
            if (a) bits[1][i >> 3] |= 1 << (i & 7);
            if (n) bits[2][i >> 3] |= 1 << (i & 7);
        };
        for (int i = 0; i < FIRST_LEVEL; i++) set(i, false, i >= OLD1 && i <= stored && i <= OLD4, false);
        if (stored >= 2) set(OWNED_BOUGHT, true, true, false);
        if (addedKnown) for (int i = FIRST_LEVEL; i < N; i++) set(i, false, false, false);
        if (allGiven) for (int i = SALE2; i <= SALE5; i++) set(i, i != SALE2, true, false);
        if (allGiven) set(TAKEN, true, true, false);
        Bits b[3];
        for (int k = 0; k < 3; k++) b[k] = {bits[k], 0x2C, nullptr, {}};
        clear();
        At<int>((DWORD)player + 0x1ED8) = stored;
        DWORD a[] = {(DWORD)hashes, (DWORD)&b[0], (DWORD)&b[1], (DWORD)&b[2], 350};
        // __thiscall helper inside: ecx = list of unknown hashes
        ((void (__cdecl*)(DWORD, DWORD, DWORD, DWORD, DWORD))0x0071EAE0)(a[0], a[1], a[2], a[3], a[4]);
        ((LoadFn)At<DWORD>(SECTION31))(save, full);
    };
    auto state = [&](int i) { return e(i)[0xE0] * 100 + e(i)[0xE1] * 10 + e(i)[0xE2]; };
    static BYTE before[N * 0x100];

    // the level is stored from 0: 3 = "level 4"
    for (int known = 0; known < 2; known++)             // never seen / saved locked by an earlier try
    {
        int loads = g_LastLoads;
        load(3, known != 0, false, 1);
        CHECK(g_LastLoads == loads + 1, "the game's own handler didn't run");
        CHECK(state(SALE2) == 11 && state(SALE4) == 11, "known %d: sale2 %d, sale4 %d", known, state(SALE2), state(SALE4));
        CHECK(state(FREE2) == 11 && state(FREE3) == 11 && state(FREE4) == 11, "known %d: free ones not waiting", known);
        CHECK(state(FREE5) == 0 && state(SALE5) == 0 && state(HIGH_) == 0, "known %d: a level that isn't reached", known);
        CHECK(state(FIRST_LEVEL) == 0, "known %d: record 0", known);
        CHECK(state(OLD0) == 0 && state(OLD1) == 10 && state(OLD2) == 10 && state(OLD3) == 10 && state(OLD4) == 0
              && state(OWNED_BOUGHT) == 110, "known %d: the save's own entries changed", known);
        CHECK(state(NOT_OWNED) == 0 && state(TAKEN) == 0, "known %d: DLC that isn't owned", known);
        CHECK(At<DWORD>(QUEUED) == 3, "known %d: %u given", known, At<DWORD>(QUEUED));
        // given in the game's order: the first, then the last one moves into its place
        DWORD* q = (DWORD*)queue;
        int order[3];
        for (int n = 3, k = 0; n; k++) { order[k] = (q[0] - table) / 0x100; q[0] = q[--n]; }
        CHECK(order[0] == FREE2 && order[1] == FREE3 && order[2] == FREE4, "known %d: steps given as %d %d %d", known, order[0], order[1], order[2]);
    }
    load(4, false, false, 1);
    {
        DWORD* q = (DWORD*)queue;
        int bad = At<DWORD>(QUEUED) != 4;
        for (int n = 4, k = 0; n && !bad; k++) { bad += q[0] != (DWORD)e(FREE2 + k); q[0] = q[--n]; }
        CHECK(!bad && state(SALE5) == 11, "four steps");
    }

    // everything given or on sale already, a new game's level, a restart from a checkpoint, no player: nothing changes
    static const struct { int stored; bool given; DWORD full; const char* what; } SAME[] = {
        {3, true, 1, "complete save"}, {0, false, 1, "level 1"}, {3, false, 0, "checkpoint"}, {3, false, 0xFFFFFF00, "checkpoint, dirty argument"}};
    for (auto& t : SAME)
    {
        load(t.stored, true, t.given, 0);
        memcpy(before, e(0), sizeof before);
        ((LoadFn)At<DWORD>(SECTION31))(save, t.full);
        CHECK(!memcmp(before, e(0), sizeof before) && At<DWORD>(QUEUED) == 0, "%s: something was changed", t.what);
    }
    load(3, true, true, 1);
    CHECK(e(TAKEN)[0xFD] == 1 && state(TAKEN) == 0, "DLC taken away while loading came back");
    load(3, false, false, 1);
    memcpy(before, e(0), sizeof before);
    ((LoadFn)At<DWORD>(SECTION31))(save, 1);
    CHECK(!memcmp(before, e(0), sizeof before) && At<DWORD>(QUEUED) == 3, "given twice");
    // more than the table has levels; a respect table without content
    load(49, false, false, 1);
    CHECK(state(HIGH_) == 11, "last level");
    At<DWORD>(COUNT_) = 0;
    load(3, false, false, 1);
    CHECK(state(SALE2) == 0 && At<DWORD>(QUEUED) == 0, "no levels");
    At<DWORD>(COUNT_) = 6;
    At<DWORD>(0x05A3637C) = 0;
    ((LoadFn)At<DWORD>(SECTION31))(save, 1);
    CHECK(state(SALE2) == 0, "no player");

    // the same as the game's own level-ups: levels 2..4 through FUN_0060DC80's call
    At<DWORD>(0x05A3637C) = (DWORD)player;
    load(3, false, false, 1);
    memcpy(before, e(0), sizeof before);
    load(3, false, false, 0);
    auto unlock = (void (__cdecl*)(const DWORD*, DWORD, DWORD))0x0071BAA0;
    for (int r = 1; r <= 3; r++)
        for (DWORD k = 0; k < At<DWORD>(LEVELS + r * 0x64 + 0x10); k++)
        {
            BYTE* x = nullptr;
            for (int i = 0; i < N; i++) if (*(DWORD*)e(i) == lists[r][k]) x = e(i);
            if (x && !x[0xE0] && !x[0xE1] && *(DWORD*)(x + 0xF8) != 1) unlock(&lists[r][k], 0, 0);
        }
    CHECK(!memcmp(before, e(0), sizeof before), "not what a level-up does");

    clear();
    memcpy(e(0), keepTable, sizeof keepTable);
    memcpy((void*)LEVELS, keepLevels, sizeof keepLevels);
    At<DWORD>(ENTRIES) = keepCount;
    At<DWORD>(COUNT_) = keepLevelCount;
    At<DWORD>(0x05A3637C) = keepPlayer;
    memcpy((void*)0x0101E3A0, keep, 5);
    memcpy((void*)0x00837EE0, keepLast, 5);
}


static void TestDocumentNames()
{
    Out("-- interface document names\n");
    const DWORD POOL = 0x0564F078;
    static BYTE vanilla[12000];                             // the game's block, as FUN_007B2650 passes it
    DWORD init[3] = { (DWORD)vanilla, 12000, At<DWORD>(0x01300EDC) }, zero[2] = { 0, 0 };
    At<DWORD>(POOL) = STR_VT;
    Call(0x00DB4CA0, POOL, 3, init);
    Call(0x00DB4D00, POOL, 2, zero);
    CHECK(At<DWORD>(POOL + 0x38) != (DWORD)vanilla && At<DWORD>(POOL + 0x3C) == 0x10000 && At<DWORD>(POOL + 0x44) == 0
          && WritableTo(At<DWORD>(POOL + 0x38), 0x10000), "document names %08X / %X", At<DWORD>(POOL + 0x38), At<DWORD>(POOL + 0x3C));
    static DWORD at[1500];
    int bad = 0;
    char name[64];
    for (int i = 0; i < 1500; i++)
    {
        snprintf(name, sizeof name, "vdo_selftest_document_%04d.vint_doc", i);
        DWORD args[3] = { (DWORD)name, 0, 0 };
        at[i] = Call(0x00DB5500, POOL, 3, args);
        bad += !at[i];
    }
    CHECK(bad == 0, "%d document names without room", bad);
    for (int i = 0; i < 1500 && !bad; i++)
    {
        snprintf(name, sizeof name, "vdo_selftest_document_%04d.vint_doc", i);
        bad += strcmp((char*)at[i], name) != 0;
    }
    CHECK(bad == 0 && At<DWORD>(POOL + 0x44) > 4 * 12000, "document names damaged, %u bytes used", At<DWORD>(POOL + 0x44));
}

static void TestAutoPools(NeedFn need)
{
    DWORD c;
    CheckImmPool(need, "containers pool", 0x0489CAC0, 0x005D34EC, 0x005D3531, 1125171, 0x200000, 3000000, 0x326000, 0x2000000);
    CheckImmPool(need, "preload pool", 0x0489F84C, 0x005D42DD, 0x005D431F, 18731804, 0x1800000, 30000000, 0x1F79000, 0x4000000);

    // Mixtape names: constructor operands; then the object itself once the constructor ran (still empty)
    const DWORD MN = 0x0571E840;
    CHECK(need("Mixtape names", 4412) == 0x4000 && At<DWORD>(0x00FFDE90) == 0x4000, "Mixtape names enough");
    At<DWORD>(MN + 0x38) = 0x1234;                      // some other buffer
    CHECK(need("Mixtape names", 20000) == 0x4000, "Mixtape names grown with a foreign buffer");
    At<DWORD>(MN + 0x38) = 0;
    c = need("Mixtape names", 20000);
    CHECK(c == 0x6000 && At<DWORD>(0x00FFDE90) == 0x6000 && WritableTo(At<DWORD>(0x00FFDE95), 0x6000), "Mixtape names grow: %X", c);
    At<DWORD>(MN + 0x38) = At<DWORD>(0x00FFDE95);
    At<DWORD>(MN + 0x3C) = 0x6000;
    At<DWORD>(MN + 0x44) = 10;                          // holds strings
    CHECK(need("Mixtape names", 30000) == 0x6000, "Mixtape names grown while in use");
    At<DWORD>(MN + 0x44) = 0;
    c = need("Mixtape names", 30000);
    CHECK(c == 0x9000 && At<DWORD>(MN + 0x38) == At<DWORD>(0x00FFDE95) && At<DWORD>(MN + 0x3C) == 0x9000
          && WritableTo(At<DWORD>(MN + 0x38), 0x9000), "Mixtape names grow after the constructor: %X", c);
    CHECK(need("Mixtape names", 0x200000) == 0x100000 && At<DWORD>(0x00FFDE90) == 0x100000, "Mixtape names ceiling");

    // string pools whose initialiser hasn't run: checked again when TestCustomization runs it
    CHECK(need("customization names", 50268) == 0x40000, "customization names enough");
    c = need("customization names", 300000);
    CHECK(c == 0x51000, "customization names grow: %X", c);
    CHECK(need("compositing names", 23564) == 0x20000, "compositing names enough");
    c = need("compositing names", 200000);
    CHECK(c == 0x36000, "compositing names grow: %X", c);
    CHECK(need("compositing names", 0x2000000) == 0x1000000, "compositing names ceiling");
    // character names: the initialiser has run -> the object follows while it is empty
    const DWORD CN = 0x05EAE530;
    DWORD init[3] = { 0x05EA1908, 0x2800, (DWORD)"characters" };
    Call(0x00DB4CA0, CN, 3, init);
    At<DWORD>(CN) = STR_VT;
    CHECK(At<DWORD>(CN + 0x3C) == 0x10000 && need("character names", 8914) == 0x10000, "character names enough");
    DWORD buf = At<DWORD>(CN + 0x38);
    At<DWORD>(CN + 0x44) = 10;
    CHECK(need("character names", 60000) == 0x10000 && At<DWORD>(CN + 0x38) == buf, "character names grown while in use");
    At<DWORD>(CN + 0x44) = 0;
    c = need("character names", 60000);
    CHECK(c == 0x11000 && At<DWORD>(CN + 0x3C) == 0x11000 && WritableTo(At<DWORD>(CN + 0x38), 0x11000), "character names grow: %X", c);
    CHECK(need("character names", 0x800000) == 0x400000 && At<DWORD>(CN + 0x3C) == 0x400000
          && WritableTo(At<DWORD>(CN + 0x38), 0x400000), "character names ceiling");

    // interface image names: through the replaced pool set-up call
    const DWORD IN_ = 0x0619B110;
    CHECK(need("image names", 30912) == 0x20000, "image names enough");
    c = need("image names", 150000);
    CHECK(c == 0x29000, "image names grow: %X", c);
    DWORD iargs[3] = { 0x0619B180, 0xC000, (DWORD)"images" };
    Call(CallTarget(0x00E905FA), IN_, 3, iargs);
    CHECK(At<DWORD>(IN_ + 0x3C) == 0x29000 && WritableTo(At<DWORD>(IN_ + 0x38), 0x29000), "image names pool %08X / %X",
          At<DWORD>(IN_ + 0x38), At<DWORD>(IN_ + 0x3C));
    CHECK(need("image names", 200000) == 0x29000, "image names grown after set-up");
    At<DWORD>(IN_ + 0x3C) = 0;
    CHECK(need("image names", 0x2000000) == 0x1000000, "image names ceiling");
    Call(CallTarget(0x00E905FA), IN_, 3, iargs);
    CHECK(At<DWORD>(IN_ + 0x3C) == 0x1000000 && WritableTo(At<DWORD>(IN_ + 0x38), 0x1000000), "image names pool at the ceiling");

    // weapon upgrade bytes: runs the game's size store with our hook on it (a ret right behind it)
    const DWORD UP = 0x0489D348;
    CHECK(need("weapon upgrade bytes", 32605) == 0x10000, "weapon upgrades enough");
    At<DWORD>(UP + 0x38) = 1;
    CHECK(need("weapon upgrade bytes", 100000) == 0x10000, "weapon upgrades grown after set-up");
    At<DWORD>(UP + 0x38) = 0;
    DWORD old;
    VirtualProtect((void*)0x005D3D76, 1, PAGE_EXECUTE_READWRITE, &old);
    BYTE next = At<BYTE>(0x005D3D76);
    const DWORD sizes[][2] = { {100000, 0x1B000}, {0x2000000, 0x1000000} };
    for (auto& s : sizes)
    {
        c = need("weapon upgrade bytes", s[0]);
        At<BYTE>(0x005D3D76) = 0xC3;
        C0(0x005D3D6C);
        At<BYTE>(0x005D3D76) = next;
        CHECK(c == s[1] && At<DWORD>(UP + 0x3C) == s[1] && WritableTo(At<DWORD>(UP + 0x38), s[1]),
              "weapon upgrades grow: %X, object %08X / %X", c, At<DWORD>(UP + 0x38), At<DWORD>(UP + 0x3C));
        At<DWORD>(UP + 0x38) = At<DWORD>(UP + 0x3C) = 0;
    }

    // container registry: at the engine maximum from the start (TestContainers fills it)
    DWORD M = At<DWORD>(0x00DB778C);
    CHECK(need("containers", 8928) == 65520, "containers enough");
    CHECK(need("containers", 70000) == 65520 && At<DWORD>(0x00DB778C) == M, "containers ceiling");
    CHECK(At<WORD>(M + 0x4656 + 2 * 65518) == 65519 && At<WORD>(M + 0x4656 + 2 * 65519) == 0xFFFF, "containers free list");

    // stream banks / vehicle media: the push imm8s, until the audio init built the allocators
    CHECK(need("weapon stream banks", 10) == 32, "stream banks enough");
    At<BYTE>(0x047CFBD8 + 0xC) = 1;
    CHECK(need("weapon stream banks", 46) == 32, "stream banks grown after audio init");
    At<BYTE>(0x047CFBD8 + 0xC) = 0;
    c = need("weapon stream banks", 46);
    CHECK(c == 62 && At<BYTE>(0x00552843) == 62, "stream banks grow: %u", c);
    CHECK(need("weapon stream banks", 200) == 127 && At<BYTE>(0x00552843) == 127, "stream banks ceiling");
    At<BYTE>(0x047C2DD8 + 0xC) = 1;
    CHECK(need("vehicle media per bank", 20) == 15, "vehicle media grown after audio init");
    At<BYTE>(0x047C2DD8 + 0xC) = 0;
    c = need("vehicle media per bank", 20);
    CHECK(c == 36 && At<BYTE>(0x00552859) == 36, "vehicle media grow: %u", c);
    CHECK(need("vehicle media per bank", 200) == 127 && At<BYTE>(0x00552859) == 127, "vehicle media ceiling");
}

// ---- UI element pools: grow while playing, and the per-frame lists of tweens / animations hold them all ----
struct UiPool { const char* name; DWORD factory, init, size, push, count; };
static const UiPool UI_POOLS[] = {
    {"tweens", 0x0474B910, 0x00E9D0C0, 0x118, 0x00E9D315, 2314}, {"animations", 0x0474BA40, 0x00E9DB80, 0x6C, 0x00E9DCB5, 1026},
    {"groups", 0x0474BB88, 0x00E9EDE0, 0xA0, 0x00E9EF29, 1842}, {"clips", 0x0474BC78, 0x00E9F3A0, 0xAC, 0x00E9F4E9, 64},
    {"bitmaps", 0x0474BDA0, 0x00E9FA20, 0xD8, 0x00E9FB69, 3000}, {"texts", 0x0474C100, 0x00EA1360, 0x110, 0x00EA1539, 1000},
    {"videos", 0x0474C358, 0x00EA2270, 0x110, 0x00EA23B9, 2}, {"sr2 maps", 0x0474C438, 0x00EA2760, 0xA8, 0x00EA28A9, 3},
    {"circles", 0x0474C5A8, 0x00EA2E60, 0xE0, 0x00EA2FA9, 512}, {"documents", 0x0474C664, 0x00EA3190, 0xA8, 0x00EA34D9, 800},
};
static const DWORD UI_CREATE = 0x00E9DCE0, UI_FREE = 0x00EA28F0;
// stands in for the interface memory pool: FUN_00DB1540 calls vtable +0x38 (size, 0, 0, 0)
static void* __fastcall FakePoolAlloc(void*, void*, DWORD size, DWORD, DWORD, DWORD)
{
    BYTE* p = (BYTE*)VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    memset(p, 0xCD, size);                                  // the constructors have to set what matters
    return p;
}
static void* g_UiPoolVt[16];
static void* g_UiPool[1] = {g_UiPoolVt};
static DWORD UiCreate(DWORD factory) { return Call(UI_CREATE, factory, 0, nullptr); }
static void UiInit(const UiPool& p, DWORD count)
{
    g_UiPoolVt[14] = (void*)FakePoolAlloc;
    At<DWORD>(0x061B7AE8) = (DWORD)g_UiPool;
    memset((void*)(p.factory + 4), 0, 0x14);
    Call(p.init, p.factory, 1, &count);
}
static DWORD RingLength(DWORD first, DWORD link)
{
    DWORD n = 0;
    for (DWORD e = first; e; e = At<DWORD>(e + link))
        if (n++ > 20000 || At<DWORD>(e + link) == first) break;
    return n;
}
static void SetJmp(DWORD at, void* to, BYTE* keep)
{
    DWORD old;
    memcpy(keep, (void*)at, 5);
    VirtualProtect((void*)at, 5, PAGE_EXECUTE_READWRITE, &old);
    At<BYTE>(at) = 0xE9;
    At<DWORD>(at + 1) = (DWORD)to - (at + 5);
}
static DWORD g_UiCalls;
static void __cdecl CountUiCall() { g_UiCalls++; }

static void TestUiPools()
{
    Out("-- UI element pools\n");
    static DWORD made[16384];
    for (const UiPool& p : UI_POOLS)
    {
        // the start count the game's set-up will push: in place (imm32) or in the stub (imm8)
        DWORD at = At<BYTE>(p.push) == 0xE9 ? p.push + 5 + At<DWORD>(p.push + 1) : p.push;
        DWORD start = At<BYTE>(at) == 0x6A ? At<BYTE>(at + 1) : At<BYTE>(at) == 0x68 ? At<DWORD>(at + 1) : 0;
        CHECK(start == p.count, "%s: start count %u", p.name, start);

        UiInit(p, 3);
        DWORD f = p.factory, array = At<DWORD>(f + 0x14), n = 0;
        CHECK(array && At<DWORD>(f + 0x10) == 3, "%s: set-up", p.name);
        for (; n < 16384; n++)
        {
            DWORD e = made[n] = UiCreate(f);
            // same start state as an element the game set up itself, and nobody else's
            if (!e || At<DWORD>(e) != At<DWORD>(array) || At<DWORD>(e + 0x28) || At<DWORD>(e + 0x2C)) break;
            At<DWORD>(e + 0x28) = n + 1;
        }
        CHECK(n == 16384, "%s: only %u handed out", p.name, n);
        CHECK(!UiCreate(f) && !UiCreate(f), "%s: more than the maximum", p.name);
        DWORD bad = 0;
        for (DWORD k = 0; k < n; k++) bad += At<DWORD>(made[k] + 0x28) != k + 1;
        CHECK(!bad, "%s: %u elements overlap", p.name, bad);
        CHECK(At<DWORD>(f + 0xC) == n && RingLength(At<DWORD>(f + 8), 0x14) == n && RingLength(At<DWORD>(f + 8), 0x18) == n,
              "%s: used ring", p.name);
        CHECK(At<DWORD>(f + 0x10) == 3 && At<DWORD>(f + 0x14) == array, "%s: factory fields changed", p.name);
        for (DWORD k = 0; k < n; k++) Call(UI_FREE, f, 1, &made[(k * 7919) % 16384]);
        CHECK(!At<DWORD>(f + 0xC) && !At<DWORD>(f + 8) && RingLength(At<DWORD>(f + 4), 0x14) == n
              && RingLength(At<DWORD>(f + 4), 0x18) == n, "%s: free ring", p.name);
    }

    // gradients stay the game's
    const UiPool gradients = {"gradients", 0x0474C7F8, 0x00EA3D30, 0x118, 0, 0};
    CHECK(At<BYTE>(0x00EA3E79) == 0x6A && At<BYTE>(0x00EA3E7A) == 5, "gradients count changed");
    UiInit(gradients, 2);
    CHECK(UiCreate(gradients.factory) && UiCreate(gradients.factory) && !UiCreate(gradients.factory), "gradients grew");

    // per-frame lists: 16384 running tweens, 16384 animations that start now
    const DWORD tweens = UI_POOLS[0].factory, anims = UI_POOLS[1].factory;
    static BYTE doc[0x600];
    BYTE keep1[5], keep2[5];
    CHECK(At<DWORD>(0x0474B560) == 0x0474B55C && At<DWORD>(0x0474B9D8) == 0x0474B9D4, "type id pointers");
    At<DWORD>(0x0474B55C) = 0;                              // type ids: tween 0, animation 1
    At<DWORD>(0x0474B9D4) = 1;
    At<DWORD>(0x061CCCA8) = 2;
    At<DWORD>(0x061CCAB4) = tweens;
    At<DWORD>(0x061CCAC4) = anims;
    for (DWORD k = 0; k < 16384; k++)
    {
        DWORD e = made[k] = UiCreate(tweens);
        At<DWORD>(e + 0x28) = k + 1;
        At<DWORD>(e + 0x60) = 1;
        At<DWORD>(e + 0x70) = 16384 - k;
        e = UiCreate(anims);
        At<DWORD>(e + 0x28) = k + 1;
        At<DWORD>(e + 0x30) = (DWORD)doc;
        At<float>(e + 0x58) = 0;
        At<float>(e + 0x5C) = 1;
        At<DWORD>(e + 0x64) = 0;
        At<BYTE>(e + 0x68) = 0;
        At<DWORD>(e + 0x1C) = 0;
    }
    SetJmp(0x00E9C200, CountUiCall, keep1);                 // one tween's update
    C0(0x00E9D3C0);
    CHECK(g_UiCalls == 16384 && !At<DWORD>(0x061CA560) && !At<DWORD>(0x061CA564), "tween update: %u of 16384", g_UiCalls);
    memcpy((void*)0x00E9C200, keep1, 5);
    C0(0x00E9D820);
    DWORD started = 0, e = At<DWORD>(anims + 8);
    for (DWORD k = 0; k < 16384; k++, e = At<DWORD>(e + 0x14)) started += At<DWORD>(e + 0x64) == 1;
    CHECK(started == 16384 && !At<DWORD>(0x061CA59C) && !At<DWORD>(0x061CA5A0), "animation update: %u of 16384", started);

    // the tweens of one animation: all while they fit the game's list, never more
    SetJmp(0x00E9C1B0, CountUiCall, keep2);                 // one tween's start
    const DWORD counts[] = {5, 1157, 3000};
    for (DWORD count : counts)
    {
        for (DWORD k = 0; k < count; k++) At<DWORD>(made[k] + 0x20) = k + 1 < count ? made[k + 1] : 0;
        At<DWORD>(e + 0x1C) = made[0];
        DWORD arg = 0;
        g_UiCalls = 0;
        Call(0x00E9D790, e, 1, &arg);
        CHECK(g_UiCalls == min(count, 1157ul), "tweens of one animation: %u of %u", g_UiCalls, count);
    }
    memcpy((void*)0x00E9C1B0, keep2, 5);
    At<DWORD>(0x061CCCA8) = 0;
    At<DWORD>(0x061B7AE8) = 0;
}

// UiElements=0, ItemsInventory=110: the game's own pools and table
// ---- text memory: the game's own language / DLC table load, its file functions replaced by made-up tables ----
static const DWORD TEXT_POOL = 0x05835158, DLC_TEXT_POOL = 0x05D42978, DLC_PARENT = 0x0489CB10;
static const DWORD TEXT_BUF = 0x05725140, TEXT_CALL = 0x0084940D, DLC_CALL = 0x00BC3DA7, DLC_SIZE_IMM = 0x00BC3DE3;
static DWORD g_TableBytes, g_TableNo;                   // size of every table; how many were opened

static DWORD __cdecl TextOpen(const char*, const char*, DWORD, DWORD, DWORD) { return ++g_TableNo; }
static DWORD __cdecl TextSize(DWORD) { return g_TableBytes; }
static DWORD __cdecl TextRead(void* to, DWORD size, DWORD file, DWORD)
{
    // one bucket with one text, id 0x7E570000 + number of the table; the last byte must be ours as well
    memset(to, 0, size);
    DWORD* d = (DWORD*)to;
    d[0] = 0xA84C7F73; d[1] = 1 | 1 << 16; d[2] = 1; d[3] = 1; d[4] = 20; d[5] = 24; d[6] = 0x7E570000 + file; d[7] = 'A' + file;
    return size;
}
static DWORD __cdecl TextNothing(DWORD) { return 0; }
static int __cdecl TextPrint(char* to, DWORD size, const char* fmt, ...)    // the game's needs its C runtime started
{
    va_list a; va_start(a, fmt); int n = vsnprintf(to, size, fmt, a); va_end(a);
    return n;
}

static DWORD SetUpPool(DWORD pool, DWORD buffer, DWORD size, DWORD align)
{
    DWORD a[5] = {buffer, size, (DWORD)"texts", align, 0};
    Call(0x00DB1400, pool, 5, a);
    At<DWORD>(pool) = 0x01120ACC;
    return pool;
}
static void ClearTables()
{
    for (DWORD i = 0; i < 14; i++) At<BYTE>(0x05720CE0 + i * 0x54) = 0;
    g_TableNo = 0;
}
// how many tables are there; every one of them must be found by its text, in its pool
static int Tables(DWORD first)
{
    int n = 0;
    for (DWORD i = first; i <= g_TableNo; i++)
    {
        DWORD text = C1(0x00848960, 0x7E570000 + i);
        if (!text) continue;
        n++;
        CHECK(At<WORD>(text) == 'A' + i && C1(0x00849000, text) == 0x7E570000 + i, "text of table %u", i);
    }
    return n;
}
static int LoadLanguage()
{
    ClearTables();
    SetUpPool(TEXT_POOL, TEXT_BUF, 0x110000, 16);
    At<BYTE>(0x05835144) = 1;
    At<BYTE>(0x0489AC6D) = 1;                           // patch0
    At<BYTE>(0x0489CC14 + 4) = 1;                       // the font pool isn't there: leave it alone
    C1(CallTarget(TEXT_CALL), (DWORD)"DE");
    return Tables(1);
}
static int LoadDlcTexts()
{
    static BYTE parent[0x3D800], dlc[3][0x104];
    static DWORD ptrs[3], list[3] = {(DWORD)ptrs, 3, 3};
    ClearTables();
    SetUpPool(DLC_PARENT, (DWORD)parent, sizeof parent, 4);
    DWORD a[4] = {At<DWORD>(0x00BC3D9E), 0, 0, 0};           // push 0xC800
    DWORD buf = Call(CallTarget(DLC_CALL), DLC_PARENT, 4, a);
    SetUpPool(DLC_TEXT_POOL, buf, At<DWORD>(DLC_SIZE_IMM), 1);
    for (int i = 0; i < 3; i++)
    {
        ptrs[i] = (DWORD)dlc[i];
        snprintf((char*)dlc[i] + 0x80, 0x20, "dlc%d", i + 1);
        dlc[i][0x101] = 1;
        dlc[i][0x103] = 2;
    }
    C1(0x00849100, (DWORD)list);
    return Tables(1);
}

static void TestTexts(NeedFn need)
{
    const int N = 7;
    BYTE keep[N][5];
    const DWORD at[N] = {0x00DABAD0, 0x00DAF2B0, 0x00DABF20, 0x00DAE7C0, 0x00DAC2C0, 0x00DAE630, 0x00DAD2C0};
    void* const to[N] = {(void*)TextPrint, (void*)TextOpen, (void*)TextSize, (void*)TextRead, (void*)TextNothing, (void*)TextNothing, (void*)TextNothing};
    for (int i = 0; i < N; i++) SetJmp(at[i], to[i], keep[i]);

    // the game as it is
    CHECK(CallTarget(TEXT_CALL) == 0x00848E20 && CallTarget(DLC_CALL) == 0x00DB1640, "patched without a need");
    g_TableBytes = 101000;                              // 11 x = 1,111,000 of 1,114,112
    CHECK(LoadLanguage() == 11, "tables that fit");
    g_TableBytes = 110000;                              // 11 x = 1,210,000
    int n = LoadLanguage();
    CHECK(n == 10, "vanilla room: %d of 11 tables", n);
    g_TableBytes = 17000;                               // 3 x = 51,000 of 51,200
    CHECK(LoadDlcTexts() == 3, "DLC tables that fit");
    g_TableBytes = 18000;
    n = LoadDlcTexts();
    CHECK(n == 2, "vanilla DLC room: %d of 3 tables", n);

    // not once the pools are in use
    CHECK(need("text memory", 1210000) == 0x110000, "text memory grown while in use");
    CHECK(need("DLC text memory", 54000) == 0xC800, "DLC text memory grown while in use");
    CHECK(CallTarget(TEXT_CALL) == 0x00848E20 && CallTarget(DLC_CALL) == 0x00DB1640, "patched while in use");

    // empty: before the initialisers, and after the one of the main pool
    memset((void*)TEXT_POOL, 0, 0x50);
    memset((void*)DLC_TEXT_POOL, 0, 0x50);
    CHECK(need("text memory", 900000) == 0x110000 && CallTarget(TEXT_CALL) == 0x00848E20, "text memory enough");
    CHECK(need("DLC text memory", 40000) == 0xC800 && CallTarget(DLC_CALL) == 0x00DB1640, "DLC text memory enough");
    DWORD c = need("text memory", 1210000);
    CHECK(c == 0x145000, "text memory grow: %X", c);
    c = need("DLC text memory", 54000);
    CHECK(c == 0xF000 && At<DWORD>(DLC_SIZE_IMM) == 0xF000, "DLC text memory grow: %X", c);
    g_TableBytes = 110000;
    n = LoadLanguage();
    CHECK(n == 11 && At<DWORD>(TEXT_POOL + 0x3C) == 0x145000 && At<DWORD>(TEXT_POOL + 0x44) == 1210000, "raised: %d of 11 tables", n);
    g_TableBytes = 18000;
    n = LoadDlcTexts();
    CHECK(n == 3 && At<DWORD>(DLC_TEXT_POOL + 0x44) == 54000, "raised: %d of 3 DLC tables", n);

    SetUpPool(TEXT_POOL, TEXT_BUF, 0x110000, 16);
    memset((void*)DLC_TEXT_POOL, 0, 0x50);
    c = need("text memory", 0x5000000);
    CHECK(c == 0x4000000, "text memory ceiling: %X", c);
    c = need("DLC text memory", 0x5000000);
    CHECK(c == 0x4000000 && At<DWORD>(DLC_SIZE_IMM) == 0x4000000, "DLC text memory ceiling: %X", c);
    g_TableBytes = 6000000;                             // 11 x = 66 MB of 64
    n = LoadLanguage();
    CHECK(n == 11, "ceiling: %d of 11 tables", n);
    CHECK(LoadDlcTexts() == 3 && WritableTo(At<DWORD>(DLC_TEXT_POOL + 0x38), 0x4000000), "ceiling: DLC tables");

    ClearTables();
    for (int i = 0; i < N; i++) Poke(at[i], keep[i], 5);
    Out("text memory: 11 + 3 tables through the game's loader, vanilla and raised\n");
}


// ---- DLC / added cars in the garage: the game's own garage list, record writer / loader and save file functions, on a
// made-up Steam storage. Only the rest of save section 28 is left out (it needs a running game).
static const DWORD GARAGE_POOL = 0x012F0E68, REWARD_POOL = 0x012F0EB8, GARAGE = 0x048A92A0, G_SECTION = 0x0118F498;
static const DWORD G_COUNT = 0x191D8, G_RECS = 0x191DC, G_SAVE_SIZE = 0x1A8E8, G_BUFFER_SIZE = 0x1AA00;
struct FakeFile { char name[32]; int size; BYTE data[0x20000]; };
static FakeFile g_Files[24];
static int g_FileWrites;
static FakeFile* FindFile(const char* name, bool make = false)
{
    for (FakeFile& f : g_Files) if (!strcmp(f.name, name)) return &f;
    if (make) for (FakeFile& f : g_Files) if (!f.name[0]) { strcpy(f.name, name); return &f; }
    return nullptr;
}
static bool __fastcall RsWrite(void*, void*, const char* name, const void* d, int n)
{
    FakeFile* f = FindFile(name, true);
    if (!f || n > (int)sizeof f->data) return false;
    memcpy(f->data, d, n); f->size = n; g_FileWrites++;
    return true;
}
static int __fastcall RsSize(void*, void*, const char* name) { FakeFile* f = FindFile(name); return f ? f->size : 0; }
static int __fastcall RsRead(void*, void*, const char* name, void* d, int n)
{
    FakeFile* f = FindFile(name);
    if (!f) return 0;
    if (n > f->size) n = f->size;
    memcpy(d, f->data, n);
    return n;
}
static bool __fastcall RsExists(void*, void*, const char* name) { return FindFile(name) != nullptr; }
static bool __fastcall RsQuota(void*, void*, int* total, int* left) { *total = *left = 100000000; return true; }
static void* g_RsVt[7] = {(void*)RsWrite, (void*)RsSize, (void*)RsRead, (void*)RsExists, nullptr, nullptr, (void*)RsQuota};
static void* g_Rs = g_RsVt;
static void* __cdecl FakeRemoteStorage() { return &g_Rs; }
static void* __cdecl FakeSteamUser() { return &g_Rs; }

static void __declspec(naked) __cdecl WriteRecords(BYTE*, BYTE*, DWORD, DWORD)      // FUN_00B95870 with eax = 0, as from section 28
{
    __asm { xor eax, eax
            mov edx, 0x00B95870
            jmp edx }
}
static void __cdecl SectionSave(BYTE* buf, DWORD)
{
    static DWORD minutes;
    At<DWORD>((DWORD)buf + 0x11D88) = 9;
    At<DWORD>((DWORD)buf + 0x2000) = ++minutes;         // two saves are never alike (time played, position...)
    WriteRecords(buf + G_COUNT, buf + G_RECS, 20, 1);
}
static void __cdecl SectionLoad(BYTE* buf, DWORD)
{
    for (int i = 0; i < At<int>((DWORD)buf + G_COUNT); i++)
    {
        DWORD a[3] = {0, GARAGE, (DWORD)buf + G_RECS + i * 0x70};
        Call(0x005F6760, 0, 3, a);
    }
}
static void CarPool(DWORD pool, DWORD count)
{
    memset((void*)pool, 0, 0x48);
    At<DWORD>(pool + 0x18) = count;
    At<DWORD>(pool + 0x1C) = (DWORD)g_UiPool;
    At<BYTE>(pool + 0x20) = 1;
    InitializeCriticalSection((CRITICAL_SECTION*)(pool + 0x30));
    Call(0x005F7240, pool, 0, nullptr);
}
static DWORD Handler(int k, BYTE* buf) { DWORD a[2] = {(DWORD)buf, 1}; return Call(At<DWORD>(G_SECTION + k * 4), 0, 2, a); }
static void SaveGarage(BYTE* buf, int k = 0) { memset(buf, 0, G_BUFFER_SIZE); C1(0x00B95960, (DWORD)buf); Handler(k, buf); }
static void LoadGarage(BYTE* buf, int k = 0) { C1(0x00B95990, (DWORD)buf); Handler(k + 1, buf); }
static void AddCar(WORD slot, WORD variant, DWORD serial, DWORD custom, BYTE flags)
{
    BYTE r[0x70] = {};
    At<DWORD>((DWORD)r) = serial; At<DWORD>((DWORD)r + 4) = custom;
    At<WORD>((DWORD)r + 0xC) = slot; At<WORD>((DWORD)r + 0xE) = variant;
    for (DWORD i = 0; i < custom; i++) r[0x33 + i] = (BYTE)(serial + i);
    for (int i = 0; i < 0x20; i++) r[0x13 + i] = (BYTE)(serial * 3 + i);
    r[0x6C] = flags;
    DWORD a[3] = {0, GARAGE, (DWORD)r};
    CHECK(Call(0x005F6760, 0, 3, a), "no room for car %u", serial);
}
static void EmptyGarage() { C1(0x005F7D00, GARAGE); }
// the garage as text: every field a save keeps, in order
static DWORD GarageList(BYTE* out)
{
    DWORD n = 0, head = At<DWORD>(GARAGE);
    for (DWORD r = head; r && n < 200; r = At<DWORD>(r + 0x7C))
    {
        memcpy(out + n * 0x80, (void*)(r + 8), 0x78 - 8);
        memset(out + n * 0x80 + 0x70, 0, 0x10);
        n++;
        if (At<DWORD>(r + 0x7C) == head) break;
    }
    CHECK(n == At<DWORD>(GARAGE + 4), "garage list %u, count %u", n, At<DWORD>(GARAGE + 4));
    return n;
}
static void WriteSave(int slot, BYTE* buf)                                          // the game's save job
{
    static BYTE job[0xD0];
    memset(job, 0, sizeof job);
    At<int>((DWORD)job + 4) = -1; At<int>((DWORD)job + 0x64) = slot; At<BYTE*>((DWORD)job + 0xC4) = buf;
    CHECK(C1(0x00B954B0, (DWORD)job) == 0, "save %d not written", slot);
}
static void __fastcall NoRelease(void*, void*) {}
static BYTE* ReadSaveFile(int slot)                                                 // the call in FUN_00B94180
{
    BYTE* out = nullptr;
    int entry[2] = {slot, 0}, size[0x20] = {};
    static void* vt[32];
    static void* alloc[1] = {vt};
    vt[14] = (void*)FakePoolAlloc; vt[0x5C / 4] = (void*)NoRelease;
    DWORD a[4] = {(DWORD)&out, (DWORD)entry, (DWORD)size, (DWORD)alloc};
    DWORD r = Call(CallTarget(0x00B941B7), 0, 4, a);
    CHECK(r == 0xFFFFFFFF && out && size[0] == (int)G_SAVE_SIZE, "save %d not read: %08X", slot, r);
    return out;
}
// an added car whose files are missing is left out, the cars after it stay. Nodes are numbers from 1, the document is 1000
static const DWORD CARS = 245;
static char g_Taken[2][256];
static void* __cdecl NodeFirst(void* doc, const char*) { return (void*)((DWORD)doc == 1000 ? 1 : 0); }
static void* __cdecl NodeNext(void*, void* n, const char*) { return (void*)((DWORD)n < CARS ? (DWORD)n + 1 : 0); }
static const char* __cdecl NodeName(void* n, const char*) { static char s[16]; _snprintf(s, 16, "car%u", (DWORD)n); return s; }
static char __cdecl CarFileExists(const char* f) { return strcmp(f, "car106_veh.xtbl") && strcmp(f, "car108.xtbl"); }
static int __declspec(naked) __cdecl CallFilter(DWORD, DWORD, DWORD)     // (stub, node, document)
{
    __asm { push esi
            push edi
            push ebp
            mov eax, [esp + 0x10]
            mov esi, [esp + 0x14]
            mov edi, [esp + 0x18]
            mov ebp, edi
            push 0x0112088C
            push 0x0112088C
            call eax
            add esp, 8
            pop ebp
            pop edi
            pop esi
            ret }
}
static void __cdecl LoadCars(void*)
{
    static const DWORD SITES[2] = {0x00ACE774, 0x00ACD5C5};
    for (int k = 0; k < 2; k++)
        for (DWORD n = 1; n <= CARS; n++) g_Taken[k][n] = CallFilter(CallTarget(SITES[k]), n, 1000) == 0;
}
static void __cdecl UnloadCars(void*) {}
static void TestMissingCar()
{
    static const struct { DWORD at; void* to; } FAKES[] = {
        {0x00ACD980, (void*)LoadCars}, {0x00AC8990, (void*)UnloadCars}, {0x00DAFBD0, (void*)NodeFirst},
        {0x00DAFBE0, (void*)NodeNext}, {0x00DAFC00, (void*)NodeName}, {0x00DAD2C0, (void*)CarFileExists}};
    BYTE keep[(sizeof FAKES / sizeof *FAKES)][5];
    for (int i = 0; i < int(sizeof FAKES / sizeof *FAKES); i++) SetJmp(FAKES[i].at, FAKES[i].to, keep[i]);
    DWORD none = 0;
    C1(At<DWORD>(0x011906DC), (DWORD)&none);
    C1(At<DWORD>(0x011906D8), (DWORD)&none);            // the DLC pass, then the added cars'
    for (int k = 0; k < 2; k++)
        for (DWORD n = 1; n <= CARS; n++)      // 132 of those that have their files: no more fit in the game's buffer
            CHECK(!!g_Taken[k][n] == (n > 104 && n != 106 && n != 108 && n <= 104 + 2 + 132), "collector %d: car %u %s", k, n, g_Taken[k][n] ? "taken" : "left out");
    C1(At<DWORD>(0x011906DC), (DWORD)&none);
    for (int i = 0; i < int(sizeof FAKES / sizeof *FAKES); i++) memcpy((void*)FAKES[i].at, keep[i], 5);
}
// added cars by name: a vehicle table that changes between saving and loading
struct FakeCar { BYTE info[0x40]; BYTE variants[4 * 0x78]; };
static FakeCar g_Cars[16];                              // slots 121..136
static const BYTE* __cdecl FakeCarInfo(DWORD slot)
{
    slot = (WORD)slot - 121;
    return slot < 16 && At<DWORD>((DWORD)g_Cars[slot].info + 0x18) ? g_Cars[slot].info : nullptr;
}
static void PutCar(WORD slot, DWORD car, const char* variants)      // variants: one letter each, in order
{
    FakeCar& c = g_Cars[slot - 121];
    memset(&c, 0, sizeof c);
    At<DWORD>((DWORD)c.info + 0x18) = car;
    if (!car) return;
    At<DWORD>((DWORD)c.info + 0x24) = strlen(variants);
    At<void*>((DWORD)c.info + 0x28) = c.variants;
    for (DWORD i = 0; variants[i]; i++)
    {
        At<DWORD>((DWORD)c.variants + i * 0x78 + 4) = 0xF0000000 + variants[i];
        At<WORD>((DWORD)c.variants + i * 0x78 + 0xC) = (WORD)i;
    }
}
static void SetShown(DWORD serial, WORD shown)
{
    DWORD head = At<DWORD>(GARAGE), r = head;
    for (int i = 0; r && i < 200; i++, r = At<DWORD>(r + 0x7C)) if (At<DWORD>(r + 8) == serial) At<WORD>(r + 0x12) = shown;
}
// the car with this serial: slot, variant and shown variant as expected, the rest as AddCar made it; slot 0 = not there
static void IsCar(const char* what, DWORD serial, WORD slot, WORD variant = 0, WORD shown = 0)
{
    DWORD head = At<DWORD>(GARAGE), r = head, found = 0;
    for (int i = 0; r && i < 200; i++)
    {
        if (At<DWORD>(r + 8) == serial && !found++ && slot)
        {
            CHECK(At<WORD>(r + 0xE) == slot && At<WORD>(r + 0x10) == variant && At<WORD>(r + 0x12) == shown, "%s: car %u is %u / %u / %u, not %u / %u / %u",
                  what, serial, At<WORD>(r + 0xE), At<WORD>(r + 0x10), At<WORD>(r + 0x12), slot, variant, shown);
            CHECK(At<DWORD>(r + 0x50) == 9 && At<BYTE>(r + 0x15) == (BYTE)serial && At<BYTE>(r + 0x1D) == (BYTE)(serial + 8)
                  && At<BYTE>(r + 0x54) == (BYTE)(serial * 3), "%s: car %u lost its parts", what, serial);
        }
        r = At<DWORD>(r + 0x7C);
        if (r == head) break;
    }
    CHECK(found == (slot ? 1u : 0u), "%s: car %u is there %u times", what, serial, found);
}
static bool FileHas(const char* name, const char* text)
{
    FakeFile* f = FindFile(name);
    if (!f) return false;
    f->data[f->size] = 0;
    return strstr((char*)f->data, text) != nullptr;
}
static void __cdecl EmptyWorld() { C1(0x005F7D00, GARAGE); }
static void TestGarageNames(DWORD dlcCars)              // dlcCars in front: 1 = all in the save, 20 = the added cars are past it
{
    static BYTE a[G_BUFFER_SIZE], b[G_BUFFER_SIZE];
    BYTE keep[2][5];
    SetJmp(0x00AC0970, FakeCarInfo, keep[0]);
    SetJmp(0x005F61E0, EmptyWorld, keep[1]);
    auto newWorld = [] { Call(CallTarget(0x007073B9), 0, 0, nullptr); };
    CHECK(CallTarget(0x007073B9) != 0x005F61E0, "garage clear call not patched");
    memset(g_Cars, 0, sizeof g_Cars);
    enum { A = 0xA1111111, B = 0xB2222222, C = 0xC3333333, D = 0xD4444444 };
    PutCar(121, A, "xy"); PutCar(122, B, "xyz"); PutCar(123, C, "xyz");
    newWorld();
    for (DWORD i = 0; i < dlcCars; i++) AddCar(0x68, 1, 700 + i, 9, 0x60);
    AddCar(121, 1, 801, 9, 0x60); AddCar(122, 2, 802, 9, 0x60); AddCar(123, 1, 803, 9, 0x60); AddCar(123, 0, 804, 9, 0x60);
    SetShown(801, 0xFFFF); SetShown(802, 1); SetShown(803, 1); SetShown(804, 2);
    SaveGarage(a); WriteSave(13, a);
    CHECK(FileHas("sr3save_13.garage", "name=007A:0002:B2222222:F000007A") && !FileHas("sr3save_13.garage", "away="), "names not written");
    LoadGarage(ReadSaveFile(13));
    IsCar("same mods", 801, 121, 1, 0xFFFF); IsCar("same mods", 802, 122, 2, 1); IsCar("same mods", 804, 123, 0, 2);

    // A removed, D in B's old slot, C with its variants in another order and without y
    PutCar(121, B, "xyz"); PutCar(122, D, "xyz"); PutCar(123, 0, ""); PutCar(125, C, "zwx");
    newWorld();
    BYTE* f = ReadSaveFile(13);
    LoadGarage(f);
    CHECK(!memcmp(f, a, G_SAVE_SIZE), "buffer changed by loading");
    CHECK(At<DWORD>(GARAGE + 4) == dlcCars + 2, "%u cars", At<DWORD>(GARAGE + 4));
    IsCar("other mods", 801, 0); IsCar("other mods", 802, 121, 2, 1); IsCar("other mods", 803, 0); IsCar("other mods", 804, 125, 2, 0);
    LoadGarage(a); IsCar("checkpoint", 802, 121, 2, 1); IsCar("checkpoint", 803, 0);

    // saved without A: kept in the file, also through a second save, and back with the mod
    SaveGarage(b); WriteSave(14, b);
    CHECK(FileHas("sr3save_14.garage", "away=") && FileHas("sr3save_14.garage", "name=0079:0002:B2222222:F000007A"), "missing cars not kept");
    newWorld(); LoadGarage(ReadSaveFile(14)); SaveGarage(b); WriteSave(14, b);
    PutCar(126, A, "yx"); PutCar(125, C, "xyz");
    newWorld(); LoadGarage(ReadSaveFile(14));
    CHECK(At<DWORD>(GARAGE + 4) == dlcCars + 4, "back: %u cars", At<DWORD>(GARAGE + 4));
    IsCar("back", 801, 126, 0, 0xFFFF); IsCar("back", 802, 121, 2, 1); IsCar("back", 803, 125, 1, 1); IsCar("back", 804, 125, 0, 2);
    static BYTE list[200 * 0x80];
    DWORD n = GarageList(list), r = At<DWORD>(GARAGE);
    for (DWORD i = 1; i < n; i++) CHECK(At<DWORD>((DWORD)list + i * 0x80) > At<DWORD>((DWORD)list + (i - 1) * 0x80), "back: car %u isn't in its place", At<DWORD>((DWORD)list + i * 0x80));
    for (DWORD i = 0; i < n; i++, r = At<DWORD>(r + 0x7C)) CHECK(At<DWORD>(At<DWORD>(r + 0x7C) + 0x78) == r, "garage list broken at car %u", i);
    CHECK(r == At<DWORD>(GARAGE), "garage list isn't a ring");
    SaveGarage(b); WriteSave(14, b);
    CHECK(!FileHas("sr3save_14.garage", "away="), "cars both back and away");

    // a new game doesn't get the missing cars of the one before
    PutCar(126, 0, "");
    newWorld(); LoadGarage(ReadSaveFile(14)); IsCar("missing again", 801, 0);
    newWorld(); SaveGarage(b); WriteSave(14, b);
    CHECK(!FileHas("sr3save_14.garage", "away=") && !FileHas("sr3save_14.garage", "name="), "new game has cars of the old one");

    // without its file a save loads by number
    strcpy(FindFile("sr3save_13.garage")->name, "elsewhere");
    f = ReadSaveFile(13);
    newWorld(); LoadGarage(f);
    if (dlcCars == 1) { IsCar("no file", 801, 121, 1, 0xFFFF); IsCar("no file", 802, 122, 2, 1); }
    memset(FindFile("elsewhere"), 0, 40);
    newWorld();
    memcpy((void*)0x00AC0970, keep[0], 5); memcpy((void*)0x005F61E0, keep[1], 5);
}
// ---- gang vehicles (content_gangcars.cpp): the game's own table parser, sort, save section and vehicle lookups. Added cars
// are registered after the table was read, move to other slots and disappear.
static DWORD VehicleAt(DWORD slot) { return At<DWORD>(0x00AC0996) + slot * 0xB80; }
static DWORD PutVehicle(DWORD slot, const char* name, const wchar_t* text = L"x", const char* variant = "saints")      // name null: empty slot
{
    static BYTE variants[256][2 * 0x78];
    DWORD v = VehicleAt(slot);
    memset((void*)v, 0, 0xB80);
    if (!name) return 0;
    At<DWORD>(v + 0x18) = Hash(name);
    At<BYTE>(v + 0x1C) = 0xFF;
    At<DWORD>(v + 0x24) = 2;
    At<void*>(v + 0x28) = variants[slot];
    At<DWORD>((DWORD)variants[slot] + 4) = Hash("average");
    At<DWORD>((DWORD)variants[slot] + 0x78 + 4) = Hash(variant);
    At<WORD>((DWORD)variants[slot] + 0x78 + 0xC) = 1;
    wcscpy((wchar_t*)(v + 0x432), text);
    At<BYTE>(v + 0x874) = 0x80;
    return v;
}
static XNode* g_GangRoot;
static XNode* __cdecl GangOpen(const char*, void*, int) { return g_GangRoot; }
static DWORD g_GangLook[4] = {1, 2, 3, 4};
static DWORD* __cdecl GangLook(const char*) { return g_GangLook; }
static BYTE g_GangMessage[0x28];
static void __fastcall GangMessage(void*, void*, void* to, DWORD n) { memcpy(to, g_GangMessage, n); }
static const char* __cdecl SameText(const char* s) { return s; }
static const char* __fastcall PoolText(void*, void*, const char* s, DWORD, DWORD) { return s; }
static DWORD* __cdecl GangLookByHash(DWORD hash) { return hash == 0xBAD ? nullptr : hash == 0x600D ? g_GangLook + 2 : g_GangLook; }
static int __cdecl GangAction(const char* name) { return atoi(name); }
static const wchar_t* __cdecl GangText(const char* name, int) { static wchar_t w[32]; swprintf(w, 32, L"%hs", name); return w; }
// what the gang does with the choices (content_gangfix.cpp)
static int g_Gestures[3], g_GestureN;
static void __cdecl SeenGesture(BYTE*, int, BYTE*, int, int, int, int action, int, int, int, int) { g_Gestures[g_GestureN++ % 3] = action; }
static BYTE __cdecl PlayerAt(BYTE* human) { return human[0]; }
static int __cdecl AnyAnim(DWORD set, int) { return set == 0x77 ? 5 : -1; }
static void __declspec(naked) JustReturn() { __asm ret }
static void Greet(DWORD at, BYTE* member, BYTE* player)
{
    __asm {
        push ebx
        push esi
        mov eax, at
        mov esi, member
        mov ebx, player
        call eax
        pop esi
        pop ebx
    }
}
static void TestGangFixes(DWORD car, WORD slot)
{
    const DWORD CHOSEN = 0x05708970, SIGN = 0x0570896C;
    const DWORD old[4] = {At<DWORD>(CHOSEN), At<DWORD>(SIGN), At<DWORD>(0x05707E1C), At<DWORD>(0x05707E24)};
    DWORD out = 0, args[2] = {(DWORD)&out, 0};
    At<DWORD>(CHOSEN) = car;
    Call(0x00838BE0, 0, 2, args);
    CHECK(out == (slot | 1u << 16), "chosen gang vehicle: %08X, not slot %u in the saints variant", out, slot);
    At<DWORD>(CHOSEN) = 0;
    Call(0x00838BE0, 0, 2, args);
    CHECK(out == 0xFFFFFFFF, "no gang vehicle: %08X", out);

    static const struct { DWORD at; void* to; } FAKES[] = {
        {0x00952990, (void*)SeenGesture}, {0x0091E7F0, (void*)PlayerAt}, {0x0049CFB0, (void*)AnyAnim}, {0x00519AE9, (void*)JustReturn}, {0x00519AB8, (void*)JustReturn}};
    BYTE keep[5][5];
    for (int i = 0; i < 5; i++) SetJmp(FAKES[i].at, FAKES[i].to, keep[i]);
    static BYTE member[0x2000], player[0x2000], anim[0x20];
    static int insults[2][4] = {{900}, {2000}};
    player[0] = 1; At<DWORD>((DWORD)member + 0xD24) = (DWORD)anim; At<DWORD>((DWORD)anim + 0x10) = 0x77;
    At<DWORD>(0x05707E1C) = (DWORD)insults; At<DWORD>(0x05707E24) = 2;
    const DWORD signs = At<DWORD>(0x05708980), was = At<DWORD>(signs + 4);
    At<DWORD>(SIGN) = signs;
    auto gesture = [&](int insult, int action = -1)
    {
        const DWORD a[11] = {(DWORD)member, (DWORD)insult, (DWORD)player, 1, 1, 0, (DWORD)action, 0, 0, 0, 0};
        g_GestureN = 0;
        Call(CallTarget(0x00519AD2), 0, 11, a);
        return g_GestureN == 1 ? g_Gestures[0] : -99;
    };
    CHECK(CallTarget(0x00515A62) == CallTarget(0x00519AD2) && CallTarget(0x005158F4) == CallTarget(0x00519AD2), "gesture calls");
    At<int>(signs + 4) = 2000;                          // an insult that a mod added
    CHECK(gesture(1) == 2000 && gesture(0) == -1 && gesture(1, 7) == 7, "chosen insult: %d %d %d", gesture(1), gesture(0), gesture(1, 7));
    Greet(At<DWORD>(0x00519C54 + 5 * 4), member, player);
    CHECK(gesture(0) == 2000 && gesture(0) == -1, "greeting with the chosen sign, once");
    At<int>(signs + 4) = 950;                           // a compliment
    CHECK(gesture(0) == 950 && gesture(1) == -1, "chosen compliment");
    member[0x1CA8] = 2;                                 // another gang
    Greet(At<DWORD>(0x00519C54 + 5 * 4), member, player);
    CHECK(gesture(0) == -1, "another gang uses the sign");
    member[0x1CA8] = 0;
    At<DWORD>((DWORD)anim + 0x10) = 0x78;               // a character without that animation
    CHECK(gesture(0) == -1, "sign without an animation");
    At<DWORD>(signs + 4) = was;
    for (int i = 0; i < 5; i++) memcpy((void*)FAKES[i].at, keep[i], 5);
    At<DWORD>(CHOSEN) = old[0]; At<DWORD>(SIGN) = old[1]; At<DWORD>(0x05707E1C) = old[2]; At<DWORD>(0x05707E24) = old[3];
}

static void TestGangCars()
{
    enum : DWORD { CHOSEN = 0x05708970, GROUPS = 0x0570897C, SECTION = 0x0118F2A4 };
    static const struct { DWORD at; void* to; } FAKES[] = {
        {0x00DB0B90, (void*)GangOpen}, {0x00DAFB50, (void*)FakeClose}, {0x00DB1640, (void*)CsPoolAlloc},
        {0x00BE7590, (void*)GangLook}, {0x00BE7500, (void*)GangLook}, {0x00BE7550, (void*)GangLookByHash}, {0x00BE74C0, (void*)GangLookByHash},
        {0x00DB5500, (void*)PoolText}, {0x004AB1E0, (void*)GangAction}, {0x008491C0, (void*)GangText},
        {0x00880090, (void*)GangMessage}, {0x00A73AF0, (void*)SameText}, {0x005F61E0, (void*)EmptyWorld}};
    const int F = sizeof FAKES / sizeof *FAKES;
    BYTE keep[F][5];
    for (int i = 0; i < F; i++) SetJmp(FAKES[i].at, FAKES[i].to, keep[i]);
    CHECK(CallTarget(0x0083853C) != 0x00AC1530 && CallTarget(0x00707459) != 0x00838CC0 && At<DWORD>(0x0116CD68) != 0x00839120, "gang vehicles not patched");

    g_NodeN = 0;
    g_CsPoolAt = 0;
    static char filler[150][16];
    g_GangRoot = NewNode("Table");
    XNode* cust = AddChild(g_GangRoot, NewNode("GangCustomization"));
    AddChild(cust, NewNode("Name", "SR2_Player_Gang_Cust"));
    XNode* list = AddChild(cust, NewNode("gang_vehicles"));
    auto group = [&](const char* name)
    {
        XNode* g = AddChild(list, NewNode("gang_vehicles"));
        AddChild(g, NewNode("name", name));
        return AddChild(g, NewNode("Vehicles"));
    };
    auto car = [&](XNode* g, const char* name) { AddChild(AddChild(g, NewNode("Vehicle")), NewNode("Vehicle", name)); };
    XNode* first = group("initial");
    for (const char* n : {"base1", "add_b", "base2", "add_a", "base3", "plain", "typo", "add_a"}) car(first, n);
    XNode* more[2] = {group("more"), group("even more")};
    for (int i = 0; i < 150; i++) { snprintf(filler[i], 16, "filler%d", i); car(more[i >= 100], filler[i]); }
    XNode* def = AddChild(AddChild(cust, NewNode("PlayerDefaults")), NewNode("DefaultVehicles"));
    AddChild(def, NewNode("Slot1", "base1")); AddChild(def, NewNode("Slot2", "base2")); AddChild(def, NewNode("Slot3", "base3"));

    // 200 signs, their texts in reverse order
    XNode* signs = AddChild(AddChild(cust, NewNode("Gang_Signs")), NewNode("Pose"));
    static char sign[200][2][16];
    for (int i = 0; i < 200; i++)
    {
        snprintf(sign[i][0], 16, "S%03d", 199 - i); snprintf(sign[i][1], 16, "%d", 1000 + i);
        XNode* pose = AddChild(signs, NewNode("Pose"));
        AddChild(pose, NewNode("display_name", sign[i][0])); AddChild(pose, NewNode("animation", sign[i][1]));
    }

    DWORD base1 = PutVehicle(5, "base1", L"M"), base2 = PutVehicle(6, "base2", L"C"), base3 = PutVehicle(7, "base3", L"Z");
    PutVehicle(8, "plain", L"A", "ultimate");
    C0(0x00838CA0);                                     // game init: no added car yet
    DWORD groups = At<DWORD>(GROUPS), cars = At<DWORD>(groups);
    CHECK(At<BYTE>(0x05708985) == 3 && At<DWORD>(groups + 4) == 8 && At<DWORD>(cars) == base1 && !At<DWORD>(cars + 4), "table as the game reads it");
    auto world = [] { Call(CallTarget(0x007073B9), 0, 0, nullptr); Call(CallTarget(0x00707459), 0, 0, nullptr); };
    auto chosen = [](const char* what, DWORD a, DWORD b, DWORD c)
    {
        CHECK(At<DWORD>(CHOSEN) == a && At<DWORD>(CHOSEN + 4) == b && At<DWORD>(CHOSEN + 8) == c, "%s: %08X %08X %08X, not %08X %08X %08X", what,
              At<DWORD>(CHOSEN), At<DWORD>(CHOSEN + 4), At<DWORD>(CHOSEN + 8), a, b, c);
    };
    world();
    int wrong = 0;
    for (int i = 0; i < 200; i++) wrong += At<int>(0x05708148 + i * 4) != 199 - i;
    CHECK(At<BYTE>(0x05708986) == 200 && !wrong && At<DWORD>(0x0570896C) == At<DWORD>(0x05708980), "%u signs, %d sorted wrong", At<BYTE>(0x05708986), wrong);
    CHECK(At<DWORD>(groups + 4) == 3 && !At<DWORD>(groups + 0x18), "without added cars: %u", At<DWORD>(groups + 4));

    DWORD a = PutVehicle(121, "add_a", L"B"), b = PutVehicle(122, "add_b", L"Q");
    world();
    chosen("new game", base1, base2, base3);
    CHECK(At<DWORD>(groups + 4) == 5, "%u cars, not 5", At<DWORD>(groups + 4));
    const DWORD sorted[] = {a, base2, base1, b, base3};
    for (int i = 0; i < 5; i++)
        CHECK(At<BYTE>(0x05708048 + i) == 0 && At<DWORD>(cars + At<BYTE>(0x05707F48 + i) * 4) == sorted[i], "sorted: entry %d is %u", i, At<BYTE>(0x05707F48 + i));
    TestGangFixes(a, 121);
    // the plus in the menus: rows are counted as the menu shows them
    HMODULE lim = GetModuleHandleA("LimitAdjuster.asi");
    auto names = (void(__cdecl*)(const char*, const char*))GetProcAddress(lim, "SrttLimits_Names");
    auto row = (int(__cdecl*)(int, int))GetProcAddress(lim, "OfflineClass");
    names("vehicles", "add_a\nadd_b\n");
    for (int i = 0; i < 6; i++) CHECK((row(13, i) == 1) == (i == 0 || i == 3), "gang vehicle %d: %d", i, row(13, i));
    At<BYTE>(groups + 8) = 1;                           // a locked group isn't in the menu
    CHECK(row(13, 0) == 0, "locked gang vehicle marked");
    At<BYTE>(groups + 8) = 0;
    names("vehicles", "");
    wrong = 0;
    for (int i = -1; i < 201; i++) wrong += (row(12, i) == 1) != (i >= 0 && i < 200 && 199 - i >= 56);
    CHECK(!wrong, "%d gang signs marked wrong", wrong);
    const DWORD styles = At<DWORD>(0x05EA4114), looks = At<DWORD>(0x05EA410C);
    At<DWORD>(0x05EA4114) = 18; At<DWORD>(0x05EA410C) = 388;
    CHECK(row(10, 15) == 0 && row(10, 16) == 1 && row(10, 17) == 1 && row(10, 18) == 2, "gang styles");
    CHECK(row(11, 381) == 0 && row(11, 382) == 1 && row(11, 387) == 1 && row(11, 388) == 2, "gang members");
    At<DWORD>(0x05EA4114) = styles; At<DWORD>(0x05EA410C) = looks;

    static BYTE s[G_BUFFER_SIZE], t[G_BUFFER_SIZE];
    auto save = [](BYTE* buf, int k) { memset(buf, 0, G_BUFFER_SIZE); C1(0x00B95960, (DWORD)buf); C1(At<DWORD>(SECTION + k * 4), (DWORD)buf); Handler(k, buf); };
    auto load = [&](BYTE* buf, int k) { world(); C1(At<DWORD>(SECTION + 4 + k * 4), (DWORD)buf); Handler(k + 1, buf); };
    At<DWORD>(CHOSEN) = a; At<DWORD>(CHOSEN + 8) = b;
    save(s, 0); WriteSave(16, s);
    char line[3][32];
    snprintf(line[0], 32, "gang=0:%08X", Hash("add_a")); snprintf(line[1], 32, "gang=1:"); snprintf(line[2], 32, "gang=2:%08X", Hash("add_b"));
    CHECK(FileHas("sr3save_16.garage", line[0]) && !FileHas("sr3save_16.garage", line[1]) && FileHas("sr3save_16.garage", line[2]), "names not written");
    load(ReadSaveFile(16), 0); chosen("same mods", a, base2, b);

    // other numbers: add_b has add_a's old one
    b = PutVehicle(121, "add_b", L"Q"); PutVehicle(122, "other", L"K"); a = PutVehicle(130, "add_a", L"B");
    load(ReadSaveFile(16), 0); chosen("other numbers", a, base2, b);
    load(s, 0); chosen("checkpoint", a, base2, b);
    // a co-op client: the live choices are the host's, the client's own ones lie aside
    load(s, 2);
    CHECK(At<BYTE>(0x05D1503F) == 130 && At<BYTE>(0x05D15040) == 6 && At<BYTE>(0x05D15041) == 121, "client: %u %u %u",
          At<BYTE>(0x05D1503F), At<BYTE>(0x05D15040), At<BYTE>(0x05D15041));
    chosen("client: the host's", base1, base2, base3);
    save(t, 2); WriteSave(17, t);
    CHECK(FileHas("sr3save_17.garage", line[0]) && FileHas("sr3save_17.garage", line[2]), "client: names not written");

    // add_a's mod is gone: a stand-in, the name stays with the save, and it comes back
    PutVehicle(130, nullptr);
    load(ReadSaveFile(16), 0); chosen("missing", base1, base2, b);
    save(t, 0); WriteSave(17, t);
    CHECK(FileHas("sr3save_17.garage", line[0]), "missing car's name not kept");
    a = PutVehicle(140, "add_a", L"B");
    load(ReadSaveFile(17), 0); chosen("back", a, base2, b);
    PutVehicle(140, nullptr);
    load(ReadSaveFile(17), 0);
    At<DWORD>(CHOSEN) = base3;                          // the player picks another one instead
    save(t, 0); WriteSave(17, t);
    CHECK(!FileHas("sr3save_17.garage", line[0]), "name of a car that was replaced");
    world(); save(t, 0); WriteSave(17, t);
    CHECK(!FileHas("sr3save_17.garage", "gang="), "new game has cars of the old one");

    // no names (an older save): by number, a number without a car gets the stand-in
    strcpy(FindFile("sr3save_16.garage")->name, "elsewhere");
    BYTE* f = ReadSaveFile(16);
    load(f, 0); chosen("no file", b, base2, VehicleAt(122));
    PutVehicle(121, nullptr);
    load(f, 0); chosen("no file, no car", base1, base2, VehicleAt(122));
    memset(g_GangMessage, 0, sizeof g_GangMessage);
    g_GangMessage[0x23] = 200; g_GangMessage[0x24] = 7; g_GangMessage[0x25] = 121;
    DWORD none[4] = {};
    Call(At<DWORD>(0x0116CD68), 0, 4, none); chosen("host's cars", base1, base3, base3);

    // looks: a missing one and its style become random / generic, one that is there stays; signs: the last one, and one too many
    DWORD random = (DWORD)g_GangLook, there = random + 8;
    save(t, 0);
    At<DWORD>((DWORD)t + 0x2B68) = At<DWORD>((DWORD)t + 0x2B68 + 0x10) = 0xBAD;
    At<DWORD>((DWORD)t + 0x2B68 + 4) = 0x600D; At<DWORD>((DWORD)t + 0x2B68 + 0x14) = 0xBAD;
    At<BYTE>((DWORD)t + 0x2B68 + 0x21) = 199;
    load(t, 0);
    CHECK(At<DWORD>(0x0570894C) == random && At<DWORD>(0x0570895C) == random && At<DWORD>(0x05708950) == there && !At<DWORD>(0x05708960), "looks %08X %08X %08X %08X",
          At<DWORD>(0x0570894C), At<DWORD>(0x0570895C), At<DWORD>(0x05708950), At<DWORD>(0x05708960));
    CHECK(At<DWORD>(At<DWORD>(0x0570896C) + 4) == 1199, "sign 200 not chosen");
    save(s, 0);                                         // reads the looks: crashes with an empty one
    CHECK(At<BYTE>((DWORD)s + 0x2B68 + 0x21) == 199, "sign 200 not saved");
    At<BYTE>((DWORD)t + 0x2B68 + 0x21) = 200;
    load(t, 0);
    CHECK(At<DWORD>(At<DWORD>(0x0570896C) + 4) == 1000, "missing sign");

    // 103 + 50 cars: 128 at most, or the game's signed counters run off
    for (int i = 0; i < 150; i++) PutVehicle(i < 100 ? 10 + i : 23 + i, filler[i], L"F");
    world();
    CHECK(At<DWORD>(groups + 4) == 3 && At<DWORD>(groups + 0x18) == 100 && At<DWORD>(groups + 0x2C) == 25, "full list: %u + %u + %u",
          At<DWORD>(groups + 4), At<DWORD>(groups + 0x18), At<DWORD>(groups + 0x2C));
    for (int i = 0; i < 256; i++) memset((void*)VehicleAt(i), 0, 0xB80);
    for (const char* n : {"elsewhere", "sr3save_16.sr3s_pc", "sr3save_17.garage", "sr3save_17.sr3s_pc"}) if (FakeFile* x = FindFile(n)) x->name[0] = 0;
    for (int i = 0; i < F; i++) memcpy((void*)FAKES[i].at, keep[i], 5);
    Out("gang vehicles: added cars listed, saved by name, gone and back\n");
}

static void TestGarage()
{
    Out("-- garage\n");
    g_UiPoolVt[14] = (void*)FakePoolAlloc;
    CarPool(GARAGE_POOL, 64);
    CarPool(REWARD_POOL, 88);
    At<DWORD>(GARAGE) = At<DWORD>(GARAGE + 4) = 0;
    At<DWORD>(0x05D13788) = 100000000;
    BYTE keep[4][5];
    SetJmp(0x00B98770, SectionSave, keep[0]);
    SetJmp(0x00B99DC0, SectionLoad, keep[1]);
    SetJmp(0x00DABAD0, TextPrint, keep[2]);
    SetJmp(0x00B942F0, NoRelease, keep[3]);
    // its stack argument is the callee's to clean: ret 4
    static const BYTE ret4[] = {0xC2, 4, 0};
    memcpy((void*)0x00B942F0, ret4, 3);
    DWORD old;
    VirtualProtect((void*)0x0101F5A4, 0x30, PAGE_READWRITE, &old);
    At<void*>(0x0101F5D0) = (void*)FakeRemoteStorage;
    At<void*>(0x0101F5A4) = (void*)FakeSteamUser;
    CHECK(At<DWORD>(G_SECTION) != 0x00B98770 && CallTarget(0x00B9555B) != 0x00B94EA0 && CallTarget(0x00B941B7) != 0x00B94FC0, "not patched");

    static BYTE a[G_BUFFER_SIZE], b[G_BUFFER_SIZE], c[G_BUFFER_SIZE], want[200 * 0x80], got[200 * 0x80];
    // 11 cars of the base game among 46 DLC / added ones, some of those granted
    for (DWORD i = 0; i < 57; i++)
        if (i % 5 == 4) AddCar((WORD)(i + 3), 1, 100 + i, 0x10, 0x60);
        else AddCar((WORD)(0x68 + i), (WORD)(i % 4), 100 + i, i % 0x3A, i % 6 == 0 ? 0x41 : 0x60);
    DWORD cars = GarageList(want);
    CHECK(cars == 57, "%u cars", cars);
    SaveGarage(a);
    CHECK(At<int>((DWORD)a + G_COUNT) == 20 && At<int>((DWORD)a + 0xB760) == 11, "counts in the save: %d, %d", At<int>((DWORD)a + G_COUNT), At<int>((DWORD)a + 0xB760));
    for (DWORD i = G_RECS + 20 * 0x70; i < G_BUFFER_SIZE; i++) CHECK(!a[i], "written past the 20 records: %X", i);

    // another save is made before the first one reaches its file
    AddCar(0x90, 0, 900, 5, 0x60);
    SaveGarage(b);
    WriteSave(3, a);
    WriteSave(4, b);
    // the base game's cars come first after loading: compare the DLC / added ones in order, and the number
    auto dlc = [](BYTE* l, DWORD n) { DWORD k = 0; for (DWORD i = 0; i < n; i++) if (At<WORD>((DWORD)l + i * 0x80 + 6) >= 0x68) memmove(l + k++ * 0x80, l + i * 0x80, 0x80); return k; };
    DWORD wantDlc = dlc(want, cars);
    auto same = [&](const char* what, DWORD all, DWORD n)
    {
        DWORD k = GarageList(got);
        CHECK(k == all, "%s: %u cars, not %u", what, k, all);
        k = dlc(got, k);
        CHECK(k == n && !memcmp(got, want, n * 0x80), "%s: %u DLC / added cars, not the %u saved", what, k, n);
    };
    CHECK(wantDlc == 46, "%u DLC / added cars", wantDlc);
    EmptyGarage();
    BYTE* f = ReadSaveFile(3);
    CHECK(!memcmp(f, a, G_SAVE_SIZE), "save file changed");
    LoadGarage(f);
    same("save 3", 57, 46);
    CHECK(!memcmp(f, a, G_SAVE_SIZE), "buffer changed by loading");
    LoadGarage(ReadSaveFile(4));
    CHECK(GarageList(got) == 58, "save 4: %u cars", At<DWORD>(GARAGE + 4));
    // checkpoints: buffers without a file, an older one after a newer one, twice, and the handlers of a co-op client
    // the game writes a buffer's header after its garage part, and may change it while loading
    At<DWORD>((DWORD)a + 0x10) = 0x1234; At<DWORD>((DWORD)a + 0x16308) = 7;
    LoadGarage(a); same("checkpoint", 57, 46);
    LoadGarage(b); CHECK(GarageList(got) == 58, "second checkpoint");
    LoadGarage(a, 2); same("co-op checkpoint", 57, 46);
    SaveGarage(c, 2);
    CHECK(At<int>((DWORD)c + G_COUNT) == 20, "co-op count %d", At<int>((DWORD)c + G_COUNT));
    LoadGarage(c, 2); same("co-op save", 57, 46);
    // the only difference is a car past the 20
    for (DWORD r = At<DWORD>(GARAGE), i = 0; i < 57; r = At<DWORD>(r + 0x7C), i++) if (i == 50) At<BYTE>(r + 0x54) ^= 0x55;
    SaveGarage(c); LoadGarage(c);
    DWORD k = dlc(got, GarageList(got));
    CHECK(k == 46 && memcmp(got, want, 46 * 0x80), "change past the 20 not kept");

    // the plugin removed: the game's own loader gets 20 whole cars
    EmptyGarage(); C1(0x00B95990, (DWORD)a); SectionLoad(a, 1);
    same("without the plugin", 31, 20);
    // file missing
    FakeFile* g3 = FindFile("sr3save_03.garage"); FakeFile* s3 = FindFile("sr3save_03.sr3s_pc");
    CHECK(g3 && s3 && FindFile("sr3save_04.garage"), "no .garage file");
    if (!g3 || !s3) return;
    strcpy(g3->name, "elsewhere");
    LoadGarage(ReadSaveFile(3)); same("missing file", 31, 20);
    // the save copied to another slot, with the file still under its old name
    strcpy(g3->name, "sr3save_03.garage"); strcpy(s3->name, "sr3save_07.sr3s_pc");
    LoadGarage(ReadSaveFile(7)); same("copied save", 57, 46);
    strcpy(s3->name, "sr3save_03.sr3s_pc");
    // the file of another save / a damaged one
    FakeFile* g4 = FindFile("sr3save_04.garage");
    if (g4) { strcpy(g3->name, "elsewhere"); strcpy(g4->name, "sr3save_03.garage"); }
    LoadGarage(ReadSaveFile(3)); same("stale file", 31, 20);
    if (g4) strcpy(g4->name, "sr3save_04.garage");
    strcpy(g3->name, "sr3save_03.garage");
    int size = g3->size; g3->size -= 100;
    LoadGarage(ReadSaveFile(3)); same("cut file", 56, 45);
    g3->size = size;
    // a file as the first version of this format wrote it
    static char text[0x4000];
    memcpy(text, g3->data, size); text[size] = 0;
    char* id = strstr(text, "save=");
    CHECK(id, "no save id");
    if (id)
    {
        int n = _snprintf((char*)g3->data, sizeof g3->data, "; an older comment\n; (another line)\n%s", id);
        g3->size = n;
        LoadGarage(ReadSaveFile(3)); same("older file", 57, 46);
    }

    // a save of the game alone: count past its array
    memcpy(c, a, sizeof c);
    At<int>((DWORD)c + G_COUNT) = 27;
    LoadGarage(c); same("count 27", 31, 20);

    // cars an unlock granted twice, in the 20 and past them; same cars that were driven stay
    EmptyGarage();
    for (DWORD i = 0; i < 18; i++) AddCar(0x68, 0, 200 + i, 0, 0x89);               // the game's own DLC: never touched
    AddCar(130, 1, 300, 0, 0x89); AddCar(130, 1, 301, 0, 0x89);
    AddCar(130, 1, 302, 0, 0x89); AddCar(130, 2, 303, 0, 0x89); AddCar(130, 1, 304, 0, 0x60);
    SaveGarage(c); LoadGarage(c);
    CHECK(GarageList(got) == 21, "granted twice: %u cars, not 21", At<DWORD>(GARAGE + 4));

    // few cars: no file is made, an old one is emptied
    EmptyGarage();
    for (DWORD i = 0; i < 20; i++) AddCar(0x70, 0, 400 + i, 1, 0x60);
    SaveGarage(c);
    WriteSave(9, c);
    CHECK(!FindFile("sr3save_09.garage"), "file made for 20 cars");
    WriteSave(3, c);
    g3->data[g3->size] = 0;
    CHECK(!strstr((char*)g3->data, "rec="), "old file not emptied");
    LoadGarage(ReadSaveFile(3)); CHECK(GarageList(got) == 20, "20 cars");

    // both pools full: 64 stored + 88 granted cars all survive, one more is refused by the game
    EmptyGarage();
    for (DWORD i = 0; i < 152; i++) AddCar((WORD)(0x68 + i % 100), 0, 500 + i, 3, i < 64 ? 0x60 : 0x41);
    cars = GarageList(want); wantDlc = dlc(want, cars);
    SaveGarage(c); WriteSave(5, c); EmptyGarage();
    LoadGarage(ReadSaveFile(5)); same("full garage", 152, 152);
    BYTE extra[0x70] = {}; extra[0xC] = 0x70;
    DWORD x[3] = {0, GARAGE, (DWORD)extra};
    extra[0x6C] = 0x60;
    CHECK(!Call(0x005F6760, 0, 3, x), "garage larger than the game's");
    EmptyGarage();
    TestMissingCar();
    TestGarageNames(0);
    TestGarageNames(1);
    TestGarageNames(20);
    TestGarageNames(18);
    TestGangCars();
    Out("%d files written\n", g_FileWrites);
    memcpy((void*)0x00B98770, keep[0], 5); memcpy((void*)0x00B99DC0, keep[1], 5);
    memcpy((void*)0x00DABAD0, keep[2], 5); memcpy((void*)0x00B942F0, keep[3], 5);
}

// ---- decals: the game's own pool init / create / free and the three functions that fill the draw list ----
static void* __fastcall DecalMemory(void*, void*, DWORD size, DWORD, DWORD, DWORD) { return VirtualAlloc(nullptr, size, MEM_COMMIT, PAGE_READWRITE); }
static bool __fastcall DecalOwned(void*, void*, void*) { return true; }
static void TestDecals(DWORD cap)
{
    Out("-- decals (%u)\n", cap);
    static void* vt[16];
    static void* memory[1] = {vt};
    static BYTE flags[0x40], renderer[0x80];
    static DWORD made[8192], entry[0x200 * 4], pass[16];
    vt[2] = (void*)DecalOwned; vt[14] = (void*)DecalMemory;
    CHECK(At<DWORD>(0x0474AAC4) == cap, "pool capacity %u", At<DWORD>(0x0474AAC4));
    C1(0x00E75340, (DWORD)memory);
    CHECK(At<DWORD>(0x0474AAC8) == 0, "used after the init: %u", At<DWORD>(0x0474AAC8));
    DWORD n = 0;
    while (n < 8192) { DWORD d = C0(0x00E754C0); if (!d) break; made[n++] = d; }
    CHECK(n == cap && At<DWORD>(0x0474AAC8) == cap, "%u decals made", n);
    for (DWORD i = 1; i < n; i++) if (made[i] - made[i - 1] != 0xE0) { CHECK(false, "decal %u not behind the last one", i); break; }
    for (DWORD i = 0; i < n; i++) { memset((void*)(made[i] + 4), 0, 0xDC); Call(0x00E753D0, made[i], 0, nullptr); }
    CHECK(At<DWORD>(0x0474AAC8) == 0 && C0(0x00E754C0) == made[n - 1], "freed decals come back");
    At<DWORD>(0x0474AAC8) = At<DWORD>(0x0474AACC) = At<DWORD>(0x0474AAD0) = At<DWORD>(0x0474AAD8) = 0;

    const DWORD list = cap > 0x200 ? cap : 0x200, mem = At<DWORD>(0x00E6E556);
    CHECK((mem == 0x060FDC80) == (list == 0x200), "draw list at %08X", mem);
    DWORD keep = At<DWORD>(0x0699D348);
    At<DWORD>(0x0699D348) = (DWORD)renderer;
    *(void**)(renderer + 0x50) = flags;
    for (DWORD fn : {0x00E6DB90, 0x00E6DB30, 0x00E6DD10})
    {
        memset(flags, 0, sizeof flags);
        pass[6] = 0; pass[7] = mem;
        DWORD a[2] = {(DWORD)entry, 1}, room = fn == 0x00E6DB30 ? list - 1 : list;     // this one stops one short
        for (DWORD i = 0; i < room; i++) { entry[0] = fn + i; Call(fn, (DWORD)pass, 2, a); }
        CHECK(pass[6] == room && !At<DWORD>((DWORD)flags + 4), "%08X: %u of %u entries", fn, pass[6], room);
        CHECK(At<DWORD>(mem) == fn && At<DWORD>(mem + (room - 1) * 16) == fn + room - 1, "%08X: entries not in the list", fn);
        entry[0] = 1;
        Call(fn, (DWORD)pass, 2, a);
        CHECK(At<DWORD>((DWORD)flags + 4) == 0x20 && At<DWORD>(mem + (room - 1) * 16) == fn + room - 1, "%08X: one too many", fn);
        CHECK(fn != 0x00E6DB90 || pass[6] == list, "clamped to %u", pass[6]);
    }
    At<DWORD>(0x0699D348) = keep;
}

static void TestVanillaSettings()
{
    for (const UiPool& p : UI_POOLS)
    {
        UiInit(p, 2);
        CHECK(At<BYTE>(p.push) != 0xE9 && UiCreate(p.factory) && UiCreate(p.factory) && !UiCreate(p.factory),
              "%s raised with UiElements=0", p.name);
    }
    CHECK(At<DWORD>(0x00E9D316) == 1157 && At<BYTE>(UI_CREATE) == 0x8B, "tweens with UiElements=0");
    CHECK(At<BYTE>(0x008DBB17) != 0xE9, "items_inventory lookup changed with ItemsInventory=110");
}

// ---- explosion targets: only the ini counts ----
// The game's AABB query is replaced by one that returns its "max count" argument, and called the way the
// game's call at 0x005906F0 goes: the result is the limit in force.
static DWORD __cdecl FakeQuery(DWORD a, DWORD b, DWORD c, DWORD max, DWORD t, DWORD x, DWORD y)
{
    return a == 1 && b == 2 && c == 3 && t == 0x2E && x == 6 && y == 7 ? max : 0;
}

static void TestExplosionLimit(DWORD expect)
{
    Out("-- explosion targets, limit %u expected\n", expect);
    const DWORD FN = 0x0075C350;
    BYTE keep[5];
    DWORD old, args[7] = { 1, 2, 3, 64, 0x2E, 6, 7 };
    DWORD stub = CallTarget(0x005906F0);
    CHECK((stub == FN) == (expect == 64), "query call goes to %08X", stub);     // 64 = the game's code untouched
    memcpy(keep, (void*)FN, 5);
    VirtualProtect((void*)FN, 5, PAGE_EXECUTE_READWRITE, &old);
    At<BYTE>(FN) = 0xE9;
    At<DWORD>(FN + 1) = (DWORD)FakeQuery - (FN + 5);
    DWORD r = Call(stub, 0, 7, args);
    CHECK(r == expect, "limit in force %u", r);
    memcpy((void*)FN, keep, 5);
}

// ---- auto-sizing: SrttLimits_Need grows each limit in place, refuses once the table is in use ----
// The part of FUN_005D42D0 that puts the sizes of the streaming memory on its stack, run as it is patched now.
static DWORD g_Frame[0x18], g_FrameSp, g_FrameEsi, g_FrameEax;
static void __declspec(naked) FrameEnd()
{
    __asm
    {
        mov g_FrameEax, eax
        mov g_FrameEsi, esi
        mov esi, esp
        mov edi, offset g_Frame
        mov ecx, 0x18
        cld
        rep movsd
        mov esp, g_FrameSp
        popad
        ret
    }
}
static void __declspec(naked) FrameRun()
{
    __asm
    {
        pushad
        mov g_FrameSp, esp
        sub esp, 0x60
        mov eax, 0x005D5347
        jmp eax
    }
}
static void CheckSlotSizes(DWORD vehicle, DWORD character, DWORD closeup)
{
    BYTE* end = (BYTE*)0x005D538A, old[5];
    DWORD prot;
    VirtualProtect(end, 5, PAGE_EXECUTE_READWRITE, &prot);
    memcpy(old, end, 5);
    end[0] = 0xE9;
    *(int*)(end + 1) = (int)((DWORD)FrameEnd - (DWORD)end - 5);
    FlushInstructionCache(GetCurrentProcess(), end, 5);
    FrameRun();
    memcpy(end, old, 5);
    VirtualProtect(end, 5, prot, &prot);
    FlushInstructionCache(GetCurrentProcess(), end, 5);
    const DWORD* f = g_Frame;
    CHECK(f[0x10 / 4] == 20 * vehicle && f[0x30 / 4] == vehicle && f[0x2C / 4] == 0x300000, "vehicle sizes %X / %X / %X", f[4], f[12], f[11]);
    CHECK(g_FrameEsi == character && g_FrameEax == 25 * character && f[0x34 / 4] == 0x14000, "character sizes %X / %X / %X", g_FrameEsi, g_FrameEax, f[13]);
    // cutscene close-ups: 4 slots, taken off what the block has more
    CHECK(f[0x18 / 4] == 0xAF0000 + 4 * (closeup - 0x280000) && At<DWORD>(0x005D5442) == closeup && At<DWORD>(0x005D5460) == closeup
          && At<DWORD>(0x005D4F77) == closeup && closeup <= At<DWORD>(0x005D4F49), "close-up sizes %X / %X / %X / %X", f[6],
          At<DWORD>(0x005D5442), At<DWORD>(0x005D5460), At<DWORD>(0x005D4F77));
}

static void TestAuto()
{
    Out("-- auto-sizing\n");
    HMODULE m = GetModuleHandleA("LimitAdjuster.asi");
    auto need = m ? (DWORD(__cdecl*)(const char*, DWORD))GetProcAddress(m, "SrttLimits_Need") : nullptr;
    CHECK(need != nullptr, "SrttLimits_Need export");
    if (!need) return;

    // items_3d 2048 -> 447 needed: enough; 3000 -> 3300 (10%); base unchanged, new entries initialised
    DWORD base = At<DWORD>(0x00903DFC);
    CHECK(need("items_3d", 447) == 2048 && At<DWORD>(0x00903DE2) == 2048, "items_3d enough");
    // the co-op index width follows the exact item count
    auto coop = [](BYTE n) { return At<BYTE>(0x00896D56) == n && At<BYTE>(0x00896D5A) == n && At<BYTE>(0x00896EF7) == n && At<BYTE>(0x00896EFD) == n; };
    CHECK(coop(9), "co-op index not 9 bits with 447 items");
    need("items_3d", 512);
    CHECK(coop(9), "co-op index not 9 bits with 512 items");
    need("items_3d", 513);
    CHECK(coop(16), "co-op index not 16 bits with 513 items");
    DWORD c = need("items_3d", 3000);
    BYTE* last = (BYTE*)base + 3299 * 0xB8;
    CHECK(c == 3300 && At<DWORD>(0x00903DE2) == 3300 && At<DWORD>(0x00903DFC) == base
          && *(DWORD*)(last + 4) == INVALID && *(DWORD*)(last + 0x88) == 0xFFFFFFFF,
          "items_3d grow: %u, cap %u, base %08X -> %08X", c, At<DWORD>(0x00903DE2), base, At<DWORD>(0x00903DFC));
    At<DWORD>(0x059FD10C) = 5;                      // the game has started using the table
    c = need("items_3d", 4000);
    CHECK(c == 3300 && At<DWORD>(0x00903DE2) == 3300, "items_3d grown while in use: %u", c);
    At<DWORD>(0x059FD10C) = 0;
    CHECK(need("items_3d", 20000) == 16384, "items_3d ceiling");

    // interface images 2048 -> 2304 (ceiling)
    DWORD ib = At<DWORD>(0x00E8FBB6);
    c = need("interface images", 2200);
    CHECK(c == 2304 && At<DWORD>(0x00E903D6) == 2304 && At<DWORD>(0x00E8FBB6) == ib, "images grow: %u", c);

    // weapon media per bank 48 -> 13 needed: enough; 60 -> 76
    CHECK(need("weapon media per bank", 13) == 48, "media enough");
    c = need("weapon media per bank", 60);
    CHECK(c == 76 && At<BYTE>(0x00552841) == 76, "media grow: %u (push %u)", c, At<BYTE>(0x00552841));

    // store cameras: test ini 100 -> 150 needed -> 166; then 240 -> 255 (ceiling, for TestStores)
    DWORD table = At<DWORD>(0x0080AA51);
    CHECK((At<DWORD>(0x0080AA42) - table) / 0x3C == 100, "store cameras start at %u", (At<DWORD>(0x0080AA42) - table) / 0x3C);
    c = need("store camera views", 150);
    CHECK(c == 166 && At<DWORD>(0x0080AA42) == table + 166 * 0x3C && At<DWORD>(0x0080ADC6) == table + 166 * 0x3C
          && At<DWORD>(0x0080AA51) == table, "store cameras grow: %u", c);
    c = need("store camera views", 240);
    CHECK(c == 255, "store cameras ceiling: %u", c);
    // vehicle component pools (bytes): 256 KB enough for 63872; 300000 -> 330000 -> page 0x51000;
    // gpu 20 MB -> 22 MB; both operands of each pool follow
    CHECK(need("vehicle components cpu", 63872) == 0x40000, "vcomp cpu enough");
    c = need("vehicle components cpu", 300000);
    CHECK(c == 0x51000 && At<DWORD>(0x005D3AE8) == 0x51000 && At<DWORD>(0x005D3B42) == 0x51000, "vcomp cpu grow: %X", c);
    c = need("vehicle components gpu", 20 * 1024 * 1024);
    CHECK(c == 0x1600000 && At<DWORD>(0x005D3AF8) == 0x1600000 && At<DWORD>(0x005D3B9C) == 0x1600000, "vcomp gpu grow: %X", c);
    // obscured VIDs 32768 -> needs 40000 -> 44000 (both caps); obscured slots: static 4096, can't grow
    DWORD vb = At<DWORD>(0x009FC869);
    c = need("obscured VIDs", 40000);
    CHECK(c == 44000 && At<DWORD>(0x009FC859) == 44000 && At<DWORD>(0x009FC892) == 44000
          && vb != 0x05A7ADC0 && At<DWORD>(0x009FC8A6) == vb, "obscured VIDs grow: %u, base %08X", c, vb);
    CHECK(need("obscured slots", 1334) == 4096 && need("obscured slots", 5000) == 4096, "obscured slots auto");
    // compositing layers 1200 -> needs 1500 -> 1650; normals 16 -> needs 20 -> 36 (MinSpare 16)
    c = need("compositing layers", 1500);
    CHECK(c == 1650 && At<DWORD>(0x009FC12B) == 1650, "compositing grow: %u (cap %u)", c, At<DWORD>(0x009FC12B));
    c = need("customization normals", 20);
    CHECK(c == 36 && At<BYTE>(0x009FBD37) == 36, "normals grow: %u (cap %u)", c, At<BYTE>(0x009FBD37));
    // vehicle cameras: ini 160 sets / 56 views -> needs 200 sets, 50 views -> 220 / 66
    c = need("vehicle camera sets", 200);
    CHECK(c == 220, "vehicle camera sets grow: %u", c);
    c = need("vehicle camera views", 50);
    CHECK(c == 66, "vehicle camera views grow: %u", c);
    // phase 2 (test ini floors: vehicles 200, inventory 150, cues 1000, Mixtape 200)
    // vehicles: 133 enough; 240 -> 264 -> ceiling 256 (every bound, the table base unchanged)
    DWORD vt = At<DWORD>(0x00AC0996);
    CHECK(need("vehicles", 133) == 200 && At<DWORD>(0x00AC0976) == 200, "vehicles enough");
    c = need("vehicles", 240);
    CHECK(c == 256 && At<DWORD>(0x00AC0976) == 256 && At<DWORD>(0x00AAE95F) == 256 && At<DWORD>(0x00AC0925) == 256 * 0xB80
          && At<DWORD>(0x00AC0996) == vt, "vehicles grow: %u", c);
    // items_inventory: 108 enough; refused while the parser has written entries; 230 -> 253 -> 250
    DWORD ib0 = At<DWORD>(0x008DB806);
    CHECK(need("items_inventory", 108) == 150 && At<DWORD>(0x008DB61A) == 150 * 0x34, "inventory enough");
    At<DWORD>(0x05912310) = 3;
    CHECK(need("items_inventory", 200) == 150 && At<DWORD>(0x008DB61A) == 150 * 0x34, "inventory grown while in use");
    At<DWORD>(0x05912310) = 0;
    c = need("items_inventory", 230);
    CHECK(c == 250 && At<DWORD>(0x008DB61A) == 250 * 0x34 && At<DWORD>(0x008DBB74) == ib0 + 250 * 0x34 + 4
          && At<DWORD>(0x008DBEBF) == ib0 + 250 * 0x34 + 4 && At<DWORD>(0x008DB806) == ib0, "inventory grow: %u", c);
    // radio cues: 1499 -> 1648 (memset + clear-loop end follow); refused once a cue is registered; 1900 -> 2090
    c = need("radio cues", 1499);
    DWORD loopEnd = At<DWORD>(0x0055EFFF);
    CHECK(c == 1648 && At<DWORD>(0x0055B631) == 1648 && At<DWORD>(0x0055DFA5) == 1648 * 20, "cues grow: %u", c);
    At<WORD>(0x047C7A5C) = 1;
    CHECK(need("radio cues", 1900) == 1648, "cues grown while in use");
    At<WORD>(0x047C7A5C) = 0;
    c = need("radio cues", 1900);
    CHECK(c == 2090 && At<DWORD>(0x0055B631) == 2090 && At<DWORD>(0x0055DFA5) == 2090 * 20
          && At<DWORD>(0x0055EFFF) == loopEnd + (2090 - 1648) * 20, "cues grow 2: %u", c);
    // Mixtape: 152 enough; refused once parsed; 466 -> 512
    CHECK(need("Mixtape tracks", 152) == 200, "Mixtape enough");
    At<DWORD>(0x0571E7B0) = 2;
    CHECK(need("Mixtape tracks", 300) == 200, "Mixtape grown while parsed");
    At<DWORD>(0x0571E7B0) = 0;
    c = need("Mixtape tracks", 466);
    CHECK(c == 512 && At<DWORD>(0x0083D186) == 512, "Mixtape grow: %u", c);
    // characters 1024: 405 enough, 1000 -> 1100 (cap operand); cheats 400: 109 enough, 500 -> 550 (push + 2 bounds)
    CHECK(need("characters", 405) == 1024, "characters enough");
    c = need("characters", 1000);
    CHECK(c == 1100 && At<DWORD>(0x00BE7C9A) == 1100, "characters grow: %u", c);
    CHECK(need("cheats", 109) == 400, "cheats enough");
    c = need("cheats", 500);
    CHECK(c == 550 && At<DWORD>(0x006FA937) == 550 && At<DWORD>(0x006F8362) == 550 && At<DWORD>(0x006F8442) == 550,
          "cheats grow: %u", c);
    // phase 3: sound banks (test ini 600): 500 enough; refused while the map is in use; 931 -> 1024 (layout rewritten
    // for TestSoundBanks); main homies (test ini 48): 25 enough, 48 -> 64 (MinSpare) for TestUnlocks
    DWORD bmap = At<DWORD>(0x00489B4E);
    CHECK(need("sound banks", 500) == 600, "banks enough");
    At<WORD>(bmap + 4) = 1;
    CHECK(need("sound banks", 931) == 600, "banks grown while the map is in use");
    At<WORD>(bmap + 4) = 0;
    c = need("sound banks", 931);
    CHECK(c == 1024 && At<DWORD>(0x0048E1D1) == 1024 && At<DWORD>(0x0048EAFA) == 0x44C + 2 * 1024
          && At<DWORD>(0x00489B4E) == bmap, "banks grow: %u", c);
    CHECK(need("main homies", 25) == 48, "homies enough");
    c = need("main homies", 48);
    CHECK(c == 64 && At<BYTE>(0x007E581D) == 64, "homies grow: %u", c);
    // effects 1024 / vfx 1024 / explosions 256: enough, then grow (before anything is loaded)
    CHECK(need("effects", 669) == 1024 && need("vfx", 592) == 1024 && need("explosions", 101) == 256, "fx enough");
    c = need("effects", 1100);
    CHECK(c == 1210 && At<DWORD>(0x005C36EC) == 1210, "effects grow: %u", c);
    c = need("vfx", 1100);
    CHECK(c == 1210 && At<DWORD>(0x005C3EC7) == 1210, "vfx grow: %u", c);
    c = need("explosions", 300);
    CHECK(c == 330, "explosions grow: %u", c);
    // vehicle slot 2 MB as in the game -> 1,451,154 needed (the game's biggest): enough, nothing written; then with the 10%
    // spare, rounded to 64 KB: 1,932,670 -> 0x210000, 2 MB + 1 -> 0x240000, 3 MB -> 0x350000. The characters keep their size
    CHECK(need("vehicle slot", 1451154) == 0x200000 && At<DWORD>(0x005D5362) == 20 * 0x200000, "vehicle slot enough");
    CheckSlotSizes(0x200000, 0x200000, 0x280000);
    At<DWORD>(0x0489CD1C + 0x38) = 1;               // FUN_005D3AC0 has run
    CHECK(need("vehicle slot", 0x300000) == 0x200000, "vehicle slot grown after setup");
    CHECK(need("character slot", 0x300000) == 0x200000, "character slot grown after setup");
    CHECK(need("character close-up", 0x300000) == 0x280000, "character close-up grown after setup");
    At<DWORD>(0x0489CD1C + 0x38) = 0;
    c = need("vehicle slot", 1932670);
    CHECK(c == 0x210000, "vehicle slot spare: %X", c);
    c = need("vehicle slot", 0x200001);
    CHECK(c == 0x240000, "vehicle slot first step: %X", c);
    CheckSlotSizes(0x240000, 0x200000, 0x280000);
    c = need("vehicle slot", 0x300000);
    CHECK(c == 0x350000 && At<DWORD>(0x005D58E9) == 2 * 0x350000, "vehicle slot grow: %X", c);
    // characters: 1.05 MB enough; 4 MB -> 4.4. Close-ups: the game's biggest + 10% -> 0x2A0000; 10 MB -> 0xA80000; more than
    // the co-op player's 16 MB block: stays at that
    CHECK(need("character slot", 1054124) == 0x200000, "character slot enough");
    c = need("character slot", 0x400000);
    CHECK(c == 0x470000, "character slot grow: %X", c);
    c = need("character close-up", 2499088);
    CHECK(c == 0x2A0000, "character close-up spare: %X", c);
    CheckSlotSizes(0x350000, 0x470000, 0x2A0000);
    c = need("character close-up", 10000000);
    CHECK(c == 0xA80000, "character close-up grow: %X", c);
    CheckSlotSizes(0x350000, 0x470000, 0xA80000);
    c = need("character close-up", 0xFFFFFF);
    CHECK(c == 0x1000000, "character close-up most: %X", c);
    // animations (test ini 6800) -> 5993 needed: enough; 6600 -> 7260; in use: kept; 9000 -> the 7500 ceiling.
    // The anim FILE tables are never touched (7500 = id-space bound): cap, records base, slot count unchanged
    DWORD apr = At<DWORD>(0x00499F27), aph = At<DWORD>(0x00499ED9);
    CHECK(need("animations", 5993) == 6800 && At<DWORD>(0x00499EB3) == 6800, "animations enough");
    c = need("animations", 6600);
    CHECK(c == 7260 && At<DWORD>(0x0049A17F) == 7260 && At<DWORD>(0x00499F27) == apr && At<DWORD>(0x00499ED9) == aph,
          "animations grow: %u", c);
    At<DWORD>(0x06538358) = 3;                      // properties exist
    CHECK(need("animations", 7000) == 7260, "animations grown while in use");
    At<DWORD>(0x06538358) = 0;
    CHECK(need("animations", 9000) == 7500 && At<DWORD>(0x0049A5F4) == 7500, "animations ceiling");
    CHECK(At<DWORD>(0x0049A1D4) == 0x1D4C && At<DWORD>(0x004998FD) == 0x0647E440 && At<DWORD>(0x004AA626) == 0x3A98
          && At<DWORD>(0x0049B3A9) == 0x1D4C && At<DWORD>(0x0049E487) == 0x1D4C, "anim file tables untouched");
    // animation triggers 16384 -> 7232 needed: enough; 20000 -> 22000, not while entries exist
    DWORD tlp = At<DWORD>(0x004B6B6A);
    CHECK(need("animation triggers", 7232) == 16384 && At<DWORD>(0x004B6B19) == 16384, "triggers enough");
    At<DWORD>(0x06315C74) = 1;
    CHECK(need("animation triggers", 20000) == 16384, "triggers grown while in use");
    At<DWORD>(0x06315C74) = 0;
    c = need("animation triggers", 20000);
    CHECK(c == 22000 && At<DWORD>(0x004B6B19) == 22000 && At<DWORD>(0x004B6B6A) == tlp, "triggers grow: %u", c);
    // item preload: 1024 KB cpu / 28672 KB gpu from the ini; 19 MB gpu needed: enough; not after setup; 30 MB -> 33 MB (4 KB)
    CHECK(At<DWORD>(0x005D537E) == 0x100000 && At<DWORD>(0x005D5386) == 0x1C00000, "item preload operands");
    CHECK(need("item preload gpu", 19088132) == 0x1C00000 && need("item preload cpu", 520000) == 0x100000, "item preload enough");
    At<DWORD>(0x0489CD54) = 1;
    CHECK(need("item preload gpu", 30000000) == 0x1C00000, "item preload grown after setup");
    At<DWORD>(0x0489CD54) = 0;
    c = need("item preload gpu", 30000000);
    CHECK(c == 0x1F79000 && At<DWORD>(0x005D5386) == 0x1F79000, "item preload grow: %X", c);
    // interface slot: 1024 KB from the ini (3 operands, pool push +the same); 545,941 needed: enough; not after
    // set-up; 2,000,000 -> 2,200,000 rounded to 4 KB = 0x21A000
    CHECK(At<DWORD>(0x005D5CEA) == 0x100000 && At<DWORD>(0x005D5D27) == 0x100000 && At<DWORD>(0x005D5D54) == 0x100000
          && At<DWORD>(0x005D5B0E) == 0x200000 + 0x100000 - 0x85000 + 0x11a000 + 0x100000 && At<DWORD>(0x005D5B6F) == 0x200000 + 0x100000 - 0x85000 + 0x11a000 + 0x100000
          && At<BYTE>(0x00EA2FA9) == 0xE9
          && At<DWORD>(0x005D5BC1) == 0xC20000 && At<DWORD>(0x005D5B24) == 0xC20000, "interface slot operands");
    CHECK(At<DWORD>(0x005D5F61) == 0x60000 && At<DWORD>(0x005D6006) == 0x60000 && At<DWORD>(0x005D5F49) == 0x400 && At<DWORD>(0x005D5FB4) == 0x400, "lut memory operands %X / %X",
          At<DWORD>(0x005D5F61), At<DWORD>(0x005D6006));
    CHECK(need("interface slot", 545941) == 0x100000, "interface slot enough");
    At<DWORD>(0x0489CD54) = 1;
    CHECK(need("interface slot", 2000000) == 0x100000, "interface slot grown after setup");
    At<DWORD>(0x0489CD54) = 0;
    c = need("interface slot", 2000000);
    CHECK(c == 0x21A000 && At<DWORD>(0x005D5D54) == 0x21A000 && At<DWORD>(0x005D5B6F) == 0x200000 + 0x21A000 - 0x85000 + 0x11a000 + 0x100000,
          "interface slot grow: %X", c);
    // weapon close-up pool: 6144 KB gpu / 64 KB cpu from the ini, both operands; 1.6 MB needed: enough; 8 MB -> 8.8 MB
    // rounded to 64 KB; not after the pools were set up
    CHECK(At<DWORD>(0x005D4504) == 0x600000 && At<DWORD>(0x005D4548) == 0x600000 && At<DWORD>(0x005D44BE) == 0x10000
          && At<DWORD>(0x005D450F) == 0x10000, "close-up pool operands");
    CHECK(need("weapon close-up gpu", 1583808) == 0x600000 && need("weapon close-up cpu", 3704) == 0x10000, "close-up enough");
    At<DWORD>(0x0489CD54) = 1;
    CHECK(need("weapon close-up gpu", 0x800000) == 0x600000, "close-up grown after setup");
    At<DWORD>(0x0489CD54) = 0;
    c = need("weapon close-up gpu", 0x800000);
    CHECK(c == 0x8D0000 && At<DWORD>(0x005D4504) == 0x8D0000 && At<DWORD>(0x005D4548) == 0x8D0000, "close-up grow: %X", c);
    // anim table heap 4096 KB (both imm32s); 0.9 MB needed: enough; not once the pool block exists; 5 MB -> 5.5 MB
    CHECK(At<DWORD>(0x005D3C67) == 0x400000 && At<DWORD>(0x005D3CAA) == 0x400000, "anim table heap operands");
    CHECK(need("anim table heap", 917863) == 0x400000, "anim table heap enough");
    At<DWORD>(0x0489D2E0) = 1;
    CHECK(need("anim table heap", 0x500000) == 0x400000, "anim table heap grown after setup");
    At<DWORD>(0x0489D2E0) = 0;
    c = need("anim table heap", 0x500000);
    CHECK(c == 0x580000 && At<DWORD>(0x005D3C67) == 0x580000 && At<DWORD>(0x005D3CAA) == 0x580000, "anim table heap grow: %X", c);
    // xml startup pool 16 MB; 7.7 MB needed: enough; not once the pool exists; 20 MB -> 22 MB
    CHECK(At<DWORD>(0x005CFE48) == 0x1000000, "xml startup pool operand %X", At<DWORD>(0x005CFE48));
    CHECK(need("xml startup pool", 7707383) == 0x1000000, "xml startup pool enough");
    At<DWORD>(0x0489AF90) = 1;
    CHECK(need("xml startup pool", 0x1400000) == 0x1000000, "xml startup pool grown after creation");
    At<DWORD>(0x0489AF90) = 0;
    c = need("xml startup pool", 0x1400000);
    CHECK(c == 0x1600000 && At<DWORD>(0x005CFE48) == 0x1600000, "xml startup pool grow: %X", c);
    // animation sounds 8192: both base operands moved; 1596 needed: enough; not while entries exist; 9000 -> 9900 with
    // the new last entry writable (committed) and the base unchanged
    DWORD snd = At<DWORD>(0x00499BB0);
    CHECK(snd != 0x06226E60 && At<DWORD>(0x00499CD3) == snd && !IsBadWritePtr((void*)(snd + 28 * 8191), 28),
          "anim sounds moved / committed: %08X", snd);
    CHECK(need("animation sounds", 1596) == 8192, "anim sounds enough");
    At<DWORD>(0x06538328) = 5;
    CHECK(need("animation sounds", 9000) == 8192, "anim sounds grown while in use");
    At<DWORD>(0x06538328) = 0;
    c = need("animation sounds", 9000);
    CHECK(c == 9900 && At<DWORD>(0x00499BB0) == snd && !IsBadWritePtr((void*)(snd + 28 * 9899), 28), "anim sounds grow: %u", c);
    // spawn ranks 256 -> 55 needed: enough; 300 -> 330 (clear size follows), not while ranks are loaded
    CHECK(need("spawn ranks", 55) == 256 && At<DWORD>(0x00BE8FDB) == 256 * 0x698, "spawn ranks enough");
    At<DWORD>(0x05EB1998) = 2;
    CHECK(need("spawn ranks", 300) == 256, "spawn ranks grown while loaded");
    At<DWORD>(0x05EB1998) = 0;
    c = need("spawn ranks", 300);
    CHECK(c == 330 && At<DWORD>(0x00BE8FDB) == 330 * 0x698, "spawn ranks grow: %u", c);
    // ai personalities 64 -> 18 needed: enough; 100 -> 116 (min spare 16; cap byte follows), not while loaded
    CHECK(need("ai personalities", 18) == 64 && At<BYTE>(0x00506826) == 64, "personalities enough");
    At<BYTE>(0x047BFAC8) = 2;
    CHECK(need("ai personalities", 100) == 64, "personalities grown while loaded");
    At<BYTE>(0x047BFAC8) = 0;
    c = need("ai personalities", 100);
    CHECK(c == 116 && At<BYTE>(0x00506826) == 116, "personalities grow: %u", c);
    CHECK(need("no such limit", 5) == 0, "unknown limit");
    TestAutoPools(need);
}

// ---- customization slot types 24 -> 32 (slots.cpp): the game's own functions on the new tables ----
static void TestSlots()
{
    Out("-- clothing slots\n");
    // name lookup through the slots-table call redirect: unknown names get 24, 25, ...
    DWORD lookup = CallTarget(0x009FBB36);
    DWORD list = At<DWORD>(0x009FBB32);
    CHECK(lookup && lookup != 0x00DB0A20 && list != 0x0130F790 && At<BYTE>(0x009FBB30) == 32, "name lookup %08X list %08X count %u",
          lookup, list, At<BYTE>(0x009FBB30));
    if (!lookup) return;
    static XNode a = { "Name", nullptr, nullptr, "my new slot" }, b = { "Name", nullptr, nullptr, "body" }, c = { "Name", nullptr, nullptr, "second slot" };
    DWORD la[4] = { list, 32, (DWORD)&a, 1 }, lb[4] = { list, 32, (DWORD)&b, 1 }, lc[4] = { list, 32, (DWORD)&c, 1 };
    DWORD ra = Call(lookup, 0, 4, la), ra2 = Call(lookup, 0, 4, la), rb = Call(lookup, 0, 4, lb), rc = Call(lookup, 0, 4, lc);
    CHECK(ra == 24 && ra2 == 24 && rb == 0 && rc == 25, "registered %d %d %d %d", ra, ra2, rb, rc);
    // a slot with <Obscured_Like>long chain</Obscured_Like> (sibling of its Name node) -> 26
    static XNode like = { "Obscured_Like", nullptr, nullptr, "long chain" };
    static XNode d = { "Name", &like, nullptr, "chain two" };
    DWORD ld[4] = { list, 32, (DWORD)&d, 1 };
    DWORD rd = Call(lookup, 0, 4, ld);
    CHECK(rd == 26, "Obscured_Like slot registered as %d", rd);
    // the game's obscured-list parse through the redirected call: a list naming "long chain" gets 26 too
    DWORD obs = CallTarget(0x009FCF4D);
    CHECK(obs && obs != 0x009FC710, "obscured parse redirect %08X", obs);
    if (obs)
    {
        static XNode s1 = { "Slot", nullptr, nullptr, "bra" }, s2 = { "Slot", nullptr, nullptr, "long chain" };
        static XNode o2 = { "Obscured_slot", nullptr, &s2, nullptr }, o1 = { "Obscured_slot", &o2, &s1, nullptr };
        static XNode lst = { "Obscured_slots", nullptr, &o1, nullptr }, par = { "Mesh_Information", nullptr, &lst, nullptr };
        static BYTE rec[0x54];
        memset(rec, 0, sizeof rec);
        DWORD before = At<DWORD>(0x05A946C0);
        DWORD oa[2] = { (DWORD)rec, 0 };
        DWORD r;
        __asm {
            push 0
            lea eax, rec
            push eax
            lea eax, par
            mov ecx, obs
            call ecx
            add esp, 8
            mov r, eax
        }
        short cnt = *(short*)(rec + 0x3A);
        DWORD* l = *(DWORD**)(rec + 0x44);
        CHECK(At<DWORD>(0x009FC766) != 0x05A92F50 && At<DWORD>(0x009FC755) == 4096 && At<DWORD>(0x009FCF81) == 4095,
              "obscured pool %08X cap %u / %u", At<DWORD>(0x009FC766), At<DWORD>(0x009FC755), At<DWORD>(0x009FCF81));
        CHECK(cnt == 3 && l && l[0] == 10 && l[1] == 9 && l[2] == 26 && At<DWORD>(0x05A946C0) == before + 3
              && (DWORD)l == At<DWORD>(0x009FC766) + 4 * before,
              "obscured list: count %d [%u %u %u], pool %u -> %u", cnt, l ? l[0] : 0, l ? l[1] : 0, l ? l[2] : 0, before, At<DWORD>(0x05A946C0));
        (void)oa; (void)r;
    }
    // the item parser's lookups (FUN_009FC5D0 node, FUN_009FC5F0 name) see them
    CHECK(C1(0x009FC5D0, (DWORD)&c) == 25 && C1(0x009FC5F0, (DWORD)"MY NEW SLOT") == 24 && (int)C1(0x009FC5F0, (DWORD)"nothing") == -1,
          "item-side lookups %d %d", C1(0x009FC5D0, (DWORD)&c), C1(0x009FC5F0, (DWORD)"MY NEW SLOT"));
    // slot record getter FUN_009FC6B0: 0..31, NULL after
    DWORD rec = At<DWORD>(0x009FC6BF);
    CHECK(rec != 0x05A6F7E0 && C1(0x009FC6B0, 0) == rec && C1(0x009FC6B0, 31) == rec + 31 * 0x14 && C1(0x009FC6B0, 32) == 0,
          "slot records %08X: %08X %08X", rec, C1(0x009FC6B0, 31), C1(0x009FC6B0, 32));
    CHECK(At<DWORD>(0x009EF8C3) == rec + 0x10 + 32 * 0x14 && At<DWORD>(0x009EFA62) == rec + 0x10 + 32 * 0x14, "record loop ends");
    // outfit filter FUN_008295D0: vanilla answers kept, new slots excluded
    BYTE want[33] = {0,0,0,0,0,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,0,0,1, 0,0,0,0,0,0,0,0, 0};
    int bad = 0;
    for (DWORD s = 0; s < 33; s++) bad += (C1(0x008295D0, s) & 0xFF) != want[s];
    CHECK(!bad, "outfit filter: %d wrong", bad);
    // dirty flags FUN_009F01E0(cust, on): player 1 = 40 dwords at +0xA0; loop marks slots 0..31
    DWORD pd = At<DWORD>(0x009F0210);
    struct Cust { DWORD list, x[4], player; BYTE b18, b19, b1a, b1b, b1c, b1d; } cust = {};
    cust.player = 1;
    memset((void*)pd, 0, 0x140);
    DWORD args[2] = { (DWORD)&cust, 1 };
    Call(0x009F01E0, 0, 2, args);
    DWORD* d1 = (DWORD*)(pd + 0xA0);
    bad = 0;
    for (DWORD s = 0; s < 40; s++)
    {
        bool zero = s >= 32 || s == 0 || s == 1 || s == 2 || s == 4 || s == 10 || s == 11 || s == 21 || s == 22;
        bad += d1[s] != (zero ? 0u : 1u);
    }
    for (DWORD s = 0; s < 40; s++) bad += ((DWORD*)pd)[s] != 0;
    CHECK(!bad, "dirty flags (%08X): %d wrong", pd, bad);
    // stream state FUN_009EFF90(cust, slot): player stride 0x1E4, counter +0x1E0
    DWORD ps = At<DWORD>(0x009EFFC5);
    memset((void*)ps, 0, 2 * 0x1E4);
    At<DWORD>(ps + 0x1E4 + 31 * 12) = 2;
    At<DWORD>(ps + 0x1E4 + 0x1E0) = 3;
    DWORD q1[2] = { (DWORD)&cust, 31 }, q2[2] = { (DWORD)&cust, (DWORD)-1 };
    BYTE r1 = (BYTE)Call(0x009EFF90, 0, 2, q1), r2 = (BYTE)Call(0x009EFF90, 0, 2, q2);
    cust.player = 0;
    BYTE r3 = (BYTE)Call(0x009EFF90, 0, 2, q1), r4 = (BYTE)Call(0x009EFF90, 0, 2, q2);
    CHECK(ps != 0x05A45360 && r1 == 1 && r2 == 1 && r3 == 0 && r4 == 0, "stream state %08X: %u %u %u %u", ps, r1, r2, r3, r4);
    // worn list: 32 entries for player 1, find (FUN_00820600) and remove (FUN_008204F0)
    DWORD w = At<DWORD>(0x00820619);
    static BYTE items[32][0x40];
    for (DWORD i = 0; i < 32; i++)
    {
        *(DWORD*)(items[i] + 0x2C) = i;
        BYTE* e = (BYTE*)(w + (40 + i) * 0x4C);
        *(DWORD*)e = 0x1000 + i;
        *(DWORD*)(e + 0x14) = (DWORD)items[i];
    }
    At<DWORD>(0x056D7E98 + 4) = 32;
    cust.player = 1;
    BYTE out[0x4C] = {};
    DWORD f[3] = { (DWORD)out, (DWORD)&cust, 31 };
    BYTE found = (BYTE)Call(0x00820600, 0, 3, f);
    CHECK(w != 0x056D7EA0 && found == 1 && *(DWORD*)out == 0x101F, "worn find %08X: %u %X", w, found, *(DWORD*)out);
    DWORD rm[3] = { (DWORD)&cust, 5, 1 };
    Call(0x008204F0, 0, 3, rm);
    CHECK(At<DWORD>(0x056D7E98 + 4) == 31 && *(DWORD*)(w + (40 + 5) * 0x4C) == 0x1006 && *(DWORD*)(w + (40 + 30) * 0x4C) == 0x101F,
          "worn remove: count %u, [5] %X, [30] %X", At<DWORD>(0x056D7E98 + 4), *(DWORD*)(w + (40 + 5) * 0x4C), *(DWORD*)(w + (40 + 30) * 0x4C));
    At<DWORD>(0x056D7E98 + 4) = 0;
    // store preview table, bitsets, pools, FUN_008246B0's frame: operands
    DWORD pv = At<DWORD>(0x0082A1EA);
    CHECK(pv != 0x05706B50 && At<DWORD>(0x0082A56E) == pv + 32 * 0x4C + 0x10 && At<DWORD>(0x0082D27F) == pv + 32 * 0x4C
          && At<DWORD>(0x0082E483) == pv + 5 * 0x4C, "preview table %08X", pv);
    CHECK(At<DWORD>(0x008211A8) == 4 && At<DWORD>(0x008211CE) != 0x056DD664 && At<DWORD>(0x0082D314) == 4 && At<BYTE>(0x0082D31D) == 0x89,
          "slot bitsets");
    CHECK(At<DWORD>(0x008246B2) == 0x74C && At<DWORD>(0x008248AC) == 0x74C && At<DWORD>(0x008246E2) == 31, "FUN_008246B0 frame");
    CHECK(At<DWORD>(0x009F091D) == 72 * 0x84 && CallTarget(0x009EC9FF) != 0x009F0860 && CallTarget(0x009F443C) != 0x00EA67D0
          && At<DWORD>(0x009F0AF2) != 0x05A48CA0, "pools");
    CHECK(At<DWORD>(0x005D389D) == 1536 * 1024 && At<DWORD>(0x005D38B5) == 16384 * 1024 && At<DWORD>(0x005D4F29) == 1536 * 1024
          && At<DWORD>(0x005D4F38) == 16384 * 1024 && At<DWORD>(0x005D4F49) == 16384 * 1024 && At<DWORD>(0x005D4F51) == 1536 * 1024
          && At<DWORD>(0x005D5054) == 1536 * 1024 && At<DWORD>(0x005D50A7) == 16384 * 1024, "cust slots / coop_player pools %X / %X",
          At<DWORD>(0x005D389D), At<DWORD>(0x005D38B5));
    DWORD aw = CallTarget(0x009F1E01);
    CHECK(aw && aw != 0x008246B0 && CallTarget(0x00B96515) == aw && CallTarget(0x00B9A3B2) == aw, "worn list clamp redirects %08X", aw);
}

// ---- where sounds start in their bank ------------------------------------------------------
// The game's own writers (boot banks FUN_0048BF80, slot banks FUN_00489F40) fill a table, its reader FUN_00492CE0 turns the
// records back into file positions. Replaced for the test: the two functions the reader hands the positions to, and its lock.
static DWORD g_LeadArgs[4], g_AudioArgs[3];         // media, bytes, offset, edi / position, size, buffer
static int g_LeadCalls, g_AudioCalls;
static void __declspec(naked) LeadStub()            // FUN_00492C40(media, bytes, offset), edi = device
{
    __asm
    {
        mov eax, [esp + 4]
        mov g_LeadArgs, eax
        mov eax, [esp + 8]
        mov g_LeadArgs + 4, eax
        mov eax, [esp + 12]
        mov g_LeadArgs + 8, eax
        mov g_LeadArgs + 12, edi
        inc g_LeadCalls
        mov eax, 0xCCCCCCCC
        mov ecx, eax
        mov edx, eax
        ret 12
    }
}
static void __declspec(naked) AudioStub()           // FUN_00498F50(position, size, buffer): "it was in the cache"
{
    __asm
    {
        mov eax, [esp + 4]
        mov g_AudioArgs, eax
        mov eax, [esp + 8]
        mov g_AudioArgs + 4, eax
        mov eax, [esp + 12]
        mov g_AudioArgs + 8, eax
        inc g_AudioCalls
        mov al, 1
        ret 12
    }
}
static void __declspec(naked) NothingStub() { __asm ret }

static void CallTo(DWORD at, const void* to)
{
    DWORD old;
    VirtualProtect((void*)at, 5, PAGE_EXECUTE_READWRITE, &old);
    CHECK(At<BYTE>(at) == 0xE8, "no call at %08X", at);
    At<int>(at + 1) = (int)((DWORD)to - (at + 5));
}

#pragma pack(push, 1)
struct MediaMap { DWORD vtable; WORD n, pad; DWORD* keys; WORD* next; WORD* buckets; DWORD (*records)[3]; WORD freeHead; BYTE ready, pad2; };
#pragma pack(pop)

static void InitMediaMap(MediaMap* m, WORD n)
{
    memset(m, 0, sizeof *m);
    m->vtable = 0x012A406C;
    m->n = n;
    m->keys = (DWORD*)calloc(n, 4);
    m->next = (WORD*)calloc(n, 2);
    m->buckets = (WORD*)malloc(n * 2);
    m->records = (DWORD(*)[3])calloc(n, 12);
    memset(m->buckets, 0xFF, n * 2);
    for (WORD i = 0; i < n; i++) m->next[i] = i + 1 < n ? i + 1 : 0xFFFF;
    m->ready = 1;
}

static bool AddBootSound(const DWORD* entry, DWORD bank, DWORD table)
{
    DWORD r;
    __asm {
        push table
        push bank
        mov eax, entry
        mov edx, 0x0048BF80
        call edx
        add esp, 8
        mov r, eax
    }
    return (BYTE)r != 0;
}

static void AddSlotSounds(void* slot, const void* head)
{
    __asm {
        push edi
        push esi
        push ebx
        push head
        mov edi, slot
        mov eax, 0x00489F40
        call eax
        pop ebx
        pop esi
        pop edi
    }
}

static void CheckSound(const char* what, DWORD* record, const DWORD* e, DWORD bank, bool boot)
{
    static BYTE device[0x9000];
    struct { DWORD* record; BYTE a[0x44]; DWORD size, b[2], bankObj; BYTE cached, c[3]; } media = {};
    static_assert(offsetof(decltype(media), size) == 0x48 && offsetof(decltype(media), bankObj) == 0x54, "media layout");
    BYTE bankObj[0x5C] = {};
    *(DWORD*)(bankObj + 0x40) = bank;
    media.record = record;
    media.size = 0x7FFFFFFF;
    media.bankObj = (DWORD)bankObj;
    CHECK(record[0] == bank && record[1] == e[3] && ((BYTE*)record)[0xB] == (boot ? 1 : 0), "%s: record %08X %08X %08X", what, record[0], record[1], record[2]);
    const DWORD positions[] = {0, 0x6800};
    for (DWORD pos : positions)
    {
        DWORD xfer[6] = {pos, 0, 0, 0x6800, 0x12345678, 0}, heur[2] = {0, 50};
        DWORD args[4] = {(DWORD)device, (DWORD)&media, (DWORD)xfer, (DWORD)heur};
        g_LeadCalls = g_AudioCalls = 0;
        DWORD r = Call(0x00492CE0, 0, 4, args);
        bool lead = pos == 0 && e[2] != 0;
        DWORD size = pos == 0 && e[3] < 0x6800 ? e[3] : 0x6800, at = e[1] + e[2] + pos;
        if (at > media.size) { CHECK((BYTE)r == 0 && !g_AudioCalls, "%s: read past the end", what); continue; }
        if (at + size > media.size) size = media.size - at;
        CHECK((BYTE)r == 1 && g_AudioCalls == 1 && g_AudioArgs[0] == at && g_AudioArgs[1] == size && g_AudioArgs[2] == 0x12345678,
              "%s: offset %08X lead %X pos %X read at %08X, %X bytes", what, e[1], e[2], pos, g_AudioArgs[0], g_AudioArgs[1]);
        CHECK(g_LeadCalls == (lead ? 1 : 0), "%s: lead calls %d", what, g_LeadCalls);
        if (lead)
            CHECK(g_LeadArgs[0] == (DWORD)&media && g_LeadArgs[1] == e[2] && g_LeadArgs[2] == e[1] && g_LeadArgs[3] == (DWORD)device,
                  "%s: offset %08X lead %X -> lead %X at %08X", what, e[1], e[2], g_LeadArgs[1], g_LeadArgs[2]);
    }
}

// player voices: the game's own set-up of all voice slots, then its reading of a line map with 4096 lines
static DWORD FindLine(DWORD map, DWORD line, DWORD persona)      // FUN_004921E0: map in eax
{
    DWORD r;
    __asm {
        push ebx
        push esi
        push edi
        mov eax, map
        mov ecx, line
        mov edx, persona
        mov ebx, esp
        push edx
        push ecx
        mov ecx, 0x004921E0
        call ecx
        mov esp, ebx
        pop edi
        pop esi
        pop ebx
        mov r, eax
    }
    return r;
}
static int __cdecl OwnSprintf(char* to, const char* fmt, ...)      // the game's needs its C runtime started
{
    va_list a; va_start(a, fmt); const int n = vsprintf(to, fmt, a); va_end(a);
    return n;
}
// the block all scripts share: set up as FUN_005D3440 does it, then filled through the heap's own realloc
static void TestScriptMemory()
{
    Out("-- script memory\n");
    const DWORD POOL = 0x0489D620, size = At<DWORD>(0x005D3C07);
    CHECK(size == 0x1000000 && At<DWORD>(0x005D3C47) == size && At<DWORD>(0x005D3DC1) == size && At<DWORD>(0x005D3DC9) == size,
          "script memory operands %X %X %X %X", size, At<DWORD>(0x005D3C47), At<DWORD>(0x005D3DC1), At<DWORD>(0x005D3DC9));
    if (At<DWORD>(0x06187964)) { CHECK(false, "script memory already set up"); return; }
    void* block = VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    CHECK(block, "no memory for the test");
    if (!block) return;
    Call(0x00DB1380, POOL, 0, nullptr);
    At<DWORD>(POOL) = 0x01120ACC;
    At<DWORD>(POOL + 0x38) = (DWORD)block;
    At<DWORD>(POOL + 0x3C) = At<DWORD>(0x005D3C47);
    const DWORD take[4] = {At<DWORD>(0x005D3DC9), 0, 0, 0};
    const DWORD base = Call(0x00DB1640, POOL, 4, take);
    CHECK(base == (DWORD)block, "the pool gave %X instead of %p", base, block);
    if (base != (DWORD)block) return;
    typedef void (__cdecl* SetFn)(DWORD, DWORD);
    ((SetFn)0x00E7C7E0)(base, At<DWORD>(0x005D3DC1));
    InitializeCriticalSection((CRITICAL_SECTION*)0x06187978);          // the heap's lock (its static initialiser hasn't run)
    typedef BYTE* (__cdecl* ReallocFn)(void*, DWORD);
    ReallocFn heap = (ReallocFn)0x00E7C4F0;
    BYTE* got[20] = {};
    int n = 0;
    while (n < 15 && (got[n] = heap(nullptr, 0x100000 - 0x100)) != nullptr) { memset(got[n], n + 1, 0x100000 - 0x100); n++; }
    // not until it is full: the failure path needs the CRT's errno, which isn't set up here
    CHECK(n == 15, "%d of 15 blocks of 1 MB fit (8 MB: 7)", n);
    bool ok = true;
    for (int i = 0; i < n; i++)
        ok = ok && got[i] >= (BYTE*)base && got[i] + 0x100000 - 0x100 <= (BYTE*)base + size && got[i][0] == i + 1 && got[i][0x100000 - 0x101] == i + 1;
    CHECK(ok, "blocks overlap or lie outside");
    CHECK(At<DWORD>(0x0618796C) <= base + size, "end of the used part %X past %X", At<DWORD>(0x0618796C), base + size);
    typedef DWORD (__cdecl* AskFn)();
    CHECK(((AskFn)0x00E7C800)() == size, "the size the garbage collector asks for");
    Out("script memory: %d MB in blocks of 1 MB\n", n);
}

static void TestVoices()
{
    Out("-- player voices\n");
    const DWORD POOL = 0x0491E528, VOICE = 0x0490C718;
    const DWORD arrays[2][5] = {{0x0490BA48, 0x50, 0x29, 0x0043B270, 0x0043B000}, {VOICE, 0xE8, 5, 0x00496010, 0x007095F0}};
    for (auto& a : arrays) Call(0x00EA8578, 0, 5, a);           // their static initialisers
    Call(0x00DB1380, POOL, 0, nullptr);
    At<DWORD>(POOL) = 0x01120ACC;
    const DWORD init[5] = {0x0489CA20, At<DWORD>(0x0070A79A), 0x01142F38, 1, 0};
    Call(0x0070A7AD + At<DWORD>(0x0070A7A9), POOL, 5, init);    // what the set-up calls
    const DWORD size = At<DWORD>(POOL + 0x3C), before = At<DWORD>(POOL + 0x44);
    CHECK(size > 0xFDC00 && At<DWORD>(POOL + 0x38) && before == 0, "voice pool %X, %X used", size, before);
    CHECK(At<DWORD>(POOL + 0x40) == 1, "voice pool alignment %u", At<DWORD>(POOL + 0x40));
    for (DWORD a = 0x06539074; a <= 0x0653907C; a += 4) if (!At<DWORD>(a)) At<DWORD>(a) = 1;     // "file functions are set"
    BYTE keep[5];
    SetJmp(0x00EA896A, (void*)OwnSprintf, keep);
    Call(0x0070A5D0, POOL, 0, nullptr);
    memcpy((void*)0x00EA896A, keep, 5);
    for (int i = 0; i < 5; i++) CHECK(At<BYTE>(VOICE + i * 0xE8 + 0xE0) == 1, "voice kind %d not ready", i);
    // the other users of the pool keep what they had: the raise takes no more than was added
    const DWORD added = 2146 * (0x10 + 0x14 * 2) + 2746 * 0x10 * 2;
    CHECK(size - 0xFDC00 >= added, "pool %X, %X added needed", size, added);
    Out("voice pool: slots use %u of %u bytes\n", At<DWORD>(POOL + 0x44), size);
    CHECK(At<DWORD>(VOICE + 0xA4) == 4096 && At<DWORD>(VOICE + 8) == 2 && At<DWORD>(VOICE + 0xDC) == 2, "%u recordings, %u slots",
          At<DWORD>(VOICE + 0xA4), At<DWORD>(VOICE + 8));

    DWORD* file = (DWORD*)At<DWORD>(0x06538300);
    const DWORD bytes = 12 + 4096 * 0x20, room = At<DWORD>(0x00553AA5);
    CHECK(file && room > bytes, "line map buffer %X", room);
    if (!file || room <= bytes || !At<BYTE>(VOICE + 0xE0)) return;
    MEMORY_BASIC_INFORMATION mi;
    CHECK(VirtualQuery(file, &mi, sizeof mi) && mi.RegionSize >= room, "line map buffer smaller than its size");
    for (int slot = 0; slot < 2; slot++)
    {
        DWORD* f = file;
        *f++ = 0x564C4D44; *f++ = 1; *f++ = 4096;
        for (DWORD i = 0; i < 4096; i++)
        {
            const DWORD line[8] = {0x1234, 0x9E3779B1 * (i + 1), 1, 1, 0x50000000 + i + slot, i & 0x7F, 3, 0};
            memcpy(f, line, sizeof line);
            f += 8;
        }
        const DWORD rec = At<DWORD>(VOICE + 0xD8) + slot * 0x20, map = At<DWORD>(rec);
        CHECK(At<WORD>(map + 4) == 4096, "room for %u lines", At<WORD>(map + 4));
        C1(0x00495D30, rec);
        int wrong = 0;
        for (DWORD i = 0; i < 4096; i++)
        {
            DWORD at = FindLine(map, 0x9E3779B1 * (i + 1), 0x1234);
            wrong += !at || At<DWORD>(At<DWORD>(at) + 1) != 0x50000000 + i + slot;
        }
        CHECK(!wrong, "slot %d: %d of 4096 lines missing or wrong", slot, wrong);
        CHECK(At<DWORD>(rec + 0x14) == 0x67, "slot %d not loaded", slot);
    }
}

static void TestMediaSectors()
{
    Out("-- media bank size\n");
    HMODULE adj = GetModuleHandleA("LimitAdjuster.asi");
    auto need = adj ? (DWORD (__cdecl*)(const char*, DWORD))GetProcAddress(adj, "SrttLimits_Need") : nullptr;
    DWORD sectors = need ? need("media bank sectors", 0) : 0;
    CHECK(sectors == 0x100000 && need("media bank sectors", 2000000) == 0x100000, "media bank sectors %X", sectors);
    CallTo(0x00492D60, (const void*)LeadStub);
    CallTo(0x00492E07, (const void*)AudioStub);
    CallTo(0x00492DF2, (const void*)NothingStub);
    CallTo(0x00492E2D, (const void*)NothingStub);

    static DWORD entries[6000][4];
    DWORD n = 0;
    const DWORD edges[] = {0, 1, 2, 0x7FFF, 0x8000, 0xFFFE, 0xFFFF, 0x10000, 0x10001, 0x1FFFF, 0x20000, 0x7FFFF, 0x80000, 0xF0000, 0xFFFF0, 0xFFFFF};
    for (DWORD s : edges)
        for (DWORD lead = 0; lead <= 15; lead++, n++)
        {
            DWORD e[4] = {0x1000 + n * 7919, s << 11, lead << 11, 100 + n * 977};
            memcpy(entries[n], e, 16);
        }
    for (DWORD x = 12345; n < 6000; n++)
    {
        auto rnd = [&]() { x = x * 1103515245 + 12345; return x >> 8; };
        DWORD e[4] = {0x1000 + n * 7919, (rnd() & 0xFFFFF) << 11, (rnd() % 9) << 11, rnd() & 0xFFFFF};
        memcpy(entries[n], e, 16);
    }

    const DWORD BANK = 0x7E57BA4C;
    MediaMap* boot = (MediaMap*)0x0475B6A0;
    BYTE saved[sizeof(MediaMap)];
    memcpy(saved, boot, sizeof saved);
    InitMediaMap(boot, 6000);
    for (DWORD i = 0; i < n; i++)
    {
        if (!AddBootSound(entries[i], BANK, 1)) { CHECK(false, "boot sound %u not added", i); break; }
        CheckSound("boot bank", boot->records[i], entries[i], BANK, true);
    }
    memcpy(boot, saved, sizeof saved);

    MediaMap slotMap;
    InitMediaMap(&slotMap, 6000);
    struct { DWORD a[3], bank, b[2]; WORD count, c; DWORD d[2], map, e[8]; } slot = {};
    static_assert(offsetof(decltype(slot), bank) == 0xC && offsetof(decltype(slot), count) == 0x18 && offsetof(decltype(slot), map) == 0x24, "slot layout");
    slot.bank = BANK;
    slot.count = (WORD)n;
    slot.map = (DWORD)&slotMap;
    static BYTE head[0x1C + sizeof entries];
    memcpy(head + 0x1C, entries, sizeof entries);
    AddSlotSounds(&slot, head);
    CHECK(slotMap.keys[n - 1] == entries[n - 1][0], "slot sounds not added");
    for (DWORD i = 0; i < n; i++) CheckSound("slot bank", slotMap.records[i], entries[i], BANK, false);
    Out("%u sounds, both writers, up to 2 GB\n", n);
}

// ---- main ---------------------------------------------------------------------------------
static bool LoadModules()
{
    char list[MAX_PATH];
    snprintf(list, MAX_PATH, "%s\\modules.txt", g_Run);
    FILE* f = fopen(list, "r");
    if (!f) { Out("no modules.txt\n"); return false; }
    char line[MAX_PATH];
    while (fgets(line, sizeof line, f))
    {
        line[strcspn(line, "\r\n")] = 0;
        if (!line[0]) continue;
        char path[MAX_PATH];
        snprintf(path, MAX_PATH, "%s\\%s", g_Run, line);
        HMODULE h = LoadLibraryA(path);
        Out("load %s: %s\n", line, h ? "ok" : "FAILED");
        if (!h) { fclose(f); return false; }
    }
    fclose(f);
    return true;
}

static DWORD WINAPI TestThread(LPVOID)
{
    char modePath[MAX_PATH], mode[32] = "";
    snprintf(modePath, MAX_PATH, "%s\\mode.txt", g_Run);
    if (FILE* f = fopen(modePath, "r")) { fgets(mode, sizeof mode, f); fclose(f); }
    mode[strcspn(mode, "\r\n ")] = 0;
    // values static initialisers set before the game runs (they never run here)
    At<DWORD>(0x05ED21E4) = INVALID;
    At<DWORD>(0x05ED21E0) = INVALID;
    int r = 1;
    __try
    {
        if (LoadModules())
        {
            if (!strcmp(mode, "dump"))
            {
                char img[MAX_PATH];
                snprintf(img, MAX_PATH, "%s\\image.bin", g_Run);
                FILE* f = fopen(img, "wb");
                fwrite((void*)0x00401000, 1, 0x01020000 - 0x00401000, f);
                fclose(f);
                Out("image written\n");
                r = 0;
            }
            else if (!strcmp(mode, "default"))          // empty ini
            {
                TestDecals(1536);
                TestExplosionLimit(64);
                Out(g_Fail ? "SELFTEST DEFAULT FAILED (%d)\n" : "SELFTEST DEFAULT ALL OK\n", g_Fail);
                r = g_Fail ? 1 : 0;
            }
            else if (!strcmp(mode, "off"))              // [Auto] Enabled=0: a need changes nothing
            {
                TestExplosionLimit(64);
                TestDecals(256);
                TestVanillaSettings();
                HMODULE m = GetModuleHandleA("LimitAdjuster.asi");
                auto need = m ? (NeedFn)GetProcAddress(m, "SrttLimits_Need") : nullptr;
                if (need) need("containers pool", 3000000);
                CHECK(need && At<DWORD>(0x005D34EC) == 0x200000, "grown with [Auto] off");
                if (need) need("items_3d", 600);
                CHECK(At<BYTE>(0x00896D5A) == 9 && At<BYTE>(0x00896EFD) == 9, "co-op index widened with [Auto] off");
                if (need) { need("text memory", 3000000); need("DLC text memory", 3000000); }
                CHECK(CallTarget(0x0084940D) == 0x00848E20 && CallTarget(0x00BC3DA7) == 0x00DB1640, "text memory grown with [Auto] off");
                Out(g_Fail ? "SELFTEST OFF FAILED (%d)\n" : "SELFTEST OFF ALL OK\n", g_Fail);
                r = g_Fail ? 1 : 0;
            }
            else if (!strcmp(mode, "ext"))
            {
                TestExplosionLimit(4096);               // 9000 in the ini -> the ceiling
                TestDecals(4096);
                TestAnimExt();
                Out(g_Fail ? "SELFTEST EXT FAILED (%d)\n" : "SELFTEST EXT ALL OK\n", g_Fail);
                r = g_Fail ? 1 : 0;
            }
            else
            {
                TestExplosionLimit(1024);               // raised in the ini
                TestAuto();
                TestUiPools();
                TestTexts((NeedFn)GetProcAddress(GetModuleHandleA("LimitAdjuster.asi"), "SrttLimits_Need"));
                TestGarage();
                TestUnlocks();
                TestSoundBanks();
                TestVehicles();
                TestItems();
                TestRadio();
                TestCustomization();
                TestAddedContent();
                TestStores();
                TestCoop();
                TestSlots();
                TestCharacters();
                TestGangStyles();
                TestDefinitionPools();
                TestDocumentNames();
                TestHomieSave();
                TestLevelRewards();
                TestCheats();
                TestAnimGroups();
                TestAnimProps();
                TestRanks();
                TestPersonalities();
                TestBehaviors();
                TestDamageTypes();
                TestTriggers();
                TestEffects();
                TestContainers();
                TestMediaSectors();
                TestVoices();
                TestScriptMemory();
                TestClothingStores();           // last: makes the game's own parser crash, which the crash log counts
                TestRealStores();
                Out(g_Fail ? "SELFTEST FAILED (%d)\n" : "SELFTEST ALL OK\n", g_Fail);
                r = g_Fail ? 1 : 0;
            }
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { Out("EXCEPTION 0x%08X\n", GetExceptionCode()); }
    fclose(g_Out);
    ExitProcess(r);
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID)
{
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    GetModuleFileNameA(nullptr, g_Run, MAX_PATH);       // the exe copy's folder = run folder
    *strrchr(g_Run, '\\') = 0;
    char log[MAX_PATH];
    snprintf(log, MAX_PATH, "%s\\selftest.log", g_Run);
    g_Out = fopen(log, "w");
    if (!g_Out) return FALSE;
    CreateThread(nullptr, 0, TestThread, nullptr, 0, nullptr);
    return TRUE;
}
