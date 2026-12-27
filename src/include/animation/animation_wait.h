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
/**@name animation_wait.h - The animation Wait headerfile. */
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

#ifndef ANIMATION_WAIT_H
#define ANIMATION_WAIT_H

//@{

#include <string>
#include "animation.h"

class CAnimation_Wait : public CAnimation
{
public:
	void Action(CUnit &unit, int &move, int scale) const override;
	void Init(std::string_view s, lua_State *l) override;
	/// A-4.G: the cycles this wait lasts for the unit at scale, as Action sets them (slow, haste, at least 1). Reads only.
	int Cycles(const CUnit &unit, int scale) const;
	/// A-4.G: the wait text is a random value ('r'): it is not drawn in between, and Cycles gives 0 for it.
	bool IsRandom() const;

private:
	std::string wait;
};

//@}

#endif // ANIMATION_WAIT_H
