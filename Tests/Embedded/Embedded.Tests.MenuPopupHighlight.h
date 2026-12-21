#pragma once
// W5.4 (performance and motion plan, part 2): a menu popup's row highlight fades from row to row under spring.micro through
// the motion core. These run the popup's content control on the embedded catalog's view (no window, no focus,
// Detail::AddMenuPopupContentForTest) and move the highlight as the popup's pointer and key handlers move it; the catalog's rows
// "MenuPopup row highlight in", "out" and "in High Contrast (no fade)" prove the token, the frame-rate independence, the frozen
// pictures and the landings under reduced motion.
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

// A popup of 30 commands, ten of them shown (its viewport is ten rows tall).
inline DxUi::Control* MakeLongMenuPopup(DxUi::Panel& parent)
{
    std::vector<DxUi::MenuFlyoutItem> items;
    for (size_t index = 0u; index < kLongMenuRows; ++index)
        items.push_back(DxUi::MenuFlyoutItem{.text = L"Command " + std::to_wstring(index), .acceleratorText = L"Ctrl+K"});
    return DxUi::Detail::AddMenuPopupContentForTest(parent, items, DxUi::MakeDefaultThemePalette(false), 200.0f);
}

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

// A long menu on the catalog's view, ten rows shown, settled with no highlight.
inline void BuildLongMenu(Scene& scene, GraphicsFixture& gpu)
{
    static const Row row{"MenuPopup long menu", MotionToken::SpringMicro, MakeLongMenuPopup, None, NoChange};
    Build(scene, row, gpu);
    const D2D1_RECT_F first = DxUi::Detail::MenuPopupRowRectForTest(*scene.control, 0u);
    DxUi::Detail::SetMenuPopupHeightForTest(*scene.control, (first.bottom - first.top) * static_cast<float>(kShownMenuRows) + 8.0f);
    Settle(scene, 1'000u);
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
    Settle(scene, 1'000u);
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
    Frame(scene, "the change's frame");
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
        Hr(View(scene).Prepare(kWidth, kHeight), "a fade frame");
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
        Frame(scene, "the landing's frame");
        const DxUi::Detail::WorkCounterScope work;
        Settle(scene, 160u);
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
    Settle(scene, 1'000u);
    check(! State(scene).blockHeld, "the block is released once the row lands");
    Keys(scene, 2u); // the row keeps its highlight (its submenu stays open): nothing moves
    check(! State(scene).blockHeld && framesAfter(scene) == 0u, "a row that keeps its highlight moves nothing");

    SetReducedMotion(scene, true);
    Keys(scene, 3u);
    check(! State(scene).blockHeld && framesAfter(scene) == 0u, "under reduced motion the change lands: 0 frames after");
    SetReducedMotion(scene, false);
    Settle(scene, 100u);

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
    Settle(scene, 100u);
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
    Settle(scene, 1'000u);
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
    Frame(scene, "the held key's first frame");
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
            Hr(View(scene).Prepare(kWidth, kHeight), "a held-key frame");
            frameAllocations += scene.port->EndCounting();
        }
    }
    std::cout << "    [W5.4] menu popup held key: up to " << maxSlots << " moving slots, frame regions up to " << maxRegion << " px (a row " << rowPx
              << " px), " << frameAllocations << " allocations in the frames\n";
    check(maxSlots <= 4u, "at most four slots move");
    check(maxRegion <= rowPx * 5u, "a frame repaints at most the moving rows");
    check(frameAllocations == 0u, "the frames allocate nothing");
    DxUi::Detail::SetMenuPopupScrollForTest(*scene.control, 40.0f); // the row past the tenth scrolls the menu
    Keys(scene, kShownMenuRows);
    check(State(scene).movingSlots == 0u, "the scroll lands every fade");
    Settle(scene, 100u);
    check(! State(scene).blockHeld, "the block is released");
    return held;
}

inline void RunAll(GraphicsFixture& gpu)
{
    size_t failed = 0u;
    failed += TestMenuPopupFadeFramesRepaintTheirRows(gpu) ? 0u : 1u;
    failed += TestMenuPopupHighlightLandings(gpu) ? 0u : 1u;
    failed += TestMenuPopupHeldKey(gpu) ? 0u : 1u;
    Check(failed == 0u, "W5.4 menu popup row highlight");
}
} // namespace MenuPopupHighlightTests
