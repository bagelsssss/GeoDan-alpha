# Skillset tagging (first cut, 2026-12-02)

Status: portable classifier and CLI built; tests pass in the sandbox. The length rule comes from the owner; no other threshold have been checked against rated levels: the owner's per-level AREDL tag lists are not in the repo yet. Not wired into the case file (schema v5 is Phase 4).

## Vocabulary

29 tags, from the AREDL tag filter as the owner trimmed it on 2026-12-02 (version tags, Medium, Long and NONG removed; XL and XXL kept): XL, XXL, 2P, Circles, Clicksync, Fast-Paced, Slow-Paced, Timings, Chokepoints, Unbalanced, Learny, Memory, High CPS, Gimmicky, Flow, Bossfight, Mirror, Nerve Control, Cube, Ship, Ball, UFO, Wave, Robot, Spider, Old Swing, New Swing, Duals, Overall.

`core/dan_analyzer_model.hpp` already has a 26-entry `Skillset` enum with the same names minus 2P, XL and XXL. Add those three when the classifier is wired into the evidence model; this branch leaves that file alone.

## What it does

`core/skillset_tags.hpp`: `loadFacts` reads `frames.csv`, `states.csv` and `inputs.csv` text into per-frame facts (gamemode, dual or not, speed class, frame time) and press times. `classify` returns:

- **Carries**: share of active play time per gamemode, largest first. The largest is the primary carry. (Cube 62%, Wave 21% and so on, as in the roadmap.) Swing shows up as a carry but has no tag, because the recording does not say Old or New Swing.
- **Tags**: all 29, each with a basis and a present flag.
- **Secondary**: the present tags other than Overall. Overall is present only when nothing else is.

Active play excludes frames before the cube first moves and frames where it moves slower than 100 units/s (waiting, paused, dead). Speed is the average over at least 0.2 s of frames, so one capture hitch does not change the class; the five classes are 251.20, 311.58, 387.42, 468.0 and 576.0 units/s.

## Basis of each tag

| Basis | Tags | Rule |
|---|---|---|
| Measured | Cube, Ship, Ball, UFO, Wave, Robot, Spider, Duals | share of active time in that gamemode at least 10% (Duals: a second player on screen at least 5%) |
| Provisional | XL | active time from 120 s up to 180 s (owner, 2026-12-02: XL is 2 minutes) |
| | XXL | active time of 180 s or more (owner: XXL is 3+ minutes). One length class per level, so XL is off once XXL applies |
| | Fast-Paced | at least 50% of active time at 3x or 4x |
| | Slow-Paced | at least 80% of active time at 0.7x or 1x |
| | High CPS | at least 5% of 1 s windows (stepping 0.5 s) hold 8 or more presses |
| Not measured | 2P, Circles, Clicksync, Timings, Chokepoints, Unbalanced, Learny, Memory, Gimmicky, Flow, Bossfight, Mirror, Nerve Control, Old Swing, New Swing | the recording holds no evidence yet; reported absent, never guessed |

Why so many are not measured: AREDL tags such as Timings, Chokepoints and Nerve Control are judgements about hazard layout and rhythm. The case file's clearance data could feed some of them, but any rule would be invented without rated examples to check it against. Memory is out of scope (roadmap Phase 6, dropped). Mirror could come from mirror-portal objects in `level_objects.csv`, but the object ids have not been confirmed on a real recording.

## Check on real files

`skillset_cli` on the four test-level sessions (all cube, one speed except session 6): Cube 100% each. Session 6 time per speed class from the classifier is 5.4 / 2.1 / 0.8 / 0.7 / 0.4 s (0.7x, 1x, 2x, 3x, 4x), which matches a separate Python calculation of the same windows. Only Cube and Slow-Paced style results can show up there, so this checks the plumbing, not the thresholds.

## What it needs from the owner

1. Per rated level, the AREDL tag list (the test set), and the session. With 10 or more levels the provisional thresholds can be checked and tuned; right now they are guesses.
2. Whether any of the not-measured tags should get a rule from clearance or rhythm data, and which levels show it.

## Next

- Add 2P, XL and XXL to the model's `Skillset` enum, then put the result in the case file (v5, optional).
- Gmsd's pattern shares (stream, jack, stamina and so on) are the other source for rhythm tags once real levels are compared (`docs/gmsd-prototype.md`).
