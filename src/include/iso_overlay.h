//      _________ __                 __
//      Stratagus - A free fantasy real time strategy game engine
/**@name iso_overlay.h - Replacement pictures for the isometric view (ALEONAS-TALES-GRAPHICS-PLAN.md D19, D20, D26, D27). */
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

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "vec2i.h"

class CGraphic;
class CPlayerColorGraphic;

/// An overlay directory holds iso/<1x|1.5x|2x>/<path of the Classic picture>. The pictures are exported at each scale
/// (never resized while running). Frame size and offset are declared in 1x pixels and scale with the view.
namespace IsoOverlay
{

/// The picture drawn in place of a Classic one.
struct Variant {
	std::shared_ptr<CPlayerColorGraphic> Sprite;
	std::shared_ptr<CPlayerColorGraphic> Mask; ///< D12: team colour of a full-colour picture, or null
	PixelSize Size;    ///< frame size at the current scale
	PixelPos Offset;   ///< sprite offset at the current scale
	/// A building's construction sheet, <name>_build.png: one frame for each entry of its construction, or null.
	/// It is a picture of its own: Find() gives it the same size, offset and mask rules.
	std::shared_ptr<CPlayerColorGraphic> Build;
	/// <name>_damaged1.png and _damaged2.png: drawn below 75 % and 50 % health, or null.
	std::shared_ptr<CPlayerColorGraphic> Damaged1;
	std::shared_ptr<CPlayerColorGraphic> Damaged2;
	/// A-4.G: for a game frame step (25, 30, ...), the sheet steps that play during its wait, in order; empty if none.
	std::map<std::string, std::vector<int>> Poses;
	/// ENG.R: the roof line of a building picture, in pixels at the current scale from the top of frame 0 (the
	/// undamaged picture; see RoofLineOfRows), or -1 when unknown (the original picture, or no opaque pixel).
	int RoofLine = -1;
};

/// R8: a picture of a terrain kind ("forest", "rock"), standing on a tile.
struct Terrain {
	const CGraphic *Sprite = nullptr;
	PixelSize Size;   ///< at the current scale
	PixelPos Offset;  ///< from the screen centre of the tile to the picture's top left, at the current scale
};

void SetDirectory(const std::string &directory);
/// R4: the file of a ground piece at the current scale (iso/<scale>/tilesets/<name of tileset>/ground/), or empty.
std::string GroundFile(const std::string &name);
/// One fallback line per missing ground piece, if an overlay is in use.
void NoteMissingGround(const std::string &name);
/// Declare the pictures of a terrain kind: <kind>-1.png to <kind>-<variants>.png beside the tileset's image, sizes in 1x pixels.
void DefineTerrain(const std::string &kind, int variants, const PixelSize &size1x, const PixelPos &offset1x);
/// The picture for a tile, loaded on first use; nullptr (and one fallback line) if the overlay has none.
const Terrain *FindTerrain(const std::string &kind, const Vec2i &tile, int variant = -1);
/// The largest terrain picture declared, at the current scale; (0, 0) if none.
PixelSize LargestTerrain();
/// Declare a replacement's 1x frame size and offset. Without a declaration the Classic frame size and offset are used.
void Define(const std::string &classicPath, const PixelSize &size1x, const PixelPos &offset1x);
bool IsActive();

/// Load the replacement for a Classic sprite, if the overlay has one for the current scale. flip: mirror as the original.
/// teamColour false (effects): the picture is drawn as it is and needs no <name>_team.png.
void Load(const CGraphic *classic, const std::string &classicPath, const PixelSize &classicSize,
          const PixelPos &classicOffset, bool flip, bool teamColour = true);
/// UI.Z step 1: make the pictures of a scale (0 = 1x, 1 = 1.5x, 2 = 2x) current; filled from the recorded Load() calls on first use.
void SetWorldScale(int scaleIndex);
/// UI.Z check (e): the number of recorded loads, and how many of them are in no table of a filled scale (test hook).
void RecordCounts(int &total, int &orphans);
/// A-4.G: declare the in-between steps of a replacement's game frame steps (see Variant::Poses).
void DefinePoses(const std::string &classicPath, const std::map<std::string, std::vector<int>> &poses);
/// A-4.G: the index of the picture for elapsed of total cycles, 0 to count-1. Total 0 or less gives 0.
int PoseIndex(int elapsed, int total, int count);
/// ENG.R: the roof line from the largest alpha of each row of a frame (top to bottom): top + 0.36 * (bottom - top),
/// where top and bottom are the first and last rows with an alpha over 200. -1 if no row has one.
int RoofLineOfRows(const std::vector<int> &maxAlphaPerRow);

/// Forget a replacement that turned out not to fit.
void Remove(const CGraphic *classic);
/// The replacement for a loaded Classic sprite, or nullptr.
const Variant *Find(const CGraphic *classic);
/// D20: a Classic picture drawn in the isometric view writes one "iso-fallback: <path>" line.
void NoteFallback(const CGraphic *classic);
void Clear();

}
