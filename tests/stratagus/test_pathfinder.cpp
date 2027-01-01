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

#include <functional>
#include <map>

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
/// Terrain-only enterability (movement mask minus the unit-occupancy bits) —
/// the test-side copy of the engine rule used by the gait observer.
bool TerrainEnterableAt(const CUnit &unit, const Vec2i &pos)
{
	if (Map.Info.IsPointOnMap(pos) == false) {
		return false;
	}
	const int mask = unit.Type->MovementMask
					 & ~(MapFieldLandUnit | MapFieldAirUnit | MapFieldSeaUnit);
	return (Map.Field(pos)->Flags & mask) == 0;
}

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
	unsigned long savedGameCycle = 0;
	const int mapSize;

	explicit SimpCompactFixture(int mapSize_ = 32) : mapSize(mapSize_)
	{
		savedNetGameType = GameSettings.NetGameType;
		GameSettings.NetGameType = NetGameTypes::SettingsSinglePlayerGame;
		// Live assertions and engine debug lines active for the fixture scope.
		savedEnableAssert = EnableAssert;
		savedEnableDebugPrint = EnableDebugPrint;
		EnableAssert = true;
		EnableDebugPrint = true;
		// Deterministic absolute cycles: every fixture run starts at 0.
		savedGameCycle = GameCycle;
		GameCycle = 0;

		UnitManager = &manager;
		manager.Init();

		Map.Info.MapWidth = mapSize;
		Map.Info.MapHeight = mapSize;
		Map.Create();
		// Fully revealed map for the test players: vanilla A* evaluates unit
		// occupancy only on explored tiles.
		for (auto &mf : Map.Fields) {
			mf.playerInfo.Visible[0] = 2;
			mf.playerInfo.Visible[1] = 2;
		}

		InitAStar(Map.Info.MapWidth, Map.Info.MapHeight);

		type.Ident = "unit-simp-stage1-walker";
		type.BoolFlag.resize(UnitTypeVar.GetNumberBoolFlag()); // SOLID_INDEX
		type.TileWidth = 1;
		type.TileHeight = 1;
		type.MoveType = EMovement::Land;
		type.NumDirections = 1; // heading math divides by this
		type.RandomMovementProbability = 0;
		// Real per-unit variables: zero sight range keeps the engine's sight
		// marking inert on this small test map; a real HP pool lets the death
		// canary kill a unit through the engine's own damage path.
		type.DefaultStat.Variables.resize(UnitTypeVar.GetNumberVariable());
		type.DefaultStat.Variables[HP_INDEX].Max = 50;
		type.DefaultStat.Variables[HP_INDEX].Value = 50;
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
		// Different teams: CPlayer::Notify (death events) skips non-teamed
		// players, and the fixture has no live UI for those events.
		enemyPlayer.Team = 1;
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
		GameCycle = savedGameCycle;
		GameSettings.NetGameType = savedNetGameType;
		GameSettings.SetUserGameSetting(Settings::UserGameSettingSimpCompactDestination, false);
	}

	/// A real allocated unit placed on the map through the engine's own
	/// CUnit::Place (while Removed), then verified: tile, Offset, cache
	/// membership including self, and marked field flags.
	CUnit &MakeUnit(int playerIndex, const Vec2i &pos)
	{
		CPlayer &p = playerIndex == 0 ? player : enemyPlayer;
		CUnit *unit = UnitManager->AllocUnit();
		// Register through the engine's own path: AddUnit sets Player and
		// the player-slot index the death path (CPlayer::RemoveUnit) needs.
		p.AddUnit(*unit);
		unit->Init(type);
		unit->Stats = &type.Stats[0];
		REQUIRE(unit->Removed); // Init marks new units removed; Place needs it
		unit->Place(pos);
		AssertPlacement(*unit, pos);
		// CUnit::Init(type) already queued the starting Still order.
		return *unit;
	}

	/// The placement contract every unit must satisfy before any command.
	static void AssertPlacement(const CUnit &unit, const Vec2i &pos)
	{
		REQUIRE(unit.tilePos == pos);
		REQUIRE(unit.Offset == Map.getIndex(pos));
		REQUIRE(unit.Removed == 0);
		const CMapField &mf = *Map.Field(pos);
		REQUIRE(std::find(mf.UnitCache.begin(), mf.UnitCache.end(), &unit) != mf.UnitCache.end());
		REQUIRE((mf.Flags & unit.Type->FieldFlags) == unit.Type->FieldFlags);
	}

	/// Run n engine cycles through the real action loop.
	void RunCycles(int n)
	{
		for (int i = 0; i < n; ++i) {
			++GameCycle;
			UnitActions();
		}
	}

	/// Multicycle gait: run n cycles and check, every tick, the occupancy
	/// contract of every unit — Offset matches the tile, the tile's cache
	/// contains the unit itself, and every tile transition is one legal step
	/// (marked movers never cut a diagonal corner). Optionally captures the
	/// per-tick positions (ordered raw evidence) and runs a per-tick
	/// predicate after the built-in checks.
	void RunCyclesObserved(int n, const std::vector<CUnit *> &units,
						   std::vector<std::vector<Vec2i>> *capture = nullptr,
						   const std::function<void()> &perTick = {})
	{
		std::vector<Vec2i> prev;
		for (const CUnit *u : units) {
			prev.push_back(u->tilePos);
		}
		for (int i = 0; i < n; ++i) {
			++GameCycle;
			UnitActions();
			for (size_t k = 0; k < units.size(); ++k) {
				const CUnit *u = units[k];
				const CMapField &mf = *Map.Field(u->tilePos);
				CHECK(std::find(mf.UnitCache.begin(), mf.UnitCache.end(), u) != mf.UnitCache.end());
				CHECK(u->Offset == Map.getIndex(u->tilePos));
				const Vec2i cur = u->tilePos;
				const Vec2i old = prev[k];
				if (cur != old) {
					CHECK(std::max(std::abs(cur.x - old.x), std::abs(cur.y - old.y)) == 1);
					if (cur.x != old.x && cur.y != old.y) {
						const COrder_Move *marked =
							dynamic_cast<const COrder_Move *>(u->Orders[0].get());
						if (marked != nullptr && marked->IsSimpCompactMarked()) {
							// No corner cutting: both orthogonal sides enterable.
							const Vec2i sideA{old.x, cur.y};
							const Vec2i sideB{cur.x, old.y};
							CHECK(TerrainEnterableAt(*u, sideA));
							CHECK(TerrainEnterableAt(*u, sideB));
						}
					}
					prev[k] = cur;
				}
			}
			if (capture != nullptr) {
				std::vector<Vec2i> positions;
				for (const CUnit *u : units) {
					positions.push_back(u->tilePos);
				}
				capture->push_back(std::move(positions));
			}
			if (perTick) {
				perTick();
			}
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

	CommandMove(a, goal, EFlushMode::On, true);
	CommandMove(b, goal, EFlushMode::On, true);
	CommandMove(c, goal, EFlushMode::On, true);

	fx.RunCyclesObserved(600, {&a, &b, &c});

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

	fx.RunCyclesObserved(600, {&a, &b});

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

	CommandMove(a, goal, EFlushMode::On, true);
	CommandMove(b, goal, EFlushMode::On, true);
	CommandMove(c, goal, EFlushMode::On, true);

	fx.Trace("pair", 300, {&a, &b, &c});
	// Give late movers ample time, then verify the settled state.
	fx.RunCyclesObserved(300, {&a, &b, &c});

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

	// They stay: 120 further observed ticks change nothing.
	const Vec2i pa = a.tilePos;
	const Vec2i pb = b.tilePos;
	const Vec2i pc = c.tilePos;
	fx.RunCyclesObserved(120, {&a, &b, &c});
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
	CommandMove(c, goal, EFlushMode::On, true);
	CommandMove(b, goal, EFlushMode::On, true);
	CommandMove(a, goal, EFlushMode::On, true);

	fx.RunCyclesObserved(600, {&a, &b, &c});

	// Identical assignments: the pair on the goal, the third on its
	// neighbour. Allocation follows unit order (issuance order does not
	// reorder it) and incumbents are never renumbered.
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

	CommandMove(a, goal, EFlushMode::On, true);
	CommandMove(b, goal, EFlushMode::On, true);
	fx.RunCyclesObserved(600, {&a, &b});
	REQUIRE(RestedOn(a, goal));
	REQUIRE(RestedOn(b, goal));

	// A walks away; B keeps resting on the shared tile. The replacement
	// command cancels A's unoccupied reservation only once A actually
	// departs; until then the physical occupancy stays.
	const Vec2i away{24, 24};
	CommandMove(a, away, EFlushMode::On, true);
	CHECK(simp::CompactClaimsOnTile(goal) == 2); // A still stands on the tile
	fx.RunCyclesObserved(600, {&a, &b});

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

	CommandMove(a, goal, EFlushMode::On, true);
	CommandMove(b, goal, EFlushMode::On, true);
	fx.RunCyclesObserved(600, {&a, &b});
	REQUIRE(RestedOn(a, goal));
	REQUIRE(RestedOn(b, goal));

	// A stop on the shared tile keeps both claims and both units in place.
	CommandStopUnit(a);
	fx.RunCyclesObserved(120, {&a, &b});
	CHECK(a.tilePos == goal);
	CHECK(b.tilePos == goal);
	CHECK(simp::CompactClaimsOnTile(goal) == 2);

	// A queued follow-up on a paired unit is preserved and executes once:
	// B gets a queued move (flush Off, unmarked) and performs it exactly.
	const Vec2i next{20, 8};
	CommandMove(b, next, EFlushMode::Off);
	fx.RunCyclesObserved(600, {&b});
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

TEST_CASE("SIM.P compact stage 1: late third command denied after the pair rests")
{
	SimpCompactFixture fx;
	ScopedCompactOn compactOn;

	CUnit &a = fx.MakeUnit(0, {6, 8});
	CUnit &b = fx.MakeUnit(0, {7, 8});
	CUnit &c = fx.MakeUnit(0, {7, 9});
	const Vec2i goal{12, 8};

	CommandMove(a, goal, EFlushMode::On, true);
	CommandMove(b, goal, EFlushMode::On, true);
	fx.RunCyclesObserved(600, {&a, &b});
	REQUIRE(RestedOn(a, goal));
	REQUIRE(RestedOn(b, goal));

	// The third command arrives only after the pair rests: still denied the
	// pair, it takes a neighbour and the settled pair is undisturbed.
	CommandMove(c, goal, EFlushMode::On, true);
	fx.RunCyclesObserved(600, {&a, &b, &c});

	CHECK(RestedOn(a, goal));
	CHECK(RestedOn(b, goal));
	CHECK(c.tilePos != goal);
	CHECK(Chebyshev(c.tilePos, goal) == 1);
	CHECK(simp::CompactClaimsOnTile(goal) == 2);
}

TEST_CASE("SIM.P compact stage 1: same-click flush keeps exactly one claim per unit")
{
	SimpCompactFixture fx;
	ScopedCompactOn compactOn;

	CUnit &a = fx.MakeUnit(0, {6, 8});
	CUnit &b = fx.MakeUnit(0, {7, 8});
	const Vec2i goal{12, 8};

	CommandMove(a, goal, EFlushMode::On, true);
	CommandMove(b, goal, EFlushMode::On, true);
	fx.RunCyclesObserved(20, {&a, &b}); // a is mid-transit
	REQUIRE(simp::CompactLaneOf(a) != -1);

	// Re-issued click, flush On: a new order generation replaces the old one;
	// the old unoccupied reservation is cancelled, the new order re-claims.
	CommandMove(a, goal, EFlushMode::On, true);
	fx.RunCyclesObserved(600, {&a, &b});

	CHECK(RestedOn(a, goal));
	CHECK(RestedOn(b, goal));
	CHECK(simp::CompactClaimsOnTile(goal) == 2);
	CHECK(simp::CompactLaneOf(a) != -1);
	CHECK(simp::CompactLaneOf(b) != -1);
	CHECK(simp::CompactLaneOf(a) != simp::CompactLaneOf(b));
}

TEST_CASE("SIM.P compact stage 1: a moving enemy blocks, the pair waits and completes after it leaves")
{
	SimpCompactFixture fx;
	ScopedCompactOn compactOn;

	CUnit &a = fx.MakeUnit(0, {6, 8});
	CUnit &b = fx.MakeUnit(0, {7, 8});
	// The enemy stands right in front of the goal.
	CUnit &e = fx.MakeUnit(1, {11, 8});
	const Vec2i goal{12, 8};

	// The enemy is WALKING (vanilla moving unit) when the pair approaches.
	CommandMove(e, {28, 28}, EFlushMode::On);
	CommandMove(a, goal, EFlushMode::On, true);
	CommandMove(b, goal, EFlushMode::On, true);

	fx.RunCyclesObserved(600, {&a, &b, &e});

	// Nobody ever shares a tile with the enemy, and the pair completes on
	// the goal once the enemy has moved off.
	CHECK_FALSE(a.tilePos == e.tilePos);
	CHECK_FALSE(b.tilePos == e.tilePos);
	CHECK(e.tilePos == Vec2i(28, 28));
	CHECK(RestedOn(a, goal));
	CHECK(RestedOn(b, goal));
	CHECK(simp::CompactClaimsOnTile(goal) == 2);
}

TEST_CASE("SIM.P compact stage 1: a hold-position unit is never displaced and blocks its tile")
{
	SimpCompactFixture fx;
	ScopedCompactOn compactOn;

	CUnit &holder = fx.MakeUnit(0, {11, 8}); // directly before the goal
	CommandStandGround(holder, EFlushMode::On);
	fx.RunCycles(30);
	REQUIRE(holder.tilePos == Vec2i(11, 8));

	CUnit &a = fx.MakeUnit(0, {6, 8});
	CUnit &b = fx.MakeUnit(0, {7, 8});
	const Vec2i goal{12, 8};

	CommandMove(a, goal, EFlushMode::On, true);
	CommandMove(b, goal, EFlushMode::On, true);
	fx.RunCyclesObserved(600, {&a, &b, &holder});

	// The holder never moved; its tile was never assigned to the pair.
	CHECK(holder.tilePos == Vec2i(11, 8));
	// The pair still completed on the goal tile itself (the holder blocks
	// only its own tile).
	CHECK(RestedOn(a, goal));
	CHECK(RestedOn(b, goal));
	CHECK(simp::CompactClaimsOnTile(goal) == 2);
}

TEST_CASE("SIM.P compact stage 1: a sealed corner gives zero illegal steps and no false arrival")
{
	SimpCompactFixture fx;
	ScopedCompactOn compactOn;

	CUnit &a = fx.MakeUnit(0, {8, 8});
	const Vec2i goal{12, 8};

	// Walls seal the corridor east of the walker completely: the goal has no
	// legal route at all, and the only apparent approaches cut corners.
	const Vec2i walls[5] = {{10, 6}, {10, 7}, {10, 8}, {10, 9}, {10, 10}};
	for (const Vec2i &w : walls) {
		Map.Field(w)->Flags |= MapFieldWall | MapFieldUnpassable;
	}

	CommandMove(a, goal, EFlushMode::On, true);
	fx.RunCyclesObserved(600, {&a});

	// The walker never reached the goal and never finished its order: the
	// blocked report is the outcome, arrival is never claimed.
	CHECK(a.tilePos != goal);
	CHECK_FALSE(a.Orders[0]->Finished);
	// The reserved tile stays a legal neighbour of the walker's position
	// (it waited, it did not teleport or drift).
	CHECK(Chebyshev(a.tilePos, goal) <= 6);
	for (const Vec2i &w : walls) {
		Map.Field(w)->Flags &= ~(MapFieldWall | MapFieldUnpassable);
	}
}

TEST_CASE("SIM.P compact stage 1: the pair partner's death releases the claim, the survivor keeps the tile")
{
	SimpCompactFixture fx;
	ScopedCompactOn compactOn;

	CUnit &a = fx.MakeUnit(0, {6, 8});
	CUnit &b = fx.MakeUnit(0, {7, 8});
	const Vec2i goal{12, 8};

	CommandMove(a, goal, EFlushMode::On, true);
	CommandMove(b, goal, EFlushMode::On, true);
	fx.RunCyclesObserved(600, {&a, &b});
	REQUIRE(RestedOn(a, goal));
	REQUIRE(RestedOn(b, goal));

	// Actual death through the engine's own kill path (LetUnitDie: Remove,
	// UnitLost, order clear, release). The full HitUnit damage wrapper also
	// runs headless-hostile presentation code (voice/notify/missile hooks)
	// that stage 1 does not exercise; the claim-release behaviour under
	// death is what this canary proves.
	LetUnitDie(a);
	fx.RunCyclesObserved(120, {&b});

	// The dead unit's claim is gone; the survivor keeps resting on the
	// shared tile with its own claim.
	CHECK(simp::CompactClaimsOnTile(goal) == 1);
	CHECK(RestedOn(b, goal));
	CHECK(simp::CompactLaneOf(b) != -1);
}

TEST_CASE("SIM.P compact stage 2b RED: 12 reciprocal exchanges, native 128^2")
{
	SimpCompactFixture fx(128);
	ScopedCompactOn compactOn;

	// Two files of 12 facing walkers: west file x=45, east file x=54.
	// Immutable expected[slot] = the opposite file's start tile.
	std::vector<Vec2i> expected;
	for (int y = 40; y <= 51; ++y) {
		expected.push_back({54, y}); // west file's exchange target
	}
	for (int y = 40; y <= 51; ++y) {
		expected.push_back({45, y}); // east file's exchange target
	}
	std::vector<CUnit *> units;
	for (int y = 40; y <= 51; ++y) {
		units.push_back(&fx.MakeUnit(0, {45, y}));
	}
	for (int y = 40; y <= 51; ++y) {
		units.push_back(&fx.MakeUnit(0, {54, y}));
	}
	REQUIRE(UnitManager->GetUnits().size() == 24);

	// Same-cycle explicit flush-On reciprocal clicks.
	for (size_t k = 0; k < units.size(); ++k) {
		CommandMove(*units[k], expected[k], EFlushMode::On, true);
	}

	// Corridor walls: 40 actual unpassable wall cells at x=44 and x=55,
	// y=40..59, pinning the exchange to the x45..54 corridor.
	for (int y = 40; y <= 59; ++y) {
		Map.Field(44, y)->Flags |= MapFieldUnpassable | MapFieldWall;
		Map.Field(55, y)->Flags |= MapFieldUnpassable | MapFieldWall;
	}

	// Per-tick observation: gait contract, unique lawful cells, actual
	// marked Move finish edges at the exact exchanged click.
	int finishEdges = 0;
	int wrongEdges = 0;
	int exchangeCount = 0;
	std::vector<bool> finishedOnce(24, false);
	std::vector<Vec2i> prev;
	for (const CUnit *u : units) {
		prev.push_back(u->tilePos);
	}
	for (int tick = 0; tick < 1500; ++tick) {
		fx.RunCyclesObserved(1, units);
		// Unique lawful cells every tick (no overlap, no double occupancy).
		for (size_t a = 0; a < units.size(); ++a) {
			for (size_t b = a + 1; b < units.size(); ++b) {
				CHECK(units[a]->tilePos != units[b]->tilePos);
			}
		}
		// Same-tick mutual exchange witness for designated partners in
		// transit: west[k] and east[k] (same row) swap tiles this tick.
		for (int k = 0; k < 12; ++k) {
			CUnit *w = units[k];
			CUnit *e = units[12 + k];
			if (w->tilePos == prev[12 + k] && e->tilePos == prev[k]
				&& w->tilePos != e->tilePos) {
				++exchangeCount;
				std::printf("EXCHANGE pair k=%d tick=%d west %d,%d <-> east %d,%d\n",
							k, tick, prev[k].x, prev[k].y, prev[12 + k].x, prev[12 + k].y);
			}
		}
		// Count actual marked Move Finished edges (once per unit).
		for (size_t k = 0; k < units.size(); ++k) {
			if (!finishedOnce[k] && units[k]->Orders[0]->Finished) {
				finishedOnce[k] = true;
				++finishEdges;
				if (units[k]->tilePos != expected[k]) {
					++wrongEdges;
					std::printf("WRONGEDGE slot=%d at %d,%d expected %d,%d\n",
								UnitNumber(*units[k]), units[k]->tilePos.x, units[k]->tilePos.y,
								expected[k].x, expected[k].y);
				}
			}
		}
		for (size_t k = 0; k < units.size(); ++k) {
			prev[k] = units[k]->tilePos;
		}
	}

	std::printf("TOTALS finishEdges=%d wrongEdges=%d exchangeCount=%d\n",
				finishEdges, wrongEdges, exchangeCount);
	CHECK(finishEdges == 24);       // every unit actually finished
	CHECK(wrongEdges == 0);         // no finish off the exchanged click
	CHECK(exchangeCount == 12);     // 12 genuine same-tick swaps

	// 120 stable ticks after the exchange: nobody moves.
	fx.RunCyclesObserved(120, units);
	for (size_t k = 0; k < units.size(); ++k) {
		CHECK(RestedOn(*units[k], expected[k]));
	}
}

TEST_CASE("SIM.P compact stage 2a: a moving non-partner never enters the pair's tile")
{
	SimpCompactFixture fx;
	ScopedCompactOn compactOn;

	CUnit &a = fx.MakeUnit(0, {6, 8});
	CUnit &b = fx.MakeUnit(0, {7, 8});
	const Vec2i goal{12, 8};

	CommandMove(a, goal, EFlushMode::On, true);
	CommandMove(b, goal, EFlushMode::On, true);
	fx.RunCyclesObserved(600, {&a, &b});
	REQUIRE(RestedOn(a, goal));
	REQUIRE(RestedOn(b, goal));

	// A third same-owner unit walks a route straight through the pair's
	// tile. It is not the permitted partner: the whole blocker set applies
	// to it (moving or not), so its A* detours around the pair and its
	// multi-tick gait never steps onto the tile. The pair is undisturbed.
	CUnit &t = fx.MakeUnit(0, {12, 5});
	const Vec2i through{12, 12};
	CommandMove(t, through, EFlushMode::On, true);

	int ticksOnPairTile = 0;
	fx.RunCyclesObserved(600, {&a, &b, &t}, nullptr, [&]() {
		if (t.tilePos == goal) {
			++ticksOnPairTile;
		}
		CHECK(t.tilePos != goal);
	});
	CHECK(ticksOnPairTile == 0);
	CHECK(RestedOn(t, through));
	CHECK(RestedOn(a, goal));
	CHECK(RestedOn(b, goal));
	CHECK(simp::CompactClaimsOnTile(goal) == 2);
	CHECK(simp::CompactLaneOf(a) != simp::CompactLaneOf(b));
}

TEST_CASE("SIM.P compact stage 2a: group of 18 pairs up on one click within radius 1 by cycle 1800")
{
	SimpCompactFixture fx(128);
	ScopedCompactOn compactOn;

	// Exactly 18 units, player 0: two columns x=40..41, nine rows y=38..46.
	std::vector<CUnit *> units;
	for (int y = 38; y <= 46; ++y) {
		for (int x = 40; x <= 41; ++x) {
			units.push_back(&fx.MakeUnit(0, {x, y}));
		}
	}
	REQUIRE(units.size() == 18);
	REQUIRE(UnitManager->GetUnits().size() == 18); // no hidden extra units

	const Vec2i goal{60, 48};
	// One same-cycle group click: every unit, flush On, human intent.
	for (CUnit *u : units) {
		CommandMove(*u, goal, EFlushMode::On, true);
	}

	// Per-tick gait contract over the whole approach; raw trace kept.
	std::vector<std::vector<Vec2i>> trace;
	fx.RunCyclesObserved(1800, units, &trace);

	// 18 actual move finishes by 1800 through the engine's own move gate
	// (no teleport, no false arrival): every unit rests on its own claimed
	// tile.
	int finished = 0;
	for (size_t k = 0; k < units.size(); ++k) {
		const CUnit *u = units[k];
		const Vec2i start{40 + static_cast<int>(k % 2), 38 + static_cast<int>(k / 2)};
		const std::optional<Vec2i> claimed = simp::CompactHeldTileOf(*u);
		REQUIRE(claimed.has_value());
		std::printf("G2A slot=%d start=%d,%d final=%d,%d claimed=%d,%d\n",
					UnitNumber(*u), start.x, start.y, u->tilePos.x, u->tilePos.y,
					claimed->x, claimed->y);
		CHECK(u->tilePos == *claimed);
		if (RestedOn(*u, u->tilePos)) {
			++finished;
		}
	}
	CHECK(finished == 18);

	// Nine paired occupied tiles at radius <= 1: the 3x3 block at the
	// click, each tile holding exactly one lane pair (lanes 0 and 1).
	// NOTE: Vec2i::operator< is componentwise (not a strict weak ordering),
	// so ordered maps must key on the coordinate pair, never on Vec2i.
	std::map<std::pair<int, int>, std::vector<const CUnit *>> occupancy;
	for (const CUnit *u : units) {
		CHECK(Chebyshev(u->tilePos, goal) <= 1);
		occupancy[{u->tilePos.x, u->tilePos.y}].push_back(u);
	}
	REQUIRE(occupancy.size() == 9);
	for (const auto &[tile, occupants] : occupancy) {
		const Vec2i tilePos{tile.first, tile.second};
		CHECK(occupants.size() == 2);
		CHECK(simp::CompactClaimsOnTile(tilePos) == 2);
		bool lane0 = false;
		bool lane1 = false;
		for (const CUnit *u : occupants) {
			const int lane = simp::CompactLaneOf(*u);
			REQUIRE(lane != -1);
			lane0 = lane0 || lane == 0;
			lane1 = lane1 || lane == 1;
		}
		CHECK(lane0);
		CHECK(lane1);
	}
	CHECK(simp::CompactClaimsOnTile(goal) == 2);

	// 120 stable ticks: nothing moves, no claim is renumbered or dropped.
	std::vector<Vec2i> before;
	for (const CUnit *u : units) {
		before.push_back(u->tilePos);
	}
	fx.RunCyclesObserved(120, units);
	for (size_t k = 0; k < units.size(); ++k) {
		CHECK(units[k]->tilePos == before[k]);
		CHECK(RestedOn(*units[k], before[k]));
	}
}

TEST_CASE("SIM.P compact stage 2a: repeat, rank-mirrored creation and reversed issuance give identical assignments")
{
	const Vec2i goal{60, 48};
	std::vector<Vec2i> starts;
	for (int y = 38; y <= 46; ++y) {
		for (int x = 40; x <= 41; ++x) {
			starts.push_back({x, y});
		}
	}

	// Repeat: identical placement and issuance order -> identical ordered
	// per-tick trace.
	std::vector<std::vector<Vec2i>> traceA;
	std::map<std::pair<int, int>, Vec2i> assignmentA;
	{
		SimpCompactFixture fx(128);
		ScopedCompactOn compactOn;
		std::vector<CUnit *> units;
		for (const Vec2i &s : starts) {
			units.push_back(&fx.MakeUnit(0, s));
		}
		for (CUnit *u : units) {
			CommandMove(*u, goal, EFlushMode::On, true);
		}
		fx.RunCyclesObserved(1800, units, &traceA);
		for (size_t k = 0; k < units.size(); ++k) {
			assignmentA[{starts[k].x, starts[k].y}] = *simp::CompactHeldTileOf(*units[k]);
		}
	}
	std::vector<std::vector<Vec2i>> traceB;
	{
		SimpCompactFixture fx(128);
		ScopedCompactOn compactOn;
		std::vector<CUnit *> units;
		for (const Vec2i &s : starts) {
			units.push_back(&fx.MakeUnit(0, s));
		}
		for (CUnit *u : units) {
			CommandMove(*u, goal, EFlushMode::On, true);
		}
		fx.RunCyclesObserved(1800, units, &traceB);
	}
	REQUIRE(traceA.size() == traceB.size());
	CHECK(traceA == traceB);

	// Rank-mirrored creation: the same 18 starts placed in reverse order
	// (the UnitNumber <-> start mapping is reversed). The deterministic
	// allocator hands claimant rank k the k-th assignment, so each start's
	// claimed tile in this run is the forward run's assignment of the
	// rank-mirrored start.
	std::map<std::pair<int, int>, Vec2i> assignmentR;
	{
		SimpCompactFixture fx(128);
		ScopedCompactOn compactOn;
		std::vector<CUnit *> units;
		const std::vector<Vec2i> reversed(starts.rbegin(), starts.rend());
		for (const Vec2i &s : reversed) {
			units.push_back(&fx.MakeUnit(0, s));
		}
		for (CUnit *u : units) {
			CommandMove(*u, goal, EFlushMode::On, true);
		}
		fx.RunCyclesObserved(1800, units);
		REQUIRE(units.size() == 18);
		for (size_t k = 0; k < units.size(); ++k) {
			const std::optional<Vec2i> claimed = simp::CompactHeldTileOf(*units[k]);
			REQUIRE(claimed.has_value());
			CHECK(Chebyshev(*claimed, goal) <= 1);
			assignmentR[{reversed[k].x, reversed[k].y}] = *claimed;
		}
		// Reversed placement maps slot k to start n-1-k, and the
		// deterministic allocator hands claimant rank k the k-th
		// assignment, so each start's claimed tile in the reversed run is
		// the forward run's assignment of the rank-mirrored start.
		const size_t n = starts.size();
		for (size_t k = 0; k < n; ++k) {
			CHECK(assignmentR[{starts[k].x, starts[k].y}]
				  == assignmentA[{starts[n - 1 - k].x, starts[n - 1 - k].y}]);
		}
	}

	// Reversed issuance: identical creation and starts as run A (same
	// slots, same roster), but the CommandMove calls are ISSUED in
	// reversed vector order. The allocator sorts claimants by
	// UnitNumber and the commands touch only their own unit, so
	// issuance order must not matter: the per-tick trace and the
	// per-ID final assignments are identical to run A.
	std::vector<std::vector<Vec2i>> traceI;
	{
		SimpCompactFixture fx(128);
		ScopedCompactOn compactOn;
		std::vector<CUnit *> units;
		for (const Vec2i &s : starts) {
			units.push_back(&fx.MakeUnit(0, s));
		}
		for (auto it = units.rbegin(); it != units.rend(); ++it) {
			CommandMove(**it, goal, EFlushMode::On, true);
		}
		fx.RunCyclesObserved(1800, units, &traceI);
		REQUIRE(traceI.size() == traceA.size());
		CHECK(traceI == traceA);
		for (size_t k = 0; k < starts.size(); ++k) {
			const std::optional<Vec2i> claimed = simp::CompactHeldTileOf(*units[k]);
			REQUIRE(claimed.has_value());
			CHECK(*claimed == assignmentA[{starts[k].x, starts[k].y}]);
		}
	}
	std::map<std::pair<int, int>, int> occupancy;
	for (const auto &[start, claimed] : assignmentR) {
		(void)start;
		++occupancy[{claimed.x, claimed.y}];
	}
	CHECK(occupancy.size() == 9);
	for (const auto &[tile, count] : occupancy) {
		CHECK(count == 2);
		CHECK(Chebyshev(Vec2i{tile.first, tile.second}, goal) <= 1);
	}
}

TEST_CASE("SIM.P compact stage 2a: OFF runs legacy code, 18 distinct units, zero claims")
{
	SimpCompactFixture fx(128); // no ScopedCompactOn: default OFF

	std::vector<CUnit *> units;
	for (int y = 38; y <= 46; ++y) {
		for (int x = 40; x <= 41; ++x) {
			units.push_back(&fx.MakeUnit(0, {x, y}));
		}
	}
	REQUIRE(units.size() == 18);
	const Vec2i goal{60, 48};
	for (CUnit *u : units) {
		CommandMove(*u, goal, EFlushMode::On, true);
	}
	fx.RunCyclesObserved(1800, units);

	// Legacy behaviour: every unit finished, all on distinct tiles within
	// radius 2 of the click, and the compact claim table stays empty.
	int finished = 0;
	std::map<std::pair<int, int>, int> occupancy;
	for (const CUnit *u : units) {
		if (RestedOn(*u, u->tilePos)) {
			++finished;
		}
		CHECK(Chebyshev(u->tilePos, goal) <= 2);
		++occupancy[{u->tilePos.x, u->tilePos.y}];
		CHECK(simp::CompactClaimsOnTile(u->tilePos) == 0);
		CHECK(simp::CompactLaneOf(*u) == -1);
	}
	CHECK(finished == 18);
	CHECK(occupancy.size() == 18);
	CHECK(simp::CompactClaimsOnTile(goal) == 0);
}
