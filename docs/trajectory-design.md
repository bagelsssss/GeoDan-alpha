# Trajectory submod: design for approval

Status: **design approved by the user (2026-11-29). P0 is built on `workflow-claude/level-objects`: the portable `level_objects.csv` format, writer and reader are tested here; the mod-side dump is written but not compiled or run in game. P1 onward is not started.** Written 2026-11-29 after an interview with the user. It answers bug A27 (solids are not measured) and gives the I/I Analyzer and the Dan Analyzer the timing windows the judge currently lacks.

Repo rule: the trajectory is built from the Geode bindings and our own measurements. The old trajectory implementation is not consulted, copied or ported. `docs/trajectory-eclipse-reference.md` is architecture research only.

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
- Live wrapper in the tools mod: feeds the model from the running game for a short horizon and draws it in the preview. It uses no hidden `PlayerObject`s, so it has none of Eclipse's shared-state risk.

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
