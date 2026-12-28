/**@name test_sim_p.cpp - Tests for the friendly pass-through (SIM.P) option. */
//
//      This program is free software; you can redistribute it and/or modify
//      it under the terms of the GNU General Public License as published by
//      the Free Software Foundation; only version 2 of the License.
//

#include <doctest.h>

#include "map.h"
#include "settings.h"
#include "unit.h"
#include "unittype.h"

namespace
{
/** A unit standing on the map for the tests. */
struct TestUnit
{
	CPlayer player;
	CUnitType type;
	CUnit unit;

	TestUnit()
	{
		type.BoolFlag.resize(UnitTypeVar.GetNumberBoolFlag()); // SOLID_INDEX
		unit.Type = &type;
	}
};

/** Turns the friendly pass-through option on for the scope, restores after. */
struct ScopedPassThroughOn
{
	ScopedPassThroughOn() { GameSettings.SetUserGameSetting(Settings::UserGameSettingFriendlyPassThrough, true); }
	~ScopedPassThroughOn() { GameSettings.SetUserGameSetting(Settings::UserGameSettingFriendlyPassThrough, false); }
};
} // namespace

TEST_CASE("Friendly pass-through flag: off by default")
{
	Settings settings;
	CHECK(settings.GetUserGameSetting(Settings::UserGameSettingFriendlyPassThrough) == false);
}

TEST_CASE("Friendly pass-through flag: set and clear")
{
	Settings settings;
	settings.SetUserGameSetting(Settings::UserGameSettingFriendlyPassThrough, true);
	CHECK(settings.GetUserGameSetting(Settings::UserGameSettingFriendlyPassThrough) == true);
	settings.SetUserGameSetting(Settings::UserGameSettingFriendlyPassThrough, false);
	CHECK(settings.GetUserGameSetting(Settings::UserGameSettingFriendlyPassThrough) == false);
}

TEST_CASE("Friendly pass-through flag: survives the bitfield save/load round-trip")
{
	Settings original;
	original.AiExplores = 1;
	original.SetUserGameSetting(Settings::UserGameSettingFriendlyPassThrough, true);

	// The serialized form (replays, save metadata, network sync) is the
	// packed bitfield.
	const std::uint32_t packed = original.getBitfield();

	Settings loaded;
	loaded.setBitfield(packed);
	CHECK(loaded.GetUserGameSetting(Settings::UserGameSettingFriendlyPassThrough) == true);
	CHECK(loaded.AiExplores == 1);
}

TEST_CASE("Friendly pass-through: allied unit on the tile is steppable, enemy is not")
{
	// A fresh 16x16 map with two players on it.
	Map.Info.MapWidth = 16;
	Map.Info.MapHeight = 16;
	Map.Create();

	TestUnit friendUnit;
	friendUnit.unit.Player = &friendUnit.player; // player 0, like the mover
	TestUnit enemyUnit;
	enemyUnit.unit.Player = &enemyUnit.player;
	// Enemy's player is not the mover's: mark the diplomacy so IsAllied is
	// well defined (neither allied with the other).
	enemyUnit.unit.tilePos = {5, 5};

	const Vec2i friendlyPos {3, 3};
	const Vec2i enemyPos {5, 5};
	Map.Field(friendlyPos)->UnitCache.push_back(&friendUnit.unit);
	Map.Field(enemyPos)->UnitCache.push_back(&enemyUnit.unit);

	ScopedPassThroughOn passOn;

	// A friendly unit standing on a tile does not block the mover.
	CHECK(UnitPassableAt(friendUnit.unit, {friendlyPos}) == true);
	// An enemy unit on a tile does block.
	CHECK(UnitPassableAt(friendUnit.unit, {enemyPos}) == false);
}
