//      _________ __                 __
//      Stratagus - A free fantasy real time strategy game engine
/**@name projection.cpp - Map-to-screen projection (ALEONAS-TALES-GRAPHICS-PLAN.md, card R1). */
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

#include "projection.h"

#include <cmath>

namespace Projection
{

ScreenPos MapToScreen(ViewMode mode, MapPos p)
{
	if (mode == ViewMode::Classic) {
		return ScreenPos{p.x, p.y};
	}
	return ScreenPos{p.x - p.y, (p.x + p.y) / 2.0};
}

MapPos ScreenToMap(ViewMode mode, ScreenPos s)
{
	if (mode == ViewMode::Classic) {
		return MapPos{s.x, s.y};
	}
	// Inverse of sx = mx - my, sy = (mx + my) / 2:  mx = sy + sx / 2,  my = sy - sx / 2.
	return MapPos{s.y + s.x / 2.0, s.y - s.x / 2.0};
}

int TileOfMap(double mapCoord)
{
	return static_cast<int>(std::floor(mapCoord / TilePixels));
}

}
