#pragma once
// Control motion (performance and motion plan W5.4; Specs/UI/UI_ControlsAndLayout.md, "Control motion"). Library-internal:
// the animated fields of the library's controls, built in place in each control's Detail::MotionStorage, and the helpers their
// Paint uses to draw a state change in flight. A row of the motion table moves one animated scalar (a progress from the state
// before to the state after, or the value itself) under the row's design-system token; Paint resolves the control's style at
// both ends from the current theme and mixes it by that progress, so a theme change never animates and nothing is stale.
#include "DxUi.AnimatedAssignment.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace DxUi
{
// The Button family (Button, Toggle, Checkbox, RadioButton): one progress from 0 to 1 per Button::MotionField (hover tint and
// the Toggle knob growth; focus tint and ring opacity; press wash and the Toggle knob shrink; the disclosure chevron's
// rotation; knob, track, indicator fill and dot; the Checkbox dash; the Checkbox check mark). A spring.control progress passes 1
// by its trace of overshoot, which geometry shows and colors clamp. A field's target is the final visual quantity it draws, and
// Paint reads each field alone, never two fields combined with max or a product (W5.4 review M1): the Checkbox's fill moves
// toward checked or indeterminate, its mark toward checked and not indeterminate, its dash toward indeterminate.
struct Button::Motion final
{
    std::array<Detail::AnimatedFloat, static_cast<size_t>(MotionField::Count)> fields{};
    uint64_t tickedUs = 0u; // the instant of the last Tick (the Debug…AnimationProgress compatibility readers sample there)

    // Every field of the family, for one AdvanceAnimated, StateAnimatedMotion or LandAnimated call.
    template <typename Function> decltype(auto) Apply(Function&& function)
    {
        return function(fields[0], fields[1], fields[2], fields[3], fields[4], fields[5], fields[6]);
    }
    template <typename Function> decltype(auto) Apply(Function&& function) const
    {
        return function(fields[0], fields[1], fields[2], fields[3], fields[4], fields[5], fields[6]);
    }
    static_assert(static_cast<size_t>(MotionField::Count) == 7u, "Apply passes seven fields");
};

namespace Detail
{
[[nodiscard]] constexpr float ClampProgress(float progress) noexcept
{
    return progress <= 0.0f ? 0.0f : (progress >= 1.0f ? 1.0f : progress);
}

// The color at `t` (clamped to [0, 1]) between two resolved colors, as an animated color moves: premultiplied, in OKLab for a
// pair the motion core finds perceptually far (ChooseMotionColorSpace), so a transparent end takes the other's hue. Only a
// color strictly in between (ends that differ, a progress inside (0, 1)) is noted for the paint's transition brushes
// (TransitionBrushScope::Note); an end is returned exactly, and keyed as any constant color.
[[nodiscard]] constexpr bool SameColor(const D2D1_COLOR_F& a, const D2D1_COLOR_F& b) noexcept
{
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}
// The space is chosen from `spaceFrom` and `spaceTo` (W5.4 review L4): a pair whose drawn ends move with another field's
// progress passes its ends at rest (every other field at its target), which change only when a field starts, so the pair keeps
// one space through its motion and never flips at the perceptual threshold between two frames.
[[nodiscard]] inline D2D1_COLOR_F MixMotionColor(
    const D2D1_COLOR_F& from, const D2D1_COLOR_F& to, float t, const D2D1_COLOR_F& spaceFrom, const D2D1_COLOR_F& spaceTo) noexcept
{
    const float u = ClampProgress(t);
    if (u <= 0.0f || SameColor(from, to))
        return from;
    if (u >= 1.0f)
        return to;
    const MotionColorSpace space = ChooseMotionColorSpace(ToMotionRgba(spaceFrom), ToMotionRgba(spaceTo));
    const D2D1_COLOR_F mixed     = ToBrushColor(InterpolateMotionColor(ToMotionRgba(from), ToMotionRgba(to), u, space));
    TransitionBrushScope::Note(mixed);
    return mixed;
}
// The pair's own ends choose the space: ends that are fixed while it moves.
[[nodiscard]] inline D2D1_COLOR_F MixMotionColor(const D2D1_COLOR_F& from, const D2D1_COLOR_F& to, float t) noexcept
{
    return MixMotionColor(from, to, t, from, to);
}

// Notes `shown` for the paint's transition brushes when it differs from the color at rest: a hover or focus blend a style
// resolver drew from a progress in flight (W5.4, TransitionBrushScope).
inline void NoteMovingColor(const D2D1_COLOR_F& shown, const D2D1_COLOR_F& rest) noexcept
{
    if (! SameColor(shown, rest))
        TransitionBrushScope::Note(shown);
}

// Releases a control's lazily held motion block once every field in it is at rest (W5.4): a control at rest costs its pointer
// and its rest bits only, what G13 measures, and one change from rest costs one allocation, none per frame. The control's
// rest state (its rest bits, its value) must already hold each field's target. Returns whether it released the block.
// Called in ONE place only: the control's own Tick, after its advance returned (W5.4 review A, M-A1). Everywhere else a
// change that may leave every field at rest (a landing, a structural change, a disabled control, a host change) lands the
// fields and calls ReleaseMotionAtNextTick: application code can run inside the routing of a motion start (an embedded
// host's invalidation callback), and a block freed there would be freed under the start that still uses it.
template <typename Block, typename Deleter> bool ReleaseMotionAtRest(const Control& control, std::unique_ptr<Block, Deleter>& block) noexcept
{
    if (! block || block->Apply([](const auto&... fields) noexcept { return AnyAnimated(fields...); }))
        return false;
    ForgetMotion(control);
    block.reset();
    return true;
}
// A block whose every field rests asks the control's host for one tick, whose ReleaseMotionAtRest frees it. Without a host it
// stays, small and still, until the control ticks again on a host or is destroyed; on a hidden control the host holds the
// request and serves it once the control is shown: a stated, accepted cost (W5.4 review A, L-A3; review B, L-1).
template <typename Block, typename Deleter> void ReleaseMotionAtNextTick(const Control& control, const std::unique_ptr<Block, Deleter>& block) noexcept
{
    if (! block || block->Apply([](const auto&... fields) noexcept { return AnyAnimated(fields...); }))
        return;
    if (ControlHost* const host = AssignAccess::Host(control))
        MotionScheduleAccess::RequestOnce(*host, control);
}
// The same after a call that can run the application's code (a motion start's wake or routing, any Route; W5.4 fixes 2, M1):
// `lifetime` is the control's lifetime token taken BEFORE that call, and a control the application destroyed there is not
// read. Every control site that releases after such a call uses this form.
template <typename Block, typename Deleter>
void ReleaseMotionAtNextTick(const Control& control, const std::weak_ptr<int>& lifetime, const std::unique_ptr<Block, Deleter>& block) noexcept
{
    if (! lifetime.expired())
        ReleaseMotionAtNextTick(control, block);
}

// The helpers of the controls that keep their own motion block outside the Button family (W5.4: ProgressBar, ThroughputGraph,
// Slider, PageIndicator, TabControl).
//
// Whether `control` moves nothing of class `moved` now: no host, disabled, its own visibility flag off, or the host's motion
// policy, which does not play that class. The caller names the class of what it is about to move (MotionClass: a color or an
// opacity in place, a place or a size, a loop), once per class where one state change moves fields of two: the class of what
// moves, whatever the field's token. A loop (the ProgressBar sweep) runs only while this is false. A control under a hidden ancestor still starts its
// motion: the host holds it unseen and it shows where the host's clock puts it once shown (W3.4,
// TestButtonDisclosureChevronAnimatesAfterAHiddenChange).
[[nodiscard]] inline bool MotionLandsAtOnce(const ControlHost* host, const Control& control, MotionClass moved) noexcept
{
    return ! host || ! control.IsEnabled() || ! control.IsVisible() || ! HostMotionPolicy(*host).Allows(moved);
}
// Whether a state change of `control` lands at once with no motion: MotionLandsAtOnce, or a control not yet painted on its host
// (W5.4 review L3: a state set before the first frame shows at once, as AssignAnimated lands it).
[[nodiscard]] inline bool StateChangeLandsAtOnce(const ControlHost* host, const Control& control, MotionClass moved) noexcept
{
    return MotionLandsAtOnce(host, control, moved) || ! PaintExtentAccess::HasPainted(control);
}

// High Contrast shows no color between two system colors: there a color change in place (a hover, press, focus, selection or
// highlight wash, a hot color) lands at once under every form of motion, with the small size its field carries, and a color
// that a travel carries is painted at its end while the travel moves. A whole picture that appears or goes (a cross-fade, an
// opacity) still fades. The rule is stated here only; MotionPolicy does not know it, since it lets pictures fade.
[[nodiscard]] inline bool ColorsNeverMix(const ThemePalette& theme) noexcept
{
    return theme.highContrast;
}
// Whether color changes land at once under this theme: the rule above, or a motion policy that refuses fades.
[[nodiscard]] inline bool ColorChangesLand(const ThemePalette& theme) noexcept
{
    return ColorsNeverMix(theme) || ! ThemeMotionPolicy(theme).Allows(MotionClass::Fade);
}
// Whether a color change of `control` lands at once with no motion.
[[nodiscard]] inline bool ColorChangeLandsAtOnce(const ControlHost* host, const Control& control) noexcept
{
    return StateChangeLandsAtOnce(host, control, MotionClass::Fade) || ColorsNeverMix(host->GetTheme());
}
// The progress a color is painted at: its rest where colors never mix (also in the frame between a turn of the theme and the
// tick that lands the field), the motion's otherwise.
[[nodiscard]] inline float PaintedColorProgress(const ThemePalette& theme, float shown, float rest) noexcept
{
    return ColorsNeverMix(theme) ? rest : shown;
}
// Lands the color fields still in flight when the theme turned to one whose colors never mix. A control's Tick calls it before
// it advances its fields; nothing repaints for it, since the paint shows those fields at their rest already.
template <typename... Fields> void LandColorsThatNeverMix(const ThemePalette& theme, Fields&... fields) noexcept
{
    if (ColorsNeverMix(theme))
        LandAnimated(fields...);
}

// A changed target that landed without a motion block: a landing on the installed probe, if any (a diagnostics seam, W5.4
// review L5: nothing without DXUI_ENABLE_DIAGNOSTICS).
inline void NoteMotionLanding(const Control& control, MotionToken token) noexcept
{
    NoteMotion(control, nullptr, nullptr, token, 0u, true, MotionFieldKind::Scalar);
}
// Allocates a lazily held motion block (allocation failure is fatal, Core_FailureHandling.md); returns whether it did.
template <typename Block, typename Deleter> [[nodiscard]] bool EnsureMotionBlock(std::unique_ptr<Block, Deleter>& block) noexcept
{
    if (block)
        return false;
    try
    {
        block.reset(new Block());
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    return true;
}
// A moving field's value at the host's clock; its target at rest or without a host.
[[nodiscard]] inline float ShownValue(const ControlHost* host, const AnimatedFloat& field) noexcept
{
    if (field.IsAtRest() || ! host)
        return field.Target();
    return field.Value(*host);
}

// A color that is drawn only when `shown`: itself, or its transparent form, so a mix fades it in or out.
[[nodiscard]] constexpr D2D1_COLOR_F ShownColor(const D2D1_COLOR_F& color, bool shown) noexcept
{
    return shown ? color : D2D1_COLOR_F{color.r, color.g, color.b, 0.0f};
}

// AssignAnimated, or, when `land` (a hidden or disabled control: nothing ticks unseen), the target at once with no motion
// (routing `affects` when it changed anything).
template <typename Field>
bool MoveAnimated(Control& control, Field& field, float target, MotionToken token, bool land, Control::Affects affects = Control::Affects::Paint) noexcept
{
    if (! land)
        return AssignAnimated(control, field, target, token, affects);
    if (field.IsAtRest() && field.Target() == target)
        return false;
    field.Snap(target);
    const AnimatedFloat* scalar = nullptr;
    if constexpr (std::is_same_v<Field, AnimatedFloat>)
        scalar = &field;
    NoteMotion(control, &field, scalar, token, 0u, true, KindOfField<Field>());
    AssignAccess::Route(control, affects);
    return true;
}
// The same for a field whose target is not a scalar (W5.4): an AnimatedColor's color, an AnimatedVector's values. The probe
// records it as it records a scalar (MotionProbe::Start::kind).
template <typename Field, typename Target>
requires(! std::is_convertible_v<const Target&, float>)
bool MoveAnimated(
    Control& control, Field& field, const Target& target, MotionToken token, bool land, Control::Affects affects = Control::Affects::Paint) noexcept
{
    if (! land)
        return AssignAnimated(control, field, target, token, affects);
    if (! IsFiniteTarget(target) || (field.IsAtRest() && AssignEquality::Same(field.Target(), target)))
        return false;
    field.Snap(target);
    NoteMotion(control, &field, nullptr, token, 0u, true, KindOfField<Field>());
    AssignAccess::Route(control, affects);
    return true;
}
// The same for a raw MotionValue a control keeps and samples itself (W5.4): Paint reads it through SampleMotionForPaint, so
// a harness capture freezes it, and the probe records its starts and landings (MotionFieldKind::Value). It lands when `land`,
// without a host, and on a control not yet painted on its host, as AssignAnimated does; otherwise it moves under `token` on
// the host's clock and policy and asks the host for its wake while the control lives. Returns whether anything changed.
inline bool MoveAnimated(
    Control& control, MotionValue& value, float target, MotionToken token, bool land, Control::Affects affects = Control::Affects::Paint) noexcept
{
    if (! std::isfinite(target))
        return false;
    ControlHost* const host = AssignAccess::Host(control);
    if (land || ! host || ! PaintExtentAccess::HasPainted(control))
    {
        if (value.IsAtRest() && value.Target() == target)
            return false;
        value.Snap(target);
        value.SetToken(token, 0u);
        NoteMotion(control, &value, nullptr, token, 0u, true, MotionFieldKind::Value);
        AssignAccess::Route(control, affects);
        return true;
    }
    const uint64_t nowUs = AnimationClockUs(host->GetAnimationTickMs());
    if (value.Target() == target && (value.IsAtRest() || value.StartUs() <= nowUs))
    {
        if (! value.IsAtRest())
            static_cast<void>(AnimatedAssignmentDetail::RequestWake(*host, control, nowUs, value));
        return false;
    }
    if (! value.IsAtRest() && value.StartUs() > nowUs)
        value.Snap(value.Target()); // started on a clock ahead of this host's: it lands first
    value.Retarget(target, nowUs, HostMotionPolicy(*host), token);
    NoteMotion(control, &value, nullptr, token, nowUs, value.IsAtRest(), MotionFieldKind::Value);
    // The wake, then the routing, either of which can run the application's code (W5.4 review A, M-A1; WakeThenRoute): `value`
    // is not touched after the wake, and a control destroyed by it is not routed.
    static_cast<void>(AnimatedAssignmentDetail::WakeThenRoute(*host, control, nowUs, [&]() noexcept { AssignAccess::Route(control, affects); }, value));
    return true;
}

// Resolves a style at the ends of two progresses and mixes it (MixStyle(from, to, t)): `first` between resolve(false, x) and
// resolve(true, x), then `second` between the two. A progress at an end resolves that end alone.
template <typename Resolve, typename Mix> [[nodiscard]] auto ResolveMixed(Resolve&& resolve, Mix&& mix, float first, float second)
{
    const float a  = ClampProgress(first);
    const float b  = ClampProgress(second);
    const auto row = [&](bool secondEnd)
    {
        if (a <= 0.0f)
            return resolve(false, secondEnd);
        if (a >= 1.0f)
            return resolve(true, secondEnd);
        return mix(resolve(false, secondEnd), resolve(true, secondEnd), a);
    };
    if (b <= 0.0f)
        return row(false);
    if (b >= 1.0f)
        return row(true);
    return mix(row(false), row(true), b);
}

// ResolveMixed whose color pairs keep one space through a motion (W5.4 review L4): `resolveRest(firstEnd, secondEnd)` resolves
// an end with every other progress (hover, focus) at its target and `firstRest` is the first progress's target, so each mix
// (MixStyleFromRest(from, to, t, restFrom, restTo)) chooses its colors' spaces from ends that change only when a field starts,
// not from ends that move with another field's progress.
template <typename Resolve, typename ResolveRest, typename Mix>
[[nodiscard]] auto ResolveMixed(Resolve&& resolve, ResolveRest&& resolveRest, Mix&& mix, float first, float firstRest, float second)
{
    const float a  = ClampProgress(first);
    const float b  = ClampProgress(second);
    const auto row = [&](bool secondEnd)
    {
        if (a <= 0.0f)
            return resolve(false, secondEnd);
        if (a >= 1.0f)
            return resolve(true, secondEnd);
        return mix(resolve(false, secondEnd), resolve(true, secondEnd), a, resolveRest(false, secondEnd), resolveRest(true, secondEnd));
    };
    if (b <= 0.0f)
        return row(false);
    if (b >= 1.0f)
        return row(true);
    const bool firstEnd = firstRest >= 0.5f;
    return mix(row(false), row(true), b, resolveRest(firstEnd, false), resolveRest(firstEnd, true));
}

[[nodiscard]] inline ButtonVisualStyle MixButtonStyleFromRest(
    const ButtonVisualStyle& from, const ButtonVisualStyle& to, float t, const ButtonVisualStyle& restFrom, const ButtonVisualStyle& restTo) noexcept
{
    ButtonVisualStyle style      = t < 0.5f ? from : to;
    style.fill                   = MixMotionColor(from.fill, to.fill, t, restFrom.fill, restTo.fill);
    style.text                   = MixMotionColor(from.text, to.text, t, restFrom.text, restTo.text);
    style.border                 = MixMotionColor(ShownColor(from.border, from.showBorder),
                                                  ShownColor(to.border, to.showBorder),
                                                  t,
                                                  ShownColor(restFrom.border, restFrom.showBorder),
                                                  ShownColor(restTo.border, restTo.showBorder));
    style.focus                  = MixMotionColor(from.focus, to.focus, t, restFrom.focus, restTo.focus);
    style.showBorder             = from.showBorder || to.showBorder;
    style.showFocus              = from.showFocus || to.showFocus;
    style.showSelectionUnderline = from.showSelectionUnderline && to.showSelectionUnderline;
    style.textOffsetXDip         = std::lerp(from.textOffsetXDip, to.textOffsetXDip, ClampProgress(t));
    style.textOffsetYDip         = std::lerp(from.textOffsetYDip, to.textOffsetYDip, ClampProgress(t));
    return style;
}
[[nodiscard]] inline ButtonVisualStyle MixButtonStyle(const ButtonVisualStyle& from, const ButtonVisualStyle& to, float t) noexcept
{
    return MixButtonStyleFromRest(from, to, t, from, to);
}

[[nodiscard]] inline ToggleVisualStyle MixToggleStyleFromRest(
    const ToggleVisualStyle& from, const ToggleVisualStyle& to, float t, const ToggleVisualStyle& restFrom, const ToggleVisualStyle& restTo) noexcept
{
    ToggleVisualStyle style = t < 0.5f ? from : to;
    style.rowFill           = MixMotionColor(ShownColor(from.rowFill, from.showRowFill),
                                             ShownColor(to.rowFill, to.showRowFill),
                                             t,
                                             ShownColor(restFrom.rowFill, restFrom.showRowFill),
                                             ShownColor(restTo.rowFill, restTo.showRowFill));
    style.text              = MixMotionColor(from.text, to.text, t, restFrom.text, restTo.text);
    style.trackFill         = MixMotionColor(from.trackFill, to.trackFill, t, restFrom.trackFill, restTo.trackFill);
    style.trackBorder       = MixMotionColor(from.trackBorder, to.trackBorder, t, restFrom.trackBorder, restTo.trackBorder);
    style.knobFill          = MixMotionColor(from.knobFill, to.knobFill, t, restFrom.knobFill, restTo.knobFill);
    style.knobBorder        = MixMotionColor(from.knobBorder, to.knobBorder, t, restFrom.knobBorder, restTo.knobBorder);
    style.focus             = MixMotionColor(from.focus, to.focus, t, restFrom.focus, restTo.focus);
    style.knobDiameter      = std::lerp(from.knobDiameter, to.knobDiameter, ClampProgress(t));
    style.showRowFill       = from.showRowFill || to.showRowFill;
    style.showFocus         = from.showFocus || to.showFocus;
    return style;
}
[[nodiscard]] inline ToggleVisualStyle MixToggleStyle(const ToggleVisualStyle& from, const ToggleVisualStyle& to, float t) noexcept
{
    return MixToggleStyleFromRest(from, to, t, from, to);
}

[[nodiscard]] inline CheckboxVisualStyle MixCheckboxStyleFromRest(
    const CheckboxVisualStyle& from, const CheckboxVisualStyle& to, float t, const CheckboxVisualStyle& restFrom, const CheckboxVisualStyle& restTo) noexcept
{
    CheckboxVisualStyle style = t < 0.5f ? from : to;
    style.indicatorFill       = MixMotionColor(from.indicatorFill, to.indicatorFill, t, restFrom.indicatorFill, restTo.indicatorFill);
    style.indicatorBorder     = MixMotionColor(from.indicatorBorder, to.indicatorBorder, t, restFrom.indicatorBorder, restTo.indicatorBorder);
    style.text                = MixMotionColor(from.text, to.text, t, restFrom.text, restTo.text);
    style.check               = MixMotionColor(from.check, to.check, t, restFrom.check, restTo.check);
    style.focus               = MixMotionColor(from.focus, to.focus, t, restFrom.focus, restTo.focus);
    style.hoverFill           = MixMotionColor(ShownColor(from.hoverFill, from.showHoverFill),
                                               ShownColor(to.hoverFill, to.showHoverFill),
                                               t,
                                               ShownColor(restFrom.hoverFill, restFrom.showHoverFill),
                                               ShownColor(restTo.hoverFill, restTo.showHoverFill));
    style.showHoverFill       = from.showHoverFill || to.showHoverFill;
    style.showFocus           = from.showFocus || to.showFocus;
    return style;
}
[[nodiscard]] inline CheckboxVisualStyle MixCheckboxStyle(const CheckboxVisualStyle& from, const CheckboxVisualStyle& to, float t) noexcept
{
    return MixCheckboxStyleFromRest(from, to, t, from, to);
}

[[nodiscard]] inline RadioButtonVisualStyle MixRadioButtonStyleFromRest(const RadioButtonVisualStyle& from,
                                                                        const RadioButtonVisualStyle& to,
                                                                        float t,
                                                                        const RadioButtonVisualStyle& restFrom,
                                                                        const RadioButtonVisualStyle& restTo) noexcept
{
    RadioButtonVisualStyle style = t < 0.5f ? from : to;
    style.circleBorder           = MixMotionColor(from.circleBorder, to.circleBorder, t, restFrom.circleBorder, restTo.circleBorder);
    style.circleFill             = MixMotionColor(from.circleFill, to.circleFill, t, restFrom.circleFill, restTo.circleFill);
    style.dotFill                = MixMotionColor(from.dotFill, to.dotFill, t, restFrom.dotFill, restTo.dotFill);
    style.text                   = MixMotionColor(from.text, to.text, t, restFrom.text, restTo.text);
    style.hoverFill              = MixMotionColor(ShownColor(from.hoverFill, from.showHoverFill),
                                                  ShownColor(to.hoverFill, to.showHoverFill),
                                                  t,
                                                  ShownColor(restFrom.hoverFill, restFrom.showHoverFill),
                                                  ShownColor(restTo.hoverFill, restTo.showHoverFill));
    style.dotDiameterDip         = std::lerp(from.dotDiameterDip, to.dotDiameterDip, ClampProgress(t));
    style.showHoverFill          = from.showHoverFill || to.showHoverFill;
    style.showFocus              = from.showFocus || to.showFocus;
    return style;
}
[[nodiscard]] inline RadioButtonVisualStyle MixRadioButtonStyle(const RadioButtonVisualStyle& from, const RadioButtonVisualStyle& to, float t) noexcept
{
    return MixRadioButtonStyleFromRest(from, to, t, from, to);
}

// The colors of a style drawn with a hover or focus progress in flight that differ from the style at those fields' targets
// (NoteMovingColor): the in-between colors the resolvers blend from those progresses.
inline void NoteMovingStyle(const ButtonVisualStyle& shown, const ButtonVisualStyle& rest) noexcept
{
    NoteMovingColor(shown.fill, rest.fill);
    NoteMovingColor(shown.text, rest.text);
    NoteMovingColor(shown.border, rest.border);
    NoteMovingColor(shown.focus, rest.focus);
}
inline void NoteMovingStyle(const ToggleVisualStyle& shown, const ToggleVisualStyle& rest) noexcept
{
    NoteMovingColor(shown.rowFill, rest.rowFill);
    NoteMovingColor(shown.text, rest.text);
    NoteMovingColor(shown.trackFill, rest.trackFill);
    NoteMovingColor(shown.trackBorder, rest.trackBorder);
    NoteMovingColor(shown.knobFill, rest.knobFill);
    NoteMovingColor(shown.knobBorder, rest.knobBorder);
    NoteMovingColor(shown.focus, rest.focus);
}
inline void NoteMovingStyle(const CheckboxVisualStyle& shown, const CheckboxVisualStyle& rest) noexcept
{
    NoteMovingColor(shown.indicatorFill, rest.indicatorFill);
    NoteMovingColor(shown.indicatorBorder, rest.indicatorBorder);
    NoteMovingColor(shown.text, rest.text);
    NoteMovingColor(shown.check, rest.check);
    NoteMovingColor(shown.focus, rest.focus);
    NoteMovingColor(shown.hoverFill, rest.hoverFill);
}
inline void NoteMovingStyle(const RadioButtonVisualStyle& shown, const RadioButtonVisualStyle& rest) noexcept
{
    NoteMovingColor(shown.circleBorder, rest.circleBorder);
    NoteMovingColor(shown.circleFill, rest.circleFill);
    NoteMovingColor(shown.dotFill, rest.dotFill);
    NoteMovingColor(shown.text, rest.text);
    NoteMovingColor(shown.hoverFill, rest.hoverFill);
}
} // namespace Detail
} // namespace DxUi
