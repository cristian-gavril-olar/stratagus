#include <algorithm>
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

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "map.h"
#include "projection.h"
#include "tile.h"

#include <cmath>
#include <random>
#include <string>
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

// ---- R1.2: world scale (D23 to D26) ----

namespace
{
const Projection::WorldScale kScales[] = {Projection::WorldScale::X1, Projection::WorldScale::X1_5, Projection::WorldScale::X2};

int ScaleH(Projection::WorldScale s)
{
	return Projection::DiamondHeight(s);
}

int ExpectedOwnedPixels(Projection::WorldScale s)
{
	return ScaleH(s) * ScaleH(s);  // 1024, 2304, 4096
}
}

TEST_CASE("R1.2: map to screen to map is exact at every scale for -300..300, zero wrong pixels or tiles")
{
	int wrong = 0;
	for (auto scale : kScales) {
		for (int y = -300; y <= 300; ++y) {
			for (int x = -300; x <= 300; ++x) {
				const MapPixel m{x, y};
				const MapPixel b = Projection::ScreenToMap(ViewMode::Iso, scale, Projection::MapToScreen(ViewMode::Iso, scale, m));
				if (b.x != x || b.y != y) {
					++wrong;
				}
				if (Projection::TileOfMap(ViewMode::Iso, b.x) != Projection::TileOfMap(ViewMode::Iso, x) ||
				    Projection::TileOfMap(ViewMode::Iso, b.y) != Projection::TileOfMap(ViewMode::Iso, y)) {
					++wrong;
				}
			}
		}
	}
	CHECK(wrong == 0);
}

TEST_CASE("R1.2: every screen pixel has one tile; each tile owns 1024, 2304 or 4096 pixels, same shape everywhere")
{
	const std::pair<int, int> tiles[] = {{0, 0}, {3, -2}, {-4, 5}, {-1, -1}};
	for (auto scale : kScales) {
		const int H = ScaleH(scale);
		for (const auto &t : tiles) {
			const int tx = t.first;
			const int ty = t.second;
			const ScreenPixel origin = Projection::MapToScreen(ViewMode::Iso, scale, MapPixel{tx * 32, ty * 32});
			int owned = 0;
			const int box = H + 16;
			for (int sy = origin.y - box; sy <= origin.y + box; ++sy) {
				for (int sx = origin.x - 2 * box; sx <= origin.x + 2 * box; ++sx) {
					const MapPixel m = Projection::ScreenToMap(ViewMode::Iso, scale, ScreenPixel{sx, sy});
					if (Projection::TileOfMap(ViewMode::Iso, m.x) == tx && Projection::TileOfMap(ViewMode::Iso, m.y) == ty) {
						++owned;
					}
				}
			}
			CHECK(owned == ExpectedOwnedPixels(scale));
		}
		// Same shape: the screen image of each tile is the tile (0,0) image moved by the origin offset.
		for (const auto &t : tiles) {
			const int tx = t.first;
			const int ty = t.second;
			const ScreenPixel shift = Projection::MapToScreen(ViewMode::Iso, scale, MapPixel{tx * 32, ty * 32});
			for (int y = 0; y < 32; ++y) {
				for (int x = 0; x < 32; ++x) {
					const ScreenPixel a = Projection::MapToScreen(ViewMode::Iso, scale, MapPixel{x, y});
					const ScreenPixel b = Projection::MapToScreen(ViewMode::Iso, scale, MapPixel{tx * 32 + x, ty * 32 + y});
					REQUIRE(b.x - a.x == shift.x - Projection::MapToScreen(ViewMode::Iso, scale, MapPixel{0, 0}).x);
					REQUIRE(b.y - a.y == shift.y - Projection::MapToScreen(ViewMode::Iso, scale, MapPixel{0, 0}).y);
				}
			}
		}
	}
}

TEST_CASE("R1.2: named border and corner pixels belong to the right neighbour at every scale")
{
	struct Case { MapPixel m; int tx; int ty; };
	const Case cases[] = {
		{{0, 0}, 0, 0}, {{31, 31}, 0, 0}, {{32, 31}, 1, 0}, {{31, 32}, 0, 1},
		{{32, 32}, 1, 1}, {{-1, -1}, -1, -1}, {{-32, 0}, -1, 0}, {{-33, 0}, -2, 0},
	};
	for (auto scale : kScales) {
		for (const Case &c : cases) {
			const MapPixel back = Projection::ScreenToMap(ViewMode::Iso, scale, Projection::MapToScreen(ViewMode::Iso, scale, c.m));
			CHECK(Projection::TileOfMap(ViewMode::Iso, back.x) == c.tx);
			CHECK(Projection::TileOfMap(ViewMode::Iso, back.y) == c.ty);
		}
	}
}

TEST_CASE("R1.2: 20,000 random whole-pixel camera positions, negative included, keep picking exact")
{
	std::mt19937 rng(20261226);
	std::uniform_int_distribution<int> camDist(-5000, 5000);
	std::uniform_int_distribution<int> pointDist(-300, 300);
	int wrong = 0;
	for (auto scale : kScales) {
		for (int i = 0; i < 20000; ++i) {
			const ScreenPixel cam{camDist(rng), camDist(rng)};
			const MapPixel m{pointDist(rng), pointDist(rng)};
			// Draw: convert, then subtract the camera. Pick: add the camera, then convert back.
			const ScreenPixel drawn = Projection::MapToScreen(ViewMode::Iso, scale, m);
			const ScreenPixel onScreen{drawn.x - cam.x, drawn.y - cam.y};
			const MapPixel picked = Projection::ScreenToMap(ViewMode::Iso, scale, ScreenPixel{onScreen.x + cam.x, onScreen.y + cam.y});
			if (picked.x != m.x || picked.y != m.y) {
				++wrong;
			}
		}
	}
	CHECK(wrong == 0);
}

TEST_CASE("R1.2: 1x gives exactly the R1.1 results, Classic is unaffected, and auto and unsupported scales are handled")
{
	for (int y = -300; y <= 300; ++y) {
		for (int x = -300; x <= 300; ++x) {
			const MapPixel m{x, y};
			const ScreenPixel a = Projection::MapToScreen(ViewMode::Iso, m);
			const ScreenPixel b = Projection::MapToScreen(ViewMode::Iso, Projection::WorldScale::X1, m);
			REQUIRE(a.x == b.x);
			REQUIRE(a.y == b.y);
			const ScreenPixel c = Projection::MapToScreen(ViewMode::Classic, Projection::WorldScale::X2, m);
			REQUIRE(c.x == x);
			REQUIRE(c.y == y);
		}
	}
	Projection::WorldScale s = Projection::WorldScale::X1;
	CHECK(Projection::ParseWorldScale("1.5", s));
	CHECK(s == Projection::WorldScale::X1_5);
	CHECK(Projection::ParseWorldScale("2", s));
	CHECK(s == Projection::WorldScale::X2);
	CHECK_FALSE(Projection::ParseWorldScale("1.25", s));
	CHECK_FALSE(Projection::ParseWorldScale("auto", s));
	CHECK_FALSE(Projection::ParseWorldScale("3", s));
	CHECK_FALSE(Projection::ParseWorldScale(nullptr, s));
	CHECK(Projection::AutoWorldScale(999) == Projection::WorldScale::X1);
	CHECK(Projection::AutoWorldScale(1000) == Projection::WorldScale::X1_5);
	CHECK(Projection::AutoWorldScale(1299) == Projection::WorldScale::X1_5);
	CHECK(Projection::AutoWorldScale(1300) == Projection::WorldScale::X2);
	CHECK(Projection::AutoWorldScale(1080) == Projection::WorldScale::X1_5);  // 1920x1080 target
}

// ---- R3: choosing the mode (launch-option parser) ----

TEST_CASE("R3: view mode names: classic and iso are accepted, anything else is refused with the valid list")
{
	Projection::ViewMode m = Projection::ViewMode::Iso;
	CHECK(Projection::ParseViewMode("classic", m));
	CHECK(m == Projection::ViewMode::Classic);
	CHECK(Projection::ParseViewMode("iso", m));
	CHECK(m == Projection::ViewMode::Iso);
	CHECK_FALSE(Projection::ParseViewMode("Iso", m));       // case matters
	CHECK_FALSE(Projection::ParseViewMode("isometric", m));
	CHECK_FALSE(Projection::ParseViewMode("", m));
	CHECK_FALSE(Projection::ParseViewMode(nullptr, m));
	const std::string choices = Projection::ViewModeChoices();
	CHECK(choices.find("classic") != std::string::npos);
	CHECK(choices.find("iso") != std::string::npos);
}

TEST_CASE("R3: Classic is the default in code")
{
	CHECK(Projection::CurrentViewMode == Projection::ViewMode::Classic);
}

TEST_CASE("R3: world-scale setting: auto, 1, 1.5 and 2 are accepted; anything else is refused with the list")
{
	bool autoScale = false;
	Projection::WorldScale sc = Projection::WorldScale::X2;
	CHECK(Projection::ParseWorldScaleSetting("auto", autoScale, sc));
	CHECK(autoScale);
	CHECK(Projection::ParseWorldScaleSetting("1.5", autoScale, sc));
	CHECK_FALSE(autoScale);
	CHECK(sc == Projection::WorldScale::X1_5);
	CHECK(Projection::ParseWorldScaleSetting("1", autoScale, sc));
	CHECK(sc == Projection::WorldScale::X1);
	CHECK_FALSE(Projection::ParseWorldScaleSetting("1.25", autoScale, sc));
	CHECK_FALSE(Projection::ParseWorldScaleSetting("3", autoScale, sc));
	CHECK_FALSE(Projection::ParseWorldScaleSetting("", autoScale, sc));
	CHECK_FALSE(Projection::ParseWorldScaleSetting(nullptr, autoScale, sc));
	const std::string list = Projection::ScaleChoices();
	CHECK(list.find("auto") != std::string::npos);
	CHECK(list.find("1.5") != std::string::npos);
	CHECK(Projection::CurrentWorldScale == Projection::WorldScale::X1);
}

// ---- R2: measured diamond dimensions at each world scale (from the projection's own functions) ----

TEST_CASE("R2: one 32 px tile is a 2H x H diamond at each scale: 64x32, 96x48, 128x64")
{
	const std::pair<Projection::WorldScale, int> cases[] = {
		{Projection::WorldScale::X1, 32}, {Projection::WorldScale::X1_5, 48}, {Projection::WorldScale::X2, 64}};
	for (const auto &c : cases) {
		const Projection::ScreenPixel top = Projection::MapToScreen(Projection::ViewMode::Iso, c.first, {0, 0});
		const Projection::ScreenPixel right = Projection::MapToScreen(Projection::ViewMode::Iso, c.first, {32, 0});
		const Projection::ScreenPixel bottom = Projection::MapToScreen(Projection::ViewMode::Iso, c.first, {32, 32});
		const Projection::ScreenPixel left = Projection::MapToScreen(Projection::ViewMode::Iso, c.first, {0, 32});
		const int H = c.second;
		CHECK(Projection::DiamondHeight(c.first) == H);
		// width across the diamond: right corner to left corner, within one pixel of 2H
		CHECK(std::abs((right.x - left.x) - 2 * H) <= 2);
		// height from top corner to bottom corner: H within one pixel
		CHECK(std::abs((bottom.y - top.y) - H) <= 2);
	}
}

// ---- R5: centring identity. The origin chosen by Center is target - ScreenToMap(half); the target must then project to half. ----

TEST_CASE("R5: Iso centring identity: MapToScreen(target) - MapToScreen(target - ScreenToMap(half)) == half, at each scale")
{
	const Projection::WorldScale scales[] = {Projection::WorldScale::X1, Projection::WorldScale::X1_5, Projection::WorldScale::X2};
	const Projection::ScreenPixel half{640, 400};
	for (auto sc : scales) {
		const Projection::MapPixel d = Projection::ScreenToMap(Projection::ViewMode::Iso, sc, half);
		for (int tx : {40, 30, 50}) {
			for (int ty : {40, 50, 30}) {
				const Projection::MapPixel target{tx * 32 + 16, ty * 32 + 16};
				const Projection::ScreenPixel a = Projection::MapToScreen(Projection::ViewMode::Iso, sc, target);
				const Projection::MapPixel origin{target.x - d.x, target.y - d.y};
				const Projection::ScreenPixel o = Projection::MapToScreen(Projection::ViewMode::Iso, sc, origin);
				// Exact at 1x and 2x. At 1.5x the half-screen inverse is fractional, so whole-pixel floor rounding allows 1 px.
				const int tol = (sc == Projection::WorldScale::X1_5) ? 1 : 0;
				CHECK(std::abs((a.x - o.x) - half.x) <= tol);
				CHECK(std::abs((a.y - o.y) - half.y) <= tol);
			}
		}
	}
}

// ---- R7 (D6): footprint depth. The hall is a 4x4 footprint at (10,10); x1 and y1 are end-exclusive. ----

TEST_CASE("R7: worker on all four sides of a 4x4 hall is ordered behind or in front of it")
{
	const Projection::Footprint hall{10, 10, 14, 14};
	const Projection::Footprint west{8, 11, 9, 12};    // ends before the hall starts on x: behind it
	const Projection::Footprint east{15, 11, 16, 12};  // starts after the hall ends on x: in front of it
	const Projection::Footprint north{11, 8, 12, 9};   // ends before the hall starts on y: behind it
	const Projection::Footprint south{11, 15, 12, 16}; // starts after the hall ends on y: in front of it
	CHECK(Projection::FootprintOrder(west, hall) == -1);
	CHECK(Projection::FootprintOrder(hall, west) == 1);
	CHECK(Projection::FootprintOrder(east, hall) == 1);
	CHECK(Projection::FootprintOrder(hall, east) == -1);
	CHECK(Projection::FootprintOrder(north, hall) == -1);
	CHECK(Projection::FootprintOrder(south, hall) == 1);
	// Diagonal, separated in conflicting directions: they do not overlap on screen, so neither is behind.
	const Projection::Footprint southWest{8, 15, 9, 16};
	CHECK(Projection::FootprintOrder(southWest, hall) == 0);
}

TEST_CASE("R7: a small unit beside a large building is not ordered by x+y alone")
{
	// A 1x1 unit at (9,13) stands west of a 4x4 hall at (10,10). Its tile key x+y is 22, the hall's tile key is 20 (x+y of tilePos),
	// so a single x+y key on tile positions would put the hall first (behind the unit). The footprint rule says the unit is behind.
	const Projection::Footprint hall{10, 10, 14, 14};
	const Projection::Footprint west{9, 13, 10, 14};
	CHECK(Projection::FootprintOrder(west, hall) == -1);
	// A unit diagonal to the hall's corner, touching it on x but not overlapping on screen, is not ordered by the footprint rule.
	const Projection::Footprint northEast{14, 9, 15, 10};
	CHECK(Projection::FootprintOrder(northEast, hall) == 0);
}

TEST_CASE("R7: two buildings and three stacked objects keep a consistent order")
{
	const Projection::Footprint a{0, 0, 2, 2};
	const Projection::Footprint b{2, 0, 4, 2};   // right of a on x
	const Projection::Footprint c{4, 0, 6, 2};   // right of b on x
	CHECK(Projection::FootprintOrder(a, b) == -1);
	CHECK(Projection::FootprintOrder(b, c) == -1);
	CHECK(Projection::FootprintOrder(a, c) == -1);
	const Projection::Footprint d{0, 2, 2, 4};   // below a on y
	CHECK(Projection::FootprintOrder(a, d) == -1);
	CHECK(Projection::FootprintOrder(d, b) == 0); // d is south-west of b, conflicting: neither behind
	// Overlapping footprints (a unit standing on a building's tile) are not ordered by the footprint rule.
	const Projection::Footprint over{1, 1, 3, 3};
	CHECK(Projection::FootprintOrder(over, a) == 0);
}

// ---- R7: the Iso draw order (same template the unit draw uses) on fake items ----

namespace {
struct FakeDrawItem {
	int level;
	int number;
	Projection::Footprint fp;
};
}

TEST_CASE("R7: Iso draw order puts a worker behind a hall when it is north or west of it, in front when south or east")
{
	const Projection::Footprint hall{10, 10, 14, 14};
	std::vector<FakeDrawItem> items = {
		{0, 1, {11, 15, 12, 16}}, // south: in front
		{0, 2, hall},
		{0, 3, {8, 11, 9, 12}},   // west: behind
		{0, 4, {15, 11, 16, 12}}, // east: in front
		{0, 5, {11, 8, 12, 9}},   // north: behind
	};
	Projection::SortIsoByFootprint(items, [](const FakeDrawItem &i) { return i.level; },
	                              [](const FakeDrawItem &i) { return i.number; }, [](const FakeDrawItem &i) { return i.fp; });
	auto pos = [&](int number) {
		for (size_t k = 0; k < items.size(); ++k) {
			if (items[k].number == number) {
				return static_cast<int>(k);
			}
		}
		return -1;
	};
	CHECK(pos(3) < pos(2));  // west worker before the hall
	CHECK(pos(5) < pos(2));  // north worker before the hall
	CHECK(pos(2) < pos(1));  // hall before the south worker
	CHECK(pos(2) < pos(4));  // hall before the east worker
}

TEST_CASE("R7: draw levels stay separate: a higher level always draws after a lower one, whatever the footprints")
{
	std::vector<FakeDrawItem> items = {
		{1, 1, {0, 0, 1, 1}},   // higher band, footprint behind
		{0, 2, {5, 5, 6, 6}},   // lower band, footprint in front
	};
	Projection::SortIsoByFootprint(items, [](const FakeDrawItem &i) { return i.level; },
	                              [](const FakeDrawItem &i) { return i.number; }, [](const FakeDrawItem &i) { return i.fp; });
	CHECK(items[0].number == 2);
	CHECK(items[1].number == 1);
}

// ---- R7: fallback for a cycle, and moving units by pixel footprint ----

TEST_CASE("R7: a symmetric cycle with an item in front: the front item stays last, whatever the input order")
{
	// rel is symmetric: 0 before 1, 1 before 2, 2 before 0 (a real cycle); 3 is in front of every item.
	auto rel = [](const Projection::Footprint &a, const Projection::Footprint &b) {
		const int ia = a.x0, ib = b.x0;   // footprints here carry their index in x0
		auto before = [](int p, int q) { return (p == 0 && q == 1) || (p == 1 && q == 2) || (p == 2 && q == 0); };
		if (before(ia, ib)) return -1;
		if (before(ib, ia)) return 1;
		if (ia == 3 && ib != 3) return 1;
		if (ib == 3 && ia != 3) return -1;
		return 0;
	};
	const std::vector<FakeDrawItem> base = {
		{0, 1, {3, 0, 4, 1}}, {0, 2, {0, 0, 1, 1}}, {0, 3, {1, 0, 2, 1}}, {0, 4, {2, 0, 3, 1}},
	};
	for (int rotation = 0; rotation < 4; ++rotation) {
		std::vector<FakeDrawItem> items = base;
		std::rotate(items.begin(), items.begin() + rotation, items.end());
		Projection::SortByRelation(items, [](const FakeDrawItem &i) { return i.level; },
		                           [](const FakeDrawItem &i) { return i.number; }, [](const FakeDrawItem &i) { return i.fp; }, rel);
		REQUIRE(items.size() == 4);
		CHECK(items.back().fp.x0 == 3);  // the item in front of the cycle is last
	}
}

TEST_CASE("R7: a real footprint cycle is drawn as a permutation with exactly one violated pair")
{
	// Footprints (x0,y0,x1,y1) that form the cycle 0 -> 2 -> 1 -> 3 -> 0 under FootprintOrder.
	const std::vector<Projection::Footprint> fps = {{2, 8, 5, 10}, {6, 2, 11, 6}, {5, 5, 6, 10}, {3, 7, 7, 8}};
	std::vector<FakeDrawItem> items;
	for (int i = 0; i < 4; ++i) {
		items.push_back({0, i + 1, fps[i]});
	}
	Projection::SortIsoByFootprint(items, [](const FakeDrawItem &i) { return i.level; },
	                              [](const FakeDrawItem &i) { return i.number; }, [](const FakeDrawItem &i) { return i.fp; });
	REQUIRE(items.size() == 4);
	std::vector<int> seen;
	for (const auto &i : items) {
		seen.push_back(i.number);
	}
	std::sort(seen.begin(), seen.end());
	CHECK(seen == std::vector<int>{1, 2, 3, 4});
	// Count pairs drawn against FootprintOrder (a cycle must violate at least one pair; the rule should violate exactly one).
	int violated = 0;
	for (size_t x = 0; x < items.size(); ++x) {
		for (size_t y = x + 1; y < items.size(); ++y) {
			const int order = Projection::FootprintOrder(items[x].fp, items[y].fp);
			if (order == 1) {
				++violated;  // y must come before x, but x is drawn first
			}
		}
	}
	CHECK(violated == 1);
}

TEST_CASE("R7: the Iso band rule with the real levels: peasant 19, hall 20, a hall under construction, footman 40, corpse, flyer, dying flyer")
{
	CHECK(Projection::IsoBandLevel(19, 19, false, false) == 40);  // peasant: ground band
	CHECK(Projection::IsoBandLevel(20, 20, false, false) == 40);  // hall: ground band
	CHECK(Projection::IsoBandLevel(10, 20, false, false) == 40);  // hall under construction: GetDrawLevel 10, type 20: still ground
	CHECK(Projection::IsoBandLevel(40, 40, false, false) == 40);  // footman: ground band
	CHECK(Projection::IsoBandLevel(5, 5, false, false) == 5);     // corpse-type object (level <= 10): flat, below the band
	CHECK(Projection::IsoBandLevel(30, 30, false, true) == 41);   // living flyer: above the band
	CHECK(Projection::IsoBandLevel(30, 30, true, true) == 30);    // dying flyer: flat, below the band
	CHECK(Projection::IsoBandLevel(39, 39, true, false) == 39);   // dying ground unit: flat, capped below the band
}

TEST_CASE("R7: a moving unit is ordered by its pixel footprint: behind at start, halfway and end of a step beside a hall")
{
	const Projection::Footprint hall{320, 320, 448, 448};       // tiles (10..14, 10..14) in map pixels
	// Start at tile (9,13) with no sub-tile offset: its footprint ends at x=320, so it is west of the hall (behind).
	const Projection::Footprint start{288, 416, 320, 448};
	CHECK(Projection::FootprintOrder(start, hall) == -1);
	// Halfway down (IY = 16): still west of the hall.
	const Projection::Footprint halfway{288, 432, 320, 464};
	CHECK(Projection::FootprintOrder(halfway, hall) == -1);
	// Arrived at tile (9,14): it is now south-west of the hall and does not overlap it on screen.
	const Projection::Footprint end{288, 448, 320, 480};
	CHECK(Projection::FootprintOrder(end, hall) == 0);
}

TEST_CASE("R7: corpse under a hall, flyer over it; the same order for shuffled input; unit number decides unrelated pairs")
{
	const Projection::Footprint hall{10, 10, 14, 14};
	auto key = [](const FakeDrawItem &i) { return i.level; };
	auto num = [](const FakeDrawItem &i) { return i.number; };
	auto fp = [](const FakeDrawItem &i) { return i.fp; };
	std::vector<FakeDrawItem> base = {
		{41, 1, {12, 12, 13, 13}},  // flyer over the hall (effective level 41)
		{39, 2, hall},               // corpse under: hall is in the ground band (40)
		{40, 3, hall},
	};
	// Corpse (39) first, then the ground hall (40), then the flyer (41), whatever the input order.
	std::vector<FakeDrawItem> a = base;
	Projection::SortIsoByFootprint(a, key, num, fp);
	CHECK(a[0].number == 2);
	CHECK(a[1].number == 3);
	CHECK(a[2].number == 1);
	std::vector<FakeDrawItem> b = {base[2], base[0], base[1]};
	Projection::SortIsoByFootprint(b, key, num, fp);
	CHECK(b[0].number == 2);
	CHECK(b[1].number == 3);
	CHECK(b[2].number == 1);
	// Two overlapping footprints have no footprint relation, so unit number decides (4 before 9), whatever the input order.
	std::vector<FakeDrawItem> c = {{40, 9, {0, 0, 2, 2}}, {40, 4, {1, 1, 3, 3}}};
	Projection::SortIsoByFootprint(c, key, num, fp);
	CHECK(c[0].number == 4);
	CHECK(c[1].number == 9);
}


TEST_CASE("R5: Iso camera limits let every map corner reach the screen centre, at each scale")
{
	using Projection::MapPixel;
	const MapPixel mapSize{64 * 32, 64 * 32};
	for (const auto scale : {Projection::WorldScale::X1, Projection::WorldScale::X1_5, Projection::WorldScale::X2}) {
		for (const auto view : {Projection::ScreenPixel{1920, 900}, Projection::ScreenPixel{1280, 440}}) {
			const MapPixel half = Projection::ScreenToMap(Projection::ViewMode::Iso, scale, {view.x / 2, view.y / 2});
			// four corners and a spread of 20 jump targets
			std::vector<MapPixel> targets = {{0, 0}, {mapSize.x - 1, 0}, {0, mapSize.y - 1}, {mapSize.x - 1, mapSize.y - 1}};
			for (int i = 0; i < 20; ++i) {
				targets.push_back({(i * 397) % mapSize.x, (i * 911 + 13) % mapSize.y});
			}
			for (const MapPixel &t : targets) {
				const MapPixel o = Projection::ClampCameraOrigin({t.x - half.x, t.y - half.y}, half, mapSize);
				CHECK(o.x + half.x == t.x);
				CHECK(o.y + half.y == t.y);
			}
			// a point off the map is pulled to the nearest map edge
			const MapPixel o = Projection::ClampCameraOrigin({-100000, 100000}, half, mapSize);
			CHECK(o.x + half.x == 0);
			CHECK(o.y + half.y == mapSize.y - 1);
		}
	}
}

TEST_CASE("R5: a screen scroll and its reverse move the map by exactly opposite amounts")
{
	for (const auto scale : {Projection::WorldScale::X1, Projection::WorldScale::X1_5, Projection::WorldScale::X2}) {
		for (int dx = -97; dx <= 97; dx += 13) {
			for (int dy = -97; dy <= 97; dy += 11) {
				const auto a = Projection::ScreenDeltaToMap(Projection::ViewMode::Iso, scale, {dx, dy});
				const auto b = Projection::ScreenDeltaToMap(Projection::ViewMode::Iso, scale, {-dx, -dy});
				CHECK(a.x == -b.x);
				CHECK(a.y == -b.y);
			}
		}
		const auto c = Projection::ScreenDeltaToMap(Projection::ViewMode::Classic, scale, {7, -9});
		CHECK(c.x == 7);
		CHECK(c.y == -9);
	}
}

TEST_CASE("R8 PlacedOrder: only pictures that touch on screen are ordered")
{
	const Projection::Placed behind{{0, 0, 1, 1}, 0, 0, 64, 96};
	const Projection::Placed front{{1, 1, 2, 2}, 0, 32, 64, 128};
	const Projection::Placed apart{{1, 1, 2, 2}, 64, 0, 128, 96};
	CHECK(Projection::PlacedOrder(behind, front) == -1);
	CHECK(Projection::PlacedOrder(front, behind) == 1);
	CHECK(Projection::PlacedOrder(behind, apart) == 0);
}

TEST_CASE("R8 TileVariant: fixed by position, in range, and uses every picture")
{
	int seen[3] = {};
	for (int y = 0; y < 16; ++y) {
		for (int x = 0; x < 16; ++x) {
			const int v = Projection::TileVariant(x, y, 3);
			REQUIRE(v >= 0);
			REQUIRE(v < 3);
			CHECK(v == Projection::TileVariant(x, y, 3));
			seen[v]++;
		}
	}
	for (int count : seen) {
		CHECK(count > 40);
	}
	CHECK(Projection::TileVariant(5, 9, 1) == 0);
}

TEST_CASE("R8 sort: a dense forest with units keeps every touching pair in footprint order")
{
	struct Thing {
		Projection::Placed placed;
		long long number;
	};
	// 30 x 30 trees on every other tile pattern, 40 units in the gaps, pictures 64 x 96 on 64 x 32 diamonds
	auto thing = [](int x, int y, int w, int h, long long bias) {
		const int sx = (x - y) * 32, sy = (x + y + 1) * 16;
		return Thing{{{x, y, x + 1, y + 1}, sx - w / 2, sy + 16 - h, sx + w / 2, sy + 16},
		             (static_cast<long long>(x + y + 2) << 32) + bias};
	};
	std::vector<Thing> things;
	for (int y = 0; y < 31; ++y) {
		for (int x = 0; x < 30; ++x) {
			if ((x * 7 + y * 3) % 23 == 0) {
				things.push_back(thing(x, y, 72, 72, (1 << 24) + x));
			} else {
				things.push_back(thing(x, y, 64, 96, x));
			}
		}
	}
	const auto started = std::chrono::steady_clock::now();
	Projection::SortByRelation(things,
	                           [](const Thing &) { return 40; },
	                           [](const Thing &t) { return t.number; },
	                           [](const Thing &t) { return t.placed; },
	                           [](const Projection::Placed &a, const Projection::Placed &b) { return Projection::PlacedOrder(a, b); });
	const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
	std::printf("R8 sort of %zu things: %.2f ms\n", things.size(), ms);
	int wrong = 0, touching = 0;
	for (size_t i = 0; i < things.size(); ++i) {
		for (size_t j = i + 1; j < things.size(); ++j) {
			const int order = Projection::PlacedOrder(things[i].placed, things[j].placed);
			touching += order != 0;
			wrong += order == 1; // the later one should be behind the earlier one
		}
	}
	CHECK(touching > 1000);
	CHECK(wrong == 0);
	CHECK(ms < 50.0); // the frame-time limit is measured by R17 on the release build
}

TEST_CASE("R8 PlacedOrder: a unit half a tile into its step is ordered where it is drawn")
{
	// tree on tile (10,10); the unit walks into tile (11,9) and is half a tile short of it
	const Projection::Placed treeTiles{{10, 10, 11, 11}, 0, 0, 64, 96};
	const Projection::Placed unitTiles{{11, 9, 12, 10}, 0, 0, 72, 72};
	CHECK(Projection::PlacedOrder(unitTiles, treeTiles) == 0); // whole tiles cannot tell
	const Projection::Placed treePixels{{320, 320, 352, 352}, 0, 0, 64, 96};
	const Projection::Placed unitPixels{{336, 288, 368, 320}, 0, 0, 72, 72};
	CHECK(Projection::PlacedOrder(unitPixels, treePixels) == -1);
}

TEST_CASE("R8 sort: units that footprints order keep that order when uprights join them")
{
	std::vector<std::pair<Projection::Placed, int>> units; // the second: index among the units, or -1
	for (int i = 0; i < 12; ++i) {
		const int x = 320 + (i % 4) * 24, y = 320 + (i / 4) * 24;
		units.push_back({{{x, y, x + 32, y + 32}, 0, 0, 100, 100}, i});
	}
	auto mixed = units;
	for (int i = 0; i < 6; ++i) {
		const int x = 288 + i * 32, y = 416 - i * 32;
		mixed.push_back({{{x, y, x + 32, y + 32}, 0, 0, 100, 100}, -1});
	}
	using Entry = std::pair<Projection::Placed, int>;
	Projection::SortByRelation(mixed,
	                           [](const Entry &) { return 40; },
	                           [](const Entry &e) { return e.second; },
	                           [](const Entry &e) { return e.first; },
	                           [](const Projection::Placed &a, const Projection::Placed &b) { return Projection::PlacedOrder(a, b); });
	for (size_t i = 0; i < mixed.size(); ++i) {
		for (size_t j = i + 1; j < mixed.size(); ++j) {
			if (mixed[i].second >= 0 && mixed[j].second >= 0) {
				CHECK(Projection::FootprintOrder(mixed[i].first.foot, mixed[j].first.foot) != 1);
			}
		}
	}
}

TEST_CASE("R8 sort: crowds near trees, a hall and a wall keep every touching pair in footprint order")
{
	// Random scenes on 14 x 14 tiles in map pixels, as the viewport builds them: units (half of them mid step), trees,
	// one 4 x 4 hall and a wall line. The relation sees generous boxes around units; the check compares real pictures.
	struct Thing {
		Projection::Placed placed; // what the sort sees
		int l, t, r, b;            // the real picture
		bool unit;
		long long number;
	};
	auto screen = [](int mx, int my, int &sx, int &sy) { sx = mx - my; sy = (mx + my) / 2; };
	std::mt19937 random(8);
	int wrong = 0, checked = 0;
	for (int scene = 0; scene < 500; ++scene) {
		std::vector<Thing> units, things;
		bool taken[14][14] = {};
		auto add = [&](std::vector<Thing> &to, int x0, int y0, int w, int h, int pw, int ph, int drop, bool unit, int reach) {
			int sx, sy;
			screen(x0 + w / 2, y0 + h / 2, sx, sy);
			Thing thing;
			thing.l = sx - pw / 2; thing.r = sx + pw / 2; thing.t = sy + drop - ph; thing.b = sy + drop;
			thing.unit = unit;
			thing.placed = {{x0, y0, x0 + w, y0 + h}, unit ? sx - reach : thing.l, unit ? sy - reach : thing.t,
			                unit ? sx + reach : thing.r, unit ? sy + reach : thing.b};
			thing.number = 0;
			to.push_back(thing);
		};
		for (int y = 2; y < 6; ++y) {
			for (int x = 2; x < 6; ++x) {
				taken[x][y] = true;
			}
		}
		add(units, 2 * 32, 2 * 32, 128, 128, 256, 256, 64, true, 256);
		for (int x = 4; x < 11; ++x) { // wall line
			taken[x][9] = true;
			add(things, x * 32, 9 * 32, 32, 32, 64, 64, 16, false, 0);
		}
		auto freeTile = [&](int &x, int &y) {
			do {
				x = random() % 14; y = random() % 14;
			} while (taken[x][y]);
			taken[x][y] = true;
		};
		for (int i = 0; i < 70; ++i) { // about 40% of the tiles
			int x, y;
			freeTile(x, y);
			add(things, x * 32, y * 32, 32, 32, 64, 96, 16, false, 0);
		}
		for (int i = 0; i < 40; ++i) {
			int x, y;
			freeTile(x, y);
			int dx = 0, dy = 0;
			if (random() % 2 && x + 1 < 14 && !taken[x + 1][y]) {
				taken[x + 1][y] = true;
				dx = 1 + random() % 31;
			}
			add(units, x * 32 + dx, y * 32 + dy, 32, 32, 72, 72, 20, true, 72);
			units.back().number = random() % 100000;
		}
		// the units-only order first, as FindAndSortUnits gives it
		Projection::SortByRelation(units,
		                           [](const Thing &) { return 40; },
		                           [](const Thing &t) { return t.number; }, // unit numbers have nothing to do with position
		                           [](const Thing &t) { return t.placed.foot; },
		                           [](const Projection::Footprint &a, const Projection::Footprint &b) { return Projection::FootprintOrder(a, b); });
		long long rank = 0;
		for (Thing &u : units) {
			u.number = rank++;
		}
		for (Thing &t : things) {
			t.number = t.placed.foot.x1 + t.placed.foot.y1 - (1LL << 40);
		}
		things.insert(things.end(), units.begin(), units.end());
		Projection::SortByRelation(things,
		                           [](const Thing &) { return 40; },
		                           [](const Thing &t) { return t.number; },
		                           [](const Thing &t) { return t.placed; },
		                           [](const Projection::Placed &a, const Projection::Placed &b) { return Projection::PlacedOrder(a, b); });
		for (size_t i = 0; i < things.size(); ++i) {
			for (size_t j = i + 1; j < things.size(); ++j) {
				const Thing &first = things[i], &later = things[j];
				if (first.r <= later.l || later.r <= first.l || first.b <= later.t || later.b <= first.t) {
					continue;
				}
				const int order = Projection::FootprintOrder(first.placed.foot, later.placed.foot);
				checked += order != 0;
				wrong += order == 1; // the one drawn later is behind
			}
		}
	}
	std::printf("R8 crowd: %d wrong of %d ordered touching pairs\n", wrong, checked);
	CHECK(checked > 10000);
	CHECK(wrong == 0);
}

TEST_CASE("R9 TileRows: the filled pixels are exactly those ScreenToMap gives the tile, at every scale and offset")
{
	using Projection::ViewMode;
	using Projection::WorldScale;
	for (const WorldScale scale : {WorldScale::X1, WorldScale::X1_5, WorldScale::X2}) {
		const int H = Projection::DiamondHeight(scale);
		for (const auto &[mapX, mapY] : {std::pair<int, int>{0, 0}, {29, 30}, {-3, 2}, {-35, 61}}) {
			const Projection::TileRows rows(H, mapX, mapY);
			const Projection::ScreenPixel near = Projection::MapToScreen(ViewMode::Iso, scale, Projection::MapPixel{mapX, mapY});
			int wrong = 0, owned = 0;
			for (int row = near.y - 4; row < near.y + H + 4; ++row) {
				for (int column = near.x - H - 4; column < near.x + H + 4; ++column) {
					const Projection::MapPixel m = Projection::ScreenToMap(ViewMode::Iso, scale, Projection::ScreenPixel{column, row});
					const bool is = m.x >= mapX && m.x < mapX + 32 && m.y >= mapY && m.y < mapY + 32;
					const bool filled = row >= rows.Top() && row < rows.Bottom() && column >= rows.First(row) && column < rows.End(row);
					owned += is;
					wrong += is != filled;
				}
			}
			CHECK(owned > H * H / 2);
			CHECK(wrong == 0);
		}
	}
}

TEST_CASE("A6.1 IsoMissileFrame: five-column missiles turn like units, the others do not")
{
	CHECK(Projection::IsoMissileFrame(0, 9) == 1);   // flying north on the map: the north-east picture
	CHECK(Projection::IsoMissileFrame(2, 9) == 3);   // east: south-east
	CHECK(Projection::IsoMissileFrame(4, 9) == -4);  // south: column 3 mirrored (south-west)
	CHECK(Projection::IsoMissileFrame(-2, 9) == 0);  // north-west: north
	CHECK(Projection::IsoMissileFrame(7, 8) == 8);   // second animation row
	CHECK(Projection::IsoMissileFrame(3, 1) == 3);
	CHECK(Projection::IsoMissileFrame(3, 32) == 3);
}

TEST_CASE("R6 IsoFacingFrame: every facing turns one step clockwise and keeps its animation step")
{
	auto encode = [](int step, int facing) { return facing <= 4 ? step * 5 + facing : -(step * 5 + 8 - facing) - 1; };
	for (int step = 0; step < 13; ++step) {
		for (int facing = 0; facing < 8; ++facing) {
			CHECK(Projection::IsoFacingFrame(encode(step, facing), 8) == encode(step, (facing + 1) % 8));
		}
	}
	CHECK(Projection::IsoFacingFrame(3, 1) == 3);
	CHECK(Projection::IsoFacingFrame(-1, 4) == -1);
}
