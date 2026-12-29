/*
 * test_simp_destslot.cpp - SIM.P design increment 1: destination-slot
 * allocator properties, per the Astra review and the Zamolxe increment brief.
 *
 * Pure prototype only: no engine wiring, no transit/queue/save changes.
 */

#include <doctest.h>

#include "simp_destslot.h"

#include <algorithm>
#include <numeric>
#include <random>
#include <vector>

namespace {

using simp::Assignment;
using simp::Claimant;
using simp::MapSnapshot;
using simp::Pos;

/// An open map with optional per-cell overrides.
MapSnapshot MakeMap(int w, int h, const std::vector<std::pair<Pos, simp::Cell>> &overrides = {})
{
	MapSnapshot map;
	map.width = w;
	map.height = h;
	map.cells.assign(static_cast<size_t>(w) * h, simp::Cell{});
	for (const auto &[p, c] : overrides) {
		map.cells[static_cast<size_t>(p.y) * w + p.x] = c;
	}
	return map;
}

Claimant ClaimantAt(int unit, int px, int py, int gx, int gy, std::optional<Pos> reservation = std::nullopt)
{
	return Claimant{unit, Pos{px, py}, Pos{gx, gy}, reservation};
}

std::vector<Claimant> Group18(const Pos &goal)
{
	// 18 units in a column left of the goal, UnitNumbers 1..18.
	std::vector<Claimant> claimants;
	for (int i = 0; i < 18; ++i) {
		claimants.push_back(ClaimantAt(i + 1, goal.x - 1, goal.y + i, goal.x, goal.y));
	}
	return claimants;
}

bool DistinctSlots(const std::vector<Assignment> &result)
{
	std::vector<Pos> taken;
	for (const Assignment &a : result) {
		if (a.slot) {
			taken.push_back(*a.slot);
		}
	}
	std::sort(taken.begin(), taken.end(), [](const Pos &a, const Pos &b) {
		return a.y != b.y ? a.y < b.y : a.x < b.x;
	});
	return std::adjacent_find(taken.begin(), taken.end(), [](const Pos &a, const Pos &b) { return a == b; })
		== taken.end();
}

bool Matches(const std::vector<Assignment> &result, int unit, std::optional<Pos> slot)
{
	for (const Assignment &a : result) {
		if (a.unit == unit) {
			return a.slot == slot;
		}
	}
	return false;
}

} // namespace

TEST_CASE("18 claimants on an open map get 18 distinct slots, all within Chebyshev 3 of the immutable goal")
{
	const Pos goal{30, 20};
	MapSnapshot map = MakeMap(64, 64);
	std::vector<Claimant> claimants = Group18(goal);

	const std::vector<Assignment> result = simp::AssignDestinationSlots(map, claimants);

	REQUIRE(result.size() == claimants.size());
	CHECK(DistinctSlots(result));
	int assigned = 0;
	for (const Assignment &a : result) {
		REQUIRE(a.slot.has_value());
		++assigned;
		CHECK(simp::Chebyshev(*a.slot, goal) <= 3);
	}
	CHECK(assigned == 18);
	// One claimant takes the exact goal; the click itself is unchanged.
	CHECK(Matches(result, 1, goal));
	for (const Claimant &c : claimants) {
		CHECK(c.goal == goal);
	}
}

TEST_CASE("assignment is deterministic under input permutation and repeat runs")
{
	const Pos goal{30, 20};
	MapSnapshot map = MakeMap(64, 64);
	std::vector<Claimant> claimants = Group18(goal);

	const std::vector<Assignment> first = simp::AssignDestinationSlots(map, claimants);

	// Same snapshot again: identical.
	const std::vector<Assignment> second = simp::AssignDestinationSlots(map, claimants);
	REQUIRE(first.size() == second.size());
	for (size_t i = 0; i < first.size(); ++i) {
		CHECK(first[i].unit == second[i].unit);
		CHECK(first[i].slot == second[i].slot);
	}

	// Permuted input order: the allocator processes in UnitNumber order, so
	// every unit ends on the same slot.
	std::vector<Claimant> shuffled = claimants;
	std::shuffle(shuffled.begin(), shuffled.end(), std::mt19937(7));
	std::vector<Assignment> permuted = simp::AssignDestinationSlots(map, shuffled);
	REQUIRE(permuted.size() == shuffled.size());
	std::sort(permuted.begin(), permuted.end(), [](const Assignment &a, const Assignment &b) { return a.unit < b.unit; });
	for (size_t i = 0; i < first.size(); ++i) {
		CHECK(permuted[i].unit == first[i].unit);
		CHECK(permuted[i].slot == first[i].slot);
	}
}

TEST_CASE("valid reservations are retained against lower UnitNumbers")
{
	const Pos goal{30, 20};
	MapSnapshot map = MakeMap(64, 64);
	std::vector<Claimant> claimants = Group18(goal);
	// Unit 5 already reserved the cell right of the goal.
	const Pos reserved{goal.x + 1, goal.y};
	claimants[4].reservation = reserved;

	const std::vector<Assignment> result = simp::AssignDestinationSlots(map, claimants);

	CHECK(Matches(result, 5, reserved));
	CHECK(DistinctSlots(result));
	// Nobody else was given the reserved cell.
	for (const Assignment &a : result) {
		if (a.unit != 5) {
			CHECK(a.slot != reserved);
		}
	}
}

TEST_CASE("an invalid reservation is dropped and reassigned in the pass")
{
	const Pos goal{30, 20};
	MapSnapshot map = MakeMap(64, 64);
	// Wall the reserved cell off: no longer settleable.
	const Pos reserved{goal.x, goal.y + 2};
	simp::Cell blocked;
	blocked.passable = false;
	MapSnapshot walled = MakeMap(64, 64, {{reserved, blocked}});
	std::vector<Claimant> claimants = Group18(goal);
	claimants[4].reservation = reserved;

	const std::vector<Assignment> result = simp::AssignDestinationSlots(walled, claimants);

	// Reservation dropped; unit 5 still gets some other free slot.
	const Assignment *unit5 = nullptr;
	for (const Assignment &a : result) {
		if (a.unit == 5) {
			unit5 = &a;
		}
	}
	REQUIRE(unit5 != nullptr);
	REQUIRE(unit5->slot.has_value());
	CHECK(*unit5->slot != reserved);
	CHECK(DistinctSlots(result));
}

TEST_CASE("a settled holder is never evicted and its cell is never assigned")
{
	const Pos goal{30, 20};
	// A holder stands exactly on the goal.
	simp::Cell holderCell;
	holderCell.holder = true;
	MapSnapshot map = MakeMap(64, 64, {{goal, holderCell}});
	std::vector<Claimant> claimants = Group18(goal);

	const std::vector<Assignment> result = simp::AssignDestinationSlots(map, claimants);

	CHECK(DistinctSlots(result));
	for (const Assignment &a : result) {
		REQUIRE(a.slot.has_value());
		CHECK(*a.slot != goal); // exact goal is taken by the holder
		CHECK(simp::Chebyshev(*a.slot, goal) <= 3);
	}
	CHECK(result.size() == 18);
}

TEST_CASE("blocked cells are excluded; fewer free cells than claimants leaves the rest unassigned")
{
	const Pos goal{10, 10};
	// Occupy every ring cell with settled holders except two: walkable (no
	// route detour) but not settleable.
	std::vector<std::pair<Pos, simp::Cell>> overrides;
	for (int dy = -3; dy <= 3; ++dy) {
		for (int dx = -3; dx <= 3; ++dx) {
			if (dx == 0 && dy == 0) {
				continue;
			}
			const Pos p{goal.x + dx, goal.y + dy};
			if (p == Pos{goal.x + 1, goal.y} || p == Pos{goal.x + 1, goal.y + 1}) {
				continue; // the only settleable ring cells
			}
			simp::Cell holder;
			holder.holder = true;
			overrides.emplace_back(p, holder);
		}
	}
	MapSnapshot map = MakeMap(64, 64, overrides);

	std::vector<Claimant> claimants;
	claimants.push_back(ClaimantAt(1, goal.x - 5, goal.y, goal.x, goal.y));
	claimants.push_back(ClaimantAt(2, goal.x - 6, goal.y, goal.x, goal.y));
	claimants.push_back(ClaimantAt(3, goal.x - 7, goal.y, goal.x, goal.y));
	claimants.push_back(ClaimantAt(4, goal.x - 8, goal.y, goal.x, goal.y));

	const std::vector<Assignment> result = simp::AssignDestinationSlots(map, claimants);

	// Unit 1 takes the exact goal, units 2 and 3 the only two free ring
	// cells; unit 4 finds nothing settleable and stays unassigned (full
	// report).
	REQUIRE(result.size() == 4);
	CHECK(Matches(result, 1, goal));
	const Assignment *u2 = nullptr;
	const Assignment *u3 = nullptr;
	const Assignment *u4 = nullptr;
	for (const Assignment &a : result) {
		if (a.unit == 2) u2 = &a;
		if (a.unit == 3) u3 = &a;
		if (a.unit == 4) u4 = &a;
	}
	REQUIRE(u2 != nullptr);
	REQUIRE(u3 != nullptr);
	REQUIRE(u4 != nullptr);
	REQUIRE(u2->slot.has_value());
	REQUIRE(u3->slot.has_value());
	CHECK(*u2->slot != *u3->slot);
	CHECK(simp::Chebyshev(*u2->slot, goal) <= 3);
	CHECK(simp::Chebyshev(*u3->slot, goal) <= 3);
	CHECK_FALSE(u4->slot.has_value());
}

TEST_CASE("enemy and hold blocks are respected")
{
	const Pos goal{30, 20};
	simp::Cell enemyCell;
	enemyCell.enemy = true;
	simp::Cell holdCell;
	holdCell.hold = true;
	MapSnapshot map = MakeMap(64, 64, {{goal, enemyCell}, {Pos{goal.x, goal.y + 1}, holdCell}});
	std::vector<Claimant> claimants = Group18(goal);

	const std::vector<Assignment> result = simp::AssignDestinationSlots(map, claimants);

	CHECK(DistinctSlots(result));
	for (const Assignment &a : result) {
		REQUIRE(a.slot.has_value());
		CHECK(*a.slot != goal);
		CHECK(*a.slot != Pos{goal.x, goal.y + 1});
	}
}

TEST_CASE("route length then y,x decides ring order; no corner cutting")
{
	const Pos goal{30, 20};
	// Occupy the goal with a holder and stand one tile below it. The direct
	// diagonals to the north-west and north-east ring cells would cut the
	// corner past the holder, so the legal nearest ring cells are
	// (goal.x-1, goal.y) and (goal.x+1, goal.y), both at route length 2;
	// the y,x tie-break picks the lower x. The claimant's own tile (route 0)
	// wins first: a jammed unit next to a holder waits where it stands.
	simp::Cell holderCell;
	holderCell.holder = true;
	MapSnapshot held = MakeMap(64, 64, {{goal, holderCell}});
	std::vector<Claimant> one{ClaimantAt(1, goal.x, goal.y + 1, goal.x, goal.y)};
	const std::vector<Assignment> heldResult = simp::AssignDestinationSlots(held, one);
	REQUIRE(heldResult[0].slot.has_value());
	CHECK(*heldResult[0].slot == Pos{goal.x, goal.y + 1});

	// Now move the claimant further away so its own tile is outside the ring
	// window: the whole row (goal.x-3..goal.x+3, goal.y+3) ties at route
	// length 3 (three diagonal steps each); iteration order y then x keeps
	// the lowest x.
	std::vector<Claimant> far{ClaimantAt(1, goal.x, goal.y + 6, goal.x, goal.y)};
	const std::vector<Assignment> farResult = simp::AssignDestinationSlots(held, far);
	REQUIRE(farResult[0].slot.has_value());
	CHECK(*farResult[0].slot == Pos{goal.x - 3, goal.y + 3});
}

TEST_CASE("diagonal steps never cut corners in the bounded flood")
{
	// From (30,21) with a WALL at (30,20): the diagonals to (29,20) and
	// (31,20) would cut the corner past the wall and are refused, so
	// (29,19) is reached only around, at length 3, while on an open map the
	// same diagonal is legal at length 2.
	simp::Cell wall;
	wall.passable = false;
	MapSnapshot blocked = MakeMap(64, 64, {{Pos{30, 20}, wall}});
	const Pos boundsMin{26, 16};
	const Pos boundsMax{34, 24};
	const simp::detail::FloodField blockedDist = simp::detail::FloodRoutes(blocked, Pos{30, 21}, boundsMin, boundsMax);
	CHECK(blockedDist.At(Pos{29, 20}) == 2);
	CHECK(blockedDist.At(Pos{29, 19}) == 3);

	MapSnapshot open = MakeMap(64, 64);
	const simp::detail::FloodField openDist = simp::detail::FloodRoutes(open, Pos{30, 21}, boundsMin, boundsMax);
	CHECK(openDist.At(Pos{29, 20}) == 1);
	CHECK(openDist.At(Pos{29, 19}) == 2);
}

TEST_CASE("a jammed claimant keeps the exact goal; a fully unreachable claimant stays unassigned")
{
	const Pos goal{30, 20};
	// Wall the claimant in two tiles from the goal. The exact goal is free,
	// so the exact pass keeps it (distant approach unchanged); the jam
	// itself is resolved later by the wiring, not here.
	std::vector<std::pair<Pos, simp::Cell>> overrides;
	const Pos unit{goal.x - 2, goal.y};
	const Pos around[8] = {{unit.x - 1, unit.y - 1}, {unit.x, unit.y - 1}, {unit.x + 1, unit.y - 1},
		{unit.x - 1, unit.y}, {unit.x + 1, unit.y}, {unit.x - 1, unit.y + 1}, {unit.x, unit.y + 1},
		{unit.x + 1, unit.y + 1}};
	for (const Pos &p : around) {
		simp::Cell wall;
		wall.passable = false;
		overrides.emplace_back(p, wall);
	}
	MapSnapshot map = MakeMap(64, 64, overrides);
	std::vector<Claimant> claimants{ClaimantAt(1, unit.x, unit.y, goal.x, goal.y)};

	std::vector<Assignment> result = simp::AssignDestinationSlots(map, claimants);
	REQUIRE(result.size() == 1);
	REQUIRE(result[0].slot.has_value());
	CHECK(*result[0].slot == goal); // exact goal free: status quo kept

	// With a holder on the goal and a full wall between, no exact goal and
	// no legal local route to any ring cell: unassigned.
	std::vector<std::pair<Pos, simp::Cell>> farOverrides;
	for (int y = 0; y < 64; ++y) {
		simp::Cell wallCell;
		wallCell.passable = false;
		farOverrides.emplace_back(Pos{20, y}, wallCell);
	}
	simp::Cell holderCell;
	holderCell.holder = true;
	farOverrides.emplace_back(goal, holderCell);
	MapSnapshot farMap = MakeMap(64, 64, farOverrides);
	std::vector<Claimant> farClaimants{ClaimantAt(1, 10, 50, goal.x, goal.y)};

	const std::vector<Assignment> farResult = simp::AssignDestinationSlots(farMap, farClaimants);
	REQUIRE(farResult.size() == 1);
	CHECK(farResult[0].unit == 1);
	CHECK_FALSE(farResult[0].slot.has_value());
}

#include <random>

TEST_CASE("a reservation behind a wall is dropped, not retained")
{
	const Pos goal{30, 20};
	// Wall the whole goal column x=30 around the click: the reserved cell
	// (31,20) is settleable but has no legal route from the claimant column.
	simp::Cell wall;
	wall.passable = false;
	std::vector<std::pair<Pos, simp::Cell>> overrides;
	for (int y = 16; y <= 24; ++y) {
		overrides.emplace_back(Pos{goal.x, y}, wall);
	}
	MapSnapshot map = MakeMap(64, 64, overrides);
	std::vector<Claimant> claimants = Group18(goal);
	const Pos reserved{goal.x + 1, goal.y};
	claimants[4].reservation = reserved;

	const std::vector<Assignment> first = simp::AssignDestinationSlots(map, claimants);
	const std::vector<Assignment> again = simp::AssignDestinationSlots(map, claimants);

	// The blocked reservation is never retained. Claimants whose flood window
	// is fully covered by the wall (unit 5, standing level with the click)
	// cannot be assigned the far side; lower units may legally route around
	// through the unwalled rows below the wall.
	CHECK(!Matches(first, 5, reserved));
	for (const Assignment &a : first) {
		REQUIRE(a.slot != reserved);
		if (a.slot) {
			CHECK(simp::Chebyshev(*a.slot, goal) <= 3);
			if (a.unit == 5) {
				CHECK(a.slot->x <= goal.x - 1);
			}
		}
	}
	CHECK(DistinctSlots(first));
	// Deterministic repeat: identical slots for every claimant.
	for (size_t i = 0; i < first.size(); ++i) {
		CHECK(first[i].unit == again[i].unit);
		CHECK(first[i].slot == again[i].slot);
	}
}

TEST_CASE("a reservation reachable only by a corner-cutting diagonal is dropped; a legal diagonal keeps it")
{
	// 4x4 map, claimant in the corner at (0,0) with its exact goal up its own
	// column, and a reservation diagonally at (1,1). Walls at (1,0) and (0,1)
	// make the corner-cutting diagonal the only way in, which the flood
	// forbids: the reservation is dropped and the claimant falls to the exact
	// pass (the exact goal is kept by design - see the jammed-claimant case).
	// Without walls the legal diagonal keeps the reservation.
	const Pos reserved{1, 1};
	const Pos goal{0, 2};
	simp::Cell wall;
	wall.passable = false;

	MapSnapshot cornered = MakeMap(4, 4, {{Pos{1, 0}, wall}, {Pos{0, 1}, wall}});
	std::vector<Claimant> boxed = {Claimant{7, Pos{0, 0}, goal, reserved}};
	const std::vector<Assignment> corneredResult = simp::AssignDestinationSlots(cornered, boxed);
	CHECK(!Matches(corneredResult, 7, reserved));
	CHECK(Matches(corneredResult, 7, goal)); // exact pass, per the jammed-claimant contract

	MapSnapshot open = MakeMap(4, 4);
	std::vector<Claimant> free_ = {Claimant{7, Pos{0, 0}, goal, reserved}};
	CHECK(Matches(simp::AssignDestinationSlots(open, free_), 7, reserved));
}

TEST_CASE("coordinate storage: a 64x64 map with opposite endpoints stores at most 256 cells and assigns no slot")
{
	// Claimant in one corner, goal in the opposite one, and a full-height wall
	// column between them: the bounded flood from the claimant fills the left
	// half until the 256-visited cap, so the goal is never stored and the
	// claimant stays unassigned (bounded local search, no full-map state).
	const Pos goal{63, 63};
	simp::Cell wall;
	wall.passable = false;
	std::vector<std::pair<Pos, simp::Cell>> overrides;
	for (int y = 0; y < 64; ++y) {
		overrides.emplace_back(Pos{32, y}, wall);
	}
	// A settled holder stands on the goal cell: the exact pass skips it (a
	// held cell is not settleable) and the capped flood from the claimant
	// never reaches the far side, so nothing is stored there and the
	// claimant stays unassigned.
	overrides.emplace_back(goal, simp::Cell{true, true, false, false});
	MapSnapshot map = MakeMap(64, 64, overrides);
	std::vector<Claimant> claimants = {Claimant{1, Pos{0, 0}, goal, std::nullopt}};

	const std::vector<Assignment> result = simp::AssignDestinationSlots(map, claimants);

	CHECK(!result[0].slot.has_value());
	const Pos boundsMin{0, 0};
	const Pos boundsMax{63, 63};
	const simp::detail::FloodField field = simp::detail::FloodRoutes(map, Pos{0, 0}, boundsMin, boundsMax);
	CHECK(field.visited.size() == 256);
	CHECK(field.At(goal) == -1);
}

TEST_CASE("coordinate storage: 5x5 window (1,1)..(3,2); outside right/bottom/left/top and unreachable rejected, (1,2) valid")
{
	MapSnapshot map = MakeMap(5, 5);
	const Pos seed{1, 1};
	const simp::detail::FloodField field =
		simp::detail::FloodRoutes(map, seed, Pos{1, 1}, Pos{3, 2});

	CHECK(field.At(seed) == 0);
	CHECK(field.At(Pos{1, 2}) == 1);  // valid: in window, one legal step
	CHECK(field.At(Pos{2, 2}) == 1);  // legal diagonal from the seed
	CHECK(field.At(Pos{3, 2}) == 2);  // farthest in-window cell, still stored
	// Outside the upper/lower and right/bottom bounds is rejected, never read.
	CHECK(field.At(Pos{4, 2}) == -1);
	CHECK(field.At(Pos{2, 3}) == -1);
	CHECK(field.At(Pos{0, 1}) == -1);
	CHECK(field.At(Pos{1, 0}) == -1);
	// In-window but outside the seed's reachable set also reads unreachable.
	simp::Cell wall;
	wall.passable = false;
	MapSnapshot walled = MakeMap(5, 5, {{Pos{2, 1}, wall}, {Pos{2, 2}, wall}});
	const simp::detail::FloodField cut =
		simp::detail::FloodRoutes(walled, seed, Pos{1, 1}, Pos{3, 2});
	CHECK(cut.At(Pos{3, 2}) == -1);
}

TEST_CASE("boxed 4x4: the exact free unreachable goal is assigned as approach intent; a reachable peer is assigned; reversed input is invariant")
{
	// Claimant 7 is walled into the corner with the exact goal one diagonal
	// away: the goal is free and settleable but has no legal route. The exact
	// pass keeps it as APPROACH INTENT (the click is unchanged; settlement is
	// the wiring's business). Claimant 9 has a reachable exact goal. Both are
	// assigned identically in reversed input order.
	simp::Cell wall;
	wall.passable = false;
	MapSnapshot map = MakeMap(4, 4, {{Pos{1, 0}, wall}, {Pos{0, 1}, wall}});

	std::vector<Claimant> forward = {
		Claimant{7, Pos{0, 0}, Pos{1, 1}, std::nullopt},
		Claimant{9, Pos{2, 2}, Pos{3, 3}, std::nullopt},
	};
	const std::vector<Assignment> first = simp::AssignDestinationSlots(map, forward);

	std::vector<Claimant> reversed = {forward[1], forward[0]};
	const std::vector<Assignment> flipped = simp::AssignDestinationSlots(map, reversed);

	CHECK(Matches(first, 7, Pos{1, 1}));   // exact free unreachable: approach intent
	CHECK(Matches(first, 9, Pos{3, 3}));   // reachable peer: settled normally
	CHECK(DistinctSlots(first));
	CHECK(Matches(flipped, 7, Pos{1, 1}));
	CHECK(Matches(flipped, 9, Pos{3, 3}));
}

TEST_CASE("a walkable seed outside the window, or a non-positive visited cap, stores nothing")
{
	MapSnapshot map = MakeMap(5, 5);
	const Pos seedOutside{4, 1};  // walkable, directly next to the right boundary
	const Pos boundsMin{1, 1};
	const Pos boundsMax{3, 2};

	const simp::detail::FloodField refused =
		simp::detail::FloodRoutes(map, seedOutside, boundsMin, boundsMax);
	CHECK(refused.visited.empty());       // zero stored
	CHECK(refused.At(seedOutside) == -1);
	CHECK(refused.At(Pos{1, 2}) == -1);   // no in-window cell became reachable

	const simp::detail::FloodField zeroLimit =
		simp::detail::FloodRoutes(map, Pos{1, 1}, boundsMin, boundsMax, 0);
	CHECK(zeroLimit.visited.empty());     // zero limit stores nothing at all
}
