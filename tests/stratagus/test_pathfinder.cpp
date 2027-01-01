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
/**@name test_pathfinder.cpp - The test file for pathfinder.cpp. */
//
//      (c) Copyright 2024 by Joris Dauphin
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
//      You should have received a copy of the GNU General Public License
//      along with this program; if not, write to the Free Software
//      Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA
//      02111-1307, USA.
//

#include <doctest.h>

#include "action/action_move.h"
#include "actions.h"
#include "map.h"
#include "pathfinder.h"
#include "stratagus.h"
#include "unit.h"
#include "unittype.h"

namespace doctest
{
template <typename T>
struct StringMaker<Vec2T<T>>
{
	static String convert(const Vec2T<T> &value)
	{
		String res = "{";
		res += toString(value.x);
		res += ", ";
		res += toString(value.y);
		res += "}";
		return res;
	}
};
} // namespace doctest

namespace
{
Vec2i FollowedPath(const Vec2i &origin, const PathFinderOutput &data)
{
	Vec2i res = origin;
	for (int i = 0; i != data.Length; ++i) {
		const auto direction = data.Path[data.Length - 1 - i];
		res.x += Heading2X[direction];
		res.y += Heading2Y[direction];
	}
	return res;
}
} // namespace

TEST_CASE("PathFinding on clear map 128x128")
{
	CPlayer player;
	player.Index = 0;
	CUnitType type;
	type.TileWidth = 2;
	type.TileHeight = 2;
	type.BoolFlag.resize(UnitTypeVar.GetNumberBoolFlag()); // SOLID_INDEX
	CUnit unit;
	unit.Player = &player;
	unit.Type = &type;
	unit.tilePos = {42, 1};

	Map.Info.MapWidth = 128;
	Map.Info.MapHeight = 128;

	Map.Create();

	extern void InitAStar(int mapWidth, int mapHeight);
	InitAStar(Map.Info.MapWidth, Map.Info.MapHeight);

	SUBCASE("Already reached")
	{
		const auto dest = unit.tilePos;
		unit.Orders.push_back(COrder::NewActionMove(dest));

		const auto [d, dir] = NextPathElement(unit);

		CHECK(d == PF_REACHED);
		CHECK(unit.pathFinderData->output.Length == 0);
		CHECK(dir == Vec2i(0, 0));
		CHECK(dest == FollowedPath(unit.tilePos + dir, unit.pathFinderData->output));

		unit.Orders.clear();
	}

	SUBCASE("short path (10)")
	{
		const short dist = 10;
		REQUIRE(dist < std::size(unit.pathFinderData->output.Path));
		const auto dest = unit.tilePos + Vec2i{0, dist};
		unit.Orders.push_back(COrder::NewActionMove(dest));

		const auto [d, dir] = NextPathElement(unit);

		CHECK(d == dist);

		CHECK(unit.pathFinderData->output.Length == dist);
		CHECK(dest == FollowedPath(unit.tilePos, unit.pathFinderData->output));

		unit.Orders.clear();
	}

	SUBCASE("long path (30)")
	{
		const short dist = 30;
		REQUIRE(30 > std::size(unit.pathFinderData->output.Path));
		const auto dest = unit.tilePos + Vec2i{0, dist};
		unit.Orders.push_back(COrder::NewActionMove(dest));

		const auto [d, dir] = NextPathElement(unit);

		CHECK(0 < d);
		CHECK(d <= std::size(unit.pathFinderData->output.Path));
		CHECK(unit.pathFinderData->output.Length + unit.pathFinderData->output.OverflowLength == dist);

		CHECK(unit.pathFinderData->output.Length == d);
		CHECK(unit.tilePos + Vec2i(0, d) == FollowedPath(unit.tilePos, unit.pathFinderData->output));

		unit.Orders.clear();
	}

	Map.Fields.clear();

	extern void FreeAStar(); // free the a* data structures
	FreeAStar();
}

/* ------------------------------------------------------------------------ */
/*  SIM.P compact destination, stage 1: real command -> COrder_Move ->       */
/*  DoActionMove. Two aligned same-owner units walk into one empty goal;    */
/*  a third claimant is denied the pair and takes a neighbour.              */
/* ------------------------------------------------------------------------ */

#include <cstdio>
#include <vector>

#include "action/simp_compact.h"
#include "animation/animation_frame.h"
#include "animation/animation_move.h"
#include "animation/animation_wait.h"
#include "commands.h"
#include "player.h"
#include "settings.h"
#include "unit_manager.h"

extern void InitAStar(int mapWidth, int mapHeight);
extern void FreeAStar(); // free the a* data structures

namespace
{
/// A fresh small map, one human owner player and a plain 1x1 land unit type
/// with a minimal working move animation (one tile per executed move step).
struct SimpCompactFixture
{
	CPlayer player;
	CPlayer enemyPlayer;
	CUnitType type;
	CAnimations anims;
	CUnitManager manager;
	NetGameTypes savedNetGameType;
	bool savedEnableAssert = false;
	bool savedEnableDebugPrint = false;

	SimpCompactFixture()
	{
		savedNetGameType = GameSettings.NetGameType;
		GameSettings.NetGameType = NetGameTypes::SettingsSinglePlayerGame;
		// Live assertions and engine debug lines active for the fixture scope.
		savedEnableAssert = EnableAssert;
		savedEnableDebugPrint = EnableDebugPrint;
		EnableAssert = true;
		EnableDebugPrint = true;

		UnitManager = &manager;
		manager.Init();

		Map.Info.MapWidth = 32;
		Map.Info.MapHeight = 32;
		Map.Create();

		InitAStar(Map.Info.MapWidth, Map.Info.MapHeight);

		type.Ident = "unit-simp-stage1-walker";
		type.BoolFlag.resize(UnitTypeVar.GetNumberBoolFlag()); // SOLID_INDEX
		type.TileWidth = 1;
		type.TileHeight = 1;
		type.MoveType = EMovement::Land;
		type.NumDirections = 1; // heading math divides by this
		type.RandomMovementProbability = 0;
		// Real per-unit variables, zeroed: a zero sight range keeps the
		// engine's sight marking inert on this small test map.
		type.DefaultStat.Variables.resize(UnitTypeVar.GetNumberVariable());
		type.MapDefaultStat = type.DefaultStat;
		for (int p = 0; p < PlayerMax; ++p) {
			type.Stats[p] = type.DefaultStat;
		}
		// Movement masks: a plain solid land walker (terrain + unit occupancy).
		UpdateUnitStats(type, 1);

		// Minimal animations: one tile of movement per cycle, then a short wait.
		auto moveAnim = std::make_unique<CAnimation_Move>();
		moveAnim->Init("32", nullptr);
		anims.Move.push_back(std::move(moveAnim));
		auto waitAnim = std::make_unique<CAnimation_Wait>();
		waitAnim->Init("1", nullptr);
		anims.Move.push_back(std::move(waitAnim));
		auto stillAnim = std::make_unique<CAnimation_Frame>();
		stillAnim->Init("0", nullptr);
		anims.Still.push_back(std::move(stillAnim));
		auto stillWait = std::make_unique<CAnimation_Wait>();
		stillWait->Init("1", nullptr);
		anims.Still.push_back(std::move(stillWait));
		type.Animations = &anims;

		player.Index = 0;
		enemyPlayer.Index = 1;
		enemyPlayer.SetDiplomacyEnemyWith(player);
		player.SetDiplomacyEnemyWith(enemyPlayer);

		ThisPlayer = &player;
	}

	~SimpCompactFixture()
	{
		simp::CompactClean();
		ThisPlayer = nullptr;
		EnableAssert = savedEnableAssert;
		EnableDebugPrint = savedEnableDebugPrint;
		Map.Fields.clear();
		FreeAStar();
		UnitManager = nullptr;
		GameSettings.NetGameType = savedNetGameType;
		GameSettings.SetUserGameSetting(Settings::UserGameSettingSimpCompactDestination, false);
	}

	/// A real allocated unit standing on the map with a Still order.
	CUnit &MakeUnit(int playerIndex, const Vec2i &pos)
	{
		CPlayer &p = playerIndex == 0 ? player : enemyPlayer;
		CUnit *unit = UnitManager->AllocUnit();
		unit->Player = &p;
		unit->Init(type);
		unit->Stats = &type.Stats[0];
		unit->Removed = 0; // standing on the map (Init marks new units removed)
		unit->tilePos = pos;
		Map.Insert(*unit);
		MarkUnitFieldFlags(*unit);
		MapMarkUnitSight(*unit);
		// CUnit::Init(type) already queued the starting Still order.
		return *unit;
	}

	/// Run n engine cycles through the real action loop.
	void RunCycles(int n)
	{
		for (int i = 0; i < n; ++i) {
			++GameCycle;
			UnitActions();
		}
	}

	/// Per-tick trace of the given units while the loop runs (raw evidence).
	void Trace(const char *label, int n, const std::vector<CUnit *> &units)
	{
		for (int i = 0; i < n; ++i) {
			++GameCycle;
			UnitActions();
			std::printf("TRACE %s cycle=%lu", label, (unsigned long)GameCycle);
			for (const CUnit *u : units) {
				std::printf(" u%d=%d,%d ix=%d iy=%d mv=%d ord=%d n=%d fin=%d",
							UnitNumber(*u), u->tilePos.x, u->tilePos.y, u->IX, u->IY,
							u->Moving, static_cast<int>(u->CurrentAction()),
							static_cast<int>(u->Orders.size()),
							u->Orders[0]->Finished ? 1 : 0);
			}
			std::printf("\n");
		}
	}
};

/// Turn the compact-destination option on for the scope, restore after.
struct ScopedCompactOn
{
	ScopedCompactOn() { GameSettings.SetUserGameSetting(Settings::UserGameSettingSimpCompactDestination, true); }
	~ScopedCompactOn() { GameSettings.SetUserGameSetting(Settings::UserGameSettingSimpCompactDestination, false); }
};

/// A resting mover: exact tile, no movement left, finished move order.
bool RestedOn(const CUnit &unit, const Vec2i &tile)
{
	return unit.tilePos == tile && unit.Moving == 0 && unit.IX == 0 && unit.IY == 0
		   && unit.Orders[0]->Finished;
}

/// Chebyshev distance for the stage-1 assertions (local helper; the allocator
/// prototype's own copy lives in simp_destslot.h).
int Chebyshev(const Vec2i &a, const Vec2i &b)
{
	const int dx = a.x > b.x ? a.x - b.x : b.x - a.x;
	const int dy = a.y > b.y ? a.y - b.y : b.y - a.y;
	return dx > dy ? dx : dy;
}

/// Number of units resting finished on the exact tile.
int RestingCount(const Vec2i &tile)
{
	int resting = 0;
	for (const CUnit *u : Map.Field(tile)->UnitCache) {
		resting += RestedOn(*u, tile);
	}
	return resting;
}
} // namespace

TEST_CASE("SIM.P compact stage 1: flag off runs legacy code (no claims, no pairing)")
{
	SimpCompactFixture fx;
	// Default: the option is off.
	CHECK(GameSettings.GetUserGameSetting(Settings::UserGameSettingSimpCompactDestination) == false);

	CUnit &a = fx.MakeUnit(0, {6, 8});
	CUnit &b = fx.MakeUnit(0, {7, 8});
	CUnit &c = fx.MakeUnit(0, {7, 9});
	const Vec2i goal{12, 8};

	CommandMove(a, goal, EFlushMode::On);
	CommandMove(b, goal, EFlushMode::On);
	CommandMove(c, goal, EFlushMode::On);

	fx.RunCycles(600);

	// The compact machinery never engaged: no marks, no claims, no lanes.
	CHECK(simp::CompactClaimsOnTile(goal) == 0);
	CHECK(simp::CompactLaneOf(a) == -1);
	CHECK(simp::CompactLaneOf(b) == -1);
	CHECK(simp::CompactLaneOf(c) == -1);
	// Legacy code: the goal tile carries at most one resting unit.
	CHECK(RestingCount(goal) <= 1);
}

TEST_CASE("SIM.P compact stage 1: unmarked order runs legacy code")
{
	SimpCompactFixture fx;
	ScopedCompactOn compactOn;

	CUnit &a = fx.MakeUnit(0, {6, 8});
	CUnit &b = fx.MakeUnit(0, {7, 8});
	const Vec2i goal{12, 8};

	// Orders created directly (bypassing CommandMove) carry no mark: no slot
	// injection, no pairing.
	a.Orders.push_back(COrder::NewActionMove(goal));
	b.Orders.push_back(COrder::NewActionMove(goal));

	fx.RunCycles(600);

	CHECK(simp::CompactClaimsOnTile(goal) == 0);
	CHECK(simp::CompactLaneOf(a) == -1);
	CHECK(simp::CompactLaneOf(b) == -1);
	CHECK(RestingCount(goal) <= 1);
}

TEST_CASE("SIM.P compact stage 1: two same-owner units pair on one goal, third takes a neighbour")
{
	SimpCompactFixture fx;
	ScopedCompactOn compactOn;

	CUnit &a = fx.MakeUnit(0, {6, 8});
	CUnit &b = fx.MakeUnit(0, {7, 8});
	CUnit &c = fx.MakeUnit(0, {7, 9});
	const Vec2i goal{12, 8};

	CommandMove(a, goal, EFlushMode::On);
	CommandMove(b, goal, EFlushMode::On);
	CommandMove(c, goal, EFlushMode::On);

	fx.Trace("pair", 300, {&a, &b, &c});
	// Give late movers ample time, then verify the settled state.
	fx.RunCycles(300);

	// Both finished and rest on the exact goal tile, distinct lanes.
	CHECK(RestedOn(a, goal));
	CHECK(RestedOn(b, goal));
	const int laneA = simp::CompactLaneOf(a);
	const int laneB = simp::CompactLaneOf(b);
	CHECK(laneA != -1);
	CHECK(laneB != -1);
	CHECK(laneA != laneB);

	// The third claimant was denied the pair: it rests on a legal neighbour,
	// never on the shared tile.
	CHECK(c.tilePos != goal);
	CHECK(Chebyshev(c.tilePos, goal) == 1);
	CHECK(simp::CompactLaneOf(c) != -1);
	CHECK(simp::CompactClaimsOnTile(goal) == 2);
	CHECK(simp::CompactClaimsOnTile(c.tilePos) == 1);

	// Lawful cache membership: exactly the pair on the goal tile, the third
	// alone on its own tile, everyone present including self.
	{
		const CMapField &mf = *Map.Field(goal);
		REQUIRE(mf.UnitCache.size() == 2);
		const bool aOnGoal = mf.UnitCache[0] == &a || mf.UnitCache[1] == &a;
		const bool bOnGoal = mf.UnitCache[0] == &b || mf.UnitCache[1] == &b;
		CHECK(aOnGoal);
		CHECK(bOnGoal);
	}
	{
		const CMapField &mf = *Map.Field(c.tilePos);
		REQUIRE(mf.UnitCache.size() == 1);
		CHECK(mf.UnitCache[0] == &c);
	}

	// They stay: 120 further ticks change nothing.
	const Vec2i pa = a.tilePos;
	const Vec2i pb = b.tilePos;
	const Vec2i pc = c.tilePos;
	fx.RunCycles(120);
	CHECK(a.tilePos == pa);
	CHECK(b.tilePos == pb);
	CHECK(c.tilePos == pc);
	CHECK(RestedOn(a, goal));
	CHECK(RestedOn(b, goal));
}

TEST_CASE("SIM.P compact stage 1: reverse issuance gives identical assignments")
{
	SimpCompactFixture fx;
	ScopedCompactOn compactOn;

	CUnit &a = fx.MakeUnit(0, {6, 8});
	CUnit &b = fx.MakeUnit(0, {7, 8});
	CUnit &c = fx.MakeUnit(0, {7, 9});
	const Vec2i goal{12, 8};

	// Reverse issuance order.
	CommandMove(c, goal, EFlushMode::On);
	CommandMove(b, goal, EFlushMode::On);
	CommandMove(a, goal, EFlushMode::On);

	fx.RunCycles(600);

	// Identical assignments: the pair on the goal (lanes renumbered by unit
	// slot), the third on its neighbour.
	CHECK(RestedOn(a, goal));
	CHECK(RestedOn(b, goal));
	CHECK(c.tilePos != goal);
	CHECK(Chebyshev(c.tilePos, goal) == 1);
	CHECK(simp::CompactLaneOf(a) == 0);
	CHECK(simp::CompactLaneOf(b) == 1);
}

TEST_CASE("SIM.P compact stage 1: one of the pair leaves, the other keeps the tile")
{
	SimpCompactFixture fx;
	ScopedCompactOn compactOn;

	CUnit &a = fx.MakeUnit(0, {6, 8});
	CUnit &b = fx.MakeUnit(0, {7, 8});
	const Vec2i goal{12, 8};

	CommandMove(a, goal, EFlushMode::On);
	CommandMove(b, goal, EFlushMode::On);
	fx.RunCycles(600);
	REQUIRE(RestedOn(a, goal));
	REQUIRE(RestedOn(b, goal));

	// A walks away; B keeps resting on the shared tile.
	const Vec2i away{24, 24};
	CommandMove(a, away, EFlushMode::On);
	fx.RunCycles(600);

	CHECK(RestedOn(b, goal));
	CHECK(simp::CompactClaimsOnTile(goal) == 1);
	CHECK(simp::CompactLaneOf(b) == 1); // lane unchanged for the survivor
	CHECK(a.tilePos == away);
	CHECK(simp::CompactClaimsOnTile(away) == 1);
}

TEST_CASE("SIM.P compact stage 1: stop and hold keep the pair, queued move executes once")
{
	SimpCompactFixture fx;
	ScopedCompactOn compactOn;

	CUnit &a = fx.MakeUnit(0, {6, 8});
	CUnit &b = fx.MakeUnit(0, {7, 8});
	const Vec2i goal{12, 8};

	CommandMove(a, goal, EFlushMode::On);
	CommandMove(b, goal, EFlushMode::On);
	fx.RunCycles(600);
	REQUIRE(RestedOn(a, goal));
	REQUIRE(RestedOn(b, goal));

	// A stop on the shared tile keeps both claims and both units in place.
	CommandStopUnit(a);
	fx.RunCycles(120);
	CHECK(a.tilePos == goal);
	CHECK(b.tilePos == goal);
	CHECK(simp::CompactClaimsOnTile(goal) == 2);

	// A queued follow-up on a paired unit is preserved and executes once:
	// B gets a queued move (flush Off, unmarked) and performs it exactly.
	const Vec2i next{20, 8};
	CommandMove(b, next, EFlushMode::Off);
	fx.RunCycles(600);
	CHECK(b.tilePos == next);
	CHECK(RestedOn(b, next));
	// The queue ran once: no further drift from the final tile.
	fx.RunCycles(120);
	CHECK(b.tilePos == next);
	CHECK(simp::CompactClaimsOnTile(goal) == 1);
	// The follow-up was an unmarked queued move: it owns no claim.
	CHECK(simp::CompactClaimsOnTile(next) == 0);
	CHECK(simp::CompactLaneOf(b) == -1);
}
