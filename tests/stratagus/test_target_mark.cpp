//       _________ __                 __
//      Stratagus - A free fantasy real time strategy game engine
/**@name test_target_mark.cpp - The flash on an order's target does not outlive its game. */
//
//      (c) Copyright 2026 by the Stratagus project contributors
//
//      This program is free software; you can redistribute it and/or modify
//      it under the terms of the GNU General Public License as published by
//      the Free Software Foundation; only version 2 of the License.
//

#include <doctest.h>

#include "stratagus.h"
#include "unit.h"

TEST_CASE("target mark: three flashes, then gone")
{
	const unsigned long cycle = GameCycle;
	GameCycle = 1000;
	MarkTargetTile(Vec2i(3, 4));
	int flashes = 0;
	bool before = false;
	for (; GameCycle < 1200; ++GameCycle) {
		const bool now = TargetMarkShown();
		flashes += now && !before;
		before = now;
	}
	CHECK(flashes == 3);
	GameCycle = 1000;
	CHECK_FALSE(TargetMarkShown());
	GameCycle = cycle;
}

TEST_CASE("target mark: not drawn again in a new or an older game")
{
	const unsigned long cycle = GameCycle;
	GameCycle = 1000;
	MarkTargetTile(Vec2i(3, 4));
	CHECK(TargetMarkShown());
	GameCycle = 0; // a new game
	CHECK_FALSE(TargetMarkShown());
	GameCycle = 1000; // that game reaches the same cycle
	CHECK_FALSE(TargetMarkShown());

	MarkTargetTile(Vec2i(3, 4));
	ClearTargetMark(); // what Map.Clean calls
	CHECK_FALSE(TargetMarkShown());
	GameCycle = cycle;
}
