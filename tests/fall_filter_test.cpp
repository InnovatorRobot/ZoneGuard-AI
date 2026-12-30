#include "core/fall_filter.h"

#include <string>

#include <gtest/gtest.h>

namespace
{
using ZoneGuardAI::Core::ActionKind;
using ZoneGuardAI::Core::FallFilter;
using ZoneGuardAI::Core::FallSettings;
using ZoneGuardAI::Core::FallState;

constexpr ActionKind kFall{ActionKind::Fall};
constexpr ActionKind kLying{ActionKind::Lying};
constexpr ActionKind kOther{ActionKind::Other};

constexpr double kFrameMs{40.0};

/** Feeds predictions for one person at a fixed frame rate. */
struct Person
{
    FallState feed(ActionKind kind, double durationMs, bool resting = false)
    {
        FallState state{FallState::Normal};
        for (double elapsed{0.0}; elapsed < durationMs; elapsed += frameMs)
        {
            timeMs += frameMs;
            state = filter.update(1, kind, timeMs, resting, settings);
        }
        return state;
    }

    double frameMs{kFrameMs};
    FallFilter filter{};
    FallSettings settings{};
    double timeMs{0.0};
};

TEST(FallFilter, OneFrameOfNoiseIsOnlySuspected)
{
    Person person{};
    EXPECT_EQ(person.feed(kOther, 400), FallState::Normal);
    EXPECT_EQ(person.feed(kFall, 40), FallState::Suspected);
    EXPECT_EQ(person.feed(kOther, 320), FallState::Normal);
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
        person.feed(kOther, 1000);
        double const start{person.timeMs};
        while (person.feed(kFall, 1) != FallState::Fallen && person.timeMs < start + 2000.0)
        {
        }
        EXPECT_GE(person.timeMs - start, 199.0) << fps;
        EXPECT_LE(person.timeMs - start, 270.0) << fps;
    }
}

TEST(FallFilter, OnePictureIsNeverEnoughAtALowFrameRate)
{
    Person person{500.0};
    person.feed(kOther, 2000);
    EXPECT_EQ(person.feed(kFall, 1), FallState::Suspected);
    EXPECT_EQ(person.feed(kFall, 1), FallState::Fallen);
}

TEST(FallFilter, ShortDisagreementDoesNotEndAFallButRecoveryDoes)
{
    Person person{};
    person.feed(kFall, 320);
    EXPECT_EQ(person.feed(kOther, 200), FallState::Fallen);
    EXPECT_NE(person.feed(kOther, 40), FallState::Fallen);
    EXPECT_EQ(person.feed(kOther, 80), FallState::Normal);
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
    person.feed(kOther, 2500);
    EXPECT_EQ(person.feed(kLying, 8000), FallState::Suspected);
}

TEST(FallFilter, MixedAnswersStillCountAsLying)
{
    Person person{};
    FallState state{FallState::Normal};
    for (int i{0}; i < 60; ++i)
    {
        person.feed(kLying, 120);
        state = person.feed(kOther, 80);
    }
    EXPECT_EQ(state, FallState::OnGround);
}

TEST(FallFilter, LyingIsNormalInARestZoneButFallsAreNot)
{
    Person person{};
    EXPECT_EQ(person.feed(kLying, 60000, true), FallState::Normal);
    // Rolling out of bed starts the lying time from zero.
    EXPECT_EQ(person.feed(kLying, 5000), FallState::Suspected);
    person.feed(kOther, 3000);
    EXPECT_EQ(person.feed(kFall, 400, true), FallState::Fallen);
}

TEST(FallFilter, TracksAreIndependentAndForgotten)
{
    Person person{};
    person.feed(kFall, 320);
    EXPECT_EQ(person.filter.update(2, kOther, 0.0, false, person.settings),
              FallState::Normal);
    person.filter.keepOnly({2});
    EXPECT_EQ(person.filter.size(), 1U);
    EXPECT_EQ(person.feed(kFall, 40), FallState::Suspected);
}

// A trained model once gave these answers in a demo video while somebody fell and lay on
// a mat. A fall must be confirmed on the fifth and stay so to the end.
TEST(FallFilter, NoisyAnswersStillConfirmAFall)
{
    std::string const answers{"FFFFFOOOFFFLOFOFFFFFFOFFF"};
    Person person{};
    for (std::size_t i{0}; i < answers.size(); ++i)
    {
        ActionKind const kind{answers[i] == 'F'   ? kFall
                              : answers[i] == 'L' ? kLying
                                                  : kOther};
        EXPECT_EQ(person.feed(kind, kFrameMs) == FallState::Fallen, i >= 4U) << i;
    }
}
}  // namespace
