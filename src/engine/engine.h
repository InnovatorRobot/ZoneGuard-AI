#ifndef ZoneGuardAI_ENGINE_ENGINE_H_
#define ZoneGuardAI_ENGINE_ENGINE_H_

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QString>

#include "core/notification.h"
#include "core/pipeline.h"
#include "engine/message_writer.h"
#include "ui/settings_store.h"
#include "vision/frame_source.h"

class QTimer;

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
class Engine : public QObject
{
    Q_OBJECT

 public:
    /** An empty path selects the settings file that the Qt app uses as well. */
    explicit Engine(MessageWriter::Sink sink,
                    QString const& modelsDir,
                    QString const& settingsPath = {},
                    QObject* parent             = nullptr);
    ~Engine() override;

    /** Handle one command, a JSON object. Bad ones are answered with an error. */
    void handle(QByteArray const& command);

    /** Without a processed picture for this long, nobody is being monitored. */
    void setStallTimeoutMs(std::int64_t milliseconds) { stall_timeout_ms_ = milliseconds; }

 private:
    void startSource(QString source);
    void stopSource();
    void setZones(QJsonValue const& value);
    void setSettings(QJsonObject const& changes);

    void onAlert(Core::Alert const& alert);
    void onReconnected(qint64 outageMs);
    void checkProgress();

    void setPhase(QString const& phase, QString const& error = {}, bool ended = false);
    void sendState(QString const& error = {}, bool ended = false);
    void sendZones(QString const& problem = {});
    void sendSettings();
    void sendProblems();
    void applySettings();
    void saveNow();

    QJsonArray zonesJson() const;
    QJsonObject settingsJson() const;

    // Declared first, so destroyed last: other threads send until they stop.
    MessageWriter writer_;
    Core::Pipeline pipeline_{};
    Vision::FrameSource* source_{nullptr};  // child object

    UI::SettingsStore store_;
    UI::AppSettings settings_{};
    std::vector<Core::Zone> zones_{};
    QTimer* save_timer_{nullptr};

    bool models_ready_{false};
    QString phase_{QStringLiteral("stopped")};
    QString current_source_{};  // with its password; never leaves this object

    // Reasons why falls may be missed.
    QString model_problem_{};
    QString settings_problem_{};
    QString save_problem_{};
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
