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

namespace Upright
{

namespace
{
const char *KindOf(tile_index tile)
{
	if (Map.Tileset.isAWoodTile(tile)) {
		return "forest";
	}
	if (Map.Tileset.isARockTile(tile)) {
		return "rock";
	}
	return nullptr;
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
			if (!ReplayRevealMap && mf.playerInfo.TeamVisibilityState(*ThisPlayer) == 0) {
				continue;
			}
			const char *kind = KindOf(ReplayRevealMap ? mf.getGraphicTile() : mf.playerInfo.SeenTile);
			if (kind == nullptr) {
				continue;
			}
			const IsoOverlay::Terrain *terrain = IsoOverlay::FindTerrain(kind, tile);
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
