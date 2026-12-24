#include "core/notification.h"

#include <gtest/gtest.h>

namespace
{
using ZoneGuardAI::Core::Alert;
using ZoneGuardAI::Core::NotificationClient;

Alert alert(int trackId, char zone, std::int64_t wallClockMs = 0)
{
    Alert result{};
    result.trackId     = trackId;
    result.zoneId      = zone;
    result.zoneName    = "Same name";
    result.timestampMs = wallClockMs;
    return result;
}

TEST(NotificationClient, CooldownIsPerTrackAndZone)
{
    std::int64_t now{0};
    NotificationClient client{[&now] { return now; }};
    client.setCooldownMs(5000);

    EXPECT_TRUE(client.notify(alert(1, 'A')));
    EXPECT_FALSE(client.notify(alert(1, 'A')));
    EXPECT_TRUE(client.notify(alert(1, 'B')));
    EXPECT_TRUE(client.notify(alert(2, 'A')));
    now = 4999;
    EXPECT_FALSE(client.notify(alert(1, 'A')));
    now = 5000;
    EXPECT_TRUE(client.notify(alert(1, 'A')));
}

TEST(NotificationClient, CooldownIsSeparateForEachAlertType)
{
    NotificationClient client{[] { return std::int64_t{0}; }};
    Alert onGround{alert(1, 'A')};
    onGround.type = ZoneGuardAI::Core::AlertType::PersonOnGround;
    EXPECT_TRUE(client.notify(onGround));
    EXPECT_TRUE(client.notify(alert(1, 'A')));
    EXPECT_FALSE(client.notify(onGround));
}

TEST(NotificationClient, ChangingTheSystemClockDoesNotBlockAlerts)
{
    std::int64_t now{0};
    NotificationClient client{[&now] { return now; }};
    client.setCooldownMs(5000);

    EXPECT_TRUE(client.notify(alert(1, 'A', 10000000)));
    now = 6000;
    EXPECT_TRUE(client.notify(alert(1, 'A', 10000000 - 3600000)));
}

TEST(NotificationClient, ResetForgetsPastAlerts)
{
    NotificationClient client{[] { return std::int64_t{0}; }};
    EXPECT_TRUE(client.notify(alert(1, 'A')));
    client.reset();
    EXPECT_TRUE(client.notify(alert(1, 'A')));
}
}  // namespace
