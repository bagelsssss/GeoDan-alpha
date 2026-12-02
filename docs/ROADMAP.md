# GeoDan roadmap

Written 2026-12-02, updated the same day with the owner's decisions (see section 9). Status words match `docs/BUGLOG.md`: **verified** means built and checked on the PC with real sessions, **fixed-untested** means the code exists but has not been checked on the PC, **planned** means no code. Estimates are Claude's, in working time, and exclude the time you need to build, play and record.

## 1. What GeoDan is

A Geode mod for Geometry Dash 2.2081 (Geode 5.11.2, mod id `local.geodan-tools`) that rates how hard a level is on the Dan scale (1.00 to 10.00 is 1st to 10th Dan, 11.00 to 20.00 is Alpha to Kappa, 50.00 is the typical top). Difficulty comes from hazard gaps and the other things that kill the player, not from the number of clicks. The target is that the analyzer lands close to your own estimates, with Deadlocked as the anchor that should come out at 6.50.

## 2. Parts and names

| Part | What it is | State |
|---|---|---|
| **GeoDan button** | One button at the bottom right of the pause screen (and the level page). Opens the GeoDan hub: the tools options, later the analysis and the Dan result. It replaces the separate TOOLS button. | Design phase, see section 5 |
| **Tools** | Hitboxes, unclassified outlines, hitbox trail, trajectory preview, level recorder. | Hitboxes, outlines and trail verified; trajectory preview verified in single player; recorder verified |
| **Recorder** | Writes a session folder: video, frames, hitboxes (`player`, `player_outer`, `hazard`), states, inputs, touches, level objects, trajectory. | Verified. A37 verified. A29 (outer box) fixed-untested. A38 (a freeze rejects the session) open |
| **I/I Analyzer ("lawyer")** | Reads one recorded run and builds the case: sections, clearance histogram, close approaches, input motion check, solid gaps (A27), verdict. | Verified, except A29 |
| **Case file** | One versioned JSON per session (`case_file.json`). Schema v4. Older files still read. | Verified up to v3; v4 fixed-untested |
| **Dan Analyzer ("judge")** | Skill solver, Dan mapping through the 22 Robtop anchors, scorer, `dan_cli`. | Built, constants provisional. Not meaningful until there are more anchors |
| **Gmsd** (Geometric Mina Standardized Difficulty) | A second, independent difficulty number built on MinaCalc, with skillset shares. Sits beside the Dan score, never mixed into it. | Planned, prototype next, see section 4 |
| **Skillset tagging** | Differentiates the main skill from the other skillsets, using AREDL filters (Cube, Ship, Ball, Wave, Circles, Unbalanced, Chokepoints, Nerve Control, High CPS and so on). | Planned, section 4. Tag vocabulary is fixed (29 tags, section 4) |
| **Simulator** | A robot that plays the level in place of a human, found by trial and error, then re-checks swag routes. | Planned. Trajectory model P1 (cube over blocks, speed portals) is built on branch `workflow-claude/trajectory-p1`, fixed-untested on the PC, not merged |
| **Macro bot** | Replays an input sequence frame-accurately so the recorder can capture the simulator's run. | Planned. Listed in the tool registry as "Later" |

## 3. The pipeline

1. You play and record (today), or later the macro plays and records.
2. The I/I Analyzer builds the case file.
3. The Dan Analyzer turns the case file into a Dan score. Gmsd adds a second opinion and skillset shares.
4. The GeoDan button shows the result (dan badge, Greek-letter icons from Alpha up, sublevels `--`, `-`, none, `+`, `++`, in the dark-card look of the Dan-Overlay repo).
5. After a normal run, a popup asks about coins and alternative routes. Yes loops through those runs; "No, analyze this level now" sends the output to the Dan Analyzer.

## 4. New: Gmsd and skillset differentiation

**Naming.** Gmsd (Geometric Mina Standardized Difficulty) is the internal name only. Users see "Overall difficulty" (the number in the GeoDan hub) and the skillset panel. The skillset panel does not repeat the overall number.

**Gmsd.** Its purpose is to run the level and judge how much of each skillset the level has. Example: a cube-and-wave-heavy level with high CPS. Its timings are likely to carry the level, and its stamina and high-CPS load is high. MinaCalc takes rows of (column bitmask, time) in 4, 6 or 7 keys and returns an overall rating plus stream, jumpstream, handstream, stamina, jackspeed, chordjack and technical. GD has no columns, so the encoding of a run into rows is the design question, and the one that decides whether the number means anything. Candidates to test: one column per player (dual runs make real chords), columns by input type, columns by gamemode, and hazard events as extra columns. Hazard threading is invisible to a presses-only encoding, so Gmsd is a second opinion on rhythm and input density, not on tightness.

**Carries.** The share of the level's difficulty that each gamemode or skill carries (for example Cube 62%, Wave 21%, Ship 9%). It is shown in the stats panel and labels the level's primary carry. It comes from the same gamemode and pattern data as the skillset tags.

Prototype plan, in order:
1. Get the MinaCalc C++ (`minacalc-rs` vendors it, MIT per its Cargo files; no top-level LICENSE file was seen, so keep the notices and re-check).
2. Build a small CLI, `cli/gmsd_cli.cpp`, outside the Geode mod. Input: a session folder or `inputs.csv`.
3. Run it on Jumper, both Fingerdash runs, Hexagon Force (dual) and the anchors, with several encodings, and compare against your own estimates.
4. If an encoding separates levels sensibly, fit a map from Gmsd to your scale the way the Dan mapping is fitted, then add `gmsd` (and the skillset shares and carries) to the case file (schema v5, optional, null when not measured).
5. Add a disagreement note when Dan and Gmsd are far apart. It is a flag, not an error.

**Skillset tagging.** AREDL tags come from level structure (gamemode shares, speeds, gaps, memory), not from presses, so they are measured from what we already record: per-frame gamemode, speed, clearance and input rhythm. Gmsd's pattern shares add the rhythm side. Output: a main skillset and secondary skillsets with shares, in the case file. It needs your AREDL tag lists for the levels you rate, as the test set.

**Tag vocabulary (fixed by the owner, 2026-12-02, from the AREDL tag filter).** The version tags (2.2 down to 1.5), Medium, Long and NONG are not used. Kept, 29 tags:
- Length: XL (2 to 3 minutes), XXL (3 minutes or more), one class per level (owner, 2026-12-02).
- Structure and rhythm: 2P, Circles, Clicksync, Fast-Paced, Slow-Paced, Timings, Chokepoints, Unbalanced, High CPS, Flow, Nerve Control.
- Reading and gimmicks: Learny, Memory, Gimmicky, Mirror, Bossfight.
- Gamemodes: Cube, Ship, Ball, UFO, Wave, Robot, Spider.
- Swing and duals: Old Swing, New Swing, Duals.
- Catch-all: Overall.

Memory stays in the vocabulary but has no classifier (see Phase 6). XL and XXL come from level length, which the recorder knows from the run.

## 5. The GeoDan button (design in progress)

Facts today: `tools/src/main.cpp` adds a "TOOLS" text button at the bottom right of the pause screen and of the level page, which opens a popup with a pill switch per tool (`core/tool_registry.hpp`).

Decided by you on 2026-12-02:
- A GeoDan button replaces the TOOLS button. It is based on the old GeoDan Dan button.
- It sits literally at the bottom-right corner of the screen, below the play button in the pause menu, not inside a context menu.
- The tools options live inside it.

Mockup: https://claude.ai/artifact/XZW2f4UWV8uE1Yij4MYYKA (private; PC and phone views, dan sublevels, skillset panel). Source: `docs/mockups/geodan-hub.html` and `docs/mockups/assets/dan-base.jpg` (copied in the handoff commit).

Decided from the mockup (2026-12-02):
- Dan badge: the dan symbol image with sublevel marks on top. Five states: low (two dashes), low/mid (one dash), mid (none), mid/high (one plus), high (two pluses).
- The hub shows the badge, the dan estimate, the overall difficulty, and an Analyze button at the bottom.
- The + at the top right of the hub opens the stats panel: skillsets and carries. The overall number is not repeated there.
- The owner supplied one sheet (4K regular) with the numerals 1 to 10 and the Greek letters alpha to kappa. It is a single screenshot; the badge set still has to be cut into 20 images, which needs the owner's OK first (image making is user-interrupted).
- Licence: the badge art comes from screenshots of mania-tracker. The code of its fork (`mania-hub-copy`) is MIT, but that does not cover the images. Check the image licence before the mod ships them; until then the mod uses placeholders.

Needs your sketch before code: the button's look and size, what the hub shows and in what order, whether the level page keeps one, and where the Dan result and the analyze action go. Until then the existing TOOLS button stays, so nothing regresses.

Open points to settle with the sketch: popup size (the v2 plan said 480x312, fits the phone), whether tools and Dan are tabs or one scroll, the "analyze" entry, and the Dan List cleanup setting (auto-delete of session folders, with a setting to turn it off).

## 6. Phases

### Phase 0, done
Recorder, hitbox tools, trajectory preview (Eclipse port, EPL-2.0, see `THIRD_PARTY_NOTICES.md`), I/I Analyzer, verdict, case file, skill solver, Dan mapping, scorer, solid clearance (A27), unclassified-object fix (A37), 33 portable test suites.

### Phase 1, now, no PC needed (about 3 to 4 hours)
1. Gmsd prototype CLI and the encoding comparison (1.5 to 2 hours).
2. Skillset tagging design in `docs/dan-analyzer-design.md`, plus a first portable classifier (1 hour).
3. GeoDan button design doc from your sketch (30 minutes once the sketch arrives).
4. Macro bot input-schedule module and design (1 to 1.5 hours).

### Phase 2, needs the PC
1. Build and test `player-outer-box` (A29), then merge. Existing anchor sessions are inner-box and must be re-recorded.
2. Re-record the anchors: Stereo Madness, Jumper, Theory of Everything 2, later Clubstep and Deadlocked.
3. A38: a capture freeze should downgrade the verdict, not reject the session. Needs your OK on the rule.
4. Implement the GeoDan button and move the tools into it (about 2 hours of code, one PC build).
5. Dual-ship fps retest.

### Phase 3, Dan Analyzer calibration
1. Fit the anchor curve with at least five full runs.
2. Settle the solver constants (power-mean k = 4, 40 px reference, bin representatives, pass tolerance candidate plus or minus 0.15) against held-out anchors.
3. Check the open scoring notes: 61 presses without takeoff and 27 unexplained deviations on a trusted Jumper run.
4. Show the result in the GeoDan hub.

### Phase 4, Gmsd and skillsets in the product
Case file v5, the Gmsd to scale map, skillset tags, disagreement flag, hub display.

### Phase 5, simulator and macro bot
1. Trajectory phases P2 to P7: paths and death point, timing windows, other gamemodes, hidden-player cross-check (A34 and A33 first).
2. Macro bot in the Geode mod: frame-accurate replay, recorded by the existing recorder.
3. Simulator: beam search at 240 Hz, swag-route re-check, the coins and routes popup.

### Phase 6, not planned
Dropped by the owner on 2026-12-02: platformer ladders (every level stays analysed as Classic), the Memory skillset classifier, and the Android 64-bit test. They come back only if the owner reopens them. The repo LICENSE decision stays open (section 8).

## 7. Working rules

- A finished tool or submod is merged into `workflow-claude/master`, only after you test or approve it. After you test that master, it goes to the alpha branch.
- Every fix is logged in `docs/BUGLOG.md`.
- Show the implementation process and a time estimate before executing, unless you say not to.
- Image, art and video making is user-interrupted before confirmation.
- Do not look in the user's `geode/mods/mods` folder; it holds old GeoDan builds.
- Rebuild only what changed (incremental, no clean): `cd tools && geode build --ninja`.
- Licences: new code and dependencies must be MIT, Apache-2.0 or BSD. EPL-2.0 is accepted for the Eclipse port only (section 9).
- No PC access right now (from 2026-12-02): only work that builds and tests in the sandbox (`core/`, `cli/`, `tests/`, docs) goes ahead. Mod code stays unwritten or is marked fixed-untested.

## 8. Open decisions

| Decision | Needed from | Blocks |
|---|---|---|
| GeoDan button sketch | Done (mockup) | Phase 2 item 4 can start |
| Dan symbol images for 1 to 10 and other letters | Done (one sheet received); cutting it into 20 images needs your OK | Full badge set |
| Gmsd encoding of a GD run | The Phase 1 prototype, then you | Phase 4 |
| AREDL tag lists for rated levels | You (the tag vocabulary is done) | Skillset tagging test set |
| A38 rule change for capture freezes | You | Sessions with a hitch stay rejected |
| Repo LICENSE | You, from MIT, Apache-2.0 or BSD | None |
| Solver constants and pass tolerance | Anchors | Phase 3 |
| Badge image licence (mania-tracker screenshots) | You or the source | Shipping the badges |

## 9. Decisions log

2026-12-02, owner:
- Phase 6 is dropped: no platformer, no Memory classifier, no Android.
- Licences: MIT, Apache-2.0 and BSD may be used. EPL-2.0 is accepted for the Eclipse trajectory port (`tools/src/eclipse_*`, see `THIRD_PARTY_NOTICES.md`); those files stay under EPL-2.0 and the rest of the repo is not affected. MinaCalc is MIT, so Gmsd is allowed; its top-level LICENSE file still has to be checked when the code is fetched.
- XL and XXL stay in the skillset tag list; version tags, Medium, Long and NONG are out.
- Length tags: XL is 2 minutes up to 3, XXL is 3 minutes or more.
- Badge art: the owner suggests redrawing the numeral and Greek-letter badges as vectors from the scaled-up sheet instead of shipping the screenshots. Not started; image making needs the owner's go-ahead first, and a traced copy is still derived from the source art, so the licence question is open until the source is checked or the designs are original.
- The PC is not available for now; Phase 2 waits.
