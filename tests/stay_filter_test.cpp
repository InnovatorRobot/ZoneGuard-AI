#include "core/stay_filter.h"

#include <gtest/gtest.h>

namespace
{
using ZoneGuardAI::Core::StayFilter;

constexpr std::int32_t kBath{3};
constexpr double kMinute{60000.0};

/** Runs 5 pictures per second with a limit of 10 minutes and counts the alerts. */
struct Room
{
    int run(std::vector<std::int32_t> const& inside,
            double durationMs,
            std::vector<std::int32_t> const& outside = {})
    {
        std::vector<StayFilter::Person> people{};
        for (std::int32_t const id : inside)
        {
            people.push_back({id, {{kBath, 10.0 * kMinute}}});
        }
        for (std::int32_t const id : outside)
        {
            people.push_back({id, {}});
        }
        int alerts{0};
        for (double elapsed{0.0}; elapsed < durationMs; elapsed += 200.0)
        {
            timeMs += 200.0;
            filter.update(people, timeMs);
            for (std::int32_t const id : inside)
            {
                alerts += filter.hasJustReached(id, kBath) ? 1 : 0;
            }
        }
        return alerts;
    }

    StayFilter filter{};
    double timeMs{0.0};
};

TEST(StayFilter, ALongStayIsReportedOnce)
{
    Room room{};
    EXPECT_EQ(room.run({1}, 9.9 * kMinute), 0);
    EXPECT_FALSE(room.filter.isOver(1, kBath));
    EXPECT_EQ(room.run({1}, 30 * kMinute), 1);
    EXPECT_TRUE(room.filter.isOver(1, kBath));
}

TEST(StayFilter, LosingSightDoesNotStartTheTimeAgain)
{
    Room room{};
    int alerts{0};
    for (std::int32_t id{1}; id <= 6; ++id)  // another number every two minutes
    {
        alerts += room.run({id}, 100000);
        alerts += room.run({}, 20000);
    }
    EXPECT_EQ(alerts, 1);
}

TEST(StayFilter, LeavingStartsTheTimeAgain)
{
    Room room{};
    EXPECT_EQ(room.run({1}, 8 * kMinute), 0);
    EXPECT_EQ(room.run({}, 5000, {1}), 0);  // seen outside
    EXPECT_EQ(room.run({1}, 8 * kMinute), 0);
    EXPECT_EQ(room.run({}, 2 * kMinute), 0);  // nobody for a long time
    EXPECT_EQ(room.run({2}, 8 * kMinute), 0);
}

TEST(StayFilter, AMomentAtTheEdgeIsNotLeaving)
{
    Room room{};
    int alerts{0};
    for (int i{0}; i < 7; ++i)
    {
        alerts += room.run({1}, 1.5 * kMinute);
        alerts += room.run({}, 1000, {1});
    }
    EXPECT_EQ(alerts, 1);
}

TEST(StayFilter, SomebodyWhoWalksInDoesNotContinueAnotherStay)
{
    Room room{};
    EXPECT_EQ(room.run({1}, 9 * kMinute), 0);
    EXPECT_EQ(room.run({}, 5000, {2}), 0);  // 1 is out of sight, 2 comes from outside
    EXPECT_EQ(room.run({2}, 5 * kMinute), 0);
}

TEST(StayFilter, PeopleHaveTheirOwnTime)
{
    Room room{};
    EXPECT_EQ(room.run({1}, 6 * kMinute), 0);
    EXPECT_EQ(room.run({1, 2}, 6 * kMinute), 1);
    EXPECT_FALSE(room.filter.isOver(2, kBath));
    EXPECT_EQ(room.run({1, 2}, 6 * kMinute), 1);
}

TEST(StayFilter, NewNumbersAfterACameraOutageKeepTheTime)
{
    Room room{};
    EXPECT_EQ(room.run({1}, 9 * kMinute), 0);
    room.filter.forgetTracks();
    room.timeMs += 10000.0;
    EXPECT_EQ(room.run({1}, 2 * kMinute), 1);
}
}  // namespace
