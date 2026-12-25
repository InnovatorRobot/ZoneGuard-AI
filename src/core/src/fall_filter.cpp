#include "core/fall_filter.h"

#include <algorithm>
#include <cstddef>
#include <iterator>

namespace ZoneGuardAI
{
namespace Core
{
namespace
{
// Time the first prediction of a track stands for: one frame at 25 FPS.
constexpr double kFirstVoteMs{40.0};

// At a low frame rate one prediction must not stand for a long time.
constexpr double kMaxVoteMs{200.0};

// Predictions kept even when they span more than the window, unless alerts are
// immediate.
constexpr std::size_t kMinVotes{3};

// Someone who was not seen lying for this long has got up.
constexpr double kGotUpMs{2000.0};
}  // namespace

bool FallFilter::confirmsFall(History const& history, FallSettings const& settings)
{
    double fallMs{0.0};
    double lyingMs{0.0};
    std::int32_t count{0};
    for (Vote const& vote : history.votes)
    {
        fallMs += (vote.kind == ActionKind::Fall) ? vote.durationMs : 0.0;
        lyingMs += (vote.kind == ActionKind::Lying) ? vote.durationMs : 0.0;
        count += (vote.kind != ActionKind::Other) ? 1 : 0;
    }

    if (history.status.state == FallState::Fallen && count > 0 &&
        (fallMs + lyingMs) * 2.0 >= settings.confirmMs)
    {
        return true;
    }
    // Whatever the frame rate, one prediction is only enough without a delay.
    std::int32_t const required{settings.confirmMs <= 0.0 ? 1 : 2};
    return count >= required && fallMs > 0.0 && fallMs + lyingMs >= settings.confirmMs &&
           fallMs * 2.0 >= settings.confirmMs;
}

bool FallFilter::isLongLie(History& history,
                           ActionKind kind,
                           double timeMs,
                           double elapsedMs,
                           FallSettings const& settings)
{
    if (kind != ActionKind::Other)
    {
        if (!history.onGround)
        {
            history.onGround      = true;
            history.groundStartMs = timeMs - elapsedMs;
            history.groundMs      = 0.0;
        }
        history.groundSeenMs = timeMs;
        history.groundMs += elapsedMs;
    }
    else if (timeMs - history.groundSeenMs > kGotUpMs)
    {
        history.onGround = false;
    }

    if (!history.onGround)
    {
        return false;
    }
    double const durationMs{timeMs - history.groundStartMs};
    // The model often mixes in "Sitting", so half of the time is enough.
    return durationMs >= settings.lyingAlertMs && history.groundMs * 2.0 >= durationMs;
}

FallFilter::Status const& FallFilter::update(std::int32_t trackId,
                                             ActionKind kind,
                                             std::string const& action,
                                             float confidence,
                                             double timeMs,
                                             bool lyingIsNormal,
                                             FallSettings const& settings)
{
    History& history{tracks_[trackId]};
    Status& status{history.status};

    double const elapsedMs{history.lastMs < 0.0 ? kFirstVoteMs
                                                : std::max(0.0, timeMs - history.lastMs)};
    history.lastMs = timeMs;

    bool const counts{(kind == ActionKind::Fall && confidence >= settings.minFallConfidence) ||
                      (kind == ActionKind::Lying && confidence >= settings.minLyingConfidence &&
                       !lyingIsNormal)};
    kind = counts ? kind : ActionKind::Other;
    if (counts)
    {
        status.action     = action;
        status.confidence = confidence;
    }

    history.votes.push_back({kind, std::min(elapsedMs, kMaxVoteMs)});
    double totalMs{0.0};
    for (Vote const& vote : history.votes)
    {
        totalMs += vote.durationMs;
    }
    std::size_t const minVotes{settings.confirmMs <= 0.0 ? 1U : kMinVotes};
    while (history.votes.size() > minVotes && totalMs > settings.windowMs())
    {
        totalMs -= history.votes.front().durationMs;
        history.votes.pop_front();
    }

    if (lyingIsNormal)
    {
        history.onGround = false;
    }
    bool const longLie{!lyingIsNormal && isLongLie(history, kind, timeMs, elapsedMs, settings)};

    if (confirmsFall(history, settings))
    {
        status.state = FallState::Fallen;
    }
    else if (longLie)
    {
        status.state = FallState::OnGround;
    }
    else
    {
        bool const anyVote{
            std::any_of(history.votes.begin(), history.votes.end(), [](Vote const& vote) {
                return vote.kind != ActionKind::Other;
            })};
        status.state = anyVote ? FallState::Suspected : FallState::Normal;
    }
    return status;
}

void FallFilter::keepOnly(std::vector<std::int32_t> const& activeTrackIds)
{
    for (auto it = tracks_.begin(); it != tracks_.end();)
    {
        bool const active{std::find(activeTrackIds.begin(), activeTrackIds.end(), it->first) !=
                          activeTrackIds.end()};
        it = active ? std::next(it) : tracks_.erase(it);
    }
}

}  // namespace Core
}  // namespace ZoneGuardAI
