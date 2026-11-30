# Third-party notices

## Eclipse Menu (adapted: `tools/src/eclipse_trajectory.*`)

- Source: https://github.com/EclipseMenu/EclipseMenu (also seen at https://github.com/Uproxide/EclipseMenu), `src/hacks/Player/ShowTrajectory.cpp`.
- Licence: Eclipse Public License 2.0 (per the project README and its Geode mod page). Text: https://www.eclipse.org/legal/epl-2.0/
- Status: `tools/src/eclipse_trajectory.hpp` and `.cpp` are adapted from `ShowTrajectory.cpp` (EPL-2.0 header in each, marked modified). The upstream file carries no licence header of its own; the licence is the repository's.
- Use here: the live trajectory preview in the tools mod may be adapted from it. Adapted code goes only in files named `tools/src/eclipse_*`, keeps the original copyright and licence header, and is marked as modified. Those files stay under EPL-2.0 and their source is available in this repository.
- Not used in: `core/` (our own portable model and the scorer).
