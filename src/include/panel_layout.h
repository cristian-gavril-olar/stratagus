#ifndef __PANEL_LAYOUT_H__
#define __PANEL_LAYOUT_H__

// Optional positions for parts of the interface that the engine otherwise places itself.
// Nothing here is set by default, and then the engine draws as it always did.

#include "vec2i.h"

#include <SDL.h>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>

/// The statistics of the info panel when nothing is selected. Positions are relative to the panel.
struct NoSelectionStatsLayout {
	PixelPos Cycle;       /// the word "Cycle:"
	PixelPos Players;     /// the colour box of the first player
	int Right = 0;        /// right edge of the numbers
	int LineHeight = 14;  /// from one player to the next
	int Box = 12;         /// size of the colour box
	int Gap = 8;          /// between the box and the name, and between the name and the score
	std::string EnemyColor; /// font colour of enemy names; empty: the usual red
};

extern std::optional<NoSelectionStatsLayout> NoSelectionLayout;
/// height of the resource icons in the resource bar and the status line; 0: as their picture is
extern int ResourceIconHeight;
/// bottom right corner of the button popups; unset: above the button
extern std::optional<PixelPos> PopupAnchor;

/// @p text, or its beginning followed by "..." so that it is not wider than @p maxWidth
std::string ShortenText(const std::string &text, int maxWidth,
                        const std::function<int(const std::string &)> &width);

/// top left corner of a popup whose bottom right corner is @p anchor, kept on the screen
PixelPos AnchoredPopupPos(const PixelPos &anchor, const PixelSize &popup, const PixelSize &screen);

/// a new 32 bit picture of the part @p from of @p source, smoothly scaled to @p size
SDL_Surface *ScaleSurfaceSmooth(SDL_Surface *source, const SDL_Rect &from, const PixelSize &size);

/// Scaled copies of pictures, found again by what is IN them: a new map may put another picture at the same
/// address, and colour cycling changes palettes while the game runs.
class ScaledFrameCache
{
public:
	static constexpr size_t Limit = 512; /// more entries than this: start over

	/// the part @p from of @p source scaled to @p size; the surface belongs to the cache
	SDL_Surface *Get(SDL_Surface *source, const SDL_Rect &from, const PixelSize &size);
	size_t Size() const { return entries.size(); }

	/// what the key is made of: the colours of the pixels as drawn, and both sizes
	static uint64_t ContentKey(SDL_Surface *source, const SDL_Rect &from, const PixelSize &size);

private:
	std::map<uint64_t, std::unique_ptr<SDL_Surface, void (*)(SDL_Surface *)>> entries;
};

/// what the scaled icons have cost so far, for the test hook
struct ScaledIconCost {
	size_t entries = 0;
	uint64_t calls = 0;
	uint64_t ticks = 0; /// SDL performance counter
};
extern ScaledIconCost ScaledIconStats;

#endif
