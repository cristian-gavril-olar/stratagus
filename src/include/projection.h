//      _________ __                 __
//      Stratagus - A free fantasy real time strategy game engine
/**@name projection.h - Map-to-screen projection (ALEONAS-TALES-GRAPHICS-PLAN.md, card R1). */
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

/// Map pixel position (tile x 32 + offset).
struct MapPos {
	double x;
	double y;
};

/// Screen pixel position in the map view, before camera and zoom.
struct ScreenPos {
	double x;
	double y;
};

/// Map pixels per tile edge (Stratagus PixelTileSize).
inline constexpr int TilePixels = 32;

/// Convert a map pixel position to a screen position.
/// Classic: identity. Iso (D2): sx = mx - my, sy = (mx + my) / 2. A 32-pixel tile becomes a 64x32 diamond.
ScreenPos MapToScreen(ViewMode mode, MapPos p);

/// Convert a screen position back to a map pixel position. Exact inverse of MapToScreen.
MapPos ScreenToMap(ViewMode mode, ScreenPos s);

/// Tile index that contains a map pixel position (floor division by TilePixels, exact for both modes).
int TileOfMap(double mapCoord);

}
