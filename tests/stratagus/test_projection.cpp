//      _________ __                 __
//      Stratagus - A free fantasy real time strategy game engine
/**@name test_projection.cpp - Tests for projection.h (ALEONAS-TALES-GRAPHICS-PLAN.md, cards R1 and R1.1). */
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

#include <doctest.h>

#include "map.h"
#include "projection.h"
#include "tile.h"

#include <cmath>
#include <utility>

using Projection::MapPixel;
using Projection::ScreenPixel;
using Projection::ViewMode;

namespace
{
constexpr int R = 200;

int FloorDivRef(int a, int b)
{
	return static_cast<int>(std::floor(static_cast<double>(a) / b));
}

// Tile of a map pixel via the real engine helper (Classic and CMap agree by construction).
Vec2i EngineTile(int x, int y)
{
	return Map.MapPixelPosToTilePos(PixelPos(x, y));
}
}

TEST_CASE("Projection: TilePixels equals the engine PixelTileSize")
{
	CHECK(Projection::TilePixels == PixelTileSize.x);
	CHECK(Projection::TilePixels == PixelTileSize.y);
}

TEST_CASE("Projection: Iso map->screen->map is exact for every whole pixel in -200..200")
{
	for (int y = -R; y <= R; ++y) {
		for (int x = -R; x <= R; ++x) {
			const MapPixel m{x, y};
			const MapPixel back = Projection::ScreenToMap(ViewMode::Iso, Projection::MapToScreen(ViewMode::Iso, m));
			REQUIRE(back.x == x);
			REQUIRE(back.y == y);
		}
	}
}

TEST_CASE("Projection: Iso screen->map->screen is exact for every whole pixel in -200..200 (bijection)")
{
	for (int y = -R; y <= R; ++y) {
		for (int x = -R; x <= R; ++x) {
			const ScreenPixel s{x, y};
			const ScreenPixel back = Projection::MapToScreen(ViewMode::Iso, Projection::ScreenToMap(ViewMode::Iso, s));
			REQUIRE(back.x == x);
			REQUIRE(back.y == y);
		}
	}
}

TEST_CASE("Projection: Classic is the identity, exact, for every whole pixel in -200..200")
{
	for (int y = -R; y <= R; ++y) {
		for (int x = -R; x <= R; ++x) {
			const ScreenPixel s = Projection::MapToScreen(ViewMode::Classic, MapPixel{x, y});
			REQUIRE(s.x == x);
			REQUIRE(s.y == y);
			const MapPixel m = Projection::ScreenToMap(ViewMode::Classic, ScreenPixel{x, y});
			REQUIRE(m.x == x);
			REQUIRE(m.y == y);
		}
	}
}

TEST_CASE("Projection: Iso tile of a map pixel is floor division by 32 (negative coordinates included)")
{
	for (int v = -R; v <= R; ++v) {
		REQUIRE(Projection::TileOfMap(ViewMode::Iso, v) == FloorDivRef(v, 32));
	}
	CHECK(Projection::TileOfMap(ViewMode::Iso, -1) == -1);
	CHECK(Projection::TileOfMap(ViewMode::Iso, -32) == -1);
	CHECK(Projection::TileOfMap(ViewMode::Iso, -33) == -2);
}

TEST_CASE("Projection: Classic tile uses the same truncation as CMap::MapPixelPosToTilePos")
{
	for (int v = -R; v <= R; ++v) {
		REQUIRE(Projection::TileOfMap(ViewMode::Classic, v) == EngineTile(v, v).x);
		REQUIRE(Projection::TileOfMap(ViewMode::Classic, v) == EngineTile(v, 0).x);
	}
	// Truncation, not floor: -1 is tile 0 in Classic, and it is tile -1 in Iso.
	CHECK(Projection::TileOfMap(ViewMode::Classic, -1) == 0);
	CHECK(Projection::TileOfMap(ViewMode::Iso, -1) == -1);
}

TEST_CASE("Projection: corner and edge ownership for Iso (D3)")
{
	// Map pixel -> tile it must belong to (tile is the floor of each axis).
	struct Case { MapPixel m; int tx; int ty; };
	const Case cases[] = {
		{{0, 0}, 0, 0}, {{31, 31}, 0, 0}, {{32, 31}, 1, 0}, {{31, 32}, 0, 1},
		{{32, 32}, 1, 1}, {{-1, -1}, -1, -1}, {{-32, 0}, -1, 0}, {{-33, 0}, -2, 0},
	};
	for (const Case &c : cases) {
		const ScreenPixel s = Projection::MapToScreen(ViewMode::Iso, c.m);
		const MapPixel back = Projection::ScreenToMap(ViewMode::Iso, s);
		CHECK(Projection::TileOfMap(ViewMode::Iso, back.x) == c.tx);
		CHECK(Projection::TileOfMap(ViewMode::Iso, back.y) == c.ty);
	}
}

TEST_CASE("Projection: each Iso tile owns exactly 1024 screen pixels, and the shape is the same for every tile (D2, D3)")
{
	// Count, in a box around the tile's diamond, the screen pixels whose map pixel lies in that tile.
	const std::pair<int, int> tiles[] = {{0, 0}, {3, -2}, {-4, 5}, {-1, -1}};
	for (const auto &t : tiles) {
		const int tx = t.first;
		const int ty = t.second;
		// Screen centre of the tile's map origin, then a generous box.
		const ScreenPixel origin = Projection::MapToScreen(ViewMode::Iso, MapPixel{tx * 32, ty * 32});
		int owned = 0;
		for (int sy = origin.y - 40; sy <= origin.y + 40; ++sy) {
			for (int sx = origin.x - 80; sx <= origin.x + 80; ++sx) {
				const MapPixel m = Projection::ScreenToMap(ViewMode::Iso, ScreenPixel{sx, sy});
				if (Projection::TileOfMap(ViewMode::Iso, m.x) == tx && Projection::TileOfMap(ViewMode::Iso, m.y) == ty) {
					++owned;
				}
			}
		}
		CHECK(owned == 1024);

		// Shape: the screen image of this tile is the tile (0,0) image translated by the tile origin's screen offset.
		const ScreenPixel shift = Projection::MapToScreen(ViewMode::Iso, MapPixel{tx * 32, ty * 32});
		for (int y = 0; y < 32; ++y) {
			for (int x = 0; x < 32; ++x) {
				const ScreenPixel a = Projection::MapToScreen(ViewMode::Iso, MapPixel{x, y});
				const ScreenPixel b = Projection::MapToScreen(ViewMode::Iso, MapPixel{tx * 32 + x, ty * 32 + y});
				REQUIRE(b.x - a.x == shift.x);
				REQUIRE(b.y - a.y == shift.y);
			}
		}
	}
}

TEST_CASE("Projection: a 32 px Iso tile covers a 64x32 screen diamond (D2)")
{
	const ScreenPixel top = Projection::MapToScreen(ViewMode::Iso, MapPixel{0, 0});
	const ScreenPixel right = Projection::MapToScreen(ViewMode::Iso, MapPixel{31, 0});
	const ScreenPixel bottom = Projection::MapToScreen(ViewMode::Iso, MapPixel{31, 31});
	const ScreenPixel left = Projection::MapToScreen(ViewMode::Iso, MapPixel{0, 31});
	CHECK(right.x - left.x == 62);   // 63 px across including both ends of the 31-pixel spans
	CHECK(bottom.y - top.y == 31);
	CHECK(top.x == 0);
	CHECK(left.x == -31);
}
