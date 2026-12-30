#include "core/absence_filter.h"

#include <utility>

namespace ZoneGuardAI
{
namespace Core
{
void AbsenceFilter::update(std::vector<Watch> const& watches, double elapsedMs)
{
    // Built anew, so that zones that no longer exist are forgotten.
    std::map<std::int32_t, Absence> absences{};
    for (Watch const& watch : watches)
    {
        Absence& absence{absences[watch.zoneId]};
        if (!watch.isActive || watch.isSomebodyThere)
        {
            continue;
        }
        if (auto const before = absences_.find(watch.zoneId); before != absences_.end())
        {
            absence = before->second;
        }
        absence.durationMs += elapsedMs;
        bool const over{absence.over || absence.durationMs >= watch.maxMs};
        absence.justReached = over && !absence.over;
        absence.over        = over;
    }
    absences_ = std::move(absences);
}

bool AbsenceFilter::hasJustReached(std::int32_t zoneId) const
{
    auto const it = absences_.find(zoneId);
    return it != absences_.end() && it->second.justReached;
}

bool AbsenceFilter::isOver(std::int32_t zoneId) const
{
    auto const it = absences_.find(zoneId);
    return it != absences_.end() && it->second.over;
}

}  // namespace Core
}  // namespace ZoneGuardAI
