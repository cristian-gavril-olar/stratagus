#include <doctest.h>

#include "stratagus.h"

#include "panel_layout.h"

namespace {
int TenPerByte(const std::string &text) { return 10 * static_cast<int>(text.size()); }
}

TEST_CASE("panel layout: a text is shortened only when it does not fit, and never inside a character")
{
	CHECK(ShortenText("Margu", 50, TenPerByte) == "Margu");
	CHECK(ShortenText("Shane Wolfe", 80, TenPerByte) == "Shane...");
	CHECK(ShortenText("Shane Wolfe", 10, TenPerByte) == "...");
	CHECK(ShortenText("ab\xc8\x9b\xc8\x9b", 50, TenPerByte) == "ab...");
}

TEST_CASE("panel layout: an anchored popup stays on the screen")
{
	CHECK(AnchoredPopupPos({1716, 1072}, {210, 168}, {1920, 1080}) == PixelPos(1506, 904));
	CHECK(AnchoredPopupPos({100, 100}, {210, 168}, {1280, 800}) == PixelPos(0, 0));
	CHECK(AnchoredPopupPos({2000, 900}, {210, 168}, {1280, 800}) == PixelPos(1070, 632));
}

TEST_CASE("panel layout: smooth scaling keeps the colour next to transparent pixels")
{
	SDL_Surface *source = SDL_CreateRGBSurfaceWithFormat(0, 4, 2, 32, SDL_PIXELFORMAT_ARGB8888);
	SDL_FillRect(source, nullptr, 0);
	const SDL_Rect red{0, 0, 1, 2};
	SDL_FillRect(source, &red, 0xFFFF0000);
	SDL_Surface *result = ScaleSurfaceSmooth(source, {0, 0, 4, 2}, {2, 1});
	const Uint32 *pixels = static_cast<const Uint32 *>(result->pixels);
	CHECK(pixels[0] == 0x80FF0000);
	CHECK(pixels[1] == 0);
	SDL_FreeSurface(result);
	SDL_FreeSurface(source);
}

namespace {
SDL_Surface *Indexed()
{
	SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, 4, 4, 8, SDL_PIXELFORMAT_INDEX8);
	SDL_Color colors[3] = {{0, 0, 0, 255}, {200, 0, 0, 255}, {0, 200, 0, 255}};
	SDL_SetPaletteColors(surface->format->palette, colors, 0, 3);
	return surface;
}
}

TEST_CASE("panel layout: the scaled icons are found by their pixels, not by address or palette")
{
	ScaledFrameCache cache;
	SDL_Surface *icon = Indexed();
	const SDL_Rect whole{0, 0, 4, 4};
	SDL_FillRect(icon, nullptr, 1);
	const Uint32 red = *static_cast<Uint32 *>(cache.Get(icon, whole, {2, 2})->pixels);
	// another picture at the same address with the same palette
	SDL_FillRect(icon, nullptr, 2);
	const Uint32 green = *static_cast<Uint32 *>(cache.Get(icon, whole, {2, 2})->pixels);
	CHECK(red != green);
	CHECK(cache.Size() == 2);
	// a palette entry that no pixel uses (colour cycling elsewhere) makes nothing new
	SDL_Color blue{0, 0, 200, 255};
	SDL_SetPaletteColors(icon->format->palette, &blue, 1, 1);
	cache.Get(icon, whole, {2, 2});
	CHECK(cache.Size() == 2);
	// one that is used does
	SDL_SetPaletteColors(icon->format->palette, &blue, 2, 1);
	cache.Get(icon, whole, {2, 2});
	CHECK(cache.Size() == 3);
	// the limit holds
	for (int i = 1; i < 2 * static_cast<int>(ScaledFrameCache::Limit); ++i) {
		cache.Get(icon, whole, {i % 700 + 1, i / 700 + 1});
		REQUIRE(cache.Size() <= ScaledFrameCache::Limit);
	}
	SDL_FreeSurface(icon);
}
