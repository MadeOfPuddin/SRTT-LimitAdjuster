// coop.cpp -- co-op world item replication: items_3d index width (2026-10-11)
//
// The world-item network object (vtable 0x0116A440, "pickup value" / "angular velocity" / "linear
// velocity") sends which items_3d entry a dropped / spawned item is as a BIT field of 9 bits:
//   serialize   FUN_00896AD0 (vtable +0x14): index = FUN_008FC110(name hash) (movzx eax,ax ->
//               dword [esp+0x14]); 0x00896D54 "cmp ecx, 9" (bits left in the stream), 0x00896D59
//               "push 9", FUN_008800F0 bit writer at 0x00896D62 (thiscall stream, (ptr, nbits)).
//   deserialize FUN_00896E20 (vtable +0x20): 0x00896EF5 "cmp ecx, 9", 0x00896EFC "push 9",
//               0x00896F02 "mov word [esp+0x1c], cx" (cx = 0: the u16 destination is cleared),
//               FUN_008801D0 bit reader at 0x00896F0A, 0x00896F0F "movzx eax, word [esp+0x18]",
//               imul 0xB8 + items_3d table (operand 0x00896F1C, moved by [Items] Items3D).
// Item 512+ arrived as index & 0x1FF on the other player = a wrong item (447 used on 2026-10-11).
// The bit writer / reader move nbits / 8 whole bytes through the byte stream (FUN_00880020 /
// FUN_00880090) and the nbits & 7 rest bit by bit into byte [ptr + nbits / 8]: 16 bits = exactly the
// low word of the writer's dword and the reader's cleared u16. Message size: worst case ~324 bits
// vanilla (12 B position, 1 B flags, 4 B value, 9-bit index, 4 x 16 bits, 12 B vector, 19-bit handle),
// 331 with 16; the class's size method (vtable +4, FUN_008966F0) returns 0x3C bytes = 480 bits.
// The other 9-bit writer / reader pairs (0x00B943F3 / 0x00B947DA, 0x00B94929 / 0x00B94D98) pack the
// save slot headers (FUN_00B942F0 / FUN_00B94830, 24-byte records at 0x05D137A1) -- not items.
// Both players' streams must agree on the width. It stays at 9 (works with an unmodded game) until the installed
// content has more than 512 items, then it is 16. Both players need the same mods anyway, so both get the same.
// [Coop] ItemIndexBits is the minimum.

#include "common.h"

static const DWORD IDX_OLD = 9, IDX_MAX = 16;
static const DWORD ITEM_COUNT = 0x059FD10C, ADDR_ITEM_CAP = 0x00903DE2;   // see items.cpp
static const DWORD FN_BITWRITE = 0x008800F0, FN_BITREAD = 0x008801D0;

// {address, vanilla bytes}; the imm8 of each cmp / push is the instruction's last byte
struct Site { DWORD at; BYTE len; BYTE b[7]; };
static const Site S_WRITE_ROOM = { 0x00896D54, 3, {0x83, 0xF9, 0x09} };                  // cmp ecx,9
static const Site S_WRITE_BITS = { 0x00896D59, 2, {0x6A, 0x09} };                        // push 9
static const Site S_READ_ROOM  = { 0x00896EF5, 3, {0x83, 0xF9, 0x09} };                  // cmp ecx,9
static const Site S_READ_BITS  = { 0x00896EFC, 2, {0x6A, 0x09} };                        // push 9
// checked only: source / destination widths
static const Site S_WRITE_SRC  = { 0x00896D26, 7, {0x0F, 0xB7, 0xC0, 0x89, 0x44, 0x24, 0x14} };  // movzx eax,ax; mov [esp+14],eax
static const Site S_READ_CLEAR = { 0x00896F02, 5, {0x66, 0x89, 0x4C, 0x24, 0x1C} };      // mov word [esp+1c],cx
static const Site S_READ_DEST  = { 0x00896F0F, 5, {0x0F, 0xB7, 0x44, 0x24, 0x18} };      // movzx eax,word [esp+18]
static const DWORD CALL_WRITE = 0x00896D62, CALL_READ = 0x00896F0A;

static DWORD g_Bits = IDX_OLD;
static bool g_SitesOk;           // the code is the expected one, so it can be widened

static bool SiteOk(const Site& s) { return Matches(s.at, s.b, s.len); }
static bool CallsTo(DWORD at, DWORD fn) { return Read8(at) == 0xE8 && at + 5 + Read32(at + 1) == fn; }

// items_3d entries vs. the indexes the co-op field can carry
static bool IndexUsage(DWORD& used, DWORD& cap)
{
    used = Read32(ITEM_COUNT);
    cap = 1u << g_Bits;
    DWORD table = Read32(ADDR_ITEM_CAP);
    if (table < cap) cap = table;
    return used != 0;
}

static bool Widen(DWORD n)
{
    if (n <= g_Bits) return true;
    if (!g_SitesOk) return false;
    Write8(S_WRITE_ROOM.at + 2, (BYTE)n);
    Write8(S_WRITE_BITS.at + 1, (BYTE)n);
    Write8(S_READ_ROOM.at + 2, (BYTE)n);
    Write8(S_READ_BITS.at + 1, (BYTE)n);
    g_Bits = n;
    return true;
}

// [Auto]: the exact item count decides, not the count + spare, so that two players with the same mods always
// get the same width, whatever their SparePercent / MinSpare. Runs before any game code.
void CoopItemCount(DWORD count)
{
    if (count <= (1u << g_Bits)) return;
    DWORD before = g_Bits;
    if (Widen(IDX_MAX))
        Log("auto: co-op item index: %u items -> %u -> %u bits (the other player needs the same mods)", count, before, g_Bits);
    else
        Log("auto: co-op item index: %u items don't fit in %u bits -- NOT widened  WARNING", count, before);
}

void InstallCoop()
{
    AddUsage("co-op item indexes", IndexUsage);
    const Site* sites[] = { &S_WRITE_ROOM, &S_WRITE_BITS, &S_READ_ROOM, &S_READ_BITS,
                            &S_WRITE_SRC, &S_READ_CLEAR, &S_READ_DEST };
    for (const Site* s : sites)
        if (!SiteOk(*s))
        {
            Log("  co-op item index: unexpected code at %08X -- can't be widened (still %u bits)", s->at, IDX_OLD);
            return;
        }
    if (!CallsTo(CALL_WRITE, FN_BITWRITE) || !CallsTo(CALL_READ, FN_BITREAD))
    {
        Log("  co-op item index: bit writer / reader calls not found -- can't be widened (still %u bits)", IDX_OLD);
        return;
    }
    g_SitesOk = true;
    int n = IniInt("Coop", "ItemIndexBits", IDX_OLD);
    if (n > (int)IDX_MAX) n = IDX_MAX;
    if (n <= (int)IDX_OLD)
    {
        Log("  co-op item index: %u bits as in the game (items_3d 0..%u), more when the mods need it", IDX_OLD, (1u << IDX_OLD) - 1);
        return;
    }
    Widen((DWORD)n);
    Log("  co-op item index: %u -> %u bits (items_3d 0..%u; the other player needs ItemIndexBits=%u too)",
        IDX_OLD, g_Bits, (1u << g_Bits) - 1, g_Bits);
}
