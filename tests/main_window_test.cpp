#include "ui/main_window.h"

#include "ui/video_widget.h"
#include "vision/frame_source.h"

#include <QApplication>
#include <QComboBox>
#include <QDoubleSpinBox>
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

TEST(MainWindow, CannotStartWhileModelsAreMissing)
{
    qputenv("ZONEGUARD_MODELS_DIR", "/nonexistent");
    MainWindow window{};
    window.show();

    auto* const banner{window.findChild<QLabel*>("problemBanner")};
    ASSERT_NE(banner, nullptr);
    EXPECT_TRUE(banner->isVisible());
    EXPECT_TRUE(banner->text().contains("/nonexistent/pose.onnx"));
    ASSERT_NE(button(window, "Start"), nullptr);
    EXPECT_FALSE(button(window, "Start")->isEnabled());

    // Pressing Enter in the source field must not bypass the disabled button.
    QMetaObject::invokeMethod(window.findChild<QLineEdit*>(), "returnPressed");
    EXPECT_EQ(button(window, "Stop"), nullptr);
    EXPECT_TRUE(banner->isVisible());
}

TEST(MainWindow, CanStartWithAllModels)
{
    qputenv("ZONEGUARD_MODELS_DIR", ZONEGUARD_TEST_DATA "/clean");
    MainWindow window{};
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
    MainWindow window{};
    window.show();
    window.findChild<QLineEdit*>()->setText(path);
    button(window, "Start")->click();
    ASSERT_NE(button(window, "Stop"), nullptr);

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
    using ZoneGuardAI::UI::VideoWidget;

    qputenv("ZONEGUARD_MODELS_DIR", ZONEGUARD_TEST_DATA "/clean");
    MainWindow window{};
    window.show();
    auto* const video{window.findChild<VideoWidget*>()};
    video->setFrame(QImage(video->size(), QImage::Format_RGB888));

    button(window, "Draw")->click();
    for (QPoint const& point : {QPoint(50, 50), QPoint(150, 50), QPoint(100, 150)})
    {
        QTest::mouseClick(video, Qt::LeftButton, Qt::NoModifier, point);
    }
    button(window, "Finish")->click();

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
}  // namespace

int main(int argc, char** argv)
{
    ::testing::InitGoogleTest(&argc, argv);
    QApplication app{argc, argv};
    return RUN_ALL_TESTS();
}
