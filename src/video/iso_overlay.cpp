//      _________ __                 __
//      Stratagus - A free fantasy real time strategy game engine
/**@name iso_overlay.cpp - Replacement pictures for the isometric view. */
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

#include "iso_overlay.h"

#include "filesystem.h"
#include "projection.h"
#include "video.h"

#include <cstdio>
#include <map>
#include <set>
#include <unordered_map>

namespace IsoOverlay
{

namespace
{
struct Declaration {
	PixelSize Size;
	PixelPos Offset;
};

fs::path Directory;
std::map<std::string, Declaration> Declarations;
std::unordered_map<const CGraphic *, Variant> Variants;
std::set<const CGraphic *> Reported;

std::string Normalized(const std::string &path)
{
	return fs::path(path).lexically_normal().generic_string();
}

const char *ScaleFolder(Projection::WorldScale scale)
{
	switch (scale) {
		case Projection::WorldScale::X1: return "1x";
		case Projection::WorldScale::X1_5: return "1.5x";
		case Projection::WorldScale::X2: return "2x";
	}
	return "1x";
}

int Scaled(int value1x)
{
	return value1x * Projection::DiamondHeight(Projection::CurrentWorldScale) / 32;
}
}

void SetDirectory(const std::string &directory)
{
	Directory = directory;
}

void Define(const std::string &classicPath, const PixelSize &size1x, const PixelPos &offset1x)
{
	Declarations[Normalized(classicPath)] = Declaration{size1x, offset1x};
}

bool IsActive()
{
	return !Directory.empty();
}

void Load(const CGraphic *classic, const std::string &classicPath, const PixelSize &classicSize,
          const PixelPos &classicOffset, bool flip)
{
	if (!IsActive() || classic == nullptr || Variants.count(classic) != 0) {
		return;
	}
	const std::string name = Normalized(classicPath);
	const fs::path file = Directory / "iso" / ScaleFolder(Projection::CurrentWorldScale) / fs::path(name).relative_path();
	if (!fs::exists(file)) {
		return;
	}
	Declaration declared{classicSize, classicOffset};
	const auto it = Declarations.find(name);
	if (it != Declarations.end()) {
		declared = it->second;
	}
	Variant variant;
	variant.Size = PixelSize(Scaled(declared.Size.x), Scaled(declared.Size.y));
	variant.Offset = PixelPos(Scaled(declared.Offset.x), Scaled(declared.Offset.y));
	auto load = [&](const fs::path &name) {
		auto graphic = CPlayerColorGraphic::New(name.generic_string(), variant.Size.x, variant.Size.y);
		graphic->Load();
		if (flip) {
			graphic->Flip();
			graphic->BlendMirrored();
		}
		return graphic;
	};
	variant.Sprite = load(file);
	// D12/D13: a full-colour picture has no palette to carry the team colour, so it needs <name>_team.png
	if (variant.Sprite->getSurface()->format->BytesPerPixel != 1) {
		const fs::path mask = file.parent_path() / (file.stem().generic_string() + "_team.png");
		if (fs::exists(mask)) {
			variant.Mask = load(mask);
		} else {
			printf("iso-team-mask-missing: %s\n", file.generic_string().c_str());
		}
	}
	Variants[classic] = variant;
}

const Variant *Find(const CGraphic *classic)
{
	const auto it = Variants.find(classic);
	return it == Variants.end() ? nullptr : &it->second;
}

void NoteFallback(const CGraphic *classic)
{
	if (classic == nullptr || Projection::CurrentViewMode != Projection::ViewMode::Iso || !Reported.insert(classic).second) {
		return;
	}
	printf("iso-fallback: %s\n", classic->File.generic_string().c_str());
}

void Clear()
{
	Variants.clear();
	Reported.clear();
}

}
