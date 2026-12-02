# Macro bot: design and input schedule (2026-12-02)

Status: the portable schedule module is built and tested in the sandbox. The in-game replay hook is **not written**; it needs the PC (not available right now). Nothing here has run in the game.

## Purpose

The macro bot replays a list of button events frame-accurately, so that (a) a recorded run can be replayed and recorded again, and (b) the later simulator, which finds inputs by search, has a way to play them in the real game. The recorder already writes what the bot needs to start from: `inputs.csv`.

## The schedule (`core/macro_schedule.hpp`)

- An event is `(tick, down, button, player1)`. A tick is one physics step at a fixed rate, default 240 Hz (the rate the trajectory model checks collisions at, `docs/trajectory-design.md`).
- `fromInputs` converts recorder nanoseconds into ticks from an origin timestamp. `cli/macro_schedule_cli.cpp` uses the first captured frame as the origin.
- Rounding to the nearest tick costs at most half a tick (2.08 ms at 240 Hz). On the four test sessions the largest error was 1.0 to 2.0 ms.
- The recorded flag is kept as is. In the recordings a single-player press has `player1 = 0`: the recorder logs the flag the game passes to `GJBaseGameLayer::handleButton(down, button, isPlayer1)` (`tools/src/overlay.cpp`). The replay must pass the same three values back unchanged, not "fix" the flag.
- Each button of each player must alternate press, release, press. A release with no earlier press is dropped and counted (all four test sessions start with one release at 6.5 to 7.5 ms that carries `player1 = 1`; the cause was not checked, probably the game's own start-up). A hold shorter than one tick gets its release moved one tick later. At one tick a release sorts before a press.
- File format: first line `tick_rate,240`, then `tick,down,button,player1` and one event per line. `validate`, `toCsv` and `fromCsv` check and round-trip it.
- `Cursor::due(tick)`: returns each event once, in order, once the current tick has reached it. If the hook skips a step the events come out late, never lost.
- `shiftPress(schedule, n, deltaTicks)`: moves press n and its release together, refusing a move that crosses a neighbouring event. This is the primitive for the timing-window scans of trajectory phase P5 ("what if this press were 1 tick early or late").
- The simulator's search should write its answer as a `Schedule`, so the same file feeds the bot.

## What is not known yet (needs the PC)

1. **Clock alignment.** The recorder stamps events with wall-clock nanoseconds. The game steps in 1/480 s sub-steps and a press starts a jump 0 to 7 sub-steps into a captured frame (BUGLOG A34 notes, `docs/trajectory-design.md`). So the schedule's tick 0 and the game's own step counter have an unknown offset of a few ticks. It has to be measured: replay a recorded run and compare the replayed player path with the recorded `states.csv`; the trajectory replay driver already gives the error per frame.
2. **Where to count ticks.** The hook needs a step counter. Whether the layer exposes one or the hook must count its own physics-step calls is not decided; check on the PC.
3. **Frame rate and physics rate.** Whether 240 Hz is the right tick or the hook should work in the game's 480 Hz sub-steps is open. The format stores the rate, so either works.
4. **Determinism.** A replay only matches if the level is deterministic and the attempt starts the same way. Random triggers, practice mode and respawn state are not considered yet.

## Mod side, planned and not started (about 2 hours of code plus one PC session)

1. Load a schedule file from a path in the mod's settings (or the last session folder).
2. On an attempt start, reset a `Cursor` and the tick counter.
3. Each physics step, call `cursor.due(tick)` and, for each event, call the game's `handleButton(down, button, player1)`.
4. Let the existing recorder record the replay as usual, so the two runs can be compared.
5. Stop on death, level complete or user stop; never act outside a level.

## Tests

`tests/test_macro_schedule.cpp`: tick conversion and origin, quantization bound, leading release drop, short-hold bump, error codes, two players, same-tick order, CSV round trip and errors, cursor with skipped steps, press shifting and its refusals. `macro_schedule_cli` runs on the four test sessions (2, 3, 4, 6) and the schedules look right against `inputs.csv`.
