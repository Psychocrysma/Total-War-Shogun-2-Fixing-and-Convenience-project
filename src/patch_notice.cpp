// Mod notices: UI components a mod shows only to players WITHOUT this library are hidden when it runs.
//
// A mod can put a warning on a screen ("install the TWS2 Fixing project: ...") by giving the component a
// name that starts with "tws2fix_hide". The engine asks FUN_10fa0f50 (cdecl, one argument: the component's
// name as the engine's narrow string { uint32 length, uint32 capacity, char* text }, returns bool in AL)
// whether a component must stay hidden: it says yes for the multiplayer chat panels (lobby_chat,
// chat_panel, ...). It is asked when a component is built from its layout (FUN_10f7ea00 reads the visible
// flag into +0xF5, then clears it on a yes) and on every UIComponent::SetVisible (FUN_10f9c360). The
// detour answers yes for names starting with "tws2fix_hide" and leaves every other name to the game.
// Without the library the game never asks about those names, so the notice shows.
// Address and bytes are for empire.retail.dll of the May 2023 build; the entry bytes are checked first.
#include "common.h"
#include <cstring>

namespace {

constexpr uint32_t RVA_IS_HIDDEN = 0x00FA0F50;                         // FUN_10fa0f50
const uint8_t kHead[5] = { 0x56, 0x8B, 0x74, 0x24, 0x08 };             // push esi; mov esi,[esp+8]
const char kPrefix[] = "tws2fix_hide";

struct EngineStringA { uint32_t len; uint32_t cap; const char* text; };

typedef bool (__cdecl* IsHiddenFn)(const EngineStringA* name);
IsHiddenFn o_IsHidden = nullptr;
volatile LONG g_logged = 0;

bool Readable(const void* p, size_t n) {
    MEMORY_BASIC_INFORMATION mbi;
    if (!p || !VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return false;
    if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return false;
    return reinterpret_cast<const uint8_t*>(p) + n <= reinterpret_cast<const uint8_t*>(mbi.BaseAddress) + mbi.RegionSize;
}

bool __cdecl my_IsHidden(const EngineStringA* name) {
    const size_t k = sizeof(kPrefix) - 1;
    if (name && name->len >= k && name->text && name->text[0] == 't' && Readable(name->text, k)
        && memcmp(name->text, kPrefix, k) == 0) {
        if (InterlockedIncrement(&g_logged) <= 5) {
            char buf[64] = {}; for (int i = 0; i < 63 && i < (int)name->len && name->text[i]; i++) buf[i] = name->text[i];
            Log("mod_notice_hide: %s hidden", buf);
        }
        return true;
    }
    return o_IsHidden(name);
}

} // namespace

void PatchNotice_Install() {
    if (!g_cfg.mod_notice_hide) { Log("mod_notice_hide: off"); return; }
    if (!g_engine.knownBuild && !g_cfg.allow_unknown_build) { Log("mod_notice_hide: skipped, engine build not verified"); return; }
    uint8_t* at = reinterpret_cast<uint8_t*>(g_engine.base) + RVA_IS_HIDDEN;
    if (memcmp(at, kHead, sizeof(kHead)) != 0) { Log("mod_notice_hide: bytes at RVA 0x%08X differ; patch NOT applied", RVA_IS_HIDDEN); return; }
    o_IsHidden = reinterpret_cast<IsHiddenFn>(InstallDetour(at, reinterpret_cast<void*>(my_IsHidden), sizeof(kHead)));
    Log("mod_notice_hide: %s - UI components named tws2fix_hide* (a mod's \"install this library\" notice) stay hidden",
        o_IsHidden ? "ON" : "FAILED (detour)");
}
