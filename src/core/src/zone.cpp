#include "core/zone.h"

#include <algorithm>
#include <cstddef>
#include <utility>

namespace ZoneGuardAI
{
namespace Core
{
namespace
{
constexpr double kMinArea{0.001};

/** Positive when a, b, c turn one way, negative the other way, 0 on a line. */
double turn(cv::Point2d a, cv::Point2d b, cv::Point2d c)
{
    return (b - a).cross(c - a);
}

/** Whether c, known to be on the line through a and b, lies between them. */
bool isBetween(cv::Point2d a, cv::Point2d b, cv::Point2d c)
{
    return (c - a).dot(c - b) <= 0.0;
}

/** Whether the lines a-b and c-d cross or touch. */
bool linesMeet(cv::Point2d a, cv::Point2d b, cv::Point2d c, cv::Point2d d)
{
    double const c_side{turn(a, b, c)};
    double const d_side{turn(a, b, d)};
    double const a_side{turn(c, d, a)};
    double const b_side{turn(c, d, b)};
    if (((c_side > 0.0 && d_side < 0.0) || (c_side < 0.0 && d_side > 0.0)) &&
        ((a_side > 0.0 && b_side < 0.0) || (a_side < 0.0 && b_side > 0.0)))
    {
        return true;
    }
    return (c_side == 0.0 && isBetween(a, b, c)) || (d_side == 0.0 && isBetween(a, b, d)) ||
           (a_side == 0.0 && isBetween(c, d, a)) || (b_side == 0.0 && isBetween(c, d, b));
}
}  // namespace

PolygonProblem findProblem(std::vector<cv::Point2f> const& polygon)
{
    std::size_t const count{polygon.size()};
    if (count < 3U)
    {
        return PolygonProblem::TooFewPoints;
    }
    // Lines that share a point always meet, so only the others are compared.
    for (std::size_t i{0}; i < count; ++i)
    {
        for (std::size_t j{i + 2U}; j < count; ++j)
        {
            bool const sharePoint{(j + 1U) % count == i};
            if (!sharePoint && linesMeet(polygon[i],
                                         polygon[i + 1U],
                                         polygon[j],
                                         polygon[(j + 1U) % count]))
            {
                return PolygonProblem::LinesCross;
            }
        }
    }
    return cv::contourArea(polygon) < kMinArea ? PolygonProblem::TooSmall : PolygonProblem::None;
}

bool Zone::containsNormalized(cv::Point2f normalizedPoint) const
{
    if (polygon.size() < 3U)
    {
        return false;
    }
    return cv::pointPolygonTest(polygon, normalizedPoint, false) >= 0.0;
}

bool Zone::isActiveAt(std::int32_t minuteOfDay) const
{
    if (alertFrom == alertTo)
    {
        return true;
    }
    bool const afterStart{minuteOfDay >= alertFrom};
    bool const beforeEnd{minuteOfDay < alertTo};
    return alertFrom < alertTo ? afterStart && beforeEnd : afterStart || beforeEnd;
}

bool Zone::forbidsEntryAt(std::int32_t minuteOfDay) const
{
    return type == ZoneType::NoEntry && isActiveAt(minuteOfDay);
}

void ZoneMonitor::setZones(std::vector<Zone> zones)
{
    zones_ = std::move(zones);
}

std::vector<std::size_t> ZoneMonitor::zonesAt(cv::Point2f pixelPoint, cv::Size frameSize) const
{
    std::vector<std::size_t> matches{};
    if (frameSize.width <= 0 || frameSize.height <= 0)
    {
        return matches;
    }

    cv::Point2f const normalizedPoint{pixelPoint.x / static_cast<float>(frameSize.width),
                                      pixelPoint.y / static_cast<float>(frameSize.height)};

    for (std::size_t i{0}; i < zones_.size(); ++i)
    {
        if (zones_[i].enabled && zones_[i].containsNormalized(normalizedPoint))
        {
            matches.push_back(i);
        }
    }
    return matches;
}

ZoneMonitor::Coverage ZoneMonitor::coverageAt(cv::Point2f pixelPoint, cv::Size frameSize) const
{
    Coverage coverage{};
    for (std::size_t const index : zonesAt(pixelPoint, frameSize))
    {
        Zone const& zone{zones_[index]};
        if (zone.type == ZoneType::Ignore)
        {
            return {{}, true};
        }
        coverage.lyingIsNormal = coverage.lyingIsNormal || zone.type == ZoneType::Rest;
        coverage.areas.push_back({zone.id, zone.name, 0.0});
    }

    bool const hasMonitorZone{std::any_of(zones_.begin(), zones_.end(), [](Zone const& zone) {
        return zone.type == ZoneType::Monitor;
    })};
    if (coverage.areas.empty() && !hasMonitorZone)
    {
        coverage.areas.push_back({0, kFullFrameName, 0.0});
    }
    return coverage;
}

std::vector<ZoneMonitor::Area> ZoneMonitor::forbiddenAt(cv::Point2f feet,
                                                        cv::Size frameSize,
                                                        std::int32_t minuteOfDay) const
{
    std::vector<Area> areas{};
    for (std::size_t const index : zonesAt(feet, frameSize))
    {
        Zone const& zone{zones_[index]};
        if (zone.type == ZoneType::Ignore)
        {
            return {};
        }
        if (zone.forbidsEntryAt(minuteOfDay))
        {
            areas.push_back({zone.id, zone.name, 0.0});
        }
    }
    return areas;
}

std::vector<ZoneMonitor::Area> ZoneMonitor::limitedAt(cv::Point2f feet, cv::Size frameSize) const
{
    std::vector<Area> areas{};
    for (std::size_t const index : zonesAt(feet, frameSize))
    {
        Zone const& zone{zones_[index]};
        if (zone.type == ZoneType::Ignore)
        {
            return {};
        }
        if (zone.type == ZoneType::TimeLimit)
        {
            areas.push_back({zone.id, zone.name, zone.maxStaySeconds * 1000.0});
        }
    }
    return areas;
}

}  // namespace Core
}  // namespace ZoneGuardAI
