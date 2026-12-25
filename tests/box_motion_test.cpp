#include "core/box_motion.h"

#include <gtest/gtest.h>

namespace
{
using ZoneGuardAI::Core::BoxMotion;

cv::Vec4f boxAt(double left, double width = 80.0, double height = 180.0)
{
    return {static_cast<float>(left),
            100.0F,
            static_cast<float>(left + width),
            static_cast<float>(100.0 + height)};
}

// Somebody walks 100 pixels per second to the right.
BoxMotion walking(double frameMs)
{
    BoxMotion motion{boxAt(0.0)};
    for (double time{frameMs}; time <= 2000.0; time += frameMs)
    {
        motion.advance(frameMs);
        motion.correct(boxAt(time / 10.0));
    }
    return motion;
}

TEST(BoxMotion, LearnsTheSpeedAtEveryFrameRate)
{
    for (double const frameMs : {20.0, 40.0, 100.0})
    {
        BoxMotion motion{walking(frameMs)};
        EXPECT_NEAR(motion.speed().x, 100.0, 10.0) << frameMs;
        EXPECT_NEAR(motion.speed().y, 0.0, 1.0) << frameMs;
        float const last{motion.box()[0]};
        motion.advance(frameMs);
        EXPECT_NEAR(motion.box()[0], last + frameMs / 10.0, 2.0) << frameMs;
    }
}

TEST(BoxMotion, SomebodyUnseenDoesNotGlideAway)
{
    BoxMotion motion{walking(40.0)};
    float const last{motion.box()[0]};
    for (int i{0}; i < 300; ++i)  // 12 seconds, or 1200 pixels at full speed
    {
        motion.advance(40.0);
    }
    EXPECT_NEAR(motion.speed().x, 0.0, 1.0);
    EXPECT_GT(motion.box()[0], last + 150.0F);
    EXPECT_LT(motion.box()[0], last + 250.0F);
}

TEST(BoxMotion, OneLongStepIsTheSameAsManyShortOnes)
{
    BoxMotion once{walking(40.0)};
    BoxMotion often{once};
    once.advance(400.0);
    for (int i{0}; i < 10; ++i)
    {
        often.advance(40.0);
    }
    EXPECT_NEAR(once.box()[0], often.box()[0], 0.01);
}

TEST(BoxMotion, FollowsAChangeOfShape)
{
    BoxMotion motion{boxAt(100.0)};
    for (int i{0}; i < 10; ++i)
    {
        motion.advance(40.0);
        motion.correct(boxAt(100.0, 180.0, 60.0));
    }
    cv::Vec4f const box{motion.box()};
    EXPECT_NEAR(box[2] - box[0], 180.0, 5.0);
    EXPECT_NEAR(box[3] - box[1], 60.0, 5.0);
}
}  // namespace
