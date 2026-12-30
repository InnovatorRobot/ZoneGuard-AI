#include "core/zone.h"

#include <algorithm>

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

TEST(FindProblem, AcceptsUsableShapes)
{
    using ZoneGuardAI::Core::findProblem;
    using ZoneGuardAI::Core::PolygonProblem;

    EXPECT_EQ(findProblem({{0.1F, 0.1F}, {0.9F, 0.1F}, {0.5F, 0.9F}}), PolygonProblem::None);
    EXPECT_EQ(findProblem(square("Room", 0.0F, 1.0F).polygon), PolygonProblem::None);
    // An L, and the same L in the other direction.
    std::vector<cv::Point2f> shape{
        {0.1F, 0.1F}, {0.4F, 0.1F}, {0.4F, 0.6F}, {0.9F, 0.6F}, {0.9F, 0.9F}, {0.1F, 0.9F}};
    EXPECT_EQ(findProblem(shape), PolygonProblem::None);
    std::reverse(shape.begin(), shape.end());
    EXPECT_EQ(findProblem(shape), PolygonProblem::None);
    // A point in the middle of a straight side.
    EXPECT_EQ(findProblem({{0.0F, 0.0F}, {0.5F, 0.0F}, {1.0F, 0.0F}, {1.0F, 1.0F}, {0.0F, 1.0F}}),
              PolygonProblem::None);
}

TEST(FindProblem, RefusesShapesThatCannotWork)
{
    using ZoneGuardAI::Core::findProblem;
    using ZoneGuardAI::Core::PolygonProblem;

    EXPECT_EQ(findProblem({}), PolygonProblem::TooFewPoints);
    EXPECT_EQ(findProblem({{0.1F, 0.1F}, {0.9F, 0.9F}}), PolygonProblem::TooFewPoints);
    // An hourglass, a point on another line, and one point used twice.
    EXPECT_EQ(findProblem({{0.1F, 0.1F}, {0.9F, 0.9F}, {0.9F, 0.1F}, {0.1F, 0.9F}}),
              PolygonProblem::LinesCross);
    EXPECT_EQ(findProblem({{0.0F, 0.0F}, {1.0F, 0.0F}, {1.0F, 1.0F}, {0.5F, 0.0F}, {0.0F, 1.0F}}),
              PolygonProblem::LinesCross);
    EXPECT_EQ(findProblem({{0.0F, 0.0F}, {0.0F, 0.0F}, {1.0F, 0.0F}, {1.0F, 1.0F}}),
              PolygonProblem::LinesCross);
    EXPECT_EQ(findProblem(square("Dot", 0.5F, 0.52F).polygon), PolygonProblem::TooSmall);
    EXPECT_EQ(findProblem({{0.1F, 0.1F}, {0.5F, 0.5F}, {0.9F, 0.9F}}), PolygonProblem::TooSmall);
}

TEST(ZoneMonitor, OnlyNoEntryZonesForbidStandingThere)
{
    ZoneMonitor monitor{};
    cv::Size const size{100, 100};
    monitor.setZones({square("Room", 0.0F, 1.0F), square("Pool", 0.4F, 0.6F, true, ZoneType::NoEntry)});
    ASSERT_EQ(monitor.forbiddenAt({50.0F, 50.0F}, size, 0).size(), 1U);
    EXPECT_EQ(monitor.forbiddenAt({50.0F, 50.0F}, size, 0).front().name, "Pool");
    EXPECT_TRUE(monitor.forbiddenAt({20.0F, 20.0F}, size, 0).empty());
    // Falls count there too, and an ignored area wins as always.
    EXPECT_EQ(monitor.coverageAt({50.0F, 50.0F}, size).areas.size(), 2U);
    monitor.setZones({square("Pool", 0.4F, 0.6F, true, ZoneType::NoEntry),
                      square("Door", 0.4F, 0.6F, true, ZoneType::Ignore)});
    EXPECT_TRUE(monitor.forbiddenAt({50.0F, 50.0F}, size, 0).empty());
}

TEST(ZoneMonitor, ANoEntryZoneAloneKeepsTheFullFrameMonitored)
{
    ZoneMonitor monitor{};
    monitor.setZones({square("Pool", 0.4F, 0.6F, true, ZoneType::NoEntry)});
    auto const areas{monitor.coverageAt({20.0F, 20.0F}, {100, 100}).areas};
    ASSERT_EQ(areas.size(), 1U);
    EXPECT_EQ(areas.front().zoneId, 0);
}

TEST(Zone, EntryIsForbiddenOnlyAtTheChosenTimes)
{
    Zone zone{square("Pool", 0.4F, 0.6F, true, ZoneType::NoEntry)};
    EXPECT_TRUE(zone.forbidsEntryAt(12 * 60));  // no times: always
    zone.alertFrom = 22 * 60;
    zone.alertTo   = 6 * 60;
    EXPECT_FALSE(zone.forbidsEntryAt(22 * 60 - 1));
    EXPECT_TRUE(zone.forbidsEntryAt(22 * 60));
    EXPECT_TRUE(zone.forbidsEntryAt(0));
    EXPECT_FALSE(zone.forbidsEntryAt(6 * 60));
    zone.alertFrom = 9 * 60;
    zone.alertTo   = 17 * 60;
    EXPECT_TRUE(zone.forbidsEntryAt(12 * 60));
    EXPECT_FALSE(zone.forbidsEntryAt(20 * 60));
    zone.type = ZoneType::Monitor;
    EXPECT_FALSE(zone.forbidsEntryAt(12 * 60));
}

TEST(ZoneMonitor, TimeLimitsApplyInsideTheirZoneOnly)
{
    ZoneMonitor monitor{};
    Zone bath{square("Bath", 0.4F, 0.6F, true, ZoneType::TimeLimit)};
    bath.maxStaySeconds = 90;
    monitor.setZones({bath});
    auto const areas{monitor.limitedAt({50.0F, 50.0F}, {100, 100})};
    ASSERT_EQ(areas.size(), 1U);
    EXPECT_EQ(areas.front().maxStayMs, 90000.0);
    EXPECT_TRUE(monitor.limitedAt({20.0F, 20.0F}, {100, 100}).empty());
    EXPECT_TRUE(monitor.forbiddenAt({50.0F, 50.0F}, {100, 100}, 0).empty());
    // Falls are still watched everywhere.
    EXPECT_EQ(monitor.coverageAt({20.0F, 20.0F}, {100, 100}).areas.size(), 1U);
}
}  // namespace
