#include "ui/settings_store.h"

#include <QFile>
#include <QTemporaryDir>
#include <gtest/gtest.h>

namespace
{
using ZoneGuardAI::Core::Zone;
using ZoneGuardAI::Core::ZoneType;
using ZoneGuardAI::UI::AppSettings;
using ZoneGuardAI::UI::SettingsStore;

class SettingsStoreTest : public ::testing::Test
{
 protected:
    void write(QByteArray const& content) const
    {
        QFile file{path_};
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        file.write(content);
    }

    QTemporaryDir directory_{};
    QString path_{directory_.filePath("config/settings.json")};
    QString problem_{};
};

AppSettings example()
{
    AppSettings settings{};
    settings.lastSource         = "rtsp://***@cam/live";
    settings.lastSourceKey      = "rtsp://cam/live";
    settings.cooldownSeconds    = 42;
    settings.soundEnabled       = false;
    settings.fall.confirmMs     = 700.0;
    settings.fall.lyingAlertMs  = 30000.0;
    settings.zones["0"]         = {};
    settings.zones[settings.lastSourceKey] = {
        Zone{"Bett \"groß\"", {{0.0F, 0.0F}, {1.0F, 0.25F}, {0.5F, 1.0F}},
             false,
             ZoneType::NoEntry,
             7,
             22 * 60,
             6 * 60 + 30,
             900,
             7200}};
    return settings;
}

TEST_F(SettingsStoreTest, SettingsSurviveARoundTrip)
{
    EXPECT_EQ(SettingsStore{path_}.save(example()), "");
    AppSettings const loaded{SettingsStore{path_}.load(problem_)};
    EXPECT_EQ(problem_, "");
    EXPECT_EQ(loaded.lastSource, example().lastSource);
    EXPECT_EQ(loaded.lastSourceKey, example().lastSourceKey);
    EXPECT_EQ(loaded.cooldownSeconds, 42);
    EXPECT_FALSE(loaded.soundEnabled);
    EXPECT_TRUE(loaded.desktopEnabled);
    EXPECT_DOUBLE_EQ(loaded.fall.confirmMs, 700.0);
    EXPECT_DOUBLE_EQ(loaded.fall.lyingAlertMs, 30000.0);
    EXPECT_FLOAT_EQ(loaded.fall.minFallConfidence, 0.05F);

    ASSERT_EQ(loaded.zones.size(), 2U);
    ASSERT_EQ(loaded.zones.at("rtsp://cam/live").size(), 1U);
    Zone const& zone{loaded.zones.at("rtsp://cam/live").front()};
    EXPECT_EQ(zone.id, 7);
    EXPECT_EQ(zone.name, "Bett \"groß\"");
    EXPECT_EQ(zone.type, ZoneType::NoEntry);
    EXPECT_EQ(zone.alertFrom, 22 * 60);
    EXPECT_EQ(zone.alertTo, 6 * 60 + 30);
    EXPECT_EQ(zone.maxStaySeconds, 900);
    EXPECT_EQ(zone.maxAbsenceSeconds, 7200);
    EXPECT_FALSE(zone.enabled);
    EXPECT_EQ(zone.polygon, example().zones.at("rtsp://cam/live").front().polygon);
}

TEST_F(SettingsStoreTest, AMissingFileGivesTheDefaultsWithoutAProblem)
{
    AppSettings const loaded{SettingsStore{path_}.load(problem_)};
    EXPECT_EQ(problem_, "");
    EXPECT_EQ(loaded.lastSource, "0");
    EXPECT_TRUE(loaded.zones.empty());
}

TEST_F(SettingsStoreTest, DamagedFilesGiveTheDefaultsAndAreKept)
{
    ASSERT_EQ(SettingsStore{path_}.save(example()), "");
    QFile file{path_};
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    QByteArray const good{file.readAll()};
    file.close();

    QByteArray badType{good};
    badType.replace("\"noEntry\"", "\"other\"");
    QByteArray badTime{good};
    badTime.replace("1320", "1440");
    QByteArray badPoint{good};
    badPoint.replace("0.25", "9.25");
    QByteArray newer{good};
    newer.replace("\"version\": 1", "\"version\": 2");
    for (QByteArray const& content :
         {QByteArray{}, QByteArray{"[]"}, good.left(good.size() / 2), badType, badTime, badPoint, newer})
    {
        ASSERT_NE(content, good);
        write(content);
        SettingsStore store{path_};
        AppSettings const loaded{store.load(problem_)};
        EXPECT_TRUE(problem_.contains("full frame")) << content.toStdString();
        EXPECT_TRUE(loaded.zones.empty());
        EXPECT_EQ(loaded.cooldownSeconds, 5);

        QFile kept{path_ + ".damaged"};
        ASSERT_TRUE(kept.open(QIODevice::ReadOnly));
        EXPECT_EQ(kept.readAll(), content);
        EXPECT_EQ(store.save(loaded), "");
    }
}

TEST_F(SettingsStoreTest, AFailedSaveIsReported)
{
    QFile blocker{directory_.filePath("config")};  // a file where the folder should be
    ASSERT_TRUE(blocker.open(QIODevice::WriteOnly));
    EXPECT_NE(SettingsStore{path_}.save(AppSettings{}), "");
}
}  // namespace
