#pragma once
// W5.4 (performance and motion plan, part 2): a menu popup's row highlight fades from row to row under spring.micro through
// the motion core. These run the popup's content control on the embedded catalog's view (no window, no focus,
// Detail::AddMenuPopupContentForTest) and move the highlight as the popup's pointer and key handlers move it; the catalog's rows
// "MenuPopup row highlight in" and "out" prove the token, the frame-rate independence, the frozen pictures, the landings under
// reduced motion and, run in High Contrast, the landing by rule. Run alone: DxUi.EmbeddedTests.exe --test-menu-popup-highlight.
#include "Embedded.Tests.ControlMotionCatalog.h"
#include "Support/WorkCounters.h"

#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

namespace MenuPopupHighlightTests
{
using namespace ControlMotionCatalog;

inline constexpr size_t kLongMenuRows  = 30u;
inline constexpr size_t kShownMenuRows = 10u;

inline void NoChange(Scene&, bool)
{
}

[[nodiscard]] inline DxUi::Detail::MenuPopupHighlightStateForTest State(Scene& scene) noexcept
{
    return DxUi::Detail::GetMenuPopupHighlightStateForTest(*scene.control);
}

inline void Keys(Scene& scene, size_t row)
{
    DxUi::Detail::SetMenuPopupHighlightForTest(*scene.control, std::nullopt, row);
}

// A popup of `rows` commands ("Command N", a mnemonic marker on every fourth) on the catalog's view, settled with no highlight.
inline void BuildMenu(Scene& scene, GraphicsFixture& gpu, size_t rows, float shownRows)
{
    static size_t s_rows = 0u;
    s_rows               = rows;
    static const Row row{"MenuPopup menu",
                         MotionToken::SpringMicro,
                         [](DxUi::Panel& parent) -> DxUi::Control*
    {
        std::vector<DxUi::MenuFlyoutItem> items;
        items.reserve(s_rows);
        for (size_t index = 0u; index < s_rows; ++index)
            items.push_back(
                DxUi::MenuFlyoutItem{.text = (index % 4u == 0u ? L"&Command " : L"Command ") + std::to_wstring(index), .acceleratorText = L"Ctrl+K"});
        return DxUi::Detail::AddMenuPopupContentForTest(parent, items, DxUi::MakeDefaultThemePalette(false), 200.0f);
    },
                         None,
                         NoChange};
    Build(scene, row, gpu);
    const D2D1_RECT_F first = DxUi::Detail::MenuPopupRowRectForTest(*scene.control, 0u);
    const float heightDip   = (first.bottom - first.top) * shownRows + 8.0f;
    DxUi::Detail::SetMenuPopupHeightForTest(*scene.control, heightDip);
    // The content spans the popup (a popup window's content spans its window), so its invalidation is the popup's.
    scene.control->SetBounds(D2D1::RectF(10.0f, 10.0f, 210.0f, 10.0f + heightDip));
}

// The view these figures are taken on: the whole popup of up to eleven rows in view, at 100% (or the DPI given).
inline constexpr UINT kMenuViewWidthDip  = 240u;
inline constexpr UINT kMenuViewHeightDip = 420u;

// One frame at `clockMs` on the menu view at `dpi`: allocations, rows and popup paints it made.
struct FrameCost
{
    size_t allocations   = 0u;
    uint64_t rows        = 0u;
    uint64_t paints      = 0u;
    uint64_t regionPx    = 0u;
    uint64_t paintedPx   = 0u;
    bool regionFull      = false;
    size_t firstSizes[3] = {};
    size_t sized         = 0u;
};
inline thread_local FrameCost* t_sizing = nullptr;
inline FrameCost CostedFrame(Scene& scene, uint64_t clockMs, float dpi = 96.0f)
{
    const UINT widthPx  = static_cast<UINT>(static_cast<float>(kMenuViewWidthDip) * dpi / 96.0f);
    const UINT heightPx = static_cast<UINT>(static_cast<float>(kMenuViewHeightDip) * dpi / 96.0f);
    FrameCost cost{};
    scene.clockMs = clockMs;
    static_cast<void>(View(scene).AdvanceAnimation(clockMs));
    const auto region = DxUi::PaintExtentAccess::PendingRegionForTest(scene.port->Controls());
    cost.regionPx     = region.pixels;
    cost.regionFull   = region.full;
    const DxUi::Detail::WorkCounterScope work;
    // The first three blocks' sizes name their call sites (ParseMenuLabel's string: (length + 1) rounded up, two bytes a
    // character; a checked-iterator proxy: 16 bytes).
    t_sizing           = &cost;
    const bool wasLive = countLiveBytes;
    countLiveBytes     = true;
    liveBlockObserver  = [](size_t bytes)
    {
        if (t_sizing && countAllocations && t_sizing->sized < 3u)
            t_sizing->firstSizes[t_sizing->sized++] = bytes;
    };
    scene.port->BeginCounting();
    Hr(View(scene).Prepare(widthPx, heightPx, dpi), "a costed frame");
    cost.allocations  = scene.port->EndCounting();
    liveBlockObserver = nullptr;
    countLiveBytes    = wasLive;
    t_sizing          = nullptr;
    const auto delta  = work.Delta();
    cost.rows         = delta.popups.menuRowsPainted;
    cost.paints       = delta.popups.menuPopupPaints;
    cost.paintedPx    = delta.frame.pixelsPainted;
    return cost;
}

// Frames on the menu view, 16 ms apart, for `ms`.
inline void SettleMenu(Scene& scene, uint64_t ms, float dpi = 96.0f)
{
    for (uint64_t at = 0u; at < ms; at += 16u)
        static_cast<void>(CostedFrame(scene, scene.clockMs + 16u, dpi));
}

// A long menu on the menu view, ten rows shown, settled with no highlight.
inline void BuildLongMenu(Scene& scene, GraphicsFixture& gpu)
{
    BuildMenu(scene, gpu, kLongMenuRows, static_cast<float>(kShownMenuRows));
    SettleMenu(scene, 1'000u);
}

[[nodiscard]] inline uint64_t RowPixels(Scene& scene, size_t row) noexcept
{
    const D2D1_RECT_F rect = DxUi::Detail::MenuPopupRowRectForTest(*scene.control, row);
    return static_cast<uint64_t>(std::ceil(rect.right) - std::floor(rect.left)) * static_cast<uint64_t>(std::ceil(rect.bottom) - std::floor(rect.top));
}

// Point 3: a fade frame repaints the rows that move and nothing else of the popup. The change itself repaints the popup as
// before the fade (a popup window's InvalidatePopup); each later frame's region is the two rows alone.
inline bool TestMenuPopupFadeFramesRepaintTheirRows(GraphicsFixture& gpu)
{
    Scene scene;
    BuildLongMenu(scene, gpu);
    Keys(scene, 0u);
    SettleMenu(scene, 1'000u);
    bool held        = true;
    const auto check = [&](bool condition, const std::string& what)
    {
        if (! condition)
        {
            std::cout << "  menu popup fade frames: " << what << '\n';
            held = false;
        }
    };
    const D2D1_RECT_F top    = DxUi::Detail::MenuPopupRowRectForTest(*scene.control, 0u);
    const D2D1_RECT_F bottom = DxUi::Detail::MenuPopupRowRectForTest(*scene.control, kShownMenuRows - 1u);
    const uint64_t popupPx   = static_cast<uint64_t>(std::ceil(top.right) - std::floor(top.left)) *
                               static_cast<uint64_t>(std::ceil(bottom.bottom + 4.0f) - std::floor(top.top - 4.0f));
    const uint64_t rowsPx    = RowPixels(scene, 0u) + RowPixels(scene, 1u);
    Keys(scene, 1u);
    scene.clockMs += 16u;
    static_cast<void>(CostedFrame(scene, scene.clockMs));
    check(State(scene).movingSlots == 2u, "the change moves two rows");
    size_t frames      = 0u;
    uint64_t maxRegion = 0u, maxPainted = 0u, sumPainted = 0u;
    while (State(scene).blockHeld && frames < 60u)
    {
        scene.clockMs += 16u;
        static_cast<void>(View(scene).AdvanceAnimation(scene.clockMs));
        const auto region = DxUi::PaintExtentAccess::PendingRegionForTest(scene.port->Controls());
        check(! region.full, "a fade frame repaints a region, not the whole view");
        maxRegion = (std::max)(maxRegion, region.pixels);
        const DxUi::Detail::WorkCounterScope work;
        Hr(View(scene).Prepare(kMenuViewWidthDip, kMenuViewHeightDip), "a fade frame");
        const uint64_t painted = work.Delta().frame.pixelsPainted;
        maxPainted             = (std::max)(maxPainted, painted);
        sumPainted += painted;
        ++frames;
    }
    std::cout << "    [W5.4] menu popup row-to-row fade at 100%: " << frames << " fade frames, region up to " << maxRegion << " px (the two rows " << rowsPx
              << " px, the ten-row popup about " << popupPx << " px), painted up to " << maxPainted << " px a frame, " << sumPainted << " px in all\n";
    check(frames > 2u && frames < 60u, "the fade runs some frames and lands");
    check(maxRegion <= rowsPx, "each fade frame's region is the moving rows alone");
    check(! State(scene).blockHeld, "the block is released at rest");
    return held;
}

// Points 4 and 1: what lands at once makes no motion and asks no frame after; a row whose highlight stays (its submenu open)
// moves nothing; the block exists only while a row moves.
inline bool TestMenuPopupHighlightLandings(GraphicsFixture& gpu)
{
    bool held        = true;
    const auto check = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  menu popup landings: " << what << '\n';
            held = false;
        }
    };
    const auto framesAfter = [](Scene& scene)
    {
        // The change's own frame, then what the popup still paints.
        scene.clockMs += 16u;
        static_cast<void>(CostedFrame(scene, scene.clockMs));
        const DxUi::Detail::WorkCounterScope work;
        SettleMenu(scene, 160u);
        return work.Delta().popups.menuPopupPaints;
    };
    Scene scene;
    BuildLongMenu(scene, gpu);
    const auto state = State(scene);
    std::cout << "    [W5.4] menu popup sizes: the popup " << state.popupBytes << " bytes, the highlight block " << state.blockBytes
              << " bytes (held only while a row moves)\n";
    check(! state.blockHeld, "a popup at rest holds no highlight block");

    Keys(scene, 2u);
    check(State(scene).movingSlots == 1u && State(scene).keyboardIndex == std::optional<size_t>{2u}, "the keys' row is set at once and fades in");
    SettleMenu(scene, 1'000u);
    check(! State(scene).blockHeld, "the block is released once the row lands");
    Keys(scene, 2u); // the row keeps its highlight (its submenu stays open): nothing moves
    check(! State(scene).blockHeld && framesAfter(scene) == 0u, "a row that keeps its highlight moves nothing");

    SetReducedMotion(scene, true);
    Keys(scene, 3u);
    check(! State(scene).blockHeld && framesAfter(scene) == 0u, "under reduced motion the change lands: 0 frames after");
    SetReducedMotion(scene, false);
    SettleMenu(scene, 100u);

    Keys(scene, 4u);
    check(State(scene).movingSlots == 2u, "the next change fades");
    DxUi::Detail::SetMenuPopupScrollForTest(*scene.control, 20.0f);
    check(State(scene).movingSlots == 0u && framesAfter(scene) == 0u, "a scroll lands the fades: 0 frames after");

    Keys(scene, 5u);
    DxUi::Detail::RebuildMenuPopupRowsForTest(*scene.control);
    check(State(scene).movingSlots == 0u && framesAfter(scene) == 0u, "rows built again land the fades: 0 frames after");

    DxUi::ThemePalette rainbow = MakeCatalogTheme(CatalogTheme::Light, false);
    rainbow.rainbowMode        = true;
    scene.port->Controls().SetTheme(rainbow);
    SettleMenu(scene, 100u);
    Keys(scene, 6u);
    check(! State(scene).blockHeld && framesAfter(scene) == 0u, "in rainbow mode the change lands: 0 frames after");
    return held;
}

// Point 6: a key held over a long menu (a new row every second frame) holds at most four slots, its frames repaint rows only
// and allocate nothing; the scroll it reaches at the tenth row lands the fades.
inline bool TestMenuPopupHeldKey(GraphicsFixture& gpu)
{
    Scene scene;
    BuildLongMenu(scene, gpu);
    Keys(scene, 0u);
    SettleMenu(scene, 1'000u);
    bool held        = true;
    const auto check = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  menu popup held key: " << what << '\n';
            held = false;
        }
    };
    const uint64_t rowPx    = RowPixels(scene, 0u);
    size_t maxSlots         = 0u;
    uint64_t maxRegion      = 0u;
    size_t frameAllocations = 0u;
    // Warm: the first change makes the block, its first frame the paint's resources.
    Keys(scene, 1u);
    scene.clockMs += 16u;
    static_cast<void>(CostedFrame(scene, scene.clockMs));
    for (size_t row = 2u; row < kShownMenuRows; ++row)
    {
        Keys(scene, row);
        maxSlots = (std::max)(maxSlots, State(scene).movingSlots);
        for (int frame = 0; frame < 2; ++frame)
        {
            scene.clockMs += 16u;
            static_cast<void>(View(scene).AdvanceAnimation(scene.clockMs));
            maxRegion = (std::max)(maxRegion, DxUi::PaintExtentAccess::PendingRegionForTest(scene.port->Controls()).pixels);
            scene.port->BeginCounting();
            Hr(View(scene).Prepare(kMenuViewWidthDip, kMenuViewHeightDip), "a held-key frame");
            frameAllocations += scene.port->EndCounting();
        }
    }
    std::cout << "    [W5.4] menu popup held key: up to " << maxSlots << " moving slots, frame regions up to " << maxRegion << " px (a row " << rowPx
              << " px), " << frameAllocations << " allocations in the frames\n";
    check(maxSlots <= 4u, "at most four slots move");
    check(maxRegion <= rowPx * 5u, "a frame repaints at most the moving rows");
    check(frameAllocations == 0u, "the frames allocate nothing");
    // The row past the tenth scrolls the menu in the same change, as the key handler reveals its row.
    DxUi::Detail::SetMenuPopupHighlightForTest(*scene.control, std::nullopt, kShownMenuRows, 40.0f);
    check(State(scene).movingSlots == 0u, "the scroll lands every fade");
    SettleMenu(scene, 100u);
    check(! State(scene).blockHeld, "the block is released");
    return held;
}

// Point 1: the price of a highlight change. One whole repaint of the popup at rest (a change before the fade cost one), then a
// row-to-row change: its own frame (the whole popup, as before) and each fade frame after it, at 60 Hz and at 120 Hz. A fade
// frame draws its moving rows alone and allocates nothing.
inline bool TestMenuPopupFadeFramePrice(GraphicsFixture& gpu)
{
    bool held        = true;
    const auto check = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  menu popup fade frame price: " << what << '\n';
            held = false;
        }
    };
    for (const uint64_t periodUs : {16'667u, 8'333u})
    {
        Scene scene;
        BuildMenu(scene, gpu, kLongMenuRows, static_cast<float>(kShownMenuRows));
        SettleMenu(scene, 500u);
        Keys(scene, 0u);
        SettleMenu(scene, 1'000u);
        // Warm: one change and its fade (the brushes of both ends, the block).
        Keys(scene, 1u);
        SettleMenu(scene, 1'000u);
        Keys(scene, 0u);
        SettleMenu(scene, 1'000u);
        DxUi::Detail::SetMenuPopupScrollForTest(*scene.control, 0.0f); // no change: the content's whole repaint
        const FrameCost whole = CostedFrame(scene, scene.clockMs + 16u);
        Keys(scene, 1u);
        const uint64_t startMs = scene.clockMs;
        const FrameCost change = CostedFrame(scene, startMs + periodUs / 1'000u);
        size_t frames = 0u, allocated = 0u;
        uint64_t rows = 0u, maxRows = 0u;
        FrameCost firstAllocating{};
        for (size_t step = 2u; State(scene).blockHeld && step < 200u; ++step)
        {
            const FrameCost fade = CostedFrame(scene, startMs + (periodUs * step) / 1'000u);
            if (fade.paints == 0u)
                continue;
            ++frames;
            allocated += fade.allocations;
            rows += fade.rows;
            maxRows = (std::max)(maxRows, fade.rows);
            if (fade.allocations != 0u && firstAllocating.allocations == 0u)
                firstAllocating = fade;
        }
        std::cout << "    [W5.4] menu popup change price @" << (periodUs == 16'667u ? 60 : 120) << " Hz: a whole repaint at rest " << whole.allocations
                  << " allocations, " << whole.rows << " rows; the change's frame " << change.allocations << " allocations, " << change.rows << " rows; then "
                  << frames << " fade frames, " << rows << " rows in all (up to " << maxRows << " a frame), " << allocated << " allocations in all";
        if (firstAllocating.allocations != 0u)
            std::cout << " (first allocating frame: " << firstAllocating.allocations << ", first blocks " << firstAllocating.firstSizes[0] << ", "
                      << firstAllocating.firstSizes[1] << ", " << firstAllocating.firstSizes[2] << " bytes)";
        std::cout << '\n';
        check(whole.rows == kShownMenuRows + 1u || whole.rows == kShownMenuRows, "a whole repaint draws the rows in view");
        check(change.rows == whole.rows, "the change's own frame repaints the popup as before");
        check(frames > 2u, "the fade spans frames");
        check(maxRows <= 2u, "a fade frame draws its two moving rows alone");
        check(allocated == 0u, "the fade frames allocate nothing");
    }
    return held;
}

// Point 3 of the first brief: the pixels of one row-to-row change on a ten-row popup, at 100% and 150% (the view's DPI): the
// change's own frame (the popup as before) against each fade frame's region and the pixels it paints.
inline bool TestMenuPopupFadePixelsAtScale(GraphicsFixture& gpu)
{
    bool held = true;
    for (const float dpi : {96.0f, 144.0f})
    {
        Scene scene;
        BuildMenu(scene, gpu, 10u, 10.0f);
        SettleMenu(scene, 500u, dpi);
        Keys(scene, 0u);
        SettleMenu(scene, 1'000u, dpi);
        Keys(scene, 1u);
        const FrameCost change = CostedFrame(scene, scene.clockMs + 16u, dpi);
        uint64_t maxRegion = 0u, maxPainted = 0u, sumPainted = 0u;
        size_t frames = 0u;
        bool anyFull  = false;
        for (size_t step = 0u; State(scene).blockHeld && step < 120u; ++step)
        {
            const FrameCost fade = CostedFrame(scene, scene.clockMs + 16u, dpi);
            if (fade.paints == 0u)
                continue;
            ++frames;
            anyFull    = anyFull || fade.regionFull;
            maxRegion  = (std::max)(maxRegion, fade.regionPx);
            maxPainted = (std::max)(maxPainted, fade.paintedPx);
            sumPainted += fade.paintedPx;
        }
        const D2D1_RECT_F row = DxUi::Detail::MenuPopupRowRectForTest(*scene.control, 0u);
        const uint64_t rowPx  = static_cast<uint64_t>(std::ceil(row.right * dpi / 96.0f) - std::floor(row.left * dpi / 96.0f)) *
                                static_cast<uint64_t>(std::ceil(row.bottom * dpi / 96.0f) - std::floor(row.top * dpi / 96.0f));
        std::cout << "    [W5.4] menu popup row-to-row change at " << static_cast<int>(dpi * 100.0f / 96.0f) << "%: the change's frame paints "
                  << change.paintedPx << " px (region " << (change.regionFull ? std::string("whole view") : std::to_string(change.regionPx) + " px")
                  << "); then " << frames << " fade frames, region up to " << maxRegion << " px (a row " << rowPx << " px), painted up to " << maxPainted
                  << " px a frame, " << sumPainted << " px in all\n";
        if (anyFull || maxRegion > rowPx * 2u + rowPx / 2u || frames < 2u)
        {
            std::cout << "  menu popup fade pixels: a fade frame at " << dpi << " DPI repaints more than its two rows\n";
            held = false;
        }
    }
    return held;
}

// Point 2: a Down key held (a step each 33 ms, frames at 60 Hz) through a menu of `rows` rows with a 360 DIP viewport (FX4's)
// for 2 s: key steps, frames, rows painted and allocations per second, and the most slots in flight. Under reduced motion the
// highlight lands at once: the frames of the popup before the fade (one whole repaint per step).
struct HeldKeyFigures
{
    size_t steps = 0u, frames = 0u, allocations = 0u, regionAllocations = 0u, maxSlots = 0u;
    uint64_t rows = 0u;
    FrameCost firstAllocating{};
};
inline HeldKeyFigures HoldDownKey(GraphicsFixture& gpu, size_t rows, bool reducedMotion)
{
    Scene scene;
    BuildMenu(scene, gpu, rows, 11.0f);
    SetReducedMotion(scene, reducedMotion);
    SettleMenu(scene, 500u);
    const D2D1_RECT_F first = DxUi::Detail::MenuPopupRowRectForTest(*scene.control, 0u);
    const float rowDip      = first.bottom - first.top;
    // The hold is run twice on one popup and the second is measured: the first is its warm, as the catalog warms a row (the
    // block, the host's lists of tick requests at their most, the brushes the host keys at the first use of a color).
    HeldKeyFigures figures{};
    for (size_t pass = 0u; pass < 2u; ++pass)
    {
        figures = {};
        DxUi::Detail::SetMenuPopupScrollForTest(*scene.control, 0.0f);
        Keys(scene, 0u);
        SettleMenu(scene, 1'000u);
        const uint64_t startMs = scene.clockMs;
        size_t row             = 0u;
        for (size_t frame = 1u; frame <= 120u; ++frame)
        {
            const uint64_t nowMs = startMs + (frame * 50u) / 3u;
            if (nowMs - startMs >= (figures.steps + 1u) * 33u && row + 1u < rows)
            {
                ++row;
                ++figures.steps;
                // The keys reveal their row as the popup's key handler does (EnsureItemVisible): past the eleventh row each
                // step scrolls one row in the same change, and the scroll lands the fades.
                DxUi::Detail::SetMenuPopupHighlightForTest(
                    *scene.control, std::nullopt, row, row >= 11u ? std::optional<float>{rowDip * static_cast<float>(row - 10u)} : std::nullopt);
                figures.maxSlots = (std::max)(figures.maxSlots, State(scene).movingSlots);
            }
            const FrameCost cost = CostedFrame(scene, nowMs);
            figures.frames += cost.paints;
            figures.rows += cost.rows;
            figures.allocations += cost.allocations;
            if (! cost.regionFull) // a fade frame (the moving rows' region), not a step's whole repaint
                figures.regionAllocations += cost.allocations;
            if (cost.allocations != 0u && figures.firstAllocating.allocations == 0u)
                figures.firstAllocating = cost;
        }
    }
    return figures;
}

inline bool TestMenuPopupHeldDownKeyCost(GraphicsFixture& gpu)
{
    bool held = true;
    for (const size_t rows : {size_t{40u}, size_t{4'096u}})
    {
        const HeldKeyFigures before = HoldDownKey(gpu, rows, true);
        const HeldKeyFigures after  = HoldDownKey(gpu, rows, false);
        std::cout << "    [W5.4] menu popup Down key held 2 s over " << rows << " rows (a step each 33 ms, frames at 60 Hz): landing at once "
                  << before.steps / 2u << " steps/s, " << before.frames / 2u << " frames/s, " << before.rows / 2u << " rows/s, " << before.allocations / 2u
                  << " allocations/s; fading " << after.steps / 2u << " steps/s, " << after.frames / 2u << " frames/s, " << after.rows / 2u << " rows/s, "
                  << after.allocations / 2u << " allocations/s (" << after.regionAllocations << " in its region frames), up to " << after.maxSlots
                  << " slots\n";
        // The fade's own frames allocate nothing; a step's whole repaint costs what it cost before the fade, except that a scroll
        // step's repaint may lay out a row's text the text layout cache no longer holds (its blocks are named).
        if (after.allocations != 0u)
            std::cout << "      (its first allocating frame: " << after.firstAllocating.allocations << " blocks, the first "
                      << after.firstAllocating.firstSizes[0] << ", " << after.firstAllocating.firstSizes[1] << ", " << after.firstAllocating.firstSizes[2]
                      << " bytes, a whole repaint: " << (after.firstAllocating.regionFull ? "yes" : "no") << ")\n";
        if (after.maxSlots > 4u || after.regionAllocations != 0u || after.rows > before.rows + after.frames * 4u)
        {
            std::cout << "  menu popup held Down key over " << rows << " rows: the fade costs more than its own rows\n";
            held = false;
        }
    }
    return held;
}

// Review b: the popup and its content die in either order with a fade in flight, leaving no link and no block (run under the
// sanitizer too). The content's frame removed from its view mid-fade (the popup dies with it), and the view detached mid-fade.
inline bool TestMenuPopupLifetimesMidFade(GraphicsFixture& gpu)
{
    bool held = true;
    {
        Scene scene;
        BuildLongMenu(scene, gpu);
        Keys(scene, 0u);
        SettleMenu(scene, 1'000u);
        Keys(scene, 1u);
        scene.clockMs += 16u;
        static_cast<void>(CostedFrame(scene, scene.clockMs));
        held = State(scene).blockHeld && held;
        static_cast<DxUi::Panel*>(scene.port->Controls().GetRoot())->ClearChildren(); // the content and its popup go together
        scene.control = nullptr;
        for (size_t step = 0u; step < 4u; ++step)
        {
            scene.clockMs += 16u;
            static_cast<void>(CostedFrame(scene, scene.clockMs));
        }
    }
    {
        Scene scene;
        BuildLongMenu(scene, gpu);
        Keys(scene, 0u);
        SettleMenu(scene, 1'000u);
        Keys(scene, 2u);
        scene.clockMs += 16u;
        static_cast<void>(CostedFrame(scene, scene.clockMs));
        View(scene).Detach();
        scene.control = nullptr;
    }
    if (! held)
        std::cout << "  menu popup lifetimes: no fade was in flight when the content went\n";
    return held;
}

inline void RunAll(GraphicsFixture& gpu)
{
    size_t failed = 0u;
    failed += TestMenuPopupFadeFramesRepaintTheirRows(gpu) ? 0u : 1u;
    failed += TestMenuPopupHighlightLandings(gpu) ? 0u : 1u;
    failed += TestMenuPopupHeldKey(gpu) ? 0u : 1u;
    failed += TestMenuPopupFadeFramePrice(gpu) ? 0u : 1u;
    failed += TestMenuPopupFadePixelsAtScale(gpu) ? 0u : 1u;
    failed += TestMenuPopupHeldDownKeyCost(gpu) ? 0u : 1u;
    failed += TestMenuPopupLifetimesMidFade(gpu) ? 0u : 1u;
    Check(failed == 0u, "W5.4 menu popup row highlight");
}
} // namespace MenuPopupHighlightTests
