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

/// World scale (D23): H is the height in pixels of a ground diamond. Classic ignores it.
enum class WorldScale {
	X1,    ///< H = 32
	X1_5,  ///< H = 48
	X2,    ///< H = 64
};

/// Diamond height H for a scale.
int DiamondHeight(WorldScale scale);

/// Parse a scale setting: "1", "1.5" or "2". Other values (and "auto" here) are refused; returns false.
bool ParseWorldScale(const char *text, WorldScale &out);

/// Scale chosen by the "auto" rule (D23) from the picture height: <1000 -> 1x, 1000..1299 -> 1.5x, >=1300 -> 2x.
WorldScale AutoWorldScale(int pictureHeight);

/// Which view is used. Classic is the default and must return exactly today's values.
enum class ViewMode {
	Classic,
	Iso,
};

/// R3: parse a view-mode name ("classic" or "iso"). Returns false for anything else; the valid names are listed by ViewModeChoices().
bool ParseViewMode(const char *text, ViewMode &out);
const char *ViewModeChoices();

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

/// Current view for the viewport conversions. Classic by default; Iso is not selectable in the game yet (R2).
extern ViewMode CurrentViewMode;

/// R3: world-scale setting from the launch option: "auto", "1", "1.5" or "2". Other values are refused (list in ScaleChoices()).
bool ParseWorldScaleSetting(const char *text, bool &autoScale, WorldScale &out);
const char *ScaleChoices();
/// The scale in use: set by -U; resolved from the picture height when the setting is auto (D23).
extern WorldScale CurrentWorldScale;
/// True when -V was given: a saved view-mode preference then does not apply.
extern bool ViewModeFromCommandLine;

/// R7 (D6): a footprint in tiles, end-exclusive: [x0, x1) x [y0, y1).
struct Footprint {
	int x0, y0, x1, y1;
};

/// R7 (D6): footprint order for the isometric draw. Returns -1 when a is behind b (drawn first), +1 when b is behind a,
/// and 0 when neither is behind (they overlap on the map, or are separated in conflicting directions and do not overlap on screen).
int FootprintOrder(const Footprint &a, const Footprint &b);

/// Map pixels per tile edge. Must equal the engine's PixelTileSize (checked by the tests).
inline constexpr int TilePixels = 32;

/// Map pixel to screen pixel. Classic: identity.
/// Iso (2:1): sx = mx - my, sy = floorDiv(mx + my, 2). A 32-pixel tile becomes a 64x32 diamond.
ScreenPixel MapToScreen(ViewMode mode, MapPixel p);

/// Screen pixel to map pixel. Exact inverse of MapToScreen on the whole-pixel lattice:
/// mx = floorDiv(2*sy + sx + 1, 2), my = floorDiv(2*sy - sx + 1, 2).
MapPixel ScreenToMap(ViewMode mode, ScreenPixel s);

/// Scaled projection (D24). Iso uses the exact formulas with floorDiv; Classic ignores the scale.
ScreenPixel MapToScreen(ViewMode mode, WorldScale scale, MapPixel p);
MapPixel ScreenToMap(ViewMode mode, WorldScale scale, ScreenPixel s);

/// Tile index of a map pixel coordinate.
/// Classic: truncating division, exactly like CMap::MapPixelPosToTilePos (C++ integer '/').
/// Iso: floor division by TilePixels, so negative coordinates land in the tile below/left of 0.
int TileOfMap(ViewMode mode, int mapCoord);

}
