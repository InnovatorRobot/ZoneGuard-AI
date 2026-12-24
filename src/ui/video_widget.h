#ifndef ZoneGuardAI_UI_VIDEO_WIDGET_H_
#define ZoneGuardAI_UI_VIDEO_WIDGET_H_

#include <cstdint>
#include <vector>

#include <QColor>
#include <QImage>
#include <QPointF>
#include <QRect>
#include <QVector>
#include <QWidget>

#include "core/zone.h"

namespace ZoneGuardAI
{
namespace UI
{
/**
 * Displays video frames with aspect-correct letterboxing, and the zones on top.
 *
 * While editing, a click adds a point and points can be dragged. Clicking a line
 * adds a point there and right-clicking a point removes it. Backspace or Ctrl+Z
 * takes back the last change, Enter finishes and Escape cancels.
 */
class VideoWidget : public QWidget
{
    Q_OBJECT

 public:
    explicit VideoWidget(QWidget* parent = nullptr);

    bool hasFrame() const { return !frame_.isNull(); }

    /** Points of the zone being edited, in normalized [0, 1] coordinates. */
    QVector<QPointF> const& editPoints() const { return edit_points_; }
    std::vector<cv::Point2f> editPolygon() const;
    bool canUndo() const { return !history_.isEmpty(); }

    /** Colour in which zones of a type are drawn. */
    static QColor zoneColor(Core::ZoneType type);

    /** What is wrong with a shape, in words for the user. Empty if it is fine. */
    static QString describe(Core::PolygonProblem problem);

 public slots:
    /** Show a frame. Zones in which somebody has fallen are drawn in red. */
    void setFrame(QImage const& frame, std::vector<std::int32_t> alarmZoneIds = {});

    /** Mark the current frame as an old picture, until the next frame arrives. */
    void setStill();

    /** Clear the displayed frame. */
    void clear();

    void setZones(std::vector<Core::Zone> zones);

    /** Draw a new zone. */
    void startDrawing();

    /** Change the shape of an existing zone. */
    void startEditing(Core::Zone const& zone);

    void stopEditing();

    /** Take back the last change to the points. */
    void undo();

 signals:
    /** Emitted whenever the points of the zone being edited change. */
    void editPointsChanged();
    void editFinished();
    void editCancelled();

 protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    QSize sizeHint() const override { return {640, 480}; }

 private:
    void beginEditing(QVector<QPointF> points, std::int32_t zoneId);
    void rememberPoints();
    void pointsChanged();
    void updateCursor(QPoint position);

    /** Index of the point under the mouse, or -1. */
    int pointAt(QPoint position) const;
    /** Index of the point at which the line under the mouse starts, or -1. */
    int lineAt(QPoint position) const;

    void paintZones(QPainter& painter) const;
    void paintEditedZone(QPainter& painter) const;
    void paintEditHint(QPainter& painter) const;

    /** Rectangle the (letterboxed) frame occupies inside the widget. */
    QRect frameTargetRect() const;
    QPointF toWidget(QPointF normalized) const;
    /** Positions outside the frame are moved to its nearest edge. */
    QPointF toNormalized(QPoint position) const;

    QImage frame_;
    bool still_{false};
    std::vector<Core::Zone> zones_{};
    std::vector<std::int32_t> alarm_zone_ids_{};

    bool edit_mode_{false};
    std::int32_t edited_zone_id_{0};  // 0: a new zone
    QVector<QPointF> edit_points_{};
    QVector<QVector<QPointF>> history_{};
    int dragged_point_{-1};
    bool drag_moved_{false};
    bool mouse_in_upper_half_{false};
};

}  // namespace UI
}  // namespace ZoneGuardAI

#endif  // ZoneGuardAI_UI_VIDEO_WIDGET_H_
