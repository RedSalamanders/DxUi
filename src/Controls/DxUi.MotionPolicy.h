#pragma once
// The one place that decides which form of reduced motion a theme gives (W5.14). ThemePalette::reducedMotion turns reduction
// on (the system's "Show animations" setting, through MakeDefaultThemePalette). ThemePalette::reducedMotionForm is not read
// yet: a theme always gives MotionMode::Remove (every motion lands). The motion core judges a motion by its token alone, so
// under MotionMode::Reduce a transform moved by a fade token would travel. Once each call names the class of what it moves,
// the form is read here.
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
} // namespace DxUi::Detail
