// End-turn crash: an AI clan weighs a trade agreement with a faction that has just been destroyed.
//
// The AI's trade behaviour (CAI_BDI_DESIRE_TRADE_BEHAVIOUR, FUN_109e2ed0) goes through its possible partners
// and asks two questions about each: is our attitude to it at least 0.25 (FUN_10b18a20), or else between
// -0.25 and 0.25 (FUN_10b25870)? Both find the partner in the clan's attitude table with FUN_10b21440
// (table+0x104 count, +0x108 array of 12-byte entries: key at +4, attitude at +8), which returns NULL when
// the faction has no entry, and both hand that straight to the getter FUN_10288e80 (fld [ecx+8]). For a
// faction destroyed during the turn the entry is missing: access violation reading 0x00000008 at 0x10288E80.
//
// The fix tests the result where it is used: no entry, no such attitude, so both functions answer "no" through
// their own exits and the AI goes on to the next partner. The call to the getter (a plain load) is folded into
// the freed bytes, so the length is the same and nothing relocated is touched. FUN_10b25870's second lookup
// repeats the first with the same table and key, so it only runs when the entry exists.
//
// Found, traced and reported with this byte patch by a Shogun 2 modder (4 crashes out of 4 from one save).
// Checked against the engine's code and under Wine (test/trade_crash_check.cpp). Some 27 other places use
// FUN_10b21440's result unchecked; no crash is known from them and they are left alone.
// Always on: there is no tws2fix.ini key, since the only thing it changes is a crash.
// Addresses are for empire.retail.dll of the May 2023 build; all bytes are checked first, both sites or none.
#include "common.h"
#include <cstring>

namespace {

struct Site {
    uint32_t rva; size_t len; uint8_t oldBytes[17]; uint8_t newBytes[17];
    uint32_t exitRva; size_t exitLen; uint8_t exitBytes[6];     // where the new je goes
};

const Site kSites[] = {
    // FUN_10b18a20: mov ecx,eax; call getter; fstp [esp]; movss xmm0,[esp]
    //            -> test eax,eax; je exit (al is 0 there); movss xmm0,[eax+8]; nop
    { 0x00B18A2C, 15,
      { 0x8B,0xC8, 0xE8,0x4D,0x04,0x77,0xFF, 0xD9,0x1C,0x24, 0xF3,0x0F,0x10,0x04,0x24 },
      { 0x85,0xC0, 0x74,0x15, 0xF3,0x0F,0x10,0x40,0x08, 0x66,0x0F,0x1F,0x44,0x00,0x00 },
      0x00B18A45, 2, { 0x59, 0xC3 } },                          // pop ecx; ret
    // FUN_10b25870: mov ecx,eax; call getter; fstp [esp+8]; movss xmm0,[esp+8]
    //            -> test eax,eax; je exit; movss xmm0,[eax+8]; nop
    { 0x00B25881, 17,
      { 0x8B,0xC8, 0xE8,0xF8,0x35,0x76,0xFF, 0xD9,0x5C,0x24,0x08, 0xF3,0x0F,0x10,0x44,0x24,0x08 },
      { 0x85,0xC0, 0x74,0x3E, 0xF3,0x0F,0x10,0x40,0x08, 0x0F,0x1F,0x84,0x00,0x00,0x00,0x00,0x00 },
      0x00B258C3, 6, { 0x5F, 0x32,0xC0, 0x5E, 0x59, 0xC3 } },   // pop edi; xor al,al; pop esi; pop ecx; ret
};

} // namespace

void PatchTradeCrash_Install() {
    if (!g_engine.knownBuild && !g_cfg.allow_unknown_build) { Log("trade_crash_fix: skipped, engine build not verified"); return; }
    uint8_t* base = reinterpret_cast<uint8_t*>(g_engine.base);
    int done = 0;
    for (const Site& s : kSites) {
        if (memcmp(base + s.rva, s.newBytes, s.len) == 0) { done++; continue; }
        if (memcmp(base + s.rva, s.oldBytes, s.len) != 0 || memcmp(base + s.exitRva, s.exitBytes, s.exitLen) != 0) {
            Log("trade_crash_fix: bytes at RVA 0x%08X differ; patch NOT applied", s.rva);
            return;
        }
    }
    if (done == 2) { Log("trade_crash_fix: already in place"); return; }
    int ok = 0;
    for (const Site& s : kSites) if (WriteCode(base + s.rva, s.newBytes, s.len)) ok++;
    Log("trade_crash_fix: %s - the AI's trade checks answer no for a faction missing from the attitude table (just destroyed)",
        ok == 2 ? "ON" : "FAILED (write)");
}
