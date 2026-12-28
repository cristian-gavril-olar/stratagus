#include <doctest.h>

#include "stratagus.h"

#include "iso_overlay.h"
#include "projection.h"

#include <cmath>
#include <vector>

// ENG.F: the burning-building fire stands on the roof of its building. These tests check only the pure calculation.

namespace
{
struct Foot {
	int x;
	int y;
};

/// The point where the flames' foot stands: horizontal middle, bottom edge of the sprite.
Foot FootOf(Projection::ScreenPixel topLeft, int w, int h)
{
	return Foot{topLeft.x + w / 2, topLeft.y + h};
}
}

TEST_CASE("burning fire: the foot stands LIFT above the footprint centre at every scale and size")
{
	const Projection::ScreenPixel centre{500, 400};
	const int bigW = 48;
	const int bigH = 48;

	struct Case {
		Projection::WorldScale scale;
		int diamond;
		int tiles;
		int lift;
	};
	// LIFT = round(0.9 * tiles * H / 2) with H = 32, 48, 64 at 1x, 1.5x, 2x
	const Case cases[] = {
		{Projection::WorldScale::X1, 32, 2, 29},   {Projection::WorldScale::X1, 32, 3, 43},
		{Projection::WorldScale::X1, 32, 4, 58},   {Projection::WorldScale::X1_5, 48, 2, 43},
		{Projection::WorldScale::X1_5, 48, 3, 65}, {Projection::WorldScale::X1_5, 48, 4, 86},
		{Projection::WorldScale::X2, 64, 2, 58},   {Projection::WorldScale::X2, 64, 3, 86},
		{Projection::WorldScale::X2, 64, 4, 115},
	};

	for (const Case &c : cases) {
		CAPTURE(c.diamond);
		CAPTURE(c.tiles);
		const Projection::ScreenPixel tl = Projection::BurningFireTopLeft(centre, c.tiles, c.scale, bigW, bigH);
		const Foot foot = FootOf(tl, bigW, bigH);
		CHECK(foot.x == centre.x);
		CHECK(foot.y == centre.y - c.lift);
	}
}

TEST_CASE("burning fire: big and small fire share the same foot")
{
	const Projection::ScreenPixel centre{321, 210};
	for (const Projection::WorldScale scale :
	     {Projection::WorldScale::X1, Projection::WorldScale::X1_5, Projection::WorldScale::X2}) {
		for (const int tiles : {2, 3, 4}) {
			CAPTURE(tiles);
			const Foot big = FootOf(Projection::BurningFireTopLeft(centre, tiles, scale, 48, 48), 48, 48);
			const Foot small = FootOf(Projection::BurningFireTopLeft(centre, tiles, scale, 32, 48), 32, 48);
			CHECK(big.x == small.x);
			CHECK(big.y == small.y);
		}
	}
}

TEST_CASE("burning fire: a taller building lifts the flames higher, a bigger scale too")
{
	const Projection::ScreenPixel centre{0, 0};
	const Foot two = FootOf(Projection::BurningFireTopLeft(centre, 2, Projection::WorldScale::X1, 48, 48), 48, 48);
	const Foot four = FootOf(Projection::BurningFireTopLeft(centre, 4, Projection::WorldScale::X1, 48, 48), 48, 48);
	const Foot twoBig = FootOf(Projection::BurningFireTopLeft(centre, 2, Projection::WorldScale::X2, 48, 48), 48, 48);
	CHECK(four.y < two.y);
	CHECK(twoBig.y < two.y);
}

TEST_CASE("roof line: top + 0.36 of the picture's opaque rows, alpha over 200 only")
{
	// rows 10 to 110 opaque: 10 + round(0.36 * 100) = 46
	std::vector<int> rows(130, 0);
	for (int y = 10; y <= 110; ++y) {
		rows[y] = 255;
	}
	CHECK(IsoOverlay::RoofLineOfRows(rows) == 46);

	// alpha 200 does not count, 201 does
	std::vector<int> faint(50, 0);
	faint[5] = 200;
	faint[20] = 200;
	CHECK(IsoOverlay::RoofLineOfRows(faint) == -1);
	faint[20] = 201;
	CHECK(IsoOverlay::RoofLineOfRows(faint) == 20);  // only row 20 counts: top = bottom = 20

	// nothing opaque: unknown
	CHECK(IsoOverlay::RoofLineOfRows(std::vector<int>(40, 0)) == -1);
}

TEST_CASE("roof line: the flames' foot is the given point, the sprite's middle on x and its bottom edge on y")
{
	const Projection::ScreenPixel tl = Projection::BurningFireTopLeftAtFoot(200, 300, 48, 48);
	const Foot foot = FootOf(tl, 48, 48);
	CHECK(foot.x == 200);
	CHECK(foot.y == 300);
	const Projection::ScreenPixel small = Projection::BurningFireTopLeftAtFoot(200, 300, 32, 48);
	CHECK(FootOf(small, 32, 48).x == 200);
	CHECK(FootOf(small, 32, 48).y == 300);
}
