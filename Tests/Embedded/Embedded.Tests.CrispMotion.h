#pragma once
// Crisp geometry in motion (plan item W5.13, review finding M1), in pixels, shared by the embedded suite
// (Tests/Embedded/Embedded.Tests.CrispGeometry.h) and the native Rendering suite (Tests/Controls/Controls.Tests.IncrementalParity.cpp).
// Include after Support.Tests.IncrementalParity.h and Support.Tests.CrispGeometry.h.
//
// A bordered CardPanel holding a Label is moved by a render transform (SetRenderTransform, a pure translation) in small
// fractional steps, vertically and then diagonally, at 100, 125, 150 and 175%. In every frame the card's top border is a whole
// row (max(1, round(scale)) rows) of the full border colour, with the colour outside the card right above it and the card's
// fill right below it (no partial row on either side), and the text's first ink row is as many device pixel rows under the
// border's first row as in the first frame. A translation drawn with its Y between device pixels (the snap in
// RenderEffectsAccess::SampleAt switched off) spreads the border over two rows of partial colour and fails the first check.
//
// The text holds at 125, 150 and 175% too (W5.13 round 3). Direct2D's snapped text baseline rounds dip * scale * pixelsPerDip +
// translation with the world's translation unscaled (the rule SnapCellGlyphRunAxis in src/Controls/DxUi.GridGlyphRuns.h
// reproduces): a translation of k device pixels drawn as k / pixelsPerDip DIPs put the baseline (k - k / pixelsPerDip) off a
// whole pixel, and the text's first ink row moved by one row against the border in 114 of 306 frames on the embedded host and
// 102 on the window host. RenderEffectsAccess::Push now paints such a subtree at 96 DPI with the pixel scale in the world
// transform, so the translation DirectWrite adds is whole device pixels.
#include <DxUi/DxUi.h>

#include "Support.Tests.PageTransitions.h"
#include "Support/RetainedCaches.Tests.Hooks.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <climits>
#include <cmath>
#include <cstring>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace CrispMotion
{
using namespace IncrementalParity;

// The scrolled card's text at 125, 150 and 175% (RunScrolledCardKeepsTextOnItsBorder): OPEN, true once a ScrollPanel's offset
// moves its text by whole device pixels at every scale.
inline constexpr bool kEnforceScrolledTextRowsAtFractionalScales = false;

// W5.13 round 3c, point 1: the world and DPI a child of the moved Panel paints under (it draws nothing).
class RigidWorldProbe final : public DxUi::Control
{
public:
    RigidWorldProbe()                                  = default;
    RigidWorldProbe(const RigidWorldProbe&)            = delete;
    RigidWorldProbe& operator=(const RigidWorldProbe&) = delete;
    RigidWorldProbe(RigidWorldProbe&&)                 = delete;
    RigidWorldProbe& operator=(RigidWorldProbe&&)      = delete;
    ~RigidWorldProbe() override                        = default;
    void Paint(DxUi::ControlHost& host) const override
    {
        if (ID2D1DeviceContext* const dc = host.GetDeviceContext())
        {
            dc->GetTransform(&world);
            float dpiY = 0.0f;
            dc->GetDpi(&dpi, &dpiY);
            // Round 4b, point 3: the text rendering the subtree is drawn with, as the context has it at paint time.
            antialias = dc->GetTextAntialiasMode();
            wil::com_ptr_nothrow<IDWriteRenderingParams> params;
            dc->GetTextRenderingParams(params.put());
            hasParams = params != nullptr;
            if (params)
            {
                renderingMode  = static_cast<int>(params->GetRenderingMode());
                gamma          = params->GetGamma();
                contrast       = params->GetEnhancedContrast();
                clearTypeLevel = params->GetClearTypeLevel();
                geometry       = static_cast<int>(params->GetPixelGeometry());
            }
            ++paints;
        }
    }
    // The parameters round 3d measured the window host's ClearType cases of kRigidNamedExceptions with: antialias DEFAULT (the
    // context's default, ClearType where the host forces it), rendering mode DEFAULT, gamma 1.8, enhanced contrast 0.5,
    // ClearType level 1, RGB pixel geometry.
    [[nodiscard]] bool HasMeasuredTextRendering() const noexcept
    {
        return antialias == D2D1_TEXT_ANTIALIAS_MODE_DEFAULT && hasParams && renderingMode == static_cast<int>(DWRITE_RENDERING_MODE_DEFAULT) &&
               std::fabs(gamma - 1.8f) < 0.005f && std::fabs(contrast - 0.5f) < 0.005f && std::fabs(clearTypeLevel - 1.0f) < 0.005f &&
               geometry == static_cast<int>(DWRITE_PIXEL_GEOMETRY_RGB);
    }
    [[nodiscard]] std::string DescribeTextRendering() const
    {
        if (! hasParams)
            return std::format("antialias {}, no rendering parameters", static_cast<int>(antialias));
        return std::format("antialias {}, mode {}, gamma {:.2f}, enhanced contrast {:.2f}, ClearType level {:.2f}, pixel geometry {}",
                           static_cast<int>(antialias),
                           renderingMode,
                           gamma,
                           contrast,
                           clearTypeLevel,
                           geometry);
    }
    mutable D2D1_MATRIX_3X2_F world{};
    mutable float dpi                          = 0.0f;
    mutable size_t paints                      = 0u;
    mutable D2D1_TEXT_ANTIALIAS_MODE antialias = D2D1_TEXT_ANTIALIAS_MODE_DEFAULT;
    mutable bool hasParams                     = false;
    mutable int renderingMode                  = -1;
    mutable float gamma                        = 0.0f;
    mutable float contrast                     = 0.0f;
    mutable float clearTypeLevel               = 0.0f;
    mutable int geometry                       = -1;
};

struct CardRows final
{
    int border = -1; // the first row of the top border (the first row under the card's top that differs from the outside)
    int ink    = -1; // the first row of the text's ink
};

// One frame's border and ink rows along the column `columnPx`; failures are appended, prefixed with `where`.
[[nodiscard]] inline std::optional<CardRows> MeasureCardRows(const ParityFrame& frame,
                                                             int columnPx,
                                                             int outsideRow,
                                                             int inkLeftPx,
                                                             int inkRightPx,
                                                             int searchRows,
                                                             int hairlinePx,
                                                             const std::optional<uint32_t>& borderColour,
                                                             const std::optional<uint32_t>& fillColour,
                                                             const std::string& where,
                                                             std::vector<std::string>& failures)
{
    const uint32_t outside = CrispGeometry::PixelOf(frame, columnPx, outsideRow);
    CardRows rows;
    for (int y = outsideRow + 1; y < outsideRow + searchRows; ++y)
        if (! CrispGeometry::SameColour(CrispGeometry::PixelOf(frame, columnPx, y), outside))
        {
            rows.border = y;
            break;
        }
    if (rows.border < 0)
    {
        failures.push_back(std::format("{}: no border row under the outside colour {:08X}", where, outside));
        return std::nullopt;
    }
    const uint32_t border = borderColour.value_or(CrispGeometry::PixelOf(frame, columnPx, rows.border));
    for (int y = rows.border; y < rows.border + hairlinePx; ++y)
    {
        const uint32_t pixel = CrispGeometry::PixelOf(frame, columnPx, y);
        if (! CrispGeometry::SameColour(pixel, border))
        {
            failures.push_back(std::format("{}: border row {} is {:08X}, not the full border colour {:08X} (a partial row; the border starts at row {})",
                                           where,
                                           y,
                                           pixel,
                                           border,
                                           rows.border));
            return std::nullopt;
        }
    }
    const int fillRow   = rows.border + hairlinePx;
    const uint32_t fill = fillColour.value_or(CrispGeometry::PixelOf(frame, columnPx, fillRow));
    for (const int y : {fillRow, fillRow + 1})
    {
        const uint32_t pixel = CrispGeometry::PixelOf(frame, columnPx, y);
        if (! CrispGeometry::SameColour(pixel, fill))
        {
            failures.push_back(
                std::format("{}: row {} under the border is {:08X}, not the card's fill {:08X} (a partial border row below it)", where, y, pixel, fill));
            return std::nullopt;
        }
    }
    for (int y = fillRow; y < rows.border + searchRows && rows.ink < 0; ++y)
        for (int x = inkLeftPx; x <= inkRightPx; ++x)
            if (! CrispGeometry::SameColour(CrispGeometry::PixelOf(frame, x, y), fill))
            {
                rows.ink = y;
                break;
            }
    if (rows.ink < 0)
    {
        failures.push_back(std::format("{}: no ink of the text under the border row {}", where, rows.border));
        return std::nullopt;
    }
    return rows;
}

// Where the sliding card is (W5.13 round 3, nested cases): in the root; in a Panel that slides too (0.29 DIP a frame down, half
// the card's X step right), so each translation is snapped on its own and they compose; or in a ScrollPanel scrolled by three
// whole device pixels (3 / pixelsPerDip DIPs).
enum class SlidingCardPlace : uint8_t
{
    Root,
    InSlidingPanel,
    InScrolledPanel,
};

// The rows the text of a card in a ScrollPanel scrolled by three device pixels moves against its border on the frame its render
// transform switches the paint at device scale on (measured, W5.13 round 3b-1: one row down at 125%, none at 100 and 150%, one
// row up at 175%; UI_ControlsAndLayout.md, the W5.13 paragraph).
[[nodiscard]] constexpr int ScrolledSwitchOnJumpRows(UINT dpi) noexcept
{
    return dpi == 120u ? 1 : (dpi == 168u ? -1 : 0);
}

// The gate on one host (M1): 41 frames, 0.37 DIP a frame, down and then down and right, at every scale. `labelTopDip` is the
// label's top (round 3b-1, point 4: 60.4 DIP is 75.5 device pixels at 125%, a baseline on a half pixel).
template <typename Scene, typename MakeScene>
void RunSlidingCardKeepsTextOnItsBorder(MakeScene make, std::string_view host, SlidingCardPlace place = SlidingCardPlace::Root, float labelTopDip = 60.0f)
{
    constexpr float kStepDip      = 0.37f;
    constexpr float kOuterStepDip = 0.29f;
    constexpr int kFrames         = 41;
    const D2D1_RECT_F cardDip{40.0f, 40.0f, 240.0f, 120.0f};
    const std::string_view placeName =
        place == SlidingCardPlace::Root ? "" : (place == SlidingCardPlace::InSlidingPanel ? " in a sliding panel" : " in a scrolled panel");
    const int referenceFrame = place == SlidingCardPlace::InScrolledPanel ? 1 : 0;
    std::vector<std::string> failures;
    size_t fractionalFrames = 0u;
    for (const bool diagonal : {false, true})
        for (const UINT dpi : CrispGeometry::kDpis)
        {
            std::unique_ptr<Scene> scene = make();
            if constexpr (requires { scene->ShowWithoutActivation(); })
                scene->ShowWithoutActivation();
            scene->SetDpi(dpi);
            scene->Host().SetTheme(CrispGeometry::CrispTheme(false));
            auto root                = std::make_unique<DxUi::Panel>();
            DxUi::Panel* parent      = root.get();
            DxUi::Panel* outer       = nullptr;
            const float scrolledDip  = place == SlidingCardPlace::InScrolledPanel ? 3.0f * 96.0f / static_cast<float>(dpi) : 0.0f;
            DxUi::ScrollPanel* panel = nullptr;
            if (place == SlidingCardPlace::InSlidingPanel)
            {
                outer = root->AddChild<DxUi::Panel>();
                outer->SetBounds(D2D1::RectF(0.0f, 0.0f, 400.0f, 300.0f));
                parent = outer;
            }
            else if (place == SlidingCardPlace::InScrolledPanel)
            {
                panel = root->AddChild<DxUi::ScrollPanel>();
                panel->SetInternalScrollbarEnabled(false);
                panel->SetBounds(D2D1::RectF(0.0f, 0.0f, 400.0f, 300.0f));
                parent = panel;
            }
            auto* card = parent->AddChild<DxUi::CardPanel>();
            card->SetBounds(cardDip);
            if (panel)
            {
                panel->SetContentHeight(800.0f);
                panel->SetScrollOffset(scrolledDip);
            }
            card->AddChild<DxUi::Label>(L"Sliding text")->SetBounds(D2D1::RectF(52.0f, labelTopDip, 230.0f, labelTopDip + 24.0f));
            scene->slots[0] = root.get();
            scene->slots[1] = card;
            scene->SetRoot(std::move(root));
            const float scale     = static_cast<float>(dpi) / 96.0f;
            const int hairlinePx  = CrispGeometry::ExpectedHairlinePx(static_cast<float>(dpi));
            const int searchRows  = static_cast<int>(std::ceil(48.0f * scale));
            const std::string run = std::format("{}{} {} dpi", diagonal ? "diagonal" : "vertical", placeName, dpi);
            std::optional<uint32_t> borderColour;
            std::optional<uint32_t> fillColour;
            int gap     = -1;
            int restGap = -1;
            for (int frameIndex = 0; frameIndex < kFrames; ++frameIndex)
            {
                const float cardDy = kStepDip * static_cast<float>(frameIndex);
                const float cardDx = diagonal ? cardDy : 0.0f;
                card->SetRenderTransform(D2D1::Matrix3x2F::Translation(cardDx, cardDy));
                float dy = cardDy - scrolledDip;
                float dx = cardDx;
                if (outer)
                {
                    const float outerDy = kOuterStepDip * static_cast<float>(frameIndex);
                    const float outerDx = diagonal ? outerDy * 0.5f : 0.0f;
                    outer->SetRenderTransform(D2D1::Matrix3x2F::Translation(outerDx, outerDy));
                    dy += outerDy;
                    dx += outerDx;
                }
                scene->Advance(16u);
                const ParityFrame frame = scene->Capture(false);
                if (std::fabs(cardDy * scale - std::round(cardDy * scale)) > 1.0f / 64.0f)
                    ++fractionalFrames;
                // A column through the card's middle, clear of the text's horizontal extent of interest; the outside row is 4 DIP
                // above the card's top wherever the card is.
                const int columnPx      = static_cast<int>(std::floor((140.0f + dx) * scale));
                const int outsideRow    = static_cast<int>(std::floor((cardDip.top + dy - 4.0f) * scale));
                const int inkLeftPx     = static_cast<int>(std::ceil((cardDip.left + 8.0f + dx) * scale));
                const int inkRightPx    = static_cast<int>(std::floor((cardDip.right - 8.0f + dx) * scale));
                const std::string where = std::format("{} frame {} (offset {:.2f}, {:.2f} DIP)", run, frameIndex, dx, dy);
                const std::optional<CardRows> rows =
                    MeasureCardRows(frame, columnPx, outsideRow, inkLeftPx, inkRightPx, searchRows, hairlinePx, borderColour, fillColour, where, failures);
                if (! rows)
                    continue;
                if (frameIndex == 0)
                {
                    borderColour = CrispGeometry::PixelOf(frame, columnPx, rows->border);
                    fillColour   = CrispGeometry::PixelOf(frame, columnPx, rows->border + hairlinePx);
                }
                // The text's rows are judged against the first frame; in the scrolled panel against frame 1, the first under a
                // render transform: at rest in frame 0 the card's text is drawn under the scroll offset alone, which is the
                // ScrollPanel's own OPEN row (RunScrolledCardKeepsTextOnItsBorder); the move on frame 1 is asserted below.
                if (frameIndex == 0)
                    restGap = rows->ink - rows->border;
                if (frameIndex == referenceFrame)
                {
                    gap = rows->ink - rows->border;
                    // Round 3b-1, point 5: the frame where the path switches on in the scrolled panel moves the text by the
                    // documented row against its border (ScrolledSwitchOnJumpRows), asserted so that a change of it is seen.
                    if (place == SlidingCardPlace::InScrolledPanel && restGap >= 0)
                    {
                        const int jump = gap - restGap;
                        std::cout << "  " << host << " W5.13 " << run << ": the text moves " << jump << " row(s) against its border as the path switches on\n";
                        if (jump != ScrolledSwitchOnJumpRows(dpi))
                            failures.push_back(std::format("{}: the switch-on frame moved the text {} row(s) against its border, documented {}",
                                                           where,
                                                           jump,
                                                           ScrolledSwitchOnJumpRows(dpi)));
                    }
                    continue;
                }
                if (frameIndex > referenceFrame && gap >= 0 && rows->ink - rows->border != gap)
                    failures.push_back(std::format(
                        "{}: the text's first ink row is {} rows under the border row, {} in frame {}", where, rows->ink - rows->border, gap, referenceFrame));
            }
        }
    for (const std::string& failure : failures)
        std::cerr << "  " << host << " W5.13 M1 " << failure << '\n';
    if (! failures.empty())
        Fail(std::format("W5.13: a sliding card{}'s border is not a whole row of its colour, or its text moved against it, in {} frame(s) on the {} host",
                         placeName,
                         failures.size(),
                         host));
    std::cout << "PASS W5.13 " << host << " a card" << placeName << " sliding by 0.37 DIP a frame keeps a whole border row and its text's rows at every scale ("
              << fractionalFrames << " frames asked for a Y between pixels)\n";
}

// W5.13 round 3, point 1b (a probe of what is true today, older than W5.13): a ScrollPanel draws its content under a translation
// of its scroll offset (ScrollPanel::Paint). A bordered CardPanel holding a Label inside it, scrolled by k = 1 to 8 whole device
// pixels (k / pixelsPerDip DIPs) at 100, 125, 150 and 175%: the border's first row is k rows above its row at rest, a whole row
// of its colour, and the text's first ink row is k rows above its row at rest. The border is enforced; the text at 100% only, and
// counted and printed as OPEN at the other scales (kEnforceScrolledTextRowsAtFractionalScales): a scroll offset is a translation
// of the ScrollPanel's world transform in DIPs, which the render effects' paint at device scale does not reach (seen before
// round 3 and after it: 6 of 8 offsets at 125%, 3 of 8 at 150%, none at 175%).
template <typename Scene, typename MakeScene> void RunScrolledCardKeepsTextOnItsBorder(MakeScene make, std::string_view host)
{
    constexpr int kSteps = 8;
    const D2D1_RECT_F cardDip{40.0f, 60.0f, 240.0f, 140.0f};
    std::vector<std::string> failures;
    std::vector<std::string> openTextFrames;
    for (const UINT dpi : CrispGeometry::kDpis)
    {
        std::unique_ptr<Scene> scene = make();
        if constexpr (requires { scene->ShowWithoutActivation(); })
            scene->ShowWithoutActivation();
        scene->SetDpi(dpi);
        scene->Host().SetTheme(CrispGeometry::CrispTheme(false));
        auto root    = std::make_unique<DxUi::Panel>();
        auto* scroll = root->AddChild<DxUi::ScrollPanel>();
        scroll->SetInternalScrollbarEnabled(false);
        scroll->SetBounds(D2D1::RectF(20.0f, 20.0f, 300.0f, 220.0f));
        auto* card = scroll->AddChild<DxUi::CardPanel>();
        card->SetBounds(cardDip);
        card->AddChild<DxUi::Label>(L"Scrolled text")->SetBounds(D2D1::RectF(52.0f, 80.0f, 230.0f, 104.0f));
        scroll->SetContentHeight(600.0f);
        scene->slots[0] = root.get();
        scene->slots[1] = card;
        scene->SetRoot(std::move(root));
        const float scale    = static_cast<float>(dpi) / 96.0f;
        const int hairlinePx = CrispGeometry::ExpectedHairlinePx(static_cast<float>(dpi));
        const int searchRows = static_cast<int>(std::ceil(48.0f * scale));
        // A column through the card's middle; the outside row is 12 DIP above the card's top at rest (inside the viewport for
        // every offset below), and moves with the content.
        const int columnPx    = static_cast<int>(std::floor(140.0f * scale));
        const int inkLeftPx   = static_cast<int>(std::ceil((cardDip.left + 8.0f) * scale));
        const int inkRightPx  = static_cast<int>(std::floor((cardDip.right - 8.0f) * scale));
        const int restOutside = static_cast<int>(std::floor((cardDip.top - 12.0f) * scale));
        std::optional<uint32_t> borderColour;
        std::optional<uint32_t> fillColour;
        CardRows rest;
        for (int k = 0; k <= kSteps; ++k)
        {
            const float offsetDip = static_cast<float>(k) / scale;
            scroll->SetScrollOffset(offsetDip);
            scene->Advance(16u);
            const ParityFrame frame = scene->Capture(false);
            const std::string where = std::format("scrolled {} dpi k {} (offset {:.4f} DIP)", dpi, k, offsetDip);
            const std::optional<CardRows> rows =
                MeasureCardRows(frame, columnPx, restOutside - k, inkLeftPx, inkRightPx, searchRows, hairlinePx, borderColour, fillColour, where, failures);
            if (! rows)
                continue;
            if (k == 0)
            {
                borderColour = CrispGeometry::PixelOf(frame, columnPx, rows->border);
                fillColour   = CrispGeometry::PixelOf(frame, columnPx, rows->border + hairlinePx);
                rest         = *rows;
                continue;
            }
            if (rows->border != rest.border - k)
                failures.push_back(std::format("{}: the border's first row is {}, not {} (its row at rest minus k)", where, rows->border, rest.border - k));
            if (rest.ink >= 0 && rows->ink != rest.ink - k)
            {
                const std::string moved = std::format("{}: the text's first ink row is {}, not {} (its row at rest minus k)", where, rows->ink, rest.ink - k);
                if (dpi == 96u || kEnforceScrolledTextRowsAtFractionalScales)
                    failures.push_back(moved);
                else
                    openTextFrames.push_back(moved);
            }
        }
    }
    for (const std::string& open : openTextFrames)
        std::cout << "  OPEN " << host << " W5.13 scroll " << open << '\n';
    if (! openTextFrames.empty())
        std::cout << "OPEN W5.13 " << host << " scrolled text moved against its border in " << openTextFrames.size()
                  << " offset(s) at 125, 150 or 175% (Direct2D's baseline rounding; not enforced, see Embedded.Tests.CrispMotion.h)\n";
    for (const std::string& failure : failures)
        std::cerr << "  " << host << " W5.13 scroll " << failure << '\n';
    if (! failures.empty())
        Fail(std::format("W5.13: a scrolled card's border is not a whole row k rows up, or its text moved against it, in {} offset(s) on the {} host",
                         failures.size(),
                         host));
    std::cout << "PASS W5.13 " << host << " a card scrolled by whole device pixels keeps a whole border row at every scale, and its text's rows at 100%\n";
}
// W5.13 round 3b-1, point 1 (review M2): does the same scene draw the same pixels on the new path (a translated subtree painted
// at 96 DPI with the pixel scale in its world transform, RenderEffectsAccess::Push) and on the old one
// (Detail::SetTranslatedSubtreeAtDeviceScaleForTest(false))? A Panel holding text in every font role of the theme, icon-font
// glyphs (a Label in the Icon roles, a Button's leading icon), colour emoji, monospace text, text at opacity 0.5 (a layer), a
// focused TextField with a selection and its caret (steady), a Checkbox, a Toggle, a Slider, a ProgressBar, a TabControl and a
// Tree is translated, at 125, 150 and 175%: by a static 4 DIP down (set before the first frame, never moved), and by slides
// (spring.spatial, landed) of 1, 2 and 7 DIP down and of 2 DIP down and right. Each pair is compared pixel for pixel: the count
// of differing pixels, the largest channel difference, the box of the differing pixels and the elements they belong to.
// What is identical is asserted; what differs is printed as OPEN with its numbers and not enforced (kEnforceOpenIdentityCases;
// the measurement, not a target: W5.13 round 3b-1 does not chase it in the product).
struct IdentityCase final
{
    std::string_view name;
    float dx   = 0.0f;
    float dy   = 0.0f;
    bool slide = true; // reached by a slide from rest that has landed; false: static from the first frame
};
inline constexpr std::array<IdentityCase, 5u> kIdentityCases{IdentityCase{"static 4 DIP down", 0.0f, 4.0f, false},
                                                             IdentityCase{"slide 1 DIP down", 0.0f, 1.0f, true},
                                                             IdentityCase{"slide 2 DIP down", 0.0f, 2.0f, true},
                                                             IdentityCase{"slide 7 DIP down", 0.0f, 7.0f, true},
                                                             IdentityCase{"slide 2 DIP diagonal", 2.0f, 2.0f, true}};

struct IdentityElement final
{
    std::string name;
    D2D1_RECT_F dip{};
};

struct IdentityResult final
{
    size_t pixels = 0u;
    int largest   = 0;
    RECT box{INT_MAX, INT_MAX, INT_MIN, INT_MIN};
    std::vector<std::tuple<std::string, size_t, int>> elements; // per element, in scene order: differing pixels, largest difference
    // Inside the box: the fewest pixels that differ from the old path's frame moved by one row up or down (text drawn a row
    // apart rather than drawn differently shows far fewer here; the boxes then differ at their edges).
    size_t rowShifted = 0u;
};

[[nodiscard]] inline IdentityResult ComparePixelIdentity(
    const ParityFrame& now, const ParityFrame& before, const std::vector<IdentityElement>& elements, float scale, D2D1_POINT_2F drawnDip)
{
    IdentityResult result;
    if (now.widthPx != before.widthPx || now.heightPx != before.heightPx || now.bgra.size() != before.bgra.size())
    {
        result.pixels = SIZE_MAX;
        return result;
    }
    std::vector<size_t> counts(elements.size() + 1u, 0u);
    std::vector<int> largestOf(elements.size() + 1u, 0);
    for (UINT y = 0u; y < now.heightPx; ++y)
        for (UINT x = 0u; x < now.widthPx; ++x)
        {
            const size_t at = (static_cast<size_t>(y) * now.widthPx + x) * 4u;
            int largest     = 0;
            for (size_t channel = 0u; channel < 4u; ++channel)
                largest = (std::max)(largest, std::abs(static_cast<int>(now.bgra[at + channel]) - static_cast<int>(before.bgra[at + channel])));
            if (largest == 0)
                continue;
            ++result.pixels;
            result.largest    = (std::max)(result.largest, largest);
            result.box.left   = (std::min)(result.box.left, static_cast<LONG>(x));
            result.box.top    = (std::min)(result.box.top, static_cast<LONG>(y));
            result.box.right  = (std::max)(result.box.right, static_cast<LONG>(x) + 1);
            result.box.bottom = (std::max)(result.box.bottom, static_cast<LONG>(y) + 1);
            size_t owner      = elements.size();
            for (size_t index = 0u; index < elements.size(); ++index)
            {
                const D2D1_RECT_F& r = elements[index].dip;
                // The element where it is drawn, grown by 2 DIP (focus rings, ink that escapes its box).
                const float left = (r.left + drawnDip.x - 2.0f) * scale, right = (r.right + drawnDip.x + 2.0f) * scale;
                const float top = (r.top + drawnDip.y - 2.0f) * scale, bottom = (r.bottom + drawnDip.y + 2.0f) * scale;
                if (static_cast<float>(x) + 0.5f >= left && static_cast<float>(x) + 0.5f < right && static_cast<float>(y) + 0.5f >= top &&
                    static_cast<float>(y) + 0.5f < bottom)
                {
                    owner = index;
                    break;
                }
            }
            ++counts[owner];
            largestOf[owner] = (std::max)(largestOf[owner], largest);
        }
    for (size_t index = 0u; index < counts.size(); ++index)
        if (counts[index] != 0u)
            result.elements.emplace_back(
                index < elements.size() ? elements[index].name : std::string("outside every element"), counts[index], largestOf[index]);
    if (result.pixels == 0u)
        return result;
    result.rowShifted = SIZE_MAX;
    for (const int shift : {-1, 1})
    {
        size_t differing = 0u;
        for (LONG y = (std::max)(result.box.top, 1L); y < (std::min)(result.box.bottom, static_cast<LONG>(now.heightPx) - 1); ++y)
            for (LONG x = result.box.left; x < result.box.right; ++x)
            {
                const size_t at      = (static_cast<size_t>(y) * now.widthPx + static_cast<size_t>(x)) * 4u;
                const size_t shifted = (static_cast<size_t>(y + shift) * now.widthPx + static_cast<size_t>(x)) * 4u;
                if (std::memcmp(&now.bgra[at], &before.bgra[shifted], 4u) != 0)
                    ++differing;
            }
        result.rowShifted = (std::min)(result.rowShifted, differing);
    }
    return result;
}

[[nodiscard]] inline std::string DescribeIdentity(const IdentityResult& result)
{
    if (result.pixels == 0u)
        return "0 pixels differ";
    std::string text = std::format("{} pixels differ, largest channel difference {}, box ({}, {})-({}, {}) px:",
                                   result.pixels,
                                   result.largest,
                                   result.box.left,
                                   result.box.top,
                                   result.box.right,
                                   result.box.bottom);
    for (const auto& [name, count, largest] : result.elements)
        text += std::format(" {} {} (largest {});", name, count, largest);
    return text + std::format(" {} differ in the box against the old path's frame moved by one row", result.rowShifted);
}

class IdentityTreeModel final : public DxUi::ITreeModel
{
public:
    [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
    {
        return 6u;
    }
    void GetVisibleItem(size_t visibleIndex, DxUi::TreeItemData& item) const override
    {
        static constexpr std::array<uint32_t, 6u> kDepth{0u, 1u, 1u, 2u, 0u, 1u};
        item.id          = visibleIndex + 1u;
        item.text        = std::format(L"Tree row {} gyp", visibleIndex);
        item.depth       = kDepth[visibleIndex];
        item.hasChildren = visibleIndex == 0u || visibleIndex == 2u || visibleIndex == 4u;
        item.expanded    = visibleIndex != 4u;
        item.iconText    = visibleIndex % 2u == 0u ? L"" : L"";
    }
};

// The scene (the model outlives it), in `moved` (the translated Panel, at the view's origin); returns its elements with their bounds.
[[nodiscard]] inline std::vector<IdentityElement> BuildIdentityScene(DxUi::Panel& moved, DxUi::ITreeModel& model, DxUi::TextField*& field)
{
    std::vector<IdentityElement> elements;
    const auto place = [&](DxUi::Control* control, std::string name, D2D1_RECT_F rect)
    {
        control->SetBounds(rect);
        elements.push_back({std::move(name), rect});
    };
    struct Role final
    {
        DxUi::FontRole role;
        const wchar_t* text;
        const char* name;
        float height;
    };
    static constexpr std::array<Role, 12u> kRoles{Role{DxUi::FontRole::Body, L"Body text gyp 0123", "Body", 20.0f},
                                                  Role{DxUi::FontRole::BodyStrong, L"Body strong gyp", "BodyStrong", 22.0f},
                                                  Role{DxUi::FontRole::BodyLarge, L"Body large gyp", "BodyLarge", 26.0f},
                                                  Role{DxUi::FontRole::ListItem, L"List item gyp", "ListItem", 18.0f},
                                                  Role{DxUi::FontRole::Small, L"Small caption gyp", "Small", 18.0f},
                                                  Role{DxUi::FontRole::Subtitle, L"Subtitle gyp", "Subtitle", 30.0f},
                                                  Role{DxUi::FontRole::Title, L"Title gyp", "Title", 38.0f},
                                                  Role{DxUi::FontRole::TitleLarge, L"Tgy", "TitleLarge", 54.0f},
                                                  Role{DxUi::FontRole::Monospace, L"mono 0O1lI {}", "Monospace", 20.0f},
                                                  Role{DxUi::FontRole::Icon, L"  ", "Icon glyphs", 20.0f},
                                                  Role{DxUi::FontRole::IconLarge, L"", "IconLarge glyph", 36.0f},
                                                  Role{DxUi::FontRole::Body, L"Emoji \U0001F600\U0001F44D\U0001F308", "Colour emoji", 24.0f}};
    float y = 6.0f;
    for (const Role& role : kRoles)
    {
        auto* label = moved.AddChild<DxUi::Label>(role.text);
        label->SetFontRole(role.role);
        place(label, role.name, D2D1::RectF(12.0f, y, 340.0f, y + role.height));
        y += role.height + 2.0f;
    }
    auto* faded = moved.AddChild<DxUi::Label>(L"Faded text at 0.5 gyp");
    faded->SetOpacity(0.5f);
    place(faded, "Label at opacity 0.5", D2D1::RectF(12.0f, y, 340.0f, y + 20.0f));
    y += 24.0f;
    auto* button = moved.AddChild<DxUi::Button>(L"Icon button");
    button->SetLeadingIcon(L"");
    place(button, "Button with icon", D2D1::RectF(12.0f, y, 160.0f, y + 32.0f));
    field = moved.AddChild<DxUi::TextField>(L"Field text gyp");
    place(field, "TextField", D2D1::RectF(170.0f, y, 340.0f, y + 32.0f));
    auto* checkbox = moved.AddChild<DxUi::Checkbox>(L"Checked box");
    checkbox->SetChecked(true);
    place(checkbox, "Checkbox", D2D1::RectF(360.0f, 6.0f, 640.0f, 30.0f));
    auto* toggle = moved.AddChild<DxUi::Toggle>(L"Toggle on");
    toggle->SetChecked(true);
    place(toggle, "Toggle", D2D1::RectF(360.0f, 34.0f, 640.0f, 66.0f));
    auto* slider = moved.AddChild<DxUi::Slider>();
    slider->SetMinimum(0.0);
    slider->SetMaximum(100.0);
    slider->SetValue(40.0);
    place(slider, "Slider", D2D1::RectF(360.0f, 70.0f, 640.0f, 102.0f));
    auto* progress = moved.AddChild<DxUi::ProgressBar>();
    progress->SetMinimum(0.0);
    progress->SetMaximum(100.0);
    progress->SetValue(60.0);
    place(progress, "ProgressBar", D2D1::RectF(360.0f, 106.0f, 640.0f, 122.0f));
    auto* tabs = moved.AddChild<DxUi::TabControl>();
    static_cast<void>(tabs->AddTab<DxUi::Label>(L"First tab", L"Tab body gyp"));
    static_cast<void>(tabs->AddTab<DxUi::Panel>(L"Second"));
    place(tabs, "TabControl", D2D1::RectF(360.0f, 128.0f, 640.0f, 228.0f));
    auto* tree = moved.AddChild<DxUi::Tree>();
    tree->SetModel(&model);
    place(tree, "Tree", D2D1::RectF(360.0f, 234.0f, 640.0f, 420.0f));
    return elements;
}

// What differs (measured, W5.13 round 3b-1), printed as OPEN with its numbers and not enforced; true enforces it too:
// - colour emoji under a translation drawn at whole DIPs (every other element is identical there, and enforced);
// - a translation drawn between DIPs (1 DIP at 125% is drawn at 0.8 DIP, one device pixel): there the old path drew the
//   text off its row, which is what the new path corrects, so every text-bearing element differs.
inline constexpr bool kEnforceOpenIdentityCases = false;

// The text rendering the host's device context draws with, as it is after a frame (antialias mode and parameters).
[[nodiscard]] inline std::string DescribeTextRendering(DxUi::ControlHost& host)
{
    ID2D1DeviceContext* const dc = host.GetDeviceContext();
    if (! dc)
        return "no device context";
    const D2D1_TEXT_ANTIALIAS_MODE mode = dc->GetTextAntialiasMode();
    const char* const modeName          = mode == D2D1_TEXT_ANTIALIAS_MODE_DEFAULT     ? "DEFAULT"
                                          : mode == D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE ? "CLEARTYPE"
                                          : mode == D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE ? "GRAYSCALE"
                                                                                       : "ALIASED";
    wil::com_ptr_nothrow<IDWriteRenderingParams> params;
    dc->GetTextRenderingParams(params.put());
    if (! params)
        return std::format("antialias {}, no rendering parameters (Direct2D's defaults)", modeName);
    return std::format("antialias {}, rendering parameters: mode {}, gamma {:.2f}, enhanced contrast {:.2f}, ClearType level {:.2f}, pixel geometry {}",
                       modeName,
                       static_cast<int>(params->GetRenderingMode()),
                       params->GetGamma(),
                       params->GetEnhancedContrast(),
                       params->GetClearTypeLevel(),
                       static_cast<int>(params->GetPixelGeometry()));
}

template <typename Scene, typename MakeScene> void RunTranslatedPixelIdentity(MakeScene make, std::string_view host)
{
    std::vector<std::string> failures;
    std::vector<std::string> open;
    std::string textRendering;
    size_t identical = 0u;
    for (const UINT dpi : {120u, 144u, 168u})
        for (size_t caseIndex = 0u; caseIndex < kIdentityCases.size(); ++caseIndex)
        {
            const IdentityCase& identityCase = kIdentityCases[caseIndex];
            std::vector<IdentityElement> elements;
            D2D1_POINT_2F drawn{};
            const auto capture = [&](bool deviceScale)
            {
                DxUi::Detail::SetTranslatedSubtreeAtDeviceScaleForTest(deviceScale);
                const auto restore = wil::scope_exit([] { DxUi::Detail::SetTranslatedSubtreeAtDeviceScaleForTest(true); });
                IdentityTreeModel model; // outlives the scene's Tree
                std::unique_ptr<Scene> scene = make();
                if constexpr (requires { scene->ShowWithoutActivation(); })
                    scene->ShowWithoutActivation();
                scene->SetDpi(dpi);
                DxUi::ThemePalette theme = CrispGeometry::CrispTheme(false);
                theme.reducedMotion      = false;
                scene->Host().SetTheme(theme);
                scene->Host().DebugSetCaretBlinkSettingsForTest(DxUi::ControlHost::CaretBlinkSettingsForTest{INFINITE, 0u}); // a steady caret
                auto root   = std::make_unique<DxUi::Panel>();
                auto* moved = root->AddChild<DxUi::Panel>();
                moved->SetBounds(D2D1::RectF(0.0f, 0.0f, 660.0f, 480.0f));
                DxUi::TextField* field         = nullptr;
                elements                       = BuildIdentityScene(*moved, model, field);
                const D2D1_MATRIX_3X2_F target = D2D1::Matrix3x2F::Translation(identityCase.dx, identityCase.dy);
                if (! identityCase.slide)
                    moved->SetRenderTransform(target);
                scene->slots[0] = root.get();
                scene->slots[1] = moved;
                scene->SetRoot(std::move(root));
                scene->Host().SetFocusControl(field, false);
                field->SetSelectionRange(0u, 5u);
                scene->Advance(16u);
                static_cast<void>(scene->Capture(false));
                if (identityCase.slide)
                    moved->SetRenderTransform(target, DxUi::PropertyMotion::SpringSpatial);
                for (int frame = 0; frame < 150; ++frame)
                    scene->Advance(16u);
                ParityFrame frame                              = scene->Capture(false);
                const DxUi::RenderEffectsAccess::Sample sample = DxUi::RenderEffectsAccess::Current(*moved);
                if (! sample.transformed || sample.matrix._31 != identityCase.dx)
                    Fail(std::format("W5.13 pixel identity {} {} dpi {}: the panel is not at rest at its translation", host, dpi, identityCase.name));
                drawn = D2D1::Point2F(sample.matrix._31, sample.matrix._32);
                if (deviceScale && textRendering.empty())
                    textRendering = DescribeTextRendering(scene->Host());
                return frame;
            };
            const ParityFrame now       = capture(true);
            const ParityFrame before    = capture(false);
            const float scale           = static_cast<float>(dpi) / 96.0f;
            const IdentityResult result = ComparePixelIdentity(now, before, elements, scale, drawn);
            const std::string where     = std::format("{} dpi, {} (drawn at {:.4f}, {:.4f} DIP)", dpi, identityCase.name, drawn.x, drawn.y);
            std::cout << "  " << host << " W5.13 pixel identity " << where << ": " << DescribeIdentity(result) << '\n';
            // A translation drawn at whole DIPs: every element is identical, colour emoji OPEN. Drawn between DIPs (the snap
            // put it on whole device pixels that are not whole DIPs): the old path draws its text elsewhere, OPEN as a whole.
            const bool wholeDip = drawn.x == std::round(drawn.x) && drawn.y == std::round(drawn.y);
            size_t enforced     = 0u;
            for (const auto& [name, count, largest] : result.elements)
                if (! wholeDip || name != "Colour emoji")
                    enforced += count;
            if (result.pixels == 0u)
                ++identical;
            else if (kEnforceOpenIdentityCases || (wholeDip && enforced != 0u))
                failures.push_back(std::format("{}: {}", where, DescribeIdentity(result)));
            else
                open.push_back(std::format("{}{}: {}", where, wholeDip ? " (colour emoji)" : " (between DIPs)", DescribeIdentity(result)));
        }
    std::cout << "  " << host << " W5.13 pixel identity text rendering: " << textRendering << '\n';
    for (const std::string& line : open)
        std::cout << "  OPEN " << host << " W5.13 pixel identity " << line << '\n';
    if (! open.empty())
        std::cout << "OPEN W5.13 " << host << " " << open.size() << " translated scene(s) draw different pixels on the paint at device scale and without it\n";
    for (const std::string& failure : failures)
        std::cerr << "  " << host << " W5.13 pixel identity " << failure << '\n';
    if (! failures.empty())
        Fail(std::format(
            "W5.13: {} translated scene(s) on the {} host draw different pixels on the paint at device scale and without it", failures.size(), host));
    std::cout << "PASS W5.13 " << host << " pixel identity: " << identical << " of " << 3u * kIdentityCases.size()
              << " translated scenes identical on both paths, the others OPEN (" << textRendering << ")\n";
}
// W5.13 round 3b-1, point 5 (review M3): inside a sliding subtree, an open ComboBox list with the blurred (Acrylic) material and
// a PageHost frozen in a transition, both painted through a HostScaleScope. While the subtree slides by 0.37 DIP a frame at 125,
// 150 and 175%, the first ink row of the list's first item under the list's top edge stays as in the first frame (enforced);
// so is that of the page's caption under the page card's top edge (round 3b-2: the page the transition paints live is painted
// at device scale), printed as OPEN on the old path where it moves; under a static translation of 4 DIP (whole device pixels at
// those scales) the pixels equal the old path's.
struct EdgeAndInk final
{
    int edge = -1; // the first row along the column that differs from the row above the element
    int ink  = -1; // the first row below the edge where the ink range differs from the column's own pixel on that row
};

[[nodiscard]] inline EdgeAndInk MeasureEdgeAndInk(const ParityFrame& frame, int columnPx, int aboveRow, int inkLeftPx, int inkRightPx, int searchRows)
{
    const auto apart = [](uint32_t a, uint32_t b, int threshold) noexcept
    {
        for (uint32_t shift = 0u; shift < 24u; shift += 8u)
            if (std::abs(static_cast<int>((a >> shift) & 0xFFu) - static_cast<int>((b >> shift) & 0xFFu)) > threshold)
                return true;
        return false;
    };
    EdgeAndInk result;
    const uint32_t above = CrispGeometry::PixelOf(frame, columnPx, aboveRow);
    for (int y = aboveRow + 1; y < aboveRow + searchRows && result.edge < 0; ++y)
        if (apart(CrispGeometry::PixelOf(frame, columnPx, y), above, 24))
            result.edge = y;
    for (int y = result.edge + 2; result.edge >= 0 && y < result.edge + searchRows && result.ink < 0; ++y)
        for (int x = inkLeftPx; x <= inkRightPx; ++x)
            if (apart(CrispGeometry::PixelOf(frame, x, y), CrispGeometry::PixelOf(frame, columnPx, y), 64))
            {
                result.ink = y;
                break;
            }
    return result;
}

template <typename Scene, typename MakeScene> void RunOverlaySurfacesInSlidingSubtree(MakeScene make, std::string_view host)
{
    const D2D1_RECT_F kComboDip{440.0f, 20.0f, 620.0f, 52.0f};
    const D2D1_RECT_F kPagesDip{20.0f, 40.0f, 420.0f, 300.0f};
    std::vector<std::string> failures;
    std::vector<std::string> open;
    size_t frames     = 0u;
    bool pixelsDiffer = false;
    for (const UINT dpi : {120u, 144u, 168u})
    {
        const float scale = static_cast<float>(dpi) / 96.0f;
        const auto build  = [&](Scene& scene, DxUi::Panel*& moved, DxUi::ComboBox*& combo)
        {
            scene.SetDpi(dpi);
            DxUi::ThemePalette theme = CrispGeometry::CrispTheme(false);
            theme.reducedMotion      = false;
            theme.overlayMaterial    = DxUi::OverlayMaterial::Acrylic;
            scene.Host().SetTheme(theme);
            auto root = std::make_unique<DxUi::Panel>();
            moved     = root->AddChild<DxUi::Panel>();
            moved->SetBounds(D2D1::RectF(0.0f, 0.0f, 660.0f, 480.0f));
            combo = moved->AddChild<DxUi::ComboBox>();
            combo->SetBounds(kComboDip);
            combo->SetItems({{L"a", L"Alpha gyp"}, {L"b", L"Beta"}, {L"c", L"Gamma"}});
            auto* pages = moved->AddChild<DxUi::PageHost>();
            pages->SetBounds(kPagesDip);
            auto page = std::make_unique<DxUi::Panel>();
            page->AddChild<DxUi::CardPanel>()->SetBounds(D2D1::RectF(26.0f, 46.0f, 414.0f, 294.0f));
            page->AddChild<DxUi::Label>(L"Page caption gyp")->SetBounds(D2D1::RectF(36.0f, 60.0f, 300.0f, 84.0f));
            pages->SetPage(std::move(page));
            scene.slots[0] = root.get();
            scene.slots[1] = moved;
            scene.SetRoot(std::move(root));
            scene.Advance(16u);
            static_cast<void>(scene.Capture(false));
            auto next = std::make_unique<DxUi::Panel>();
            next->AddChild<DxUi::CardPanel>()->SetBounds(D2D1::RectF(26.0f, 46.0f, 414.0f, 294.0f));
            next->AddChild<DxUi::Label>(L"Page caption gyp")->SetBounds(D2D1::RectF(36.0f, 60.0f, 300.0f, 84.0f));
            pages->SetPage(std::move(next), L"");
            if (! pages->HasActiveTransition())
                Fail("W5.13 overlay surfaces: the page change starts no transition");
            pages->DebugFreezeTransitionProgress(0.5f);
            scene.Advance(16u);
            static_cast<void>(scene.Capture(false));
            const D2D1_POINT_2F at = D2D1::Point2F((kComboDip.left + kComboDip.right) * 0.5f, (kComboDip.top + kComboDip.bottom) * 0.5f);
            scene.Pointer(ParityPointer::Down, at);
            scene.Pointer(ParityPointer::Up, at);
            for (int settle = 0; settle < 40; ++settle)
                scene.Advance(16u);
            if (! combo->IsPopupOpen())
                Fail("W5.13 overlay surfaces: the ComboBox's list did not open");
        };
        // The rows, frame by frame, on the new path and (for comparison) on the old one. The list's rows are enforced on the new
        // path; the page's rows (a PageHost transition's snapshots) are measured and printed as OPEN on both (kEnforceOpenIdentityCases).
        for (const bool deviceScale : {true, false})
        {
            DxUi::Detail::SetTranslatedSubtreeAtDeviceScaleForTest(deviceScale);
            const auto restore           = wil::scope_exit([] { DxUi::Detail::SetTranslatedSubtreeAtDeviceScaleForTest(true); });
            std::unique_ptr<Scene> scene = make();
            if constexpr (requires { scene->ShowWithoutActivation(); })
                scene->ShowWithoutActivation();
            DxUi::Panel* moved    = nullptr;
            DxUi::ComboBox* combo = nullptr;
            build(*scene, moved, combo);
            const D2D1_RECT_F list = combo->DebugGetPopupBounds();
            int listGap = -1, pageGap = -1;
            size_t listMoved = 0u, pageMoved = 0u;
            std::string firstPageMoved;
            for (int frameIndex = 0; frameIndex < 41; ++frameIndex)
            {
                moved->SetRenderTransform(D2D1::Matrix3x2F::Translation(0.0f, 0.37f * static_cast<float>(frameIndex)));
                scene->Advance(16u);
                const ParityFrame frame = scene->Capture(false);
                const float dy          = DxUi::RenderEffectsAccess::Current(*moved).matrix._32;
                const auto px           = [scale](float dip) noexcept { return static_cast<int>(std::floor(dip * scale)); };
                const EdgeAndInk listRows =
                    MeasureEdgeAndInk(frame, px(list.left + 4.0f), px(list.top + dy - 3.0f), px(list.left + 10.0f), px(list.left + 120.0f), px(40.0f));
                const EdgeAndInk pageRows = MeasureEdgeAndInk(frame, px(380.0f), px(46.0f + dy - 3.0f), px(36.0f), px(300.0f), px(48.0f));
                const std::string where   = std::format("{} dpi, {} path, frame {} (offset {:.4f} DIP)", dpi, deviceScale ? "new" : "old", frameIndex, dy);
                frames += deviceScale ? 1u : 0u;
                const auto check = [&](std::string_view name, const EdgeAndInk& rows, int& gap, size_t& movedFrames, std::string* first)
                {
                    if (rows.edge < 0 || rows.ink < 0)
                        failures.push_back(std::format("{}: the {}'s edge or ink was not found ({}, {})", where, name, rows.edge, rows.ink));
                    else if (gap < 0)
                        gap = rows.ink - rows.edge;
                    else if (rows.ink - rows.edge != gap)
                    {
                        ++movedFrames;
                        const std::string line =
                            std::format("{}: the {}'s first ink row is {} rows under its edge, {} in frame 0", where, name, rows.ink - rows.edge, gap);
                        if (first && first->empty())
                            *first = line;
                        if (! first && deviceScale)
                            failures.push_back(line);
                    }
                };
                check("list", listRows, listGap, listMoved, nullptr);
                check("page", pageRows, pageGap, pageMoved, &firstPageMoved);
            }
            std::cout << "  " << host << " W5.13 overlay surfaces " << dpi << " dpi, " << (deviceScale ? "new" : "old")
                      << " path: the list's text moved against its edge in " << listMoved << " of 40 frames, the page's in " << pageMoved << '\n';
            // Enforced on the new path since W5.13 round 3b-2 (a page the transition paints live is painted at device scale,
            // Detail::PaintInSubtreeScale; before, 12 of 40 frames at 150% and 35 at 175%); the old path's is printed as OPEN.
            if (pageMoved != 0u)
                (deviceScale ? failures : open)
                    .push_back(std::format("{} of 40 frames, the PageHost transition's text moved against its card; first: {}", pageMoved, firstPageMoved));
        } // The pixels under a whole translation, on both paths.
        const auto capture = [&](bool deviceScale)
        {
            DxUi::Detail::SetTranslatedSubtreeAtDeviceScaleForTest(deviceScale);
            const auto restore           = wil::scope_exit([] { DxUi::Detail::SetTranslatedSubtreeAtDeviceScaleForTest(true); });
            std::unique_ptr<Scene> scene = make();
            if constexpr (requires { scene->ShowWithoutActivation(); })
                scene->ShowWithoutActivation();
            DxUi::Panel* moved    = nullptr;
            DxUi::ComboBox* combo = nullptr;
            build(*scene, moved, combo);
            moved->SetRenderTransform(D2D1::Matrix3x2F::Translation(0.0f, 4.0f));
            scene->Advance(16u);
            return scene->Capture(false);
        };
        const ParityFrame now    = capture(true);
        const ParityFrame before = capture(false);
        const std::vector<IdentityElement> elements{
            {"ComboBox and its list", D2D1::RectF(kComboDip.left - 8.0f, kComboDip.top, kComboDip.right + 8.0f, 200.0f)}, {"PageHost", kPagesDip}};
        const IdentityResult result = ComparePixelIdentity(now, before, elements, scale, D2D1::Point2F(0.0f, 4.0f));
        std::cout << "  " << host << " W5.13 overlay surfaces " << dpi << " dpi, static 4 DIP down: " << DescribeIdentity(result) << '\n';
        if (result.pixels != 0u)
        {
            pixelsDiffer           = true;
            const std::string line = std::format("{} dpi, static 4 DIP down: {}", dpi, DescribeIdentity(result));
            (kEnforceOpenIdentityCases ? failures : open).push_back(line);
        }
    }
    for (const std::string& line : open)
        std::cout << "  OPEN " << host << " W5.13 overlay surfaces " << line << '\n';
    for (const std::string& failure : failures)
        std::cerr << "  " << host << " W5.13 overlay surfaces " << failure << '\n';
    if (! failures.empty())
        Fail(
            std::format("W5.13: an open blurred list or a PageHost transition in a sliding subtree failed in {} way(s) on the {} host", failures.size(), host));
    std::cout << "PASS W5.13 " << host << " an open blurred list and a PageHost transition in a sliding subtree keep their text rows in " << frames
              << " frames, "
              << (pixelsDiffer ? "pixels against the old path under a whole translation OPEN" : "and equal the old path's pixels under a whole translation")
              << (open.empty() ? "\n" : " (OPEN lines above)\n");
}

// W5.13 round 4a, point 1 (re-review finding 1): a PageHost transition that STARTS inside a translated subtree. The Panel
// holding the PageHost is translated by 4 DIP down (whole device pixels at 125, 150 and 175%) before the page changes, so
// the transition's snapshots are made while the subtree is painted at device scale; in the sliding case the Panel moves by
// 4 DIP more each frame while the transition starts and runs. A plain transition, one with a connected element (its source
// picture) and a retarget (a second change while the first runs: the composite). The first painted frame of the transition,
// two later ones, the landing frame and the frame after it each equal the same frame painted the old way (the device-scale
// paint switched off). 96 and 192 DPI are controls, where the paint at device scale is not entered.
template <typename Scene, typename MakeScene> void RunTransitionStartedInTranslatedSubtree(MakeScene make, std::string_view host)
{
    enum class Kind
    {
        Plain,
        Connected,
        Retarget
    };
    constexpr std::array<std::string_view, 3u> kKindNames{"plain", "connected", "retarget"};
    const D2D1_RECT_F kPagesDip = PageTransitionScript::kPageHostBounds;
    std::vector<std::string> failures;
    size_t compared = 0u;
    for (const UINT dpi : {96u, 120u, 144u, 168u, 192u})
    {
        const float scale  = static_cast<float>(dpi) / 96.0f;
        const bool control = dpi == 96u || dpi == 192u;
        for (const bool sliding : {false, true})
            for (const Kind kind : {Kind::Plain, Kind::Connected, Kind::Retarget})
                for (const bool late : {false, true})
                {
                    // Round 4b, point 2: late, the clock moves on 48 ms after the page change before the transition's first frame is
                    // painted, so the incoming page already shows in it (its opacity is past 0), plain and connected.
                    if ((control && kind != Kind::Plain) || (late && (control || kind == Kind::Retarget)))
                        continue;
                    struct Shot final
                    {
                        std::string name;
                        ParityFrame frame;
                        float dy = 0.0f;
                    };
                    const auto run = [&](bool deviceScale)
                    {
                        DxUi::Detail::SetTranslatedSubtreeAtDeviceScaleForTest(deviceScale);
                        const auto restore           = wil::scope_exit([] { DxUi::Detail::SetTranslatedSubtreeAtDeviceScaleForTest(true); });
                        std::unique_ptr<Scene> scene = make();
                        if constexpr (requires { scene->ShowWithoutActivation(); })
                            scene->ShowWithoutActivation();
                        scene->SetDpi(dpi);
                        DxUi::ThemePalette theme = CrispGeometry::CrispTheme(false);
                        theme.reducedMotion      = false;
                        scene->Host().SetTheme(theme);
                        auto root   = std::make_unique<DxUi::Panel>();
                        auto* moved = root->AddChild<DxUi::Panel>();
                        moved->SetBounds(D2D1::RectF(0.0f, 0.0f, 660.0f, 480.0f));
                        auto* pages = moved->AddChild<DxUi::PageHost>();
                        pages->SetBounds(kPagesDip);
                        pages->SetPage(PageTransitionScript::MakeParityPage(0u));
                        float dy = 4.0f;
                        moved->SetRenderTransform(D2D1::Matrix3x2F::Translation(0.0f, dy));
                        scene->slots[0] = root.get();
                        scene->slots[1] = moved;
                        scene->SetRoot(std::move(root));
                        scene->Advance(16u);
                        static_cast<void>(scene->Capture(false));
                        scene->Advance(16u);
                        static_cast<void>(scene->Capture(false));
                        // A frame: the Panel moves first in the sliding case (at most 7 moves: the transition's first frames).
                        int moves       = 0;
                        const auto step = [&]
                        {
                            if (sliding && moves < 7)
                            {
                                ++moves;
                                dy += 4.0f;
                                moved->SetRenderTransform(D2D1::Matrix3x2F::Translation(0.0f, dy));
                            }
                            scene->Advance(16u);
                            return scene->Capture(false);
                        };
                        std::vector<Shot> shots;
                        if (kind == Kind::Retarget)
                        {
                            pages->SetPage(PageTransitionScript::MakeParityPage(1u), L"");
                            for (int frame = 0; frame < 4; ++frame)
                                static_cast<void>(step());
                        }
                        pages->SetPage(PageTransitionScript::MakeParityPage(2u), kind == Kind::Connected ? L"hero" : L"");
                        if (! pages->HasActiveTransition())
                            Fail("W5.13 transition started in a translated subtree: the page change starts no transition");
                        if (late)
                            scene->Advance(48u);
                        for (int frame = 0; frame < 6; ++frame)
                        {
                            ParityFrame captured = step();
                            if (frame == 0 || frame == 2 || frame == 5)
                                shots.push_back({std::format("transition frame {}", frame), std::move(captured), dy});
                        }
                        for (int frame = 0; frame < 400; ++frame)
                        {
                            ParityFrame captured = step();
                            if (! pages->HasActiveTransition())
                            {
                                shots.push_back({"landing frame", std::move(captured), dy});
                                break;
                            }
                        }
                        if (pages->HasActiveTransition())
                            Fail("W5.13 transition started in a translated subtree: the transition never landed");
                        shots.push_back({"frame after landing", step(), dy});
                        return shots;
                    };
                    const std::vector<Shot> now    = run(true);
                    const std::vector<Shot> before = run(false);
                    const std::string where        = std::format("{} dpi, {} translation, {} transition{}",
                                                                 dpi,
                                                                 sliding ? "sliding" : "static 4 DIP",
                                                                 kKindNames[static_cast<size_t>(kind)],
                                                                 late ? ", its first frame painted 48 ms late" : "");
                    if (now.size() != before.size())
                    {
                        failures.push_back(std::format("{}: {} frames against {} on the old path", where, now.size(), before.size()));
                        continue;
                    }
                    for (size_t index = 0u; index < now.size(); ++index)
                    {
                        ++compared;
                        const IdentityResult result =
                            ComparePixelIdentity(now[index].frame, before[index].frame, {{"PageHost", kPagesDip}}, scale, D2D1::Point2F(0.0f, now[index].dy));
                        if (result.pixels != 0u)
                            failures.push_back(std::format("{}, {}: {}", where, now[index].name, DescribeIdentity(result)));
                    }
                }
    }
    for (const std::string& failure : failures)
        std::cerr << "  " << host << " W5.13 transition started translated " << failure << '\n';
    if (! failures.empty())
        Fail(std::format(
            "W5.13: a PageHost transition started inside a translated subtree differs from the old path in {} frame(s) on the {} host", failures.size(), host));
    std::cout << "PASS W5.13 " << host << " a PageHost transition started inside a translated subtree equals the old path in " << compared
              << " frames (first, later, landing and at rest)\n";
}

// W5.13's gate (plan): a slow PageHost slide keeps the text-to-box offset constant in every frame, at 100, 125, 150 and 175%, on
// either host. FX11's PageHost (its bounds and dark theme, on a CardPanel background as in FX11's view), slowed down: the stopped
// clock advances 1 ms a frame, so every frame of the slide is drawn and read. The outgoing page is empty and the incoming one
// holds a bordered box (a CardPanel) with a line of text, so what differs from the landed empty page is the incoming page. In
// every frame that shows the whole box, the box's top border row and the first row of the text's ink are found, and the rows
// between them are as many as at rest. The PageHost slide is horizontal, drawn on the page transition's own path (a translation
// in X only), so rows cannot move in it: this proves the slide keeps its rows and its fade does not change which rows hold ink.
// The ink's first row is the first that differs at all from the box's fill: the slide fades the page in while it shifts it,
// and both change how dark a faint row is, never which rows hold ink.
// Round 4b, point 2: with holderDy, the CardPanel and the PageHost are in a Panel translated by holderDy DIP (3.3 is 4.125,
// 4.95 and 5.775 device pixels at 125, 150 and 175%, snapped to whole ones), so the slide runs inside a subtree painted at device
// scale (a probe in that Panel asserts the context at 96 DPI there), and the same rows are measured, moved by the snapped pixels.
template <typename Scene, typename MakeScene> void RunPageSlideKeepsTextRows(MakeScene make, std::string_view host, float holderDy = 0.0f)
{
    const D2D1_RECT_F bounds = D2D1::RectF(8.0f, 8.0f, 232.0f, 168.0f); // FX11's PageHost
    // The box spans less than half the page, so it shows whole however far the slide has shifted the page.
    const D2D1_RECT_F box = D2D1::RectF(bounds.left + 8.0f, bounds.top + 36.0f, bounds.left + 104.0f, bounds.top + 68.0f);
    struct Rows
    {
        LONG border = 0;
        LONG ink    = 0;
        LONG run    = 0;
    };
    std::vector<std::string> failures;
    for (const UINT dpi : {96u, 120u, 144u, 168u})
    {
        const float scale            = static_cast<float>(dpi) / 96.0f;
        std::unique_ptr<Scene> scene = make();
        if constexpr (requires { scene->ShowWithoutActivation(); })
            scene->ShowWithoutActivation();
        scene->SetDpi(dpi);
        DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(true);
        theme.reducedMotion      = false;
        scene->Host().SetTheme(theme);
        auto root              = std::make_unique<DxUi::Panel>();
        DxUi::Panel* holder    = root.get();
        RigidWorldProbe* probe = nullptr;
        if (holderDy != 0.0f)
        {
            holder = root->AddChild<DxUi::Panel>();
            holder->SetBounds(D2D1::RectF(0.0f, 0.0f, 4000.0f, 4000.0f));
            holder->SetRenderTransform(D2D1::Matrix3x2F::Translation(0.0f, holderDy));
        }
        holder->AddChild<DxUi::CardPanel>()->SetBounds(D2D1::RectF(2.0f, 2.0f, 4000.0f, 4000.0f));
        auto* pages = holder->AddChild<DxUi::PageHost>();
        if (holderDy != 0.0f)
        {
            probe = holder->AddChild<RigidWorldProbe>();
            probe->SetBounds(D2D1::RectF(300.0f, 4.0f, 302.0f, 6.0f));
        }
        pages->SetBounds(bounds);
        pages->SetPage(std::make_unique<DxUi::Panel>());
        scene->slots[0] = root.get();
        scene->slots[1] = pages;
        scene->SetRoot(std::move(root));
        scene->Advance(16u);
        static_cast<void>(scene->Capture(false));
        pages->SetPage(std::make_unique<DxUi::Panel>());
        for (size_t step = 0u; step < 200u && (step < 2u || pages->HasActiveTransition()); ++step)
        {
            scene->Advance(16u);
            static_cast<void>(scene->Capture(false));
        }
        if (pages->HasActiveTransition())
            Fail(std::format("W5.13 page slide {} {} dpi: the empty page has not landed", host, dpi));
        const ParityFrame empty = scene->Capture(false);
        const auto pixel        = [](const ParityFrame& image, LONG x, LONG y) noexcept
        {
            uint32_t value = 0u;
            std::memcpy(&value, image.bgra.data() + (static_cast<size_t>(y) * image.widthPx + static_cast<size_t>(x)) * 4u, sizeof(value));
            return value;
        };
        const auto distance = [](uint32_t a, uint32_t b) noexcept
        {
            int largest = 0;
            for (int shift = 0; shift < 32; shift += 8)
                largest = (std::max)(largest, std::abs(static_cast<int>((a >> shift) & 0xFFu) - static_cast<int>((b >> shift) & 0xFFu)));
            return static_cast<uint64_t>(largest);
        };
        const auto hostLeft  = static_cast<LONG>(std::ceil(bounds.left * scale));
        const auto hostRight = static_cast<LONG>(std::floor(bounds.right * scale));
        // The holder's translation as the subtree was painted (whole device pixels), and whether it was painted at device scale.
        const LONG holderPx = probe ? std::lround(probe->world._32 * probe->dpi / 96.0f) : 0;
        if (probe && (probe->paints == 0u || (dpi != 96u && probe->dpi != 96.0f) || probe->world._32 * probe->dpi / 96.0f != static_cast<float>(holderPx)))
            failures.push_back(std::format("{} dpi: the PageHost's translated Panel is not painted at device scale on whole pixels ({} dpi, Y {:.7f})",
                                           dpi,
                                           probe->dpi,
                                           probe->world._32));
        const auto hostTop    = static_cast<LONG>(std::ceil(bounds.top * scale)) + holderPx;
        const auto hostBottom = static_cast<LONG>(std::floor(bounds.bottom * scale)) + holderPx;
        // The fill row the ink is measured against: two DIPs under the border's first row (a hairline is at most 2 pixels here).
        const LONG reference = std::lround(2.0f * scale);
        // Ink is summed this far in from the ends of the border row, clear of the box's rounded corners and side borders.
        const auto margin  = static_cast<LONG>(std::ceil(12.0f * scale));
        const LONG boxRows = std::lround((box.bottom - box.top) * scale);
        const auto measure = [&](const ParityFrame& image) -> std::optional<Rows>
        {
            if (image.bgra.size() != empty.bgra.size())
                return std::nullopt;
            for (LONG y = hostTop; y < hostBottom; ++y)
            {
                LONG left = hostRight, right = hostLeft - 1;
                for (LONG x = hostLeft; x < hostRight; ++x)
                    if (pixel(image, x, y) != pixel(empty, x, y))
                    {
                        left  = (std::min)(left, x);
                        right = (std::max)(right, x);
                    }
                if (right < left)
                    continue;
                // The first row the page changes is the box's top border; the box shows whole when that row is as long as at rest.
                const LONG run  = right - left + 1;
                const LONG fill = y + reference;
                std::vector<uint64_t> ink;
                for (LONG row = fill + 1; row < (std::min)(hostBottom, y + boxRows - reference); ++row)
                {
                    uint64_t sum = 0u;
                    for (LONG x = left + margin; x <= right - margin; ++x)
                        sum += distance(pixel(image, x, row), pixel(image, x, fill));
                    ink.push_back(sum);
                }
                const uint64_t inkiest = ink.empty() ? 0u : *std::max_element(ink.begin(), ink.end());
                if (inkiest == 0u)
                    return std::nullopt; // a sliver of the box, without its text
                for (size_t index = 0u; index < ink.size(); ++index)
                    if (ink[index] > 0u)
                        return Rows{y, fill + 1 + static_cast<LONG>(index), run};
            }
            return std::nullopt;
        };
        auto page = std::make_unique<DxUi::Panel>();
        page->AddChild<DxUi::CardPanel>()->SetBounds(box);
        page->AddChild<DxUi::Label>(L"Slides in")->SetBounds(D2D1::RectF(box.left + 12.0f, box.top + 4.0f, box.right - 8.0f, box.bottom - 4.0f));
        pages->SetPage(std::move(page));
        if (! pages->HasActiveTransition())
            Fail(std::format("W5.13 page slide {} {} dpi: the page change starts no slide", host, dpi));
        std::vector<Rows> frames;
        size_t drawn = 0u;
        for (; pages->HasActiveTransition() && drawn < 5'000u; ++drawn)
        {
            scene->Advance(1u);
            if (const auto rows = measure(scene->Capture(false)))
                frames.push_back(*rows);
        }
        if (pages->HasActiveTransition())
            Fail(std::format("W5.13 page slide {} {} dpi: the slide does not land", host, dpi));
        const std::optional<Rows> rest = measure(scene->Capture(false));
        if (! rest.has_value() || rest->ink <= rest->border + reference)
            Fail(std::format("W5.13 page slide {} {} dpi: at rest the box and its text are not found", host, dpi));
        const LONG restGap = rest->ink - rest->border;
        size_t whole = 0u, apart = 0u;
        for (const Rows& rows : frames)
        {
            if (rows.run < rest->run - 1)
                continue;
            ++whole;
            if (rows.ink - rows.border != restGap)
            {
                if (apart < 5u)
                    std::cout << "  " << host << " W5.13 page slide" << (holderDy != 0.0f ? " in a translated Panel" : "") << " at " << dpi
                              << " dpi: border row " << rows.border << ", first ink row " << rows.ink << " (at rest " << restGap << " rows apart)\n";
                ++apart;
            }
        }
        std::cout << "  " << host << " W5.13 page slide" << (holderDy != 0.0f ? " in a translated Panel" : "") << " at " << dpi << " dpi: " << drawn
                  << " frames drawn, " << whole << " show the whole box; at rest the text's ink starts " << restGap << " rows under the border row ("
                  << rest->border << "); " << apart << " frames differ\n";
        if (whole <= 20u)
            failures.push_back(std::format("{} dpi: only {} frames show the whole box", dpi, whole));
        if (apart != 0u)
            failures.push_back(
                std::format("{} dpi: in {} of {} frames the text's first ink row is not as far under the box's border row as at rest", dpi, apart, whole));
    }
    for (const std::string& failure : failures)
        std::cerr << "  " << host << " W5.13 page slide " << failure << '\n';
    if (! failures.empty())
        Fail(std::format("W5.13: a slow PageHost slide on the {} host moved its text against its box ({} finding(s))", host, failures.size()));
    std::cout << "PASS W5.13 " << host << " a slow PageHost slide" << (holderDy != 0.0f ? " in a Panel translated at device scale" : "")
              << " keeps the text's rows against its box in every frame, at 100, 125, 150 and 175%\n";
}

// W5.13 round 3b-2, point 3: the rigid move. The scene of BuildIdentityScene in a Panel under a static translation of k device
// pixels (kx, ky; drawn as k / scale DIP, between DIPs) against the same Panel without a transform: inside the Panel's box, the
// translated frame's pixel (x, y) equals the untransformed frame's pixel (x - kx, y - ky), at 125, 150 and 175%. Colour emoji
// may differ by at most kRigidEmojiLevels a channel (measured W5.13 round 3b-1 between the two paints; asserted below, per move,
// on the element named "Colour emoji"); every other element is identical, except the cases kRigidNamedExceptions names, each
// within its own measured bound. Enforced on both hosts since W5.13 round 3c (kEnforceRigidMove), after the world's X was made
// exact (MakeEffectsSample composed a pure translation about the bounds' centre as m + c - c, 0.8 + 330 - 330 = 0.7999878 DIP:
// a move of 1 px landed 0.0000153 px short and moved anti-aliased edges in the TextField, the icon Button, the Toggle, the
// TabControl and the Checkbox on every diagonal move).
inline constexpr bool kEnforceRigidMove = true;
inline constexpr int kRigidEmojiLevels  = 4;

// A difference left out of the claim by name (W5.13 round 3c, point 2), with its own measured bound in levels a channel.
struct RigidException final
{
    std::string_view host; // empty: both hosts
    std::string_view element;
    UINT dpi;
    int kx;
    int ky;
    int levels;    // the bound asserted on the largest channel difference; with `open`, not asserted (printed OPEN)
    size_t pixels; // the bound asserted on the number of pixels that differ (round 4b: the levels alone let more glyphs change)
    bool open = false;
    int kyTo  = -1; // round 4d: with kyTo >= ky, every move down from ky to kyTo device pixels (a slide's frames); otherwise ky alone
};
// The Checkbox at 125%, 7 px down: two pixels of its indicator's bottom-right corner, 1 level (embedded) and 2 (native). The
// primitive is the indicator's hairline border, DrawRoundedRectangle on the rectangle ResolveHairlineBorder snapped in DIPs
// (centre line 367.6, 10.8 - 382.8, 26.0 DIP, radius 3.6, 0.8 DIP wide). Direct2D alone (WARP, one primitive per frame) draws
// that stroke moved by 3 to 12 whole pixels with up to 10 pixels differing by up to 24 levels from the unmoved stroke moved by
// those pixels, identically at 96 DPI with the pixel scale in the world and at 120 DPI with the move in DIPs (the old path):
// its snapped edges are whole pixels only up to float rounding (10.8 DIP is not exact), and where the rounding lands depends
// on the absolute position. The same stroke at 100% on exact half-pixel coordinates, and the fills of both rounded
// rectangles, are identical under every move. Inherent to Direct2D's stroke, not to the paint at device scale; harmless here
// because the Checkbox's border is its fill blended 8% towards the selection text, so a flipped edge sample moves a level or two.
// The same two pixels at 125% under the larger move (13 right, 9 down). Round 3c, point 5: the same cause at 150% for the
// TextField's border (bounds 170, 380 - 340, 412 DIP, centre line 0.333 DIP inside, 0.667 DIP wide): from 4 px right on, its
// right corners differ in 5 pixels by up to 16 levels, and Direct2D alone draws that stroke moved right by 4 to 12 px with the
// same 5 pixels and levels on both paths; round 3d's sweep finds them on every move right of 4 to 6 px.
// Round 3d: on the window host (ClearType) at 175%, a move of 6, 13 or 20 px right changes ClearType text by up to 58 levels:
// the TextField's selected text, the Checkbox's mark and the Toggle's label. The library hands Direct2D exactly rigid values
// (the Toggle's label: one DrawGlyphRun, baseline 367, 55.4285698 DIP, device 642.25, 97 at rest and 648.25, 97 moved by 6),
// and Direct2D and DirectWrite alone (WARP, ClearType, that glyph run) draw the same 68 pixels with the same 52 levels for the
// same moves, also with the world [1.75 0 0 1.75 k 0] against itself at k = 0 and on the old path (168 DPI, k / 1.75 DIP).
// Only a glyph whose device baseline lies exactly on a .25 or .75 pixel fraction under a scaled world flips: off it by 1/1024
// DIP, at 100% with a whole-pixel translation, and in grayscale, every move is identical; the moves that flip it repeat every
// 4 DIPs (7 px), so Direct2D decides that boundary through the move in DIPs. Inherent to Direct2D's ClearType glyph placement,
// not to the paint at device scale; moving the baseline off the boundary would change the text at rest.
// Round 4b, point 3: each case bounds the number of pixels too (the measured counts, both hosts: Checkbox 2 at 125%, TextField
// 5 at 150%, and on the window host at 175% TextField 119, Checkbox 67, Toggle 68), a differing pixel belongs to the element
// whose box is nearest, and the window host's cases apply only with the text rendering parameters they were measured with
// (RigidWorldProbe::HasMeasuredTextRendering, read at paint time); with others its comparison is printed, not asserted.
// Round 4d: under the sliding parent (RunSlidingParentMovesRigidly), the same cause for two strokes, named over the moves the
// slide passes through (both hosts, measured): the Checkbox's indicator border above (2 pixels by up to 2 levels at 125% from
// 4 px down, 1 by 1 at 150% from 32, 10 by 1 at 175% from 24) and, at 150% from 59 px down, the TabControl's selected tab
// chrome: its top-right corner (untransformed pixels 646 to 649, 198), 4 pixels by up to 2 levels. Its primitive is the
// prepared border's DrawGeometry (PrepareTopRoundedAttachedRect: tab 364, 132 - 436, 160 DIP, centre line 364.667, 132.667 -
// 435.333, 159.333 DIP, radius 4.333, 1.333 DIP wide; its top-right arc starts at 431.00001 DIP, device 646.5, and its top edge
// lies on row 198 + k). Direct2D alone (WARP, the same geometries, one draw per frame; part 1's probe, which is not checked in:
// the checked-in one, Controls.Tests.Direct2DAlone.cpp, draws other colours and its indicator at another place at 150%, so
// it finds other levels and 10 px there) reproduces both: the indicator's stroke
// differs from 4, 31 and 20 px down on, the chrome's stroke alone in 3 pixels and with its fill in these 4 pixels by these
// levels at every move from 58 px down to 120 (none below), against the chrome drawn at 144 DPI and against it drawn at device
// scale unmoved; the fills alone are identical under every move. The first such move puts the chrome's top edge on device row
// 256 (the indicator's corner near row 64, 32 at 125%), where the float spacing doubles: whole pixels only up to float rounding
// (k / 1.5 DIP is not exact), rounded differently once the absolute position passes a power of two. Inherent to Direct2D's
// stroke, not to the control's snapping (the coordinates are the same at every move; only the translation changes).
inline constexpr std::array<RigidException, 19u> kRigidNamedExceptions{RigidException{"", "Checkbox", 120u, 0, 7, 2, 2u},
                                                                       RigidException{"", "Checkbox", 120u, 13, 9, 2, 2u},
                                                                       RigidException{"", "TextField", 144u, 13, 9, 16, 5u},
                                                                       RigidException{"", "TextField", 144u, 4, 0, 16, 5u},
                                                                       RigidException{"", "TextField", 144u, 5, 0, 16, 5u},
                                                                       RigidException{"", "TextField", 144u, 6, 0, 16, 5u},
                                                                       RigidException{"native", "TextField", 168u, 6, 0, 51, 119u},
                                                                       RigidException{"native", "Checkbox", 168u, 6, 0, 58, 67u},
                                                                       RigidException{"native", "Toggle", 168u, 6, 0, 52, 68u},
                                                                       RigidException{"native", "TextField", 168u, 13, 0, 51, 119u},
                                                                       RigidException{"native", "Checkbox", 168u, 13, 0, 58, 67u},
                                                                       RigidException{"native", "Toggle", 168u, 13, 0, 52, 68u},
                                                                       RigidException{"native", "TextField", 168u, 13, 9, 51, 119u},
                                                                       RigidException{"native", "Checkbox", 168u, 13, 9, 58, 67u},
                                                                       RigidException{"native", "Toggle", 168u, 13, 9, 52, 68u},
                                                                       RigidException{"", "Checkbox", 120u, 0, 4, 2, 2u, false, 51},
                                                                       RigidException{"", "Checkbox", 144u, 0, 32, 1, 1u, false, 61},
                                                                       RigidException{"", "Checkbox", 168u, 0, 24, 1, 10u, false, 71},
                                                                       RigidException{"", "TabControl", 144u, 0, 59, 2, 4u, false, 61}};

// W5.13 round 3b-1, point 2: what a control painted inside a translated subtree finds, per paint: the context's DPI and the
// world's scale, the world DipWorld maps back, and the DPI a HostScaleScope opened there sets.
// Controls derived from library controls delete their copy and move members, as their bases do.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class DeviceScaleProbe final : public DxUi::Control
{
public:
    struct Record final
    {
        float dpi        = 0.0f;
        float world11    = 0.0f;
        float world32    = 0.0f;
        float dipWorld11 = 0.0f;
        float scopeDpi   = 0.0f;
    };
    mutable std::vector<Record> records;
    void Paint(DxUi::ControlHost& host) const override
    {
        ID2D1DeviceContext* const dc = host.GetDeviceContext();
        if (! dc)
            return;
        Record record;
        float dpiY = 0.0f;
        dc->GetDpi(&record.dpi, &dpiY);
        D2D1_MATRIX_3X2_F world{};
        dc->GetTransform(&world);
        record.world11    = world._11;
        record.world32    = world._32;
        record.dipWorld11 = DxUi::PaintExtentAccess::DipWorld(host, world)._11;
        {
            const DxUi::PaintExtentAccess::HostScaleScope scope(host);
            dc->GetDpi(&record.scopeDpi, &dpiY);
        }
        records.push_back(record);
    }
};
#pragma warning(pop)

// The frame `now` against `reference` moved by kx columns and ky rows, inside the moved Panel's box (660 x 480 DIP): per element
// of the scene the pixels that differ and the largest channel difference (the last entry: outside every element).
struct RigidComparison final
{
    size_t pixels = 0u;
    int largest   = 0;
    std::vector<size_t> counts;
    std::vector<int> largestOf;
};
[[nodiscard]] inline RigidComparison CompareRigid(const ParityFrame& reference,
                                                  const ParityFrame& now,
                                                  const std::vector<IdentityElement>& elements,
                                                  float scale,
                                                  int kx,
                                                  int ky,
                                                  std::string_view host,
                                                  UINT dpi,
                                                  size_t printPerElement)
{
    RigidComparison result;
    result.counts.assign(elements.size() + 1u, 0u);
    result.largestOf.assign(elements.size() + 1u, 0);
    if (kx < 0 || ky < 0)
        return result;
    const auto right  = static_cast<UINT>((std::min)(static_cast<float>(now.widthPx), std::floor(660.0f * scale)));
    const auto bottom = static_cast<UINT>((std::min)(static_cast<float>(now.heightPx), std::floor(480.0f * scale)));
    for (UINT y = static_cast<UINT>(ky); y < bottom; ++y)
        for (UINT x = static_cast<UINT>(kx); x < right; ++x)
        {
            const size_t at   = (static_cast<size_t>(y) * now.widthPx + x) * 4u;
            const size_t from = (static_cast<size_t>(y - static_cast<UINT>(ky)) * now.widthPx + (x - static_cast<UINT>(kx))) * 4u;
            int difference    = 0;
            for (size_t channel = 0u; channel < 4u; ++channel)
                difference = (std::max)(difference, std::abs(static_cast<int>(now.bgra[at + channel]) - static_cast<int>(reference.bgra[from + channel])));
            if (difference == 0)
                continue;
            ++result.pixels;
            result.largest = (std::max)(result.largest, difference);
            // The owner: of the elements whose box grown by 2 DIP holds the pixel (in the untransformed frame), the one whose own
            // box is nearest (0 inside it; round 4b: the first grown box let the Checkbox's exception cover the Toggle's top margin).
            size_t owner   = elements.size();
            float nearest  = FLT_MAX;
            const float sx = static_cast<float>(x - static_cast<UINT>(kx)) + 0.5f, sy = static_cast<float>(y - static_cast<UINT>(ky)) + 0.5f;
            for (size_t index = 0u; index < elements.size(); ++index)
            {
                const D2D1_RECT_F& r = elements[index].dip;
                if (! (sx >= (r.left - 2.0f) * scale && sx < (r.right + 2.0f) * scale && sy >= (r.top - 2.0f) * scale && sy < (r.bottom + 2.0f) * scale))
                    continue;
                const float outX     = (std::max)({0.0f, r.left * scale - sx, sx - r.right * scale});
                const float outY     = (std::max)({0.0f, r.top * scale - sy, sy - r.bottom * scale});
                const float distance = outX * outX + outY * outY;
                if (distance < nearest)
                {
                    nearest = distance;
                    owner   = index;
                }
            }
            ++result.counts[owner];
            result.largestOf[owner] = (std::max)(result.largestOf[owner], difference);
            if (result.counts[owner] <= printPerElement && (owner == elements.size() || elements[owner].name != "Colour emoji"))
                std::cout << "    " << host << " differs at " << dpi << " dpi, move " << kx << "," << ky << ": "
                          << (owner < elements.size() ? elements[owner].name : std::string("outside")) << " untransformed pixel ("
                          << (x - static_cast<UINT>(kx)) << ", " << (y - static_cast<UINT>(ky)) << ") BGRA "
                          << std::format("{},{},{},{} moved {},{},{},{}",
                                         reference.bgra[from],
                                         reference.bgra[from + 1u],
                                         reference.bgra[from + 2u],
                                         reference.bgra[from + 3u],
                                         now.bgra[at],
                                         now.bgra[at + 1u],
                                         now.bgra[at + 2u],
                                         now.bgra[at + 3u])
                          << '\n';
        }
    return result;
}

// The verdict on a comparison: every element identical, except colour emoji within kRigidEmojiLevels and the cases
// kRigidNamedExceptions names within their bounds.
struct RigidVerdict final
{
    std::string text;
    bool holds     = true;
    bool namedOnly = false; // a case of kRigidNamedExceptions differs (within its bound)
    std::vector<std::string> open;
};
[[nodiscard]] inline RigidVerdict JudgeRigid(const RigidComparison& comparison,
                                             const std::vector<IdentityElement>& elements,
                                             std::string_view host,
                                             UINT dpi,
                                             int kx,
                                             int ky,
                                             std::string_view where,
                                             bool textMeasured = true)
{
    RigidVerdict verdict;
    verdict.text = std::format("{} pixels differ, largest channel difference {}", comparison.pixels, comparison.largest);
    for (size_t index = 0u; index < comparison.counts.size(); ++index)
    {
        if (comparison.counts[index] == 0u)
            continue;
        const std::string name = index < elements.size() ? elements[index].name : std::string("outside every element");
        verdict.text += std::format("; {} {} (largest {})", name, comparison.counts[index], comparison.largestOf[index]);
        const auto named = std::find_if(kRigidNamedExceptions.begin(),
                                        kRigidNamedExceptions.end(),
                                        [&](const RigidException& e)
        {
            const bool move = e.kx == kx && (e.kyTo >= e.ky ? ky >= e.ky && ky <= e.kyTo : e.ky == ky);
            return (e.host.empty() || (e.host == host && textMeasured)) && e.element == name && e.dpi == dpi && move;
        });
        if (named != kRigidNamedExceptions.end())
        {
            verdict.namedOnly = true;
            if (named->open)
                verdict.open.push_back(std::format(
                    "{}: {} {} pixels (largest {}), left out by name, cause not isolated", where, name, comparison.counts[index], comparison.largestOf[index]));
            else if (comparison.largestOf[index] > named->levels || comparison.counts[index] > named->pixels)
                verdict.holds = false;
        }
        else if (name != "Colour emoji" || comparison.largestOf[index] > kRigidEmojiLevels)
            verdict.holds = false;
    }
    return verdict;
}

template <typename Scene, typename MakeScene> void RunRigidMove(MakeScene make, std::string_view host)
{
    std::vector<std::string> failures;
    std::vector<std::string> open;
    size_t identical = 0u, emojiOnly = 0u, namedCases = 0u, cases = 0u;
    for (const UINT dpi : {120u, 144u, 168u})
    {
        const float scale = static_cast<float>(dpi) / 96.0f;
        std::vector<IdentityElement> elements;
        D2D1_MATRIX_3X2_F probeWorld{};
        float probeDpi    = 0.0f;
        bool textMeasured = false;
        std::string textRendering;
        const auto capture = [&](int kx, int ky, D2D1_POINT_2F& drawn)
        {
            IdentityTreeModel model; // outlives the scene's Tree
            std::unique_ptr<Scene> scene = make();
            if constexpr (requires { scene->ShowWithoutActivation(); })
                scene->ShowWithoutActivation();
            scene->SetDpi(dpi);
            DxUi::ThemePalette theme = CrispGeometry::CrispTheme(false);
            theme.reducedMotion      = false;
            scene->Host().SetTheme(theme);
            scene->Host().DebugSetCaretBlinkSettingsForTest(DxUi::ControlHost::CaretBlinkSettingsForTest{INFINITE, 0u}); // a steady caret
            auto root   = std::make_unique<DxUi::Panel>();
            auto* moved = root->AddChild<DxUi::Panel>();
            moved->SetBounds(D2D1::RectF(0.0f, 0.0f, 660.0f, 480.0f));
            DxUi::TextField* field = nullptr;
            elements               = BuildIdentityScene(*moved, model, field);
            auto* probe            = moved->AddChild<RigidWorldProbe>();
            probe->SetBounds(D2D1::RectF(650.0f, 470.0f, 652.0f, 472.0f));
            if (kx != 0 || ky != 0)
                moved->SetRenderTransform(D2D1::Matrix3x2F::Translation(static_cast<float>(kx) / scale, static_cast<float>(ky) / scale));
            scene->slots[0] = root.get();
            scene->slots[1] = moved;
            scene->SetRoot(std::move(root));
            scene->Host().SetFocusControl(field, false);
            field->SetSelectionRange(0u, 5u);
            for (int frame = 0; frame < 4; ++frame)
            {
                scene->Advance(16u);
                static_cast<void>(scene->Capture(false));
            }
            ParityFrame frame                              = scene->Capture(true); // a whole paint, the whole surface its clip
            const DxUi::RenderEffectsAccess::Sample sample = DxUi::RenderEffectsAccess::Current(*moved);
            drawn         = sample.transformed ? D2D1::Point2F(sample.matrix._31, sample.matrix._32) : D2D1::Point2F(0.0f, 0.0f);
            probeWorld    = probe->world;
            probeDpi      = probe->paints != 0u ? probe->dpi : 0.0f;
            textMeasured  = probe->paints != 0u && probe->HasMeasuredTextRendering();
            textRendering = probe->DescribeTextRendering();
            return frame;
        };
        D2D1_POINT_2F none{};
        const ParityFrame reference = capture(0, 0, none);
        const auto printWorld       = [&](int kx, int ky)
        {
            std::cout << "  " << host << " W5.13 rigid move world at " << dpi << " dpi, " << kx << " px right and " << ky << " px down: context " << probeDpi
                      << " dpi, world "
                      << std::format("[{:.7f} {:.7f} {:.7f} {:.7f} {:.7f} {:.7f}]",
                                     probeWorld._11,
                                     probeWorld._12,
                                     probeWorld._21,
                                     probeWorld._22,
                                     probeWorld._31,
                                     probeWorld._32)
                      << std::format(" (in device pixels: {:.7f}, {:.7f})", probeWorld._31 * probeDpi / 96.0f, probeWorld._32 * probeDpi / 96.0f) << '\n';
        };
        printWorld(0, 0);
        // Round 4b, point 3: the window host's ClearType cases of kRigidNamedExceptions were measured with one set of text rendering
        // parameters (the monitor's); with others they are not applied, and the window host's comparison is printed OPEN.
        const std::string_view textNote = host != "native" ? ""
                                          : textMeasured   ? " (the measured parameters)"
                                                           : " (NOT the measured parameters: printed, not asserted)";
        std::cout << std::format("  {} W5.13 rigid move text rendering at {} dpi: {}{}\n", host, dpi, textRendering, textNote);
        // k device pixels, each drawn between DIPs at this scale (3 is 2 DIP at 150% and 7 is 4 DIP at 175%: the next k instead).
        std::vector<std::pair<int, int>> moves;
        for (const int k : {1, 2, 3, 7})
        {
            const int whole = std::fmod(static_cast<float>(k) / scale, 1.0f) == 0.0f ? k + 1 : k;
            moves.emplace_back(0, whole);
        }
        moves.emplace_back(1, 1);
        moves.emplace_back(13, 9); // W5.13 round 3c, point 5: a larger move
        // W5.13 round 3d, point 3: every move right over two periods of the scale (the smallest move that is whole DIPs: 5 px
        // at 125%, 3 at 150%, 7 at 175%), each asserted on its own.
        const int period = dpi == 120u ? 5 : dpi == 144u ? 3 : 7;
        for (int k = 1; k <= 2 * period; ++k)
            moves.emplace_back(k, 0);
        for (const auto& [kx, ky] : moves)
        {
            ++cases;
            D2D1_POINT_2F drawn{};
            const ParityFrame now = capture(kx, ky, drawn);
            printWorld(kx, ky);
            const std::string where = std::format("{} dpi, {} px right and {} px down (drawn at {:.4f}, {:.4f} DIP)", dpi, kx, ky, drawn.x, drawn.y);
            if (now.widthPx != reference.widthPx || now.heightPx != reference.heightPx || std::lround(drawn.y * scale) != ky ||
                std::fabs(drawn.y * scale - static_cast<float>(ky)) > 1.0e-3f)
            {
                failures.push_back(std::format("{}: the frame or the drawn translation is not as asked", where));
                continue;
            }
            // Round 3c, point 1: the move arrives in the world the subtree paints under as exactly kx and ky device pixels (the
            // context at 96 DPI, the pixel scale in the world), in X too.
            if (probeDpi != 96.0f || probeWorld._11 != scale || probeWorld._22 != scale || probeWorld._12 != 0.0f || probeWorld._21 != 0.0f ||
                probeWorld._31 != static_cast<float>(kx) || probeWorld._32 != static_cast<float>(ky))
            {
                failures.push_back(std::format("{}: the world the moved subtree paints under is [{:.7f} {:.7f} {:.7f} {:.7f} {:.7f} {:.7f}] at {} DPI, "
                                               "not the pixel scale and exactly {} and {} device pixels at 96 DPI",
                                               where,
                                               probeWorld._11,
                                               probeWorld._12,
                                               probeWorld._21,
                                               probeWorld._22,
                                               probeWorld._31,
                                               probeWorld._32,
                                               probeDpi,
                                               kx,
                                               ky));
                continue;
            }
            const RigidComparison comparison = CompareRigid(reference, now, elements, scale, kx, ky, host, dpi, 8u);
            RigidVerdict verdict             = JudgeRigid(comparison, elements, host, dpi, kx, ky, where, textMeasured);
            open.insert(open.end(), verdict.open.begin(), verdict.open.end());
            std::cout << "  " << host << " W5.13 rigid move " << where << ": " << verdict.text << '\n';
            if (comparison.pixels == 0u)
                ++identical;
            else if (verdict.holds && verdict.namedOnly)
                ++namedCases;
            else if (verdict.holds)
                ++emojiOnly;
            else
                (kEnforceRigidMove && (host != "native" || textMeasured) ? failures : open).push_back(std::format("{}: {}", where, verdict.text));
        }
    }
    for (const std::string& line : open)
        std::cout << "  OPEN " << host << " W5.13 rigid move " << line << '\n';
    for (const std::string& failure : failures)
        std::cerr << "  " << host << " W5.13 rigid move " << failure << '\n';
    if (! failures.empty())
        Fail(std::format("W5.13: {} translated scene(s) on the {} host are not the untransformed scene moved by whole device pixels", failures.size(), host));
    if (! open.empty())
        std::cout << "OPEN W5.13 " << host << " rigid move: " << open.size()
                  << " element(s) of a translation by whole device pixels differ, left out by name with no cause isolated (kRigidNamedExceptions)\n";
    std::cout << "PASS W5.13 " << host << " rigid move: of " << cases << " translations by whole device pixels, " << identical
              << " draw the untransformed frame moved by those pixels, " << emojiOnly << " differ only in colour emoji (at most " << kRigidEmojiLevels
              << " levels), " << namedCases << " differ in a case left out by name (kRigidNamedExceptions; " << open.size() << " element(s) OPEN)\n";
}
// W5.13 round 4b, point 1: the rigid-move scene under a SLIDING parent. A Panel holding BuildIdentityScene gets the translation
// (0, 40 DIP) on PropertyMotion::SpringSpatial and is played frame by frame (Advance 16 ms, then an incremental frame) until it
// rests. In every frame while it is translated, a probe inside the subtree finds the context at 96 DPI with the pixel scale in
// the world, X exactly 0 and Y whole device pixels, and the frame equals the unmoved scene (the same scene, played as long,
// never transformed) moved down by exactly the probe's device pixels, outside what kRigidNamedExceptions names. The translation
// RenderEffectsAccess::Current returns after the frame is printed per frame against the probe's (a check that samples after the
// frame must find the same rows).
template <typename Scene, typename MakeScene> void RunSlidingParentMovesRigidly(MakeScene make, std::string_view host)
{
    constexpr int kWarmFrames  = 40; // the scene's own motion (focus, hover, the caret's start) rests before the slide
    constexpr int kSlideFrames = 90;
    std::vector<std::string> failures;
    std::vector<std::string> open;
    size_t slidingFrames = 0u, identical = 0u, emojiOnly = 0u, namedCases = 0u, sampledApart = 0u;
    for (const UINT dpi : {120u, 144u, 168u})
    {
        const float scale = static_cast<float>(dpi) / 96.0f;
        std::vector<IdentityElement> elements;
        const auto build = [&](IdentityTreeModel& model, DxUi::Panel*& moved, RigidWorldProbe*& probe)
        {
            std::unique_ptr<Scene> scene = make();
            if constexpr (requires { scene->ShowWithoutActivation(); })
                scene->ShowWithoutActivation();
            scene->SetDpi(dpi);
            DxUi::ThemePalette theme = CrispGeometry::CrispTheme(false);
            theme.reducedMotion      = false;
            scene->Host().SetTheme(theme);
            scene->Host().DebugSetCaretBlinkSettingsForTest(DxUi::ControlHost::CaretBlinkSettingsForTest{INFINITE, 0u});
            auto root = std::make_unique<DxUi::Panel>();
            moved     = root->AddChild<DxUi::Panel>();
            moved->SetBounds(D2D1::RectF(0.0f, 0.0f, 660.0f, 480.0f));
            DxUi::TextField* field = nullptr;
            elements               = BuildIdentityScene(*moved, model, field);
            probe                  = moved->AddChild<RigidWorldProbe>();
            probe->SetBounds(D2D1::RectF(650.0f, 470.0f, 652.0f, 472.0f));
            scene->slots[0] = root.get();
            scene->slots[1] = moved;
            scene->SetRoot(std::move(root));
            scene->Host().SetFocusControl(field, false);
            field->SetSelectionRange(0u, 5u);
            for (int frame = 0; frame < kWarmFrames; ++frame)
            {
                scene->Advance(16u);
                static_cast<void>(scene->Capture(false));
            }
            return scene;
        };
        ParityFrame reference;
        {
            IdentityTreeModel model;
            DxUi::Panel* moved           = nullptr;
            RigidWorldProbe* probe       = nullptr;
            std::unique_ptr<Scene> scene = build(model, moved, probe);
            reference                    = scene->Capture(false);
        }
        IdentityTreeModel model;
        DxUi::Panel* moved           = nullptr;
        RigidWorldProbe* probe       = nullptr;
        std::unique_ptr<Scene> scene = build(model, moved, probe);
        moved->SetRenderTransform(D2D1::Matrix3x2F::Translation(0.0f, 40.0f), DxUi::PropertyMotion::SpringSpatial);
        size_t moving     = 0u;
        float previousDip = 0.0f;
        for (int frameIndex = 0; frameIndex < kSlideFrames; ++frameIndex)
        {
            const size_t paintsBefore = probe->paints;
            scene->Advance(16u);
            const ParityFrame now                          = scene->Capture(false);
            const DxUi::RenderEffectsAccess::Sample sample = DxUi::RenderEffectsAccess::Current(*moved);
            const bool painted                             = probe->paints != paintsBefore;
            const D2D1_MATRIX_3X2_F w                      = probe->world;
            const float sampleDip                          = sample.transformed ? sample.matrix._32 : 0.0f;
            const long sampledPx                           = std::lround(sampleDip * scale);
            const std::string where = std::format("{} dpi frame {} (after the frame {:.7f} DIP, {:.7f} px)", dpi, frameIndex, sampleDip, sampleDip * scale);
            if (! sample.transformed)
            {
                std::cout << "  " << host << " W5.13 sliding parent " << where << ": not transformed yet\n";
                continue;
            }
            const bool moves = sampleDip != previousDip;
            moving += moves ? 1u : 0u;
            previousDip = sampleDip;

            ++slidingFrames;
            // A frame at rest may paint nothing of the subtree (the probe keeps the world of its last paint); a frame that moves
            // paints it.
            if (! painted && moves)
            {
                failures.push_back(std::format("{}: the probe inside the sliding subtree was not painted", where));
                continue;
            }
            // The world the subtree painted under: the context at 96 DPI, the pixel scale in the world, X 0 and Y whole.
            const bool deviceScale = probe->dpi == 96.0f && w._11 == scale && w._22 == scale && w._12 == 0.0f && w._21 == 0.0f;
            const bool whole       = w._31 == 0.0f && w._32 == std::round(w._32) && w._32 >= 0.0f;
            const int ky           = static_cast<int>(std::round(w._32));
            std::cout << "  " << host << " W5.13 sliding parent " << where << ": probe context " << probe->dpi << " dpi, world "
                      << std::format("[{:.7f} {:.7f} {:.7f} {:.7f} {:.7f} {:.7f}]", w._11, w._12, w._21, w._22, w._31, w._32) << ", sampled after the frame "
                      << sampledPx << " px" << (sampledPx != ky ? " (APART from the probe)" : "") << '\n';
            sampledApart += sampledPx != ky ? 1u : 0u;
            if (! deviceScale || ! whole)
            {
                failures.push_back(std::format("{}: the sliding subtree paints at {} DPI under [{:.7f} {:.7f} {:.7f} {:.7f} {:.7f} {:.7f}], not at 96 DPI "
                                               "with the pixel scale and a whole device translation",
                                               where,
                                               probe->dpi,
                                               w._11,
                                               w._12,
                                               w._21,
                                               w._22,
                                               w._31,
                                               w._32));
                continue;
            }
            const RigidComparison comparison = CompareRigid(reference, now, elements, scale, 0, ky, host, dpi, 2u);
            RigidVerdict verdict             = JudgeRigid(comparison, elements, host, dpi, 0, ky, where);
            open.insert(open.end(), verdict.open.begin(), verdict.open.end());
            std::cout << "  " << host << " W5.13 sliding parent " << where << ": " << verdict.text << '\n';
            // What differs under these vertical moves of whole device pixels (measured, round 4b, both hosts): the Checkbox's
            // indicator corner and, at 150% from 59 px down, the TabControl's selected tab chrome, both strokes Direct2D rounds
            // differently once their absolute position passes a power of two. Named in kRigidNamedExceptions since round 4d, over
            // the moves the slide passes through, each within its measured bound; everything else is asserted.
            if (comparison.pixels == 0u)
                ++identical;
            else if (verdict.holds && verdict.namedOnly)
                ++namedCases;
            else if (verdict.holds)
                ++emojiOnly;
            else
            {
                // Which whole move the frame is closest to, for the report.
                int best          = ky;
                size_t bestPixels = comparison.pixels;
                for (int k = (std::max)(0, ky - 12); k <= ky + 12; ++k)
                    if (const size_t p = CompareRigid(reference, now, elements, scale, 0, k, host, dpi, 0u).pixels; p < bestPixels)
                    {
                        best       = k;
                        bestPixels = p;
                    }
                failures.push_back(std::format("{}: {} (the closest whole move is {} px, {} pixels)", where, verdict.text, best, bestPixels));
            }
        }
        if (moving < 10u)
            failures.push_back(std::format("{} dpi: the parent slid in only {} frames", dpi, moving));
    }
    for (const std::string& line : open)
        std::cout << "  OPEN " << host << " W5.13 sliding parent " << line << '\n';
    for (const std::string& failure : failures)
        std::cerr << "  " << host << " W5.13 sliding parent " << failure << '\n';
    if (! failures.empty())
        Fail(std::format("W5.13: {} frame(s) of a subtree under a sliding parent on the {} host are not the unmoved scene moved by the whole device "
                         "pixels it was painted at",
                         failures.size(),
                         host));
    std::cout << "PASS W5.13 " << host << " sliding parent: of " << slidingFrames << " translated frames, " << identical
              << " are the unmoved scene moved by the probe's whole device pixels, " << emojiOnly << " differ only in colour emoji, " << namedCases
              << " in a case left out by name (kRigidNamedExceptions, within its bound); " << sampledApart
              << " sampled after the frame at another row than the probe's\n";
}
// W5.13, the numbers for the ScrollPanel decision (report only): the rigid-move scene (BuildIdentityScene) as the content of a
// ScrollPanel at the view's origin (660 x 480 DIP, no internal scroll bar, content 660 DIP tall: an extent of 180 DIP), scrolled
// by k device pixels for every k from 0 to 130 at 100, 125, 150 and 175%. The offset is set as a scroll bar thumb or the
// application sets it (SetScrollOffset(k / pixelsPerDip): nothing on the way snaps it), and every frame is a whole paint. Each
// frame is compared with the frame at offset 0 moved up by k rows, over the viewport rows both show; a differing pixel belongs
// to the element whose box (in content coordinates, grown by 2 DIP) is nearest. `addContent` adds controls of the caller's to
// the content (their boxes appended to the elements). Prints one line per differing offset and one summary line per scale.
inline constexpr float kScrolledContentDip = 660.0f;
struct ScrollRigidSummary final
{
    UINT dpi                 = 0u;
    size_t offsets           = 0u; // k = 0 to the last
    size_t differing         = 0u; // offsets whose frame differs from the frame at 0 moved up by k
    size_t wholeDipOffsets   = 0u; // offsets that are whole DIPs (k * 96 / dpi whole)
    size_t differingWholeDip = 0u;
    size_t maxPixels         = 0u;
    int maxLevels            = 0;
    std::vector<std::tuple<std::string, size_t, size_t, int>> elements; // name, offsets it differs at, most pixels, most levels
};
[[nodiscard]] inline RigidComparison CompareScrolled(
    const ParityFrame& reference, const ParityFrame& scrolled, const std::vector<IdentityElement>& elements, float scale, int k)
{
    RigidComparison result;
    result.counts.assign(elements.size() + 1u, 0u);
    result.largestOf.assign(elements.size() + 1u, 0);
    const auto right  = static_cast<UINT>((std::min)(static_cast<float>(scrolled.widthPx), std::floor(660.0f * scale)));
    const auto bottom = static_cast<UINT>((std::min)(static_cast<float>(scrolled.heightPx), std::floor(480.0f * scale)));
    if (k < 0 || static_cast<UINT>(k) >= bottom || reference.widthPx != scrolled.widthPx || reference.heightPx != scrolled.heightPx)
        return result;
    for (UINT y = 0u; y + static_cast<UINT>(k) < bottom; ++y)
        for (UINT x = 0u; x < right; ++x)
        {
            const size_t at   = (static_cast<size_t>(y) * scrolled.widthPx + x) * 4u;
            const size_t from = (static_cast<size_t>(y + static_cast<UINT>(k)) * scrolled.widthPx + x) * 4u;
            int difference    = 0;
            for (size_t channel = 0u; channel < 4u; ++channel)
                difference = (std::max)(difference, std::abs(static_cast<int>(scrolled.bgra[at + channel]) - static_cast<int>(reference.bgra[from + channel])));
            if (difference == 0)
                continue;
            ++result.pixels;
            result.largest = (std::max)(result.largest, difference);
            size_t owner   = elements.size();
            float nearest  = FLT_MAX;
            const float sx = static_cast<float>(x) + 0.5f, sy = static_cast<float>(y + static_cast<UINT>(k)) + 0.5f; // content pixels
            for (size_t index = 0u; index < elements.size(); ++index)
            {
                const D2D1_RECT_F& r = elements[index].dip;
                if (! (sx >= (r.left - 2.0f) * scale && sx < (r.right + 2.0f) * scale && sy >= (r.top - 2.0f) * scale && sy < (r.bottom + 2.0f) * scale))
                    continue;
                const float outX     = (std::max)({0.0f, r.left * scale - sx, sx - r.right * scale});
                const float outY     = (std::max)({0.0f, r.top * scale - sy, sy - r.bottom * scale});
                const float distance = outX * outX + outY * outY;
                if (distance < nearest)
                {
                    nearest = distance;
                    owner   = index;
                }
            }
            ++result.counts[owner];
            result.largestOf[owner] = (std::max)(result.largestOf[owner], difference);
        }
    return result;
}
template <typename Scene, typename MakeScene>
[[nodiscard]] std::unique_ptr<Scene> BuildScrolledIdentityScene(MakeScene& make,
                                                                UINT dpi,
                                                                IdentityTreeModel& model,
                                                                DxUi::ScrollPanel*& scroll,
                                                                std::vector<IdentityElement>& elements,
                                                                const std::function<void(DxUi::ScrollPanel&, std::vector<IdentityElement>&)>& addContent)
{
    std::unique_ptr<Scene> scene = make();
    if constexpr (requires { scene->ShowWithoutActivation(); })
        scene->ShowWithoutActivation();
    scene->SetDpi(dpi);
    DxUi::ThemePalette theme = CrispGeometry::CrispTheme(false);
    theme.reducedMotion      = false;
    scene->Host().SetTheme(theme);
    scene->Host().DebugSetCaretBlinkSettingsForTest(DxUi::ControlHost::CaretBlinkSettingsForTest{INFINITE, 0u}); // a steady caret
    auto root = std::make_unique<DxUi::Panel>();
    scroll    = root->AddChild<DxUi::ScrollPanel>();
    scroll->SetInternalScrollbarEnabled(false);
    scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 660.0f, 480.0f));
    DxUi::TextField* field = nullptr;
    elements               = BuildIdentityScene(*scroll, model, field);
    if (addContent)
        addContent(*scroll, elements);
    scroll->SetContentHeight(kScrolledContentDip);
    scene->slots[0] = root.get();
    scene->slots[1] = scroll;
    scene->SetRoot(std::move(root));
    scene->Host().SetFocusControl(field, false);
    field->SetSelectionRange(0u, 5u);
    for (int frame = 0; frame < 4; ++frame)
    {
        scene->Advance(16u);
        static_cast<void>(scene->Capture(false));
    }
    return scene;
}
template <typename Scene, typename MakeScene>
std::vector<ScrollRigidSummary> RunScrollPanelRigidScroll(MakeScene make,
                                                          std::string_view host,
                                                          std::string_view variant,
                                                          const std::function<void(DxUi::ScrollPanel&, std::vector<IdentityElement>&)>& addContent = {},
                                                          int lastK                                                                                = 130)
{
    std::vector<ScrollRigidSummary> summaries;
    for (const UINT dpi : CrispGeometry::kDpis)
    {
        const float scale = static_cast<float>(dpi) / 96.0f;
        IdentityTreeModel model;
        DxUi::ScrollPanel* scroll = nullptr;
        std::vector<IdentityElement> elements;
        std::unique_ptr<Scene> scene = BuildScrolledIdentityScene<Scene>(make, dpi, model, scroll, elements, addContent);
        scroll->SetScrollOffset(0.0f);
        scene->Advance(16u);
        const ParityFrame reference = scene->Capture(true);
        ScrollRigidSummary summary;
        summary.dpi = dpi;
        std::vector<std::tuple<std::string, size_t, size_t, int>> perElement;
        for (const IdentityElement& element : elements)
            perElement.emplace_back(element.name, 0u, 0u, 0);
        perElement.emplace_back("outside every element", 0u, 0u, 0);
        for (int k = 0; k <= lastK; ++k)
        {
            const float offsetDip = static_cast<float>(k) / scale;
            scroll->SetScrollOffset(offsetDip);
            scene->Advance(16u);
            const ParityFrame now = scene->Capture(true);
            const bool wholeDip   = (k * 96) % static_cast<int>(dpi) == 0;
            ++summary.offsets;
            summary.wholeDipOffsets += wholeDip ? 1u : 0u;
            const RigidComparison comparison = CompareScrolled(reference, now, elements, scale, k);
            if (comparison.pixels == 0u)
                continue;
            ++summary.differing;
            summary.differingWholeDip += wholeDip ? 1u : 0u;
            summary.maxPixels = (std::max)(summary.maxPixels, comparison.pixels);
            summary.maxLevels = (std::max)(summary.maxLevels, comparison.largest);
            std::string line  = std::format("  {} {} W5.13 scroll rigid {} dpi k {} ({:.4f} DIP{}): {} pixels differ, largest {}",
                                            host,
                                            variant,
                                            dpi,
                                            k,
                                            offsetDip,
                                            wholeDip ? ", whole DIPs" : "",
                                            comparison.pixels,
                                            comparison.largest);
            for (size_t index = 0u; index < comparison.counts.size(); ++index)
            {
                if (comparison.counts[index] == 0u)
                    continue;
                auto& [name, offsets, pixels, levels] = perElement[index];
                ++offsets;
                pixels = (std::max)(pixels, comparison.counts[index]);
                levels = (std::max)(levels, comparison.largestOf[index]);
                line += std::format("; {} {} (largest {})", name, comparison.counts[index], comparison.largestOf[index]);
            }
            std::cout << line << '\n';
        }
        std::string elementsText;
        for (const auto& [name, offsets, pixels, levels] : perElement)
            if (offsets != 0u)
            {
                elementsText += std::format("; {} at {} offsets, at most {} pixels by {} levels", name, offsets, pixels, levels);
                summary.elements.emplace_back(name, offsets, pixels, levels);
            }
        std::cout << std::format("SCROLLRIGID {} {} {} dpi: {} of {} offsets differ ({} of the {} whole-DIP offsets), at most {} pixels by {} levels{}\n",
                                 host,
                                 variant,
                                 dpi,
                                 summary.differing,
                                 summary.offsets,
                                 summary.differingWholeDip,
                                 summary.wholeDipOffsets,
                                 summary.maxPixels,
                                 summary.maxLevels,
                                 elementsText);
        summaries.push_back(std::move(summary));
    }
    return summaries;
}
// Round 4a, point 2 (re-review finding 4): a page a transition paints live inside a translated subtree takes the scale the host
// keeps, not one derived from the world, and its world's Y lands on whole device pixels as RenderEffectsAccess::Push rounds it.
// (a) A PageHost below a child rotated by exactly 90 degrees (its world's _11 is 0) below a Panel translated by 4 DIP, at 144
// DPI, its transition frozen at its end (the incoming page painted live, at full opacity): the box the page is drawn in (every
// pixel that differs from the clear colour) has the size it has on the old path (no pixel identity under a rotation).
// (b) A PageHost in a Panel translated by k whole device pixels (k / scale DIP, k = 1 to 64) at 120, 144 and 168 DPI, its
// transition frozen at its end: a probe in the incoming page finds its world's Y whole at device scale (31 / 1.75 * 1.75 is
// 30.999998 in float), and the page's pixels equal those of the same page at rest (no transition) at the same k.
template <typename Scene, typename MakeScene> void RunTransitionPageTakesTheKeptScale(MakeScene make, std::string_view host)
{
    std::vector<std::string> failures;
    const D2D1_RECT_F kPagesDip = PageTransitionScript::kPageHostBounds;
    // (a) The rotated subtree: the drawn box on the new path and on the old one.
    const auto drawnBox = [&](bool deviceScale)
    {
        DxUi::Detail::SetTranslatedSubtreeAtDeviceScaleForTest(deviceScale);
        const auto restore          = wil::scope_exit([] { DxUi::Detail::SetTranslatedSubtreeAtDeviceScaleForTest(true); });
        std::unique_ptr<Scene> made = make();
        Scene& scene                = *made;
        if constexpr (requires { scene.ShowWithoutActivation(); })
            scene.ShowWithoutActivation();
        scene.SetDpi(144u);
        DxUi::ThemePalette theme = CrispGeometry::CrispTheme(false);
        theme.reducedMotion      = false;
        scene.Host().SetTheme(theme);
        auto root   = std::make_unique<DxUi::Panel>();
        auto* moved = root->AddChild<DxUi::Panel>();
        moved->SetBounds(D2D1::RectF(0.0f, 0.0f, 660.0f, 480.0f));
        moved->SetRenderTransform(D2D1::Matrix3x2F::Translation(0.0f, 4.0f));
        auto* rotated = moved->AddChild<DxUi::Panel>();
        rotated->SetBounds(D2D1::RectF(0.0f, 0.0f, 600.0f, 600.0f));
        rotated->SetRenderTransform(D2D1::Matrix3x2F(0.0f, 1.0f, -1.0f, 0.0f, 0.0f, 0.0f)); // 90 degrees about its centre, exactly
        auto* pages = rotated->AddChild<DxUi::PageHost>();
        pages->SetBounds(kPagesDip);
        pages->SetPage(PageTransitionScript::MakeParityPage(0u));
        scene.SetRoot(std::move(root));
        static_cast<void>(scene.Capture(false));
        pages->SetPage(PageTransitionScript::MakeParityPage(1u), L"");
        if (! pages->HasActiveTransition())
            Fail("W5.13 kept scale: the page change starts no transition");
        pages->DebugFreezeTransitionProgress(1.0f);
        scene.Advance(16u);
        const ParityFrame frame = scene.Capture(false);
        RECT box{INT_MAX, INT_MAX, INT_MIN, INT_MIN};
        const uint32_t clear = CrispGeometry::PixelOf(frame, 0, 0);
        for (int y = 0; y < static_cast<int>(frame.heightPx); ++y)
            for (int x = 0; x < static_cast<int>(frame.widthPx); ++x)
                if (CrispGeometry::PixelOf(frame, x, y) != clear)
                {
                    box.left   = (std::min)(box.left, static_cast<LONG>(x));
                    box.top    = (std::min)(box.top, static_cast<LONG>(y));
                    box.right  = (std::max)(box.right, static_cast<LONG>(x) + 1);
                    box.bottom = (std::max)(box.bottom, static_cast<LONG>(y) + 1);
                }
        return box;
    };
    const RECT now    = drawnBox(true);
    const RECT before = drawnBox(false);
    std::cout << std::format("  {} W5.13 kept scale, 144 dpi under a 90 degree rotation: drawn box {}x{} px, {}x{} on the old path\n",
                             host,
                             now.right - now.left,
                             now.bottom - now.top,
                             before.right - before.left,
                             before.bottom - before.top);
    if (std::abs((now.right - now.left) - (before.right - before.left)) > 1 || std::abs((now.bottom - now.top) - (before.bottom - before.top)) > 1)
        failures.push_back(std::format("144 dpi under a 90 degree rotation: the transition's live page is drawn in a box of {}x{} px, {}x{} on the old path",
                                       now.right - now.left,
                                       now.bottom - now.top,
                                       before.right - before.left,
                                       before.bottom - before.top));
    // (b) The composed Y: a probe in the incoming page, and the page's pixels against the same page at rest.
    size_t checked = 0u;
    for (const UINT dpi : {120u, 144u, 168u})
    {
        const float scale       = static_cast<float>(dpi) / 96.0f;
        DeviceScaleProbe* probe = nullptr;
        const auto makePage     = [&](DeviceScaleProbe** made)
        {
            auto page = std::make_unique<DxUi::Panel>();
            page->AddChild<DxUi::CardPanel>()->SetBounds(
                D2D1::RectF(kPagesDip.left + 6.0f, kPagesDip.top + 6.0f, kPagesDip.right - 6.0f, kPagesDip.bottom - 6.0f));
            page->AddChild<DxUi::Label>(L"Page caption gyp")
                ->SetBounds(D2D1::RectF(kPagesDip.left + 16.0f, kPagesDip.top + 14.4f, kPagesDip.left + 260.0f, kPagesDip.top + 40.0f));
            auto* added = page->AddChild<DeviceScaleProbe>();
            added->SetBounds(D2D1::RectF(kPagesDip.left + 300.0f, kPagesDip.top + 20.0f, kPagesDip.left + 340.0f, kPagesDip.top + 40.0f));
            if (made)
                *made = added;
            return page;
        };
        // The same page at rest in one view, behind a transition frozen at its end in the other.
        std::array<std::unique_ptr<Scene>, 2u> scenes;
        std::array<DxUi::Panel*, 2u> moved{};
        for (size_t index = 0u; index < scenes.size(); ++index)
        {
            scenes[index] = make();
            Scene& scene  = *scenes[index];
            if constexpr (requires { scene.ShowWithoutActivation(); })
                scene.ShowWithoutActivation();
            scene.SetDpi(dpi);
            DxUi::ThemePalette theme = CrispGeometry::CrispTheme(false);
            theme.reducedMotion      = false;
            scene.Host().SetTheme(theme);
            auto root    = std::make_unique<DxUi::Panel>();
            moved[index] = root->AddChild<DxUi::Panel>();
            moved[index]->SetBounds(D2D1::RectF(0.0f, 0.0f, 660.0f, 480.0f));
            moved[index]->SetRenderTransform(D2D1::Matrix3x2F::Translation(0.0f, 4.0f));
            auto* pages = moved[index]->AddChild<DxUi::PageHost>();
            pages->SetBounds(kPagesDip);
            pages->SetPage(index == 0u ? makePage(nullptr) : PageTransitionScript::MakeParityPage(0u));
            scene.SetRoot(std::move(root));
            static_cast<void>(scene.Capture(false));
            if (index == 1u)
            {
                pages->SetPage(makePage(&probe), L"");
                if (! pages->HasActiveTransition())
                    Fail("W5.13 kept scale: the page change starts no transition");
                pages->DebugFreezeTransitionProgress(1.0f);
                scene.Advance(16u);
                static_cast<void>(scene.Capture(false));
            }
        }
        size_t differing = 0u;
        std::string firstDiffering;
        for (int k = 1; k <= 64; ++k)
        {
            std::array<ParityFrame, 2u> frames;
            for (size_t index = 0u; index < scenes.size(); ++index)
            {
                moved[index]->SetRenderTransform(D2D1::Matrix3x2F::Translation(0.0f, static_cast<float>(k) / scale));
                scenes[index]->Advance(16u);
                frames[index] = scenes[index]->Capture(false);
            }
            const IdentityResult result =
                ComparePixelIdentity(frames[1], frames[0], {{"PageHost", kPagesDip}}, scale, D2D1::Point2F(0.0f, static_cast<float>(k) / scale));
            if (result.pixels != 0u && ++differing == 1u)
                firstDiffering = std::format("k = {}: {}", k, DescribeIdentity(result));
        }
        if (differing != 0u)
            failures.push_back(
                std::format("{} dpi: in {} of 64 moves the transition's live page differs from the page at rest; first: {}", dpi, differing, firstDiffering));
        for (const DeviceScaleProbe::Record& record : probe->records)
        {
            if (record.dpi != 96.0f)
                continue;
            ++checked;
            if (record.world32 != std::round(record.world32))
                failures.push_back(std::format("{} dpi: the transition's live page paints with its world's Y at {:.9g} device pixels", dpi, record.world32));
        }
    }
    if (checked == 0u)
        failures.push_back("the probe in the transition's live page was never painted at device scale");
    for (const std::string& failure : failures)
        std::cerr << "  " << host << " W5.13 kept scale " << failure << '\n';
    if (! failures.empty())
        Fail(std::format("W5.13: a transition's live page did not take the kept scale in {} way(s)", failures.size()));
    std::cout << "PASS W5.13 " << host << " a transition's live page takes the kept scale under a rotation and composes a whole Y in " << checked
              << " paints at device scale, its pixels equal to the page at rest\n";
}

} // namespace CrispMotion
