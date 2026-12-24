#include "ui/main_window.h"

#include "ui/video_widget.h"
#include "vision/frame_source.h"

#include <mutex>

#include <QApplication>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMetaObject>
#include <QPushButton>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTest>
#include <gtest/gtest.h>

namespace
{
using ZoneGuardAI::UI::MainWindow;

/** A settings file that does not exist yet, so tests never touch the user's. */
QString newSettingsPath()
{
    static QTemporaryDir const directory{};
    static int count{0};
    return directory.filePath(QString::number(++count) + "/settings.json");
}

QLineEdit* sourceEdit(MainWindow& window)
{
    for (QLineEdit* candidate : window.findChildren<QLineEdit*>())
    {
        if (candidate->toolTip().contains("Camera index"))
        {
            return candidate;
        }
    }
    return nullptr;
}

QPushButton* button(MainWindow& window, QString const& text)
{
    for (QPushButton* candidate : window.findChildren<QPushButton*>())
    {
        if (candidate->text() == text)
        {
            return candidate;
        }
    }
    return nullptr;
}

/** Draws a triangle on the video and finishes the zone. */
void drawZone(MainWindow& window)
{
    using ZoneGuardAI::UI::VideoWidget;
    auto* const video{window.findChild<VideoWidget*>()};
    video->setFrame(QImage(video->size(), QImage::Format_RGB888));

    button(window, "Add zone")->click();
    for (QPoint const& point : {QPoint(50, 50), QPoint(150, 50), QPoint(100, 150)})
    {
        QTest::mouseClick(video, Qt::LeftButton, Qt::NoModifier, point);
    }
    button(window, "Finish")->click();
}

TEST(MainWindow, CannotStartWhileModelsAreMissing)
{
    qputenv("ZONEGUARD_MODELS_DIR", "/nonexistent");
    MainWindow window{newSettingsPath()};
    window.show();

    auto* const banner{window.findChild<QLabel*>("problemBanner")};
    ASSERT_NE(banner, nullptr);
    EXPECT_TRUE(banner->isVisible());
    EXPECT_TRUE(banner->text().contains("/nonexistent/pose.onnx"));
    ASSERT_NE(button(window, "Start"), nullptr);
    EXPECT_FALSE(button(window, "Start")->isEnabled());

    // Pressing Enter in the source field must not bypass the disabled button.
    QMetaObject::invokeMethod(sourceEdit(window), "returnPressed");
    EXPECT_EQ(button(window, "Stop"), nullptr);
    EXPECT_TRUE(banner->isVisible());
}

TEST(MainWindow, CanStartWithAllModels)
{
    qputenv("ZONEGUARD_MODELS_DIR", ZONEGUARD_TEST_DATA "/clean");
    MainWindow window{newSettingsPath()};
    window.show();

    EXPECT_FALSE(window.findChild<QLabel*>("problemBanner")->isVisible());
    EXPECT_TRUE(button(window, "Start")->isEnabled());
    EXPECT_TRUE(window.findChild<QLabel*>("zoneHint")->text().contains("full frame"));
    EXPECT_DOUBLE_EQ(window.findChild<QDoubleSpinBox*>("confirmTime")->value(), 0.2);
    EXPECT_EQ(window.findChild<QSpinBox*>("lyingTime")->value(), 10);
    EXPECT_FALSE(window.findChild<QComboBox*>("zoneType")->isEnabled());  // none selected
}

TEST(MainWindow, LostCameraIsShownAndAlerted)
{
    using ZoneGuardAI::Vision::FrameSource;

    QTemporaryDir directory{};
    QString const path{directory.filePath("clip.avi")};
    {
        cv::VideoWriter writer{path.toStdString(),
                               cv::VideoWriter::fourcc('M', 'J', 'P', 'G'),
                               10.0,
                               cv::Size(64, 64)};
        ASSERT_TRUE(writer.isOpened());
        for (int i{0}; i < 600; ++i)
        {
            writer.write(cv::Mat::zeros(64, 64, CV_8UC3));
        }
    }

    qputenv("ZONEGUARD_MODELS_DIR", ZONEGUARD_TEST_DATA "/clean");
    MainWindow window{newSettingsPath()};
    window.show();
    sourceEdit(window)->setText(path);
    button(window, "Start")->click();
    ASSERT_TRUE(QTest::qWaitFor([&] { return button(window, "Stop") != nullptr; }));

    auto* const source{window.findChild<FrameSource*>()};
    auto* const banner{window.findChild<QLabel*>("problemBanner")};
    auto const alertCount = [&window] {
        int count{0};
        for (QListWidget* list : window.findChildren<QListWidget*>())
        {
            count += list->count();  // no zones, so only alerts are listed
        }
        return count;
    };

    emit source->connectionLost();
    EXPECT_TRUE(banner->isVisible());
    EXPECT_EQ(alertCount(), 0);
    emit source->offline();
    EXPECT_EQ(alertCount(), 1);
    emit source->reconnected(40000);
    EXPECT_FALSE(banner->isVisible());

    // Stop clears the banner, and late signals must not bring it back.
    emit source->connectionLost();
    button(window, "Stop")->click();
    EXPECT_FALSE(banner->isVisible());
    emit source->connectionLost();
    EXPECT_FALSE(banner->isVisible());

    button(window, "Send test alert")->click();
    EXPECT_EQ(alertCount(), 2);
}

TEST(MainWindow, ANewZoneCanBecomeARestArea)
{
    qputenv("ZONEGUARD_MODELS_DIR", ZONEGUARD_TEST_DATA "/clean");
    MainWindow window{newSettingsPath()};
    window.show();
    drawZone(window);

    auto* const type{window.findChild<QComboBox*>("zoneType")};
    auto* const hint{window.findChild<QLabel*>("zoneHint")};
    ASSERT_TRUE(type->isEnabled());  // the new zone is selected
    EXPECT_EQ(type->currentIndex(), 0);
    EXPECT_FALSE(hint->text().contains("full frame"));

    type->setCurrentIndex(1);
    EXPECT_EQ(type->currentIndex(), 1);
    EXPECT_TRUE(hint->text().contains("full frame"));
    button(window, "Delete")->click();
    EXPECT_FALSE(type->isEnabled());
}

QStringList zoneNames(MainWindow& window)
{
    QStringList names{};
    auto* const list{window.findChild<QListWidget*>("zoneList")};
    for (int row{0}; row < list->count(); ++row)
    {
        names << list->item(row)->text();
    }
    return names;
}

void rename(MainWindow& window, QString const& name)
{
    auto* const edit{window.findChild<QLineEdit*>("zoneName")};
    edit->setText(name);
    QMetaObject::invokeMethod(edit, "editingFinished");
}

TEST(MainWindow, ZoneNamesStayUnique)
{
    qputenv("ZONEGUARD_MODELS_DIR", ZONEGUARD_TEST_DATA "/clean");
    MainWindow window{newSettingsPath()};
    window.show();
    drawZone(window);
    drawZone(window);
    window.findChild<QListWidget*>("zoneList")->setCurrentRow(0);
    button(window, "Delete")->click();
    drawZone(window);
    EXPECT_EQ(zoneNames(window), (QStringList{"Zone 2", "Zone 1"}));

    rename(window, " Bath ");
    EXPECT_EQ(zoneNames(window), (QStringList{"Zone 2", "Bath"}));
    for (char const* const refused : {"zone 2", "", "Full Frame"})
    {
        rename(window, refused);
        EXPECT_EQ(zoneNames(window), (QStringList{"Zone 2", "Bath"}));
        EXPECT_EQ(window.findChild<QLineEdit*>("zoneName")->text(), "Bath");
    }
}

TEST(MainWindow, ZonesAndSettingsSurviveARestart)
{
    qputenv("ZONEGUARD_MODELS_DIR", ZONEGUARD_TEST_DATA "/clean");
    QString const path{newSettingsPath()};
    {
        MainWindow window{path};
        window.show();
        drawZone(window);
        rename(window, "Bed");
        window.findChild<QComboBox*>("zoneType")->setCurrentIndex(1);
        window.findChild<QSpinBox*>("lyingTime")->setValue(25);
        window.findChild<QComboBox*>("theme")->setCurrentIndex(1);
        EXPECT_FALSE(window.findChild<QLabel*>("problemBanner")->isVisible());
    }  // closed before the delayed save

    MainWindow window{path};
    EXPECT_EQ(zoneNames(window), QStringList{"Bed (rest area)"});
    EXPECT_EQ(window.findChild<QSpinBox*>("lyingTime")->value(), 25);
    EXPECT_EQ(window.findChild<QComboBox*>("theme")->currentIndex(), 1);
}

TEST(MainWindow, ADamagedSettingsFileIsReported)
{
    qputenv("ZONEGUARD_MODELS_DIR", ZONEGUARD_TEST_DATA "/clean");
    QTemporaryDir directory{};
    QFile file{directory.filePath("settings.json")};
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("{ broken");
    file.close();

    MainWindow window{file.fileName()};
    window.show();
    auto* const banner{window.findChild<QLabel*>("problemBanner")};
    EXPECT_TRUE(banner->isVisible());
    EXPECT_TRUE(banner->text().contains("settings.json.damaged"));
    EXPECT_TRUE(button(window, "Start")->isEnabled());
}

/** All text a screenshot of the window could show. */
QString visibleText(MainWindow& window)
{
    QStringList texts{};
    for (QLabel* label : window.findChildren<QLabel*>())
    {
        texts << label->text();
    }
    for (QLineEdit* edit : window.findChildren<QLineEdit*>())
    {
        texts << edit->text();
    }
    return texts.join('\n');
}

TEST(MainWindow, CameraPasswordsAreNeitherShownNorSaved)
{
    using ZoneGuardAI::Vision::FrameSource;

    qputenv("ZONEGUARD_MODELS_DIR", ZONEGUARD_TEST_DATA "/clean");
    QString const path{newSettingsPath()};
    QStringList opened{};
    std::mutex mutex{};
    auto const openedCount = [&] {
        std::lock_guard<std::mutex> const lock{mutex};
        return opened.size();
    };
    QString const address{"rtsp://admin:geheim@cam/live"};
    {
        MainWindow window{path};
        window.show();
        window.findChild<FrameSource*>()->setOpener([&](QString const& source) {
            std::lock_guard<std::mutex> const lock{mutex};
            opened << source;
            return std::make_unique<cv::VideoCapture>();  // cannot be opened
        });

        sourceEdit(window)->setText(address);
        button(window, "Start")->click();
        auto* const startStop{window.findChild<QPushButton*>("startStop")};
        EXPECT_EQ(startStop->text(), "Cancel");
        EXPECT_TRUE(visibleText(window).contains("Connecting to rtsp://***@cam/live"));
        EXPECT_FALSE(visibleText(window).contains("geheim"));
        ASSERT_TRUE(QTest::qWaitFor([&] { return button(window, "Start") != nullptr; }));
        EXPECT_TRUE(visibleText(window).contains("Cannot open source"));
        EXPECT_FALSE(visibleText(window).contains("geheim"));

        // Starting again still uses the real address.
        button(window, "Start")->click();
        ASSERT_TRUE(QTest::qWaitFor([&] { return openedCount() == 2; }));
        EXPECT_EQ(opened, (QStringList{address, address}));
        ASSERT_TRUE(QTest::qWaitFor([&] { return button(window, "Start") != nullptr; }));
    }

    QFile file{path};
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_FALSE(file.readAll().contains("geheim"));

    // After a restart the password is gone, and the app asks for it.
    MainWindow window{path};
    EXPECT_EQ(sourceEdit(window)->text(), "rtsp://***@cam/live");
    button(window, "Start")->click();
    EXPECT_EQ(window.findChild<QPushButton*>("startStop")->text(), "Start");
    EXPECT_TRUE(visibleText(window).contains("type the full camera address again"));
}

QString status(MainWindow& window)
{
    return window.findChild<QLabel*>("statusPill")->text();
}

TEST(MainWindow, TheStatusSaysWhetherAnybodyIsWatched)
{
    using ZoneGuardAI::Vision::FrameSource;

    qputenv("ZONEGUARD_MODELS_DIR", "/nonexistent");
    MainWindow broken{newSettingsPath()};
    EXPECT_TRUE(status(broken).contains("Not monitoring"));

    qputenv("ZONEGUARD_MODELS_DIR", ZONEGUARD_TEST_DATA "/clean");
    MainWindow window{newSettingsPath()};
    window.show();
    EXPECT_TRUE(status(window).contains("Stopped"));

    auto* const source{window.findChild<FrameSource*>()};
    source->setOpener([](QString const&) { return std::make_unique<cv::VideoCapture>(); });
    drawZone(window);
    button(window, "Start")->click();
    EXPECT_TRUE(status(window).contains("Connecting"));
    emit source->started();
    EXPECT_TRUE(status(window).contains("Monitoring"));
    window.findChild<QListWidget*>("zoneList")->item(0)->setCheckState(Qt::Unchecked);
    EXPECT_TRUE(status(window).contains("All zones off"));
    emit source->connectionLost();
    EXPECT_TRUE(status(window).contains("Not monitoring"));
    button(window, "Stop")->click();
    EXPECT_TRUE(status(window).contains("Stopped"));
}

TEST(MainWindow, AnAlertStaysUntilItIsAcknowledged)
{
    qputenv("ZONEGUARD_MODELS_DIR", ZONEGUARD_TEST_DATA "/clean");
    MainWindow window{newSettingsPath()};
    window.show();
    auto* const bar{window.findChild<QFrame*>("alertBar")};
    EXPECT_FALSE(bar->isVisible());

    button(window, "Send test alert")->click();
    button(window, "Send test alert")->click();
    EXPECT_TRUE(bar->isVisible());
    EXPECT_TRUE(window.findChild<QLabel*>("alertTitle")->text().contains("Test alert"));
    EXPECT_TRUE(visibleText(window).contains("2 alerts not acknowledged"));

    button(window, "Acknowledge")->click();
    EXPECT_FALSE(bar->isVisible());
    EXPECT_EQ(window.findChild<QListWidget*>("alertList")->count(), 2);  // the history stays
}

TEST(MainWindow, ADeletedZoneCanBeRestored)
{
    qputenv("ZONEGUARD_MODELS_DIR", ZONEGUARD_TEST_DATA "/clean");
    MainWindow window{newSettingsPath()};
    window.show();
    drawZone(window);
    rename(window, "Bed");
    drawZone(window);
    window.findChild<QListWidget*>("zoneList")->setCurrentRow(0);
    button(window, "Delete")->click();
    EXPECT_EQ(zoneNames(window), QStringList{"Zone 1"});
    button(window, "Undo delete")->click();
    EXPECT_EQ(zoneNames(window), (QStringList{"Bed", "Zone 1"}));
}

TEST(MainWindow, ZonesCanBeDrawnWithTheKeyboardShortcuts)
{
    using ZoneGuardAI::UI::VideoWidget;

    qputenv("ZONEGUARD_MODELS_DIR", ZONEGUARD_TEST_DATA "/clean");
    MainWindow window{newSettingsPath()};
    window.show();
    auto* const video{window.findChild<VideoWidget*>()};

    button(window, "Add zone")->click();  // there is no video to draw on yet
    EXPECT_TRUE(button(window, "Finish")->isHidden());

    video->setFrame(QImage(video->size(), QImage::Format_RGB888));
    button(window, "Add zone")->click();
    for (QPoint const& point : {QPoint(50, 50), QPoint(150, 50), QPoint(200, 200)})
    {
        QTest::mouseClick(video, Qt::LeftButton, Qt::NoModifier, point);
    }
    QTest::keyClick(video, Qt::Key_Backspace);
    EXPECT_EQ(video->editPoints().size(), 2);
    QTest::keyClick(video, Qt::Key_Return);  // too few points
    EXPECT_TRUE(zoneNames(window).isEmpty());
    QTest::mouseClick(video, Qt::LeftButton, Qt::NoModifier, QPoint(100, 150));
    QTest::keyClick(video, Qt::Key_Return);
    EXPECT_EQ(zoneNames(window), QStringList{"Zone 1"});

    button(window, "Add zone")->click();
    QTest::keyClick(video, Qt::Key_Escape);
    EXPECT_TRUE(button(window, "Finish")->isHidden());
    EXPECT_EQ(zoneNames(window).size(), 1);
}

TEST(MainWindow, AZoneKeepsItsNameAndTypeWhenItsShapeIsEdited)
{
    using ZoneGuardAI::UI::VideoWidget;

    qputenv("ZONEGUARD_MODELS_DIR", ZONEGUARD_TEST_DATA "/clean");
    QString const path{newSettingsPath()};
    {
        MainWindow window{path};
        window.show();
        auto* const video{window.findChild<VideoWidget*>()};
        EXPECT_FALSE(button(window, "Edit shape")->isEnabled());
        drawZone(window);
        rename(window, "Bed");
        window.findChild<QComboBox*>("zoneType")->setCurrentIndex(1);

        button(window, "Edit shape")->click();
        QTest::mouseClick(video, Qt::LeftButton, Qt::NoModifier, QPoint(100, 50));
        EXPECT_EQ(video->editPoints().size(), 4);
        button(window, "Cancel")->click();
        button(window, "Edit shape")->click();
        EXPECT_EQ(video->editPoints().size(), 3);  // cancelling changed nothing

        QTest::mouseClick(video, Qt::LeftButton, Qt::NoModifier, QPoint(100, 50));
        button(window, "Undo")->click();
        EXPECT_EQ(video->editPoints().size(), 3);
        EXPECT_FALSE(button(window, "Undo")->isEnabled());
        QTest::mouseClick(video, Qt::LeftButton, Qt::NoModifier, QPoint(100, 50));
        button(window, "Finish")->click();
        EXPECT_EQ(zoneNames(window), QStringList{"Bed (rest area)"});
    }
    MainWindow window{path};  // the new shape was saved
    window.show();
    auto* const video{window.findChild<VideoWidget*>()};
    video->setFrame(QImage(video->size(), QImage::Format_RGB888));
    window.findChild<QListWidget*>("zoneList")->setCurrentRow(0);
    button(window, "Edit shape")->click();
    EXPECT_EQ(video->editPoints().size(), 4);
}

TEST(MainWindow, AShapeThatCrossesItselfIsRefused)
{
    using ZoneGuardAI::UI::VideoWidget;

    qputenv("ZONEGUARD_MODELS_DIR", ZONEGUARD_TEST_DATA "/clean");
    MainWindow window{newSettingsPath()};
    window.show();
    auto* const video{window.findChild<VideoWidget*>()};
    video->setFrame(QImage(video->size(), QImage::Format_RGB888));
    button(window, "Add zone")->click();
    for (QPoint const& point :
         {QPoint(50, 50), QPoint(250, 200), QPoint(250, 50), QPoint(50, 200)})
    {
        QTest::mouseClick(video, Qt::LeftButton, Qt::NoModifier, point);
    }
    button(window, "Finish")->click();
    EXPECT_TRUE(zoneNames(window).isEmpty());
    EXPECT_TRUE(visibleText(window).contains("The lines cross each other"));
    EXPECT_EQ(video->editPoints().size(), 4);  // still there to be corrected

    button(window, "Undo")->click();
    button(window, "Finish")->click();
    EXPECT_EQ(zoneNames(window), QStringList{"Zone 1"});
}

TEST(MainWindow, ZonesCanBeDrawnOnTheLastPictureAfterStopping)
{
    using ZoneGuardAI::UI::VideoWidget;
    using ZoneGuardAI::Vision::FrameSource;

    qputenv("ZONEGUARD_MODELS_DIR", ZONEGUARD_TEST_DATA "/clean");
    MainWindow window{newSettingsPath()};
    window.show();
    auto* const video{window.findChild<VideoWidget*>()};
    window.findChild<FrameSource*>()->setOpener(
        [](QString const&) { return std::make_unique<cv::VideoCapture>(); });
    auto* const source{sourceEdit(window)};
    source->setText("1");
    button(window, "Start")->click();
    video->setFrame(QImage(video->size(), QImage::Format_RGB888));
    button(window, "Add zone")->click();
    window.findChild<QPushButton*>("startStop")->click();
    EXPECT_TRUE(video->hasFrame());
    EXPECT_FALSE(button(window, "Finish")->isHidden());  // stopping does not end the drawing

    source->setText("2");  // another camera: neither the picture nor the drawing fits
    button(window, "Start")->click();
    EXPECT_FALSE(video->hasFrame());
    EXPECT_TRUE(button(window, "Finish")->isHidden());
}
}  // namespace

int main(int argc, char** argv)
{
    ::testing::InitGoogleTest(&argc, argv);
    QApplication app{argc, argv};
    return RUN_ALL_TESTS();
}
