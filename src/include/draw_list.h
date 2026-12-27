//      _________ __                 __
//      Stratagus - A free fantasy real time strategy game engine
/**@name draw_list.h - What the isometric view drew, for outlines and picking (ALEONAS-TALES-GRAPHICS-PLAN.md O1-O3, D14-D18). */
//
//      (c) Copyright 2026 by the Stratagus project contributors
//
//      This program is free software; you can redistribute it and/or modify
//      it under the terms of the GNU General Public License as published by
//      the Free Software Foundation; only version 2 of the License.
//
//      This program is distributed in the hope that it will be useful,
//      but WITHOUT ANY WARRANTY; without even the implied warranty of
//      MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//      GNU General Public License for more details.
//

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

#include "vec2i.h"

class CGraphic;
class CUnit;

namespace DrawList
{

/// One sprite as drawn: where, which frame, and what role it has for outlines.
struct Item {
	const CUnit *Unit = nullptr;
	const CGraphic *Graphic = nullptr;
	int Frame = 0;
	bool Mirrored = false;
	PixelPos Pos;           ///< screen position of the frame's top left
	PixelSize Size;         ///< frame size
	bool Occluder = false;  ///< D15: hides units behind it (buildings, later canopies, rocks and walls)
	bool Outlined = false;  ///< D14: a mobile unit the player can see now
	int PlayerColor = 0;
	Vec2i Tile{-1, -1};           ///< R9.1: the map tile of an upright (no unit)
	std::function<void()> Redraw; ///< R9.1: repeats exactly the drawing calls of this picture
};

/// A small bitmap, row major.
struct Mask {
	int W = 0;
	int H = 0;
	std::vector<uint8_t> Bits;

	Mask() = default;
	Mask(int w, int h) : W(w), H(h), Bits(static_cast<size_t>(w) * h, 0) {}
	bool At(int x, int y) const { return x >= 0 && y >= 0 && x < W && y < H && Bits[y * W + x] != 0; }
	void Set(int x, int y) { Bits[y * W + x] = 1; }
};

enum : uint8_t { None = 0, Edge = 1, Team = 2 };

/// D16: of the pixels of shape that are covered, the ones at most `width` pixels inside the shape's boundary.
/// The outermost ring is the dark edge (1), the rest take the team colour (2). Result has the size of shape.
std::vector<uint8_t> OutlinePixels(const Mask &shape, const Mask &covered, int width, int edge = 1);

/// D16: 2 pixels at 1x and 1.5x, 3 at 2x (diamond height 32, 48, 64).
inline int OutlineWidth(int diamondHeight) { return diamondHeight >= 64 ? 3 : 2; }

/// The list of the frame being drawn (cleared when the isometric viewport starts to draw).
void Clear();
void Add(const Item &item);
const std::vector<Item> &Items();

/// The unit whose pictures are being drawn now (set by CUnit::Draw), so that Add can be filled in by the low-level draw.
void SetCurrentUnit(const CUnit *unit);
const CUnit *CurrentUnit();

/// D15-D17: draw the outlines of the covered parts of mobile units, after the world and fog.
void DrawOutlines();

/// The solid pixels of an item's picture frame (kept between frames).
const Mask &SolidOf(const Item &item);

/// A graphic was freed or resized: the kept shapes are no longer good.
void ForgetShapes();

/// Test support: the earlier dark outer edge instead of the cream one.
extern bool DarkOutline;
/// Test support: draw no outline at all, to find the pixels the pass changes.
extern bool NoOutline;

/// Test support: the middle one of a unit's outline pixels in the last frame drawn; false if it has none.
bool OutlinePixelOf(const CUnit &unit, PixelPos &screen);

/// R10: the frontmost unit at a screen point, or nullptr: first an outline pixel (a hidden unit), then an opaque pixel.
/// skip(unit) lets the caller pass over units it does not want.
const CUnit *PickAt(const PixelPos &screen, bool (*skip)(const CUnit &));

}
