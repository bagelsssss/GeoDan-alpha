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

The marks are generated to match the hand-made reference marks: the same ring structure (black, dark, tinted ring, gradient core), a 5 px gap (measured between the dark outlines) between the two marks, and a soft shadow. The ring is tinted along each symbol's own gradient. Regenerate with `tools/badges/`.

## Licence
The symbols are based on the Pusab font. Its licence (Flat-it, freeware, commercial and non-commercial use allowed, credit optional) is in `Flat-it_License.txt`. Credit "Flat-it" in the mod's credits as a courtesy.

## Delta and gamma
These two bases are rebuilt from hand-made references (delta: prominent upper hook; gamma: asymmetric hook with a straight stem) with `tools/badges/gen_from_reference.py`, which keeps the reference's shape and colours and gives it the same outline layers as the others. The other 18 come from the symbol sheet.
