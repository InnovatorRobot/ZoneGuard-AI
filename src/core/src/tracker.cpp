#include "core/tracker.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <utility>

#include "core/pairing.h"

namespace ZoneGuardAI
{
namespace Core
{
namespace
{
// A detection can only start a track when the detector is this sure.
constexpr float kMinStartConfidence{0.4F};

// How much overlap somebody loses who was unseen for as long as possible. When two
// tracks want the same person, the one that was seen a moment ago should win.
constexpr double kUnseenPenalty{0.25};

// Somebody who falls while unseen comes back with a box that is wide instead of high
// and overlaps little. They are then recognised by their place and size, which counts
// less than any overlap. Distances are in lengths of the person.
constexpr double kMaxDistance{0.6};
constexpr double kMaxSizeRatio{1.4};
constexpr double kPlaceWeight{0.05};

cv::Vec4f boxOf(TrackInput const& person)
{
    return {person.x1, person.y1, person.x2, person.y2};
}

double overlap(cv::Vec4f const& lhs, cv::Vec4f const& rhs)
{
    cv::Rect2f const first{cv::Point2f{lhs[0], lhs[1]}, cv::Point2f{lhs[2], lhs[3]}};
    cv::Rect2f const second{cv::Point2f{rhs[0], rhs[1]}, cv::Point2f{rhs[2], rhs[3]}};
    double const shared{(first & second).area()};
    double const joined{static_cast<double>(first.area()) + second.area() - shared};
    return joined > 0.0 ? shared / joined : 0.0;
}

double longerSide(cv::Vec4f const& box)
{
    return std::max({1.0F, box[2] - box[0], box[3] - box[1]});
}

/** 1 at the same place, 0 when too far away or of another size. */
double closeness(cv::Vec4f const& lhs, cv::Vec4f const& rhs)
{
    double const size{std::min(longerSide(lhs), longerSide(rhs))};
    if (std::max(longerSide(lhs), longerSide(rhs)) > kMaxSizeRatio * size)
    {
        return 0.0;
    }
    double const distance{std::hypot((lhs[0] + lhs[2]) - (rhs[0] + rhs[2]),
                                     (lhs[1] + lhs[3]) - (rhs[1] + rhs[3])) /
                          2.0 / size};
    return std::max(0.0, 1.0 - distance / kMaxDistance);
}
}  // namespace

// --- Track --------------------------------------------------------------------

Track::Track(std::int32_t id, TrackInput const& first) :
    id_{id}, motion_{boxOf(first)}
{
    history_.push_back({0.0, first.keypoints});
}

void Track::advance(double elapsedMs)
{
    motion_.advance(elapsedMs);
    age_ms_ += elapsedMs;
    unseen_ms_ += elapsedMs;
    missed_ = true;  // until `see` says otherwise
}

void Track::see(TrackInput const& person, TrackerSettings const& settings)
{
    motion_.correct(boxOf(person));
    unseen_ms_ = 0.0;
    missed_    = false;
    ++sightings_;
    confirmed_ = confirmed_ || sightings_ >= settings.confirmAfter;

    history_.push_back({age_ms_, person.keypoints});
    // Keep one pose at or before the start of the history to interpolate from.
    while (history_.size() > 2U && history_[1].timeMs <= age_ms_ - settings.historyMs)
    {
        history_.pop_front();
    }
}

std::deque<Pose> Track::poseWindow(std::int32_t count, double intervalMs) const
{
    constexpr double kToleranceMs{0.5};
    if (count <= 0 || history_.empty() ||
        history_.front().timeMs >
            history_.back().timeMs - (count - 1) * intervalMs + kToleranceMs)
    {
        return {};
    }

    std::deque<Pose> window{};
    std::size_t index{0};
    for (std::int32_t i{0}; i < count; ++i)
    {
        double const timeMs{history_.back().timeMs - (count - 1 - i) * intervalMs};
        while (index + 1U < history_.size() && history_[index + 1U].timeMs <= timeMs)
        {
            ++index;
        }

        TimedPose const& before{history_[index]};
        Pose pose{before.pose};
        if (index + 1U < history_.size() && timeMs > before.timeMs)
        {
            TimedPose const& after{history_[index + 1U]};
            auto const weight{
                static_cast<float>((timeMs - before.timeMs) / (after.timeMs - before.timeMs))};
            std::size_t const joints{
                std::min(pose.keypoints.size(), after.pose.keypoints.size())};
            for (std::size_t joint{0}; joint < joints; ++joint)
            {
                PoseKeypoint& point{pose.keypoints[joint]};
                PoseKeypoint const& next{after.pose.keypoints[joint]};
                point.x += (next.x - point.x) * weight;
                point.y += (next.y - point.y) * weight;
                point.score += (next.score - point.score) * weight;
            }
        }
        window.push_back(std::move(pose));
    }
    return window;
}

// --- Tracker ------------------------------------------------------------------

Tracker::Tracker(TrackerSettings const& settings) :
    settings_{settings}
{}

void Tracker::advance(double elapsedMs)
{
    for (Track& track : tracks_)
    {
        track.advance(elapsedMs);
    }
}

double Tracker::fit(Track const& track, TrackInput const& person) const
{
    double const shared{overlap(track.box(), boxOf(person))};
    if (shared < static_cast<double>(settings_.minOverlap))
    {
        return track.confirmed_ ? kPlaceWeight * closeness(track.box(), boxOf(person)) : 0.0;
    }
    double const unseen{std::min(1.0, track.unseen_ms_ / settings_.keepMs)};
    return shared - kUnseenPenalty * unseen;
}

void Tracker::observe(std::vector<TrackInput> const& people)
{
    std::vector<std::vector<double>> fits{};
    for (Track const& track : tracks_)
    {
        std::vector<double>& row{fits.emplace_back()};
        for (TrackInput const& person : people)
        {
            row.push_back(fit(track, person));
        }
    }

    std::vector<char> known(people.size(), 0);
    std::vector<std::optional<std::size_t>> const pairs{bestPairs(fits)};
    for (std::size_t i{0U}; i < pairs.size(); ++i)
    {
        if (pairs[i])
        {
            tracks_[i].see(people[*pairs[i]], settings_);
            known[*pairs[i]] = 1;
        }
    }

    // A mistake of the detector rarely comes twice, so new tracks get no second chance.
    auto const isGone = [this](Track const& track) {
        return track.missed_ && (!track.confirmed_ || track.unseen_ms_ > settings_.keepMs);
    };
    tracks_.erase(std::remove_if(tracks_.begin(), tracks_.end(), isGone), tracks_.end());

    for (std::size_t i{0U}; i < people.size(); ++i)
    {
        if (known[i] == 0 && !people[i].predicted && people[i].confidence >= kMinStartConfidence)
        {
            tracks_.emplace_back(next_id_++, people[i]);
        }
    }
}

}  // namespace Core
}  // namespace ZoneGuardAI
