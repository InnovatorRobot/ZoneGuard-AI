#include "engine/settings_store.h"

#include <sys/stat.h>

#include <gtest/gtest.h>

#include "temporary_folder.h"

namespace
{
using ZoneGuardAI::Core::Zone;
using ZoneGuardAI::Core::ZoneType;
using ZoneGuardAI::Engine::AppSettings;
using ZoneGuardAI::Engine::SettingsStore;

class SettingsStoreTest : public ::testing::Test
{
 protected:
    TemporaryFolder folder_{};
    std::string path_{folder_ / "config/settings.json"};
    std::string problem_{};
};

std::string replaced(std::string text, std::string const& from, std::string const& to)
{
    std::size_t const at{text.find(from)};
    return at == std::string::npos ? text : text.replace(at, from.size(), to);
}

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
    std::string const good{readFile(path_)};
    for (std::string const& content : {std::string{},
                                       std::string{"[]"},
                                       good.substr(0, good.size() / 2),
                                       replaced(good, "\"noEntry\"", "\"other\""),
                                       replaced(good, "1320", "1440"),
                                       replaced(good, "0.25", "9.25"),
                                       replaced(good, "0.25", "\"x\""),
                                       replaced(good, "\"version\": 1", "\"version\": 2")})
    {
        ASSERT_NE(content, good);
        writeFile(path_, content);
        SettingsStore store{path_};
        AppSettings const loaded{store.load(problem_)};
        EXPECT_NE(problem_.find("full frame"), std::string::npos) << content;
        EXPECT_TRUE(loaded.zones.empty());
        EXPECT_EQ(loaded.cooldownSeconds, 5);

        EXPECT_EQ(readFile(path_ + ".damaged"), content);
        EXPECT_EQ(store.save(loaded), "");
    }
}

TEST_F(SettingsStoreTest, AFailedSaveIsReported)
{
    writeFile(folder_ / "config", "");  // a file where the folder should be
    EXPECT_NE(SettingsStore{path_}.save(AppSettings{}), "");
}

// As written by version 0.1.0 before it had its own code for settings.
TEST_F(SettingsStoreTest, OldFilesAreStillRead)
{
    std::string const path{folder_ / "old.json"};
    writeFile(path, R"({
    "alerts": {"cooldownSeconds": 9, "desktop": false, "sound": true},
    "darkTheme": true,
    "fall": {"confirmMs": 200, "lyingAlertMs": 10000},
    "lastSource": "/videos/b\u00e4r.mp4",
    "lastSourceKey": "/videos/b\u00e4r.mp4",
    "version": 1,
    "zones": {"/videos/bär.mp4": [{"enabled": true, "id": 3, "name": "Tür", "type": "rest",
        "points": [[0.10000000149011612, 0], [1, 0], [0.5, 1]]}]}
})");
    AppSettings const loaded{SettingsStore{path}.load(problem_)};
    EXPECT_EQ(problem_, "");
    EXPECT_EQ(loaded.cooldownSeconds, 9);
    EXPECT_FALSE(loaded.desktopEnabled);
    ASSERT_EQ(loaded.zones.count(loaded.lastSourceKey), 1U);
    Zone const& zone{loaded.zones.at(loaded.lastSourceKey).at(0)};
    EXPECT_EQ(zone.name, "Tür");
    EXPECT_EQ(zone.polygon.front(), (cv::Point2f{0.1F, 0.0F}));
    EXPECT_EQ(zone.maxStaySeconds, 600);
}

TEST_F(SettingsStoreTest, OnlyTheUserCanReadThem)
{
    ASSERT_EQ(SettingsStore{path_}.save(example()), "");
    struct stat info{};
    ASSERT_EQ(::stat(path_.c_str(), &info), 0);
    EXPECT_EQ(info.st_mode & 0777U, 0600U);
}
}  // namespace
