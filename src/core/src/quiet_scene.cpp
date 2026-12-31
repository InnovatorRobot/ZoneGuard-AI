#include "core/quiet_scene.h"

#include <opencv2/imgproc.hpp>

namespace ZoneGuardAI
{
namespace Core
{
namespace
{
// Small enough to be quick and to average the noise of a camera away, but a person
// who fills a tenth of the picture's height still covers several of its points.
cv::Size const kSize{160, 90};

// A point has changed when its brightness differs by more than this, of 255.
constexpr double kMinDifference{10.0};
constexpr std::int32_t kMinChangedPoints{3};

// Looks in a row without anybody. The detector searches turned copies of the picture
// to the left and to the right in turn, so this is twice each.
constexpr std::int32_t kMinEmptyLooks{4};
}  // namespace

bool QuietScene::mustLook(cv::Mat const& bgr, double elapsedMs)
{
    cv::Mat small{};
    cv::resize(bgr, small, kSize, 0.0, 0.0, cv::INTER_AREA);
    cv::cvtColor(small, current_, cv::COLOR_BGR2GRAY);
    since_look_ms_ += elapsedMs;

    has_moved_ = seen_.empty();
    if (!has_moved_)
    {
        cv::Mat difference{};
        cv::absdiff(current_, seen_, difference);
        has_moved_ = cv::countNonZero(difference > kMinDifference) >= kMinChangedPoints;
    }
    if (has_moved_)
    {
        empty_looks_ = 0;
    }
    return empty_looks_ < kMinEmptyLooks || since_look_ms_ >= kLookEveryMs;
}

void QuietScene::looked(bool nobody)
{
    seen_          = current_.clone();
    since_look_ms_ = 0.0;
    empty_looks_   = nobody ? empty_looks_ + 1 : 0;
}

}  // namespace Core
}  // namespace ZoneGuardAI
