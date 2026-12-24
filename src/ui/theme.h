#ifndef ZoneGuardAI_UI_THEME_H_
#define ZoneGuardAI_UI_THEME_H_

#include <QColor>
#include <QString>

class QApplication;

namespace ZoneGuardAI
{
namespace UI
{
/**
 * Colours by role. Widgets use these names only, so both themes stay complete.
 * Text colours keep a contrast of at least 4.5:1 on the surfaces they are used on.
 */
struct Theme
{
    QColor background;   // window
    QColor surface;      // cards and lists
    QColor raised;       // buttons and hovered rows
    QColor outline;      // decorative borders
    QColor control;      // borders of inputs, needed to recognise them
    QColor text;
    QColor textMuted;
    QColor accent;       // primary action, selection and keyboard focus
    QColor textOnAccent;
    QColor danger;       // alarms
    QColor textOnDanger;
    QColor dangerText;   // danger as text or icon on a surface
    QColor ok;
    QColor warning;

    static Theme dark();
    static Theme light();
};

/** Style the whole application. Safe to call again to switch themes. */
void applyTheme(QApplication& app, Theme const& theme);

/** The theme applied last, for custom painting. */
Theme const& currentTheme();

}  // namespace UI
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_UI_THEME_H_
