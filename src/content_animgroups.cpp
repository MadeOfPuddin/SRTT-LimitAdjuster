// content_animgroups.cpp -- what the game's code needs to play the animations of
// added animation groups (animgroups.cpp loads the groups themselves). Moved here from
// PackfileLoader's content_anims.cpp on 2026-12-22.

#include "content.h"
#include "safetyhook.hpp"
#include <array>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

// ---- dual anim groups (2026-10-15) ----------------------------------------------------------
// Dual-wielded weapons play everything from group 0x1A DualPistol, so a mod weapon with its own reload
// group G (e.g. Revolver) got DualPistol's reloads (two magazines). When a group named
// "Dual" + G exists (anim_groups.xtbl, e.g. DualRevolver with parent DualPistol), its reloads come from
// there instead; vanilla weapons have no such group.
static const DWORD ADDR_GROUP_FIND = 0x004B8BF0;          // cdecl(name) -> index or -1
static const DWORD GROUP_COUNT = 0x0653838C, GROUP_NAMES = 0x067B6E18;
static const DWORD GROUP_RECORDS = 0x06538394;           // 12 bytes each, +0 = parent record
static const int GROUP_DUAL_PISTOL = 0x1A;
static std::vector<int> g_DualOf;                          // weapon group -> dual group (-1 = none)

static int DualGroupFor(int g)
{
    int n = *(int*)GROUP_COUNT;
    if (g < 0 || g >= n) return -1;
    if ((int)g_DualOf.size() != n)
    {
        std::vector<int> map(n, -1);
        const char** names = *(const char***)GROUP_NAMES;
        auto find = (int(__cdecl*)(const char*))ADDR_GROUP_FIND;
        for (int i = 0; i < n; i++)
        {
            if (!names || !names[i] || i == GROUP_DUAL_PISTOL) continue;
            std::string dual = std::string("Dual") + names[i];
            int d = find(dual.c_str());
            if (d >= 0 && d != i)
            {
                map[i] = d;
                Log("dual anim groups: dual-wielded %s weapons reload from group %d %s", names[i], d, dual.c_str());
            }
        }
        g_DualOf.swap(map);
    }
    return g_DualOf[g];
}

// Dual reload (only the reload changes, all other dual wield animations stay): the reload
// starter (FUN_009C3CE0) switches a single-wielding character to the weapon's reload group (weapon info
// +0x38) for starting the reload action and restores the saved group right after (0x009C4317); when
// dual wielding ([esp+0x13] != 0) it does neither, so dual reloads come from DualPistol. Mid hooks on
// both dual checks: if the weapon's reload group G (+0x38) has "Dual"+G, the character's and the weapon object's anim
// group is Dual<G> while the reload action starts, then the saved group ([esp+0x20]) is put back.
static SafetyHookMid g_DualReloadStart, g_DualReloadRestore, g_DualReloadOffhand;
static BYTE* g_DualReloadChar;
static void* g_DualReloadOffAnim;                        // the offhand gun's anim object switched for this reload
static const DWORD ADDR_SET_GROUP = 0x0049DAC0;          // cdecl(anim object, group)
static const DWORD ADDR_HANDLE_OBJECT = 0x004EF1D0;      // cdecl(handle lo, hi, 0) -> object (as FUN_009E5180)
static const DWORD ADDR_PLAY_ACTION = 0x0049D510;        // cdecl(anim object, action, 0x1D5B, 0x20, f, f, f)
static std::vector<int> g_OffOf;                         // Dual<G> -> Dual<G>Off (or -1)

// "Dual<G>Off": the group the dual wield's offhand gun object plays its reload
// action from (Weap_Revolver: the cylinder swing delayed to the left-gun half of the two-gun reload)
static int OffGroupFor(int d)
{
    int n = *(int*)GROUP_COUNT;
    if (d < 0 || d >= n) return -1;
    if ((int)g_OffOf.size() != n)
    {
        std::vector<int> map(n, -1);
        const char** names = *(const char***)GROUP_NAMES;
        auto find = (int(__cdecl*)(const char*))ADDR_GROUP_FIND;
        for (int i = 0; i < n; i++)
        {
            if (!names || !names[i]) continue;
            std::string off = std::string(names[i]) + "Off";
            int o = find(off.c_str());
            if (o >= 0 && o != i)
            {
                map[i] = o;
                Log("dual anim groups: offhand guns of %s reloads play group %d %s", names[i], o, off.c_str());
            }
        }
        g_OffOf.swap(map);
    }
    return g_OffOf[d];
}
static void* OffhandAnim(BYTE* human, BYTE* item)
{
    auto obj = (BYTE*(__cdecl*)(DWORD, DWORD, int))ADDR_HANDLE_OBJECT;
    BYTE* o = obj(*(DWORD*)(human + 0x1C40), *(DWORD*)(human + 0x1C44), 0);
    if (!o || o == item) return nullptr;
    BYTE* wo = *(BYTE**)(o + 0xE8);
    return wo ? *(void**)(wo + 0x10) : nullptr;
}
static void DualReloadStartMid(SafetyHookContext& ctx)
{
    g_DualReloadChar = nullptr;
    if (!*(BYTE*)(ctx.esp + 0x13)) return;                 // not dual: the game's own switch
    BYTE* human = (BYTE*)ctx.edi;
    BYTE* item = (BYTE*)ctx.ebp;
    BYTE* info = item ? *(BYTE**)(item + 0x19C) : nullptr;
    if (!human || !info) return;
    int d = DualGroupFor(*(int*)(info + 0x38));           // the weapon's RELOAD group (Reload_Animation_Group)
    if (d < 0) return;
    auto set = (void(__cdecl*)(void*, int))ADDR_SET_GROUP;
    BYTE* ha = *(BYTE**)(human + 0xD24);
    if (ha) set(*(void**)(ha + 0x10), d);
    BYTE* wo = *(BYTE**)(item + 0xE8);
    if (wo) set(*(void**)(wo + 0x10), d);
    g_DualReloadChar = human;
    g_DualReloadOffAnim = nullptr;
}
// 0x009C4273 (right after the main gun object's reload action FUN_0049D510, args still on the stack): the same
// action on the offhand gun's object from Dual<G>Off (else Dual<G>) -- vanilla only animates the main gun
static void DualReloadOffhandMid(SafetyHookContext& ctx)
{
    BYTE* human = (BYTE*)ctx.edi;
    if (!g_DualReloadChar || g_DualReloadChar != human) return;
    BYTE* item = (BYTE*)ctx.ebp;
    BYTE* info = item ? *(BYTE**)(item + 0x19C) : nullptr;
    void* anim = OffhandAnim(human, item);
    if (!info || !anim) return;
    int d = DualGroupFor(*(int*)(info + 0x38));
    int o = OffGroupFor(d);
    auto set = (void(__cdecl*)(void*, int))ADDR_SET_GROUP;
    set(anim, o >= 0 ? o : d);
    g_DualReloadOffAnim = anim;
    const DWORD* a = (const DWORD*)ctx.esp;
    auto play = (DWORD(__cdecl*)(void*, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD))ADDR_PLAY_ACTION;
    play(anim, a[1], a[2], a[3], a[4], a[5], a[6]);
    static volatile LONG logged;
    if (InterlockedIncrement(&logged) <= 3)
        Log("dual reload: offhand gun anim %p plays action 0x%X from group %d", anim, a[1], o >= 0 ? o : d);
}
// Dual brass (each gun of a pair drops its own half of the spent cases): the 'eject brass' trigger handler (0x0099B545: trigger id *0x04943370 fired on the character's
// anim object) counts the spent rounds (FUN_00B80AA0(item, human) - item +0x1A4) and calls FUN_009C4E20(human, 0) once
// per case = always at the main gun (arg 1 = the offhand gun, human +0x1C44, as the fire path does). Mid hook 0x0099B57C
// (add esp,8 / test eax,eax before the count test; eax = count, esi = human) while dual wielding: the first trigger of a
// reload drops half (rounded up) at the main gun and keeps the rest; a second trigger within 3 s drops the rest at the
// offhand gun (two-gun reload rows: frame 17 = right gun, 61 = left gun). Single wield unchanged.
static SafetyHookMid g_DualBrassHook;
static const DWORD ADDR_IS_DUAL = 0x009BA1A0;            // cdecl(human) -> bool
static const DWORD ADDR_EJECT_BRASS = 0x009C4E20;        // cdecl(human, offhand)
static SafetyHookMid g_ShotCountHook;
static BYTE* g_BrassHuman;
static int g_BrassPending;
// shots per character and gun since its last brass trigger (or the main gun drops cases when only the left
// one has fired): fire path FUN_009CC210 at 0x009CD1C0, after its 'has brass' check (FUN_009C4D20), right before the
// 'brass during reload only' skip; [ebp+0x20] = the offhand flag it hands FUN_009C4E20 for per-shot brass
static std::map<BYTE*, std::pair<int, int>> g_Shots;   // human -> (main gun, offhand gun)
static std::mutex g_ShotsLock;
static void ShotCountMid(SafetyHookContext& ctx)
{
    BYTE* human = (BYTE*)ctx.edi;
    if (!human) return;
    bool off = *(BYTE*)(ctx.ebp + 0x20) != 0;
    std::lock_guard<std::mutex> lk(g_ShotsLock);
    auto& s = g_Shots[human];
    (off ? s.second : s.first)++;
}
static std::pair<int, int> TakeShots(BYTE* human)
{
    std::lock_guard<std::mutex> lk(g_ShotsLock);
    auto it = g_Shots.find(human);
    if (it == g_Shots.end()) return {0, 0};
    auto r = it->second;
    g_Shots.erase(it);
    return r;
}
static bool g_BrassArmed;                                // first half done, the offhand trigger still to come
static DWORD g_BrassTime;
static void DualBrassMid(SafetyHookContext& ctx)
{
    BYTE* human = (BYTE*)ctx.esi;
    int count = (int)ctx.eax;
    if (!human) return;
    if (!((bool(__cdecl*)(BYTE*))ADDR_IS_DUAL)(human))
    {
        TakeShots(human);                                // single wield: the game's count, start a fresh tally
        return;
    }
    DWORD now = GetTickCount();
    // one spent round must not drop a case per gun: the offhand trigger is the second half even when
    // nothing is left for it (it was taken for a new first half and dropped again at the main gun)
    if (g_BrassHuman == human && g_BrassArmed && now - g_BrassTime < 3000)
    {
        g_BrassArmed = false;
        auto eject = (void(__cdecl*)(BYTE*, int))ADDR_EJECT_BRASS;
        for (int i = 0; i < g_BrassPending; i++)
            eject(human, 1);
        static volatile LONG logged;
        if (InterlockedIncrement(&logged) <= 6)
            Log("dual brass: %d case(s) at the offhand gun", g_BrassPending);
        g_BrassPending = 0;
        ctx.eax = 0;                                     // nothing more at the main gun
        return;
    }
    auto shots = TakeShots(human);
    if (count <= 0) return;
    // each gun drops what it fired (capped by the game's spent count); no tally (e.g. ammo changed otherwise) = halves
    int offhand = shots.first + shots.second > 0 ? (shots.second < count ? shots.second : count) : count / 2;
    int half = count - offhand;
    g_BrassHuman = human;
    g_BrassPending = offhand;
    g_BrassArmed = true;
    g_BrassTime = now;
    static volatile LONG logged1;
    if (InterlockedIncrement(&logged1) <= 6)
        Log("dual brass: %d spent (shots %d main / %d offhand) -> %d case(s) at the main gun, %d for the offhand gun",
            count, shots.first, shots.second, half, offhand);
    ctx.eax = (DWORD)half;
}
static void InstallDualBrass()
{
    static const BYTE BYTES[] = {0x83, 0xC4, 0x08, 0x85, 0xC0, 0x7E, 0x1F};   // add esp,8 / test eax,eax / jle
    if (!Matches(0x0099B57C, BYTES, sizeof BYTES))
    {
        Log("  dual brass: unexpected bytes at 0x0099B57C -- not loaded");
        return;
    }
    static const BYTE FIRE[] = {0x8B, 0x8E, 0x9C, 0x01, 0x00, 0x00, 0xF7, 0x41, 0x10, 0x00, 0x00, 0x02};
    if (!Matches(0x009CD1C0, FIRE, sizeof FIRE))
    {
        Log("  dual brass: unexpected bytes at 0x009CD1C0 -- not loaded");
        return;
    }
    if (auto c = safetyhook::MidHook::create((void*)0x009CD1C0, ShotCountMid))
        g_ShotCountHook = std::move(*c);
    else
    {
        Log("  dual brass: shot count hook failed");
        return;
    }
    if (auto r = safetyhook::MidHook::create((void*)0x0099B57C, DualBrassMid))
    {
        g_DualBrassHook = std::move(*r);
        Log("  dual brass: dual reloads drop each gun's spent cases at that gun");
    }
    else
        Log("  dual brass: hook failed");
}

static void DualReloadRestoreMid(SafetyHookContext& ctx)
{
    BYTE* human = (BYTE*)ctx.edi;
    if (!g_DualReloadChar || g_DualReloadChar != human) return;
    g_DualReloadChar = nullptr;
    int saved = *(int*)(ctx.esp + 0x20);
    auto set = (void(__cdecl*)(void*, int))ADDR_SET_GROUP;
    if (g_DualReloadOffAnim) set(g_DualReloadOffAnim, saved);
    g_DualReloadOffAnim = nullptr;
    BYTE* ha = *(BYTE**)(human + 0xD24);
    if (ha) set(*(void**)(ha + 0x10), saved);
    BYTE* item = (BYTE*)ctx.ebp;
    BYTE* wo = item ? *(BYTE**)(item + 0xE8) : nullptr;
    if (wo) set(*(void**)(wo + 0x10), saved);
}

// ---- mod group reload (2026-10-15) ---------------------------------------------------
// The reload starter FUN_009C3FB0 asks FUN_009C0DF0(character in eax, reload group) which reload
// action to play; -1 = no reload at all (ammo refilled instantly, no anim lookup). It switches on the
// group (dec ebx; cmp ebx,0x20; ja default at 0x009C0E4F): the 33 built-in groups 1..33 are
// "reloads" (guns) or "doesn't" (melee...), and anything above -- every group added through
// anim_groups.xtbl (from 34 on) -- takes the default = -1.
// Mid hook there: a group past the built-in ones is replaced, for this decision only, by its first
// built-in ancestor (parent links of the group records, 0x06538394 + 12 * g, +0 = parent record*).
// The anims still come from the character's own group, so the mod group's reloads play.
static SafetyHookMid g_ReloadGroupHook;
static const DWORD ADDR_RELOAD_SWITCH = 0x009C0E4F;
static const BYTE BYTES_RELOAD_SWITCH[] = {0x4B, 0x83, 0xFB, 0x20, 0x0F, 0x87};
static const int BUILTIN_GROUPS = 34;

static void ReloadSwitchMid(SafetyHookContext& ctx)
{
    int g = (int)ctx.ebx;
    if (g < BUILTIN_GROUPS || g >= *(int*)GROUP_COUNT) return;
    BYTE* recs = *(BYTE**)GROUP_RECORDS;
    if (!recs) return;
    int start = g;
    for (int hops = 0; g >= BUILTIN_GROUPS && hops < 64; hops++)
    {
        BYTE* parent = *(BYTE**)(recs + g * 12);
        if (!parent) return;                                  // no built-in ancestor: keep the default
        g = (int)((parent - recs) / 12);
    }
    if (g >= BUILTIN_GROUPS) return;
    static volatile LONG logged[64];
    if (start < 64 && !InterlockedExchange(&logged[start], 1))
    {
        const char** names = *(const char***)GROUP_NAMES;
        Log("mod group reload: group %d %s reloads like built-in group %d %s", start, names ? names[start] : "?",
            g, names ? names[g] : "?");
    }
    ctx.ebx = (uintptr_t)g;
}

static void InstallModGroupReload()
{
    if (!Matches(ADDR_RELOAD_SWITCH, BYTES_RELOAD_SWITCH, sizeof BYTES_RELOAD_SWITCH))
    {
        Log("  mod group reload: unexpected bytes at 0x%08X -- not loaded", ADDR_RELOAD_SWITCH);
        return;
    }
    auto r = safetyhook::MidHook::create((void*)ADDR_RELOAD_SWITCH, ReloadSwitchMid);
    if (!r)
    {
        Log("  mod group reload: hook at 0x%08X failed (error %d)", ADDR_RELOAD_SWITCH, (int)r.error().type);
        return;
    }
    g_ReloadGroupHook = std::move(*r);
    Log("  mod group reload: anim groups added by mods reload like their built-in parent group");
}

// ---- mod group checks (2026-10-18) ---------------------------------------------------
// Besides the anim lookups (which follow the parent chain), the game compares an anim object's group
// (+0x44, set by FUN_0049DAC0) with built-in group numbers in 66 places: the strafe/aim body offset
// switch FUN_009B18E0 (0x009B1B26: groups 0-33 split "gun" / "melee-like", anything above = melee-like:
// the body turns to the walk direction), Shot Gun's 1000 ms shell timer (0x009D0428), the fire path's
// per-group flags (0x009C998C, 0x009CAD4C, Minigun checks), and the NPC combat AI (human +0x80 copy of
// the group: Pistol/SMG, RPG, Thrown, Satchel...). A group added through anim_groups.xtbl is none of
// them, so a mod weapon behaved like a melee weapon there: a shotgun or SMG with
// a group of its own couldn't hip-fire while strafing / from the ready stance (the same
// weapon with an empty group hip-fired only from idle). Fix: at each of those sites (content_groupsites.h)
// a mid hook right after the read replaces a mod group (34 .. count-1) by its first
// built-in ancestor -- in the register for "mov reg,[x+0x44]", in the flags for "cmp [x+0x44],imm".
// The anim object keeps the mod group, so its own anims still play. 65 sites hooked (0x0095A099 skipped:
// a branch lands inside it; Riot only).
#include "content_groupsites.h"
static const int GROUP_SITE_COUNT = sizeof GROUP_SITES / sizeof GROUP_SITES[0];
static SafetyHookMid g_GroupSiteHooks[GROUP_SITE_COUNT];
static volatile LONG g_GroupSiteLogged[GROUP_SITE_COUNT];

// first built-in ancestor of a mod group, -1 = not a mod group (or no built-in ancestor)
static int BuiltinAncestor(int g)
{
    if (g < BUILTIN_GROUPS || g >= *(int*)GROUP_COUNT) return -1;
    BYTE* recs = *(BYTE**)GROUP_RECORDS;
    if (!recs) return -1;
    for (int hops = 0; g >= BUILTIN_GROUPS && hops < 64; hops++)
    {
        BYTE* parent = *(BYTE**)(recs + g * 12);
        if (!parent) return -1;
        g = (int)((parent - recs) / 12);
    }
    return g < BUILTIN_GROUPS && g >= 0 ? g : -1;
}

static uintptr_t& CtxReg(SafetyHookContext& c, int r)
{
    switch (r)
    {
    case 0: return c.eax;
    case 1: return c.ecx;
    case 2: return c.edx;
    case 3: return c.ebx;
    case 4: return c.esp;
    case 5: return c.ebp;
    case 6: return c.esi;
    default: return c.edi;
    }
}

static void GroupSiteApply(int i, SafetyHookContext& c)
{
    const GroupSite& s = GROUP_SITES[i];
    int g, b;
    if (s.kind == 0)
    {
        g = (int)CtxReg(c, s.reg);
        if (g < BUILTIN_GROUPS || (b = BuiltinAncestor(g)) < 0) return;
        CtxReg(c, s.reg) = (uintptr_t)b;
    }
    else
    {
        BYTE* obj = (BYTE*)CtxReg(c, s.reg);
        g = *(int*)(obj + 0x44);
        if (g < BUILTIN_GROUPS || (b = BuiltinAncestor(g)) < 0) return;
        // flags of "cmp b, imm" (imm8 sign-extended; all imms here are 0..0x21)
        DWORD x = (DWORD)b, y = s.imm, r = x - y;
        DWORD f = (DWORD)c.eflags & ~(DWORD)0x8D5;                   // CF PF AF ZF SF OF
        if (x < y) f |= 0x001;
        BYTE lo = (BYTE)r;
        lo ^= lo >> 4; lo ^= lo >> 2; lo ^= lo >> 1;
        if (!(lo & 1)) f |= 0x004;
        if ((x ^ y ^ r) & 0x10) f |= 0x010;
        if (r == 0) f |= 0x040;
        if (r & 0x80000000) f |= 0x080;
        if (((x ^ y) & (x ^ r)) & 0x80000000) f |= 0x800;
        c.eflags = f;
    }
    if (!InterlockedExchange(&g_GroupSiteLogged[i], 1))
    {
        const char** names = *(const char***)GROUP_NAMES;
        Log("mod group checks: 0x%08X (%s) group %d %s -> built-in %d %s", s.at, s.text, g, names ? names[g] : "?", b,
            names ? names[b] : "?");
    }
}

template <int I> static void GroupSiteMid(SafetyHookContext& c) { GroupSiteApply(I, c); }
template <int... I> static constexpr auto MakeGroupSiteFns(std::integer_sequence<int, I...>)
{
    return std::array<void (*)(SafetyHookContext&), sizeof...(I)>{&GroupSiteMid<I>...};
}
static const auto GROUP_SITE_FNS = MakeGroupSiteFns(std::make_integer_sequence<int, GROUP_SITE_COUNT>{});

static void InstallModGroupChecks()
{
    int ok = 0, skipped = 0;
    for (int i = 0; i < GROUP_SITE_COUNT; i++)
    {
        const GroupSite& s = GROUP_SITES[i];
        if (!Matches(s.at, s.bytes, s.len))
        {
            Log("  mod group checks: unexpected bytes at 0x%08X -- site skipped", s.at);
            skipped++;
            continue;
        }
        auto r = safetyhook::MidHook::create((void*)s.hook, GROUP_SITE_FNS[i]);
        if (!r)
        {
            Log("  mod group checks: hook at 0x%08X failed (error %d) -- site skipped", s.hook, (int)r.error().type);
            skipped++;
            continue;
        }
        g_GroupSiteHooks[i] = std::move(*r);
        ok++;
    }
    Log("  mod group checks: %d of %d built-in group checks treat mod anim groups like their built-in ancestor%s", ok,
        GROUP_SITE_COUNT, skipped ? " (some skipped, see above)" : "");
}

static void InstallDualAnimGroups()
{
    InstallModGroupReload();
    InstallModGroupChecks();
    static const BYTE DUAL_CHECK[] = {0x80, 0x7C, 0x24, 0x13, 0x00};
    if (!Matches(0x009C406A, DUAL_CHECK, 5) || !Matches(0x009C4317, DUAL_CHECK, 5))
    {
        Log("  dual anim groups: unexpected bytes at 0x009C406A / 0x009C4317 -- dual reloads stay DualPistol");
        return;
    }
    auto a = safetyhook::MidHook::create((void*)0x009C406A, DualReloadStartMid);
    auto b = safetyhook::MidHook::create((void*)0x009C4317, DualReloadRestoreMid);
    if (!a || !b)
    {
        Log("  dual anim groups: reload hooks failed");
        return;
    }
    g_DualReloadStart = std::move(*a);
    g_DualReloadRestore = std::move(*b);
    static const BYTE AFTER_GUN_RELOAD[] = {0x8B, 0xF0, 0x83, 0xC4, 0x1C};    // mov esi,eax / add esp,0x1C
    if (!Matches(0x009C4273, AFTER_GUN_RELOAD, 5))
        Log("  dual anim groups: unexpected bytes at 0x009C4273 -- offhand gun keeps still on reloads");
    else if (auto c = safetyhook::MidHook::create((void*)0x009C4273, DualReloadOffhandMid))
        g_DualReloadOffhand = std::move(*c);
    else
        Log("  dual anim groups: offhand reload hook failed");
    Log("  dual anim groups: dual wield uses DualPistol; reloads of weapons whose group G has 'Dual<G>' play from Dual<G>");
}

void InstallAnimGroupContent()
{
    InstallDualAnimGroups();
    InstallDualBrass();
}
