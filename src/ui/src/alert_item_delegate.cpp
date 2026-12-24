#include "ui/alert_item_delegate.h"

#include <QPainter>
#include <QPainterPath>

#include "ui/theme.h"

namespace ZoneGuardAI
{
namespace UI
{
namespace
{
constexpr int kPadding{10};
constexpr int kGap{3};      // between cards and between the two lines
constexpr int kIconSize{20};
}  // namespace

void AlertItemDelegate::paint(QPainter* painter,
                              QStyleOptionViewItem const& option,
                              QModelIndex const& index) const
{
    Theme const& theme{currentTheme()};
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);

    QRect const card{option.rect.adjusted(kGap, kGap, -kGap, -kGap)};
    bool const selected{(option.state & QStyle::State_Selected) != 0};
    painter->setPen(QPen{selected ? theme.accent : theme.outline, selected ? 2.0 : 1.0});
    painter->setBrush(theme.raised);
    painter->drawRoundedRect(card, 8, 8);

    bool const mirrored{option.direction == Qt::RightToLeft};
    QRect const content{card.adjusted(kPadding, kPadding, -kPadding, -kPadding)};
    QRectF const icon{QStyle::visualRect(
        option.direction,
        content,
        QRect{content.left(), content.center().y() - kIconSize / 2, kIconSize, kIconSize})};
    QPainterPath triangle{};
    triangle.moveTo(icon.center().x(), icon.top());
    triangle.lineTo(icon.right(), icon.bottom());
    triangle.lineTo(icon.left(), icon.bottom());
    triangle.closeSubpath();
    painter->setPen(QPen{theme.dangerText, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin});
    painter->setBrush(Qt::NoBrush);
    painter->drawPath(triangle);
    painter->drawLine(QPointF{icon.center().x(), icon.top() + 7.0},
                      QPointF{icon.center().x(), icon.top() + 12.0});
    painter->drawPoint(QPointF{icon.center().x(), icon.top() + 16.0});

    int const offset{kIconSize + kPadding};
    QRect const text{mirrored ? content.adjusted(0, 0, -offset, 0)
                              : content.adjusted(offset, 0, 0, 0)};
    int const alignment{static_cast<int>(Qt::AlignVCenter) |
                        static_cast<int>(mirrored ? Qt::AlignRight : Qt::AlignLeft)};

    QFont font{option.font};
    font.setBold(true);
    QFontMetrics const titleMetrics{font};
    painter->setFont(font);
    painter->setPen(theme.text);
    painter->drawText(QRect{text.left(), text.top(), text.width(), titleMetrics.height()},
                      alignment,
                      titleMetrics.elidedText(index.data(Qt::DisplayRole).toString(),
                                              Qt::ElideRight,
                                              text.width()));
    painter->setFont(option.font);
    painter->setPen(theme.textMuted);
    painter->drawText(QRect{text.left(),
                            text.top() + titleMetrics.height() + kGap,
                            text.width(),
                            option.fontMetrics.height()},
                      alignment,
                      option.fontMetrics.elidedText(index.data(kDetailRole).toString(),
                                                    Qt::ElideRight,
                                                    text.width()));
    painter->restore();
}

QSize AlertItemDelegate::sizeHint(QStyleOptionViewItem const& option,
                                  QModelIndex const& /*index*/) const
{
    QFont font{option.font};
    font.setBold(true);
    return {0,
            QFontMetrics{font}.height() + option.fontMetrics.height() + 2 * kPadding + 3 * kGap};
}

}  // namespace UI
}  // namespace ZoneGuardAI
