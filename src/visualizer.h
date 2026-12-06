#pragma once
#include <SDL.h>

#include "analyzer.h"
#include "shapes.h"

struct VisSettings {
    BaseShape base = BaseShape::Circle;
    PulseStyle pulse = PulseStyle::Curve;
    bool color = true;  // spectrum gradient vs. monochrome white
};

// Draws the base band and the music-driven pulse into `area` (window coords).
void drawVisualizer(SDL_Renderer* r, const SDL_FRect& area, const Analyzer& an,
                    const VisSettings& settings, float timeSec);
