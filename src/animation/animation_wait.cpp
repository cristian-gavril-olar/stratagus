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
/**@name animation_wait.cpp - The animation Wait. */
//
//      (c) Copyright 2012 by Joris Dauphin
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

//@{

/*----------------------------------------------------------------------------
--  Includes
----------------------------------------------------------------------------*/

#include "stratagus.h"

#include "animation/animation_wait.h"

#include "unit.h"

void CAnimation_Wait::Action(CUnit &unit, int & /*move*/, int scale) const /* override */
{
	Assert(unit.Anim.CurrAnim);
	Assert((*unit.Anim.CurrAnim)[unit.Anim.Anim].get() == this);
	unit.Anim.Wait = ParseAnimInt(unit, this->wait) << scale >> 8;
	if (unit.Variable[SLOW_INDEX].Value) { // unit is slowed down
		unit.Anim.Wait <<= 1;
	}
	if (unit.Variable[HASTE_INDEX].Value && unit.Anim.Wait > 1) { // unit is accelerated
		unit.Anim.Wait >>= 1;
	}
	if (unit.Anim.Wait <= 0) {
		unit.Anim.Wait = 1;
	}
}

bool CAnimation_Wait::IsRandom() const
{
	return !wait.empty() && wait[0] == 'r';
}

int CAnimation_Wait::Cycles(const CUnit &unit, int scale) const
{
	if (IsRandom()) {
		return 0;  // never SyncRand while drawing: replays and networked games must not go out of step
	}
	int cycles = ParseAnimInt(unit, this->wait) << scale >> 8;
	if (unit.Variable[SLOW_INDEX].Value) {
		cycles <<= 1;
	}
	if (unit.Variable[HASTE_INDEX].Value && cycles > 1) {
		cycles >>= 1;
	}
	return cycles <= 0 ? 1 : cycles;
}

void CAnimation_Wait::Init(std::string_view s, lua_State *) /* override */
{
	this->wait = s;
}

//@}
