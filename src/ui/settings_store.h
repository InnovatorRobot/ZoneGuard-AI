#ifndef ZoneGuardAI_UI_SETTINGS_STORE_H_
#define ZoneGuardAI_UI_SETTINGS_STORE_H_

#include <map>
#include <optional>
#include <vector>

#include <QJsonObject>
#include <QJsonValue>
#include <QString>

#include "core/fall_filter.h"
#include "core/zone.h"

namespace ZoneGuardAI
{
namespace UI
{
/** Everything that is kept between sessions. Never holds a camera password. */
struct AppSettings
{
    QString lastSource{QStringLiteral("0")};  // as displayed, without secrets
    QString lastSourceKey{QStringLiteral("0")};
    int cooldownSeconds{5};
    bool soundEnabled{true};
    bool desktopEnabled{true};
    bool darkTheme{true};
    Core::FallSettings fall{};
    std::map<QString, std::vector<Core::Zone>> zones{};  // by Vision::sourceKey
};

/** A zone in the form used in the settings file. */
QJsonObject zoneToJson(Core::Zone const& zone);

/** The opposite of `zoneToJson`; nothing when a part is missing or invalid. */
std::optional<Core::Zone> zoneFromJson(QJsonValue const& value);

/** Reads and writes the settings as a versioned JSON file. */
class SettingsStore
{
 public:
    /** An empty path selects the standard configuration folder of the app. */
    explicit SettingsStore(QString path = {});

    /**
     * Load the settings. A missing file gives the defaults. A damaged one also
     * gives the defaults, is moved aside so nothing is lost, and sets `problem`.
     */
    AppSettings load(QString& problem);

    /** Replace the file in one step. Returns a problem, or empty on success. */
    QString save(AppSettings const& settings);

    QString const& path() const { return path_; }

 private:
    QString path_;
    bool may_overwrite_{true};
};

}  // namespace UI
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_UI_SETTINGS_STORE_H_
