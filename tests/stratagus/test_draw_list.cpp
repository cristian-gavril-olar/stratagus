#include <doctest.h>

#include "stratagus.h"

#include "draw_list.h"

#include <string>
#include <vector>

namespace
{
DrawList::Mask FromRows(const std::vector<std::string> &rows)
{
	DrawList::Mask mask(static_cast<int>(rows[0].size()), static_cast<int>(rows.size()));
	for (int y = 0; y < mask.H; ++y) {
		for (int x = 0; x < mask.W; ++x) {
			if (rows[y][x] == '#') {
				mask.Set(x, y);
			}
		}
	}
	return mask;
}

/// '.' nothing, 'e' dark edge, 't' team colour
std::vector<std::string> ToRows(const std::vector<uint8_t> &out, int w)
{
	std::vector<std::string> rows(out.size() / w, std::string(w, '.'));
	for (size_t i = 0; i < out.size(); ++i) {
		rows[i / w][i % w] = out[i] == DrawList::Edge ? 'e' : out[i] == DrawList::Team ? 't' : '.';
	}
	return rows;
}

const std::vector<std::string> Body = {
	"########",
	"########",
	"########",
	"########",
	"########",
	"########",
	"########",
	"########",
};
}

TEST_CASE("DrawList outline: width per scale (D16)")
{
	CHECK(DrawList::OutlineWidth(32) == 2);
	CHECK(DrawList::OutlineWidth(48) == 2);
	CHECK(DrawList::OutlineWidth(64) == 3);
}

TEST_CASE("DrawList outline: in front, nothing is covered, nothing is drawn")
{
	const DrawList::Mask shape = FromRows(Body);
	for (int width : {2, 3}) {
		for (uint8_t v : DrawList::OutlinePixels(shape, DrawList::Mask(8, 8), width)) {
			CHECK(v == DrawList::None);
		}
	}
}

TEST_CASE("DrawList outline: fully hidden and partly hidden")
{
	const DrawList::Mask shape = FromRows(Body);
	CHECK(ToRows(DrawList::OutlinePixels(shape, shape, 2), 8) == std::vector<std::string>{
		"eeeeeeee",
		"etttttte",
		"et....te",
		"et....te",
		"et....te",
		"et....te",
		"etttttte",
		"eeeeeeee"});
	CHECK(ToRows(DrawList::OutlinePixels(shape, shape, 3), 8) == std::vector<std::string>{
		"eeeeeeee",
		"etttttte",
		"etttttte",
		"ett..tte",
		"ett..tte",
		"etttttte",
		"etttttte",
		"eeeeeeee"});

	// only the right half is behind something: the line stays on that half, and the cut itself gets no line
	const DrawList::Mask half = FromRows({
		"....####", "....####", "....####", "....####", "....####", "....####", "....####", "....####"});
	CHECK(ToRows(DrawList::OutlinePixels(shape, half, 2), 8) == std::vector<std::string>{
		"....eeee",
		"....ttte",
		"......te",
		"......te",
		"......te",
		"......te",
		"....ttte",
		"....eeee"});
}

TEST_CASE("DrawList outline: stacked covers act as their union, and holes in the shape are a boundary")
{
	const DrawList::Mask shape = FromRows({
		"#####",
		"#####",
		"##.##",
		"#####",
		"#####"});
	// two occluders, one over the top two rows and one over the bottom row
	const DrawList::Mask covered = FromRows({
		"#####",
		"#####",
		".....",
		".....",
		"#####"});
	CHECK(ToRows(DrawList::OutlinePixels(shape, covered, 2), 5) == std::vector<std::string>{
		"eeeee",
		"eeeee",
		".....",
		".....",
		"eeeee"});
}

TEST_CASE("DrawList: items are kept in the order drawn and cleared for the next frame")
{
	DrawList::Clear();
	for (int i = 0; i < 3; ++i) {
		DrawList::Item item;
		item.Frame = i;
		item.Pos = PixelPos(10 * i, 20 * i);
		DrawList::Add(item);
	}
	REQUIRE(DrawList::Items().size() == 3);
	for (int i = 0; i < 3; ++i) {
		CHECK(DrawList::Items()[i].Frame == i);
		CHECK(DrawList::Items()[i].Pos.x == 10 * i);
	}
	DrawList::Clear();
	CHECK(DrawList::Items().empty());
}
