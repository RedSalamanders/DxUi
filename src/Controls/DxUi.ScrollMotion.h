#pragma once
// Scrolling feel (performance and motion plan W5.7; Specs/UI/UI_InputAndAccessibility.md, "Scrolling feel"). Private: nothing
// here is public API. One ScrollAxisMotion is one scroll offset along one axis, in DIP and in double, so content beyond 2^24
// DIP keeps every pixel. It owns the wheel's notches and spring target, the pan (the content follows the contact 1:1), the
// fling, the rubber band and the settle; the scroller keeps its own content arithmetic (extent, rows, painting) and reads
// Value(nowUs) after each Advance. Time is microseconds on the host's animation clock (AnimationClockUs); pan samples carry
// the pointer's own sample time (PointerDetails::timeUs), which only the release velocity reads.
//
// Phases and transitions:
// - Rest: the value stands still. Snap moves it at once (keys, a scroll bar thumb, the application) from any phase.
// - Wheel: a notch retargets a SpringSpatial motion toward the accumulated target (target + notch distance, clamped to
//   [0, maximum]); a notch in flight re-anchors the spring at its current value and launches it again from there with the
//   velocity it had, toward the new target kept in double (value and velocity stay continuous), a notch during a
//   fling or a bounce continues from that motion's value and velocity. The value is clamped to [0, maximum]: the wheel never
//   overscrolls; a notch during a bounce starts from the overscroll drawn and is drawn between it and the far bound, so the
//   picture moves on from there (no jump to the edge). A fractional delta (a precision touchpad, a high-resolution wheel) moves the value at once by exactly
//   its distance. At an edge the target does not move and Wheel returns false, so an enclosing scroller may take the wheel.
// - Pan: BeginPan stops any motion where it is (an overscroll included); each PanBy adds the contact's movement to the raw
//   position, and the value is the raw position inside [0, maximum] and the rubber band of the part beyond it. Since the
//   rubber band is invertible the raw position is recovered from any displayed overscroll, so a pan that begins during a
//   bounce continues from it and a reversal moves the content at once (no dead travel).
// - Fling: EndPan fits the release velocity (least squares over the samples of the last kScrollVelocityWindowUs, at most
//   kScrollVelocitySamples, the release instant included; none after a hold of kScrollFlingHoldUs before the release) and
//   decays it exponentially with kScrollFlingTimeConstantSeconds
//   until its speed falls to kScrollFlingStopVelocity. A fling that reaches an edge ends there; with the rubber band it
//   bounces: a SpringSpatial motion from the edge, launched with the speed the fling had there, back to the edge.
// - Bounce: a release while overscrolled springs back to the edge with SpringSpatial.
// Reduced motion: a wheel notch moves at once, a release stops where it is (no fling), a pan never overscrolls, and any
// motion in flight lands at the next Advance. No phase asks for a frame at rest.
#include "Support/Motion.h"

#include <DxUi/DxUi.h>
#include <DxUi/FrameRuntime.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace DxUi::Detail
{
// The distance a touch or pen contact travels along a scrollable axis before the scroller takes the gesture from the child it
// pressed: the long press's tolerance (UI_InputAndAccessibility.md, "Touch and pen contacts"), so a contact is either a hold
// or a pan, never both.
inline constexpr float kScrollPanSlopDip = 8.0f;
// The fling's decay: v(t) = v0 e^(-t / tau). 0.325 s travels v0 * 0.325 s in all and halves the speed every 225 ms.
inline constexpr double kScrollFlingTimeConstantSeconds = 0.325;
// A release slower than this does not fling; a faster one is limited to the maximum (DIP per second).
inline constexpr double kScrollFlingMinimumVelocity = 50.0;
inline constexpr double kScrollFlingMaximumVelocity = 8000.0;
// The fling ends where its speed falls to this (DIP per second): v0 = 1000 ends after tau ln(100) = 1.5 s.
inline constexpr double kScrollFlingStopVelocity = 10.0;
// The rubber band's coefficient c in b(o) = o c D / (|o| c + D) (RubberBand), D the viewport's dimension along the axis.
inline constexpr double kScrollRubberBandCoefficient = 0.55;
// The release velocity's window and sample count.
inline constexpr uint64_t kScrollVelocityWindowUs = 100'000u;
inline constexpr size_t kScrollVelocitySamples    = 8u;
// A contact that stood still this long before it lifts was held: the release flings nothing, whatever moved before it.
inline constexpr uint64_t kScrollFlingHoldUs = 45'000u;

// Whether a wheel delta is a fraction of a notch: a precision touchpad or a high-resolution wheel, which scrolls pixel-exact
// and at once. A whole multiple of WHEEL_DELTA is a notch (or several), which the spring animates.
[[nodiscard]] bool IsFractionalWheelDelta(float wheelDelta) noexcept;
// The distance a wheel delta scrolls the content, positive toward its end: -wheelDelta / WHEEL_DELTA notches of `lineCount`
// lines (ResolveWheelScrollLineCount) of lineDip each.
[[nodiscard]] double WheelScrollDip(float wheelDelta, size_t lineCount, double lineDip) noexcept;

// The wheel's notches for a scroller whose position is an index (a popup's first item, a text field's first line): every
// delta adds to the remainder, and each whole WHEEL_DELTA it completes is one notch. Shared so a notch means the same in
// every scroller: notches times the system's wheel-line count (ResolveWheelScrollLineCount) items or lines.
// WheelNotches::Take on a remainder the scroller keeps itself (a public class's private member, a popup's record).
[[nodiscard]] int TakeWheelNotches(float& remainder, float wheelDelta) noexcept;
// The whole lines a wheel delta scrolls a scroller whose position is a whole item (a ComboBox list), positive toward the
// content's end: a notch is lineCount lines, so a precision touchpad's fractions move a line as soon as they add up to
// WHEEL_DELTA / lineCount, not a whole notch (W5.7 review point 14). The rest is kept in `remainder` (wheel units); a turn
// the other way starts over.
[[nodiscard]] int64_t TakeWheelLines(float& remainder, float wheelDelta, size_t lineCount) noexcept;

class WheelNotches final
{
public:
    // Adds the delta and returns the whole notches completed, positive toward the start (WM_MOUSEWHEEL's sign); the rest is
    // kept for the next delta.
    [[nodiscard]] int Take(float wheelDelta) noexcept;
    void Reset() noexcept
    {
        _remainder = 0.0f;
    }
    [[nodiscard]] float Remainder() const noexcept
    {
        return _remainder;
    }

private:
    float _remainder = 0.0f;
};

class ScrollAxisMotion final
{
public:
    enum class Phase : uint8_t
    {
        Rest,
        Wheel,
        Pan,
        Fling,
        Bounce,
    };

    // The largest offset (content minus viewport, at least 0) and the viewport's dimension (the rubber band's D). A value or
    // wheel target beyond the new maximum is clamped into it (the motion in flight lands there); a pan keeps its raw position.
    void SetRange(double maximum, double viewport) noexcept;
    [[nodiscard]] double Maximum() const noexcept
    {
        return _maximum;
    }
    [[nodiscard]] Phase GetPhase() const noexcept
    {
        return _phase;
    }
    // Whether it asks for frames: a wheel spring, a fling or a bounce.
    [[nodiscard]] bool IsMoving() const noexcept
    {
        return _phase == Phase::Wheel || _phase == Phase::Fling || _phase == Phase::Bounce;
    }
    // The offset at nowUs; outside [0, maximum] only while a pan, a fling's bounce or a release springs back from an overscroll.
    [[nodiscard]] double Value(uint64_t nowUs) const noexcept;
    // The velocity at nowUs (DIP per second); 0 at rest and in a pan.
    [[nodiscard]] double Velocity(uint64_t nowUs) const noexcept;
    // Where the motion lands: the wheel's target, the fling's end, the edge a bounce returns to, else the value.
    [[nodiscard]] double Target() const noexcept;
    // The release velocity the last EndPan fitted (DIP per second, before the fling's limits).
    [[nodiscard]] double ReleaseVelocity() const noexcept
    {
        return _releaseVelocity;
    }

    // At rest at `value`, clamped into range. A pan in progress continues from it.
    void Snap(double value) noexcept;
    // Stops any motion where it is at nowUs, clamped into range (a cancelled gesture, a control leaving its host).
    void Stop(uint64_t nowUs) noexcept;
    // A wheel delta of `distanceDip` (WheelScrollDip). `immediate`: a fractional delta, applied at once; during a notch's
    // spring it shifts the whole motion (drawn value and target) by that distance. Returns whether the target moved (false
    // at an edge).
    bool Wheel(double distanceDip, bool immediate, uint64_t nowUs, const MotionPolicy& policy) noexcept;
    // A pan begins at nowUs: any motion stops where it is.
    void BeginPan(uint64_t nowUs) noexcept;
    // The contact moved the content by `offsetDelta` (the negated contact movement along the axis), sampled at sampleUs on the
    // pointer's clock. `rubberBand`: overscroll is shown through the rubber band; otherwise the value stops at the edges.
    void PanBy(double offsetDelta, uint64_t sampleUs, bool rubberBand) noexcept;
    // The contact lifted at releaseUs (pointer clock) and the motion continues at nowUs (animation clock): a fling, a bounce
    // back from an overscroll, or rest. `fling` false (a cancelled contact) only springs back.
    void EndPan(uint64_t releaseUs, uint64_t nowUs, const MotionPolicy& policy, bool fling, bool rubberBand) noexcept;
    // Lands what is due at nowUs (a spring at its settle instant, a fling at its end, everything under reduced motion or on a
    // clock that went back) and starts a fling's bounce; returns whether it still moves.
    bool Advance(uint64_t nowUs, const MotionPolicy& policy) noexcept;

private:
    void StartSpring(double anchor, double from, double velocity, double target, uint64_t nowUs, const MotionPolicy& policy, Phase phase) noexcept;
    [[nodiscard]] double SpringValue(uint64_t nowUs) const noexcept;
    [[nodiscard]] double Clamp(double value) const noexcept;
    [[nodiscard]] double ToRaw(double value) const noexcept;
    [[nodiscard]] double FromRaw(double raw, bool rubberBand) const noexcept;
    void Land(double value) noexcept;

    // A spring (Wheel, Bounce) moves a float displacement relative to a double anchor, so the precision of a far offset never
    // reaches the spring: Value = _anchor + _spring's sample. A fling: _anchor is x0, _flingVelocity v0, _startUs its start.
    MotionValue _spring{0.0f, MotionToken::SpringSpatial};
    double _anchor          = 0.0;
    double _value           = 0.0; // at rest and in a pan
    double _maximum         = 0.0;
    double _viewport        = 0.0;
    double _flingVelocity   = 0.0;
    double _flingEndValue   = 0.0;
    double _edgeVelocity    = 0.0; // the fling's speed where it reaches the edge it bounces at
    double _panRaw          = 0.0; // the pan's raw position (the rubber band's inverse of an overscroll)
    double _releaseVelocity = 0.0;
    // Where a wheel spring started: one that started overscrolled (a notch during a bounce) is drawn between that value and
    // the far bound, so the picture moves on from the overscroll instead of jumping to the edge.
    double _wheelStart = 0.0;
    // A wheel spring's target, in double: the spring is re-anchored at the current value on each notch, so its float carries
    // only the distance still to go and a wheel held for a long time adds no rounding (W5.7 re-review L-e).
    double _wheelTarget = 0.0;
    // A fling's value at its start and at each Advance since (the scroller draws what Advance leaves): a clock that goes back
    // lands the fling there, where it was last drawn (W5.7 re-review L-d).
    double _flingDrawn = 0.0;
    uint64_t _startUs  = 0u;
    uint64_t _endUs    = 0u; // a spring's settle instant, a fling's end
    std::array<uint64_t, kScrollVelocitySamples> _sampleUs{};
    std::array<double, kScrollVelocitySamples> _sampleRaw{};
    uint8_t _sampleCount = 0u;
    uint8_t _sampleNext  = 0u;
    Phase _phase         = Phase::Rest;
    bool _bounceAtEnd    = false;

public:
    // The instant the motion lands (a spring's settle instant, a fling's end, its bounce starting there); 0 at rest.
    [[nodiscard]] uint64_t SettleUs() const noexcept
    {
        return IsMoving() ? _endUs : 0u;
    }
};

// ---- Touch and pen pan (UI_InputAndAccessibility.md, "Scrolling feel") ------------------------------------------------

// The pointer clock a window host stamps PointerDetails::timeUs with when an event carries none: QueryPerformanceCounter in
// microseconds.
[[nodiscard]] uint64_t PointerClockNowUs() noexcept;
// The stamp `host` gives an event that carries no sample time: a window host's pointer clock (above); an embedded host's
// application clock (its animation clock, in microseconds), since an embedded host reads no clock of its own. Never 0 (0
// means "not given").
[[nodiscard]] uint64_t PointerClockNowUs(const ControlHost& host) noexcept;
[[nodiscard]] uint64_t PerformanceCountToUs(uint64_t performanceCount) noexcept;

enum class ScrollPanAxis : uint8_t
{
    None,
    Horizontal,
    Vertical,
};

// One contact pressed in a scroller: pending until it moves past kScrollPanSlopDip along an axis the scroller can scroll,
// then panning that axis (the pan keeps to it) until the contact lifts or is cancelled.
struct ScrollPan final
{
    enum class State : uint8_t
    {
        None,
        Pending, // pressed; the press went to the child (ScrollPanel) or waits for the release (Grid, Tree: a tap)
        // Pressed, and its release activates nothing: the press caught a moving list (a fling, a bounce, a wheel spring; it
        // reached no child), or the contact left the slop along an axis the scroller cannot pan (Grid, Tree: a sideways swipe is
        // no tap). It still becomes a pan once it passes the slop along the axis the scroller pans.
        PendingWithoutTap,
        Panning,
        ReplayingTap, // Grid, Tree: a tap's deferred press is being replayed at its release; no pan arms meanwhile
    };
    State state             = State::None;
    uint32_t pointerId      = 0u;
    float originX           = 0.0f;
    float originY           = 0.0f;
    float lastX             = 0.0f;
    float lastY             = 0.0f;
    unsigned pressModifiers = 0u;    // Grid, Tree: the keys of the press replayed at a tap's release
    bool doubleClick        = false; // Grid, Tree: the deferred press was a double-click (a double tap), replayed as one

    // A contact is down and the pan has not ended: pressed (either pending state) or panning.
    [[nodiscard]] bool IsActive() const noexcept
    {
        return state == State::Pending || state == State::PendingWithoutTap || state == State::Panning;
    }
    [[nodiscard]] bool IsPending() const noexcept
    {
        return state == State::Pending || state == State::PendingWithoutTap;
    }
    void Reset() noexcept
    {
        *this = ScrollPan{};
    }
};

// A scroller's scrolling feel, allocated on its first wheel notch or contact: the vertical axis's motion (the only axis that
// scrolls with feel), the offset the motion last wrote (an offset the scroller finds different was moved by something
// else: keys, a thumb, the application, which stops the motion), and the pan.
struct ScrollFeel final
{
    ScrollAxisMotion vertical;
    double verticalDrawn = 0.0;
    ScrollPan pan;
};

// Whether the scroller moves by itself: a wheel glide, a fling or the spring back from an overscroll (W5.14). A pan follows the
// pointer and is none.
[[nodiscard]] inline bool ScrollGlides(const ScrollFeel* feel) noexcept
{
    using Phase       = ScrollAxisMotion::Phase;
    const Phase phase = feel ? feel->vertical.GetPhase() : Phase::Rest;
    return phase == Phase::Wheel || phase == Phase::Fling || phase == Phase::Bounce;
}

using ScrollFeelPtr = std::unique_ptr<ScrollFeel, ScrollFeelDeleter>;
// The scroller's feel, allocated on first use (a failed allocation is fatal, as any other).
[[nodiscard]] ScrollFeel& EnsureScrollFeel(ScrollFeelPtr& feel);

// What the pan's arbitration and the tests read of a scroller's private state.
struct ScrollFeelAccess final
{
    // The vertical range a scroller can scroll (maximum 0 when it cannot) and where it rests in it, clamped into the range.
    struct VerticalRoom
    {
        double offset  = 0.0;
        double maximum = 0.0;
    };
    [[nodiscard]] static VerticalRoom GetVerticalRoom(const Grid& grid) noexcept;
    [[nodiscard]] static VerticalRoom GetVerticalRoom(const Tree& tree) noexcept;
    [[nodiscard]] static VerticalRoom GetVerticalRoom(const ScrollPanel& panel) noexcept;
    [[nodiscard]] static VerticalRoom GetVerticalRoom(const RichTextEditor& editor) noexcept;
    // Where the panel's content is drawn: the offset the rubber band moves past the range, rounded to whole device pixels of
    // the panel's host (W5.13: ControlHost::GetPaintScale; unrounded without a host, where nothing is drawn). Geometry
    // (painting, the overlay pass, hit testing, popup placement, accessibility bounds, paint regions) reads this and nothing
    // else; ScrollPanel::GetScrollOffset and the scroll callback report the logical offset inside the range, unrounded.
    [[nodiscard]] static bool Glides(const ScrollPanel& panel) noexcept;
    [[nodiscard]] static float DrawnScrollOffset(const ScrollPanel& panel) noexcept;
    // The drawn offset of a logical offset of the panel (the rounding above): what a previous offset was drawn at.
    [[nodiscard]] static float DrawnScrollOffsetAt(const ScrollPanel& panel, float offsetDip) noexcept;
    // W5.7 re-review M-a: a scroller that leaves its host, is hidden or is disabled (itself or through an ancestor) ends its
    // pan, pending or started, at once and without animation, and lands an overscroll (a pan's, a bounce's) inside its range:
    // the capture that carried the pan is dropped later without telling it. EndGesture handles `control` alone (a subtree
    // that leaves its host reaches each of its controls through Control::PropagateHost); EndGesturesIn walks `subtree`.
    // `scope` EveryMotion also stops a fling or a wheel spring where it is (W5.6: a page leaving through PageHost::SetPage stays
    // hosted until landing, so nothing else stops its motion).
    enum class EndScope : uint8_t
    {
        Gesture,
        EveryMotion,
    };
    static void EndGesture(Control& control, ControlHost& host, EndScope scope = EndScope::Gesture) noexcept;
    static void EndGesturesIn(Control& subtree, ControlHost& host, EndScope scope = EndScope::Gesture) noexcept;
    // Advances a ScrollPanel's wheel spring, fling or bounce at nowTickMs and writes its offset; whether it still moves. Called
    // from Panel::Tick (W5.7 re-review M-b), so a subclass whose Tick override chains to Panel::Tick keeps its scroll motion.
    [[nodiscard]] static bool AdvanceScrollPanel(ScrollPanel& panel, ControlHost& host, uint64_t nowTickMs) noexcept;
};
// Whether a scroller with `room` can move its content by a drag that changes the offset by `offsetDelta` (any movement when
// the delta is 0).
[[nodiscard]] bool CanScrollToward(const ScrollFeelAccess::VerticalRoom& room, double offsetDelta) noexcept;

// Brings an axis up to date with its scroller before an input or a frame: the range, and an offset moved by anything other
// than this motion (which stops it there).
void SyncScrollAxis(ScrollAxisMotion& axis, double& drawn, double offset, double maximum, double viewport) noexcept;

// Whether the press the host dispatches may become a pan: the primary button of a touch contact, or of a pen without its
// barrel button where pens pan (`penPans`); never the mouse.
[[nodiscard]] bool PressMayPan(const PointerDetails& details, bool rightButton, bool penPans) noexcept;
// The axis a pending pan has moved past the slop along, among those the scroller can scroll (the larger movement when both).
[[nodiscard]] ScrollPanAxis CrossedPanSlop(const ScrollPan& pan, float x, float y, bool canHorizontal, bool canVertical) noexcept;
// Whether `control` keeps a drag along `axis` that a contact started on it, so an enclosing scroller does not take it as a
// pan: a Slider along its own orientation, a Splitter along its axis, a scroller that can scroll that axis itself (it pans
// it), and for a pen any text control (a pen drag selects text). The library's classes and their subclasses answer; anything
// else does not keep it. A scroller at its bound in the drag's direction (`offsetDelta`, the change of offset the drag asks
// for) keeps it only when the enclosing scroller cannot move that way either (`outerCanMove`): the drag chains outward at
// the bound, as the wheel does.
[[nodiscard]] bool ControlKeepsDragAlong(const Control& control, ScrollPanAxis axis, double offsetDelta, PointerDevice device, bool outerCanMove) noexcept;

// ---- Edge fades (UI_ThemeAndTypography.md, ThemePalette::scrollEdgeFadeDip) ---------------------------------------------

// Paints the fades at the viewport's top and bottom edges over content scrolled past them: ackground from nearly opaque at
// the edge to clear over fadeDip, in kScrollEdgeFadeBands solid bands (fixed colours, so the host's brush cache holds them).
// A fade grows with the distance scrolled past its edge (full past fadeDip), so none pops in when the content leaves an edge.
// Nothing is painted when fadeDip is 0 (High Contrast) or the content does not scroll.
inline constexpr size_t kScrollEdgeFadeBands = 8u;
void PaintScrollEdgeFades(
    ControlHost& host, const D2D1_RECT_F& viewport, const D2D1_COLOR_F& background, float fadeDip, double offset, double maximum) noexcept;
} // namespace DxUi::Detail
