#include "core/pipeline.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <thread>

#include <gtest/gtest.h>

namespace
{
using ZoneGuardAI::Core::Alert;
using ZoneGuardAI::Core::Pipeline;
using ZoneGuardAI::Core::AlertType;
using ZoneGuardAI::Core::Zone;
using ZoneGuardAI::Core::ZoneType;
using Counts = std::map<std::string, int>;

std::string dataDir(std::string const& name)
{
    return (std::filesystem::path{ZONEGUARD_TEST_DATA} / name).string();  // or a full path
}

// Runs the real pipeline on stand-in models. They see somebody in the middle who
// stands in a white picture and lies in a grey one with a white edge. Black is empty.
class PipelineTest : public ::testing::Test
{
 protected:
    void start(std::string const& models)
    {
        ASSERT_TRUE(pipeline_.loadModels(dataDir(models)));
        pipeline_.setDropOldFrames(false);
        pipeline_.setAlertCooldownMs(0);
        pipeline_.setAlertCallback([this](Alert const& alert) {
            std::lock_guard<std::mutex> lock{mutex_};
            ++alerts_[alert.zoneName];
            if (first_alert_ms_ < 0)
            {
                first_alert_ms_ = processing_ms_;
            }
            last_type_ = alert.type;
        });
        pipeline_.setHealthCallback([this](std::string const& problem) {
            std::lock_guard<std::mutex> lock{mutex_};
            problems_.push_back(problem);
        });
        pipeline_.setFrameCallback([this](cv::Mat const& frame,
                                           std::vector<std::int32_t> const& zoneIds) {
            std::lock_guard<std::mutex> lock{mutex_};
            frame.copyTo(last_frame_);
            alarm_zone_ids_ = zoneIds;
            ++processed_;
            processing_ms_ += frame_ms_;
        });
        pipeline_.setLowFrameRateCallback([this](double fps) {
            std::lock_guard<std::mutex> lock{mutex_};
            low_rates_.push_back(fps);
        });
        pipeline_.start();
    }

    enum class Scene
    {
        Empty,
        Standing,
        Lying
    };

    // Processes `count` frames and returns the alerts they raised, per zone.
    Counts feed(Scene scene, int count)
    {
        int target{0};
        {
            std::lock_guard<std::mutex> lock{mutex_};
            alerts_.clear();
            target = processed_ + count;
        }
        int const brightness{scene == Scene::Standing ? 255 : scene == Scene::Lying ? 100 : 0};
        cv::Mat frame(384, 384, CV_8UC3, cv::Scalar::all(brightness));
        if (scene == Scene::Lying)
        {
            frame.rowRange(0, 4) = cv::Scalar::all(255);
        }
        for (int i{0}; i < count; ++i)
        {
            submitted_ms_ += frame_ms_;
            pipeline_.submit(frame, submitted_ms_);
        }

        auto const deadline{std::chrono::steady_clock::now() + std::chrono::seconds(60)};
        while (std::chrono::steady_clock::now() < deadline)
        {
            {
                std::lock_guard<std::mutex> lock{mutex_};
                if (processed_ >= target)
                {
                    return alerts_;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        ADD_FAILURE() << "Timed out waiting for frames";
        return {};
    }

    // Somebody stands for 10 frames and then lies for `count` frames.
    Counts fall(int count)
    {
        EXPECT_TRUE(feed(Scene::Standing, 10).empty());
        return feed(Scene::Lying, count);
    }

    std::vector<std::string> problems()
    {
        std::lock_guard<std::mutex> lock{mutex_};
        return problems_;
    }

    // Declared before the pipeline so callbacks never outlive them.
    std::mutex mutex_{};
    Counts alerts_{};
    std::vector<std::string> problems_{};
    std::vector<std::int32_t> alarm_zone_ids_{};  // of the last frame
    cv::Mat last_frame_{};
    int processed_{0};
    int frame_ms_{40};  // set before feeding
    std::int64_t submitted_ms_{0};
    std::int64_t processing_ms_{0};
    std::int64_t first_alert_ms_{-1};
    AlertType last_type_{AlertType::Fall};
    std::vector<double> low_rates_{};
    Pipeline pipeline_{};
};

Zone square(std::string const& name, float from, float to, ZoneType type = ZoneType::Monitor)
{
    return Zone{name, {{from, from}, {to, from}, {to, to}, {from, to}}, true, type};
}

TEST_F(PipelineTest, FallAlertsOnTheFullFrameByDefault)
{
    start("clean");
    Counts const alerts{fall( 40)};
    ASSERT_EQ(alerts.size(), 1U);
    EXPECT_GT(alerts.at("Full frame"), 0);
    EXPECT_TRUE(problems().empty());
}

// One frame passes before the shoulders are believed, and a fall must last five.
TEST_F(PipelineTest, FallMustLastSeveralFrames)
{
    start("clean");
    EXPECT_EQ(fall(60)["Full frame"], 55);
}

// Two people who stand close together must not become one.
TEST_F(PipelineTest, NeighboursEachRaiseAlerts)
{
    start("two_people");
    EXPECT_EQ(fall( 60)["Full frame"], 2 * 55);
}

TEST_F(PipelineTest, FallSettingsAreApplied)
{
    pipeline_.setFallSettings({0.0});  // at once
    start("clean");
    EXPECT_EQ(fall(60)["Full frame"], 59);
    feed(Scene::Empty, 60);
    pipeline_.setFallSettings({1000.0});
    EXPECT_TRUE(fall(24).empty());
    EXPECT_FALSE(feed(Scene::Lying, 10).empty());
}

TEST_F(PipelineTest, FallAlertsAfterALongQuietTime)
{
    start("clean");
    feed(Scene::Empty, 200);  // the detector now only looks from time to time
    feed(Scene::Standing, 20);
    EXPECT_FALSE(feed(Scene::Lying, 30).empty());
}

TEST_F(PipelineTest, NoAlertsAfterThePersonLeaves)
{
    start("clean");
    ASSERT_FALSE(fall( 40).empty());
    EXPECT_TRUE(feed(Scene::Empty, 60).empty());
}

// In an older demo video the detector reports nobody for almost the whole clip,
// including the fall; only the pose model still sees the person.
TEST_F(PipelineTest, KeepsAlertingWhenOnlyThePoseModelSeesThePerson)
{
    start("pose_only");
    ASSERT_FALSE(fall( 40).empty());
    EXPECT_EQ(feed(Scene::Empty, 100)["Full frame"], 100);
}

TEST_F(PipelineTest, FallOutsideTheDrawnZoneDoesNotAlert)
{
    pipeline_.setZones({square("Corner", 0.0F, 0.2F)});
    start("clean");
    EXPECT_TRUE(fall( 40).empty());
}

TEST_F(PipelineTest, FallInOverlappingZonesAlertsForEach)
{
    pipeline_.setZones({square("A", 0.0F, 0.8F), square("B", 0.3F, 1.0F)});
    start("clean");
    Counts const alerts{fall( 40)};
    ASSERT_EQ(alerts.size(), 2U);
    EXPECT_EQ(alerts.at("A"), alerts.at("B"));
}

TEST_F(PipelineTest, ModelFailureStaysReportedWhileNobodyIsInView)
{
    std::vector<std::string> const expected{"The pose model keeps failing"};
    start("failing_pose");
    feed(Scene::Standing, 60);
    EXPECT_EQ(problems(), expected);
    feed(Scene::Empty, 10);  // the pose model does not run, so it has not recovered
    EXPECT_EQ(problems(), expected);
}

TEST_F(PipelineTest, RecoveredModelClearsTheProblem)
{
    start("failing_detector");  // fails on bright frames only
    feed(Scene::Standing, 10);
    EXPECT_EQ(problems(), std::vector<std::string>{"The detector model keeps failing"});
    feed(Scene::Empty, 1);
    EXPECT_EQ(problems(), (std::vector<std::string>{"The detector model keeps failing", ""}));
}

TEST_F(PipelineTest, ResetStartsWithACleanState)
{
    start("clean");
    pipeline_.setAlertCooldownMs(60000);
    EXPECT_EQ(fall(60)["Full frame"], 1);  // the rest is within the cooldown

    // New video: somebody who lies there from the start has not fallen. Track IDs start
    // again too, and the old cooldown must not silence the new person.
    pipeline_.reset();
    EXPECT_TRUE(feed(Scene::Lying, 60).empty());
    pipeline_.reset();
    EXPECT_EQ(fall(60)["Full frame"], 1);
}

// The fall must last 0.2 s, whatever the camera delivers.
class PipelineFrameRateTest : public PipelineTest, public ::testing::WithParamInterface<int>
{};

TEST_P(PipelineFrameRateTest, AlertsAtTheSameTime)
{
    frame_ms_ = 1000 / GetParam();
    start("clean");
    EXPECT_FALSE(fall(GetParam()).empty());
    std::int64_t const afterMs{first_alert_ms_ - 10 * frame_ms_};
    EXPECT_GE(afterMs, 200);
    EXPECT_LE(afterMs, 310);
    EXPECT_TRUE(low_rates_.empty());
}

INSTANTIATE_TEST_SUITE_P(Fps, PipelineFrameRateTest, ::testing::Values(10, 15, 30));

TEST_F(PipelineTest, LowFrameRateIsReportedUntilItRecovers)
{
    start("clean");
    frame_ms_ = 250;
    feed(Scene::Empty, 40);
    ASSERT_EQ(low_rates_.size(), 1U);
    EXPECT_NEAR(low_rates_.front(), 4.0, 0.5);
    frame_ms_ = 50;
    feed(Scene::Empty, 130);
    ASSERT_EQ(low_rates_.size(), 2U);
    EXPECT_EQ(low_rates_.back(), 0.0);
}

TEST_F(PipelineTest, LongLieRaisesItsOwnAlertType)
{
    start("clean");
    frame_ms_ = 100;
    EXPECT_TRUE(feed(Scene::Lying, 100).empty());
    EXPECT_FALSE(feed(Scene::Lying, 30).empty());
    EXPECT_EQ(last_type_, AlertType::PersonOnGround);
}

TEST_F(PipelineTest, FramesNameTheZonesInAlarm)
{
    Zone bed{square("Bed", 0.2F, 0.8F)};
    bed.id = 3;
    Zone corner{square("Corner", 0.0F, 0.1F)};
    corner.id = 4;
    pipeline_.setZones({bed, corner});
    start("clean");
    fall( 40);
    EXPECT_EQ(alarm_zone_ids_, std::vector<std::int32_t>{3});
    feed(Scene::Empty, 60);
    EXPECT_TRUE(alarm_zone_ids_.empty());
}

TEST_F(PipelineTest, LyingInARestZoneRaisesNoAlert)
{
    pipeline_.setZones({square("Room", 0.0F, 1.0F), square("Bed", 0.2F, 0.8F, ZoneType::Rest)});
    start("clean");
    frame_ms_ = 100;
    EXPECT_TRUE(feed(Scene::Lying, 200).empty());
}

TEST_F(PipelineTest, FallsAlertInARestZoneButNotInAnIgnoredOne)
{
    pipeline_.setZones({square("Bed", 0.2F, 0.8F, ZoneType::Rest)});
    start("clean");
    EXPECT_GT(fall( 40)["Bed"], 0);
    pipeline_.setZones({square("Bed", 0.2F, 0.8F, ZoneType::Ignore)});
    EXPECT_TRUE(fall( 40).empty());
}

// Without a graphics card, or with a typing mistake, everything runs on the CPU.
TEST_F(PipelineTest, UnavailableDeviceFallsBackToTheCpu)
{
    for (char const* const device : {"cuda", "toaster"})
    {
        setenv("ZONEGUARD_DEVICE", device, 1);
        bool const loaded{pipeline_.loadModels(dataDir("clean"))};
        unsetenv("ZONEGUARD_DEVICE");
        EXPECT_TRUE(loaded) << device;
    }
    pipeline_.setDropOldFrames(false);
    pipeline_.setFrameCallback([this](cv::Mat const&, std::vector<std::int32_t> const&) {
        std::lock_guard<std::mutex> lock{mutex_};
        ++processed_;
    });
    pipeline_.start();
    feed(Scene::Standing, 5);
    EXPECT_TRUE(problems().empty());
}

int pixelsOf(cv::Mat const& frame, cv::Scalar const& color)
{
    cv::Mat mask{};
    cv::inRange(frame, color, color, mask);
    return cv::countNonZero(mask);
}

// Without an alert, so that only the kind of action can colour the box. OpenCV uses
// blue, green, red.
TEST_F(PipelineTest, FallsAreDrawnInRedAndLyingInOrange)
{
    cv::Scalar const red{0, 0, 255};
    cv::Scalar const orange{0, 200, 255};
    pipeline_.setZones({square("Corner", 0.0F, 0.1F)});
    start("clean");
    feed(Scene::Standing, 20);
    EXPECT_EQ(pixelsOf(last_frame_, red) + pixelsOf(last_frame_, orange), 0);
    feed(Scene::Lying, 20);
    EXPECT_GT(pixelsOf(last_frame_, red), 500);
    EXPECT_EQ(pixelsOf(last_frame_, orange), 0);
    feed(Scene::Lying, 60);  // the fall is over
    EXPECT_GT(pixelsOf(last_frame_, orange), 500);
    EXPECT_EQ(pixelsOf(last_frame_, red), 0);
}

TEST(PipelineModels, MissingModelsAreNamed)
{
    Pipeline pipeline{};
    EXPECT_FALSE(pipeline.loadModels("/nonexistent"));
    ASSERT_EQ(pipeline.modelProblems().size(), 2U);
    EXPECT_EQ(pipeline.modelProblems().front().path, "/nonexistent/detector.onnx");
    EXPECT_EQ(pipeline.modelProblems().front().reason, "");
    EXPECT_TRUE(pipeline.loadModels(dataDir("clean")));
    EXPECT_TRUE(pipeline.modelProblems().empty());
}

TEST_F(PipelineTest, StandingRaisesNoAlert)
{
    std::atomic<int> people{0};
    pipeline_.setResultCallback([&](cv::Mat const&, auto const& seen, auto const&) {
        people = static_cast<int>(seen.size());
    });
    start("clean");
    EXPECT_TRUE(feed(Scene::Standing, 300).empty());
    EXPECT_EQ(people, 1);
}

// The person stands in the middle, their feet near the lower edge of the box.
TEST_F(PipelineTest, EnteringANoEntryZoneAlertsOncePerVisit)
{
    Zone floor{square("Floor", 0.6F, 0.9F, ZoneType::NoEntry)};
    floor.polygon = {{0.3F, 0.6F}, {0.7F, 0.6F}, {0.7F, 0.9F}, {0.3F, 0.9F}};
    floor.id      = 5;
    Zone wall{floor};  // only the upper body is in front of it
    wall.name    = "Wall";
    wall.id      = 6;
    wall.polygon = {{0.3F, 0.1F}, {0.7F, 0.1F}, {0.7F, 0.5F}, {0.3F, 0.5F}};
    pipeline_.setZones({floor, wall});
    start("clean");
    EXPECT_EQ(feed(Scene::Standing, 100), (Counts{{"Floor", 1}}));
    EXPECT_EQ(last_type_, AlertType::Entry);
    EXPECT_EQ(alarm_zone_ids_, std::vector<std::int32_t>{5});
}

TEST_F(PipelineTest, StayingTooLongAlertsOnceAndSurvivesAnOutage)
{
    Zone bath{square("Bath", 0.0F, 1.0F, ZoneType::TimeLimit)};
    bath.id             = 5;
    bath.maxStaySeconds = 10;
    pipeline_.setZones({bath});
    start("clean");
    EXPECT_TRUE(feed(Scene::Standing, 200).empty());  // 8 seconds
    pipeline_.resetAfterOutage(6000);
    EXPECT_EQ(feed(Scene::Standing, 400), (Counts{{"Bath", 1}}));
    EXPECT_EQ(last_type_, AlertType::LongStay);
    EXPECT_EQ(alarm_zone_ids_, std::vector<std::int32_t>{5});
    pipeline_.reset();  // another source
    EXPECT_TRUE(feed(Scene::Standing, 200).empty());
}

TEST_F(PipelineTest, NobodySeenForTooLongAlertsOnce)
{
    Zone room{square("Room", 0.0F, 1.0F, ZoneType::Absence)};
    room.id                = 5;
    room.maxAbsenceSeconds = 10;
    pipeline_.setZones({room});
    start("clean");
    EXPECT_TRUE(feed(Scene::Empty, 200).empty());  // 8 seconds
    feed(Scene::Standing, 25);                         // somebody walks through
    EXPECT_TRUE(feed(Scene::Empty, 200).empty());
    pipeline_.resetAfterOutage(60000);  // nothing could be seen, so this does not count
    EXPECT_TRUE(feed(Scene::Empty, 25).empty());
    EXPECT_EQ(feed(Scene::Empty, 200), (Counts{{"Room", 1}}));
    EXPECT_EQ(last_type_, AlertType::Absence);
    EXPECT_EQ(alarm_zone_ids_, std::vector<std::int32_t>{5});
    feed(Scene::Standing, 25);
    EXPECT_TRUE(alarm_zone_ids_.empty());
}

TEST_F(PipelineTest, AFailingModelDoesNotMeanThatNobodyIsThere)
{
    Zone room{square("Room", 0.0F, 1.0F, ZoneType::Absence)};
    room.id                = 5;
    room.maxAbsenceSeconds = 10;
    pipeline_.setZones({room});
    start("failing_detector");  // fails on bright frames only
    EXPECT_TRUE(feed(Scene::Standing, 400).empty());
    EXPECT_EQ(feed(Scene::Empty, 300), (Counts{{"Room", 1}}));
}
}  // namespace
