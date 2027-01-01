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
/**@name action_move.h - The actions headerfile. */
//
//      (c) Copyright 1998-2012 by Lutz Sammer and Jimmy Salmon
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

#ifndef __ACTION_MOVE_H__
#define __ACTION_MOVE_H__

#include "actions.h"

//@{

class COrder_Move : public COrder
{
	friend std::unique_ptr<COrder> COrder::NewActionMove(const Vec2i &pos);
public:
	COrder_Move() : COrder(UnitAction::Move) {}

	std::unique_ptr<COrder> Clone() const override
	{
		// A clone never inherits the human intent or the stall bookkeeping:
		// cloned orders run the legacy code until explicitly marked again.
		auto clone = std::make_unique<COrder_Move>(*this);
		clone->SimpCompactMarked = false;
		clone->SimpStallStartCycle = 0;
		clone->SimpReplan30 = false;
		clone->SimpReplan60 = false;
		clone->SimpReported120 = false;
		return clone;
	}

	bool IsValid() const override;

	void Save(CFile &file, const CUnit &unit) const override;
	bool
	ParseSpecificData(lua_State *l, int &j, std::string_view value, const CUnit &unit) override;

	void Execute(CUnit &unit) override;
	PixelPos Show(const CViewport &vp, const PixelPos &lastScreenPos) const override;
	void UpdatePathFinderData(PathFinderInput &input) override;
	const Vec2i GetGoalPos() const override;

	/// SIM.P compact destination: this order was marked by CommandMove as an
	/// eligible explicit single-player flush-On human ground Move click
	/// (default OFF; unmarked orders run the legacy code). The mark lives on
	/// the order; slot ownership lives in the simp compact registry keyed by
	/// the owning unit slot, so a cloned order never inherits ownership.
	bool IsSimpCompactMarked() const { return SimpCompactMarked; }
	void SetSimpCompactMarked(bool marked) { SimpCompactMarked = marked; }

private:
	int Range = 0;
	Vec2i goalPos{-1, -1};
	bool SimpCompactMarked = false;
	/// Stall bookkeeping for the marked order (transient, not saved), counted
	/// by GameCycle so WAIT spans count too: replans at 30 and 60 cycles
	/// without tile progress, reports blocked at 120, never claims arrival.
	unsigned long SimpStallStartCycle = 0;
	Vec2i SimpLastTickPos{-1, -1};
	bool SimpReplan30 = false;
	bool SimpReplan60 = false;
	bool SimpReported120 = false;
};

//@}

#endif // !__ACTION_MOVE_H__
