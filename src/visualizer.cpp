#include "visualizer.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace {

constexpr float kPi = 3.14159265358979f;

struct Rgb { float r, g, b; };

// Spectrum colour: teal (bass) -> violet -> pink (treble).
Rgb gradient(float u) {
    const Rgb stops[] = {{0.10f, 0.85f, 0.80f}, {0.45f, 0.45f, 1.00f}, {1.00f, 0.35f, 0.70f}};
    u = std::clamp(u, 0.f, 1.f) * 2.f;
    int i = std::min(int(u), 1);
    float f = u - float(i);
    const Rgb& a = stops[i];
    const Rgb& b = stops[i + 1];
    return {a.r + (b.r - a.r) * f, a.g + (b.g - a.g) * f, a.b + (b.b - a.b) * f};
}

SDL_Color makeColor(const VisSettings& s, float u, float brightness, float alpha) {
    Rgb c = s.color ? gradient(u) : Rgb{0.92f, 0.94f, 1.0f};
    auto u8 = [](float v) { return Uint8(std::clamp(v, 0.f, 1.f) * 255.f); };
    return {u8(c.r * brightness), u8(c.g * brightness), u8(c.b * brightness), u8(alpha / 255.f)};
}

SDL_Vertex vert(float x, float y, SDL_Color c) { return {{x, y}, c, {0.f, 0.f}}; }

void quad(std::vector<SDL_Vertex>& v, SDL_Vertex a, SDL_Vertex b, SDL_Vertex c, SDL_Vertex d) {
    v.insert(v.end(), {a, b, c, a, c, d});  // a-b-c-d in order around the quad
}

void flush(SDL_Renderer* r, std::vector<SDL_Vertex>& v, SDL_BlendMode mode) {
    if (v.empty()) return;
    SDL_SetRenderDrawBlendMode(r, mode);
    SDL_RenderGeometry(r, nullptr, v.data(), int(v.size()), nullptr, 0);
    v.clear();
}

// Thick polyline as a strip of quads, one colour per point.
void thickLine(std::vector<SDL_Vertex>& v, const std::vector<SDL_FPoint>& pts,
               const std::vector<SDL_Color>& cols, float thickness, bool closed) {
    const size_t n = pts.size();
    if (n < 2) return;
    auto normalAt = [&](size_t i) {
        size_t prev = (i == 0) ? (closed ? n - 1 : 0) : i - 1;
        size_t next = (i == n - 1) ? (closed ? 0 : n - 1) : i + 1;
        float dx = pts[next].x - pts[prev].x, dy = pts[next].y - pts[prev].y;
        float len = std::max(1e-4f, std::sqrt(dx * dx + dy * dy));
        return SDL_FPoint{-dy / len, dx / len};
    };
    const float h = thickness * 0.5f;
    const size_t segs = closed ? n : n - 1;
    for (size_t i = 0; i < segs; ++i) {
        size_t j = (i + 1) % n;
        SDL_FPoint ni = normalAt(i), nj = normalAt(j);
        quad(v, vert(pts[i].x + ni.x * h, pts[i].y + ni.y * h, cols[i]),
             vert(pts[j].x + nj.x * h, pts[j].y + nj.y * h, cols[j]),
             vert(pts[j].x - nj.x * h, pts[j].y - nj.y * h, cols[j]),
             vert(pts[i].x - ni.x * h, pts[i].y - ni.y * h, cols[i]));
    }
}

// Cheap deterministic hash -> [0,1).
float hash01(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16;
    return float(x & 0xFFFFFF) / float(0x1000000);
}

float pathLength(const BaseLayout& L) {
    switch (L.shape) {
        case BaseShape::Circle: return 2.f * kPi * L.radius;
        case BaseShape::Curved: return 2.f * L.halfAngle * L.radius;
        case BaseShape::Flat: return L.x1 - L.x0;
    }
    return 1.f;
}

void drawBackground(SDL_Renderer* r, const SDL_FRect& a, std::vector<SDL_Vertex>& v) {
    SDL_Color top{14, 12, 28, 255}, bottom{5, 5, 10, 255};
    quad(v, vert(a.x, a.y, top), vert(a.x + a.w, a.y, top), vert(a.x + a.w, a.y + a.h, bottom),
         vert(a.x, a.y + a.h, bottom));
    flush(r, v, SDL_BLENDMODE_NONE);
}

// The band the pulses grow from (plus a soft glowing disc inside the circle).
void drawBase(SDL_Renderer* r, const BaseLayout& L, const VisSettings& s, float bass,
              std::vector<SDL_Vertex>& v) {
    const bool closed = isClosed(L.shape);
    const int n = closed ? 240 : 200;
    std::vector<SDL_FPoint> pts(n);
    std::vector<SDL_Color> cols(n);
    for (int i = 0; i < n; ++i) {
        float t = closed ? float(i) / float(n) : float(i) / float(n - 1);
        PathPoint p = basePoint(L, t);
        pts[i] = {p.x, p.y};
        cols[i] = makeColor(s, spectrumCoord(L.shape, t), 1.f, 150.f);
    }

    if (closed) {  // inner glow that brightens on bass hits
        SDL_Color centre = makeColor(s, 0.1f, 0.6f, 25.f + 70.f * bass);
        SDL_Color edge = makeColor(s, 0.f, 0.3f, 0.f);
        for (int i = 0; i < n; ++i) {
            const SDL_FPoint& a = pts[i];
            const SDL_FPoint& b = pts[(i + 1) % n];
            v.push_back(vert(L.cx, L.cy, centre));
            v.push_back(vert(a.x, a.y, edge));
            v.push_back(vert(b.x, b.y, edge));
        }
        flush(r, v, SDL_BLENDMODE_ADD);
    }
    thickLine(v, pts, cols, 2.f, closed);
    flush(r, v, SDL_BLENDMODE_BLEND);
}

// One smooth curve that swells outward with the spectrum, with a filled glow.
void drawCurve(SDL_Renderer* r, const BaseLayout& L, const Analyzer& an, const VisSettings& s,
               std::vector<SDL_Vertex>& v) {
    const bool closed = isClosed(L.shape);
    const int n = closed ? 360 : 300;

    // Blur neighbouring bars together so the curve flows instead of stepping.
    const auto& lv = an.levels();
    const int bars = int(lv.size());
    std::vector<float> smooth(bars);
    const float kernel[] = {1.f, 3.f, 5.f, 3.f, 1.f};
    for (int b = 0; b < bars; ++b) {
        float sum = 0.f, wsum = 0.f;
        for (int k = -2; k <= 2; ++k) {
            int j = std::clamp(b + k, 0, bars - 1);
            sum += lv[j] * kernel[k + 2];
            wsum += kernel[k + 2];
        }
        smooth[b] = std::max(sum / wsum, lv[b] * 0.85f);  // keep sharp hits visible
    }

    std::vector<SDL_FPoint> base(n), outer(n);
    std::vector<SDL_Color> fillIn(n), fillOut(n), glow(n), core(n);
    for (int i = 0; i < n; ++i) {
        float t = closed ? float(i) / float(n) : float(i) / float(n - 1);
        PathPoint p = basePoint(L, t);
        float u = spectrumCoord(L.shape, t);
        float d = spectrumAt(smooth, u) * L.maxDisplacement;
        base[i] = {p.x, p.y};
        outer[i] = {p.x + p.nx * d, p.y + p.ny * d};
        fillIn[i] = makeColor(s, u, 0.5f, 10.f);
        fillOut[i] = makeColor(s, u, 0.9f, 110.f);
        glow[i] = makeColor(s, u, 1.f, 40.f);
        core[i] = makeColor(s, u, 1.f, 255.f);
    }
    const int segs = closed ? n : n - 1;
    for (int i = 0; i < segs; ++i) {
        int j = (i + 1) % n;
        quad(v, vert(base[i].x, base[i].y, fillIn[i]), vert(base[j].x, base[j].y, fillIn[j]),
             vert(outer[j].x, outer[j].y, fillOut[j]), vert(outer[i].x, outer[i].y, fillOut[i]));
    }
    flush(r, v, SDL_BLENDMODE_ADD);
    thickLine(v, outer, glow, 12.f, closed);
    thickLine(v, outer, glow, 6.f, closed);
    flush(r, v, SDL_BLENDMODE_ADD);
    thickLine(v, outer, core, 2.6f, closed);
    flush(r, v, SDL_BLENDMODE_BLEND);
}

// Bars standing out from the band, with falling peak caps.
void drawBars(SDL_Renderer* r, const BaseLayout& L, const Analyzer& an, const VisSettings& s,
              std::vector<SDL_Vertex>& v) {
    const bool closed = isClosed(L.shape);
    const int count = closed ? an.barCount() * 2 : an.barCount();
    const float slot = pathLength(L) / float(count);
    const float hw = std::max(1.f, slot * 0.36f);  // half bar width
    for (int k = 0; k < count; ++k) {
        float t = (float(k) + 0.5f) / float(count);
        PathPoint p = basePoint(L, t);
        float u = spectrumCoord(L.shape, t);
        float h = std::max(2.f, spectrumAt(an.levels(), u) * L.maxDisplacement);
        float pk = spectrumAt(an.peaks(), u) * L.maxDisplacement;
        float tx = -p.ny * hw, ty = p.nx * hw;  // along the band
        SDL_Color bottom = makeColor(s, u, 0.35f, 255.f), top = makeColor(s, u, 1.f, 255.f);
        quad(v, vert(p.x - tx, p.y - ty, bottom), vert(p.x + tx, p.y + ty, bottom),
             vert(p.x + tx + p.nx * h, p.y + ty + p.ny * h, top),
             vert(p.x - tx + p.nx * h, p.y - ty + p.ny * h, top));

        float c0 = std::max(h, pk) + 4.f, c1 = c0 + 3.f;
        SDL_Color cap = makeColor(s, u, 1.f, 230.f);
        SDL_Color capTop{240, 240, 255, 230};
        quad(v, vert(p.x - tx + p.nx * c0, p.y - ty + p.ny * c0, cap),
             vert(p.x + tx + p.nx * c0, p.y + ty + p.ny * c0, cap),
             vert(p.x + tx + p.nx * c1, p.y + ty + p.ny * c1, capTop),
             vert(p.x - tx + p.nx * c1, p.y - ty + p.ny * c1, capTop));
    }
    flush(r, v, SDL_BLENDMODE_BLEND);
}

// Hundreds of fine, flickering strands - a furry halo driven by the spectrum.
void drawFuzzy(SDL_Renderer* r, const BaseLayout& L, const Analyzer& an, const VisSettings& s,
               float timeSec, std::vector<SDL_Vertex>& v) {
    const bool closed = isClosed(L.shape);
    const int strands = closed ? 1400 : 1100;
    const uint32_t frame = uint32_t(timeSec * 24.f);  // shimmer rate
    for (int k = 0; k < strands; ++k) {
        float t = (float(k) + hash01(uint32_t(k) * 2654435761U)) / float(strands);
        PathPoint p = basePoint(L, t);
        float u = spectrumCoord(L.shape, t);
        float d = spectrumAt(an.levels(), u) * L.maxDisplacement;
        float n = hash01(uint32_t(k) * 7919U + frame * 104729U);
        float len = d * (0.2f + 1.0f * n * n) + 3.f;
        float bend = (hash01(uint32_t(k) * 31337U + frame) - 0.5f) * 0.55f;  // radians
        float cs = std::cos(bend), sn = std::sin(bend);
        float dx = p.nx * cs - p.ny * sn, dy = p.nx * sn + p.ny * cs;
        float wx = -dy * 0.7f, wy = dx * 0.7f;  // strand half-width
        float ex = p.x + dx * len, ey = p.y + dy * len;
        SDL_Color root = makeColor(s, u, 1.f, 150.f), tip = makeColor(s, u, 1.f, 0.f);
        quad(v, vert(p.x - wx, p.y - wy, root), vert(p.x + wx, p.y + wy, root),
             vert(ex + wx, ey + wy, tip), vert(ex - wx, ey - wy, tip));
        if (n > 0.8f) {  // occasional sparkle at the tip
            SDL_Color spark = makeColor(s, u, 1.f, 200.f);
            float sx = ex - dx * 2.f, sy = ey - dy * 2.f;
            quad(v, vert(sx - 1.2f, sy - 1.2f, spark), vert(sx + 1.2f, sy - 1.2f, spark),
                 vert(sx + 1.2f, sy + 1.2f, spark), vert(sx - 1.2f, sy + 1.2f, spark));
        }
    }
    flush(r, v, SDL_BLENDMODE_ADD);
}

}  // namespace

void drawVisualizer(SDL_Renderer* r, const SDL_FRect& area, const Analyzer& an,
                    const VisSettings& settings, float timeSec) {
    static std::vector<SDL_Vertex> v;  // reused every frame
    v.reserve(16384);

    // Low-end energy drives the circle "breathing" and its inner glow.
    float bass = 0.f;
    const int bassBars = std::min(6, an.barCount());
    for (int i = 0; i < bassBars; ++i) bass += an.levels()[i];
    bass = bassBars ? bass / float(bassBars) : 0.f;
    bass = std::clamp((bass - 0.35f) / 0.6f, 0.f, 1.f);

    BaseLayout L = makeLayout(settings.base, area.x, area.y, area.w, area.h, bass);

    drawBackground(r, area, v);
    drawBase(r, L, settings, bass, v);
    switch (settings.pulse) {
        case PulseStyle::Curve: drawCurve(r, L, an, settings, v); break;
        case PulseStyle::Bars: drawBars(r, L, an, settings, v); break;
        case PulseStyle::Fuzzy: drawFuzzy(r, L, an, settings, timeSec, v); break;
    }
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
}
