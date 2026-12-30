#include "ui/settings_store.h"

#include <set>
#include <utility>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStringList>

namespace ZoneGuardAI
{
namespace UI
{
namespace
{
constexpr int kVersion{1};

// Same order as Core::ZoneType.
QStringList const kZoneTypes{QStringLiteral("monitor"),
                             QStringLiteral("rest"),
                             QStringLiteral("ignore"),
                             QStringLiteral("noEntry"),
                             QStringLiteral("timeLimit"),
                             QStringLiteral("absence")};

constexpr int kMinutesPerDay{24 * 60};

QString tr(char const* text)
{
    return QCoreApplication::translate("SettingsStore", text);
}

}  // namespace

QJsonObject zoneToJson(Core::Zone const& zone)
{
    QJsonArray points{};
    for (cv::Point2f const& point : zone.polygon)
    {
        points.append(QJsonArray{static_cast<double>(point.x), static_cast<double>(point.y)});
    }
    return {{QStringLiteral("id"), zone.id},
            {QStringLiteral("name"), QString::fromStdString(zone.name)},
            {QStringLiteral("type"), kZoneTypes.at(static_cast<int>(zone.type))},
            {QStringLiteral("enabled"), zone.enabled},
            {QStringLiteral("alertFrom"), zone.alertFrom},
            {QStringLiteral("alertTo"), zone.alertTo},
            {QStringLiteral("maxStaySeconds"), zone.maxStaySeconds},
            {QStringLiteral("maxAbsenceSeconds"), zone.maxAbsenceSeconds},
            {QStringLiteral("points"), points}};
}

std::optional<Core::Zone> zoneFromJson(QJsonValue const& value)
{
    QJsonObject const object{value.toObject()};
    int const type{
        static_cast<int>(kZoneTypes.indexOf(object.value(QStringLiteral("type")).toString()))};
    // Not `points{...}`: braces would wrap the array in another array.
    QJsonArray const points = object.value(QStringLiteral("points")).toArray();
    QJsonValue const enabled{object.value(QStringLiteral("enabled"))};

    Core::Zone zone{};
    zone.id   = object.value(QStringLiteral("id")).toInt();
    zone.name = object.value(QStringLiteral("name")).toString().toStdString();
    if (zone.id <= 0 || zone.name.empty() || type < 0 || !enabled.isBool() || points.size() < 3)
    {
        return std::nullopt;
    }
    zone.type    = static_cast<Core::ZoneType>(type);
    zone.enabled = enabled.toBool();
    // Older zones have no times.
    zone.alertFrom = object.value(QStringLiteral("alertFrom")).toInt(0);
    zone.alertTo   = object.value(QStringLiteral("alertTo")).toInt(0);
    zone.maxStaySeconds =
        object.value(QStringLiteral("maxStaySeconds")).toInt(zone.maxStaySeconds);
    zone.maxAbsenceSeconds =
        object.value(QStringLiteral("maxAbsenceSeconds")).toInt(zone.maxAbsenceSeconds);
    if (zone.alertFrom < 0 || zone.alertFrom >= kMinutesPerDay || zone.alertTo < 0 ||
        zone.alertTo >= kMinutesPerDay || zone.maxStaySeconds < 1 ||
        zone.maxStaySeconds > kMinutesPerDay * 60 || zone.maxAbsenceSeconds < 1 ||
        zone.maxAbsenceSeconds > 7 * kMinutesPerDay * 60)
    {
        return std::nullopt;
    }
    for (QJsonValue const& point : points)
    {
        QJsonArray const pair = point.toArray();
        double const x{pair.size() == 2 ? pair.at(0).toDouble(-1.0) : -1.0};
        double const y{pair.size() == 2 ? pair.at(1).toDouble(-1.0) : -1.0};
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
std::optional<AppSettings> settingsFromJson(QByteArray const& json)
{
    QJsonDocument const document{QJsonDocument::fromJson(json)};
    QJsonObject const root{document.object()};
    if (root.value(QStringLiteral("version")).toInt() != kVersion)
    {
        return std::nullopt;
    }

    AppSettings settings{};
    auto const number = [](QJsonObject const& object, char const* key, double fallback) {
        return object.value(QLatin1String(key)).toDouble(fallback);
    };
    settings.lastSource = root.value(QStringLiteral("lastSource")).toString(settings.lastSource);
    settings.lastSourceKey =
        root.value(QStringLiteral("lastSourceKey")).toString(settings.lastSourceKey);

    settings.darkTheme = root.value(QStringLiteral("darkTheme")).toBool(settings.darkTheme);

    QJsonObject const alerts{root.value(QStringLiteral("alerts")).toObject()};
    settings.cooldownSeconds =
        alerts.value(QStringLiteral("cooldownSeconds")).toInt(settings.cooldownSeconds);
    settings.soundEnabled = alerts.value(QStringLiteral("sound")).toBool(settings.soundEnabled);
    settings.desktopEnabled =
        alerts.value(QStringLiteral("desktop")).toBool(settings.desktopEnabled);

    QJsonObject const fall{root.value(QStringLiteral("fall")).toObject()};
    Core::FallSettings const defaults{};
    settings.fall.confirmMs    = number(fall, "confirmMs", defaults.confirmMs);
    settings.fall.lyingAlertMs = number(fall, "lyingAlertMs", defaults.lyingAlertMs);
    settings.fall.minFallConfidence =
        static_cast<float>(number(fall, "minFallScore", defaults.minFallConfidence));
    settings.fall.minLyingConfidence =
        static_cast<float>(number(fall, "minLyingScore", defaults.minLyingConfidence));

    QJsonValue const zones{root.value(QStringLiteral("zones"))};
    if (!zones.isObject())
    {
        return std::nullopt;
    }
    QJsonObject const sources{zones.toObject()};
    for (auto it = sources.begin(); it != sources.end(); ++it)
    {
        if (!it.value().isArray())
        {
            return std::nullopt;
        }
        std::set<int> ids{};
        std::vector<Core::Zone>& list{settings.zones[it.key()]};
        for (QJsonValue const& value : it.value().toArray())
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

QByteArray settingsToJson(AppSettings const& settings)
{
    QJsonObject sources{};
    for (auto const& [key, zones] : settings.zones)
    {
        QJsonArray list{};
        for (Core::Zone const& zone : zones)
        {
            list.append(zoneToJson(zone));
        }
        sources.insert(key, list);
    }

    QJsonObject const alerts{{QStringLiteral("cooldownSeconds"), settings.cooldownSeconds},
                             {QStringLiteral("sound"), settings.soundEnabled},
                             {QStringLiteral("desktop"), settings.desktopEnabled}};
    QJsonObject const fall{
        {QStringLiteral("confirmMs"), settings.fall.confirmMs},
        {QStringLiteral("lyingAlertMs"), settings.fall.lyingAlertMs},
        {QStringLiteral("minFallScore"), static_cast<double>(settings.fall.minFallConfidence)},
        {QStringLiteral("minLyingScore"), static_cast<double>(settings.fall.minLyingConfidence)}};
    return QJsonDocument{QJsonObject{{QStringLiteral("version"), kVersion},
                                     {QStringLiteral("lastSource"), settings.lastSource},
                                     {QStringLiteral("lastSourceKey"), settings.lastSourceKey},
                                     {QStringLiteral("darkTheme"), settings.darkTheme},
                                     {QStringLiteral("alerts"), alerts},
                                     {QStringLiteral("fall"), fall},
                                     {QStringLiteral("zones"), sources}}}
        .toJson();
}
}  // namespace

SettingsStore::SettingsStore(QString path) : path_{std::move(path)}
{
    if (path_.isEmpty())
    {
        path_ = QDir{QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)}.filePath(
            QStringLiteral("settings.json"));
    }
}

AppSettings SettingsStore::load(QString& problem)
{
    problem.clear();
    may_overwrite_ = true;
    QFile file{path_};
    if (!file.exists())
    {
        return {};
    }
    if (file.open(QIODevice::ReadOnly))
    {
        if (std::optional<AppSettings> settings{settingsFromJson(file.readAll())})
        {
            return *settings;
        }
        file.close();
    }

    QString const lost{
        tr("The saved zones and settings could not be read, so the defaults are used and the "
           "full frame is monitored.")};
    QString const aside{path_ + QStringLiteral(".damaged")};
    QFile::remove(aside);  // left from an earlier time
    if (QFile::rename(path_, aside))
    {
        problem = lost + QLatin1Char(' ') + tr("The old file was kept as %1").arg(aside);
    }
    else
    {
        may_overwrite_ = false;
        problem = lost + QLatin1Char(' ') + tr("Changes will not be saved. File: %1").arg(path_);
    }
    return {};
}

QString SettingsStore::save(AppSettings const& settings)
{
    if (!may_overwrite_)
    {
        return tr("The settings cannot be saved to %1").arg(path_);
    }

    QDir{}.mkpath(QFileInfo{path_}.absolutePath());
    QSaveFile file{path_};
    QByteArray const json{settingsToJson(settings)};
    if (!file.open(QIODevice::WriteOnly) || file.write(json) != json.size() || !file.commit())
    {
        return tr("The settings cannot be saved to %1: %2").arg(path_, file.errorString());
    }
    return {};
}

}  // namespace UI
}  // namespace ZoneGuardAI
