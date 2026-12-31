#ifndef ZoneGuardAI_ENGINE_SETTINGS_STORE_H_
#define ZoneGuardAI_ENGINE_SETTINGS_STORE_H_

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/fall_filter.h"
#include "core/zone.h"
#include "engine/json.h"

namespace ZoneGuardAI
{
namespace Engine
{
/** Everything that is kept between sessions. Never holds a camera password. */
struct AppSettings
{
    std::string lastSource{"0"};  // as displayed, without secrets
    std::string lastSourceKey{"0"};
    int cooldownSeconds{5};
    bool soundEnabled{true};
    bool desktopEnabled{true};
    Core::FallSettings fall{};
    std::map<std::string, std::vector<Core::Zone>> zones{};  // by Vision::sourceKey
};

/** A zone in the form used in the settings file. */
Json zoneToJson(Core::Zone const& zone);

/** The opposite of `zoneToJson`; nothing when a part is missing or invalid. */
std::optional<Core::Zone> zoneFromJson(Json const& value);

/** Reads and writes the settings as a versioned JSON file. */
class SettingsStore
{
 public:
    /** An empty path selects the standard configuration folder of the app. */
    explicit SettingsStore(std::string const& path = {});

    /**
     * Load the settings. A missing file gives the defaults. A damaged one also
     * gives the defaults, is moved aside so nothing is lost, and sets `problem`.
     */
    AppSettings load(std::string& problem);

    /** Replace the file in one step. Returns a problem, or empty on success. */
    std::string save(AppSettings const& settings);

    std::string path() const { return path_.string(); }

 private:
    std::filesystem::path path_;
    bool may_overwrite_{true};
};

}  // namespace Engine
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_ENGINE_SETTINGS_STORE_H_
