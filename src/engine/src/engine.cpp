#include "engine/engine.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

#include <QJsonDocument>
#include <QMetaObject>
#include <QTimer>

#include "vision/source_address.h"

namespace ZoneGuardAI
{
namespace Engine
{
namespace
{
constexpr int kProtocolVersion{5};
constexpr std::size_t kMaxZones{100};

QString const kStopped{QStringLiteral("stopped")};
QString const kConnecting{QStringLiteral("connecting")};
QString const kRunning{QStringLiteral("running")};

QJsonObject typed(char const* type)
{
    return {{QStringLiteral("type"), QLatin1String(type)}};
}

double numberIn(QJsonObject const& object, char const* key, double current, double low, double high)
{
    double const value{object.value(QLatin1String(key)).toDouble(current)};
    return std::isfinite(value) ? std::clamp(value, low, high) : current;
}

QString kindOf(Core::AlertType type)
{
    switch (type)
    {
        case Core::AlertType::Fall:
            return QStringLiteral("fall");
        case Core::AlertType::PersonOnGround:
            return QStringLiteral("ground");
        case Core::AlertType::Entry:
            return QStringLiteral("entry");
        case Core::AlertType::LongStay:
            return QStringLiteral("stay");
        case Core::AlertType::Absence:
            break;
    }
    return QStringLiteral("absence");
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
               QString const& modelsDir,
               QString const& settingsPath,
               QObject* parent) :
    QObject(parent),
    writer_{std::move(sink)},
    source_{new Vision::FrameSource(this)},
    store_{settingsPath},
    save_timer_{new QTimer(this)}
{
    models_ready_ = pipeline_.loadModels(modelsDir.toStdString());

    pipeline_.setResultCallback([this](cv::Mat const& frame,
                                       std::vector<Core::Person> const& people,
                                       std::vector<std::int32_t> const& alarmZoneIds) {
        last_result_ms_.store(Core::NotificationClient::steadyNowMs());
        if (!showing_frames_.load())
        {
            return;  // processed after the source was stopped
        }
        QJsonArray list{};
        for (Core::Person const& person : people)
        {
            list.append(QJsonObject{{QStringLiteral("id"), person.trackId},
                                    {QStringLiteral("x"), static_cast<double>(person.box.x)},
                                    {QStringLiteral("y"), static_cast<double>(person.box.y)},
                                    {QStringLiteral("w"), static_cast<double>(person.box.width)},
                                    {QStringLiteral("h"), static_cast<double>(person.box.height)},
                                    {QStringLiteral("alarm"), person.alarm}});
        }
        QJsonArray zoneIds{};
        for (std::int32_t const id : alarmZoneIds)
        {
            zoneIds.append(id);
        }
        writer_.sendFrame(frame,
                          {{QStringLiteral("width"), frame.cols},
                           {QStringLiteral("height"), frame.rows},
                           {QStringLiteral("people"), list},
                           {QStringLiteral("alarmZones"), zoneIds}});
    });
    pipeline_.setAlertCallback([this](Core::Alert const& alert) { onAlert(alert); });
    pipeline_.setHealthCallback([this](std::string const& problem) {
        QMetaObject::invokeMethod(
            this,
            [this, text = QString::fromStdString(problem)] {
                model_problem_ = text;
                sendProblems();
            },
            Qt::QueuedConnection);
    });
    pipeline_.setLowFrameRateCallback([this](double fps) {
        QMetaObject::invokeMethod(
            this,
            [this, fps] {
                slow_fps_ = (phase_ == kRunning) ? fps : 0.0;
                sendProblems();
            },
            Qt::QueuedConnection);
    });

    // Both on the capture thread, so frames go straight to the detection.
    connect(
        source_,
        &Vision::FrameSource::frameReady,
        this,
        [this](cv::Mat const& frame, qint64 timestampMs) { pipeline_.submit(frame, timestampMs); },
        Qt::DirectConnection);
    // Every frame of a file is processed; a camera skips frames to stay live.
    connect(
        source_,
        &Vision::FrameSource::opened,
        this,
        [this](bool isFile) { pipeline_.setDropOldFrames(!isFile); },
        Qt::DirectConnection);

    connect(source_, &Vision::FrameSource::started, this, [this] {
        last_result_ms_.store(Core::NotificationClient::steadyNowMs());
        setPhase(kRunning);
    });
    connect(source_, &Vision::FrameSource::sourceEnded, this, [this] {
        setPhase(kStopped, {}, /*ended=*/true);
    });
    connect(source_, &Vision::FrameSource::errorOccurred, this, [this](QString const& message) {
        setPhase(kStopped, message);
    });
    connect(source_, &Vision::FrameSource::connectionLost, this, [this] {
        camera_lost_ = true;
        sendProblems();
    });
    connect(source_, &Vision::FrameSource::offline, this, [this] {
        QJsonObject message{typed("alert")};
        message.insert(QStringLiteral("kind"), QStringLiteral("offline"));
        writer_.send(message);
    });
    connect(source_, &Vision::FrameSource::reconnected, this, &Engine::onReconnected);

    save_timer_->setSingleShot(true);
    save_timer_->setInterval(500);
    connect(save_timer_, &QTimer::timeout, this, &Engine::saveNow);

    auto* const progress_timer{new QTimer(this)};
    connect(progress_timer, &QTimer::timeout, this, &Engine::checkProgress);
    progress_timer->start(1000);

    settings_ = store_.load(settings_problem_);
    if (auto const saved = settings_.zones.find(settings_.lastSourceKey);
        saved != settings_.zones.end())
    {
        zones_ = saved->second;
    }
    applySettings();
    pipeline_.setZones(zones_);
    pipeline_.start();

    QJsonArray problems{};
    for (auto const& [path, reason] : pipeline_.modelProblems())
    {
        problems.append(QJsonObject{{QStringLiteral("path"), QString::fromStdString(path)},
                                    {QStringLiteral("reason"), QString::fromStdString(reason)}});
    }
    QJsonObject ready{typed("ready")};
    ready.insert(QStringLiteral("protocol"), kProtocolVersion);
    ready.insert(QStringLiteral("canStart"), models_ready_);
    ready.insert(QStringLiteral("modelProblems"), problems);
    writer_.send(ready);
    sendSettings();
    sendProblems();
    sendState();
}

Engine::~Engine()
{
    if (save_timer_->isActive())
    {
        saveNow();
    }
    source_->stop();
    pipeline_.stop();
}

void Engine::handle(QByteArray const& command)
{
    QJsonObject const message{QJsonDocument::fromJson(command).object()};
    QString const type{message.value(QStringLiteral("type")).toString()};
    if (type == QStringLiteral("start"))
    {
        startSource(message.value(QStringLiteral("source")).toString().trimmed());
    }
    else if (type == QStringLiteral("stop"))
    {
        stopSource();
    }
    else if (type == QStringLiteral("setZones"))
    {
        setZones(message.value(QStringLiteral("zones")));
    }
    else if (type == QStringLiteral("setSettings"))
    {
        setSettings(message.value(QStringLiteral("settings")).toObject());
    }
    else
    {
        // The command may hold a camera password, so it is not repeated here.
        QJsonObject error{typed("error")};
        error.insert(QStringLiteral("message"), QStringLiteral("Unknown command"));
        writer_.send(error);
    }
}

void Engine::startSource(QString source)
{
    if (phase_ != kStopped)
    {
        stopSource();
    }
    if (!models_ready_)
    {
        sendState(QStringLiteral("Fall detection is unavailable: models are missing or do not fit"));
        return;
    }
    if (source.isEmpty())
    {
        sendState(QStringLiteral("Choose a camera or video first"));
        return;
    }
    if (Vision::hasHiddenSecrets(source))
    {
        // Apps only know the address without its password; use the real one.
        if (source != Vision::hideSecrets(current_source_))
        {
            sendState(QStringLiteral(
                "Type the full camera address again. Passwords are not saved."));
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
    save_timer_->start();

    // People tracked in the previous video must not carry over.
    pipeline_.reset();
    setPhase(kConnecting);
    source_->start(source);
}

void Engine::stopSource()
{
    source_->stop();
    setPhase(kStopped);
}

void Engine::setPhase(QString const& phase, QString const& error, bool ended)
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

void Engine::setZones(QJsonValue const& value)
{
    QJsonArray const list = value.toArray();
    std::vector<Core::Zone> zones{};
    std::set<std::int32_t> ids{};
    QString problem{};
    if (!value.isArray() || static_cast<std::size_t>(list.size()) > kMaxZones)
    {
        problem = QStringLiteral("The zones cannot be used");
    }
    for (QJsonValue const& item : list)
    {
        std::optional<Core::Zone> zone{UI::zoneFromJson(item)};
        if (!zone || !ids.insert(zone->id).second)
        {
            problem = QStringLiteral("The zones cannot be used");
            break;
        }
        Core::PolygonProblem const shape{Core::findProblem(zone->polygon)};
        if (shape != Core::PolygonProblem::None)
        {
            problem = QLatin1String(describe(shape));
            break;
        }
        zones.push_back(std::move(*zone));
    }

    // All or nothing: a zone that is dropped silently would not be monitored.
    if (problem.isEmpty())
    {
        zones_ = std::move(zones);
        pipeline_.setZones(zones_);
        settings_.zones[settings_.lastSourceKey] = zones_;
        save_timer_->start();
    }
    sendZones(problem);
}

void Engine::setSettings(QJsonObject const& changes)
{
    settings_.cooldownSeconds = static_cast<int>(
        std::lround(numberIn(changes, "cooldownSeconds", settings_.cooldownSeconds, 0.0, 600.0)));
    settings_.soundEnabled = changes.value(QStringLiteral("sound")).toBool(settings_.soundEnabled);
    settings_.desktopEnabled =
        changes.value(QStringLiteral("desktop")).toBool(settings_.desktopEnabled);

    Core::FallSettings& fall{settings_.fall};
    fall.confirmMs    = numberIn(changes, "confirmMs", fall.confirmMs, 0.0, 5000.0);
    fall.lyingAlertMs = numberIn(changes, "lyingAlertMs", fall.lyingAlertMs, 1000.0, 3600000.0);
    fall.minFallConfidence = static_cast<float>(
        numberIn(changes, "minFallScore", static_cast<double>(fall.minFallConfidence), 0.01, 1.0));
    fall.minLyingConfidence = static_cast<float>(numberIn(
        changes, "minLyingScore", static_cast<double>(fall.minLyingConfidence), 0.01, 1.0));

    applySettings();
    save_timer_->start();
    sendSettings();
}

void Engine::applySettings()
{
    pipeline_.setAlertCooldownMs(static_cast<std::int64_t>(settings_.cooldownSeconds) * 1000);
    pipeline_.setFallSettings(settings_.fall);
}

void Engine::saveNow()
{
    save_timer_->stop();
    QString const problem{store_.save(settings_)};
    if (problem != save_problem_)
    {
        save_problem_ = problem;
        sendProblems();
    }
}

void Engine::onAlert(Core::Alert const& alert)
{
    // On the worker thread, so an alert never waits for anything else.
    QJsonObject message{typed("alert")};
    message.insert(QStringLiteral("kind"), kindOf(alert.type));
    if (alert.type != Core::AlertType::Absence)
    {
        message.insert(QStringLiteral("person"), alert.trackId);
    }
    message.insert(QStringLiteral("zoneId"), alert.zoneId);
    message.insert(QStringLiteral("zone"), QString::fromStdString(alert.zoneName));
    if (alert.type == Core::AlertType::Fall || alert.type == Core::AlertType::PersonOnGround)
    {
        message.insert(QStringLiteral("score"), static_cast<double>(alert.confidence));
    }
    writer_.send(message);
}

void Engine::onReconnected(qint64 outageMs)
{
    // After a short gap the same people are still there, so keep their history:
    // the gap may have been in the middle of a fall.
    constexpr qint64 kKeepTracksMs{5000};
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
    writer_.send(typed("alive"));

    bool const stalled{phase_ == kRunning && !camera_lost_ &&
                       Core::NotificationClient::steadyNowMs() - last_result_ms_.load() >
                           stall_timeout_ms_};
    if (stalled != stalled_)
    {
        stalled_ = stalled;
        sendProblems();
    }
}

void Engine::sendState(QString const& error, bool ended)
{
    QJsonObject message{typed("state")};
    message.insert(QStringLiteral("phase"), phase_);
    message.insert(QStringLiteral("source"), settings_.lastSource);
    message.insert(QStringLiteral("sourceKey"), settings_.lastSourceKey);
    message.insert(QStringLiteral("zones"), zonesJson());
    message.insert(QStringLiteral("error"), error);
    message.insert(QStringLiteral("ended"), ended);
    writer_.send(message);
}

void Engine::sendZones(QString const& problem)
{
    QJsonObject message{typed("zones")};
    message.insert(QStringLiteral("zones"), zonesJson());
    message.insert(QStringLiteral("problem"), problem);
    writer_.send(message);
}

void Engine::sendSettings()
{
    QJsonObject message{typed("settings")};
    message.insert(QStringLiteral("settings"), settingsJson());
    writer_.send(message);
}

void Engine::sendProblems()
{
    QJsonObject message{typed("problems")};
    message.insert(QStringLiteral("model"), model_problem_);
    message.insert(QStringLiteral("cameraLost"), camera_lost_);
    message.insert(QStringLiteral("stalled"), stalled_);
    message.insert(QStringLiteral("slowFps"), slow_fps_);
    message.insert(QStringLiteral("settings"), settings_problem_);
    message.insert(QStringLiteral("save"), save_problem_);
    writer_.send(message);
}

QJsonArray Engine::zonesJson() const
{
    QJsonArray list{};
    for (Core::Zone const& zone : zones_)
    {
        list.append(UI::zoneToJson(zone));
    }
    return list;
}

QJsonObject Engine::settingsJson() const
{
    // Floats would show up as 0.05000000074505806.
    auto const rounded = [](float value) { return std::round(value * 1000.0) / 1000.0; };
    return {{QStringLiteral("cooldownSeconds"), settings_.cooldownSeconds},
            {QStringLiteral("sound"), settings_.soundEnabled},
            {QStringLiteral("desktop"), settings_.desktopEnabled},
            {QStringLiteral("confirmMs"), settings_.fall.confirmMs},
            {QStringLiteral("lyingAlertMs"), settings_.fall.lyingAlertMs},
            {QStringLiteral("minFallScore"), rounded(settings_.fall.minFallConfidence)},
            {QStringLiteral("minLyingScore"), rounded(settings_.fall.minLyingConfidence)}};
}

}  // namespace Engine
}  // namespace ZoneGuardAI
