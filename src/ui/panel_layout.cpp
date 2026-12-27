#include "stratagus.h"

#include "panel_layout.h"

#include <algorithm>

std::optional<NoSelectionStatsLayout> NoSelectionLayout;
std::optional<PixelPos> PopupAnchor;
int ResourceIconHeight = 0;

std::string ShortenText(const std::string &text, int maxWidth,
                        const std::function<int(const std::string &)> &width)
{
	if (width(text) <= maxWidth) {
		return text;
	}
	size_t length = text.size();
	while (length > 0) {
		--length;
		// never cut inside a UTF-8 character
		while (length > 0 && (static_cast<unsigned char>(text[length]) & 0xC0) == 0x80) {
			--length;
		}
		std::string shorter = text.substr(0, length) + "...";
		if (width(shorter) <= maxWidth) {
			return shorter;
		}
	}
	return "...";
}

PixelPos AnchoredPopupPos(const PixelPos &anchor, const PixelSize &popup, const PixelSize &screen)
{
	return PixelPos(std::max(0, std::min(anchor.x - popup.x, screen.x - popup.x)),
	                std::max(0, std::min(anchor.y - popup.y, screen.y - popup.y)));
}

SDL_Surface *ScaleSurfaceSmooth(SDL_Surface *source, const SDL_Rect &from, const PixelSize &size)
{
	// transparent pixels (colour key or alpha) stay transparent: the blit skips or copies them
	SDL_Surface *cut = SDL_CreateRGBSurfaceWithFormat(0, from.w, from.h, 32, SDL_PIXELFORMAT_ARGB8888);
	SDL_Surface *result = SDL_CreateRGBSurfaceWithFormat(0, size.x, size.y, 32, SDL_PIXELFORMAT_ARGB8888);
	SDL_FillRect(cut, nullptr, 0);
	SDL_BlendMode mode;
	SDL_GetSurfaceBlendMode(source, &mode);
	SDL_SetSurfaceBlendMode(source, SDL_BLENDMODE_NONE);
	SDL_Rect src = from;
	SDL_BlitSurface(source, &src, cut, nullptr);
	SDL_SetSurfaceBlendMode(source, mode);

	// average of the covered source area, colours weighted by their alpha
	const double sx = static_cast<double>(from.w) / size.x;
	const double sy = static_cast<double>(from.h) / size.y;
	for (int y = 0; y < size.y; ++y) {
		Uint32 *out = reinterpret_cast<Uint32 *>(static_cast<Uint8 *>(result->pixels) + y * result->pitch);
		for (int x = 0; x < size.x; ++x) {
			double a = 0, r = 0, g = 0, b = 0;
			for (int v = static_cast<int>(y * sy); v < from.h && v < (y + 1) * sy; ++v) {
				const double hy = std::min<double>(v + 1, (y + 1) * sy) - std::max<double>(v, y * sy);
				const Uint32 *in = reinterpret_cast<const Uint32 *>(static_cast<Uint8 *>(cut->pixels) + v * cut->pitch);
				for (int u = static_cast<int>(x * sx); u < from.w && u < (x + 1) * sx; ++u) {
					const double wx = std::min<double>(u + 1, (x + 1) * sx) - std::max<double>(u, x * sx);
					const Uint32 p = in[u];
					const double weight = wx * hy * (p >> 24);
					a += weight;
					r += weight * ((p >> 16) & 0xFF);
					g += weight * ((p >> 8) & 0xFF);
					b += weight * (p & 0xFF);
				}
			}
			const double area = sx * sy;
			out[x] = a <= 0 ? 0
			         : (static_cast<Uint32>(a / area + 0.5) << 24) | (static_cast<Uint32>(r / a + 0.5) << 16)
			           | (static_cast<Uint32>(g / a + 0.5) << 8) | static_cast<Uint32>(b / a + 0.5);
		}
	}
	SDL_FreeSurface(cut);
	SDL_SetSurfaceBlendMode(result, SDL_BLENDMODE_BLEND);
	return result;
}
