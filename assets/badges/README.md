# Dan badges

20 symbols (1 to 10, alpha to kappa) x 5 sublevels = 100 PNGs, transparent background, all five of a symbol share one canvas size so they line up in the UI.

| Suffix | Sublevel | Mark |
|---|---|---|
| `_mm` | low | two dashes |
| `_m` | low/mid | one dash |
| (none) | mid | base badge |
| `_p` | mid/high | one plus |
| `_pp` | high | two pluses |

Files are named `NN_name[_suffix].png`, for example `11_alpha_pp.png`. `manifest.json` has each symbol's glyph height and canvas size.

The marks are generated, not drawn: each takes its symbol's own outline (measured as a colour profile from the edge inwards) and its own fill gradient (fitted direction and colour ramp). Regenerate with the scripts in `tools/badges/` if the base art changes.

## Licence
The symbols are based on the Pusab font. Its licence (Flat-it, freeware, commercial and non-commercial use allowed, credit optional) is in `Flat-it_License.txt`. Credit "Flat-it" in the mod's credits as a courtesy.
