#ifndef ZoneGuardAI_CORE_TURNED_H_
#define ZoneGuardAI_CORE_TURNED_H_

#include <algorithm>

#include <opencv2/core.hpp>

#include "core/types.h"

namespace ZoneGuardAI
{
namespace Core
{
// The models learned mostly from upright people. Somebody who lies is found better when
// the whole picture is turned by a quarter, so that they seem to stand.

enum class Side
{
    Upright,
    Clockwise,
    Counterclockwise
};

/** The picture, turned. The upright one is not copied. */
inline cv::Mat turned(cv::Mat const& picture, Side side)
{
    if (side == Side::Upright)
    {
        return picture;
    }
    cv::Mat result{};
    cv::rotate(picture,
               result,
               side == Side::Clockwise ? cv::ROTATE_90_CLOCKWISE : cv::ROTATE_90_COUNTERCLOCKWISE);
    return result;
}

/** Where a place in a picture of `size` is in the turned one. */
inline cv::Point2f turned(cv::Point2f const& place, cv::Size const& size, Side side)
{
    switch (side)
    {
        case Side::Clockwise:
            return {static_cast<float>(size.height) - place.y, place.x};
        case Side::Counterclockwise:
            return {place.y, static_cast<float>(size.width) - place.x};
        case Side::Upright:
            break;
    }
    return place;
}

/** The opposite: where a place in the turned picture is in the original of `size`. */
inline cv::Point2f turnedBack(cv::Point2f const& place, cv::Size const& size, Side side)
{
    switch (side)
    {
        case Side::Clockwise:
            return {place.y, static_cast<float>(size.height) - place.x};
        case Side::Counterclockwise:
            return {static_cast<float>(size.width) - place.y, place.x};
        case Side::Upright:
            break;
    }
    return place;
}

/** `box` with its corners moved by `move`, one of the two functions above. */
template <typename Move>
Detection movedBox(Detection const& box, Move const& move)
{
    cv::Point2f const a{move(cv::Point2f{box.x1, box.y1})};
    cv::Point2f const b{move(cv::Point2f{box.x2, box.y2})};
    Detection result{box};
    result.x1 = std::min(a.x, b.x);
    result.y1 = std::min(a.y, b.y);
    result.x2 = std::max(a.x, b.x);
    result.y2 = std::max(a.y, b.y);
    return result;
}

}  // namespace Core
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_CORE_TURNED_H_
