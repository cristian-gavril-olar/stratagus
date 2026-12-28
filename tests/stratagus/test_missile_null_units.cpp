//       _________ __                 __
//      /   _____//  |_____________ _/  |______ _/  |______ _/  |______
//  ______________________                           ______________________
//                        T H E   W A R   B E G I N S
//         Stratagus - A free fantasy real time strategy game engine
//
/**@name test_missile_null_units.cpp - Regression: missiles with null SourceUnit/TargetUnit. */
//
//      MissileFire::Action dereferenced a null SourceUnit and
//      MissileFlameShield::Action dereferenced a null TargetUnit. Both unit
//      pointers are optional: CclCreateMissile (source/dest slot -1 or no
//      damage deal) and impact missiles can leave them unset.
//
//      This program is free software; you can redistribute it and/or modify
//      it under the terms of the GNU General Public License as published by
//      the Free Software Foundation; only version 2 of the License.

#include <doctest.h>

#include "stratagus.h"
#include "missile.h"

namespace {

/// A real missile-type is needed: Action() reads Type->Sleep before the guards.
struct TestMissileType {
	MissileType *type;

	explicit TestMissileType(MissileClass cls, const std::string &ident)
		: type(NewMissileTypeSlot(ident))
	{
		type->Class = cls;
		type->Sleep = 1;
	}
};

}

TEST_CASE("missile fire: null SourceUnit does not crash and expires the missile")
{
	TestMissileType mtype(MissileClass::Fire, "missile-test-null-source-fire");
	auto missile = Missile::Init(*mtype.type, PixelPos{}, PixelPos{});
	REQUIRE(missile != nullptr);
	REQUIRE(!missile->SourceUnit);

	missile->TTL = 100;
	missile->Action();

	CHECK(missile->TTL == 0);
}

TEST_CASE("missile flameshield: null TargetUnit does not crash and expires the missile")
{
	TestMissileType mtype(MissileClass::FlameShield, "missile-test-null-target-fs");
	auto missile = Missile::Init(*mtype.type, PixelPos{}, PixelPos{});
	REQUIRE(missile != nullptr);
	REQUIRE(!missile->TargetUnit);

	missile->TTL = 100;
	missile->Action();

	CHECK(missile->TTL == 0);
}
