#include "core/entry_filter.h"

#include <gtest/gtest.h>

namespace
{
using ZoneGuardAI::Core::EntryFilter;
using Ids = std::vector<std::int32_t>;

constexpr std::int32_t kPool{4};

/** Moves person 1 at 10 pictures per second and counts the entries. */
struct Walk
{
    int stay(Ids const& zones, double durationMs, double frameMs = 100.0)
    {
        int entries{0};
        for (double elapsed{0.0}; elapsed < durationMs; elapsed += frameMs)
        {
            timeMs += frameMs;
            entries += static_cast<int>(filter.update(1, zones, timeMs).size());
        }
        return entries;
    }

    EntryFilter filter{};
    double timeMs{0.0};
};

TEST(EntryFilter, AVisitIsReportedOnce)
{
    Walk walk{};
    EXPECT_EQ(walk.stay({}, 1000), 0);
    EXPECT_EQ(walk.stay({kPool}, 400), 0);
    EXPECT_FALSE(walk.filter.hasEntered(1, kPool));
    EXPECT_EQ(walk.stay({kPool}, 60000), 1);
    EXPECT_TRUE(walk.filter.hasEntered(1, kPool));
}

TEST(EntryFilter, ATremblingBoxAtTheEdgeIsNoEntry)
{
    Walk walk{};
    int entries{0};
    for (int i{0}; i < 100; ++i)
    {
        entries += walk.stay({kPool}, 200);
        entries += walk.stay({}, 200);
    }
    EXPECT_EQ(entries, 0);
}

TEST(EntryFilter, OnlyComingBackLaterCountsAgain)
{
    Walk walk{};
    EXPECT_EQ(walk.stay({kPool}, 1000), 1);
    EXPECT_EQ(walk.stay({}, 1000), 0);
    EXPECT_EQ(walk.stay({kPool}, 1000), 0);  // the same visit
    EXPECT_EQ(walk.stay({}, 2500), 0);
    EXPECT_FALSE(walk.filter.hasEntered(1, kPool));
    EXPECT_EQ(walk.stay({kPool}, 1000), 1);
}

TEST(EntryFilter, ALowFrameRateNeedsMoreThanOnePicture)
{
    Walk walk{};
    EXPECT_EQ(walk.stay({kPool}, 3000, 1000.0), 0);
    EXPECT_EQ(walk.stay({kPool}, 3000, 1000.0), 1);
}

TEST(EntryFilter, ZonesAndPeopleAreIndependent)
{
    Walk walk{};
    EXPECT_EQ(walk.stay({kPool, 5}, 1000), 2);
    EXPECT_FALSE(walk.filter.hasEntered(2, kPool));
    walk.filter.keepOnly({2});
    EXPECT_FALSE(walk.filter.hasEntered(1, kPool));
}
}  // namespace
