# Trajectory submod: design for approval

Status: **design approved by the user (2026-11-29). P0 is built on `workflow-claude/level-objects`: the portable `level_objects.csv` format, writer and reader are tested here; the mod-side dump is written but not compiled or run in game. P1 onward is not started.** Written 2026-11-29 after an interview with the user. It answers bug A27 (solids are not measured) and gives the I/I Analyzer and the Dan Analyzer the timing windows the judge currently lacks.

Repo rule (changed 2026-11-30 by the user): our own physics model (`core/trajectory_model.hpp`) stays our own code. For the **live preview** only, Eclipse Menu's trajectory code (EPL-2.0) may be adapted. It lives in its own marked files (`tools/src/eclipse_*`) with the EPL header kept, and is listed in `THIRD_PARTY_NOTICES.md`. The portable model and the scorer never include it. See `docs/trajectory-eclipse-reference.md`.

## Decisions from the interview

| Question | Answer |
|---|---|
| What it gives the analyzers | Solid-gap clearance, timing windows, predicted death point |
| Physics | **Our own model.** Portable C++, no Geode types. Not hidden copies of the real player. |
| Where it runs | Both: a short live horizon in the mod, and a long offline simulator |
| What it simulates | Hold path and release path; the player's own recorded inputs; presses shifted by 1, 2, 3 frames; all gamemodes |
| Survival for a shifted press | **Survives to the level end** (full replay per shift) |
| Output | A `trajectory.csv` row per frame per path |
| Horizon | Short live (about 1 s, overlay and per-frame data); long paths and shifted replays offline only |
| Build order | Portable core model first, then a live prototype. Both are wanted. |

## What it produces

1. **Predicted death point.** From a frame, if the player does nothing different, where the path first hits something: its kind (solid or hazard), the object, and the frames away.
2. **Solid-gap clearance.** How close the inner collision box comes to solids along the hold and release paths. This is the measurement the case file is missing for squeezes between blocks (A27). Until solids are measured, a section with solids but no hazards must not count as zero demand.
3. **Timing windows.** For each press, how many frames early or late it can be and still reach the level end with every other input unchanged. This is the evidence the judge returns `InsufficientEvidence` without.

## Architecture

One model, used three ways, so live and offline cannot disagree:

- `core/trajectory_model.hpp` (portable): state (position, velocity, mode, gravity, size), a fixed-step update, and collision against supplied geometry. No Geode includes, so it builds and tests here.
- Offline simulator: loads a session's inputs and the level geometry, replays the run, runs shifted-press replays, and writes `trajectory.csv`.
- Live wrapper in the tools mod: feeds the model from the running game for a short horizon and draws it in the preview. The preview may use Eclipse-derived hidden `PlayerObject`s (see the repo rule above); the portable model does not, and the hidden players double as a cross-check of the model (P7).

Geometry the model cannot represent is marked unsupported for that stretch. It is never treated as empty space.

## Open problem: where the geometry comes from

The recorder writes only the player's inner box and hazards (`tools/src/recorder_geometry.hpp` skips everything else), so a replay has no solids to collide with. Options:

| Option | Notes |
|---|---|
| **A. One-time level dump at recording start** (recommended) | A `level_objects.csv` with each collidable object's id, type, rect and rotation, written once. Static geometry only. Also gives us the object catalog dump discussed earlier. |
| B. Read the level string | Needs a level file on the analysis machine, and the offline reader from the old repo has not been ported. |
| C. Record solids every frame | Large, and repeats static data. |

Moving objects, toggles and triggers are out of scope for the first phases and are marked unsupported.

## Phases

| Phase | What | Where it can be checked |
|---|---|---|
| P0 | Geometry source: define `level_objects.csv`, portable reader, tests | Here |
| P1 | Cube model, fixed step, replay of a recorded session's inputs; compare with `states.csv` (`world_x`, `world_y`) | Here, on sessions you supply |
| P2 | Hold and release paths, death point | Here |
| P3 | Solid-gap clearance into the case file (schema change) and the A27 fix in the scorer | Here |
| P4 | Shifted-press replays, timing windows | Here |
| P5 | Other gamemodes, one at a time | Here, each needs sessions in that mode |
| P6 | Live prototype in the mod, short horizon, drawn in the preview | Your PC only |
| P7 | Optional: hidden real players as a cross-check of the model | Your PC only |

## Validation

The model is fitted and checked against recorded sessions: per-frame position error between the model and `states.csv`, and the frame where a replayed run first dies against the real recording. No pass or fail threshold is set yet; the first fit has to show what error is achievable. Earlier physics measurements from the old repo (240 Hz ticks, cube jump about 65 units high, speeds of 251, 312, 387, 468 and 576 units per second) are leads, not verified in this repo.

## Risks

- **Shifted presses knock on.** Replaying to the level end with all other inputs unchanged means one shifted press can desync later presses, especially in ship or wave where offsets persist. The window can then read as zero even when the press itself was fine. Mitigations to decide: re-sync later presses to the same obstacle, or cap the replay at the next safe landing.
- **Cost.** A replay per press per shift over a whole level is heavy. Offline only, as chosen.
- **Fidelity.** The model is only as good as its fit. Slopes, rotated objects and non-cube modes will be the hardest.
- **Recording rate.** The recorder runs at 60 fps while the game ticks faster; the model must step at the physics rate and be sampled to the recorded frames.
- **Mod changes** cannot be built or tested in the agent sandbox.

## Answers (2026-11-29)

1. Geometry: one-time `level_objects.csv` dump at recording start. Yes. Revised the same day to carry the editor object id, a slope's lethal edge and both the outer and inner object boxes, because A29 leaves open which box the game tests.
2. Shifted presses: re-sync later presses.
3. First fit sessions: a new cube-only test level, to be recorded by the user.
4. Case file schema: wait for the data before moving to v3.

## Questions for you (answered above)

1. Geometry: is option A (a one-time `level_objects.csv` dump) acceptable?
2. Shifted-press replays: re-sync later presses, cap at the next safe landing, or keep strict level-end and accept conservative windows?
3. Which sessions can you supply for P1 first? A short cube-only level would be best.
4. Should P3 change the case file schema to v3 right away, or wait until P2 shows what the data looks like?

## P1 results (2026-11-29/30, cube over blocks)

Fitted to `media-and-test-footage` sessions 2, 3, 4 and 6 (test level 2, recorded with the level dump); copies of the files the test needs are in `tests/data/p1`. `core/trajectory_model.hpp` is the model, `core/trajectory_replay.hpp` replays a session through it. Sessions 3, 4 and 6 replay end to end (to the death): worst y error 0.006, 0.007 and 0.008 px over 455, 292 and 572 frames. Session 2 replays 89 frames, to the first jump that starts at a landing.

- **Time.** Physics runs in fixed 1/480 s sub-steps. A captured frame holds 8 at 60 fps, but when the game hitches it holds 6 or 10 (x step 3.90 or 6.49 at 1x). Read the count off x: `round(dx / (speed / 480))`.
- **Speed.** 311.58 units/s at 1x. 387.42, 468.00 and 576.00 at 2x, 3x and 4x (measured 387.48, 468.000, 576.000; the 2x one is within its error). 0.7x: 251.20 fits best (251.16 and 251.25 each break one walk-off); measured slope 251.25.
- **Jump at 1x.** Per sub-step `y += vy / 8; vy -= gravity / 8`, launch velocity 9.916, gravity 0.77756 (units per frame, per frame squared). 0.7x (one jump, then two): launch 9.416, gravity 0.7633. The `gravity` column of `states.csv` changes at speed portals (0.958 1x, 0.957 2x, 0.961 3x/4x, 0.940 0.7x) and the 0.7x acceleration scales with it; the launch velocity does not. Not understood. 2x, 3x and 4x have no recorded jump, so the model refuses a launch there.
- **Launch sub-step.** A press starts the jump 0 to 7 sub-steps into a captured frame. It cannot be read from capture timestamps (two presses with the same capture phase gave different sub-steps), so each press carries a fitted number.
- **Collisions are checked every 2 sub-steps (240 Hz).** Walking off a block: the cube is unsupported when, after a 2-sub-step chunk, its left edge has reached the block's right edge (within -0.09 .. +0.05; seven walk-offs, three speeds). It then falls over that whole chunk, with an initial velocity of -1.5 gravity/8 (not 0). Landing is also tested at chunk ends.
- **Corner landing.** A cube that comes down onto a block's left edge with its bottom up to 1.4 below the top, and its right edge less than about 3 past the block's left edge, still lands on top (session 6, 0.7x). The tolerances are fitted from one event: overlap inset 1 to 5, vertical margin at least 1.5 (the model uses 3 and 3).
- **Held button at a landing.** Not modelled (A34). Three events in sessions 2 and 4 show the shape: after a landing with the button down the next jump is the ordinary arc, but it starts from y 107.5 (2.5 above the floor, where the cube was 3 sub-steps before landing) and 2 to 4 sub-steps late. The replay stops there and the model keeps the cube on the ground.
- **x precision.** `states.csv` x has 6 significant digits (A32): 0.01 from x = 1000, 0.1 from x = 10000. Replay x agrees to 0.17 px (sessions 3, 4) and 0.53 px (session 6); the game also adds to x in 32-bit floats.
- **Not in P1.** Death, ceilings, block sides, orbs, pads, other modes, the rejump above, and jump constants at 2x, 3x and 4x.

## Recorder output: `trajectory.csv` (2026-11-30)

Decided with the user: while the recorder runs, the hidden-player simulation writes the held and released paths per frame to `trajectory.csv` in the session, and draws nothing. It is the game's own physics, so it covers every mode, orb and pad that the portable cube model (`core/trajectory_model.hpp`) does not yet; the portable model stays the offline, checkable one, and the two can be compared on the same session. Format: `docs/image-parser-session-format.md`. Built on `workflow-claude/trajectory-csv` (A35); the mod side is not compiled.

