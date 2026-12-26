#include <DxUi/Failure.h>

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "DxUi.ControlMotion.h"
#include "DxUi.GridGlyphRuns.h"
#include "DxUi.Internal.h"
#include "DxUi.LayoutTransition.h"
#include "DxUi.ScrollMotion.h"
#include "Support/Diagnostics.h"
#include "Support/ListExtents.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <exception>
#include <format>
#include <new>
#include <numbers>
#include <ranges>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace DxUi
{
void Detail::CellGlyphRunsDeleter::operator()(CellGlyphRuns* runs) const noexcept
{
    delete runs;
}

namespace
{
using GridModelQueryGuard = BorrowedControlModelGuard<Grid, IGridModel>;

// Test seam (Grid::DebugSetGlyphRunCellsEnabled): false draws every single-line cell from its retained layout, as before
// W9.4, so one binary can compare both draws, their work and their memory.
thread_local bool g_glyphRunCellsEnabled = true;
// Cleared run storage a Grid keeps for its next captures (Grid::_cellGlyphRunSpares): a scroll frame releases about as
// many entries as it captures, so a few dozen let it capture without allocating; more would only hold memory.
constexpr size_t kCellGlyphRunSpareLimit = 64u;

constexpr float kHeaderResizeHitDip          = 4.0f;
constexpr float kHeaderReorderStartDip       = 6.0f;
constexpr double kVisibleBoundaryEpsilonDip  = 0.001;
constexpr float kMarqueeBandFraction         = 0.32f;
constexpr std::wstring_view kSpinnerFrames[] = {L"|", L"/", L"-", L"\\"};
// W5.4: the spinners and the indeterminate marquees loop on curve.loop (2,000 ms). A spinner steps through it in 16 steps of
// 125 ms (four turns of its four glyphs); a still loop (reduced motion, a disabled Grid) shows the first glyph and the marquee's
// band centred, as the ProgressBar's indeterminate segment rests.
constexpr uint64_t kSpinnerStepsPerLoop  = 16u;
constexpr float kStillMarqueePhase       = 0.5f;
constexpr float kSpinnerStepPhaseEpsilon = 1e-4f; // a phase sampled on a step boundary belongs to the step it starts
// A measured line counts as complete when it fits the text rectangle within this tolerance.
constexpr float kCellTextLineFitToleranceDip = 0.01f;

void ResetGridCellData(GridCellData& cellData) noexcept
{
    // W10.1 review L4, re-review finding 4: the binding only counts the fields of GridCellData (it names each one, so a field
    // added to the type does not compile here until the list is brought up to date and the reset below is looked at). It is
    // positional, so it checks the number of fields, never their order or names: the reset goes through each field by name.
    [[maybe_unused]] auto& [textField,
                            iconTextField,
                            iconBitmapField,
                            badgeTextField,
                            tooltipTextField,
                            iconIndexField,
                            kindField,
                            iconFontRoleField,
                            textAlignmentField,
                            multilineField,
                            checkedField,
                            enabledField,
                            hasSwatchValueField,
                            swatchArgbField,
                            progressField,
                            badgeToneField] = cellData;
    cellData.text.clear(); // the strings keep their capacity
    cellData.iconText.clear();
    cellData.iconBitmap.reset();
    cellData.badgeText.clear();
    cellData.tooltipText.clear();
    cellData.iconIndex      = -1;
    cellData.kind           = GridCellKind::Text;
    cellData.iconFontRole   = FontRole::Small;
    cellData.textAlignment  = DWRITE_TEXT_ALIGNMENT_LEADING;
    cellData.multiline      = false;
    cellData.checked        = false;
    cellData.enabled        = true;
    cellData.hasSwatchValue = false;
    cellData.swatchArgb     = 0u;
    cellData.progress       = 0.0f;
    cellData.badgeTone      = AdornmentTone::Accent;
}

// W10.1: lends a Grid's scratch storage (Grid::_paintBodyItems) to one paint, so that a frame does not allocate it afresh. A
// use nested in another (a model callback that re-enters the Grid) finds it lent and takes storage of the loan's own. The
// storage is returned emptied, and only while the Grid lives: a callback may have destroyed it.
template <typename Storage> class GridScratchLoan final
{
public:
    GridScratchLoan(Storage& member, bool& lent, const std::weak_ptr<int>& lifetime) noexcept : _lifetime(lifetime)
    {
        if (lent)
        {
            _storage = &_own.emplace();
            return;
        }
        lent     = true;
        _lent    = &lent;
        _storage = &member;
    }
    ~GridScratchLoan()
    {
        if (! _lent || _lifetime.expired())
            return;
        _storage->clear();
        *_lent = false;
    }
    GridScratchLoan(const GridScratchLoan&)            = delete;
    GridScratchLoan& operator=(const GridScratchLoan&) = delete;
    GridScratchLoan(GridScratchLoan&&)                 = delete;
    GridScratchLoan& operator=(GridScratchLoan&&)      = delete;
    [[nodiscard]] Storage& operator*() const noexcept
    {
        return *_storage;
    }

private:
    const std::weak_ptr<int>& _lifetime;
    std::optional<Storage> _own;
    Storage* _storage = nullptr;
    bool* _lent       = nullptr;
};

// W10.1 (review H1): the cell a paint or a pointer move hands the model's GetCellData lives on the caller's stack, never in
// the Grid: a model callback may destroy the Grid and still write the cell it was handed. Only the buffers of the Grid's
// scratch cell (Grid::_scratchCellData) are reused: swapped into the local cell at the start and, while the Grid lives,
// emptied and swapped back at the end (a swap of strings and a COM pointer allocates nothing). A use nested in another (a
// model callback that re-enters the Grid) finds the scratch cell empty and grows buffers of its own.
static_assert(std::is_nothrow_swappable_v<GridCellData>);
class GridCellDataLoan final
{
public:
    GridCellDataLoan(GridCellData& member, const uint32_t& releases, const std::weak_ptr<int>& lifetime) noexcept
        : _member(member),
          _releases(releases),
          _releasesAtStart(releases),
          _lifetime(lifetime)
    {
        std::swap(_cell, member);
    }
    ~GridCellDataLoan()
    {
        // A release during the use (the model's callback hid the Grid, removed it from its host or set another model) found the
        // scratch cell empty: the buffers the use grew are not given back to a Grid that has just let its buffers go.
        if (_lifetime.expired() || _releases != _releasesAtStart)
            return;
        ResetGridCellData(_cell); // keeps no model data: the text is cleared and the icon bitmap released
        std::swap(_cell, _member);
    }
    GridCellDataLoan(const GridCellDataLoan&)            = delete;
    GridCellDataLoan& operator=(const GridCellDataLoan&) = delete;
    GridCellDataLoan(GridCellDataLoan&&)                 = delete;
    GridCellDataLoan& operator=(GridCellDataLoan&&)      = delete;
    [[nodiscard]] GridCellData& operator*() noexcept
    {
        return _cell;
    }

private:
    GridCellData& _member;
    const uint32_t& _releases;
    const uint32_t _releasesAtStart;
    const std::weak_ptr<int>& _lifetime;
    GridCellData _cell;
};

[[nodiscard]] bool IsAnimatedCell(const GridCellData& cellData) noexcept
{
    if (cellData.kind == GridCellKind::Spinner)
    {
        return true;
    }

    return cellData.kind == GridCellKind::Marquee && cellData.progress <= 0.0f;
}

[[nodiscard]] std::wstring BuildGridCellCopyText(const GridCellData& cellData)
{
    std::wstring text;
    if (cellData.kind == GridCellKind::Checkbox)
    {
        text.assign(cellData.checked ? L"[x]" : L"[ ]");
        if (! cellData.text.empty())
        {
            text.push_back(L' ');
        }
    }

    if (! cellData.text.empty())
    {
        text.append(cellData.text);
    }
    else if (cellData.kind == GridCellKind::ColorSwatch && cellData.hasSwatchValue)
    {
        text.append(std::format(L"#{:08X}", cellData.swatchArgb));
    }
    else if (cellData.kind == GridCellKind::IconText && ! cellData.iconText.empty())
    {
        text.append(cellData.iconText);
    }

    if (! cellData.badgeText.empty())
    {
        if (! text.empty())
        {
            text.append(L" ");
        }
        text.push_back(L'[');
        text.append(cellData.badgeText);
        text.push_back(L']');
    }

    return text;
}

[[nodiscard]] double SanitizeNonNegative(double value) noexcept
{
    return (std::isfinite(value) && value > 0.0) ? value : 0.0;
}

[[nodiscard]] float ClampScroll(float value, float extent) noexcept
{
    if (! std::isfinite(value) || ! std::isfinite(extent) || extent <= 0.0f)
    {
        return 0.0f;
    }

    return std::clamp(value, 0.0f, extent);
}

[[nodiscard]] float SanitizeNonNegative(float value) noexcept
{
    return (std::isfinite(value) && value > 0.0f) ? value : 0.0f;
}

[[nodiscard]] D2D1_RECT_F NormalizeFiniteRect(const D2D1_RECT_F& rect) noexcept
{
    const float left   = std::isfinite(rect.left) ? rect.left : 0.0f;
    const float top    = std::isfinite(rect.top) ? rect.top : 0.0f;
    const float right  = std::isfinite(rect.right) ? std::max(left, rect.right) : left;
    const float bottom = std::isfinite(rect.bottom) ? std::max(top, rect.bottom) : top;
    return D2D1::RectF(left, top, right, bottom);
}

[[nodiscard]] D2D1_RECT_F ClipRectToRect(const D2D1_RECT_F& rect, const D2D1_RECT_F& clip) noexcept
{
    const D2D1_RECT_F normalizedRect = NormalizeFiniteRect(rect);
    const D2D1_RECT_F normalizedClip = NormalizeFiniteRect(clip);
    return NormalizeFiniteRect(D2D1::RectF(std::max(normalizedRect.left, normalizedClip.left),
                                           std::max(normalizedRect.top, normalizedClip.top),
                                           std::min(normalizedRect.right, normalizedClip.right),
                                           std::min(normalizedRect.bottom, normalizedClip.bottom)));
}

[[nodiscard]] float ResolveDensityScaledMetricDip(float baseDip, float minimumDip, Density density) noexcept
{
    const float scale = density == Density::Compact ? 0.82f : 1.0f;
    return std::max(minimumDip, baseDip * scale);
}

[[nodiscard]] bool IsNonEmptyRect(const D2D1_RECT_F& rect) noexcept
{
    return rect.right > rect.left && rect.bottom > rect.top;
}

// W10.3: a want held while the list moves fast is sent once it has rested this long. The placeholders' grace and pulse are
// shared with the Tree (DxUi.Internal.h, kPlaceholderGraceMs and PlaceholderPulseOpacity).
constexpr uint64_t kRowWantRestMs = 50u;

// What one paint learns of an availability model's rows: the run it was last told, the view, and the pending rows painted.
struct RowAvailabilityPaint final
{
    uint64_t nowMs      = 0u;
    bool showBars       = false;
    bool paintedPending = false;
    bool paintedWaiting = false; // a Pending row was painted: the episode's concern (a Failed row waits for nothing)
    size_t firstViewRow = SIZE_MAX;
    size_t lastViewRow  = 0u;
    size_t runFirst     = 0u;
    ModelRowRun run{};
    size_t pendingLow  = SIZE_MAX;
    size_t pendingHigh = 0u;
};

// The state of rows asked in ascending order by one GetRowRun per run of rows sharing a state (never one per row).
struct RowRunCursor final
{
    IGridRowAvailability* availability = nullptr;
    size_t lastRow                     = 0u; // the run is asked no further than this row
    size_t runFirst                    = 0u;
    ModelRowRun run{};

    [[nodiscard]] bool IsPending(size_t row)
    {
        if (row < runFirst || row - runFirst >= run.count)
        {
            const size_t maxCount = lastRow >= row ? lastRow - row + 1u : 1u;
            ++Detail::Work().lists.gridRowRuns;
            run       = availability->GetRowRun(row, maxCount);
            run.count = std::clamp(run.count, size_t{1u}, maxCount);
            runFirst  = row;
        }
        return run.state != ModelRowState::Ready;
    }
};

// The width of a cell's placeholder bar, 40 to 85 % of its content in eight steps, by a hash of the row id and the column:
// the same row always draws the same bars, and a column of them reads as ragged text rather than a striped fill.
[[nodiscard]] float PlaceholderWidthFraction(uint64_t rowId, size_t columnIndex) noexcept
{
    uint64_t hash = (rowId * 0x9E37'79B9'7F4A'7C15ull) ^ ((static_cast<uint64_t>(columnIndex) + 1u) * 0xC2B2'AE3D'27D4'EB4Full);
    hash ^= hash >> 31u;
    hash *= 0xBF58'476D'1CE4'E5B9ull;
    hash ^= hash >> 29u;
    return 0.40f + 0.45f * static_cast<float>(hash & 7u) / 7.0f;
}

struct GridResolvedRowVisuals final
{
    D2D1_COLOR_F fill  = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F text  = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F focus = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    bool showFocus     = false;
    bool usesRainbow   = false;
    bool roundedFill   = false;
    bool showSeparator = true;
};

// The focused (current) row owns the focus ring, selected or not, by the rule Tree shares (ResolveRowFocusVisuals).
void ResolveGridRowFocus(const ThemePalette& theme, bool selected, bool current, bool focused, bool keyboardFocused, GridResolvedRowVisuals& visuals) noexcept
{
    const RowFocusVisuals focus = ResolveRowFocusVisuals(theme, visuals.fill, selected, current, focused, keyboardFocused);
    visuals.focus               = focus.color;
    visuals.showFocus           = focus.shown;
}

// W5.4: a Grid's selection looks land at once (no fade) where color changes land (Detail::ColorChangesLand) and in
// rainbow mode (a rainbow row's text follows its fill), as the Tree's.
[[nodiscard]] bool SelectionLooksLand(const ThemePalette& theme) noexcept
{
    return Detail::ColorChangesLand(theme) || theme.rainbowMode;
}

struct GridResolvedCellVisuals final
{
    std::optional<GridCheckboxVisualStyle> checkbox;
    std::optional<GridSwatchVisualStyle> swatch;
    std::optional<GridBadgeVisualStyle> badge;
};

[[nodiscard]] GridResolvedRowVisuals ResolveGridRowVisuals(
    const ThemePalette& theme, const GridRowStyle& rowStyle, size_t rowIndex, bool selected, bool focused, bool hovered, GridVisualMode visualMode) noexcept
{
    GridResolvedRowVisuals visuals{};
    visuals.text = theme.text;

    if (visualMode == GridVisualMode::FolderView)
    {
        visuals.roundedFill   = true;
        visuals.showSeparator = false;

        switch (rowStyle.tone)
        {
            case GridRowTone::Info:
                visuals.fill = theme.infoFill;
                visuals.text = theme.infoText;
                break;
            case GridRowTone::Warning:
                visuals.fill = theme.warningFill;
                visuals.text = theme.warningText;
                break;
            case GridRowTone::Error:
                visuals.fill = theme.errorFill;
                visuals.text = theme.errorText;
                break;
            case GridRowTone::None: break;
        }

        const bool allowSelectionRainbow =
            theme.rainbowMode && ! theme.highContrast && selected && (rowStyle.folderViewRainbowHash32.has_value() || ! rowStyle.rainbowSeed.empty());
        if (allowSelectionRainbow)
        {
            visuals.usesRainbow = true;
            visuals.fill   = rowStyle.folderViewRainbowHash32.has_value() ? RainbowFolderViewSelectionTint(rowStyle.folderViewRainbowHash32.value(), theme.dark)
                                                                          : RainbowMenuSelectionTint(rowStyle.rainbowSeed, theme.dark);
            visuals.fill.a = focused ? std::clamp(theme.selectionFill.a, 0.0f, 1.0f) : std::clamp(theme.selectionInactiveFill.a, 0.0f, 1.0f);
            visuals.text   = ChooseContrastingTextColor(CompositeOverBackground(visuals.fill, theme.surfaceBackground));
        }
        else if (selected)
        {
            visuals.fill = focused ? theme.selectionFill : theme.selectionInactiveFill;
            visuals.text = focused ? theme.selectionText : ResolveInactiveSelectionTextColor(theme, theme.selectionText, theme.surfaceBackground);
        }
        else if (visuals.fill.a <= 0.0f && hovered)
        {
            visuals.fill = theme.hoverFill;
        }

        return visuals;
    }

    const D2D1_COLOR_F baseFill = ((rowIndex % 2u) == 0u) ? theme.surfaceBackground : BlendColor(theme.surfaceBackground, theme.windowBackground, 0.42f);
    visuals.fill                = baseFill;

    const bool allowRainbow = theme.rainbowMode && ! theme.highContrast && ! rowStyle.rainbowSeed.empty();
    if (allowRainbow)
    {
        visuals.usesRainbow            = true;
        const D2D1_COLOR_F rainbowFill = RainbowTint(rowStyle.rainbowSeed, theme.dark);
        if (selected)
        {
            visuals.fill = focused ? rainbowFill : BlendColor(baseFill, rainbowFill, theme.dark ? 0.58f : 0.44f);
        }
        else
        {
            const float tintAmount = ((rowIndex % 2u) == 0u) ? (theme.dark ? 0.32f : 0.20f) : (theme.dark ? 0.54f : 0.34f);
            visuals.fill           = BlendColor(baseFill, rainbowFill, tintAmount);
        }
        visuals.text = ChooseContrastingTextColor(visuals.fill);
    }
    else
    {
        switch (rowStyle.tone)
        {
            case GridRowTone::Info:
                visuals.fill = theme.infoFill;
                visuals.text = theme.infoText;
                break;
            case GridRowTone::Warning:
                visuals.fill = theme.warningFill;
                visuals.text = theme.warningText;
                break;
            case GridRowTone::Error:
                visuals.fill = theme.errorFill;
                visuals.text = theme.errorText;
                break;
            case GridRowTone::None: break;
        }

        if (selected)
        {
            visuals.fill = focused ? theme.selectionFill : theme.selectionInactiveFill;
            visuals.text = focused ? theme.selectionText : ResolveInactiveSelectionTextColor(theme, theme.selectionText, theme.surfaceBackground);
        }
    }

    if (! selected && hovered)
    {
        visuals.fill = BlendColor(visuals.fill, theme.hoverFill, 0.55f);
        if (visuals.usesRainbow)
        {
            visuals.text = ChooseContrastingTextColor(visuals.fill);
        }
    }

    return visuals;
}

// Spinner and marquee cells draw their own single-line captions. Every other
// multiline cell is painted, and its tooltip decided, by the clamped layout.
[[nodiscard]] bool UsesMultilineCellText(const GridCellData& cellData) noexcept
{
    return cellData.multiline && cellData.kind != GridCellKind::Spinner && cellData.kind != GridCellKind::Marquee;
}

// Every character DirectWrite breaks a line on: CR, LF, NEL, VT, FF, LS and PS.
[[nodiscard]] bool IsCellTextLineBreak(wchar_t ch) noexcept
{
    return ch == L'\r' || ch == L'\n' || ch == L'\x85' || ch == L'\v' || ch == L'\f' || ch == L'\u2028' || ch == L'\u2029';
}

// The Basic Multilingual Plane's default-ignorable characters (Unicode's Default_Ignorable_Code_Point): soft hyphen,
// combining grapheme joiner, Arabic letter mark, Hangul fillers, Khmer inherent vowels, Mongolian variation selectors,
// zero-width space and joiners, directional marks, embeddings and isolates, word joiner and invisible operators,
// variation selectors and the byte order mark. They paint nothing.
[[nodiscard]] bool IsDefaultIgnorableText(wchar_t ch) noexcept
{
    return ch == L'\xAD' || ch == L'\x34F' || ch == L'\x61C' || (ch >= L'\x115F' && ch <= L'\x1160') || (ch >= L'\x17B4' && ch <= L'\x17B5') ||
           (ch >= L'\x180B' && ch <= L'\x180F') || (ch >= L'\x200B' && ch <= L'\x200F') || (ch >= L'\x202A' && ch <= L'\x202E') ||
           (ch >= L'\x2060' && ch <= L'\x206F') || ch == L'\x3164' || (ch >= L'\xFE00' && ch <= L'\xFE0F') || ch == L'\xFEFF' || ch == L'\xFFA0' ||
           (ch >= L'\xFFF0' && ch <= L'\xFFF8');
}

// Blank for the trailing-line trim: white space other than a line break, and characters that paint nothing.
[[nodiscard]] bool IsCellTextBlank(wchar_t ch) noexcept
{
    if (ch == L' ' || ch == L'\t')
        return true;
    if (ch < L'\x80' || IsCellTextLineBreak(ch))
        return false;
    if (IsDefaultIgnorableText(ch))
        return true;
    WORD type = 0;
    return GetStringTypeW(CT_CTYPE1, &ch, 1, &type) != FALSE && (type & C1_SPACE) != 0u;
}

// Trailing line breaks, and blank lines after them, only add empty DirectWrite
// lines. They are neither omitted content nor part of the vertically centred
// text. Blanks ending the last real line stay: the marker logic handles them.
[[nodiscard]] size_t FindCellTextContentEnd(std::wstring_view text) noexcept
{
    size_t end = text.size();
    for (;;)
    {
        size_t lineStart = end;
        while (lineStart > 0u && IsCellTextBlank(text[lineStart - 1u]))
        {
            --lineStart;
        }
        if (lineStart == 0u || ! IsCellTextLineBreak(text[lineStart - 1u]))
        {
            return lineStart == 0u ? 0u : end;
        }
        end = lineStart - 1u;
    }
}

// How text continues at index: 0 at no line break, 1 at a line break, 2 at a CR LF pair. The shaping loop reads the
// break that ends a prefix and, for a CR, whether an LF pairs with it, so a prefix entry records both.
[[nodiscard]] uint8_t CellTextBreakShapeAt(std::wstring_view text, size_t index) noexcept
{
    if (index >= text.size() || ! IsCellTextLineBreak(text[index]))
        return 0u;
    return text[index] == L'\r' && index + 1u < text.size() && text[index + 1u] == L'\n' ? 2u : 1u;
}

// Whether a unit can belong to right-to-left or explicitly directed text: Hebrew, Arabic and the other right-to-left
// scripts (their supplementary-plane blocks too, seen here by their high surrogates), their presentation forms, and
// the directional marks and controls. Only such text lets later text in a line reorder what shows before it.
[[nodiscard]] bool MayReorderCellText(wchar_t ch) noexcept
{
    return (ch >= L'\x0590' && ch <= L'\x08FF') || (ch >= L'\xFB1D' && ch <= L'\xFDFF') || (ch >= L'\xFE70' && ch <= L'\xFEFE') || ch == L'\x200E' ||
           ch == L'\x200F' || (ch >= L'\x202A' && ch <= L'\x202E') || (ch >= L'\x2066' && ch <= L'\x2069') || (ch >= L'\xD802' && ch <= L'\xD803') ||
           (ch >= L'\xD83A' && ch <= L'\xD83B');
}

// Multiline cell layouts: tables of kCellTextLayoutInitialEntries growing to kCellTextLayoutMaxEntries while the
// values of the current and the previous paint overflow a set (see DxUi.Internal.h). An entry keeps at most
// kMaxRetainedCellTextUnits units of key text; a layout that needs more (a whole long right-to-left line) is built per
// use.
constexpr size_t kCellTextLayoutInitialEntries = 32u;
constexpr size_t kCellTextLayoutMaxEntries     = 16384u;
constexpr size_t kMaxRetainedCellTextUnits     = 4096u;

// The ceiling of the layout tables: kCellTextLayoutMaxEntries unless a test lowered it (Grid::DebugSetTextLayoutEntryLimit).
[[nodiscard]] size_t ResolveCellTextLayoutEntryLimit(size_t debugLimit) noexcept
{
    return debugLimit != 0u ? debugLimit : kCellTextLayoutMaxEntries;
}

// Cell boxes come from scrolled coordinates, so boxes of one size differ in their last float bits from row to row. A
// key rounds them to 1/64 DIP, so such cells share one entry: its layout keeps the exact box of the cell that built it,
// and the others differ from it by far less than a pixel.
[[nodiscard]] float RoundCellTextKeyDip(float value) noexcept
{
    return std::round(value * 64.0f) / 64.0f;
}

enum class CellTextDirection : uint8_t
{
    None,
    LeftToRight,
    RightToLeft,
};

// A supplementary-plane character's direction: the right-to-left blocks (U+10800 to U+10FFF: Phoenician, Kharoshthi,
// Avestan and the like; U+1E800 to U+1EFFF: Mende Kikakui, Adlam, the Arabic mathematical letters) read right to left;
// the emoji and symbol blocks, tags and variation selectors have no direction; the rest (historic scripts, CJK
// extensions, mathematical letters) read left to right.
[[nodiscard]] CellTextDirection ClassifySupplementaryDirection(char32_t codePoint) noexcept
{
    if ((codePoint >= 0x10800u && codePoint <= 0x10FFFu) || (codePoint >= 0x1E800u && codePoint <= 0x1EFFFu))
        return CellTextDirection::RightToLeft;
    if ((codePoint >= 0x1F000u && codePoint <= 0x1FBFFu) || (codePoint >= 0xE0000u && codePoint <= 0xE01EFu))
        return CellTextDirection::None;
    return CellTextDirection::LeftToRight;
}

// U+200E LEFT-TO-RIGHT MARK or U+200F RIGHT-TO-LEFT MARK when the text's last strong character runs against the
// paragraph direction. A trailing U+2026 ellipsis has no direction of its own and would otherwise take the paragraph's, landing
// before the start of right-to-left text in a left-to-right cell (and the reverse); after the mark it takes the
// direction of the text it ends. A surrogate pair is read as its character, so an emoji ending the text is passed over.
[[nodiscard]] std::optional<wchar_t> ResolveOmissionMarkDirection(std::wstring_view text, DWRITE_READING_DIRECTION paragraphDirection) noexcept
{
    size_t index = text.size();
    while (index > 0u)
    {
        const wchar_t unit          = text[--index];
        CellTextDirection direction = CellTextDirection::None;
        if (IS_LOW_SURROGATE(unit) && index > 0u && IS_HIGH_SURROGATE(text[index - 1u]))
        {
            const char32_t high = text[--index];
            direction           = ClassifySupplementaryDirection(0x10000u + ((high - 0xD800u) << 10u) + (static_cast<char32_t>(unit) - 0xDC00u));
        }
        else if (! IS_HIGH_SURROGATE(unit) && ! IS_LOW_SURROGATE(unit))
        {
            WORD type = 0;
            if (! GetStringTypeW(CT_CTYPE2, &unit, 1, &type))
                return std::nullopt;
            direction = type == C2_LEFTTORIGHT   ? CellTextDirection::LeftToRight
                        : type == C2_RIGHTTOLEFT ? CellTextDirection::RightToLeft
                                                 : CellTextDirection::None;
        }
        if (direction == CellTextDirection::LeftToRight)
            return paragraphDirection == DWRITE_READING_DIRECTION_RIGHT_TO_LEFT ? std::optional<wchar_t>(L'\x200E') : std::nullopt;
        if (direction == CellTextDirection::RightToLeft)
            return paragraphDirection == DWRITE_READING_DIRECTION_LEFT_TO_RIGHT ? std::optional<wchar_t>(L'\x200F') : std::nullopt;
    }
    return std::nullopt;
}

[[nodiscard]] GridResolvedCellVisuals ResolveGridCellVisuals(
    const ThemePalette& theme, const GridResolvedRowVisuals& rowVisuals, bool selected, bool hovered, const GridCellData& cellData) noexcept
{
    GridResolvedCellVisuals visuals{};
    if (cellData.kind == GridCellKind::Checkbox)
    {
        visuals.checkbox = ResolveGridCheckboxVisualStyle(theme, rowVisuals.fill, rowVisuals.text, cellData.enabled, hovered, selected, cellData.checked);
    }

    if (cellData.kind == GridCellKind::ColorSwatch)
    {
        visuals.swatch = ResolveGridSwatchVisualStyle(theme, rowVisuals.fill, rowVisuals.text, selected, cellData);
    }

    if (! cellData.badgeText.empty())
    {
        visuals.badge = ResolveGridBadgeVisualStyle(theme, rowVisuals.fill, rowVisuals.text, selected, cellData.badgeTone);
    }

    return visuals;
}

// The spinner's step at a loop phase in [0, 1), and its glyph.
[[nodiscard]] uint64_t SpinnerStepForPhase(float phase) noexcept
{
    const float steps = std::floor(std::clamp(phase, 0.0f, 1.0f) * static_cast<float>(kSpinnerStepsPerLoop) + kSpinnerStepPhaseEpsilon);
    return static_cast<uint64_t>(steps) % kSpinnerStepsPerLoop;
}

[[nodiscard]] std::wstring_view SpinnerFrameForPhase(float phase) noexcept
{
    return kSpinnerFrames[SpinnerStepForPhase(phase) % std::size(kSpinnerFrames)];
}

[[nodiscard]] D2D1_RECT_F ComputeProgressFillRect(const D2D1_RECT_F& trackRect, float progress) noexcept
{
    const float clampedProgress = std::clamp(progress, 0.0f, 1.0f);
    return D2D1::RectF(trackRect.left, trackRect.top, trackRect.left + ((trackRect.right - trackRect.left) * clampedProgress), trackRect.bottom);
}

[[nodiscard]] D2D1_RECT_F ComputeMarqueeFillRect(const D2D1_RECT_F& trackRect, float phase) noexcept
{
    const float widthDip      = std::max(0.0f, trackRect.right - trackRect.left);
    const float bandWidthDip  = std::max(12.0f, widthDip * kMarqueeBandFraction);
    const float cyclePosition = std::clamp(phase, 0.0f, 1.0f);
    const float travelDip     = widthDip + bandWidthDip;
    const float left          = trackRect.left - bandWidthDip + (travelDip * cyclePosition);
    return D2D1::RectF(left, trackRect.top, std::min(trackRect.right, left + bandWidthDip), trackRect.bottom);
}

// Data-path verification (Grid::DebugSetDataPathVerification): the thread's mode and the mismatches it found.
#if DXUI_ENABLE_DIAGNOSTICS
thread_local Grid::DataPathVerification g_dataPathVerification = Grid::DataPathVerification::Off;
thread_local uint64_t g_dataPathMismatches                     = 0u;
#endif

[[nodiscard]] bool VerifyingDataPaths() noexcept
{
#if DXUI_ENABLE_DIAGNOSTICS
    return g_dataPathVerification != Grid::DataPathVerification::Off;
#else
    return false;
#endif
}

// A cached answer differed from the uncached computation it replaces: a model changed its data without NotifyDataChanged, or the
// cache is wrong. Counted and logged; Fatal ends the process through the failure policy.
void ReportDataPathMismatch([[maybe_unused]] std::wstring_view what) noexcept
{
#if DXUI_ENABLE_DIAGNOSTICS
    ++g_dataPathMismatches;
    Debug::Error(L"Grid data-path verification: {}", what);
    if (g_dataPathVerification == Grid::DataPathVerification::Fatal)
    {
        Failure::FailContract(E_UNEXPECTED);
    }
#endif
}

// Every IGridModel::GetColumn call of the grid goes through here, so the work counters see it.
[[nodiscard]] GridColumnDesc QueryColumn(const IGridModel& model, size_t columnIndex)
{
    ++Detail::Work().lists.gridGetColumnCalls;
    return model.GetColumn(columnIndex);
}

[[nodiscard]] bool EqualColumnDesc(const GridColumnDesc& lhs, const GridColumnDesc& rhs) noexcept
{
    return lhs.id == rhs.id && lhs.title == rhs.title && lhs.widthDip == rhs.widthDip && lhs.minWidthDip == rhs.minWidthDip && lhs.kind == rhs.kind &&
           lhs.sortable == rhs.sortable && lhs.multiline == rhs.multiline && lhs.textAlignment == rhs.textAlignment;
}

[[nodiscard]] bool EqualGroupDesc(const GridGroupDesc& lhs, const GridGroupDesc& rhs) noexcept
{
    return lhs.stableId == rhs.stableId && lhs.title == rhs.title && lhs.startRowIndex == rhs.startRowIndex && lhs.rowCount == rhs.rowCount &&
           lhs.collapsed == rhs.collapsed;
}

[[nodiscard]] std::vector<GridGroupDesc> CollectOrderedGroups(const IGridModel* model, const GridModelQueryGuard* guard = nullptr)
{
    std::vector<GridGroupDesc> groups;
    if (! model)
    {
        return groups;
    }
    ++Detail::Work().lists.gridCollectOrderedGroups;

    const size_t rowCount = model->GetRowCount();
    if (guard && ! guard->IsCurrent())
    {
        return groups;
    }
    const size_t groupCount = model->GetGroupCount();
    if (guard && ! guard->IsCurrent())
    {
        return groups;
    }
    if (rowCount == 0u || groupCount == 0u)
    {
        return groups;
    }

    groups.reserve(groupCount);
    for (size_t groupIndex = 0u; groupIndex < groupCount; ++groupIndex)
    {
        GridGroupDesc group = model->GetGroup(groupIndex);
        if (guard && ! guard->IsCurrent())
        {
            return {};
        }
        if (group.rowCount == 0u || group.startRowIndex >= rowCount)
        {
            continue;
        }

        group.rowCount = std::min(group.rowCount, rowCount - group.startRowIndex);
        groups.push_back(std::move(group));
    }

    std::ranges::sort(groups,
                      [](const GridGroupDesc& lhs, const GridGroupDesc& rhs) noexcept
    {
        if (lhs.startRowIndex != rhs.startRowIndex)
        {
            return lhs.startRowIndex < rhs.startRowIndex;
        }
        return lhs.stableId < rhs.stableId;
    });

    std::vector<GridGroupDesc> sanitized;
    sanitized.reserve(groups.size());
    size_t nextAvailableRow = 0u;
    for (auto group : groups)
    {
        const size_t groupEnd = group.startRowIndex + group.rowCount;
        if (groupEnd <= nextAvailableRow)
        {
            continue;
        }

        if (group.startRowIndex < nextAvailableRow)
        {
            group.rowCount -= (nextAvailableRow - group.startRowIndex);
            group.startRowIndex = nextAvailableRow;
        }

        if (group.rowCount == 0u)
        {
            continue;
        }

        nextAvailableRow = group.startRowIndex + group.rowCount;
        sanitized.push_back(std::move(group));
    }

    return sanitized;
}

[[nodiscard]] std::vector<size_t> CollectVisibleRowIndices(size_t rowCount, std::span<const GridGroupDesc> groups)
{
    std::vector<size_t> visibleRows;
    visibleRows.reserve(rowCount);

    size_t nextUngroupedRow = 0u;
    for (const GridGroupDesc& group : groups)
    {
        for (size_t rowIndex = nextUngroupedRow; rowIndex < group.startRowIndex; ++rowIndex)
        {
            visibleRows.push_back(rowIndex);
        }

        if (! group.collapsed)
        {
            const size_t groupEnd = group.startRowIndex + group.rowCount;
            for (size_t rowIndex = group.startRowIndex; rowIndex < groupEnd; ++rowIndex)
            {
                visibleRows.push_back(rowIndex);
            }
        }

        nextUngroupedRow = group.startRowIndex + group.rowCount;
    }

    for (size_t rowIndex = nextUngroupedRow; rowIndex < rowCount; ++rowIndex)
    {
        visibleRows.push_back(rowIndex);
    }

    return visibleRows;
}

[[nodiscard]] std::vector<uint64_t> CollectVisibleOrderedRowIds(const IGridModel* model,
                                                                std::span<const GridGroupDesc> groups,
                                                                const GridModelQueryGuard* guard = nullptr)
{
    std::vector<uint64_t> rowIds;
    if (! model)
    {
        return rowIds;
    }

    const size_t rowCount = model->GetRowCount();
    if (guard && ! guard->IsCurrent())
    {
        return {};
    }
    rowIds.reserve(rowCount);

    const auto appendRows = [&](size_t beginRow, size_t endRow)
    {
        for (size_t rowIndex = beginRow; rowIndex < endRow; ++rowIndex)
        {
            rowIds.push_back(model->GetStableRowId(rowIndex));
            if (guard && ! guard->IsCurrent())
            {
                rowIds.clear();
                return false;
            }
        }
        return true;
    };

    size_t nextUngroupedRow = 0u;
    for (const GridGroupDesc& group : groups)
    {
        if (! appendRows(nextUngroupedRow, group.startRowIndex))
        {
            return {};
        }

        const size_t groupEnd = group.startRowIndex + group.rowCount;
        if (! group.collapsed)
        {
            if (! appendRows(group.startRowIndex, groupEnd))
            {
                return {};
            }
        }

        nextUngroupedRow = groupEnd;
    }

    if (! appendRows(nextUngroupedRow, rowCount))
    {
        return {};
    }
    if (guard && ! guard->IsCurrent())
    {
        return {};
    }
    return rowIds;
}

[[nodiscard]] bool IsRowVisibleByGroupLayout(size_t rowIndex, std::span<const GridGroupDesc> groups) noexcept
{
    for (const GridGroupDesc& group : groups)
    {
        if (rowIndex < group.startRowIndex)
        {
            return true;
        }

        const size_t groupEnd = group.startRowIndex + group.rowCount;
        if (rowIndex < groupEnd)
        {
            return ! group.collapsed;
        }
    }

    return true;
}

// The visible rows of a group layout answered from its collapsed-row prefix, without listing them. Groups are sanitized
// (CollectOrderedGroups): ascending, disjoint, nonempty, inside the rows. A row's visible ordinal is its index less the rows
// of collapsed groups before it; ordinals map back to rows by a binary search over the groups. Each answer equals the one
// the listed visible rows (CollectVisibleRowIndices) give.
struct GroupLayoutView
{
    std::span<const GridGroupDesc> groups;
    std::span<const size_t> collapsedBefore; // groups.size() + 1 entries
    size_t rowCount = 0u;

    // Groups that start at or before the row: the group headers above it.
    [[nodiscard]] size_t GroupsAtOrBefore(size_t row) const noexcept
    {
        return static_cast<size_t>(std::ranges::upper_bound(groups, row, {}, &GridGroupDesc::startRowIndex) - groups.begin());
    }
    // Rows of collapsed groups before the row (CountCollapsedRowsBeforeRow).
    [[nodiscard]] size_t CollapsedBefore(size_t row) const noexcept
    {
        const size_t count = GroupsAtOrBefore(row);
        if (count == 0u)
        {
            return 0u;
        }
        const GridGroupDesc& group = groups[count - 1u];
        return collapsedBefore[count - 1u] + (group.collapsed ? (std::min)(group.rowCount, row - group.startRowIndex) : 0u);
    }
    // IsRowVisibleByGroupLayout.
    [[nodiscard]] bool IsVisible(size_t row) const noexcept
    {
        const size_t count = GroupsAtOrBefore(row);
        if (count == 0u)
        {
            return true;
        }
        const GridGroupDesc& group = groups[count - 1u];
        return row >= group.startRowIndex + group.rowCount || ! group.collapsed;
    }
    [[nodiscard]] bool IsVisibleRow(size_t row) const noexcept
    {
        return row < rowCount && IsVisible(row);
    }
    [[nodiscard]] size_t VisibleCount() const noexcept
    {
        return rowCount - collapsedBefore.back();
    }
    // Visible rows before the row: the ordinal of a visible row, and of the first visible row at or after a hidden one.
    [[nodiscard]] size_t VisibleBefore(size_t row) const noexcept
    {
        return row - CollapsedBefore(row);
    }
    // The visible row at an ordinal below VisibleCount().
    [[nodiscard]] size_t RowAtOrdinal(size_t ordinal) const noexcept
    {
        // Groups whose first row would have an ordinal at or below this one (those ordinals never decrease).
        size_t low  = 0u;
        size_t high = groups.size();
        while (low < high)
        {
            const size_t middle = low + ((high - low) / 2u);
            if (groups[middle].startRowIndex - collapsedBefore[middle] <= ordinal)
            {
                low = middle + 1u;
            }
            else
            {
                high = middle;
            }
        }
        if (low == 0u)
        {
            return ordinal;
        }
        const GridGroupDesc& group = groups[low - 1u];
        const size_t groupOrdinal  = group.startRowIndex - collapsedBefore[low - 1u];
        if (! group.collapsed && ordinal < groupOrdinal + group.rowCount)
        {
            return group.startRowIndex + (ordinal - groupOrdinal);
        }
        return ordinal + collapsedBefore[low - 1u] + (group.collapsed ? group.rowCount : 0u);
    }
    // The first visible row at or after the row, else the last visible row (FindNearestVisibleRow); nothing when no row is visible.
    [[nodiscard]] std::optional<size_t> NearestVisibleRow(size_t row) const noexcept
    {
        const size_t count = VisibleCount();
        if (count == 0u)
        {
            return std::nullopt;
        }
        const size_t ordinal = row < rowCount ? VisibleBefore(row) : count;
        return RowAtOrdinal((std::min)(ordinal, count - 1u));
    }
};

[[nodiscard]] bool EqualRowSelection(std::span<const uint64_t> lhs, std::span<const uint64_t> rhs) noexcept
{
    return lhs.size() == rhs.size() && std::equal(lhs.begin(), lhs.end(), rhs.begin());
}

[[nodiscard]] D2D1_COLOR_F WithOpacity(const D2D1_COLOR_F& color, float opacity) noexcept
{
    return D2D1::ColorF(color.r, color.g, color.b, std::clamp(opacity, 0.0f, 1.0f) * color.a);
}

void DrawSortGlyph(ControlHost& host, const D2D1_RECT_F& rect, SortDirection direction, const D2D1_COLOR_F& color, bool rightToLeft)
{
    if (direction == SortDirection::None)
    {
        return;
    }

    const D2D1_RECT_F glyphRect =
        rightToLeft ? D2D1::RectF(rect.left, rect.top, rect.left + 20.0f, rect.bottom) : D2D1::RectF(rect.right - 20.0f, rect.top, rect.right, rect.bottom);
    DrawChevronGlyph(host, glyphRect, direction == SortDirection::Ascending ? ChevronDirection::Up : ChevronDirection::Down, color);
}

void DrawGroupDisclosureGlyph(ControlHost& host, const D2D1_RECT_F& rect, bool collapsed, const D2D1_COLOR_F& color, bool rightToLeft)
{
    const D2D1_RECT_F glyphRect = rightToLeft ? D2D1::RectF(rect.right - 24.0f, rect.top, rect.right - 4.0f, rect.bottom)
                                              : D2D1::RectF(rect.left + 4.0f, rect.top, rect.left + 24.0f, rect.bottom);
    DrawDisclosureChevron(host, glyphRect, collapsed ? 0.0f : 1.0f, color, rightToLeft ? ChevronDirection::Left : ChevronDirection::Right);
}
} // namespace

// W10.1: a Grid's visible items on the list extents (src/Support/ListExtents.h). In item order: for each group the rows before
// it that no group holds, its header, then its rows unless it is collapsed; then the rows after the last group. The rows of a
// collapsed group are not in the list (no item, no memory). Every row has the row height and every header the group-header
// height, an exception of the list only when the two differ, so the list holds O(groups) bytes at most and none in the default
// look. The mapping between rows and items stays the Grid's: the collapsed-row prefix of its group layout.
struct Detail::GridRowExtents
{
    ListExtents list;
    std::span<const GridGroupDesc> groups;
    std::span<const size_t> collapsedBefore; // groups.size() + 1 entries; empty without groups
    std::unique_ptr<size_t[]> ownPrefix;     // the prefix of a list of groups that is not the cached layout
    size_t rowCount       = 0u;
    float rowHeightDip    = 0.0f;
    float headerHeightDip = 0.0f;
    bool valid            = false;

    GridRowExtents() noexcept                        = default;
    GridRowExtents(const GridRowExtents&)            = delete;
    GridRowExtents& operator=(const GridRowExtents&) = delete;
    GridRowExtents(GridRowExtents&&)                 = delete;
    GridRowExtents& operator=(GridRowExtents&&)      = delete;
    ~GridRowExtents()                                = default;

    [[nodiscard]] GroupLayoutView View() const noexcept
    {
        return GroupLayoutView{groups, collapsedBefore, rowCount};
    }
    // The item of a row: the visible rows and the group headers before it. A row of a collapsed group answers the item after
    // its group's header (the top its rows would start at), as the row offsets always did.
    [[nodiscard]] uint64_t ItemOfRow(size_t row) const noexcept
    {
        const GroupLayoutView view = View();
        return static_cast<uint64_t>(view.VisibleBefore(row)) + view.GroupsAtOrBefore(row);
    }
    [[nodiscard]] uint64_t HeaderItem(size_t group) const noexcept
    {
        return static_cast<uint64_t>(groups[group].startRowIndex - collapsedBefore[group]) + group;
    }
    // The group headers among the items before `item`.
    [[nodiscard]] size_t HeadersBefore(uint64_t item) const noexcept
    {
        size_t low  = 0u;
        size_t high = groups.size();
        while (low < high)
        {
            const size_t middle = low + ((high - low) / 2u);
            if (HeaderItem(middle) < item)
                low = middle + 1u;
            else
                high = middle;
        }
        return low;
    }
    // The rows among the items before `item`.
    [[nodiscard]] size_t RowsBefore(uint64_t item) const noexcept
    {
        return static_cast<size_t>(item - HeadersBefore(item));
    }

    void Build(std::span<const GridGroupDesc> layoutGroups, std::span<const size_t> prefix, size_t rows, float rowHeight, float headerHeight)
    {
        if (prefix.empty() && ! layoutGroups.empty())
        {
            ownPrefix        = std::make_unique<size_t[]>(layoutGroups.size() + 1u);
            size_t collapsed = 0u;
            for (size_t index = 0u; index < layoutGroups.size(); ++index)
            {
                ownPrefix[index] = collapsed;
                collapsed += layoutGroups[index].collapsed ? layoutGroups[index].rowCount : 0u;
            }
            ownPrefix[layoutGroups.size()] = collapsed;
            prefix                         = std::span<const size_t>(ownPrefix.get(), layoutGroups.size() + 1u);
        }
        groups                 = layoutGroups;
        collapsedBefore        = prefix;
        rowCount               = rows;
        rowHeightDip           = rowHeight;
        headerHeightDip        = headerHeight;
        const size_t collapsed = groups.empty() ? 0u : collapsedBefore.back();
        list                   = ListExtents(static_cast<uint64_t>(rowCount - (std::min)(rowCount, collapsed)) + groups.size(), static_cast<double>(rowHeight));
        if (headerHeight != rowHeight)
        {
            for (size_t group = 0u; group < groups.size(); ++group)
                list.SetExtent(HeaderItem(group), static_cast<double>(headerHeight)); // in item order: O(1) each
        }
        valid = true;
    }
};

void Detail::GridRowExtentsDeleter::operator()(GridRowExtents* extents) const noexcept
{
    delete extents;
}

bool IconTextUsesIconFont(std::wstring_view iconText) noexcept
{
    for (const wchar_t ch : iconText)
    {
        if (ch >= 0xE000 && ch <= 0xF8FF)
        {
            return true;
        }
    }

    return false;
}

FontRole ResolveIconTextFontRole(std::wstring_view iconText) noexcept
{
    return IconTextUsesIconFont(iconText) ? FontRole::Icon : FontRole::Small;
}

GridRowStyle IGridModel::GetRowStyle(size_t /*rowIndex*/) const
{
    return {};
}

size_t IGridModel::GetGroupCount() const noexcept
{
    return 0u;
}

GridGroupDesc IGridModel::GetGroup(size_t /*groupIndex*/) const
{
    return {};
}

uint64_t IGridModel::GetStableRowId(size_t rowIndex) const noexcept
{
    return static_cast<uint64_t>(rowIndex);
}

void IGridDelegate::OnGridSortRequested(const GridSortSpec& /*sortSpec*/)
{
}

void IGridDelegate::OnGridSelectionChanged(Grid& /*sender*/)
{
    OnGridSelectionChanged();
}

void IGridDelegate::OnGridSelectionChanged()
{
}

void IGridDelegate::OnGridFocusedRowChanged(Grid& /*sender*/, std::optional<uint64_t> /*rowId*/)
{
}

void IGridDelegate::OnGridCheckboxToggled(Grid& /*sender*/, size_t rowIndex, size_t columnIndex, bool checked)
{
    OnGridCheckboxToggled(rowIndex, columnIndex, checked);
}

void IGridDelegate::OnGridCheckboxToggled(size_t /*rowIndex*/, size_t /*columnIndex*/, bool /*checked*/)
{
}

void IGridDelegate::OnGridRowActivated(Grid& /*sender*/, size_t rowIndex)
{
    OnGridRowActivated(rowIndex);
}

void IGridDelegate::OnGridRowActivated(size_t /*rowIndex*/)
{
}

void IGridDelegate::OnGridContextMenu(Grid& /*sender*/, size_t rowIndex, POINT screenPoint)
{
    OnGridContextMenu(rowIndex, screenPoint);
}

void IGridDelegate::OnGridContextMenu(size_t /*rowIndex*/, POINT /*screenPoint*/)
{
}

void IGridDelegate::OnGridGroupToggled(Grid& /*sender*/, uint64_t groupStableId, bool collapsed)
{
    OnGridGroupToggled(groupStableId, collapsed);
}

void IGridDelegate::OnGridGroupToggled(uint64_t /*groupStableId*/, bool /*collapsed*/)
{
}

wil::com_ptr<ID2D1Bitmap1> IGridDelegate::GetGridIconBitmap(const Grid& /*sender*/,
                                                            int /*iconIndex*/,
                                                            float /*targetDipSize*/,
                                                            ID2D1DeviceContext* /*d2dContext*/)
{
    return nullptr;
}

namespace
{
// A selection of up to this many ids is answered by a scan of the ids in selection order, as it always was, a larger one by a binary
// search of the ascending copy. A scan costs about 0.1 ns an id whatever order the questions come in. At 256 to 1,500 ids a search
// costs 7 to 10 ns when a processor can predict the questions (it learns which way each comparison goes) and 40 to 50 ns when it
// cannot, as with the ids of the rows on screen asked of a selection of hashed ids. In that order the two meet at about 500 to 650
// ids on the machine of Measurements/GridSelection/2026-10-01, so up to 1,024 a search can lose to the scan this model replaced and
// above it never does, in either order. The scan pays for that margin: where the search is predicted it is 3 to 9 times cheaper at
// 500 to 1,000 ids, which a paint of two dozen rows does not see. A selection of thousands of ids, which is what made a paint
// slow, is searched.
constexpr size_t kScanIds = 1024u;

// The room of a buffer for more than this many ids is given back, not kept, when the ids that replace its contents need at most half
// of it (Clear, SetSingle, SetRange, and a PreserveOrdered that drops ids). A selection that large comes from Ctrl+A or a long
// Shift+click, and the click after it would leave a model of one id holding 16 bytes for each row of the list: 3.2 MB after Ctrl+A
// over 200,000 rows. Room that is more than half used is kept, so reuse wastes no more than it uses, as a vector's growth does.
// 4,096 ids are 32 KiB a buffer, the most that a model keeps for the next selection. Giving room back costs a free and getting it
// again an allocation: 0.1 to 0.2 ms and about 0.3 ms at 200,000 ids, a microsecond or two at 20,000, against the 0.4 to 11 ms
// that the Ctrl+A over 200,000 ids took to make the selection.
constexpr size_t kReleaseIds = 4096u;

// Sorts `ids` unless they already ascend, which they do when a model's stable ids grow with its row order.
void SortRowIds(std::vector<uint64_t>& ids)
{
    if (! std::ranges::is_sorted(ids))
    {
        std::ranges::sort(ids);
    }
}

// Whether `ids` has so much more room than `needed` ids that the room is given back instead of reused.
[[nodiscard]] bool IsRoomWasted(const std::vector<uint64_t>& ids, size_t needed) noexcept
{
    return ids.capacity() > kReleaseIds && needed <= ids.capacity() / 2u;
}

// Frees the room of `ids` when IsRoomWasted says so, by swapping it with an empty vector, which allocates nothing.
void GiveBackWastedRoom(std::vector<uint64_t>& ids, size_t needed) noexcept
{
    if (IsRoomWasted(ids, needed))
    {
        std::vector<uint64_t>().swap(ids);
    }
}

// A table of bits for the ids of a selection, 16 to 32 to an id (a power of two in all), in which an id's bit is the top bits of its
// product with the golden ratio. An id whose bit is clear is not selected, for certain; one whose bit is set may be, and one id in
// 16 to 32 that is not selected is let through. PreserveOrdered asks about every row of a model, and nearly every row of a long
// list is not selected: the table answers those with one load where a binary search of hashed ids mispredicts about every other
// comparison, and only the rows it lets through pay for the exact answer. The table lives for as long as PreserveOrdered runs.
class SelectedIdFilter
{
public:
    explicit SelectedIdFilter(std::span<const uint64_t> ids)
        : _bitCount(ComputeBitCount(ids.size())),
          _words(_bitCount / 64u, uint64_t{0}),
          _shift(64u - static_cast<unsigned>(std::countr_zero(_bitCount)))
    {
        for (const uint64_t id : ids)
        {
            const size_t bit = BitOf(id);
            _words[bit >> 6u] |= uint64_t{1} << (bit & 63u);
        }
    }

    [[nodiscard]] bool MayContain(uint64_t id) const noexcept
    {
        const size_t bit = BitOf(id);
        return ((_words[bit >> 6u] >> (bit & 63u)) & 1u) != 0u;
    }

private:
    [[nodiscard]] static size_t ComputeBitCount(size_t idCount) noexcept
    {
        // Keep both the 16-bits-per-id multiplication and bit_ceil within their representable range. The exact membership
        // check after this filter preserves correctness if an unrealistically large input reaches the saturation case.
        constexpr size_t largestPowerOfTwo = size_t{1} << (std::numeric_limits<size_t>::digits - 1u);
        const size_t requestedBitCount     = idCount > (largestPowerOfTwo / 16u) ? largestPowerOfTwo : (std::max)(size_t{64}, idCount * 16u);
        return std::bit_ceil(requestedBitCount);
    }

    [[nodiscard]] size_t BitOf(uint64_t id) const noexcept
    {
        return static_cast<size_t>((id * 0x9E3779B97F4A7C15ull) >> _shift);
    }

    size_t _bitCount;
    std::vector<uint64_t> _words;
    unsigned _shift;
};

// GridSelectionModel epochs: every change of any model's selection takes the next value, so two models with one epoch hold one
// selection. 0 is the empty selection's.
constinit std::atomic<uint64_t> g_lastSelectionEpoch{0u};

[[nodiscard]] uint64_t NextSelectionEpoch() noexcept
{
    return g_lastSelectionEpoch.fetch_add(1u, std::memory_order_relaxed) + 1u;
}
} // namespace

GridSelectionModel::GridSelectionModel(GridSelectionModel&& other) noexcept
    : _selectedRowIds(std::move(other._selectedRowIds)),
      _sortedRowIds(std::move(other._sortedRowIds)),
      _anchorRowId(std::exchange(other._anchorRowId, std::nullopt)),
      _epoch(std::exchange(other._epoch, 0u))
{
    other._selectedRowIds.clear();
    other._sortedRowIds.clear();
}

GridSelectionModel& GridSelectionModel::operator=(GridSelectionModel&& other) noexcept
{
    if (this != &other)
    {
        _selectedRowIds = std::move(other._selectedRowIds);
        _sortedRowIds   = std::move(other._sortedRowIds);
        _anchorRowId    = std::exchange(other._anchorRowId, std::nullopt);
        _epoch          = std::exchange(other._epoch, 0u);
        other._selectedRowIds.clear();
        other._sortedRowIds.clear();
    }
    return *this;
}

uint64_t GridSelectionModel::GetEpoch() const noexcept
{
    return _epoch;
}

// Every mutator below leaves _sortedRowIds holding exactly the ids of _selectedRowIds, ascending (and as many times as
// _selectedRowIds holds each), because IsSelected reads only the sorted copy of a selection above kScanIds ids. Each also leaves
// _epoch at 0 for an empty selection, as it was when the ordered ids did not change, and at NextSelectionEpoch() otherwise.
void GridSelectionModel::Clear() noexcept
{
    _selectedRowIds.clear();
    _sortedRowIds.clear();
    GiveBackWastedRoom(_selectedRowIds, 0u);
    GiveBackWastedRoom(_sortedRowIds, 0u);
    _anchorRowId.reset();
    _epoch = 0u;
}

void GridSelectionModel::SetSingle(uint64_t rowId) noexcept
{
    const uint64_t epoch   = _selectedRowIds.size() == 1u && _selectedRowIds.front() == rowId ? _epoch : NextSelectionEpoch();
    const bool replaceBoth = IsRoomWasted(_selectedRowIds, 1u) || IsRoomWasted(_sortedRowIds, 1u);
    if (! replaceBoth && _selectedRowIds.capacity() >= 1u && _sortedRowIds.capacity() >= 1u)
    {
        // A one-element assign reuses both buffers, and uint64_t assignment cannot throw.
        _selectedRowIds.assign(1u, rowId);
        _sortedRowIds.assign(1u, rowId);
        _anchorRowId = rowId;
        _epoch       = epoch;
        return;
    }

    std::vector<uint64_t> replacementSelected;
    std::vector<uint64_t> replacementSorted;
    try
    {
        Failure::Scope failureScope;
        if (replaceBoth || _selectedRowIds.capacity() == 0u)
        {
            replacementSelected.reserve(1u);
            replacementSelected.push_back(rowId);
        }
        if (replaceBoth || _sortedRowIds.capacity() == 0u)
        {
            replacementSorted.reserve(1u);
            replacementSorted.push_back(rowId);
        }
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::length_error&)
    {
        Failure::FailUnexpected();
    }

    if (replaceBoth || ! replacementSelected.empty())
    {
        _selectedRowIds.swap(replacementSelected);
    }
    else
    {
        _selectedRowIds.assign(1u, rowId);
    }
    if (replaceBoth || ! replacementSorted.empty())
    {
        _sortedRowIds.swap(replacementSorted);
    }
    else
    {
        _sortedRowIds.assign(1u, rowId);
    }
    _anchorRowId = rowId;
    _epoch       = epoch;
}

void GridSelectionModel::SetAnchor(std::optional<uint64_t> rowId) noexcept
{
    _anchorRowId = rowId;
}

void GridSelectionModel::Toggle(uint64_t rowId) noexcept
{
    const auto sortedIt = std::ranges::lower_bound(_sortedRowIds, rowId);
    if (sortedIt != _sortedRowIds.end() && *sortedIt == rowId)
    {
        // The first occurrence leaves the ordered ids and one occurrence the sorted ones, so an id held twice stays selected.
        _selectedRowIds.erase(std::ranges::find(_selectedRowIds, rowId));
        _sortedRowIds.erase(sortedIt);
        // The anchor records the last row touched, including a row this toggle removes.
        _anchorRowId = rowId;
        _epoch       = _selectedRowIds.empty() ? 0u : NextSelectionEpoch();
        return;
    }

    if (_selectedRowIds.size() == _selectedRowIds.max_size() || _sortedRowIds.size() == _sortedRowIds.max_size())
    {
        return;
    }
    const size_t requiredSize    = _selectedRowIds.size() + 1u;
    const auto geometricCapacity = [](const std::vector<uint64_t>& ids, size_t required) noexcept
    {
        const size_t maximum = ids.max_size();
        const size_t current = ids.capacity();
        const size_t growth  = (std::max)(size_t{1}, current / 2u);
        const size_t grown   = growth > maximum - current ? maximum : current + growth;
        return (std::max)(required, grown);
    };
    try
    {
        Failure::Scope failureScope;
        // Acquire all required room before either membership copy or its anchor changes. If the second reserve fails, the first
        // may have acquired extra capacity, but the observable selection and gesture anchor remain unchanged.
        if (_selectedRowIds.capacity() < requiredSize)
        {
            _selectedRowIds.reserve(geometricCapacity(_selectedRowIds, requiredSize));
        }
        if (_sortedRowIds.capacity() < requiredSize)
        {
            _sortedRowIds.reserve(geometricCapacity(_sortedRowIds, requiredSize));
        }
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::length_error&)
    {
        Failure::FailUnexpected();
    }

    // reserve may invalidate sortedIt; reacquire it only after both buffers are ready.
    const auto insertion = std::ranges::lower_bound(_sortedRowIds, rowId);
    _selectedRowIds.push_back(rowId);
    _sortedRowIds.insert(insertion, rowId);
    _anchorRowId = rowId;
    _epoch       = NextSelectionEpoch();
}

void GridSelectionModel::SetRange(const std::vector<uint64_t>& orderedRowIds, uint64_t anchorRowId, uint64_t currentRowId)
{
    const auto anchorIt  = std::ranges::find(orderedRowIds, anchorRowId);
    const auto currentIt = std::ranges::find(orderedRowIds, currentRowId);
    if (anchorIt == orderedRowIds.end() || currentIt == orderedRowIds.end())
    {
        SetSingle(currentRowId);
        return;
    }

    const auto [first, last] = std::minmax(anchorIt, currentIt);
    const size_t count       = static_cast<size_t>(last - first) + 1u;
    const uint64_t epoch     = std::equal(first, last + 1, _selectedRowIds.begin(), _selectedRowIds.end()) ? _epoch : NextSelectionEpoch();
    if (IsRoomWasted(_selectedRowIds, count) || IsRoomWasted(_sortedRowIds, count))
    {
        // A selection much smaller than the one that left its room behind gets room of its own. Both copies are made beside the
        // old ones and swapped in, so a failed allocation leaves the selection as it was, and the old room is freed with the
        // vectors that took it.
        std::vector<uint64_t> ordered(first, last + 1);
        std::vector<uint64_t> sorted(ordered);
        SortRowIds(sorted);
        _selectedRowIds.swap(ordered);
        _sortedRowIds.swap(sorted);
        _anchorRowId = anchorRowId;
        _epoch       = epoch;
        return;
    }

    // Both copies get their room before either changes, so a failed allocation leaves the selection as it was.
    _selectedRowIds.reserve(count);
    _sortedRowIds.reserve(count);
    _selectedRowIds.assign(first, last + 1);
    _sortedRowIds.assign(first, last + 1);
    SortRowIds(_sortedRowIds);
    _anchorRowId = anchorRowId;
    _epoch       = epoch;
}

void GridSelectionModel::AssignInOrder(std::span<const uint64_t> visibleRowIds, std::span<const uint64_t> requestedRowIds, std::optional<uint64_t> anchor)
{
    // Stage both membership representations before publication. The requested ids ascending, each taken at most once, behind a
    // table of bits that rules out most visible ids with one load (SelectedIdFilter), answer membership as a hash set did without
    // a node per id; fixed-width radix sorting avoids inserting each requested id into the middle of the sorted vector on a
    // large reverse-order selection.
    std::vector<uint64_t> requested(requestedRowIds.begin(), requestedRowIds.end());
    SortRowIds(requested);
    requested.erase(std::ranges::unique(requested).begin(), requested.end());
    std::vector<uint8_t> taken(requested.size(), uint8_t{0u});
    const SelectedIdFilter filter(requested);
    std::vector<uint64_t> ordered;
    ordered.reserve((std::min)(visibleRowIds.size(), requestedRowIds.size()));
    for (const uint64_t id : visibleRowIds)
    {
        if (! filter.MayContain(id))
            continue;
        const auto found = std::ranges::lower_bound(requested, id);
        if (found == requested.end() || *found != id)
            continue;
        uint8_t& once = taken[static_cast<size_t>(found - requested.begin())];
        if (once == 0u)
        {
            once = 1u;
            ordered.push_back(id);
        }
    }
#if DXUI_ENABLE_DIAGNOSTICS
    if (VerifyingDataPaths())
    {
        // The hash-set membership this replaced.
        std::unordered_set<uint64_t> legacyRequested(requestedRowIds.begin(), requestedRowIds.end());
        std::vector<uint64_t> legacy;
        for (const uint64_t id : visibleRowIds)
            if (legacyRequested.erase(id) != 0u)
                legacy.push_back(id);
        if (legacy != ordered)
            ReportDataPathMismatch(L"AssignInOrder membership differs from the hash set's");
    }
#endif
    const uint64_t epoch = ordered.empty() ? 0u : (ordered == _selectedRowIds ? _epoch : NextSelectionEpoch());
    std::vector<uint64_t> sorted(ordered);
    if (! std::ranges::is_sorted(sorted))
    {
        std::vector<uint64_t> scratch(sorted.size());
        for (unsigned shift = 0u; shift < 64u; shift += 8u)
        {
            std::array<size_t, 256u> offsets{};
            for (const uint64_t id : sorted)
                ++offsets[static_cast<unsigned>((id >> shift) & 0xffu)];
            size_t position{};
            for (auto& count : offsets)
            {
                const size_t next = position + count;
                count             = position;
                position          = next;
            }
            for (const uint64_t id : sorted)
                scratch[offsets[static_cast<unsigned>((id >> shift) & 0xffu)]++] = id;
            sorted.swap(scratch);
        }
    }
    _selectedRowIds.swap(ordered);
    _sortedRowIds.swap(sorted);
    _anchorRowId = anchor;
    _epoch       = epoch;
}

void GridSelectionModel::PreserveOrdered(const std::vector<uint64_t>& orderedRowIds)
{
    if (_selectedRowIds.empty())
    {
        if (_anchorRowId && std::ranges::find(orderedRowIds, *_anchorRowId) == orderedRowIds.end())
        {
            _anchorRowId.reset();
        }
        return;
    }

    // What stays is each occurrence in orderedRowIds of an id that is selected now, in that order. It is built beside the current
    // ids and moved in at the end, so a failed allocation leaves the selection as it was.
    std::vector<uint64_t> kept;
    kept.reserve((std::min)(orderedRowIds.size(), _selectedRowIds.size()));
    // One question for every row of the model. A scan of kScanIds ids would cost each row up to a hundred times a search, and the
    // search mispredicts about every other comparison over ids in no order, so the filter answers the rows that are not selected, and
    // the search the others, which keeps the cost of a long list at about that of reading it.
    const SelectedIdFilter filter(_sortedRowIds);
    for (const uint64_t rowId : orderedRowIds)
    {
        if (filter.MayContain(rowId) && std::ranges::binary_search(_sortedRowIds, rowId))
        {
            kept.push_back(rowId);
        }
    }
    if (kept == _selectedRowIds)
    {
        // Selection membership usually remains unchanged. A deselected Ctrl gesture can leave its anchor outside selection,
        // but the anchor must still correspond to a visible row.
        if (_anchorRowId && std::ranges::find(orderedRowIds, _anchorRowId.value()) == orderedRowIds.end())
        {
            _anchorRowId.reset();
        }
        return;
    }
    if (IsRoomWasted(kept, kept.size()))
    {
        // What was reserved for a selection that shrank much further than that is not kept.
        kept.shrink_to_fit();
    }
    std::vector<uint64_t> keptSorted(kept);
    SortRowIds(keptSorted);

    if (_anchorRowId && std::ranges::find(orderedRowIds, _anchorRowId.value()) == orderedRowIds.end())
    {
        _anchorRowId.reset();
    }
    _selectedRowIds = std::move(kept);
    _sortedRowIds   = std::move(keptSorted);
    _epoch          = _selectedRowIds.empty() ? 0u : NextSelectionEpoch();
}

bool GridSelectionModel::IsSelected(uint64_t rowId) const noexcept
{
    if (_selectedRowIds.size() <= kScanIds)
    {
        return std::ranges::find(_selectedRowIds, rowId) != _selectedRowIds.end();
    }
    return std::ranges::binary_search(_sortedRowIds, rowId);
}

std::optional<uint64_t> GridSelectionModel::GetAnchor() const noexcept
{
    return _anchorRowId;
}

size_t GridSelectionModel::GetCount() const noexcept
{
    return _selectedRowIds.size();
}

std::span<const uint64_t> GridSelectionModel::GetOrderedSelection() const noexcept
{
    return _selectedRowIds;
}

#if DXUI_ENABLE_DIAGNOSTICS
GridSelectionBufferDebugState GridSelectionModel::DebugGetBuffers() const noexcept
{
    return {_selectedRowIds.capacity(), _sortedRowIds.capacity()};
}
#endif

Grid::Grid()
{
    ControlModelQueryAccess::SetAccessibilityKind(*this, Detail::AccessibilityControlKind::Grid);
    SetFocusable(true);
}

void Grid::SetModel(IGridModel* model) noexcept
{
    const Failure::Scope outerFailureScope;
    const auto invalidateGeometry = ControlModelQueryAccess::InvalidateGeometry(*this);
    ++_modelBindingRevision;
    if (_modelBindingRevision == 0u)
        ++_modelBindingRevision;
    ++_modelAssignment;
    if (_modelAssignment == 0u)
        ++_modelAssignment;
    // Non-owning pointer assignment. Caller responsible for model lifetime.
    ++_modelRevision;
    // The assignment is unconditional: the caller may retire the previous borrowed model as soon as this returns.
    _model = model;
    // W10.3: the model's row availability, found once here; nothing asks for it per paint. The old model's want is dropped
    // unsent: the caller may retire that model as soon as this returns.
    // The block of asynchronous-row state exists for a model that is an availability, kept on every assignment of one; a
    // pending-state or failed-state text keeps it for a model that is not.
    IGridRowAvailability* const availability = dynamic_cast<IGridRowAvailability*>(model);
    if (availability && ! _rowState)
    {
        try
        {
            Failure::Scope failureScope;
            _rowState = std::make_unique<RowAvailabilityState>();
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
    }
    else if (! availability && _rowState && _rowState->pendingStateText.empty() && _rowState->failedStateText.empty())
        _rowState.reset();
    if (_rowState)
    {
        _rowState->availability  = availability;
        _rowState->ownerThreadId = availability ? GetCurrentThreadId() : 0u;
        _rowState->want          = {};
        _rowState->deferredWant  = {};
        _rowState->episode       = PendingEpisode::None;
        _rowState->pulseDueMs    = 0u;
        _rowState->placeholderRowRects.clear();
    }
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    ReleaseDataCaches(); // The old model's groups and columns.
    std::optional<SelectionSnapshot> previousSelection;
    bool selectionSnapshotAvailable = true;
    try
    {
        Failure::Scope failureScope;
        previousSelection.emplace(CaptureSelection());
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
    const std::optional<uint64_t> previousFocus = _currentRowId;
    ReleaseCellTextResources(); // Also returns tables the old model grew.
    GridModelQueryGuard guard(*this, lifetime, model);
    _animatedVisibleCells.reset();
    _columnIds.clear();
    _columnWidths.clear();
    _columnDisplayOrder.clear();
    _columnDisplayIndexByModel.clear();
    _hoveredRow.reset();
    _hoveredColumn.reset();
    // A landing asks the host for the tick that frees the motion block, and the application may destroy the Grid there.
    LandHoverFills(nullptr, false); // W5.4: the old model's rows' hover fills land (the whole Grid repaints)
    if (lifetime.expired())
        return;
    LandSelectionLooks(); // and their selection looks
    if (lifetime.expired())
        return;
    LandRowGlide(true); // W5.5: and their glide; the old model's rows are no "before" for the new one
    _activeColumn.reset();
    _showCurrentCell = false;
    CancelPointerGesture();
    // W5.7 re-review L-g: a touch press made on the old model replays no tap on this one at its release; it may still pan.
    if (_scrollFeel && _scrollFeel->pan.state == Detail::ScrollPan::State::Pending)
        _scrollFeel->pan.state = Detail::ScrollPan::State::PendingWithoutTap;
    _verticalScrollbarHotPart   = ScrollbarHotPart::None;
    _horizontalScrollbarHotPart = ScrollbarHotPart::None;
    try
    {
        Failure::Scope failureScope;
        if (_model)
        {
            const std::span<const GridGroupDesc> groups = ResolveOrderedGroups();
            if (! guard.IsCurrent())
            {
                return;
            }
            ReconcileSelectionForVisibleRows(groups);
            if (! guard.IsCurrent())
            {
                return;
            }
        }
        else
        {
            _selectionModel.Clear();
            _currentRowId.reset();
            _focusedRowIndex.reset();
        }
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
    try
    {
        Failure::Scope failureScope;
        ClampScrollOffsets();
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
    if (! guard.IsCurrent())
    {
        return;
    }
    if (selectionSnapshotAvailable && (! NotifySelectionAndFocusChanges(previousSelection.value(), previousFocus) || ! guard.ResumeAfterCallback()))
    {
        return;
    }
    RefreshAccessibilitySnapshot();
}

std::span<const GridGroupDesc> Grid::ResolveOrderedGroups() const
{
    const IGridModel* const model = _model;
    if (! model)
    {
        return {};
    }
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), model);
    const size_t rowCount = model->GetRowCount();
    if (! guard.IsCurrent())
    {
        return {};
    }
    const size_t groupCount = model->GetGroupCount();
    if (! guard.IsCurrent())
    {
        return {};
    }
    GroupLayoutCache& cache = _groupLayoutCache;
    if (cache.valid && cache.revision == _modelRevision && cache.rowCount == rowCount && cache.modelGroupCount == groupCount)
    {
        if (VerifyingDataPaths())
        {
            const std::vector<GridGroupDesc> fresh = CollectOrderedGroups(model, &guard);
            if (! guard.IsCurrent())
            {
                return {};
            }
            if (! std::ranges::equal(fresh, cache.groups, EqualGroupDesc))
            {
                ReportDataPathMismatch(L"the model's groups changed without NotifyDataChanged");
            }
        }
        if (! cache.groups.empty())
        {
            // A row or header height changed since (density): the row extents follow here, where an allocation may throw.
            Detail::GridRowExtents unused;
            static_cast<void>(ResolveRowExtents(cache.groups, rowCount, unused));
        }
        return cache.groups;
    }

    ++Detail::Work().lists.gridGroupLayoutRebuilds;
    cache.valid = false;
    if (cache.rows)
        cache.rows->valid = false;
    std::vector<GridGroupDesc> groups = CollectOrderedGroups(model, &guard);
    if (! guard.IsCurrent())
    {
        return {};
    }
    std::vector<size_t> collapsedRowsBefore;
    collapsedRowsBefore.reserve(groups.size() + 1u);
    size_t collapsedRows = 0u;
    for (const GridGroupDesc& group : groups)
    {
        collapsedRowsBefore.push_back(collapsedRows);
        collapsedRows += group.collapsed ? group.rowCount : 0u;
    }
    collapsedRowsBefore.push_back(collapsedRows);
    cache.groups.swap(groups);
    cache.collapsedRowsBefore.swap(collapsedRowsBefore);
    cache.rowCount        = rowCount;
    cache.modelGroupCount = groupCount;
    cache.revision        = _modelRevision;
    cache.valid           = true;
    if (! cache.groups.empty())
    {
        Detail::GridRowExtents unused;
        static_cast<void>(ResolveRowExtents(cache.groups, rowCount, unused));
    }
    return cache.groups;
}

const Detail::GridRowExtents& Grid::ResolveRowExtents(std::span<const GridGroupDesc> groups, size_t rowCount, Detail::GridRowExtents& scratch) const
{
    if (IsCachedGroupLayout(groups))
    {
        GroupLayoutCache& cache = _groupLayoutCache;
        if (! cache.rows)
            cache.rows = std::unique_ptr<Detail::GridRowExtents, Detail::GridRowExtentsDeleter>(new Detail::GridRowExtents{});
        Detail::GridRowExtents& rows = *cache.rows;
        if (! rows.valid || rows.groups.data() != groups.data() || rows.groups.size() != groups.size() || rows.rowCount != cache.rowCount ||
            rows.rowHeightDip != _rowHeightDip || rows.headerHeightDip != _groupHeaderHeightDip)
        {
            ++Detail::Work().lists.gridRowExtentsBuilds;
            rows.Build(groups, cache.collapsedRowsBefore, cache.rowCount, _rowHeightDip, _groupHeaderHeightDip);
        }
        return rows;
    }
    // No groups: a uniform list, built in O(1) without allocating. Any other list of groups (a fresh copy under data-path
    // verification) walks them once.
    if (! groups.empty())
        ++Detail::Work().lists.gridGroupWalks;
    scratch.Build(groups, {}, rowCount, _rowHeightDip, _groupHeaderHeightDip);
    return scratch;
}

const GridColumnDesc* Grid::ResolveColumnDesc(size_t columnIndex) const
{
    const IGridModel* const model = _model;
    if (! model)
    {
        return nullptr;
    }
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), model);
    const size_t columnCount = model->GetColumnCount();
    if (! guard.IsCurrent() || columnIndex >= columnCount)
    {
        return nullptr;
    }
    ColumnDescCache& cache = _columnDescCache;
    if (cache.valid && cache.revision == _modelRevision && cache.columns.size() == columnCount)
    {
        if (VerifyingDataPaths())
        {
            const GridColumnDesc fresh = QueryColumn(*model, columnIndex);
            if (! guard.IsCurrent())
            {
                return nullptr;
            }
            if (! EqualColumnDesc(fresh, cache.columns[columnIndex]))
            {
                ReportDataPathMismatch(L"the model's column description changed without NotifyDataChanged");
            }
        }
        return &cache.columns[columnIndex];
    }

    ++Detail::Work().lists.gridColumnDescRebuilds;
    cache.valid = false;
    std::vector<GridColumnDesc> columns;
    columns.reserve(columnCount);
    for (size_t index = 0u; index < columnCount; ++index)
    {
        columns.push_back(QueryColumn(*model, index));
        if (! guard.IsCurrent())
        {
            return nullptr;
        }
    }
    cache.columns.swap(columns);
    cache.revision = _modelRevision;
    cache.valid    = true;
    return &cache.columns[columnIndex];
}

bool Grid::IsCachedGroupLayout(std::span<const GridGroupDesc> groups) const noexcept
{
    return _groupLayoutCache.valid && ! groups.empty() && groups.data() == _groupLayoutCache.groups.data() && groups.size() == _groupLayoutCache.groups.size();
}

void Grid::InvalidateGroupLayout() noexcept
{
    _groupLayoutCache.valid = false;
    LandRowGlide(false); // W5.5: a group toggled or laid out again moves rows without a data change: no glide shows it
}

void Grid::ReleaseDataCaches() noexcept
{
    _groupLayoutCache = {};
    _columnDescCache  = {};
}

void Grid::ReleaseCellTextResources() noexcept
{
    std::vector<CellTextLayoutCache>().swap(_cellTextLayouts);
    std::vector<CellDisplayLayoutCache>().swap(_cellDisplayLayouts);
    decltype(_cellGlyphRunSpares)().swap(_cellGlyphRunSpares);
    std::wstring().swap(_cellVisibleText);
    _cellEllipsis.reset();
    _cellEllipsisFormat.reset();
    // W10.1: the paint's and the pointer's scratch storage too, unless a paint is using the visible items. A cell in use
    // holds its buffers on its caller's stack (GridCellDataLoan): the empty scratch cell is released here, and the cell's
    // buffers are freed when that use ends (the count below tells it), not given back.
    if (! _paintBodyItemsLent)
        std::vector<VisibleBodyItem>().swap(_paintBodyItems);
    _scratchCellData = GridCellData{};
    ++_cellDataReleases; // a use in progress (GridCellDataLoan) then ends without giving its buffers back
}

// The Grid's motion (W5.4): the sort glyph's cross-fade progress from `sortFrom` (0) to `sortTo` (1) under spring.micro, a
// critically damped spring that never passes 1, and each scrollbar's track and thumb hot strengths under spring.micro (a
// field at rest shows the Grid's _...ScrollbarHotRest instead), and the loop of the spinners, the busy header and the
// indeterminate marquees: 0 to 1 repeated under curve.loop, running while one of them shows and at rest (phase 0) otherwise.
// The rows' hover fills move each a progress from no hover (0) to the hover look (1) under spring.micro in one of kHoverSlots
// slots with the row's stable id (GetStableRowId); only a moving fill holds a slot, and a change that finds every slot busy
// lands the fill nearest its landing and takes its slot, so the block never grows and a frame allocates nothing. The rows'
// selection looks move the same way in kSelectionSlots slots, each a progress from unselected (0) to selected (1) under
// spring.micro (every colour the selection changes moves with it). The block is released once every field rests.
struct Grid::Motion final
{
    // Four hover fills: a fill fades for about 220 ms, so a pointer that enters a new row every few frames leaves the row it
    // entered and about three rows still fading out; a faster sweep lands the fill nearest its landing (the faintest) first.
    static constexpr size_t kHoverSlots = 4u;
    // Four selection looks, as the Tree's: a change moves the rows whose selection changed (two for a click or an arrow key),
    // and a change of more rows in view than slots lands every look at once.
    static constexpr size_t kSelectionSlots = 4u;

    Detail::AnimatedFloat sortGlyph{1.0f, Detail::MotionToken::SpringMicro};
    GridSortSpec sortFrom{};
    GridSortSpec sortTo{};
    Detail::AnimatedFloat verticalTrackHot{0.0f, Detail::MotionToken::SpringMicro};
    Detail::AnimatedFloat verticalThumbHot{0.0f, Detail::MotionToken::SpringMicro};
    Detail::AnimatedFloat horizontalTrackHot{0.0f, Detail::MotionToken::SpringMicro};
    Detail::AnimatedFloat horizontalThumbHot{0.0f, Detail::MotionToken::SpringMicro};
    Detail::AnimatedFloat loop{0.0f, Detail::MotionToken::CurveLoop};
    uint64_t loopStep = 0u; // the spinner step the last tick of the loop saw (a step that changes repaints)
    std::array<Detail::AnimatedFloat, kHoverSlots> hover{};
    std::array<uint64_t, kHoverSlots> hoverRowId{};
    // The row index a fill was last laid on (at its start, then by each paint that draws it), which its frames repaint, and
    // whether the last paint drew it (W3.4: a fill the last paint did not draw asks for no frames).
    std::array<size_t, kHoverSlots> hoverRow{};
    std::array<bool, kHoverSlots> hoverPainted{};
    // The selection looks: each with its row's stable id, the row index it was last laid on and whether the last paint drew it.
    std::array<Detail::AnimatedFloat, kSelectionSlots> selection{};
    std::array<uint64_t, kSelectionSlots> selectionRowId{};
    std::array<size_t, kSelectionSlots> selectionRow{};
    std::array<bool, kSelectionSlots> selectionPainted{};

    // Every field: landing and release.
    template <typename Function> decltype(auto) Apply(Function&& function)
    {
        return function(sortGlyph,
                        verticalTrackHot,
                        verticalThumbHot,
                        horizontalTrackHot,
                        horizontalThumbHot,
                        loop,
                        hover[0],
                        hover[1],
                        hover[2],
                        hover[3],
                        selection[0],
                        selection[1],
                        selection[2],
                        selection[3]);
    }
    template <typename Function> decltype(auto) Apply(Function&& function) const
    {
        return function(sortGlyph,
                        verticalTrackHot,
                        verticalThumbHot,
                        horizontalTrackHot,
                        horizontalThumbHot,
                        loop,
                        hover[0],
                        hover[1],
                        hover[2],
                        hover[3],
                        selection[0],
                        selection[1],
                        selection[2],
                        selection[3]);
    }
    static_assert(kHoverSlots == 4u && kSelectionSlots == 4u, "Apply passes four hover slots and four selection slots");
    // The fields StateMotion folds as they are: every field but the hover fills and the selection looks, which ask frames only
    // while the last paint drew them (W3.4, Grid::StateMotion).
    template <typename Function> decltype(auto) ApplyShared(Function&& function) const
    {
        return function(sortGlyph, verticalTrackHot, verticalThumbHot, horizontalTrackHot, horizontalThumbHot, loop);
    }
    // The fields that land (AdvanceAnimated asks their frames); the loop asks its own wakes (Grid::AdvanceLoop).
    template <typename Function> decltype(auto) ApplyTransitions(Function&& function)
    {
        return function(sortGlyph, verticalTrackHot, verticalThumbHot, horizontalTrackHot, horizontalThumbHot);
    }
};

void Grid::MotionDeleter::operator()(Motion* motion) const noexcept
{
    delete motion;
}

Grid::Motion& Grid::EnsureMotion() noexcept
{
    // The first motion allocates the block, the glyph at rest on the sort column (allocation failure is fatal).
    static_cast<void>(Detail::EnsureMotionBlock(_motion));
    return *_motion;
}

// W5.5: the rows' glide after a data change (Grid::SetLayoutTransitionEnabled). Every whole paint with the transition on records
// the Ready rows it drew (stable id, drawn top: the place at rest plus the glide's offset then), sorted by id, at most kRows; the
// record is what "before" means at the next data change, read from the paint and never from the model (at NotifyDataChanged the
// model has already changed). The first whole paint after the change looks each Ready row it draws up in that record: a row drawn
// elsewhere before starts at its drawn place, and all of them move to their places on one progress from 0 to 1 under
// spring.spatial (the panels' glide token): a row's offset is its start times one minus the progress, on whole device pixels.
// The record is valid only for the geometry it was drawn under (the key); any other geometry draws the change at once.
struct Grid::RowGlide final
{
    static constexpr size_t kRows = 128u; // as the selection's record (SelectionLooksBefore::kRows)

    struct Place final
    {
        uint64_t id = 0u;
        float top   = 0.0f; // a row's top at rest (Place in `drawn` and `next`), or its start offset (in `moving`)
    };
    // What a row's place depends on besides the data. The Tick compares it without the group headers in view (which only a paint
    // knows): a group toggle and ApplyGroupLayout land the glide themselves.
    struct Key final
    {
        D2D1_RECT_F bounds{};
        double verticalScrollDip  = 0.0;
        float horizontalScrollDip = 0.0f;
        float rowHeightDip        = 0.0f;
        float groupHeaderDip      = 0.0f;
        float headerHeightDip     = 0.0f;
        float pixelScale          = 0.0f;
        uint64_t modelAssignment  = 0u;
        uint64_t columns          = 0u; // the columns' widths and display order, hashed
        uint64_t groupHeaders     = 0u; // the group headers in view (index and top), hashed; a paint's only
        Density density           = Density::Standard;
        bool rightToLeft          = false;

        [[nodiscard]] bool SamePlaces(const Key& other, bool withGroupHeaders) const noexcept
        {
            return bounds.left == other.bounds.left && bounds.top == other.bounds.top && bounds.right == other.bounds.right &&
                   bounds.bottom == other.bounds.bottom && verticalScrollDip == other.verticalScrollDip && horizontalScrollDip == other.horizontalScrollDip &&
                   rowHeightDip == other.rowHeightDip && groupHeaderDip == other.groupHeaderDip && headerHeightDip == other.headerHeightDip &&
                   pixelScale == other.pixelScale && modelAssignment == other.modelAssignment && columns == other.columns &&
                   (! withGroupHeaders || groupHeaders == other.groupHeaders) && density == other.density && rightToLeft == other.rightToLeft;
        }
    };

    // The last whole paint's rows at rest, sorted by id, and the geometry they were drawn under. Rest tops, not drawn ones: a
    // glide's frames may be region paints, which record nothing, so a change's "before" adds the glide in flight to them.
    std::array<Place, kRows> drawn{};
    size_t drawnCount = 0u;
    bool drawnValid   = false;
    Key drawnKey{};
    // The rows a whole paint records (swapped into `drawn` at its end) and whether it met more than kRows of them.
    std::array<Place, kRows> next{};
    size_t nextCount  = 0u;
    bool nextOverflow = false;
    // The rows that glide, sorted by id, with their start offsets; the progress; the geometry the glide was started under; the
    // body rectangle its frames repaint (the last paint's).
    std::array<Place, kRows> moving{};
    size_t movingCount = 0u;
    Detail::AnimatedFloat progress{1.0f, Detail::MotionToken::SpringSpatial};
    Key glideKey{};
    D2D1_RECT_F bodyRect{};
    // A data change waits for its first whole paint.
    bool changePending = false;

    [[nodiscard]] bool IsGliding() const noexcept
    {
        return movingCount != 0u;
    }
    void Land() noexcept
    {
        movingCount = 0u;
        progress.Land();
    }
    // The start offset of row `id` while it glides, else nothing.
    [[nodiscard]] std::optional<float> MovingStart(uint64_t id) const noexcept
    {
        const auto end = moving.begin() + static_cast<std::ptrdiff_t>(movingCount);
        const auto at  = std::lower_bound(moving.begin(), end, id, [](const Place& place, uint64_t key) noexcept { return place.id < key; });
        if (at == end || at->id != id)
            return std::nullopt;
        return at->top;
    }
    // Row `id`'s recorded top (AddShownOffsets makes it the drawn one), else nothing.
    [[nodiscard]] std::optional<float> DrawnTop(uint64_t id) const noexcept
    {
        const auto end = drawn.begin() + static_cast<std::ptrdiff_t>(drawnCount);
        const auto at  = std::lower_bound(drawn.begin(), end, id, [](const Place& place, uint64_t key) noexcept { return place.id < key; });
        if (at == end || at->id != id)
            return std::nullopt;
        return at->top;
    }
    // A change's first whole paint, before the glide in flight lands: each recorded row that glide moves becomes the top it is
    // drawn at, its rest top plus its offset at `shownProgress`, found as Paint finds it (nothing allocated).
    void AddShownOffsets(float shownProgress, float pixelScale) noexcept
    {
        for (size_t row = 0u; row < drawnCount; ++row)
            if (const std::optional<float> start = MovingStart(drawn[row].id))
                drawn[row].top += Offset(*start, shownProgress, pixelScale);
    }
    // The progress Paint draws: the panels' frozen test seam when set, else the host's clock.
    [[nodiscard]] float ShownProgress(const ControlHost& host) const noexcept
    {
        const float frozen = Detail::LayoutGlideFrozenProgress();
        if (frozen >= 0.0f && IsGliding())
            return frozen;
        return Detail::ShownValue(&host, progress);
    }
    // A start offset at `shownProgress`, on whole device pixels.
    [[nodiscard]] static float Offset(float start, float shownProgress, float pixelScale) noexcept
    {
        const float dip = start * (1.0f - shownProgress);
        return pixelScale > 0.0f ? std::round(dip * pixelScale) / pixelScale : std::round(dip);
    }
    [[nodiscard]] static Key MakeKey(const Grid& grid, const ControlHost& host) noexcept
    {
        Key key;
        key.bounds              = grid.GetBounds();
        key.verticalScrollDip   = grid._verticalScrollDip;
        key.horizontalScrollDip = grid._horizontalScrollDip;
        key.rowHeightDip        = grid._rowHeightDip;
        key.groupHeaderDip      = grid._groupHeaderHeightDip;
        key.headerHeightDip     = grid._headerHeightDip;
        key.pixelScale          = PaintExtentAccess::PixelScale(host);
        key.modelAssignment     = grid._modelAssignment;
        key.density             = grid.GetDensity();
        key.rightToLeft         = grid.IsRightToLeft();
        uint64_t hash           = 1469598103934665603ull;
        const auto mix          = [&hash](uint64_t value) noexcept
        {
            hash ^= value;
            hash *= 1099511628211ull;
        };
        for (const float width : grid._columnWidths)
            mix(std::bit_cast<uint32_t>(width));
        for (const size_t index : grid._columnDisplayOrder)
            mix(static_cast<uint64_t>(index) + 0x9E3779B97F4A7C15ull);
        key.columns = hash;
        return key;
    }
};

void Grid::RowGlideDeleter::operator()(RowGlide* glide) const noexcept
{
    delete glide;
}

void Grid::SetLayoutTransitionEnabled(bool enabled) noexcept
{
    // Read by the paints, never painted itself: Affects::None. Turned off, the block goes (a glide in flight lands: its rows are
    // repainted at rest).
    Assign(_layoutTransitionEnabled,
           enabled,
           Affects::None,
           [this, enabled]() noexcept
    {
        if (enabled || ! _rowGlide)
            return;
        const bool gliding     = _rowGlide->IsGliding();
        const D2D1_RECT_F body = _rowGlide->bodyRect;
        _rowGlide.reset();
        if (ControlHost* const host = GetHost(); gliding && host)
        {
            // Drawn only: UI Automation reads the rows at rest already.
            const AttestedInvalidation reported(host, typeid(*this) == typeid(Grid));
            PaintExtentAccess::InvalidateInk(*host, *this, body);
        }
    });
}

bool Grid::IsLayoutTransitionEnabled() const noexcept
{
    return _layoutTransitionEnabled;
}

void Grid::LandRowGlide(bool forgetDrawn) const noexcept
{
    // No repaint here: an embedded host's invalidation calls the application at once, which may retire the Grid, and every
    // caller goes on with it. Each caller's cause repaints the whole Grid after it: SetEnabled, the geometry scope of SetModel
    // and NotifyDataChanged, the host's ResetInteractionState, and the closing Invalidate of a group toggle.
    if (! _rowGlide)
        return;
    _rowGlide->Land();
    _rowGlide->changePending = false;
    if (forgetDrawn)
        _rowGlide->drawnValid = false;
}

bool Grid::AdvanceRowGlide(ControlHost& host, uint64_t nowTickMs) noexcept
{
    if (! _rowGlide || ! _rowGlide->IsGliding())
        return false;
    RowGlide& glide = *_rowGlide;
    // The panels' frozen test seam: the glide neither advances, lands nor asks for frames.
    if (Detail::LayoutGlideFrozenProgress() >= 0.0f)
        return false;
    const uint64_t nowUs = Detail::AnimationClockUs(nowTickMs);
    const bool lands     = Detail::MotionLandsAtOnce(&host, *this, MotionClass::Spatial) || ! MotionScheduleAccess::IsSeen(host, *this) ||
                           ! glide.glideKey.SamePlaces(RowGlide::MakeKey(*this, host), false) || glide.progress.StartsAfter(nowUs);
    if (lands)
        glide.progress.Land();
    else
        static_cast<void>(glide.progress.Advance(nowUs, Detail::HostMotionPolicy(host)));
    // Each frame, and the landing's, repaints the body alone: the rows' area, never the header.
    // Drawn only: UI Automation reads the rows at rest from the change on, so the repaint is declared. An exact Grid only:
    // a derived class may draw what UI Automation reads in its own paint (ReportsOwnAccessibilityChanges does not list the Grid).
    if (glide.progress.IsAtRest())
        glide.movingCount = 0u;
    const bool gliding     = glide.IsGliding();
    const D2D1_RECT_F body = glide.bodyRect;
    const AttestedInvalidation reported(&host, typeid(*this) == typeid(Grid));
    // The repaint last: an embedded host's invalidation can run the application's code (which may turn the transition off or
    // hide the Grid, freeing the block).
    PaintExtentAccess::InvalidateInk(host, *this, body);
    return gliding;
}

bool GridRowGlideAccess::IsGliding(const Grid& grid) noexcept
{
    return grid._rowGlide && grid._rowGlide->IsGliding();
}

size_t GridRowGlideAccess::MovingRows(const Grid& grid) noexcept
{
    return grid._rowGlide ? grid._rowGlide->movingCount : 0u;
}

float GridRowGlideAccess::RowOffset(const Grid& grid, const ControlHost& host, uint64_t rowId) noexcept
{
    if (! grid._rowGlide || ! grid._rowGlide->IsGliding())
        return 0.0f;
    const std::optional<float> start = grid._rowGlide->MovingStart(rowId);
    return start ? Grid::RowGlide::Offset(*start, grid._rowGlide->ShownProgress(host), PaintExtentAccess::PixelScale(host)) : 0.0f;
}

size_t GridRowGlideAccess::HeldBytes(const Grid& grid) noexcept
{
    return grid._rowGlide ? sizeof(Grid::RowGlide) : 0u;
}

size_t GridRowGlideAccess::RecordedRows(const Grid& grid) noexcept
{
    return grid._rowGlide && grid._rowGlide->drawnValid ? grid._rowGlide->drawnCount : 0u;
}

void Grid::PropagateHost(ControlHost* host) noexcept
{
    // The layouts and the ellipsis belong to the host whose text formats built them: a grid removed from it, or moved to
    // another host, keeps none, and a next paint (if there is one) rebuilds what it shows.
    if (GetHost() != host)
    {
        ReleaseCellTextResources();
        // W10.3: removed from its host, moved, or torn down with it, the Grid forgets its request locally and calls nothing on its
        // model (the application may have destroyed it already; only a hidden Grid sends the empty request). Put in a host and
        // painted, it asks again for the rows in view.
        if (_rowState)
        {
            _rowState->want         = {};
            _rowState->deferredWant = {};
            _rowState->episode      = PendingEpisode::None;
            _rowState->pulseDueMs   = 0u;
            _rowState->placeholderRowRects.clear();
        }
        // W5.4: a motion in flight lands where it goes (no host ticks it there); its block goes at the next tick.
        if (_motion)
            _motion->Apply([](auto&... fields) noexcept { Detail::LandAnimated(fields...); });
        // W5.5: the rows' glide lands, and the rows drawn on the old host are no "before" on the new one.
        if (_rowGlide)
        {
            _rowGlide->Land();
            _rowGlide->changePending = false;
            _rowGlide->drawnValid    = false;
        }
    }
    Control::PropagateHost(host);
    Detail::ReleaseMotionAtNextTick(*this, _motion);
}

void Grid::OnHidden() noexcept
{
    // A painting grid keeps the layouts of its visible cells so that repaints and scrolling shape nothing. A grid that is
    // not painted has no next paint to release the ones it used last, so it returns them all until it is shown again.
    ReleaseCellTextResources();
    CancelRowWant(); // W10.3: a hidden Grid wants no rows; shown again, its next paint asks for them
    // W5.4: a hidden Grid is not ticked; its motion (the sort glyph, the scrollbars' hot colour) lands and its loop stops, its
    // block goes at the next tick.
    if (_motion)
        _motion->Apply([](auto&... fields) noexcept { Detail::LandAnimated(fields...); });
    // W5.5: its rows' glide goes with its block, a change made while hidden being drawn at once (the next whole paint makes the
    // block again); a hidden Grid needs no repaint, so nothing here can run the application's code.
    _rowGlide.reset();
    Control::OnHidden();
    Detail::ReleaseMotionAtNextTick(*this, _motion);
}

void Grid::OnEnabledChanged(bool enabled) noexcept
{
    Control::OnEnabledChanged(enabled);
    // Nothing keeps moving on a disabled Grid (W5.4): the sort glyph and the scrollbars' hot colour land, the loop stops (its
    // spinners and marquees show their still picture), and the block goes at the next tick.
    if (! enabled && _motion)
        _motion->Apply([](auto&... fields) noexcept { Detail::LandAnimated(fields...); });
    if (! enabled)
        LandRowGlide(false); // W5.5: the rows' glide too
    Detail::ReleaseMotionAtNextTick(*this, _motion);
}

void Grid::CancelRowWant() const noexcept
{
    if (! _rowState)
        return;
    _rowState->deferredWant = {};
    _rowState->episode      = PendingEpisode::None;
    _rowState->pulseDueMs   = 0u;
    _rowState->placeholderRowRects.clear();
    if (_rowState->availability && _rowState->want.count != 0u)
        SendRowWant(RowWant{0u, 0u, _modelRevision}); // once: the empty want leaves none to cancel
}

bool Grid::IsRowContentPending(size_t rowIndex) const
{
    return GetRowContentState(rowIndex) != ModelRowState::Ready;
}

ModelRowState Grid::GetRowContentState(size_t rowIndex) const
{
    IGridRowAvailability* const availability = RowAvailability();
    if (! availability)
        return ModelRowState::Ready;
    ++Detail::Work().lists.gridRowRuns;
    return availability->GetRowRun(rowIndex, 1u).state;
}

void Grid::SendRowWant(const RowWant& want) const noexcept
{
    // The want replaces every earlier one (count 0: none). The model answers later, never from inside the call.
    _rowState->want = want;
    ++Detail::Work().lists.gridRowRequests;
    _rowState->availability->RequestRows(want.first, want.count, want.generation);
}

void Grid::SetDelegate(IGridDelegate* delegate) noexcept
{
    const Failure::Scope outerFailureScope;
    const auto invalidateGeometry = ControlModelQueryAccess::InvalidateGeometry(*this);
    ++_modelBindingRevision;
    ++_modelRevision;
    _delegate = delegate;
}

bool Grid::NotifyRowStatesChanged(size_t firstRow, size_t count, uint64_t generation) noexcept
{
    const Failure::Scope outerFailureScope;
    // Owner thread only: the thread that assigned the model. Another thread changes nothing.
    if (! RowAvailability())
        return false;
    if (_rowState->ownerThreadId != 0u && _rowState->ownerThreadId != GetCurrentThreadId())
    {
        SetLastError(ERROR_INVALID_THREAD_ID);
        Debug::Warning(
            L"DxUi::Grid: refusing NotifyRowStatesChanged from thread {} (the model's thread is {}).", GetCurrentThreadId(), _rowState->ownerThreadId);
        return false;
    }
    if (generation != _modelRevision)
    {
        ++Detail::Work().lists.gridStaleArrivals;
        return false;
    }
    ++Detail::Work().lists.gridRowArrivals;
    ControlHost* const host = GetHost();
    if (count == 0u || ! host)
        return true;
    try
    {
        Failure::Scope failureScope;
        // A tooltip does not outlive its row's content: the hovered row's tooltip begins its hide, and a keyboard inspection
        // of the focused cell ends, when that row is in the notified range. No row state or content is read; a row that is
        // ready again shows its tooltip at the next pointer move.
        const auto inRange = [&](size_t row) noexcept { return row >= firstRow && row - firstRow < count; };
        if (_hoveredRow && inRange(*_hoveredRow))
            static_cast<void>(host->BeginTooltipHideDelay());
        if (host->IsTooltipInspectionActive() && host->GetFocusControl() == this && _currentRowId && _model)
        {
            // Only while an inspection is open: the focused row's index from its id (an identity lookup, no content).
            const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
            const std::optional<size_t> focusedRow = _model->FindRowByStableId(*_currentRowId);
            if (! guard.IsCurrent())
                return true;
            if (focusedRow && inRange(*focusedRow))
                static_cast<void>(host->ClearTooltip());
        }
        InvalidateArrivedRows(*host, firstRow, count);
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
    return true;
}

void Grid::SetPendingStateText(std::wstring text)
{
    // Read by the accessibility of pending rows (W10.3); empty means the English default "Loading".
    // Kept in the asynchronous-row block; an empty text on a Grid without the block allocates nothing.
    if (! _rowState)
    {
        if (text.empty())
            return;
        _rowState = std::make_unique<RowAvailabilityState>();
    }
    _rowState->pendingStateText = std::move(text);
    if (! _rowState->availability && _rowState->pendingStateText.empty() && _rowState->failedStateText.empty())
        _rowState.reset();
}

void Grid::SetFailedStateText(std::wstring text)
{
    // Read by the accessibility of failed rows (W10.3); empty means the English default "Unavailable".
    // Kept in the asynchronous-row block beside the pending-state text, with the same rules.
    if (! _rowState)
    {
        if (text.empty())
            return;
        _rowState = std::make_unique<RowAvailabilityState>();
    }
    _rowState->failedStateText = std::move(text);
    if (! _rowState->availability && _rowState->pendingStateText.empty() && _rowState->failedStateText.empty())
        _rowState.reset();
}

void Grid::SetSelectionMode(GridSelectionMode mode) noexcept
{
    const Failure::Scope outerFailureScope;
    if (_selectionMode == mode)
        return;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    IGridModel* const model           = _model;
    GridModelQueryGuard guard(*this, lifetime, model);
    std::optional<SelectionSnapshot> previousSelection;
    try
    {
        Failure::Scope failureScope;
        previousSelection.emplace(CaptureSelection());
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    const std::optional<uint64_t> previousFocus = _currentRowId;
    _selectionMode                              = mode;
    LandSelectionLooks(); // W5.4: a change of mode lands every selection look (the whole Grid repaints)
    if (lifetime.expired())
        return; // destroyed by the application inside the landing's request
    if (_selectionMode == GridSelectionMode::Single && _selectionModel.GetCount() > 1u)
    {
        const auto selection = _selectionModel.GetOrderedSelection();
        if (! selection.empty())
        {
            const uint64_t current = _currentRowId && _selectionModel.IsSelected(*_currentRowId) ? *_currentRowId : selection.back();
            _selectionModel.SetSingle(current);
            _currentRowId    = current;
            _focusedRowIndex = model ? model->FindRowByStableId(current) : std::nullopt;
            if (! guard.IsCurrent())
            {
                return;
            }
        }
    }
    // Collapsing a multi-selection keeps the focused row when it was selected, else moves the focus to the kept row.
    if (! NotifySelectionAndFocusChanges(previousSelection.value(), previousFocus) || ! guard.ResumeAfterCallback())
    {
        return;
    }
    RequestInvalidate();
    if (! lifetime.expired() && guard.IsCurrent())
        RefreshAccessibilitySnapshot();
}

void Grid::SetVisualMode(GridVisualMode mode) noexcept
{
    Assign(_visualMode, mode, Affects::Paint);
}

void Grid::SetRowHeightDip(float rowHeightDip) noexcept
{
    const float normalized = std::max(kMinimumInteractiveTextRowHeightDip, rowHeightDip);
    if (! _effectiveRowHeightDip && _rowHeightBaseDip == normalized)
        return;
    const auto invalidateGeometry = ControlModelQueryAccess::InvalidateGeometry(*this);
    _effectiveRowHeightDip        = std::nullopt;
    _rowHeightBaseDip             = normalized;
    OnDensityChanged();
}

void Grid::SetEffectiveRowHeightDip(float rowHeightDip) noexcept
{
    const float normalized = std::max(kMinimumInteractiveTextRowHeightDip, rowHeightDip);
    if (_effectiveRowHeightDip == normalized)
        return;
    const auto invalidateGeometry = ControlModelQueryAccess::InvalidateGeometry(*this);
    _effectiveRowHeightDip        = normalized;
    OnDensityChanged();
}

void Grid::SetHeaderHeightDip(float headerHeightDip) noexcept
{
    const float normalized = std::max(0.0f, headerHeightDip);
    if (_headerHeightBaseDip == normalized)
        return;
    const auto invalidateGeometry = ControlModelQueryAccess::InvalidateGeometry(*this);
    _headerHeightBaseDip          = normalized;
    OnDensityChanged();
}

void Grid::SetCellTextFontRole(FontRole fontRole) noexcept
{
    Assign(_cellTextFontRole, fontRole, Affects::Paint);
}

void Grid::SetIconSizeDip(float iconSizeDip) noexcept
{
    const float normalized = std::clamp(iconSizeDip, 1.0f, 64.0f);
    // Sizes within a hundredth of a DIP draw the same icon: such a size is no change.
    if (std::abs(_iconSizeDip - normalized) <= 0.01f)
    {
        return;
    }
    Assign(_iconSizeDip, normalized, Affects::Paint);
}

void Grid::SetLineClamp(uint32_t lineClamp) noexcept
{
    Assign(_lineClamp, std::max(1u, lineClamp), Affects::Paint);
}

void Grid::OnDensityChanged() noexcept
{
    Control::OnDensityChanged();
    _rowHeightDip = _effectiveRowHeightDip.value_or(ResolveDensityScaledMetricDip(_rowHeightBaseDip, kMinimumInteractiveTextRowHeightDip, GetDensity()));
    _groupHeaderHeightDip = ResolveDensityScaledMetricDip(_groupHeaderHeightBaseDip, kMinimumInteractiveTextRowHeightDip, GetDensity());
    _headerHeightDip =
        _headerHeightBaseDip <= 0.0f ? 0.0f : ResolveDensityScaledMetricDip(_headerHeightBaseDip, kMinimumInteractiveTextRowHeightDip, GetDensity());
}

void Grid::SetEmptyStateText(std::wstring text)
{
    Assign(_emptyStateText, std::move(text), Affects::Paint);
}

std::wstring_view Grid::GetEmptyStateText() const noexcept
{
    return _emptyStateText;
}

void Grid::SetHeaderBusy(bool busy) noexcept
{
    Assign(_headerBusy, busy, Affects::Paint);
}

void Grid::SetHeaderBusyColumn(std::optional<size_t> columnIndex) noexcept
{
    Assign(_headerBusyColumn, columnIndex, Affects::Paint);
}

void Grid::SetSortSpec(const GridSortSpec& sortSpec) noexcept
{
    const GridSortSpec previousSortSpec = _sortSpec;
    // The glyph cross-fades from the old sort state to the new one under spring.micro (W5.4): one progress from 0 to 1 in the
    // motion block, started again from 0 by each change. With no host, before the first paint, disabled, hidden or under
    // reduced motion it lands at once (one landing, no tick).
    Assign(_sortSpec,
           sortSpec,
           Affects::Paint,
           [this, previousSortSpec, sortSpec]() noexcept
    {
        if (previousSortSpec.direction == SortDirection::None && sortSpec.direction == SortDirection::None)
        {
            if (_motion)
                _motion->sortGlyph.Snap(1.0f);
            Detail::ReleaseMotionAtNextTick(*this, _motion);
            return;
        }
        const bool land = Detail::StateChangeLandsAtOnce(GetHost(), *this, MotionClass::Fade);
        if (land && ! _motion)
        {
            Detail::NoteMotionLanding(*this, Detail::MotionToken::SpringMicro);
            return;
        }
        Motion& motion  = EnsureMotion();
        motion.sortFrom = previousSortSpec;
        motion.sortTo   = sortSpec;
        motion.sortGlyph.Snap(0.0f);
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        static_cast<void>(Detail::MoveAnimated(*this, motion.sortGlyph, 1.0f, Detail::MotionToken::SpringMicro, land, Affects::None));
        Detail::ReleaseMotionAtNextTick(*this, lifetime, _motion);
    });
}

GridSortSpec Grid::GetSortSpec() const noexcept
{
    return _sortSpec;
}

void Grid::ApplyColumnLayout(std::span<const GridColumnLayoutEntry> layout) noexcept
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    IGridModel* const model           = _model;
    const GridModelQueryGuard guard(*this, lifetime, model);
    try
    {
        Failure::Scope failureScope;
        EnsureColumnWidths();
        if (! guard.IsCurrent() || ! model)
        {
            return;
        }
        const size_t columnCount = model->GetColumnCount();
        if (! guard.IsCurrent() || columnCount == 0u)
        {
            return;
        }

        // A column layout change reads the model's columns again.
        _columnDescCache.valid = false;
        std::unordered_map<std::wstring, size_t> modelIndexById;
        modelIndexById.reserve(columnCount);
        std::vector<GridColumnDesc> columns;
        columns.reserve(columnCount);
        for (size_t modelIndex = 0; modelIndex < columnCount; ++modelIndex)
        {
            GridColumnDesc column = QueryColumn(*model, modelIndex);
            if (! guard.IsCurrent())
            {
                return;
            }
            if (! column.id.empty())
            {
                modelIndexById.try_emplace(column.id, modelIndex);
            }
            columns.push_back(std::move(column));
        }

        std::vector<float> widths = _columnWidths;
        std::vector<bool> widthApplied(columnCount, false);
        std::vector<bool> orderUsed(columnCount, false);
        std::vector<std::pair<size_t, size_t>> orderedColumns;
        orderedColumns.reserve(layout.size());
        for (const GridColumnLayoutEntry& entry : layout)
        {
            if (entry.columnId.empty())
            {
                continue;
            }
            const auto it = modelIndexById.find(entry.columnId);
            if (it == modelIndexById.end())
            {
                continue;
            }
            const size_t modelIndex = it->second;
            if (! widthApplied[modelIndex])
            {
                if (std::isfinite(entry.widthDip) && entry.widthDip > 0.0f)
                {
                    widths[modelIndex] = std::max(columns[modelIndex].minWidthDip, entry.widthDip);
                }
                widthApplied[modelIndex] = true;
            }
            if (! orderUsed[modelIndex])
            {
                orderedColumns.emplace_back(entry.displayIndex, modelIndex);
                orderUsed[modelIndex] = true;
            }
        }
        std::stable_sort(orderedColumns.begin(), orderedColumns.end(), [](const auto& lhs, const auto& rhs) noexcept { return lhs.first < rhs.first; });

        std::vector<size_t> displayOrder;
        displayOrder.reserve(columnCount);
        for (const auto& orderedColumn : orderedColumns)
        {
            displayOrder.push_back(orderedColumn.second);
        }
        for (size_t modelIndex = 0; modelIndex < columnCount; ++modelIndex)
        {
            if (! orderUsed[modelIndex])
            {
                displayOrder.push_back(modelIndex);
            }
        }
        if (! guard.IsCurrent())
        {
            return;
        }
        // The layout the grid already has changes nothing: no frame.
        if (widths == _columnWidths && displayOrder == _columnDisplayOrder)
        {
            return;
        }
        _columnWidths       = std::move(widths);
        _columnDisplayOrder = std::move(displayOrder);
        RebuildColumnDisplayIndexLookup();
        ClampScrollOffsets();
        if (! guard.IsCurrent())
            return;
        RequestInvalidate(); // the columns are drawn at their new widths and places
        if (guard.IsCurrent())
        {
            RefreshAccessibilitySnapshot();
        }
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}

std::vector<GridColumnLayoutEntry> Grid::CaptureColumnLayout() const
{
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const IGridModel* const model = _model;
    std::vector<GridColumnLayoutEntry> layout;
    EnsureColumnWidths();
    if (! guard.IsCurrent() || ! model)
    {
        return layout;
    }
    const size_t columnCount = model->GetColumnCount();
    if (! guard.IsCurrent() || columnCount == 0u)
    {
        return layout;
    }
    layout.reserve(columnCount);
    for (size_t displayIndex = 0; displayIndex < _columnDisplayOrder.size(); ++displayIndex)
    {
        const size_t modelIndex     = _columnDisplayOrder[displayIndex];
        const GridColumnDesc column = QueryColumn(*model, modelIndex);
        if (! guard.IsCurrent())
        {
            return {};
        }
        layout.push_back(GridColumnLayoutEntry{
            .columnId     = column.id,
            .displayIndex = displayIndex,
            .widthDip     = _columnWidths[modelIndex],
        });
    }
    return layout;
}

void Grid::ApplyGroupLayout(std::span<const GridGroupLayoutEntry> layout) noexcept
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    IGridModel* const model           = _model;
    GridModelQueryGuard guard(*this, lifetime, model);
    try
    {
        Failure::Scope failureScope;
        if (! model || ! _delegate)
        {
            return;
        }
        const size_t groupCount = model->GetGroupCount();
        if (! guard.IsCurrent() || groupCount == 0u)
        {
            return;
        }
        std::unordered_map<uint64_t, bool> collapsedByStableId;
        collapsedByStableId.reserve(layout.size());
        for (const GridGroupLayoutEntry& entry : layout)
        {
            if (entry.groupStableId != 0u)
            {
                collapsedByStableId.try_emplace(entry.groupStableId, entry.collapsed);
            }
        }
        if (collapsedByStableId.empty())
        {
            return;
        }

        SelectionSnapshot previousSelection   = CaptureSelection();
        std::optional<uint64_t> previousFocus = _currentRowId;
        std::vector<uint64_t> groupIds;
        const std::span<const GridGroupDesc> initialGroups = ResolveOrderedGroups();
        if (! guard.IsCurrent())
        {
            return;
        }
        groupIds.reserve((std::min)(collapsedByStableId.size(), initialGroups.size()));
        for (const GridGroupDesc& group : initialGroups)
        {
            if (collapsedByStableId.contains(group.stableId))
            {
                groupIds.push_back(group.stableId);
            }
        }

        IGridDelegate* const delegateBeforeCallbacks = _delegate;
        bool changed                                 = false;
        for (const uint64_t groupId : groupIds)
        {
            const auto requested = collapsedByStableId.find(groupId);
            if (requested == collapsedByStableId.end())
            {
                continue;
            }
            const std::span<const GridGroupDesc> currentGroups = ResolveOrderedGroups();
            if (! guard.IsCurrent())
            {
                return;
            }
            const auto groupIt = std::ranges::find(currentGroups, groupId, &GridGroupDesc::stableId);
            if (groupIt == currentGroups.end() || groupIt->collapsed == requested->second)
            {
                continue;
            }

            try
            {
                delegateBeforeCallbacks->OnGridGroupToggled(*this, groupId, requested->second);
            }
            catch (const std::bad_alloc&)
            {
                Failure::FailAllocation();
            }
            catch (const std::exception&)
            {
                Failure::FailUnexpected();
            }
            // A delegate usually publishes each toggle with NotifyDataChanged, which also reports the selection it
            // changed. The next group is found again in the published model, read afresh in case it did not publish.
            if (! guard.ResumeAfterCallback())
            {
                return;
            }
            InvalidateGroupLayout();
            previousSelection = CaptureSelection();
            previousFocus     = _currentRowId;
            changed           = true;
        }

        if (! changed)
        {
            return;
        }
        const std::span<const GridGroupDesc> updatedGroups = ResolveOrderedGroups();
        if (! guard.IsCurrent())
        {
            return;
        }
        ReconcileSelectionForVisibleRows(updatedGroups);
        if (! guard.IsCurrent())
        {
            return;
        }
        _hoveredRow.reset();
        LandHoverFills(nullptr, true); // W5.4: the row's hover fill fading in lands with it (the whole Grid repaints)
        if (lifetime.expired())
            return;
        _hoveredColumn.reset();
        ClampScrollOffsets();
        if (! guard.IsCurrent())
        {
            return;
        }
        if (! NotifySelectionAndFocusChanges(previousSelection, previousFocus) || ! guard.ResumeAfterCallback())
        {
            return;
        }
        RefreshAccessibilitySnapshot();
        if (guard.ResumeAfterCallback())
        {
            RequestInvalidate();
        }
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}

std::vector<GridGroupLayoutEntry> Grid::CaptureGroupLayout() const
{
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const IGridModel* const model = _model;
    std::vector<GridGroupLayoutEntry> layout;
    if (! model)
    {
        return layout;
    }

    const std::span<const GridGroupDesc> groups = ResolveOrderedGroups();
    if (! guard.IsCurrent())
    {
        return {};
    }
    layout.reserve(groups.size());
    for (const GridGroupDesc& group : groups)
    {
        layout.push_back(GridGroupLayoutEntry{
            .groupStableId = group.stableId,
            .collapsed     = group.collapsed,
        });
    }
    return layout;
}

void Grid::NotifyDataChanged()
{
    const Failure::Scope outerFailureScope;
    const auto invalidateGeometry = ControlModelQueryAccess::InvalidateGeometry(*this);
    try
    {
        Failure::Scope failureScope;
        ++_modelRevision;
        // W5.4: the hovered row is kept by its index, which may now show another row: the fill fading in lands. The fills fading
        // out go on with their rows' stable ids, at the rows the next paint finds them on (the whole Grid repaints). Every
        // selection look lands (the selection is reconciled with the new rows, as the Tree's looks land at a model change).
        const std::weak_ptr<int> lifetime = GetLifetimeToken(); // a landing's request may let the application destroy the Grid
        LandHoverFills(nullptr, true);
        if (lifetime.expired())
            return;
        LandSelectionLooks();
        if (lifetime.expired())
            return;
        // W5.5: with the layout transition on, the first whole paint after the change glides the rows the last paint drew from
        // their drawn places (it asks the model nothing here). A Grid that moves nothing now (reduced motion, before its first
        // paint, no host, disabled, hidden, out of view) draws the change at once and lands a glide in flight.
        if (_rowGlide)
        {
            const ControlHost* const host = GetHost();
            if (Detail::StateChangeLandsAtOnce(host, *this, MotionClass::Spatial) || ! MotionScheduleAccess::IsSeen(*host, *this))
                LandRowGlide(false);
            else
                _rowGlide->changePending = true;
        }
        IGridModel* const model = _model;
        GridModelQueryGuard guard(*this, lifetime, model);
        _animatedVisibleCells.reset();
        const bool hasGroups = model && model->GetGroupCount() > 0u;
        if (! guard.IsCurrent())
        {
            return;
        }
        const SelectionSnapshot previousSelection   = CaptureSelection();
        const std::optional<uint64_t> previousFocus = _currentRowId;
        if (hasGroups)
        {
            const std::span<const GridGroupDesc> groups = ResolveOrderedGroups();
            if (! guard.IsCurrent())
            {
                return;
            }
            ReconcileSelectionForVisibleRows(groups);
        }
        else
        {
            constexpr std::span<const GridGroupDesc> noGroups;
            ReconcileSelectionForVisibleRows(noGroups);
        }
        if (! guard.IsCurrent())
        {
            return;
        }
        if (model && ! _columnIds.empty())
        {
            const size_t count = model->GetColumnCount();
            if (! guard.IsCurrent())
                return;
            bool changed = count != _columnIds.size();
            for (size_t index = 0u; ! changed && index < count; ++index)
            {
                const auto column = QueryColumn(*model, index);
                if (! guard.IsCurrent())
                    return;
                changed = column.id != _columnIds[index];
            }
            if (changed)
            {
                // Stored widths/order/current-cell indexes belong to the old IDs.
                _columnIds.clear();
                _columnWidths.clear();
                _columnDisplayOrder.clear();
                _columnDisplayIndexByModel.clear();
                _activeColumn.reset();
            }
        }
        if (model && _activeColumn)
        {
            const size_t columnCount = model->GetColumnCount();
            if (! guard.IsCurrent())
            {
                return;
            }
            if (_activeColumn.value() >= columnCount)
            {
                _activeColumn.reset();
            }
        }
        if (! model)
        {
            _activeColumn.reset();
        }
        ClampScrollOffsets();
        if (! guard.IsCurrent())
        {
            return;
        }
        if (! NotifySelectionAndFocusChanges(previousSelection, previousFocus) || ! guard.ResumeAfterCallback())
        {
            return;
        }
        RefreshAccessibilitySnapshot();
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}

GridSelectionModel& Grid::GetSelectionModel() noexcept
{
    return _selectionModel;
}

const GridSelectionModel& Grid::GetSelectionModel() const noexcept
{
    return _selectionModel;
}

void Grid::RefreshAccessibilitySnapshot() const noexcept
{
    if (ControlHost* const host = GetHost())
    {
        RefreshWindowHostAccessibilitySnapshot(host->GetHwnd(), host);
    }
}

GridVisibleWorkMetrics Grid::GetVisibleWorkMetrics() const
{
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const IGridModel* const model = _model;
    GridVisibleWorkMetrics metrics{};
    if (! model)
    {
        return metrics;
    }
    const size_t rowCount = model->GetRowCount();
    if (! guard.IsCurrent() || rowCount == 0u)
    {
        return metrics;
    }
    const size_t columnCount = model->GetColumnCount();
    if (! guard.IsCurrent() || columnCount == 0u)
    {
        return metrics;
    }

    EnsureColumnWidths();
    if (! guard.IsCurrent())
    {
        return metrics;
    }
    const D2D1_RECT_F bodyRect = GetContentRect();
    if (! guard.IsCurrent())
    {
        return metrics;
    }
    if (bodyRect.right <= bodyRect.left || bodyRect.bottom <= bodyRect.top)
    {
        return metrics;
    }

    const std::span<const GridGroupDesc> groups = ResolveOrderedGroups();
    if (! guard.IsCurrent())
    {
        return metrics;
    }
    const std::vector<VisibleBodyItem> visibleBodyItems = BuildVisibleBodyItems(groups);
    if (! guard.IsCurrent())
    {
        return metrics;
    }
    const VisibleColumnSpan visibleColumns = ComputeVisibleColumnSpan(bodyRect.right);

    for (const VisibleBodyItem& item : visibleBodyItems)
    {
        if (item.kind == VisibleBodyItem::Kind::Row)
        {
            ++metrics.visibleRowCount;
        }
        else
        {
            ++metrics.visibleGroupHeaderCount;
        }
    }
    metrics.visibleColumnCount = visibleColumns.endIndex - visibleColumns.beginIndex;
    metrics.visibleCellCount   = metrics.visibleRowCount * static_cast<uint64_t>(metrics.visibleColumnCount);
    GridCellData cellData;
    // W10.3: the cells of pending rows are counted apart and not read (one GetRowRun per run; none without an availability).
    RowRunCursor rowCursor{.availability = RowAvailability()};
    if (rowCursor.availability)
    {
        for (const VisibleBodyItem& item : visibleBodyItems)
        {
            if (item.kind == VisibleBodyItem::Kind::Row)
                rowCursor.lastRow = (std::max)(rowCursor.lastRow, item.rowIndex);
        }
    }
    for (const VisibleBodyItem& item : visibleBodyItems)
    {
        if (item.kind != VisibleBodyItem::Kind::Row)
        {
            continue;
        }
        if (rowCursor.availability)
        {
            const bool pendingRow = rowCursor.IsPending(item.rowIndex);
            if (! guard.IsCurrent())
            {
                return {};
            }
            if (pendingRow)
            {
                metrics.visiblePendingCellCount += static_cast<uint64_t>(visibleColumns.endIndex - visibleColumns.beginIndex);
                continue;
            }
        }

        for (size_t displayIndex = visibleColumns.beginIndex; displayIndex < visibleColumns.endIndex; ++displayIndex)
        {
            ResetGridCellData(cellData);
            model->GetCellData(item.rowIndex, GetModelColumnIndexForDisplayIndex(displayIndex), cellData);
            if (! guard.IsCurrent())
            {
                return {};
            }
            ++metrics.visibleCellDataReadCount;
            if (cellData.kind == GridCellKind::IconText && (! cellData.iconText.empty() || cellData.iconIndex >= 0))
            {
                ++metrics.visibleIconCellCount;
                if (cellData.iconBitmap)
                {
                    ++metrics.visibleBitmapIconCellCount;
                }
            }
            if (! cellData.badgeText.empty())
            {
                ++metrics.visibleBadgeCellCount;
            }
        }
    }
    // The application reads the offset inside the range: the rubber band past an edge is a picture displacement (W5.7 review M7).
    const double verticalExtent     = GetVerticalScrollableExtent();
    const double reportedOffset     = verticalExtent > 0.0 ? std::clamp(_verticalScrollDip, 0.0, verticalExtent) : 0.0;
    metrics.verticalScrollDip       = static_cast<float>(reportedOffset);
    metrics.verticalScrollOffsetDip = reportedOffset;
    metrics.horizontalScrollDip     = _horizontalScrollDip;
    metrics.hasVerticalScrollbar    = verticalExtent > 0.0;
    if (! guard.IsCurrent())
    {
        return {};
    }
    metrics.hasHorizontalScrollbar = GetHorizontalScrollableExtent() > 0.0f;
    if (! guard.IsCurrent())
    {
        return {};
    }
    return metrics;
}

GridCellLayoutMetrics Grid::GetCellLayoutMetrics(const ControlHost& host, size_t rowIndex, size_t columnIndex) const
{
    const Failure::Scope outerFailureScope;
    GridCellLayoutMetrics metrics{};
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const IGridModel* const model = _model;
    if (! model)
    {
        return metrics;
    }
    const size_t rowCount = model->GetRowCount();
    if (! guard.IsCurrent())
    {
        return metrics;
    }
    const size_t columnCount = model->GetColumnCount();
    if (! guard.IsCurrent() || rowIndex >= rowCount || columnIndex >= columnCount)
    {
        return metrics;
    }

    EnsureColumnWidths();
    if (! guard.IsCurrent())
    {
        return metrics;
    }
    const D2D1_RECT_F bodyRect = GetContentRect();
    if (! guard.IsCurrent())
    {
        return metrics;
    }
    if (bodyRect.right <= bodyRect.left || bodyRect.bottom <= bodyRect.top || columnIndex >= _columnWidths.size())
    {
        return metrics;
    }

    const std::span<const GridGroupDesc> groups = ResolveOrderedGroups();
    if (! guard.IsCurrent())
    {
        return metrics;
    }
    const float cellLeft = GetColumnLeftDip(columnIndex);
    if (! guard.IsCurrent())
    {
        return metrics;
    }
    const float rowTopDip                    = bodyRect.top + static_cast<float>(GetRowTopDip(groups, rowIndex) - _verticalScrollDip);
    const D2D1_RECT_F cellRect               = D2D1::RectF(cellLeft, rowTopDip, cellLeft + _columnWidths[columnIndex], rowTopDip + _rowHeightDip);
    const GridColumnDesc* const cachedColumn = ResolveColumnDesc(columnIndex);
    if (! guard.IsCurrent() || ! cachedColumn)
    {
        return metrics;
    }
    // The cache keeps its storage until a refill, which nothing below performs.
    const GridColumnDesc& columnDesc = *cachedColumn;
    GridCellData cellData;
    ResetGridCellData(cellData);
    // W10.3: a pending cell is the place of an empty text cell; its content is not read.
    const bool pendingRow = IsRowContentPending(rowIndex);
    if (! guard.IsCurrent())
    {
        return metrics;
    }
    if (! pendingRow)
    {
        model->GetCellData(rowIndex, columnIndex, cellData);
        if (! guard.IsCurrent())
        {
            return metrics;
        }
    }
    return ComputeCellLayoutMetrics(host, cellRect, columnDesc, cellData);
}

size_t Grid::GetVisibleRowCount() const
{
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const IGridModel* const model = _model;
    if (! model)
    {
        return 0u;
    }
    const size_t rowCount = model->GetRowCount();
    if (! guard.IsCurrent() || rowCount == 0u)
    {
        return 0u;
    }

    const std::span<const GridGroupDesc> groups = ResolveOrderedGroups();
    if (! guard.IsCurrent())
    {
        return 0u;
    }
    size_t visibleRowCount = 0u;
    for (const VisibleBodyItem& item : BuildVisibleBodyItems(groups))
    {
        if (! guard.IsCurrent())
        {
            return 0u;
        }
        if (item.kind == VisibleBodyItem::Kind::Row)
        {
            ++visibleRowCount;
        }
    }

    return visibleRowCount;
}

std::optional<size_t> Grid::GetVisibleRowAt(size_t visibleRowIndex) const
{
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const IGridModel* const model = _model;
    if (! model)
    {
        return std::nullopt;
    }
    const size_t rowCount = model->GetRowCount();
    if (! guard.IsCurrent() || rowCount == 0u)
    {
        return std::nullopt;
    }

    const std::span<const GridGroupDesc> groups = ResolveOrderedGroups();
    if (! guard.IsCurrent())
    {
        return std::nullopt;
    }
    size_t currentVisibleRowIndex = 0u;
    for (const VisibleBodyItem& item : BuildVisibleBodyItems(groups))
    {
        if (! guard.IsCurrent())
        {
            return std::nullopt;
        }
        if (item.kind != VisibleBodyItem::Kind::Row)
        {
            continue;
        }

        if (currentVisibleRowIndex == visibleRowIndex)
        {
            return item.rowIndex;
        }

        ++currentVisibleRowIndex;
    }

    return std::nullopt;
}

std::optional<size_t> Grid::FindVisibleRowOrdinal(size_t rowIndex) const
{
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const IGridModel* const model = _model;
    if (! model)
    {
        return std::nullopt;
    }

    const size_t rowCount = model->GetRowCount();
    if (! guard.IsCurrent())
    {
        return std::nullopt;
    }
    if (rowIndex >= rowCount)
    {
        return std::nullopt;
    }
    const std::span<const GridGroupDesc> groups = ResolveOrderedGroups();
    if (! guard.IsCurrent())
    {
        return std::nullopt;
    }

    size_t visibleOrdinal   = 0u;
    size_t nextUngroupedRow = 0u;
    for (const GridGroupDesc& group : groups)
    {
        if (rowIndex < group.startRowIndex)
        {
            return visibleOrdinal + (rowIndex - nextUngroupedRow);
        }

        if (group.startRowIndex > nextUngroupedRow)
        {
            visibleOrdinal += group.startRowIndex - nextUngroupedRow;
        }

        const size_t groupEnd = group.startRowIndex + group.rowCount;
        if (rowIndex < groupEnd)
        {
            if (group.collapsed)
            {
                return std::nullopt;
            }
            return visibleOrdinal + (rowIndex - group.startRowIndex);
        }

        if (! group.collapsed)
        {
            visibleOrdinal += group.rowCount;
        }
        nextUngroupedRow = groupEnd;
    }

    return visibleOrdinal + (rowIndex - nextUngroupedRow);
}

void Grid::EnsureRowVisible(size_t rowIndex) noexcept
{
    const Failure::Scope outerFailureScope;
    try
    {
        Failure::Scope failureScope;
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        const IGridModel* const model     = _model;
        const GridModelQueryGuard guard(*this, lifetime, model);
        size_t rowCount = 0u;
        if (! model || ! TryControlCallback([&] { rowCount = model->GetRowCount(); }) || ! guard.IsCurrent() || rowIndex >= rowCount)
        {
            return;
        }

        const std::span<const GridGroupDesc> groups = ResolveOrderedGroups();
        if (! guard.IsCurrent())
        {
            return;
        }
        if (! FindVisibleRowOrdinal(rowIndex).has_value() || ! guard.IsCurrent())
        {
            return;
        }

        const D2D1_RECT_F contentRect = GetContentRect();
        if (! guard.IsCurrent())
        {
            return;
        }
        const double viewportHeight = static_cast<double>(std::max(0.0f, contentRect.bottom - contentRect.top));
        const double scrollBefore   = _verticalScrollDip;
        // W10.1: the smallest movement on the list extents. A row taller than the viewport keeps the Grid's rule (its bottom is
        // aligned, and a viewport of 0 moves only to a row above it), where ListOffsetToReveal would align its top.
        Detail::GridRowExtents scratch;
        const Detail::GridRowExtents& rows = ResolveRowExtents(groups, rowCount, scratch);
        const uint64_t item                = rows.ItemOfRow(rowIndex);
        const double rowTop                = rows.list.TopOf(item);
        const double rowExtent             = rows.list.ExtentOf(item);
        if (viewportHeight >= rowExtent)
        {
            _verticalScrollDip = Detail::ListOffsetToReveal(rows.list, item, _verticalScrollDip, viewportHeight);
        }
        else if (rowTop < _verticalScrollDip)
        {
            _verticalScrollDip = rowTop;
        }
        else if (viewportHeight > 0.0 && rowTop + rowExtent > (_verticalScrollDip + viewportHeight))
        {
            _verticalScrollDip = rowTop + rowExtent - viewportHeight;
        }

        ClampScrollOffsets();
        // A scroll repaints the rows whoever asked for it (a programmatic or UI Automation scroll into view).
        if (guard.IsCurrent() && _verticalScrollDip != scrollBefore)
            RequestInvalidate();
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}

size_t Grid::GetVisibleColumnCount() const
{
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const IGridModel* const model = _model;
    if (! model)
    {
        return 0u;
    }
    const size_t columnCount = model->GetColumnCount();
    if (! guard.IsCurrent() || columnCount == 0u)
    {
        return 0u;
    }

    EnsureColumnWidths();
    if (! guard.IsCurrent())
    {
        return 0u;
    }
    const D2D1_RECT_F bodyRect = GetContentRect();
    if (! guard.IsCurrent() || bodyRect.right <= bodyRect.left || bodyRect.bottom <= bodyRect.top)
    {
        return 0u;
    }

    const VisibleColumnSpan visibleColumns = ComputeVisibleColumnSpan(bodyRect.right);
    if (! guard.IsCurrent())
    {
        return 0u;
    }
    return visibleColumns.endIndex - visibleColumns.beginIndex;
}

std::optional<size_t> Grid::GetVisibleColumnAt(size_t visibleColumnIndex) const
{
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const IGridModel* const model = _model;
    if (! model)
    {
        return std::nullopt;
    }
    const size_t columnCount = model->GetColumnCount();
    if (! guard.IsCurrent() || columnCount == 0u)
    {
        return std::nullopt;
    }

    EnsureColumnWidths();
    if (! guard.IsCurrent())
    {
        return std::nullopt;
    }
    const D2D1_RECT_F bodyRect = GetContentRect();
    if (! guard.IsCurrent() || bodyRect.right <= bodyRect.left || bodyRect.bottom <= bodyRect.top)
    {
        return std::nullopt;
    }

    const VisibleColumnSpan visibleColumns = ComputeVisibleColumnSpan(bodyRect.right);
    if (! guard.IsCurrent())
    {
        return std::nullopt;
    }
    const size_t visibleColumnCount = visibleColumns.endIndex - visibleColumns.beginIndex;
    if (visibleColumnIndex >= visibleColumnCount)
    {
        return std::nullopt;
    }

    return GetModelColumnIndexForDisplayIndex(visibleColumns.beginIndex + visibleColumnIndex);
}

std::optional<size_t> Grid::FindVisibleColumnOrdinal(size_t columnIndex) const
{
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const IGridModel* const model = _model;
    if (! model)
    {
        return std::nullopt;
    }
    const size_t columnCount = model->GetColumnCount();
    if (! guard.IsCurrent() || columnIndex >= columnCount)
    {
        return std::nullopt;
    }

    EnsureColumnWidths();
    if (! guard.IsCurrent())
    {
        return std::nullopt;
    }
    const D2D1_RECT_F bodyRect = GetContentRect();
    if (! guard.IsCurrent() || bodyRect.right <= bodyRect.left || bodyRect.bottom <= bodyRect.top)
    {
        return std::nullopt;
    }

    const VisibleColumnSpan visibleColumns = ComputeVisibleColumnSpan(bodyRect.right);
    if (! guard.IsCurrent())
    {
        return std::nullopt;
    }
    for (size_t displayIndex = visibleColumns.beginIndex; displayIndex < visibleColumns.endIndex; ++displayIndex)
    {
        if (GetModelColumnIndexForDisplayIndex(displayIndex) == columnIndex)
        {
            return displayIndex - visibleColumns.beginIndex;
        }
    }

    return std::nullopt;
}

std::optional<size_t> Grid::FindHeaderColumnAtPoint(PointDip pointDip) const noexcept
{
    const Failure::Scope outerFailureScope;
    try
    {
        Failure::Scope failureScope;
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        const IGridModel* const model     = _model;
        const GridModelQueryGuard guard(*this, lifetime, model);
        if (! model)
        {
            return std::nullopt;
        }
        const size_t columnCount = model->GetColumnCount();
        if (! guard.IsCurrent() || columnCount == 0u)
        {
            return std::nullopt;
        }

        const D2D1_POINT_2F point     = pointDip.AsD2D();
        const D2D1_RECT_F bounds      = NormalizeFiniteRect(GetBounds());
        const D2D1_RECT_F contentRect = NormalizeFiniteRect(GetContentRect());
        if (! guard.IsCurrent() || contentRect.top <= bounds.top || point.y < bounds.top || point.y >= contentRect.top)
        {
            return std::nullopt;
        }

        const size_t visibleColumnCount = GetVisibleColumnCount();
        if (! guard.IsCurrent())
        {
            return std::nullopt;
        }
        for (size_t visibleColumnIndex = 0u; visibleColumnIndex < visibleColumnCount; ++visibleColumnIndex)
        {
            const std::optional<size_t> columnIndex = GetVisibleColumnAt(visibleColumnIndex);
            if (! guard.IsCurrent())
            {
                return std::nullopt;
            }
            if (! columnIndex)
            {
                continue;
            }

            const std::optional<D2D1_RECT_F> headerRect = GetVisibleColumnHeaderRect(columnIndex.value());
            if (! guard.IsCurrent())
            {
                return std::nullopt;
            }
            if (headerRect && PointInRect(headerRect.value(), point))
            {
                return columnIndex;
            }
        }
        return std::nullopt;
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}

std::optional<size_t> Grid::FindRowAtPoint(PointDip pointDip) const noexcept
{
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const IGridModel* const model = _model;
    if (! model)
    {
        return std::nullopt;
    }
    const size_t rowCount = model->GetRowCount();
    if (! guard.IsCurrent() || rowCount == 0u)
    {
        return std::nullopt;
    }

    const HitInfo hit = HitTestPoint(pointDip);
    if (! guard.IsCurrent() || hit.zone != HitZone::Cell)
    {
        return std::nullopt;
    }

    return hit.rowIndex;
}

std::optional<std::pair<size_t, size_t>> Grid::FindCellAtPoint(PointDip pointDip) const noexcept
{
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const IGridModel* const model = _model;
    if (! model)
    {
        return std::nullopt;
    }
    const size_t rowCount = model->GetRowCount();
    if (! guard.IsCurrent() || rowCount == 0u)
    {
        return std::nullopt;
    }
    const size_t columnCount = model->GetColumnCount();
    if (! guard.IsCurrent() || columnCount == 0u)
    {
        return std::nullopt;
    }

    const HitInfo hit = HitTestPoint(pointDip);
    if (! guard.IsCurrent() || hit.zone != HitZone::Cell)
    {
        return std::nullopt;
    }

    return std::make_pair(hit.rowIndex, hit.columnIndex);
}

std::optional<D2D1_RECT_F> Grid::GetVisibleColumnHeaderRect(size_t columnIndex) const
{
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const IGridModel* const model = _model;
    if (! model)
    {
        return std::nullopt;
    }
    const size_t columnCount = model->GetColumnCount();
    if (! guard.IsCurrent() || columnIndex >= columnCount)
    {
        return std::nullopt;
    }

    if (! FindVisibleColumnOrdinal(columnIndex))
    {
        return std::nullopt;
    }
    if (! guard.IsCurrent())
    {
        return std::nullopt;
    }

    EnsureColumnWidths();
    if (! guard.IsCurrent())
    {
        return std::nullopt;
    }
    const D2D1_RECT_F bounds      = NormalizeFiniteRect(GetBounds());
    const D2D1_RECT_F contentRect = NormalizeFiniteRect(GetContentRect());
    if (! guard.IsCurrent() || contentRect.top <= bounds.top || columnIndex >= _columnWidths.size())
    {
        return std::nullopt;
    }

    const float headerLeftDip = GetColumnLeftDip(columnIndex);
    if (! guard.IsCurrent())
    {
        return std::nullopt;
    }
    const D2D1_RECT_F headerViewport = D2D1::RectF(bounds.left, bounds.top, contentRect.right, contentRect.top);
    const D2D1_RECT_F clippedRect =
        ClipRectToRect(D2D1::RectF(headerLeftDip, bounds.top, headerLeftDip + _columnWidths[columnIndex], contentRect.top), headerViewport);
    if (! IsNonEmptyRect(clippedRect))
    {
        return std::nullopt;
    }

    return clippedRect;
}

std::optional<D2D1_RECT_F> Grid::GetVisibleDisplayColumnHeaderRect(size_t displayIndex) const
{
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    EnsureColumnWidths();
    if (! guard.IsCurrent() || ! _model || displayIndex >= _columnDisplayOrder.size())
    {
        return std::nullopt;
    }

    const auto rect = GetVisibleColumnHeaderRect(GetModelColumnIndexForDisplayIndex(displayIndex));
    return guard.IsCurrent() ? rect : std::nullopt;
}

std::optional<D2D1_RECT_F> Grid::GetVisibleRowRect(size_t rowIndex) const
{
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const IGridModel* const model = _model;
    if (! model)
    {
        return std::nullopt;
    }
    const size_t rowCount = model->GetRowCount();
    if (! guard.IsCurrent() || rowIndex >= rowCount)
    {
        return std::nullopt;
    }

    const std::span<const GridGroupDesc> groups = ResolveOrderedGroups();
    if (! guard.IsCurrent())
    {
        return std::nullopt;
    }
    const D2D1_RECT_F bodyRect = GetContentRect();
    if (! guard.IsCurrent())
    {
        return std::nullopt;
    }
    for (const VisibleBodyItem& item : BuildVisibleBodyItems(groups))
    {
        if (! guard.IsCurrent())
        {
            return std::nullopt;
        }
        if (item.kind == VisibleBodyItem::Kind::Row && item.rowIndex == rowIndex)
        {
            const D2D1_RECT_F clippedRect = ClipRectToRect(item.rectDip, bodyRect);
            if (! IsNonEmptyRect(clippedRect))
            {
                return std::nullopt;
            }

            return clippedRect;
        }
    }

    return std::nullopt;
}

std::optional<D2D1_RECT_F> Grid::GetVisibleCellRect(size_t rowIndex, size_t columnIndex) const
{
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const IGridModel* const model = _model;
    if (! model)
    {
        return std::nullopt;
    }
    const size_t rowCount = model->GetRowCount();
    if (! guard.IsCurrent())
    {
        return std::nullopt;
    }
    const size_t columnCount = model->GetColumnCount();
    if (! guard.IsCurrent() || rowIndex >= rowCount || columnIndex >= columnCount)
    {
        return std::nullopt;
    }

    if (! FindVisibleRowOrdinal(rowIndex) || ! FindVisibleColumnOrdinal(columnIndex))
    {
        return std::nullopt;
    }
    if (! guard.IsCurrent())
    {
        return std::nullopt;
    }

    EnsureColumnWidths();
    if (! guard.IsCurrent())
    {
        return std::nullopt;
    }
    const D2D1_RECT_F bodyRect = GetContentRect();
    if (! guard.IsCurrent() || bodyRect.right <= bodyRect.left || bodyRect.bottom <= bodyRect.top || columnIndex >= _columnWidths.size())
    {
        return std::nullopt;
    }

    const std::span<const GridGroupDesc> groups = ResolveOrderedGroups();
    if (! guard.IsCurrent())
    {
        return std::nullopt;
    }
    const float cellLeft = GetColumnLeftDip(columnIndex);
    if (! guard.IsCurrent())
    {
        return std::nullopt;
    }
    const float rowTopDip = bodyRect.top + static_cast<float>(GetRowTopDip(groups, rowIndex) - _verticalScrollDip);
    const D2D1_RECT_F clippedRect =
        ClipRectToRect(D2D1::RectF(cellLeft, rowTopDip, cellLeft + _columnWidths[columnIndex], rowTopDip + _rowHeightDip), bodyRect);
    if (! IsNonEmptyRect(clippedRect))
    {
        return std::nullopt;
    }

    return clippedRect;
}

bool Grid::IsRowSelected(size_t rowIndex) const noexcept
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const IGridModel* const model     = _model;
    const GridModelQueryGuard guard(*this, lifetime, model);
    size_t rowCount = 0u;
    if (! model || ! TryControlCallback([&] { rowCount = model->GetRowCount(); }) || ! guard.IsCurrent() || rowIndex >= rowCount)
    {
        return false;
    }
    const uint64_t rowId = model->GetStableRowId(rowIndex);
    return guard.IsCurrent() && _selectionModel.IsSelected(rowId);
}

std::optional<size_t> Grid::GetPrimarySelectedRow() const noexcept
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const IGridModel* const model     = _model;
    const GridModelQueryGuard guard(*this, lifetime, model);
    if (! model || _selectionModel.GetCount() == 0u)
    {
        return std::nullopt;
    }

    if (_currentRowId && _selectionModel.IsSelected(_currentRowId.value()))
    {
        const std::optional<size_t> currentRow = model->FindRowByStableId(_currentRowId.value());
        if (! guard.IsCurrent())
        {
            return std::nullopt;
        }
        if (currentRow)
        {
            return currentRow;
        }
    }

    const auto selection = _selectionModel.GetOrderedSelection();
    if (selection.empty())
    {
        return std::nullopt;
    }
    const std::optional<size_t> resolved = model->FindRowByStableId(selection.back());
    return guard.IsCurrent() ? resolved : std::nullopt;
}

std::optional<uint64_t> Grid::GetFocusedRowId() const noexcept
{
    return _currentRowId;
}

void Grid::SetFocusedRowId(std::optional<uint64_t> rowId) noexcept
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const IGridModel* const model     = _model;
    const GridModelQueryGuard guard(*this, lifetime, model);
    std::optional<size_t> focusedIndex;
    if (rowId && (! model || ! (focusedIndex = model->FindRowByStableId(*rowId))))
    {
        rowId.reset();
    }
    if (! guard.IsCurrent())
    {
        return;
    }
    const bool changed = _currentRowId != rowId;
    _currentRowId      = rowId;
    _focusedRowIndex   = rowId ? focusedIndex : std::nullopt;
    RefreshAccessibilitySnapshot();
    // Event delivery may run application code; the repaint only needs the same grid.
    if (changed && guard.IsBindingCurrent())
    {
        RequestInvalidate();
    }
}

#if DXUI_ENABLE_DIAGNOSTICS
bool Grid::DebugHitTestPoint(PointDip pointDip, GridDebugHitInfo& out) const noexcept
{
    const Failure::Scope outerFailureScope;
    out = {};
    if (! _model)
    {
        return false;
    }

    const HitInfo hit    = HitTestPoint(pointDip);
    out.zone             = static_cast<uint32_t>(hit.zone);
    out.rowIndex         = hit.rowIndex;
    out.groupIndex       = hit.groupIndex;
    out.columnIndex      = hit.columnIndex;
    out.rectDip          = hit.rectDip;
    out.onScrollbarThumb = hit.onScrollbarThumb;
    out.isHeaderResize   = hit.zone == HitZone::HeaderResize;
    return true;
}

Grid::GridDebugPointerState Grid::DebugGetPointerState() const noexcept
{
    return GridDebugPointerState{
        .headerResizeDownCount                         = _debugHeaderResizeDownCount,
        .resizeMoveCount                               = _debugResizeMoveCount,
        .resizeActive                                  = _pointerGesture.IsColumnResize(),
        .lastResizeDeltaDip                            = _debugLastResizeDeltaDip,
        .lastResizeWidthDip                            = _debugLastResizeWidthDip,
        .pressedHeaderActive                           = _pointerGesture.IsHeaderPress(),
        .pressedHeaderColumn                           = _pointerGesture.IsHeaderPress() ? _pointerGesture.column : 0u,
        .reorderActive                                 = _pointerGesture.IsHeaderReorder(),
        .reorderColumn                                 = _pointerGesture.IsHeaderReorder() ? _pointerGesture.column : 0u,
        .reorderTargetDisplayIndex                     = _pointerGesture.IsHeaderReorder() ? _pointerGesture.targetDisplayIndex : 0u,
        .headerReorderStartCount                       = _debugHeaderReorderStartCount,
        .headerReorderCommitCount                      = _debugHeaderReorderCommitCount,
        .headerReorderNoOpCount                        = _debugHeaderReorderNoOpCount,
        .lastHeaderReorderColumn                       = _debugLastHeaderReorderColumn,
        .lastHeaderReorderFromDisplayIndex             = _debugLastHeaderReorderFromDisplayIndex,
        .lastHeaderReorderRawTargetDisplayIndex        = _debugLastHeaderReorderRawTargetDisplayIndex,
        .lastHeaderReorderNormalizedTargetDisplayIndex = _debugLastHeaderReorderNormalizedTargetDisplayIndex,
    };
}

bool Grid::DebugGetRowVisualState(const ThemePalette& theme, size_t rowIndex, GridDebugRowVisualState& out) const noexcept
{
    const ControlHost* const host = GetHost();
    return DebugGetRowVisualState(theme, rowIndex, host && host->IsKeyboardFocusVisible(), out);
}

bool Grid::DebugGetRowVisualState(const ThemePalette& theme, size_t rowIndex, bool keyboardFocusVisible, GridDebugRowVisualState& out) const noexcept
{
    const Failure::Scope outerFailureScope;
    out                               = {};
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const IGridModel* const model     = _model;
    const GridModelQueryGuard guard(*this, lifetime, model);
    size_t rowCount = 0u;
    if (! model || ! TryControlCallback([&] { rowCount = model->GetRowCount(); }) || ! guard.IsCurrent() || rowIndex >= rowCount)
    {
        return false;
    }

    const uint64_t rowId = model->GetStableRowId(rowIndex);
    if (! guard.IsCurrent())
    {
        return false;
    }
    const bool rowSelected = _selectionModel.IsSelected(rowId);
    // W10.3: a pending row's style is not read; the placeholder's colours are reported with the row's own.
    const ModelRowState rowState = GetRowContentState(rowIndex);
    if (! guard.IsCurrent())
    {
        return false;
    }
    GridRowStyle style{};
    if (rowState == ModelRowState::Ready && (! TryControlCallback([&] { style = model->GetRowStyle(rowIndex); }) || ! guard.IsCurrent()))
    {
        return false;
    }
    GridResolvedRowVisuals visuals =
        ResolveGridRowVisuals(theme, style, rowIndex, rowSelected, HasFocus(), _hoveredRow && _hoveredRow.value() == rowIndex, _visualMode);
    const bool current = _currentRowId && *_currentRowId == rowId;
    ResolveGridRowFocus(theme, rowSelected, current, HasFocus(), current && HasFocus() && keyboardFocusVisible, visuals);
    const GridProgressVisualStyle progressStyle = ResolveGridProgressVisualStyle(theme, visuals.fill, visuals.text, rowSelected);
    out.fillArgb                                = PackColor(visuals.fill);
    out.textArgb                                = PackColor(visuals.text);
    out.iconArgb                                = PackColor(ResolveListIconColor(theme, visuals.text, rowSelected));
    out.busyArgb                                = PackColor(ResolveGridBusyColor(theme, visuals.text, rowSelected));
    out.progressTrackArgb                       = PackColor(progressStyle.track);
    out.progressFillArgb                        = PackColor(progressStyle.fill);
    out.focusArgb                               = visuals.showFocus ? PackColor(visuals.focus) : 0u;
    out.usesRainbow                             = visuals.usesRainbow;
    out.selected                                = rowSelected;
    out.current                                 = current;
    out.showFocus                               = visuals.showFocus;
    if (rowState != ModelRowState::Ready)
    {
        const GridPlaceholderVisualStyle placeholder =
            ResolveGridPlaceholderVisualStyle(theme,
                                              CompositeOverBackground(visuals.fill, ResolveGridSurfaceVisualStyle(theme).fill),
                                              visuals.text,
                                              rowSelected,
                                              rowState == ModelRowState::Failed);
        out.pending                = true;
        out.failed                 = rowState == ModelRowState::Failed;
        out.placeholderFillArgb    = placeholder.fill.a > 0.0f ? PackColor(placeholder.fill) : 0u;
        out.placeholderOutlineArgb = placeholder.outline.a > 0.0f ? PackColor(placeholder.outline) : 0u;
    }
    if (! TryControlCallback([&] { EnsureColumnWidths(); }) || ! guard.IsCurrent())
    {
        return false;
    }
    out.showCurrentCell = visuals.showFocus && _showCurrentCell && _activeColumn && *_activeColumn < _columnWidths.size() && _columnDisplayOrder.size() > 1u;
    return true;
}

bool Grid::DebugGetCellVisualState(const ThemePalette& theme, size_t rowIndex, size_t columnIndex, GridDebugCellVisualState& out) const noexcept
{
    const Failure::Scope outerFailureScope;
    out                               = {};
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const IGridModel* const model     = _model;
    const GridModelQueryGuard guard(*this, lifetime, model);
    size_t rowCount    = 0u;
    size_t columnCount = 0u;
    if (! model || ! TryControlCallback([&] { rowCount = model->GetRowCount(); }) || ! guard.IsCurrent() || rowIndex >= rowCount ||
        ! TryControlCallback([&] { columnCount = model->GetColumnCount(); }) || ! guard.IsCurrent() || columnIndex >= columnCount)
    {
        return false;
    }

    // W10.3: a pending cell is read as nothing: no cell data, no row style; the placeholder's colours stand in.
    const ModelRowState rowState = GetRowContentState(rowIndex);
    if (! guard.IsCurrent())
    {
        return false;
    }
    const bool rowReady = rowState == ModelRowState::Ready;
    GridCellData cellData{};
    if (rowReady && (! TryControlCallback([&] { model->GetCellData(rowIndex, columnIndex, cellData); }) || ! guard.IsCurrent()))
    {
        return false;
    }

    const uint64_t rowId = model->GetStableRowId(rowIndex);
    if (! guard.IsCurrent())
    {
        return false;
    }
    const bool selected = _selectionModel.IsSelected(rowId);
    const bool hovered  = _hoveredRow && _hoveredRow.value() == rowIndex;
    GridRowStyle rowStyle{};
    if (rowReady && (! TryControlCallback([&] { rowStyle = model->GetRowStyle(rowIndex); }) || ! guard.IsCurrent()))
    {
        return false;
    }
    if (! rowReady)
    {
        const GridResolvedRowVisuals pendingVisuals = ResolveGridRowVisuals(theme, rowStyle, rowIndex, selected, HasFocus(), hovered, _visualMode);
        const GridPlaceholderVisualStyle placeholder =
            ResolveGridPlaceholderVisualStyle(theme,
                                              CompositeOverBackground(pendingVisuals.fill, ResolveGridSurfaceVisualStyle(theme).fill),
                                              pendingVisuals.text,
                                              selected,
                                              rowState == ModelRowState::Failed);
        out.pending                = true;
        out.failed                 = rowState == ModelRowState::Failed;
        out.placeholderFillArgb    = placeholder.fill.a > 0.0f ? PackColor(placeholder.fill) : 0u;
        out.placeholderOutlineArgb = placeholder.outline.a > 0.0f ? PackColor(placeholder.outline) : 0u;
        out.selected               = selected;
        return true;
    }
    const GridResolvedRowVisuals rowVisuals = ResolveGridRowVisuals(theme, rowStyle, rowIndex, selected, HasFocus(), hovered, _visualMode);
    const GridResolvedCellVisuals visuals   = ResolveGridCellVisuals(theme, rowVisuals, selected, hovered, cellData);

    if (visuals.checkbox.has_value())
    {
        out.hasCheckbox                 = true;
        out.checkboxIndicatorFillArgb   = PackColor(visuals.checkbox->indicatorFill);
        out.checkboxIndicatorBorderArgb = PackColor(visuals.checkbox->indicatorBorder);
        out.checkboxCheckArgb           = PackColor(visuals.checkbox->check);
    }

    if (cellData.kind == GridCellKind::IconText && (! cellData.iconText.empty() || cellData.iconIndex >= 0))
    {
        out.hasIcon          = true;
        out.iconUsesIconFont = IconTextUsesIconFont(cellData.iconText);
    }

    if (visuals.swatch.has_value())
    {
        out.hasSwatch        = true;
        out.swatchFillArgb   = PackColor(visuals.swatch->fill);
        out.swatchBorderArgb = PackColor(visuals.swatch->border);
    }

    if (visuals.badge.has_value())
    {
        out.hasBadge      = true;
        out.badgeFillArgb = PackColor(visuals.badge->fill);
        out.badgeTextArgb = PackColor(visuals.badge->text);
    }

    out.selected = selected;
    return true;
}

GridSortGlyphVisualState Grid::DebugGetSortGlyphVisualState(const ThemePalette& theme, size_t columnIndex, uint64_t nowTickMs) const noexcept
{
    // The glyph's progress on the animation clock at nowTickMs (W5.4: the motion block's field; 1 at rest).
    const float progress = (! _motion || _motion->sortGlyph.IsAtRest()) ? 1.0f : _motion->sortGlyph.Sample(Detail::AnimationClockUs(nowTickMs)).value;
    return ResolveSortGlyphVisualState(theme, columnIndex, progress);
}

GridScrollbarVisualState Grid::DebugGetScrollbarVisualState(const ThemePalette& theme) const noexcept
{
    GridScrollbarVisualState state{};
    state.verticalTrackRect       = GetVerticalScrollbarRect();
    state.verticalThumbRect       = GetVerticalThumbRect();
    state.horizontalTrackRect     = GetHorizontalScrollbarRect();
    state.horizontalThumbRect     = GetHorizontalThumbRect();
    state.hasVerticalScrollbar    = IsNonEmptyRect(state.verticalTrackRect);
    state.hasHorizontalScrollbar  = IsNonEmptyRect(state.horizontalTrackRect);
    state.verticalTrackHovered    = _verticalScrollbarHotPart == ScrollbarHotPart::Track;
    state.verticalThumbHovered    = _verticalScrollbarHotPart == ScrollbarHotPart::Thumb;
    state.horizontalTrackHovered  = _horizontalScrollbarHotPart == ScrollbarHotPart::Track;
    state.horizontalThumbHovered  = _horizontalScrollbarHotPart == ScrollbarHotPart::Thumb;
    state.verticalThumbDragging   = _pointerGesture.IsVerticalThumbDrag();
    state.horizontalThumbDragging = _pointerGesture.IsHorizontalThumbDrag();
    const ScrollbarAnimationTargets verticalTargets =
        ResolveScrollbarAnimationTargets(state.verticalTrackHovered, state.verticalThumbHovered, state.verticalThumbDragging);
    const ScrollbarAnimationTargets horizontalTargets =
        ResolveScrollbarAnimationTargets(state.horizontalTrackHovered, state.horizontalThumbHovered, state.horizontalThumbDragging);
    // W5.4: the motion block's fields on the host's animation clock while they move.
    const ControlHost* const host = GetHost();
    const MotionPolicy policy     = Detail::ThemeMotionPolicy(theme);
    const auto shown              = [&](Detail::AnimatedFloat Motion::* field, float target) noexcept
    { return ! policy.Allows(MotionClass::Fade) ? target : ShownScrollbarHot(host, _motion ? &((*_motion).*field) : nullptr, target); };
    state.verticalTrackHotProgress   = shown(&Motion::verticalTrackHot, verticalTargets.track);
    state.verticalThumbHotProgress   = shown(&Motion::verticalThumbHot, verticalTargets.thumb);
    state.horizontalTrackHotProgress = shown(&Motion::horizontalTrackHot, horizontalTargets.track);
    state.horizontalThumbHotProgress = shown(&Motion::horizontalThumbHot, horizontalTargets.thumb);

    const ResolvedScrollbarVisuals verticalVisuals =
        ResolveScrollbarVisuals(theme, verticalTargets, state.verticalTrackHotProgress, state.verticalThumbHotProgress);
    const ResolvedScrollbarVisuals horizontalVisuals =
        ResolveScrollbarVisuals(theme, horizontalTargets, state.horizontalTrackHotProgress, state.horizontalThumbHotProgress);
    state.verticalTrackArgb   = PackColor(verticalVisuals.track);
    state.verticalThumbArgb   = PackColor(verticalVisuals.thumb);
    state.horizontalTrackArgb = PackColor(horizontalVisuals.track);
    state.horizontalThumbArgb = PackColor(horizontalVisuals.thumb);
    return state;
}
#endif

bool Grid::RequestSelectRow(size_t rowIndex, UINT modifiers)
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    IGridModel* const model           = _model;
    const GridModelQueryGuard guard(*this, lifetime, model);
    if (! model || ! IsEnabled())
    {
        return false;
    }
    const size_t rowCount = model->GetRowCount();
    if (! guard.IsCurrent())
    {
        return false;
    }
    if (rowIndex >= rowCount)
    {
        return false;
    }
    const std::optional<size_t> ordinal = FindVisibleRowOrdinal(rowIndex);
    if (! guard.IsCurrent() || ! ordinal)
    {
        return false;
    }

    // The caller revalidates its element when the selection delegate or UI Automation publication destroys this grid.
    return SelectRow(rowIndex, modifiers);
}

bool Grid::RequestAddRowSelection(size_t rowIndex)
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    IGridModel* const model           = _model;
    GridModelQueryGuard guard(*this, lifetime, model);
    if (! model || ! IsEnabled())
    {
        return false;
    }
    const size_t rowCount = model->GetRowCount();
    if (! guard.IsCurrent() || rowIndex >= rowCount)
    {
        return false;
    }
    const std::optional<size_t> ordinal = FindVisibleRowOrdinal(rowIndex);
    if (! guard.IsCurrent() || ! ordinal)
    {
        return false;
    }

    const uint64_t rowId = model->GetStableRowId(rowIndex);
    if (! guard.IsCurrent())
    {
        return false;
    }
    const SelectionSnapshot previousSelection = CaptureSelection();
    const SelectionLooksBefore looksBefore    = CaptureSelectionLooks(); // W5.4: the rows around the view before the change
    if (! guard.IsCurrent())
    {
        return false;
    }
    if (_selectionMode == GridSelectionMode::Single)
    {
        if (_selectionModel.GetCount() != 0u && ! _selectionModel.IsSelected(rowId))
        {
            return false;
        }
        if (_selectionModel.GetCount() == 0u)
        {
            _selectionModel.SetSingle(rowId);
        }
    }
    else if (! _selectionModel.IsSelected(rowId))
    {
        const auto previousAnchor = _selectionModel.GetAnchor();
        _selectionModel.Toggle(rowId);
        _selectionModel.SetAnchor(previousAnchor);
    }

    const std::optional<uint64_t> previousFocus = _currentRowId;
    _currentRowId                               = rowId;
    _focusedRowIndex                            = rowIndex;
    EnsureRowVisible(rowIndex);
    // Selection has committed. A callback may arrange sibling detail controls; only owner/model rebinding retires this action.
    if (! guard.IsBindingCurrent())
    {
        return false;
    }
    // W5.4: the row that joined moves its look in, at the scroll that revealed it.
    if (previousSelection.epoch != _selectionModel.GetEpoch())
    {
        MoveSelectionLooks(looksBefore);
        if (! guard.ResumeAfterCallback())
            return false;
    }
    if (! NotifySelectionAndFocusChanges(previousSelection, previousFocus) || ! guard.ResumeAfterCallback())
    {
        return false;
    }
    RefreshAccessibilitySnapshot();
    if (! guard.ResumeAfterCallback())
        return false;
    if (ControlHost* host = GetHost())
    {
        Invalidate(*host);
    }
    return true;
}

bool Grid::RequestRemoveRowSelection(size_t rowIndex)
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    IGridModel* const model           = _model;
    GridModelQueryGuard guard(*this, lifetime, model);
    if (! IsEnabled() || ! model)
    {
        return false;
    }

    const size_t rowCount = model->GetRowCount();
    if (! guard.IsCurrent() || rowIndex >= rowCount)
    {
        return false;
    }
    const std::optional<size_t> ordinal = FindVisibleRowOrdinal(rowIndex);
    if (! guard.IsCurrent() || ! ordinal)
    {
        return false;
    }
    const uint64_t rowId = model->GetStableRowId(rowIndex);
    if (! guard.IsCurrent())
    {
        return false;
    }
    if (! _selectionModel.IsSelected(rowId))
    {
        return true;
    }

    const SelectionSnapshot previousSelection = CaptureSelection();
    const SelectionLooksBefore looksBefore    = CaptureSelectionLooks(); // W5.4: the rows around the view before the change
    if (! guard.IsCurrent())
    {
        return false;
    }
    const auto previousAnchor = _selectionModel.GetAnchor();
    if (_selectionMode == GridSelectionMode::Single || _selectionModel.GetCount() <= 1u)
    {
        _selectionModel.Clear();
    }
    else
    {
        _selectionModel.Toggle(rowId);
    }
    _selectionModel.SetAnchor(previousAnchor);
    MoveSelectionLooks(looksBefore); // the row's look moves out
    if (! guard.IsCurrent())
        return false;
    RequestInvalidate(); // the row's highlight goes (see SelectRow)
    if (! guard.ResumeAfterCallback())
        return false;

    // The delegate may rebuild the controls and destroy this grid; the caller revalidates its element.
    if (! NotifySelectionAndFocusChanges(previousSelection, _currentRowId) || ! guard.ResumeAfterCallback())
    {
        return false;
    }
    RefreshAccessibilitySnapshot();

    return guard.ResumeAfterCallback();
}

bool Grid::RequestFocusRow(size_t rowIndex)
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    IGridModel* const model           = _model;
    GridModelQueryGuard guard(*this, lifetime, model);
    if (! IsEnabled() || ! model)
    {
        return false;
    }
    const size_t rowCount = model->GetRowCount();
    if (! guard.IsCurrent() || rowIndex >= rowCount)
    {
        return false;
    }
    const std::optional<size_t> ordinal = FindVisibleRowOrdinal(rowIndex);
    if (! guard.IsCurrent() || ! ordinal)
    {
        return false;
    }

    const std::optional<uint64_t> previousFocus = _currentRowId;
    const uint64_t rowId                        = model->GetStableRowId(rowIndex);
    if (! guard.IsCurrent())
    {
        return false;
    }
    _currentRowId    = rowId;
    _focusedRowIndex = rowIndex;
    EnsureRowVisible(rowIndex);
    if (! guard.IsCurrent())
    {
        return false;
    }
    if (_delegate && previousFocus != _currentRowId)
    {
        if (! TryControlCallback([&] { _delegate->OnGridFocusedRowChanged(*this, _currentRowId); }) || ! guard.ResumeAfterCallback())
        {
            return false;
        }
    }
    RefreshAccessibilitySnapshot();
    if (! guard.ResumeAfterCallback())
        return false;
    if (ControlHost* host = GetHost())
    {
        Invalidate(*host);
    }
    return true;
}

bool Grid::RequestFocusCell(size_t rowIndex, size_t columnIndex)
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    IGridModel* const model           = _model;
    GridModelQueryGuard guard(*this, lifetime, model);
    if (! IsEnabled() || ! model)
    {
        return false;
    }
    const size_t rowCount = model->GetRowCount();
    if (! guard.IsCurrent() || rowIndex >= rowCount)
    {
        return false;
    }
    const size_t columnCount = model->GetColumnCount();
    if (! guard.IsCurrent() || columnIndex >= columnCount)
    {
        return false;
    }
    const std::optional<size_t> ordinal = FindVisibleRowOrdinal(rowIndex);
    if (! guard.IsCurrent() || ! ordinal)
    {
        return false;
    }
    const uint64_t rowId = model->GetStableRowId(rowIndex);
    if (! guard.IsCurrent())
    {
        return false;
    }
    std::wstring columnId;
    if (! TryControlCallback([&] { columnId = QueryColumn(*model, columnIndex).id; }) || ! guard.IsCurrent())
    {
        return false;
    }

    _activeColumn = columnIndex;
    if (! RevealColumn(columnIndex) || ! guard.IsCurrent() || ! RequestFocusRow(rowIndex) || ! guard.ResumeAfterCallback())
    {
        return false;
    }

    // The row-focus callback may reorder model rows or columns or reset transient Grid state. Revalidate the requested
    // cell before restoring its column and revealing it again.
    const size_t currentColumnCount = model->GetColumnCount();
    if (! guard.IsCurrent() || columnIndex >= currentColumnCount)
    {
        return false;
    }
    std::wstring currentColumnId;
    if (! TryControlCallback([&] { currentColumnId = QueryColumn(*model, columnIndex).id; }) || ! guard.IsCurrent() || currentColumnId != columnId)
    {
        return false;
    }
    const std::optional<size_t> currentRow = model->FindRowByStableId(rowId);
    if (! guard.IsCurrent() || ! currentRow)
    {
        return false;
    }
    const std::optional<size_t> currentOrdinal = FindVisibleRowOrdinal(*currentRow);
    if (! guard.IsCurrent() || ! currentOrdinal || _currentRowId != rowId)
    {
        return false;
    }

    _activeColumn    = columnIndex;
    _showCurrentCell = true;
    if (! RevealColumn(columnIndex) || ! guard.IsCurrent())
    {
        return false;
    }
    RefreshAccessibilitySnapshot();
    if (! guard.ResumeAfterCallback())
    {
        return false;
    }
    if (ControlHost* host = GetHost())
    {
        Invalidate(*host);
    }
    return true;
}

void ControlModelQueryAccess::RevealGridItem(Grid& grid, size_t rowIndex, std::optional<size_t> columnIndex)
{
    const GridModelQueryGuard guard(grid, grid.GetLifetimeToken(), grid.GetModel());
    grid.EnsureRowVisible(rowIndex);
    if (columnIndex && guard.IsCurrent())
        static_cast<void>(grid.RevealColumn(*columnIndex));
}

ControlModelQueryAccess::GridVerticalProbe ControlModelQueryAccess::ProbeGridVertical(const Grid& grid, size_t rowIndex, double offsetDip)
{
    GridVerticalProbe probe;
    const std::span<const GridGroupDesc> groups = grid.ResolveOrderedGroups();
    const D2D1_RECT_F bodyRect                  = grid.GetContentRect(groups);
    probe.rowTopDip                             = grid.GetRowTopDip(groups, rowIndex);
    probe.bodyHeightDip                         = grid.GetBodyContentHeight(groups);
    probe.viewportTopDip                        = bodyRect.top;
    probe.viewportDip                           = static_cast<double>(std::max(0.0f, bodyRect.bottom - bodyRect.top));
    probe.rawExtentDip                          = grid.GetRawVerticalScrollableExtent(groups);
    probe.alignedExtentDip                      = grid.GetVerticalScrollableExtent(groups);
    probe.restingOffsetDip                      = grid.NormalizeVerticalScrollOffset(offsetDip, groups);
    for (const Grid::VisibleBodyItem& item : grid.BuildVisibleBodyItems(groups, bodyRect))
    {
        probe.items.push_back(GridVerticalProbe::Item{.header     = item.kind == Grid::VisibleBodyItem::Kind::GroupHeader,
                                                      .rowIndex   = item.rowIndex,
                                                      .groupIndex = item.groupIndex,
                                                      .topDip     = item.rectDip.top,
                                                      .bottomDip  = item.rectDip.bottom});
    }
    if (const Detail::GridRowExtents* rows = grid._groupLayoutCache.rows.get())
        probe.rowExtentsBytes = sizeof(Detail::GridRowExtents) + rows->list.HeapBytes() + (rows->ownPrefix ? (rows->groups.size() + 1u) * sizeof(size_t) : 0u);
    probe.groupLayoutBytes =
        (grid._groupLayoutCache.groups.capacity() * sizeof(GridGroupDesc)) + (grid._groupLayoutCache.collapsedRowsBefore.capacity() * sizeof(size_t));
    return probe;
}

bool Grid::RevealColumn(size_t columnIndex)
{
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    EnsureColumnWidths();
    if (! guard.IsCurrent())
    {
        return false;
    }
    const D2D1_RECT_F viewport = GetContentRect();
    if (! guard.IsCurrent())
    {
        return false;
    }
    const float viewportWidth = viewport.right - viewport.left;
    if (viewportWidth <= 0.0f || columnIndex >= _columnWidths.size())
    {
        return true;
    }

    const float cellLeft = GetColumnLeftDip(columnIndex);
    if (! guard.IsCurrent())
    {
        return false;
    }
    const float cellRight = cellLeft + _columnWidths[columnIndex];
    float scrollDip       = _horizontalScrollDip;
    if (_columnWidths[columnIndex] >= viewportWidth)
    {
        // Align the logical leading edge: left in LTR and right in RTL.
        scrollDip += IsRightToLeft() ? viewport.right - cellRight : cellLeft - viewport.left;
    }
    else if (cellLeft < viewport.left)
    {
        scrollDip += IsRightToLeft() ? viewport.left - cellLeft : cellLeft - viewport.left;
    }
    else if (cellRight > viewport.right)
    {
        scrollDip += IsRightToLeft() ? viewport.right - cellRight : cellRight - viewport.right;
    }
    const float horizontalExtent = GetHorizontalScrollableExtent();
    if (! guard.IsCurrent())
    {
        return false;
    }
    const float scrollBefore = _horizontalScrollDip;
    _horizontalScrollDip     = ClampScroll(scrollDip, horizontalExtent);
    // A scroll repaints the columns whoever asked for it (a UI Automation cell's ScrollIntoView, see EnsureRowVisible).
    if (_horizontalScrollDip != scrollBefore)
    {
        RequestInvalidate();
        return guard.IsCurrent();
    }
    return true;
}

std::optional<size_t> Grid::FindKeyboardStartRow(std::span<const GridGroupDesc> groups) const
{
    const Failure::Scope outerFailureScope;
    const IGridModel* const model = _model;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), model);
    if (! model || (! groups.empty() && ! IsCachedGroupLayout(groups)))
    {
        return std::nullopt;
    }
    const GroupLayoutView layout{groups, _groupLayoutCache.collapsedRowsBefore, _groupLayoutCache.rowCount};
    const auto visibleRowOf = [&](uint64_t rowId) -> std::optional<size_t>
    {
        const std::optional<size_t> row = model->FindRowByStableId(rowId);
        if (! guard.IsCurrent() || ! row || ! layout.IsVisibleRow(*row))
        {
            return std::nullopt;
        }
        return row;
    };
    if (_currentRowId)
    {
        if (const std::optional<size_t> focusedRow = visibleRowOf(*_currentRowId))
        {
            return focusedRow;
        }
        if (! guard.IsCurrent())
        {
            return std::nullopt;
        }
    }
    // A selection the application published without a focused row still tells the keys where they are.
    const std::span<const uint64_t> selection = _selectionModel.GetOrderedSelection();
    return selection.empty() ? std::nullopt : visibleRowOf(selection.back());
}

std::optional<std::pair<size_t, size_t>> Grid::FindFocusedCell() const
{
    const Failure::Scope outerFailureScope;
    const IGridModel* const model = _model;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), model);
    if (! model || ! _currentRowId)
    {
        return std::nullopt;
    }
    const std::optional<size_t> row = model->FindRowByStableId(*_currentRowId);
    if (! guard.IsCurrent() || ! row)
    {
        return std::nullopt;
    }
    const std::optional<size_t> ordinal = FindVisibleRowOrdinal(*row);
    const size_t columnCount            = model->GetColumnCount();
    if (! guard.IsCurrent() || ! ordinal || columnCount == 0u)
    {
        return std::nullopt;
    }
    EnsureColumnWidths();
    if (! guard.IsCurrent())
    {
        return std::nullopt;
    }
    const size_t column = _activeColumn && *_activeColumn < columnCount ? *_activeColumn : GetModelColumnIndexForDisplayIndex(0u);
    return column < columnCount ? std::optional<std::pair<size_t, size_t>>(std::pair{*row, column}) : std::nullopt;
}

bool Grid::InspectFocusedCell() noexcept
try
{
    Failure::Scope failureScope;
    ControlHost* const host           = GetHost();
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const IGridModel* const model     = _model;
    const GridModelQueryGuard guard(*this, lifetime, model);
    if (! host || ! model || ! IsEnabled())
    {
        return false;
    }
    const std::optional<std::pair<size_t, size_t>> cell = FindFocusedCell();
    if (! guard.IsCurrent() || ! cell)
    {
        return false;
    }
    const auto [row, column] = *cell;
    // W10.3: a pending row has nothing to inspect.
    if (IsRowContentPending(row) || ! guard.IsCurrent())
    {
        return false;
    }
    GridCellData cellData{};
    model->GetCellData(row, column, cellData);
    if (! guard.IsCurrent())
    {
        return false;
    }
    // A cell with nothing to show leaves the grid where it is.
    std::wstring text = BuildGridCellCopyText(cellData);
    if (text.empty())
    {
        return false;
    }
    // An offscreen focused cell has nothing to anchor the surface to: reveal it first.
    EnsureRowVisible(row);
    if (! guard.IsCurrent() || ! RevealColumn(column) || ! guard.IsCurrent())
    {
        return false;
    }
    const auto rect = GetVisibleCellRect(row, column);
    if (! guard.IsCurrent() || ! rect)
    {
        return false;
    }
    _activeColumn = column;
    Invalidate(*host);
    return host->InspectTooltip(std::move(text), D2D1::Point2F((rect->left + rect->right) * 0.5f, (rect->top + rect->bottom) * 0.5f));
}
catch (const std::exception&)
{
    Failure::FailUnexpected();
}

bool Grid::IsFocusedCellClipped() const noexcept
try
{
    Failure::Scope failureScope;
    const ControlHost* const host = GetHost();
    const IGridModel* const model = _model;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), model);
    if (! host || ! model)
    {
        return false;
    }
    const std::optional<std::pair<size_t, size_t>> cell = FindFocusedCell();
    if (! guard.IsCurrent() || ! cell)
    {
        return false;
    }
    const auto [row, column] = *cell;
    // W10.3: nothing of a pending row is drawn as content, so nothing of it is clipped.
    if (IsRowContentPending(row) || ! guard.IsCurrent())
    {
        return false;
    }
    const GridCellLayoutMetrics layoutMetrics = GetCellLayoutMetrics(*host, row, column);
    GridCellData cellData{};
    model->GetCellData(row, column, cellData);
    if (! guard.IsCurrent())
    {
        return false;
    }
    // The cell as it draws once revealed: its own text rectangle bounds what shows.
    return UsesMultilineCellText(cellData) ? IsMultilineCellTextClipped(*host, cellData, layoutMetrics.textRect, layoutMetrics.textRect)
                                           : IsSingleLineCellTextClipped(*host, cellData, layoutMetrics.textRect, layoutMetrics.textRect);
}
catch (const std::exception&)
{
    Failure::FailUnexpected();
}

bool Grid::MoveCurrentColumn(ControlHost& host, bool forward)
{
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    EnsureColumnWidths();
    // With one column there is no current column to choose: the key stays the application's.
    if (! guard.IsCurrent() || _columnDisplayOrder.size() < 2u)
    {
        return false;
    }
    // Without a current column the first displayed one is current, as FindFocusedCell resolves it.
    const size_t lastDisplayIndex = _columnDisplayOrder.size() - 1u;
    const size_t currentDisplay =
        _activeColumn && *_activeColumn < _columnDisplayIndexByModel.size() ? (std::min)(_columnDisplayIndexByModel[*_activeColumn], lastDisplayIndex) : 0u;
    const size_t nextDisplay = forward ? (std::min)(currentDisplay + 1u, lastDisplayIndex) : (currentDisplay == 0u ? 0u : currentDisplay - 1u);
    _activeColumn            = GetModelColumnIndexForDisplayIndex(nextDisplay);
    _showCurrentCell         = true;
    if (! RevealColumn(*_activeColumn) || ! guard.IsCurrent())
    {
        return true;
    }
    Invalidate(host);
    return true;
}

bool Grid::RequestToggleCheckboxCell(ControlHost& host, size_t rowIndex, size_t columnIndex)
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const IGridModel* const model     = _model;
    const GridModelQueryGuard guard(*this, lifetime, model);
    size_t rowCount = 0u;
    if (! IsEnabled() || ! model || ! TryControlCallback([&] { rowCount = model->GetRowCount(); }) || ! guard.IsCurrent() || rowIndex >= rowCount)
    {
        return false;
    }

    const auto visibleOrdinal = FindVisibleRowOrdinal(rowIndex);
    if (! guard.IsCurrent() || ! visibleOrdinal)
    {
        return false;
    }
    // The toggle owns its follow-up NotifyDataChanged, which intentionally advances the model revision.
    // Its result already accounts for retirement; an older query guard must not turn that accepted action into failure.
    return ToggleCheckboxCell(host, rowIndex, columnIndex) && guard.IsBindingCurrent();
}

const Grid::CellTextLayoutCache* Grid::PrepareCellTextLayout(
    const ControlHost& host, const GridCellData& cellData, float width, float height, std::optional<CellTextLayoutCache>& temporary) const
{
    // Trailing separators only add an empty DirectWrite line; measuring
    // without them keeps them from marking omitted content or shifting centring.
    const std::wstring_view content(cellData.text.data(), FindCellTextContentEnd(cellData.text));
    if (content.empty() || ! (width > 0.0f) || ! (height > 0.0f)) // Also rejects NaN, which sizes the shaped prefix below.
        return nullptr;
    const float keyWidth  = RoundCellTextKeyDip(width);
    const float keyHeight = RoundCellTextKeyDip(height);
    auto* factory         = host.GetWriteFactory();
    const uint32_t clamp  = std::max(1u, _lineClamp);
    const bool wrap       = clamp > 1u;
    auto* format =
        host.GetTextFormat(_cellTextFontRole, cellData.textAlignment, DWRITE_PARAGRAPH_ALIGNMENT_NEAR, wrap, ResolveReadingDirection(GetFlowDirection()));
    if (! factory || ! format)
        return nullptr;
    // Identical cell values share one layout across rows and columns. A value is found by its first
    // kMaxRetainedCellTextUnits units and confirmed against the text its entry was built from (see CellTextLayoutCache),
    // so a value far longer than a cell can show is retained by the prefix shaped for it.
    const uint64_t extra   = (static_cast<uint64_t>(clamp) << 8u) | static_cast<uint64_t>(cellData.textAlignment);
    const uint64_t keyHash = HashTextLayoutKey(content.substr(0u, kMaxRetainedCellTextUnits), keyWidth, keyHeight, extra);
    ++_debugTextLayoutLookups;
    bool hit                   = false;
    CellTextLayoutCache& entry = FindTextLayoutEntry(_cellTextLayouts,
                                                     keyHash,
                                                     _cellTextPaintGeneration,
                                                     kCellTextLayoutInitialEntries,
                                                     ResolveCellTextLayoutEntryLimit(_debugTextLayoutEntryLimit),
                                                     [&](const CellTextLayoutCache& candidate)
    {
        if (candidate.format.get() != format || candidate.width != keyWidth || candidate.height != keyHeight || candidate.lineClamp != clamp)
            return false;
        if (! candidate.prefixOnly)
            return content == candidate.text;
        const size_t length = candidate.text.size();
        return content.size() > length && CellTextBreakShapeAt(content, length) == candidate.breakShape && content.starts_with(candidate.text);
    },
                                                     hit);
    if (hit)
    {
        ++_debugTextLayoutHits;
        entry.lastUse = _cellTextPaintGeneration;
        return entry.paintHeight > 0.0f ? &entry : nullptr;
    }

    // Shape only what can be visible. A later paragraph cannot affect earlier ones, so whole paragraphs are added only
    // while the clamp has room. Within them a prefix is final once it lays out a line beyond the one after the clamp
    // (a line's breaks can depend on the text after it) or, unwrapped, once it overflows the cell with no text that
    // could reorder what shows first. The first prefix is sized for that at a quarter em per unit, the narrowest
    // common advance; one that falls short doubles a few times, then takes its whole paragraphs, so no value costs
    // much more than shaping those once.
    // Lines past what the cell's height can show never paint, and a line is at least 0.8 em tall, so a larger clamp
    // sizes nothing more.
    const auto paragraphEnd   = [content](size_t start) { return std::min(content.find_first_of(L"\r\n\x85\v\f\x2028\x2029", start), content.size()); };
    const float fontSize      = std::max(1.0f, format->GetFontSize());
    const uint32_t lineBudget = std::min(clamp, static_cast<uint32_t>(std::min(std::ceil(height / (fontSize * 0.8f)), 65536.0f)) + 1u);
    const size_t lineUnits    = static_cast<size_t>(std::min(std::ceil(width / (fontSize * 0.25f)), 65536.0f)) + 1u;
    size_t prefixUnits        = (wrap ? (static_cast<size_t>(lineBudget) + 2u) * lineUnits : lineUnits) + 32u;
    // A key as long as the text a cell can show is kept: a larger cell keeps a longer one.
    const size_t retainedUnits = std::max(kMaxRetainedCellTextUnits, 2u * prefixUnits);
    size_t doublings           = 0u;
    size_t paragraphs          = 1u;
    size_t paragraphsEnd       = paragraphEnd(0u);
    size_t measuredLength      = 0u;
    wil::com_ptr<IDWriteTextLayout> measured;
    DWRITE_TEXT_METRICS metrics{};
    for (;;)
    {
        measuredLength = std::min(paragraphsEnd, prefixUnits);
        if (measuredLength < paragraphsEnd && IS_HIGH_SURROGATE(content[measuredLength - 1u]))
            --measuredLength; // Never shape half of a surrogate pair.
        measured.reset();
        ++_debugTextLayoutCreations;
        _debugTextLayoutShapedUnits += measuredLength;
        if (FAILED(CountedCreateTextLayout(factory, content.data(), static_cast<UINT32>(measuredLength), format, width, height, measured.put())) ||
            FAILED(measured->GetMetrics(&metrics)))
            return nullptr;
        if (measuredLength < paragraphsEnd)
        {
            if (metrics.lineCount > lineBudget + 1u)
                break;
            if (! wrap && metrics.width > width)
            {
                if (GetFlowDirection() != FlowDirection::RightToLeft && std::ranges::none_of(content, MayReorderCellText))
                    break;
                prefixUnits = paragraphsEnd; // Right-to-left or reordering text orders its whole line; shape it at once.
                continue;
            }
            prefixUnits = ++doublings < 3u ? prefixUnits * 2u : paragraphsEnd;
            continue;
        }
        if (paragraphsEnd >= content.size() || paragraphs >= lineBudget || metrics.lineCount >= lineBudget || metrics.height >= height)
            break;
        // Each explicit paragraph adds at least one line, so the first paragraphs that can show suffice.
        for (; paragraphs < lineBudget && paragraphsEnd < content.size(); ++paragraphs)
        {
            size_t next = paragraphsEnd + 1u;
            if (content[paragraphsEnd] == L'\r' && next < content.size() && content[next] == L'\n')
                ++next;
            paragraphsEnd = paragraphEnd(next);
        }
    }

    // The entry keeps the shaped text as its key: any value that starts with it (and continues the same way) lays out
    // alike. A key over the bound (a whole long right-to-left line) is laid out per use and never copied into the table.
    const std::wstring_view keyText = content.substr(0u, measuredLength);
    const bool retained             = keyText.size() <= retainedUnits;
    CellTextLayoutCache& cache      = retained ? entry : temporary.emplace();
    if (retained)
    {
        ReserveTextStorage(cache.text, keyText.size());
        cache.text.assign(keyText);
        cache.keyHash    = keyHash;
        cache.lastUse    = _cellTextPaintGeneration;
        cache.prefixOnly = measuredLength < content.size();
        cache.breakShape = cache.prefixOnly ? CellTextBreakShapeAt(content, measuredLength) : 0u;
        RecycleCellGlyphRuns(cache);
    }
    cache.layout      = std::move(measured);
    cache.format      = format;
    cache.width       = keyWidth;
    cache.height      = keyHeight;
    cache.lineClamp   = clamp;
    cache.paintHeight = 0.0f;
    cache.truncated   = false;
    // If completing the entry throws, leave no half-built layout that a later paint would take for a finished one.
    // Deliberate early returns below keep their own entry state.
    const int exceptionsBefore = std::uncaught_exceptions();
    const auto abandonEntry    = wil::scope_exit([&cache, exceptionsBefore]() noexcept
    {
        if (std::uncaught_exceptions() > exceptionsBefore)
        {
            cache.layout.reset();
            cache.paintHeight = 0.0f;
        }
    });
    // DirectWrite line metrics preserve fallback-font/emoji line heights. A
    // font-size estimate can cut the last line even when the nominal count fits.
    std::array<DWRITE_LINE_METRICS, 64> localLines{};
    std::optional<std::vector<DWRITE_LINE_METRICS>> overflowLines;
    std::span<DWRITE_LINE_METRICS> lines(localLines);
    if (metrics.lineCount > localLines.size())
    {
        overflowLines.emplace(metrics.lineCount);
        lines = *overflowLines;
    }
    UINT32 count = 0u;
    if (FAILED(cache.layout->GetLineMetrics(lines.data(), static_cast<UINT32>(lines.size()), &count)))
    {
        cache.layout.reset();
        return nullptr;
    }
    // Complete lines only, while at least one fits. A first line taller
    // than the text rectangle still paints, centred and clipped like a
    // single-line cell, instead of leaving the cell blank.
    UINT32 visibleLines = 0u;
    for (UINT32 i = 0u; i < count && i < clamp; ++i)
    {
        if (visibleLines != 0u && cache.paintHeight + lines[i].height > height + kCellTextLineFitToleranceDip)
            break;
        cache.paintHeight += lines[i].height;
        ++visibleLines;
    }
    if (cache.paintHeight <= 0.0f)
        return nullptr; // Degenerate line metrics: the retained entry paints nothing.
    const bool omitted = visibleLines < count || measuredLength < content.size();
    // DirectWrite trims any overflow, so any overflow is a truncation the tooltip must offer (no slack).
    cache.truncated = omitted || cache.paintHeight > height + kCellTextLineFitToleranceDip || metrics.width > width;
    // Trimming shows the ellipsis where a line overflows, and the maximum height keeps later lines out.
    const auto trim = [&](IDWriteTextLayout& layout) -> bool
    {
        auto* ellipsisFormat = host.GetTextFormat(_cellTextFontRole, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_NEAR, false);
        if (! ellipsisFormat)
            return false;
        if (! _cellEllipsis || _cellEllipsisFormat.get() != ellipsisFormat)
        {
            _cellEllipsis.reset();
            _cellEllipsisFormat = ellipsisFormat;
            if (FAILED(factory->CreateEllipsisTrimmingSign(ellipsisFormat, _cellEllipsis.put())))
                return false;
        }
        const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0u, 0u};
        return SUCCEEDED(layout.SetTrimming(&trimming, _cellEllipsis.get())) && SUCCEEDED(layout.SetMaxHeight(cache.paintHeight));
    };
    if (! omitted)
    {
        if (! trim(*cache.layout.get()))
        {
            cache.layout.reset();
            return nullptr;
        }
        return &cache;
    }

    // Height clipping does not trim later explicit paragraphs. Freeze the measured visible line boundaries and mark
    // the omitted tail. DirectWrite supplies Unicode-safe boundaries; the model remains untouched. No-wrap keeps the
    // marker on the last visible line, with horizontal ellipsis trimming if that line is already full. The marker
    // follows the last visible character, not the space or separator at which that line broke.
    std::wstring& visibleText = _cellVisibleText;
    visibleText.clear();
    size_t visibleLength = 2u; // The marker and its direction mark.
    for (UINT32 i = 0u; i < visibleLines; ++i)
        visibleLength += lines[i].length + 1u;
    ReserveTextStorage(visibleText, visibleLength);
    size_t offset = 0u;
    for (UINT32 i = 0u; i < visibleLines; ++i)
    {
        if (i != 0u)
            visibleText.push_back(L'\n');
        const UINT32 tailLength = (i + 1u == visibleLines) ? lines[i].trailingWhitespaceLength : lines[i].newlineLength;
        visibleText.append(content.substr(offset, lines[i].length - tailLength));
        offset += lines[i].length;
    }
    visibleText.push_back(L'\x2026');
    if (const std::optional<wchar_t> mark = ResolveOmissionMarkDirection(visibleText, format->GetReadingDirection()))
        visibleText.push_back(*mark);
    const auto buildVisibleLayout = [&](std::wstring_view text, wil::com_ptr<IDWriteTextLayout>& layout) -> bool
    {
        ++_debugTextLayoutCreations;
        _debugTextLayoutShapedUnits += text.size();
        return SUCCEEDED(CountedCreateTextLayout(factory, text.data(), static_cast<UINT32>(text.size()), format, width, cache.paintHeight, layout.put())) &&
               SUCCEEDED(layout->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP)) && trim(*layout.get());
    };
    if (visibleText.size() > kMaxRetainedCellTextUnits)
    {
        // A whole long right-to-left line: laid out for this entry alone, and the scratch text is not kept.
        cache.layout.reset();
        const bool built = buildVisibleLayout(visibleText, cache.layout);
        std::wstring().swap(visibleText);
        if (! built)
        {
            cache.layout.reset();
            return nullptr;
        }
        return &cache;
    }
    // Values whose visible text is the same (long values sharing their start) share its layout.
    const uint64_t displayHash      = HashTextLayoutKey(visibleText, keyWidth, cache.paintHeight, extra);
    bool shared                     = false;
    CellDisplayLayoutCache& display = FindTextLayoutEntry(_cellDisplayLayouts,
                                                          displayHash,
                                                          _cellTextPaintGeneration,
                                                          kCellTextLayoutInitialEntries,
                                                          ResolveCellTextLayoutEntryLimit(_debugTextLayoutEntryLimit),
                                                          [&](const CellDisplayLayoutCache& candidate)
    { return candidate.format.get() == format && candidate.width == keyWidth && candidate.paintHeight == cache.paintHeight && candidate.text == visibleText; },
                                                          shared);
    display.lastUse                 = _cellTextPaintGeneration;
    if (! shared)
    {
        display.layout.reset();
        display.keyHash     = displayHash;
        display.format      = format;
        display.width       = keyWidth;
        display.paintHeight = cache.paintHeight;
        display.text.swap(visibleText); // The entry keeps the text; the scratch keeps the entry's old storage.
        wil::com_ptr<IDWriteTextLayout> built;
        if (! buildVisibleLayout(display.text, built))
        {
            cache.layout.reset();
            return nullptr;
        }
        display.layout = std::move(built); // Only a finished layout is shared.
    }
    cache.layout = display.layout;
    return &cache;
}

void Grid::RecycleCellGlyphRuns(CellTextLayoutCache& entry) const noexcept
{
    entry.glyphRunsCaptured = false;
    entry.glyphRunsRefused  = false;
    if (! entry.glyphRuns)
        return;
    entry.glyphRuns->Clear();
    // The spares' storage is reserved at the first capture, so keeping one never allocates; beyond it the runs are freed.
    if (_cellGlyphRunSpares.size() < _cellGlyphRunSpares.capacity())
        _cellGlyphRunSpares.push_back(std::move(entry.glyphRuns));
    entry.glyphRuns.reset();
}

#if DXUI_ENABLE_DIAGNOSTICS
void Grid::DebugSetGlyphRunCellsEnabled(bool enabled) noexcept
{
    g_glyphRunCellsEnabled = enabled;
}

bool Grid::DebugGlyphRunCellsEnabled() noexcept
{
    return g_glyphRunCellsEnabled;
}
#endif

wil::com_ptr<IDWriteTextLayout> Grid::RebuildSingleLineCellLayout(const ControlHost& host, const CellTextLayoutCache& entry) const
{
    // Keep the text, format and box that produced the retained glyph runs.
    auto* const factory = host.GetWriteFactory();
    wil::com_ptr<IDWriteTextLayout> layout;
    if (! factory || ! entry.format || ! entry.glyphRuns || entry.shapedUnits == 0u)
        return layout;
    ++_debugTextLayoutCreations;
    _debugTextLayoutShapedUnits += entry.shapedUnits;
    if (FAILED(CountedCreateTextLayout(
            factory, entry.text.data(), entry.shapedUnits, entry.format.get(), entry.glyphRuns->boxWidth, entry.glyphRuns->boxHeight, layout.put())))
        layout.reset();
    return layout;
}

Grid::CellTextLayoutCache* Grid::PrepareSingleLineCellLayout(const ControlHost& host,
                                                             const GridCellData& cellData,
                                                             const D2D1_RECT_F& textRect,
                                                             std::optional<CellTextLayoutCache>& temporary) const
{
    const std::wstring_view text = cellData.text;
    const float width            = textRect.right - textRect.left;
    const float height           = textRect.bottom - textRect.top;
    if (text.empty() || ! (width > 0.0f) || ! (height > 0.0f))
        return nullptr;
    auto* factory = host.GetWriteFactory();
    // The format DrawCenteredText would use for the caption: unwrapped and centred vertically.
    auto* format =
        host.GetTextFormat(_cellTextFontRole, cellData.textAlignment, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, ResolveReadingDirection(GetFlowDirection()));
    if (! factory || ! format)
        return nullptr;
    // Keyed by the whole caption, in the multiline table (as a clamp of zero, which no multiline lookup has); a caption
    // longer than the retained bound is laid out per use.
    const float keyWidth   = RoundCellTextKeyDip(width);
    const float keyHeight  = RoundCellTextKeyDip(height);
    const uint64_t keyHash = HashTextLayoutKey(text.substr(0u, kMaxRetainedCellTextUnits), keyWidth, keyHeight, static_cast<uint64_t>(cellData.textAlignment));
    CellTextLayoutCache* slot = nullptr;
    if (text.size() <= kMaxRetainedCellTextUnits)
    {
        ++_debugTextLayoutLookups;
        bool hit                   = false;
        CellTextLayoutCache& entry = FindTextLayoutEntry(_cellTextLayouts,
                                                         keyHash,
                                                         _cellTextPaintGeneration,
                                                         kCellTextLayoutInitialEntries,
                                                         ResolveCellTextLayoutEntryLimit(_debugTextLayoutEntryLimit),
                                                         [&](const CellTextLayoutCache& candidate)
        {
            return candidate.lineClamp == 0u && candidate.format.get() == format && candidate.width == keyWidth && candidate.height == keyHeight &&
                   candidate.text == text;
        },
                                                         hit);
        if (hit)
        {
            ++_debugTextLayoutHits;
            entry.lastUse = _cellTextPaintGeneration;
            return &entry;
        }
        slot = &entry;
    }

    // Shape only what can show. A leading-aligned caption on one paragraph starts at the cell's leading edge and is
    // clipped at the other, so a prefix that already overflows the cell, with no text that could reorder what shows
    // first, paints what the whole caption paints. Centred or trailing text overflows by the whole line, and several
    // paragraphs centre together, so they shape everything, as does a prefix still inside the cell after two doublings.
    uint32_t shapedUnits = static_cast<uint32_t>(text.size());
    wil::com_ptr<IDWriteTextLayout> layout;
    if (GetFlowDirection() != FlowDirection::RightToLeft && cellData.textAlignment == DWRITE_TEXT_ALIGNMENT_LEADING &&
        text.find_first_of(L"\r\n\x85\v\f\x2028\x2029") == std::wstring_view::npos && std::ranges::none_of(text, MayReorderCellText))
    {
        const float fontSize = std::max(1.0f, format->GetFontSize());
        size_t prefixUnits   = static_cast<size_t>(std::min(std::ceil(width / (fontSize * 0.25f)), 65536.0f)) + 33u;
        for (size_t doublings = 0u; doublings < 3u && prefixUnits < text.size(); ++doublings, prefixUnits *= 2u)
        {
            const size_t measured = IS_HIGH_SURROGATE(text[prefixUnits - 1u]) ? prefixUnits - 1u : prefixUnits;
            DWRITE_TEXT_METRICS metrics{};
            ++_debugTextLayoutCreations;
            _debugTextLayoutShapedUnits += measured;
            if (FAILED(CountedCreateTextLayout(factory, text.data(), static_cast<UINT32>(measured), format, width, height, layout.put())) ||
                FAILED(layout->GetMetrics(&metrics)))
                return nullptr;
            if (metrics.width > width)
            {
                if (GetFlowDirection() == FlowDirection::RightToLeft || std::ranges::any_of(text, MayReorderCellText))
                    layout.reset(); // Right-to-left or reordering text orders its whole line: shape all of it.
                else
                    shapedUnits = static_cast<uint32_t>(measured);
                break;
            }
            layout.reset();
        }
    }
    if (! layout)
    {
        ++_debugTextLayoutCreations;
        _debugTextLayoutShapedUnits += text.size();
        if (FAILED(CountedCreateTextLayout(factory, text.data(), static_cast<UINT32>(text.size()), format, width, height, layout.put())))
            return nullptr;
    }

    CellTextLayoutCache& cache = slot ? *slot : temporary.emplace();
    if (slot)
    {
        ReserveTextStorage(cache.text, text.size());
        cache.text.assign(text);
        cache.keyHash    = keyHash;
        cache.lastUse    = _cellTextPaintGeneration;
        cache.prefixOnly = false;
        cache.breakShape = 0u;
        RecycleCellGlyphRuns(cache);
    }
    cache.layout      = std::move(layout);
    cache.format      = format;
    cache.width       = keyWidth;
    cache.height      = keyHeight;
    cache.lineClamp   = 0u;
    cache.shapedUnits = shapedUnits;
    cache.paintHeight = height;
    cache.truncated   = false;
    return &cache;
}

bool Grid::IsSingleLineCellTextClipped(const ControlHost& host,
                                       const GridCellData& cellData,
                                       const D2D1_RECT_F& textRect,
                                       const D2D1_RECT_F& viewportRect) const
{
    const std::wstring_view text = cellData.text;
    if (text.empty())
        return false;
    const float availableWidthDip = std::max(0.0f, textRect.right - textRect.left);
    if (availableWidthDip <= 0.5f)
        return true;
    if (text.find_first_of(L"\r\n") != std::wstring_view::npos)
        return true;
    // Paint's own layout: a prefix shaped for a caption the cell cannot hold is already wider than the cell.
    std::optional<CellTextLayoutCache> temporary;
    const CellTextLayoutCache* prepared = PrepareSingleLineCellLayout(host, cellData, textRect, temporary);
    if (! prepared)
        return false;
    // A cell drawn from its glyph runs answers with the width its layout measured when they were captured (W9.4).
    float textWidthDip = 0.0f;
    if (prepared->glyphRunsCaptured)
    {
        textWidthDip = prepared->glyphRuns->width;
    }
    else
    {
        DWRITE_TEXT_METRICS metrics{};
        if (! prepared->layout || FAILED(prepared->layout->GetMetrics(&metrics)))
            return false;
        textWidthDip = metrics.widthIncludingTrailingWhitespace;
    }
    if (textWidthDip > availableWidthDip + 0.5f)
        return true;
    // Paint places the caption inside the full text rectangle by its alignment; a scrolled viewport can hide either end.
    float textLeft = textRect.left;
    if (cellData.textAlignment == DWRITE_TEXT_ALIGNMENT_TRAILING)
        textLeft = textRect.right - textWidthDip;
    else if (cellData.textAlignment == DWRITE_TEXT_ALIGNMENT_CENTER)
        textLeft = textRect.left + ((availableWidthDip - textWidthDip) * 0.5f);
    return textLeft < viewportRect.left - 0.5f || textLeft + textWidthDip > viewportRect.right + 0.5f;
}

bool Grid::IsMultilineCellTextClipped(const ControlHost& host, const GridCellData& cellData, const D2D1_RECT_F& textRect, const D2D1_RECT_F& viewportRect) const
{
    if (FindCellTextContentEnd(cellData.text) == 0u)
        return false;
    if (! IsNonEmptyRect(textRect))
        return true;
    std::optional<CellTextLayoutCache> temporary;
    const CellTextLayoutCache* prepared = PrepareCellTextLayout(host, cellData, textRect.right - textRect.left, textRect.bottom - textRect.top, temporary);
    if (! prepared)
        return false;
    if (prepared->truncated)
        return true;
    // Paint lays text out against the full cell. As for single-line cells, a
    // horizontally scrolled viewport that hides part of that text clips it.
    DWRITE_TEXT_METRICS metrics{};
    if (FAILED(prepared->layout->GetMetrics(&metrics)))
        return false;
    const float textLeft = textRect.left + metrics.left;
    return textLeft < viewportRect.left - 0.5f || textLeft + metrics.width > viewportRect.right + 0.5f;
}

void Grid::DrawCellText(ControlHost& host, const GridCellData& cellData, const D2D1_RECT_F& bounds, const D2D1_COLOR_F& color) const
{
    if (cellData.text.empty() || ! IsNonEmptyRect(bounds))
        return;
    auto* dc = host.GetDeviceContext();
    if (! dc)
        return;
    // A single-line caption draws its retained layout as DrawCenteredText would draw the text: at the rectangle's
    // origin, vertically centred by its format and clipped to the rectangle.
    if (! cellData.multiline)
    {
        std::optional<CellTextLayoutCache> temporary;
        CellTextLayoutCache* prepared = PrepareSingleLineCellLayout(host, cellData, bounds, temporary);
        auto* brush                   = prepared ? host.GetSolidBrush(color) : nullptr;
        if (! brush)
            return;
        const D2D1_POINT_2F origin = D2D1::Point2F(bounds.left, bounds.top);
        // A retained entry's first paint captures its layout's glyph runs and releases the layout (W9.4); this paint and
        // the later ones draw the runs. A temporary layout (a caption over the retained bound), a refused capture and
        // the test seam keep today's DrawTextLayout.
        const bool retained = ! temporary.has_value();
        if (retained && g_glyphRunCellsEnabled && ! prepared->glyphRunsCaptured && ! prepared->glyphRunsRefused && prepared->layout)
        {
            // Run storage comes from the spares released entries left, else is made; the spares are bounded here, once.
            if (_cellGlyphRunSpares.capacity() == 0u)
                _cellGlyphRunSpares.reserve(kCellGlyphRunSpareLimit);
            if (! prepared->glyphRuns && ! _cellGlyphRunSpares.empty())
            {
                prepared->glyphRuns = std::move(_cellGlyphRunSpares.back());
                _cellGlyphRunSpares.pop_back();
            }
            if (! prepared->glyphRuns)
                prepared->glyphRuns.reset(new Detail::CellGlyphRuns());
            ++Detail::Work().text.gridCellGlyphRunCaptures;
            if (Detail::CaptureCellGlyphRuns(*prepared->layout, *prepared->glyphRuns, prepared->shapedUnits))
            {
                prepared->glyphRunsCaptured = true;
                prepared->layout.reset();
            }
            else
            {
                // A refused entry keeps its layout and its refusal; its run storage goes back to the spares.
                RecycleCellGlyphRuns(*prepared);
                prepared->glyphRunsRefused = true;
            }
        }
        if (prepared->glyphRunsCaptured)
        {
            if (Detail::DrawCellGlyphRuns(*dc, *prepared->glyphRuns, origin, brush))
            {
                Detail::Work().text.gridCellGlyphRunDraws += prepared->glyphRuns->runCount;
                return;
            }
            // A transform the runs' snapping cannot reproduce (rotation, skew): the layout is rebuilt for this draw.
            const wil::com_ptr<IDWriteTextLayout> rebuilt = RebuildSingleLineCellLayout(host, *prepared);
            if (rebuilt)
            {
                ++Detail::Work().text.gridCellLayoutDraws;
                dc->DrawTextLayout(origin, rebuilt.get(), brush, kTextDrawOptions);
            }
            return;
        }
        if (prepared->layout)
        {
            ++Detail::Work().text.gridCellLayoutDraws;
            dc->DrawTextLayout(origin, prepared->layout.get(), brush, kTextDrawOptions);
        }
        return;
    }
    const float height = bounds.bottom - bounds.top;
    std::optional<CellTextLayoutCache> temporary;
    const CellTextLayoutCache* prepared = PrepareCellTextLayout(host, cellData, bounds.right - bounds.left, height, temporary);
    if (! prepared)
        return;
    auto* brush = host.GetSolidBrush(color);
    if (! brush)
        return;
    // Like DrawCenteredText, a first line taller than the text rectangle is
    // centred on it and clipped to it, so it never paints into other rows.
    const auto origin       = D2D1::Point2F(bounds.left, bounds.top + (height - prepared->paintHeight) * 0.5f);
    const bool clipToBounds = prepared->paintHeight > height + kCellTextLineFitToleranceDip;
    if (clipToBounds)
        dc->PushAxisAlignedClip(bounds, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    // No D2D1_DRAW_TEXT_OPTIONS_CLIP: the layout box is fractional (summed line heights, centred), and clipping to it
    // both shaved the last line's descender row and made Direct2D allocate per draw (most of the multiline Grid's
    // process-memory growth). Trimming and SetMaxHeight already bound the text; the tall-first-line case clips above.
    dc->DrawTextLayout(origin, prepared->layout.get(), brush, D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    if (clipToBounds)
        dc->PopAxisAlignedClip();
}

float Grid::PlaceholderOpacity(const ControlHost& host, bool failed) const noexcept
{
    // A failed row's bars wait for nothing, and a bar shown before its episode is (a region paint past the grace) is at the origin.
    if (failed || ! _rowState || _rowState->episode != PendingEpisode::Shown || ! Detail::HostMotionPolicy(host).Allows(MotionClass::Loop))
        return 1.0f;
    return PlaceholderPulseOpacity(_rowState->episodeStartMs, host.GetAnimationTickMs());
}

float PlaceholderPulseOpacity(uint64_t originMs, uint64_t nowMs) noexcept
{
    const uint64_t periodMs = (std::max)(uint64_t{1u}, uint64_t{Detail::GetMotionSpec(Detail::MotionToken::CurveLoop).durationUs} / 1'000u);
    const uint64_t stepMs   = PlaceholderPulseStep(originMs, nowMs) * kPlaceholderPulseStepMs;
    const double phase      = static_cast<double>(stepMs % periodMs) / static_cast<double>(periodMs);
    return 1.0f - kPlaceholderPulseDepth * static_cast<float>((1.0 - std::cos(2.0 * std::numbers::pi * phase)) * 0.5);
}

void Grid::PaintPlaceholderCells(ControlHost& host, const PlaceholderRow& row) const
{
    // W10.3: in each cell's content rectangle (the cell less 8 DIP sides and 3 DIP top and bottom), vertically centred, one
    // pill 8 DIP high and 40 to 85 % of the content wide, from the leading edge of the column's alignment (mirrored right to
    // left); a 12 DIP rounded square in a checkbox column. A tint of the row's fill, or an outline in High Contrast. No text,
    // no string, no model call but the cached column description.
    auto* const dc = host.GetDeviceContext();
    if (! dc)
    {
        return;
    }
    if (row.failed)
    {
        // A failed row: its failed-state text, one for the row, across the visible columns' extent clipped to the body and inset
        // as a cell's content (8 DIP sides, 3 DIP top and bottom), from the flow's leading edge, ended by an ellipsis. No bar, no
        // column separator (the text crosses the cells), no grace and no pulse; nothing of the model is read.
        float extentLeft  = (std::numeric_limits<float>::max)();
        float extentRight = std::numeric_limits<float>::lowest();
        for (size_t displayIndex = row.beginDisplay; displayIndex < row.endDisplay; ++displayIndex)
        {
            const size_t columnIndex = GetModelColumnIndexForDisplayIndex(displayIndex);
            const float cellLeft     = GetColumnLeftDip(columnIndex);
            extentLeft               = (std::min)(extentLeft, cellLeft);
            extentRight              = (std::max)(extentRight, cellLeft + _columnWidths[columnIndex]);
        }
        const D2D1_RECT_F box = D2D1::RectF((std::max)(extentLeft, row.bodyRect.left) + 8.0f,
                                            row.rowRect.top + 3.0f,
                                            (std::min)(extentRight, row.bodyRect.right) - 8.0f,
                                            row.rowRect.bottom - 3.0f);
        if (! _rowState || ! IsNonEmptyRect(box))
            return;
        const std::wstring_view text = _rowState->failedStateText.empty() ? kDefaultFailedStateText : std::wstring_view(_rowState->failedStateText);
        DrawFailedRowText(host,
                          _rowState->failedText,
                          text,
                          _cellTextFontRole,
                          box,
                          ResolveFailedRowTextColor(host.GetTheme(), row.opaqueFill, row.text, row.selected),
                          IsRightToLeft() ? FlowDirection::RightToLeft : FlowDirection::LeftToRight);
        return;
    }
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const GridPlaceholderVisualStyle style = ResolveGridPlaceholderVisualStyle(host.GetTheme(), row.opaqueFill, row.text, row.selected, row.failed);
    const float opacity                    = PlaceholderOpacity(host, row.failed);
    auto* const fillBrush                  = row.showBars && style.fill.a > 0.0f ? host.GetSolidBrush(WithOpacity(style.fill, opacity)) : nullptr;
    auto* const outlineBrush               = row.showBars && style.outline.a > 0.0f ? host.GetSolidBrush(WithOpacity(style.outline, opacity)) : nullptr;
    const bool rightToLeft                 = IsRightToLeft();
    bool drew                              = false;
    for (size_t displayIndex = row.beginDisplay; displayIndex < row.endDisplay; ++displayIndex)
    {
        const size_t columnIndex          = GetModelColumnIndexForDisplayIndex(displayIndex);
        const float width                 = _columnWidths[columnIndex];
        const float cellLeft              = GetColumnLeftDip(columnIndex);
        const D2D1_RECT_F cellRect        = D2D1::RectF(cellLeft, row.rowRect.top, cellLeft + width, row.rowRect.bottom);
        const D2D1_RECT_F visibleCellRect = ClipRectToRect(cellRect, row.bodyRect);
        if (! IsNonEmptyRect(visibleCellRect))
        {
            continue;
        }
        if (displayIndex + 1 < _columnDisplayOrder.size())
        {
            if (auto* brush = host.GetSolidBrush(row.separator))
            {
                const float separatorX =
                    rightToLeft ? HairlineEdgeCenterDip(host, visibleCellRect.left, 1.0f) : HairlineEdgeCenterDip(host, visibleCellRect.right, -1.0f);
                dc->DrawLine(D2D1::Point2F(separatorX, visibleCellRect.top), D2D1::Point2F(separatorX, visibleCellRect.bottom), brush, HairlineWidthDip(host));
            }
        }
        if (! fillBrush && ! outlineBrush)
        {
            continue; // the grace: the cell stays empty
        }
        const GridColumnDesc* const column = ResolveColumnDesc(columnIndex);
        if (! guard.IsCurrent())
        {
            return;
        }
        const D2D1_RECT_F contentRect =
            D2D1::RectF(std::max(cellRect.left + 8.0f, row.bodyRect.left + 8.0f),
                        cellRect.top + 3.0f,
                        std::max(std::max(cellRect.left + 8.0f, row.bodyRect.left + 8.0f), std::min(cellRect.right - 8.0f, row.bodyRect.right - 8.0f)),
                        cellRect.bottom - 3.0f);
        const float contentWidth = contentRect.right - contentRect.left;
        if (contentWidth <= 0.0f)
        {
            continue;
        }
        const bool checkbox                   = column && column->kind == GridColumnKind::Checkbox;
        const float barHeight                 = checkbox ? 12.0f : 8.0f;
        const float barWidth                  = (std::min)(contentWidth, checkbox ? 12.0f : contentWidth * PlaceholderWidthFraction(row.rowId, columnIndex));
        const DWRITE_TEXT_ALIGNMENT alignment = column ? column->textAlignment : DWRITE_TEXT_ALIGNMENT_LEADING;
        float left                            = contentRect.left;
        if (alignment == DWRITE_TEXT_ALIGNMENT_CENTER)
            left += (contentWidth - barWidth) * 0.5f;
        else if ((alignment == DWRITE_TEXT_ALIGNMENT_TRAILING) != rightToLeft)
            left = contentRect.right - barWidth;
        const float top       = (contentRect.top + contentRect.bottom - barHeight) * 0.5f;
        const float radius    = checkbox ? 3.0f : 4.0f;
        const D2D1_RECT_F bar = D2D1::RectF(left, top, left + barWidth, top + barHeight);
        if (fillBrush)
        {
            const D2D1_ROUNDED_RECT rounded = D2D1::RoundedRect(bar, radius, radius);
            dc->FillRoundedRectangle(&rounded, fillBrush);
        }
        else
        {
            const D2D1_ROUNDED_RECT outlined = D2D1::RoundedRect(InflateRect(bar, -0.5f, -0.5f), radius - 0.5f, radius - 0.5f);
            dc->DrawRoundedRectangle(&outlined, outlineBrush, 1.0f);
        }
        ++Detail::Work().lists.gridPlaceholderCells;
        drew = true;
    }
    if (drew && row.record && _rowState)
        _rowState->placeholderRowRects.push_back(row.visibleItemRect);
}

void Grid::Paint(ControlHost& host) const
{
    const Failure::Scope outerFailureScope;
    try
    {
        Failure::Scope failureScope;
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        IGridModel* const paintModel      = _model;
        const GridModelQueryGuard guard(*this, lifetime, paintModel);
        // W10.1 slice E: a paint of a region rectangle that leaves out part of what can be seen of the Grid (a hover change
        // repaints the two rows concerned) draws only the header and the body items its clip meets, and asks the model for those
        // rows alone. A paint that covers all of the Grid that its ancestors' clips and the view leave visible (its own
        // invalidation under a ScrollPanel's viewport, review H2) is a whole paint. The bookkeeping of the last whole paint stands
        // until the next one: a region paint starts no text generation and sweeps no retained cell layout or glyph run (the rows
        // it skipped still show them) and publishes no paint statistics of its own; one that skipped a body item and drew no
        // animated cell leaves the animated cells unknown, for the next tick to ask the model.
        D2D1_MATRIX_3X2_F paintTransform = D2D1::Matrix3x2F::Identity();
        if (auto* const transformDc = host.GetDeviceContext())
        {
            transformDc->GetTransform(&paintTransform);
        }
        const bool regionPaint = PaintExtentAccess::PaintsPartOf(host, *this, paintTransform, GetBounds());
        // W10.1 review M1: the frame verifier's reference paint and its repaint of a differing frame change nothing of the Grid:
        // no text generation, no sweep, no animated-cells flag and no paint statistics, whatever they cover.
        const bool verifierPaint = Detail::VerifierPaintDropsRequests();
        const bool wholePaint    = ! regionPaint && ! verifierPaint;
        if (wholePaint)
        {
            ++_cellTextPaintGeneration;
        }
        const auto releaseOffscreenLayouts = wil::scope_exit([&, lifetime]() noexcept
        {
            if (! wholePaint || ! guard.IsCurrent())
            {
                return;
            }
            EndTextLayoutPaint(_cellTextLayouts,
                               _cellTextPaintGeneration,
                               kCellTextLayoutInitialEntries,
                               [this](CellTextLayoutCache& entry) noexcept
            {
                entry.layout.reset();
                entry.format.reset();
                RecycleCellGlyphRuns(entry);
            });
            EndTextLayoutPaint(_cellDisplayLayouts,
                               _cellTextPaintGeneration,
                               kCellTextLayoutInitialEntries,
                               [](CellDisplayLayoutCache& entry) noexcept
            {
                entry.layout.reset();
                entry.format.reset();
            });
        });
        if (wholePaint)
        {
            _animatedVisibleCells = false;
            _marqueeShown         = false;
        }
        auto* dc = host.GetDeviceContext();
        if (! dc)
        {
            return;
        }

#if DXUI_ENABLE_DIAGNOSTICS
        ++_debugPaintCount;
#endif

        const auto paintStartedAt         = std::chrono::steady_clock::now();
        uint64_t visibleItemCount         = 0u;
        uint64_t visibleCellDataReadCount = 0u;
        const size_t paintRowCount        = paintModel ? paintModel->GetRowCount() : 0u;
        if (! guard.IsCurrent())
            return;
        const auto emitPaintPerf = wil::scope_exit([&]() noexcept
        {
            if (! wholePaint || ! guard.IsCurrent())
            {
                return;
            }

            Debug::Perf::Emit(L"dxui.grid.paint_us", L"", Debug::Perf::ElapsedUs(paintStartedAt), visibleItemCount, static_cast<uint64_t>(paintRowCount), S_OK);
            Debug::Perf::Emit(L"dxui.grid.paint_cell_data_reads", L"", 0u, visibleCellDataReadCount, visibleItemCount, S_OK);
        });

        EnsureColumnWidths();
        if (! guard.IsCurrent())
        {
            return;
        }
        const ThemePalette& theme                 = host.GetTheme();
        const GridSurfaceVisualStyle surfaceStyle = ResolveGridSurfaceVisualStyle(theme);
        const GridHeaderVisualStyle headerStyle   = ResolveGridHeaderVisualStyle(theme);
        const D2D1_RECT_F bounds                  = GetBounds();
        if (auto* brush = host.GetSolidBrush(surfaceStyle.fill))
        {
            dc->FillRectangle(SnapRectToPixel(host, bounds), brush); // W5.13: inside the border's outer edge
        }
        // W5.13: the header and the rows fill from the bounds, which may lie between device pixels; nothing of them reaches past
        // the border's outer edge (the snapped bounds), so the border has no partial pixel outside it.
        dc->PushAxisAlignedClip(SnapRectToPixel(host, bounds), D2D1_ANTIALIAS_MODE_ALIASED);
        auto popBoundsClip = wil::scope_exit([dc]() noexcept { dc->PopAxisAlignedClip(); });
        // W5.13: the border is a hairline inside the snapped edges, drawn last, over the header, the cells and the scrollbars that
        // reach the bounds. It is drawn once on every way out of the paint from here on, the returns of a paint whose model or
        // geometry changed under it included, inside the bounds clip (popped after it) and after the header and body clips
        // (declared later, so popped before it). It reads only this paint's locals and the host, never the Grid, which a model
        // callback may have destroyed.
        // W5.13: not while an exception unwinds the paint (a model getter that threw, on its way to the failure policy below):
        // GetSolidBrush may throw, and a throw out of this noexcept scope during unwinding would end the process before the
        // failure is reported. That paint is abandoned anyway, so it needs no border.
        // On a normal exit the same call may throw (std::bad_alloc), and nothing above this scope would catch it: it is caught
        // here and goes to the failure policy as the paint's own catch below does. The brush is fetched here and not before the
        // scope: the host's brush cache hands out its brushes for the frame that asks, and a brush kept across the whole paint
        // (which draws with many colors, and where a transition may bring brushes of its own) is not promised to stay the
        // cache's to give.
        const int exceptionsAtBorderScope = std::uncaught_exceptions();
        const auto drawBorderLast         = wil::scope_exit([&]() noexcept
        {
            if (std::uncaught_exceptions() > exceptionsAtBorderScope)
                return;
            try
            {
                if (auto* brush = host.GetSolidBrush(surfaceStyle.border))
                {
                    const HairlineBorder border = ResolveHairlineBorder(host, bounds, 0.0f);
                    dc->DrawRectangle(border.stroke.rect, brush, border.widthDip);
                }
            }
            catch (const std::bad_alloc&)
            {
                Failure::FailAllocation();
            }
            catch (const std::exception&)
            {
                Failure::FailUnexpected();
            }
        });

        if (! paintModel)
        {
            const std::wstring_view emptyText = _emptyStateText.empty() ? std::wstring_view(L"No data") : std::wstring_view(_emptyStateText);
            DrawCenteredText(host,
                             emptyText,
                             bounds,
                             FontRole::Body,
                             surfaceStyle.emptyText,
                             DWRITE_TEXT_ALIGNMENT_CENTER,
                             DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                             false,
                             GetFlowDirection());
            return;
        }

        const std::span<const GridGroupDesc> paintGroups = ResolveOrderedGroups();
        if (! guard.IsCurrent())
        {
            return;
        }
        const D2D1_RECT_F bodyRect   = GetContentRect(paintGroups);
        const D2D1_RECT_F headerRect = D2D1::RectF(bodyRect.left, bounds.top, bodyRect.right, bounds.top + _headerHeightDip);
        // W10.1 slice E: a region paint whose clip misses the header draws none of it (its fill, rule and cells all lie inside
        // headerRect); its busy and sort glyphs' frame requests are kept below.
        const bool headerMissed = regionPaint && PaintExtentAccess::MissesClip(host, paintTransform, headerRect);
        if (auto* brush = headerMissed ? nullptr : host.GetSolidBrush(surfaceStyle.headerFill))
        {
            dc->FillRectangle(headerRect, brush);
        }
        // W5.4: the spinners and marquees move with the loop (curve.loop) while motion is allowed (not reduced, the Grid
        // enabled); otherwise they show their still picture.
        const bool loopsMove                         = ! Detail::MotionLandsAtOnce(&host, *this, MotionClass::Loop);
        const float loopPhase                        = GetShownLoopPhase(host);
        const float sortGlyphProgress                = GetShownSortGlyphProgress(host); // W5.4: its own wake, no frame request
        bool needsAnimation                          = false;
        const std::optional<size_t> busyHeaderColumn = ResolveHeaderBusyColumn();
        const VisibleColumnSpan visibleColumns       = ComputeVisibleColumnSpan(bodyRect.right);
        const GridScratchLoan<std::vector<VisibleBodyItem>> bodyItemsLoan(_paintBodyItems, _paintBodyItemsLent, lifetime); // W10.1
        CollectVisibleBodyItems(paintGroups, bodyRect, *bodyItemsLoan);
        if (! guard.IsCurrent())
        {
            return;
        }
        const std::vector<VisibleBodyItem>& visibleBodyItems = *bodyItemsLoan;
        visibleItemCount                                     = static_cast<uint64_t>(visibleBodyItems.size());

        dc->PushAxisAlignedClip(headerRect, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        auto popHeaderClip     = wil::scope_exit([dc]() noexcept { dc->PopAxisAlignedClip(); });
        const size_t headerEnd = headerMissed ? visibleColumns.beginIndex : visibleColumns.endIndex;
        for (size_t displayIndex = visibleColumns.beginIndex; displayIndex < headerEnd; ++displayIndex)
        {
            const size_t columnIndex   = GetModelColumnIndexForDisplayIndex(displayIndex);
            const float width          = _columnWidths[columnIndex];
            const float cellLeft       = GetColumnLeftDip(columnIndex);
            const D2D1_RECT_F cellRect = D2D1::RectF(cellLeft, bounds.top, cellLeft + width, headerRect.bottom);

            const D2D1_RECT_F visibleCellRect = ClipRectToRect(cellRect, headerRect);
            if (! IsNonEmptyRect(visibleCellRect))
            {
                continue;
            }

            D2D1_COLOR_F fill = headerStyle.fill;
            if (_pointerGesture.IsHeaderPress() && _pointerGesture.column == columnIndex)
            {
                fill = headerStyle.pressedFill;
            }
            else if (_hoveredColumn && _hoveredColumn.value() == columnIndex && ! _hoveredRow)
            {
                fill = headerStyle.hoveredFill;
            }
            if (auto* brush = host.GetSolidBrush(fill))
            {
                // W5.13: on whole device pixels, so that the next column's fill does not cover part of this column's separator.
                dc->FillRectangle(SnapRectToPixel(host, visibleCellRect), brush);
            }
            if (displayIndex + 1 < _columnDisplayOrder.size())
            {
                if (auto* brush = host.GetSolidBrush(headerStyle.separator))
                {
                    const float separatorX =
                        IsRightToLeft() ? HairlineEdgeCenterDip(host, visibleCellRect.left, 1.0f) : HairlineEdgeCenterDip(host, visibleCellRect.right, -1.0f);
                    dc->DrawLine(
                        D2D1::Point2F(separatorX, visibleCellRect.top), D2D1::Point2F(separatorX, visibleCellRect.bottom), brush, HairlineWidthDip(host));
                }
            }

            const GridColumnDesc* const columnDesc = ResolveColumnDesc(columnIndex);
            if (! guard.IsCurrent())
            {
                return;
            }
            if (! columnDesc)
            {
                continue;
            }
            const GridColumnDesc& column                  = *columnDesc;
            const GridSortGlyphVisualState sortGlyphState = ResolveSortGlyphVisualState(theme, columnIndex, sortGlyphProgress);
            const bool drawBusyGlyph                      = busyHeaderColumn && busyHeaderColumn.value() == columnIndex;
            float titleLeft                               = visibleCellRect.left + 8.0f;
            float titleRight                              = visibleCellRect.right - 8.0f;
            if (sortGlyphState.reservesSpace)
            {
                if (IsRightToLeft())
                    titleLeft += 18.0f;
                else
                    titleRight -= 18.0f;
            }
            if (drawBusyGlyph)
            {
                if (IsRightToLeft())
                    titleLeft += 18.0f;
                else
                    titleRight -= 18.0f;
            }
            DrawCenteredText(host,
                             column.title,
                             D2D1::RectF(titleLeft, visibleCellRect.top + 2.0f, std::max(titleLeft, titleRight), visibleCellRect.bottom - 2.0f),
                             FontRole::Header,
                             headerStyle.titleText,
                             DWRITE_TEXT_ALIGNMENT_LEADING,
                             DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                             false,
                             GetFlowDirection());
            if (drawBusyGlyph)
            {
                needsAnimation  = loopsMove;
                float busyLeft  = visibleCellRect.left + 8.0f;
                float busyRight = visibleCellRect.right - 8.0f;
                if (IsRightToLeft())
                    busyLeft += sortGlyphState.reservesSpace ? 18.0f : 0.0f;
                else if (sortGlyphState.reservesSpace)
                    busyRight -= 18.0f;
                const D2D1_RECT_F busyRect = IsRightToLeft()
                                                 ? D2D1::RectF(busyLeft, visibleCellRect.top + 2.0f, busyLeft + 14.0f, visibleCellRect.bottom - 2.0f)
                                                 : D2D1::RectF(busyRight - 14.0f, visibleCellRect.top + 2.0f, busyRight, visibleCellRect.bottom - 2.0f);
                DrawCenteredText(host,
                                 SpinnerFrameForPhase(loopsMove ? loopPhase : 0.0f),
                                 busyRect,
                                 FontRole::Header,
                                 headerStyle.busyGlyph,
                                 DWRITE_TEXT_ALIGNMENT_CENTER,
                                 DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                                 false);
            }
            // A glyph fading in or out draws an in-between colour: one of the paint's transition brushes (W5.4), never a
            // keyed brush per frame.
            const TransitionBrushScope transition(host, sortGlyphState.animating, TransitionBrushScope::NotedColors{});
            if (sortGlyphState.previousAlpha > 0.0f)
            {
                const D2D1_COLOR_F shown = WithOpacity(headerStyle.sortGlyph, sortGlyphState.previousAlpha);
                Detail::NoteMovingColor(shown, headerStyle.sortGlyph);
                DrawSortGlyph(host, visibleCellRect, sortGlyphState.previousDirection, shown, IsRightToLeft());
            }
            if (sortGlyphState.currentAlpha > 0.0f)
            {
                const D2D1_COLOR_F shown = WithOpacity(headerStyle.sortGlyph, sortGlyphState.currentAlpha);
                Detail::NoteMovingColor(shown, headerStyle.sortGlyph);
                DrawSortGlyph(host, visibleCellRect, sortGlyphState.currentDirection, shown, IsRightToLeft());
            }
        }
        dc->PopAxisAlignedClip();
        popHeaderClip.release();
        // The line along the header's bottom is drawn after the column headers, so that no column header's fill (plain, hovered,
        // pressed, being dragged or resized) covers it: it shows under every column header and beyond the last one.
        if (auto* brush = headerMissed ? nullptr : host.GetSolidBrush(surfaceStyle.headerBorder))
        {
            const float lineY = HairlineEdgeCenterDip(host, headerRect.bottom, -1.0f);
            dc->DrawLine(D2D1::Point2F(headerRect.left, lineY), D2D1::Point2F(headerRect.right, lineY), brush, HairlineWidthDip(host));
        }

        GridCellDataLoan cellDataLoan(_scratchCellData, _cellDataReleases, lifetime); // W10.1
        GridCellData& cellData = *cellDataLoan;
        // W10.3: a model that reports rows as pending is asked one GetRowRun per run of rows sharing a state; without one, the
        // one test here, every row is Ready and nothing below asks. A pending or failed row draws its fill, separators,
        // selection, hover and focus as any row, and in place of its cells a placeholder each once the grace has passed.
        IGridRowAvailability* const availability = RowAvailability();
        RowAvailabilityPaint rows;
        if (availability)
        {
            rows.nowMs    = host.GetAnimationTickMs();
            rows.showBars = _rowState->episode == PendingEpisode::Shown ||
                            (_rowState->episode == PendingEpisode::Grace && rows.nowMs - _rowState->episodeStartMs >= kPlaceholderGraceMs);
            for (const VisibleBodyItem& item : visibleBodyItems)
            {
                if (item.kind != VisibleBodyItem::Kind::Row)
                    continue;
                rows.firstViewRow = (std::min)(rows.firstViewRow, item.rowIndex);
                rows.lastViewRow  = (std::max)(rows.lastViewRow, item.rowIndex);
            }
            if (wholePaint)
                _rowState->placeholderRowRects.clear();
        }
        // W5.4: a row's hover fill (0 no hover, 1 the hover look): the fill moving for its stable id while it moves toward the
        // row's own hover state, that state otherwise (and always under reduced motion, in rainbow mode, where the hover lands at
        // once, and on a row that is not Ready). A fill in flight is drawn through the paint's transition brushes. This paint
        // records the row it lays each moving fill on (its frames repaint that row) and whether it drew it (a selected row draws
        // its selection), and asks the ticks of a fill it shows again (W3.4).
        const MotionPolicy policy = Detail::ThemeMotionPolicy(theme);
        const bool hoverFillsMove = ! Detail::ColorChangesLand(theme) && ! (theme.rainbowMode && ! theme.highContrast) && _motion &&
                                    std::ranges::any_of(_motion->hover, [](const Detail::AnimatedFloat& fill) noexcept { return ! fill.IsAtRest(); });
        // A whole paint says afresh which fills it drew; a region paint (a hover change, a fade frame) only adds the rows it drew.
        bool hoverFillPaintedBefore = false;
        if (_motion && ! verifierPaint)
            for (bool& painted : _motion->hoverPainted)
            {
                hoverFillPaintedBefore = painted || hoverFillPaintedBefore;
                if (wholePaint)
                    painted = false;
            }
        const TransitionBrushScope hoverTransition(host, hoverFillsMove, TransitionBrushScope::NotedColors{});
        const auto hoverFillOf = [&](uint64_t rowId, size_t rowIndex, bool hovered, bool selected) noexcept
        {
            const float rest = hovered ? 1.0f : 0.0f;
            if (! hoverFillsMove)
                return rest;
            for (size_t slot = 0u; slot < Motion::kHoverSlots; ++slot)
            {
                const Detail::AnimatedFloat& fill = _motion->hover[slot];
                if (fill.IsAtRest() || _motion->hoverRowId[slot] != rowId || fill.Target() != rest)
                    continue;
                if (! verifierPaint)
                {
                    _motion->hoverRow[slot]     = rowIndex;
                    _motion->hoverPainted[slot] = ! selected;
                }
                return Detail::ShownValue(&host, fill);
            }
            return rest;
        };
        // W5.4: a row's selection look (0 unselected, 1 selected), as its hover fill: the look moving for its stable id while it
        // moves toward the row's own selection, that selection otherwise (and always in High Contrast, in rainbow mode, under
        // reduced motion and on a row that is not Ready). Each row whose look moves notes its colours in a transition brush scope
        // of its own (TransitionBrushScope's limit is per scope).
        const bool selectionLooksMove = ! SelectionLooksLand(theme) && _motion &&
                                        std::ranges::any_of(_motion->selection, [](const Detail::AnimatedFloat& look) noexcept { return ! look.IsAtRest(); });
        bool selectionPaintedBefore   = false;
        if (_motion && ! verifierPaint)
            for (bool& painted : _motion->selectionPainted)
            {
                selectionPaintedBefore = painted || selectionPaintedBefore;
                if (wholePaint)
                    painted = false;
            }
        const auto selectionOf = [&](uint64_t rowId, size_t rowIndex, bool selected) noexcept
        {
            const float rest = selected ? 1.0f : 0.0f;
            if (! selectionLooksMove)
                return rest;
            for (size_t slot = 0u; slot < Motion::kSelectionSlots; ++slot)
            {
                const Detail::AnimatedFloat& look = _motion->selection[slot];
                if (look.IsAtRest() || _motion->selectionRowId[slot] != rowId || look.Target() != rest)
                    continue;
                if (! verifierPaint)
                {
                    _motion->selectionRow[slot]     = rowIndex;
                    _motion->selectionPainted[slot] = true;
                }
                return Detail::ShownValue(&host, look);
            }
            return rest;
        };
        // W5.5: the rows' glide, only with the layout transition on (a Grid with it off reads nothing here). The paint draws each
        // gliding row at its offset; a whole paint records the Ready rows it draws (the next change's "before") and, the first
        // after a data change, starts the glide: each row it draws that the record holds at another place starts there. The
        // frame verifier's paints draw the same and change nothing.
        if (_layoutTransitionEnabled && wholePaint && ! _rowGlide)
            static_cast<void>(Detail::EnsureMotionBlock(_rowGlide));
        Detail::NoteMotionOffsetPaint(Detail::ScrollGlides(_scrollFeel.get()));
        RowGlide* const rowGlide  = _layoutTransitionEnabled ? _rowGlide.get() : nullptr;
        bool rowGlideStarts       = false;
        size_t rowGlideStarted    = 0u;
        float rowGlideShown       = 1.0f;
        float rowGlidePixelScale  = 1.0f;
        const bool rowGlideRecord = rowGlide && wholePaint;
        if (rowGlide)
        {
            RowGlide::Key key = RowGlide::MakeKey(*this, host);
            uint64_t headers  = 1469598103934665603ull;
            for (const VisibleBodyItem& item : visibleBodyItems)
                if (item.kind == VisibleBodyItem::Kind::GroupHeader)
                    headers = (headers ^ ((static_cast<uint64_t>(item.groupIndex) << 32u) | std::bit_cast<uint32_t>(item.rectDip.top))) * 1099511628211ull;
            key.groupHeaders   = headers;
            rowGlidePixelScale = key.pixelScale;
            if (! verifierPaint)
            {
                rowGlide->bodyRect = bodyRect;
                // A glide drawn under another geometry than its start's lands (a scroll, a resize, a DPI or column change).
                if (rowGlide->IsGliding() && ! rowGlide->glideKey.SamePlaces(key, true))
                    rowGlide->Land();
                if (wholePaint && rowGlide->changePending)
                {
                    rowGlide->changePending = false;
                    rowGlideStarts          = rowGlide->drawnValid && rowGlide->drawnKey.SamePlaces(key, true) &&
                                              ! Detail::StateChangeLandsAtOnce(&host, *this, MotionClass::Spatial);
                    // A glide in flight goes on from where its rows are drawn: the record's rest tops plus its offsets now (the
                    // frame before drew them so, region frames included), read before it lands.
                    if (rowGlideStarts && rowGlide->IsGliding())
                        rowGlide->AddShownOffsets(rowGlide->ShownProgress(host), key.pixelScale);
                    rowGlide->Land();
                    rowGlide->glideKey = key;
                }
                if (wholePaint)
                {
                    rowGlide->drawnValid   = false; // until this paint ends: one cut short leaves no record
                    rowGlide->drawnKey     = key;
                    rowGlide->nextCount    = 0u;
                    rowGlide->nextOverflow = false;
                }
            }
            const float frozen = Detail::LayoutGlideFrozenProgress();
            rowGlideShown      = rowGlideStarts ? (frozen >= 0.0f ? frozen : 0.0f) : rowGlide->ShownProgress(host);
        }
        dc->PushAxisAlignedClip(bodyRect, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        auto popBodyClip = wil::scope_exit([dc]() noexcept { dc->PopAxisAlignedClip(); });
        for (const VisibleBodyItem& item : visibleBodyItems)
        {
            D2D1_RECT_F visibleItemRect = ClipRectToRect(item.rectDip, bodyRect);
            if (! IsNonEmptyRect(visibleItemRect))
            {
                continue;
            }
            // W10.1 slice E: everything an item draws lies inside visibleItemRect (InvalidateHoverRows), so an item the region
            // paint's clip misses is skipped before any model call for it. While rows glide a row may be drawn away from that
            // rectangle (W5.5): none is skipped.
            if (regionPaint && ! (rowGlide && rowGlide->IsGliding()) && PaintExtentAccess::MissesClip(host, paintTransform, visibleItemRect))
            {
                continue;
            }

            if (item.kind == VisibleBodyItem::Kind::GroupHeader)
            {
                const GridGroupDesc& group = paintGroups[item.groupIndex];
                if (auto* brush = host.GetSolidBrush(headerStyle.groupFill))
                {
                    dc->FillRectangle(visibleItemRect, brush);
                }
                if (auto* brush = host.GetSolidBrush(headerStyle.groupSeparator))
                {
                    dc->DrawLine(D2D1::Point2F(visibleItemRect.left, HairlineEdgeCenterDip(host, visibleItemRect.bottom, -1.0f)),
                                 D2D1::Point2F(visibleItemRect.right, HairlineEdgeCenterDip(host, visibleItemRect.bottom, -1.0f)),
                                 brush,
                                 HairlineWidthDip(host));
                }
                DrawGroupDisclosureGlyph(host, item.rectDip, group.collapsed, headerStyle.groupGlyph, IsRightToLeft());
                DrawCenteredText(host,
                                 group.title,
                                 IsRightToLeft() ? D2D1::RectF(bodyRect.left + 8.0f,
                                                               item.rectDip.top + 2.0f,
                                                               std::max(bodyRect.left + 8.0f, item.rectDip.right - 24.0f),
                                                               item.rectDip.bottom - 2.0f)
                                                 : D2D1::RectF(item.rectDip.left + 24.0f,
                                                               item.rectDip.top + 2.0f,
                                                               std::max(item.rectDip.left + 24.0f, bodyRect.right - 8.0f),
                                                               item.rectDip.bottom - 2.0f),
                                 FontRole::Header,
                                 headerStyle.groupText,
                                 DWRITE_TEXT_ALIGNMENT_LEADING,
                                 DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                                 false,
                                 GetFlowDirection());
                continue;
            }

            const size_t rowIndex = item.rowIndex;
            const uint64_t rowId  = paintModel->GetStableRowId(rowIndex);
            if (! guard.IsCurrent())
            {
                return;
            }
            ModelRowState rowState = ModelRowState::Ready;
            if (availability)
            {
                if (rowIndex < rows.runFirst || rowIndex - rows.runFirst >= rows.run.count)
                {
                    // The run starting here, over the rows up to the last one in view (a collapsed group's rows between
                    // are only state).
                    const size_t maxCount = rows.lastViewRow >= rowIndex ? rows.lastViewRow - rowIndex + 1u : 1u;
                    ++Detail::Work().lists.gridRowRuns;
                    rows.run = availability->GetRowRun(rowIndex, maxCount);
                    if (! guard.IsCurrent())
                    {
                        return;
                    }
                    rows.run.count = std::clamp(rows.run.count, size_t{1u}, maxCount);
                    rows.runFirst  = rowIndex;
                }
                rowState = rows.run.state;
                if (rowState != ModelRowState::Ready)
                {
                    rows.paintedPending = true;
                    rows.paintedWaiting = rows.paintedWaiting || rowState == ModelRowState::Pending;
                    rows.pendingLow     = (std::min)(rows.pendingLow, rowIndex);
                    rows.pendingHigh    = (std::max)(rows.pendingHigh, rowIndex);
                }
            }
            const bool rowReady         = rowState == ModelRowState::Ready;
            const bool rowSelected      = _selectionModel.IsSelected(rowId);
            const bool rowHovered       = _hoveredRow && _hoveredRow.value() == rowIndex;
            const GridRowStyle rowStyle = rowReady ? paintModel->GetRowStyle(rowIndex) : GridRowStyle{};
            if (! guard.IsCurrent())
            {
                return;
            }
            D2D1_RECT_F rowRect = item.rectDip;
            // W5.5: a Ready row's glide offset (a row that is not Ready takes its place at once), and its record.
            if (rowGlide && rowReady)
            {
                float offset = 0.0f;
                if (rowGlideStarts)
                {
                    const std::optional<float> drawnTop = rowGlide->DrawnTop(rowId);
                    if (drawnTop && *drawnTop != rowRect.top && rowGlideStarted < RowGlide::kRows)
                    {
                        rowGlide->moving[rowGlideStarted++] = RowGlide::Place{rowId, *drawnTop - rowRect.top};
                        offset                              = RowGlide::Offset(*drawnTop - rowRect.top, rowGlideShown, rowGlidePixelScale);
                    }
                }
                else if (rowGlide->IsGliding())
                {
                    if (const std::optional<float> start = rowGlide->MovingStart(rowId))
                        offset = RowGlide::Offset(*start, rowGlideShown, rowGlidePixelScale);
                }
                if (rowGlideRecord && ! verifierPaint)
                {
                    if (rowGlide->nextCount < RowGlide::kRows)
                        rowGlide->next[rowGlide->nextCount++] = RowGlide::Place{rowId, rowRect.top};
                    else
                        rowGlide->nextOverflow = true;
                }
                Detail::NoteMotionOffsetPaint(offset != 0.0f);
                if (offset != 0.0f)
                {
                    rowRect.top += offset;
                    rowRect.bottom += offset;
                    visibleItemRect = ClipRectToRect(rowRect, bodyRect);
                    if (! IsNonEmptyRect(visibleItemRect))
                        continue;
                }
            }
            // W5.4: the row's selection look in flight (a Ready row only): every colour the selection changes moves from the
            // row's unselected look to its selected look with the same progress, noted in the row's own transition brush scope.
            const float rowSelection  = rowReady ? selectionOf(rowId, rowIndex, rowSelected) : (rowSelected ? 1.0f : 0.0f);
            const bool selectionMoves = rowSelection != (rowSelected ? 1.0f : 0.0f);
            const TransitionBrushScope selectionTransition(host, selectionMoves, TransitionBrushScope::NotedColors{});
            // W5.4: only the fill moves with the hover (a selected row shows its selection; the text depends on the hover only
            // in rainbow mode, where the hover lands at once): the fill between the row's look without and with the hover. The
            // colours drawn from the fill (a marquee's track, a swatch's border and translucent fill) move with it. While the
            // selection look moves, the hover fill moves on its unselected end.
            const float rowHoverFill = rowReady ? hoverFillOf(rowId, rowIndex, rowHovered, rowSelected && ! selectionMoves) : (rowHovered ? 1.0f : 0.0f);
            const bool rowCurrent    = _currentRowId && *_currentRowId == rowId;
            // The row's look with the selection `selected`, its fill under the hover fill in flight; `fillMoves` tells whether the
            // hover moves it and `restFill` is its fill at rest, for the colours drawn from it.
            const auto lookOf = [&](bool selected, bool& fillMoves, D2D1_COLOR_F& restFill) noexcept
            {
                GridResolvedRowVisuals look = ResolveGridRowVisuals(theme, rowStyle, rowIndex, selected, HasFocus(), rowHovered, _visualMode);
                restFill                    = look.fill;
                fillMoves                   = ! selected && rowHoverFill != (rowHovered ? 1.0f : 0.0f);
                if (fillMoves)
                {
                    const GridResolvedRowVisuals other = ResolveGridRowVisuals(theme, rowStyle, rowIndex, selected, HasFocus(), ! rowHovered, _visualMode);
                    const D2D1_COLOR_F& unhovered      = rowHovered ? other.fill : look.fill;
                    const D2D1_COLOR_F& hovered        = rowHovered ? look.fill : other.fill;
                    look.fill                          = Detail::MixMotionColor(unhovered, hovered, rowHoverFill);
                }
                ResolveGridRowFocus(theme, selected, rowCurrent, HasFocus(), rowCurrent && HasFocus() && host.IsKeyboardFocusVisible(), look);
                return look;
            };
            bool rowFillMoves                 = false;
            D2D1_COLOR_F restFill             = {}; // the fill at rest, for the colours drawn from it
            GridResolvedRowVisuals rowVisuals = lookOf(rowSelected, rowFillMoves, restFill);
            // The row's two looks while its selection look moves (unselected, selected), and whether the hover moves the first.
            GridResolvedRowVisuals unselectedLook{};
            GridResolvedRowVisuals selectedLook{};
            bool unselectedFillMoves = false;
            if (selectionMoves)
            {
                bool otherFillMoves = false;
                D2D1_COLOR_F otherRestFill{};
                const GridResolvedRowVisuals other = lookOf(! rowSelected, otherFillMoves, otherRestFill);
                unselectedLook                     = rowSelected ? other : rowVisuals;
                selectedLook                       = rowSelected ? rowVisuals : other;
                unselectedFillMoves                = rowSelected ? otherFillMoves : rowFillMoves;
                const D2D1_COLOR_F unselectedRest  = rowSelected ? otherRestFill : restFill;
                rowVisuals.fill        = Detail::MixMotionColor(unselectedLook.fill, selectedLook.fill, rowSelection, unselectedRest, selectedLook.fill);
                rowVisuals.text        = Detail::MixMotionColor(unselectedLook.text, selectedLook.text, rowSelection);
                rowVisuals.focus       = Detail::MixMotionColor(Detail::ShownColor(unselectedLook.focus, unselectedLook.showFocus),
                                                                Detail::ShownColor(selectedLook.focus, selectedLook.showFocus),
                                                                rowSelection);
                rowVisuals.showFocus   = unselectedLook.showFocus || selectedLook.showFocus;
                rowVisuals.usesRainbow = false;
                rowFillMoves           = false; // the colours drawn from the fill move by the selection's ends (mixLooks)
            }
            // A colour drawn from the row's look, between its value on each end: noted when the hover moves the unselected end
            // (an end in between is no rest colour).
            const auto mixLooks = [&](const D2D1_COLOR_F& unselected, const D2D1_COLOR_F& selected) noexcept
            {
                const D2D1_COLOR_F shown = Detail::MixMotionColor(unselected, selected, rowSelection);
                if (unselectedFillMoves)
                    TransitionBrushScope::Note(shown);
                return shown;
            };
            const auto noteFromFill = [&](const D2D1_COLOR_F& shown, const D2D1_COLOR_F& rest) noexcept
            {
                if (rowFillMoves)
                    Detail::NoteMovingColor(shown, rest);
            };
            const D2D1_COLOR_F rowFill = rowVisuals.fill;
            const D2D1_COLOR_F rowText = rowVisuals.text;

            if (rowFill.a > 0.0f)
            {
                if (rowVisuals.roundedFill)
                {
                    const D2D1_RECT_F roundedFillRect =
                        D2D1::RectF(visibleItemRect.left + 1.0f, visibleItemRect.top + 1.0f, visibleItemRect.right - 1.0f, visibleItemRect.bottom - 1.0f);
                    if (IsNonEmptyRect(roundedFillRect))
                    {
                        const D2D1_ROUNDED_RECT rounded = D2D1::RoundedRect(roundedFillRect, 2.0f, 2.0f);
                        if (auto* brush = host.GetSolidBrush(rowFill))
                        {
                            dc->FillRoundedRectangle(&rounded, brush);
                        }
                    }
                }
                else
                {
                    if (auto* brush = host.GetSolidBrush(rowFill))
                    {
                        // W5.13: on whole device pixels, as the header cells, so that the fill stops at the pixel edge the
                        // separator above it ends at instead of covering part of it.
                        dc->FillRectangle(SnapRectToPixel(host, visibleItemRect), brush);
                    }
                }
            }
            if (rowVisuals.showSeparator)
            {
                if (auto* brush = host.GetSolidBrush(surfaceStyle.rowSeparator))
                {
                    dc->DrawLine(D2D1::Point2F(visibleItemRect.left, HairlineEdgeCenterDip(host, visibleItemRect.bottom, -1.0f)),
                                 D2D1::Point2F(visibleItemRect.right, HairlineEdgeCenterDip(host, visibleItemRect.bottom, -1.0f)),
                                 brush,
                                 HairlineWidthDip(host));
                }
            }

            if (availability && ! verifierPaint)
            {
                // This row's placeholders, if it had any, are drawn again below or gone.
                std::erase_if(_rowState->placeholderRowRects,
                              [&](const D2D1_RECT_F& rect) noexcept
                {
                    return rect.left == visibleItemRect.left && rect.top == visibleItemRect.top && rect.right == visibleItemRect.right &&
                           rect.bottom == visibleItemRect.bottom;
                });
            }
            if (! rowReady)
            {
                PaintPlaceholderCells(host,
                                      PlaceholderRow{.rowRect         = rowRect,
                                                     .visibleItemRect = visibleItemRect,
                                                     .bodyRect        = bodyRect,
                                                     .rowId           = rowId,
                                                     .opaqueFill      = CompositeOverBackground(rowFill, surfaceStyle.fill),
                                                     .text            = rowText,
                                                     .separator       = surfaceStyle.columnSeparator,
                                                     .beginDisplay    = visibleColumns.beginIndex,
                                                     .endDisplay      = visibleColumns.endIndex,
                                                     .selected        = rowSelected,
                                                     .failed          = rowState == ModelRowState::Failed,
                                                     .showBars        = rows.showBars,
                                                     .record          = ! verifierPaint && rowState == ModelRowState::Pending});
                if (! guard.IsCurrent())
                {
                    return;
                }
            }
            const size_t cellEnd = rowReady ? visibleColumns.endIndex : visibleColumns.beginIndex; // a pending row reads no cell
            for (size_t displayIndex = visibleColumns.beginIndex; displayIndex < cellEnd; ++displayIndex)
            {
                const size_t columnIndex   = GetModelColumnIndexForDisplayIndex(displayIndex);
                const float width          = _columnWidths[columnIndex];
                const float cellLeft       = GetColumnLeftDip(columnIndex);
                const D2D1_RECT_F cellRect = D2D1::RectF(cellLeft, rowRect.top, cellLeft + width, rowRect.bottom);

                const D2D1_RECT_F visibleCellRect = ClipRectToRect(cellRect, bodyRect);
                if (! IsNonEmptyRect(visibleCellRect))
                {
                    continue;
                }

                if (displayIndex + 1 < _columnDisplayOrder.size())
                {
                    if (auto* brush = host.GetSolidBrush(surfaceStyle.columnSeparator))
                    {
                        const float separatorX = IsRightToLeft() ? HairlineEdgeCenterDip(host, visibleCellRect.left, 1.0f)
                                                                 : HairlineEdgeCenterDip(host, visibleCellRect.right, -1.0f);
                        dc->DrawLine(
                            D2D1::Point2F(separatorX, visibleCellRect.top), D2D1::Point2F(separatorX, visibleCellRect.bottom), brush, HairlineWidthDip(host));
                    }
                }
                ResetGridCellData(cellData);
                paintModel->GetCellData(rowIndex, columnIndex, cellData);
                if (! guard.IsCurrent())
                {
                    return;
                }
                ++visibleCellDataReadCount;
                const D2D1_RECT_F contentRect =
                    D2D1::RectF(std::max(cellRect.left + 8.0f, bodyRect.left + 8.0f),
                                cellRect.top + 3.0f,
                                std::max(std::max(cellRect.left + 8.0f, bodyRect.left + 8.0f), std::min(cellRect.right - 8.0f, bodyRect.right - 8.0f)),
                                cellRect.bottom - 3.0f);
                if (cellData.kind == GridCellKind::Spinner)
                {
                    const bool cellAnimates = loopsMove;
                    if (! verifierPaint)
                        _animatedVisibleCells = _animatedVisibleCells.value_or(false) || cellAnimates;
                    needsAnimation = needsAnimation || cellAnimates;
                    std::wstring displayText;
                    const std::wstring_view frame = SpinnerFrameForPhase(loopsMove ? loopPhase : 0.0f);
                    if (cellData.text.empty())
                    {
                        displayText.assign(frame);
                    }
                    else
                    {
                        displayText.assign(frame);
                        displayText.push_back(L' ');
                        displayText.append(cellData.text);
                    }

                    DrawCenteredText(
                        host,
                        displayText,
                        contentRect,
                        FontRole::Body,
                        selectionMoves ? mixLooks(ResolveGridBusyColor(theme, unselectedLook.text, false), ResolveGridBusyColor(theme, selectedLook.text, true))
                                       : ResolveGridBusyColor(theme, rowText, rowSelected),
                        cellData.textAlignment,
                        DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                        false,
                        GetFlowDirection());
                }
                else if (cellData.kind == GridCellKind::Marquee)
                {
                    const bool cellAnimates = loopsMove && cellData.progress <= 0.0f;
                    if (! verifierPaint)
                    {
                        _animatedVisibleCells = _animatedVisibleCells.value_or(false) || cellAnimates;
                        _marqueeShown         = _marqueeShown || cellAnimates; // a marquee moves every frame (AdvanceLoop)
                    }
                    needsAnimation              = needsAnimation || cellAnimates;
                    const D2D1_RECT_F trackRect = D2D1::RectF(contentRect.left, contentRect.top + 6.0f, contentRect.right, contentRect.bottom - 6.0f);
                    if (trackRect.right > trackRect.left && trackRect.bottom > trackRect.top)
                    {
                        GridProgressVisualStyle progressStyle = ResolveGridProgressVisualStyle(theme, rowFill, rowText, rowSelected);
                        if (selectionMoves)
                        {
                            const GridProgressVisualStyle unselected = ResolveGridProgressVisualStyle(theme, unselectedLook.fill, unselectedLook.text, false);
                            const GridProgressVisualStyle selected   = ResolveGridProgressVisualStyle(theme, selectedLook.fill, selectedLook.text, true);
                            progressStyle.track                      = mixLooks(unselected.track, selected.track);
                            progressStyle.fill                       = mixLooks(unselected.fill, selected.fill);
                        }
                        if (rowFillMoves)
                            noteFromFill(progressStyle.track, ResolveGridProgressVisualStyle(theme, restFill, rowText, rowSelected).track);
                        const D2D1_ROUNDED_RECT trackRounded = D2D1::RoundedRect(trackRect, 4.0f, 4.0f);
                        if (auto* brush = host.GetSolidBrush(progressStyle.track))
                        {
                            dc->FillRoundedRectangle(&trackRounded, brush);
                        }

                        D2D1_RECT_F fillRect = (cellData.progress > 0.0f) ? ComputeProgressFillRect(trackRect, cellData.progress)
                                                                          : ComputeMarqueeFillRect(trackRect, loopsMove ? loopPhase : kStillMarqueePhase);
                        if (IsRightToLeft())
                        {
                            const float fillWidth = fillRect.right - fillRect.left;
                            fillRect.left         = trackRect.right - fillWidth;
                            fillRect.right        = trackRect.right;
                        }
                        if (fillRect.right > fillRect.left)
                        {
                            Detail::NoteMotionOffsetPaint(cellAnimates && loopPhase != kStillMarqueePhase);
                            const D2D1_ROUNDED_RECT fillRounded = D2D1::RoundedRect(fillRect, 4.0f, 4.0f);
                            if (auto* brush = host.GetSolidBrush(progressStyle.fill))
                            {
                                dc->FillRoundedRectangle(&fillRounded, brush);
                            }
                        }
                    }

                    if (! cellData.text.empty())
                    {
                        DrawCenteredText(host,
                                         cellData.text,
                                         contentRect,
                                         FontRole::Small,
                                         rowText,
                                         DWRITE_TEXT_ALIGNMENT_CENTER,
                                         DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                                         false,
                                         GetFlowDirection());
                    }
                }
                else
                {
                    const GridColumnDesc* const columnDesc = ResolveColumnDesc(columnIndex);
                    if (! guard.IsCurrent())
                    {
                        return;
                    }
                    if (! columnDesc)
                    {
                        continue;
                    }
                    const GridCellLayoutMetrics layout = ComputeCellLayoutMetrics(host, cellRect, *columnDesc, cellData);
                    GridResolvedCellVisuals cellVisuals{};
                    if (layout.hasCheckbox || layout.hasSwatch || layout.hasBadge)
                    {
                        cellVisuals = ResolveGridCellVisuals(theme, rowVisuals, rowSelected, rowHovered, cellData);
                        if (selectionMoves)
                        {
                            // W5.4: the checkbox, the swatch and the badge move with the selection look, each colour between
                            // its look on the unselected row and on the selected one.
                            const GridResolvedCellVisuals unselected = ResolveGridCellVisuals(theme, unselectedLook, false, rowHovered, cellData);
                            const GridResolvedCellVisuals selected   = ResolveGridCellVisuals(theme, selectedLook, true, rowHovered, cellData);
                            if (cellVisuals.checkbox && unselected.checkbox && selected.checkbox)
                            {
                                cellVisuals.checkbox->indicatorFill   = mixLooks(unselected.checkbox->indicatorFill, selected.checkbox->indicatorFill);
                                cellVisuals.checkbox->indicatorBorder = mixLooks(unselected.checkbox->indicatorBorder, selected.checkbox->indicatorBorder);
                                cellVisuals.checkbox->check           = mixLooks(unselected.checkbox->check, selected.checkbox->check);
                            }
                            if (cellVisuals.swatch && unselected.swatch && selected.swatch)
                            {
                                cellVisuals.swatch->fill   = mixLooks(unselected.swatch->fill, selected.swatch->fill);
                                cellVisuals.swatch->border = mixLooks(unselected.swatch->border, selected.swatch->border);
                            }
                            if (cellVisuals.badge && unselected.badge && selected.badge)
                            {
                                cellVisuals.badge->fill = mixLooks(unselected.badge->fill, selected.badge->fill);
                                cellVisuals.badge->text = mixLooks(unselected.badge->text, selected.badge->text);
                            }
                        }
                    }
                    if (layout.hasCheckbox)
                    {
                        const float indicatorSize =
                            std::min(layout.checkboxRect.right - layout.checkboxRect.left, layout.checkboxRect.bottom - layout.checkboxRect.top);
                        const D2D1_RECT_F indicatorRect = D2D1::RectF(layout.checkboxRect.left,
                                                                      layout.checkboxRect.top,
                                                                      layout.checkboxRect.left + indicatorSize,
                                                                      layout.checkboxRect.top + indicatorSize);
                        if (cellVisuals.checkbox.has_value())
                        {
                            const GridCheckboxVisualStyle checkboxStyle = cellVisuals.checkbox.value();
                            DrawRoundedRect(host, indicatorRect, checkboxStyle.indicatorFill, checkboxStyle.indicatorBorder, 4.0f);
                            if (cellData.checked)
                            {
                                const D2D1_RECT_F checkRect = InflateRect(indicatorRect, -1.0f, -1.0f);
                                DrawCenteredText(host,
                                                 GetCheckboxCheckGlyph(host),
                                                 checkRect,
                                                 GetCheckboxCheckFontRole(host),
                                                 checkboxStyle.check,
                                                 DWRITE_TEXT_ALIGNMENT_CENTER,
                                                 DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                                                 false);
                            }
                        }
                    }

                    if (layout.hasIcon)
                    {
                        bool drewBitmapIcon = false;
                        if (cellData.iconIndex >= 0 && _delegate)
                        {
                            const float targetDipSize =
                                std::max(1.0f, std::min(layout.iconRect.right - layout.iconRect.left, layout.iconRect.bottom - layout.iconRect.top));
                            wil::com_ptr<ID2D1Bitmap1> bitmap;
                            {
                                // W5.13: the delegate makes device-size bitmaps from the context: at the surface's DPI, its world in DIPs.
                                const PaintExtentAccess::HostScaleScope hostScale(host);
                                bitmap = _delegate->GetGridIconBitmap(*this, cellData.iconIndex, targetDipSize, dc);
                            }
                            if (! guard.IsCurrent())
                            {
                                return;
                            }
                            if (bitmap)
                            {
                                dc->DrawBitmap(bitmap.get(), layout.iconRect, 1.0f, D2D1_INTERPOLATION_MODE_LINEAR);
                                drewBitmapIcon = true;
                            }
                        }

                        if (! drewBitmapIcon && ! cellData.iconText.empty())
                        {
                            DrawCenteredText(host,
                                             cellData.iconText,
                                             layout.iconRect,
                                             ResolveIconTextFontRole(cellData.iconText),
                                             selectionMoves ? mixLooks(ResolveListIconColor(theme, unselectedLook.text, false),
                                                                       ResolveListIconColor(theme, selectedLook.text, true))
                                                            : ResolveListIconColor(theme, rowText, rowSelected),
                                             DWRITE_TEXT_ALIGNMENT_CENTER,
                                             DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                                             false);
                        }
                    }

                    if (layout.hasSwatch)
                    {
                        if (cellVisuals.swatch.has_value())
                        {
                            const GridSwatchVisualStyle swatchStyle = cellVisuals.swatch.value();
                            if (rowFillMoves)
                            {
                                const GridSwatchVisualStyle restSwatch = ResolveGridSwatchVisualStyle(theme, restFill, rowText, rowSelected, cellData);
                                noteFromFill(swatchStyle.fill, restSwatch.fill);
                                noteFromFill(swatchStyle.border, restSwatch.border);
                            }
                            DrawRoundedRect(host, layout.swatchRect, swatchStyle.fill, swatchStyle.border, 4.0f);
                        }
                    }

                    if (layout.hasBadge)
                    {
                        if (cellVisuals.badge.has_value())
                        {
                            const GridBadgeVisualStyle badgeStyle = cellVisuals.badge.value();
                            DrawRoundedRect(host, layout.badgeRect, badgeStyle.fill, D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f), 9.0f);
                            DrawCenteredText(host,
                                             cellData.badgeText,
                                             layout.badgeRect,
                                             FontRole::Small,
                                             badgeStyle.text,
                                             DWRITE_TEXT_ALIGNMENT_CENTER,
                                             DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                                             false,
                                             GetFlowDirection());
                        }
                    }

                    // W10.1 review L7: multiline ink (stacked marks over the first line or under the last) may reach past the
                    // cell's insets; it is clipped to its own row in every paint, so a region paint of a neighbouring row, which
                    // does not draw this row, neither cuts nor loses it.
                    if (UsesMultilineCellText(cellData))
                    {
                        dc->PushAxisAlignedClip(visibleItemRect, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                        const auto popInkClip = wil::scope_exit([dc]() noexcept { dc->PopAxisAlignedClip(); });
                        DrawCellText(host, cellData, layout.textRect, rowText);
                    }
                    else
                    {
                        DrawCellText(host, cellData, layout.textRect, rowText);
                    }
                }
            }

            // Over the cells and their separators, so that no column boundary cuts the ring.
            auto* const focusBrush = rowVisuals.showFocus ? host.GetSolidBrush(rowVisuals.focus) : nullptr;
            if (focusBrush)
            {
                // W5.13: the ring's outer edge is the border's inner edge (the hairline, two pixels at 150 and 175%, drawn last),
                // never less than the 1 DIP it always kept, so it lies where it did at 100 and 125% and the border covers none of it.
                const float ringInset       = (std::max)(1.0f, HairlineWidthDip(host)) + 0.5f;
                const D2D1_RECT_F focusRect = InflateRect(visibleItemRect, -ringInset, -ringInset);
                if (IsNonEmptyRect(focusRect))
                {
                    const float radius               = rowVisuals.roundedFill ? 2.0f : 0.0f;
                    const D2D1_ROUNDED_RECT ringRect = D2D1::RoundedRect(focusRect, radius, radius);
                    dc->DrawRoundedRectangle(&ringRect, focusBrush, 1.0f);
                }
                // Once the keyboard chose a column, the focused row also outlines that cell (the one InspectFocusedCell opens).
                if (_showCurrentCell && _activeColumn && *_activeColumn < _columnWidths.size() && _columnDisplayOrder.size() > 1u)
                {
                    const float cellLeft           = GetColumnLeftDip(*_activeColumn);
                    const D2D1_RECT_F cellRect     = D2D1::RectF(cellLeft, rowRect.top, cellLeft + _columnWidths[*_activeColumn], rowRect.bottom);
                    const D2D1_RECT_F cellRingRect = InflateRect(ClipRectToRect(cellRect, bodyRect), -3.5f, -3.5f);
                    if (IsNonEmptyRect(cellRingRect))
                    {
                        dc->DrawRectangle(cellRingRect, focusBrush, 1.0f);
                    }
                }
            }
        }
        if (theme.scrollEdgeFadeDip > 0.0f && ! theme.highContrast)
        {
            // W5.7: the edges fade over rows scrolled past them (the theme's depth; none in High Contrast, whatever the
            // palette's depth).
            const double fadeExtent = GetVerticalScrollableExtent();
            if (! guard.IsCurrent())
            {
                return;
            }
            Detail::PaintScrollEdgeFades(host, bodyRect, theme.surfaceBackground, theme.scrollEdgeFadeDip, _verticalScrollDip, fadeExtent);
        }
        dc->PopAxisAlignedClip();
        popBodyClip.release();
        // W5.5: the record becomes the last paint's rows (more than it holds: none, so the next change lands at once), and the
        // glide this paint started moves its rows to their places from the paint's instant.
        if (rowGlide && ! verifierPaint)
        {
            const auto byId = [](const RowGlide::Place& a, const RowGlide::Place& b) noexcept { return a.id < b.id; };
            if (rowGlideRecord)
            {
                std::sort(rowGlide->next.begin(), rowGlide->next.begin() + static_cast<std::ptrdiff_t>(rowGlide->nextCount), byId);
                std::copy_n(rowGlide->next.begin(), rowGlide->nextCount, rowGlide->drawn.begin());
                rowGlide->drawnCount = rowGlide->nextCount;
                rowGlide->drawnValid = ! rowGlide->nextOverflow;
            }
            if (rowGlideStarted != 0u)
            {
                std::sort(rowGlide->moving.begin(), rowGlide->moving.begin() + static_cast<std::ptrdiff_t>(rowGlideStarted), byId);
                rowGlide->movingCount = rowGlideStarted;
                rowGlide->progress.Snap(0.0f);
                rowGlide->progress.Retarget(
                    1.0f, Detail::MotionToken::SpringSpatial, Detail::AnimationClockUs(host.GetAnimationTickMs()), Detail::HostMotionPolicy(host));
                RequestMotionTicks(host);
                if (! guard.IsCurrent())
                    return;
            }
        }
        // W5.4: a moving hover fill or selection look shown again (its row scrolled back into view or unselected) asks for the
        // ticks it went without.
        const auto anyPainted = [](const auto& painted) noexcept { return std::ranges::any_of(painted, [](bool drawn) noexcept { return drawn; }); };
        if (_motion && ! verifierPaint &&
            ((! hoverFillPaintedBefore && anyPainted(_motion->hoverPainted)) || (! selectionPaintedBefore && anyPainted(_motion->selectionPainted))))
        {
            RequestMotionTicks(host);
            if (! guard.IsCurrent())
                return;
        }
        // A moving hover fill or selection look this paint does not draw (its row out of view, selected, or another row now) asks
        // no frames (W3.4) but one tick at its settle, which lands it unseen so that the block goes.
        if (_motion && ! verifierPaint)
        {
            const uint64_t unseenSettleMs = UnseenMotionSettleMs();
            if (unseenSettleMs != 0u)
                MotionScheduleAccess::RequestAt(host, *this, unseenSettleMs, false, unseenSettleMs);
        }

        if (availability && ! verifierPaint)
        {
            // W10.3: the pending episode starts at the first paint that meets a pending row and ends at the first whole paint
            // that meets none; the placeholders wait for its grace (one tick asked at its end), and show from the whole paint
            // after it. A region paint draws them once the grace is over, and leaves the episode to the whole paints. A failed row
            // has no bar (it draws its text at once): it neither starts nor keeps an episode.
            if (rows.paintedWaiting && _rowState->episode == PendingEpisode::None)
            {
                _rowState->episode        = PendingEpisode::Grace;
                _rowState->episodeStartMs = rows.nowMs;
            }
            else if (rows.paintedWaiting && wholePaint && rows.showBars && _rowState->episode != PendingEpisode::Shown)
            {
                // Slice 1b: the instant the bars show is the pulse's origin, so they appear at full opacity; every bar of the
                // Grid shares its phase, and a bar that shows later in the episode joins in phase.
                _rowState->episode        = PendingEpisode::Shown;
                _rowState->episodeStartMs = rows.nowMs;
                _rowState->pulseDueMs     = 0u;
            }
            else if (! rows.paintedWaiting && wholePaint)
                _rowState->episode = PendingEpisode::None;
            if (_rowState->episode == PendingEpisode::Grace)
            {
                const uint64_t graceEndMs = _rowState->episodeStartMs + kPlaceholderGraceMs;
                MotionScheduleAccess::RequestAt(host, *this, graceEndMs, false, graceEndMs);
            }
            // Slice 1b: a shown episode with pulsing bars drawn asks its next pulse step, one tick at the next 50 ms boundary from
            // the origin (never every frame); a step already asked is kept, so a paint between steps moves nothing. None under
            // reduced motion. Unseen, the request is held and wakes nothing (settle 0): the next paint asks again.
            if (_rowState->episode == PendingEpisode::Shown && ! _rowState->placeholderRowRects.empty() && policy.Allows(MotionClass::Loop))
            {
                if (_rowState->pulseDueMs == 0u)
                    _rowState->pulseDueMs =
                        _rowState->episodeStartMs + (PlaceholderPulseStep(_rowState->episodeStartMs, rows.nowMs) + 1u) * kPlaceholderPulseStepMs;
                MotionScheduleAccess::RequestAt(host, *this, _rowState->pulseDueMs, false, 0u);
            }
            // The want: the rows in view with one viewport of rows before and after, asked when a pending row painted lies
            // outside the last want (or that want's generation is gone). While the list moves fast (a fling, a thumb drag, or a
            // view outside the last want), it is held and sent once the list has rested 50 ms.
            const bool wantCurrent = _rowState->want.count != 0u && _rowState->want.generation == _modelRevision;
            const size_t wantEnd   = _rowState->want.first + _rowState->want.count;
            if (rows.paintedPending && ! (wantCurrent && rows.pendingLow >= _rowState->want.first && rows.pendingHigh < wantEnd))
            {
                const size_t overscan = visibleBodyItems.size();
                RowWant want;
                want.first      = rows.firstViewRow > overscan ? rows.firstViewRow - overscan : 0u;
                want.count      = (std::min)(paintRowCount, rows.lastViewRow + 1u + overscan) - want.first;
                want.generation = _modelRevision;
                const bool fast = (_scrollFeel && _scrollFeel->vertical.IsMoving()) || _pointerGesture.IsVerticalThumbDrag() ||
                                  (wantCurrent && (rows.lastViewRow < _rowState->want.first || rows.firstViewRow >= wantEnd));
                if (fast)
                {
                    _rowState->deferredWant          = want;
                    _rowState->deferredWantAtMs      = rows.nowMs;
                    _rowState->deferredWantOffsetDip = _verticalScrollDip;
                    MotionScheduleAccess::RequestAt(host, *this, rows.nowMs + kRowWantRestMs, false, rows.nowMs + kRowWantRestMs);
                }
                else
                {
                    _rowState->deferredWant = {};
                    SendRowWant(want);
                    if (! guard.IsCurrent())
                    {
                        return;
                    }
                }
            }
            else if (wholePaint)
                _rowState->deferredWant = {}; // the view needs nothing a held want would bring
        }

        // W10.1 review H2, re-review finding 2: a region paint that skipped a body item only adds to the flag (a drawn animated
        // cell sets it): it keeps a known answer and leaves an unknown one unknown, so the next tick asks the model
        // (HasAnimatedVisibleCells) only when no paint or tick has found the answer. A scroll of the Grid or of its viewport is a
        // whole paint, which sets the flag afresh, so a region paint can never take an animated cell out of view.
        // W10.1 slice E: a region paint visits only some cells and may skip the header: the loop the last whole paint or tick
        // found (spinners, busy header) goes on; the sort glyph moves in the motion block, which asks its own wakes (W5.4).
        // W5.4: the loop of the spinners and marquees runs in the motion block and asks its own wakes (AdvanceLoop): a loop that
        // should run and has not started asks for the Tick that starts it.
        const bool loopShown = needsAnimation || (regionPaint && loopsMove && (_animatedVisibleCells.value_or(false) || busyHeaderColumn.has_value()));
        if (wholePaint && ! loopShown && _motion && ! _motion->loop.IsAtRest())
        {
            // Nothing in view shows the loop any more (the busy header cleared, the cells changed or scrolled away): the next
            // tick stops it, whatever its next step's deadline.
            MotionScheduleAccess::RequestOnce(host, *this);
        }
        else if (loopShown && (! _motion || _motion->loop.IsAtRest()))
        {
            // Spinners and busy headers loop (W3.4): an unseen Grid asks for no frames; the frame that shows it catches up.
            MotionScheduleAccess::Request(host, *this, kMotionLoop);
        }

        // W5.13: the tracks run under the border, which is drawn over them; a thumb keeps its inset from the border's inner
        // edge rather than from the bounds, so the border is followed by track on whole pixels, never by the thumb's
        // anti-aliased edge one pixel inside it. Only the drawing moves: the thumbs' hit rectangles are unchanged.
        const HairlineBorder outline = ResolveHairlineBorder(host, bounds, 0.0f);
        const float thumbEdge        = (outline.solid ? 0.0f : outline.widthDip) + kScrollbarThumbInsetDip;
        const auto insideBorder      = [&](D2D1_RECT_F thumb) noexcept
        {
            thumb.left   = std::max(thumb.left, outline.outer.left + thumbEdge);
            thumb.top    = std::max(thumb.top, outline.outer.top + thumbEdge);
            thumb.right  = std::min(thumb.right, outline.outer.right - thumbEdge);
            thumb.bottom = std::min(thumb.bottom, outline.outer.bottom - thumbEdge);
            return thumb.right > thumb.left && thumb.bottom > thumb.top ? thumb : D2D1_RECT_F{};
        };
        const D2D1_RECT_F verticalScrollbar = GetVerticalScrollbarRect();
        if (! guard.IsCurrent())
        {
            return;
        }
        if (verticalScrollbar.right > verticalScrollbar.left && verticalScrollbar.bottom > verticalScrollbar.top)
        {
            const bool verticalTrackHovered = _verticalScrollbarHotPart == ScrollbarHotPart::Track;
            const bool verticalThumbHovered = _verticalScrollbarHotPart == ScrollbarHotPart::Thumb;
            const ScrollbarAnimationTargets verticalTargets =
                ResolveScrollbarAnimationTargets(verticalTrackHovered, verticalThumbHovered, _pointerGesture.IsVerticalThumbDrag());
            // W5.4: the hot strengths in flight in the motion block, their targets at rest.
            const ResolvedScrollbarVisuals visuals =
                ResolveScrollbarVisuals(theme,
                                        verticalTargets,
                                        ShownScrollbarHot(&host, _motion ? &_motion->verticalTrackHot : nullptr, verticalTargets.track),
                                        ShownScrollbarHot(&host, _motion ? &_motion->verticalThumbHot : nullptr, verticalTargets.thumb));
            PaintScrollbar(host,
                           verticalScrollbar,
                           insideBorder(GetVerticalThumbRect()),
                           visuals,
                           ResolveScrollbarVisuals(theme, verticalTargets, verticalTargets.track, verticalTargets.thumb));
        }
        const D2D1_RECT_F horizontalScrollbar = GetHorizontalScrollbarRect();
        if (! guard.IsCurrent())
        {
            return;
        }
        if (horizontalScrollbar.right > horizontalScrollbar.left && horizontalScrollbar.bottom > horizontalScrollbar.top)
        {
            const bool horizontalTrackHovered = _horizontalScrollbarHotPart == ScrollbarHotPart::Track;
            const bool horizontalThumbHovered = _horizontalScrollbarHotPart == ScrollbarHotPart::Thumb;
            const ScrollbarAnimationTargets horizontalTargets =
                ResolveScrollbarAnimationTargets(horizontalTrackHovered, horizontalThumbHovered, _pointerGesture.IsHorizontalThumbDrag());
            const ResolvedScrollbarVisuals visuals =
                ResolveScrollbarVisuals(theme,
                                        horizontalTargets,
                                        ShownScrollbarHot(&host, _motion ? &_motion->horizontalTrackHot : nullptr, horizontalTargets.track),
                                        ShownScrollbarHot(&host, _motion ? &_motion->horizontalThumbHot : nullptr, horizontalTargets.thumb));
            PaintScrollbar(host,
                           horizontalScrollbar,
                           insideBorder(GetHorizontalThumbRect()),
                           visuals,
                           ResolveScrollbarVisuals(theme, horizontalTargets, horizontalTargets.track, horizontalTargets.thumb));
        }
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}

#if DXUI_ENABLE_DIAGNOSTICS
uint64_t Grid::DebugGetPaintCount() const noexcept
{
    return _debugPaintCount;
}

Grid::GridDebugTextLayoutStatistics Grid::DebugGetTextLayoutStatistics() const noexcept
{
    GridDebugTextLayoutStatistics statistics{};
    statistics.lookups         = _debugTextLayoutLookups;
    statistics.hits            = _debugTextLayoutHits;
    statistics.layoutCreations = _debugTextLayoutCreations;
    statistics.shapedUnits     = _debugTextLayoutShapedUnits;
    statistics.retainedLayouts =
        static_cast<size_t>(std::ranges::count_if(_cellTextLayouts, [](const CellTextLayoutCache& entry) { return entry.layout != nullptr; }));
    statistics.capacity = _cellTextLayouts.size();
    for (const CellTextLayoutCache& entry : _cellTextLayouts)
    {
        if (entry.glyphRunsCaptured && entry.glyphRuns)
            ++statistics.glyphRunCells;
        if (entry.glyphRunsRefused && entry.layout)
            ++statistics.glyphRunRefusals;
        if (entry.glyphRuns)
            statistics.glyphRunBytes += entry.glyphRuns->ResidentBytes();
    }
    statistics.glyphRunSpares = _cellGlyphRunSpares.size();
    for (const auto& spare : _cellGlyphRunSpares)
        statistics.glyphRunBytes += spare->ResidentBytes();
    statistics.tableBytes += _cellGlyphRunSpares.capacity() * sizeof(void*);
    statistics.displayLayouts =
        static_cast<size_t>(std::ranges::count_if(_cellDisplayLayouts, [](const CellDisplayLayoutCache& entry) { return entry.layout != nullptr; }));
    statistics.displayCapacity = _cellDisplayLayouts.size();
    const auto heapUnits       = [](const std::wstring& text) noexcept { return HoldsTextStorage(text) ? text.capacity() : size_t{0u}; };
    for (const CellTextLayoutCache& entry : _cellTextLayouts)
        statistics.textUnits += heapUnits(entry.text);
    for (const CellDisplayLayoutCache& entry : _cellDisplayLayouts)
        statistics.textUnits += heapUnits(entry.text);
    statistics.textUnits += heapUnits(_cellVisibleText);
    statistics.tableBytes += (_cellTextLayouts.capacity() * sizeof(CellTextLayoutCache)) + (_cellDisplayLayouts.capacity() * sizeof(CellDisplayLayoutCache));
    statistics.ellipsis = _cellEllipsis != nullptr || _cellEllipsisFormat != nullptr;
    return statistics;
}

Grid::GridDebugPaintBookkeeping Grid::DebugGetPaintBookkeeping() const noexcept
{
    return GridDebugPaintBookkeeping{.textGeneration = _cellTextPaintGeneration, .animatedVisibleCells = _animatedVisibleCells};
}

bool Grid::DebugHoldsCellData() const noexcept
{
    const GridCellData& cell = _scratchCellData;
    return ! cell.text.empty() || ! cell.iconText.empty() || cell.iconBitmap || ! cell.badgeText.empty() || ! cell.tooltipText.empty();
}

size_t Grid::DebugCellDataCapacity() const noexcept
{
    const GridCellData& cell = _scratchCellData;
    return cell.text.capacity() + cell.iconText.capacity() + cell.badgeText.capacity() + cell.tooltipText.capacity();
}

void Grid::DebugSetTextLayoutEntryLimit(size_t maxEntries) noexcept
{
    // The tables take power-of-two sizes from kCellTextLayoutInitialEntries up, and a table at or above its ceiling stops
    // growing, so a ceiling between two sizes would let the next doubling pass it: round down to one.
    _debugTextLayoutEntryLimit = maxEntries == 0u ? 0u : std::max(kCellTextLayoutInitialEntries, std::bit_floor(maxEntries));
}

size_t Grid::DebugGetTextLayoutEntryLimit() const noexcept
{
    return ResolveCellTextLayoutEntryLimit(_debugTextLayoutEntryLimit);
}

void Grid::DebugSetDataPathVerification(DataPathVerification mode) noexcept
{
    g_dataPathVerification = mode;
}

Grid::DataPathVerification Grid::DebugGetDataPathVerification() noexcept
{
    return g_dataPathVerification;
}

uint64_t Grid::DebugGetDataPathMismatches() noexcept
{
    return g_dataPathMismatches;
}

void Grid::DebugSetScrollOffsets(float verticalScrollDip, float horizontalScrollDip) noexcept
{
    _verticalScrollDip   = verticalScrollDip;
    _horizontalScrollDip = horizontalScrollDip;
    ClampScrollOffsets();
}

double Grid::DebugGetVerticalScrollOffsetDip() const noexcept
{
    return _verticalScrollDip; // the drawn offset, past the range while the rubber band shows it
}

std::optional<size_t> Grid::DebugGetHoveredRow() const noexcept
{
    return _hoveredRow;
}

size_t Grid::DebugGetFadingHoverRowCount() const noexcept
{
    if (! _motion)
        return 0u;
    return static_cast<size_t>(std::ranges::count_if(_motion->hover, [](const Detail::AnimatedFloat& fill) noexcept { return ! fill.IsAtRest(); }));
}

std::optional<float> Grid::DebugGetHoverFillProgress(uint64_t rowId) const noexcept
{
    if (_motion)
        for (size_t slot = 0u; slot < Motion::kHoverSlots; ++slot)
            if (! _motion->hover[slot].IsAtRest() && _motion->hoverRowId[slot] == rowId)
                return Detail::ShownValue(GetHost(), _motion->hover[slot]);
    return std::nullopt;
}

size_t Grid::DebugGetFadingSelectionRowCount() const noexcept
{
    if (! _motion)
        return 0u;
    return static_cast<size_t>(std::ranges::count_if(_motion->selection, [](const Detail::AnimatedFloat& look) noexcept { return ! look.IsAtRest(); }));
}

std::optional<float> Grid::DebugGetSelectionProgress(uint64_t rowId) const noexcept
{
    if (_motion)
        for (size_t slot = 0u; slot < Motion::kSelectionSlots; ++slot)
            if (! _motion->selection[slot].IsAtRest() && _motion->selectionRowId[slot] == rowId)
                return Detail::ShownValue(GetHost(), _motion->selection[slot]);
    return std::nullopt;
}

void Grid::DebugSetVerticalScrollOffset(double verticalScrollDip) noexcept
{
    // A pixel offset, kept as given (no row normalization), so tests can place a far row exactly.
    _verticalScrollDip = verticalScrollDip;
    ClampScrollOffsets(false);
}
#endif

void Grid::AdvanceRowAvailability(ControlHost& host, uint64_t nowTickMs)
{
    // A want held while the list moved fast is sent once it has rested 50 ms at the offset it was made for; a paint at
    // another offset holds a new one. A stale generation's want is dropped: the next paint asks afresh.
    if (_rowState->deferredWant.count != 0u)
    {
        const bool moving  = (_scrollFeel && _scrollFeel->vertical.IsMoving()) || _pointerGesture.IsVerticalThumbDrag();
        const uint64_t due = _rowState->deferredWantAtMs + kRowWantRestMs;
        if (_rowState->deferredWant.generation != _modelRevision)
            _rowState->deferredWant = {};
        else if (! moving && _verticalScrollDip == _rowState->deferredWantOffsetDip && nowTickMs >= due)
        {
            const RowWant want = std::exchange(_rowState->deferredWant, RowWant{});
            SendRowWant(want);
        }
        else
        {
            const uint64_t wake = moving ? nowTickMs + kRowWantRestMs : due;
            MotionScheduleAccess::RequestAt(host, *this, wake, false, wake);
        }
    }
    // The grace ends: the next paint, a whole one, draws every pending cell's placeholder and shows the episode.
    if (_rowState->episode == PendingEpisode::Grace)
    {
        const uint64_t due = _rowState->episodeStartMs + kPlaceholderGraceMs;
        if (nowTickMs >= due)
            Invalidate(host);
        else
            MotionScheduleAccess::RequestAt(host, *this, due, false, due);
    }
    // Slice 1b: the pulse step comes due: the rows whose bars pulse are repainted alone, and their paint asks the next step. No
    // model call, no row request, the episode and the want untouched; each invalidation is a declared one (nothing changed for a
    // screen reader). An early wake asks the same step again.
    if (_rowState->pulseDueMs != 0u)
    {
        if (nowTickMs < _rowState->pulseDueMs)
            MotionScheduleAccess::RequestAt(host, *this, _rowState->pulseDueMs, false, 0u);
        else
        {
            _rowState->pulseDueMs = 0u;
            if (_rowState->episode == PendingEpisode::Shown && Detail::HostMotionPolicy(host).Allows(MotionClass::Loop))
                for (const D2D1_RECT_F& rect : _rowState->placeholderRowRects)
                {
                    const AttestedInvalidation declared(&host);
                    PaintExtentAccess::InvalidateInk(host, *this, rect);
                }
        }
    }
}

void Grid::StateMotion(const ControlHost& host, bool& loop, uint64_t& settleTickMs) const noexcept
{
    // The motion block's fields (W5.4: the sort glyph and the scrollbars' hot colour, and the loop of the spinners, busy
    // header and marquees while it runs), and the scroll motion's settle time.
    loop         = false;
    settleTickMs = 0u;
    if (_motion)
        _motion->ApplyShared([&](const auto&... fields) noexcept { Detail::StateAnimatedMotion(loop, settleTickMs, fields...); });
    // W5.4: the hover fills (spring.micro) the last paint drew moving, outside rainbow mode (where the hover lands at once).
    if (_motion && ! Detail::ColorsNeverMix(host.GetTheme()) && ! (host.GetTheme().rainbowMode && ! host.GetTheme().highContrast))
        for (size_t slot = 0u; slot < Motion::kHoverSlots; ++slot)
            if (_motion->hoverPainted[slot])
                Detail::StateAnimatedMotion(loop, settleTickMs, _motion->hover[slot]);
    // The selection looks the last paint drew moving, where they move (not in High Contrast or rainbow mode).
    if (_motion && ! SelectionLooksLand(host.GetTheme()))
        for (size_t slot = 0u; slot < Motion::kSelectionSlots; ++slot)
            if (_motion->selectionPainted[slot])
                Detail::StateAnimatedMotion(loop, settleTickMs, _motion->selection[slot]);
    // W5.5: the rows' glide (spring.spatial) while rows glide.
    if (_rowGlide && _rowGlide->IsGliding())
        Detail::StateAnimatedMotion(loop, settleTickMs, _rowGlide->progress);
    if (! Detail::HostMotionPolicy(host).Allows(MotionClass::Spatial))
        return;
    if (_scrollFeel && _scrollFeel->vertical.IsMoving())
        settleTickMs = (std::max)(settleTickMs, (_scrollFeel->vertical.SettleUs() + 999u) / 1'000u);
}

bool Grid::Tick(ControlHost& host, uint64_t nowTickMs)
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const GridModelQueryGuard guard(*this, lifetime, _model);
    bool scrollMoving = false;
    if (_scrollFeel && _scrollFeel->vertical.IsMoving())
    {
        // W5.7: the wheel spring, the fling and the bounce. An offset something else set lands the motion first.
        SyncScrollMotion();
        if (! guard.IsCurrent() || ! _scrollFeel)
            return false;
        const uint64_t nowUs = nowTickMs * 1'000u;
        _scrollFeel->vertical.Advance(nowUs, Detail::HostMotionPolicy(host));
        ApplyScrollMotion(host, nowUs);
        if (! guard.IsCurrent())
            return false;
        scrollMoving = _scrollFeel && _scrollFeel->vertical.IsMoving();
    }
    // W10.3: the end of the placeholders' grace, a want held while the list moved, and the placeholders' pulse steps (deadlines
    // 50 ms apart, never frames); none is looping motion.
    if (RowAvailability())
    {
        AdvanceRowAvailability(host, nowTickMs);
        if (! guard.IsCurrent())
            return false;
    }
    // W5.4: the motion block's transitions (the sort glyph, the scrollbars' hot colour) advance in one call, which repaints the
    // Grid on a frame where one moves and asks their next wake; under reduced motion they land.
    bool fieldsMoving = false;
    if (_motion)
    {
        // The hot colours; the sort glyph's cross-fade is a picture's.
        Detail::LandColorsThatNeverMix(
            host.GetTheme(), _motion->verticalTrackHot, _motion->verticalThumbHot, _motion->horizontalTrackHot, _motion->horizontalThumbHot);
        fieldsMoving = _motion->ApplyTransitions([&](auto&... fields) noexcept { return Detail::AdvanceAnimated(*this, host, nowTickMs, fields...); });
        if (! guard.IsCurrent())
            return false;
    }
    // W5.4: the hover fills advance (they land at once under reduced motion, in High Contrast or in rainbow mode). A fill the last paint drew
    // repaints its row alone on each frame it moves and once more at its landing, then asks nothing.
    // The selection looks advance the same way (they land at once under reduced motion, in High Contrast and in rainbow mode).
    std::array<size_t, Motion::kHoverSlots + Motion::kSelectionSlots> hoverRows{};
    size_t hoverRowCount = 0u;
    bool hoverFading     = false;
    if (_motion)
    {
        const uint64_t nowUs      = Detail::AnimationClockUs(nowTickMs);
        const MotionPolicy policy = Detail::HostMotionPolicy(host);
        const bool hoverLands     = Detail::ColorChangesLand(host.GetTheme()) || (host.GetTheme().rainbowMode && ! host.GetTheme().highContrast);
        const bool selectionLands = SelectionLooksLand(host.GetTheme());
        const auto advance        = [&](Detail::AnimatedFloat& field, bool lands, bool& painted, size_t row) noexcept
        {
            if (field.IsAtRest())
                return;
            if (lands || field.StartsAfter(nowUs))
                field.Land();
            else
                static_cast<void>(field.Advance(nowUs, policy));
            if (painted)
            {
                hoverRows[hoverRowCount++] = row;
                hoverFading                = hoverFading || ! field.IsAtRest();
            }
            if (field.IsAtRest())
                painted = false;
        };
        for (size_t slot = 0u; slot < Motion::kHoverSlots; ++slot)
            advance(_motion->hover[slot], hoverLands, _motion->hoverPainted[slot], _motion->hoverRow[slot]);
        for (size_t slot = 0u; slot < Motion::kSelectionSlots; ++slot)
            advance(_motion->selection[slot], selectionLands, _motion->selectionPainted[slot], _motion->selectionRow[slot]);
    }
    // A fill or a look the last paint did not draw (its row out of view, selected or moved away) asks one tick at its settle,
    // which lands it unseen and lets the block go; a frame asked for a drawn one ticks it before that.
    const uint64_t unseenSettleMs = hoverFading ? 0u : UnseenMotionSettleMs();
    if (unseenSettleMs != 0u)
        MotionScheduleAccess::RequestAt(host, *this, unseenSettleMs, false, unseenSettleMs);
    for (size_t at = 0u; at < hoverRowCount; ++at)
    {
        InvalidateHoverRows(host, hoverRows[at], std::nullopt);
        if (! guard.IsCurrent())
            return false;
    }
    // W5.4: the loop runs while a spinner, the busy header or an indeterminate marquee shows and motion is allowed (not reduced,
    // the Grid enabled, on its host); the cells in view come from the last whole paint, or from the model when unknown.
    bool loopShown    = false;
    bool marqueeShown = false;
    if (! Detail::MotionLandsAtOnce(GetHost(), *this, MotionClass::Loop))
    {
        const bool known                = _animatedVisibleCells.has_value();
        const bool animatedVisibleCells = known ? *_animatedVisibleCells : HasAnimatedVisibleCells();
        if (! guard.IsCurrent())
        {
            return false;
        }
        _animatedVisibleCells = animatedVisibleCells;
        if (! known)
            _marqueeShown = animatedVisibleCells; // which kind is not known: frames, until a whole paint tells
        const bool headerBusy = ResolveHeaderBusyColumn().has_value();
        if (! guard.IsCurrent())
        {
            return false;
        }
        loopShown    = headerBusy || animatedVisibleCells;
        marqueeShown = animatedVisibleCells && _marqueeShown;
    }
    const bool loopFrames = AdvanceLoop(host, nowTickMs, loopShown, marqueeShown);
    if (! guard.IsCurrent())
        return false;
    // W5.5: the rows' glide repaints the body on each frame it moves and once more at its landing.
    const bool rowsGliding = AdvanceRowGlide(host, nowTickMs);
    if (! guard.IsCurrent()) // its repaint can run the application's code on an embedded host
        return false;
    // Once every field rests the block goes.
    static_cast<void>(Detail::ReleaseMotionAtRest(*this, _motion));
    return scrollMoving || fieldsMoving || loopFrames || hoverFading || rowsGliding;
}

bool Grid::AdvanceLoop(ControlHost& host, uint64_t nowTickMs, bool shown, bool frames) noexcept
{
    // W5.4: the loop of the spinners, the busy header and the indeterminate marquees is one animated scalar under curve.loop, 0
    // to 1 repeated on the host's clock from the instant it starts. Nothing shows it: it stops, at rest (the next start begins
    // at phase 0). A marquee in view moves every frame: the Grid repaints and asks the next frame. Spinners alone change only
    // at their steps: the Grid repaints when the step changes and asks one tick at the next step, never a frame between.
    const bool running = _motion && ! _motion->loop.IsAtRest();
    if (! shown)
    {
        if (running)
            static_cast<void>(Detail::MoveAnimated(*this, _motion->loop, 0.0f, Detail::MotionToken::CurveLoop, true, Affects::None));
        return false;
    }
    const uint64_t nowUs = Detail::AnimationClockUs(nowTickMs);
    Motion& motion       = EnsureMotion();
    if (! running || motion.loop.StartsAfter(nowUs))
    {
        // Started here, in a Tick, with no wake of its own (this Tick asks it below) and no repaint (phase 0 is the picture of a
        // loop at rest). A clock that went back behind its start starts it again.
        motion.loop.Snap(0.0f);
        motion.loop.Retarget(1.0f, Detail::MotionToken::CurveLoop, nowUs, Detail::HostMotionPolicy(host));
        Detail::NoteMotion(*this, &motion.loop, &motion.loop, Detail::MotionToken::CurveLoop, nowUs, motion.loop.IsAtRest(), Detail::MotionFieldKind::Scalar);
        motion.loopStep = 0u;
        if (motion.loop.IsAtRest())
            return false;
    }
    static_cast<void>(motion.loop.Advance(nowUs, Detail::HostMotionPolicy(host)));
    if (frames)
    {
        Invalidate(host);
        return true;
    }
    const uint64_t stepUs    = (std::max)(uint64_t{1u}, uint64_t{Detail::GetMotionSpec(Detail::MotionToken::CurveLoop).durationUs} / kSpinnerStepsPerLoop);
    const uint64_t startUs   = motion.loop.Motion().StartUs();
    const uint64_t elapsedUs = nowUs > startUs ? nowUs - startUs : 0u;
    const uint64_t step      = elapsedUs / stepUs;
    const uint64_t dueUs     = startUs + (step + 1u) * stepUs;
    MotionScheduleAccess::RequestAt(host, *this, (dueUs + 999u) / 1'000u, true, 0u);
    // The repaint last: an embedded host's invalidation can run the application's code.
    if (step % kSpinnerStepsPerLoop != motion.loopStep)
    {
        motion.loopStep = step % kSpinnerStepsPerLoop;
        Invalidate(host);
    }
    return false;
}

float Grid::GetShownLoopPhase(const ControlHost& host) const noexcept
{
    // The loop's phase on the host's clock (W5.4), whole loops dropped; 0 at rest.
    if (! _motion || _motion->loop.IsAtRest())
        return 0.0f;
    const float value = Detail::ShownValue(&host, _motion->loop);
    return value - std::floor(value);
}

bool Grid::HasAnimatedVisibleCells() const
{
    const Failure::Scope outerFailureScope;
    try
    {
        Failure::Scope failureScope;
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        const IGridModel* const model     = _model;
        const GridModelQueryGuard guard(*this, lifetime, model);
        if (! model)
        {
            return false;
        }

        size_t rowCount    = 0u;
        size_t columnCount = 0u;
        if (! TryControlCallback([&] { rowCount = model->GetRowCount(); }) || ! guard.IsCurrent() || rowCount == 0u ||
            ! TryControlCallback([&] { columnCount = model->GetColumnCount(); }) || ! guard.IsCurrent() || columnCount == 0u)
        {
            return false;
        }

        EnsureColumnWidths();
        if (! guard.IsCurrent())
        {
            return false;
        }
        const D2D1_RECT_F bodyRect = GetContentRect();
        if (bodyRect.right <= bodyRect.left || bodyRect.bottom <= bodyRect.top)
        {
            return false;
        }

        const std::span<const GridGroupDesc> groups = ResolveOrderedGroups();
        if (! guard.IsCurrent())
        {
            return false;
        }
        const std::vector<VisibleBodyItem> visibleBodyItems = BuildVisibleBodyItems(groups);
        if (! guard.IsCurrent())
        {
            return false;
        }
        const VisibleColumnSpan visibleColumns = ComputeVisibleColumnSpan(bodyRect.right);
        // W10.3: a pending row is no spinner and its content is not read. Without an availability this is the one test.
        std::vector<bool> pendingItems;
        if (IGridRowAvailability* const availability = RowAvailability())
        {
            RowRunCursor cursor{.availability = availability};
            for (const VisibleBodyItem& item : visibleBodyItems)
            {
                if (item.kind == VisibleBodyItem::Kind::Row)
                    cursor.lastRow = (std::max)(cursor.lastRow, item.rowIndex);
            }
            pendingItems.assign(visibleBodyItems.size(), false);
            for (size_t itemIndex = 0u; itemIndex < visibleBodyItems.size(); ++itemIndex)
            {
                if (visibleBodyItems[itemIndex].kind == VisibleBodyItem::Kind::Row)
                    pendingItems[itemIndex] = cursor.IsPending(visibleBodyItems[itemIndex].rowIndex);
            }
            if (! guard.IsCurrent())
            {
                return false;
            }
        }
        GridCellData cellData;
        for (size_t displayIndex = visibleColumns.beginIndex; displayIndex < visibleColumns.endIndex; ++displayIndex)
        {
            const size_t columnIndex = GetModelColumnIndexForDisplayIndex(displayIndex);
            if (! guard.IsCurrent())
            {
                return false;
            }
            for (size_t itemIndex = 0u; itemIndex < visibleBodyItems.size(); ++itemIndex)
            {
                const VisibleBodyItem& item = visibleBodyItems[itemIndex];
                if (item.kind != VisibleBodyItem::Kind::Row || (! pendingItems.empty() && pendingItems[itemIndex]))
                {
                    continue;
                }

                ResetGridCellData(cellData);
                if (! TryControlCallback([&] { model->GetCellData(item.rowIndex, columnIndex, cellData); }) || ! guard.IsCurrent())
                {
                    return false;
                }
                if (IsAnimatedCell(cellData))
                {
                    return true;
                }
            }
        }

        return false;
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}

float Grid::GetShownSortGlyphProgress(const ControlHost& host) const noexcept
{
    if (! _motion || _motion->sortGlyph.IsAtRest())
        return 1.0f;
    return Detail::ClampProgress(Detail::ShownValue(&host, _motion->sortGlyph));
}

GridSortGlyphVisualState Grid::ResolveSortGlyphVisualState(const ThemePalette& theme, size_t columnIndex, float progress) const noexcept
{
    GridSortGlyphVisualState state{};
    const bool currentColumnMatches = _sortSpec.direction != SortDirection::None && _sortSpec.columnIndex == columnIndex;
    if (! _motion || ! Detail::ThemeMotionPolicy(theme).Allows(MotionClass::Fade))
        progress = 1.0f;
    if (progress >= 1.0f)
    {
        // A settled or suppressed transition paints, and reserves title space, exactly like the resting sort column.
        if (currentColumnMatches)
        {
            state.currentDirection = _sortSpec.direction;
            state.currentAlpha     = 1.0f;
            state.reservesSpace    = true;
        }
        return state;
    }

    progress                         = Detail::ClampProgress(progress);
    const GridSortSpec& from         = _motion->sortFrom;
    const GridSortSpec& to           = _motion->sortTo;
    const bool previousColumnMatches = from.direction != SortDirection::None && from.columnIndex == columnIndex;
    const bool targetColumnMatches   = to.direction != SortDirection::None && to.columnIndex == columnIndex;
    state.reservesSpace              = previousColumnMatches || targetColumnMatches;
    state.animating                  = true;
    if (previousColumnMatches)
    {
        state.previousDirection = from.direction;
        state.previousAlpha     = 1.0f - progress;
    }
    if (targetColumnMatches)
    {
        state.currentDirection = to.direction;
        state.currentAlpha     = progress;
    }
    return state;
}

std::optional<size_t> Grid::ResolveHeaderBusyColumn() const noexcept
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const IGridModel* const model     = _model;
    const GridModelQueryGuard guard(*this, lifetime, model);
    if (! _headerBusy || ! model)
    {
        return std::nullopt;
    }

    size_t columnCount = 0u;
    if (! TryControlCallback([&] { columnCount = model->GetColumnCount(); }) || ! guard.IsCurrent() || columnCount == 0u)
    {
        return std::nullopt;
    }

    if (_headerBusyColumn && _headerBusyColumn.value() < columnCount)
    {
        return _headerBusyColumn;
    }

    if (_sortSpec.direction != SortDirection::None && _sortSpec.columnIndex < columnCount)
    {
        return _sortSpec.columnIndex;
    }

    return 0u;
}

bool Grid::UpdateScrollbarHotState(const HitInfo& hit) noexcept
{
    const ScrollbarHotPart previousVerticalHotPart   = _verticalScrollbarHotPart;
    const ScrollbarHotPart previousHorizontalHotPart = _horizontalScrollbarHotPart;
    _verticalScrollbarHotPart                        = ScrollbarHotPart::None;
    _horizontalScrollbarHotPart                      = ScrollbarHotPart::None;

    if (hit.zone == HitZone::VerticalScrollbar)
    {
        _verticalScrollbarHotPart = hit.onScrollbarThumb ? ScrollbarHotPart::Thumb : ScrollbarHotPart::Track;
    }
    else if (hit.zone == HitZone::HorizontalScrollbar)
    {
        _horizontalScrollbarHotPart = hit.onScrollbarThumb ? ScrollbarHotPart::Thumb : ScrollbarHotPart::Track;
    }

    return _verticalScrollbarHotPart != previousVerticalHotPart || _horizontalScrollbarHotPart != previousHorizontalHotPart;
}

void Grid::SyncScrollbarAnimation(ControlHost& /*host*/) noexcept
{
    // W5.4: each scrollbar's hot strengths move from the targets the last change left to the new ones under spring.micro, in
    // the motion block (one start per field whose target changed). With no host, before the first paint, disabled, hidden or
    // under reduced motion they land at once (one landing per such field, no tick). The caller repaints the scrollbar.
    const ScrollbarAnimationTargets vertical = ResolveScrollbarAnimationTargets(
        _verticalScrollbarHotPart == ScrollbarHotPart::Track, _verticalScrollbarHotPart == ScrollbarHotPart::Thumb, _pointerGesture.IsVerticalThumbDrag());
    const ScrollbarAnimationTargets horizontal = ResolveScrollbarAnimationTargets(_horizontalScrollbarHotPart == ScrollbarHotPart::Track,
                                                                                  _horizontalScrollbarHotPart == ScrollbarHotPart::Thumb,
                                                                                  _pointerGesture.IsHorizontalThumbDrag());
    const ScrollbarAnimationTargets verticalFrom{_verticalScrollbarHotRest.track, _verticalScrollbarHotRest.thumb};
    const ScrollbarAnimationTargets horizontalFrom{_horizontalScrollbarHotRest.track, _horizontalScrollbarHotRest.thumb};
    const bool verticalChanged   = ! SameScrollbarTargets(verticalFrom, vertical);
    const bool horizontalChanged = ! SameScrollbarTargets(horizontalFrom, horizontal);
    if (! verticalChanged && ! horizontalChanged)
        return;
    _verticalScrollbarHotRest   = {vertical.track, vertical.thumb};
    _horizontalScrollbarHotRest = {horizontal.track, horizontal.thumb};
    const bool land             = Detail::ColorChangeLandsAtOnce(GetHost(), *this);
    if (land && ! _motion)
    {
        NoteScrollbarHotLandings(*this, verticalFrom, vertical);
        NoteScrollbarHotLandings(*this, horizontalFrom, horizontal);
        return;
    }
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    Motion& motion                    = EnsureMotion();
    if (verticalChanged && ! MoveScrollbarHot(*this, motion.verticalTrackHot, motion.verticalThumbHot, verticalFrom, vertical, land))
        return;
    if (horizontalChanged && ! MoveScrollbarHot(*this, motion.horizontalTrackHot, motion.horizontalThumbHot, horizontalFrom, horizontal, land))
        return;
    Detail::ReleaseMotionAtNextTick(*this, lifetime, _motion);
}

GridCellLayoutMetrics Grid::ComputeCellLayoutMetrics(const ControlHost& host,
                                                     const D2D1_RECT_F& cellRect,
                                                     const GridColumnDesc& columnDesc,
                                                     const GridCellData& cellData) const noexcept
{
    GridCellLayoutMetrics metrics{};
    metrics.cellRect = cellRect;
    if (cellRect.right <= cellRect.left || cellRect.bottom <= cellRect.top)
    {
        return metrics;
    }

    float contentLeft                    = cellRect.left + 8.0f;
    float contentRight                   = cellRect.right - 8.0f;
    const float contentTop               = cellRect.top + 3.0f;
    const float contentBottom            = cellRect.bottom - 3.0f;
    const float contentHeight            = std::max(0.0f, contentBottom - contentTop);
    const bool dedicatedCheckboxColumn   = columnDesc.kind == GridColumnKind::Checkbox;
    const bool dedicatedStateImageColumn = columnDesc.kind == GridColumnKind::StateImage;

    metrics.hasCheckbox = cellData.kind == GridCellKind::Checkbox;
    metrics.hasIcon     = cellData.kind == GridCellKind::IconText && (! cellData.iconText.empty() || cellData.iconIndex >= 0);
    metrics.hasSwatch   = cellData.kind == GridCellKind::ColorSwatch && cellData.hasSwatchValue;
    metrics.hasBadge    = ! cellData.badgeText.empty();

    if (metrics.hasCheckbox)
    {
        const float indicatorSize = std::min(16.0f, std::max(12.0f, contentHeight));
        const float indicatorTop  = contentTop + std::max(0.0f, (contentHeight - indicatorSize) * 0.5f);
        if (dedicatedCheckboxColumn && ! metrics.hasBadge)
        {
            const float indicatorLeft = cellRect.left + std::max(0.0f, ((cellRect.right - cellRect.left) - indicatorSize) * 0.5f);
            metrics.checkboxRect      = D2D1::RectF(indicatorLeft, indicatorTop, indicatorLeft + indicatorSize, indicatorTop + indicatorSize);
            contentLeft               = metrics.checkboxRect.right;
            contentRight              = metrics.checkboxRect.left;
        }
        else
        {
            metrics.checkboxRect = D2D1::RectF(contentLeft, indicatorTop, contentLeft + indicatorSize, indicatorTop + indicatorSize);
            contentLeft          = metrics.checkboxRect.right + 6.0f;
        }
    }

    if (metrics.hasIcon)
    {
        const float iconSize = std::min(_iconSizeDip, std::max(14.0f, contentHeight));
        const float iconTop  = contentTop + std::max(0.0f, (contentHeight - iconSize) * 0.5f);
        if (dedicatedStateImageColumn && ! metrics.hasCheckbox && ! metrics.hasBadge)
        {
            const float iconLeft = cellRect.left + std::max(0.0f, ((cellRect.right - cellRect.left) - iconSize) * 0.5f);
            metrics.iconRect     = D2D1::RectF(iconLeft, iconTop, iconLeft + iconSize, iconTop + iconSize);
            contentLeft          = metrics.iconRect.right;
            contentRight         = metrics.iconRect.left;
        }
        else
        {
            metrics.iconRect = D2D1::RectF(contentLeft, iconTop, contentLeft + iconSize, iconTop + iconSize);
            contentLeft      = metrics.iconRect.right + 4.0f;
        }
    }

    if (metrics.hasSwatch)
    {
        const float swatchSize         = std::min(18.0f, std::max(12.0f, contentHeight));
        const float swatchTop          = contentTop + std::max(0.0f, (contentHeight - swatchSize) * 0.5f);
        const bool dedicatedSwatchCell = cellData.text.empty() && ! metrics.hasCheckbox && ! metrics.hasIcon && ! metrics.hasBadge;
        if (dedicatedSwatchCell)
        {
            const float swatchLeft = cellRect.left + std::max(0.0f, ((cellRect.right - cellRect.left) - swatchSize) * 0.5f);
            metrics.swatchRect     = D2D1::RectF(swatchLeft, swatchTop, swatchLeft + swatchSize, swatchTop + swatchSize);
            contentLeft            = metrics.swatchRect.right;
            contentRight           = metrics.swatchRect.left;
        }
        else
        {
            metrics.swatchRect = D2D1::RectF(contentLeft, swatchTop, contentLeft + swatchSize, swatchTop + swatchSize);
            contentLeft        = metrics.swatchRect.right + 6.0f;
        }
    }

    if (metrics.hasBadge)
    {
        const float badgeTextWidth = MeasureSingleLineTextWidthDip(&host, cellData.badgeText, FontRole::Small);
        const float badgeWidth     = std::clamp(badgeTextWidth + 16.0f, 28.0f, std::max(28.0f, contentRight - contentLeft));
        const float badgeHeight    = std::min(18.0f, std::max(16.0f, contentHeight));
        const float badgeTop       = contentTop + std::max(0.0f, (contentHeight - badgeHeight) * 0.5f);
        const float badgeLeft      = std::max(contentLeft + 12.0f, contentRight - badgeWidth);
        metrics.badgeRect          = D2D1::RectF(badgeLeft, badgeTop, contentRight, badgeTop + badgeHeight);
        contentRight               = metrics.badgeRect.left - 8.0f;
    }

    metrics.textRect = D2D1::RectF(contentLeft, contentTop, std::max(contentLeft, contentRight), contentBottom);
    if (IsRightToLeft())
    {
        const auto mirrorRect = [cellRect](D2D1_RECT_F& rect) noexcept
        {
            if (rect.right > rect.left)
            {
                const float left = cellRect.left + cellRect.right - rect.right;
                rect.right       = cellRect.left + cellRect.right - rect.left;
                rect.left        = left;
            }
        };
        mirrorRect(metrics.checkboxRect);
        mirrorRect(metrics.iconRect);
        mirrorRect(metrics.swatchRect);
        mirrorRect(metrics.badgeRect);
        mirrorRect(metrics.textRect);
    }
    return metrics;
}

bool Grid::OnMouseMove(ControlHost& host, D2D1_POINT_2F point, UINT modifiers)
{
    const Failure::Scope outerFailureScope;
    if (ContinueScrollPan(host, point))
    {
        return true;
    }
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    // The application released the host's capture, which tells the Grid nothing, and the left release went elsewhere: the gesture
    // ends as a lost capture ends it, and this move is an ordinary one.
    if (_pointerGesture.IsActive() && (modifiers & MK_LBUTTON) == 0u && ! ControlCaptureAccess::CaptureCarriesGestureOf(host, *this))
    {
        OnCaptureLost(host);
        if (lifetime.expired() || GetHost() != &host)
            return true;
    }
    const IGridModel* const model = _model;
    const GridModelQueryGuard guard(*this, lifetime, model);
    if (_pointerGesture.IsColumnResize())
    {
        size_t columnCount = 0u;
        if (! model || ! TryControlCallback([&] { columnCount = model->GetColumnCount(); }))
        {
            CancelPointerGesture();
            return false;
        }
        if (! guard.IsCurrent())
        {
            return false;
        }
        if (_pointerGesture.column >= columnCount || _pointerGesture.column >= _columnWidths.size())
        {
            CancelPointerGesture();
            return false;
        }

        EnsureColumnWidths();
        if (! guard.IsCurrent())
        {
            return true;
        }
        const float delta            = (IsRightToLeft() ? -1.0f : 1.0f) * (point.x - _pointerGesture.originXDip);
        const GridColumnDesc* column = nullptr;
        if (! TryControlCallback([&] { column = ResolveColumnDesc(_pointerGesture.column); }) || ! guard.IsCurrent() || ! column)
        {
            return true;
        }
        _columnWidths[_pointerGesture.column] = std::max(_pointerGesture.initialWidthDip + delta, column->minWidthDip);
        ++_debugResizeMoveCount;
        _debugLastResizeDeltaDip = delta;
        _debugLastResizeWidthDip = _columnWidths[_pointerGesture.column];
        ClampScrollOffsets();
        Invalidate(host);
        return true;
    }

    if (_pointerGesture.IsVerticalThumbDrag())
    {
        const D2D1_RECT_F track = GetVerticalScrollbarRect();
        if (! guard.IsCurrent())
        {
            return true;
        }
        const D2D1_RECT_F thumb = GetVerticalThumbHitRect();
        if (! guard.IsCurrent())
        {
            return true;
        }
        const float available    = std::max(0.0f, (track.bottom - track.top) - (thumb.bottom - thumb.top));
        const double scrollStart = _verticalScrollDip;
        if (available > 0.0f)
        {
            const float thumbTop = std::clamp(point.y - _dragThumbOffsetDip, track.top, track.bottom - (thumb.bottom - thumb.top));
            const double extent  = GetVerticalScrollableExtent();
            if (! guard.IsCurrent())
            {
                return true;
            }
            _verticalScrollDip = (static_cast<double>(thumbTop - track.top) / static_cast<double>(available)) * extent;
            ClampScrollOffsets(false);
        }
        UpdateScrollbarHotState(HitInfo{.zone = HitZone::VerticalScrollbar, .onScrollbarThumb = true});
        SyncScrollbarAnimation(host);
        InvalidateScrollbar(host, _verticalScrollDip != scrollStart);
        return true;
    }

    if (_pointerGesture.IsHorizontalThumbDrag())
    {
        const D2D1_RECT_F track = GetHorizontalScrollbarRect();
        if (! guard.IsCurrent())
        {
            return true;
        }
        const D2D1_RECT_F thumb = GetHorizontalThumbHitRect();
        if (! guard.IsCurrent())
        {
            return true;
        }
        const float available   = std::max(0.0f, (track.right - track.left) - (thumb.right - thumb.left));
        const float scrollStart = _horizontalScrollDip;
        if (available > 0.0f)
        {
            const float thumbLeft     = std::clamp(point.x - _dragThumbOffsetDip, track.left, track.right - (thumb.right - thumb.left));
            const float thumbPosition = IsRightToLeft() ? (track.right - (thumbLeft + (thumb.right - thumb.left))) : (thumbLeft - track.left);
            const float extent        = GetHorizontalScrollableExtent();
            if (! guard.IsCurrent())
            {
                return true;
            }
            _horizontalScrollDip = (thumbPosition / available) * extent;
            ClampScrollOffsets(false);
        }
        UpdateScrollbarHotState(HitInfo{.zone = HitZone::HorizontalScrollbar, .onScrollbarThumb = true});
        SyncScrollbarAnimation(host);
        InvalidateScrollbar(host, _horizontalScrollDip != scrollStart);
        return true;
    }

    if (_pointerGesture.IsHeaderReorder())
    {
        const size_t nextTargetDisplayIndex = ResolveHeaderReorderTargetDisplayIndex(point.x);
        if (! guard.IsCurrent())
        {
            return true;
        }
        if (nextTargetDisplayIndex != _pointerGesture.targetDisplayIndex)
        {
            _pointerGesture.targetDisplayIndex = nextTargetDisplayIndex;
            Invalidate(host);
        }
        return true;
    }

    if (_pointerGesture.IsHeaderPress() && std::fabs(point.x - _pointerGesture.originXDip) >= kHeaderReorderStartDip)
    {
        const size_t nextTargetDisplayIndex = ResolveHeaderReorderTargetDisplayIndex(point.x);
        if (! guard.IsCurrent())
        {
            return true;
        }
        _pointerGesture.kind               = GridPointerGesture::Kind::HeaderReorderDrag;
        _pointerGesture.targetDisplayIndex = nextTargetDisplayIndex;
        ++_debugHeaderReorderStartCount;
        _debugLastHeaderReorderColumn                       = _pointerGesture.column;
        _debugLastHeaderReorderRawTargetDisplayIndex        = nextTargetDisplayIndex;
        _debugLastHeaderReorderNormalizedTargetDisplayIndex = nextTargetDisplayIndex;
        Invalidate(host);
        return true;
    }

    const HitInfo hit = HitTestPoint(MakePointDip(point));
    if (! guard.IsCurrent())
    {
        return false;
    }
    const bool scrollbarHotChanged = UpdateScrollbarHotState(hit);
    SyncScrollbarAnimation(host);
    const std::optional<uint64_t> previousHoveredRow  = _hoveredRow;
    const std::optional<size_t> previousHoveredColumn = _hoveredColumn;
    _hoveredRow.reset();
    _hoveredColumn.reset();
    std::wstring tooltipText;
    bool columnUnresolved = false; // W10.1 review L8
    // W10.3: a pending row is hovered like any row, but no cell of it is read and no tooltip is scheduled.
    bool pendingHit = false;
    if (hit.zone == HitZone::Cell)
    {
        _hoveredRow    = hit.rowIndex;
        _hoveredColumn = hit.columnIndex;
        pendingHit     = IsRowContentPending(hit.rowIndex);
        if (! guard.IsCurrent())
        {
            return false;
        }
    }
    if (hit.zone == HitZone::Cell && ! pendingHit)
    {
        GridCellDataLoan cellDataLoan(_scratchCellData, _cellDataReleases, lifetime); // W10.1
        GridCellData& cellData             = *cellDataLoan;
        const GridColumnDesc* cachedColumn = nullptr;
        if (! model || ! TryControlCallback([&] { model->GetCellData(hit.rowIndex, hit.columnIndex, cellData); }) || ! guard.IsCurrent() ||
            ! TryControlCallback([&] { cachedColumn = ResolveColumnDesc(hit.columnIndex); }) || ! guard.IsCurrent())
        {
            return false;
        }
        // W10.1 review L8: a cell whose column no longer resolves (the model dropped it without NotifyDataChanged) shows no
        // tooltip, but the row stays hovered: the pointer is over it, and Paint draws a row's hover without that cell. The
        // move goes on to repaint the whole Grid below (its columns changed under it), so the picture follows the hover state.
        columnUnresolved = cachedColumn == nullptr;
        if (cachedColumn)
        {
            const GridColumnDesc& columnDesc = *cachedColumn;
            const D2D1_RECT_F contentRect    = GetContentRect();
            if (! guard.IsCurrent())
            {
                return false;
            }
            bool visibleTextClipped = false;
            if (UsesMultilineCellText(cellData))
            {
                // Paint lays multiline text out against the full cell rectangle, so
                // the tooltip consults that same prepared layout and its omissions.
                const GridCellLayoutMetrics cellMetrics = ComputeCellLayoutMetrics(host, hit.rectDip, columnDesc, cellData);
                visibleTextClipped                      = IsMultilineCellTextClipped(host, cellData, cellMetrics.textRect, contentRect);
            }
            else
            {
                // Paint lays single-line captions out against the full cell too (since the multiline clamp), so the
                // tooltip reads that same layout and treats a caption the viewport cuts as clipped.
                const GridCellLayoutMetrics cellMetrics = ComputeCellLayoutMetrics(host, hit.rectDip, columnDesc, cellData);
                visibleTextClipped                      = IsSingleLineCellTextClipped(host, cellData, cellMetrics.textRect, contentRect);
            }
            const bool repeatedExplicitTooltip =
                ! cellData.tooltipText.empty() && (cellData.tooltipText == cellData.text || cellData.tooltipText == BuildGridCellCopyText(cellData));
            if (! cellData.tooltipText.empty())
            {
                if (! repeatedExplicitTooltip || visibleTextClipped)
                {
                    tooltipText = std::move(cellData.tooltipText);
                }
            }
            else if (visibleTextClipped)
            {
                tooltipText = std::move(cellData.text);
            }
        }
    }
    else if (hit.zone == HitZone::Header)
    {
        _hoveredColumn                     = hit.columnIndex;
        const GridColumnDesc* cachedColumn = nullptr;
        if (! model || ! TryControlCallback([&] { cachedColumn = ResolveColumnDesc(hit.columnIndex); }) || ! guard.IsCurrent())
        {
            return false;
        }
        const D2D1_RECT_F contentRect = GetContentRect();
        if (! guard.IsCurrent())
        {
            return false;
        }
        // W10.1 review L8: a column that no longer resolves shows no tooltip; its hover still repaints below.
        columnUnresolved = cachedColumn == nullptr;
        if (cachedColumn)
        {
            const GridColumnDesc& column     = *cachedColumn;
            const D2D1_RECT_F headerBounds   = D2D1::RectF(GetBounds().left, GetBounds().top, contentRect.right, GetBounds().top + _headerHeightDip);
            const D2D1_RECT_F headerClipRect = ClipRectToRect(hit.rectDip, headerBounds);
            const GridSortGlyphVisualState sortGlyphState = ResolveSortGlyphVisualState(host.GetTheme(), hit.columnIndex, GetShownSortGlyphProgress(host));
            float titleRight                              = headerClipRect.right - 8.0f;
            if (sortGlyphState.reservesSpace)
            {
                titleRight -= 18.0f;
            }
            const D2D1_RECT_F titleRect = D2D1::RectF(
                headerClipRect.left + 8.0f, headerClipRect.top + 2.0f, std::max(headerClipRect.left + 24.0f, titleRight), headerClipRect.bottom - 2.0f);
            const float titleWidthDip  = std::max(0.0f, titleRect.right - titleRect.left);
            const float titleHeightDip = std::max(1.0f, titleRect.bottom - titleRect.top);
            if (titleWidthDip <= 0.5f || MeasureSingleLineTextWidthDip(&host, column.title, FontRole::Header, titleHeightDip) > (titleWidthDip + 0.5f))
            {
                tooltipText = column.title;
            }
        }
    }

    const bool hoverChanged = _hoveredRow != previousHoveredRow || _hoveredColumn != previousHoveredColumn;
    const bool tooltipChanged =
        tooltipText.empty() ? host.BeginTooltipHideDelay() : host.SetTooltip(std::move(tooltipText), RenderEffectsAccess::MapPointOut(*this, point));
    if (! guard.IsCurrent())
    {
        return hit.zone != HitZone::None;
    }
    if (_hoveredRow != previousHoveredRow)
    {
        // W5.4: the row that lost the hover fades its fill out, the row that gained it fades it in, each known by its stable id
        // (GetStableRowId, which reads no cell). The row entered fades only when it is Ready and its hovered cell resolved; the
        // row left is the one whose fill fades in, else one read of its id when it is not pending. A row otherwise shows its new
        // state at once, and the move asks the model for no cell more than before.
        const bool land = HoverFillLandsAtOnce(host);
        std::optional<uint64_t> enteredId;
        if (! land && _hoveredRow && ! pendingHit && ! columnUnresolved && model)
        {
            enteredId = model->GetStableRowId(static_cast<size_t>(*_hoveredRow));
            if (! guard.IsCurrent())
                return hit.zone != HitZone::None;
        }
        std::optional<uint64_t> leftId = land || ! previousHoveredRow ? std::nullopt : FadingInHoverRowId();
        if (! land && previousHoveredRow && ! leftId && model)
        {
            const bool leftPending = IsRowContentPending(static_cast<size_t>(*previousHoveredRow));
            if (! guard.IsCurrent())
                return hit.zone != HitZone::None;
            if (! leftPending && *previousHoveredRow < model->GetRowCount())
                leftId = model->GetStableRowId(static_cast<size_t>(*previousHoveredRow));
            if (! guard.IsCurrent())
                return hit.zone != HitZone::None;
        }
        MoveHoverFill(host, previousHoveredRow, leftId, _hoveredRow, enteredId, land);
        if (! guard.IsCurrent())
            return hit.zone != HitZone::None;
    }
    // W10.1 slice E: the body draws the hovered row (its fill, its checkbox cells) and nothing of the hovered column; the header
    // draws a hovered column only while no row is hovered. A change of the hovered row or cell alone repaints the row left and
    // the row entered; the header's hover, a scrollbar's hot state and a tooltip repaint the whole Grid.
    const bool headerHoverInvolved = (previousHoveredColumn && ! previousHoveredRow) || (_hoveredColumn && ! _hoveredRow);
    if (scrollbarHotChanged || tooltipChanged || (hoverChanged && (headerHoverInvolved || columnUnresolved)))
    {
        Invalidate(host);
    }
    else if (hoverChanged)
    {
        InvalidateHoverRows(host, previousHoveredRow, _hoveredRow);
    }
    return hit.zone != HitZone::None;
}

void Grid::InvalidateHoverRows(ControlHost& host, std::optional<uint64_t> previousRow, std::optional<uint64_t> row) const
{
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const IGridModel* const model = _model;
    const size_t rowCount         = model ? model->GetRowCount() : 0u;
    if (! guard.IsCurrent())
        return;
    // W10.1 review L6: resolving the groups may ask the model (a cache miss): a model call of a pointer event, made as the others
    // are (TryControlCallback). A getter that throws is fatal at the getter (the failure policy ends the process there), and
    // TryControlCallback reports completion only, so nothing follows a call that did not complete.
    std::span<const GridGroupDesc> groups;
    static_cast<void>(TryControlCallback([&] { groups = ResolveOrderedGroups(); }));
    if (! guard.IsCurrent())
        return;
    const D2D1_RECT_F bodyRect = GetContentRect(groups);
    if (! guard.IsCurrent())
        return;
    // Each row as Paint clips it to the body: its fill, separator, checkbox cells and focus ring all lie inside that rectangle
    // (the fill snapped to device pixels, which the region snaps outward to). A row out of view repaints nothing.
    // W5.4: every repaint here is drawn only (a hover fill, a fade frame, a landing; a selection change was published when it
    // happened), so it is declared for an exact Grid, one attestation to each invalidation; a derived class may draw what UI
    // Automation reads in its own paint (ReportsOwnAccessibilityChanges does not list the Grid).
    const bool declaresRepaint = typeid(*this) == typeid(Grid) || ReportsOwnAccessibilityChanges(*this);
    // W5.5: while rows glide a row is drawn away from its place: the body repaints (each glide frame repaints it anyway).
    if (_rowGlide && _rowGlide->IsGliding())
    {
        const AttestedInvalidation reported(&host, declaresRepaint);
        PaintExtentAccess::InvalidateInk(host, *this, bodyRect);
        return;
    }
    VisitVisibleBodyItems(groups,
                          bodyRect,
                          rowCount,
                          [&](const VisibleBodyItem& item) noexcept
    {
        if (item.kind != VisibleBodyItem::Kind::Row || (previousRow != item.rowIndex && row != item.rowIndex))
            return true;
        const D2D1_RECT_F visibleItemRect = ClipRectToRect(item.rectDip, bodyRect);
        if (IsNonEmptyRect(visibleItemRect))
        {
            const AttestedInvalidation reported(&host, declaresRepaint);
            PaintExtentAccess::InvalidateInk(host, *this, visibleItemRect);
        }
        return guard.IsCurrent(); // the repaint request may have let the application destroy the Grid
    });
}

// W5.4: a hover change lands at once (no fade) as any state change of a Grid that moves nothing does (reduced motion, before the
// first paint, no host, disabled or hidden) and in High Contrast (Detail::ColorChangeLandsAtOnce), in rainbow mode (a rainbow row's text follows its fill) and
// while the host resets its interaction state (which asks the model nothing, so no row is read for its id).
bool Grid::HoverFillLandsAtOnce(const ControlHost& host) const noexcept
{
    const ThemePalette& theme = host.GetTheme();
    return Detail::ColorChangeLandsAtOnce(&host, *this) || (theme.rainbowMode && ! theme.highContrast) ||
           ControlModelQueryAccess::IsResettingInteractionState(host);
}

// The stable id of the row whose hover fill fades in (the hovered row's), if one does: the row losing the hover needs no read.
std::optional<uint64_t> Grid::FadingInHoverRowId() const noexcept
{
    if (_motion)
        for (size_t slot = 0u; slot < Motion::kHoverSlots; ++slot)
            if (! _motion->hover[slot].IsAtRest() && _motion->hover[slot].Target() == 1.0f)
                return _motion->hoverRowId[slot];
    return std::nullopt;
}

void Grid::RequestMotionTicks(ControlHost& host) const noexcept
{
    bool loop             = false;
    uint64_t settleTickMs = 0u;
    StateMotion(host, loop, settleTickMs);
    MotionScheduleAccess::Request(host, *this, (std::max)(settleTickMs, host.GetAnimationTickMs()));
}

// W5.4: the row that lost the hover fades its fill out and the row that gained it fades it in, each a progress under spring.micro
// in a slot with its stable id: the id's own slot while it moves (a returning row continues from the fill it shows, with its
// velocity), else a free one starting from the state before, else the slot nearest its landing, landed first (its row repaints
// once at its end), so the block never grows. A row whose id is unknown (pending, its cell unresolved, its read failed) shows its
// new state at once. `land`: every fill shows its state now, one landing per row whose hover changed.
void Grid::MoveHoverFill(ControlHost& host,
                         std::optional<uint64_t> previousRow,
                         std::optional<uint64_t> previousId,
                         std::optional<uint64_t> row,
                         std::optional<uint64_t> id,
                         bool land)
{
    if (land)
    {
        // While the host resets its interaction state it repaints the whole Grid, and the rows are not visited (no model call).
        LandHoverFills(ControlModelQueryAccess::IsResettingInteractionState(host) ? nullptr : &host, false);
        for (const std::optional<uint64_t>& changed : {previousRow, row})
            if (changed)
                Detail::NoteMotionLanding(*this, Detail::MotionToken::SpringMicro);
        return;
    }
    const uint64_t nowUs      = Detail::AnimationClockUs(host.GetAnimationTickMs());
    const MotionPolicy policy = Detail::HostMotionPolicy(host);
    Motion& motion            = EnsureMotion();
    std::array<std::optional<uint64_t>, 2u> landedRows{};
    const auto fade = [&](std::optional<uint64_t> visibleRow, std::optional<uint64_t> rowId, float target, std::optional<uint64_t>& landedRow) noexcept
    {
        if (! visibleRow)
            return;
        if (! rowId)
        {
            Detail::NoteMotionLanding(*this, Detail::MotionToken::SpringMicro);
            return;
        }
        size_t slot = Motion::kHoverSlots;
        for (size_t index = 0u; index < Motion::kHoverSlots && slot == Motion::kHoverSlots; ++index)
            if (! motion.hover[index].IsAtRest() && motion.hoverRowId[index] == *rowId)
                slot = index;
        for (size_t index = 0u; index < Motion::kHoverSlots && slot == Motion::kHoverSlots; ++index)
            if (motion.hover[index].IsAtRest())
                slot = index;
        if (slot == Motion::kHoverSlots)
        {
            slot = 0u;
            for (size_t index = 1u; index < Motion::kHoverSlots; ++index)
                if (motion.hover[index].SettleUs() < motion.hover[slot].SettleUs())
                    slot = index;
            if (motion.hoverPainted[slot])
                landedRow = motion.hoverRow[slot];
            motion.hover[slot].Land();
        }
        Detail::AnimatedFloat& fill = motion.hover[slot];
        if (fill.IsAtRest() || motion.hoverRowId[slot] != *rowId)
            fill.Snap(1.0f - target);
        motion.hoverRowId[slot]   = *rowId;
        motion.hoverRow[slot]     = static_cast<size_t>(*visibleRow);
        motion.hoverPainted[slot] = true; // taken as drawn until a paint says otherwise
        if (fill.StartsAfter(nowUs))
            fill.Land();
        fill.Retarget(target, Detail::MotionToken::SpringMicro, nowUs, policy);
        Detail::NoteMotion(*this, &fill, &fill, Detail::MotionToken::SpringMicro, nowUs, fill.IsAtRest(), Detail::MotionFieldKind::Scalar);
    };
    fade(previousRow, previousId, 0.0f, landedRows[0]);
    fade(row, id, 1.0f, landedRows[1]);
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    RequestMotionTicks(host);
    if (lifetime.expired() || GetHost() != &host)
        return;
    if (landedRows[0] || landedRows[1])
        InvalidateHoverRows(host, landedRows[0], landedRows[1]);
    Detail::ReleaseMotionAtNextTick(*this, lifetime, _motion);
}

// Lands the moving hover fills (only the one fading in when `fadingInOnly`). With a host, the rows the last paint drew them on
// repaint at their end; without one the caller repaints the whole Grid.
void Grid::LandHoverFills(ControlHost* host, bool fadingInOnly)
{
    if (! _motion)
        return;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    for (size_t slot = 0u; slot < Motion::kHoverSlots; ++slot)
    {
        Detail::AnimatedFloat& fill = _motion->hover[slot];
        if (fill.IsAtRest() || (fadingInOnly && fill.Target() != 1.0f))
            continue;
        fill.Land();
        const bool painted = std::exchange(_motion->hoverPainted[slot], false);
        if (host && painted)
            InvalidateHoverRows(*host, _motion->hoverRow[slot], std::nullopt);
        if (lifetime.expired() || ! _motion)
            return;
    }
    Detail::ReleaseMotionAtNextTick(*this, _motion);
}

uint64_t Grid::UnseenMotionSettleMs() const noexcept
{
    uint64_t settleMs = 0u;
    if (! _motion)
        return settleMs;
    for (size_t slot = 0u; slot < Motion::kHoverSlots; ++slot)
        if (! _motion->hover[slot].IsAtRest() && ! _motion->hoverPainted[slot])
            settleMs = (std::max)(settleMs, (_motion->hover[slot].SettleUs() + 999u) / 1'000u);
    for (size_t slot = 0u; slot < Motion::kSelectionSlots; ++slot)
        if (! _motion->selection[slot].IsAtRest() && ! _motion->selectionPainted[slot])
            settleMs = (std::max)(settleMs, (_motion->selection[slot].SettleUs() + 999u) / 1'000u);
    return settleMs;
}

// W5.4: a selection change lands at once (no look moves) as any state change of a Grid that moves nothing does (reduced
// motion, before the first paint, no host, disabled or hidden), in High Contrast and rainbow mode (SelectionLooksLand) and while
// the host resets its interaction state (which asks the model nothing).
bool Grid::SelectionLooksLandAtOnce() const noexcept
{
    const ControlHost* const host = GetHost();
    return ! host || Detail::StateChangeLandsAtOnce(host, *this, MotionClass::Fade) || SelectionLooksLand(host->GetTheme()) ||
           ControlModelQueryAccess::IsResettingInteractionState(*host);
}

// W5.4: the rows around the view before a selection change (the rows in view and one more on each side, by their visible
// ordinals), each Ready row's stable id and whether it was selected, on the caller's stack. A row that is not Ready (pending,
// failed) is not read: its look changes at once. Nothing is recorded (the change lands at once) when the change cannot move a
// look, when the rows around the view outnumber the record, or when a model call does not complete. Allocates nothing.
Grid::SelectionLooksBefore Grid::CaptureSelectionLooks() const noexcept
{
    SelectionLooksBefore before;
    if (SelectionLooksLandAtOnce())
        return before;
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const IGridModel* const model = _model;
    size_t rowCount               = 0u;
    if (! model || ! TryControlCallback([&] { rowCount = model->GetRowCount(); }) || ! guard.IsCurrent())
        return before;
    std::span<const GridGroupDesc> groups;
    if (! TryControlCallback([&] { groups = ResolveOrderedGroups(); }) || ! guard.IsCurrent())
        return before;
    const D2D1_RECT_F bodyRect = GetContentRect(groups);
    if (! guard.IsCurrent())
        return before;
    const GroupLayoutView layout{groups, _groupLayoutCache.collapsedRowsBefore, _groupLayoutCache.rowCount};
    size_t firstInView = SIZE_MAX;
    size_t lastInView  = 0u;
    VisitVisibleBodyItems(groups,
                          bodyRect,
                          rowCount,
                          [&](const VisibleBodyItem& item) noexcept
    {
        if (item.kind == VisibleBodyItem::Kind::Row)
        {
            const size_t ordinal = layout.VisibleBefore(item.rowIndex);
            firstInView          = (std::min)(firstInView, ordinal);
            lastInView           = (std::max)(lastInView, ordinal);
        }
        return true;
    });
    if (firstInView == SIZE_MAX)
    {
        before.recorded = true; // no row in view: nothing to move
        return before;
    }
    const size_t first = firstInView > 0u ? firstInView - 1u : 0u;
    const size_t last  = (std::min)(lastInView + 1u, layout.VisibleCount() - 1u);
    if (last - first + 1u > SelectionLooksBefore::kRows)
        return before;
    // Which rows are Ready, by runs over the rows from the first recorded to the last (as the paint asks them).
    IGridRowAvailability* const availability = RowAvailability();
    const size_t lastRow                     = layout.RowAtOrdinal(last);
    ModelRowRun run{ModelRowState::Ready, 0u};
    size_t runFirst = 0u;
    for (size_t ordinal = first; ordinal <= last; ++ordinal)
    {
        const size_t at  = ordinal - first;
        const size_t row = layout.RowAtOrdinal(ordinal);
        if (availability && (run.count == 0u || row < runFirst || row - runFirst >= run.count))
        {
            const size_t maxCount = lastRow >= row ? lastRow - row + 1u : 1u;
            ++Detail::Work().lists.gridRowRuns;
            run = availability->GetRowRun(row, maxCount);
            if (! guard.IsCurrent())
                return before;
            run.count = std::clamp(run.count, size_t{1u}, maxCount);
            runFirst  = row;
        }
        if (availability && run.state != ModelRowState::Ready)
            continue;
        const uint64_t rowId = model->GetStableRowId(row);
        if (! guard.IsCurrent())
            return before;
        before.rowIds[at]      = rowId;
        before.wasSelected[at] = _selectionModel.IsSelected(rowId);
        before.read[at]        = true;
    }
    before.firstOrdinal = first;
    before.rowCount     = last - first + 1u;
    before.recorded     = true;
    return before;
}

// W5.4: each row whose selection changed (selected now and not before, or the reverse) moves its look under spring.micro, from
// the look it shows, in a slot of the motion block with its stable id: the id's own slot while it moves (a row selected again
// continues from the look it shows, with its velocity), else a free one, else the slot nearest its landing, landed first. The
// rows compared are the rows `before` recorded that are in view after the change, at the scroll it made, and the focused row
// (an arrow key reveals it after the selection callbacks), up to the fifth that changed; never the whole selection. A row the
// scroll brought in from beyond the record, like a row out of view or a row that is not Ready, takes its look at once. A change
// of more rows than slots lands at once for every row, with the looks in flight, as does a change whose rows around the view
// outnumbered the record, and a change on a Grid that moves nothing. The caller repaints the whole Grid, whose paint lays each
// look on its row and asks for the frames of those it draws (W3.4); the frames after it repaint those rows alone.
void Grid::MoveSelectionLooks(const SelectionLooksBefore& before) noexcept
{
    std::array<uint64_t, Motion::kSelectionSlots> changedId{};
    std::array<float, Motion::kSelectionSlots> changedTarget{};
    size_t changed  = 0u;
    const auto note = [&](uint64_t rowId, float target) noexcept
    {
        if (changed < Motion::kSelectionSlots)
        {
            changedId[changed]     = rowId;
            changedTarget[changed] = target;
        }
        ++changed;
    };
    bool landsAll = ! before.recorded;
    if (before.recorded && before.rowCount != 0u && ! SelectionLooksLandAtOnce())
    {
        const Failure::Scope outerFailureScope;
        const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
        const IGridModel* const model = _model;
        size_t rowCount               = 0u;
        std::span<const GridGroupDesc> groups;
        if (! model || ! TryControlCallback([&] { rowCount = model->GetRowCount(); }) || ! guard.IsCurrent() ||
            ! TryControlCallback([&] { groups = ResolveOrderedGroups(); }) || ! guard.IsCurrent())
        {
            LandSelectionLooks();
            return;
        }
        const D2D1_RECT_F bodyRect = GetContentRect(groups);
        if (! guard.IsCurrent())
        {
            LandSelectionLooks();
            return;
        }
        const GroupLayoutView layout{groups, _groupLayoutCache.collapsedRowsBefore, _groupLayoutCache.rowCount};
        const auto compare = [&](size_t row) noexcept
        {
            if (! layout.IsVisibleRow(row))
                return;
            const size_t ordinal = layout.VisibleBefore(row);
            if (ordinal < before.firstOrdinal || ordinal - before.firstOrdinal >= before.rowCount)
                return;
            const size_t at = ordinal - before.firstOrdinal;
            if (! before.read[at])
                return;
            const bool isSelected = _selectionModel.IsSelected(before.rowIds[at]);
            if (isSelected != before.wasSelected[at])
                note(before.rowIds[at], isSelected ? 1.0f : 0.0f);
        };
        std::optional<size_t> focusedRow = _focusedRowIndex;
        VisitVisibleBodyItems(groups,
                              bodyRect,
                              rowCount,
                              [&](const VisibleBodyItem& item) noexcept
        {
            if (item.kind == VisibleBodyItem::Kind::Row)
            {
                if (focusedRow == item.rowIndex)
                    focusedRow.reset();
                compare(item.rowIndex);
            }
            return changed <= Motion::kSelectionSlots;
        });
        if (focusedRow && *focusedRow < rowCount && changed <= Motion::kSelectionSlots)
            compare(*focusedRow);
    }
    if (changed == 0u && ! landsAll)
        return;
    ControlHost* const host = GetHost();
    if (landsAll || ! host || SelectionLooksLandAtOnce() || changed > Motion::kSelectionSlots)
    {
        LandSelectionLooks();
        const size_t landings = landsAll ? 1u : changed;
        for (size_t row = 0u; row < landings; ++row)
            Detail::NoteMotionLanding(*this, Detail::MotionToken::SpringMicro);
        return;
    }
    const uint64_t nowUs      = Detail::AnimationClockUs(host->GetAnimationTickMs());
    const MotionPolicy policy = Detail::HostMotionPolicy(*host);
    Motion& motion            = EnsureMotion();
    for (size_t at = 0u; at < changed; ++at)
    {
        const uint64_t rowId = changedId[at];
        const float target   = changedTarget[at];
        size_t slot          = Motion::kSelectionSlots;
        for (size_t index = 0u; index < Motion::kSelectionSlots && slot == Motion::kSelectionSlots; ++index)
            if (! motion.selection[index].IsAtRest() && motion.selectionRowId[index] == rowId)
                slot = index;
        for (size_t index = 0u; index < Motion::kSelectionSlots && slot == Motion::kSelectionSlots; ++index)
            if (motion.selection[index].IsAtRest())
                slot = index;
        if (slot == Motion::kSelectionSlots)
        {
            // Every slot busy: the look nearest its landing lands (the whole Grid repaints for this change).
            slot = 0u;
            for (size_t index = 1u; index < Motion::kSelectionSlots; ++index)
                if (motion.selection[index].SettleUs() < motion.selection[slot].SettleUs())
                    slot = index;
            motion.selection[slot].Land();
        }
        Detail::AnimatedFloat& look = motion.selection[slot];
        if (look.IsAtRest() || motion.selectionRowId[slot] != rowId)
            look.Snap(1.0f - target);
        motion.selectionRowId[slot]   = rowId;
        motion.selectionRow[slot]     = 0u;
        motion.selectionPainted[slot] = false; // the paint that follows lays it on its row and asks for its frames
        if (look.StartsAfter(nowUs))
            look.Land();
        look.Retarget(target, Detail::MotionToken::SpringMicro, nowUs, policy);
        Detail::NoteMotion(*this, &look, &look, Detail::MotionToken::SpringMicro, nowUs, look.IsAtRest(), Detail::MotionFieldKind::Scalar);
    }
}

void Grid::LandSelectionLooks() noexcept
{
    if (! _motion)
        return;
    for (size_t slot = 0u; slot < Motion::kSelectionSlots; ++slot)
    {
        _motion->selection[slot].Land();
        _motion->selectionPainted[slot] = false;
    }
    Detail::ReleaseMotionAtNextTick(*this, _motion);
}

void Grid::InvalidateArrivedRows(ControlHost& host, size_t firstRow, size_t count) const
{
    // W10.3: the visible rows in [firstRow, firstRow + count), visited as InvalidateHoverRows visits the hover rows: the row
    // count and the cached groups, no content. Their content changed: every arrival marks the Grid's name for UI Automation,
    // in view or not, since the record also publishes selected rows out of view and rows a client asked for, which only the
    // accessibility knows (finding them here would ask the model); the next publication re-reads the Grid's record from the
    // previous generation (its comparison raises the focused row's Name change alone).
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const IGridModel* const model = _model;
    const size_t rowCount         = model ? model->GetRowCount() : 0u;
    if (! guard.IsCurrent())
        return;
    std::span<const GridGroupDesc> groups;
    static_cast<void>(TryControlCallback([&] { groups = ResolveOrderedGroups(); }));
    if (! guard.IsCurrent())
        return;
    const D2D1_RECT_F bodyRect = GetContentRect(groups);
    if (! guard.IsCurrent())
        return;
    const size_t endRow = count > SIZE_MAX - firstRow ? SIZE_MAX : firstRow + count;
    VisitVisibleBodyItems(groups,
                          bodyRect,
                          rowCount,
                          [&](const VisibleBodyItem& item) noexcept
    {
        if (item.kind != VisibleBodyItem::Kind::Row || item.rowIndex < firstRow || item.rowIndex >= endRow)
            return true;
        const D2D1_RECT_F visibleItemRect = ClipRectToRect(item.rectDip, bodyRect);
        if (IsNonEmptyRect(visibleItemRect))
        {
            // Declared: the name mark made below covers what this repaint changes for UI Automation, so the next publication
            // stays incremental (one attestation covers one invalidation).
            const AttestedInvalidation declared(&host);
            PaintExtentAccess::InvalidateInk(host, *this, visibleItemRect);
        }
        return true;
    });
    NoteAccessibilityRecordChange(*this, AccessibilityRecordAspect::Name);
}

bool Grid::OnMouseLeave(ControlHost& host)
{
    const Failure::Scope outerFailureScope;
    // W5.5: a host that resets its interaction state lands the rows' glide (asking the model nothing).
    if (ControlModelQueryAccess::IsResettingInteractionState(host))
        LandRowGlide(false);
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const GridModelQueryGuard guard(*this, lifetime, _model);
    const bool hadHoverOrHotState = _hoveredRow.has_value() || _hoveredColumn.has_value() || _verticalScrollbarHotPart != ScrollbarHotPart::None ||
                                    _horizontalScrollbarHotPart != ScrollbarHotPart::None;
    // W10.1 slice E: a hovered row alone (no header hover, no hot scrollbar part) repaints only that row when the pointer leaves.
    // Not while the host resets its interaction state: the whole Grid is invalidated then, which asks the model nothing.
    const std::optional<uint64_t> previousHoveredRow = _hoveredRow;
    const bool rowHoverOnly = previousHoveredRow.has_value() && _verticalScrollbarHotPart == ScrollbarHotPart::None &&
                              _horizontalScrollbarHotPart == ScrollbarHotPart::None && ! ControlModelQueryAccess::IsResettingInteractionState(host);
    if (previousHoveredRow)
    {
        // W5.4: the row left fades its fill out: it is the row whose fill fades in, else one read of its stable id when it is not
        // pending. A reset of the interaction state lands it and asks the model nothing.
        const bool land                = HoverFillLandsAtOnce(host);
        std::optional<uint64_t> leftId = land ? std::nullopt : FadingInHoverRowId();
        if (! land && ! leftId && _model)
        {
            const IGridModel* const model = _model;
            const bool leftPending        = IsRowContentPending(static_cast<size_t>(*previousHoveredRow));
            if (! guard.IsCurrent())
                return true;
            if (! leftPending && *previousHoveredRow < model->GetRowCount())
                leftId = model->GetStableRowId(static_cast<size_t>(*previousHoveredRow));
            if (! guard.IsCurrent())
                return true;
        }
        if (_hoveredRow != previousHoveredRow)
            return true;
        MoveHoverFill(host, previousHoveredRow, leftId, std::nullopt, std::nullopt, land);
        if (! guard.IsCurrent())
            return true;
    }
    _hoveredRow.reset();
    _hoveredColumn.reset();
    UpdateScrollbarHotState(HitInfo{});
    SyncScrollbarAnimation(host);
    const bool tooltipChanged = host.ClearTooltip();
    if (! guard.IsCurrent())
    {
        return true;
    }
    if (rowHoverOnly && ! tooltipChanged)
    {
        InvalidateHoverRows(host, previousHoveredRow, std::nullopt);
    }
    else if (hadHoverOrHotState || tooltipChanged)
    {
        Invalidate(host);
    }
    return true;
}

bool Grid::OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers)
{
    const Failure::Scope outerFailureScope;
    if (ArmScrollPan(host, point, rightButton, modifiers))
    {
        return true; // a touch or pen press on the body: a tap at its release, or a pan
    }
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const IGridModel* const model     = _model;
    GridModelQueryGuard guard(*this, lifetime, model);
    if (! model)
    {
        return false;
    }

    const HitInfo aimed = HitTestPoint(MakePointDip(point));
    if (! guard.IsCurrent())
    {
        return true;
    }
    if (! FocusControlAndSurvive(host, *this))
    {
        return true;
    }
    // Focus handlers are application code. One that changes another control (a toolbar enabling its commands) leaves the
    // click alone; one that moves, mirrors or refreshes this grid consumes it, since it would otherwise act on whatever
    // now lies under the pointer.
    if (! guard.ResumeAfterCallback())
    {
        return true;
    }
    const HitInfo hit = HitTestPoint(MakePointDip(point));
    if (! guard.IsCurrent() || ! IsSameHitTarget(aimed, hit))
    {
        return true;
    }
    UpdateScrollbarHotState(hit);
    SyncScrollbarAnimation(host);
    switch (hit.zone)
    {
        case HitZone::HeaderResize:
            if (! rightButton)
            {
                EnsureColumnWidths();
                if (! guard.IsCurrent())
                {
                    return true;
                }
                _pointerGesture.kind            = GridPointerGesture::Kind::ColumnResize;
                _pointerGesture.column          = hit.columnIndex;
                _pointerGesture.originXDip      = point.x;
                _pointerGesture.initialWidthDip = _columnWidths[hit.columnIndex];
                ++_debugHeaderResizeDownCount;
                _debugLastResizeDeltaDip = 0.0f;
                _debugLastResizeWidthDip = _pointerGesture.initialWidthDip;
                return true;
            }
            break;
        case HitZone::Header:
            if (! rightButton)
            {
                _pointerGesture.kind       = GridPointerGesture::Kind::HeaderPress;
                _pointerGesture.column     = hit.columnIndex;
                _pointerGesture.originXDip = point.x;
                Invalidate(host);
                return true;
            }
            break;
        case HitZone::GroupHeader:
            if (! rightButton && _delegate)
            {
                std::span<const GridGroupDesc> groups;
                if (! TryControlCallback([&] { groups = ResolveOrderedGroups(); }) || ! guard.IsCurrent())
                {
                    return true;
                }
                if (hit.groupIndex < groups.size())
                {
                    // The delegate usually publishes the toggle with NotifyDataChanged before it returns; one that does not
                    // has its toggle read afresh all the same.
                    const uint64_t groupId = groups[hit.groupIndex].stableId;
                    const bool collapse    = ! groups[hit.groupIndex].collapsed;
                    if (! TryControlCallback([&] { _delegate->OnGridGroupToggled(*this, groupId, collapse); }) || ! guard.ResumeAfterCallback())
                    {
                        return true;
                    }
                    InvalidateGroupLayout();
                    const SelectionSnapshot previousSelection   = CaptureSelection();
                    const std::optional<uint64_t> previousFocus = _currentRowId;
                    std::span<const GridGroupDesc> updatedGroups;
                    if (! TryControlCallback([&] { updatedGroups = ResolveOrderedGroups(); }) || ! guard.IsCurrent())
                    {
                        return true;
                    }
                    ReconcileSelectionForVisibleRows(updatedGroups);
                    if (! guard.IsCurrent())
                    {
                        return true;
                    }
                    _hoveredRow.reset();
                    LandHoverFills(nullptr, true); // W5.4: the row's hover fill fading in lands with it (the whole Grid repaints)
                    if (lifetime.expired())
                        return true;
                    _hoveredColumn.reset();
                    host.ClearTooltip();
                    if (! guard.IsCurrent())
                    {
                        return true;
                    }
                    ClampScrollOffsets();
                    if (! guard.IsCurrent())
                    {
                        return true;
                    }
                    if (! NotifySelectionAndFocusChanges(previousSelection, previousFocus) || ! guard.ResumeAfterCallback())
                    {
                        return true;
                    }
                    RefreshAccessibilitySnapshot();
                    if (guard.ResumeAfterCallback())
                    {
                        Invalidate(host);
                    }
                }
            }
            return true;
        case HitZone::Cell:
        {
            _activeColumn                             = hit.columnIndex;
            _showCurrentCell                          = false;
            const IGridModel* const modelBeforeSelect = model;
            bool clickedCheckbox                      = false;
            std::wstring clickedCheckboxColumnId;
            size_t rowCount    = 0u;
            size_t columnCount = 0u;
            if (! modelBeforeSelect || ! TryControlCallback([&] { rowCount = modelBeforeSelect->GetRowCount(); }) || ! guard.IsCurrent() ||
                hit.rowIndex >= rowCount || ! TryControlCallback([&] { columnCount = modelBeforeSelect->GetColumnCount(); }) || ! guard.IsCurrent())
            {
                return true;
            }
            // W10.3: a pending cell is not a checkbox; the press selects and focuses the row without reading it.
            const bool pendingPress = ! rightButton && hit.columnIndex < columnCount && IsRowContentPending(hit.rowIndex);
            if (! guard.IsCurrent())
            {
                return true;
            }
            if (! rightButton && hit.columnIndex < columnCount && ! pendingPress)
            {
                GridCellData cellData{};
                if (! TryControlCallback([&] { modelBeforeSelect->GetCellData(hit.rowIndex, hit.columnIndex, cellData); }) || ! guard.IsCurrent())
                {
                    return true;
                }
                if (cellData.kind == GridCellKind::Checkbox)
                {
                    const GridCellLayoutMetrics layoutMetrics = GetCellLayoutMetrics(host, hit.rowIndex, hit.columnIndex);
                    if (! guard.IsCurrent())
                    {
                        return true;
                    }
                    clickedCheckbox = layoutMetrics.hasCheckbox && PointInRect(layoutMetrics.checkboxRect, point);
                    if (clickedCheckbox &&
                        (! TryControlCallback([&] { clickedCheckboxColumnId = QueryColumn(*modelBeforeSelect, hit.columnIndex).id; }) || ! guard.IsCurrent()))
                    {
                        return true;
                    }
                }
            }
            const bool preserveRightClickSelection =
                rightButton && _selectionMode == GridSelectionMode::Extended && _selectionModel.GetCount() > 1u && _selectionModel.IsSelected(hit.stableId);
            if (! preserveRightClickSelection && ! SelectRow(hit.rowIndex, modifiers))
            {
                return true;
            }
            // The selection callbacks are application code: the pressed row is found again by id, and its checkbox
            // toggles only while the pressed column is still in the same place.
            if (! guard.ResumeAfterCallback())
            {
                return true;
            }
            const std::optional<size_t> pressedRow = modelBeforeSelect->FindRowByStableId(hit.stableId);
            if (! guard.IsCurrent())
            {
                return true;
            }
            if (clickedCheckbox && pressedRow)
            {
                std::wstring columnId;
                if (! TryControlCallback(
                        [&]
                {
                    if (hit.columnIndex < modelBeforeSelect->GetColumnCount())
                        columnId = QueryColumn(*modelBeforeSelect, hit.columnIndex).id;
                }) ||
                    ! guard.IsCurrent())
                {
                    return true;
                }
                if (columnId == clickedCheckboxColumnId)
                {
                    if (ToggleCheckboxCell(host, pressedRow.value(), hit.columnIndex))
                    {
                        return true;
                    }
                    if (! guard.ResumeAfterCallback())
                    {
                        return true;
                    }
                }
                Invalidate(host);
                return true;
            }
            Invalidate(host);
            if (rightButton)
            {
                // The menu opens for the pressed row, wherever the callbacks moved it; one they removed opens none.
                return ! pressedRow || OpenRowContextMenu(host, pressedRow.value(), point);
            }
            return true;
        }
        case HitZone::VerticalScrollbar:
            if (! rightButton)
            {
                const D2D1_RECT_F thumb = GetVerticalThumbHitRect();
                if (! guard.IsCurrent())
                {
                    return true;
                }
                if (hit.onScrollbarThumb)
                {
                    _pointerGesture.kind = GridPointerGesture::Kind::VerticalThumbDrag;
                    _dragThumbOffsetDip  = point.y - thumb.top;
                    UpdateScrollbarHotState(HitInfo{.zone = HitZone::VerticalScrollbar, .onScrollbarThumb = true});
                    SyncScrollbarAnimation(host);
                    InvalidateScrollbar(host, false);
                }
                else
                {
                    const D2D1_RECT_F contentRect = NormalizeFiniteRect(GetContentRect());
                    const float viewportDip       = std::max(1.0f, contentRect.bottom - contentRect.top);
                    const float extent            = static_cast<float>(SanitizeNonNegative(GetVerticalScrollableExtent()));
                    if (! guard.IsCurrent())
                    {
                        return true;
                    }
                    const float pageStep     = ComputeScrollbarPageStepDip(hit.rectDip, ScrollbarOrientation::Vertical, viewportDip, viewportDip + extent);
                    const double scrollStart = _verticalScrollDip;
                    _verticalScrollDip += (point.y < thumb.top) ? -pageStep : pageStep;
                    ClampScrollOffsets();
                    UpdateScrollbarHotState(HitInfo{.zone = HitZone::VerticalScrollbar, .onScrollbarThumb = false});
                    SyncScrollbarAnimation(host);
                    InvalidateScrollbar(host, _verticalScrollDip != scrollStart);
                }
                return true;
            }
            break;
        case HitZone::HorizontalScrollbar:
            if (! rightButton)
            {
                const D2D1_RECT_F thumb = GetHorizontalThumbHitRect();
                if (! guard.IsCurrent())
                {
                    return true;
                }
                if (hit.onScrollbarThumb)
                {
                    _pointerGesture.kind = GridPointerGesture::Kind::HorizontalThumbDrag;
                    _dragThumbOffsetDip  = point.x - thumb.left;
                    UpdateScrollbarHotState(HitInfo{.zone = HitZone::HorizontalScrollbar, .onScrollbarThumb = true});
                    SyncScrollbarAnimation(host);
                    InvalidateScrollbar(host, false);
                }
                else
                {
                    const D2D1_RECT_F contentRect = NormalizeFiniteRect(GetContentRect());
                    const float viewportDip       = std::max(1.0f, contentRect.right - contentRect.left);
                    const float extent            = SanitizeNonNegative(GetHorizontalScrollableExtent());
                    if (! guard.IsCurrent())
                    {
                        return true;
                    }
                    const float pageStep       = ComputeScrollbarPageStepDip(hit.rectDip, ScrollbarOrientation::Horizontal, viewportDip, viewportDip + extent);
                    const bool pageTowardStart = IsRightToLeft() ? point.x > thumb.right : point.x < thumb.left;
                    const float scrollStart    = _horizontalScrollDip;
                    _horizontalScrollDip += pageTowardStart ? -pageStep : pageStep;
                    ClampScrollOffsets();
                    UpdateScrollbarHotState(HitInfo{.zone = HitZone::HorizontalScrollbar, .onScrollbarThumb = false});
                    SyncScrollbarAnimation(host);
                    InvalidateScrollbar(host, _horizontalScrollDip != scrollStart);
                }
                return true;
            }
            break;
        case HitZone::None: break;
    }
    return false;
}

void Grid::OnCaptureLost(ControlHost& host)
{
    if (ControlModelQueryAccess::IsResettingInteractionState(host))
        LandRowGlide(false); // W5.5, as OnMouseLeave
    // The end of a pan and the thumb's fade ask for frames, where an embedded host's application may destroy the Grid.
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    // A cancelled contact: no tap, and a pan springs back from any overscroll without a fling.
    static_cast<void>(FinishScrollPan(host, false));
    if (lifetime.expired())
        return;
    const bool hadDrag = _pointerGesture.IsActive();
    CancelPointerGesture();
    UpdateScrollbarHotState(HitInfo{});
    SyncScrollbarAnimation(host);
    if (lifetime.expired())
        return;
    if (hadDrag)
    {
        Invalidate(host);
    }
}

bool Grid::OnMouseMiddleDown(ControlHost& host, D2D1_POINT_2F point, UINT modifiers)
{
    const Failure::Scope outerFailureScope;
    // W5.7 re-review L-b: a middle press stops a moving list where it is drawn (armed as a press that never pans).
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    static_cast<void>(ArmScrollPan(host, point, true, modifiers));
    if (lifetime.expired())
        return true;
    return Control::OnMouseMiddleDown(host, point, modifiers);
}

bool Grid::OnMouseDoubleClick(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers)
{
    const Failure::Scope outerFailureScope;
    // A second right-click within the double-click time is another press: the row's menu opens again.
    if (rightButton)
    {
        return OnMouseDown(host, point, rightButton, modifiers);
    }
    if (ArmScrollPan(host, point, rightButton, modifiers))
    {
        if (_scrollFeel)
            _scrollFeel->pan.doubleClick = true; // a double tap replays as one
        return true;
    }
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const IGridModel* const model     = _model;
    GridModelQueryGuard guard(*this, lifetime, model);
    if (! model)
    {
        return false;
    }

    const HitInfo aimed = HitTestPoint(MakePointDip(point));
    if (! guard.IsCurrent())
    {
        return true;
    }
    if (! FocusControlAndSurvive(host, *this))
    {
        return true;
    }
    // As for a press: only a focus handler that changed this grid's own layout consumes the double-click.
    if (! guard.ResumeAfterCallback())
    {
        return true;
    }
    const HitInfo hit = HitTestPoint(MakePointDip(point));
    if (! guard.IsCurrent() || ! IsSameHitTarget(aimed, hit))
    {
        return true;
    }
    UpdateScrollbarHotState(hit);
    SyncScrollbarAnimation(host);
    size_t rowCount    = 0u;
    size_t columnCount = 0u;
    if (! guard.IsCurrent())
    {
        return true;
    }
    if (hit.zone != HitZone::Cell)
    {
        return OnMouseDown(host, point, rightButton, modifiers);
    }
    if (! TryControlCallback([&] { rowCount = model->GetRowCount(); }) || ! guard.IsCurrent())
    {
        return true;
    }
    if (hit.rowIndex >= rowCount)
    {
        return OnMouseDown(host, point, rightButton, modifiers);
    }
    if (! TryControlCallback([&] { columnCount = model->GetColumnCount(); }) || ! guard.IsCurrent())
    {
        return true;
    }
    if (hit.columnIndex >= columnCount)
    {
        return OnMouseDown(host, point, rightButton, modifiers);
    }

    _activeColumn    = hit.columnIndex;
    _showCurrentCell = false;

    const IGridModel* const modelBeforeSelect = model;
    const uint64_t clickedRowId               = modelBeforeSelect->GetStableRowId(hit.rowIndex);
    if (! guard.IsCurrent())
    {
        return true;
    }
    GridColumnDesc clickedColumn{};
    if (! TryControlCallback([&] { clickedColumn = QueryColumn(*modelBeforeSelect, hit.columnIndex); }) || ! guard.IsCurrent())
    {
        return true;
    }
    const std::wstring clickedColumnId = std::move(clickedColumn.id);
    const auto resolveClickedColumn    = [&]() -> std::optional<size_t>
    {
        if (! guard.IsCurrent())
        {
            return std::nullopt;
        }
        // Named columns retain their identity when a selection callback reorders the model's columns.
        // Models with unnamed columns retain their ordinal contract.
        if (clickedColumnId.empty())
        {
            size_t count = 0u;
            GridColumnDesc column{};
            if (! TryControlCallback([&] { count = modelBeforeSelect->GetColumnCount(); }) || ! guard.IsCurrent() || hit.columnIndex >= count ||
                ! TryControlCallback([&] { column = QueryColumn(*modelBeforeSelect, hit.columnIndex); }) || ! guard.IsCurrent())
            {
                return std::nullopt;
            }
            return column.id.empty() ? std::optional<size_t>(hit.columnIndex) : std::nullopt;
        }
        size_t count = 0u;
        if (! TryControlCallback([&] { count = modelBeforeSelect->GetColumnCount(); }) || ! guard.IsCurrent())
        {
            return std::nullopt;
        }
        for (size_t columnIndex = 0u; columnIndex < count; ++columnIndex)
        {
            GridColumnDesc column{};
            if (! TryControlCallback([&] { column = QueryColumn(*modelBeforeSelect, columnIndex); }) || ! guard.IsCurrent())
            {
                return std::nullopt;
            }
            if (column.id == clickedColumnId)
            {
                return columnIndex;
            }
        }
        return std::nullopt;
    };
    bool clickedCheckbox = false;
    std::optional<uint64_t> clickedCheckboxRowId;
    GridCellData cellData{};
    // W10.3: a pending row's cell is not read (not a checkbox); the double-click activates the row.
    if (const bool pendingRow = IsRowContentPending(hit.rowIndex); ! guard.IsCurrent())
    {
        return true;
    }
    else if (! pendingRow && (! TryControlCallback([&] { modelBeforeSelect->GetCellData(hit.rowIndex, hit.columnIndex, cellData); }) || ! guard.IsCurrent()))
    {
        return true;
    }
    if (cellData.kind == GridCellKind::Checkbox)
    {
        const GridCellLayoutMetrics layoutMetrics = GetCellLayoutMetrics(host, hit.rowIndex, hit.columnIndex);
        if (! guard.IsCurrent())
        {
            return true;
        }
        clickedCheckbox = layoutMetrics.hasCheckbox && PointInRect(layoutMetrics.checkboxRect, point);
        if (clickedCheckbox)
        {
            clickedCheckboxRowId = modelBeforeSelect->GetStableRowId(hit.rowIndex);
            if (! guard.IsCurrent())
            {
                return true;
            }
        }
    }

    // A double-tap activates the row, as a double-click does. Inspection is the application's command (InspectFocusedCell),
    // which a press-and-hold reaches through the context menu.
    if (! SelectRow(hit.rowIndex, modifiers))
    {
        return true;
    }
    if (! guard.ResumeAfterCallback())
    {
        return true;
    }
    const auto columnIndex = resolveClickedColumn();
    if (! guard.IsCurrent())
    {
        return true;
    }
    if (clickedCheckbox && clickedCheckboxRowId.has_value() && columnIndex)
    {
        const auto resolvedRowIndex = modelBeforeSelect->FindRowByStableId(clickedCheckboxRowId.value());
        if (! guard.IsCurrent())
        {
            return true;
        }
        if (resolvedRowIndex)
        {
            if (ToggleCheckboxCell(host, resolvedRowIndex.value(), *columnIndex))
            {
                return true;
            }
            if (! guard.ResumeAfterCallback())
            {
                return true;
            }
            Invalidate(host);
            return true;
        }
    }
    if (clickedCheckbox)
    {
        Invalidate(host);
        return true;
    }

    if (! guard.IsCurrent())
    {
        return true;
    }
    const auto rowIndex = modelBeforeSelect->FindRowByStableId(clickedRowId);
    if (! guard.IsCurrent() || ! rowIndex)
    {
        return true;
    }
    const auto visibleRowOrdinal = FindVisibleRowOrdinal(*rowIndex);
    if (! guard.IsCurrent() || ! visibleRowOrdinal)
    {
        return true;
    }
    Invalidate(host);
    if (_delegate)
    {
        static_cast<void>(TryControlCallback([&] { _delegate->OnGridRowActivated(*this, *rowIndex); }));
    }
    return true;
}

bool Grid::OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers)
{
    const Failure::Scope outerFailureScope;
    // Only the left button begins a gesture: the release of a second button pressed during one leaves the gesture and its capture
    // to the left button's own release. With the left button up that release was lost: the gesture ends as a lost capture ends it,
    // since the host now releases the capture and tells the Grid nothing.
    if (rightButton)
    {
        if (_pointerGesture.IsActive() && (modifiers & MK_LBUTTON) == 0u)
            OnCaptureLost(host);
        return false;
    }

    if (_scrollFeel && _scrollFeel->pan.IsActive())
    {
        const D2D1_POINT_2F pressPoint{_scrollFeel->pan.originX, _scrollFeel->pan.originY};
        const UINT pressModifiers            = _scrollFeel->pan.pressModifiers;
        const bool pressWasDoubleClick       = _scrollFeel->pan.doubleClick;
        const std::weak_ptr<int> tapLifetime = GetLifetimeToken();
        const int finished                   = FinishScrollPan(host, true);
        if (finished == 1)
        {
            return true; // the pan ended: a fling, a bounce or rest; nothing was pressed
        }
        if (finished == 2)
        {
            // A tap: its press, deferred until now, is replayed at its own point and keys, then released as any press.
            Detail::EnsureScrollFeel(_scrollFeel).pan.state = Detail::ScrollPan::State::ReplayingTap;
            static_cast<void>(pressWasDoubleClick ? OnMouseDoubleClick(host, pressPoint, false, pressModifiers)
                                                  : OnMouseDown(host, pressPoint, false, pressModifiers));
            if (tapLifetime.expired())
            {
                return true;
            }
            if (_scrollFeel && _scrollFeel->pan.state == Detail::ScrollPan::State::ReplayingTap)
                _scrollFeel->pan.Reset();
        }
    }
    static_cast<void>(modifiers);
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const IGridModel* const model     = _model;
    const GridModelQueryGuard guard(*this, lifetime, model);
    const bool hadThumbDrag          = _pointerGesture.IsVerticalThumbDrag() || _pointerGesture.IsHorizontalThumbDrag();
    const bool hadDrag               = _pointerGesture.IsDragActive();
    const GridPointerGesture gesture = _pointerGesture;
    if (gesture.IsColumnResize() || gesture.IsVerticalThumbDrag() || gesture.IsHorizontalThumbDrag())
    {
        CancelPointerGesture();
    }
    else
    {
        _dragThumbOffsetDip = 0.0f;
    }

    const HitInfo hit = HitTestPoint(MakePointDip(point));
    if (! guard.IsCurrent())
    {
        return hadDrag;
    }
    UpdateScrollbarHotState(hit);
    SyncScrollbarAnimation(host);
    if (hadThumbDrag)
    {
        const double verticalStart  = _verticalScrollDip;
        const float horizontalStart = _horizontalScrollDip;
        ClampScrollOffsets();
        if (! guard.IsCurrent())
        {
            return true;
        }
        InvalidateScrollbar(host, _verticalScrollDip != verticalStart || _horizontalScrollDip != horizontalStart);
    }

    if (gesture.IsHeaderReorder())
    {
        EnsureColumnWidths();
        if (! guard.IsCurrent())
        {
            return true;
        }
        const size_t draggedColumn         = gesture.column;
        const size_t rawTargetDisplayIndex = gesture.targetDisplayIndex;
        CancelPointerGesture();
        Invalidate(host);

        if (draggedColumn < _columnDisplayIndexByModel.size() && ! _columnDisplayOrder.empty())
        {
            const size_t fromDisplayIndex                = _columnDisplayIndexByModel[draggedColumn];
            size_t normalizedTargetDisplayIndex          = std::min(rawTargetDisplayIndex, _columnDisplayOrder.size());
            _debugLastHeaderReorderColumn                = draggedColumn;
            _debugLastHeaderReorderFromDisplayIndex      = fromDisplayIndex;
            _debugLastHeaderReorderRawTargetDisplayIndex = rawTargetDisplayIndex;
            if (normalizedTargetDisplayIndex > fromDisplayIndex)
            {
                --normalizedTargetDisplayIndex;
            }
            _debugLastHeaderReorderNormalizedTargetDisplayIndex = normalizedTargetDisplayIndex;

            if (normalizedTargetDisplayIndex != fromDisplayIndex)
            {
                MoveColumnToDisplayIndex(draggedColumn, normalizedTargetDisplayIndex);
                ++_debugHeaderReorderCommitCount;
                Invalidate(host);
            }
            else
            {
                ++_debugHeaderReorderNoOpCount;
            }
        }
        else
        {
            ++_debugHeaderReorderNoOpCount;
        }
        RefreshAccessibilitySnapshot();
        return true;
    }

    if (gesture.IsHeaderPress())
    {
        const size_t pressedColumn = gesture.column;
        CancelPointerGesture();
        Invalidate(host);
        if (hit.zone == HitZone::Header && hit.columnIndex == pressedColumn)
        {
            GridSortSpec nextSort{};
            nextSort.columnIndex = pressedColumn;
            nextSort.direction   = (_sortSpec.columnIndex == pressedColumn) ? NextSortDirection(_sortSpec.direction) : SortDirection::Ascending;
            if (_delegate)
            {
                if (! TryControlCallback([&] { _delegate->OnGridSortRequested(nextSort); }) || ! guard.IsCurrent())
                {
                    return true;
                }
            }
            else
            {
                SetSortSpec(nextSort);
            }
            return true;
        }
    }
    return hadDrag;
}

// A repaint of the scrollbars (W8.3): a moved offset is marked as this Grid's scroll, whose record and rectangles the next
// publication reads again at once; the scrollbar's own hot, pressed and dragging state is not published. Either way the
// repaint is declared, so a scrollbar gesture never builds the whole window.
void Grid::InvalidateScrollbar(ControlHost& host, bool scrolled) noexcept
{
    if (scrolled)
        NoteAccessibilityRecordChange(*this, AccessibilityRecordAspect::Scroll);
    const AttestedInvalidation declared(&host);
    Invalidate(host);
}

bool Grid::OnMouseWheel(ControlHost& host, D2D1_POINT_2F /*point*/, float wheelDelta, UINT /*modifiers*/)
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const GridModelQueryGuard guard(*this, lifetime, _model);
    const double extent = GetVerticalScrollableExtent();
    if (! guard.IsCurrent() || extent <= 0.0)
    {
        return false;
    }

    const D2D1_RECT_F viewport = GetContentRect();
    if (! guard.IsCurrent())
    {
        return false;
    }
    const float rowHeightDip = std::max(1.0f, _rowHeightDip);
    const float viewportDip  = std::max(0.0f, viewport.bottom - viewport.top);
    const size_t pageRows    = std::max<size_t>(1u, static_cast<size_t>(std::floor(viewportDip / rowHeightDip)));
    const size_t lines       = ResolveWheelScrollLineCount(pageRows);
    if (lines == 0u)
    {
        return false;
    }

    // W5.7: the grid scrolls by pixel. A notch retargets the spring toward the accumulated target (the system's lines of rows);
    // a fraction of a notch (a precision touchpad) moves at once by exactly its distance. At either end nothing moves, and an
    // enclosing scroller may take the wheel.
    Detail::ScrollFeel& feel = Detail::EnsureScrollFeel(_scrollFeel);
    Detail::SyncScrollAxis(feel.vertical, feel.verticalDrawn, _verticalScrollDip, extent, static_cast<double>(viewportDip));
    const uint64_t nowUs = host.GetAnimationTickMs() * 1'000u;
    if (! feel.vertical.Wheel(Detail::WheelScrollDip(wheelDelta, lines, static_cast<double>(rowHeightDip)),
                              Detail::IsFractionalWheelDelta(wheelDelta),
                              nowUs,
                              Detail::HostMotionPolicy(host)))
    {
        return false;
    }
    ApplyScrollMotion(host, nowUs);
    return true;
}

void Grid::ApplyScrollMotion(ControlHost& host, uint64_t nowUs) noexcept
{
    if (! _scrollFeel)
        return;
    Detail::ScrollFeel& feel = *_scrollFeel;
    const double before      = _verticalScrollDip;
    _verticalScrollDip       = feel.vertical.Value(nowUs);
    feel.verticalDrawn       = _verticalScrollDip;
    if (_verticalScrollDip != before)
    {
        // The rows on screen are the Grid's UI Automation rows and cells: its own record and rectangles follow the scroll, marked
        // as this Grid's scroll (W8.3), so the repaint is a declared one and the next publication, at once, re-reads this one
        // record and rebuilds the rectangles instead of building the whole window.
        NoteAccessibilityRecordChange(*this, AccessibilityRecordAspect::Scroll);
        const AttestedInvalidation declared(&host);
        const std::weak_ptr<int> lifetime = GetLifetimeToken(); // an embedded host's application may destroy the Grid there
        Invalidate(host);
        if (lifetime.expired())
            return;
    }
    if (_scrollFeel && _scrollFeel->vertical.IsMoving() && GetHost() == &host)
    {
        // Pixels only, no application code: tagged motion, held while the grid cannot be seen (W3.4).
        const uint64_t settleTickMs = (_scrollFeel->vertical.SettleUs() + 999u) / 1'000u;
        MotionScheduleAccess::Request(host, *this, (std::max)(settleTickMs, host.GetAnimationTickMs()));
    }
}

void Grid::SyncScrollMotion() noexcept
{
    const Failure::Scope outerFailureScope;
    if (! _scrollFeel)
        return;
    try
    {
        const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
        const double extent = GetVerticalScrollableExtent();
        if (! guard.IsCurrent())
            return;
        const D2D1_RECT_F viewport = GetContentRect();
        if (! guard.IsCurrent() || ! _scrollFeel)
            return;
        Detail::SyncScrollAxis(
            _scrollFeel->vertical, _scrollFeel->verticalDrawn, _verticalScrollDip, extent, static_cast<double>(std::max(0.0f, viewport.bottom - viewport.top)));
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}

bool Grid::ArmScrollPan(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) noexcept
{
    const Failure::Scope outerFailureScope;
    if (_scrollFeel && _scrollFeel->pan.state == Detail::ScrollPan::State::ReplayingTap)
        return false;
    const PointerDetails& details     = host.GetPointerDetails();
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const uint64_t nowUs              = host.GetAnimationTickMs() * 1'000u;
    if (_scrollFeel && _scrollFeel->pan.IsActive())
    {
        if (ControlCaptureAccess::CaptureCarriesGestureOf(host, *this))
            return true; // one contact pans at a time: another press meanwhile is ignored (no pinch, W5.7)
        // The capture that carried the pan ended without telling the grid: that pan is over, and the list rests in its range.
        _scrollFeel->pan.Reset();
        SyncScrollMotion();
        if (lifetime.expired() || ! _scrollFeel)
            return true;
        _scrollFeel->vertical.Stop(nowUs);
        ApplyScrollMotion(host, nowUs);
        if (lifetime.expired())
            return true;
    }
    bool mayPan = Detail::PressMayPan(details, rightButton, true);
    try
    {
        const GridModelQueryGuard guard(*this, lifetime, _model);
        const double extent = mayPan ? GetVerticalScrollableExtent() : 0.0;
        if (! guard.IsCurrent())
            return false;
        if (extent <= 0.0)
            mayPan = false;
        if (mayPan)
        {
            const HitInfo hit = HitTestPoint(MakePointDip(point));
            if (! guard.IsCurrent())
                return false;
            mayPan = hit.zone == HitZone::Cell || hit.zone == HitZone::GroupHeader;
        }
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
    bool caught = false;
    if (_scrollFeel && _scrollFeel->vertical.IsMoving())
    {
        // A press stops a moving list where it is drawn. A contact that may pan catches it: the content holds, overscroll
        // included, a pan from there continues through the rubber band, and the press activates nothing. Any other press
        // (the mouse, a scroll bar thumb) stops it in range and goes on as usual.
        SyncScrollMotion();
        if (lifetime.expired() || ! _scrollFeel)
            return true;
        if (mayPan)
            _scrollFeel->vertical.BeginPan(nowUs);
        else
            _scrollFeel->vertical.Stop(nowUs);
        caught = mayPan;
        ApplyScrollMotion(host, nowUs);
        if (lifetime.expired())
            return true;
    }
    if (! mayPan)
        return false;
    // The press waits for its release (a tap replays it) or becomes a pan past the slop, so a pan selects nothing.
    Detail::ScrollPan& pan = Detail::EnsureScrollFeel(_scrollFeel).pan;
    pan.Reset();
    pan.state          = caught ? Detail::ScrollPan::State::PendingWithoutTap : Detail::ScrollPan::State::Pending;
    pan.pointerId      = details.id;
    pan.originX        = point.x;
    pan.originY        = point.y;
    pan.lastX          = point.x;
    pan.lastY          = point.y;
    pan.pressModifiers = modifiers;
    return true;
}

bool Grid::ContinueScrollPan(ControlHost& host, D2D1_POINT_2F point) noexcept
{
    if (! _scrollFeel || ! _scrollFeel->pan.IsActive())
        return false;
    const PointerDetails& details = host.GetPointerDetails();
    if (details.device == PointerDevice::Mouse || details.id != _scrollFeel->pan.pointerId)
        return false;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    if (_scrollFeel->pan.IsPending())
    {
        // The deferred press has no move. Past the slop sideways (the grid pans only vertically) it is no tap any more.
        const Detail::ScrollPanAxis crossed = Detail::CrossedPanSlop(_scrollFeel->pan, point.x, point.y, true, true);
        if (crossed == Detail::ScrollPanAxis::Horizontal)
            _scrollFeel->pan.state = Detail::ScrollPan::State::PendingWithoutTap;
        if (crossed != Detail::ScrollPanAxis::Vertical)
            return true;
        SyncScrollMotion();
        if (lifetime.expired() || ! _scrollFeel)
            return true;
        Detail::ScrollPan& pan = _scrollFeel->pan;
        pan.state              = Detail::ScrollPan::State::Panning;
        pan.lastX              = point.x;
        pan.lastY              = point.y;
        _scrollFeel->vertical.BeginPan(host.GetAnimationTickMs() * 1'000u);
        // The pan takes the gesture: the rows move under the contact, so no row stays hovered and no tooltip stays shown
        // (W5.7 review L2).
        const bool hadHover = _hoveredRow.has_value() || _hoveredColumn.has_value();
        _hoveredRow.reset();
        LandHoverFills(nullptr, true); // W5.4: the row's hover fill fading in lands with it (the whole Grid repaints)
        if (lifetime.expired())
            return true;
        _hoveredColumn.reset();
        const bool tooltipChanged = host.ClearTooltip();
        if (lifetime.expired())
            return true;
        if (hadHover || tooltipChanged)
            Invalidate(host);
        return true;
    }
    const double delta     = static_cast<double>(point.y) - static_cast<double>(_scrollFeel->pan.lastY);
    _scrollFeel->pan.lastX = point.x;
    _scrollFeel->pan.lastY = point.y;
    SyncScrollMotion();
    if (lifetime.expired() || ! _scrollFeel)
        return true;
    _scrollFeel->vertical.PanBy(-delta, details.timeUs, Detail::HostMotionPolicy(host).Allows(MotionClass::Spatial));
    ApplyScrollMotion(host, host.GetAnimationTickMs() * 1'000u);
    return true;
}

int Grid::FinishScrollPan(ControlHost& host, bool lifted) noexcept
{
    if (! _scrollFeel || ! _scrollFeel->pan.IsActive())
        return 0;
    const PointerDetails& details = host.GetPointerDetails();
    if (lifted && (details.device == PointerDevice::Mouse || details.id != _scrollFeel->pan.pointerId))
        return 0;
    const Detail::ScrollPan::State state = _scrollFeel->pan.state;
    _scrollFeel->pan.Reset();
    // Only a started pan flings; a press that caught a moving list springs back from any overscroll it holds.
    const MotionPolicy policy = Detail::HostMotionPolicy(host);
    const uint64_t nowUs      = host.GetAnimationTickMs() * 1'000u;
    _scrollFeel->vertical.EndPan(lifted && details.timeUs != 0u ? details.timeUs : Detail::PointerClockNowUs(host),
                                 nowUs,
                                 policy,
                                 lifted && state == Detail::ScrollPan::State::Panning,
                                 policy.Allows(MotionClass::Spatial));
    ApplyScrollMotion(host, nowUs);
    return lifted && state == Detail::ScrollPan::State::Pending ? 2 : 1;
}
bool Grid::OnKeyDown(ControlHost& host, UINT virtualKey, UINT modifiers)
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const bool command                = ModifiersContainCtrl(modifiers) && ! ModifiersContainAlt(modifiers) && (virtualKey == 'A' || virtualKey == 'C');
    bool handledKey                   = command;
    switch (virtualKey)
    {
        case VK_UP:
        case VK_DOWN:
        case VK_LEFT:
        case VK_RIGHT:
        case VK_HOME:
        case VK_END:
        case VK_PRIOR:
        case VK_NEXT:
        case VK_RETURN:
        case VK_SPACE: handledKey = true; break;
        default: break;
    }
    if (_scrollFeel && (_scrollFeel->pan.IsActive() || (handledKey && _scrollFeel->vertical.IsMoving())))
    {
        // W5.7: every key ends a pan (its contact moves nothing after it); a key the grid handles also stops a wheel spring or
        // a fling, so it moves at once from where the content is drawn, inside the range. A modifier alone or any other key
        // the grid does not handle leaves a spring or a fling alone.
        _scrollFeel->pan.Reset();
        SyncScrollMotion();
        if (lifetime.expired())
            return true;
        if (_scrollFeel)
        {
            const uint64_t nowUs = host.GetAnimationTickMs() * 1'000u;
            _scrollFeel->vertical.Stop(nowUs);
            ApplyScrollMotion(host, nowUs);
            if (lifetime.expired())
                return true;
        }
    }
    if (! handledKey)
        return false;
    const IGridModel* const model = _model;
    GridModelQueryGuard guard(*this, lifetime, model);
    size_t rowCount = 0u;
    if (! model || ! TryControlCallback([&] { rowCount = model->GetRowCount(); }) || ! guard.IsCurrent() || rowCount == 0u)
    {
        return false;
    }

    if (command)
        return virtualKey == 'A' ? OnSelectAll(host) : OnCopy(host);
    // The visible rows are answered from the cached group layout (GroupLayoutView), never listed: a key allocates nothing.
    std::span<const GridGroupDesc> groups;
    if (! TryControlCallback([&] { groups = ResolveOrderedGroups(); }) || ! guard.IsCurrent())
    {
        return false;
    }
    const GroupLayoutView layout{groups, _groupLayoutCache.collapsedRowsBefore, _groupLayoutCache.rowCount};
    const size_t visibleCount          = layout.VisibleCount();
    const auto toggleGroupFromKeyboard = [&](size_t groupIndex, bool collapsed)
    {
        if (! _delegate || groupIndex >= groups.size())
        {
            return false;
        }

        if (groups[groupIndex].collapsed == collapsed)
        {
            return true;
        }

        // The delegate usually publishes the toggle with NotifyDataChanged before it returns; one that does not has its toggle
        // read afresh all the same.
        const uint64_t groupId = groups[groupIndex].stableId;
        if (! TryControlCallback([&] { _delegate->OnGridGroupToggled(*this, groupId, collapsed); }) || ! guard.ResumeAfterCallback())
        {
            return true;
        }

        InvalidateGroupLayout();
        std::span<const GridGroupDesc> updatedGroups;
        if (! TryControlCallback([&] { updatedGroups = ResolveOrderedGroups(); }) || ! guard.IsCurrent())
        {
            return true;
        }
        const SelectionSnapshot previousSelection   = CaptureSelection();
        const std::optional<uint64_t> previousFocus = _currentRowId;
        ReconcileSelectionForVisibleRows(updatedGroups);
        if (! guard.IsCurrent())
        {
            return true;
        }

        _hoveredRow.reset();
        LandHoverFills(nullptr, true); // W5.4: the row's hover fill fading in lands with it (the whole Grid repaints)
        if (lifetime.expired())
            return true;
        _hoveredColumn.reset();
        host.ClearTooltip();
        if (! guard.IsCurrent())
        {
            return true;
        }

        const std::optional<size_t> selectedRow = _currentRowId ? model->FindRowByStableId(*_currentRowId) : std::nullopt;
        if (! guard.IsCurrent())
        {
            return true;
        }
        if (selectedRow.has_value())
        {
            const D2D1_RECT_F contentRect = GetContentRect();
            if (! guard.IsCurrent())
            {
                return true;
            }
            const double viewportHeight = static_cast<double>(contentRect.bottom - contentRect.top);
            const double rowTop         = GetRowTopDip(updatedGroups, selectedRow.value());
            const double rowBottom      = rowTop + static_cast<double>(_rowHeightDip);
            if (rowTop < _verticalScrollDip)
            {
                _verticalScrollDip = rowTop;
            }
            else if (rowBottom > (_verticalScrollDip + viewportHeight))
            {
                _verticalScrollDip = rowBottom - viewportHeight;
            }
        }

        ClampScrollOffsets();
        if (! guard.IsCurrent())
        {
            return true;
        }
        // The selection's delegate may rebuild the controls and destroy this grid, and UI Automation event delivery may too.
        if (! NotifySelectionAndFocusChanges(previousSelection, previousFocus) || ! guard.ResumeAfterCallback())
        {
            return true;
        }
        RefreshAccessibilitySnapshot();
        if (guard.ResumeAfterCallback())
        {
            Invalidate(host);
        }
        return true;
    };

    if (visibleCount == 0u)
    {
        if (groups.empty() || ModifiersContainAlt(modifiers) || ModifiersContainCtrl(modifiers) || ModifiersContainShift(modifiers))
        {
            return false;
        }
        // With every row collapsed the first header is the keyboard position; no hidden row is selected.
        if (virtualKey == VK_HOME || virtualKey == VK_DOWN)
        {
            return true;
        }
        const bool expandKey = IsRightToLeft() ? virtualKey == VK_LEFT : virtualKey == VK_RIGHT;
        if (expandKey || virtualKey == VK_RETURN || virtualKey == VK_SPACE)
        {
            bool handled = false;
            if (! TryControlCallback([&] { handled = toggleGroupFromKeyboard(0u, false); }) || ! guard.ResumeAfterCallback())
            {
                return true;
            }
            return handled;
        }
        return false;
    }

    if (ModifiersContainCtrl(modifiers) && ! ModifiersContainAlt(modifiers))
    {
        if (virtualKey == 'A')
        {
            return OnSelectAll(host);
        }
        if (virtualKey == 'C')
        {
            return OnCopy(host);
        }
        // Ctrl+Left and Ctrl+Right choose the current column (the cell InspectFocusedCell opens), in display order and
        // mirrored in RTL. Neither the selection nor the focused row changes.
        if (! ModifiersContainShift(modifiers) && (virtualKey == VK_LEFT || virtualKey == VK_RIGHT))
        {
            return MoveCurrentColumn(host, IsRightToLeft() ? virtualKey == VK_LEFT : virtualKey == VK_RIGHT);
        }
    }

    // The keys start from the focused row, else from the last selected row, else from the first row.
    const std::optional<size_t> startRow = FindKeyboardStartRow(groups);
    if (! guard.IsCurrent())
    {
        return false;
    }
    size_t currentRow = startRow.value_or(layout.RowAtOrdinal(0u));

    const auto findOwningExpandedGroup = [&]() noexcept -> std::optional<size_t>
    {
        for (size_t groupIndex = 0u; groupIndex < groups.size(); ++groupIndex)
        {
            const GridGroupDesc& group = groups[groupIndex];
            const size_t groupEnd      = group.startRowIndex + group.rowCount;
            if (currentRow >= group.startRowIndex && currentRow < groupEnd && ! group.collapsed)
            {
                return groupIndex;
            }
        }
        return std::nullopt;
    };

    const auto findAssociatedCollapsedGroup = [&]() noexcept -> std::optional<size_t>
    {
        for (size_t groupIndex = 0u; groupIndex < groups.size(); ++groupIndex)
        {
            const GridGroupDesc& group = groups[groupIndex];
            if (! group.collapsed)
            {
                continue;
            }

            const std::optional<size_t> fallbackRow = FindNearestVisibleRow(groups, group.startRowIndex);
            if (fallbackRow.has_value() && fallbackRow.value() == currentRow)
            {
                return groupIndex;
            }
        }
        return std::nullopt;
    };

    if (! ModifiersContainAlt(modifiers) && ! ModifiersContainCtrl(modifiers) && ! groups.empty())
    {
        const bool collapseKey = IsRightToLeft() ? virtualKey == VK_RIGHT : virtualKey == VK_LEFT;
        const bool expandKey   = IsRightToLeft() ? virtualKey == VK_LEFT : virtualKey == VK_RIGHT;
        if (collapseKey)
        {
            if (const auto groupIndex = findOwningExpandedGroup(); groupIndex.has_value())
            {
                bool handled = false;
                if (! TryControlCallback([&] { handled = toggleGroupFromKeyboard(groupIndex.value(), true); }) || ! guard.ResumeAfterCallback())
                {
                    return true;
                }
                return handled;
            }
        }
        else if (expandKey)
        {
            if (const auto groupIndex = findAssociatedCollapsedGroup(); groupIndex.has_value())
            {
                bool handled = false;
                if (! TryControlCallback([&] { handled = toggleGroupFromKeyboard(groupIndex.value(), false); }) || ! guard.ResumeAfterCallback())
                {
                    return true;
                }
                return handled;
            }
        }
    }

    if (virtualKey == VK_SPACE && ModifiersContainCtrl(modifiers) && ! ModifiersContainAlt(modifiers))
    {
        static_cast<void>(SelectRow(currentRow, modifiers));
        return true;
    }

    if (virtualKey == VK_SPACE && ! ModifiersContainAlt(modifiers) && ! ModifiersContainCtrl(modifiers))
    {
        const auto checkboxColumn = ResolveCheckboxToggleColumn(currentRow);
        if (! guard.IsCurrent())
        {
            return true;
        }
        if (checkboxColumn)
        {
            static_cast<void>(ToggleCheckboxCell(host, currentRow, checkboxColumn.value()));
            return true;
        }
    }

    // Ordinals among the visible rows, which the offsets answer in O(log groups). Page Up and Page Down search the rows by top
    // (W10.1: the item at the target on the list extents, less the group headers before it): Page Up reaches the first row
    // whose top is within one page above, Page Down the last row whose top is within one page below, as the standard library
    // searched the listed rows. (ListPageTarget counts group headers as items, so the Grid keeps this rule.)
    const size_t currentVisibleIndex = layout.IsVisibleRow(currentRow) ? layout.VisibleBefore(currentRow) : 0u;
    size_t nextVisibleIndex          = currentVisibleIndex;
    if (virtualKey == VK_PRIOR || virtualKey == VK_NEXT)
    {
        const auto viewport = GetContentRect(groups);
        if (! guard.IsCurrent())
            return true;
        Detail::GridRowExtents scratch;
        const Detail::GridRowExtents& rows = ResolveRowExtents(groups, rowCount, scratch);
        const double page                  = static_cast<double>(std::max(_rowHeightDip, viewport.bottom - viewport.top));
        const double currentTop            = rows.list.TopOf(rows.ItemOfRow(currentRow));
        if (virtualKey == VK_PRIOR)
        {
            // The rows whose top is above the target: the items before it, or up to the one it falls inside.
            const double target                = currentTop - page;
            const Detail::ListExtents::Hit hit = rows.list.ItemAt(target);
            const uint64_t itemsAbove          = ! (target > 0.0) ? 0u : (hit.offsetInItem > 0.0 ? hit.index + 1u : hit.index);
            nextVisibleIndex                   = (std::min)(visibleCount, rows.RowsBefore(itemsAbove));
            if (nextVisibleIndex >= currentVisibleIndex && currentVisibleIndex)
                nextVisibleIndex = currentVisibleIndex - 1u;
        }
        else
        {
            // The rows whose top is at or above the target: the items up to the one at it.
            const double target = currentTop + page;
            const size_t found  = (std::min)(visibleCount, rows.RowsBefore(rows.list.ItemAt(target).index + 1u));
            nextVisibleIndex    = found == 0u ? 0u : found - 1u;
            if (nextVisibleIndex <= currentVisibleIndex && currentVisibleIndex + 1u < visibleCount)
                nextVisibleIndex = currentVisibleIndex + 1u;
        }
    }
    switch (virtualKey)
    {
        case VK_UP: nextVisibleIndex = currentVisibleIndex == 0u ? 0u : currentVisibleIndex - 1u; break;
        case VK_DOWN: nextVisibleIndex = std::min(currentVisibleIndex + 1u, visibleCount - 1u); break;
        case VK_HOME: nextVisibleIndex = 0u; break;
        case VK_END: nextVisibleIndex = visibleCount - 1u; break;
        case VK_PRIOR:
        case VK_NEXT: break;
        case VK_RETURN:
            if (_delegate)
            {
                static_cast<void>(TryControlCallback([&] { _delegate->OnGridRowActivated(*this, currentRow); }));
            }
            return true;
        default: return false;
    }

    // As in Tree: Ctrl with any movement key moves the focus alone (Ctrl+Space then toggles the row it reached), Shift
    // extends the range from the anchor, and a plain key selects the row it lands on.
    const size_t nextRow = layout.RowAtOrdinal(nextVisibleIndex);
    if (VerifyingDataPaths())
    {
        // The listed visible rows this replaced, searched as before.
        const std::vector<size_t> visibleRows = CollectVisibleRowIndices(rowCount, groups);
        const auto legacyCurrent              = std::ranges::find(visibleRows, currentRow);
        size_t legacyIndex                    = legacyCurrent == visibleRows.end() ? 0u : static_cast<size_t>(legacyCurrent - visibleRows.begin());
        const size_t legacyStart              = legacyIndex;
        const double page                     = static_cast<double>(std::max(_rowHeightDip, GetContentRect(groups).bottom - GetContentRect(groups).top));
        switch (virtualKey)
        {
            case VK_UP: legacyIndex = legacyStart == 0u ? 0u : legacyStart - 1u; break;
            case VK_DOWN: legacyIndex = std::min(legacyStart + 1u, visibleRows.size() - 1u); break;
            case VK_HOME: legacyIndex = 0u; break;
            case VK_END: legacyIndex = visibleRows.size() - 1u; break;
            case VK_PRIOR:
            {
                const double target = GetRowTopDip(groups, currentRow) - page;
                legacyIndex         = static_cast<size_t>(std::lower_bound(visibleRows.begin(), visibleRows.end(), target, [&](size_t row, double y) {
                    return GetRowTopDip(groups, row) < y;
                }) - visibleRows.begin());
                if (legacyIndex >= legacyStart && legacyStart)
                    legacyIndex = legacyStart - 1u;
                break;
            }
            default:
            {
                const double target = GetRowTopDip(groups, currentRow) + page;
                const auto found =
                    std::upper_bound(visibleRows.begin(), visibleRows.end(), target, [&](double y, size_t row) { return y < GetRowTopDip(groups, row); });
                legacyIndex = found == visibleRows.begin() ? 0u : static_cast<size_t>(found - visibleRows.begin() - 1);
                if (legacyIndex <= legacyStart && legacyStart + 1u < visibleRows.size())
                    legacyIndex = legacyStart + 1u;
                break;
            }
        }
        if (visibleRows.size() != visibleCount || legacyStart != currentVisibleIndex || visibleRows[legacyIndex] != nextRow ||
            (startRow && std::ranges::find(visibleRows, *startRow) == visibleRows.end()))
        {
            ReportDataPathMismatch(L"a key reached another row than the listed visible rows give");
        }
    }
    if (ModifiersContainCtrl(modifiers) && ! ModifiersContainShift(modifiers))
    {
        static_cast<void>(RequestFocusRow(nextRow));
        return true;
    }
    if (! SelectRow(nextRow, modifiers))
    {
        return true;
    }
    // The selection callbacks may refresh the model or change any control's layout: reveal the focused row where it is now.
    if (! guard.ResumeAfterCallback())
    {
        return true;
    }
    const std::optional<size_t> focusedRow = _currentRowId ? model->FindRowByStableId(*_currentRowId) : std::nullopt;
    if (! guard.IsCurrent())
    {
        return true;
    }
    if (focusedRow)
    {
        EnsureRowVisible(*focusedRow);
        if (! guard.IsCurrent())
        {
            return true;
        }
    }
    Invalidate(host);
    return true;
}

bool Grid::OnContextMenu(ControlHost& host, bool keyboardInvocation, D2D1_POINT_2F pointDip)
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const IGridModel* const model     = _model;
    const GridModelQueryGuard guard(*this, lifetime, model);
    size_t rowCount = 0u;
    if (! model || ! _delegate || ! TryControlCallback([&] { rowCount = model->GetRowCount(); }) || ! guard.IsCurrent() || rowCount == 0u)
    {
        return false;
    }

    size_t rowIndex         = 0u;
    D2D1_POINT_2F anchorDip = pointDip;
    if (keyboardInvocation)
    {
        std::span<const GridGroupDesc> groups;
        if (! TryControlCallback([&] { groups = ResolveOrderedGroups(); }) || ! guard.IsCurrent())
        {
            return false;
        }
        const GroupLayoutView layout{groups, _groupLayoutCache.collapsedRowsBefore, _groupLayoutCache.rowCount};
        if (layout.VisibleCount() == 0u)
        {
            return false;
        }

        // The menu opens for the row the keys would act on.
        const std::optional<size_t> startRow = FindKeyboardStartRow(groups);
        if (! guard.IsCurrent())
        {
            return false;
        }
        rowIndex = startRow.value_or(layout.RowAtOrdinal(0u));

        const D2D1_RECT_F contentRect = GetContentRect();
        if (! guard.IsCurrent())
        {
            return false;
        }
        const float rowTop    = contentRect.top + static_cast<float>(GetRowTopDip(groups, rowIndex) - _verticalScrollDip);
        const float rowBottom = rowTop + _rowHeightDip;
        const float minX      = contentRect.left + 4.0f;
        const float maxX      = std::max(minX, contentRect.right - 4.0f);
        const float minY      = contentRect.top + 4.0f;
        const float maxY      = std::max(minY, contentRect.bottom - 4.0f);
        const float startX    = IsRightToLeft() ? GetBounds().right - 16.0f : GetBounds().left + 16.0f;
        anchorDip             = D2D1::Point2F(std::clamp(startX, minX, maxX), std::clamp((rowTop + rowBottom) * 0.5f, minY, maxY));
    }
    else
    {
        const HitInfo hit = HitTestPoint(MakePointDip(pointDip));
        if (! guard.IsCurrent())
        {
            return false;
        }
        if (hit.zone != HitZone::Cell)
        {
            return false;
        }
        rowIndex = hit.rowIndex;
    }
    return OpenRowContextMenu(host, rowIndex, anchorDip);
}

bool Grid::OpenRowContextMenu(ControlHost& host, size_t rowIndex, D2D1_POINT_2F anchorDip)
{
    const Failure::Scope outerFailureScope;
    if (! _delegate)
    {
        return false;
    }
    const POINT screenPoint = ResolveContextMenuAnchor(host, false, anchorDip);
    static_cast<void>(TryControlCallback([&] { _delegate->OnGridContextMenu(*this, rowIndex, screenPoint); }));
    return true;
}

bool Grid::OnCopy(ControlHost& host)
{
    // With nothing to copy the key is left unhandled, for the application, and the clipboard keeps what it holds.
    const std::wstring text = BuildSelectionTsv();
    return ! text.empty() && host.CopyTextToClipboard(text);
}

bool Grid::OnSelectAll(ControlHost& host)
{
    const Failure::Scope outerFailureScope;
    try
    {
        Failure::Scope failureScope;
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        IGridModel* const model           = _model;
        GridModelQueryGuard guard(*this, lifetime, model);
        if (! model || _selectionMode == GridSelectionMode::Single)
        {
            return false;
        }

        const SelectionSnapshot previousSelection   = CaptureSelection();
        const std::span<const GridGroupDesc> groups = ResolveOrderedGroups();
        if (! guard.IsCurrent())
        {
            return false;
        }
        const std::vector<uint64_t> allRows = CollectVisibleOrderedRowIds(model, groups, &guard);
        if (! guard.IsCurrent())
        {
            return false;
        }
        if (allRows.empty())
        {
            return false;
        }
        _selectionModel.SetRange(allRows, allRows.front(), allRows.back());
        // W5.4: selecting every row changes more rows than the selection looks have slots (as the Tree's): every look lands at
        // once, one landing, and no row is compared.
        if (previousSelection.epoch != _selectionModel.GetEpoch())
        {
            Detail::NoteMotionLanding(*this, Detail::MotionToken::SpringMicro);
            LandSelectionLooks();
            if (lifetime.expired())
                return true;
        }
        const std::optional<uint64_t> previousFocus = _currentRowId;
        _currentRowId                               = allRows.back();
        _focusedRowIndex                            = model->FindRowByStableId(allRows.back());
        if (! guard.IsCurrent())
        {
            return true;
        }
        if (! NotifySelectionAndFocusChanges(previousSelection, previousFocus) || ! guard.ResumeAfterCallback())
        {
            return true;
        }
        RefreshAccessibilitySnapshot();
        if (guard.ResumeAfterCallback())
        {
            Invalidate(host);
        }
        return true;
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}

WindowHostCursorKind Grid::ResolveCursorKind(ControlHost& /*host*/, D2D1_POINT_2F pointDip) const noexcept
{
    if (_pointerGesture.IsColumnResize())
    {
        return WindowHostCursorKind::HorizontalResize;
    }

    const HitInfo hit = HitTestPoint(MakePointDip(pointDip));
    if (hit.zone == HitZone::HeaderResize)
    {
        return WindowHostCursorKind::HorizontalResize;
    }
    return WindowHostCursorKind::Default;
}

Grid::HitInfo Grid::HitTestPoint(PointDip pointDip) const noexcept
{
    const Failure::Scope outerFailureScope;
    try
    {
        Failure::Scope failureScope;
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        const IGridModel* const model     = _model;
        const GridModelQueryGuard guard(*this, lifetime, model);
        const D2D1_POINT_2F point = pointDip.AsD2D();
        HitInfo hit{};
        if (! model || ! PointInRect(GetBounds(), point))
        {
            return hit;
        }

        EnsureColumnWidths();
        if (! guard.IsCurrent())
        {
            return hit;
        }
        const D2D1_RECT_F verticalScrollbar = GetVerticalScrollbarRect();
        if (! guard.IsCurrent())
        {
            return hit;
        }
        if (PointInRect(verticalScrollbar, point))
        {
            hit.zone                    = HitZone::VerticalScrollbar;
            hit.rectDip                 = verticalScrollbar;
            const D2D1_RECT_F thumbRect = GetVerticalThumbHitRect();
            if (! guard.IsCurrent())
            {
                return {};
            }
            hit.onScrollbarThumb = PointInRect(thumbRect, point);
            return hit;
        }
        const D2D1_RECT_F horizontalScrollbar = GetHorizontalScrollbarRect();
        if (! guard.IsCurrent())
        {
            return hit;
        }
        if (PointInRect(horizontalScrollbar, point))
        {
            hit.zone                    = HitZone::HorizontalScrollbar;
            hit.rectDip                 = horizontalScrollbar;
            const D2D1_RECT_F thumbRect = GetHorizontalThumbHitRect();
            if (! guard.IsCurrent())
            {
                return {};
            }
            hit.onScrollbarThumb = PointInRect(thumbRect, point);
            return hit;
        }

        if (point.y < (GetBounds().top + _headerHeightDip))
        {
            for (size_t displayIndex = 0; displayIndex < _columnDisplayOrder.size(); ++displayIndex)
            {
                const size_t columnIndex = GetModelColumnIndexForDisplayIndex(displayIndex);
                const float width        = _columnWidths[columnIndex];
                const float cellLeft     = GetColumnLeftDip(columnIndex);
                if (! guard.IsCurrent())
                {
                    return {};
                }
                const D2D1_RECT_F cellRect = D2D1::RectF(cellLeft, GetBounds().top, cellLeft + width, GetBounds().top + _headerHeightDip);
                if (! PointInRect(cellRect, point))
                {
                    continue;
                }
                hit.columnIndex       = columnIndex;
                hit.rectDip           = cellRect;
                const bool resizeEdge = IsRightToLeft() ? point.x <= (cellRect.left + kHeaderResizeHitDip) : point.x >= (cellRect.right - kHeaderResizeHitDip);
                hit.zone              = resizeEdge ? HitZone::HeaderResize : HitZone::Header;
                return hit;
            }
            return hit;
        }

        const D2D1_RECT_F contentRect = GetContentRect();
        if (! guard.IsCurrent())
        {
            return hit;
        }
        if (! PointInRect(contentRect, point))
        {
            return hit;
        }
        const size_t rowCount = model->GetRowCount();
        if (! guard.IsCurrent() || rowCount == 0u)
        {
            return hit;
        }
        const size_t columnCount = model->GetColumnCount();
        if (! guard.IsCurrent() || columnCount == 0u)
        {
            return hit;
        }

        const std::span<const GridGroupDesc> groups = ResolveOrderedGroups();
        if (! guard.IsCurrent())
        {
            return hit;
        }
        const D2D1_RECT_F bodyRect = GetContentRect(groups);
        if (! guard.IsCurrent())
        {
            return hit;
        }
        // The body items under the point, visited in BuildVisibleBodyItems's order without collecting them.
        bool stale = false;
        VisitVisibleBodyItems(groups,
                              bodyRect,
                              rowCount,
                              [&](const VisibleBodyItem& item)
        {
            if (! PointInRect(item.rectDip, point))
            {
                return true;
            }

            if (item.kind == VisibleBodyItem::Kind::GroupHeader)
            {
                hit.zone       = HitZone::GroupHeader;
                hit.groupIndex = item.groupIndex;
                hit.stableId   = item.groupIndex < groups.size() ? groups[item.groupIndex].stableId : 0u;
                hit.rectDip    = item.rectDip;
                return false;
            }

            for (size_t displayIndex = 0; displayIndex < _columnDisplayOrder.size(); ++displayIndex)
            {
                const size_t columnIndex = GetModelColumnIndexForDisplayIndex(displayIndex);
                const float width        = _columnWidths[columnIndex];
                const float cellLeft     = GetColumnLeftDip(columnIndex);
                if (! guard.IsCurrent())
                {
                    stale = true;
                    return false;
                }
                const D2D1_RECT_F cellRect = D2D1::RectF(cellLeft, item.rectDip.top, cellLeft + width, item.rectDip.bottom);
                if (! PointInRect(cellRect, point))
                {
                    continue;
                }

                hit.zone        = HitZone::Cell;
                hit.rowIndex    = item.rowIndex;
                hit.columnIndex = columnIndex;
                hit.stableId    = model->GetStableRowId(item.rowIndex);
                hit.rectDip     = cellRect;
                stale           = ! guard.IsCurrent();
                return false;
            }
            return true;
        });
        return stale ? HitInfo{} : hit;
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}

bool Grid::IsSameHitTarget(const HitInfo& before, const HitInfo& after) noexcept
{
    // The same part of the same row, group and column at the same place: the grid itself neither moved, scrolled,
    // mirrored nor changed its rows. A refresh that left another row (by stable id) in the same place changed them.
    return before.zone == after.zone && before.rowIndex == after.rowIndex && before.groupIndex == after.groupIndex && before.columnIndex == after.columnIndex &&
           before.stableId == after.stableId && before.onScrollbarThumb == after.onScrollbarThumb && before.rectDip.left == after.rectDip.left &&
           before.rectDip.top == after.rectDip.top && before.rectDip.right == after.rectDip.right && before.rectDip.bottom == after.rectDip.bottom;
}

void Grid::OnBoundsChanged() noexcept
{
    const auto invalidateGeometry = ControlModelQueryAccess::InvalidateGeometry(*this);
    ClampScrollOffsets();
}

void Grid::ClampScrollOffsets(bool normalizeVertical) noexcept
{
    const Failure::Scope outerFailureScope;
    // W5.7: an offset the wheel or a contact placed is a pixel offset and stays one (a resize, a refresh or a fling in flight
    // does not snap it to a row); keys, the track and the application still land on a row boundary.
    if (_scrollFeel && _scrollFeel->verticalDrawn == _verticalScrollDip)
        normalizeVertical = false;
    try
    {
        Failure::Scope failureScope;
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        IGridModel* const model           = _model;
        const GridModelQueryGuard guard(*this, lifetime, model);
        const size_t groupCount = model ? model->GetGroupCount() : 0u;
        if (! guard.IsCurrent())
        {
            return;
        }
        if (! model || groupCount == 0u)
        {
            constexpr std::span<const GridGroupDesc> noGroups;
            const double verticalExtent = GetVerticalScrollableExtent(noGroups);
            if (! guard.IsCurrent())
            {
                return;
            }
            _verticalScrollDip = Detail::ClampListOffset(std::isfinite(_verticalScrollDip) ? _verticalScrollDip : 0.0, verticalExtent);
            if (normalizeVertical)
            {
                _verticalScrollDip = NormalizeVerticalScrollOffset(_verticalScrollDip, noGroups);
            }
            const float horizontalExtent = GetHorizontalScrollableExtent();
            if (! guard.IsCurrent())
            {
                return;
            }
            _horizontalScrollDip = ClampScroll(_horizontalScrollDip, horizontalExtent);
            return;
        }

        const std::span<const GridGroupDesc> groups = ResolveOrderedGroups();
        if (! guard.IsCurrent())
        {
            return;
        }
        const double verticalExtent = GetVerticalScrollableExtent(groups);
        if (! guard.IsCurrent())
        {
            return;
        }
        _verticalScrollDip = Detail::ClampListOffset(std::isfinite(_verticalScrollDip) ? _verticalScrollDip : 0.0, verticalExtent);
        if (normalizeVertical)
        {
            _verticalScrollDip = NormalizeVerticalScrollOffset(_verticalScrollDip, groups);
        }
        const float horizontalExtent = GetHorizontalScrollableExtent();
        if (! guard.IsCurrent())
        {
            return;
        }
        _horizontalScrollDip = ClampScroll(_horizontalScrollDip, horizontalExtent);
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}

// Column width caching: _columnWidths is mutable and modified in const methods (EnsureColumnWidths).
// This is safe because DxUi follows a single-threaded rendering model — all ControlHost operations
// occur on the same UI thread. The mutable qualifier allows lazy initialization during const Paint() calls.
void Grid::EnsureColumnWidths() const
{
    const Failure::Scope outerFailureScope;
    try
    {
        Failure::Scope failureScope;
        const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
        const IGridModel* const model = _model;
        if (! model)
        {
            _columnIds.clear();
            _columnWidths.clear();
            _columnDisplayOrder.clear();
            _columnDisplayIndexByModel.clear();
            return;
        }
        const size_t columnCount = model->GetColumnCount();
        if (! guard.IsCurrent())
        {
            return;
        }
        if (_columnWidths.size() == columnCount && _columnDisplayOrder.size() == columnCount && _columnDisplayIndexByModel.size() == columnCount)
        {
            return;
        }

        std::vector<std::wstring> columnIds;
        std::vector<float> columnWidths;
        columnIds.reserve(columnCount);
        columnWidths.reserve(columnCount);
        for (size_t columnIndex = 0; columnIndex < columnCount; ++columnIndex)
        {
            const GridColumnDesc column = QueryColumn(*model, columnIndex);
            if (! guard.IsCurrent())
            {
                return;
            }
            columnIds.push_back(column.id);
            columnWidths.push_back(std::max(column.minWidthDip, column.widthDip));
        }

        if (! guard.IsCurrent())
        {
            return;
        }
        std::vector<size_t> columnDisplayOrder(columnCount);
        for (size_t displayIndex = 0; displayIndex < columnDisplayOrder.size(); ++displayIndex)
        {
            columnDisplayOrder[displayIndex] = displayIndex;
        }
        _columnIds.swap(columnIds);
        _columnWidths       = std::move(columnWidths);
        _columnDisplayOrder = std::move(columnDisplayOrder);
        _columnDisplayIndexByModel.clear();
        RebuildColumnDisplayIndexLookup();
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}

bool Grid::SelectRow(size_t rowIndex, UINT modifiers)
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    IGridModel* const model           = _model;
    GridModelQueryGuard guard(*this, lifetime, model);
    if (! model)
    {
        return true;
    }
    const size_t rowCount = model->GetRowCount();
    if (! guard.IsCurrent())
    {
        return false;
    }
    if (rowIndex >= rowCount)
    {
        return true;
    }

    const SelectionSnapshot previousSelection           = CaptureSelection();
    const std::optional<uint64_t> previousFocus         = _currentRowId;
    const std::optional<size_t> previousFocusedRowIndex = _focusedRowIndex;
    const uint64_t rowId                                = model->GetStableRowId(rowIndex);
    if (! guard.IsCurrent())
    {
        return false;
    }
    // W5.4: the rows around the view before the change, which the change's selection looks are compared with.
    const SelectionLooksBefore looksBefore = CaptureSelectionLooks();
    if (! guard.IsCurrent())
    {
        return false;
    }
    // A range walks the visible rows between the anchor and the row through the cached group offsets, so it touches the rows
    // it selects and no others. Stable ids name one row each: the anchor's row is the model's row for its id.
    const auto visibleOrdinalOf = [&](std::span<const GridGroupDesc> groups, uint64_t id, std::optional<size_t> knownRow) -> std::optional<size_t>
    {
        const GroupLayoutView layout{groups, _groupLayoutCache.collapsedRowsBefore, _groupLayoutCache.rowCount};
        const std::optional<size_t> row = knownRow ? knownRow : model->FindRowByStableId(id);
        if (! row || ! guard.IsCurrent() || ! layout.IsVisibleRow(*row) || (! knownRow && model->GetStableRowId(*row) != id))
        {
            return std::nullopt;
        }
        return layout.VisibleBefore(*row);
    };
    std::optional<GridSelectionModel> verifiedBefore;
    if (VerifyingDataPaths() && ModifiersContainShift(modifiers) && _selectionMode != GridSelectionMode::Single && _selectionModel.GetAnchor())
    {
        verifiedBefore.emplace(_selectionModel);
    }
    if (_selectionMode == GridSelectionMode::Single)
    {
        if (ModifiersContainCtrl(modifiers) && _selectionModel.IsSelected(rowId))
        {
            _selectionModel.Clear();
            _selectionModel.SetAnchor(rowId);
        }
        else
        {
            _selectionModel.SetSingle(rowId);
        }
        _currentRowId    = rowId;
        _focusedRowIndex = rowIndex;
    }
    else if (ModifiersContainShift(modifiers) && ModifiersContainCtrl(modifiers) && _selectionModel.GetAnchor())
    {
        // The Windows list convention: Ctrl+Shift adds the visible rows from the anchor to the row to the selection and
        // keeps the anchor. The rows that join follow the selected ones, from the anchor toward the row, which ends primary.
        const std::span<const GridGroupDesc> groups = ResolveOrderedGroups();
        if (! guard.IsCurrent())
        {
            return false;
        }
        const uint64_t anchorId                   = _selectionModel.GetAnchor().value();
        const std::optional<size_t> anchorOrdinal = visibleOrdinalOf(groups, anchorId, std::nullopt);
        const std::optional<size_t> rowOrdinal    = anchorOrdinal ? visibleOrdinalOf(groups, rowId, rowIndex) : std::nullopt;
        if (! guard.IsCurrent())
        {
            return false;
        }
        ++Detail::Work().lists.gridSelectionCopies;
        std::vector<uint64_t> combined(_selectionModel.GetOrderedSelection().begin(), _selectionModel.GetOrderedSelection().end());
        std::optional<uint64_t> anchor = anchorId;
        if (! anchorOrdinal || ! rowOrdinal)
        {
            // An anchor that is no longer a visible row: the row joins alone and anchors the next range.
            if (! _selectionModel.IsSelected(rowId))
            {
                combined.push_back(rowId);
            }
            anchor = rowId;
        }
        else
        {
            const GroupLayoutView layout{groups, _groupLayoutCache.collapsedRowsBefore, _groupLayoutCache.rowCount};
            const bool forward = *anchorOrdinal <= *rowOrdinal;
            for (size_t ordinal = *anchorOrdinal;; ordinal = forward ? ordinal + 1u : ordinal - 1u)
            {
                const uint64_t id = model->GetStableRowId(layout.RowAtOrdinal(ordinal));
                if (! guard.IsCurrent())
                {
                    return false;
                }
                if (! _selectionModel.IsSelected(id))
                {
                    combined.push_back(id);
                }
                if (ordinal == *rowOrdinal)
                {
                    break;
                }
            }
        }
        // The combined ids are already in the order to keep, so they are both the order and the request.
        _selectionModel.AssignInOrder(combined, combined, anchor);
        _currentRowId    = rowId;
        _focusedRowIndex = rowIndex;
        if (verifiedBefore)
        {
            // The walk over the listed visible ids this replaced.
            const std::vector<uint64_t> visibleRows = CollectVisibleOrderedRowIds(model, groups, &guard);
            const auto anchorIt                     = std::ranges::find(visibleRows, anchorId);
            const auto rowIt                        = std::ranges::find(visibleRows, rowId);
            std::vector<uint64_t> legacy(verifiedBefore->GetOrderedSelection().begin(), verifiedBefore->GetOrderedSelection().end());
            std::optional<uint64_t> legacyAnchor = anchorId;
            if (anchorIt == visibleRows.end() || rowIt == visibleRows.end())
            {
                if (! verifiedBefore->IsSelected(rowId))
                    legacy.push_back(rowId);
                legacyAnchor = rowId;
            }
            else
            {
                const ptrdiff_t step = anchorIt <= rowIt ? 1 : -1;
                for (auto it = anchorIt;; it += step)
                {
                    if (! verifiedBefore->IsSelected(*it))
                        legacy.push_back(*it);
                    if (it == rowIt)
                        break;
                }
            }
            verifiedBefore->AssignInOrder(legacy, legacy, legacyAnchor);
            if (! std::ranges::equal(verifiedBefore->GetOrderedSelection(), _selectionModel.GetOrderedSelection()) ||
                verifiedBefore->GetAnchor() != _selectionModel.GetAnchor())
            {
                ReportDataPathMismatch(L"a Ctrl+Shift range differs from the walk over the listed visible ids");
            }
        }
    }
    else if (ModifiersContainShift(modifiers) && _selectionModel.GetAnchor())
    {
        const std::span<const GridGroupDesc> groups = ResolveOrderedGroups();
        if (! guard.IsCurrent())
        {
            return false;
        }
        const uint64_t anchorId                   = _selectionModel.GetAnchor().value();
        const std::optional<size_t> anchorOrdinal = visibleOrdinalOf(groups, anchorId, std::nullopt);
        const std::optional<size_t> rowOrdinal    = anchorOrdinal ? visibleOrdinalOf(groups, rowId, rowIndex) : std::nullopt;
        if (! guard.IsCurrent())
        {
            return false;
        }
        if (! anchorOrdinal || ! rowOrdinal)
        {
            // SetRange over the visible ids would not find both ends either: the row alone.
            _selectionModel.SetSingle(rowId);
        }
        else
        {
            // Only the range is listed: the ids from the first end to the second, in visible order.
            const GroupLayoutView layout{groups, _groupLayoutCache.collapsedRowsBefore, _groupLayoutCache.rowCount};
            const auto [first, last] = std::minmax(*anchorOrdinal, *rowOrdinal);
            std::vector<uint64_t> range;
            range.reserve(last - first + 1u);
            for (size_t ordinal = first; ordinal <= last; ++ordinal)
            {
                range.push_back(model->GetStableRowId(layout.RowAtOrdinal(ordinal)));
                if (! guard.IsCurrent())
                {
                    return false;
                }
            }
            _selectionModel.SetRange(range, anchorId, rowId);
        }
        _currentRowId    = rowId;
        _focusedRowIndex = rowIndex;
        if (verifiedBefore)
        {
            verifiedBefore->SetRange(CollectVisibleOrderedRowIds(model, groups, &guard), anchorId, rowId);
            if (! std::ranges::equal(verifiedBefore->GetOrderedSelection(), _selectionModel.GetOrderedSelection()) ||
                verifiedBefore->GetAnchor() != _selectionModel.GetAnchor())
            {
                ReportDataPathMismatch(L"a Shift range differs from SetRange over the listed visible ids");
            }
        }
    }
    else if (ModifiersContainCtrl(modifiers))
    {
        _selectionModel.Toggle(rowId);
        _currentRowId    = rowId;
        _focusedRowIndex = rowIndex;
    }
    else
    {
        _selectionModel.SetSingle(rowId);
        _currentRowId    = rowId;
        _focusedRowIndex = rowIndex;
    }
    // The selection and focus shown changed: the rows repaint whoever asked (a programmatic or UI Automation selection has no
    // input handler that repaints after it, and under partial present nothing else would repaint them). A request that changed
    // neither (the selected row selected again; the epoch moves exactly when the ordered selection changes) asks for no frame.
    // W5.4: the rows whose selection changed move their looks, before the application hears of the change.
    if (previousSelection.epoch != _selectionModel.GetEpoch())
    {
        MoveSelectionLooks(looksBefore);
        if (! guard.IsCurrent())
            return false;
    }
    if (previousSelection.epoch != _selectionModel.GetEpoch() || previousFocus != _currentRowId || previousFocusedRowIndex != _focusedRowIndex)
    {
        RequestInvalidate();
        if (! guard.ResumeAfterCallback())
            return false;
    }

    if (! NotifySelectionAndFocusChanges(previousSelection, previousFocus))
    {
        return false;
    }
    // UI Automation event delivery can dispatch a message that destroys this grid too.
    RefreshAccessibilitySnapshot();
    return guard.IsBindingCurrent();
}

Grid::SelectionSnapshot Grid::CaptureSelection() const
{
    SelectionSnapshot snapshot;
    snapshot.epoch = _selectionModel.GetEpoch();
    if (VerifyingDataPaths())
    {
        ++Detail::Work().lists.gridSelectionCopies;
        snapshot.ids.assign(_selectionModel.GetOrderedSelection().begin(), _selectionModel.GetOrderedSelection().end());
        snapshot.copied = true;
    }
    return snapshot;
}

bool Grid::NotifySelectionAndFocusChanges(const SelectionSnapshot& previousSelection, std::optional<uint64_t> previousFocus)
{
    const Failure::Scope outerFailureScope;
    // The delegate may rebuild the controls and destroy this grid, refresh the model or change other controls. Each report
    // reads the state current at that moment; only losing this grid, its model or its delegate ends the sequence.
    GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    // The epoch moves exactly when the ordered selection changes, which a copy taken before the gesture used to decide.
    const bool selectionChanged = previousSelection.epoch != _selectionModel.GetEpoch();
    if (previousSelection.copied && selectionChanged == EqualRowSelection(previousSelection.ids, _selectionModel.GetOrderedSelection()))
    {
        ReportDataPathMismatch(L"the selection epoch disagrees with the copy of the selection");
    }
    if (_delegate && selectionChanged && (! TryControlCallback([&] { _delegate->OnGridSelectionChanged(*this); }) || ! guard.ResumeAfterCallback()))
    {
        return false;
    }
    if (_delegate && previousFocus != _currentRowId &&
        (! TryControlCallback([&] { _delegate->OnGridFocusedRowChanged(*this, _currentRowId); }) || ! guard.ResumeAfterCallback()))
    {
        return false;
    }
    return true;
}

std::wstring Grid::BuildSelectionTsv() const
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    IGridModel* const model           = _model;
    const GridModelQueryGuard guard(*this, lifetime, model);
    if (! model || _selectionModel.GetCount() == 0u)
    {
        return {};
    }

    std::wstring text;
    ++Detail::Work().lists.gridSelectionCopies;
    const std::vector<uint64_t> selection(_selectionModel.GetOrderedSelection().begin(), _selectionModel.GetOrderedSelection().end());
    const std::span<const GridGroupDesc> groups = ResolveOrderedGroups();
    if (! guard.IsCurrent())
    {
        return {};
    }
    std::vector<size_t> selectedRows;
    selectedRows.reserve(selection.size());
    for (const uint64_t selectedRowId : selection)
    {
        const auto rowIndex = model->FindRowByStableId(selectedRowId);
        if (! guard.IsCurrent())
        {
            return {};
        }
        if (! rowIndex || ! IsRowVisibleByGroupLayout(rowIndex.value(), groups))
        {
            continue;
        }
        selectedRows.push_back(*rowIndex);
    }
    // Group layout preserves model order. Gesture/UIA insertion order must not change clipboard row order.
    std::ranges::sort(selectedRows);
    // W10.3: a selection with any pending or failed row is not copied (one GetRowRun per run); nothing is read or requested.
    if (IGridRowAvailability* const availability = RowAvailability(); availability && ! selectedRows.empty())
    {
        RowRunCursor cursor{.availability = availability, .lastRow = selectedRows.back()};
        for (const size_t rowIndex : selectedRows)
        {
            if (cursor.IsPending(rowIndex))
                return {};
        }
        if (! guard.IsCurrent())
            return {};
    }
    EnsureColumnWidths();
    if (! guard.IsCurrent())
    {
        return {};
    }
    bool appendedRow = false;
    for (const size_t rowIndex : selectedRows)
    {
        if (appendedRow)
        {
            text.append(L"\r\n");
        }
        for (size_t displayIndex = 0; displayIndex < _columnDisplayOrder.size(); ++displayIndex)
        {
            const size_t columnIndex = GetModelColumnIndexForDisplayIndex(displayIndex);
            if (displayIndex > 0u)
            {
                text.push_back(L'\t');
            }
            GridCellData cellData{};
            model->GetCellData(rowIndex, columnIndex, cellData);
            if (! guard.IsCurrent())
            {
                return {};
            }
            const std::wstring field = BuildGridCellCopyText(cellData);
            const bool quote         = field.find_first_of(L"\"\t\r\n\v\f\x85\u2028\u2029") != std::wstring::npos;
            if (quote)
            {
                text.push_back(L'"');
                for (const wchar_t codeUnit : field)
                {
                    text.push_back(codeUnit);
                    if (codeUnit == L'"')
                    {
                        text.push_back(L'"');
                    }
                }
                text.push_back(L'"');
            }
            else
            {
                text.append(field);
            }
        }
        appendedRow = true;
    }
    return text;
}

std::optional<size_t> Grid::FindNearestVisibleRow(std::span<const GridGroupDesc> groups, size_t preferredRowIndex) const noexcept
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    IGridModel* const model           = _model;
    const GridModelQueryGuard guard(*this, lifetime, model);
    if (! model)
    {
        return std::nullopt;
    }

    const size_t rowCount = model->GetRowCount();
    if (! guard.IsCurrent() || rowCount == 0u)
    {
        return std::nullopt;
    }
    // The first visible row at or after the preferred one, else the last visible row: answered from the cached offsets (or, for
    // an ungrouped model, from the row count) when it can be; the walk over the listed rows otherwise, and to verify.
    static constexpr std::array<size_t, 1u> kNoCollapsedRows{0u};
    const bool cached = IsCachedGroupLayout(groups) && _groupLayoutCache.rowCount == rowCount;
    if (cached || groups.empty())
    {
        const GroupLayoutView layout{
            groups, cached ? std::span<const size_t>(_groupLayoutCache.collapsedRowsBefore) : std::span<const size_t>(kNoCollapsedRows), rowCount};
        const std::optional<size_t> nearest = layout.NearestVisibleRow(preferredRowIndex);
        if (! VerifyingDataPaths())
        {
            return nearest;
        }
        try
        {
            const Failure::Scope failureScope;
            const std::vector<size_t> visibleRows = CollectVisibleRowIndices(rowCount, groups);
            const auto legacy                     = std::ranges::find_if(visibleRows, [&](size_t row) { return row >= preferredRowIndex; });
            const std::optional<size_t> expected =
                visibleRows.empty() ? std::nullopt : std::optional<size_t>(legacy == visibleRows.end() ? visibleRows.back() : *legacy);
            if (expected != nearest)
            {
                ReportDataPathMismatch(L"the nearest visible row differs from the walk over the listed rows");
            }
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
        return nearest;
    }

    try
    {
        const Failure::Scope failureScope;
        const std::vector<size_t> visibleRows = CollectVisibleRowIndices(rowCount, groups);
        if (visibleRows.empty())
        {
            return std::nullopt;
        }

        for (const size_t rowIndex : visibleRows)
        {
            if (rowIndex >= preferredRowIndex)
            {
                return rowIndex;
            }
        }

        return visibleRows.back();
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
}

void Grid::ReconcileSelectionForVisibleRows(std::span<const GridGroupDesc> groups)
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    IGridModel* const model           = _model;
    const GridModelQueryGuard guard(*this, lifetime, model);
    // W5.4: the rows change under the looks (a model change, a group shown or hidden): every selection look lands, and the
    // caller repaints the whole Grid (and checks its guard: the application may destroy the Grid in the landing's request).
    LandSelectionLooks();
    if (lifetime.expired())
        return;
    if (! model)
    {
        _selectionModel.Clear();
        _currentRowId.reset();
        _focusedRowIndex.reset();
        return;
    }
    const bool hadSelection = _selectionModel.GetCount() > 0u;
    std::optional<size_t> focusedRowIndex;
    if (_currentRowId)
    {
        focusedRowIndex = model->FindRowByStableId(*_currentRowId);
        if (! guard.IsCurrent())
        {
            return;
        }
    }
    const std::span<const uint64_t> previousSelection = _selectionModel.GetOrderedSelection();
    const std::optional<uint64_t> lastSelectedId      = previousSelection.empty() ? std::nullopt : std::optional<uint64_t>(previousSelection.back());
    const std::optional<size_t> selectedRowIndex      = lastSelectedId ? model->FindRowByStableId(*lastSelectedId) : std::nullopt;
    if (! guard.IsCurrent())
    {
        return;
    }
    const size_t preferredRowIndex = focusedRowIndex.value_or(_focusedRowIndex.value_or(selectedRowIndex.value_or(0u)));

    const std::vector<uint64_t> visibleRowIds = CollectVisibleOrderedRowIds(model, groups, &guard);
    if (! guard.IsCurrent())
    {
        return;
    }
    _selectionModel.PreserveOrdered(visibleRowIds);

    if (focusedRowIndex && IsRowVisibleByGroupLayout(*focusedRowIndex, groups))
    {
        _focusedRowIndex = focusedRowIndex;
    }
    else if (_currentRowId || _focusedRowIndex)
    {
        _currentRowId.reset();
        _focusedRowIndex.reset();
        const auto replacementFocus = FindNearestVisibleRow(groups, preferredRowIndex);
        if (! guard.IsCurrent())
        {
            return;
        }
        if (replacementFocus)
        {
            _currentRowId = model->GetStableRowId(*replacementFocus);
            if (! guard.IsCurrent())
            {
                return;
            }
            _focusedRowIndex = *replacementFocus;
        }
    }
    if (_selectionModel.GetCount() == 0u && hadSelection && ! visibleRowIds.empty())
    {
        const auto fallbackRowIndex = FindNearestVisibleRow(groups, preferredRowIndex);
        if (! guard.IsCurrent())
        {
            return;
        }
        if (fallbackRowIndex)
        {
            const uint64_t replacementId = model->GetStableRowId(*fallbackRowIndex);
            if (! guard.IsCurrent())
            {
                return;
            }
            _selectionModel.SetSingle(replacementId);
            _currentRowId    = replacementId;
            _focusedRowIndex = *fallbackRowIndex;
        }
    }
}

void Grid::SetSelectedRowIds(std::span<const uint64_t> rowIds) noexcept
try
{
    Failure::Scope failureScope;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    IGridModel* const model           = _model;
    const GridModelQueryGuard guard(*this, lifetime, model);
    if (! model)
    {
        return;
    }
    const std::span<const GridGroupDesc> groups = ResolveOrderedGroups();
    if (! guard.IsCurrent())
    {
        return;
    }
    const std::vector<uint64_t> visibleRowIds = CollectVisibleOrderedRowIds(model, groups, &guard);
    if (! guard.IsCurrent())
    {
        return;
    }
    // Membership in the visible ids: an ascending copy behind a table of bits (SelectedIdFilter), which answers as the hash set
    // it replaced did, for repeated ids and ids no row has, without a node per row.
    std::vector<uint64_t> visibleSorted(visibleRowIds);
    SortRowIds(visibleSorted);
    const SelectedIdFilter visible(visibleSorted);
    const auto isVisible = [&](uint64_t id) { return visible.MayContain(id) && std::ranges::binary_search(visibleSorted, id); };
    // The last listed id that is a visible row becomes the focus and the range anchor.
    std::optional<uint64_t> last;
    for (auto it = rowIds.rbegin(); it != rowIds.rend() && ! last; ++it)
    {
        if (isVisible(*it))
        {
            last = *it;
        }
    }
    if (VerifyingDataPaths())
    {
        const std::unordered_set<uint64_t> legacyVisible(visibleRowIds.begin(), visibleRowIds.end());
        std::optional<uint64_t> legacyLast;
        for (auto it = rowIds.rbegin(); it != rowIds.rend() && ! legacyLast; ++it)
        {
            if (legacyVisible.contains(*it))
            {
                legacyLast = *it;
            }
        }
        if (legacyLast != last)
        {
            ReportDataPathMismatch(L"SetSelectedRowIds chose another last visible id than the hash set");
        }
    }

    GridSelectionModel nextSelection;
    if (last)
    {
        nextSelection.SetSingle(*last);
        if (! nextSelection.IsSelected(*last))
            return;
        if (_selectionMode != GridSelectionMode::Single)
        {
            nextSelection.AssignInOrder(visibleRowIds, rowIds, last);
        }
        nextSelection.SetAnchor(last);
    }
    const std::optional<size_t> lastRow = last ? model->FindRowByStableId(*last) : std::nullopt;
    if (! guard.IsCurrent())
    {
        return;
    }
    // The same ordered selection keeps its epoch, as a mutator that leaves it so does.
    const bool sameSelection = std::ranges::equal(nextSelection.GetOrderedSelection(), _selectionModel.GetOrderedSelection());
    // W5.4: the rows around the view before the change, which its selection looks are compared with.
    const SelectionLooksBefore looksBefore = sameSelection ? SelectionLooksBefore{} : CaptureSelectionLooks();
    if (! guard.IsCurrent())
    {
        return;
    }
    const uint64_t epoch = _selectionModel.GetEpoch();
    _selectionModel      = std::move(nextSelection);
    if (sameSelection)
    {
        _selectionModel._epoch = epoch;
    }
    _currentRowId    = last;
    _focusedRowIndex = lastRow;
    if (lastRow)
    {
        EnsureRowVisible(*lastRow);
    }
    if (! guard.IsCurrent())
    {
        return;
    }
    // W5.4: the rows in view whose selection changed move their looks, at the scroll that revealed the last row.
    if (! sameSelection)
    {
        MoveSelectionLooks(looksBefore);
        if (! guard.IsCurrent())
        {
            return;
        }
    }
    RefreshAccessibilitySnapshot();
    if (! lifetime.expired())
    {
        RequestInvalidate();
    }
}
catch (const std::exception&)
{
    Failure::FailUnexpected();
}

size_t Grid::CountGroupHeadersBeforeRow(std::span<const GridGroupDesc> groups, size_t rowIndex) const noexcept
{
    size_t count = 0u;
    for (const GridGroupDesc& group : groups)
    {
        if (group.startRowIndex > rowIndex)
        {
            break;
        }
        ++count;
    }
    return count;
}

size_t Grid::CountCollapsedRowsBeforeRow(std::span<const GridGroupDesc> groups, size_t rowIndex) const noexcept
{
    size_t count = 0u;
    for (const GridGroupDesc& group : groups)
    {
        if (! group.collapsed || group.startRowIndex >= rowIndex)
        {
            if (group.startRowIndex > rowIndex)
            {
                break;
            }
            continue;
        }

        count += std::min(group.rowCount, rowIndex - group.startRowIndex);
    }
    return count;
}

double Grid::GetRowTopDip(std::span<const GridGroupDesc> groups, size_t rowIndex) const noexcept
{
    // W10.1: a row's top is its item's top on the list extents (the visible rows and group headers above it). The item comes
    // from the cached layout's collapsed-row prefix (binary searches), or from a list built for any other list of groups.
    const Failure::Scope outerFailureScope;
    try
    {
        Failure::Scope failureScope;
        const bool cached     = IsCachedGroupLayout(groups);
        const size_t rowCount = cached ? _groupLayoutCache.rowCount : (groups.empty() ? 0u : groups.back().startRowIndex + groups.back().rowCount);
        Detail::GridRowExtents scratch;
        const Detail::GridRowExtents& rows = ResolveRowExtents(groups, rowCount, scratch);
        if (cached && VerifyingDataPaths())
        {
            const GroupLayoutView layout = rows.View();
            if (layout.CollapsedBefore(rowIndex) != CountCollapsedRowsBeforeRow(groups, rowIndex) ||
                layout.GroupsAtOrBefore(rowIndex) != CountGroupHeadersBeforeRow(groups, rowIndex))
            {
                ReportDataPathMismatch(L"a row's offsets differ from the walk over its groups");
            }
        }
        return rows.list.TopOf(rows.ItemOfRow(rowIndex));
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}

double Grid::GetBodyContentHeight(std::span<const GridGroupDesc> groups) const noexcept
{
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const IGridModel* const model = _model;
    if (! model)
    {
        return 0.0f;
    }
    const size_t rowCount = model->GetRowCount();
    if (! guard.IsCurrent())
    {
        return 0.0f;
    }

    try
    {
        Failure::Scope failureScope;
        // W10.1: the top of the item after the last row, Total() of the list when the model's count is the layout's.
        Detail::GridRowExtents scratch;
        const Detail::GridRowExtents& rows = ResolveRowExtents(groups, rowCount, scratch);
        const uint64_t end                 = rows.ItemOfRow(rowCount);
        return end == rows.list.Count() ? rows.list.Total() : rows.list.TopOf(end);
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}

double Grid::NormalizeVerticalScrollOffset(double offsetDip) const noexcept
{
    const Failure::Scope outerFailureScope;
    try
    {
        Failure::Scope failureScope;
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        const IGridModel* const model     = _model;
        const GridModelQueryGuard guard(*this, lifetime, model);
        if (! model)
        {
            return 0.0;
        }
        const std::span<const GridGroupDesc> groups = ResolveOrderedGroups();
        if (! guard.IsCurrent())
        {
            return 0.0;
        }
        return NormalizeVerticalScrollOffset(offsetDip, groups);
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}

double Grid::GetRawVerticalScrollableExtent(std::span<const GridGroupDesc> groups) const noexcept
{
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    if (! _model)
    {
        return 0.0;
    }

    const double bodyContentHeightDip = SanitizeNonNegative(GetBodyContentHeight(groups));
    if (! guard.IsCurrent())
    {
        return 0.0;
    }
    const D2D1_RECT_F contentRect = NormalizeFiniteRect(GetContentRect());
    if (! guard.IsCurrent())
    {
        return 0.0;
    }
    const double viewportHeightDip = static_cast<double>(std::max(0.0f, contentRect.bottom - contentRect.top));
    return std::max(0.0, bodyContentHeightDip - viewportHeightDip);
}

double Grid::NormalizeVerticalScrollOffset(double offsetDip, std::span<const GridGroupDesc> groups) const noexcept
{
    const Failure::Scope outerFailureScope;
    try
    {
        Failure::Scope failureScope;
        const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
        if (! _model)
        {
            return 0.0;
        }
        const size_t rowCount = _model->GetRowCount();
        if (! guard.IsCurrent())
        {
            return 0.0;
        }
        const D2D1_RECT_F contentRect = NormalizeFiniteRect(GetContentRect());
        if (! guard.IsCurrent())
        {
            return 0.0;
        }
        const double viewportHeightDip = static_cast<double>(std::max(0.0f, contentRect.bottom - contentRect.top));
        Detail::GridRowExtents scratch;
        const Detail::GridRowExtents& rows = ResolveRowExtents(groups, rowCount, scratch);
        // Clamped to the aligned extent, at or past the raw extent it rests at the aligned one, otherwise at the item top at or
        // before it. A non-finite offset rests at 0, as it always clamped to 0.
        return Detail::ListRestingOffset(rows.list, std::isfinite(offsetDip) ? offsetDip : 0.0, viewportHeightDip);
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}

std::vector<Grid::VisibleBodyItem> Grid::BuildVisibleBodyItems(std::span<const GridGroupDesc> groups) const
{
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const D2D1_RECT_F bodyRect = GetContentRect(groups);
    if (! guard.IsCurrent())
    {
        return {};
    }
    return BuildVisibleBodyItems(groups, bodyRect);
}

std::vector<Grid::VisibleBodyItem> Grid::BuildVisibleBodyItems(std::span<const GridGroupDesc> groups, const D2D1_RECT_F& bodyRect) const
{
    std::vector<VisibleBodyItem> visibleItems;
    CollectVisibleBodyItems(groups, bodyRect, visibleItems);
    return visibleItems;
}

void Grid::CollectVisibleBodyItems(std::span<const GridGroupDesc> groups, const D2D1_RECT_F& bodyRect, std::vector<VisibleBodyItem>& visibleItems) const
{
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const IGridModel* const model = _model;
    visibleItems.clear();
    if (! model)
    {
        return;
    }
    const size_t rowCount = model->GetRowCount();
    if (! guard.IsCurrent() || rowCount == 0u)
    {
        return;
    }

    const float viewportHeightDip = std::max(0.0f, bodyRect.bottom - bodyRect.top);
    if (viewportHeightDip <= 0.0f)
    {
        return;
    }

    const float rowHeightDip    = std::max(_rowHeightDip, 1.0f);
    const size_t visibleRowHint = static_cast<size_t>(std::ceil(viewportHeightDip / rowHeightDip)) + 2u;
    visibleItems.reserve(std::min(rowCount, visibleRowHint) + std::min(groups.size(), visibleRowHint));
    VisitVisibleBodyItems(groups,
                          bodyRect,
                          rowCount,
                          [&](const VisibleBodyItem& item)
    {
        visibleItems.push_back(item);
        return true;
    });
}

template <typename Visit>
void Grid::VisitVisibleBodyItems(std::span<const GridGroupDesc> groups, const D2D1_RECT_F& bodyRect, size_t rowCount, Visit&& visit) const
{
    const float viewportHeightDip = std::max(0.0f, bodyRect.bottom - bodyRect.top);
    if (viewportHeightDip <= 0.0f || rowCount == 0u)
    {
        return;
    }

    // W10.1: the items that intersect the viewport, from the list extents (two searches; the walk visits the items in view and
    // nothing above them, W5.7 re-review L-h). A row that reaches into the viewport by no more than kVisibleBoundaryEpsilonDip
    // at its top or bottom edge is not shown, a group header that reaches into it at all is, as before. W5.7: content positions
    // in double; only an item's on-screen top (a small number) is narrowed to a float, once.
    Detail::GridRowExtents scratch;
    const Detail::GridRowExtents& rows    = ResolveRowExtents(groups, rowCount, scratch);
    const double viewportTopDip           = _verticalScrollDip;
    const double viewportBottomDip        = viewportTopDip + static_cast<double>(viewportHeightDip);
    const double rowHeightDip             = rows.list.DefaultExtent(); // every row's extent
    const Detail::ListExtents::Range span = rows.list.ItemsIn(viewportTopDip, static_cast<double>(viewportHeightDip));
    size_t headers                        = rows.HeadersBefore(span.first);
    for (uint64_t item = span.first; item < span.end; ++item)
    {
        const double topDip = rows.list.TopOf(item);
        if (headers < groups.size() && rows.HeaderItem(headers) == item)
        {
            const size_t groupIndex = headers++;
            ++Detail::Work().lists.gridGroupsVisited;
            const float top = bodyRect.top + static_cast<float>(topDip - _verticalScrollDip);
            if (! visit(VisibleBodyItem{.kind       = VisibleBodyItem::Kind::GroupHeader,
                                        .rowIndex   = groups[groupIndex].startRowIndex,
                                        .groupIndex = groupIndex,
                                        .rectDip    = D2D1::RectF(GetBounds().left, top, bodyRect.right, top + _groupHeaderHeightDip)}))
            {
                return;
            }
            continue;
        }
        if (! (topDip < viewportBottomDip - kVisibleBoundaryEpsilonDip) || ! (topDip + rowHeightDip > viewportTopDip + kVisibleBoundaryEpsilonDip))
        {
            continue;
        }
        const size_t rowIndex = rows.View().RowAtOrdinal(static_cast<size_t>(item - headers));
        const float rowTopDip = bodyRect.top + static_cast<float>(topDip - _verticalScrollDip);
        if (! visit(VisibleBodyItem{.kind       = VisibleBodyItem::Kind::Row,
                                    .rowIndex   = rowIndex,
                                    .groupIndex = 0u,
                                    .rectDip    = D2D1::RectF(GetBounds().left, rowTopDip, bodyRect.right, rowTopDip + _rowHeightDip)}))
        {
            return;
        }
    }
}

double Grid::GetVerticalScrollableExtent() const
{
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const std::span<const GridGroupDesc> groups = ResolveOrderedGroups();
    if (! guard.IsCurrent())
    {
        return 0.0f;
    }
    return GetVerticalScrollableExtent(groups);
}

double Grid::GetVerticalScrollableExtent(std::span<const GridGroupDesc> groups) const
{
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    if (! _model)
    {
        return 0.0;
    }
    const size_t rowCount = _model->GetRowCount();
    if (! guard.IsCurrent())
    {
        return 0.0;
    }
    const D2D1_RECT_F contentRect = NormalizeFiniteRect(GetContentRect());
    if (! guard.IsCurrent())
    {
        return 0.0;
    }
    // W10.1: the raw extent moved forward to the next item top, so the last offset starts at an item (W5.7 review L9: the
    // list answers it in O(log groups); a fling frame walks no group).
    const double viewportHeightDip = static_cast<double>(std::max(0.0f, contentRect.bottom - contentRect.top));
    Detail::GridRowExtents scratch;
    return Detail::ListAlignedScrollableExtent(ResolveRowExtents(groups, rowCount, scratch).list, viewportHeightDip);
}

float Grid::GetHorizontalScrollableExtent() const noexcept
{
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    if (! _model)
    {
        return 0.0f;
    }
    EnsureColumnWidths();
    if (! guard.IsCurrent())
    {
        return 0.0f;
    }
    float totalWidth = 0.0f;
    for (const float width : _columnWidths)
    {
        totalWidth += SanitizeNonNegative(width);
    }
    const D2D1_RECT_F contentRect = NormalizeFiniteRect(GetContentRect());
    if (! guard.IsCurrent())
    {
        return 0.0f;
    }
    const float viewportWidthDip = std::max(0.0f, contentRect.right - contentRect.left);
    return std::max(0.0f, totalWidth - viewportWidthDip);
}

D2D1_RECT_F Grid::GetContentRect() const noexcept
{
    const Failure::Scope outerFailureScope;
    try
    {
        Failure::Scope failureScope;
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        const IGridModel* const model     = _model;
        const GridModelQueryGuard guard(*this, lifetime, model);
        if (! model)
        {
            return GetContentRect(std::span<const GridGroupDesc>{});
        }

        const std::span<const GridGroupDesc> groups = ResolveOrderedGroups();
        if (! guard.IsCurrent())
        {
            return D2D1_RECT_F{};
        }
        return GetContentRect(groups);
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}

D2D1_RECT_F Grid::GetContentRect(std::span<const GridGroupDesc> groups) const noexcept
{
    const Failure::Scope outerFailureScope;
    try
    {
        Failure::Scope failureScope;
        const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
        const D2D1_RECT_F bounds    = NormalizeFiniteRect(GetBounds());
        const float headerHeightDip = (std::isfinite(_headerHeightDip) && _headerHeightDip > 0.0f) ? _headerHeightDip : 0.0f;

        if (! _model)
        {
            return NormalizeFiniteRect(D2D1::RectF(bounds.left, bounds.top + headerHeightDip, bounds.right, bounds.bottom));
        }

        EnsureColumnWidths();
        if (! guard.IsCurrent())
        {
            return D2D1_RECT_F{};
        }
        float totalWidth = 0.0f;
        for (const float width : _columnWidths)
        {
            totalWidth += SanitizeNonNegative(width);
        }

        const double bodyContentHeightDip = SanitizeNonNegative(GetBodyContentHeight(groups));
        if (! guard.IsCurrent())
        {
            return D2D1_RECT_F{};
        }
        bool needVScroll = false;
        bool needHScroll = false;
        for (size_t iteration = 0u; iteration < 3u; ++iteration)
        {
            const float viewportWidthDip  = std::max(0.0f, (bounds.right - bounds.left) - (needVScroll ? kScrollbarThicknessDip : 0.0f));
            const float viewportHeightDip = std::max(0.0f, (bounds.bottom - bounds.top - headerHeightDip) - (needHScroll ? kScrollbarThicknessDip : 0.0f));
            const bool nextNeedVScroll    = bodyContentHeightDip > static_cast<double>(viewportHeightDip);
            const bool nextNeedHScroll    = totalWidth > viewportWidthDip;
            if (nextNeedVScroll == needVScroll && nextNeedHScroll == needHScroll)
            {
                break;
            }
            needVScroll = nextNeedVScroll;
            needHScroll = nextNeedHScroll;
        }

        const float contentLeft  = bounds.left + (IsRightToLeft() && needVScroll ? kScrollbarThicknessDip : 0.0f);
        const float contentRight = bounds.right - (! IsRightToLeft() && needVScroll ? kScrollbarThicknessDip : 0.0f);
        return NormalizeFiniteRect(
            D2D1::RectF(contentLeft, bounds.top + headerHeightDip, contentRight, bounds.bottom - (needHScroll ? kScrollbarThicknessDip : 0.0f)));
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}

D2D1_RECT_F Grid::GetVerticalScrollbarRect() const noexcept
{
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const D2D1_RECT_F content = NormalizeFiniteRect(GetContentRect());
    if (! guard.IsCurrent())
    {
        return D2D1_RECT_F{};
    }
    const D2D1_RECT_F bounds = NormalizeFiniteRect(GetBounds());
    return IsRightToLeft() ? NormalizeFiniteRect(D2D1::RectF(bounds.left, content.top, content.left, content.bottom))
                           : NormalizeFiniteRect(D2D1::RectF(content.right, content.top, bounds.right, content.bottom));
}

D2D1_RECT_F Grid::GetHorizontalScrollbarRect() const noexcept
{
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const D2D1_RECT_F content = NormalizeFiniteRect(GetContentRect());
    if (! guard.IsCurrent())
    {
        return D2D1_RECT_F{};
    }
    const D2D1_RECT_F bounds = NormalizeFiniteRect(GetBounds());
    return NormalizeFiniteRect(D2D1::RectF(content.left, content.bottom, content.right, bounds.bottom));
}

Grid::VisibleColumnSpan Grid::ComputeVisibleColumnSpan(float clipRightDip) const noexcept
{
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    VisibleColumnSpan span{};
    if (_columnDisplayOrder.empty() || clipRightDip <= GetBounds().left)
    {
        return span;
    }

    if (IsRightToLeft())
    {
        const D2D1_RECT_F body = GetContentRect();
        if (! guard.IsCurrent())
        {
            return {};
        }
        bool foundVisible = false;
        for (size_t displayIndex = 0u; displayIndex < _columnDisplayOrder.size(); ++displayIndex)
        {
            const size_t columnIndex = GetModelColumnIndexForDisplayIndex(displayIndex);
            const float left         = GetColumnLeftDip(columnIndex);
            if (! guard.IsCurrent())
            {
                return {};
            }
            const float right = left + _columnWidths[columnIndex];
            if (right <= body.left || left >= clipRightDip)
            {
                continue;
            }
            if (! foundVisible)
            {
                span.beginIndex = displayIndex;
                span.endIndex   = displayIndex + 1u;
                foundVisible    = true;
            }
            else
            {
                span.beginIndex = (std::min)(span.beginIndex, displayIndex);
                span.endIndex   = (std::max)(span.endIndex, displayIndex + 1u);
            }
        }
        span.beginXDip = foundVisible ? GetColumnLeftDip(GetModelColumnIndexForDisplayIndex(span.beginIndex)) : body.right;
        if (! guard.IsCurrent())
        {
            return {};
        }
        return span;
    }

    float x           = GetBounds().left - _horizontalScrollDip;
    bool foundVisible = false;
    for (size_t displayIndex = 0; displayIndex < _columnDisplayOrder.size(); ++displayIndex)
    {
        const size_t columnIndex = GetModelColumnIndexForDisplayIndex(displayIndex);
        const float width        = _columnWidths[columnIndex];
        const float left         = x;
        const float right        = x + width;
        x                        = right;

        if (right <= GetBounds().left)
        {
            continue;
        }
        if (left >= clipRightDip)
        {
            break;
        }

        if (! foundVisible)
        {
            span.beginIndex = displayIndex;
            span.beginXDip  = left;
            foundVisible    = true;
        }
        span.endIndex = displayIndex + 1u;
    }

    if (! foundVisible)
    {
        span.beginIndex = 0u;
        span.endIndex   = 0u;
        span.beginXDip  = GetBounds().left;
    }

    return span;
}

D2D1_RECT_F Grid::GetVerticalThumbRect() const noexcept
{
    const Failure::Scope outerFailureScope;
    try
    {
        Failure::Scope failureScope;
        const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
        const D2D1_RECT_F track = NormalizeFiniteRect(GetVerticalScrollbarRect());
        if (! guard.IsCurrent())
        {
            return D2D1_RECT_F{};
        }
        const float extent = static_cast<float>(SanitizeNonNegative(GetVerticalScrollableExtent()));
        if (! guard.IsCurrent() || extent <= 0.0f)
        {
            return D2D1::RectF();
        }

        const D2D1_RECT_F contentRect = NormalizeFiniteRect(GetContentRect());
        if (! guard.IsCurrent())
        {
            return D2D1_RECT_F{};
        }
        const float viewportDip = std::max(1.0f, contentRect.bottom - contentRect.top);
        return ComputeScrollbarThumbRect(track,
                                         ScrollbarOrientation::Vertical,
                                         viewportDip,
                                         viewportDip + extent,
                                         static_cast<float>(std::clamp(_verticalScrollDip, 0.0, static_cast<double>(extent))),
                                         extent);
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}

D2D1_RECT_F Grid::GetHorizontalThumbRect() const noexcept
{
    const Failure::Scope outerFailureScope;
    try
    {
        Failure::Scope failureScope;
        const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
        const D2D1_RECT_F track = NormalizeFiniteRect(GetHorizontalScrollbarRect());
        if (! guard.IsCurrent())
        {
            return D2D1_RECT_F{};
        }
        const float extent = SanitizeNonNegative(GetHorizontalScrollableExtent());
        if (! guard.IsCurrent() || extent <= 0.0f)
        {
            return D2D1::RectF();
        }

        const D2D1_RECT_F contentRect = NormalizeFiniteRect(GetContentRect());
        if (! guard.IsCurrent())
        {
            return D2D1_RECT_F{};
        }
        const float viewportDip = std::max(1.0f, contentRect.right - contentRect.left);
        const float thumbValue  = IsRightToLeft() ? extent - _horizontalScrollDip : _horizontalScrollDip;
        return ComputeScrollbarThumbRect(track, ScrollbarOrientation::Horizontal, viewportDip, viewportDip + extent, thumbValue, extent);
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}

D2D1_RECT_F Grid::GetVerticalThumbHitRect() const noexcept
{
    const Failure::Scope outerFailureScope;
    try
    {
        Failure::Scope failureScope;
        const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
        const D2D1_RECT_F track = NormalizeFiniteRect(GetVerticalScrollbarRect());
        if (! guard.IsCurrent())
        {
            return D2D1_RECT_F{};
        }
        const float extent = static_cast<float>(SanitizeNonNegative(GetVerticalScrollableExtent()));
        if (! guard.IsCurrent() || extent <= 0.0f)
        {
            return D2D1::RectF();
        }

        const D2D1_RECT_F contentRect = NormalizeFiniteRect(GetContentRect());
        if (! guard.IsCurrent())
        {
            return D2D1_RECT_F{};
        }
        const float viewportDip = std::max(1.0f, contentRect.bottom - contentRect.top);
        return ComputeScrollbarThumbHitRect(track,
                                            ScrollbarOrientation::Vertical,
                                            viewportDip,
                                            viewportDip + extent,
                                            static_cast<float>(std::clamp(_verticalScrollDip, 0.0, static_cast<double>(extent))),
                                            extent);
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}

D2D1_RECT_F Grid::GetHorizontalThumbHitRect() const noexcept
{
    const Failure::Scope outerFailureScope;
    try
    {
        Failure::Scope failureScope;
        const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
        const D2D1_RECT_F track = NormalizeFiniteRect(GetHorizontalScrollbarRect());
        if (! guard.IsCurrent())
        {
            return D2D1_RECT_F{};
        }
        const float extent = SanitizeNonNegative(GetHorizontalScrollableExtent());
        if (! guard.IsCurrent() || extent <= 0.0f)
        {
            return D2D1::RectF();
        }

        const D2D1_RECT_F contentRect = NormalizeFiniteRect(GetContentRect());
        if (! guard.IsCurrent())
        {
            return D2D1_RECT_F{};
        }
        const float viewportDip = std::max(1.0f, contentRect.right - contentRect.left);
        const float thumbValue  = IsRightToLeft() ? extent - _horizontalScrollDip : _horizontalScrollDip;
        return ComputeScrollbarThumbHitRect(track, ScrollbarOrientation::Horizontal, viewportDip, viewportDip + extent, thumbValue, extent);
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}

float Grid::GetColumnLeftDip(size_t columnIndex) const noexcept
{
    const Failure::Scope outerFailureScope;
    const GridModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    if (columnIndex >= _columnDisplayIndexByModel.size())
    {
        return GetBounds().left - _horizontalScrollDip;
    }

    const size_t displayIndex = _columnDisplayIndexByModel[columnIndex];
    if (IsRightToLeft())
    {
        const D2D1_RECT_F contentRect = GetContentRect();
        if (! guard.IsCurrent())
        {
            return 0.0f;
        }
        float right = contentRect.right + _horizontalScrollDip;
        for (size_t currentDisplayIndex = 0u; currentDisplayIndex <= displayIndex && currentDisplayIndex < _columnDisplayOrder.size(); ++currentDisplayIndex)
        {
            right -= _columnWidths[_columnDisplayOrder[currentDisplayIndex]];
        }
        return right;
    }

    float left = GetBounds().left - _horizontalScrollDip;
    for (size_t currentDisplayIndex = 0; currentDisplayIndex < displayIndex && currentDisplayIndex < _columnDisplayOrder.size(); ++currentDisplayIndex)
    {
        left += _columnWidths[_columnDisplayOrder[currentDisplayIndex]];
    }
    return left;
}

size_t Grid::GetModelColumnIndexForDisplayIndex(size_t displayIndex) const noexcept
{
    return displayIndex < _columnDisplayOrder.size() ? _columnDisplayOrder[displayIndex] : displayIndex;
}

size_t Grid::ResolveHeaderReorderTargetDisplayIndex(float xDip) const noexcept
{
    if (_columnDisplayOrder.empty())
    {
        return 0u;
    }

    if (IsRightToLeft())
    {
        for (size_t reverseIndex = _columnDisplayOrder.size(); reverseIndex > 0u; --reverseIndex)
        {
            const size_t displayIndex = reverseIndex - 1u;
            const size_t columnIndex  = GetModelColumnIndexForDisplayIndex(displayIndex);
            const float left          = GetColumnLeftDip(columnIndex);
            const float midpoint      = left + (_columnWidths[columnIndex] * 0.5f);
            if (xDip < midpoint)
            {
                return displayIndex + 1u;
            }
        }
        return 0u;
    }

    float x = GetBounds().left - _horizontalScrollDip;
    for (size_t displayIndex = 0; displayIndex < _columnDisplayOrder.size(); ++displayIndex)
    {
        const size_t columnIndex = GetModelColumnIndexForDisplayIndex(displayIndex);
        const float width        = (columnIndex < _columnWidths.size()) ? _columnWidths[columnIndex] : 0.0f;
        const float midpoint     = x + (width * 0.5f);
        if (xDip < midpoint)
        {
            return displayIndex;
        }
        x += width;
    }

    return _columnDisplayOrder.size();
}

void Grid::MoveColumnToDisplayIndex(size_t columnIndex, size_t targetDisplayIndex) noexcept
{
    if (columnIndex >= _columnDisplayIndexByModel.size() || _columnDisplayOrder.empty())
    {
        return;
    }

    const size_t fromDisplayIndex = _columnDisplayIndexByModel[columnIndex];
    if (fromDisplayIndex >= _columnDisplayOrder.size())
    {
        return;
    }

    const size_t clampedTargetDisplayIndex = std::min(targetDisplayIndex, _columnDisplayOrder.size() - 1u);
    if (fromDisplayIndex == clampedTargetDisplayIndex)
    {
        return;
    }

    const size_t movedColumnIndex = _columnDisplayOrder[fromDisplayIndex];
    _columnDisplayOrder.erase(_columnDisplayOrder.begin() + static_cast<std::ptrdiff_t>(fromDisplayIndex));
    _columnDisplayOrder.insert(_columnDisplayOrder.begin() + static_cast<std::ptrdiff_t>(clampedTargetDisplayIndex), movedColumnIndex);
    RebuildColumnDisplayIndexLookup();
    ClampScrollOffsets();
}

void Grid::RebuildColumnDisplayIndexLookup() const noexcept
{
    _columnDisplayIndexByModel.assign(_columnDisplayOrder.size(), 0u);
    for (size_t displayIndex = 0; displayIndex < _columnDisplayOrder.size(); ++displayIndex)
    {
        const size_t modelIndex = _columnDisplayOrder[displayIndex];
        if (modelIndex < _columnDisplayIndexByModel.size())
        {
            _columnDisplayIndexByModel[modelIndex] = displayIndex;
        }
    }
}

SortDirection NextSortDirection(SortDirection current) noexcept
{
    switch (current)
    {
        case SortDirection::None: return SortDirection::Ascending;
        case SortDirection::Ascending: return SortDirection::Descending;
        case SortDirection::Descending: return SortDirection::None;
        default: return SortDirection::Ascending;
    }
}

VisibleSpan ComputeVisibleSpan(uint64_t totalItems, float itemExtentDip, float scrollOffsetDip, float viewportExtentDip) noexcept
{
    VisibleSpan span{};
    if (totalItems == 0u || itemExtentDip <= 0.0f || viewportExtentDip <= 0.0f)
    {
        return span;
    }

    const float clampedScroll = std::max(0.0f, scrollOffsetDip);
    span.beginIndex           = std::min<uint64_t>(static_cast<uint64_t>(clampedScroll / itemExtentDip), totalItems);
    const float visibleItems  = std::ceil(viewportExtentDip / itemExtentDip) + 1.0f;
    span.endIndex             = std::min<uint64_t>(totalItems, span.beginIndex + static_cast<uint64_t>(std::max(0.0f, visibleItems)));
    span.offsetDip            = std::fmod(clampedScroll, itemExtentDip);
    return span;
}

std::optional<size_t> Grid::ResolveCheckboxToggleColumn(size_t rowIndex) const
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const IGridModel* const model     = _model;
    const GridModelQueryGuard guard(*this, lifetime, model);
    size_t rowCount = 0u;
    if (! model || ! TryControlCallback([&] { rowCount = model->GetRowCount(); }) || ! guard.IsCurrent() || rowIndex >= rowCount)
    {
        return std::nullopt;
    }

    if (IsRowContentPending(rowIndex) || ! guard.IsCurrent())
    {
        return std::nullopt; // W10.3: a pending row has no checkbox to find
    }
    auto tryColumn = [&](size_t columnIndex) -> bool
    {
        if (! guard.IsCurrent())
        {
            return false;
        }
        size_t columnCount = 0u;
        if (! TryControlCallback([&] { columnCount = model->GetColumnCount(); }) || ! guard.IsCurrent() || columnIndex >= columnCount)
        {
            return false;
        }
        GridCellData cellData{};
        if (! TryControlCallback([&] { model->GetCellData(rowIndex, columnIndex, cellData); }) || ! guard.IsCurrent())
        {
            return false;
        }
        return cellData.kind == GridCellKind::Checkbox;
    };

    if (_activeColumn && tryColumn(_activeColumn.value()))
    {
        return _activeColumn;
    }
    if (! guard.IsCurrent())
    {
        return std::nullopt;
    }

    size_t columnCount = 0u;
    if (! TryControlCallback([&] { columnCount = model->GetColumnCount(); }) || ! guard.IsCurrent())
    {
        return std::nullopt;
    }
    for (size_t columnIndex = 0; columnIndex < columnCount; ++columnIndex)
    {
        if (tryColumn(columnIndex))
        {
            return columnIndex;
        }
        if (! guard.IsCurrent())
        {
            return std::nullopt;
        }
    }

    return std::nullopt;
}

bool Grid::ToggleCheckboxCell(ControlHost& host, size_t rowIndex, size_t columnIndex)
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const IGridModel* const model     = _model;
    const GridModelQueryGuard guard(*this, lifetime, model);
    size_t rowCount    = 0u;
    size_t columnCount = 0u;
    if (! model || ! TryControlCallback([&] { rowCount = model->GetRowCount(); }) || ! guard.IsCurrent() || rowIndex >= rowCount ||
        ! TryControlCallback([&] { columnCount = model->GetColumnCount(); }) || ! guard.IsCurrent() || columnIndex >= columnCount)
    {
        return false;
    }

    // W10.3: a pending row has no value to toggle.
    if (IsRowContentPending(rowIndex) || ! guard.IsCurrent())
    {
        return false;
    }
    GridCellData cellData{};
    if (! TryControlCallback([&] { model->GetCellData(rowIndex, columnIndex, cellData); }) || ! guard.IsCurrent())
    {
        return false;
    }
    if (cellData.kind != GridCellKind::Checkbox || ! cellData.enabled)
    {
        return false;
    }

    _activeColumn = columnIndex;
    if (_delegate)
    {
        const uint64_t revisionBeforeToggle = _modelRevision;
        if (! TryControlCallback([&] { _delegate->OnGridCheckboxToggled(*this, rowIndex, columnIndex, ! cellData.checked); }))
        {
            return false;
        }
        if (! guard.IsBindingCurrent())
        {
            return true;
        }
        // A delegate that has not published its edit gets it published here; one that called NotifyDataChanged already
        // has. A model change that moved the selection runs the selection's delegate, which may rebuild the controls and
        // destroy this grid, and so may UI Automation event delivery while it publishes.
        if (_modelRevision == revisionBeforeToggle)
        {
            NotifyDataChanged();
            if (! guard.IsBindingCurrent())
            {
                return true;
            }
        }
    }
    Invalidate(host);
    return true;
}

} // namespace DxUi
