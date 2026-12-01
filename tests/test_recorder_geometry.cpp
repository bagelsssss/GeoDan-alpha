#include <cmath>
#include <cstdint>
#include <iostream>
#include <sstream>
#include <vector>

#include "recorder_geometry.hpp"

namespace rec = geodan::core::recorder;

int main() {
    const rec::CaptureTransform transform{360, 1080, 1.0, 2.0, {100.0, 200.0}};
    if (!transform.valid()) return 1;

    const auto center = transform.worldToCapture({100.0, 200.0});
    if (center.x != 180.0 || center.y != 540.0) return 2;

    const auto rightUp = transform.worldToCapture({110.0, 210.0});
    if (rightUp.x != 200.0 || rightUp.y != 520.0) return 3;

    const std::vector<rec::CapturePoint> corners{
        {95.0, 195.0}, {105.0, 195.0}, {105.0, 205.0}, {95.0, 205.0}
    };
    const auto bounds = rec::boundsFromWorldPoints(corners, transform);
    if (!bounds.valid() || bounds.left != 170.0 || bounds.right != 190.0 ||
        bounds.top != 530.0 || bounds.bottom != 550.0) return 4;

    const auto clipped = rec::clipToCapture({-5.0, 10.0, 20.0, 30.0}, 360, 1080);
    if (!clipped.valid() || clipped.left != 0.0 || clipped.right != 20.0) return 5;
    if (rec::intersectsCapture({-20.0, 10.0, 5.0, 20.0}, 360, 1080) == false) return 6;
    if (rec::intersectsCapture({-20.0, 10.0, -1.0, 20.0}, 360, 1080)) return 7;
    // A37: an unclassified object marks the frame only when on screen or of unknown position.
    if (!rec::unclassifiedMarksFrame({100.0, 100.0, 130.0, 130.0}, 360, 1080)) return 20;   // on screen
    if (!rec::unclassifiedMarksFrame({-20.0, 10.0, 5.0, 20.0}, 360, 1080)) return 21;       // partly on screen
    if (rec::unclassifiedMarksFrame({5000.0, 100.0, 5030.0, 130.0}, 360, 1080)) return 22;  // far ahead
    if (rec::unclassifiedMarksFrame({-90.0, 100.0, -60.0, 130.0}, 360, 1080)) return 23;    // behind
    if (rec::unclassifiedMarksFrame({100.0, 4000.0, 130.0, 4030.0}, 360, 1080)) return 24;  // far above
    if (!rec::unclassifiedMarksFrame({}, 360, 1080)) return 25;                              // unmappable: unknown

    rec::FrameGeometry frame;
    frame.sequence = 17;
    frame.phase = rec::CapturePhase::ActiveGameplay;
    frame.status = rec::GeometryStatus::Valid;
    frame.entities.push_back({rec::GeometryEntityKind::Player, 1, {170, 530, 190, 550}});
    frame.entities.push_back({rec::GeometryEntityKind::Hazard, 42, {200, 530, 220, 550}});
    std::ostringstream csv;
    if (!rec::writeGeometryCsvFrame(csv, frame)) return 8;
    const auto text = csv.str();
    if (text.find("17,active_gameplay,valid,frame,,,,,") != 0) return 9;
    if (text.find("17,active_gameplay,valid,player,1,170,530,190,550") == std::string::npos) return 10;

    // A29: the outer player box is written as its own entity kind, with the player's id.
    frame.entities.push_back({rec::GeometryEntityKind::PlayerOuter, 1, {160, 520, 200, 560}});
    if (!frame.valid()) return 16;   // same id as the inner box is allowed: the kind differs
    std::ostringstream csv2;
    if (!rec::writeGeometryCsvFrame(csv2, frame)) return 17;
    if (csv2.str().find("17,active_gameplay,valid,player_outer,1,160,520,200,560") == std::string::npos) return 18;
    frame.entities.pop_back();

    frame.entities.push_back({rec::GeometryEntityKind::Hazard, 42, {230, 530, 240, 550}});
    if (frame.valid()) return 11; // duplicate type/id in one frame
    frame.entities.back().id = 43;
    frame.entities.back().bounds = {10, 10, 10, 20};
    if (frame.valid()) return 12; // zero-width rectangle
    rec::FrameGeometry noPlayer;
    noPlayer.status = rec::GeometryStatus::Valid;
    noPlayer.entities.push_back({rec::GeometryEntityKind::Hazard, 7, {200, 530, 220, 550}});
    if (noPlayer.valid()) return 14; // a supported frame must contain the player
    noPlayer.status = rec::GeometryStatus::Unsupported;
    if (!noPlayer.valid()) return 15; // an unsupported frame may omit the player
    if (rec::CaptureTransform{0, 1080, 1.0, 2.0, {0,0}}.valid()) return 13;

    std::cout << "recorder geometry: all checks passed\n";
    return 0;
}
