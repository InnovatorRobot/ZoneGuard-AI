#ifndef ZoneGuardAI_CORE_ENTRY_FILTER_H_
#define ZoneGuardAI_CORE_ENTRY_FILTER_H_

#include <cstdint>
#include <map>
#include <vector>

namespace ZoneGuardAI
{
namespace Core
{
/**
 * Decides when somebody has entered a no-entry zone.
 *
 * Boxes tremble, so a person must be inside for a moment before it counts, and
 * away for a while before the same person can enter again. One visit is reported
 * once, however long it lasts.
 *
 * Not thread-safe; used by the pipeline worker only.
 */
class EntryFilter
{
 public:
    /** Being inside for this long counts as entering. */
    static constexpr double kEnterMs{500.0};

    /** Being outside for this long ends the visit. */
    static constexpr double kLeaveMs{2000.0};

    /**
     * Tell where a person is at `timeMs`: the ids of the no-entry zones they stand
     * in. Returns those they have just entered.
     */
    std::vector<std::int32_t> update(std::int32_t trackId,
                                     std::vector<std::int32_t> const& zoneIds,
                                     double timeMs);

    /** Whether the entry of this person into this zone was reported. */
    bool hasEntered(std::int32_t trackId, std::int32_t zoneId) const;

    /** Forget every track that is not in `activeTrackIds`. */
    void keepOnly(std::vector<std::int32_t> const& activeTrackIds);

 private:
    struct Visit
    {
        double insideMs{0.0};
        double lastSeenMs{0.0};
        bool reported{false};
    };

    struct Person
    {
        double lastMs{-1.0};
        std::map<std::int32_t, Visit> visits{};  // by zone id
    };

    std::map<std::int32_t, Person> people_{};
};

}  // namespace Core
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_CORE_ENTRY_FILTER_H_
