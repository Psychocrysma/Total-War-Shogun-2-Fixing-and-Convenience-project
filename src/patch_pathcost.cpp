// Path search costs on campaign maps whose movement grid is not 2.0 units (enlarged maps).
//
// The step cost of every campaign path search is FUN_1077ec90 (thiscall, ret 0xC; called by the A* variants
// FUN_10717660 / 10717a00 / 10717da0 / 10718140 / ... and by the range flood FUN_1071b100). It prices three
// kinds of step differently:
//   - an ordinary step between two cells:  F + F, times the direction weight (1 or 1.4142)  [0x1077ef92:
//     fld F; fadd st0,st0; fmul table 0x1161721c]. The "2" is the cell size of CA's maps, hard-coded.
//   - the first step (from the unit's own position to the next cell's centre): the true distance times F
//     [0x1077ed8e.. and 0x1077eddd..: (dx*dx + dy*dy) * 2^-40, sqrt].
//   - the last step (from a cell's centre to the clicked point): a formula in the true offsets,
//     (M-m)*F + m*(f1*(1.5*sqrt2 - M/sqrt2) + f2*(m-1)/sqrt2), M/m the larger/smaller of |dx|,|dy|
//     [0x1077ee94..]. Its constants only approximate a distance while the offsets stay within about 3 units,
//     which is what a 2.0-unit grid gives.
// On a 4.0-unit grid (Expanded Japan 200% map) the ordinary steps still cost 2 per cell, so the first and
// last steps are priced at twice the rate of everything in between, and the last-step formula leaves its
// range (offsets up to 6 units: e.g. M=6, m=3 costs 0.9 instead of 6.7). The search then prefers routes
// that begin and end "cheaply" over short ones: wide arcs before the destination, first steps in the wrong
// direction, detours to touch a neighbouring cell.
//
// The fix prices the first and last steps in the same unit as the ordinary ones: their offsets are scaled by
// 2.0 / cell size before the engine's own formulas run, so the search behaves as it does on a 2.0-unit grid.
//   - first step: the two "mulss xmm0, [2^-40]" (0x1077edb4, 0x1077ee03) read our constant 2^-40 * k^2;
//   - last step: the call at 0x1077ee69 (FUN_107b5420(dir, &offset), cdecl, picks the direction class from
//     the signs of the offsets only) goes through a stub that scales offset[0..1] by k first; the engine then
//     reads the scaled offsets from the same stack slots.
// Short searches keep the game's own prices (0.9.1): a search through FUN_1080a700 whose two points are less
// than one movement cell apart has no route to choose, but the engine relies on its exact shape. After a won
// castle battle the attacker's "walk into the castle" (FUN_10867e80 -> FUN_1080c5e0 -> FUN_1080a700, about
// 1.5 units) must start with a zero-length leg: the move then counts as arrived at once and the occupation
// step runs. Re-priced, the search could pick a route through another cell edge (Totomi, Ii vs Asahina): the
// army then walks, meets the castle again on the way, and the engine starts a battle at a castle that has no
// garrison army (the AI attacks again and again; without a guard it crashes at empire.retail+0x6A1523).
// FUN_1080a700's entry and exit are hooked: a search shorter than one cell runs with k = 1.
// k = 1 on CA's maps (2.0-unit grid): every value is unchanged bit for bit. The cell size comes from the
// movement-grid constructor hook of patch_movecell.cpp (PathCost_OnCell). Addresses: empire.retail.dll,
// May 2023 build; every site's bytes are checked before anything is written.
#include "common.h"
#include "shaku/hook.h"
#include "shaku/gamemem.h"
#include <cmath>
#include <cstring>

namespace {

constexpr uint32_t RVA_SQ_CONST   = 0x01602664;   // float 2^-40
constexpr uint32_t RVA_MUL1       = 0x0077EDB4;   // F3 0F 59 05 <abs32>
constexpr uint32_t RVA_MUL2       = 0x0077EE03;
constexpr uint32_t RVA_CALL       = 0x0077EE69;   // E8 <rel32> -> FUN_107b5420
constexpr uint32_t RVA_DIRCLASS   = 0x007B5420;

typedef uint32_t (__cdecl* DirClassFn)(uint32_t dir, int* offset);
DirClassFn o_DirClass = nullptr;
float g_sqConst = 9.094947017729282e-13f;   // 2^-40 * k^2
volatile float g_k = 1.0f;        // the k the step-cost sites use now
volatile float g_kMap = 1.0f;     // the map's k (2.0 / cell)
float g_cellUnits = 2.0f;         // the movement cell, map units
// short-search guard: FUN_1080a700 entry / exit (thiscall, RET 0x28; start = stack args 3-4, end = 6-7, fixed 1/2^20)
enum { S_ENTRY = 0, S_EXIT, S_COUNT };
const HookDef kSearch[S_COUNT] = {
    { "FUN_1080a700", "path search between two points (entry)", 0x0080A700, 6, { 0x81, 0xEC, 0x84, 0x00, 0x00, 0x00 }, -1, false },
    { "FUN_1080a700+0x3A2", "path search between two points (exit)", 0x0080AAA2, 6, { 0x81, 0xC4, 0x84, 0x00, 0x00, 0x00 }, -1, false },
};
HookSlot g_searchSlots[S_COUNT];
float g_kStack[16]; int g_depth = 0;
volatile LONG g_shortSearches = 0;
void SetK(float k) { g_k = k; g_sqConst = 9.094947017729282e-13f * k * k; }
volatile LONG g_scaled = 0;

uint32_t __cdecl my_DirClass(uint32_t dir, int* offset) {
    float k = g_k;
    if (k != 1.0f) {
        offset[0] = static_cast<int>(std::lround(offset[0] * static_cast<double>(k)));
        offset[1] = static_cast<int>(std::lround(offset[1] * static_cast<double>(k)));
        InterlockedIncrement(&g_scaled);
    }
    return o_DirClass(dir, offset);
}

bool g_installed = false;

} // namespace

extern "C" void __stdcall pathcost_OnSearchIn(const uint8_t* ctx) {
    const int32_t* a = reinterpret_cast<const int32_t*>(ctx + 0x28);   // a[0] = first stack argument
    float k = g_k;
    if (g_depth < 16) g_kStack[g_depth] = k;
    g_depth++;
    if (g_kMap == 1.0f) return;
    double dx = (static_cast<double>(a[2]) - a[5]) / 1048576.0, dy = (static_cast<double>(a[3]) - a[6]) / 1048576.0;
    if (dx * dx + dy * dy < static_cast<double>(g_cellUnits) * g_cellUnits) {
        if (k != 1.0f) SetK(1.0f);
        InterlockedIncrement(&g_shortSearches);
    } else if (k != g_kMap) SetK(g_kMap);
}
extern "C" void __stdcall pathcost_OnSearchOut(const uint8_t*) {
    if (g_depth <= 0) return;
    g_depth--;
    if (g_depth < 16 && g_kStack[g_depth] != g_k) SetK(g_kStack[g_depth]);
}
extern "C" uint8_t* pathcost_SearchTramps[S_COUNT];
uint8_t* pathcost_SearchTramps[S_COUNT] = {};
HOOK_DETOUR(pathcost_S0, pathcost_OnSearchIn, pathcost_SearchTramps, 0)
HOOK_DETOUR(pathcost_S1, pathcost_OnSearchOut, pathcost_SearchTramps, 1)
static const HookDetour g_searchDetours[S_COUNT] = { pathcost_S0, pathcost_S1 };
static bool g_searchGuard = false;

void PathCost_OnCell(uint32_t cellFixed) {
    if (!g_installed || cellFixed == 0) return;
    float k = 2097152.0f / static_cast<float>(cellFixed);     // 2.0 / cell
    if (k == g_kMap) return;
    g_kMap = k; g_cellUnits = static_cast<float>(cellFixed / 1048576.0);
    SetK(k);
    Log("path_cost_cell_scale: movement grid has %.4f-unit cells; first and last path steps priced at x%.4f (2.0 / cell); searches shorter than one cell keep the game's prices%s",
        cellFixed / 1048576.0, k, g_searchGuard ? "" : " - NOT: the short-search guard is not installed");
}

float PathCost_Scale() { return g_installed ? g_k : 1.0f; }
long PathCost_ShortSearches() { return g_shortSearches; }
// build 28 diagnostic (trade_ai_guard's occupation experiment): the game's own prices for one query, then back
float PathCost_Suspend() { float k = g_k; SetK(1.0f); return k; }
void PathCost_Resume(float k) { SetK(k); }

void PatchPathCost_Install() {
    if (!g_cfg.path_cost_cell_scale) { Log("path_cost_cell_scale: off"); return; }
    if (!g_engine.knownBuild && !g_cfg.allow_unknown_build) { Log("path_cost_cell_scale: skipped, engine build not verified"); return; }
    uint8_t* base = reinterpret_cast<uint8_t*>(g_engine.base);
    // The sites are read as instructions, not compared with fixed bytes: the operand of the two mulss is an
    // absolute address (it moves with the DLL's load address) and the call may already go through another hook.
    uint8_t m1[8], m2[8], cl[5];
    memcpy(m1, base + RVA_MUL1, 8); memcpy(m2, base + RVA_MUL2, 8); memcpy(cl, base + RVA_CALL, 5);
    uint32_t op1, op2; int32_t rel;
    memcpy(&op1, m1 + 4, 4); memcpy(&op2, m2 + 4, 4); memcpy(&rel, cl + 1, 4);
    uint32_t expect = static_cast<uint32_t>(g_engine.base) + RVA_SQ_CONST;
    uint32_t target = static_cast<uint32_t>(g_engine.base) + RVA_CALL + 5 + static_cast<uint32_t>(rel);
    Log("path_cost_cell_scale: sites: %02X %02X %02X %02X -> %08X | %02X %02X %02X %02X -> %08X | %02X -> %08X (expected F3 0F 59 05 -> %08X twice, E8 -> %08X; engine base %08X)",
        m1[0], m1[1], m1[2], m1[3], op1, m2[0], m2[1], m2[2], m2[3], op2, cl[0], target, expect,
        static_cast<uint32_t>(g_engine.base) + RVA_DIRCLASS, static_cast<uint32_t>(g_engine.base));
    const uint8_t mulss[4] = { 0xF3, 0x0F, 0x59, 0x05 };
    MEMORY_BASIC_INFORMATION mbi;
    bool opOk = op1 == op2 && VirtualQuery(reinterpret_cast<void*>(static_cast<uintptr_t>(op1)), &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT
                && !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD));
    float c = 0; if (opOk) memcpy(&c, reinterpret_cast<void*>(static_cast<uintptr_t>(op1)), 4);
    uint32_t cbits = 0; memcpy(&cbits, &c, 4);
    bool tgtOk = VirtualQuery(reinterpret_cast<void*>(static_cast<uintptr_t>(target)), &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT
                 && (mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
    if (memcmp(m1, mulss, 4) || memcmp(m2, mulss, 4) || cl[0] != 0xE8 || !opOk || cbits != 0x2B800000u || !tgtOk) {
        Log("path_cost_cell_scale: the sites are not the expected instructions (constant %08X, operand %s, call target %s); patch NOT applied",
            cbits, opOk ? "ok" : "bad", tgtOk ? "ok" : "bad");
        return;
    }
    o_DirClass = reinterpret_cast<DirClassFn>(static_cast<uintptr_t>(target));
    uint32_t mine = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&g_sqConst));
    int32_t rel2 = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&my_DirClass) - (reinterpret_cast<uintptr_t>(base) + RVA_CALL + 5));
    bool ok = WriteCode(base + RVA_MUL1 + 4, &mine, 4) && WriteCode(base + RVA_MUL2 + 4, &mine, 4) && WriteCode(base + RVA_CALL + 1, &rel2, 4);
    g_installed = ok;
    if (ok) {
        Mem_Init();
        bool sm = true;
        for (int h = 0; h < S_COUNT; h++)
            if (!Hook_SiteMatches(base, kSearch[h])) { Log("path_cost_cell_scale: bytes at RVA 0x%06X (%s) differ; short-search guard NOT installed", kSearch[h].rva, kSearch[h].func); sm = false; break; }
        if (sm && Hook_Prepare(base, kSearch, S_COUNT, nullptr, pathcost_SearchTramps, g_searchSlots)) {
            Hook_Patch(g_searchDetours, g_searchSlots, S_COUNT);
            g_searchGuard = true;
        } else if (sm) Log("path_cost_cell_scale: trampoline memory; short-search guard NOT installed");
    }
    Log("path_cost_cell_scale: %s - path searches price their first and last step by the movement grid's cell size (no change on 2.0-unit grids); searches shorter than one cell keep the game's prices (%s)",
        ok ? "ON" : "WRITE FAILED", g_searchGuard ? "guard installed" : "guard NOT installed");
}
