# MinaCalc (vendored)

- What: MinaCalc v527, Etterna's difficulty calculator (C++), used only by `cli/gmsd_cli.cpp` (the Gmsd prototype). It is not linked into the Geode mod.
- Upstream: https://github.com/etternagame/etterna, MIT licence, `LICENSE-Etterna` in this folder (Copyright (c) 2016-2023 Etterna).
- Taken from: https://github.com/Glubus/minacalc-rs at commit `99a9d6a2995e57f9e134b2175aecc337fbb80efd` (MIT per its README and Cargo files; the repository has no top-level LICENSE file), folder `crates/minacalc-sys/c_code`.
- Changes: that crate's `patches/configurable-calc.patch` was applied (configurable score goal and caps, exception-safe `Guarded.*` entry points); `MinaCalc/CMakeLists.txt` was left out. Nothing else was edited.
- Build: `cli/build_gmsd.sh` compiles it with `-DSTANDALONE_CALC -DNDEBUG` (as `minacalc-sys/build.rs` does) and `-w`.
