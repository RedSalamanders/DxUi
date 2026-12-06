#include "Controls.Tests.AnimatedAssignment.h"

#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls/DxUi.AnimatedAssignment.h"
#include "GraphicsFixture.h"
#include "Support.Tests.EmbeddedClock.h"
#include "Support/Motion.h"

#include <DxUi/Embedded.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <string_view>
#include <vector>

namespace
{
using DxUi::MotionPolicy;
using DxUi::Detail::AnimatedColor;
using DxUi::Detail::AnimatedFloat;
using DxUi::Detail::MotionColor;
using DxUi::Detail::MotionColorSpace;
using DxUi::Detail::MotionRgba;
using DxUi::Detail::MotionToken;
using DxUi::Detail::OkLab;

constexpr MotionPolicy kAnimate{false};

[[nodiscard]] constexpr uint64_t Ms(uint64_t milliseconds) noexcept
{
    return milliseconds * 1'000u;
}

[[nodiscard]] MotionRgba Rgba(const D2D1_COLOR_F& color) noexcept
{
    return MotionRgba{color.r, color.g, color.b, color.a};
}

struct NamedTheme
{
    const char* name;
    DxUi::ThemePalette palette;
};

// Light, Dark and High Contrast: the gallery's black High Contrast theme and a light (Desert-like) one.
[[nodiscard]] std::vector<NamedTheme> GateThemes()
{
    const auto highContrast = [](uint32_t background, uint32_t text, uint32_t selection, uint32_t selectionText, uint32_t accent, bool dark)
    {
        DxUi::ThemeColors colors{.sizeBytes = sizeof(DxUi::ThemeColors)};
        colors.backgroundArgb          = background;
        colors.textArgb                = text;
        colors.selectionBackgroundArgb = selection;
        colors.selectionTextArgb       = selectionText;
        colors.accentArgb              = accent;
        colors.darkMode                = dark ? TRUE : FALSE;
        colors.darkBase                = dark ? TRUE : FALSE;
        colors.highContrast            = TRUE;
        return DxUi::MakeThemePalette(colors);
    };
    return {NamedTheme{"Light", MakeAnimatedTestThemePalette(false)},
            NamedTheme{"Dark", MakeAnimatedTestThemePalette(true)},
            NamedTheme{"High Contrast (black)", highContrast(0xFF000000u, 0xFFFFFFFFu, 0xFF003B80u, 0xFFFFFFFFu, 0xFFFFFF00u, true)},
            NamedTheme{"High Contrast (desert)", highContrast(0xFFFFFAEFu, 0xFF3D3D3Du, 0xFF903909u, 0xFFFFF5E3u, 0xFF0078D4u, false)}};
}

// ---- A control with one animated color and one animated scalar, on an embedded WARP view ------------------------------

class AnimatedSwatch final : public DxUi::Control
{
public:
    AnimatedSwatch() noexcept                        = default;
    AnimatedSwatch(const AnimatedSwatch&)            = delete;
    AnimatedSwatch& operator=(const AnimatedSwatch&) = delete;
    AnimatedSwatch(AnimatedSwatch&&)                 = delete;
    AnimatedSwatch& operator=(AnimatedSwatch&&)      = delete;
    ~AnimatedSwatch() override                       = default;

    void Paint(DxUi::ControlHost& host) const override
    {
        painted = fill.Value(host);
        ++paints;
    }
    bool Tick(DxUi::ControlHost& host, uint64_t nowTickMs) override
    {
        ++ticks;
        if (landed)
            ++ticksAfterLanding;
        const bool more = DxUi::Detail::AdvanceAnimated(*this, host, nowTickMs, fill, width);
        landed          = fill.IsAtRest() && width.IsAtRest();
        return more;
    }
    bool SetFill(const D2D1_COLOR_F& color, MotionToken token = MotionToken::SpringControl) noexcept
    {
        const bool changed = DxUi::Detail::AssignAnimated(*this, fill, color, token);
        landed             = fill.IsAtRest() && width.IsAtRest();
        if (changed)
            ticksAfterLanding = 0u;
        return changed;
    }
    bool SetWidth(float value, MotionToken token = MotionToken::SpringControl) noexcept
    {
        const bool changed = DxUi::Detail::AssignAnimated(*this, width, value, token);
        landed             = fill.IsAtRest() && width.IsAtRest();
        if (changed)
            ticksAfterLanding = 0u;
        return changed;
    }

    AnimatedColor fill{D2D1::ColorF(0.2f, 0.4f, 0.6f, 1.0f), MotionToken::SpringControl};
    AnimatedFloat width{10.0f, MotionToken::SpringControl};
    mutable D2D1_COLOR_F painted{};
    mutable size_t paints    = 0u;
    size_t ticks             = 0u;
    size_t ticksAfterLanding = 0u;
    bool landed              = true;
};

struct SwatchView
{
    GraphicsFixture gpu;
    DxUi::EmbeddedHost view;
    AnimatedSwatch* swatch = nullptr;
    uint64_t nowMs         = 50'000u;

    SwatchView(const SwatchView&)            = delete;
    SwatchView& operator=(const SwatchView&) = delete;
    SwatchView(SwatchView&&)                 = delete;
    SwatchView& operator=(SwatchView&&)      = delete;
    ~SwatchView()                            = default;
    explicit SwatchView(bool reducedMotion)
    {
        RequireSucceeded(gpu.Create(), "create the animated assignment WARP device");
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        RequireSucceeded(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "share the animated assignment graphics");
        RequireSucceeded(view.Attach(graphics, StoppedTestClock()), "attach the animated assignment view");
        DxUi::ThemePalette theme = MakeAnimatedTestThemePalette(false);
        theme.reducedMotion      = reducedMotion;
        view.Controls().SetTheme(theme);
        auto root = std::make_unique<DxUi::Panel>();
        swatch    = root->AddChild<AnimatedSwatch>();
        swatch->SetBounds(D2D1::RectF(0.0f, 0.0f, 40.0f, 40.0f));
        view.Controls().SetRoot(std::move(root));
        RequireSucceeded(view.Prepare(120u, 80u), "prepare the animated assignment view");
        static_cast<void>(view.AdvanceAnimation(nowMs)); // the new root's discovery tick
        Require(! AnimationRequested(view.GetAnimationRequest()), "the resting swatch asks for nothing");
        swatch->ticks = 0u;
    }
    DxUi::ControlHost& Host() noexcept
    {
        return view.Controls();
    }
    void Frame(uint64_t stepMs)
    {
        nowMs += stepMs;
        static_cast<void>(view.AdvanceAnimation(nowMs));
    }
};

[[nodiscard]] bool SameBytes(const AnimatedColor& left, const AnimatedColor& right) noexcept
{
    return std::memcmp(&left, &right, sizeof(AnimatedColor)) == 0;
}
[[nodiscard]] bool SameBytes(const AnimatedFloat& left, const AnimatedFloat& right) noexcept
{
    return std::memcmp(&left, &right, sizeof(AnimatedFloat)) == 0;
}
} // namespace

// Every animated color pair of the W5.4 table (the one list, GetAnimatedColorPairs, which W5.4 extends as it converts the
// rows), in Light, Dark and High Contrast: deltaE_OK between the sRGB-lerp midpoint and the OKLab midpoint, measured here
// from the OKLab conversion alone, and the space an animated color actually takes for the pair, which must be OKLab exactly
// for the pairs above motion.color.perceptualThreshold.
void TestAnimatedColorPairsTakeThePerceptualPathAboveThreshold()
{
    // The conversion matches Ottosson's published OKLab of sRGB red and of white.
    const OkLab red   = DxUi::Detail::SrgbToOkLab(1.0f, 0.0f, 0.0f);
    const OkLab white = DxUi::Detail::SrgbToOkLab(1.0f, 1.0f, 1.0f);
    Require(std::fabs(red.l - 0.627955f) < 2e-4f && std::fabs(red.a - 0.224863f) < 2e-4f && std::fabs(red.b - 0.125846f) < 2e-4f, "OKLab of sRGB red");
    Require(std::fabs(white.l - 1.0f) < 2e-4f && std::fabs(white.a) < 2e-4f && std::fabs(white.b) < 2e-4f, "OKLab of white");
    const MotionRgba back = DxUi::Detail::OkLabToSrgb(red, 1.0f);
    Require(std::fabs(back.r - 1.0f) < 1e-4f && back.g < 1e-4f && back.b < 1e-4f, "OKLab round-trips sRGB red");

    const auto pairs = DxUi::Detail::GetAnimatedColorPairs();
    Require(pairs.size() >= 20u, "the registry lists the W5.4 table's animated colors");
    // The rows the table marks "perceptual color" are in the list.
    const auto listed = [&](std::string_view control, std::string_view change)
    {
        for (const auto& pair : pairs)
            if (control == pair.control && change == pair.change)
                return true;
        return false;
    };
    Require(listed("Toggle", "track fill and border") && listed("Checkbox", "indicator fill"), "the perceptual-color rows of W5.4 are listed");

    size_t perceptual = 0u;
    size_t measured   = 0u;
    std::cout << std::fixed << std::setprecision(4);
    for (const NamedTheme& theme : GateThemes())
    {
        for (const auto& pair : pairs)
        {
            Require(pair.resolve != nullptr, "every pair resolves its colors");
            const MotionRgba from = Rgba(pair.resolve(theme.palette, false));
            const MotionRgba to   = Rgba(pair.resolve(theme.palette, true));
            // The two midpoints, premultiplied as the brush colors are composed, measured in OKLab.
            const MotionRgba srgbMid = DxUi::Detail::InterpolateMotionColor(from, to, 0.5f, MotionColorSpace::PremultipliedSrgb);
            const float alpha        = 0.5f * (from.a + to.a);
            float difference         = 0.0f;
            if (alpha > 0.0f)
            {
                const OkLab a = DxUi::Detail::SrgbToOkLab(from.r, from.g, from.b);
                const OkLab b = DxUi::Detail::SrgbToOkLab(to.r, to.g, to.b);
                const OkLab perceptualMid{
                    (a.l * from.a + b.l * to.a) / (2.0f * alpha), (a.a * from.a + b.a * to.a) / (2.0f * alpha), (a.b * from.a + b.b * to.a) / (2.0f * alpha)};
                difference = DxUi::Detail::OkLabDistance(DxUi::Detail::SrgbToOkLab(srgbMid.r, srgbMid.g, srgbMid.b), perceptualMid);
            }
            Require(std::fabs(difference - DxUi::Detail::MotionColorMidpointDifference(from, to)) < 1e-5f, "the core measures the same difference");
            const bool above = difference > DxUi::Detail::kMotionColorPerceptualThreshold;
            // The path an animated color takes for this pair: from `from` at rest, assigned `to`.
            MotionColor color(from, pair.token);
            color.Retarget(to, pair.token, Ms(1'000u), kAnimate);
            const bool moves = ! color.IsAtRest();
            if (moves)
                Require((color.Space() == MotionColorSpace::PremultipliedOkLab) == above, "a pair above the threshold moves in OKLab, one below it in sRGB");
            ++measured;
            perceptual += above ? 1u : 0u;
            std::cout << "  " << theme.name << " | " << pair.control << " | " << pair.change << " | " << pair.field << " | dE_OK " << difference << " | "
                      << (! moves ? "no change" : (above ? "OKLab" : "sRGB")) << '\n';
        }
    }
    std::cout << std::defaultfloat;
    Require(measured == pairs.size() * 4u, "every pair is measured in every theme");
    Require(perceptual > 0u, "some pair of the table takes the perceptual path");
    std::cout << "PASS " << perceptual << " of " << measured << " animated color pairs take the perceptual path, the rest premultiplied sRGB\n";
}

// Transparent to opaque (and back) under every token kind: each sample's premultiplied channels are exactly the opaque
// color times the alpha, so the brush color is the opaque color all along and no dark fringe appears; the straight lerp
// BlendColor does is shown darkening for contrast.
void TestAnimatedColorTransparentToOpaqueHasNoDarkFringe()
{
    const std::array<MotionRgba, 3> opaque{MotionRgba{1.0f, 1.0f, 1.0f, 1.0f}, MotionRgba{0.0f, 0.47f, 0.83f, 1.0f}, MotionRgba{0.93f, 0.18f, 0.05f, 1.0f}};
    const std::array<MotionToken, 3> tokens{MotionToken::SpringMicro, MotionToken::SpringControl, MotionToken::CurveFade};
    const D2D1_COLOR_F straight = DxUi::BlendColor(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f), D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f), 0.5f);
    Require(straight.r == 0.5f && straight.a == 0.5f, "a straight lerp from transparent black darkens white to grey at half alpha (the fringe)");
    size_t samples = 0u;
    size_t partial = 0u; // samples strictly between transparent and opaque
    for (const MotionRgba& color : opaque)
    {
        for (const MotionToken token : tokens)
        {
            for (const bool appear : {true, false})
            {
                const MotionRgba transparent{0.0f, 0.0f, 0.0f, 0.0f};
                MotionColor motion(appear ? transparent : color, token);
                const uint64_t startUs = Ms(5'000u);
                motion.Retarget(appear ? color : transparent, token, startUs, kAnimate);
                Require(! motion.IsAtRest() && motion.Space() == MotionColorSpace::PremultipliedSrgb, "a fade moves in premultiplied sRGB");
                for (uint64_t atUs = startUs; atUs <= startUs + Ms(800u); atUs += 2'000u)
                {
                    MotionRgba channels{};
                    MotionRgba velocity{};
                    motion.SampleChannels(atUs, channels, velocity);
                    const MotionRgba brush = motion.SampleAt(atUs);
                    const float alpha      = std::clamp(channels.a, 0.0f, 1.0f);
                    Require(std::fabs(channels.r - color.r * channels.a) <= 1e-6f && std::fabs(channels.g - color.g * channels.a) <= 1e-6f &&
                                std::fabs(channels.b - color.b * channels.a) <= 1e-6f,
                            "every premultiplied channel is the opaque color times the alpha");
                    if (channels.a > 0.0f)
                    {
                        // What the brush composites (its components times its alpha) is the opaque color times the alpha; the
                        // components themselves are the opaque color's once the alpha is visible. (At an alpha of 1e-3 the
                        // float rounding of the channels, about 6e-8, is a 1e-4 relative error in a component that contributes
                        // 1e-3 of it: invisible, and still exact once multiplied back.)
                        Require(std::fabs(brush.r - color.r) * alpha <= 2e-6f && std::fabs(brush.g - color.g) * alpha <= 2e-6f &&
                                    std::fabs(brush.b - color.b) * alpha <= 2e-6f && std::fabs(brush.a - alpha) <= 1e-6f,
                                "the brush composites exactly the premultiplied color: no dark fringe");
                        if (alpha >= 0.05f)
                            Require(std::fabs(brush.r - color.r) <= 1e-5f && std::fabs(brush.g - color.g) <= 1e-5f && std::fabs(brush.b - color.b) <= 1e-5f,
                                    "the brush color keeps the opaque color's components: no dark fringe");
                    }
                    else
                        Require(brush.r == 0.0f && brush.g == 0.0f && brush.b == 0.0f && brush.a == 0.0f, "at alpha 0 the brush is transparent black");
                    ++samples;
                    partial += channels.a > 0.01f && channels.a < 0.99f ? 1u : 0u;
                    static_cast<void>(motion.Advance(atUs, kAnimate));
                }
                Require(motion.IsAtRest(), "the fade lands");
                const MotionRgba landed = motion.SampleAt(startUs + Ms(800u));
                const MotionRgba goal   = appear ? color : transparent;
                Require(landed.r == goal.r && landed.g == goal.g && landed.b == goal.b && landed.a == goal.a, "it rests exactly on its target");
            }
        }
    }
    Require(partial > samples / 10u, "the fades pass through partial alpha: the check is not vacuous");
    std::cout << "PASS transparent to opaque and back: " << samples << " samples, every one exactly premultiplied, no dark fringe\n";
}

// A color retargeted in mid-flight keeps its brush color and the color's rate of change continuous, within the same space and
// across a change of space in both directions; a scalar retargeted under another token does the same.
void TestAnimatedColorRetargetKeepsVelocityAcrossSpaces()
{
    constexpr uint64_t kDeltaUs = 100u;
    const auto check            = [&](const MotionColor& before, const MotionColor& after, uint64_t atUs, const char* what)
    {
        const MotionRgba left0  = before.SampleAt(atUs - kDeltaUs);
        const MotionRgba left1  = before.SampleAt(atUs);
        const MotionRgba right0 = after.SampleAt(atUs);
        const MotionRgba right1 = after.SampleAt(atUs + kDeltaUs);
        const float seconds     = static_cast<float>(kDeltaUs) / 1'000'000.0f;
        const std::array<float, 4> l0{left0.r, left0.g, left0.b, left0.a}, l1{left1.r, left1.g, left1.b, left1.a};
        const std::array<float, 4> r0{right0.r, right0.g, right0.b, right0.a}, r1{right1.r, right1.g, right1.b, right1.a};
        float speed = 0.0f;
        for (size_t channel = 0u; channel < 4u; ++channel)
        {
            Require(std::fabs(l1[channel] - r0[channel]) <= 2e-4f, what);
            const float leftRate  = (l1[channel] - l0[channel]) / seconds;
            const float rightRate = (r1[channel] - r0[channel]) / seconds;
            speed                 = (std::max)(speed, std::fabs(leftRate));
            if (std::fabs(leftRate - rightRate) > 0.05f + 0.03f * (std::max)(std::fabs(leftRate), std::fabs(rightRate)))
                std::cerr << what << ": channel " << channel << " rate " << leftRate << " before, " << rightRate << " after; samples " << l0[channel] << ' '
                          << l1[channel] << ' ' << r0[channel] << ' ' << r1[channel] << "; settle " << before.SettleUs() << ' ' << after.SettleUs() << " at "
                          << atUs << '\n';
            Require(std::fabs(leftRate - rightRate) <= 0.05f + 0.03f * (std::max)(std::fabs(leftRate), std::fabs(rightRate)), what);
        }
        Require(speed > 0.1f, "the color was moving when it was retargeted");
    };

    const MotionRgba grey{0.5f, 0.5f, 0.5f, 1.0f};
    const MotionRgba warmGrey{0.56f, 0.5f, 0.44f, 1.0f};
    const MotionRgba blue{0.0f, 0.0f, 1.0f, 1.0f};
    const uint64_t startUs = Ms(2'000u);
    const uint64_t turnUs  = startUs + Ms(60u);

    // Same space: grey toward warm grey (sRGB), turned toward a slightly cooler grey.
    {
        MotionColor color(grey, MotionToken::SpringControl);
        color.Retarget(warmGrey, MotionToken::SpringControl, startUs, kAnimate);
        Require(color.Space() == MotionColorSpace::PremultipliedSrgb, "a near-grey pair moves in sRGB");
        const MotionColor before = color;
        color.Retarget(MotionRgba{0.45f, 0.5f, 0.55f, 1.0f}, MotionToken::SpringControl, turnUs, kAnimate);
        Require(color.Space() == MotionColorSpace::PremultipliedSrgb, "and stays in sRGB");
        check(before, color, turnUs, "a retarget within sRGB keeps the color and its rate");
    }
    // sRGB to OKLab: grey toward warm grey, turned toward blue.
    {
        MotionColor color(grey, MotionToken::SpringControl);
        color.Retarget(warmGrey, MotionToken::SpringControl, startUs, kAnimate);
        const MotionColor before = color;
        color.Retarget(blue, MotionToken::SpringControl, turnUs, kAnimate);
        Require(color.Space() == MotionColorSpace::PremultipliedOkLab, "the turn toward blue is perceptual");
        check(before, color, turnUs, "a retarget from sRGB into OKLab keeps the color and its rate");
    }
    // OKLab to sRGB, and a change of token: grey toward blue under spring.micro, turned toward a color next to where it is.
    {
        MotionColor color(grey, MotionToken::SpringMicro);
        color.Retarget(blue, MotionToken::SpringMicro, startUs, kAnimate);
        Require(color.Space() == MotionColorSpace::PremultipliedOkLab, "grey to blue is perceptual");
        const MotionColor before = color;
        const MotionRgba here    = color.SampleAt(turnUs);
        color.Retarget(MotionRgba{here.r + 0.02f, here.g, here.b, 1.0f}, MotionToken::SpringControl, turnUs, kAnimate);
        Require(color.Space() == MotionColorSpace::PremultipliedSrgb, "a near target takes sRGB");
        check(before, color, turnUs, "a retarget from OKLab into sRGB under another token keeps the color and its rate");
    }
    // A scalar under another token.
    {
        AnimatedFloat field(0.0f, MotionToken::SpringMicro);
        field.Retarget(100.0f, MotionToken::SpringMicro, startUs, kAnimate);
        const AnimatedFloat before = field;
        field.Retarget(40.0f, MotionToken::SpringSpatial, turnUs, kAnimate);
        const auto at = [](const AnimatedFloat& f, uint64_t us) { return f.Motion().SampleAt(us); };
        Require(std::fabs(at(before, turnUs).value - at(field, turnUs).value) <= 1e-4f, "a token change keeps the scalar's value");
        Require(std::fabs(at(before, turnUs).velocity - at(field, turnUs).velocity) <= 1e-3f * std::fabs(at(before, turnUs).velocity) + 1e-3f,
                "a token change keeps the scalar's velocity");
        Require(field.Motion().Token() == MotionToken::SpringSpatial, "and moves under the new token");
    }
    std::cout << "PASS a retargeted color keeps its value and rate across a change of space and of token\n";
}

// An equal target is no change: 0 invalidations, 0 measure invalidations, no request, and the field's motion untouched
// (bytes equal: its velocity kept), at rest and in flight, whatever token it names.
void TestAnimatedAssignmentNoOpMakesNoInvalidation()
{
    SwatchView scene(false);
    AnimatedSwatch& swatch = *scene.swatch;
    {
        const DxUi::Detail::WorkCounterScope work;
        Require(! swatch.SetFill(swatch.fill.Target()) && ! swatch.SetWidth(swatch.width.Target()), "an equal target at rest is no change");
        Require(work.Delta().frame.invalidations == 0u && work.Delta().layout.measureInvalidations == 0u, "no change: 0 invalidations");
        Require(! AnimationRequested(scene.view.GetAnimationRequest()), "and no request");
    }
    const D2D1_COLOR_F accent = D2D1::ColorF(0.0f, 0.47f, 0.83f, 1.0f);
    {
        const DxUi::Detail::WorkCounterScope work;
        Require(swatch.SetFill(accent) && swatch.SetWidth(30.0f), "a changed target is a change");
        std::cout << "  changed assignments: " << work.Delta().frame.invalidations << " invalidations" << std::endl;
        // Each changed assignment routes one paint; the host's own frame schedule adds its wake when the first request arrives
        // (an embedded view brings the application back), so the count is at least the two paints.
        Require(work.Delta().frame.invalidations >= 2u && work.Delta().layout.measureInvalidations == 0u, "each changed assignment routes a paint");
        Require(scene.view.GetAnimationRequest().kind == DxUi::EmbeddedAnimationRequest::Kind::Continuous, "a moving field asks for every frame");
    }
    for (size_t frame = 0u; frame < 4u; ++frame)
        scene.Frame(16u);
    Require(! swatch.fill.IsAtRest() && ! swatch.width.IsAtRest(), "both fields are in flight");
    const AnimatedColor fillBefore  = swatch.fill;
    const AnimatedFloat widthBefore = swatch.width;
    {
        const DxUi::Detail::WorkCounterScope work;
        Require(! swatch.SetFill(accent, MotionToken::SpringMicro) && ! swatch.SetWidth(30.0f, MotionToken::SpringSpatial),
                "an equal target in flight is no change");
        Require(work.Delta().frame.invalidations == 0u && work.Delta().layout.measureInvalidations == 0u, "in flight: 0 invalidations");
    }
    Require(SameBytes(fillBefore, swatch.fill) && SameBytes(widthBefore, swatch.width), "the motion in flight is untouched: its velocity is kept");
    scene.Host().CancelAnimation(swatch);
    std::cout << "PASS a no-op animated assignment makes 0 invalidations and keeps the motion\n";
}

// While a field moves, each frame routes Affects::Paint (one invalidation per frame for all of a control's fields) and
// never Layout; the field lands exactly on its target and afterwards the control is ticked 0 times and asks for nothing.
void TestAnimatedAssignmentRoutesPaintEachFrameNeverLayout()
{
    SwatchView scene(false);
    AnimatedSwatch& swatch   = *scene.swatch;
    const uint64_t revision  = swatch.GetMeasureRevision();
    const D2D1_COLOR_F white = D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f);
    Require(swatch.SetFill(white) && swatch.SetWidth(24.0f), "assign both fields");
    size_t movingFrames = 0u;
    for (size_t frame = 0u; frame < 200u && ! swatch.landed; ++frame)
    {
        const size_t ticks = swatch.ticks;
        const DxUi::Detail::WorkCounterScope work;
        scene.Frame(16u);
        Require(swatch.ticks == ticks + 1u, "a moving control is ticked once per frame");
        if (work.Delta().frame.invalidations != 1u)
            std::cout << "  frame " << frame << ": " << work.Delta().frame.invalidations << " invalidations" << std::endl;
        Require(work.Delta().frame.invalidations == 1u, "each frame routes one paint for both fields");
        Require(work.Delta().layout.measureInvalidations == 0u, "and never a layout");
        ++movingFrames;
    }
    Require(swatch.landed && movingFrames > 3u, "the fields move over several frames and land");
    Require(DxUi::AssignEquality::Same(swatch.fill.Value(scene.Host()), white) && swatch.width.Value(scene.Host()) == 24.0f,
            "they land exactly on their targets");
    Require(swatch.GetMeasureRevision() == revision, "the measure revision never moved");
    const DxUi::Detail::WorkCounterScope after;
    for (size_t frame = 0u; frame < 60u; ++frame)
        scene.Frame(16u);
    Require(swatch.ticksAfterLanding == 0u && after.Delta().frame.invalidations == 0u, "after landing: 0 ticks, 0 invalidations");
    Require(! AnimationRequested(scene.view.GetAnimationRequest()), "and nothing is requested");
    std::cout << "PASS an animated field routes paint each frame, never layout, and asks for nothing after it lands\n";
}

// Under reduced motion an animated assignment lands at once: exactly the target, one paint, no request, 0 ticks.
void TestAnimatedAssignmentLandsAtOnceUnderReducedMotion()
{
    SwatchView scene(true);
    AnimatedSwatch& swatch    = *scene.swatch;
    const D2D1_COLOR_F accent = D2D1::ColorF(0.0f, 0.47f, 0.83f, 1.0f);
    const DxUi::Detail::WorkCounterScope work;
    Require(swatch.SetFill(accent, MotionToken::SpringControl) && swatch.SetWidth(64.0f, MotionToken::SpringSpatial), "assign both fields");
    Require(swatch.fill.IsAtRest() && swatch.width.IsAtRest(), "both land at once");
    Require(DxUi::AssignEquality::Same(swatch.fill.Value(scene.Host()), accent) && swatch.width.Value(scene.Host()) == 64.0f, "exactly on their targets");
    std::cout << "  reduced-motion assignments: " << work.Delta().frame.invalidations << " invalidations" << std::endl;
    Require(work.Delta().frame.invalidations == 2u && work.Delta().layout.measureInvalidations == 0u, "one paint per assignment");
    Require(! AnimationRequested(scene.view.GetAnimationRequest()), "nothing is requested");
    for (size_t frame = 0u; frame < 40u; ++frame)
        scene.Frame(16u);
    Require(swatch.ticks == 0u, "0 ticks under reduced motion");
    std::cout << "PASS an animated assignment lands at once under reduced motion\n";
}
