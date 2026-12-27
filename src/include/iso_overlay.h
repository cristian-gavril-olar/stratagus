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

#include <memory>
#include <string>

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
};

void SetDirectory(const std::string &directory);
/// Declare a replacement's 1x frame size and offset. Without a declaration the Classic frame size and offset are used.
void Define(const std::string &classicPath, const PixelSize &size1x, const PixelPos &offset1x);
bool IsActive();

/// Load the replacement for a Classic sprite, if the overlay has one for the current scale. flip: mirror as the original.
void Load(const CGraphic *classic, const std::string &classicPath, const PixelSize &classicSize,
          const PixelPos &classicOffset, bool flip);
/// The replacement for a loaded Classic sprite, or nullptr.
const Variant *Find(const CGraphic *classic);
/// D20: a Classic picture drawn in the isometric view writes one "iso-fallback: <path>" line.
void NoteFallback(const CGraphic *classic);
void Clear();

}
