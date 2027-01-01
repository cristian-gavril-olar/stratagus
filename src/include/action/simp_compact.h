/*
 * simp_compact.h - SIM.P stage 1: compact destination slots (default OFF).
 *
 * Two same-owner units whose explicit flush-On human ground Move commands
 * share one click may pair onto that tile in distinct lanes. A third claimant
 * of the same click is denied the pair and takes a free neighbouring tile.
 *
 * Scope guards (Astra review, SIM.P "GLM7 first goal"):
 *  - Only explicit single-player plain human ground Move orders with flush On
 *    are marked; unmarked orders and the flag OFF run the legacy code.
 *  - The clicked goal of an order is immutable; a reservation only retargets
 *    the pathfinder. Claims are owned by the unit slot, never by a cloned
 *    order.
 *  - No teleport, no yield, no inserted orders; a blocked pair waits and may
 *    replan, and never claims arrival on a timeout.
 */

#ifndef SIMP_COMPACT_H
#define SIMP_COMPACT_H

#include <optional>

#include "vec2i.h"

class CUnit;
class COrder_Move;
enum class EFlushMode;

namespace simp
{
/// True when the compact-destination option is enabled (default OFF).
bool CompactActive();

/// Mark an explicit Move order as an eligible compact click. Marks only when
/// the option is on, the command flushed the queue, the game is single player
/// and the unit is a plain human-controlled 1x1 land mover.
void CompactMarkMove(COrder_Move &order, const CUnit &unit, EFlushMode flush);

/// Record a promoted marked order for allocation. Called at promotion in
/// actions.cpp; the unit waits one batch before it is allocated.
void CompactNotifyPromotion(const CUnit &unit);

/// Allocation and claim sweep, called after UnitActionsEachCycle. Allocates
/// reserved tiles for pending claimants and releases claims that are no
/// longer held (departure, removal, flush of an unoccupied claim).
void CompactAfterUnitActions();

/// The tile this unit's marked order has reserved, if any.
std::optional<Vec2i> CompactReservedTile(const CUnit &unit);

/// The one occupancy rule: may the mover step onto `pos` even though living
/// land units stand there? Only the mover's own reserved tile may be entered
/// while occupied, only for the terrain-enterable footprint, and only when
/// every occupant is the single permitted same-owner partner. Every other
/// cached unit (enemies included, moving or not) blocks as before. Terrain
/// masks are always preserved.
bool CompactMayEnterTile(const CUnit &mover, const Vec2i &pos);

/// Entry gate for the adjacent movement checks (both NextPathElement checks,
/// including the WAIT-expiry replan) and the live MoveToXY assertion.
/// Unmarked orders and the flag OFF get exactly the legacy UnitCanBeAt
/// terrain rule. A marked mover keeps the terrain rule but must admit every
/// resting living land occupant through CompactMayEnterTile; moving occupants
/// remain the legacy transient cross-through.
bool CompactEntryAllowed(const CUnit &mover, const Vec2i &pos);

/// Live assertion used by CUnit::MoveToXY: with the option on, a marked mover
/// must never enter a tile except through the rule above.
void CompactAssertEntry(const CUnit &mover, const Vec2i &pos);

/// Drop all pending and claimed state (map teardown, tests).
void CompactClean();

/// Number of claims currently registered on `tile` (diagnostics, tests).
int CompactClaimsOnTile(const Vec2i &tile);

/// Lane of the unit's claim on its reserved tile, or -1 (diagnostics, tests).
int CompactLaneOf(const CUnit &unit);
} // namespace simp

#endif // SIMP_COMPACT_H
