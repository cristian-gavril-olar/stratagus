/*
 * simp_compact.cpp - SIM.P stage 1: compact destination slots (default OFF).
 *
 * One occupancy rule everywhere (Astra review, item 3): a marked mover may
 * enter only its own reserved tile while it is occupied, only when the
 * terrain footprint is enterable as usual, and only when every living land
 * occupant is the single permitted same-owner partner. Terrain masks, both
 * diagonal sides and every blocking UnitCache entry (including moving
 * enemies) are preserved; the general UnitCanBeAt is unchanged.
 */

//@{

#include "action/simp_compact.h"

#include <algorithm>
#include <vector>

#include "action/action_move.h"
#include "actions.h"
#include "commands.h"
#include "map.h"
#include "settings.h"
#include "stratagus.h"
#include "unit.h"
#include "unit_manager.h"
#include "unit_find.h"

namespace simp {

namespace {

/// A reserved destination tile owned by a unit slot. `lane` distinguishes the
/// two paired units resting on one tile (0 and 1, renumbered by unit slot so
/// reverse issuance gives identical assignments). `click` is the immutable
/// goal of the order the claim was allocated for: a re-commanded unit's stale
/// claim is released, never transferred to the new click.
struct Claim {
	int slot = 0;
	int player = 0;
	Vec2i tile{0, 0};
	int lane = 0;
	Vec2i click{0, 0};
};

/// A promoted marked order waiting for its (deferred, one-batch) allocation.
struct PendingClaimant {
	int slot = 0;
	unsigned long promotedCycle = 0;
};

std::vector<Claim> g_claims;
std::vector<PendingClaimant> g_pending;

const COrder_Move *MarkedMoveOrder(const CUnit &unit)
{
	if (unit.Orders.empty() || unit.Orders[0] == nullptr
		|| unit.Orders[0]->Action != UnitAction::Move) {
		return nullptr;
	}
	const COrder_Move *order = dynamic_cast<const COrder_Move *>(unit.Orders[0].get());
	return order != nullptr && order->IsSimpCompactMarked() ? order : nullptr;
}

const Claim *ClaimOf(const CUnit &unit)
{
	const int slot = UnitNumber(unit);
	for (const Claim &claim : g_claims) {
		if (claim.slot == slot) {
			return &claim;
		}
	}
	return nullptr;
}

bool ClaimedOnTile(const Vec2i &tile)
{
	for (const Claim &claim : g_claims) {
		if (claim.tile == tile) {
			return true;
		}
	}
	return false;
}

bool SameOwnerAs(const Claim &claim, const CUnit &unit)
{
	return claim.player == unit.Player->Index;
}

/// Terrain enterable and free of living land occupants (idle units, holders
/// and moving units all block a settling claimant). Flyers and dying units
/// never block a land mover.
bool TileSettleable(const CUnit &mover, const Vec2i &tile)
{
	if (Map.Info.IsPointOnMap(tile) == false) {
		return false;
	}
	if (UnitTypeCanBeAt(*mover.Type, tile) == false) {
		return false;
	}
	const CMapField &mf = *Map.Field(tile);
	for (const CUnit *other : mf.UnitCache) {
		if (other == &mover || other->Destroyed || other->IsAlive() == false
			|| other->Removed) {
			continue;
		}
		if (other->Type->MoveType != EMovement::Land) {
			continue;
		}
		return false;
	}
	return true;
}

/// Deterministic fallback: the closest free tile by Chebyshev ring (1..3)
/// around the immutable click, rings outward, y then x within a ring. Claims
/// and every living land occupant block a candidate. No legal free cell means
/// the claimant stays unassigned and its order keeps waiting.
void ClaimRingFallback(const CUnit &unit, const Vec2i &goal)
{
	for (int r = 1; r <= 3; ++r) {
		for (int dy = -r; dy <= r; ++dy) {
			for (int dx = -r; dx <= r; ++dx) {
				if (std::max(std::abs(dx), std::abs(dy)) != r) {
					continue; // cells of the exact ring only
				}
				const Vec2i p{static_cast<short>(goal.x + dx), static_cast<short>(goal.y + dy)};
				if (Map.Info.IsPointOnMap(p) == false || ClaimedOnTile(p)
					|| TileSettleable(unit, p) == false) {
					continue;
				}
				g_claims.push_back(Claim{UnitNumber(unit), unit.Player->Index, p, 0, goal});
				return;
			}
		}
	}
}

/// Lanes of a shared tile are renumbered by unit slot, so the same set of
/// claimants always ends with the same lane assignment regardless of the
/// order in which the commands were issued.
void RenumberLanes(const Vec2i &tile)
{
	std::vector<Claim *> onTile;
	for (Claim &claim : g_claims) {
		if (claim.tile == tile) {
			onTile.push_back(&claim);
		}
	}
	std::sort(onTile.begin(), onTile.end(), [](const Claim *a, const Claim *b) {
		return a->slot < b->slot;
	});
	for (size_t i = 0; i < onTile.size(); ++i) {
		onTile[i]->lane = static_cast<int>(i);
	}
}

/// A claim is retained while its unit lives on the map and either still
/// carries the marked move order the claim was allocated for (in transit, or
/// resting with the move still current), or physically occupies the tile with
/// a later order (Still/Stop/hold and queued follow-ups keep it until actual
/// departure). A re-commanded unit's stale claim is released; the new click
/// is allocated on its own pass.
bool ClaimStillHeld(const Claim &claim)
{
	if (UnitManager == nullptr) {
		return false;
	}
	CUnit *unit = nullptr;
	for (CUnit *candidate : UnitManager->GetUnits()) {
		if (UnitNumber(*candidate) == claim.slot) {
			unit = candidate;
			break;
		}
	}
	if (unit == nullptr || unit->Destroyed || unit->IsAlive() == false || unit->Removed) {
		return false;
	}
	if (const COrder_Move *order = MarkedMoveOrder(*unit)) {
		return order->GetGoalPos() == claim.click;
	}
	return unit->tilePos == claim.tile;
}

/// A claimant is (re)verified at allocation time: exact current order, alive,
/// mobile, on-map 1x1 land, breakable.
bool ClaimantEligible(const CUnit &unit)
{
	if (MarkedMoveOrder(unit) == nullptr) {
		return false;
	}
	if (unit.Destroyed || unit.IsAlive() == false || unit.Removed) {
		return false;
	}
	if (unit.CanMove() == false) {
		return false;
	}
	if (unit.Type->MoveType != EMovement::Land
		|| unit.Type->TileWidth != 1 || unit.Type->TileHeight != 1) {
		return false;
	}
	if (unit.Anim.Unbreakable) {
		return false;
	}
	if (Map.Info.IsPointOnMap(unit.tilePos) == false) {
		return false;
	}
	return true;
}

/// Terrain-only enterability: the movement mask minus the unit-occupancy
/// bits must be clear on every footprint tile. Walls, rocks, forests,
/// buildings and water block exactly as before; standing units are judged
/// separately (the one occupancy rule).
bool TerrainEnterable(const CUnit &mover, const Vec2i &pos)
{
	const int mask = mover.Type->MovementMask
					 & ~(MapFieldLandUnit | MapFieldAirUnit | MapFieldSeaUnit);
	int h = mover.Type->TileHeight;
	const int w = mover.Type->TileWidth;
	unsigned int index = pos.y * Map.Info.MapWidth;
	do {
		for (int addx = 0; addx < w; ++addx) {
			if (Map.Info.IsPointOnMap(pos.x + addx, pos.y) == false) {
				return false;
			}
			if (Map.Field(pos.x + addx + index)->CheckMask(mask)) {
				return false;
			}
		}
		index += Map.Info.MapWidth;
	} while (--h);
	return true;
}

} // namespace

bool CompactActive()
{
	return GameSettings.GetUserGameSetting(Settings::UserGameSettingSimpCompactDestination);
}

void CompactMarkMove(COrder_Move &order, const CUnit &unit, EFlushMode flush)
{
	if (CompactActive() == false
		|| flush != EFlushMode::On
		|| GameSettings.NetGameType != NetGameTypes::SettingsSinglePlayerGame
		|| unit.Player->AiEnabled
		|| unit.CanMove() == false
		|| unit.Type->MoveType != EMovement::Land
		|| unit.Type->TileWidth != 1
		|| unit.Type->TileHeight != 1) {
		return;
	}
	order.SetSimpCompactMarked(true);
}

void CompactNotifyPromotion(const CUnit &unit)
{
	if (CompactActive() == false) {
		return;
	}
	if (const COrder_Move *order = MarkedMoveOrder(unit)) {
		// A claim from a different click is stale the moment the new order
		// is promoted: drop it before the order's first execution, so the
		// order never completes on a reservation it no longer owns (no
		// false arrival). The new click is allocated on the next pass.
		const Vec2i click = order->GetGoalPos();
		g_claims.erase(std::remove_if(g_claims.begin(), g_claims.end(),
									  [&](const Claim &claim) {
										  return claim.slot == UnitNumber(unit)
											 && claim.click != click;
									  }),
					   g_claims.end());
	} else {
		return;
	}
	const int slot = UnitNumber(unit);
	for (const PendingClaimant &p : g_pending) {
		if (p.slot == slot) {
			return;
		}
	}
	g_pending.push_back(PendingClaimant{slot, GameCycle});
}

void CompactAfterUnitActions()
{
	if (CompactActive() == false) {
		g_claims.clear();
		g_pending.clear();
		return;
	}

	// Retain active claims before new ones; drop released ones.
	g_claims.erase(std::remove_if(g_claims.begin(), g_claims.end(),
								  [](const Claim &claim) { return ClaimStillHeld(claim) == false; }),
				   g_claims.end());

	// Promotions wait one batch before they are allocated.
	std::vector<const CUnit *> claimants;
	std::vector<PendingClaimant> remaining;
	for (const PendingClaimant &p : g_pending) {
		if (p.promotedCycle >= GameCycle || UnitManager == nullptr) {
			remaining.push_back(p);
			continue;
		}
		CUnit *unit = nullptr;
		for (CUnit *candidate : UnitManager->GetUnits()) {
			if (UnitNumber(*candidate) == p.slot) {
				unit = candidate;
				break;
			}
		}
		if (unit == nullptr || ClaimantEligible(*unit) == false) {
			continue; // order changed, died or became ineligible meanwhile
		}
		if (ClaimOf(*unit) != nullptr) {
			continue; // already holds a valid reservation
		}
		claimants.push_back(unit);
	}
	g_pending = std::move(remaining);

	// UnitNumber order, regardless of issuance order.
	std::sort(claimants.begin(), claimants.end(),
			  [](const CUnit *a, const CUnit *b) { return UnitNumber(*a) < UnitNumber(*b); });

	for (const CUnit *unit : claimants) {
		const COrder_Move *order = MarkedMoveOrder(*unit);
		if (order == nullptr) {
			continue;
		}
		const Vec2i goal = order->GetGoalPos();
		std::vector<const Claim *> onGoal;
		for (const Claim &claim : g_claims) {
			if (claim.tile == goal) {
				onGoal.push_back(&claim);
			}
		}
		if (onGoal.empty()) {
			if (TileSettleable(*unit, goal)) {
				g_claims.push_back(Claim{UnitNumber(*unit), unit->Player->Index, goal, 0, goal});
			} else {
				ClaimRingFallback(*unit, goal);
			}
		} else if (onGoal.size() == 1 && SameOwnerAs(*onGoal[0], *unit)
				   && TileSettleable(*unit, goal)) {
			// Only same-owner matching compact clicks may pair.
			g_claims.push_back(Claim{UnitNumber(*unit), unit->Player->Index, goal, 1, goal});
			RenumberLanes(goal);
		} else {
			// Third claimant denied the pair: takes a neighbour.
			ClaimRingFallback(*unit, goal);
		}
	}
}

std::optional<Vec2i> CompactReservedTile(const CUnit &unit)
{
	if (CompactActive() == false) {
		return std::nullopt;
	}
	const Claim *claim = ClaimOf(unit);
	if (claim == nullptr || MarkedMoveOrder(unit) == nullptr) {
		return std::nullopt;
	}
	return claim->tile;
}

bool CompactMayEnterTile(const CUnit &mover, const Vec2i &pos)
{
	const std::optional<Vec2i> reserved = CompactReservedTile(mover);
	if (!reserved || *reserved != pos) {
		return false; // only the mover's own reserved tile may be entered while occupied
	}
	if (Map.Info.IsPointOnMap(pos) == false) {
		return false;
	}
	if (TerrainEnterable(mover, pos) == false) {
		return false; // terrain masks preserved
	}
	const CMapField &mf = *Map.Field(pos);
	const CUnit *partner = nullptr;
	for (const CUnit *other : mf.UnitCache) {
		if (other == &mover || other->Destroyed || other->IsAlive() == false
			|| other->Removed) {
			continue;
		}
		if (other->Type->MoveType != EMovement::Land) {
			continue; // flyers and sea units do not block a land mover
		}
		if (mover.Player->IsEnemy(*other)) {
			return false; // every blocking entry is preserved, moving or not
		}
		if (other->Player->Index != mover.Player->Index) {
			return false; // neutral and allied non-same-owner units block
		}
		const Claim *claim = ClaimOf(*other);
		if (claim == nullptr || claim->tile != pos) {
			return false; // random idle units and holders block
		}
		if (partner != nullptr && partner != other) {
			return false; // at most its permitted partner
		}
		partner = other;
	}
	return true;
}

bool CompactEntryAllowed(const CUnit &mover, const Vec2i &pos)
{
	if (CompactActive() == false || MarkedMoveOrder(mover) == nullptr) {
		return UnitCanBeAt(mover, pos);
	}
	if (Map.Info.IsPointOnMap(pos) == false
		|| TerrainEnterable(mover, pos) == false) {
		return false; // terrain masks preserved
	}
	const CMapField &mf = *Map.Field(pos);
	for (const CUnit *other : mf.UnitCache) {
		if (other == &mover || other->Destroyed || other->IsAlive() == false
			|| other->Removed || other->Type->MoveType != EMovement::Land) {
			continue;
		}
		if (other->Moving) {
			continue; // moving occupants stay the legacy transient cross-through
		}
		if (CompactMayEnterTile(mover, pos) == false) {
			return false; // a resting occupant must be the permitted partner on the reserved tile
		}
	}
	return true;
}

void CompactAssertEntry(const CUnit &mover, const Vec2i &pos)
{
	if (CompactActive() == false || MarkedMoveOrder(mover) == nullptr) {
		return;
	}
	Assert(CompactEntryAllowed(mover, pos));
}

void CompactClean()
{
	g_claims.clear();
	g_pending.clear();
}

int CompactClaimsOnTile(const Vec2i &tile)
{
	int count = 0;
	for (const Claim &claim : g_claims) {
		if (claim.tile == tile) {
			++count;
		}
	}
	return count;
}

int CompactLaneOf(const CUnit &unit)
{
	const Claim *claim = ClaimOf(unit);
	return claim != nullptr ? claim->lane : -1;
}

} // namespace simp

//@}
