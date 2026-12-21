#pragma once
// The one place that builds a MotionPolicy from a theme (W5.14). ThemePalette::reducedMotion turns reduction on (the
// system's "Show animations" setting, through MakeDefaultThemePalette); ThemePalette::reducedMotionForm says what it
// leaves: MotionMode::Remove (every motion lands) or MotionMode::Reduce (fades play, spatial motion and loops land).
#include <DxUi/DxUi.h>
#include <DxUi/FrameRuntime.h>

namespace DxUi::Detail
{
[[nodiscard]] inline MotionPolicy ThemeMotionPolicy(const ThemePalette& theme) noexcept
{
    return MotionPolicy{theme.reducedMotion, theme.reducedMotionForm};
}
} // namespace DxUi::Detail
