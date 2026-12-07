#pragma once
// Render effects (performance and motion plan W5.3; Specs/UI/UI_ControlsAndLayout.md, "Render effects"). Library-internal: the
// storage behind Control::SetRenderTransform, SetOpacity and SetClip, allocated in the control's side state by the first
// setter that changes a value from its default. RenderEffectsAccess (DxUi.Internal.h) reads it.
#include "DxUi.AnimatedAssignment.h"

#include <wil/com.h>

namespace DxUi
{
struct Control::RenderEffects final
{
    // The transform's six components (_11, _12, _21, _22, _31, _32), applied about the centre of the control's bounds.
    Detail::AnimatedVector<6> transform{{1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f}, Detail::MotionToken::SpringControl};
    Detail::AnimatedFloat opacity{1.0f, Detail::MotionToken::SpringControl};
    // The clip's left, top, right, bottom, radius x and radius y, in the control's own coordinates (bounds origin at 0, 0).
    Detail::AnimatedVector<6> clip{};
    bool hasClip = false;
    // The animation clock (microseconds) of the frame whose pixels are on screen: a change or a moving frame repaints the
    // subtree's extent under the effects sampled then, before the new one.
    uint64_t shownUs = 0u;
    // The clip's geometry at its target, made only for a rounded clip or one under a rotating transform, when the target
    // changes (never per frame: a moving clip maps it through the layer's mask transform). Device independent.
    wil::com_ptr_nothrow<ID2D1RoundedRectangleGeometry> clipGeometry;
    D2D1_ROUNDED_RECT clipGeometryRect{};
    const ID2D1Factory* clipGeometryFactory = nullptr; // compared only: a geometry is used with targets of its own factory
};
} // namespace DxUi
