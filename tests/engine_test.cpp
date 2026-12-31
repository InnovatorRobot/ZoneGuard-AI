#include "engine/engine.h"

#include <future>
#include <memory>
#include <mutex>
#include <vector>

#include <gtest/gtest.h>
#include <opencv2/imgcodecs.hpp>

#include "temporary_folder.h"

namespace
{
using ZoneGuardAI::Engine::Engine;
using ZoneGuardAI::Engine::Json;
using ZoneGuardAI::Engine::MessageWriter;

/** Splits messages again, like the app on the other side does. */
struct Received
{
    char kind{'\0'};
    Json json = Json::object();
    std::string picture{};
};

std::size_t lengthAt(std::string const& data, std::size_t position)
{
    std::size_t length{0};
    for (std::size_t i{4}; i > 0; --i)
    {
        length = length * 256 + static_cast<unsigned char>(data.at(position + i - 1));
    }
    return length;
}

Received decode(std::string const& data)
{
    Received message{};
    message.kind = data.at(0);
    EXPECT_EQ(lengthAt(data, 1), data.size() - 5);
    std::string json{data.substr(5)};
    if (message.kind == 'F')
    {
        std::size_t const length{lengthAt(data, 5)};
        json            = data.substr(9, length);
        message.picture = data.substr(9 + length);
    }
    message.json = Json::parse(json);
    return message;
}

class EngineTest : public ::testing::Test
{
 protected:
    void open(char const* models = "/clean")
    {
        engine_.reset();
        engine_ = std::make_unique<Engine>(
            [this](std::string const& data) {
                std::lock_guard<std::mutex> const lock{mutex_};
                messages_.push_back(decode(data));
                return true;
            },
            std::string{ZONEGUARD_TEST_DATA} + models,
            folder_ / "settings.json");
    }

    void command(Json const& object) { engine_->handle(object.dump()); }

    void startSource(std::string const& source)
    {
        command({{"type", "start"}, {"source", source}});
    }

    /** The newest message of the type, or an empty one. */
    Json last(std::string const& type)
    {
        std::lock_guard<std::mutex> const lock{mutex_};
        for (auto it = messages_.rbegin(); it != messages_.rend(); ++it)
        {
            if (it->kind == 'J' && it->json["type"] == type)
            {
                return it->json;
            }
        }
        return Json::object();
    }

    void forget()
    {
        std::lock_guard<std::mutex> const lock{mutex_};
        messages_.clear();
    }

    Received lastFrame()
    {
        std::lock_guard<std::mutex> const lock{mutex_};
        for (auto it = messages_.rbegin(); it != messages_.rend(); ++it)
        {
            if (it->kind == 'F')
            {
                return *it;
            }
        }
        return {};
    }

    /** Lets the engine work until something is so. */
    template <typename Condition>
    bool waitFor(Condition condition)
    {
        auto const end{std::chrono::steady_clock::now() + std::chrono::seconds{20}};
        while (!condition())
        {
            if (std::chrono::steady_clock::now() > end)
            {
                return false;
            }
            engine_->runFor(std::chrono::milliseconds{10});
        }
        return true;
    }

    bool becomes(std::string const& type, char const* key, Json const& value)
    {
        return waitFor([&] { return last(type)[key] == value; });
    }

    bool failsWith(std::string const& part)
    {
        return waitFor([&] {
            return last("state").value("error", "").find(part) != std::string::npos;
        });
    }

    /** A video in which the test models see somebody stand and then fall. */
    std::string fallVideo(int frames)
    {
        std::string const path{folder_ / "fall.avi"};
        cv::VideoWriter writer{path,
                               cv::VideoWriter::fourcc('M', 'J', 'P', 'G'),
                               25.0,
                               cv::Size(384, 384)};
        EXPECT_TRUE(writer.isOpened());
        cv::Mat const standing(384, 384, CV_8UC3, cv::Scalar::all(255));
        cv::Mat lying(384, 384, CV_8UC3, cv::Scalar::all(100));
        lying.rowRange(0, 16) = cv::Scalar::all(255);
        for (int i{0}; i < frames; ++i)
        {
            writer.write(i < 15 ? standing : lying);
        }
        return path;
    }

    static Json zone(int id, Json const& points)
    {
        return {{"id", id},
                {"name", "Zone " + std::to_string(id)},
                {"type", "monitor"},
                {"enabled", true},
                {"points", points}};
    }

    static Json zones(std::vector<Json> const& list)
    {
        return {{"type", "setZones"}, {"zones", list}};
    }

    static Json square() { return Json::parse("[[0.1,0.1],[0.9,0.1],[0.9,0.9],[0.1,0.9]]"); }

    TemporaryFolder folder_{};
    std::mutex mutex_{};
    std::vector<Received> messages_{};
    std::unique_ptr<Engine> engine_{};
};

TEST_F(EngineTest, ReportsMissingModelsAndRefusesToStart)
{
    open("/nothing");
    ASSERT_TRUE(becomes("state", "phase", "stopped"));
    EXPECT_EQ(last("ready")["modelProblems"].size(), 2U);
    startSource("0");
    ASSERT_TRUE(failsWith("models are missing or do not fit"));
    EXPECT_EQ(last("state")["phase"], "stopped");
}

TEST_F(EngineTest, SendsPicturesPeopleAndAlerts)
{
    open();
    startSource(fallVideo(75));
    ASSERT_TRUE(becomes("alert", "kind", "fall"));
    EXPECT_EQ(last("alert")["zone"], "Full frame");
    ASSERT_TRUE(waitFor([&] { return !lastFrame().json["people"].empty(); }));
    Json const joints = lastFrame().json["people"][0]["joints"];
    ASSERT_EQ(joints.size(), 14U);
    for (Json const& joint : joints)
    {
        ASSERT_EQ(joint.size(), 3U);
        EXPECT_GE(joint[0].get<double>(), 0.0);
        EXPECT_LE(joint[0].get<double>(), 1.0);
    }
    ASSERT_TRUE(waitFor([&] {
        Json const people = lastFrame().json["people"];
        return !people.empty() && people[0]["alarm"] == true;
    }));

    Received const frame{lastFrame()};
    std::vector<unsigned char> const jpeg(frame.picture.begin(), frame.picture.end());
    cv::Mat const picture{cv::imdecode(jpeg, cv::IMREAD_COLOR)};
    EXPECT_EQ(picture.size(), cv::Size(384, 384));
    // The app draws boxes and names itself, so the picture has none.
    double darkest{0.0};
    double brightest{0.0};
    cv::minMaxLoc(picture.rowRange(32, 384).reshape(1), &darkest, &brightest);
    EXPECT_GT(darkest, 85.0);
    EXPECT_LT(brightest, 115.0);

    ASSERT_TRUE(becomes("state", "ended", true));
    EXPECT_EQ(last("state")["phase"], "stopped");
}

TEST_F(EngineTest, ZonesAreCheckedUsedAndSaved)
{
    open();
    command(zones({zone(1, square())}));
    ASSERT_TRUE(waitFor([&] { return last("zones")["zones"].size() == 1; }));

    // Lines that cross and repeated numbers change nothing.
    command(zones({zone(1, Json::parse("[[0.1,0.1],[0.9,0.9],[0.9,0.1],[0.1,0.9]]"))}));
    ASSERT_TRUE(becomes("zones", "problem", "The lines of a zone cannot cross"));
    Json const kept = last("zones")["zones"][0]["points"];
    ASSERT_EQ(kept.size(), 4U);
    EXPECT_NEAR(kept[1][0].get<double>(), 0.9, 1e-6);  // not the crossing shape
    EXPECT_NEAR(kept[1][1].get<double>(), 0.1, 1e-6);
    command(zones({zone(1, square()), zone(1, square())}));
    ASSERT_TRUE(becomes("zones", "problem", "The zones cannot be used"));
    forget();
    command(Json::object({{"type", "setZones"}}));
    ASSERT_TRUE(becomes("zones", "problem", "The zones cannot be used"));

    forget();
    open();
    ASSERT_TRUE(becomes("state", "phase", "stopped"));
    EXPECT_EQ(last("state")["zones"].size(), 1U);
}

TEST_F(EngineTest, SettingsStayWithinTheirLimitsAndAreSaved)
{
    open();
    command({{"type", "setSettings"},
             {"settings",
              {{"lyingAlertMs", 25000}, {"cooldownSeconds", 9999}, {"sound", false}, {"confirmMs", "x"}}}});
    ASSERT_TRUE(waitFor([&] { return last("settings")["settings"]["lyingAlertMs"] == 25000; }));

    forget();
    open();
    ASSERT_TRUE(waitFor([&] { return !last("settings").empty(); }));
    Json const settings = last("settings")["settings"];
    EXPECT_EQ(settings["lyingAlertMs"], 25000);
    EXPECT_EQ(settings["cooldownSeconds"], 600);
    EXPECT_EQ(settings["sound"], false);
    EXPECT_EQ(settings["confirmMs"], 200);
}

TEST_F(EngineTest, PasswordsStayInside)
{
    open();
    std::vector<std::string> opened{};
    std::mutex mutex{};
    engine_->source().setOpener([&](std::string const& source) {
        std::lock_guard<std::mutex> const lock{mutex};
        opened.push_back(source);
        return std::make_unique<cv::VideoCapture>();  // cannot be opened
    });
    std::string const address{"rtsp://admin:geheim@cam/live"};
    std::string const failure{"Cannot open source: rtsp://***@cam/live"};
    startSource(address);
    ASSERT_TRUE(becomes("state", "error", failure));
    EXPECT_EQ(last("state")["source"], "rtsp://***@cam/live");

    // The shown address starts the same camera again.
    forget();
    startSource("rtsp://***@cam/live");
    ASSERT_TRUE(becomes("state", "error", failure));
    EXPECT_EQ(opened, (std::vector<std::string>{address, address}));

    // After a restart the password is gone.
    open();
    startSource("rtsp://***@cam/live");
    ASSERT_TRUE(failsWith("full camera address again"));
    std::lock_guard<std::mutex> const lock{mutex_};
    for (Received const& message : messages_)
    {
        EXPECT_EQ(message.json.dump().find("geheim"), std::string::npos);
    }
    std::string const saved{readFile(folder_ / "settings.json")};
    EXPECT_NE(saved.find("cam/live"), std::string::npos);
    EXPECT_EQ(saved.find("geheim"), std::string::npos);
}

TEST_F(EngineTest, ReportsALostCameraUntilItWorksAgain)
{
    open();
    startSource(fallVideo(500));
    ASSERT_TRUE(becomes("state", "phase", "running"));
    engine_->source().events().connectionLost();
    ASSERT_TRUE(becomes("problems", "cameraLost", true));
    engine_->source().events().offline();
    ASSERT_TRUE(becomes("alert", "kind", "offline"));
    engine_->source().events().reconnected(40000);
    ASSERT_TRUE(becomes("problems", "cameraLost", false));

    engine_->source().events().connectionLost();
    ASSERT_TRUE(becomes("problems", "cameraLost", true));
    command(Json::object({{"type", "stop"}}));
    ASSERT_TRUE(becomes("problems", "cameraLost", false));
    ASSERT_TRUE(becomes("state", "phase", "stopped"));
}

TEST_F(EngineTest, ReportsWhenNoPicturesArrive)
{
    open();
    engine_->setStallTimeoutMs(-1);  // every picture is too late
    startSource(fallVideo(200));
    ASSERT_TRUE(becomes("problems", "stalled", true));
    engine_->setStallTimeoutMs(60000);
    ASSERT_TRUE(becomes("problems", "stalled", false));
}

TEST_F(EngineTest, AnswersUnknownCommands)
{
    open();
    engine_->handle("not json");
    ASSERT_TRUE(becomes("error", "message", "Unknown command"));
    // Nothing of a wrong shape may end the program.
    for (char const* const text : {"", "[]", "7", "{\"type\":5}", "{\"type\":\"start\",\"source\":[]}",
                                   "{\"type\":\"setSettings\"}", "{\"type\":\"setZones\",\"zones\":[1,[],{}]}",
                                   "{\"type\":\"setZones\",\"zones\":{\"a\":\"\xFF\"}}"})
    {
        engine_->handle(text);
    }
    forget();
    engine_->handle("{\"type\":\"setSettings\",\"settings\":{\"cooldownSeconds\":1e300}}");
    ASSERT_TRUE(waitFor([&] { return last("settings")["settings"]["cooldownSeconds"] == 600; }));
}

TEST(MessageWriter, ASlowReaderGetsEveryMessageButOnlyTheNewestPicture)
{
    std::promise<void> release{};
    std::shared_future<void> const released{release.get_future()};
    std::vector<Received> received{};
    {
        MessageWriter writer{[&](std::string const& data) {
            released.wait();
            received.push_back(decode(data));
            return true;
        }};
        cv::Mat const image(720, 2560, CV_8UC3, cv::Scalar::all(90));
        for (int i{0}; i < 50; ++i)
        {
            writer.send(Json::object({{"n", i}}));
            writer.sendFrame(image, Json::object({{"n", i}}));
        }
        release.set_value();
    }

    int messages{0};
    int pictures{0};
    for (Received const& message : received)
    {
        if (message.kind == 'J')
        {
            EXPECT_EQ(message.json["n"].get<int>(), messages++);
            continue;
        }
        ++pictures;
        std::vector<unsigned char> const jpeg(message.picture.begin(), message.picture.end());
        EXPECT_EQ(cv::imdecode(jpeg, cv::IMREAD_COLOR).size(), cv::Size(1280, 360));
    }
    EXPECT_EQ(messages, 50);
    EXPECT_LE(pictures, 2);
}

}  // namespace
