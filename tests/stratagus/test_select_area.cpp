//       _________ __                 __
//      /   _____//  |_____________ _/  |______     ____  __ __  ______
//      \_____  \\   __\_  __ \__  \\   __\__  \   / ___\|  |  \/  ___/
//      /        \|  |  |  | \// __ \|  |  / __ \_/ /_/  >  |  /\___ |
//     /_______  /|__|  |__|  (____  /__| (____  /\___  /|____//____  >
//             \/                  \/          \//_____/            \/
//  ______________________                           ______________________
//                        T H E   W A R   B E G I N S
//         Stratagus - A free fantasy real time strategy game engine
//
/**@name test_select_area.cpp - Selecting units in a box that reaches off the map. */
//
//      This program is free software; you can redistribute it and/or modify
//      it under the terms of the GNU General Public License as published by
//      the Free Software Foundation; only version 2 of the License.
//

#include <doctest.h>

#include "stratagus.h"

#include "map.h"
#include "unit_find.h"

namespace
{
struct SmallMap
{
	int width = Map.Info.MapWidth;
	int height = Map.Info.MapHeight;

	SmallMap()
	{
		Map.Info.MapWidth = 16;
		Map.Info.MapHeight = 24;
		Map.Create();
	}
	~SmallMap()
	{
		Map.Fields.clear();
		Map.Info.MapWidth = width;
		Map.Info.MapHeight = height;
	}
};

CUnit *FakeUnit() // never dereferenced: the predicates only count and Select only sets CacheLock on real ones
{
	static CUnit unit;
	return &unit;
}
} // namespace

TEST_CASE("select: a box wholly off the map finds nothing and reads nothing outside it")
{
	const SmallMap map;
	for (auto &field : Map.Fields) {
		field.UnitCache.push_back(FakeUnit());
	}
	// right of, left of, above, below the 16 x 24 map (the first is the box of mission 1's AI, scaled down)
	const std::pair<Vec2i, Vec2i> boxes[] = {
		{{21, -2}, {30, 8}}, {{-9, 2}, {-1, 8}}, {{2, -9}, {8, -1}}, {{2, 24}, {8, 30}}, {{16, 24}, {20, 30}}};
	for (const auto &[from, to] : boxes) {
		CAPTURE(from.x);
		CAPTURE(from.y);
		int asked = 0;
		const auto count = [&](const CUnit *) { ++asked; return false; };
		CHECK(Select(from, to, count).empty());
		CHECK(FindUnit_If(from, to, count) == nullptr);
		CHECK(asked == 0);
	}
}

TEST_CASE("select: a box across the edge is cut to the map")
{
	const SmallMap map;
	for (auto &field : Map.Fields) {
		field.UnitCache.push_back(FakeUnit());
	}
	int asked = 0;
	const auto count = [&](const CUnit *) { ++asked; return false; };
	Select(Vec2i(14, 22), Vec2i(20, 30), count);
	CHECK(asked == 4); // tiles (14..15) x (22..23)
	asked = 0;
	FindUnit_If(Vec2i(-5, -5), Vec2i(0, 1), count);
	CHECK(asked == 2); // tiles (0) x (0..1)
}
