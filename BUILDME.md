# BUILDME — build and test GeoDan candidates

Status: **superseded for building by `BUILD.md`.** This file keeps the verified toolchain versions below. Its older branch table and candidate-worktree commands (blocks B, C and D) described retired branches and were removed on 2026-11-29. Codex's independent findings were never combined into this file.

Roadmap: tools and the level recorder are done; the Input/Image Analyzer (I/I Analyzer) and the dan analyzer are in progress; the simulator submod is not started. The working line is `workflow-claude/master`, which merges into `alpha-branch` and then `main`.

For the current build and test commands, use `BUILD.md`.

## 2. Prerequisites (verified on Arch)

| Tool | Verified version |
|---|---|
| git | 2.56.1 |
| g++ | 16.2.1 |
| cmake | 4.5.0 |
| ninja | 1.13.2 |
| python3 | 3.14.10 |
| geode CLI | 4.0.1 (reports SDK 5.11.2 via `geode sdk version`) |
| Geode SDK | 5.11.2 at `/home/bagel/.local/share/Geode/sdk` |

The mod targets Geode 5.11.2 (`tools/mod.json`), which matches the SDK. The CLI is older, so check the first build's messages for version complaints.

The Windows build from Linux needs cross-compilation tools (`geode sdk install-linux`). Not yet installed. It downloads a Windows SDK, so run it only after you approve it.

## 3. Command blocks

Replace `~/GeoDan` with your clone's path.

### A. Preflight — verified on Arch

```bash
set -euo pipefail
for t in git g++ cmake ninja python3 geode; do
  printf '%-8s ' "$t"
  if command -v "$t" >/dev/null; then "$t" --version 2>/dev/null | head -1 || true; else echo MISSING; fi
done
echo "GEODE_SDK=${GEODE_SDK:-<not set>}"
geode sdk version
```

### E. In-game test (see `BUILD.md` section 6 for the current recorder steps)

- Settings: `hitboxes`, `hitbox-trail`, `unclassified`, `trajectory` (trajectory build only), `level-recorder`, and `portrait-preview-test` (diagnostic).
- Level: any level. The project does not name one.
- Hitboxes and trail: enable them; hitboxes should outline objects and the trail should show behind the player.
- Recorder: enable Level recorder, play a few seconds, then restart. Each restart starts a new session.
- Output: `recordings/session_<unix ns>/` containing `manifest.json`, `frames.csv`, `hitboxes.csv`, and `frames/frame_000000.png`. Find it with:
  `find ~/.local/share/Steam/steamapps/compatdata/322170 -type d -name recordings 2>/dev/null`
- Pass: the folder exists, the PNGs open at 360×1080, and the game doesn't stutter badly.
- Fail: send the Geode log (search for `GeoDan`), `manifest.json`, and a screenshot of the portrait preview.

## 4. Known blockers

- Open recorder bugs are tracked in `docs/BUGLOG.md` (R3, R5, R6, R7, R13, R15).
- The Geode mod can only be built and tested on the user's PC; the agent sandbox has older Geode bindings (T7).
- 16 of 26 portable test suites are not run by any CI workflow (T8), and CI is manual.
