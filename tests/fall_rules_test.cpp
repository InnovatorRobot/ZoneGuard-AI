#include "core/fall_rules.h"

#include <cmath>

#include <gtest/gtest.h>

namespace
{
using ZoneGuardAI::Core::ActionKind;
using ZoneGuardAI::Core::FallRules;
using ZoneGuardAI::Core::Pose;

constexpr float kTorso{100.0F};

/**
 * A stick figure: the hips, the direction of the back from upright, and where the
 * ankles are from the hips. The shoulders are one torso away from the hips.
 */
struct Figure
{
    float hipsY{400.0F};
    float leanDegrees{0.0F};
    cv::Point2f ankles{0.0F, 170.0F};
};

Figure const kStanding{};
Figure const kSittingOnAChair{470.0F, 5.0F, {60.0F, 100.0F}};
Figure const kSittingOnTheFloor{560.0F, 10.0F, {120.0F, 10.0F}};
Figure const kOnTheFloor{565.0F, 88.0F, {-170.0F, 5.0F}};
Figure const kInBed{480.0F, 88.0F, {-170.0F, 5.0F}};

FallRules::Person person(Figure const& figure, std::int32_t id = 1, float x = 500.0F)
{
    float const angle{figure.leanDegrees * static_cast<float>(CV_PI) / 180.0F};
    cv::Point2f const hips{x, figure.hipsY};
    cv::Point2f const shoulders{hips +
                                cv::Point2f{std::sin(angle), -std::cos(angle)} * kTorso};
    cv::Point2f const ankles{hips + figure.ankles};
    Pose pose{};
    pose.keypoints.resize(ZoneGuardAI::Core::kJointsPerPose);
    for (std::size_t const side : {0U, 1U})
    {
        pose.keypoints[1U + side]  = {shoulders.x, shoulders.y, 0.8F};
        pose.keypoints[7U + side]  = {hips.x, hips.y, 0.8F};
        pose.keypoints[11U + side] = {ankles.x, ankles.y, 0.8F};
    }
    return {id, {x - 60.0F, shoulders.y, x + 60.0F, ankles.y}, pose};
}

/** Shows figures at 10 pictures per second and keeps the last answer. */
struct Scene
{
    ActionKind stay(Figure const& figure, double durationMs, std::int32_t id = 1)
    {
        ActionKind kind{ActionKind::Other};
        for (double elapsed{0.0}; elapsed < durationMs; elapsed += 100.0)
        {
            kind = show(figure, id);
        }
        return kind;
    }

    /** Moves from one figure to another. */
    ActionKind move(Figure const& from, Figure const& to, double durationMs)
    {
        ActionKind kind{ActionKind::Other};
        for (double elapsed{100.0}; elapsed <= durationMs; elapsed += 100.0)
        {
            auto const share = static_cast<float>(elapsed / durationMs);
            kind = show({from.hipsY + (to.hipsY - from.hipsY) * share,
                         from.leanDegrees + (to.leanDegrees - from.leanDegrees) * share,
                         from.ankles + (to.ankles - from.ankles) * share},
                        1);
        }
        return kind;
    }

    ActionKind show(Figure const& figure, std::int32_t id)
    {
        timeMs += 100.0;
        return rules.update({person(figure, id)}, timeMs, 720).front();
    }

    FallRules rules{};
    double timeMs{0.0};
};

TEST(FallRules, AFallIsRecognisedAndThenLying)
{
    Scene scene{};
    EXPECT_EQ(scene.stay(kStanding, 2000), ActionKind::Other);
    scene.move(kStanding, kOnTheFloor, 800);
    EXPECT_EQ(scene.stay(kOnTheFloor, 300), ActionKind::Fall);
    EXPECT_EQ(scene.stay(kOnTheFloor, 5000), ActionKind::Lying);
}

TEST(FallRules, SittingDownIsNoFall)
{
    for (Figure const& seat : {kSittingOnAChair, kSittingOnTheFloor})
    {
        Scene scene{};
        scene.stay(kStanding, 2000);
        scene.move(kStanding, seat, 800);
        EXPECT_EQ(scene.stay(seat, 500), ActionKind::Other);
        EXPECT_EQ(scene.stay(seat, 5000), ActionKind::Other);
    }
}

TEST(FallRules, GoingToBedIsLyingButNoFall)
{
    Scene scene{};
    scene.stay(kSittingOnAChair, 3000);
    scene.move(kSittingOnAChair, kInBed, 1000);
    for (int i{0}; i < 30; ++i)
    {
        EXPECT_EQ(scene.stay(kInBed, 100), ActionKind::Lying);
    }
}

TEST(FallRules, LyingDownSlowlyIsNoFall)
{
    Scene scene{};
    scene.stay(kStanding, 2000);
    scene.move(kStanding, kSittingOnTheFloor, 2000);
    scene.stay(kSittingOnTheFloor, 3000);
    scene.move(kSittingOnTheFloor, kOnTheFloor, 1000);
    EXPECT_EQ(scene.stay(kOnTheFloor, 300), ActionKind::Lying);
}

TEST(FallRules, ANewNumberDuringTheFallContinuesThePerson)
{
    Scene scene{};
    scene.stay(kStanding, 2000, 1);
    scene.timeMs += 500.0;  // not seen while falling
    EXPECT_EQ(scene.stay(kOnTheFloor, 300, 2), ActionKind::Fall);

    Scene late{};
    late.stay(kStanding, 2000, 1);
    late.timeMs += 3000.0;
    EXPECT_EQ(late.stay(kOnTheFloor, 300, 2), ActionKind::Lying);
}

TEST(FallRules, SomebodyStillInViewIsNotContinued)
{
    FallRules rules{};
    double timeMs{0.0};
    for (int i{0}; i < 20; ++i)
    {
        rules.update({person(kStanding, 1)}, timeMs += 100.0, 720);
    }
    std::vector<ActionKind> kinds{};
    for (int i{0}; i < 5; ++i)
    {
        // The new one comes first in the list.
        kinds = rules.update(
            {person(kOnTheFloor, 2, 560.0F), person(kStanding, 1)}, timeMs += 100.0, 720);
    }
    EXPECT_EQ(kinds, (std::vector<ActionKind>{ActionKind::Lying, ActionKind::Other}));
}

TEST(FallRules, AJointThatJumpsForOnePictureIsNoFall)
{
    Scene scene{};
    scene.stay(kInBed, 3000);
    EXPECT_EQ(scene.show(kStanding, 1), ActionKind::Other);
    EXPECT_EQ(scene.stay(kInBed, 100), ActionKind::Lying);
    EXPECT_EQ(scene.stay(kInBed, 1000), ActionKind::Lying);
}

TEST(FallRules, AnEmptyPoseIsIgnored)
{
    FallRules rules{};
    EXPECT_EQ(rules.update({{1, {}, {}}}, 100.0, 720),
              std::vector<ActionKind>{ActionKind::Other});
}
}  // namespace
