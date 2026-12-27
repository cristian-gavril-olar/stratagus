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
/**@name test_empty_animation.cpp - A unit whose animation has no steps. */
//
//      This program is free software; you can redistribute it and/or modify
//      it under the terms of the GNU General Public License as published by
//      the Free Software Foundation; only version 2 of the License.
//

#include <doctest.h>

#include "stratagus.h"

#include "animation.h"
#include "unit.h"
#include "unittype.h"

TEST_CASE("animation: an empty one makes the unit stand still and never crashes")
{
	CAnimations animations;
	CUnitType type;
	type.Ident = "unit-test-no-steps";
	type.Animations = &animations;

	CUnit unit;
	unit.Type = &type;

	// a new unit has no current animation yet: this read a null pointer
	CHECK(UnitShowAnimationScaled(unit, &animations.Move, 8) == 0);
	CHECK(unit.Anim.CurrAnim == nullptr);
	CHECK(UnitShowAnimation(unit, &animations.Harvest[1]) == 0);

	// whatever ran before, an unbreakable state is not left behind
	unit.Anim.CurrAnim = &animations.Still;
	unit.Anim.Unbreakable = true;
	unit.Anim.Wait = 3;
	for (int cycle = 0; cycle < 3; ++cycle) {
		CHECK(UnitShowAnimationScaled(unit, &animations.Attack, 8) == 0);
	}
	CHECK(unit.Anim.CurrAnim == nullptr);
	CHECK_FALSE(unit.Anim.Unbreakable);
	CHECK(unit.Anim.Wait == 0);

	type.Animations = nullptr; // owned by the test, not by the type
}
