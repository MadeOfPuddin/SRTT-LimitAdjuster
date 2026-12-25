// sim_lookups.cpp -- [Diag] SimLookups: logs lookups by FUN_007412C0 (cdecl(name, owner)) of unregistered cloth physics
// names, once per name ("stiff" items), and which sim each item uses (read-only mid hooks after the 3 lookup calls).
// The registry is customization.cpp's ([Customization] ClothSims) or, with ClothSims at its vanilla value, the game's
// 384-slot map. The files in mods are registered by PackfileLoader.

#include "common.h"
#include "safetyhook.hpp"
#include <cstdio>
#include <cstring>
#include <mutex>
#include <set>
#include <string>

static const DWORD SIM_MAP = 0x04953880, SIM_N = 0x180;
static const DWORD ADDR_SIM_LOOKUP = 0x007412C0;    // cdecl(char* name, owner)
static const BYTE BYTES_SIM_LOOKUP[] = {0x83, 0xEC, 0x20, 0xA1, 0xCC, 0xC9, 0x74, 0x04};

// the key FUN_007412C0 looks up: FUN_00DAC900(buf, 0x1C, name) = name without its
// extension (when the last '.' has no path separator after it), at most 27 chars
static void SimKey(const char* name, char* key)
{
    const char* dot = strrchr(name, '.');
    size_t n = dot && !strchr(dot, '/') && !strchr(dot, '\\') ? (size_t)(dot - name) : strlen(name);
    if (n > 0x1B) n = 0x1B;
    memcpy(key, name, n);
    key[n] = 0;
}

// ---- registry access: customization.cpp's table (capacity 0 = off), or the game's map ------
static bool OwnRegistry() { return SrttLimits_SimCapacity() != 0; }

static std::string Lower(const char* s)
{
    std::string r(s);
    for (auto& c : r) c = (char)tolower((unsigned char)c);
    return r;
}

// index of a registered sim (any name; looked up by its key), -1 = none
static int SimIndex(const char* name)
{
    char key[0x1C];
    SimKey(name, key);
    if (OwnRegistry()) return SrttLimits_SimFind(key);
    for (DWORD s = 0; s < SIM_N; s++)
    {
        const char* n = (const char*)(SIM_MAP + 0x1208 + s * 0x40);
        if (n[0] && _stricmp(n, key) == 0)
            return (int)s;
    }
    return -1;
}
static bool SimRegistered(const char* name) { return SimIndex(name) >= 0; }

// ---- sim lookup diagnostics ---------------------------------------------------
static SafetyHookMid g_SimLookupHook;
static std::mutex g_SetLock;
static std::set<std::string> g_MissedSims, g_SeenSims;

// Mid hook at FUN_007412C0's entry: read-only. (A replacing detour broke every cloth item:
// it returns the new sim instance in EAX and its callers pass 3-4 args.)
static void SimLookupMid(SafetyHookContext& ctx)
{
    const char* name = *(const char**)(ctx.esp + 4);
    if (!name || SimRegistered(name))
        return;
    char key[0x1C];
    SimKey(name, key);
    std::lock_guard<std::mutex> lk(g_SetLock);
    if (g_MissedSims.insert(key).second)
        Log("sim lookup: no sim named '%s' (asked for '%s'; normal for items without physics)", key, name);
}

// Read-only mid hooks right after each FUN_007412C0 call (ADD ESP,n not yet run: the args are
// still at [esp], EAX = the new sim instance or 0). Logs every sim name once: caller, result,
// and the registered sim's first 0x6C bytes (header, relocated pointers) for comparisons.
struct LookupSite { DWORD addr; BYTE bytes[7]; const char* what; };
static const LookupSite LOOKUP_SITES[] = {
    {0x00950805, {0x83, 0xC4, 0x10, 0x89, 0x86, 0x34, 0x0D}, "FUN_00950660"},
    {0x009F3386, {0x83, 0xC4, 0x0C, 0x89, 0x43, 0x60, 0x85}, "FUN_009F2AD0"},
    {0x00902E5D, {0x83, 0xC4, 0x08, 0x89, 0x86, 0xEC, 0x00}, "FUN_00902B70"},
};
static SafetyHookMid g_LookupSiteHooks[3];

static void LookupResult(SafetyHookContext& ctx, int site)
{
    const char* name = *(const char**)ctx.esp;
    if (!name || !OwnRegistry()) return;
    char key[0x1C];
    SimKey(name, key);
    int idx = SrttLimits_SimFind(key);
    if (idx < 0) return;                           // misses are logged by SimLookupMid
    DWORD data = SrttLimits_SimData(idx);
    if (!data) return;
    {
        std::lock_guard<std::mutex> lk(g_SetLock);
        if (!g_SeenSims.insert(Lower(key) + "|" + std::to_string(site) + (ctx.eax ? "+" : "-")).second) return;
    }
    char hex[0x6C * 2 + 1];
    for (int i = 0; i < 0x6C; i++) sprintf(hex + i * 2, "%02X", ((BYTE*)data)[i]);
    Log("sim use '%s' from %s -> instance %08X%s; data %08X: %s", key, LOOKUP_SITES[site].what, (DWORD)ctx.eax,
        ctx.eax ? "" : " (NONE CREATED)", data, hex);
}
static void LookupSite0(SafetyHookContext& c) { LookupResult(c, 0); }
static void LookupSite1(SafetyHookContext& c) { LookupResult(c, 1); }
static void LookupSite2(SafetyHookContext& c) { LookupResult(c, 2); }

// ---- install ------------------------------------------------------------------
static void MidAt(SafetyHookMid& h, DWORD addr, const BYTE* b, size_t n, safetyhook::MidHookFn fn, const char* what)
{
    if (!Matches(addr, b, n))
    {
        Log("  %s: unexpected bytes at 0x%08X -- not hooked", what, addr);
        return;
    }
    if (auto r = safetyhook::MidHook::create((void*)addr, fn))
        h = std::move(*r);
    else
        Log("  %s: hook at 0x%08X failed (error %d)", what, addr, (int)r.error().type);
}

void InstallSimLookups()
{
    if (!IniInt("Diag", "SimLookups", 0)) return;
    MidAt(g_SimLookupHook, ADDR_SIM_LOOKUP, BYTES_SIM_LOOKUP, sizeof BYTES_SIM_LOOKUP, SimLookupMid, "sim lookup log");
    safetyhook::MidHookFn fns[3] = {LookupSite0, LookupSite1, LookupSite2};
    for (int i = 0; i < 3; i++)
        MidAt(g_LookupSiteHooks[i], LOOKUP_SITES[i].addr, LOOKUP_SITES[i].bytes, 7, fns[i], "sim use log");
    Log("  sim lookups logged (unregistered names, which sim each item uses; read-only)");
}
