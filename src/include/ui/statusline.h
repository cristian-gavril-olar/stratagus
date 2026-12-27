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
/**@name statusline.h - The status line header file. */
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

#ifndef __STATUS_LINE_H__
#define __STATUS_LINE_H__

//@{

#include <string>

#include "upgrade_structs.h"

class CFont;

class CStatusLine
{
public:
	CStatusLine() = default;

	void Draw();
	void DrawCosts();
	void Set(const std::string &status);
	/// A message that stays for a few seconds, whatever the pointer is over
	/// UI.S: the message stays for seconds (4 by default).
	void Announce(const std::string &message, unsigned seconds = 4);
	/// The announced message while it lasts, else nothing
	const std::string &Announcement();
	void SetCosts(int mana, int food, const int *costs);
	const std::string &Get() const { return this->StatusLine; }
	void Clear();
	void ClearCosts();

public:
	int Width = 0;
	int TextX = 0;
	int TextY = 0;
	CFont *Font = nullptr;
	int Costs[ManaResCost + 1]{};

private:
	std::string StatusLine;
	std::string Message;
	unsigned long MessageStart = 0;
	unsigned MessageSeconds = 4;
};

//@}

#endif // __STATUS_LINE_H__
