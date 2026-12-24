#ifndef ZoneGuardAI_UI_ALERT_NOTIFIER_H_
#define ZoneGuardAI_UI_ALERT_NOTIFIER_H_

#include <QObject>
#include <QString>

class QSoundEffect;
class QSystemTrayIcon;

namespace ZoneGuardAI
{
namespace UI
{
/**
 * Makes alerts noticeable when nobody is looking at the window: plays an alarm
 * sound and shows a desktop notification. Lives on the UI thread.
 */
class AlertNotifier : public QObject
{
    Q_OBJECT

 public:
    explicit AlertNotifier(QObject* parent = nullptr);

    void setSoundEnabled(bool enabled);
    void setDesktopEnabled(bool enabled) { desktop_enabled_ = enabled; }

    /** Notify through every enabled channel. */
    void notify(QString const& title, QString const& text);

    /** Silence the alarm that is playing now. */
    void stopSound();

    /** Why an enabled channel cannot reach the user, or empty when all is well. */
    QString problem() const;

 signals:
    /** The user clicked the desktop notification or the tray icon. */
    void activated();

 private:
    QSoundEffect* alarm_{nullptr};
    QSystemTrayIcon* tray_{nullptr};
    bool sound_enabled_{true};
    bool desktop_enabled_{true};
};

}  // namespace UI
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_UI_ALERT_NOTIFIER_H_
