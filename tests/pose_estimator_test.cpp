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

    // The crop is 25 % larger: 250 pixels for 56 rows, starting at y = 75.
    float const scale{250.0F / 56.0F};
    auto const& joints{poses[0].keypoints};
    EXPECT_NEAR(joints[0].x, 340.0F, 1.0F);
    EXPECT_NEAR(joints[0].y, 75.0F + 6.0F * scale, 1.0F);
    EXPECT_NEAR(joints[2].x - joints[1].x, 14.0F * 187.5F / 40.0F, 0.5F);
    // The neck is added between the shoulders.
    EXPECT_FLOAT_EQ(joints[13].x, (joints[1].x + joints[2].x) / 2.0F);
    EXPECT_FLOAT_EQ(joints[13].y, joints[1].y);
}

// The crop then reaches over the edge of the picture.
TEST(PoseEstimator, PeopleAtTheEdgeKeepTheirProportions)
{
    PoseEstimator estimator{};
    ASSERT_NO_THROW(estimator.load(std::string{ZONEGUARD_TEST_DATA} + "/pose_only/pose.onnx"));
    Detection person{};
    person.x2 = 80.0F;
    person.y2 = 200.0F;
    Poses const poses{estimator.estimate(cv::Mat(480, 640, CV_8UC3, cv::Scalar::all(255)), {person})};
    ASSERT_EQ(poses.size(), 1U);
    EXPECT_NEAR(poses[0].keypoints[0].x, 40.0F, 1.0F);
    EXPECT_NEAR(poses[0].keypoints[0].y, -25.0F + 6.0F * 250.0F / 56.0F, 1.0F);
}

TEST(PoseEstimator, NobodyMeansNoPoses)
{
    PoseEstimator estimator{};
    ASSERT_NO_THROW(estimator.load(std::string{ZONEGUARD_TEST_DATA} + "/clean/pose.onnx"));
    EXPECT_TRUE(estimator.estimate(cv::Mat(480, 640, CV_8UC3), {}).empty());
    EXPECT_FALSE(estimator.lastRunFailed());
}
}  // namespace
