#ifndef ZoneGuardAI_CORE_FALL_RULES_H_
#define ZoneGuardAI_CORE_FALL_RULES_H_

#include <cstdint>
#include <deque>
#include <map>
#include <vector>

#include <opencv2/core.hpp>

#include "core/types.h"

namespace ZoneGuardAI
{
namespace Core
{
/**
 * Recognises falls and lying from the joints of a person, with rules instead of a
 * trained model. All lengths are measured in torsos (shoulders to hips), so the
 * distance to the camera does not matter:
 *
 *   - flat: the ankles are less than one torso below the shoulders, and the back is
 *     not upright. People who sit on the floor are low as well, but upright.
 *   - fall: flat, and the shoulders were at least 1.1 torsos higher a moment ago.
 *     Sitting down or going to bed stays below that.
 *
 * docs/falls.md says how the limits were found and how well they work.
 *
 * Not thread-safe; used by the pipeline worker only.
 */
class FallRules
{
 public:
    struct Person
    {
        std::int32_t trackId{0};
        cv::Vec4f box{};  // x1, y1, x2, y2
        Pose pose{};      // 13 joints and the neck
    };

    /** Tell where everybody in view is at `timeMs`. Returns one answer per person. */
    std::vector<ActionKind> update(std::vector<Person> const& people,
                                   double timeMs,
                                   std::int32_t frameHeight);

 private:
    struct Moment
    {
        double timeMs{0.0};
        float shoulders{0.0F};  // height in the picture, downwards
        float torso{0.0F};
    };

    struct Past
    {
        std::deque<Moment> moments{};
        cv::Point2f middle{};
    };

    void continueVanished(Person const& person, double timeMs, float minTorso);
    static float usualTorso(Past const& past, float minTorso);
    static ActionKind judge(Past const& past, Pose const& pose, float minTorso);

    std::map<std::int32_t, Past> pasts_{};  // by track id
};

}  // namespace Core
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_CORE_FALL_RULES_H_
