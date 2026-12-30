#include "core/stay_filter.h"

#include <algorithm>
#include <iterator>

namespace ZoneGuardAI
{
namespace Core
{
namespace
{
constexpr std::int32_t kNobody{-1};
}  // namespace

StayFilter::Stay const* StayFilter::find(std::int32_t trackId, std::int32_t zoneId) const
{
    auto const it = std::find_if(stays_.begin(), stays_.end(), [&](Stay const& stay) {
        return stay.trackId == trackId && stay.zoneId == zoneId;
    });
    return it == stays_.end() ? nullptr : &*it;
}

void StayFilter::update(std::vector<Person> const& people, double timeMs)
{
    for (Person const& person : people)
    {
        seen_.try_emplace(person.trackId, Seen{timeMs, timeMs}).first->second.lastMs = timeMs;
    }
    auto const inView = [&](std::int32_t trackId) {
        auto const it = seen_.find(trackId);
        return it != seen_.end() && it->second.lastMs == timeMs;
    };

    // End the stays of everybody who has left or was not seen for too long.
    stays_.erase(std::remove_if(stays_.begin(),
                                stays_.end(),
                                [&](Stay const& stay) {
                                    double const awayMs{timeMs - stay.lastMs};
                                    return awayMs > (inView(stay.trackId) ? kLeaveMs : kLostMs);
                                }),
                 stays_.end());
    for (auto it = seen_.begin(); it != seen_.end();)
    {
        it = timeMs - it->second.lastMs > kLostMs ? seen_.erase(it) : std::next(it);
    }
    for (Stay& stay : stays_)
    {
        stay.justReached = false;
    }

    for (Person const& person : people)
    {
        bool const isNew{timeMs - seen_.at(person.trackId).firstMs <= kNewMs};
        for (Limit const& limit : person.zones)
        {
            auto stay = std::find_if(stays_.begin(), stays_.end(), [&](Stay const& other) {
                return other.zoneId == limit.zoneId && other.trackId == person.trackId;
            });
            if (stay == stays_.end() && isNew)
            {
                // The oldest one comes first.
                stay = std::find_if(stays_.begin(), stays_.end(), [&](Stay const& other) {
                    return other.zoneId == limit.zoneId && !inView(other.trackId);
                });
            }
            if (stay == stays_.end())
            {
                stay = stays_.insert(stays_.end(), Stay{limit.zoneId, 0, timeMs, timeMs});
            }
            stay->trackId = person.trackId;
            stay->lastMs  = timeMs;
            bool const over{timeMs - stay->startMs >= limit.maxMs};
            stay->justReached = over && !stay->over;
            stay->over        = stay->over || over;
        }
    }
}

bool StayFilter::hasJustReached(std::int32_t trackId, std::int32_t zoneId) const
{
    Stay const* const stay{find(trackId, zoneId)};
    return stay != nullptr && stay->justReached;
}

bool StayFilter::isOver(std::int32_t trackId, std::int32_t zoneId) const
{
    Stay const* const stay{find(trackId, zoneId)};
    return stay != nullptr && stay->over;
}

void StayFilter::forgetTracks()
{
    seen_.clear();
    for (Stay& stay : stays_)
    {
        stay.trackId = kNobody;
    }
}

}  // namespace Core
}  // namespace ZoneGuardAI
