// diag.cpp -- [Diag] ContainerFails and GameMessages: extra logging for mod makers (from PackfileLoader, 2026-12-22)
// - ContainerFails: failed FUN_00DB7D80 (container create, result in AL) with the container name.
// - GameMessages: the engine's own debug printer FUN_00DE2750(level, channel, fmt, ...).

#include "common.h"
#include "safetyhook.hpp"
#include <cstdarg>
#include <cstdio>
#include <cstring>

static const DWORD ADDR_CONT_CREATE = 0x00DB7D80;   // cdecl(desc*) -> AL; desc[0] = name
static const DWORD ADDR_DEBUG_PRINT = 0x00DE2750;   // cdecl(level, channel, fmt, ...)
static const BYTE BYTES_CONT_CREATE[] = {0xA1, 0x3C, 0x22, 0x73, 0x04, 0x83, 0xF8, 0x02};
static const BYTE BYTES_DEBUG_PRINT[] = {0x8B, 0x4C, 0x24, 0x0C, 0x8B, 0x54, 0x24, 0x04};

static SafetyHookMid g_DebugPrintHook;
static SafetyHookInline g_ContCreateHook;
static volatile LONG g_ContFails, g_Prints;
static int g_MaxPrints = 5000;

static DWORD __cdecl ContCreateDetour(DWORD* desc)
{
    DWORD r = g_ContCreateHook.ccall<DWORD>(desc);
    if (!(BYTE)r && InterlockedIncrement(&g_ContFails) <= 300)
    {
        const char* name = desc && desc[0] ? (const char*)desc[0] : "?";
        Log("CONTAINER create FAILED '%s' (nesting %d)", name, *(int*)0x0473223C);
    }
    return r;
}

static void DebugPrintMid(SafetyHookContext& ctx)
{
    if (InterlockedIncrement(&g_Prints) > g_MaxPrints)
        return;
    DWORD* sp = (DWORD*)ctx.esp;   // [0] ret, [1] level, [2] channel, [3] fmt, [4..] args
    const char* channel = (const char*)sp[2];
    const char* fmt = (const char*)sp[3];
    char buf[1100];
    __try
    {
        _vsnprintf(buf, sizeof buf - 1, fmt ? fmt : "(null)", (va_list)&sp[4]);
        buf[sizeof buf - 1] = 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        _snprintf(buf, sizeof buf, "(unformattable: %s)", fmt ? fmt : "?");
    }
    size_t n = strlen(buf);
    while (n && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) buf[--n] = 0;
    char ch[64] = "?";
    __try { if (channel) strncpy(ch, channel, sizeof ch - 1); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    Log("GAME [%u/%s] %s  (from %08X)", sp[1], ch, buf, sp[0]);
}

void InstallDiag()
{
    if (IniInt("Diag", "ContainerFails", 0))
    {
        if (!Matches(ADDR_CONT_CREATE, BYTES_CONT_CREATE, sizeof BYTES_CONT_CREATE))
            Log("  container create log: unexpected bytes at 0x%08X -- not hooked", ADDR_CONT_CREATE);
        else if (auto r = safetyhook::InlineHook::create((void*)ADDR_CONT_CREATE, (void*)ContCreateDetour))
        {
            g_ContCreateHook = std::move(*r);
            Log("  failed container creations logged (hook 0x%08X)", ADDR_CONT_CREATE);
        }
        else
            Log("  container create log: hook failed (error %d)", (int)r.error().type);
    }
    if (IniInt("Diag", "GameMessages", 0))
    {
        g_MaxPrints = IniInt("Diag", "MaxGameMessages", 5000);
        if (!Matches(ADDR_DEBUG_PRINT, BYTES_DEBUG_PRINT, sizeof BYTES_DEBUG_PRINT))
            Log("  game messages: unexpected bytes at 0x%08X -- not hooked", ADDR_DEBUG_PRINT);
        else if (auto r = safetyhook::MidHook::create((void*)ADDR_DEBUG_PRINT, DebugPrintMid))
        {
            g_DebugPrintHook = std::move(*r);
            Log("  game messages logged (\"GAME [...]\" lines, at most %d)", g_MaxPrints);
        }
        else
            Log("  game messages: hook failed (error %d)", (int)r.error().type);
    }
}
