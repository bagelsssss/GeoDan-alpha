#!/usr/bin/env bash
# Builds cli/gmsd_cli with the vendored MinaCalc (third_party/minacalc). Run from the repo root.
# Output goes to ${GEODAN_BUILD:-$HOME/geodan-build}. MinaCalc objects are rebuilt only when missing or older.
set -euo pipefail
out="${GEODAN_BUILD:-$HOME/geodan-build}"
mc=third_party/minacalc
mkdir -p "$out/minacalc"
# Third-party code is compiled without our warning flags: -w, and NDEBUG as in Etterna's release builds.
mcflags=(-std=c++20 -O2 -w -DSTANDALONE_CALC -DNDEBUG -I"$mc" -I"$mc/MinaCalc")
for f in API Guarded MinaCalc/MinaCalc; do
  obj="$out/minacalc/$(basename "$f").o"
  if [ ! -f "$obj" ] || [ "$mc/$f.cpp" -nt "$obj" ]; then
    g++ "${mcflags[@]}" -c "$mc/$f.cpp" -o "$obj"
  fi
done
g++ -std=c++20 -O2 -Wall -Wextra -Werror -Icore -I. -I"$mc" cli/gmsd_cli.cpp \
  "$out/minacalc/API.o" "$out/minacalc/Guarded.o" "$out/minacalc/MinaCalc.o" -o "$out/gmsd_cli"
echo "built $out/gmsd_cli"
