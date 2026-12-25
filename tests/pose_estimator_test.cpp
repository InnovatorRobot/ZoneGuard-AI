#include "core/pose_estimator.h"

#include <gtest/gtest.h>

namespace
{
using ZoneGuardAI::Core::Detection;
using ZoneGuardAI::Core::Pose;
using ZoneGuardAI::Core::Poses;
using ZoneGuardAI::Core::PoseEstimator;

// The stand-in model always finds the joints at the same places of the crop: the
// head at (20, 6), the shoulders at (13, 14) and (27, 14) of 40x56.
TEST(PoseEstimator, JointsAreMappedBackToTheWholePicture)
{
    PoseEstimator estimator{};
    ASSERT_NO_THROW(estimator.load(std::string{ZONEGUARD_TEST_DATA} + "/clean/pose.onnx"));

    Detection person{};
    person.x1 = 300.0F;
    person.y1 = 100.0F;
    person.x2 = 380.0F;
    person.y2 = 300.0F;
    cv::Mat const frame(480, 640, CV_8UC3, cv::Scalar::all(255));
    Poses const poses{estimator.estimate(frame, {person})};
    ASSERT_EQ(poses.size(), 1U);
    ASSERT_EQ(poses[0].keypoints.size(), 14U);

    // The crop is 15 % larger on each side in height: 260 pixels for 56 rows.
    float const scale{260.0F / 56.0F};
    auto const& joints{poses[0].keypoints};
    EXPECT_NEAR(joints[0].x, 340.0F, 1.0F);
    EXPECT_NEAR(joints[0].y, 70.0F + 6.0F * scale, 1.0F);
    EXPECT_NEAR(joints[2].x - joints[1].x, 14.0F * scale, 0.1F);
    // The neck is added between the shoulders.
    EXPECT_FLOAT_EQ(joints[13].x, (joints[1].x + joints[2].x) / 2.0F);
    EXPECT_FLOAT_EQ(joints[13].y, joints[1].y);
}

TEST(PoseEstimator, NobodyMeansNoPoses)
{
    PoseEstimator estimator{};
    ASSERT_NO_THROW(estimator.load(std::string{ZONEGUARD_TEST_DATA} + "/clean/pose.onnx"));
    EXPECT_TRUE(estimator.estimate(cv::Mat(480, 640, CV_8UC3), {}).empty());
    EXPECT_FALSE(estimator.lastRunFailed());
}
}  // namespace
