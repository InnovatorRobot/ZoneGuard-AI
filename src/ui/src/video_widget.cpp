#include "ui/video_widget.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <QKeyEvent>
#include <QKeySequence>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>

#include "ui/theme.h"

namespace ZoneGuardAI
{
namespace UI
{
namespace
{
constexpr double kGrabDistance{10.0};  // pixels around a point or line
QColor const kEditColor{255, 215, 0};
QColor const kAlarmColor{255, 0, 0};

double distance(QPointF a, QPointF b)
{
    return std::hypot(a.x() - b.x(), a.y() - b.y());
}

double distanceToLine(QPointF point, QPointF start, QPointF end)
{
    QPointF const line{end - start};
    double const lengthSquared{QPointF::dotProduct(line, line)};
    double const position{
        lengthSquared > 0.0
            ? qBound(0.0, QPointF::dotProduct(point - start, line) / lengthSquared, 1.0)
            : 0.0};
    return distance(point, start + position * line);
}

/** Text on a dark box, readable on any picture. */
void paintLabel(QPainter& painter, QRect const& text, int flags, QString const& label)
{
    painter.save();
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor{0, 0, 0, 200});
    painter.drawRoundedRect(text.adjusted(-10, -6, 10, 6), 6, 6);
    painter.restore();
    painter.drawText(text, flags, label);
}
}  // namespace

VideoWidget::VideoWidget(QWidget* parent) : QWidget(parent)
{
    setMinimumSize(320, 240);
    setAccessibleName(tr("Video"));
}

QColor VideoWidget::zoneColor(Core::ZoneType type)
{
    switch (type)
    {
        case Core::ZoneType::Rest:
            return {192, 128, 255};
        case Core::ZoneType::Ignore:
            return {160, 160, 160};
        case Core::ZoneType::NoEntry:
            return {255, 150, 60};
        case Core::ZoneType::TimeLimit:
            return {120, 220, 130};
        case Core::ZoneType::Absence:
            return {110, 170, 255};
        case Core::ZoneType::Monitor:
            break;
    }
    return {0, 255, 255};
}

QString VideoWidget::describe(Core::PolygonProblem problem)
{
    switch (problem)
    {
        case Core::PolygonProblem::TooFewPoints:
            return tr("A zone needs at least 3 points.");
        case Core::PolygonProblem::LinesCross:
            return tr("The lines cross each other. Move a point or undo.");
        case Core::PolygonProblem::TooSmall:
            return tr("The zone is too small. Move the points further apart.");
        case Core::PolygonProblem::None:
            break;
    }
    return {};
}

void VideoWidget::setFrame(QImage const& frame, std::vector<std::int32_t> alarmZoneIds)
{
    frame_          = frame;
    alarm_zone_ids_ = std::move(alarmZoneIds);
    still_          = false;
    update();
}

void VideoWidget::setStill()
{
    still_ = true;
    update();
}

void VideoWidget::clear()
{
    frame_ = QImage{};
    update();
}

void VideoWidget::setZones(std::vector<Core::Zone> zones)
{
    zones_ = std::move(zones);
    update();
}

void VideoWidget::startDrawing()
{
    beginEditing({}, 0);
}

void VideoWidget::startEditing(Core::Zone const& zone)
{
    QVector<QPointF> points{};
    for (cv::Point2f const& point : zone.polygon)
    {
        points.append(QPointF{point.x, point.y});
    }
    beginEditing(std::move(points), zone.id);
}

void VideoWidget::beginEditing(QVector<QPointF> points, std::int32_t zoneId)
{
    edit_mode_      = true;
    edited_zone_id_ = zoneId;
    edit_points_    = std::move(points);
    history_.clear();
    dragged_point_ = -1;
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setFocus();
    setCursor(Qt::CrossCursor);
    pointsChanged();
}

void VideoWidget::stopEditing()
{
    edit_mode_ = false;
    edit_points_.clear();
    history_.clear();
    dragged_point_ = -1;
    setMouseTracking(false);
    setFocusPolicy(Qt::NoFocus);
    unsetCursor();
    pointsChanged();
}

void VideoWidget::undo()
{
    if (history_.isEmpty() || dragged_point_ >= 0)
    {
        return;
    }
    edit_points_ = history_.takeLast();
    pointsChanged();
}

void VideoWidget::rememberPoints()
{
    history_.append(edit_points_);
}

void VideoWidget::pointsChanged()
{
    emit editPointsChanged();
    update();
}

std::vector<cv::Point2f> VideoWidget::editPolygon() const
{
    std::vector<cv::Point2f> polygon{};
    for (QPointF const& point : edit_points_)
    {
        polygon.emplace_back(static_cast<float>(point.x()), static_cast<float>(point.y()));
    }
    return polygon;
}

QRect VideoWidget::frameTargetRect() const
{
    if (frame_.isNull())
    {
        return {};
    }
    QSize const scaled{frame_.size().scaled(size(), Qt::KeepAspectRatio)};
    return QRect(QPoint((width() - scaled.width()) / 2, (height() - scaled.height()) / 2), scaled);
}

QPointF VideoWidget::toWidget(QPointF normalized) const
{
    QRect const target{frameTargetRect()};
    return {target.left() + normalized.x() * target.width(),
            target.top() + normalized.y() * target.height()};
}

QPointF VideoWidget::toNormalized(QPoint position) const
{
    QRect const target{frameTargetRect()};
    return {qBound(0.0, (position.x() - target.left()) / double(target.width()), 1.0),
            qBound(0.0, (position.y() - target.top()) / double(target.height()), 1.0)};
}

int VideoWidget::pointAt(QPoint position) const
{
    int nearest{-1};
    double nearestDistance{kGrabDistance};
    for (int i{0}; i < static_cast<int>(edit_points_.size()); ++i)
    {
        double const away{distance(toWidget(edit_points_[i]), position)};
        if (away <= nearestDistance)
        {
            nearest         = i;
            nearestDistance = away;
        }
    }
    return nearest;
}

int VideoWidget::lineAt(QPoint position) const
{
    int const count{static_cast<int>(edit_points_.size())};
    if (count < 3)
    {
        return -1;
    }
    int nearest{-1};
    double nearestDistance{kGrabDistance};
    for (int i{0}; i < count; ++i)
    {
        double const away{distanceToLine(
            position, toWidget(edit_points_[i]), toWidget(edit_points_[(i + 1) % count]))};
        if (away <= nearestDistance)
        {
            nearest         = i;
            nearestDistance = away;
        }
    }
    return nearest;
}

void VideoWidget::updateCursor(QPoint position)
{
    if (dragged_point_ >= 0)
    {
        setCursor(Qt::ClosedHandCursor);
        return;
    }
    if (pointAt(position) >= 0)
    {
        setCursor(Qt::OpenHandCursor);
        return;
    }
    bool const addsPoint{edited_zone_id_ == 0 || lineAt(position) >= 0};
    setCursor(addsPoint ? Qt::CrossCursor : Qt::ArrowCursor);
}

void VideoWidget::mousePressEvent(QMouseEvent* event)
{
    if (!edit_mode_ || frame_.isNull() || dragged_point_ >= 0)
    {
        QWidget::mousePressEvent(event);
        return;
    }

    QPoint const position{event->pos()};
    int const point{pointAt(position)};
    if (event->button() == Qt::RightButton)
    {
        // An existing zone keeps the three points it needs.
        if (point >= 0 && (edited_zone_id_ == 0 || edit_points_.size() > 3))
        {
            rememberPoints();
            edit_points_.remove(point);
            pointsChanged();
        }
        return;
    }
    if (event->button() != Qt::LeftButton)
    {
        return;
    }

    if (point >= 0)
    {
        dragged_point_ = point;
        drag_moved_    = false;
    }
    else if (frameTargetRect().contains(position))
    {
        int const line{lineAt(position)};
        if (line < 0 && edited_zone_id_ != 0)
        {
            return;  // a click beside an existing zone would only spoil its shape
        }
        rememberPoints();
        dragged_point_ = line >= 0 ? line + 1 : static_cast<int>(edit_points_.size());
        drag_moved_    = true;  // adding and placing it is one change
        edit_points_.insert(dragged_point_, toNormalized(position));
        pointsChanged();
    }
    updateCursor(position);
}

void VideoWidget::mouseMoveEvent(QMouseEvent* event)
{
    if (!edit_mode_ || frame_.isNull())
    {
        QWidget::mouseMoveEvent(event);
        return;
    }
    bool const upperHalf{event->pos().y() < height() / 2};
    if (upperHalf != mouse_in_upper_half_)
    {
        mouse_in_upper_half_ = upperHalf;
        update();
    }
    if (dragged_point_ >= 0)
    {
        QPointF const moved{toNormalized(event->pos())};
        if (moved != edit_points_[dragged_point_])
        {
            if (!drag_moved_)
            {
                rememberPoints();
                drag_moved_ = true;
            }
            edit_points_[dragged_point_] = moved;
            pointsChanged();
        }
    }
    updateCursor(event->pos());
}

void VideoWidget::mouseReleaseEvent(QMouseEvent* event)
{
    if (!edit_mode_ || event->button() != Qt::LeftButton)
    {
        QWidget::mouseReleaseEvent(event);
        return;
    }
    dragged_point_ = -1;
    updateCursor(event->pos());
}

void VideoWidget::keyPressEvent(QKeyEvent* event)
{
    if (!edit_mode_)
    {
        QWidget::keyPressEvent(event);
        return;
    }
    if (event->matches(QKeySequence::Undo))
    {
        undo();
        return;
    }
    switch (event->key())
    {
        case Qt::Key_Backspace:
            undo();
            break;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            emit editFinished();
            break;
        case Qt::Key_Escape:
            emit editCancelled();
            break;
        default:
            QWidget::keyPressEvent(event);
            break;
    }
}

void VideoWidget::paintEvent(QPaintEvent* /*event*/)
{
    Theme const& theme{currentTheme()};
    QPainter painter(this);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);

    QPainterPath card{};
    card.addRoundedRect(QRectF{rect()}.adjusted(0.5, 0.5, -0.5, -0.5), 12.0, 12.0);
    painter.fillPath(card, frame_.isNull() ? theme.surface : QColor{Qt::black});

    if (frame_.isNull())
    {
        painter.setPen(theme.outline);
        painter.drawPath(card);

        QFont font{painter.font()};
        font.setPointSizeF(font.pointSizeF() * 1.4);
        QRect const title{0, height() / 2 - 40, width(), 40};
        painter.setFont(font);
        painter.setPen(theme.text);
        painter.drawText(title, Qt::AlignCenter, tr("No video"));
        painter.setFont(this->font());
        painter.setPen(theme.textMuted);
        painter.drawText(QRect{20, title.bottom() + 1, width() - 40, 60},
                         Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap,
                         tr("Enter a camera or choose a video file above, then press Start."));
        return;
    }

    // Scale to fit while preserving aspect ratio (letterbox), centered.
    QRect const target{frameTargetRect()};
    painter.setClipPath(card);
    painter.drawImage(target, frame_);
    paintZones(painter);
    painter.setClipping(false);

    if (still_)
    {
        QString const label{tr("Not live: last picture")};
        QRect text{painter.fontMetrics().boundingRect(label)};
        text.moveBottomRight(QPoint{width() - 22, height() - 18});
        painter.setPen(Qt::white);
        paintLabel(painter, text, Qt::AlignCenter, label);
    }
    if (edit_mode_)
    {
        paintEditedZone(painter);
        paintEditHint(painter);
    }
}

void VideoWidget::paintZones(QPainter& painter) const
{
    for (Core::Zone const& zone : zones_)
    {
        bool const isEdited{edit_mode_ && zone.id == edited_zone_id_};
        if (!zone.enabled || isEdited || zone.polygon.empty())
        {
            continue;
        }
        QPolygonF outline{};
        for (cv::Point2f const& point : zone.polygon)
        {
            outline.append(toWidget({point.x, point.y}));
        }
        bool const isAlarm{
            std::find(alarm_zone_ids_.begin(), alarm_zone_ids_.end(), zone.id) !=
            alarm_zone_ids_.end()};
        painter.setPen(QPen{isAlarm ? kAlarmColor : zoneColor(zone.type), isAlarm ? 4.0 : 2.0});
        painter.setBrush(Qt::NoBrush);
        painter.drawPolygon(outline);

        QString const name{QString::fromStdString(zone.name)};
        QRect text{painter.fontMetrics().boundingRect(name)};
        text.moveTopLeft(outline.first().toPoint() + QPoint{14, 10});
        // Keep the name in view when the first point is at the right or bottom edge.
        QRect const target{frameTargetRect()};
        text.moveRight(qMin(text.right(), target.right() - 12));
        text.moveBottom(qMin(text.bottom(), target.bottom() - 8));
        if (isAlarm)
        {
            painter.setPen(Qt::white);  // red on black is hard to read
        }
        paintLabel(painter, text, Qt::AlignCenter, name);
    }
}

void VideoWidget::paintEditedZone(QPainter& painter) const
{
    QPolygonF outline{};
    for (QPointF const& point : edit_points_)
    {
        outline.append(toWidget(point));
    }
    Core::PolygonProblem const problem{Core::findProblem(editPolygon())};
    bool const isBad{problem == Core::PolygonProblem::LinesCross ||
                     problem == Core::PolygonProblem::TooSmall};
    // Dashed as well as red, for people who see colours differently.
    painter.setPen(isBad ? QPen{QColor{255, 90, 80}, 2.0, Qt::DashLine} : QPen{kEditColor, 2.0});
    painter.setBrush(Qt::NoBrush);
    if (outline.size() >= 3)
    {
        painter.drawPolygon(outline);
    }
    else
    {
        painter.drawPolyline(outline);
    }
    painter.setPen(QPen{Qt::black, 1.0});
    painter.setBrush(kEditColor);
    for (QPointF const& point : outline)
    {
        painter.drawEllipse(point, 6.0, 6.0);
    }
}

void VideoWidget::paintEditHint(QPainter& painter) const
{
    Core::PolygonProblem const problem{Core::findProblem(editPolygon())};
    QString hint{};
    if (problem == Core::PolygonProblem::TooFewPoints)
    {
        hint = tr("Click around the area to add points (%1 of at least 3)")
                   .arg(static_cast<int>(edit_points_.size()));
    }
    else if (problem != Core::PolygonProblem::None)
    {
        hint = QStringLiteral("\u25B2 ") + describe(problem);
    }
    else
    {
        hint = tr("Drag a point to move it. Click a line to add a point. "
                  "Right-click a point to remove it.\n"
                  "Enter: finish   Ctrl+Z: undo   Esc: cancel");
    }
    int const flags{static_cast<int>(Qt::AlignCenter) | static_cast<int>(Qt::TextWordWrap)};
    QRect text{painter.fontMetrics().boundingRect(
        QRect{0, 0, width() - 60, height()}, flags, hint)};
    // Out of the way of the mouse, so every part of the picture can be reached.
    int const y{mouse_in_upper_half_ ? height() - 20 - text.height() / 2
                                     : 20 + text.height() / 2};
    text.moveCenter(QPoint{width() / 2, y});
    painter.setPen(Qt::white);
    paintLabel(painter, text, flags, hint);
}

}  // namespace UI
}  // namespace ZoneGuardAI
