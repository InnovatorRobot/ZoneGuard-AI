#ifndef ZoneGuardAI_CORE_TYPES_H_
#define ZoneGuardAI_CORE_TYPES_H_

#include <vector>

namespace ZoneGuardAI
{
namespace Core
{
/**
 * A single person detection in original-frame pixel coordinates.
 *
 * Box is top-left / bottom-right (tlbr). `score` is the combined
 * objectness * class confidence used for ranking and thresholding.
 */
struct Detection
{
    float x1{0.0F};
    float y1{0.0F};
    float x2{0.0F};
    float y2{0.0F};
    float score{0.0F};
    // True for a box predicted by the tracker, false for a real detection.
    bool predicted{false};
    // The detector is not sure. It may be a known person in a difficult pose, but is not
    // enough to take something for a new one.
    bool doubtful{false};

    float width() const { return x2 - x1; }
    float height() const { return y2 - y1; }
};

using Detections = std::vector<Detection>;

struct PoseKeypoint
{
    float x{0.0F};
    float y{0.0F};
    float score{0.0F};
};

using PoseKeypoints = std::vector<PoseKeypoint>;

/** 13 joints and the neck, which is added between the shoulders. */
constexpr std::size_t kJointsPerPose{14U};

/**
 * The joints of a person: nose, then left and right shoulder, elbow, wrist, hip, knee and
 * ankle, and last the neck. Left is the person's own left.
 */
struct Pose
{
    PoseKeypoints keypoints{};
    float meanScore{0.0F};
};

using Poses = std::vector<Pose>;

/** What an action means for fall detection. */
enum class ActionKind
{
    Other,
    Fall,  // falling right now
    Lying  // lying on the ground
};

}  // namespace Core
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_CORE_TYPES_H_
