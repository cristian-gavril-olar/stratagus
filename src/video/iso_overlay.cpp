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

#include "iso_ground.h"

#include "filesystem.h"
#include "map.h"
#include "tileset.h"
#include "projection.h"
#include "video.h"

#include <algorithm>
#include <cmath>
#include <array>
#include <cstdio>
#include <map>
#include <set>
#include <unordered_map>
#include <vector>

namespace IsoOverlay
{
static int RoofLineOfFrame(const Variant &made);
}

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
std::map<std::string, std::map<std::string, std::vector<int>>> PoseDeclarations;
// UI.Z step 1: one table of pictures per scale (1x, 1.5x, 2x). Load() records its arguments; a scale is filled from the
// records the first time it is used, so a switch never clears pictures a unit or building still needs.
std::array<std::unordered_map<const CGraphic *, Variant>, 3> VariantsByScale;
std::array<std::map<std::string, Terrain>, 3> TerrainsByScale;
struct LoadRequest {
	const CGraphic *Classic = nullptr;
	std::string ClassicPath;
	PixelSize ClassicSize;
	PixelPos ClassicOffset;
	bool Flip = false;
	bool TeamColour = true;
};
std::vector<LoadRequest> Requests;
std::array<bool, 3> Filled{false, false, false};

int ScaleIndex(Projection::WorldScale scale)
{
	return static_cast<int>(scale);
}

std::unordered_map<const CGraphic *, Variant> &CurrentVariants()
{
	return VariantsByScale[ScaleIndex(Projection::CurrentWorldScale)];
}

std::map<std::string, Terrain> &CurrentTerrains()
{
	return TerrainsByScale[ScaleIndex(Projection::CurrentWorldScale)];
}
std::set<const CGraphic *> Reported;

struct TerrainDeclaration {
	int Variants = 1;
	PixelSize Size;
	PixelPos Offset;
};
std::map<std::string, TerrainDeclaration> TerrainDeclarations;
std::vector<std::shared_ptr<CPlayerColorGraphic>> TerrainGraphics;   // all scales: kept while the game runs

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

/// ENG.S: the width and height of a PNG from its header (false if the file is not a PNG or cannot be read).
static bool PngSize(const fs::path &file, int &w, int &h)
{
	FILE *f = std::fopen(file.string().c_str(), "rb");
	if (f == nullptr) {
		return false;
	}
	unsigned char head[24] = {};
	const size_t n = std::fread(head, 1, sizeof(head), f);
	std::fclose(f);
	if (n < sizeof(head) || head[0] != 0x89 || head[1] != 'P' || head[2] != 'N' || head[3] != 'G') {
		return false;
	}
	w = (head[16] << 24) | (head[17] << 16) | (head[18] << 8) | head[19];
	h = (head[20] << 24) | (head[21] << 16) | (head[22] << 8) | head[23];
	return true;
}

/// ENG.S: true if the picture divides into whole frames of the declared size. Otherwise one line per file, and false:
/// the original picture is used (a wrong declaration must not end the game).
static bool SizeFits(const fs::path &file, const PixelSize &frame)
{
	int w = 0;
	int h = 0;
	if (!PngSize(file, w, h) || frame.x <= 0 || frame.y <= 0) {
		return true;                                  // not a PNG we can read here: the loader decides
	}
	const bool fits = w >= frame.x && h >= frame.y && w % frame.x == 0 && h % frame.y == 0;
	if (!fits) {
		static std::set<std::string> reported;
		if (reported.insert(file.generic_string()).second) {
			printf("iso-size: %s is %dx%d, declared %dx%d\n", file.generic_string().c_str(), w, h, frame.x, frame.y);
		}
	}
	return fits;
}

void DefineTerrain(const std::string &kind, int variants, const PixelSize &size1x, const PixelPos &offset1x)
{
	TerrainDeclarations[kind] = TerrainDeclaration{variants, size1x, offset1x};
}

const Terrain *FindTerrain(const std::string &kind, const Vec2i &tile, int variant)
{
	const auto declared = TerrainDeclarations.find(kind);
	if (!IsActive() || declared == TerrainDeclarations.end()) {
		return nullptr;
	}
	if (variant < 0 || variant >= declared->second.Variants) {
		variant = Projection::TileVariant(tile.x, tile.y, declared->second.Variants);
	}
	const std::string name = (fs::path(Map.Tileset.ImageFile).parent_path()
	                          / (kind + "-" + std::to_string(variant + 1) + ".png")).generic_string();
	auto found = CurrentTerrains().find(name);
	if (found == CurrentTerrains().end()) {
		Terrain terrain;
		const fs::path file = Directory / "iso" / ScaleFolder(Projection::CurrentWorldScale) / fs::path(name).relative_path();
		if (fs::exists(file)) {
			terrain.Size = PixelSize(Scaled(declared->second.Size.x), Scaled(declared->second.Size.y));
			terrain.Offset = PixelPos(Scaled(declared->second.Offset.x), Scaled(declared->second.Offset.y));
			if (!SizeFits(file, terrain.Size)) {      // ENG.S: a terrain picture of the wrong size is not drawn
				found = CurrentTerrains().emplace(name, terrain).first;
				return nullptr;
			}
			auto graphic = CPlayerColorGraphic::New(file.generic_string(), terrain.Size.x, terrain.Size.y);
			graphic->Load();
			terrain.Sprite = graphic.get();
			TerrainGraphics.push_back(graphic);
		} else {
			printf("iso-fallback: %s\n", name.c_str());
		}
		found = CurrentTerrains().emplace(name, terrain).first;
	}
	return found->second.Sprite ? &found->second : nullptr;
}

PixelSize LargestTerrain()
{
	PixelSize largest(0, 0);
	for (const auto &[kind, declared] : TerrainDeclarations) {
		largest.x = std::max(largest.x, Scaled(declared.Size.x));
		largest.y = std::max(largest.y, Scaled(declared.Size.y));
	}
	return largest;
}

std::string GroundName(const std::string &name)
{
	// beside the folder of the tileset's image: tilesets/summer/terrain/summer.png -> tilesets/summer/ground/
	return (fs::path(Map.Tileset.ImageFile).parent_path().parent_path() / "ground" / (name + ".png")).generic_string();
}

std::string GroundFile(const std::string &name)
{
	if (!IsActive()) {
		return "";
	}
	const fs::path file = Directory / "iso" / ScaleFolder(Projection::CurrentWorldScale) / fs::path(GroundName(name)).relative_path();
	return fs::exists(file) ? file.generic_string() : "";
}

void NoteMissingGround(const std::string &name)
{
	static std::set<std::string> reported;
	if (IsActive() && reported.insert(name).second) {
		printf("iso-fallback: %s\n", GroundName(name).c_str());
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

void DefinePoses(const std::string &classicPath, const std::map<std::string, std::vector<int>> &poses)
{
	PoseDeclarations[Normalized(classicPath)] = poses;
}

int PoseIndex(int elapsed, int total, int count)
{
	if (count <= 0 || total <= 0 || elapsed <= 0) {
		return 0;
	}
	if (elapsed >= total) {
		return count - 1;
	}
	return std::min(count - 1, static_cast<int>(static_cast<long long>(elapsed) * count / total));
}

bool IsActive()
{
	return !Directory.empty();
}

static void LoadCurrent(const CGraphic *classic, const std::string &classicPath, const PixelSize &classicSize,
                        const PixelPos &classicOffset, bool flip, bool teamColour)
{
	if (!IsActive() || classic == nullptr || CurrentVariants().count(classic) != 0) {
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
	if (const auto poses = PoseDeclarations.find(name); poses != PoseDeclarations.end()) {
		variant.Poses = poses->second;
	}
	variant.Size = PixelSize(Scaled(declared.Size.x), Scaled(declared.Size.y));
	variant.Offset = PixelPos(Scaled(declared.Offset.x), Scaled(declared.Offset.y));
	if (!SizeFits(file, variant.Size)) {
		return;                                       // ENG.S: the original picture stays
	}
	auto load = [&](const fs::path &name) {
		auto graphic = CPlayerColorGraphic::New(name.generic_string(), variant.Size.x, variant.Size.y);
		graphic->Load();
		if (flip) {
			graphic->Flip();
			graphic->BlendMirrored();
		}
		return graphic;
	};
	// D12/D13: a full-colour picture has no palette to carry the team colour, so it needs <name>_team.png
	auto withMask = [&](const fs::path &picture, Variant made) {
		made.Sprite = load(picture);
		if (teamColour && made.Sprite->getSurface()->format->BytesPerPixel != 1) {
			const fs::path mask = picture.parent_path() / (picture.stem().generic_string() + "_team.png");
			if (fs::exists(mask) && SizeFits(mask, variant.Size)) {
				made.Mask = load(mask);
			} else {
				printf("iso-team-mask-missing: %s\n", picture.generic_string().c_str());
			}
		}
		return made;
	};
	const Variant base = variant;
	variant = withMask(file, base);
	variant.RoofLine = RoofLineOfFrame(variant);
	// optional sheets of a building, keyed by their own picture so that they are drawn like any other replacement
	auto extra = [&](const char *suffix) -> std::shared_ptr<CPlayerColorGraphic> {
		const fs::path sheet = file.parent_path() / (file.stem().generic_string() + suffix + file.extension().generic_string());
		if (!fs::exists(sheet) || !SizeFits(sheet, variant.Size)) {
			return nullptr;                           // ENG.S: an extra with the wrong size is left out
		}
		const Variant made = withMask(sheet, base);
		CurrentVariants()[made.Sprite.get()] = made;
		return made.Sprite;
	};
	variant.Build = extra("_build");
	variant.Damaged1 = extra("_damaged1");
	variant.Damaged2 = extra("_damaged2");
	CurrentVariants()[classic] = variant;
}

int RoofLineOfRows(const std::vector<int> &maxAlphaPerRow)
{
	int top = -1;
	int bottom = -1;
	for (int y = 0; y < static_cast<int>(maxAlphaPerRow.size()); ++y) {
		if (maxAlphaPerRow[y] > 200) {
			if (top < 0) {
				top = y;
			}
			bottom = y;
		}
	}
	if (top < 0) {
		return -1;
	}
	return top + static_cast<int>(std::lround(0.36 * (bottom - top)));
}

/// ENG.R: the roof line of a picture, scanned once on load: frame 0 is the top left Size of the sheet. Only 32-bit
/// pictures have an alpha to read; others keep -1 (the flames then use the LIFT rule).
static int RoofLineOfFrame(const Variant &made)
{
	const SDL_Surface *surface = made.Sprite->getSurface();
	if (surface == nullptr || surface->format->BytesPerPixel != 4 || made.Size.x <= 0 || made.Size.y <= 0) {
		return -1;
	}
	const SDL_PixelFormat *format = surface->format;
	std::vector<int> maxAlpha(made.Size.y, 0);
	for (int y = 0; y < made.Size.y; ++y) {
		const auto *row = static_cast<const Uint32 *>(static_cast<const void *>(static_cast<const Uint8 *>(surface->pixels) + y * surface->pitch));
		for (int x = 0; x < made.Size.x; ++x) {
			const int alpha = static_cast<int>((row[x] & format->Amask) >> format->Ashift);
			maxAlpha[y] = std::max(maxAlpha[y], alpha);
		}
	}
	return RoofLineOfRows(maxAlpha);
}

void Load(const CGraphic *classic, const std::string &classicPath, const PixelSize &classicSize,
          const PixelPos &classicOffset, bool flip, bool teamColour)
{
	if (!IsActive() || classic == nullptr) {
		return;
	}
	// record the arguments once, so that every scale can be filled from them later (UI.Z step 1)
	bool recorded = false;
	for (const LoadRequest &r : Requests) {
		recorded = recorded || r.Classic == classic;
	}
	if (!recorded) {
		Requests.push_back(LoadRequest{classic, Normalized(classicPath), classicSize, classicOffset, flip, teamColour});
		for (int i = 0; i < 3; ++i) {              // the other scales miss this record: they are filled again when used
			if (i != ScaleIndex(Projection::CurrentWorldScale)) {
				Filled[i] = false;
			}
		}
	}
	LoadCurrent(classic, classicPath, classicSize, classicOffset, flip, teamColour);
	Filled[ScaleIndex(Projection::CurrentWorldScale)] = true;   // the current table holds this record now
}

void FillScale(int index)
{
	if (index < 0 || index > 2 || Filled[index] || !IsActive()) {
		return;
	}
	const Projection::WorldScale saved = Projection::CurrentWorldScale;
	Projection::CurrentWorldScale = static_cast<Projection::WorldScale>(index);
	for (const LoadRequest &r : Requests) {
		LoadCurrent(r.Classic, r.ClassicPath, r.ClassicSize, r.ClassicOffset, r.Flip, r.TeamColour);
	}
	Projection::CurrentWorldScale = saved;
	Filled[index] = true;
}

void RecordCounts(int &total, int &orphans)
{
	total = static_cast<int>(Requests.size());
	orphans = 0;
	for (const LoadRequest &r : Requests) {
		bool inFilled = false;
		for (int i = 0; i < 3; ++i) {
			inFilled = inFilled || (Filled[i] && VariantsByScale[i].count(r.Classic) != 0);
		}
		orphans += inFilled ? 0 : 1;
	}
}

void SetWorldScale(int index)
{
	if (index < 0 || index > 2) {
		return;
	}
	FillScale(index);                                   // the pictures of the new scale, from the records, if not yet
	Projection::CurrentWorldScale = static_cast<Projection::WorldScale>(index);
}

void Remove(const CGraphic *classic)
{
	for (auto &table : VariantsByScale) {
		table.erase(classic);
	}
	// the record too: a freed graphic's address must not be filled again at another scale (Opus)
	Requests.erase(std::remove_if(Requests.begin(), Requests.end(), [classic](const LoadRequest &r) { return r.Classic == classic; }),
	               Requests.end());
}

const Variant *Find(const CGraphic *classic)
{
	const auto it = CurrentVariants().find(classic);
	return it == CurrentVariants().end() ? nullptr : &it->second;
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
	for (auto &table : VariantsByScale) {
		table.clear();
	}
	for (auto &table : TerrainsByScale) {
		table.clear();
	}
	Requests.clear();
	Filled = {false, false, false};
	Reported.clear();
	TerrainGraphics.clear();
	IsoGround::Clear();
}

}
