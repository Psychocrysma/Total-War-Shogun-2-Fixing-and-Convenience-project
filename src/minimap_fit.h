// Works out which part of the campaign map a minimap picture shows (used by patch_minimap.cpp, no engine code).
//
// The region picture (japan_lookup.tga) paints every land region in its own palette colour, and the map file gives
// every region's bounding box in map units. The same region's box in pixels against its box in map units is a
// straight line per axis: a robust fit over all regions gives the map area the picture covers.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace minimapfit {

struct Region { int colour; float x0, y0, x1, y1; };        // palette index, box in map units
struct Result { bool ok; const char* why; int regions; float inliers, rmsX, rmsY; double box[4]; };

inline double Median(std::vector<double>& v) {
    size_t n = v.size() / 2; std::nth_element(v.begin(), v.begin() + n, v.end()); return v[n];
}

// q = a * p + c, ignoring outliers (islands missing from the picture, regions cut off by its edge).
inline bool Line(const std::vector<double>& p, const std::vector<double>& q, double minGap, double& a, double& c, double& inliers, double& rms) {
    const size_t n = p.size(); std::vector<double> s;
    for (size_t i = 0; i < n; i++) for (size_t j = i + 1; j < n; j++) if (std::fabs(p[i] - p[j]) > minGap) s.push_back((q[i] - q[j]) / (p[i] - p[j]));
    if (s.size() < n) return false;
    a = Median(s);
    std::vector<double> t(n); for (size_t i = 0; i < n; i++) t[i] = q[i] - a * p[i];
    c = Median(t);
    size_t used = 0;
    for (int round = 0; round < 5; round++) {
        for (size_t i = 0; i < n; i++) t[i] = std::fabs(q[i] - a * p[i] - c);
        std::vector<double> u = t; const double limit = 4 * 1.4826 * Median(u) + 1e-3;
        double m = 0, sp = 0, sq = 0, spp = 0, spq = 0, e = 0; used = 0;
        for (size_t i = 0; i < n; i++) if (t[i] <= limit) { m++; sp += p[i]; sq += q[i]; spp += p[i] * p[i]; spq += p[i] * q[i]; e += t[i] * t[i]; used++; }
        const double d = m * spp - sp * sp;
        if (used < 8 || std::fabs(d) < 1e-9) return false;
        a = (m * spq - sp * sq) / d; c = (sq - a * sp) / m; rms = std::sqrt(e / m);
    }
    inliers = double(used) / n;
    return true;
}

// px: w * h palette indices. Rows may run upwards or downwards.
inline Result Fit(const uint8_t* px, int w, int h, const std::vector<Region>& regions) {
    Result r = {}; r.why = "";
    struct B { int n = 0, x0 = 1 << 30, x1 = -1, y0 = 1 << 30, y1 = -1; } b[256];
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        B& k = b[px[size_t(y) * w + x]];
        k.n++; if (x < k.x0) k.x0 = x; if (x > k.x1) k.x1 = x; if (y < k.y0) k.y0 = y; if (y > k.y1) k.y1 = y;
    }
    int uses[256] = {}; for (const Region& g : regions) if (g.colour >= 0 && g.colour < 256) uses[g.colour]++;
    std::vector<double> xp, xq, yp, yUp, yDown;
    for (const Region& g : regions) {
        if (g.colour < 0 || g.colour > 255 || uses[g.colour] != 1) continue;
        const B& k = b[g.colour];
        if (k.n < 30 || !(g.x1 > g.x0) || !(g.y1 > g.y0)) continue;
        r.regions++;
        xp.push_back(k.x0); xq.push_back(g.x0); xp.push_back(k.x1 + 1); xq.push_back(g.x1);
        yp.push_back(k.y0); yUp.push_back(g.y0); yDown.push_back(g.y1); yp.push_back(k.y1 + 1); yUp.push_back(g.y1); yDown.push_back(g.y0);
    }
    if (r.regions < 12) { r.why = "too few regions found in the picture"; return r; }
    double ax, cx, ix, ex, a1, c1, i1, e1, a2, c2, i2, e2;
    if (!Line(xp, xq, w * 0.05, ax, cx, ix, ex)) { r.why = "no fit across"; return r; }
    const bool up = Line(yp, yUp, h * 0.05, a1, c1, i1, e1) && a1 > 0, down = Line(yp, yDown, h * 0.05, a2, c2, i2, e2) && a2 < 0;
    if (!up && !down) { r.why = "no fit upwards"; return r; }
    if (!up || (down && e2 < e1)) { a1 = a2; c1 = c2; i1 = i2; e1 = e2; }
    r.box[0] = cx; r.box[2] = cx + ax * w;
    r.box[1] = std::min(c1, c1 + a1 * h); r.box[3] = std::max(c1, c1 + a1 * h);
    r.inliers = float(std::min(ix, i1)); r.rmsX = float(ex); r.rmsY = float(e1);
    if (ax <= 0) { r.why = "mirrored"; return r; }
    if (r.inliers < 0.75f) { r.why = "too many regions do not line up"; return r; }
    if (ex > 0.01 * (r.box[2] - r.box[0]) || e1 > 0.015 * (r.box[3] - r.box[1])) { r.why = "regions line up too loosely"; return r; }
    r.ok = true; return r;
}

} // namespace minimapfit
