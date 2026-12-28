//      _________ __                 __
//      Stratagus - A free fantasy real time strategy game engine
/**@name projection.h - Map-to-screen projection (ALEONAS-TALES-GRAPHICS-PLAN.md, cards R1 and R1.1). */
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

#pragma once

#include <algorithm>
#include <cstddef>
#include <functional>
#include <queue>
#include <vector>

namespace Projection
{

/// World scale (D23): H is the height in pixels of a ground diamond. Classic ignores it.
enum class WorldScale {
	X1,    ///< H = 32
	X1_5,  ///< H = 48
	X2,    ///< H = 64
};

/// Diamond height H for a scale.
int DiamondHeight(WorldScale scale);

/// Parse a scale setting: "1", "1.5" or "2". Other values (and "auto" here) are refused; returns false.
bool ParseWorldScale(const char *text, WorldScale &out);

/// Scale chosen by the "auto" rule (D23) from the picture height: <1000 -> 1x, 1000..1299 -> 1.5x, >=1300 -> 2x.
WorldScale AutoWorldScale(int pictureHeight);

/// Which view is used. Classic is the default and must return exactly today's values.
enum class ViewMode {
	Classic,
	Iso,
};

/// R3: parse a view-mode name ("classic" or "iso"). Returns false for anything else; the valid names are listed by ViewModeChoices().
bool ParseViewMode(const char *text, ViewMode &out);
const char *ViewModeChoices();

/// Whole-pixel position in map space (tile x TilePixels + offset).
struct MapPixel {
	int x;
	int y;
};

/// Whole-pixel position in screen space of the map view, before camera and zoom.
struct ScreenPixel {
	int x;
	int y;
};

/// Current view for the viewport conversions. Classic by default; Iso is not selectable in the game yet (R2).
extern ViewMode CurrentViewMode;

/// R3: world-scale setting from the launch option: "auto", "1", "1.5" or "2". Other values are refused (list in ScaleChoices()).
bool ParseWorldScaleSetting(const char *text, bool &autoScale, WorldScale &out);
const char *ScaleChoices();
/// The scale in use: set by -U; resolved from the picture height when the setting is auto (D23).
extern WorldScale CurrentWorldScale;
/// True when -V was given: a saved view-mode preference then does not apply.
extern bool ViewModeFromCommandLine;

/// R7 (D6): a footprint in tiles, end-exclusive: [x0, x1) x [y0, y1).
struct Footprint {
	int x0, y0, x1, y1;
};

/// R7 (D6): footprint order for the isometric draw. Returns -1 when a is behind b (drawn first), +1 when b is behind a,
/// and 0 when neither is behind (they overlap on the map, or are separated in conflicting directions and do not overlap on screen).
int FootprintOrder(const Footprint &a, const Footprint &b);

/// R7 (D6, Iso): order items by a relation. Base order: draw level, then number. Inside each draw level band the relation
/// (rel(a, b) == -1 when a is drawn before b, +1 when after, 0 when unordered) is topologically sorted, ties by base order.
/// A cycle is broken by Opus's rule: walk from the lowest unplaced item to its lowest unplaced predecessor until an item repeats;
/// that item is on the cycle and is released.
template <typename T, typename LevelFn, typename NumberFn, typename FootFn, typename RelFn>
void SortByRelation(std::vector<T> &items, LevelFn level, NumberFn number, FootFn foot, RelFn rel)
{
	std::stable_sort(items.begin(), items.end(), [&](const T &a, const T &b) {
		if (level(a) != level(b)) {
			return level(a) < level(b);
		}
		return number(a) < number(b);
	});
	const size_t none = static_cast<size_t>(-1);
	size_t begin = 0;
	while (begin < items.size()) {
		const int lv = level(items[begin]);
		size_t end = begin;
		while (end < items.size() && level(items[end]) == lv) {
			++end;
		}
		const size_t m = end - begin;
		std::vector<std::vector<size_t>> after(m);
		std::vector<std::vector<size_t>> before(m);
		std::vector<int> pending(m, 0);
		for (size_t a = 0; a < m; ++a) {
			for (size_t b = a + 1; b < m; ++b) {
				const int order = rel(foot(items[begin + a]), foot(items[begin + b]));
				if (order == -1) {
					after[a].push_back(b);
					before[b].push_back(a);
					pending[b]++;
				} else if (order == 1) {
					after[b].push_back(a);
					before[a].push_back(b);
					pending[a]++;
				}
			}
		}
		std::priority_queue<size_t, std::vector<size_t>, std::greater<size_t>> ready;
		for (size_t i = 0; i < m; ++i) {
			if (pending[i] == 0) {
				ready.push(i);
			}
		}
		std::vector<T> ordered;
		std::vector<bool> placed(m, false);
		while (ordered.size() < m) {
			if (ready.empty()) {
				// Cycle: walk back through unplaced predecessors from the lowest unplaced item until one repeats.
				size_t cur = 0;
				while (placed[cur]) {
					++cur;
				}
				std::vector<size_t> onPath(m, none);
				size_t step = 0;
				size_t chosen = cur;
				while (true) {
					onPath[cur] = step++;
					size_t next = none;
					for (size_t p : before[cur]) {
						if (!placed[p] && (next == none || p < next)) {
							next = p;
						}
					}
					if (next == none) {
						chosen = cur;
						break;
					}
					if (onPath[next] != none) {
						chosen = next;
						break;
					}
					cur = next;
				}
				ready.push(chosen);
			}
			const size_t u = ready.top();
			ready.pop();
			if (placed[u]) {
				continue;
			}
			placed[u] = true;
			ordered.push_back(items[begin + u]);
			for (size_t v : after[u]) {
				if (!placed[v] && --pending[v] == 0) {
					ready.push(v);
				}
			}
		}
		for (size_t i = 0; i < m; ++i) {
			items[begin + i] = ordered[i];
		}
		begin = end;
	}
}

/// R7 (D7): the Iso draw band for a unit. raw: the unit's draw level in this state; typeLevel: its type's draw level;
/// dying: in its death action; flying: a living flyer. Flat objects (dying or type level <= 10) stay under the ground band (40),
/// flyers stay over it (41 or more), everything else (peasants, footmen, buildings even under construction) is the ground band.
inline int IsoBandLevel(int raw, int typeLevel, bool dying, bool flying)
{
	constexpr int groundBand = 40;
	if (dying || typeLevel <= 10) {
		return std::min(raw, groundBand - 1);
	}
	if (flying) {
		return std::max(raw, groundBand + 1);
	}
	return groundBand;
}

/// R7 (D6, Iso): order items by footprint (FootprintOrder) inside each draw level band.
template <typename T, typename LevelFn, typename NumberFn, typename FootFn>
void SortIsoByFootprint(std::vector<T> &items, LevelFn level, NumberFn number, FootFn foot)
{
	SortByRelation(items, level, number, foot, [](const Footprint &a, const Footprint &b) { return FootprintOrder(a, b); });
}

/// R8: a footprint with the screen rectangle of what is drawn there, end-exclusive.
struct Placed {
	Footprint foot;
	int left, top, right, bottom;
};

/// R8 (D6): FootprintOrder for pictures that touch on screen; 0 for those that do not, whose order cannot be seen.
/// This also keeps the sort small in a forest, where almost no pair overlaps.
inline int PlacedOrder(const Placed &a, const Placed &b)
{
	if (a.right <= b.left || b.right <= a.left || a.bottom <= b.top || b.bottom <= a.top) {
		return 0;
	}
	return FootprintOrder(a.foot, b.foot);
}

/// R8 (D11): which of count pictures a tile uses. From the position only: no random numbers, nothing saved.
inline int TileVariant(int x, int y, int count)
{
	const unsigned int h = static_cast<unsigned int>(x) * 73856093u ^ static_cast<unsigned int>(y) * 19349663u;
	return count > 1 ? static_cast<int>((h >> 4) % static_cast<unsigned int>(count)) : 0;
}

/// R9: ceiling of a / b for b > 0.
inline int CeilDiv(int a, int b)
{
	return a >= 0 ? (a + b - 1) / b : -(-a / b);
}

/// R9: the screen pixels that ScreenToMap gives to one tile (D24), row by row. H: diamond height. (mapX, mapY): the
/// tile's first map pixel relative to the camera origin. Rows and columns are relative to the view's top left. The
/// shape depends on the camera's sub-tile offset at 1.5x, so it is computed per tile and not from a fixed picture.
struct TileRows {
	int lowA, highA, lowB, highB; ///< bounds of 2*row + column + 1 and of 2*row - column + 1
	TileRows(int H, int mapX, int mapY) :
		lowA(CeilDiv(mapX * H, 16)), highA(CeilDiv((mapX + 32) * H, 16)),
		lowB(CeilDiv(mapY * H, 16)), highB(CeilDiv((mapY + 32) * H, 16)) {}
	int Top() const { return CeilDiv(lowA + lowB - 2, 4); }
	int Bottom() const { return CeilDiv(highA + highB - 2, 4); } ///< one past the last row that can hold a pixel
	int First(int row) const { return std::max(lowA - 2 * row - 1, 2 * row + 2 - highB); }
	int End(int row) const { return std::min(highA - 2 * row - 1, 2 * row + 2 - lowB); }
};

/// D4: the frame to draw in Iso for a unit whose stored frame is `frame`. Map north points up and right on screen, so
/// the picture is the next of the eight facings clockwise. Frames hold five columns (N, NE, E, SE, S) per animation step
/// and a negative number -n-1 means frame n mirrored (SW, W, NW). Units without eight directions are not turned.
inline int IsoFacingFrame(int frame, int numDirections)
{
	if (numDirections != 8) {
		return frame;
	}
	const bool mirrored = frame < 0;
	const int stored = mirrored ? -frame - 1 : frame;
	const int step = stored / 5 * 5;
	const int column = stored % 5;
	const int facing = ((mirrored ? 8 - column : column) + 1) % 8;
	return facing <= 4 ? step + facing : -(step + 8 - facing) - 1;
}

/// D4 for missiles: as IsoFacingFrame, for the types whose sheets have the five columns N, NE, E, SE, S (NumDirections
/// 8 or 9; frame -n-1 is column n mirrored). Other missiles are not turned.
inline int IsoMissileFrame(int frame, int numDirections)
{
	return numDirections / 2 + 1 == 5 ? IsoFacingFrame(frame, 8) : frame;
}

/// Map pixels per tile edge. Must equal the engine's PixelTileSize (checked by the tests).
inline constexpr int TilePixels = 32;

/// Map pixel to screen pixel. Classic: identity.
/// Iso (2:1): sx = mx - my, sy = floorDiv(mx + my, 2). A 32-pixel tile becomes a 64x32 diamond.
ScreenPixel MapToScreen(ViewMode mode, MapPixel p);

/// Screen pixel to map pixel. Exact inverse of MapToScreen on the whole-pixel lattice:
/// mx = floorDiv(2*sy + sx + 1, 2), my = floorDiv(2*sy - sx + 1, 2).
MapPixel ScreenToMap(ViewMode mode, ScreenPixel s);

/// Scaled projection (D24). Iso uses the exact formulas with floorDiv; Classic ignores the scale.
ScreenPixel MapToScreen(ViewMode mode, WorldScale scale, MapPixel p);
MapPixel ScreenToMap(ViewMode mode, WorldScale scale, ScreenPixel s);

/// R5: a screen-space movement (scroll, drag) as a map-space movement. Classic: identity. Iso: the linear part of the
/// inverse, truncated towards zero, so moving by -delta is exactly the opposite of moving by delta.
MapPixel ScreenDeltaToMap(ViewMode mode, WorldScale scale, ScreenPixel delta);

/// R5 (Iso camera limits): origin is the map pixel at the view's top-left screen corner, half is ScreenToMap of the half
/// view size, so origin + half is the map point at the screen centre. That point is kept on the map (mapSize in map
/// pixels), which lets every corner of the map reach the centre of the screen.
MapPixel ClampCameraOrigin(MapPixel origin, MapPixel half, MapPixel mapSize);

/// Tile index of a map pixel coordinate.
/// Classic: truncating division, exactly like CMap::MapPixelPosToTilePos (C++ integer '/').
/// Iso: floor division by TilePixels, so negative coordinates land in the tile below/left of 0.
int TileOfMap(ViewMode mode, int mapCoord);

/// Burning-building fire (iso only, ENG.F): the flames' foot stands on the roof of the building. LIFT is the height of
/// the roof above the footprint centre: BurningFireLiftK * tile width * half a diamond (H / 2). H already carries the
/// world scale (32, 48, 64), so there is no second factor. One value for all buildings.
inline constexpr float BurningFireLiftK = 0.9F;

/// Top-left corner of a burning-building fire sprite of size spriteW x spriteH. The horizontal middle of the sprite is
/// at footCentre.x and its bottom edge is at footCentre.y - LIFT, so big and small fire stand at the same place.
ScreenPixel BurningFireTopLeft(ScreenPixel footCentre, int tileWidth, WorldScale scale, int spriteW, int spriteH);

/// ENG.R: the same as BurningFireTopLeft with the foot given directly (the roof line of the building picture).
ScreenPixel BurningFireTopLeftAtFoot(int footX, int footY, int spriteW, int spriteH);

}
