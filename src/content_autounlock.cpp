// content_autounlock.cpp -- <Auto_Unlock>Never</Auto_Unlock>: DLC unlockables that aren't given out by themselves
//
// Saints Row: The Third (SaintsRowTheThird_DX11.exe, no-ASLR retail build).
// unlockables.xtbl has a tag Auto_Unlock (Silently, Loudly). For DLC content it means nothing: a list in the exe says which
// unlockables a pack gives, and every DLC load writes that into the entries of owned packs (FUN_0071CB90), whatever the table
// says. The game then unlocks them as soon as m03 is done (FUN_0071B8C0: every entry with +0xF4 != 0). So a mod can't turn a
// DLC reward into something to earn. With "Never" the entry stays as it is, but isn't given: +0xF4 goes back to 0 after
// every DLC load. It can then be put on a respect level or be the reward of a mission.
//
// Both hand out unlockables without asking who owns the DLC, and the phone sells them, but loading a save takes them away
// again (FUN_0071EAE0). So while the DLC isn't owned, a "Never" entry of DLC content loses its name hash: nothing finds it, as
// if it weren't in the table. That is decided after every DLC load / unload. The hashes are put back before, because the
// game finds its entries by them. Never do this before the first DLC load: the game sorts the table once, after the base
// tables (FUN_0071B7E0). Hidden entries are found again by their content, not by their place.
//
// Unlockable, 0x100 bytes: +0 name hash, +4 type, +8.. what it gives, +0xC4..0xDF texts, image, category, +0xF4 auto unlock, +0xF8 is DLC (1 = yes, 2 = base content a pack gives early),
// +0xFC owner byte.

#include "content.h"
#include <map>

static const DWORD OP_TABLE = 0x0071A4F2, UNLOCK_COUNT = 0x04929C9C, UNLOCK_SIZE = 0x100, NO_HASH = 0x05ED21E4;
typedef bool (__cdecl* OwnedFn)(BYTE);
static const OwnedFn Owned = (OwnedFn)0x004821F0;

static std::map<DWORD, std::string> g_Never;            // name hash -> name
static const DWORD CONTENT_FROM = 4, CONTENT_TO = 0xE0; // everything the table says, no state
struct Hidden { DWORD hash; BYTE content[CONTENT_TO - CONTENT_FROM]; };
static std::vector<Hidden> g_Hidden;

void NeverAutoUnlock(DWORD hash, const std::string& name) { g_Never[hash] = name; }

static BYTE* Entry(DWORD i) { return (BYTE*)Read32(OP_TABLE) + i * UNLOCK_SIZE; }

void ShowUnownedUnlocks()
{
    for (const Hidden& h : g_Hidden)
        for (DWORD i = 0; i < Read32(UNLOCK_COUNT); i++)
        {
            BYTE* e = Entry(i);
            if (*(DWORD*)e != Read32(NO_HASH) || memcmp(e + CONTENT_FROM, h.content, sizeof h.content) != 0) continue;
            *(DWORD*)e = h.hash;
            break;
        }
    g_Hidden.clear();
}

void ApplyAutoUnlocks(bool log)
{
    if (g_Never.empty()) return;
    std::string kept, hidden;
    for (DWORD i = 0; i < Read32(UNLOCK_COUNT); i++)
    {
        BYTE* e = Entry(i);
        auto n = g_Never.find(*(DWORD*)e);
        if (n == g_Never.end()) continue;
        *(DWORD*)(e + 0xF4) = 0;
        bool hide = *(DWORD*)(e + 0xF8) == 1 && !Owned(e[0xFC]);
        std::string& list = hide ? hidden : kept;
        list += (list.empty() ? "" : ", ") + n->second;
        if (!hide) continue;
        Hidden h;
        h.hash = n->first;
        memcpy(h.content, e + CONTENT_FROM, sizeof h.content);
        g_Hidden.push_back(h);
        *(DWORD*)e = Read32(NO_HASH);
    }
    if (!log) return;
    if (!kept.empty()) Log("auto unlock: not given by themselves: %s", kept.c_str());
    if (!hidden.empty()) Log("auto unlock: left out, the DLC isn't owned: %s", hidden.c_str());
}
