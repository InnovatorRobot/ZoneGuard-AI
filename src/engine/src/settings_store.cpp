#include "engine/settings_store.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <set>
#include <system_error>
#include <utility>

#include <fcntl.h>
#include <unistd.h>

namespace ZoneGuardAI
{
namespace Engine
{
namespace
{
namespace fs = std::filesystem;

constexpr int kVersion{1};

// Same order as Core::ZoneType.
constexpr std::array<char const*, 6> kZoneTypes{
    "monitor", "rest", "ignore", "noEntry", "timeLimit", "absence"};

constexpr int kMinutesPerDay{24 * 60};

/** The settings file of the first camera. */
fs::path usualPath()
{
    char const* const config{std::getenv("XDG_CONFIG_HOME")};
    char const* const home{std::getenv("HOME")};
    // A relative folder is not allowed there and would depend on where it was started.
    fs::path const folder{config != nullptr && *config == '/' ? fs::path{config}
                                                              : fs::path{home ? home : ""} / ".config"};
    return folder / "ZoneGuard-AI" / "settings.json";
}

/** Writes the whole file, down to the disk. */
std::error_code write(fs::path const& path, std::string const& content)
{
    auto const failure = [] { return std::error_code{errno, std::generic_category()}; };
    int const file{::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600)};
    if (file < 0)
    {
        return failure();
    }
    std::error_code problem{};
    std::size_t sent{0};
    while (sent < content.size() && !problem)
    {
        ssize_t const count{::write(file, content.data() + sent, content.size() - sent)};
        if (count >= 0)
        {
            sent += static_cast<std::size_t>(count);
        }
        else if (errno != EINTR)
        {
            problem = failure();
        }
    }
    if (!problem && ::fsync(file) != 0)
    {
        problem = failure();
    }
    if (::close(file) != 0 && !problem)
    {
        problem = failure();
    }
    return problem;
}
}  // namespace

Json zoneToJson(Core::Zone const& zone)
{
    Json points = Json::array();
    for (cv::Point2f const& point : zone.polygon)
    {
        points.push_back(Json::array({point.x, point.y}));
    }
    return {{"id", zone.id},
            {"name", zone.name},
            {"type", kZoneTypes.at(static_cast<std::size_t>(zone.type))},
            {"enabled", zone.enabled},
            {"alertFrom", zone.alertFrom},
            {"alertTo", zone.alertTo},
            {"maxStaySeconds", zone.maxStaySeconds},
            {"maxAbsenceSeconds", zone.maxAbsenceSeconds},
            {"points", points}};
}

std::optional<Core::Zone> zoneFromJson(Json const& value)
{
    auto const type{std::find(kZoneTypes.begin(), kZoneTypes.end(), textIn(value, "type"))};
    Json const points = part(value, "points");

    Core::Zone zone{};
    zone.id   = wholeIn(value, "id", 0);
    zone.name = textIn(value, "name");
    if (zone.id <= 0 || zone.name.empty() || type == kZoneTypes.end() ||
        !part(value, "enabled").is_boolean() || !points.is_array() || points.size() < 3)
    {
        return std::nullopt;
    }
    zone.type    = static_cast<Core::ZoneType>(std::distance(kZoneTypes.begin(), type));
    zone.enabled = boolIn(value, "enabled", true);
    // Older zones have no times.
    zone.alertFrom         = wholeIn(value, "alertFrom", 0);
    zone.alertTo           = wholeIn(value, "alertTo", 0);
    zone.maxStaySeconds    = wholeIn(value, "maxStaySeconds", zone.maxStaySeconds);
    zone.maxAbsenceSeconds = wholeIn(value, "maxAbsenceSeconds", zone.maxAbsenceSeconds);
    if (zone.alertFrom < 0 || zone.alertFrom >= kMinutesPerDay || zone.alertTo < 0 ||
        zone.alertTo >= kMinutesPerDay || zone.maxStaySeconds < 1 ||
        zone.maxStaySeconds > kMinutesPerDay * 60 || zone.maxAbsenceSeconds < 1 ||
        zone.maxAbsenceSeconds > 7 * kMinutesPerDay * 60)
    {
        return std::nullopt;
    }
    for (Json const& point : points)
    {
        if (!point.is_array() || point.size() != 2 || !point[0].is_number() || !point[1].is_number())
        {
            return std::nullopt;
        }
        double const x{point[0].get<double>()};
        double const y{point[1].get<double>()};
        if (x < 0.0 || x > 1.0 || y < 0.0 || y > 1.0)
        {
            return std::nullopt;
        }
        zone.polygon.emplace_back(static_cast<float>(x), static_cast<float>(y));
    }
    return zone;
}

namespace
{
// One bad zone rejects the whole file: silently dropping it could leave an area
// unmonitored, while the defaults monitor the full frame.
std::optional<AppSettings> settingsFromJson(std::string const& text)
{
    Json const root  = parseJson(text);
    Json const zones = part(root, "zones");
    if (wholeIn(root, "version", 0) != kVersion || !zones.is_object())
    {
        return std::nullopt;
    }

    AppSettings settings{};
    settings.lastSource    = textIn(root, "lastSource", settings.lastSource);
    settings.lastSourceKey = textIn(root, "lastSourceKey", settings.lastSourceKey);

    Json const alerts        = part(root, "alerts");
    settings.cooldownSeconds = wholeIn(alerts, "cooldownSeconds", settings.cooldownSeconds);
    settings.soundEnabled    = boolIn(alerts, "sound", settings.soundEnabled);
    settings.desktopEnabled  = boolIn(alerts, "desktop", settings.desktopEnabled);

    Json const fall            = part(root, "fall");
    settings.fall.confirmMs    = numberIn(fall, "confirmMs", settings.fall.confirmMs);
    settings.fall.lyingAlertMs = numberIn(fall, "lyingAlertMs", settings.fall.lyingAlertMs);

    for (auto const& [source, saved] : zones.items())
    {
        if (!saved.is_array())
        {
            return std::nullopt;
        }
        std::set<int> ids{};
        std::vector<Core::Zone>& list{settings.zones[source]};
        for (Json const& value : saved)
        {
            std::optional<Core::Zone> zone{zoneFromJson(value)};
            if (!zone || !ids.insert(zone->id).second)
            {
                return std::nullopt;
            }
            list.push_back(std::move(*zone));
        }
    }
    return settings;
}

std::string settingsToJson(AppSettings const& settings)
{
    Json sources = Json::object();
    for (auto const& [key, zones] : settings.zones)
    {
        Json list = Json::array();
        for (Core::Zone const& zone : zones)
        {
            list.push_back(zoneToJson(zone));
        }
        sources[key] = list;
    }
    Json const root = {{"version", kVersion},
                       {"lastSource", settings.lastSource},
                       {"lastSourceKey", settings.lastSourceKey},
                       {"alerts",
                        {{"cooldownSeconds", settings.cooldownSeconds},
                         {"sound", settings.soundEnabled},
                         {"desktop", settings.desktopEnabled}}},
                       {"fall",
                        {{"confirmMs", settings.fall.confirmMs},
                         {"lyingAlertMs", settings.fall.lyingAlertMs}}},
                       {"zones", sources}};
    return toText(root, 4) + "\n";
}
}  // namespace

SettingsStore::SettingsStore(std::string const& path) : path_{path.empty() ? usualPath() : fs::path{path}}
{}

AppSettings SettingsStore::load(std::string& problem)
{
    problem.clear();
    may_overwrite_ = true;
    std::error_code error{};
    if (fs::status(path_, error).type() == fs::file_type::not_found)
    {
        return {};
    }
    if (std::ifstream file{path_, std::ios::binary})
    {
        std::string const text{std::istreambuf_iterator<char>{file}, {}};
        if (std::optional<AppSettings> settings{settingsFromJson(text)})
        {
            return *settings;
        }
    }

    std::string const lost{
        "The saved zones and settings could not be read, so the defaults are used and the full "
        "frame is monitored. "};
    fs::path const aside{path_.string() + ".damaged"};
    fs::rename(path_, aside, error);  // replaces one left from an earlier time
    if (!error)
    {
        problem = lost + "The old file was kept as " + aside.string();
    }
    else
    {
        may_overwrite_ = false;
        problem        = lost + "Changes will not be saved. File: " + path_.string();
    }
    return {};
}

std::string SettingsStore::save(AppSettings const& settings)
{
    std::string const failed{"The settings cannot be saved to " + path_.string()};
    if (!may_overwrite_)
    {
        return failed;
    }

    std::error_code error{};
    fs::create_directories(path_.parent_path(), error);
    // If the file is a link, the link stays.
    fs::path const real{fs::weakly_canonical(path_, error)};
    fs::path const target{error ? path_ : real};
    fs::path const fresh{target.string() + ".new"};
    error = write(fresh, settingsToJson(settings));
    if (!error)
    {
        fs::rename(fresh, target, error);
    }
    if (error)
    {
        std::error_code ignored{};
        fs::remove(fresh, ignored);
        return failed + ": " + error.message();
    }
    return {};
}

}  // namespace Engine
}  // namespace ZoneGuardAI
