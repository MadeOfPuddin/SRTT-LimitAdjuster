// content_crush.cpp -- chassis crush (2026-10-20): vehicles whose <car>_veh.xtbl in a mod
// pack says <Chassis_Can_Crush>Yes</Chassis_Can_Crush> (SR4's field, e.g. of its
// monster truck) crush the cars they drive over, like SR3's tanks.
//
// SR3 has no such field (its _veh parser FUN_00ACB0B0 ignores it). Crushing is a collision-layer
// rule: the contact callback FUN_00761E00 crushes when one body is on layer 0x5C and the other on
// 0x67 / 0x71 / 0x5E / 0x02 (a car's parts / chassis), then FUN_00761B20 (crusher above the
// victim's parts) and the victim's Crush_Factor (FUN_00A7E370, skipped when ~0) decide. Layer 0x5C
// is given only to tanks: AutomobileFlags "Is Tank" (vehicle info +0x54 bit 0x10, parsed by
// FUN_00AC8D80) or the runtime bit vehicle +0x1D7E & 0x10, checked at three places:
//   0x00ABA4A3 FUN_00ABA470: chassis       0x5C, else 0x5E (0x3E with arg 3)  -> hook 0x00ABA4C5
//   0x00AB9409 FUN_00AB93D0: body parts    0x5C, else 0x67 (0x71 with arg 4)  -> hook 0x00AB944F
//   0x00ABCECB FUN_00ABCE40: wheels        0x55, else 0x54                    -> hook 0x00ABCF07
//   0x00ABDC46 FUN_00ABDB20: wheels again, whenever the vehicle's collision was off and comes back
//              on (0x00ABDC5C FUN_00AE92C0 writes 0x55 or 0x54)                -> hook 0x00ABDC4B
// With normal wheels (0x54) the vehicle rolls over cars like any other truck.
// The flag itself isn't used: the same tank test (FUN_00AB8CA0) also skips normal damage
// (FUN_00A9E560) and part loss (FUN_00B11D60), so an "Is Tank" monster truck would be nearly
// bulletproof. The hooks only change the layer the game just picked (EAX), for vehicles whose
// vehicle info (vehicle +0xBF4, name at +0x00, char[0x18]) names a crushing car.
// The first three sites are jump targets right after the choice, the fourth follows the test's call.
// All are outside the ceg_audit windows.

#include "content.h"
#include "safetyhook.hpp"
#include <set>
#include <string>
#include <vector>

static const DWORD ADDR_CHASSIS_LAYER = 0x00ABA4C5;   // eax = layer, vehicle = [esp+0x18]
static const DWORD ADDR_PARTS_LAYER = 0x00AB944F;     // eax = layer, ebp = vehicle
static const DWORD ADDR_WHEELS_LAYER = 0x00ABCF07;    // eax = layer, ebp = vehicle
static const DWORD ADDR_WHEELS_AGAIN = 0x00ABDC4B;    // al = is a tank, esi = vehicle
static const BYTE BYTES_CHASSIS_LAYER[] = {0x53, 0x57, 0x8B, 0x7C, 0x24, 0x24};          // push ebx; push edi; mov edi,[esp+24]
static const BYTE BYTES_PARTS_LAYER[] = {0x8B, 0x4C, 0x24, 0x1C, 0x8B, 0x54, 0x24, 0x14}; // mov ecx,[esp+1c]; mov edx,[esp+14]
static const BYTE BYTES_WHEELS_LAYER[] = {0x0F, 0xB7, 0xCE, 0x83, 0xF9, 0x60};          // movzx ecx,si; cmp ecx,0x60
static const BYTE BYTES_WHEELS_AGAIN[] = {0x8B, 0x96, 0x1C, 0x08, 0x00, 0x00, 0x0F, 0xB6, 0xC8};  // mov edx,[esi+81c]; movzx ecx,al
// the tank tests the hooked sites follow (checked so a different exe layout is refused)
static const DWORD ADDR_CHASSIS_TEST = 0x00ABA4AF, ADDR_PARTS_TEST = 0x00AB9439, ADDR_WHEELS_TEST = 0x00ABCEFB;
static const BYTE BYTES_LAYER_5C[] = {0xB8, 0x5C, 0x00, 0x00, 0x00};                     // mov eax, 0x5C
static const BYTE BYTES_LAYER_55[] = {0xB8, 0x55, 0x00, 0x00, 0x00};                     // mov eax, 0x55
static const DWORD VEH_INFO = 0xBF4, VEH_NAME_LEN = 0x18;

static std::vector<std::string> g_Crushers;          // lower-case vehicle names, from the loader
static std::set<DWORD> g_Logged;                     // vehicle infos already logged
static SafetyHookMid g_ChassisHook, g_PartsHook, g_WheelsHook, g_WheelsAgainHook;

static bool IsCrusher(DWORD vehicle)
{
    if (!vehicle || g_Crushers.empty()) return false;
    DWORD info = *(DWORD*)(vehicle + VEH_INFO);
    if (!info) return false;
    const char* name = (const char*)info;
    for (auto& c : g_Crushers)
        if (_strnicmp(name, c.c_str(), VEH_NAME_LEN) == 0 && (c.size() >= VEH_NAME_LEN || name[c.size()] == 0))
        {
            if (g_Logged.insert(info).second)
                Log("chassis crush: %s gets the tank collision layers (crushes cars)", c.c_str());
            return true;
        }
    return false;
}

static void ChassisLayer(SafetyHookContext& ctx)
{
    if ((ctx.eax == 0x5E || ctx.eax == 0x3E) && IsCrusher(*(DWORD*)(ctx.esp + 0x18))) ctx.eax = 0x5C;
}

static void PartsLayer(SafetyHookContext& ctx)
{
    if ((ctx.eax == 0x67 || ctx.eax == 0x71) && IsCrusher(ctx.ebp)) ctx.eax = 0x5C;
}

static void WheelsLayer(SafetyHookContext& ctx)
{
    if (ctx.eax == 0x54 && IsCrusher(ctx.ebp)) ctx.eax = 0x55;
}

static void WheelsAgain(SafetyHookContext& ctx)
{
    if ((ctx.eax & 0xFF) != 0 || !IsCrusher(ctx.esi)) return;
    ctx.eax |= 1;
    static int logged;
    if ((ctx.ebx & 0xFF) != 0 && logged < 10)      // ebx = on
    {
        logged++;
        Log("chassis crush: collision of %.24s is back on, it keeps the tank wheels", (const char*)*(DWORD*)(ctx.esi + VEH_INFO));
    }
}

void SetCrushers(const std::vector<std::string>& names)
{
    g_Crushers = names;
    std::string list;
    for (auto& n : g_Crushers) list += (list.empty() ? "" : ", ") + n;
    Log("chassis crush: %u vehicle(s) crush cars like tanks (Chassis_Can_Crush)%s%s",
        (unsigned)g_Crushers.size(), list.empty() ? "" : ": ", list.c_str());
}

void InstallChassisCrush()
{
    if (!Matches(ADDR_CHASSIS_LAYER, BYTES_CHASSIS_LAYER, sizeof BYTES_CHASSIS_LAYER) ||
        !Matches(ADDR_PARTS_LAYER, BYTES_PARTS_LAYER, sizeof BYTES_PARTS_LAYER) ||
        !Matches(ADDR_WHEELS_LAYER, BYTES_WHEELS_LAYER, sizeof BYTES_WHEELS_LAYER) ||
        !Matches(ADDR_WHEELS_AGAIN, BYTES_WHEELS_AGAIN, sizeof BYTES_WHEELS_AGAIN) ||
        !Matches(ADDR_CHASSIS_TEST, BYTES_LAYER_5C, sizeof BYTES_LAYER_5C) ||
        !Matches(ADDR_PARTS_TEST, BYTES_LAYER_5C, sizeof BYTES_LAYER_5C) ||
        !Matches(ADDR_WHEELS_TEST, BYTES_LAYER_55, sizeof BYTES_LAYER_55))
    {
        Log("  chassis crush: unexpected bytes at the collision layer sites -- not installed");
        return;
    }
    auto a = safetyhook::MidHook::create((void*)ADDR_CHASSIS_LAYER, ChassisLayer);
    auto b = safetyhook::MidHook::create((void*)ADDR_PARTS_LAYER, PartsLayer);
    auto c = safetyhook::MidHook::create((void*)ADDR_WHEELS_LAYER, WheelsLayer);
    auto d = safetyhook::MidHook::create((void*)ADDR_WHEELS_AGAIN, WheelsAgain);
    if (!a || !b || !c || !d)
    {
        Log("  chassis crush: hook failed (0x%08X %s, 0x%08X %s, 0x%08X %s, 0x%08X %s) -- not installed",
            ADDR_CHASSIS_LAYER, a ? "ok" : "FAILED", ADDR_PARTS_LAYER, b ? "ok" : "FAILED", ADDR_WHEELS_LAYER, c ? "ok" : "FAILED",
            ADDR_WHEELS_AGAIN, d ? "ok" : "FAILED");
        return;                     // the created ones are removed when they go out of scope
    }
    g_ChassisHook = std::move(*a);
    g_PartsHook = std::move(*b);
    g_WheelsHook = std::move(*c);
    g_WheelsAgainHook = std::move(*d);
    Log("  chassis crush: collision layer hooks installed");
}
