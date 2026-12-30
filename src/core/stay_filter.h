#ifndef ZoneGuardAI_CORE_STAY_FILTER_H_
#define ZoneGuardAI_CORE_STAY_FILTER_H_

#include <cstdint>
#include <map>
#include <utility>
#include <vector>

namespace ZoneGuardAI
{
namespace Core
{
/**
 * Measures how long somebody stays in a zone with a time limit.
 *
 * Over many minutes the camera loses sight of people, and they come back with another
 * number. So a stay belongs to the zone: somebody who first appears inside continues
 * the stay of a person who vanished there a short while ago. Whoever is seen
 * outside has left. One stay is reported once.
 *
 * Not thread-safe; used by the pipeline worker only.
 */
class StayFilter
{
 public:
    /** Being outside for this long ends a stay. */
    static constexpr double kLeaveMs{2000.0};

    /** Out of sight for this long ends a stay too. */
    static constexpr double kLostMs{60000.0};

    /** Somebody is new, and may continue a stay, for this long. */
    static constexpr double kNewMs{1000.0};

    struct Limit
    {
        std::int32_t zoneId{0};
        double maxMs{0.0};
    };

    /** Somebody in view and the zones with a limit they stand in. */
    struct Person
    {
        std::int32_t trackId{0};
        std::vector<Limit> zones{};
    };

    /** Tell where everybody in view is at `timeMs`. */
    void update(std::vector<Person> const& people, double timeMs);

    /** Whether this person has just reached the limit of the zone. */
    bool hasJustReached(std::int32_t trackId, std::int32_t zoneId) const;

    /** Whether this person is over the limit of the zone. */
    bool isOver(std::int32_t trackId, std::int32_t zoneId) const;

    /** Track numbers start again, for the same camera: everybody will look new. */
    void forgetTracks();

 private:
    struct Stay
    {
        std::int32_t zoneId{0};
        std::int32_t trackId{0};
        double startMs{0.0};
        double lastMs{0.0};
        bool over{false};
        bool justReached{false};
    };

    struct Seen
    {
        double firstMs{0.0};
        double lastMs{0.0};
    };

    Stay const* find(std::int32_t trackId, std::int32_t zoneId) const;

    std::vector<Stay> stays_{};
    std::map<std::int32_t, Seen> seen_{};
};

}  // namespace Core
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_CORE_STAY_FILTER_H_
