#pragma once
// Page transitions drawn from content (plan item W5.6; Specs/UI/UI_ControlsAndLayout.md, "Page transitions"): the
// "page-transition" script of the incremental-versus-fresh oracle, shared by the embedded suite
// (Tests/Embedded/Embedded.Tests.PageTransitions.h) and the native suite (Tests/Controls/Controls.Tests.IncrementalParity.cpp).
// Include after Support.Tests.IncrementalParity.h.
//
// With motion on, a PageHost beside a still label changes its page with and without a connected element, is retargeted
// mid-flight (twice in a row), lands, and changes again at random instants: the incremental scene repaints only its paint
// region (the embedded view) or culls against the window (the window host), the fresh scene paints whole. They agree only if
// the area every transition frame draws in (the pages' offsets, the flying element) joins the region.
#include <DxUi/DxUi.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace PageTransitionScript
{
using namespace IncrementalParity;

// Rule 2's comparison (both hosts): the pixels of `drawn` that differ from `live`, the largest channel difference, and how many
// of the differing pixels are fully covered ones. A pixel counts as fully covered when it and its eight neighbours have the
// same colour in `live`: inside a flat area, away from every antialiased shape edge and glyph edge (where coverage is partial).
struct CoverageDifference
{
    size_t pixels       = 0u;
    int largestChannel  = 0;
    size_t fullyCovered = 0u;
    uint32_t minX       = UINT32_MAX; // the device-pixel box of the differing pixels
    uint32_t minY       = UINT32_MAX;
    uint32_t maxX       = 0u;
    uint32_t maxY       = 0u;
};

[[nodiscard]] inline CoverageDifference CompareCoverage(
    const std::vector<uint8_t>& live, const std::vector<uint8_t>& drawn, uint32_t width, uint32_t height, bool dump)
{
    CoverageDifference difference;
    if (live.size() != drawn.size() || live.size() != static_cast<size_t>(width) * height * 4u)
        return CoverageDifference{(std::max)(live.size(), drawn.size()) / 4u, 255, (std::max)(live.size(), drawn.size()) / 4u};
    const auto same = [&](size_t a, size_t b) noexcept { return std::memcmp(&live[a * 4u], &live[b * 4u], 4u) == 0; };
    for (uint32_t y = 0u; y < height; ++y)
        for (uint32_t x = 0u; x < width; ++x)
        {
            const size_t index = (static_cast<size_t>(y) * width) + x;
            int largest        = 0;
            for (size_t channel = 0u; channel < 4u; ++channel)
                largest = (std::max)(largest, std::abs(static_cast<int>(live[(index * 4u) + channel]) - static_cast<int>(drawn[(index * 4u) + channel])));
            if (largest == 0)
                continue;
            ++difference.pixels;
            difference.largestChannel = (std::max)(difference.largestChannel, largest);
            difference.minX           = (std::min)(difference.minX, x);
            difference.minY           = (std::min)(difference.minY, y);
            difference.maxX           = (std::max)(difference.maxX, x);
            difference.maxY           = (std::max)(difference.maxY, y);
            bool flat                 = x > 0u && y > 0u && x + 1u < width && y + 1u < height;
            for (ptrdiff_t dy = -1; flat && dy <= 1; ++dy)
                for (ptrdiff_t dx = -1; flat && dx <= 1; ++dx)
                    flat = same(index, static_cast<size_t>(static_cast<ptrdiff_t>(index) + (dy * static_cast<ptrdiff_t>(width)) + dx));
            if (flat)
                ++difference.fullyCovered;
            if (dump && difference.pixels <= 20u)
                std::cout << "  pixel (" << x << ", " << y << ") differs by " << largest << (flat ? ", fully covered" : "") << '\n';
        }
    return difference;
}

// Rule 2 as the conductor restated it: within 1 level per channel on every pixel, and only partially covered pixels differ at
// all (the compositing order, the page drawn over transparent and then over its backdrop instead of on the backdrop directly,
// rounds an antialiased edge's blend differently by at most 1 level).
[[nodiscard]] inline bool WithinRule2(const CoverageDifference& difference) noexcept
{
    return difference.largestChannel <= 1 && difference.fullyCovered == 0u;
}

enum PageSlot : size_t
{
    kPageRoot,
    kPages,
    kStill,
    kPageSlotCount,
};
static_assert(kPageSlotCount <= kParitySlots);

inline constexpr D2D1_RECT_F kPageHostBounds{20.0f, 40.0f, 420.0f, 300.0f};

// A page of a card, a caption, a button and the connected button, whose place depends on `index` (the flight differs per
// change).
[[nodiscard]] inline std::unique_ptr<DxUi::Control> MakeParityPage(size_t index)
{
    const D2D1_RECT_F b = kPageHostBounds;
    auto page           = std::make_unique<DxUi::Panel>();
    page->AddChild<DxUi::CardPanel>()->SetBounds(D2D1::RectF(b.left + 6.0f, b.top + 6.0f, b.right - 6.0f, b.bottom - 6.0f));
    page->AddChild<DxUi::Label>(L"Page " + std::to_wstring(index))->SetBounds(D2D1::RectF(b.left + 16.0f, b.top + 14.0f, b.left + 260.0f, b.top + 40.0f));
    page->AddChild<DxUi::Button>(L"Continue")->SetBounds(D2D1::RectF(b.left + 16.0f, b.bottom - 50.0f, b.left + 140.0f, b.bottom - 16.0f));
    auto* hero         = page->AddChild<DxUi::Button>(L"Open " + std::to_wstring(index));
    const float left   = b.left + 20.0f + static_cast<float>((index * 97u) % 220u);
    const float top    = b.top + 52.0f + static_cast<float>((index * 53u) % 120u);
    const float growth = static_cast<float>(index % 3u) * 20.0f;
    hero->SetBounds(D2D1::RectF(left, top, left + 110.0f + growth, top + 36.0f + growth * 0.5f));
    hero->SetPrimary(true);
    hero->SetConnectedAnimationKey(L"hero");
    return page;
}

template <typename Scene> void BuildPageTransitionScene(Scene& scene)
{
    // Motion is on: the window host ticks only while its window is shown (without activation, off screen).
    if constexpr (requires { scene.ShowWithoutActivation(); })
        scene.ShowWithoutActivation();
    DxUi::ThemePalette theme = ParityTheme(false);
    theme.reducedMotion      = false;
    scene.Host().SetTheme(theme);
    auto root        = std::make_unique<DxUi::Panel>();
    auto& slots      = scene.slots;
    slots[kPageRoot] = root.get();
    auto* still      = root->AddChild<DxUi::Label>(L"Beside the pages");
    still->SetBounds(D2D1::RectF(440.0f, 40.0f, 640.0f, 70.0f));
    slots[kStill] = still;
    auto* pages   = root->AddChild<DxUi::PageHost>();
    pages->SetBounds(kPageHostBounds);
    pages->SetPage(MakeParityPage(0u));
    slots[kPages] = pages;
    scene.SetRoot(std::move(root));
}

template <typename Scene> void StepPageTransition(Scene& scene, Rng& rng, size_t step)
{
    auto* pages       = static_cast<DxUi::PageHost*>(scene.slots[kPages]);
    const auto change = [&](bool connected) { pages->SetPage(MakeParityPage(step), connected ? L"hero" : L""); };
    // A fixed opening covers each case once; random steps follow.
    switch (step)
    {
        case 1u:
            NoteStep("a page change without a connected element");
            change(false);
            scene.Advance(16u);
            return;
        case 2u:
            NoteStep("the plain transition in flight");
            scene.Advance(60u);
            return;
        case 3u:
            NoteStep("the plain transition lands");
            scene.Advance(400u);
            return;
        case 4u:
            NoteStep("a page change with a connected element");
            change(true);
            scene.Advance(16u);
            return;
        case 5u:
            NoteStep("the connected element in flight");
            scene.Advance(70u);
            return;
        case 6u:
            NoteStep("a retarget mid-flight");
            change(true);
            scene.Advance(16u);
            return;
        case 7u:
            NoteStep("the retargeted transition in flight");
            scene.Advance(40u);
            return;
        case 8u:
            NoteStep("a second retarget during the first");
            change(false);
            scene.Advance(8u);
            return;
        case 9u:
            NoteStep("everything lands");
            scene.Advance(1000u);
            return;
        default: break;
    }
    switch (rng.Below(5u))
    {
        case 0u:
            NoteStep("a page change, connected or not");
            change(rng.Below(2u) == 0u);
            scene.Advance(8u + rng.Below(40u));
            break;
        case 1u:
            NoteStep("the still label beside the pages changes");
            static_cast<DxUi::Label*>(scene.slots[kStill])->SetText(L"Beside the pages " + std::to_wstring(step));
            break;
        case 2u:
            NoteStep("pointer over the pages");
            scene.Pointer(ParityPointer::Move, CenterOf(*pages));
            break;
        default:
            NoteStep("advance");
            scene.Advance(8u + rng.Below(160u));
            break;
    }
}

inline constexpr std::array<uint64_t, 2u> kPageTransitionSeeds{0x5EED0560A1u, 0x5EED0560B2u};
template <typename Scene> [[nodiscard]] ParityScript<Scene> Script()
{
    return {"page-transition", kPageTransitionSeeds, 30u, &BuildPageTransitionScene<Scene>, &StepPageTransition<Scene>};
}
} // namespace PageTransitionScript
