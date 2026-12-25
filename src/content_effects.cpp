// content_effects.cpp -- added effects (2026-10-14; mods append to the
// base effects.xtbl / vfx.xtbl and the loader loads them after the DLC effects, like added cars and
// weapons -- instead of appending rows to dlc3_effects.xtbl)
//
// Saints Row: The Third (SaintsRowTheThird_DX11.exe, no-ASLR retail build).
//
// Facts (2026-10-14):
// - effects.xtbl -> effect info array 0x04844148 (stride 0x98, 0x2A3 = 675 slots), filled by
//   FUN_005C3650(file, framework filter, start slot): the slot counter starts at the given slot and
//   goes up by one per KEPT entry (visual or sound resolved; a dropped entry's slot is reused), the
//   loop stops at slot 0x2A3. Base: FUN_005CD370 -> FUN_005C3650("effects.xtbl", "main" @0x0112088C, 0):
//   606 vanilla entries -> slots 0..605. DLC ("effect" framework handler table 0x01190620: load
//   FUN_005C3CA0 @+4, unload FUN_005C3EC0 @+8) loads dlcN_effects.xtbl from its first entry's
//   Info_Slot_Index: dlc1 606 (21), dlc2 627 (25), dlc3 652 (14) -> 606..665 used, 666..674 free.
//   An entry appended to the base table lands on slot 606+ and the DLC load overwrites it.
// - vfx.xtbl -> vfx records 0x0485D210 (stride 0xB8, capacity 600, count 0x0484413C) are appended
//   in load order (no fixed slots), so base-appended vfx rows simply come before the DLC ones.
// - The vanilla unload clears effect slots 606..674 (flag +0x89 bit 2) and the vfx records from 600
//   down to 530 that are below the count (container +0x94 released by FUN_00DB7A00) -- both would
//   remove added entries.
//
// What this group does (all sites checked first, nothing patched if one differs):
// - 0x005C36CD: the parser's Framework-filter _stricmp (push eax = framework, push ebp = filter). In
//   the base pass (filter = the literal "main") a slot counter in 606..665 (the DLC slots) is moved
//   to the first slot after the DLC tables (666 vanilla; later when mods append rows to the DLC
//   tables, see SrttLimits_EffectSlots): ESI (the slot about to be used, checked against 0x2A3 right after) and the loop's slot
//   counter ([esp + 0x20] at the hook) both. Vanilla and DLC slots are unchanged.
// - [0x01190624] load: remembers the vfx count before the first DLC load (= base records, vanilla
//   529 + mods), then the original, then logs the added effects.
// - [0x01190628] unload: the vanilla clear restricted to the DLC ranges: effect slots 606..665 and
//   vfx records from the count down to the base count.
// Limits: 9 added effects (666..674) until the info array is enlarged (LimitAdjuster);
// vfx records: 600 (592 vanilla incl. DLC).

#include "content.h"
#include <cstdio>
#include <cstring>

#define GAME(T, a) ((T)(a))

static const DWORD FN_STRICMP      = 0x00EAE598;
static const DWORD FN_FX_LOAD      = 0x005C3CA0;
static const DWORD FN_FX_UNLOAD    = 0x005C3EC0;
static const DWORD FN_CONTAINER_RELEASE = 0x00DB7A00;   // cdecl(container)
static const DWORD FN_FX_SOUND_FIND = 0x005C34F0;        // thiscall(map 0x012ECBA8, out*, key*, out2*) -> found
static const DWORD CALL_FX_FILTER  = 0x005C36CD;
static const DWORD SLOT_FX_LOAD    = 0x01190624;
static const DWORD SLOT_FX_UNLOAD  = 0x01190628;
static const DWORD STR_MAIN        = 0x0112088C;        // "main"

// Live table addresses / caps: LimitAdjuster [Effects] (loaded first) moves the effect info array
// and the vfx records and raises their caps, rewriting the operands below -- so they are read from the
// game's code, never hard-coded (vanilla values in the comments).
static const int   FX_STRIDE = 0x98, VFX_STRIDE = 0xB8, FX_DLC_FIRST = 606;
static DWORD FxInfo()      { return *(DWORD*)0x005C3704; }   // FUN_005C3650 add esi, 0x04844148
static bool  InGame()      { return !IsBadReadPtr((void*)0x005C36EA, 6) && *(BYTE*)0x005C36EA == 0x81 && *(BYTE*)0x005C36EB == 0xFE; }
static int   FxCap()       { return InGame() ? (int)*(DWORD*)0x005C36EC : 675; }   // cmp esi, 0x2A3 (675); offline dry run: 675
static DWORD FxCountAddr() { return *(DWORD*)0x005C3F6B; }   // unload dec [0x04844138]
static int   VfxCap()      { return (int)*(DWORD*)0x005C3EC7; }   // unload mov edi, 600
static DWORD VfxRecBase()  { return *(DWORD*)0x005C3ECC - 0x94 - (DWORD)VfxCap() * VFX_STRIDE; }   // mov esi, rec[cap]+0x94 (0x0485D210)
static int   VfxLow()      { return (int)((*(DWORD*)0x005C3F0B - 0x94 - VfxRecBase()) / VFX_STRIDE); }  // cmp esi, rec[530]+0x94
static DWORD VfxCountAddr(){ return *(DWORD*)0x005C3ED7; }   // cmp edi, [0x0484413C]
static DWORD SoundMap()    { return *(DWORD*)0x005C3F41; }   // mov ecx, 0x012ECBA8
static DWORD SoundMapCountAddr() { return *(DWORD*)0x005C3F62; }   // dec [0x012ECBB4]
static DWORD SoundBase()   { return *(DWORD*)0x005C3F49; }   // mov [esp+0x18], 0x04844148
// first slot after every DLC effects table INCLUDING mod rows appended to them (the loader counts the
// merged dlcN_effects.xtbl copies before the game loads them); vanilla 666
static int g_FxFirstAdded = 666;
static int g_FxMain = 0;
// from PackfileLoader, before the game starts; returns the effect slot cap
extern "C" __declspec(dllexport) int __cdecl SrttLimits_EffectSlots(int firstAdded, int mainCount)
{
    if (firstAdded > FX_DLC_FIRST && firstAdded <= FxCap()) g_FxFirstAdded = firstAdded;
    g_FxMain = mainCount;
    return FxCap();
}

typedef int (__cdecl* StricmpFn)(const char*, const char*);
typedef void (__cdecl* HandlerFn)(void*);

static int g_Moved;
static int g_VfxBase = -1;          // vfx records before the first DLC load

// filter, framework as the game pushes them; pEsi = the saved ESI (slot), pSlot = loop slot counter
static int __cdecl FxFilter(const char* filter, const char* fw, DWORD* pEsi, DWORD* pSlot)
{
    int r = GAME(StricmpFn, FN_STRICMP)(filter, fw);
    if (r == 0 && (DWORD)filter == STR_MAIN && *pSlot >= (DWORD)FX_DLC_FIRST && *pSlot < (DWORD)g_FxFirstAdded)
    {
        Log("added effects: base effects.xtbl entry at slot %u (a DLC slot) -> slot %d (after the DLC effects)",
            *pSlot, g_FxFirstAdded);
        *pSlot = g_FxFirstAdded;
        *pEsi = g_FxFirstAdded;
        g_Moved++;
    }
    else if (r == 0 && (DWORD)filter == STR_MAIN && *pSlot >= (DWORD)FxCap())
        Log("added effects: WARNING base effects.xtbl entry past the %d effect slots -- not loaded", FxCap());
    return r;
}

// 0x005C36CD: push eax (framework); push ebp (filter); call _stricmp. ESI = slot; the loop's slot
// counter is at [loop esp + 0x14] = [entry esp + 0x20] (2 pushes + return address).
__declspec(naked) static void ThunkFxFilter()
{
    __asm {
        push esi                    // [esp+0x0] saved ESI, [esp+4] ret, [esp+8] filter, [esp+0xC] framework
        mov eax, esp                // &saved esi
        lea ecx, [esp + 0x24]       // &slot counter (entry +0x20, +4 for the push)
        push ecx
        push eax
        push dword ptr [esp + 0x14] // framework ([esp+0xC] + 8)
        push dword ptr [esp + 0x14] // filter    ([esp+0x8] + 0xC)
        call FxFilter
        add esp, 0x10
        pop esi
        ret
    }
}

static int AddedCount()
{
    int n = 0;
    for (int s = g_FxFirstAdded; s < FxCap(); s++)
        if (*(BYTE*)(FxInfo() + s * FX_STRIDE + 0x89) & 2)
            n++;
    return n;
}

static void __cdecl HookFxLoad(void* frameworks)
{
    if (g_VfxBase < 0)
        g_VfxBase = (int)*(DWORD*)VfxCountAddr();
    GAME(HandlerFn, FN_FX_LOAD)(frameworks);
    __try
    {
        for (int s = g_FxFirstAdded; s < FxCap(); s++)
            if (*(BYTE*)(FxInfo() + s * FX_STRIDE + 0x89) & 2)
                Log("added effects: after the DLC effect load: slot %d = %s", s, (const char*)(FxInfo() + s * FX_STRIDE));
        Log("added effects: after the DLC effect load: %u effects, %u vfx records (base %d), %d added",
            *(DWORD*)FxCountAddr(), *(DWORD*)VfxCountAddr(), g_VfxBase, AddedCount());
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { Log("added effects: exception after the DLC effect load"); }
}

// vanilla FUN_005C3EC0 limited to the DLC ranges
static void __cdecl HookFxUnload(void*)
{
    DWORD& vcount = *(DWORD*)VfxCountAddr();
    int base = g_VfxBase >= 0 ? g_VfxBase : VfxLow();
    DWORD vrec = VfxRecBase();
    for (int i = (int)vcount - 1; i >= base && i < VfxCap(); i--)
    {
        DWORD* cont = (DWORD*)(vrec + i * VFX_STRIDE + 0x94);
        if (*cont)
        {
            ((void (__cdecl*)(DWORD))FN_CONTAINER_RELEASE)(*cont);
            *cont = 0;
        }
        vcount--;
    }
    for (int s = FX_DLC_FIRST; s < g_FxFirstAdded; s++)
    {
        BYTE* rec = (BYTE*)(FxInfo() + s * FX_STRIDE);
        if (!(rec[0x89] & 2))
            continue;
        // the vanilla sound-map removal for this slot: FUN_005C34F0(this = map 0x012ECBA8, &found,
        // key = &record +0x44 (the name hash), &base (= the info array)); found -> 0x7FFFFFFF, count--
        DWORD found = 0, base_ = SoundBase(), keyp = (DWORD)(rec + 0x44);
        DWORD fn = FN_FX_SOUND_FIND, map = SoundMap();
        BYTE hit;
        __asm {
            lea eax, base_
            push eax
            push keyp
            lea eax, found
            push eax
            mov ecx, map
            call fn
            mov hit, al
        }
        if (hit && found)
        {
            *(DWORD*)found = 0x7FFFFFFF;
            (*(DWORD*)SoundMapCountAddr())--;
        }
        rec[0x89] &= ~2;
        (*(DWORD*)FxCountAddr())--;
    }
    Log("added effects: DLC effects unloaded (slots %d..%d, vfx records down to %d); added entries kept",
        FX_DLC_FIRST, g_FxFirstAdded - 1, base);
}

static bool CallOk(DWORD site, DWORD target)
{
    BYTE* p = (BYTE*)site;
    return !IsBadReadPtr(p, 5) && p[0] == 0xE8 && site + 5 + *(int*)(p + 1) == target;
}

void InstallAddedEffects()
{
    bool ok = !IsBadReadPtr((void*)STR_MAIN, 5) && memcmp((void*)STR_MAIN, "main", 5) == 0;
    if (!CallOk(CALL_FX_FILTER, FN_STRICMP))
    {
        Log("  added effects: unexpected code at %08X (effects.xtbl framework filter)", CALL_FX_FILTER);
        ok = false;
    }
    // the bytes around the filter call the thunk relies on: push eax; push ebp; call; add esp,8 ... cmp esi,0x2A3
    static const BYTE before[] = {0x50, 0x55};
    static const BYTE after[] = {0x83, 0xC4, 0x08, 0x85, 0xC0, 0x74, 0x11};
    static const BYTE slotcmp[] = {0x81, 0xFE};   // cmp esi, imm32 (the cap: 675, or LimitAdjuster's)
    if (!Matches(CALL_FX_FILTER - 2, before, 2) || !Matches(CALL_FX_FILTER + 5, after, sizeof after) ||
        !Matches(0x005C36EA, slotcmp, sizeof slotcmp) || FxCap() < 675 || FxCap() > 0x10000 || VfxCap() < 600 || VfxCap() > 0x10000)
    {
        Log("  added effects: unexpected code around %08X", CALL_FX_FILTER);
        ok = false;
    }
    if (*(DWORD*)SLOT_FX_LOAD != FN_FX_LOAD || *(DWORD*)SLOT_FX_UNLOAD != FN_FX_UNLOAD)
    {
        Log("  added effects: unexpected effect framework handlers %08X / %08X", *(DWORD*)SLOT_FX_LOAD, *(DWORD*)SLOT_FX_UNLOAD);
        ok = false;
    }
    if (!ok)
    {
        Log("  added effects: nothing patched (different exe or another mod changed these sites)");
        return;
    }
    Write32(CALL_FX_FILTER + 1, (DWORD)ThunkFxFilter - (CALL_FX_FILTER + 5));
    Write32(SLOT_FX_LOAD, (DWORD)HookFxLoad);
    Write32(SLOT_FX_UNLOAD, (DWORD)HookFxUnload);
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    Log("  added effects: base effects.xtbl entries past the vanilla 606 go after the DLC effects (slot set at the merge, 666 vanilla); effect cap %d, vfx cap %d (info %08X, vfx %08X); 1 call + 2 handlers patched",
        FxCap(), VfxCap(), FxInfo(), VfxRecBase());
}
