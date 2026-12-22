#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "DxUi.ControlMotion.h"
#include "DxUi.Internal.h"

#include <algorithm>
#include <cmath>
#include <memory>

namespace DxUi
{
namespace
{
[[nodiscard]] float ClampUnit(float value) noexcept
{
    return std::clamp(value, 0.0f, 1.0f);
}
} // namespace

[[nodiscard]] ResolvedScrollbarVisuals ResolveScrollbarVisuals(const ThemePalette& theme, bool trackHovered, bool thumbHovered, bool thumbDragging) noexcept
{
    const ScrollbarAnimationTargets targets = ResolveScrollbarAnimationTargets(trackHovered, thumbHovered, thumbDragging);
    return ResolveScrollbarVisuals(theme, targets, targets.track, targets.thumb);
}

[[nodiscard]] ResolvedScrollbarVisuals ResolveScrollbarVisuals(const ThemePalette& theme,
                                                               ScrollbarAnimationTargets targets,
                                                               float trackHotStrength,
                                                               float thumbHotStrength) noexcept
{
    ResolvedScrollbarVisuals visuals{};
    visuals.track = theme.scrollbarTrack;
    visuals.thumb = theme.scrollbarThumb;

    const bool hotColorsFade          = Detail::ThemeMotionPolicy(theme).Allows(MotionClass::Fade);
    const float resolvedTrackStrength = ClampUnit(hotColorsFade ? trackHotStrength : targets.track);
    const float resolvedThumbStrength = ClampUnit(hotColorsFade ? thumbHotStrength : targets.thumb);

    if (resolvedTrackStrength > 0.0f)
    {
        const float trackBlend = (theme.highContrast ? 0.70f : 0.42f) * resolvedTrackStrength;
        visuals.track          = BlendColor(theme.scrollbarTrack, theme.hoverFill, trackBlend);
    }

    if (resolvedThumbStrength > 0.0f)
    {
        visuals.thumb = BlendColor(theme.scrollbarThumb, theme.scrollbarThumbHot, resolvedThumbStrength);
    }

    return visuals;
}

[[nodiscard]] ScrollbarAnimationTargets ResolveScrollbarAnimationTargets(bool trackHovered, bool thumbHovered, bool thumbDragging) noexcept
{
    ScrollbarAnimationTargets targets{};
    targets.track = (trackHovered || thumbHovered || thumbDragging) ? 1.0f : 0.0f;
    targets.thumb = (thumbDragging || thumbHovered) ? 1.0f : (trackHovered ? 0.45f : 0.0f);
    return targets;
}

namespace
{
// One field toward `to`: a field at rest shows `from` (the targets the last change left) and starts there.
bool MoveScrollbarHotField(Control& owner, Detail::AnimatedFloat& field, float from, float to, bool land) noexcept
{
    if (field.IsAtRest())
        field.Snap(from);
    return Detail::MoveAnimated(owner, field, to, Detail::MotionToken::SpringMicro, land, Control::Affects::None);
}
} // namespace

bool MoveScrollbarHot(Control& owner,
                      Detail::AnimatedFloat& track,
                      Detail::AnimatedFloat& thumb,
                      ScrollbarAnimationTargets from,
                      ScrollbarAnimationTargets to,
                      bool land) noexcept
{
    // A start asks the host for its wake, which can run the application's code (W5.4 review A, M-A1): the owner's lifetime is
    // taken before, and the second field is not touched once the owner is gone. The owner's block is freed in its Tick only.
    const std::weak_ptr<int> lifetime = AssignAccess::Lifetime(owner);
    static_cast<void>(MoveScrollbarHotField(owner, track, from.track, to.track, land));
    if (lifetime.expired())
        return false;
    static_cast<void>(MoveScrollbarHotField(owner, thumb, from.thumb, to.thumb, land));
    return ! lifetime.expired();
}

void NoteScrollbarHotLandings(const Control& owner, ScrollbarAnimationTargets from, ScrollbarAnimationTargets to) noexcept
{
    if (from.track != to.track)
        Detail::NoteMotionLanding(owner, Detail::MotionToken::SpringMicro);
    if (from.thumb != to.thumb)
        Detail::NoteMotionLanding(owner, Detail::MotionToken::SpringMicro);
}

float ShownScrollbarHot(const ControlHost* host, const Detail::AnimatedFloat* field, float target) noexcept
{
    if (! field || field->IsAtRest())
        return target;
    return Detail::ShownValue(host, *field);
}

[[nodiscard]] float ComputeScrollbarPageStepDip(const D2D1_RECT_F& trackRect,
                                                ScrollbarOrientation orientation,
                                                float viewportDip,
                                                float totalContentDip) noexcept
{
    const bool vertical      = orientation == ScrollbarOrientation::Vertical;
    const float trackLength  = vertical ? (trackRect.bottom - trackRect.top) : (trackRect.right - trackRect.left);
    const float viewport     = (std::isfinite(viewportDip) && viewportDip > 0.0f) ? viewportDip : 0.0f;
    const float totalContent = (std::isfinite(totalContentDip) && totalContentDip > 0.0f) ? totalContentDip : 0.0f;
    const float scrollExtent = totalContent - viewport;
    if (! std::isfinite(trackLength) || trackLength <= 0.0f || viewport <= 0.0f || scrollExtent <= 0.0f)
    {
        return 0.0f;
    }

    return std::min(viewport, scrollExtent);
}

[[nodiscard]] D2D1_RECT_F ComputeScrollbarThumbSlotRect(const D2D1_RECT_F& trackRect,
                                                        ScrollbarOrientation orientation,
                                                        float viewportDip,
                                                        float totalContentDip,
                                                        float scrollOffsetDip,
                                                        float scrollExtentDip) noexcept
{
    const float viewport     = (std::isfinite(viewportDip) && viewportDip > 0.0f) ? viewportDip : 0.0f;
    const float totalContent = (std::isfinite(totalContentDip) && totalContentDip > 0.0f) ? totalContentDip : 0.0f;
    const float scrollExtent = (std::isfinite(scrollExtentDip) && scrollExtentDip > 0.0f) ? scrollExtentDip : 0.0f;
    if (viewport <= 0.0f || totalContent <= viewport || scrollExtent <= 0.0f)
    {
        return D2D1::RectF();
    }

    const float trackWidth  = std::max(0.0f, trackRect.right - trackRect.left);
    const float trackHeight = std::max(0.0f, trackRect.bottom - trackRect.top);
    if (trackWidth <= 4.0f || trackHeight <= 4.0f)
    {
        return D2D1::RectF();
    }

    const bool vertical     = (orientation == ScrollbarOrientation::Vertical);
    const float trackLength = vertical ? trackHeight : trackWidth;

    const float minThumb = std::min(kScrollbarMinThumbDip, trackLength);
    const float rawThumb = (viewport / totalContent) * trackLength;
    if (! std::isfinite(rawThumb))
    {
        return D2D1::RectF();
    }

    const float thumbLength = std::min(trackLength, std::max(minThumb, rawThumb));
    if (thumbLength <= 4.0f)
    {
        return D2D1::RectF();
    }

    const float available     = std::max(0.0f, trackLength - thumbLength);
    const float scrollClamped = std::isfinite(scrollOffsetDip) ? std::clamp(scrollOffsetDip, 0.0f, scrollExtent) : 0.0f;
    const float fraction      = (scrollExtent > 0.0f) ? (scrollClamped / scrollExtent) : 0.0f;
    const float thumbStart    = (vertical ? trackRect.top : trackRect.left) + (fraction * available);
    if (! std::isfinite(thumbStart))
    {
        return D2D1::RectF();
    }

    if (vertical)
    {
        return D2D1::RectF(trackRect.left, thumbStart, trackRect.right, thumbStart + thumbLength);
    }
    return D2D1::RectF(thumbStart, trackRect.top, thumbStart + thumbLength, trackRect.bottom);
}

[[nodiscard]] D2D1_RECT_F ComputeScrollbarThumbRect(const D2D1_RECT_F& trackRect,
                                                    ScrollbarOrientation orientation,
                                                    float viewportDip,
                                                    float totalContentDip,
                                                    float scrollOffsetDip,
                                                    float scrollExtentDip) noexcept
{
    const D2D1_RECT_F slotRect = ComputeScrollbarThumbSlotRect(trackRect, orientation, viewportDip, totalContentDip, scrollOffsetDip, scrollExtentDip);
    if (slotRect.right <= slotRect.left || slotRect.bottom <= slotRect.top)
    {
        return D2D1::RectF();
    }

    constexpr float inset = kScrollbarThumbInsetDip;
    if (orientation == ScrollbarOrientation::Vertical)
    {
        return D2D1::RectF(slotRect.left + inset, slotRect.top + inset, slotRect.right - inset, slotRect.bottom - inset);
    }
    return D2D1::RectF(slotRect.left + inset, slotRect.top + inset, slotRect.right - inset, slotRect.bottom - inset);
}

[[nodiscard]] D2D1_RECT_F ComputeScrollbarThumbHitRect(const D2D1_RECT_F& trackRect,
                                                       ScrollbarOrientation orientation,
                                                       float viewportDip,
                                                       float totalContentDip,
                                                       float scrollOffsetDip,
                                                       float scrollExtentDip) noexcept
{
    return ComputeScrollbarThumbSlotRect(trackRect, orientation, viewportDip, totalContentDip, scrollOffsetDip, scrollExtentDip);
}

void PaintScrollbar(ControlHost& host, const D2D1_RECT_F& trackRect, const D2D1_RECT_F& thumbRect, const ResolvedScrollbarVisuals& visuals) noexcept
{
    auto* dc = host.GetDeviceContext();
    if (! dc)
    {
        return;
    }

    if (auto* brush = host.GetSolidBrush(visuals.track))
    {
        dc->FillRectangle(trackRect, brush);
    }
    const D2D1_ROUNDED_RECT rounded = D2D1::RoundedRect(thumbRect, kScrollbarThumbCornerRadiusDip, kScrollbarThumbCornerRadiusDip);
    if (auto* brush = host.GetSolidBrush(visuals.thumb))
    {
        dc->FillRoundedRectangle(&rounded, brush);
    }
}

void PaintScrollbar(ControlHost& host,
                    const D2D1_RECT_F& trackRect,
                    const D2D1_RECT_F& thumbRect,
                    const ResolvedScrollbarVisuals& visuals,
                    const ResolvedScrollbarVisuals& rest) noexcept
{
    const bool moving = ! Detail::SameColor(visuals.track, rest.track) || ! Detail::SameColor(visuals.thumb, rest.thumb);
    const TransitionBrushScope transition(host, moving, TransitionBrushScope::NotedColors{});
    Detail::NoteMovingColor(visuals.track, rest.track);
    Detail::NoteMovingColor(visuals.thumb, rest.thumb);
    PaintScrollbar(host, trackRect, thumbRect, visuals);
}

} // namespace DxUi
