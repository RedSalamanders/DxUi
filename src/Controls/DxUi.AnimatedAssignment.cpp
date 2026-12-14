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
[[nodiscard]] ButtonVisualStyle ButtonFocus(const ThemePalette& theme, bool primary, bool after) noexcept
{
    return ResolveButtonVisualStyle(theme, true, false, false, true, true, primary, 0.0f, after ? 1.0f : 0.0f, false);
}
// Hovered or not while keyboard-focused: a primary Button's focus ring takes its color from its fill.
[[nodiscard]] ButtonVisualStyle ButtonHoverFocused(const ThemePalette& theme, bool primary, bool after) noexcept
{
    return ResolveButtonVisualStyle(theme, true, after, false, true, true, primary, after ? 1.0f : 0.0f, 1.0f, false);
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
// The border a Button draws: its resolved border where it shows, nothing where it does not (Paint's ShownColor).
[[nodiscard]] D2D1_COLOR_F ShownBorder(const ButtonVisualStyle& style) noexcept
{
    return style.showBorder ? style.border : Transparent(style.border);
}
// HAND-COPIED: a row's highlight as the Tree and Grid row resolvers paint it (DxUi.Tree.cpp, DxUi.Grid.cpp, private to their
// files: hover fill, focused selection fill; nothing painted at rest), outside rainbow mode. W5.4 binds these rows to the
// controls' paint code (a resolver it can call) when it converts them.
[[nodiscard]] D2D1_COLOR_F RowHover(const ThemePalette& theme, bool after) noexcept
{
    return after ? theme.hoverFill : Transparent(theme.hoverFill);
}
[[nodiscard]] D2D1_COLOR_F RowSelection(const ThemePalette& theme, bool after) noexcept
{
    return after ? theme.selectionFill : theme.hoverFill;
}
// HAND-COPIED from MenuBar::Paint (DxUi.Controls.cpp), which paints its item highlight inline: nothing at rest, the header
// hover fill when highlighted (an open item included), the header pressed fill while pressed.
[[nodiscard]] D2D1_COLOR_F MenuBarHighlight(const ThemePalette& theme, bool after) noexcept
{
    return after ? theme.headerHovered : Transparent(theme.headerHovered);
}
[[nodiscard]] D2D1_COLOR_F MenuBarPress(const ThemePalette& theme, bool after) noexcept
{
    return after ? theme.headerPressed : theme.headerHovered;
}
// HAND-COPIED from Splitter::Paint (DxUi.EditorControls.cpp), which paints its bar inline (enabled, not subtle): the border
// at rest, half way to the accent when hovered, the accent while dragged; its grip from subdued text to selection text.
[[nodiscard]] D2D1_COLOR_F SplitterBarHover(const ThemePalette& theme, bool after) noexcept
{
    return after ? BlendColor(theme.border, theme.accent, 0.5f) : theme.border;
}
[[nodiscard]] D2D1_COLOR_F SplitterBarPress(const ThemePalette& theme, bool after) noexcept
{
    return after ? theme.accent : BlendColor(theme.border, theme.accent, 0.5f);
}
[[nodiscard]] D2D1_COLOR_F SplitterGripPress(const ThemePalette& theme, bool after) noexcept
{
    return after ? theme.selectionText : theme.subduedText;
}
// TagPicker's field (TagPicker::Paint): the Edit combo box style it paints, hovered or not.
[[nodiscard]] ComboBoxVisualStyle TagPickerField(const ThemePalette& theme, bool after) noexcept
{
    return ResolveComboBoxVisualStyle(theme, ComboBoxVariant::Edit, true, after, false, false, false);
}
// HAND-COPIED from Slider::Paint (DxUi.Controls.cpp), which blends its thumb inline (enabled): the accent, toward the hover
// accent by the hover progress, then toward the pressed accent by the press progress; the accent alone in High Contrast.
[[nodiscard]] D2D1_COLOR_F SliderThumb(const ThemePalette& theme, float hover, float press) noexcept
{
    if (theme.highContrast)
        return theme.accent;
    return BlendColor(BlendColor(theme.accent, theme.accentHover, hover), theme.accentPressed, press);
}
[[nodiscard]] D2D1_COLOR_F SliderThumbHover(const ThemePalette& theme, bool after) noexcept
{
    return SliderThumb(theme, after ? 1.0f : 0.0f, 0.0f);
}
[[nodiscard]] D2D1_COLOR_F SliderThumbPress(const ThemePalette& theme, bool after) noexcept
{
    return SliderThumb(theme, 1.0f, after ? 1.0f : 0.0f);
}
// HAND-COPIED from Slider::Paint: the touch halo, nothing at rest; the accent at the halo opacity (kSliderTouchHaloOpacity,
// 0.24, times the touch progress) when touched; a ring of the selection fill in High Contrast.
[[nodiscard]] D2D1_COLOR_F SliderTouchHalo(const ThemePalette& theme, bool after) noexcept
{
    const D2D1_COLOR_F halo = theme.highContrast ? theme.selectionFill : D2D1::ColorF(theme.accent.r, theme.accent.g, theme.accent.b, 0.24f);
    return after ? halo : Transparent(halo);
}
[[nodiscard]] D2D1_COLOR_F MenuPopupRow(const ThemePalette& theme, bool after) noexcept
{
    const D2D1_COLOR_F fill = ResolveMenuRowHighlightColor(theme);
    return after ? fill : Transparent(fill);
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
    // A primary Button's border and a toggled Button's border show with the hover strength: from nothing (outside High Contrast).
    AnimatedColorPair{"Button",
                      "hover, focus tint",
                      "primary border",
                      kMicro,
                      [](const ThemePalette& t, bool after) noexcept { return ShownBorder(ButtonHover(t, true, after)); }},
    AnimatedColorPair{"Button",
                      "hover, focus tint",
                      "toggled border",
                      kMicro,
                      [](const ThemePalette& t, bool after) noexcept
{ return ShownBorder(ResolveButtonVisualStyle(t, true, after, false, false, false, false, after ? 1.0f : 0.0f, 0.0f, true)); }},
    AnimatedColorPair{"Button",
                      "hover, focus tint",
                      "border (focus)",
                      kMicro,
                      [](const ThemePalette& t, bool after) noexcept { return ButtonFocus(t, false, after).border; }},
    AnimatedColorPair{"Button",
                      "hover, focus tint",
                      "primary border (focus)",
                      kMicro,
                      [](const ThemePalette& t, bool after) noexcept { return ButtonFocus(t, true, after).border; }},
    // The ring appears by opacity (a scalar, below); a primary Button's ring also follows its fill when hovered while focused.
    AnimatedColorPair{"Button",
                      "hover, focus tint",
                      "primary focus ring (hover)",
                      kMicro,
                      [](const ThemePalette& t, bool after) noexcept { return ButtonHoverFocused(t, true, after).focus; }},
    AnimatedColorPair{"Button", "press", "fill", kMicro, [](const ThemePalette& t, bool after) noexcept { return ButtonPress(t, false, after).fill; }},
    AnimatedColorPair{"Button", "press", "border", kMicro, [](const ThemePalette& t, bool after) noexcept { return ButtonPress(t, false, after).border; }},
    AnimatedColorPair{"Button", "press", "primary fill", kMicro, [](const ThemePalette& t, bool after) noexcept { return ButtonPress(t, true, after).fill; }},
    AnimatedColorPair{
        "Button", "press", "primary border", kMicro, [](const ThemePalette& t, bool after) noexcept { return ButtonPress(t, true, after).border; }},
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
    AnimatedColorPair{"Toggle",
                      "track fill and border",
                      "knob border",
                      kControl,
                      [](const ThemePalette& t, bool after) noexcept { return ToggleChecked(t, after).knobBorder; }},
    AnimatedColorPair{"Toggle, Checkbox, RadioButton",
                      "hover, focus tint",
                      "Toggle row fill",
                      kMicro,
                      [](const ThemePalette& t, bool after) noexcept { return ToggleTint(t, after ? 1.0f : 0.0f, 0.0f).rowFill; }},
    AnimatedColorPair{"Toggle, Checkbox, RadioButton",
                      "hover, focus tint",
                      "Toggle row fill (focus)",
                      kMicro,
                      [](const ThemePalette& t, bool after) noexcept { return ToggleTint(t, 0.0f, after ? 1.0f : 0.0f).rowFill; }},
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
    // The dot, drawn only when checked, from nothing (the resolver's transparent dotFill) to its color, as its diameter grows.
    AnimatedColorPair{
        "RadioButton", "selected dot", "dot fill", kControl, [](const ThemePalette& t, bool after) noexcept { return RadioChecked(t, after).dotFill; }},
    AnimatedColorPair{"Slider", "thumb hover, press, touch halo", "thumb (hover)", kMicro, SliderThumbHover},
    AnimatedColorPair{"Slider", "thumb hover, press, touch halo", "thumb (press)", kMicro, SliderThumbPress},
    AnimatedColorPair{"Slider", "thumb hover, press, touch halo", "touch halo", kMicro, SliderTouchHalo},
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
    // The fill is the public resolver's; HAND-COPIED: that nothing is painted at rest (DxUi.ComboBox.cpp popup paint).
    AnimatedColorPair{"ComboBox",
                      "item highlight",
                      "popup active fill",
                      kMicro,
                      [](const ThemePalette& t, bool after) noexcept
{
    const D2D1_COLOR_F fill = ResolveComboBoxVisualStyle(t, ComboBoxVariant::Modern, true, false, true, true, false).popupActiveFill;
    return after ? fill : Transparent(fill);
}},
    // The ring is one color, shown or not: it appears by opacity, a scalar (below).
    AnimatedColorPair{
        "TextField", "focus border and ring", "border", kMicro, [](const ThemePalette& t, bool after) noexcept { return TextFieldFocus(t, after).border; }},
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
    // ColorSwatch has no selected state of its own: its selection is focus, which moves the border to the focus stroke.
    AnimatedColorPair{"Splitter, NumericStepper, ColorSwatch, TagPicker, ColorPicker",
                      "hover, press, selection",
                      "ColorSwatch border (selection)",
                      kMicro,
                      [](const ThemePalette& t, bool after) noexcept { return ResolveColorSwatchVisualStyle(t, true, false, false, after, after).border; }},
    AnimatedColorPair{
        "Splitter, NumericStepper, ColorSwatch, TagPicker, ColorPicker", "hover, press, selection", "Splitter bar (hover)", kMicro, SplitterBarHover},
    AnimatedColorPair{
        "Splitter, NumericStepper, ColorSwatch, TagPicker, ColorPicker", "hover, press, selection", "Splitter bar (press)", kMicro, SplitterBarPress},
    AnimatedColorPair{
        "Splitter, NumericStepper, ColorSwatch, TagPicker, ColorPicker", "hover, press, selection", "Splitter grip (press)", kMicro, SplitterGripPress},
    // NumericStepper's up and down buttons are icon-only Buttons: the Button resolver.
    AnimatedColorPair{"Splitter, NumericStepper, ColorSwatch, TagPicker, ColorPicker",
                      "hover, press, selection",
                      "NumericStepper button fill (hover)",
                      kMicro,
                      [](const ThemePalette& t, bool after) noexcept { return ButtonHover(t, false, after).fill; }},
    AnimatedColorPair{"Splitter, NumericStepper, ColorSwatch, TagPicker, ColorPicker",
                      "hover, press, selection",
                      "NumericStepper button fill (press)",
                      kMicro,
                      [](const ThemePalette& t, bool after) noexcept { return ButtonPress(t, false, after).fill; }},
    AnimatedColorPair{"Splitter, NumericStepper, ColorSwatch, TagPicker, ColorPicker",
                      "hover, press, selection",
                      "TagPicker field fill (hover)",
                      kMicro,
                      [](const ThemePalette& t, bool after) noexcept { return TagPickerField(t, after).fieldFill; }},
    AnimatedColorPair{"Splitter, NumericStepper, ColorSwatch, TagPicker, ColorPicker",
                      "hover, press, selection",
                      "TagPicker field border (hover)",
                      kMicro,
                      [](const ThemePalette& t, bool after) noexcept { return TagPickerField(t, after).fieldBorder; }},
    // ColorPicker paints no hover, press or selection color (its selection is a marker position): nothing to list.
    AnimatedColorPair{"MenuPopup", "row highlight", "row fill", kMicro, MenuPopupRow},
    AnimatedColorPair{"MenuBar", "item highlight", "item fill", kMicro, MenuBarHighlight},
    AnimatedColorPair{"MenuBar", "item highlight", "item fill (press)", kMicro, MenuBarPress},
    // A focus ring that appears and disappears by opacity is a scalar, an AnimatedFloat, not a color pair: PaintFocusRing's,
    // and the rings the Button family, Checkbox and TextField resolve as one color scaled by the focus amount or shown at all.
    // A ring whose color changes is a pair (the primary Button's, above).
};
} // namespace

std::span<const AnimatedColorPair> GetAnimatedColorPairs() noexcept
{
    return kAnimatedColorPairs;
}
} // namespace DxUi::Detail
