// This Source Code Form is subject to the terms of the Eclipse Public License,
// v. 2.0. If a copy of the EPL was not distributed with this file, You can
// obtain one at https://www.eclipse.org/legal/epl-2.0/.
//
// Adapted from Eclipse Menu, src/hacks/Player/ShowTrajectory.cpp
// (https://github.com/EclipseMenu/EclipseMenu, EPL-2.0). Modified for GeoDan Tools:
// Eclipse's menu, hack registry and config modules are replaced by the mod setting
// "trajectory-preview"; state is kept in this namespace; the hooks that GeoDan's own
// overlay already uses (handleButton, playerTouchedRing, activateObject,
// playEndAnimationToPos, onQuit) are not repeated here but call into this header.
// See THIRD_PARTY_NOTICES.md. Nothing in core/ includes this file.
//
// Live preview only: two hidden PlayerObjects (jump held, jump released) are stepped
// with the game's own physics and drawn as paths. It never changes the real player.
#pragma once

#include <Geode/Geode.hpp>

namespace geodan::tools::trajectory {

// True while the hidden players are being stepped. GeoDan's own hooks return early
// then, so a simulated death, orb, pad or level end is never recorded.
bool isSimulating();

// The real player's button state (button 1 = jump), reported from GeoDan's handleButton hook.
void onButton(bool down, int button, bool isPlayer1);

// Hooks that cannot see this file's state use these.
bool isHiddenPlayer(PlayerObject* player);
void markSimulationDead();
void setFrameDelta(float dt);   // real player's step length divided by the time warp
void tick();                    // once per frame: simulate and draw, or hide

// Per-level setup and teardown (PlayLayer init and onQuit).
void initFor(PlayLayer* layer);
void quit();

}  // namespace geodan::tools::trajectory
