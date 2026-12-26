#include "core/action_recognizer.h"

#include <gtest/gtest.h>

namespace
{
using ZoneGuardAI::Core::ActionRecognizer;
using ZoneGuardAI::Core::Pose;

// 30 times the same pose. Joint 5 is on the left side.
std::deque<Pose> poses(float left, float top, float size)
{
    std::deque<Pose> result{};
    for (int frame{0}; frame < 30; ++frame)
    {
        Pose pose{};
        for (int joint{0}; joint < 14; ++joint)
        {
            float const step{static_cast<float>(joint) / 13.0F};
            float const x{joint == 5 ? 0.0F : static_cast<float>(joint % 2)};
            pose.keypoints.push_back({left + x * size, top + step * size, 0.5F});
        }
        result.push_back(pose);
    }
    return result;
}

class ActionRecognizerTest : public ::testing::Test
{
 protected:
    // The stand-in model scores the largest scaled coordinate, or the largest
    // movement when that is bigger.
    void SetUp() override
    {
        ASSERT_NO_THROW(
            recognizer_.load(std::string{ZONEGUARD_TEST_DATA} + "/action_probe/action.onnx"));
    }
    ActionRecognizer recognizer_{};
    cv::Size const size_{640, 480};
};

TEST_F(ActionRecognizerTest, PositionAndSizeInThePictureDoNotMatter)
{
    for (auto const& window : {poses(10.0F, 20.0F, 100.0F), poses(400.0F, 200.0F, 250.0F)})
    {
        auto const result{recognizer_.predict(window, size_)};
        ASSERT_TRUE(result.valid);
        EXPECT_EQ(result.classIndex, 0);
        EXPECT_NEAR(result.confidence, 1.0F, 1e-4F);  // scaled to -1..1
    }
}

TEST_F(ActionRecognizerTest, MovementIsTheDifferenceBetweenPoses)
{
    std::deque<Pose> window{poses(100.0F, 100.0F, 100.0F)};
    // In the last pose the hand jumps from the left to the right side.
    window.back().keypoints[5].x = 200.0F;
    auto const result{recognizer_.predict(window, size_)};
    ASSERT_TRUE(result.valid);
    EXPECT_EQ(result.name, "Fall Down");  // the class that stands for movement
    EXPECT_NEAR(result.confidence, 2.0F, 1e-4F);
}

TEST_F(ActionRecognizerTest, TooFewPosesGiveNoResult)
{
    std::deque<Pose> window{poses(100.0F, 100.0F, 100.0F)};
    window.pop_back();
    auto const result{recognizer_.predict(window, size_)};
    EXPECT_FALSE(result.valid);
    EXPECT_FALSE(result.failed);
}
}  // namespace
