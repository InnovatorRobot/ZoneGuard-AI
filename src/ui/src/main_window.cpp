#include "ui/main_window.h"

#include <algorithm>

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMetaObject>
#include <QPixmap>
#include <QProcessEnvironment>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStatusBar>
#include <QStringList>
#include <QStyle>
#include <QTabBar>
#include <QTabWidget>
#include <QTime>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <opencv2/opencv.hpp>

#include "core/pipeline.h"
#include "ui/alert_item_delegate.h"
#include "ui/alert_notifier.h"
#include "ui/theme.h"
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

constexpr int kMargin{16};
constexpr int kControlHeight{32};

/** Relative to the system font, so the user's font size still counts. */
void scaleFont(QWidget& widget, double factor)
{
    QFont font{widget.font()};
    font.setPointSizeF(font.pointSizeF() * factor);
    widget.setFont(font);
}

QLabel* mutedLabel(QString const& text)
{
    auto* const label{new QLabel(text)};
    label->setProperty("role", "muted");
    label->setWordWrap(true);
    return label;
}

QLabel* headingLabel(QString const& text)
{
    auto* const label{new QLabel(text)};
    label->setProperty("role", "heading");
    scaleFont(*label, 1.1);
    return label;
}

/** Add a row whose label is centred on the field. */
void addField(QFormLayout& form, QString const& text, QWidget* field)
{
    form.addRow(text, field);
    if (QWidget* const label{form.labelForField(field)}; label != nullptr)
    {
        label->setMinimumHeight(kControlHeight);
    }
}

/** Set a property that the style sheet selects on. */
void setStyleProperty(QWidget& widget, char const* name, QVariant const& value)
{
    if (widget.property(name) != value)
    {
        widget.setProperty(name, value);
        widget.style()->unpolish(&widget);
        widget.style()->polish(&widget);
    }
}

/** A swatch in the colour in which the zone is drawn on the video. */
QIcon zoneIcon(Core::ZoneType type)
{
    QPixmap pixmap{14, 14};
    pixmap.fill(VideoWidget::zoneColor(type));
    return QIcon{pixmap};
}
}  // namespace

MainWindow::MainWindow(QString const& settingsPath, QWidget* parent) :
    QMainWindow(parent), store_{settingsPath}
{
    setWindowTitle(tr("ZoneGuard-AI"));

    auto* const central{new QWidget(this)};
    auto* const root{new QVBoxLayout(central)};
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    root->addWidget(buildHeader());

    auto* const body{new QHBoxLayout{}};
    body->setSpacing(0);
    body->addWidget(buildVideoArea(), /*stretch=*/1);
    body->addWidget(buildPanel());
    root->addLayout(body, /*stretch=*/1);
    setCentralWidget(central);

    status_label_ = std::make_unique<QLabel>(tr("Ready"));
    fps_label_    = std::make_unique<QLabel>(tr("FPS: --"));
    statusBar()->addWidget(status_label_.get(), /*stretch=*/1);
    statusBar()->addPermanentWidget(fps_label_.get());

    // --- Processing pipeline (own worker thread) ---
    pipeline_ = std::make_unique<Pipeline>();
    models_ready_ = pipeline_->loadModels(resolveModelsDir().toStdString());
    if (pipeline_->modelProblems().empty())
    {
        status_label_->setText(tr("Models loaded"));
    }
    else
    {
        QStringList problems{};
        for (auto const& [path, reason] : pipeline_->modelProblems())
        {
            problems << QString::fromStdString(path + ": " +
                                               (reason.empty() ? "The file is missing" : reason));
        }
        missing_models_ =
            (models_ready_ ? tr("Falls are not recognised. "
                                "Only zones with a rule of their own raise alerts.")
                           : tr("Fall detection is unavailable.")) +
            tr(" These models cannot be used:\n%1\n"
               "Add the right files, or set ZONEGUARD_MODELS_DIR to their folder, then restart.")
                .arg(problems.join(QLatin1Char('\n')));
        updateBanner();
        start_stop_button_->setEnabled(models_ready_);
        status_label_->setText(tr("Not monitoring: models missing or wrong"));
    }

    pipeline_->setFrameCallback([this](cv::Mat const& bgrFrame,
                                       std::vector<std::int32_t> const& alarmZoneIds) {
        cv::Mat const frameCopy{bgrFrame.clone()};
        QMetaObject::invokeMethod(
            this,
            [this, frameCopy, alarmZoneIds] {
                if (running_)  // else processed after the user pressed Stop
                {
                    video_->setFrame(toQImage(frameCopy), alarmZoneIds);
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
        QString const action{tr(Core::describe(alert.type))};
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
    connect(edit_zone_button_, &QPushButton::clicked, this, &MainWindow::onEditZone);
    connect(undo_point_button_, &QPushButton::clicked, video_.get(), &VideoWidget::undo);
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
    connect(acknowledge_button_, &QPushButton::clicked, this, &MainWindow::onAcknowledge);
    connect(undo_delete_button_, &QPushButton::clicked, this, &MainWindow::onUndoDelete);
    connect(video_.get(), &VideoWidget::editFinished, this, &MainWindow::onFinishZone);
    connect(video_.get(), &VideoWidget::editCancelled, this, &MainWindow::onCancelZone);
    connect(theme_combo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        useTheme();
        scheduleSave();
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
    connect(video_.get(), &VideoWidget::editPointsChanged, this, [this] {
        finish_zone_button_->setEnabled(video_->editPoints().size() >= 3);
        undo_point_button_->setEnabled(video_->canUndo());
    });

    save_timer_ = new QTimer(this);
    save_timer_->setSingleShot(true);
    save_timer_->setInterval(500);
    connect(save_timer_, &QTimer::timeout, this, &MainWindow::saveNow);

    setEditingZones(false);
    updateAlertList();
    applySettings(store_.load(settings_problem_));
    updateBanner();

    useTheme();
    updateStatus();
    resize(1200, 760);
}

QWidget* MainWindow::buildHeader()
{
    auto* const header{new QFrame(this)};
    header->setObjectName(QStringLiteral("header"));
    auto* const layout{new QHBoxLayout(header)};
    layout->setContentsMargins(kMargin, 10, kMargin, 10);
    layout->setSpacing(10);

    auto* const title{new QLabel(tr("ZoneGuard-AI"), header)};
    title->setObjectName(QStringLiteral("appTitle"));
    scaleFont(*title, 1.25);

    status_pill_ = new QLabel(header);
    status_pill_->setObjectName(QStringLiteral("statusPill"));

    source_edit_ = std::make_unique<QLineEdit>();
    source_edit_->setObjectName(QStringLiteral("source"));
    source_edit_->setPlaceholderText(tr("Camera number, video file or stream address"));
    source_edit_->setAccessibleName(tr("Video source"));
    source_edit_->setToolTip(tr("Camera index (e.g. 0), a video file path, or an RTSP/HTTP URL"));
    source_edit_->setMinimumWidth(160);
    auto* const source_label{new QLabel(tr("&Source"), header)};
    source_label->setBuddy(source_edit_.get());
    source_label->setProperty("role", "muted");

    browse_button_ = std::make_unique<QPushButton>(tr("Browse..."));
    browse_button_->setToolTip(tr("Pick a video file"));
    start_stop_button_ = std::make_unique<QPushButton>(tr("Start"));
    start_stop_button_->setObjectName(QStringLiteral("startStop"));
    start_stop_button_->setProperty("role", "primary");
    start_stop_button_->setMinimumWidth(100);

    layout->addWidget(title);
    layout->addSpacing(6);
    layout->addWidget(status_pill_);
    layout->addSpacing(16);
    layout->addWidget(source_label);
    layout->addWidget(source_edit_.get(), /*stretch=*/1);
    layout->addWidget(browse_button_.get());
    layout->addWidget(start_stop_button_.get());
    return header;
}

QWidget* MainWindow::buildVideoArea()
{
    auto* const area{new QWidget(this)};
    auto* const layout{new QVBoxLayout(area)};
    layout->setContentsMargins(kMargin, kMargin, kMargin, kMargin);
    layout->setSpacing(12);

    // Stays until somebody confirms having seen it.
    alert_bar_ = new QFrame(area);
    alert_bar_->setObjectName(QStringLiteral("alertBar"));
    auto* const alert_layout{new QHBoxLayout(alert_bar_)};
    alert_layout->setContentsMargins(16, 12, 12, 12);
    auto* const alert_texts{new QVBoxLayout{}};
    alert_texts->setSpacing(2);
    alert_title_ = new QLabel(alert_bar_);
    alert_title_->setObjectName(QStringLiteral("alertTitle"));
    alert_title_->setProperty("role", "heading");
    alert_title_->setTextFormat(Qt::PlainText);
    scaleFont(*alert_title_, 1.4);
    alert_detail_ = new QLabel(alert_bar_);
    alert_detail_->setTextFormat(Qt::PlainText);
    alert_texts->addWidget(alert_title_);
    alert_texts->addWidget(alert_detail_);
    acknowledge_button_ = new QPushButton(tr("Acknowledge"), alert_bar_);
    acknowledge_button_->setToolTip(tr("Stop the alarm sound and hide this message"));
    alert_layout->addLayout(alert_texts, /*stretch=*/1);
    alert_layout->addWidget(acknowledge_button_);
    alert_bar_->hide();

    problem_banner_ = new QLabel(area);
    problem_banner_->setObjectName(QStringLiteral("problemBanner"));
    problem_banner_->setTextFormat(Qt::PlainText);
    problem_banner_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    problem_banner_->setWordWrap(true);
    problem_banner_->hide();

    video_ = std::make_unique<VideoWidget>();

    layout->addWidget(alert_bar_);
    layout->addWidget(problem_banner_);
    layout->addWidget(video_.get(), /*stretch=*/1);
    return area;
}

QWidget* MainWindow::buildPanel()
{
    auto* const panel{new QFrame(this)};
    panel->setObjectName(QStringLiteral("panel"));
    panel->setFixedWidth(qMax(340, fontMetrics().averageCharWidth() * 52));
    auto* const layout{new QVBoxLayout(panel)};
    layout->setContentsMargins(0, 6, 0, 0);

    tabs_ = new QTabWidget(panel);
    tabs_->setObjectName(QStringLiteral("tabs"));
    tabs_->tabBar()->setDrawBase(false);
    tabs_->tabBar()->setExpanding(true);
    tabs_->addTab(buildAlertsPage(), tr("Alerts"));
    tabs_->addTab(buildZonesPage(), tr("Zones"));
    tabs_->addTab(buildSettingsPage(), tr("Settings"));
    layout->addWidget(tabs_);
    return panel;
}

QWidget* MainWindow::buildAlertsPage()
{
    auto* const page{new QWidget(this)};
    auto* const layout{new QVBoxLayout(page)};
    layout->setContentsMargins(kMargin, kMargin, kMargin, kMargin);
    layout->setSpacing(12);

    no_alerts_label_ =
        mutedLabel(tr("No alerts yet.\nFalls and people on the ground appear here."));
    no_alerts_label_->setAlignment(Qt::AlignCenter);
    alerts_list_ = new QListWidget(page);
    alerts_list_->setObjectName(QStringLiteral("alertList"));
    alerts_list_->setAccessibleName(tr("Alerts, newest first"));
    alerts_list_->setItemDelegate(new AlertItemDelegate(alerts_list_));
    alerts_list_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    alerts_list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    clear_alerts_button_ = new QPushButton(tr("Clear list"), page);

    layout->addWidget(no_alerts_label_, /*stretch=*/1);
    layout->addWidget(alerts_list_, /*stretch=*/1);
    layout->addWidget(clear_alerts_button_);
    return page;
}

QWidget* MainWindow::buildZonesPage()
{
    auto* const page{new QWidget(this)};
    auto* const layout{new QVBoxLayout(page)};
    layout->setContentsMargins(kMargin, kMargin, kMargin, kMargin);
    layout->setSpacing(12);

    zone_hint_label_ = mutedLabel({});
    zone_hint_label_->setObjectName(QStringLiteral("zoneHint"));

    zone_list_ = new QListWidget(page);
    zone_list_->setObjectName(QStringLiteral("zoneList"));
    zone_list_->setAccessibleName(tr("Zones"));
    zone_list_->setToolTip(tr("Toggle the checkbox to enable/disable a zone"));

    draw_zone_button_ = new QPushButton(tr("Add zone"), page);
    draw_zone_button_->setProperty("role", "primary");
    finish_zone_button_ = new QPushButton(tr("Finish"), page);
    finish_zone_button_->setProperty("role", "primary");
    undo_point_button_  = new QPushButton(tr("Undo"), page);
    cancel_zone_button_ = new QPushButton(tr("Cancel"), page);
    auto* const draw_layout{new QHBoxLayout{}};
    draw_layout->addWidget(draw_zone_button_);
    draw_layout->addWidget(finish_zone_button_);
    draw_layout->addWidget(undo_point_button_);
    draw_layout->addWidget(cancel_zone_button_);

    zone_name_edit_ = new QLineEdit(page);
    zone_name_edit_->setObjectName(QStringLiteral("zoneName"));
    zone_name_edit_->setPlaceholderText(tr("Select a zone"));
    zone_name_edit_->setMaxLength(40);
    // Same order as Core::ZoneType.
    zone_type_combo_ = new QComboBox(page);
    zone_type_combo_->setObjectName(QStringLiteral("zoneType"));
    zone_type_combo_->setMinimumHeight(kControlHeight);
    zone_type_combo_->addItems({tr("Monitor"), tr("Rest area (bed, sofa)"), tr("Ignore"), tr("No entry"), tr("Time limit"), tr("Nobody seen")});
    zone_type_hint_label_ = mutedLabel({});
    auto* const details{new QFormLayout{}};
    details->setVerticalSpacing(10);
    details->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    zone_type_combo_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    addField(*details, tr("&Name"), zone_name_edit_);
    addField(*details, tr("&Type"), zone_type_combo_);

    edit_zone_button_ = new QPushButton(tr("Edit shape"), page);
    edit_zone_button_->setToolTip(tr("Move, add or remove points on the video"));
    delete_zone_button_ = new QPushButton(tr("Delete"), page);
    delete_zone_button_->setProperty("role", "danger");
    undo_delete_button_ = new QPushButton(tr("Undo delete"), page);
    undo_delete_button_->hide();
    auto* const delete_layout{new QHBoxLayout{}};
    delete_layout->addWidget(edit_zone_button_);
    delete_layout->addWidget(delete_zone_button_);
    delete_layout->addWidget(undo_delete_button_);
    delete_layout->addStretch();

    layout->addWidget(zone_hint_label_);
    layout->addLayout(draw_layout);
    layout->addWidget(zone_list_, /*stretch=*/1);
    layout->addWidget(headingLabel(tr("Selected zone")));
    layout->addLayout(details);
    layout->addWidget(zone_type_hint_label_);
    layout->addLayout(delete_layout);
    return page;
}

QWidget* MainWindow::buildSettingsPage()
{
    auto* const scroll{new QScrollArea(this)};
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* const page{new QWidget(scroll)};
    page->setObjectName(QStringLiteral("settingsPage"));
    auto* const layout{new QVBoxLayout(page)};
    layout->setContentsMargins(kMargin, kMargin, kMargin, kMargin);
    layout->setSpacing(10);

    QFormLayout* form{nullptr};
    auto const add_section = [&](QString const& title, QString const& description) {
        if (form != nullptr)
        {
            layout->addSpacing(12);
        }
        layout->addWidget(headingLabel(title));
        if (!description.isEmpty())
        {
            layout->addWidget(mutedLabel(description));
        }
        form = new QFormLayout{};
        form->setVerticalSpacing(8);
        layout->addLayout(form);
    };
    auto const add_spin = [&](auto* spin,
                              QString const& label,
                              QString const& suffix,
                              auto minimum,
                              auto maximum,
                              auto value) {
        spin->setRange(minimum, maximum);
        spin->setValue(value);
        spin->setSuffix(suffix);
        spin->setMinimumHeight(kControlHeight);
        // Scrolling the page must not change a value under the mouse.
        spin->setFocusPolicy(Qt::StrongFocus);
        spin->installEventFilter(this);
        addField(*form, label, spin);
        return spin;
    };
    QString const seconds{tr(" s")};
    QString const percent{tr(" %")};
    Core::FallSettings const defaults{};

    add_section(tr("Alerts"), {});
    cooldown_spin_ =
        add_spin(new QSpinBox(page), tr("Repeat at most every"), seconds, 0, 600, 5);
    notifier_      = new AlertNotifier(this);
    sound_check_   = new QCheckBox(tr("Alarm sound"), page);
    desktop_check_ = new QCheckBox(tr("Desktop notification"), page);
    sound_check_->setChecked(true);
    desktop_check_->setChecked(true);
    test_alert_button_   = new QPushButton(tr("Send test alert"), page);
    notifier_hint_label_ = mutedLabel({});
    notifier_hint_label_->setObjectName(QStringLiteral("notifierHint"));
    layout->addWidget(sound_check_);
    layout->addWidget(desktop_check_);
    layout->addWidget(notifier_hint_label_);
    layout->addWidget(test_alert_button_);
    updateNotifierHint();

    add_section(tr("Fall detection"),
                tr("A longer time to confirm gives fewer false alarms but slower alerts."));
    confirm_time_spin_ = new QDoubleSpinBox(page);
    confirm_time_spin_->setObjectName(QStringLiteral("confirmTime"));
    confirm_time_spin_->setDecimals(1);
    confirm_time_spin_->setSingleStep(0.1);
    add_spin(confirm_time_spin_,
             tr("Time to confirm a fall"),
             seconds,
             0.0,
             5.0,
             defaults.confirmMs / 1000.0);
    lying_time_spin_ = add_spin(new QSpinBox(page),
                                tr("Alert after lying for"),
                                seconds,
                                1,
                                3600,
                                qRound(defaults.lyingAlertMs / 1000.0));
    lying_time_spin_->setObjectName(QStringLiteral("lyingTime"));

    add_section(tr("Advanced"),
                tr("Predictions below these scores are ignored. Real falls can score under "
                   "10 %, so higher values may miss them."));
    fall_confidence_spin_  = add_spin(new QSpinBox(page),
                                     tr("Lowest score for a fall"),
                                     percent,
                                     1,
                                     100,
                                     qRound(defaults.minFallConfidence * 100.0F));
    lying_confidence_spin_ = add_spin(new QSpinBox(page),
                                      tr("Lowest score for lying down"),
                                      percent,
                                      1,
                                      100,
                                      qRound(defaults.minLyingConfidence * 100.0F));

    add_section(tr("Appearance"), {});
    theme_combo_ = new QComboBox(page);
    theme_combo_->setObjectName(QStringLiteral("theme"));
    theme_combo_->setMinimumHeight(kControlHeight);
    theme_combo_->addItems({tr("Dark"), tr("Light")});
    addField(*form, tr("Theme"), theme_combo_);

    layout->addStretch();
    scroll->setWidget(page);
    return scroll;
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::Wheel)
    {
        auto const* const widget{qobject_cast<QWidget*>(watched)};
        if (widget != nullptr && !widget->hasFocus())
        {
            event->ignore();  // let the page scroll instead
            return true;
        }
    }
    return QMainWindow::eventFilter(watched, event);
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
    connecting_ = true;
    start_stop_button_->setText(tr("Cancel"));
    updateStatus();
    status_label_->setText(tr("Connecting to %1...").arg(shown_source));
    source_->start(source_text);
}

void MainWindow::onSourceStarted()
{
    connecting_ = false;
    start_stop_button_->setText(tr("Stop"));
    updateStatus();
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
    addAlert(tr("Camera offline"), tr("Nobody is being monitored"));
}

void MainWindow::onReconnected(qint64 outageMs)
{
    // After a short gap the same people are still there, so keep their history:
    // the gap may have been in the middle of a fall.
    constexpr qint64 kKeepTracksMs{5000};
    if (outageMs > kKeepTracksMs)
    {
        pipeline_->resetAfterOutage(outageMs);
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
         {missing_models_, model_problem_, camera_problem_, speed_problem_, settings_problem_, save_problem_})
    {
        if (!problem.isEmpty())
        {
            problems << problem;
        }
    }
    problem_banner_->setText(problems.join(QLatin1Char('\n')));
    problem_banner_->setVisible(!problems.isEmpty());
    setStyleProperty(*problem_banner_,
                     "critical",
                     !missing_models_.isEmpty() || !model_problem_.isEmpty() ||
                         !camera_problem_.isEmpty());
    updateStatus();
}

void MainWindow::updateStatus()
{
    bool const zonesOff{!zones_.empty() && std::none_of(zones_.begin(),
                                                        zones_.end(),
                                                        [](Core::Zone const& zone) {
                                                            return zone.enabled;
                                                        })};
    // A shape and words as well as a colour, for people who see colours differently.
    QString text{};
    char const* state{"idle"};
    // These zones work without the action model, falls are not recognised.
    bool const zonesOnly{!missing_models_.isEmpty() && models_ready_ &&
                         std::any_of(zones_.begin(), zones_.end(), [](Core::Zone const& zone) {
                             return zone.enabled && (zone.type == Core::ZoneType::NoEntry ||
                                                     zone.type == Core::ZoneType::TimeLimit ||
                                                     zone.type == Core::ZoneType::Absence);
                         })};
    if ((!missing_models_.isEmpty() && !zonesOnly) || !model_problem_.isEmpty() ||
        !camera_problem_.isEmpty())
    {
        text  = tr("\u25B2 Not monitoring");
        state = "problem";
    }
    else if (!running_)
    {
        text = tr("\u25A0 Stopped");
    }
    else if (connecting_)
    {
        text  = tr("\u25CB Connecting");
        state = "busy";
    }
    else if (zonesOff)
    {
        text  = tr("\u25B2 All zones off");
        state = "warning";
    }
    else if (!speed_problem_.isEmpty())
    {
        text  = tr("\u25B2 Monitoring, slow video");
        state = "warning";
    }
    else
    {
        text  = zonesOnly ? tr("\u25B2 Watching zones only") : tr("\u25CF Monitoring");
        state = zonesOnly ? "warning" : "ok";
    }
    status_pill_->setText(text);
    setStyleProperty(*status_pill_, "state", state);
}

void MainWindow::useTheme()
{
    applyTheme(*qApp, theme_combo_->currentIndex() == 0 ? Theme::dark() : Theme::light());
}

void MainWindow::onAcknowledge()
{
    notifier_->stopSound();
    unseen_alerts_ = 0;
    alert_bar_->hide();
}

void MainWindow::onTestAlert()
{
    addAlert(tr("Test alert"), tr("Nothing happened, this is only a test"));
}

void MainWindow::updateNotifierHint()
{
    QString const problem{notifier_->problem()};
    notifier_hint_label_->setText(problem);
    notifier_hint_label_->setVisible(!problem.isEmpty());
}

void MainWindow::onAlert(QString const& zoneName, QString const& action, std::int32_t trackId)
{
    status_label_->setText(
        tr("ALERT: %1 (person %2) in %3").arg(action).arg(trackId).arg(zoneName));
    addAlert(action, tr("%1, person %2").arg(zoneName).arg(trackId));
}

void MainWindow::addAlert(QString const& title, QString const& detail)
{
    notifier_->notify(title, detail);
    updateNotifierHint();

    QString const time{QLocale{}.toString(QTime::currentTime(), QStringLiteral("HH:mm:ss"))};
    QString const line{tr("%1 - %2").arg(time, detail)};
    auto* const item{new QListWidgetItem(title)};
    item->setData(AlertItemDelegate::kDetailRole, line);
    item->setData(Qt::AccessibleTextRole, title + QStringLiteral(", ") + line);
    alerts_list_->insertItem(0, item);
    while (alerts_list_->count() > 200)
    {
        delete alerts_list_->takeItem(alerts_list_->count() - 1);
    }
    updateAlertList();

    ++unseen_alerts_;
    alert_title_->setText(QStringLiteral("\u25B2 ") + title);
    alert_detail_->setText(
        unseen_alerts_ == 1
            ? line
            : tr("%1 (%2 alerts not acknowledged)").arg(line).arg(unseen_alerts_));
    alert_bar_->show();
}

void MainWindow::updateAlertList()
{
    int const count{alerts_list_->count()};
    alerts_list_->setVisible(count > 0);
    no_alerts_label_->setVisible(count == 0);
    clear_alerts_button_->setEnabled(count > 0);
    tabs_->setTabText(0, count == 0 ? tr("Alerts") : tr("Alerts (%1)").arg(count));
}

void MainWindow::onDrawZone()
{
    if (!video_->hasFrame())
    {
        status_label_->setText(tr("Start a video first, then draw the zone on it"));
        return;
    }
    edited_zone_id_ = 0;
    video_->startDrawing();
    setEditingZones(true);
}

void MainWindow::onEditZone()
{
    int const row{zone_list_->currentRow()};
    if (row < 0 || row >= static_cast<int>(zones_.size()))
    {
        return;
    }
    if (!video_->hasFrame())
    {
        status_label_->setText(tr("Start a video first, then edit the zone on it"));
        return;
    }
    Core::Zone const& zone{zones_[static_cast<std::size_t>(row)]};
    edited_zone_id_ = zone.id;
    video_->startEditing(zone);
    setEditingZones(true);
}

void MainWindow::onFinishZone()
{
    std::vector<cv::Point2f> polygon{video_->editPolygon()};
    Core::PolygonProblem const problem{Core::findProblem(polygon)};
    if (problem != Core::PolygonProblem::None)
    {
        status_label_->setText(VideoWidget::describe(problem));
        return;
    }

    auto const edited{std::find_if(zones_.begin(), zones_.end(), [this](Core::Zone const& zone) {
        return zone.id == edited_zone_id_;
    })};
    int row{static_cast<int>(edited - zones_.begin())};
    if (edited != zones_.end())
    {
        edited->polygon = std::move(polygon);
        status_label_->setText(tr("Changed %1").arg(QString::fromStdString(edited->name)));
    }
    else
    {
        Core::Zone zone{};
        zone.id      = next_zone_id_++;
        zone.name    = freeZoneName().toStdString();
        zone.polygon = std::move(polygon);
        zones_.push_back(std::move(zone));
        row = static_cast<int>(zones_.size()) - 1;
        status_label_->setText(tr("Added zone (%1 total)").arg(static_cast<int>(zones_.size())));
    }
    stopEditingZones();
    onZonesChanged();
    refreshZoneList();
    zone_list_->setCurrentRow(row);
}

void MainWindow::onCancelZone()
{
    stopEditingZones();
    status_label_->setText(tr("Cancelled, the zones have not changed"));
}

void MainWindow::stopEditingZones()
{
    video_->stopEditing();
    setEditingZones(false);
}

void MainWindow::onDeleteZone()
{
    int const row{zone_list_->currentRow()};
    if (row < 0 || row >= static_cast<int>(zones_.size()))
    {
        return;
    }
    deleted_zone_ = {row, zones_[static_cast<std::size_t>(row)]};
    zones_.erase(zones_.begin() + row);
    onZonesChanged();
    refreshZoneList();
    undo_delete_button_->show();
    status_label_->setText(tr("Deleted zone (%1 left)").arg(static_cast<int>(zones_.size())));
}

void MainWindow::onUndoDelete()
{
    auto [row, zone]{std::move(deleted_zone_)};
    undo_delete_button_->hide();
    if (isZoneNameTaken(zones_, QString::fromStdString(zone.name)))
    {
        zone.name = freeZoneName().toStdString();
    }
    row = std::min(row, static_cast<int>(zones_.size()));
    zones_.insert(zones_.begin() + row, std::move(zone));
    onZonesChanged();
    refreshZoneList();
    zone_list_->setCurrentRow(row);
}

QString MainWindow::freeZoneName() const
{
    int number{1};
    while (isZoneNameTaken(zones_, tr("Zone %1").arg(number)))
    {
        ++number;
    }
    return tr("Zone %1").arg(number);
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
    video_->setZones(zones_);
    settings_.zones[settings_.lastSourceKey] = zones_;
    scheduleSave();
}

void MainWindow::useZonesOf(QString const& sourceKey)
{
    if (sourceKey != settings_.lastSourceKey)
    {
        // The picture and a half-drawn zone belong to the previous source.
        video_->clear();
        stopEditingZones();
    }
    settings_.lastSourceKey = sourceKey;
    auto const saved{settings_.zones.find(sourceKey)};
    zones_ = (saved != settings_.zones.end()) ? saved->second : std::vector<Core::Zone>{};
    for (Core::Zone const& zone : zones_)
    {
        next_zone_id_ = std::max(next_zone_id_, zone.id + 1);
    }
    pipeline_->setZones(zones_);
    video_->setZones(zones_);
    undo_delete_button_->hide();  // it belongs to the previous source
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
    theme_combo_->setCurrentIndex(settings.darkTheme ? 0 : 1);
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
    settings_.darkTheme       = theme_combo_->currentIndex() == 0;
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
    edit_zone_button_->setEnabled(selected && !editing_zones_);
    delete_zone_button_->setEnabled(selected && !editing_zones_);
    QString hint{};
    if (selected)
    {
        switch (zones_[static_cast<std::size_t>(row)].type)
        {
            case Core::ZoneType::Monitor:
                hint = tr("Falls and long lying raise alerts.");
                break;
            case Core::ZoneType::Rest:
                hint = tr("Lying down is normal here. Falls still raise alerts.");
                break;
            case Core::ZoneType::Ignore:
                hint = tr("Nothing raises alerts here, not even falls.");
                break;
            case Core::ZoneType::Absence:
                hint = tr("Nobody seen here for %1 h raises an alert, and so do falls. The "
                          "new app can change the time and the hours of the day.")
                           .arg(zones_[static_cast<std::size_t>(row)].maxAbsenceSeconds / 3600.0,
                                0,
                                'g',
                                3);
                break;
            case Core::ZoneType::TimeLimit:
                hint = tr("Staying longer than %1 min raises an alert, and so do falls. The "
                          "new app can change the time.")
                           .arg(std::max(
                               1,
                               zones_[static_cast<std::size_t>(row)].maxStaySeconds / 60));
                break;
            case Core::ZoneType::NoEntry:
            {
                Core::Zone const& zone{zones_[static_cast<std::size_t>(row)]};
                auto const clock = [](std::int32_t minute) {
                    return QTime{minute / 60, minute % 60}.toString(QStringLiteral("HH:mm"));
                };
                hint = tr("Entering raises an alert, and so do falls.");
                if (zone.alertFrom != zone.alertTo)
                {
                    hint += tr(" Entering only from %1 to %2; the new app can change that.")
                                .arg(clock(zone.alertFrom), clock(zone.alertTo));
                }
                break;
            }
        }
    }
    zone_type_hint_label_->setText(hint);
    zone_type_combo_->setCurrentIndex(
        selected ? static_cast<int>(zones_[static_cast<std::size_t>(row)].type) : -1);
}

void MainWindow::onClearAlerts()
{
    alerts_list_->clear();
    updateAlertList();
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
    running_    = running;
    connecting_ = false;
    if (!running)
    {
        video_->setStill();  // it stays, so that zones can be drawn on it
        camera_problem_.clear();
        speed_problem_.clear();
        updateBanner();
    }
    start_stop_button_->setText(running ? tr("Stop") : tr("Start"));
    setStyleProperty(*start_stop_button_, "role", running ? "" : "primary");
    updateStatus();
    source_edit_->setEnabled(!running);
    browse_button_->setEnabled(!running);
}

void MainWindow::setEditingZones(bool editing)
{
    editing_zones_ = editing;
    draw_zone_button_->setEnabled(!editing);
    draw_zone_button_->setVisible(!editing);
    finish_zone_button_->setVisible(editing);
    undo_point_button_->setVisible(editing);
    cancel_zone_button_->setVisible(editing);
    undo_delete_button_->setEnabled(!editing);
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
        else if (zone.type == Core::ZoneType::NoEntry)
        {
            label = tr("%1 (no entry)").arg(label);
        }
        else if (zone.type == Core::ZoneType::TimeLimit)
        {
            label = tr("%1 (time limit)").arg(label);
        }
        else if (zone.type == Core::ZoneType::Absence)
        {
            label = tr("%1 (nobody seen)").arg(label);
        }
        auto* item{new QListWidgetItem(zoneIcon(zone.type), label, zone_list_)};
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(zone.enabled ? Qt::Checked : Qt::Unchecked);
    }
    zone_list_->setCurrentRow(std::min(row, static_cast<int>(zones_.size()) - 1));
    updateZoneDetails();
    updateZoneHint();
}

void MainWindow::updateZoneHint()
{
    updateStatus();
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
