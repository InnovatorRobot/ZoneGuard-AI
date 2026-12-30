#ifndef ZoneGuardAI_CORE_FALL_FILTER_H_
#define ZoneGuardAI_CORE_FALL_FILTER_H_

#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <vector>

#include "core/types.h"

namespace ZoneGuardAI
{
namespace Core
{
/**
 * When a prediction counts as a fall, and how long it must last.
 *
 * The confidence limits are deliberately low. In an older demo video the model
 * labels a real fall with mostly 7-30 % confidence, so a usual limit such as
 * 50 % would miss it. Agreement over time does the filtering until the limits
 * can be tuned on labelled video.
 */
struct FallSettings
{
    float minFallConfidence{0.05F};
    float minLyingConfidence{0.05F};

    /** Time covered by fall predictions within the last `windowMs()`. */
    double confirmMs{200.0};

    /** Time on the ground outside a rest zone that raises its own alert. */
    double lyingAlertMs{10000.0};

    /** Leaves room for some disagreeing predictions, e.g. 5 needed out of 8. */
    double windowMs() const { return confirmMs * 1.6; }
};

enum class FallState
{
    Normal,     // no recent fall predictions, or recovered
    Suspected,  // some fall predictions, not enough to alert
    Fallen,     // confirmed fall
    OnGround    // no fall seen, but lying for a long time where that is unusual
};

/**
 * Turns noisy per-frame answers of the action model or of `FallRules` into a stable state per person.
 *
 * A fall is confirmed once recent fall predictions cover enough time. "Lying
 * Down" supports a fall but cannot confirm one alone: at least half must be
 * "Fall Down". The fall then stays confirmed until less than half the required
 * time remains, so a few "Sitting" predictions do not end it.
 *
 * Lying down without a fall is reported after `lyingAlertMs`. In a rest zone
 * lying is normal and does not count at all.
 *
 * Not thread-safe; used by the pipeline worker only.
 */
class FallFilter
{
 public:
    struct Status
    {
        FallState state{FallState::Normal};
        std::string action{};  // latest prediction that counted
        float confidence{0.0F};
    };

    /** Add one prediction made at `timeMs` and return the track's state. */
    Status const& update(std::int32_t trackId,
                         ActionKind kind,
                         std::string const& action,
                         float confidence,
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
        // and how much of it was predicted as lying or fallen.
        bool onGround{false};
        double groundStartMs{0.0};
        double groundSeenMs{0.0};
        double groundMs{0.0};
        Status status{};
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
