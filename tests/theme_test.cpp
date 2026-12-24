#include "ui/theme.h"

#include <algorithm>
#include <cmath>

#include <gtest/gtest.h>

namespace
{
using ZoneGuardAI::UI::Theme;

// Contrast ratio as defined by WCAG 2.
double luminance(QColor const& color)
{
    auto const linear = [](double channel) {
        return channel <= 0.04045 ? channel / 12.92 : std::pow((channel + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF()) +
           0.0722 * linear(color.blueF());
}

double contrast(QColor const& a, QColor const& b)
{
    double const lighter{std::max(luminance(a), luminance(b))};
    double const darker{std::min(luminance(a), luminance(b))};
    return (lighter + 0.05) / (darker + 0.05);
}

TEST(Theme, TextAndControlsAreReadable)
{
    for (Theme const& theme : {Theme::dark(), Theme::light()})
    {
        for (QColor const& surface : {theme.background, theme.surface, theme.raised})
        {
            EXPECT_GE(contrast(theme.text, surface), 4.5);
            EXPECT_GE(contrast(theme.textMuted, surface), 4.5);
            EXPECT_GE(contrast(theme.dangerText, surface), 4.5);
            EXPECT_GE(contrast(theme.ok, surface), 4.5);
            EXPECT_GE(contrast(theme.warning, surface), 4.5);
            // Borders and focus rings: 3:1 is required.
            EXPECT_GE(contrast(theme.control, surface), 3.0);
            EXPECT_GE(contrast(theme.accent, surface), 3.0);
        }
        EXPECT_GE(contrast(theme.textOnAccent, theme.accent), 4.5);
        EXPECT_GE(contrast(theme.textOnDanger, theme.danger), 4.5);
    }
}
}  // namespace
