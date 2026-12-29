/*
 * simp_destslot.h - SIM.P design increment 1: pure deterministic
 * destination-slot allocator prototype.
 *
 * OUT OF ENGINE WIRING: nothing in the engine calls this yet. It lives under
 * tests/ so it cannot ship by accident. Semantics follow the Astra review
 * (stratagus:9.0, SIM.P) and the Zamolxe increment brief:
 *
 *  - The original click (goalPos) is immutable: assignment never rewrites it.
 *  - Claimants are a snapshot of active eligible orders (1x1 living land
 *    Move), processed in UnitNumber order.
 *  - Valid reservations are retained before any new assignment.
 *  - Assignment tries exact free goal cells first across all claimants, then
 *    the fixed Chebyshev rings 1..3 around the immutable goalPos (49 cells
 *    including the centre).
 *  - Candidates are ordered by bounded-flood route length, then y, then x.
 *  - A settled holder is never evicted and its cell is never assigned to
 *    anyone else; hold and enemy blocks are respected; diagonal steps need
 *    both orthogonal neighbours passable (no corner cutting).
 *  - No transit, queue or save changes; nothing mutates game state. When no
 *    legal free cell exists the claimant stays unassigned.
 *
 * All of this is deterministic: no randomness, no wall-clock, fixed iteration
 * order everywhere.
 */

#ifndef SIMP_DESTSLOT_H
#define SIMP_DESTSLOT_H

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <numeric>
#include <optional>
#include <utility>
#include <vector>

namespace simp {

using UnitId = int;

struct Pos {
	int x = 0;
	int y = 0;
};

inline bool operator==(const Pos &a, const Pos &b) { return a.x == b.x && a.y == b.y; }

inline bool operator!=(const Pos &a, const Pos &b) { return !(a == b); }

inline int Chebyshev(const Pos &a, const Pos &b)
{
	const int dx = a.x > b.x ? a.x - b.x : b.x - a.x;
	const int dy = a.y > b.y ? a.y - b.y : b.y - a.y;
	return dx > dy ? dx : dy;
}

/// Snapshot of one cell's standing legality. Terrain cost, fog and any other
/// legality question are expected to be folded into these flags by the
/// (future) caller; the allocator itself is pure.
struct Cell {
	bool passable = true;    /// terrain allows standing/walking
	bool holder = false;     /// a settled unit stands here (never evicted, never assigned)
	bool enemy = false;      /// an enemy blocks here (not walked through, not assigned)
	bool hold = false;       /// a hold-position unit stands here (never displaced)
};

/// Immutable map snapshot. Sizes and flags are fixed at construction; the
/// allocator never writes to it.
struct MapSnapshot {
	int width = 0;
	int height = 0;
	std::vector<Cell> cells;

	Cell At(const Pos &p) const
	{
		assert(p.x >= 0 && p.x < width && p.y >= 0 && p.y < height);
		return cells[static_cast<size_t>(p.y) * width + p.x];
	}

	bool InBounds(const Pos &p) const { return p.x >= 0 && p.x < width && p.y >= 0 && p.y < height; }

	bool Walkable(const Pos &p) const
	{
		if (!InBounds(p)) {
			return false;
		}
		const Cell c = At(p);
		return c.passable && !c.enemy;
	}

	/// A cell can be settled on: passable, no holder, no enemy, no hold unit.
	bool Settleable(const Pos &p) const
	{
		if (!Walkable(p)) {
			return false;
		}
		const Cell c = At(p);
		return !c.holder && !c.hold;
	}
};

/// One eligible claimant: an active 1x1 living land Move order. `goal` is the
/// immutable original click. `pos` is the unit's tile position in the
/// snapshot. `reservation` is the unit's prior reserved slot, if any.
struct Claimant {
	UnitId unit = 0;
	Pos pos;
	Pos goal;
	std::optional<Pos> reservation;
};

/// Result: one assigned slot per claimant (same order as the input snapshot),
/// or nullopt when the claimant stays unassigned this pass.
struct Assignment {
	UnitId unit = 0;
	std::optional<Pos> slot;
};

namespace detail {

/// Bounded deterministic flood (8-way, no corner cutting) from `from`.
/// COORDINATE STORAGE (Astra source review): the field holds only the visited
/// cells and their route lengths, in FIFO visit order, at most `maxVisited`
/// entries - no rectangular per-claimant array and no full-map
/// initialization. Lookup scans the stored entries; a cell OUTSIDE EITHER
/// BOUND (below or above min/max) or outside the seed's reachable set reads
/// as unreachable (-1). Fixed neighbour order keeps it deterministic.
struct FloodField {
	Pos min{0, 0};
	Pos max{0, 0};
	std::vector<std::pair<Pos, int>> visited;

	int At(const Pos &p) const
	{
		if (p.x < min.x || p.x > max.x || p.y < min.y || p.y > max.y) {
			return -1;
		}
		for (const auto &cell : visited) {
			if (cell.first == p) {
				return cell.second;
			}
		}
		return -1;
	}
};

inline FloodField FloodRoutes(const MapSnapshot &map, const Pos &from, const Pos &boundsMin,
								const Pos &boundsMax, int maxVisited = 256)
{
	FloodField field;
	field.min = boundsMin;
	field.max = boundsMax;
	// Refuse before ANY push: a seed outside the window bounds (below or above
	// boundsMin/boundsMax), or a non-positive visited cap, must store nothing
	// (no walkability check runs first).
	if (from.x < boundsMin.x || from.x > boundsMax.x || from.y < boundsMin.y || from.y > boundsMax.y
		|| maxVisited <= 0) {
		return field;
	}
	if (!map.Walkable(from)) {
		return field;
	}
	std::vector<Pos> queue;
	queue.reserve(64);
	field.visited.push_back({from, 0});
	queue.push_back(from);
	int visited = 1;
	for (size_t head = 0; head < queue.size() && visited < maxVisited; ++head) {
		const Pos cur = queue[head];
		const int curDist = field.At(cur);
		// Fixed 8-neighbour order: y then x, diagonals last.
		static const int offsets[8][2] = {{0, -1}, {0, 1}, {-1, 0}, {1, 0}, {-1, -1}, {-1, 1}, {1, -1}, {1, 1}};
		for (const auto &off : offsets) {
			const Pos next{cur.x + off[0], cur.y + off[1]};
			if (next.x < boundsMin.x || next.x > boundsMax.x || next.y < boundsMin.y || next.y > boundsMax.y) {
				continue;
			}
			if (field.At(next) != -1 || !map.Walkable(next)) {
				continue;
			}
			const bool diagonal = off[0] != 0 && off[1] != 0;
			if (diagonal) {
				// No corner cutting: both orthogonal neighbours must be walkable.
				if (!map.Walkable({cur.x + off[0], cur.y}) || !map.Walkable({cur.x, cur.y + off[1]})) {
					continue;
				}
			}
			field.visited.push_back({next, curDist + 1});
			queue.push_back(next);
			if (++visited >= maxVisited) {
				break;
			}
		}
	}
	return field;
}

/// All cells with 1 <= Chebyshev(goal, cell) <= 3, sorted by y then x. The
/// centre (exact goal) is handled separately by the exact pass.
inline std::vector<Pos> RingCells(const MapSnapshot &map, const Pos &goal)
{
	std::vector<Pos> cells;
	for (int dy = -3; dy <= 3; ++dy) {
		for (int dx = -3; dx <= 3; ++dx) {
			if (dx == 0 && dy == 0) {
				continue;
			}
			const Pos p{goal.x + dx, goal.y + dy};
			if (map.InBounds(p)) {
				cells.push_back(p);
			}
		}
	}
	return cells;
}

} // namespace detail

/// Assign destination slots for one snapshot. Pure: reads `map` and `claimants`,
/// writes only the returned vector.
///
/// Claimants are processed in UnitNumber order regardless of input order.
///
/// A claimant's own current tile is a legal candidate when it lies in the
/// ring window (route length 0): a unit already standing on a legal free cell
/// near its click keeps that cell instead of being re-targeted elsewhere
/// (no ratchet; "wait singly outside" for a jammed unit).
///
/// Order of decisions (all deterministic):
///  1. Retain valid reservations in UnitNumber order. A reservation is valid
///     when it is in bounds, Settleable, within Chebyshev 3 of that claimant's
///     goal, reachable from the claimant by a bounded legal route (a blocked
///     reservation - behind a wall or enemy, or beyond the bounded search -
///     is dropped), and not claimed by an earlier claimant in this pass.
///  2. Exact pass: claimants without a slot, in UnitNumber order, take their
///     exact goal if it is free.
///  3. Ring pass: the remainder, still in UnitNumber order, take the best
///     candidate among the 48 ring cells: shortest bounded-flood route length
///     from the claimant, then lower y, then lower x. Unreachable or blocked
///     cells are skipped.
inline std::vector<Assignment> AssignDestinationSlots(const MapSnapshot &map,
													  const std::vector<Claimant> &claimants)
{
	// Process in UnitNumber order; emit results in input order.
	std::vector<size_t> order(claimants.size());
	std::iota(order.begin(), order.end(), 0);
	std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
		return claimants[a].unit < claimants[b].unit;
	});

	std::vector<Assignment> result;
	result.reserve(claimants.size());
	for (const Claimant &c : claimants) {
		result.push_back(Assignment{c.unit, std::nullopt});
	}

	// Cells claimed in this pass (reservations + new assignments), indexed by
	// processing order position.
	std::vector<std::optional<Pos>> claimed(claimants.size());

	// One bounded flood per claimant, on demand: the window is the claimant's
	// position plus the goal's Chebyshev-4 box, clamped to the map. It is
	// shared by the reservation-reachability check and the ring pass, so each
	// claimant is flooded at most once per pass.
	std::vector<detail::FloodField> fields(claimants.size());
	std::vector<char> flooded(claimants.size(), 0);
	auto ensureFlood = [&](size_t i) {
		if (!flooded[i]) {
			const Claimant &c = claimants[i];
			const Pos windowMin{std::min(c.pos.x, c.goal.x - 4), std::min(c.pos.y, c.goal.y - 4)};
			const Pos windowMax{std::max(c.pos.x, c.goal.x + 4), std::max(c.pos.y, c.goal.y + 4)};
			const Pos boundsMin{std::max(0, windowMin.x), std::max(0, windowMin.y)};
			const Pos boundsMax{std::min(map.width - 1, windowMax.x), std::min(map.height - 1, windowMax.y)};
			fields[i] = detail::FloodRoutes(map, c.pos, boundsMin, boundsMax);
			flooded[i] = 1;
		}
	};

	// 1. Retain valid reservations, UnitNumber order.
	for (size_t oi = 0; oi < order.size(); ++oi) {
		const size_t i = order[oi];
		const Claimant &c = claimants[i];
		if (!c.reservation) {
			continue;
		}
		const Pos p = *c.reservation;
		if (!map.InBounds(p) || !map.Settleable(p)) {
			continue;
		}
		if (Chebyshev(p, c.goal) > 3) {
			continue;
		}
		// A blocked reservation is never retained: the cell must be reachable
		// by a bounded legal route from the claimant (pos == reservation has
		// route 0). The unit falls through to the exact and ring passes.
		ensureFlood(i);
		if (fields[i].At(p) == -1) {
			continue;
		}
		bool taken = false;
		for (size_t oj = 0; oj < oi; ++oj) {
			const size_t j = order[oj];
			if (claimed[j] && *claimed[j] == p) {
				taken = true;
				break;
			}
		}
		if (!taken) {
			claimed[i] = p;
		}
	}

	// 2. Exact pass across all claimants, UnitNumber order.
	for (size_t oi = 0; oi < order.size(); ++oi) {
		const size_t i = order[oi];
		if (claimed[i]) {
			continue;
		}
		const Pos goal = claimants[i].goal;
		if (!map.Settleable(goal)) {
			continue;
		}
		bool taken = false;
		for (size_t oj = 0; oj < order.size(); ++oj) {
			const size_t j = order[oj];
			if (j != i && claimed[j] && *claimed[j] == goal) {
				taken = true;
				break;
			}
		}
		if (!taken) {
			claimed[i] = goal;
		}
	}

	// 3. Ring pass, UnitNumber order; route length then y then x.
	for (size_t oi = 0; oi < order.size(); ++oi) {
		const size_t i = order[oi];
		if (claimed[i]) {
			continue;
		}
		const Claimant &c = claimants[i];
		ensureFlood(i);
		const detail::FloodField &dist = fields[i];
		const std::vector<Pos> rings = detail::RingCells(map, c.goal);
		std::optional<Pos> best;
		int bestRoute = -1;
		for (const Pos &p : rings) {
			if (!map.Settleable(p)) {
				continue;
			}
			bool taken = false;
			for (size_t oj = 0; oj < order.size(); ++oj) {
				const size_t j = order[oj];
				if (j != i && claimed[j] && *claimed[j] == p) {
					taken = true;
					break;
				}
			}
			if (taken) {
				continue;
			}
			const int route = dist.At(p);
			if (route == -1) {
				continue; // no legal local route
			}
			if (!best || route < bestRoute || (route == bestRoute && (p.y < best->y || (p.y == best->y && p.x < best->x)))) {
				best = p;
				bestRoute = route;
			}
		}
		if (best) {
			claimed[i] = best;
		}
	}

	for (size_t i = 0; i < claimants.size(); ++i) {
		result[i].slot = claimed[i];
	}
	return result;
}

} // namespace simp

#endif // SIMP_DESTSLOT_H
