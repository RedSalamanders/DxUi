#pragma once
// The one place that decides which form of reduced motion a theme gives (W5.14). ThemePalette::reducedMotion turns reduction
// on (the system's "Show animations" setting, through MakeDefaultThemePalette) and ThemePalette::reducedMotionForm names its
// form. Only the page changes follow the form (ThemeMotionMode); for every other motion a reduced theme gives
// MotionMode::Remove (ThemeMotionPolicy: every motion lands). The motion core judges a motion by its token alone, so under
// MotionMode::Reduce a transform moved by a fade token would travel. Once each call names the class of what it moves,
// ThemeMotionPolicy reads the form too.
#include <DxUi/DxUi.h>
#include <DxUi/FrameRuntime.h>

namespace DxUi::Detail
{
// Not inlined: with a constant form inlined into its callers, the link-time code generation of MSVC 14.52.37025 stops in
// DxUi.Tree.cpp and DxUi.ComboBox.cpp with an internal error (C1001, Release). To drop once the form is read here.
[[nodiscard]] __declspec(noinline) inline MotionPolicy ThemeMotionPolicy(const ThemePalette& theme) noexcept
{
    return MotionPolicy{theme.reducedMotion, MotionMode::Remove};
}

// The mode a theme really gives, its form of reduced motion included. For the code that already draws the Reduce form: the page
// changes of PageHost and TabControl, through ResolvePageTransitionMode, its one caller. Everything else asks
// ThemeMotionPolicy, which joins this function when the controls follow the form.
[[nodiscard]] inline MotionMode ThemeMotionMode(const ThemePalette& theme) noexcept
{
    return MotionPolicy{theme.reducedMotion, theme.reducedMotionForm}.Mode();
}
} // namespace DxUi::Detail
