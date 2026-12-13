// SPDX-License-Identifier: MIT
//
// The panel's lettering: a wide, square stroke font with rounded corners, after the print on 80s synth panels. Each
// glyph is a few polylines on a grid 4 units high; the corners are rounded and the strokes drawn anti-aliased from
// their distance, so the letters stay smooth at any size. x is squeezed like the round shapes (gfx::circleX), so the
// letters keep their shape on the SP-16's wide pixels.
#pragma once

#include "canvas.h"

namespace tpl::panel
{

// Horizontal stripes cut into the letters below a line: for the logo.
struct Stripes
{
    float from = 1e9f; // y where the stripes start; above it the letters are solid
    float period = 3.0f, on = 1.7f;
};

// The width of s in pixels at cap height h.
float textWidth(const char* s, float h, float gap = 1.35f);
// Draws s centred on (cx, cy). weight: the stroke as a share of h.
void text(Canvas& c, const char* s, float cx, float cy, float h, uint32_t argb, float weight = 0.27f,
          float gap = 1.35f, const Stripes* stripes = nullptr);

} // namespace tpl::panel
