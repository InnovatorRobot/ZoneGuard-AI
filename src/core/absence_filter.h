#ifndef ZoneGuardAI_CORE_ABSENCE_FILTER_H_
#define ZoneGuardAI_CORE_ABSENCE_FILTER_H_

#include <cstdint>
#include <map>
#include <vector>

namespace ZoneGuardAI
{
namespace Core
{
/**
 * Measures for how long nobody was seen in a zone.
 *
 * Only call `update` for pictures that were really searched: time in which nothing
 * could be seen says nothing about whether somebody was there. One absence is
 * reported once.
 *
 * Not thread-safe; used by the pipeline worker only.
 */
class AbsenceFilter
{
 public:
    struct Watch
    {
        std::int32_t zoneId{0};
        double maxMs{0.0};
        bool isActive{true};  // false outside the chosen times: they start from zero
        bool isSomebodyThere{false};
    };

    /** Tell what was seen `elapsedMs` after the last picture, in every such zone. */
    void update(std::vector<Watch> const& watches, double elapsedMs);

    /** Whether the time has just run out. */
    bool hasJustReached(std::int32_t zoneId) const;

    /** Whether nobody was seen for too long, up to now. */
    bool isOver(std::int32_t zoneId) const;

 private:
    struct Absence
    {
        double durationMs{0.0};
        bool over{false};
        bool justReached{false};
    };

    std::map<std::int32_t, Absence> absences_{};  // by zone id
};

}  // namespace Core
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_CORE_ABSENCE_FILTER_H_
