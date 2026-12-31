#include "engine/event_loop.h"

#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

namespace
{
using ZoneGuardAI::Engine::EventLoop;
using std::chrono::milliseconds;

TEST(EventLoop, RunsEverythingPostedBeforeTheEndInOrder)
{
    EventLoop loop{};
    std::vector<int> order{};
    std::thread other{[&] {
        for (int i{0}; i < 1000; ++i)
        {
            loop.post([&order, i] { order.push_back(i); });
        }
        loop.quit();
        loop.post([&order] { order.push_back(-1); });  // too late
    }};
    loop.run();
    other.join();
    ASSERT_EQ(order.size(), 1000U);
    EXPECT_EQ(order.front(), 0);
    EXPECT_EQ(order.back(), 999);
}

TEST(EventLoop, TimersRunOnceOrAgainAndCanBeStopped)
{
    EventLoop loop{};
    int once{0};
    int often{0};
    int never{0};
    loop.startTimer(milliseconds{20}, false, [&] { ++once; });
    std::int64_t const stopped{loop.startTimer(milliseconds{30}, false, [&] { ++never; })};
    std::int64_t const repeated{loop.startTimer(milliseconds{10}, true, [&] { ++often; })};
    loop.post([&] { loop.stopTimer(stopped); });
    loop.runFor(milliseconds{300});
    EXPECT_EQ(once, 1);
    EXPECT_EQ(never, 0);
    EXPECT_GE(often, 5);
    EXPECT_LE(often, 30);
    loop.stopTimer(repeated);
    int const before{often};
    loop.runFor(milliseconds{50});
    EXPECT_EQ(often, before);
}

TEST(EventLoop, TasksCannotHoldUpATimer)
{
    EventLoop loop{};
    bool rang{false};
    std::function<void()> const again{[&] {
        if (!rang)
        {
            loop.post(again);
        }
    }};
    loop.startTimer(milliseconds{20}, false, [&] { rang = true; });
    loop.post(again);
    loop.runFor(milliseconds{5000});
    EXPECT_TRUE(rang);
}
}  // namespace
