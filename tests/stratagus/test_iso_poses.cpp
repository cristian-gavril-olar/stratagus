//      _________ __                 __
//      Stratagus - A free fantasy real time strategy game engine
/**@name test_iso_poses.cpp - A-4.G: the index of the in-between picture during a wait. */
//
//      (c) Copyright 2026 by the Stratagus project contributors
//
//      This program is free software; you can redistribute it and/or modify
//      it under the terms of the GNU General Public License as published by
//      the Free Software Foundation; only version 2 of the License.
//
//      This program is distributed in the hope that it will be useful,
//      but WITHOUT ANY WARRANTY; without even the implied warranty of
//      MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//      GNU General Public License for more details.
//

#include <doctest.h>

#include "iso_overlay.h"

TEST_CASE("ISO POSES the first cycle of a wait shows the first picture")
{
	CHECK(IsoOverlay::PoseIndex(0, 25, 3) == 0);
	CHECK(IsoOverlay::PoseIndex(0, 25, 1) == 0);
}

TEST_CASE("ISO POSES the pictures split the wait in order")
{
	// a wait of 9 cycles over 3 pictures: 0-2 first, 3-5 second, 6-8 third
	CHECK(IsoOverlay::PoseIndex(2, 9, 3) == 0);
	CHECK(IsoOverlay::PoseIndex(3, 9, 3) == 1);
	CHECK(IsoOverlay::PoseIndex(5, 9, 3) == 1);
	CHECK(IsoOverlay::PoseIndex(6, 9, 3) == 2);
	CHECK(IsoOverlay::PoseIndex(8, 9, 3) == 2);
}

TEST_CASE("ISO POSES the last cycle and beyond stay on the last picture")
{
	CHECK(IsoOverlay::PoseIndex(7, 7, 4) == 3);
	CHECK(IsoOverlay::PoseIndex(12, 7, 4) == 3);
}

TEST_CASE("ISO POSES a total of zero or less, or no pictures, gives index zero without a division")
{
	CHECK(IsoOverlay::PoseIndex(5, 0, 4) == 0);
	CHECK(IsoOverlay::PoseIndex(5, -3, 4) == 0);
	CHECK(IsoOverlay::PoseIndex(5, 10, 0) == 0);
}

TEST_CASE("ISO POSES a negative elapsed time gives the first picture")
{
	CHECK(IsoOverlay::PoseIndex(-4, 10, 5) == 0);
}

#include "animation/animation_wait.h"
#include "util.h"

TEST_CASE("ISO POSES a random wait is recognised, and reading it does not draw from the sync random generator")
{
	CAnimation_Wait random;
	random.Init("r 5", nullptr);
	CAnimation_Wait plain;
	plain.Init("7", nullptr);
	const unsigned seed = SyncRandSeed;
	CHECK(random.IsRandom());
	CHECK_FALSE(plain.IsRandom());
	CHECK(SyncRandSeed == seed);
}


// MOV stage 1: the in-between decision (iso_pose.h), pure.

#include "iso_pose.h"
#include "animation/animation_goto.h"
#include "animation/animation_randomgoto.h"
#include "animation/animation_randomrotate.h"
#include "animation/animation_label.h"
#include "animation/animation_randomwait.h"

#include <map>

namespace {

using Anims = std::vector<std::unique_ptr<CAnimation>>;

/// frame 5, move 3, wait 1, frame 5, move 3, wait 2: the doubled step of the worker walk.
Anims DoubledWalk()
{
	Anims anims;
	for (int i = 0; i < 6; ++i) {
		const char *const opcode = i % 3 == 0 ? "5" : (i % 3 == 1 ? "3" : (i == 2 ? "1" : "2"));
		if (i % 3 == 0) {
			auto frame = std::make_unique<CAnimation_Frame>();
			frame->Init(opcode, nullptr);
			anims.push_back(std::move(frame));
		} else if (i % 3 == 1) {
			auto move = std::make_unique<CAnimation_Move>();
			move->Init(opcode, nullptr);
			anims.push_back(std::move(move));
		} else {
			auto wait = std::make_unique<CAnimation_Wait>();
			wait->Init(opcode, nullptr);
			anims.push_back(std::move(wait));
		}
	}
	return anims;
}

/// The standing animation of the game data (scripts/anim.lua UnitStill).
Anims StandingStill()
{
	Anims anims;
	auto frame = std::make_unique<CAnimation_Frame>();
	frame->Init("0", nullptr);
	anims.push_back(std::move(frame));
	auto wait = std::make_unique<CAnimation_Wait>();
	wait->Init("4", nullptr);
	anims.push_back(std::move(wait));
	auto randomGoto = std::make_unique<CAnimation_RandomGoto>();
	randomGoto->Init("99 no-rotate", nullptr);
	anims.push_back(std::move(randomGoto));
	auto randomRotate = std::make_unique<CAnimation_RandomRotate>();
	randomRotate->Init("1", nullptr);
	anims.push_back(std::move(randomRotate));
	auto label = std::make_unique<CAnimation_Label>();
	label->Init("no-rotate", nullptr);
	anims.push_back(std::move(label));
	auto wait1 = std::make_unique<CAnimation_Wait>();
	wait1->Init("1", nullptr);
	anims.push_back(std::move(wait1));
	return anims;
}

const std::map<std::string, std::vector<int>> &WalkPoses()
{
	static const std::map<std::string, std::vector<int>> poses = {
		{"0", {0, 95}},
		{"5", {5, 100}},
		{"10", {10, 105}},
		{"15", {15, 110}},
		{"20", {20, 115}},
	};
	return poses;
}

/// Cycles per wait opcode, given in animation order (defaults to 1).
std::function<int(const CAnimation_Wait &)> CyclesInOrder(const Anims &anims, std::vector<int> cycles)
{
	std::map<const CAnimation_Wait *, int> byAddress;
	std::size_t n = 0;
	for (const auto &a : anims) {
		if (const auto *w = dynamic_cast<const CAnimation_Wait *>(a.get())) {
			byAddress[w] = n < cycles.size() ? cycles[n] : 1;
			++n;
		}
	}
	return [byAddress](const CAnimation_Wait &w) {
		const auto it = byAddress.find(&w);
		return it != byAddress.end() ? it->second : 1;
	};
}

IsoPoseQuery Query(const Anims &anims, std::size_t anim, int wait, int drawnFrame = 5)
{
	IsoPoseQuery q;
	q.currAnim = &anims;
	q.moveAnim = &anims; // the gate: the playing animation must be the Move one
	q.stillAnim = nullptr; // set explicitly where the Still rule is under test
	q.anim = anim;
	q.wait = wait;
	q.drawnFrame = drawnFrame;
	q.overlayActive = true;
	q.isoView = true;
	q.poses = &WalkPoses();
	q.cyclesOf = CyclesInOrder(anims, {1, 2});
	return q;
}

} // namespace

TEST_CASE("MOV POSES a standing animation never leaves the raw frame 0")
{
	const Anims still = StandingStill();
	const Anims walk = DoubledWalk();
	// The gate: the playing animation is Still, not Move. Every state of the
	// standing loop keeps the raw frame, so no foot flipping.
	for (std::size_t anim = 0; anim < still.size(); ++anim) {
		for (const int wait : {0, 1, 4}) {
			IsoPoseQuery q = Query(still, anim, wait, 0);
			q.currAnim = &still;
			q.moveAnim = &walk;
			CHECK_FALSE(IsoPosePicture(q).has_value());
		}
	}
}

TEST_CASE("MOV POSES an attack animation keeps its raw frames (no recovery leakage)")
{
	const Anims attack = StandingStill(); // any animation that is not the Move one
	const Anims walk = DoubledWalk();
	IsoPoseQuery q = Query(attack, 1, 2, 45);
	q.currAnim = &attack;
	q.moveAnim = &walk;
	CHECK_FALSE(IsoPosePicture(q).has_value());
}

TEST_CASE("MOV POSES the doubled frame step is one run, not a restart")
{
	const Anims walk = DoubledWalk();
	const auto cycles = CyclesInOrder(walk, {1, 2});

	// Mid first wait (1 cycle, nothing consumed yet): the first picture.
	CHECK(IsoPosePicture(Query(walk, 2, 1, 5)) == std::optional<int>(5));

	// First cycle of the second wait: the merged run has 1 + 2 = 3 cycles,
	// elapsed 1: still the first picture of the run (the old code restarted
	// the list here).
	CHECK(IsoPosePicture(Query(walk, 5, 2, 5)) == std::optional<int>(5));

	// Second cycle of the second wait: elapsed 2 of 3: the second picture.
	CHECK(IsoPosePicture(Query(walk, 5, 1, 5)) == std::optional<int>(100));

	// The state wrapped to the not yet executed first opcode (or the
	// animation was just reset): ambiguous, the raw frame stays.
	CHECK_FALSE(IsoPoseRun(walk, 0, 0, cycles).has_value());
	CHECK_FALSE(IsoPosePicture(Query(walk, 0, 0, 5)).has_value());
}

TEST_CASE("MOV POSES a run never crosses a label, goto or random wait")
{
	// frame 5, wait 1, label, frame 5, wait 2: two separate single-step runs.
	Anims anims;
	auto frame1 = std::make_unique<CAnimation_Frame>();
	frame1->Init("5", nullptr);
	anims.push_back(std::move(frame1));
	auto wait1 = std::make_unique<CAnimation_Wait>();
	wait1->Init("1", nullptr);
	anims.push_back(std::move(wait1));
	auto label = std::make_unique<CAnimation_Label>();
	label->Init("speed", nullptr);
	anims.push_back(std::move(label));
	auto frame2 = std::make_unique<CAnimation_Frame>();
	frame2->Init("5", nullptr);
	anims.push_back(std::move(frame2));
	auto wait2 = std::make_unique<CAnimation_Wait>();
	wait2->Init("2", nullptr);
	anims.push_back(std::move(wait2));

	// Inside the second step's wait, nothing consumed yet: the run is only
	// that step (total 2), elapsed 0: the first picture again, by design of
	// the separate blocks.
	const auto run = IsoPoseRun(anims, 4, 2, CyclesInOrder(anims, {1, 2}));
	REQUIRE(run.has_value());
	CHECK(run->frameStep == 3);
	CHECK(run->previous == -1); // the label blocks the previous lookup
	CHECK(run->elapsed == 0);
	CHECK(run->total == 2);
	CHECK(IsoPosePicture(Query(anims, 4, 2, 5)) == std::optional<int>(5));
	// One of the two cycles consumed: the second picture.
	CHECK(IsoPosePicture(Query(anims, 4, 1, 5)) == std::optional<int>(100));

	// A random wait is never split: raw frame.
	Anims randomAnims;
	auto frame3 = std::make_unique<CAnimation_Frame>();
	frame3->Init("5", nullptr);
	randomAnims.push_back(std::move(frame3));
	auto randomWait = std::make_unique<CAnimation_RandomWait>();
	randomWait->Init("r 5", nullptr);
	randomAnims.push_back(std::move(randomWait));
	CHECK_FALSE(IsoPoseRun(randomAnims, 1, 1, CyclesInOrder(randomAnims, {})).has_value());
}

TEST_CASE("MOV POSES the previous-step key works inside one block and the facing sign is preserved")
{
	const Anims walk = DoubledWalk();
	// Mirrored frame -6 (stored 5, step 5), first picture: -(100)-1 = -101.
	CHECK(IsoPosePicture(Query(walk, 5, 1, -6)) == std::optional<int>(-101));
	// Second picture: -(5)-1 = -6.
	CHECK(IsoPosePicture(Query(walk, 5, 2, -6)) == std::optional<int>(-6));
	// A frame without a pose list keeps the raw mirrored frame (-46: stored
	// 45, step 45, no list).
	CHECK_FALSE(IsoPosePicture(Query(walk, 5, 1, -46)).has_value());
}

TEST_CASE("MOV POSES guards: unknown state, no frames, variable frame, no list, switches")
{
	const Anims walk = DoubledWalk();
	// Out of range state.
	CHECK_FALSE(IsoPoseRun(walk, 99, 1, CyclesInOrder(walk, {})).has_value());
	// An animation without frame opcodes.
	Anims noFrames;
	auto wait = std::make_unique<CAnimation_Wait>();
	wait->Init("3", nullptr);
	noFrames.push_back(std::move(wait));
	CHECK_FALSE(IsoPoseRun(noFrames, 0, 1, CyclesInOrder(noFrames, {})).has_value());
	// A variable frame is never split.
	Anims variable;
	auto varFrame = std::make_unique<CAnimation_Frame>();
	varFrame->Init("5 hull", nullptr);
	variable.push_back(std::move(varFrame));
	CHECK_FALSE(IsoPoseRun(variable, 0, 1, CyclesInOrder(variable, {})).has_value());
	// No pose declaration for the frame: raw.
	CHECK_FALSE(IsoPosePicture(Query(walk, 2, 1, 45)).has_value());
	// The pose switch off: raw.
	IsoPoseQuery off = Query(walk, 2, 1, 5);
	off.overlayActive = false;
	CHECK_FALSE(IsoPosePicture(off).has_value());
	// Not the isometric view: raw.
	IsoPoseQuery notIso = Query(walk, 2, 1, 5);
	notIso.isoView = false;
	CHECK_FALSE(IsoPosePicture(notIso).has_value());
	// A building: raw.
	IsoPoseQuery building = Query(walk, 2, 1, 5);
	building.building = true;
	CHECK_FALSE(IsoPosePicture(building).has_value());
}

TEST_CASE("MOV LAG a move spreads over its wait, one rounding, never backwards")
{
	const Anims walk = DoubledWalk(); // frame 5, move 3, wait 1, frame 5, move 3, wait 2
	const auto cycles = CyclesInOrder(walk, {1, 2});

	// The second step: move 3 over a wait of 2 cycles.
	// First remaining cycle: 3 * 2 / 2 = 3 pixels behind.
	CHECK(IsoMoveLag(walk, 5, 2, cycles) == std::optional<int>(3));
	// Last remaining cycle: 3 * 1 / 2 = 1.5 -> one rounding -> 2.
	CHECK(IsoMoveLag(walk, 5, 1, cycles) == std::optional<int>(2));

	// A plain 1-cycle wait can still be lagged when asked with its full wait.
	Anims oneMove;
	auto frame = std::make_unique<CAnimation_Frame>();
	frame->Init("5", nullptr);
	oneMove.push_back(std::move(frame));
	auto move = std::make_unique<CAnimation_Move>();
	move->Init("8", nullptr);
	oneMove.push_back(std::move(move));
	auto wait = std::make_unique<CAnimation_Wait>();
	wait->Init("4", nullptr);
	oneMove.push_back(std::move(wait));
	const auto oneCycles = CyclesInOrder(oneMove, {4});
	// 8 * 4 / 4 = 8 at the start, 8 * 1 / 4 = 2 near the end.
	CHECK(IsoMoveLag(oneMove, 2, 4, oneCycles) == std::optional<int>(8));
	CHECK(IsoMoveLag(oneMove, 2, 1, oneCycles) == std::optional<int>(2));
	// Monotone: never backwards as the wait is consumed.
	int previous = 9;
	for (int remaining = 4; remaining >= 1; --remaining) {
		const auto lag = IsoMoveLag(oneMove, 2, remaining, oneCycles);
		REQUIRE(lag.has_value());
		CHECK(*lag <= previous);
		previous = *lag;
	}
}

TEST_CASE("MOV LAG guards: no wait, random wait, variable move, no move, bad remaining")
{
	const Anims walk = DoubledWalk();
	const auto cycles = CyclesInOrder(walk, {1, 2});
	// Not mid-wait.
	CHECK_FALSE(IsoMoveLag(walk, 5, 0, cycles).has_value());
	// Out of range.
	CHECK_FALSE(IsoMoveLag(walk, 99, 2, cycles).has_value());
	// The current opcode is not a wait (a frame or a move).
	CHECK_FALSE(IsoMoveLag(walk, 0, 2, cycles).has_value());
	CHECK_FALSE(IsoMoveLag(walk, 1, 2, cycles).has_value());
	// A variable move value is never lagged.
	Anims variable;
	auto varFrame = std::make_unique<CAnimation_Frame>();
	varFrame->Init("5", nullptr);
	variable.push_back(std::move(varFrame));
	auto varMove = std::make_unique<CAnimation_Move>();
	varMove->Init("3 speed", nullptr);
	variable.push_back(std::move(varMove));
	auto wait = std::make_unique<CAnimation_Wait>();
	wait->Init("4", nullptr);
	variable.push_back(std::move(wait));
	CHECK_FALSE(IsoMoveLag(variable, 2, 2, CyclesInOrder(variable, {4})).has_value());
	// No move opcode since the last frame or wait: nothing to lag.
	Anims noMove;
	auto frame2 = std::make_unique<CAnimation_Frame>();
	frame2->Init("5", nullptr);
	noMove.push_back(std::move(frame2));
	auto wait2 = std::make_unique<CAnimation_Wait>();
	wait2->Init("4", nullptr);
	noMove.push_back(std::move(wait2));
	CHECK_FALSE(IsoMoveLag(noMove, 1, 2, CyclesInOrder(noMove, {4})).has_value());
	// Remaining above the wait's cycles: inconsistent, no lag.
	Anims beyond;
	auto frame3 = std::make_unique<CAnimation_Frame>();
	frame3->Init("5", nullptr);
	beyond.push_back(std::move(frame3));
	auto move3 = std::make_unique<CAnimation_Move>();
	move3->Init("8", nullptr);
	beyond.push_back(std::move(move3));
	auto wait3 = std::make_unique<CAnimation_Wait>();
	wait3->Init("4", nullptr);
	beyond.push_back(std::move(wait3));
	CHECK_FALSE(IsoMoveLag(beyond, 2, 5, CyclesInOrder(beyond, {4})).has_value());
}


TEST_CASE("MOV POSES the Still animation stays plain even when it is also declared as Move")
{
	const Anims still = StandingStill();
	IsoPoseQuery q = Query(still, 1, 3, 0);
	q.stillAnim = &still;
	CHECK_FALSE(IsoPosePicture(q).has_value());
}

TEST_CASE("MOV POSES a non-Move chop keeps its declared poses above step 20, with the trailing step 25 merged once")
{
	// The chop shape: frame 45, wait 2, frame 25, wait 1, frame 25, wait 2.
	Anims chop;
	auto frame45 = std::make_unique<CAnimation_Frame>();
	frame45->Init("45", nullptr);
	chop.push_back(std::move(frame45));
	auto wait2 = std::make_unique<CAnimation_Wait>();
	wait2->Init("2", nullptr);
	chop.push_back(std::move(wait2));
	auto frame25a = std::make_unique<CAnimation_Frame>();
	frame25a->Init("25", nullptr);
	chop.push_back(std::move(frame25a));
	auto wait1 = std::make_unique<CAnimation_Wait>();
	wait1->Init("1", nullptr);
	chop.push_back(std::move(wait1));
	auto frame25b = std::make_unique<CAnimation_Frame>();
	frame25b->Init("25", nullptr);
	chop.push_back(std::move(frame25b));
	auto wait2b = std::make_unique<CAnimation_Wait>();
	wait2b->Init("2", nullptr);
	chop.push_back(std::move(wait2b));

	const Anims walk = DoubledWalk();
	const Anims still = StandingStill();
	const std::map<std::string, std::vector<int>> chopPoses = {
		{"45", {45, 85}},
		{"45-25", {90, 25}},
	};

	auto chopQuery = [&](std::size_t anim, int wait, int drawnFrame) {
		IsoPoseQuery q = Query(chop, anim, wait, drawnFrame);
		q.currAnim = &chop;
		q.moveAnim = &walk;
		q.stillAnim = &still;
		q.poses = &chopPoses;
		q.cyclesOf = CyclesInOrder(chop, {2, 1, 2});
		return q;
	};

	// The axe rises over the frame-45 wait (scale-8 waits, two cycles).
	CHECK(IsoPosePicture(chopQuery(1, 2, 45)) == std::optional<int>(45));
	CHECK(IsoPosePicture(chopQuery(1, 1, 45)) == std::optional<int>(85));

	// The two trailing frame-25 steps are one run with the previous-step key
	// "45-25": 90 then 25, played once, not restarted per step.
	const auto run = IsoPoseRun(chop, 5, 2, CyclesInOrder(chop, {2, 1, 2}));
	REQUIRE(run.has_value());
	CHECK(run->frameStep == 4);
	CHECK(run->previous == 45);
	CHECK(run->elapsed == 1);
	CHECK(run->total == 3);
	CHECK(IsoPosePicture(chopQuery(5, 2, 25)) == std::optional<int>(90));
	CHECK(IsoPosePicture(chopQuery(5, 1, 25)) == std::optional<int>(25));

	// The facing sign survives the chop rows.
	CHECK(IsoPosePicture(chopQuery(1, 1, -46)) == std::optional<int>(-86));
	CHECK(IsoPosePicture(chopQuery(5, 1, -26)) == std::optional<int>(-26));

	// Walk rows stay suppressed outside Move: frame-0 recovery and any walk
	// step in a non-Move animation draw raw.
	CHECK_FALSE(IsoPosePicture(chopQuery(3, 1, 0)).has_value());
	Anims recovery;
	auto frame0 = std::make_unique<CAnimation_Frame>();
	frame0->Init("0", nullptr);
	recovery.push_back(std::move(frame0));
	auto wait3 = std::make_unique<CAnimation_Wait>();
	wait3->Init("2", nullptr);
	recovery.push_back(std::move(wait3));
	IsoPoseQuery rec = Query(recovery, 1, 1, 0);
	rec.currAnim = &recovery;
	rec.moveAnim = &walk;
	rec.stillAnim = &still;
	CHECK_FALSE(IsoPosePicture(rec).has_value());
}

TEST_CASE("MOV LAG the drawn position never moves backwards across a move-to-wait transition")
{
	// frame 5, move 8, wait 4, frame 5, move 8, wait 4: one direction, two
	// steps. Drawn offset along the path from the start: the real position is
	// already at move's end, the figure is drawn lag pixels behind it.
	Anims walk;
	for (int i = 0; i < 6; ++i) {
		if (i % 3 == 0) {
			auto frame = std::make_unique<CAnimation_Frame>();
			frame->Init("5", nullptr);
			walk.push_back(std::move(frame));
		} else if (i % 3 == 1) {
			auto move = std::make_unique<CAnimation_Move>();
			move->Init("8", nullptr);
			walk.push_back(std::move(move));
		} else {
			auto wait = std::make_unique<CAnimation_Wait>();
			wait->Init("4", nullptr);
			walk.push_back(std::move(wait));
		}
	}
	const auto cycles = CyclesInOrder(walk, {4, 4});

	int drawn = 0; // along the path, map pixels from the start
	int previousDrawn = drawn - 1; // force the first check to pass strictly
	for (int step = 0; step < 2; ++step) {
		drawn += 8; // DoActionMove applied the move of this step at once
		for (int remaining = 3; remaining >= 1; --remaining) {
			const auto lag = IsoMoveLag(walk, 3 * step + 2, remaining, cycles);
			REQUIRE(lag.has_value());
			drawn -= *lag; // the figure is drawn lag pixels back
			CHECK(drawn >= previousDrawn); // never backwards
			previousDrawn = drawn;
			drawn += *lag; // restore the real position for the next cycle
		}
	}
	// The lag starts near N and ends near 0 within each wait.
	CHECK(IsoMoveLag(walk, 2, 3, cycles) == std::optional<int>(6));
	CHECK(IsoMoveLag(walk, 2, 1, cycles) == std::optional<int>(2));
}


