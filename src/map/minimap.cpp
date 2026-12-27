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
/**@name minimap.cpp - The minimap. */
//
//      (c) Copyright 1998-2011 by Lutz Sammer and Jimmy Salmon and Pali Rohár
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

#include "minimap.h"
#include "projection.h"

#include "editor.h"
#include "map.h"
#include "player.h"
#include "settings.h"
#include "unit.h"
#include "unit_manager.h"
#include "ui.h"
#include "unittype.h"
#include "video.h"

#include <vector>

/*----------------------------------------------------------------------------
--  Defines
----------------------------------------------------------------------------*/

/// integer scale factor
static constexpr int MINIMAP_FAC           {16 * 3};
/// unit attacked are shown red for at least this amount of cycles
static constexpr int ATTACK_RED_DURATION   {1 * CYCLES_PER_SECOND};
/// unit attacked are shown blinking for this amount of cycles
static constexpr int ATTACK_BLINK_DURATION {7 * CYCLES_PER_SECOND};

static constexpr int SCALE_PRECISION       {100};

/*----------------------------------------------------------------------------
--  Variables
----------------------------------------------------------------------------*/

SDL_Surface        *MinimapSurface{nullptr};        /// generated minimap
static SDL_Surface *MinimapTerrainSurface{nullptr}; /// generated minimap terrain
static SDL_Surface *MinimapFogSurface{nullptr};     /// generated minimap fog of war

static std::vector<int> Minimap2MapX;      /// fast conversion table
static std::vector<int> Minimap2MapY;      /// fast conversion table
static int Map2MinimapX[MaxMapWidth];      /// fast conversion table
static int Map2MinimapY[MaxMapHeight];     /// fast conversion table

#define MAX_MINIMAP_EVENTS 8

struct MinimapEvent {
	PixelPos pos;
	int Size;
	Uint32 Color;
} MinimapEvents[MAX_MINIMAP_EVENTS];
int NumMinimapEvents;


/*----------------------------------------------------------------------------
-- Functions
----------------------------------------------------------------------------*/


static int FloorDiv(int a, int b)
{
	return a >= 0 ? a / b : -((-a + b - 1) / b);
}

/// The colour the iso surface leaves see-through, so that the panel shows around the diamond
static Uint32 IsoKeyColor()
{
	return SDL_MapRGB(MinimapSurface->format, 255, 0, 255);
}

bool CMinimap::IsoActive() const
{
	return Projection::CurrentViewMode == Projection::ViewMode::Iso && Map.Info.MapWidth > 0 && Map.Info.MapHeight > 0;
}

CMinimap::IsoFit CMinimap::GetIsoFit() const
{
	IsoFit fit;
	fit.width = std::max(2, std::min(W, 2 * H));
	fit.tiles = Map.Info.MapWidth + Map.Info.MapHeight;
	fit.left = X + (W - fit.width) / 2;
	fit.top = Y + (H - fit.width / 2) / 2;
	return fit;
}

/// The tile that holds the centre of a pixel. Whole numbers only, so that it agrees with TilePosToScreenPos.
Vec2i CMinimap::IsoTileAt(const PixelPos &screenPos) const
{
	const IsoFit fit = GetIsoFit();
	const int across = (2 * (screenPos.x - fit.left) + 1) * fit.tiles - 2 * fit.width * Map.Info.MapHeight;
	const int down = 2 * (2 * (screenPos.y - fit.top) + 1) * fit.tiles;
	return Vec2i(FloorDiv(down + across, 4 * fit.width), FloorDiv(down - across, 4 * fit.width));
}

void CMinimap::CreateIsoLookup()
{
	IsoTiles.assign(W * H, -1);
	IsoPainted.assign(W * H, -1);
	for (int my = 0; my < H; ++my) {
		for (int mx = 0; mx < W; ++mx) {
			const Vec2i tile = IsoTileAt(PixelPos(X + mx, Y + my));
			if (Map.Info.IsPointOnMap(tile)) {
				IsoTiles[my * W + mx] = tile.y * Map.Info.MapWidth + tile.x;
			}
		}
	}
}

/// The terrain a player knows of: what was last seen there. At map start every tile counts as seen as it is.
static int KnownTile(const CMapField &mf)
{
	const int seen = mf.playerInfo.SeenTile;
	return (!ReplayRevealMap && seen) ? seen : mf.getGraphicTile();
}

/**
**  Iso: copy terrain pixels for the diamond, from what was last seen. The engine does not tell the minimap when a
**  tile is seen again, so this compares and repaints on every update.
*/
void CMinimap::UpdateIsoTerrain()
{
	SDL_Surface *tiles = Map.TileGraphic->getSurface();
	const int bpp = tiles->format->BytesPerPixel;
	const int tilepitch = tiles->w / PixelTileSize.x;

	if (bpp == 1) {
		SDL_SetPaletteColors(MinimapTerrainSurface->format->palette, tiles->format->palette->colors, 0, 256);
	}
	for (int my = 0; my < H; ++my) {
		for (int mx = 0; mx < W; ++mx) {
			const int index = IsoTiles[my * W + mx];
			if (index < 0) {
				continue;
			}
			const int tile = KnownTile(Map.Fields[index]);
			if (tile == IsoPainted[my * W + mx]) {
				continue;
			}
			IsoPainted[my * W + mx] = tile;
			// the same four sample points of a tile as the square minimap
			const int x = PixelTileSize.x * (tile % tilepitch) + 7 + (mx & 1) * 8;
			const int y = PixelTileSize.y * (tile / tilepitch) + 6 + (my & 1) * 8;
			memcpy(static_cast<Uint8 *>(MinimapTerrainSurface->pixels) + my * MinimapTerrainSurface->pitch + mx * bpp,
			       static_cast<const Uint8 *>(tiles->pixels) + y * tiles->pitch + x * bpp,
			       bpp);
		}
	}
}

/**
**  Create a mini-map from the tiles of the map.
**
**  @todo Scaling and scrolling the minmap is currently not supported.
*/
void CMinimap::Create()
{
	// Scale to biggest value.
	const int n = std::max({Map.Info.MapWidth, Map.Info.MapHeight, 32});

	MinimapScaleX = (W * MINIMAP_FAC + n - 1) / n;
	MinimapScaleY = (H * MINIMAP_FAC + n - 1) / n;

	XOffset = (W - (Map.Info.MapWidth * MinimapScaleX) / MINIMAP_FAC + 1) / 2;
	YOffset = (H - (Map.Info.MapHeight * MinimapScaleY) / MINIMAP_FAC + 1) / 2;

	DebugPrint("MinimapScale %d %d (%d %d), X off %d, Y off %d\n",
	           MinimapScaleX / MINIMAP_FAC,
	           MinimapScaleY / MINIMAP_FAC,
	           MinimapScaleX,
	           MinimapScaleY,
	           XOffset,
	           YOffset);

	//
	// Calculate minimap fast lookup tables.
	//
	Minimap2MapX.resize(W * H);
	Minimap2MapY.resize(W * H);
	for (int i = XOffset; i < W - XOffset; ++i) {
		Minimap2MapX[i] = ((i - XOffset) * MINIMAP_FAC) / MinimapScaleX;
	}
	for (int i = YOffset; i < H - YOffset; ++i) {
		Minimap2MapY[i] = (((i - YOffset) * MINIMAP_FAC) / MinimapScaleY) * Map.Info.MapWidth;
	}
	for (int i = 0; i < Map.Info.MapWidth; ++i) {
		Map2MinimapX[i] = (i * MinimapScaleX) / MINIMAP_FAC;
	}
	for (int i = 0; i < Map.Info.MapHeight; ++i) {
		Map2MinimapY[i] = (i * MinimapScaleY) / MINIMAP_FAC;
	}

	// Palette updated from UpdateMinimapTerrain()
	SDL_PixelFormat *f    = Map.TileGraphic->getSurface()->format;
	MinimapTerrainSurface = SDL_CreateRGBSurface(SDL_SWSURFACE, W, H, f->BitsPerPixel, f->Rmask, f->Gmask, f->Bmask, f->Amask);
	MinimapSurface 		  = SDL_CreateRGBSurface(SDL_SWSURFACE, W, H, 32, RMASK, GMASK, BMASK, 0);
	MinimapFogSurface 	  = SDL_CreateRGBSurface(SDL_SWSURFACE, W, H, 32, RMASK, GMASK, BMASK, AMASK);

    SDL_SetSurfaceBlendMode(MinimapFogSurface, SDL_BLENDMODE_BLEND);

	const uint32_t fogColorSolid = FogOfWar->GetFogColorSDL() | (uint32_t(0xFF) << ASHIFT);
	SDL_FillRect(MinimapFogSurface, nullptr, fogColorSolid);

	CreatedIso = IsoActive();
	CreatedW = W;
	CreatedH = H;
	if (CreatedIso) {
		SDL_SetColorKey(MinimapSurface, SDL_TRUE, IsoKeyColor());
		SDL_FillRect(MinimapSurface, nullptr, IsoKeyColor());
		CreateIsoLookup();
		UpdateIsoTerrain();
	} else {
		IsoTiles.clear();
		UpdateTerrain();
	}

	NumMinimapEvents = 0;
}

/**
**  Calculate the tile graphic pixel
*/
static inline Uint8 *GetTileGraphicPixel(int xofs, int yofs, int mx, int my, int scalex, int scaley, int bpp)
{
	Uint8 *pixels = (Uint8 *) Map.TileGraphic->getSurface()->pixels;
	int x = (xofs + 7 + ((mx * SCALE_PRECISION) % scalex) / SCALE_PRECISION * 8);
	int y = (yofs + 6 + ((my * SCALE_PRECISION) % scaley) / SCALE_PRECISION * 8);
	return &pixels[x * bpp + y * Map.TileGraphic->getSurface()->pitch];
}

/**
**  Update a mini-map from the tiles of the map.
*/
void CMinimap::UpdateTerrain()
{
	int scalex = MinimapScaleX * SCALE_PRECISION / MINIMAP_FAC;
	if (!scalex) {
		scalex = 1;
	}
	int scaley = MinimapScaleY * SCALE_PRECISION / MINIMAP_FAC;
	if (!scaley) {
		scaley = 1;
	}
	const int bpp = Map.TileGraphic->getSurface()->format->BytesPerPixel;

	if (bpp == 1) {
		SDL_SetPaletteColors(MinimapTerrainSurface->format->palette,
		                     Map.TileGraphic->getSurface()->format->palette->colors,
		                     0,
		                     256);
	}

	const int tilepitch = Map.TileGraphic->getSurface()->w / PixelTileSize.x;

	Assert(SDL_MUSTLOCK(MinimapTerrainSurface) == 0);
	Assert(SDL_MUSTLOCK(Map.TileGraphic->getSurface()) == 0);

	//
	//  Pixel 7,6 7,14, 15,6 15,14 are taken for the minimap picture.
	//
	for (int my = YOffset; my < H - YOffset; ++my) {
		for (int mx = XOffset; mx < W - XOffset; ++mx) {
			const CMapField &mf = Map.Fields[Minimap2MapX[mx] + Minimap2MapY[my]];
			const int tile = Remaking ? KnownTile(mf) : mf.getGraphicTile();
			const int xofs = PixelTileSize.x * (tile % tilepitch);
			const int yofs = PixelTileSize.y * (tile / tilepitch);

			if (bpp == 1) {
				((Uint8 *)MinimapTerrainSurface->pixels)[mx + my * MinimapTerrainSurface->pitch] =
					*GetTileGraphicPixel(xofs, yofs, mx, my, scalex, scaley, bpp);
			} else if (bpp == 3) {
				Uint8 *d = &((Uint8 *)MinimapTerrainSurface->pixels)[mx * bpp + my * MinimapTerrainSurface->pitch];
				Uint8 *s = GetTileGraphicPixel(xofs, yofs, mx, my, scalex, scaley, bpp);
				*d++ = *s++;
				*d++ = *s++;
				*d++ = *s++;
			} else {
				*(Uint32 *)&((Uint8 *)MinimapTerrainSurface->pixels)[mx * bpp + my * MinimapTerrainSurface->pitch] =
					*(Uint32 *)GetTileGraphicPixel(xofs, yofs, mx, my, scalex, scaley, bpp);
			}

		}
	}
}


/**
** Set fog of war opacity (alpha chanel values) for different levels of visibility
**
** @param explored  alpha channel value for explored tiles
** @param revealed  alpha channel value for revealed tiles (when the map revealed)
** @param unseen    alpha channel value for unseen tiles
**
*/
void CMinimap::SetFogOpacityLevels(const uint8_t explored, const uint8_t revealed, const uint8_t unseen)
{
    this->Settings.FogExploredOpacity = explored;
    this->Settings.FogRevealedOpacity = revealed;
    this->Settings.FogUnseenOpacity   = unseen;
}

/**
**  Update a single minimap tile after a change
**
**  @param pos  The map position to update in the minimap
*/
void CMinimap::UpdateXY(const Vec2i &pos)
{
	if (!MinimapTerrainSurface) {
		return;
	}
	if (CreatedIso) {
		return; // UpdateIsoTerrain compares every tile on each update
	}

	int scalex = MinimapScaleX * SCALE_PRECISION / MINIMAP_FAC;
	if (scalex == 0) {
		scalex = 1;
	}
	int scaley = MinimapScaleY * SCALE_PRECISION / MINIMAP_FAC;
	if (scaley == 0) {
		scaley = 1;
	}

	const int tilepitch = Map.TileGraphic->getSurface()->w / PixelTileSize.x;
	const int bpp = Map.TileGraphic->getSurface()->format->BytesPerPixel;

	//
	//  Pixel 7,6 7,14, 15,6 15,14 are taken for the minimap picture.
	//

	const int ty = pos.y * Map.Info.MapWidth;
	const int tx = pos.x;
	for (int my = YOffset; my < H - YOffset; ++my) {
		const int y = Minimap2MapY[my];
		if (y < ty) {
			continue;
		}
		if (y > ty) {
			break;
		}

		for (int mx = XOffset; mx < W - XOffset; ++mx) {
			const int x = Minimap2MapX[mx];

			if (x < tx) {
				continue;
			}
			if (x > tx) {
				break;
			}

			int tile = Map.Fields[x + y].playerInfo.SeenTile;
			if (!tile) {
				tile = Map.Fields[x + y].getGraphicTile();
			}

			const int xofs = PixelTileSize.x * (tile % tilepitch);
			const int yofs = PixelTileSize.y * (tile / tilepitch);

			const int index = mx * bpp + my * MinimapTerrainSurface->pitch;
			Uint8 *s = GetTileGraphicPixel(xofs, yofs, mx, my, scalex, scaley, bpp);
			if (bpp == 1) {
				((Uint8 *)MinimapTerrainSurface->pixels)[index] = *s;
			} else if (bpp == 3) {
				Uint8 *d = &((Uint8 *)MinimapTerrainSurface->pixels)[index];

				*d++ = *s++;
				*d++ = *s++;
				*d++ = *s++;
			} else {
				*(Uint32 *)&((Uint8 *)MinimapTerrainSurface->pixels)[index] = *(Uint32 *)s;
			}
		}
	}
}

static const CUnitType *UnitMinimapType(const CUnit &unit)
{
	if (Editor.Running || ReplayRevealMap || unit.IsVisible(*ThisPlayer) || unit.Player->IsRevealed()) {
		return unit.Type;
	}
	// This will happen for radar if the unit has not been seen and we have it on radar.
	return unit.Seen.Type ? unit.Seen.Type : unit.Type;
}

static Uint32 UnitMinimapColor(const CUnit &unit, const CUnitType &unitType, int red_phase)
{
	const CUnitType *type = &unitType;

	Uint32 color;
	if (unit.Player->Index == PlayerNumNeutral) {
		color = Video.MapRGB(TheScreen->format, type->NeutralMinimapColorRGB);
	} else if (unit.Player == ThisPlayer && !Editor.Running) {
		if (unit.Attacked && unit.Attacked + ATTACK_BLINK_DURATION > GameCycle &&
			(red_phase || unit.Attacked + ATTACK_RED_DURATION > GameCycle)) {
			color = ColorRed;
		} else if (UI.Minimap.ShowSelected && unit.Selected) {
			color = ColorWhite;
		} else {
			color = ColorGreen;
		}
	} else {
		color = PlayerColorsRGB[GameSettings.Presets[unit.Player->Index].PlayerColor][0];
	}
	return color;
}

/**
**  Iso: a unit covers the pixels of its tiles, and at least 2x2 pixels at its middle.
*/
void CMinimap::DrawIsoUnit(const CUnit &unit, uint32_t color, const CUnitType &type)
{
	const IsoFit fit = GetIsoFit();
	const int x0 = unit.tilePos.x;
	const int y0 = unit.tilePos.y;
	const int tw = type.TileWidth;
	const int th = type.TileHeight;
	const int mapH = Map.Info.MapHeight;

	SDL_Color c;
	SDL_GetRGB(color, TheScreen->format, &c.r, &c.g, &c.b);
	const Uint32 pixel = SDL_MapRGB(MinimapSurface->format, c.r, c.g, c.b);
	const auto plot = [&](int mx, int my) {
		if (mx >= 0 && my >= 0 && mx < W && my < H && IsoTiles[my * W + mx] >= 0) {
			*reinterpret_cast<Uint32 *>(static_cast<Uint8 *>(MinimapSurface->pixels) + my * MinimapSurface->pitch + mx * 4) = pixel;
		}
	};
	const int ox = fit.left - X;
	const int oy = fit.top - Y;
	const int left = ox + (x0 - y0 - th + mapH) * fit.width / fit.tiles;
	const int right = ox + (x0 + tw - y0 + mapH) * fit.width / fit.tiles;
	const int top = oy + (x0 + y0) * fit.width / (2 * fit.tiles);
	const int bottom = oy + (x0 + y0 + tw + th) * fit.width / (2 * fit.tiles);
	for (int my = top; my <= bottom; ++my) {
		for (int mx = left; mx <= right; ++mx) {
			const Vec2i tile = IsoTileAt(PixelPos(X + mx, Y + my));
			if (tile.x >= x0 && tile.x < x0 + tw && tile.y >= y0 && tile.y < y0 + th) {
				plot(mx, my);
			}
		}
	}
	const int cx = (left + right) / 2;
	const int cy = (top + bottom) / 2;
	for (int my = cy - 1; my <= cy; ++my) {
		for (int mx = cx - 1; mx <= cx; ++mx) {
			plot(mx, my);
		}
	}
}

/**
**  Draw a unit on the minimap.
*/
static void DrawUnitOn(const CUnit &unit, int red_phase)
{
	const CUnitType *type = UnitMinimapType(unit);

	const Uint32 color = UnitMinimapColor(unit, *type, red_phase);

	int mx = 1 + UI.Minimap.XOffset + Map2MinimapX[unit.tilePos.x];
	int my = 1 + UI.Minimap.YOffset + Map2MinimapY[unit.tilePos.y];
	int w = Map2MinimapX[type->TileWidth];
	if (mx + w >= UI.Minimap.W) { // clip right side
		w = UI.Minimap.W - mx;
	}
	int h0 = Map2MinimapY[type->TileHeight];
	if (my + h0 >= UI.Minimap.H) { // clip bottom side
		h0 = UI.Minimap.H - my;
	}
	int bpp = 0;
	SDL_Color c;
	bpp = MinimapSurface->format->BytesPerPixel;
	SDL_GetRGB(color, TheScreen->format, &c.r, &c.g, &c.b);
	while (w-- >= 0) {
		int h = h0;
		while (h-- >= 0) {
			const unsigned int index = (mx + w) * bpp + (my + h) * MinimapSurface->pitch;
			if (bpp == 2) {
				*(Uint16 *)&((Uint8 *)MinimapSurface->pixels)[index] = color;
			} else {
				*(Uint32 *)&((Uint8 *)MinimapSurface->pixels)[index] = color;
			}
		}
	}
}

/**
**  A change of view or of size in a running game: remake the surfaces and the scale, before anything draws with them.
*/
void CMinimap::RemakeIfStale()
{
	if (!MinimapSurface || (CreatedIso == IsoActive() && CreatedW == W && CreatedH == H)) {
		return;
	}
	Destroy();
	Remaking = true;
	Create(); // also drops the event circles, whose places belong to the old mapping
	Remaking = false;
	Update();
}

/**
**  Update the minimap with the current game information
*/
void CMinimap::Update()
{
	static int red_phase;

	int red_phase_changed = red_phase != (int)((FrameCounter / CYCLES_PER_SECOND) & 1);
	if (red_phase_changed) {
		red_phase = !red_phase;
	}

	RemakeIfStale();
	if (CreatedIso) {
		UpdateIso(red_phase);
		return;
	}

	// Clear Minimap background if not transparent
	if (!Transparent) {
		SDL_FillRect(MinimapSurface, nullptr, SDL_MapRGB(MinimapSurface->format, 0, 0, 0));
	}

	//
	// Draw the terrain
	//
	if (WithTerrain) {
		SDL_BlitSurface(MinimapTerrainSurface, nullptr, MinimapSurface, nullptr);
	}
	const uint32_t fogColorSDL = FogOfWar->GetFogColorSDL();
	if (!ReplayRevealMap) {
		uint32_t *const minimapFog = static_cast<uint32_t *>(MinimapFogSurface->pixels);
		size_t index = 0;
		for (uint16_t my = 0; my < H; ++my) {
			for (uint16_t mx = 0; mx < W; ++mx) {

				const Vec2i tilePos(Minimap2MapX[mx], Minimap2MapY[my] / Map.Info.MapWidth);
				const uint8_t vis = FogOfWar->GetVisibilityForTile(tilePos);

				const uint32_t fogAlpha = vis == 0 ? (GameSettings.RevealMap != MapRevealModes::cHidden ? Settings.FogRevealedOpacity : Settings.FogUnseenOpacity)
											   	   : vis == 1 ? Settings.FogExploredOpacity
										   		   			  : Settings.FogVisibleOpacity;

				minimapFog[index++] = fogColorSDL | (fogAlpha << ASHIFT);
			}
		}
		/// Alpha blending the fog of war texture to minimap
		/// TODO: switch to hardware rendering
		const SDL_Rect fogRect {0, 0, W, H};
		BlitSurfaceAlphaBlending_32bpp(MinimapFogSurface, &fogRect, MinimapSurface, &fogRect);
	}
	//
	// Draw units on map
	//
	for (const CUnit *unit : UnitManager->GetUnits()) {
		if (unit->IsVisibleOnMinimap() && !unit->Removed && !unit->Type->BoolFlag[REVEALER_INDEX].value) {
			DrawUnitOn(*unit, red_phase);
		}
	}
}

/**
**  Iso: terrain, fog and units on the diamond; everything around it stays see-through.
*/
void CMinimap::UpdateIso(int redPhase)
{
	UpdateIsoTerrain();
	SDL_FillRect(MinimapSurface, nullptr, SDL_MapRGB(MinimapSurface->format, 0, 0, 0));
	if (WithTerrain) {
		SDL_BlitSurface(MinimapTerrainSurface, nullptr, MinimapSurface, nullptr);
	}
	if (!ReplayRevealMap) {
		const uint32_t fogColorSDL = FogOfWar->GetFogColorSDL();
		uint32_t *const minimapFog = static_cast<uint32_t *>(MinimapFogSurface->pixels);
		for (int index = 0; index < W * H; ++index) {
			const int field = IsoTiles[index];
			if (field < 0) {
				minimapFog[index] = fogColorSDL;
				continue;
			}
			const uint8_t vis = FogOfWar->GetVisibilityForTile(Vec2i(field % Map.Info.MapWidth, field / Map.Info.MapWidth));
			const uint32_t fogAlpha = vis == 0 ? (GameSettings.RevealMap != MapRevealModes::cHidden ? Settings.FogRevealedOpacity : Settings.FogUnseenOpacity)
			                        : vis == 1 ? Settings.FogExploredOpacity
			                                   : Settings.FogVisibleOpacity;
			minimapFog[index] = fogColorSDL | (fogAlpha << ASHIFT);
		}
		const SDL_Rect fogRect {0, 0, W, H};
		BlitSurfaceAlphaBlending_32bpp(MinimapFogSurface, &fogRect, MinimapSurface, &fogRect);
	}
	const Uint32 key = IsoKeyColor();
	for (int my = 0; my < H; ++my) {
		Uint32 *row = reinterpret_cast<Uint32 *>(static_cast<Uint8 *>(MinimapSurface->pixels) + my * MinimapSurface->pitch);
		for (int mx = 0; mx < W; ++mx) {
			if (IsoTiles[my * W + mx] < 0) {
				row[mx] = key;
			}
		}
	}
	for (const CUnit *unit : UnitManager->GetUnits()) {
		if (unit->IsVisibleOnMinimap() && !unit->Removed && !unit->Type->BoolFlag[REVEALER_INDEX].value) {
			const CUnitType *type = UnitMinimapType(*unit);
			DrawIsoUnit(*unit, UnitMinimapColor(*unit, *type, redPhase), *type);
		}
	}
}

/**
**  Draw the minimap events
*/
static void DrawEvents()
{
	const unsigned char alpha = 192;

	for (int i = 0; i < NumMinimapEvents; ++i) {
		Video.DrawTransCircleClip(MinimapEvents[i].Color,
								  MinimapEvents[i].pos.x, MinimapEvents[i].pos.y,
								  MinimapEvents[i].Size, alpha);
		MinimapEvents[i].Size -= 1;
		if (MinimapEvents[i].Size < 2) {
			MinimapEvents[i] = MinimapEvents[--NumMinimapEvents];
			--i;
		}
	}
}

/**
**  Draw the minimap on the screen
*/
void CMinimap::Draw()
{
	RemakeIfStale();
	SDL_Rect drect = {Sint16(X), Sint16(Y), 0, 0};
	SDL_BlitSurface(MinimapSurface, nullptr, TheScreen, &drect);

	DrawEvents();
}

/**
**  Convert screen position to tile map coordinate.
**
**  @param screenPos  Screen pixel coordinate.
**
**  @return   Tile coordinate.
*/
Vec2i CMinimap::ScreenToTilePos(const PixelPos &screenPos) const
{
	if (IsoActive()) {
		Vec2i tile = IsoTileAt(screenPos);
		Map.Clamp(tile);
		return tile;
	}
	Vec2i tilePos((((screenPos.x - X - XOffset) * MINIMAP_FAC) / MinimapScaleX),
				  (((screenPos.y - Y - YOffset) * MINIMAP_FAC) / MinimapScaleY));

	Map.Clamp(tilePos);
	return tilePos;
}

/**
**  Convert tile map coordinate to screen position.
**
**  @param tilePos  Tile coordinate.
**
**  @return   Screen pixel coordinate.
*/
PixelPos CMinimap::TilePosToScreenPos(const Vec2i &tilePos) const
{
	if (IsoActive()) {
		const IsoFit fit = GetIsoFit();
		const PixelPos middle(fit.left + (tilePos.x - tilePos.y + Map.Info.MapHeight) * fit.width / fit.tiles,
		                      fit.top + (tilePos.x + tilePos.y + 1) * fit.width / (2 * fit.tiles));
		// the pixel nearest the tile's middle whose own centre lies in the tile; a tile too small for one keeps the middle
		for (int reach = 0; reach <= 2; ++reach) {
			for (int dy = -reach; dy <= reach; ++dy) {
				for (int dx = -reach; dx <= reach; ++dx) {
					const PixelPos at(middle.x + dx, middle.y + dy);
					if (IsoTileAt(at) == tilePos) {
						return at;
					}
				}
			}
		}
		return middle;
	}
	const PixelPos screenPos(X + XOffset + (tilePos.x * MinimapScaleX) / MINIMAP_FAC,
							 Y + YOffset + (tilePos.y * MinimapScaleY) / MINIMAP_FAC);
	return screenPos;
}

/**
**  Destroy mini-map.
*/
void CMinimap::Destroy()
{
	if (MinimapTerrainSurface) {
		VideoPaletteListRemove(MinimapTerrainSurface);
		SDL_FreeSurface(MinimapTerrainSurface);
		MinimapTerrainSurface = nullptr;
	}
	if (MinimapSurface) {
		VideoPaletteListRemove(MinimapSurface);
		SDL_FreeSurface(MinimapSurface);
		MinimapSurface = nullptr;
	}
	if (MinimapFogSurface && MinimapFogSurface->format != nullptr) {
		SDL_FreeSurface(MinimapFogSurface);
		MinimapFogSurface = nullptr;
	}
	Minimap2MapX.clear();
	Minimap2MapY.clear();
	IsoTiles.clear();
	IsoPainted.clear();
}

/**
**  Iso: the minimap is turned like the screen, so the view is an upright rectangle. Only its part on the diamond.
*/
void CMinimap::DrawIsoViewportArea(const CViewport &viewport) const
{
	const IsoFit fit = GetIsoFit();
	const auto place = [&](const PixelPos &screen) {
		const PixelPos p = viewport.ScreenToMapPixelPos(screen); // square map pixels, 32 to a tile
		return PixelPos(fit.left + (p.x - p.y + Map.Info.MapHeight * PixelTileSize.y) * fit.width / (fit.tiles * PixelTileSize.x),
		                fit.top + (p.x + p.y) * fit.width / (2 * fit.tiles * PixelTileSize.x));
	};
	const PixelPos a = place(viewport.TopLeftPos);
	const PixelPos b = place(viewport.BottomRightPos);
	const auto plot = [&](int x, int y) {
		if (Contains(PixelPos(x, y))) {
			Video.DrawPixelClip(UI.ViewportCursorColor, x, y);
		}
	};
	for (int x = a.x; x <= b.x; ++x) {
		plot(x, a.y);
		plot(x, b.y);
	}
	for (int y = a.y + 1; y < b.y; ++y) {
		plot(a.x, y);
		plot(b.x, y);
	}
}

/**
**  Draw viewport area contour.
*/
void CMinimap::DrawViewportArea(const CViewport &viewport, int alpha)
{
	RemakeIfStale(); // the scale below must belong to the current size
	if (IsoActive()) {
		DrawIsoViewportArea(viewport);
		return;
	}
	// Determine and save region below minimap cursor
	const PixelPos screenPos = TilePosToScreenPos(viewport.MapPos);
	int w = (viewport.MapWidth * MinimapScaleX) / MINIMAP_FAC;
	int h = (viewport.MapHeight * MinimapScaleY) / MINIMAP_FAC;

	// Draw cursor as rectangle (Note: unclipped, as it is always visible)
	Video.DrawTransRectangle(UI.ViewportCursorColor, screenPos.x, screenPos.y, w, h, alpha);
}

/**
**  Add a minimap event
**
**  @param pos  Map tile position
*/
void CMinimap::AddEvent(const Vec2i &pos, Uint32 color)
{
	if (NumMinimapEvents == MAX_MINIMAP_EVENTS) {
		return;
	}
	MinimapEvents[NumMinimapEvents].pos = TilePosToScreenPos(pos);
	MinimapEvents[NumMinimapEvents].Size = (W < H) ? W / 3 : H / 3;
	MinimapEvents[NumMinimapEvents].Color = color;
	++NumMinimapEvents;
}

bool CMinimap::Contains(const PixelPos &screenPos) const
{
	const bool inBox = this->X <= screenPos.x && screenPos.x < this->X + this->W
	                && this->Y <= screenPos.y && screenPos.y < this->Y + this->H;
	// Iso: the corners around the diamond are not the minimap
	return inBox && (!IsoActive() || Map.Info.IsPointOnMap(IsoTileAt(screenPos)));
}

//@}
