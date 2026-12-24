#include "ui/control_style.h"

#include <QPainter>
#include <QPolygonF>
#include <QStyleOption>

#include "ui/theme.h"

namespace ZoneGuardAI
{
namespace UI
{
namespace
{
void drawField(QPainter* painter, QRect const& rect, QStyle::State state)
{
    Theme const& theme{currentTheme()};
    bool const enabled{(state & QStyle::State_Enabled) != 0};
    bool const focused{enabled && (state & QStyle::State_HasFocus) != 0};
    double const width{focused ? 2.0 : 1.0};
    QColor const idle{enabled ? theme.control : theme.outline};
    painter->setPen(QPen{focused ? theme.accent : idle, width});
    painter->setBrush(theme.surface);
    painter->drawRoundedRect(
        QRectF{rect}.adjusted(width / 2, width / 2, -width / 2, -width / 2),
        8,
        8);
}

void drawChevron(QPainter* painter, QRect const& rect, bool up, bool enabled)
{
    Theme const& theme{currentTheme()};
    QPointF const center{QRectF{rect}.center()};
    double const dy{up ? -2.0 : 2.0};
    painter->setPen(QPen{enabled ? theme.text : theme.control,
                         1.6,
                         Qt::SolidLine,
                         Qt::RoundCap,
                         Qt::RoundJoin});
    painter->drawPolyline(QPolygonF{{center + QPointF{-4.0, -dy},
                                     center + QPointF{0.0, dy},
                                     center + QPointF{4.0, -dy}}});
}
}  // namespace

ControlStyle::ControlStyle() : QProxyStyle{QStringLiteral("Fusion")} {}

void ControlStyle::drawPrimitive(PrimitiveElement element,
                                 QStyleOption const* option,
                                 QPainter* painter,
                                 QWidget const* widget) const
{
    if (element != PE_IndicatorCheckBox && element != PE_IndicatorItemViewItemCheck)
    {
        QProxyStyle::drawPrimitive(element, option, painter, widget);
        return;
    }

    Theme const& theme{currentTheme()};
    bool const checked{(option->state & State_On) != 0};
    bool const enabled{(option->state & State_Enabled) != 0};
    QColor const fill{enabled ? theme.accent : theme.control};
    double const size{qMin(option->rect.width(), option->rect.height()) - 1.0};
    QRectF box{0.0, 0.0, size, size};
    box.moveCenter(QRectF{option->rect}.center());

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(QPen{checked ? fill : theme.control, 1.5});
    painter->setBrush(checked ? fill : theme.surface);
    painter->drawRoundedRect(box, 4, 4);
    if (checked)
    {
        auto const at = [&box](double x, double y) {
            return QPointF{box.left() + x * box.width(), box.top() + y * box.height()};
        };
        painter->setPen(
            QPen{theme.textOnAccent, size / 8.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin});
        painter->drawPolyline(QPolygonF{{at(0.24, 0.52), at(0.43, 0.71), at(0.77, 0.31)}});
    }
    painter->restore();
}

void ControlStyle::drawComplexControl(ComplexControl control,
                                      QStyleOptionComplex const* option,
                                      QPainter* painter,
                                      QWidget const* widget) const
{
    bool const enabled{(option->state & State_Enabled) != 0};
    if (control == CC_ComboBox)
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        drawField(painter, option->rect, option->state);
        drawChevron(painter,
                    proxy()->subControlRect(control, option, SC_ComboBoxArrow, widget),
                    false,
                    enabled);
        painter->restore();
        return;
    }
    if (control == CC_SpinBox)
    {
        auto const* const spin{qstyleoption_cast<QStyleOptionSpinBox const*>(option)};
        QAbstractSpinBox::StepEnabled const steps{
            spin != nullptr ? spin->stepEnabled : QAbstractSpinBox::StepEnabled{}};
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        drawField(painter, option->rect, option->state);
        drawChevron(painter,
                    proxy()->subControlRect(control, option, SC_SpinBoxUp, widget),
                    true,
                    enabled && (steps & QAbstractSpinBox::StepUpEnabled) != 0);
        drawChevron(painter,
                    proxy()->subControlRect(control, option, SC_SpinBoxDown, widget),
                    false,
                    enabled && (steps & QAbstractSpinBox::StepDownEnabled) != 0);
        painter->restore();
        return;
    }
    QProxyStyle::drawComplexControl(control, option, painter, widget);
}

QRect ControlStyle::subControlRect(ComplexControl control,
                                   QStyleOptionComplex const* option,
                                   SubControl subControl,
                                   QWidget const* widget) const
{
    QRect const rect{QProxyStyle::subControlRect(control, option, subControl, widget)};
    bool const mirrored{option->direction == Qt::RightToLeft};
    bool const text{(control == CC_ComboBox && subControl == SC_ComboBoxEditField) ||
                    (control == CC_SpinBox && subControl == SC_SpinBoxEditField)};
    bool const arrow{(control == CC_ComboBox && subControl == SC_ComboBoxArrow) ||
                     (control == CC_SpinBox &&
                      (subControl == SC_SpinBoxUp || subControl == SC_SpinBoxDown))};
    if (text)
    {
        // Line the text up with the text of a line edit, and leave room for the arrow.
        return rect.adjusted(6, 0, -6, 0);
    }
    if (arrow)
    {
        return rect.translated(mirrored ? 5 : -5, 0);
    }
    return rect;
}

int ControlStyle::pixelMetric(PixelMetric metric,
                              QStyleOption const* option,
                              QWidget const* widget) const
{
    if (metric == PM_IndicatorWidth || metric == PM_IndicatorHeight)
    {
        return qMax(18, QProxyStyle::pixelMetric(metric, option, widget));
    }
    return QProxyStyle::pixelMetric(metric, option, widget);
}

}  // namespace UI
}  // namespace ZoneGuardAI
