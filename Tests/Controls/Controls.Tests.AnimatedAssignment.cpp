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
#include <limits>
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
using DxUi::Detail::MotionWake;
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

[[nodiscard]] bool SameRgba(const MotionRgba& left, const MotionRgba& right) noexcept
{
    return left.r == right.r && left.g == right.g && left.b == right.b && left.a == right.a;
}

[[nodiscard]] float Component(const MotionRgba& color, size_t index) noexcept
{
    return index == 0u ? color.r : index == 1u ? color.g : index == 2u ? color.b : color.a;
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

// ---- An independent OKLab reference -----------------------------------------------------------------------------------

struct Lab
{
    double l = 0.0;
    double a = 0.0;
    double b = 0.0;
};

// Ottosson's XYZ (D65, Y = 1 for white) to OKLab, with the M1 and M2 matrices as his article publishes them: a different
// path from the core's, which folds the sRGB matrix into its first one.
[[nodiscard]] Lab XyzToOkLab(double x, double y, double z) noexcept
{
    const double l = std::cbrt(0.8189330101 * x + 0.3618667424 * y - 0.1288597137 * z);
    const double m = std::cbrt(0.0329845436 * x + 0.9293118715 * y + 0.0361456387 * z);
    const double s = std::cbrt(0.0482003018 * x + 0.2643662691 * y + 0.6338517070 * z);
    return Lab{0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s,
               1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
               0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s};
}

// sRGB (IEC 61966-2-1: its transfer function and its D65 matrix) through XYZ.
[[nodiscard]] Lab SrgbReference(double r, double g, double b) noexcept
{
    const auto linear = [](double c) noexcept { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); };
    const double red = linear(r), green = linear(g), blue = linear(b);
    return XyzToOkLab(0.4124564 * red + 0.3575761 * green + 0.1804375 * blue,
                      0.2126729 * red + 0.7151522 * green + 0.0721750 * blue,
                      0.0193339 * red + 0.1191920 * green + 0.9503041 * blue);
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
    DxUi::Panel* root      = nullptr;
    AnimatedSwatch* swatch = nullptr;
    uint64_t nowMs         = 50'000u;

    SwatchView(const SwatchView&)            = delete;
    SwatchView& operator=(const SwatchView&) = delete;
    SwatchView(SwatchView&&)                 = delete;
    SwatchView& operator=(SwatchView&&)      = delete;
    ~SwatchView()                            = default;
    explicit SwatchView(bool reducedMotion, uint64_t startMs = 50'000u) : nowMs(startMs)
    {
        RequireSucceeded(gpu.Create(), "create the animated assignment WARP device");
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        RequireSucceeded(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "share the animated assignment graphics");
        RequireSucceeded(view.Attach(graphics, StoppedTestClock()), "attach the animated assignment view");
        DxUi::ThemePalette theme = MakeAnimatedTestThemePalette(false);
        theme.reducedMotion      = reducedMotion;
        view.Controls().SetTheme(theme);
        auto panel = std::make_unique<DxUi::Panel>();
        root       = panel.get();
        swatch     = panel->AddChild<AnimatedSwatch>();
        swatch->SetBounds(D2D1::RectF(0.0f, 0.0f, 40.0f, 40.0f));
        view.Controls().SetRoot(std::move(panel));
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
    void SetReducedMotion(bool reduced)
    {
        DxUi::ThemePalette theme = MakeAnimatedTestThemePalette(false);
        theme.reducedMotion      = reduced;
        view.Controls().SetTheme(theme);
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
[[nodiscard]] bool SameBytes(const MotionColor& left, const MotionColor& right) noexcept
{
    return std::memcmp(&left, &right, sizeof(MotionColor)) == 0;
}

// The premultiplied check of a fade between transparent and `color`: every channel is the color times the alpha, and the
// brush composites exactly that. Returns whether the sample is partly transparent.
bool CheckPremultiplied(const MotionColor& motion, const MotionRgba& color, uint64_t atUs, const char* what)
{
    MotionRgba channels{};
    MotionRgba velocity{};
    motion.SampleChannels(atUs, channels, velocity);
    const MotionRgba brush = motion.SampleAt(atUs);
    const float alpha      = std::clamp(channels.a, 0.0f, 1.0f);
    Require(std::fabs(channels.r - color.r * channels.a) <= 1e-6f && std::fabs(channels.g - color.g * channels.a) <= 1e-6f &&
                std::fabs(channels.b - color.b * channels.a) <= 1e-6f,
            what);
    if (channels.a > 0.0f)
    {
        // What the brush composites (its components times its alpha) is the opaque color times the alpha; the components
        // themselves are the opaque color's once the alpha is visible. (At an alpha of 1e-3 the float rounding of the
        // channels, about 6e-8, is a 1e-4 relative error in a component that contributes 1e-3 of it: invisible.)
        Require(std::fabs(brush.r - color.r) * alpha <= 2e-6f && std::fabs(brush.g - color.g) * alpha <= 2e-6f &&
                    std::fabs(brush.b - color.b) * alpha <= 2e-6f && std::fabs(brush.a - alpha) <= 1e-6f,
                what);
        if (alpha >= 0.05f)
            Require(std::fabs(brush.r - color.r) <= 1e-5f && std::fabs(brush.g - color.g) <= 1e-5f && std::fabs(brush.b - color.b) <= 1e-5f, what);
    }
    else
        Require(brush.r == 0.0f && brush.g == 0.0f && brush.b == 0.0f && brush.a == 0.0f, "at alpha 0 the brush is transparent black");
    return channels.a > 0.01f && channels.a < 0.99f;
}

// The brush color and its rate of change are continuous at a retarget: `before` is the motion as it was, `after` retargeted
// at atUs.
void CheckContinuous(const MotionColor& before, const MotionColor& after, uint64_t atUs, const char* what)
{
    constexpr uint64_t kDeltaUs = 100u;
    const MotionRgba left0      = before.SampleAt(atUs - kDeltaUs);
    const MotionRgba left1      = before.SampleAt(atUs);
    const MotionRgba right0     = after.SampleAt(atUs);
    const MotionRgba right1     = after.SampleAt(atUs + kDeltaUs);
    const float seconds         = static_cast<float>(kDeltaUs) / 1'000'000.0f;
    float speed                 = 0.0f;
    for (size_t channel = 0u; channel < 4u; ++channel)
    {
        Require(std::fabs(Component(left1, channel) - Component(right0, channel)) <= 2e-4f, what);
        const float leftRate  = (Component(left1, channel) - Component(left0, channel)) / seconds;
        const float rightRate = (Component(right1, channel) - Component(right0, channel)) / seconds;
        speed                 = (std::max)(speed, std::fabs(leftRate));
        const float tolerance = 0.05f + 0.03f * (std::max)(std::fabs(leftRate), std::fabs(rightRate));
        if (std::fabs(leftRate - rightRate) > tolerance)
            std::cerr << what << ": channel " << channel << " rate " << leftRate << " before, " << rightRate << " after\n";
        Require(std::fabs(leftRate - rightRate) <= tolerance, what);
    }
    Require(speed > 0.1f, "the color was moving when it was retargeted");
}
} // namespace

// Every animated color pair of the W5.4 table (the one list, GetAnimatedColorPairs, which W5.4 extends as it converts the
// rows), in Light, Dark and High Contrast: deltaE_OK between the sRGB-lerp midpoint and the OKLab midpoint, and the space an
// animated color takes for the pair from rest, which must be OKLab exactly for the pairs above motion.color.
// perceptualThreshold. The conversion is first checked against Ottosson's published table and an independent path.
void TestAnimatedColorPairsTakeThePerceptualPathAboveThreshold()
{
    // The reference path reproduces Ottosson's table of XYZ and OKLab pairs (rounded there to three decimals).
    struct Row
    {
        double x, y, z, l, a, b;
    };
    constexpr std::array<Row, 4> table{Row{0.950, 1.000, 1.089, 1.000, 0.000, 0.000},
                                       Row{1.000, 0.000, 0.000, 0.450, 1.236, -0.019},
                                       Row{0.000, 1.000, 0.000, 0.922, -0.671, 0.263},
                                       Row{0.000, 0.000, 1.000, 0.153, -1.415, -0.449}};
    for (const Row& row : table)
    {
        const Lab lab = XyzToOkLab(row.x, row.y, row.z);
        Require(std::fabs(lab.l - row.l) <= 6e-4 && std::fabs(lab.a - row.a) <= 6e-4 && std::fabs(lab.b - row.b) <= 6e-4,
                "the reference path reproduces Ottosson's published table");
    }
    // The core matches the reference for the sRGB primaries, white, a grey and a mid color: every column of its matrices.
    constexpr std::array<std::array<float, 3>, 6> colors{
        std::array{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, {0.5f, 0.5f, 0.5f}, {0.25f, 0.6f, 0.8f}};
    for (const auto& color : colors)
    {
        const OkLab core = DxUi::Detail::SrgbToOkLab(color[0], color[1], color[2]);
        const Lab ref    = SrgbReference(color[0], color[1], color[2]);
        if (std::fabs(core.l - ref.l) > 1e-3 || std::fabs(core.a - ref.a) > 1e-3 || std::fabs(core.b - ref.b) > 1e-3)
            std::cerr << "OKLab of (" << color[0] << ", " << color[1] << ", " << color[2] << "): core " << core.l << ' ' << core.a << ' ' << core.b
                      << ", reference " << ref.l << ' ' << ref.a << ' ' << ref.b << '\n';
        Require(std::fabs(core.l - ref.l) <= 1e-3 && std::fabs(core.a - ref.a) <= 1e-3 && std::fabs(core.b - ref.b) <= 1e-3,
                "the core's OKLab matches the reference");
    }
    // And the published OKLab of red (MDN's oklab() page: oklab(0.627966 0.22488 0.125859)).
    const OkLab red = DxUi::Detail::SrgbToOkLab(1.0f, 0.0f, 0.0f);
    Require(std::fabs(red.l - 0.627966f) < 2e-4f && std::fabs(red.a - 0.22488f) < 2e-4f && std::fabs(red.b - 0.125859f) < 2e-4f, "OKLab of sRGB red");
    const MotionRgba back = DxUi::Detail::OkLabToSrgb(red, 1.0f);
    Require(std::fabs(back.r - 1.0f) < 1e-4f && back.g < 1e-4f && back.b < 1e-4f, "OKLab round-trips sRGB red");

    const auto pairs = DxUi::Detail::GetAnimatedColorPairs();
    Require(pairs.size() == 40u, "the registry lists the W5.4 table's 40 animated colors");
    const auto listed = [&](std::string_view control, std::string_view change)
    {
        for (const auto& pair : pairs)
            if (control == pair.control && change == pair.change)
                return true;
        return false;
    };
    Require(listed("Toggle", "track fill and border") && listed("Checkbox", "indicator fill") && listed("MenuPopup", "row highlight") &&
                listed("MenuBar", "item highlight") && listed("Splitter, NumericStepper, ColorSwatch, TagPicker, ColorPicker", "hover, press, selection"),
            "the W5.4 rows are listed");

    size_t perceptual = 0u;
    size_t measured   = 0u;
    size_t unchanged  = 0u;
    std::cout << std::fixed << std::setprecision(4);
    for (const NamedTheme& theme : GateThemes())
    {
        for (const auto& pair : pairs)
        {
            Require(pair.resolve != nullptr, "every pair resolves its colors");
            const MotionRgba from = Rgba(pair.resolve(theme.palette, false));
            const MotionRgba to   = Rgba(pair.resolve(theme.palette, true));
            // The two midpoints, premultiplied as the brush colors are composed, measured in OKLab by the reference path.
            const float alpha = 0.5f * (from.a + to.a);
            double difference = 0.0;
            if (alpha > 0.0f)
            {
                const MotionRgba srgbMid = DxUi::Detail::InterpolateMotionColor(from, to, 0.5f, MotionColorSpace::PremultipliedSrgb);
                const Lab a              = SrgbReference(from.r, from.g, from.b);
                const Lab b              = SrgbReference(to.r, to.g, to.b);
                const Lab perceptualMid{
                    (a.l * from.a + b.l * to.a) / (2.0 * alpha), (a.a * from.a + b.a * to.a) / (2.0 * alpha), (a.b * from.a + b.b * to.a) / (2.0 * alpha)};
                const Lab mid = SrgbReference(srgbMid.r, srgbMid.g, srgbMid.b);
                difference    = std::sqrt((mid.l - perceptualMid.l) * (mid.l - perceptualMid.l) + (mid.a - perceptualMid.a) * (mid.a - perceptualMid.a) +
                                          (mid.b - perceptualMid.b) * (mid.b - perceptualMid.b));
            }
            Require(std::fabs(difference - DxUi::Detail::MotionColorMidpointDifference(from, to)) < 5e-4, "the core measures the same difference");
            // No pair sits so close to the threshold that the two measurements could disagree on its side.
            Require(std::fabs(difference - DxUi::Detail::kMotionColorPerceptualThreshold) > 5e-4, "no pair sits on the threshold");
            const bool above = difference > DxUi::Detail::kMotionColorPerceptualThreshold;
            // The path an animated color takes for this pair: from `from` at rest, assigned `to`. Only a pair whose two colors
            // are the same stays at rest; every other one moves, in the space its difference says.
            MotionColor color(from, pair.token);
            color.Retarget(to, pair.token, Ms(1'000u), kAnimate);
            if (SameRgba(from, to))
            {
                Require(color.IsAtRest(), "a pair of equal colors does not move");
                ++unchanged;
            }
            else
            {
                Require(! color.IsAtRest(), "a pair of different colors moves");
                Require((color.Space() == MotionColorSpace::PremultipliedOkLab) == above, "a pair above the threshold moves in OKLab, one below it in sRGB");
            }
            ++measured;
            perceptual += above ? 1u : 0u;
            std::cout << "  " << theme.name << " | " << pair.control << " | " << pair.change << " | " << pair.field << " | dE_OK " << difference << " | "
                      << (SameRgba(from, to) ? "no change" : (above ? "OKLab" : "sRGB")) << '\n';
        }
    }
    std::cout << std::defaultfloat;
    Require(measured == pairs.size() * 4u, "every pair is measured in every theme");
    Require(perceptual > 0u && unchanged < measured / 4u, "some pairs take the perceptual path, and most pairs change");
    std::cout << "PASS " << perceptual << " of " << measured << " animated color pairs take the perceptual path, " << unchanged << " do not change\n";
}

// Transparent to opaque (and back) under every token kind, from rest, retargeted in flight and retargeted next to alpha 0:
// each sample's premultiplied channels are exactly the opaque color times the alpha, so the brush color is the opaque color
// all along and no dark fringe appears; the straight lerp BlendColor does is shown darkening for contrast.
void TestAnimatedColorTransparentToOpaqueHasNoDarkFringe()
{
    const std::array<MotionRgba, 3> opaque{MotionRgba{1.0f, 1.0f, 1.0f, 1.0f}, MotionRgba{0.0f, 0.47f, 0.83f, 1.0f}, MotionRgba{0.93f, 0.18f, 0.05f, 1.0f}};
    const std::array<MotionToken, 4> tokens{MotionToken::SpringMicro, MotionToken::SpringControl, MotionToken::SpringSpatial, MotionToken::CurveFade};
    const D2D1_COLOR_F straight = DxUi::BlendColor(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f), D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f), 0.5f);
    Require(straight.r == 0.5f && straight.a == 0.5f, "a straight lerp from transparent black darkens white to grey at half alpha (the fringe)");
    const MotionRgba transparent{0.0f, 0.0f, 0.0f, 0.0f};
    // The schedules: (instant in ms after the start, toward the color or toward transparent); the first entry starts from rest.
    struct Turn
    {
        uint64_t atMs;
        bool toColor;
    };
    const std::array<std::array<Turn, 3>, 4> schedules{std::array{Turn{0u, true}, Turn{1'000'000u, true}, Turn{1'000'000u, true}},
                                                       std::array{Turn{0u, false}, Turn{1'000'000u, true}, Turn{1'000'000u, true}},
                                                       std::array{Turn{0u, true}, Turn{40u, false}, Turn{90u, true}},
                                                       std::array{Turn{0u, true}, Turn{2u, false}, Turn{6u, true}}};
    size_t samples = 0u;
    size_t partial = 0u; // samples strictly between transparent and opaque
    for (const MotionRgba& color : opaque)
    {
        for (const MotionToken token : tokens)
        {
            for (const auto& schedule : schedules)
            {
                MotionColor motion(schedule[0].toColor ? transparent : color, token);
                const uint64_t startUs = Ms(5'000u);
                size_t turn            = 0u;
                for (uint64_t atUs = startUs; atUs <= startUs + Ms(1'200u); atUs += 1'000u)
                {
                    while (turn < schedule.size() && atUs == startUs + Ms(schedule[turn].atMs))
                    {
                        motion.Retarget(schedule[turn].toColor ? color : transparent, token, atUs, kAnimate);
                        Require(! motion.IsAtRest() && motion.Space() == MotionColorSpace::PremultipliedSrgb, "a fade moves in premultiplied sRGB");
                        ++turn;
                    }
                    partial += CheckPremultiplied(motion, color, atUs, "every sample is the opaque color times its alpha: no dark fringe") ? 1u : 0u;
                    ++samples;
                    static_cast<void>(motion.Advance(atUs, kAnimate));
                }
                Require(motion.IsAtRest(), "the fade lands");
                const MotionRgba goal = schedule[turn - 1u].toColor ? color : transparent;
                Require(SameRgba(motion.SampleAt(startUs + Ms(1'200u)), goal), "it rests exactly on its target");
            }
        }
    }
    Require(partial > samples / 10u, "the fades pass through partial alpha: the check is not vacuous");
    std::cout << "PASS transparent to opaque and back, retargeted in flight and next to alpha 0: " << samples
              << " samples, every one exactly premultiplied, no dark fringe\n";
}

// A color retargeted in mid-flight keeps the space it moves in and keeps its brush color and rate of change continuous:
// opaque and translucent colors, springs and timed curves, a token change either way; two retargets in the same instant
// give what the last one alone gives.
void TestAnimatedColorRetargetKeepsItsSpaceAndVelocity()
{
    const MotionRgba grey{0.5f, 0.5f, 0.5f, 1.0f};
    const MotionRgba warmGrey{0.56f, 0.5f, 0.44f, 1.0f};
    const MotionRgba blue{0.0f, 0.0f, 1.0f, 1.0f};
    const uint64_t startUs = Ms(2'000u);
    const uint64_t turnUs  = startUs + Ms(60u);
    const auto turned      = [&](const MotionRgba& from,
                                 const MotionRgba& first,
                                 MotionToken firstToken,
                                 const MotionRgba& second,
                                 MotionToken secondToken,
                                 MotionColorSpace space,
                                 const char* what)
    {
        MotionColor color(from, firstToken);
        color.Retarget(first, firstToken, startUs, kAnimate);
        Require(color.Space() == space, "the pair takes the expected space from rest");
        const MotionColor before = color;
        color.Retarget(second, secondToken, turnUs, kAnimate);
        Require(color.Space() == space, "a color in flight keeps its space");
        CheckContinuous(before, color, turnUs, what);
        return color;
    };
    // Springs, within each space, whatever the new pair would choose from rest.
    static_cast<void>(turned(grey,
                             warmGrey,
                             MotionToken::SpringControl,
                             MotionRgba{0.45f, 0.5f, 0.55f, 1.0f},
                             MotionToken::SpringControl,
                             MotionColorSpace::PremultipliedSrgb,
                             "a retarget within sRGB keeps the color and its rate"));
    static_cast<void>(turned(grey,
                             warmGrey,
                             MotionToken::SpringControl,
                             blue,
                             MotionToken::SpringControl,
                             MotionColorSpace::PremultipliedSrgb,
                             "a near pair turned toward a far color stays in sRGB, continuous"));
    {
        MotionColor color(grey, MotionToken::SpringMicro);
        color.Retarget(blue, MotionToken::SpringMicro, startUs, kAnimate);
        Require(color.Space() == MotionColorSpace::PremultipliedOkLab, "grey to blue is perceptual");
        const MotionColor before = color;
        const MotionRgba here    = color.SampleAt(turnUs);
        color.Retarget(MotionRgba{here.r + 0.02f, here.g, here.b, 1.0f}, MotionToken::SpringControl, turnUs, kAnimate);
        Require(color.Space() == MotionColorSpace::PremultipliedOkLab, "turned toward a near color under another token it stays in OKLab");
        CheckContinuous(before, color, turnUs, "a retarget within OKLab under another token keeps the color and its rate");
    }
    // Translucent colors.
    static_cast<void>(turned(MotionRgba{0.2f, 0.4f, 0.6f, 0.5f},
                             MotionRgba{0.9f, 0.3f, 0.1f, 0.8f},
                             MotionToken::SpringControl,
                             MotionRgba{0.1f, 0.8f, 0.3f, 0.3f},
                             MotionToken::SpringSpatial,
                             DxUi::Detail::ChooseMotionColorSpace(MotionRgba{0.2f, 0.4f, 0.6f, 0.5f}, MotionRgba{0.9f, 0.3f, 0.1f, 0.8f}),
                             "a translucent color keeps its color and rate at a retarget"));
    // Timed curves: a fade turned further along its way (the Hermite limit does not bite), a fade handed to a spring, a
    // spring handed to a page curve.
    static_cast<void>(turned(grey,
                             MotionRgba{0.6f, 0.55f, 0.5f, 1.0f},
                             MotionToken::CurveFade,
                             MotionRgba{1.0f, 0.75f, 0.5f, 1.0f},
                             MotionToken::CurveFade,
                             MotionColorSpace::PremultipliedSrgb,
                             "a timed retarget keeps the color and its rate"));
    static_cast<void>(turned(grey,
                             MotionRgba{0.6f, 0.55f, 0.5f, 1.0f},
                             MotionToken::CurvePage,
                             MotionRgba{1.0f, 0.75f, 0.5f, 1.0f},
                             MotionToken::SpringMicro,
                             MotionColorSpace::PremultipliedSrgb,
                             "a timed curve handed to a spring keeps the color and its rate"));
    static_cast<void>(turned(MotionRgba{0.2f, 0.4f, 0.6f, 0.6f},
                             MotionRgba{0.25f, 0.45f, 0.6f, 0.9f},
                             MotionToken::SpringControl,
                             MotionRgba{0.6f, 0.65f, 0.6f, 1.0f},
                             MotionToken::CurvePage,
                             MotionColorSpace::PremultipliedSrgb,
                             "a translucent spring handed to a timed curve keeps the color and its rate"));
    // Two retargets in the same instant: a fade then a spring gives what the spring alone gives.
    {
        MotionColor once(grey, MotionToken::SpringControl);
        once.Retarget(blue, MotionToken::SpringControl, startUs, kAnimate);
        MotionColor twice = once;
        once.Retarget(warmGrey, MotionToken::SpringMicro, turnUs, kAnimate);
        twice.Retarget(MotionRgba{0.9f, 0.1f, 0.1f, 1.0f}, MotionToken::CurveFade, turnUs, kAnimate);
        twice.Retarget(warmGrey, MotionToken::SpringMicro, turnUs, kAnimate);
        for (uint64_t atUs = turnUs; atUs < turnUs + Ms(600u); atUs += 7'000u)
            Require(SameRgba(once.SampleAt(atUs), twice.SampleAt(atUs)), "two retargets in one instant give what the last alone gives");
        Require(once.SettleUs() == twice.SettleUs(), "and land at the same instant");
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
    std::cout << "PASS a retargeted color keeps its space, its value and its rate; same-instant retargets are idempotent\n";
}

// A color at rest retargeted to its own target is untouched: no motion of rounding size, no change of space, even after it
// landed in OKLab.
void TestAnimatedColorAtRestIgnoresItsOwnTarget()
{
    const MotionRgba grey{0.95f, 0.95f, 0.95f, 1.0f};
    const MotionRgba accent{0.0f, 0.47f, 0.83f, 1.0f};
    MotionColor color(grey, MotionToken::SpringMicro);
    color.Retarget(accent, MotionToken::SpringMicro, Ms(1'000u), kAnimate);
    Require(color.Space() == MotionColorSpace::PremultipliedOkLab, "grey to accent is perceptual");
    static_cast<void>(color.Advance(Ms(5'000u), kAnimate));
    Require(color.IsAtRest() && SameRgba(color.SampleAt(Ms(5'000u)), accent), "it lands exactly");
    const MotionColor landed = color;
    for (const MotionToken token : {MotionToken::SpringMicro, MotionToken::SpringControl, MotionToken::CurveFade})
    {
        color.Retarget(accent, token, Ms(6'000u), kAnimate);
        Require(SameBytes(landed, color), "a retarget at rest to its own target changes nothing");
    }
    std::cout << "PASS a color at rest ignores its own target\n";
}

// A looping or steps token runs the four channels together: retargeted while it moves, every channel starts the curve from
// where it is with no velocity, so the color loops or steps as a whole and never lands; a steps curve waits for its jumps.
void TestAnimatedColorLoopsAndStepsAsAWhole()
{
    const MotionRgba grey{0.5f, 0.5f, 0.5f, 1.0f};
    const MotionRgba blue{0.0f, 0.0f, 1.0f, 1.0f};
    const MotionRgba red{0.9f, 0.1f, 0.1f, 0.8f};
    for (const MotionToken token : {MotionToken::CurveLoop, MotionToken::CurveBlink})
    {
        for (const bool fromRest : {false, true})
        {
            MotionColor color(grey, MotionToken::SpringControl);
            uint64_t turnUs = Ms(1'000u);
            if (! fromRest)
            {
                color.Retarget(blue, MotionToken::SpringControl, Ms(1'000u), kAnimate);
                turnUs = Ms(1'080u); // moving, with velocity on every channel
            }
            MotionRgba start{};
            MotionRgba velocity{};
            color.SampleChannels(turnUs, start, velocity);
            color.Retarget(red, token, turnUs, kAnimate);
            if (fromRest)
                start = DxUi::Detail::ToMotionChannels(grey, color.Space()); // from rest the space is chosen at the retarget
            Require(color.SettleUs() == (std::numeric_limits<uint64_t>::max)(), "a looping color never lands");
            const MotionRgba goal = DxUi::Detail::ToMotionChannels(red, color.Space());
            bool jumped           = false;
            for (uint64_t atUs = turnUs; atUs <= turnUs + Ms(5'000u); atUs += 9'000u)
            {
                Require(color.Advance(atUs, kAnimate), "it keeps moving");
                MotionRgba channels{};
                color.SampleChannels(atUs, channels, velocity);
                // Every channel is at the same fraction of the way from where it started to its goal.
                float fraction = std::numeric_limits<float>::quiet_NaN();
                for (size_t index = 0u; index < 4u; ++index)
                {
                    const float span = Component(goal, index) - Component(start, index);
                    if (std::fabs(span) < 1e-3f)
                        continue;
                    const float own = (Component(channels, index) - Component(start, index)) / span;
                    if (std::isnan(fraction))
                        fraction = own;
                    Require(std::fabs(own - fraction) <= 1e-4f, "the channels run the curve together");
                }
                if (token == MotionToken::CurveBlink)
                {
                    Require(std::fabs(fraction) <= 1e-4f || std::fabs(fraction - 1.0f) <= 1e-4f, "a steps color is at one end or the other");
                    jumped                = jumped || std::fabs(fraction - 1.0f) <= 1e-4f;
                    const MotionWake wake = color.NextWake(atUs);
                    Require(wake.kind == MotionWake::Kind::Deadline && wake.dueUs > atUs, "a steps color waits for its next jump");
                }
            }
            Require(token != MotionToken::CurveBlink || jumped, "the steps color jumped");
        }
    }
    std::cout << "PASS a looping or steps token moves the color as a whole\n";
}

// The target is always finite: a non-finite target changes nothing at rest and lands a moving color on its last finite
// target; the same for a scalar.
void TestAnimatedColorIgnoresNonFiniteTargets()
{
    const float nan      = std::numeric_limits<float>::quiet_NaN();
    const float infinity = std::numeric_limits<float>::infinity();
    const MotionRgba grey{0.5f, 0.5f, 0.5f, 1.0f};
    const MotionRgba blue{0.0f, 0.0f, 1.0f, 1.0f};
    for (const MotionRgba& bad : {MotionRgba{nan, 0.0f, 0.0f, 1.0f}, MotionRgba{0.0f, infinity, 0.0f, 1.0f}, MotionRgba{0.0f, 0.0f, 0.0f, -infinity}})
    {
        MotionColor color(grey, MotionToken::SpringControl);
        const MotionColor rest = color;
        color.Retarget(bad, MotionToken::SpringControl, Ms(1'000u), kAnimate);
        Require(SameBytes(rest, color), "at rest a non-finite target changes nothing");
        color.Snap(bad);
        Require(SameBytes(rest, color), "nor does a non-finite snap");
        color.Retarget(blue, MotionToken::SpringControl, Ms(1'000u), kAnimate);
        Require(! color.IsAtRest(), "moving");
        color.Retarget(bad, MotionToken::SpringControl, Ms(1'050u), kAnimate);
        Require(color.IsAtRest() && SameRgba(color.Target(), blue) && SameRgba(color.SampleAt(Ms(1'050u)), blue),
                "in flight a non-finite target lands the color on its last finite target");
        Require(DxUi::Detail::IsFiniteColor(color.SampleAt(Ms(1'060u))), "the brush never sees a non-finite component");
    }
    MotionColor born(MotionRgba{nan, 0.0f, 0.0f, 1.0f}, MotionToken::SpringControl);
    Require(DxUi::Detail::IsFiniteColor(born.Target()), "a color made from a non-finite value starts finite");
    std::cout << "PASS a non-finite color target never reaches the brush\n";
}

// StateAnimatedMotion folds the fields into a stated class's StateMotion (settle ticks rounded up, a loop flagged, the latest
// kept); RequestWake rounds a deadline up to the host's millisecond.
void TestAnimatedMotionStateFoldsTheFields()
{
    AnimatedFloat rest(1.0f, MotionToken::SpringControl);
    AnimatedFloat spring(0.0f, MotionToken::SpringControl);
    AnimatedColor fade(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f), MotionToken::CurveFade);
    AnimatedColor loop(D2D1::ColorF(0.5f, 0.5f, 0.5f, 1.0f), MotionToken::CurveLoop);
    const uint64_t nowUs = Ms(10'000u) + 300u; // not on a millisecond
    spring.Retarget(50.0f, MotionToken::SpringControl, nowUs, kAnimate);
    fade.Retarget(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f), MotionToken::CurveFade, nowUs, kAnimate);
    {
        bool looping          = false;
        uint64_t settleTickMs = 7u;
        DxUi::Detail::StateAnimatedMotion(looping, settleTickMs, rest);
        Require(! looping && settleTickMs == 7u, "a field at rest adds nothing");
    }
    {
        bool looping          = false;
        uint64_t settleTickMs = 0u;
        DxUi::Detail::StateAnimatedMotion(looping, settleTickMs, rest, spring, fade);
        const uint64_t latestUs = (std::max)(spring.SettleUs(), fade.SettleUs());
        Require(! looping && settleTickMs == (latestUs + 999u) / 1'000u && settleTickMs * 1'000u >= latestUs, "the latest settle, rounded up");
        Require(fade.SettleUs() == nowUs + 140'000u, "a fade lands after its duration");
        uint64_t later = settleTickMs + 500u;
        DxUi::Detail::StateAnimatedMotion(looping, later, spring, fade);
        Require(later == settleTickMs + 500u, "a later settle the class states is kept");
    }
    {
        loop.Retarget(D2D1::ColorF(0.0f, 0.0f, 1.0f, 1.0f), MotionToken::CurveLoop, nowUs, kAnimate);
        bool looping          = false;
        uint64_t settleTickMs = 0u;
        DxUi::Detail::StateAnimatedMotion(looping, settleTickMs, spring, loop);
        Require(looping, "a looping field flags a loop");
    }
    // RequestWake rounds a deadline up to the host's millisecond, on a class that states no motion (a plain deadline).
    SwatchView scene(false);
    struct DeadlineField
    {
        uint64_t dueUs = 0u;
        [[nodiscard]] MotionWake NextWake(uint64_t) const noexcept
        {
            return MotionWake{MotionWake::Kind::Deadline, dueUs};
        }
        [[nodiscard]] bool IsAtRest() const noexcept
        {
            return false;
        }
        [[nodiscard]] uint64_t SettleUs() const noexcept
        {
            return dueUs;
        }
    };
    // Read on the host's own schedule (its tick clock), not through the embedded request, which reports a deadline only after
    // the application's next advance has set its baseline.
    const uint64_t baseTickMs = scene.Host().GetAnimationTickMs();
    for (const uint64_t extraUs : {0u, 1u, 999u})
    {
        const DeadlineField field{Ms(baseTickMs + 100u) + extraUs};
        Require(! DxUi::Detail::AnimatedAssignmentDetail::RequestWake(scene.Host(), *scene.swatch, Ms(baseTickMs), field), "a deadline is not a frame");
        const auto wake = scene.Host().DebugGetFrameScheduleWakeForTest();
        Require(wake.kind == 2u && wake.dueTickMs == baseTickMs + 100u + (extraUs == 0u ? 0u : 1u),
                "the deadline rounds up to the host's millisecond, never early");
        scene.Host().CancelAnimation(*scene.swatch);
    }
    std::cout << "PASS the fields fold into a stated class's motion; deadlines round up\n";
}

// An equal target is no change: 0 invalidations, 0 measure invalidations, no request at rest, and the field's motion
// untouched (bytes equal: its velocity kept) in flight, whatever token it names; in flight it asks for its wake again.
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
    // A field in flight whose request was dropped (the host forgot the control) asks again on an equal target, and routes
    // nothing beyond what the schedule's own wake costs.
    scene.Host().CancelAnimation(swatch);
    Require(! AnimationRequested(scene.view.GetAnimationRequest()), "the request is dropped");
    uint64_t baseline = 0u;
    {
        const DxUi::Detail::WorkCounterScope work;
        scene.Host().RequestAnimation(swatch);
        baseline = work.Delta().frame.invalidations;
    }
    scene.Host().CancelAnimation(swatch);
    {
        const DxUi::Detail::WorkCounterScope work;
        Require(! swatch.SetFill(accent), "an equal target in flight still returns false");
        Require(scene.view.GetAnimationRequest().kind == DxUi::EmbeddedAnimationRequest::Kind::Continuous, "and asks for its frames again");
        Require(work.Delta().frame.invalidations == baseline && work.Delta().layout.measureInvalidations == 0u, "routing nothing");
    }
    Require(SameBytes(fillBefore, swatch.fill), "the motion is still untouched");
    scene.Host().CancelAnimation(swatch);
    std::cout << "PASS a no-op animated assignment makes 0 invalidations, keeps the motion and asks for its wake again\n";
}

// While a field moves, each frame repaints the control once (one invalidation per frame for all of a control's fields) and
// never lays out; the field lands exactly on its target and afterwards the control is ticked 0 times and asks for nothing.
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
        Require(work.Delta().frame.invalidations == 1u, "each frame repaints once for both fields");
        Require(work.Delta().layout.measureInvalidations == 0u, "and never lays out");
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
    std::cout << "PASS an animated field repaints each frame, never lays out, and asks for nothing after it lands\n";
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

// Reduced motion turned on while fields move: the next tick lands them exactly, and the control is not ticked again.
void TestAnimatedAssignmentLandsWhenReducedMotionTurnsOn()
{
    SwatchView scene(false);
    AnimatedSwatch& swatch    = *scene.swatch;
    const D2D1_COLOR_F accent = D2D1::ColorF(0.0f, 0.47f, 0.83f, 1.0f);
    Require(swatch.SetFill(accent) && swatch.SetWidth(64.0f, MotionToken::SpringSpatial), "assign both fields");
    for (size_t frame = 0u; frame < 3u; ++frame)
        scene.Frame(16u);
    Require(! swatch.landed, "in flight");
    scene.SetReducedMotion(true);
    scene.Frame(16u);
    Require(swatch.landed && DxUi::AssignEquality::Same(swatch.fill.Value(scene.Host()), accent) && swatch.width.Value(scene.Host()) == 64.0f,
            "the next tick lands both fields exactly");
    for (size_t frame = 0u; frame < 30u; ++frame)
        scene.Frame(16u);
    Require(swatch.ticksAfterLanding == 0u && ! AnimationRequested(scene.view.GetAnimationRequest()), "then 0 ticks and no request");
    std::cout << "PASS reduced motion turned on in flight lands the fields at the next tick\n";
}

// A non-finite target: at rest it changes nothing (false, no paint, no request); in flight the field lands once on its last
// finite target (true, one paint); for a color and a scalar.
void TestAnimatedAssignmentNonFiniteTarget()
{
    const float nan      = std::numeric_limits<float>::quiet_NaN();
    const float infinity = std::numeric_limits<float>::infinity();
    SwatchView scene(false);
    AnimatedSwatch& swatch    = *scene.swatch;
    const AnimatedColor fill  = swatch.fill;
    const AnimatedFloat width = swatch.width;
    {
        const DxUi::Detail::WorkCounterScope work;
        Require(! swatch.SetFill(D2D1::ColorF(nan, 0.0f, 0.0f, 1.0f)) && ! swatch.SetFill(D2D1::ColorF(0.0f, 0.0f, 0.0f, infinity)) && ! swatch.SetWidth(nan) &&
                    ! swatch.SetWidth(-infinity),
                "a non-finite target at rest is no change");
        Require(work.Delta().frame.invalidations == 0u && ! AnimationRequested(scene.view.GetAnimationRequest()), "no paint, no request");
        Require(SameBytes(fill, swatch.fill) && SameBytes(width, swatch.width), "the fields are untouched");
    }
    const D2D1_COLOR_F accent = D2D1::ColorF(0.0f, 0.47f, 0.83f, 1.0f);
    Require(swatch.SetFill(accent) && swatch.SetWidth(64.0f), "assign both fields");
    scene.Frame(16u);
    {
        const DxUi::Detail::WorkCounterScope work;
        Require(swatch.SetFill(D2D1::ColorF(nan, nan, nan, nan)) && swatch.SetWidth(infinity), "in flight a non-finite target lands the field");
        Require(work.Delta().frame.invalidations == 2u, "one paint each");
        Require(swatch.fill.IsAtRest() && swatch.width.IsAtRest(), "both at rest");
        Require(DxUi::AssignEquality::Same(swatch.fill.Value(scene.Host()), accent) && swatch.width.Value(scene.Host()) == 64.0f,
                "on their last finite targets");
    }
    Require(! swatch.SetFill(D2D1::ColorF(nan, 0.0f, 0.0f, 1.0f)), "and once at rest, a non-finite target is no change again");
    std::cout << "PASS a non-finite animated assignment never reaches the brush\n";
}

// A steps token (curve.blink) on a control that states no motion waits for its jumps: one tick at each jump, the color
// entirely on one end or the other, never a frame in between.
void TestAnimatedAssignmentStepsTokenWaitsForItsJumps()
{
    SwatchView scene(false);
    AnimatedSwatch& swatch      = *scene.swatch;
    const D2D1_COLOR_F start    = swatch.fill.Target();
    const D2D1_COLOR_F accent   = D2D1::ColorF(0.0f, 0.47f, 0.83f, 1.0f);
    const uint64_t halfPeriodMs = 530u;
    const uint64_t assignedTick = scene.Host().GetAnimationTickMs();
    Require(swatch.SetFill(accent, MotionToken::CurveBlink), "assign a blinking color");
    // On the host's own schedule: one deadline at the first jump.
    auto wake = scene.Host().DebugGetFrameScheduleWakeForTest();
    Require(wake.kind == 2u && wake.dueTickMs == assignedTick + halfPeriodMs, "it asks for one tick at its first jump");
    // The view was idle: the application's next advance takes the baseline and reports the jump on its own clock.
    const size_t ticks                     = swatch.ticks;
    const uint64_t assignedAtMs            = scene.nowMs;
    DxUi::EmbeddedAnimationRequest request = scene.view.AdvanceAnimation(assignedAtMs);
    Require(request.kind == DxUi::EmbeddedAnimationRequest::Kind::Deadline && request.dueTickMs == assignedAtMs + halfPeriodMs && swatch.ticks == ticks,
            "the application is asked for that tick only");
    for (size_t frame = 0u; frame < 30u; ++frame)
        scene.Frame(16u);
    Require(swatch.ticks == ticks, "no tick before the jump");
    Require(DxUi::AssignEquality::Same(swatch.fill.Value(scene.Host()), start), "and the color holds its start");
    scene.nowMs = assignedAtMs + halfPeriodMs;
    request     = scene.view.AdvanceAnimation(scene.nowMs);
    Require(swatch.ticks == ticks + 1u, "one tick at the jump");
    Require(DxUi::AssignEquality::Same(swatch.fill.Value(scene.Host()), accent), "the color jumped as a whole");
    Require(request.kind == DxUi::EmbeddedAnimationRequest::Kind::Deadline && request.dueTickMs == assignedAtMs + 2u * halfPeriodMs,
            "then one tick at the next jump");
    scene.Host().CancelAnimation(swatch);
    std::cout << "PASS a steps token ticks at its jumps only\n";
}

// A field in flight on a control that leaves its host: LandAnimated lands it at once; left in flight, the first tick on its
// next host lands it when that host's clock is behind the motion's start, or continues it when it is ahead, and nothing
// stalls.
void TestAnimatedAssignmentSurvivesLeavingItsHost()
{
    const D2D1_COLOR_F white = D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f);
    // LandAnimated, as a control calls it when it leaves its host.
    {
        SwatchView scene(false);
        Require(scene.swatch->SetFill(white) && scene.swatch->SetWidth(80.0f), "assign both fields");
        scene.Frame(16u);
        std::unique_ptr<DxUi::Control> taken = scene.root->TakeChild(0u);
        auto* swatch                         = static_cast<AnimatedSwatch*>(taken.get());
        Require(swatch != nullptr && ! swatch->fill.IsAtRest(), "detached in flight");
        DxUi::Detail::LandAnimated(swatch->fill, swatch->width);
        Require(swatch->fill.IsAtRest() && swatch->width.IsAtRest(), "LandAnimated lands every field");
        Require(DxUi::AssignEquality::Same(swatch->fill.Target(), white) && swatch->width.Target() == 80.0f, "on its target");
    }
    // Left in flight and moved to a host whose clock is far behind: its first tick there lands it.
    {
        SwatchView ahead(false, 900'000u);
        SwatchView behind(false, 10'000u);
        // Both views read the same system clock: move the first one's animation clock far ahead.
        ahead.Host().DebugSetAnimationClockForTest(behind.Host().GetAnimationTickMs() + 900'000u);
        Require(ahead.Host().GetAnimationTickMs() >= behind.Host().GetAnimationTickMs() + 900'000u, "the first view's clock is ahead");
        Require(ahead.swatch->SetFill(white) && ahead.swatch->SetWidth(80.0f), "assign both fields");
        ahead.Frame(16u);
        std::unique_ptr<DxUi::Control> taken = ahead.root->TakeChild(0u);
        auto* swatch                         = static_cast<AnimatedSwatch*>(taken.get());
        Require(swatch != nullptr && ! swatch->fill.IsAtRest(), "detached in flight");
        Require(swatch->fill.StartsAfter(DxUi::Detail::AnimationClockUs(behind.Host().GetAnimationTickMs())),
                "its motion starts after the clock of the view it moves to");
        swatch->ticks = 0u;
        behind.Host().SetRoot(std::move(taken));
        RequireSucceeded(behind.view.Prepare(120u, 80u), "prepare the view the swatch moved to");
        // The idle view's first advance takes its baseline; the tick the move asked for comes with the next one at the latest.
        for (size_t frame = 0u; frame < 3u && swatch->ticks == 0u; ++frame)
            behind.Frame(16u);
        Require(swatch->ticks > 0u, "the moved swatch is ticked on its new view");
        Require(swatch->fill.IsAtRest() && swatch->width.IsAtRest(), "the first tick on a host whose clock is behind lands the fields");
        Require(DxUi::AssignEquality::Same(swatch->fill.Value(behind.Host()), white) && swatch->width.Value(behind.Host()) == 80.0f,
                "exactly on their targets");
        const size_t ticks = swatch->ticks;
        for (size_t frame = 0u; frame < 20u; ++frame)
            behind.Frame(16u);
        Require(swatch->ticks == ticks && ! AnimationRequested(behind.view.GetAnimationRequest()), "then nothing more");
        // A retarget there starts from where it rests, not from the old host's start.
        Require(swatch->SetFill(D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f)), "a new target");
        // (To the round trip of its space: white to black moves in OKLab.)
        const D2D1_COLOR_F from = swatch->fill.Value(behind.Host());
        Require(std::fabs(from.r - 1.0f) <= 1e-5f && std::fabs(from.g - 1.0f) <= 1e-5f && std::fabs(from.b - 1.0f) <= 1e-5f && from.a == 1.0f,
                "starts from the landed color");
        behind.Host().CancelAnimation(*swatch);
    }
    // Moved to a host whose clock is ahead: the motion continues there and lands.
    {
        SwatchView first(false, 10'000u);
        SwatchView later(false, 900'000u);
        later.Host().DebugSetAnimationClockForTest(first.Host().GetAnimationTickMs() + 900'000u);
        Require(first.swatch->SetFill(white), "assign the color");
        first.Frame(16u);
        std::unique_ptr<DxUi::Control> taken = first.root->TakeChild(0u);
        auto* swatch                         = static_cast<AnimatedSwatch*>(taken.get());
        Require(swatch != nullptr && ! swatch->fill.IsAtRest() && ! swatch->fill.StartsAfter(DxUi::Detail::AnimationClockUs(later.Host().GetAnimationTickMs())),
                "detached in flight, its motion started before the later view's clock");
        later.Host().SetRoot(std::move(taken));
        RequireSucceeded(later.view.Prepare(120u, 80u), "prepare the view the swatch moved to");
        for (size_t frame = 0u; frame < 3u && ! swatch->landed; ++frame)
            later.Frame(16u);
        Require(swatch->fill.IsAtRest() && DxUi::AssignEquality::Same(swatch->fill.Value(later.Host()), white), "it lands on the later host");
    }
    std::cout << "PASS an animated field never stalls when its control leaves its host\n";
}
