#ifndef ZoneGuardAI_CORE_ZONE_H_
#define ZoneGuardAI_CORE_ZONE_H_

#include <cstddef>
#include <string>
#include <vector>

#include <opencv2/opencv.hpp>

namespace ZoneGuardAI
{
namespace Core
{
/**
 * A monitoring region of interest (ROI).
 *
 * The polygon is stored in normalized coordinates (each component in [0, 1])
 * so a zone is resolution-independent and follows the video when the frame
 * size changes. Helpers convert to pixel space and answer containment queries.
 */
struct Zone
{
    std::string name{};
    std::vector<cv::Point2f> polygon{};  // normalized [0, 1] vertices
    bool enabled{true};

    /** Polygon mapped to pixel coordinates for a given frame size. */
    std::vector<cv::Point> toPixelPolygon(cv::Size frameSize) const;

    /** True when a normalized point lies inside (or on) the polygon. */
    bool containsNormalized(cv::Point2f normalizedPoint) const;
};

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
    void setZones(std::vector<Zone> zones);
    std::vector<Zone> const& zones() const { return zones_; }

    bool empty() const { return zones_.empty(); }

    /**
     * Indices of every enabled zone containing the pixel point, in list order.
     * Empty when the point is outside all enabled zones.
     */
    std::vector<std::size_t> zonesAt(cv::Point2f pixelPoint, cv::Size frameSize) const;

    /**
     * Names of the areas being monitored at the pixel point. With no zones
     * configured the whole frame is monitored, so this returns `kFullFrameName`.
     * If zones exist but none matches (or all are disabled), it is empty.
     */
    std::vector<std::string> monitoredAreasAt(cv::Point2f pixelPoint, cv::Size frameSize) const;

    static constexpr char const* kFullFrameName{"Full frame"};

 private:
    std::vector<Zone> zones_{};
};

}  // namespace Core
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_CORE_ZONE_H_
