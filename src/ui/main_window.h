#ifndef ZoneGuardAI_UI_MAIN_WINDOW_H_
#define ZoneGuardAI_UI_MAIN_WINDOW_H_

#include <cstdint>
#include <memory>
#include <vector>

#include <QMainWindow>

#include "core/zone.h"
#include "ui/settings_store.h"

namespace ZoneGuardAI
{
namespace Vision
{
class FrameSource;
}  // namespace Vision
namespace Core
{
class Pipeline;
}  // namespace Core
}  // namespace ZoneGuardAI

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLineEdit;
class QPushButton;
class QLabel;
class QListWidget;
class QListWidgetItem;
class QSpinBox;
class QTimer;

namespace ZoneGuardAI
{
namespace UI
{
class AlertNotifier;
class VideoWidget;

/**
 * Main application window for ZoneGuard-AI.
 *
 * Milestone 1: pick a source (camera index / file / RTSP URL), start/stop a
 * threaded capture, and show the live feed with an FPS readout. Detection,
 * pose, tracking, zones, and alerts are layered on in later milestones.
 */
class MainWindow : public QMainWindow
{
    Q_OBJECT

 public:
    /** An empty `settingsPath` selects the app's standard settings file. */
    explicit MainWindow(QString const& settingsPath = {}, QWidget* parent = nullptr);
    ~MainWindow() override;

 private slots:
    void onStartStop();
    void onBrowse();
    void onSourceStarted();
    void onSourceEnded();
    void onError(QString const& message);
    void onFps(double fps);
    void onStats(std::int32_t numDetections, double inferenceMs);
    void onAlert(QString const& zoneName, QString const& action, std::int32_t trackId);
    void onDrawZone();
    void onFinishZone();
    void onCancelZone();
    void onDeleteZone();
    void onZoneItemChanged(QListWidgetItem* item);
    void onClearAlerts();
    void onCooldownChanged(int seconds);
    void onFallSettingsChanged();
    void onConnectionLost();
    void onOffline();
    void onReconnected(qint64 outageMs);
    void onTestAlert();

 private:
    void setRunningState(bool running);
    void applySettings(AppSettings const& settings);
    /** Collect the current state and write it soon; several changes count as one. */
    void scheduleSave();
    void saveNow();
    /** Switch to the zones that belong to a source. */
    void useZonesOf(QString const& sourceKey);
    void onZonesChanged();
    Core::FallSettings fallSettings() const;
    void setEditingZones(bool editing);
    void refreshZoneList();
    void updateZoneHint();
    void updateZoneDetails();
    void onZoneRenamed();
    void onZoneTypeChanged(int index);
    void onLowFrameRate(double fps);
    void onHealth(QString const& problem);
    void updateBanner();
    void updateNotifierHint();
    void addAlert(QString const& text);

    std::unique_ptr<Vision::FrameSource> source_;
    std::unique_ptr<Core::Pipeline> pipeline_;
    std::unique_ptr<VideoWidget> video_;
    std::unique_ptr<QLineEdit> source_edit_;
    std::unique_ptr<QPushButton> browse_button_;
    std::unique_ptr<QPushButton> start_stop_button_;
    std::unique_ptr<QLabel> status_label_;
    std::unique_ptr<QLabel> fps_label_;

    // Zone editor + alerts panel + settings (Part 9).
    QListWidget* zone_list_{nullptr};
    QLineEdit* zone_name_edit_{nullptr};
    QComboBox* zone_type_combo_{nullptr};
    QLabel* zone_hint_label_{nullptr};
    // Permanent red warning shown whenever falls cannot be detected.
    QLabel* problem_banner_{nullptr};
    QPushButton* draw_zone_button_{nullptr};
    QPushButton* finish_zone_button_{nullptr};
    QPushButton* cancel_zone_button_{nullptr};
    QPushButton* delete_zone_button_{nullptr};
    AlertNotifier* notifier_{nullptr};
    QCheckBox* sound_check_{nullptr};
    QCheckBox* desktop_check_{nullptr};
    QPushButton* test_alert_button_{nullptr};
    QLabel* notifier_hint_label_{nullptr};
    QListWidget* alerts_list_{nullptr};
    QPushButton* clear_alerts_button_{nullptr};
    QSpinBox* cooldown_spin_{nullptr};
    QDoubleSpinBox* confirm_time_spin_{nullptr};
    QSpinBox* lying_time_spin_{nullptr};
    QSpinBox* fall_confidence_spin_{nullptr};
    QSpinBox* lying_confidence_spin_{nullptr};

    SettingsStore store_;
    AppSettings settings_{};
    QTimer* save_timer_{nullptr};
    // The address in use. The input field shows it without its password.
    QString current_source_{};

    std::vector<Core::Zone> zones_{};
    // Never reused, so a new zone cannot inherit a deleted zone's cooldown.
    std::int32_t next_zone_id_{1};
    bool models_ready_{false};
    // Reasons why falls cannot be detected right now; empty when all is well.
    QString model_problem_{};
    QString camera_problem_{};
    QString speed_problem_{};
    QString settings_problem_{};
    QString save_problem_{};
    bool running_{false};
    bool editing_zones_{false};
};

}  // namespace UI
}  // namespace ZoneGuardAI

#endif  // ZoneGuardAI_UI_MAIN_WINDOW_H_
