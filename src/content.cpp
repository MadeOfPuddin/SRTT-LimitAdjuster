// content.cpp -- exports for PackfileLoader besides SrttLimits_Need: the packfile system's limits, and names
// from the mods. The loader calls them from its DllMain, before any game code runs. It loads this ASI itself if the
// ASI loader hasn't yet. Without this ASI it raises only the packfile count and mounts the mods the game has room for.

#include "content.h"

// Packfile limits: FUN_005D0440 fills a config struct with plain immediates right before the packfile system starts
// (mov dword ptr [esp+n], imm32):
static const DWORD PF_MAX_FILES = 0x005D075E;     // registered files, vanilla 0x8000 (~12.7k used)
static const DWORD PF_MAX_PACKS = 0x005D0766;     // permanent packfiles, vanilla 0x1B: all 27 used with the DLC
static const DWORD PF_POOL_BYTES = 0x005D0776;    // "packfile_pool": directory + names of every packfile, vanilla 0xB8000
// "interface gpu" pool: push 0xC20000 in FUN_005D42D0 (allocation, pool size), ~0.33 MB to spare
static const DWORD INTERFACE_GPU[2] = {0x005D5B23, 0x005D5BC0};
static const DWORD INTERFACE_GPU_VANILLA = 0xC20000;

// raises the limits by exactly what the mods need, so the vanilla headroom stays. Only the MOV opcodes are checked, so
// another mod raising the values doesn't count as unknown code. -> 1 raised, 0 not (nothing changed)
extern "C" __declspec(dllexport) int __cdecl SrttLimits_ModPackfiles(DWORD files, DWORD packs, DWORD poolBytes)
{
    static const BYTE MOV[3][4] = {{0xC7, 0x44, 0x24, 0x14}, {0xC7, 0x44, 0x24, 0x18}, {0xC7, 0x44, 0x24, 0x1C}};
    const DWORD at[3] = {PF_MAX_FILES, PF_MAX_PACKS, PF_POOL_BYTES}, add[3] = {files, packs, (poolBytes + 0xFFFF) & ~0xFFFFu};
    for (int i = 0; i < 3; i++)
        if (!Readable(at[i] - 4, 8) || !Matches(at[i] - 4, MOV[i], 4))
        {
            Log("mod packfiles: unexpected code at 0x%08X -- limits NOT raised", at[i] - 4);
            return 0;
        }
    for (int i = 0; i < 3; i++) Write32(at[i], Read32(at[i]) + add[i]);
    Log("mod packfiles: %u with %u files -> packfiles %u, files %u, packfile pool %u KB", packs, files, Read32(PF_MAX_PACKS),
        Read32(PF_MAX_FILES), Read32(PF_POOL_BYTES) / 1024);
    return 1;
}

// interface textures mods add (bytes) -> the pool's size afterwards, 0 = not raised
extern "C" __declspec(dllexport) DWORD __cdecl SrttLimits_InterfaceTextures(DWORD bytes)
{
    static const BYTE PUSH_VANILLA[5] = {0x68, 0x00, 0x00, 0xC2, 0x00};
    for (DWORD a : INTERFACE_GPU)
        if (!Readable(a, 5) || !Matches(a, PUSH_VANILLA, 5))
        {
            Log("interface gpu pool: unexpected code at 0x%08X (another mod patched it?) -- NOT raised", a);
            return 0;
        }
    DWORD size = INTERFACE_GPU_VANILLA + ((bytes + 0xFFFF) & ~0xFFFFu);
    for (DWORD a : INTERFACE_GPU) Write32(a + 1, size);
    Log("interface gpu pool: %u -> %u KB (mods add %u KB of textures)", INTERFACE_GPU_VANILLA / 1024, size / 1024, bytes / 1024);
    return size;
}

// names (separated by \n) read from the mods' tables. Lists: "crushers", and what mods add: "items", "outfits",
// "vehicles", "weapons", "rims"; others are ignored
extern "C" __declspec(dllexport) void __cdecl SrttLimits_Names(const char* list, const char* names)
{
    if (!list || !names) return;
    std::vector<std::string> v;
    for (const char* p = names; *p;)
    {
        const char* e = p;
        while (*e && *e != '\n') e++;
        if (e != p) v.emplace_back(p, e);
        p = *e ? e + 1 : e;
    }
    if (_stricmp(list, "crushers") == 0) SetCrushers(v);
    else SetAddedNames(list, v);
}
