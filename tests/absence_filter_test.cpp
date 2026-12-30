#include "core/absence_filter.h"

#include <gtest/gtest.h>

namespace
{
using ZoneGuardAI::Core::AbsenceFilter;

constexpr std::int32_t kRoom{2};
constexpr double kMinute{60000.0};
constexpr double kLimit{240.0 * kMinute};

/** Looks once per second and counts the alerts. */
int look(AbsenceFilter& filter, double minutes, bool somebody, bool active = true)
{
    int alerts{0};
    for (double elapsed{0.0}; elapsed < minutes * kMinute; elapsed += 1000.0)
    {
        filter.update({{kRoom, kLimit, active, somebody}}, 1000.0);
        alerts += filter.hasJustReached(kRoom) ? 1 : 0;
    }
    return alerts;
}

TEST(AbsenceFilter, ALongAbsenceIsReportedOnce)
{
    AbsenceFilter filter{};
    EXPECT_EQ(look(filter, 239, false), 0);
    EXPECT_FALSE(filter.isOver(kRoom));
    EXPECT_EQ(look(filter, 600, false), 1);
    EXPECT_TRUE(filter.isOver(kRoom));
}

TEST(AbsenceFilter, SeeingSomebodyStartsTheTimeAgain)
{
    AbsenceFilter filter{};
    EXPECT_EQ(look(filter, 239, false), 0);
    EXPECT_EQ(look(filter, 0.01, true), 0);
    EXPECT_EQ(look(filter, 239, false), 0);
    EXPECT_EQ(look(filter, 2, false), 1);
    EXPECT_EQ(look(filter, 0.01, true), 0);
    EXPECT_FALSE(filter.isOver(kRoom));
    EXPECT_EQ(look(filter, 241, false), 1);  // the next absence counts again
}

TEST(AbsenceFilter, TheNightDoesNotCount)
{
    AbsenceFilter filter{};
    EXPECT_EQ(look(filter, 200, false), 0);
    EXPECT_EQ(look(filter, 600, false, false), 0);
    EXPECT_EQ(look(filter, 239, false), 0);  // from zero in the morning
    EXPECT_EQ(look(filter, 2, false), 1);
}

TEST(AbsenceFilter, ADeletedZoneIsForgotten)
{
    AbsenceFilter filter{};
    EXPECT_EQ(look(filter, 239, false), 0);
    filter.update({}, 1000.0);
    EXPECT_EQ(look(filter, 239, false), 0);
}
}  // namespace
