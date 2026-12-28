/**@name test_sim_p.cpp - Tests for the friendly pass-through (SIM.P) option. */
//
//      This program is free software; you can redistribute it and/or modify
//      it under the terms of the GNU General Public License as published by
//      the Free Software Foundation; only version 2 of the License.
//

#include <doctest.h>

#include "actions.h"
#include "map.h"
#include "settings.h"
#include "unit.h"
#include "unit_manager.h"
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
		type.TileWidth = 1;
		type.TileHeight = 1;
		unit.Type = &type;
		// A live unit always has an order; a standing one for these tests.
		unit.Orders.push_back(COrder::NewActionStill());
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
	friendUnit.player.Index = 0; // the mover is player 0 too
	friendUnit.unit.Player = &friendUnit.player;
	TestUnit enemyUnit;
	enemyUnit.player.Index = 1;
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

namespace
{
/** A live unit manager for the tests that allocate real units. */
struct UnitManagerForTest
{
	CUnitManager manager;
	UnitManagerForTest()
	{
		manager.Init();
		UnitManager = &manager;
	}
	~UnitManagerForTest() { UnitManager = nullptr; }
};

/** A real allocated unit with a slot number, on a fresh map. */
struct AllocatedUnit
{
	CPlayer player;
	CUnit *unit = nullptr;

	AllocatedUnit() : AllocatedUnit(0) {}
	explicit AllocatedUnit(int playerIndex)
	{
		player.Index = playerIndex;
		unit = UnitManager->AllocUnit();
		unit->Player = &player;
		type.BoolFlag.resize(UnitTypeVar.GetNumberBoolFlag()); // SOLID_INDEX
		type.TileWidth = 1;
		type.TileHeight = 1;
		// Real per-unit variables (sight, radar, ...), zeroed: a zero sight
		// range keeps the engine's sight marking on this small test map.
		type.DefaultStat.Variables.resize(UnitTypeVar.GetNumberVariable());
		type.MapDefaultStat = type.DefaultStat;
		for (int p = 0; p < PlayerMax; ++p) {
			type.Stats[p] = type.DefaultStat;
		}
		unit->Init(type);
		unit->Stats = &type.Stats[0]; // per-player variables
		unit->Removed = 0; // standing on the map
		unit->Orders.push_back(COrder::NewActionStill());
	}
	~AllocatedUnit() { UnitManager->ReleaseUnit(*unit); }

	CUnitType type;
	Vec2i tilePos {8, 8};
};
} // namespace

TEST_CASE("Escape: nothing happens when the option is off")
{
	UnitManagerForTest units;
	Map.Info.MapWidth = 16;
	Map.Info.MapHeight = 16;
	Map.Create();

	AllocatedUnit a(0);
	AllocatedUnit b(0);
	a.unit->tilePos = {8, 8};
	b.unit->tilePos = {8, 8};
	Map.Field(a.unit->tilePos)->UnitCache.push_back(a.unit);
	Map.Field(a.unit->tilePos)->UnitCache.push_back(b.unit);

	CHECK(UnitEscapeSharedTile(*a.unit) == false);
	CHECK(UnitEscapeSharedTile(*b.unit) == false);
}

TEST_CASE("Escape: only the higher-numbered unit of a shared tile steps away")
{
	UnitManagerForTest units;
	Map.Info.MapWidth = 16;
	Map.Info.MapHeight = 16;
	Map.Create();

	AllocatedUnit low(0);
	AllocatedUnit high(0);
	REQUIRE(UnitNumber(*low.unit) < UnitNumber(*high.unit));
	low.unit->tilePos = {8, 8};
	high.unit->tilePos = {8, 8};
	Map.Field({8, 8})->UnitCache.push_back(low.unit);
	Map.Field({8, 8})->UnitCache.push_back(high.unit);

	ScopedPassThroughOn passOn;

	CHECK(UnitEscapeSharedTile(*low.unit) == false);
	CHECK(UnitEscapeSharedTile(*high.unit) == true);
}

TEST_CASE("Escape: a flyer above does not force a move")
{
	UnitManagerForTest units;
	Map.Info.MapWidth = 16;
	Map.Info.MapHeight = 16;
	Map.Create();

	AllocatedUnit walker(0);
	walker.unit->tilePos = {8, 8};

	AllocatedUnit flyer(0);
	flyer.type.MoveType = EMovement::Fly;
	flyer.unit->tilePos = {8, 8};

	Map.Field({8, 8})->UnitCache.push_back(walker.unit);
	Map.Field({8, 8})->UnitCache.push_back(flyer.unit);

	ScopedPassThroughOn passOn;

	// The land unit stays: only living land units count as sharing.
	CHECK(UnitEscapeSharedTile(*walker.unit) == false);
}

TEST_CASE("Escape: an isolated unit never jumps over obstacles")
{
	UnitManagerForTest units;
	Map.Info.MapWidth = 16;
	Map.Info.MapHeight = 16;
	Map.Create();

	// A friendly unit shares the mover's tile (lower number, so the mover
	// is the one that must step away).
	AllocatedUnit partner(0);
	partner.unit->tilePos = {8, 8};
	Map.Field({8, 8})->UnitCache.push_back(partner.unit);

	AllocatedUnit mover(0);
	mover.unit->tilePos = {8, 8};
	Map.Field({8, 8})->UnitCache.push_back(mover.unit);

	AllocatedUnit enemies[8];
	int k = 0;
	for (int dy = -1; dy <= 1; ++dy) {
		for (int dx = -1; dx <= 1; ++dx) {
			if (dx == 0 && dy == 0) {
				continue;
			}
			AllocatedUnit &e = enemies[k++];
			e.player.Index = 1; // enemies block even with the option on
			e.unit->tilePos = {8 + dx, 8 + dy};
			Map.Field(e.unit->tilePos)->UnitCache.push_back(e.unit);
		}
	}

	ScopedPassThroughOn passOn;

	// No legal adjacent step: the unit waits, it does not jump to the
	// free tile two steps away.
	CHECK(UnitEscapeSharedTile(*mover.unit) == false);
	CHECK(mover.unit->tilePos == Vec2i(8, 8));
}

TEST_CASE("Escape: no corner cutting between two blocked tiles")
{
	UnitManagerForTest units;
	Map.Info.MapWidth = 16;
	Map.Info.MapHeight = 16;
	Map.Create();

	// A friendly unit shares the mover's tile; the mover must step away.
	AllocatedUnit partner(0);
	partner.unit->tilePos = {8, 8};
	Map.Field({8, 8})->UnitCache.push_back(partner.unit);

	AllocatedUnit mover(0);
	mover.unit->tilePos = {8, 8};
	Map.Field({8, 8})->UnitCache.push_back(mover.unit);

	// Every neighbour blocks except the north-west diagonal, which is free
	// but only reachable by cutting the corner between north and west.
	AllocatedUnit enemies[8];
	int k = 0;
	for (int dy = -1; dy <= 1; ++dy) {
		for (int dx = -1; dx <= 1; ++dx) {
			if ((dx == 0 && dy == 0) || (dx == -1 && dy == -1)) {
				continue;
			}
			AllocatedUnit &e = enemies[k++];
			e.player.Index = 1;
			e.unit->tilePos = {8 + dx, 8 + dy};
			Map.Field(e.unit->tilePos)->UnitCache.push_back(e.unit);
		}
	}

	ScopedPassThroughOn passOn;

	CHECK(UnitEscapeSharedTile(*mover.unit) == false);
	CHECK(mover.unit->tilePos == Vec2i(8, 8));
}
