#include "shapes.h"

#include <algorithm>
#include <cmath>

namespace {
constexpr float kPi = 3.14159265358979f;
}

BaseLayout makeLayout(BaseShape shape, float x, float y, float w, float h, float bassPulse) {
    BaseLayout L;
    L.shape = shape;
    switch (shape) {
        case BaseShape::Circle: {
            float m = std::min(w, h);
            L.cx = x + w * 0.5f;
            L.cy = y + h * 0.5f;
            L.radius = m * 0.21f * (1.f + 0.10f * std::clamp(bassPulse, 0.f, 1.f));
            L.maxDisplacement = m * 0.26f;
            break;
        }
        case BaseShape::Curved: {
            // An arch whose chord spans most of the width and bows upward.
            float chord = w * 0.76f;
            float sag = h * 0.20f;
            L.radius = (chord * chord * 0.25f + sag * sag) / (2.f * sag);
            L.halfAngle = std::asin(std::min(1.f, chord * 0.5f / L.radius));
            float top = y + h * 0.58f;  // highest point of the arch
            L.cx = x + w * 0.5f;
            L.cy = top + L.radius;
            L.maxDisplacement = h * 0.38f;
            break;
        }
        case BaseShape::Flat: {
            float pad = w * 0.04f;
            L.x0 = x + pad;
            L.x1 = x + w - pad;
            L.baseY = y + h * 0.80f;
            L.maxDisplacement = h * 0.66f;
            break;
        }
    }
    return L;
}

PathPoint basePoint(const BaseLayout& L, float t) {
    if (L.shape == BaseShape::Flat)
        return {L.x0 + (L.x1 - L.x0) * t, L.baseY, 0.f, -1.f};

    // Circle and arc share one formula: angle measured clockwise from "up".
    float a = (L.shape == BaseShape::Circle) ? 2.f * kPi * t : -L.halfAngle + 2.f * L.halfAngle * t;
    float s = std::sin(a), c = std::cos(a);
    return {L.cx + L.radius * s, L.cy - L.radius * c, s, -c};
}

float spectrumCoord(BaseShape shape, float t) {
    t = std::clamp(t, 0.f, 1.f);
    if (shape == BaseShape::Circle) return t <= 0.5f ? t * 2.f : (1.f - t) * 2.f;
    return t;
}

float spectrumAt(const std::vector<float>& levels, float u) {
    const int n = int(levels.size());
    if (n == 0) return 0.f;
    if (n == 1) return levels[0];
    float pos = std::clamp(u, 0.f, 1.f) * float(n - 1);
    int i = std::min(int(pos), n - 2);
    float f = pos - float(i);
    auto at = [&](int k) { return levels[std::clamp(k, 0, n - 1)]; };
    float p0 = at(i - 1), p1 = at(i), p2 = at(i + 1), p3 = at(i + 2);
    float v = 0.5f * (2.f * p1 + (-p0 + p2) * f + (2.f * p0 - 5.f * p1 + 4.f * p2 - p3) * f * f +
                      (-p0 + 3.f * p1 - 3.f * p2 + p3) * f * f * f);
    return std::clamp(v, 0.f, 1.f);
}
