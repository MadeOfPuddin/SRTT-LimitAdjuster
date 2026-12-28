// srtt_limit_adjuster.cpp
//
// Saints Row: The Third (SaintsRowTheThird_DX11.exe, no-ASLR retail build) -- one ASI for the engine
// limits mods run into, in the spirit of fastman92's Limit Adjuster for GTA. Files:
//   unlocks.cpp        unlockables + save fix, homies, phone list
//   items.cpp          item preload memory, items_3d, items_inventory + its fixes, weapon upgrades, weapon close-ups
//   audio.cpp          sound banks, radio cues, Mixtape tracks + names, streamed sounds of weapon / vehicle banks
//   vehicles.cpp       vehicle table, externalized components, streamed vehicle memory
//   customization.cpp  containers pool + registry, preload pool, customization names, cloth sims, compositing
//   slots.cpp          clothing slot types + their buffers
//   interface.cpp      UI images + names, UI package memory, UI element pools, colour-grading memory
//   texts.cpp          memory of the localized texts
//   stores.cpp         weapon store and vehicle customization cameras
//   coop.cpp           co-op item index width
//   characters.cpp     characters, their names, definitions fix
//   ranks.cpp          spawn ranks
//   personalities.cpp  AI personalities
//   cheats.cpp         cheats
//   animgroups.cpp     animation groups
//   animprops.cpp      animations, animation triggers + sounds, animation table and start-up memory
//   animext.cpp        experimental: more animation files
//   garage.cpp         DLC / added cars kept in the garage past the 20 of a save, added cars found by name
//   effects.cpp        explosions, effects, vfx, objects damaged per explosion
//   content*.cpp       packfile limits, added cars / weapons / effects / animation groups, crushing cars, DLC clothing in stores,
//                      level rewards for saves past the level
//                      ([Content])
//   sim_lookups.cpp   which cloth physics file each item uses ([Diag] SimLookups)
//   diag.cpp           extra logging ([Diag])
// PackfileLoader loads and merges the mods' files, counts what they need and tells this ASI through its
// exports SrttLimits_Need, ModPackfiles, InterfaceTextures, EffectSlots and Names. Without
// this ASI the loader stays within the game's limits.
// Every group checks its patch sites against the vanilla bytes first and is skipped as a whole
// if any differs (other exe / another mod). Everything is patched in DllMain, before the game
// runs; the exe's static initialisers 0x00FFxxxx..0x0101Bxxx are never touched by new code
// (Steam CEG); the exception is the radio names pool's constructor operand, patched in audio.cpp.
//
// Other mods find moved tables through patched operands (vanilla values when this is absent):
//   unlockable table *(DWORD*)0x0071A4F2, its capacity *(DWORD*)0x0071DC70,
//   phone list *(DWORD*)0x0083CE56, items_3d table *(DWORD*)0x00903DFC (cap *(DWORD*)0x00903DE2),
//   vehicle table slots *(DWORD*)0x00AC0976, radio cue limit *(DWORD*)0x0055B631,
//   interface image table *(DWORD*)0x00E8FBB6 (cap *(DWORD*)0x00E903D6),
//   store camera views *(DWORD*)0x0080AA51 (count *(DWORD*)0x0080AA42).
// Cloth sims: exports SrttLimits_SimFind / SimData / SimCount / SimCapacity (customization.cpp),
// for other plugins.
//
// Ini: LimitAdjuster.ini (one section per group, [Diag]). Log: LimitAdjuster.log.

#include "common.h"
#include "content.h"
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <mutex>
#include <vector>
#include <intrin.h>

#define ADJUSTER_VERSION "1.0.2"

char g_IniPath[MAX_PATH];
static char g_LogPath[MAX_PATH];
static std::mutex g_LogLock;

void Log(const char* fmt, ...)
{
    std::lock_guard<std::mutex> lk(g_LogLock);
    FILE* f = fopen(g_LogPath, "a");
    if (!f) return;
    SYSTEMTIME t; GetLocalTime(&t);
    fprintf(f, "%02d:%02d:%02d.%03d ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    va_list a; va_start(a, fmt); vfprintf(f, fmt, a); va_end(a);
    fputc('\n', f);
    fclose(f);
}

int IniInt(const char* section, const char* key, int def)
{
    return GetPrivateProfileIntA(section, key, def, g_IniPath);
}

// ---- moved tables: zeroed guard in front of the base (2026-10-19, before-base audit) -----------------------------------
// The game's static tables have other statics in front of them, so a lookup that fails and reads record -1 (FUN_006F7E60
// on the cheats table did, 10-19) gets harmless data in vanilla but unmapped memory once the table lives in its own
// VirtualAlloc block. Every moved, indexed table is allocated with TableAlloc: >= 2 records of zeroes (page-rounded, so
// the base keeps its page alignment) in front of the base -> record -1 / -2 read an empty record (flags 0, null
// pointers = the game's "not found" state). commit = false reserves the table part only (committed later as before).
static std::mutex g_TableLock;
static std::vector<std::pair<BYTE*, BYTE*>> g_Tables;   // base -> allocation
BYTE* TableAlloc(DWORD bytes, DWORD recordSize, bool commit)
{
    DWORD guard = (2 * recordSize + 0x1000 + 0xFFF) & ~0xFFFu;
    BYTE* p = (BYTE*)VirtualAlloc(nullptr, guard + bytes, MEM_RESERVE, PAGE_READWRITE);
    if (!p) return nullptr;
    if (!VirtualAlloc(p, guard + (commit ? bytes : 0), MEM_COMMIT, PAGE_READWRITE))
    {
        VirtualFree(p, 0, MEM_RELEASE);
        return nullptr;
    }
    std::lock_guard<std::mutex> lk(g_TableLock);
    g_Tables.push_back({p + guard, p});
    return p + guard;
}
void TableFree(void* base)
{
    if (!base) return;
    std::lock_guard<std::mutex> lk(g_TableLock);
    for (size_t i = 0; i < g_Tables.size(); i++)
        if (g_Tables[i].first == base)
        {
            VirtualFree(g_Tables[i].second, 0, MEM_RELEASE);
            g_Tables.erase(g_Tables.begin() + i);
            return;
        }
}

void WriteCode(DWORD addr, const void* data, size_t n)
{
    DWORD old;
    VirtualProtect((void*)addr, n, PAGE_EXECUTE_READWRITE, &old);
    memcpy((void*)addr, data, n);
    VirtualProtect((void*)addr, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void*)addr, n);
}

void WriteJmp(DWORD at, const void* to, size_t len)
{
    BYTE b[16];
    if (len < 5 || len > sizeof b) return;
    memset(b, 0x90, len);
    b[0] = 0xE9;
    *(int*)(b + 1) = (int)((DWORD)to - (at + 5));
    WriteCode(at, b, len);
}

DWORD CallTarget(DWORD at)
{
    return Read8(at) == 0xE8 ? at + 5 + *(int*)(at + 1) : 0;
}

bool Readable(DWORD a, DWORD n)
{
    MEMORY_BASIC_INFORMATION mi;
    if (!a || !VirtualQuery((void*)a, &mi, sizeof mi) || mi.State != MEM_COMMIT
        || (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
        return false;
    return a + n <= (DWORD)mi.BaseAddress + mi.RegionSize;
}

bool CheckOps(const char* what, const Op* ops, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (Read32(ops[i].at) != ops[i].value)
        {
            Log("  %s: operand 0x%08X = 0x%08X, expected 0x%08X -- unknown build or another mod, NOT patched",
                what, ops[i].at, Read32(ops[i].at), ops[i].value);
            return false;
        }
    return true;
}

void MoveOps(const Op* ops, size_t n, DWORD oldBase, DWORD newBase)
{
    for (size_t i = 0; i < n; i++)
        Write32(ops[i].at, ops[i].value - oldBase + newBase);
}

// ---- usage report -----------------------------------------------------------------
struct UsageEntry { const char* name; UsageFn read; bool bytes; UsageWarn warn; DWORD last, peak; };
static std::vector<UsageEntry> g_Usage;

void AddUsage(const char* name, UsageFn read, bool bytes, UsageWarn warn)
{
    g_Usage.push_back({name, read, bytes, warn, ~0u, 0});
}

static void LogUsage(UsageEntry& u, DWORD used, DWORD cap, const char* why)
{
    const char* warning = "";
    if (u.warn != WARN_NEVER && used >= cap) warning = "  WARNING: FULL";
    else if (u.warn == WARN_90 && cap && (unsigned long long)used * 10 >= (unsigned long long)cap * 9) warning = "  WARNING: over 90% full";
    Log("%s%s: %u / %u%s used, %u free (peak %u)%s", why, u.name, used, cap, u.bytes ? " bytes" : "",
        used <= cap ? cap - used : 0, u.peak, warning);
}

static DWORD WINAPI Poller(LPVOID)
{
    int secs = IniInt("Diag", "PollSeconds", 5);
    if (secs < 1) secs = 1;
    for (;;)
    {
        Sleep(secs * 1000);
        for (auto& u : g_Usage)
        {
            DWORD used = 0, cap = 0;
            if (!u.read(used, cap)) continue;
            if (used > u.peak) u.peak = used;
            bool changed = u.bytes ? used / 1024 != u.last / 1024 || u.last == ~0u : used != u.last;
            if (!changed) continue;
            LogUsage(u, used, cap, "");
            u.last = used;
        }
    }
}

// ---- auto-sizing ([Auto]) ------------------------------------------------------------
struct AutoEntry { const char* name; GrowFn grow; CapFn current; DWORD max; };
static std::vector<AutoEntry> g_Auto;
static std::mutex g_AutoLock;

void AddAuto(const char* name, GrowFn grow, CapFn current, DWORD max)
{
    std::lock_guard<std::mutex> lk(g_AutoLock);
    g_Auto.push_back({name, grow, current, max});
}

static DWORD SafeGrow(GrowFn grow, DWORD want, DWORD& code)
{
    __try { return grow(want); }
    __except (EXCEPTION_EXECUTE_HANDLER) { code = GetExceptionCode(); return 0; }
}

// count = what the content needs; returns the capacity afterwards (0 = unknown limit / auto off)
extern "C" __declspec(dllexport) DWORD __cdecl SrttLimits_Need(const char* name, DWORD count)
{
    if (!name) return 0;
    std::lock_guard<std::mutex> lk(g_AutoLock);
    for (auto& a : g_Auto)
    {
        if (_stricmp(a.name, name) != 0) continue;
        DWORD before = a.current();
        if (!a.grow)
        {
            Log("auto: %s: %u in all, room for %u at a time (enough, freed entries are used again)", name, count, before);
            return before;
        }
        if (!IniInt("Auto", "Enabled", 1))
        {
            Log("auto: %s needs %u, capacity %u ([Auto] Enabled=0)", name, count, before);
            return before;
        }
        if (_stricmp(name, "items_3d") == 0) CoopItemCount(count);
        int pct = IniInt("Auto", "SparePercent", 10), minSpare = IniInt("Auto", "MinSpare", 16);
        if (pct < 0) pct = 0;
        if (minSpare < 0) minSpare = 0;
        unsigned long long spare = (unsigned long long)count * (unsigned)pct / 100;
        if (spare < (unsigned)minSpare) spare = (unsigned)minSpare;
        unsigned long long want = count + spare;
        if (want > a.max) want = a.max;
        DWORD after = before;
        if (want > before)
        {
            DWORD code = 0;
            after = SafeGrow(a.grow, (DWORD)want, code);
            if (code) { Log("auto: EXCEPTION 0x%08X growing %s", code, name); after = a.current(); }
        }
        if (count > a.max)
            Log("auto: %s needs %u -- more than the engine ceiling %u, capacity %u  WARNING", name, count, a.max, after);
        else if (after > before)
            Log("auto: %s needs %u -> capacity %u -> %u", name, count, before, after);
        else if (want > before)
            Log("auto: %s needs %u, capacity %u -- NOT grown (already in use)  WARNING", name, count, before);
        else
            Log("auto: %s needs %u, capacity %u (enough)", name, count, before);
        return after;
    }
    Log("auto: unknown limit '%s' (needs %u) ignored", name, count);
    return 0;
}

// ---- crash / exit log (diagnostic) ----------------------------
// First-chance exceptions, logged before Steam's / the game's handlers run, and the game's
// own exits (ExitProcess 0x8000DEAD = killed by Steam CEG).
static volatile LONG g_Crashes;

static void ModuleOf(DWORD a, char* out, size_t n)
{
    HMODULE m = nullptr;
    char path[MAX_PATH];
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)a, &m) && GetModuleFileNameA(m, path, MAX_PATH))
    {
        const char* b = strrchr(path, '\\');
        _snprintf(out, n, "%s+%X", b ? b + 1 : path, a - (DWORD)m);
    }
    else
        _snprintf(out, n, "?");
}

static void LogStack(DWORD esp, int max)
{
    char mod[MAX_PATH];
    int shown = 0;
    for (DWORD p = esp; shown < max && p < esp + 0x4000 && Readable(p, 4); p += 4)
    {
        DWORD v = *(DWORD*)p;
        if (v < 0x401000 || !Readable(v - 6, 6)) continue;
        BYTE* b = (BYTE*)v;
        bool call = b[-5] == 0xE8 || (b[-2] == 0xFF && (b[-1] & 0x38) == 0x10) || (b[-3] == 0xFF && (b[-2] & 0x38) == 0x10)
                    || (b[-6] == 0xFF && (b[-5] & 0x38) == 0x10);
        if (!call) continue;
        ModuleOf(v, mod, sizeof mod);
        if (mod[0] == '?') continue;
        Log("  [esp+%04X] %08X %s", p - esp, v, mod);
        shown++;
    }
}

static void LogAllUsage()
{
    for (auto& u : g_Usage)
    {
        DWORD used = 0, cap = 0;
        if (u.read(used, cap)) LogUsage(u, used, cap, "  ");
    }
}

// IsBad*Ptr probe a pointer by reading it under their own SEH: a fault inside them is a normal
// "false" answer (some plugins probe this way), not a crash -- not logged, not counted (2026-10-14)
static DWORD g_ProbeFns[16];
static int g_ProbeCount;

static void FindProbeFns()
{
    const char* mods[] = {"kernel32.dll", "kernelbase.dll"};
    const char* fns[] = {"IsBadReadPtr", "IsBadWritePtr", "IsBadCodePtr", "IsBadStringPtrA", "IsBadStringPtrW",
                         "IsBadHugeReadPtr", "IsBadHugeWritePtr"};
    for (const char* m : mods)
        if (HMODULE h = GetModuleHandleA(m))
            for (const char* f : fns)
                if (DWORD a = (DWORD)GetProcAddress(h, f))
                {
                    bool have = false;
                    for (int i = 0; i < g_ProbeCount; i++) have |= g_ProbeFns[i] == a;
                    if (!have && g_ProbeCount < (int)COUNT(g_ProbeFns)) g_ProbeFns[g_ProbeCount++] = a;
                }
}

static bool InProbe(DWORD eip)
{
    for (int i = 0; i < g_ProbeCount; i++)
        if (eip - g_ProbeFns[i] < 0x200) return true;
    return false;
}

static LONG CALLBACK CrashLog(EXCEPTION_POINTERS* ep)
{
    DWORD code = ep->ExceptionRecord->ExceptionCode;
    if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_ILLEGAL_INSTRUCTION
        && code != EXCEPTION_INT_DIVIDE_BY_ZERO && code != EXCEPTION_STACK_OVERFLOW
        && code != EXCEPTION_PRIV_INSTRUCTION && code != 0xC0000409 && code != 0xC0000417)
        return EXCEPTION_CONTINUE_SEARCH;
    // Steam CEG's license check faults here on purpose (its own SEH handles it): skip
    if (ep->ContextRecord->Eip == 0x00D47D8C)
        return EXCEPTION_CONTINUE_SEARCH;
    if (code == EXCEPTION_ACCESS_VIOLATION && InProbe(ep->ContextRecord->Eip))
        return EXCEPTION_CONTINUE_SEARCH;
    if (InterlockedIncrement(&g_Crashes) > 16)
        return EXCEPTION_CONTINUE_SEARCH;
    CONTEXT* c = ep->ContextRecord;
    char mod[MAX_PATH];
    ModuleOf(c->Eip, mod, sizeof mod);
    Log("EXCEPTION %08X at %08X (%s) thread %u, %s %08X", code, c->Eip, mod, GetCurrentThreadId(),
        ep->ExceptionRecord->NumberParameters >= 2 && ep->ExceptionRecord->ExceptionInformation[0] ? "writing" : "reading",
        ep->ExceptionRecord->NumberParameters >= 2 ? (DWORD)ep->ExceptionRecord->ExceptionInformation[1] : 0);
    Log("  eax %08X ebx %08X ecx %08X edx %08X esi %08X edi %08X ebp %08X esp %08X",
        c->Eax, c->Ebx, c->Ecx, c->Edx, c->Esi, c->Edi, c->Ebp, c->Esp);
    if (Readable(c->Eip - 16, 32))
    {
        char hex[100]; int k = 0;
        for (int i = -16; i < 16; i++) k += _snprintf(hex + k, sizeof hex - k, i == 0 ? "[%02X]" : "%02X", ((BYTE*)c->Eip)[i]);
        Log("  code %s", hex);
    }
    LogStack(c->Esp, 24);
    LogAllUsage();
    return EXCEPTION_CONTINUE_SEARCH;
}

static const DWORD IAT_TERMINATE = 0x0101F0B4, IAT_EXIT = 0x0101F114;
typedef BOOL (WINAPI* TerminateFn)(HANDLE, UINT);
typedef void (WINAPI* ExitFn)(UINT);
static TerminateFn g_Terminate;
static ExitFn g_Exit;

static BOOL WINAPI TerminateHook(HANDLE h, UINT code)
{
    Log("TerminateProcess(%p, %u) called, thread %u", h, code, GetCurrentThreadId());
    LogStack((DWORD)_AddressOfReturnAddress(), 40);
    return g_Terminate(h, code);
}

static void WINAPI ExitHook(UINT code)
{
    Log("ExitProcess(%u = 0x%X) called, thread %u%s", code, code, GetCurrentThreadId(),
        code == 0x8000DEAD ? "  <- Steam CEG kill" : "");
    LogStack((DWORD)_AddressOfReturnAddress(), 40);
    LogAllUsage();
    g_Exit(code);
}

static void PatchIat(DWORD slot, void* fn, void** orig)
{
    DWORD old;
    *orig = *(void**)slot;
    VirtualProtect((void*)slot, 4, PAGE_READWRITE, &old);
    *(void**)slot = fn;
    VirtualProtect((void*)slot, 4, old, &old);
}

// ---- install ----------------------------------------------------------------------
// one group; a fault while checking / patching (unexpected exe layout) only skips that group
static void Group(const char* name, void (*install)())
{
    Log("%s", name);
    __try { install(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { Log("  EXCEPTION 0x%08X while installing %s -- group left as far as it got", GetExceptionCode(), name); }
}

static void Install(HMODULE mod)
{
    GetModuleFileNameA(mod, g_LogPath, MAX_PATH);
    char* dot = strrchr(g_LogPath, '.');
    if (dot) *dot = 0;
    strcpy(g_IniPath, g_LogPath);
    strcat(g_LogPath, ".log");
    strcat(g_IniPath, ".ini");
    if (FILE* f = fopen(g_LogPath, "w")) fclose(f);

    char exe[MAX_PATH];
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    const char* name = strrchr(exe, '\\');
    name = name ? name + 1 : exe;
    if (_stricmp(name, "SaintsRowTheThird_DX11.exe") != 0)
    {
        Log("LimitAdjuster " ADJUSTER_VERSION ": UNSUPPORTED GAME EXE: not SaintsRowTheThird_DX11.exe (%s): nothing patched", name);
        return;
    }
    // every address belongs to one build (Steam and GOG ship the same one): checked by its PE header
    // before anything is patched; the groups still check their own bytes
    const BYTE* image = (const BYTE*)GetModuleHandleA(nullptr);
    const IMAGE_NT_HEADERS32* nt = (const IMAGE_NT_HEADERS32*)(image + ((const IMAGE_DOS_HEADER*)image)->e_lfanew);
    if ((DWORD)image != 0x00400000 || nt->FileHeader.TimeDateStamp != 0x4FBFD589 || nt->OptionalHeader.SizeOfImage != 0x065CD000)
    {
        Log("LimitAdjuster " ADJUSTER_VERSION ": UNSUPPORTED GAME EXE: base %08X, build %08X, size %08X: nothing patched",
            (DWORD)image, nt->FileHeader.TimeDateStamp, nt->OptionalHeader.SizeOfImage);
        return;
    }
    Log("LimitAdjuster " ADJUSTER_VERSION ": ini %s", g_IniPath);
    if (IniInt("Diag", "CrashLog", 0))
    {
        FindProbeFns();
        AddVectoredExceptionHandler(1, CrashLog);
        PatchIat(IAT_TERMINATE, (void*)TerminateHook, (void**)&g_Terminate);
        PatchIat(IAT_EXIT, (void*)ExitHook, (void**)&g_Exit);
        Log("  crash / exit log on (faults inside %d IsBad*Ptr probe functions ignored)", g_ProbeCount);
    }

    Group("[Unlockables] [Homies]", InstallUnlocks);
    Group("[Items]", InstallItems);
    Group("[Audio]", InstallAudio);
    Group("[Vehicles]", InstallVehicles);
    Group("[Customization]", InstallCustomization);
    Group("[Customization] slots", InstallSlots);
    Group("[Characters] memory", InstallCharacterSlots);
    Group("[Characters]", InstallCharacters);
    Group("[Characters] gang styles", InstallGangStyles);
    Group("[Characters] spawn ranks", InstallRanks);
    Group("[Characters] personalities", InstallPersonalities);
    Group("[Characters] behaviours", InstallBehaviors);
    Group("[Cheats]", InstallCheats);
    Group("[Anim]", InstallAnimGroups);
    Group("[Anim] properties", InstallAnimProps);
    Group("[Effects]", InstallEffects);
    Group("[Interface]", InstallInterface);
    Group("[Texts]", InstallTexts);
    Group("[Stores]", InstallStores);
    Group("[Coop]", InstallCoop);
    Group("garage", InstallGarage);
    // after the limits: these read the moved tables' addresses
    Group("[Content] vehicles", InstallNewVehicles);
    Group("[Content] weapons", InstallNewWeapons);
    Group("[Content] effects", InstallAddedEffects);
    Group("[Content] animation groups", InstallAnimGroupContent);
    Group("[Content] chassis crush", InstallChassisCrush);
    Group("[Content] clothing stores", InstallClothingStores);
    Group("[Content] level rewards", InstallLevelRewards);
    Group("[Content] activity rewards", InstallActivityRewards);
    Group("[Content] gang vehicles", InstallGangCars);
    Group("[Content] chosen gang", InstallGangFixes);
    Group("[Content] damage types", InstallDamageTypes);
    Group("[Content] added items", InstallAddedIcons);
    Group("[Diag]", InstallDiag);
    Group("[Diag] cloth physics", InstallSimLookups);
    Log("install done; usage is logged when it changes");

    if (IniInt("Diag", "Usage", 1))
        CreateThread(nullptr, 0, Poller, nullptr, 0, nullptr);
}

BOOL WINAPI DllMain(HMODULE mod, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(mod);
        Install(mod);
    }
    return TRUE;
}
