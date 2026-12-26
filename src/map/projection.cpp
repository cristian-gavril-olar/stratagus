//      _________ __                 __
//      Stratagus - A free fantasy real time strategy game engine
/**@name projection.cpp - Map-to-screen projection (ALEONAS-TALES-GRAPHICS-PLAN.md, cards R1 and R1.1). */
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

namespace Projection
{

namespace
{
// Floor division for b > 0 (C++ '/' truncates toward zero, which is wrong for negative numerators).
int FloorDiv(int a, int b)
{
	int q = a / b;
	if ((a % b != 0) && (a < 0)) {
		--q;
	}
	return q;
}
}

ScreenPixel MapToScreen(ViewMode mode, MapPixel p)
{
	if (mode == ViewMode::Classic) {
		return ScreenPixel{p.x, p.y};
	}
	return ScreenPixel{p.x - p.y, FloorDiv(p.x + p.y, 2)};
}

MapPixel ScreenToMap(ViewMode mode, ScreenPixel s)
{
	if (mode == ViewMode::Classic) {
		return MapPixel{s.x, s.y};
	}
	return MapPixel{FloorDiv(2 * s.y + s.x + 1, 2), FloorDiv(2 * s.y - s.x + 1, 2)};
}

int TileOfMap(ViewMode mode, int mapCoord)
{
	if (mode == ViewMode::Classic) {
		return mapCoord / TilePixels;
	}
	return FloorDiv(mapCoord, TilePixels);
}

}
