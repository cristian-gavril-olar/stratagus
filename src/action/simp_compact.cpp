/*
 * simp_compact.cpp - SIM.P stage 1: compact destination slots (default OFF).
 *
 * One occupancy relaxation everywhere (Astra review, repaired): a marked
 * mover may enter only its own reserved destination while it is occupied,
 * only for the terrain-enterable footprint with normal masks and diagonal
 * sides, and only for a single live same-owner same-click opposite-lane
 * partner. Every other occupant blocks exactly as the legacy rules do:
 * enemies (moving or not), sea units, idle units, holders.
 *
 * Claims are bound to the exact order instance (generation) that owns them;
 * a replaced order's unoccupied reservation is cancelled, physical occupancy
 * is retained until departure or removal, and incumbents are never
 * renumbered.
 */

//@{

#include "action/simp_compact.h"

#include <algorithm>
#include <cstdlib>
#include <vector>

#include "action/action_move.h"
#include "actions.h"
#include "commands.h"
#include "map.h"
#include "netconnect.h"
#include "network.h"
#include "pathfinder.h"
#include "settings.h"
#include "stratagus.h"
#include "unit.h"
#include "unit_manager.h"
#include "unit_find.h"

namespace simp {

namespace {

/// A reserved destination tile owned by a unit slot. `lane` distinguishes the
/// two paired units resting on one tile (incumbents are never renumbered; a
/// new claim takes the free lane). `click` is the immutable goal of the order
/// the claim was allocated for; `order` binds the claim to that exact order
/// instance, so a replaced order's reservation is cancelled unless the unit
/// physically occupies the tile.
struct Claim {
	int slot = 0;
	int player = 0;
	Vec2i tile{0, 0};
	int lane = 0;
	Vec2i click{0, 0};
	const COrder_Move *order = nullptr;
	int peer = -1; // reciprocal start reservation, never permission to enter
};

struct ExchangeStep {
	int slot;
	int peer;
	const COrder_Move *order;
	Vec2i from;
	Vec2i to;
};

std::vector<ExchangeStep> g_steps;

/// A promoted marked order waiting for its allocation at this cycle's end.
struct PendingClaimant {
	int slot = 0;
	unsigned long promotedCycle = 0;
};

std::vector<Claim> g_claims;
std::vector<PendingClaimant> g_pending;
/// Slots that promoted a marked order in the current cycle: they hold before
/// stepping (no step runs before the allocation at the cycle's end).
std::vector<int> g_justPromoted;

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

/// The claim bound to the unit's exact current marked order (same order
/// instance, aligned click), if any.
const Claim *BoundClaimOf(const CUnit &unit)
{
	const COrder_Move *order = MarkedMoveOrder(unit);
	if (order == nullptr) {
		return nullptr;
	}
	const int slot = UnitNumber(unit);
	for (const Claim &claim : g_claims) {
		if (claim.slot == slot && claim.order == order
			&& claim.click == order->GetGoalPos()) {
			return &claim;
		}
	}
	return nullptr;
}

/// Does the unit hold any claim on this tile (its permitted-partner test)?
bool UnitHasClaimOnTile(const CUnit &unit, const Vec2i &tile)
{
	const int slot = UnitNumber(unit);
	for (const Claim &claim : g_claims) {
		if (claim.slot == slot && claim.tile == tile) {
			return true;
		}
	}
	return false;
}

/// Is `other` the one permitted partner for `mover` entering its own reserved
/// tile: live, land, same owner, holding a claim on this exact tile for the
/// same click, in the opposite lane. The partner's claim may be the physically
/// retained one (a resting partner's order is replaced by Still, so its claim
/// is stale-but-retained); the MOVER's own destination is the bound one.
bool IsPermittedPartner(const CUnit &mover, const CUnit &other, const Vec2i &pos)
{
	if (other.Destroyed || other.IsAlive() == false || other.Removed
		|| other.Type->MoveType != EMovement::Land) {
		return false;
	}
	if (other.Player->Index != mover.Player->Index) {
		return false;
	}
	const Claim *moverClaim = BoundClaimOf(mover);
	const Claim *otherClaim = ClaimOf(other);
	if (moverClaim == nullptr || otherClaim == nullptr) {
		return false;
	}
	if (otherClaim->tile != pos || !UnitHasClaimOnTile(mover, pos)) {
		return false; // the partner claim and the mover's own claim sit on the same tile
	}
	if (otherClaim->click != moverClaim->click) {
		return false; // same-click partners only
	}
	return otherClaim->lane != moverClaim->lane; // opposite lane
}

/// Lanes of a shared tile: the new claim takes the free lane; incumbents are
/// never renumbered.
void AssignFreeLane(Claim &newClaim)
{
	bool lane0Taken = false;
	bool lane1Taken = false;
	for (const Claim &claim : g_claims) {
		if (&claim == &newClaim || claim.tile != newClaim.tile) {
			continue;
		}
		if (claim.lane == 0) {
			lane0Taken = true;
		} else if (claim.lane == 1) {
			lane1Taken = true;
		}
	}
	newClaim.lane = lane0Taken ? 1 : 0;
}

/// Terrain-only enterability: the movement mask minus the unit-occupancy
/// bits must be clear on every footprint tile. Walls, rocks, forests,
/// buildings and water block exactly as before; standing units are judged
/// separately (the one relaxation).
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

/// A claim is retained while its unit lives on the map and either physically
/// occupies its tile (Still/Stop/hold and re-issued commands keep it until
/// actual departure or removal), or still carries the exact bound marked
/// order, aligned with the claim's click (in transit). A replaced order's
/// unoccupied reservation is cancelled.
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
	if (unit->tilePos == claim.tile) {
		return true; // physical occupancy stays until departure or removal
	}
	const COrder_Move *current = MarkedMoveOrder(*unit);
	return current != nullptr && claim.order == current
		   && claim.click == current->GetGoalPos(); // recheck alignment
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

CUnit *FindUnitBySlot(int slot)
{
	if (UnitManager == nullptr) {
		return nullptr;
	}
	for (CUnit *candidate : UnitManager->GetUnits()) {
		if (UnitNumber(*candidate) == slot) {
			return candidate;
		}
	}
	return nullptr;
}

bool SoleOccupant(const CUnit &unit)
{
	const auto &cache = Map.Field(unit.tilePos)->UnitCache;
	return cache.size() == 1 && cache[0] == &unit;
}

bool ReadyForExchange(const CUnit &unit)
{
	return ClaimantEligible(unit) && !unit.Orders[0]->Finished && !unit.Wait
		   && !unit.Moving && !unit.IX && !unit.IY && SoleOccupant(unit);
}

// Only two distinct same-batch orders targeting each other's starts qualify.
// Reserve both before the ordinary allocation pass can assign a fallback.
void ReserveExchanges(const std::vector<const CUnit *> &claimants)
{
	for (const CUnit *a : claimants) {
		if (!ReadyForExchange(*a) || ClaimOf(*a)) {
			continue;
		}
		const auto *oa = MarkedMoveOrder(*a);
		const Vec2i goal = oa->GetGoalPos();
		if (!Map.Info.IsPointOnMap(goal) || goal == a->tilePos) {
			continue;
		}
		const auto &cache = Map.Field(goal)->UnitCache;
		if (cache.size() != 1) {
			continue;
		}
		const CUnit *b = cache[0];
		if (a->Player != b->Player || UnitNumber(*a) >= UnitNumber(*b)
			|| std::find(claimants.begin(), claimants.end(), b) == claimants.end()
			|| !ReadyForExchange(*b) || ClaimOf(*b) || b->tilePos != goal
			|| MarkedMoveOrder(*b)->GetGoalPos() != a->tilePos
			|| !TerrainEnterable(*a, goal) || !TerrainEnterable(*b, a->tilePos)
			|| std::any_of(g_claims.begin(), g_claims.end(), [&](const Claim &c) {
				   return c.tile == goal || c.tile == a->tilePos;
			   })) {
			continue;
		}
		const int owner = a->Player->Index;
		g_claims.push_back({UnitNumber(*a), owner, goal, 0, goal, oa, UnitNumber(*b)});
		g_claims.push_back({UnitNumber(*b), owner, a->tilePos, 0, a->tilePos,
							MarkedMoveOrder(*b), UnitNumber(*a)});
	}
}

// A staged path element is still at the head of the cached path. Check it
// again at commit time, after both units have had their normal action turn.
bool ValidStep(const CUnit &unit, const ExchangeStep &step)
{
	if (!ReadyForExchange(unit) || MarkedMoveOrder(unit) != step.order
		|| unit.tilePos != step.from || !TerrainEnterable(unit, step.to)) {
		return false;
	}
	const auto &out = unit.pathFinderData->output;
	if (!out.Length) {
		return false;
	}
	const int heading = out.Path[out.Length - 1];
	if (heading < 0 || heading >= 8) {
		return false;
	}
	const Vec2i dir(Heading2X[heading], Heading2Y[heading]);
	return unit.tilePos + dir == step.to
		   && (!dir.x || !dir.y || (TerrainEnterable(unit, {step.from.x, step.to.y})
								   && TerrainEnterable(unit, {step.to.x, step.from.y})));
}

void ResolveExchanges()
{
	std::sort(g_steps.begin(), g_steps.end(),
			  [](const ExchangeStep &a, const ExchangeStep &b) { return a.slot < b.slot; });
	for (const auto &step : g_steps) {
		if (step.slot >= step.peer) {
			continue;
		}
		const auto reverse = std::find_if(g_steps.begin(), g_steps.end(), [&](const ExchangeStep &s) {
			return s.slot == step.peer && s.peer == step.slot && s.from == step.to && s.to == step.from;
		});
		if (reverse == g_steps.end()) {
			continue;
		}
		CUnit *a = FindUnitBySlot(step.slot);
		CUnit *b = FindUnitBySlot(step.peer);
		if (!a || !b || !ValidStep(*a, step) || !ValidStep(*b, *reverse)
			|| !CompactExchangePeers(*a, *b)) {
			continue;
		}
		// Consume the one exchange, keeping each original destination bound.
		for (Claim &claim : g_claims) {
			if (claim.slot == step.slot || claim.slot == step.peer) {
				claim.peer = -1;
			}
		}
		ExchangeUnitTiles(*a, *b);
		StartExchangeStep(*a, step.to - step.from);
		StartExchangeStep(*b, step.from - step.to);
		DebugPrint("SIM.P commit cycle=%lu slots=%d,%d cells=(%d,%d)<->(%d,%d)\n",
				   (unsigned long)GameCycle, step.slot, step.peer, step.from.x, step.from.y,
				   step.to.x, step.to.y);
	}
	for (const auto &step : g_steps) {
		CUnit *unit = FindUnitBySlot(step.slot);
		if (unit && MarkedMoveOrder(*unit) == step.order && unit->tilePos == step.from) {
			// A veto must not consume this direction on the next path lookup.
			unit->pathFinderData->output.Length = 0;
		}
	}
	g_steps.clear();
}

/// Terrain enterable and free of living land occupants (idle units, holders
/// and moving units all block a settling claimant). Flyers never block a land
/// mover; dying units block nobody.
bool TileSettleable(const CUnit &mover, const Vec2i &tile)
{
	if (Map.Info.IsPointOnMap(tile) == false) {
		return false;
	}
	if (TerrainEnterable(mover, tile) == false) {
		return false;
	}
	const CMapField &mf = *Map.Field(tile);
	for (const CUnit *other : mf.UnitCache) {
		if (other == &mover || other->Destroyed || other->IsAlive() == false
			|| other->Removed) {
			continue;
		}
		if (other->Type->MoveType == EMovement::Fly) {
			continue;
		}
		return false;
	}
	return true;
}

/// Like TileSettleable, but the single permitted pair partner (same owner,
/// same click, opposite lane) does not block: the pair shares the reserved
/// destination with capacity 2.
bool TilePairSettleable(const CUnit &mover, const Vec2i &tile, int partnerSlot)
{
	if (Map.Info.IsPointOnMap(tile) == false) {
		return false;
	}
	if (TerrainEnterable(mover, tile) == false) {
		return false;
	}
	const CMapField &mf = *Map.Field(tile);
	for (const CUnit *other : mf.UnitCache) {
		if (other == &mover || other->Destroyed || other->IsAlive() == false
			|| other->Removed) {
			continue;
		}
		if (other->Type->MoveType == EMovement::Fly) {
			continue;
		}
		if (UnitNumber(*other) != partnerSlot) {
			return false;
		}
	}
	return true;
}

/// Deterministic fallback: the closest legal tile by Chebyshev ring (1..4 —
/// the 9x9 local search window, at most 81 candidates) around the immutable
/// click, rings outward, y then x within a ring. A ring cell is legal when
/// terrain-enterable and either free of claims and living land occupants
/// (new claim, lane 0) or held by exactly one same-owner same-click claimant
/// in lane 0 (pair join, lane 1 — both lanes per reachable ring cell).
/// Ties inside a ring resolve by the scan order itself (y then x); claimants
/// are allocated in UnitNumber order, so equal candidates fall to the lower
/// UnitNumber. No legal cell means the claimant stays unassigned (and
/// retries on later passes); its order keeps waiting and never claims
/// arrival.
void ClaimRingFallback(const CUnit &unit, const Vec2i &goal, const COrder_Move *order)
{
	for (int r = 1; r <= 4; ++r) {
		for (int dy = -r; dy <= r; ++dy) {
			for (int dx = -r; dx <= r; ++dx) {
				if (std::max(std::abs(dx), std::abs(dy)) != r) {
					continue; // cells of the exact ring only
				}
				const Vec2i p{static_cast<short>(goal.x + dx), static_cast<short>(goal.y + dy)};
				if (Map.Info.IsPointOnMap(p) == false
					|| TerrainEnterable(unit, p) == false) {
					continue;
				}
				// Pair join: exactly one same-owner same-click claimant, in
				// lane 0, with the pair physically admissible.
				const Claim *sole = nullptr;
				int claimed = 0;
				bool legal = true;
				for (const Claim &claim : g_claims) {
					if (claim.tile != p) {
						continue;
					}
					++claimed;
					if (claimed > 1 || claim.player != unit.Player->Index
						|| claim.click != goal || claim.lane != 0) {
						legal = false;
						break;
					}
					sole = &claim;
				}
				if (legal == false || claimed > 1) {
					continue; // cell full or held for another click/owner
				}
				if (sole != nullptr) {
					if (TilePairSettleable(unit, p, sole->slot) == false) {
						continue;
					}
					g_claims.push_back(Claim{UnitNumber(unit), unit.Player->Index, p, 1, goal, order});
					AssignFreeLane(g_claims.back());
					return;
				}
				if (TileSettleable(unit, p) == false) {
					continue;
				}
				g_claims.push_back(Claim{UnitNumber(unit), unit.Player->Index, p, 0, goal, order});
				return;
			}
		}
	}
}

} // namespace

bool CompactMarkedMover(const CUnit &unit)
{
	return CompactActive() && MarkedMoveOrder(unit) != nullptr;
}

bool CompactActive()
{
	return GameSettings.GetUserGameSetting(Settings::UserGameSettingSimpCompactDestination);
}

void CompactMarkMove(COrder_Move &order, const CUnit &unit, EFlushMode flush,
					 bool humanIntent)
{
	if (humanIntent == false
		|| CompactActive() == false
		|| flush != EFlushMode::On
		|| IsNetworkGame() || NetPlayers != 0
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
	const COrder_Move *order = MarkedMoveOrder(unit);
	if (order == nullptr) {
		return;
	}
	const int slot = UnitNumber(unit);
	// A claim of a replaced order is cancelled here unless the unit
	// physically occupies its tile (that occupancy persists until departure).
	Claim *stale = nullptr;
	for (Claim &claim : g_claims) {
		if (claim.slot == slot) {
			stale = &claim;
			break;
		}
	}
	if (stale != nullptr && stale->order != order
		&& unit.tilePos != stale->tile) {
		g_claims.erase(std::remove_if(g_claims.begin(), g_claims.end(),
									  [slot](const Claim &claim) { return claim.slot == slot; }),
					   g_claims.end());
	}
	for (const int promoted : g_justPromoted) {
		if (promoted == slot) {
			return;
		}
	}
	g_justPromoted.push_back(slot);
	g_pending.push_back(PendingClaimant{slot, GameCycle});
}

bool CompactHoldPromoted(const CUnit &unit)
{
	const int slot = UnitNumber(unit);
	for (const int promoted : g_justPromoted) {
		if (promoted == slot) {
			return true;
		}
	}
	return false;
}

void CompactAfterUnitActions()
{
	g_justPromoted.clear();
	if (CompactActive() == false) {
		g_claims.clear();
		g_pending.clear();
		g_steps.clear();
		return;
	}

	ResolveExchanges();

	// Retain active claims before new ones; drop released ones.
	g_claims.erase(std::remove_if(g_claims.begin(), g_claims.end(),
								  [](const Claim &claim) { return ClaimStillHeld(claim) == false; }),
				   g_claims.end());

	// Allocate pending claimants of this cycle (they held before stepping).
	std::vector<const CUnit *> claimants;
	std::vector<PendingClaimant> retrying;
	for (const PendingClaimant &p : g_pending) {
		if (p.promotedCycle > GameCycle || UnitManager == nullptr) {
			retrying.push_back(p);
			continue;
		}
		CUnit *unit = FindUnitBySlot(p.slot);
		if (unit == nullptr || ClaimantEligible(*unit) == false) {
			continue; // order changed, died or became ineligible meanwhile
		}
		if (BoundClaimOf(*unit) != nullptr) {
			continue; // holds the valid reservation of its current order
		}
		claimants.push_back(unit);
	}

	// UnitNumber order, regardless of issuance order.
	std::sort(claimants.begin(), claimants.end(),
			  [](const CUnit *a, const CUnit *b) { return UnitNumber(*a) < UnitNumber(*b); });

	ReserveExchanges(claimants);
	for (const CUnit *unit : claimants) {
		if (BoundClaimOf(*unit)) {
			continue;
		}
		const COrder_Move *order = MarkedMoveOrder(*unit);
		if (order == nullptr) {
			continue;
		}
		const Vec2i goal = order->GetGoalPos();
		Claim *ownStale = nullptr;
		std::vector<const Claim *> onGoal;
		for (Claim &claim : g_claims) {
			if (claim.tile != goal) {
				continue;
			}
			if (claim.slot == UnitNumber(*unit)) {
				ownStale = &claim;
			} else {
				onGoal.push_back(&claim);
			}
		}
		// A claimant already standing on the goal with its own retained claim
		// keeps that cell: rebind the stale claim in place — the occupancy is
		// continuous, the incumbent keeps its lane, and no extra claim is
		// stacked onto the tile.
		if (ownStale != nullptr && unit->tilePos == goal) {
			ownStale->order = order;
			ownStale->click = goal;
			continue;
		}
		if (onGoal.empty()) {
			if (TileSettleable(*unit, goal)) {
				g_claims.push_back(Claim{UnitNumber(*unit), unit->Player->Index, goal, 0, goal, order});
				continue;
			}
		} else if (onGoal.size() == 1 && onGoal[0]->peer == -1
				   && onGoal[0]->player == unit->Player->Index
				   && onGoal[0]->click == goal
				   && TilePairSettleable(*unit, goal, onGoal[0]->slot)) {
			// Only same-owner matching compact clicks may pair; the partner
			// already resting on the reserved destination does not block the
			// join (capacity 2, opposite lanes).
			g_claims.push_back(Claim{UnitNumber(*unit), unit->Player->Index, goal, 1, goal, order});
			AssignFreeLane(g_claims.back());
			continue;
		}
		// Denied the pair (or the goal blocked): deterministic ring fallback,
		// rings 1..3 outward, y then x within a ring.
		const size_t claimsBefore = g_claims.size();
		ClaimRingFallback(*unit, goal, order);
		// When the fallback lands on the tile of the claimant's own stale
		// claim, rebind that claim instead of stacking a second one.
		if (g_claims.size() > claimsBefore) {
			Claim &fresh = g_claims.back();
			for (Claim &claim : g_claims) {
				if (&claim != &fresh && claim.slot == fresh.slot
					&& claim.tile == fresh.tile) {
					claim.order = fresh.order;
					claim.click = fresh.click;
					g_claims.pop_back();
					break;
				}
			}
		}
	}

	// Claimants left without a bound claim retry on the next pass.
	std::vector<PendingClaimant> finalPending;
	for (const PendingClaimant &p : g_pending) {
		if (p.promotedCycle > GameCycle) {
			finalPending.push_back(p);
			continue;
		}
		const CUnit *unit = FindUnitBySlot(p.slot);
		if (unit != nullptr && BoundClaimOf(*unit) == nullptr && ClaimantEligible(*unit)) {
			retrying.push_back(p); // still unassigned: retry
		}
		// bound or ineligible: dropped
	}
	g_pending = std::move(retrying);
}

std::optional<Vec2i> CompactReservedTile(const CUnit &unit)
{
	if (!CompactActive()) {
		return std::nullopt;
	}
	const Claim *claim = BoundClaimOf(unit);
	if (!claim) {
		return std::nullopt;
	}
	return claim->tile;
}

/// The tile of the unit's retained claim — bound or physically retained
/// (a resting unit's order is replaced by Still, so its claim is stale but
/// the physical occupancy persists until departure or removal).
std::optional<Vec2i> CompactHeldTileOf(const CUnit &unit)
{
	if (CompactActive() == false) {
		return std::nullopt;
	}
	// The retained claim — bound while the order is current, physically
	// retained (stale) while the unit rests on it after the Still
	// replacement. Never retargets the pathfinder: only the bound claim
	// does that (CompactReservedTile).
	const Claim *claim = ClaimOf(unit);
	if (claim == nullptr) {
		return std::nullopt;
	}
	return claim->tile;
}

bool CompactMayEnterTile(const CUnit &mover, const Vec2i &pos)
{
	const std::optional<Vec2i> reserved = CompactReservedTile(mover);
	if (!reserved || *reserved != pos) {
		return false; // the relaxation applies only on the mover's own reserved destination
	}
	if (Map.Info.IsPointOnMap(pos) == false) {
		return false;
	}
	if (TerrainEnterable(mover, pos) == false) {
		return false; // normal masks preserved
	}
	const CMapField &mf = *Map.Field(pos);
	const CUnit *partner = nullptr;
	for (const CUnit *other : mf.UnitCache) {
		if (other == &mover || other->Destroyed || other->IsAlive() == false
			|| other->Removed) {
			continue;
		}
		if (other->Type->MoveType == EMovement::Fly) {
			continue; // air units never block a land mover
		}
		// The only relaxation: one live same-owner same-click opposite-lane
		// partner on the mover's own reserved tile. Everything else blocks:
		// enemies (moving or not), sea units, idle units, holders.
		if (!IsPermittedPartner(mover, *other, pos)) {
			return false;
		}
		if (partner != nullptr && partner != other) {
			return false; // at most its permitted partner
		}
		partner = other;
	}
	return true;
}

bool CompactExchangePeers(const CUnit &unit, const CUnit &other)
{
	if (!CompactMarkedMover(unit) || unit.Player != other.Player) {
		return false;
	}
	const Claim *a = BoundClaimOf(unit);
	const Claim *b = BoundClaimOf(other);
	return a && b && a->peer == b->slot && b->peer == a->slot
		   && a->tile == a->click && b->tile == b->click
		   && a->player == unit.Player->Index && b->player == a->player
		   && !a->order->Finished && !b->order->Finished;
}

bool CompactStageExchange(const CUnit &unit, const Vec2i &next)
{
	if (!CompactMarkedMover(unit) || !Map.Info.IsPointOnMap(next)) {
		return false;
	}
	const auto &cache = Map.Field(next)->UnitCache;
	if (cache.size() != 1 || !CompactExchangePeers(unit, *cache[0]) || !ReadyForExchange(unit)) {
		return false;
	}
	g_steps.push_back({UnitNumber(unit), UnitNumber(*cache[0]), MarkedMoveOrder(unit),
					   unit.tilePos, next});
	return true;
}

bool CompactEntryAllowed(const CUnit &mover, const Vec2i &pos)
{
	if (CompactActive() == false || MarkedMoveOrder(mover) == nullptr) {
		return UnitCanBeAt(mover, pos);
	}
	// No corner cutting for a marked mover: a diagonal step additionally
	// requires both orthogonal sides to be terrain-enterable.
	if (pos.x != mover.tilePos.x && pos.y != mover.tilePos.y) {
		const Vec2i sideA{mover.tilePos.x, pos.y};
		const Vec2i sideB{pos.x, mover.tilePos.y};
		if (!TerrainEnterable(mover, sideA) || !TerrainEnterable(mover, sideB)) {
			return false;
		}
	}
	// Even a moving reciprocal peer blocks unilateral entry. Only the
	// same-click destination partner can share a tile.
	return TileSettleable(mover, pos) || CompactMayEnterTile(mover, pos);
}

bool CompactCompletionLegal(const CUnit &unit, const COrder_Move &order)
{
	const Claim *claim = ClaimOf(unit);
	if (claim == nullptr || claim->order != &order) {
		return false; // finish only on the exact own slot of this order
	}
	if (claim->tile != unit.tilePos || claim->click != order.GetGoalPos()) {
		return false; // aligned with the order's click
	}
	if (unit.Moving != 0 || unit.IX != 0 || unit.IY != 0) {
		return false; // standing still
	}
	// Lawful cache membership including self, rechecked over the FULL cache:
	// the only living land occupants at finish are the unit itself and, at
	// most, its one permitted partner (same owner, same click, opposite lane,
	// bound claim). Anything else — a walked-in third, an enemy, a holder —
	// makes the finish illegal (the order keeps waiting instead).
	const CMapField &mf = *Map.Field(unit.tilePos);
	bool selfInCache = false;
	const CUnit *partner = nullptr;
	for (const CUnit *other : mf.UnitCache) {
		if (other == &unit) {
			selfInCache = true;
			continue;
		}
		if (other->Destroyed || other->IsAlive() == false || other->Removed
			|| other->Type->MoveType == EMovement::Fly) {
			continue; // dying units and flyers never block a land mover
		}
		if (IsPermittedPartner(unit, *other, unit.tilePos) == false) {
			return false; // an unlawful occupant: no finish, keep waiting
		}
		if (partner != nullptr && partner != other) {
			return false; // at most the one permitted partner
		}
		partner = other;
	}
	return selfInCache;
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
	g_steps.clear();
	g_claims.clear();
	g_pending.clear();
	g_justPromoted.clear();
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
