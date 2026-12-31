#ifndef ZoneGuardAI_ENGINE_ENGINE_H_
#define ZoneGuardAI_ENGINE_ENGINE_H_

#include <atomic>
#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

#include "core/notification.h"
#include "core/pipeline.h"
#include "engine/event_loop.h"
#include "engine/json.h"
#include "engine/message_writer.h"
#include "engine/settings_store.h"
#include "vision/frame_source.h"

namespace ZoneGuardAI
{
namespace Engine
{
/**
 * The app without a window. It owns the camera, the detection, the zones and the
 * saved settings, takes commands and reports what happens as JSON messages.
 * `docs/engine-protocol.md` lists them.
 *
 * Addresses in messages never contain the password of a camera.
 */
class Engine
{
 public:
    /** An empty path selects the settings file of the first camera. */
    Engine(MessageWriter::Sink sink,
           std::string const& modelsDir,
           std::string const& settingsPath = {});
    ~Engine();

    Engine(Engine const&)            = delete;
    Engine& operator=(Engine const&) = delete;

    /** Works until `quit`. Everything happens on the thread that calls this. */
    void run() { loop_.run(); }
    void quit() { loop_.quit(); }

    /** Handle a command, a JSON object, on the thread of `run`. Any thread may call this. */
    void post(std::string command);

    /** The same at once, on the thread of `run`. Bad commands are answered with an error. */
    void handle(std::string const& command);

    // For tests.
    void runFor(std::chrono::milliseconds time) { loop_.runFor(time); }
    Vision::FrameSource& source() { return source_; }

    /** Without a processed picture for this long, nobody is being monitored. */
    void setStallTimeoutMs(std::int64_t milliseconds) { stall_timeout_ms_ = milliseconds; }

 private:
    void startSource(std::string source);
    void stopSource();
    void setZones(Json const& list);
    void setSettings(Json const& changes);

    void onAlert(Core::Alert const& alert);
    void onReconnected(std::int64_t outageMs);
    void checkProgress();

    void setPhase(std::string const& phase, std::string const& error = {}, bool ended = false);
    void sendState(std::string const& error = {}, bool ended = false);
    void sendZones(std::string const& problem = {});
    void sendSettings();
    void sendProblems();
    void applySettings();
    void saveSoon();
    void saveNow();

    Json zonesJson() const;
    Json settingsJson() const;

    // Declared first, so destroyed last: other threads use both until they stop.
    EventLoop loop_{};
    MessageWriter writer_;
    Core::Pipeline pipeline_{};
    Vision::FrameSource source_;

    SettingsStore store_;
    AppSettings settings_{};
    std::vector<Core::Zone> zones_{};
    std::int64_t save_timer_{0};  // 0 when nothing waits to be saved

    bool models_ready_{false};
    std::string phase_{"stopped"};
    std::string current_source_{};  // with its password; never leaves this object

    // Reasons why falls may be missed.
    std::string model_problem_{};
    std::string settings_problem_{};
    std::string save_problem_{};
    double slow_fps_{0.0};
    bool camera_lost_{false};
    bool stalled_{false};

    std::atomic<bool> showing_frames_{false};
    std::atomic<std::int64_t> last_result_ms_{0};
    std::int64_t stall_timeout_ms_{10000};
};

}  // namespace Engine
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_ENGINE_ENGINE_H_
