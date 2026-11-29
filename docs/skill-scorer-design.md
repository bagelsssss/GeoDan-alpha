# Skill-solver scorer (design)

Status: design for approval, written 2026-11-29. No code yet. Replaces the interim scorer (`core/difficulty_model.hpp`, `core/case_scorer.hpp`) once built. Background: `docs/minacalc-notes.md`, bug log A22 and A23.

## Decision from the user

Clicks must **not** be the main factor of difficulty. Difficulty comes from hazard gaps and the other things that kill the player, not from player input. Evidence: Jumper (a long, easy level) scored 11.56 and 14.6 on two full runs, because the interim model adds 0.25 per press and every close-approach band (5, 10, 20 px) was empty (tightest clearance in the run: 22.19 px). The second run had more clicks and scored higher; the score tracked the click count.

## Idea

Prism (mania-tracker) rates a chart as the **skill** at which a model player scores a target accuracy over the chart's sections. We keep that shape, but a GD run is survival, not accuracy: one mistake ends the attempt. So:

1. Cut the run into sections. Each section has a **demand** `d_i` (how precise the player must be there) and a **weight** `w_i` (its share of the run).
2. A model player with skill `s` survives section `i` with probability `base^((d_i / s)^k)`. The attempt survives if every section survives. Survival over the whole run is the product, so the log of it is a sum:

   `Σ w_i · (d_i / s)^k · ln(1/base) = ln(1/goal)`

   which has a closed form, a **power mean** of the demands:

   `s = ( Σ w_i · d_i^k / C )^(1/k)` with `C = ln(1/goal) / ln(1/base)`.

   No iteration is needed (Prism's weighted-mean accuracy needs a solver; the product form does not).
3. Map `s` onto the 0.00 to 50.00 Dan scale with a monotone log-log curve through anchor points (Prism's "fitted knots"). The anchors are the Robtop estimates in `docs/dan-analyzer-design.md`, measured on whole-level runs.

Consequences:

- A hard stretch raises `s` strongly (`k` is large, about 4 in Prism); a long easy stretch does not. With weights that sum to 1 (a mean over the run), **length does not add to the score**. Whether to add a mild length effect for endurance is open (see below).
- **Presses do not enter the score.** Adding clicks to a run changes nothing unless the clicks change the clearance. This is required by the decision above and is a test.

## Demand per section

Inputs the analyzer already measures per section: clearance mean, median, minimum and 10th percentile; close-approach episodes at 5, 10 and 20 px; samples counted; `no_hazards`.

Proposed demand from clearance `c` (reference pixels, 360 px wide capture; the player box is about 15 px wide):

- Frame demand `d(c) = 1 / max(c, c_floor)`: halving the gap doubles the precision needed. `c_floor` stops a 0 px frame from dominating (a 1 to 2 px floor, to be fitted).
- Section demand is a power mean of the frame demands, so one pinched frame counts more than many open ones.
- A `no_hazards` section has demand 0 (it still counts toward the weight).

**Case file change (schema v2):** the case file only holds section aggregates today, which cannot give a power mean. It needs a per-section **clearance histogram** (frame counts in bins such as under 5, 10, 20, 40, 80, 160 px and above). The bins bound the error of the power mean, and the scorer then runs from the case file alone, as now.

Not used yet (not produced by the analyzer): frame-perfect timing windows, Nerves, object types that kill (saws, spikes, orbs), speed and mode changes. They become extra demand terms later; the section structure does not change.

## Sections and averaging

- Sections are currently 300 frames by frame index. To compare runs of one level and to average them, sections should be keyed by **world x** (from `states.csv`), so runs with different start delays line up. Keep frame-index sections as a fallback when `states.csv` has no world x (older sessions).
- Several runs of one level: average the per-section demand across the runs (the user's rule: replay and average), then solve once. Spread between runs is reported.

## Partial runs (A23)

A run whose stop reason is not `level_complete` is **partial**. It is scored only over the sections it reached, labelled partial, and **never used in an anchor fit**. Whether a partial run may produce a lower bound ("at least X") is open.

## Mapping to Dan

- Monotone interpolation in log(s) against log(Dan) between anchor points, as Prism does, with end segments extrapolated at a capped slope.
- Needs **whole-level anchor runs**. Today there is one: Jumper (~2.30). With fewer than about 4 anchors spread across the range the mapping is a provisional power law through the available anchors, and every result is marked provisional.
- The pass rule is still the user's: "close to the estimate". A proposed starting tolerance is ±0.15 Dan (not decided).

## Tests (written before the code)

1. Adding presses without changing clearance leaves the score unchanged.
2. Doubling a level by repeating its sections leaves a mean-weighted score unchanged.
3. Shrinking the clearance in one section raises the score, and a tighter gap raises it more than a wider one.
4. A run with all sections at 100 px clearance scores below a short run with one 3 px section.
5. `no_hazards` sections do not add demand and are not an error.
6. Partial run is flagged and excluded from fits.
7. The mapping is monotone and passes through each anchor exactly.
8. Jumper case file: score is within the agreed tolerance of 2.30 after the mapping is fitted (this one needs the PC; the case file is a user-supplied fixture).

## Build plan (each step on its own branch, merged after the user tests)

| Step | Branch | Work | Estimate |
|---|---|---|---|
| 1 | `clearance-histogram` | Analyzer keeps a per-section histogram; case file schema v2, parser, validation, tests | 45 to 60 min |
| 2 | `skill-solver` | `core/skill_solver.hpp`: frame demand, section demand, power mean, tests 1 to 5 | 45 to 60 min |
| 3 | `dan-mapping` | Anchor table in code, monotone log-log mapping, tests 7 | 30 min |
| 4 | `scorer-v2` | `case_scorer` and `dan_cli` use the solver; press term removed; partial runs; averaging | 30 to 45 min |
| 5 | PC test | User runs `dan_cli` on Jumper and further whole-level anchor runs | user |

About 2.5 to 3 hours of work in total, plus the anchor runs.

## Open questions

1. `k` and `base`/`goal`. Prism uses `base` 0.965 and `k` 4.114 for mania; GD needs its own values, fitted on anchors. Start: `k` = 4.
2. Mean-weighted (length-free) or sum-weighted (a mild length effect, `N^(1/k)`)? Recommendation: mean-weighted first; add an endurance term only if long levels with equal precision need to rate higher.
3. Frame demand shape. `1/c` is a first guess.
4. Histogram bin edges.
5. Whether a small input-density term (rapid presses as a timing demand) is ever allowed. Default: no.
