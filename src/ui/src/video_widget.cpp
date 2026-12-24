#include "ui/video_widget.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPolygon>

#include "ui/theme.h"

namespace ZoneGuardAI
{
namespace UI
{
VideoWidget::VideoWidget(QWidget* parent) : QWidget(parent)
{
    setMinimumSize(320, 240);
    setAccessibleName(tr("Video"));
}

void VideoWidget::setFrame(QImage const& frame)
{
    frame_ = frame;
    update();
}

void VideoWidget::clear()
{
    frame_ = QImage{};
    update();
}

void VideoWidget::setEditMode(bool enabled)
{
    edit_mode_ = enabled;
    setFocusPolicy(enabled ? Qt::StrongFocus : Qt::NoFocus);
    edit_points_.clear();
    setCursor(enabled ? Qt::CrossCursor : Qt::ArrowCursor);
    emit editPointsChanged(edit_points_.size());
    update();
}

void VideoWidget::clearEditPoints()
{
    edit_points_.clear();
    emit editPointsChanged(edit_points_.size());
    update();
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

void VideoWidget::mousePressEvent(QMouseEvent* event)
{
    if (!edit_mode_ || frame_.isNull() || event->button() != Qt::LeftButton)
    {
        QWidget::mousePressEvent(event);
        return;
    }

    QRect const target{frameTargetRect()};
    if (target.width() <= 0 || target.height() <= 0 || !target.contains(event->pos()))
    {
        return;
    }

    float const normalizedX{static_cast<float>(event->pos().x() - target.left()) /
                            static_cast<float>(target.width())};
    float const normalizedY{static_cast<float>(event->pos().y() - target.top()) /
                            static_cast<float>(target.height())};
    edit_points_.append(QPointF(normalizedX, normalizedY));
    emit editPointsChanged(edit_points_.size());
    update();
}

void VideoWidget::keyPressEvent(QKeyEvent* event)
{
    if (!edit_mode_)
    {
        QWidget::keyPressEvent(event);
        return;
    }
    switch (event->key())
    {
        case Qt::Key_Backspace:
            if (!edit_points_.isEmpty())
            {
                edit_points_.removeLast();
                emit editPointsChanged(edit_points_.size());
                update();
            }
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
    painter.setClipping(false);

    if (edit_mode_)
    {
        paintEditOverlay(painter, target);
    }
}

void VideoWidget::paintEditOverlay(QPainter& painter, QRect const& target)
{
    QString const hint{
        edit_points_.size() < 3
            ? tr("Click around the area to add points (%1 of at least 3)").arg(edit_points_.size())
            : tr("Enter: finish   Backspace: remove last point   Esc: cancel")};
    QRect box{painter.fontMetrics().boundingRect(hint).adjusted(-14, -8, 14, 8)};
    box.moveCenter(QPoint{width() / 2, 14 + box.height() / 2});
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor{0, 0, 0, 200});
    painter.drawRoundedRect(box, 8, 8);
    painter.setPen(Qt::white);
    painter.drawText(box, Qt::AlignCenter, hint);
    painter.setBrush(Qt::NoBrush);

    if (edit_points_.isEmpty())
    {
        return;
    }

    // Draw the in-progress zone polygon over the frame.
    QVector<QPoint> pixels{};
    pixels.reserve(edit_points_.size());
    for (QPointF const& point : edit_points_)
    {
        pixels.append(QPoint(target.left() + static_cast<int>(point.x() * target.width()),
                             target.top() + static_cast<int>(point.y() * target.height())));
    }

    QPen pen{QColor(255, 215, 0)};
    pen.setWidth(2);
    painter.setPen(pen);
    if (pixels.size() >= 2)
    {
        painter.drawPolyline(QPolygon(pixels));
        if (pixels.size() >= 3)
        {
            painter.drawLine(pixels.back(), pixels.front());
        }
    }
    painter.setBrush(QColor(255, 215, 0));
    for (QPoint const& pixel : pixels)
    {
        painter.drawEllipse(pixel, 4, 4);
    }
}

}  // namespace UI
}  // namespace ZoneGuardAI
