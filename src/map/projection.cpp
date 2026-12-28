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

#include <cmath>
#include <string>

#include <string>

namespace Projection
{

ViewMode CurrentViewMode = ViewMode::Classic;
WorldScale CurrentWorldScale = WorldScale::X1;
bool ViewModeFromCommandLine = false;

bool ParseWorldScaleSetting(const char *text, bool &autoScale, WorldScale &out)
{
	if (text == nullptr) {
		return false;
	}
	const std::string t(text);
	if (t == "auto") {
		autoScale = true;
		return true;
	}
	autoScale = false;
	return ParseWorldScale(text, out);
}

const char *ScaleChoices()
{
	return "auto, 1, 1.5, 2";
}

bool ParseViewMode(const char *text, ViewMode &out)
{
	if (text == nullptr) {
		return false;
	}
	const std::string t(text);
	if (t == "classic") {
		out = ViewMode::Classic;
		return true;
	}
	if (t == "iso") {
		out = ViewMode::Iso;
		return true;
	}
	return false;
}

const char *ViewModeChoices()
{
	return "classic, iso";
}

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


int DiamondHeight(WorldScale scale)
{
	switch (scale) {
		case WorldScale::X1: return 32;
		case WorldScale::X1_5: return 48;
		case WorldScale::X2: return 64;
	}
	return 32;
}

bool ParseWorldScale(const char *text, WorldScale &out)
{
	if (text == nullptr) {
		return false;
	}
	const std::string t(text);
	if (t == "1") { out = WorldScale::X1; return true; }
	if (t == "1.5") { out = WorldScale::X1_5; return true; }
	if (t == "2") { out = WorldScale::X2; return true; }
	return false;
}

WorldScale AutoWorldScale(int pictureHeight)
{
	if (pictureHeight < 1000) {
		return WorldScale::X1;
	}
	if (pictureHeight < 1300) {
		return WorldScale::X1_5;
	}
	return WorldScale::X2;
}

ScreenPixel MapToScreen(ViewMode mode, WorldScale scale, MapPixel p)
{
	if (mode == ViewMode::Classic) {
		return ScreenPixel{p.x, p.y};
	}
	const int H = DiamondHeight(scale);
	return ScreenPixel{FloorDiv((p.x - p.y) * H, TilePixels), FloorDiv((p.x + p.y) * H + 16, 2 * TilePixels)};
}

MapPixel ScreenToMap(ViewMode mode, WorldScale scale, ScreenPixel s)
{
	if (mode == ViewMode::Classic) {
		return MapPixel{s.x, s.y};
	}
	const int H = DiamondHeight(scale);
	return MapPixel{FloorDiv(16 * (2 * s.y + s.x + 1), H), FloorDiv(16 * (2 * s.y - s.x + 1), H)};
}


MapPixel ScreenDeltaToMap(ViewMode mode, WorldScale scale, ScreenPixel delta)
{
	if (mode == ViewMode::Classic) {
		return MapPixel{delta.x, delta.y};
	}
	const int H = DiamondHeight(scale);
	return MapPixel{16 * (2 * delta.y + delta.x) / H, 16 * (2 * delta.y - delta.x) / H};
}

MapPixel ClampCameraOrigin(MapPixel origin, MapPixel half, MapPixel mapSize)
{
	const int cx = std::clamp(origin.x + half.x, 0, mapSize.x - 1);
	const int cy = std::clamp(origin.y + half.y, 0, mapSize.y - 1);
	return MapPixel{cx - half.x, cy - half.y};
}

int FootprintOrder(const Footprint &a, const Footprint &b)
{
	const bool aBeforeX = a.x1 <= b.x0;
	const bool bBeforeX = b.x1 <= a.x0;
	const bool aBeforeY = a.y1 <= b.y0;
	const bool bBeforeY = b.y1 <= a.y0;
	const bool aBehind = (aBeforeX && !bBeforeY) || (aBeforeY && !bBeforeX);
	const bool bBehind = (bBeforeX && !aBeforeY) || (bBeforeY && !aBeforeX);
	if (aBehind) {
		return -1;
	}
	if (bBehind) {
		return 1;
	}
	return 0;
}

ScreenPixel BurningFireTopLeft(ScreenPixel footCentre, int tileWidth, WorldScale scale, int spriteW, int spriteH)
{
	const int lift = static_cast<int>(std::lround(BurningFireLiftK * tileWidth * DiamondHeight(scale) / 2.0F));
	const int footY = footCentre.y - lift;
	return ScreenPixel{footCentre.x - spriteW / 2, footY - spriteH};
}

ScreenPixel BurningFireTopLeftAtFoot(int footX, int footY, int spriteW, int spriteH)
{
	return ScreenPixel{footX - spriteW / 2, footY - spriteH};
}

}
