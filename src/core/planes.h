#ifndef ZoneGuardAI_CORE_PLANES_H_
#define ZoneGuardAI_CORE_PLANES_H_

#include <cstddef>
#include <vector>

#include <opencv2/core.hpp>

namespace ZoneGuardAI
{
namespace Core
{
/** Turns a CV_32FC3 picture into one plane per colour, as the models expect it. */
inline std::vector<float> toPlanes(cv::Mat const& picture)
{
    std::size_t const pixels{picture.total()};
    std::vector<float> planes(3U * pixels);
    std::vector<cv::Mat> channels{};
    for (std::size_t i{0U}; i < 3U; ++i)
    {
        channels.emplace_back(picture.size(), CV_32FC1, planes.data() + i * pixels);
    }
    cv::split(picture, channels);
    return planes;
}

}  // namespace Core
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_CORE_PLANES_H_
