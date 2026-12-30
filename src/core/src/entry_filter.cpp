#include "core/entry_filter.h"

#include <algorithm>
#include <iterator>

namespace ZoneGuardAI
{
namespace Core
{
namespace
{
// At a low frame rate one picture must not stand for a long time.
constexpr double kMaxStepMs{200.0};

bool contains(std::vector<std::int32_t> const& ids, std::int32_t id)
{
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}
}  // namespace

std::vector<std::int32_t> EntryFilter::update(std::int32_t trackId,
                                              std::vector<std::int32_t> const& zoneIds,
                                              double timeMs)
{
    Person& person{people_[trackId]};
    double const elapsedMs{
        person.lastMs < 0.0 ? 0.0 : std::clamp(timeMs - person.lastMs, 0.0, kMaxStepMs)};
    person.lastMs = timeMs;

    for (auto it = person.visits.begin(); it != person.visits.end();)
    {
        Visit& visit{it->second};
        if (!contains(zoneIds, it->first))
        {
            visit.insideMs = std::max(0.0, visit.insideMs - elapsedMs);
        }
        bool const left{!contains(zoneIds, it->first) && timeMs - visit.lastSeenMs > kLeaveMs};
        it = left ? person.visits.erase(it) : std::next(it);
    }

    std::vector<std::int32_t> entered{};
    for (std::int32_t const zoneId : zoneIds)
    {
        auto const [it, isNew] = person.visits.try_emplace(zoneId);
        Visit& visit{it->second};
        visit.insideMs += isNew ? 0.0 : elapsedMs;
        visit.lastSeenMs = timeMs;
        if (!visit.reported && visit.insideMs >= kEnterMs)
        {
            visit.reported = true;
            entered.push_back(zoneId);
        }
    }
    return entered;
}

bool EntryFilter::hasEntered(std::int32_t trackId, std::int32_t zoneId) const
{
    auto const person = people_.find(trackId);
    if (person == people_.end())
    {
        return false;
    }
    auto const visit = person->second.visits.find(zoneId);
    return visit != person->second.visits.end() && visit->second.reported;
}

void EntryFilter::keepOnly(std::vector<std::int32_t> const& activeTrackIds)
{
    for (auto it = people_.begin(); it != people_.end();)
    {
        it = contains(activeTrackIds, it->first) ? std::next(it) : people_.erase(it);
    }
}

}  // namespace Core
}  // namespace ZoneGuardAI
