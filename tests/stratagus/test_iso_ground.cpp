// R4: the pure rules of the isometric ground.

#include <doctest.h>

#include "iso_ground.h"

#include <string>

TEST_CASE("ISO GROUND every terrain of the tileset has a ground")
{
	for (const char *name : {"unused", "light-water", "dark-water", "light-coast", "dark-coast", "light-grass",
	                         "dark-grass", "forest", "rocks", "human-closed-wall", "orc-open-wall", "human-wall"}) {
		CHECK_MESSAGE(!IsoGround::GroundTerrain(name).empty(), name);
	}
	CHECK(IsoGround::GroundTerrain("forest") == "light-grass");
	CHECK(IsoGround::GroundTerrain("rocks") == "light-coast");
	CHECK(IsoGround::GroundTerrain("orc-wall") == "dark-grass");
	CHECK(IsoGround::GroundTerrain("lava").empty());
}

TEST_CASE("ISO GROUND corners, mask and picture name")
{
	const std::string c = "light-coast", g = "light-grass";
	// quad order NW, NE, SW, SE against mask bits NW 1, NE 2, SE 4, SW 8
	const std::string northWest[4] = {c, g, g, g}, southWest[4] = {g, g, c, g}, southEast[4] = {g, g, g, c};
	CHECK(IsoGround::GroundOf(northWest, c).Mask == 1);
	CHECK(IsoGround::GroundOf(southWest, c).Mask == 8);
	CHECK(IsoGround::GroundOf(southEast, c).Mask == 4);
	CHECK(IsoGround::PieceName(IsoGround::GroundOf(southEast, c), 1) == "light-coast_light-grass-4b");
	const std::string all[4] = {g, g, g, g};
	CHECK(IsoGround::PieceName(IsoGround::GroundOf(all, c), 2) == "light-grass-3");
	CHECK(IsoGround::PieceVariants({"dark-grass", g, 3}, 6) == 1);
	CHECK(IsoGround::PieceVariants({c, g, 3}, 6) == 2);
	CHECK(IsoGround::PieceVariants({g, "", 15}, 6) == 6);
}

TEST_CASE("ISO GROUND the corner of the diamond belongs to its bit")
{
	// u grows towards the right corner, v towards the left corner: top (0,0), right (1,0), bottom (1,1), left (0,1)
	const double u[4] = {0.05, 0.95, 0.95, 0.05}, v[4] = {0.05, 0.05, 0.95, 0.95};
	for (int mask = 0; mask < 16; ++mask) {
		for (int corner = 0; corner < 4; ++corner) {
			CHECK(IsoGround::IsFirstAt(mask, u[corner], v[corner]) == ((mask >> corner & 1) != 0));
		}
	}
}

TEST_CASE("ISO GROUND the ground under a wall is what most side neighbours show")
{
	const std::string l = "light-grass", d = "dark-grass", c = "light-coast";
	const std::string most[4] = {d, d, l, ""}, tie[4] = {d, c, d, c}, none[4] = {"", "", "", ""};
	const std::string one[4] = {"", c, "", ""}, oneEach[4] = {d, c, "", ""};
	CHECK(IsoGround::WallGround(most) == d);
	CHECK(IsoGround::WallGround(tie) == l);
	CHECK(IsoGround::WallGround(none) == l);
	CHECK(IsoGround::WallGround(one) == c);
	CHECK(IsoGround::WallGround(oneEach) == l);
}
