// GeoDan Level Recorder - live capture bridge implementation.
// Per frame: pace with FrameTimeline, render the portrait target, copy one RGBA
// frame into a pooled buffer, and hand it to the bounded queue without waiting.
#include "recorder_live.hpp"

#include <Geode/Geode.hpp>

#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>

using namespace geode::prelude;

#include "core/level_objects.hpp"
#include "core/recorder_drops.hpp"
#include "core/recorder_geometry.hpp"
#include "core/recorder_input_log.hpp"
#include "core/recorder_state_log.hpp"
#include "core/recorder_unsupported_log.hpp"
#include "core/recorder_model.hpp"
#include "core/trajectory_log.hpp"
#include "core/recorder_session.hpp"
#include "core/recorder_worker.hpp"
#include "eclipse_trajectory.hpp"
#include "ffmpeg_api_sink.hpp"
#include "portrait_capture_target.hpp"
#include "recorder_geometry.hpp"
namespace rec = geodan::core::recorder;
namespace lvl = geodan::core::level;
namespace tlog = geodan::core::trajlog;
namespace capture = geodan::tools::capture;

namespace geodan::tools::recorder_live {

namespace {

// Gameplay mode of a player from its mode flags.
rec::PlayerMode playerMode(PlayerObject* player) {
    rec::PlayerFlags flags;
    flags.ship = player->m_isShip;
    flags.ufo = player->m_isBird;
    flags.ball = player->m_isBall;
    flags.wave = player->m_isDart;
    flags.robot = player->m_isRobot;
    flags.spider = player->m_isSpider;
    flags.swing = player->m_isSwing;
    return rec::modeFromFlags(flags);
}

// trajectory.csv: how far ahead each frame's prediction runs and how thinly it is written, and
// the most rows one session keeps (the oldest rows stay; later ones are counted and dropped).
constexpr std::size_t kTrajectoryHorizon = 120;     // steps simulated per path
constexpr std::uint32_t kTrajectoryStride = 4;      // one row every 4 steps, plus the last
constexpr std::size_t kMaxTrajectoryRows = 600000;

// One buffer being rendered, one being read back, on top of the queue slots.
constexpr std::size_t kBufferSlack = 2;

std::uint64_t steadyNowNs() {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());
}

} // namespace

struct LiveRecorder::Session {
    // Member order matters: the pool must outlive the queue (queued leases
    // return their slot to it), and the queue must outlive the worker.
    Session(std::size_t bufferCount, std::size_t bytesPerBuffer, std::size_t queueCapacity)
        : pool(bufferCount, bytesPerBuffer), queue(queueCapacity), worker(queue) {}

    rec::FrameTimeline timeline{rec::kDefaultFramesPerSecond};
    rec::PixelBufferPool pool;
    rec::BoundedFrameQueue<rec::QueuedFrame> queue;
    rec::RecorderWorker worker;
    capture::PortraitCaptureTarget target;
    std::uint64_t startSteadyNs = 0;
    std::uint64_t noBufferDrops = 0;
    std::uint64_t queued = 0;     // frames handed to the writer queue
    std::uint64_t queueFull = 0;  // frames the full queue refused
    std::string lastDrop = "none";
    std::filesystem::path directory;
    rec::InputLog inputs;         // button presses and releases, game thread only
    rec::UnsupportedCounts unsupportedCounts; // reasons frames were unsupported, game thread only
    std::vector<rec::StateSample> states; // player state per captured frame, game thread only
    std::vector<rec::TouchEvent> touches; // orb, pad and portal touches, game thread only
    std::uint64_t touchesDropped = 0;     // touches refused because the log is full
    bool dualSeen = false;                // dual mode was on in at least one captured frame
    rec::ContactFilter contacts;          // one touch per contact, game thread only
    bool trajectoryLog = false;           // "trajectory-log" setting, read once at start
    std::vector<tlog::Row> trajectoryRows; // held and released paths per frame, game thread only
    std::uint64_t trajectoryFrames = 0;   // frames with a prediction
    std::uint64_t trajectorySkipped = 0;  // frames the simulation could not run for
    std::uint64_t trajectoryRowsDropped = 0; // rows refused because the log is full
};

namespace {
LiveRecorder* g_activeRecorder = nullptr;
} // namespace

LiveRecorder* activeRecorder() { return g_activeRecorder; }

LiveRecorder::LiveRecorder() = default;

LiveRecorder::~LiveRecorder() {
    if (m_session) stop("layer_destroyed");
}

void LiveRecorder::update(PlayLayer* layer, bool enabled, const Scene* scene) {
    if (!enabled) {
        stop("setting_off");
        return;
    }
    if (!layer) return;
    if (m_gate.mayStart(m_session != nullptr, layer->m_player1 != nullptr)) {
        if (start(layer))
            Notification::create("GeoDan: recording started", NotificationIcon::Success)->show();
        else
            Notification::create("GeoDan: recording could not start", NotificationIcon::Error)->show();
    }
    if (!m_session) return;
    if (!scene) {
        m_session->lastDrop = "no_scene";
        return;
    }
    captureFrame(layer, *scene);
}

bool LiveRecorder::start(PlayLayer* layer) {
    const auto width = rec::kDefaultWidth;
    const auto height = rec::kDefaultHeight;
    const auto bytesPerFrame = static_cast<std::size_t>(width) * height * rec::kBytesPerPixel;

    auto session = std::make_unique<Session>(
        rec::kDefaultQueueCapacity + kBufferSlack, bytesPerFrame, rec::kDefaultQueueCapacity);

    if (!session->target.initialize(static_cast<int>(width), static_cast<int>(height))) {
        log::error("GeoDan recorder: could not create an exact {}x{} render target", width, height);
        m_gate.startFailed();
        return false;
    }

    const auto unixStart = rec::SessionWriter::nowUnixNs();
    session->directory = Mod::get()->getSaveDir() / "recordings"
        / ("session_" + std::to_string(unixStart));

    rec::SessionConfig config;
    config.width = width;
    config.height = height;
    config.targetFramesPerSecond = rec::kDefaultFramesPerSecond;
    config.storage = rec::FrameStorage::Mp4;  // one video.mp4, not a PNG per frame
    if (layer && layer->m_level) config.levelName = std::string(layer->m_level->m_levelName.c_str());
    if (layer) config.dualMode = layer->m_gameState.m_isDualMode;
    // In-process encoder from the FFmpeg API mod; no ffmpeg.exe on the PATH is needed.
    session->worker.setVideoSink(std::make_unique<encoder::FfmpegApiSink>());

    if (!session->worker.start(session->directory, config, unixStart)) {
        log::error("GeoDan recorder: session did not start at {}: {}",
                   session->directory.string(), session->worker.error());
        m_gate.startFailed();
        return false; // session destructor joins the worker thread
    }

    // The level's static geometry, written once. The trajectory simulator needs the solids that
    // hitboxes.csv leaves out. A failure here does not stop the recording; the session just has
    // no level_objects.csv, and the log says why.
    if (layer) {
        const auto objects = capture::snapshotLevelObjects(layer);
        std::string error;
        if (const auto csv = lvl::levelObjectsCsv(objects, error)) {
            std::ofstream out(session->directory / "level_objects.csv", std::ios::binary | std::ios::trunc);
            out << *csv;
            out.close();
            if (out.fail()) {
                log::error("GeoDan recorder: could not write level_objects.csv in {}", session->directory.string());
            } else {
                const auto summary = lvl::summarize(objects);
                log::info("GeoDan recorder: level_objects.csv has {} objects ({} solid, {} hazard, {} unsupported)",
                          summary.total, summary.solids, summary.hazards, summary.unsupported);
            }
        } else {
            log::error("GeoDan recorder: level_objects.csv not written: {}", error);
        }
    }

    session->trajectoryLog = Mod::get()->getSettingValue<bool>("trajectory-log");
    session->startSteadyNs = steadyNowNs();
    log::info("GeoDan recorder: recording to {} (trajectory log {})", session->directory.string(),
              session->trajectoryLog ? "on" : "off");
    m_session = std::move(session);
    g_activeRecorder = this;
    return true;
}

void LiveRecorder::recordInput(bool down, int button, bool player1) {
    if (!m_session) return;
    auto& s = *m_session;
    rec::InputEvent event;
    event.timeNs = steadyNowNs() - s.startSteadyNs;
    event.down = down;
    event.button = button;
    event.player1 = player1;
    // A full log drops the event and counts it; capture carries on.
    s.inputs.push(event);
}

void LiveRecorder::recordTouch(const void* object, int objectType, bool player1) {
    if (!m_session) return;
    auto& s = *m_session;
    rec::TouchKind kind = rec::TouchKind::Orb;
    if (!rec::touchKindFor(objectType, kind)) return;
    const std::uint64_t now = steadyNowNs() - s.startSteadyNs;
    if (!s.contacts.newContact(object, now)) return; // same contact as a recent call
    // Capped so a long session cannot grow the log without limit.
    constexpr std::size_t kMaxTouches = 20000;
    if (s.touches.size() >= kMaxTouches) {
        ++s.touchesDropped;
        return;
    }
    rec::TouchEvent event;
    event.timeNs = now;
    event.kind = kind;
    event.objectType = objectType;
    event.player1 = player1;
    s.touches.push_back(event);
}

void LiveRecorder::captureFrame(PlayLayer* layer, const Scene& scene) {
    auto& s = *m_session;

    // The timeline paces capture to the 60 Hz cadence. A frame that is not due
    // yet returns nullopt and costs nothing.
    const auto stamp = s.timeline.capture(steadyNowNs() - s.startSteadyNs);
    if (!stamp) return;

    // The sequence number is already consumed. A dropped frame leaves a gap in
    // frames.csv, which the image parser accepts.
    auto leaseOpt = s.pool.tryAcquire();
    if (!leaseOpt) {
        ++s.noBufferDrops;
        s.lastDrop = "no_buffer";
        return;
    }
    rec::PixelBufferPool::Lease lease = std::move(*leaseOpt);

    if (scene.root == nullptr || scene.worldToPointScale <= 0.f) {
        s.lastDrop = "no_scene";
        return;
    }
    // The same hitbox-only subtree, zoom and focus as the on-screen preview.
    // Synchronous GPU readback straight from the render target: exactly
    // 360x1080 RGBA, rows top-down.
    scene.root->setVisible(true);
    const bool rendered = s.target.renderAndRead(scene.root, scene.focus,
                                                 scene.worldToPointScale,
                                                 lease.data(), lease.size());
    scene.root->setVisible(false);
    if (!rendered) {
        s.lastDrop = "render_fail";
        return;
    }

    rec::CaptureTransform transform;
    transform.width = rec::kDefaultWidth;
    transform.height = rec::kDefaultHeight;
    transform.contentScale = CC_CONTENT_SCALE_FACTOR();
    transform.worldToPointScale = scene.worldToPointScale;
    transform.focusWorld.x = static_cast<double>(scene.focus.x);
    transform.focusWorld.y = static_cast<double>(scene.focus.y);

    const bool playerDead = !layer->m_player1 || layer->m_player1->m_isDead;
    const auto phase = playerDead ? rec::CapturePhase::Unknown
                                  : rec::CapturePhase::ActiveGameplay;
    auto geometry = capture::snapshotGeometry(layer, stamp->sequence, phase, transform);
    rec::addFrameNotes(s.unsupportedCounts, geometry.unsupportedNotes);

    if (layer->m_gameState.m_isDualMode) s.dualSeen = true;
    if (PlayerObject* player = layer->m_player1) {
        rec::StateSample sample;
        sample.sequence = stamp->sequence;
        sample.mode = playerMode(player);
        sample.upsideDown = player->m_isUpsideDown;
        sample.gravity = player->m_gravity;
        sample.worldX = static_cast<double>(player->m_position.x);
        sample.worldY = static_cast<double>(player->m_position.y);
        if (layer->m_gameState.m_isDualMode && layer->m_player2) {
            sample.hasPlayer2 = true;
            sample.mode2 = playerMode(layer->m_player2);
            sample.worldX2 = static_cast<double>(layer->m_player2->m_position.x);
            sample.worldY2 = static_cast<double>(layer->m_player2->m_position.y);
        }
        s.states.push_back(sample);
    }

    // The game's own prediction from this frame: jump held and jump released, stepped on hidden
    // copies of the player (eclipse_trajectory.cpp). Same sequence number as states.csv. Nothing
    // is drawn, so it is not in the video, and the real player is not touched.
    if (s.trajectoryLog) {
        std::vector<tlog::Path> paths;
        if (trajectory::recordPaths(layer, kTrajectoryHorizon, paths)) {
            ++s.trajectoryFrames;
            for (const auto& path : paths) {
                for (const auto& row : tlog::sampleRows(stamp->sequence, path, kTrajectoryStride)) {
                    if (s.trajectoryRows.size() >= kMaxTrajectoryRows) {
                        ++s.trajectoryRowsDropped;
                        continue;
                    }
                    s.trajectoryRows.push_back(row);
                }
            }
        } else {
            ++s.trajectorySkipped;
        }
    }

    rec::QueuedFrame frame{*stamp, std::move(lease), std::move(geometry)};
    // Never waits; a full queue counts a drop.
    if (s.queue.tryPush(std::move(frame))) {
        ++s.queued;
    } else {
        ++s.queueFull;
        s.lastDrop = "queue_full";
    }
}

std::string LiveRecorder::status() const {
    if (!m_session) {
        if (m_gate.failed()) return "REC failed to start";
        return m_gate.finished() ? "REC level complete" : "REC waiting";
    }
    const auto& s = *m_session;
    return "REC queued " + std::to_string(s.queued) + " nobuf " + std::to_string(s.noBufferDrops)
        + " qfull " + std::to_string(s.queueFull) + " in " + std::to_string(s.inputs.events().size())
        + " last " + s.lastDrop;
}

void LiveRecorder::onLevelComplete() {
    stop("level_complete");
    m_gate.levelCompleted();
}

void LiveRecorder::onLevelRestart() {
    stop("level_restart");
    m_gate.levelRestarted();
}

void LiveRecorder::stop(const std::string& reason) {
    m_gate.sessionStopped(); // a failed start may be retried
    if (g_activeRecorder == this) g_activeRecorder = nullptr;
    if (!m_session) return;
    auto& s = *m_session;

    const bool ok = s.worker.stop(s.timeline.missedIntervals(), reason, s.dualSeen);

    // The input log is small text, so it is written here on the game thread
    // after the video worker has finished. Written even when the session was
    // incomplete, so the attempt's inputs are kept.
    {
        std::ofstream out(s.directory / "inputs.csv", std::ios::binary | std::ios::trunc);
        out << rec::inputCsv(s.inputs.events());
        out.close();
        if (out.fail()) log::error("GeoDan recorder: could not write inputs.csv in {}", s.directory.string());
        std::ofstream reasons(s.directory / "unsupported_reasons.csv", std::ios::binary | std::ios::trunc);
        reasons << rec::unsupportedCsv(s.unsupportedCounts);
        reasons.close();
        if (s.inputs.dropped() > 0)
            log::warn("GeoDan recorder: {} input events dropped (log full)", s.inputs.dropped());
    }
    // Player state and touches, written with the same care as inputs.csv.
    {
        std::ofstream states(s.directory / "states.csv", std::ios::binary | std::ios::trunc);
        states << rec::stateCsv(s.states);
        states.close();
        if (states.fail()) log::error("GeoDan recorder: could not write states.csv in {}", s.directory.string());
        std::ofstream touches(s.directory / "touches.csv", std::ios::binary | std::ios::trunc);
        touches << rec::touchCsv(s.touches);
        touches.close();
        if (touches.fail()) log::error("GeoDan recorder: could not write touches.csv in {}", s.directory.string());
        if (s.touchesDropped > 0)
            log::warn("GeoDan recorder: {} touches dropped (log full)", s.touchesDropped);
        // Loss counts go into the session folder so the analyzer can see them.
        rec::DropCounts drops;
        drops.inputsDropped = s.inputs.dropped();
        drops.touchesDropped = s.touchesDropped;
        drops.noBufferDrops = s.noBufferDrops;
        std::ofstream dropFile(s.directory / "capture_drops.csv", std::ios::binary | std::ios::trunc);
        dropFile << rec::dropsCsv(drops);
        dropFile.close();
        if (dropFile.fail()) log::error("GeoDan recorder: could not write capture_drops.csv in {}", s.directory.string());
    }
    // trajectory.csv exists only for sessions recorded with the setting on. A file that fails the
    // writer's own checks is not written at all, and the log says why.
    if (s.trajectoryLog) {
        std::string error;
        if (const auto csv = tlog::trajectoryCsv(s.trajectoryRows, error)) {
            std::ofstream out(s.directory / "trajectory.csv", std::ios::binary | std::ios::trunc);
            out << *csv;
            out.close();
            if (out.fail()) log::error("GeoDan recorder: could not write trajectory.csv in {}", s.directory.string());
            else
                log::info("GeoDan recorder: trajectory.csv has {} rows for {} frames ({} frames skipped)",
                          s.trajectoryRows.size(), s.trajectoryFrames, s.trajectorySkipped);
        } else {
            log::error("GeoDan recorder: trajectory.csv not written: {}", error);
        }
        if (s.trajectoryRowsDropped > 0)
            log::warn("GeoDan recorder: {} trajectory rows dropped (log full)", s.trajectoryRowsDropped);
    }
    if (ok) {
        log::info("GeoDan recorder: saved {} frames to {} ({}; no-buffer drops {}, queue drops {})",
                  s.worker.framesWritten(), s.directory.string(), reason,
                  s.noBufferDrops, s.queue.dropped());
    } else {
        log::error("GeoDan recorder: session ended incomplete ({}): {}",
                   reason, s.worker.error());
    }
    m_session.reset();
}

} // namespace geodan::tools::recorder_live
