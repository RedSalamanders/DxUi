#include "DxUi.AnimatedAssignment.h"

#include <array>

namespace DxUi::Detail
{
namespace
{
// Button: (theme, enabled, hovered, pressed, focused, keyboardFocused, primary, hoverStrength, focusStrength, toggled).
[[nodiscard]] ButtonVisualStyle ButtonHover(const ThemePalette& theme, bool primary, bool after) noexcept
{
    return ResolveButtonVisualStyle(theme, true, after, false, false, false, primary, after ? 1.0f : 0.0f, 0.0f, false);
}
[[nodiscard]] ButtonVisualStyle ButtonPress(const ThemePalette& theme, bool primary, bool after) noexcept
{
    return ResolveButtonVisualStyle(theme, true, true, after, false, false, primary, 1.0f, 0.0f, false);
}
[[nodiscard]] ButtonVisualStyle ButtonFocus(const ThemePalette& theme, bool after) noexcept
{
    return ResolveButtonVisualStyle(theme, true, false, false, true, true, false, 0.0f, after ? 1.0f : 0.0f, false);
}
[[nodiscard]] ToggleVisualStyle ToggleChecked(const ThemePalette& theme, bool after) noexcept
{
    return ResolveToggleVisualStyle(theme, true, false, false, false, false, after, 0.0f, 0.0f);
}
[[nodiscard]] ToggleVisualStyle ToggleTint(const ThemePalette& theme, float hover, float focus) noexcept
{
    return ResolveToggleVisualStyle(theme, true, hover > 0.0f, false, focus > 0.0f, focus > 0.0f, false, hover, focus);
}
[[nodiscard]] CheckboxVisualStyle CheckboxChecked(const ThemePalette& theme, bool after) noexcept
{
    return ResolveCheckboxVisualStyle(theme, true, false, false, false, false, after, 0.0f, 0.0f);
}
[[nodiscard]] CheckboxVisualStyle CheckboxHover(const ThemePalette& theme, bool after) noexcept
{
    return ResolveCheckboxVisualStyle(theme, true, after, false, false, false, false, after ? 1.0f : 0.0f, 0.0f);
}
[[nodiscard]] RadioButtonVisualStyle RadioChecked(const ThemePalette& theme, bool after) noexcept
{
    return ResolveRadioButtonVisualStyle(theme, true, false, false, false, false, after, 0.0f, 0.0f);
}
[[nodiscard]] RadioButtonVisualStyle RadioHover(const ThemePalette& theme, bool after) noexcept
{
    return ResolveRadioButtonVisualStyle(theme, true, after, false, false, false, false, after ? 1.0f : 0.0f, 0.0f);
}
[[nodiscard]] TextFieldVisualStyle TextFieldFocus(const ThemePalette& theme, bool after) noexcept
{
    return ResolveTextFieldVisualStyle(theme, true, false, after, after);
}
[[nodiscard]] D2D1_COLOR_F Transparent(const D2D1_COLOR_F& color) noexcept
{
    return D2D1::ColorF(color.r, color.g, color.b, 0.0f);
}
// A row's highlight as the Tree and Grid row resolvers paint it (DxUi.Tree.cpp, DxUi.Grid.cpp: hover fill, focused selection
// fill; nothing painted at rest), outside rainbow mode.
[[nodiscard]] D2D1_COLOR_F RowHover(const ThemePalette& theme, bool after) noexcept
{
    return after ? theme.hoverFill : Transparent(theme.hoverFill);
}
[[nodiscard]] D2D1_COLOR_F RowSelection(const ThemePalette& theme, bool after) noexcept
{
    return after ? theme.selectionFill : theme.hoverFill;
}

constexpr MotionToken kMicro   = MotionToken::SpringMicro;
constexpr MotionToken kControl = MotionToken::SpringControl;

constexpr std::array kAnimatedColorPairs{
    AnimatedColorPair{
        "Button", "hover, focus tint", "fill", kMicro, [](const ThemePalette& t, bool after) noexcept { return ButtonHover(t, false, after).fill; }},
    AnimatedColorPair{
        "Button", "hover, focus tint", "border", kMicro, [](const ThemePalette& t, bool after) noexcept { return ButtonHover(t, false, after).border; }},
    AnimatedColorPair{
        "Button", "hover, focus tint", "primary fill", kMicro, [](const ThemePalette& t, bool after) noexcept { return ButtonHover(t, true, after).fill; }},
    AnimatedColorPair{
        "Button", "hover, focus tint", "focus ring", kMicro, [](const ThemePalette& t, bool after) noexcept { return ButtonFocus(t, after).focus; }},
    AnimatedColorPair{"Button", "press", "fill", kMicro, [](const ThemePalette& t, bool after) noexcept { return ButtonPress(t, false, after).fill; }},
    AnimatedColorPair{"Button", "press", "primary fill", kMicro, [](const ThemePalette& t, bool after) noexcept { return ButtonPress(t, true, after).fill; }},
    AnimatedColorPair{"Toggle",
                      "track fill and border",
                      "track fill",
                      kControl,
                      [](const ThemePalette& t, bool after) noexcept { return ToggleChecked(t, after).trackFill; }},
    AnimatedColorPair{"Toggle",
                      "track fill and border",
                      "track border",
                      kControl,
                      [](const ThemePalette& t, bool after) noexcept { return ToggleChecked(t, after).trackBorder; }},
    AnimatedColorPair{
        "Toggle", "track fill and border", "knob fill", kControl, [](const ThemePalette& t, bool after) noexcept { return ToggleChecked(t, after).knobFill; }},
    AnimatedColorPair{"Toggle, Checkbox, RadioButton",
                      "hover, focus tint",
                      "Toggle row fill",
                      kMicro,
                      [](const ThemePalette& t, bool after) noexcept { return ToggleTint(t, after ? 1.0f : 0.0f, 0.0f).rowFill; }},
    AnimatedColorPair{"Toggle, Checkbox, RadioButton",
                      "hover, focus tint",
                      "Toggle focus ring",
                      kMicro,
                      [](const ThemePalette& t, bool after) noexcept { return ToggleTint(t, 0.0f, after ? 1.0f : 0.0f).focus; }},
    AnimatedColorPair{"Toggle, Checkbox, RadioButton",
                      "hover, focus tint",
                      "Checkbox hover fill",
                      kMicro,
                      [](const ThemePalette& t, bool after) noexcept { return CheckboxHover(t, after).hoverFill; }},
    AnimatedColorPair{"Toggle, Checkbox, RadioButton",
                      "hover, focus tint",
                      "RadioButton hover fill",
                      kMicro,
                      [](const ThemePalette& t, bool after) noexcept { return RadioHover(t, after).hoverFill; }},
    AnimatedColorPair{"Checkbox",
                      "indicator fill",
                      "indicator fill",
                      kControl,
                      [](const ThemePalette& t, bool after) noexcept { return CheckboxChecked(t, after).indicatorFill; }},
    AnimatedColorPair{"Checkbox",
                      "indicator fill",
                      "indicator border",
                      kControl,
                      [](const ThemePalette& t, bool after) noexcept { return CheckboxChecked(t, after).indicatorBorder; }},
    AnimatedColorPair{
        "RadioButton", "selected dot", "circle fill", kControl, [](const ThemePalette& t, bool after) noexcept { return RadioChecked(t, after).circleFill; }},
    AnimatedColorPair{"RadioButton",
                      "selected dot",
                      "circle border",
                      kControl,
                      [](const ThemePalette& t, bool after) noexcept { return RadioChecked(t, after).circleBorder; }},
    AnimatedColorPair{"Scrollbar (`Grid`, `Tree`)",
                      "track and thumb hot color",
                      "track",
                      kMicro,
                      [](const ThemePalette& t, bool after) noexcept { return ResolveScrollbarVisuals(t, after, false, false).track; }},
    AnimatedColorPair{"Scrollbar (`Grid`, `Tree`)",
                      "track and thumb hot color",
                      "thumb",
                      kMicro,
                      [](const ThemePalette& t, bool after) noexcept { return ResolveScrollbarVisuals(t, false, after, false).thumb; }},
    AnimatedColorPair{"Tree", "hover and selection highlight; reorder drop", "row hover", kMicro, RowHover},
    AnimatedColorPair{"Tree", "hover and selection highlight; reorder drop", "row selection", kMicro, RowSelection},
    AnimatedColorPair{"Grid", "hover and selection highlight", "row hover", kMicro, RowHover},
    AnimatedColorPair{"Grid", "hover and selection highlight", "row selection", kMicro, RowSelection},
    AnimatedColorPair{"ComboBox",
                      "item highlight",
                      "popup active fill",
                      kMicro,
                      [](const ThemePalette& t, bool after) noexcept
{
    const D2D1_COLOR_F fill = ResolveComboBoxVisualStyle(t, ComboBoxVariant::Modern, true, false, true, true, false).popupActiveFill;
    return after ? fill : Transparent(fill);
}},
    AnimatedColorPair{
        "TextField", "focus border and ring", "border", kMicro, [](const ThemePalette& t, bool after) noexcept { return TextFieldFocus(t, after).border; }},
    AnimatedColorPair{"TextField",
                      "focus border and ring",
                      "focus ring",
                      kMicro,
                      [](const ThemePalette& t, bool after) noexcept
{
    const D2D1_COLOR_F ring = TextFieldFocus(t, true).focus;
    return after ? ring : Transparent(ring);
}},
    AnimatedColorPair{"Splitter, NumericStepper, ColorSwatch, TagPicker, ColorPicker",
                      "hover, press, selection",
                      "ColorSwatch fill (hover)",
                      kMicro,
                      [](const ThemePalette& t, bool after) noexcept { return ResolveColorSwatchVisualStyle(t, true, after, false, false).fill; }},
    AnimatedColorPair{"Splitter, NumericStepper, ColorSwatch, TagPicker, ColorPicker",
                      "hover, press, selection",
                      "ColorSwatch border (hover)",
                      kMicro,
                      [](const ThemePalette& t, bool after) noexcept { return ResolveColorSwatchVisualStyle(t, true, after, false, false).border; }},
    AnimatedColorPair{"Splitter, NumericStepper, ColorSwatch, TagPicker, ColorPicker",
                      "hover, press, selection",
                      "ColorSwatch fill (press)",
                      kMicro,
                      [](const ThemePalette& t, bool after) noexcept { return ResolveColorSwatchVisualStyle(t, true, true, after, false).fill; }},
};
} // namespace

std::span<const AnimatedColorPair> GetAnimatedColorPairs() noexcept
{
    return kAnimatedColorPairs;
}
} // namespace DxUi::Detail
