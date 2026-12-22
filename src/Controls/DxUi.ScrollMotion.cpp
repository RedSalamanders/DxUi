#include "DxUi.ScrollMotion.h"

#include <DxUi/Failure.h>

#include "DxUi.Internal.h"
#include "DxUi.MotionPolicy.h"
#include "DxUi.PointerContacts.h"

#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <typeinfo>

void DxUi::Detail::ScrollFeelDeleter::operator()(ScrollFeel* feel) const noexcept
{
    delete feel;
}

namespace DxUi::Detail
{
namespace
{
[[nodiscard]] uint64_t SecondsToUs(double seconds) noexcept
{
    if (! (seconds > 0.0))
        return 0u;
    const double us = std::ceil(seconds * 1e6);
    return us >= 1.8e19 ? UINT64_MAX : static_cast<uint64_t>(us);
}

[[nodiscard]] uint64_t SaturatingAddUs(uint64_t left, uint64_t right) noexcept
{
    return UINT64_MAX - left < right ? UINT64_MAX : left + right;
}
} // namespace

static_assert(kScrollPanSlopDip == kPointerHoldSlopDip, "a contact is a hold or a pan, never both: one tolerance");

uint64_t PerformanceCountToUs(uint64_t performanceCount) noexcept
{
    static const uint64_t frequency = []() noexcept
    {
        LARGE_INTEGER value{};
        return QueryPerformanceFrequency(&value) != FALSE && value.QuadPart > 0 ? static_cast<uint64_t>(value.QuadPart) : uint64_t{1'000'000u};
    }();
    // Whole seconds and the remainder apart, so the product never overflows.
    return ((performanceCount / frequency) * 1'000'000u) + (((performanceCount % frequency) * 1'000'000u) / frequency);
}

uint64_t PointerClockNowUs() noexcept
{
    LARGE_INTEGER counter{};
    static_cast<void>(QueryPerformanceCounter(&counter));
    const uint64_t us = PerformanceCountToUs(static_cast<uint64_t>(counter.QuadPart));
    return us == 0u ? 1u : us; // 0 means "not given"
}

uint64_t PointerClockNowUs(const ControlHost& host) noexcept
{
    if (! host.IsEmbedded())
        return PointerClockNowUs();
    const uint64_t ms = host.GetAnimationTickMs();
    return ms == 0u ? 1u : (ms >= UINT64_MAX / 1'000u ? UINT64_MAX : ms * 1'000u);
}

ScrollFeel& EnsureScrollFeel(ScrollFeelPtr& feel)
{
    if (! feel)
    {
        feel.reset(new (std::nothrow) ScrollFeel{});
        if (! feel)
            Failure::FailAllocation();
    }
    return *feel;
}

void SyncScrollAxis(ScrollAxisMotion& axis, double& drawn, double offset, double maximum, double viewport) noexcept
{
    axis.SetRange(maximum, viewport);
    if (offset != drawn)
    {
        // Moved by anything but this motion (keys, a thumb, the application, a clamp): the motion stops there.
        axis.Snap(offset);
        drawn = offset;
    }
}

bool PressMayPan(const PointerDetails& details, bool rightButton, bool penPans) noexcept
{
    if (rightButton)
        return false;
    switch (details.device)
    {
        case PointerDevice::Touch: return true;
        case PointerDevice::Pen: return penPans && ! details.barrel && ! details.inverted;
        case PointerDevice::Mouse: break;
    }
    return false;
}

ScrollPanAxis CrossedPanSlop(const ScrollPan& pan, float x, float y, bool canHorizontal, bool canVertical) noexcept
{
    const float dx = canHorizontal ? std::fabs(x - pan.originX) : 0.0f;
    const float dy = canVertical ? std::fabs(y - pan.originY) : 0.0f;
    if (dx <= kScrollPanSlopDip && dy <= kScrollPanSlopDip)
        return ScrollPanAxis::None;
    return dy >= dx ? ScrollPanAxis::Vertical : ScrollPanAxis::Horizontal;
}

bool ControlKeepsDragAlong(const Control& control, ScrollPanAxis axis, double offsetDelta, PointerDevice device, bool outerCanMove) noexcept
{
    // The library's classes and every subclass of them (an application's ScrollPanel or TextField keeps its drag too).
    if (const auto* const slider = dynamic_cast<const Slider*>(&control))
    {
        const bool vertical = slider->GetOrientation() == SliderOrientation::Vertical;
        return vertical == (axis == ScrollPanAxis::Vertical);
    }
    if (const auto* const splitter = dynamic_cast<const Splitter*>(&control))
    {
        // A vertical bar is dragged sideways, a horizontal one up and down.
        const bool dragsVertically = splitter->GetOrientation() == SplitterOrientation::Horizontal;
        return dragsVertically == (axis == ScrollPanAxis::Vertical);
    }
    if (device == PointerDevice::Pen &&
        (dynamic_cast<const TextField*>(&control) || dynamic_cast<const RichTextEditor*>(&control) || dynamic_cast<const ComboBox*>(&control)))
        return true; // a pen drag selects text, as the mouse does
    if (axis != ScrollPanAxis::Vertical)
        return false;
    ScrollFeelAccess::VerticalRoom room;
    if (const auto* const grid = dynamic_cast<const Grid*>(&control))
        room = ScrollFeelAccess::GetVerticalRoom(*grid);
    else if (const auto* const tree = dynamic_cast<const Tree*>(&control))
        room = ScrollFeelAccess::GetVerticalRoom(*tree);
    else if (const auto* const panel = dynamic_cast<const ScrollPanel*>(&control))
        room = ScrollFeelAccess::GetVerticalRoom(*panel);
    else if (const auto* const editor = dynamic_cast<const RichTextEditor*>(&control))
        room = ScrollFeelAccess::GetVerticalRoom(*editor);
    if (! (room.maximum > 0.0))
        return false;
    // A nested scroller keeps the drag it can follow. At its bound it chains, as the wheel does: the drag goes to the enclosing
    // scroller when that one can move, and stays (to rubber-band) when nothing outside can.
    return CanScrollToward(room, offsetDelta) || ! outerCanMove;
}

bool CanScrollToward(const ScrollFeelAccess::VerticalRoom& room, double offsetDelta) noexcept
{
    if (! (room.maximum > 0.0))
        return false;
    return offsetDelta > 0.0 ? room.offset < room.maximum : (offsetDelta < 0.0 ? room.offset > 0.0 : true);
}

bool IsFractionalWheelDelta(float wheelDelta) noexcept
{
    return std::isfinite(wheelDelta) && std::fmod(std::fabs(wheelDelta), static_cast<float>(WHEEL_DELTA)) != 0.0f;
}

double WheelScrollDip(float wheelDelta, size_t lineCount, double lineDip) noexcept
{
    if (! std::isfinite(wheelDelta) || ! std::isfinite(lineDip))
        return 0.0;
    return -(static_cast<double>(wheelDelta) / static_cast<double>(WHEEL_DELTA)) * static_cast<double>(lineCount) * lineDip;
}

int TakeWheelNotches(float& remainder, float wheelDelta) noexcept
{
    if (! std::isfinite(wheelDelta) || wheelDelta == 0.0f)
        return 0;
    if (! std::isfinite(remainder))
        remainder = 0.0f;
    // A turn the other way starts over: the part of a notch turned before it is not owed to the new direction.
    if ((wheelDelta > 0.0f) != (remainder > 0.0f) && remainder != 0.0f)
        remainder = 0.0f;
    remainder += wheelDelta;
    const float notches = std::trunc(remainder / static_cast<float>(WHEEL_DELTA));
    remainder -= notches * static_cast<float>(WHEEL_DELTA);
    return static_cast<int>((std::clamp)(notches, -1'000'000.0f, 1'000'000.0f));
}

int64_t TakeWheelLines(float& remainder, float wheelDelta, size_t lineCount) noexcept
{
    if (! std::isfinite(wheelDelta) || wheelDelta == 0.0f || lineCount == 0u)
        return 0;
    if (! std::isfinite(remainder))
        remainder = 0.0f;
    // A turn the other way starts over: the part of a line turned before it is not owed to the new direction.
    if ((wheelDelta > 0.0f) != (remainder > 0.0f) && remainder != 0.0f)
        remainder = 0.0f;
    const double lines   = (std::min)(static_cast<double>(lineCount), 1'000'000.0);
    const double perLine = static_cast<double>(WHEEL_DELTA) / lines; // the wheel units of one line
    const double total   = static_cast<double>(remainder) + static_cast<double>(wheelDelta);
    const double whole   = std::trunc(total / perLine);
    remainder            = static_cast<float>(total - (whole * perLine));
    return static_cast<int64_t>((std::clamp)(-whole, -1'000'000.0, 1'000'000.0));
}
int WheelNotches::Take(float wheelDelta) noexcept
{
    return TakeWheelNotches(_remainder, wheelDelta);
}

double ScrollAxisMotion::Clamp(double value) const noexcept
{
    return (std::clamp)(value, 0.0, _maximum);
}

double ScrollAxisMotion::ToRaw(double value) const noexcept
{
    if (value < 0.0)
        return RubberBandInverse(value, _viewport, kScrollRubberBandCoefficient);
    if (value > _maximum)
        return _maximum + RubberBandInverse(value - _maximum, _viewport, kScrollRubberBandCoefficient);
    return value;
}

double ScrollAxisMotion::FromRaw(double raw, bool rubberBand) const noexcept
{
    if (! rubberBand || _viewport <= 0.0)
        return Clamp(raw);
    if (raw < 0.0)
        return RubberBand(raw, _viewport, kScrollRubberBandCoefficient);
    if (raw > _maximum)
        return _maximum + RubberBand(raw - _maximum, _viewport, kScrollRubberBandCoefficient);
    return raw;
}

void ScrollAxisMotion::Land(double value) noexcept
{
    _phase       = Phase::Rest;
    _value       = std::isfinite(value) ? value : 0.0;
    _anchor      = _value;
    _bounceAtEnd = false;
    _spring.Snap(0.0f);
}

void ScrollAxisMotion::SetRange(double maximum, double viewport) noexcept
{
    _maximum  = std::isfinite(maximum) ? (std::max)(0.0, maximum) : 0.0;
    _viewport = std::isfinite(viewport) ? (std::max)(0.0, viewport) : 0.0;
    switch (_phase)
    {
        case Phase::Rest: _value = Clamp(_value); break;
        case Phase::Pan: break; // the next PanBy shows the raw position in the new range
        case Phase::Wheel:
        case Phase::Fling:
        case Phase::Bounce:
            // A motion toward a place that no longer exists lands at the nearest one that does.
            if (const double target = Target(); target != Clamp(target))
                Land(Clamp(target));
            break;
    }
}

double ScrollAxisMotion::SpringValue(uint64_t nowUs) const noexcept
{
    if (nowUs >= _endUs)
        return _anchor + static_cast<double>(_spring.Target());
    return _anchor + static_cast<double>(_spring.SampleUnlanded(nowUs).value);
}

double ScrollAxisMotion::Value(uint64_t nowUs) const noexcept
{
    switch (_phase)
    {
        case Phase::Rest:
        case Phase::Pan: return _value;
        case Phase::Wheel:
            // Inside the range, or between an overscroll the spring started from and the far bound (W5.7 re-review L-c); at
            // its settle instant exactly its target.
            if (nowUs >= _endUs)
                return Target();
            return (std::clamp)(SpringValue(nowUs), (std::min)(0.0, _wheelStart), (std::max)(_maximum, _wheelStart));
        case Phase::Bounce: return SpringValue(nowUs);
        case Phase::Fling:
            if (nowUs >= _endUs)
                return _flingEndValue;
            if (nowUs <= _startUs)
                return _anchor;
            return Clamp(EvaluateDecay(_anchor, _flingVelocity, kScrollFlingTimeConstantSeconds, static_cast<double>(nowUs - _startUs) * 1e-6).value);
    }
    return _value;
}

double ScrollAxisMotion::Velocity(uint64_t nowUs) const noexcept
{
    switch (_phase)
    {
        case Phase::Rest:
        case Phase::Pan: return 0.0;
        case Phase::Wheel:
        case Phase::Bounce: return nowUs >= _endUs ? 0.0 : static_cast<double>(_spring.SampleUnlanded(nowUs).velocity);
        case Phase::Fling:
            if (nowUs >= _endUs)
                return 0.0;
            if (nowUs <= _startUs)
                return _flingVelocity;
            return EvaluateDecay(_anchor, _flingVelocity, kScrollFlingTimeConstantSeconds, static_cast<double>(nowUs - _startUs) * 1e-6).velocity;
    }
    return 0.0;
}

double ScrollAxisMotion::Target() const noexcept
{
    switch (_phase)
    {
        case Phase::Rest:
        case Phase::Pan: return _value;
        case Phase::Wheel: return Clamp(_wheelTarget);
        case Phase::Bounce: return _anchor + static_cast<double>(_spring.Target());
        case Phase::Fling: return _flingEndValue;
    }
    return _value;
}

void ScrollAxisMotion::Snap(double value) noexcept
{
    if (! std::isfinite(value))
        return;
    const double clamped = Clamp(value);
    if (_phase == Phase::Pan)
    {
        _value  = clamped;
        _panRaw = clamped;
        return;
    }
    Land(clamped);
}

void ScrollAxisMotion::Stop(uint64_t nowUs) noexcept
{
    Land(Clamp(Value(nowUs)));
}

void ScrollAxisMotion::StartSpring(double anchor, double from, double velocity, double target, uint64_t nowUs, const MotionPolicy& policy, Phase phase) noexcept
{
    if (! policy.Allows(MotionClass::Spatial) || ! std::isfinite(from) || ! std::isfinite(velocity) || ! std::isfinite(target) ||
        (from == target && velocity == 0.0))
    {
        Land(target);
        return;
    }
    // The spring moves the displacement from the anchor; a far offset never reaches its float.
    _anchor = anchor;
    _spring.Launch(
        static_cast<float>(from - anchor), static_cast<float>(velocity), static_cast<float>(target - anchor), nowUs, policy, MotionToken::SpringSpatial);
    if (_spring.IsAtRest())
    {
        Land(target);
        return;
    }
    _phase       = phase;
    _startUs     = nowUs;
    _endUs       = _spring.SettleUs();
    _bounceAtEnd = false;
}

bool ScrollAxisMotion::Wheel(double distanceDip, bool immediate, uint64_t nowUs, const MotionPolicy& policy) noexcept
{
    if (! std::isfinite(distanceDip) || distanceDip == 0.0)
        return false;
    if (immediate && _phase == Phase::Wheel && nowUs < _endUs)
    {
        // A fraction during a notch's spring moves the whole motion at once by exactly its distance: what is drawn and where
        // it lands shift together (its target clamped to the range), so fractions and notches still sum exactly.
        const double target = Target();
        const double next   = Clamp(target + distanceDip);
        if (next == target)
            return false;
        _anchor += next - target;
        _wheelTarget = next;
        return true;
    }
    if (immediate || _phase == Phase::Pan)
    {
        // Pixel-exact and at once: a fraction of a notch, or a wheel turned while a contact pans.
        const double from = Clamp(Value(nowUs));
        const double next = Clamp(from + distanceDip);
        if (next == from)
            return false;
        if (_phase == Phase::Pan)
        {
            _value  = next;
            _panRaw = next;
        }
        else
            Land(next);
        return true;
    }
    // Notches accumulate on the target a spring already goes to; anything else starts from where the content is.
    const double base = _phase == Phase::Wheel && nowUs < _endUs ? Target() : Clamp(Value(nowUs));
    const double next = Clamp(base + distanceDip);
    if (next == base)
        return false; // at the edge: the wheel stops there and an enclosing scroller may take it
    if (! policy.Allows(MotionClass::Spatial))
    {
        Land(next);
        return true;
    }
    if (_phase == Phase::Wheel && nowUs < _endUs && nowUs >= _startUs)
    {
        // A notch in flight: the spring keeps its value and velocity and goes to the new target. It is re-anchored at the
        // current value (W5.7 re-review L-e), so its float carries only the distance still to go and the target is kept in
        // double: a wheel held for a long time adds no rounding, and the target stays the exact sum of the notches.
        const MotionSample state = _spring.SampleUnlanded(nowUs);
        _anchor += static_cast<double>(state.value);
        _wheelTarget = next;
        _spring.Launch(0.0f, state.velocity, static_cast<float>(next - _anchor), nowUs, policy, MotionToken::SpringSpatial);
        if (_spring.IsAtRest())
            Land(next);
        else
            _endUs = _spring.SettleUs();
        return true;
    }
    // From rest, a fling or a bounce: that motion's value and velocity continue into the spring, from where the content is
    // drawn (a bounce's overscroll included: no jump to the edge).
    const double value = Value(nowUs);
    _wheelStart        = value;
    _wheelTarget       = next;
    StartSpring(next, value, Velocity(nowUs), next, nowUs, policy, Phase::Wheel);
    return true;
}

void ScrollAxisMotion::BeginPan(uint64_t nowUs) noexcept
{
    const double value = Value(nowUs);
    Land(value);
    _phase       = Phase::Pan;
    _panRaw      = ToRaw(value);
    _sampleCount = 0u;
    _sampleNext  = 0u;
}

void ScrollAxisMotion::PanBy(double offsetDelta, uint64_t sampleUs, bool rubberBand) noexcept
{
    if (_phase != Phase::Pan || ! std::isfinite(offsetDelta))
        return;
    _panRaw += offsetDelta;
    if (! rubberBand)
        _panRaw = Clamp(_panRaw); // no overscroll: a reversal at the edge moves the content at once
    _value = FromRaw(_panRaw, rubberBand);
    // A sample earlier than the last one belongs to another clock: the fit starts over.
    if (_sampleCount != 0u)
    {
        const size_t last = (_sampleNext + kScrollVelocitySamples - 1u) % kScrollVelocitySamples;
        if (sampleUs < _sampleUs[last])
        {
            _sampleCount = 0u;
            _sampleNext  = 0u;
        }
        else if (sampleUs == _sampleUs[last])
        {
            _sampleRaw[last] = _panRaw; // the same instant: the latest position
            return;
        }
    }
    _sampleUs[_sampleNext]  = sampleUs;
    _sampleRaw[_sampleNext] = _panRaw;
    _sampleNext             = static_cast<uint8_t>((_sampleNext + 1u) % kScrollVelocitySamples);
    _sampleCount            = static_cast<uint8_t>((std::min)(static_cast<size_t>(_sampleCount) + 1u, kScrollVelocitySamples));
}

void ScrollAxisMotion::EndPan(uint64_t releaseUs, uint64_t nowUs, const MotionPolicy& policy, bool fling, bool rubberBand) noexcept
{
    if (_phase != Phase::Pan)
        return;
    // The release instant is a sample at the last position: a contact that stood still before it lifts with no velocity.
    PanBy(0.0, releaseUs, rubberBand);
    std::array<uint64_t, kScrollVelocitySamples> times{};
    std::array<double, kScrollVelocitySamples> raws{};
    size_t count          = 0u;
    const uint64_t newest = _sampleCount == 0u ? releaseUs : _sampleUs[(_sampleNext + kScrollVelocitySamples - 1u) % kScrollVelocitySamples];
    const uint64_t oldest = newest > kScrollVelocityWindowUs ? newest - kScrollVelocityWindowUs : 0u;
    for (size_t i = 0; i < _sampleCount; ++i)
    {
        const size_t index = (_sampleNext + kScrollVelocitySamples - _sampleCount + i) % kScrollVelocitySamples;
        if (_sampleUs[index] < oldest)
            continue;
        times[count] = _sampleUs[index];
        raws[count]  = _sampleRaw[index];
        ++count;
    }
    _releaseVelocity = LeastSquaresVelocity(times.data(), raws.data(), count);
    // A contact held still before it lifts flings nothing: the fit above still sees the motion that ended the hold ago.
    // The hold starts at the oldest sample of the run that ends at the release position.
    if (_sampleCount != 0u)
    {
        const size_t newestIndex = (_sampleNext + kScrollVelocitySamples - 1u) % kScrollVelocitySamples;
        uint64_t stillSinceUs    = _sampleUs[newestIndex];
        for (size_t back = 1u; back < _sampleCount; ++back)
        {
            const size_t index = (_sampleNext + kScrollVelocitySamples - 1u - back) % kScrollVelocitySamples;
            if (_sampleRaw[index] != _sampleRaw[newestIndex])
                break;
            stillSinceUs = _sampleUs[index];
        }
        if (_sampleUs[newestIndex] >= stillSinceUs + kScrollFlingHoldUs)
            _releaseVelocity = 0.0;
    }
    const double value = _value;
    if (value < 0.0 || value > _maximum)
    {
        // Overscrolled: back to the edge (at once under reduced motion, where no overscroll is shown in the first place).
        const double edge = Clamp(value);
        StartSpring(edge, value, 0.0, edge, nowUs, policy, Phase::Bounce);
        return;
    }
    const double velocity = (std::clamp)(_releaseVelocity, -kScrollFlingMaximumVelocity, kScrollFlingMaximumVelocity);
    if (! fling || ! policy.Allows(MotionClass::Spatial) || std::fabs(velocity) < kScrollFlingMinimumVelocity)
    {
        Land(value);
        return;
    }
    const double stopSeconds = DecayStopSeconds(velocity, kScrollFlingTimeConstantSeconds, kScrollFlingStopVelocity);
    const double end         = EvaluateDecay(value, velocity, kScrollFlingTimeConstantSeconds, stopSeconds).value;
    const double edge        = velocity > 0.0 ? _maximum : 0.0;
    _anchor                  = value;
    _flingDrawn              = value;
    _flingVelocity           = velocity;
    _startUs                 = nowUs;
    _bounceAtEnd             = false;
    _edgeVelocity            = 0.0;
    if (velocity > 0.0 ? end >= edge : end <= edge)
    {
        // It reaches the edge before it stops: it ends there, bouncing with the speed it has there when the rubber band shows.
        const double reach = DecayReachSeconds(value, velocity, kScrollFlingTimeConstantSeconds, edge);
        const double at    = std::isfinite(reach) ? reach : stopSeconds;
        _endUs             = SaturatingAddUs(nowUs, SecondsToUs(at));
        _flingEndValue     = edge;
        _edgeVelocity      = EvaluateDecay(value, velocity, kScrollFlingTimeConstantSeconds, at).velocity;
        _bounceAtEnd       = rubberBand && _maximum > 0.0;
    }
    else
    {
        _endUs         = SaturatingAddUs(nowUs, SecondsToUs(stopSeconds));
        _flingEndValue = end;
    }
    _phase = Phase::Fling;
    if (_endUs <= nowUs && ! _bounceAtEnd)
        Land(_flingEndValue);
}

bool ScrollAxisMotion::Advance(uint64_t nowUs, const MotionPolicy& policy) noexcept
{
    if (! IsMoving())
        return false;
    if (nowUs < _startUs || ! policy.Allows(MotionClass::Spatial))
    {
        // A clock that went back (the control moved to another host), or reduced motion turned on: it lands now. The wheel
        // lands on its target, a fling stops where it was last drawn (on a clock that went back its value there would be its
        // start), a bounce on its edge.
        if (_phase == Phase::Fling)
            Land(Clamp(nowUs < _startUs ? _flingDrawn : Value(nowUs)));
        else
            Land(Clamp(Target()));
        return false;
    }
    if (nowUs < _endUs)
    {
        if (_phase == Phase::Fling)
            _flingDrawn = Value(nowUs);
        return true;
    }
    if (_phase == Phase::Fling && _bounceAtEnd && _edgeVelocity != 0.0)
    {
        // The bounce starts at the instant the fling reached the edge, so it is the same at every frame rate.
        const double edge = _flingEndValue;
        StartSpring(edge, edge, _edgeVelocity, edge, _endUs, policy, Phase::Bounce);
        if (_phase == Phase::Bounce && nowUs < _endUs)
            return true;
    }
    Land(Clamp(Target()));
    return false;
}
namespace
{
ScrollFeelAccess::VerticalRoom MakeVerticalRoom(double offset, double maximum) noexcept
{
    if (! std::isfinite(maximum) || ! (maximum > 0.0))
        return {};
    return {std::isfinite(offset) ? std::clamp(offset, 0.0, maximum) : 0.0, maximum};
}
} // namespace

ScrollFeelAccess::VerticalRoom ScrollFeelAccess::GetVerticalRoom(const Grid& grid) noexcept
{
    const Failure::Scope failureScope;
    try
    {
        return MakeVerticalRoom(grid._verticalScrollDip, grid.GetVerticalScrollableExtent());
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}

ScrollFeelAccess::VerticalRoom ScrollFeelAccess::GetVerticalRoom(const Tree& tree) noexcept
{
    return MakeVerticalRoom(tree._verticalScrollDip, tree.GetVerticalScrollableExtent());
}

ScrollFeelAccess::VerticalRoom ScrollFeelAccess::GetVerticalRoom(const ScrollPanel& panel) noexcept
{
    if (! panel._internalScrollbarEnabled)
        return {};
    return MakeVerticalRoom(panel._scrollOffsetDip, panel.GetScrollableExtent());
}

bool ScrollFeelAccess::Glides(const ScrollPanel& panel) noexcept
{
    return ScrollGlides(panel._scrollFeel.get());
}

float ScrollFeelAccess::DrawnScrollOffset(const ScrollPanel& panel) noexcept
{
    return DrawnScrollOffsetAt(panel, panel._scrollOffsetDip);
}

float ScrollFeelAccess::DrawnScrollOffsetAt(const ScrollPanel& panel, float offsetDip) noexcept
{
    // W5.13: the content moves by whole device pixels, so it is drawn under a pure translation of whole pixels (at 125, 150 and
    // 175% through the paint at device scale, RenderEffectsAccess::PushSample) and every pixel of it moves rigidly. The host's
    // scale, not the world's: hit testing and anchors have no world, and every reader must find the same offset.
    const ControlHost* const host = panel.GetHost();
    if (! host || ! std::isfinite(offsetDip))
        return offsetDip;
    const float scale = host->GetPaintScale();
    if (! (scale > 0.0f) || ! std::isfinite(scale))
        return offsetDip;
    return std::round(offsetDip * scale) / scale;
}
namespace
{
// A pan pending or started, or content drawn past its range (a pan's or a bounce's overscroll).
[[nodiscard]] bool HasGestureToEnd(const ScrollFeel* feel) noexcept
{
    if (! feel)
        return false;
    const ScrollAxisMotion::Phase phase = feel->vertical.GetPhase();
    return feel->pan.IsActive() || phase == ScrollAxisMotion::Phase::Pan || phase == ScrollAxisMotion::Phase::Bounce || feel->verticalDrawn < 0.0 ||
           feel->verticalDrawn > feel->vertical.Maximum();
}

// Ends a list's motion without asking its model (W5.7 review of round four, L3: the control may be leaving its host, or the
// host detaching, while the application tears its model down): inside the range the axis already holds; an offset moved by
// anything but the motion is kept, clamped to that range. The next ordinary sync corrects the range.
void EndListAxis(ScrollFeel& feel, double offset, uint64_t nowUs) noexcept
{
    if (feel.pan.IsActive())
        feel.pan.Reset();
    if (offset != feel.verticalDrawn)
    {
        feel.vertical.Snap(offset);
        feel.verticalDrawn = offset;
    }
    feel.vertical.Stop(nowUs);
}
} // namespace

void ScrollFeelAccess::EndGesture(Control& control, ControlHost& host, EndScope scope) noexcept
{
    // The walk on a hide or a disable calls this for every control of the subtree (W5.7 review of round four, L7): a control
    // that is no scroller costs one read of its kind, nothing else.
    const AccessibilityControlKind kind = ControlModelQueryAccess::AccessibilityKind(control);
    if (kind != AccessibilityControlKind::ScrollPanel && kind != AccessibilityControlKind::Grid && kind != AccessibilityControlKind::Tree)
        return;
    const auto toEnd = [scope](const ScrollFeel* feel) noexcept
    { return HasGestureToEnd(feel) || (scope == EndScope::EveryMotion && feel && feel->vertical.IsMoving()); };
    const uint64_t nowUs = host.GetAnimationTickMs() * 1'000u;
    if (kind == AccessibilityControlKind::ScrollPanel)
    {
        auto& panel = static_cast<ScrollPanel&>(control);
        if (! toEnd(panel._scrollFeel.get()))
            return;
        ScrollFeel& feel = *panel._scrollFeel;
        if (feel.pan.IsActive())
            feel.pan.Reset();
        const D2D1_RECT_F bounds = panel.GetBounds();
        SyncScrollAxis(feel.vertical,
                       feel.verticalDrawn,
                       static_cast<double>(panel._scrollOffsetDip),
                       static_cast<double>(panel.GetScrollableExtent()),
                       static_cast<double>((std::max)(0.0f, bounds.bottom - bounds.top)));
        feel.vertical.Stop(nowUs);
        panel.ApplyScrollMotion(host, nowUs);
    }
    else if (kind == AccessibilityControlKind::Grid)
    {
        auto& grid = static_cast<Grid&>(control);
        if (! toEnd(grid._scrollFeel.get()))
            return;
        EndListAxis(*grid._scrollFeel, grid._verticalScrollDip, nowUs);
        grid.ApplyScrollMotion(host, nowUs);
    }
    else if (kind == AccessibilityControlKind::Tree)
    {
        auto& tree = static_cast<Tree&>(control);
        if (! toEnd(tree._scrollFeel.get()))
            return;
        EndListAxis(*tree._scrollFeel, tree._verticalScrollDip, nowUs);
        tree.ApplyScrollMotion(host, nowUs);
    }
}

bool ScrollFeelAccess::AdvanceScrollPanel(ScrollPanel& panel, ControlHost& host, uint64_t nowTickMs) noexcept
{
    if (! panel._scrollFeel || ! panel._scrollFeel->vertical.IsMoving())
        return false;
    const std::weak_ptr<int> lifetime = GetControlLifetimeToken(panel);
    const D2D1_RECT_F bounds          = panel.GetBounds();
    SyncScrollAxis(panel._scrollFeel->vertical,
                   panel._scrollFeel->verticalDrawn,
                   static_cast<double>(panel._scrollOffsetDip),
                   static_cast<double>(panel.GetScrollableExtent()),
                   static_cast<double>((std::max)(0.0f, bounds.bottom - bounds.top)));
    static_cast<void>(panel._scrollFeel->vertical.Advance(nowTickMs * 1'000u, Detail::ThemeMotionPolicy(host.GetTheme())));
    panel.ApplyScrollMotion(host, nowTickMs * 1'000u);
    return ! lifetime.expired() && panel._scrollFeel && panel._scrollFeel->vertical.IsMoving();
}

void ScrollFeelAccess::EndGesturesIn(Control& subtree, ControlHost& host, EndScope scope) noexcept
{
    const std::weak_ptr<int> lifetime = GetControlLifetimeToken(subtree);
    EndGesture(subtree, host, scope);
    for (size_t index = 0u; ! lifetime.expired() && index < subtree.GetLogicalChildCount(); ++index)
    {
        if (Control* const child = subtree.GetLogicalChild(index))
            EndGesturesIn(*child, host, scope);
    }
}

ScrollFeelAccess::VerticalRoom ScrollFeelAccess::GetVerticalRoom(const RichTextEditor& editor) noexcept
{
    const auto info = editor.GetScrollInfo();
    if (! info)
        return {};
    return MakeVerticalRoom(info->offsetDip, static_cast<double>(info->contentHeightDip) - info->viewportHeightDip);
}

void PaintScrollEdgeFades(ControlHost& host, const D2D1_RECT_F& viewport, const D2D1_COLOR_F& background, float fadeDip, double offset, double maximum) noexcept
{
    const float height = viewport.bottom - viewport.top;
    if (! (fadeDip > 0.0f) || ! (maximum > 0.0) || ! (height > 0.0f) || ! (viewport.right > viewport.left) || ! std::isfinite(offset))
        return;
    auto* const dc = host.GetDeviceContext();
    if (! dc)
        return;
    const float depth = (std::min)(fadeDip, height * 0.5f);
    // How far the content runs past each edge, as a fraction of the fade (the fade's own height scales with it).
    const float topShare    = static_cast<float>(std::clamp(offset / static_cast<double>(fadeDip), 0.0, 1.0));
    const float bottomShare = static_cast<float>(std::clamp((maximum - offset) / static_cast<double>(fadeDip), 0.0, 1.0));
    const auto paintEdge    = [&](float share, bool top) noexcept
    {
        const float extent = depth * share;
        if (! (extent > 0.0f))
            return;
        const float band = extent / static_cast<float>(kScrollEdgeFadeBands);
        for (size_t index = 0u; index < kScrollEdgeFadeBands; ++index)
        {
            // Band 0 touches the edge: alpha 0.85 there, falling linearly to the last band's 0.85 / bands.
            D2D1_COLOR_F color     = background;
            color.a                = background.a * 0.85f * (1.0f - (static_cast<float>(index) / static_cast<float>(kScrollEdgeFadeBands)));
            const float inner      = static_cast<float>(index) * band;
            const float outer      = inner + band;
            const D2D1_RECT_F rect = top ? D2D1::RectF(viewport.left, viewport.top + inner, viewport.right, viewport.top + outer)
                                         : D2D1::RectF(viewport.left, viewport.bottom - outer, viewport.right, viewport.bottom - inner);
            if (auto* const brush = host.GetSolidBrush(color))
                dc->FillRectangle(rect, brush);
        }
    };
    paintEdge(topShare, true);
    paintEdge(bottomShare, false);
}
} // namespace DxUi::Detail
