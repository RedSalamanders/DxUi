#pragma once
// Crisp geometry (plan item W5.13) on the embedded view, WARP: the shared hairline walk (Support.Tests.CrispGeometry.h) at
// 100, 125, 150 and 175%, in Light and High Contrast, and a card sliding in fractional steps (Embedded.Tests.CrispMotion.h).
// `DxUi.EmbeddedTests.exe --test-crisp-geometry` runs it alone.
#include "Embedded.Tests.IncrementalParity.h"
#include "Support.Tests.CrispGeometry.h"

#include "Embedded.Tests.CrispGrid.h"
#include "Embedded.Tests.CrispMotion.h"

namespace CrispGeometryTests
{
inline void TestEmbeddedHairlinesAreWholeDevicePixels(GraphicsFixture& gpu)
{
    const auto make = [&] { return std::make_unique<EmbeddedParity::EmbeddedParityScene>(gpu.device.get()); };
    CrispGeometry::RunCrispHairlines<EmbeddedParity::EmbeddedParityScene>(make, "embedded");
}

inline void TestEmbeddedTranslationSnapsY(GraphicsFixture& gpu)
{
    const auto make = [&] { return std::make_unique<EmbeddedParity::EmbeddedParityScene>(gpu.device.get()); };
    CrispGeometry::RunSnappedTranslation<EmbeddedParity::EmbeddedParityScene>(make, "embedded");
}

// M1: a card sliding by fractional steps, vertically and diagonally, keeps a whole border row and its text's rows, in pixels.
inline void TestEmbeddedSlidingCardKeepsTextOnItsBorder(GraphicsFixture& gpu)
{
    const auto make = [&] { return std::make_unique<EmbeddedParity::EmbeddedParityScene>(gpu.device.get()); };
    CrispMotion::RunSlidingCardKeepsTextOnItsBorder<EmbeddedParity::EmbeddedParityScene>(make, "embedded");
}

// W5.13 round 3: a card in a ScrollPanel scrolled by whole device pixels (the scroll offset's translation), in pixels.
inline void TestEmbeddedScrolledCardKeepsTextOnItsBorder(GraphicsFixture& gpu)
{
    const auto make = [&] { return std::make_unique<EmbeddedParity::EmbeddedParityScene>(gpu.device.get()); };
    CrispMotion::RunScrolledCardKeepsTextOnItsBorder<EmbeddedParity::EmbeddedParityScene>(make, "embedded");
}

// The extent, in device pixels, of what differs from the first pixel of a line of `count` pixels from (x, y) along (dx, dy),
// and whether each of those pixels is `colour` drawn over that first pixel (no partial pixel at either end).
struct ShapeExtent final
{
    int pixels = 0;
    bool crisp = true;
    std::string seen;
};

[[nodiscard]] inline ShapeExtent MeasureShape(const IncrementalParity::ParityFrame& frame, int x, int y, int dx, int dy, int count, const D2D1_COLOR_F& colour)
{
    ShapeExtent extent;
    const uint32_t outside = CrispGeometry::PixelOf(frame, x, y);
    const uint32_t shape   = CrispGeometry::BlendOver(colour, outside);
    for (int step = 0; step < count; ++step)
    {
        const uint32_t pixel = CrispGeometry::PixelOf(frame, x + dx * step, y + dy * step);
        extent.seen += std::format(" {:08X}", pixel);
        if (CrispGeometry::SameColour(pixel, outside))
            continue;
        ++extent.pixels;
        extent.crisp = extent.crisp && CrispGeometry::SameColour(pixel, shape);
    }
    return extent;
}

// W5.13 review M3 (decided): a shape whose border has its fill's colour is exactly its snapped rectangle (before W5.13 the
// same-coloured 1 DIP stroke made it 0.5 DIP larger on every side). At 100% and 150%, in device pixels: the ProgressBar's track
// is its stated 2 DIP high, and the ComboBox's focus accent is its stated 3 DIP wide (from 3 to 6 DIP inside the field's left
// edge), each edge snapped to the nearest device pixel, with no partial pixel. High Contrast shows the accent with focus alone.
inline void TestEmbeddedSameColourShapesKeepTheirStatedSize(GraphicsFixture& gpu)
{
    std::vector<std::string> failures;
    for (const UINT dpi : {96u, 144u})
    {
        EmbeddedParity::EmbeddedParityScene scene(gpu.device.get());
        scene.SetDpi(dpi);
        scene.Host().SetTheme(CrispGeometry::CrispTheme(true));
        auto root      = std::make_unique<DxUi::Panel>();
        auto* progress = root->AddChild<DxUi::ProgressBar>();
        progress->SetValue(0.0); // the track alone
        progress->SetBounds(D2D1::RectF(40.0f, 120.0f, 240.0f, 140.0f));
        auto* combo = root->AddChild<DxUi::ComboBox>();
        combo->SetBounds(D2D1::RectF(41.0f, 40.0f, 241.0f, 72.0f));
        scene.slots[0] = root.get();
        scene.SetRoot(std::move(root));
        scene.Host().SetFocusControl(combo, false);
        const IncrementalParity::ParityFrame frame = scene.Capture(false);
        const float scale                          = static_cast<float>(dpi) / 96.0f;
        const DxUi::ThemePalette& theme            = scene.Host().GetTheme();
        const auto px                              = [scale](float dip) noexcept { return static_cast<int>(std::lround(dip * scale)); };
        // The track: 2 DIP centred in the 20 DIP bounds (129 to 131 DIP), walked down at x 200 DIP from 124 DIP.
        const ShapeExtent track = MeasureShape(frame, px(200.0f), px(124.0f), 0, 1, px(12.0f), DxUi::ResolveProgressBarVisualStyle(theme).trackFill);
        const int trackExpected = px(131.0f) - px(129.0f);
        if (track.pixels != trackExpected || ! track.crisp)
            failures.push_back(std::format("{} dpi: the ProgressBar track is {} px high{}, not {} px (2 DIP); pixels:{}",
                                           dpi,
                                           track.pixels,
                                           track.crisp ? "" : " with partial pixels",
                                           trackExpected,
                                           track.seen));
        // The accent: 44 to 47 DIP, walked across at the field's middle from 42 DIP.
        const D2D1_COLOR_F accentColour =
            DxUi::ResolveComboBoxVisualStyle(theme, DxUi::ComboBoxVariant::Modern, true, false, false, true, scene.Host().IsKeyboardFocusVisible()).focusAccent;
        const ShapeExtent accent = MeasureShape(frame, px(42.0f), px(56.0f), 1, 0, px(8.0f), accentColour);
        const int accentExpected = px(47.0f) - px(44.0f);
        if (accent.pixels != accentExpected || ! accent.crisp)
            failures.push_back(std::format("{} dpi: the ComboBox focus accent is {} px wide{}, not {} px (3 DIP); pixels:{}",
                                           dpi,
                                           accent.pixels,
                                           accent.crisp ? "" : " with partial pixels",
                                           accentExpected,
                                           accent.seen));
    }
    for (const std::string& failure : failures)
        std::cerr << "  embedded W5.13 " << failure << '\n';
    if (! failures.empty())
        IncrementalParity::Fail(std::format("W5.13: {} same-coloured shape(s) are not their stated size in device pixels", failures.size()));
    std::cout << "PASS W5.13 embedded the ProgressBar track and the ComboBox focus accent are their stated size at 100 and 150%\n";
}

inline void RunAll(GraphicsFixture& gpu)
{
    TestEmbeddedHairlinesAreWholeDevicePixels(gpu);
    TestEmbeddedSlidingCardKeepsTextOnItsBorder(gpu);
    TestEmbeddedScrolledCardKeepsTextOnItsBorder(gpu);
    TestEmbeddedTranslationSnapsY(gpu);
    CrispGridTests::RunAll(gpu); // L1 to L4 (Embedded.Tests.CrispGrid.h)
    TestEmbeddedSameColourShapesKeepTheirStatedSize(gpu);
}
} // namespace CrispGeometryTests
