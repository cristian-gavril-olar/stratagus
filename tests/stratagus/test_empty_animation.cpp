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
#include "animation/animation_wait.h"
#include "unit.h"
#include "unittype.h"

namespace
{
struct UnitWithoutSteps
{
	CAnimations animations;
	CUnitType type;
	CUnit unit;

	UnitWithoutSteps()
	{
		type.Ident = "unit-test-no-steps";
		type.Animations = &animations;
		unit.Type = &type;
	}
	~UnitWithoutSteps() { type.Animations = nullptr; } // owned here, not by the type
};
} // namespace

TEST_CASE("animation: an empty one and no current one: the unit stands still and nothing crashes")
{
	UnitWithoutSteps s;

	CHECK(UnitShowAnimationScaled(s.unit, &s.animations.Move, 8) == 0);
	CHECK(UnitShowAnimation(s.unit, &s.animations.Harvest[1]) == 0);
	CHECK(s.unit.Anim.CurrAnim == nullptr);
}

TEST_CASE("animation: an empty one leaves the current one running as before")
{
	UnitWithoutSteps s;
	s.animations.Still.push_back(std::make_unique<CAnimation_Wait>());
	s.animations.Still.push_back(std::make_unique<CAnimation_Wait>());
	s.unit.Anim.CurrAnim = &s.animations.Still;
	s.unit.Anim.Wait = 3;
	s.unit.Anim.Unbreakable = false;

	for (int left = 2; left > 0; --left) {
		CHECK(UnitShowAnimationScaled(s.unit, &s.animations.Attack, 8) == 0);
		CHECK(s.unit.Anim.CurrAnim == &s.animations.Still);
		CHECK(s.unit.Anim.Wait == left);
		CHECK(s.unit.Anim.Anim == 0);
	}
	CHECK(UnitShowAnimationScaled(s.unit, &s.animations.Attack, 8) == 0);
	CHECK(s.unit.Anim.Wait == 0);
	CHECK(s.unit.Anim.Anim == 1); // the wait ran out: on to the next step
}
