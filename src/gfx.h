// SPDX-License-Identifier: MIT
//
// Anti-aliased shapes for the page: each pixel is mixed by how much of it the shape covers (from a signed
// distance), so circles and arcs come out round at any size. Angles are in radians, measured clockwise on screen
// from the +x axis (y grows downward).
#pragma once

#include "canvas.h"

namespace tpl::gfx
{

// Colours are 0xAARRGGBB; an alpha below 0xFF draws the shape translucent.

// The shape of a screen pixel: width / height. Round shapes are drawn this much narrower so they look round on a
// panel whose pixels are wider than tall (the SP-16's is, by about 6 %). 1 = square pixels.
void setPixelAspect(float widthOverHeight);
float pixelAspect();
// x scale for a point on a circle: cx + r * cos(a) * circleX()
float circleX();

void disc(Canvas& c, float cx, float cy, float r, uint32_t argb);
// A ring (r = middle radius) from angle a0 to a1 (a1 > a0), with round ends when roundEnds.
void arc(Canvas& c, float cx, float cy, float r, float width, float a0, float a1, uint32_t argb, bool roundEnds = true);
void capsule(Canvas& c, float x0, float y0, float x1, float y1, float width, uint32_t argb);
void roundRect(Canvas& c, float x, float y, float w, float h, float radius, uint32_t argb);
// A rounded rectangle shaded from `top` to `bottom`.
void roundRectV(Canvas& c, float x, float y, float w, float h, float radius, uint32_t top, uint32_t bottom);
// A soft round shadow: alpha (0..1) black inside r - spread, fading to nothing at r + spread.
void shadow(Canvas& c, float cx, float cy, float r, float spread, float alpha);
// Each channel (alpha too) mixed from a to b by t.
uint32_t mix(uint32_t a, uint32_t b, float t);


// The knob scale: 270 degrees from bottom left, clockwise.
constexpr float kKnobStart = 3.14159265f * 0.75f, kKnobSpan = 3.14159265f * 1.5f;
inline float knobAngle(float t)
{
    return kKnobStart + kKnobSpan * t;
}

} // namespace tpl::gfx
