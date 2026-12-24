#include "core/zone.h"

#include <gtest/gtest.h>

namespace
{
using ZoneGuardAI::Core::Zone;
using ZoneGuardAI::Core::ZoneMonitor;
using ZoneGuardAI::Core::ZoneType;
using Names = std::vector<std::string>;

cv::Size const kFrame{100, 100};

Zone square(std::string const& name, float from, float to, bool enabled = true,
            ZoneType type = ZoneType::Monitor)
{
    return Zone{name, {{from, from}, {to, from}, {to, to}, {from, to}}, enabled, type};
}

Names names(ZoneMonitor::Coverage const& coverage)
{
    Names result{};
    for (ZoneMonitor::Area const& area : coverage.areas)
    {
        result.push_back(area.name);
    }
    return result;
}

TEST(ZoneMonitor, NoZonesMonitorsTheFullFrame)
{
    ZoneMonitor monitor{};
    EXPECT_EQ(names(monitor.coverageAt({5.0F, 5.0F}, kFrame)), Names{ZoneMonitor::kFullFrameName});
    EXPECT_TRUE(monitor.zonesAt({5.0F, 5.0F}, kFrame).empty());
}

TEST(ZoneMonitor, DrawnZoneLimitsMonitoring)
{
    ZoneMonitor monitor{};
    monitor.setZones({square("Bath", 0.4F, 0.6F)});
    EXPECT_EQ(names(monitor.coverageAt({50.0F, 50.0F}, kFrame)), Names{"Bath"});
    EXPECT_TRUE(monitor.coverageAt({5.0F, 5.0F}, kFrame).areas.empty());
}

TEST(ZoneMonitor, OverlappingZonesAreAllReported)
{
    ZoneMonitor monitor{};
    monitor.setZones({square("A", 0.0F, 0.6F), square("B", 0.4F, 1.0F)});
    EXPECT_EQ(names(monitor.coverageAt({50.0F, 50.0F}, kFrame)), (Names{"A", "B"}));
}

TEST(ZoneMonitor, DisabledZonesDoNotFallBackToTheFullFrame)
{
    ZoneMonitor monitor{};
    monitor.setZones({square("Bath", 0.4F, 0.6F, false)});
    EXPECT_TRUE(monitor.coverageAt({50.0F, 50.0F}, kFrame).areas.empty());
}

TEST(ZoneMonitor, RestZoneInsideAMonitorZoneMakesLyingNormal)
{
    ZoneMonitor monitor{};
    monitor.setZones({square("Room", 0.0F, 1.0F), square("Bed", 0.4F, 0.6F, true, ZoneType::Rest)});
    auto const bed{monitor.coverageAt({50.0F, 50.0F}, kFrame)};
    EXPECT_TRUE(bed.lyingIsNormal);
    EXPECT_EQ(names(bed), (Names{"Room", "Bed"}));
    EXPECT_FALSE(monitor.coverageAt({5.0F, 5.0F}, kFrame).lyingIsNormal);
}

TEST(ZoneMonitor, OnlyRestZonesKeepTheRestOfTheFrameMonitored)
{
    ZoneMonitor monitor{};
    monitor.setZones({square("Bed", 0.4F, 0.6F, true, ZoneType::Rest)});
    EXPECT_EQ(names(monitor.coverageAt({50.0F, 50.0F}, kFrame)), Names{"Bed"});
    EXPECT_EQ(names(monitor.coverageAt({5.0F, 5.0F}, kFrame)), Names{ZoneMonitor::kFullFrameName});
}

TEST(ZoneMonitor, IgnoreZoneOverridesOthers)
{
    ZoneMonitor monitor{};
    monitor.setZones(
        {square("Room", 0.0F, 1.0F), square("TV", 0.4F, 0.6F, true, ZoneType::Ignore)});
    EXPECT_TRUE(monitor.coverageAt({50.0F, 50.0F}, kFrame).areas.empty());
    EXPECT_EQ(names(monitor.coverageAt({5.0F, 5.0F}, kFrame)), Names{"Room"});
}
}  // namespace
