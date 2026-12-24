#include "ui/theme.h"

#include <utility>
#include <vector>

#include <QApplication>
#include <QPalette>

#include "ui/control_style.h"

namespace ZoneGuardAI
{
namespace UI
{
namespace
{
Theme& activeTheme()
{
    static Theme theme{Theme::dark()};
    return theme;
}

QPalette paletteFor(Theme const& theme)
{
    QPalette palette{};
    palette.setColor(QPalette::Window, theme.background);
    palette.setColor(QPalette::WindowText, theme.text);
    palette.setColor(QPalette::Base, theme.surface);
    palette.setColor(QPalette::AlternateBase, theme.raised);
    palette.setColor(QPalette::Text, theme.text);
    palette.setColor(QPalette::Button, theme.raised);
    palette.setColor(QPalette::ButtonText, theme.text);
    palette.setColor(QPalette::ToolTipBase, theme.raised);
    palette.setColor(QPalette::ToolTipText, theme.text);
    palette.setColor(QPalette::PlaceholderText, theme.textMuted);
    palette.setColor(QPalette::Highlight, theme.accent);
    palette.setColor(QPalette::HighlightedText, theme.textOnAccent);
    palette.setColor(QPalette::Link, theme.accent);
    for (QPalette::ColorRole const role :
         {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
    {
        palette.setColor(QPalette::Disabled, role, theme.control);
    }
    return palette;
}

// @role is replaced by the colour of that name.
char const* const kStyleSheet{R"(
QToolTip { background: @raised; color: @text; border: 1px solid @outline; padding: 6px; }

#header { background: @surface; border-bottom: 1px solid @outline; }
#appTitle { font-weight: 600; }

#statusPill { border-radius: 14px; padding: 5px 14px; font-weight: 600;
              background: @raised; color: @textMuted; }
#statusPill[state="ok"] { color: @ok; }
#statusPill[state="busy"], #statusPill[state="warning"] { color: @warning; }
#statusPill[state="problem"] { background: @danger; color: @textOnDanger; }

#problemBanner { background: @raised; color: @text; border-left: 4px solid @warning;
                 padding: 10px 12px; }
#problemBanner[critical="true"] { border-left-color: @dangerText; }

#alertBar { background: @danger; border-radius: 10px; }
#alertBar QLabel { color: @textOnDanger; }
#alertBar QPushButton { background: @textOnDanger; color: @danger; border-color: @textOnDanger; }
#alertBar QPushButton:focus { border: 2px solid @text; }

QLabel[role="muted"] { color: @textMuted; }
QLabel[role="heading"] { font-weight: 600; }

QPushButton { background: @raised; color: @text; border: 1px solid @outline; border-radius: 8px;
              padding: 7px 16px; min-height: 20px; }
QPushButton:hover { border-color: @control; }
QPushButton:pressed { background: @outline; }
QPushButton:focus { border: 2px solid @accent; padding: 6px 15px; }
QPushButton:disabled { color: @control; }
QPushButton[role="primary"] { background: @accent; color: @textOnAccent; border-color: @accent;
                              font-weight: 600; }
QPushButton[role="primary"]:hover { border-color: @text; }
QPushButton[role="primary"]:focus { border: 2px solid @text; }
QPushButton[role="primary"]:disabled { background: @raised; color: @control;
                                       border-color: @outline; }
QPushButton[role="danger"] { color: @dangerText; }
QPushButton[role="danger"]:disabled { color: @control; }

QLineEdit { background: @background; color: @text; border: 1px solid @control;
            border-radius: 8px; padding: 6px 10px; min-height: 20px;
            selection-background-color: @accent; selection-color: @textOnAccent; }
QLineEdit:focus { border: 2px solid @accent; padding: 5px 9px; }
QLineEdit:disabled { color: @textMuted; border-color: @outline; }

QTabWidget::pane { border: none; }
QTabBar { background: transparent; }
QTabBar::tab { background: transparent; color: @textMuted; border: none;
               border-bottom: 3px solid transparent; padding: 10px 16px; }
QTabBar::tab:hover { color: @text; }
QTabBar::tab:selected { color: @text; border-bottom-color: @accent; font-weight: 600; }
QTabBar::tab:focus { color: @accent; }

#panel { background: @surface; border-left: 1px solid @outline; }
#panel QScrollArea, #settingsPage { background: transparent; border: none; }
QListWidget { background: @background; border: 1px solid @outline; border-radius: 10px;
              padding: 4px; }
QListWidget:focus { border: 2px solid @accent; padding: 3px; }
#zoneList::item { padding: 8px 6px; border: 1px solid transparent; border-radius: 6px; }
#zoneList::item:hover { background: @raised; }
#zoneList::item:selected { background: @raised; color: @text; border-color: @accent; }

QStatusBar { background: @surface; color: @textMuted; border-top: 1px solid @outline; }
QStatusBar QLabel { color: @textMuted; padding: 2px 8px; }
QStatusBar::item { border: none; }

QScrollBar:vertical { background: transparent; width: 10px; margin: 2px; }
QScrollBar::handle:vertical { background: @control; border-radius: 3px; min-height: 32px; }
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }
)"};

QString styleSheetFor(Theme const& theme)
{
    // Longer names first: "@text" is also the start of "@textMuted".
    std::vector<std::pair<char const*, QColor>> const roles{{"@textOnAccent", theme.textOnAccent},
                                                            {"@textOnDanger", theme.textOnDanger},
                                                            {"@textMuted", theme.textMuted},
                                                            {"@text", theme.text},
                                                            {"@dangerText", theme.dangerText},
                                                            {"@danger", theme.danger},
                                                            {"@background", theme.background},
                                                            {"@surface", theme.surface},
                                                            {"@raised", theme.raised},
                                                            {"@outline", theme.outline},
                                                            {"@control", theme.control},
                                                            {"@accent", theme.accent},
                                                            {"@ok", theme.ok},
                                                            {"@warning", theme.warning}};
    QString sheet{QString::fromLatin1(kStyleSheet)};
    for (auto const& [role, color] : roles)
    {
        sheet.replace(QLatin1String(role), color.name());
    }
    return sheet;
}
}  // namespace

Theme Theme::dark()
{
    Theme theme{};
    theme.background   = QColor{0x0F, 0x14, 0x19};
    theme.surface      = QColor{0x17, 0x1E, 0x26};
    theme.raised       = QColor{0x22, 0x2C, 0x37};
    theme.outline      = QColor{0x2F, 0x3B, 0x48};
    theme.control      = QColor{0x6F, 0x7F, 0x8F};
    theme.text         = QColor{0xE8, 0xED, 0xF2};
    theme.textMuted    = QColor{0xA3, 0xB0, 0xBD};
    theme.accent       = QColor{0x5A, 0xA9, 0xFF};
    theme.textOnAccent = QColor{0x06, 0x12, 0x1F};
    theme.danger       = QColor{0xC6, 0x28, 0x28};
    theme.textOnDanger = QColor{0xFF, 0xFF, 0xFF};
    theme.dangerText   = QColor{0xFF, 0x8A, 0x80};
    theme.ok           = QColor{0x4A, 0xDE, 0x8B};
    theme.warning      = QColor{0xFF, 0xB7, 0x4D};
    return theme;
}

Theme Theme::light()
{
    Theme theme{};
    theme.background   = QColor{0xF3, 0xF5, 0xF8};
    theme.surface      = QColor{0xFF, 0xFF, 0xFF};
    theme.raised       = QColor{0xE9, 0xED, 0xF2};
    theme.outline      = QColor{0xD0, 0xD7, 0xDF};
    theme.control      = QColor{0x76, 0x84, 0x91};
    theme.text         = QColor{0x17, 0x21, 0x2B};
    theme.textMuted    = QColor{0x4C, 0x5A, 0x67};
    theme.accent       = QColor{0x15, 0x65, 0xC0};
    theme.textOnAccent = QColor{0xFF, 0xFF, 0xFF};
    theme.danger       = QColor{0xC6, 0x28, 0x28};
    theme.textOnDanger = QColor{0xFF, 0xFF, 0xFF};
    theme.dangerText   = QColor{0xB7, 0x1C, 0x1C};
    theme.ok           = QColor{0x14, 0x6B, 0x3A};
    theme.warning      = QColor{0x80, 0x4C, 0x00};
    return theme;
}

void applyTheme(QApplication& app, Theme const& theme)
{
    activeTheme() = theme;
    app.setStyle(new ControlStyle{});  // the same look on every platform
    app.setPalette(paletteFor(theme));
    app.setStyleSheet(styleSheetFor(theme));
}

Theme const& currentTheme()
{
    return activeTheme();
}

}  // namespace UI
}  // namespace ZoneGuardAI
