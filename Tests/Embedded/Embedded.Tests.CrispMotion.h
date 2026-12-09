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
// OPEN (W5.13 round 2B, for the developer): at 125, 150 and 175% the text's rows do NOT hold. The border moves by whole
// device pixels, but Direct2D's snapped text baseline rounds dip * scale * pixelsPerDip + translation with the translation in
// DIPs, unscaled (the rule SnapCellGlyphRunAxis in src/Controls/DxUi.GridGlyphRuns.h reproduces). A translation of k device
// pixels is k / pixelsPerDip DIPs, so the baseline lands (k - k / pixelsPerDip) off a whole pixel: the text's first ink row
// moves by one row against the border in the frames where that fraction is large (seen: k = 2, 3, 4 mod 5 at 125%, k = 2 mod 3
// at 150%). No Y snap of the translation alone can hold both the border and the text at those scales. Until that is decided,
// the text clause is enforced at 100% and only counted and printed at the other scales (kEnforceTextRowsAtFractionalScales).
#include <DxUi/DxUi.h>

#include <cmath>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace CrispMotion
{
using namespace IncrementalParity;

// See "OPEN" above: true once the text's baseline follows a translation by whole device pixels at every scale.
inline constexpr bool kEnforceTextRowsAtFractionalScales = false;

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

// The gate on one host (M1): 41 frames, 0.37 DIP a frame, down and then down and right, at every scale.
template <typename Scene, typename MakeScene> void RunSlidingCardKeepsTextOnItsBorder(MakeScene make, std::string_view host)
{
    constexpr float kStepDip = 0.37f;
    constexpr int kFrames    = 41;
    const D2D1_RECT_F cardDip{40.0f, 40.0f, 240.0f, 120.0f};
    std::vector<std::string> failures;
    std::vector<std::string> openTextFrames;
    size_t fractionalFrames = 0u;
    for (const bool diagonal : {false, true})
        for (const UINT dpi : CrispGeometry::kDpis)
        {
            std::unique_ptr<Scene> scene = make();
            if constexpr (requires { scene->ShowWithoutActivation(); })
                scene->ShowWithoutActivation();
            scene->SetDpi(dpi);
            scene->Host().SetTheme(CrispGeometry::CrispTheme(false));
            auto root  = std::make_unique<DxUi::Panel>();
            auto* card = root->AddChild<DxUi::CardPanel>();
            card->SetBounds(cardDip);
            card->AddChild<DxUi::Label>(L"Sliding text")->SetBounds(D2D1::RectF(52.0f, 60.0f, 230.0f, 84.0f));
            scene->slots[0] = root.get();
            scene->slots[1] = card;
            scene->SetRoot(std::move(root));
            const float scale     = static_cast<float>(dpi) / 96.0f;
            const int hairlinePx  = CrispGeometry::ExpectedHairlinePx(static_cast<float>(dpi));
            const int searchRows  = static_cast<int>(std::ceil(48.0f * scale));
            const std::string run = std::format("{} {} dpi", diagonal ? "diagonal" : "vertical", dpi);
            std::optional<uint32_t> borderColour;
            std::optional<uint32_t> fillColour;
            int gap = -1;
            for (int frameIndex = 0; frameIndex < kFrames; ++frameIndex)
            {
                const float dy = kStepDip * static_cast<float>(frameIndex);
                const float dx = diagonal ? dy : 0.0f;
                card->SetRenderTransform(D2D1::Matrix3x2F::Translation(dx, dy));
                scene->Advance(16u);
                const ParityFrame frame = scene->Capture(false);
                if (std::fabs(dy * scale - std::round(dy * scale)) > 1.0f / 64.0f)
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
                    gap          = rows->ink - rows->border;
                    continue;
                }
                if (gap >= 0 && rows->ink - rows->border != gap)
                {
                    const std::string moved =
                        std::format("{}: the text's first ink row is {} rows under the border row, {} in frame 0", where, rows->ink - rows->border, gap);
                    if (dpi == 96u || kEnforceTextRowsAtFractionalScales)
                        failures.push_back(moved);
                    else
                        openTextFrames.push_back(moved);
                }
            }
        }
    for (const std::string& open : openTextFrames)
        std::cout << "  OPEN " << host << " W5.13 M1 " << open << '\n';
    if (! openTextFrames.empty())
        std::cout << "OPEN W5.13 " << host << " text moved against its border in " << openTextFrames.size()
                  << " frame(s) at 125, 150 or 175% (Direct2D's baseline rounding; not enforced, see Embedded.Tests.CrispMotion.h)\n";
    for (const std::string& failure : failures)
        std::cerr << "  " << host << " W5.13 M1 " << failure << '\n';
    if (! failures.empty())
        Fail(std::format("W5.13: a sliding card's border is not a whole row of its colour, or its text moved against it, in {} frame(s) on the {} host",
                         failures.size(),
                         host));
    std::cout << "PASS W5.13 " << host << " a card sliding by 0.37 DIP a frame keeps a whole border row at every scale, and its text's rows at 100% ("
              << fractionalFrames << " frames asked for a Y between pixels)\n";
}

// W5.13 round 3, point 1b (a probe of what is true today, older than W5.13): a ScrollPanel draws its content under a translation
// of its scroll offset (ScrollPanel::Paint). A bordered CardPanel holding a Label inside it, scrolled by k = 1 to 8 whole device
// pixels (k / pixelsPerDip DIPs) at 100, 125, 150 and 175%: the border's first row is k rows above its row at rest, a whole row
// of its colour, and the text's first ink row is k rows above its row at rest. The border is enforced; the text, as in the sliding
// card above, at 100% only and counted and printed as OPEN at the other scales (kEnforceTextRowsAtFractionalScales).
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
                if (dpi == 96u || kEnforceTextRowsAtFractionalScales)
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
} // namespace CrispMotion
