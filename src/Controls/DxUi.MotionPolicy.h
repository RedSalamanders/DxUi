#pragma once
// The one place that decides which form of reduced motion a theme gives (W5.14). ThemePalette::reducedMotion turns reduction
// on (the system's "Show animations" setting, through MakeDefaultThemePalette) and ThemePalette::reducedMotionForm names its
// form: MotionMode::Remove, the default, lands every motion; MotionMode::Reduce keeps the fades (a color or an opacity in
// place) and lands what moves and what loops. A motion is judged by the class of what it moves: a control names it where it
// decides whether a change lands (StateChangeLandsAtOnce), and the motion core takes it from the token (ClassOf) unless the
// call names another (PolicyOfClass, MovedAs).
#include <DxUi/DxUi.h>
#include <DxUi/FrameRuntime.h>

namespace DxUi::Detail
{
[[nodiscard]] inline MotionPolicy ThemeMotionPolicy(const ThemePalette& theme) noexcept
{
    return MotionPolicy{theme.reducedMotion, theme.reducedMotionForm};
}

// The mode of that policy: what a page change, which draws each mode its own way, is resolved from (ResolvePageTransitionMode).
[[nodiscard]] inline MotionMode ThemeMotionMode(const ThemePalette& theme) noexcept
{
    return ThemeMotionPolicy(theme).Mode();
}
} // namespace DxUi::Detail
