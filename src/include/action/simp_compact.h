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

/// Is this local player eligible to issue an experimental ground click?
bool LocalCompactMove(const CUnit &unit, EFlushMode flush);

/// Mark an explicit Move order as an eligible compact click. Marks only when
/// the explicit human intent is given (default false: Lua, AI, queued and
/// internal moves never mark), the option is on, the command flushed the
/// queue, the game is single player and the unit is a plain human-controlled
/// 1x1 land mover.
void CompactMarkMove(COrder_Move &order, const CUnit &unit, EFlushMode flush,
					 bool humanIntent);

/// Record a promoted marked order. The order holds before stepping (no step
/// runs in the promotion tick) and is allocated at that cycle's end, after
/// UnitActionsEachCycle. A claim of a replaced order is cancelled at this
/// point unless the unit physically occupies its tile.
void CompactNotifyPromotion(const CUnit &unit);

/// True when the unit promoted a marked order in this cycle and must not step
/// yet (the allocation happens at this cycle's end).
bool CompactHoldPromoted(const CUnit &unit);

/// Allocation and claim sweep, called after UnitActionsEachCycle. Allocates
/// reserved tiles for pending claimants (retrying unassigned or invalidated
/// claims every pass) and releases claims that are no longer held (departure,
/// removal, replacement of an unoccupied reservation).
void CompactAfterUnitActions();

/// The tile this unit's marked order has reserved, if any. The claim is bound
/// to the exact order instance (generation) that owns it.
std::optional<Vec2i> CompactReservedTile(const CUnit &unit);

/// The tile of the unit's retained claim — bound while the order is
/// current, physically retained (unbound) while the unit rests on it
/// after the Still replacement. Never retargets the pathfinder.
std::optional<Vec2i> CompactHeldTileOf(const CUnit &unit);

/// The one occupancy relaxation: may the mover step onto `pos` even though
/// living units stand there? Only the mover's own reserved destination may be
/// entered while occupied, only for the terrain-enterable footprint with
/// normal masks and diagonal sides, and only for a single live same-owner
/// same-click opposite-lane partner. Every other occupant blocks exactly as
/// the legacy rules do: enemies (moving or not), sea units, idle units,
/// holders.
bool CompactMayEnterTile(const CUnit &mover, const Vec2i &pos);

/// A reciprocal reservation grants planning access only. Both real path
/// steps must agree at the end of the cycle before either unit can move.
bool CompactExchangePeers(const CUnit &unit, const CUnit &other);
bool CompactStageExchange(const CUnit &unit, const Vec2i &next);
constexpr int DeferredExchange = -4; // internal NextPathElement -> DoActionMove

/// Internal commit helpers for a validated pair (no unilateral entry).
void ExchangeUnitTiles(CUnit &a, CUnit &b);
void StartExchangeStep(CUnit &unit, const Vec2i &dir);

/// Completion gate for a marked move order: the order may finish only on its
/// exact own reserved slot, aligned with the order's click, standing still
/// (Moving 0, IX IY 0), with lawful cache membership including self.
bool CompactCompletionLegal(const CUnit &unit, const COrder_Move &order);

/// Entry gate re-checked at every step: both NextPathElement checks (including
/// the WAIT-expiry replan) and the live MoveToXY assertion. Unmarked orders
/// and the flag OFF get exactly the legacy UnitCanBeAt terrain rule; a marked
/// mover admits at most its reserved destination partner.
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

/// True when compact is active and the current order is a marked move.
bool CompactMarkedMover(const CUnit &unit);
} // namespace simp

#endif // SIMP_COMPACT_H
