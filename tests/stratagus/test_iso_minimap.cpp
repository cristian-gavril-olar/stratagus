//      Stratagus - A free fantasy real time strategy game engine
/**@name test_iso_minimap.cpp - The diamond minimap of the isometric view (card R12.1). */

#include <doctest.h>

#include "stratagus.h"

#include "map.h"
#include "minimap.h"
#include "projection.h"

#include <set>
#include <utility>

namespace
{
struct IsoScene
{
	const Projection::ViewMode mode = Projection::CurrentViewMode;
	const int mapW = Map.Info.MapWidth;
	const int mapH = Map.Info.MapHeight;
	CMinimap minimap;

	IsoScene(int w, int h, int boxW, int boxH)
	{
		Projection::CurrentViewMode = Projection::ViewMode::Iso;
		Map.Info.MapWidth = w;
		Map.Info.MapHeight = h;
		minimap.X = 14;
		minimap.Y = 900;
		minimap.W = boxW;
		minimap.H = boxH;
	}
	~IsoScene()
	{
		Projection::CurrentViewMode = mode;
		Map.Info.MapWidth = mapW;
		Map.Info.MapHeight = mapH;
	}
};
} // namespace

TEST_CASE("iso minimap: there and back for every tile it can resolve")
{
	for (const auto &[w, h] : {std::pair{64, 64}, {128, 128}, {96, 64}, {64, 128}, {32, 32}}) {
		for (const auto &[boxW, boxH] : {std::pair{288, 168}, {128, 128}}) {
			CAPTURE(w);
			CAPTURE(h);
			CAPTURE(boxW);
			IsoScene scene(w, h, boxW, boxH);
			const CMinimap &minimap = scene.minimap;

			std::set<std::pair<int, int>> resolved;
			int failures = 0;
			for (int y = minimap.Y; y < minimap.Y + minimap.H; ++y) {
				for (int x = minimap.X; x < minimap.X + minimap.W; ++x) {
					if (!minimap.Contains(PixelPos(x, y))) {
						continue;
					}
					const Vec2i tile = minimap.ScreenToTilePos(PixelPos(x, y));
					resolved.insert({tile.x, tile.y});
					const PixelPos back = minimap.TilePosToScreenPos(tile);
					failures += !(minimap.Contains(back) && minimap.ScreenToTilePos(back) == tile);
				}
			}
			CHECK(failures == 0);
			// every tile when tiles are large; otherwise at least half as many tiles as fit (a 2:1 pixel grid over 2x1 tiles reaches every second one)
			const int diamond = std::min(boxW, 2 * boxH);
			if (diamond >= 4 * (w + h)) {
				CHECK(resolved.size() == static_cast<size_t>(w * h));
			} else {
				const int pixels = diamond * diamond / 4;
				CHECK(resolved.size() >= static_cast<size_t>(std::min(w * h, pixels) / 2));
			}
		}
	}
}

TEST_CASE("iso minimap: north-west at the top, the corners of the box are outside")
{
	IsoScene scene(64, 64, 288, 168);
	const CMinimap &minimap = scene.minimap;
	const PixelPos northWest = minimap.TilePosToScreenPos(Vec2i(0, 0));
	const PixelPos northEast = minimap.TilePosToScreenPos(Vec2i(63, 0));
	const PixelPos southEast = minimap.TilePosToScreenPos(Vec2i(63, 63));
	const PixelPos southWest = minimap.TilePosToScreenPos(Vec2i(0, 63));

	CHECK(northWest.y < northEast.y);
	CHECK(northWest.y < southWest.y);
	CHECK(southEast.y > northEast.y);
	CHECK(northEast.x > northWest.x);
	CHECK(southWest.x < northWest.x);
	CHECK(northEast.y == southWest.y);
	for (const PixelPos corner : {PixelPos(minimap.X, minimap.Y), PixelPos(minimap.X + minimap.W - 1, minimap.Y),
	                              PixelPos(minimap.X, minimap.Y + minimap.H - 1),
	                              PixelPos(minimap.X + minimap.W - 1, minimap.Y + minimap.H - 1),
	                              PixelPos(minimap.X + 40, minimap.Y + 20)}) {
		CHECK_FALSE(minimap.Contains(corner));
	}
	CHECK(minimap.Contains(PixelPos(minimap.X + minimap.W / 2, minimap.Y + minimap.H / 2)));
}

TEST_CASE("iso minimap: the classic mapping is untouched")
{
	IsoScene scene(64, 64, 128, 128);
	Projection::CurrentViewMode = Projection::ViewMode::Classic;
	// before Create() the classic scale is unset, so only the box test can be asked
	CHECK(scene.minimap.Contains(PixelPos(scene.minimap.X, scene.minimap.Y)));
	CHECK(scene.minimap.Contains(PixelPos(scene.minimap.X + 127, scene.minimap.Y + 127)));
}
