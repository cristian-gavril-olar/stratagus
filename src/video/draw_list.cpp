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
#include <map>
#include <tuple>

namespace DrawList
{

namespace
{
std::vector<Item> List;
std::vector<std::vector<uint8_t>> Outlines; // parallel to List after DrawOutlines; empty when an item has none
const CUnit *Current = nullptr;

/// For each pixel of the shape, its distance to the nearest pixel outside (Chebyshev), up to width + 1; 0 outside.
std::vector<uint8_t> Distances(const Mask &shape, int width)
{
	std::vector<uint8_t> out(shape.Bits.size(), 0);
	for (int y = 0; y < shape.H; ++y) {
		for (int x = 0; x < shape.W; ++x) {
			if (!shape.At(x, y)) {
				continue;
			}
			int distance = width + 1;
			for (int r = 1; r <= width && distance > width; ++r) {
				for (int d = -r; d <= r && distance > width; ++d) {
					if (!shape.At(x + d, y - r) || !shape.At(x + d, y + r) || !shape.At(x - r, y + d) || !shape.At(x + r, y + d)) {
						distance = r;
					}
				}
			}
			out[y * shape.W + x] = distance;
		}
	}
	return out;
}

/// One picture frame's solid pixels, kept until a graphic is freed or resized (R17: the frame is drawn many times).
struct Shape {
	Mask Solid;
	int Width = 0;                 ///< the outline width Distance was made for
	std::vector<uint8_t> Distance; ///< empty until a unit with this picture is covered
};

std::map<std::tuple<const CGraphic *, int, bool>, Shape> &Shapes()
{
	static auto &shapes = *new std::map<std::tuple<const CGraphic *, int, bool>, Shape>; // outlives every graphic
	return shapes;
}

Shape &ShapeOf(const Item &item)
{
	Shape &shape = Shapes()[{item.Graphic, item.Frame, item.Mirrored}];
	if (shape.Solid.W != item.Size.x || shape.Solid.H != item.Size.y) {
		shape = Shape();
		shape.Solid = Mask(item.Size.x, item.Size.y);
		for (int y = 0; y < item.Size.y; ++y) {
			for (int x = 0; x < item.Size.x; ++x) {
				if (item.Graphic->IsOpaque(item.Frame, item.Mirrored, x, y)) {
					shape.Solid.Set(x, y);
				}
			}
		}
	}
	return shape;
}

bool Overlaps(const Item &a, const Item &b)
{
	return a.Pos.x < b.Pos.x + b.Size.x && b.Pos.x < a.Pos.x + a.Size.x
	    && a.Pos.y < b.Pos.y + b.Size.y && b.Pos.y < a.Pos.y + a.Size.y;
}
}

std::vector<uint8_t> OutlinePixels(const Mask &shape, const Mask &covered, int width, int edge)
{
	std::vector<uint8_t> out = Distances(shape, width);
	for (int y = 0; y < shape.H; ++y) {
		for (int x = 0; x < shape.W; ++x) {
			uint8_t &value = out[y * shape.W + x];
			value = value == 0 || value > width || !covered.At(x, y) ? None : value <= edge ? Edge : Team;
		}
	}
	return out;
}

const Mask &SolidOf(const Item &item)
{
	return ShapeOf(item).Solid;
}

void ForgetShapes()
{
	Shapes().clear();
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

bool DarkOutline = false;
bool NoOutline = false;

void DrawOutlines()
{
	const int width = OutlineWidth(Projection::DiamondHeight(Projection::CurrentWorldScale));
	Outlines.assign(List.size(), {});
	if (NoOutline) {
		return;
	}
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
			const Mask &solid = ShapeOf(over).Solid;
			const PixelPos at = over.Pos - item.Pos;
			const int endX = std::min(item.Size.x, at.x + over.Size.x), endY = std::min(item.Size.y, at.y + over.Size.y);
			for (int y = std::max(0, at.y); y < endY; ++y) {
				for (int x = std::max(0, at.x); x < endX; ++x) {
					if (solid.At(x - at.x, y - at.y)) {
						covered.Set(x, y);
						any = true;
					}
				}
			}
		}
		if (!any) {
			continue;
		}
		Shape &shape = ShapeOf(item);
		if (shape.Width != width) {
			shape.Width = width;
			shape.Distance = Distances(shape.Solid, width);
		}
		const int edge = !DarkOutline && width >= 3 ? 2 : 1;
		Outlines[i].assign(shape.Distance.size(), None);
		for (size_t n = 0; n < shape.Distance.size(); ++n) {
			const int distance = shape.Distance[n];
			if (distance != 0 && distance <= width && covered.Bits[n]) {
				Outlines[i][n] = distance <= edge ? Edge : Team;
			}
		}
		const CColor team = PlayerColorsRGB[item.PlayerColor][0];
		const Uint32 teamColour = Video.MapRGB(TheScreen->format, team.R, team.G, team.B);
		const Uint32 edgeColour = DarkOutline ? Video.MapRGB(TheScreen->format, team.R / 4, team.G / 4, team.B / 4)
		                                      : Video.MapRGB(TheScreen->format, 255, 244, 214); // D16: cream (Zamolxe)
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
