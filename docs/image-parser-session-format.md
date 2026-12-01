# Recorder session format v1 — Image Parser handoff

**Status:** Candidate contract on `workflow-codex/level-recorder`. The writer and schema are experimental; no parser implementation or compatibility test exists yet.

## Directory layout

```text
<session>/
├── manifest.json
├── frames.csv
└── frames/
    ├── frame_000000.png
    ├── frame_000001.png
    └── ...
```

The manifest shape is defined by `schemas/recorder-session-v1.schema.json`. The schema version is explicit and must be checked before parsing.

## Manifest semantics

- `status`: `recording` means the session may still be changing (or the process stopped unexpectedly); `complete` is a normally finalized session; `incomplete` is an intentionally stopped/aborted session; `error` indicates a writer or finalization failure.
- The parser should process `complete` sessions by default. It may offer `incomplete` sessions for explicit inspection, but must not treat `recording` or `error` as complete input.
- `width`, `height`, and `target_fps` describe the requested output. The parser must validate actual decoded PNG dimensions against width/height.
- `frames_written` is the number of successfully written PNGs, not the number of expected cadence slots.
- `missed_capture_intervals` is the aggregate number of absent capture-cadence slots reported by the capture timeline, including intervals associated with frames later dropped by the writer queue. `writer_queue_drops` counts captured frames rejected by the bounded writer queue. They are different failure modes and must not be combined.
- `start_unix_ns` and `end_unix_ns` are wall-clock Unix timestamps in nanoseconds. `end_unix_ns` is null while recording.
- Frame timestamps in CSV are monotonic nanoseconds relative to the recording timeline; they are not Unix timestamps and should be used for timing analysis.
- `first_sequence` and `last_sequence` are the actual first and last successfully written capture sequence numbers. They may be null for an empty session. They are not inferred from the frame count.
- `stop_reason` is diagnostic text, not a parser control token. Treat it as untrusted display text.

## CSV contract

UTF-8-compatible, comma-separated text with one header row and one row per successfully written PNG:

```csv
sequence,timestamp_ns,delta_ns,missed_intervals,write_status
0,0,0,0,written
2,33333333,16666666,1,written
```

- `sequence`: original capture sequence number. Gaps are valid and must be preserved.
- `timestamp_ns`: monotonic timestamp from the session start.
- `delta_ns`: time since the previous captured frame; the first written frame has delta 0.
- `missed_intervals`: capture-cadence intervals missed before this captured frame.
- `write_status`: currently `written` for every row; failed writes do not get a CSV row.

## Frame naming and consistency checks

Frame filenames are `frame_` + sequence padded with at least six decimal digits + `.png`. Padding is a minimum width, not a maximum; larger sequence values are not truncated.

A parser should verify:
1. Manifest schema version is supported and status is eligible for parsing.
2. CSV header matches exactly and every data row parses.
3. CSV row count equals `frames_written`.
4. Sequence numbers and timestamps are strictly increasing. If the first sequence is 0, its delta is zero; otherwise its delta is positive. For contiguous persisted sequences, delta equals the timestamp difference. Across sequence gaps, delta is positive and no greater than the persisted timestamp difference because intervening captures may have been dropped.
5. Every CSV sequence has exactly one matching PNG file; no missing file is silently skipped.
6. Every decoded PNG has the manifest dimensions.
7. The first/last CSV sequence agrees with manifest first/last sequence, or both are null for an empty session.

Do not synthesize frames to fill sequence gaps or force the output to 60 FPS. Real timestamps are authoritative; gaps and drops are evidence the analyzer may need.

## Publication rule

The recorder writes a manifest with status `recording` when a session starts. On clean shutdown it drains accepted work, closes files, and replaces the manifest with status `complete`. On intentional abort it writes `incomplete`; on writer failure it attempts to write `error`. A parser should not start consuming a session while its status is `recording`.

The current writer does not provide a filesystem transaction across all files. A crash can leave a `recording` manifest, temporary files, or a partially written session. The parser must reject or quarantine malformed/inconsistent sessions rather than guessing.

## Compatibility note

This v1 contract describes the current portable session sink only. The actual PNG encoder, background worker lifecycle, parser implementation, and end-to-end compatibility test are still pending. Changes to the manifest shape require a schema-version increment rather than silently reinterpreting v1 fields.

## Schema v2: MP4 storage

Sessions recorded with `FrameStorage::Mp4` use `schemas/recorder-session-v2.schema.json`. The PNG format above is unchanged and remains the default.

v2 adds `input_file: "inputs.csv"`. The live recorder writes it when the session stops, with columns `time_ns,down,button,player1` (down and player1 are 1 or 0). `time_ns` uses the same clock base as `frames.csv`. The file is written even for incomplete sessions.

v2 also adds `level_name`: the level's name from the game when the session started, as a JSON string, or `null` when it was not known. Older v2 sessions recorded before this field have no `level_name` key; the I/I Analyzer reports them as `unknown`.

```text
<session>/
├── manifest.json
├── frames.csv
└── video.mp4
```

- `schema_version` is `2`, and the manifest carries `frame_storage: "mp4"`, `video_file: "video.mp4"` and `frames_directory: null`. No `frames/` directory is created.
- `video.mp4` is H.264 (`yuv420p`), constant-rate at `target_fps`, with one video frame per written CSV row in CSV order. The CSV holds the real timing; the video's timestamps are nominal.
- The CSV contract is identical: one row per written frame, same columns, same sequence rules.
- `complete` is written only after the encoder process exits with status 0. A failed or interrupted encode is `incomplete` or `error`, and `video.mp4` must not be used.

Consistency checks for v2, replacing checks 5 and 6 above:
- Decoded frame count of `video.mp4` equals the CSV row count and `frames_written`.
- The video's width and height equal the manifest's `width` and `height`.
- Gaps in CSV `sequence` are preserved as metadata only. The encoded video contains no synthesized frames for them.

Android does not use this format yet. It needs an in-process encoder, and that work is separate from this change.

## `states.csv`

One row per captured frame, written by `core/recorder_state_log.hpp`. It is not read by the Image Parser, which uses it only to detect dual mode.

| Column | Meaning |
|---|---|
| `sequence` | Frame number, same as `frames.csv` |
| `mode` | Player 1 gamemode: `cube`, `ship`, `ball`, `ufo`, `wave`, `robot`, `spider` or `swing` |
| `upside_down` | `1` when player 1's gravity is flipped, otherwise `0` |
| `gravity` | `PlayerObject::m_gravity` for player 1 |
| `world_x`, `world_y` | Player 1 world position. Written with 9 significant digits, so a 32-bit float reads back exactly. Files recorded before 2026-11-30 have 6 significant digits (0.01 resolution from x = 1000, 0.1 from x = 10000); readers must not assume more precision than the file has. |
| `mode_p2`, `world_x_p2`, `world_y_p2` | The same for player 2. Empty in a solo run. |


### `hitboxes.csv` entity kinds

`frame` (the sentinel row), `player`, `hazard` and, since A29, `player_outer`. `player` is the player's inner box (`getObjectRect(0.3, 0.3)`) and `player_outer` is the outer box (`getObjectRect()`), with the same id (1, or 2 in dual runs). Sessions recorded before A29 have no `player_outer` rows; the analyzer then measures hazard clearance from the inner box and the case file says `hazard_box: inner`. Clearance from the two boxes is not comparable (about 10.5 units, 17.7 px per side at the reference scale). Solids are measured from the inner box, the one the user's definition makes lethal on solids.

## `level_objects.csv`

One file per session, written once at the start of a recording by the tools mod (`tools/src/recorder_geometry.hpp`, `snapshotLevelObjects`) and read by `core/level_objects.hpp`. It is the static geometry the trajectory simulator collides against: `hitboxes.csv` holds only the player and hazards, so solids were never recorded (BUGLOG A27). Sessions recorded before this file existed do not have it; every reader must treat it as optional.

| Column | Meaning |
|---|---|
| `index` | Object-array index plus one. The same id `hitboxes.csv` gives a hazard, so the two files can be joined. Not an editor object id. |
| `object_id` | The editor object id (8 is the spike, 1705 the saw). Tells block kinds apart where `GameObjectType` does not. |
| `type` | `GameObjectType` number from the 2.2081 bindings |
| `category` | `hazard`, `solid`, `modifier` or `unclassified` (`core/hitbox_model.hpp`) |
| `status` | `ok`, or why no shape was taken: `shape_failed` or `polygon_too_small`. These rows are kept so an object the model cannot represent counts as unsupported, never as empty space. |
| `vertex_count` | Number of polygon vertices. `ok` rows need at least 3. |
| `vertices` | `x y x y ...` in level units (the object layer's coordinates). Already rotated; no separate rotation is stored. |
| `edge` | `ax ay bx by`: the lethal edge of a hazardous slope, else empty. The polygon is still the whole slope; only this edge kills. |
| `outer_box` | `minX minY maxX maxY`: the game's own rect for the object, `getObjectRect()`. Empty if not taken. |
| `inner_box` | The same rect taken with the 0.3 scale the player's inner box uses, `getObjectRect(0.3, 0.3)`. Empty if not taken. |

Which of the two boxes the game tests an object against is BUGLOG A29 and is not settled, which is why both are stored: the trajectory model can be fitted with either. Format revision 2 (2026-11-29) added `object_id`, `edge`, `outer_box` and `inner_box` and removed the `hazard_edge` status; a revision 1 file fails the header check. No revision 1 file was ever recorded.

Check a dump from the PC with `level_objects_cli <session folder>`: it prints counts, unsupported reasons, the block kinds present, the level extent and warnings.

Included: every object the per-frame hazard snapshot would consider (not decoration, not the ignored pickups, not group-disabled or no-touch at the start of the run). Moving objects, toggles and triggers are not tracked: a level that uses them must be treated as unsupported by the simulator. Not checked in game yet: that these coordinates are the same space as `world_x` and `world_y` in `states.csv`. That is the first thing to verify on a real session.

The reader is strict (`parseLevelObjectsCsv`): a bad header, a repeated or non-increasing index, a vertex count that does not match, a non-finite number, an inverted box, an edge that is not four numbers or an unknown category rejects the file with `line <n>: <code>`.

## `trajectory.csv`

Optional. Written at the end of a session recorded with the tools mod setting **Trajectory log** on; absent otherwise, and every reader must treat it as optional. For every frame that reaches `states.csv` it holds the game's own prediction: where the player goes over the next steps if jump is held from now on, and if it is released now. The tools mod steps two hidden copies of the real player with the game's physics (`tools/src/eclipse_trajectory.cpp`, adapted from Eclipse Menu, EPL-2.0; see `THIRD_PARTY_NOTICES.md`). Nothing is drawn, so it is not in the video, and the real player is not touched. Format and strict reader: `core/trajectory_log.hpp`.

| Column | Meaning |
|---|---|
| `sequence` | The captured frame the prediction was made at. Same numbers as `frames.csv` and `states.csv`. |
| `player` | 1, or 2 in dual runs |
| `branch` | `held` (button down from now on) or `released` (button up now) |
| `step` | Steps simulated from the frame's own position. 0 appears only as a death on the very first step. |
| `dt` | Length of one step in the game's own unit, where 1.0 is one 60 Hz frame: the real player's update length divided by the time warp. A real session reads 0.25 (four steps a frame, 1/240 s) and 0.125 at half step lengths. Constant inside a path. `step * dt / 60` is the time ahead in seconds. |
| `x`, `y` | The hidden player's position after that many steps. Same member and units as `world_x`, `world_y` in `states.csv` (`PlayerObject::m_position`). |
| `status` | `ok`, or `dead`: the simulated player was destroyed there. Nothing follows a `dead` row of the same path. A path with no `dead` row survived its horizon. |

Each path runs 120 steps and is thinned to one row every 4 steps plus its last step; a path that dies always ends on its exact death step. A session keeps at most 600000 rows (later ones are counted and dropped; the game log says so). Checked on a real Hexagon Force session (A36): the first version recorded `m_position`, which a hidden player's `update` does not advance, so every path was stationary; it now records the node position. Still to check after that fix: that the first steps line up with the real player's next `states.csv` row.

The reader is strict (`parseTrajectoryCsv`): a bad header, `dt` that is not positive or changes inside a path, a sequence that goes down, a step that does not increase, a row after a `dead` row, or a non-finite number rejects the file with `line <n>: <code>`.

