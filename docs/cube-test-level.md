# Cube test level (trajectory P1 fit)

Status: spec for the user to build and record. Written 2026-11-29. Purpose: sessions to fit and check the portable cube model (`core/trajectory_model.hpp`, P1) against `states.csv`. Nothing about the level needs to be fun; it needs to be clean.

## Rules for the level
- Cube only. No portals except the speed portals below, no orbs, pads, triggers, moving objects, rotation or scale tricks.
- Default ground, no ceiling, no hazards. The model must not be confused by anything it cannot represent. (Wall crashes at the end of a section are fine and wanted.)
- Normal size, no mini. Start at 1x speed. Use the default background; decoration is allowed but not needed.
- One block = 30 units. Heights below are in blocks above the ground.
- Plain solid blocks only: the standard square block, object id 1.
- The cube jumps about 2 blocks high (about 65 units, from the old repo, not yet verified here), so nothing is climbed from the ground that is taller than 2 blocks. The 3-high block in the section 3 staircase is only reached from the 2-high block beside it, and the 3-high wall in section 5 is only there to crash into.

## Sections, in order
Leave 15 blocks of empty ground between sections so each one starts from a settled state on the ground.

| # | Section | What to build | Why it is there |
|---|---|---|---|
| 1 | Flat run | 30 blocks of open ground, nothing else | Constant speed and the spawn state. No input needed: the position should be a straight line. |
| 2 | Jump lab | 80 blocks of open ground | The player taps and holds at known lengths (see Inputs). Fits the jump arc and gravity. |
| 3 | Steps up | A 1-high block, a 2-high block, then a 2-high and a 3-high block touching (a staircase). Every block 6 wide, 8 blocks of ground between the groups | Landing on top of a block, the edge fall, and a jump from one block onto a higher one (2 high up to 3 high). |
| 4 | Pit | A 1-high, 3-wide stair touching a 2-high platform, 12 blocks long, then ground | A long fall, landing on the ground, the fall speed cap. |
| 5 | Wall | One block 3 high and 1 wide | A wall crash. The recorder already stops at the touch, so this gives the exact death frame. |
| 6 | Speed 2x | A speed portal to 2x, then sections 2 and 3 again (shorter: 40 blocks of open ground, then a 1-high and a 2-high step), then a wall | The same fit at a second speed. |
| 7 | Speed 3x | The same again at 3x | A third speed. |
| 8 | Speed 4x | The same again at 4x | A fourth speed, the fastest. |
| 9 | Speed 0.7x | The same again at 0.7x | A fifth speed, the slowest. |

The speeds in the old repo were 251 (0.7x), 312 (1x), 387 (2x), 468 (3x) and 576 (4x) units per second. They are not yet verified in this repo; the first thing P1 will do is check them against section 1 and each speed section.

## Inputs (what you do while recording)
- Section 1: no input.
- Section 2, in this order, with a landing on the ground between each:
  1. A single quick tap (press and release as fast as you can), three times.
  2. A hold of about a quarter of a second, three times.
  3. A hold of about half a second, three times.
  4. One long hold across a landing (do not release before you land), so the buffered second jump is recorded.
  5. A tap at the very last moment before the first step in section 3.
- Sections 3 to 5: jump onto each step and walk off its far edge; in section 4 walk off the platform without jumping, then jump from the platform edge once.
- Section 5: hit the wall without jumping.
- Sections 6 to 8: the same plan, shorter.
The exact timing does not matter and does not need to match between runs. The model is replayed with what the recorder logged in `inputs.csv`.

## What to record
- At least three complete runs of the whole level. If you die, restart. Do not worry about a perfect run: a run that dies at the final wall is complete.
- Use the build from `workflow-claude/level-objects` (BUILD.md), so that each session also has `level_objects.csv`. Run `level_objects_cli <session folder>` on one of them and send me its output first: it checks the dump (object ids, extent, any unsupported rows) before you spend time recording.
- Send the whole session folders (manifest, frames, inputs, states, hitboxes, touches, `level_objects.csv`). The video is not needed.

## Checks the fit will report
Straight-line speed error in section 1 and at each speed. Jump apex height and airtime against the hold length. Landing frame and position on each step. Fall speed cap. Wall crash frame. All against `states.csv`; no pass or fail threshold is set yet, so the first run only reports the errors.
