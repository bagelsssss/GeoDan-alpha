# Build and test GeoDan (current master)

Applies to `workflow-claude/master`. The earlier version of this file pointed at an old recorder commit; that no longer applies.

Status: the portable tests and the two command-line tools were built and run on the user's Arch PC (26 of 26 suites passed at `4ea9ee8`). The Geode mod build below is the same build that produced the recorded sessions on that PC. Nothing on this page was re-run for the current master by the agent that wrote it.

## 1. Requirements

| Item | Notes |
|---|---|
| Geometry Dash with Geode | Windows build under Proton (Steam app 322170) |
| Geode SDK 5.11.2 | `tools/mod.json` pins `5.11.2` |
| FFmpeg API (`eclipse.ffmpeg-api`) | `tools/mod.json` requires `>=2.0.0`. Install it from the Geode mod index before starting the game. |
| g++ 13 or newer, python3 | for the portable tests and the command-line tools |

## 2. Get the code

```bash
git clone https://github.com/bagelsssss/GeoDan.git
cd GeoDan
git fetch origin
git checkout workflow-claude/master
git pull --ff-only origin workflow-claude/master
git log --oneline -1
```

Check that the printed commit is the one you intend to test. Name the branch explicitly: a checkout without it has pulled the wrong branch before (bug T3).

## 3. Build the mod (GeoDan Tools)

```bash
cd tools
export GEODE_SDK="$HOME/.local/share/Geode/sdk"
test -f "$GEODE_SDK/CMakeLists.txt" || { echo "GEODE_SDK is wrong"; exit 1; }
geode build --platform windows --config RelWithDebInfo --ninja
```

The `.geode` file is written under `tools/build`. Copy it into the game's Mods folder only after the build exits with status 0.

## 4. Portable tests (no game needed)

```bash
mkdir -p build
pass=0; fail=0
for t in tests/test_*.cpp; do
  n=$(basename "$t" .cpp)
  if g++ -std=c++20 -Wall -Wextra -Werror -pthread -Icore -I. "$t" -o "build/$n" && "./build/$n" >/dev/null; then
    pass=$((pass+1))
  else
    fail=$((fail+1)); echo "FAIL $n"
  fi
done
echo "pass=$pass fail=$fail"
```

Every suite should pass. A compile error counts as a failure, so do not pipe the compile step through another command.

## 5. Command-line tools (offline analyzer)

```bash
g++ -std=c++20 -O2 -Wall -Wextra -Werror -pthread -Icore -I. cli/case_file_cli.cpp -o build/case_file_cli
g++ -std=c++20 -O2 -Wall -Wextra -Werror -pthread -Icore -I. cli/dan_cli.cpp -o build/dan_cli

./build/case_file_cli "<session folder>"          # prints the case file as JSON
./build/dan_cli "<session folder>" ["<session folder>" ...]
```

Quote session paths: they can contain spaces. Pass `session:frames` to give the video frame count. Use `nb_frames` from ffprobe: in an earlier test a decoded count was one frame lower and made a session look rejected.

## 6. In-game test (recorder)

1. Start the game and check that GeoDan Tools and FFmpeg API are both loaded (Geode menu).
2. In the Tools popup, turn on **Level recorder**.
3. Play a level. Each restart starts a new session. Play to the end if you want a whole-level run: a death or quit makes a partial run (bug A23).
4. Find the session folder: `.../geode/mods/local.geodan-tools/recordings/session_<unix ns>`.
5. The folder holds `manifest.json`, `video.mp4`, `frames.csv`, `hitboxes.csv`, `inputs.csv`, `states.csv`, `touches.csv`, `capture_drops.csv` and `unsupported_reasons.csv`.
6. Check `manifest.json`: `"schema_version": 2`, `"status": "complete"`, and a `stop_reason` of `level_complete` for a whole run.

If `video.mp4` is missing, send `manifest.json` and the Geode log lines that mention `GeoDan` or `FFmpeg`.
