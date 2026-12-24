#include "ui/video_widget.h"

#include <QCoreApplication>
#include <QMouseEvent>
#include <QTest>
#include <gtest/gtest.h>

namespace
{
using ZoneGuardAI::Core::Zone;
using ZoneGuardAI::Core::ZoneType;
using ZoneGuardAI::UI::VideoWidget;

class VideoWidgetTest : public ::testing::Test
{
 protected:
    void SetUp() override
    {
        video_.resize(400, 400);
        video_.show();
        video_.setFrame(blackFrame());
    }

    static QImage blackFrame()
    {
        QImage frame{400, 400, QImage::Format_RGB888};
        frame.fill(Qt::black);
        return frame;
    }

    static Zone square()
    {
        Zone zone{};
        zone.id      = 7;
        zone.polygon = {{0.25F, 0.25F}, {0.75F, 0.25F}, {0.75F, 0.75F}, {0.25F, 0.75F}};
        return zone;
    }

    void click(int x, int y, Qt::MouseButton button = Qt::LeftButton)
    {
        QTest::mouseClick(&video_, button, Qt::NoModifier, QPoint{x, y});
    }

    void drag(QPoint from, QPoint to)
    {
        QTest::mousePress(&video_, Qt::LeftButton, Qt::NoModifier, from);
        // QTest::mouseMove has no buttons pressed in every Qt version.
        for (QPoint const& position : {(from + to) / 2, to})
        {
            QMouseEvent move{QEvent::MouseMove,
                             QPointF{position},
                             video_.mapToGlobal(position),
                             Qt::NoButton,
                             Qt::LeftButton,
                             Qt::NoModifier};
            QCoreApplication::sendEvent(&video_, &move);
        }
        QTest::mouseRelease(&video_, Qt::LeftButton, Qt::NoModifier, to);
    }

    VideoWidget video_{};
};

TEST_F(VideoWidgetTest, PointsCanBeMovedAndEveryChangeUndone)
{
    video_.startDrawing();
    click(100, 100);
    click(300, 100);
    click(200, 300);
    QVector<QPointF> const before{video_.editPoints()};

    drag({300, 100}, {340, 60});
    ASSERT_EQ(video_.editPoints().size(), 3);
    EXPECT_EQ(video_.editPoints()[1], QPointF(0.85, 0.15));

    video_.undo();  // the whole move, not its last step
    EXPECT_EQ(video_.editPoints(), before);
    QTest::keyClick(&video_, Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(video_.editPoints().size(), 2);
    QTest::keyClick(&video_, Qt::Key_Backspace);
    QTest::keyClick(&video_, Qt::Key_Backspace);
    EXPECT_TRUE(video_.editPoints().isEmpty());
    EXPECT_FALSE(video_.canUndo());
    video_.undo();
}

TEST_F(VideoWidgetTest, APointCannotLeaveThePicture)
{
    video_.startEditing(square());
    drag({100, 100}, {-50, 900});
    EXPECT_EQ(video_.editPoints()[0], QPointF(0.0, 1.0));
}

TEST_F(VideoWidgetTest, ExistingZonesGainAndLosePoints)
{
    video_.startEditing(square());
    EXPECT_EQ(video_.editPoints().size(), 4);
    EXPECT_FALSE(video_.canUndo());

    click(200, 200);  // not on a line
    EXPECT_EQ(video_.editPoints().size(), 4);
    click(300, 200);  // on the second line
    ASSERT_EQ(video_.editPoints().size(), 5);
    EXPECT_EQ(video_.editPoints()[2], QPointF(0.75, 0.5));
    click(100, 200);  // on the line back to the first point
    ASSERT_EQ(video_.editPoints().size(), 6);
    EXPECT_EQ(video_.editPoints()[5], QPointF(0.25, 0.5));

    for (QPoint const& point : {QPoint{100, 200}, QPoint{300, 200}, QPoint{100, 100}})
    {
        click(point.x(), point.y(), Qt::RightButton);
    }
    EXPECT_EQ(video_.editPoints().size(), 3);
    click(300, 100, Qt::RightButton);  // it needs three
    EXPECT_EQ(video_.editPoints().size(), 3);
}

TEST_F(VideoWidgetTest, EnabledZonesAreDrawnExceptTheEditedOne)
{
    Zone zone{square()};
    auto const lineColor = [this] {
        return video_.grab().toImage().pixelColor(200, 300);
    };
    video_.setZones({zone});
    EXPECT_EQ(lineColor(), VideoWidget::zoneColor(ZoneType::Monitor));

    video_.setFrame(blackFrame(), {zone.id});
    EXPECT_EQ(lineColor(), QColor(Qt::red));
    video_.setFrame(blackFrame());

    video_.startEditing(zone);
    EXPECT_NE(lineColor(), VideoWidget::zoneColor(ZoneType::Monitor));
    EXPECT_NE(lineColor(), QColor(Qt::black));
    video_.stopEditing();

    zone.enabled = false;
    video_.setZones({zone});
    EXPECT_EQ(lineColor(), QColor(Qt::black));
}

TEST_F(VideoWidgetTest, AnOldPictureIsMarked)
{
    QImage const live{video_.grab().toImage()};
    video_.setStill();
    EXPECT_NE(video_.grab().toImage(), live);
    video_.setFrame(blackFrame());
    EXPECT_EQ(video_.grab().toImage(), live);
}
}  // namespace
