// behaviors.cpp -- AI behaviours (ai_behavior.xtbl): <Behavior> 44 -> 126, their <human_elm> weapon entries 140 -> 2048
//
// FUN_004F1920 reads both into static tables: behaviours 44 x 0x200 at 0x047635C8 (count 0x04768DC8), weapon entries
// 140 x 0x10 at 0x04762D00 (count 0x047635C0). The game's own table has 44 and 139; the reader stops at the caps without
// a word. An NPC keeps a pointer to its behaviour (+0x31C) and the number at [+0x1DA8] + 0xE4.
//
// Number 44 is also what the game uses for "none": the finder by name FUN_004F15C0 returns it, missions start with it, and
// FUN_004F2470 / FUN_004F15A0 reject it as it is past the end. So it stays unused: when a 45th behaviour follows, the
// reader's loop leaves an empty record 44 (Scripted_Only, so never picked), and the two functions still reject 44.
// The caps are signed imm8, so 127 records at most. The static initialisers are not touched.
#include "common.h"

static const DWORD BH_TABLE = 0x047635C8, BH_SIZE = 0x200, BH_OLD = 44, BH_MAX = 127, BH_COUNT = 0x04768DC8, BH_CAP = 0x004F1985;
static const DWORD WE_TABLE = 0x04762D00, WE_SIZE = 0x10, WE_OLD = 140, WE_MAX = 2048, WE_COUNT = 0x047635C0, WE_CAP = 0x004F1A45;
static const Op BH_OPS[] = {{0x004F15D6, BH_TABLE + 4}, {0x004F196D, BH_TABLE + 0x1FE}, {0x004F2493, BH_TABLE}, {0x004F24A5, BH_TABLE + 0x1FF},
                            {0x004F3CC5, BH_TABLE}};
static const Op WE_OPS[] = {{0x004F1A5D, WE_TABLE}, {0x004F224E, WE_TABLE + 0xC}, {0x004F2277, WE_TABLE}, {0x004F229E, WE_TABLE + 8},
                            {0x004F22C0, WE_TABLE + 4}, {0x004F22F4, WE_TABLE + 0xC}, {0x004F245A, WE_TABLE + 0xC}};
static const BYTE BYTES_BH_CAP[] = {0x83, 0x3D, 0xC8, 0x8D, 0x76, 0x04, 0x2C};         // cmp dword ptr [count], 44
static const BYTE BYTES_WE_CAP[] = {0x3D, 0x8C, 0x00, 0x00, 0x00};                     // cmp eax, 140
// inc dword ptr [count]; add esp, 0xC; add esi, 0x200
static const DWORD LOOP_END = 0x004F21FA, LOOP_BACK = 0x004F2209;
static const BYTE BYTES_LOOP_END[] = {0xFF, 0x05, 0xC8, 0x8D, 0x76, 0x04, 0x83, 0xC4, 0x0C, 0x81, 0xC6, 0x00, 0x02, 0x00, 0x00};
// push esi; mov esi, [esp+0xC]
static const DWORD FN_SET = 0x004F2470, SET_BACK = 0x004F2475, FN_PICK = 0x004F23D0;
static const BYTE BYTES_SET[] = {0x56, 0x8B, 0x74, 0x24, 0x0C};
// mov eax, [esp+8]; cmp eax, 44; jae ret; mov ecx, [esp+4]; shl eax, 9; add eax, table; mov [ecx+0x31C], eax; ret
static const DWORD FN_POINT = 0x004F15A0;
static const BYTE BYTES_POINT[] = {0x8B, 0x44, 0x24, 0x08, 0x83, 0xF8, 0x2C, 0x73, 0x12, 0x8B, 0x4C, 0x24, 0x04, 0xC1, 0xE0, 0x09, 0x05, 0xC8,
                                   0x35, 0x76, 0x04, 0x89, 0x81, 0x1C, 0x03, 0x00, 0x00, 0xC3};
static BYTE *g_Behaviors, *g_Weapons;

static bool BhUsage(DWORD& used, DWORD& cap) { used = Read32(BH_COUNT); cap = g_Behaviors ? BH_MAX : BH_OLD; return used != 0; }
static bool WeUsage(DWORD& used, DWORD& cap) { used = Read32(WE_COUNT); cap = g_Weapons ? WE_MAX : WE_OLD; return used != 0; }

// esi = the record just read + 0x1FE, eax = the next element (0 = none)
static void __declspec(naked) LoopEnd()
{
    __asm
    {
        add esp, 0x0C
        add esi, 0x200
        mov ecx, BH_COUNT
        inc dword ptr [ecx]
        test eax, eax
        jz back
        cmp dword ptr [ecx], 44
        jne back
        mov dword ptr [esi - 0x1FE], 44
        or byte ptr [esi + 1], 1
        inc dword ptr [ecx]
        add esi, 0x200
    back:
        push LOOP_BACK
        ret
    }
}
static void __declspec(naked) SetBehavior()
{
    __asm
    {
        cmp dword ptr [esp + 8], 44
        je none
        push esi
        mov esi, [esp + 0x0C]
        push SET_BACK
        ret
    none:
        push dword ptr [esp + 4]
        mov eax, FN_PICK
        call eax
        add esp, 4
        xor al, al
        ret
    }
}
static void __cdecl PointAt(BYTE* human, DWORD index)
{
    if (index < Read32(BH_COUNT) && index != BH_OLD) *(BYTE**)(human + 0x31C) = g_Behaviors + index * BH_SIZE;
}

void InstallBehaviors()
{
    AddUsage("ai behaviours", BhUsage, false, WARN_FULL);
    AddUsage("ai behaviour weapons", WeUsage, false, WARN_FULL);
    if (!CheckOps("ai behaviours", BH_OPS, COUNT(BH_OPS)) || !CheckOps("ai behaviour weapons", WE_OPS, COUNT(WE_OPS))
        || !Matches(BH_CAP, BYTES_BH_CAP, sizeof BYTES_BH_CAP) || !Matches(WE_CAP, BYTES_WE_CAP, sizeof BYTES_WE_CAP)
        || !Matches(LOOP_END, BYTES_LOOP_END, sizeof BYTES_LOOP_END) || !Matches(FN_SET, BYTES_SET, sizeof BYTES_SET)
        || !Matches(FN_POINT, BYTES_POINT, sizeof BYTES_POINT) || Read32(BH_COUNT) || Read32(WE_COUNT))
    {
        Log("  ai behaviours: unexpected code, or already loaded -- left at %u / %u", BH_OLD, WE_OLD);
        return;
    }
    BYTE *b = TableAlloc(BH_MAX * BH_SIZE, BH_SIZE), *w = TableAlloc(WE_MAX * WE_SIZE, WE_SIZE);
    if (!b || !w)
    {
        if (b) TableFree(b);
        if (w) TableFree(w);
        Log("  ai behaviours: could not allocate the tables -- left at %u / %u", BH_OLD, WE_OLD);
        return;
    }
    g_Behaviors = b;
    g_Weapons = w;
    MoveOps(BH_OPS, COUNT(BH_OPS), BH_TABLE, (DWORD)b);
    MoveOps(WE_OPS, COUNT(WE_OPS), WE_TABLE, (DWORD)w);
    Write8(BH_CAP + 6, (BYTE)BH_MAX);
    Write32(WE_CAP + 1, WE_MAX);
    WriteJmp(LOOP_END, LoopEnd, sizeof BYTES_LOOP_END);
    WriteJmp(FN_SET, SetBehavior, sizeof BYTES_SET);
    WriteJmp(FN_POINT, PointAt, 5);
    Log("  ai behaviours: %u -> %u, their weapon entries %u -> %u", BH_OLD, BH_MAX - 1, WE_OLD, WE_MAX);
}
