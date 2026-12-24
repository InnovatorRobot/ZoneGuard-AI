#ifndef ZoneGuardAI_UI_CONTROL_STYLE_H_
#define ZoneGuardAI_UI_CONTROL_STYLE_H_

#include <QProxyStyle>

namespace ZoneGuardAI
{
namespace UI
{
/**
 * Fusion with flat check boxes, combo boxes and spin boxes in the theme colours.
 * Style sheets could do this only with image files for every arrow and tick.
 */
class ControlStyle : public QProxyStyle
{
    Q_OBJECT

 public:
    ControlStyle();

    void drawPrimitive(PrimitiveElement element,
                       QStyleOption const* option,
                       QPainter* painter,
                       QWidget const* widget) const override;
    void drawComplexControl(ComplexControl control,
                            QStyleOptionComplex const* option,
                            QPainter* painter,
                            QWidget const* widget) const override;
    QRect subControlRect(ComplexControl control,
                         QStyleOptionComplex const* option,
                         SubControl subControl,
                         QWidget const* widget) const override;
    int pixelMetric(PixelMetric metric,
                    QStyleOption const* option,
                    QWidget const* widget) const override;
};

}  // namespace UI
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_UI_CONTROL_STYLE_H_
