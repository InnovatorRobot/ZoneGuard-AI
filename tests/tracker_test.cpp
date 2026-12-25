#include "core/tracker.h"

#include <algorithm>

#include <gtest/gtest.h>

namespace
{
using ZoneGuardAI::Core::TrackInput;
using ZoneGuardAI::Core::Tracker;

constexpr int kMaxAge{30};  // frames, 1.2 s
constexpr double kFrameMs{40.0};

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

void step(Tracker& tracker, std::vector<TrackInput> const& inputs, double elapsedMs = kFrameMs)
{
    tracker.advance(elapsedMs);
    tracker.observe(inputs);
}

TEST(Tracker, ConfirmsAfterRealDetections)
{
    Tracker tracker{};
    step(tracker, {person()});
    step(tracker, {person()});
    ASSERT_EQ(tracker.tracks().size(), 1U);
    EXPECT_FALSE(tracker.tracks().front().isConfirmed());
    step(tracker, {person()});
    EXPECT_TRUE(tracker.tracks().front().isConfirmed());
}

TEST(Tracker, PredictionsNeverStartTracks)
{
    Tracker tracker{};
    step(tracker, {person(true)});
    EXPECT_TRUE(tracker.tracks().empty());
}

TEST(Tracker, PoseConfirmedPredictionsKeepTheTrack)
{
    Tracker tracker{};
    step(tracker, {person()});
    int const id{tracker.tracks().front().id()};

    // One detection, then a detector that misses the person for a long time.
    for (int i{0}; i < 10 * kMaxAge; ++i)
    {
        step(tracker, {person(true)});
    }
    ASSERT_EQ(tracker.tracks().size(), 1U);
    EXPECT_EQ(tracker.tracks().front().id(), id);
    EXPECT_TRUE(tracker.tracks().front().isConfirmed());
}

TEST(Tracker, ExpiresWithoutMeasurements)
{
    Tracker tracker{};
    for (int i{0}; i < 5; ++i)
    {
        step(tracker, {person()});
    }
    for (int i{0}; i < kMaxAge; ++i)
    {
        step(tracker, {});
    }
    EXPECT_EQ(tracker.tracks().size(), 1U);
    step(tracker, {});
    EXPECT_TRUE(tracker.tracks().empty());
}

TEST(Tracker, ExpiryIsATimeNotAFrameCount)
{
    for (double const frameMs : {16.0, 100.0})
    {
        Tracker tracker{};
        for (int i{0}; i < 5; ++i)
        {
            step(tracker, {person()}, frameMs);
        }
        for (double elapsed{frameMs}; elapsed <= 1200.0; elapsed += frameMs)
        {
            step(tracker, {}, frameMs);
        }
        ASSERT_EQ(tracker.tracks().size(), 1U) << frameMs;

        // Even after many missed frames the returning person keeps their track.
        Tracker returning{tracker};
        step(returning, {person()}, 1.0);
        ASSERT_EQ(returning.tracks().size(), 1U) << frameMs;
        EXPECT_EQ(returning.tracks().front().id(), tracker.tracks().front().id()) << frameMs;

        step(tracker, {}, frameMs);
        EXPECT_TRUE(tracker.tracks().empty()) << frameMs;
    }
}

// Someone speeds up steadily, as in a fall. The last 1.16 s must look the same
// to the action model at every camera frame rate.
TEST(Tracker, PoseWindowDoesNotDependOnTheFrameRate)
{
    for (int const fps : {10, 15, 25, 30, 60})
    {
        Tracker tracker{};
        double const frameMs{1000.0 / fps};
        auto const heightAt = [](double timeMs) {
            return static_cast<float>(100.0 * (timeMs / 1000.0) * (timeMs / 1000.0));
        };
        for (int i{0}; i <= 2 * fps; ++i)
        {
            TrackInput input{person()};
            input.keypoints.keypoints.push_back({0.0F, heightAt(i * frameMs), 1.0F});
            step(tracker, {input}, i == 0 ? 0.0 : frameMs);
            if (i * frameMs < 1100.0)
            {
                EXPECT_TRUE(tracker.tracks().front().poseWindow(30, 40.0).empty()) << fps;
            }
        }

        auto const window{tracker.tracks().front().poseWindow(30, 40.0)};
        ASSERT_EQ(window.size(), 30U) << fps;
        for (int i{0}; i < 30; ++i)
        {
            EXPECT_NEAR(window[i].keypoints.front().y, heightAt(2000.0 - (29 - i) * 40.0), 0.3F)
                << fps << " FPS, pose " << i;
        }
    }
}

// Joining the closest pair first would give the right person the box of the left
// one, so all pairs must be compared together.
TEST(Tracker, NeighboursKeepTheirNumbers)
{
    auto const at = [](float left) {
        TrackInput input{person()};
        input.x1 = left;
        input.x2 = left + 80.0F;
        return input;
    };
    Tracker tracker{};
    for (int i{0}; i < 5; ++i)
    {
        step(tracker, {at(100.0F), at(140.0F)});
    }
    ASSERT_EQ(tracker.tracks().size(), 2U);
    int const left{tracker.tracks()[0].id()};
    int const right{tracker.tracks()[1].id()};

    // Both jump to the right; the left one lands closer to where the right one was.
    step(tracker, {at(163.0F), at(125.0F)});
    ASSERT_EQ(tracker.tracks().size(), 2U);
    EXPECT_EQ(tracker.tracks()[0].id(), left);
    EXPECT_EQ(tracker.tracks()[1].id(), right);
    EXPECT_LT(tracker.tracks()[0].box()[0], tracker.tracks()[1].box()[0]);
}

TrackInput lying(float left)
{
    TrackInput input{person()};
    input.x1 = left;
    input.x2 = left + 180.0F;
    input.y1 = 230.0F;
    input.y2 = 295.0F;
    return input;
}

// The poses before and during a fall are lost if the person gets a new number.
TEST(Tracker, FallingPeopleKeepTheirNumber)
{
    for (int const fps : {8, 15, 25})
    {
        Tracker tracker{};
        TrackInput const from{person()};
        TrackInput const to{lying(130.0F)};
        for (int i{0}; i <= 3 * fps; ++i)
        {
            // Stands for a second and then falls within 0.7 seconds.
            double const part{std::clamp((static_cast<double>(i) / fps - 1.0) / 0.7, 0.0, 1.0)};
            auto const between = [part](float first, float last) {
                return static_cast<float>(first + (last - first) * part * part);
            };
            TrackInput input{from};
            input.x1 = between(from.x1, to.x1);
            input.y1 = between(from.y1, to.y1);
            input.x2 = between(from.x2, to.x2);
            input.y2 = between(from.y2, to.y2);
            step(tracker, {input}, 1000.0 / fps);
        }
        ASSERT_EQ(tracker.tracks().size(), 1U) << fps;
        EXPECT_EQ(tracker.tracks().front().id(), 1) << fps;
    }
}

TEST(Tracker, SomebodyWhoFellUnseenIsRecognisedByTheirPlace)
{
    Tracker standing{};
    for (int i{0}; i < 25; ++i)
    {
        step(standing, {person()});
    }
    for (int i{0}; i < 18; ++i)
    {
        step(standing, {});
    }

    Tracker near{standing};
    step(near, {lying(60.0F)});
    ASSERT_EQ(near.tracks().size(), 1U);
    EXPECT_TRUE(near.tracks().front().isVisible());

    Tracker far{standing};
    step(far, {lying(300.0F)});
    ASSERT_EQ(far.tracks().size(), 2U);
    EXPECT_FALSE(far.tracks().front().isVisible());
}
}  // namespace
