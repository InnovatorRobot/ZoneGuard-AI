#ifndef ZoneGuardAI_CORE_NOTIFICATION_H_
#define ZoneGuardAI_CORE_NOTIFICATION_H_

#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace ZoneGuardAI
{
namespace Core
{
enum class AlertType
{
    Fall,
    PersonOnGround,  // lying for a long time outside a rest zone, no fall seen
    Entry,           // somebody is in a no-entry zone
    LongStay,        // somebody is in a zone for longer than allowed
    Absence          // nobody was seen in a zone for too long; about no track
};

/** Short English description, e.g. "Fall detected". */
char const* describe(AlertType type);

/**
 * A single alert event raised for a person inside a monitoring zone.
 *
 * `timestampMs` is wall-clock Unix time in milliseconds so downstream sinks
 * (logs, UI panel, webhooks) can present a consistent time.
 */
struct Alert
{
    AlertType type{AlertType::Fall};
    std::int32_t trackId{-1};
    std::int32_t zoneId{0};  // tells zones apart, whatever their names
    std::string zoneName{};
    std::string action{};
    float confidence{0.0F};  // 0 when a rule decided, not a trained model
    std::int64_t timestampMs{0};
};

/**
 * Dispatches alerts to one or more sinks, with per-source debouncing so a
 * sustained fall does not flood notifications every frame.
 *
 * The client is Qt-free and thread-safe: the pipeline calls `notify` from its
 * worker thread, and sinks (a console logger by default, plus any UI/webhook
 * handlers) receive de-duplicated events. Alerts of the same type for the same
 * track and zone within the cooldown window are suppressed.
 */
class NotificationClient
{
 public:
    using Sink = std::function<void(Alert const&)>;

    /** Monotonic time in ms, so changing the system clock cannot block alerts. */
    using Clock = std::function<std::int64_t()>;

    explicit NotificationClient(Clock clock = steadyNowMs);

    /** Register a sink invoked for every alert that passes debouncing. */
    void addSink(Sink sink);

    /** Cooldown between repeated alerts for the same track+zone (ms). */
    void setCooldownMs(std::int64_t cooldownMs);

    /**
     * Submit an alert. Returns true when it was dispatched, false when it was
     * suppressed by the cooldown. Thread-safe.
     */
    bool notify(Alert const& alert);

    /** Forget past alerts, e.g. when track IDs start again for a new source. */
    void reset();

    static std::int64_t steadyNowMs();

    /** A sink that writes a human-readable line to stderr. */
    static Sink consoleSink();

 private:
    Clock clock_;
    mutable std::mutex mutex_;
    std::vector<Sink> sinks_{};
    std::map<std::string, std::int64_t> last_dispatch_ms_{};
    std::int64_t cooldown_ms_{5000};
};

}  // namespace Core
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_CORE_NOTIFICATION_H_
