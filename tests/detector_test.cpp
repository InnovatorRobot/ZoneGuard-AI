#include "core/detector.h"

#include <gtest/gtest.h>

namespace
{
using ZoneGuardAI::Core::Detections;
using ZoneGuardAI::Core::Detector;

// The stand-in model reports two people who overlap by 29 %, each found twice.
TEST(Detector, KeepsTheBestBoxOfEachNeighbour)
{
    Detector detector{};
    ASSERT_NO_THROW(detector.load(std::string{ZONEGUARD_TEST_DATA} + "/two_people/detector.onnx"));
    detector.setExpand(0);

    cv::Mat const frame(384, 384, CV_8UC3, cv::Scalar::all(255));
    Detections const people{detector.detect(frame)};

    ASSERT_EQ(people.size(), 2U);
    EXPECT_FLOAT_EQ(people[0].x1, 130.0F);  // not averaged with the second box
    EXPECT_FLOAT_EQ(people[0].score, 1.0F);
    EXPECT_FLOAT_EQ(people[1].x1, 174.0F);
    EXPECT_FLOAT_EQ(people[1].score, 0.9F);
}
}  // namespace
