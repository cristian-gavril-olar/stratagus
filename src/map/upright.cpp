//      _________ __                 __
//      Stratagus - A free fantasy real time strategy game engine
/**@name upright.cpp - Trees, rocks and walls of the isometric view. */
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

#include "upright.h"

#include "iso_overlay.h"
#include "map.h"
#include "player.h"
#include "projection.h"
#include "tileset.h"
#include "video.h"
#include "viewport.h"

#include <algorithm>
#include <string>

namespace Upright
{

namespace
{
bool SeenByPlayer(const CMapField &mf)
{
	return ReplayRevealMap || GameSettings.RevealMap != MapRevealModes::cHidden
		|| mf.playerInfo.TeamVisibilityState(*ThisPlayer) != 0;
}

tile_index SeenTileOf(const CMapField &mf)
{
	return ReplayRevealMap ? mf.getGraphicTile() : mf.playerInfo.SeenTile;
}

/// Which of the four neighbours is a wall of the same side, as the player has seen it (bits: north, east, south, west).
/// A never explored neighbour does not count, or the shape would show what stands there.
int WallPiece(const Vec2i &pos, bool human)
{
	const Vec2i offsets[4] = {Vec2i(0, -1), Vec2i(1, 0), Vec2i(0, 1), Vec2i(-1, 0)};
	int piece = 0;
	for (int i = 0; i != 4; ++i) {
		const Vec2i next = pos + offsets[i];
		if (!Map.Info.IsPointOnMap(next)) {
			piece |= 1 << i;
			continue;
		}
		const CMapField &mf = *Map.Field(next);
		if (SeenByPlayer(mf) && Map.Tileset.isARaceWallTile(SeenTileOf(mf), human)) {
			piece |= 1 << i;
		}
	}
	return piece;
}

/// The wall's state from its seen tile: the tileset keeps whole, broken and destroyed tiles in that order.
const char *WallState(tile_index seen, bool human)
{
	const int index = Map.Tileset.findTileIndexByTile(seen);
	if (index < 0) {
		return "";
	}
	const int direction = Map.Tileset.getWallDirection(index, human);
	const tile_index destroyed = human ? Map.Tileset.getHumanWallTileIndex_destroyed(direction)
	                                   : Map.Tileset.getOrcWallTileIndex_destroyed(direction);
	const tile_index broken = human ? Map.Tileset.getHumanWallTileIndex_broken(direction)
	                                : Map.Tileset.getOrcWallTileIndex_broken(direction);
	if (destroyed != 0 && index >= destroyed) {
		return "-destroyed";
	}
	return broken != 0 && index >= broken ? "-damaged" : "";
}

/// A destroyed wall is ordinary ground to the engine; only the tile itself still says what stood there.
bool IsRubble(tile_index seen, bool human)
{
	const int index = Map.Tileset.findTileIndexByTile(seen);
	if (index <= 0) {
		return false;
	}
	for (int direction = 0; direction != 16; ++direction) {
		const int rubble = human ? Map.Tileset.getHumanWallTileIndex_destroyed(direction)
		                         : Map.Tileset.getOrcWallTileIndex_destroyed(direction);
		if (rubble != 0 && index >= rubble && (index >> 4) == (rubble >> 4)) {
			return true;
		}
	}
	return false;
}

/// The picture kind and picture number of a tile, or an empty kind.
std::string KindOf(const Vec2i &pos, tile_index tile, int &variant)
{
	variant = -1; // the picture is chosen by the position
	if (Map.Tileset.isAWoodTile(tile)) {
		return "forest";
	}
	if (Map.Tileset.isARockTile(tile)) {
		return "rock";
	}
	if (Map.Tileset.isAWallTile(tile)) {
		const bool human = Map.Tileset.isARaceWallTile(tile, true);
		variant = WallPiece(pos, human);
		return std::string(human ? "wall-human" : "wall-orc") + WallState(tile, human);
	}
	for (const bool human : {true, false}) {
		if (IsRubble(tile, human)) {
			variant = WallPiece(pos, human);
			return human ? "wall-human-destroyed" : "wall-orc-destroyed";
		}
	}
	return "";
}
}

std::vector<Item> Collect(const CViewport &vp)
{
	std::vector<Item> items;
	const PixelSize reach = IsoOverlay::LargestTerrain();
	if (reach.x == 0) {
		return items;
	}
	// a tall picture's tile can be below or beside the view while its top is inside it
	const PixelPos tl(vp.TopLeftPos.x - reach.x, vp.TopLeftPos.y - reach.y);
	const PixelPos br(vp.BottomRightPos.x + reach.x, vp.BottomRightPos.y + reach.y);
	int minX = 1 << 30, minY = 1 << 30, maxX = -(1 << 30), maxY = -(1 << 30);
	for (const PixelPos &c : {tl, br, PixelPos(tl.x, br.y), PixelPos(br.x, tl.y)}) {
		const Vec2i t = Map.MapPixelPosToTilePos(vp.ScreenToMapPixelPos(c));
		minX = std::min<int>(minX, t.x); minY = std::min<int>(minY, t.y);
		maxX = std::max<int>(maxX, t.x); maxY = std::max<int>(maxY, t.y);
	}
	for (int y = std::max(minY, 0); y <= std::min(maxY, Map.Info.MapHeight - 1); ++y) {
		for (int x = std::max(minX, 0); x <= std::min(maxX, Map.Info.MapWidth - 1); ++x) {
			const Vec2i tile(x, y);
			const CMapField &mf = *Map.Field(tile);
			if (!SeenByPlayer(mf)) {
				continue;
			}
			int variant = -1;
			const std::string kind = KindOf(tile, SeenTileOf(mf), variant);
			if (kind.empty()) {
				continue;
			}
			const IsoOverlay::Terrain *terrain = IsoOverlay::FindTerrain(kind, tile, variant);
			if (terrain == nullptr) {
				continue;
			}
			const PixelPos centre = vp.TilePosToScreen_Center(tile);
			const Item item{tile, terrain->Sprite, centre + terrain->Offset, terrain->Size};
			if (item.Pos.x + item.Size.x <= vp.TopLeftPos.x || item.Pos.x > vp.BottomRightPos.x
				|| item.Pos.y + item.Size.y <= vp.TopLeftPos.y || item.Pos.y > vp.BottomRightPos.y) {
				continue;
			}
			items.push_back(item);
		}
	}
	return items;
}

}
