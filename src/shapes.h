#pragma once
// Pure geometry for the visualizer (no SDL), so it can be unit tested.
#include <vector>

enum class BaseShape { Circle = 0, Curved = 1, Flat = 2 };
enum class PulseStyle { Curve = 0, Bars = 1, Fuzzy = 2 };

// A point on the base band plus its outward unit normal (direction pulses grow).
struct PathPoint {
    float x, y;
    float nx, ny;
};

// Everything needed to place the base band inside a drawing area.
struct BaseLayout {
    BaseShape shape = BaseShape::Circle;
    float cx = 0, cy = 0;     // circle / arc centre
    float radius = 0;         // circle / arc radius
    float halfAngle = 0;      // arc: half the swept angle (radians)
    float x0 = 0, x1 = 0;     // flat: left / right ends
    float baseY = 0;          // flat: baseline height
    float maxDisplacement = 0;  // how far a full-volume pulse reaches
};

// bassPulse (0..1) makes the circle breathe with the low end.
BaseLayout makeLayout(BaseShape shape, float x, float y, float w, float h, float bassPulse);

// t in [0,1] walks along the band (left->right, or clockwise from the top).
PathPoint basePoint(const BaseLayout& L, float t);

// True when the band is a closed loop (the circle).
inline bool isClosed(BaseShape s) { return s == BaseShape::Circle; }

// Maps a band position t to a spectrum position u in [0,1] (0 = bass).
// The circle mirrors the spectrum so both halves meet seamlessly.
float spectrumCoord(BaseShape shape, float t);

// Smooth (Catmull-Rom) value of the bar levels at spectrum position u in [0,1].
float spectrumAt(const std::vector<float>& levels, float u);
