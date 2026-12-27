//      _________ __                 __
//      Stratagus - A free fantasy real time strategy game engine
/**@name test_iso_poses.cpp - A-4.G: the index of the in-between picture during a wait. */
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

#include "iso_overlay.h"

TEST_CASE("ISO POSES the first cycle of a wait shows the first picture")
{
	CHECK(IsoOverlay::PoseIndex(0, 25, 3) == 0);
	CHECK(IsoOverlay::PoseIndex(0, 25, 1) == 0);
}

TEST_CASE("ISO POSES the pictures split the wait in order")
{
	// a wait of 9 cycles over 3 pictures: 0-2 first, 3-5 second, 6-8 third
	CHECK(IsoOverlay::PoseIndex(2, 9, 3) == 0);
	CHECK(IsoOverlay::PoseIndex(3, 9, 3) == 1);
	CHECK(IsoOverlay::PoseIndex(5, 9, 3) == 1);
	CHECK(IsoOverlay::PoseIndex(6, 9, 3) == 2);
	CHECK(IsoOverlay::PoseIndex(8, 9, 3) == 2);
}

TEST_CASE("ISO POSES the last cycle and beyond stay on the last picture")
{
	CHECK(IsoOverlay::PoseIndex(7, 7, 4) == 3);
	CHECK(IsoOverlay::PoseIndex(12, 7, 4) == 3);
}

TEST_CASE("ISO POSES a total of zero or less, or no pictures, gives index zero without a division")
{
	CHECK(IsoOverlay::PoseIndex(5, 0, 4) == 0);
	CHECK(IsoOverlay::PoseIndex(5, -3, 4) == 0);
	CHECK(IsoOverlay::PoseIndex(5, 10, 0) == 0);
}

TEST_CASE("ISO POSES a negative elapsed time gives the first picture")
{
	CHECK(IsoOverlay::PoseIndex(-4, 10, 5) == 0);
}

#include "animation/animation_wait.h"
#include "util.h"

TEST_CASE("ISO POSES a random wait is recognised, and reading it does not draw from the sync random generator")
{
	CAnimation_Wait random;
	random.Init("r 5", nullptr);
	CAnimation_Wait plain;
	plain.Init("7", nullptr);
	const unsigned seed = SyncRandSeed;
	CHECK(random.IsRandom());
	CHECK_FALSE(plain.IsRandom());
	CHECK(SyncRandSeed == seed);
}
