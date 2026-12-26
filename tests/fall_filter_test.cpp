#include "core/fall_filter.h"

#include <utility>

#include <gtest/gtest.h>

namespace
{
using ZoneGuardAI::Core::ActionKind;
using ZoneGuardAI::Core::FallFilter;
using ZoneGuardAI::Core::FallSettings;
using ZoneGuardAI::Core::FallState;
using Labels = std::vector<std::pair<std::string, float>>;

std::string const kFall{"Fall Down"};
std::string const kLying{"Lying Down"};
std::string const kSitting{"Sitting"};

ActionKind kindOf(std::string const& action)
{
    return action == kFall    ? ActionKind::Fall
           : action == kLying ? ActionKind::Lying
                              : ActionKind::Other;
}

constexpr double kFrameMs{40.0};

/** Feeds predictions for one person at a fixed frame rate. */
struct Person
{
    FallState feed(std::string const& action, double durationMs, bool resting = false)
    {
        FallState state{FallState::Normal};
        for (double elapsed{0.0}; elapsed < durationMs; elapsed += frameMs)
        {
            timeMs += frameMs;
            state = filter.update(1, kindOf(action), action, 0.9F, timeMs, resting, settings).state;
        }
        return state;
    }

    double frameMs{kFrameMs};
    FallFilter filter{};
    FallSettings settings{};
    double timeMs{0.0};
};

// Labels the real model gave in an older demo video while the person falls and lies
// on the mat, read from every third frame.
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
    double timeMs{0.0};
    for (auto const& [action, confidence] : kDemoFall)
    {
        timeMs += kFrameMs;
        auto const& status{filter.update(1, kindOf(action), action, confidence, timeMs, false, settings)};
        confirmed += status.state == FallState::Fallen ? 1 : 0;
    }
    return confirmed;
}

TEST(FallFilter, OneFrameOfNoiseIsOnlySuspected)
{
    Person person{};
    EXPECT_EQ(person.feed("Walking", 400), FallState::Normal);
    EXPECT_EQ(person.feed(kFall, 40), FallState::Suspected);
    EXPECT_EQ(person.feed("Walking", 320), FallState::Normal);
}

TEST(FallFilter, SustainedFallIsConfirmed)
{
    Person person{};
    EXPECT_EQ(person.feed(kFall, 160), FallState::Suspected);
    EXPECT_EQ(person.feed(kLying, 40), FallState::Fallen);
}

TEST(FallFilter, ConfirmationTakesTheSameTimeAtEveryFrameRate)
{
    for (int const fps : {10, 15, 25, 30, 60})
    {
        Person person{1000.0 / fps};
        person.feed("Walking", 1000);
        double const start{person.timeMs};
        while (person.feed(kFall, 1) != FallState::Fallen && person.timeMs < start + 2000.0)
        {
        }
        EXPECT_GE(person.timeMs - start, 199.0) << fps;
        EXPECT_LE(person.timeMs - start, 270.0) << fps;
    }
}

TEST(FallFilter, OnePredictionIsNeverEnoughAtALowFrameRate)
{
    Person person{500.0};
    person.feed("Walking", 2000);
    EXPECT_EQ(person.feed(kFall, 1), FallState::Suspected);
    EXPECT_EQ(person.feed(kFall, 1), FallState::Fallen);
}

TEST(FallFilter, ShortDisagreementDoesNotEndAFallButRecoveryDoes)
{
    Person person{};
    person.feed(kFall, 320);
    EXPECT_EQ(person.feed(kSitting, 200), FallState::Fallen);
    EXPECT_NE(person.feed("Walking", 40), FallState::Fallen);
    EXPECT_EQ(person.feed("Walking", 80), FallState::Normal);
}

TEST(FallFilter, LyingWithoutAFallIsReportedAfterAWhile)
{
    Person person{};
    EXPECT_EQ(person.feed(kLying, 9900), FallState::Suspected);
    EXPECT_EQ(person.feed(kLying, 200), FallState::OnGround);
}

TEST(FallFilter, GettingUpRestartsTheLyingTime)
{
    Person person{};
    person.feed(kLying, 8000);
    person.feed("Walking", 2500);
    EXPECT_EQ(person.feed(kLying, 8000), FallState::Suspected);
}

TEST(FallFilter, MixedLabelsStillCountAsLying)
{
    Person person{};
    FallState state{FallState::Normal};
    for (int i{0}; i < 60; ++i)
    {
        person.feed(kLying, 120);
        state = person.feed(kSitting, 80);
    }
    EXPECT_EQ(state, FallState::OnGround);
}

TEST(FallFilter, LyingIsNormalInARestZoneButFallsAreNot)
{
    Person person{};
    EXPECT_EQ(person.feed(kLying, 60000, true), FallState::Normal);
    // Rolling out of bed starts the lying time from zero.
    EXPECT_EQ(person.feed(kLying, 5000), FallState::Suspected);
    person.feed("Walking", 3000);
    EXPECT_EQ(person.feed(kFall, 400, true), FallState::Fallen);
}

TEST(FallFilter, EachFallClassHasItsOwnLimit)
{
    FallSettings settings{};
    settings.confirmMs          = 0.0;
    settings.lyingAlertMs       = 0.0;
    settings.minFallConfidence  = 0.2F;
    settings.minLyingConfidence = 0.6F;
    FallFilter filter{};
    EXPECT_EQ(filter.update(1, kindOf(kFall), kFall, 0.5F, 0.0, false, settings).state, FallState::Fallen);
    EXPECT_EQ(filter.update(2, kindOf(kLying), kLying, 0.5F, 0.0, false, settings).state, FallState::Normal);
    EXPECT_EQ(filter.update(3, kindOf(kLying), kLying, 0.7F, 0.0, false, settings).state, FallState::OnGround);
}

TEST(FallFilter, TracksAreIndependentAndForgotten)
{
    Person person{};
    person.feed(kFall, 320);
    EXPECT_EQ(person.filter.update(2, kindOf("Walking"), "Walking", 0.9F, 0.0, false, person.settings).state,
              FallState::Normal);
    person.filter.keepOnly({2});
    EXPECT_EQ(person.filter.size(), 1U);
    EXPECT_EQ(person.feed(kFall, 40), FallState::Suspected);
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
