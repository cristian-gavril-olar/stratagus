#include "stratagus.h"

#include "panel_layout.h"

#include <algorithm>

std::optional<NoSelectionStatsLayout> NoSelectionLayout;
std::optional<PixelPos> PopupAnchor;
int ResourceIconHeight = 0;
ScaledIconCost ScaledIconStats;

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

uint64_t ScaledFrameCache::ContentKey(SDL_Surface *source, const SDL_Rect &from, const PixelSize &size)
{
	uint64_t key = 1469598103934665603ULL;
	const auto add = [&](uint32_t value) { key = (key ^ value) * 1099511628211ULL; };
	add(from.w);
	add(from.h);
	add(size.x);
	add(size.y);

	Uint32 colorKey = 0;
	const bool keyed = SDL_GetColorKey(source, &colorKey) == 0;
	const int bytes = source->format->BytesPerPixel;
	SDL_LockSurface(source);
	for (int y = from.y; y < from.y + from.h && y < source->h; ++y) {
		const Uint8 *p = static_cast<const Uint8 *>(source->pixels) + y * source->pitch + from.x * bytes;
		for (int x = from.x; x < from.x + from.w && x < source->w; ++x, p += bytes) {
			Uint32 pixel = 0;
			memcpy(&pixel, p, bytes); // the used bytes of the pixel, on the little endian machines we build for
			if (keyed && pixel == colorKey) {
				add(0);
				continue;
			}
			Uint8 r, g, b, a;
			SDL_GetRGBA(pixel, source->format, &r, &g, &b, &a);
			add((static_cast<uint32_t>(a) << 24) | (r << 16) | (g << 8) | b);
		}
	}
	SDL_UnlockSurface(source);
	return key;
}

SDL_Surface *ScaledFrameCache::Get(SDL_Surface *source, const SDL_Rect &from, const PixelSize &size)
{
	const uint64_t key = ContentKey(source, from, size);
	auto it = entries.find(key);
	if (it == entries.end()) {
		if (entries.size() >= Limit) {
			entries.clear();
		}
		it = entries.emplace(key, std::unique_ptr<SDL_Surface, void (*)(SDL_Surface *)>(
		                              ScaleSurfaceSmooth(source, from, size), SDL_FreeSurface)).first;
	}
	return it->second.get();
}
