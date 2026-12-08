#pragma once
// Crisp geometry (plan item W5.13; Specs/UI/UI_ControlsAndLayout.md, "Hairlines"), shared by the embedded suite
// (Tests/Embedded/Embedded.Tests.CrispGeometry.h) and the native suite (Tests/Controls/Controls.Tests.IncrementalParity.cpp).
// Include after Support.Tests.IncrementalParity.h.
//
// A hairline border or separator is max(1, round(scale)) device pixels of one colour with nothing between it and the colours on
// either side: a line of pixels walked across the edge (away from corners) reads the outside colour, exactly that many pixels of
// one colour, then the inside colour on at least two pixels. A stroke centred on a pixel edge (the defect) reads two pixels of
// partial mixes instead. Every scene is a ParityScene (IncrementalParity), so the same walk runs on the embedded view and on the
// window host at 100, 125, 150 and 175%, in Light and in High Contrast.
#include <DxUi/DxUi.h>

#include <array>
#include <cmath>
#include <cstdlib>
#include <format>
#include <memory>
#include <string>
#include <vector>

namespace CrispGeometry
{
using namespace IncrementalParity;

inline constexpr std::array<UINT, 4u> kDpis{96u, 120u, 144u, 168u};

[[nodiscard]] inline int ExpectedHairlinePx(UINT dpi) noexcept
{
    return (std::max)(1, static_cast<int>(std::lround(static_cast<float>(dpi) / 96.0f)));
}

[[nodiscard]] inline uint32_t PixelOf(const ParityFrame& frame, int x, int y) noexcept
{
    if (x < 0 || y < 0 || x >= static_cast<int>(frame.widthPx) || y >= static_cast<int>(frame.heightPx))
        return 0xDEADBEEFu;
    const size_t at = (static_cast<size_t>(y) * frame.widthPx + static_cast<size_t>(x)) * 4u;
    return static_cast<uint32_t>(frame.bgra[at]) | (static_cast<uint32_t>(frame.bgra[at + 1u]) << 8u) | (static_cast<uint32_t>(frame.bgra[at + 2u]) << 16u) |
           (static_cast<uint32_t>(frame.bgra[at + 3u]) << 24u);
}

// Two pixels of one colour. The window host's presented fills carry single pixels one unit off their neighbours (seen at 125
// and 175% on the native host: F9 in a FA fill, F1 and F3 in an F2 header); a pixel a stroke covers in part differs from both
// sides by far more (a half-covered hairline is half way between them), so two units per channel tell the two apart.
[[nodiscard]] inline bool SameColour(uint32_t a, uint32_t b) noexcept
{
    for (uint32_t shift = 0u; shift < 32u; shift += 8u)
    {
        const int left  = static_cast<int>((a >> shift) & 0xFFu);
        const int right = static_cast<int>((b >> shift) & 0xFFu);
        if (std::abs(left - right) > 2)
            return false;
    }
    return true;
}

// One line of pixels across an edge: from `startDip` (outside the edge), `lengthDip` long, along +x, -x, +y or -y.
struct Crossing final
{
    const char* what = "";
    D2D1_POINT_2F startDip{};
    int dx          = 0;
    int dy          = 1;
    float lengthDip = 12.0f;
};

struct CrossingResult final
{
    bool ok    = false;
    int edgeAt = -1; // the first pixel (along the walk) of the line, -1 when none
    std::string message;
};

// The walk (W5.13 gate): the outside colour, exactly `expectedPx` pixels of one colour, then the inside colour twice.
[[nodiscard]] inline CrossingResult WalkCrossing(const ParityFrame& frame, const Crossing& crossing, int expectedPx)
{
    const float scale = frame.dpi / 96.0f;
    const int x0      = static_cast<int>(std::floor(crossing.startDip.x * scale));
    const int y0      = static_cast<int>(std::floor(crossing.startDip.y * scale));
    const int count   = static_cast<int>(std::ceil(crossing.lengthDip * scale));
    std::vector<uint32_t> line;
    for (int step = 0; step < count; ++step)
        line.push_back(PixelOf(frame, x0 + crossing.dx * step, y0 + crossing.dy * step));
    std::string seen;
    for (const uint32_t pixel : line)
        seen += std::format(" {:08X}", pixel);
    CrossingResult result;
    const auto fail = [&](std::string_view why)
    {
        result.message = std::format("{} at {} dpi ({}, {} px, step {},{}): {}; expected {} px of one colour; pixels (ARGB):{}",
                                     crossing.what,
                                     frame.dpi,
                                     x0,
                                     y0,
                                     crossing.dx,
                                     crossing.dy,
                                     why,
                                     expectedPx,
                                     seen);
        return result;
    };
    if (line.size() < 4u)
        return fail("the walk is too short");
    size_t edge = 1u;
    while (edge < line.size() && SameColour(line[edge], line[0]))
        ++edge;
    if (edge >= line.size())
    {
        // A borderless fill in the outside's own colour shows no edge at all (the ComboBox field on the window's white).
        if (expectedPx == 0)
        {
            result.ok = true;
            return result;
        }
        return fail("no line crossed");
    }
    result.edgeAt = static_cast<int>(edge);
    if (expectedPx == 0)
    {
        // A borderless fill: its edge is crisp, the outside colour then the fill on whole pixels.
        if (edge + 1u >= line.size() || ! SameColour(line[edge], line[edge + 1u]))
            return fail(std::format("the fill's edge is a partial pixel {:08X}", line[edge]));
        result.ok = true;
        return result;
    }
    size_t run = 0u;
    while (edge + run < line.size() && SameColour(line[edge + run], line[edge]))
        ++run;
    if (edge + run + 1u >= line.size())
        return fail("the walk ends inside the line");
    if (! SameColour(line[edge + run], line[edge + run + 1u]))
        return fail(std::format("a {}-pixel run is followed by a partial pixel {:08X} before the inside {:08X}", run, line[edge + run], line[edge + run + 1u]));
    if (static_cast<int>(run) != expectedPx)
        return fail(std::format("the line is {} px wide", run));
    result.ok = true;
    return result;
}

enum CrispSlot : size_t
{
    kCrispRoot,
    kCrispButton,
    kCrispField,
    kCrispCard,
    kCrispCheckbox,
    kCrispCombo,
    kCrispSeparator,
    kCrispVerticalSeparator,
    kCrispTabs,
    kCrispGrid,
    kCrispSlotCount,
};
static_assert(kCrispSlotCount <= kParitySlots);

// Odd DIP positions, so that 125% and 175% put the edges between device pixels before they are snapped.
template <typename Scene> void BuildCrispScene(Scene& scene, std::shared_ptr<ParityGridModel>& gridModel)
{
    auto root         = std::make_unique<DxUi::Panel>();
    auto& slots       = scene.slots;
    slots[kCrispRoot] = root.get();
    const auto place  = [](DxUi::Control* control, float left, float top, float right, float bottom)
    { control->SetBounds(D2D1::RectF(left, top, right, bottom)); };
    place(slots[kCrispButton] = root->AddChild<DxUi::Button>(L"Crisp"), 13.0f, 17.0f, 133.0f, 49.0f);
    place(slots[kCrispField] = root->AddChild<DxUi::TextField>(L""), 13.0f, 61.0f, 213.0f, 93.0f);
    place(slots[kCrispCard] = root->AddChild<DxUi::CardPanel>(), 233.0f, 17.0f, 433.0f, 117.0f);
    place(slots[kCrispCheckbox] = root->AddChild<DxUi::Checkbox>(L"Check"), 13.0f, 105.0f, 213.0f, 133.0f);
    auto* combo = root->AddChild<DxUi::ComboBox>();
    combo->SetItems({{L"a", L"Alpha"}, {L"b", L"Beta"}});
    combo->SetSelectedIndex(1u);
    place(slots[kCrispCombo] = combo, 233.0f, 133.0f, 433.0f, 165.0f);
    auto* horizontal = root->AddChild<DxUi::Separator>();
    horizontal->SetOrientation(DxUi::SeparatorOrientation::Horizontal);
    place(slots[kCrispSeparator] = horizontal, 13.0f, 145.0f, 213.0f, 153.0f);
    auto* vertical = root->AddChild<DxUi::Separator>();
    vertical->SetOrientation(DxUi::SeparatorOrientation::Vertical);
    place(slots[kCrispVerticalSeparator] = vertical, 453.0f, 17.0f, 461.0f, 117.0f);
    auto* tabs = root->AddChild<DxUi::TabControl>();
    tabs->AddTab<DxUi::Label>(L"First tab", L"Page one");
    tabs->AddTab<DxUi::Label>(L"Second", L"Page two");
    place(slots[kCrispTabs] = tabs, 13.0f, 181.0f, 313.0f, 301.0f);
    gridModel         = std::make_shared<ParityGridModel>();
    gridModel->rows   = 6u;
    auto* gridControl = root->AddChild<DxUi::Grid>();
    gridControl->SetModel(gridModel.get());
    place(slots[kCrispGrid] = gridControl, 333.0f, 181.0f, 633.0f, 401.0f);
    scene.SetRoot(std::move(root));
}

[[nodiscard]] inline DxUi::ThemePalette CrispTheme(bool highContrast)
{
    if (! highContrast)
        return ParityTheme(false);
    // The system's high-contrast colors: white on black, a cyan accent (as the Grid's high-contrast rendering test).
    DxUi::ThemeColors colors{.sizeBytes = sizeof(DxUi::ThemeColors)};
    colors.backgroundArgb          = 0xFF000000u;
    colors.textArgb                = 0xFFFFFFFFu;
    colors.selectionBackgroundArgb = 0xFF1AEBFFu;
    colors.selectionTextArgb       = 0xFF000000u;
    colors.accentArgb              = 0xFF1AEBFFu;
    colors.darkMode                = TRUE;
    colors.highContrast            = TRUE;
    colors.darkBase                = TRUE;
    DxUi::ThemePalette theme       = DxUi::MakeThemePalette(colors);
    theme.reducedMotion            = true;
    theme.overlayMaterial          = DxUi::OverlayMaterial::Solid;
    return theme;
}

// Every crossing of the scene at one scale; returns the failures (empty when every line is crisp).
[[nodiscard]] inline std::vector<std::string> CheckCrispScene(const ParityFrame& frame, UINT dpi, bool highContrast)
{
    const int expected = ExpectedHairlinePx(dpi);
    std::vector<std::string> failures;
    // A control drawn without a border (the default Light Button, the ComboBox field) is checked for a crisp fill edge.
    const auto walk = [&](const Crossing& crossing, bool bordered = true) -> CrossingResult
    {
        CrossingResult result = WalkCrossing(frame, crossing, bordered ? expected : 0);
        if (! result.ok)
            failures.push_back(std::string(highContrast ? "high contrast: " : "light: ") + result.message);
        return result;
    };
    // Each walk starts 4 DIP outside the edge and ends inside the control, away from corners and text.
    walk({"Button top edge", {73.0f, 13.0f}, 0, 1, 12.0f}, highContrast);
    walk({"Button left edge", {9.0f, 33.0f}, 1, 0, 9.0f}, highContrast);
    walk({"TextField top edge", {150.0f, 57.0f}, 0, 1, 12.0f});
    walk({"TextField left edge", {9.0f, 77.0f}, 1, 0, 9.0f});
    walk({"CardPanel top edge", {333.0f, 13.0f}, 0, 1, 12.0f});
    walk({"CardPanel left edge", {229.0f, 67.0f}, 1, 0, 12.0f});
    // The indicator: 16 DIP square, 7 DIP in from the Checkbox's left, centred vertically (DxUi.Controls.cpp, Checkbox::Paint).
    walk({"Checkbox indicator top edge", {27.0f, 108.0f}, 0, 1, 10.0f});
    walk({"Checkbox indicator left edge", {15.0f, 119.0f}, 1, 0, 10.0f});
    walk({"ComboBox field top edge", {273.0f, 129.0f}, 0, 1, 12.0f}, false);
    walk({"ComboBox field left edge", {229.0f, 149.0f}, 1, 0, 9.0f}, false);
    walk({"Separator (horizontal)", {113.0f, 145.5f}, 0, 1, 7.0f});
    walk({"Separator (vertical)", {453.5f, 67.0f}, 1, 0, 7.0f});
    // The selected tab: down from inside the header's background into the tab; then across its left side a little below that.
    const CrossingResult tabTop = walk({"TabControl selected tab top edge", {40.0f, 183.0f}, 0, 1, 14.0f});
    if (tabTop.edgeAt >= 0)
    {
        const float tabTopDip = 183.0f + static_cast<float>(tabTop.edgeAt) * 96.0f / static_cast<float>(dpi);
        walk({"TabControl selected tab left edge", {15.0f, tabTopDip + 12.0f}, 1, 0, 14.0f});
    }
    walk({"Grid top edge", {483.0f, 177.0f}, 0, 1, 10.0f});
    walk({"Grid left edge", {329.0f, 300.0f}, 1, 0, 10.0f});
    walk({"Grid header separator", {393.0f, 191.0f}, 1, 0, 40.0f});
    return failures;
}

// The gate on one host: every scale, Light then High Contrast, each on a freshly built scene.
template <typename Scene, typename MakeScene> void RunCrispHairlines(MakeScene make, std::string_view host)
{
    std::vector<std::string> failures;
    for (const bool highContrast : {false, true})
        for (const UINT dpi : kDpis)
        {
            std::unique_ptr<Scene> scene = make();
            std::shared_ptr<ParityGridModel> gridModel;
            scene->SetDpi(dpi);
            scene->Host().SetTheme(CrispTheme(highContrast));
            BuildCrispScene(*scene, gridModel);
            const ParityFrame frame = scene->Capture(false);
            for (std::string& failure : CheckCrispScene(frame, dpi, highContrast))
                failures.push_back(std::move(failure));
        }
    for (const std::string& failure : failures)
        std::cerr << "  " << host << " W5.13 " << failure << '\n';
    if (! failures.empty())
        Fail(std::format(
            "W5.13: {} hairline crossing(s) on the {} host are not exactly max(1, round(scale)) device pixels of one colour", failures.size(), host));
    std::cout << "PASS W5.13 " << host << " hairlines are whole device pixels at 100, 125, 150 and 175% in Light and High Contrast\n";
}
// W5.13 part 2: a CardPanel holding a Label slides in by an animated pure translation (SpringSpatial, from a fractional
// offset). In every frame the translation the paint uses (RenderEffectsAccess::Current, which paint, hit testing and the
// mapping helpers all read) has its Y on whole device pixels, and MapRectOut agrees with it; once the motion rests the
// translation is the exact target (identity), X within 1/64 device pixel. Returns the failures.
template <typename Scene, typename MakeScene> void RunSnappedTranslation(MakeScene make, std::string_view host)
{
    std::vector<std::string> failures;
    size_t fractionalFrames = 0u;
    for (const UINT dpi : kDpis)
    {
        std::unique_ptr<Scene> scene = make();
        if constexpr (requires { scene->ShowWithoutActivation(); })
            scene->ShowWithoutActivation();
        scene->SetDpi(dpi);
        DxUi::ThemePalette theme = CrispTheme(false);
        theme.reducedMotion      = false;
        scene->Host().SetTheme(theme);
        auto root  = std::make_unique<DxUi::Panel>();
        auto* card = root->AddChild<DxUi::CardPanel>();
        card->SetBounds(D2D1::RectF(40.0f, 40.0f, 240.0f, 120.0f));
        card->AddChild<DxUi::Label>(L"Sliding text")->SetBounds(D2D1::RectF(52.0f, 60.0f, 230.0f, 84.0f));
        scene->slots[0] = root.get();
        scene->slots[1] = card;
        scene->SetRoot(std::move(root));
        card->SetRenderTransform(D2D1::Matrix3x2F::Translation(13.7f, 37.3f));
        static_cast<void>(scene->Capture(false));
        card->SetRenderTransform(D2D1::Matrix3x2F::Identity(), DxUi::PropertyMotion::SpringSpatial);
        const float scale = static_cast<float>(dpi) / 96.0f;
        for (int frame = 0; frame < 150; ++frame)
        {
            scene->Advance(16u);
            static_cast<void>(scene->Capture(false));
            const DxUi::RenderEffectsAccess::Sample sample = DxUi::RenderEffectsAccess::Current(*card);
            const float yPx                                = sample.matrix._32 * scale;
            const float xPx                                = sample.matrix._31 * scale;
            if (std::fabs(xPx - std::round(xPx)) > 1.0f / 64.0f)
                ++fractionalFrames;
            if (std::fabs(yPx - std::round(yPx)) > 1.0e-3f)
                failures.push_back(std::format("{} dpi frame {}: the drawn Y translation is {} px", dpi, frame, yPx));
            const D2D1_RECT_F mapped = DxUi::RenderEffectsAccess::MapRectOut(*card, card->GetBounds());
            if (std::fabs(mapped.top - (card->GetBounds().top + sample.matrix._32)) > 1.0e-4f)
                failures.push_back(std::format("{} dpi frame {}: MapRectOut top {} disagrees with the drawn translation", dpi, frame, mapped.top));
        }
        const DxUi::RenderEffectsAccess::Sample rest = DxUi::RenderEffectsAccess::Current(*card);
        if (std::fabs(rest.matrix._31 * scale) > 1.0f / 64.0f || rest.matrix._32 != 0.0f)
            failures.push_back(std::format("{} dpi at rest: the translation is ({}, {}) DIP, not the identity", dpi, rest.matrix._31, rest.matrix._32));
    }
    for (const std::string& failure : failures)
        std::cerr << "  " << host << " W5.13 " << failure << '\n';
    if (! failures.empty())
        Fail(std::format("W5.13: a translated subtree is drawn {} time(s) with its Y between device pixels on the {} host", failures.size(), host));
    std::cout << "PASS W5.13 " << host << " translated subtrees move by whole device pixels vertically (" << fractionalFrames
              << " frames with X between pixels, as allowed)\n";
}
} // namespace CrispGeometry
