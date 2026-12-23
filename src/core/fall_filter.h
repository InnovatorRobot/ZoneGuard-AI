#ifndef ZoneGuardAI_CORE_FALL_FILTER_H_
#define ZoneGuardAI_CORE_FALL_FILTER_H_

#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <vector>

namespace ZoneGuardAI
{
namespace Core
{
/**
 * When a prediction counts as a fall, and how many are needed to confirm one.
 *
 * The confidence limits are deliberately low. In assets/demo.gif the model
 * labels a real fall with mostly 7-30 % confidence, so a usual limit such as
 * 50 % would miss it. Agreement over several frames does the filtering until
 * the limits can be tuned on labelled video.
 */
struct FallSettings
{
    float minFallConfidence{0.05F};
    float minLyingConfidence{0.05F};

    /** Fall predictions needed within the last `windowFrames()` predictions. */
    std::int32_t requiredFrames{5};

    /** Leaves room for some disagreeing predictions, e.g. 5 needed out of 8. */
    std::int32_t windowFrames() const { return requiredFrames + (requiredFrames * 3) / 5; }
};

enum class FallState
{
    Normal,     // no recent fall predictions, or recovered
    Suspected,  // some fall predictions, not enough to alert
    Fallen      // confirmed
};

/**
 * Turns noisy per-frame action predictions into a stable state per person.
 *
 * A fall is confirmed once enough recent predictions agree. It then stays
 * confirmed until fewer than half that number remain, so a few "Sitting"
 * predictions do not end it. Not thread-safe; used by the pipeline worker only.
 */
class FallFilter
{
 public:
    struct Status
    {
        FallState state{FallState::Normal};
        std::string action{};  // latest prediction that counted as a fall
        float confidence{0.0F};
    };

    /** Add one prediction for a track and return the track's state. */
    Status const& update(std::int32_t trackId,
                         std::string const& action,
                         float confidence,
                         FallSettings const& settings);

    /** Forget every track that is not in `activeTrackIds`. */
    void keepOnly(std::vector<std::int32_t> const& activeTrackIds);

    std::size_t size() const { return tracks_.size(); }

 private:
    struct History
    {
        std::deque<bool> votes{};
        Status status{};
    };

    std::map<std::int32_t, History> tracks_{};
};

}  // namespace Core
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_CORE_FALL_FILTER_H_
