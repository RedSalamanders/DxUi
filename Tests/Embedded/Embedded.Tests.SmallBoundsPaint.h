#pragma once
// A control laid out smaller than its own inner margins stays inside its bounds plus the library's paint reach
// (Detail::kLibraryPaintReachDip, the margin every region frame grants a control around its bounds): a pixel drawn beyond it is
// repainted by no region frame and stays on screen when the control moves or goes. Included once from Embedded.Tests.Embedded.cpp
// after the reset model call tests; uses Check, Hr and StoppedTestClock from there. The Embedded suite runs RunAll, and alone
// `DxUi.EmbeddedTests.exe --test-small-bounds-paint [swatch|scene|textfield|combobox|others]` (WARP, no window, 96 DPI so a DIP is a pixel).
//
// - swatch: a ColorSwatch alone in a 480 x 240 view, at bounds in the middle of the view of height 0, 2, 7, 8 and 40 DIP with
//   width 200, and of width 0, 2, 7 and 8 with height 40: every pixel outside the bounds grown by the reach equals the same
//   pixel of the view without the swatch, with the keyboard's focus and its mark too. The picture of each size is hashed (the
//   hashes of 8 and 40 DIP do not change).
// - scene: a StackPanel with its layout transition on, a Button of extent 64 and a ColorSwatch given no extent (laid out with
//   height 0 under the Button); the Button is taken out and the panel laid out again: the frame verifier reports nothing and,
//   after the last frame, the view equals a whole repaint of it.
// - textfield, combobox: a focused TextField and Modern ComboBox at widths and heights from 0 to 9 DIP and at their usual size:
//   the accent's own pixels (two pictures whose themes differ by its colour) lie inside the bounds themselves, and there are none
//   where the bounds leave the accent no room.
// - others (a measure, not part of RunAll): each control of the motion catalog at bounds of 0 x 0, 3 x 3 and 7 x 7 DIP in the
//   middle of the view: one line for each that draws outside its bounds grown by the reach.
#include "Controls/DxUi.Internal.h"
#include "Support.Tests.ControlMotionRows.h"
#include "Support.Tests.FrameVerifier.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace SmallBoundsPaintTests
{
constexpr UINT kViewWidth  = 480u;
constexpr UINT kViewHeight = 240u;

using Maker = DxUi::Control* (*)(DxUi::Panel&);

class SmallView
{
public:
    explicit SmallView(GraphicsFixture& gpu)
    {
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "small bounds graphics");
        Hr(_view.Attach(std::move(graphics), StoppedTestClock()), "small bounds attach");
        _view.Controls().SetTheme(ControlMotionCatalog::MakeCatalogTheme(ControlMotionCatalog::CatalogTheme::Light, false));
    }
    SmallView(const SmallView&)            = delete;
    SmallView& operator=(const SmallView&) = delete;
    SmallView(SmallView&&)                 = delete;
    SmallView& operator=(SmallView&&)      = delete;
    ~SmallView()
    {
        _view.Controls().SetRoot({});
    }
    DxUi::EmbeddedHost& View() noexcept
    {
        return _view;
    }
    void Frame()
    {
        static_cast<void>(_view.AdvanceAnimation(_clockMs += 16u));
        Hr(_view.Prepare(kViewWidth, kViewHeight, 96.0f), "small bounds frame");
    }
    [[nodiscard]] std::vector<uint8_t> Pixels()
    {
        DxUi::WindowHostBitmapCapture surface;
        Hr(_view.DebugReadSurfaceForTest(surface), "small bounds surface read");
        Check(surface.widthPx == kViewWidth && surface.heightPx == kViewHeight, "small bounds: the surface has the view's size");
        return std::move(surface.bgraPixels);
    }
    // A whole repaint of the same scene at the same clock: no region, a fresh preparation.
    [[nodiscard]] std::vector<uint8_t> WholePixels()
    {
        const bool regions = DxUi::Detail::PaintRegionsEnabled();
        DxUi::Detail::SetFreshPreparationForTest(true);
        DxUi::Detail::SetPaintRegionsEnabledForTest(false);
        Hr(_view.Prepare(kViewWidth, kViewHeight, 96.0f), "small bounds whole frame");
        DxUi::Detail::SetPaintRegionsEnabledForTest(regions);
        DxUi::Detail::SetFreshPreparationForTest(false);
        return Pixels();
    }

private:
    DxUi::EmbeddedHost _view;
    uint64_t _clockMs = 1'000'000u;
};

// One frame of a view whose root Panel holds the control `make` makes at `bounds`, or nothing when `make` is null.
[[nodiscard]] inline std::vector<uint8_t> Render(GraphicsFixture& gpu, Maker make, D2D1_RECT_F bounds)
{
    SmallView scene(gpu);
    auto root = std::make_unique<DxUi::Panel>();
    root->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(kViewWidth), static_cast<float>(kViewHeight)));
    if (make)
        make(*root)->SetBounds(bounds);
    scene.View().Controls().SetRoot(std::move(root));
    for (int frame = 0; frame < 3; ++frame)
        scene.Frame();
    return scene.Pixels();
}

[[nodiscard]] inline DxUi::Control* MakeSwatch(DxUi::Panel& parent)
{
    return parent.AddChild<DxUi::ColorSwatch>(0xFF30C040u);
}

struct Outside
{
    size_t count = 0u;
    RECT box{LONG_MAX, LONG_MAX, LONG_MIN, LONG_MIN};
    std::string first;
};

// The pixels of `shown` that differ from `reference` outside `bounds` grown by the library's paint reach.
[[nodiscard]] inline Outside CountOutside(const std::vector<uint8_t>& shown, const std::vector<uint8_t>& reference, D2D1_RECT_F bounds)
{
    const float reach = DxUi::kLibraryPaintReachDip;
    const auto left   = static_cast<LONG>(std::floor(bounds.left - reach));
    const auto top    = static_cast<LONG>(std::floor(bounds.top - reach));
    const auto right  = static_cast<LONG>(std::ceil(bounds.right + reach));
    const auto bottom = static_cast<LONG>(std::ceil(bounds.bottom + reach));
    Outside result;
    for (LONG y = 0; y < static_cast<LONG>(kViewHeight); ++y)
        for (LONG x = 0; x < static_cast<LONG>(kViewWidth); ++x)
        {
            if (x >= left && x < right && y >= top && y < bottom)
                continue;
            const size_t at = (static_cast<size_t>(y) * kViewWidth + static_cast<size_t>(x)) * 4u;
            if (std::memcmp(&shown[at], &reference[at], 4u) == 0)
                continue;
            if (result.count++ == 0u)
                result.first = std::format("first ({},{}) shown {:02x}{:02x}{:02x}{:02x} without {:02x}{:02x}{:02x}{:02x}",
                                           x,
                                           y,
                                           shown[at + 3u],
                                           shown[at + 2u],
                                           shown[at + 1u],
                                           shown[at],
                                           reference[at + 3u],
                                           reference[at + 2u],
                                           reference[at + 1u],
                                           reference[at]);
            result.box.left   = (std::min)(result.box.left, x);
            result.box.top    = (std::min)(result.box.top, y);
            result.box.right  = (std::max)(result.box.right, x + 1);
            result.box.bottom = (std::max)(result.box.bottom, y + 1);
        }
    return result;
}

[[nodiscard]] inline std::string BoxText(const Outside& outside)
{
    return outside.count == 0u ? std::string("-") : std::format("({},{})-({},{})", outside.box.left, outside.box.top, outside.box.right, outside.box.bottom);
}

[[nodiscard]] inline uint64_t Hash(const std::vector<uint8_t>& pixels) noexcept
{
    uint64_t hash = 14695981039346656037ull;
    for (const uint8_t byte : pixels)
        hash = (hash ^ byte) * 1099511628211ull;
    return hash;
}

using Tint = void (*)(DxUi::ThemePalette&, D2D1_COLOR_F);
[[nodiscard]] inline std::vector<uint8_t> RenderFocused(GraphicsFixture& gpu, Maker make, Tint tint, D2D1_RECT_F bounds, D2D1_COLOR_F accent);

inline void TestSwatchStaysInsideItsReach(GraphicsFixture& gpu)
{
    struct Size
    {
        float width;
        float height;
    };
    constexpr Size kSizes[]{
        {200.0f, 0.0f}, {200.0f, 2.0f}, {200.0f, 7.0f}, {200.0f, 8.0f}, {200.0f, 40.0f}, {0.0f, 40.0f}, {2.0f, 40.0f}, {7.0f, 40.0f}, {8.0f, 40.0f}};
    size_t failing  = 0u;
    size_t unmarked = 0u;
    for (const Size& size : kSizes)
    {
        const float left                     = 240.0f - size.width * 0.5f;
        const float top                      = 100.0f;
        const D2D1_RECT_F rect               = D2D1::RectF(left, top, left + size.width, top + size.height);
        const std::vector<uint8_t> shown     = Render(gpu, &MakeSwatch, rect);
        const std::vector<uint8_t> reference = Render(gpu, nullptr, rect);
        const Outside outside                = CountOutside(shown, reference, rect);
        std::cout << std::format("  [small bounds] ColorSwatch {} x {} DIP: {} pixel(s) outside bounds + reach, box {}; picture hash {:016x}{}{}\n",
                                 size.width,
                                 size.height,
                                 outside.count,
                                 BoxText(outside),
                                 Hash(shown),
                                 outside.count != 0u ? "; " : "",
                                 outside.first);
        // With the keyboard's focus its ring is around the bounds, whatever their size.
        const Maker focusable = [](DxUi::Panel& parent)
        {
            DxUi::Control* const swatch = MakeSwatch(parent);
            swatch->SetFocusable(true);
            return swatch;
        };
        const std::vector<uint8_t> focused = RenderFocused(gpu, focusable, [](DxUi::ThemePalette&, D2D1_COLOR_F) {}, rect, D2D1::ColorF(0.0f, 0.0f, 0.0f));
        const Outside beyond               = CountOutside(focused, reference, rect);
        const bool marked                  = focused != shown;
        std::cout << std::format("  [small bounds] ColorSwatch {} x {} DIP focused: {} pixel(s) outside bounds + reach, box {}; focus mark drawn {}{}{}\n",
                                 size.width,
                                 size.height,
                                 beyond.count,
                                 BoxText(beyond),
                                 marked,
                                 beyond.count != 0u ? "; " : "",
                                 beyond.first);
        if (outside.count != 0u || beyond.count != 0u)
            ++failing;
        if (! marked)
            ++unmarked;
    }
    Check(unmarked == 0u, "a focused ColorSwatch shows its focus mark at every size");
    Check(failing == 0u, "a ColorSwatch smaller than its inner margin draws nothing outside its bounds grown by the paint reach, focused or not");
    std::cout << "PASS a ColorSwatch smaller than its inner margin stays inside its bounds and the paint reach\n";
}

// The scene that showed the fault: a swatch with no extent in a StackPanel whose layout transition is on is laid out with height
// 0 under child 0; after child 0 goes, no region frame repaints the row the swatch drew beyond the reach.
inline void TestRemovalLeavesNoStraySwatchRow(GraphicsFixture& gpu)
{
    SmallView scene(gpu);
    auto stack  = std::make_unique<DxUi::StackPanel>();
    auto* panel = stack.get();
    auto* first = panel->AddChild<DxUi::Button>(L"Removed");
    panel->AddChild<DxUi::ColorSwatch>(0xFF30C040u);
    panel->SetChildExtent(first, 64.0f);
    panel->SetBounds(D2D1::RectF(8.0f, 8.0f, 328.0f, 232.0f));
    panel->SetLayoutTransitionEnabled(true);
    scene.Frame();
    scene.View().Controls().SetRoot(std::move(stack));
    panel->ApplyLayout();
    for (int frame = 0; frame < 120; ++frame)
        scene.Frame();
    std::vector<uint8_t> last, whole;
    std::vector<std::string> reports;
    uint64_t verifiedBefore = 0u, verifiedAfter = 0u, mismatches = 0u;
    DxUi::Detail::GetPaintRegionVerificationTotalsForTest(verifiedBefore, mismatches);
    {
        const FrameVerifier::Collecting collecting;
        std::unique_ptr<DxUi::Control> taken = panel->TakeChild(0u);
        panel->ApplyLayout();
        for (int frame = 0; frame < 120; ++frame)
            scene.Frame();
        taken.reset();
        last    = scene.Pixels();
        whole   = scene.WholePixels();
        reports = FrameVerifier::Collecting::Reports();
        DxUi::Detail::GetPaintRegionVerificationTotalsForTest(verifiedAfter, mismatches);
    }
    size_t differing = 0u;
    std::string firstDifference;
    for (size_t at = 0u; at + 4u <= last.size() && last.size() == whole.size(); at += 4u)
        if (std::memcmp(&last[at], &whole[at], 4u) != 0 && differing++ == 0u)
            firstDifference = std::format("first ({},{})", (at / 4u) % kViewWidth, (at / 4u) / kViewWidth);
    std::cout << std::format("  [small bounds] removal: {} frame(s) verified, {} verifier report(s), {} pixel(s) of the view differ from a whole repaint {}\n",
                             verifiedAfter - verifiedBefore,
                             reports.size(),
                             differing,
                             firstDifference);
    for (const std::string& report : reports)
        std::cerr << "  frame verifier: " << report << '\n';
    Check(last.size() == whole.size(), "small bounds removal: the pictures have the same size");
    Check(reports.empty(), "a swatch laid out with no height leaves the frame verifier nothing to report after its sibling is taken out");
    Check(differing == 0u, "after the removal the view equals a whole repaint of it");
    std::cout << "PASS a child taken out above a swatch of no height leaves no stray row\n";
}

// The pixels of a focused control's accent at `bounds`: those that differ between two pictures whose themes differ by the accent's
// colour alone (`tint` sets it), so nothing else the control draws counts.
struct AccentInk
{
    size_t count   = 0u;
    size_t outside = 0u; // of them, outside the bounds themselves (no reach)
    size_t aside   = 0u; // of those, left or right of the bounds
    RECT box{LONG_MAX, LONG_MAX, LONG_MIN, LONG_MIN};
};

[[nodiscard]] inline std::vector<uint8_t> RenderFocused(GraphicsFixture& gpu, Maker make, Tint tint, D2D1_RECT_F bounds, D2D1_COLOR_F accent)
{
    SmallView scene(gpu);
    DxUi::ThemePalette theme = ControlMotionCatalog::MakeCatalogTheme(ControlMotionCatalog::CatalogTheme::Light, true);
    tint(theme, accent);
    scene.View().Controls().SetTheme(theme);
    auto root = std::make_unique<DxUi::Panel>();
    root->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(kViewWidth), static_cast<float>(kViewHeight)));
    DxUi::Control* const control = make(*root);
    control->SetBounds(bounds);
    scene.View().Controls().SetRoot(std::move(root));
    scene.Frame();
    scene.View().Controls().SetFocusControl(control, false);
    static_cast<void>(scene.View().DispatchKey(VK_SHIFT, true)); // the keyboard is in use: the focus shows its accent
    static_cast<void>(scene.View().DispatchKey(VK_SHIFT, false));
    Check(control->HasFocus() && scene.View().Controls().IsKeyboardFocusVisible(), "small bounds accent: the control has the keyboard's focus");
    for (int frame = 0; frame < 3; ++frame)
        scene.Frame();
    return scene.WholePixels();
}

[[nodiscard]] inline AccentInk MeasureAccent(GraphicsFixture& gpu, const char* name, Maker make, Tint tint, float width, float height)
{
    const float left                = 240.0f;
    const float top                 = 100.0f;
    const D2D1_RECT_F bounds        = D2D1::RectF(left, top, left + width, top + height);
    const std::vector<uint8_t> red  = RenderFocused(gpu, make, tint, bounds, D2D1::ColorF(1.0f, 0.0f, 0.0f, 1.0f));
    const std::vector<uint8_t> blue = RenderFocused(gpu, make, tint, bounds, D2D1::ColorF(0.0f, 0.0f, 1.0f, 1.0f));
    AccentInk ink;
    for (LONG y = 0; y < static_cast<LONG>(kViewHeight); ++y)
        for (LONG x = 0; x < static_cast<LONG>(kViewWidth); ++x)
        {
            const size_t at = (static_cast<size_t>(y) * kViewWidth + static_cast<size_t>(x)) * 4u;
            if (std::memcmp(&red[at], &blue[at], 4u) == 0)
                continue;
            ++ink.count;
            const bool aside = static_cast<float>(x) < bounds.left || static_cast<float>(x) >= bounds.right;
            if (aside || static_cast<float>(y) < bounds.top || static_cast<float>(y) >= bounds.bottom)
                ++ink.outside;
            if (aside)
                ++ink.aside;
            ink.box.left   = (std::min)(ink.box.left, x);
            ink.box.top    = (std::min)(ink.box.top, y);
            ink.box.right  = (std::max)(ink.box.right, x + 1);
            ink.box.bottom = (std::max)(ink.box.bottom, y + 1);
        }
    std::cout << std::format("  [small bounds] {} accent at {} x {} DIP: {} pixel(s), {} outside the bounds ({} of them left or right), box {}; hash {:016x}\n",
                             name,
                             width,
                             height,
                             ink.count,
                             ink.outside,
                             ink.aside,
                             ink.count == 0u ? std::string("-")
                                             : std::format("({},{})-({},{}) from the bounds' corner",
                                                           ink.box.left - static_cast<LONG>(left),
                                                           ink.box.top - static_cast<LONG>(top),
                                                           ink.box.right - static_cast<LONG>(left),
                                                           ink.box.bottom - static_cast<LONG>(top)),
                             Hash(red));
    return ink;
}

// The bar at the bottom of a TextField whose focus shows: 4 DIP in from each side, so it has room only beyond 8 DIP of width, and
// 2 DIP tall, or as tall as a field with less.
inline void TestTextFieldAccentStaysInsideSmallBounds(GraphicsFixture& gpu)
{
    const Maker make = [](DxUi::Panel& parent) -> DxUi::Control* { return parent.AddChild<DxUi::TextField>(); };
    const Tint tint  = [](DxUi::ThemePalette& theme, D2D1_COLOR_F color) { theme.accent = color; };
    size_t failing   = 0u;
    for (const float width : {0.0f, 2.0f, 3.0f, 7.0f, 8.0f, 9.0f})
    {
        const AccentInk ink = MeasureAccent(gpu, "TextField", make, tint, width, 40.0f);
        if (ink.outside != 0u || (ink.count != 0u) != (width > 8.0f))
            ++failing;
    }
    for (const float height : {0.0f, 1.0f, 2.0f, 3.0f, 7.0f, 40.0f})
    {
        const AccentInk ink = MeasureAccent(gpu, "TextField", make, tint, 200.0f, height);
        if (ink.outside != 0u || ink.count != static_cast<size_t>(192.0f * (std::min)(height, 2.0f)))
            ++failing;
    }
    Check(failing == 0u, "a focused TextField draws its accent bar only where its bounds leave it room, and nothing of it outside them");
    std::cout << "PASS a focused TextField's accent bar stays inside small bounds\n";
}

// The Modern ComboBox's accent: 3 DIP in from the top and the bottom, so it has room only beyond 6 DIP of height. It keeps its 3 DIP
// of width at 3 DIP from the left edge whatever the width (measured here, not judged).
inline void TestComboBoxAccentStaysInsideSmallHeights(GraphicsFixture& gpu)
{
    const Maker make = [](DxUi::Panel& parent) -> DxUi::Control*
    {
        auto* const combo = parent.AddChild<DxUi::ComboBox>();
        combo->SetVariant(DxUi::ComboBoxVariant::Modern);
        return combo;
    };
    const Tint tint = [](DxUi::ThemePalette& theme, D2D1_COLOR_F color) { theme.focusStroke = color; };
    size_t failing  = 0u;
    for (const float height : {0.0f, 2.0f, 3.0f, 5.0f, 6.0f, 7.0f, 40.0f})
    {
        const AccentInk ink = MeasureAccent(gpu, "ComboBox", make, tint, 200.0f, height);
        if (ink.outside != 0u || (ink.count != 0u) != (height > 6.0f))
            ++failing;
    }
    for (const float width : {0.0f, 2.0f, 3.0f, 7.0f})
        static_cast<void>(MeasureAccent(gpu, "ComboBox", make, tint, width, 40.0f));
    Check(failing == 0u, "a focused Modern ComboBox draws its accent only where its height leaves it room, and nothing of it above or below its bounds");
    std::cout << "PASS a focused Modern ComboBox's accent stays inside small heights\n";
}

// A measure, not a gate: each control of the motion catalog made small and plain, at 0 x 0, 3 x 3 and 7 x 7 DIP in the middle of
// the view; a line for each that draws outside its bounds grown by the reach.
inline void MeasureOtherControls(GraphicsFixture& gpu)
{
    std::vector<Maker> makes;
    std::vector<const char*> names;
    for (const ControlMotionCatalog::Row& row : ControlMotionCatalog::kRows)
        if (std::find(makes.begin(), makes.end(), row.make) == makes.end())
        {
            makes.push_back(row.make);
            names.push_back(row.name);
        }
    size_t drawing = 0u;
    for (size_t index = 0u; index < makes.size(); ++index)
        for (const float extent : {0.0f, 3.0f, 7.0f})
        {
            const D2D1_RECT_F rect               = D2D1::RectF(240.0f, 100.0f, 240.0f + extent, 100.0f + extent);
            const std::vector<uint8_t> shown     = Render(gpu, makes[index], rect);
            const std::vector<uint8_t> reference = Render(gpu, nullptr, rect);
            const Outside outside                = CountOutside(shown, reference, rect);
            if (outside.count == 0u)
                continue;
            ++drawing;
            std::cout << std::format("  [small bounds others] \"{}\" at {} x {} DIP: {} pixel(s) outside bounds + reach, box {}; {}\n",
                                     names[index],
                                     extent,
                                     extent,
                                     outside.count,
                                     BoxText(outside),
                                     outside.first);
        }
    std::cout << std::format(
        "[small bounds others] {} catalog controls at 0, 3 and 7 DIP: {} (control, size) pair(s) draw outside bounds + reach\n", makes.size(), drawing);
}

inline void RunAll(GraphicsFixture& gpu)
{
    TestSwatchStaysInsideItsReach(gpu);
    TestRemovalLeavesNoStraySwatchRow(gpu);
    TestTextFieldAccentStaysInsideSmallBounds(gpu);
    TestComboBoxAccentStaysInsideSmallHeights(gpu);
}

// One test by name, or "all"; 0 when it ran.
inline int Run(GraphicsFixture& gpu, std::wstring_view name)
{
    if (name == L"all")
        RunAll(gpu);
    else if (name == L"swatch")
        TestSwatchStaysInsideItsReach(gpu);
    else if (name == L"scene")
        TestRemovalLeavesNoStraySwatchRow(gpu);
    else if (name == L"textfield")
        TestTextFieldAccentStaysInsideSmallBounds(gpu);
    else if (name == L"combobox")
        TestComboBoxAccentStaysInsideSmallHeights(gpu);
    else if (name == L"others")
        MeasureOtherControls(gpu);
    else
        return 1;
    return 0;
}
} // namespace SmallBoundsPaintTests
