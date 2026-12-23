#include "core/fall_filter.h"

#include <utility>

#include <gtest/gtest.h>

namespace
{
using ZoneGuardAI::Core::FallFilter;
using ZoneGuardAI::Core::FallSettings;
using ZoneGuardAI::Core::FallState;
using Labels = std::vector<std::pair<std::string, float>>;

std::string const kFall{"Fall Down"};
std::string const kLying{"Lying Down"};
std::string const kSitting{"Sitting"};

FallState feed(FallFilter& filter, std::string const& action, int count, float confidence = 0.9F)
{
    FallState state{FallState::Normal};
    for (int i{0}; i < count; ++i)
    {
        state = filter.update(1, action, confidence, FallSettings{}).state;
    }
    return state;
}

// Labels shown in assets/demo.gif while the person falls and lies on the mat,
// read from every third GIF frame.
Labels const kDemoFall{
    {kFall, 0.160F},    {kFall, 0.128F},    {kFall, 0.175F},    {kFall, 0.167F},
    {kFall, 0.125F},    {kSitting, 0.275F}, {kSitting, 0.273F}, {kSitting, 0.101F},
    {kFall, 0.137F},    {kFall, 0.099F},    {kFall, 0.104F},    {kLying, 0.110F},
    {kLying, 0.095F},   {kLying, 0.094F},   {kSitting, 0.111F}, {kFall, 0.127F},
    {kFall, 0.160F},    {kFall, 0.139F},    {kSitting, 0.129F}, {kLying, 0.099F},
    {kSitting, 0.085F}, {kFall, 0.096F},    {kSitting, 0.083F}, {kFall, 0.103F},
    {kFall, 0.094F},    {kFall, 0.067F},    {kFall, 0.116F},    {kFall, 0.136F},
    {kFall, 0.135F},    {kSitting, 0.138F}, {kFall, 0.273F},    {kFall, 0.316F},
    {kFall, 0.525F}};

int confirmedFrames(FallSettings const& settings)
{
    FallFilter filter{};
    int confirmed{0};
    for (auto const& [action, confidence] : kDemoFall)
    {
        confirmed +=
            filter.update(1, action, confidence, settings).state == FallState::Fallen ? 1 : 0;
    }
    return confirmed;
}

TEST(FallFilter, OneFrameOfNoiseIsOnlySuspected)
{
    FallFilter filter{};
    EXPECT_EQ(feed(filter, "Walking", 10), FallState::Normal);
    EXPECT_EQ(feed(filter, kFall, 1), FallState::Suspected);
    EXPECT_EQ(feed(filter, "Walking", 8), FallState::Normal);
}

TEST(FallFilter, SustainedFallIsConfirmed)
{
    FallFilter filter{};
    EXPECT_EQ(feed(filter, kFall, 4), FallState::Suspected);
    EXPECT_EQ(feed(filter, kLying, 1), FallState::Fallen);
}

TEST(FallFilter, ShortDisagreementDoesNotEndAFallButRecoveryDoes)
{
    FallFilter filter{};
    feed(filter, kFall, 8);
    EXPECT_EQ(feed(filter, kSitting, 5), FallState::Fallen);
    EXPECT_NE(feed(filter, "Walking", 1), FallState::Fallen);
    EXPECT_EQ(feed(filter, "Walking", 2), FallState::Normal);
}

TEST(FallFilter, EachFallClassHasItsOwnLimit)
{
    FallSettings settings{};
    settings.requiredFrames     = 1;
    settings.minFallConfidence  = 0.2F;
    settings.minLyingConfidence = 0.6F;
    FallFilter filter{};
    EXPECT_EQ(filter.update(1, kFall, 0.5F, settings).state, FallState::Fallen);
    EXPECT_EQ(filter.update(2, kLying, 0.5F, settings).state, FallState::Normal);
    EXPECT_EQ(filter.update(3, kLying, 0.7F, settings).state, FallState::Fallen);
}

TEST(FallFilter, TracksAreIndependentAndForgotten)
{
    FallFilter filter{};
    feed(filter, kFall, 8);
    EXPECT_EQ(filter.update(2, "Walking", 0.9F, FallSettings{}).state, FallState::Normal);
    filter.keepOnly({2});
    EXPECT_EQ(filter.size(), 1U);
    EXPECT_EQ(feed(filter, kFall, 1), FallState::Suspected);
}

TEST(FallFilter, DefaultsConfirmTheFallInTheDemo)
{
    // Confirmed on the fifth label and held to the end.
    EXPECT_EQ(confirmedFrames(FallSettings{}), static_cast<int>(kDemoFall.size()) - 4);
}

TEST(FallFilter, AHighConfidenceLimitWouldMissTheDemoFall)
{
    FallSettings strict{};
    strict.minFallConfidence  = 0.5F;
    strict.minLyingConfidence = 0.5F;
    EXPECT_EQ(confirmedFrames(strict), 0);
}
}  // namespace
