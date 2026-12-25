#include "core/duplicates.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace ZoneGuardAI
{
namespace Core
{
namespace
{
// Overlap from which two boxes are the same person when skeletons cannot tell.
constexpr float kSameBoxIou{0.45F};

// Typical distance between the joints of two skeletons of the same person, as a
// part of the person's size. Neighbours overlapping by half are about 0.2 apart.
constexpr float kSamePoseDistance{0.1F};

constexpr float kMinJointScore{0.05F};
constexpr std::size_t kMinSharedJoints{5U};

template <typename Box>
float area(Box const& input)
{
    return std::max(0.0F, input.x2 - input.x1) * std::max(0.0F, input.y2 - input.y1);
}

template <typename Box>
float boxOverlap(Box const& lhs, Box const& rhs)
{
    float const width{std::min(lhs.x2, rhs.x2) - std::max(lhs.x1, rhs.x1)};
    float const height{std::min(lhs.y2, rhs.y2) - std::max(lhs.y1, rhs.y1)};
    float const intersection{std::max(0.0F, width) * std::max(0.0F, height)};
    float const joined{area(lhs) + area(rhs) - intersection};
    return joined > 0.0F ? intersection / joined : 0.0F;
}

bool samePerson(TrackInput const& lhs, TrackInput const& rhs)
{
    if (lhs.predicted != rhs.predicted)
    {
        return boxOverlap(lhs, rhs) > kSameBoxIou;
    }

    PoseKeypoints const& a{lhs.keypoints.keypoints};
    PoseKeypoints const& b{rhs.keypoints.keypoints};
    std::vector<float> distances{};
    for (std::size_t i{0}; i < std::min(a.size(), b.size()); ++i)
    {
        if (a[i].score > kMinJointScore && b[i].score > kMinJointScore)
        {
            distances.push_back(std::hypot(a[i].x - b[i].x, a[i].y - b[i].y));
        }
    }
    if (distances.size() < kMinSharedJoints)
    {
        return boxOverlap(lhs, rhs) > kSameBoxIou;
    }

    // The median ignores a few joints that jumped to another place.
    auto const middle{distances.begin() + static_cast<std::ptrdiff_t>(distances.size() / 2U)};
    std::nth_element(distances.begin(), middle, distances.end());
    float const size{std::sqrt(std::min(area(lhs), area(rhs)))};
    return *middle < kSamePoseDistance * size;
}
}  // namespace

std::vector<TrackInput> removeDuplicatePeople(std::vector<TrackInput> const& inputs)
{
    // Detections first, then the most certain ones.
    std::vector<TrackInput> ordered{inputs};
    std::stable_sort(
        ordered.begin(), ordered.end(), [](TrackInput const& lhs, TrackInput const& rhs) {
            return lhs.predicted != rhs.predicted ? rhs.predicted : lhs.confidence > rhs.confidence;
        });

    std::vector<TrackInput> kept{};
    for (TrackInput const& input : ordered)
    {
        if (std::none_of(kept.begin(), kept.end(), [&input](TrackInput const& other) {
                return samePerson(other, input);
            }))
        {
            kept.push_back(input);
        }
    }
    return kept;
}

void addPredictedPeople(Detections& detections, std::vector<Track> const& tracks)
{
    std::size_t const detected{detections.size()};
    for (Track const& track : tracks)
    {
        cv::Vec4f const box{track.toTlbr()};
        Detection predicted{};
        predicted.x1        = box[0];
        predicted.y1        = box[1];
        predicted.x2        = box[2];
        predicted.y2        = box[3];
        predicted.score     = 0.5F;
        predicted.predicted = true;

        auto const end{detections.begin() + static_cast<std::ptrdiff_t>(detected)};
        if (std::none_of(detections.begin(), end, [&predicted](Detection const& detection) {
                return boxOverlap(detection, predicted) > kSameBoxIou;
            }))
        {
            detections.push_back(predicted);
        }
    }
}

}  // namespace Core
}  // namespace ZoneGuardAI
