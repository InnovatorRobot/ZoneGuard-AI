#include "engine/engine.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

#include "vision/source_address.h"

namespace ZoneGuardAI
{
namespace Engine
{
namespace
{
constexpr int kProtocolVersion{8};
constexpr std::size_t kMaxZones{100};

std::string const kStopped{"stopped"};
std::string const kConnecting{"connecting"};
std::string const kRunning{"running"};

/** Text without spaces around it. */
std::string trimmed(std::string const& text)
{
    char const* const spaces{" \t\r\n\f\v"};
    std::size_t const first{text.find_first_not_of(spaces)};
    return first == std::string::npos
               ? ""
               : text.substr(first, text.find_last_not_of(spaces) - first + 1);
}

/** Four digits are enough for a position in a picture, and make shorter messages. */
double shortened(float value)
{
    return std::round(static_cast<double>(value) * 10000.0) / 10000.0;
}

double limited(Json const& object, char const* key, double current, double low, double high)
{
    return std::clamp(numberIn(object, key, current), low, high);
}

char const* kindOf(Core::AlertType type)
{
    switch (type)
    {
        case Core::AlertType::Fall:
            return "fall";
        case Core::AlertType::PersonOnGround:
            return "ground";
        case Core::AlertType::Entry:
            return "entry";
        case Core::AlertType::LongStay:
            return "stay";
        case Core::AlertType::Absence:
            break;
    }
    return "absence";
}

char const* describe(Core::PolygonProblem problem)
{
    switch (problem)
    {
        case Core::PolygonProblem::TooFewPoints:
            return "A zone needs at least three points";
        case Core::PolygonProblem::LinesCross:
            return "The lines of a zone cannot cross";
        case Core::PolygonProblem::TooSmall:
            return "This zone is too small";
        case Core::PolygonProblem::None:
            break;
    }
    return "";
}
}  // namespace

Engine::Engine(MessageWriter::Sink sink,
               std::string const& modelsDir,
               std::string const& settingsPath) :
    writer_{std::move(sink)},
    source_{[this](EventLoop::Task task) { loop_.post(std::move(task)); }},
    store_{settingsPath}
{
    models_ready_ = pipeline_.loadModels(modelsDir);

    pipeline_.setResultCallback([this](cv::Mat const& frame,
                                       std::vector<Core::Person> const& people,
                                       std::vector<std::int32_t> const& alarmZoneIds) {
        last_result_ms_.store(Core::NotificationClient::steadyNowMs());
        if (!showing_frames_.load())
        {
            return;  // processed after the source was stopped
        }
        Json list = Json::array();
        for (Core::Person const& person : people)
        {
            Json joints = Json::array();
            for (Core::PoseKeypoint const& joint : person.joints)
            {
                joints.push_back(Json::array({shortened(joint.x), shortened(joint.y), shortened(joint.score)}));
            }
            list.push_back({{"id", person.trackId},
                            {"x", person.box.x},
                            {"y", person.box.y},
                            {"w", person.box.width},
                            {"h", person.box.height},
                            {"alarm", person.alarm},
                            {"joints", joints}});
        }
        writer_.sendFrame(frame,
                          {{"width", frame.cols},
                           {"height", frame.rows},
                           {"people", list},
                           {"alarmZones", alarmZoneIds}});
    });
    pipeline_.setAlertCallback([this](Core::Alert const& alert) { onAlert(alert); });
    pipeline_.setHealthCallback([this](std::string const& problem) {
        loop_.post([this, problem] {
            model_problem_ = problem;
            sendProblems();
        });
    });
    pipeline_.setLowFrameRateCallback([this](double fps) {
        loop_.post([this, fps] {
            slow_fps_ = (phase_ == kRunning) ? fps : 0.0;
            sendProblems();
        });
    });

    Vision::FrameSource::Events events{};
    // The first two on the capture thread, so frames go straight to the detection.
    events.frameReady = [this](cv::Mat const& frame, std::int64_t timestampMs) {
        pipeline_.submit(frame, timestampMs);
    };
    // Every frame of a file is processed; a camera skips frames to stay live.
    events.opened  = [this](bool isFile) { pipeline_.setDropOldFrames(!isFile); };
    events.started = [this] {
        last_result_ms_.store(Core::NotificationClient::steadyNowMs());
        setPhase(kRunning);
    };
    events.sourceEnded    = [this] { setPhase(kStopped, {}, /*ended=*/true); };
    events.errorOccurred  = [this](std::string const& message) { setPhase(kStopped, message); };
    events.connectionLost = [this] {
        camera_lost_ = true;
        sendProblems();
    };
    events.offline     = [this] { writer_.send({{"type", "alert"}, {"kind", "offline"}}); };
    events.reconnected = [this](std::int64_t outageMs) { onReconnected(outageMs); };
    source_.setEvents(std::move(events));

    loop_.startTimer(std::chrono::seconds{1}, /*repeat=*/true, [this] { checkProgress(); });

    settings_ = store_.load(settings_problem_);
    if (auto const saved = settings_.zones.find(settings_.lastSourceKey);
        saved != settings_.zones.end())
    {
        zones_ = saved->second;
    }
    applySettings();
    pipeline_.setZones(zones_);
    pipeline_.start();

    Json problems = Json::array();
    for (auto const& [path, reason] : pipeline_.modelProblems())
    {
        problems.push_back({{"path", path}, {"reason", reason}});
    }
    writer_.send({{"type", "ready"}, {"protocol", kProtocolVersion}, {"modelProblems", problems}});
    sendSettings();
    sendProblems();
    sendState();
}

Engine::~Engine()
{
    if (save_timer_ != 0)
    {
        saveNow();
    }
    source_.stop();
    pipeline_.stop();
}

void Engine::post(std::string command)
{
    loop_.post([this, text = std::move(command)] { handle(text); });
}

void Engine::handle(std::string const& command)
{
    Json const message = parseJson(command);
    std::string const type{textIn(message, "type")};
    if (type == "start")
    {
        startSource(trimmed(textIn(message, "source")));
    }
    else if (type == "stop")
    {
        stopSource();
    }
    else if (type == "setZones")
    {
        setZones(part(message, "zones"));
    }
    else if (type == "setSettings")
    {
        setSettings(part(message, "settings"));
    }
    else
    {
        // The command may hold a camera password, so it is not repeated here.
        writer_.send({{"type", "error"}, {"message", "Unknown command"}});
    }
}

void Engine::startSource(std::string source)
{
    if (phase_ != kStopped)
    {
        stopSource();
    }
    if (!models_ready_)
    {
        sendState("Fall detection is unavailable: models are missing or do not fit");
        return;
    }
    if (source.empty())
    {
        sendState("Choose a camera or video first");
        return;
    }
    if (Vision::hasHiddenSecrets(source))
    {
        // Apps only know the address without its password; use the real one.
        if (source != Vision::hideSecrets(current_source_))
        {
            sendState("Type the full camera address again. Passwords are not saved.");
            return;
        }
        source = current_source_;
    }

    current_source_ = source;
    settings_problem_.clear();  // the user has seen it by now
    settings_.lastSource    = Vision::hideSecrets(source);
    settings_.lastSourceKey = Vision::sourceKey(source);
    auto const saved{settings_.zones.find(settings_.lastSourceKey)};
    zones_ = (saved != settings_.zones.end()) ? saved->second : std::vector<Core::Zone>{};
    pipeline_.setZones(zones_);
    saveSoon();

    // People tracked in the previous video must not carry over.
    pipeline_.reset();
    setPhase(kConnecting);
    source_.start(source);
}

void Engine::stopSource()
{
    source_.stop();
    setPhase(kStopped);
}

void Engine::setPhase(std::string const& phase, std::string const& error, bool ended)
{
    phase_ = phase;
    showing_frames_.store(phase == kRunning);
    if (phase != kRunning)
    {
        writer_.dropFrame();
        camera_lost_ = false;
        stalled_     = false;
        slow_fps_    = 0.0;
        sendProblems();
    }
    sendState(error, ended);
}

void Engine::setZones(Json const& list)
{
    std::vector<Core::Zone> zones{};
    std::set<std::int32_t> ids{};
    std::string problem{};
    if (!list.is_array() || list.size() > kMaxZones)
    {
        sendZones("The zones cannot be used");
        return;
    }
    for (Json const& item : list)
    {
        std::optional<Core::Zone> zone{zoneFromJson(item)};
        if (!zone || !ids.insert(zone->id).second)
        {
            problem = "The zones cannot be used";
            break;
        }
        Core::PolygonProblem const shape{Core::findProblem(zone->polygon)};
        if (shape != Core::PolygonProblem::None)
        {
            problem = describe(shape);
            break;
        }
        zones.push_back(std::move(*zone));
    }

    // All or nothing: a zone that is dropped silently would not be monitored.
    if (problem.empty())
    {
        zones_ = std::move(zones);
        pipeline_.setZones(zones_);
        settings_.zones[settings_.lastSourceKey] = zones_;
        saveSoon();
    }
    sendZones(problem);
}

void Engine::setSettings(Json const& changes)
{
    settings_.cooldownSeconds = static_cast<int>(
        std::lround(limited(changes, "cooldownSeconds", settings_.cooldownSeconds, 0.0, 600.0)));
    settings_.soundEnabled   = boolIn(changes, "sound", settings_.soundEnabled);
    settings_.desktopEnabled = boolIn(changes, "desktop", settings_.desktopEnabled);

    Core::FallSettings& fall{settings_.fall};
    fall.confirmMs    = limited(changes, "confirmMs", fall.confirmMs, 0.0, 5000.0);
    fall.lyingAlertMs = limited(changes, "lyingAlertMs", fall.lyingAlertMs, 1000.0, 3600000.0);

    applySettings();
    saveSoon();
    sendSettings();
}

void Engine::applySettings()
{
    pipeline_.setAlertCooldownMs(static_cast<std::int64_t>(settings_.cooldownSeconds) * 1000);
    pipeline_.setFallSettings(settings_.fall);
}

void Engine::saveSoon()
{
    // Many changes shortly after each other are saved once.
    loop_.stopTimer(save_timer_);
    save_timer_ =
        loop_.startTimer(std::chrono::milliseconds{500}, /*repeat=*/false, [this] { saveNow(); });
}

void Engine::saveNow()
{
    loop_.stopTimer(std::exchange(save_timer_, 0));
    std::string const problem{store_.save(settings_)};
    if (problem != save_problem_)
    {
        save_problem_ = problem;
        sendProblems();
    }
}

void Engine::onAlert(Core::Alert const& alert)
{
    // On the worker thread, so an alert never waits for anything else.
    Json message = {{"type", "alert"},
                    {"kind", kindOf(alert.type)},
                    {"zoneId", alert.zoneId},
                    {"zone", alert.zoneName}};
    if (alert.type != Core::AlertType::Absence)
    {
        message["person"] = alert.trackId;
    }
    writer_.send(message);
}

void Engine::onReconnected(std::int64_t outageMs)
{
    // After a short gap the same people are still there, so keep their history:
    // the gap may have been in the middle of a fall.
    constexpr std::int64_t kKeepTracksMs{5000};
    if (outageMs > kKeepTracksMs)
    {
        pipeline_.resetAfterOutage(outageMs);
    }
    camera_lost_ = false;
    last_result_ms_.store(Core::NotificationClient::steadyNowMs());
    sendProblems();
}

void Engine::checkProgress()
{
    // Tells the app that this program still works.
    writer_.send(Json::object({{"type", "alive"}}));

    bool const stalled{phase_ == kRunning && !camera_lost_ &&
                       Core::NotificationClient::steadyNowMs() - last_result_ms_.load() >
                           stall_timeout_ms_};
    if (stalled != stalled_)
    {
        stalled_ = stalled;
        sendProblems();
    }
}

void Engine::sendState(std::string const& error, bool ended)
{
    writer_.send({{"type", "state"},
                  {"phase", phase_},
                  {"source", settings_.lastSource},
                  {"sourceKey", settings_.lastSourceKey},
                  {"zones", zonesJson()},
                  {"error", error},
                  {"ended", ended}});
}

void Engine::sendZones(std::string const& problem)
{
    writer_.send({{"type", "zones"}, {"zones", zonesJson()}, {"problem", problem}});
}

void Engine::sendSettings()
{
    writer_.send({{"type", "settings"}, {"settings", settingsJson()}});
}

void Engine::sendProblems()
{
    writer_.send({{"type", "problems"},
                  {"model", model_problem_},
                  {"cameraLost", camera_lost_},
                  {"stalled", stalled_},
                  {"slowFps", slow_fps_},
                  {"settings", settings_problem_},
                  {"save", save_problem_}});
}

Json Engine::zonesJson() const
{
    Json list = Json::array();
    for (Core::Zone const& zone : zones_)
    {
        list.push_back(zoneToJson(zone));
    }
    return list;
}

Json Engine::settingsJson() const
{
    return {{"cooldownSeconds", settings_.cooldownSeconds},
            {"sound", settings_.soundEnabled},
            {"desktop", settings_.desktopEnabled},
            {"confirmMs", settings_.fall.confirmMs},
            {"lyingAlertMs", settings_.fall.lyingAlertMs}};
}

}  // namespace Engine
}  // namespace ZoneGuardAI
