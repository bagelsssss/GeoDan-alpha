# Agent handoff: GeoDan

Written 2026-12-02 for the next agent. Read this file, then `docs/ROADMAP.md`, then `docs/BUGLOG.md`. Those three are the source of truth; this file only says where things stand and what to do next.

## 1. Project in one paragraph

GeoDan is a Geode mod for Geometry Dash 2.2081 (Geode 5.11.2, mod id `local.geodan-tools`). It records a run, analyses it, and gives the level a Dan rank (1.00 to 10.00 = 1st to 10th Dan, 11.00 to 20.00 = Alpha to Kappa, 50.00 is the typical top). Difficulty comes from hazard gaps and other things that kill the player, not from click counts. The owner rates levels by their own estimate and wants the analyzer to land close to those. Deadlocked is the anchor that should come out at 6.50.

Pipeline: recorder (mod) -> I/I Analyzer ("lawyer", portable C++) -> case file (JSON) -> Dan Analyzer ("judge") -> GeoDan hub (mod UI). Second opinion: Gmsd (MinaCalc-based), with skillset shares and carries. Later: macro bot and simulator.

## 2. Hard rules (from the owner)

- Merge into `workflow-claude/master` only after the owner tests or approves. Then master goes to the alpha branch.
- Log every fix in `docs/BUGLOG.md` (status words: verified on PC, fixed-untested, open, planned).
- Show the implementation process and a time estimate before executing, unless the owner says not to.
- Image, art and video making is user-interrupted before confirmation.
- Never look in the owner's `geode/mods/mods` folder. It holds old GeoDan builds.
- Rebuild only what changed (incremental, no clean).
- Commit messages end with the attribution lines the session gives; do not invent others.
- The sandbox cannot compile Geode code (`tools/src/*`, `recorder_live.*`, `eclipse_trajectory.*`). Portable code in `core/` and `cli/` builds here. The owner's PC is the check for mod code.

## 3. Repo and branches

Repo: `/home/claude/GeoDan-new` (GitHub `bagelsssss/GeoDan`). Owner's PC checkout: `~/GeoDan`.

Branch state at handoff:

| Branch | Head | Contains | Merged to master? | Owner tested? |
|---|---|---|---|---|
| `workflow-claude/master` | `113058e` | Everything through A27, A37 and BUGLOG updates | (is master) | A27 and A37 verified on PC (Jumper, Fingerdash) |
| `workflow-claude/unclassified-onscreen` | `08f8a2f` | A37 on top of A27 | Yes, merged as `fbc7826` then master pushed | Yes |
| `workflow-claude/player-outer-box` | `f4769b4` | A29 (outer box, schema v4), based on master `113058e` | **No** | **No** (PC build and recording pending) |
| `workflow-claude/roadmap` | latest commit on this branch | `docs/ROADMAP.md`, `docs/HANDOFF.md`, `docs/mockups/` | **No** | Docs only |
| `workflow-claude/trajectory-p1` | `250ca90` | Trajectory model P1 (cube over blocks, walk-off, speed portals), replay driver, tests on four recorded sessions. Portable code and tests only; based on `level-objects` | **No** | Portable tests pass in the sandbox; nothing for the PC |
| `workflow-claude/solid-clearance` | `a976f73` | A27 (already in master through `unclassified-onscreen`) | Via master | Yes |

Pending work that is not on master:
- `player-outer-box` (A29): needs the owner's PC build and a new recording of an anchor level. Existing anchor sessions are inner-box and must be re-recorded before scoring against outer-box runs.
- `roadmap`: docs only. Owner may merge it at any time; it does not touch code.

## 4. What is built and verified

- Recorder (mod): verified. Writes `frames.csv`, `hitboxes.csv`, `states.csv`, `inputs.csv`, `touches.csv`, `level_objects.csv`, `trajectory.csv`, `unsupported_reasons.csv`, `capture_drops.csv`, `manifest.json`, `video.mp4`.
- Hitbox tools, unclassified outlines, hitbox trail: verified.
- Trajectory preview (Eclipse Menu port, EPL-2.0): verified in single player. Dual-ship fps fix untested.
- I/I Analyzer: verified, including solid clearance (A27). Outer-box clearance (A29) pending PC.
- Case file: verified through v3. v4 (`hazard_box`) is on `player-outer-box`, portable tests pass.
- Dan Analyzer (skill solver, Dan mapping, scorer, `dan_cli`, `case_file_cli`): built, tested on real sessions. Constants are provisional, and with one anchor the Dan values carry no meaning yet.
- Real sessions used for checking (owner's PC, not in the repo): Jumper (trusted, 5,110 frames, solids 1,154), Fingerdash (two recordings; the second one is rejected by A38), Hexagon Force (dual), Deadlocked, Stereo Madness pending.

Current portable tests: 33 suites, all passing (`bash` loop in section 6).

## 5. Open items, in priority order

1. **A29 PC check (owner):** build `player-outer-box` on the PC, record a level, check `hitboxes.csv` has `player_outer` rows and `case_file_cli` reports `hazard_box` as `outer`. Then merge.
2. **A38 (open, needs owner OK):** a capture freeze rejects the whole session because one press was lost (`inputs_do_not_alternate`). Proposed rule: when `missed_capture_intervals` > 0 and the non-alternating event falls inside or next to a hitch, report `degraded` with a finding, not `rejected`. The alternation check must stay strict outside hitches. Do not change without the owner's OK.
3. **GeoDan button (Phase 2 of roadmap):** the owner's sketch is done as a mockup (section 6, below). The mod change replaces the TOOLS button (in `tools/src/main.cpp`, `GeoDanToolsPauseLayer` and `GeoDanToolsLevelInfo`) with the GeoDan button at the bottom right of the pause screen, below the play button. Tools move inside the hub. Needs a PC build. Plan the code, give the owner the estimate, wait for go.
4. **Gmsd prototype (Phase 1, no PC needed):** `cli/gmsd_cli.cpp` outside the mod, built from the MinaCalc C++ (`minacalc-rs` vendors it, MIT per its Cargo files; re-check the licence, no top-level LICENSE was seen). Compare several encodings of a run into MinaCalc rows (per player, by input type, by gamemode, hazard events as extra columns) on Jumper, Fingerdash runs, Hexagon Force (dual) and the anchors. Report the numbers before choosing an encoding.
5. **Skillset tagging (Phase 1):** design in `docs/dan-analyzer-design.md` and a first portable classifier in `core/`. Needs the owner's AREDL tag lists for the rated levels as the test set. Output: main skillset, secondary skillsets, primary carry.
6. **Macro bot groundwork (Phase 1):** a design doc and a portable input-schedule module that replays `inputs.csv` frame-accurately. The Geode hook waits for a PC.
7. **Dan analyzer calibration (Phase 3):** needs at least five full anchor runs. Solver constants (power-mean k = 4, 40 px reference, bin representatives, pass tolerance candidate plus or minus 0.15) are guesses until then.
8. **Trajectory model (Phase 5):** phases P2 to P7; A34 (a jump held across a landing) and A33 (one 0.17 px anomaly, low priority).
9. **Repo LICENSE:** the repo has none. Owner's decision.

## 6. Mockup and UI decisions (settled by the owner)

- Mockup artifact (private, owner's link): https://claude.ai/artifact/XZW2f4UWV8uE1Yij4MYYKA. Source copied to `docs/mockups/geodan-hub.html` with `docs/mockups/assets/dan-base.jpg`. The page loads the image from `assets/dan-base.jpg`, so keep that folder structure.
- The GeoDan button sits in the bottom-right corner of the pause screen, below the play button. Not in a context menu.
- The hub shows the Dan badge, the dan estimate, the overall difficulty and an Analyze button at the bottom.
- The + at the top right of the hub opens the stats panel: skillsets and carries. The overall number is not repeated there.
- User-facing name for Gmsd is "Overall difficulty". "Gmsd" is the internal name only.
- Dan sublevels: low (two dashes), low/mid (one dash), mid (no marks), mid/high (one plus), high (two pluses).
- The owner supplied one sheet with the numerals 1 to 10 and the Greek letters alpha to kappa (2026-12-02). Cutting it into 20 images needs the owner's OK first. The mod uses placeholders until then.
- Licence: the badge images come from mania-tracker screenshots. Check its licence before the mod ships them. Until then, use placeholders in the mod.

## 7. Commands

Portable tests (from the repo root):

```bash
cd ~/GeoDan   # or /home/claude/GeoDan-new in the sandbox
mkdir -p ~/geodan-build
for t in tests/test_*.cpp; do
  n=$(basename "$t" .cpp)
  g++ -std=c++20 -Wall -Wextra -Werror -pthread -Icore -I. -Itools/src "$t" -o ~/geodan-build/$n \
    && ~/geodan-build/$n || echo "FAIL $n"
done
```

CLIs:

```bash
g++ -std=c++20 -Wall -Wextra -Werror -pthread -Icore -I. cli/case_file_cli.cpp -o ~/geodan-build/case_file_cli
g++ -std=c++20 -Wall -Wextra -Werror -pthread -Icore -I. cli/dan_cli.cpp -o ~/geodan-build/dan_cli
~/geodan-build/case_file_cli "/path/to/session" > case.json
~/geodan-build/dan_cli "/path/to/session"
```

Mod build (PC only, from `tools/`, never from the repo root):

```bash
cd ~/GeoDan/tools
geode build --ninja
```

The session folder for the CLIs is the folder with `manifest.json`. Session files are listed in section 4.

## 8. Known pitfalls

- `geode build` writes to `tools/build-win`, not `tools/build`. That is normal.
- The owner's checkout has an untracked `tests/test-4.zip`. Leave it alone.
- Test binaries go in `~/geodan-build`, not in the repo.
- The Fingerdash freeze (A38) is real. Tell the owner to avoid alt-tabbing or pausing during recordings.
- Jumper shows 61 presses with no takeoff and 27 unexplained deviations on a trusted run. Not yet explained. Do not treat these as fixed.
- Anchor sessions recorded before A29 are inner-box; keep them out of outer-box scoring.

## 8b. Decisions from 2026-12-02 (owner)

- No PC access for now. Do only sandbox work (`core/`, `cli/`, `tests/`, docs). Do not write mod code that cannot be tested without saying so.
- Phase 6 is dropped (no platformer, Memory classifier or Android).
- Licences: MIT, Apache-2.0, BSD allowed; EPL-2.0 accepted for the Eclipse port only.
- Skillset tag vocabulary is fixed at 29 tags (the AREDL list without version tags, Medium, Long and NONG; XL and XXL kept). See `docs/ROADMAP.md` section 4.

## 9. What not to do

- Do not merge into master without the owner's test or approval.
- Do not change the input alternation rule (A38) without the owner's OK.
- Do not copy mania-tracker art into the mod until its licence is checked.
- Do not present Dan values as meaningful with one anchor.
- Do not add Gmsd to the user-facing UI under that name. Use "Overall difficulty".

## 10. First steps for the next agent

1. Read `docs/ROADMAP.md`, `docs/BUGLOG.md` (latest rows first), and section 3 above.
2. Confirm branch state (`git fetch && git log --oneline -1 origin/workflow-claude/<name>`).
3. Ask the owner which of items 1 to 6 in section 5 to start. Present the plan and time estimate first.
4. For Phase 1 work (Gmsd prototype, skillset tagging, macro bot groundwork), no PC is needed. Those can run now.
