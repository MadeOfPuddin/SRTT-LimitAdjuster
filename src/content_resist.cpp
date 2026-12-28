// content_resist.cpp -- more damage types for the resistances of unlockables.xtbl
//
// <Damage_Resist> of an unlockable (kind 9) names one of five sources: bullet, explosion, vehicle, fire, falling (0x01178E98).
// FUN_0071ADE0 (record in ECX, call 0x0071D764) puts its number at record +8 and the share at +0xC; another name gives -1,
// which FUN_009DA7D0 ignores when the unlockable is given. The player has one factor per source (+0x2758), and
// FUN_009DCDD0(player, source) returns it where the damage is worked out. Three of those places know the weapon:
//   0x00968DCE bullets (weapon at [edi]), 0x0096AA08 fire (edi), 0x0096ADFF explosions ([ebp+0x24], 0 = none)
// and a weapon points to its ammo (+0x110, else +0x114): {name, name hash, flags, ...} of ammo.xtbl.
//
// Here <Source> can also be a flag of ammo.xtbl (laser, incendiary, ...) or the name of an ammo. That goes into the unused
// part of the record (+0x10), and the factor of a hit is multiplied by the best share of each type that fits the ammo.
// Whether an unlockable is unlocked (+0xE0) is looked up at each hit, so loading a save needs nothing.
// Falling, being run over and burning on have no weapon: they stay with the game's own sources.
#include "content.h"
#include <cstring>

static const DWORD FN_READ = 0x0071ADE0, CALL_READ = 0x0071D764, FN_FACTOR = 0x009DCDD0;
static const DWORD CALL_BULLET = 0x00968DCE, CALL_FIRE = 0x0096AA08, CALL_EXPLOSION = 0x0096ADFF;
static const DWORD FN_TEXT = 0x00DAFC00, FN_INT = 0x00DAFE60, FN_HASH = 0x00DA2A90, FN_PLAYER = 0x009D99C0;
static const DWORD TABLE_OP = 0x0071A4F2, UNLOCK_COUNT = 0x04929C9C, AMMO = 0x05CD39EC, AMMO_COUNT = 0x05CD39E8, AMMO_SIZE = 0x30;
static const DWORD MARK = 0x54534552;                    // record +0x10: this source is one of ours

struct Type { DWORD mark, flags, hash; };                // flags of the ammo, or its name (flags = 0)
typedef BYTE (__thiscall* ReadFn)(BYTE* record, DWORD node);
typedef const char* (__cdecl* TextFn)(DWORD node, const char* name);
typedef void (__cdecl* IntFn)(int* out, DWORD node, const char* name);
typedef void* (__thiscall* HashFn)(void* out, const char* text, int, unsigned);
typedef float (__cdecl* FactorFn)(BYTE* player, int source);
typedef BYTE* (__cdecl* PlayerFn)(int);

static const struct { const char* name; DWORD flag; } FLAGS[] = {
    {"thrown", 2}, {"projectile", 0x10}, {"water", 0x40}, {"sewage", 0x80}, {"incendiary", 0x100}, {"penetrating", 0x200},
    {"laser", 0x400}, {"armor piercing", 0x800}};

static BYTE __cdecl Read(BYTE* record, DWORD node)
{
    Type& t = *(Type*)(record + 0x10);
    t = Type();
    if (((ReadFn)FN_READ)(record, node)) return 1;
    const char* name = node ? ((TextFn)FN_TEXT)(node, "Source") : nullptr;
    if (!name || !*name) return 0;
    for (auto& f : FLAGS) if (!_stricmp(f.name, name)) t.flags = f.flag;
    if (!t.flags)
    {
        ((HashFn)FN_HASH)(&t.hash, name, 0, ~0u);
        bool known = !Read32(AMMO_COUNT);
        for (DWORD i = 0; i < Read32(AMMO_COUNT) && !known; i++) known = Read32(Read32(AMMO) + i * AMMO_SIZE + 4) == t.hash;
        if (!known) Log("unlockables: <Damage_Resist> with an unknown <Source> '%s'", name);
    }
    int percent = 0;
    ((IntFn)FN_INT)(&percent, node, "Resist_Percent");
    *(float*)(record + 0xC) = (percent < 0 ? 0 : percent > 100 ? 100 : percent) / 100.0f;
    t.mark = MARK;
    return 1;
}
static void __declspec(naked) ReadStub()
{
    __asm
    {
        push dword ptr [esp + 4]
        push ecx
        call Read
        add esp, 8
        ret 4
    }
}

static float ByAmmo(DWORD weapon)
{
    const DWORD ammo = !weapon ? 0 : Read32(weapon + 0x110) ? Read32(weapon + 0x110) : Read32(weapon + 0x114);
    if (!ammo) return 1;
    const int N = sizeof FLAGS / sizeof *FLAGS;
    float best[N + 1] = {};                              // the highest share per flag, and for the name
    const BYTE* e = (const BYTE*)Read32(TABLE_OP);
    for (DWORD i = Read32(UNLOCK_COUNT); i-- > 0; e += 0x100)
    {
        const Type& t = *(const Type*)(e + 0x10);
        if (*(const DWORD*)(e + 4) != 9 || t.mark != MARK || !e[0xE0]) continue;
        int k = N;
        if (t.flags) { if (!(Read32(ammo + 8) & t.flags)) continue; for (k = 0; FLAGS[k].flag != t.flags;) k++; }
        else if (Read32(ammo + 4) != t.hash) continue;
        const float share = *(const float*)(e + 0xC);
        if (share > best[k]) best[k] = share;
    }
    float factor = 1;
    for (float b : best) factor *= 1 - b;
    return factor;
}
static float __cdecl Factor(BYTE* player, int source, DWORD weapon)
{
    const float f = ((FactorFn)FN_FACTOR)(player, source);
    return player && player == ((PlayerFn)FN_PLAYER)(0) ? f * ByAmmo(weapon) : f;
}
#define FACTOR_STUB(name, weapon) static void __declspec(naked) name() { \
    __asm { push dword ptr weapon } __asm { push dword ptr [esp + 0x0C] } __asm { push dword ptr [esp + 0x0C] } \
    __asm { call Factor } __asm { add esp, 12 } __asm { ret } }
FACTOR_STUB(BulletStub, [edi])
FACTOR_STUB(ExplosionStub, [ebp + 0x24])
static void __declspec(naked) FireStub()
{
    __asm
    {
        push edi
        push dword ptr [esp + 0x0C]
        push dword ptr [esp + 0x0C]
        call Factor
        add esp, 12
        ret
    }
}

void InstallDamageTypes()
{
    static const struct { DWORD at, fn; void* to; } CALLS[] = {
        {CALL_READ, FN_READ, (void*)ReadStub}, {CALL_BULLET, FN_FACTOR, (void*)BulletStub},
        {CALL_FIRE, FN_FACTOR, (void*)FireStub}, {CALL_EXPLOSION, FN_FACTOR, (void*)ExplosionStub}};
    for (auto& c : CALLS)
        if (CallTarget(c.at) != c.fn)
        {
            Log("  damage types: unexpected code at 0x%08X -- only the game's five", c.at);
            return;
        }
    for (auto& c : CALLS)
    {
        const int rel = (int)((DWORD)c.to - (c.at + 5));
        WriteCode(c.at + 1, &rel, 4);
    }
    Log("  damage types: <Damage_Resist> also takes the flags and names of ammo.xtbl");
}
