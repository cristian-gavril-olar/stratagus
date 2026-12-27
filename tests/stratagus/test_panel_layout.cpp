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
