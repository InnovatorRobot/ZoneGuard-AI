#include "ui/main_window.h"

#include <algorithm>

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMetaObject>
#include <QProcessEnvironment>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStatusBar>
#include <QStringList>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <opencv2/opencv.hpp>

#include "core/pipeline.h"
#include "ui/alert_notifier.h"
#include "ui/video_widget.h"
#include "vision/frame_source.h"
#include "vision/source_address.h"

namespace ZoneGuardAI
{
namespace UI
{
using Core::Pipeline;
using Vision::FrameSource;

namespace
{
/** Resolve the ONNX models directory: env override, else compile-time default. */
QString resolveModelsDir()
{
    QString const env_value =
        QProcessEnvironment::systemEnvironment().value(QStringLiteral("ZONEGUARD_MODELS_DIR"));
    if (!env_value.isEmpty())
    {
        return env_value;
    }
#ifdef ZONEGUARD_MODELS_DIR
    return QStringLiteral(ZONEGUARD_MODELS_DIR);
#else
    return QStringLiteral("models/onnx");
#endif
}

QImage toQImage(cv::Mat const& bgr)
{
    if (bgr.empty())
    {
        return {};
    }

    cv::Mat rgb{};
    cv::cvtColor(bgr, rgb, cv::COLOR_BGR2RGB);
    QImage const image(rgb.data,
                       rgb.cols,
                       rgb.rows,
                       static_cast<std::int32_t>(rgb.step),
                       QImage::Format_RGB888);
    return image.copy();
}

/** True when another zone (not `exceptId`) already has the name, in any case. */
bool isZoneNameTaken(std::vector<Core::Zone> const& zones,
                     QString const& name,
                     std::int32_t exceptId = 0)
{
    return name.compare(QLatin1String(Core::ZoneMonitor::kFullFrameName), Qt::CaseInsensitive) ==
               0 ||
           std::any_of(zones.begin(), zones.end(), [&](Core::Zone const& zone) {
               return zone.id != exceptId &&
                      name.compare(QString::fromStdString(zone.name), Qt::CaseInsensitive) == 0;
           });
}
}  // namespace

MainWindow::MainWindow(QString const& settingsPath, QWidget* parent) :
    QMainWindow(parent), store_{settingsPath}
{
    setWindowTitle(tr("ZoneGuard-AI"));

    auto* central_widget{new QWidget(this)};
    auto* main_layout{new QVBoxLayout(central_widget)};

    // --- Source control row ---
    auto* controls_layout{new QHBoxLayout{}};
    auto* source_label{new QLabel(tr("Source:"), central_widget)};
    source_edit_ = std::make_unique<QLineEdit>();
    source_edit_->setText(QStringLiteral("0"));
    source_edit_->setToolTip(tr("Camera index (e.g. 0), a video file path, or an RTSP/HTTP URL"));
    browse_button_ = std::make_unique<QPushButton>(tr("Browse..."));
    browse_button_->setToolTip(tr("Pick a video file"));
    start_stop_button_ = std::make_unique<QPushButton>(tr("Start"));
    start_stop_button_->setObjectName(QStringLiteral("startStop"));

    controls_layout->addWidget(source_label);
    controls_layout->addWidget(source_edit_.get(), /*stretch=*/1);
    controls_layout->addWidget(browse_button_.get());
    controls_layout->addWidget(start_stop_button_.get());

    // --- Video display ---
    video_ = std::make_unique<VideoWidget>();

    problem_banner_ = new QLabel(central_widget);
    problem_banner_->setObjectName(QStringLiteral("problemBanner"));
    problem_banner_->setTextFormat(Qt::PlainText);
    problem_banner_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    problem_banner_->setWordWrap(true);
    problem_banner_->setStyleSheet(
        QStringLiteral("background-color: #b00020; color: white; padding: 8px;"));
    problem_banner_->hide();

    main_layout->addLayout(controls_layout);
    main_layout->addWidget(problem_banner_);
    main_layout->addWidget(video_.get(), /*stretch=*/1);
    setCentralWidget(central_widget);

    // --- Side panel: zone editor + settings + alerts (Part 9) ---
    auto* dock{new QDockWidget(tr("Monitoring"), this)};
    dock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
    auto* panel{new QWidget(dock)};
    auto* panel_layout{new QVBoxLayout(panel)};

    auto* zones_group{new QGroupBox(tr("Zones"), panel)};
    auto* zones_group_layout{new QVBoxLayout(zones_group)};
    zone_list_ = new QListWidget(zones_group);
    zone_list_->setObjectName(QStringLiteral("zoneList"));
    zone_list_->setToolTip(tr("Toggle the checkbox to enable/disable a zone"));
    auto* zone_buttons{new QHBoxLayout{}};
    draw_zone_button_   = new QPushButton(tr("Draw"), zones_group);
    finish_zone_button_ = new QPushButton(tr("Finish"), zones_group);
    cancel_zone_button_ = new QPushButton(tr("Cancel"), zones_group);
    delete_zone_button_ = new QPushButton(tr("Delete"), zones_group);
    zone_buttons->addWidget(draw_zone_button_);
    zone_buttons->addWidget(finish_zone_button_);
    zone_buttons->addWidget(cancel_zone_button_);
    zone_buttons->addWidget(delete_zone_button_);
    zone_hint_label_ = new QLabel(zones_group);
    zone_hint_label_->setObjectName(QStringLiteral("zoneHint"));
    zone_hint_label_->setWordWrap(true);
    zones_group_layout->addWidget(zone_hint_label_);
    zones_group_layout->addWidget(zone_list_);
    zones_group_layout->addLayout(zone_buttons);
    // Same order as Core::ZoneType.
    zone_type_combo_ = new QComboBox(zones_group);
    zone_type_combo_->setObjectName(QStringLiteral("zoneType"));
    zone_type_combo_->addItems({tr("Monitor"), tr("Rest area (bed, sofa)"), tr("Ignore")});
    zone_type_combo_->setToolTip(
        tr("Monitor: falls and long lying raise alerts.\n"
           "Rest area: lying down is normal, falls still raise alerts.\n"
           "Ignore: nothing raises alerts here."));
    zone_name_edit_ = new QLineEdit(zones_group);
    zone_name_edit_->setObjectName(QStringLiteral("zoneName"));
    zone_name_edit_->setPlaceholderText(tr("Zone name"));
    zone_name_edit_->setToolTip(tr("Rename the selected zone"));
    zone_name_edit_->setMaxLength(40);
    auto* zone_details_layout{new QHBoxLayout{}};
    zone_details_layout->addWidget(zone_name_edit_, /*stretch=*/1);
    zone_details_layout->addWidget(zone_type_combo_, /*stretch=*/1);
    zones_group_layout->addLayout(zone_details_layout);

    auto* settings_group{new QGroupBox(tr("Settings"), panel)};
    auto* settings_group_layout{new QVBoxLayout(settings_group)};
    auto* settings_layout{new QFormLayout{}};
    settings_group_layout->addLayout(settings_layout);
    cooldown_spin_ = new QSpinBox(settings_group);
    cooldown_spin_->setRange(0, 600);
    cooldown_spin_->setValue(5);
    settings_layout->addRow(tr("Alert cooldown (s):"), cooldown_spin_);

    Core::FallSettings const fall_defaults{};
    auto const add_fall_spin = [&](QString const& label, QString const& tip, int max, int value) {
        auto* const spin{new QSpinBox(settings_group)};
        spin->setRange(1, max);
        spin->setValue(value);
        spin->setToolTip(tip);
        settings_layout->addRow(label, spin);
        return spin;
    };
    confirm_time_spin_ = new QDoubleSpinBox(settings_group);
    confirm_time_spin_->setObjectName(QStringLiteral("confirmTime"));
    confirm_time_spin_->setDecimals(1);
    confirm_time_spin_->setRange(0.0, 5.0);
    confirm_time_spin_->setSingleStep(0.1);
    confirm_time_spin_->setValue(fall_defaults.confirmMs / 1000.0);
    confirm_time_spin_->setToolTip(
        tr("Higher values give fewer false alarms but slower alerts. 0 alerts immediately."));
    settings_layout->addRow(tr("Time to confirm a fall (s):"), confirm_time_spin_);
    lying_time_spin_ = add_fall_spin(
        tr("Alert after lying for (s):"),
        tr("Someone lying outside a rest area for this long raises a \"person on the ground\" "
           "alert, even if no fall was seen."),
        3600,
        qRound(fall_defaults.lyingAlertMs / 1000.0));
    lying_time_spin_->setObjectName(QStringLiteral("lyingTime"));
    QString const confidence_tip{
        tr("Predictions below this are ignored. Real falls can score under 10 %, so raising "
           "this may miss them.")};
    fall_confidence_spin_ = add_fall_spin(tr("Min. \"Fall Down\" score (%):"),
                                          confidence_tip,
                                          100,
                                          qRound(fall_defaults.minFallConfidence * 100.0F));
    lying_confidence_spin_ = add_fall_spin(tr("Min. \"Lying Down\" score (%):"),
                                           confidence_tip,
                                           100,
                                           qRound(fall_defaults.minLyingConfidence * 100.0F));

    notifier_      = new AlertNotifier(this);
    sound_check_   = new QCheckBox(tr("Alarm sound"), settings_group);
    desktop_check_ = new QCheckBox(tr("Desktop notification"), settings_group);
    sound_check_->setChecked(true);
    desktop_check_->setChecked(true);
    test_alert_button_   = new QPushButton(tr("Send test alert"), settings_group);
    notifier_hint_label_ = new QLabel(settings_group);
    notifier_hint_label_->setObjectName(QStringLiteral("notifierHint"));
    settings_group_layout->addWidget(sound_check_);
    settings_group_layout->addWidget(desktop_check_);
    settings_group_layout->addWidget(test_alert_button_);
    settings_group_layout->addWidget(notifier_hint_label_);
    updateNotifierHint();

    auto* alerts_group{new QGroupBox(tr("Alerts"), panel)};
    auto* alerts_layout{new QVBoxLayout(alerts_group)};
    alerts_list_         = new QListWidget(alerts_group);
    clear_alerts_button_ = new QPushButton(tr("Clear"), alerts_group);
    alerts_layout->addWidget(alerts_list_, /*stretch=*/1);
    alerts_layout->addWidget(clear_alerts_button_);

    panel_layout->addWidget(zones_group);
    panel_layout->addWidget(settings_group);
    panel_layout->addWidget(alerts_group, /*stretch=*/1);
    dock->setWidget(panel);
    addDockWidget(Qt::RightDockWidgetArea, dock);

    // --- Status bar ---
    status_label_ = std::make_unique<QLabel>(tr("Idle"));
    fps_label_    = std::make_unique<QLabel>(tr("FPS: --"));
    statusBar()->addWidget(status_label_.get(), /*stretch=*/1);
    statusBar()->addPermanentWidget(fps_label_.get());

    // --- Processing pipeline (own worker thread) ---
    pipeline_ = std::make_unique<Pipeline>();
    models_ready_ = pipeline_->loadModels(resolveModelsDir().toStdString());
    if (models_ready_)
    {
        status_label_->setText(tr("Models loaded"));
    }
    else
    {
        QStringList missing{};
        for (std::string const& path : pipeline_->missingModels())
        {
            missing << QString::fromStdString(path);
        }
        model_problem_ =
            tr("Fall detection is unavailable. These models could not be loaded:\n%1\n"
               "Add the files, or set ZONEGUARD_MODELS_DIR to their folder, then restart.")
                .arg(missing.join(QLatin1Char('\n')));
        updateBanner();
        start_stop_button_->setEnabled(false);
        status_label_->setText(tr("Not monitoring: models missing"));
    }

    pipeline_->setFrameCallback([this](cv::Mat const& bgrFrame) {
        cv::Mat const frameCopy{bgrFrame.clone()};
        QMetaObject::invokeMethod(
            this,
            [this, frameCopy] {
                if (running_)  // else processed after the user pressed Stop
                {
                    video_->setFrame(toQImage(frameCopy));
                }
            },
            Qt::QueuedConnection);
    });
    pipeline_->setStatsCallback([this](std::int32_t numDetections, double inferenceMs) {
        QMetaObject::invokeMethod(
            this,
            [this, numDetections, inferenceMs] { onStats(numDetections, inferenceMs); },
            Qt::QueuedConnection);
    });
    pipeline_->setAlertCallback([this](Core::Alert const& alert) {
        QString const zoneName{QString::fromStdString(alert.zoneName)};
        QString const action{alert.type == Core::AlertType::Fall ? tr("Fall detected")
                                                                 : tr("Person on the ground")};
        std::int32_t const trackId{alert.trackId};
        QMetaObject::invokeMethod(
            this,
            [this, zoneName, action, trackId] { onAlert(zoneName, action, trackId); },
            Qt::QueuedConnection);
    });
    pipeline_->setHealthCallback([this](std::string const& problem) {
        QString const text{QString::fromStdString(problem)};
        QMetaObject::invokeMethod(this, [this, text] { onHealth(text); }, Qt::QueuedConnection);
    });
    pipeline_->setLowFrameRateCallback([this](double fps) {
        QMetaObject::invokeMethod(this, [this, fps] { onLowFrameRate(fps); }, Qt::QueuedConnection);
    });
    pipeline_->start();

    // --- Capture source + wiring ---
    // Capture thread -> pipeline buffer (direct, so it just drops/queues a frame).
    source_ = std::make_unique<FrameSource>(this);
    connect(
        source_.get(),
        &FrameSource::frameReady,
        this,
        [this](cv::Mat const& frame, qint64 timestampMs) { pipeline_->submit(frame, timestampMs); },
        Qt::DirectConnection);

    // Video files: process every frame (no drop) so the tracker sees small
    // inter-frame motion and pose windows fill - matching the reference. Live
    // cameras/streams keep latest-wins so we never lag behind.
    connect(
        source_.get(),
        &FrameSource::opened,
        this,
        [this](bool isFile) { pipeline_->setDropOldFrames(!isFile); },
        Qt::DirectConnection);

    connect(source_.get(), &FrameSource::started, this, &MainWindow::onSourceStarted);
    connect(source_.get(), &FrameSource::fpsUpdated, this, &MainWindow::onFps);
    connect(source_.get(), &FrameSource::sourceEnded, this, &MainWindow::onSourceEnded);
    connect(source_.get(), &FrameSource::connectionLost, this, &MainWindow::onConnectionLost);
    connect(source_.get(), &FrameSource::offline, this, &MainWindow::onOffline);
    connect(source_.get(), &FrameSource::reconnected, this, &MainWindow::onReconnected);
    connect(source_.get(), &FrameSource::errorOccurred, this, &MainWindow::onError);

    connect(start_stop_button_.get(), &QPushButton::clicked, this, &MainWindow::onStartStop);
    connect(browse_button_.get(), &QPushButton::clicked, this, &MainWindow::onBrowse);
    connect(source_edit_.get(), &QLineEdit::returnPressed, this, &MainWindow::onStartStop);

    // --- Zone editor + settings + alerts wiring (Part 9) ---
    connect(draw_zone_button_, &QPushButton::clicked, this, &MainWindow::onDrawZone);
    connect(finish_zone_button_, &QPushButton::clicked, this, &MainWindow::onFinishZone);
    connect(cancel_zone_button_, &QPushButton::clicked, this, &MainWindow::onCancelZone);
    connect(delete_zone_button_, &QPushButton::clicked, this, &MainWindow::onDeleteZone);
    connect(zone_list_, &QListWidget::itemChanged, this, &MainWindow::onZoneItemChanged);
    connect(zone_list_, &QListWidget::currentRowChanged, this, [this] { updateZoneDetails(); });
    connect(zone_name_edit_, &QLineEdit::editingFinished, this, &MainWindow::onZoneRenamed);
    connect(zone_type_combo_,
            QOverload<int>::of(&QComboBox::currentIndexChanged),
            this,
            &MainWindow::onZoneTypeChanged);
    connect(clear_alerts_button_, &QPushButton::clicked, this, &MainWindow::onClearAlerts);
    connect(test_alert_button_, &QPushButton::clicked, this, &MainWindow::onTestAlert);
    connect(sound_check_, &QCheckBox::toggled, this, [this](bool enabled) {
        notifier_->setSoundEnabled(enabled);
        updateNotifierHint();
        scheduleSave();
    });
    connect(desktop_check_, &QCheckBox::toggled, this, [this](bool enabled) {
        notifier_->setDesktopEnabled(enabled);
        updateNotifierHint();
        scheduleSave();
    });
    connect(notifier_, &AlertNotifier::activated, this, [this] {
        showNormal();
        raise();
        activateWindow();
    });
    connect(cooldown_spin_,
            QOverload<int>::of(&QSpinBox::valueChanged),
            this,
            &MainWindow::onCooldownChanged);
    connect(confirm_time_spin_,
            QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this,
            &MainWindow::onFallSettingsChanged);
    for (QSpinBox* const spin :
         {lying_time_spin_, fall_confidence_spin_, lying_confidence_spin_})
    {
        connect(spin,
                QOverload<int>::of(&QSpinBox::valueChanged),
                this,
                &MainWindow::onFallSettingsChanged);
    }
    connect(video_.get(), &VideoWidget::editPointsChanged, this, [this](int count) {
        finish_zone_button_->setEnabled(editing_zones_ && count >= 3);
    });

    save_timer_ = new QTimer(this);
    save_timer_->setSingleShot(true);
    save_timer_->setInterval(500);
    connect(save_timer_, &QTimer::timeout, this, &MainWindow::saveNow);

    setEditingZones(false);
    applySettings(store_.load(settings_problem_));
    updateBanner();

    resize(1100, 700);
}

MainWindow::~MainWindow()
{
    if (save_timer_->isActive())
    {
        saveNow();
    }
    if (source_)
    {
        source_->stop();
    }
    if (pipeline_)
    {
        pipeline_->stop();
    }
}

void MainWindow::onStartStop()
{
    // Enter in the source field also lands here, so check the models again.
    if (!models_ready_)
    {
        return;
    }

    if (running_)
    {
        source_->stop();
        setRunningState(false);
        status_label_->setText(tr("Stopped"));
        video_->clear();
        return;
    }

    QString source_text{source_edit_->text().trimmed()};
    if (source_text.isEmpty())
    {
        onError(tr("Please enter a source."));
        return;
    }
    if (Vision::hasHiddenSecrets(source_text))
    {
        // The field shows the address without its password; use the real one.
        if (source_text != Vision::hideSecrets(current_source_))
        {
            onError(tr("Please type the full camera address again. Passwords are not saved."));
            return;
        }
        source_text = current_source_;
    }

    // Keep the password out of the window, so out of screenshots too.
    current_source_ = source_text;
    QString const shown_source{Vision::hideSecrets(source_text)};
    source_edit_->setText(shown_source);
    settings_problem_.clear();  // the user has seen it by now
    useZonesOf(Vision::sourceKey(source_text));
    settings_.lastSource = shown_source;
    scheduleSave();

    // People tracked in the previous video must not carry over.
    pipeline_->reset();
    setRunningState(true);
    start_stop_button_->setText(tr("Cancel"));
    status_label_->setText(tr("Connecting to %1...").arg(shown_source));
    source_->start(source_text);
}

void MainWindow::onSourceStarted()
{
    start_stop_button_->setText(tr("Stop"));
    status_label_->setText(tr("Running: %1").arg(Vision::hideSecrets(current_source_)));
}

void MainWindow::onSourceEnded()
{
    if (!running_)
    {
        return;  // queued before the user pressed Stop
    }
    setRunningState(false);
    status_label_->setText(tr("Source ended"));
    fps_label_->setText(tr("FPS: --"));
}

void MainWindow::onBrowse()
{
    QString const path{QFileDialog::getOpenFileName(
        this,
        tr("Open video file"),
        QString{},
        tr("Video files (*.mp4 *.avi *.mov *.mkv *.webm *.m4v);;All files (*)"))};
    if (!path.isEmpty())
    {
        source_edit_->setText(path);
    }
}

void MainWindow::onError(QString const& message)
{
    setRunningState(false);
    status_label_->setText(tr("Error: %1").arg(message));
}

void MainWindow::onFps(double fps)
{
    fps_label_->setText(tr("FPS: %1").arg(fps, 0, 'f', 1));
}

void MainWindow::onStats(std::int32_t numDetections, double inferenceMs)
{
    if (running_ && model_problem_.isEmpty() && camera_problem_.isEmpty())
    {
        status_label_->setText(
            tr("Running - %1 person(s), %2 ms").arg(numDetections).arg(inferenceMs, 0, 'f', 1));
    }
}

void MainWindow::onHealth(QString const& problem)
{
    model_problem_ =
        problem.isEmpty() ? QString{} : tr("Fall detection is not working. %1.").arg(problem);
    if (!problem.isEmpty())
    {
        status_label_->setText(tr("Not monitoring: %1").arg(problem));
    }
    updateBanner();
}

void MainWindow::onConnectionLost()
{
    if (!running_)
    {
        return;  // queued before the user pressed Stop
    }
    camera_problem_ = tr("Not monitoring: the camera connection was lost. Reconnecting...");
    status_label_->setText(tr("Reconnecting..."));
    fps_label_->setText(tr("FPS: --"));
    updateBanner();
}

void MainWindow::onOffline()
{
    if (!running_)
    {
        return;
    }
    addAlert(tr("Camera offline: nobody is being monitored"));
}

void MainWindow::onReconnected(qint64 outageMs)
{
    // After a short gap the same people are still there, so keep their history:
    // the gap may have been in the middle of a fall.
    constexpr qint64 kKeepTracksMs{5000};
    if (outageMs > kKeepTracksMs)
    {
        pipeline_->reset();
    }
    camera_problem_.clear();
    if (running_)
    {
        status_label_->setText(tr("Camera connected again"));
    }
    updateBanner();
}

void MainWindow::onLowFrameRate(double fps)
{
    if (!running_)
    {
        return;  // queued before the user pressed Stop
    }
    speed_problem_ = fps <= 0.0
                         ? QString{}
                         : tr("Falls may be missed: only %1 frames per second are analysed, and at "
                              "least %2 are needed.")
                               .arg(fps, 0, 'f', 1)
                               .arg(Pipeline::kMinFrameRate, 0, 'f', 0);
    updateBanner();
}

void MainWindow::updateBanner()
{
    QStringList problems{};
    for (QString const& problem : 
         {model_problem_, camera_problem_, speed_problem_, settings_problem_, save_problem_})
    {
        if (!problem.isEmpty())
        {
            problems << problem;
        }
    }
    problem_banner_->setText(problems.join(QLatin1Char('\n')));
    problem_banner_->setVisible(!problems.isEmpty());
}

void MainWindow::onTestAlert()
{
    addAlert(tr("Test alert"));
}

void MainWindow::updateNotifierHint()
{
    QString const problem{notifier_->problem()};
    notifier_hint_label_->setText(problem);
    notifier_hint_label_->setVisible(!problem.isEmpty());
}

void MainWindow::onAlert(QString const& zoneName, QString const& action, std::int32_t trackId)
{
    status_label_->setText(tr("ALERT: %1 (track %2) in %3").arg(action).arg(trackId).arg(zoneName));
    addAlert(tr("%1 (track %2) in %3").arg(action).arg(trackId).arg(zoneName));
}

void MainWindow::addAlert(QString const& text)
{
    notifier_->notify(tr("ZoneGuard-AI alert"), text);
    updateNotifierHint();

    QString const timestamp{QDateTime::currentDateTime().toString("hh:mm:ss")};
    auto* item{new QListWidgetItem(QStringLiteral("[%1] %2").arg(timestamp, text))};
    item->setForeground(Qt::red);
    alerts_list_->insertItem(0, item);
    while (alerts_list_->count() > 200)
    {
        delete alerts_list_->takeItem(alerts_list_->count() - 1);
    }
}

void MainWindow::onDrawZone()
{
    setEditingZones(true);
    video_->setEditMode(true);
    status_label_->setText(tr("Click on the video to add zone points (>= 3), then Finish"));
}

void MainWindow::onFinishZone()
{
    QVector<QPointF> const points{video_->editPoints()};
    if (points.size() < 3)
    {
        status_label_->setText(tr("A zone needs at least 3 points"));
        return;
    }

    Core::Zone zone{};
    zone.id      = next_zone_id_++;
    int number{1};
    while (isZoneNameTaken(zones_, tr("Zone %1").arg(number)))
    {
        ++number;
    }
    zone.name    = tr("Zone %1").arg(number).toStdString();
    zone.enabled = true;
    zone.polygon.reserve(points.size());
    for (QPointF const& point : points)
    {
        zone.polygon.emplace_back(static_cast<float>(point.x()), static_cast<float>(point.y()));
    }
    zones_.push_back(std::move(zone));
    onZonesChanged();

    video_->setEditMode(false);
    setEditingZones(false);
    refreshZoneList();
    zone_list_->setCurrentRow(static_cast<int>(zones_.size()) - 1);
    status_label_->setText(tr("Added zone (%1 total)").arg(static_cast<int>(zones_.size())));
}

void MainWindow::onCancelZone()
{
    video_->setEditMode(false);
    setEditingZones(false);
    status_label_->setText(tr("Zone drawing cancelled"));
}

void MainWindow::onDeleteZone()
{
    int const row{zone_list_->currentRow()};
    if (row < 0 || row >= static_cast<int>(zones_.size()))
    {
        return;
    }
    zones_.erase(zones_.begin() + row);
    onZonesChanged();
    refreshZoneList();
    status_label_->setText(tr("Deleted zone (%1 left)").arg(static_cast<int>(zones_.size())));
}

void MainWindow::onZoneItemChanged(QListWidgetItem* item)
{
    int const row{zone_list_->row(item)};
    if (row < 0 || row >= static_cast<int>(zones_.size()))
    {
        return;
    }
    bool const enabled{item->checkState() == Qt::Checked};
    if (zones_[static_cast<std::size_t>(row)].enabled != enabled)
    {
        zones_[static_cast<std::size_t>(row)].enabled = enabled;
        onZonesChanged();
        updateZoneHint();
    }
}

void MainWindow::onZoneTypeChanged(int index)
{
    int const row{zone_list_->currentRow()};
    if (index < 0 || row < 0 || row >= static_cast<int>(zones_.size()))
    {
        return;
    }
    zones_[static_cast<std::size_t>(row)].type = static_cast<Core::ZoneType>(index);
    onZonesChanged();
    refreshZoneList();
}

void MainWindow::onZoneRenamed()
{
    int const row{zone_list_->currentRow()};
    if (row < 0 || row >= static_cast<int>(zones_.size()))
    {
        return;
    }
    Core::Zone& zone{zones_[static_cast<std::size_t>(row)]};
    QString const name{zone_name_edit_->text().trimmed()};
    if (name == QString::fromStdString(zone.name))
    {
        return;
    }
    if (name.isEmpty() || isZoneNameTaken(zones_, name, zone.id))
    {
        status_label_->setText(name.isEmpty() ? tr("A zone needs a name")
                                              : tr("The name \"%1\" is already in use").arg(name));
        updateZoneDetails();
        return;
    }
    zone.name = name.toStdString();
    onZonesChanged();
    refreshZoneList();
}

void MainWindow::onZonesChanged()
{
    pipeline_->setZones(zones_);
    settings_.zones[settings_.lastSourceKey] = zones_;
    scheduleSave();
}

void MainWindow::useZonesOf(QString const& sourceKey)
{
    settings_.lastSourceKey = sourceKey;
    auto const saved{settings_.zones.find(sourceKey)};
    zones_ = (saved != settings_.zones.end()) ? saved->second : std::vector<Core::Zone>{};
    for (Core::Zone const& zone : zones_)
    {
        next_zone_id_ = std::max(next_zone_id_, zone.id + 1);
    }
    pipeline_->setZones(zones_);
    refreshZoneList();
}

void MainWindow::applySettings(AppSettings const& settings)
{
    settings_ = settings;
    source_edit_->setText(settings.lastSource);
    cooldown_spin_->setValue(settings.cooldownSeconds);
    sound_check_->setChecked(settings.soundEnabled);
    desktop_check_->setChecked(settings.desktopEnabled);
    confirm_time_spin_->setValue(settings.fall.confirmMs / 1000.0);
    lying_time_spin_->setValue(qRound(settings.fall.lyingAlertMs / 1000.0));
    fall_confidence_spin_->setValue(qRound(settings.fall.minFallConfidence * 100.0F));
    lying_confidence_spin_->setValue(qRound(settings.fall.minLyingConfidence * 100.0F));
    useZonesOf(settings.lastSourceKey);
    save_timer_->stop();  // nothing new to save
}

void MainWindow::scheduleSave()
{
    save_timer_->start();
}

void MainWindow::saveNow()
{
    save_timer_->stop();
    settings_.cooldownSeconds = cooldown_spin_->value();
    settings_.soundEnabled    = sound_check_->isChecked();
    settings_.desktopEnabled  = desktop_check_->isChecked();
    settings_.fall            = fallSettings();
    save_problem_             = store_.save(settings_);
    updateBanner();
}

void MainWindow::updateZoneDetails()
{
    int const row{zone_list_->currentRow()};
    bool const selected{row >= 0 && row < static_cast<int>(zones_.size())};
    zone_name_edit_->setEnabled(selected && !editing_zones_);
    zone_name_edit_->setText(
        selected ? QString::fromStdString(zones_[static_cast<std::size_t>(row)].name) : QString{});
    QSignalBlocker const blocker{zone_type_combo_};
    zone_type_combo_->setEnabled(selected && !editing_zones_);
    zone_type_combo_->setCurrentIndex(
        selected ? static_cast<int>(zones_[static_cast<std::size_t>(row)].type) : -1);
}

void MainWindow::onClearAlerts()
{
    alerts_list_->clear();
}

void MainWindow::onCooldownChanged(int seconds)
{
    pipeline_->setAlertCooldownMs(static_cast<std::int64_t>(seconds) * 1000);
    scheduleSave();
}

void MainWindow::onFallSettingsChanged()
{
    pipeline_->setFallSettings(fallSettings());
    scheduleSave();
}

Core::FallSettings MainWindow::fallSettings() const
{
    Core::FallSettings settings{};
    settings.confirmMs          = confirm_time_spin_->value() * 1000.0;
    settings.lyingAlertMs       = lying_time_spin_->value() * 1000.0;
    settings.minFallConfidence  = static_cast<float>(fall_confidence_spin_->value()) / 100.0F;
    settings.minLyingConfidence = static_cast<float>(lying_confidence_spin_->value()) / 100.0F;
    return settings;
}

void MainWindow::setRunningState(bool running)
{
    running_ = running;
    if (!running)
    {
        camera_problem_.clear();
        speed_problem_.clear();
        updateBanner();
    }
    start_stop_button_->setText(running ? tr("Stop") : tr("Start"));
    source_edit_->setEnabled(!running);
    browse_button_->setEnabled(!running);
}

void MainWindow::setEditingZones(bool editing)
{
    editing_zones_ = editing;
    draw_zone_button_->setEnabled(!editing);
    finish_zone_button_->setEnabled(editing && video_->editPoints().size() >= 3);
    cancel_zone_button_->setEnabled(editing);
    delete_zone_button_->setEnabled(!editing);
    zone_list_->setEnabled(!editing);
    updateZoneDetails();
}

void MainWindow::refreshZoneList()
{
    QSignalBlocker const blocker{zone_list_};
    int const row{zone_list_->currentRow()};
    zone_list_->clear();
    for (Core::Zone const& zone : zones_)
    {
        QString label{QString::fromStdString(zone.name)};
        if (zone.type == Core::ZoneType::Rest)
        {
            label = tr("%1 (rest area)").arg(label);
        }
        else if (zone.type == Core::ZoneType::Ignore)
        {
            label = tr("%1 (ignored)").arg(label);
        }
        auto* item{new QListWidgetItem(label, zone_list_)};
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(zone.enabled ? Qt::Checked : Qt::Unchecked);
    }
    zone_list_->setCurrentRow(std::min(row, static_cast<int>(zones_.size()) - 1));
    updateZoneDetails();
    updateZoneHint();
}

void MainWindow::updateZoneHint()
{
    if (zones_.empty())
    {
        zone_hint_label_->setText(tr("No zones: the full frame is monitored"));
        return;
    }

    int enabledCount{0};
    bool hasMonitorZone{false};
    for (Core::Zone const& zone : zones_)
    {
        enabledCount += zone.enabled ? 1 : 0;
        hasMonitorZone = hasMonitorZone || zone.type == Core::ZoneType::Monitor;
    }
    if (!hasMonitorZone)
    {
        zone_hint_label_->setText(
            tr("The full frame is monitored, except in rest and ignored areas"));
        return;
    }
    zone_hint_label_->setText(enabledCount == 0
                                  ? tr("All zones are off: no alerts will be raised")
                                  : tr("Only enabled zones are monitored (%1 of %2)")
                                        .arg(enabledCount)
                                        .arg(static_cast<int>(zones_.size())));
}

}  // namespace UI
}  // namespace ZoneGuardAI
