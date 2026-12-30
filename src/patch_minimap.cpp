// Campaign minimap area for enlarged maps (minimap_area in [patches]).
//
// Two getters on the campaign UI object (the global at 0x11BC8FE4) give the minimap its world rectangle:
//   FUN_11121990(this, float out[2])  centre (x, y)
//   FUN_11121a80(this, float out[2])  size (w, h)
// They place what is drawn on the minimap, camera frame included: the Lua CampaignUI.TheatreMapDimensions
// (0x1114DD67/77) and four more call pairs (0x11066662, 0x110B5401, 0x111B64E1, 0x111ED65F). Clicks do not use
// them: that script calls TheatreMapDimensionsBL, below.
// Unless the flag this+0x10DE is set or the campaign key is "jap_boshin" (Fall of the Samurai), both return a
// fixed area: centre (-22.5, -80), size 540 x 270, i.e. x -292.5..247.5, y -215..55, whatever the map says.
// Fall of the Samurai instead uses the rectangle of a theatre record: [[[this+0xA98]+0xB0]+0x6E8] points to
// a record whose first four floats are x0, y0, x1, y1. Theatre records have that layout: the campaign's
// theatre table ([[[this+0xA98]+8]+0x1494] -> table: count +0x80, records +0x84, 0xA0 bytes each, name
// (wide string) at +0x5C, rectangle at +0) is what CampaignUI.TheatreMapDimensionsBL (0x1114DE10) reads.
//
// This patch wraps both getters. The game's function runs first; then
//   auto  works out the area from the map's own region picture (japan_lookup.tga), see DetectArea below. If that
//         agrees with the game's fixed area, nothing changes; if it agrees with the theatre box, that box is used;
//         otherwise the detected area is used, for icons, camera frame and clicks alike. Only in campaigns for
//         which the game itself answers with the fixed area, so Fall of the Samurai is never touched. When the
//         picture gives no clear answer: the theatre box if it differs from CA's Sengoku box (-305,-240 .. 270,70),
//         else the game's fixed area.
//   on    always the theatre record's rectangle (when valid)
//   x0,y0,x1,y1  this rectangle, for icons and clicks alike, in every campaign (for a map whose theatre box is
//         not what its minimap picture covers). The click part was contributed by another Shogun 2 modder.
//   off   the game's behaviour (the getters are not hooked)
// minimap_debug_log=1 logs, once per campaign, the theatre table (each theatre's name and box) and which
// record the minimap reads, so the first in-game run shows whether that record is the map's theatre box.
#include "common.h"
#include "minimap_fit.h"
#include <cmath>
#include <cstring>
#include <cstdio>
#include <cwchar>

namespace {

constexpr uint32_t RVA_CENTRE = 0x01121990, RVA_SIZE = 0x01121A80;
const uint8_t kHead[] = { 0x56, 0x8B, 0x74, 0x24, 0x08, 0x57 };   // push esi; mov esi,[esp+8]; push edi
const float kCaBox[4] = { -305.0f, -240.0f, 270.0f, 70.0f };

typedef float* (__fastcall *GetterFn)(void* self, void* edx, float* out);
GetterFn o_Centre = nullptr, o_Size = nullptr;

enum Mode { M_OFF, M_AUTO, M_ON, M_FIXED };
Mode g_mode = M_AUTO;
float g_fixed[4] = {};
const void* g_loggedRecord = nullptr;
float g_loggedRect[4] = {};

bool Readable(const void* p, size_t n) {
    MEMORY_BASIC_INFORMATION mbi;
    if (!p || !VirtualQuery(p, &mbi, sizeof(mbi))) return false;
    if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    return reinterpret_cast<const uint8_t*>(p) + n <= reinterpret_cast<const uint8_t*>(mbi.BaseAddress) + mbi.RegionSize;
}
template <class T> bool Get(const void* base, uint32_t off, T* out) {
    const uint8_t* p = static_cast<const uint8_t*>(base) + off;
    if (!base || !Readable(p, sizeof(T))) return false;
    memcpy(out, p, sizeof(T)); return true;
}
bool SaneRect(const float* r) {
    for (int i = 0; i < 4; i++) if (!std::isfinite(r[i]) || std::fabs(r[i]) > 20000.0f) return false;
    return r[2] - r[0] > 10.0f && r[3] - r[1] > 10.0f;
}
bool SameRect(const float* a, const float* b) {
    for (int i = 0; i < 4; i++) if (std::fabs(a[i] - b[i]) > 1.0f) return false;
    return true;
}

// The theatre record the Fall of the Samurai branch reads; null if any step is unreadable.
const float* TheatreRecord(void* self) {
    void* a = nullptr; void* b = nullptr; const float* rec = nullptr;
    if (!Get(self, 0xA98, &a) || !Get(a, 0xB0, &b) || !Get(b, 0x6E8, &rec)) return nullptr;
    if (!rec || !Readable(rec, 16)) return nullptr;
    return rec;
}

void LogTheatres(void* self, const float* used) {
    void* a = nullptr; void* b = nullptr; void* list = nullptr; uint8_t* table = nullptr;
    if (!Get(self, 0xA98, &a) || !Get(a, 8, &b) || !Get(b, 0x1494, &list) || !Get(list, 0, &table)) { Log("minimap_area: theatre table not readable"); return; }
    uint32_t count = 0; uint8_t* recs = nullptr;
    if (!Get(table, 0x80, &count) || !Get(table, 0x84, &recs) || count > 64 || !Readable(recs, count * 0xA0)) { Log("minimap_area: theatre table not readable"); return; }
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t* r = recs + i * 0xA0;
        float box[4]; memcpy(box, r, 16);
        uint32_t len = 0; const wchar_t* text = nullptr; char name[64] = "?";
        if (Get(r, 0x5C, &len) && Get(r, 0x64, &text) && text && len < 60 && Readable(text, len * 2)) {
            for (uint32_t k = 0; k < len; k++) name[k] = text[k] < 128 ? static_cast<char>(text[k]) : '?';
            name[len] = 0;
        }
        Log("minimap_area:   theatre %u \"%s\" box %.1f,%.1f .. %.1f,%.1f%s", i, name, box[0], box[1], box[2], box[3],
            reinterpret_cast<const float*>(r) == used ? "  <- the record the minimap reads" : "");
    }
}

// The area the campaign's minimap picture covers, worked out from what the game keeps in memory for the campaign:
//   theatre record T   +0x78 -> its region picture (japan_lookup.tga: +4 width, +8 height, +0x14 -> one palette index
//                      per pixel, +0x1C palette size, +0x20 -> palette, 4 bytes a colour), read by FUN_108313d0
//   campaign B         +0x1498 -> world; world+0x48 -> region list (+0x10 count, +0x14 -> regions)
//   region             +0x10 -> map data (+0xC type, 0 = land; +0x10 box x0,y0,x1,y1; +0x98 -> its theatre T)
//                      +0x14 -> database row (+0x1C red, green, blue)
// The game matches a region to its palette index the same way (FUN_108cb100 / FUN_108d6370). All only read here.
// CA's pictures cover slightly more than the area the game maps them to; the same margin is taken off.
constexpr double MARGIN_X = 1.0223, MARGIN_Y = 1.02374;
const float kGameArea[4] = { -292.5f, -215.0f, 247.5f, 55.0f };

struct Detected { const void* theatre; const void* picture; const void* regions; uint32_t count; float box[4]; bool ok; float area[4]; };
Detected g_det = {};

bool Near(const float* a, const float* b) {                      // the same area, within 2% of its size
    const float tx = 0.02f * (b[2] - b[0]), ty = 0.02f * (b[3] - b[1]);
    return std::fabs(a[0] - b[0]) <= tx && std::fabs(a[2] - b[2]) <= tx && std::fabs(a[1] - b[1]) <= ty && std::fabs(a[3] - b[3]) <= ty;
}

bool DetectArea(void* self, const float* theatre, float* area) {
    void *a = nullptr, *b = nullptr, *world = nullptr, *list = nullptr, *pic = nullptr; uint8_t** regs = nullptr; uint32_t count = 0;
    if (!theatre || !Get(self, 0xA98, &a) || !Get(a, 8, &b) || !Get(b, 0x1498, &world) || !Get(world, 0x48, &list)
        || !Get(list, 0x10, &count) || !Get(list, 0x14, &regs) || !Get(theatre, 0x78, &pic)) return false;
    if (g_det.theatre == theatre && g_det.picture == pic && g_det.regions == regs && g_det.count == count && memcmp(g_det.box, theatre, 16) == 0) {
        if (g_det.ok) memcpy(area, g_det.area, 16);
        return g_det.ok;
    }
    g_det = { theatre, pic, regs, count, {}, false, {} };
    memcpy(g_det.box, theatre, 16);
    uint32_t w = 0, h = 0, colours = 0; const uint8_t* px = nullptr; const uint8_t* pal = nullptr;
    if (!Get(pic, 4, &w) || !Get(pic, 8, &h) || !Get(pic, 0x14, &px) || !Get(pic, 0x1C, &colours) || !Get(pic, 0x20, &pal)
        || w < 64 || h < 64 || w > 8192 || h > 8192 || colours == 0 || colours > 256 || !Readable(px, w * h) || !Readable(pal, colours * 4)
        || count == 0 || count > 4096 || !Readable(regs, count * 4)) {
        Log("minimap_area: no usable region picture (%u x %u, %u colours, %u regions); area not detected", w, h, colours, count);
        return false;
    }
    std::vector<minimapfit::Region> land;
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *map = nullptr, *row = nullptr, *rgb; const void* its = nullptr; int type = -1; float r[4];
        if (!Get(regs[i], 0x10, &map) || !Get(regs[i], 0x14, &row) || !Get(map, 0xC, &type) || type != 0 || !Get(map, 0x98, &its) || its != theatre) continue;
        rgb = row + 0x1C;
        if (!Readable(map + 0x10, 16) || !Readable(rgb, 3)) continue;
        memcpy(r, map + 0x10, 16);
        int colour = -1;
        for (uint32_t c = 0; c < colours && colour < 0; c++) if (memcmp(pal + c * 4, rgb, 3) == 0) colour = static_cast<int>(c);
        land.push_back({ colour, r[0], r[1], r[2], r[3] });
    }
    const minimapfit::Result f = minimapfit::Fit(px, static_cast<int>(w), static_cast<int>(h), land);
    const double cx = (f.box[0] + f.box[2]) / 2, cy = (f.box[1] + f.box[3]) / 2;
    const double hw = (f.box[2] - f.box[0]) / 2 / MARGIN_X, hh = (f.box[3] - f.box[1]) / 2 / MARGIN_Y;
    const float got[4] = { float(cx - hw), float(cy - hh), float(cx + hw), float(cy + hh) };
    g_det.ok = f.ok && SaneRect(got);
    Log("minimap_area: region picture %u x %u, %d of %u land regions found, %.0f%% line up (within %.1f / %.1f units): %s %.1f,%.1f .. %.1f,%.1f",
        w, h, f.regions, static_cast<uint32_t>(land.size()), f.inliers * 100, f.rmsX, f.rmsY, g_det.ok ? "it covers" : f.ok ? "not a usable area" : f.why, got[0], got[1], got[2], got[3]);
    if (g_det.ok) { memcpy(g_det.area, got, 16); memcpy(area, got, 16); }
    return g_det.ok;
}

// The rectangle the minimap should use, or false to keep the game's answer. gameFixed: the game's own answer is its
// fixed Sengoku area (false in Fall of the Samurai, which already uses the theatre box).
bool Wanted(void* self, bool gameFixed, float* rect) {
    const float* rec = TheatreRecord(self);
    float r[4] = {}, det[4] = {};
    bool ok = rec != nullptr;
    if (ok) memcpy(r, rec, 16);
    ok = ok && SaneRect(r);
    bool use = ok && (g_mode == M_ON || !SameRect(r, kCaBox)), sure = false;
    const char* what = "theatre box";
    if (ok && g_mode == M_AUTO && gameFixed && DetectArea(self, rec, det)) {
        sure = true;
        if (Near(det, kGameArea)) use = false;
        else if (Near(det, r)) use = true;
        else { use = true; memcpy(r, det, 16); what = "area of the map's own minimap picture"; }
    }
    if (rec != g_loggedRecord || (ok && !SameRect(r, g_loggedRect))) {
        g_loggedRecord = rec; if (ok) memcpy(g_loggedRect, r, 16);
        if (!rec) Log("minimap_area: no theatre record; the game's fixed area is kept");
        else if (!ok) Log("minimap_area: theatre record %p holds %g,%g .. %g,%g, not a usable box; the game's fixed area is kept", rec, r[0], r[1], r[2], r[3]);
        else if (!gameFixed && g_mode == M_AUTO) Log("minimap_area: this campaign already follows its theatre box %.1f,%.1f .. %.1f,%.1f", r[0], r[1], r[2], r[3]);
        else if (use) Log("minimap_area: using the %s %.1f,%.1f .. %.1f,%.1f instead of the game's fixed -292.5,-215 .. 247.5,55", what, r[0], r[1], r[2], r[3]);
        else Log("minimap_area: %s, left as is (theatre box %.1f,%.1f .. %.1f,%.1f)", sure ? "the game's fixed area is right for this map's picture" : "the game's fixed area is kept", r[0], r[1], r[2], r[3]);
        if (g_cfg.minimap_debug_log) LogTheatres(self, rec);
    }
    if (use) memcpy(rect, r, 16);
    return use;
}

// Everything above runs once per quarter second at most, not on every request.
struct Answer { void* self; DWORD tick; bool use; float rect[4]; };
Answer g_answer = {};

bool Area(void* self, float* rect) {
    if (g_mode == M_FIXED) { memcpy(rect, g_fixed, 16); return true; }
    const DWORD now = GetTickCount();
    if (g_answer.self != self || now - g_answer.tick >= 250) {
        float c[2] = {}, s[2] = {};
        o_Centre(self, nullptr, c); o_Size(self, nullptr, s);
        const bool gameFixed = c[0] == -22.5f && c[1] == -80.0f && s[0] == 540.0f && s[1] == 270.0f;
        Answer a = { self, now, false, {} };
        a.use = Wanted(self, gameFixed, a.rect);
        g_answer = a;
    }
    if (g_answer.use) memcpy(rect, g_answer.rect, 16);
    return g_answer.use;
}

float* __fastcall my_Centre(void* self, void* edx, float* out) {
    float* r = o_Centre(self, edx, out);
    float box[4];
    if (out && Area(self, box)) { out[0] = box[0] + (box[2] - box[0]) * 0.5f; out[1] = box[1] + (box[3] - box[1]) * 0.5f; }
    return r;
}
float* __fastcall my_Size(void* self, void* edx, float* out) {
    float* r = o_Size(self, edx, out);
    float box[4];
    if (out && Area(self, box)) { out[0] = box[2] - box[0]; out[1] = box[3] - box[1]; }
    return r;
}

bool ParseMode() {
    const std::wstring& v = g_cfg.minimap_area;
    if (v.empty() || v == L"auto") { g_mode = M_AUTO; return true; }
    if (v == L"off" || v == L"0") { g_mode = M_OFF; return true; }
    if (v == L"on" || v == L"1" || v == L"theatre") { g_mode = M_ON; return true; }
    float f[4];
    if (swscanf(v.c_str(), L"%f , %f , %f , %f", &f[0], &f[1], &f[2], &f[3]) == 4 && SaneRect(f)) { memcpy(g_fixed, f, 16); g_mode = M_FIXED; return true; }
    return false;
}

// Clicks get the area from CampaignUI.TheatreMapDimensionsBL (FUN_1114DE10), which reads the theatre
// record and not the two getters. Its one record lookup (the call at 0x1114DE64) goes through here and gets
// a copy of the record with the area the icons use (set by hand or detected). The real record is never written.
constexpr uint32_t RVA_CLICK_CALL = 0x0114DE64, RVA_FIND_THEATRE = 0x008EEF50, RVA_CAMPAIGN_UI = 0x01BC8FE4;
typedef void* (__fastcall *FindTheatreFn)(void* list, void* edx, void* name);
FindTheatreFn o_FindTheatre = nullptr;

void* __fastcall my_FindTheatre(void* list, void* edx, void* name) {
    static uint8_t copy[0xA0];                                  // one theatre record; the caller reads it at once
    void* rec = o_FindTheatre(list, edx, name);
    if (!rec || !Readable(rec, sizeof(copy))) return rec;
    float box[4];
    void* self = *reinterpret_cast<void**>(g_engine.base + RVA_CAMPAIGN_UI);    // the caller has just used it too
    if (g_mode != M_FIXED && (!self || TheatreRecord(self) != rec)) return rec;
    if (!Area(self, box)) return rec;
    memcpy(copy, rec, sizeof(copy));
    memcpy(copy, box, 16);                                      // x0, y0, x1, y1
    return copy;
}

bool InstallClickArea(uint8_t* base) {
    uint8_t* call = base + RVA_CLICK_CALL;
    int32_t rel; memcpy(&rel, call + 1, 4);
    if (call[0] != 0xE8 || call + 5 + rel != base + RVA_FIND_THEATRE) return false;
    o_FindTheatre = reinterpret_cast<FindTheatreFn>(base + RVA_FIND_THEATRE);
    rel = static_cast<int32_t>(reinterpret_cast<uint8_t*>(my_FindTheatre) - (call + 5));
    return WriteCode(call + 1, &rel, 4);
}

} // namespace

void PatchMinimap_Install() {
    if (!ParseMode()) { Log("minimap_area: value not understood (auto, on, off or x0,y0,x1,y1); off"); return; }
    if (g_mode == M_OFF) { Log("minimap_area: off (the game's fixed Sengoku minimap area)"); return; }
    if (!g_engine.knownBuild) { Log("minimap_area: skipped, engine build not verified"); return; }
    uint8_t* base = reinterpret_cast<uint8_t*>(g_engine.base);
    if (memcmp(base + RVA_CENTRE, kHead, sizeof(kHead)) || memcmp(base + RVA_SIZE, kHead, sizeof(kHead))) { Log("minimap_area: getter bytes differ; NOT applied"); return; }
    o_Centre = reinterpret_cast<GetterFn>(InstallDetour(base + RVA_CENTRE, reinterpret_cast<void*>(my_Centre), sizeof(kHead)));
    o_Size   = reinterpret_cast<GetterFn>(InstallDetour(base + RVA_SIZE,   reinterpret_cast<void*>(my_Size),   sizeof(kHead)));
    if (g_mode != M_ON && o_Centre && o_Size && !InstallClickArea(base)) Log("minimap_area: click lookup bytes differ; clicks keep the theatre box");
    if (g_mode == M_FIXED)
        Log("minimap_area: %s - the minimap uses %.1f,%.1f .. %.1f,%.1f from tws2fix.ini", (o_Centre && o_Size) ? "on" : "FAILED", g_fixed[0], g_fixed[1], g_fixed[2], g_fixed[3]);
    else
        Log("minimap_area: %s (%s) - %s", (o_Centre && o_Size) ? "on" : "FAILED", g_mode == M_AUTO ? "auto" : "on",
            g_mode == M_AUTO ? "the area is worked out from the map's own minimap picture" : "the minimap follows the map's theatre box");
}
