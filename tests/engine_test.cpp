#include "engine/engine.h"

#include <future>
#include <memory>
#include <mutex>
#include <vector>

#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>
#include <gtest/gtest.h>

namespace
{
using ZoneGuardAI::Engine::Engine;
using ZoneGuardAI::Engine::MessageWriter;
using ZoneGuardAI::Vision::FrameSource;

/** Splits messages again, like the app on the other side does. */
struct Received
{
    char kind{'\0'};
    QJsonObject json{};
    QByteArray picture{};
};

quint32 lengthAt(QByteArray const& data, int position)
{
    return qFromLittleEndian<quint32>(data.constData() + position);
}

Received decode(QByteArray const& data)
{
    Received message{};
    message.kind = data.at(0);
    EXPECT_EQ(static_cast<int>(lengthAt(data, 1)), static_cast<int>(data.size()) - 5);
    QByteArray json{data.mid(5)};
    if (message.kind == 'F')
    {
        int const length{static_cast<int>(lengthAt(data, 5))};
        json            = data.mid(9, length);
        message.picture = data.mid(9 + length);
    }
    message.json = QJsonDocument::fromJson(json).object();
    return message;
}

class EngineTest : public ::testing::Test
{
 protected:
    void open(char const* models = "/clean")
    {
        engine_.reset();
        engine_ = std::make_unique<Engine>(
            [this](QByteArray const& data) {
                std::lock_guard<std::mutex> const lock{mutex_};
                messages_.push_back(decode(data));
                return true;
            },
            QString{ZONEGUARD_TEST_DATA} + models,
            directory_.filePath("settings.json"));
        source_ = engine_->findChild<FrameSource*>();
    }

    void command(QJsonObject const& object) { engine_->handle(QJsonDocument{object}.toJson()); }

    void startSource(QString const& source)
    {
        command({{"type", "start"}, {"source", source}});
    }

    /** The newest message of the type, or an empty one. */
    QJsonObject last(QString const& type)
    {
        std::lock_guard<std::mutex> const lock{mutex_};
        for (auto it = messages_.rbegin(); it != messages_.rend(); ++it)
        {
            if (it->kind == 'J' && it->json.value("type").toString() == type)
            {
                return it->json;
            }
        }
        return {};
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

    bool becomes(QString const& type, QString const& key, QJsonValue const& value)
    {
        return QTest::qWaitFor([&] { return last(type).value(key) == value; }, 20000);
    }

    /** A video in which the test models see somebody stand and then fall. */
    QString fallVideo(int frames)
    {
        QString const path{directory_.filePath("fall.avi")};
        cv::VideoWriter writer{path.toStdString(),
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

    static QJsonObject zone(int id, QJsonArray const& points)
    {
        return {{"id", id},
                {"name", QString("Zone %1").arg(id)},
                {"type", "monitor"},
                {"enabled", true},
                {"points", points}};
    }

    static QJsonArray square()
    {
        return {QJsonArray{0.1, 0.1}, QJsonArray{0.9, 0.1}, QJsonArray{0.9, 0.9}, QJsonArray{0.1, 0.9}};
    }

    QTemporaryDir directory_{};
    std::mutex mutex_{};
    std::vector<Received> messages_{};
    std::unique_ptr<Engine> engine_{};
    FrameSource* source_{nullptr};
};

TEST_F(EngineTest, ReportsMissingModelsAndRefusesToStart)
{
    open("/nothing");
    ASSERT_TRUE(becomes("state", "phase", "stopped"));
    EXPECT_EQ(last("ready").value("modelProblems").toArray().size(), 2);
    startSource("0");
    ASSERT_TRUE(QTest::qWaitFor([&] {
        return last("state").value("error").toString().contains("models are missing or do not fit");
    }));
    EXPECT_EQ(last("state").value("phase"), "stopped");
}

TEST_F(EngineTest, SendsPicturesPeopleAndAlerts)
{
    open();
    startSource(fallVideo(75));
    ASSERT_TRUE(becomes("alert", "kind", "fall"));
    EXPECT_EQ(last("alert").value("zone"), "Full frame");
    ASSERT_TRUE(QTest::qWaitFor([&] {
        QJsonArray const people = lastFrame().json.value("people").toArray();
        return !people.isEmpty() && people.at(0).toObject().value("alarm").toBool();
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

    ASSERT_TRUE(QTest::qWaitFor([&] { return last("state").value("ended").toBool(); }, 20000));
    EXPECT_EQ(last("state").value("phase"), "stopped");
}

TEST_F(EngineTest, ZonesAreCheckedUsedAndSaved)
{
    open();
    command({{"type", "setZones"}, {"zones", QJsonArray{zone(1, square())}}});
    ASSERT_TRUE(QTest::qWaitFor([&] { return last("zones").value("zones").toArray().size() == 1; }));

    // Lines that cross and repeated numbers change nothing.
    QJsonArray const crossing{
        QJsonArray{0.1, 0.1}, QJsonArray{0.9, 0.9}, QJsonArray{0.9, 0.1}, QJsonArray{0.1, 0.9}};
    command({{"type", "setZones"}, {"zones", QJsonArray{zone(1, crossing)}}});
    ASSERT_TRUE(becomes("zones", "problem", "The lines of a zone cannot cross"));
    QJsonArray const kept = last("zones").value("zones").toArray().at(0).toObject()["points"].toArray();
    ASSERT_EQ(kept.size(), 4);
    EXPECT_NEAR(kept.at(1).toArray().at(0).toDouble(), 0.9, 1e-6);  // not the crossing shape
    EXPECT_NEAR(kept.at(1).toArray().at(1).toDouble(), 0.1, 1e-6);
    command({{"type", "setZones"}, {"zones", QJsonArray{zone(1, square()), zone(1, square())}}});
    ASSERT_TRUE(becomes("zones", "problem", "The zones cannot be used"));
    {
        std::lock_guard<std::mutex> const lock{mutex_};
        messages_.clear();
    }
    command({{"type", "setZones"}});
    ASSERT_TRUE(becomes("zones", "problem", "The zones cannot be used"));

    messages_.clear();
    open();
    ASSERT_TRUE(becomes("state", "phase", "stopped"));
    EXPECT_EQ(last("state").value("zones").toArray().size(), 1);
}

TEST_F(EngineTest, SettingsStayWithinTheirLimitsAndAreSaved)
{
    open();
    command({{"type", "setSettings"},
             {"settings",
              QJsonObject{{"lyingAlertMs", 25000}, {"cooldownSeconds", 9999}, {"sound", false}}}});
    ASSERT_TRUE(QTest::qWaitFor([&] {
        return last("settings").value("settings").toObject().value("lyingAlertMs") == 25000;
    }));

    messages_.clear();
    open();
    ASSERT_TRUE(QTest::qWaitFor([&] { return !last("settings").isEmpty(); }));
    QJsonObject const settings{last("settings").value("settings").toObject()};
    EXPECT_EQ(settings.value("lyingAlertMs"), 25000);
    EXPECT_EQ(settings.value("cooldownSeconds"), 600);
    EXPECT_EQ(settings.value("sound"), false);
    EXPECT_EQ(settings.value("confirmMs"), 200);
}

TEST_F(EngineTest, PasswordsStayInside)
{
    open();
    QStringList opened{};
    std::mutex mutex{};
    source_->setOpener([&](QString const& source) {
        std::lock_guard<std::mutex> const lock{mutex};
        opened << source;
        return std::make_unique<cv::VideoCapture>();  // cannot be opened
    });
    QString const address{"rtsp://admin:geheim@cam/live"};
    auto const failed = [&] {
        return last("state").value("error").toString() ==
               "Cannot open source: rtsp://***@cam/live";
    };
    startSource(address);
    ASSERT_TRUE(QTest::qWaitFor(failed));
    EXPECT_EQ(last("state").value("source"), "rtsp://***@cam/live");

    // The shown address starts the same camera again.
    messages_.clear();
    startSource("rtsp://***@cam/live");
    ASSERT_TRUE(QTest::qWaitFor(failed));
    EXPECT_EQ(opened, (QStringList{address, address}));

    // After a restart the password is gone.
    open();
    startSource("rtsp://***@cam/live");
    ASSERT_TRUE(QTest::qWaitFor([&] {
        return last("state").value("error").toString().contains("full camera address again");
    }));
    std::lock_guard<std::mutex> const lock{mutex_};
    for (Received const& message : messages_)
    {
        EXPECT_FALSE(QJsonDocument{message.json}.toJson().contains("geheim"));
    }
    QFile file{directory_.filePath("settings.json")};
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_FALSE(file.readAll().contains("geheim"));
}

TEST_F(EngineTest, ReportsALostCameraUntilItWorksAgain)
{
    open();
    startSource(fallVideo(500));
    ASSERT_TRUE(becomes("state", "phase", "running"));
    emit source_->connectionLost();
    ASSERT_TRUE(becomes("problems", "cameraLost", true));
    emit source_->offline();
    ASSERT_TRUE(becomes("alert", "kind", "offline"));
    emit source_->reconnected(40000);
    ASSERT_TRUE(becomes("problems", "cameraLost", false));

    emit source_->connectionLost();
    ASSERT_TRUE(becomes("problems", "cameraLost", true));
    command({{"type", "stop"}});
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
}

TEST(MessageWriter, ASlowReaderGetsEveryMessageButOnlyTheNewestPicture)
{
    std::promise<void> release{};
    std::shared_future<void> const released{release.get_future()};
    std::vector<Received> received{};
    {
        MessageWriter writer{[&](QByteArray const& data) {
            released.wait();
            received.push_back(decode(data));
            return true;
        }};
        cv::Mat const image(720, 2560, CV_8UC3, cv::Scalar::all(90));
        for (int i{0}; i < 50; ++i)
        {
            writer.send({{"n", i}});
            writer.sendFrame(image, {{"n", i}});
        }
        release.set_value();
    }

    int messages{0};
    int pictures{0};
    for (Received const& message : received)
    {
        if (message.kind == 'J')
        {
            EXPECT_EQ(message.json.value("n").toInt(), messages++);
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

int main(int argc, char* argv[])
{
    ::testing::InitGoogleTest(&argc, argv);
    QCoreApplication const app(argc, argv);
    qRegisterMetaType<cv::Mat>("cv::Mat");
    return RUN_ALL_TESTS();
}
