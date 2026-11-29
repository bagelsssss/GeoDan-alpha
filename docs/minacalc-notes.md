# MinaCalc, Prism and mania-tracker: notes for the Dan Analyzer

Status: reading notes, written 2026-11-29. Nothing here is implemented. Claude read the READMEs, the file layout and Prism's solver (`prism/crates/prism/src/lib.rs`). It did **not** read MinaCalc's C++ algorithm in depth, nor the dan-calc estimators.

## Sources

| Source | What it is | Licence |
|---|---|---|
| https://github.com/Glubus/minacalc-rs | Rust wrapper (crates `minacalc-rs`, `minacalc-sys`, `minacalc-bindings`) around MinaCalc v527, Etterna's difficulty calculator. The C++ is vendored in `crates/minacalc-sys/c_code/MinaCalc` (about 5,000 lines). | `license = "MIT"` in the Cargo files; no top-level LICENSE file seen |
| https://github.com/bagelsssss/mania-hub-copy | The user's fork of mania-tracker's code. `algorithms/` holds the chart rating code the site uses. | MIT (`LICENSE`, `algorithms/LICENSE`); `dan-calc/LICENSE-LEOBLACK` for the ported estimators |

## What MinaCalc takes and returns

- Input: a list of rows, each a column bitmask (`notes`) and an absolute time in seconds (`row_time`). Only 4, 6 and 7 keys.
- Output: overall plus stream, jumpstream, handstream, stamina, jackspeed, chordjack, technical.
- Modes: MSD (file difficulty, solver target 0.93 accuracy) and SSR (score-relative).
- Rates 0.7x to 2.0x.

## Why it does not apply to GD directly

GD has no notes or columns. The only discrete events are presses, and difficulty comes mostly from how closely the player threads hazards (clearance), which MinaCalc has no input for. Feeding presses in as notes would measure press density and rhythm only. Its pattern weights are fitted to Etterna charts.

## What to borrow: Prism's solver (mania-hub-copy)

Prism is mania-tracker's 6K to 8K calculator. Its method is the closest match to what we need:

1. Split the chart into **500 ms sections** and compute a **demand** per section, with a **weight** per section.
2. `prism_strain_at_goal(demand, weight, goal, goal_exponent)` finds the **skill** `s` where a model player scores the target accuracy. Expected score of a section is `base^((demand/s)^k)`, where `base` is `PRISM_BASE_GOAL = 0.965` and `k` is `goal_exponent` (4.114 in the constants seen). The weighted mean over sections is set equal to the goal and solved for `s` by Newton with bisection fallback (60 iterations at most).
3. `prism_rating_of_strain(strain, scale)` maps `s` onto the rating scale by **log-log interpolation between 15 fitted knots** (`strain[i]`, `rating[i]`) per keymode.
4. Skillset ratings come from how much of each section's work each pattern carried.

Why this matters for us:

- A hard stretch raises the skill needed; a long easy stretch barely moves it. The result does not grow with level length, unlike our sum of close approaches plus 0.25 per press (see A22 in `BUGLOG.md`).
- The knots are exactly what the Robtop anchor table can supply: pairs of (measured strain, user-estimated Dan). With 22 anchors the curve can be fitted and checked with a held-out anchor.
- The same solver gives a partial run a meaning: sections the player did not reach are simply not in the demand list. A run that stops at 40% should be flagged as partial, not scored as a whole level (see A23).

Open design questions (not decided):

- What a GD "section" is: fixed 500 ms, fixed distance, or the existing sections of the I/I Analyzer.
- Demand per section from clearance and press timing: for example from the close-approach episodes at 5, 10 and 20 px, and the time between presses.
- What accuracy goal and exponent mean for a GD run, where one mistake is a death.
- Whether to keep the per-press term at all.

## Other things in mania-hub-copy worth reading later

- `algorithms/dan-calc/crates/chart-pipeline/src/classifier.rs` and `estimate.rs`: how the engine is chosen and how a dan verdict is built from several estimators (LeoBlack's Mixed, Sunny, Azusa, Roxy, Companella model).
- `algorithms/player/` (`skill-ratings.ts`, `dan-clears.ts`): how plays become ratings and dan clears; useful for the later averaging over repeated runs.
- `algorithms/classification/dan-eligibility.ts`: when a chart may count toward a dan.

## Licence note

Both sources are MIT as far as the Cargo files and LICENSE files show. If any code is copied rather than reimplemented, keep the notices.
