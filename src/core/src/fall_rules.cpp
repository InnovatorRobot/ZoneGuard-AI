#include "core/fall_rules.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <utility>

namespace ZoneGuardAI
{
namespace Core
{
namespace
{
// In torsos: how far the shoulders must have dropped, and within which time.
constexpr float kMinDrop{1.1F};
constexpr double kDropMs{2500.0};

// In torsos: how far the ankles of a flat body can be below the shoulders, and how far
// when the direction of the back does not matter any more.
constexpr float kFlat{1.0F};
constexpr float kVeryFlat{0.3F};

// How far the back leans, in degrees from upright. Lying needs more than a fall: it
// has no drop that supports it.
constexpr float kFallLean{30.0F};
constexpr float kLyingLean{50.0F};

// The torso looks shorter when somebody bends towards the camera. The usual length is
// one that is only exceeded in a fifth of this time.
constexpr double kTorsoMs{4000.0};
constexpr double kTorsoShare{0.8};
constexpr float kMinTorso{0.03F};  // part of the picture height

// Somebody who falls often gets a new number. It continues the person who vanished
// at most this long ago and this many torsos away.
constexpr double kVanishedMs{1500.0};
constexpr float kNear{3.0F};

// The joints of a pose, see kJointsPerPose.
constexpr std::size_t kShoulders{1U};
constexpr std::size_t kHips{7U};
constexpr std::size_t kAnkles{11U};

// Between the left and the right one.
cv::Point2f middleOf(Pose const& pose, std::size_t left)
{
    PoseKeypoint const& a{pose.keypoints[left]};
    PoseKeypoint const& b{pose.keypoints[left + 1U]};
    return {(a.x + b.x) * 0.5F, (a.y + b.y) * 0.5F};
}

cv::Point2f middleOf(cv::Vec4f const& box)
{
    return {(box[0] + box[2]) * 0.5F, (box[1] + box[3]) * 0.5F};
}
}  // namespace

std::vector<ActionKind> FallRules::update(std::vector<Person> const& people,
                                          double timeMs,
                                          std::int32_t frameHeight)
{
    for (auto it = pasts_.begin(); it != pasts_.end();)
    {
        bool const isOld{timeMs - it->second.moments.back().timeMs > kVanishedMs};
        it = isOld ? pasts_.erase(it) : std::next(it);
    }

    // First everybody already known, so that nobody in view counts as vanished.
    float const minTorso{static_cast<float>(frameHeight) * kMinTorso};
    std::vector<ActionKind> kinds(people.size(), ActionKind::Other);
    for (bool const isKnown : {true, false})
    {
        for (std::size_t i{0U}; i < people.size(); ++i)
        {
            Person const& person{people[i]};
            if (person.pose.keypoints.size() < kJointsPerPose)
            {
                continue;
            }
            auto const it = pasts_.find(person.trackId);
            bool const isDone{it != pasts_.end() && it->second.moments.back().timeMs == timeMs};
            if (isDone || (it != pasts_.end()) != isKnown)
            {
                continue;
            }
            if (!isKnown)
            {
                continueVanished(person, timeMs, minTorso);
            }

            Past& past{pasts_[person.trackId]};
            cv::Point2f const shoulders{middleOf(person.pose, kShoulders)};
            cv::Point2f const torso{middleOf(person.pose, kHips) - shoulders};
            past.middle = middleOf(person.box);
            past.moments.push_back({timeMs, shoulders.y, std::hypot(torso.x, torso.y)});
            while (timeMs - past.moments.front().timeMs > kTorsoMs)
            {
                past.moments.pop_front();
            }
            kinds[i] = judge(past, person.pose, minTorso);
        }
    }
    return kinds;
}

void FallRules::continueVanished(Person const& person, double timeMs, float minTorso)
{
    cv::Point2f const middle{middleOf(person.box)};
    auto nearest = pasts_.end();
    float nearestDistance{0.0F};
    for (auto it = pasts_.begin(); it != pasts_.end(); ++it)
    {
        cv::Point2f const offset{it->second.middle - middle};
        float const distance{std::hypot(offset.x, offset.y)};
        if (it->second.moments.back().timeMs < timeMs &&
            distance < kNear * usualTorso(it->second, minTorso) &&
            (nearest == pasts_.end() || distance < nearestDistance))
        {
            nearest         = it;
            nearestDistance = distance;
        }
    }
    if (nearest != pasts_.end())
    {
        auto node  = pasts_.extract(nearest);
        node.key() = person.trackId;
        pasts_.insert(std::move(node));
    }
}

float FallRules::usualTorso(Past const& past, float minTorso)
{
    std::vector<float> lengths{};
    for (Moment const& moment : past.moments)
    {
        lengths.push_back(moment.torso);
    }
    auto const at = lengths.begin() + static_cast<std::ptrdiff_t>(
                                          kTorsoShare * static_cast<double>(lengths.size() - 1U));
    std::nth_element(lengths.begin(), at, lengths.end());
    return std::max(*at, minTorso);
}

ActionKind FallRules::judge(Past const& past, Pose const& pose, float minTorso)
{
    std::deque<Moment> const& moments{past.moments};
    // The middle one of three, because a joint can jump to another place for a moment.
    auto const shouldersAt = [&](std::size_t i) {
        if (i < 2U)
        {
            return moments[i].shoulders;
        }
        float const a{moments[i - 2U].shoulders};
        float const b{moments[i - 1U].shoulders};
        float const c{moments[i].shoulders};
        return std::max(std::min(a, b), std::min(std::max(a, b), c));
    };

    float const torso{usualTorso(past, minTorso)};
    float const now{shouldersAt(moments.size() - 1U)};
    float const ankles{(middleOf(pose, kAnkles).y - now) / torso};
    cv::Point2f const back{middleOf(pose, kHips) - middleOf(pose, kShoulders)};
    float const lean{std::atan2(std::abs(back.x), back.y) * 180.0F / static_cast<float>(CV_PI)};
    auto const isFlat = [&](float minLean) {
        return ankles < kFlat && (lean > minLean || ankles < kVeryFlat);
    };

    if (isFlat(kFallLean))
    {
        float highest{now};
        for (std::size_t i{0U}; i < moments.size(); ++i)
        {
            if (moments.back().timeMs - moments[i].timeMs <= kDropMs)
            {
                highest = std::min(highest, shouldersAt(i));
            }
        }
        if (now - highest >= kMinDrop * torso)
        {
            return ActionKind::Fall;
        }
    }
    return isFlat(kLyingLean) ? ActionKind::Lying : ActionKind::Other;
}

}  // namespace Core
}  // namespace ZoneGuardAI
