#ifndef ZoneGuardAI_CORE_FALL_FILTER_H_
#define ZoneGuardAI_CORE_FALL_FILTER_H_

#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <vector>

#include "core/types.h"

namespace ZoneGuardAI
{
namespace Core
{
/** How long a fall must last before it counts. */
struct FallSettings
{
    /** Time covered by falling within the last `windowMs()`. */
    double confirmMs{200.0};

    /** Time on the ground outside a rest zone that raises its own alert. */
    double lyingAlertMs{10000.0};

    /** Leaves room for some disagreeing pictures, e.g. 5 needed out of 8. */
    double windowMs() const { return confirmMs * 1.6; }
};

enum class FallState
{
    Normal,     // no recent fall, or recovered
    Suspected,  // some signs of a fall, not enough to alert
    Fallen,     // confirmed fall
    OnGround    // no fall seen, but lying for a long time where that is unusual
};

/**
 * Turns the noisy answers of `FallRules` into a stable state per person.
 *
 * A fall is confirmed once falling covers enough time. Lying supports a fall but
 * cannot confirm one alone: at least half must be falling. The fall then stays
 * confirmed until less than half the required time remains, so a few other answers
 * do not end it.
 *
 * Lying down without a fall is reported after `lyingAlertMs`. In a rest zone
 * lying is normal and does not count at all.
 *
 * Not thread-safe; used by the pipeline worker only.
 */
class FallFilter
{
 public:
    /** Add what a person did at `timeMs` and return their state. */
    FallState update(std::int32_t trackId,
                     ActionKind kind,
                     double timeMs,
                     bool lyingIsNormal,
                     FallSettings const& settings);

    /** Forget every track that is not in `activeTrackIds`. */
    void keepOnly(std::vector<std::int32_t> const& activeTrackIds);

    std::size_t size() const { return tracks_.size(); }

 private:
    struct Vote
    {
        ActionKind kind{ActionKind::Other};
        double durationMs{0.0};
    };

    struct History
    {
        std::deque<Vote> votes{};
        double lastMs{-1.0};
        // The current stay on the ground: when it began, when it was last seen
        // and how much of it was lying or falling.
        bool onGround{false};
        double groundStartMs{0.0};
        double groundSeenMs{0.0};
        double groundMs{0.0};
        FallState state{FallState::Normal};
    };

    static bool confirmsFall(History const& history, FallSettings const& settings);
    static bool isLongLie(History& history,
                          ActionKind kind,
                          double timeMs,
                          double elapsedMs,
                          FallSettings const& settings);

    std::map<std::int32_t, History> tracks_{};
};

}  // namespace Core
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_CORE_FALL_FILTER_H_
