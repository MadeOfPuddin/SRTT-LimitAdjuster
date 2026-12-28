// content_gangfix.cpp -- [Content] ChosenGangVehicles, ChosenGangSign: the gang uses what was chosen in the crib
//
// Both are bugs of the game: the choices are saved, but the gang on the street doesn't follow them. So added gang vehicles
// (content_gangcars.cpp) and added gang signs would only ever show in the menu.
//
// Vehicles. FUN_00838BE0 (out, slot) hands the chosen vehicles to the spawn code: the Saints' spawn group (FUN_00911570),
// gang parking spots (FUN_00919000) and script vehicles (FUN_00A38510). It returns the vehicle with variant 0. Variants are
// numbered per vehicle and 0 is the first one of its table, a civilian one: the cars drive around as ordinary traffic. The
// preview in the crib (FUN_008393C0) asks for the variant "saints", and so does this.
//
// Gang sign. Nothing outside the menu reads the chosen sign (0x0570896C). When a gang member greets the player, FUN_005198D0
// rolls a reaction from rank_reactions.xtbl. "GangSign" (4) shares the code of "FlipOff" (3) and plays a random insult. Here
// it plays the chosen sign. A chosen compliment also replaces the random compliments of gang members, a chosen insult their
// random insults (answers to the player's taunts). FUN_00952990 (human, insult, target, speak, animate, line, action, ...)
// plays the gestures; action -1 = a random one.
//
// If another plugin has already changed one of these places, that part is left to it.

#include "content.h"

static const DWORD FN_VEHICLE = 0x00838BE0;
static const DWORD REACTIONS = 0x00519C54;                   // jump table of FUN_005198D0, entry = reaction + 1
static const DWORD CASE_INSULT = 0x00519AB8, CASE_COMPLIMENT = 0x00519AE9;
static const DWORD FN_GESTURE = 0x00952990;
static const DWORD GESTURES[] = {0x00519AD2,                 // greeting the player
                                 0x00515A62,                 // answer to a taunt or compliment
                                 0x005158F4};                // compliment for the player

static const DWORD CHOSEN_CARS = 0x05708970;                 // info*[3]
static const DWORD CHOSEN_SIGN = 0x0570896C;                 // entry of the signs: +0 name, +4 action
static const DWORD SIGNS = 0x05708980, SIGN_COUNT = 0x05708986;     // 8 bytes each; byte
static const DWORD INSULTS = 0x05707E1C, INSULT_COUNT = 0x05707E24; // customizable_action.xtbl, 0x10 bytes each: +0 action
static const DWORD OFS_TEAM = 0x1CA8, OFS_ANIM = 0xD24;      // of a human; team 0 = Saints

typedef DWORD(__cdecl* CarSlotFn)(BYTE*);
typedef DWORD(__cdecl* VariantFn)(BYTE*, const char*);
typedef BYTE(__cdecl* IsPlayerFn)(BYTE*);
typedef int(__cdecl* FindAnimFn)(DWORD, int);
typedef void(__cdecl* GestureFn)(BYTE*, int, BYTE*, int, int, int, int, int, int, int, int);
static const CarSlotFn CarSlot = (CarSlotFn)0x00AC0C10;
static const VariantFn FindVariant = (VariantFn)0x00A94DB0;
static const IsPlayerFn IsPlayer = (IsPlayerFn)0x0091E7F0;
static const FindAnimFn FindAnim = (FindAnimFn)0x0049CFB0;   // -1 = the character has no such animation

static bool g_SignRolled;

static void __cdecl GangVehicle(DWORD* out, DWORD slot)
{
    BYTE* car = *(BYTE**)(CHOSEN_CARS + slot * 4);
    if (!car) { *out = 0xFFFFFFFF; return; }
    DWORD variant = FindVariant(car, "saints") & 0xFFFF;
    if (variant == 0xFFFF) variant = 0;                      // a vehicle without a Saints variant
    *out = (CarSlot(car) & 0xFFFF) | variant << 16;
    static DWORD logged[3];
    if (slot < 3 && logged[slot] != *out)
    {
        logged[slot] = *out;
        Log("chosen gang vehicle %u on the street: vehicle %u, variant %u", slot + 1, *out & 0xFFFF, variant);
    }
}

static int ChosenSign(BYTE* human)
{
    const DWORD sign = Read32(CHOSEN_SIGN), signs = Read32(SIGNS);
    if (!sign || sign < signs || sign >= signs + Read8(SIGN_COUNT) * 8) return -1;
    const int action = *(int*)(sign + 4);
    const DWORD anim = *(DWORD*)(human + OFS_ANIM), set = anim ? Read32(anim + 0x10) : 0;
    return action >= 0 && set && FindAnim(set, action) != -1 ? action : -1;
}

static bool IsInsult(int action)
{
    const int* insults = *(int**)INSULTS;
    for (int i = 0; insults && i < *(int*)INSULT_COUNT; i++) if (insults[i * 4] == action) return true;
    return false;
}

static void __cdecl HookGesture(BYTE* human, int insult, BYTE* target, int speak, int animate, int line, int action, int a, int b, int c, int d)
{
    const bool rolled = g_SignRolled;
    g_SignRolled = false;
    if (action == -1 && human && target && !human[OFS_TEAM] && !target[OFS_TEAM] && !IsPlayer(human))
    {
        const int sign = ChosenSign(human);
        if (rolled || (sign != -1 && IsInsult(sign) == ((insult & 0xFF) != 0))) action = sign;
    }
    ((GestureFn)FN_GESTURE)(human, insult, target, speak, animate, line, action, a, b, c, d);
}

// Reaction "GangSign": esi = who greets, ebx = the player. Other teams keep the code of the game.
static void __declspec(naked) SignCase()
{
    __asm
    {
        cmp byte ptr [esi + 0x1CA8], 0
        jne other
        cmp byte ptr [ebx + 0x1CA8], 0
        jne other
        mov g_SignRolled, 1
        jmp dword ptr [CASE_COMPLIMENT]
    other:
        jmp dword ptr [CASE_INSULT]
    }
}

static void InstallChosenVehicles()
{
    static const BYTE CODE[] = {0x8B, 0x44, 0x24, 0x08, 0x8B, 0x04, 0x85, 0x70, 0x89, 0x70, 0x05, 0x85, 0xC0, 0x75, 0x13};
    if (!Matches(FN_VEHICLE, CODE, sizeof CODE)) { Log("  chosen gang vehicles: left to another plugin"); return; }
    WriteJmp(FN_VEHICLE, (void*)GangVehicle, 5);
    Log("  chosen gang vehicles: appear in Saints colours");
}

static void InstallChosenSign()
{
    const DWORD cases[] = {CASE_COMPLIMENT, CASE_INSULT, CASE_INSULT};        // compliment, flip off, gang sign
    bool ok = Matches(REACTIONS + 3 * 4, cases, sizeof cases);
    for (DWORD at : GESTURES) ok = ok && CallTarget(at) == FN_GESTURE;
    if (!ok) { Log("  chosen gang sign: left to another plugin"); return; }
    for (DWORD at : GESTURES)
    {
        const int rel = (int)((DWORD)HookGesture - (at + 5));
        WriteCode(at + 1, &rel, 4);
    }
    Write32(REACTIONS + 5 * 4, (DWORD)SignCase);
    Log("  chosen gang sign: used by the gang");
}

void InstallGangFixes()
{
    if (IniInt("Content", "ChosenGangVehicles", 1)) InstallChosenVehicles();
    if (IniInt("Content", "ChosenGangSign", 1)) InstallChosenSign();
}
