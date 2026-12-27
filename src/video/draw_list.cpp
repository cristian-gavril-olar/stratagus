//      _________ __                 __
//      Stratagus - A free fantasy real time strategy game engine
/**@name draw_list.cpp - What the isometric view drew, for outlines and picking. */
//
//      (c) Copyright 2026 by the Stratagus project contributors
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

#include "stratagus.h"

#include "draw_list.h"

#include "player.h"
#include "projection.h"
#include "settings.h"
#include "unit.h"
#include "video.h"

#include <algorithm>

namespace DrawList
{

namespace
{
std::vector<Item> List;
std::vector<std::vector<uint8_t>> Outlines; // parallel to List after DrawOutlines; empty when an item has none
const CUnit *Current = nullptr;

Mask ShapeOf(const Item &item)
{
	Mask mask(item.Size.x, item.Size.y);
	for (int y = 0; y < item.Size.y; ++y) {
		for (int x = 0; x < item.Size.x; ++x) {
			if (item.Graphic->IsOpaque(item.Frame, item.Mirrored, x, y)) {
				mask.Set(x, y);
			}
		}
	}
	return mask;
}

bool Overlaps(const Item &a, const Item &b)
{
	return a.Pos.x < b.Pos.x + b.Size.x && b.Pos.x < a.Pos.x + a.Size.x
	    && a.Pos.y < b.Pos.y + b.Size.y && b.Pos.y < a.Pos.y + a.Size.y;
}
}

std::vector<uint8_t> OutlinePixels(const Mask &shape, const Mask &covered, int width)
{
	std::vector<uint8_t> out(shape.Bits.size(), None);
	for (int y = 0; y < shape.H; ++y) {
		for (int x = 0; x < shape.W; ++x) {
			if (!shape.At(x, y) || !covered.At(x, y)) {
				continue;
			}
			// distance to the nearest pixel outside the shape (Chebyshev), up to width
			int distance = width + 1;
			for (int r = 1; r <= width && distance > width; ++r) {
				for (int d = -r; d <= r && distance > width; ++d) {
					if (!shape.At(x + d, y - r) || !shape.At(x + d, y + r) || !shape.At(x - r, y + d) || !shape.At(x + r, y + d)) {
						distance = r;
					}
				}
			}
			if (distance <= width) {
				out[y * shape.W + x] = distance == 1 ? Edge : Team;
			}
		}
	}
	return out;
}

void Clear()
{
	List.clear();
	Outlines.clear();
}

void Add(const Item &item)
{
	List.push_back(item);
}

const std::vector<Item> &Items()
{
	return List;
}

void SetCurrentUnit(const CUnit *unit)
{
	Current = unit;
}

const CUnit *CurrentUnit()
{
	return Current;
}

bool BrightOutline = false;

void DrawOutlines()
{
	const int width = OutlineWidth(Projection::DiamondHeight(Projection::CurrentWorldScale));
	Outlines.assign(List.size(), {});
	for (size_t i = 0; i < List.size(); ++i) {
		const Item &item = List[i];
		if (!item.Outlined) {
			continue;
		}
		// the pixels of this unit that something drawn later and solid lies over
		Mask covered(item.Size.x, item.Size.y);
		bool any = false;
		for (size_t j = i + 1; j < List.size(); ++j) {
			const Item &over = List[j];
			if (!over.Occluder || over.Unit == item.Unit || !Overlaps(item, over)) {
				continue;
			}
			for (int y = 0; y < item.Size.y; ++y) {
				for (int x = 0; x < item.Size.x; ++x) {
					const int ox = item.Pos.x + x - over.Pos.x;
					const int oy = item.Pos.y + y - over.Pos.y;
					if (ox >= 0 && oy >= 0 && ox < over.Size.x && oy < over.Size.y
						&& over.Graphic->IsOpaque(over.Frame, over.Mirrored, ox, oy)) {
						covered.Set(x, y);
						any = true;
					}
				}
			}
		}
		if (!any) {
			continue;
		}
		Outlines[i] = OutlinePixels(ShapeOf(item), covered, width);
		CColor team = PlayerColorsRGB[item.PlayerColor][0];
		const CColor dark = team;
		if (BrightOutline) { // F7 comparison: the brightest shade of the team as the line, the edge as before
			for (const CColor &shade : PlayerColorsRGB[item.PlayerColor]) {
				if (shade.R + shade.G + shade.B > team.R + team.G + team.B) {
					team = shade;
				}
			}
		}
		const Uint32 teamColour = Video.MapRGB(TheScreen->format, team.R, team.G, team.B);
		const Uint32 edgeColour = Video.MapRGB(TheScreen->format, dark.R / 4, dark.G / 4, dark.B / 4);
		for (int y = 0; y < item.Size.y; ++y) {
			for (int x = 0; x < item.Size.x; ++x) {
				const uint8_t value = Outlines[i][y * item.Size.x + x];
				if (value != None) {
					Video.FillRectangleClip(value == Edge ? edgeColour : teamColour, item.Pos.x + x, item.Pos.y + y, 1, 1);
				}
			}
		}
	}
}

bool OutlinePixelOf(const CUnit &unit, PixelPos &screen)
{
	for (size_t i = 0; i < Outlines.size(); ++i) {
		if (List[i].Unit != &unit || Outlines[i].empty()) {
			continue;
		}
		std::vector<size_t> set;
		for (size_t n = 0; n < Outlines[i].size(); ++n) {
			if (Outlines[i][n] != None) {
				set.push_back(n);
			}
		}
		if (!set.empty()) {
			const size_t n = set[set.size() / 2];
			screen = PixelPos(List[i].Pos.x + static_cast<int>(n % List[i].Size.x), List[i].Pos.y + static_cast<int>(n / List[i].Size.x));
			return true;
		}
	}
	return false;
}

const CUnit *PickAt(const PixelPos &screen, bool (*skip)(const CUnit &))
{
	// an outline pixel names the hidden unit, even though the thing over it is in front
	for (size_t i = Outlines.size(); i-- > 0;) {
		const Item &item = List[i];
		const int x = screen.x - item.Pos.x;
		const int y = screen.y - item.Pos.y;
		if (!Outlines[i].empty() && x >= 0 && y >= 0 && x < item.Size.x && y < item.Size.y
			&& Outlines[i][y * item.Size.x + x] != None && !skip(*item.Unit)) {
			return item.Unit;
		}
	}
	for (size_t i = List.size(); i-- > 0;) {
		const Item &item = List[i];
		const int x = screen.x - item.Pos.x;
		const int y = screen.y - item.Pos.y;
		if (x >= 0 && y >= 0 && x < item.Size.x && y < item.Size.y && item.Unit != nullptr
			&& item.Graphic->IsOpaque(item.Frame, item.Mirrored, x, y) && !skip(*item.Unit)) {
			return item.Unit;
		}
	}
	return nullptr;
}

}
