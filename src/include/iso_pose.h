//       _________ __                 __
//      /   _____//  |_____________ _/  |______ _/  |______ _/  |______
//  ______________________                           ______________________
//                        T H E   W A R   B E G I N S
//         Stratagus - A free fantasy real time strategy game engine
//
/**@name iso_pose.h - MOV: the in-between picture decision, pure and testable. */
//
//      Stage 1 of the jerky-movement fix (handover
//      build/evidence/MOV/HANDOVER-jerky-movement.md, Astra report A4.G/MOV):
//
//      - The walk rows (steps 0-20) apply to the Move animation only:
//        standing (Still) is always plain, and outside Move the walk rows
//        are suppressed (attack recovery on frame 0 included), so a standing
//        figure no longer flips between foot positions. Declared non-walk
//        poses (steps above 20, chop, repair, merged trailing steps) still
//        apply to the other animations, with the wait scale 8 as before.
//      - Neighbouring frame steps with the same plain frame inside one linear
//        block are merged into one run: the pose list is not restarted per
//        frame step, the waits are summed.
//      - A run never crosses a label, goto, random wait or any other
//        non-linear opcode.
//      - The consumed wait is located by the engine state: Wait > 0 means the
//        opcode at Anim is mid-wait (current); Wait == 0 means Anim already
//        advanced to the next, not yet executed opcode, so the shown frame
//        belongs to the preceding frame step (including wrap, with guards:
//        ambiguous states keep the raw frame).
//
//      Pure functions: no globals, no unit, no drawing, no state. The caller
//      (unit_draw.cpp) reads the live unit and the overlay variant.
//
//      This program is free software; you can redistribute it and/or modify
//      it under the terms of the GNU General Public License as published by
//      the Free Software Foundation; only version 2 of the License.

#ifndef ISO_POSE_H
#define ISO_POSE_H

//@{

#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <stddef.h>
#include <string>
#include <vector>

#include "animation.h"
#include "animation/animation_frame.h"
#include "animation/animation_goto.h"
#include "animation/animation_label.h"
#include "animation/animation_move.h"
#include "animation/animation_wait.h"
#include "iso_overlay.h"

/// Everything the pose decision reads, gathered by the caller from the live
/// unit and type. Nothing here is modified.
struct IsoPoseQuery {
	const std::vector<std::unique_ptr<CAnimation>> *currAnim = nullptr; /// unit.Anim.CurrAnim
	const std::vector<std::unique_ptr<CAnimation>> *moveAnim = nullptr; /// type.Animations->Move
	const std::vector<std::unique_ptr<CAnimation>> *stillAnim = nullptr; /// type.Animations->Still
	std::size_t anim = 0;     /// unit.Anim.Anim
	int wait = 0;             /// unit.Anim.Wait: > 0 mid-wait on the current opcode, == 0 the opcode at anim is not yet executed
	int drawnFrame = 0;       /// the frame to draw, after the facing sign
	bool building = false;    /// type.Building
	bool overlayActive = false;
	bool isoView = false;
	const std::map<std::string, std::vector<int>> *poses = nullptr; /// the variant's pose lists
	/// cycles of a wait opcode for this unit at this scale (CAnimation_Wait::Cycles)
	std::function<int(const CAnimation_Wait &)> cyclesOf = [](const CAnimation_Wait &) { return 1; };
};

/// One merged run of equal plain frame steps.
struct IsoPoseRun {
	std::size_t frameStep = 0; /// the frame opcode that set the drawn frame
	int previous = -1;         /// plain step of the frame step before the run, -1 when none or across a block edge
	int elapsed = 0;           /// wait cycles consumed since the run started
	int total = 0;             /// all wait cycles of the merged run
};

/**
**  The merged run of equal plain frame steps behind the engine state, or
**  nullopt when the state is ambiguous (guards): the raw frame stays.
**
**  A run never crosses the animation's end-to-start boundary: the wrap is a
**  block edge, like a label.
**
**  @param anims    the animation opcodes (unit.Anim.CurrAnim)
**  @param anim     unit.Anim.Anim
**  @param wait     unit.Anim.Wait: > 0 mid-wait on the current opcode,
**                  == 0 the opcode at anim is not yet executed
**  @param cyclesOf the cycles of a wait opcode for this unit at this scale
*/
inline std::optional<IsoPoseRun> IsoPoseRun(const std::vector<std::unique_ptr<CAnimation>> &anims,
											std::size_t anim, int wait,
											const std::function<int(const CAnimation_Wait &)> &cyclesOf)
{
	const std::size_t size = anims.size();
	if (size == 0 || anim >= size) {
		return std::nullopt;
	}
	if (wait == 0 && anim == 0) {
		return std::nullopt; // a reset or a completed loop: ambiguous, raw frame
	}
	// The frame step this picture belongs to: the last executed frame opcode
	// at or before the current one. With Wait == 0 the opcode at anim has not
	// run yet, so the shown frame comes from before it.
	const std::size_t beginPos = wait > 0 ? anim : anim - 1;
	std::size_t frameStep = 0;
	bool found = false;
	for (std::size_t i = beginPos + 1; i-- > 0;) {
		if (dynamic_cast<const CAnimation_Frame *>(anims[i].get()) != nullptr) {
			frameStep = i;
			found = true;
			break;
		}
	}
	if (!found) {
		return std::nullopt;
	}
	const auto *frameAnim = dynamic_cast<const CAnimation_Frame *>(anims[frameStep].get());
	const auto startPlain = frameAnim->PlainFrame();
	if (!startPlain) {
		return std::nullopt; // a variable frame is never split
	}

	// Merge the run backwards: neighbouring frame steps with the same plain
	// frame, joined by plain waits and moves only, inside one linear block.
	std::size_t runStart = frameStep;
	for (std::size_t i = frameStep; i-- > 0;) {
		if (const auto *f = dynamic_cast<const CAnimation_Frame *>(anims[i].get())) {
			const auto plain = f->PlainFrame();
			if (plain && *plain == *startPlain) {
				runStart = i;
				continue;
			}
			break;
		}
		if (const auto *w = dynamic_cast<const CAnimation_Wait *>(anims[i].get())) {
			if (!w->IsRandom()) {
				continue;
			}
			break;
		}
		if (dynamic_cast<const CAnimation_Move *>(anims[i].get()) != nullptr) {
			continue;
		}
		break; // label, goto, sound, random and everything else: stop
	}

	// The frame step before the run, for a key such as "45-25". Same rule:
	// plain waits and moves only, nothing across a block edge.
	int previous = -1;
	for (std::size_t i = runStart; i-- > 0;) {
		if (const auto *f = dynamic_cast<const CAnimation_Frame *>(anims[i].get())) {
			if (const auto plain = f->PlainFrame()) {
				previous = *plain / 5 * 5;
			}
			break;
		}
		if (const auto *w = dynamic_cast<const CAnimation_Wait *>(anims[i].get())) {
			if (!w->IsRandom()) {
				continue;
			}
			break;
		}
		if (dynamic_cast<const CAnimation_Move *>(anims[i].get()) != nullptr) {
			continue;
		}
		break;
	}

	// Total: all waits of the whole run. Elapsed: the waits consumed up to
	// the engine state. When the state is past the run end (the next frame
	// step or block already began), the whole run counts as consumed.
	int total = 0;
	std::size_t runEnd = runStart; // one past the last opcode of the run, exclusive
	for (std::size_t i = runStart + 1; i < size; ++i) {
		if (const auto *f = dynamic_cast<const CAnimation_Frame *>(anims[i].get())) {
			const auto plain = f->PlainFrame();
			if (!plain || *plain != *startPlain) {
				break;
			}
			runEnd = i;
			continue;
		}
		if (const auto *w = dynamic_cast<const CAnimation_Wait *>(anims[i].get())) {
			if (w->IsRandom()) {
				break;
			}
			total += cyclesOf(*w);
			runEnd = i;
			continue;
		}
		if (dynamic_cast<const CAnimation_Move *>(anims[i].get()) != nullptr) {
			runEnd = i;
			continue;
		}
		break;
	}
	runEnd += 1; // exclusive

	int elapsed = 0;
	bool stateFound = false;
	for (std::size_t i = runStart + 1; i < runEnd && i < size; ++i) {
		if (i == anim) {
			stateFound = true;
			if (wait > 0) {
				const auto *w = dynamic_cast<const CAnimation_Wait *>(anims[i].get());
				if (w == nullptr || w->IsRandom()) {
					return std::nullopt; // inconsistent: a random or missing wait is never split
				}
				elapsed += cyclesOf(*w) - wait;
			}
			break;
		}
		if (const auto *w = dynamic_cast<const CAnimation_Wait *>(anims[i].get())) {
			if (!w->IsRandom()) {
				elapsed += cyclesOf(*w);
			}
			continue;
		}
	}
	if (wait > 0 && !stateFound) {
		return std::nullopt; // the mid-wait state is outside the run (past a block edge): raw frame
	}

	struct IsoPoseRun result;
	result.frameStep = frameStep;
	result.previous = previous;
	result.elapsed = std::max(0, std::min(elapsed, total));
	result.total = total;
	return result;
}

/**
**  MOV stage 2: the pixels the walking figure is drawn behind its real
**  position, so a move of N map pixels is spread over its wait of W cycles:
**  N * remaining / W, one rounding. The caller projects it along the last
**  consumed move's direction.
**
**  Guards return nullopt (draw at the real position): not mid-wait, the
**  current opcode is not a plain wait, a non-plain move value, no move since
**  the last frame or wait, or an inconsistent remaining time.
**
**  @param anims    the animation opcodes (unit.Anim.CurrAnim, the Move one)
**  @param anim     unit.Anim.Anim
**  @param wait     unit.Anim.Wait (> 0)
**  @param cyclesOf the cycles of a wait opcode for this unit at this scale
*/
inline std::optional<int> IsoMoveLag(const std::vector<std::unique_ptr<CAnimation>> &anims,
									 std::size_t anim, int wait,
									 const std::function<int(const CAnimation_Wait &)> &cyclesOf)
{
	if (anims.empty() || anim >= anims.size() || wait <= 0) {
		return std::nullopt;
	}
	const auto *current = dynamic_cast<const CAnimation_Wait *>(anims[anim].get());
	if (current == nullptr || current->IsRandom()) {
		return std::nullopt;
	}
	const int total = cyclesOf(*current);
	if (total <= 0 || wait > total) {
		return std::nullopt;
	}
	// The plain move pixels consumed with this wait: the move opcodes
	// directly before it, back to the last frame or wait opcode.
	int movePixels = 0;
	for (std::size_t i = anim; i-- > 0;) {
		if (const auto *move = dynamic_cast<const CAnimation_Move *>(anims[i].get())) {
			const auto plain = move->PlainMove();
			if (!plain) {
				return std::nullopt; // a variable move is never lagged
			}
			movePixels += *plain;
			continue;
		}
		break;
	}
	if (movePixels <= 0) {
		return std::nullopt;
	}
	const float offset = movePixels * static_cast<float>(wait) / static_cast<float>(total);
	return static_cast<int>(std::lround(offset));
}

/**
**  The picture of the frame step that plays now, or nullopt to keep the raw
**  drawn frame (no declaration, another animation, a guard hit).
*/
inline std::optional<int> IsoPosePicture(const IsoPoseQuery &q)
{
	if (!q.isoView || !q.overlayActive || q.building || q.currAnim == nullptr) {
		return std::nullopt;
	}
	if (q.poses == nullptr || q.poses->empty()) {
		return std::nullopt;
	}
	const bool mirrored = q.drawnFrame < 0;
	const int stored = mirrored ? -q.drawnFrame - 1 : q.drawnFrame;
	const int step = stored / 5 * 5;
	// MOV review: standing is always plain. Outside Move only the walk rows
	// (steps 0-20) are suppressed - attack recovery on frame 0 included -
	// while declared non-walk poses (steps above 20) still apply.
	if (q.stillAnim != nullptr && q.currAnim == q.stillAnim) {
		return std::nullopt;
	}
	if (q.currAnim != q.moveAnim && step <= 20) {
		return std::nullopt;
	}
	const auto run = IsoPoseRun(*q.currAnim, q.anim, q.wait, q.cyclesOf);
	if (!run) {
		return std::nullopt;
	}

	// The pose list: previous-step key first, then the plain one.
	const std::string plainKey = std::to_string(step);
	auto foundList = q.poses->end();
	if (run->previous >= 0) {
		foundList = q.poses->find(std::to_string(run->previous) + "-" + plainKey);
	}
	if (foundList == q.poses->end()) {
		foundList = q.poses->find(plainKey);
	}
	if (foundList == q.poses->end() || foundList->second.empty()) {
		return std::nullopt;
	}

	const int index = IsoOverlay::PoseIndex(run->elapsed, run->total, static_cast<int>(foundList->second.size()));
	const int newStored = foundList->second[index] + stored % 5;
	return mirrored ? -newStored - 1 : newStored;
}

//@}

#endif // ISO_POSE_H
