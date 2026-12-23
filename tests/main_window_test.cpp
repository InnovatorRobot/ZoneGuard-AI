#include "ui/main_window.h"

#include <QApplication>
#include <QLabel>
#include <QLineEdit>
#include <QMetaObject>
#include <QPushButton>
#include <QSpinBox>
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
    EXPECT_EQ(window.findChild<QSpinBox*>("confirmFrames")->value(), 5);
}
}  // namespace

int main(int argc, char** argv)
{
    ::testing::InitGoogleTest(&argc, argv);
    QApplication app{argc, argv};
    return RUN_ALL_TESTS();
}
