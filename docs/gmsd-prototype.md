# Gmsd prototype (2026-12-02)

Status: prototype built and run in the sandbox. Nothing here has been checked against your own level estimates, because the real sessions (Jumper, both Fingerdash runs, Hexagon Force, Deadlocked) are on your PC, not in the repo. Gmsd stays internal; users see "Overall difficulty" (`docs/ROADMAP.md` section 4).

## What exists

- `core/gmsd_encoding.hpp` (portable): turns an `inputs.csv` log into MinaCalc rows. Test: `tests/test_gmsd_encoding.cpp`.
- `cli/gmsd_cli.cpp`, built by `cli/build_gmsd.sh` (about 7 seconds, MinaCalc objects are cached): reads a session folder, or makes steady taps with `--synth HZ SECONDS`, and prints MinaCalc's overall rating and seven skillset ratings for each encoding.
- `third_party/minacalc/`: MinaCalc C++ from `minacalc-rs`, MIT, with `NOTICE.md` and the Etterna licence text. MinaCalc is not linked into the Geode mod.

Run (repo root):

```bash
./cli/build_gmsd.sh
~/geodan-build/gmsd_cli /path/to/session --encoding all
~/geodan-build/gmsd_cli --synth 8 30 --encoding all
```

## Encodings

| Name | Columns | Keys |
|---|---|---|
| `single` | every press in column 0 | 4 |
| `per_player` | player 1 column 0, player 2 column 1; presses within 1 ms share a row (a chord) | 4 |
| `press_release` | press column 0, release column 1 | 4 |
| `alternate` | presses alternate column 0 and 1 | 4 |
| `by_mode` | cube 0, ship 1, ball 2, ufo 3, wave 4, other 5 (needs `frames.csv` and `states.csv`) | 6 |

Not built: hazard events as extra columns (needs the case file's close-approach data; do it once the plain encodings are judged).

## What the sanity runs show

Steady taps, 30 s, MSD at rate 1.0 (overall):

| Taps per second | single | alternate | press_release |
|---|---|---|---|
| 2 | 5.28 | 4.81 | 9.62 |
| 4 | 9.84 | 8.62 | 19.35 |
| 6 | 14.75 | 12.90 | 14.76 |
| 8 | 19.53 | 9.85 | 19.76 |
| 12 | 28.73 | 14.76 | 28.75 |
| 16 | 37.50 | 19.54 | 37.52 |

- `single` rises steadily with tap rate (about 2.3 per tap per second). MinaCalc sees one repeated column, a jack, so `jackspeed` carries the overall number; `per_player` equals it for one player.
- `alternate` is lower and reads as a stream, but it is not monotone either: it drops from 12.90 at 6 Hz to 9.85 at 8 Hz in this run.
- `press_release` jumps around (9.62 at 2 Hz, 19.35 at 4 Hz, 14.76 at 6 Hz). A release 40 ms after a press makes the row spacing uneven, so this encoding is noise. Drop it.
- The four test-level sessions (2, 3, 4, 6) have 2 to 4 presses, so MinaCalc's numbers there (1.7 to 4.6) mean nothing; they only show the pipeline runs on real files.

## Open

- The numbers have no scale yet. MinaCalc's scale is Etterna's; a map to your scale needs real levels with your estimates. Please put Jumper, both Fingerdash runs, Hexagon Force and Deadlocked sessions (at least `inputs.csv`, `frames.csv`, `states.csv`) on a branch, or run the CLI on the PC and paste the output.
- Tap-rate-only encodings cannot see hazard threading, as the roadmap says. A level with few, precise clicks reads easy. Gmsd stays a second opinion.
- `single` and `alternate` are the candidates to compare on real levels; `per_player` matters for dual runs only.
