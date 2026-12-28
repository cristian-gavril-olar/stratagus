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
/**@name map_draw.cpp - The map drawing. */
//
//      (c) Copyright 1999-2005 by Lutz Sammer and Jimmy Salmon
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

#include "stratagus.h"

#include "viewport.h"

#include "font.h"
#include "fow.h"
#include "draw_list.h"
#include "iso_ground.h"
#include "map.h"
#include "projection.h"
#include "missile.h"
#include "particle.h"
#include "pathfinder.h"
#include "player.h"
#include "tileset.h"
#include "unit.h"
#include "upright.h"
#include "unittype.h"
#include "ui.h"
#include "video.h"
#include "editor.h"

#include <cstdlib>
#include <unordered_map>
#include <unordered_set>

bool CViewport::ShowGrid = false;
bool CViewport::ShowAStarPassability = false;

CViewport::~CViewport()
{
	this->Clean();
}

bool CViewport::Contains(const PixelPos &screenPos) const
{
	return this->GetTopLeftPos().x <= screenPos.x && screenPos.x <= this->GetBottomRightPos().x
		   && this->GetTopLeftPos().y <= screenPos.y && screenPos.y <= this->GetBottomRightPos().y;
}


void CViewport::Restrict(int &screenPosX, int &screenPosY) const
{
	clamp(&screenPosX, this->GetTopLeftPos().x, this->GetBottomRightPos().x - 1);
	clamp(&screenPosY, this->GetTopLeftPos().y, this->GetBottomRightPos().y - 1);
}

PixelSize CViewport::GetPixelSize() const
{
	return this->BottomRightPos - this->TopLeftPos;
}

void CViewport::SetClipping() const
{
	::SetClipping(this->TopLeftPos.x, this->TopLeftPos.y, this->BottomRightPos.x, this->BottomRightPos.y);
}

/**
**  Check if any part of an area is visible in a viewport.
**
**  @param boxmin  map tile position of area in map to be checked.
**  @param boxmax  map tile position of area in map to be checked.
**
**  @return    True if any part of area is visible, false otherwise
*/
bool CViewport::AnyMapAreaVisibleInViewport(const Vec2i &boxmin, const Vec2i &boxmax) const
{
	Assert(boxmin.x <= boxmax.x && boxmin.y <= boxmax.y);

	Vec2i viewMin;
	Vec2i viewMax;
	this->GetTileBounds(viewMin, viewMax);
	if (boxmax.x < viewMin.x || boxmax.y < viewMin.y || boxmin.x > viewMax.x || boxmin.y > viewMax.y) {
		return false;
	}
	return true;
}

/// The range of tiles the view can touch (inclusive). Iso: the box around the four unprojected screen corners.
void CViewport::GetTileBounds(Vec2i &tileMin, Vec2i &tileMax) const
{
	if (Projection::CurrentViewMode != Projection::ViewMode::Iso) {
		tileMin = this->MapPos;
		tileMax = this->MapPos + Vec2i(this->MapWidth - 1, this->MapHeight - 1);
		return;
	}
	const PixelPos corners[4] = {this->TopLeftPos, PixelPos(this->BottomRightPos.x, this->TopLeftPos.y),
	                             PixelPos(this->TopLeftPos.x, this->BottomRightPos.y), this->BottomRightPos};
	int minX = 1 << 30, minY = 1 << 30, maxX = -(1 << 30), maxY = -(1 << 30);
	for (const PixelPos &c : corners) {
		const PixelPos m = this->ScreenToMapPixelPos(c);
		const int tx = Projection::TileOfMap(Projection::ViewMode::Iso, m.x);
		const int ty = Projection::TileOfMap(Projection::ViewMode::Iso, m.y);
		minX = std::min(minX, tx);
		minY = std::min(minY, ty);
		maxX = std::max(maxX, tx);
		maxY = std::max(maxY, ty);
	}
	tileMin = Vec2i(minX, minY);
	tileMax = Vec2i(maxX, maxY);
}

bool CViewport::IsAreaVisibleInViewport(const PixelPos &areaScreenPos, 
										const PixelSize &areaSize) const
{
	if (areaScreenPos.x >= this->GetBottomRightPos().x
		|| areaScreenPos.y >= this->GetBottomRightPos().y
		|| areaScreenPos.x + areaSize.x < this->GetTopLeftPos().x
		|| areaScreenPos.y + areaSize.y < this->GetTopLeftPos().y) {
		return false;
	}
	return true;
}

bool CViewport::IsInsideMapArea(const PixelPos &screenPixelPos) const
{
	const Vec2i tilePos = ScreenToTilePos(screenPixelPos);

	return Map.Info.IsPointOnMap(tilePos);
}

// Convert viewport coordinates into map pixel coordinates
PixelPos CViewport::ScreenToMapPixelPos(const PixelPos &screenPixelPos) const
{
	if (Projection::CurrentViewMode == Projection::ViewMode::Iso) {
		// R5 fix: in Iso the sub-tile Offset is map space. The true map origin is MapPos*32 + Offset, and it is projected
		// with the rest of the view; it must not be added in screen space.
		const PixelPos origin = Map.TilePosToMapPixelPos_TopLeft(this->MapPos) + this->Offset;
		const PixelDiff rel = screenPixelPos - this->TopLeftPos;
		const Projection::MapPixel local = Projection::ScreenToMap(Projection::ViewMode::Iso, Projection::CurrentWorldScale,
		                                                           Projection::ScreenPixel{rel.x, rel.y});
		return origin + PixelPos(local.x, local.y);
	}
	// R2: the camera-corrected view position goes through the projection's inverse. Classic is the identity, so the
	// result is unchanged; Iso will use the same call with the Iso view mode.
	const PixelDiff relPos = screenPixelPos - this->TopLeftPos + this->Offset;
	const Projection::MapPixel local = Projection::ScreenToMap(Projection::CurrentViewMode, Projection::CurrentWorldScale,
	                                                           Projection::ScreenPixel{relPos.x, relPos.y});
	const PixelPos mapPixelPos = PixelPos(local.x, local.y) + Map.TilePosToMapPixelPos_TopLeft(this->MapPos);

	return mapPixelPos;
}

// Convert map pixel coordinates into viewport coordinates
PixelPos CViewport::MapToScreenPixelPos(const PixelPos &mapPixelPos) const
{
	if (Projection::CurrentViewMode == Projection::ViewMode::Iso) {
		// R5 fix: project the position relative to the true map origin (MapPos*32 + Offset); Offset is never added in screen space.
		const PixelPos origin = Map.TilePosToMapPixelPos_TopLeft(this->MapPos) + this->Offset;
		const PixelDiff rel = mapPixelPos - origin;
		const Projection::ScreenPixel p = Projection::MapToScreen(Projection::ViewMode::Iso, Projection::CurrentWorldScale,
		                                                          Projection::MapPixel{rel.x, rel.y});
		return this->TopLeftPos + PixelDiff(p.x, p.y);
	}
	const PixelDiff relPos = mapPixelPos - Map.TilePosToMapPixelPos_TopLeft(this->MapPos);

	return this->TopLeftPos + relPos - this->Offset;
}

/// convert screen coordinate into tilepos
Vec2i CViewport::ScreenToTilePos(const PixelPos &screenPixelPos) const
{
	const PixelPos mapPixelPos = ScreenToMapPixelPos(screenPixelPos);
	const Vec2i tilePos = Map.MapPixelPosToTilePos(mapPixelPos);

	return tilePos;
}

/// convert tilepos coordinates into screen (take the top left of the tile)
PixelPos CViewport::TilePosToScreen_TopLeft(const Vec2i &tilePos) const
{
	const PixelPos mapPos = Map.TilePosToMapPixelPos_TopLeft(tilePos);

	return MapToScreenPixelPos(mapPos);
}

/// convert tilepos coordinates into screen (take the center of the tile)
PixelPos CViewport::TilePosToScreen_Center(const Vec2i &tilePos) const
{
	// R2: convert the tile's map-space centre, never the corner plus a screen-space half tile. Classic is unchanged:
	// MapToScreenPixelPos is an offset, so this equals the old corner + half tile exactly.
	return MapToScreenPixelPos(Map.TilePosToMapPixelPos_Center(tilePos));
}

/**
**  Change viewpoint of map viewport v to tilePos.
**
**  @param tilePos  map tile position.
**  @param offset   offset in tile.
*/
void CViewport::Set(const PixelPos &mapPos)
{
	int x = mapPos.x;
	int y = mapPos.y;

	const PixelSize pixelSize = this->GetPixelSize();
	if (Projection::CurrentViewMode == Projection::ViewMode::Iso) {
		// R5: mapPos is the map point at the top-left screen corner, usually off the map. Limit the point at the centre.
		const Projection::MapPixel half = Projection::ScreenToMap(Projection::ViewMode::Iso, Projection::CurrentWorldScale,
		                                                          Projection::ScreenPixel{pixelSize.x / 2, pixelSize.y / 2});
		const Projection::MapPixel origin = Projection::ClampCameraOrigin(
			Projection::MapPixel{x, y}, half,
			Projection::MapPixel{Map.Info.MapWidth * PixelTileSize.x, Map.Info.MapHeight * PixelTileSize.y});
		x = origin.x;
		y = origin.y;
	} else {
		x = std::max(x, -UI.MapArea.ScrollPaddingLeft);
		y = std::max(y, -UI.MapArea.ScrollPaddingTop);

		x = std::min(x, Map.Info.MapWidth * PixelTileSize.x - (pixelSize.x) - 1 + UI.MapArea.ScrollPaddingRight);
		y = std::min(y, Map.Info.MapHeight * PixelTileSize.y - (pixelSize.y) - 1 + UI.MapArea.ScrollPaddingBottom);
	}

	this->MapPos.x = x / PixelTileSize.x;
	if (x < 0 && x % PixelTileSize.x) {
		this->MapPos.x--;
	}
	this->MapPos.y = y / PixelTileSize.y;
	if (y < 0 && y % PixelTileSize.y) {
		this->MapPos.y--;
	}
	this->Offset.x = x % PixelTileSize.x;
	if (this->Offset.x < 0) {
		this->Offset.x += PixelTileSize.x;
	}
	this->Offset.y = y % PixelTileSize.y;
	if (this->Offset.y < 0) {
		this->Offset.y += PixelTileSize.y;
	}
	this->MapWidth = (pixelSize.x + this->Offset.x - 1) / PixelTileSize.x + 1;
	this->MapHeight = (pixelSize.y + this->Offset.y - 1) / PixelTileSize.y + 1;
}

/**
**  Change viewpoint of map viewport v to tilePos.
**
**  @param tilePos  map tile position.
**  @param offset   offset in tile.
*/
void CViewport::Set(const Vec2i &tilePos, const PixelDiff &offset)
{
	const PixelPos mapPixelPos = Map.TilePosToMapPixelPos_TopLeft(tilePos) + offset;

	this->Set(mapPixelPos);
}

void CViewport::ScrollByScreen(const PixelDiff &screenStep)
{
	const Projection::MapPixel step = Projection::ScreenDeltaToMap(Projection::CurrentViewMode, Projection::CurrentWorldScale,
	                                                               Projection::ScreenPixel{screenStep.x, screenStep.y});
	this->Set(this->MapPos, this->Offset + PixelDiff(step.x, step.y));
}

/**
**  Center map viewport v on map tile (pos).
**
**  @param mapPixelPos     map pixel position.
*/
void CViewport::Center(const PixelPos &mapPixelPos)
{
	if (Projection::CurrentViewMode == Projection::ViewMode::Iso) {
		// R12 (Iso): the target's projected centre lands on the screen centre. The inverse projection is linear, so the
		// map top-left is the target minus the inverse of the half-screen vector.
		const PixelSize half = this->GetPixelSize() / 2;
		const Projection::MapPixel d = Projection::ScreenToMap(Projection::ViewMode::Iso, Projection::CurrentWorldScale,
		                                                       Projection::ScreenPixel{half.x, half.y});
		this->Set(PixelPos(mapPixelPos.x - d.x, mapPixelPos.y - d.y));
		return;
	}
	this->Set(mapPixelPos - this->GetPixelSize() / 2);
}

/**
**  Draw the map backgrounds.
**
** StephanR: variables explained below for screen:<PRE>
** *---------------------------------------*
** |                                       |
** |        *-----------------------*      |<-TheUi.MapY,dy (in pixels)
** |        |   |   |   |   |   |   |      |        |
** |        |   |   |   |   |   |   |      |        |
** |        |---+---+---+---+---+---|      |        |
** |        |   |   |   |   |   |   |      |        |MapHeight (in tiles)
** |        |   |   |   |   |   |   |      |        |
** |        |---+---+---+---+---+---|      |        |
** |        |   |   |   |   |   |   |      |        |
** |        |   |   |   |   |   |   |      |        |
** |        *-----------------------*      |<-ey,UI.MapEndY (in pixels)
** |                                       |
** |                                       |
** *---------------------------------------*
**          ^                       ^
**        dx|-----------------------|ex,UI.MapEndX (in pixels)
**            UI.MapX MapWidth (in tiles)
** (in pixels)
** </PRE>
*/
/// Draw the map grid for debug purposes
void CViewport::DrawMapGridInViewport() const
{
	int x0 = this->TopLeftPos.x - this->Offset.x;
	int y0 = this->TopLeftPos.y - this->Offset.y;

	for (int x = ((x0 % PixelTileSize.x != 0) ? x0 + PixelTileSize.x : x0) ; x <= this->BottomRightPos.x ; x += PixelTileSize.x) {
		Video.DrawLineClip(ColorDarkGray, {x, this->TopLeftPos.y - this->Offset.y}, {x, this->BottomRightPos.y});
	}
	for(int y = ((y0 % PixelTileSize.y != 0) ? y0 + PixelTileSize.y : y0) ; y <= this->BottomRightPos.y ; y += PixelTileSize.y) {
		Video.DrawLineClip(ColorDarkGray, {this->TopLeftPos.x - this->Offset.x, y}, {this->BottomRightPos.x, y});
	}
}

void CViewport::FillTileDiamond(const Vec2i &tile, Uint32 colour, int alpha) const
{
	const PixelPos origin = Map.TilePosToMapPixelPos_TopLeft(this->MapPos) + this->Offset;
	const PixelPos first = Map.TilePosToMapPixelPos_TopLeft(tile);
	const Projection::TileRows rows(Projection::DiamondHeight(Projection::CurrentWorldScale), first.x - origin.x, first.y - origin.y);
	for (int row = rows.Top(); row < rows.Bottom(); ++row) {
		const int from = rows.First(row);
		const int width = rows.End(row) - from;
		if (width <= 0) {
			continue;
		}
		if (alpha >= 255) {
			Video.FillRectangleClip(colour, this->TopLeftPos.x + from, this->TopLeftPos.y + row, width, 1);
		} else {
			Video.FillTransRectangleClip(colour, this->TopLeftPos.x + from, this->TopLeftPos.y + row, width, 1, alpha);
		}
	}
}

void CViewport::DrawMapBackgroundIsoProcedural() const
{
	const PixelPos corners[2] = {this->TopLeftPos, this->BottomRightPos};
	int minX = 1 << 30, minY = 1 << 30, maxX = -(1 << 30), maxY = -(1 << 30);
	for (const PixelPos &c : {corners[0], corners[1], PixelPos(corners[0].x, corners[1].y), PixelPos(corners[1].x, corners[0].y)}) {
		const Vec2i t = Map.MapPixelPosToTilePos(this->ScreenToMapPixelPos(c));
		const int tx = t.x, ty = t.y;
		minX = std::min(minX, tx); minY = std::min(minY, ty);
		maxX = std::max(maxX, tx); maxY = std::max(maxY, ty);
	}
	// R4: what the player last saw on each tile; a tile never explored stays black
	for (int ty = std::max(minY - 3, 0); ty <= std::min(maxY + 3, Map.Info.MapHeight - 1); ++ty) {
		for (int tx = std::max(minX - 3, 0); tx <= std::min(maxX + 3, Map.Info.MapWidth - 1); ++tx) {
			const CMapField &mf = *Map.Field(tx, ty);
			// a map revealed by the game's settings shows its never-explored tiles, as in Classic
			if (!ReplayRevealMap && GameSettings.RevealMap == MapRevealModes::cHidden
				&& mf.playerInfo.TeamVisibilityState(*ThisPlayer) == 0) {
				continue;
			}
			IsoGround::Draw(*this, Vec2i(tx, ty), ReplayRevealMap ? mf.getGraphicTile() : mf.playerInfo.SeenTile);
		}
	}
}

template<bool graphicalTileIsLogicalTile>
void CViewport::DrawMapBackgroundInViewport(const fieldHighlightChecker highlightChecker /* = nullptr */) const
{
	if (Projection::CurrentViewMode == Projection::ViewMode::Iso) {
		this->DrawMapBackgroundIsoProcedural();
		return;
	}
	int ex = this->BottomRightPos.x;
	int ey = this->BottomRightPos.y;
	int sy = this->MapPos.y;
	int dy = this->TopLeftPos.y - this->Offset.y;
	const int mapW = Map.Info.MapWidth;
	const int mapH = Map.Info.MapHeight;
	/// uninitialized when graphicalTileIsLogicalTile
	int logicalMapW;
	if constexpr(!graphicalTileIsLogicalTile) {
		logicalMapW = mapW << Map.Tileset.getLogicalToGraphicalTileSizeShift();
	}
	const int map_max = mapW * mapH;
	PixelSize graphicTileSize = Map.Tileset.getPixelTileSize();
	/// uninitialized when graphicalTileIsLogicalTile
	int graphicTileOffset;
	bool canShortcut;
	if constexpr(!graphicalTileIsLogicalTile) {
		graphicTileOffset = Map.Tileset.getLogicalToGraphicalTileSizeMultiplier();
		canShortcut = false;
	} else {
		graphicTileOffset = 1;
		canShortcut = (GameSettings.RevealMap == MapRevealModes::cHidden || FogOfWar->GetType() == FogOfWarTypes::cTiledLegacy)
					  && FogOfWar->GetType() != FogOfWarTypes::cEnhanced
					  && !ReplayRevealMap;
	}

	while (sy < 0) {
		if constexpr(graphicalTileIsLogicalTile) {
			++sy;
		} else {
			sy += graphicTileOffset;
		}
		dy += graphicTileSize.y;
	}
	if constexpr(!graphicalTileIsLogicalTile) {
		auto dv = std::div(sy * PixelTileSize.y, graphicTileSize.y);
		sy = dv.quot * graphicTileOffset;
		dy -= dv.rem;
	}
	sy *= mapW;

	while (dy <= ey && sy < map_max) {
		int sx = this->MapPos.x + sy;
		int dx = this->TopLeftPos.x - this->Offset.x;
		if constexpr(!graphicalTileIsLogicalTile) {
			auto dv = std::div(sx * PixelTileSize.x, graphicTileSize.x);
			sx = dv.quot * graphicTileOffset;
			dx -= dv.rem;
		}
		while (dx <= ex && (sx - sy < mapW)) {
			if (sx - sy < 0 || (canShortcut && !FogOfWar->GetVisibilityForTile(Vec2i(sx % mapW, sx / mapH)))) {
				if constexpr(graphicalTileIsLogicalTile) {
					++sx;
				} else {
					sx += graphicTileOffset;
				}
				dx += graphicTileSize.x;
				continue;
			}
			const CMapField &mf = Map.Fields[sx];
			unsigned short int tile;
			if (ReplayRevealMap) {
				tile = mf.getGraphicTile();
			} else {
				tile = mf.playerInfo.SeenTile;
			}
			Map.TileGraphic->DrawFrameClip(tile, dx, dy);
#ifdef DEBUG
			// AStar passability overlay
			if (CViewport::isPassabilityHighlighted() && Editor.Running == EditorNotRunning) {
				for (int i = 0; i < graphicTileOffset; i++) {
					for (int j = 0; j < graphicTileOffset; j++) {
						if (Map.Fields[sx + j + (mapW * i)].isFlag(MapFieldUnpassable)) {
							Video.FillTransRectangleClip(ColorRed, dx + j * PixelTileSize.x, dy + i * PixelTileSize.y, PixelTileSize.x, PixelTileSize.y, 32);
						} else {
							Video.FillTransRectangleClip(ColorGreen, dx + j * PixelTileSize.x, dy + i * PixelTileSize.y, PixelTileSize.x, PixelTileSize.y, 32);
						}

						if (Map.Fields[sx + j + (mapW * i)].isFlag(MapFieldLandUnit | MapFieldBuilding | MapFieldSeaUnit)) {
							Video.FillTransRectangleClip(ColorOrange, dx + j * PixelTileSize.x, dy + i * PixelTileSize.y, PixelTileSize.x, PixelTileSize.y, 32);
						}
					}
				}
			}
			DrawLastAStar(*this);
#endif
			/// Highlight layer if needed (editor stuff)
			if (highlightChecker && highlightChecker(mf)) {
				Video.FillTransRectangleClip(ColorRed, dx, dy, PixelTileSize.x, PixelTileSize.y, 64);
			}
			if constexpr(graphicalTileIsLogicalTile) {
				++sx;
			} else {
				sx += graphicTileOffset;
			}
			dx += graphicTileSize.x;
		}
		if constexpr(graphicalTileIsLogicalTile) {
			sy += mapW;
		} else {
			sy += logicalMapW;
		}
		dy += graphicTileSize.y;
	}
	if (CViewport::isGridEnabled()) {
		DrawMapGridInViewport();
	}
}

/**
**  Show unit's name under cursor or print the message if territory is invisible.
**
**  @param pos  Mouse position.
**  @param unit  Unit to show name.
**  @param hidden  If true, write "Unrevealed terrain"
**
*/
static void ShowUnitName(const CViewport &vp, PixelPos pos, CUnit *unit, bool hidden = false)
{
	CFont &font = GetSmallFont();
	int width;
	int height = font.Height() + 6;
	CLabel label(font, "white", "red");
	int x;
	int y = std::min<int>(GameCursor->G->Height + pos.y + 10, vp.BottomRightPos.y - 1 - height);
	const CPlayer *tplayer = ThisPlayer;

	if (unit && unit->IsAliveOnMap()) {
		int backgroundColor;
		if (unit->Player->Index == (*tplayer).Index) {
			backgroundColor = Video.MapRGB(TheScreen->format, 0, 0, 252);
		} else if (unit->Player->IsAllied(*tplayer)) {
			backgroundColor = Video.MapRGB(TheScreen->format, 0, 176, 0);
		} else if (unit->Player->IsEnemy(*tplayer)) {
			backgroundColor = Video.MapRGB(TheScreen->format, 252, 0, 0);
		} else {
			backgroundColor = Video.MapRGB(TheScreen->format, 176, 176, 176);
		}
		width = font.getWidth(unit->Type->Name) + 10;
		x = std::min<int>(GameCursor->G->Width + pos.x, vp.BottomRightPos.x - 1 - width);
		Video.FillTransRectangle(backgroundColor, x, y, width, height, 128);
		Video.DrawRectangle(ColorWhite, x, y, width, height);
		label.DrawCentered(x + width / 2, y + 3, unit->Type->Name);
	} else if (hidden) {
		const std::string str("Unrevealed terrain");
		width = font.getWidth(str) + 10;
		x = std::min<int>(GameCursor->G->Width + pos.x, vp.BottomRightPos.x - 1 - width);
		Video.FillTransRectangle(ColorBlue, x, y, width, height, 128);
		Video.DrawRectangle(ColorWhite, x, y, width, height);
		label.DrawCentered(x + width / 2, y + 3, str);
	}
}

/// One thing drawn in the ground-up pass: a unit, or (isometric only) an upright.
struct WorldItem {
	const CUnit *Unit = nullptr;
	Upright::Item Tree;
	int Level = 0;
	long long Number = 0;
	Projection::Placed Placed{};
};

/// The units in their draw order; in the isometric view the uprights are sorted in among them (R8).
static std::vector<WorldItem> WorldItems(const CViewport &vp, const std::vector<CUnit *> &units)
{
	std::vector<WorldItem> items;
	items.reserve(units.size());
	for (const CUnit *unit : units) {
		WorldItem item;
		item.Unit = unit;
		item.Level = UnitDrawLevelForView(*unit);
		items.push_back(item);
	}
	if (Projection::CurrentViewMode != Projection::ViewMode::Iso) {
		return items;
	}
	const std::vector<Upright::Item> uprights = Upright::Collect(vp);
	if (uprights.empty()) {
		return items;
	}
	const int H = Projection::DiamondHeight(Projection::CurrentWorldScale);
	long long rank = 0;
	for (WorldItem &item : items) {
		const CUnit &unit = *item.Unit;
		// where the unit is drawn, in map pixels (R7): live, or as remembered in fog
		item.Placed.foot = IsoFootprint(unit);
		const Projection::Footprint &foot = item.Placed.foot;
		// a generous box around the unit's picture: an extra relation costs little, a missing one is visible
		const PixelPos c = vp.MapToScreenPixelPos(PixelPos((foot.x0 + foot.x1) / 2, (foot.y0 + foot.y1) / 2));
		const int reach = std::max({unit.Type->Width, unit.Type->Height, unit.Type->TileWidth * 64}) * H / 32;
		item.Placed.left = c.x - reach;
		item.Placed.right = c.x + reach;
		item.Placed.top = c.y - reach;
		item.Placed.bottom = c.y + reach;
		item.Number = rank++;
	}
	for (const Upright::Item &upright : uprights) {
		WorldItem item;
		item.Tree = upright;
		item.Level = Projection::IsoBandLevel(40, 40, false, false);
		const Vec2i &p = upright.Tile;
		const int tile = Projection::TilePixels;
		item.Placed = {{p.x * tile, p.y * tile, (p.x + 1) * tile, (p.y + 1) * tile}, upright.Pos.x, upright.Pos.y,
		               upright.Pos.x + upright.Size.x, upright.Pos.y + upright.Size.y};
		// ahead of the units in the base order, so that on a tie the unit is drawn over the upright
		item.Number = (static_cast<long long>(p.x + p.y) << 16) + p.x - (1LL << 40);
		items.push_back(item);
	}
	Projection::SortByRelation(items,
	                           [](const WorldItem &i) { return i.Level; },
	                           [](const WorldItem &i) { return i.Number; },
	                           [](const WorldItem &i) { return i.Placed; },
	                           [](const Projection::Placed &a, const Projection::Placed &b) { return Projection::PlacedOrder(a, b); });
	return items;
}

/// A click on a crown means that tree, not the ground behind it.
bool PickResourceUpright(const CViewport &vp, const PixelPos &screen, Vec2i &tile)
{
	if (Projection::CurrentViewMode != Projection::ViewMode::Iso) {
		return false;
	}
	int best = -1;
	for (const Upright::Item &upright : Upright::Collect(vp)) {
		const PixelPos local = screen - upright.Pos;
		if (local.x < 0 || local.y < 0 || local.x >= upright.Size.x || local.y >= upright.Size.y) {
			continue;
		}
		const CMapField &field = *Map.Field(upright.Tile);
		bool resource = false;
		for (int res = 1; res < MaxCosts; ++res) {
			resource = resource || (field.playerInfo.IsExplored(*ThisPlayer) && field.IsTerrainResourceOnMap(res));
		}
		const int front = (upright.Tile.x + upright.Tile.y) * 4096 + upright.Tile.x;
		if (!resource || front <= best) {
			continue;
		}
		DrawList::Item shape;
		shape.Graphic = upright.Graphic;
		shape.Pos = upright.Pos;
		shape.Size = upright.Size;
		if (DrawList::SolidOf(shape).At(local.x, local.y)) {
			best = front;
			tile = upright.Tile;
		}
	}
	return best >= 0;
}

static void DrawWorldItem(const CViewport &vp, const WorldItem &item)
{
	if (item.Unit != nullptr) {
		item.Unit->Draw(vp);
		return;
	}
	const Upright::Item &upright = item.Tree;
	const auto paint = [graphic = upright.Graphic, pos = upright.Pos]() { graphic->DrawFrameClip(0, pos.x, pos.y); };
	paint();
	// O3: an upright hides units behind it; it is never a picked or outlined thing
	DrawList::Item drawn;
	drawn.Graphic = upright.Graphic;
	drawn.Pos = upright.Pos;
	drawn.Size = upright.Size;
	drawn.Occluder = true;
	drawn.Tile = upright.Tile;
	drawn.Redraw = paint;
	DrawList::Add(drawn);
}

bool EdgePass = true; ///< R9.1; a test hook switches it off to compare

/// R9.1: may this picture be repeated over never-explored ground? dim: none of its own tiles is visible now.
// R17: time spent in the two isometric passes, for IsoPassTimeForTest
Uint64 IsoEdgePassTicks = 0;
Uint64 IsoOutlinePassTicks = 0;
Uint64 IsoPassFrames = 0;

static bool MayStandOverUnexplored(const DrawList::Item &item, bool &dim)
{
	auto vision = [](const Vec2i &tile) {
		return Map.Info.IsPointOnMap(tile) ? FogOfWar->GetVisibilityForTile(tile) : 0;
	};
	const int known = CFogOfWar::VisionType::cExplored | CFogOfWar::VisionType::cVisible;
	dim = false;
	if (item.Unit == nullptr) {
		dim = !(vision(item.Tile) & CFogOfWar::VisionType::cVisible);
		return (vision(item.Tile) & known) != 0;
	}
	const CUnit &unit = *item.Unit;
	if (!unit.Type->Building) {
		return (unit.Player == ThisPlayer || ThisPlayer->IsTeamed(unit) || unit.IsVisibleOnMap(*ThisPlayer))
		       && !HiddenByIsoFog(unit);
	}
	const bool live = unit.IsVisible(*ThisPlayer);
	// a building is allowed only if this player sees it now or has really seen it
	if (!live && (unit.Seen.Type == nullptr || !(unit.Seen.ByPlayer & (1 << ThisPlayer->Index)))) {
		return false;
	}
	const CUnitType &type = live ? *unit.Type : *unit.Seen.Type;
	const Vec2i at = live ? unit.tilePos : unit.Seen.tilePos;
	bool explored = false;
	dim = true;
	for (int y = at.y; y < at.y + type.TileHeight; ++y) {
		for (int x = at.x; x < at.x + type.TileWidth; ++x) {
			explored = explored || (vision(Vec2i(x, y)) & known) != 0;
			dim = dim && !(vision(Vec2i(x, y)) & CFogOfWar::VisionType::cVisible);
		}
	}
	return explored;
}

/**
**  R9.1: after the fog, repeat the allowed standing pictures, in the same order, on the pixels of never-explored tiles
**  only. No shadows, missiles, particles or ground: those stay black.
*/
void CViewport::DrawStandingOverUnexplored() const
{
	if (ReplayRevealMap) {
		return;
	}
	// which pixels of the viewport belong to never-explored tiles of the map (R17: worked out once per frame)
	const PixelPos view = this->GetTopLeftPos();
	const int viewW = std::min(this->BottomRightPos.x + 1, TheScreen->w) - view.x;
	const int viewH = std::min(this->BottomRightPos.y + 1, TheScreen->h) - view.y;
	if (viewW <= 0 || viewH <= 0) {
		return;
	}
	static std::vector<uint8_t> unexplored;
	static std::vector<uint8_t> fogged;   // R9.2: explored, not visible now (the fog)
	static std::vector<uint8_t> painted;  // R9.2: fogged pixels that a bright (not dim) standing thing has repainted this frame
	unexplored.assign(static_cast<size_t>(viewW) * viewH, 0);
	fogged.assign(static_cast<size_t>(viewW) * viewH, 0);
	painted.assign(static_cast<size_t>(viewW) * viewH, 0);
	const int H = Projection::DiamondHeight(Projection::CurrentWorldScale);
	const PixelPos origin = Map.TilePosToMapPixelPos_TopLeft(this->MapPos) + this->Offset;
	int minX = 1 << 30, minY = 1 << 30, maxX = -(1 << 30), maxY = -(1 << 30);
	for (const PixelPos &c : {this->TopLeftPos, this->BottomRightPos, PixelPos(this->TopLeftPos.x, this->BottomRightPos.y),
	                          PixelPos(this->BottomRightPos.x, this->TopLeftPos.y)}) {
		const Vec2i t = Map.MapPixelPosToTilePos(this->ScreenToMapPixelPos(c));
		minX = std::min<int>(minX, t.x); minY = std::min<int>(minY, t.y);
		maxX = std::max<int>(maxX, t.x); maxY = std::max<int>(maxY, t.y);
	}
	for (int ty = std::max(minY - 3, 0); ty <= std::min(maxY + 3, Map.Info.MapHeight - 1); ++ty) {
		for (int tx = std::max(minX - 3, 0); tx <= std::min(maxX + 3, Map.Info.MapWidth - 1); ++tx) {
			const int vis = FogOfWar->GetVisibilityForTile(Vec2i(tx, ty));
			if (vis & CFogOfWar::VisionType::cVisible) {
				continue;
			}
			std::vector<uint8_t> &target = (vis & CFogOfWar::VisionType::cExplored) ? fogged : unexplored;
			const PixelPos first = Map.TilePosToMapPixelPos_TopLeft(Vec2i(tx, ty));
			const Projection::TileRows rows(H, first.x - origin.x, first.y - origin.y);
			for (int y = std::max(rows.Top(), 0); y < std::min(rows.Bottom(), viewH); ++y) {
				const int from = std::max(rows.First(y), 0), to = std::min(rows.End(y), viewW);
				if (to > from) {
					memset(&target[static_cast<size_t>(y) * viewW + from], 1, to - from);
				}
			}
		}
	}

	static std::vector<Uint32> saved;
	PushClipping();
	for (const DrawList::Item &item : DrawList::Items()) {
		const int left = std::max<int>(item.Pos.x, view.x);
		const int top = std::max<int>(item.Pos.y, view.y);
		const int right = std::min<int>(item.Pos.x + item.Size.x, view.x + viewW);
		const int bottom = std::min<int>(item.Pos.y + item.Size.y, view.y + viewH);
		if (left >= right || top >= bottom) {
			continue;
		}
		const int w = right - left;
		bool dim = false;
		if (!MayStandOverUnexplored(item, dim)) {
			continue;
		}
		// R9.2: the mask of this item's box: never-explored pixels, and for a standing thing that is not dim (it has a
		// tile visible now), the fogged pixels too, so that its whole picture stays bright over the fog. Nothing else.
		// a bright thing repaints the fog; a dim thing repaints what was repainted before it (so that it stays in front)
		const std::vector<uint8_t> &overFog = dim ? painted : fogged;
		bool any = false;
		for (int y = top; y < bottom && !any; ++y) {
			const size_t at = static_cast<size_t>(y - view.y) * viewW + left - view.x;
			any = memchr(&unexplored[at], 1, w) != nullptr || memchr(&overFog[at], 1, w) != nullptr;
		}
		if (!any) {
			continue;
		}
		static std::vector<uint8_t> itemMark;
		itemMark.assign(static_cast<size_t>(w) * (bottom - top), 0);
		for (int y = top; y < bottom; ++y) {
			uint8_t *row = &itemMark[static_cast<size_t>(y - top) * w];
			const size_t at = static_cast<size_t>(y - view.y) * viewW + left - view.x;
			for (int x = 0; x < w; ++x) {
				row[x] = unexplored[at + x] || overFog[at + x];
			}
		}
		const auto marks = [&](int y) { return &itemMark[static_cast<size_t>(y - top) * w]; };
		// one redraw of the picture, then the pixels of explored ground are put back as they were
		const auto screenRow = [&](int y) {
			return reinterpret_cast<Uint32 *>(static_cast<Uint8 *>(TheScreen->pixels) + y * TheScreen->pitch) + left;
		};
		saved.resize(static_cast<size_t>(w) * (bottom - top));
		for (int y = top; y < bottom; ++y) {
			memcpy(&saved[static_cast<size_t>(y - top) * w], screenRow(y), w * sizeof(Uint32));
		}
		::SetClipping(left, top, right - 1, bottom - 1);
		item.Redraw();
		for (int y = top; y < bottom; ++y) {
			const uint8_t *mark = marks(y);
			Uint32 *row = screenRow(y);
			const Uint32 *old = &saved[static_cast<size_t>(y - top) * w];
			for (int x = 0; x < w; ++x) {
				if (!mark[x]) {
					row[x] = old[x];
				} else if (!dim && row[x] != old[x]) {
					const size_t at = static_cast<size_t>(y - view.y) * viewW + left + x - view.x;
					if (fogged[at]) {
						painted[at] = 1;   // a bright thing changed this fogged pixel
					}
				}
			}
			if (!dim) {
				continue;
			}
			const DrawList::Mask &shape = DrawList::SolidOf(item);
			const auto solid = [&](int x) { return mark[x] && shape.At(left + x - item.Pos.x, y - item.Pos.y); };
			for (int x = 0; x < w;) { // remembered: as dark as explored ground
				if (!solid(x)) {
					++x;
					continue;
				}
				int end = x + 1;
				while (end < w && solid(end)) {
					++end;
				}
				Video.FillTransRectangleClip(ColorBlack, left + x, y, end - x, 1, 110);
				x = end;
			}
		}
	}
	PopClipping();
}

/**
**  Draw a map viewport.
*/
void CViewport::Draw(const fieldHighlightChecker highlightChecker /* = nullptr */)
{
	PushClipping();
	this->SetClipping();

	/* this may take while */
	if (Map.Tileset.getLogicalToGraphicalTileSizeShift() > 0) {
		this->DrawMapBackgroundInViewport<false>(highlightChecker);
	} else {
		this->DrawMapBackgroundInViewport<true>(highlightChecker);
	}

	Missile *clickMissile = nullptr;
	CurrentViewport = this;
	DrawList::Clear();
	{
		// Now we need to sort units, missiles, particles by draw level and draw them
		std::vector<WorldItem> unittable = WorldItems(*this, FindAndSortUnits(*this));
		std::vector<Missile *> missiletable = FindAndSortMissiles(*this);
		// R9.4: a burning fire is drawn right after its building (the building's own place in the order), so that a
		// building in front covers it. A fire whose building is not in this frame stays in the missile order as before.
		std::unordered_map<const CUnit *, std::vector<Missile *>> buildingFires;
		if (Projection::CurrentViewMode == Projection::ViewMode::Iso) {
			std::unordered_set<const CUnit *> inFrame;
			for (const WorldItem &item : unittable) {
				if (item.Unit != nullptr) {
					inFrame.insert(item.Unit);
				}
			}
			std::vector<Missile *> rest;
			for (Missile *missile : missiletable) {
				const CUnit *building = BurningFireBuilding(*missile);
				if (building != nullptr && inFrame.count(building) != 0) {
					buildingFires[building].push_back(missile);
				} else {
					rest.push_back(missile);
				}
			}
			missiletable.swap(rest);
		}
		const auto drawWorld = [&](const WorldItem &item) {
			DrawWorldItem(*this, item);
			if (item.Unit != nullptr) {
				const auto found = buildingFires.find(item.Unit);
				if (found != buildingFires.end()) {
					for (Missile *fire : found->second) {
						fire->DrawMissile(*this);
					}
				}
			}
		};
		const std::vector<CParticle *> particletable = ParticleManager.prepareToDraw(*this);

		// selection markings lie on the ground: all of them before the first picture
		for (const WorldItem &item : unittable) {
			if (item.Unit != nullptr) {
				DrawIsoGroundMark(*this, *item.Unit);
			}
		}

		const size_t nunits = unittable.size();
		const size_t nmissiles = missiletable.size();
		const size_t nparticles = particletable.size();

		size_t i = 0;
		size_t j = 0;
		size_t k = 0;


		while ((i < nunits && j < nmissiles) || (i < nunits && k < nparticles)
			   || (j < nmissiles && k < nparticles)) {
			if (i == nunits) {
				if (missiletable[j]->Type->DrawLevel < particletable[k]->getDrawLevel()) {
					missiletable[j]->DrawMissile(*this);
					if (clickMissile == nullptr && missiletable[j]->Type->Ident == ClickMissile) {
						clickMissile = missiletable[j];
					}
					++j;
				} else {
					particletable[k]->draw();
					++k;
				}
			} else if (j == nmissiles) {
				if (unittable[i].Level < particletable[k]->getDrawLevel()) {
					drawWorld(unittable[i]);
					++i;
				} else {
					particletable[k]->draw();
					++k;
				}
			} else if (k == nparticles) {
				if (unittable[i].Level < missiletable[j]->Type->DrawLevel) {
					drawWorld(unittable[i]);
					++i;
				} else {
					missiletable[j]->DrawMissile(*this);
					if (clickMissile == nullptr && missiletable[j]->Type->Ident == ClickMissile) {
						clickMissile = missiletable[j];
					}
					++j;
				}
			} else {
				if (unittable[i].Level <= missiletable[j]->Type->DrawLevel) {
					if (unittable[i].Level < particletable[k]->getDrawLevel()) {
						drawWorld(unittable[i]);
						++i;
					} else {
						particletable[k]->draw();
						++k;
					}
				} else {
					if (missiletable[j]->Type->DrawLevel < particletable[k]->getDrawLevel()) {
						missiletable[j]->DrawMissile(*this);
						if (clickMissile == nullptr && missiletable[j]->Type->Ident == ClickMissile) {
							clickMissile = missiletable[j];
						}
						++j;
					} else {
						particletable[k]->draw();
						++k;
					}
				}
			}
		}
		for (; i < nunits; ++i) {
			drawWorld(unittable[i]);
		}
		for (; j < nmissiles; ++j) {
			missiletable[j]->DrawMissile(*this);
			if (clickMissile == nullptr && missiletable[j]->Type->Ident == ClickMissile) {
				clickMissile = missiletable[j];
			}
		}
		for (; k < nparticles; ++k) {
			particletable[k]->draw();
		}
		ParticleManager.endDraw();
	}

	/// Draw Fog of War
	this->DrawMapFogOfWar();

	// R9.1: standing things the player may know stay whole over never-explored ground
	if (Projection::CurrentViewMode == Projection::ViewMode::Iso && EdgePass) {
		const Uint64 start = SDL_GetPerformanceCounter();
		this->DrawStandingOverUnexplored();
		IsoEdgePassTicks += SDL_GetPerformanceCounter() - start;
	}

	// D17: outlines of hidden units, after the world and fog
	if (Projection::CurrentViewMode == Projection::ViewMode::Iso) {
		const Uint64 start = SDL_GetPerformanceCounter();
		DrawList::DrawOutlines();
		DrawIsoTargetTile(*this);
		IsoOutlinePassTicks += SDL_GetPerformanceCounter() - start;
		++IsoPassFrames;
	}

	// R3: name the chosen view, only when it is not the default, so that classic pictures stay as they were
	if (Projection::CurrentViewMode == Projection::ViewMode::Iso) {
		CLabel(GetGameFont()).DrawClip(this->TopLeftPos.x + 6, this->TopLeftPos.y + 30, "isometric");
	}

	// If there was a click missile, draw it again here above the fog
	if (clickMissile != nullptr) {
		Vec2i pos = Map.MapPixelPosToTilePos(clickMissile->position);
		Map.Clamp(pos);
		if (Map.Field(pos.x, pos.y)->playerInfo.TeamVisibilityState(*ThisPlayer) != 2) {
			// if this tile is not visible, we want to draw the click on top of
			// the fog again
			clickMissile->DrawMissile(*this);
		}
	}


	//
	// Draw orders of selected units.
	// Drawn here so that they are shown even when the unit is out of the screen.
	//
	if (!Preference.ShowOrders) {
	} else if (Preference.ShowOrders < 0
			   || (ShowOrdersCount >= GameCycle) || (KeyModifiers & ModifierShift)) {
		for (const CUnit *unit : Selected) {
			ShowOrder(*unit);
		}
	}

	//
	// Draw unit's name popup
	//
	if (CursorOn == ECursorOn::Map && Preference.ShowNameDelay && (ShowNameDelay < GameCycle) && (GameCycle < ShowNameTime)) {
		const Vec2i tilePos = this->ScreenToTilePos(CursorScreenPos);
		const bool isMapFieldVisible = Map.Info.IsPointOnMap(tilePos)
		                               && Map.Field(tilePos)->playerInfo.IsTeamVisible(*ThisPlayer);

		if (UI.MouseViewport->IsInsideMapArea(CursorScreenPos) && UnitUnderCursor
			&& ((isMapFieldVisible && !UnitUnderCursor->Type->BoolFlag[ISNOTSELECTABLE_INDEX].value) || ReplayRevealMap)) {
			ShowUnitName(*this, CursorScreenPos, UnitUnderCursor);
		} else if (!isMapFieldVisible) {
			ShowUnitName(*this, CursorScreenPos, nullptr, true);
		}
	}

	DrawBorder();
	PopClipping();
}

/**
**  Draw border around the viewport
*/
void CViewport::DrawBorder() const
{
	// if we a single viewport, no need to denote the "selected" one
	if (UI.NumViewports == 1) {
		return;
	}

	Uint32 color = ColorBlack;
	if (this == UI.SelectedViewport) {
		color = ColorOrange;
	}

	const PixelSize pixelSize = this->GetPixelSize();
	Video.DrawRectangle(color, this->TopLeftPos.x, this->TopLeftPos.y, pixelSize.x + 1, pixelSize.y + 1);
}

//@}
