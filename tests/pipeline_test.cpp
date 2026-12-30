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

// Runs the real pipeline on stand-in models: a white frame shows one person in
// the middle, a black frame is empty, and the action is always "Fall Down".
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

    // Processes `count` frames and returns the alerts they raised, per zone.
    Counts feed(bool personVisible, int count)
    {
        int target{0};
        {
            std::lock_guard<std::mutex> lock{mutex_};
            alerts_.clear();
            target = processed_ + count;
        }
        cv::Mat const frame(384, 384, CV_8UC3, cv::Scalar::all(personVisible ? 255 : 0));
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
    Counts const alerts{feed(true, 40)};
    ASSERT_EQ(alerts.size(), 1U);
    EXPECT_GT(alerts.at("Full frame"), 0);
    EXPECT_TRUE(problems().empty());
}

// The action model needs 30 poses, so 60 frames give 31 fall predictions.
TEST_F(PipelineTest, FallMustLastSeveralFrames)
{
    start("clean");
    EXPECT_EQ(feed(true, 60)["Full frame"], 27);
}

// Two people who stand close together must not become one.
TEST_F(PipelineTest, NeighboursEachRaiseAlerts)
{
    start("two_people");
    EXPECT_EQ(feed(true, 60)["Full frame"], 2 * 27);
}

TEST_F(PipelineTest, FallSettingsAreApplied)
{
    pipeline_.setFallSettings({0.05F, 0.05F, 0.0});
    start("clean");
    EXPECT_EQ(feed(true, 60)["Full frame"], 31);
    pipeline_.setFallSettings({0.95F, 0.95F, 0.0});  // the stand-in model says 90 %
    EXPECT_TRUE(feed(true, 40).empty());
}

TEST_F(PipelineTest, NoAlertsAfterThePersonLeaves)
{
    start("clean");
    ASSERT_FALSE(feed(true, 40).empty());
    EXPECT_TRUE(feed(false, 60).empty());
}

// In an older demo video the detector reports nobody for almost the whole clip,
// including the fall; only the pose model still sees the person.
TEST_F(PipelineTest, KeepsAlertingWhenOnlyThePoseModelSeesThePerson)
{
    start("pose_only");
    ASSERT_FALSE(feed(true, 40).empty());
    EXPECT_EQ(feed(false, 100)["Full frame"], 100);
}

TEST_F(PipelineTest, FallOutsideTheDrawnZoneDoesNotAlert)
{
    pipeline_.setZones({square("Corner", 0.0F, 0.2F)});
    start("clean");
    EXPECT_TRUE(feed(true, 40).empty());
}

TEST_F(PipelineTest, FallInOverlappingZonesAlertsForEach)
{
    pipeline_.setZones({square("A", 0.0F, 0.7F), square("B", 0.3F, 1.0F)});
    start("clean");
    Counts const alerts{feed(true, 40)};
    ASSERT_EQ(alerts.size(), 2U);
    EXPECT_EQ(alerts.at("A"), alerts.at("B"));
}

TEST_F(PipelineTest, ModelFailureStaysReportedWhileNobodyIsInView)
{
    std::vector<std::string> const expected{"The action model keeps failing"};
    start("failing_action");
    feed(true, 60);
    EXPECT_EQ(problems(), expected);
    feed(false, 10);  // the action model does not run, so it has not recovered
    EXPECT_EQ(problems(), expected);
}

TEST_F(PipelineTest, RecoveredModelClearsTheProblem)
{
    start("failing_detector");  // fails on bright frames only
    feed(true, 10);
    EXPECT_EQ(problems(), std::vector<std::string>{"The detector model keeps failing"});
    feed(false, 1);
    EXPECT_EQ(problems(), (std::vector<std::string>{"The detector model keeps failing", ""}));
}

TEST_F(PipelineTest, ResetStartsWithACleanState)
{
    start("clean");
    pipeline_.setAlertCooldownMs(60000);
    EXPECT_EQ(feed(true, 60)["Full frame"], 1);  // the rest is within the cooldown

    // New video: no history, so 30 poses must be collected again. Track IDs
    // start again too, and the old cooldown must not silence the new person.
    pipeline_.reset();
    EXPECT_TRUE(feed(true, 30).empty());
    EXPECT_EQ(feed(true, 30)["Full frame"], 1);
}

// The stand-in person falls from the first frame on. The action model needs 1.16 s
// of poses and the fall must last 0.2 s, whatever the camera delivers.
class PipelineFrameRateTest : public PipelineTest, public ::testing::WithParamInterface<int>
{};

TEST_P(PipelineFrameRateTest, AlertsAtTheSameTime)
{
    frame_ms_ = 1000 / GetParam();
    start("clean");
    EXPECT_FALSE(feed(true, 2 * GetParam()).empty());
    EXPECT_GE(first_alert_ms_, 1300);
    EXPECT_LE(first_alert_ms_, 1500);
    EXPECT_TRUE(low_rates_.empty());
}

INSTANTIATE_TEST_SUITE_P(Fps, PipelineFrameRateTest, ::testing::Values(10, 15, 30));

TEST_F(PipelineTest, LowFrameRateIsReportedUntilItRecovers)
{
    start("clean");
    frame_ms_ = 250;
    feed(false, 40);
    ASSERT_EQ(low_rates_.size(), 1U);
    EXPECT_NEAR(low_rates_.front(), 4.0, 0.5);
    frame_ms_ = 50;
    feed(false, 130);
    ASSERT_EQ(low_rates_.size(), 2U);
    EXPECT_EQ(low_rates_.back(), 0.0);
}

TEST_F(PipelineTest, LongLieRaisesItsOwnAlertType)
{
    start("lying");
    frame_ms_ = 100;
    EXPECT_TRUE(feed(true, 100).empty());
    EXPECT_FALSE(feed(true, 30).empty());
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
    feed(true, 40);
    EXPECT_EQ(alarm_zone_ids_, std::vector<std::int32_t>{3});
    feed(false, 60);
    EXPECT_TRUE(alarm_zone_ids_.empty());
}

TEST_F(PipelineTest, LyingInARestZoneRaisesNoAlert)
{
    pipeline_.setZones({square("Room", 0.0F, 1.0F), square("Bed", 0.2F, 0.8F, ZoneType::Rest)});
    start("lying");
    frame_ms_ = 100;
    EXPECT_TRUE(feed(true, 200).empty());
}

TEST_F(PipelineTest, FallsAlertInARestZoneButNotInAnIgnoredOne)
{
    pipeline_.setZones({square("Bed", 0.2F, 0.8F, ZoneType::Rest)});
    start("clean");
    EXPECT_GT(feed(true, 40)["Bed"], 0);
    pipeline_.setZones({square("Bed", 0.2F, 0.8F, ZoneType::Ignore)});
    EXPECT_TRUE(feed(true, 40).empty());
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
    feed(true, 5);
    EXPECT_TRUE(problems().empty());
}

int pixelsOf(cv::Mat const& frame, cv::Scalar const& color)
{
    cv::Mat mask{};
    cv::inRange(frame, color, color, mask);
    return cv::countNonZero(mask);
}

// Without an alert, so that only the label can be red. OpenCV uses blue, green, red.
TEST_F(PipelineTest, FallLabelsAreRedAndLyingLabelsOrange)
{
    cv::Scalar const red{0, 0, 255};
    cv::Scalar const orange{0, 200, 255};
    pipeline_.setZones({square("Corner", 0.0F, 0.1F)});
    start("clean");
    feed(true, 40);
    EXPECT_GT(pixelsOf(last_frame_, red), 50);
    EXPECT_EQ(pixelsOf(last_frame_, orange), 0);

    pipeline_.reset();
    ASSERT_TRUE(pipeline_.loadModels(dataDir("lying")));
    feed(true, 40);
    EXPECT_GT(pixelsOf(last_frame_, orange), 50);
    EXPECT_EQ(pixelsOf(last_frame_, red), 0);
}

TEST(PipelineModels, MissingModelsAreNamed)
{
    Pipeline pipeline{};
    EXPECT_FALSE(pipeline.loadModels("/nonexistent"));
    ASSERT_EQ(pipeline.modelProblems().size(), 2U);  // the action model is optional
    EXPECT_EQ(pipeline.modelProblems().front().path, "/nonexistent/detector.onnx");
    EXPECT_EQ(pipeline.modelProblems().front().reason, "");
    EXPECT_TRUE(pipeline.loadModels(dataDir("clean")));
    EXPECT_TRUE(pipeline.modelProblems().empty());
}

TEST_F(PipelineTest, PeopleAreFollowedWithoutTheActionModel)
{
    std::filesystem::path const folder{std::filesystem::temp_directory_path() /
                                       "zoneguard-no-action"};
    std::filesystem::remove_all(folder);
    std::filesystem::copy(dataDir("clean"), folder);
    std::filesystem::remove(folder / "action.onnx");
    std::atomic<int> people{0};
    pipeline_.setResultCallback([&](cv::Mat const&, auto const& seen, auto const&) {
        people = static_cast<int>(seen.size());
    });
    start(folder.string());
    EXPECT_FALSE(pipeline_.usesActionModel());
    EXPECT_TRUE(feed(true, 60).empty());
    EXPECT_EQ(people, 1);
    std::filesystem::remove_all(folder);
}

// The person stands in the middle, their feet near the lower edge of the box.
TEST_F(PipelineTest, EnteringANoEntryZoneAlertsOncePerVisitWithoutTheActionModel)
{
    std::filesystem::path const folder{std::filesystem::temp_directory_path() /
                                       "zoneguard-entry"};
    std::filesystem::remove_all(folder);
    std::filesystem::copy(dataDir("clean"), folder);
    std::filesystem::remove(folder / "action.onnx");
    Zone floor{square("Floor", 0.6F, 0.9F, ZoneType::NoEntry)};
    floor.polygon = {{0.3F, 0.6F}, {0.7F, 0.6F}, {0.7F, 0.9F}, {0.3F, 0.9F}};
    floor.id      = 5;
    Zone wall{floor};  // only the upper body is in front of it
    wall.name    = "Wall";
    wall.id      = 6;
    wall.polygon = {{0.3F, 0.1F}, {0.7F, 0.1F}, {0.7F, 0.5F}, {0.3F, 0.5F}};
    pipeline_.setZones({floor, wall});
    start(folder.string());
    EXPECT_EQ(feed(true, 100), (Counts{{"Floor", 1}}));
    EXPECT_EQ(last_type_, AlertType::Entry);
    EXPECT_EQ(alarm_zone_ids_, std::vector<std::int32_t>{5});
    std::filesystem::remove_all(folder);
}

TEST_F(PipelineTest, StayingTooLongAlertsOnceAndSurvivesAnOutage)
{
    std::filesystem::path const folder{std::filesystem::temp_directory_path() / "zoneguard-stay"};
    std::filesystem::remove_all(folder);
    std::filesystem::copy(dataDir("clean"), folder);
    std::filesystem::remove(folder / "action.onnx");
    Zone bath{square("Bath", 0.0F, 1.0F, ZoneType::TimeLimit)};
    bath.id             = 5;
    bath.maxStaySeconds = 10;
    pipeline_.setZones({bath});
    start(folder.string());
    EXPECT_TRUE(feed(true, 200).empty());  // 8 seconds
    pipeline_.resetAfterOutage(6000);
    EXPECT_EQ(feed(true, 400), (Counts{{"Bath", 1}}));
    EXPECT_EQ(last_type_, AlertType::LongStay);
    EXPECT_EQ(alarm_zone_ids_, std::vector<std::int32_t>{5});
    pipeline_.reset();  // another source
    EXPECT_TRUE(feed(true, 200).empty());
    std::filesystem::remove_all(folder);
}

TEST_F(PipelineTest, NobodySeenForTooLongAlertsOnce)
{
    Zone room{square("Room", 0.0F, 1.0F, ZoneType::Absence)};
    room.id                = 5;
    room.maxAbsenceSeconds = 10;
    pipeline_.setZones({room});
    start("lying");
    EXPECT_TRUE(feed(false, 200).empty());  // 8 seconds
    feed(true, 25);                         // somebody walks through
    EXPECT_TRUE(feed(false, 200).empty());
    pipeline_.resetAfterOutage(60000);  // nothing could be seen, so this does not count
    EXPECT_TRUE(feed(false, 25).empty());
    EXPECT_EQ(feed(false, 200), (Counts{{"Room", 1}}));
    EXPECT_EQ(last_type_, AlertType::Absence);
    EXPECT_EQ(alarm_zone_ids_, std::vector<std::int32_t>{5});
    feed(true, 25);
    EXPECT_TRUE(alarm_zone_ids_.empty());
}

TEST_F(PipelineTest, AFailingModelDoesNotMeanThatNobodyIsThere)
{
    Zone room{square("Room", 0.0F, 1.0F, ZoneType::Absence)};
    room.id                = 5;
    room.maxAbsenceSeconds = 10;
    pipeline_.setZones({room});
    start("failing_detector");  // fails on bright frames only
    EXPECT_TRUE(feed(true, 400).empty());
    EXPECT_EQ(feed(false, 300), (Counts{{"Room", 1}}));
}
}  // namespace
