#include "core/duplicates.h"

#include <gtest/gtest.h>

namespace
{
using ZoneGuardAI::Core::removeDuplicatePeople;
using ZoneGuardAI::Core::TrackInput;

// A person of 100x200 whose 14 joints are spread over the box.
TrackInput person(float left, float confidence, bool predicted = false, float jointScore = 0.8F)
{
    TrackInput input{};
    input.x1         = left;
    input.y1         = 100.0F;
    input.x2         = left + 100.0F;
    input.y2         = 300.0F;
    input.confidence = confidence;
    input.predicted  = predicted;
    for (int i{0}; i < 14; ++i)
    {
        float const step{static_cast<float>(i)};
        input.keypoints.keypoints.push_back(
            {left + 20.0F + (i % 2 == 0 ? 0.0F : 60.0F), 110.0F + 13.0F * step, jointScore});
    }
    return input;
}

TEST(Duplicates, NeighboursStayApart)
{
    // The boxes overlap by 54 %, but the skeletons are different.
    EXPECT_EQ(removeDuplicatePeople({person(100.0F, 0.9F), person(130.0F, 0.8F)}).size(), 2U);
}

TEST(Duplicates, OnePersonFoundTwiceIsKeptOnce)
{
    auto const kept{removeDuplicatePeople({person(105.0F, 0.6F), person(100.0F, 0.9F)})};
    ASSERT_EQ(kept.size(), 1U);
    EXPECT_FLOAT_EQ(kept.front().confidence, 0.9F);
}

TEST(Duplicates, HalfABoxOfTheSamePersonIsDropped)
{
    TrackInput upperBody{person(100.0F, 0.6F)};
    upperBody.y2 = 190.0F;  // overlaps by less than half, same skeleton
    EXPECT_EQ(removeDuplicatePeople({person(100.0F, 0.9F), upperBody}).size(), 1U);
}

TEST(Duplicates, ADetectionReplacesThePrediction)
{
    // Even when the predicted box scored higher.
    auto const kept{removeDuplicatePeople({person(130.0F, 0.9F, true), person(100.0F, 0.5F)})};
    ASSERT_EQ(kept.size(), 1U);
    EXPECT_FALSE(kept.front().predicted);
}

TEST(Duplicates, APredictionElsewhereStays)
{
    EXPECT_EQ(removeDuplicatePeople({person(100.0F, 0.9F), person(180.0F, 0.5F, true)}).size(), 2U);
}

TEST(Duplicates, BoxesDecideWithoutASkeleton)
{
    EXPECT_EQ(removeDuplicatePeople(
                  {person(100.0F, 0.9F, false, 0.0F), person(130.0F, 0.8F, false, 0.0F)})
                  .size(),
              1U);
}

TEST(Duplicates, NobodyIsFine)
{
    EXPECT_TRUE(removeDuplicatePeople({}).empty());
}
}  // namespace
