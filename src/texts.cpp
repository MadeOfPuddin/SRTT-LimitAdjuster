// texts.cpp -- memory of the localized texts (.le_strings), [Auto] "text memory" / "DLC text memory" (2026-12-23)
//
// FUN_00848C00(name, pool) loads one string table and uses it in place. It asks the pool for the whole file; when the
// pool is full (or the read fails) the table is left out without a message and its texts show as their keys. Two pools
// (stack allocators, vtable 0x01120ACC: +0x38 buffer, +0x3C size, +0x40 alignment, +0x44 used):
//   0x05835158  the nine tables listed at 0x01305AA8, platform_PC, patch0, then the character list of the fonts
//               (charlist_<LANG>.dat, 4 bytes per character, FUN_00849470). Static buffer 0x05725140 of 0x110000 bytes,
//               16-aligned, set up by the static initialiser 0x00FFE240. Unmodded: 689,000 (US) to 790,000 (DE) used.
//   0x05D42978  "dlc localization", the tables of the DLCs (FUN_00849100). 0xC800 bytes out of the DLC pool 0x0489CB10,
//               no alignment, set up by FUN_00BC3C50. Unmodded: 43,554 (CZ) to 49,486 (DE) used, so nearly full.
// Nothing else is in either of them. FUN_00849000 tells by both pools' buffer and size whether a text belongs to a
// table; it reads the pool objects, so other buffers work without a patch there.
//
// Only patched when more room is needed: the call of the one language load (0x0084940D) goes through HookLoadTexts,
// which gives the still empty pool its new buffer; the DLC pool's allocation (0x00BC3DA7) returns the new buffer and its
// size (imm32 0x00BC3DE3) is changed. The old memory stays unused. All sites CEG-clear (ceg_audit\windows.txt).

#include "common.h"

static const DWORD TEXT_POOL = 0x05835158, TEXT_BUF_OLD = 0x05725140, TEXT_OLD = 0x110000;
static const DWORD TEXT_CALL = 0x0084940D, FN_LOAD_TEXTS = 0x00848E20;
static const DWORD DLC_POOL = 0x05D42978, DLC_OLD = 0xC800;
static const DWORD DLC_CALL = 0x00BC3DA7, FN_POOL_ALLOC = 0x00DB1640, DLC_SIZE = 0x00BC3DE3;
static const DWORD TEXT_MAX = 0x4000000;

static BYTE* g_Text;
static BYTE* g_Dlc;
static DWORD g_TextSize = TEXT_OLD, g_DlcSize = DLC_OLD;

static int __cdecl HookLoadTexts(const char* language)
{
    if (Read32(TEXT_POOL + 0x38) == TEXT_BUF_OLD && Read32(TEXT_POOL + 0x44) == 0)
    {
        *(DWORD*)(TEXT_POOL + 0x38) = (DWORD)g_Text;
        *(DWORD*)(TEXT_POOL + 0x3C) = g_TextSize;
    }
    return ((int(__cdecl*)(const char*))FN_LOAD_TEXTS)(language);
}

// replaces a thiscall (ecx = the DLC pool)
static void* __fastcall HookDlcAlloc(void*, void*, DWORD, DWORD, DWORD, DWORD) { return g_Dlc; }

static void CallTo(DWORD at, const void* to)
{
    int rel = (int)((DWORD)to - (at + 5));
    WriteCode(at + 1, &rel, 4);
}

// a bigger buffer instead of `buf`; false = no memory, nothing changed
static bool Bigger(BYTE*& buf, DWORD& size, DWORD want)
{
    want = ((want > TEXT_MAX ? TEXT_MAX : want) + 0xFFF) & ~0xFFFu;
    BYTE* b = (BYTE*)VirtualAlloc(nullptr, want, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!b) return false;
    if (buf) VirtualFree(buf, 0, MEM_RELEASE);
    buf = b;
    size = want;
    return true;
}

static DWORD TextCap() { return g_TextSize; }
static DWORD TextGrow(DWORD want)
{
    if (want <= g_TextSize) return g_TextSize;
    DWORD now = Read32(TEXT_POOL + 0x38);               // 0 until its initialiser has run
    if (Read32(TEXT_POOL + 0x44) || (now && now != TEXT_BUF_OLD)) return g_TextSize;
    if (Bigger(g_Text, g_TextSize, want)) CallTo(TEXT_CALL, (void*)HookLoadTexts);
    return g_TextSize;
}

static DWORD DlcCap() { return g_DlcSize; }
static DWORD DlcGrow(DWORD want)
{
    if (want <= g_DlcSize || Read32(DLC_POOL + 0x38)) return g_DlcSize;
    if (Bigger(g_Dlc, g_DlcSize, want))
    {
        CallTo(DLC_CALL, (void*)HookDlcAlloc);
        Write32(DLC_SIZE, g_DlcSize);
    }
    return g_DlcSize;
}

template <DWORD POOL> static bool TextUsage(DWORD& used, DWORD& cap)
{
    used = Read32(POOL + 0x44);
    cap = Read32(POOL + 0x3C);
    return used != 0;
}

void InstallTexts()
{
    AddUsage("text memory", TextUsage<TEXT_POOL>, true, WARN_FULL);
    AddUsage("DLC text memory", TextUsage<DLC_POOL>, true, WARN_FULL);
    if (CallTarget(TEXT_CALL) == FN_LOAD_TEXTS) AddAuto("text memory", TextGrow, TextCap, TEXT_MAX);
    else Log("  text memory: unexpected code at 0x%08X -- left at %u KB", TEXT_CALL, TEXT_OLD / 1024);
    if (CallTarget(DLC_CALL) == FN_POOL_ALLOC && Read32(DLC_SIZE) == DLC_OLD) AddAuto("DLC text memory", DlcGrow, DlcCap, TEXT_MAX);
    else Log("  DLC text memory: unexpected code at 0x%08X / 0x%08X -- left at %u KB", DLC_CALL, DLC_SIZE, DLC_OLD / 1024);
}
