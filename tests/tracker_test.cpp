#include "core/tracker.h"

#include <gtest/gtest.h>

namespace
{
using ZoneGuardAI::Core::TrackInput;
using ZoneGuardAI::Core::Tracker;

constexpr int kMaxAge{30};

TrackInput person(bool predicted = false)
{
    TrackInput input{};
    input.x1         = 100.0F;
    input.y1         = 100.0F;
    input.x2         = 180.0F;
    input.y2         = 280.0F;
    input.confidence = 0.9F;
    input.predicted  = predicted;
    return input;
}

void step(Tracker& tracker, std::vector<TrackInput> const& inputs)
{
    tracker.predict();
    tracker.update(inputs);
}

TEST(Tracker, ConfirmsAfterRealDetections)
{
    Tracker tracker{0.7F, kMaxAge, 3, 30};
    step(tracker, {person()});
    step(tracker, {person()});
    ASSERT_EQ(tracker.tracks().size(), 1U);
    EXPECT_FALSE(tracker.tracks().front().isConfirmed());
    step(tracker, {person()});
    EXPECT_TRUE(tracker.tracks().front().isConfirmed());
}

TEST(Tracker, PredictionsNeitherStartNorConfirmTracks)
{
    Tracker tracker{0.7F, kMaxAge, 3, 30};
    step(tracker, {person(true)});
    EXPECT_TRUE(tracker.tracks().empty());

    step(tracker, {person()});
    for (int i{0}; i < 10; ++i)
    {
        step(tracker, {person(true)});
    }
    ASSERT_EQ(tracker.tracks().size(), 1U);
    EXPECT_FALSE(tracker.tracks().front().isConfirmed());
}

TEST(Tracker, PredictionsBridgeAShortGapButExpire)
{
    Tracker tracker{0.7F, kMaxAge, 3, 30};
    for (int i{0}; i < 5; ++i)
    {
        step(tracker, {person()});
    }
    int const id{tracker.tracks().front().id()};

    for (int i{0}; i < kMaxAge; ++i)
    {
        step(tracker, {person(true)});
    }
    ASSERT_EQ(tracker.tracks().size(), 1U);
    step(tracker, {person()});  // detector finds the person again
    EXPECT_EQ(tracker.tracks().front().id(), id);
    EXPECT_EQ(tracker.tracks().front().timeSinceDetection(), 0);

    for (int i{0}; i < kMaxAge + 1; ++i)
    {
        step(tracker, {person(true)});
    }
    EXPECT_TRUE(tracker.tracks().empty());
}
}  // namespace
