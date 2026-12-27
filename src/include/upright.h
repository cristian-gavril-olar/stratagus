//      _________ __                 __
//      Stratagus - A free fantasy real time strategy game engine
/**@name upright.h - Trees, rocks and walls of the isometric view (ALEONAS-TALES-GRAPHICS-PLAN.md R8, D8-D11). */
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

#include <vector>

#include "vec2i.h"

class CGraphic;
class CViewport;

namespace Upright
{

/// One picture standing on a map tile. Not a unit: it exists only while a frame is drawn.
struct Item {
	Vec2i Tile;
	const CGraphic *Graphic = nullptr;
	PixelPos Pos;     ///< screen position of the picture's top left
	PixelSize Size;
};

/// The uprights whose pictures touch the viewport, from the tiles as this player last saw them. A tile that was never
/// explored gives nothing: its last seen tile is the real one from the start of the map.
std::vector<Item> Collect(const CViewport &vp);

}
