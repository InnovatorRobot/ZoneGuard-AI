#include "ui/alert_notifier.h"

#include <QApplication>
#include <QStringList>
#include <QStyle>
#include <QSystemTrayIcon>
#ifdef ZONEGUARD_HAS_MULTIMEDIA
#include <QSoundEffect>
#include <QUrl>
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QAudioDevice>
#include <QMediaDevices>
#else
#include <QAudioDeviceInfo>
#endif
#endif

// Resources in a static library must be registered explicitly, and the macro
// only works outside a namespace.
static void registerAlarmResource()
{
    Q_INIT_RESOURCE(alarm);
}

namespace ZoneGuardAI
{
namespace UI
{
namespace
{
constexpr int kAlarmRepeats{3};
constexpr int kMessageMs{15000};

#ifdef ZONEGUARD_HAS_MULTIMEDIA
bool hasAudioOutput()
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return !QMediaDevices::defaultAudioOutput().isNull();
#else
    return !QAudioDeviceInfo::defaultOutputDevice().isNull();
#endif
}
#endif
}  // namespace

AlertNotifier::AlertNotifier(QObject* parent) : QObject(parent)
{
    registerAlarmResource();
#ifdef ZONEGUARD_HAS_MULTIMEDIA
    alarm_ = new QSoundEffect(this);
    alarm_->setSource(QUrl(QStringLiteral("qrc:/alarm.wav")));
    alarm_->setLoopCount(kAlarmRepeats);
    alarm_->setVolume(1.0F);
#endif

    if (QSystemTrayIcon::isSystemTrayAvailable())
    {
        tray_ = new QSystemTrayIcon(
            QApplication::style()->standardIcon(QStyle::SP_MessageBoxWarning),
            this);
        tray_->setToolTip(QApplication::applicationName());
        connect(tray_, &QSystemTrayIcon::messageClicked, this, &AlertNotifier::activated);
        connect(tray_, &QSystemTrayIcon::activated, this, [this] { emit activated(); });
        tray_->show();
    }
}

void AlertNotifier::setSoundEnabled(bool enabled)
{
    sound_enabled_ = enabled;
    if (!enabled)
    {
        stopSound();
    }
}

void AlertNotifier::stopSound()
{
#ifdef ZONEGUARD_HAS_MULTIMEDIA
    alarm_->stop();
#endif
}

void AlertNotifier::notify(QString const& title, QString const& text)
{
    if (sound_enabled_)
    {
#ifdef ZONEGUARD_HAS_MULTIMEDIA
        alarm_->play();
#else
        QApplication::beep();
#endif
    }
    if (desktop_enabled_ && tray_ != nullptr)
    {
        tray_->showMessage(title, text, QSystemTrayIcon::Critical, kMessageMs);
    }
}

QString AlertNotifier::problem() const
{
    QStringList problems{};
    if (sound_enabled_)
    {
#ifdef ZONEGUARD_HAS_MULTIMEDIA
        if (!hasAudioOutput() || alarm_->status() == QSoundEffect::Error)
        {
            problems << tr("No sound: no audio output found");
        }
#else
        problems << tr("Sound: system beep only (no Qt Multimedia)");
#endif
    }
    if (desktop_enabled_ && tray_ == nullptr)
    {
        problems << tr("No desktop notifications: no system tray");
    }
    return problems.join(QLatin1Char('\n'));
}

}  // namespace UI
}  // namespace ZoneGuardAI
