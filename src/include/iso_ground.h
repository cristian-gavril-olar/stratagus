#ifndef ISO_GROUND_H
#define ISO_GROUND_H

// R4: the ground of the isometric view. Each tile is drawn from what the player last saw there: which terrain each of
// its four corners has (from the tileset's own data). The pixels are those of Projection::TileRows, so
// neighbouring tiles neither leave a gap nor overlap.

#include "vec2i.h"

#include <string>

class CViewport;

namespace IsoGround
{

/// The ground of one tile: up to two terrains and the corners holding the first one.
struct Ground {
	std::string First;  ///< the first name of the tileset's "mixed" group, or the only terrain
	std::string Second; ///< empty for a tile of one terrain
	int Mask = 15;      ///< corners of the first terrain: top (map NW) 1, right (NE) 2, bottom (SE) 4, left (SW) 8
};

/// The ground drawn for a tileset terrain: one of light/dark grass, coast and water; empty if the name is not known.
/// Forest, rocks and walls stand as pictures of their own on a solid ground.
std::string GroundTerrain(const std::string &terrainName);
/// From CTileset::getQuadFromTile's corners (NW, NE, SW, SE) as terrain names, first: the group's first terrain.
Ground GroundOf(const std::string corners[4], const std::string &first);
/// The picture name without folder and extension: <terrain>-<variant> or <first>_<second>-<mask><a|b>.
std::string PieceName(const Ground &ground, int variant);
/// A join of two shades of one kind has one picture per mask; other joins have two.
int PieceVariants(const Ground &ground, int declared);
/// Whether a pixel belongs to the first terrain, by its place in the diamond (0..1 towards right and left corner).
bool IsFirstAt(int mask, double u, double v);

/// The ground under a wall, from what its four side neighbours show (empty: a wall, off the map or never seen):
/// the one most of them show; light grass if there is none or a tie.
std::string WallGround(const std::string neighbours[4]);
/// How many pictures a solid terrain has (default 1).
void DefineVariants(const std::string &terrain, int variants);
/// The first picture name for a graphic tile of the tileset, or empty if the tileset does not list it.
std::string PieceNameOfTile(int graphicTile);
/// Draw the ground of one tile with the given last seen graphic tile.
void Draw(const CViewport &vp, const Vec2i &tile, int graphicTile);
/// Terrain names of the loaded tileset that have no kind (printed once each when the tileset is read).
int UnmappedTerrains();
void Clear();

}

#endif
