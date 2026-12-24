#ifndef ZoneGuardAI_CORE_ZONE_H_
#define ZoneGuardAI_CORE_ZONE_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <opencv2/opencv.hpp>

namespace ZoneGuardAI
{
namespace Core
{
enum class ZoneType
{
    Monitor,  // falls and long lying raise alerts
    Rest,     // bed or sofa: lying down is normal, falls still raise alerts
    Ignore    // nothing raises alerts here
};

/**
 * A monitoring region of interest (ROI).
 *
 * The polygon is stored in normalized coordinates (each component in [0, 1])
 * so a zone is resolution-independent and follows the video when the frame
 * size changes.
 */
struct Zone
{
    std::string name{};
    std::vector<cv::Point2f> polygon{};  // normalized [0, 1] vertices
    bool enabled{true};
    ZoneType type{ZoneType::Monitor};
    // Unique among the zones of a source, from 1; 0 stands for the full frame.
    std::int32_t id{0};

    /** True when a normalized point lies inside (or on) the polygon. */
    bool containsNormalized(cv::Point2f normalizedPoint) const;
};

enum class PolygonProblem
{
    None,
    TooFewPoints,
    LinesCross,  // "inside" would be ambiguous
    TooSmall     // less than 0.1 % of the frame, too small for anybody to be in
};

/** Why a normalized polygon cannot be used as a zone. */
PolygonProblem findProblem(std::vector<cv::Point2f> const& polygon);

/**
 * Holds the configured monitoring zones and answers containment queries.
 *
 * Qt-free; geometry uses OpenCV so the vision core stays reusable. The UI owns
 * the zone definitions and pushes them to the pipeline; the pipeline copies a
 * `ZoneMonitor` snapshot per frame for lock-free evaluation.
 */
class ZoneMonitor
{
 public:
    struct Area
    {
        std::int32_t zoneId{0};  // 0: the full frame
        std::string name{};
    };

    struct Coverage
    {
        std::vector<Area> areas{};  // areas that raise alerts here
        bool lyingIsNormal{false};
    };

    void setZones(std::vector<Zone> zones);
    std::vector<Zone> const& zones() const { return zones_; }

    bool empty() const { return zones_.empty(); }

    /**
     * Indices of every enabled zone containing the pixel point, in list order.
     * Empty when the point is outside all enabled zones.
     */
    std::vector<std::size_t> zonesAt(cv::Point2f pixelPoint, cv::Size frameSize) const;

    /**
     * What applies at the pixel point. An ignore zone overrides every other
     * zone and a rest zone makes lying down normal, also inside a larger monitor
     * zone. Without any monitor zone the rest of the frame is monitored as
     * `kFullFrameName`; with one, even if disabled, only zones are monitored.
     */
    Coverage coverageAt(cv::Point2f pixelPoint, cv::Size frameSize) const;

    static constexpr char const* kFullFrameName{"Full frame"};

 private:
    std::vector<Zone> zones_{};
};

}  // namespace Core
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_CORE_ZONE_H_
