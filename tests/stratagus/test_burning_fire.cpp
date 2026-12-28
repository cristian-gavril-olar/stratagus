#include <doctest.h>

#include "stratagus.h"

#include "projection.h"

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
