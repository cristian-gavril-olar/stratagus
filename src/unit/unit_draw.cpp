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
/**@name unit_draw.cpp - The draw routines for units. */
//
//      (c) Copyright 1998-2015 by Lutz Sammer, Jimmy Salmon, Nehal Mistry
//		and Andrettin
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

#include <queue>
#include <vector>

#include "stratagus.h"

#include "actions.h"
#include "action/action_build.h"
#include "animation/animation_frame.h"
#include "animation/animation_wait.h"
#include "action/action_built.h"
#include "action/action_upgradeto.h"
#include "construct.h"
#include "cursor.h"
#include "editor.h"
#include "font.h"
#include "interface.h"
#include "draw_list.h"
#include "iso_overlay.h"
#include "iso_pose.h"
#include "map.h"
#include "pathfinder.h"
#include "player.h"
#include "script.h"
#include "settings.h"
#include "sound.h"
#include "translate.h"
#include "unit.h"
#include "projection.h"
#include "unit_find.h"
#include "unitsound.h"
#include "unittype.h"
#include "ui.h"
#include "video.h"

/*----------------------------------------------------------------------------
-- Variables
----------------------------------------------------------------------------*/

/**
**  Decoration: health, mana.
*/
class Decoration
{
public:
	Decoration() = default;

	std::string File; /// File containing the graphics data
	PixelPos HotPos{}; /// drawing position (relative)
	int Width = 0;    /// width of the decoration
	int Height = 0;   /// height of the decoration

	// --- FILLED UP ---
	std::shared_ptr<CGraphic> Sprite;  /// loaded sprite images
};


/**
**  Structure grouping all Sprites for decoration.
*/
class DecoSpriteType
{
public:
	std::vector<std::string> Name;            /// Name of the sprite.
	std::vector<Decoration> SpriteArray;      /// Sprite to display variable.
};

static DecoSpriteType DecoSprite; /// All sprite's infos.

unsigned long ShowOrdersCount;    /// Show orders for some time

unsigned long ShowNameDelay;                 /// Delay to show unit's name
unsigned long ShowNameTime;                  /// Show unit's name for some time

// FIXME: not all variables of this file are here
// FIXME: perhaps split this file into two or three parts?

/**
**  Show that units are selected.
**
**  @param color    FIXME
**  @param x1,y1    Coordinates of the top left corner.
**  @param x2,y2    Coordinates of the bottom right corner.
*/
void (*DrawSelection)(IntColor color, int x1, int y1, int x2, int y2) = DrawSelectionNone;

/*----------------------------------------------------------------------------
--  Functions
----------------------------------------------------------------------------*/

// FIXME: clean split screen support
// FIXME: integrate this with global versions of these functions in map.c

const CViewport *CurrentViewport;  /// FIXME: quick hack for split screen

// ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

static bool SelectionColour(const CUnit &unit, IntColor &color)
{
	IntColor color2 = 0;

	// FIXME: make these colors customizable with scripts.

	if (Editor.Running && UnitUnderCursor == &unit && Editor.State == EditorStateType::Selecting) {
		color = ColorWhite;
	} else if (unit.Selected || unit.TeamSelected || (unit.Blink & 1)) {
		if (unit.Player->Index == PlayerNumNeutral) {
			color = ColorYellow;
		} else if ((unit.Selected || (unit.Blink & 1))
				   && (unit.Player == ThisPlayer || ThisPlayer->IsTeamed(unit))) {
			color = ColorGreen;
			color2 = ColorRed;
		} else if (ThisPlayer->IsEnemy(unit)) {
			color = ColorRed;
		} else {
			color = PlayerColorsRGB[GameSettings.Presets[unit.Player->Index].PlayerColor][0];

			for (int i = 0; i < PlayerMax; ++i) {
				if (unit.TeamSelected & (1 << i)) {
					color = PlayerColorsRGB[GameSettings.Presets[i].PlayerColor][0];
				}
			}
		}
	} else if (CursorBuilding && unit.Type->Building
			   && unit.CurrentAction() != UnitAction::Die
			   && (unit.Player == ThisPlayer || ThisPlayer->IsTeamed(unit))) {
		// If building mark all own buildings
		color = ColorGray;
	} else {
		return false;
	}
	if (color2 && Preference.SelectionRectangleIndicatesDamage) {
		float fraction = (float)unit.Variable[HP_INDEX].Value / unit.Variable[HP_INDEX].Max;
		color = InterpolateColor(color2, color, fraction);
	}
	return true;
}

/// In the isometric view with replacement art the marking lies on the ground, under every picture.
static bool UsesGroundMarks()
{
	return Projection::CurrentViewMode == Projection::ViewMode::Iso && IsoOverlay::IsActive();
}

/// A closed line on the ground, <thick> pixels high, with a dark pixel above and below so that it reads on light grass.
static void DrawGroundLine(IntColor color, const std::vector<PixelPos> &points, int thick)
{
	const auto pass = [&](int dy, bool dark) {
		for (size_t i = 0; i < points.size(); ++i) {
			const PixelPos from = points[i] + PixelDiff(0, dy);
			const PixelPos to = points[(i + 1) % points.size()] + PixelDiff(0, dy);
			if (dark) {
				Video.DrawTransLineClip(ColorBlack, from.x, from.y, to.x, to.y, 150);
			} else {
				Video.DrawLineClip(color, from, to);
			}
		}
	};
	pass(-1, true);
	pass(thick, true);
	for (int dy = 0; dy < thick; ++dy) {
		pass(dy, false);
	}
}

// The flash on the target of the last order. Kept here for drawing only: no unit field, nothing saved or hashed.
namespace
{
enum class TargetColor { Resource, Own, Enemy };

struct TargetMark {
	int slot = -1;             // the unit's slot, or -1 for a tile
	Vec2i tile{-1, -1};
	TargetColor color = TargetColor::Resource;
	unsigned long start = 0;
	bool active = false;

	unsigned long Age() const { return GameCycle - start; }
	/// The mark ends with its 5 seconds, and at once when the cycle counter goes back (a new or a loaded game):
	/// it must never come back when the counter passes the same numbers again.
	bool Alive()
	{
		active = active && GameCycle >= start && Age() < 5 * CYCLES_PER_SECOND;
		return active;
	}
	bool Shown() { return Alive() && Age() < 26 && Age() % 10 < 6; }  // on 6 cycles, off 4: three times
} Flash;

IntColor RGBOfTarget(TargetColor color)
{
	switch (color) {
		case TargetColor::Enemy: return Video.MapRGB(TheScreen->format, 255, 48, 32);
		case TargetColor::Own: return Video.MapRGB(TheScreen->format, 190, 255, 40);
		default: return Video.MapRGB(TheScreen->format, 255, 200, 32);
	}
}
}
bool NewTargetMark;

void MarkTargetUnit(const CUnit &unit)
{
	const bool resource = unit.Type->GivesResource && unit.Player->Index == PlayerNumNeutral;
	const TargetColor color = ThisPlayer->IsEnemy(unit) ? TargetColor::Enemy
	                        : resource || !ThisPlayer->IsTeamed(unit) ? TargetColor::Resource : TargetColor::Own;
	Flash = {UnitNumber(unit), Vec2i{-1, -1}, color, GameCycle, true};
	NewTargetMark = UsesGroundMarks();
}

void MarkTargetTile(const Vec2i &pos)
{
	Flash = {-1, pos, TargetColor::Resource, GameCycle, true};
	NewTargetMark = UsesGroundMarks();
}

void ClearTargetMark()
{
	Flash = {};
}

bool TargetMarkShown()
{
	return Flash.Shown();
}

/// An ellipse on the ground, twice as wide as high
static std::vector<PixelPos> GroundEllipse(const PixelPos &centre, float rx)
{
	std::vector<PixelPos> points;
	const int segments = 48;
	for (int i = 0; i < segments; ++i) {
		const double a = 2 * M_PI * i / segments;
		points.push_back(centre + PixelDiff(std::lround(rx * std::cos(a)), std::lround(rx / 2 * std::sin(a))));
	}
	return points;
}

/// A flashing tile (a tree). Drawn over the pictures: inside a forest the trees in front would hide it.
void DrawIsoTargetTile(const CViewport &vp)
{
	if (!Flash.Shown() || !UsesGroundMarks() || Flash.slot != -1 || !Map.Info.IsPointOnMap(Flash.tile)) {
		return;
	}
	const float scale = Projection::DiamondHeight(Projection::CurrentWorldScale) / float(PixelTileSize.y);
	const PixelPos centre = vp.MapToScreenPixelPos(Map.TilePosToMapPixelPos_Center(Flash.tile));
	DrawGroundLine(RGBOfTarget(Flash.color), GroundEllipse(centre, 22 * scale), std::max(2, static_cast<int>(3 * scale + 0.5f)));
}

PixelDiff IsoMoveVisualLag(const CUnit &unit);

/**
**  The selection marking of one unit on the ground: a building gets the diamond of its footprint, a little outside it;
**  every other unit an ellipse twice as wide as high where it stands. Sizes come from the tile size, not the picture.
*/
void DrawIsoGroundMark(const CViewport &vp, const CUnit &unit)
{
	IntColor color = 0;
	if (!UsesGroundMarks() || unit.Destroyed || unit.Container || unit.Type->BoolFlag[REVEALER_INDEX].value) {
		return;
	}
	// The target of an order: flashes in its own colour. For the next seconds the game's slow blink of a unit
	// that is not selected is not drawn, it would repeat the flash in another way.
	const bool target = Flash.Alive() && Flash.slot == UnitNumber(unit);
	if (target && Flash.Shown()) {
		color = RGBOfTarget(Flash.color);
	} else if ((target && !unit.Selected && !unit.TeamSelected) || DrawSelection == DrawSelectionNone
	           || !SelectionColour(unit, color)) {
		return;
	}
	// the same state the unit is drawn from: what is seen now, or what is remembered
	const bool live = ReplayRevealMap || unit.IsVisible(*ThisPlayer) || unit.Seen.Type == nullptr;
	const CUnitType &type = live ? *unit.Type : *unit.Seen.Type;
	const PixelPos topLeft = live ? unit.GetMapPixelPosTopLeft() + IsoMoveVisualLag(unit)
	                              : Map.TilePosToMapPixelPos_TopLeft(unit.Seen.tilePos) + PixelDiff(unit.Seen.IX, unit.Seen.IY);
	const PixelSize size = type.GetPixelSize();
	const float scale = Projection::DiamondHeight(Projection::CurrentWorldScale) / float(PixelTileSize.y);
	const int thick = std::max(2, static_cast<int>(2 * scale + 0.5f));
	std::vector<PixelPos> points;

	if (type.Building) {
		const int out = 3; // map pixels beyond the footprint: 4 screen pixels at 1.5x
		for (const PixelPos &corner : {PixelPos(-out, -out), PixelPos(size.x + out, -out),
		                               PixelPos(size.x + out, size.y + out), PixelPos(-out, size.y + out)}) {
			points.push_back(vp.MapToScreenPixelPos(topLeft + corner));
		}
	} else {
		PixelPos centre = vp.MapToScreenPixelPos(topLeft + size / 2);
		// a ship or flyer is marked at its shadow, as long as that stays on the tiles it occupies
		if (type.MoveType != EMovement::Land && type.ShadowSprite) {
			const PixelPos shadow = type.Offset + type.ShadowOffset;
			if (std::abs(shadow.x) / (scale * size.x) + std::abs(shadow.y) / (scale * size.y / 2) <= 1) {
				centre += shadow;
			}
		}
		points = GroundEllipse(centre, 22 * scale * type.TileWidth);
	}
	DrawGroundLine(color, points, thick);
}

/**
**  Show selection marker around a unit.
**
**  @param unit  Pointer to unit.
*/
void DrawUnitSelection(const CViewport &vp, const CUnit &unit)
{
	IntColor color;
	if (!SelectionColour(unit, color)) {
		return;
	}

	const CUnitType &type = *unit.Type;
	const PixelPos screenPos = vp.MapToScreenPixelPos(unit.GetMapPixelPosCenter());
	const int x = screenPos.x - type.BoxWidth / 2 - (type.Width - (type.Sprite ? type.Sprite->Width : 0)) / 2;
	const int y = screenPos.y - type.BoxHeight / 2 - (type.Height - (type.Sprite ? type.Sprite->Height : 0)) / 2;

	DrawSelection(color,
	              x + type.BoxOffset.x,
	              y + type.BoxOffset.y,
	              x + type.BoxOffset.x + type.BoxWidth,
	              y + type.BoxOffset.y + type.BoxHeight);
}

/**
**  Don't show selected units.
**
**  @param color  Color to draw, nothing in this case.
**  @param x1,y1  Coordinates of the top left corner.
**  @param x2,y2  Coordinates of the bottom right corner.
*/
void DrawSelectionNone(IntColor, int, int, int, int)
{
}

/**
**  Show selected units with circle.
**
**  @param color  Color to draw circle
**  @param x1,y1  Coordinates of the top left corner.
**  @param x2,y2  Coordinates of the bottom right corner.
*/
void DrawSelectionCircle(IntColor color, int x1, int y1, int x2, int y2)
{
	Video.DrawCircleClip(color, (x1 + x2) / 2, (y1 + y2) / 2,
						 std::min((x2 - x1) / 2, (y2 - y1) / 2) + 2);
}

/**
**  Show selected units with circle.
**
**  @param color  Color to draw and fill circle.
**  @param x1,y1  Coordinates of the top left corner.
**  @param x2,y2  Coordinates of the bottom right corner.
*/
void DrawSelectionCircleWithTrans(IntColor color, int x1, int y1, int x2, int y2)
{
	Video.FillTransCircleClip(color, (x1 + x2) / 2, (y1 + y2) / 2,
							  std::min((x2 - x1) / 2, (y2 - y1) / 2), 95);
	Video.DrawCircleClip(color, (x1 + x2) / 2, (y1 + y2) / 2,
						 std::min((x2 - x1) / 2, (y2 - y1) / 2));
}

/**
**  Draw selected rectangle around the unit.
**
**  @param color  Color to draw rectangle.
**  @param x1,y1  Coordinates of the top left corner.
**  @param x2,y2  Coordinates of the bottom right corner.
*/
void DrawSelectionRectangle(IntColor color, int x1, int y1, int x2, int y2)
{
	Video.DrawRectangleClip(color, x1, y1, x2 - x1, y2 - y1);
}

/**
**  Draw selected rectangle around the unit.
**
**  @param color  Color to draw and fill rectangle.
**  @param x1,y1  Coordinates of the top left corner.
**  @param x2,y2  Coordinates of the bottom right corner.
*/
void DrawSelectionRectangleWithTrans(IntColor color, int x1, int y1, int x2, int y2)
{
	Video.DrawRectangleClip(color, x1, y1, x2 - x1, y2 - y1);
	Video.FillTransRectangleClip(color, x1 + 1, y1 + 1,
								 x2 - x1 - 2, y2 - y1 - 2, 75);
}

/**
**  Draw selected corners around the unit.
**
**  @param color  Color to draw corners.
**  @param x1,y1  Coordinates of the top left corner.
**  @param x2,y2  Coordinates of the bottom right corner.
*/
void DrawSelectionCorners(IntColor color, int x1, int y1, int x2, int y2)
{
	const int CORNER_PIXELS = 6;

	Video.DrawVLineClip(color, x1, y1, CORNER_PIXELS);
	Video.DrawHLineClip(color, x1 + 1, y1, CORNER_PIXELS - 1);

	Video.DrawVLineClip(color, x2, y1, CORNER_PIXELS);
	Video.DrawHLineClip(color, x2 - CORNER_PIXELS + 1, y1, CORNER_PIXELS - 1);

	Video.DrawVLineClip(color, x1, y2 - CORNER_PIXELS + 1, CORNER_PIXELS);
	Video.DrawHLineClip(color, x1, y2, CORNER_PIXELS - 1);

	Video.DrawVLineClip(color, x2, y2 - CORNER_PIXELS + 1, CORNER_PIXELS);
	Video.DrawHLineClip(color, x2 - CORNER_PIXELS + 1, y2, CORNER_PIXELS - 1);
}

/**
**  Show selected units with ellipse. (Useful for fake-isometric views)
**
**  @param color  Color to draw circle
**  @param x1,y1  Coordinates of the top left corner.
**  @param x2,y2  Coordinates of the bottom right corner.
**  @param factor Stretch factor in horizontal direction
*/
static float DrawSelectionEllipseFactor = 0.0f;
void DrawSelectionEllipseFunc(IntColor color, int x1, int y1, int x2, int y2)
{
	float rx = (x2 - x1) / 2.0f;
	float ry = (y2 - y1) * DrawSelectionEllipseFactor / 2.0f;
	int xc = static_cast<int>(x1 + rx);
	int yc = static_cast<int>(y2 - ry);

	Video.DrawEllipseClip(color, xc, yc, static_cast<int>(rx), static_cast<int>(ry));
}
void (*DrawSelectionEllipse(float factor))(IntColor, int, int, int, int)
{
	DrawSelectionEllipseFactor = factor;
	return DrawSelectionEllipseFunc;
}

/**
**  Return the index of the sprite named SpriteName.
**
**  @param SpriteName    Name of the sprite.
**
**  @return              Index of the sprite. -1 if not found.
*/
int GetSpriteIndex(std::string_view SpriteName)
{
	for (unsigned int i = 0; i < DecoSprite.Name.size(); ++i) {
		if (SpriteName == DecoSprite.Name[i]) {
			return i;
		}
	}
	return -1;
}

/**
**  Define the sprite to show variables.
**
**  @param l    Lua_state
*/
static int CclDefineSprites(lua_State *l)
{
	const int args = lua_gettop(l);

	for (int i = 0; i < args; ++i) {
		Decoration deco;

		lua_pushnil(l);
		std::string_view name;// name of the current sprite.
		while (lua_next(l, i + 1)) {
			const std::string_view key = LuaToString(l, -2); // key name
			if (key == "Name") {
				name = LuaToString(l, -1);
			} else if (key == "File") {
				deco.File = LuaToString(l, -1);
			} else if (key == "Offset") {
				CclGetPos(l, &deco.HotPos);
			} else if (key == "Size") {
				CclGetPos(l, &deco.Width, &deco.Height);
			} else { // Error.
				LuaError(l, "incorrect field '%s' for the DefineSprite.", key.data());
			}
			lua_pop(l, 1); // pop the value;
		}
		if (name.empty()) {
			LuaError(l, "CclDefineSprites requires the Name flag for sprite.");
		}
		int index = GetSpriteIndex(name); // Index of the Sprite.
		if (index == -1) { // new sprite.
			index = DecoSprite.SpriteArray.size();
			DecoSprite.Name.push_back(std::string{name});
			DecoSprite.SpriteArray.push_back(deco);
		} else {
			DecoSprite.SpriteArray[index].File.clear();
			DecoSprite.SpriteArray[index] = deco;
		}
		// Now verify validity.
		if (DecoSprite.SpriteArray[index].File.empty()) {
			LuaError(l, "CclDefineSprites requires the File flag for sprite.");
		}
		// FIXME check if file is valid with good size ?
	}
	return 0;
}

/**
**  Register CCL features for decorations.
*/
void DecorationCclRegister()
{
	DecoSprite.Name.clear();
	DecoSprite.SpriteArray.clear();

	lua_register(Lua, "DefineSprites", CclDefineSprites);
}

/**
**  Load decoration.
*/
void LoadDecorations()
{
	for (Decoration& deco : DecoSprite.SpriteArray) {
		ShowLoadProgress(_("Decorations '%s'"), deco.File.c_str());
		deco.Sprite = CGraphic::New(deco.File, deco.Width, deco.Height);
		deco.Sprite->Load();
	}
}

/**
**  Clean decorations.
*/
void CleanDecorations()
{
	DecoSprite.SpriteArray.clear();
	DecoSprite.Name.clear();
}

/**
 * @brief Check if this decoration defines a condition on boolean flags and if so, if that condition matches.
 *
 * @param type the unit type to check against
 * @return true if the decoration has a condition on a boolean variable and that condition matches, false otherwise
 */
bool CDecoVar::BoolFlagMatches(const CUnitType &type) const
{
	if (BoolFlag != -1) {
		return type.BoolFlag[BoolFlag].value != BoolFlagInvert;
	} else {
		return false;
	}
}

/**
**  Draw bar for variables.
**
**  @param x       X screen pixel position
**  @param y       Y screen pixel position
**  @param unit    Unit pointer
**  @todo fix color configuration.
*/
void CDecoVarBar::Draw(int x, int y,
					   const CUnitType &type, const CVariable &var) const
{
	Assert(var.Max);

	int percentage = var.Value * 100 / var.Max;
	if (MinValue > percentage || MaxValue < percentage) {
		return;
	}

	int height = this->Height;
	if (height == 0) { // Default value
		height = type.BoxHeight; // Better size ? {,Box, Tile}
	}
	int width = this->Width;
	if (width == 0) { // Default value
		width = type.BoxWidth; // Better size ? {,Box, Tile}
	}
	int h;
	int w;
	if (this->IsVertical)  { // Vertical
		w = width;
		h = var.Value * height / var.Max;
		if (Invert) {
			h = height - h;
		}
	} else {
		w = var.Value * width / var.Max;
		if (Invert) {
			w = width - w;
		}
		h = height;
	}
	if (this->IsCenteredInX) {
		x -= w / 2;
	}
	if (this->IsCenteredInY) {
		y -= h / 2;
	}

	char b = this->BorderSize; // BorderSize.
	// Could depend of (value / max)
	int f = var.Value * 100 / var.Max;
	IntColor bcolor = ColorBlack; // Deco->Data.Bar.BColor  // Border color.
	IntColor color = f > 50 ? (f > 75 ? ColorGreen : ColorYellow) : (f > 25 ? ColorOrange : ColorRed);// inside color.
	// Deco->Data.Bar.Color
	if (b) {
		if (this->ShowFullBackground) {
			Video.FillRectangleClip(bcolor, x - b, y - b, 2 * b + width, 2 * b + height);
		} else {
			if (this->SEToNW) {
				Video.FillRectangleClip(bcolor, x - b - w + width, y - b - h + height,
										2 * b + w, 2 * b + h);
			} else {
				Video.FillRectangleClip(bcolor, x - b, y - b, 2 * b + w, 2 * b + h);
			}
		}
	}
	if (this->SEToNW) {
		Video.FillRectangleClip(color, x - w + width, y - h + height, w, h);
	} else {
		Video.FillRectangleClip(color, x, y, w, h);
	}
}

/**
**  Draw bar for variables.
**
**  @param x       X screen pixel position
**  @param y       Y screen pixel position
**  @param unit    Unit pointer
**  @todo fix color configuration.
*/
void CDecoVarFrame::Draw(int x, int y,
					   const CUnitType &type, const CVariable &var) const
{
	Assert(var.Max);

	int height = type.BoxHeight - 2;
	int width = type.BoxWidth - 2;
	int thickness = this->Thickness;

	Uint32 color = IndexToColor(this->ColorIndex);
	// always keep it between a 2/5 and 4/5 visible
	unsigned char alpha = (var.Value * 51 / var.Max + 51) * 2;

	Video.FillTransRectangleClip(color, x + 1, y + 1, width, thickness, alpha);
	Video.FillTransRectangleClip(color, x + 1, y + 1 + thickness, thickness, height - thickness, alpha);
	Video.FillTransRectangleClip(color, x + 1 + width - thickness, y + 1 + thickness, thickness, height - thickness, alpha);
	Video.FillTransRectangleClip(color, x + 1 + thickness, y + 1 + height - thickness, width - 2 * thickness, thickness, alpha);
}

/**
**  Print variable values (and max....).
**
**  @param x       X screen pixel position
**  @param y       Y screen pixel position
**  @param unit    Unit pointer
**  @todo fix font/color configuration.
*/
void CDecoVarText::Draw(int x, int y, const CUnitType &/*type*/, const CVariable &var) const
{
	if (this->IsCenteredInX) {
		x -= 2; // GetGameFont()->Width(buf) / 2, with buf = str(Value)
	}
	if (this->IsCenteredInY) {
		y -= this->Font->Height() / 2;
	}
	CLabel(*this->Font).DrawClip(x, y, var.Value);
}

/**
**  Draw a sprite with is like a bar (several stages)
**
**  @param x       X screen pixel position
**  @param y       Y screen pixel position
**  @param unit    Unit pointer
**  @todo fix sprite configuration.
*/
void CDecoVarSpriteBar::Draw(int x, int y, const CUnitType &/*type*/, const CVariable &var) const
{
	Assert(var.Max);
	Assert(this->NSprite != -1);

	Decoration &decosprite = DecoSprite.SpriteArray[(int)this->NSprite];
	CGraphic &sprite = *decosprite.Sprite;
	x += decosprite.HotPos.x; // in addition of Offset.x... Useful ?
	y += decosprite.HotPos.y; // in addition of Offset.y... Useful ?

	int n = sprite.NumFrames - 1; // frame of the sprite to show.
	n -= (n * var.Value) / var.Max;

	if (this->IsCenteredInX) {
		x -= sprite.Width / 2;
	}
	if (this->IsCenteredInY) {
		y -= sprite.Height / 2;
	}
	sprite.DrawFrameClip(n, x, y);
}

/**
**  Draw a static sprite.
**
**  @param x       X screen pixel position
**  @param y       Y screen pixel position
**  @param unit    Unit pointer
**
**  @todo fix sprite configuration configuration.
*/
void CDecoVarStaticSprite::Draw(int x, int y, const CUnitType &/*type*/, const CVariable &var) const
{
	Decoration &decosprite = DecoSprite.SpriteArray[(int)this->NSprite];
	CGraphic &sprite = *decosprite.Sprite;

	x += decosprite.HotPos.x; // in addition of Offset.x... Useful ?
	y += decosprite.HotPos.y; // in addition of Offset.y... Useful ?
	if (this->IsCenteredInX) {
		x -= sprite.Width / 2;
	}
	if (this->IsCenteredInY) {
		y -= sprite.Height / 2;
	}
	if (this->FadeValue && var.Value < this->FadeValue) {
		int alpha = var.Value * 255 / this->FadeValue;
		sprite.DrawFrameClipTrans(this->n, x, y, alpha);
	} else {
		sprite.DrawFrameClip(this->n, x, y);
	}
}

/**
**  Draw an animated sprite.
**
**  @param x       X screen pixel position
**  @param y       Y screen pixel position
**  @param unit    Unit pointer
**
**  @todo fix sprite configuration configuration.
*/
void CDecoVarAnimatedSprite::Draw(int x, int y, const CUnitType &/*type*/, const CVariable &var) const
{
	Decoration &decosprite = DecoSprite.SpriteArray[(int)this->NSprite];
	CGraphic &sprite = *decosprite.Sprite;

	x += decosprite.HotPos.x; // in addition of Offset.x... Useful ?
	y += decosprite.HotPos.y; // in addition of Offset.y... Useful ?
	if (this->IsCenteredInX) {
		x -= sprite.Width / 2;
	}
	if (this->IsCenteredInY) {
		y -= sprite.Height / 2;
	}
	sprite.DrawFrameClip(this->n / this->WaitFrames, x, y);
	if (this->lastFrame != (char)GameCycle) {
		const_cast<CDecoVarAnimatedSprite*>(this)->lastFrame = (char)GameCycle;
		const_cast<CDecoVarAnimatedSprite*>(this)->n = (this->n + 1) % (sprite.NumFrames * this->WaitFrames);
	}
}

/**
**  Draw decoration (invis, for the unit.)
**
**  @param unit       Pointer to the unit.
**  @param type       Type of the unit.
**  @param screenPos  Screen position of the unit.
*/
static void DrawDecoration(const CUnit &unit, const CUnitType &type, const PixelPos &screenPos)
{
	int x = screenPos.x;
	int y = screenPos.y;
#ifdef DEBUG
	// Show the number of references.
	if (EnableDebugPrint) {
		CLabel(GetGameFont()).DrawClip(x + 1, y + 1, unit.Refs);
	}
#endif

	UpdateUnitVariables(const_cast<CUnit &>(unit));
	// Now show decoration for each variable.
	for (const auto &decoVarPtr : UnitTypeVar.DecoVar) {
		const CDecoVar &var = *decoVarPtr;
		const int value = unit.Variable[var.Index].Value;
		const int max = unit.Variable[var.Index].Max;
		Assert(value <= max);

		if (!((value == 0 && !var.ShowWhenNull) || (value == max && !var.ShowWhenMax)
			  || (var.HideHalf && value != 0 && value != max)
			  || (!var.ShowIfNotEnable && !unit.Variable[var.Index].Enable)
			  || (var.ShowOnlySelected && !unit.Selected)
			  || (unit.Player->Type == PlayerTypes::PlayerNeutral && var.HideNeutral)
			  || (ThisPlayer->IsEnemy(unit) && !var.ShowOpponent)
			  || (ThisPlayer->IsAllied(unit) && (unit.Player != ThisPlayer) && var.HideAllied)
			  || var.BoolFlagMatches(type)
			  || max == 0)) {
			var.Draw(
				x + var.Offset.x + var.OffsetPercent.x * unit.Type->TileWidth * PixelTileSize.x / 100,
				y + var.Offset.y + var.OffsetPercent.y * unit.Type->TileHeight * PixelTileSize.y / 100,
				type, unit.Variable[var.Index]);
		}
	}

	// Draw group number
	if (Preference.ShowOrders && unit.Selected && unit.GroupId != 0
#ifndef DEBUG
		&& unit.Player == ThisPlayer
#endif
	   ) {
		int groupId = 0;

		if (unit.Player->AiEnabled) {
			groupId = unit.GroupId - 1;
		} else {
			for (groupId = 0; !(unit.GroupId & (1 << groupId)); ++groupId) {
			}
		}
		const int width = GetGameFont().Width(groupId);
		x += (unit.Type->TileWidth * PixelTileSize.x + unit.Type->BoxWidth) / 2 - width;
		const int height = GetGameFont().Height();
		y += (unit.Type->TileHeight * PixelTileSize.y + unit.Type->BoxHeight) / 2 - height;
		CLabel(GetGameFont()).DrawClip(x, y, groupId);
	}
}

/**
**  Draw unit's shadow.
**
**  @param type   Pointer to the unit type.
**  @param frame  Frame number
**  @param screenPos  Screen position of the unit.
**
**  @todo FIXME: combine new shadow code with old shadow code.
*/
void DrawShadow(const CUnitType &type, int frame, const PixelPos &screenPos, char zDisplacement)
{
	// Draw normal shadow sprite if available
	if (!type.ShadowSprite) {
		return;
	}
	IsoOverlay::NoteFallback(type.ShadowSprite.get()); // shadows have no replacement yet (R13)
	PixelPos pos = screenPos;
	pos.x -= (type.ShadowWidth - type.TileWidth * PixelTileSize.x) / 2;
	pos.y -= (type.ShadowHeight - type.TileHeight * PixelTileSize.y) / 2;
	pos += type.Offset + type.ShadowOffset;
	pos.y -= 2 * zDisplacement;

	if (!type.ShadowSpriteFrame) {
		// the shadow is a full unit shadow
		if (type.Flip) {
			if (frame < 0) {
				type.ShadowSprite->DrawFrameClipX(-frame - 1, pos.x, pos.y);
			} else {
				type.ShadowSprite->DrawFrameClip(frame, pos.x, pos.y);
			}
		} else {
			int row = type.NumDirections / 2 + 1;
			if (frame < 0) {
				frame = ((-frame - 1) / row) * type.NumDirections + type.NumDirections - (-frame - 1) % row;
			} else {
				frame = (frame / row) * type.NumDirections + frame % row;
			}
			type.ShadowSprite->DrawFrameClip(frame, pos.x, pos.y);
		}
	} else {
		// the shadow is a simple sprite without directions, like in WC2
		type.ShadowSprite->DrawFrameClip(type.ShadowSpriteFrame - 1, pos.x, pos.y);
	}
}


/**
**  Show the current order of a unit.
**
**  @param unit  Pointer to the unit.
*/
void ShowOrder(const CUnit &unit)
{
	if (unit.Destroyed || unit.Removed) {
		return;
	}
#ifndef DEBUG
	if (!ThisPlayer->IsAllied(unit) && unit.Player != ThisPlayer) {
		return;
	}
#endif
	// Get current position
	const PixelPos mapPos = unit.GetMapPixelPosCenter();
	PixelPos screenStartPos = CurrentViewport->MapToScreenPixelPos(mapPos);
	const bool flushed = unit.Orders[0]->Finished;

	// If the current order is cancelled show the next one
	COrder *order = unit.Orders.size() > 1 && flushed ? unit.Orders[1].get() : unit.Orders[0].get();
	PixelPos screenPos = order->Show(*CurrentViewport, screenStartPos);
	// Show the rest of the orders
	for (size_t i = 1 + (flushed ? 1 : 0); i < unit.Orders.size(); ++i) {
		screenPos = unit.Orders[i]->Show(*CurrentViewport, screenPos);
	}

	// Show order for new trained units
	if (unit.NewOrder) {
		unit.NewOrder->Show(*CurrentViewport, screenStartPos);
	}
}

/**
**  Draw additional informations of a unit.
**
**  @param unit  Unit pointer of drawn unit.
**  @param type  Unit-type pointer.
**  @param screenPos  screen pixel (top left) position of unit.
**
**  @todo FIXME: The different styles should become a function call.
*/
static void DrawInformations(const CUnit &unit, const CUnitType &type, const PixelPos &screenPos)
{
#if 0 && DEBUG // This is for showing vis counts and refs.
	char buf[10];
	snprintf(buf,
	         sizeof(buf),
	         "%d%c%c%d",
	         unit.VisCount[ThisPlayer->Index],
	         unit.Seen.ByPlayer & (1 << ThisPlayer->Index) ? 'Y' : 'N',
	         unit.Seen.Destroyed & (1 << ThisPlayer->Index) ? 'Y' : 'N',
	         unit.Refs);
	CLabel(GetSmallFont()).Draw(screenPos.x + 10, screenPos.y + 10, buf);
#endif

	const CUnitStats &stats = *unit.Stats;

	// For debug draw sight, react and attack range!
	if (IsOnlySelected(unit)) {
		const PixelPos center(screenPos + type.GetPixelSize() / 2);

		if (Preference.ShowSightRange) {
			const int value = stats.Variables[SIGHTRANGE_INDEX].Max;
			const int radius = value * PixelTileSize.x + (type.TileWidth - 1) * PixelTileSize.x / 2;

			if (value) {
				// Radius -1 so you can see all ranges
				Video.DrawCircleClip(ColorGreen, center.x, center.y, radius - 1);
			}
		}
		if (type.CanAttack) {
			if (Preference.ShowReactionRange) {
				const int value = (unit.Player->Type == PlayerTypes::PlayerPerson) ? type.ReactRangePerson : type.ReactRangeComputer;
				const int radius = value * PixelTileSize.x + (type.TileWidth - 1) * PixelTileSize.x / 2;

				if (value) {
					Video.DrawCircleClip(ColorBlue, center.x, center.y, radius);
				}
			}
			if (Preference.ShowAttackRange) {
				const int value = stats.Variables[ATTACKRANGE_INDEX].Max;
				const int radius = value * PixelTileSize.x + (type.TileWidth - 1) * PixelTileSize.x / 2;

				if (value) {
					// Radius +1 so you can see all ranges
					Video.DrawCircleClip(ColorGreen, center.x, center.y, radius - 1);
				}
			}
		}
	}

	// FIXME: johns: ugly check here, should be removed!
	if (unit.CurrentAction() != UnitAction::Die && (unit.IsVisible(*ThisPlayer) || ReplayRevealMap)) {
		PixelPos offsetPos(screenPos);
		if (unit.tilePos.y == Map.Info.MapHeight-1)
			offsetPos.y -= 2;
		DrawDecoration(unit, type, offsetPos);
	}
}

/**
**  A-4.G: the picture of a frame step that plays now. The frame's wait is split over the sheet steps declared for it
**  (Variant::Poses): elapsed of total cycles, counted from the frame step through the waits before the current one.
**  Read only: nothing is saved, sent or hashed. Without a declaration, or outside the isometric view, the frame is kept.
**
**  @param unit   The live unit.
**  @param type   Its type.
**  @param frame  The frame to draw, after the facing (D4).
**  @return       The frame to draw.
*/
static int IsoPoseFrame(const CUnit &unit, const CUnitType &type, int frame)
{
	if (Projection::CurrentViewMode != Projection::ViewMode::Iso || type.Building || !IsoOverlay::IsActive()
		|| unit.Anim.CurrAnim == nullptr) {
		return frame;
	}
	if (type.Animations == nullptr) {
		return frame;
	}
	const IsoOverlay::Variant *variant = IsoOverlay::Find(type.Sprite.get());
	if (variant == nullptr) {
		return frame;
	}
	// MOV stage 1: the in-between lists belong to the walk only. Standing,
	// attack recovery and every other animation keep their raw frames.
	IsoPoseQuery query;
	query.currAnim = unit.Anim.CurrAnim;
	query.moveAnim = &type.Animations->Move;
	query.stillAnim = &type.Animations->Still;
	query.anim = unit.Anim.Anim;
	query.wait = static_cast<int>(unit.Anim.Wait);
	query.drawnFrame = frame;
	query.building = type.Building;
	query.overlayActive = IsoOverlay::IsActive();
	query.isoView = Projection::CurrentViewMode == Projection::ViewMode::Iso;
	query.poses = &variant->Poses;
	// walking takes the move cost of the field, as the animation was shown with it (action_move.cpp);
	// every other animation keeps the plain scale 8
	const int scale = unit.Anim.CurrAnim == &type.Animations->Move ? Map.Field(unit.Offset)->getMoveCost() : 8;
	query.cyclesOf = [&unit, scale](const CAnimation_Wait &w) { return w.Cycles(unit, scale); };
	const std::optional<int> picture = IsoPosePicture(query);
	return picture ? *picture : frame;
}

/**
**  MOV stage 2: the map-space offset a walking figure is drawn behind its
**  real position, so one move is spread over its wait. Read only: no IX/IY,
**  getter, seen state, timing or scheduler change. Zero unless the iso view
**  shows a live, non-building unit mid-wait of its Move animation with plain
**  operands and a known step direction.
*/
PixelDiff IsoMoveVisualLag(const CUnit &unit)
{
	if (Projection::CurrentViewMode != Projection::ViewMode::Iso || unit.Type->Building
	    || unit.Anim.CurrAnim == nullptr || unit.Type->Animations == nullptr
	    || unit.Anim.CurrAnim != &unit.Type->Animations->Move || unit.Anim.Wait <= 0
	    || unit.pathFinderData == nullptr) {
		return PixelDiff(0, 0);
	}
	const PathFinderOutput &path = unit.pathFinderData->output;
	// bound the stored path before indexing: a corrupt or loaded length never reads outside Path
	if (path.Length == 0 || path.Length > PathFinderOutput::MAX_PATH_LENGTH) {
		return PixelDiff(0, 0);
	}
	// only an active step direction lags: 8 is the stationary (0, 0) heading
	const int direction = path.Path[path.Length - 1];
	if (direction < 0 || direction >= 8) {
		return PixelDiff(0, 0);
	}
	const int scale = Map.Field(unit.Offset)->getMoveCost();
	const auto lag = IsoMoveLag(*unit.Anim.CurrAnim, unit.Anim.Anim, static_cast<int>(unit.Anim.Wait),
	                            [&unit, scale](const CAnimation_Wait &w) { return w.Cycles(unit, scale); });
	if (!lag || *lag == 0) {
		return PixelDiff(0, 0);
	}
	return PixelDiff(-Heading2X[direction] * *lag, -Heading2Y[direction] * *lag);
}

/**
**  The isometric replacement for a building under construction: the building's own construction sheet (one frame for
**  each entry), else the replacement of the sheet the entry names (the shared site, or the building's picture).
**
**  @return  The picture for DrawUnitType and its frame, or nullptr: draw the original.
*/
static CPlayerColorGraphic *IsoConstructionPicture(const CUnitType &type, const CConstructionFrame &cframe, int &frame)
{
	if (Projection::CurrentViewMode != Projection::ViewMode::Iso) {
		return nullptr;
	}
	const IsoOverlay::Variant *building = IsoOverlay::Find(type.Sprite.get());
	if (building != nullptr && building->Build != nullptr) {
		const auto entry = static_cast<int>(&cframe - type.Construction->Frames.data());
		if (entry < building->Build->NumFrames) {
			frame = entry;
			return building->Build.get();
		}
	}
	if (cframe.File == ConstructionFileType::Construction) {
		CPlayerColorGraphic *site = type.Construction->Sprite.get();
		return IsoOverlay::Find(site) != nullptr ? site : nullptr;
	}
	return building != nullptr ? type.Sprite.get() : nullptr;
}

/**
**  The damaged replacement of a finished building, by the same health percentages as its fire (below 75 and 50), or
**  nullptr. Read at draw time and only for a building the local player sees: a remembered one stays intact.
*/
static CPlayerColorGraphic *IsoDamagedPicture(const CUnit &unit, const CUnitType &type, bool visible)
{
	if (Projection::CurrentViewMode != Projection::ViewMode::Iso || !type.Building || !visible
		|| unit.Variable[HP_INDEX].Max == 0) {
		return nullptr;
	}
	const IsoOverlay::Variant *variant = IsoOverlay::Find(type.Sprite.get());
	if (variant == nullptr) {
		return nullptr;
	}
	const int percent = (100 * unit.Variable[HP_INDEX].Value) / unit.Variable[HP_INDEX].Max;
	if (percent < 50 && variant->Damaged2 != nullptr) {
		return variant->Damaged2.get();
	}
	return percent < 75 ? variant->Damaged1.get() : nullptr;
}

/**
**  Draw construction shadow.
**
**  @param unit    Unit pointer.
**  @param cframe  Construction frame
**  @param frame   Frame number to draw.
**  @param screenPos  screen (top left) position of the unit.
*/
static void DrawConstructionShadow(const CUnitType &type, const CConstructionFrame &cframe,
								   int frame, const PixelPos &screenPos)
{
	PixelPos pos = screenPos;
	if (cframe.File == ConstructionFileType::Construction) {
		if (type.Construction->ShadowSprite) {
			pos.x -= (type.Construction->Width - type.TileWidth * PixelTileSize.x) / 2;
			pos.y -= (type.Construction->Height - type.TileHeight * PixelTileSize.y) / 2;
			pos += type.Offset;
			if (frame < 0) {
				type.Construction->ShadowSprite->DrawFrameClipX(-frame - 1, pos.x, pos.y);
			} else {
				type.Construction->ShadowSprite->DrawFrameClip(frame, pos.x, pos.y);
			}
		}
	} else {
		if (type.ShadowSprite) {
			pos.x -= (type.ShadowWidth - type.TileWidth * PixelTileSize.x) / 2;
			pos.y -= (type.ShadowHeight - type.TileHeight * PixelTileSize.y) / 2;
			pos += type.ShadowOffset + type.Offset;
			if (frame < 0) {
				type.ShadowSprite->DrawFrameClipX(-frame - 1, pos.x, pos.y);
			} else {
				type.ShadowSprite->DrawFrameClip(frame, pos.x, pos.y);
			}
		}
	}
}

/**
**  Draw construction.
**
**  @param unit    Unit pointer.
**  @param cframe  Construction frame to draw.
**  @param type    Unit type.
**  @param frame   Frame number.
**  @param screenPos  screen (top left) position of the unit.
*/
static void DrawConstruction(const int player, const CConstructionFrame &cframe,
							 const CUnitType &type, int frame, const PixelPos &screenPos)
{
	PixelPos pos = screenPos;
	if (cframe.File == ConstructionFileType::Construction) {
		CConstruction &construction = *type.Construction;
		IsoOverlay::NoteFallback(construction.Sprite.get());
		pos.x -= construction.Width / 2;
		pos.y -= construction.Height / 2;
#ifdef DYNAMIC_LOAD
		if (!construction.Sprite) {
			construction.Load(true);
		}
#endif
		if (frame < 0) {
			construction.Sprite->DrawPlayerColorFrameClipX(player, -frame - 1, pos.x, pos.y);
		} else {
			construction.Sprite->DrawPlayerColorFrameClip(player, frame, pos.x, pos.y);
		}
	} else {
		pos += type.Offset;
		pos.x -= type.Width / 2;
		pos.y -= type.Height / 2;
		if (frame < 0) {
			frame = -frame - 1;
		}
		type.Sprite->DrawPlayerColorFrameClip(player, frame, pos.x, pos.y);
	}
}

/**
**  Units on map:
*/

/**
**  Draw unit on map.
*/
/// Draw anchor (see unit.h). Iso: the projected footprint centre minus half the footprint, so the sprite is centred on its footprint.
PixelPos UnitScreenAnchor(const CViewport &vp, PixelPos topLeftMap, PixelSize footprint)
{
	if (Projection::CurrentViewMode == Projection::ViewMode::Iso) {
		const PixelPos centre(topLeftMap.x + footprint.x / 2, topLeftMap.y + footprint.y / 2);
		const PixelPos c = vp.MapToScreenPixelPos(centre);
		return PixelPos(c.x - footprint.x / 2, c.y - footprint.y / 2);
	}
	return vp.MapToScreenPixelPos(topLeftMap);
}

void CUnit::Draw(const CViewport &vp) const
{
	DrawList::SetCurrentUnit(this);
	struct ResetCurrentUnit {
		~ResetCurrentUnit() { DrawList::SetCurrentUnit(nullptr); }
	} reset;

	int frame;
	int state;
	int constructed;
	const CConstructionFrame *cframe;
	const CUnitType *type;

	if (this->Destroyed || this->Container || this->Type->BoolFlag[REVEALER_INDEX].value) { // Revealers are not drawn
		return;
	}
	/// TODO: change ThisPlayer to currently rendered player/players #RenderTargets
	bool IsVisible = this->IsVisible(*ThisPlayer);

	// Those should have been filtered. Check doesn't make sense with ReplayRevealMap
	Assert(ReplayRevealMap || this->Type->BoolFlag[VISIBLEUNDERFOG_INDEX].value || IsVisible);

	int player = this->RescuedFrom ? this->RescuedFrom->Index : this->Player->Index;
	UnitAction action = this->CurrentAction();
	PixelPos screenPos;
	const bool live = ReplayRevealMap || IsVisible || this->Seen.Type == nullptr;
	if (live) {
		// MOV stage 2: the drawn figure spreads its move over the wait; the seen branch never lags.
		screenPos = UnitScreenAnchor(vp, this->GetMapPixelPosTopLeft() + IsoMoveVisualLag(*this), this->Type->GetPixelSize());
		type = this->Type;
		frame = this->Frame;
		state = (action == UnitAction::Built) | ((action == UnitAction::UpgradeTo) << 1);
		constructed = this->Constructed;
		// Reset Type to the type being upgraded to
		if (action == UnitAction::UpgradeTo) {
			const COrder_UpgradeTo &order = *static_cast<COrder_UpgradeTo *>(this->CurrentOrder());

			type = &order.GetUnitType();
		}

		if (this->CurrentAction() == UnitAction::Built) {
			COrder_Built &order = *static_cast<COrder_Built *>(this->CurrentOrder());

			cframe = &type->Construction->Frames[order.GetFrameIndex()];
		} else {
			cframe = nullptr;
		}
	} else {
		// R6: the remembered sub-tile offset (IX, IY) is map space. Project it with the tile, never add it to the screen.
		screenPos = UnitScreenAnchor(vp, Map.TilePosToMapPixelPos_TopLeft(this->Seen.tilePos) + PixelDiff(this->Seen.IX, this->Seen.IY), this->Seen.Type->GetPixelSize());
		frame = this->Seen.Frame;
		type = this->Seen.Type;
		constructed = this->Seen.Constructed;
		state = this->Seen.State;
		cframe = this->Seen.CFrame != -1 && type->Construction ? &type->Construction->Frames[this->Seen.CFrame] : nullptr;
	}

#ifdef DYNAMIC_LOAD
	if (!type->Sprite) {
		LoadUnitTypeSprite(*(CUnitType*)type);
	}
#endif

	if (!IsVisible && frame == UnitNotSeen) {
		ErrorPrint("FIXME: Something is wrong, unit %d not seen but drawn time %lu?.\n",
		           UnitNumber(*this),
		           GameCycle);
		return;
	}
	if (Projection::CurrentViewMode == Projection::ViewMode::Iso && !type->Building) {
		frame = Projection::IsoFacingFrame(frame, type->NumDirections); // D4: only the drawing turns
	}
	if (live) {
		frame = IsoPoseFrame(*this, *type, frame); // A-4.G: the in-between picture of the current wait
	}


	int buildFrame = frame;
	CPlayerColorGraphic *buildPicture = state == 1 && constructed && cframe
	                                    ? IsoConstructionPicture(*type, *cframe, buildFrame) : nullptr;
	// a replacement building picture carries its own shadow: never the original's under it
	const bool newArt = buildPicture != nullptr
	                    || (type->Building && Projection::CurrentViewMode == Projection::ViewMode::Iso
	                        && !(state == 1 && constructed && cframe) && IsoOverlay::Find(type->Sprite.get()) != nullptr);

	if (newArt) {
		// nothing
	} else if (state == 1 && constructed && cframe) {
		DrawConstructionShadow(*type, *cframe, frame, screenPos);
	} else {
		if (action != UnitAction::Die) {
			if (this->ZDisplaced) {
				DrawShadow(*type, frame, screenPos, this->IY);
			} else {
				DrawShadow(*type, frame, screenPos);
			}
		}
	}

	//
	// Show that the unit is selected
	//
	if (!UsesGroundMarks()) {
		DrawUnitSelection(vp, *this);
	}

	//
	// Adjust sprite for Harvesters.
	//
	auto sprite = type->Sprite;
	if (type->BoolFlag[HARVESTER_INDEX].value && this->CurrentResource) {
		const auto &resinfo = type->ResInfo[this->CurrentResource];
		if (this->ResourcesHeld) {
			if (resinfo->SpriteWhenLoaded) {
				sprite = resinfo->SpriteWhenLoaded;
			}
		} else {
			if (resinfo->SpriteWhenEmpty) {
				sprite = resinfo->SpriteWhenEmpty;
			}
		}
	} else if (type->AltSprite && this->Variable[HP_INDEX].Value < (this->Variable[HP_INDEX].Max >> 1)) {
		// TODO: (timfel) do we need more configurability? This at least is pretty fast to check
		sprite = type->AltSprite;
	}

	//
	// Now draw!
	// Buildings under construction/upgrade/ready.
	//
	if (state == 1) {
		if (buildPicture != nullptr) {
			DrawUnitType(*type, buildPicture, GameSettings.Presets[player].PlayerColor, buildFrame, screenPos);
		} else if (constructed && cframe) {
			const PixelPos pos(screenPos + (type->GetPixelSize()) / 2);
			DrawConstruction(GameSettings.Presets[player].PlayerColor, *cframe, *type, frame, pos);
		} else {
			DrawUnitType(*type, sprite.get(), GameSettings.Presets[player].PlayerColor, frame, screenPos);
		}
		//
		// Draw the future unit type, if upgrading to it.
		//
	} else {
		CPlayerColorGraphic *damaged = state == 0 && action != UnitAction::Die
		                               ? IsoDamagedPicture(*this, *type, IsVisible || ReplayRevealMap) : nullptr;
		DrawUnitType(*type, damaged != nullptr ? damaged : sprite.get(),
		             Colors < 0 ? GameSettings.Presets[player].PlayerColor : Colors, damaged != nullptr ? 0 : frame, screenPos);
	}

	// Unit's extras not fully supported.. need to be decorations themselves.
	DrawInformations(*this, *type, screenPos);
}

/**
**  Compare what order 2 units should be drawn on the map
**
**  @param c1  First Unit to compare (*Unit)
**  @param c2  Second Unit to compare (*Unit)
**
*/
static inline bool DrawLevelCompare(const CUnit *c1, const CUnit *c2)
{
	int drawlevel1 = c1->GetDrawLevel();
	int drawlevel2 = c2->GetDrawLevel();

	if (drawlevel1 == drawlevel2) {
		// diffpos compares unit's Y positions (bottom of sprite) on the map
		// and uses X position in case Y positions are equal.
		const int pos1 = (c1->tilePos.y + c1->Type->TileHeight - 1) * PixelTileSize.y + c1->IY;
		const int pos2 = (c2->tilePos.y + c2->Type->TileHeight - 1) * PixelTileSize.y + c2->IY;
		return pos1 == pos2 ?
			   (c1->tilePos.x != c2->tilePos.x ? c1->tilePos.x < c2->tilePos.x : UnitNumber(*c1) < UnitNumber(*c2)) : pos1 < pos2;
	} else {
		return drawlevel1 < drawlevel2;
	}
}

/**
**  Find all units to draw in viewport.
**
**  @param vp     Viewport to be drawn.
**  @return Table of units to return in sorted order
**
*/
/**
** R7 (D6, Iso): order units for drawing by footprint. Base order is draw level then unit number; inside each draw level
** band the footprint relations (Projection::FootprintOrder) are topologically sorted, ties broken by the base order.
** A cycle (possible with three overlapping footprints) keeps the remaining units in base order.
*/
/// R7 (D7, Iso): is this unit drawn from what the player sees now (true), or from its remembered state (false), as Draw decides.
static bool IsoUsesLiveState(const CUnit &unit)
{
	return ReplayRevealMap || unit.IsVisible(*ThisPlayer) || unit.Seen.Type == nullptr;
}

/// R7 (D7, Iso): the unit's band, from its live state, or from its remembered type when Draw would draw it from memory.
static int IsoEffectiveLevel(const CUnit &unit)
{
	if (IsoUsesLiveState(unit)) {
		return Projection::IsoBandLevel(unit.GetDrawLevel(), unit.Type->DrawLevel,
		                                unit.CurrentAction() == UnitAction::Die, unit.Type->MoveType == EMovement::Fly);
	}
	return Projection::IsoBandLevel(unit.Seen.Type->DrawLevel, unit.Seen.Type->DrawLevel, false, false);
}

/// R7 (D6, Iso): the unit's footprint in map pixels, from its sub-tile position (IX, IY), so a moving unit is ordered where it is.
Projection::Footprint IsoFootprint(const CUnit &unit)
{
	const bool live = IsoUsesLiveState(unit);
	const Vec2i tile = live ? unit.tilePos : unit.Seen.tilePos;
	const int ix = live ? unit.IX : unit.Seen.IX;
	const int iy = live ? unit.IY : unit.Seen.IY;
	const CUnitType *type = live ? unit.Type : unit.Seen.Type;
	PixelDiff lag(0, 0);
	if (live) {
		lag = IsoMoveVisualLag(unit); // the footprint orders the figure where it is drawn
	}
	const int x0 = tile.x * PixelTileSize.x + ix + lag.x;
	const int y0 = tile.y * PixelTileSize.y + iy + lag.y;
	return Projection::Footprint{x0, y0, x0 + type->TileWidth * PixelTileSize.x, y0 + type->TileHeight * PixelTileSize.y};
}

int UnitDrawLevelForView(const CUnit &unit)
{
	return Projection::CurrentViewMode == Projection::ViewMode::Iso ? IsoEffectiveLevel(unit) : unit.GetDrawLevel();
}

static void SortIsoByFootprint(std::vector<CUnit *> &units)
{
	Projection::SortIsoByFootprint(
		units, [](const CUnit *u) { return IsoEffectiveLevel(*u); }, [](const CUnit *u) { return UnitNumber(*u); },
		[](const CUnit *u) { return IsoFootprint(*u); });
}

std::vector<CUnit *> FindAndSortUnits(const CViewport &vp)
{
	if (Projection::CurrentViewMode == Projection::ViewMode::Iso) {
		// R2: candidate tiles come from the four projected screen corners (plus a margin for tall sprites), then each
		// unit is tested in screen space against the viewport. The Classic map-rectangle test does not apply in Iso.
		const PixelPos corners[4] = {vp.TopLeftPos, PixelPos(vp.BottomRightPos.x, vp.TopLeftPos.y),
		                             PixelPos(vp.TopLeftPos.x, vp.BottomRightPos.y), vp.BottomRightPos};
		int minX = 1 << 30, minY = 1 << 30, maxX = -(1 << 30), maxY = -(1 << 30);
		for (const PixelPos &c : corners) {
			const Vec2i t = Map.MapPixelPosToTilePos(vp.ScreenToMapPixelPos(c));
			minX = std::min(minX, static_cast<int>(t.x)); minY = std::min(minY, static_cast<int>(t.y));
			maxX = std::max(maxX, static_cast<int>(t.x)); maxY = std::max(maxY, static_cast<int>(t.y));
		}
		const Vec2i margin(4, 4);
		const Vec2i minPos(minX - margin.x, minY - margin.y);
		const Vec2i maxPos(maxX + margin.x, maxY + margin.y);
		std::vector<CUnit *> isoTable = Select(minPos, maxPos, [&](const CUnit *unit) {
			const PixelPos sp = vp.MapToScreenPixelPos(unit->GetMapPixelPosCenter());
			const PixelSize sz = unit->Type->GetPixelSize();
			return sp.x + sz.x / 2 >= vp.TopLeftPos.x && sp.x - sz.x / 2 <= vp.BottomRightPos.x
			    && sp.y + sz.y / 2 >= vp.TopLeftPos.y && sp.y - sz.y / 2 <= vp.BottomRightPos.y
			    && unit->IsVisibleForDraw();
		});
		SortIsoByFootprint(isoTable);
		return isoTable;
	}
	//  Select all units touching the viewpoint.
	const Vec2i offset(1, 1);
	const Vec2i vpSize(vp.MapWidth, vp.MapHeight);
	const Vec2i minPos = vp.MapPos - offset;
	const Vec2i maxPos = vp.MapPos + vpSize + offset;
	std::vector<CUnit *> table =
		Select(minPos, maxPos, [&](const CUnit *unit) { return unit->IsVisibleInViewport(vp); });

	ranges::sort(table, DrawLevelCompare);
	return table;
}

//@}
