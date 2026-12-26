//      _________ __                 __
//      Stratagus - A free fantasy real time strategy game engine
/**@name projection.h - Map-to-screen projection (ALEONAS-TALES-GRAPHICS-PLAN.md, cards R1 and R1.1). */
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

namespace Projection
{

/// Which view is used. Classic is the default and must return exactly today's values.
enum class ViewMode {
	Classic,
	Iso,
};

/// Whole-pixel position in map space (tile x TilePixels + offset).
struct MapPixel {
	int x;
	int y;
};

/// Whole-pixel position in screen space of the map view, before camera and zoom.
struct ScreenPixel {
	int x;
	int y;
};

/// Map pixels per tile edge. Must equal the engine's PixelTileSize (checked by the tests).
inline constexpr int TilePixels = 32;

/// Map pixel to screen pixel. Classic: identity.
/// Iso (2:1): sx = mx - my, sy = floorDiv(mx + my, 2). A 32-pixel tile becomes a 64x32 diamond.
ScreenPixel MapToScreen(ViewMode mode, MapPixel p);

/// Screen pixel to map pixel. Exact inverse of MapToScreen on the whole-pixel lattice:
/// mx = floorDiv(2*sy + sx + 1, 2), my = floorDiv(2*sy - sx + 1, 2).
MapPixel ScreenToMap(ViewMode mode, ScreenPixel s);

/// Tile index of a map pixel coordinate.
/// Classic: truncating division, exactly like CMap::MapPixelPosToTilePos (C++ integer '/').
/// Iso: floor division by TilePixels, so negative coordinates land in the tile below/left of 0.
int TileOfMap(ViewMode mode, int mapCoord);

}
