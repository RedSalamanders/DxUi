#include <DxUi/Failure.h>

#include "DxUi.AnimatedAssignment.h"
#include "DxUi.ControlMotion.h"
#include "DxUi.Internal.h"
#include "DxUi.LayoutTransition.h"
#include "DxUi.PageTransition.h"
#include "DxUi.ScrollMotion.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <iterator>
#include <limits>
#include <span>
#include <unordered_set>
#include <vector>

#include "Support/Diagnostics.h"
#include "Support/ListExtents.h"
#include "Support/RetainedCaches.Tests.Hooks.h"
#include "Support/WorkCounters.h"

namespace DxUi
{
namespace Detail
{
// W5.5: a Tree's rows' glide, allocated at an animated expand or collapse and freed when it settles (one allocation per
// change from rest, none per frame). Its size does not depend on the model: the bands are inline and the recorder's item
// buffers stay empty (the Tree uses the band rule only).
struct TreeLayoutTransition final
{
    TreeLayoutTransition() noexcept                              = default;
    TreeLayoutTransition(const TreeLayoutTransition&)            = delete;
    TreeLayoutTransition& operator=(const TreeLayoutTransition&) = delete;
    TreeLayoutTransition(TreeLayoutTransition&&)                 = delete;
    TreeLayoutTransition& operator=(TreeLayoutTransition&&)      = delete;
    ~TreeLayoutTransition()                                      = default;

    LayoutTransitionRecorder recorder;
    uint64_t itemId   = 0u; // the newest toggled item
    uint64_t rowCount = 0u; // the model's rows after the newest change: any other count means the model moved on, and it lands
    // Set during the tree's own toggle (its delegate call): the publication it causes leaves the glide to the toggle, which
    // continues it from where the rows are (BeginTreeExpansionAnimation) instead of landing it.
    bool toggling = false;
    // The newest collapse's visible removed rows: one picture made before the model changed (W5.6's snapshot), drawn by the
    // Ghost band, released at settle, on the next toggle that glides, detach, the first paint after a device change (L2: no
    // hook tells the tree of it sooner) and destruction.
    PageSnapshot ghost;
    wil::com_ptr_nothrow<ID2D1DeviceContext> ghostContext;
    float ghostContentTopDip    = 0.0f; // the picture's top in content coordinates (scroll 0) at the change
    float ghostContentBottomDip = 0.0f; // the bottom of what it shows (the viewport's bottom, or the rows below), likewise
    float ghostDeltaDip         = 0.0f; // from the top of the rows below the picture, as drawn, to the picture's top
};
// M1: a collapse's picture as MakeCollapseGhost makes it, before the delegate is asked. The glide adopts it only when the
// collapse glides (BeginTreeExpansionAnimation); on every other return it goes with the toggle, so a refused or failed
// collapse keeps nothing and leaves the glide in flight, and its picture, as they were.
struct TreeCollapsePicture final
{
    PageSnapshot shot;
    wil::com_ptr_nothrow<ID2D1DeviceContext> context; // the glide's own context when it has one (no new context per toggle)
    float contentTopDip    = 0.0f;
    float contentBottomDip = 0.0f;
    uint64_t rowsEnd       = 0u;
};
void TreeLayoutTransitionDeleter::operator()(TreeLayoutTransition* transition) const noexcept
{
    delete transition;
}
} // namespace Detail

namespace
{
using TreeModelQueryGuard = BorrowedControlModelGuard<Tree, ITreeModel>;

// A row's text boxes have the row's nominal size wherever the row is drawn (W6.3's stable layout box); off, as before, their
// size is bottom - top of the row's positions (Detail::SetTreeNominalTextBoxForTest).
bool g_treeNominalTextBox = true;

constexpr float kTreeBadgeMinWidthDip           = 28.0f;
constexpr float kTreeBadgeMinHeightDip          = 16.0f;
constexpr float kTreeBadgeMaxHeightDip          = 18.0f;
constexpr float kTreeBadgeHorizontalPaddingDip  = 16.0f;
constexpr float kTreeContentInsetDip            = 2.0f;
constexpr size_t kTreeBadgeWidthCacheMaxEntries = 64u;

// The Tree's rows on the list extents (W10.1): uniform, no state, built on the stack for each call and allocating nothing.
// A row's top does not depend on the count (the extents continue past it with rows of the same height), so a caller with no
// count at hand gives none; extents, hit tests and spans give the model's count.
[[nodiscard]] Detail::ListExtents TreeRows(float rowHeightDip, uint64_t itemCount = Detail::kListExtentsMaxCount) noexcept
{
    return Detail::ListExtents(itemCount, static_cast<double>(rowHeightDip));
}

// A row's top on screen: its offset in the content (the list's TopOf, exactly index times the row height) less the scroll,
// both in double so content beyond 2^24 DIP keeps every pixel (W5.7), and only the on-screen difference narrowed to float.
[[nodiscard]] float TreeRowTopDip(float viewportTopDip, const Detail::ListExtents& rows, uint64_t visibleIndex, double scrollDip) noexcept
{
    return viewportTopDip + static_cast<float>(rows.TopOf(visibleIndex) - scrollDip);
}

// The rows Paint visits: from the row at the scroll offset, those that meet the viewport laid from that row's top, and one
// row more (as before W10.1: the span paints one row past the viewport). Nothing at or past the end.
[[nodiscard]] VisibleSpan TreeVisibleSpan(const Detail::ListExtents& rows, double scrollDip, float viewportDip) noexcept
{
    VisibleSpan span{};
    if (rows.Count() == 0u || rows.DefaultExtent() <= 0.0 || viewportDip <= 0.0f)
        return span;
    const double clamped = (std::max)(0.0, scrollDip);
    if (clamped >= rows.Total())
    {
        span.beginIndex = rows.Count();
        span.endIndex   = rows.Count();
        return span;
    }
    const uint64_t first                   = rows.ItemAt(clamped).index;
    const double firstTop                  = rows.TopOf(first);
    const Detail::ListExtents::Range range = rows.ItemsIn(firstTop, static_cast<double>(viewportDip), 0.0, rows.DefaultExtent());
    span.beginIndex                        = range.first;
    span.endIndex                          = range.end;
    span.offsetDip                         = static_cast<float>(clamped - firstTop);
    return span;
}

// W5.5 round 3 (finding 4): whether a control is shown: it and every logical ancestor visible, and each page a PageHost holds
// its current one (not the page it is changing away from). A hidden control is not ticked, so a glide started there would hold
// its picture until shown again.
[[nodiscard]] bool IsShownInHost(const Control& control) noexcept
{
    for (const Control* walk = &control; walk;)
    {
        if (! walk->IsVisible())
            return false;
        const Control* const parent = ControlModelQueryAccess::LogicalParent(*walk);
        if (const auto* const pages = dynamic_cast<const PageHost*>(parent); pages && pages->GetPage() != walk)
            return false;
        walk = parent;
    }
    return true;
}

// W5.5: a glide offset as drawn, on whole device pixels, so a moving row's text keeps the pixel phase it has at rest.
[[nodiscard]] float SnapToDevicePixels(float dip, float pixelsPerDip) noexcept
{
    return pixelsPerDip > 0.0f && std::isfinite(dip) ? std::round(dip * pixelsPerDip) / pixelsPerDip : dip;
}

// W5.5: a band's offset as the Tree draws it: a drawer stops at its place. The spring's overshoot past rest (about 2 % of
// the distance with spring.spatial) is not drawn: inserted rows would part from the row above them, and the rows below a
// removal would slide under the row above. Round 5 (fourth review, finding 3): every band is drawn on the side of its start
// (LayoutBandSample::start), as round 4 drew the scroll band: an insertion moves the rows below from above their place, a
// removal from below it, and a merged band from where its sum started (an expansion that reverses a collapse of more rows
// starts below its place; a band of the kind's side drew it at 0, and the rows below jumped).
[[nodiscard]] float DrawnBandOffset(const Detail::LayoutBandSample& sample) noexcept
{
    const bool fromAbove = sample.start < 0.0f;
    return fromAbove ? (std::min)(sample.offset, 0.0f) : (std::max)(sample.offset, 0.0f);
}

// The drawn offset of row `index` at nowUs, on whole device pixels: what Paint (SampleTreeGlide) moves it by.
[[nodiscard]] float DrawnRowOffset(const Detail::LayoutTransitionRecorder& recorder, uint64_t index, uint64_t nowUs, float pixelsPerDip) noexcept
{
    std::array<Detail::LayoutBandSample, Detail::LayoutTransitionRecorder::kMaxBands> bands{};
    const size_t count = recorder.SampleBands(nowUs, bands);
    float sum          = 0.0f;
    for (size_t band = 0u; band < count && bands[band].from <= index; ++band)
        sum += DrawnBandOffset(bands[band]);
    return SnapToDevicePixels(sum, pixelsPerDip);
}

// Whether every band is drawn within `distanceDip` of rest: past its first arrival a drawer shows nothing more, so the
// glide lands then (its overshoot and return would ask frames that draw the same pixels).
[[nodiscard]] bool DrawnBandsAtRest(const Detail::LayoutTransitionRecorder& recorder, uint64_t nowUs, float distanceDip) noexcept
{
    std::array<Detail::LayoutBandSample, Detail::LayoutTransitionRecorder::kMaxBands> bands{};
    const size_t count = recorder.SampleBands(nowUs, bands);
    for (size_t band = 0u; band < count; ++band)
        if (std::abs(DrawnBandOffset(bands[band])) > distanceDip)
            return false;
    return true;
}

// W5.5: the glide as Paint draws it at nowUs (TreeGlideGeometry). One sample of the bands per paint; each segment's offset is
// the running sum of the drawn band offsets before it, in band order, rounded to device pixels (DrawnRowOffset, which
// MakeCollapseGhost draws with). The collapse's picture moves with the rows below it.
[[nodiscard]] TreeGlideGeometry SampleTreeGlide(const Detail::TreeLayoutTransition& glide,
                                                const Detail::ListExtents& rows,
                                                float contentTopDip,
                                                double scrollDip,
                                                float pixelsPerDip,
                                                uint64_t nowUs) noexcept
{
    TreeGlideGeometry geometry;
    geometry.bandCount = glide.recorder.SampleBands(nowUs, geometry.bands);
    float sum          = 0.0f;
    for (size_t band = 0u; band < geometry.bandCount; ++band)
    {
        Detail::LayoutBandSample& sample = geometry.bands[band];
        sample.offset                    = DrawnBandOffset(sample);
        sum += sample.offset;
        geometry.offsetDip[band + 1u] = SnapToDevicePixels(sum, pixelsPerDip);
        // M2: the band's clip top, and the largest of those before it: a band inside another's revealed range keeps its clip.
        const float clipTop            = TreeRowTopDip(contentTopDip, rows, sample.from, scrollDip) + geometry.offsetDip[band];
        geometry.clipTopDip[band + 1u] = band == 0u ? clipTop : (std::max)(geometry.clipTopDip[band], clipTop);
        if (sample.kind != Detail::LayoutBandKind::Ghost || ! glide.ghost.bitmap)
            continue;
        geometry.ghostSegment      = band + 1u;
        geometry.ghostClipTop      = geometry.clipTopDip[band + 1u];
        geometry.ghostRowsBelowTop = TreeRowTopDip(contentTopDip, rows, sample.key, scrollDip) + geometry.offsetDip[band + 1u];
        const D2D1_RECT_F& shot    = glide.ghost.rectDip;
        const float top            = geometry.ghostRowsBelowTop + glide.ghostDeltaDip;
        geometry.ghostDest         = Detail::LayoutRect{shot.left, top, shot.right, top + (shot.bottom - shot.top)};
    }
    return geometry;
}

struct TreeResolvedRowVisuals final
{
    D2D1_COLOR_F fill      = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F text      = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F icon      = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F expander  = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F badgeFill = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F badgeText = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F focus     = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    bool showFocus         = false;
    bool usesRainbow       = false;
};

[[nodiscard]] float ResolveDensityScaledTreeMetricDip(float baseDip, float minimumDip, Density density) noexcept
{
    const float scale = density == Density::Compact ? 0.82f : 1.0f;
    return (std::max)(minimumDip, baseDip * scale);
}

// `selected` paints the selection; `current` (the focused item) owns the focus ring. They are the same row unless the tree
// has a multi-selection, where every selected row takes the selection colors and only the current one shows focus.
[[nodiscard]] TreeResolvedRowVisuals ResolveTreeRowVisuals(const ThemePalette& theme,
                                                           std::wstring_view rainbowSeed,
                                                           AdornmentTone badgeTone,
                                                           bool selected,
                                                           bool current,
                                                           bool focused,
                                                           bool keyboardFocused,
                                                           bool hovered,
                                                           bool neutralDecorations = false) noexcept
{
    TreeResolvedRowVisuals visuals{};
    visuals.text = theme.text;

    const bool allowRainbow = theme.rainbowMode && ! theme.highContrast && ! rainbowSeed.empty() && (selected || hovered);
    if (allowRainbow)
    {
        visuals.usesRainbow            = true;
        const D2D1_COLOR_F rainbowFill = RainbowTint(rainbowSeed, theme.dark);
        if (selected)
        {
            visuals.fill = focused ? rainbowFill : BlendColor(theme.surfaceBackground, rainbowFill, theme.dark ? 0.58f : 0.44f);
        }
        else
        {
            visuals.fill = BlendColor(theme.surfaceBackground, rainbowFill, theme.dark ? 0.28f : 0.18f);
        }
        visuals.text = ChooseContrastingTextColor(visuals.fill);
    }
    else if (selected)
    {
        visuals.fill = focused ? theme.selectionFill : theme.selectionInactiveFill;
        visuals.text = focused ? theme.selectionText : ResolveInactiveSelectionTextColor(theme, theme.text, theme.surfaceBackground);
    }
    else if (hovered)
    {
        visuals.fill = theme.hoverFill;
    }

    visuals.icon                          = ResolveListIconColor(theme, visuals.text, selected);
    visuals.expander                      = visuals.text;
    const TreeBadgeVisualStyle badgeStyle = ResolveTreeBadgeVisualStyle(theme, badgeTone);
    visuals.badgeFill                     = badgeStyle.fill;
    visuals.badgeText                     = badgeStyle.text;
    if (neutralDecorations && ! theme.highContrast)
    {
        visuals.icon      = selected ? visuals.text : theme.subduedText;
        visuals.badgeFill = theme.buttonFill;
        visuals.badgeText = theme.subduedText;
    }
    const RowFocusVisuals focus = ResolveRowFocusVisuals(theme, visuals.fill, selected, current, focused, keyboardFocused);
    visuals.focus               = focus.color;
    visuals.showFocus           = focus.shown;
    return visuals;
}

[[nodiscard]] D2D1_COLOR_F WithAlpha(const D2D1_COLOR_F& color, float alpha) noexcept
{
    D2D1_COLOR_F result = color;
    result.a *= std::clamp(alpha, 0.0f, 1.0f);
    return result;
}

// W5.4: the fill a row draws while its hover fill moves (`hoverFill` from 0, no fill, to 1, the hover fill), noted for the
// paint's transition brushes; its resolved fill otherwise. Only the fill moves: a selected row shows its selection, a rainbow
// row's hover lands at once (its text follows it), and the focus ring of a row that is not selected keeps its own colour.
[[nodiscard]] D2D1_COLOR_F ShownTreeRowFill(
    const ThemePalette& theme, const TreeResolvedRowVisuals& visuals, bool selected, bool hovered, float hoverFill) noexcept
{
    if (selected || visuals.usesRainbow || hoverFill == (hovered ? 1.0f : 0.0f))
        return visuals.fill;
    return Detail::MixMotionColor(Detail::ShownColor(theme.hoverFill, false), theme.hoverFill, hoverFill);
}

// W5.4: a selection look lands at once (no fade), beyond any state change of a Tree that moves nothing (reduced motion, before
// the first paint, no host, disabled or hidden), in High Contrast (Detail::ColorsNeverMix) and in rainbow mode (the row's fill and
// text come from its own tint, as for its hover, which lands at once there). A look in flight when one of them arrives is drawn
// at its target from the next frame.
[[nodiscard]] bool TreeSelectionLooksLand(const ThemePalette& theme) noexcept
{
    return Detail::ColorChangesLand(theme) || theme.rainbowMode;
}

// W5.4: a row's look while its selection moves (`selection` from 0, its unselected look, to 1, its selected look). Every colour
// the selection changes moves with the one progress: the fill, the text, the icon, the expander, the badge, and the focus
// ring's colour. The unselected end is the row's look with its hover fill where that fill stands (`unselectedFill`), so a
// hovered row that is clicked moves from its hover fill to its selection. The pairs keep the space of their ends at rest.
// Each colour strictly in between is noted for the paint's transition brushes; at 0 and at 1 the ends are returned exactly.
[[nodiscard]] TreeResolvedRowVisuals MixTreeRowVisuals(const TreeResolvedRowVisuals& unselected,
                                                       const D2D1_COLOR_F& unselectedFill,
                                                       const TreeResolvedRowVisuals& selected,
                                                       float selection) noexcept
{
    TreeResolvedRowVisuals mixed = selected;
    mixed.fill                   = Detail::MixMotionColor(unselectedFill, selected.fill, selection, unselected.fill, selected.fill);
    mixed.text                   = Detail::MixMotionColor(unselected.text, selected.text, selection);
    mixed.icon                   = Detail::MixMotionColor(unselected.icon, selected.icon, selection);
    mixed.expander               = Detail::MixMotionColor(unselected.expander, selected.expander, selection);
    mixed.badgeFill              = Detail::MixMotionColor(unselected.badgeFill, selected.badgeFill, selection);
    mixed.badgeText              = Detail::MixMotionColor(unselected.badgeText, selected.badgeText, selection);
    mixed.focus =
        Detail::MixMotionColor(Detail::ShownColor(unselected.focus, unselected.showFocus), Detail::ShownColor(selected.focus, selected.showFocus), selection);
    mixed.showFocus   = unselected.showFocus || selected.showFocus;
    mixed.usesRainbow = false;
    return mixed;
}

// One row read from the model for input, selection, lookup or expansion work. Paint reads its rows itself, uncounted.
void ReadTreeItem(const ITreeModel& model, size_t visibleIndex, TreeItemData& item)
{
    ++Detail::Work().lists.treeItemReads;
    model.GetVisibleItem(visibleIndex, item);
}

// Set while a tree asks a model it has not classified yet: ITreeModel's default lookup marks the probe reached.
thread_local const ITreeModel* t_lookupProbe = nullptr;
thread_local bool t_lookupProbeReached       = false;

#if DXUI_ENABLE_DIAGNOSTICS
std::atomic<uint8_t> g_debugIdLookup{static_cast<uint8_t>(Tree::DebugIdLookup::Index)};
std::atomic<size_t> g_debugIdLookupMismatches{0u};
#endif

// Whether two selections hold the same items, whatever their order: a model that only moved rows changes no selection.
[[nodiscard]] bool SameSelectedItems(std::span<const uint64_t> first, std::span<const uint64_t> second)
{
    if (first.size() != second.size())
    {
        return false;
    }
    if (std::ranges::equal(first, second))
    {
        return true;
    }

    std::vector<uint64_t> sortedFirst(first.begin(), first.end());
    std::vector<uint64_t> sortedSecond(second.begin(), second.end());
    std::ranges::sort(sortedFirst);
    std::ranges::sort(sortedSecond);
    return sortedFirst == sortedSecond;
}

void DrawTreeRow(ControlHost& host,
                 const ThemePalette& theme,
                 const TreeItemLayoutMetrics& layout,
                 const TreeItemData& item,
                 bool selected,
                 bool current,
                 bool hovered,
                 float hoverFill,
                 float selection,
                 bool focused,
                 bool keyboardFocused,
                 float expanderProgress,
                 float alpha,
                 FlowDirection flowDirection,
                 const std::optional<Tree::TypographyOverride>& typographyOverride,
                 bool neutralDecorations,
                 const TreeItemLayoutMetrics* nominal) noexcept
{
    // With `nominal` (the same item's metrics at a row top of 0), each text box is drawn at its place in `layout` with its size
    // in `nominal`: the row's resting size, not bottom - top of two moved positions (Tree::Paint, stable layout box).
    const auto origin  = [](const D2D1_RECT_F& rect) noexcept { return D2D1::Point2F(rect.left, rect.top); };
    const auto boxSize = [](const D2D1_RECT_F& rect) noexcept { return D2D1::SizeF(rect.right - rect.left, rect.bottom - rect.top); };
    // A row fading in or out draws its faded colors through the host's transition brushes (W2.8).
    const TransitionBrushScope transition(host, alpha < 1.0f);
    TreeResolvedRowVisuals rowVisuals =
        ResolveTreeRowVisuals(theme, item.text, item.badgeTone, selected, current, focused, keyboardFocused, hovered, neutralDecorations);
    D2D1_COLOR_F shownFill = ShownTreeRowFill(theme, rowVisuals, selected, hovered, hoverFill);
    if (selection != (selected ? 1.0f : 0.0f))
    {
        // W5.4: the selection moves: every colour it changes moves with it, from the unselected look to the selected one.
        const TreeResolvedRowVisuals unselectedLook =
            ResolveTreeRowVisuals(theme, item.text, item.badgeTone, false, current, focused, keyboardFocused, hovered, neutralDecorations);
        const TreeResolvedRowVisuals selectedLook =
            ResolveTreeRowVisuals(theme, item.text, item.badgeTone, true, current, focused, keyboardFocused, hovered, neutralDecorations);
        rowVisuals = MixTreeRowVisuals(unselectedLook, ShownTreeRowFill(theme, unselectedLook, false, hovered, hoverFill), selectedLook, selection);
        shownFill  = rowVisuals.fill;
    }
    const D2D1_COLOR_F fill        = WithAlpha(shownFill, alpha);
    const D2D1_COLOR_F textColor   = WithAlpha(rowVisuals.text, alpha);
    const D2D1_COLOR_F transparent = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);

    if (fill.a > 0.0f)
    {
        DrawRoundedRect(host, layout.rowRect, fill, transparent, 4.0f);
    }
    if (rowVisuals.showFocus)
    {
        const D2D1_ROUNDED_RECT focusRect = D2D1::RoundedRect(InflateRect(layout.rowRect, -1.5f, -1.5f), 4.0f, 4.0f);
        if (auto* dc = host.GetDeviceContext())
        {
            if (auto* brush = host.GetSolidBrush(WithAlpha(rowVisuals.focus, alpha)))
            {
                dc->DrawRoundedRectangle(&focusRect, brush, 1.0f);
            }
        }
    }

    if (layout.hasExpander)
    {
        const ChevronDirection collapsed = flowDirection == FlowDirection::RightToLeft ? ChevronDirection::Left : ChevronDirection::Right;
        if (nominal)
            DrawDisclosureChevron(
                host, layout.expanderRect, boxSize(nominal->expanderRect), expanderProgress, WithAlpha(rowVisuals.expander, alpha), collapsed);
        else
            DrawDisclosureChevron(host, layout.expanderRect, expanderProgress, WithAlpha(rowVisuals.expander, alpha), collapsed);
    }

    if (layout.hasIcon)
    {
        const D2D1_COLOR_F iconColor = WithAlpha(rowVisuals.icon, alpha);
        if (nominal)
            DrawCenteredTextBox(host,
                                item.iconText,
                                origin(layout.iconRect),
                                boxSize(nominal->iconRect),
                                ResolveIconTextFontRole(item.iconText),
                                iconColor,
                                DWRITE_TEXT_ALIGNMENT_CENTER,
                                DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                                false,
                                flowDirection);
        else
            DrawCenteredText(host,
                             item.iconText,
                             layout.iconRect,
                             ResolveIconTextFontRole(item.iconText),
                             iconColor,
                             DWRITE_TEXT_ALIGNMENT_CENTER,
                             DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                             false,
                             flowDirection);
    }

    if (layout.hasBadge)
    {
        if (item.badgeIsDot)
            DrawRoundedRect(host, layout.badgeRect, WithAlpha(rowVisuals.text, alpha), transparent, 4.0f);
        else
        {
            DrawRoundedRect(host, layout.badgeRect, WithAlpha(rowVisuals.badgeFill, alpha), transparent, 9.0f);
            if (nominal)
                DrawCenteredTextBox(host,
                                    item.badgeText,
                                    origin(layout.badgeRect),
                                    boxSize(nominal->badgeRect),
                                    FontRole::Small,
                                    WithAlpha(rowVisuals.badgeText, alpha),
                                    DWRITE_TEXT_ALIGNMENT_CENTER,
                                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                                    false,
                                    flowDirection);
            else
                DrawCenteredText(host,
                                 item.badgeText,
                                 layout.badgeRect,
                                 FontRole::Small,
                                 WithAlpha(rowVisuals.badgeText, alpha),
                                 DWRITE_TEXT_ALIGNMENT_CENTER,
                                 DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                                 false,
                                 flowDirection);
        }
    }

    if (typographyOverride)
    {
        auto* const dc     = host.GetDeviceContext();
        auto* const format = host.GetTextFormat(FontRole::Body,
                                                typographyOverride->fontSizeDip,
                                                current ? typographyOverride->currentFontWeight : typographyOverride->fontWeight,
                                                DWRITE_TEXT_ALIGNMENT_LEADING,
                                                DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                                                false,
                                                ResolveReadingDirection(flowDirection));
        if (dc && format)
        {
            if (auto* brush = host.GetSolidBrush(textColor))
            {
                if (nominal)
                    DrawHostText(host, dc, item.text, format, origin(layout.textRect), boxSize(nominal->textRect), brush, kTextDrawOptions);
                else
                    DrawHostText(host, dc, item.text, format, layout.textRect, brush, kTextDrawOptions);
            }
        }
    }
    else if (nominal)
    {
        DrawCenteredTextBox(host,
                            item.text,
                            origin(layout.textRect),
                            boxSize(nominal->textRect),
                            FontRole::Body,
                            textColor,
                            DWRITE_TEXT_ALIGNMENT_LEADING,
                            DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                            false,
                            flowDirection);
    }
    else
    {
        DrawCenteredText(host,
                         item.text,
                         layout.textRect,
                         FontRole::Body,
                         textColor,
                         DWRITE_TEXT_ALIGNMENT_LEADING,
                         DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                         false,
                         flowDirection);
    }
}

// W10.3: the text a failed row draws: the application's failed-state text, else the default.
template <typename RowState> [[nodiscard]] std::wstring_view FailedRowTextOf(const RowState* state) noexcept
{
    return state && ! state->failedStateText.empty() ? std::wstring_view(state->failedStateText) : kDefaultFailedStateText;
}

// W10.3: a row the model has not got (Pending) or could not get (Failed). Its structure is drawn as DrawTreeRow draws it (the
// fill of its selection, hover and focus, its focus ring and its chevron); in its text rectangle, vertically centred, one pill
// 8 DIP high and 60 % of the rectangle wide (at most 160 DIP), from the leading edge, when showBar. The Grid's placeholder
// style: a tint of the row's fill, or an outline in High Contrast. No content of the row. A failed row draws no pill but its
// failed-state text `failedText` in the text rectangle, through the layout `failedLayout` keeps (none: nothing is drawn).
void DrawTreePlaceholderRow(ControlHost& host,
                            const ThemePalette& theme,
                            const TreeItemLayoutMetrics& layout,
                            bool selected,
                            bool current,
                            bool hovered,
                            float hoverFill,
                            float selection,
                            bool focused,
                            bool keyboardFocused,
                            float expanderProgress,
                            float alpha,
                            FlowDirection flowDirection,
                            bool neutralDecorations,
                            bool failed,
                            bool showBar,
                            float barOpacity,
                            std::unique_ptr<Detail::FailedRowText, Detail::FailedRowTextDeleter>* failedLayout,
                            std::wstring_view failedText) noexcept
{
    const TransitionBrushScope transition(host, alpha < 1.0f);
    const auto resolve = [&](bool selectedLook) noexcept
    {
        return ResolveTreeRowVisuals(
            theme, std::wstring_view{}, AdornmentTone::Accent, selectedLook, current, focused, keyboardFocused, hovered, neutralDecorations);
    };
    // W5.4: a moving hover moves the drawn fill alone; the failed text and the pill keep the colours of the row's resting look.
    // A moving selection moves every colour it changes, the failed text and the pill included, from the unselected look (its
    // hover fill where it stands) to the selected one.
    const bool selectionMoves               = selection != (selected ? 1.0f : 0.0f);
    const TreeResolvedRowVisuals unselected = selectionMoves ? resolve(false) : TreeResolvedRowVisuals{};
    const TreeResolvedRowVisuals chosen     = selectionMoves ? resolve(true) : resolve(selected);
    const TreeResolvedRowVisuals rowVisuals =
        selectionMoves ? MixTreeRowVisuals(unselected, ShownTreeRowFill(theme, unselected, false, hovered, hoverFill), chosen, selection) : chosen;
    const D2D1_COLOR_F fill        = WithAlpha(selectionMoves ? rowVisuals.fill : ShownTreeRowFill(theme, rowVisuals, selected, hovered, hoverFill), alpha);
    const D2D1_COLOR_F transparent = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    // A colour resolved from a resting look (`look`, selected or not), moved by the selection when it moves.
    const auto selectionColor = [&](auto&& colorOf) noexcept
    {
        if (! selectionMoves)
            return colorOf(chosen, selected);
        return Detail::MixMotionColor(colorOf(unselected, false), colorOf(chosen, true), selection);
    };
    if (fill.a > 0.0f)
        DrawRoundedRect(host, layout.rowRect, fill, transparent, 4.0f);
    if (rowVisuals.showFocus)
    {
        const D2D1_ROUNDED_RECT focusRect = D2D1::RoundedRect(InflateRect(layout.rowRect, -1.5f, -1.5f), 4.0f, 4.0f);
        if (auto* dc = host.GetDeviceContext())
            if (auto* brush = host.GetSolidBrush(WithAlpha(rowVisuals.focus, alpha)))
                dc->DrawRoundedRectangle(&focusRect, brush, 1.0f);
    }
    if (layout.hasExpander)
    {
        const ChevronDirection collapsed = flowDirection == FlowDirection::RightToLeft ? ChevronDirection::Left : ChevronDirection::Right;
        DrawDisclosureChevron(host, layout.expanderRect, expanderProgress, WithAlpha(rowVisuals.expander, alpha), collapsed);
    }
    if (failed)
    {
        if (failedLayout)
        {
            const D2D1_COLOR_F failedColor = selectionColor([&](const TreeResolvedRowVisuals& look, bool lookSelected) noexcept
            {
                const D2D1_COLOR_F painted = CompositeOverBackground(look.fill, theme.surfaceBackground);
                return ResolveFailedRowTextColor(theme, painted, look.text, lookSelected);
            });
            DrawFailedRowText(host, *failedLayout, failedText, FontRole::Body, layout.textRect, WithAlpha(failedColor, alpha), flowDirection);
        }
        return;
    }
    if (! showBar)
        return;
    ++Detail::Work().lists.treePlaceholderRows;
    const auto styleOf = [&](const TreeResolvedRowVisuals& look, bool lookSelected) noexcept
    {
        const D2D1_COLOR_F opaqueFill = look.fill.a >= 1.0f ? look.fill : theme.surfaceBackground;
        return ResolveGridPlaceholderVisualStyle(theme, opaqueFill, look.text, lookSelected, failed);
    };
    GridPlaceholderVisualStyle style;
    style.fill            = selectionColor([&](const TreeResolvedRowVisuals& look, bool lookSelected) noexcept { return styleOf(look, lookSelected).fill; });
    style.outline         = selectionColor([&](const TreeResolvedRowVisuals& look, bool lookSelected) noexcept { return styleOf(look, lookSelected).outline; });
    const float textWidth = layout.textRect.right - layout.textRect.left;
    const float barWidth  = (std::min)(160.0f, textWidth * 0.6f);
    if (barWidth <= 0.0f)
        return;
    const float centre     = (layout.textRect.top + layout.textRect.bottom) * 0.5f;
    const bool rightToLeft = flowDirection == FlowDirection::RightToLeft;
    const float left       = rightToLeft ? layout.textRect.right - barWidth : layout.textRect.left;
    const D2D1_RECT_F bar  = D2D1::RectF(left, centre - 4.0f, left + barWidth, centre + 4.0f);
    DrawRoundedRect(host, bar, WithAlpha(style.fill, alpha * barOpacity), WithAlpha(style.outline, alpha * barOpacity), 4.0f);
}

// W10.3: the content of a row that is not Ready is never used: right after the model's GetVisibleItem, the Tree keeps its
// identity and structure (id, parentId, depth, hasChildren, expanded) and drops the rest.
void DropTreeRowContent(TreeItemData& item) noexcept
{
    item.text.clear();
    item.iconText.clear();
    item.badgeText.clear();
    item.tooltipText.clear();
    item.badgeTone  = AdornmentTone::Accent;
    item.badgeIsDot = false;
}

} // namespace

namespace Detail
{
void SetTreeNominalTextBoxForTest(bool enabled) noexcept
{
    g_treeNominalTextBox = enabled;
}
} // namespace Detail

std::optional<size_t> ITreeModel::FindVisibleItemById(uint64_t itemId) const noexcept
{
    // A tree classifying this model learns that it keeps the default lookup (Tree::LookupVisibleIndex).
    if (t_lookupProbe == this)
        t_lookupProbeReached = true;
    TreeItemData itemData;
    for (size_t visibleIndex = 0u; visibleIndex < GetVisibleItemCount(); ++visibleIndex)
    {
        if (! TryControlCallback([&] { ReadTreeItem(*this, visibleIndex, itemData); }))
        {
            return std::nullopt;
        }
        if (itemData.id == itemId)
        {
            return visibleIndex;
        }
    }

    return std::nullopt;
}

void ITreeDelegate::OnTreeSelectionChanged(uint64_t /*itemId*/)
{
}

void ITreeDelegate::OnTreeFocusedItemChanged(Tree& /*sender*/, std::optional<uint64_t> /*itemId*/)
{
}

void ITreeDelegate::OnTreeItemInvoked(uint64_t /*itemId*/)
{
}

void ITreeDelegate::OnTreeToggleExpanded(uint64_t /*itemId*/, bool /*expanded*/)
{
}

void ITreeDelegate::OnTreeContextMenu(uint64_t /*itemId*/, POINT /*screenPoint*/)
{
}

void ITreeDelegate::OnTreeReorder(const TreeDrop& /*drop*/)
{
}

void ITreeDelegate::OnTreeSelectionSetChanged(std::span<const uint64_t> /*selectedItemIds*/)
{
}

void Tree::SetReorderEnabled(bool enabled) noexcept
{
    // Read by the next press. Disabling mid-drag ends it like a cancel: no capture stays behind and the indicator is
    // repainted away.
    Assign(_reorderEnabled,
           enabled,
           Affects::None,
           [this, enabled]() noexcept
    {
        if (! enabled && HasReorderArmed())
        {
            CancelRowPointerGesture(GetHost());
            const auto lifetime = GetLifetimeToken();
            if (! lifetime.expired())
                RequestInvalidate();
        }
    });
}

void Tree::CancelRowPointerGesture(ControlHost* host) noexcept
{
    const bool releaseCapture = _rowGesture != RowPointerGestureKind::None;
    ClearReorderDrag();
    _singleClickInvokeItemId.reset();
    _rowGesture = RowPointerGestureKind::None;
    // From a setter, a key or a model change too (no pointer event): whichever capture holds the gesture, a touch or pen
    // contact's slot or the host's (W5.8).
    if (releaseCapture && host)
    {
        ControlCaptureAccess::ReleaseCaptureOf(*host, *this);
    }
}

void Tree::ClearReorderDrag() noexcept
{
    if (HasReorderArmed())
    {
        _rowGesture = RowPointerGestureKind::None;
    }
    _reorderCollapsesSelection = false;
    _reorderSourceId           = 0u;
    _reorderSourceIndex        = 0u;
    _reorderSubtreeEnd         = 0u;
    _reorderDropIndex          = 0u;
    _reorderDrop.reset();
}

bool Tree::ResolveReorderSource() noexcept
{
    const Failure::Scope outerFailureScope;
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model      = _model;
    const std::optional<size_t> source = model ? LookupVisibleIndex(_reorderSourceId) : std::nullopt;
    if (! guard.IsCurrent())
        return false;
    if (! source.has_value())
    {
        return false;
    }
    // Visible rows are in pre-order, so the row's visible descendants are the run after it that is nested deeper.
    TreeItemData item;
    if (! TryControlCallback([&] { ReadTreeItem(*model, source.value(), item); }))
        return false;
    if (! guard.IsCurrent())
        return false;
    const uint32_t sourceDepth = item.depth;
    const size_t count         = model->GetVisibleItemCount();
    if (! guard.IsCurrent())
        return false;
    size_t end = source.value() + 1u;
    for (; end < count; ++end)
    {
        if (! TryControlCallback([&] { ReadTreeItem(*model, end, item); }))
            return false;
        if (! guard.IsCurrent())
            return false;
        if (item.depth <= sourceDepth)
        {
            break;
        }
    }
    _reorderSourceIndex = source.value();
    _reorderSubtreeEnd  = end;
    return true;
}

std::optional<TreeDrop> Tree::ResolveReorderDrop(D2D1_POINT_2F point, size_t& targetIndex) const noexcept
{
    const Failure::Scope outerFailureScope;
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model = _model;
    if (! model || ! HasReorderArmed())
    {
        return std::nullopt;
    }
    const std::optional<size_t> index = FindVisibleItemAtPoint(point);
    if (! index.has_value())
    {
        return std::nullopt;
    }
    if (index.value() > _reorderSourceIndex && index.value() < _reorderSubtreeEnd)
    {
        return std::nullopt; // Into its own subtree: the row would become its own ancestor.
    }
    TreeItemData target;
    if (! TryControlCallback([&] { ReadTreeItem(*model, index.value(), target); }))
        return std::nullopt;
    if (! guard.IsCurrent())
        return std::nullopt;
    if (target.id == _reorderSourceId || (_multiSelect && _selection.IsSelected(target.id)))
    {
        return std::nullopt;
    }
    if (_multiSelect)
    {
        // A drag carries the entire selection. No selected ancestor may be moved beneath one of its descendants.
        std::optional<uint64_t> ancestor = target.parentId;
        const size_t itemCount           = model->GetVisibleItemCount();
        if (! guard.IsCurrent())
            return std::nullopt;
        for (size_t depth = 0u; ancestor && depth < itemCount; ++depth)
        {
            if (_selection.IsSelected(*ancestor))
            {
                return std::nullopt;
            }
            const std::optional<size_t> ancestorIndex = LookupVisibleIndex(*ancestor);
            if (! guard.IsCurrent())
                return std::nullopt;
            if (! ancestorIndex || *ancestorIndex >= itemCount)
            {
                break;
            }
            TreeItemData ancestorItem;
            if (! TryControlCallback([&] { ReadTreeItem(*model, *ancestorIndex, ancestorItem); }))
                return std::nullopt;
            if (! guard.IsCurrent())
                return std::nullopt;
            ancestor = ancestorItem.parentId;
        }
        if (ancestor)
        {
            return std::nullopt; // A cyclic or incomplete ancestry cannot establish a safe drop.
        }
    }
    const std::optional<D2D1_RECT_F> rect = GetVisibleItemHitRect(index.value());
    if (! guard.IsCurrent())
        return std::nullopt;
    if (! rect.has_value() || rect->bottom <= rect->top)
    {
        return std::nullopt;
    }
    const float span  = rect->bottom - rect->top;
    const float along = (point.y - rect->top) / span;
    TreeDrop drop;
    drop.sourceId = _reorderSourceId;
    drop.targetId = target.id;
    if (target.hasChildren && along > 0.25f && along < 0.75f)
    {
        drop.place = TreeDropPlace::Inside;
    }
    else if (along < 0.5f)
    {
        drop.place = TreeDropPlace::Before;
    }
    else
    {
        drop.place = TreeDropPlace::After;
    }
    targetIndex = index.value();
    return drop;
}

void Tree::UpdateReorderDrop(ControlHost& host, D2D1_POINT_2F point) noexcept
{
    const Failure::Scope outerFailureScope;
    _reorderPointer = point;
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    size_t targetIndex                 = 0u;
    const std::optional<TreeDrop> drop = ResolveReorderDrop(point, targetIndex);
    if (! guard.IsCurrent())
        return;
    const bool unchanged =
        drop.has_value() == _reorderDrop.has_value() &&
        (! drop.has_value() || (drop->targetId == _reorderDrop->targetId && drop->place == _reorderDrop->place && targetIndex == _reorderDropIndex));
    if (unchanged)
    {
        return; // Moving within one drop zone repaints nothing.
    }
    _reorderDrop      = drop;
    _reorderDropIndex = targetIndex;
    Invalidate(host);
}

Tree::Tree()
{
    ControlModelQueryAccess::SetAccessibilityKind(*this, Detail::AccessibilityControlKind::Tree);
    SetFocusable(true);
}

void Tree::SetAppearance(const TreeAppearance& appearance) noexcept
{
    Assign(_appearance, appearance, Affects::Paint, [this]() noexcept { InvalidateTreeTextMeasurementCaches(); });
}

const TreeAppearance& Tree::GetAppearance() const noexcept
{
    return _appearance;
}

void Tree::InvalidateTreeTextMeasurementCaches() const noexcept
{
    _badgeWidthCache.clear();
    _tooltipOverflowCache.valid = false;
    _tooltipOverflowCache.text.clear();
    _tooltipOverflowCache.tooltipText.clear();
    _tooltipOverflowCache.resolvedTooltipText.clear();
}

// The Tree's motion (W5.4): the scrollbar's track and thumb hot strengths under spring.micro (a field at rest shows
// _verticalScrollbarHotRest instead), and the expander chevrons that turn, each a progress from collapsed (0) to expanded (1)
// under spring.control in one of kChevronSlots slots, with the item it turns for. Only a turning chevron holds a slot (a slot
// at rest is free); a turn that finds every slot busy lands the chevron nearest its landing and takes its slot, so the block
// never grows and a frame allocates nothing. The rows' hover fills move the same way, each a progress from no fill (0) to the
// hover fill (1) under spring.micro in one of kHoverSlots slots with its item. The block is released once every field rests.
struct Tree::Motion final
{
    static constexpr size_t kChevronSlots = 4u;
    // Four hover fills: a fill fades for about 220 ms, so a pointer that enters a new row every few frames leaves the row it
    // entered and about three rows still fading out; a faster sweep lands the fill nearest its landing (the faintest) first.
    static constexpr size_t kHoverSlots = 4u;

    Detail::AnimatedFloat verticalTrackHot{0.0f, Detail::MotionToken::SpringMicro};
    Detail::AnimatedFloat verticalThumbHot{0.0f, Detail::MotionToken::SpringMicro};
    std::array<Detail::AnimatedFloat, kChevronSlots> chevron{};
    std::array<uint64_t, kChevronSlots> chevronItem{};
    // Whether the last paint drew the row of a slot's turning chevron (W3.4, as the fills and the looks below).
    std::array<bool, kChevronSlots> chevronPainted{};
    std::array<Detail::AnimatedFloat, kHoverSlots> hover{};
    std::array<uint64_t, kHoverSlots> hoverItem{};
    // The visible row a fill was last laid on (at its start, then by each paint that draws it), which its frames repaint, and
    // whether the last paint drew it (W3.4: a fill the last paint did not draw asks for no frames).
    std::array<size_t, kHoverSlots> hoverRow{};
    std::array<bool, kHoverSlots> hoverPainted{};
    // The rows' selection looks, each a progress from the unselected look (0) to the selected look (1) under spring.micro in one
    // of kSelectionSlots slots with its item, with the row the last paint laid it on and whether it drew it, as the hover fills.
    // Their own slots, not the hover's: a hovered row that is clicked moves both at once, each from where it shows. Four, as the
    // hover's: a held arrow key moves the selection one row per repeat, about every 33 ms, and a look moves for about 220 ms.
    static constexpr size_t kSelectionSlots = 4u;
    std::array<Detail::AnimatedFloat, kSelectionSlots> selection{};
    std::array<uint64_t, kSelectionSlots> selectionItem{};
    std::array<size_t, kSelectionSlots> selectionRow{};
    std::array<bool, kSelectionSlots> selectionPainted{};

    // When the last of the turning chevrons, moving hover fills and selection looks the last paint did not draw settles, in
    // whole milliseconds of the animation clock; 0 for none.
    [[nodiscard]] uint64_t UnseenSettleMs() const noexcept
    {
        uint64_t settleMs = 0u;
        for (size_t slot = 0u; slot < kChevronSlots; ++slot)
            if (! chevron[slot].IsAtRest() && ! chevronPainted[slot])
                settleMs = (std::max)(settleMs, (chevron[slot].SettleUs() + 999u) / 1'000u);
        for (size_t slot = 0u; slot < kHoverSlots; ++slot)
            if (! hover[slot].IsAtRest() && ! hoverPainted[slot])
                settleMs = (std::max)(settleMs, (hover[slot].SettleUs() + 999u) / 1'000u);
        for (size_t slot = 0u; slot < kSelectionSlots; ++slot)
            if (! selection[slot].IsAtRest() && ! selectionPainted[slot])
                settleMs = (std::max)(settleMs, (selection[slot].SettleUs() + 999u) / 1'000u);
        return settleMs;
    }

    // Every field: landings, the release at rest.
    template <typename Function> decltype(auto) Apply(Function&& function)
    {
        return function(verticalTrackHot,
                        verticalThumbHot,
                        chevron[0],
                        chevron[1],
                        chevron[2],
                        chevron[3],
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
        return function(verticalTrackHot,
                        verticalThumbHot,
                        chevron[0],
                        chevron[1],
                        chevron[2],
                        chevron[3],
                        hover[0],
                        hover[1],
                        hover[2],
                        hover[3],
                        selection[0],
                        selection[1],
                        selection[2],
                        selection[3]);
    }
    static_assert(kChevronSlots == 4u && kHoverSlots == 4u && kSelectionSlots == 4u,
                  "Apply passes four chevron slots, four hover slots and four selection slots");
    // The scrollbar's fields alone: they advance and ask their wake through the motion core. The chevrons, the hover fills and
    // the selection looks do not (W3.4: one the last paint did not draw keeps no frames), Tree::Tick advances them.
    template <typename Function> decltype(auto) ApplyScrollbar(Function&& function)
    {
        return function(verticalTrackHot, verticalThumbHot);
    }
    template <typename Function> decltype(auto) ApplyScrollbar(Function&& function) const
    {
        return function(verticalTrackHot, verticalThumbHot);
    }
    // The slot of the chevron turning for `itemId`, if any.
    [[nodiscard]] const Detail::AnimatedFloat* TurningChevron(uint64_t itemId) const noexcept
    {
        for (size_t slot = 0u; slot < kChevronSlots; ++slot)
            if (! chevron[slot].IsAtRest() && chevronItem[slot] == itemId)
                return &chevron[slot];
        return nullptr;
    }
};

void Tree::MotionDeleter::operator()(Motion* motion) const noexcept
{
    delete motion;
}

// W5.5: the rows' glide after a reorder drop, the Grid's rows' glide (Grid::RowGlide) applied to a drop. Every whole paint of a
// reorder drag records the Ready rows it draws (item id, top at rest, whether the row is of the dragged subtree), sorted by id, at
// most kRows; the drop adds the offset a glide in flight draws each at (its frames need not repaint the whole Tree, so they
// record nothing). That is "before", read from the paints and never from the model (at NotifyDataChanged the model has already
// moved). The drop marks the block just before OnTreeReorder; the first data change published before the Tree's next whole paint
// takes the mark (further ones before that paint join it), and the
// first whole paint after that change looks each Ready row it draws up in the record: a row drawn elsewhere before starts at
// its drawn place, and all of them move to their places on one progress from 0 to 1 under spring.spatial, on whole device
// pixels. The dragged rows are drawn last, above the rows they cross. The record is valid only for the geometry it was drawn
// under (the key); the glide lands when the geometry changes. Only the drawing moves: hit testing, selection, focus, keys, the
// scroll offset and UI Automation use the rows at rest. Nothing is pictured: the rows are drawn live.
struct Tree::ReorderGlide final
{
    static constexpr size_t kRows = 128u; // as the Grid's rows' record (Grid::RowGlide::kRows)

    struct Place final
    {
        uint64_t id  = 0u;
        float top    = 0.0f;  // a row's top (in `drawn`: at rest until the drop, then as drawn), or its start offset (in `moving`)
        bool dragged = false; // a row of the dragged subtree
    };
    // What a row's place depends on besides the data.
    struct Key final
    {
        D2D1_RECT_F bounds{};
        double scrollDip         = 0.0;
        float rowHeightDip       = 0.0f;
        float pixelScale         = 0.0f;
        uint64_t bindingRevision = 0u;
        Density density          = Density::Standard;
        bool rightToLeft         = false;

        [[nodiscard]] bool SamePlaces(const Key& other, bool withScroll) const noexcept
        {
            return bounds.left == other.bounds.left && bounds.top == other.bounds.top && bounds.right == other.bounds.right &&
                   bounds.bottom == other.bounds.bottom && (! withScroll || scrollDip == other.scrollDip) && rowHeightDip == other.rowHeightDip &&
                   pixelScale == other.pixelScale && bindingRevision == other.bindingRevision && density == other.density && rightToLeft == other.rightToLeft;
        }
    };

    // The last whole paint of the drag: its rows, sorted by id, and the geometry they were drawn under.
    std::array<Place, kRows> drawn{};
    size_t drawnCount = 0u;
    bool drawnValid   = false;
    Key drawnKey{};
    // The rows that glide, sorted by id, with their start offsets; the progress; the geometry the glide was started under; the
    // rows' area its frames repaint; the visible rows at rest [draggedFirst, draggedEnd) of the dragged rows, drawn last.
    std::array<Place, kRows> moving{};
    size_t movingCount = 0u;
    Detail::AnimatedFloat progress{1.0f, Detail::MotionToken::SpringSpatial};
    Key glideKey{};
    D2D1_RECT_F rowsRect{};
    uint64_t draggedFirst = 0u;
    uint64_t draggedEnd   = 0u;
    // A drop waits for its data change; a data change waits for its first whole paint.
    bool marked        = false;
    bool changePending = false;

    [[nodiscard]] bool IsGliding() const noexcept
    {
        return movingCount != 0u;
    }
    void Land() noexcept
    {
        movingCount  = 0u;
        draggedFirst = 0u;
        draggedEnd   = 0u;
        progress.Land();
    }
    // Whether the block has nothing left to do: no glide, no mark, no change waiting, and no drag recording into it.
    [[nodiscard]] bool Idle(const Tree& tree) const noexcept
    {
        return ! IsGliding() && ! marked && ! changePending && ! tree.IsReorderDragging();
    }
    [[nodiscard]] static const Place* Lookup(const std::array<Place, kRows>& places, size_t count, uint64_t id) noexcept
    {
        const auto end = places.begin() + static_cast<std::ptrdiff_t>(count);
        const auto at  = std::lower_bound(places.begin(), end, id, [](const Place& place, uint64_t key) noexcept { return place.id < key; });
        return at == end || at->id != id ? nullptr : &*at;
    }
    // At a drop: each recorded row's top at rest becomes the top it is drawn at, a glide in flight included.
    void AddShownOffsets(const ControlHost& host) noexcept
    {
        if (! IsGliding())
            return;
        const float shown = ShownProgress(host);
        for (size_t at = 0u; at < drawnCount; ++at)
            if (const Place* const start = Lookup(moving, movingCount, drawn[at].id))
                drawn[at].top += Offset(start->top, shown, drawnKey.pixelScale);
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
    [[nodiscard]] static Key MakeKey(const Tree& tree, const ControlHost& host) noexcept
    {
        Key key;
        key.bounds          = tree.GetBounds();
        key.scrollDip       = tree._verticalScrollDip;
        key.rowHeightDip    = tree._rowHeightDip;
        key.pixelScale      = PaintExtentAccess::PixelScale(host);
        key.bindingRevision = tree._modelBindingRevision;
        key.density         = tree.GetDensity();
        key.rightToLeft     = tree.IsRightToLeft();
        return key;
    }
};

Tree::Motion& Tree::EnsureMotion() noexcept
{
    // The first motion allocates the block, its fields at rest (allocation failure is fatal).
    static_cast<void>(Detail::EnsureMotionBlock(_motion));
    return *_motion;
}

void Tree::OnEnabledChanged(bool enabled) noexcept
{
    Control::OnEnabledChanged(enabled);
    // Nothing keeps moving on a disabled Tree (W5.4): the scrollbar's hot colour lands, and its block goes at the next tick.
    if (! enabled && _motion)
        _motion->Apply([](auto&... fields) noexcept { Detail::LandAnimated(fields...); });
    if (! enabled)
        LandReorderGlide(); // W5.5: the rows' glide after a reorder drop too (SetEnabled repaints the whole Tree after)
    Detail::ReleaseMotionAtNextTick(*this, _motion);
}

void Tree::PropagateHost(ControlHost* host) noexcept
{
    if (GetHost() != host)
    {
        // W5.4: a motion in flight lands where it goes (no host ticks it there); its block goes at the next tick.
        if (_motion)
            _motion->Apply([](auto&... fields) noexcept { Detail::LandAnimated(fields...); });
        InvalidateTreeTextMeasurementCaches();
        // W5.5: a glide (and its ghost, a picture of the old host's device) does not follow the Tree to another host.
        ClearTreeExpansionAnimation();
        _reorderGlide.reset(); // and the rows' glide after a reorder drop, its record drawn on the old host
        _lastPaintTranslation.reset();
        // W10.3: removed from its host, moved, or torn down with it, the Tree forgets its request locally and calls nothing on its
        // model (only a hidden Tree sends the empty request). Put in a host and painted, it asks again for the rows in view.
        if (_rowState)
        {
            _rowState->want       = {};
            _rowState->episode    = PendingEpisode::None;
            _rowState->pulseDueMs = 0u;
            _rowState->placeholderRowRects.clear();
        }
    }
    Control::PropagateHost(host);
    Detail::ReleaseMotionAtNextTick(*this, _motion);
}

void Tree::OnHidden() noexcept
{
    // W5.5 (round 2b): a hidden control is not ticked, so a glide in flight would hold its picture (a bitmap of the viewport's
    // rows and its device context) until the tree is shown again. It lands now, as at reduced motion: shown again, the rows are
    // at rest. The next paint rebuilds nothing for it.
    ClearTreeExpansionAnimation();
    _reorderGlide.reset(); // the rows' glide after a reorder drop lands the same way (nothing is pictured)
    CancelRowWant();       // W10.3: a hidden Tree wants no rows; shown again, its next paint asks for them
    // W5.4: the scrollbar's hot colour lands too; its block goes at the next tick.
    if (_motion)
        _motion->Apply([](auto&... fields) noexcept { Detail::LandAnimated(fields...); });
    Control::OnHidden();
    Detail::ReleaseMotionAtNextTick(*this, _motion);
}

void Tree::SetEmptyStateText(std::wstring text)
{
    Assign(_emptyStateText, std::move(text), Affects::Paint);
}

std::wstring_view Tree::GetEmptyStateText() const noexcept
{
    return _emptyStateText.empty() ? std::wstring_view(L"No data") : std::wstring_view(_emptyStateText);
}

void Tree::SetModel(ITreeModel* model) noexcept
{
    const Failure::Scope outerFailureScope;
    const auto invalidateGeometry = ControlModelQueryAccess::InvalidateGeometry(*this);
    ++_modelBindingRevision;
    ++_modelRevision;
    const uint64_t revision           = _modelRevision;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    CancelRowPointerGesture(GetHost());
    if (lifetime.expired() || _modelRevision != revision)
        return;
    // Non-owning pointer assignment. Caller responsible for model lifetime.
    _model = model;
    // W10.3: the model's row availability, found once here; nothing asks for it per paint. The old model's want is dropped
    // unsent: the caller may retire that model as soon as this returns. The block exists for a model that is an availability;
    // a pending-state or failed-state text keeps it for a model that is not.
    ITreeRowAvailability* const availability = dynamic_cast<ITreeRowAvailability*>(model);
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
        _rowState->episode       = PendingEpisode::None;
        _rowState->pulseDueMs    = 0u;
        _rowState->placeholderRowRects.clear();
    }
    if (_scrollFeel)
    {
        _scrollFeel->vertical.Snap(_verticalScrollDip);
        // W5.7 re-review L-g: a touch press made on the old model replays no tap on this one at its release; it may still pan.
        if (_scrollFeel->pan.state == Detail::ScrollPan::State::Pending)
            _scrollFeel->pan.state = Detail::ScrollPan::State::PendingWithoutTap;
    }
    _verticalScrollbarHotPart = ScrollbarHotPart::None;
    _dragVerticalThumb        = false;
    _dragThumbOffsetDip       = 0.0f;
    InvalidateTreeTextMeasurementCaches();
    ClearTreeExpansionAnimation();
    LandReorderGlide(); // W5.5: the old model's rows are no "before" for the new one (the whole Tree repaints)
    // W5.4: the hover fills moving for the old model's items land (the whole Tree repaints).
    // A landing asks the host for the tick that frees the motion block, and the application may destroy the Tree there.
    const std::weak_ptr<int> landing = GetLifetimeToken();
    LandHoverFills(nullptr, false);
    if (landing.expired())
        return;
    LandSelectionLooks(); // the selection looks too
    if (landing.expired())
        return;
    // Another model may answer lookups differently: the next lookup learns its kind again.
    ReleaseVisibleIdIndex();
    _modelLookupKind = ModelLookupKind::Unknown;
    static_cast<void>(TryControlCallback([&] { NotifyDataChanged(); }));
}

ModelRowState Tree::GetRowContentState(size_t visibleIndex) const
{
    ITreeRowAvailability* const availability = RowAvailability();
    if (! availability)
        return ModelRowState::Ready;
    ++Detail::Work().lists.treeRowRuns;
    return availability->GetRowRun(visibleIndex, 1u).state;
}

void Tree::SendRowWant(const RowWant& want) const noexcept
{
    // The want replaces every earlier one (count 0: none). The model answers later, never from inside the call.
    _rowState->want = want;
    ++Detail::Work().lists.treeRowRequests;
    _rowState->availability->RequestRows(want.first, want.count, want.generation);
}

void Tree::CancelRowWant() const noexcept
{
    if (! _rowState)
        return;
    _rowState->episode    = PendingEpisode::None;
    _rowState->pulseDueMs = 0u;
    _rowState->placeholderRowRects.clear();
    if (_rowState->availability && _rowState->want.count != 0u)
        SendRowWant(RowWant{0u, 0u, _modelRevision}); // once: the empty want leaves none to cancel
}

bool Tree::NotifyRowStatesChanged(size_t firstVisibleIndex, size_t count, uint64_t generation) noexcept
{
    const Failure::Scope outerFailureScope;
    // Owner thread only: the thread that assigned the model. Another thread changes nothing.
    if (! RowAvailability())
        return false;
    if (_rowState->ownerThreadId != 0u && _rowState->ownerThreadId != GetCurrentThreadId())
    {
        SetLastError(ERROR_INVALID_THREAD_ID);
        Debug::Warning(
            L"DxUi::Tree: refusing NotifyRowStatesChanged from thread {} (the model's thread is {}).", GetCurrentThreadId(), _rowState->ownerThreadId);
        return false;
    }
    if (generation != _modelRevision)
    {
        ++Detail::Work().lists.treeStaleArrivals;
        return false;
    }
    ++Detail::Work().lists.treeRowArrivals;
    ControlHost* const host = GetHost();
    if (count == 0u || ! host)
        return true;
    // As the Grid (InvalidateArrivedRows): the rows' content changed, not their identity. Every arrival marks the Tree's name, so
    // the next publication re-reads its rows' names from the previous generation: the Tree's record holds every visible row of
    // the model, not the viewport's, so a row out of view would otherwise stay published with its old state. Only an arrival
    // that meets the rows in view (laid from the scroll offset, no model call; during a glide, which shows rows away from their
    // places, any arrival) repaints the Tree; one out of view also drops the measurement caches keyed by row text, since a row's
    // text came or went, and repaints nothing. The whole Tree repaints (it has no per-row invalidation), declared by the mark.
    const D2D1_RECT_F contentRect = GetContentRect();
    const VisibleSpan span        = TreeVisibleSpan(TreeRows(_rowHeightDip), _verticalScrollDip, (std::max)(1.0f, contentRect.bottom - contentRect.top));
    const uint64_t first          = firstVisibleIndex;
    const uint64_t end            = count > UINT64_MAX - first ? UINT64_MAX : first + count;
    InvalidateTreeTextMeasurementCaches();
    // A tooltip does not outlive its row's content: the hovered row's tooltip begins its hide when that row is in the notified
    // range (no row read); a row that is ready again shows its tooltip at the next pointer move.
    if (_hoveredVisibleIndex && _hoveredVisibleIndex.value() >= first && _hoveredVisibleIndex.value() < end)
        static_cast<void>(host->BeginTooltipHideDelay());
    NoteAccessibilityRecordChange(*this, AccessibilityRecordAspect::Name);
    if (! HasActiveTreeExpansionAnimation() && ! IsReorderGliding() && (end <= span.beginIndex || first >= span.endIndex))
        return true;
    const AttestedInvalidation declared(host);
    PaintExtentAccess::Invalidate(*host, *this);
    return true;
}

void Tree::SetPendingStateText(std::wstring text)
{
    // Read by the accessibility of pending rows (W10.3); empty means the English default "Loading".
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

void Tree::SetFailedStateText(std::wstring text)
{
    // Read by the accessibility of failed rows (W10.3); empty means the English default "Unavailable".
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

void Tree::SetDelegate(ITreeDelegate* delegate) noexcept
{
    const Failure::Scope outerFailureScope;
    const auto invalidateGeometry = ControlModelQueryAccess::InvalidateGeometry(*this);
    ++_modelBindingRevision;
    ++_modelRevision;
    const uint64_t revision           = _modelRevision;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    CancelRowPointerGesture(GetHost());
    if (lifetime.expired() || _modelRevision != revision)
        return;
    _delegate = delegate;
}

void Tree::SetInvokeOnSingleClick(bool enabled) noexcept
{
    // Read by the next click.
    Assign(_invokeOnSingleClick,
           enabled,
           Affects::None,
           [this, enabled]() noexcept
    {
        if (! enabled)
        {
            if (_rowGesture == RowPointerGestureKind::SingleClickInvoke)
            {
                CancelRowPointerGesture(GetHost());
            }
            else
            {
                _singleClickInvokeItemId.reset();
            }
        }
    });
}

HRESULT Tree::SetTypographyOverride(std::optional<TypographyOverride> typography) noexcept
{
    if (typography &&
        (! std::isfinite(typography->fontSizeDip) || typography->fontSizeDip < 6.0f || typography->fontSizeDip > 96.0f || typography->fontWeight < 100 ||
         typography->fontWeight > 900 || typography->currentFontWeight < 100 || typography->currentFontWeight > 900))
        return E_INVALIDARG;
    if (typography)
        typography->fontSizeDip = static_cast<float>(std::lround(typography->fontSizeDip * 64.0f)) / 64.0f;
    return Assign(_typographyOverride, typography, Affects::Paint, [this]() noexcept { InvalidateTreeTextMeasurementCaches(); }) ? S_OK : S_FALSE;
}

std::optional<Tree::TypographyOverride> Tree::GetTypographyOverride() const noexcept
{
    return _typographyOverride;
}

void Tree::SetRowHeightDip(float rowHeightDip) noexcept
{
    const float normalized = (std::max)(kMinimumInteractiveTextRowHeightDip, rowHeightDip);
    if (_rowHeightBaseDip == normalized)
        return;
    const auto invalidateGeometry = ControlModelQueryAccess::InvalidateGeometry(*this);
    _rowHeightBaseDip             = normalized;
    OnDensityChanged();
}

void Tree::SetIndentDip(float indentDip) noexcept
{
    const float normalized = (std::max)(10.0f, indentDip);
    if (_indentDip == normalized)
        return;
    const auto invalidateGeometry = ControlModelQueryAccess::InvalidateGeometry(*this);
    _indentDip                    = normalized;
}

void Tree::NotifyDataChanged()
{
    const Failure::Scope outerFailureScope;
    const auto invalidateGeometry = ControlModelQueryAccess::InvalidateGeometry(*this);
    ++_modelRevision;
    // W5.5: the change that answers a reorder drop glides the rows at its first whole paint (the scroll offset still the one the
    // drag's paints drew under); a further change before that paint joins it (a delegate that publishes its move as two
    // notifications), the record being still the drag's. Any other change lands a reorder glide in flight and forgets the record
    // (the whole Tree repaints).
    if (_reorderGlide)
    {
        if (_reorderGlide->marked && _reorderGlide->drawnKey.scrollDip == _verticalScrollDip)
        {
            _reorderGlide->marked        = false;
            _reorderGlide->changePending = true;
        }
        else if (! _reorderGlide->changePending)
            LandReorderGlide();
    }
    // W5.4: the hovered row is kept by its index, which may now show another item: the fill fading in lands. The fills fading
    // out go on with their items, at the rows the next paint finds them on (the whole Tree repaints).
    const std::weak_ptr<int> landing = GetLifetimeToken(); // a landing's request may let the application destroy the Tree
    LandHoverFills(nullptr, true);
    if (landing.expired())
        return;
    // W5.4: every moving selection look lands, the rows the change drops from the selection included (the whole Tree repaints).
    LandSelectionLooks();
    if (landing.expired())
        return;
    TreeModelQueryGuard modelGuard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model = _model;
    if (HasReorderArmed())
    {
        // Rows moved: the drop target is resolved again on the next pointer move, and the drag ends if its row is gone.
        _reorderDrop.reset();
        const bool resolved = ResolveReorderSource();
        if (! modelGuard.IsCurrent())
        {
            return;
        }
        if (! resolved)
        {
            CancelRowPointerGesture(GetHost());
        }
    }
    InvalidateTreeTextMeasurementCaches();
    // Items that left visible rows leave the selection; the focused identity is reconciled separately.
    std::vector<uint64_t> previousSelection     = GetSelectedItemIds();
    const std::optional<uint64_t> previousFocus = _focusedItemId;
    if (_multiSelect)
    {
        ReconcileSelectionWithModel();
        if (! modelGuard.IsCurrent())
        {
            return;
        }
        if (_selectedItemId && ! _selection.IsSelected(*_selectedItemId))
        {
            const std::span<const uint64_t> selection = _selection.GetOrderedSelection();
            _selectedItemId                           = selection.empty() ? std::optional<uint64_t>() : std::optional<uint64_t>(selection.back());
        }
    }
    if (_selectedItemId && (! model || ! LookupVisibleIndex(_selectedItemId.value())))
    {
        if (! modelGuard.IsCurrent())
        {
            return;
        }
        _selectedItemId.reset();
    }
    if (! modelGuard.IsCurrent())
    {
        return;
    }
    if (_focusedItemId && (! model || ! LookupVisibleIndex(*_focusedItemId)))
    {
        if (! modelGuard.IsCurrent())
        {
            return;
        }
        _focusedItemId.reset();
    }
    if (! modelGuard.IsCurrent())
        return;
    // W10.1 scroll anchoring: rows inserted or removed above the viewport leave the rows in view where they were. The first
    // row the last Paint drew is looked up once by id; when it moved, the offset moves by the distance between its old and
    // new tops (so a scroll since that paint is kept). Not found: only the clamp, as before. Only at rest: a wheel spring,
    // fling, bounce or pan owns the offset (its next frame would overwrite the move or stop on it), so then only the clamp.
    // The tree's own expand and collapse clear the anchor before their delegate call (RequestExpandedState).
    if (const std::optional<ScrollAnchor> anchor = std::exchange(_scrollAnchor, std::nullopt);
        anchor && model && anchor->bindingRevision == _modelBindingRevision &&
        (! _scrollFeel || _scrollFeel->vertical.GetPhase() == Detail::ScrollAxisMotion::Phase::Rest))
    {
        const std::optional<size_t> anchorIndex = LookupVisibleIndex(anchor->itemId);
        if (! modelGuard.IsCurrent())
            return;
        if (anchorIndex)
        {
            if (*anchorIndex != anchor->visibleIndex)
            {
                const Detail::ListExtents rows = TreeRows(_rowHeightDip);
                _verticalScrollDip             = Detail::ListOffsetForAnchor(
                    rows,
                    Detail::ListAnchor{static_cast<uint64_t>(*anchorIndex), _verticalScrollDip - rows.TopOf(static_cast<uint64_t>(anchor->visibleIndex))});
            }
            _scrollAnchor = ScrollAnchor{anchor->itemId, *anchorIndex, anchor->bindingRevision};
        }
    }
    ClampScrollOffset();
    if (! modelGuard.IsCurrent())
        return;
    const double scrollableExtent = GetVerticalScrollableExtent();
    if (! modelGuard.IsCurrent())
        return;
    if (scrollableExtent <= 0.0)
    {
        _verticalScrollbarHotPart = ScrollbarHotPart::None;
        _dragVerticalThumb        = false;
        _dragThumbOffsetDip       = 0.0f;
    }

    if (! modelGuard.IsCurrent())
        return;
    if (_layoutTransition && ! _layoutTransition->toggling && (! model || _layoutTransition->rowCount != model->GetVisibleItemCount()))
    {
        if (! modelGuard.IsCurrent())
            return;
        ClearTreeExpansionAnimation();
    }
    if (! modelGuard.IsCurrent())
        return;
    const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
    RefreshAccessibilitySnapshot();
    if (selfLifetime.expired())
    {
        return;
    }
    // Event delivery and the delegate callbacks below run application code. The reports go on while the tree keeps its
    // model and delegate, and each one reads the state current at that moment.
    if (! modelGuard.ResumeAfterCallback())
        return;
    if (! SameSelectedItems(previousSelection, GetSelectedItemIds()))
    {
        const std::vector<uint64_t> currentSelection = GetSelectedItemIds();
        if (! currentSelection.empty() && _delegate)
        {
            const std::weak_ptr<int> callbackLifetime = GetLifetimeToken();
            _delegate->OnTreeSelectionChanged(_selectedItemId.value());
            if (callbackLifetime.expired() || ! modelGuard.ResumeAfterCallback())
            {
                return;
            }
        }
        if (! NotifySelectionSetChanged(previousSelection) || ! modelGuard.ResumeAfterCallback())
        {
            return;
        }
    }
    if (_delegate && previousFocus != _focusedItemId)
    {
        const std::weak_ptr<int> callbackLifetime = GetLifetimeToken();
        _delegate->OnTreeFocusedItemChanged(*this, _focusedItemId);
        if (callbackLifetime.expired() || ! modelGuard.ResumeAfterCallback())
        {
            return;
        }
    }
}

bool Tree::NotifyItemPresentationChanged(uint64_t itemId) noexcept
{
    const Failure::Scope outerFailureScope;
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model = _model;
    if (! model)
        return false;

    // Prepared accessibility rows are immutable semantic epochs. This targeted legacy notification cannot publish a
    // replacement source without also changing that source's structural identity, so the caller must use NotifyDataChanged.
    if (model->CapturePreparedAccessibilityRows() || ! guard.IsCurrent())
        return false;
    const std::optional<size_t> visibleIndex = LookupVisibleIndex(itemId);
    if (! visibleIndex || ! guard.IsCurrent())
        return false;
    const size_t visibleItemCount = model->GetVisibleItemCount();
    if (! guard.IsCurrent() || visibleIndex.value() >= visibleItemCount)
        return false;
    TreeItemData item;
    if (! TryControlCallback([&] { ReadTreeItem(*model, visibleIndex.value(), item); }) || ! guard.IsCurrent() || item.id != itemId)
        return false;

    // Tree rows have fixed height; badge text changes only the retained row metrics and badge/tooltip text measurements.
    // Do not advance the host interaction revision or run the model-reconciliation path: row geometry for hit testing,
    // selection, focus, drag state and scroll remain valid.
    InvalidateTreeTextMeasurementCaches();
    RequestInvalidate();
    // Invalidation is observable. If its host callback retired/rebound this control, count the request as accepted but
    // do not publish through a stale binding.
    if (! guard.IsCurrent())
        return true;
    RefreshAccessibilitySnapshot();
    // Refresh may publish UI Automation events which dispatch owner messages and retire this Tree. No member access follows.
    return true;
}

void Tree::SetMultiSelectEnabled(bool enabled) noexcept
{
    // UI Automation's CanSelectMultiple, and the selection painted.
    Assign(_multiSelect,
           enabled,
           Affects::Paint | Affects::SemanticState,
           [this, enabled]() noexcept
    {
        _reorderCollapsesSelection       = false;
        const std::weak_ptr<int> landing = GetLifetimeToken(); // the landing's request may let the application destroy the Tree
        LandSelectionLooks();                                  // W5.4: the mode changes how the selection is held; the whole Tree repaints
        if (landing.expired())
            return;

        if (enabled)
        {
            // The selected item carries over as the whole selection and the anchor.
            _selection.Clear();
            if (_selectedItemId)
            {
                _selection.SetSingle(_selectedItemId.value());
            }
        }
        else
        {
            // Keep focus as the one selection when possible, else keep the last remaining selected item.
            if (! _focusedItemId || ! _selection.IsSelected(*_focusedItemId))
            {
                const std::span<const uint64_t> selection = _selection.GetOrderedSelection();
                _selectedItemId                           = selection.empty() ? std::optional<uint64_t>() : std::optional<uint64_t>(selection.back());
            }
            else
            {
                _selectedItemId = _focusedItemId;
            }
            _focusedItemId = _selectedItemId;
            _selection.Clear();
        }
    });
}

void Tree::SetSelectedItemId(std::optional<uint64_t> itemId) noexcept
{
    const Failure::Scope outerFailureScope;
    const auto lifetime = GetLifetimeToken();
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    std::optional<size_t> selectedIndex;
    if (_model && itemId)
    {
        selectedIndex = LookupVisibleIndex(*itemId);
        if (! guard.IsCurrent())
            return;
    }
    const SelectionBefore before = CaptureSelectionBefore();
    if (! guard.IsCurrent())
        return;
    _selectedItemId = std::move(itemId);
    _focusedItemId  = _selectedItemId;
    if (_multiSelect)
    {
        if (_selectedItemId)
        {
            _selection.SetSingle(_selectedItemId.value());
        }
        else
        {
            _selection.Clear();
        }
    }
    if (selectedIndex)
    {
        EnsureVisibleIndex(selectedIndex.value());
    }
    if (! guard.IsCurrent())
        return;
    // W5.4: a selection the application sets moves as the user's does, compared in view at the scroll it made (the whole Tree
    // repaints below).
    MoveSelectionLooks(before);
    if (lifetime.expired())
        return;
    RefreshAccessibilitySnapshot();
    if (! lifetime.expired())
        RequestInvalidate();
}

std::optional<uint64_t> Tree::GetSelectedItemId() const noexcept
{
    return _selectedItemId;
}

void Tree::SetFocusedItemId(std::optional<uint64_t> itemId) noexcept
{
    const Failure::Scope outerFailureScope;
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model = _model;
    // One lookup: an id that is not a visible row focuses nothing.
    std::optional<size_t> focusedIndex;
    if (itemId && model)
        focusedIndex = LookupVisibleIndex(*itemId);
    if (! guard.IsCurrent())
        return;
    if (! focusedIndex)
        itemId.reset();
    const bool changed = _focusedItemId != itemId;
    _focusedItemId     = std::move(itemId);
    if (focusedIndex)
    {
        EnsureVisibleIndex(focusedIndex.value());
    }
    if (! guard.IsCurrent())
        return;
    RefreshAccessibilitySnapshot();
    // Event delivery may run application code; the repaint only needs the same tree.
    if (! guard.IsBindingCurrent())
        return;
    if (changed)
    {
        RequestInvalidate();
    }
}

std::optional<uint64_t> Tree::GetFocusedItemId() const noexcept
{
    return _focusedItemId;
}

std::vector<uint64_t> Tree::GetSelectedItemIds() const
{
    if (_multiSelect)
    {
        const std::span<const uint64_t> selection = _selection.GetOrderedSelection();
        return std::vector<uint64_t>(selection.begin(), selection.end());
    }
    return _selectedItemId ? std::vector<uint64_t>{_selectedItemId.value()} : std::vector<uint64_t>{};
}

bool Tree::IsItemSelected(uint64_t itemId) const noexcept
{
    return _multiSelect ? _selection.IsSelected(itemId) : (_selectedItemId.has_value() && _selectedItemId.value() == itemId);
}

void Tree::SetSelectedItemIds(std::span<const uint64_t> itemIds) noexcept
try
{
    const Failure::Scope outerFailureScope;
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const std::vector<uint64_t> visibleIds = CollectVisibleItemIds();
    if (! guard.IsCurrent())
        return;
    const std::unordered_set<uint64_t> visible(visibleIds.begin(), visibleIds.end());
    // The last listed id that is a visible row becomes the focus and the range anchor.
    std::optional<uint64_t> last;
    for (auto it = itemIds.rbegin(); it != itemIds.rend() && ! last; ++it)
    {
        if (visible.contains(*it))
        {
            last = *it;
        }
    }

    GridSelectionModel nextSelection;
    const SelectionBefore before = CaptureSelectionBefore(visibleIds);
    if (_multiSelect)
    {
        if (last)
        {
            nextSelection.SetSingle(last.value());
            if (! nextSelection.IsSelected(*last))
                return;
            nextSelection.AssignInOrder(visibleIds, itemIds, last);
            nextSelection.SetAnchor(last);
        }
        _selection = std::move(nextSelection);
    }
    _selectedItemId             = last;
    _focusedItemId              = last;
    const auto selectedPosition = last ? std::find(visibleIds.begin(), visibleIds.end(), *last) : visibleIds.end();
    if (selectedPosition != visibleIds.end())
    {
        EnsureVisibleIndex(static_cast<size_t>(std::distance(visibleIds.begin(), selectedPosition)));
    }
    if (! guard.IsCurrent())
        return;
    const auto lifetime = GetLifetimeToken();
    MoveSelectionLooks(before); // W5.4, compared in view at the scroll the change made (the whole Tree repaints below)
    if (lifetime.expired())
        return;
    RefreshAccessibilitySnapshot();
    if (! lifetime.expired())
        RequestInvalidate();
}
catch (const std::exception&)
{
    Failure::FailUnexpected();
}

void Tree::RefreshAccessibilitySnapshot() const noexcept
{
    if (ControlHost* const host = GetHost())
    {
        RefreshWindowHostAccessibilitySnapshot(host->GetHwnd(), host);
    }
}

void Tree::OnDensityChanged() noexcept
{
    Control::OnDensityChanged();
    _rowHeightDip = ResolveDensityScaledTreeMetricDip(_rowHeightBaseDip, kMinimumInteractiveTextRowHeightDip, GetDensity());
    InvalidateTreeTextMeasurementCaches();
    ClampScrollOffset();
}

bool Tree::RequestSelectVisibleItem(size_t visibleIndex) noexcept
try
{
    const Failure::Scope outerFailureScope;
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model = _model;
    if (! IsEnabled() || ! model)
    {
        return false;
    }
    const size_t count = model->GetVisibleItemCount();
    if (! guard.IsCurrent() || visibleIndex >= count)
        return false;

    return SelectVisibleIndex(visibleIndex, true);
}
catch (const std::exception&)
{
    Failure::FailUnexpected();
}

bool Tree::RequestFocusVisibleItem(size_t visibleIndex)
{
    const Failure::Scope outerFailureScope;
    TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model = _model;
    if (! IsEnabled() || ! model)
    {
        return false;
    }
    const size_t count = model->GetVisibleItemCount();
    if (! guard.IsCurrent() || visibleIndex >= count)
        return false;
    TreeItemData item;
    if (! TryControlCallback([&] { ReadTreeItem(*model, visibleIndex, item); }) || ! guard.IsCurrent())
        return false;
    const std::optional<uint64_t> previousFocus = _focusedItemId;
    _focusedItemId                              = item.id;
    EnsureVisibleIndex(visibleIndex);
    if (! guard.IsCurrent())
        return false;
    if (_delegate && previousFocus != _focusedItemId)
    {
        // UI Automation's SetFocus runs this from a noexcept executor: a throwing focus callback stops the request, as
        // the Grid's does, instead of terminating the process.
        const std::weak_ptr<int> lifetime         = GetLifetimeToken();
        ITreeDelegate* const delegate             = _delegate;
        const std::optional<uint64_t> focusedItem = _focusedItemId;
        const bool reported                       = TryControlCallback([&] { delegate->OnTreeFocusedItemChanged(*this, focusedItem); });
        if (lifetime.expired() || ! reported || ! guard.ResumeAfterCallback())
        {
            return false;
        }
    }
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    RefreshAccessibilitySnapshot();
    if (lifetime.expired() || ! guard.ResumeAfterCallback())
        return false;
    RequestInvalidate();
    return true;
}

bool Tree::RequestExpandedState(size_t visibleIndex, bool expanded) noexcept
try
{
    const Failure::Scope outerFailureScope;
    TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model = _model;
    if (! IsEnabled() || ! model || ! _delegate)
    {
        return false;
    }
    const size_t count = model->GetVisibleItemCount();
    if (! guard.IsCurrent() || visibleIndex >= count)
        return false;

    TreeItemData item;
    if (! TryControlCallback([&] { ReadTreeItem(*model, visibleIndex, item); }) || ! guard.IsCurrent())
        return false;
    if (! item.hasChildren)
    {
        return false;
    }

    if (item.expanded == expanded)
    {
        return true;
    }

    // W5.5: no row is captured or copied. A collapse first renders its visible removed rows into one picture (its ghost),
    // since the model no longer has them after the change; after the change the rows below glide by the rows it inserted or
    // removed, on the shared recorder's band rule.
    // W5.5: a reorder glide lands first (a collapse's picture shows the rows at rest), then the expansion glides as before. Its
    // rows' area repaints here (a refused toggle repaints nothing after), which may run the application's code.
    LandReorderGlide(true);
    if (! guard.IsCurrent())
        return false;
    ControlHost* const animationHost = GetHost();
    // Round 3 (finding 4): a Tree that is not shown starts no glide and makes no picture; shown again, its rows are at rest.
    const bool animate = animationHost && Detail::HostMotionPolicy(*animationHost).Allows(MotionClass::Spatial) && IsShownInHost(*this);
    Detail::TreeCollapsePicture picture; // adopted only when the collapse glides (M1)
    if (animate && ! expanded)
    {
        static_cast<void>(MakeCollapseGhost(*animationHost, visibleIndex, item.depth, picture));
        if (! guard.IsCurrent())
            return false;
    }
    // Round 5 (fourth review, finding 2): the row after the toggled one before the toggle. A glide follows the publication only
    // when that row is where the toggle alone puts it: a delegate may move other rows in the same publication.
    std::optional<uint64_t> nextIdBefore;
    bool runEmptyBefore = true; // the toggled item showed no row of its own before the toggle
    if ((animate || _layoutTransition) && visibleIndex + 1u < count)
    {
        TreeItemData nextBefore;
        if (! TryControlCallback([&] { ReadTreeItem(*model, visibleIndex + 1u, nextBefore); }) || ! guard.IsCurrent())
            return false;
        nextIdBefore   = nextBefore.id;
        runEmptyBefore = nextBefore.depth <= item.depth;
    }

    const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
    if (animate)
        StartExpanderAnimation(item.id, item.expanded, expanded);
    else
    {
        ClearTreeExpansionAnimation();
        LandExpanderTurn(item.id, item.expanded != expanded);
    }
    if (selfLifetime.expired() || ! guard.IsCurrent())
        return false;
    // The tree's own expand and collapse keep their behaviour from before W10.1: the publication they cause anchors nothing.
    _scrollAnchor.reset();
    ITreeDelegate* const delegate       = _delegate;
    const uint64_t revisionBeforeToggle = _modelRevision;
    const double scrollBeforeToggle     = _verticalScrollDip; // round 3: a clamp by the publication is part of the change
    if (_layoutTransition)
        _layoutTransition->toggling = true;
    const bool toggled = TryControlCallback([&] { delegate->OnTreeToggleExpanded(item.id, expanded); });
    if (! selfLifetime.expired() && _layoutTransition)
        _layoutTransition->toggling = false;
    // The delegate may have changed the rows without publishing them: an id index built before it no longer answers.
    if (! selfLifetime.expired() && guard.IsBindingCurrent())
        ForgetVisibleIdIndexBuiltAt(revisionBeforeToggle);
    if (! toggled || selfLifetime.expired() || ! guard.ResumeAfterCallback())
    {
        return false;
    }
    const size_t afterCount = model->GetVisibleItemCount();
    if (! guard.IsCurrent())
        return false;
    // A delegate usually publishes its edit with NotifyDataChanged before it returns: the rows then glide from where they were
    // drawn to the layout after it. A delegate that applies the edit later animates nothing.
    std::optional<size_t> currentIndex;
    if (_modelRevision != revisionBeforeToggle)
    {
        // A published answer is the result: the request succeeded only when the item now has the requested state. A
        // refused toggle leaves its chevron where the model put it.
        currentIndex = LookupVisibleIndex(item.id);
        TreeItemData current;
        if (! guard.IsCurrent() || ! currentIndex || ! TryControlCallback([&] { ReadTreeItem(*model, *currentIndex, current); }) || ! guard.IsCurrent() ||
            current.id != item.id || ! current.hasChildren || current.expanded != expanded)
        {
            // M1: a refused or failed toggle changes nothing: no chevron turns (nor one for an item that is gone) and its
            // picture goes with this call. A glide in flight goes on, unless the count moved (round 3: it cannot follow that).
            LandExpanderTurn(item.id, false);
            if (afterCount != count)
                ClearTreeExpansionAnimation();
            return false;
        }
    }
    // The rows glide only when the item kept its row and the count moved the way the toggle moves it; any other edit lands.
    // A delegate that hid the Tree (or an ancestor) leaves nothing to glide either.
    bool glides =
        animate && currentIndex == std::optional<size_t>(visibleIndex) && (expanded ? afterCount > count : afterCount < count) && IsShownInHost(*this);
    if (glides && expanded && nextIdBefore)
    {
        // Round 5 (fourth review, finding 2): an expansion inserted its rows only when the row after the item moved down by
        // exactly their count (an accordion that also collapsed a folder below moved it by less): any other publication lands.
        const size_t moved = visibleIndex + 1u + (afterCount - count);
        TreeItemData nextAfter;
        if (! TryControlCallback([&] { ReadTreeItem(*model, moved, nextAfter); }) || ! guard.IsCurrent())
            return false;
        glides = nextAfter.id == *nextIdBefore;
    }
    if (glides)
    {
        BeginTreeExpansionAnimation(*animationHost, item.id, visibleIndex, count, afterCount, scrollBeforeToggle, &picture);
        if (selfLifetime.expired() || ! guard.IsCurrent())
            return false;
    }
    else if (_layoutTransition)
    {
        // Round 3 (finding 2): a toggle that changes no row leaves a glide in flight and its picture as they are: one that
        // published nothing and kept the count (a delegate that applies the edit later), or a published toggle of an empty
        // folder (it kept its row and the count, and the row after it is not nested in it). Round 4 (third review, finding 4):
        // any other toggle may have changed the rows while keeping the count (an accordion that collapses another folder of as
        // many rows), and the glide cannot follow that: the rows land, as for a count that moved.
        bool keeps = afterCount == count;
        if (keeps && _modelRevision != revisionBeforeToggle)
        {
            keeps = currentIndex == std::optional<size_t>(visibleIndex);
            TreeItemData next;
            if (keeps && visibleIndex + 1u < afterCount)
            {
                if (! TryControlCallback([&] { ReadTreeItem(*model, visibleIndex + 1u, next); }) || ! guard.IsCurrent())
                    return false;
                keeps = next.depth <= item.depth;
                // Round 5 (fourth review, finding 2): and only a toggle that changed no row: the item showed none of its own
                // before (a collapse of a folder whose rows were shown always moves the count, unless the delegate opened
                // another as tall) and the row after it is the one that was there.
                keeps = keeps && runEmptyBefore && nextIdBefore == std::optional<uint64_t>(next.id);
            }
            else if (keeps)
                keeps = ! nextIdBefore; // no row after it then either
        }
        if (! keeps)
            ClearTreeExpansionAnimation();
    }
    // The chevron still turns, as before W5.5; only a refused toggle (above) or reduced motion stops it.
    RefreshAccessibilitySnapshot();
    return ! selfLifetime.expired() && guard.ResumeAfterCallback();
}

catch (const std::exception&)
{
    Failure::FailUnexpected();
}

TreeItemLayoutMetrics Tree::GetItemLayoutMetrics(const ControlHost& host, size_t visibleIndex) const
{
    const Failure::Scope outerFailureScope;
    TreeItemLayoutMetrics metrics{};
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model = _model;
    if (! model)
    {
        return metrics;
    }
    const size_t itemCount = model->GetVisibleItemCount();
    if (! guard.IsCurrent() || visibleIndex >= itemCount)
    {
        return metrics;
    }

    // W10.3: a row that is not Ready lays out with its structure alone: no icon, no badge.
    const bool ready = GetRowContentState(visibleIndex) == ModelRowState::Ready;
    if (! guard.IsCurrent())
        return metrics;
    TreeItemData item;
    if (! TryControlCallback([&] { ReadTreeItem(*model, visibleIndex, item); }) || ! guard.IsCurrent())
    {
        return metrics;
    }
    if (! ready)
        DropTreeRowContent(item);
    return ComputeItemLayoutMetrics(host, visibleIndex, item);
}

#if DXUI_ENABLE_DIAGNOSTICS
float Tree::DebugGetVerticalScrollDip() const noexcept
{
    return static_cast<float>(_verticalScrollDip);
}

double Tree::DebugGetVerticalScrollOffsetDip() const noexcept
{
    return _verticalScrollDip;
}

void Tree::DebugSetVerticalScrollOffset(double verticalScrollDip) noexcept
{
    _verticalScrollDip = verticalScrollDip;
    ClampScrollOffset();
}

size_t Tree::DebugGetFirstVisibleIndex() const noexcept
{
    return GetFirstVisibleItemIndex();
}

std::optional<size_t> Tree::DebugGetSelectedVisibleIndex() const noexcept
{
    return FindFocusedVisibleIndex();
}

std::optional<uint64_t> Tree::DebugGetExpansionAnimationItemId() const noexcept
{
    return HasActiveTreeExpansionAnimation() ? std::optional<uint64_t>(_layoutTransition->itemId) : std::nullopt;
}

float Tree::DebugGetExpansionProgress(uint64_t nowTickMs) const noexcept
{
    return GetTreeExpansionProgress(nowTickMs);
}

float Tree::DebugGetExpanderProgress(uint64_t itemId, bool expanded, uint64_t nowTickMs) const noexcept
{
    return GetExpanderProgress(itemId, expanded, nowTickMs);
}

size_t Tree::DebugGetFadingHoverRowCount() const noexcept
{
    if (! _motion)
        return 0u;
    return static_cast<size_t>(std::ranges::count_if(_motion->hover, [](const Detail::AnimatedFloat& fill) noexcept { return ! fill.IsAtRest(); }));
}

std::optional<float> Tree::DebugGetHoverFillProgress(uint64_t itemId) const noexcept
{
    if (_motion)
        for (size_t slot = 0u; slot < Motion::kHoverSlots; ++slot)
            if (! _motion->hover[slot].IsAtRest() && _motion->hoverItem[slot] == itemId)
                return Detail::ShownValue(GetHost(), _motion->hover[slot]);
    return std::nullopt;
}

size_t Tree::DebugGetFadingSelectionRowCount() const noexcept
{
    if (! _motion)
        return 0u;
    return static_cast<size_t>(std::ranges::count_if(_motion->selection, [](const Detail::AnimatedFloat& look) noexcept { return ! look.IsAtRest(); }));
}

std::optional<float> Tree::DebugGetSelectionProgress(uint64_t itemId) const noexcept
{
    if (_motion)
        for (size_t slot = 0u; slot < Motion::kSelectionSlots; ++slot)
            if (! _motion->selection[slot].IsAtRest() && _motion->selectionItem[slot] == itemId)
                return Detail::ShownValue(GetHost(), _motion->selection[slot]);
    return std::nullopt;
}

std::span<const TreeItemData> Tree::DebugGetExpansionRecords() const noexcept
{
    // W5.5: no row record is kept (a collapse's removed rows are one picture), so this is always empty.
    return std::span<const TreeItemData>();
}

void Tree::DebugSetIdLookup(DebugIdLookup mode) noexcept
{
    g_debugIdLookup.store(static_cast<uint8_t>(mode), std::memory_order_relaxed);
}

Tree::DebugIdLookup Tree::DebugGetIdLookup() noexcept
{
    return static_cast<DebugIdLookup>(g_debugIdLookup.load(std::memory_order_relaxed));
}

size_t Tree::DebugGetIdLookupMismatchCount() noexcept
{
    return g_debugIdLookupMismatches.load(std::memory_order_relaxed);
}

bool Tree::DebugGetRowVisualState(const ThemePalette& theme, size_t visibleIndex, bool keyboardFocusVisible, TreeDebugRowVisualState& out) const noexcept
{
    const Failure::Scope outerFailureScope;
    out = {};
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model = _model;
    if (! model)
    {
        return false;
    }
    const size_t count = model->GetVisibleItemCount();
    if (! guard.IsCurrent() || visibleIndex >= count)
        return false;

    const bool ready = GetRowContentState(visibleIndex) == ModelRowState::Ready;
    if (! guard.IsCurrent())
        return false;
    TreeItemData item;
    if (! TryControlCallback([&] { ReadTreeItem(*model, visibleIndex, item); }) || ! guard.IsCurrent())
        return false;
    if (! ready)
        DropTreeRowContent(item); // W10.3: the visuals of its structure alone
    const bool selected                  = IsItemSelected(item.id);
    const bool current                   = _focusedItemId && _focusedItemId.value() == item.id;
    const bool hovered                   = _hoveredVisibleIndex && _hoveredVisibleIndex.value() == visibleIndex;
    const TreeResolvedRowVisuals visuals = ResolveTreeRowVisuals(
        theme, item.text, item.badgeTone, selected, current, HasFocus(), keyboardFocusVisible && HasFocus(), hovered, _appearance.neutralDecorations);
    out.fillArgb         = PackColor(visuals.fill);
    out.textArgb         = PackColor(visuals.text);
    out.iconArgb         = PackColor(visuals.icon);
    out.expanderArgb     = PackColor(visuals.expander);
    out.badgeFillArgb    = PackColor(visuals.badgeFill);
    out.badgeTextArgb    = PackColor(visuals.badgeText);
    out.focusArgb        = visuals.showFocus ? PackColor(visuals.focus) : 0u;
    out.showFocus        = visuals.showFocus;
    out.usesRainbow      = visuals.usesRainbow;
    out.selected         = selected;
    out.current          = current;
    out.iconUsesIconFont = ! item.iconText.empty() && IconTextUsesIconFont(item.iconText);
    return true;
}

TreeScrollbarVisualState Tree::DebugGetScrollbarVisualState(const ThemePalette& theme) const noexcept
{
    TreeScrollbarVisualState state{};
    state.verticalTrackRect     = GetVerticalScrollbarRect();
    state.verticalThumbRect     = GetVerticalThumbRect();
    state.hasVerticalScrollbar  = state.verticalTrackRect.right > state.verticalTrackRect.left && state.verticalTrackRect.bottom > state.verticalTrackRect.top;
    state.verticalTrackHovered  = _verticalScrollbarHotPart == ScrollbarHotPart::Track;
    state.verticalThumbHovered  = _verticalScrollbarHotPart == ScrollbarHotPart::Thumb;
    state.verticalThumbDragging = _dragVerticalThumb;
    const ScrollbarAnimationTargets targets =
        ResolveScrollbarAnimationTargets(state.verticalTrackHovered, state.verticalThumbHovered, state.verticalThumbDragging);
    // W5.4: the motion block's fields on the host's animation clock while they move.
    const MotionPolicy policy = Detail::ThemeMotionPolicy(theme);
    state.verticalTrackHotProgress =
        ! policy.Allows(MotionClass::Fade) ? targets.track : ShownScrollbarHot(GetHost(), _motion ? &_motion->verticalTrackHot : nullptr, targets.track);
    state.verticalThumbHotProgress =
        ! policy.Allows(MotionClass::Fade) ? targets.thumb : ShownScrollbarHot(GetHost(), _motion ? &_motion->verticalThumbHot : nullptr, targets.thumb);

    const ResolvedScrollbarVisuals visuals = ResolveScrollbarVisuals(theme, targets, state.verticalTrackHotProgress, state.verticalThumbHotProgress);
    state.verticalTrackArgb                = PackColor(visuals.track);
    state.verticalThumbArgb                = PackColor(visuals.thumb);
    return state;
}
#endif

void Tree::Paint(ControlHost& host) const
{
    const Failure::Scope outerFailureScope;
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model             = _model;
    const ThemePalette& theme                 = host.GetTheme();
    const TreeSurfaceVisualStyle surfaceStyle = ResolveTreeSurfaceVisualStyle(theme);
    if (_appearance.drawBackground || _appearance.drawBorder || theme.highContrast)
    {
        const auto transparent = D2D1::ColorF(0.f, 0.f, 0.f, 0.f);
        DrawRoundedRect(host,
                        GetBounds(),
                        _appearance.drawBackground || theme.highContrast ? surfaceStyle.fill : transparent,
                        _appearance.drawBorder || theme.highContrast ? surfaceStyle.border : transparent,
                        4.0f);
    }

    const D2D1_RECT_F contentRect = GetContentRect();
    if (! guard.IsCurrent())
        return;
    if (! model)
    {
        DrawCenteredText(host,
                         GetEmptyStateText(),
                         contentRect,
                         FontRole::Small,
                         surfaceStyle.emptyText,
                         DWRITE_TEXT_ALIGNMENT_CENTER,
                         DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                         false);
        return;
    }
    const size_t itemCount = model->GetVisibleItemCount();
    if (! guard.IsCurrent())
        return;
    if (itemCount == 0u)
    {
        DrawCenteredText(host,
                         GetEmptyStateText(),
                         contentRect,
                         FontRole::Small,
                         surfaceStyle.emptyText,
                         DWRITE_TEXT_ALIGNMENT_CENTER,
                         DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                         false);
        return;
    }

    // A paint of the frame verifier draws the same rows and changes nothing the Tree keeps: its records, its pending episode, its
    // requests (as Grid::Paint).
    const bool verifierPaint = Detail::VerifierPaintDropsRequests();
    // Transitions paint at the host's animation clock, the time of its latest tick.
    const uint64_t nowTickMs = host.GetAnimationTickMs();
    // Reduced motion schedules no frames, so it never paints a transition: the rows stand in their final places at once.
    const MotionPolicy policy       = Detail::ThemeMotionPolicy(theme);
    const bool animateTreeExpansion = policy.Allows(MotionClass::Spatial) && HasActiveTreeExpansionAnimation() && _layoutTransition->rowCount == itemCount;
    const std::optional<size_t> hoveredVisibleIndex = _hoveredVisibleIndex;
    // Whether this paint draws a row whose chevron still turns (W3.4): only those keep the Tree's ticks. Each slot records
    // whether this paint drew its row: a turning chevron it did not draw gets one tick at its settle (the end of this paint).
    bool paintedTurningChevron = false;
    if (_motion && ! verifierPaint)
        _motion->chevronPainted.fill(false);
    const auto isTurning = [this, nowTickMs, &policy, verifierPaint](uint64_t itemId) noexcept
    {
        // W5.4: a chevron turns until its spring.control field lands.
        const Detail::AnimatedFloat* const chevron = policy.Allows(MotionClass::Spatial) && _motion ? _motion->TurningChevron(itemId) : nullptr;
        if (chevron && ! verifierPaint)
            _motion->chevronPainted[static_cast<size_t>(chevron - _motion->chevron.data())] = true;
        return chevron && Detail::AnimationClockUs(nowTickMs) < chevron->SettleUs();
    };
    // W5.4: a row's hover fill (0 none, 1 the hover fill): the fill moving for its item while it moves toward the row's own
    // hover state, that state otherwise (and always under reduced motion or in rainbow mode, where the hover lands at once). A
    // fill in flight is drawn through the paint's transition brushes. This paint records the row it lays each moving fill on
    // (its frames repaint that row) and whether it drew it (a selected row draws its selection), and asks the ticks of a fill
    // it shows again (W3.4).
    const bool hoverFillsMove   = ! Detail::ColorChangesLand(theme) && ! (theme.rainbowMode && ! theme.highContrast) && _motion &&
                                  std::ranges::any_of(_motion->hover, [](const Detail::AnimatedFloat& fill) noexcept { return ! fill.IsAtRest(); });
    bool hoverFillPaintedBefore = false;
    if (_motion && ! verifierPaint)
        for (bool& painted : _motion->hoverPainted)
            hoverFillPaintedBefore = std::exchange(painted, false) || hoverFillPaintedBefore;
    // W5.4: a row's selection progress (0 unselected, 1 selected), as the hover fill's: the look moving for its item while it
    // moves toward the row's own selection, that selection otherwise (and always where the selection lands at once). A look the
    // paint draws in flight moves every colour of its row through the transition brushes.
    const bool selectionsMove = ! TreeSelectionLooksLand(theme) && _motion &&
                                std::ranges::any_of(_motion->selection, [](const Detail::AnimatedFloat& look) noexcept { return ! look.IsAtRest(); });
    std::array<bool, Motion::kSelectionSlots> selectionPaintedBefore{};
    if (_motion && ! verifierPaint)
        for (size_t slot = 0u; slot < Motion::kSelectionSlots; ++slot)
            selectionPaintedBefore[slot] = std::exchange(_motion->selectionPainted[slot], false);
    const auto selectionOf = [&](uint64_t itemId, uint64_t visibleIndex, bool selected) noexcept
    {
        const float rest = selected ? 1.0f : 0.0f;
        if (! selectionsMove)
            return rest;
        for (size_t slot = 0u; slot < Motion::kSelectionSlots; ++slot)
        {
            const Detail::AnimatedFloat& look = _motion->selection[slot];
            if (look.IsAtRest() || _motion->selectionItem[slot] != itemId || look.Target() != rest)
                continue;
            if (! verifierPaint)
            {
                _motion->selectionRow[slot]     = static_cast<size_t>(visibleIndex);
                _motion->selectionPainted[slot] = true;
            }
            return Detail::ShownValue(&host, look);
        }
        return rest;
    };
    const TransitionBrushScope hoverTransition(host, hoverFillsMove || selectionsMove, TransitionBrushScope::NotedColors{});
    const auto hoverFillOf = [&](uint64_t itemId, uint64_t visibleIndex, bool hovered, bool selected) noexcept
    {
        const float rest = hovered ? 1.0f : 0.0f;
        if (! hoverFillsMove)
            return rest;
        for (size_t slot = 0u; slot < Motion::kHoverSlots; ++slot)
        {
            const Detail::AnimatedFloat& fill = _motion->hover[slot];
            if (fill.IsAtRest() || _motion->hoverItem[slot] != itemId || fill.Target() != rest)
                continue;
            if (! verifierPaint)
            {
                _motion->hoverRow[slot]     = static_cast<size_t>(visibleIndex);
                _motion->hoverPainted[slot] = ! selected;
            }
            return Detail::ShownValue(&host, fill);
        }
        return rest;
    };
    // One row record per thread, reused from paint to paint: its strings keep their storage, so a model that assigns into
    // them (rather than replacing the record) lets a repaint allocate nothing (W5.6: FX11's whole-view frames).
    thread_local TreeItemData paintItem;
    TreeItemData& item = paintItem;
    // Before each GetVisibleItem call every field goes back to its declared default, so a field the model leaves unset reads
    // as its default, never as a value a row of this or another tree left there. Strings are cleared (their storage stays: a
    // model that assigns allocates nothing). This must name every field of TreeItemData: a field added there is reset here.
    const auto resetItem = [](TreeItemData& record) noexcept
    {
        record.id = 0u;
        record.parentId.reset();
        record.text.clear();
        record.iconText.clear();
        record.badgeText.clear();
        record.tooltipText.clear();
        record.depth       = 0u;
        record.hasChildren = false;
        record.expanded    = false;
        record.badgeTone   = AdornmentTone::Accent;
        record.badgeIsDot  = false;
    };
    const Detail::ListExtents rows = TreeRows(_rowHeightDip, static_cast<uint64_t>(itemCount));
    const VisibleSpan span         = TreeVisibleSpan(rows, _verticalScrollDip, (std::max)(1.0f, contentRect.bottom - contentRect.top));
    if (! verifierPaint)
        _scrollAnchor.reset(); // the first row read below becomes the anchor
    // Rows sit at whole-row positions offset by the scroll, so after a thumb drag the first and last visible rows straddle
    // the viewport's edges: the rows, and those an expansion moves, are clipped to it so none paints over the frame or
    // outside the tree. A wholly visible row, focus ring included, lies inside the viewport and is unchanged.
    auto* const dc                   = host.GetDeviceContext();
    D2D1_MATRIX_3X2_F paintTransform = D2D1::Matrix3x2F::Identity();
    if (dc)
    {
        // W5.5: where a collapse's ghost, rendered at the change outside paint, is placed. In DIPs: under a translated subtree
        // painted at device scale (W5.13) the context's world holds the pixel scale, which DipWorld takes back out.
        D2D1_MATRIX_3X2_F world{};
        dc->GetTransform(&world);
        paintTransform         = world;
        world                  = PaintExtentAccess::DipWorld(host, world);
        const bool translation = world._11 == 1.0f && world._12 == 0.0f && world._21 == 0.0f && world._22 == 1.0f;
        if (! verifierPaint)
            _lastPaintTranslation = translation ? std::optional(D2D1::Point2F(world._31, world._32)) : std::nullopt;
        dc->PushAxisAlignedClip(contentRect, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    }
    auto popViewportClip = wil::scope_exit([dc]() noexcept
    {
        if (dc)
            dc->PopAxisAlignedClip();
    });
    // W5.5: the rows' glide after a reorder drop (ReorderGlide). A whole paint of a reorder drag records the Ready rows it draws
    // (the block comes with the drag's first one); the first whole paint after the drop's data change starts the glide: each row
    // it draws that the record holds at another place starts there (this paint draws it there). A glide frame draws each row at
    // its offset and the dragged rows last. The frame verifier's paints draw the same and change nothing.
    const bool wholePaint       = ! verifierPaint && ! PaintExtentAccess::PaintsPartOf(host, *this, paintTransform, GetBounds());
    const bool reorderDragPaint = wholePaint && IsReorderDragging() && ! animateTreeExpansion;
    if (reorderDragPaint && ! _reorderGlide)
        static_cast<void>(Detail::EnsureMotionBlock(_reorderGlide));
    ReorderGlide* const reorder   = _reorderGlide.get();
    bool reorderStarts            = false;
    bool reorderRecords           = false;
    bool reorderOverflow          = false;
    size_t reorderStarted         = 0u;
    float reorderShown            = 1.0f;
    const float reorderPixelScale = PaintExtentAccess::PixelScale(host);
    uint64_t draggedFirst = UINT64_MAX, draggedEnd = 0u;
    if (reorder)
    {
        if (! verifierPaint)
        {
            const ReorderGlide::Key key = ReorderGlide::MakeKey(*this, host);
            reorder->rowsRect           = contentRect;
            // A glide drawn under another geometry than its start's lands (a scroll, a resize, a DPI, density or row height change).
            if (reorder->IsGliding() && ! reorder->glideKey.SamePlaces(key, true))
                reorder->Land();
            if (wholePaint && reorder->changePending)
            {
                reorder->changePending = false;
                reorder->marked        = false;
                // The drop's change may have anchored the scroll offset: the rows glide from the places drawn to those on screen now.
                reorderStarts = reorder->drawnValid && reorder->drawnKey.SamePlaces(key, false) &&
                                ! Detail::StateChangeLandsAtOnce(&host, *this, MotionClass::Spatial) && ! animateTreeExpansion;
                reorder->Land();             // a glide in flight goes on from the places the record holds
                reorder->drawnValid = false; // used: a later drop needs its own drag's paint
                reorder->glideKey   = key;
            }
            else if (wholePaint)
                reorder->marked = false; // the first whole paint after a drop that no change answered
            if (reorderDragPaint && ! reorderStarts)
            {
                reorderRecords      = true;
                reorder->drawnValid = false; // until this paint ends: one cut short leaves no record
                reorder->drawnKey   = key;
                reorder->drawnCount = 0u;
            }
        }
        reorderShown = reorderStarts ? 0.0f : reorder->ShownProgress(host);
    }
    // Where row `itemId` (visible row `visibleIndex`, at rest at `restTopDip`) is drawn relative to its place; the record and the
    // glide's start on the way.
    const auto reorderOffsetOf = [&](uint64_t itemId, uint64_t visibleIndex, float restTopDip) noexcept -> float
    {
        if (! reorder)
            return 0.0f;
        float offset = 0.0f;
        if (reorderStarts)
        {
            const ReorderGlide::Place* const was = ReorderGlide::Lookup(reorder->drawn, reorder->drawnCount, itemId);
            if (was && was->top != restTopDip && reorderStarted < ReorderGlide::kRows)
            {
                reorder->moving[reorderStarted++] = ReorderGlide::Place{itemId, was->top - restTopDip, was->dragged};
                offset                            = ReorderGlide::Offset(was->top - restTopDip, reorderShown, reorderPixelScale);
                if (was->dragged)
                {
                    draggedFirst = (std::min)(draggedFirst, visibleIndex);
                    draggedEnd   = (std::max)(draggedEnd, visibleIndex + 1u);
                }
            }
        }
        else if (reorder->IsGliding())
        {
            if (const ReorderGlide::Place* const start = ReorderGlide::Lookup(reorder->moving, reorder->movingCount, itemId))
                offset = ReorderGlide::Offset(start->top, reorderShown, reorderPixelScale);
        }
        if (reorderRecords)
        {
            if (reorder->drawnCount < ReorderGlide::kRows)
                reorder->drawn[reorder->drawnCount++] =
                    ReorderGlide::Place{itemId, restTopDip, visibleIndex >= _reorderSourceIndex && visibleIndex < _reorderSubtreeEnd};
            else
                reorderOverflow = true;
        }
        return offset;
    };
    // The dragged rows a glide frame draws last, above the rows they cross: none in the paint that starts it (every row is drawn
    // where it was drawn, so none overlaps another).
    const bool reorderLifts  = reorder && ! reorderStarts && reorder->IsGliding() && reorder->draggedEnd > reorder->draggedFirst;
    const auto reorderLifted = [&](uint64_t visibleIndex) noexcept
    { return reorderLifts && visibleIndex >= reorder->draggedFirst && visibleIndex < reorder->draggedEnd; };
    // W10.3: the rows' states, one GetRowRun per run of rows in view that share one (none for a model that is not an
    // availability), and what this paint learns of the pending rows.
    ITreeRowAvailability* const availability = RowAvailability();
    // The end of the rows this paint may draw: the rows in view, further in an expansion's glide (set once its bands are sampled).
    uint64_t paintedEnd = span.endIndex;
    uint64_t runBegin   = 0u;
    ModelRowRun run{ModelRowState::Ready, 0u};
    const auto rowStateAt = [&](uint64_t visibleIndex) noexcept -> ModelRowState
    {
        if (! availability)
            return ModelRowState::Ready;
        if (visibleIndex < runBegin || visibleIndex - runBegin >= run.count)
        {
            ++Detail::Work().lists.treeRowRuns;
            const size_t maxCount = paintedEnd > visibleIndex ? static_cast<size_t>(paintedEnd - visibleIndex) : 1u;
            run                   = availability->GetRowRun(static_cast<size_t>(visibleIndex), maxCount);
            run.count             = std::clamp(run.count, size_t{1u}, maxCount); // a count beyond the asked rows is cut, as the Grid's
            runBegin              = visibleIndex;
        }
        return run.state;
    };
    const uint64_t nowMs = nowTickMs;
    bool paintedPending  = false;
    uint64_t pendingLow = 0u, pendingHigh = 0u;
    const bool showBars    = _rowState && (_rowState->episode == PendingEpisode::Shown ||
                                           (_rowState->episode == PendingEpisode::Grace && nowMs - _rowState->episodeStartMs >= kPlaceholderGraceMs));
    const float barOpacity = _rowState && _rowState->episode == PendingEpisode::Shown && policy.Allows(MotionClass::Loop)
                                 ? PlaceholderPulseOpacity(_rowState->episodeStartMs, nowMs)
                                 : 1.0f;
    if (availability && ! verifierPaint)
        _rowState->placeholderRowRects.clear();
    // One row at its layout place moved by `offsetDip`, drawn with `rowAlpha`; false when the model call failed or retired the
    // tree (the caller returns). A `lifted` row (a dragged row in a reorder glide's frame) is drawn on the tree's background.
    const auto paintRow = [&](uint64_t visibleIndex, float offsetDip, float rowAlpha, bool lifted) -> bool
    {
        resetItem(item);
        const ModelRowState state = rowStateAt(visibleIndex);
        if (! guard.IsCurrent())
            return false;
        if (! TryControlCallback([&] { model->GetVisibleItem(static_cast<size_t>(visibleIndex), item); }) || ! guard.IsCurrent())
            return false;
        if (state != ModelRowState::Ready)
        {
            DropTreeRowContent(item);
            const float rowTopDip              = TreeRowTopDip(contentRect.top, rows, visibleIndex, _verticalScrollDip) + offsetDip;
            const TreeItemLayoutMetrics layout = ComputeItemLayoutMetrics(host, contentRect, rowTopDip, item);
            if (! guard.IsCurrent())
                return false;
            if (visibleIndex == span.beginIndex && ! verifierPaint)
                _scrollAnchor = ScrollAnchor{item.id, static_cast<size_t>(visibleIndex), _modelBindingRevision};
            if (layout.rowRect.bottom <= contentRect.top || layout.rowRect.top >= contentRect.bottom)
                return true;
            Detail::NoteMotionOffsetPaint(offsetDip != 0.0f);
            const bool failed     = state == ModelRowState::Failed;
            const bool current    = _focusedItemId && _focusedItemId.value() == item.id;
            paintedTurningChevron = isTurning(item.id) || paintedTurningChevron; // its chevron (identity and structure) turns too
            if (! failed)
            {
                pendingLow     = paintedPending ? (std::min)(pendingLow, visibleIndex) : visibleIndex;
                pendingHigh    = paintedPending ? (std::max)(pendingHigh, visibleIndex) : visibleIndex;
                paintedPending = true;
                if (showBars && ! verifierPaint) // a verifier paint draws the bars and leaves their record alone
                    _rowState->placeholderRowRects.push_back(D2D1::RectF(layout.rowRect.left,
                                                                         (std::max)(layout.rowRect.top, contentRect.top),
                                                                         layout.rowRect.right,
                                                                         (std::min)(layout.rowRect.bottom, contentRect.bottom)));
            }
            const bool placeholderSelected = IsItemSelected(item.id);
            const bool placeholderHovered  = hoveredVisibleIndex && hoveredVisibleIndex.value() == static_cast<size_t>(visibleIndex);
            DrawTreePlaceholderRow(host,
                                   theme,
                                   layout,
                                   placeholderSelected,
                                   current,
                                   placeholderHovered,
                                   hoverFillOf(item.id, visibleIndex, placeholderHovered, placeholderSelected),
                                   selectionOf(item.id, visibleIndex, placeholderSelected),
                                   HasFocus(),
                                   current && HasFocus() && host.IsKeyboardFocusVisible(),
                                   ! policy.Allows(MotionClass::Spatial) ? (item.expanded ? 1.0f : 0.0f)
                                                                         : GetExpanderProgress(item.id, item.expanded, nowTickMs),
                                   rowAlpha,
                                   GetFlowDirection(),
                                   _appearance.neutralDecorations,
                                   failed,
                                   showBars,
                                   barOpacity,
                                   _rowState ? &_rowState->failedText : nullptr,
                                   FailedRowTextOf(_rowState.get()));
            return true;
        }
        ++Detail::Work().lists.treeRowContentReads;
        if (visibleIndex == span.beginIndex && ! verifierPaint)
            _scrollAnchor = ScrollAnchor{item.id, static_cast<size_t>(visibleIndex), _modelBindingRevision}; // W10.1: read anyway, kept
        const float restTopDip             = TreeRowTopDip(contentRect.top, rows, visibleIndex, _verticalScrollDip) + offsetDip;
        const float rowTopDip              = restTopDip + reorderOffsetOf(item.id, visibleIndex, restTopDip); // W5.5
        const TreeItemLayoutMetrics layout = ComputeItemLayoutMetrics(host, contentRect, rowTopDip, item);
        if (! guard.IsCurrent())
            return false;
        if (layout.rowRect.bottom <= contentRect.top || layout.rowRect.top >= contentRect.bottom)
            return true;
        Detail::NoteMotionOffsetPaint(offsetDip != 0.0f || rowTopDip != restTopDip);
        if (lifted) // W5.5: the rows a dragged row crosses do not show through it
            DrawRoundedRect(host,
                            D2D1::RectF(contentRect.left, layout.rowRect.top, contentRect.right, layout.rowRect.bottom),
                            surfaceStyle.fill,
                            D2D1::ColorF(0.f, 0.f, 0.f, 0.f),
                            0.0f);
        const bool selected        = IsItemSelected(item.id);
        const bool current         = _focusedItemId && _focusedItemId.value() == item.id;
        const bool hovered         = hoveredVisibleIndex && hoveredVisibleIndex.value() == static_cast<size_t>(visibleIndex);
        const bool keyboardFocused = current && HasFocus() && host.IsKeyboardFocusVisible();
        const float expanderProgress =
            ! policy.Allows(MotionClass::Spatial) ? (item.expanded ? 1.0f : 0.0f) : GetExpanderProgress(item.id, item.expanded, nowTickMs);
        paintedTurningChevron = isTurning(item.id) || paintedTurningChevron;
        const auto nominal    = g_treeNominalTextBox ? ComputeItemLayoutMetrics(host, contentRect, 0.0f, item) : TreeItemLayoutMetrics{};
        DrawTreeRow(host,
                    theme,
                    layout,
                    item,
                    selected,
                    current,
                    hovered,
                    hoverFillOf(item.id, visibleIndex, hovered, selected),
                    selectionOf(item.id, visibleIndex, selected),
                    HasFocus(),
                    keyboardFocused,
                    expanderProgress,
                    rowAlpha,
                    GetFlowDirection(),
                    _typographyOverride,
                    _appearance.neutralDecorations,
                    g_treeNominalTextBox ? &nominal : nullptr);
        return true;
    };
    // W5.5: the rows' glide on the shared recorder's bands. The rows between two bands' first rows form a segment that one
    // offset moves (the sum of the bands before it, sampled once per paint); a segment shows the rows of the final layout that
    // meet the viewport moved back by that offset, so a row that was below the viewport glides in and none pops. The rows a
    // band moves are clipped at the bottom of the row before its first: revealed rows slide out from under that row, and a
    // collapse's ghost slides in under it. Hit testing and UI Automation keep the final layout.
    if (animateTreeExpansion && dc && _layoutTransition->ghostContext)
    {
        // A ghost made on another device (lost, recreated or replaced) cannot be drawn: it goes, the rows still glide.
        wil::com_ptr_nothrow<ID2D1Device> frameDevice, ghostDevice;
        dc->GetDevice(frameDevice.put());
        _layoutTransition->ghostContext->GetDevice(ghostDevice.put());
        if (frameDevice.get() != ghostDevice.get())
        {
            _layoutTransition->ghost = Detail::PageSnapshot{};
            _layoutTransition->ghostContext.reset();
        }
    }
    const TreeGlideGeometry glide =
        animateTreeExpansion
            ? SampleTreeGlide(*_layoutTransition, rows, contentRect.top, _verticalScrollDip, host.DipsToPixels(1.0f), Detail::AnimationClockUs(nowTickMs))
            : TreeGlideGeometry{};
    // Round 3 (finding 5): the picture this paint draws, held for the paint. A row's model read below can end the glide (a
    // toggle that lands it, which bumps no revision the guard checks); the paint then still draws what it sampled, and never
    // reads the released glide.
    const wil::com_ptr_nothrow<ID2D1Bitmap1> ghostBitmap = glide.ghostSegment != 0u ? _layoutTransition->ghost.bitmap : nullptr;
    const size_t bandCount                               = glide.bandCount;
    const float viewportDip                              = (std::max)(1.0f, contentRect.bottom - contentRect.top);
    if (availability)
        for (size_t segment = 0u; segment < bandCount; ++segment)
            paintedEnd = (std::max)(paintedEnd,
                                    (std::min)(static_cast<uint64_t>(itemCount),
                                               TreeVisibleSpan(rows, _verticalScrollDip - glide.offsetDip[segment + 1u], viewportDip).endIndex));
    uint64_t segmentBegin = 0u;
    bool painted          = true;
    for (size_t segment = 0u; painted && segment <= bandCount; ++segment)
    {
        const uint64_t segmentEnd                  = segment < bandCount ? (std::min)(glide.bands[segment].from, static_cast<uint64_t>(itemCount)) : itemCount;
        const Detail::LayoutBandSample* const band = segment > 0u ? &glide.bands[segment - 1u] : nullptr;
        const float offsetDip                      = glide.offsetDip[segment];
        bool clipped                               = false;
        const auto popBandClip                     = wil::scope_exit([dc, &clipped]() noexcept
        {
            if (clipped)
                dc->PopAxisAlignedClip();
        });
        if (band && dc)
        {
            // M2: the largest clip top of this band and those before it (SampleTreeGlide).
            const float clipTop = (std::max)(contentRect.top, glide.clipTopDip[segment]);
            dc->PushAxisAlignedClip(D2D1::RectF(contentRect.left, clipTop, contentRect.right, contentRect.bottom), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            clipped = true;
            if (glide.ghostSegment == segment)
            {
                // The picture shows between the row above it and the rows below it: they neither overlap nor part.
                const Detail::LayoutRect& at = glide.ghostDest;
                const D2D1_RECT_F clip = D2D1::RectF(contentRect.left, clipTop, contentRect.right, (std::min)(contentRect.bottom, glide.ghostRowsBelowTop));
                // The picture is at the host's DPI: drawn at it (W5.13), so a whole-pixel place is not resampled.
                const PaintExtentAccess::HostScaleScope hostScale(host);
                Detail::NoteMotionOffsetPaint(clip.bottom > clip.top && ghostBitmap);
                if (clip.bottom > clip.top && ghostBitmap)
                    PageTransitionAccess::DrawSnapshot(
                        *dc, *ghostBitmap, D2D1::RectF(at.left, at.top, at.right, at.bottom), band->fraction * TreePictureOpacity(glide, segment - 1u), clip);
            }
        }
        if (segment == 0u)
            Detail::NoteMotionOffsetPaint(Detail::ScrollGlides(_scrollFeel.get()));
        if (segmentEnd > segmentBegin)
        {
            const VisibleSpan shown = bandCount == 0u ? span : TreeVisibleSpan(rows, _verticalScrollDip - offsetDip, viewportDip);
            const uint64_t first    = (std::max)(shown.beginIndex, segmentBegin);
            const uint64_t end      = (std::min)(shown.endIndex, segmentEnd);
            for (uint64_t visibleIndex = first; painted && visibleIndex < end; ++visibleIndex)
            {
                const float rowAlpha = TreeRowOpacity(glide, segment, visibleIndex); // M2: every band that encloses the row
                if (rowAlpha > 0.0f && ! reorderLifted(visibleIndex))
                    painted = paintRow(visibleIndex, offsetDip, rowAlpha, false);
            }
        }
        segmentBegin = segmentEnd;
    }
    // W5.5: the dragged rows of a reorder glide, last.
    if (reorderLifts)
        for (uint64_t visibleIndex = (std::max)(span.beginIndex, reorder->draggedFirst);
             painted && visibleIndex < (std::min)(span.endIndex, reorder->draggedEnd);
             ++visibleIndex)
            painted = paintRow(visibleIndex, 0.0f, 1.0f, true);
    if (! painted)
        return;
    // W5.5: the record becomes the drag's last paint's rows (more than it holds: none, so the drop lands at once), and the glide
    // this paint started moves its rows to their places from the paint's instant. A block with nothing left to do goes.
    if (reorder && ! verifierPaint)
    {
        const auto byId = [](const ReorderGlide::Place& a, const ReorderGlide::Place& b) noexcept { return a.id < b.id; };
        if (reorderRecords)
        {
            std::sort(reorder->drawn.begin(), reorder->drawn.begin() + static_cast<std::ptrdiff_t>(reorder->drawnCount), byId);
            reorder->drawnValid = ! reorderOverflow;
        }
        if (reorderStarted != 0u)
        {
            std::sort(reorder->moving.begin(), reorder->moving.begin() + static_cast<std::ptrdiff_t>(reorderStarted), byId);
            reorder->movingCount  = reorderStarted;
            reorder->draggedFirst = draggedEnd != 0u ? draggedFirst : 0u;
            reorder->draggedEnd   = draggedEnd;
            reorder->progress.Snap(0.0f);
            reorder->progress.Retarget(
                1.0f, Detail::MotionToken::SpringSpatial, Detail::AnimationClockUs(host.GetAnimationTickMs()), Detail::HostMotionPolicy(host));
            RequestMotionTicks(host);
            if (! guard.IsCurrent())
                return;
        }
        else if (_reorderGlide && _reorderGlide->Idle(*this))
            _reorderGlide.reset();
    }
    if (_appearance.drawBackground && theme.scrollEdgeFadeDip > 0.0f && ! theme.highContrast) // none in High Contrast (W5.7)
    {
        // W5.7: the edges fade over rows scrolled past them, in the tree's own background (a tree that draws none has none).
        const double fadeExtent = GetVerticalScrollableExtent();
        if (guard.IsCurrent())
            Detail::PaintScrollEdgeFades(host, contentRect, surfaceStyle.fill, theme.scrollEdgeFadeDip, _verticalScrollDip, fadeExtent);
    }
    popViewportClip.reset();
    // The fade's model call may have replaced the model (or retired the tree): then the row state below is another model's, or
    // gone, and the want this paint computed belongs to the old one.
    if (! guard.IsCurrent())
        return;
    if (availability && ! verifierPaint)
    {
        // W10.3, as the Grid: the pending episode starts at the first paint that meets a pending row and ends at the first paint
        // that meets none; the placeholders wait for its grace (one tick asked at its end) and show from the paint after it,
        // whose instant is the pulse's origin. A shown episode with pulsing bars drawn asks its next pulse step (never every
        // frame); none under reduced motion.
        if (paintedPending && _rowState->episode == PendingEpisode::None)
        {
            _rowState->episode        = PendingEpisode::Grace;
            _rowState->episodeStartMs = nowMs;
        }
        else if (paintedPending && showBars && _rowState->episode != PendingEpisode::Shown)
        {
            _rowState->episode        = PendingEpisode::Shown;
            _rowState->episodeStartMs = nowMs;
            _rowState->pulseDueMs     = 0u;
        }
        else if (! paintedPending)
        {
            _rowState->episode    = PendingEpisode::None;
            _rowState->pulseDueMs = 0u;
        }
        if (_rowState->episode == PendingEpisode::Grace)
        {
            const uint64_t graceEndMs = _rowState->episodeStartMs + kPlaceholderGraceMs;
            MotionScheduleAccess::RequestAt(host, *this, graceEndMs, false, graceEndMs);
        }
        if (_rowState->episode == PendingEpisode::Shown && ! _rowState->placeholderRowRects.empty() && policy.Allows(MotionClass::Loop))
        {
            if (_rowState->pulseDueMs == 0u)
                _rowState->pulseDueMs = _rowState->episodeStartMs + (PlaceholderPulseStep(_rowState->episodeStartMs, nowMs) + 1u) * kPlaceholderPulseStepMs;
            MotionScheduleAccess::RequestAt(host, *this, _rowState->pulseDueMs, false, 0u);
        }
        // The want: the rows in view with one viewport of rows before and after, asked when a pending row painted lies outside
        // the last want (or that want's generation is gone).
        const bool wantCurrent = _rowState->want.count != 0u && _rowState->want.generation == _modelRevision;
        const uint64_t wantEnd = static_cast<uint64_t>(_rowState->want.first) + _rowState->want.count;
        if (paintedPending && ! (wantCurrent && pendingLow >= _rowState->want.first && pendingHigh < wantEnd))
        {
            const uint64_t overscan = span.endIndex - span.beginIndex;
            const uint64_t first    = span.beginIndex > overscan ? span.beginIndex - overscan : 0u;
            const uint64_t end      = (std::min)(static_cast<uint64_t>(itemCount), span.endIndex + overscan);
            SendRowWant(RowWant{static_cast<size_t>(first), static_cast<size_t>(end - first), _modelRevision});
            if (! guard.IsCurrent())
                return;
        }
    }
    // A turning chevron or a moving hover fill shown again (its row scrolled back, expanded into view or unselected) asks for the
    // ticks it went without.
    const bool chevronShownAgain =
        ! verifierPaint && std::exchange(_paintedTurningChevron, paintedTurningChevron) != paintedTurningChevron && paintedTurningChevron;
    const bool hoverFillShownAgain =
        ! verifierPaint && ! hoverFillPaintedBefore && _motion && std::ranges::any_of(_motion->hoverPainted, [](bool painted) noexcept { return painted; });
    // W5.4: a selection look is laid on its row by the first paint after its change (or shown again), which asks for its frames.
    bool selectionShownAgain = false;
    if (_motion && ! verifierPaint)
        for (size_t slot = 0u; slot < Motion::kSelectionSlots; ++slot)
            selectionShownAgain = selectionShownAgain || (_motion->selectionPainted[slot] && ! selectionPaintedBefore[slot]);
    if (chevronShownAgain || hoverFillShownAgain || selectionShownAgain)
    {
        RequestMotionTicks(host);
        if (! guard.IsCurrent())
            return;
    }

    if (_reorderDrop.has_value() && dc)
    {
        // The drop is resolved with its row index and cleared whenever the model changes, so no id scan per paint.
        const std::optional<D2D1_RECT_F> rect = GetVisibleItemHitRect(_reorderDropIndex);
        if (! guard.IsCurrent())
            return;
        if (rect.has_value())
        {
            // The marker of a row that straddles an edge stops there too. The clip reaches 1 DIP past the viewport, inside
            // the frame's inset, so a Before or After line on the edge keeps its full 2 DIP.
            dc->PushAxisAlignedClip(InflateRect(contentRect, 0.0f, 1.0f), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            const auto popMarkerClip = wil::scope_exit([dc]() noexcept { dc->PopAxisAlignedClip(); });
            if (_reorderDrop->place == TreeDropPlace::Inside)
            {
                D2D1_COLOR_F fill = theme.accent;
                fill.a            = 0.28f;
                DrawRoundedRect(host, rect.value(), fill, theme.accent, 2.0f);
            }
            else
            {
                const float y = _reorderDrop->place == TreeDropPlace::Before ? rect->top : rect->bottom;
                const D2D1_RECT_F line =
                    D2D1::RectF(contentRect.left + 4.0f, y - 1.0f, (std::max)(contentRect.left + 8.0f, contentRect.right - 4.0f), y + 1.0f);
                DrawRoundedRect(host, line, theme.accent, theme.accent, 1.0f);
            }
        }
    }

    const double scrollableExtent = GetVerticalScrollableExtent();
    if (! guard.IsCurrent())
        return;
    if (scrollableExtent > 0.0)
    {
        const D2D1_RECT_F track                 = GetVerticalScrollbarRect();
        const bool trackHovered                 = _verticalScrollbarHotPart == ScrollbarHotPart::Track;
        const bool thumbHovered                 = _verticalScrollbarHotPart == ScrollbarHotPart::Thumb;
        const ScrollbarAnimationTargets targets = ResolveScrollbarAnimationTargets(trackHovered, thumbHovered, _dragVerticalThumb);
        // W5.4: the hot strengths in flight in the motion block, their targets at rest.
        const ResolvedScrollbarVisuals visuals =
            ResolveScrollbarVisuals(theme,
                                    targets,
                                    ShownScrollbarHot(&host, _motion ? &_motion->verticalTrackHot : nullptr, targets.track),
                                    ShownScrollbarHot(&host, _motion ? &_motion->verticalThumbHot : nullptr, targets.thumb));
        PaintScrollbar(host, track, GetVerticalThumbRect(), visuals, ResolveScrollbarVisuals(theme, targets, targets.track, targets.thumb));
    }
    // A turning chevron, moving fill or look this paint does not draw (its row scrolled out of view) asks no frames (W3.4) but
    // one tick at its settle, which lands it unseen so that the block goes.
    if (verifierPaint || ! guard.IsCurrent())
        return;
    const uint64_t unseenSettleMs = _motion ? _motion->UnseenSettleMs() : 0u;
    if (unseenSettleMs != 0u)
        MotionScheduleAccess::RequestAt(host, *this, unseenSettleMs, false, unseenSettleMs);
}

void Tree::StateMotion(const ControlHost& host, bool& loop, uint64_t& settleTickMs) const noexcept
{
    // Every Tree motion is computed from its start on the host's clock and changes pixels only (W3.4): it lands when the last
    // of them settles. Chevrons count only while the last paint drew a turning one (Tick keeps no frames for the others).
    loop         = false;
    settleTickMs = 0u;
    // W5.4: the motion block's scrollbar fields (the hot colour).
    if (_motion)
        _motion->ApplyScrollbar([&](const auto&... fields) noexcept { Detail::StateAnimatedMotion(loop, settleTickMs, fields...); });
    const MotionPolicy policy = Detail::HostMotionPolicy(host);
    // W5.4: the hover fills (spring.micro) the last paint drew moving, outside rainbow mode (where the hover lands at once).
    if (_motion && ! Detail::ColorChangesLand(host.GetTheme()) && ! (host.GetTheme().rainbowMode && ! host.GetTheme().highContrast))
        for (size_t slot = 0u; slot < Motion::kHoverSlots; ++slot)
            if (_motion->hoverPainted[slot])
                Detail::StateAnimatedMotion(loop, settleTickMs, _motion->hover[slot]);
    // W5.4: the selection looks (spring.micro) the last paint drew moving, where they do not land at once.
    if (_motion && ! TreeSelectionLooksLand(host.GetTheme()))
        for (size_t slot = 0u; slot < Motion::kSelectionSlots; ++slot)
            if (_motion->selectionPainted[slot])
                Detail::StateAnimatedMotion(loop, settleTickMs, _motion->selection[slot]);
    // The rest moves geometry: the chevrons, the rows' glides and the scroll.
    if (! policy.Allows(MotionClass::Spatial))
        return;
    // W5.4: the chevrons' fields (spring.control), while the last paint drew one turning.
    if (_paintedTurningChevron && _motion)
        Detail::StateAnimatedMotion(loop, settleTickMs, _motion->chevron[0], _motion->chevron[1], _motion->chevron[2], _motion->chevron[3]);
    // W5.5: the rows' glide after a reorder drop (spring.spatial).
    if (IsReorderGliding())
        Detail::StateAnimatedMotion(loop, settleTickMs, _reorderGlide->progress);
    if (HasActiveTreeExpansionAnimation())
    {
        // The spring's settle (572 ms for a 280 DIP band), not the landing: the glide lands at its first frame at rest, about 300
        // ms after the toggle, and Tick then asks for nothing. The unseen-motion wake in the window host reads this value as the
        // time the motion is over; the recorder offers no first-arrival time to report instead.
        settleTickMs = (std::max)(settleTickMs, (_layoutTransition->recorder.SettleUs() + 999u) / 1'000u);
    }
    if (_scrollFeel && _scrollFeel->vertical.IsMoving())
        settleTickMs = (std::max)(settleTickMs, (_scrollFeel->vertical.SettleUs() + 999u) / 1'000u);
}

void Tree::RequestMotionTicks(ControlHost& host) const noexcept
{
    bool loop             = false;
    uint64_t settleTickMs = 0u;
    StateMotion(host, loop, settleTickMs);
    MotionScheduleAccess::Request(host, *this, (std::max)(settleTickMs, host.GetAnimationTickMs()));
}

void Tree::AdvanceRowAvailability(ControlHost& host, uint64_t nowTickMs)
{
    // The grace ends: the next paint draws every pending row's placeholder and shows the episode.
    if (_rowState->episode == PendingEpisode::Grace)
    {
        const uint64_t due = _rowState->episodeStartMs + kPlaceholderGraceMs;
        if (nowTickMs >= due)
            Invalidate(host);
        else
            MotionScheduleAccess::RequestAt(host, *this, due, false, due);
    }
    // The pulse step comes due: the rows whose bars pulse are repainted alone, and their paint asks the next step. No model call,
    // no row request; each invalidation is a declared one (nothing changed for a screen reader).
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

bool Tree::Tick(ControlHost& host, uint64_t nowTickMs)
{
    if (RowAvailability())
    {
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        AdvanceRowAvailability(host, nowTickMs);
        if (lifetime.expired())
            return false;
    }
    bool scrollMoving = false;
    if (_scrollFeel && _scrollFeel->vertical.IsMoving())
    {
        // W5.7: the wheel spring, the fling and the bounce. An offset something else set lands the motion first.
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        SyncScrollMotion();
        if (lifetime.expired() || ! _scrollFeel)
            return false;
        const uint64_t nowUs = nowTickMs * 1'000u;
        _scrollFeel->vertical.Advance(nowUs, Detail::HostMotionPolicy(host));
        ApplyScrollMotion(host, nowUs);
        if (lifetime.expired())
            return false;
        scrollMoving = _scrollFeel && _scrollFeel->vertical.IsMoving();
    }
    // W5.4: the motion block's scrollbar fields (the hot colour) advance in one call, which repaints the Tree on a frame where
    // one moves and asks their next wake; under reduced motion they land. The chevrons' fields land at their landing instant
    // (at once under reduced motion) and ask no wake of their own: a chevron the last paint did not draw (its row collapsed
    // away or scrolled out of the viewport) needs no frames (W3.4), only one tick at its settle that lands it (below); the
    // paint that shows its row again asks for ticks if it still turns. Once every field rests the block goes.
    bool fieldsMoving          = false;
    bool chevronsTurning       = false;
    bool chevronLanded         = false;
    const bool chevronsPainted = _paintedTurningChevron;
    std::array<size_t, Motion::kHoverSlots> hoverRows{};
    size_t hoverRowCount = 0u;
    bool hoverFading     = false;
    std::array<size_t, Motion::kSelectionSlots> selectionRows{};
    size_t selectionRowCount = 0u;
    bool selectionFading     = false;
    if (_motion)
    {
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        _motion->ApplyScrollbar([&](auto&... fields) noexcept { Detail::LandColorsThatNeverMix(host.GetTheme(), fields...); });
        fieldsMoving = _motion->ApplyScrollbar([&](auto&... fields) noexcept { return Detail::AdvanceAnimated(*this, host, nowTickMs, fields...); });
        if (lifetime.expired())
            return false;
        if (_motion)
        {
            const uint64_t nowUs      = Detail::AnimationClockUs(nowTickMs);
            const MotionPolicy policy = Detail::HostMotionPolicy(host);
            for (Detail::AnimatedFloat& chevron : _motion->chevron)
            {
                if (chevron.IsAtRest())
                    continue;
                // One that started on a clock ahead of this one lands (as AdvanceAnimated lands a field).
                if (chevron.StartsAfter(nowUs))
                    chevron.Land();
                else
                    static_cast<void>(chevron.Advance(nowUs, policy));
                chevronsTurning = chevronsTurning || ! chevron.IsAtRest();
                chevronLanded   = chevronLanded || chevron.IsAtRest();
            }
            // W5.4: the hover fills advance the same way (they land at once under reduced motion, in High Contrast or in rainbow mode). A fill the
            // last paint drew repaints its row alone on each frame it moves and once more at its landing, then asks nothing.
            const bool hoverLands = Detail::ColorChangesLand(host.GetTheme()) || (host.GetTheme().rainbowMode && ! host.GetTheme().highContrast);
            for (size_t slot = 0u; slot < Motion::kHoverSlots; ++slot)
            {
                Detail::AnimatedFloat& fill = _motion->hover[slot];
                if (fill.IsAtRest())
                    continue;
                if (hoverLands || fill.StartsAfter(nowUs))
                    fill.Land();
                else
                    static_cast<void>(fill.Advance(nowUs, policy));
                if (_motion->hoverPainted[slot])
                {
                    hoverRows[hoverRowCount++] = _motion->hoverRow[slot];
                    hoverFading                = hoverFading || ! fill.IsAtRest();
                }
                if (fill.IsAtRest())
                    _motion->hoverPainted[slot] = false;
            }
            // W5.4: the selection looks advance the same way (they land at once where the selection does not move: reduced
            // motion, High Contrast, rainbow mode). A look the last paint drew repaints its row alone on each frame it moves and
            // once more at its landing, then asks nothing.
            const bool selectionLands = TreeSelectionLooksLand(host.GetTheme());
            for (size_t slot = 0u; slot < Motion::kSelectionSlots; ++slot)
            {
                Detail::AnimatedFloat& look = _motion->selection[slot];
                if (look.IsAtRest())
                    continue;
                if (selectionLands || look.StartsAfter(nowUs))
                    look.Land();
                else
                    static_cast<void>(look.Advance(nowUs, policy));
                if (_motion->selectionPainted[slot])
                {
                    selectionRows[selectionRowCount++] = _motion->selectionRow[slot];
                    selectionFading                    = selectionFading || ! look.IsAtRest();
                }
                if (look.IsAtRest())
                    _motion->selectionPainted[slot] = false;
            }
        }
        static_cast<void>(Detail::ReleaseMotionAtRest(*this, _motion));
    }
    // The rows of the hover fills and the selection looks that moved or landed: their rectangles alone (the whole Tree during a
    // glide).
    for (size_t at = 0u; at < hoverRowCount + selectionRowCount; ++at)
    {
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        InvalidateHoverRows(host, at < hoverRowCount ? hoverRows[at] : selectionRows[at - hoverRowCount], std::nullopt);
        if (lifetime.expired())
            return false;
    }
    // W5.5: the rows' glide after a reorder drop: each frame repaints the rows' area alone; it lands where motion lands at once.
    bool reorderGliding = false;
    {
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        reorderGliding                    = AdvanceReorderGlide(host, nowTickMs);
        if (lifetime.expired())
            return false;
    }
    // Where movements land the expansion lands here (the rest of the Tree's movements landed above); a fade goes on below.
    if (! Detail::HostMotionPolicy(host).Allows(MotionClass::Spatial))
        ClearTreeExpansionAnimation();

    // The tick at a chevron's start (the first after a pause in ticking) shows its first frame; the tick that lands it repaints
    // its end and asks for nothing more.
    bool hasActiveAnimation = chevronsTurning && chevronsPainted;
    bool needsFinalRepaint  = chevronLanded && chevronsPainted;

    if (HasActiveTreeExpansionAnimation())
    {
        // W5.5: the glide lands at its settle instant, or as soon as every band is drawn at its place (a drawer does not
        // overshoot: DrawnBandOffset); until then every frame repaints it (it moves pixels only).
        const uint64_t nowUs = Detail::AnimationClockUs(nowTickMs);
        if (_layoutTransition->recorder.Advance(nowUs, Detail::HostMotionPolicy(host)) &&
            ! DrawnBandsAtRest(_layoutTransition->recorder, nowUs, host.PixelsToDip(0.5f)))
        {
            hasActiveAnimation = true;
        }
        else
        {
            ClearTreeExpansionAnimation();
            needsFinalRepaint = true;
        }
    }

    const bool more = hasActiveAnimation || scrollMoving || fieldsMoving || hoverFading || selectionFading || reorderGliding;
    // A chevron, fill or look the last paint did not draw asks one tick at its settle, which lands it unseen and lets the block
    // go; a frame asked for anything that still moves ticks it before that.
    const uint64_t unseenSettleMs = _motion && ! more && GetHost() == &host ? _motion->UnseenSettleMs() : 0u;
    if (unseenSettleMs != 0u)
    {
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        MotionScheduleAccess::RequestAt(host, *this, unseenSettleMs, false, unseenSettleMs);
        if (lifetime.expired())
            return false;
    }

    if (hasActiveAnimation || needsFinalRepaint)
    {
        // Expander and expansion transitions paint from the tick time, including their settling frame. A motion that landed at
        // this tick asks for that one repaint and no further tick (W5.5 gate: no tick after settle).
        Invalidate(host);
    }
    return more;
}

bool Tree::OnMouseMove(ControlHost& host, D2D1_POINT_2F point, UINT /*modifiers*/)
{
    const Failure::Scope outerFailureScope;
    if (ContinueScrollPan(host, point))
    {
        return true;
    }
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    if (_dragVerticalThumb)
    {
        const D2D1_RECT_F track = GetVerticalScrollbarRect();
        if (! guard.IsCurrent())
            return false;
        const D2D1_RECT_F thumb = GetVerticalThumbHitRect();
        if (! guard.IsCurrent())
            return false;
        const float thumbHeight  = (std::max)(0.0f, thumb.bottom - thumb.top);
        const float available    = (std::max)(0.0f, (track.bottom - track.top) - thumbHeight);
        const double extent      = GetVerticalScrollableExtent();
        const double scrollStart = _verticalScrollDip;
        if (! guard.IsCurrent())
            return false;
        if (available > 0.0f && extent > 0.0)
        {
            const float thumbTop = (std::clamp)(point.y - _dragThumbOffsetDip, track.top, track.bottom - thumbHeight);
            _verticalScrollDip   = (static_cast<double>(thumbTop - track.top) / static_cast<double>(available)) * extent;
            ClampScrollOffset();
            if (! guard.IsCurrent())
                return false;
        }
        UpdateScrollbarHotState(HitInfo{.zone = HitZone::VerticalScrollbar, .onScrollbarThumb = true});
        host.ClearTooltip();
        if (! guard.IsCurrent())
            return true;
        InvalidateScrollbar(host, _verticalScrollDip != scrollStart);
        return true;
    }

    if (HasReorderArmed())
    {
        const float dx = point.x - _reorderPress.x;
        const float dy = point.y - _reorderPress.y;
        if (! IsReorderDragging() && (dx * dx) + (dy * dy) >= 16.0f)
        {
            _rowGesture = RowPointerGestureKind::ReorderDragging;
            // W5.5: an earlier drag's record is no "before" for this one (a drop's change not painted yet still needs it).
            if (_reorderGlide && ! _reorderGlide->changePending)
                _reorderGlide->drawnValid = false;
            _singleClickInvokeItemId.reset();
            host.ClearTooltip();
            if (! guard.IsCurrent())
                return true;
        }
        if (IsReorderDragging())
        {
            UpdateReorderDrop(host, point);
        }
        return true;
    }

    const ITreeModel* const model = _model;
    const HitInfo hit             = HitTestPoint(host, MakePointDip(point));
    if (! guard.IsCurrent())
        return false;
    const std::optional<size_t> previousHoveredIndex = _hoveredVisibleIndex;
    const ScrollbarHotPart previousHotPart           = _verticalScrollbarHotPart;
    UpdateScrollbarHotState(hit);
    SyncScrollbarAnimation(host);
    if (! guard.IsCurrent())
        return true;
    const std::optional<size_t> hoveredIndex =
        (hit.zone == HitZone::Item || hit.zone == HitZone::Expander) ? std::optional<size_t>(hit.visibleIndex) : std::optional<size_t>();
    _hoveredVisibleIndex = hoveredIndex;
    // A row's tooltip is anchored where the pointer entered the row, so moves within the row change no pixels.
    if (hoveredIndex.has_value() && hoveredIndex != previousHoveredIndex)
        _hoveredRowTooltipOriginDip = point;

    bool tooltipChanged   = false;
    bool tooltipRepainted = false;
    std::optional<uint64_t> hoveredItem; // the hovered row's item, when it is Ready (W5.4: its hover fill fades in with it)
    if (_hoveredVisibleIndex.has_value())
    {
        TreeItemData item;
        if (! model)
            return false;
        // W10.3: a row that is not Ready shows no tooltip; nothing of it is read.
        const bool ready = GetRowContentState(_hoveredVisibleIndex.value()) == ModelRowState::Ready;
        if (! guard.IsCurrent())
            return false;
        if (ready && (! TryControlCallback([&] { ReadTreeItem(*model, _hoveredVisibleIndex.value(), item); }) || ! guard.IsCurrent()))
            return false;
        if (ready)
        {
            ++Detail::Work().lists.treeRowContentReads;
            hoveredItem = item.id;
        }
        std::wstring tooltipText;
        if (! ready)
            tooltipText.clear(); // none
        else if (! item.tooltipText.empty())
            tooltipText = item.tooltipText;
        else if (const auto& cache = _tooltipOverflowCache;
                 cache.valid && cache.host == &host && cache.interactionRevision == host.GetInteractionRevision() &&
                 cache.typographyRevision == host.GetTypographyRevision() && cache.resourceGeneration == host.GetResourceGeneration() &&
                 cache.visibleIndex == _hoveredVisibleIndex.value() && cache.itemId == item.id && cache.text == item.text && cache.tooltipText.empty())
            tooltipText = cache.resolvedTooltipText;
        else
        {
#if DXUI_ENABLE_DIAGNOSTICS
            ++_debugTooltipGeometryCount;
#endif
            const TreeItemLayoutMetrics layout = ComputeItemLayoutMetrics(host, _hoveredVisibleIndex.value(), item);
            if (! guard.IsCurrent())
                return false;
            tooltipText = ResolveCachedTreeTooltipText(host, _hoveredVisibleIndex.value(), item, layout);
            if (! guard.IsCurrent())
                return false;
        }
        if (tooltipText.empty())
            tooltipChanged = host.BeginTooltipHideDelay();
        else
        {
            // ControlHost::SetTooltip invalidates the host when it reports a change.
            tooltipChanged   = host.SetTooltip(std::move(tooltipText), RenderEffectsAccess::MapPointOut(*this, _hoveredRowTooltipOriginDip));
            tooltipRepainted = tooltipChanged;
        }
    }
    else
    {
        tooltipChanged = host.BeginTooltipHideDelay();
    }
    if (! guard.IsCurrent())
        return true;
    if (previousHoveredIndex != _hoveredVisibleIndex)
    {
        // W5.4: the row that lost the hover fades its fill out, the row that gained it fades it in. The item of the row left is
        // the one whose fill fades in, else one read of its identity (a Ready row's; none when the change lands at once).
        const bool land                  = HoverFillLandsAtOnce(host);
        std::optional<uint64_t> leftItem = land ? std::nullopt : FadingInHoverItem();
        if (! land && ! leftItem && previousHoveredIndex && model && previousHoveredIndex.value() < model->GetVisibleItemCount() && guard.IsCurrent())
        {
            const bool ready = GetRowContentState(previousHoveredIndex.value()) == ModelRowState::Ready;
            if (! guard.IsCurrent())
                return true;
            thread_local TreeItemData leftRow; // reused: an identity read allocates nothing once its strings have storage
            if (ready && TryControlCallback([&] { ReadTreeItem(*model, previousHoveredIndex.value(), leftRow); }) && guard.IsCurrent())
                leftItem = leftRow.id;
        }
        if (! guard.IsCurrent())
            return true;
        MoveHoverFill(host, previousHoveredIndex, leftItem, _hoveredVisibleIndex, hoveredItem, land);
        if (! guard.IsCurrent())
            return true;
    }

    // A change of the hovered row alone repaints the two rows concerned; a scrollbar's hot state or a tooltip repaints the whole
    // Tree, and a tooltip the host shows repaints the host.
    if ((previousHotPart != _verticalScrollbarHotPart || tooltipChanged) && ! tooltipRepainted)
    {
        Invalidate(host);
    }
    else if (previousHoveredIndex != _hoveredVisibleIndex && ! tooltipRepainted)
    {
        InvalidateHoverRows(host, previousHoveredIndex, _hoveredVisibleIndex);
    }
    return hit.zone != HitZone::None;
}

bool Tree::OnMouseLeave(ControlHost& host)
{
    const auto lifetime        = GetLifetimeToken();
    const auto* originalHost   = GetHost();
    const bool hadHover        = _hoveredVisibleIndex.has_value();
    const bool hadHotScrollbar = _verticalScrollbarHotPart != ScrollbarHotPart::None;
    const bool hadTooltip      = host.HasTooltip();
    if (ControlModelQueryAccess::IsResettingInteractionState(host))
        LandReorderGlide(); // W5.5: a reset of the host's interaction state lands the reorder glide (no model call; the host repaints)
    if (! hadHover && ! hadHotScrollbar && ! _dragVerticalThumb && ! hadTooltip)
    {
        return false;
    }

    // A hovered row alone (no hot scrollbar part, no thumb drag) repaints only that row when the pointer leaves. Not while the
    // host resets its interaction state: the whole Tree is invalidated then, which asks the model nothing.
    const std::optional<size_t> previousHoveredIndex = _hoveredVisibleIndex;
    const bool rowHoverOnly = hadHover && ! hadHotScrollbar && ! _dragVerticalThumb && ! ControlModelQueryAccess::IsResettingInteractionState(host);
    if (hadHover)
    {
        // W5.4: the row left fades its fill out: its item is the one whose fill fades in, else one read of its identity. A reset
        // of the interaction state lands it and reads nothing.
        const bool land                  = HoverFillLandsAtOnce(host);
        std::optional<uint64_t> leftItem = land ? std::nullopt : FadingInHoverItem();
        if (! land && ! leftItem && _model)
        {
            const TreeModelQueryGuard guard(*this, lifetime, _model);
            const ITreeModel* const model = _model;
            const size_t count            = model->GetVisibleItemCount();
            const bool ready =
                guard.IsCurrent() && previousHoveredIndex.value() < count && GetRowContentState(previousHoveredIndex.value()) == ModelRowState::Ready;
            thread_local TreeItemData leftRow; // reused: an identity read allocates nothing once its strings have storage
            if (ready && guard.IsCurrent() && TryControlCallback([&] { ReadTreeItem(*model, previousHoveredIndex.value(), leftRow); }) && guard.IsCurrent())
                leftItem = leftRow.id;
            if (! guard.IsCurrent())
                return true;
        }
        if (lifetime.expired() || GetHost() != originalHost || _hoveredVisibleIndex != previousHoveredIndex)
            return true;
        MoveHoverFill(host, previousHoveredIndex, leftItem, std::nullopt, std::nullopt, land);
        if (lifetime.expired() || GetHost() != originalHost)
            return true;
    }
    _hoveredVisibleIndex.reset();
    UpdateScrollbarHotState(HitInfo{});
    SyncScrollbarAnimation(host);
    if (lifetime.expired() || GetHost() != originalHost)
        return true;
    const bool tooltipChanged = host.BeginTooltipHideDelay();
    if (lifetime.expired() || GetHost() != originalHost)
        return true;
    if (rowHoverOnly && ! tooltipChanged)
    {
        InvalidateHoverRows(host, previousHoveredIndex, std::nullopt);
    }
    else if (hadHover || hadHotScrollbar || _dragVerticalThumb || tooltipChanged)
    {
        Invalidate(host);
    }
    return true;
}

bool Tree::OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers)
{
    const Failure::Scope outerFailureScope;
    if (ArmScrollPan(host, point, rightButton, modifiers))
    {
        return true; // a touch or pen press on a row: a tap at its release, or a pan
    }
    _singleClickInvokeItemId.reset();
    TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model = _model;
    const HitInfo aimed           = HitTestPoint(host, MakePointDip(point));
    if (! guard.IsCurrent())
        return true;
    if (aimed.zone == HitZone::None)
    {
        return false;
    }
    const bool aimedAtRow = aimed.zone == HitZone::Item || aimed.zone == HitZone::Expander;
    TreeItemData aimedItem;
    if (aimedAtRow && (! model || ! TryControlCallback([&] { ReadTreeItem(*model, aimed.visibleIndex, aimedItem); }) || ! guard.IsCurrent()))
        return true;

    if (! FocusControlAndSurvive(host, *this))
    {
        return true;
    }
    // Focus handlers are application code. One that changes another control (a toolbar enabling its commands) leaves the
    // click alone; one that moves, scrolls or refreshes this tree, leaving another row under the pointer, consumes it,
    // since it would otherwise act on whatever now lies there.
    if (! guard.ResumeAfterCallback())
        return true;
    const HitInfo hit = HitTestPoint(host, MakePointDip(point));
    if (! guard.IsCurrent() || ! IsSameHitTarget(aimed, hit))
        return true;
    TreeItemData hitItem;
    if (aimedAtRow && (! TryControlCallback([&] { ReadTreeItem(*model, hit.visibleIndex, hitItem); }) || ! guard.IsCurrent() || hitItem.id != aimedItem.id))
        return true;
    UpdateScrollbarHotState(hit);
    SyncScrollbarAnimation(host);
    if (! guard.IsCurrent())
        return true;
    if (rightButton)
    {
        const bool hadReorder = HasReorderArmed();
        if (_rowGesture != RowPointerGestureKind::None || _singleClickInvokeItemId.has_value())
        {
            // A second button cancels the active row gesture: its release would otherwise drop the capture without a cancel.
            CancelRowPointerGesture(&host);
            if (! guard.IsCurrent())
                return true;
            if (hadReorder)
            {
                Invalidate(host);
                if (! guard.IsCurrent())
                    return true;
            }
        }
        return OnContextMenu(host, false, point);
    }

    if (hit.zone == HitZone::VerticalScrollbar)
    {
        const double scrollStart = _verticalScrollDip;
        if (hit.onScrollbarThumb)
        {
            const D2D1_RECT_F thumb = GetVerticalThumbHitRect();
            if (! guard.IsCurrent())
                return true;
            _dragVerticalThumb  = true;
            _dragThumbOffsetDip = point.y - thumb.top;
            SyncScrollbarAnimation(host);
        }
        else
        {
            const D2D1_RECT_F thumb = GetVerticalThumbHitRect();
            if (! guard.IsCurrent())
                return true;
            const D2D1_RECT_F contentRect = GetContentRect();
            if (! guard.IsCurrent())
                return true;
            const float viewportDip = (std::max)(1.0f, contentRect.bottom - contentRect.top);
            const float extent      = static_cast<float>(GetVerticalScrollableExtent());
            if (! guard.IsCurrent())
                return true;
            const float pageStep = ComputeScrollbarPageStepDip(GetVerticalScrollbarRect(), ScrollbarOrientation::Vertical, viewportDip, viewportDip + extent);
            _verticalScrollDip += point.y < thumb.top ? -pageStep : pageStep;
            ClampScrollOffset();
            SyncScrollbarAnimation(host);
        }
        if (! guard.IsCurrent())
            return true;
        InvalidateScrollbar(host, _verticalScrollDip != scrollStart);
        return true;
    }

    // With multi-select Shift and Ctrl are selection gestures (they never start a row drag), the expander moves the focus
    // and expands without touching the selection, and a plain press on a row of a multi-selection keeps it until the
    // release, so that the row can be dragged. Without multi-select every press selects the row alone, as it always did.
    SelectMode mode            = SelectMode::Replace;
    bool selectionGesture      = false;
    bool keepsSelectionForDrag = false;
    if (_multiSelect)
    {
        if (hit.zone == HitZone::Expander)
        {
            mode = SelectMode::FocusOnly;
        }
        else if (ModifiersContainShift(modifiers))
        {
            mode             = SelectMode::Range;
            selectionGesture = true;
        }
        else if (ModifiersContainCtrl(modifiers))
        {
            mode             = SelectMode::Toggle;
            selectionGesture = true;
        }
        else if (_reorderEnabled && _selection.GetCount() > 1u && _selection.IsSelected(hitItem.id))
        {
            mode                  = SelectMode::FocusOnly;
            keepsSelectionForDrag = true;
        }
    }
    else if (hit.zone != HitZone::Expander && ModifiersContainCtrl(modifiers) && ! ModifiersContainAlt(modifiers))
    {
        mode             = SelectMode::Toggle;
        selectionGesture = true;
    }
    if (! SelectVisibleIndex(hit.visibleIndex, mode, true))
    {
        return true;
    }
    // The selection callbacks may have refreshed the model: the rest of the gesture resolves the row by id.
    if (! guard.ResumeAfterCallback())
        return true;
    if (hit.zone == HitZone::Expander)
    {
        const std::optional<size_t> currentIndex = LookupVisibleIndex(hitItem.id);
        if (! guard.IsCurrent())
            return true;
        if (! currentIndex.has_value() || ! ToggleExpanded(currentIndex.value()))
        {
            return true;
        }
        if (! guard.ResumeAfterCallback())
            return true;
        if (Detail::HostMotionPolicy(host).Allows(MotionClass::Spatial))
        {
            RequestMotionTicks(host);
            if (! guard.IsCurrent())
                return true;
        }
    }
    else if (_reorderEnabled && hit.zone == HitZone::Item && ! selectionGesture)
    {
        // Resolved by id: the selection callback above may already have changed the model.
        _reorderSourceId    = hitItem.id;
        const bool resolved = ResolveReorderSource();
        if (! guard.IsCurrent())
            return true;
        if (resolved)
        {
            _rowGesture                = RowPointerGestureKind::ReorderArmed;
            _reorderCollapsesSelection = keepsSelectionForDrag;
            _reorderPress              = point;
            _reorderDrop.reset();
            host.CaptureMouse(this);
        }
        else
        {
            ClearReorderDrag();
        }
    }
    if (_invokeOnSingleClick && hit.zone == HitZone::Item && ! selectionGesture && ! ModifiersContainCtrl(modifiers) && ! ModifiersContainShift(modifiers) &&
        guard.IsCurrent())
    {
        _singleClickInvokeItemId = hitItem.id;
        if (_rowGesture == RowPointerGestureKind::None)
        {
            _rowGesture = RowPointerGestureKind::SingleClickInvoke;
        }
        // Native capture transfer can synchronously notify the previous owner,
        // whose callback may retire this tree. Publish state before that boundary.
        host.CaptureMouse(this);
        if (! guard.IsCurrent())
            return true;
    }
    Invalidate(host);
    return true;
}

bool Tree::OnMouseMiddleDown(ControlHost& host, D2D1_POINT_2F point, UINT modifiers)
{
    const Failure::Scope outerFailureScope;
    // W5.7 re-review L-b: a middle press stops a moving list where it is drawn (armed as a press that never pans).
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    static_cast<void>(ArmScrollPan(host, point, true, modifiers));
    if (lifetime.expired())
        return true;
    return Control::OnMouseMiddleDown(host, point, modifiers);
}

bool Tree::OnMouseDoubleClick(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers)
{
    const Failure::Scope outerFailureScope;
    // Only a primary double-click on a row has a meaning of its own. A second right-click is another press (the menu
    // opens again), and a second click on a scrollbar pages or grabs again; dropping them lost every other click.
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

    TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model = _model;
    const HitInfo aimed           = HitTestPoint(host, MakePointDip(point));
    if (! guard.IsCurrent())
        return true;
    if (aimed.zone != HitZone::Item && aimed.zone != HitZone::Expander)
    {
        return OnMouseDown(host, point, rightButton, modifiers);
    }
    TreeItemData aimedItem;
    if (! model || ! TryControlCallback([&] { ReadTreeItem(*model, aimed.visibleIndex, aimedItem); }) || ! guard.IsCurrent())
        return true;

    if (! FocusControlAndSurvive(host, *this))
    {
        return true;
    }
    // As for a press: only a focus handler that changed this tree's own layout or rows consumes the double-click.
    if (! guard.ResumeAfterCallback())
        return true;
    const HitInfo hit = HitTestPoint(host, MakePointDip(point));
    if (! guard.IsCurrent() || ! IsSameHitTarget(aimed, hit))
        return true;
    TreeItemData item;
    if (! TryControlCallback([&] { ReadTreeItem(*model, hit.visibleIndex, item); }) || ! guard.IsCurrent() || item.id != aimedItem.id)
        return true;
    // The first press of a double-click already made its selection gesture: with multi-select the second, with Ctrl or
    // Shift, only activates, so a Ctrl double-click cannot toggle the item off again.
    const bool selectionModifier = ModifiersContainCtrl(modifiers) || ModifiersContainShift(modifiers);
    if (! SelectVisibleIndex(hit.visibleIndex, _multiSelect && selectionModifier ? SelectMode::FocusOnly : SelectMode::Replace, true))
    {
        return true;
    }
    if (! guard.ResumeAfterCallback())
        return true;

    const std::optional<size_t> currentIndex = LookupVisibleIndex(item.id);
    if (! guard.IsCurrent())
        return true;
    if (! currentIndex.has_value())
    {
        return true;
    }

    TreeItemData currentItem;
    if (! TryControlCallback([&] { ReadTreeItem(*model, currentIndex.value(), currentItem); }) || ! guard.IsCurrent())
        return true;
    if (currentItem.hasChildren)
    {
        if (! ToggleExpanded(currentIndex.value()))
        {
            return true;
        }
        if (! guard.ResumeAfterCallback())
            return true;
        if (Detail::HostMotionPolicy(host).Allows(MotionClass::Spatial))
        {
            RequestMotionTicks(host);
            if (! guard.IsCurrent())
                return true;
        }
    }
    else if (_delegate && ! _invokeOnSingleClick)
    {
        Invalidate(host);
        if (! guard.IsCurrent())
            return true; // Scheduling may have retired or rebound the Tree.
        _delegate->OnTreeItemInvoked(currentItem.id);
        return true;
    }
    Invalidate(host);
    return true;
}

bool Tree::OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT /*modifiers*/)
{
    const Failure::Scope outerFailureScope;
    if (! rightButton && _scrollFeel && _scrollFeel->pan.IsActive())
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
    TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    if (rightButton)
    {
        CancelRowPointerGesture(&host);
        return false;
    }

    if (HasReorderArmed())
    {
        const bool dragged = IsReorderDragging();
        if (dragged)
        {
            // The release point decides the drop, not the last move (touch, synthetic or embedded input may differ).
            UpdateReorderDrop(host, point);
            if (! guard.IsCurrent())
                return false;
        }
        const bool commit   = dragged && _reorderDrop.has_value() && _delegate != nullptr;
        const TreeDrop drop = _reorderDrop.value_or(TreeDrop{});
        // W10.1: the scroll anchor of the drop's data change must be a row the drag does not carry. One it carries (the pressed
        // row or a row under it; when the pressed row belongs to a multiple selection, which a delegate may then move whole,
        // another selected row) would take the view to the place the rows are dropped at. It is read here, while the gesture
        // still names its rows, and forgotten before the delegate's call.
        const std::optional<uint64_t> carriedAnchorId =
            commit && _scrollAnchor && _scrollAnchor->bindingRevision == _modelBindingRevision &&
                    ((_scrollAnchor->visibleIndex >= _reorderSourceIndex && _scrollAnchor->visibleIndex < _reorderSubtreeEnd) ||
                     (_multiSelect && _selection.IsSelected(_reorderSourceId) && _selection.IsSelected(_scrollAnchor->itemId)))
                ? std::optional<uint64_t>(_scrollAnchor->itemId)
                : std::nullopt;
        // A click (not a drag) on a row of a multi-selection selects that row alone once the pointer is up.
        const bool collapse                    = ! dragged && _reorderCollapsesSelection;
        const uint64_t collapseId              = _reorderSourceId;
        const std::optional<uint64_t> invokeId = (! dragged && _invokeOnSingleClick) ? _singleClickInvokeItemId : std::nullopt;
        CancelRowPointerGesture(&host);
        if (! guard.IsCurrent())
            return false;
        if (collapse)
        {
            const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
            if (! CollapseSelectionToItem(collapseId) || selfLifetime.expired() || ! guard.ResumeAfterCallback())
            {
                return false;
            }
        }
        Invalidate(host);
        if (! guard.IsCurrent())
            return dragged; // Embedded scheduling may retire or rebind the owner.
        if (commit)
        {
            const uint64_t revisionBeforeDrop = _modelRevision;
            // W5.5: the drop is marked for the data change published inside the delegate's call, before the Tree's next
            // paint (the release's repaint above), when the drag's paints recorded the rows in view under the
            // geometry the Tree has now; the next whole paint with no change drops it.
            if (_reorderGlide)
            {
                _reorderGlide->marked = _reorderGlide->drawnValid && _reorderGlide->drawnKey.SamePlaces(ReorderGlide::MakeKey(*this, host), true) &&
                                        ! Detail::StateChangeLandsAtOnce(&host, *this, MotionClass::Spatial);
                // Not for a drop whose predecessor's change waits for its paint: the record holds the drawn places already.
                if (_reorderGlide->marked && ! _reorderGlide->changePending)
                    _reorderGlide->AddShownOffsets(host);
            }
            // W10.1: with no anchor the data change published inside the call, or before the Tree's next paint, keeps the scroll
            // offset (the clamp alone): the rows after the dragged rows close the gap, as at a drop of another row in view.
            if (carriedAnchorId && _scrollAnchor && _scrollAnchor->itemId == *carriedAnchorId)
                _scrollAnchor.reset();
            _delegate->OnTreeReorder(drop);
            // The delegate may have moved rows without publishing them: an id index built before the drop no longer answers.
            if (guard.IsBindingCurrent())
                ForgetVisibleIdIndexBuiltAt(revisionBeforeDrop);
        }
        if (invokeId.has_value() && ! guard.ResumeAfterCallback())
            return dragged;
        if (invokeId.has_value() && _delegate)
        {
            const HitInfo releaseHit = HitTestPoint(host, MakePointDip(point));
            if (! guard.IsCurrent())
                return false;
            TreeItemData releaseItem{};
            const ITreeModel* const model = _model;
            if (releaseHit.zone == HitZone::Item && model && TryControlCallback([&] { ReadTreeItem(*model, releaseHit.visibleIndex, releaseItem); }) &&
                guard.IsCurrent() && releaseItem.id == invokeId.value())
            {
                ITreeDelegate* const delegate = _delegate;
                delegate->OnTreeItemInvoked(releaseItem.id);
            }
        }
        // A click that never became a drag reports unhandled, like the tree without reordering.
        return dragged;
    }

    const bool wasDragging = _dragVerticalThumb;
    _dragVerticalThumb     = false;
    _dragThumbOffsetDip    = 0.0f;
    UpdateScrollbarHotState(HitTestPoint(host, MakePointDip(point)));
    if (! guard.IsCurrent())
        return wasDragging;
    SyncScrollbarAnimation(host);
    if (! guard.IsCurrent())
        return wasDragging;
    if (wasDragging)
    {
        InvalidateScrollbar(host, false);
        if (! guard.IsCurrent())
            return true;
    }
    const std::optional<uint64_t> invokeId = _singleClickInvokeItemId;
    CancelRowPointerGesture(&host);
    if (! guard.IsCurrent())
        return wasDragging;
    if (invokeId.has_value() && _invokeOnSingleClick && _delegate)
    {
        const HitInfo releaseHit = HitTestPoint(host, MakePointDip(point));
        if (! guard.IsCurrent())
            return wasDragging;
        TreeItemData releaseItem{};
        const ITreeModel* const model = _model;
        if (releaseHit.zone == HitZone::Item && model && TryControlCallback([&] { ReadTreeItem(*model, releaseHit.visibleIndex, releaseItem); }) &&
            guard.IsCurrent() && releaseItem.id == invokeId.value())
        {
            ITreeDelegate* const delegate = _delegate;
            delegate->OnTreeItemInvoked(releaseItem.id);
            return true;
        }
    }
    return wasDragging;
}

void Tree::OnCaptureLost(ControlHost& host)
{
    // A cancelled contact: no tap, and a pan springs back from any overscroll without a fling.
    static_cast<void>(FinishScrollPan(host, false));
    if (ControlModelQueryAccess::IsResettingInteractionState(host))
        LandReorderGlide(); // W5.5, as OnMouseLeave
    const auto lifetime      = GetLifetimeToken();
    const auto* originalHost = GetHost();
    if (HasReorderArmed())
    {
        CancelRowPointerGesture(nullptr);
        Invalidate(host);
        if (lifetime.expired() || GetHost() != originalHost)
            return;
    }
    else
    {
        CancelRowPointerGesture(nullptr);
    }
    if (_dragVerticalThumb)
    {
        _dragVerticalThumb  = false;
        _dragThumbOffsetDip = 0.0f;
        UpdateScrollbarHotState(HitInfo{});
        SyncScrollbarAnimation(host);
        if (lifetime.expired() || GetHost() != originalHost)
            return;
        Invalidate(host);
    }
}

// A repaint of the scrollbar (W8.3): a moved offset is marked as this Tree's scroll, whose record and rectangles the next
// publication reads again at once; the scrollbar's own hot, pressed and dragging state is not published. Either way the
// repaint is declared, so a scrollbar gesture never builds the whole window.
void Tree::InvalidateScrollbar(ControlHost& host, bool scrolled) noexcept
{
    if (scrolled)
        NoteAccessibilityRecordChange(*this, AccessibilityRecordAspect::Scroll);
    const AttestedInvalidation declared(&host);
    Invalidate(host);
}

// A change of the hovered row alone repaints the row that lost the hover and the row that gained it, as the Grid's hover rows
// (Grid::InvalidateHoverRows). Each row is its layout rectangle (ComputeItemLayoutMetrics) clipped to the viewport, as Paint
// clips it: the hover's fill, the focus ring (whose colour follows the fill) and every other colour the hover changes lie inside
// it, and a row out of view repaints nothing. Laid from the scroll offset, with no row read. During a glide the rows are drawn
// away from their places, so the whole Tree repaints. Declared: the hovered row is not in the Tree's accessibility record, so
// the repaint changes nothing a screen reader reads (one attestation covers one invalidation). While the host resets its
// interaction state no row is worked out, since that asks the model, which may already be gone at a detach: the whole Tree
// repaints, as it did before rows repainted alone. Every landing of a hover fill repaints through here.
void Tree::InvalidateHoverRows(ControlHost& host, std::optional<size_t> previousRow, std::optional<size_t> row) const noexcept
{
    const Failure::Scope outerFailureScope;
    if (ControlModelQueryAccess::IsResettingInteractionState(host))
    {
        Invalidate(host);
        return;
    }
    if (HasActiveTreeExpansionAnimation() || IsReorderGliding())
    {
        const AttestedInvalidation declared(&host);
        Invalidate(host);
        return;
    }
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const D2D1_RECT_F contentRect = GetContentRect();
    if (! guard.IsCurrent())
        return;
    const Detail::ListExtents rows = TreeRows(_rowHeightDip);
    for (const std::optional<size_t>& index : {previousRow, row})
    {
        if (! guard.IsCurrent()) // the first row's repaint request may have run the application's code
            return;
        if (! index)
            continue;
        const float rowTop        = TreeRowTopDip(contentRect.top, rows, static_cast<uint64_t>(*index), _verticalScrollDip);
        const D2D1_RECT_F visible = D2D1::RectF(
            contentRect.left + 2.0f, (std::max)(rowTop, contentRect.top), contentRect.right - 2.0f, (std::min)(rowTop + _rowHeightDip, contentRect.bottom));
        if (visible.right <= visible.left || visible.bottom <= visible.top)
            continue;
        const AttestedInvalidation declared(&host);
        PaintExtentAccess::InvalidateInk(host, *this, visible);
    }
}

// W5.4: a hover change lands at once (no fade) as any state change of a Tree that moves nothing does (reduced motion, before the
// first paint, no host, disabled or hidden) and in High Contrast (Detail::ColorChangeLandsAtOnce), in rainbow mode (the hovered row's text follows its fill)
// and while the host resets its interaction state (which asks the model nothing, so no row is read for an item).
bool Tree::HoverFillLandsAtOnce(const ControlHost& host) const noexcept
{
    const ThemePalette& theme = host.GetTheme();
    return Detail::ColorChangeLandsAtOnce(&host, *this) || (theme.rainbowMode && ! theme.highContrast) ||
           ControlModelQueryAccess::IsResettingInteractionState(host);
}

// The item whose hover fill fades in (the hovered row's), if one does: the row losing the hover needs no read for its item.
std::optional<uint64_t> Tree::FadingInHoverItem() const noexcept
{
    if (_motion)
        for (size_t slot = 0u; slot < Motion::kHoverSlots; ++slot)
            if (! _motion->hover[slot].IsAtRest() && _motion->hover[slot].Target() == 1.0f)
                return _motion->hoverItem[slot];
    return std::nullopt;
}

// W5.4: the row that lost the hover fades its fill out and the row that gained it fades it in, each a progress under spring.micro
// in a slot with its item: the item's own slot while it moves (a returning row continues from the fill it shows, with its
// velocity), else a free one starting from the state before, else the slot nearest its landing, landed first (its row repaints
// once at its end), so the block never grows. A row whose item is unknown (not Ready, or its read failed) shows its new state
// at once. `land`: every fill shows its state now, one landing per row whose hover changed.
void Tree::MoveHoverFill(ControlHost& host,
                         std::optional<size_t> previousRow,
                         std::optional<uint64_t> previousItem,
                         std::optional<size_t> row,
                         std::optional<uint64_t> item,
                         bool land) noexcept
{
    if (land)
    {
        for (const std::optional<size_t>& changed : {previousRow, row})
            if (changed)
                Detail::NoteMotionLanding(*this, Detail::MotionToken::SpringMicro);
        // While the host resets its interaction state it repaints the whole Tree: the landing asks for no repaint of its own. Last:
        // a request may let the application destroy the Tree.
        LandHoverFills(ControlModelQueryAccess::IsResettingInteractionState(host) ? nullptr : &host, false);
        return;
    }
    const uint64_t nowUs      = Detail::AnimationClockUs(host.GetAnimationTickMs());
    const MotionPolicy policy = Detail::HostMotionPolicy(host);
    Motion& motion            = EnsureMotion();
    std::array<std::optional<size_t>, 2u> landedRows{};
    const auto fade = [&](std::optional<size_t> visibleRow, std::optional<uint64_t> itemId, float target, std::optional<size_t>& landedRow) noexcept
    {
        if (! visibleRow)
            return;
        if (! itemId)
        {
            Detail::NoteMotionLanding(*this, Detail::MotionToken::SpringMicro);
            return;
        }
        size_t slot = Motion::kHoverSlots;
        for (size_t index = 0u; index < Motion::kHoverSlots && slot == Motion::kHoverSlots; ++index)
            if (! motion.hover[index].IsAtRest() && motion.hoverItem[index] == *itemId)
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
        if (fill.IsAtRest() || motion.hoverItem[slot] != *itemId)
            fill.Snap(1.0f - target);
        motion.hoverItem[slot]    = *itemId;
        motion.hoverRow[slot]     = *visibleRow;
        motion.hoverPainted[slot] = true; // taken as drawn until a paint says otherwise
        if (fill.StartsAfter(nowUs))
            fill.Land();
        fill.Retarget(target, Detail::MotionToken::SpringMicro, nowUs, policy);
        Detail::NoteMotion(*this, &fill, &fill, Detail::MotionToken::SpringMicro, nowUs, fill.IsAtRest(), Detail::MotionFieldKind::Scalar);
    };
    fade(previousRow, previousItem, 0.0f, landedRows[0]);
    fade(row, item, 1.0f, landedRows[1]);
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    RequestMotionTicks(host);
    if (lifetime.expired() || GetHost() != &host)
        return;
    if (landedRows[0] || landedRows[1])
        InvalidateHoverRows(host, landedRows[0], landedRows[1]);
    Detail::ReleaseMotionAtNextTick(*this, lifetime, _motion);
}

// Lands the moving hover fills (only the one fading in when `fadingInOnly`). With a host, the rows the last paint drew them on
// repaint at their end; without one the caller repaints the whole Tree.
void Tree::LandHoverFills(ControlHost* host, bool fadingInOnly) noexcept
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
        if (host && std::exchange(_motion->hoverPainted[slot], false))
            InvalidateHoverRows(*host, _motion->hoverRow[slot], std::nullopt);
        if (lifetime.expired() || ! _motion)
            return;
    }
    Detail::ReleaseMotionAtNextTick(*this, _motion);
}

// W5.4: the rows a selection change will compare. A single selection keeps its item alone. A multiple selection records the
// rows around the view, those the paint visits and one more on each side (the row a one-row scroll brings in), each with its
// item and whether it is selected, into the record on the caller's stack: no copy of the selection, no allocation. The ids
// come from `visibleIds` (every visible row in order) where the change has collected them, else from the model through one
// reused row record (a model that assigns into its strings allocates nothing). Rows around the view beyond the record, or a
// model that changes under the reads, record nothing: the change then lands at once.
Tree::SelectionBefore Tree::CaptureSelectionBefore(std::span<const uint64_t> visibleIds) const noexcept
{
    SelectionBefore before;
    before.multiSelect = _multiSelect;
    before.primary     = _selectedItemId;
    if (! _multiSelect)
        return before;
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model = _model;
    if (! model)
        return before;
    const size_t itemCount = model->GetVisibleItemCount();
    if (! guard.IsCurrent() || (! visibleIds.empty() && visibleIds.size() != itemCount))
        return before;
    const D2D1_RECT_F contentRect = GetContentRect();
    const VisibleSpan span =
        TreeVisibleSpan(TreeRows(_rowHeightDip, static_cast<uint64_t>(itemCount)), _verticalScrollDip, (std::max)(1.0f, contentRect.bottom - contentRect.top));
    const uint64_t first = span.beginIndex > 0u ? span.beginIndex - 1u : 0u;
    const uint64_t end   = (std::min)(static_cast<uint64_t>(itemCount), span.endIndex + 1u);
    if (end - first > SelectionBefore::kRows)
        return before;
    thread_local TreeItemData row;
    for (uint64_t index = first; index < end; ++index)
    {
        uint64_t itemId = 0u;
        if (! visibleIds.empty())
        {
            itemId = visibleIds[static_cast<size_t>(index)];
        }
        else
        {
            if (! TryControlCallback([&] { ReadTreeItem(*model, static_cast<size_t>(index), row); }) || ! guard.IsCurrent())
                return before;
            itemId = row.id;
        }
        const size_t at        = static_cast<size_t>(index - first);
        before.itemIds[at]     = itemId;
        before.wasSelected[at] = _selection.IsSelected(itemId);
    }
    before.firstRow  = static_cast<size_t>(first);
    before.rowCount  = static_cast<size_t>(end - first);
    before.itemCount = itemCount;
    before.recorded  = true;
    return before;
}

// W5.4: each row whose selection changed (selected now and not before, or the reverse) moves its look under spring.micro, from
// the look it shows, in a slot of the motion block with its item: the item's own slot while it moves (a row selected again
// continues from the look it shows, with its velocity), else a free one, else the slot nearest its landing, landed first. The
// rows compared are the rows in view, never the whole selection: with a single selection the row that left and the row that
// joined (two at most); with a multiple selection the rows `before` recorded that are in view after the change, at the scroll
// it made, up to the fifth that changed. A row the scroll brought in from beyond the record, like a row out of view, takes its
// look at once. A change of more rows in view than slots lands at once for every row, with the looks in flight, as does a
// multiple selection's change whose rows around the view outnumbered the record, and a change on a Tree that moves nothing.
// The application may destroy the Tree in a landing's request: the caller checks before it goes on.
// The caller repaints the whole Tree, whose paint lays each look on its row and asks for the frames of those it draws (W3.4);
// the frames after it repaint those rows alone.
void Tree::MoveSelectionLooks(const SelectionBefore& before) noexcept
{
    if (before.multiSelect != _multiSelect)
    {
        LandSelectionLooks();
        return;
    }
    std::array<uint64_t, Motion::kSelectionSlots> changedItem{};
    std::array<float, Motion::kSelectionSlots> changedTarget{};
    size_t changed  = 0u;
    const auto note = [&](uint64_t itemId, float target) noexcept
    {
        if (changed < Motion::kSelectionSlots)
        {
            changedItem[changed]   = itemId;
            changedTarget[changed] = target;
        }
        ++changed;
    };
    bool landsAll = false;
    if (! _multiSelect)
    {
        if (before.primary != _selectedItemId)
        {
            if (before.primary)
                note(*before.primary, 0.0f);
            if (_selectedItemId)
                note(*_selectedItemId, 1.0f);
        }
    }
    else if (! before.recorded)
    {
        landsAll = true;
    }
    else
    {
        const D2D1_RECT_F contentRect = GetContentRect();
        const VisibleSpan span        = TreeVisibleSpan(
            TreeRows(_rowHeightDip, static_cast<uint64_t>(before.itemCount)), _verticalScrollDip, (std::max)(1.0f, contentRect.bottom - contentRect.top));
        const uint64_t recordEnd = static_cast<uint64_t>(before.firstRow) + before.rowCount;
        const uint64_t from      = (std::max)(span.beginIndex, static_cast<uint64_t>(before.firstRow));
        const uint64_t to        = (std::min)(span.endIndex, recordEnd);
        for (uint64_t index = from; index < to && changed <= Motion::kSelectionSlots; ++index)
        {
            const size_t at       = static_cast<size_t>(index - before.firstRow);
            const bool isSelected = _selection.IsSelected(before.itemIds[at]);
            if (isSelected != before.wasSelected[at])
                note(before.itemIds[at], isSelected ? 1.0f : 0.0f);
        }
    }
    if (changed == 0u && ! landsAll)
        return;
    ControlHost* const host = GetHost();
    if (landsAll || ! host || Detail::StateChangeLandsAtOnce(host, *this, MotionClass::Fade) || TreeSelectionLooksLand(host->GetTheme()) ||
        changed > Motion::kSelectionSlots)
    {
        const size_t landings = landsAll ? 1u : changed;
        for (size_t row = 0u; row < landings; ++row)
            Detail::NoteMotionLanding(*this, Detail::MotionToken::SpringMicro);
        LandSelectionLooks(); // last: its request may let the application destroy the Tree
        return;
    }
    const uint64_t nowUs      = Detail::AnimationClockUs(host->GetAnimationTickMs());
    const MotionPolicy policy = Detail::HostMotionPolicy(*host);
    Motion& motion            = EnsureMotion();
    for (size_t at = 0u; at < changed; ++at)
    {
        const uint64_t itemId = changedItem[at];
        const float target    = changedTarget[at];
        size_t slot           = Motion::kSelectionSlots;
        for (size_t index = 0u; index < Motion::kSelectionSlots && slot == Motion::kSelectionSlots; ++index)
            if (! motion.selection[index].IsAtRest() && motion.selectionItem[index] == itemId)
                slot = index;
        for (size_t index = 0u; index < Motion::kSelectionSlots && slot == Motion::kSelectionSlots; ++index)
            if (motion.selection[index].IsAtRest())
                slot = index;
        if (slot == Motion::kSelectionSlots)
        {
            // Every slot busy: the look nearest its landing lands (the whole Tree repaints for this change).
            slot = 0u;
            for (size_t index = 1u; index < Motion::kSelectionSlots; ++index)
                if (motion.selection[index].SettleUs() < motion.selection[slot].SettleUs())
                    slot = index;
            motion.selection[slot].Land();
        }
        Detail::AnimatedFloat& look = motion.selection[slot];
        if (look.IsAtRest() || motion.selectionItem[slot] != itemId)
            look.Snap(1.0f - target);
        motion.selectionItem[slot]    = itemId;
        motion.selectionRow[slot]     = 0u;
        motion.selectionPainted[slot] = false; // the paint that follows lays it on its row and asks for its frames
        if (look.StartsAfter(nowUs))
            look.Land();
        look.Retarget(target, Detail::MotionToken::SpringMicro, nowUs, policy);
        Detail::NoteMotion(*this, &look, &look, Detail::MotionToken::SpringMicro, nowUs, look.IsAtRest(), Detail::MotionFieldKind::Scalar);
    }
}

// Asks no repaint (the caller repaints the whole Tree), only the tick that frees a block at rest: on an embedded host at rest that
// calls the application, which may destroy the Tree, so every caller checks before it goes on.
void Tree::LandSelectionLooks() noexcept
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

bool Tree::OnMouseWheel(ControlHost& host, D2D1_POINT_2F point, float wheelDelta, UINT /*modifiers*/)
{
    const Failure::Scope outerFailureScope;
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    if (! PointInRect(GetHitBounds(), point))
    {
        return false;
    }
    const double extent = GetVerticalScrollableExtent();
    if (! guard.IsCurrent() || extent <= 0.0)
        return false;

    // The user's lines per notch; one page, as Page Down moves, for "one screen at a time".
    const D2D1_RECT_F contentRect = GetContentRect();
    if (! guard.IsCurrent())
        return false;
    const float viewportDip = (std::max)(1.0f, contentRect.bottom - contentRect.top);
    // One page from the first row (W10.1): the rows are uniform, so a page holds the same rows wherever it starts.
    const size_t pageRows   = static_cast<size_t>(Detail::ListPageTarget(TreeRows(_rowHeightDip), 0u, static_cast<double>(viewportDip), true));
    const size_t wheelLines = ResolveWheelScrollLineCount(pageRows);
    if (wheelLines == 0u)
    {
        return false;
    }
    // W5.7: a notch retargets the spring toward the accumulated target; a fraction of a notch (a precision touchpad) moves at
    // once by exactly its distance. At either end nothing moves, and an enclosing scroller may take the wheel.
    Detail::ScrollFeel& feel = Detail::EnsureScrollFeel(_scrollFeel);
    Detail::SyncScrollAxis(feel.vertical, feel.verticalDrawn, _verticalScrollDip, extent, static_cast<double>(viewportDip));
    const uint64_t nowUs = host.GetAnimationTickMs() * 1'000u;
    if (! feel.vertical.Wheel(Detail::WheelScrollDip(wheelDelta, wheelLines, static_cast<double>(_rowHeightDip)),
                              Detail::IsFractionalWheelDelta(wheelDelta),
                              nowUs,
                              Detail::HostMotionPolicy(host)))
    {
        return false;
    }
    ApplyScrollMotion(host, nowUs);
    if (! guard.IsCurrent())
        return true;
    if (IsReorderDragging())
    {
        // Scrolling moves rows under a still pointer: the drop follows the row now beneath it.
        UpdateReorderDrop(host, point);
    }
    return true;
}

void Tree::ApplyScrollMotion(ControlHost& host, uint64_t nowUs) noexcept
{
    if (! _scrollFeel)
        return;
    Detail::ScrollFeel& feel = *_scrollFeel;
    const double before      = _verticalScrollDip;
    _verticalScrollDip       = feel.vertical.Value(nowUs);
    feel.verticalDrawn       = _verticalScrollDip;
    if (_verticalScrollDip != before)
    {
        // The rows on screen are the Tree's UI Automation rows: marked as this Tree's scroll (W8.3), so the repaint is a declared
        // one and the next publication, at once, re-reads this one record instead of building the whole window.
        NoteAccessibilityRecordChange(*this, AccessibilityRecordAspect::Scroll);
        {
            const AttestedInvalidation declared(&host);
            Invalidate(host);
        }
        if (IsReorderDragging())
        {
            // The spring moves rows under a still pointer at every frame: the drop indicator follows the row now beneath it
            // (W5.7 review M4), as the release would resolve it there.
            const std::weak_ptr<int> lifetime = GetLifetimeToken();
            UpdateReorderDrop(host, _reorderPointer);
            if (lifetime.expired())
                return;
        }
    }
    if (_scrollFeel && _scrollFeel->vertical.IsMoving() && GetHost() == &host)
    {
        // Pixels only, no application code: tagged motion, held while the tree cannot be seen (W3.4).
        RequestMotionTicks(host);
    }
}

void Tree::SyncScrollMotion() noexcept
{
    const Failure::Scope outerFailureScope;
    if (! _scrollFeel)
        return;
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const double extent = GetVerticalScrollableExtent();
    if (! guard.IsCurrent())
        return;
    const D2D1_RECT_F viewport = GetContentRect();
    if (! guard.IsCurrent() || ! _scrollFeel)
        return;
    Detail::SyncScrollAxis(
        _scrollFeel->vertical, _scrollFeel->verticalDrawn, _verticalScrollDip, extent, static_cast<double>((std::max)(0.0f, viewport.bottom - viewport.top)));
}

bool Tree::ArmScrollPan(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) noexcept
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
        // The capture that carried the pan ended without telling the tree: that pan is over, and the list rests in its range.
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
    if (mayPan)
    {
        const TreeModelQueryGuard guard(*this, lifetime, _model);
        const double extent = GetVerticalScrollableExtent();
        if (! guard.IsCurrent())
            return false;
        mayPan = extent > 0.0;
        if (mayPan)
        {
            const HitInfo hit = HitTestPoint(host, MakePointDip(point));
            if (! guard.IsCurrent())
                return false;
            mayPan = hit.zone == HitZone::Item || hit.zone == HitZone::Expander;
        }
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

bool Tree::ContinueScrollPan(ControlHost& host, D2D1_POINT_2F point) noexcept
{
    if (! _scrollFeel || ! _scrollFeel->pan.IsActive())
        return false;
    const PointerDetails& details = host.GetPointerDetails();
    if (details.device == PointerDevice::Mouse || details.id != _scrollFeel->pan.pointerId)
        return false;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    if (_scrollFeel->pan.IsPending())
    {
        // The deferred press has no move. Past the slop sideways (the tree pans only vertically; a touch drag never reorders
        // rows) it is no tap any more.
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
        host.ClearTooltip();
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

int Tree::FinishScrollPan(ControlHost& host, bool lifted) noexcept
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
bool Tree::OnKeyDown(ControlHost& host, UINT virtualKey, UINT modifiers)
{
    const Failure::Scope outerFailureScope;
    bool handledKey = _multiSelect && ModifiersContainCtrl(modifiers) && ! ModifiersContainAlt(modifiers) && virtualKey == 'A';
    switch (virtualKey)
    {
        case VK_UP:
        case VK_DOWN:
        case VK_HOME:
        case VK_END:
        case VK_PRIOR:
        case VK_NEXT:
        case VK_LEFT:
        case VK_RIGHT:
        case VK_RETURN:
        case VK_SPACE: handledKey = true; break;
        default: break;
    }
    if (_scrollFeel && (_scrollFeel->pan.IsActive() || (handledKey && _scrollFeel->vertical.IsMoving())))
    {
        // W5.7: every key ends a pan (its contact moves nothing after it); a key that moves the selection or the view also
        // stops a wheel spring or a fling, so it moves at once from where the content is drawn, inside the range. A modifier
        // alone or any other key the tree does not handle leaves a spring or a fling alone.
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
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
    if (virtualKey == VK_ESCAPE && (_rowGesture != RowPointerGestureKind::None || _singleClickInvokeItemId.has_value()))
    {
        const auto lifetime      = GetLifetimeToken();
        const auto* originalHost = GetHost();
        const bool wasReorder    = HasReorderArmed();
        CancelRowPointerGesture(&host);
        if (lifetime.expired() || GetHost() != originalHost)
            return true;
        if (wasReorder)
            Invalidate(host);
        return true;
    }

    TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model = _model;
    if (! model)
    {
        return false;
    }
    const size_t modelItemCount = model->GetVisibleItemCount();
    if (! guard.IsCurrent() || modelItemCount == 0u)
        return false;

    if (_multiSelect && ModifiersContainCtrl(modifiers) && ! ModifiersContainAlt(modifiers) && virtualKey == 'A')
    {
        return OnSelectAll(host);
    }

    // Host navigation and modifier keys must leave an empty selection alone.
    if (! handledKey)
        return false;

    if (IsRightToLeft() && (virtualKey == VK_LEFT || virtualKey == VK_RIGHT))
    {
        virtualKey = virtualKey == VK_LEFT ? VK_RIGHT : VK_LEFT;
    }

    // With multi-select a movement key with Shift extends the selection from the anchor, and with Ctrl moves the focus
    // alone (Ctrl+Space then toggles the item it reached). Without it modifiers change nothing: a movement selects.
    SelectMode moveMode = SelectMode::Replace;
    if (_multiSelect)
    {
        moveMode = ModifiersContainShift(modifiers) ? SelectMode::Range : (ModifiersContainCtrl(modifiers) ? SelectMode::FocusOnly : SelectMode::Replace);
    }

    const auto landOn = [this, &host, &guard](size_t visibleIndex, SelectMode mode) -> bool
    {
        if (! SelectVisibleIndex(visibleIndex, mode, true))
        {
            return true;
        }
        if (! FocusControlAndSurvive(host, *this))
        {
            return true;
        }
        if (! guard.ResumeAfterCallback())
            return true;
        Invalidate(host);
        return true;
    };
    const auto selectAndInvalidate = [&landOn, moveMode](size_t visibleIndex) -> bool { return landOn(visibleIndex, moveMode); };

    std::optional<size_t> currentIndex = FindFocusedVisibleIndex();
    if (! guard.IsCurrent())
        return true;
    if (! currentIndex)
    {
        // The first key starts from the first row. With multi-select it only takes the focus there, so that the key's
        // own gesture (Ctrl+Space, Shift+Down) decides what is selected.
        currentIndex        = 0u;
        const bool willMove = virtualKey == VK_DOWN || virtualKey == VK_HOME || virtualKey == VK_END || virtualKey == VK_PRIOR || virtualKey == VK_NEXT;
        const SelectMode initialMode = _multiSelect || willMove ? SelectMode::FocusOnly : SelectMode::Replace;
        if (! SelectVisibleIndex(currentIndex.value(), initialMode, initialMode == SelectMode::Replace))
        {
            return true;
        }
        if (! guard.ResumeAfterCallback())
            return true;
        currentIndex = FindFocusedVisibleIndex();
        if (! guard.IsCurrent() || ! currentIndex)
            return true;
    }

    // Movement keys need only the focused row's index; the others act on its item, read once.
    const bool actsOnItem = virtualKey == VK_LEFT || virtualKey == VK_RIGHT || virtualKey == VK_RETURN || virtualKey == VK_SPACE;
    TreeItemData item;
    if (actsOnItem && (! TryControlCallback([&] { ReadTreeItem(*model, currentIndex.value(), item); }) || ! guard.IsCurrent()))
        return true;
    const size_t itemCount = model->GetVisibleItemCount();
    if (! guard.IsCurrent())
        return true;
    // A page away (W10.1): at least one row, exactly floor(viewport / row height) rows, clamped to the list.
    const double pageViewportDip = static_cast<double>((std::max)(1.0f, GetContentRect().bottom - GetContentRect().top));
    if (! guard.IsCurrent())
        return true;
    const Detail::ListExtents rows = TreeRows(_rowHeightDip, static_cast<uint64_t>(itemCount));
    const auto pageTarget          = [&](bool forward) noexcept
    { return static_cast<size_t>(Detail::ListPageTarget(rows, static_cast<uint64_t>(currentIndex.value()), pageViewportDip, forward)); };

    switch (virtualKey)
    {
        case VK_UP: return currentIndex.value() > 0u ? selectAndInvalidate(currentIndex.value() - 1u) : true;
        case VK_DOWN: return currentIndex.value() + 1u < itemCount ? selectAndInvalidate(currentIndex.value() + 1u) : true;
        case VK_HOME: return selectAndInvalidate(0u);
        case VK_END: return selectAndInvalidate(itemCount - 1u);
        case VK_PRIOR: return selectAndInvalidate(pageTarget(false));
        case VK_NEXT: return selectAndInvalidate(pageTarget(true));
        case VK_LEFT:
            if (item.hasChildren && item.expanded)
            {
                if (! ToggleExpanded(currentIndex.value()))
                {
                    return true;
                }
                if (! guard.ResumeAfterCallback())
                    return true;
                if (Detail::HostMotionPolicy(host).Allows(MotionClass::Spatial))
                {
                    RequestMotionTicks(host);
                    if (! guard.IsCurrent())
                        return true;
                }
                Invalidate(host);
                return true;
            }
            if (item.parentId)
            {
                if (const std::optional<size_t> parentIndex = LookupVisibleIndex(item.parentId.value()))
                {
                    if (! guard.IsCurrent())
                        return true;
                    return selectAndInvalidate(parentIndex.value());
                }
                if (! guard.IsCurrent())
                    return true;
            }
            return true;
        case VK_RIGHT:
            if (item.hasChildren && ! item.expanded)
            {
                if (! ToggleExpanded(currentIndex.value()))
                {
                    return true;
                }
                if (! guard.ResumeAfterCallback())
                    return true;
                if (Detail::HostMotionPolicy(host).Allows(MotionClass::Spatial))
                {
                    RequestMotionTicks(host);
                    if (! guard.IsCurrent())
                        return true;
                }
                Invalidate(host);
                return true;
            }
            if (item.hasChildren && item.expanded && currentIndex.value() + 1u < itemCount)
            {
                TreeItemData nextItem;
                if (! TryControlCallback([&] { ReadTreeItem(*model, currentIndex.value() + 1u, nextItem); }) || ! guard.IsCurrent())
                    return true;
                if (nextItem.parentId && nextItem.parentId.value() == item.id)
                {
                    return selectAndInvalidate(currentIndex.value() + 1u);
                }
            }
            return true;
        case VK_RETURN:
        case VK_SPACE:
            if (virtualKey == VK_SPACE && ModifiersContainCtrl(modifiers) && ! ModifiersContainAlt(modifiers))
            {
                return landOn(currentIndex.value(), SelectMode::Toggle);
            }
            if (virtualKey == VK_SPACE && _invokeOnSingleClick)
                return true;
            if (_delegate)
            {
                _delegate->OnTreeItemInvoked(item.id);
            }
            return true;
        default: return false;
    }
}

bool Tree::OnChar(ControlHost& host, wchar_t ch, UINT modifiers)
{
    const Failure::Scope outerFailureScope;
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model = _model;
    if (! model || ch < 0x20)
    {
        return false;
    }
    const size_t itemCount = model->GetVisibleItemCount();
    if (! guard.IsCurrent() || itemCount == 0u)
        return false;
    if (ModifiersContainCtrl(modifiers) && ! ModifiersContainAlt(modifiers))
    {
        return false; // Ctrl+Space (toggle) sends a space character too: a Ctrl chord is a command, not typeahead.
    }

    const uint64_t nowTickMs = GetTickCount64();
    if (_typeaheadBuffer.empty() || nowTickMs - _lastTypeaheadTickMs > kTypeaheadResetMs)
    {
        _typeaheadBuffer.clear();
    }
    _lastTypeaheadTickMs = nowTickMs;
    _typeaheadBuffer.push_back(ch);

    if (const std::optional<size_t> matchIndex = FindNextTypeaheadMatch(_typeaheadBuffer))
    {
        if (! SelectVisibleIndex(matchIndex.value(), true))
        {
            return true;
        }
        Invalidate(host);
        return true;
    }

    if (_typeaheadBuffer.size() > 1u)
    {
        _typeaheadBuffer.assign(1u, ch);
        if (const std::optional<size_t> matchIndex = FindNextTypeaheadMatch(_typeaheadBuffer))
        {
            if (! SelectVisibleIndex(matchIndex.value(), true))
            {
                return true;
            }
            Invalidate(host);
            return true;
        }
    }

    return false;
}

bool Tree::OnContextMenu(ControlHost& host, bool keyboardInvocation, D2D1_POINT_2F pointDip)
{
    const Failure::Scope outerFailureScope;
    TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model = _model;
    if (! model || ! _delegate)
    {
        return false;
    }
    const size_t itemCount = model->GetVisibleItemCount();
    if (! guard.IsCurrent() || itemCount == 0u)
        return false;

    size_t visibleIndex     = 0u;
    D2D1_POINT_2F anchorDip = pointDip;
    if (keyboardInvocation)
    {
        visibleIndex = FindFocusedVisibleIndex().value_or(0u);
        if (! guard.IsCurrent())
            return true;
        const double previousScrollDip = _verticalScrollDip;
        EnsureVisibleIndex(visibleIndex);
        if (! guard.IsCurrent())
            return true;
        if (_verticalScrollDip != previousScrollDip)
        {
            Invalidate(host);
            if (! guard.IsCurrent())
                return true;
        }

        const D2D1_RECT_F contentRect = GetContentRect();
        if (! guard.IsCurrent())
            return true;
        const float rowTop    = TreeRowTopDip(contentRect.top, TreeRows(_rowHeightDip), visibleIndex, _verticalScrollDip);
        const float rowBottom = rowTop + _rowHeightDip;
        const float minX      = contentRect.left + 4.0f;
        const float maxX      = (std::max)(minX, contentRect.right - 4.0f);
        const float minY      = contentRect.top + 4.0f;
        const float maxY      = (std::max)(minY, contentRect.bottom - 4.0f);
        const float startX    = IsRightToLeft() ? GetBounds().right - 16.0f : GetBounds().left + 16.0f;
        anchorDip             = D2D1::Point2F((std::clamp)(startX, minX, maxX), (std::clamp)((rowTop + rowBottom) * 0.5f, minY, maxY));
    }
    else
    {
        const HitInfo hit = HitTestPoint(host, MakePointDip(pointDip));
        if (! guard.IsCurrent())
            return false;
        if (hit.zone != HitZone::Item && hit.zone != HitZone::Expander)
        {
            return false;
        }

        visibleIndex = hit.visibleIndex;
    }

    TreeItemData item;
    if (! TryControlCallback([&] { ReadTreeItem(*model, visibleIndex, item); }) || ! guard.IsCurrent())
        return true;
    const POINT screenPoint = ResolveContextMenuAnchor(host, false, anchorDip);

    if (! keyboardInvocation)
    {
        const std::optional<uint64_t> previousSelection = _selectedItemId;
        // A right-click on a row of a multi-selection keeps it, so the command it opens applies to the selection (the
        // delegate compares the item with GetSelectedItemIds); any other row is selected alone first.
        const SelectMode mode = (_multiSelect && _selection.GetCount() > 1u && _selection.IsSelected(item.id)) ? SelectMode::FocusOnly : SelectMode::Replace;
        if (! SelectVisibleIndex(visibleIndex, mode, true))
        {
            return true;
        }
        if (_multiSelect || _selectedItemId != previousSelection)
        {
            Invalidate(host);
        }
        // The selection callbacks are application code; the menu opens for the same item, found again by id.
        if (! guard.ResumeAfterCallback())
            return true;
    }

    if (! _delegate)
        return true;
    const bool itemPresent = LookupVisibleIndex(item.id).has_value();
    if (! guard.IsCurrent() || ! itemPresent)
        return true;

    _delegate->OnTreeContextMenu(item.id, screenPoint);
    return true;
}

float Tree::MeasureCachedBadgeTextWidthDip(const ControlHost& host, std::wstring_view badgeText) const noexcept
{
    auto* textFormat = host.GetTextFormat(FontRole::Small);
    for (const TreeBadgeWidthCacheEntry& entry : _badgeWidthCache)
    {
        if (entry.text == badgeText && entry.textFormat.get() == textFormat)
        {
            return entry.widthDip;
        }
    }

    const float widthDip = MeasureSingleLineTextWidthDip(&host, badgeText, FontRole::Small);
    if (Debug::Perf::IsCaptureEnabled())
    {
        Debug::Perf::Emit(L"dxui.tree.badge_width_cache_miss_count", L"", 0u, 1u, static_cast<uint64_t>(_badgeWidthCache.size()), S_OK);
    }
    if (_badgeWidthCache.size() >= kTreeBadgeWidthCacheMaxEntries)
    {
        _badgeWidthCache.erase(_badgeWidthCache.begin());
    }
    _badgeWidthCache.push_back(
        TreeBadgeWidthCacheEntry{.text = std::wstring(badgeText), .textFormat = wil::com_ptr<IDWriteTextFormat>(textFormat), .widthDip = widthDip});
    return widthDip;
}

std::wstring Tree::ResolveCachedTreeTooltipText(const ControlHost& host,
                                                size_t visibleIndex,
                                                const TreeItemData& item,
                                                const TreeItemLayoutMetrics& layout) const
{
    const float availableWidthDip      = (std::max)(0.0f, layout.textRect.right - layout.textRect.left);
    const DWRITE_FONT_WEIGHT rowWeight = _typographyOverride && _focusedItemId == std::optional<uint64_t>(item.id)
                                             ? _typographyOverride->currentFontWeight
                                             : (_typographyOverride ? _typographyOverride->fontWeight : DWRITE_FONT_WEIGHT_NORMAL);
    auto* textFormat                   = _typographyOverride ? host.GetTextFormat(FontRole::Body,
                                                                                  _typographyOverride->fontSizeDip,
                                                                                  rowWeight,
                                                                                  DWRITE_TEXT_ALIGNMENT_LEADING,
                                                                                  DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                                                                                  false,
                                                                                  ResolveReadingDirection(GetFlowDirection()))
                                                             : host.GetTextFormat(FontRole::Body);
    TreeTooltipOverflowCache& cache    = _tooltipOverflowCache;
    if (cache.valid && cache.visibleIndex == visibleIndex && cache.itemId == item.id && cache.text == item.text && cache.tooltipText == item.tooltipText &&
        cache.textFormat.get() == textFormat && cache.availableWidthDip == availableWidthDip)
    {
        cache.host                = &host;
        cache.interactionRevision = host.GetInteractionRevision();
        cache.typographyRevision  = host.GetTypographyRevision();
        cache.resourceGeneration  = host.GetResourceGeneration();
        return cache.resolvedTooltipText;
    }

    std::wstring resolvedTooltipText;
    if (! item.tooltipText.empty())
    {
        resolvedTooltipText = item.tooltipText;
    }
    else if (availableWidthDip > 0.0f && ! item.text.empty())
    {
        float textWidthDip = MeasureSingleLineTextWidthDip(&host, item.text, FontRole::Body);
        if (_typographyOverride)
        {
            if (auto* factory = host.GetWriteFactory())
            {
                wil::com_ptr<IDWriteTextLayout> measuredLayout;
                if (SUCCEEDED(CountedCreateTextLayout(factory,
                                                      item.text.data(),
                                                      static_cast<UINT32>(item.text.size()),
                                                      textFormat,
                                                      (std::numeric_limits<float>::max)(),
                                                      (std::numeric_limits<float>::max)(),
                                                      measuredLayout.put())) &&
                    measuredLayout)
                {
                    DWRITE_TEXT_METRICS metrics{};
                    if (SUCCEEDED(measuredLayout->GetMetrics(&metrics)))
                        textWidthDip = metrics.widthIncludingTrailingWhitespace;
                }
            }
        }
        if (textWidthDip > (availableWidthDip + 0.5f))
        {
            resolvedTooltipText = item.text;
        }
    }

    if (Debug::Perf::IsCaptureEnabled())
    {
        Debug::Perf::Emit(L"dxui.tree.tooltip_overflow_cache_miss_count", L"", 0u, 1u, resolvedTooltipText.empty() ? 0u : 1u, S_OK);
    }
    cache.valid               = true;
    cache.visibleIndex        = visibleIndex;
    cache.itemId              = item.id;
    cache.text                = item.text;
    cache.tooltipText         = item.tooltipText;
    cache.textFormat          = textFormat;
    cache.availableWidthDip   = availableWidthDip;
    cache.resolvedTooltipText = resolvedTooltipText;
    cache.host                = &host;
    cache.interactionRevision = host.GetInteractionRevision();
    cache.typographyRevision  = host.GetTypographyRevision();
    cache.resourceGeneration  = host.GetResourceGeneration();
    return cache.resolvedTooltipText;
}

TreeItemLayoutMetrics Tree::ComputeItemLayoutMetrics(const ControlHost& host, size_t visibleIndex, const TreeItemData& item) const noexcept
{
    // Paint, input, tooltip and accessibility geometry share exactly one row layout.
    const float rowTop = TreeRowTopDip(GetBounds().top + kTreeContentInsetDip, TreeRows(_rowHeightDip), visibleIndex, _verticalScrollDip);
    return ComputeItemLayoutMetrics(host, rowTop, item);
}

namespace
{
[[nodiscard]] D2D1_RECT_F ExpanderLane(D2D1_RECT_F content, float rowTop, float rowHeight, float indent, uint32_t depth, bool reserve, bool rtl) noexcept
{
    const float left  = content.left + 8.0f + static_cast<float>(depth) * indent;
    const float width = reserve ? 16.0f : 12.0f;
    D2D1_RECT_F rect  = D2D1::RectF(left, rowTop + 6.0f, left + width, rowTop + rowHeight - 6.0f);
    if (rtl)
    {
        rect.left  = content.left + content.right - (left + width);
        rect.right = rect.left + width;
    }
    return rect;
}
} // namespace

TreeItemLayoutMetrics Tree::ComputeItemLayoutMetrics(const ControlHost& host, float rowTopDip, const TreeItemData& item) const noexcept
{
    const Failure::Scope outerFailureScope;
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const D2D1_RECT_F contentRect = GetContentRect();
    return guard.IsCurrent() ? ComputeItemLayoutMetrics(host, contentRect, rowTopDip, item) : TreeItemLayoutMetrics{};
}

TreeItemLayoutMetrics Tree::ComputeItemLayoutMetrics(const ControlHost& host,
                                                     const D2D1_RECT_F& contentRect,
                                                     float rowTopDip,
                                                     const TreeItemData& item) const noexcept
{
    TreeItemLayoutMetrics metrics{};
    if (contentRect.right <= contentRect.left || contentRect.bottom <= contentRect.top)
        return metrics;
    metrics.rowRect     = D2D1::RectF(contentRect.left + 2.0f, rowTopDip, contentRect.right - 2.0f, rowTopDip + _rowHeightDip);
    metrics.hasExpander = item.hasChildren && _appearance.showExpanders;
    metrics.hasIcon     = ! item.iconText.empty();
    metrics.hasBadge    = ! item.badgeText.empty();

    float contentLeft = contentRect.left + 8.0f + (static_cast<float>(item.depth) * _indentDip);
    if (metrics.hasExpander || _appearance.reserveExpanderSpace)
    {
        metrics.expanderRect = ExpanderLane(contentRect, rowTopDip, _rowHeightDip, _indentDip, item.depth, _appearance.reserveExpanderSpace, false);
        contentLeft          = metrics.expanderRect.right + (_appearance.reserveExpanderSpace ? 6.f : 4.f);
    }

    if (metrics.hasIcon)
    {
        const float iconTop = metrics.rowRect.top + (std::max)(2.0f, (_rowHeightDip - 18.0f) * 0.5f);
        metrics.iconRect    = D2D1::RectF(contentLeft, iconTop, contentLeft + 18.0f, (std::min)(metrics.rowRect.bottom - 2.0f, iconTop + 18.0f));
        contentLeft         = metrics.iconRect.right + (_appearance.reserveExpanderSpace ? 6.f : 4.f);
    }

    float contentRight = contentRect.right - 8.0f;
    if (metrics.hasBadge)
    {
        const float badgeTextWidth = item.badgeIsDot ? 0.f : MeasureCachedBadgeTextWidthDip(host, item.badgeText);
        const float badgeWidth     = item.badgeIsDot ? 8.f
                                                     : (std::clamp)(badgeTextWidth + kTreeBadgeHorizontalPaddingDip,
                                                                    kTreeBadgeMinWidthDip,
                                                                    (std::max)(kTreeBadgeMinWidthDip, contentRect.right - contentRect.left - 16.0f));
        const float badgeHeight    = item.badgeIsDot ? 8.f : (std::min)(kTreeBadgeMaxHeightDip, (std::max)(kTreeBadgeMinHeightDip, _rowHeightDip - 10.0f));
        const float badgeTop       = metrics.rowRect.top + (std::max)(2.0f, (_rowHeightDip - badgeHeight) * 0.5f);
        const float badgeLeft      = (std::max)(contentLeft + 20.0f, contentRight - badgeWidth);
        metrics.badgeRect          = D2D1::RectF(badgeLeft, badgeTop, contentRight, badgeTop + badgeHeight);
        contentRight               = metrics.badgeRect.left - 8.0f;
    }

    metrics.textRect = D2D1::RectF(contentLeft, metrics.rowRect.top, (std::max)(contentLeft, contentRight), metrics.rowRect.bottom);
    if (IsRightToLeft())
    {
        const auto mirrorRect = [&contentRect](D2D1_RECT_F& rect) noexcept
        {
            if (rect.right > rect.left)
            {
                const float left = contentRect.left + contentRect.right - rect.right;
                rect.right       = contentRect.left + contentRect.right - rect.left;
                rect.left        = left;
            }
        };
        mirrorRect(metrics.rowRect);
        mirrorRect(metrics.expanderRect);
        mirrorRect(metrics.iconRect);
        mirrorRect(metrics.badgeRect);
        mirrorRect(metrics.textRect);
    }
    return metrics;
}

Tree::HitInfo Tree::HitTestPoint(const ControlHost& /*host*/, PointDip pointDip) const noexcept
{
    const Failure::Scope outerFailureScope;
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model = _model;
    const D2D1_POINT_2F point     = pointDip.AsD2D();
    if (! model)
    {
        return {};
    }
    const size_t itemCount = model->GetVisibleItemCount();
    if (! guard.IsCurrent() || itemCount == 0u || ! PointInRect(GetHitBounds(), point))
    {
        return {};
    }

    const D2D1_RECT_F scrollbarRect = GetVerticalScrollbarRect();
    if (! guard.IsCurrent())
    {
        return {};
    }
    if (scrollbarRect.right > scrollbarRect.left && PointInRect(scrollbarRect, point))
    {
        HitInfo hit;
        hit.zone                    = HitZone::VerticalScrollbar;
        hit.rectDip                 = scrollbarRect;
        const D2D1_RECT_F thumbRect = GetVerticalThumbHitRect();
        if (! guard.IsCurrent())
        {
            return {};
        }
        hit.onScrollbarThumb = PointInRect(thumbRect, point);
        return hit;
    }

    const D2D1_RECT_F contentRect = GetContentRect();
    if (! guard.IsCurrent() || ! PointInRect(contentRect, point))
    {
        return {};
    }

    // The row under the point is the list's ItemAt, the inverse of the TopOf that placed it, so paint and hit test agree at
    // every row boundary (W10.1).
    const double offsetDip         = static_cast<double>(point.y - contentRect.top) + _verticalScrollDip;
    const Detail::ListExtents rows = TreeRows(_rowHeightDip, static_cast<uint64_t>(itemCount));
    if (offsetDip < 0.0 || offsetDip >= rows.Total())
    {
        return {};
    }

    const size_t visibleIndex = static_cast<size_t>(rows.ItemAt(offsetDip).index);

    TreeItemData item;
    if (! TryControlCallback([&] { ReadTreeItem(*model, visibleIndex, item); }) || ! guard.IsCurrent())
        return {};

    const float rowTop = TreeRowTopDip(contentRect.top, rows, visibleIndex, _verticalScrollDip);
    HitInfo hit;
    hit.zone         = HitZone::Item;
    hit.visibleIndex = visibleIndex;
    hit.rectDip      = D2D1::RectF(contentRect.left, rowTop, contentRect.right, rowTop + _rowHeightDip);

    if (item.hasChildren && _appearance.showExpanders &&
        PointInRect(ExpanderLane(contentRect, rowTop, _rowHeightDip, _indentDip, item.depth, _appearance.reserveExpanderSpace, IsRightToLeft()), point))
    {
        hit.zone = HitZone::Expander;
    }
    return hit;
}

bool Tree::IsSameHitTarget(const HitInfo& before, const HitInfo& after) noexcept
{
    // The same part of the same row at the same place: the tree itself neither moved, scrolled nor changed its rows.
    return before.zone == after.zone && before.visibleIndex == after.visibleIndex && before.onScrollbarThumb == after.onScrollbarThumb &&
           before.rectDip.left == after.rectDip.left && before.rectDip.top == after.rectDip.top && before.rectDip.right == after.rectDip.right &&
           before.rectDip.bottom == after.rectDip.bottom;
}

size_t Tree::GetFirstVisibleItemIndex() const noexcept
{
    const Failure::Scope outerFailureScope;
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model = _model;
    if (! model)
    {
        return 0u;
    }
    const size_t itemCount = model->GetVisibleItemCount();
    if (! guard.IsCurrent() || itemCount == 0u || _rowHeightDip <= 0.0f)
    {
        return 0u;
    }

    // The row at the offset, the last one at or past the end (W10.1).
    return static_cast<size_t>(TreeRows(_rowHeightDip, static_cast<uint64_t>(itemCount)).ItemAt((std::max)(0.0, _verticalScrollDip)).index);
}

std::optional<D2D1_RECT_F> Tree::GetVisibleItemHitRect(size_t visibleIndex) const noexcept
{
    const Failure::Scope outerFailureScope;
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model = _model;
    if (! model)
    {
        return std::nullopt;
    }
    const size_t itemCount = model->GetVisibleItemCount();
    if (! guard.IsCurrent() || visibleIndex >= itemCount || _rowHeightDip <= 0.0f)
    {
        return std::nullopt;
    }

    const D2D1_RECT_F contentRect = GetContentRect();
    if (! guard.IsCurrent() || contentRect.right <= contentRect.left || contentRect.bottom <= contentRect.top)
    {
        return std::nullopt;
    }

    const float rowTop = TreeRowTopDip(contentRect.top, TreeRows(_rowHeightDip, static_cast<uint64_t>(itemCount)), visibleIndex, _verticalScrollDip);
    const D2D1_RECT_F rowRect =
        D2D1::RectF(contentRect.left + 2.0f, rowTop, (std::max)(contentRect.left + 2.0f, contentRect.right - 2.0f), rowTop + _rowHeightDip);
    return (rowRect.bottom >= contentRect.top && rowRect.top <= contentRect.bottom) ? std::optional<D2D1_RECT_F>{rowRect} : std::nullopt;
}

std::optional<size_t> Tree::FindVisibleItemAtPoint(D2D1_POINT_2F pointDip) const noexcept
{
    const Failure::Scope outerFailureScope;
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model = _model;
    if (! model)
    {
        return std::nullopt;
    }
    const size_t itemCount = model->GetVisibleItemCount();
    if (! guard.IsCurrent() || itemCount == 0u || _rowHeightDip <= 0.0f || ! PointInRect(GetHitBounds(), pointDip))
    {
        return std::nullopt;
    }

    const D2D1_RECT_F scrollbarRect = GetVerticalScrollbarRect();
    if (! guard.IsCurrent())
    {
        return std::nullopt;
    }
    if (scrollbarRect.right > scrollbarRect.left && PointInRect(scrollbarRect, pointDip))
    {
        return std::nullopt;
    }

    const D2D1_RECT_F contentRect = GetContentRect();
    if (! guard.IsCurrent())
    {
        return std::nullopt;
    }
    if (! PointInRect(contentRect, pointDip))
    {
        return std::nullopt;
    }

    const double offsetDip         = static_cast<double>(pointDip.y - contentRect.top) + _verticalScrollDip;
    const Detail::ListExtents rows = TreeRows(_rowHeightDip, static_cast<uint64_t>(itemCount));
    if (offsetDip < 0.0 || offsetDip >= rows.Total())
    {
        return std::nullopt;
    }
    return static_cast<size_t>(rows.ItemAt(offsetDip).index);
}

double Tree::GetVerticalScrollableExtent() const noexcept
{
    const Failure::Scope outerFailureScope;
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model = _model;
    if (! model)
    {
        return 0.0;
    }
    const size_t itemCount = model->GetVisibleItemCount();
    if (! guard.IsCurrent())
    {
        return 0.0;
    }

    const D2D1_RECT_F bounds = GetBounds();
    // The inset is outside the viewport, not a padding that scrolls with the rows.
    const float viewportHeight = (std::max)(0.0f, (bounds.bottom - bounds.top) - (2.0f * kTreeContentInsetDip));
    return Detail::ListScrollableExtent(TreeRows(_rowHeightDip, static_cast<uint64_t>(itemCount)), static_cast<double>(viewportHeight));
}

D2D1_RECT_F Tree::GetContentRect() const noexcept
{
    const Failure::Scope outerFailureScope;
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    D2D1_RECT_F contentRect   = GetBounds();
    const double scrollExtent = GetVerticalScrollableExtent();
    if (! guard.IsCurrent())
    {
        return D2D1_RECT_F{};
    }
    if (IsRightToLeft() && scrollExtent > 0.0)
    {
        contentRect.left += kScrollbarThicknessDip + kTreeContentInsetDip;
    }
    else
    {
        contentRect.left += kTreeContentInsetDip;
    }
    contentRect.top += kTreeContentInsetDip;
    contentRect.bottom -= kTreeContentInsetDip;
    contentRect.right -= ! IsRightToLeft() && scrollExtent > 0.0 ? (kScrollbarThicknessDip + kTreeContentInsetDip) : kTreeContentInsetDip;
    return contentRect;
}

D2D1_RECT_F Tree::GetVerticalScrollbarRect() const noexcept
{
    const Failure::Scope outerFailureScope;
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const double scrollExtent = GetVerticalScrollableExtent();
    if (! guard.IsCurrent() || scrollExtent <= 0.0)
    {
        return D2D1::RectF();
    }

    const D2D1_RECT_F bounds = GetBounds();
    return IsRightToLeft() ? D2D1::RectF(bounds.left + 2.0f, bounds.top + 2.0f, bounds.left + kScrollbarThicknessDip + 2.0f, bounds.bottom - 2.0f)
                           : D2D1::RectF(bounds.right - kScrollbarThicknessDip - 2.0f, bounds.top + 2.0f, bounds.right - 2.0f, bounds.bottom - 2.0f);
}

D2D1_RECT_F Tree::GetVerticalThumbRect() const noexcept
{
    const Failure::Scope outerFailureScope;
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const D2D1_RECT_F track = GetVerticalScrollbarRect();
    if (! guard.IsCurrent() || track.right <= track.left || track.bottom <= track.top || ! _model)
    {
        return D2D1::RectF();
    }
    const size_t itemCount = _model->GetVisibleItemCount();
    if (! guard.IsCurrent() || itemCount == 0u)
    {
        return D2D1::RectF();
    }
    const D2D1_RECT_F contentRect = GetContentRect();
    if (! guard.IsCurrent())
    {
        return D2D1::RectF();
    }
    const float viewportHeight = (std::max)(1.0f, contentRect.bottom - contentRect.top);
    const float totalHeight    = (std::max)(viewportHeight, static_cast<float>(TreeRows(_rowHeightDip, static_cast<uint64_t>(itemCount)).Total()));
    const float extent         = static_cast<float>(GetVerticalScrollableExtent());
    return guard.IsCurrent() ? ComputeScrollbarThumbRect(track,
                                                         ScrollbarOrientation::Vertical,
                                                         viewportHeight,
                                                         totalHeight,
                                                         static_cast<float>(std::clamp(_verticalScrollDip, 0.0, static_cast<double>(extent))),
                                                         extent)
                             : D2D1::RectF();
}

D2D1_RECT_F Tree::GetVerticalThumbHitRect() const noexcept
{
    const Failure::Scope outerFailureScope;
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const D2D1_RECT_F track = GetVerticalScrollbarRect();
    if (! guard.IsCurrent() || track.right <= track.left || track.bottom <= track.top || ! _model)
    {
        return D2D1::RectF();
    }
    const size_t itemCount = _model->GetVisibleItemCount();
    if (! guard.IsCurrent() || itemCount == 0u)
    {
        return D2D1::RectF();
    }
    const D2D1_RECT_F contentRect = GetContentRect();
    if (! guard.IsCurrent())
    {
        return D2D1::RectF();
    }
    const float viewportHeight = (std::max)(1.0f, contentRect.bottom - contentRect.top);
    const float totalHeight    = (std::max)(viewportHeight, static_cast<float>(TreeRows(_rowHeightDip, static_cast<uint64_t>(itemCount)).Total()));
    const float extent         = static_cast<float>(GetVerticalScrollableExtent());
    return guard.IsCurrent() ? ComputeScrollbarThumbHitRect(track,
                                                            ScrollbarOrientation::Vertical,
                                                            viewportHeight,
                                                            totalHeight,
                                                            static_cast<float>(std::clamp(_verticalScrollDip, 0.0, static_cast<double>(extent))),
                                                            extent)
                             : D2D1::RectF();
}

void Tree::OnBoundsChanged() noexcept
{
    const auto invalidateGeometry = ControlModelQueryAccess::InvalidateGeometry(*this);
    ClampScrollOffset();
}

void Tree::ClampScrollOffset() noexcept
{
    const Failure::Scope outerFailureScope;
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const double extent = GetVerticalScrollableExtent();
    if (guard.IsCurrent())
        _verticalScrollDip = Detail::ClampListOffset(_verticalScrollDip, extent);
}

void Tree::UpdateScrollbarHotState(const HitInfo& hit) noexcept
{
    _verticalScrollbarHotPart = ScrollbarHotPart::None;
    if (hit.zone == HitZone::VerticalScrollbar)
    {
        _verticalScrollbarHotPart = hit.onScrollbarThumb ? ScrollbarHotPart::Thumb : ScrollbarHotPart::Track;
    }
}

void Tree::SyncScrollbarAnimation(ControlHost& /*host*/) noexcept
{
    // W5.4: the scrollbar's hot strengths move from the targets the last change left to the new ones under spring.micro, in the
    // motion block (one start per field whose target changed). With no host, before the first paint, disabled, hidden or under
    // reduced motion they land at once (one landing per such field, no tick). The caller repaints the scrollbar.
    const ScrollbarAnimationTargets targets = ResolveScrollbarAnimationTargets(
        _verticalScrollbarHotPart == ScrollbarHotPart::Track, _verticalScrollbarHotPart == ScrollbarHotPart::Thumb, _dragVerticalThumb);
    const ScrollbarAnimationTargets from{_verticalScrollbarHotRest.track, _verticalScrollbarHotRest.thumb};
    if (SameScrollbarTargets(from, targets))
        return;
    _verticalScrollbarHotRest = {targets.track, targets.thumb};
    const bool land           = Detail::ColorChangeLandsAtOnce(GetHost(), *this);
    if (land && ! _motion)
    {
        NoteScrollbarHotLandings(*this, from, targets);
        return;
    }
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    Motion& motion                    = EnsureMotion();
    if (MoveScrollbarHot(*this, motion.verticalTrackHot, motion.verticalThumbHot, from, targets, land))
        Detail::ReleaseMotionAtNextTick(*this, lifetime, _motion);
}

std::optional<size_t> Tree::LookupVisibleIndex(uint64_t itemId) const noexcept
try
{
    const Failure::Scope outerFailureScope;
    const ITreeModel* const model = _model;
    if (! model)
        return std::nullopt;
#if DXUI_ENABLE_DIAGNOSTICS
    const DebugIdLookup mode = DebugGetIdLookup();
    const bool indexed       = _modelLookupKind == ModelLookupKind::Default && mode != DebugIdLookup::Model;
#else
    const bool indexed = _modelLookupKind == ModelLookupKind::Default;
#endif
    const uint64_t bindingRevision = _modelBindingRevision;
    const bool ready               = indexed && EnsureVisibleIdIndex();
    // A model read during the build may have replaced the model: the borrowed pointer is not asked again.
    if (_model != model || _modelBindingRevision != bindingRevision)
        return std::nullopt;
    if (ready)
    {
        const VisibleIdIndex& index = _visibleIdIndexCache;
        const auto found            = std::ranges::lower_bound(index.ids, itemId);
        const std::optional<size_t> answer =
            found != index.ids.end() && *found == itemId ? std::optional<size_t>(index.rows[static_cast<size_t>(found - index.ids.begin())]) : std::nullopt;
#if DXUI_ENABLE_DIAGNOSTICS
        if (mode == DebugIdLookup::Verified)
        {
            ++Detail::Work().lists.treeModelLookups;
            const std::optional<size_t> modelAnswer = model->FindVisibleItemById(itemId);
            if (modelAnswer != answer)
                g_debugIdLookupMismatches.fetch_add(1u, std::memory_order_relaxed);
            return modelAnswer;
        }
#endif
        return answer;
    }
    ++Detail::Work().lists.treeModelLookups;
    if (_modelLookupKind != ModelLookupKind::Unknown)
        return model->FindVisibleItemById(itemId);
    // The first lookup after SetModel also learns whether the model keeps ITreeModel's default lookup.
    const ITreeModel* const previousProbe = std::exchange(t_lookupProbe, model);
    const bool previousReached            = std::exchange(t_lookupProbeReached, false);
    const std::optional<size_t> answer    = model->FindVisibleItemById(itemId);
    const bool reached                    = t_lookupProbeReached;
    t_lookupProbe                         = previousProbe;
    t_lookupProbeReached                  = previousReached;
    if (_model == model && _modelBindingRevision == bindingRevision)
        _modelLookupKind = reached ? ModelLookupKind::Default : ModelLookupKind::Own;
    return answer;
}
catch (const std::bad_alloc&)
{
    Failure::FailAllocation();
}
catch (const std::exception&)
{
    Failure::FailUnexpected();
}

bool Tree::EnsureVisibleIdIndex() const
{
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model = _model;
    if (! model)
        return false;
    const size_t count = model->GetVisibleItemCount();
    if (! guard.IsCurrent())
        return false;
    VisibleIdIndex& index = _visibleIdIndexCache;
    if (index.valid && index.revision == _modelRevision && index.rowCount == count)
        return true;
    index.valid = false;
    if (count > (std::numeric_limits<uint32_t>::max)())
        return false;
    ++Detail::Work().lists.treeIdIndexBuilds;
    std::vector<uint64_t> orderedIds(0u);
    orderedIds.reserve(count);
    TreeItemData item;
    for (size_t row = 0u; row < count; ++row)
    {
        if (! TryControlCallback([&] { ReadTreeItem(*model, row, item); }) || ! guard.IsCurrent())
            return false;
        orderedIds.push_back(item.id);
    }
    BuildVisibleIdIndex(orderedIds);
    return true;
}

void Tree::BuildVisibleIdIndex(std::span<const uint64_t> orderedIds) const
{
    // Sorted by id, then row, so the first entry of a repeated id carries its first row, as the default scan finds it.
    std::vector<std::pair<uint64_t, uint32_t>> entries(0u);
    entries.reserve(orderedIds.size());
    for (size_t row = 0u; row < orderedIds.size(); ++row)
        entries.emplace_back(orderedIds[row], static_cast<uint32_t>(row));
    std::ranges::sort(entries);
    size_t distinct = 0u;
    for (size_t entry = 0u; entry < entries.size(); ++entry)
        distinct += entry == 0u || entries[entry].first != entries[entry - 1u].first ? 1u : 0u;
    VisibleIdIndex built;
    built.ids.reserve(distinct);
    built.rows.reserve(distinct);
    for (const auto& [id, row] : entries)
    {
        if (built.ids.empty() || built.ids.back() != id)
        {
            built.ids.push_back(id);
            built.rows.push_back(row);
        }
    }
    VisibleIdIndex& index = _visibleIdIndexCache;
    index.ids.swap(built.ids);
    index.rows.swap(built.rows);
    index.revision = _modelRevision;
    index.rowCount = orderedIds.size();
    index.valid    = true;
}

void Tree::ForgetVisibleIdIndexBuiltAt(uint64_t revision) const noexcept
{
    if (_visibleIdIndexCache.revision == revision)
        _visibleIdIndexCache.valid = false;
}

void Tree::ReleaseVisibleIdIndex() const noexcept
{
    VisibleIdIndex& index = _visibleIdIndexCache;
    index.valid           = false;
    index.ids.clear();
    index.ids.shrink_to_fit();
    index.rows.clear();
    index.rows.shrink_to_fit();
}

std::optional<size_t> Tree::FindFocusedVisibleIndex() const noexcept
{
    const Failure::Scope outerFailureScope;
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model      = _model;
    const std::optional<size_t> result = (model && _focusedItemId) ? LookupVisibleIndex(_focusedItemId.value()) : std::nullopt;
    return guard.IsCurrent() ? result : std::nullopt;
}

void Tree::EnsureVisibleIndex(size_t visibleIndex) noexcept
{
    const Failure::Scope outerFailureScope;
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const D2D1_RECT_F contentRect = GetContentRect();
    if (! guard.IsCurrent())
        return;
    // The smallest movement that shows the whole row (W10.1); a row taller than the viewport shows its top.
    const double viewportHeight = static_cast<double>((std::max)(1.0f, contentRect.bottom - contentRect.top));
    _verticalScrollDip          = Detail::ListOffsetToReveal(TreeRows(_rowHeightDip), static_cast<uint64_t>(visibleIndex), _verticalScrollDip, viewportHeight);
    ClampScrollOffset();
}

bool Tree::SelectVisibleIndex(size_t visibleIndex, bool notifyDelegate)
{
    return SelectVisibleIndex(visibleIndex, SelectMode::Replace, notifyDelegate);
}

bool Tree::SelectVisibleIndex(size_t visibleIndex, SelectMode mode, bool notifyDelegate)
{
    const Failure::Scope outerFailureScope;
    TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model = _model;
    if (! model)
    {
        return false;
    }
    const size_t itemCount = model->GetVisibleItemCount();
    if (! guard.IsCurrent() || visibleIndex >= itemCount)
        return false;

    TreeItemData item;
    if (! TryControlCallback([&] { ReadTreeItem(*model, visibleIndex, item); }) || ! guard.IsCurrent())
        return false;

    std::vector<uint64_t> visibleIds;
    if (_multiSelect && (mode == SelectMode::Toggle || mode == SelectMode::Range))
    {
        visibleIds = CollectVisibleItemIds();
        if (! guard.IsCurrent())
            return false;
    }

    const std::optional<uint64_t> previousFocus   = _focusedItemId;
    const std::optional<uint64_t> previousPrimary = _selectedItemId;
    const double previousScrollDip                = _verticalScrollDip;
    std::vector<uint64_t> previousSelection       = GetSelectedItemIds();
    const SelectionBefore before                  = CaptureSelectionBefore(visibleIds);
    if (! guard.IsCurrent())
        return false;
    if (_multiSelect)
    {
        switch (mode)
        {
            case SelectMode::Replace:
                _selection.SetSingle(item.id);
                _selectedItemId = item.id;
                break;
            case SelectMode::Toggle:
                _selection.Toggle(item.id);
                _selection.PreserveOrdered(visibleIds); // A toggled-on item joins at the end: restore the model's order.
                if (_selection.IsSelected(item.id))
                {
                    _selectedItemId = item.id;
                }
                else if (_selectedItemId == item.id)
                {
                    const std::span<const uint64_t> selection = _selection.GetOrderedSelection();
                    _selectedItemId                           = selection.empty() ? std::optional<uint64_t>() : std::optional<uint64_t>(selection.back());
                }
                break;
            case SelectMode::Range:
            {
                // The anchor is the item a plain click or key last selected, or else the focused item.
                std::optional<uint64_t> anchor = _selection.GetAnchor();
                if (! anchor)
                {
                    anchor = _focusedItemId;
                }
                if (anchor)
                {
                    _selection.SetRange(visibleIds, anchor.value(), item.id);
                    _selectedItemId = item.id;
                }
                else
                {
                    _selection.SetSingle(item.id);
                    _selectedItemId = item.id;
                }
                break;
            }
            case SelectMode::FocusOnly: break;
        }
    }
    else
    {
        switch (mode)
        {
            case SelectMode::Replace:
            case SelectMode::Range: _selectedItemId = item.id; break;
            case SelectMode::Toggle: _selectedItemId = _selectedItemId == item.id ? std::nullopt : std::optional<uint64_t>(item.id); break;
            case SelectMode::FocusOnly: break;
        }
    }
    _focusedItemId = item.id;
    EnsureVisibleIndex(visibleIndex);
    if (! guard.IsCurrent())
        return false;
    // W5.4: each row in view whose selection changed moves its look, compared at the scroll the change made (an arrow key at the
    // last row in view reveals the next one); the whole Tree repaints below.
    MoveSelectionLooks(before);
    if (! guard.ResumeAfterCallback())
        return false;
    // The selection, focus and scroll shown changed: the rows repaint whoever asked (a programmatic or UI Automation selection
    // has no input handler that repaints after it, and under partial present nothing else would repaint them). A request that
    // changed none of them (the selected item selected again) asks for no frame.
    if (previousFocus != _focusedItemId || previousPrimary != _selectedItemId || previousScrollDip != _verticalScrollDip ||
        ! SameSelectedItems(previousSelection, GetSelectedItemIds()))
    {
        RequestInvalidate();
        if (! guard.ResumeAfterCallback())
            return false;
    }
    if (notifyDelegate && _delegate)
    {
        // The selection is committed. The reports below run application code, which may refresh the model or change
        // any control's layout; they go on while the tree keeps its model and delegate, each reading the current state.
        const std::vector<uint64_t> currentSelection = GetSelectedItemIds();
        const bool membershipChanged                 = ! SameSelectedItems(previousSelection, currentSelection);
        if (membershipChanged && ! currentSelection.empty())
        {
            const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
            ITreeDelegate* const delegate         = _delegate;
            delegate->OnTreeSelectionChanged(_selectedItemId.value());
            if (selfLifetime.expired() || ! guard.ResumeAfterCallback())
            {
                return false;
            }
        }
        if (membershipChanged && (! NotifySelectionSetChanged(previousSelection) || ! guard.ResumeAfterCallback()))
        {
            return false;
        }
        if (previousFocus != _focusedItemId)
        {
            const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
            ITreeDelegate* const delegate         = _delegate;
            delegate->OnTreeFocusedItemChanged(*this, _focusedItemId);
            if (selfLifetime.expired() || ! guard.ResumeAfterCallback())
            {
                return false;
            }
        }
    }
    // UI Automation event delivery can dispatch a message that destroys this tree too.
    const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
    RefreshAccessibilitySnapshot();
    return ! selfLifetime.expired() && guard.ResumeAfterCallback();
}

std::vector<uint64_t> Tree::CollectVisibleItemIds() const
{
    const Failure::Scope outerFailureScope;
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model = _model;
    std::vector<uint64_t> itemIds;
    if (! model)
    {
        return itemIds;
    }

    const size_t itemCount = model->GetVisibleItemCount();
    if (! guard.IsCurrent())
        return {};
    itemIds.reserve(itemCount);
    TreeItemData item;
    for (size_t visibleIndex = 0u; visibleIndex < itemCount; ++visibleIndex)
    {
        // Preserve the distinction between a failed collection and an empty model. The operation boundary
        // catches a standard exception before it can apply this collection to selection state.
        ReadTreeItem(*model, visibleIndex, item);
        if (! guard.IsCurrent())
            return {};
        itemIds.push_back(item.id);
    }
    return itemIds;
}

void Tree::ReconcileSelectionWithModel()
{
    const Failure::Scope outerFailureScope;
    if (_multiSelect)
    {
        const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
        const std::vector<uint64_t> visibleIds = CollectVisibleItemIds();
        if (guard.IsCurrent())
            _selection.PreserveOrdered(visibleIds);
    }
}

bool Tree::NotifySelectionSetChanged(const std::vector<uint64_t>& previous)
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
    TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const std::vector<uint64_t> current = GetSelectedItemIds();
    if (! _delegate || SameSelectedItems(previous, current))
    {
        return true;
    }

    // The delegate gets its own copy: it may change the selection, or destroy the tree, from inside the call.
    const std::vector<uint64_t> selectedItemIds(current);
    if (selfLifetime.expired() || ! guard.IsCurrent())
        return false;
    ITreeDelegate* const delegate = _delegate;
    return TryControlCallback([&] { delegate->OnTreeSelectionSetChanged(selectedItemIds); }) && ! selfLifetime.expired() && guard.ResumeAfterCallback();
}

bool Tree::CollapseSelectionToItem(uint64_t itemId)
{
    const Failure::Scope outerFailureScope;
    TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    if (! _multiSelect)
    {
        return true;
    }

    // Focus already moved on press. Collapsing membership still reports the selected value before the complete set.
    const std::span<const uint64_t> selection = _selection.GetOrderedSelection();
    const std::vector<uint64_t> previousSelection(selection.begin(), selection.end());
    const SelectionBefore before = CaptureSelectionBefore();
    if (! guard.IsCurrent())
        return false;
    _selection.SetSingle(itemId);
    _selectedItemId = itemId;
    // W5.4: the rows that leave the selection move their looks out; the input handler that releases the click repaints the Tree.
    MoveSelectionLooks(before);
    if (! guard.ResumeAfterCallback())
        return false;
    const auto lifetime           = GetLifetimeToken();
    ITreeDelegate* const delegate = _delegate;
    if (delegate && ! SameSelectedItems(previousSelection, GetSelectedItemIds()))
    {
        delegate->OnTreeSelectionChanged(itemId);
        if (lifetime.expired() || ! guard.ResumeAfterCallback())
            return false;
    }
    if (_delegate == delegate && ! NotifySelectionSetChanged(previousSelection))
    {
        return false;
    }
    RefreshAccessibilitySnapshot();
    return ! lifetime.expired() && guard.ResumeAfterCallback();
}

bool Tree::RequestAddVisibleItemToSelection(size_t visibleIndex) noexcept
try
{
    const Failure::Scope outerFailureScope;
    TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model = _model;
    if (! IsEnabled() || ! model)
    {
        return false;
    }
    const size_t count = model->GetVisibleItemCount();
    if (! guard.IsCurrent() || visibleIndex >= count)
        return false;
    TreeItemData item;
    if (! TryControlCallback([&] { ReadTreeItem(*model, visibleIndex, item); }) || ! guard.IsCurrent())
        return false;
    if (! _multiSelect)
    {
        if (_selectedItemId)
        {
            return *_selectedItemId == item.id;
        }
        return SelectVisibleIndex(visibleIndex, true);
    }

    if (_selection.IsSelected(item.id))
    {
        return true;
    }
    const std::vector<uint64_t> previousSelection(_selection.GetOrderedSelection().begin(), _selection.GetOrderedSelection().end());
    const std::optional<uint64_t> previousFocus = _focusedItemId;
    const auto previousAnchor                   = _selection.GetAnchor();
    if (! SelectVisibleIndex(visibleIndex, SelectMode::Toggle, false) || ! guard.ResumeAfterCallback())
    {
        return false;
    }
    _selection.SetAnchor(previousAnchor);
    if (_delegate && ! SameSelectedItems(previousSelection, _selection.GetOrderedSelection()))
    {
        if (! previousSelection.empty() || _selection.GetCount() > 0u)
        {
            const std::span<const uint64_t> current = _selection.GetOrderedSelection();
            if (! current.empty())
            {
                const std::weak_ptr<int> lifetime = GetLifetimeToken();
                if (! TryControlCallback([&] { _delegate->OnTreeSelectionChanged(_selectedItemId.value()); }) || lifetime.expired() ||
                    ! guard.ResumeAfterCallback())
                {
                    return false;
                }
            }
        }
        if (! NotifySelectionSetChanged(previousSelection) || ! guard.ResumeAfterCallback())
        {
            return false;
        }
    }
    if (_delegate && previousFocus != _focusedItemId)
    {
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        if (! TryControlCallback([&] { _delegate->OnTreeFocusedItemChanged(*this, _focusedItemId); }) || lifetime.expired() || ! guard.ResumeAfterCallback())
        {
            return false;
        }
    }
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    RefreshAccessibilitySnapshot();
    return ! lifetime.expired() && guard.ResumeAfterCallback();
}

catch (const std::exception&)
{
    Failure::FailUnexpected();
}

bool Tree::RequestRemoveVisibleItemFromSelection(size_t visibleIndex) noexcept
try
{
    const Failure::Scope outerFailureScope;
    TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model = _model;
    if (! IsEnabled() || ! model)
    {
        return false;
    }
    const size_t count = model->GetVisibleItemCount();
    if (! guard.IsCurrent() || visibleIndex >= count)
        return false;

    TreeItemData item;
    if (! TryControlCallback([&] { ReadTreeItem(*model, visibleIndex, item); }) || ! guard.IsCurrent())
        return false;
    if (! IsItemSelected(item.id))
    {
        return true;
    }

    const std::vector<uint64_t> previousSelection = GetSelectedItemIds();
    const SelectionBefore before                  = CaptureSelectionBefore();
    if (! guard.IsCurrent())
        return false;
    if (_multiSelect)
    {
        const auto previousAnchor = _selection.GetAnchor();
        _selection.Toggle(item.id);
        _selection.SetAnchor(previousAnchor);
        if (_selectedItemId == item.id)
        {
            const std::span<const uint64_t> selection = _selection.GetOrderedSelection();
            _selectedItemId                           = selection.empty() ? std::optional<uint64_t>() : std::optional<uint64_t>(selection.back());
        }
    }
    else
    {
        _selectedItemId.reset();
    }
    // The row's highlight goes: it repaints whoever asked (see SelectVisibleIndex), and moves out (W5.4).
    MoveSelectionLooks(before);
    if (! guard.ResumeAfterCallback())
        return false;
    RequestInvalidate();
    if (! guard.ResumeAfterCallback())
        return false;
    const std::vector<uint64_t> currentSelection = GetSelectedItemIds();
    if (_delegate && ! SameSelectedItems(previousSelection, currentSelection))
    {
        if (! currentSelection.empty())
        {
            const std::weak_ptr<int> lifetime = GetLifetimeToken();
            if (! TryControlCallback([&] { _delegate->OnTreeSelectionChanged(_selectedItemId.value()); }) || lifetime.expired() ||
                ! guard.ResumeAfterCallback())
            {
                return false;
            }
        }
        if (! NotifySelectionSetChanged(previousSelection) || ! guard.ResumeAfterCallback())
        {
            return false;
        }
    }
    // UI Automation event delivery can dispatch a message that destroys this tree too.
    const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
    RefreshAccessibilitySnapshot();
    return ! selfLifetime.expired() && guard.ResumeAfterCallback();
}

catch (const std::exception&)
{
    Failure::FailUnexpected();
}

bool Tree::OnSelectAll(ControlHost& host)
{
    const Failure::Scope outerFailureScope;
    TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model = _model;
    if (! _multiSelect || ! model)
    {
        return false;
    }
    const size_t itemCount = model->GetVisibleItemCount();
    if (! guard.IsCurrent() || itemCount == 0u)
        return false;

    const std::span<const uint64_t> selection = _selection.GetOrderedSelection();
    const std::vector<uint64_t> previousSelection(selection.begin(), selection.end());
    const std::optional<uint64_t> previousFocus = _focusedItemId;
    const std::vector<uint64_t> allItemIds      = CollectVisibleItemIds();
    if (! guard.IsCurrent() || allItemIds.size() != itemCount)
        return false;
    const uint64_t epochBefore = _selection.GetEpoch();
    _selection.SetRange(allItemIds, allItemIds.front(), allItemIds.back());
    // W5.4: select all lands every look at once, whatever the rows in view (nothing is compared or recorded).
    if (_selection.GetEpoch() != epochBefore)
    {
        Detail::NoteMotionLanding(*this, Detail::MotionToken::SpringMicro);
        LandSelectionLooks();
        if (! guard.IsCurrent())
            return false;
    }
    // Keep the existing primary while it remains selected. If the old selection was empty, prefer the
    // focused row that Select All is about to include, and otherwise use the last row in visible order.
    if (! _selectedItemId || ! _selection.IsSelected(*_selectedItemId))
    {
        _selectedItemId = _focusedItemId && _selection.IsSelected(*_focusedItemId) ? _focusedItemId : std::optional<uint64_t>(allItemIds.back());
    }
    // The focused item stays; without one the first item takes it, and the delegate hears of that like any other move.
    const bool focusMoves = ! FindFocusedVisibleIndex().has_value();
    if (! guard.IsCurrent())
        return false;
    if (focusMoves)
    {
        _focusedItemId = allItemIds.front();
    }
    if (_delegate)
    {
        const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
        ITreeDelegate* const delegate         = _delegate;
        if (! SameSelectedItems(previousSelection, _selection.GetOrderedSelection()))
        {
            delegate->OnTreeSelectionChanged(_selectedItemId.value());
            if (selfLifetime.expired() || ! guard.ResumeAfterCallback())
            {
                return true;
            }
            if (! NotifySelectionSetChanged(previousSelection) || ! guard.ResumeAfterCallback())
            {
                return true;
            }
        }
        if (previousFocus != _focusedItemId)
        {
            delegate->OnTreeFocusedItemChanged(*this, _focusedItemId);
            if (selfLifetime.expired() || ! guard.ResumeAfterCallback())
            {
                return true;
            }
        }
    }
    const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
    RefreshAccessibilitySnapshot();
    if (! selfLifetime.expired() && guard.ResumeAfterCallback())
    {
        Invalidate(host);
    }
    return true;
}

bool Tree::ToggleExpanded(size_t visibleIndex)
{
    const Failure::Scope outerFailureScope;
    TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model = _model;
    if (! model)
    {
        return true;
    }
    const size_t count = model->GetVisibleItemCount();
    if (! guard.IsCurrent() || visibleIndex >= count)
        return true;

    TreeItemData item;
    if (! TryControlCallback([&] { ReadTreeItem(*model, visibleIndex, item); }) || ! guard.IsCurrent())
        return true;
    const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
    static_cast<void>(RequestExpandedState(visibleIndex, ! item.expanded));
    // The delegate usually refreshes the model before it returns; the caller still animates and repaints the tree.
    return ! selfLifetime.expired() && guard.ResumeAfterCallback();
}

float Tree::ComputeExpanderProgress(uint64_t itemId, bool expanded, uint64_t nowTickMs) const noexcept
{
    // W5.4: the chevron's spring.control field on the host's clock while it turns (a trace of overshoot past either end, which
    // the chevron's rotation shows); the item's state otherwise.
    const Detail::AnimatedFloat* const chevron = _motion ? _motion->TurningChevron(itemId) : nullptr;
    if (! chevron)
        return expanded ? 1.0f : 0.0f;
    return chevron->Sample(Detail::AnimationClockUs(nowTickMs)).value;
}

void Tree::LandExpanderTurn(uint64_t itemId, bool changed) noexcept
{
    if (_motion)
        for (size_t slot = 0u; slot < Motion::kChevronSlots; ++slot)
            if (_motion->chevronItem[slot] == itemId)
                _motion->chevron[slot].Land();
    if (changed)
        Detail::NoteMotionLanding(*this, Detail::MotionToken::SpringControl);
    Detail::ReleaseMotionAtNextTick(*this, _motion);
}

void Tree::StartExpanderAnimation(uint64_t itemId, bool fromExpanded, bool toExpanded) noexcept
{
    if (fromExpanded == toExpanded)
    {
        return;
    }

    // The chevron turns on its host's animation clock under spring.control (W5.4). With no host, before the Tree's first paint
    // or on a Tree disabled or hidden, it shows its state at once (one landing, no tick).
    ControlHost* const host = GetHost();
    if (Detail::StateChangeLandsAtOnce(host, *this, MotionClass::Spatial))
    {
        LandExpanderTurn(itemId, true);
        return;
    }
    const uint64_t nowUs = Detail::AnimationClockUs(host->GetAnimationTickMs());

    // The slot: the item's own while it turns (a reversal continues from its value and velocity), else a free one starting from
    // the state before, else the one nearest its landing, landed first.
    Motion& motion = EnsureMotion();
    size_t slot    = Motion::kChevronSlots;
    for (size_t index = 0u; index < Motion::kChevronSlots && slot == Motion::kChevronSlots; ++index)
        if (! motion.chevron[index].IsAtRest() && motion.chevronItem[index] == itemId)
            slot = index;
    for (size_t index = 0u; index < Motion::kChevronSlots && slot == Motion::kChevronSlots; ++index)
        if (motion.chevron[index].IsAtRest())
            slot = index;
    if (slot == Motion::kChevronSlots)
    {
        slot = 0u;
        for (size_t index = 1u; index < Motion::kChevronSlots; ++index)
            if (motion.chevron[index].SettleUs() < motion.chevron[slot].SettleUs())
                slot = index;
        motion.chevron[slot].Land();
    }
    Detail::AnimatedFloat& chevron = motion.chevron[slot];
    if (chevron.IsAtRest() || motion.chevronItem[slot] != itemId)
        chevron.Snap(fromExpanded ? 1.0f : 0.0f);
    motion.chevronItem[slot] = itemId;
    if (chevron.StartsAfter(nowUs))
        chevron.Land();
    chevron.Retarget(toExpanded ? 1.0f : 0.0f, Detail::MotionToken::SpringControl, nowUs, Detail::HostMotionPolicy(*host));
    Detail::NoteMotion(*this, &chevron, &chevron, Detail::MotionToken::SpringControl, nowUs, chevron.IsAtRest(), Detail::MotionFieldKind::Scalar);
    // Every path that turns a chevron asks for ticks, a UI Automation Expand included. Its row is taken as drawn until a
    // paint says otherwise.
    _paintedTurningChevron = true;
    RequestMotionTicks(*host);
}

void MotionScheduleAccess::RequestTree(ControlHost& host, const Tree& tree) noexcept
{
    tree.RequestMotionTicks(host);
}

float Tree::GetExpanderProgress(uint64_t itemId, bool expanded, uint64_t nowTickMs) const noexcept
{
    return ComputeExpanderProgress(itemId, expanded, nowTickMs);
}

bool Tree::MakeCollapseGhost(ControlHost& host, size_t row, uint32_t depth, Detail::TreeCollapsePicture& picture)
{
    const Failure::Scope outerFailureScope;
    // M1: the picture goes into `picture`; the glide in flight and its picture are left as they are until the collapse glides.
    ID2D1DeviceContext* const dc = host.GetDeviceContext();
    if (! dc || ! _lastPaintTranslation)
        return false;
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model = _model;
    if (! model)
        return false;
    const size_t itemCount = model->GetVisibleItemCount();
    if (! guard.IsCurrent() || row + 1u >= itemCount)
        return false;
    const D2D1_RECT_F contentRect                    = GetContentRect();
    const Detail::ListExtents rows                   = TreeRows(_rowHeightDip, static_cast<uint64_t>(itemCount));
    const uint64_t nowUs                             = Detail::AnimationClockUs(host.GetAnimationTickMs());
    const Detail::TreeLayoutTransition* const moving = _layoutTransition && _layoutTransition->rowCount == itemCount ? _layoutTransition.get() : nullptr;
    // The glide in flight as Paint draws it now (SampleTreeGlide): the rows of a segment move by one offset, on whole device pixels.
    const TreeGlideGeometry glide =
        moving ? SampleTreeGlide(*moving, rows, contentRect.top, _verticalScrollDip, host.DipsToPixels(1.0f), nowUs) : TreeGlideGeometry{};
    const auto segmentOf = [&](uint64_t index) noexcept
    {
        size_t segment = 0u;
        while (segment < glide.bandCount && glide.bands[segment].from <= index)
            ++segment;
        return segment;
    };
    // Where Paint draws a row now, moved by the offset of row `offsetIndex`'s segment.
    const auto rowTop = [&](uint64_t index, uint64_t offsetIndex) noexcept
    { return TreeRowTopDip(contentRect.top, rows, index, _verticalScrollDip) + glide.offsetDip[segmentOf(offsetIndex)]; };
    // M2: below the toggled row as drawn and below the clip of every band that encloses the run (a collapse inside another
    // band's revealed range keeps that band's clip). The bands that start after `row` are inside the run: their rows are drawn
    // into the picture with their own clips; the enclosing bands' fades apply when the picture is drawn (Paint). Round 4 (third
    // review, finding 3): every fade inside the run is drawn into the picture, the toggled folder's own expansion (a band at
    // `row + 1`) included, so the picture holds the rows as they were drawn. Those bands merge into the collapse's (their keys
    // fall in the removed range), and the Ghost band's fade starts at 1 (its fraction is relative to its start value), so no
    // fade is applied twice and none is averaged.
    const size_t runSegment = segmentOf(row + 1u);
    const size_t innerBand  = segmentOf(row);
    const float clipTop     = (std::max)((std::max)(contentRect.top, rowTop(row + 1u, row)), innerBand > 0u ? glide.clipTopDip[innerBand] : contentRect.top);
    // H1: the removed rows the picture shows, and only they, are read and drawn. Rows are uniform and a segment's rows move by
    // one offset, so the rows of a segment that meet the picture's clip [clipTop, viewport bottom) follow by index arithmetic
    // (at most the viewport's rows and one per segment; at most kMaxBands + 1 segments), and nothing above or below it is read.
    // Each of those rows is read once, in index order, until the first that is not nested deeper than `row`: the run's end
    // within the viewport. That is enough to know the run's end where it matters:
    // - inside the viewport: the first such row read is its end (every row read before it is deeper);
    // - below the viewport: no row read ends it, and the picture runs to the viewport's bottom as before;
    // - above the viewport (or between two segments' shown rows): the shown rows read may belong to a later run of deeper
    //   rows. That cannot be decided without reading the rows above, so it is decided after the change instead: the delegate's
    //   publication removes [row + 1, row + 1 + removed), and the picture is used only when every row drawn in it is one of
    //   them (BeginTreeExpansionAnimation, TreeCollapsePicture::rowsEnd); otherwise the rows below glide without it, as a collapse whose run
    //   ended above the viewport did before.
    struct GhostRange final
    {
        size_t first = 0u, end = 0u;
        size_t segment  = 0u;
        float offsetDip = 0.0f;
        float clipTop   = 0.0f; // M2: the segment's clip top, or the picture's when lower
    };
    struct GhostPaint final
    {
        const Tree* tree        = nullptr;
        const ITreeModel* model = nullptr;
        std::array<GhostRange, Detail::LayoutTransitionRecorder::kMaxBands + 1u> ranges{};
        size_t rangeCount = 0u;
        D2D1_RECT_F contentRect{};
        const Detail::ListExtents* rows  = nullptr;
        const TreeGlideGeometry* glide   = nullptr;
        size_t innerBand                 = 0u; // the first band whose fades are drawn into the picture (round 4: from row + 1)
        const TreeModelQueryGuard* guard = nullptr;
        TreeItemData* item               = nullptr; // the record the paint reads each row into
    };
    // One row record for this collapse: the run's rows are read into it, then the picture's rows are drawn from it (the
    // reads are done before the picture is painted), and nothing is copied. It lives for this call only, so a collapse
    // allocates the same whatever ran before it on the thread (a record kept per thread grew on the first collapse only,
    // which made FX11's first collapse in a process allocate more than the next).
    TreeItemData scratch;
    GhostPaint paint{this, model, {}, 0u, contentRect, &rows, &glide, innerBand, &guard, &scratch};
    const double rowDip = rows.DefaultExtent();
    size_t end          = itemCount; // the run's end, once a row read ends it
    bool ended          = false;
    for (size_t segment = runSegment; ! ended && segment <= glide.bandCount; ++segment)
    {
        const uint64_t segmentBegin = (std::max)(static_cast<uint64_t>(row) + 1u, segment == 0u ? 0u : glide.bands[segment - 1u].from);
        const uint64_t segmentEnd   = segment < glide.bandCount ? (std::min)(glide.bands[segment].from, static_cast<uint64_t>(itemCount)) : itemCount;
        const float offsetDip       = glide.offsetDip[segment];
        const float segmentClip     = segment > 0u ? (std::max)(clipTop, glide.clipTopDip[segment]) : clipTop;
        // The clip in content coordinates, moved back by the segment's offset: its rows [first, last) meet it.
        const double top    = static_cast<double>(segmentClip - contentRect.top) + _verticalScrollDip - offsetDip;
        const double bottom = static_cast<double>(contentRect.bottom - contentRect.top) + _verticalScrollDip - offsetDip;
        if (segmentEnd <= segmentBegin || bottom <= 0.0 || rowDip <= 0.0)
            continue;
        const uint64_t first = (std::max)(segmentBegin, top > 0.0 ? static_cast<uint64_t>(std::floor(top / rowDip)) : 0u);
        const uint64_t last  = (std::min)(segmentEnd, static_cast<uint64_t>(std::ceil(bottom / rowDip)));
        if (last <= first)
            continue;
        GhostRange& range = paint.ranges[paint.rangeCount];
        range             = GhostRange{static_cast<size_t>(first), static_cast<size_t>(first), segment, offsetDip, segmentClip};
        for (size_t index = range.first; index < last; ++index)
        {
            if (! TryControlCallback([&] { ReadTreeItem(*model, index, scratch); }) || ! guard.IsCurrent())
                return false;
            if (scratch.depth <= depth)
            {
                ended = true;
                end   = index;
                break;
            }
            range.end = index + 1u;
        }
        if (range.end > range.first)
            ++paint.rangeCount;
    }
    if (paint.rangeCount == 0u)
        return false;
    const size_t rowsEnd = paint.ranges[paint.rangeCount - 1u].end;
    if (! ended && rowsEnd == itemCount)
    {
        ended = true; // the run reaches the last row
        end   = itemCount;
    }
    const float clipBottom = ended ? (std::min)(contentRect.bottom, rowTop(end, end - 1u)) : contentRect.bottom;
    if (clipBottom <= clipTop)
        return false;
    // The removed rows the picture shows (paint.ranges) as Paint draws them now, at the fades of the bands inside the run (the
    // Ghost band's opacity starts at 1 and fades the picture from there), at their places moved by the glide in flight (each
    // range's segment offset, taken above).
    const auto paintRows = [](ControlHost& paintHost, const void* context)
    {
        const auto& ghost                   = *static_cast<const GhostPaint*>(context);
        const Tree& tree                    = *ghost.tree;
        const ThemePalette& theme           = paintHost.GetTheme();
        const MotionPolicy policy           = Detail::ThemeMotionPolicy(theme);
        TreeItemData& item                  = *ghost.item;
        ID2D1DeviceContext* const pictureDc = paintHost.GetDeviceContext();
        // W10.3: a pending row as Paint drew it at this instant: no bar within the episode's grace, then the pulse's opacity.
        const auto* const rowState = tree._rowState.get();
        const uint64_t nowMs       = paintHost.GetAnimationTickMs();
        const bool showBars        = rowState && (rowState->episode == PendingEpisode::Shown ||
                                                  (rowState->episode == PendingEpisode::Grace && nowMs - rowState->episodeStartMs >= kPlaceholderGraceMs));
        const float barOpacity     = rowState && rowState->episode == PendingEpisode::Shown && policy.Allows(MotionClass::Loop)
                                         ? PlaceholderPulseOpacity(rowState->episodeStartMs, nowMs)
                                         : 1.0f;
        for (size_t at = 0u; at < ghost.rangeCount; ++at)
        {
            // M2: a range's rows stay below its segment's clip, as Paint keeps them.
            const GhostRange& range = ghost.ranges[at];
            if (pictureDc)
                pictureDc->PushAxisAlignedClip(D2D1::RectF(ghost.contentRect.left, range.clipTop, ghost.contentRect.right, ghost.contentRect.bottom),
                                               D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            const auto popClip = wil::scope_exit([&]() noexcept
            {
                if (pictureDc)
                    pictureDc->PopAxisAlignedClip();
            });
            for (size_t index = range.first; index < range.end; ++index)
            {
                // L4: a read is application code. Once it has published a change (which may end the glide in flight), replaced
                // the model or retired the tree, nothing more is drawn: the picture then goes unused (below). The paint keeps no
                // pointer into the glide: each range carries its offset, clip and segment, taken before it started.
                const ModelRowState state = tree.GetRowContentState(index);
                if (! ghost.guard->IsCurrent())
                    return;
                if (! TryControlCallback([&] { ReadTreeItem(*ghost.model, index, item); }) || ! ghost.guard->IsCurrent())
                    return;
                const float top = TreeRowTopDip(ghost.contentRect.top, *ghost.rows, index, tree._verticalScrollDip) + range.offsetDip;
                // M2: the fades of the bands inside the run, as Paint drew them; the enclosing bands' apply to the picture.
                const float opacity = TreeRowOpacity(*ghost.glide, range.segment, index, ghost.innerBand);
                if (opacity <= 0.0f)
                    continue;
                if (state != ModelRowState::Ready)
                    DropTreeRowContent(item); // W10.3: a collapsing pending row slides away as its placeholder
                const TreeItemLayoutMetrics layout = tree.ComputeItemLayoutMetrics(paintHost, ghost.contentRect, top, item);
                const bool current                 = tree._focusedItemId && tree._focusedItemId.value() == item.id;
                if (state != ModelRowState::Ready)
                {
                    DrawTreePlaceholderRow(paintHost,
                                           theme,
                                           layout,
                                           tree.IsItemSelected(item.id),
                                           current,
                                           false,
                                           0.0f,
                                           tree.IsItemSelected(item.id) ? 1.0f : 0.0f,
                                           tree.HasFocus(),
                                           current && tree.HasFocus() && paintHost.IsKeyboardFocusVisible(),
                                           ! policy.Allows(MotionClass::Spatial)
                                               ? (item.expanded ? 1.0f : 0.0f)
                                               : tree.GetExpanderProgress(item.id, item.expanded, paintHost.GetAnimationTickMs()),
                                           opacity,
                                           tree.GetFlowDirection(),
                                           tree._appearance.neutralDecorations,
                                           state == ModelRowState::Failed,
                                           showBars,
                                           barOpacity,
                                           tree._rowState ? &tree._rowState->failedText : nullptr,
                                           FailedRowTextOf(tree._rowState.get()));
                    continue;
                }
                const auto nominal = g_treeNominalTextBox ? tree.ComputeItemLayoutMetrics(paintHost, ghost.contentRect, 0.0f, item) : TreeItemLayoutMetrics{};
                DrawTreeRow(paintHost,
                            theme,
                            layout,
                            item,
                            tree.IsItemSelected(item.id),
                            current,
                            false,
                            0.0f,
                            tree.IsItemSelected(item.id) ? 1.0f : 0.0f,
                            tree.HasFocus(),
                            current && tree.HasFocus() && paintHost.IsKeyboardFocusVisible(),
                            ! policy.Allows(MotionClass::Spatial) ? (item.expanded ? 1.0f : 0.0f)
                                                                  : tree.GetExpanderProgress(item.id, item.expanded, paintHost.GetAnimationTickMs()),
                            opacity,
                            tree.GetFlowDirection(),
                            tree._typographyOverride,
                            tree._appearance.neutralDecorations,
                            g_treeNominalTextBox ? &nominal : nullptr);
            }
        }
    };
    const D2D1_MATRIX_3X2_F world = D2D1::Matrix3x2F::Translation(_lastPaintTranslation->x, _lastPaintTranslation->y);
    Detail::PageSnapshot shot;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    if (_layoutTransition)
        picture.context = _layoutTransition->ghostContext;
    // The picture is drawn on its own context, never on the host's (W5.6's guard: RenderSnapshot swaps the host's paint context
    // for its own and back), so a toggle made during a frame leaves that frame's drawing alone. Its rows' text goes through the
    // host's layout table as a paint's does (a region paint of no rectangle: it starts no generation and counts no absence),
    // not through DrawText, which a toggle outside any paint would otherwise take.
    const TextLayoutPaintScope textScope(host, true);
    const bool made = PageTransitionAccess::RenderSnapshot(*this,
                                                           host,
                                                           *dc,
                                                           world,
                                                           picture.context,
                                                           D2D1::RectF(contentRect.left, clipTop, contentRect.right, clipBottom),
                                                           0u,
                                                           Detail::kPageSnapshotBudgetBytes,
                                                           paintRows,
                                                           &paint,
                                                           shot,
                                                           true);
    if (lifetime.expired() || ! made || ! guard.IsCurrent()) // L4: a picture of rows the model has since changed is not used
        return false;
    picture.shot             = std::move(shot);
    picture.contentTopDip    = static_cast<float>(picture.shot.rectDip.top - contentRect.top + _verticalScrollDip);
    picture.contentBottomDip = static_cast<float>(clipBottom - contentRect.top + _verticalScrollDip);
    picture.rowsEnd          = static_cast<uint64_t>(rowsEnd);
    return true;
}

void Tree::BeginTreeExpansionAnimation(ControlHost& host,
                                       uint64_t itemId,
                                       size_t row,
                                       size_t countBefore,
                                       size_t countAfter,
                                       double scrollBeforeDip,
                                       Detail::TreeCollapsePicture* picture) noexcept
{
    const bool inserted    = countAfter > countBefore;
    const uint64_t changed = inserted ? countAfter - countBefore : countBefore - countAfter;
    // Round 3 (finding 3): the offset the change scrolled the rows by (a collapse near the content's end clamps it). Every row
    // moves by it on screen, so it is part of the change: the rows start from where they were drawn and glide by it too. A
    // scroll of more than the viewport leaves nothing of the old picture in view: the change lands at once.
    const double scrolledDip = _verticalScrollDip - scrollBeforeDip;
    if (const D2D1_RECT_F viewport = GetContentRect(); std::abs(scrolledDip) > static_cast<double>((std::max)(1.0f, viewport.bottom - viewport.top)))
    {
        ClearTreeExpansionAnimation();
        return;
    }
    if (_layoutTransition && ! _layoutTransition->recorder.IsAtRest() && _layoutTransition->rowCount != countBefore)
        _layoutTransition->recorder.Land(); // the model moved on unseen: what was gliding lands
    if (! _layoutTransition)
    {
        try
        {
            _layoutTransition.reset(new Detail::TreeLayoutTransition());
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
    }
    Detail::TreeLayoutTransition& transition = *_layoutTransition;
    // One picture at a time: an earlier one goes (the recorder no longer draws it), a collapse's own is adopted (M1). H1: only
    // when every row drawn in it is one the change removed (MakeCollapseGhost read only the rows the viewport shows, so a run
    // that ended above them is known only now); otherwise the rows below glide without it.
    transition.ghost = Detail::PageSnapshot{};
    if (! inserted && picture && picture->shot.bitmap && picture->rowsEnd <= static_cast<uint64_t>(row) + 1u + changed)
    {
        transition.ghost                 = std::move(picture->shot);
        transition.ghostContext          = std::move(picture->context);
        transition.ghostContentTopDip    = picture->contentTopDip;
        transition.ghostContentBottomDip = picture->contentBottomDip;
    }
    const uint64_t nowUs           = Detail::AnimationClockUs(host.GetAnimationTickMs());
    const Detail::ListExtents rows = TreeRows(_rowHeightDip, static_cast<uint64_t>(countAfter));
    // Uniform rows: the extent of the rows inserted or removed is their count times the row height (ListExtents, no walk).
    const float extent = static_cast<float>(TreeRows(_rowHeightDip).TopOf(changed));
    const bool ghost   = ! inserted && transition.ghost.bitmap;
    // A collapse's picture shows the removed rows the viewport showed. Rows of the run below the viewport have no picture:
    // the rows below start from the picture's bottom (the viewport's bottom edge, where they were hidden anyway) rather than
    // from below those rows, so the picture and the rows below them never part.
    float bandExtent = extent;
    if (ghost)
    {
        const uint64_t below     = static_cast<uint64_t>(row) + 1u + changed; // the first row below, numbered before the change
        const double belowBefore = TreeRows(_rowHeightDip, static_cast<uint64_t>(countBefore)).TopOf(below) +
                                   DrawnRowOffset(transition.recorder, below, nowUs, host.DipsToPixels(1.0f));
        const double hidden      = belowBefore - static_cast<double>(transition.ghostContentBottomDip);
        bandExtent               = static_cast<float>((std::clamp)(static_cast<double>(extent) - hidden, 0.0, static_cast<double>(extent)));
    }
    // The rows are drawn on whole device pixels (Paint): the glide lands once its offset is within half a device pixel, past
    // which no frame could show it move. The scroll is the change's shift: the recorder's shift band from row 0 holds no rows,
    // and every row starts moved back by it (DrawnBandOffset keeps its sign). Round 4 (third review, finding 1): one call, so
    // the shift never lands the band this change makes.
    static_cast<void>(transition.recorder.ChangeBands(Detail::LayoutBandChange{.at             = static_cast<uint64_t>(row) + 1u,
                                                                               .inserted       = inserted ? changed : 0u,
                                                                               .removed        = inserted ? 0u : changed,
                                                                               .extent         = bandExtent,
                                                                               .ghost          = ghost,
                                                                               .shift          = static_cast<float>(scrolledDip),
                                                                               .settleDistance = host.PixelsToDip(0.5f)},
                                                      nowUs,
                                                      Detail::HostMotionPolicy(host)));
    transition.itemId   = itemId;
    transition.rowCount = countAfter;
#if DXUI_ENABLE_DIAGNOSTICS
    ++_debugExpansionCaptureCount;
#endif
    transition.ghostDeltaDip         = 0.0f;
    const TreeGlideGeometry geometry = ghost ? SampleTreeGlide(transition, rows, 0.0f, 0.0, host.DipsToPixels(1.0f), nowUs) : TreeGlideGeometry{};
    if (geometry.ghostSegment != 0u)
    {
        // In content coordinates (scroll 0): the picture keeps its distance to the rows below as Paint draws them now, so it
        // starts exactly where it was made and then moves with them by whole device pixels. It was made at the scroll offset
        // before the change: the scroll the change made (in the rows' offsets, the band above) moves it back there.
        transition.ghostDeltaDip = transition.ghostContentTopDip + static_cast<float>(scrolledDip) - geometry.ghostRowsBelowTop;
    }
    else
        transition.ghost = Detail::PageSnapshot{};
    if (transition.recorder.IsAtRest())
    {
        ClearTreeExpansionAnimation();
        return;
    }
    // Last: the request can run the application's code (an embedded host's invalidation callback).
    RequestMotionTicks(host);
}

void Tree::ClearTreeExpansionAnimation() noexcept
{
    _layoutTransition.reset();
}

bool Tree::HasActiveTreeExpansionAnimation() const noexcept
{
    return _layoutTransition && ! _layoutTransition->recorder.IsAtRest();
}

TreeGlideGeometry TreeTransitionAccess::Geometry(const Tree& tree, uint64_t nowUs) noexcept
{
    const ControlHost* const host = tree.GetHost();
    if (! host || ! tree.HasActiveTreeExpansionAnimation())
        return TreeGlideGeometry{};
    const ITreeModel* const model = tree._model;
    const uint64_t count          = model ? static_cast<uint64_t>(model->GetVisibleItemCount()) : 0u;
    return SampleTreeGlide(
        *tree._layoutTransition, TreeRows(tree._rowHeightDip, count), tree.GetContentRect().top, tree._verticalScrollDip, host->DipsToPixels(1.0f), nowUs);
}

size_t TreeTransitionAccess::HeldBytes(const Tree& tree) noexcept
{
    return tree._layoutTransition ? sizeof(Detail::TreeLayoutTransition) + tree._layoutTransition->recorder.HeapBytes() : 0u;
}

uint64_t TreeTransitionAccess::GhostBytes(const Tree& tree) noexcept
{
    return tree._layoutTransition ? tree._layoutTransition->ghost.Bytes() : 0u;
}

Detail::MotionSample TreeTransitionAccess::RowMotion(const Tree& tree, uint64_t index, uint64_t nowUs) noexcept
{
    Detail::MotionSample motion{};
    if (! tree._layoutTransition)
        return motion;
    std::array<Detail::LayoutBandSample, Detail::LayoutTransitionRecorder::kMaxBands> bands{};
    const size_t count = tree._layoutTransition->recorder.SampleBands(nowUs, bands);
    for (size_t band = 0u; band < count && bands[band].from <= index; ++band)
    {
        motion.value += bands[band].offset;
        motion.velocity += bands[band].velocity;
    }
    return motion;
}

size_t TreeTransitionAccess::BandCount(const Tree& tree) noexcept
{
    return tree._layoutTransition ? tree._layoutTransition->recorder.BandCount() : 0u;
}

void Tree::ReorderGlideDeleter::operator()(ReorderGlide* glide) const noexcept
{
    delete glide;
}

bool Tree::IsReorderGliding() const noexcept
{
    return _reorderGlide && _reorderGlide->IsGliding();
}

void Tree::LandReorderGlide(bool repaint) const noexcept
{
    if (! _reorderGlide)
        return;
    // Every state change first, the repaint last: a repaint request can run the application's code, which may take the Tree out
    // of its host or destroy it, so nothing of the Tree or of its block is touched after it, and the caller that asks for it
    // checks the Tree's lifetime after this returns. The other callers repaint the whole Tree after, under their own check.
    ControlHost* repaintHost = nullptr;
    D2D1_RECT_F repaintRect{};
    if (repaint && _reorderGlide->IsGliding())
    {
        repaintHost = GetHost();
        repaintRect = _reorderGlide->rowsRect;
    }
    _reorderGlide->Land();
    _reorderGlide->marked        = false;
    _reorderGlide->changePending = false;
    _reorderGlide->drawnValid    = false;
    if (! IsReorderDragging())
        _reorderGlide.reset();
    if (repaintHost)
    {
        // The landing's repaint changes nothing a UI Automation client reads: declared.
        const AttestedInvalidation declared(repaintHost);
        PaintExtentAccess::InvalidateInk(*repaintHost, *this, repaintRect);
    }
}

bool Tree::AdvanceReorderGlide(ControlHost& host, uint64_t nowTickMs) noexcept
{
    if (! _reorderGlide || ! _reorderGlide->IsGliding())
        return false;
    ReorderGlide& glide = *_reorderGlide;
    // The panels' frozen test seam: the glide neither advances, lands nor asks for frames.
    if (Detail::LayoutGlideFrozenProgress() >= 0.0f)
        return false;
    const uint64_t nowUs = Detail::AnimationClockUs(nowTickMs);
    const bool lands     = Detail::MotionLandsAtOnce(&host, *this, MotionClass::Spatial) || ! MotionScheduleAccess::IsSeen(host, *this) ||
                           ! glide.glideKey.SamePlaces(ReorderGlide::MakeKey(*this, host), true) || glide.progress.StartsAfter(nowUs);
    if (lands)
        glide.progress.Land();
    else
        static_cast<void>(glide.progress.Advance(nowUs, Detail::HostMotionPolicy(host)));
    // Each frame, and the landing's, repaints the rows' area alone: never the frame or the scroll bar. The repaint is last: a
    // repaint request can run the application's code, which may take the Tree out of its host or destroy it, so nothing of the
    // Tree or of its block is read or written after it.
    const D2D1_RECT_F rowsRect = glide.rowsRect;
    const bool continues       = ! glide.progress.IsAtRest();
    if (! continues)
    {
        glide.Land();
        if (glide.Idle(*this))
            _reorderGlide.reset();
    }
    {
        // A glide frame and its landing change nothing a UI Automation client reads: declared.
        const AttestedInvalidation declared(&host);
        PaintExtentAccess::InvalidateInk(host, *this, rowsRect);
    }
    return continues;
}

bool TreeTransitionAccess::IsReorderGliding(const Tree& tree) noexcept
{
    return tree.IsReorderGliding();
}

size_t TreeTransitionAccess::ReorderMovingRows(const Tree& tree) noexcept
{
    return tree._reorderGlide ? tree._reorderGlide->movingCount : 0u;
}

bool TreeTransitionAccess::IsReorderDropMarked(const Tree& tree) noexcept
{
    return tree._reorderGlide && (tree._reorderGlide->marked || tree._reorderGlide->changePending);
}

size_t TreeTransitionAccess::ReorderHeldBytes(const Tree& tree) noexcept
{
    return tree._reorderGlide ? sizeof(Tree::ReorderGlide) : 0u;
}

float TreeTransitionAccess::ReorderRowOffset(const Tree& tree, uint64_t itemId) noexcept
{
    const ControlHost* const host = tree.GetHost();
    if (! host || ! tree.IsReorderGliding())
        return 0.0f;
    const Tree::ReorderGlide& glide              = *tree._reorderGlide;
    const Tree::ReorderGlide::Place* const start = Tree::ReorderGlide::Lookup(glide.moving, glide.movingCount, itemId);
    return start ? Tree::ReorderGlide::Offset(start->top, glide.ShownProgress(*host), PaintExtentAccess::PixelScale(*host)) : 0.0f;
}

float Tree::GetTreeExpansionProgress(uint64_t nowTickMs) const noexcept
{
    if (! HasActiveTreeExpansionAnimation())
        return 1.0f;
    // How far the rows have travelled: the band furthest from its rest decides (a spring's overshoot reads 1). Round 4: the
    // shift band's extent is signed (a clamp's is negative), so its size is taken.
    std::array<Detail::LayoutBandSample, Detail::LayoutTransitionRecorder::kMaxBands> bands{};
    const size_t count = _layoutTransition->recorder.SampleBands(Detail::AnimationClockUs(nowTickMs), bands);
    float progress     = 1.0f;
    for (size_t index = 0u; index < count; ++index)
        if (const float extent = std::fabs(bands[index].extent); extent > 0.0f)
            progress = (std::min)(progress, std::clamp(1.0f - (std::fabs(bands[index].offset) / extent), 0.0f, 1.0f));
    return progress;
}

std::optional<size_t> Tree::FindNextTypeaheadMatch(std::wstring_view prefix) const noexcept
{
    const Failure::Scope outerFailureScope;
    const TreeModelQueryGuard guard(*this, GetLifetimeToken(), _model);
    const ITreeModel* const model = _model;
    if (! model || prefix.empty())
    {
        return std::nullopt;
    }

    const size_t itemCount = model->GetVisibleItemCount();
    if (! guard.IsCurrent())
        return std::nullopt;
    if (itemCount == 0u)
    {
        return std::nullopt;
    }

    const std::optional<size_t> currentIndex = FindFocusedVisibleIndex();
    if (! guard.IsCurrent())
        return std::nullopt;
    const size_t startIndex = currentIndex ? ((currentIndex.value() + (prefix.size() == 1u ? 1u : 0u)) % itemCount) : 0u;
    TreeItemData item;
    for (size_t offset = 0u; offset < itemCount; ++offset)
    {
        const size_t visibleIndex = (startIndex + offset) % itemCount;
        // W10.3: a row that is not Ready is skipped unread: its text is not there to match.
        const bool ready = GetRowContentState(visibleIndex) == ModelRowState::Ready;
        if (! guard.IsCurrent())
            return std::nullopt;
        if (! ready)
            continue;
        if (! TryControlCallback([&] { ReadTreeItem(*model, visibleIndex, item); }) || ! guard.IsCurrent())
            return std::nullopt;
        ++Detail::Work().lists.treeRowContentReads;
        if (StartsWithInsensitive(item.text, prefix))
        {
            return visibleIndex;
        }
    }
    return std::nullopt;
}
} // namespace DxUi
