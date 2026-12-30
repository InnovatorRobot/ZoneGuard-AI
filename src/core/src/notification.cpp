#include "core/notification.h"

#include <chrono>
#include <iostream>
#include <iterator>
#include <utility>

namespace ZoneGuardAI
{
namespace Core
{
char const* describe(AlertType type)
{
    switch (type)
    {
        case AlertType::Fall:
            return "Fall detected";
        case AlertType::PersonOnGround:
            return "Person on the ground";
        case AlertType::Entry:
            return "No-entry zone entered";
        case AlertType::LongStay:
            return "Stayed too long";
        case AlertType::Absence:
            break;
    }
    return "Nobody seen";
}

NotificationClient::NotificationClient(Clock clock) : clock_{std::move(clock)}
{
    sinks_.push_back(consoleSink());
}

void NotificationClient::addSink(Sink sink)
{
    if (!sink)
    {
        return;
    }
    std::lock_guard<std::mutex> lock{mutex_};
    sinks_.push_back(std::move(sink));
}

void NotificationClient::setCooldownMs(std::int64_t cooldownMs)
{
    std::lock_guard<std::mutex> lock{mutex_};
    cooldown_ms_ = cooldownMs;
}

void NotificationClient::reset()
{
    std::lock_guard<std::mutex> lock{mutex_};
    last_dispatch_ms_.clear();
}

std::int64_t NotificationClient::steadyNowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

bool NotificationClient::notify(Alert const& alert)
{
    std::vector<Sink> sinksCopy{};
    {
        std::lock_guard<std::mutex> lock{mutex_};

        // Drop entries whose cooldown is over, so the map stays small.
        std::int64_t const now{clock_()};
        for (auto it = last_dispatch_ms_.begin(); it != last_dispatch_ms_.end();)
        {
            it = (now - it->second >= cooldown_ms_) ? last_dispatch_ms_.erase(it) : std::next(it);
        }

        std::string const key{std::to_string(alert.trackId) + '|' +
                              std::to_string(static_cast<int>(alert.type)) + '|' +
                              std::to_string(alert.zoneId)};
        if (!last_dispatch_ms_.emplace(key, now).second)
        {
            return false;
        }
        sinksCopy = sinks_;
    }

    for (Sink const& sink : sinksCopy)
    {
        sink(alert);
    }
    return true;
}

NotificationClient::Sink NotificationClient::consoleSink()
{
    return [](Alert const& alert) {
        std::cerr << "[ALERT] " << describe(alert.type) << ": track " << alert.trackId
                  << " in zone '" << alert.zoneName
                  << "': " << alert.action << " (" << alert.confidence * 100.0F << "%) @ "
                  << alert.timestampMs << "ms" << std::endl;
    };
}

}  // namespace Core
}  // namespace ZoneGuardAI
