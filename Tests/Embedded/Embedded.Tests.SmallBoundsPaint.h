#pragma once
// A control laid out smaller than its own inner margins stays inside its bounds plus the library's paint reach
// (Detail::kLibraryPaintReachDip, the margin every region frame grants a control around its bounds): a pixel drawn beyond it is
// repainted by no region frame and stays on screen when the control moves or goes. Included once from Embedded.Tests.Embedded.cpp
// after the reset model call tests; uses Check, Hr and StoppedTestClock from there. The Embedded suite runs RunAll, and alone
// `DxUi.EmbeddedTests.exe --test-small-bounds-paint [swatch|scene|others]` (WARP, no window, 96 DPI so a DIP is a pixel).
//
// - swatch: a ColorSwatch alone in a 480 x 240 view, at bounds in the middle of the view of height 0, 2, 7, 8 and 40 DIP with
//   width 200, and of width 0, 2, 7 and 8 with height 40: every pixel outside the bounds grown by the reach equals the same
//   pixel of the view without the swatch. The picture of each size is hashed (the hashes of 8 and 40 DIP do not change).
// - scene: a StackPanel with its layout transition on, a Button of extent 64 and a ColorSwatch given no extent (laid out with
//   height 0 under the Button); the Button is taken out and the panel laid out again: the frame verifier reports nothing and,
//   after the last frame, the view equals a whole repaint of it.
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

inline void TestSwatchStaysInsideItsReach(GraphicsFixture& gpu)
{
    struct Size
    {
        float width;
        float height;
    };
    constexpr Size kSizes[]{
        {200.0f, 0.0f}, {200.0f, 2.0f}, {200.0f, 7.0f}, {200.0f, 8.0f}, {200.0f, 40.0f}, {0.0f, 40.0f}, {2.0f, 40.0f}, {7.0f, 40.0f}, {8.0f, 40.0f}};
    size_t failing = 0u;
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
        if (outside.count != 0u)
            ++failing;
    }
    Check(failing == 0u, "a ColorSwatch smaller than its inner margin draws nothing outside its bounds grown by the paint reach");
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
    else if (name == L"others")
        MeasureOtherControls(gpu);
    else
        return 1;
    return 0;
}
} // namespace SmallBoundsPaintTests
