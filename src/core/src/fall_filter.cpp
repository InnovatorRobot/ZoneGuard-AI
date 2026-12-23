#include "core/fall_filter.h"

#include <algorithm>
#include <cstddef>
#include <iterator>

namespace ZoneGuardAI
{
namespace Core
{
FallFilter::Status const& FallFilter::update(std::int32_t trackId,
                                             std::string const& action,
                                             float confidence,
                                             FallSettings const& settings)
{
    History& history{tracks_[trackId]};
    Status& status{history.status};

    bool const isFall{(action == "Fall Down" && confidence >= settings.minFallConfidence) ||
                      (action == "Lying Down" && confidence >= settings.minLyingConfidence)};
    if (isFall)
    {
        status.action     = action;
        status.confidence = confidence;
    }

    history.votes.push_back(isFall);
    auto const window{static_cast<std::size_t>(std::max(1, settings.windowFrames()))};
    while (history.votes.size() > window)
    {
        history.votes.pop_front();
    }

    auto const votes{std::count(history.votes.begin(), history.votes.end(), true)};
    std::int32_t const required{std::max(1, settings.requiredFrames)};
    bool const staysFallen{status.state == FallState::Fallen && votes * 2 >= required};
    if (votes >= required || (staysFallen && votes > 0))
    {
        status.state = FallState::Fallen;
    }
    else
    {
        status.state = (votes > 0) ? FallState::Suspected : FallState::Normal;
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
