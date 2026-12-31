#include "vision/frame_source.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "engine/event_loop.h"
#include "temporary_folder.h"

namespace
{
using ZoneGuardAI::Engine::EventLoop;
using ZoneGuardAI::Vision::FrameSource;
using ZoneGuardAI::Vision::ReconnectPolicy;

/** Delivers `frames` pictures, then fails like an unplugged camera. */
class FakeCapture : public cv::VideoCapture
{
 public:
    FakeCapture(bool opens, int frames, bool frozen = false) :
        opens_{opens}, frames_{frames}, frozen_{frozen}
    {}

    bool isOpened() const override { return opens_; }
    double get(int) const override { return 0.0; }
    void release() override {}
    bool read(cv::OutputArray image) override
    {
        if (count_ >= frames_)
        {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        ++count_;
        cv::Mat(4, 4, CV_8UC3, cv::Scalar::all(frozen_ ? 7 : count_ % 250)).copyTo(image);
        return true;
    }

 private:
    bool opens_;
    int frames_;
    bool frozen_;
    int count_{0};
};

constexpr int kEndless{1000000};

class FrameSourceTest : public ::testing::Test
{
 protected:
    FrameSourceTest()
    {
        source_.setReconnectPolicy(policy_);
        events_.frameReady     = [this](cv::Mat const&, std::int64_t) { ++frames_; };
        events_.connectionLost = [this] { ++lost_; };
        events_.offline        = [this] { ++offline_; };
        events_.reconnected    = [this](std::int64_t) { ++reconnected_; };
        events_.sourceEnded    = [this] { ++ended_; };
        events_.errorOccurred  = [this](std::string const& message) { errors_.push_back(message); };
        source_.setEvents(events_);
    }

    template <typename Condition>
    bool eventually(Condition condition)
    {
        auto const deadline{std::chrono::steady_clock::now() + std::chrono::seconds(10)};
        while (std::chrono::steady_clock::now() < deadline)
        {
            bool const reached{condition()};
            loop_.runFor(std::chrono::milliseconds{reached ? 0 : 2});
            if (reached)
            {
                return true;
            }
        }
        return false;
    }

    // Declared before the source so its thread never outlives them. Frames are counted
    // on that thread, hence the atomics.
    EventLoop loop_{};
    FrameSource::Events events_{};
    ReconnectPolicy policy_{5, 20, 60, 100};
    std::atomic<int> frames_{0};
    std::atomic<int> lost_{0};
    std::atomic<int> offline_{0};
    std::atomic<int> reconnected_{0};
    std::atomic<int> ended_{0};
    std::atomic<int> opened_{0};
    std::atomic<bool> release_{false};  // lets a blocked opener continue
    std::vector<std::string> errors_{};
    FrameSource source_{[this](EventLoop::Task task) { loop_.post(std::move(task)); }};
};

TEST_F(FrameSourceTest, LiveSourceReconnectsAfterFailedAttempts)
{
    source_.setOpener([this](std::string const&) {
        int const attempt{++opened_};
        bool const works{attempt == 1 || attempt >= 4};
        return std::make_unique<FakeCapture>(works, attempt == 1 ? 3 : kEndless);
    });
    source_.start("rtsp://camera/stream");
    EXPECT_TRUE(eventually([this] { return frames_ > 10; }));
    source_.stop();
    EXPECT_EQ(lost_, 1);
    EXPECT_EQ(reconnected_, 1);
    EXPECT_EQ(opened_, 4);
    EXPECT_EQ(ended_, 0);
}

TEST_F(FrameSourceTest, LongOutageIsReportedOnceEvenIfTheSourceOpensWithoutFrames)
{
    source_.setOpener(
        [this](std::string const&) { return std::make_unique<FakeCapture>(true, ++opened_ == 1); });
    source_.start("0");
    EXPECT_TRUE(eventually([this] { return offline_ == 1; }));
    int const attempts{opened_};
    EXPECT_TRUE(eventually([&] { return opened_ > attempts + 3; }));
    source_.stop();
    EXPECT_EQ(offline_, 1);
    EXPECT_EQ(lost_, 1);
    EXPECT_EQ(reconnected_, 0);
}

TEST_F(FrameSourceTest, FrozenStreamIsReopened)
{
    source_.setOpener([this](std::string const&) {
        bool const first{++opened_ == 1};
        return std::make_unique<FakeCapture>(true, kEndless, first);
    });
    source_.start("rtsp://camera/stream");
    EXPECT_TRUE(eventually([this] { return reconnected_ == 1; }));
    source_.stop();
    EXPECT_EQ(opened_, 2);
}

TEST_F(FrameSourceTest, StopInterruptsALongWait)
{
    source_.setReconnectPolicy({60000, 60000, 60000, 60000});
    source_.setOpener([this](std::string const&) {
        bool const first{++opened_ == 1};
        return std::make_unique<FakeCapture>(first, 1);
    });
    source_.start("0");
    ASSERT_TRUE(eventually([this] { return opened_ == 2; }));
    auto const before{std::chrono::steady_clock::now()};
    source_.stop();
    EXPECT_LT(std::chrono::steady_clock::now() - before, std::chrono::seconds(5));
}

TEST_F(FrameSourceTest, VideoFileEndsInsteadOfReconnecting)
{
    source_.setOpener([this](std::string const&) {
        ++opened_;
        return std::make_unique<FakeCapture>(true, 3);
    });
    source_.start("/videos/clip.avi");
    EXPECT_TRUE(eventually([this] { return ended_ == 1; }));
    source_.stop();
    EXPECT_EQ(opened_, 1);
    EXPECT_EQ(lost_, 0);
}

TEST_F(FrameSourceTest, VideoFileFramesCarryTheirPositionInTheVideo)
{
    TemporaryFolder const folder{};
    std::string const path{folder / "clip.avi"};
    {
        cv::VideoWriter writer{path,
                               cv::VideoWriter::fourcc('M', 'J', 'P', 'G'),
                               20.0,
                               cv::Size(64, 64)};
        ASSERT_TRUE(writer.isOpened());
        for (int i{0}; i < 5; ++i)
        {
            writer.write(cv::Mat::zeros(64, 64, CV_8UC3));
        }
    }

    std::vector<std::int64_t> timestamps{};  // read only after stop() joined the thread
    events_.frameReady = [&](cv::Mat const&, std::int64_t timestampMs) {
        timestamps.push_back(timestampMs);
    };
    source_.setEvents(events_);
    source_.start(path);
    EXPECT_TRUE(eventually([this] { return ended_ == 1; }));
    source_.stop();
    EXPECT_EQ(timestamps, (std::vector<std::int64_t>{0, 50, 100, 150, 200}));
}

using Clock = std::chrono::steady_clock;

TEST_F(FrameSourceTest, AnUnreachableCameraBlocksNeitherStartNorStop)
{
    source_.setOpener([this](std::string const&) {
        ++opened_;
        while (!release_)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return std::make_unique<FakeCapture>(false, 0);
    });
    auto const before{Clock::now()};
    source_.start("rtsp://camera/stream");
    EXPECT_TRUE(eventually([this] { return opened_ == 1; }));
    source_.stop();
    EXPECT_LT(Clock::now() - before, std::chrono::seconds(5));
    release_ = true;
}

TEST_F(FrameSourceTest, NothingFromAStoppedSourceReachesTheNextOne)
{
    source_.setOpener([this](std::string const& name) {
        if (name == "rtsp://slow/stream")
        {
            ++opened_;
            while (!release_)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            return std::make_unique<FakeCapture>(false, 0);  // an error, but too late
        }
        return std::make_unique<FakeCapture>(true, kEndless);
    });
    source_.start("rtsp://slow/stream");
    ASSERT_TRUE(eventually([this] { return opened_ == 1; }));
    source_.start("rtsp://good/stream");
    EXPECT_TRUE(eventually([this] { return frames_ > 5; }));
    release_ = true;
    int const seen{frames_};
    EXPECT_TRUE(eventually([&] { return frames_ > seen + 50; }));
    EXPECT_TRUE(errors_.empty());

    source_.stop();
    int const stopped{frames_};
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    EXPECT_EQ(frames_, stopped);
}

// The end of the first video is already waiting in the event queue when the
// user starts the next one. It must not stop the new video.
TEST_F(FrameSourceTest, AQueuedEndOfAnOldVideoIsDropped)
{
    source_.setOpener([this](std::string const&) {
        return std::make_unique<FakeCapture>(true, ++opened_ == 1 ? 3 : kEndless);
    });
    source_.start("/videos/a.avi");
    while (frames_ < 3)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));  // no event handling
    source_.start("/videos/b.avi");
    EXPECT_TRUE(eventually([this] { return frames_ > 20; }));
    EXPECT_EQ(ended_, 0);
}

TEST_F(FrameSourceTest, RestartingACameraWaitsUntilItIsReleased)
{
    std::atomic<int> open{0};
    std::atomic<int> most{0};
    class Device : public FakeCapture
    {
     public:
        Device(std::atomic<int>& openCount, std::atomic<int>& mostCount) :
            FakeCapture{true, kEndless}, open_{openCount}
        {
            mostCount = std::max<int>(mostCount, ++open_);
        }
        ~Device() override
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));  // slow to close
            --open_;
        }

     private:
        std::atomic<int>& open_;
    };
    {
        FrameSource camera{[this](EventLoop::Task task) { loop_.post(std::move(task)); }};
        camera.setOpener([&](std::string const&) { return std::make_unique<Device>(open, most); });
        std::atomic<int> frames{0};
        FrameSource::Events events{};
        events.frameReady = [&](cv::Mat const&, std::int64_t) { ++frames; };
        camera.setEvents(events);
        for (int i{0}; i < 5; ++i)
        {
            int const before{frames};
            camera.start("0");
            EXPECT_TRUE(eventually([&] { return frames > before; }));
        }
    }
    EXPECT_EQ(most, 1);
    EXPECT_EQ(open, 0);
}

TEST_F(FrameSourceTest, ErrorsDoNotShowThePassword)
{
    source_.setOpener([](std::string const&) { return std::make_unique<FakeCapture>(false, 0); });
    source_.start("rtsp://admin:geheim@cam/live");
    EXPECT_TRUE(eventually([&] { return !errors_.empty(); }));
    EXPECT_EQ(errors_, (std::vector<std::string>{"Cannot open source: rtsp://***@cam/live"}));
}

// Uses the real backends: they must not print the address to the console.
TEST_F(FrameSourceTest, TheConsoleDoesNotShowThePassword)
{
    ::testing::internal::CaptureStderr();
    ::testing::internal::CaptureStdout();
    source_.start("http://admin:geheim@127.0.0.1:1/x.mjpg?token=geheim");
    bool const failed{eventually([&] { return errors_.size() == 1; })};
    std::string const printed{::testing::internal::GetCapturedStdout() +
                              ::testing::internal::GetCapturedStderr()};
    EXPECT_TRUE(failed);
    EXPECT_EQ(printed.find("geheim"), std::string::npos) << printed;
}
}  // namespace
