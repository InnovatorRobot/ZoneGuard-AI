#ifndef ZoneGuardAI_CORE_TRACKER_H_
#define ZoneGuardAI_CORE_TRACKER_H_

#include <cstdint>
#include <deque>
#include <vector>

#include <opencv2/core.hpp>

#include "core/box_motion.h"
#include "core/types.h"

namespace ZoneGuardAI
{
namespace Core
{
/** One person in one frame: the box (x1, y1, x2, y2), the pose and how sure it is. */
struct TrackInput
{
    float x1{0.0F};
    float y1{0.0F};
    float x2{0.0F};
    float y2{0.0F};
    Pose keypoints{};
    float confidence{0.0F};
    // True when the box came from the tracker's own prediction, confirmed only
    // by the pose model. It can continue a track but never start one.
    bool predicted{false};
};

struct TrackerSettings
{
    /** A person must overlap their expected box at least this much (IoU). */
    float minOverlap{0.3F};
    /** Somebody who was not seen for this long is forgotten. */
    double keepMs{1200.0};
    /** Frames in which somebody must be seen before they count. */
    std::int32_t confirmAfter{3};
    /** How much of the past `poseWindow` can return. */
    double historyMs{1200.0};
};

/** One person over time: a number, the expected box and the latest poses. */
class Track
{
 public:
    Track(std::int32_t id, TrackInput const& first);

    std::int32_t id() const { return id_; }
    /** Seen often enough to be a person and not a mistake of the detector. */
    bool isConfirmed() const { return confirmed_; }
    /** Seen in the current frame. */
    bool isVisible() const { return !missed_; }
    /** Time since the track started. */
    double ageMs() const { return age_ms_; }

    /** (x1, y1, x2, y2) in the picture. */
    cv::Vec4f box() const { return motion_.box(); }

    /** The newest pose. */
    Pose const& latestPose() const { return history_.back().pose; }

    /**
     * The last `count` poses at a fixed spacing, interpolated from the frames
     * that were actually processed. Empty while the history is too short.
     */
    std::deque<Pose> poseWindow(std::int32_t count, double intervalMs) const;

 private:
    friend class Tracker;

    struct TimedPose
    {
        double timeMs{0.0};
        Pose pose{};
    };

    void advance(double elapsedMs);
    void see(TrackInput const& person, TrackerSettings const& settings);

    std::int32_t id_{0};
    BoxMotion motion_;
    std::deque<TimedPose> history_{};
    std::int32_t sightings_{1};
    bool confirmed_{false};
    bool missed_{false};
    double age_ms_{0.0};
    double unseen_ms_{0.0};
};

/**
 * Follows people from frame to frame, so that everybody keeps their number.
 *
 * For each frame, call `advance` and then `observe`. People are matched with the
 * tracks by how much their boxes overlap the expected ones.
 */
class Tracker
{
 public:
    explicit Tracker(TrackerSettings const& settings = {});

    /** Moves every track to where its person should be now. */
    void advance(double elapsedMs);

    /** Continues the tracks with the people in this frame, and starts and ends tracks. */
    void observe(std::vector<TrackInput> const& people);

    std::vector<Track> const& tracks() const { return tracks_; }

 private:
    double fit(Track const& track, TrackInput const& person) const;

    TrackerSettings settings_{};
    std::vector<Track> tracks_{};
    std::int32_t next_id_{1};
};

}  // namespace Core
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_CORE_TRACKER_H_
