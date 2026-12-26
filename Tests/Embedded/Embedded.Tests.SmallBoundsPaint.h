#pragma once
// A control laid out smaller than its own inner margins stays inside its bounds plus the library's paint reach
// (Detail::kLibraryPaintReachDip, the margin every region frame grants a control around its bounds): a pixel drawn beyond it is
// repainted by no region frame and stays on screen when the control moves or goes. Included once from Embedded.Tests.Embedded.cpp
// after the reset model call tests; uses Check, Hr and StoppedTestClock from there. The Embedded suite runs RunAll, and alone
// `DxUi.EmbeddedTests.exe --test-small-bounds-paint [swatch|scene|textfield|combobox|report|reportcatalog|reportoracle|mark|
// reporttext|hover|places|transition|others]` (WARP, no window, 96 DPI so a DIP is a pixel).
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
// - report, reportcatalog, reportoracle: a Debug build tells the developer, through the diagnostics sink, that a control paints
//   outside its bounds; a Release build says nothing. report: one message at the paint where a Toggle starts to be outside, none
//   until it was inside again. reportcatalog: no message from any row of the motion catalog at its usual bounds but the MenuBar's, whose item is wider than its
//   bar. reportoracle: at 0 x 0, 3 x 3 and 7 x 7 DIP every control reported draws pixels outside, and the controls the message misses are a fixed list.
// - mark: a Debug build draws an outline and one line of text over each control reported (Diagnostics::paintBoundsMark, which
//   this program turns off for every other test); it goes with its cause, follows a move or a scroll, costs no whole frame while
//   it does not change, and there are 16 at most. A Release build draws none.
// - reporttext: the message says that the part outside is not repainted for shapes alone, and that every change repaints the whole
//   view for text outside too or below a panel that declares no extent; the frames after it agree.
// - notoutside: shapes under a clip of the control's render effect, under a transform of its own paint (at five scales, below a
//   translated panel), around a child's paint, and a Slider's touch halo: reported where they are, not where their box is.
// - hover: a control outside only while hovered: one message at the same bounds, the mark each time, no allocation from the second
//   time on, a second message once it had room and lost it.
// - places: a control on a hidden panel takes none of the 16 places, and a place that frees goes to a control outside without one.
// - transition: no mark while a PageHost away from the view's origin moves from a page to the next one, the mark back at the landing.
// - others (a measure, not part of RunAll): each control of the motion catalog at bounds of 0 x 0, 3 x 3 and 7 x 7 DIP in the
//   middle of the view: one line for each that draws outside its bounds grown by the reach.
#include "Controls/DxUi.Internal.h"
#include "Support.Tests.ControlMotionRows.h"
#include "Support.Tests.FrameVerifier.h"
#include "Support/WorkCounters.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <iostream>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace DxUi
{
// The shared helpers of src/Controls/DxUi.Controls.cpp a Debug build notes shapes in.
void FillRectangleWithColor(ControlHost& host, const D2D1_RECT_F& rect, const D2D1_COLOR_F& color) noexcept;
} // namespace DxUi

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

#if defined(_DEBUG)
constexpr bool kReportsPaintOutsideBounds = true;
#else
constexpr bool kReportsPaintOutsideBounds = false;
#endif

// The messages about a control that paints outside its bounds, taken from the diagnostics sink while one lives.
class PaintReports
{
public:
    PaintReports() noexcept : _previous(DxUi::Diagnostics::sink)
    {
        Held().clear();
        DxUi::Diagnostics::sink = [](std::wstring_view level, std::wstring_view message) noexcept
        {
            if (message.find(L"paints outside its bounds") != std::wstring_view::npos)
                Held().push_back(std::wstring(level) + L": " + std::wstring(message));
        };
    }
    PaintReports(const PaintReports&)            = delete;
    PaintReports& operator=(const PaintReports&) = delete;
    PaintReports(PaintReports&&)                 = delete;
    PaintReports& operator=(PaintReports&&)      = delete;
    ~PaintReports()
    {
        DxUi::Diagnostics::sink = _previous;
    }
    [[nodiscard]] static std::vector<std::wstring> Take()
    {
        return std::exchange(Held(), {});
    }

private:
    [[nodiscard]] static std::vector<std::wstring>& Held() noexcept
    {
        static std::vector<std::wstring> held;
        return held;
    }
    DxUi::Diagnostics::Sink _previous;
};

// The messages are ASCII but for a control's text, which is printed as '?' where it is not.
[[nodiscard]] inline std::string Narrow(std::wstring_view text)
{
    std::string narrow;
    for (const wchar_t unit : text)
        narrow.push_back(unit < 0x80 ? static_cast<char>(unit) : '?');
    return narrow;
}

// The size a message tells the developer to give ("give it at least W x H DIP").
[[nodiscard]] inline D2D1_SIZE_F SizeToGive(const std::wstring& message)
{
    constexpr std::wstring_view kBefore = L"give it at least ";
    const size_t at                     = message.find(kBefore);
    if (at == std::wstring::npos)
        return {};
    const wchar_t* const from = message.c_str() + at + kBefore.size();
    wchar_t* end              = nullptr;
    const float width         = std::wcstof(from, &end);
    if (std::wstring_view(end).substr(0u, 3u) != L" x ")
        return {};
    return D2D1::SizeF(width, std::wcstof(end + 3, nullptr));
}

// The box a message says the control drew ("It drew: left L, top T, W x H DIP").
[[nodiscard]] inline D2D1_RECT_F BoxDrawn(const std::wstring& message)
{
    constexpr std::wstring_view kBefore = L"It drew: left ";
    const size_t at                     = message.find(kBefore);
    if (at == std::wstring::npos)
        return {};
    float value[4]{};
    const wchar_t* from = message.c_str() + at + kBefore.size();
    for (float& number : value)
    {
        while (*from != L'\0' && *from != L'-' && (*from < L'0' || *from > L'9'))
            ++from;
        wchar_t* end = nullptr;
        number       = std::wcstof(from, &end);
        from         = end;
    }
    return D2D1::RectF(value[0], value[1], value[0] + value[2], value[1] + value[3]);
}

inline void TestReportComesOnceUntilInside(GraphicsFixture& gpu)
{
    const PaintReports reports;
    SmallView scene(gpu);
    auto root = std::make_unique<DxUi::Panel>();
    root->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(kViewWidth), static_cast<float>(kViewHeight)));
    auto* const toggle = root->AddChild<DxUi::Toggle>(L"Motion");
    toggle->SetAccessibleAutomationId(L"motion-toggle");
    toggle->SetBounds(D2D1::RectF(240.0f, 100.0f, 240.0f, 100.0f));
    scene.View().Controls().SetRoot(std::move(root));

    // How many messages three frames and two whole repaints at `size` bring.
    std::wstring last;
    const auto paint = [&](D2D1_SIZE_F size)
    {
        toggle->SetBounds(D2D1::RectF(240.0f, 100.0f, 240.0f + size.width, 100.0f + size.height));
        for (int frame = 0; frame < 3; ++frame)
            scene.Frame();
        for (int repaint = 0; repaint < 2; ++repaint)
            static_cast<void>(scene.WholePixels());
        const std::vector<std::wstring> taken = PaintReports::Take();
        if (! taken.empty())
            last = taken.back();
        return taken.size();
    };
    constexpr size_t kOnce = kReportsPaintOutsideBounds ? 1u : 0u;
    const size_t squeezed  = paint(D2D1::SizeF(0.0f, 0.0f));
    std::cout << "  [paint report] a Toggle at 0 x 0 DIP: " << squeezed << " message(s)\n" << Narrow(last) << '\n';
    Check(squeezed == kOnce, "a Toggle at 0 x 0 is reported once in a Debug build, at its first paint, and never in a Release build");
    if constexpr (kReportsPaintOutsideBounds)
    {
        for (const std::wstring_view part : {std::wstring_view(L"warning: "),
                                             std::wstring_view(L"DxUi::Toggle \"Motion\""),
                                             std::wstring_view(L"motion-toggle"),
                                             std::wstring_view(L"DxUi::Panel"),
                                             std::wstring_view(L"left 240, top 100, 0 x 0 DIP"),
                                             std::wstring_view(L"3 DIP around"),
                                             std::wstring_view(L"above"),
                                             std::wstring_view(L"below"),
                                             std::wstring_view(L"SetVisible(false)")})
            if (last.find(part) == std::wstring::npos)
            {
                std::cout << "  the message does not say: " << Narrow(part) << '\n';
                Check(false, "the message names the control, its bounds, what it drew and how to fix it");
            }
        Check(std::ranges::count(last, L'\n') < 12, "the message is under a dozen lines");
        const D2D1_SIZE_F size = SizeToGive(last);
        Check(size.width > 0.0f && size.height > 0.0f, "the message says the size to give");
        Check(paint(size) == 0u, "a Toggle given the size the message says is not reported");
    }
    Check(paint(D2D1::SizeF(160.0f, 36.0f)) == 0u, "a Toggle at its usual size is not reported");
    Check(paint(D2D1::SizeF(0.0f, 0.0f)) == kOnce, "a Toggle squeezed again after a paint inside its bounds is reported once more");
    Check(paint(D2D1::SizeF(1.0f, 1.0f)) == 0u, "a Toggle that stays outside is not reported again");
    // Its render effects skip its paint, or clip it to its bounds: nothing it draws shows outside.
    Check(paint(D2D1::SizeF(160.0f, 36.0f)) == 0u, "a Toggle at its usual size is not reported (before the effects)");
    toggle->SetOpacity(0.0f);
    Check(paint(D2D1::SizeF(0.0f, 0.0f)) == 0u, "a Toggle whose opacity skips its paint is not reported");
    toggle->SetOpacity(1.0f);
    Check(paint(D2D1::SizeF(0.0f, 0.0f)) == kOnce, "a Toggle shown again outside its bounds is reported");
    std::cout << "PASS a control that paints outside its bounds is reported once until it paints inside them\n";
}

// The test against false reports: each row of the motion catalog at the catalog's bounds, before, during and after its change, and
// each of its controls at rest at fractional scales, where borders and rings land on whole device pixels.
inline void TestCatalogAtUsualBoundsIsNotReported(GraphicsFixture& gpu)
{
    const PaintReports reports;
    size_t reported    = 0u;
    size_t menuBars    = 0u;
    const auto collect = [&](const char* name, std::string_view when)
    {
        for (const std::wstring& message : PaintReports::Take())
        {
            // The MenuBar rows' item is wider than their bar: its highlight goes outside, which each row's scene is told once.
            if (when == "through its change" && message.find(L"Control: DxUi::MenuBar,") != std::wstring::npos)
            {
                ++menuBars;
                continue;
            }
            ++reported;
            std::cout << "  [paint report] \"" << name << "\" " << when << ":\n" << Narrow(message) << '\n';
        }
    };
    std::set<Maker> atScales;
    for (const ControlMotionCatalog::Row& row : ControlMotionCatalog::kRows)
    {
        {
            ControlMotionCatalog::Scene scene;
            ControlMotionCatalog::Build(scene, row, gpu);
            for (const bool on : {true, false})
            {
                row.apply(scene, on);
                ControlMotionCatalog::Settle(scene, 1'000u);
            }
            collect(row.name, "through its change");
        }
        if (! atScales.insert(row.make).second)
            continue;
        for (const float dpi : {96.0f, 120.0f, 144.0f, 150.5f, 168.0f, 192.0f})
        {
            SmallView scene(gpu);
            auto root = std::make_unique<DxUi::Panel>();
            row.make(*root)->SetBounds(D2D1::RectF(10.3f, 10.3f, 170.3f, 46.3f));
            scene.View().Controls().SetRoot(std::move(root));
            Hr(scene.View().Prepare(kViewWidth, kViewHeight, dpi), "paint report frame at a scale");
            collect(row.name, std::format("at {} DPI", dpi));
        }
    }
    std::cout << std::format(
        "  [paint report] {} catalog rows and {} controls at 6 scales: {} message(s)\n", ControlMotionCatalog::kRows.size(), atScales.size(), reported);
    Check(menuBars == (kReportsPaintOutsideBounds ? 3u : 0u), "the three MenuBar rows, whose item is wider than its bar, are reported once each");
    Check(reported == 0u, "no other control of the motion catalog is reported at its usual bounds");
    std::cout << "PASS no control at its usual bounds is reported\n";
}

// The marks drawn while one lives.
class PaintMarksOn
{
public:
    PaintMarksOn() noexcept : _previous(DxUi::Diagnostics::paintBoundsMark.exchange(true))
    {
    }
    PaintMarksOn(const PaintMarksOn&)            = delete;
    PaintMarksOn& operator=(const PaintMarksOn&) = delete;
    PaintMarksOn(PaintMarksOn&&)                 = delete;
    PaintMarksOn& operator=(PaintMarksOn&&)      = delete;
    ~PaintMarksOn()
    {
        DxUi::Diagnostics::paintBoundsMark.store(_previous);
    }

private:
    bool _previous;
};

[[nodiscard]] inline bool IsMarkPixel(const std::vector<uint8_t>& pixels, LONG x, LONG y) noexcept
{
    constexpr uint8_t kMagenta[4]{0xFFu, 0x00u, 0xFFu, 0xFFu}; // BGRA
    return std::memcmp(&pixels[(static_cast<size_t>(y) * kViewWidth + static_cast<size_t>(x)) * 4u], kMagenta, 4u) == 0;
}

[[nodiscard]] inline size_t CountMarkPixels(const std::vector<uint8_t>& pixels) noexcept
{
    size_t count = 0u;
    for (LONG y = 0; y < static_cast<LONG>(kViewHeight); ++y)
        for (LONG x = 0; x < static_cast<LONG>(kViewWidth); ++x)
            count += IsMarkPixel(pixels, x, y) ? 1u : 0u;
    return count;
}

// Whether the 2 pixel outline around `inside` (whole DIPs) is all there, and the label's box under or above it.
[[nodiscard]] inline bool HasMark(const std::vector<uint8_t>& pixels, RECT inside, bool labelBelow = true) noexcept
{
    for (LONG ring = 1; ring <= 2; ++ring)
    {
        for (LONG x = inside.left - ring; x < inside.right + ring; ++x)
            if (! IsMarkPixel(pixels, x, inside.top - ring) || ! IsMarkPixel(pixels, x, inside.bottom + ring - 1))
                return false;
        for (LONG y = inside.top - ring; y < inside.bottom + ring; ++y)
            if (! IsMarkPixel(pixels, inside.left - ring, y) || ! IsMarkPixel(pixels, inside.right + ring - 1, y))
                return false;
    }
    // The label's own box, a pixel in from its corner, before its text starts.
    return IsMarkPixel(pixels, inside.left - 1, labelBelow ? inside.bottom + 5 : inside.top - 6);
}

// An application's own panel, which declares no extent.
class PlainApplicationPanel final : public DxUi::Panel
{
public:
    PlainApplicationPanel()                                        = default;
    PlainApplicationPanel(const PlainApplicationPanel&)            = delete;
    PlainApplicationPanel& operator=(const PlainApplicationPanel&) = delete;
    PlainApplicationPanel(PlainApplicationPanel&&)                 = delete;
    PlainApplicationPanel& operator=(PlainApplicationPanel&&)      = delete;
    ~PlainApplicationPanel() override                              = default;
};

// A panel with a declared extent whose paint is `draw`, then its children, then `drawAfter`.
class ShapeProbe final : public DxUi::Panel
{
public:
    using Draw = void (*)(DxUi::ControlHost&, const DxUi::Control&);
    ShapeProbe()
    {
        DeclarePaintOverhang();
        DeclareHitTestReported();
    }
    ShapeProbe(const ShapeProbe&)            = delete;
    ShapeProbe& operator=(const ShapeProbe&) = delete;
    ShapeProbe(ShapeProbe&&)                 = delete;
    ShapeProbe& operator=(ShapeProbe&&)      = delete;
    ~ShapeProbe() override                   = default;
    void Paint(DxUi::ControlHost& host) const override
    {
        if (draw)
            draw(host, *this);
        DxUi::Panel::Paint(host);
        if (drawAfter)
            drawAfter(host, *this);
    }
    Draw draw      = nullptr;
    Draw drawAfter = nullptr;
};

inline void TestMarkIsDrawnWhileOutside(GraphicsFixture& gpu)
{
    constexpr bool kMarks = kReportsPaintOutsideBounds;
    const PaintReports reports;
    const PaintMarksOn on;
    const D2D1_RECT_F tiny  = D2D1::RectF(240.0f, 100.0f, 240.0f, 100.0f);
    const D2D1_RECT_F usual = D2D1::RectF(240.0f, 100.0f, 400.0f, 136.0f);
    // A Toggle at 0 x 0 draws (201,90)-(235,110), so its mark goes around (201,90)-(240,110).
    constexpr RECT kMarked{201, 90, 240, 110};

    struct Marked
    {
        explicit Marked(GraphicsFixture& fixture) : scene(fixture)
        {
            auto held = std::make_unique<DxUi::Panel>();
            held->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(kViewWidth), static_cast<float>(kViewHeight)));
            root   = held.get();
            other  = root->AddChild<DxUi::Button>(L"Other");
            toggle = root->AddChild<DxUi::Toggle>(L"Motion");
            other->SetBounds(D2D1::RectF(10.0f, 10.0f, 90.0f, 40.0f));
            scene.View().Controls().SetRoot(std::move(held));
        }
        Marked(const Marked&)            = delete;
        Marked& operator=(const Marked&) = delete;
        Marked(Marked&&)                 = delete;
        Marked& operator=(Marked&&)      = delete;
        ~Marked()                        = default;
        std::vector<uint8_t> Frames()
        {
            for (int frame = 0; frame < 3; ++frame)
                scene.Frame();
            return scene.Pixels();
        }
        SmallView scene;
        DxUi::Panel* root    = nullptr;
        DxUi::Button* other  = nullptr;
        DxUi::Toggle* toggle = nullptr;
    };

    std::vector<uint8_t> plain;
    {
        DxUi::Diagnostics::paintBoundsMark.store(false);
        Marked marked(gpu);
        marked.toggle->SetBounds(tiny);
        plain = marked.Frames();
        DxUi::Diagnostics::paintBoundsMark.store(true);
        Check(CountMarkPixels(plain) == 0u, "with the switch off no pixel of a mark is drawn");
    }
    {
        Marked marked(gpu);
        marked.toggle->SetBounds(tiny);
        const std::vector<uint8_t> shown = marked.Frames();
        std::cout << std::format("  [paint mark] a Toggle at 0 x 0 DIP: {} pixel(s) of the mark's colour\n", CountMarkPixels(shown));
        Check((CountMarkPixels(shown) != 0u) == kMarks, "a Toggle at 0 x 0 is marked in a Debug build only");
#if defined(_DEBUG)
        Check(DxUi::PaintExtentAccess::PaintMarkLabel(marked.scene.View().Controls(), *marked.toggle)
                  .starts_with(L"DxUi::Toggle: bounds 0 x 0, draws 34 x 20 (paints outside its bounds"),
              "the label starts with the class and the two sizes, which a narrow view does not cut");
#endif
        Check(HasMark(shown, kMarked) == kMarks, "the mark's outline is around what the control drew and its bounds, its label under it");
        Check(kMarks || shown == plain, "a Release build's picture is the one without the mark");
        Check(shown == marked.scene.WholePixels(), "the marked picture equals a whole repaint of it");

        // Another control changes: a region frame, the mark untouched.
        {
            const DxUi::Detail::WorkCounterScope work;
            marked.other->SetText(L"Changed");
            const std::vector<uint8_t> after = marked.Frames();
            const auto frame                 = work.Delta().frame;
            Check(frame.paintRegionFull == 0u && frame.paintRegionRects != 0u, "with a mark in place a change of another control paints a region frame");
            Check(CountMarkPixels(after) == CountMarkPixels(shown) && HasMark(after, kMarked) == kMarks, "the mark's pixels stay");
            Check(after == marked.scene.WholePixels(), "the region frame equals a whole repaint");
        }
        // A region frame that crosses the label.
        {
            marked.other->SetBounds(D2D1::RectF(190.0f, 105.0f, 270.0f, 135.0f));
            static_cast<void>(marked.Frames());
            const DxUi::Detail::WorkCounterScope work;
            marked.other->SetText(L"Again");
            const std::vector<uint8_t> after = marked.Frames();
            Check(work.Delta().frame.paintRegionFull == 0u, "a change of a control under the mark paints a region frame");
            Check(HasMark(after, kMarked) == kMarks && after == marked.scene.WholePixels(), "the part of the mark inside the region is drawn again");
        }
        // Moved, still too small.
        marked.toggle->SetBounds(D2D1::RectF(140.0f, 160.0f, 140.0f, 160.0f));
        const std::vector<uint8_t> moved = marked.Frames();
        Check(HasMark(moved, {101, 150, 140, 170}) == kMarks && ! HasMark(moved, kMarked), "the mark follows a control that moved");
        Check(moved == marked.scene.WholePixels(), "after the move the view equals a whole repaint of it");
        // No room below: the label goes above.
        marked.toggle->SetBounds(D2D1::RectF(140.0f, 225.0f, 140.0f, 225.0f));
        Check(HasMark(marked.Frames(), {101, 215, 140, 235}, false) == kMarks, "a mark at the view's bottom has its label above");
    }
    // Whatever takes the cause away takes the mark away, everywhere in the view.
    const auto goes = [&](const char* what, auto&& change)
    {
        Marked marked(gpu);
        marked.toggle->SetBounds(tiny);
        Check((CountMarkPixels(marked.Frames()) != 0u) == kMarks, "the control is marked before its cause goes");
        change(marked);
        const std::vector<uint8_t> after = marked.Frames();
        Check(CountMarkPixels(after) == 0u, what);
        Check(after == marked.scene.WholePixels(), what);
    };
    goes("no pixel of the mark is left once the control has its usual size", [&](Marked& marked) { marked.toggle->SetBounds(usual); });
    goes("no pixel of the mark is left once the control is hidden", [](Marked& marked) { marked.toggle->SetVisible(false); });
    goes("no pixel of the mark is left once the control's parent is hidden", [](Marked& marked) { marked.root->SetVisible(false); });
    goes("no pixel of the mark is left once the control is destroyed", [](Marked& marked) { marked.root->TakeChild(1u).reset(); });
    goes("no pixel of the mark is left at the next frame after the switch is turned off",
         [](Marked& marked)
    {
        DxUi::Diagnostics::paintBoundsMark.store(false);
        marked.other->SetText(L"Changed");
    });
    DxUi::Diagnostics::paintBoundsMark.store(true);

    // Under a viewport that scrolls: the mark follows, and goes when the control is scrolled out.
    {
        SmallView scene(gpu);
        auto root = std::make_unique<DxUi::Panel>();
        root->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(kViewWidth), static_cast<float>(kViewHeight)));
        auto* const scroll = root->AddChild<DxUi::ScrollPanel>();
        scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 400.0f, 200.0f));
        scroll->SetContentHeight(1000.0f);
        scroll->AddChild<DxUi::Toggle>(L"Motion")->SetBounds(tiny);
        scene.View().Controls().SetRoot(std::move(root));
        const auto frames = [&](float offset)
        {
            scroll->SetScrollOffset(offset);
            for (int frame = 0; frame < 60; ++frame)
                scene.Frame();
            return scene.Pixels();
        };
        Check(HasMark(frames(0.0f), kMarked) == kMarks, "a control inside a ScrollPanel is marked");
        const std::vector<uint8_t> scrolled = frames(40.0f);
        Check(HasMark(scrolled, {201, 50, 240, 70}) == kMarks && ! HasMark(scrolled, kMarked), "the mark scrolls with its control");
        Check(scrolled == scene.WholePixels(), "after the scroll the view equals a whole repaint of it");
        Check(CountMarkPixels(frames(400.0f)) == 0u, "no pixel of the mark is left once its control is scrolled out");
        Check(HasMark(frames(0.0f), kMarked) == kMarks, "the mark is back once its control is scrolled in");
    }
    // Below a panel that declares no extent (an application's own class).
    {
        SmallView scene(gpu);
        auto root = std::make_unique<PlainApplicationPanel>();
        root->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(kViewWidth), static_cast<float>(kViewHeight)));
        root->AddChild<DxUi::Toggle>(L"Motion")->SetBounds(tiny);
        scene.View().Controls().SetRoot(std::move(root));
        scene.Frame();
        Check(HasMark(scene.Pixels(), kMarked) == kMarks, "a control below an undeclared panel is marked");
    }
    static_cast<void>(PaintReports::Take());
    {
        SmallView scene(gpu);
        auto root = std::make_unique<DxUi::Panel>();
        root->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(kViewWidth), static_cast<float>(kViewHeight)));
        for (int index = 0; index < 17; ++index)
        {
            const float x = 60.0f + 50.0f * static_cast<float>(index % 6);
            const float y = 30.0f + 60.0f * static_cast<float>(index / 6);
            root->AddChild<DxUi::Toggle>(L"Motion")->SetBounds(D2D1::RectF(x, y, x, y));
        }
        scene.View().Controls().SetRoot(std::move(root));
        for (int frame = 0; frame < 3; ++frame)
            scene.Frame();
        const size_t told = PaintReports::Take().size();
        Check(told == (kMarks ? 17u : 0u), "seventeen controls outside their bounds are seventeen reports");
#if defined(_DEBUG)
        Check(DxUi::PaintExtentAccess::PaintMarkCount(scene.View().Controls()) == 16u, "and sixteen marks");
#endif
    }
    std::cout << "PASS a control that paints outside its bounds is marked in its view while it does\n";
}

// What the message says of the part outside: true of shapes alone, and of a control whose every change repaints the whole view.
inline void TestReportSaysHowTheOutsideIsRepainted(GraphicsFixture& gpu)
{
    const PaintReports reports;
    const auto messageOf = [&](std::unique_ptr<DxUi::Panel> root, Maker make)
    {
        SmallView scene(gpu);
        root->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(kViewWidth), static_cast<float>(kViewHeight)));
        DxUi::Control* const shown = make(*root);
        shown->SetBounds(D2D1::RectF(240.0f, 100.0f, 240.0f, 100.0f));
        scene.View().Controls().SetRoot(std::move(root));
        for (int frame = 0; frame < 3; ++frame)
            scene.Frame();
        const std::vector<std::wstring> taken = PaintReports::Take();
        Check(taken.size() == (kReportsPaintOutsideBounds ? 1u : 0u), "one message for a control outside its bounds in a Debug build");
        // What the sentence speaks of: whether a change of the control alone repaints the whole view.
        const DxUi::Detail::WorkCounterScope work;
        const FrameVerifier::Collecting collecting; // the part left behind is what the sentence says
        shown->SetBounds(D2D1::RectF(250.0f, 100.0f, 250.0f, 100.0f));
        scene.Frame();
        return std::pair(taken.empty() ? std::wstring() : taken.front(), work.Delta().frame.paintRegionFull != 0u);
    };
    constexpr std::wstring_view kStays = L"the part outside is not repainted when it changes, moves or goes";
    constexpr std::wstring_view kWhole = L"every change of it repaints the whole view, which is slow";
    const auto says                    = [&](const std::pair<std::wstring, bool>& got, bool whole, const char* what)
    {
        if constexpr (kReportsPaintOutsideBounds)
        {
            std::cout << "  [paint report] " << what << ":\n" << Narrow(got.first) << '\n';
            Check((got.first.find(kStays) != std::wstring::npos) == ! whole && (got.first.find(kWhole) != std::wstring::npos) == whole, what);
            Check(got.first.find(L"it paints over its neighbours") != std::wstring::npos, "the message says that it paints over its neighbours");
        }
        Check(got.second == whole, what);
    };
    const Maker checkbox = [](DxUi::Panel& parent) -> DxUi::Control* { return parent.AddChild<DxUi::Checkbox>(L""); };
    const Maker toggle   = [](DxUi::Panel& parent) -> DxUi::Control* { return parent.AddChild<DxUi::Toggle>(L"Motion"); };
    says(messageOf(std::make_unique<DxUi::Panel>(), checkbox), false, "shapes alone outside: the part outside is not repainted");
    says(messageOf(std::make_unique<DxUi::Panel>(), toggle), true, "text outside too: every change repaints the whole view");
    says(messageOf(std::make_unique<PlainApplicationPanel>(), checkbox), true, "below a panel that declares no extent: every change repaints the whole view");
    std::cout << "PASS the message says how the part outside is repainted\n";
}

// A control outside only while hovered: one message for its bounds, the mark at each hover, no allocation from the second one on.
inline void TestHoverOutsideIsToldOnce(GraphicsFixture& gpu)
{
    constexpr bool kMarks  = kReportsPaintOutsideBounds;
    constexpr size_t kOnce = kMarks ? 1u : 0u;
    const PaintReports reports;
    const PaintMarksOn on;
    {
        SmallView scene(gpu);
        auto root = std::make_unique<DxUi::Panel>();
        root->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(kViewWidth), static_cast<float>(kViewHeight)));
        auto* const bar = root->AddChild<DxUi::MenuBar>();
        bar->SetItems({DxUi::MenuBarItem{.text = L"An item wider than its bar", .mnemonic = L'A', .enabled = true}});
        bar->SetBounds(D2D1::RectF(100.0f, 60.0f, 140.0f, 96.0f));
        scene.View().Controls().SetRoot(std::move(root));
        const auto settle = [&]
        {
            for (int frame = 0; frame < 60; ++frame)
                scene.Frame();
            return CountMarkPixels(scene.Pixels()) != 0u;
        };
        const auto hover = [&](bool over)
        {
            static_cast<void>(scene.View().DispatchPointer({DxUi::PointerAction::Move, over ? 110.0f : 10.0f, over ? 75.0f : 220.0f}));
            return settle();
        };
        Check(! settle() && PaintReports::Take().empty(), "a MenuBar at rest is not reported");
        size_t told = 0u;
        for (int time = 0; time < 3; ++time)
        {
            Check(hover(true) == kMarks, "the mark is there at each hover");
            Check(! hover(false), "and goes with it");
            told += PaintReports::Take().size();
        }
        std::cout << std::format("  [paint report] a MenuBar hovered three times at the same bounds: {} message(s)\n", told);
        Check(told == kOnce, "a control outside at each hover at the same bounds is reported once");
        bar->SetBounds(D2D1::RectF(100.0f, 60.0f, 440.0f, 96.0f));
        static_cast<void>(settle()); // the pointer is told of the new bounds once they are prepared
        Check(! hover(true) && bar->GetHoveredIndex().has_value() && ! hover(false), "a hovered MenuBar with room is not marked");
        bar->SetBounds(D2D1::RectF(100.0f, 60.0f, 152.0f, 96.0f));
        static_cast<void>(settle());
        Check(hover(true) == kMarks, "squeezed again it is marked");
#if defined(_DEBUG)
        Check(DxUi::PaintExtentAccess::PaintMarkLabel(scene.View().Controls(), *bar).find(L"bounds 52 x 36") != std::wstring_view::npos,
              "and its label has its bounds now");
#endif
        const std::vector<std::wstring> again = PaintReports::Take();
        Check(again.size() == kOnce, "given room, then squeezed: a second message");
        Check(again.empty() || again.front().find(L"52 x 36 DIP") != std::wstring::npos, "with its bounds now");
    }
    // The frames themselves, on a control whose paint allocates nothing.
    SmallView scene(gpu);
    auto root       = std::make_unique<DxUi::Panel>();
    auto* const box = root->AddChild<ShapeProbe>();
    root->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(kViewWidth), static_cast<float>(kViewHeight)));
    box->SetBounds(D2D1::RectF(100.0f, 60.0f, 140.0f, 96.0f));
    scene.View().Controls().SetRoot(std::move(root));
    const auto frameAllocations = [&](bool outside)
    {
        box->draw = outside ? [](DxUi::ControlHost& host, const DxUi::Control& control)
        {
            const D2D1_RECT_F at = control.GetBounds();
            DxUi::FillRectangleWithColor(host, D2D1::RectF(at.left, at.top, at.right + 60.0f, at.bottom), D2D1::ColorF(0x30A040u));
        } : +[](DxUi::ControlHost& host, const DxUi::Control& control) { DxUi::FillRectangleWithColor(host, control.GetBounds(), D2D1::ColorF(0x30A040u)); };
        scene.View().MarkDirty(); // whole: no region frame repaints the part outside
        const size_t before = allocations;
        countAllocations    = true;
        scene.Frame();
        countAllocations = false;
        return allocations - before;
    };
    std::vector<size_t> made;
    for (const bool shown : {true, false})
    {
        DxUi::Diagnostics::paintBoundsMark.store(shown);
        for (int time = 0; time < 4; ++time)
        {
            made.push_back(frameAllocations(true));
            made.push_back(frameAllocations(false));
        }
    }
    std::cout << "  [paint mark] allocations of the frames out, in, out, in ... (then with the switch off):";
    for (const size_t count : made)
        std::cout << ' ' << count;
    std::cout << '\n';
    Check(PaintReports::Take().size() == kOnce, "a control outside again at the same bounds is reported once");
    Check(std::all_of(made.begin() + 2, made.end(), [](size_t count) { return count == 0u; }), "from the second time on a frame of it allocates nothing");
    std::cout << "PASS a control outside at each hover is reported once and marked each time\n";
}

// The ways a shape is not outside though its own box is: each was written against a false report.
inline void TestShapesThatAreNotOutsideAreNotReported(GraphicsFixture& gpu)
{
    constexpr size_t kOnce = kReportsPaintOutsideBounds ? 1u : 0u;
    using Draw             = ShapeProbe::Draw;
    const PaintReports reports;
    const D2D1_RECT_F bounds = D2D1::RectF(100.0f, 60.0f, 140.0f, 96.0f);
    const Draw inside        = [](DxUi::ControlHost& host, const DxUi::Control& control)
    { DxUi::FillRectangleWithColor(host, control.GetBounds(), D2D1::ColorF(0x30A040u)); };
    const Draw outside = [](DxUi::ControlHost& host, const DxUi::Control& control)
    {
        const D2D1_RECT_F at = control.GetBounds();
        DxUi::FillRectangleWithColor(host, D2D1::RectF(at.left, at.top, at.right + 60.0f, at.bottom), D2D1::ColorF(0x30A040u));
    };
    // The messages of a view whose root holds a panel moved by a fraction of a pixel, which holds what `build` adds.
    const auto messages = [&](float dpi, auto&& build)
    {
        SmallView scene(gpu);
        auto root = std::make_unique<DxUi::Panel>();
        root->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(kViewWidth), static_cast<float>(kViewHeight)));
        auto* const moved = root->AddChild<DxUi::Panel>();
        moved->SetBounds(root->GetBounds());
        moved->SetRenderTransform(D2D1::Matrix3x2F::Translation(7.3f, 4.1f));
        build(*moved);
        scene.View().Controls().SetRoot(std::move(root));
        for (int frame = 0; frame < 2; ++frame)
        {
            scene.View().MarkDirty();
            Hr(scene.View().Prepare(kViewWidth, kViewHeight, dpi), "paint report frame of a probe");
        }
        return PaintReports::Take();
    };
    const auto probe = [&](DxUi::Panel& parent, Draw draw)
    {
        auto* const made = parent.AddChild<ShapeProbe>();
        made->SetBounds(bounds);
        made->draw = draw;
        return made;
    };
    // A render effect that clips the control to its bounds.
    Check(messages(96.0f, [&](DxUi::Panel& parent) { static_cast<void>(probe(parent, outside)); }).size() == kOnce, "a shape outside is reported");
    Check(messages(96.0f, [&](DxUi::Panel& parent) { probe(parent, outside)->SetClip(bounds); }).empty(),
          "a shape a render effect clips to the control's bounds is not reported");
    // A transform the control sets during its own paint, below a translated panel, whose context is at device scale at some DPIs.
    for (const float dpi : {96.0f, 120.0f, 144.0f, 150.5f, 168.0f})
    {
        Check(messages(dpi, [&](DxUi::Panel& parent) { static_cast<void>(probe(parent, inside)); }).empty(), "a shape inside is not reported at any scale");
        const Draw broughtBack = [](DxUi::ControlHost& host, const DxUi::Control& control)
        {
            ID2D1DeviceContext* const dc = host.GetDeviceContext();
            D2D1::Matrix3x2F world;
            dc->GetTransform(&world);
            dc->SetTransform(D2D1::Matrix3x2F::Translation(-60.0f, 0.0f) * world);
            const D2D1_RECT_F at = control.GetBounds();
            DxUi::FillRectangleWithColor(host, D2D1::RectF(at.left + 60.0f, at.top, at.right + 60.0f, at.bottom), D2D1::ColorF(0x30A040u));
            dc->SetTransform(world);
        };
        Check(messages(dpi, [&](DxUi::Panel& parent) { static_cast<void>(probe(parent, broughtBack)); }).empty(),
              "a shape the control's own transform brings back inside is not reported");
        const Draw movedOut = [](DxUi::ControlHost& host, const DxUi::Control& control)
        {
            ID2D1DeviceContext* const dc = host.GetDeviceContext();
            D2D1::Matrix3x2F world;
            dc->GetTransform(&world);
            dc->SetTransform(D2D1::Matrix3x2F::Translation(60.0f, 0.0f) * world);
            DxUi::FillRectangleWithColor(host, control.GetBounds(), D2D1::ColorF(0x30A040u));
            dc->SetTransform(world);
        };
        const std::vector<std::wstring> told = messages(dpi, [&](DxUi::Panel& parent) { static_cast<void>(probe(parent, movedOut)); });
        Check(told.size() == kOnce, "a shape the control's own transform moves outside is reported");
        Check(told.empty() || told.front().find(L"It drew: left 160, top 60, 40 x 36 DIP") != std::wstring::npos, "where it is, in the control's coordinates");
    }
    // A child's paint in the middle of its parent's: each has its own note.
    const auto nested = [&](Draw child, Draw after)
    {
        return messages(96.0f,
                        [&](DxUi::Panel& parent)
        {
            ShapeProbe* const holder = probe(parent, inside);
            holder->SetAccessibleAutomationId(L"holder");
            holder->drawAfter = after;
            probe(*holder, child)->SetAccessibleAutomationId(L"held");
        });
    };
    Check(nested(inside, inside).empty(), "a parent that draws after its children inside its bounds is not reported");
    const std::vector<std::wstring> parentTold = nested(inside, outside);
    Check(parentTold.size() == kOnce && (parentTold.empty() || parentTold.front().find(L"(automation id holder), child") != std::wstring::npos),
          "a shape a parent draws outside after its children is the parent's");
    const std::vector<std::wstring> childTold = nested(outside, inside);
    Check(childTold.size() == kOnce && (childTold.empty() || childTold.front().find(L"(automation id held), child") != std::wstring::npos),
          "a shape a child draws outside is the child's alone");
    // The Slider's touch halo, larger than a low Slider, which its paint clips to the bounds.
    {
        SmallView scene(gpu);
        auto root = std::make_unique<DxUi::Panel>();
        root->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(kViewWidth), static_cast<float>(kViewHeight)));
        auto* const slider = root->AddChild<DxUi::Slider>();
        slider->SetBounds(D2D1::RectF(100.0f, 60.0f, 260.0f, 84.0f));
        scene.View().Controls().SetRoot(std::move(root));
        scene.Frame();
        const D2D1_RECT_F thumb = slider->DebugGetThumbRect();
        DxUi::PointerEvent press{DxUi::PointerAction::Down, (thumb.left + thumb.right) * 0.5f, (thumb.top + thumb.bottom) * 0.5f};
        press.pointer.device = DxUi::PointerDevice::Touch;
        press.pointer.id     = 7u;
        static_cast<void>(scene.View().DispatchPointer(press));
        for (int frame = 0; frame < 60; ++frame)
            scene.Frame();
        const D2D1_RECT_F halo = slider->DebugGetTouchHaloRect();
        Check(slider->DebugGetTouchHaloProgress() == 1.0f && halo.top < 60.0f - 2.0f * DxUi::kLibraryPaintReachDip, "the touch halo is larger than the Slider");
        Check(PaintReports::Take().empty(), "the touch halo a Slider clips to its bounds is not reported");
    }
    std::cout << "PASS shapes that are not outside are not reported\n";
}

// Places: a mark that is not shown takes none, and one that frees goes to a control that waits.
inline void TestMarkPlaces(GraphicsFixture& gpu)
{
#if defined(_DEBUG)
    const PaintReports reports;
    const PaintMarksOn on;
    const D2D1_RECT_F view = D2D1::RectF(0.0f, 0.0f, static_cast<float>(kViewWidth), static_cast<float>(kViewHeight));
    const auto fill        = [](DxUi::Panel& panel, int count)
    {
        std::vector<DxUi::Checkbox*> made;
        for (int index = 0; index < count; ++index)
        {
            const float x = 40.0f + 50.0f * static_cast<float>(index % 8);
            const float y = 20.0f + 40.0f * static_cast<float>(index / 8);
            made.push_back(panel.AddChild<DxUi::Checkbox>(L""));
            made.back()->SetBounds(D2D1::RectF(x, y, x, y));
        }
        return made;
    };
    {
        SmallView scene(gpu);
        const auto marks = [&]
        {
            for (int frame = 0; frame < 3; ++frame)
                scene.Frame();
            return DxUi::PaintExtentAccess::PaintMarkCount(scene.View().Controls());
        };
        auto root = std::make_unique<DxUi::Panel>();
        root->SetBounds(view);
        auto* const group = root->AddChild<DxUi::Panel>();
        group->SetBounds(view);
        auto* const last = root->AddChild<DxUi::Checkbox>(L"");
        last->SetBounds(D2D1::RectF(240.0f, 200.0f, 270.0f, 230.0f));
        static_cast<void>(fill(*group, 16));
        scene.View().Controls().SetRoot(std::move(root));
        Check(marks() == 16u, "sixteen controls outside have sixteen marks");
        group->SetVisible(false);
        last->SetBounds(D2D1::RectF(240.0f, 200.0f, 240.0f, 200.0f));
        Check(marks() == 1u && CountMarkPixels(scene.Pixels()) != 0u, "sixteen marked controls on a hidden panel take no place");
        group->SetVisible(true);
        Check(marks() == 16u, "shown again, there are sixteen marks at most");
        Check(scene.Pixels() == scene.WholePixels(), "and the view equals a whole repaint of it");
    }
    {
        SmallView scene(gpu);
        const auto marks = [&]
        {
            for (int frame = 0; frame < 3; ++frame)
                scene.Frame();
            return DxUi::PaintExtentAccess::PaintMarkCount(scene.View().Controls());
        };
        auto root = std::make_unique<DxUi::Panel>();
        root->SetBounds(view);
        const std::vector<DxUi::Checkbox*> boxes = fill(*root, 40);
        scene.View().Controls().SetRoot(std::move(root));
        Check(marks() == 16u, "forty controls outside have sixteen marks");
        for (size_t index = 0u; index < 38u; ++index)
        {
            const D2D1_RECT_F at = boxes[index]->GetBounds();
            boxes[index]->SetBounds(D2D1::RectF(at.left, at.top, at.left + 30.0f, at.top + 30.0f));
            if (const size_t now = marks(); now != (std::min)(size_t{16u}, 39u - index))
            {
                std::cout << std::format("  [paint mark] {} control(s) outside, {} mark(s)\n", 39u - index, now);
                Check(false, "a place that frees goes to a control outside that had none");
            }
        }
        Check(PaintReports::Take().size() == 57u, "each control was reported once");
    }
    std::cout << "PASS the places of the marks go to controls that are seen outside\n";
#else
    static_cast<void>(gpu);
#endif
}

// While a PageHost moves from a page to the next one no control on either page is marked; the marks are back at the landing.
inline void TestNoMarkDuringAPageTransition(GraphicsFixture& gpu)
{
    constexpr bool kMarks = kReportsPaintOutsideBounds;
    const PaintReports reports;
    const PaintMarksOn on;
    // Pages whose controls' place is known through their ancestors, and pages of a class that declares no extent, where it is the
    // transform of the control's last paint.
    for (const bool declared : {true, false})
    {
        SmallView scene(gpu);
        auto root         = std::make_unique<DxUi::Panel>();
        auto* const pages = root->AddChild<DxUi::PageHost>();
        root->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(kViewWidth), static_cast<float>(kViewHeight)));
        pages->SetBounds(D2D1::RectF(180.0f, 80.0f, 460.0f, 220.0f));
        scene.View().Controls().SetRoot(std::move(root));
        const auto page = [declared](float x, float y)
        {
            std::unique_ptr<DxUi::Panel> made;
            if (declared)
                made = std::make_unique<DxUi::Panel>();
            else
                made = std::make_unique<PlainApplicationPanel>();
            made->AddChild<DxUi::Checkbox>(L"")->SetBounds(D2D1::RectF(x, y, x, y));
            return made;
        };
        const auto land = [&]
        {
            for (int frame = 0; frame < 120; ++frame)
                scene.Frame();
            Check(! pages->HasActiveTransition(), "the page has landed");
            return scene.Pixels();
        };
        pages->SetPage(page(300.0f, 140.0f));
        const std::vector<uint8_t> before = land();
        Check(HasMark(before, {300, 132, 323, 148}) == kMarks, "a control on a page at rest is marked");
        pages->SetPage(page(400.0f, 160.0f));
        size_t moving = 0u, marked = 0u;
        for (int frame = 0; frame < 120; ++frame)
        {
            scene.Frame();
            if (! pages->HasActiveTransition())
                break;
            ++moving;
            const std::vector<uint8_t> pixels = scene.Pixels();
            if (const size_t count = CountMarkPixels(pixels); count != 0u && marked++ == 0u)
            {
                size_t at = 0u;
                while (! IsMarkPixel(pixels, static_cast<LONG>(at % kViewWidth), static_cast<LONG>(at / kViewWidth)))
                    ++at;
                std::cout << std::format(
                    "  [paint mark] frame {} of the transition: {} pixel(s) of a mark, first ({},{})\n", moving, count, at % kViewWidth, at / kViewWidth);
            }
        }
        std::cout << std::format("  [paint mark] {} frame(s) of a page transition, {} with a mark\n", moving, marked);
        Check(moving > 5u, "the page moves for several frames");
        Check(marked == 0u, "no pixel of a mark is drawn while the page moves");
        const std::vector<uint8_t> after = land();
        Check(HasMark(after, {400, 152, 423, 168}, true) == kMarks, "the new page's control is marked in its place once it has landed");
        Check(after == scene.WholePixels(), "and the view equals a whole repaint of it");
    }
    std::cout << "PASS no mark is drawn during a page transition\n";
}

// Each control of the motion catalog, once, with the name of the first row that makes it.
[[nodiscard]] inline std::vector<std::pair<Maker, const char*>> CatalogMakers()
{
    std::vector<std::pair<Maker, const char*>> makers;
    for (const ControlMotionCatalog::Row& row : ControlMotionCatalog::kRows)
        if (std::ranges::find(makers, row.make, &std::pair<Maker, const char*>::first) == makers.end())
            makers.emplace_back(row.make, row.name);
    return makers;
}

[[nodiscard]] inline std::string ClassOf(Maker make)
{
    DxUi::Panel parent;
    const DxUi::Control& control = *make(parent);
    std::string name             = typeid(control).name();
    if (const size_t scope = name.rfind(':'); scope != std::string::npos)
        name.erase(0u, scope + 1u);
    return name;
}

inline void TestReportsAgreeWithPixels(GraphicsFixture& gpu)
{
    const PaintReports reports;
    size_t outsidePairs = 0u, reportedPairs = 0u, falseReports = 0u, stillOutside = 0u;
    size_t boxesCompared = 0u, otherBoxes = 0u;
    std::set<std::string> missed;
    // The catalog's controls, and those whose shapes go outside without a text.
    std::vector<std::pair<Maker, const char*>> makers = CatalogMakers();
    makers.emplace_back([](DxUi::Panel& parent) -> DxUi::Control* { return parent.AddChild<DxUi::Toggle>(L""); }, "Toggle without text");
    makers.emplace_back([](DxUi::Panel& parent) -> DxUi::Control* { return parent.AddChild<DxUi::Checkbox>(L""); }, "Checkbox without text");
    makers.emplace_back([](DxUi::Panel& parent) -> DxUi::Control* { return parent.AddChild<DxUi::RadioButton>(L""); }, "RadioButton without text");
    for (const auto& [make, name] : makers)
        for (const float extent : {0.0f, 3.0f, 7.0f})
        {
            const D2D1_RECT_F rect               = D2D1::RectF(240.0f, 100.0f, 240.0f + extent, 100.0f + extent);
            const std::vector<uint8_t> reference = Render(gpu, nullptr, rect);
            static_cast<void>(PaintReports::Take());
            const DxUi::Detail::WorkCounterScope work;
            const std::vector<uint8_t> shown         = Render(gpu, make, rect);
            const auto text                          = work.Delta().text;
            const std::vector<std::wstring> messages = PaintReports::Take();
            const Outside outside                    = CountOutside(shown, reference, rect);
            const std::string type                   = ClassOf(make);
            outsidePairs += outside.count != 0u ? 1u : 0u;
            reportedPairs += messages.empty() ? 0u : 1u;
            if (outside.count != 0u && messages.empty())
            {
                missed.insert(std::format("{} at {}", name, extent));
                std::cout << std::format("  [paint report] missed: {} (\"{}\") at {} x {} DIP: {} pixel(s) outside, box {}\n",
                                         type,
                                         name,
                                         extent,
                                         extent,
                                         outside.count,
                                         BoxText(outside));
            }
            if (outside.count == 0u && ! messages.empty())
            {
                ++falseReports;
                std::cout << std::format(
                    "  [paint report] FALSE: {} (\"{}\") at {} x {} DIP draws nothing outside\n{}\n", type, name, extent, extent, Narrow(messages.front()));
            }
            if (messages.empty())
                continue;
            // With no text drawn, the box the message says is the box of the control's pixels (the edge's antialiasing apart).
            if (text.textLayoutCacheHits + text.textLayoutCacheMisses + text.textLayoutCacheBypasses == 0u)
            {
                const D2D1_RECT_F said = BoxDrawn(messages.front());
                const RECT drawn       = CountOutside(shown, reference, D2D1::RectF(-100.0f, -100.0f, -100.0f, -100.0f)).box;
                const auto apart       = [](float box, LONG pixels) { return std::fabs(box - static_cast<float>(pixels)) > 1.0f; };
                ++boxesCompared;
                if (apart(said.left, drawn.left) || apart(said.top, drawn.top) || apart(said.right, drawn.right) || apart(said.bottom, drawn.bottom))
                {
                    ++otherBoxes;
                    std::cout << std::format("  [paint report] \"{}\" at {} DIP: pixels ({},{})-({},{}), the message says otherwise:\n{}\n",
                                             name,
                                             extent,
                                             drawn.left,
                                             drawn.top,
                                             drawn.right,
                                             drawn.bottom,
                                             Narrow(messages.front()));
                }
            }
            // The size the message says is enough.
            const D2D1_SIZE_F size = SizeToGive(messages.front());
            static_cast<void>(Render(gpu, make, D2D1::RectF(240.0f, 100.0f, 240.0f + size.width, 100.0f + size.height)));
            if (const std::vector<std::wstring> after = PaintReports::Take(); ! after.empty())
            {
                ++stillOutside;
                std::cout << std::format("  [paint report] {} (\"{}\") given the {} x {} DIP the message at {} says is reported again:\n{}\n",
                                         type,
                                         name,
                                         size.width,
                                         size.height,
                                         extent,
                                         Narrow(after.front()));
            }
        }
    std::cout << std::format("  [paint report] {} (control, size) pair(s) draw outside, {} reported, {} false, {} still outside at the size said\n",
                             outsidePairs,
                             reportedPairs,
                             falseReports,
                             stillOutside);
    std::cout << std::format("  [paint report] {} box(es) compared with the pixels, {} other\n", boxesCompared, otherBoxes);
    Check(otherBoxes == 0u, "the box a message says is the box of the pixels drawn");
    Check(falseReports == 0u, "every control reported outside its bounds draws pixels outside them");
    Check(stillOutside == 0u, "a control given the size its message says is not reported");
    if constexpr (kReportsPaintOutsideBounds)
    {
        // Why each is not seen. Slider, PageIndicator, ColorPicker: they declare the reach of what a small box cannot hold, so a
        // region frame repaints it. ComboBox, TabControl, Tree: controls that clip their text have no limit to compare with.
        // MenuBar: only its text goes outside. Splitter: it draws its handle on the device context directly. TagPicker: its inner
        // ComboBox draws outside. MenuPopup: a class that declares no extent. The two NumericStepper buttons and the TagPicker's
        // ComboBox: the row's control is a part of another, which the picture without it lacks.
        struct Known
        {
            const char* row;
            std::string_view sizes; // 0, 3 and 7 DIP
        };
        constexpr Known kKnown[]{
            {"Slider thumb hover", "037"},
            {"Slider thumb press", "037"},
            {"Slider touch halo", "037"},
            {"Slider keyboard value", "037"},
            {"PageIndicator selected dot", "037"},
            {"TabControl selected tab chrome", "037"},
            {"Slider focus ring", "037"},
            {"PageIndicator focus ring", "037"},
            {"TabControl focus ring", "037"},
            {"TabControl page change", "037"},
            {"MenuBar item hover", "037"},
            {"MenuPopup row highlight in", "037"},
            {"Tree scrollbar hot colour", "037"},
            {"Tree expander chevron", "037"},
            {"Splitter hover", "3"},
            {"NumericStepper increase button hover", "037"},
            {"NumericStepper decrease button hover", "037"},
            {"ColorPicker focus ring", "037"},
            {"ComboBox Window hover", "037"},
            {"ComboBox Edit hover", "37"},
            {"ComboBox Modern hover", "37"},
            {"TagPicker frame hover in", "37"},
            {"TagPicker frame focus in", "037"},
        };
        std::set<std::string> known;
        for (const Known& entry : kKnown)
            for (const char size : entry.sizes)
                known.insert(std::format("{} at {}", entry.row, size));
        for (const std::string& name : known)
            if (! missed.contains(name))
                std::cout << "  [paint report] known and now reported: " << name << '\n';
        for (const std::string& name : missed)
            if (! known.contains(name))
                std::cout << "  [paint report] newly missed: " << name << '\n';
        Check(missed == known, "the controls that draw outside their bounds without a message are the known ones");
        Check(boxesCompared >= 9u, "the box reported is compared with the pixels of controls that draw no text");
    }
    else
        Check(reportedPairs == 0u, "a Release build reports no control");
    std::cout << "PASS the reports of controls outside their bounds agree with the pixels\n";
}

inline void RunAll(GraphicsFixture& gpu)
{
    TestSwatchStaysInsideItsReach(gpu);
    TestRemovalLeavesNoStraySwatchRow(gpu);
    TestTextFieldAccentStaysInsideSmallBounds(gpu);
    TestComboBoxAccentStaysInsideSmallHeights(gpu);
    TestReportComesOnceUntilInside(gpu);
    TestCatalogAtUsualBoundsIsNotReported(gpu);
    TestReportsAgreeWithPixels(gpu);
    TestMarkIsDrawnWhileOutside(gpu);
    TestReportSaysHowTheOutsideIsRepainted(gpu);
    TestShapesThatAreNotOutsideAreNotReported(gpu);
    TestHoverOutsideIsToldOnce(gpu);
    TestMarkPlaces(gpu);
    TestNoMarkDuringAPageTransition(gpu);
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
    else if (name == L"report")
        TestReportComesOnceUntilInside(gpu);
    else if (name == L"reportcatalog")
        TestCatalogAtUsualBoundsIsNotReported(gpu);
    else if (name == L"reportoracle")
        TestReportsAgreeWithPixels(gpu);
    else if (name == L"mark")
        TestMarkIsDrawnWhileOutside(gpu);
    else if (name == L"reporttext")
        TestReportSaysHowTheOutsideIsRepainted(gpu);
    else if (name == L"notoutside")
        TestShapesThatAreNotOutsideAreNotReported(gpu);
    else if (name == L"hover")
        TestHoverOutsideIsToldOnce(gpu);
    else if (name == L"places")
        TestMarkPlaces(gpu);
    else if (name == L"transition")
        TestNoMarkDuringAPageTransition(gpu);
    else if (name == L"others")
        MeasureOtherControls(gpu);
    else
        return 1;
    return 0;
}
} // namespace SmallBoundsPaintTests
