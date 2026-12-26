#include "Controls.Tests.AnimatedAssignment.h"

#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls/DxUi.AnimatedAssignment.h"
#include "Controls/DxUi.RetainedCaches.h"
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
    explicit SwatchView(bool reducedMotion, uint64_t startMs = 50'000u, DxUi::EmbeddedCallbacks callbacks = {}) : nowMs(startMs)
    {
        RequireSucceeded(gpu.Create(), "create the animated assignment WARP device");
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        RequireSucceeded(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "share the animated assignment graphics");
        RequireSucceeded(view.Attach(graphics, StoppedTestClock(callbacks)), "attach the animated assignment view");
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
        if (std::fabs(core.l - ref.l) > 2e-4 || std::fabs(core.a - ref.a) > 2e-4 || std::fabs(core.b - ref.b) > 2e-4)
            std::cerr << "OKLab of (" << color[0] << ", " << color[1] << ", " << color[2] << "): core " << core.l << ' ' << core.a << ' ' << core.b
                      << ", reference " << ref.l << ' ' << ref.a << ' ' << ref.b << '\n';
        Require(std::fabs(core.l - ref.l) <= 2e-4 && std::fabs(core.a - ref.a) <= 2e-4 && std::fabs(core.b - ref.b) <= 2e-4,
                "the core's OKLab matches the reference to 2e-4");
    }
    // And the OKLab of sRGB red through Ottosson's linear-sRGB matrices (his article's linear_srgb_to_oklab, evaluated in
    // double: 0.627955 0.224863 0.125846), which the core folds into its own; the XYZ reference path above gives a value
    // within 5e-5 of it, and MDN's oklab() page (0.627966 0.22488 0.125859) within 2e-5.
    const OkLab red  = DxUi::Detail::SrgbToOkLab(1.0f, 0.0f, 0.0f);
    const Lab redRef = SrgbReference(1.0, 0.0, 0.0);
    std::cout << std::setprecision(7) << "  OKLab of sRGB red: core " << red.l << ' ' << red.a << ' ' << red.b << ", XYZ reference " << redRef.l << ' '
              << redRef.a << ' ' << redRef.b << '\n'
              << std::defaultfloat;
    Require(std::fabs(red.l - 0.627955f) < 2e-6f && std::fabs(red.a - 0.224863f) < 2e-6f && std::fabs(red.b - 0.125846f) < 2e-6f,
            "the core's OKLab of sRGB red is Ottosson's");
    Require(std::fabs(redRef.l - 0.627955) < 5e-5 && std::fabs(redRef.a - 0.224863) < 5e-5 && std::fabs(redRef.b - 0.125846) < 5e-5,
            "the XYZ reference path agrees to 5e-5");
    const MotionRgba back = DxUi::Detail::OkLabToSrgb(red, 1.0f);
    Require(std::fabs(back.r - 1.0f) < 1e-4f && back.g < 1e-4f && back.b < 1e-4f, "OKLab round-trips sRGB red");

    const auto pairs = DxUi::Detail::GetAnimatedColorPairs();
    std::cout << "  the registry lists " << pairs.size() << " animated color pairs\n";
    Require(pairs.size() == 50u, "the registry lists the W5.4 table's 50 animated colors");
    const auto listed = [&](std::string_view control, std::string_view change)
    {
        for (const auto& pair : pairs)
            if (control == pair.control && change == pair.change)
                return true;
        return false;
    };
    const auto field = [&](std::string_view control, std::string_view name)
    {
        for (const auto& pair : pairs)
            if (control == pair.control && name == pair.field)
                return true;
        return false;
    };
    Require(listed("Toggle", "track fill and border") && listed("Checkbox", "indicator fill") && listed("MenuPopup", "row highlight") &&
                listed("MenuBar", "item highlight") && listed("Splitter, NumericStepper, ColorSwatch, TagPicker, ColorPicker", "hover, press, selection"),
            "the W5.4 rows are listed");
    // The rows the second review found missing: the Slider thumb's hover and press and its touch halo, the Toggle knob border,
    // the selected RadioButton's dot; and focus rings that appear by opacity are scalars, not pairs (only the primary Button's
    // ring, which changes color, is a pair).
    Require(field("Slider", "thumb (hover)") && field("Slider", "thumb (press)") && field("Slider", "touch halo") && field("Toggle", "knob border") &&
                field("RadioButton", "dot fill"),
            "the Slider thumb, its halo, the Toggle knob border and the RadioButton dot are listed");
    Require(! field("Button", "focus ring") && ! field("Toggle", "Toggle focus ring") && ! field("TextField", "focus ring") &&
                field("Button", "primary focus ring (hover)"),
            "opacity focus rings are scalars; the primary Button's color-changing ring is a pair");

    size_t perceptual = 0u;
    size_t measured   = 0u;
    size_t unchanged  = 0u;
    size_t undecided  = 0u;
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
            const float core = DxUi::Detail::MotionColorMidpointDifference(from, to);
            Require(std::fabs(difference - core) < 5e-4, "the core measures the same difference");
            // A pair so close to the threshold that the two measurements could disagree on its side takes the side the core
            // measures: this reference cannot tell it, and the two spaces show the same colors there. Such pairs stay rare.
            const bool onThreshold = std::fabs(difference - DxUi::Detail::kMotionColorPerceptualThreshold) <= 5e-4;
            const bool above       = (onThreshold ? static_cast<double>(core) : difference) > DxUi::Detail::kMotionColorPerceptualThreshold;
            undecided += onThreshold ? 1u : 0u;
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
                      << (SameRgba(from, to) ? "no change" : (above ? "OKLab" : "sRGB")) << (onThreshold ? " (on the threshold)" : "") << '\n';
        }
    }
    std::cout << std::defaultfloat;
    Require(measured == pairs.size() * 4u, "every pair is measured in every theme");
    Require(perceptual > 0u && unchanged < measured / 4u, "some pairs take the perceptual path, and most pairs change");
    Require(undecided * 50u < measured, "the reference decides the side of nearly every pair");
    std::cout << "PASS " << perceptual << " of " << measured << " animated color pairs take the perceptual path, " << unchanged << " do not change, "
              << undecided << " on the threshold\n";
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
        // A moving field that lands at 0 us (a host clock at 0) still states a settle tick: 0 would mean none.
        struct LandsAtZero
        {
            [[nodiscard]] bool IsAtRest() const noexcept
            {
                return false;
            }
            [[nodiscard]] uint64_t SettleUs() const noexcept
            {
                return 0u;
            }
        };
        bool looping          = false;
        uint64_t settleTickMs = 0u;
        DxUi::Detail::StateAnimatedMotion(looping, settleTickMs, LandsAtZero{});
        Require(! looping && settleTickMs == 1u, "a moving field landing at 0 us states settle tick 1");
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

// A color that starts from rest and is retargeted again in that instant starts from its rest color, its space chosen for
// (rest color, last target): grey to a near grey (sRGB alone) then to a far blue in one instant is exactly grey to blue
// (OKLab). A retarget at or after the landing instant, before an advance landed the color, lands it first and chooses the
// space again. The same for a scalar: past its landing instant it continues from its target at rest.
void TestAnimatedColorSameInstantAndPastSettleChooseTheSpaceAgain()
{
    const MotionRgba grey{0.5f, 0.5f, 0.5f, 1.0f};
    const MotionRgba warmGrey{0.56f, 0.5f, 0.44f, 1.0f};
    const MotionRgba blue{0.0f, 0.0f, 1.0f, 1.0f};
    const MotionRgba red{0.9f, 0.1f, 0.1f, 1.0f};
    const uint64_t startUs = Ms(2'000u);
    MotionColor alone(grey, MotionToken::SpringControl);
    alone.Retarget(blue, MotionToken::SpringControl, startUs, kAnimate);
    Require(alone.Space() == MotionColorSpace::PremultipliedOkLab, "grey to blue alone moves in OKLab");
    const auto same = [&](const MotionColor& left, const MotionColor& right, const char* what)
    {
        Require(left.Space() == right.Space() && left.SettleUs() == right.SettleUs(), what);
        for (uint64_t atUs = startUs; atUs <= startUs + Ms(1'200u); atUs += 3'000u)
            Require(SameRgba(left.SampleAt(atUs), right.SampleAt(atUs)), what);
    };
    {
        MotionColor twice(grey, MotionToken::SpringControl);
        twice.Retarget(warmGrey, MotionToken::SpringControl, startUs, kAnimate);
        Require(twice.Space() == MotionColorSpace::PremultipliedSrgb, "grey to a near grey alone moves in sRGB");
        twice.Retarget(blue, MotionToken::SpringControl, startUs, kAnimate);
        same(alone, twice, "grey to a near grey then to blue in one instant is grey to blue alone: its space, its path, its landing");
    }
    {
        MotionColor thrice(grey, MotionToken::SpringControl);
        thrice.Retarget(warmGrey, MotionToken::CurveFade, startUs, kAnimate);
        thrice.Retarget(red, MotionToken::CurveLoop, startUs, kAnimate);
        thrice.Retarget(blue, MotionToken::SpringControl, startUs, kAnimate);
        same(alone, thrice, "three changes of token and target in one instant give what the last alone gives");
    }
    {
        MotionColor back(grey, MotionToken::SpringControl);
        back.Retarget(warmGrey, MotionToken::SpringControl, startUs, kAnimate);
        back.Retarget(grey, MotionToken::SpringControl, startUs, kAnimate);
        Require(back.IsAtRest() && SameRgba(back.Target(), grey), "back to the rest color in the same instant is at rest");
    }
    // Past the landing instant, not yet advanced: lands first, then chooses the space for (blue, near blue) from rest.
    const MotionRgba nearBlue{0.02f, 0.02f, 1.0f, 1.0f};
    Require(DxUi::Detail::ChooseMotionColorSpace(blue, nearBlue) == MotionColorSpace::PremultipliedSrgb, "blue to a near blue from rest is sRGB");
    const uint64_t pastUs = alone.SettleUs() + Ms(5u);
    MotionColor late      = alone;
    late.Retarget(nearBlue, MotionToken::SpringControl, pastUs, kAnimate);
    MotionColor fromRest(blue, MotionToken::SpringControl);
    fromRest.Retarget(nearBlue, MotionToken::SpringControl, pastUs, kAnimate);
    Require(late.Space() == MotionColorSpace::PremultipliedSrgb && late.SettleUs() == fromRest.SettleUs(),
            "a retarget past the landing instant lands first and chooses the space again");
    for (uint64_t atUs = pastUs; atUs <= pastUs + Ms(800u); atUs += 3'000u)
        Require(SameRgba(late.SampleAt(atUs), fromRest.SampleAt(atUs)), "and moves as the landed color retargeted from rest");
    // A scalar past its landing instant continues from its target at rest.
    AnimatedFloat scalar(0.0f, MotionToken::SpringMicro);
    scalar.Retarget(100.0f, MotionToken::SpringMicro, startUs, kAnimate);
    const uint64_t scalarPastUs = scalar.SettleUs() + Ms(3u);
    scalar.Retarget(40.0f, MotionToken::SpringControl, scalarPastUs, kAnimate);
    AnimatedFloat scalarRest(100.0f, MotionToken::SpringMicro);
    scalarRest.Retarget(40.0f, MotionToken::SpringControl, scalarPastUs, kAnimate);
    Require(scalar.SettleUs() == scalarRest.SettleUs(), "a scalar past its landing instant lands first");
    for (uint64_t atUs = scalarPastUs; atUs <= scalarPastUs + Ms(800u); atUs += 3'000u)
        Require(scalar.Sample(atUs).value == scalarRest.Sample(atUs).value && scalar.Sample(atUs).velocity == scalarRest.Sample(atUs).velocity,
                "and moves as from rest at its target");
    std::cout << "PASS same-instant and past-settle color retargets choose the space again\n";
}

// The OKLab path keeps the color between its ends at any alpha: from an opaque color toward a nearly transparent one under
// curves from rest, every sample's four channels are the same fraction of the way, so the straight color is the
// alpha-weighted mix of the two ends with non-negative weights and its lightness never leaves them (no dark fringe). With a
// hue change in flight (a spring turned toward a third color) each channel is the same affine mix of the three colors'
// channels, as the specification states (weights may turn negative there).
void TestAnimatedColorOkLabHasNoDarkFringe()
{
    const MotionRgba from{0.95f, 0.85f, 0.1f, 1.0f}; // a yellow
    // The most transparent end, of a few, for which the pair from rest still moves in OKLab.
    MotionRgba to{};
    for (const float alpha : {0.02f, 0.05f, 0.1f, 0.2f, 0.3f, 0.5f})
    {
        const MotionRgba candidate{0.1f, 0.2f, 0.9f, alpha};
        if (DxUi::Detail::ChooseMotionColorSpace(from, candidate) == MotionColorSpace::PremultipliedOkLab)
        {
            to = candidate;
            break;
        }
    }
    std::cout << "  yellow to blue at alpha " << to.a << " moves in OKLab\n";
    Require(to.a > 0.0f && to.a <= 0.3f, "a pair toward a nearly transparent color moves in OKLab");
    const Lab fromLab = SrgbReference(from.r, from.g, from.b);
    const Lab toLab   = SrgbReference(to.r, to.g, to.b);
    size_t samples    = 0u;
    for (const MotionToken token : {MotionToken::CurveFade, MotionToken::CurvePage})
    {
        for (const bool towardTransparent : {true, false})
        {
            const MotionRgba start = towardTransparent ? from : to;
            const MotionRgba end   = towardTransparent ? to : from;
            MotionColor color(start, token);
            color.Retarget(end, token, Ms(1'000u), kAnimate);
            Require(color.Space() == MotionColorSpace::PremultipliedOkLab, "the pair moves in OKLab");
            const MotionRgba a = DxUi::Detail::ToMotionChannels(start, color.Space());
            const MotionRgba b = DxUi::Detail::ToMotionChannels(end, color.Space());
            for (uint64_t atUs = Ms(1'000u); atUs <= color.SettleUs(); atUs += 2'000u)
            {
                MotionRgba channels{};
                MotionRgba velocity{};
                color.SampleChannels(atUs, channels, velocity);
                const float p = (channels.a - a.a) / (b.a - a.a);
                for (size_t index = 0u; index < 3u; ++index)
                    Require(std::fabs(Component(channels, index) - (Component(a, index) + p * (Component(b, index) - Component(a, index)))) <= 2e-6f,
                            "every channel is at the same fraction of the way");
                Require(p >= -1e-6f && p <= 1.0f + 1e-6f, "a curve from rest keeps the weights non-negative");
                // The straight color's lightness lies between the ends' (the reference path, through the brush color).
                const MotionRgba brush = color.SampleAt(atUs);
                const Lab lab          = SrgbReference(std::clamp(brush.r, 0.0f, 1.0f), std::clamp(brush.g, 0.0f, 1.0f), std::clamp(brush.b, 0.0f, 1.0f));
                Require(lab.l >= (std::min)(fromLab.l, toLab.l) - 2e-3 && lab.l <= (std::max)(fromLab.l, toLab.l) + 2e-3, "no dark fringe in OKLab");
                ++samples;
            }
        }
    }
    // A hue change in flight: yellow toward blue under a spring, turned toward red; every channel is the same affine mix
    // c = from + u (blue - from) + w (red - from) of the three colors' channels (solved on alpha and one other channel, then
    // checked on the rest).
    {
        const MotionRgba opaqueBlue{0.1f, 0.2f, 0.9f, 0.6f};
        const MotionRgba redEnd{0.9f, 0.1f, 0.1f, 0.2f};
        MotionColor color(from, MotionToken::SpringControl);
        color.Retarget(opaqueBlue, MotionToken::SpringControl, Ms(1'000u), kAnimate);
        Require(color.Space() == MotionColorSpace::PremultipliedOkLab, "yellow to translucent blue moves in OKLab");
        color.Retarget(redEnd, MotionToken::SpringControl, Ms(1'060u), kAnimate);
        const MotionRgba c0 = DxUi::Detail::ToMotionChannels(from, color.Space());
        const MotionRgba c1 = DxUi::Detail::ToMotionChannels(opaqueBlue, color.Space());
        const MotionRgba c2 = DxUi::Detail::ToMotionChannels(redEnd, color.Space());
        double worst        = 0.0;
        for (uint64_t atUs = Ms(1'060u); atUs <= Ms(1'900u); atUs += 3'000u)
        {
            MotionRgba channels{};
            MotionRgba velocity{};
            color.SampleChannels(atUs, channels, velocity);
            // Solve u, w on channels 3 (alpha) and 0 (lightness times alpha).
            const double a11 = Component(c1, 3u) - Component(c0, 3u), a12 = Component(c2, 3u) - Component(c0, 3u);
            const double a21 = Component(c1, 0u) - Component(c0, 0u), a22 = Component(c2, 0u) - Component(c0, 0u);
            const double r1 = Component(channels, 3u) - Component(c0, 3u), r2 = Component(channels, 0u) - Component(c0, 0u);
            const double det = a11 * a22 - a12 * a21;
            Require(std::fabs(det) > 1e-3, "the three colors are independent on the two channels");
            const double u = (r1 * a22 - a12 * r2) / det;
            const double w = (a11 * r2 - r1 * a21) / det;
            for (size_t index = 1u; index < 3u; ++index)
            {
                const double mixed =
                    Component(c0, index) + u * (Component(c1, index) - Component(c0, index)) + w * (Component(c2, index) - Component(c0, index));
                worst = (std::max)(worst, std::fabs(mixed - Component(channels, index)));
            }
            ++samples;
        }
        std::cout << "  hue change in flight: largest distance from the three-color mix " << worst << '\n';
        Require(worst <= 1e-5, "with a hue change in flight every channel is the same mix of the three colors");
    }
    std::cout << "PASS " << samples << " OKLab samples near alpha 0 and through a hue change keep their proportion: no dark fringe\n";
}

// A frame of a moving field solves no spring settle bound: each retarget solves once for a scalar and at most once per moving
// channel for a color, and every frame after (Tick, paint read, wake, StateAnimatedMotion) solves none.
void TestAnimatedFieldsSolveNoSettleBoundPerFrame()
{
    SwatchView scene(false);
    AnimatedSwatch& swatch = *scene.swatch;
    uint64_t scalarSolves  = 0u;
    uint64_t colorSolves   = 0u;
    {
        const DxUi::Detail::WorkCounterScope work;
        Require(swatch.SetWidth(64.0f), "assign the scalar");
        scalarSolves = work.Delta().frame.motionSpringSettleSolves;
    }
    {
        const DxUi::Detail::WorkCounterScope work;
        Require(swatch.SetFill(D2D1::ColorF(0.95f, 0.85f, 0.1f, 1.0f)), "assign the color");
        colorSolves = work.Delta().frame.motionSpringSettleSolves;
    }
    std::cout << "  settle solves per retarget: scalar " << scalarSolves << ", color " << colorSolves << " ("
              << (swatch.fill.Motion().Space() == MotionColorSpace::PremultipliedOkLab ? "OKLab" : "sRGB") << ")\n";
    Require(scalarSolves == 1u && colorSolves >= 1u && colorSolves <= 4u, "one solve per retarget, at most one per moving channel");
    size_t frames     = 0u;
    uint64_t perFrame = 0u;
    for (; frames < 300u && ! swatch.landed; ++frames)
    {
        const DxUi::Detail::WorkCounterScope work;
        scene.Frame(16u);
        RequireSucceeded(scene.view.Prepare(120u, 80u), "paint the frame");
        static_cast<void>(swatch.width.Value(scene.Host()));
        static_cast<void>(swatch.fill.Value(scene.Host()));
        bool loop             = false;
        uint64_t settleTickMs = 0u;
        DxUi::Detail::StateAnimatedMotion(loop, settleTickMs, swatch.fill, swatch.width);
        perFrame += work.Delta().frame.motionSpringSettleSolves;
    }
    std::cout << "  settle solves over " << frames << " moving frames: " << perFrame << '\n';
    Require(swatch.landed && frames > 3u && perFrame == 0u, "no frame solves a settle bound");
    std::cout << "PASS a frame of a moving field solves no settle bound\n";
}

// On a class that states its motion (a Slider here), each branch of RequestWake is a tagged request: a frame field asks for
// frames (held while unseen, waking once at its settle tick), a steps field asks for a tagged deadline at its next jump
// (seen: that tick; unseen and looping: nothing), and a finite deadline unseen wakes at its settle tick.
void TestAnimatedAssignmentStatedClassTagsItsWakes()
{
    SwatchView scene(false);
    DxUi::Slider* slider = scene.root->AddChild<DxUi::Slider>();
    slider->SetBounds(D2D1::RectF(0.0f, 44.0f, 100.0f, 70.0f));
    RequireSucceeded(scene.view.Prepare(120u, 80u), "prepare the slider");
    scene.Frame(16u);
    DxUi::ControlHost& host = scene.Host();
    host.CancelAnimation(*slider);
    const uint64_t baseTickMs = host.GetAnimationTickMs();
    const uint64_t nowUs      = Ms(baseTickMs);
    AnimatedColor blink(D2D1::ColorF(0.5f, 0.5f, 0.5f, 1.0f), MotionToken::CurveBlink);
    blink.Retarget(D2D1::ColorF(0.0f, 0.47f, 0.83f, 1.0f), MotionToken::CurveBlink, nowUs, kAnimate);
    AnimatedFloat spring(0.0f, MotionToken::SpringControl);
    spring.Retarget(50.0f, MotionToken::SpringControl, nowUs, kAnimate);
    struct FiniteDeadline
    {
        uint64_t dueUs    = 0u;
        uint64_t settleUs = 0u;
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
            return settleUs;
        }
    };
    const FiniteDeadline finite{Ms(baseTickMs + 100u), Ms(baseTickMs + 400u)};
    namespace Detail = DxUi::Detail::AnimatedAssignmentDetail;
    // Seen.
    Require(Detail::RequestWake(host, *slider, nowUs, spring), "a spring field asks for frames");
    Require(host.DebugGetFrameScheduleWakeForTest().kind == 1u, "seen, every frame");
    host.CancelAnimation(*slider);
    Require(! Detail::RequestWake(host, *slider, nowUs, blink), "a steps field asks for no frame");
    auto wake = host.DebugGetFrameScheduleWakeForTest();
    Require(wake.kind == 2u && wake.dueTickMs == baseTickMs + 530u, "seen, a steps field on a stated class wakes at its first jump");
    // Tagged, not plain: once the slider scrolls out of the view, the host holds that deadline (a looping field wakes
    // nothing), where a plain RequestAnimationAt would still wake at the jump.
    slider->SetBounds(D2D1::RectF(500.0f, 500.0f, 600.0f, 526.0f));
    RequireSucceeded(scene.view.Prepare(120u, 80u), "prepare the moved slider");
    scene.Frame(16u);
    Require(host.DebugScheduleHoldsControlForTest(slider) && host.DebugGetFrameScheduleWakeForTest().kind == 0u,
            "the seen steps request was a tagged deadline: held once its control cannot be seen");
    host.CancelAnimation(*slider);
    // Unseen: the slider scrolled out of the view.
    Require(! Detail::RequestWake(host, *slider, nowUs, blink), "a steps field asks for no frame");
    wake = host.DebugGetFrameScheduleWakeForTest();
    std::cout << "  unseen steps loop: wake kind " << static_cast<unsigned>(wake.kind) << '\n';
    Require(wake.kind == 0u, "unseen, a looping steps field is held and wakes nothing (a plain deadline would wake at each jump)");
    host.CancelAnimation(*slider);
    Require(Detail::RequestWake(host, *slider, nowUs, spring), "a spring field asks for frames");
    wake = host.DebugGetFrameScheduleWakeForTest();
    Require(wake.kind == 2u && wake.dueTickMs == (spring.SettleUs() + 999u) / 1'000u, "unseen, frames are held and wake once at the settle tick");
    host.CancelAnimation(*slider);
    // A looping field beside a finite one: held, the control still wakes once when the finite field settles, to land it.
    Require(Detail::RequestWake(host, *slider, nowUs, blink, spring), "a spring beside a steps loop asks for frames");
    wake = host.DebugGetFrameScheduleWakeForTest();
    std::cout << "  unseen loop beside a spring: wake kind " << static_cast<unsigned>(wake.kind) << " at " << wake.dueTickMs << '\n';
    Require(wake.kind == 2u && wake.dueTickMs == (spring.SettleUs() + 999u) / 1'000u, "unseen, a loop beside a finite field wakes once at its settle tick");
    host.CancelAnimation(*slider);
    Require(! Detail::RequestWake(host, *slider, nowUs, finite), "a deadline asks for no frame");
    wake = host.DebugGetFrameScheduleWakeForTest();
    Require(wake.kind == 2u && wake.dueTickMs == baseTickMs + 400u, "unseen, a finite deadline wakes at its settle tick, so the control still lands");
    host.CancelAnimation(*slider);
    std::cout << "PASS a stated class's animated fields ask for tagged wakes\n";
}

namespace
{
// A control whose Paint fetches the brushes of many moving colors, each drawn (here: read back) at once.
class BrushProbe final : public DxUi::Control
{
public:
    // Six past the pool's limit (W5.4: the pool grows to the frame's need, at most ControlHost::kTransitionBrushPoolLimit,
    // private: 1024).
    static constexpr size_t kPoolLimit       = 1024u;
    static constexpr size_t kColors          = kPoolLimit + 6u;
    BrushProbe() noexcept                    = default;
    BrushProbe(const BrushProbe&)            = delete;
    BrushProbe& operator=(const BrushProbe&) = delete;
    BrushProbe(BrushProbe&&)                 = delete;
    BrushProbe& operator=(BrushProbe&&)      = delete;
    ~BrushProbe() override                   = default;

    void Paint(DxUi::ControlHost& host) const override
    {
        for (size_t index = 0u; index < kColors; ++index)
        {
            ID2D1SolidColorBrush* const brush = DxUi::Detail::AnimatedBrush(host, colors[index]);
            brushes[index]                    = brush;
            drawn[index]                      = brush != nullptr ? brush->GetColor() : D2D1_COLOR_F{};
            expected[index]                   = colors[index].Value(host);
        }
        ++paints;
    }
    // Only when `ticking`: each color advances on the host's frames, so a motion lands at a tick of its own.
    bool Tick(DxUi::ControlHost& host, uint64_t nowTickMs) override
    {
        bool more = false;
        if (ticking)
            for (AnimatedColor& color : colors)
                more = DxUi::Detail::AdvanceAnimated(*this, host, nowTickMs, color) || more;
        return more;
    }
    [[nodiscard]] bool Landed() const noexcept
    {
        return std::all_of(colors.begin(), colors.end(), [](const AnimatedColor& color) noexcept { return color.IsAtRest(); });
    }

    bool ticking = false;
    std::array<AnimatedColor, kColors> colors{};
    mutable std::array<ID2D1SolidColorBrush*, kColors> brushes{};
    mutable std::array<D2D1_COLOR_F, kColors> drawn{};
    mutable std::array<D2D1_COLOR_F, kColors> expected{};
    mutable size_t paints = 0u;
};
} // namespace

// Several animated brushes in one paint: each fetched and drawn at once has its own color; the first
// kTransitionBrushPoolLimit are distinct transition brushes (the pool grows to the frame's need, W5.4), and past them every
// request is the shared fallback (set to its color at the fetch), is counted and keys nothing.
void TestAnimatedBrushesInOnePaintAndTheirOverflow()
{
    SwatchView scene(false);
    BrushProbe* probe = scene.root->AddChild<BrushProbe>();
    probe->SetBounds(D2D1::RectF(44.0f, 0.0f, 100.0f, 40.0f));
    RequireSucceeded(scene.view.Prepare(120u, 80u), "prepare the brush probe");
    scene.Frame(16u);
    for (size_t index = 0u; index < BrushProbe::kColors; ++index)
    {
        const float t = static_cast<float>(index) / static_cast<float>(BrushProbe::kColors);
        static_cast<void>(DxUi::Detail::AssignAnimated(*probe, probe->colors[index], D2D1::ColorF(t, 1.0f - t, 0.5f, 1.0f), MotionToken::SpringControl));
    }
    scene.Frame(16u);
    const size_t paints     = probe->paints;
    uint64_t fallbacks      = 0u;
    const size_t keyedStart = scene.view.Controls().DebugGetBrushCacheSize();
    {
        const DxUi::Detail::WorkCounterScope work;
        RequireSucceeded(scene.view.Prepare(120u, 80u), "paint the moving colors");
        fallbacks = work.Delta().frame.transitionBrushFallbacks;
    }
    Require(probe->paints == paints + 1u, "the probe painted once");
    std::cout << "  " << BrushProbe::kColors << " moving brushes in one paint: " << fallbacks << " fallbacks, keyed brushes " << keyedStart << " -> "
              << scene.view.Controls().DebugGetBrushCacheSize() << '\n';
    Require(scene.view.Controls().DebugGetBrushCacheSize() == keyedStart, "no request past the limit becomes a keyed brush");
    constexpr size_t kLimit = BrushProbe::kPoolLimit;
    for (size_t index = 0u; index < BrushProbe::kColors; ++index)
    {
        Require(! probe->colors[index].IsAtRest() && probe->brushes[index] != nullptr, "every color moves and has a brush");
        const D2D1_COLOR_F& drawn    = probe->drawn[index];
        const D2D1_COLOR_F& expected = probe->expected[index];
        Require(std::fabs(drawn.r - expected.r) <= 1e-6f && std::fabs(drawn.g - expected.g) <= 1e-6f && std::fabs(drawn.b - expected.b) <= 1e-6f &&
                    std::fabs(drawn.a - expected.a) <= 1e-6f,
                "each brush, drawn at once, has its own color");
        for (size_t other = 0u; other < index && index < kLimit; ++other)
            Require(probe->brushes[other] != probe->brushes[index], "the first kTransitionBrushPoolLimit are distinct transition brushes");
        if (index > kLimit)
            Require(probe->brushes[index] == probe->brushes[kLimit], "past them, the one fallback brush");
    }
    Require(probe->brushes[kLimit] != probe->brushes[kLimit - 1u], "the fallback is none of the transition brushes");
    Require(fallbacks == BrushProbe::kColors - kLimit, "each fallback is counted");
    std::cout << "PASS several animated brushes in one paint, and their overflow\n";
}

// The transition-brush pool a motion grew returns to its first kTransitionBrushLimit (private: 64) brushes after a few frames
// that drew no transition color, whatever their kind (W5.4 review A, L-A5): a view that repaints only regions after the
// motion ends does not keep the grown pool.
void TestTransitionBrushPoolShrinksAfterRegionFrames()
{
    constexpr size_t kRestPool = 64u;
    SwatchView scene(false);
    BrushProbe* probe = scene.root->AddChild<BrushProbe>();
    probe->SetBounds(D2D1::RectF(44.0f, 0.0f, 100.0f, 40.0f));
    // A library control away from the probe: its invalidation repaints a region of the view, not the probe.
    DxUi::Label* region = scene.root->AddChild<DxUi::Label>();
    region->SetText(L"a");
    region->SetBounds(D2D1::RectF(0.0f, 50.0f, 40.0f, 70.0f));
    RequireSucceeded(scene.view.Prepare(120u, 80u), "prepare the brush probe");
    scene.Frame(16u);
    for (size_t index = 0u; index < BrushProbe::kColors; ++index)
    {
        const float t = static_cast<float>(index) / static_cast<float>(BrushProbe::kColors);
        static_cast<void>(DxUi::Detail::AssignAnimated(*probe, probe->colors[index], D2D1::ColorF(t, 1.0f - t, 0.5f, 1.0f), MotionToken::SpringControl));
    }
    scene.Frame(16u);
    RequireSucceeded(scene.view.Prepare(120u, 80u), "paint the moving colors");
    const auto poolSize = [&scene]()
    {
        std::vector<DxUi::RetainedCacheCount> counts;
        DxUi::RetainedCacheAccess::Count(scene.view.Controls(), counts);
        for (const DxUi::RetainedCacheCount& count : counts)
            if (count.name == "ControlHost._brushCache")
                return count.entries - scene.view.Controls().DebugGetBrushCacheSize();
        Require(false, "the registry has the brush row");
        return size_t{0u};
    };
    const size_t grown = poolSize();
    Require(grown > kRestPool, "the moving colors grew the pool past its rest size");
    // The motion ends where the probe is not repainted; only the region repaints from now on.
    for (AnimatedColor& color : probe->colors)
        color.Land();
    const size_t paints = probe->paints;
    size_t pool         = grown;
    size_t frames       = 0u;
    for (; frames < 16u && pool > kRestPool; ++frames)
    {
        region->SetText(frames % 2u == 0u ? L"b" : L"a");
        RequireSucceeded(scene.view.Prepare(120u, 80u), "repaint the region");
        pool = poolSize();
    }
    // The probe may still paint, clipped to the region: its landed colors are keyed and take no transition brush.
    std::cout << "  transition-brush pool: " << grown << " after the motion, " << pool << " after " << frames << " region frames (probe painted "
              << (probe->paints - paints) << " times)\n";
    Require(pool == kRestPool, "frames that drew no transition color return the pool to its rest size, region frames included");
    std::cout << "PASS the transition-brush pool shrinks after region frames\n";
}

// W5.4 fixes 2, M2: the frame on which a grown pool's motion lands returns the pool to its rest size, with no further frame:
// a region frame on a view that then goes idle (no motion pending), and a whole frame while something else still animates.
void TestTransitionBrushPoolShrinksOnTheLandingFrame()
{
    constexpr size_t kRestPool = 64u;
    for (const bool wholeFrame : {false, true})
    {
        SwatchView scene(false);
        BrushProbe* probe = scene.root->AddChild<BrushProbe>();
        probe->SetBounds(D2D1::RectF(44.0f, 0.0f, 100.0f, 40.0f));
        probe->ticking = true;
        RequireSucceeded(scene.view.Prepare(120u, 80u), "prepare the brush probe");
        scene.Frame(16u);
        RequireSucceeded(scene.view.Prepare(120u, 80u), "paint the brush probe");
        if (wholeFrame)
            // Something else keeps animating: the swatch's width loops.
            Require(scene.swatch->SetWidth(30.0f, MotionToken::CurveLoop), "the swatch's width loops");
        for (size_t index = 0u; index < BrushProbe::kColors; ++index)
        {
            const float t = static_cast<float>(index) / static_cast<float>(BrushProbe::kColors);
            static_cast<void>(DxUi::Detail::AssignAnimated(*probe, probe->colors[index], D2D1::ColorF(t, 1.0f - t, 0.5f, 1.0f), MotionToken::SpringControl));
        }
        const auto poolSize = [&scene]()
        {
            std::vector<DxUi::RetainedCacheCount> counts;
            DxUi::RetainedCacheAccess::Count(scene.view.Controls(), counts);
            for (const DxUi::RetainedCacheCount& count : counts)
                if (count.name == "ControlHost._brushCache")
                    return count.entries - scene.view.Controls().DebugGetBrushCacheSize();
            Require(false, "the registry has the brush row");
            return size_t{0u};
        };
        size_t grown  = 0u;
        size_t frames = 0u;
        for (; frames < 200u && ! probe->Landed(); ++frames)
        {
            scene.Frame(16u);
            // The landing frame: whole when asked (the application repaints the whole view), else the probe's own region.
            if (wholeFrame && probe->Landed())
                scene.view.MarkDirty();
            RequireSucceeded(scene.view.Prepare(120u, 80u), "paint a frame of the motion");
            grown = (std::max)(grown, poolSize());
        }
        Require(probe->Landed(), "the colors land");
        Require(! wholeFrame || ! scene.swatch->width.IsAtRest(), "the swatch still animates at the landing frame");
        const size_t pool = poolSize();
        std::cout << "  transition-brush pool, " << (wholeFrame ? "whole" : "region") << " landing frame: grown to " << grown << ", " << pool
                  << " after the landing frame (" << frames << " frames, " << scene.Host().DebugGetTickRequestCountForTest() << " tick requests)\n";
        Require(grown > kRestPool, "the moving colors grew the pool past its rest size");
        Require(pool == kRestPool,
                wholeFrame ? "a whole landing frame returns the pool to its rest size"
                           : "a landing frame that leaves no motion pending returns the pool to its rest size");
        scene.Host().CancelAnimation(*scene.swatch);
    }
    std::cout << "PASS the transition-brush pool shrinks on the landing frame\n";
}

namespace
{
// A control whose Paint, in one noted-colors scope, keys one constant color and then notes and fetches more in-between
// colors than the scope keeps (TransitionBrushScope::kNotedColorLimit).
class NotedColorsProbe final : public DxUi::Control
{
public:
    static constexpr size_t kNotes                       = DxUi::TransitionBrushScope::kNotedColorLimit + 8u;
    NotedColorsProbe() noexcept                          = default;
    NotedColorsProbe(const NotedColorsProbe&)            = delete;
    NotedColorsProbe& operator=(const NotedColorsProbe&) = delete;
    NotedColorsProbe(NotedColorsProbe&&)                 = delete;
    NotedColorsProbe& operator=(NotedColorsProbe&&)      = delete;
    ~NotedColorsProbe() override                         = default;

    static D2D1_COLOR_F NotedColor(size_t index) noexcept
    {
        const float t = static_cast<float>(index + 1u) / static_cast<float>(kNotes + 2u);
        return D2D1::ColorF(t, 0.25f, 1.0f - t, 1.0f);
    }
    static constexpr D2D1_COLOR_F kConstant{0.125f, 0.5f, 0.75f, 1.0f};

    void Paint(DxUi::ControlHost& host) const override
    {
        const DxUi::TransitionBrushScope scope(host, true, DxUi::TransitionBrushScope::NotedColors{});
        constant = host.GetSolidBrush(kConstant);
        for (size_t index = 0u; index < kNotes; ++index)
        {
            const D2D1_COLOR_F color = NotedColor(index);
            DxUi::TransitionBrushScope::Note(color);
            ID2D1SolidColorBrush* const brush = host.GetSolidBrush(color);
            brushes[index]                    = brush;
            drawn[index]                      = brush != nullptr ? brush->GetColor() : D2D1_COLOR_F{};
        }
        ++paints;
    }

    mutable ID2D1SolidColorBrush* constant = nullptr;
    mutable std::array<ID2D1SolidColorBrush*, kNotes> brushes{};
    mutable std::array<D2D1_COLOR_F, kNotes> drawn{};
    mutable size_t paints = 0u;
};
} // namespace

// More noted colors in one noted-colors scope than it keeps (W5.4): the first kNotedColorLimit take transition brushes, each
// note past them is counted as a lost note (frame.transitionBrushFallbacks), and from the first lost note the scope sends
// every uncached color to the transition brushes, as a plain scope does: no in-between color becomes a keyed brush, and the
// constant keyed before the notes stays keyed.
void TestNotedColorsPastTheScopeLimit()
{
    SwatchView scene(false);
    NotedColorsProbe* probe = scene.root->AddChild<NotedColorsProbe>();
    probe->SetBounds(D2D1::RectF(44.0f, 0.0f, 100.0f, 40.0f));
    RequireSucceeded(scene.view.Prepare(120u, 80u), "prepare the noted-colors probe");
    scene.Frame(16u);
    const size_t keyedStart = scene.view.Controls().DebugGetBrushCacheSize();
    uint64_t lost           = 0u;
    for (int frame = 0; frame < 2; ++frame)
    {
        scene.view.MarkDirty();
        const DxUi::Detail::WorkCounterScope work;
        RequireSucceeded(scene.view.Prepare(120u, 80u), "paint the noted colors");
        lost = work.Delta().frame.transitionBrushFallbacks;
    }
    constexpr size_t kLimit = DxUi::TransitionBrushScope::kNotedColorLimit;
    std::cout << "  " << NotedColorsProbe::kNotes << " noted colors in one scope (limit " << kLimit << "): " << lost << " lost notes counted, keyed brushes "
              << keyedStart << " -> " << scene.view.Controls().DebugGetBrushCacheSize() << '\n';
    Require(probe->paints >= 3u, "the probe painted on each frame");
    Require(scene.view.Controls().DebugGetBrushCacheSize() == keyedStart, "no noted color becomes a keyed brush, past the limit either");
    Require(probe->constant != nullptr, "the constant has its keyed brush");
    for (size_t index = 0u; index < NotedColorsProbe::kNotes; ++index)
    {
        const D2D1_COLOR_F expected = NotedColorsProbe::NotedColor(index);
        const D2D1_COLOR_F& drawn   = probe->drawn[index];
        Require(probe->brushes[index] != nullptr && probe->brushes[index] != probe->constant, "every noted color has a transition brush");
        Require(drawn.r == expected.r && drawn.g == expected.g && drawn.b == expected.b && drawn.a == expected.a,
                "each brush, drawn at once, has its own color");
        for (size_t other = 0u; other < index; ++other)
            Require(probe->brushes[other] != probe->brushes[index], "each noted color has its own transition brush");
    }
    Require(lost == NotedColorsProbe::kNotes - kLimit, "each lost note is counted");
    std::cout << "PASS noted colors past the scope's limit\n";
}

namespace
{
// What the application's preparation callback does when an animated assignment routes its paint.
struct RouteProbe
{
    enum class Action
    {
        Destroy,
        Move,
    };
    Action action         = Action::Destroy;
    bool armed            = false;
    bool fired            = false;
    DxUi::Panel* root     = nullptr;
    DxUi::ControlHost* to = nullptr;
    DxUi::PageHost* page  = nullptr; // when set, the move adds the control to that live tree (no discovery tick)
    static void Prepare(void* context) noexcept
    {
        auto* const probe = static_cast<RouteProbe*>(context);
        if (! probe->armed)
            return;
        probe->armed                         = false;
        probe->fired                         = true;
        std::unique_ptr<DxUi::Control> taken = probe->root->TakeChild(0u);
        if (probe->action == Action::Move && probe->page)
            probe->page->SetPage(std::move(taken));
        else if (probe->action == Action::Move && probe->to)
            probe->to->SetRoot(std::move(taken));
        // Destroy: `taken` goes out of scope here, inside the routing.
    }
};
} // namespace

// A field in flight moved to another host: added to a live tree (a PageHost's page), its first tick there lands it when
// that host's clock is behind; an equal target there lands it at once (true, one paint); on the window host the same. And
// inside an assignment, at its wake request or at its routing, the application may destroy the control (nothing touches it
// after) or move it to another host (the wake is asked of that host).
void TestAnimatedAssignmentMovesAcrossHostsAndInsideRouting()
{
    const D2D1_COLOR_F white = D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f);
    const auto inFlightAhead = [&](SwatchView& ahead, SwatchView& behind)
    {
        ahead.Host().DebugSetAnimationClockForTest(behind.Host().GetAnimationTickMs() + 900'000u);
        Require(ahead.swatch->SetFill(white) && ahead.swatch->SetWidth(80.0f), "assign both fields");
        ahead.Frame(16u);
        std::unique_ptr<DxUi::Control> taken = ahead.root->TakeChild(0u);
        Require(taken != nullptr && ! static_cast<AnimatedSwatch*>(taken.get())->fill.IsAtRest(), "detached in flight");
        return taken;
    };
    // Added to a live tree, as a PageHost's page.
    {
        SwatchView behind(false, 10'000u);
        auto* page = behind.root->AddChild<DxUi::PageHost>();
        page->SetBounds(D2D1::RectF(44.0f, 0.0f, 100.0f, 40.0f));
        RequireSucceeded(behind.view.Prepare(120u, 80u), "prepare the page host");
        behind.Frame(16u);
        SwatchView ahead(false, 900'000u);
        std::unique_ptr<DxUi::Control> taken = inFlightAhead(ahead, behind);
        auto* swatch                         = static_cast<AnimatedSwatch*>(taken.get());
        swatch->ticks                        = 0u;
        page->SetPage(std::move(taken));
        RequireSucceeded(behind.view.Prepare(120u, 80u), "prepare the page");
        for (size_t frame = 0u; frame < 3u && swatch->ticks == 0u; ++frame)
            behind.Frame(16u);
        Require(swatch->ticks > 0u, "the swatch added to the live tree is ticked");
        Require(swatch->fill.IsAtRest() && swatch->width.IsAtRest() && DxUi::AssignEquality::Same(swatch->fill.Value(behind.Host()), white) &&
                    swatch->width.Value(behind.Host()) == 80.0f,
                "its first tick on a host whose clock is behind lands it on its targets");
    }
    // An equal target on the host whose clock is behind lands it at once.
    {
        SwatchView behind(false, 10'000u);
        SwatchView ahead(false, 900'000u);
        std::unique_ptr<DxUi::Control> taken = inFlightAhead(ahead, behind);
        auto* swatch                         = static_cast<AnimatedSwatch*>(taken.get());
        behind.Host().SetRoot(std::move(taken));
        RequireSucceeded(behind.view.Prepare(120u, 80u), "prepare the moved swatch");
        Require(! swatch->fill.IsAtRest() && swatch->fill.StartsAfter(DxUi::Detail::AnimationClockUs(behind.Host().GetAnimationTickMs())),
                "still in flight, started after this host's clock");
        const DxUi::Detail::WorkCounterScope work;
        Require(swatch->SetFill(white), "an equal target whose motion started after now is a change");
        Require(swatch->fill.IsAtRest() && DxUi::AssignEquality::Same(swatch->fill.Value(behind.Host()), white), "it lands on that target");
        Require(work.Delta().frame.invalidations >= 1u && work.Delta().layout.measureInvalidations == 0u, "routing one paint");
        behind.Host().CancelAnimation(*swatch);
    }
    // On the window host.
    {
        AttachedHostWindow window{DxUi::WindowHost::PresentationMode::HwndSwapChain, true};
        DxUi::WindowHost& host = window.Host();
        uint64_t clock         = 10'000u;
        host.DebugSetAnimationClockForTest(clock);
        host.SetRoot(std::make_unique<DxUi::Panel>());
        ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
        window.PumpMessages(20u);
        SwatchView ahead(false, 900'000u);
        ahead.Host().DebugSetAnimationClockForTest(clock + 900'000u);
        Require(ahead.swatch->SetFill(white) && ahead.swatch->SetWidth(80.0f), "assign both fields");
        ahead.Frame(16u);
        std::unique_ptr<DxUi::Control> taken = ahead.root->TakeChild(0u);
        auto* swatch                         = static_cast<AnimatedSwatch*>(taken.get());
        Require(swatch != nullptr && ! swatch->fill.IsAtRest(), "detached in flight");
        swatch->ticks = 0u;
        host.SetRoot(std::move(taken));
        for (size_t frame = 0u; frame < 5u && swatch->ticks == 0u; ++frame)
        {
            window.PumpMessages(5u);
            clock += 16u;
            host.DebugSetAnimationClockForTest(clock);
            static_cast<void>(host.DebugAnimationTickForTest(clock));
        }
        Require(swatch->ticks > 0u, "the swatch is ticked on the window host");
        Require(swatch->fill.IsAtRest() && swatch->width.IsAtRest() && swatch->width.Value(host) == 80.0f,
                "its first tick on a window host whose clock is behind lands it");
        host.DebugSetAnimationClockForTest(std::nullopt);
    }
    // The application's callback runs either at the wake request (an idle view: the schedule needs a sooner wake than the
    // application last learned of, so the host invalidates; W5.4 fixes 2, point 0) or at the routing (a view whose application
    // already holds an every-frame request, from the swatch's other field moving: the wake changes nothing it knows).
    const auto arm = [&](SwatchView& scene, RouteProbe& probe, bool atWake)
    {
        if (! atWake)
        {
            Require(scene.swatch->SetWidth(80.0f), "the other field moves first");
            Require(AnimationRequested(scene.view.GetAnimationRequest()), "the application already holds an every-frame request");
            // The preparation it asked for is served, so the next invalidation calls the application again.
            RequireSucceeded(scene.view.Prepare(120u, 80u), "serve the requested preparation");
        }
        else
            Require(! AnimationRequested(scene.view.GetAnimationRequest()), "the view is idle: the wake request calls the application");
        probe.armed = true;
    };
    for (const bool atWake : {true, false})
    {
        // Inside the routing: destroyed.
        {
            RouteProbe probe;
            SwatchView scene(false, 50'000u, DxUi::EmbeddedCallbacks{&probe, &RouteProbe::Prepare, nullptr});
            probe.root                   = scene.root;
            AnimatedSwatch* const swatch = scene.swatch;
            probe.action                 = RouteProbe::Action::Destroy;
            arm(scene, probe, atWake);
            // Through AssignAnimated itself: the swatch's own setter would touch it after the call.
            Require(DxUi::Detail::AssignAnimated(*swatch, swatch->fill, white, MotionToken::SpringControl), "the assignment is a change");
            Require(probe.fired,
                    atWake ? "the application's callback ran at the wake request and destroyed the control"
                           : "the application's callback ran inside the routing and destroyed the control");
            Require(! AnimationRequested(scene.view.GetAnimationRequest()), "nothing asks for a wake for the destroyed control");
        }
        // Inside the routing: moved to another host.
        {
            SwatchView other(false, 50'000u);
            RouteProbe probe;
            SwatchView scene(false, 50'000u, DxUi::EmbeddedCallbacks{&probe, &RouteProbe::Prepare, nullptr});
            probe.root                   = scene.root;
            probe.to                     = &other.Host();
            probe.action                 = RouteProbe::Action::Move;
            AnimatedSwatch* const swatch = scene.swatch;
            arm(scene, probe, atWake);
            Require(swatch->SetFill(white), "the assignment is a change");
            Require(probe.fired && DxUi::AssignAccess::Host(*swatch) == &other.Host(),
                    atWake ? "the callback moved the control to the other host at the wake request"
                           : "the callback moved the control to the other host inside the routing");
            // The control's own request (SetRoot's discovery tick on an embedded host is the tree's, not the control's).
            Require(other.Host().DebugScheduleHoldsControlForTest(swatch), "the wake is asked of the host the control moved to");
            Require(! scene.Host().DebugScheduleHoldsControlForTest(swatch), "not of the one it left");
            Require(! AnimationRequested(scene.view.GetAnimationRequest()), "and not of the one it left");
            other.Host().CancelAnimation(*swatch);
        }
    }
    std::cout << "PASS animated fields survive moves to a live tree, to a window host and inside routing\n";
}

// A scalar moving under a spring, given a steps or looping token, restarts that curve from where it is (as a color does):
// it keeps blinking or looping instead of gliding once to its target and landing; a looping scalar retargeted while it
// loops keeps looping; and on a host a steps scalar is ticked at its jumps only, never every frame.
void TestAnimatedFloatEntersLoopsAndStepsInFlight()
{
    const uint64_t startUs = Ms(1'000u);
    const uint64_t turnUs  = Ms(1'050u);
    {
        AnimatedFloat field(0.0f, MotionToken::SpringControl);
        field.Retarget(100.0f, MotionToken::SpringControl, startUs, kAnimate);
        const float from = field.Sample(turnUs).value;
        field.Retarget(0.0f, MotionToken::CurveBlink, turnUs, kAnimate);
        Require(field.SettleUs() == (std::numeric_limits<uint64_t>::max)(), "a blinking scalar never lands");
        size_t atStart = 0u;
        size_t atGoal  = 0u;
        for (uint64_t atUs = turnUs; atUs <= turnUs + Ms(5'000u); atUs += 7'000u)
        {
            Require(field.Advance(atUs, kAnimate), "it keeps moving");
            const float value = field.Sample(atUs).value;
            Require(value == from || value == 0.0f, "a steps scalar is at one end or the other");
            atStart += value == from ? 1u : 0u;
            atGoal += value == 0.0f ? 1u : 0u;
            const MotionWake wake = field.NextWake(atUs);
            Require(wake.kind == MotionWake::Kind::Deadline && wake.dueUs > atUs, "a steps scalar waits for its next jump, never a frame");
        }
        Require(atStart > 50u && atGoal > 50u, "and blinks between them");
    }
    {
        AnimatedFloat field(0.0f, MotionToken::SpringControl);
        field.Retarget(100.0f, MotionToken::SpringControl, startUs, kAnimate);
        field.Retarget(0.0f, MotionToken::CurveLoop, turnUs, kAnimate);
        Require(field.SettleUs() == (std::numeric_limits<uint64_t>::max)(), "a looping scalar never lands");
        Require(field.Sample(turnUs).velocity == 0.0f, "the loop starts from rest at the current value");
        // Retargeted while it loops, it loops on.
        const uint64_t loopingUs = turnUs + Ms(700u);
        field.Retarget(50.0f, MotionToken::CurveLoop, loopingUs, kAnimate);
        Require(field.SettleUs() == (std::numeric_limits<uint64_t>::max)(), "retargeted while it loops, it still never lands");
        float low  = 1e9f;
        float high = -1e9f;
        for (uint64_t atUs = loopingUs + Ms(5'000u); atUs <= loopingUs + Ms(10'000u); atUs += 9'000u)
        {
            Require(field.Advance(atUs, kAnimate) && field.NextWake(atUs).kind == MotionWake::Kind::Frame, "it keeps looping");
            low  = (std::min)(low, field.Sample(atUs).value);
            high = (std::max)(high, field.Sample(atUs).value);
        }
        Require(high - low > 1.0f, "seconds later it still moves between its ends");
    }
    // On a host: ticked at the jumps only.
    {
        SwatchView scene(false);
        AnimatedSwatch& swatch = *scene.swatch;
        Require(swatch.SetWidth(64.0f), "a spring");
        for (size_t frame = 0u; frame < 3u; ++frame)
            scene.Frame(16u);
        Require(! swatch.width.IsAtRest(), "moving");
        Require(swatch.SetWidth(0.0f, MotionToken::CurveBlink), "now blinking");
        // The spring's frame request stands until the next tick (a frame outranks a deadline); from then on, deadlines only.
        const size_t ticks = swatch.ticks;
        scene.Frame(16u);
        Require(scene.Host().DebugGetFrameScheduleWakeForTest().kind == 2u, "a blinking scalar asks for a deadline, not frames");
        for (size_t frame = 0u; frame < 70u; ++frame)
            scene.Frame(16u);
        std::cout << "  ticks of a blinking scalar over 71 frames: " << (swatch.ticks - ticks) << '\n';
        Require(swatch.ticks - ticks <= 4u && swatch.ticks > ticks, "it is ticked at its jumps only");
        Require(! swatch.width.IsAtRest(), "and keeps blinking");
        scene.Host().CancelAnimation(swatch);
    }
    std::cout << "PASS a scalar entering a loop or steps in flight keeps looping or stepping\n";
}

// Two steps fields of one control: assigning the second (whose jump is later) keeps the first's earlier jump as the
// control's deadline; each jump is ticked on time.
void TestAnimatedAssignmentTwoStepsFieldsKeepTheEarlierJump()
{
    SwatchView scene(false);
    AnimatedSwatch& swatch     = *scene.swatch;
    DxUi::ControlHost& host    = scene.Host();
    const uint64_t firstTickMs = host.GetAnimationTickMs();
    Require(swatch.SetFill(D2D1::ColorF(0.0f, 0.47f, 0.83f, 1.0f), MotionToken::CurveBlink), "the first steps field");
    auto wake = host.DebugGetFrameScheduleWakeForTest();
    Require(wake.kind == 2u && wake.dueTickMs == firstTickMs + 530u, "it waits for its jump");
    // The idle view's next advance takes its baseline; then 200 ms pass.
    static_cast<void>(scene.view.AdvanceAnimation(scene.nowMs));
    scene.Frame(200u);
    const uint64_t secondTickMs = host.GetAnimationTickMs();
    Require(secondTickMs > firstTickMs && secondTickMs < firstTickMs + 530u, "the clock moved, before the first jump");
    Require(swatch.SetWidth(30.0f, MotionToken::CurveBlink), "the second steps field");
    wake = host.DebugGetFrameScheduleWakeForTest();
    std::cout << "  deadline after the second steps field: +" << (wake.dueTickMs - firstTickMs) << " ms\n";
    Require(wake.kind == 2u && wake.dueTickMs == firstTickMs + 530u, "the first field's earlier jump is kept");
    const size_t ticks = swatch.ticks;
    scene.nowMs += firstTickMs + 530u - secondTickMs;
    static_cast<void>(scene.view.AdvanceAnimation(scene.nowMs));
    Require(swatch.ticks == ticks + 1u && host.GetAnimationTickMs() == firstTickMs + 530u, "ticked at the first jump");
    Require(DxUi::AssignEquality::Same(swatch.fill.Value(host), D2D1::ColorF(0.0f, 0.47f, 0.83f, 1.0f)), "which painted on time");
    wake = host.DebugGetFrameScheduleWakeForTest();
    Require(wake.kind == 2u && wake.dueTickMs == secondTickMs + 530u, "then the second field's jump");
    host.CancelAnimation(swatch);
    std::cout << "PASS two steps fields of one control keep the earlier jump\n";
}

// A control moved inside routing to a host whose clock is behind (the field was retargeted on the old host's clock): its
// field asks the new host for the next frame, never a wake at its far start, and that tick lands it; on an embedded host
// (the control added to a live tree: no discovery tick) and on a window host.
void TestAnimatedAssignmentMovedToAHostBehindAsksForAFrame()
{
    // Embedded.
    {
        SwatchView behind(false, 10'000u);
        auto* page = behind.root->AddChild<DxUi::PageHost>();
        page->SetBounds(D2D1::RectF(44.0f, 0.0f, 100.0f, 40.0f));
        RequireSucceeded(behind.view.Prepare(120u, 80u), "prepare the page host");
        behind.Frame(16u);
        RouteProbe probe;
        SwatchView ahead(false, 900'000u, DxUi::EmbeddedCallbacks{&probe, &RouteProbe::Prepare, nullptr});
        ahead.Host().DebugSetAnimationClockForTest(behind.Host().GetAnimationTickMs() + 900'000u);
        probe.root                   = ahead.root;
        probe.page                   = page;
        probe.action                 = RouteProbe::Action::Move;
        AnimatedSwatch* const swatch = ahead.swatch;
        swatch->ticks                = 0u;
        probe.armed                  = true;
        Require(DxUi::Detail::AssignAnimated(*swatch, swatch->width, 80.0f, MotionToken::SpringControl), "the assignment is a change");
        Require(probe.fired && DxUi::AssignAccess::Host(*swatch) == &behind.Host(), "moved inside the routing to the host behind");
        Require(swatch->width.StartsAfter(DxUi::Detail::AnimationClockUs(behind.Host().GetAnimationTickMs())), "its motion starts after this clock");
        const auto wake = behind.Host().DebugGetFrameScheduleWakeForTest();
        std::cout << "  embedded host behind: wake kind " << static_cast<unsigned>(wake.kind) << '\n';
        Require(behind.Host().DebugScheduleHoldsControlForTest(swatch) && wake.kind == 1u, "it asks the new host for the next frame");
        for (size_t frame = 0u; frame < 3u && swatch->ticks == 0u; ++frame)
            behind.Frame(16u);
        Require(swatch->ticks > 0u && swatch->width.IsAtRest() && swatch->width.Value(behind.Host()) == 80.0f, "whose tick lands it");
    }
    // A window host.
    {
        AttachedHostWindow window{DxUi::WindowHost::PresentationMode::HwndSwapChain, true};
        DxUi::WindowHost& host = window.Host();
        uint64_t clock         = 10'000u;
        host.DebugSetAnimationClockForTest(clock);
        host.SetRoot(std::make_unique<DxUi::Panel>());
        ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
        window.PumpMessages(20u);
        RouteProbe probe;
        SwatchView ahead(false, 900'000u, DxUi::EmbeddedCallbacks{&probe, &RouteProbe::Prepare, nullptr});
        ahead.Host().DebugSetAnimationClockForTest(clock + 900'000u);
        probe.root                   = ahead.root;
        probe.to                     = &host;
        probe.action                 = RouteProbe::Action::Move;
        AnimatedSwatch* const swatch = ahead.swatch;
        swatch->ticks                = 0u;
        probe.armed                  = true;
        Require(DxUi::Detail::AssignAnimated(*swatch, swatch->width, 80.0f, MotionToken::SpringControl), "the assignment is a change");
        Require(probe.fired && DxUi::AssignAccess::Host(*swatch) == &host, "moved inside the routing to the window host");
        const auto wake = host.DebugGetFrameScheduleWakeForTest();
        std::cout << "  window host behind: wake kind " << static_cast<unsigned>(wake.kind) << '\n';
        Require(host.DebugScheduleHoldsControlForTest(swatch) && wake.kind == 1u, "it asks the window host for the next frame");
        for (size_t frame = 0u; frame < 3u && swatch->ticks == 0u; ++frame)
        {
            window.PumpMessages(5u);
            clock += 16u;
            host.DebugSetAnimationClockForTest(clock);
            static_cast<void>(host.DebugAnimationTickForTest(clock));
        }
        Require(swatch->ticks > 0u && swatch->width.IsAtRest() && swatch->width.Value(host) == 80.0f, "whose tick lands it");
        host.DebugSetAnimationClockForTest(std::nullopt);
    }
    std::cout << "PASS a control moved to a host whose clock is behind asks for a frame and lands\n";
}
