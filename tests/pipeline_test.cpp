#include "core/pipeline.h"

#include <chrono>
#include <map>
#include <mutex>
#include <string>
#include <thread>

#include <gtest/gtest.h>

namespace
{
using ZoneGuardAI::Core::Alert;
using ZoneGuardAI::Core::Pipeline;
using ZoneGuardAI::Core::Zone;
using Counts = std::map<std::string, int>;

std::string dataDir(std::string const& name)
{
    return std::string{ZONEGUARD_TEST_DATA} + "/" + name;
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
        });
        pipeline_.setHealthCallback([this](std::string const& problem) {
            std::lock_guard<std::mutex> lock{mutex_};
            problems_.push_back(problem);
        });
        pipeline_.setFrameCallback([this](cv::Mat const&) {
            std::lock_guard<std::mutex> lock{mutex_};
            ++processed_;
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
            pipeline_.submit(frame);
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
    int processed_{0};
    Pipeline pipeline_{};
};

Zone square(std::string const& name, float from, float to)
{
    return Zone{name, {{from, from}, {to, from}, {to, to}, {from, to}}, true};
}

TEST_F(PipelineTest, FallAlertsOnTheFullFrameByDefault)
{
    start("clean");
    Counts const alerts{feed(true, 40)};
    ASSERT_EQ(alerts.size(), 1U);
    EXPECT_GT(alerts.at("Full frame"), 0);
    EXPECT_TRUE(problems().empty());
}

// The action model needs 30 poses, so 60 frames give 30 fall predictions.
TEST_F(PipelineTest, FallMustLastSeveralFrames)
{
    start("clean");
    EXPECT_EQ(feed(true, 60)["Full frame"], 26);
}

TEST_F(PipelineTest, FallSettingsAreApplied)
{
    pipeline_.setFallSettings({0.05F, 0.05F, 1});
    start("clean");
    EXPECT_EQ(feed(true, 60)["Full frame"], 30);
    pipeline_.setFallSettings({0.95F, 0.95F, 1});  // the stand-in model says 90 %
    EXPECT_TRUE(feed(true, 40).empty());
}

TEST_F(PipelineTest, NoAlertsAfterThePersonLeaves)
{
    start("clean");
    ASSERT_FALSE(feed(true, 40).empty());
    EXPECT_TRUE(feed(false, 60).empty());
}

// In assets/demo.gif the detector reports nobody for almost the whole clip,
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

TEST(PipelineModels, MissingModelsAreNamed)
{
    Pipeline pipeline{};
    EXPECT_FALSE(pipeline.loadModels("/nonexistent"));
    ASSERT_EQ(pipeline.missingModels().size(), 3U);
    EXPECT_EQ(pipeline.missingModels().front(), "/nonexistent/detector.onnx");
    EXPECT_TRUE(pipeline.loadModels(dataDir("clean")));
    EXPECT_TRUE(pipeline.missingModels().empty());
}
}  // namespace
