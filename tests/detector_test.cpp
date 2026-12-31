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

    cv::Mat const frame(384, 384, CV_8UC3, cv::Scalar::all(255));
    Detections const people{detector.detect(frame)};

    ASSERT_EQ(people.size(), 2U);
    EXPECT_NEAR(people[0].x1, 130.0F, 0.01F);  // not averaged with the second box
    EXPECT_FLOAT_EQ(people[0].score, 1.0F);
    EXPECT_NEAR(people[1].x1, 174.0F, 0.01F);
    EXPECT_FLOAT_EQ(people[1].score, 0.9F);
}

// A wide picture fills only the upper part of the input.
TEST(Detector, BoxesFitThePictureWhateverItsShape)
{
    Detector detector{};
    ASSERT_NO_THROW(detector.load(std::string{ZONEGUARD_TEST_DATA} + "/clean/detector.onnx"));
    Detections const people{detector.detect(cv::Mat(400, 768, CV_8UC3, cv::Scalar::all(255)))};
    ASSERT_EQ(people.size(), 1U);
    EXPECT_NEAR(people[0].x1, 304.0F, 0.01F);
    EXPECT_NEAR(people[0].y1, 204.0F, 0.01F);
    EXPECT_NEAR(people[0].x2, 464.0F, 0.01F);
    EXPECT_NEAR(people[0].y2, 400.0F, 0.01F);  // not below the picture
    EXPECT_TRUE(detector.detect(cv::Mat(400, 768, CV_8UC3, cv::Scalar::all(0))).empty());
}

// A model that only sees something in the upper left corner of the input: turning the
// picture brings another corner there.
TEST(Detector, ATurnedCopyFindsPeopleElsewhereAndMapsThemBack)
{
    Detector detector{};
    ASSERT_NO_THROW(detector.load(std::string{ZONEGUARD_TEST_DATA} + "/corner/detector.onnx"));
    cv::Mat const all(400, 800, CV_8UC3, cv::Scalar::all(0));
    auto const lit = [&](cv::Rect const& area) {
        cv::Mat frame{all.clone()};
        frame(area) = cv::Scalar::all(255);
        return frame;
    };
    // The person found is 100 wide and 200 high, in the corner that was looked at.
    auto const expectBox = [&](cv::Mat const& frame, cv::Rect2f const& box) {
        for (int i{0}; i < 5; ++i)  // the sides take turns
        {
            Detections const people{detector.detect(frame)};
            if (!people.empty())
            {
                EXPECT_EQ(people.size(), 1U);
                EXPECT_NEAR(people[0].x1, box.x, 0.1F);
                EXPECT_NEAR(people[0].y1, box.y, 0.1F);
                EXPECT_NEAR(people[0].x2, box.x + box.width, 0.1F);
                EXPECT_NEAR(people[0].y2, box.y + box.height, 0.1F);
                return;
            }
        }
        FAIL() << "nobody found";
    };
    expectBox(lit({0, 0, 40, 40}), {0, 0, 100, 200});       // upright
    expectBox(lit({0, 360, 40, 40}), {0, 300, 200, 100});   // clockwise
    expectBox(lit({760, 0, 40, 40}), {600, 0, 200, 100});   // counterclockwise
    for (int i{0}; i < 5; ++i)
    {
        EXPECT_TRUE(detector.detect(lit({760, 360, 40, 40})).empty());
    }

    // Whoever is found stays in view: only every fourth picture is searched elsewhere.
    cv::Mat const lying{lit({0, 360, 40, 40})};
    expectBox(lying, {0, 300, 200, 100});
    int seen{0};
    for (int i{0}; i < 40; ++i)
    {
        seen += detector.detect(lying).empty() ? 0 : 1;
    }
    EXPECT_EQ(seen, 30);
}
}  // namespace
