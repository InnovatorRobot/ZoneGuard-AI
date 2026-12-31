#ifndef ZoneGuardAI_CORE_QUIET_SCENE_H_
#define ZoneGuardAI_CORE_QUIET_SCENE_H_

#include <cstdint>

#include <opencv2/core.hpp>

namespace ZoneGuardAI
{
namespace Core
{
/**
 * Decides when the detector does not have to look at a picture: nobody was there and
 * nothing has moved since. An empty room then leaves the processor to other cameras.
 *
 * It still looks twice a second, in case something moved that differs too little from
 * its background. Any other doubt, such as changing light, also means looking.
 */
class QuietScene
{
 public:
    static constexpr double kLookEveryMs{500.0};

    /** Whether to look at this picture, `elapsedMs` after the last one. */
    bool mustLook(cv::Mat const& bgr, double elapsedMs);

    /** What the look at the last picture showed. `nobody` only if that is certain. */
    void looked(bool nobody);

 private:
    cv::Mat current_{};  // small and grey
    cv::Mat seen_{};     // the picture of the last look
    bool has_moved_{true};
    double since_look_ms_{0.0};
    std::int32_t empty_looks_{0};
};

}  // namespace Core
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_CORE_QUIET_SCENE_H_
