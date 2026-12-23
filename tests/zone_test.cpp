#include "core/zone.h"

#include <gtest/gtest.h>

namespace
{
using ZoneGuardAI::Core::Zone;
using ZoneGuardAI::Core::ZoneMonitor;
using Names = std::vector<std::string>;

cv::Size const kFrame{100, 100};

Zone square(std::string const& name, float from, float to, bool enabled = true)
{
    return Zone{name, {{from, from}, {to, from}, {to, to}, {from, to}}, enabled};
}

TEST(ZoneMonitor, NoZonesMonitorsTheFullFrame)
{
    ZoneMonitor monitor{};
    EXPECT_EQ(monitor.monitoredAreasAt({5.0F, 5.0F}, kFrame), Names{ZoneMonitor::kFullFrameName});
    EXPECT_TRUE(monitor.zonesAt({5.0F, 5.0F}, kFrame).empty());
}

TEST(ZoneMonitor, DrawnZoneLimitsMonitoring)
{
    ZoneMonitor monitor{};
    monitor.setZones({square("Bath", 0.4F, 0.6F)});
    EXPECT_EQ(monitor.monitoredAreasAt({50.0F, 50.0F}, kFrame), Names{"Bath"});
    EXPECT_TRUE(monitor.monitoredAreasAt({5.0F, 5.0F}, kFrame).empty());
}

TEST(ZoneMonitor, OverlappingZonesAreAllReported)
{
    ZoneMonitor monitor{};
    monitor.setZones({square("A", 0.0F, 0.6F), square("B", 0.4F, 1.0F)});
    EXPECT_EQ(monitor.monitoredAreasAt({50.0F, 50.0F}, kFrame), (Names{"A", "B"}));
}

TEST(ZoneMonitor, DisabledZonesDoNotFallBackToTheFullFrame)
{
    ZoneMonitor monitor{};
    monitor.setZones({square("Bath", 0.4F, 0.6F, false)});
    EXPECT_TRUE(monitor.monitoredAreasAt({50.0F, 50.0F}, kFrame).empty());
}
}  // namespace
