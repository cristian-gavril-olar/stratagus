// R4: the isometric ground. See iso_ground.h.

#include "stratagus.h"

#include "iso_ground.h"

#include "iso_overlay.h"
#include "player.h"
#include "replay.h"
#include "settings.h"
#include "map.h"
#include "projection.h"
#include "tileset.h"
#include "video.h"
#include "viewport.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <vector>

namespace IsoGround
{

std::string GroundTerrain(const std::string &name)
{
	for (const char *terrain : {"light-grass", "dark-grass", "light-coast", "dark-coast", "light-water", "dark-water"}) {
		if (name == terrain) {
			return name;
		}
	}
	if (name.find("forest") != std::string::npos || name == "unused") {
		return "light-grass";
	}
	if (name.find("rock") != std::string::npos) {
		return "light-coast";
	}
	if (name.find("wall") != std::string::npos) {
		return "dark-grass";
	}
	return "";
}

Ground GroundOf(const std::string corners[4], const std::string &first)
{
	// quad order NW, NE, SW, SE; mask order NW, NE, SE, SW
	static const int bit[4] = {1, 2, 8, 4};
	Ground ground;
	ground.First = first;
	ground.Mask = 0;
	for (int i = 0; i < 4; ++i) {
		if (corners[i] == first) {
			ground.Mask |= bit[i];
		} else {
			ground.Second = corners[i];
		}
	}
	if (ground.Mask == 0) {
		ground.First = ground.Second;
		ground.Mask = 15;
	}
	if (ground.Mask == 15) {
		ground.Second.clear();
	}
	return ground;
}

std::string WallGround(const std::string neighbours[4])
{
	std::string best;
	int bestCount = 0;
	bool tie = false;
	for (int i = 0; i < 4; ++i) {
		if (neighbours[i].empty()) {
			continue;
		}
		const int count = std::count(neighbours, neighbours + 4, neighbours[i]);
		if (count > bestCount) {
			best = neighbours[i];
			bestCount = count;
			tie = false;
		} else if (count == bestCount && neighbours[i] != best) {
			tie = true;
		}
	}
	return bestCount == 0 || tie ? "light-grass" : best;
}

std::string PieceName(const Ground &ground, int variant)
{
	if (ground.Second.empty()) {
		return ground.First + "-" + std::to_string(variant + 1);
	}
	return ground.First + "_" + ground.Second + "-" + std::to_string(ground.Mask) + static_cast<char>('a' + variant);
}

int PieceVariants(const Ground &ground, int declared)
{
	if (ground.Second.empty()) {
		return std::max(declared, 1);
	}
	// "light-grass" and "dark-grass": two shades of one kind
	const auto kind = [](const std::string &name) { return name.substr(name.find('-') + 1); };
	return kind(ground.First) == kind(ground.Second) ? 1 : 2;
}

bool IsFirstAt(int mask, double u, double v)
{
	u = std::clamp(u, 0.0, 1.0);
	v = std::clamp(v, 0.0, 1.0);
	const double value = (mask & 1 ? (1 - u) * (1 - v) : 0) + (mask & 2 ? u * (1 - v) : 0)
	                   + (mask & 4 ? u * v : 0) + (mask & 8 ? (1 - u) * v : 0);
	return value > 0.5;
}

namespace
{

struct SurfaceDeleter {
	void operator()(SDL_Surface *s) const { SDL_FreeSurface(s); }
};
using Surface = std::unique_ptr<SDL_Surface, SurfaceDeleter>;

std::map<int, Ground> TileGround; ///< by graphic tile
std::set<int> WallTiles;           ///< graphic tiles of walls, whole or damaged
std::string TableFor;             ///< the tileset image the table was read from
int Unmapped = 0;
std::map<std::string, Surface> Pieces; ///< by size and picture name
std::map<std::string, int> Variants;   ///< declared pictures of a solid terrain

void ReadTileset()
{
	TileGround.clear();
	WallTiles.clear();
	Pieces.clear();
	Unmapped = 0;
	TableFor = Map.Tileset.ImageFile;
	std::set<std::string> unknown;
	const auto terrain = [&](int index) {
		const std::string &name = Map.Tileset.getTerrainName(index);
		std::string ground = GroundTerrain(name);
		if (ground.empty()) {
			if (unknown.insert(name).second) {
				printf("iso-ground: unmapped terrain '%s'\n", name.c_str());
				++Unmapped;
			}
			ground = "light-grass";
		}
		return ground;
	};
	for (const tile_index index : Map.Tileset.queryAllTiles()) {
		const uint32_t quad = Map.Tileset.getQuadFromTile(index);
		std::string corners[4];
		for (int i = 0; i < 4; ++i) {
			corners[i] = terrain((quad >> (24 - 8 * i)) & 0xFF);
		}
		const CTileInfo &info = Map.Tileset.getTile(index).tileinfo;
		TileGround.emplace(Map.Tileset.getGraphicTileFor(index), GroundOf(corners, terrain(info.BaseTerrain)));
		if (Map.Tileset.getTerrainName(info.BaseTerrain).find("wall") != std::string::npos) {
			WallTiles.insert(Map.Tileset.getGraphicTileFor(index));
		}
	}
	// the stump of a removed rock is listed in no terrain
	TileGround.emplace(Map.Tileset.getRemovedRockTile(), Ground{"light-coast", "", 15});
}

SDL_Color ColourOf(const std::string &terrain)
{
	static const std::map<std::string, SDL_Color> colours = {
		{"light-grass", {52, 92, 40, 255}},  {"dark-grass", {40, 74, 32, 255}},
		{"light-coast", {122, 98, 60, 255}}, {"dark-coast", {98, 78, 48, 255}},
		{"light-water", {40, 72, 120, 255}}, {"dark-water", {30, 54, 96, 255}}};
	const auto found = colours.find(terrain);
	return found == colours.end() ? SDL_Color{52, 92, 40, 255} : found->second;
}

/// Every pixel of the rectangle gets a ground colour: a transparent one that of the nearest solid pixel in its row,
/// and a row without any that of the row beside. The tile's exact shape comes from TileRows, not from the picture, and
/// at some scales it is a pixel wider than the picture's diamond.
void CopyFilled(SDL_Surface *from, SDL_Surface *to)
{
	const Surface source(SDL_ConvertSurfaceFormat(from, SDL_PIXELFORMAT_ARGB8888, 0));
	const int width = std::min(source->w, to->w), height = std::min(source->h, to->h);
	std::vector<bool> filled(to->h, false);
	const auto row = [to](int y) { return reinterpret_cast<Uint32 *>(static_cast<Uint8 *>(to->pixels) + y * to->pitch); };
	for (int y = 0; y < height; ++y) {
		const Uint32 *in = reinterpret_cast<const Uint32 *>(static_cast<const Uint8 *>(source->pixels) + y * source->pitch);
		std::vector<int> solid;
		for (int x = 0; x < width; ++x) {
			if ((in[x] >> 24) >= 128) {
				solid.push_back(x);
			}
		}
		if (solid.empty()) {
			continue;
		}
		size_t near = 0;
		for (int x = 0; x < to->w; ++x) {
			while (near + 1 < solid.size() && std::abs(solid[near + 1] - x) <= std::abs(solid[near] - x)) {
				++near;
			}
			const Uint32 c = in[solid[near]];
			row(y)[x] = SDL_MapRGB(to->format, (c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF);
		}
		filled[y] = true;
	}
	for (int y = 1; y < to->h; ++y) { // empty rows below a filled one
		if (!filled[y] && filled[y - 1]) {
			std::memcpy(row(y), row(y - 1), to->w * sizeof(Uint32));
			filled[y] = true;
		}
	}
	for (int y = to->h - 2; y >= 0; --y) { // and above
		if (!filled[y] && filled[y + 1]) {
			std::memcpy(row(y), row(y + 1), to->w * sizeof(Uint32));
			filled[y] = true;
		}
	}
}

/// The overlay's picture, or one made of the plain colours of the two terrains.
Surface MakePiece(const Ground &ground, int variant, int width, int height)
{
	Surface made(SDL_CreateRGBSurface(0, width, height, TheScreen->format->BitsPerPixel, TheScreen->format->Rmask,
	                                  TheScreen->format->Gmask, TheScreen->format->Bmask, TheScreen->format->Amask));
	const std::string name = PieceName(ground, variant);
	std::string file = IsoOverlay::GroundFile(name);
	if (file.empty() && variant != 0 && !ground.Second.empty()) {
		file = IsoOverlay::GroundFile(PieceName(ground, 0)); // one picture of a join serves both letters
	}
	if (file.empty() && !ground.Second.empty() && PieceVariants(ground, 1) == 1) {
		file = IsoOverlay::GroundFile(name.substr(0, name.size() - 1)); // a shade join may be named without the letter
	}
	if (!file.empty()) {
		auto graphic = CGraphic::New(file, width, height);
		graphic->Load();
		CopyFilled(graphic->getSurface(), made.get());
		return made;
	}
	IsoOverlay::NoteMissingGround(name);
	const SDL_Color one = ColourOf(ground.First);
	const SDL_Color two = ground.Second.empty() ? one : ColourOf(ground.Second);
	for (int y = 0; y < height; ++y) {
		Uint32 *row = reinterpret_cast<Uint32 *>(static_cast<Uint8 *>(made->pixels) + y * made->pitch);
		for (int x = 0; x < width; ++x) {
			const double sx = (x + 0.5) / width, sy = (y + 0.5) / height;
			const SDL_Color c = IsFirstAt(ground.Mask, sx + sy - 0.5, sy - sx + 0.5) ? one : two;
			row[x] = SDL_MapRGB(made->format, c.r, c.g, c.b);
		}
	}
	return made;
}

const SDL_Surface *Piece(const Ground &ground, const Vec2i &tile, int width, int height)
{
	const auto declared = Variants.find(ground.First);
	const int variants = PieceVariants(ground, declared == Variants.end() ? 1 : declared->second);
	const int variant = variants > 1 ? Projection::TileVariant(tile.x, tile.y, variants) : 0;
	const std::string key = std::to_string(width) + PieceName(ground, variant);
	auto found = Pieces.find(key);
	if (found == Pieces.end()) {
		found = Pieces.emplace(key, MakePiece(ground, variant, width, height)).first;
	}
	return found->second.get();
}

/// The ground under a wall, from the neighbours as the player has seen them, so that nothing hidden shows.
Ground UnderWall(const Vec2i &tile)
{
	const Vec2i offsets[4] = {Vec2i(0, -1), Vec2i(1, 0), Vec2i(0, 1), Vec2i(-1, 0)};
	std::string neighbours[4];
	for (int i = 0; i < 4; ++i) {
		const Vec2i next = tile + offsets[i];
		if (!Map.Info.IsPointOnMap(next)) {
			continue;
		}
		const CMapField &mf = *Map.Field(next);
		if (!ReplayRevealMap && GameSettings.RevealMap == MapRevealModes::cHidden
			&& mf.playerInfo.TeamVisibilityState(*ThisPlayer) == 0) {
			continue;
		}
		const int seen = ReplayRevealMap ? mf.getGraphicTile() : mf.playerInfo.SeenTile;
		const auto found = TileGround.find(seen);
		if (found == TileGround.end() || WallTiles.count(seen)) {
			continue;
		}
		const Ground &ground = found->second;
		int corners = 0;
		for (int bit = 0; bit < 4; ++bit) {
			corners += ground.Mask >> bit & 1;
		}
		neighbours[i] = corners >= 2 || ground.Second.empty() ? ground.First : ground.Second;
	}
	return Ground{WallGround(neighbours), "", 15};
}

}

void Draw(const CViewport &vp, const Vec2i &tile, int graphicTile)
{
	if (TableFor != Map.Tileset.ImageFile) {
		ReadTileset();
	}
	const auto found = TileGround.find(graphicTile);
	static const Ground grass{"light-grass", "", 15};
	const Ground ground = WallTiles.count(graphicTile) ? UnderWall(tile)
	                      : found == TileGround.end() ? grass : found->second;

	const int H = Projection::DiamondHeight(Projection::CurrentWorldScale);
	const int W = 2 * H;
	const SDL_Surface *piece = Piece(ground, tile, W, H);
	const PixelPos origin = Map.TilePosToMapPixelPos_TopLeft(vp.MapPos) + vp.Offset;
	const PixelPos first = Map.TilePosToMapPixelPos_TopLeft(tile);
	const Projection::TileRows rows(H, first.x - origin.x, first.y - origin.y);
	const PixelPos view = vp.GetTopLeftPos();
	const PixelPos viewEnd = vp.GetBottomRightPos();
	const PixelPos centre = vp.TilePosToScreen_Center(tile);
	const int left = centre.x - W / 2, top = centre.y - H / 2;
	const int endX = std::min(viewEnd.x + 1, TheScreen->w), endY = std::min(viewEnd.y + 1, TheScreen->h);

	for (int row = rows.Top(); row < rows.Bottom(); ++row) {
		const int y = view.y + row;
		if (y < std::max(view.y, 0) || y >= endY) {
			continue;
		}
		const int from = std::max(view.x + rows.First(row), std::max(view.x, 0));
		const int to = std::min(view.x + rows.End(row), endX);
		if (to <= from) {
			continue;
		}
		const int sy = std::clamp(y - top, 0, H - 1);
		const Uint32 *source = reinterpret_cast<const Uint32 *>(static_cast<const Uint8 *>(piece->pixels) + sy * piece->pitch);
		Uint32 *target = reinterpret_cast<Uint32 *>(static_cast<Uint8 *>(TheScreen->pixels) + y * TheScreen->pitch);
		// the picture's centre may sit a pixel beside the diamond's: the outermost columns repeat
		int x = from;
		for (; x < to && x - left < 0; ++x) {
			target[x] = source[0];
		}
		const int inside = std::min(to, left + W);
		if (inside > x) {
			std::memcpy(target + x, source + (x - left), (inside - x) * sizeof(Uint32));
			x = inside;
		}
		for (; x < to; ++x) {
			target[x] = source[W - 1];
		}
	}
}

void DefineVariants(const std::string &terrain, int variants)
{
	Variants[terrain] = variants;
	Pieces.clear();
}

std::string PieceNameOfTile(int graphicTile)
{
	if (TableFor != Map.Tileset.ImageFile) {
		ReadTileset();
	}
	const auto found = TileGround.find(graphicTile);
	return found == TileGround.end() ? "" : PieceName(found->second, 0);
}

int UnmappedTerrains()
{
	if (TableFor != Map.Tileset.ImageFile) {
		ReadTileset();
	}
	return Unmapped;
}

void Clear()
{
	Pieces.clear();
	TileGround.clear();
	TableFor.clear();
}

}
