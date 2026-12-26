//      _________ __                 __
//      Stratagus - A free fantasy real time strategy game engine
/**@name test_projection.cpp - Tests for map/projection.h (ALEONAS-TALES-GRAPHICS-PLAN.md, card R1). */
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

#include "projection.h"

#include <cmath>
#include <random>

using Projection::MapPos;
using Projection::ScreenPos;
using Projection::ViewMode;

namespace
{
// Centre of tile (tx, ty) in map pixels.
MapPos TileCentre(int tx, int ty)
{
	return MapPos{tx * Projection::TilePixels + Projection::TilePixels / 2.0,
	              ty * Projection::TilePixels + Projection::TilePixels / 2.0};
}

// Is screen point s inside the diamond of tile (tx, ty)? Diamond is 64x32 for a 32 px tile: |dx|/32 + |dy|/16 <= 1.
bool InsideDiamond(int tx, int ty, ScreenPos s, double eps)
{
	const ScreenPos c = Projection::MapToScreen(ViewMode::Iso, TileCentre(tx, ty));
	const double dx = std::fabs(s.x - c.x) / (Projection::TilePixels);
	const double dy = std::fabs(s.y - c.y) / (Projection::TilePixels / 2.0);
	return dx + dy <= 1.0 + eps;
}
}

TEST_CASE("Projection: every tile centre maps back to its own tile (Iso)")
{
	for (int ty = -4; ty <= 20; ++ty) {
		for (int tx = -4; tx <= 20; ++tx) {
			const MapPos c = TileCentre(tx, ty);
			const MapPos back = Projection::ScreenToMap(ViewMode::Iso, Projection::MapToScreen(ViewMode::Iso, c));
			CHECK(Projection::TileOfMap(back.x) == tx);
			CHECK(Projection::TileOfMap(back.y) == ty);
		}
	}
}

TEST_CASE("Projection: a 32 px tile covers a 64x32 diamond (Iso, D2)")
{
	const ScreenPos top = Projection::MapToScreen(ViewMode::Iso, MapPos{0, 0});
	const ScreenPos right = Projection::MapToScreen(ViewMode::Iso, MapPos{32, 0});
	const ScreenPos bottom = Projection::MapToScreen(ViewMode::Iso, MapPos{32, 32});
	const ScreenPos left = Projection::MapToScreen(ViewMode::Iso, MapPos{0, 32});
	CHECK(right.x - left.x == doctest::Approx(64.0));  // width across the diamond
	CHECK(bottom.y - top.y == doctest::Approx(32.0));  // height from top corner to bottom corner
	CHECK(top.x == doctest::Approx(0.0));
	CHECK(left.x == doctest::Approx(-32.0));
}

TEST_CASE("Projection: every screen pixel belongs to exactly one tile (Iso, D3)")
{
	// Each pixel centre must lie in the diamond of the tile it picks, and in no other diamond with its interior.
	int checked = 0;
	for (int py = -100; py < 100; ++py) {
		for (int px = -200; px < 200; ++px) {
			const ScreenPos s{px + 0.5, py + 0.5};
			const MapPos m = Projection::ScreenToMap(ViewMode::Iso, s);
			const int tx = Projection::TileOfMap(m.x);
			const int ty = Projection::TileOfMap(m.y);
			REQUIRE(InsideDiamond(tx, ty, s, 1e-9));
			for (int oy = -1; oy <= 1; ++oy) {
				for (int ox = -1; ox <= 1; ++ox) {
					const int nx = tx + ox;
					const int ny = ty + oy;
					if (nx == tx && ny == ty) {
						continue;
					}
					const ScreenPos c = Projection::MapToScreen(ViewMode::Iso, TileCentre(nx, ny));
					const double dx = std::fabs(s.x - c.x) / Projection::TilePixels;
					const double dy = std::fabs(s.y - c.y) / (Projection::TilePixels / 2.0);
					CHECK_FALSE(dx + dy < 1.0 - 1e-9);
				}
			}
			++checked;
		}
	}
	CHECK(checked == 400 * 200);
}

TEST_CASE("Projection: map pixel error after integer screen rounding is at most 1 (Iso, D3)")
{
	std::mt19937 rng(12345);
	std::uniform_int_distribution<int> dist(0, 4000);
	for (int i = 0; i < 10000; ++i) {
		const MapPos m{static_cast<double>(dist(rng)), static_cast<double>(dist(rng))};
		const ScreenPos s = Projection::MapToScreen(ViewMode::Iso, m);
		const ScreenPos sr{std::round(s.x), std::round(s.y)};
		const MapPos back = Projection::ScreenToMap(ViewMode::Iso, sr);
		CHECK(std::fabs(back.x - m.x) <= 1.0);
		CHECK(std::fabs(back.y - m.y) <= 1.0);
	}
}

TEST_CASE("Projection: Classic returns the old values exactly for 10,000 random points")
{
	std::mt19937 rng(777);
	std::uniform_real_distribution<double> dist(-5000.0, 5000.0);
	for (int i = 0; i < 10000; ++i) {
		const MapPos m{dist(rng), dist(rng)};
		const ScreenPos s = Projection::MapToScreen(ViewMode::Classic, m);
		CHECK(s.x == m.x);
		CHECK(s.y == m.y);
		const MapPos back = Projection::ScreenToMap(ViewMode::Classic, s);
		CHECK(back.x == m.x);
		CHECK(back.y == m.y);
	}
}
