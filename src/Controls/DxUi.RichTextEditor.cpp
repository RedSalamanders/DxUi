#include <DxUi/Failure.h>

#include "DxUi.Internal.h"
#include "DxUi.MarkdownLabels.h"
#include "DxUi.MotionPolicy.h"
#include "DxUi.PaintIndex.h"
#include "DxUi.RichAccessibilityEpoch.h"
#include "DxUi.RichCodeInk.h"
#include "DxUi.RichEditorLayout.h"
#include "DxUi.RichFileReferenceContext.h"
#include "DxUi.RichImagePaths.h"
#include "DxUi.RichImageResources.h"
#include "DxUi.RichPreparationJobs.h"
#include "DxUi.RichSemanticGeometry.h"
#include "DxUi.RichSemanticValues.h"
#include "DxUi.RichSourceGuides.h"
#include "DxUi.RichSourceInk.h"
#include "DxUi.RichSourceWindow.h"
#include "DxUi.ScrollMotion.h"
#include "DxUi.SemanticExtensions.h"
#include "DxUi.TextElements.h"
#include "Support/Diagnostics.h"
#include "TextClipboard.h"
#include <DxUi/AccessibilityTextUnits.h>
#include <DxUi/RichTextLayout.h>
#include <UIAutomation.h>
#include <atomic>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <typeinfo>
#include <variant>
#include <wil/result.h>

namespace DxUi
{
namespace
{
// A wheel line in a rich text view (W5.7): a notch scrolls the user's wheel lines of it, 48 DIP at the default three lines,
// as the fixed notch scrolled before.
constexpr float kRichTextWheelLineDip = 16.0f;

#if DXUI_ENABLE_DIAGNOSTICS
// Distinct observable literals preserve the selected staging origin under
// Release ICF/LTCG. This test marker does not synchronize application state.
std::atomic<unsigned> diagnosticOriginMarker{};
[[noreturn]] __declspec(noinline) void SemanticStagingDiagnosticThrowOrigin(const std::logic_error& error)
{
    diagnosticOriginMarker.store(1u, std::memory_order_relaxed);
    throw error;
}
[[noreturn]] __declspec(noinline) void NativeGeometryDiagnosticThrowOrigin(const std::logic_error& error)
{
    diagnosticOriginMarker.store(2u, std::memory_order_relaxed);
    throw error;
}
#endif
// Word movement and deletion over the prepared display without flattening it (W7.4): the semantic map's contiguous display
// is read in place, the block-based v0 display through a window around the position. Results equal the whole-text rules.
size_t DisplayWordBoundary(const RichText::Detail::RichEditorLayout& layout, size_t position, bool previous)
{
    if (const auto display = layout.ContiguousDisplayText())
        return previous ? FindPreviousWordBoundary(*display, position) : FindNextWordBoundary(*display, position);
    const auto unitAt = [&layout](size_t index) { return layout.DisplayUnit(index); };
    return previous ? RichText::Detail::WindowedPreviousWordBoundary(layout.DisplayLength(), position, unitAt)
                    : RichText::Detail::WindowedNextWordBoundary(layout.DisplayLength(), position, unitAt);
}
bool MarkdownCommandInputBlocked(const ControlHost* host, const Control* control) noexcept
{
    if (! host || host->GetFocusControl() != control)
        return false;
    const auto composition = host->GetNativeTextCompositionActive(control);
    return (host->HasActiveNativeTextInputSession() && ! composition) || composition.value_or(false);
}
bool IsMarkdownHeading(RichText::MarkdownBlockKind kind) noexcept
{
    return kind == RichText::MarkdownBlockKind::AtxHeading || kind == RichText::MarkdownBlockKind::SetextHeading;
}
size_t TableCellElement(const RichText::SemanticDocument& document, size_t table, size_t row, size_t column)
{
    using namespace RichText;
    const auto elements = document.Elements();
    if (table >= elements.size() || elements[table].role != SemanticRole::Table || row >= elements[table].rows || column >= elements[table].columns)
        return MarkdownNoNode;
    auto currentRow = elements[table].firstChild;
    for (size_t i = 0u; i < row && currentRow != MarkdownNoNode; ++i)
        currentRow = elements[currentRow].nextSibling;
    if (currentRow == MarkdownNoNode || elements[currentRow].role != SemanticRole::Row)
        return MarkdownNoNode;
    auto cell = elements[currentRow].firstChild;
    for (size_t i = 0u; i < column && cell != MarkdownNoNode; ++i)
        cell = elements[cell].nextSibling;
    return cell != MarkdownNoNode && elements[cell].role == SemanticRole::Cell ? cell : MarkdownNoNode;
}
size_t MarkdownJoinBoundary(const RichText::SemanticDocument& document, const RichText::MarkdownNode& node, bool backwards)
{
    auto edge = backwards ? node.block.content.first : node.block.content.last;
    if (backwards && node.block.kind == RichText::MarkdownBlockKind::AtxHeading && node.block.content.first == node.block.content.last)
        return edge;
    if (backwards && node.firstInline != RichText::MarkdownNoNode)
        edge = document.Syntax()->Inlines()[node.firstInline].source.first;
    const auto& map = document.Map();
    return map.ToSource(map.ToDisplay(edge), backwards ? RichText::MappingAffinity::Leading : RichText::MappingAffinity::Trailing);
}
// An extended visual selection can end just inside the next bold opener
// (e.g. Ctrl+Shift+Right over "one **two**"). Delete only visible fragments
// within one inline body. The planner still owns removal of emptied wrappers.
std::vector<RichText::MarkdownRange> SelectedInlineFragments(const RichText::SemanticDocument& document, RichText::MarkdownRange selection)
{
    using namespace RichText;
    for (const auto& node : document.Syntax()->Nodes())
    {
        if ((node.block.kind != MarkdownBlockKind::Paragraph && ! IsMarkdownHeading(node.block.kind)) || selection.first < node.block.content.first ||
            selection.last > node.block.content.last || node.lines.size() != 1u)
            continue;
        const auto& map    = document.Map();
        const auto display = map.DisplayRanges(selection);
        if (display.size() != 1u)
            break;
        auto fragments = map.SourceRanges(display.front());
        if (! fragments.empty() && fragments.front().first >= selection.first && fragments.back().last <= selection.last)
            return fragments;
        break;
    }
    return {};
}
std::optional<RichText::MarkdownListKind> UniformListKind(const RichText::MarkdownSyntax& syntax,
                                                          std::size_t first,
                                                          std::size_t last,
                                                          std::size_t& ancestorSteps) noexcept
{
    using namespace RichText;
    const auto& nodes = syntax.Nodes();
    // Common depths use a small fixed stack. Deeper valid syntax restores the
    // parent item from syntax links, preserving exactness without heap storage.
    std::array<std::size_t, 64u> items;
    std::size_t depth = 0u, cursor = first;
    std::size_t active = MarkdownNoNode;
    std::optional<MarkdownListKind> result;
    bool mixed           = false;
    const auto kindAtTop = [&]() noexcept
    {
        if (! depth)
            return MarkdownListKind::None;
        const auto& item = nodes[active];
        if (item.task != MarkdownTask::None)
            return MarkdownListKind::Task;
        const auto marker = nodes[item.parent].listMarker;
        return marker == L'.' || marker == L')' ? MarkdownListKind::Ordered : MarkdownListKind::Unordered;
    };
    const auto consume = [&](std::size_t boundary) noexcept
    {
        const auto end = std::min(boundary, last);
        if (end <= cursor)
            return;
        const auto kind = kindAtTop();
        if (result && result.value() != kind)
            mixed = true;
        else if (! result)
            result = kind;
        cursor = end;
    };
    std::size_t node = 0u;
    bool entering    = true;
    while (node != MarkdownNoNode && ! mixed && cursor < last)
    {
        const auto& current = nodes[node];
        if (entering)
        {
            if (current.block.kind == MarkdownBlockKind::ListItem)
            {
                consume(current.block.source.first);
                if (depth < items.size())
                    items[depth] = node;
                ++depth;
                active = node;
            }
            if (current.firstChild != MarkdownNoNode)
            {
                node = current.firstChild;
                continue;
            }
        }
        if (current.block.kind == MarkdownBlockKind::ListItem)
        {
            consume(current.block.source.last);
            --depth;
            if (! depth)
                active = MarkdownNoNode;
            else if (depth <= items.size())
                active = items[depth - 1u];
            else
            {
                active = current.parent;
                while (active != MarkdownNoNode && nodes[active].block.kind != MarkdownBlockKind::ListItem)
                {
                    ++ancestorSteps;
                    active = nodes[active].parent;
                }
            }
        }
        if (current.nextSibling != MarkdownNoNode)
        {
            node     = current.nextSibling;
            entering = true;
        }
        else
        {
            node     = current.parent;
            entering = false;
        }
    }
    consume(last);
    if (mixed)
        return std::nullopt;
    return result.value_or(MarkdownListKind::None);
}
wchar_t AutoPairClosing(wchar_t character) noexcept
{
    switch (character)
    {
        case L'(': return L')';
        case L'[': return L']';
        case L'{': return L'}';
        case L'"':
        case L'\'':
        case L'*':
        case L'_': return character;
        default: return 0;
    }
}
enum class AutoFormatMatch
{
    None,
    Prefix,
    Marker,
    Fence,
    Rule
};
AutoFormatMatch MatchAutoFormat(std::wstring_view value) noexcept
{
    if (value.empty())
        return AutoFormatMatch::None;
    const auto complete = value.back() == L' ';
    const auto marker   = complete ? value.substr(0u, value.size() - 1u) : value;
    if (marker.empty())
        return AutoFormatMatch::None;
    if (marker.front() == L'#' && marker.size() <= 6u && marker.find_first_not_of(L'#') == marker.npos)
        return complete ? AutoFormatMatch::Marker : AutoFormatMatch::Prefix;
    if (marker == L"-" || marker == L"+" || marker == L"*" || marker == L">")
        return complete ? AutoFormatMatch::Marker : AutoFormatMatch::Prefix;
    if (! complete && marker == L"--")
        return AutoFormatMatch::Prefix;
    if (! complete && marker == L"---")
        return AutoFormatMatch::Rule;
    if (! complete && (marker.front() == L'`' || marker.front() == L'~') && marker.size() <= 3u && marker.find_first_not_of(marker.front()) == marker.npos)
        return marker.size() == 3u ? AutoFormatMatch::Fence : AutoFormatMatch::Prefix;
    auto digits = size_t{};
    while (digits < marker.size() && digits < 9u && marker[digits] >= L'0' && marker[digits] <= L'9')
        ++digits;
    if (! digits)
        return AutoFormatMatch::None;
    if (digits == marker.size())
        return complete ? AutoFormatMatch::None : AutoFormatMatch::Prefix;
    if (digits + 1u == marker.size() && (marker[digits] == L'.' || marker[digits] == L')'))
        return complete ? AutoFormatMatch::Marker : AutoFormatMatch::Prefix;
    return AutoFormatMatch::None;
}
// Group complete UTF-16 text elements without splitting supplementary scalars
// or combining sequences. Punctuation and whitespace still terminate a run.
bool IsHistoryWordElement(std::wstring_view text) noexcept
{
    if (text.empty())
        return false;
    for (size_t i = 0u; i < text.size(); ++i)
    {
        const auto c = text[i];
        if (IsUtf16LeadSurrogate(c))
        {
            if (++i == text.size() || ! IsUtf16TrailSurrogate(text[i]))
                return false;
            continue;
        }
        if (IsUtf16TrailSurrogate(c))
            return false;
        WORD type1 = 0u, type3 = 0u;
        if (c != L'_' && c != L'\u200d' &&
            (! GetStringTypeW(CT_CTYPE1, &c, 1, &type1) ||
             ((type1 & (C1_ALPHA | C1_DIGIT)) == 0u &&
              (! GetStringTypeW(CT_CTYPE3, &c, 1, &type3) || (type3 & (C3_NONSPACING | C3_DIACRITIC | C3_VOWELMARK)) == 0u))))
            return false;
    }
    return true;
}
// Pairing consults at most one adjacent scalar/CRLF using the existing undo
// word policy. It never materializes the complete document or splits UTF-16.
std::wstring AutoPairAdjacentSource(const RichText::SourceSnapshot& source, size_t caret, bool before)
{
    const auto length = source.Length();
    if (caret > length || (before ? caret == 0u : caret == length))
        return {};
    auto first = before ? caret - 1u : caret;
    auto last  = before ? caret : caret + 1u;
    if (first && ! source.IsBoundary(first))
        --first;
    if (last < length && ! source.IsBoundary(last))
        ++last;
    return source.Slice(first, last);
}
std::wstring CodeCopyText(const RichText::SemanticDocument& document, const RichText::SemanticElement& element)
{
    const auto& syntax = *document.Syntax();
    if (element.syntaxNode >= syntax.Nodes().size())
        return std::wstring(0u, L' ');
    RichText::Detail::SemanticValue value;
    RichText::Detail::NormalizeSemanticLeaf(syntax, element.syntaxNode, value, true);
    return std::wstring(value.text);
}
D2D1_COLOR_F ResolveMarkdownQuoteFill(const ThemePalette& theme, const TextFieldVisualStyle& style) noexcept
{
    if (theme.highContrast)
        return style.fill;
    // Document adapters can share input/card colors. Blend neutral ink so the
    // quote remains visible over either a light or dark document surface.
    auto ink = style.text;
    ink.a *= .08f;
    return CompositeOverBackground(ink, style.fill);
}
D2D1_COLOR_F DecorationColor(const ThemePalette& theme, RichTextDecorationRole role) noexcept
{
    if (theme.highContrast)
        return theme.text;
    switch (role)
    {
        case RichTextDecorationRole::Accent: return theme.accent;
        case RichTextDecorationRole::Subdued: return theme.subduedText;
        case RichTextDecorationRole::Warning: return theme.warningText;
        case RichTextDecorationRole::Error: return theme.errorText;
    }
    return theme.text;
}
// A single open path repeats across the visible line. The two halves meet
// at horizontal tangents, including where the next tile starts.
constexpr float WavePeriod    = 5.0f;
constexpr unsigned WaveCycles = 32u;
constexpr float WaveWidth     = WaveCycles * WavePeriod;
HRESULT PrepareSquiggle(ControlHost& host, wil::com_ptr<ID2D1PathGeometry>& wave)
{
    auto* context = host.GetDeviceContext();
    if (! context)
        return E_UNEXPECTED;
    wil::com_ptr<ID2D1Factory> factory;
    context->GetFactory(factory.put());
    wil::com_ptr<ID2D1PathGeometry> path;
    RETURN_IF_FAILED(CountedCreatePathGeometry(factory, path.put()));
    wil::com_ptr<ID2D1GeometrySink> sink;
    RETURN_IF_FAILED(path->Open(sink.put()));
    constexpr float amplitude = .9f, half = WavePeriod / 2.0f;
    sink->BeginFigure(D2D1::Point2F(0.0f, amplitude), D2D1_FIGURE_BEGIN_HOLLOW);
    for (unsigned i = 0u; i < 2u * WaveCycles; ++i)
    {
        const auto x = static_cast<float>(i) * half;
        const auto y = i % 2u ? -amplitude : amplitude;
        sink->AddBezier(D2D1::BezierSegment(D2D1::Point2F(x + half * .4f, y), D2D1::Point2F(x + half * .6f, -y), D2D1::Point2F(x + half, -y)));
    }
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    RETURN_IF_FAILED(sink->Close());
    wave.swap(path);
    return S_OK;
}

void DrawSquiggle(ID2D1RenderTarget* context, ID2D1PathGeometry* wave, ID2D1Brush* brush, D2D1_RECT_F bounds, D2D1_RECT_F viewport, float originX) noexcept
{
    const auto first = std::max(bounds.left, viewport.left), last = std::min(bounds.right, viewport.right);
    if (! wave || last <= first)
        return;
    // Anchor the phase to the document so adjoining styled spans form one
    // wave and clipping a scrolled line cannot restart it at the viewport.
    const auto start = originX + std::floor((first - originX) / WavePeriod) * WavePeriod;
    D2D1_MATRIX_3X2_F saved{};
    context->GetTransform(&saved);
    context->PushAxisAlignedClip(D2D1::RectF(first, viewport.top, last, viewport.bottom), D2D1_ANTIALIAS_MODE_ALIASED);
    const auto restore = wil::scope_exit([&]() noexcept
    {
        context->SetTransform(saved);
        context->PopAxisAlignedClip();
    });
    for (unsigned tile = 0u; tile < 1024u; ++tile)
    {
        const auto x = start + static_cast<float>(tile) * WaveWidth;
        if (x >= last)
            break;
        context->SetTransform(D2D1::Matrix3x2F::Translation(x, bounds.bottom - 2.0f) * saved);
        context->DrawGeometry(wave, brush, 1.15f);
    }
}
// Preparation-only source coverage: unlike raw coordinate-range merging this
// preserves the active-highlight role, which takes priority over ordinary ink.
void UnionHighlights(std::span<const RichTextSourceHighlight> input,
                     std::span<const RichText::MarkdownRange> atomic,
                     std::vector<RichTextSourceHighlight>& output)
{
    struct Edge
    {
        size_t at{};
        int normal{}, current{};
    };
    std::vector<Edge> edges(0u);
    edges.reserve(input.size() * 2u);
    const auto snap = [&](size_t position, bool trailing)
    {
        const auto next = std::upper_bound(atomic.begin(), atomic.end(), position, [](size_t value, const auto& range) { return value < range.first; });
        if (next != atomic.begin())
        {
            const auto& range = *std::prev(next);
            if (range.first < position && position < range.last)
                return trailing ? range.last : range.first;
        }
        return position;
    };
    for (const auto& range : input)
        if (range.length)
        {
            edges.push_back({snap(range.start, false), range.current ? 0 : 1, range.current ? 1 : 0});
            edges.push_back({snap(range.start + range.length, true), range.current ? 0 : -1, range.current ? -1 : 0});
        }
    std::ranges::sort(edges, {}, &Edge::at);
    size_t previous = 0u, at = 0u;
    int normal = 0, current = 0;
    while (at < edges.size())
    {
        const auto position = edges[at].at;
        if (position > previous && (normal > 0 || current > 0))
        {
            const bool active = current > 0;
            if (! output.empty() && output.back().current == active && output.back().start + output.back().length == previous)
                output.back().length += position - previous;
            else
                output.push_back({previous, position - previous, active});
        }
        do
        {
            normal += edges[at].normal;
            current += edges[at].current;
            ++at;
        } while (at < edges.size() && edges[at].at == position);
        previous = position;
    }
}
} // namespace
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
struct RichTextEditor::State
{
    std::size_t lastListStateAncestorSteps{};
    explicit State(std::wstring text) : document(std::move(text)), searchQuery(0u, L' '), documentFilePath(0u, L' ')
    {
    }
    RichText::Document document;
    struct PreparedCommandState
    {
        PreparedCommandState(const RichText::MarkdownCommandRequest& value,
                             const RichText::SourceSnapshot& sourceValue,
                             std::shared_ptr<const RichText::MarkdownSyntax> syntaxValue)
            : request(value),
              text(value.text),
              destination(value.destination),
              title(value.title),
              source(sourceValue),
              syntax(std::move(syntaxValue))
        {
            // The key owns each payload; the scalar request never retains the
            // caller's borrowed views.
            request.text        = {};
            request.destination = {};
            request.title       = {};
        }
        bool Matches(const RichText::MarkdownCommandRequest& value) const noexcept
        {
            return request.command == value.command && request.listKind == value.listKind && request.style == value.style &&
                   request.quoteAction == value.quoteAction && request.mathDisplay == value.mathDisplay && request.headingLevel == value.headingLevel &&
                   request.listStart == value.listStart && request.targetCell == value.targetCell && request.tableColumns == value.tableColumns &&
                   request.tableBodyRows == value.tableBodyRows && request.tableAlignment == value.tableAlignment && request.enterPolicy == value.enterPolicy &&
                   request.tableInputFormat == value.tableInputFormat && request.tableCellCaretOffset == value.tableCellCaretOffset && text == value.text &&
                   destination == value.destination && title == value.title;
        }
        RichText::MarkdownCommandRequest request;
        std::wstring text, destination, title;
        RichText::SourceSnapshot source;
        std::shared_ptr<const RichText::MarkdownSyntax> syntax;
        const ControlHost* host{};
        const void* geometry{};
        uint64_t revision{}, selectionEpoch{}, bindingRevision{}, imageLocationRevision{};
        size_t sourceCaretSite = RichText::MarkdownNoNode;
        bool layoutCurrent{}, available{};
    };
    std::unique_ptr<PreparedCommandState> preparedCommand;
    struct TypingRun
    {
        enum class Kind
        {
            Insert,
            Backspace,
            Delete
        } kind = Kind::Insert;
        uint64_t revision{}, selectionEpoch{}, lastTick{};
        size_t caret{}, units{};
    };
    std::optional<TypingRun> typingRun;
    RichTextEditorAppearance appearance;
    RichTextLinkUnderlinePolicy linkUnderlinePolicy = RichTextLinkUnderlinePolicy::Always;
    std::optional<RichText::MarkdownRange> hoveredLink;
    std::optional<RichText::MarkdownRange> caretLink;
    std::shared_ptr<const std::function<void(const RichTextLinkActivation&)>> onLinkActivated;
    std::shared_ptr<const std::function<void(RichText::Selection, float)>> onHeadingLinkNavigated;
    std::shared_ptr<const std::function<void(const RichTextImageActivation&)>> onImageActivated;
    std::weak_ptr<const RichText::SemanticDocument> keyboardNavigationDocument;
    size_t keyboardNavigationElement = RichText::MarkdownNoNode;
    struct TaskFocusIntent
    {
        RichText::MarkdownRange marker;
        uint64_t revision{}, selectionEpoch{};
    };
    std::optional<TaskFocusIntent> taskFocusIntent;
    std::vector<RichTextSourceHighlight> highlights;
    std::vector<RichTextDecoration> decorations;
    std::shared_ptr<const RichTextContextMenuLabels> contextMenuLabels;
    std::wstring searchQuery;
    RichText::SourceSearchOptions searchOptions;
    bool searchShortcutsEnabled = false;
    std::shared_ptr<const std::function<void()>> onFindRequested;
    bool markdownShortcutsEnabled  = false;
    bool autoPairEnabled           = false;
    bool smartTypographyEnabled    = false;
    bool markdownAutoFormatEnabled = false;
    struct AutoFormatRun
    {
        uint64_t revision{}, selectionEpoch{}, lastTick{};
        size_t caret{}, lineStart{};
        bool nested{};
        std::shared_ptr<const std::wstring> continuationPrefix;
    };
    std::optional<AutoFormatRun> autoFormatRun;
    struct SmartTypingSite
    {
        uint64_t revision{};
        size_t caret{};
    };
    std::optional<SmartTypingSite> smartTypingSite;
    std::shared_ptr<const std::function<void()>> onLinkEditRequested;
    struct HighlightRectangle
    {
        D2D1_RECT_F rectangle{};
        bool current{};
    };
    struct DecorationRectangle
    {
        D2D1_RECT_F rectangle{};
        RichTextDecorationKind kind{};
        RichTextDecorationRole role{};
    };
    std::vector<D2D1_RECT_F> selectionRectangles{0u};
    std::vector<HighlightRectangle> highlightRectangles{0u};
    std::vector<float> highlightBottoms{0u};
    std::vector<DecorationRectangle> decorationRectangles{0u};
    RichText::Detail::PaintIndex decorationPaintIndex;
    RichTextDecorationStatus decorationStatus = RichTextDecorationStatus::None;
    size_t decorationRectangleLimit           = 4096u;
    std::vector<D2D1_RECT_F> compositionRectangles{0u}, conversionRectangles{0u};
    wil::com_ptr<ID2D1PathGeometry> selectionMask;
    wil::com_ptr<ID2D1PathGeometry> squiggle;
    wil::com_ptr<ID2D1Layer> selectionLayer;
    float selectionLayerWidth{}, selectionLayerHeight{};
    uint64_t selectionLayerGeneration{};
    bool overlaySelectionDirty = true, overlayHighlightsDirty = true;
    bool focusMode = false;
    std::wstring documentFilePath;
    uint64_t imageLocationRevision = 1u;
    std::optional<RichText::SourceSnapshot> imageSource;
    RichText::Detail::RichImageResources images;
    RichText::Detail::RichEditorLayout layout;
    // W10.2: the parse and the semantic build, either here or away in a work item of the host's borrowed scheduler.
    RichText::Detail::ScheduledMarkdownParser markdown;
    RichText::Detail::ScheduledSemanticBuilder semantic;
    // Where their items report; created for the first item. Items hold it weakly: one completed after the editor is gone
    // reports nowhere.
    std::shared_ptr<RichText::Detail::PreparationSink> preparationSink;
    // The request an away item prepares: the revision it parses, the syntax it builds.
    uint64_t markdownItemRevision = 0u;
    std::shared_ptr<const RichText::MarkdownSyntax> semanticItemSyntax;
    // Where the current request's parse and build run while the host lends a scheduler (decision of 6 December 2026: the first
    // slice stays on the owner). Without a scheduler it is not read. The slice belongs to the request: every request starts at
    // Owner, whether the one before it finished (its parse and build done), was abandoned (RetireLayout, an invisible editor)
    // or was cut short: an edit, a new read-only snapshot or adopted syntax, a parse begun afresh (a new revision or region,
    // or after its parser was replaced), a build begun again on a replaced builder, or a Submit that changed the editor.
    enum class PreparationSlice : uint8_t
    {
        Owner,       // the request's first slice (one cooperative turn's budget) runs on the owner, as without a scheduler
        Scheduler,   // the first slice is spent: whatever is left of the parse and the build is handed to the scheduler
        Cooperative, // the scheduler refused or dropped this request's item: the owner finishes the request in turns
    };
    PreparationSlice preparationSlice = PreparationSlice::Owner;
    std::vector<RichText::Detail::DisclosureOverride> disclosureStates{0u};
    wil::com_ptr<ID2D1SolidColorBrush> calloutAccent, propertiesInk;
    struct PreparedCallouts
    {
        static constexpr auto brushCount = std::tuple_size_v<RichText::Detail::CalloutPalette> * 2u;
        using PaletteColors              = std::array<D2D1_COLOR_F, brushCount>;
        std::array<wil::com_ptr<ID2D1SolidColorBrush>, brushCount> brushes;
        PaletteColors colors{};
        uint64_t resources{};
        static PaletteColors Colors(const ThemePalette& theme) noexcept
        {
            const auto greenTint = D2D1::ColorF(theme.dark ? 0x126841u : 0xCEF5DCu);
            const auto greenFill = BlendColor(theme.cardBackground, greenTint, theme.dark ? .37f : .62f);
            const auto greenInk  = D2D1::ColorF(theme.dark ? 0x86DBABu : 0x21633Fu);
            return {theme.infoFill, theme.infoText, theme.warningFill, theme.warningText, theme.errorFill, theme.errorText, greenFill, greenInk};
        }
        bool Matches(const ControlHost& host, const PaletteColors& requested) const noexcept
        {
            return resources == host.GetResourceGeneration() && std::ranges::equal(colors, requested, State::SameColor);
        }
    };
    std::unique_ptr<PreparedCallouts> callouts;
    wil::com_ptr<ID2D1SolidColorBrush> diagramLabelFill;
    D2D1_COLOR_F diagramLabelColor{}, diagramLabelInk{}, diagramLabelSurface{};
    uint64_t diagramLabelResources{}, diagramLabelBinding{};
    static bool SameColor(D2D1_COLOR_F a, D2D1_COLOR_F b) noexcept
    {
        return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
    }
    void PrepareCalloutPalette(ControlHost& host, const RichText::SemanticDocument& publishedCalloutDocument)
    {
        if (! publishedCalloutDocument.HasCallouts() || host.GetTheme().highContrast)
            return;
        const auto colors = PreparedCallouts::Colors(host.GetTheme());
        if (callouts && callouts->Matches(host, colors))
            return;
        if (! callouts)
            callouts = std::make_unique<PreparedCallouts>();
        for (std::size_t index = 0u; index < colors.size(); ++index)
        {
            auto* brush              = host.GetSolidBrush(colors[index]);
            callouts->brushes[index] = brush && SameColor(brush->GetColor(), colors[index]) ? brush : nullptr;
        }
        callouts->colors    = colors;
        callouts->resources = host.GetResourceGeneration();
    }
    D2D1_COLOR_F calloutAccentColor{}, propertiesInkColor{};
    uint64_t calloutAccentResources{}, calloutAccentBinding{}, propertiesInkResources{}, propertiesInkBinding{};
    // Whether the publication taskScanDocument holds a task element: every preparation turn asks, and the answer is a fact of
    // the immutable publication, so its elements are scanned once per publication, not once per turn (plan item W7.1).
    std::weak_ptr<const RichText::SemanticDocument> taskScanDocument;
    bool taskScanFound{};
    std::shared_ptr<const RichText::MarkdownSyntax> preparedRichSyntax;
    std::optional<RichText::SourceSnapshot> preparedRichSource;
    RichText::Detail::RichSourceInk sourceInk;
    std::uint64_t sourceInkPublishedRevision{};
    RichText::Detail::RichSourceGuides sourceGuides;
    RichText::LayoutOptions sourceGuideOptions;
    std::shared_ptr<const RichText::CodeTokenizer> codeTokenizer;
    std::shared_ptr<const std::function<void(std::wstring_view)>> onCodeCopyRequested;
    std::shared_ptr<const std::function<void(const RichTextSourceMove&, std::wstring_view)>> onSourceDragRequested;
    std::shared_ptr<const std::function<std::optional<std::wstring>(std::wstring_view)>> htmlPasteConverter;
    std::shared_ptr<const std::function<std::optional<std::wstring>(std::span<const std::byte>, bool)>> bitmapPasteHandler;
    std::wstring codeCopyAccessibleName;
    bool nativeCodeCopy{};
    std::uint64_t codeCopyRevision{};
    size_t hoveredCode = RichText::MarkdownNoNode;
    struct CodeCopyFeedback
    {
        size_t element{};
        uint64_t started{};
        float progress{};
    };
    std::optional<CodeCopyFeedback> codeCopyFeedback;
    bool HasCodeCopy() const noexcept
    {
        return nativeCodeCopy || onCodeCopyRequested;
    }
    struct CodeInkPreparationState
    {
        std::shared_ptr<const RichText::SemanticDocument> document;
        std::vector<RichText::TextInkRange> ranges, staged;
        std::unique_ptr<std::vector<size_t>> elements;
        size_t cursor{};
        std::uint64_t generation{};
        std::uint64_t publishedGeneration{};
        float top{}, bottom{};
        bool complete{}, callbackActive{};

        void Clear() noexcept
        {
            document.reset();
            ranges.clear();
            staged.clear();
            elements.reset();
            cursor              = 0u;
            generation          = 0u;
            publishedGeneration = 0u;
            top                 = 0.0f;
            bottom              = 0.0f;
            complete            = false;
        }
        void ClearStaged() noexcept
        {
            document.reset();
            staged.clear();
            complete = false;
        }
    } codeInkState;
    struct SourceEditingSession
    {
        RichText::MarkdownSourceRegion region;
        RichText::SourceSnapshot snapshot;
    };
    std::optional<SourceEditingSession> sourceEditing;
    uint64_t nextSourceEditingSession = 1u;
    struct PreparationRejection
    {
        RichText::SourceSnapshot source;
        std::optional<RichText::MarkdownProfile> profile;
        std::optional<RichText::MarkdownSourceRegion> region;
        RichText::ViewMode mode{};
        float width{}, dpi{};
        uint64_t typography{}, resources{}, binding{}, appearance{};
        bool rtl{};
    };
    struct NativeGeometryRejection
    {
        std::shared_ptr<const RichText::SemanticDocument> document;
        float width{}, dpi{};
        uint64_t typography{}, resources{}, binding{}, appearance{};
        bool rtl{};
    };
    struct NativeObjectRejections
    {
        NativeObjectRejections() : objects(0u)
        {
        }
        std::shared_ptr<const RichText::MarkdownSyntax> syntax;
        RichText::SourceSnapshot source;
        std::vector<RichText::Detail::NativeSourceFallback> objects;
        float width{}, dpi{};
        uint64_t typography{}, resources{}, binding{}, appearance{};
        bool rtl{};
        bool Matches(const std::shared_ptr<const RichText::MarkdownSyntax>& value,
                     float nextWidth,
                     float nextDpi,
                     bool nextRtl,
                     uint64_t nextTypography,
                     uint64_t nextResources,
                     uint64_t nextBinding,
                     uint64_t nextAppearance) const noexcept
        {
            return (! value || syntax == value) && width == nextWidth && dpi == nextDpi && rtl == nextRtl && typography == nextTypography &&
                   resources == nextResources && binding == nextBinding && appearance == nextAppearance;
        }
    };
    struct MarkdownCapacityRejection
    {
        RichText::SourceSnapshot source;
        uint64_t revision{};
        RichText::MarkdownProfile profile{};
    };
    struct PreparationRejections
    {
        std::optional<PreparationRejection> preparation;
        std::shared_ptr<const RichText::MarkdownSyntax> semantic;
        std::optional<NativeGeometryRejection> nativeGeometry;
        std::optional<NativeObjectRejections> nativeObjects;
        std::optional<MarkdownCapacityRejection> markdownCapacity;

        void ResetForDocumentChange() noexcept
        {
            preparation.reset();
            semantic.reset();
            nativeGeometry.reset();
            nativeObjects.reset();
            markdownCapacity.reset();
        }
        void ResetForLayoutChange() noexcept
        {
            nativeGeometry.reset();
        }
        void ResetForProfileOrExtensionChange() noexcept
        {
            ResetForDocumentChange();
        }
    } rejections;
    bool RejectsPreparation(float width, float dpi, bool rtl, uint64_t typography, uint64_t resources) const noexcept
    {
        return rejections.preparation && markdownRendering && rejections.preparation->source.IsSameRevision(document.Snapshot()) &&
               rejections.preparation->profile == markdownProfile && rejections.preparation->mode == mode && rejections.preparation->width == width &&
               rejections.preparation->dpi == dpi && rejections.preparation->rtl == rtl && rejections.preparation->typography == typography &&
               rejections.preparation->resources == resources && rejections.preparation->binding == bindingRevision &&
               rejections.preparation->appearance == appearanceRevision &&
               rejections.preparation->region == (sourceEditing ? std::optional(sourceEditing->region) : std::nullopt);
    }
    bool RejectsNativeGeometry(const std::shared_ptr<const RichText::SemanticDocument>& value,
                               float width,
                               float dpi,
                               bool rtl,
                               uint64_t typography,
                               uint64_t resources) const noexcept
    {
        return rejections.nativeGeometry && rejections.nativeGeometry->document == value && rejections.nativeGeometry->width == width &&
               rejections.nativeGeometry->dpi == dpi && rejections.nativeGeometry->rtl == rtl && rejections.nativeGeometry->typography == typography &&
               rejections.nativeGeometry->resources == resources && rejections.nativeGeometry->binding == bindingRevision &&
               rejections.nativeGeometry->appearance == appearanceRevision;
    }
    bool HasCurrentMarkdownCapacityRejection() const noexcept
    {
        return rejections.markdownCapacity && markdownProfile && rejections.markdownCapacity->revision == document.Revision() &&
               rejections.markdownCapacity->profile == *markdownProfile && rejections.markdownCapacity->source.IsSameRevision(document.Snapshot());
    }
    std::shared_ptr<RichText::Detail::AccessibilityEpoch> accessibilityEpoch;
    bool markdownRendering  = false;
    size_t semanticAdvances = 0, lastAdvanceSemanticWork = 0;
    std::optional<RichText::MarkdownProfile> markdownProfile;
    std::optional<RichText::MarkdownExtensions> markdownExtensions;
    uint64_t markdownRequestRevision = 0;
    bool markdownRequestActive       = false;
    size_t markdownAdvances = 0, lastAdvanceMarkdownWork = 0;
    RichText::ViewMode mode = RichText::ViewMode::Rich;
    std::shared_ptr<const std::function<void()>> onTextChanged;
    std::shared_ptr<const std::function<void()>> onSelectionChanged;
    std::shared_ptr<const std::function<void(float)>> onScrollChanged;
    float publishedScrollDip = 0.0f;
    std::shared_ptr<const std::function<void(float)>> onHorizontalScrollChanged;
    float horizontalScrollDip{}, publishedHorizontalScrollDip{};
    RichText::Selection publishedSelection{};
    std::optional<RichTextTableCellRange> publishedTableSelection;
    bool publishedSelectionGesture      = false;
    uint64_t publishedSelectionRevision = 0u;
    uint64_t publishedSelectionBinding  = 0u;
    uint64_t typographyRevision         = 0;
    uint64_t appearanceRevision         = 0;
    uint64_t bindingRevision            = 0;
    uint64_t fileDropEpoch              = 0;
    uint64_t sourceMoveEpoch            = 0;
    uint64_t resourceGeneration         = 0;
    struct LayoutKey
    {
        uint64_t revision{}, binding{}, typography{}, resources{};
        IDWriteFactory* factory{}; // Identity only; staged layouts retain the factory through WIL.
        float width{};
        RichText::ViewMode mode                 = RichText::ViewMode::Rich;
        bool operator==(const LayoutKey&) const = default;
    };
    LayoutKey requestKey;
    bool requestActive         = false;
    size_t preparationAdvances = 0, cancelledPreparations = 0, lastAdvanceLayouts = 0, lastAdvanceBlockSteps = 0;
    size_t lastAdvanceUploadBytes{};
    size_t lastAdvanceImageWork{};
    float layoutWidth = 0;
    float scrollDip   = 0;
    // The wheel's spring along the vertical offset (W5.7, "Scrolling feel"); verticalDrawn is the offset it last wrote.
    // Allocated on the first wheel notch, as in every scroller: an editor never scrolled by the wheel holds none.
    Detail::ScrollFeelPtr scrollFeel;
    // The ink the last Paint drew for the caret, or would draw while it is hidden (control coordinates); unknown until a Paint
    // computes it and after one that does not (W4.7).
    D2D1_RECT_F caretInkDip{};
    bool caretInkKnown = false;
    bool revealCaret   = true;
    struct ViewportAnchor
    {
        RichText::SourceSnapshot source;
        size_t position{};
        float viewportY{};
        uint64_t binding{};
    };
    std::optional<ViewportAnchor> viewportAnchor;
    void CaptureViewportAnchor(uint64_t revision)
    {
        if (! layout.Ready() || layout.Revision() != revision || revealCaret || viewportAnchor || scrollDip <= 0.0f)
            return;
        RichText::Detail::SourceCaretHit hit{};
        RichText::CaretGeometry caret{};
        if (layout.TryHitTestSource(0.f, scrollDip, hit) == S_OK && layout.TrySourceCaret(hit.position, hit.site, caret) == S_OK)
            viewportAnchor.emplace(ViewportAnchor{document.Snapshot(), hit.position, caret.y - scrollDip, bindingRevision});
    }
    // A partial (viewport-first, W7.3) v0 publication being shown: only Paint reads it, at this scroll offset, while the
    // layout is not current for anything else.
    struct PartialView
    {
        uint64_t revision{}, binding{}, typography{}, resources{};
        float width{}, scrollDip{};
    };
    std::optional<PartialView> partialView;
    bool readOnly                             = false;
    RichTextTaskTogglePolicy taskTogglePolicy = RichTextTaskTogglePolicy::EditableOnly;
    bool suppressTaskSpace                    = false;
    struct SelectionDragGesture
    {
        std::shared_ptr<const RichText::MarkdownCommandPlan> taskPressPlan;
        D2D1_RECT_F taskPressRect{};
        std::size_t tableAnchorNode = RichText::MarkdownNoNode;
        std::uint64_t revision{};
    };
    struct SourceMovePressGesture
    {
        D2D1_POINT_2F origin{};
        RichText::Selection selection{};
        uint64_t revision = 0u, selectionEpoch = 0u, binding = 0u;
    };
    struct MiddleAutoScrollGesture
    {
        D2D1_POINT_2F origin{}, point{};
        std::optional<uint64_t> lastTickMs;
    };
    struct ScrollbarDragGesture
    {
        float dragY = 0.0f, dragOffset = 0.0f;
    };
    struct CodeCopyPressGesture
    {
        std::shared_ptr<const RichText::SemanticDocument> document;
        size_t element = RichText::MarkdownNoNode;
        D2D1_RECT_F rect{};
    };
    using PointerGesture =
        std::variant<std::monostate, SelectionDragGesture, SourceMovePressGesture, MiddleAutoScrollGesture, ScrollbarDragGesture, CodeCopyPressGesture>;
    PointerGesture pointerGesture;
    [[nodiscard]] bool IsPointerDragActive() const noexcept
    {
        return std::holds_alternative<SelectionDragGesture>(pointerGesture) || std::holds_alternative<SourceMovePressGesture>(pointerGesture) ||
               std::holds_alternative<CodeCopyPressGesture>(pointerGesture);
    }
    [[nodiscard]] bool IsMiddleAutoScrolling() const noexcept
    {
        return std::holds_alternative<MiddleAutoScrollGesture>(pointerGesture);
    }
    [[nodiscard]] bool IsScrollbarDragging() const noexcept
    {
        return std::holds_alternative<ScrollbarDragGesture>(pointerGesture);
    }
    void CancelPointerGesture() noexcept
    {
        pointerGesture.emplace<std::monostate>();
    }
    void ClearTaskPress() noexcept
    {
        if (auto* selection = std::get_if<SelectionDragGesture>(&pointerGesture))
            selection->taskPressPlan.reset();
    }
    void ClearCodeCopyInteraction() noexcept
    {
        hoveredCode = RichText::MarkdownNoNode;
        codeCopyFeedback.reset();
        if (auto* codeCopy = std::get_if<CodeCopyPressGesture>(&pointerGesture))
            codeCopy->document.reset();
    }
    wchar_t pendingLeadSurrogate = 0;
    // Text-input copy (W7.4): at most one contiguous copy of one source revision, for text-input readers that need
    // contiguous text (a TSF lock, IMM, a public snapshot). It is keyed by textInputSource's identity, so a copy of an older
    // revision is never read as the current text; it is updated by the changed range only while nothing else holds it
    // (MutableSharedText's sole-owner rule), and released on focus loss and destruction.
    std::optional<RichText::SourceSnapshot> textInputSource;
    SharedText textInputText;
    std::optional<float> preferredCaretX;
    // Native visual affinity only. Several padded cells share a real source ACP;
    // this identity never enters Document selection, TSF text or undo records.
    size_t sourceCaretSite = RichText::MarkdownNoNode;
    struct TableSelection
    {
        std::shared_ptr<const RichText::SemanticDocument> document;
        RichTextTableCellRange range;
        std::size_t anchorNode{}, activeNode{};
        std::uint64_t selectionEpoch{};
    };
    std::optional<TableSelection> tableSelection;
    // Soft-wrap visual affinity of the caret in the ordinary layout. Like
    // sourceCaretSite it never enters Document selection, TSF text or undo
    // records. A command or hit chooses it before changing the selection;
    // SelectionChanged binds that choice to the new selection epoch, and it
    // holds only while that epoch, the source revision and the binding are
    // current, so any later selection change or edit returns to Downstream.
    struct CaretIdentity
    {
        uint64_t revision{}, selectionEpoch{}, binding{};
        size_t caret{};
        bool operator==(const CaretIdentity&) const noexcept = default;
    };
    std::optional<CaretIdentity> upstreamCaret, pendingUpstreamCaret, visualKeyboardSelection;
    RichText::CaretAffinity CaretAffinityAt(size_t source, uint64_t selectionEpoch) const noexcept
    {
        return upstreamCaret && *upstreamCaret == CaretIdentity{document.Revision(), selectionEpoch, bindingRevision, source}
                   ? RichText::CaretAffinity::Upstream
                   : RichText::CaretAffinity::Downstream;
    }
    // Called with the selection epoch before the one selection change it is for.
    void ChooseCaretAffinity(size_t source, RichText::CaretAffinity affinity, uint64_t selectionEpoch) noexcept
    {
        pendingUpstreamCaret.reset();
        if (affinity == RichText::CaretAffinity::Upstream)
            pendingUpstreamCaret = CaretIdentity{document.Revision(), selectionEpoch + 1u, bindingRevision, source};
    }
};
#pragma warning(pop)

RichTextEditor::RichTextEditor(std::wstring text) : _state(std::make_unique<State>(std::move(text)))
{
    _state->document.CountAsEditorSource(); // Work counters: copies of this document are the editor's own (rich.documentFlattens).
    SetFocusable(true);
    EnableContentPreparation();
    EnableVisualContentPreparation();
}
RichTextEditor::~RichTextEditor() noexcept
{
    RetireSemanticAccessibility();
}
void RichTextEditor::SetText(std::wstring text)
{
    if (TrySetText(text) != RichText::SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
}
RichText::SourceResult RichTextEditor::TrySetText(std::wstring_view text)
{
    const Failure::Scope failureScope;
    const auto result = _state->document.TryReset(text);
    if (result != RichText::SourceResult::Success)
        return result;
    ResetDocumentBinding();
    return RichText::SourceResult::Success;
}
bool RichTextEditor::ExchangeDocumentState(RichText::Document& document)
{
    const Failure::Scope failureScope;
    if (! Editable() || _state->document._transientEntry || document._transientEntry || MarkdownCommandInputBlocked(GetHost(), this))
        return false;
    auto& current = _state->document;
    using std::swap;
    swap(current._source, document._source);
    swap(current._selection, document._selection);
    swap(current._revision, document._revision);
    swap(current._selectionEpoch, document._selectionEpoch);
    current.CountAsEditorSource();
    const auto history = [&](auto& left, auto& right)
    {
        left.entries.swap(right.entries);
        swap(left.first, right.first);
        swap(left.count, right.count);
    };
    history(current._undo, document._undo);
    history(current._redo, document._redo);
    // Equal numeric revisions in different documents must never admit a late
    // native/semantic callback belonging to the preceding document binding.
    ++_state->bindingRevision;
    _state->autoFormatRun.reset();
    _state->smartTypingSite.reset();
    _state->markdown.Clear();
    _state->semantic.Clear();
    _state->rejections.ResetForDocumentChange();
    ResetDocumentBinding(); // The final notification may retire this control.
    return true;
}
void RichTextEditor::ResetDocumentBinding()
{
    _state->sourceInk.Clear();
    _state->sourceGuides.Clear();
    _state->codeInkState.Clear();
    _state->highlights.clear();
    _state->decorations.clear();
    _state->decorationStatus = RichTextDecorationStatus::None;
    _state->images.Cancel();
    _state->sourceEditing.reset();
    _state->rejections.ResetForDocumentChange();
    RetireSemanticAccessibility();
    _state->sourceCaretSite     = RichText::MarkdownNoNode;
    _state->scrollDip           = 0;
    _state->horizontalScrollDip = 0;
    // Commit before clearing the tooltip: embedded invalidation can call a
    // newer setter, whose state must win over this outer transition.
    auto* tooltipHost          = GetHost();
    const auto tooltipLifetime = GetLifetimeToken();
    const auto tooltipRevision = Revision();
    const auto tooltipBinding  = _state->bindingRevision;
    if (tooltipHost)
        tooltipHost->InvalidateRichTitleTooltip(this);
    if (tooltipLifetime.expired() || GetHost() != tooltipHost || Revision() != tooltipRevision || _state->bindingRevision != tooltipBinding)
        return;
    RetireLayout();
    if (tooltipLifetime.expired() || GetHost() != tooltipHost || Revision() != tooltipRevision || _state->bindingRevision != tooltipBinding)
        return;
    SelectionChanged();
}
std::wstring RichTextEditor::GetText() const
{
    return _state->document.Text();
}
RichText::SourceSnapshot RichTextEditor::Snapshot() const noexcept
{
    return _state->document.Snapshot();
}
bool RichTextEditor::SynchronizeReadOnlySourceSnapshot(const RichText::SourceSnapshot& source, RichText::Selection selection)
{
    if (! IsReadOnly() || GetViewMode() != RichText::ViewMode::Source)
        return false;

    const bool sourceChanged     = ! Snapshot().IsSameRevision(source);
    const auto previousSelection = GetSelection();
    if (! _state->document.AdoptReadOnlySourceSnapshot(source, selection))
        return false;
    if (! sourceChanged && previousSelection == selection)
        return true;

    if (sourceChanged)
    {
        _state->highlights.clear();
        _state->decorations.clear();
        _state->decorationStatus = RichTextDecorationStatus::None;
        _state->images.Cancel();
        _state->sourceEditing.reset();
        _state->rejections.ResetForDocumentChange();
        RetireSemanticAccessibility();
        _state->sourceInk.Clear();
        _state->hoveredLink.reset();
        _state->caretLink.reset();
        _state->ClearTaskPress();
        _state->ClearCodeCopyInteraction();
        ++_state->fileDropEpoch;
        if (_state->layout.HasPendingPreparation())
            ++_state->cancelledPreparations;
        _state->layout.Invalidate();
        _state->markdown.Cancel();
        _state->semantic.Cancel();
        _state->markdownRequestActive = false;
        _state->requestActive         = false;
        _state->preparationSlice      = State::PreparationSlice::Owner; // W10.2: the new snapshot begins a new request
        RequestContentPreparation(false);
    }
    _state->sourceCaretSite = RichText::MarkdownNoNode;
    // Match SetText/SetSelection notification ordering, including TSF synchronization and UIA publication.
    // Keep this as the final operation because owner callbacks may re-enter or retire the control.
    SelectionChanged(true, false, true, false);
    return true;
}
HRESULT RichTextEditor::TryAdoptReadOnlyMarkdownSyntax(const RichText::SourceSnapshot& source,
                                                       const std::shared_ptr<const RichText::MarkdownSyntax>& syntax) noexcept
{
    if (! IsReadOnly() || GetViewMode() != RichText::ViewMode::Source || ! _state->markdownProfile || ! Snapshot().IsSameRevision(source))
        return S_FALSE;

    const auto previous = _state->markdown.Published();
    try
    {
        bool replaced = false;
        if (! _state->markdown.TryAdoptParsedSnapshot(source, Revision(), syntax, *_state->markdownProfile, _state->markdownExtensions, replaced))
        {
            if (! replaced)
                return S_FALSE;
            // W10.2: the adoption replaced a parser whose item runs now (it finishes alone) and was refused. The fresh parser
            // numbers its nodes afresh, so the disclosure states kept for the old numbering are dropped, as at a preparation
            // start that replaces the parser, and the request begins again here: the left item's completion wakes nothing.
            _state->disclosureStates.clear();
            _state->markdownRequestActive = false;
            _state->preparationSlice      = State::PreparationSlice::Owner;
            if (_state->mode == RichText::ViewMode::Source)
                RequestVisualContentPreparation(false);
            // Scheduling may re-enter or retire the owner. No member access follows.
            RequestContentPreparation();
            return S_FALSE;
        }
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    if (_state->markdown.Published() == previous)
        return S_OK;

    // Source geometry depends on the unchanged snapshot, not the parse owner.
    // Rebuild only its colored ink; preserve selection, scroll and caret state.
    _state->sourceInk.Clear();
    _state->markdownRequestActive = false;
    _state->semantic.Clear();
    _state->preparationSlice = State::PreparationSlice::Owner; // W10.2: the adopted syntax's build is a new request
    _state->rejections.ResetForDocumentChange();
    // Scheduling may re-enter or retire the owner. No member access follows.
    RequestContentPreparation();
    return S_OK;
}
void RichTextEditor::SetDocumentFilePath(std::wstring path)
{
    if (TrySetDocumentFilePath(path) != RichText::SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
}
RichText::SourceResult RichTextEditor::TrySetDocumentFilePath(std::wstring_view path)
{
    const Failure::Scope failureScope;
    std::wstring normalized(0u, L' ');
    const auto admission = RichText::Detail::TryNormalizeDocumentFilePath(path, normalized);
    if (admission != RichText::SourceResult::Success)
        return admission;
    if (normalized == _state->documentFilePath)
        return RichText::SourceResult::Success;
    _state->documentFilePath.swap(normalized);
    ++_state->imageLocationRevision;
    _state->images.Clear();
    RetireSemanticAccessibility();
    _state->rejections.ResetForLayoutChange();
    RetireLayout();
    // Metadata invalidation also changes the embedded transport revision.
    // Do not synchronize/cancel an active composition or edit source/history.
    RequestInvalidate();
    return RichText::SourceResult::Success;
}
std::wstring_view RichTextEditor::GetDocumentFilePath() const noexcept
{
    return _state->documentFilePath;
}
void RichTextEditor::SetRemoteImagesEnabled(bool enabled)
{
    if (_state->images.RemoteImagesEnabled() == enabled)
        return;
    _state->images.SetRemoteImagesEnabled(enabled);
    RetireSemanticAccessibility();
    _state->rejections.ResetForLayoutChange();
    RetireLayout();
    RequestInvalidate();
}
bool RichTextEditor::RemoteImagesEnabled() const noexcept
{
    return _state->images.RemoteImagesEnabled();
}
void RichTextEditor::SetDataImagesEnabled(bool enabled)
{
    if (_state->images.DataImagesEnabled() == enabled)
        return;
    _state->images.SetDataImagesEnabled(enabled);
    RetireSemanticAccessibility();
    _state->rejections.ResetForLayoutChange();
    RetireLayout();
    RequestInvalidate();
}
bool RichTextEditor::DataImagesEnabled() const noexcept
{
    return _state->images.DataImagesEnabled();
}
void RichTextEditor::SetSvgImagesEnabled(bool enabled)
{
    if (_state->images.SvgImagesEnabled() == enabled)
        return;
    _state->images.SetSvgImagesEnabled(enabled);
    RetireSemanticAccessibility();
    _state->rejections.ResetForLayoutChange();
    RetireLayout();
    RequestInvalidate();
}
bool RichTextEditor::SvgImagesEnabled() const noexcept
{
    return _state->images.SvgImagesEnabled();
}
void RichTextEditor::TakePendingImageRequests(std::vector<RichText::RichImageRequest>& requests)
{
    const auto* host    = GetHost();
    const auto document = host ? GetAcknowledgedSemanticDocument(*host) : nullptr;
    if (! GetHost() || ! IsVisible() || ! _state->markdownRendering || _state->mode != RichText::ViewMode::Rich || ! document ||
        ! _state->images.Current(document, _state->imageLocationRevision, _state->bindingRevision))
    {
        requests.clear();
        return;
    }
    _state->images.Take(requests);
}
bool RichTextEditor::CompleteImageRequest(const RichText::RichImageRequest& request, std::shared_ptr<const RichText::RichImage> image)
{
    const auto document  = GetSemanticDocument();
    const bool suspended = _state->images.CanCompleteSuspended(_state->imageLocationRevision, _state->bindingRevision);
    if (! GetHost() || ! IsVisible() || ! _state->markdownRendering || _state->mode != RichText::ViewMode::Rich ||
        (! suspended && (! document || ! _state->images.CurrentForCompletion(document, _state->imageLocationRevision, _state->bindingRevision))))
        return false;
    const auto viewport = TextViewport();
    const auto* host    = GetHost();
    if (_state->RejectsPreparation(
            std::max(1.0f, viewport.right - viewport.left), host->GetDpi(), IsRightToLeft(), host->GetTypographyRevision(), host->GetResourceGeneration()))
        return false;
    if (document && _state->RejectsNativeGeometry(document,
                                                  std::max(1.0f, viewport.right - viewport.left),
                                                  host->GetDpi(),
                                                  IsRightToLeft(),
                                                  host->GetTypographyRevision(),
                                                  host->GetResourceGeneration()))
        return false;
    const bool alreadyDirty = _state->images.HasUnpublished();
    if (! _state->images.Complete(request, std::move(image)))
        return false;
    if (! suspended && ! alreadyDirty && _state->images.HasUnpublished())
    {
        RetireSemanticAccessibility();
        _state->hoveredLink.reset();
        _state->caretLink.reset();
        if (_state->layout.HasPendingPreparation())
            ++_state->cancelledPreparations;
        _state->layout.Invalidate();
        _state->requestActive = false;
        RequestContentPreparation(false);
        RequestInvalidate(); // May retire this control; no member access follows.
    }
    return true;
}
bool RichTextEditor::ReplaceImageFrame(ControlHost& host,
                                       const std::shared_ptr<const RichText::SemanticDocument>& expected,
                                       const RichText::RichImageRequest& request,
                                       std::shared_ptr<const RichText::RichImage> image)
{
    const auto document = expected;
    if (! document || GetHost() != &host || ! IsVisible() || ! _state->markdownRendering || _state->mode != RichText::ViewMode::Rich ||
        GetAcknowledgedSemanticDocument(host) != document || ! _state->images.Current(document, _state->imageLocationRevision, _state->bindingRevision))
        return false;
    const auto lifetime = GetLifetimeToken();
    if (host.GetFocusControl() == this)
    {
        NativeTextInputState input{.text = std::wstring(0u, L' '), .compositionClauseBoundaries = std::vector<size_t>(0u)};
        const bool available = host.TryReadNativeTextInputState(this, input);
        if ((host.HasActiveNativeTextInputSession() && ! available) || (available && (input.compositionStartIndex || input.compositionEndIndex)))
            return false;
    }
    if (lifetime.expired() || GetHost() != &host || GetAcknowledgedSemanticDocument(host) != document ||
        ! _state->images.Current(document, _state->imageLocationRevision, _state->bindingRevision))
        return false;
    const bool alreadyDirty = _state->images.HasUnpublished();
    if (! _state->images.ReplaceFrame(request, image))
        return false;
    if (! alreadyDirty && _state->images.HasUnpublished())
    {
        RetireSemanticAccessibility();
        _state->hoveredLink.reset();
        _state->caretLink.reset();
        if (_state->layout.HasPendingPreparation())
            ++_state->cancelledPreparations;
        _state->layout.Invalidate();
        _state->requestActive = false;
        RequestContentPreparation(false);
        RequestInvalidate(); // May retire this control; no member access follows.
    }
    return true;
}
void RichTextEditor::ReloadImages()
{
    _state->images.Clear();
    RetireSemanticAccessibility();
    RetireLayout();
    RequestInvalidate();
}
RichText::RichImageResourceStatistics RichTextEditor::GetImageResourceStatistics() const noexcept
{
    return _state->images.Statistics();
}
bool RichTextEditor::CanPasteMarkdownFileReferences(RichText::Selection selection) const noexcept
{
    using namespace RichText;
    if (! Editable() || ! _state->markdownRendering || _state->mode != ViewMode::Rich || _state->sourceEditing)
        return false;
    const auto syntax = GetMarkdownSyntax();
    if (! syntax || syntax->SourceRegion())
        return false;
    const auto text = syntax->Source();
    for (const auto& token : syntax->Inlines())
        if (token.kind == MarkdownInlineKind::Code || token.kind == MarkdownInlineKind::Html || token.kind == MarkdownInlineKind::Image ||
            token.kind == MarkdownInlineKind::Link)
        {
            const bool overlaps = selection.Start() < token.source.last && selection.End() > token.source.first;
            const bool encloses = selection.Start() <= token.source.first && selection.End() >= token.source.last;
            if ((selection.Start() == selection.End() && selection.caret > token.source.first && selection.caret < token.source.last) ||
                (overlaps && ! encloses))
                return false;
        }
    for (std::size_t index = 1u; index < syntax->Nodes().size(); ++index)
    {
        const auto& node = syntax->Nodes()[index];
        const auto kind  = node.block.kind;
        bool literalNote{};
        if (kind == MarkdownBlockKind::FootnoteDefinition)
        {
            const auto note = std::ranges::find(syntax->Footnotes(), index, &MarkdownFootnote::definition);
            literalNote     = note == syntax->Footnotes().end() || ! note->ordinal;
        }
        if (kind != MarkdownBlockKind::FencedCode && kind != MarkdownBlockKind::IndentedCode && kind != MarkdownBlockKind::HtmlBlock &&
            kind != MarkdownBlockKind::FrontMatter && ! literalNote)
            continue;
        const auto range = node.block.source;
        if (selection.Start() != selection.End())
        {
            if (selection.Start() < range.last && selection.End() > range.first && ! (selection.Start() <= range.first && selection.End() >= range.last))
                return false;
        }
        else
        {
            const bool eofInside = range.last == text.size() && (kind == MarkdownBlockKind::HtmlBlock || literalNote || ! node.block.closed ||
                                                                 (! text.empty() && text.back() != L'\r' && text.back() != L'\n'));
            if (selection.caret >= range.first &&
                (selection.caret < range.last || (selection.caret == range.last && (eofInside || kind == MarkdownBlockKind::HtmlBlock || literalNote))))
                return false;
        }
    }
    return true;
}
bool RichTextEditor::TryPrepareClipboardPaste(const TextClipboardContent& content, std::wstring& replacement) const
{
    return TryPrepareClipboardPaste(content, replacement, nullptr);
}
bool RichTextEditor::TryPrepareClipboardPaste(const TextClipboardContent& content, std::wstring& replacement, bool* stale) const
{
    if (stale)
        *stale = false;
    const auto prepareFileReference = [&]() { return TryPrepareFileReferencesAt(content, GetSelection(), replacement); };
    if (! content.filePaths.empty())
        return prepareFileReference();
    const auto selection = GetSelection();
    if (Editable() && _state->markdownRendering && _state->mode == RichText::ViewMode::Rich && content.hasHtmlFragment &&
        content.htmlFragment.size() <= RichText::Document::MaximumUnits && RichText::IsValidUtf16(content.htmlFragment) && _state->htmlPasteConverter)
    {
        const auto converter = _state->htmlPasteConverter;
        const auto lifetime  = GetLifetimeToken();
        const auto revision  = Revision();
        const auto binding   = _state->bindingRevision;
        const auto host      = GetHost();
        const auto focus     = host ? host->GetFocusControl() : nullptr;
        try
        {
            auto converted = (*converter)(content.htmlFragment);
            if (lifetime.expired() || GetHost() != host || (host && host->GetFocusControl() != focus) || Revision() != revision ||
                _state->bindingRevision != binding || GetSelection() != selection || _state->htmlPasteConverter != converter || ! Editable() ||
                ! _state->markdownRendering || _state->mode != RichText::ViewMode::Rich)
            {
                if (stale)
                    *stale = true;
                return false;
            }
            if (converted && converted->size() <= RichText::Document::MaximumUnits && RichText::IsValidUtf16(*converted))
            {
                replacement.swap(*converted);
                return true;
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
    if (! Editable() || ! _state->appearance.pasteUrlOnSelection || ! _state->markdownRendering || _state->mode != RichText::ViewMode::Rich ||
        selection.Start() == selection.End())
        return prepareFileReference();
    const std::wstring_view url(content.text);
    const auto startsScheme = [&](std::wstring_view prefix) noexcept
    {
        if (url.size() <= prefix.size())
            return false;
        for (size_t index = 0u; index < prefix.size(); ++index)
        {
            auto character = url[index];
            if (character >= L'A' && character <= L'Z')
                character = static_cast<wchar_t>(character + (L'a' - L'A'));
            if (character != prefix[index])
                return false;
        }
        return true;
    };
    if (! (startsScheme(L"https://") || startsScheme(L"http://") || startsScheme(L"mailto:")))
        return prepareFileReference();
    const auto syntax = GetMarkdownSyntax();
    if (! syntax)
        return prepareFileReference();
    RichText::MarkdownCommandRequest request;
    request.command     = RichText::MarkdownCommand::SetLink;
    request.destination = url;
    std::optional<RichText::MarkdownCommandPlan> plan;
    if (RichText::TryBuildMarkdownCommand(Snapshot(), Revision(), syntax, selection, request, plan) != RichText::SourceResult::Success)
        return prepareFileReference();
    const auto edits = plan->Edits();
    if (! plan->IsApplicable() || edits.size() != 1u || edits[0].source.first != selection.Start() || edits[0].source.last != selection.End())
        return prepareFileReference();
    replacement = edits[0].replacement;
    return true;
}
bool RichTextEditor::TryPrepareFileReferencesAt(const TextClipboardContent& content,
                                                RichText::Selection selection,
                                                std::wstring& replacement,
                                                size_t targetSite) const
{
    if (! Editable())
        return false;
    if (content.filePaths.size() > TextClipboardContent::MaximumFiles)
        return false;
    std::size_t totalFileUnits{};
    for (const auto& file : content.filePaths)
    {
        if (file.empty() || ! RichText::IsValidUtf16(file) || file.find(L'\0') != file.npos || file.find_first_of(L"\"\r\n") != file.npos ||
            file.size() > TextClipboardContent::MaximumFileUnits)
            return false;
        if (file.size() > TextClipboardContent::MaximumTotalFileUnits - totalFileUnits)
            return false;
        totalFileUnits += file.size();
    }
    const bool references = CanPasteMarkdownFileReferences(selection);
    const auto syntax     = GetMarkdownSyntax();
    std::wstring_view eol = L"\r\n";
    // The document's first line break, read in place from the parse (or from a copy of the text without one).
    const auto firstLineBreak = [&](const auto& source)
    {
        if (const auto at = source.find_first_of(L"\r\n"); at != source.npos)
            eol = source[at] == L'\n' ? L"\n" : at + 1u < source.size() && source[at + 1u] == L'\n' ? L"\r\n" : L"\r";
    };
    if (syntax)
        firstLineBreak(syntax->Source());
    else
        firstLineBreak(std::wstring_view(Snapshot().Text()));
    std::optional<RichText::Detail::FileReferenceContext> context;
    if (content.filePaths.size() > 1u && syntax && ! syntax->SourceRegion() && _state->markdownRendering && _state->mode == RichText::ViewMode::Rich &&
        ! _state->sourceEditing)
    {
        auto* host           = GetHost();
        const auto* geometry = _state->layout.SemanticGeometry();
        const auto site      = targetSite == RichText::MarkdownNoNode ? _state->sourceCaretSite : targetSite;
        if ((targetSite != RichText::MarkdownNoNode || selection == GetSelection()) && selection.Start() == selection.End() && host && LayoutIsCurrent(*host) &&
            geometry && geometry->IsCellSourceSite(selection.caret, site))
        {
            context.emplace();
            context->table = true;
        }
        else
            context = RichText::Detail::FileReferenceInsertionContext(Snapshot(), Revision(), syntax, selection);
        if (! context)
            return false;
    }
    std::wstring referenceSeparator(0u, L' '), literalSeparator(0u, L' ');
    const bool inlineOpaque = context && ! references && syntax &&
                              std::ranges::any_of(syntax->Inlines(),
                                                  [&](const auto& token)
    {
        const bool opaque = token.kind == RichText::MarkdownInlineKind::Code || token.kind == RichText::MarkdownInlineKind::Html ||
                            token.kind == RichText::MarkdownInlineKind::Image || token.kind == RichText::MarkdownInlineKind::Link;
        return opaque && ((selection.Start() < token.source.last && selection.End() > token.source.first) ||
                          (selection.Start() == selection.End() && selection.caret > token.source.first && selection.caret < token.source.last));
    });
    if (context && (context->table || inlineOpaque))
        referenceSeparator = literalSeparator = L" ";
    else
    {
        literalSeparator.append(eol);
        if (context)
            literalSeparator.append(context->continuation);
        referenceSeparator = literalSeparator;
        referenceSeparator.append(literalSeparator);
    }
    std::wstring staged(0u, L' ');
    if (content.filePaths.empty())
    {
        if (! references)
            return false;
        const auto markdown = RichText::Detail::BuildMarkdownFileReference(_state->documentFilePath, content.text);
        if (! markdown)
            return false;
        staged.assign(*markdown);
    }
    else
    {
        bool allReferences = references;
        for (const auto& file : content.filePaths)
        {
            const auto markdown = allReferences ? RichText::Detail::BuildMarkdownFileReference(_state->documentFilePath, file) : std::nullopt;
            if (! markdown)
            {
                allReferences = false;
                break;
            }
            const auto separator = staged.empty() ? 0u : referenceSeparator.size();
            if (separator > RichText::Document::MaximumUnits - staged.size() || markdown->size() > RichText::Document::MaximumUnits - staged.size() - separator)
                return false;
            if (separator)
                staged.append(referenceSeparator);
            staged.append(*markdown);
        }
        if (! allReferences)
        {
            // A raw/code context or unrepresentable file path keeps every
            // original spelling as quoted source; never drop an unsupported tail.
            staged.clear();
            for (const auto& file : content.filePaths)
            {
                if (! references && context && context->table && file.find(L'|') != std::wstring::npos)
                    return false;
                const auto literal   = references ? RichText::Detail::EscapeFileReferenceLiteral(file) : std::wstring(file);
                const auto separator = staged.empty() ? 0u : literalSeparator.size();
                if (separator + 2u > RichText::Document::MaximumUnits - staged.size() ||
                    literal.size() > RichText::Document::MaximumUnits - staged.size() - separator - 2u)
                    return false;
                if (! staged.empty())
                    staged.append(literalSeparator);
                staged.push_back(L'"');
                staged.append(literal);
                staged.push_back(L'"');
                if (staged.size() > RichText::Document::MaximumUnits)
                    return false;
            }
        }
    }
    replacement.swap(staged);
    return true;
}
bool RichTextEditor::ApplyClipboardBitmapPaste(const TextClipboardContent& content)
{
    auto* host           = GetHost();
    const auto selection = GetSelection();
    const auto handler   = _state->bitmapPasteHandler;
    if (! host || host->GetFocusControl() != this || ! handler || content.bitmapDib.empty() || ! CanPasteMarkdownFileReferences(selection) ||
        MarkdownCommandInputBlocked(host, this))
        return false;
    TextClipboardContent validated;
    if (DecodeClipboardBitmap(content.bitmapDib, content.bitmapV5, validated) != S_OK)
        return false;
    const auto lifetime = GetLifetimeToken();
    const auto revision = Revision(), binding = _state->bindingRevision, location = _state->imageLocationRevision;
    const auto selectionEpoch = _state->document._selectionEpoch, interaction = host->GetInteractionRevision();
    const auto invoke = [&]() -> std::optional<std::wstring>
    {
        try
        {
            return (*handler)(validated.bitmapDib, validated.bitmapV5);
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
        catch (const std::exception&)
        {
            Failure::FailUnexpected();
        }
    };
    const auto path = invoke();
    if (lifetime.expired() || GetHost() != host || host->GetFocusControl() != this || Revision() != revision || _state->bindingRevision != binding ||
        _state->imageLocationRevision != location || _state->document._selectionEpoch != selectionEpoch || host->GetInteractionRevision() != interaction ||
        GetSelection() != selection || _state->bitmapPasteHandler != handler || ! path || ! CanPasteMarkdownFileReferences(selection) ||
        MarkdownCommandInputBlocked(host, this))
        return false;
    const auto reference = RichText::Detail::BuildMarkdownFileReference(_state->documentFilePath, *path);
    if (! reference || ! reference->starts_with(L"!["))
        return false;
    TextClipboardContent file;
    file.filePaths.emplace_back(*path);
    return ApplyClipboardFilePaste(file);
}
bool RichTextEditor::ApplyClipboardFilePaste(const TextClipboardContent& content)
{
    if (content.filePaths.empty())
        return false;
    std::wstring replacement(0u, L' ');
    if (! TryPrepareClipboardPaste(content, replacement))
        return false;
    const auto selection = GetSelection();
    if (_state->sourceCaretSite != RichText::MarkdownNoNode && (! GetHost() || ! LayoutIsCurrent(*GetHost())))
        return false; // Never discard a pending source site's identity.
    if (selection.Start() == selection.End())
        if (auto* host = GetHost(); host && LayoutIsCurrent(*host))
            if (const auto* geometry = _state->layout.SemanticGeometry(); geometry && geometry->IsCellSourceSite(selection.caret, _state->sourceCaretSite))
            {
                RichText::MarkdownCommandRequest request;
                request.command    = RichText::MarkdownCommand::SetTableCell;
                request.targetCell = geometry->SourceSyntaxNode(selection.caret, _state->sourceCaretSite);
                request.text       = replacement;
                return ExecuteMarkdownCommand(request) == RichText::MarkdownCommandStatus::Changed;
            }
    return ReplaceSelection(std::move(replacement));
}
std::optional<RichTextEditor::FileDropPosition> RichTextEditor::FileDropCaret(const ControlHost& host, D2D1_POINT_2F point) const
{
    if (GetHost() != &host || ! Editable() || ! LayoutIsCurrent(host) ||
        (_state->markdownRendering && _state->mode == RichText::ViewMode::Rich && ! GetMarkdownSyntax()) || ! std::isfinite(point.x) ||
        ! std::isfinite(point.y))
        return std::nullopt;
    const auto viewport = TextViewport();
    if (point.x < viewport.left || point.x >= viewport.right || point.y < viewport.top || point.y >= viewport.bottom)
        return std::nullopt;
    const auto x = point.x - viewport.left - HorizontalTranslation(), y = point.y - viewport.top + _state->scrollDip;
    RichText::Detail::SourceCaretHit hit{};
    if (FAILED(_state->layout.TryHitTestSource(x, y, hit)))
        return std::nullopt;
    if (const auto* geometry = _state->layout.SemanticGeometry())
    {
        const auto syntax = GetMarkdownSyntax();
        if (! syntax)
            return std::nullopt;
        const auto& document = geometry->Document();
        RichText::Hit visual{};
        if (FAILED(geometry->TryHitTest(x, y, visual)))
            return std::nullopt;
        if (visual.inside)
        {
            const auto position = visual.trailing && visual.position ? visual.position - 1u : visual.position;
            const auto spans    = document.Map().Spans();
            const auto span =
                std::upper_bound(spans.begin(), spans.end(), position, [](size_t offset, const auto& value) { return offset < value.display.last; });
            if (span != spans.end() && span->kind == RichText::DisplaySpanKind::Object && position >= span->display.first && position < span->display.last)
                return std::nullopt;
        }
    }
    const auto source = Snapshot();
    if (! source.IsBoundary(hit.position))
        return std::nullopt;
    // PreparedLayout::HitTest snaps to its retained Unicode grapheme stops;
    // semantic mapping additionally snaps atomic source spans. Explicit caret
    // sites are parser-owned line/cell boundaries, never interior scalar ACPs.
    return FileDropPosition{hit.position, hit.site};
}
uint64_t RichTextEditor::FileDropEpoch() const noexcept
{
    return _state->fileDropEpoch;
}
std::optional<size_t> RichTextEditor::HitTestSourceDropPoint(const ControlHost& host, D2D1_POINT_2F point) const noexcept
try
{
    const auto hit = FileDropCaret(host, point);
    return hit ? std::optional(hit->caret) : std::nullopt;
}
catch (const std::exception&)
{
    Failure::FailUnexpected();
}
bool RichTextEditor::CommitFileDrop(FileDropPosition position, const TextClipboardContent& content)
{
    if (content.filePaths.empty())
        return false;
    for (const auto& path : content.filePaths)
        if (path.find_first_of(L"\"\r\n") != std::wstring::npos)
            return false;
    const auto source = Snapshot();
    const auto caret  = position.caret;
    if (! source.IsBoundary(caret))
        return false;
    std::wstring replacement(0u, L' ');
    if (! TryPrepareFileReferencesAt(content, {caret, caret}, replacement, position.site) || replacement.empty())
        return false;
    if (auto* host = GetHost(); host && LayoutIsCurrent(*host))
        if (const auto* geometry = _state->layout.SemanticGeometry(); geometry && geometry->IsCellSourceSite(caret, position.site))
        {
            RichText::MarkdownCommandRequest request;
            request.command     = RichText::MarkdownCommand::SetTableCell;
            request.targetCell  = geometry->SourceSyntaxNode(caret, position.site);
            request.text        = replacement;
            const auto revision = Revision();
            std::optional<RichText::MarkdownCommandPlan> planned;
            if (RichText::TryBuildMarkdownCommand(source, revision, GetMarkdownSyntax(), {caret, caret}, request, planned) != RichText::SourceResult::Success)
                return false;
            const auto& plan = planned.value();
            if (! plan.IsApplicable())
                return false;
            std::vector<RichText::SourceEdit> edits(0u);
            edits.reserve(plan.Edits().size());
            for (const auto& edit : plan.Edits())
                edits.push_back({edit.source, edit.replacement});
            return ApplySourceEdits(source, revision, edits, plan.After());
        }
    const RichText::SourceEdit edit{{caret, caret}, replacement};
    const auto after = caret + replacement.size();
    return ApplySourceEdits(source, Revision(), std::span(&edit, 1u), {after, after});
}
uint64_t RichTextEditor::Revision() const noexcept
{
    return _state->document.Revision();
}
void RichTextEditor::SetSelection(RichText::Selection selection)
{
    if (TrySetSelection(selection) != RichText::SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
}
RichText::SourceResult RichTextEditor::TrySetSelection(RichText::Selection selection)
{
    const Failure::Scope failureScope;
    const auto result = _state->document.TrySetSelection(selection);
    if (result != RichText::SourceResult::Success)
        return result;
    ClearTableCellRange();
    _state->sourceCaretSite = RichText::MarkdownNoNode;
    _state->pendingUpstreamCaret.reset(); // A programmatic caret is Downstream.
    SelectionChanged();
    return RichText::SourceResult::Success;
}
RichText::Selection RichTextEditor::GetSelection() const noexcept
{
    return _state->document.GetSelection();
}
std::optional<RichTextTableCellRange> RichTextEditor::GetTableCellRange() const noexcept
{
    const auto& selection = _state->tableSelection;
    if (! selection || ! Editable() || _state->mode != RichText::ViewMode::Rich || _state->sourceEditing ||
        selection->selectionEpoch != _state->document._selectionEpoch || GetSemanticDocument() != selection->document)
        return std::nullopt;
    return selection->range;
}
bool RichTextEditor::ClearTableCellRange() noexcept
{
    if (! _state->tableSelection)
        return false;
    _state->tableSelection.reset();
    _state->overlaySelectionDirty = true;
    return true;
}
std::optional<RichText::SourceLocation> RichTextEditor::GetSourceCaretLocation() const noexcept
{
    return Snapshot().LocationAt(GetSelection().caret);
}
void RichTextEditor::SetViewMode(RichText::ViewMode mode)
{
    if (TrySetViewMode(mode) != RichText::SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
}
RichText::SourceResult RichTextEditor::TrySetViewMode(RichText::ViewMode mode)
{
    const Failure::Scope failureScope;
    if (mode != RichText::ViewMode::Source && mode != RichText::ViewMode::Rich)
        return RichText::SourceResult::InvalidSource;
    if (_state->mode == mode)
        return RichText::SourceResult::Success;
    ClearTableCellRange();
    _state->autoFormatRun.reset();
    _state->smartTypingSite.reset();
    RetireSemanticAccessibility();
    _state->mode = mode;
    _state->images.Cancel();
    _state->sourceEditing.reset();
    _state->sourceCaretSite    = RichText::MarkdownNoNode;
    auto* tooltipHost          = GetHost();
    const auto tooltipLifetime = GetLifetimeToken();
    const auto tooltipRevision = Revision();
    const auto tooltipBinding  = _state->bindingRevision;
    if (tooltipHost)
        tooltipHost->InvalidateRichTitleTooltip(this);
    if (tooltipLifetime.expired() || GetHost() != tooltipHost || Revision() != tooltipRevision || _state->bindingRevision != tooltipBinding ||
        _state->mode != mode)
        return RichText::SourceResult::Success;
    RetireLayout();
    SelectionChanged();
    return RichText::SourceResult::Success;
}
RichText::ViewMode RichTextEditor::GetViewMode() const noexcept
{
    return _state->mode;
}
void RichTextEditor::SetAppearance(const RichTextEditorAppearance& appearance)
{
    if (TrySetAppearance(appearance) != RichText::SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
}
RichText::SourceResult RichTextEditor::TrySetAppearance(const RichTextEditorAppearance& appearance)
{
    const Failure::Scope failureScope;
    if (! std::isfinite(appearance.zoom) || appearance.zoom < .25f || appearance.zoom > 4.0f || ! std::isfinite(appearance.tabStopDip) ||
        appearance.tabStopDip < 0.0f || appearance.tabStopDip > 4096.0f || (appearance.tabStopDip > 0.0f && appearance.tabStopDip < 1.0f))
        return RichText::SourceResult::InvalidSource;
    const auto validFont = [](std::wstring_view value) noexcept
    { return value.size() <= 255u && value.find(L'\0') == value.npos && RichText::IsValidUtf16(value); };
    const auto validSize    = [](float value) noexcept { return std::isfinite(value) && (value == 0.0f || (value >= 1.0f && value <= 512.0f)); };
    const auto validHeight  = [](float value) noexcept { return std::isfinite(value) && (value == 0.0f || (value >= 1.0f && value <= 4.0f)); };
    const auto validSpacing = [](const std::optional<float>& value, float maximum) noexcept
    { return ! value || (std::isfinite(value.value()) && value.value() >= 0.0f && value.value() <= maximum); };
    // The heading is immutable: one that is already published, as every zoom step passes it, was checked when it arrived.
    const auto validReferences = [&](const RichText::PaperHeading& heading) noexcept
    {
        if (appearance.paperHeading == _state->appearance.paperHeading || ! heading.references)
            return true;
        return std::ranges::all_of(*heading.references,
                                   [](const RichText::PaperReference& reference) noexcept
        {
            return RichText::IsValidUtf16(reference.key) && RichText::IsValidUtf16(reference.author) && RichText::IsValidUtf16(reference.year) &&
                   RichText::IsValidUtf16(reference.entry);
        }) && std::ranges::is_sorted(*heading.references, {}, &RichText::PaperReference::key);
    };
    if (! std::isfinite(appearance.diagramLabelWidthDip) || appearance.diagramLabelWidthDip < 0.f || appearance.diagramLabelWidthDip > 4096.f ||
        (appearance.diagramLabelWidthDip > 0.f && appearance.diagramLabelWidthDip < 1.f) || appearance.sourceTabSpaces > 16u ||
        ! std::isfinite(appearance.maximumTextWidthDip) || appearance.maximumTextWidthDip < 0.0f || appearance.maximumTextWidthDip > 1048576.0f ||
        ! std::isfinite(appearance.paddingDip) || (appearance.paddingDip != -1.0f && (appearance.paddingDip < 0.0f || appearance.paddingDip > 256.0f)) ||
        ! validSize(appearance.bodyFontSizeDip) || ! validSize(appearance.codeFontSizeDip) || ! std::isfinite(appearance.lineHeightMultiplier) ||
        (appearance.lineHeightMultiplier != 0.0f && (appearance.lineHeightMultiplier < 1.0f || appearance.lineHeightMultiplier > 4.0f)) ||
        ! std::isfinite(appearance.headingScaleStep) || appearance.headingScaleStep < 0.0f || appearance.headingScaleStep > 1.0f ||
        ! validFont(appearance.bodyFontFamily) || ! validFont(appearance.codeFontFamily) || ! validFont(appearance.mathFontFamily) ||
        ! validFont(appearance.headingFontFamily) || ! std::ranges::all_of(appearance.headingFontSizeDip, validSize) ||
        ! std::ranges::all_of(appearance.headingLineHeightMultiplier, validHeight) || ! validSpacing(appearance.paragraphSpacingAfterLines, 4.0f) ||
        ! validSpacing(appearance.listItemSpacingDip, 256.0f) || (appearance.semanticSpacing && ! appearance.semanticSpacing->IsValid()) ||
        (appearance.paper && ! appearance.paper->IsValid()) ||
        (appearance.paperHeading &&
         (! appearance.paper || appearance.paperHeading->title.size() > 4096u || appearance.paperHeading->authors.size() > 8192u ||
          appearance.paperHeading->authorDetails.size() > 8192u || appearance.paperHeading->runningTitle.size() > 255u ||
          ! RichText::IsValidUtf16(appearance.paperHeading->title) || ! RichText::IsValidUtf16(appearance.paperHeading->authors) ||
          ! RichText::IsValidUtf16(appearance.paperHeading->authorDetails) || ! RichText::IsValidUtf16(appearance.paperHeading->runningTitle) ||
          ! validFont(appearance.paperHeading->titleFontFamily) || ! validFont(appearance.paperHeading->runningFontFamily) ||
          (appearance.paperHeading->citationStyle != RichText::PaperCitationStyle::None &&
           appearance.paperHeading->citationStyle != RichText::PaperCitationStyle::Apa &&
           appearance.paperHeading->citationStyle != RichText::PaperCitationStyle::Ieee &&
           appearance.paperHeading->citationStyle != RichText::PaperCitationStyle::Vancouver) ||
          ! validReferences(*appearance.paperHeading))) ||
        (appearance.softBreakPolicy != RichText::SoftBreakPolicy::Space && appearance.softBreakPolicy != RichText::SoftBreakPolicy::LineBreak) ||
        (appearance.enterPolicy != RichText::MarkdownEnterPolicy::RawNewline && appearance.enterPolicy != RichText::MarkdownEnterPolicy::NewParagraph) ||
        (appearance.markdownPresentation != RichText::MarkdownPresentationStyle::Default &&
         appearance.markdownPresentation != RichText::MarkdownPresentationStyle::Subtle))
        return RichText::SourceResult::InvalidSource;
    if (_state->appearance == appearance)
        return RichText::SourceResult::Success;
    auto next            = appearance; // Stage all owned strings before publishing any option.
    const auto& previous = _state->appearance;
    const bool geometryChanged =
        previous.tableOverflow != next.tableOverflow || previous.autoParagraphDirection != next.autoParagraphDirection || previous.zoom != next.zoom ||
        previous.tabStopDip != next.tabStopDip || previous.sourceMonospace != next.sourceMonospace || previous.sourceWrap != next.sourceWrap ||
        previous.sourceLineNumbers != next.sourceLineNumbers || previous.sourceWhitespaceMarks != next.sourceWhitespaceMarks ||
        previous.showVerticalScrollbar != next.showVerticalScrollbar || previous.maximumTextWidthDip != next.maximumTextWidthDip ||
        previous.paddingDip != next.paddingDip || previous.bodyFontSizeDip != next.bodyFontSizeDip || previous.codeFontSizeDip != next.codeFontSizeDip ||
        previous.diagramLabelWidthDip != next.diagramLabelWidthDip ||

        previous.lineHeightMultiplier != next.lineHeightMultiplier || previous.headingScaleStep != next.headingScaleStep ||
        previous.bodyFontFamily != next.bodyFontFamily || previous.codeFontFamily != next.codeFontFamily || previous.mathFontFamily != next.mathFontFamily ||
        previous.headingFontFamily != next.headingFontFamily || previous.headingFontSizeDip != next.headingFontSizeDip ||
        previous.headingLineHeightMultiplier != next.headingLineHeightMultiplier || previous.paragraphSpacingAfterLines != next.paragraphSpacingAfterLines ||
        previous.listItemSpacingDip != next.listItemSpacingDip || previous.semanticSpacing != next.semanticSpacing ||
        previous.markdownPresentation != next.markdownPresentation || previous.strikeCompletedTasks != next.strikeCompletedTasks ||
        previous.paper != next.paper || previous.paperHeading != next.paperHeading;
    const bool sourceInkChanged      = previous.colorizeMarkdownSource != next.colorizeMarkdownSource;
    const bool semanticPolicyChanged = previous.softBreakPolicy != next.softBreakPolicy;
    const bool enterPolicyChanged    = previous.enterPolicy != next.enterPolicy;
    // Preserve the first visible source line through a view-only reflow. A
    // pending explicit caret reveal takes precedence, as does later scrolling.
    if ((geometryChanged || semanticPolicyChanged) && ! _state->revealCaret && ! _state->viewportAnchor)
        if (auto* host = GetHost(); host && LayoutIsCurrent(*host))
        {
            RichText::Detail::SourceCaretHit hit{};
            RichText::CaretGeometry caret{};
            if (_state->layout.TryHitTestSource(0.f, _state->scrollDip, hit) == S_OK && _state->layout.TrySourceCaret(hit.position, hit.site, caret) == S_OK)
                _state->viewportAnchor.emplace(State::ViewportAnchor{Snapshot(), hit.position, caret.y - _state->scrollDip, _state->bindingRevision});
        }
    // Staged strings publish without allocator-backed aggregate moves; Debug
    // STL proxies can allocate during those moves.
    auto& value                     = _state->appearance;
    value.markdownPresentation      = next.markdownPresentation;
    value.drawBorder                = next.drawBorder;
    value.drawFocusIndicator        = next.drawFocusIndicator;
    value.blendWithWindowBackground = next.blendWithWindowBackground;
    value.useAccentLinkColor        = next.useAccentLinkColor;
    value.colorizeMarkdownSource    = next.colorizeMarkdownSource;
    value.directSourceInkPreview    = next.directSourceInkPreview;
    value.showVerticalScrollbar     = next.showVerticalScrollbar;
    value.sourceMonospace           = next.sourceMonospace;
    value.tableOverflow             = next.tableOverflow;
    value.sourceWrap                = next.sourceWrap;
    value.sourceLineNumbers         = next.sourceLineNumbers;
    value.sourceWhitespaceMarks     = next.sourceWhitespaceMarks;
    value.autoParagraphDirection    = next.autoParagraphDirection;
    value.strikeCompletedTasks      = next.strikeCompletedTasks;
    value.pasteUrlOnSelection       = next.pasteUrlOnSelection;
    value.softBreakPolicy           = next.softBreakPolicy;
    value.enterPolicy               = next.enterPolicy;

    value.zoom                        = next.zoom;
    value.tabStopDip                  = next.tabStopDip;
    value.sourceTabSpaces             = next.sourceTabSpaces;
    value.sourceTabUsesTabs           = next.sourceTabUsesTabs;
    value.maximumTextWidthDip         = next.maximumTextWidthDip;
    value.paddingDip                  = next.paddingDip;
    value.bodyFontSizeDip             = next.bodyFontSizeDip;
    value.codeFontSizeDip             = next.codeFontSizeDip;
    value.diagramLabelWidthDip        = next.diagramLabelWidthDip;
    value.lineHeightMultiplier        = next.lineHeightMultiplier;
    value.headingScaleStep            = next.headingScaleStep;
    value.headingFontSizeDip          = next.headingFontSizeDip;
    value.headingLineHeightMultiplier = next.headingLineHeightMultiplier;
    value.paragraphSpacingAfterLines  = next.paragraphSpacingAfterLines;
    value.listItemSpacingDip          = next.listItemSpacingDip;
    value.semanticSpacing             = next.semanticSpacing;
    value.bodyFontFamily.swap(next.bodyFontFamily);
    value.codeFontFamily.swap(next.codeFontFamily);
    value.mathFontFamily.swap(next.mathFontFamily);
    value.headingFontFamily.swap(next.headingFontFamily);
    value.paper               = next.paper;
    const auto retiredHeading = std::exchange(value.paperHeading, std::move(next.paperHeading));
    // The semantic builder drops its document when the heading object changes: the same condition resets what depends on it.
    const bool paperHeadingChanged = retiredHeading != value.paperHeading;
    if (paperHeadingChanged)
        _state->semantic.SetPaperHeading(value.paperHeading);
    const auto lifetime = GetLifetimeToken();
    if (enterPolicyChanged)
        _state->preparedCommand.reset();
    if (semanticPolicyChanged || paperHeadingChanged)
    {
        if (_state->imageSource)
            _state->images.SuspendForEdit(Snapshot(), *_state->imageSource);
        else
            _state->images.Cancel();
        if (_state->semantic.TrySetSoftBreakPolicy(value.softBreakPolicy) != RichText::SourceResult::Success)
            Failure::FailContract(E_INVALIDARG);
        _state->rejections.semantic.reset();
        RetireSemanticAccessibility();
    }
    if (geometryChanged || semanticPolicyChanged)
    {
        ++_state->appearanceRevision;
        _state->rejections.ResetForLayoutChange();
        RetireLayout(true);
    }
    else if (sourceInkChanged)
    {
        _state->sourceInk.Clear();
        RequestContentPreparation(false);
    }
    if (! lifetime.expired())
        RequestInvalidate();
    return RichText::SourceResult::Success;
}
const RichTextEditorAppearance& RichTextEditor::GetAppearance() const noexcept
{
    return _state->appearance;
}
void RichTextEditor::SetZoom(float zoom)
{
    if (TrySetZoom(zoom) != RichText::SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
}
RichText::SourceResult RichTextEditor::TrySetZoom(float zoom)
{
    const Failure::Scope failureScope;
    if (! std::isfinite(zoom) || zoom < .25f || zoom > 4.f)
        return RichText::SourceResult::InvalidSource;
    auto appearance = GetAppearance();
    appearance.zoom = zoom;
    return TrySetAppearance(appearance);
}
float RichTextEditor::GetZoom() const noexcept
{
    return _state->appearance.zoom;
}
void RichTextEditor::SetLinkUnderlinePolicy(RichTextLinkUnderlinePolicy policy)
{
    if (TrySetLinkUnderlinePolicy(policy) != RichText::SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
}
RichText::SourceResult RichTextEditor::TrySetLinkUnderlinePolicy(RichTextLinkUnderlinePolicy policy)
{
    if (policy != RichTextLinkUnderlinePolicy::Always && policy != RichTextLinkUnderlinePolicy::HoverOrCaret)
        return RichText::SourceResult::InvalidSource;
    if (_state->linkUnderlinePolicy == policy)
        return RichText::SourceResult::Success;
    _state->linkUnderlinePolicy = policy;
    RequestInvalidate();
    return RichText::SourceResult::Success;
}
RichTextLinkUnderlinePolicy RichTextEditor::GetLinkUnderlinePolicy() const noexcept
{
    return _state->linkUnderlinePolicy;
}
std::optional<RichText::MarkdownRange> RichTextEditor::CaretLinkDisplayRange() const noexcept
{
    if (! HasFocus() || ! IsEnabled() || ! IsVisible())
        return std::nullopt;
    return _state->caretLink;
}
void RichTextEditor::UpdateCaretLinkDisplayRange() noexcept
{
    _state->caretLink.reset();
    const auto* geometry = _state->layout.SemanticGeometry();
    if (! geometry || _state->mode != RichText::ViewMode::Rich || _state->layout.Revision() != Revision())
        return;
    const auto caret = GetSelection().caret;
    for (const auto& element : geometry->Document().Elements())
        if ((element.role == RichText::SemanticRole::Link || element.role == RichText::SemanticRole::FootnoteReference) && element.source.first <= caret &&
            caret < element.source.last)
        {
            _state->caretLink = element.display;
            return;
        }
}
bool RichTextEditor::IsLinkUnderlineVisible(size_t sourceOffset) const noexcept
{
    const auto* host    = GetHost();
    const auto document = host ? GetAcknowledgedSemanticDocument(*host) : nullptr;
    if (! document || sourceOffset >= document->Map().SourceLength())
        return false;
    const auto runs = document->SourceRuns();
    const auto run =
        std::lower_bound(runs.begin(), runs.end(), sourceOffset, [](const auto& value, size_t position) { return value.start + value.length <= position; });
    if (run == runs.end() || sourceOffset < run->start)
        return false;
    if (! (run->flags & RichText::Link))
        return run != runs.end() && (run->flags & RichText::Underline);
    if ((run->flags & RichText::Underline) || host->GetTheme().highContrast || _state->linkUnderlinePolicy == RichTextLinkUnderlinePolicy::Always)
        return true;
    const auto display = document->Map().ToDisplay(sourceOffset);
    const auto caret   = CaretLinkDisplayRange();
    return (_state->hoveredLink && _state->hoveredLink->first <= display && display < _state->hoveredLink->last) ||
           (caret && caret->first <= display && display < caret->last);
}
void RichTextEditor::SetSourceHighlights(std::span<const RichTextSourceHighlight> highlights)
{
    if (TrySetSourceHighlights(highlights) != RichText::SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
}
RichText::SourceResult RichTextEditor::TrySetSourceHighlights(std::span<const RichTextSourceHighlight> highlights)
{
    const Failure::Scope failureScope;
    if (highlights.size() > 4096u)
        return RichText::SourceResult::CapacityExceeded;
    const auto source = Snapshot();
    for (const auto& highlight : highlights)
        if (highlight.start > source.Length() || highlight.length > source.Length() - highlight.start || ! source.IsBoundary(highlight.start) ||
            ! source.IsBoundary(highlight.start + highlight.length))
            return RichText::SourceResult::InvalidRange;
    if (std::ranges::equal(_state->highlights, highlights))
        return RichText::SourceResult::Success;
    std::vector<RichTextSourceHighlight> next(highlights.begin(), highlights.end());
    _state->highlights.swap(next);
    _state->overlayHighlightsDirty = true;
    const auto lifetime            = GetLifetimeToken();
    RequestContentPreparation(false);
    if (! lifetime.expired())
        RequestInvalidate();
    return RichText::SourceResult::Success;
}
void RichTextEditor::SetSearchMatches(const RichText::SourceSnapshot& expectedSource,
                                      std::span<const RichText::MarkdownRange> matches,
                                      std::optional<size_t> activeIndex)
{
    if (TrySetSearchMatches(expectedSource, matches, activeIndex) != RichText::SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
}
RichText::SourceResult RichTextEditor::TrySetSearchMatches(const RichText::SourceSnapshot& expectedSource,
                                                           std::span<const RichText::MarkdownRange> matches,
                                                           std::optional<size_t> activeIndex)
{
    const Failure::Scope failureScope;
    if (! Snapshot().IsSameRevision(expectedSource))
        return RichText::SourceResult::Stale;
    if (matches.size() > 4096u)
        return RichText::SourceResult::CapacityExceeded;
    if (activeIndex && activeIndex.value() >= matches.size())
        return RichText::SourceResult::InvalidRange;
    size_t previousEnd = 0u;
    for (size_t i = 0u; i < matches.size(); ++i)
    {
        const auto range = matches[i];
        if (range.first >= range.last || range.first < previousEnd || ! expectedSource.IsBoundary(range.first) || ! expectedSource.IsBoundary(range.last))
            return RichText::SourceResult::InvalidRange;
        previousEnd = range.last;
    }
    std::vector<RichTextSourceHighlight> highlights(0u);
    highlights.reserve(matches.size());
    for (size_t i = 0u; i < matches.size(); ++i)
    {
        const auto range = matches[i];
        highlights.push_back({range.first, range.last - range.first, activeIndex && activeIndex.value() == i});
    }
    return TrySetSourceHighlights(highlights);
}
void RichTextEditor::ClearSourceHighlights() noexcept
{
    if (_state->highlights.empty())
        return;
    _state->highlights.clear();
    _state->overlayHighlightsDirty = true;
    const auto lifetime            = GetLifetimeToken();
    RequestContentPreparation(false);
    if (! lifetime.expired())
        RequestInvalidate();
}
std::span<const RichTextSourceHighlight> RichTextEditor::GetSourceHighlights() const noexcept
{
    return _state->highlights;
}
void RichTextEditor::SetDecorations(const RichText::SourceSnapshot& expectedSource, std::span<const RichTextDecoration> decorations)
{
    if (const auto result = TrySetDecorations(expectedSource, decorations); FAILED(result))
        Failure::FailContract(result);
}
HRESULT RichTextEditor::TrySetDecorations(const RichText::SourceSnapshot& expectedSource, std::span<const RichTextDecoration> decorations)
{
    const Failure::Scope failureScope;
    if (! Snapshot().IsSameRevision(expectedSource))
        return HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH);
    if (decorations.size() > 256u)
        return E_BOUNDS;
    for (const auto& item : decorations)
        if (item.start > expectedSource.Length() || item.length > expectedSource.Length() - item.start || ! expectedSource.IsBoundary(item.start) ||
            ! expectedSource.IsBoundary(item.start + item.length) ||
            static_cast<unsigned>(item.kind) > static_cast<unsigned>(RichTextDecorationKind::Foreground) ||
            static_cast<unsigned>(item.role) > static_cast<unsigned>(RichTextDecorationRole::Error) ||
            static_cast<unsigned>(item.annotation) > static_cast<unsigned>(RichTextAnnotationKind::GrammarError) ||
            (item.annotation != RichTextAnnotationKind::None && item.length == 0u))
            return E_INVALIDARG;
    if (std::ranges::equal(_state->decorations, decorations))
        return S_OK;
    if (! decorations.empty())
    {
        const auto* host = GetHost();
        if (host && LayoutIsCurrent(*host))
        {
            size_t rectangleCount = 0u;
            for (const auto& item : decorations)
            {
                std::vector<D2D1_RECT_F> rectangles;
                RETURN_IF_FAILED(_state->layout.TrySourceRange(item.start, item.start + item.length, rectangles));
                if (rectangles.size() > _state->decorationRectangleLimit - rectangleCount)
                    return E_BOUNDS;
                rectangleCount += rectangles.size();
            }
        }
    }
    std::vector<RichTextDecoration> staged(decorations.begin(), decorations.end());
    size_t oldAnnotation{}, newAnnotation{};
    bool annotationsChanged{};
    for (;;)
    {
        while (oldAnnotation < _state->decorations.size() && _state->decorations[oldAnnotation].annotation == RichTextAnnotationKind::None)
            ++oldAnnotation;
        while (newAnnotation < staged.size() && staged[newAnnotation].annotation == RichTextAnnotationKind::None)
            ++newAnnotation;
        if (oldAnnotation == _state->decorations.size() || newAnnotation == staged.size())
        {
            annotationsChanged = (oldAnnotation == _state->decorations.size()) != (newAnnotation == staged.size());
            break;
        }
        const auto& before = _state->decorations[oldAnnotation++];
        const auto& after  = staged[newAnnotation++];
        if (before.start != after.start || before.length != after.length || before.annotation != after.annotation)
        {
            annotationsChanged = true;
            break;
        }
    }
    // Annotation peers retain immutable ranges and must not be rebound to a
    // replacement decoration at the same index, even on unchanged source.
    if (annotationsChanged)
        RetireSemanticAccessibility();
    _state->decorations.swap(staged);
    _state->decorationStatus       = _state->decorations.empty() ? RichTextDecorationStatus::None : RichTextDecorationStatus::Pending;
    _state->overlayHighlightsDirty = true;
    const auto lifetime            = GetLifetimeToken();
    RequestContentPreparation(false);
    if (! lifetime.expired())
        RequestInvalidate();
    return S_OK;
}
std::span<const RichTextDecoration> RichTextEditor::GetDecorations() const noexcept
{
    return _state->decorations;
}
RichTextDecorationStatus RichTextEditor::GetDecorationStatus() const noexcept
{
    if (! _state->decorations.empty())
    {
        const auto* host = GetHost();
        if (_state->overlayHighlightsDirty || ! host || ! LayoutIsCurrent(*host))
            return RichTextDecorationStatus::Pending;
    }
    return _state->decorationStatus;
}
#if DXUI_ENABLE_DIAGNOSTICS
void RichTextEditor::DebugSetDecorationRectangleLimitForTest(size_t limit) noexcept
{
    limit = std::min(limit, size_t{4096u});
    if (_state->decorationRectangleLimit == limit)
        return;
    _state->decorationRectangleLimit = limit;
    _state->overlayHighlightsDirty   = true;
    if (! _state->decorations.empty())
        _state->decorationStatus = RichTextDecorationStatus::Pending;
    const auto lifetime = GetLifetimeToken();
    RequestContentPreparation(false);
    if (! lifetime.expired())
        RequestInvalidate();
}
#endif
void RichTextEditor::SetDefaultContextMenuLabels(const RichTextContextMenuLabels* labels)
{
    if (TrySetDefaultContextMenuLabels(labels) != RichText::SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
}
RichText::SourceResult RichTextEditor::TrySetDefaultContextMenuLabels(const RichTextContextMenuLabels* labels)
{
    const Failure::Scope failureScope;
    if (! labels)
    {
        _state->contextMenuLabels.reset();
        return RichText::SourceResult::Success;
    }
    for (const auto* text : {&labels->undo, &labels->redo, &labels->cut, &labels->copy, &labels->paste, &labels->selectAll, &labels->bold, &labels->italic})
        if (text->empty() || text->size() > 255u || ! RichText::IsValidUtf16(*text))
            return RichText::SourceResult::InvalidArgument;
    auto next = std::make_shared<const RichTextContextMenuLabels>(*labels);
    _state->contextMenuLabels.swap(next);
    return RichText::SourceResult::Success;
}
void RichTextEditor::BuildDefaultContextMenuItems(std::vector<MenuFlyoutItem>& out) const
{
    const Failure::Scope failureScope;
    std::vector<MenuFlyoutItem> items(0u);
    const auto labels = _state->contextMenuLabels;
    if (! labels)
    {
        out.swap(items);
        return;
    }
    const auto selection = GetSelection();
    items.reserve(8u);
    const auto add = [&](const std::wstring& label, int id, bool enabled)
    {
        items.emplace_back();
        auto& item     = items.back();
        item.text      = label;
        item.commandId = id;
        item.enabled   = enabled;
    };
    add(labels->undo, 1, Editable() && CanUndo());
    add(labels->redo, 2, Editable() && CanRedo());
    add(labels->cut, 3, Editable() && selection.Start() != selection.End());
    add(labels->copy, 4, IsEnabled() && selection.Start() != selection.End());
    add(labels->paste, 5, Editable());
    add(labels->selectAll, 6, IsEnabled() && Snapshot().Length() != 0u);
    add(labels->bold, 7, Editable());
    add(labels->italic, 8, Editable());
    out.swap(items);
}
bool RichTextEditor::InvokeDefaultContextMenuCommand(ControlHost& host, int commandId) noexcept
{
    const Failure::Scope entryFailureScope;
    if (GetHost() != &host || ! IsEnabled())
        return false;
    switch (commandId)
    {
        case 1: return OnKeyDown(host, 'Z', MK_CONTROL);
        case 2: return OnKeyDown(host, 'Y', MK_CONTROL);
        case 3: return OnKeyDown(host, 'X', MK_CONTROL);
        case 4: return OnCopy(host);
        case 5: return OnKeyDown(host, 'V', MK_CONTROL);
        case 6: return OnSelectAll(host);
        case 7: return OnKeyDown(host, 'B', MK_CONTROL);
        case 8: return OnKeyDown(host, 'I', MK_CONTROL);
        default: return false;
    }
}
void RichTextEditor::SetFocusModeEnabled(bool enabled) noexcept
{
    Assign(_state->focusMode, enabled, Affects::Paint);
}
bool RichTextEditor::IsFocusModeEnabled() const noexcept
{
    return _state->focusMode;
}
void RichTextEditor::SetMarkdownAnalysisProfile(std::optional<RichText::MarkdownProfile> profile)
{
    if (TrySetMarkdownAnalysisProfile(profile) != RichText::SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
}
RichText::SourceResult RichTextEditor::TrySetMarkdownAnalysisProfile(std::optional<RichText::MarkdownProfile> profile)
{
    const Failure::Scope failureScope;
    if (profile && *profile != RichText::MarkdownProfile::CommonMark0312 && *profile != RichText::MarkdownProfile::Gfm029 &&
        *profile != RichText::MarkdownProfile::RichMarkdown)
        return RichText::SourceResult::InvalidArgument;
    if (_state->markdownProfile == profile)
        return RichText::SourceResult::Success;
    _state->autoFormatRun.reset();
    _state->smartTypingSite.reset();
    RetireSemanticAccessibility();
    _state->markdown.Clear();
    _state->images.Cancel();
    _state->sourceEditing.reset();
    _state->sourceCaretSite = RichText::MarkdownNoNode;
    _state->semantic.Clear();
    _state->rejections.ResetForProfileOrExtensionChange();
    if (! profile)
        _state->markdownRendering = false;
    _state->markdownProfile = profile;
    _state->markdownExtensions.reset();
    RetireLayout();
    SelectionChanged();
    return RichText::SourceResult::Success;
}
std::optional<RichText::MarkdownProfile> RichTextEditor::GetMarkdownAnalysisProfile() const noexcept
{
    return _state->markdownProfile;
}
void RichTextEditor::SetMarkdownAnalysisExtensions(std::optional<RichText::MarkdownExtensions> extensions)
{
    if (TrySetMarkdownAnalysisExtensions(extensions) != RichText::SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
}
RichText::SourceResult RichTextEditor::TrySetMarkdownAnalysisExtensions(std::optional<RichText::MarkdownExtensions> extensions)
{
    const Failure::Scope failureScope;
    if (extensions)
    {
        if (! _state->markdownProfile)
            return RichText::SourceResult::InvalidArgument;
        const auto profile = *_state->markdownProfile;
        const auto mask    = profile == RichText::MarkdownProfile::RichMarkdown ? RichText::MarkdownExtensions::RichOptionalMask
                             : profile == RichText::MarkdownProfile::Gfm029     ? RichText::MarkdownExtensions::All
                                                                                : RichText::MarkdownExtensions::None;
        if ((static_cast<unsigned>(*extensions) & ~static_cast<unsigned>(mask)) != 0u)
            return RichText::SourceResult::InvalidArgument;
    }
    if (_state->markdownExtensions == extensions)
        return RichText::SourceResult::Success;
    _state->markdownExtensions = extensions;
    _state->autoFormatRun.reset();
    _state->smartTypingSite.reset();
    RetireSemanticAccessibility();
    _state->markdown.Clear();
    if (_state->imageSource)
        _state->images.SuspendForEdit(Snapshot(), *_state->imageSource);
    else
        _state->images.Cancel();
    _state->sourceEditing.reset();
    _state->semantic.Clear();
    _state->rejections.ResetForProfileOrExtensionChange();
    _state->sourceCaretSite = RichText::MarkdownNoNode;
    RetireLayout();
    SelectionChanged();
    return RichText::SourceResult::Success;
}
std::optional<RichText::MarkdownExtensions> RichTextEditor::GetMarkdownAnalysisExtensions() const noexcept
{
    return _state->markdownExtensions;
}
void RichTextEditor::SetAccessibilityLabels(std::shared_ptr<const RichText::AccessibilityLabels> labels) noexcept
{
    auto previous = _state->semantic.AccessibilityLabelSet();
    if (previous == labels)
        return;
    RetireSemanticAccessibility();
    ++_state->appearanceRevision;
    // Label changes rebuild semantic identity without changing the source.
    // Retain eligible jobs and staged pixels privately until new semantics
    // rebinds them; source edits still use the same occurrence guard.
    if (_state->imageSource)
        _state->images.SuspendForEdit(Snapshot(), *_state->imageSource);
    else
        _state->images.Cancel();
    _state->semantic.SetAccessibilityLabels(std::move(labels));
    _state->rejections.semantic.reset();
    _state->rejections.ResetForLayoutChange();
    RetireLayout();      // Marks preparation pending without calling the application.
    RequestInvalidate(); // Last owner access: scheduling can retire this control.
}
std::shared_ptr<const RichText::AccessibilityLabels> RichTextEditor::GetAccessibilityLabels() const noexcept
{
    return _state->semantic.AccessibilityLabelSet();
}
std::shared_ptr<const RichText::MarkdownSyntax> RichTextEditor::GetMarkdownSyntax() const noexcept
{
    const auto syntax       = _state->markdown.Published();
    const auto region       = syntax ? syntax->SourceRegion() : std::nullopt;
    const bool scopeMatches = _state->sourceEditing ? region && region->session == _state->sourceEditing->region.session : ! region;
    return syntax && scopeMatches && _state->markdownProfile && syntax->Revision() == Revision() && syntax->Profile() == *_state->markdownProfile ? syntax
                                                                                                                                                  : nullptr;
}
void RichTextEditor::SetMarkdownRenderingEnabled(bool enabled)
{
    if (TrySetMarkdownRenderingEnabled(enabled) != RichText::SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
}
RichText::SourceResult RichTextEditor::TrySetMarkdownRenderingEnabled(bool enabled)
{
    const Failure::Scope failureScope;
    if (enabled && ! _state->markdownProfile)
        return RichText::SourceResult::InvalidArgument;
    if (_state->markdownRendering == enabled)
        return RichText::SourceResult::Success;
    // Allocate only for the semantic opt-in, before changing any live state.
    // Retirement itself is one atomic increment and must survive allocation
    // failure or a delayed/failed accessibility snapshot publication.
    if (enabled && ! _state->accessibilityEpoch)
        _state->accessibilityEpoch = std::make_shared<RichText::Detail::AccessibilityEpoch>();
    RetireSemanticAccessibility();
    _state->autoFormatRun.reset();
    _state->smartTypingSite.reset();
    _state->markdownRendering = enabled;
    _state->images.Cancel();
    _state->sourceEditing.reset();
    _state->sourceCaretSite = RichText::MarkdownNoNode;
    _state->semantic.Clear();
    _state->rejections.semantic.reset();
    _state->rejections.ResetForLayoutChange();
    RetireLayout();
    SelectionChanged();
    return RichText::SourceResult::Success;
}
bool RichTextEditor::IsMarkdownRenderingEnabled() const noexcept
{
    return _state->markdownRendering;
}
std::shared_ptr<const RichText::SemanticDocument> RichTextEditor::GetSemanticDocument() const noexcept
{
    const auto syntax   = GetMarkdownSyntax();
    const auto document = _state->semantic.Published();
    return _state->markdownRendering && syntax && document && document->Syntax() == syntax ? document : nullptr;
}
MarkdownRenderingStatus RichTextEditor::GetMarkdownRenderingStatus() const noexcept
{
    if (! _state->markdownRendering || _state->mode != RichText::ViewMode::Rich)
        return MarkdownRenderingStatus::Disabled;
    if (_state->HasCurrentMarkdownCapacityRejection())
        return MarkdownRenderingStatus::SourceFallback;
    if (const auto* host = GetHost())
    {
        const auto viewport = TextViewport();
        if (_state->RejectsPreparation(
                std::max(1.0f, viewport.right - viewport.left), host->GetDpi(), IsRightToLeft(), host->GetTypographyRevision(), host->GetResourceGeneration()))
            return MarkdownRenderingStatus::SourceFallback;
        if (_state->RejectsNativeGeometry(GetSemanticDocument(),
                                          std::max(1.0f, viewport.right - viewport.left),
                                          host->GetDpi(),
                                          IsRightToLeft(),
                                          host->GetTypographyRevision(),
                                          host->GetResourceGeneration()))
            return MarkdownRenderingStatus::SourceFallback;
    }
    const auto syntax = GetMarkdownSyntax();
    if (syntax && _state->rejections.semantic == syntax)
        return MarkdownRenderingStatus::SourceFallback;
    const auto* host = GetHost();
    return host && LayoutIsCurrent(*host) && GetSemanticDocument() && _state->layout.Semantic() ? MarkdownRenderingStatus::Semantic
                                                                                                : MarkdownRenderingStatus::Pending;
}
std::shared_ptr<const RichText::SemanticDocument> RichTextEditor::GetAcknowledgedSemanticDocument(const ControlHost& host) const noexcept
{
    const auto document  = GetSemanticDocument();
    const auto* geometry = _state->layout.SemanticGeometry();
    // Another retained editor may be preparing a preview in the same host. The
    // exact owner/source/width/typography/resource key acknowledges this editor;
    // unrelated work must not revoke its coherent semantic geometry/actions.
    return document && LayoutIsCurrent(host) && _state->mode == RichText::ViewMode::Rich && geometry && &geometry->Document() == document.get() ? document
                                                                                                                                                : nullptr;
}
std::shared_ptr<const RichText::Detail::AccessibilityEpoch> RichTextEditor::AccessibilitySemanticEpoch() const noexcept
{
    return _state->accessibilityEpoch;
}
uint64_t RichTextEditor::AccessibilityBindingRevision() const noexcept
{
    return _state->bindingRevision;
}
void RichTextEditor::RetireSemanticAccessibility() const noexcept
{
    if (_state->accessibilityEpoch)
        _state->accessibilityEpoch->revision.fetch_add(1u, std::memory_order_release);
}
std::optional<D2D1_RECT_F> RichTextEditor::GetSemanticElementBounds(const ControlHost& host, size_t element) const noexcept
{
    return GetSemanticElementBounds(host, element, true);
}
std::optional<D2D1_RECT_F> RichTextEditor::GetSemanticElementBounds(const ControlHost& host, size_t element, bool clipToViewport) const noexcept
{
    const auto document = GetAcknowledgedSemanticDocument(host);
    if (! document || element >= document->Elements().size())
        return std::nullopt;
    std::optional<D2D1_RECT_F> bounds;
    if (FAILED(_state->layout.SemanticGeometry()->TryElementBounds(element, bounds)))
        return std::nullopt;
    if (bounds)
    {
        const auto viewport = TextViewport();
        const auto x        = viewport.left + HorizontalTranslation();
        const auto y        = viewport.top - _state->scrollDip;
        bounds->left += x;
        bounds->right += x;
        bounds->top += y;
        bounds->bottom += y;
        if (clipToViewport)
        {
            bounds->left   = std::max(viewport.left, bounds->left);
            bounds->right  = std::min(viewport.right, bounds->right);
            bounds->top    = std::max(viewport.top, bounds->top);
            bounds->bottom = std::min(viewport.bottom, bounds->bottom);
        }
        if (bounds->left >= bounds->right || bounds->top >= bounds->bottom)
            bounds.reset();
    }
    return bounds;
}
std::optional<size_t> RichTextEditor::HitTestNativeDiagram(const ControlHost& host, D2D1_POINT_2F point) const noexcept
{
    const auto document = GetAcknowledgedSemanticDocument(host);
    if (! document)
        return std::nullopt;
    for (const auto& diagram : RichText::Detail::SemanticExtensionAccess::Diagrams(*document))
    {
        const auto bounds = GetSemanticElementBounds(host, diagram.element);
        if (bounds && point.x >= bounds->left && point.x < bounds->right && point.y >= bounds->top && point.y < bounds->bottom)
            return diagram.element;
    }
    return std::nullopt;
}
HRESULT RichTextEditor::RecordNativeDiagram(const ControlHost& host,
                                            const std::shared_ptr<const RichText::SemanticDocument>& expected,
                                            size_t element,
                                            const RichText::DiagramColors& colors,
                                            RichText::DiagramDrawing& drawing) const
{
    const Failure::Scope scope;
    auto* context = host.GetDeviceContext();
    if (! expected || GetAcknowledgedSemanticDocument(host) != expected || ! context)
        return HRESULT_FROM_WIN32(ERROR_INVALID_STATE);
    if (element >= expected->Elements().size() || expected->Elements()[element].role != RichText::SemanticRole::Diagram)
        return E_INVALIDARG;
    return _state->layout.SemanticGeometry()->RecordDiagram(*context, element, colors, ! host.GetTheme().highContrast, drawing);
}
bool RichTextEditor::ToggleSemanticTask(ControlHost& host, const std::shared_ptr<const RichText::SemanticDocument>& expected, size_t element)
{
    using namespace RichText;
    if (! expected || GetAcknowledgedSemanticDocument(host) != expected || ! IsEnabled() ||
        (! Editable() && _state->taskTogglePolicy != RichTextTaskTogglePolicy::AlwaysInteractive) || element >= expected->Elements().size())
        return false;
    const auto& task = expected->Elements()[element];
    if (task.role != SemanticRole::Task || task.taskMarker.last - task.taskMarker.first != 3u)
        return false;
    if (host.GetFocusControl() == this)
    {
        NativeTextInputState input{.text = std::wstring(0u, L' '), .compositionClauseBoundaries = std::vector<size_t>(0u)};
        const bool available = host.TryReadNativeTextInputState(this, input);
        if ((host.HasActiveNativeTextInputSession() && ! available) || (available && (input.compositionStartIndex || input.compositionEndIndex)))
            return false;
    }
    const wchar_t value = task.task == MarkdownTask::Checked ? L' ' : L'x';
    const SourceEdit edit{{task.taskMarker.first + 1u, task.taskMarker.first + 2u}, std::wstring_view(&value, 1u)};
    bool changed{};
    if (RichText::TryApplySourceEdits(_state->document, Snapshot(), Revision(), std::span(&edit, 1u), GetSelection(), changed) != SourceResult::Success)
        return false;
    _state->sourceCaretSite = MarkdownNoNode;
    Changed(changed);
    return changed;
}
void RichTextEditor::SetTaskTogglePolicy(RichTextTaskTogglePolicy policy)
{
    if (TrySetTaskTogglePolicy(policy) != RichText::SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
}
RichText::SourceResult RichTextEditor::TrySetTaskTogglePolicy(RichTextTaskTogglePolicy policy)
{
    if (policy != RichTextTaskTogglePolicy::EditableOnly && policy != RichTextTaskTogglePolicy::AlwaysInteractive)
        return RichText::SourceResult::InvalidSource;
    if (_state->taskTogglePolicy == policy)
        return RichText::SourceResult::Success;
    _state->taskTogglePolicy = policy;
    _state->ClearTaskPress();
    _state->taskFocusIntent.reset();
    _state->keyboardNavigationDocument.reset();
    _state->keyboardNavigationElement = RichText::MarkdownNoNode;
    RetireSemanticAccessibility();
    RequestInvalidate();
    return RichText::SourceResult::Success;
}
RichTextTaskTogglePolicy RichTextEditor::GetTaskTogglePolicy() const noexcept
{
    return _state->taskTogglePolicy;
}
bool RichTextEditor::SelectMarkdownDiagnostic(ControlHost& host, bool backwards)
{
    if (GetHost() != &host || ! IsEnabled() || ! IsVisible() || _state->sourceEditing || ! LayoutIsCurrent(host))
        return false;
    if (host.GetFocusControl() == this)
    {
        NativeTextInputState input{.text = std::wstring(0u, L' '), .compositionClauseBoundaries = std::vector<size_t>(0u)};
        const bool available = host.TryReadNativeTextInputState(this, input);
        if ((host.HasActiveNativeTextInputSession() && ! available) || (available && (input.compositionStartIndex || input.compositionEndIndex)))
            return false;
    }
    const auto syntax = GetMarkdownSyntax();
    if (! syntax || syntax->SourceRegion())
        return false;
    const auto semantic  = GetAcknowledgedSemanticDocument(host);
    const auto selection = GetSelection();
    const auto source    = Snapshot();
    std::optional<RichText::MarkdownRange> nearest, wrapped;
    const auto consider = [&](RichText::MarkdownRange range)
    {
        if (range.first > range.last || range.last > source.Length() || ! source.IsBoundary(range.first) || ! source.IsBoundary(range.last))
            return;
        const auto key      = std::pair{range.first, range.last};
        const auto selected = std::pair{selection.Start(), selection.End()};
        const auto earlier  = [](auto left, auto right) { return std::pair{left.first, left.last} < std::pair{right.first, right.last}; };
        if (! wrapped || (backwards ? earlier(*wrapped, range) : earlier(range, *wrapped)))
            wrapped = range;
        if ((backwards ? key < selected : key > selected) && (! nearest || (backwards ? earlier(*nearest, range) : earlier(range, *nearest))))
            nearest = range;
    };
    for (const auto& diagnostic : syntax->Diagnostics())
        consider(diagnostic.source);
    if (semantic && semantic->Syntax() == syntax)
        for (const auto& diagnostic : semantic->Diagnostics())
            consider(diagnostic.source);
    const auto target = nearest ? nearest : wrapped;
    if (! target)
        return false;
    const auto lifetime = GetLifetimeToken();
    const auto revision = Revision();
    const auto binding  = _state->bindingRevision;
    if (! ScrollSourceRangeIntoView(host, target->first, target->last, true))
        return false;
    if (lifetime.expired() || GetHost() != &host || Revision() != revision || _state->bindingRevision != binding || GetMarkdownSyntax() != syntax ||
        GetSelection() != selection || ! Snapshot().IsSameRevision(source))
        return false;
    if (host.GetFocusControl() == this)
    {
        NativeTextInputState input{.text = std::wstring(0u, L' '), .compositionClauseBoundaries = std::vector<size_t>(0u)};
        const bool available = host.TryReadNativeTextInputState(this, input);
        if ((host.HasActiveNativeTextInputSession() && ! available) || (available && (input.compositionStartIndex || input.compositionEndIndex)))
            return false;
    }
    if (lifetime.expired() || GetHost() != &host || Revision() != revision || _state->bindingRevision != binding || GetMarkdownSyntax() != syntax ||
        GetSelection() != selection || ! Snapshot().IsSameRevision(source) || (semantic && GetAcknowledgedSemanticDocument(host) != semantic))
        return false;
    SetSelection({target->first, target->last});
    return true;
}
bool RichTextEditor::NavigateSemanticElement(ControlHost& host, const std::shared_ptr<const RichText::SemanticDocument>& expected, size_t element)
{
    const Failure::Scope entryFailureScope;
    const auto document = expected; // The callback may reset the caller's shared_ptr.
    if (! document || element >= document->Elements().size() || GetHost() != &host || ! IsEnabled() || ! IsVisible() ||
        GetAcknowledgedSemanticDocument(host) != document)
        return false;
    const auto lifetime = GetLifetimeToken();
    auto target         = document->NavigationTarget(element);
    if (host.GetFocusControl() == this)
    {
        NativeTextInputState input{.text = std::wstring(0u, L' '), .compositionClauseBoundaries = std::vector<size_t>(0u)};
        const bool available = host.TryReadNativeTextInputState(this, input);
        if ((host.HasActiveNativeTextInputSession() && ! available) || (available && (input.compositionStartIndex || input.compositionEndIndex)))
            return false;
    }
    if (lifetime.expired() || GetHost() != &host || GetAcknowledgedSemanticDocument(host) != document)
        return false;
    const auto& link       = document->Elements()[element];
    const bool headingLink = ! target && link.role == RichText::SemanticRole::Link && ! link.wiki && link.destination.starts_with(L'#');
    if (! target && link.role == RichText::SemanticRole::Link)
    {
        if (headingLink)
            target = document->ResolveHeadingFragment(link.destination);
        else
        {
            const auto callback = _state->onLinkActivated;
            if (! callback)
                return false;
            const RichTextLinkActivation activation{link.source, link.destination, link.title, link.name, link.wiki};
            try
            {
                const Failure::Scope callbackFailureScope;
                (*callback)(activation);
            }
            catch (const std::bad_alloc&)
            {
                Failure::FailAllocation();
            }
            catch (const std::exception&)
            {
                Failure::FailUnexpected();
            }
            return true; // A dispatched intent remains handled if the callback retires its owner.
        }
    }
    if (! target)
        return false;
    const auto onHeadingLinkNavigated = headingLink ? _state->onHeadingLinkNavigated : nullptr;
    const auto origin                 = GetSelection();
    const float originScroll          = _state->scrollDip;
    if (! ScrollSourceRangeIntoView(host, target->first, target->last, true))
        return false;
    if (lifetime.expired() || GetHost() != &host || GetAcknowledgedSemanticDocument(host) != document)
        return false;
    const RichText::Selection destination{target->first, target->last};
    SetSelection(destination);
    // Selection synchronization can re-enter or replace the owner or its
    // callbacks. Report the origin only when this jump still owns the result.
    if (onHeadingLinkNavigated && ! lifetime.expired() && GetHost() == &host && GetSemanticDocument() == document && GetSelection() == destination &&
        _state->onHeadingLinkNavigated == onHeadingLinkNavigated)
    {
        try
        {
            const Failure::Scope callbackFailureScope;
            (*onHeadingLinkNavigated)(origin, originScroll);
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
    return true;
}
void RichTextEditor::SetOnHeadingLinkNavigated(std::function<void(RichText::Selection, float)> callback)
{
    const Failure::Scope failureScope;
    auto next = callback ? std::make_shared<const std::function<void(RichText::Selection, float)>>(std::move(callback)) : nullptr;
    _state->onHeadingLinkNavigated.swap(next);
}
void RichTextEditor::SetOnLinkActivated(std::function<void(const RichTextLinkActivation&)> callback)
{
    const Failure::Scope failureScope;
    auto next                      = callback ? std::make_shared<const std::function<void(const RichTextLinkActivation&)>>(std::move(callback)) : nullptr;
    const bool availabilityChanged = bool(next) != bool(_state->onLinkActivated);
    _state->onLinkActivated.swap(next);
    if (availabilityChanged)
    {
        RetireSemanticAccessibility();
        RequestInvalidate(); // A scheduling callback may retire this owner.
    }
}
bool RichTextEditor::HasLinkActivationHandler() const noexcept
{
    return bool(_state->onLinkActivated);
}
void RichTextEditor::SetOnImageActivated(std::function<void(const RichTextImageActivation&)> callback)
{
    const Failure::Scope failureScope;
    auto next = callback ? std::make_shared<const std::function<void(const RichTextImageActivation&)>>(std::move(callback)) : nullptr;
    _state->onImageActivated.swap(next);
}
bool RichTextEditor::ActivateSemanticImage(ControlHost& host, const std::shared_ptr<const RichText::SemanticDocument>& expected, size_t element)
{
    const Failure::Scope entryFailureScope;
    const auto document = expected;
    if (! document || element >= document->Elements().size() || GetHost() != &host || ! IsEnabled() || ! IsVisible() ||
        GetAcknowledgedSemanticDocument(host) != document || document->Elements()[element].role != RichText::SemanticRole::Image)
        return false;
    const auto lifetime = GetLifetimeToken();
    if (host.GetFocusControl() == this)
    {
        NativeTextInputState input{.text = std::wstring(0u, L' '), .compositionClauseBoundaries = std::vector<size_t>(0u)};
        const bool available = host.TryReadNativeTextInputState(this, input);
        if ((host.HasActiveNativeTextInputSession() && ! available) || (available && (input.compositionStartIndex || input.compositionEndIndex)))
            return false;
    }
    if (lifetime.expired() || GetHost() != &host || GetAcknowledgedSemanticDocument(host) != document)
        return false;
    const auto callback = _state->onImageActivated;
    if (! callback)
        return false;
    const auto& image = document->Elements()[element];
    const RichTextImageActivation activation{image.source, image.destination, image.title, image.name, image.wiki};
    try
    {
        const Failure::Scope callbackFailureScope;
        (*callback)(activation);
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
    return true; // The callback may have retired this owner.
}
bool RichTextEditor::CanChangeSemanticSourcePresentation(ControlHost& host) const
{
    if (GetHost() != &host || ! IsEnabled() || ! IsVisible() || ! _state->markdownRendering || _state->mode != RichText::ViewMode::Rich)
        return false;
    if (host.GetFocusControl() == this)
    {
        NativeTextInputState input{.text = std::wstring(0u, L' '), .compositionClauseBoundaries = std::vector<size_t>(0u)};
        const bool available = host.TryReadNativeTextInputState(this, input);
        if ((host.HasActiveNativeTextInputSession() && ! available) || (available && (input.compositionStartIndex || input.compositionEndIndex)))
            return false;
    }
    return true;
}
bool RichTextEditor::BeginSemanticSourceEdit(ControlHost& host, const std::shared_ptr<const RichText::SemanticDocument>& expected, size_t element)
{
    if (! expected || GetAcknowledgedSemanticDocument(host) != expected || ! CanChangeSemanticSourcePresentation(host))
        return false;
    const auto source = expected->SourceEditingRange(element);
    if (! source || _state->sourceEditing)
        return false;
    const auto node         = expected->SourceEditingNode(element);
    const bool inlineSource = ! node;
    const auto role         = expected->Elements()[element].role;
    const auto inlineKind   = role == RichText::SemanticRole::Link    ? RichText::MarkdownInlineSourceKind::Link
                              : role == RichText::SemanticRole::Image ? RichText::MarkdownInlineSourceKind::Image
                                                                      : RichText::MarkdownInlineSourceKind::Math;
    const auto caret        = inlineSource ? source->first : expected->Syntax()->Nodes()[*node].block.content.first;
    auto session            = _state->nextSourceEditingSession++;
    if (! session)
        session = _state->nextSourceEditingSession++;
    _state->sourceEditing.emplace(State::SourceEditingSession{
        {*source, session, inlineSource ? RichText::MarkdownSourceRegionKind::Inline : RichText::MarkdownSourceRegionKind::Block, inlineKind}, Snapshot()});
    _state->document.SetSelection({caret, caret});
    SourcePresentationChanged(host);
    return true;
}
bool RichTextEditor::SetSemanticDisclosure(ControlHost& host, const std::shared_ptr<const RichText::SemanticDocument>& expected, size_t element, bool expanded)
{
    if (! expected || GetAcknowledgedSemanticDocument(host) != expected || ! CanChangeSemanticSourcePresentation(host) || _state->sourceEditing ||
        element >= expected->Elements().size())
        return false;
    const auto& owner = expected->Elements()[element];
    if (owner.role != RichText::SemanticRole::Disclosure || ! owner.blockIdentity)
        return false;
    if (owner.disclosureExpanded == expanded)
        return true;
    auto& values     = _state->disclosureStates;
    const auto found = std::lower_bound(values.begin(), values.end(), owner.blockIdentity, [](const auto& value, auto key) { return value.identity < key; });
    if (found != values.end() && found->identity == owner.blockIdentity)
        found->expanded = expanded;
    else
    {
        if (values.size() == 4096u)
            return false;
        values.insert(found, {owner.blockIdentity, expanded});
    }
    _state->semantic.Clear();
    _state->rejections.semantic.reset();
    _state->rejections.ResetForLayoutChange();
    SourcePresentationChanged(host, false);
    return true;
}
bool RichTextEditor::EndSemanticSourceEdit(ControlHost& host)
{
    if (! _state->sourceEditing || ! CanChangeSemanticSourcePresentation(host))
        return false;
    _state->sourceEditing.reset();
    SourcePresentationChanged(host);
    return true;
}
bool RichTextEditor::BeginReferenceDefinitionSourceEdit(ControlHost& host, const std::shared_ptr<const RichText::MarkdownSyntax>& expected, size_t node)
{
    const auto semantic = GetAcknowledgedSemanticDocument(host);
    if (! expected || ! semantic || semantic->Syntax() != expected || ! CanChangeSemanticSourcePresentation(host) || _state->sourceEditing ||
        node >= expected->Nodes().size())
        return false;
    const bool reference    = expected->Nodes()[node].block.kind == RichText::MarkdownBlockKind::ReferenceDefinition;
    const bool abbreviation = std::ranges::binary_search(RichText::Detail::SemanticExtensionAccess::AbbreviationNodes(*semantic), node);
    if (! reference && ! abbreviation)
        return false;
    const auto source = expected->Nodes()[node].block.source;
    auto session      = _state->nextSourceEditingSession++;
    if (! session)
        session = _state->nextSourceEditingSession++;
    _state->sourceEditing.emplace(State::SourceEditingSession{{source, session, RichText::MarkdownSourceRegionKind::Block}, Snapshot()});
    _state->document.SetSelection({source.first, source.first});
    SourcePresentationChanged(host);
    return true;
}
void RichTextEditor::SourcePresentationChanged(ControlHost& host, bool revealCaret)
{
    _state->autoFormatRun.reset();
    _state->smartTypingSite.reset();
    _state->images.Cancel();
    RetireSemanticAccessibility();
    _state->sourceCaretSite = RichText::MarkdownNoNode;
    _state->CancelPointerGesture();
    _state->rejections.markdownCapacity.reset();
    RetireLayout(true);
    const auto lifetime = GetLifetimeToken();
    const auto binding = _state->bindingRevision, revision = Revision();
    const auto region = GetSemanticSourceRegion();
    // A presentation transition cancels its old gesture. Native ReleaseCapture
    // can re-enter the owner, so finish mutation before crossing that boundary. A key or UI Automation reaches here outside a
    // pointer event: whichever capture holds the gesture, a touch or pen contact's slot or the host's (W5.8).
    ControlCaptureAccess::ReleaseCaptureOf(host, *this);
    if (lifetime.expired() || GetHost() != &host || _state->bindingRevision != binding || Revision() != revision || GetSemanticSourceRegion() != region)
        return;
    SelectionChanged(true, false, revealCaret, revealCaret);
}
std::optional<RichText::MarkdownSourceRegion> RichTextEditor::GetSemanticSourceRegion() const noexcept
{
    return _state->sourceEditing ? std::optional(_state->sourceEditing->region) : std::nullopt;
}
void RichTextEditor::UpdateSemanticSourceRegion() noexcept
{
    if (! _state->sourceEditing)
        return;
    auto& editing      = *_state->sourceEditing;
    const auto current = Snapshot();
    const auto change  = current.ChangedRangeFrom(editing.snapshot);
    if (change.kind == RichText::SourceChangeKind::Unchanged)
        return;
    // Local recorded edits, previews, cancellation, undo and redo share the
    // document's bounded scalar/CRLF-safe change metadata. A foreign/outside
    // replacement retires presentation rather than guessing another owner.
    auto& range = editing.region.source;
    if (change.begin < range.first || change.previousEnd > range.last)
    {
        _state->sourceEditing.reset();
        return;
    }
    range.last       = range.last - (change.previousEnd - change.begin) + (change.currentEnd - change.begin);
    editing.snapshot = current;
}
void RichTextEditor::SetReadOnly(bool readOnly) noexcept
{
    const bool changed = _state->readOnly != readOnly;
    _state->autoFormatRun.reset();
    _state->smartTypingSite.reset();
    if (changed)
        ++_state->sourceMoveEpoch;
    _state->readOnly           = readOnly;
    auto* tooltipHost          = GetHost();
    const auto tooltipLifetime = GetLifetimeToken();
    const auto tooltipRevision = Revision();
    const auto tooltipBinding  = _state->bindingRevision;
    if (changed && tooltipHost)
        tooltipHost->InvalidateRichTitleTooltip(this);
    if (tooltipLifetime.expired() || GetHost() != tooltipHost || Revision() != tooltipRevision || _state->bindingRevision != tooltipBinding ||
        _state->readOnly != readOnly)
        return;
    // A modal editing surface may temporarily make the document read-only.
    // Keep an explicit pending reveal, but a permission change creates none.
    SelectionChanged(true, true, true, _state->revealCaret);
}
bool RichTextEditor::IsReadOnly() const noexcept
{
    return _state->readOnly;
}
bool RichTextEditor::Editable() const noexcept
{
    return IsEnabled() && ! _state->readOnly;
}
bool RichTextEditor::ReplaceSelection(std::wstring text)
{
    if (! Editable())
        return false;
    bool changed{};
    if (_state->document.TryReplaceSelection(text, changed) != RichText::SourceResult::Success)
        return false;
    Changed(changed);
    return changed;
}
bool RichTextEditor::ToggleFormatting(std::wstring_view marker)
{
    if (! Editable())
        return false;
    bool changed{};
    if (RichText::TryToggleMarker(_state->document, marker, changed) != RichText::SourceResult::Success)
        return false;
    Changed(changed);
    return changed;
}
bool RichTextEditor::WrapSelectionInMarkdownBlock(RichText::MarkdownBlockKind kind, std::wstring_view codeLanguage)
{
    const Failure::Scope failureScope;
    using RichText::MarkdownBlockKind;
    const bool quote = kind == MarkdownBlockKind::BlockQuote;
    if ((! quote && kind != MarkdownBlockKind::FencedCode) || ! Editable() || _state->document._transientEntry.has_value() ||
        MarkdownCommandInputBlocked(GetHost(), this) || codeLanguage.size() > 255u || ! RichText::IsValidUtf16(codeLanguage) ||
        codeLanguage.find_first_of(L"\r\n`") != codeLanguage.npos || codeLanguage.find(L'\0') != codeLanguage.npos || (quote && ! codeLanguage.empty()))
        return false;
    const auto before = GetSelection();
    if (before.Start() == before.End())
        return false;
    const auto source     = Snapshot();
    const auto revision   = Revision();
    const auto sourceText = source.Text();
    const std::wstring_view text(sourceText);
    const auto selected         = text.substr(before.Start(), before.End() - before.Start());
    const auto newline          = text.find_first_of(L"\r\n");
    const std::wstring_view eol = newline == text.npos
                                      ? std::wstring_view(L"\r\n")
                                      : text.substr(newline, text[newline] == L'\r' && newline + 1u < text.size() && text[newline + 1u] == L'\n' ? 2u : 1u);
    const auto trailingBreaks   = [](std::wstring_view value) noexcept
    {
        size_t at = value.size(), count = 0u;
        while (at && count < 2u)
        {
            if (value[at - 1u] == L'\n')
            {
                --at;
                if (at && value[at - 1u] == L'\r')
                    --at;
            }
            else if (value[at - 1u] == L'\r')
                --at;
            else
                break;
            ++count;
        }
        return count;
    };
    const auto leadingBreaks = [](std::wstring_view value) noexcept
    {
        size_t at = 0u, count = 0u;
        while (at < value.size() && count < 2u)
        {
            if (value[at] == L'\r')
            {
                ++at;
                if (at < value.size() && value[at] == L'\n')
                    ++at;
            }
            else if (value[at] == L'\n')
                ++at;
            else
                break;
            ++count;
        }
        return count;
    };
    // Admit the complete replacement before staging it. In particular, a
    // long backtick run can otherwise duplicate the document into two fences.
    const auto maximum = RichText::Document::MaximumUnits - (text.size() - selected.size());
    size_t needed      = 0u;
    const auto add     = [&](size_t amount) noexcept
    {
        if (amount > maximum - needed)
            return false;
        needed += amount;
        return true;
    };
    const auto prefixLines = before.Start() ? 2u - trailingBreaks(text.substr(0u, before.Start())) : 0u;
    if (! add(prefixLines * eol.size()) || ! add(selected.size()))
        return false;
    size_t endingBreaks = 0u;
    if (quote)
    {
        if (! add(2u))
            return false;
        for (size_t index = 0u; index < selected.size(); ++index)
        {
            const auto ch = selected[index];
            if (ch == L'\r' && index + 1u < selected.size() && selected[index + 1u] == L'\n')
                ++index;
            if ((ch == L'\r' || ch == L'\n') && index + 1u < selected.size() && ! add(2u))
                return false;
        }
        // Inserted quote prefixes separate adjacent line breaks.
        endingBreaks = trailingBreaks(selected) ? 1u : 0u;
    }
    else
    {
        size_t longest = 0u, run = 0u;
        for (const auto ch : selected)
        {
            run     = ch == L'`' ? run + 1u : 0u;
            longest = (std::max)(longest, run);
        }
        const auto fence = (std::max)(size_t{3u}, longest + 1u);
        if (! add(fence) || ! add(fence) || ! add(codeLanguage.size()) || ! add(eol.size()) || (! trailingBreaks(selected) && ! add(eol.size())) ||
            (before.End() == text.size() && trailingBreaks(selected) && ! add(eol.size())))
            return false;
    }
    if (before.End() < text.size())
    {
        const auto breaks = endingBreaks + leadingBreaks(text.substr(before.End()));
        if (breaks < 2u && ! add((2u - breaks) * eol.size()))
            return false;
    }
    std::wstring replacement;
    if (before.Start())
        for (auto count = trailingBreaks(text.substr(0u, before.Start())); count < 2u; ++count)
            replacement += eol;
    const auto blockStart = before.Start() + replacement.size();
    size_t bodyStart{}, bodyEnd{};
    if (quote)
    {
        replacement += L"> ";
        bodyStart = blockStart + 2u;
        for (size_t index = 0u; index < selected.size(); ++index)
        {
            const auto ch = selected[index];
            replacement += ch;
            if (ch == L'\r' && index + 1u < selected.size() && selected[index + 1u] == L'\n')
                replacement += selected[++index];
            if ((ch == L'\r' || ch == L'\n') && index + 1u < selected.size())
                replacement += L"> ";
        }
        bodyEnd = before.Start() + replacement.size();
    }
    else
    {
        size_t longest = 0u, run = 0u;
        for (const auto ch : selected)
        {
            run     = ch == L'`' ? run + 1u : 0u;
            longest = (std::max)(longest, run);
        }
        const std::wstring fence((std::max)(size_t{3u}, longest + 1u), L'`');
        replacement += fence;
        replacement += codeLanguage;
        replacement += eol;
        bodyStart = before.Start() + replacement.size();
        replacement += selected;
        bodyEnd = before.Start() + replacement.size();
        if (! trailingBreaks(selected))
            replacement += eol;
        replacement += fence;
        if (before.End() == text.size() && trailingBreaks(selected))
            replacement += eol;
    }
    if (before.End() < text.size())
        for (auto count = trailingBreaks(replacement) + leadingBreaks(text.substr(before.End())); count < 2u; ++count)
            replacement += eol;
    if (replacement.size() > RichText::Document::MaximumUnits - (text.size() - selected.size()))
        return false;
    const RichText::SourceEdit edit{{before.Start(), before.End()}, replacement};
    const RichText::Selection after = before.anchor <= before.caret ? RichText::Selection{bodyStart, bodyEnd} : RichText::Selection{bodyEnd, bodyStart};
    return ApplySourceEdits(source, revision, std::span(&edit, 1u), after);
}
bool RichTextEditor::ApplySourceEdits(const RichText::SourceSnapshot& expectedSource,
                                      uint64_t expectedRevision,
                                      std::span<const RichText::SourceEdit> edits,
                                      RichText::Selection after)
{
    if (! Editable())
        return false;
    bool changed{};
    if (RichText::TryApplySourceEdits(_state->document, expectedSource, expectedRevision, edits, after, changed) != RichText::SourceResult::Success)
        return false;
    _state->sourceCaretSite = RichText::MarkdownNoNode;
    Changed(changed);
    return changed;
}
std::optional<RichTextSourceMove> RichTextEditor::BeginSourceMove() noexcept
{
    const auto selection = GetSelection();
    if (! Editable() || MarkdownCommandInputBlocked(GetHost(), this) || selection.Start() == selection.End())
        return std::nullopt;
    RichTextSourceMove move;
    move._owner          = this;
    move._lifetime       = GetLifetimeToken();
    move._source         = Snapshot();
    move._selection      = selection;
    move._revision       = Revision();
    move._selectionEpoch = _state->document._selectionEpoch;
    move._binding        = _state->bindingRevision;
    move._gestureEpoch   = ++_state->sourceMoveEpoch;
    return move;
}
void RichTextEditor::CancelSourceMove() noexcept
{
    ++_state->sourceMoveEpoch;
}
void RichTextEditor::SetOnSourceDragRequested(std::function<void(const RichTextSourceMove&, std::wstring_view)> callback)
{
    const Failure::Scope failureScope;
    auto next = callback ? std::make_shared<const std::function<void(const RichTextSourceMove&, std::wstring_view)>>(std::move(callback)) : nullptr;
    _state->onSourceDragRequested.swap(next);
    CancelSourceMove();
}
bool RichTextEditor::MoveSelectedSource(const RichTextSourceMove& move, size_t destination)
{
    if (move._owner != this || move._lifetime.expired() || ! Editable() || MarkdownCommandInputBlocked(GetHost(), this) || Revision() != move._revision ||
        _state->bindingRevision != move._binding || _state->document._selectionEpoch != move._selectionEpoch || _state->sourceMoveEpoch != move._gestureEpoch ||
        ! Snapshot().IsSameRevision(move._source) || GetSelection() != move._selection)
        return false;
    const auto first = move._selection.Start(), last = move._selection.End();
    if (first == last || destination > move._source.Length() || (destination >= first && destination <= last) || ! move._source.IsBoundary(first) ||
        ! move._source.IsBoundary(last) || ! move._source.IsBoundary(destination))
        return false;
    const auto text = move._source.Slice(first, last);
    const RichText::SourceEdit remove{{first, last}, {}};
    const RichText::SourceEdit insert{{destination, destination}, text};
    const std::array edits = destination < first ? std::array{insert, remove} : std::array{remove, insert};
    const auto target      = destination < first ? destination : destination - (last - first);
    return ApplySourceEdits(move._source, move._revision, edits, {target, target + text.size()});
}
bool RichTextEditor::CompleteExternalSourceMove(const RichTextSourceMove& move)
{
    if (move._owner != this || move._lifetime.expired() || ! Editable() || MarkdownCommandInputBlocked(GetHost(), this) || Revision() != move._revision ||
        _state->bindingRevision != move._binding || _state->document._selectionEpoch != move._selectionEpoch || _state->sourceMoveEpoch != move._gestureEpoch ||
        ! Snapshot().IsSameRevision(move._source) || GetSelection() != move._selection)
        return false;
    const auto first = move._selection.Start(), last = move._selection.End();
    if (first == last || ! move._source.IsBoundary(first) || ! move._source.IsBoundary(last))
        return false;
    const RichText::SourceEdit remove{{first, last}, {}};
    return ApplySourceEdits(move._source, move._revision, std::span(&remove, 1u), {first, first});
}
void RichTextEditor::SetSearchQuery(std::wstring_view query, RichText::SourceSearchOptions options)
{
    if (TrySetSearchQuery(query, options) != RichText::SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
}
RichText::SourceResult RichTextEditor::TrySetSearchQuery(std::wstring_view query, RichText::SourceSearchOptions options)
{
    const Failure::Scope failureScope;
    if (query.size() > RichText::Document::MaximumUnits)
        return RichText::SourceResult::CapacityExceeded;
    if (! RichText::IsValidSourceUtf16(query))
        return RichText::SourceResult::InvalidSource;
    std::wstring staged(query);
    _state->searchQuery.swap(staged);
    _state->searchOptions = options;
    return RichText::SourceResult::Success;
}
void RichTextEditor::SetSearchShortcutsEnabled(bool enabled) noexcept
{
    // Read by the next key.
    Assign(_state->searchShortcutsEnabled, enabled, Affects::None);
}
void RichTextEditor::SetOnFindRequested(std::function<void()> callback)
{
    const Failure::Scope failureScope;
    auto next = callback ? std::make_shared<const std::function<void()>>(std::move(callback)) : nullptr;
    _state->onFindRequested.swap(next);
}
void RichTextEditor::SetMarkdownShortcutsEnabled(bool enabled) noexcept
{
    // Read by the next key.
    Assign(_state->markdownShortcutsEnabled, enabled, Affects::None);
}
void RichTextEditor::SetAutoPairEnabled(bool enabled) noexcept
{
    // Any call ends the pending typing run, as before; the flag is read by the next character.
    _state->autoFormatRun.reset();
    _state->smartTypingSite.reset();
    Assign(_state->autoPairEnabled, enabled, Affects::None);
}
bool RichTextEditor::IsAutoPairEnabled() const noexcept
{
    return _state->autoPairEnabled;
}
void RichTextEditor::SetSmartTypographyEnabled(bool enabled) noexcept
{
    // Any call ends the pending typing site, as before; the flag is read by the next character.
    _state->smartTypingSite.reset();
    Assign(_state->smartTypographyEnabled, enabled, Affects::None);
}
bool RichTextEditor::IsSmartTypographyEnabled() const noexcept
{
    return _state->smartTypographyEnabled;
}
void RichTextEditor::SetMarkdownAutoFormatEnabled(bool enabled) noexcept
{
    // Any call ends the pending auto-format run, as before; the flag is read by the next character.
    _state->autoFormatRun.reset();
    Assign(_state->markdownAutoFormatEnabled, enabled, Affects::None);
}
bool RichTextEditor::IsMarkdownAutoFormatEnabled() const noexcept
{
    return _state->markdownAutoFormatEnabled;
}
void RichTextEditor::SetOnLinkEditRequested(std::function<void()> callback)
{
    const Failure::Scope failureScope;
    auto next = callback ? std::make_shared<const std::function<void()>>(std::move(callback)) : nullptr;
    _state->onLinkEditRequested.swap(next);
}
bool RichTextEditor::SelectSourceMatch(std::wstring_view query, bool backwards, RichText::SourceSearchOptions options)
{
    if (! IsEnabled() || ! RichText::IsValidSourceUtf16(query))
        return false;
    if (auto* host = GetHost(); host && host->GetFocusControl() == this)
    {
        NativeTextInputState input{.text = std::wstring(0u, L' '), .compositionClauseBoundaries = std::vector<size_t>(0u)};
        const bool available = host->TryReadNativeTextInputState(this, input);
        if ((host->HasActiveNativeTextInputSession() && ! available) || (available && (input.compositionStartIndex || input.compositionEndIndex)))
            return false;
    }
    std::vector<RichText::MarkdownRange> matches(0u);
    if (RichText::TryFindInSource(Snapshot(), query, matches, options) != RichText::SourceResult::Success)
        return false;
    if (matches.empty())
        return false;
    const auto selection = GetSelection();
    auto index           = backwards ? matches.size() - 1u : 0u;
    if (backwards)
    {
        for (size_t i = matches.size(); i > 0u; --i)
            if (matches[i - 1u].last <= selection.Start())
            {
                index = i - 1u;
                break;
            }
    }
    else
        for (size_t i = 0u; i < matches.size(); ++i)
            if (matches[i].first >= selection.End())
            {
                index = i;
                break;
            }
    SetSelection({matches[index].first, matches[index].last});
    return true;
}
size_t RichTextEditor::ReplaceAllSourceMatches(std::wstring_view query, std::wstring_view replacement, RichText::SourceSearchOptions options)
{
    if (! Editable())
        return 0u;
    if (auto* host = GetHost(); host && host->GetFocusControl() == this)
    {
        NativeTextInputState input{.text = std::wstring(0u, L' '), .compositionClauseBoundaries = std::vector<size_t>(0u)};
        const bool available = host->TryReadNativeTextInputState(this, input);
        if ((host->HasActiveNativeTextInputSession() && ! available) || (available && (input.compositionStartIndex || input.compositionEndIndex)))
            return 0u;
    }
    if (replacement.size() > RichText::Document::MaximumUnits || ! RichText::IsValidSourceUtf16(replacement) || ! RichText::IsValidSourceUtf16(query))
        return 0u;
    const auto source   = Snapshot();
    const auto revision = Revision();
    std::vector<RichText::MarkdownRange> matches(0u);
    if (RichText::TryFindInSource(source, query, matches, options) != RichText::SourceResult::Success)
        return 0u;
    if (matches.empty())
        return 0u;
    std::vector<RichText::SourceEdit> edits(0u);
    edits.reserve(matches.size());
    for (const auto range : matches)
        edits.push_back({range, replacement});
    const auto end = matches.front().first + replacement.size();
    return ApplySourceEdits(source, revision, edits, {end, end}) ? matches.size() : 0u;
}
bool RichTextEditor::ReplaceSelectedSourceMatch(std::wstring_view query, std::wstring_view replacement, RichText::SourceSearchOptions options)
{
    if (! Editable())
        return false;
    if (auto* host = GetHost(); host && host->GetFocusControl() == this)
    {
        const auto composition = host->GetNativeTextCompositionActive(this);
        if ((host->HasActiveNativeTextInputSession() && ! composition) || composition.value_or(false))
            return false;
    }
    if (replacement.size() > RichText::Document::MaximumUnits || ! RichText::IsValidSourceUtf16(replacement) || ! RichText::IsValidSourceUtf16(query))
        return false;
    const auto source    = Snapshot();
    const auto revision  = Revision();
    const auto selection = GetSelection();
    std::vector<RichText::MarkdownRange> matches(0u);
    if (RichText::TryFindInSource(source, query, matches, options) != RichText::SourceResult::Success)
        return false;
    const auto found = std::ranges::find(matches, RichText::MarkdownRange{selection.Start(), selection.End()});
    if (found == matches.end())
        return false;
    const RichText::SourceEdit edit{*found, replacement};
    const auto end = found->first + replacement.size();
    return ApplySourceEdits(source, revision, std::span(&edit, 1u), {end, end});
}
RichText::MarkdownCommandStatus RichTextEditor::ApplyMarkdownCommand(const RichText::MarkdownCommandPlan& plan)
{
    using namespace RichText;
    if (! Editable() || ! _state->markdownRendering || _state->mode != ViewMode::Rich || _state->sourceEditing)
        return MarkdownCommandStatus::Unavailable;
    const auto syntax = GetMarkdownSyntax();
    if (! syntax)
        return MarkdownCommandStatus::Unavailable;
    if (syntax != plan.Syntax())
        return MarkdownCommandStatus::Unavailable;
    if (MarkdownCommandInputBlocked(GetHost(), this))
        return MarkdownCommandStatus::Unavailable;
    auto site = MarkdownNoNode;
    if (plan.AfterCell() != MarkdownNoNode)
    {
        auto* host           = GetHost();
        const auto* geometry = _state->layout.SemanticGeometry();
        if (! host || ! LayoutIsCurrent(*host) || ! geometry)
            return MarkdownCommandStatus::Unavailable;
        site = geometry->SourceSiteForSyntaxNode(plan.AfterCell());
    }
    bool changed{};
    if (RichText::TryApplyMarkdownCommand(_state->document, plan, changed) != RichText::SourceResult::Success)
        return MarkdownCommandStatus::Unavailable;
    if (! plan.IsApplicable())
        return MarkdownCommandStatus::Unavailable;
    _state->sourceCaretSite = changed ? MarkdownNoNode : site;
    Changed(changed);
    // Changed may have retired this owner or undone the transaction. No member
    // access follows it; the result describes this committed attempt.
    return changed ? MarkdownCommandStatus::Changed : MarkdownCommandStatus::Unchanged;
}
RichText::SourceResult RichTextEditor::TryBuildCurrentMarkdownCommand(const RichText::MarkdownCommandRequest& request,
                                                                      const std::shared_ptr<const RichText::MarkdownSyntax>& syntax,
                                                                      std::optional<RichText::MarkdownCommandPlan>& output) const
{
    using namespace RichText;
    auto resolved = request;
    std::wstring imageDestination(0u, L' ');
    if (request.command == MarkdownCommand::InsertImage)
        if (const auto reference = RichText::Detail::BuildMarkdownFileReference(_state->documentFilePath, request.destination))
        {
            const auto marker = reference->rfind(L"](");
            if (marker == reference->npos || reference->empty() || reference->back() != L')')
                return SourceResult::InvalidSource;
            imageDestination.assign(*reference, marker + 2u, reference->size() - marker - 3u);
            resolved.destination = imageDestination;
        }
    if (resolved.targetCell == MarkdownNoNode &&
        ((request.command >= MarkdownCommand::InsertTableRow && request.command <= MarkdownCommand::PreviousTableCell) ||
         (request.command >= MarkdownCommand::SetTableAlignment && request.command <= MarkdownCommand::MoveTableColumnRight) ||
         request.command == MarkdownCommand::InsertTableRowAbove || request.command == MarkdownCommand::InsertTableColumnRight))
        if (auto* host = GetHost(); host && LayoutIsCurrent(*host))
            if (const auto* geometry = _state->layout.SemanticGeometry())
            {
                const auto node = geometry->SourceSyntaxNode(GetSelection().caret, _state->sourceCaretSite);
                if (node < syntax->Nodes().size() && syntax->Nodes()[node].block.kind == MarkdownBlockKind::TableCell)
                    resolved.targetCell = node;
            }
    return TryBuildMarkdownCommand(Snapshot(), Revision(), syntax, GetSelection(), resolved, output);
}
RichText::MarkdownCommandStatus RichTextEditor::ExecuteMarkdownCommand(const RichText::MarkdownCommandRequest& request)
{
    using namespace RichText;
    if (! Editable() || ! _state->markdownRendering || _state->mode != ViewMode::Rich || _state->sourceEditing)
        return MarkdownCommandStatus::Unavailable;
    const auto syntax = GetMarkdownSyntax();
    if (! syntax)
        return MarkdownCommandStatus::Unavailable;
    std::optional<MarkdownCommandPlan> plan;
    if (TryBuildCurrentMarkdownCommand(request, syntax, plan) != SourceResult::Success)
        return MarkdownCommandStatus::Unavailable;
    return ApplyMarkdownCommand(plan.value());
}
bool RichTextEditor::PrepareMarkdownCommandState(const RichText::MarkdownCommandRequest& request)
{
    using namespace RichText;
    if (request.text.size() > Document::MaximumUnits || request.destination.size() > Document::MaximumUnits || request.title.size() > Document::MaximumUnits)
        return false;
    if (! Editable() || ! _state->markdownRendering || _state->mode != ViewMode::Rich || _state->sourceEditing || MarkdownCommandInputBlocked(GetHost(), this))
        return false;
    const auto document = GetSemanticDocument();
    const auto syntax   = GetMarkdownSyntax();
    if (! document || ! syntax || document->Syntax() != syntax)
        return false;
    std::optional<MarkdownCommandPlan> plan;
    if (TryBuildCurrentMarkdownCommand(request, syntax, plan) != SourceResult::Success)
        return false;
    const auto source           = Snapshot();
    auto next                   = std::make_unique<State::PreparedCommandState>(request, source, syntax);
    const auto* host            = GetHost();
    next->host                  = host;
    next->layoutCurrent         = host && LayoutIsCurrent(*host);
    next->geometry              = next->layoutCurrent ? _state->layout.SemanticGeometry() : nullptr;
    next->revision              = Revision();
    next->selectionEpoch        = _state->document._selectionEpoch;
    next->bindingRevision       = _state->bindingRevision;
    next->imageLocationRevision = _state->imageLocationRevision;
    next->sourceCaretSite       = _state->sourceCaretSite;
    next->available             = plan->IsApplicable() && (plan->AfterCell() == MarkdownNoNode || (next->layoutCurrent && next->geometry));
    _state->preparedCommand.swap(next);
    return true;
}
std::optional<RichText::MarkdownCommandState> RichTextEditor::QueryMarkdownCommandState(const RichText::MarkdownCommandRequest& request) const noexcept
{
    using namespace RichText;
    _state->lastListStateAncestorSteps = 0u;
    if (static_cast<unsigned>(request.command) > static_cast<unsigned>(MarkdownCommand::InsertTableColumnRight))
        return std::nullopt;
    MarkdownCommandState result;
    if (! Editable() || ! _state->markdownRendering || _state->mode != ViewMode::Rich || _state->sourceEditing)
    {
        result.available = false;
        return result;
    }
    const bool inputBlocked = MarkdownCommandInputBlocked(GetHost(), this);
    const auto document     = GetSemanticDocument();
    if (! document)
    {
        if (! inputBlocked)
            return std::nullopt;
        result.available = false;
        return result;
    }
    const auto selection = GetSelection();
    const auto noteOwner = FindCommandFootnoteOwner(*document->Syntax(), selection);
    if (! noteOwner || request.text.size() > Document::MaximumUnits || request.destination.size() > Document::MaximumUnits ||
        request.title.size() > Document::MaximumUnits)
    {
        result.available = false;
        return result;
    }
    if (request.command == MarkdownCommand::JoinBackward || request.command == MarkdownCommand::JoinForward)
    {
        bool simpleApplicable = false;
        const auto leaf       = FindJoinLeaf(*document->Syntax(), selection, request.command == MarkdownCommand::JoinBackward, &simpleApplicable);
        if (! leaf)
            result.available = false;
        else if (simpleApplicable)
            result.available = ! inputBlocked;
    }
    if (request.command == MarkdownCommand::SetHeading)
        result.available = ! inputBlocked && CanSetHeading(*document->Syntax(), selection, request.headingLevel);
    if (request.command == MarkdownCommand::ExitCodeBlock || request.command == MarkdownCommand::SetCodeLanguage ||
        request.command == MarkdownCommand::InsertMath || request.command == MarkdownCommand::InsertThematicBreak ||
        request.command == MarkdownCommand::InsertEscapedText)
    {
        const bool applicable =
            request.command == MarkdownCommand::ExitCodeBlock       ? FindExitCodeBlock(*document->Syntax(), selection).has_value()
            : request.command == MarkdownCommand::SetCodeLanguage   ? FindCodeLanguageTarget(*document->Syntax(), selection, request.text).has_value()
            : request.command == MarkdownCommand::InsertMath        ? CanInsertMath(*document->Syntax(), selection, request.text, request.mathDisplay)
            : request.command == MarkdownCommand::InsertEscapedText ? CanInsertEscapedText(*document->Syntax(), selection, request.text)
                                                                    : CanInsertThematicBreak(*document->Syntax(), selection);
        result.available = ! inputBlocked && applicable;
    }
    auto first = selection.Start(), last = selection.End();
    if (first == last && first != 0u)
        --first;
    if (first == last)
        ++last;
    unsigned flag = 0u;
    if (request.command == MarkdownCommand::ToggleStyle)
        switch (request.style)
        {
            case MarkdownTextStyle::Strong: flag = Bold; break;
            case MarkdownTextStyle::Emphasis: flag = Italic; break;
            case MarkdownTextStyle::Strikethrough: flag = Strike; break;
            case MarkdownTextStyle::Code: flag = Code; break;
            default: return std::nullopt;
        }
    bool seen = false, yes = false, no = false;
    unsigned heading  = 0u;
    bool mixedHeading = false;
    for (const auto& run : document->SourceRuns())
    {
        if (run.start >= last)
            break;
        if (run.start + run.length <= first)
            continue;
        if (! seen)
            heading = run.heading;
        else if (heading != run.heading)
            mixedHeading = true;
        seen = true;
        if (flag && (run.flags & flag))
            yes = true;
        else if (flag)
            no = true;
    }
    result.headingLevel = mixedHeading ? 0u : heading;
    result.listKind     = UniformListKind(*document->Syntax(), first, last, _state->lastListStateAncestorSteps);
    if (request.command == MarkdownCommand::SetHeading)
    {
        result.active = seen && ! mixedHeading && heading == request.headingLevel;
        result.mixed  = mixedHeading;
    }
    else if (flag)
    {
        result.active = yes && ! no;
        result.mixed  = yes && no;
    }
    else if (request.command == MarkdownCommand::SetList)
    {
        result.active = result.listKind && result.listKind.value() == request.listKind;
        result.mixed  = ! result.listKind;
    }
    // The planner also validates completed edits against note prefixes; a
    // positive result is unknown until that proof is shared with this query.
    if (noteOwner.value() != MarkdownNoNode && result.available == std::optional<bool>{true})
        result.available.reset();
    if (inputBlocked ||
        ((request.command == MarkdownCommand::InsertParagraph || request.command == MarkdownCommand::InsertHardBreak) &&
         ! IsSingleLineCommandSelection(*document->Syntax(), selection)) ||
        ((request.command != MarkdownCommand::SetList || ! request.listStart || request.listStart.value() <= 999999999u) &&
         ! IsCommandFeatureEnabled(*document->Syntax(), request.command, request.style, request.listKind)))
        result.available = false;
    else if (const auto* prepared = _state->preparedCommand.get();
             prepared && prepared->Matches(request) && prepared->syntax == document->Syntax() && prepared->revision == Revision() &&
             prepared->selectionEpoch == _state->document._selectionEpoch && prepared->source.IsSameRevision(Snapshot()) &&
             prepared->bindingRevision == _state->bindingRevision && prepared->imageLocationRevision == _state->imageLocationRevision &&
             prepared->sourceCaretSite == _state->sourceCaretSite && prepared->host == GetHost())
    {
        const auto* host         = GetHost();
        const bool layoutCurrent = host && LayoutIsCurrent(*host);
        const auto* geometry     = layoutCurrent ? _state->layout.SemanticGeometry() : nullptr;
        if (prepared->layoutCurrent == layoutCurrent && prepared->geometry == geometry)
            result.available = prepared->available;
    }
    return result;
}
bool RichTextEditor::Undo()
{
    if (! Editable() || ! _state->document.Undo())
        return false;
    Changed(true);
    return true;
}
bool RichTextEditor::Redo()
{
    if (! Editable() || ! _state->document.Redo())
        return false;
    Changed(true);
    return true;
}
bool RichTextEditor::CanUndo() const noexcept
{
    return _state->document.CanUndo();
}
bool RichTextEditor::CanRedo() const noexcept
{
    return _state->document.CanRedo();
}
bool RichText::TokenizeBuiltinCode(std::wstring_view language, std::wstring_view text, std::vector<CodeToken>& tokens)
{
    return Detail::TokenizeCode(language, text, tokens);
}
void RichTextEditor::SetCodeTokenizer(RichText::CodeTokenizer tokenizer)
{
    const Failure::Scope failureScope;
    if (! tokenizer && ! _state->codeTokenizer)
        return;
    // Reinstalling a callback lets its owner refresh colouring after its token rules change.
    auto next = tokenizer ? std::make_shared<const RichText::CodeTokenizer>(std::move(tokenizer)) : nullptr;
    _state->codeTokenizer.swap(next);
    _state->codeInkState.Clear();
    _state->codeInkState.cursor = 0u;
    RequestVisualContentPreparation(false);
    // The code colouring cleared above shows at the next paint, and that paint prepares the new one: ask for it.
    RequestInvalidate();
}
void RichTextEditor::SetHtmlPasteConverter(std::function<std::optional<std::wstring>(std::wstring_view)> converter)
{
    const Failure::Scope failureScope;
    auto next = converter ? std::make_shared<const std::function<std::optional<std::wstring>(std::wstring_view)>>(std::move(converter)) : nullptr;
    _state->htmlPasteConverter.swap(next);
}
void RichTextEditor::SetBitmapPasteHandler(std::function<std::optional<std::wstring>(std::span<const std::byte>, bool)> handler)
{
    const Failure::Scope failureScope;
    auto next = handler ? std::make_shared<const std::function<std::optional<std::wstring>(std::span<const std::byte>, bool)>>(std::move(handler)) : nullptr;
    _state->bitmapPasteHandler.swap(next);
}
bool RichTextEditor::HasBitmapPasteHandler() const noexcept
{
    return bool(_state->bitmapPasteHandler);
}
bool RichTextEditor::HasHtmlPasteConverter() const noexcept
{
    return bool(_state->htmlPasteConverter);
}
void RichTextEditor::SetOnCodeCopyRequested(std::function<void(std::wstring_view)> callback, std::wstring accessibleName)
{
    if (TrySetOnCodeCopyRequested(std::move(callback), std::move(accessibleName)) != RichText::SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
}
RichText::SourceResult RichTextEditor::TrySetOnCodeCopyRequested(std::function<void(std::wstring_view)> callback, std::wstring accessibleName)
{
    return ConfigureCodeCopy(std::move(callback), std::move(accessibleName), false);
}
RichText::SourceResult RichTextEditor::TrySetNativeCodeCopy(std::wstring accessibleName)
{
    const bool enabled = ! accessibleName.empty();
    return ConfigureCodeCopy({}, std::move(accessibleName), enabled);
}
RichText::SourceResult RichTextEditor::ConfigureCodeCopy(std::function<void(std::wstring_view)> callback, std::wstring accessibleName, bool native)
{
    const Failure::Scope failureScope;
    const bool enabled = native || callback;
    if (enabled && (accessibleName.empty() || accessibleName.size() > 1024u || ! RichText::IsValidUtf16(accessibleName)))
        return RichText::SourceResult::InvalidArgument;
    auto next                    = callback ? std::make_shared<const std::function<void(std::wstring_view)>>(std::move(callback)) : nullptr;
    const bool visibilityChanged = enabled != _state->HasCodeCopy();
    const bool labelChanged      = _state->codeCopyAccessibleName != accessibleName;
    const bool nativeChanged     = _state->nativeCodeCopy != native;
    _state->nativeCodeCopy       = native;
    _state->onCodeCopyRequested.swap(next);
    _state->codeCopyAccessibleName.swap(accessibleName);
    ++_state->codeCopyRevision;
    _state->ClearCodeCopyInteraction();
    if (visibilityChanged || labelChanged || nativeChanged)
        RetireSemanticAccessibility();
    if (visibilityChanged)
        RetireLayout();
    if (visibilityChanged || labelChanged || nativeChanged)
        RequestInvalidate(); // Scheduling may retire the owner.
    return RichText::SourceResult::Success;
}
std::wstring_view RichTextEditor::GetCodeCopyAccessibleName() const noexcept
{
    return _state->HasCodeCopy() ? std::wstring_view(_state->codeCopyAccessibleName) : std::wstring_view{};
}
size_t RichTextEditor::CodeCopyElementAt(const ControlHost& host, D2D1_POINT_2F point) const noexcept
{
    const auto viewport = TextViewport();
    if (! IsEnabled() || ! IsVisible() || ! _state->HasCodeCopy() || _state->appearance.markdownPresentation != RichText::MarkdownPresentationStyle::Subtle ||
        point.x < viewport.left || point.x >= viewport.right || point.y < viewport.top || point.y >= viewport.bottom || ! GetAcknowledgedSemanticDocument(host))
        return RichText::MarkdownNoNode;
    return _state->layout.SemanticGeometry()->CodeBlockAt(point.x - viewport.left - HorizontalTranslation(), point.y - viewport.top + _state->scrollDip);
}
std::optional<D2D1_RECT_F> RichTextEditor::GetSemanticCodeCopyBounds(const ControlHost& host, size_t element) const noexcept
{
    const auto document = GetAcknowledgedSemanticDocument(host);
    if (! document || ! _state->HasCodeCopy() || _state->appearance.markdownPresentation != RichText::MarkdownPresentationStyle::Subtle ||
        document->Syntax()->SourceRegion() || ! RichText::Detail::IsCodeBlock(*document, element))
        return std::nullopt;
    std::optional<D2D1_RECT_F> frame;
    if (FAILED(_state->layout.SemanticGeometry()->TryElementBounds(element, frame)))
        return std::nullopt;
    auto bounds = frame ? RichText::Detail::CodeCopyBounds(*frame, IsRightToLeft()) : std::nullopt;
    if (! bounds)
        return std::nullopt;
    const auto viewport = TextViewport();
    bounds->left += viewport.left + HorizontalTranslation();
    bounds->right += viewport.left + HorizontalTranslation();
    bounds->top += viewport.top - _state->scrollDip;
    bounds->bottom += viewport.top - _state->scrollDip;
    return bounds;
}
HRESULT RichTextEditor::InvokeSemanticCodeCopy(ControlHost& host, const std::shared_ptr<const RichText::SemanticDocument>& document, size_t element) noexcept
{
    const Failure::Scope entryFailureScope;
    try
    {
        if (! IsEnabled() || ! IsVisible() || ! _state->HasCodeCopy() ||
            _state->appearance.markdownPresentation != RichText::MarkdownPresentationStyle::Subtle || ! document ||
            GetAcknowledgedSemanticDocument(host) != document || document->Syntax()->SourceRegion() || ! RichText::Detail::IsCodeBlock(*document, element))
            return UIA_E_ELEMENTNOTAVAILABLE;
        const auto text = CodeCopyText(*document, document->Elements()[element]);
        if (const auto callback = _state->onCodeCopyRequested)
        {
            const Failure::Scope callbackFailureScope;
            (*callback)(text);
            return S_OK; // The callback may retire this owner.
        }
        const auto lifetime = GetLifetimeToken();
        const auto revision = _state->codeCopyRevision;
        const bool copied   = host.CopyTextToClipboard(text);
        if (! lifetime.expired() && GetHost() == &host && _state->codeCopyRevision == revision && IsEnabled() && IsVisible() &&
            GetAcknowledgedSemanticDocument(host) == document)
        {
            _state->codeCopyFeedback.reset();
            if (copied)
            {
                // A mark being drawn is a movement, as the Checkbox's: whole at once where the policy refuses movements.
                const bool animate       = Detail::ThemeMotionPolicy(host.GetTheme()).Allows(MotionClass::Spatial);
                _state->codeCopyFeedback = State::CodeCopyFeedback{element, host.GetAnimationTickMs(), animate ? 0.f : 1.f};
                if (animate)
                    host.RequestAnimation(*this);
            }
            if (! lifetime.expired() && GetHost() == &host)
                RequestInvalidate();
        }
        return copied ? S_OK : E_FAIL;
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
void RichTextEditor::SetOnTextChanged(std::function<void()> callback)
{
    const Failure::Scope failureScope;
    _state->onTextChanged = callback ? std::make_shared<const std::function<void()>>(std::move(callback)) : nullptr;
}
void RichTextEditor::SetOnSelectionChanged(std::function<void()> callback)
{
    const Failure::Scope failureScope;
    auto next                          = callback ? std::make_shared<const std::function<void()>>(std::move(callback)) : nullptr;
    _state->publishedSelection         = GetSelection();
    _state->publishedSelectionGesture  = _state->IsPointerDragActive();
    _state->publishedSelectionRevision = Revision();
    _state->onSelectionChanged.swap(next);
}
std::optional<RichTextScrollInfo> RichTextEditor::GetScrollInfo() const noexcept
{
    const auto* host = GetHost();
    if (! host || ! IsVisible() || ! LayoutIsCurrent(*host))
        return std::nullopt;
    const auto viewport = TextViewport();
    return RichTextScrollInfo{_state->scrollDip, std::max(0.0f, viewport.bottom - viewport.top), _state->layout.Height()};
}
void RichTextEditor::SetOnScrollChanged(std::function<void(float)> callback)
{
    const Failure::Scope failureScope;
    auto next                  = callback ? std::make_shared<const std::function<void(float)>>(std::move(callback)) : nullptr;
    _state->publishedScrollDip = _state->scrollDip;
    _state->onScrollChanged.swap(next);
}
void RichTextEditor::PublishScrollChanged() noexcept
{
    const float offset = _state->scrollDip;
    if (_state->publishedScrollDip == offset)
        return;
    _state->publishedScrollDip = offset;
    const auto callback        = _state->onScrollChanged;
    if (! callback)
        return;
    try
    {
        const Failure::Scope callbackFailureScope;
        (*callback)(offset);
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
    // The observer may detach or destroy this editor. No owner reads follow.
}
bool RichTextEditor::SetScrollOffsetDip(float offsetDip)
{
    auto* host      = GetHost();
    const auto info = GetScrollInfo();
    if (! info || ! IsEnabled() || ! std::isfinite(offsetDip))
        return false;
    const float offset  = std::clamp(offsetDip, 0.0f, std::max(0.0f, info->contentHeightDip - info->viewportHeightDip));
    _state->revealCaret = false;
    _state->viewportAnchor.reset();
    if (_state->scrollDip == offset)
        return true;
    _state->scrollDip = offset;
    _state->hoveredLink.reset();
    _state->ClearCodeCopyInteraction();
    ++_state->fileDropEpoch;
    const auto lifetime = GetLifetimeToken();
    const auto binding  = _state->bindingRevision;
    host->InvalidateRichTitleTooltip(this);
    if (lifetime.expired() || GetHost() != host || _state->bindingRevision != binding)
        return true;
    host->NotifyTextInputLayoutChanged(this);
    if (lifetime.expired() || GetHost() != host || _state->bindingRevision != binding)
        return true;
    host->RefreshAccessibilitySnapshot();
    if (lifetime.expired() || GetHost() != host || _state->bindingRevision != binding)
        return true;
    if (_state->codeTokenizer ||
        (_state->mode == RichText::ViewMode::Source &&
         (_state->appearance.sourceLineNumbers || _state->appearance.sourceWhitespaceMarks || _state->appearance.colorizeMarkdownSource)))
        RequestVisualContentPreparation(false);
    RequestInvalidate();
    if (! lifetime.expired() && GetHost() == host && _state->bindingRevision == binding)
        PublishScrollChanged();
    return true;
}
std::optional<RichTextHorizontalScrollInfo> RichTextEditor::GetHorizontalScrollInfo() const noexcept
{
    const auto* host = GetHost();
    if (! host || ! LayoutIsCurrent(*host))
        return std::nullopt;
    const auto viewport = TextViewport();
    const float width   = std::max(0.0f, viewport.right - viewport.left);
    return RichTextHorizontalScrollInfo{_state->horizontalScrollDip, width, std::max(width, _state->layout.Width())};
}
void RichTextEditor::SetOnHorizontalScrollChanged(std::function<void(float)> callback)
{
    const Failure::Scope failureScope;
    auto next                            = callback ? std::make_shared<const std::function<void(float)>>(std::move(callback)) : nullptr;
    _state->publishedHorizontalScrollDip = _state->horizontalScrollDip;
    _state->onHorizontalScrollChanged.swap(next);
}
void RichTextEditor::PublishHorizontalScrollChanged() noexcept
{
    const auto offset = _state->horizontalScrollDip;
    if (_state->publishedHorizontalScrollDip == offset)
        return;
    _state->publishedHorizontalScrollDip = offset;
    const auto callback                  = _state->onHorizontalScrollChanged;
    if (! callback)
        return;
    try
    {
        const Failure::Scope callbackFailureScope;
        (*callback)(offset);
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
float RichTextEditor::SourceGutterWidth() const noexcept
{
    const auto& appearance = _state->appearance;
    auto size              = appearance.bodyFontSizeDip > 0.0f ? appearance.bodyFontSizeDip : 18.0f;
    if (appearance.sourceMonospace && appearance.codeFontSizeDip > 0.0f)
        size = appearance.codeFontSizeDip;
    size = std::clamp(size * appearance.zoom, 1.0f, 512.0f);
    // At most 65,537 physical lines fit the source capacity. A stable five-digit
    // lane avoids changing text geometry when a cosmetic label gains a digit.
    return std::max(44.0f, 5.0f * size * 0.75f + 12.0f);
}
float RichTextEditor::HorizontalTranslation() const noexcept
{
    return _state->mode == RichText::ViewMode::Source && IsRightToLeft() ? _state->horizontalScrollDip : -_state->horizontalScrollDip;
}
bool RichTextEditor::SetHorizontalScrollOffsetDip(float offsetDip)
{
    auto* host      = GetHost();
    const auto info = GetHorizontalScrollInfo();
    if (! host || ! info || ! IsEnabled() || ! std::isfinite(offsetDip))
        return false;
    const auto offset   = std::clamp(offsetDip, 0.0f, std::max(0.0f, info->contentWidthDip - info->viewportWidthDip));
    _state->revealCaret = false;
    if (_state->horizontalScrollDip == offset)
        return true;
    _state->horizontalScrollDip = offset;
    _state->hoveredLink.reset();
    ++_state->fileDropEpoch;
    const auto lifetime = GetLifetimeToken();
    const auto binding  = _state->bindingRevision;
    const auto revision = Revision();
    host->InvalidateRichTitleTooltip(this);
    if (lifetime.expired() || GetHost() != host || _state->bindingRevision != binding || Revision() != revision)
        return true;
    host->NotifyTextInputLayoutChanged(this);
    if (lifetime.expired() || GetHost() != host || _state->bindingRevision != binding || Revision() != revision)
        return true;
    host->RefreshAccessibilitySnapshot();
    if (lifetime.expired() || GetHost() != host || _state->bindingRevision != binding || Revision() != revision)
        return true;
    if (_state->mode == RichText::ViewMode::Source &&
        (_state->appearance.sourceLineNumbers || _state->appearance.sourceWhitespaceMarks || _state->appearance.colorizeMarkdownSource))
        RequestVisualContentPreparation(false);
    RequestInvalidate();
    if (! lifetime.expired() && GetHost() == host && _state->bindingRevision == binding && Revision() == revision)
        PublishHorizontalScrollChanged();
    return true;
}
bool RichTextEditor::IsSelectionGestureActive() const noexcept
{
    return _state->IsPointerDragActive();
}
void RichTextEditor::PublishSelectionChanged() noexcept
{
    const auto selection      = GetSelection();
    const auto tableSelection = GetTableCellRange();
    const bool gesture        = _state->IsPointerDragActive();
    const auto revision       = Revision();
    if (_state->publishedSelection == selection && _state->publishedTableSelection == tableSelection && _state->publishedSelectionGesture == gesture &&
        _state->publishedSelectionRevision == revision && _state->publishedSelectionBinding == _state->bindingRevision)
        return;
    // Publish before invoking user code: nested selection changes must see their
    // actual predecessor, and self-replacement cannot invalidate this delegate.
    _state->publishedSelection         = selection;
    _state->publishedTableSelection    = tableSelection;
    _state->publishedSelectionGesture  = gesture;
    _state->publishedSelectionRevision = revision;
    _state->publishedSelectionBinding  = _state->bindingRevision;
    const auto callback                = _state->onSelectionChanged;
    if (! callback)
        return;
    try
    {
        const Failure::Scope callbackFailureScope;
        (*callback)();
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
    // The callback may have destroyed or detached this control. No owner reads.
}
void RichTextEditor::Changed(bool sourceChanged, bool synchronizeTextInput)
{
    if (sourceChanged)
    {
        auto* host          = GetHost();
        const auto lifetime = GetLifetimeToken();
        const auto revision = Revision();
        const auto binding  = _state->bindingRevision;
        if (host)
            host->InvalidateRichTitleTooltip(this);
        if (lifetime.expired() || GetHost() != host || Revision() != revision || _state->bindingRevision != binding)
            return;
    }
    if (sourceChanged)
        _state->sourceInk.CancelPending();
    if (sourceChanged)
        _state->highlights.clear();
    if (sourceChanged)
        _state->decorations.clear();
    if (sourceChanged)
        _state->decorationStatus = RichTextDecorationStatus::None;
    if (sourceChanged)
    {
        ClearTableCellRange();
        if (_state->imageSource)
            _state->images.SuspendForEdit(Snapshot(), *_state->imageSource);
        else
            _state->images.Cancel();
        _state->hoveredLink.reset();
        _state->sourceGuides.CancelPending();
        _state->codeInkState.ClearStaged();
        UpdateSemanticSourceRegion();
        RetireSemanticAccessibility();
        _state->ClearTaskPress();
        _state->ClearCodeCopyInteraction();
        _state->sourceCaretSite = RichText::MarkdownNoNode;
        // Reject stale queries immediately, but retain bounded immutable chunks
        // for the next owner-thread preparation. Host/font/visibility retirement
        // still releases the complete graph through RetireLayout/Clear.
        if (_state->layout.HasPendingPreparation())
            ++_state->cancelledPreparations;
        _state->layout.Invalidate();
        _state->markdown.Cancel();
        _state->semantic.Cancel();
        _state->rejections.semantic.reset();
        _state->rejections.ResetForLayoutChange();
        _state->rejections.markdownCapacity.reset();
        _state->markdownRequestActive = false;
        _state->requestActive         = false;
        _state->preparationSlice      = State::PreparationSlice::Owner; // W10.2: the edit begins a new request
        RequestContentPreparation(false);
        _state->revealCaret = true;
    }
    const auto callback = sourceChanged ? _state->onTextChanged : nullptr;
    const auto lifetime = GetLifetimeToken();
    const auto revision = Revision();
    const auto binding  = _state->bindingRevision;
    const auto* host    = GetHost();
    // A committed source edit may have both callbacks registered. Keep native
    // text-input synchronization and internal selection state current now, but
    // let the consumer derive facts from the committed source before publishing
    // the corresponding selection notification.
    const bool deferSelectionPublication = sourceChanged && callback && _state->onSelectionChanged;
    SelectionChanged(synchronizeTextInput, false, ! deferSelectionPublication);
    // An embedded scheduling callback may itself edit, detach or retire this
    // control. Never publish a superseded notification or touch a retired owner.
    if (lifetime.expired() || GetHost() != host || Revision() != revision || _state->bindingRevision != binding ||
        (callback && _state->onTextChanged != callback))
        return;
    if (callback)
    {
        try
        {
            const Failure::Scope callbackFailureScope;
            (*callback)();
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
    // The text callback may replace its own registration; that must not suppress
    // this source revision's selection event. Source, attachment and owner still
    // have to be the transaction whose notification was deferred.
    if (deferSelectionPublication && ! lifetime.expired() && GetHost() == host && Revision() == revision && _state->bindingRevision == binding)
        PublishSelectionChanged();
}
void RichTextEditor::SelectionChanged(bool synchronizeTextInput, bool preservePreferredCaretX, bool publishSelection, bool revealCaret)
{
    if (_state->tableSelection && _state->tableSelection->selectionEpoch != _state->document._selectionEpoch)
        ClearTableCellRange();
    // Bind a caret affinity chosen for exactly this selection change; any other
    // change leaves the bound affinity stale, which reads as Downstream.
    if (const auto pending = std::exchange(_state->pendingUpstreamCaret, std::nullopt);
        pending && *pending == State::CaretIdentity{Revision(), _state->document._selectionEpoch, _state->bindingRevision, GetSelection().caret})
        _state->upstreamCaret = pending;
    _state->preparedCommand.reset();
    _state->keyboardNavigationDocument.reset();
    _state->keyboardNavigationElement = RichText::MarkdownNoNode;
    ++_state->fileDropEpoch;
    if (_state->sourceEditing)
    {
        const auto range     = _state->sourceEditing->region.source;
        const auto selection = GetSelection();
        if (selection.Start() < range.first || selection.End() > range.last)
        {
            _state->sourceEditing.reset();
            RetireSemanticAccessibility();
            RetireLayout();
        }
    }
    _state->pendingLeadSurrogate  = 0;
    _state->overlaySelectionDirty = true;
    _state->codeCopyFeedback.reset();
    if (! preservePreferredCaretX)
        _state->preferredCaretX.reset();
    _state->revealCaret = revealCaret;
    if (revealCaret)
        _state->viewportAnchor.reset();
    UpdateCaretLinkDisplayRange();
    const auto lifetime = GetLifetimeToken();
    auto* host          = GetHost();
    // Imported previews are synchronized by the host after it publishes its
    // composition ownership marker. Public changes supersede that preview.
    if (synchronizeTextInput && host)
        host->SyncTextInput(this);
    if (lifetime.expired() || GetHost() != host)
        return;
    RequestContentPreparation(false);
    if (lifetime.expired() || GetHost() != host)
        return;
    RequestInvalidate();
    // The caret shows now and, while it blinks, sleeps until each flip; a read-only editor's caret is steady.
    if (! lifetime.expired() && GetHost() == host && host && HasFocus())
        CaretClockAccess::Restart(*host, *this, Editable());
    if (publishSelection && ! lifetime.expired() && GetHost() == host)
        PublishSelectionChanged();
}
D2D1_RECT_F RichTextEditor::TextViewport() const noexcept
{
    const auto bounds      = GetBounds();
    const auto& appearance = _state->appearance;
    const float padding    = appearance.paddingDip < 0.0f ? (IsCompactDensity() ? 6.0f : 8.0f) : appearance.paddingDip;
    auto result            = D2D1::RectF(bounds.left + padding,
                                         bounds.top + padding,
                                         std::max(bounds.left + padding, bounds.right - padding),
                                         std::max(bounds.top + padding, bounds.bottom - padding));
    if (appearance.showVerticalScrollbar)
    {
        constexpr float lane = kScrollbarThicknessDip + 4.0f;
        if (IsRightToLeft())
            result.left = std::min(result.right, result.left + lane);
        else
            result.right = std::max(result.left, result.right - lane);
    }
    if (appearance.maximumTextWidthDip > 0.0f && result.right - result.left > appearance.maximumTextWidthDip)
    {
        result.left += (result.right - result.left - appearance.maximumTextWidthDip) * 0.5f;
        result.right = result.left + appearance.maximumTextWidthDip;
    }
    if (_state->mode == RichText::ViewMode::Source && appearance.sourceLineNumbers)
    {
        const float lane = std::min(SourceGutterWidth(), std::max(0.0f, (result.right - result.left - 1.0f) * 0.5f));
        if (IsRightToLeft())
            result.right -= lane;
        else
            result.left += lane;
    }
    return result;
}
D2D1_RECT_F RichTextEditor::ScrollbarTrack() const noexcept
{
    if (! _state->appearance.showVerticalScrollbar)
        return D2D1::RectF();
    const auto bounds   = GetBounds();
    const auto viewport = TextViewport();
    const auto padding  = _state->appearance.paddingDip < 0.0f ? (IsCompactDensity() ? 6.0f : 8.0f) : _state->appearance.paddingDip;
    const float left    = IsRightToLeft() ? bounds.left + padding : bounds.right - padding - kScrollbarThicknessDip;
    return D2D1::RectF(std::max(bounds.left, left), viewport.top, std::min(bounds.right, left + kScrollbarThicknessDip), viewport.bottom);
}
void RichTextEditor::RetainedCodeLayouts(size_t& entries, uint64_t& bytes) const noexcept
{
    entries = _state->layout.CodeLayoutCacheEntries();
    bytes   = _state->layout.CodeLayoutCacheBytes();
}
void RichTextEditor::ReleaseCodeLayouts() const noexcept
{
    _state->layout.ReleaseCodeLayoutCache();
}
void RichTextEditor::RetireLayout(bool retainGeometry) const noexcept
{
    _state->calloutAccent.reset();
    _state->callouts.reset();
    _state->propertiesInk.reset();
    _state->diagramLabelFill.reset();
    _state->preparedCommand.reset();
    _state->selectionMask.reset();
    _state->squiggle.reset();
    _state->selectionLayer.reset();
    _state->selectionLayerWidth = _state->selectionLayerHeight = 0.0f;
    ++_state->fileDropEpoch;
    _state->overlaySelectionDirty = _state->overlayHighlightsDirty = true;
    if (! _state->decorations.empty())
        _state->decorationStatus = RichTextDecorationStatus::Pending;
    _state->sourceInk.CancelPending();
    _state->sourceGuides.CancelPending();
    _state->codeInkState.ClearStaged();
    _state->hoveredLink.reset();
    _state->caretLink.reset();
    _state->keyboardNavigationDocument.reset();
    _state->keyboardNavigationElement = RichText::MarkdownNoNode;
    _state->ClearTaskPress();
    _state->ClearCodeCopyInteraction();
    if (_state->layout.HasPendingPreparation())
        ++_state->cancelledPreparations;
    if (retainGeometry)
        _state->layout.Invalidate();
    else
        _state->layout.Clear();
    _state->markdown.Cancel();
    _state->semantic.Cancel();
    _state->markdownRequestActive = false;
    _state->requestActive         = false;
    _state->preparationSlice      = State::PreparationSlice::Owner; // W10.2: the next request's first slice runs on the owner
    RequestContentPreparation(false);
    RequestVisualContentPreparation(false);
}
bool RichTextEditor::LayoutIsCurrent(const ControlHost& host) const noexcept
{
    const auto& state   = *_state;
    const auto viewport = TextViewport();
    return GetHost() == &host && state.layout.Ready() && state.layout.Revision() == state.document.Revision() &&
           state.layoutWidth == std::max(1.0f, viewport.right - viewport.left) && state.typographyRevision == host.GetTypographyRevision() &&
           state.resourceGeneration == host.GetResourceGeneration() &&
           (state.mode == RichText::ViewMode::Source || ! state.markdownProfile || GetMarkdownSyntax() || state.HasCurrentMarkdownCapacityRejection());
}
bool RichTextEditor::AcceptsTextInputDuringPreparation() const noexcept
{
    return true; // Source/selection/transactions are independent of glyph preparation.
}
HRESULT RichTextEditor::PrepareOverlayGeometry(ControlHost& host)
{
    auto& state        = *_state;
    const auto& layout = state.layout;
    if (state.appearance.showVerticalScrollbar)
        for (const bool dragging : {false, true})
        {
            const auto visuals = ResolveScrollbarVisuals(host.GetTheme(), false, false, dragging);
            static_cast<void>(host.GetSolidBrush(visuals.track));
            static_cast<void>(host.GetSolidBrush(visuals.thumb));
        }
    if (state.overlaySelectionDirty)
    {
        const auto selection = GetSelection();
        std::vector<D2D1_RECT_F> selected;
        RETURN_IF_FAILED(layout.TrySourceRange(selection.Start(), selection.End(), selected));
        if (const auto range = GetTableCellRange(); range && layout.SemanticGeometry())
        {
            const auto& geometry = *layout.SemanticGeometry();
            const auto& document = geometry.Document();
            const auto first     = TableCellElement(document, range->table, range->firstRow, range->firstColumn);
            const auto last      = TableCellElement(document, range->table, range->lastRow, range->lastColumn);
            if (first != RichText::MarkdownNoNode && last != RichText::MarkdownNoNode)
            {
                const auto a = geometry.ElementBounds(first);
                const auto b = geometry.ElementBounds(last);
                if (a && b)
                    selected.push_back(D2D1::RectF(std::min(a->left, b->left), a->top, std::max(a->right, b->right), b->bottom));
            }
        }
        wil::com_ptr<ID2D1PathGeometry> mask;
        wil::com_ptr<ID2D1Layer> layer = state.selectionLayer;
        const auto viewport            = TextViewport();
        const auto width = std::max(1.0f, viewport.right - viewport.left), height = std::max(1.0f, viewport.bottom - viewport.top);
        if (selected.size() > 1u)
        {
            auto* context = host.GetDeviceContext();
            if (! context)
                return E_UNEXPECTED;
            wil::com_ptr<ID2D1Factory> factory;
            context->GetFactory(factory.put());
            RETURN_IF_FAILED(CountedCreatePathGeometry(factory, mask.put()));
            wil::com_ptr<ID2D1GeometrySink> sink;
            RETURN_IF_FAILED(mask->Open(sink.put()));
            sink->SetFillMode(D2D1_FILL_MODE_WINDING);
            for (const auto& rectangle : selected)
            {
                sink->BeginFigure(D2D1::Point2F(rectangle.left, rectangle.top), D2D1_FIGURE_BEGIN_FILLED);
                sink->AddLine(D2D1::Point2F(rectangle.right, rectangle.top));
                sink->AddLine(D2D1::Point2F(rectangle.right, rectangle.bottom));
                sink->AddLine(D2D1::Point2F(rectangle.left, rectangle.bottom));
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            }
            RETURN_IF_FAILED(sink->Close());
            if (! layer || state.selectionLayerWidth != width || state.selectionLayerHeight != height ||
                state.selectionLayerGeneration != host.GetResourceGeneration())
                RETURN_IF_FAILED(CountedCreateLayer(context, D2D1::SizeF(width, height), layer.put()));
        }
        std::vector<D2D1_RECT_F> composition(0u), conversion(0u);
        NativeTextInputState input{.text = std::wstring(0u, L' '), .compositionClauseBoundaries = std::vector<size_t>(0u)};
        // The composition belongs to the cached document; draw it only over a layout of that same text. A layout of the
        // current revision is compared by revision identity, never by copying the cached document.
        const auto cacheMatchesLayout = [&]
        {
            if (layout.Revision() == Revision())
                return host.NativeTextInputCacheShowsSource(Snapshot());
            return layout.SourceMatches(host.GetNativeTextInputCacheText());
        };
        if (host.TryReadNativeTextInputStateWithoutText(this, input) && input.compositionStartIndex && input.compositionEndIndex && cacheMatchesLayout())
        {
            RETURN_IF_FAILED(layout.TrySourceRange(*input.compositionStartIndex, *input.compositionEndIndex, composition));
            if (input.conversionTargetStartIndex && input.conversionTargetEndIndex)
            {
                RETURN_IF_FAILED(layout.TrySourceRange(*input.conversionTargetStartIndex, *input.conversionTargetEndIndex, conversion));
            }
        }
        state.selectionRectangles.swap(selected);
        state.selectionMask.swap(mask);
        state.selectionLayer.swap(layer);
        state.selectionLayerWidth      = width;
        state.selectionLayerHeight     = height;
        state.selectionLayerGeneration = host.GetResourceGeneration();
        state.compositionRectangles.swap(composition);
        state.conversionRectangles.swap(conversion);
        state.overlaySelectionDirty = false;
    }
    if (state.overlayHighlightsDirty)
    {
        std::vector<State::HighlightRectangle> rectangles(0u);
        std::vector<State::DecorationRectangle> decorations(0u);
        bool decorationCapacityExceeded = false;
        std::vector<RichTextSourceHighlight> normalized(0u);
        std::vector<RichText::MarkdownRange> atomic(0u);
        if (! state.highlights.empty())
            if (const auto* semantic = layout.SemanticGeometry())
            {
                for (const auto& span : semantic->Document().Map().Spans())
                    if (span.primary && (span.kind == RichText::DisplaySpanKind::Transformed || span.kind == RichText::DisplaySpanKind::Object))
                        atomic.push_back(span.source);
                std::ranges::sort(atomic, {}, &RichText::MarkdownRange::first);
            }
        UnionHighlights(state.highlights, atomic, normalized);
        for (const auto& highlight : normalized)
        {
            std::vector<D2D1_RECT_F> mapped;
            RETURN_IF_FAILED(layout.TrySourceRange(highlight.start, highlight.start + highlight.length, mapped));
            for (const auto& rectangle : mapped)
                rectangles.push_back({rectangle, highlight.current});
        }
        std::ranges::sort(rectangles, [](const auto& a, const auto& b) {
            return a.rectangle.top < b.rectangle.top || (a.rectangle.top == b.rectangle.top && a.current < b.current);
        });
        std::vector<float> bottoms(0u);
        bottoms.reserve(rectangles.size());
        float bottom = 0.0f;
        for (const auto& rectangle : rectangles)
        {
            bottom = std::max(bottom, rectangle.rectangle.bottom);
            bottoms.push_back(bottom);
        }
        for (const auto& decoration : state.decorations)
        {
            std::vector<D2D1_RECT_F> mapped;
            RETURN_IF_FAILED(layout.TrySourceRange(decoration.start, decoration.start + decoration.length, mapped));
            if (mapped.size() > state.decorationRectangleLimit - decorations.size())
            {
                decorationCapacityExceeded = true;
                decorations.clear();
                break;
            }
            for (const auto& rectangle : mapped)
                decorations.push_back({rectangle, decoration.kind, decoration.role});
        }
        for (const auto role :
             {RichTextDecorationRole::Accent, RichTextDecorationRole::Subdued, RichTextDecorationRole::Warning, RichTextDecorationRole::Error})
        {
            auto color = DecorationColor(host.GetTheme(), role);
            static_cast<void>(host.GetSolidBrush(color));
            if (! host.GetTheme().highContrast)
            {
                color.a *= .18f;
                static_cast<void>(host.GetSolidBrush(color));
            }
        }
        for (const bool current : {false, true})
        {
            auto color = host.GetTheme().selectionFill;
            color.a *= host.GetTheme().highContrast ? 1.0f : current ? 0.38f : 0.18f;
            static_cast<void>(host.GetSolidBrush(color));
        }
        if (! state.squiggle && std::ranges::any_of(decorations, [](const auto& item) { return item.kind == RichTextDecorationKind::Squiggle; }))
            RETURN_IF_FAILED(PrepareSquiggle(host, state.squiggle));
        state.highlightRectangles.swap(rectangles);
        state.highlightBottoms.swap(bottoms);
        RichText::Detail::PaintIndex decorationIndex;
        decorationIndex.Build(decorations.size(), [&](size_t i) { return decorations[i].rectangle; });
        state.decorationPaintIndex.Swap(decorationIndex);
        state.decorationRectangles.swap(decorations);
        state.decorationStatus       = state.decorations.empty()    ? RichTextDecorationStatus::None
                                       : decorationCapacityExceeded ? RichTextDecorationStatus::CapacityExceeded
                                                                    : RichTextDecorationStatus::Ready;
        state.overlayHighlightsDirty = false;
    }
    return S_OK;
}
void RichTextEditor::CancelContentPreparation() noexcept
{
    _state->images.Cancel();
    _state->sourceInk.Clear();
    _state->sourceGuides.Clear();
    _state->codeInkState.ranges.clear();
    _state->codeInkState.elements.reset();
    RetireLayout();
}
HRESULT RichTextEditor::PrepareMarkdownSyntax()
{
    const Failure::Scope failureScope;
    auto& state = *_state;
    // W10.2: with a borrowed scheduler the owner begins the parse and runs its first slice exactly as without one; only what
    // that slice leaves goes to a work item (State::PreparationSlice). A returned item is reclaimed at this preparation start:
    // its result is published only when it parsed the current request.
    const std::shared_ptr<IWorkScheduler> scheduler = GetHost() ? GetHost()->GetWorkScheduler() : nullptr;
    if (scheduler && ! state.preparationSink)
    {
        state.preparationSink          = std::make_shared<RichText::Detail::PreparationSink>();
        state.preparationSink->context = this;
        state.preparationSink->wake    = [](void* context, const WorkItem& item) noexcept
        {
            auto& editor = *static_cast<RichTextEditor*>(context);
            if (! editor._state->markdown.Holds(item) && ! editor._state->semantic.Holds(item))
                return;
            // The Source view analyses in its visual preparation, the Rich view in its content preparation. The turn is asked
            // for as a cooperative continuation asks for it, not as an invalidation.
            LayoutScopeAccess::ResumeAfterWorkItem(editor, editor._state->mode == RichText::ViewMode::Source);
        };
    }
    const bool needed         = state.markdownProfile && ! GetMarkdownSyntax() && ! state.HasCurrentMarkdownCapacityRejection();
    const bool currentRequest = state.markdownRequestActive && state.markdownRequestRevision == Revision();
    const auto rejectCapacity = [&]()
    {
        state.markdown.Cancel();
        state.markdownRequestActive = false;
        state.semantic.Clear();
        state.rejections.semantic.reset();
        state.rejections.ResetForLayoutChange();
        state.rejections.markdownCapacity.emplace(Snapshot(), Revision(), state.markdownProfile.value());
    };
    // A Begin's admission: nothing when admitted, else what this preparation returns.
    const auto admit = [&](RichText::MarkdownResult admission) -> std::optional<HRESULT>
    {
        if (admission == RichText::MarkdownResult::Success)
        {
            state.markdownRequestRevision = Revision();
            state.markdownRequestActive   = true;
            return std::nullopt;
        }
        state.markdown.Cancel();
        state.markdownRequestActive = false;
        if (admission != RichText::MarkdownResult::CapacityExceeded)
            return E_INVALIDARG;
        rejectCapacity();
        return S_OK;
    };
    std::optional<RichText::MarkdownAdvance> returned;
    if (state.markdown.Away())
    {
        const bool current  = needed && currentRequest && state.markdownItemRevision == Revision();
        const bool replaced = ! state.markdown.BelongsTo(scheduler);
        if (! replaced && ! state.markdown.Returned())
        {
            // Still out. A stale item is stopped: taken back at once unless it runs now. Waiting is reported only while an
            // item is really away, so a completion always follows.
            if (! current)
                state.markdown.Cancel();
            if (state.markdown.Away())
                return needed ? Detail::kContentPreparationWaiting : S_OK;
        }
        else if (const auto outcome = state.markdown.TryReclaim())
        {
            // Completed, or its scheduler was replaced or removed and it does not run now: the parser is home, with the work
            // an unstarted or dropped item took (it continues here or in a new item), or with the executed item's result.
            if (outcome->kind == RichText::Detail::PreparationReturn::Dropped)
                state.preparationSlice = State::PreparationSlice::Cooperative;
            if (outcome->kind == RichText::Detail::PreparationReturn::Executed && current &&
                outcome->advance.status != RichText::MarkdownPreparationStatus::Pending)
                returned = outcome->advance;
        }
        else
        {
            // Its scheduler was replaced or removed while it runs: it finishes alone, and the request begins again here on a
            // fresh parser, which numbers its nodes afresh under a new document identity. A kept disclosure state names a node
            // of the old numbering and could attach to another block of the new one: they are dropped (here, and in a refused
            // adoption that replaced the parser). A successful adoption keeps them: the adopted syntax carries the node identities
            // of the application's parser, which stay stable only while every adoption comes from that same parser. Clear starts
            // over as without a scheduler.
            if (state.markdown.ReclaimOrReplace())
                state.disclosureStates.clear();
            state.markdownRequestActive = false;
        }
    }
    if (! needed)
        return S_OK;
    RichText::MarkdownAdvance advance{};
    state.lastAdvanceMarkdownWork = 0u;
    if (returned)
        advance = *returned; // the owner parsed nothing this turn
    else
    {
        const bool fresh = ! state.markdownRequestActive || state.markdownRequestRevision != Revision() || ! state.markdown.HasPendingPreparation();
        if (fresh)
        {
            // W10.2: a new request (a new revision or region, or one begun again after its parse was cancelled or its parser
            // replaced) runs its first slice on the owner, whatever the request before it spent (decision A of 6 December 2026).
            state.preparationSlice = State::PreparationSlice::Owner;
            // Source mode has usable geometry while this bounded analysis continues.
            const auto admission = state.sourceEditing
                                       ? state.markdown.TryBeginSourceRegion(
                                             Snapshot(), Revision(), state.sourceEditing->region, state.markdownProfile.value(), state.markdownExtensions)
                                       : state.markdown.TryBegin(Snapshot(), Revision(), state.markdownProfile.value(), state.markdownExtensions);
            if (const auto refused = admit(admission))
                return *refused;
        }
        ++state.markdownAdvances;
        const bool lent       = scheduler && state.preparationSink;
        bool submit           = lent && state.preparationSlice == State::PreparationSlice::Scheduler;
        bool ownerSliced      = false;
        const auto ownerSlice = [&]()
        {
            advance                       = state.markdown.Advance();
            state.lastAdvanceMarkdownWork = advance.workUnits;
            ownerSliced                   = true;
        };
        if (! submit)
        {
            ownerSlice();
            // Decision A: the request's first slice ran here; what it left goes to the scheduler at once.
            if (lent && advance.status == RichText::MarkdownPreparationStatus::Pending && state.preparationSlice == State::PreparationSlice::Owner)
            {
                state.preparationSlice = State::PreparationSlice::Scheduler;
                submit                 = true;
            }
        }
        if (submit)
        {
            state.markdownItemRevision = Revision();
            switch (state.markdown.Submit(scheduler, state.preparationSink, GetLifetimeToken()))
            {
                case RichText::Detail::PreparationSubmission::Gone: return S_FALSE;
                case RichText::Detail::PreparationSubmission::Superseded:
                    // Submit changed the editor and took the work back: whatever runs next is a new request.
                    state.preparationSlice = State::PreparationSlice::Owner;
                    return S_FALSE;
                case RichText::Detail::PreparationSubmission::Waiting:
                    ++DxUi::Detail::Work().rich.scheduledWorkItems;
                    // Submit is application code: when it replaced or removed the scheduler, the host's walk found this
                    // editor not yet waiting, so nothing would wake it. The next turn takes the work back instead.
                    return GetHost() && GetHost()->GetWorkScheduler() == scheduler ? Detail::kContentPreparationWaiting : S_FALSE;
                case RichText::Detail::PreparationSubmission::Completed:
                {
                    ++DxUi::Detail::Work().rich.scheduledWorkItems;
                    // Completed inside Submit: Execute has returned or never runs, so the parser is home now.
                    const auto outcome = state.markdown.TryReclaim();
                    if (outcome && outcome->kind == RichText::Detail::PreparationReturn::Executed)
                        advance = outcome->advance;
                    else
                    {
                        state.preparationSlice = State::PreparationSlice::Cooperative;
                        if (! ownerSliced)
                            ownerSlice();
                    }
                    break;
                }
                case RichText::Detail::PreparationSubmission::Refused:
                    state.preparationSlice = State::PreparationSlice::Cooperative;
                    if (! ownerSliced)
                        ownerSlice();
                    break;
            }
        }
    }
    if (advance.status == RichText::MarkdownPreparationStatus::Pending)
        return S_FALSE;
    state.markdownRequestActive = false;
    if (advance.status == RichText::MarkdownPreparationStatus::Failed)
    {
        if (advance.result != RichText::MarkdownResult::CapacityExceeded)
            return E_FAIL;
        rejectCapacity();
    }
    if (state.sourceEditing)
        if (const auto syntax = GetMarkdownSyntax(); syntax && syntax->SourceRegion())
            state.sourceEditing->region = syntax->SourceRegion().value();
    return S_OK;
}
void RichTextEditor::PrepareVisualContent(ControlHost& host) noexcept
{
    const Failure::Scope failureScope;
    if (_state->codeInkState.callbackActive || ! LayoutIsCurrent(host))
        return;
    const auto lifetime = GetLifetimeToken();
    const auto report   = [](HRESULT error, std::wstring_view message) noexcept
    {
        Debug::Perf::Emit(L"RichTextEditor.Cosmetics", L"Optional decoration fallback", 0u, 0u, 0u, error);
        // Expected native/status refusal keeps the already usable text surface.
        if (Diagnostics::sink)
            Diagnostics::sink(L"error", message);
    };
    try
    {
        const auto syntax = _state->mode == RichText::ViewMode::Source ? PrepareMarkdownSyntax() : S_OK;
        // W10.2: a work item's Submit is application code, which may retire this editor or rebind it.
        if (lifetime.expired() || GetHost() != &host)
            return;
        if (syntax == S_OK)
            _state->preparationSlice = State::PreparationSlice::Owner; // the Source view's request is done: the next starts here
        if (FAILED(syntax))
        {
            report(syntax, L"Optional editor source analysis could not be prepared.");
            return;
        }
        const auto document = _state->mode == RichText::ViewMode::Rich && _state->layout.Semantic() ? GetSemanticDocument() : nullptr;
        // A palette change prepares visuals without remeasuring the manuscript.
        if (document)
            _state->PrepareCalloutPalette(host, *document);
        const auto code = PrepareCodeInk(document);
        // A borrowed tokenizer may replace the binding or retire the control.
        if (lifetime.expired() || GetHost() != &host || ! LayoutIsCurrent(host))
            return;
        if (FAILED(code))
        {
            report(code, L"Optional editor code ink could not be prepared.");
            return;
        }
        // W10.2: while a work item parses, the source has no ink to prepare, and its completion asks for this preparation again.
        const bool parsing = syntax == S_FALSE || syntax == Detail::kContentPreparationWaiting;
        const auto source  = parsing ? syntax : PrepareSourceInk();
        if (FAILED(source))
        {
            report(source, L"Optional editor source ink could not be prepared.");
            return;
        }
        const auto guides = PrepareSourceGuides(host);
        if (FAILED(guides))
        {
            report(guides, L"Optional editor source guides could not be prepared.");
            return;
        }
        if (code == S_FALSE || source == S_FALSE || guides == S_FALSE)
            RequestVisualContentPreparation(false);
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
HRESULT RichTextEditor::PrepareContent(ControlHost& host) noexcept
{
    const Failure::Scope failureScope;
    ++DxUi::Detail::Work().rich.preparationTurns;
    auto& state = *_state;
    if (state.codeInkState.callbackActive)
        return LayoutIsCurrent(host) ? S_OK : S_FALSE;
    const auto requestCosmetics = [&]()
    {
        const auto document = state.mode == RichText::ViewMode::Rich && state.codeTokenizer ? GetSemanticDocument() : nullptr;
        const bool code     = document && (state.codeInkState.document != document || ! state.codeInkState.complete || ! CodeInkCoversViewport());
        const auto syntax   = GetMarkdownSyntax();
        const bool analysis = state.mode == RichText::ViewMode::Source && state.markdownProfile && ! syntax && ! state.HasCurrentMarkdownCapacityRejection();
        const bool source   = state.mode == RichText::ViewMode::Source && state.appearance.colorizeMarkdownSource && syntax &&
                              (! state.sourceInk.Current(syntax) || ! SourceInkCoversViewport());
        const bool numbers  = state.mode == RichText::ViewMode::Source && state.appearance.sourceLineNumbers;
        const bool marks    = state.mode == RichText::ViewMode::Source && state.appearance.sourceWhitespaceMarks;
        const auto viewport = TextViewport();
        const auto left = -HorizontalTranslation(), right = left + viewport.right - viewport.left;
        const bool guides = (numbers || marks) && (! state.sourceGuides.Current(Revision(), state.layout.Generation(), numbers, marks) ||
                                                   ! state.sourceGuides.Covers(state.scrollDip, state.scrollDip + viewport.bottom - viewport.top, left, right));
        if (code || source || guides || analysis)
            RequestVisualContentPreparation(false);
    };
    state.lastAdvanceLayouts = state.lastAdvanceBlockSteps = 0u;
    state.lastAdvanceUploadBytes                           = 0u;
    state.lastAdvanceImageWork                             = 0u;
    state.lastAdvanceMarkdownWork                          = 0u;
    state.lastAdvanceSemanticWork                          = 0u;
    const auto rejectNativeObjects                         = [&](std::span<const RichText::Detail::NativeObjectRejection> elements) -> HRESULT
    {
        const auto value = GetSemanticDocument();
        if (value && state.markdownRendering && state.mode == RichText::ViewMode::Rich)
        {
            try
            {
                std::vector<RichText::Detail::NativeSourceFallback> objects(0u);
                if (state.rejections.nativeObjects)
                    objects = state.rejections.nativeObjects->objects;
                bool added           = false;
                const auto hasScript = [&](std::size_t index)
                {
                    if (index >= value->Elements().size())
                        return false;
                    const auto& owner = value->Elements()[index];
                    if (owner.syntaxNode >= value->Syntax()->Nodes().size())
                        return false;
                    const auto kind = value->Syntax()->Nodes()[owner.syntaxNode].block.kind;
                    if (kind != RichText::MarkdownBlockKind::Paragraph && kind != RichText::MarkdownBlockKind::AtxHeading &&
                        kind != RichText::MarkdownBlockKind::SetextHeading && kind != RichText::MarkdownBlockKind::TableCell)
                        return false;
                    return std::ranges::any_of(value->Runs(),
                                               [&](const auto& run)
                    {
                        return (run.flags & (RichText::Superscript | RichText::Subscript)) != 0u && run.start < owner.display.last &&
                               run.start + run.length > owner.display.first;
                    });
                };
                for (const auto rejection : elements)
                {
                    const auto element = rejection.element;
                    if (element >= value->Elements().size() ||
                        (value->Elements()[element].role != RichText::SemanticRole::Math &&
                         value->Elements()[element].role != RichText::SemanticRole::Diagram && ! value->Elements()[element].nativeHtml && ! hasScript(element)))
                        break;
                    const auto source = value->Elements()[element].source;
                    if (std::ranges::find(objects, source, &RichText::Detail::NativeSourceFallback::source) == objects.end())
                    {
                        objects.push_back({source, rejection.reason});
                        added = true;
                    }
                }
                if (added && ! elements.empty() && objects.size() <= RichText::Detail::SemanticExtensions::MaximumObjects &&
                    std::ranges::all_of(elements,
                                        [&](const auto rejection)
                {
                    const auto element = rejection.element;
                    return element < value->Elements().size() &&
                           (value->Elements()[element].role == RichText::SemanticRole::Math ||
                            value->Elements()[element].role == RichText::SemanticRole::Diagram || value->Elements()[element].nativeHtml || hasScript(element));
                }))
                {
                    std::ranges::sort(objects, [](const auto& a, const auto& b) {
                        return a.source.first < b.source.first || (a.source.first == b.source.first && a.source.last > b.source.last);
                    });
                    // A script-bearing HTML leaf can enclose a previously
                    // rejected inline formula. One literal leaf subsumes that
                    // smaller object; keep fallback ranges disjoint.
                    std::vector<RichText::Detail::NativeSourceFallback> disjoint(0u);
                    disjoint.reserve(objects.size());
                    for (const auto& fallback : objects)
                    {
                        if (! disjoint.empty() && fallback.source.first < disjoint.back().source.last)
                        {
                            if (fallback.source.last <= disjoint.back().source.last)
                                continue;
                            return E_INVALIDARG;
                        }
                        disjoint.push_back(fallback);
                    }
                    objects.swap(disjoint);
                    if (! state.rejections.nativeObjects)
                    {
                        auto& rejected      = state.rejections.nativeObjects.emplace();
                        rejected.syntax     = value->Syntax();
                        rejected.source     = Snapshot();
                        rejected.width      = std::max(1.0f, TextViewport().right - TextViewport().left);
                        rejected.dpi        = host.GetDpi();
                        rejected.typography = host.GetTypographyRevision();
                        rejected.resources  = host.GetResourceGeneration();
                        rejected.binding    = state.bindingRevision;
                        rejected.appearance = state.appearanceRevision;
                        rejected.rtl        = IsRightToLeft();
                    }
                    state.rejections.nativeObjects->objects.swap(objects);
                    RetireSemanticAccessibility();
                    state.semantic.Clear();
                    state.layout.Invalidate();
                    state.requestActive = false;
                    return S_FALSE;
                }
            }
            catch (const std::bad_alloc&)
            {
                Failure::FailAllocation();
            }
            state.rejections.nativeGeometry.emplace(value,
                                                    std::max(1.0f, TextViewport().right - TextViewport().left),
                                                    host.GetDpi(),
                                                    host.GetTypographyRevision(),
                                                    host.GetResourceGeneration(),
                                                    state.bindingRevision,
                                                    state.appearanceRevision,
                                                    IsRightToLeft());
            RetireSemanticAccessibility();
            state.layout.Invalidate();
            state.requestActive = false;
            return S_FALSE;
        }
        state.layout.Invalidate();
        state.requestActive = false;
        return E_FAIL;
    };
    try
    {
        const auto prepareSemanticBrushes = [&]
        {
            const auto document = GetSemanticDocument();
            if (! document || host.GetTheme().highContrast)
                return;
            const auto prepare =
                [&](const D2D1_COLOR_F color, wil::com_ptr<ID2D1SolidColorBrush>& saved, D2D1_COLOR_F& prior, uint64_t& resources, uint64_t& binding)
            {
                const bool same = State::SameColor(prior, color);
                if (saved && same && resources == host.GetResourceGeneration() && binding == state.bindingRevision)
                    return;
                auto* brush = host.GetSolidBrush(color);
                if (brush)
                {
                    const auto actual = brush->GetColor();
                    if (actual.r != color.r || actual.g != color.g || actual.b != color.b || actual.a != color.a)
                        brush = nullptr;
                }
                saved     = brush;
                prior     = color;
                resources = host.GetResourceGeneration();
                binding   = state.bindingRevision;
            };
            if (state.taskScanDocument.owner_before(document) || document.owner_before(state.taskScanDocument) || state.taskScanDocument.expired())
            {
                state.taskScanFound =
                    std::ranges::any_of(document->Elements(), [](const auto& element) { return element.role == RichText::SemanticRole::Task; });
                state.taskScanDocument = document;
            }
            if (document->HasCallouts() || state.taskScanFound)
                prepare(host.GetTheme().accent, state.calloutAccent, state.calloutAccentColor, state.calloutAccentResources, state.calloutAccentBinding);
            state.PrepareCalloutPalette(host, *document);
            if (document->HasPropertiesBody())
                prepare(host.GetTheme().subduedText, state.propertiesInk, state.propertiesInkColor, state.propertiesInkResources, state.propertiesInkBinding);
            if (! RichText::Detail::SemanticExtensionAccess::Diagrams(*document).empty())
            {
                auto style = ResolveTextFieldVisualStyle(host.GetTheme(), IsEnabled(), IsHovered(), HasFocus(), HasFocus() && host.IsKeyboardFocusVisible());
                if (state.appearance.blendWithWindowBackground)
                    style.fill = host.GetTheme().windowBackground;
                auto surface          = style.fill;
                surface.a             = 1.f;
                const bool sameColors = State::SameColor(state.diagramLabelInk, style.text) && State::SameColor(state.diagramLabelSurface, surface);
                if (! state.diagramLabelFill || state.diagramLabelResources != host.GetResourceGeneration() ||
                    state.diagramLabelBinding != state.bindingRevision || ! sameColors)
                {
                    const auto color = sameColors ? state.diagramLabelColor : RichText::Detail::ResolveDiagramLabelBackground(style.text, surface);
                    prepare(color, state.diagramLabelFill, state.diagramLabelColor, state.diagramLabelResources, state.diagramLabelBinding);
                    state.diagramLabelInk     = style.text;
                    state.diagramLabelSurface = surface;
                }
            }
        };
        const auto viewport = TextViewport();
        if (GetHost() != &host || ! IsVisible() || viewport.right <= viewport.left || viewport.bottom <= viewport.top)
        {
            state.images.Cancel();
            if (state.layout.HasPendingPreparation())
                ++state.cancelledPreparations;
            state.layout.Clear();
            state.markdown.Cancel();
            state.semantic.Clear();
            state.rejections.semantic.reset();
            state.rejections.ResetForLayoutChange();
            state.markdownRequestActive = false;
            state.requestActive         = false;
            state.preparationSlice      = State::PreparationSlice::Owner; // W10.2: the request is abandoned
            return S_OK;
        }
        if (state.mode == RichText::ViewMode::Rich && state.appearance.markdownPresentation == RichText::MarkdownPresentationStyle::Subtle)
        {
            auto style = ResolveTextFieldVisualStyle(host.GetTheme(), IsEnabled(), IsHovered(), HasFocus(), HasFocus() && host.IsKeyboardFocusVisible());
            if (state.appearance.blendWithWindowBackground)
                style.fill = host.GetTheme().windowBackground;
            // Resolve additional document brushes during preparation, so a
            // quote-only first paint cannot allocate a new cache entry.
            static_cast<void>(host.GetSolidBrush(host.GetTheme().highContrast ? style.text : host.GetTheme().borderDefault));
            static_cast<void>(host.GetSolidBrush(ResolveMarkdownQuoteFill(host.GetTheme(), style)));
            auto opaque = style.fill;
            opaque.a    = 1.0f;
            static_cast<void>(host.GetSolidBrush(opaque));
            static_cast<void>(host.GetSolidBrush(CompositeOverBackground(style.selectionFill, opaque)));
        }
        if (state.mode == RichText::ViewMode::Rich && state.codeTokenizer && ! host.GetTheme().highContrast)
        {
            static_cast<void>(host.GetSolidBrush(host.GetTheme().subduedText));
            static_cast<void>(host.GetSolidBrush(host.GetTheme().accent));
        }
        const auto width      = std::max(1.0f, viewport.right - viewport.left);
        const auto typography = host.GetTypographyRevision(), resources = host.GetResourceGeneration();
        const bool rejectedPreparation = state.RejectsPreparation(width, host.GetDpi(), IsRightToLeft(), typography, resources);
        if (state.rejections.preparation && ! rejectedPreparation)
        {
            state.rejections.preparation.reset();
            RetireSemanticAccessibility();
            state.layout.Invalidate();
            state.requestActive = false;
        }
        // A viewport-first publication (W7.3) is current while the rest of its preparation continues below.
        if (LayoutIsCurrent(host))
        {
            prepareSemanticBrushes();
            RETURN_IF_FAILED(UpdateCaretScroll());
            RETURN_IF_FAILED(PrepareOverlayGeometry(host));
            const auto lifetime        = GetLifetimeToken();
            const auto callbackBinding = state.bindingRevision, callbackRevision = Revision();
            requestCosmetics();
            if (lifetime.expired() || GetHost() != &host || _state->bindingRevision != callbackBinding || Revision() != callbackRevision)
                return S_OK;
            PublishHorizontalScrollChanged();
            if (! lifetime.expired() && GetHost() == &host && _state->bindingRevision == callbackBinding && Revision() == callbackRevision)
                PublishScrollChanged();
            return S_OK;
        }
        if (! rejectedPreparation && state.mode == RichText::ViewMode::Rich)
        {
            const auto syntax = PrepareMarkdownSyntax();
            if (syntax != S_OK)
                return syntax;
        }
        const auto currentSyntax = GetMarkdownSyntax();
        if (currentSyntax && state.preparedRichSyntax != currentSyntax)
        {
            const auto currentSource = Snapshot();
            if (state.preparedRichSource && currentSource.ChangedRangeFrom(*state.preparedRichSource).kind == RichText::SourceChangeKind::FullReplacement)
                state.disclosureStates.clear();
            if (! state.disclosureStates.empty())
            {
                std::vector<uint64_t> identities(0u);
                for (const auto& node : currentSyntax->Nodes())
                    if (node.block.kind == RichText::MarkdownBlockKind::HtmlBlock || node.block.kind == RichText::MarkdownBlockKind::BlockQuote ||
                        node.block.kind == RichText::MarkdownBlockKind::FrontMatter)
                        identities.push_back(node.identity);
                std::ranges::sort(identities);
                std::erase_if(state.disclosureStates, [&](const auto& value) { return ! std::ranges::binary_search(identities, value.identity); });
            }
            state.preparedRichSyntax = currentSyntax;
            state.preparedRichSource = currentSource;
        }
        if (state.rejections.nativeObjects &&
            ! state.rejections.nativeObjects->Matches(
                nullptr, width, host.GetDpi(), IsRightToLeft(), typography, resources, state.bindingRevision, state.appearanceRevision))
        {
            state.rejections.nativeObjects.reset();
            RetireSemanticAccessibility();
            state.semantic.Clear();
        }
        if (state.rejections.nativeObjects && currentSyntax && state.rejections.nativeObjects->syntax != currentSyntax)
        {
            auto& rejected    = *state.rejections.nativeObjects;
            const auto source = Snapshot();
            const auto change = source.ChangedRangeFrom(rejected.source);
            std::vector<RichText::Detail::NativeSourceFallback> retained(0u);
            retained.reserve(rejected.objects.size());
            if (change.kind != RichText::SourceChangeKind::FullReplacement)
                for (auto fallback : rejected.objects)
                {
                    auto& range              = fallback.source;
                    const auto previousRange = range;
                    if (range.last <= change.begin)
                    {
                        // Entire object precedes the tracked edit.
                    }
                    else if (range.first >= change.previousEnd)
                    {
                        range.first = change.currentEnd + (range.first - change.previousEnd);
                        range.last  = change.currentEnd + (range.last - change.previousEnd);
                    }
                    else
                        continue;
                    const auto& oldNodes      = rejected.syntax->Nodes();
                    const auto& newNodes      = currentSyntax->Nodes();
                    const auto containingLeaf = [](const auto& nodes, RichText::MarkdownRange object)
                    {
                        auto best = RichText::MarkdownNoNode;
                        for (std::size_t i = 1u; i < nodes.size(); ++i)
                        {
                            const auto kind = nodes[i].block.kind;
                            if (kind != RichText::MarkdownBlockKind::Paragraph && kind != RichText::MarkdownBlockKind::AtxHeading &&
                                kind != RichText::MarkdownBlockKind::SetextHeading && kind != RichText::MarkdownBlockKind::TableCell)
                                continue;
                            const auto source = nodes[i].block.source;
                            if (source.first <= object.first && object.last <= source.last &&
                                (best == RichText::MarkdownNoNode ||
                                 source.last - source.first < nodes[best].block.source.last - nodes[best].block.source.first))
                                best = i;
                        }
                        return best;
                    };
                    const auto sameContext = [&](std::size_t before, std::size_t after)
                    {
                        while (before != RichText::MarkdownNoNode && after != RichText::MarkdownNoNode)
                        {
                            const auto& left  = oldNodes[before];
                            const auto& right = newNodes[after];
                            if (left.block.kind != right.block.kind || left.block.heading != right.block.heading || left.contentIndent != right.contentIndent ||
                                left.listStart != right.listStart || left.listMarker != right.listMarker || left.alignment != right.alignment)
                                return false;
                            before = left.parent;
                            after  = right.parent;
                        }
                        return before == after;
                    };
                    bool math = std::ranges::any_of(currentSyntax->Inlines(),
                                                    [&](const auto& item) { return item.kind == RichText::MarkdownInlineKind::Math && item.source == range; });
                    if (math)
                    {
                        const auto oldLeaf = containingLeaf(oldNodes, previousRange);
                        const auto newLeaf = containingLeaf(newNodes, range);
                        math               = oldLeaf != RichText::MarkdownNoNode && newLeaf != RichText::MarkdownNoNode && sameContext(oldLeaf, newLeaf);
                        if (math)
                        {
                            const auto oldBlock = oldNodes[oldLeaf].block.source;
                            const auto newBlock = newNodes[newLeaf].block.source;
                            math                = rejected.syntax->SliceInBlock(oldBlock) == currentSyntax->SliceInBlock(newBlock);
                        }
                    }
                    const auto oldDiagram = std::ranges::find_if(oldNodes, [&](const auto& item) {
                        return item.block.kind == RichText::MarkdownBlockKind::FencedCode && item.block.source == previousRange;
                    });
                    const auto newDiagram = std::ranges::find_if(
                        newNodes, [&](const auto& item) { return item.block.kind == RichText::MarkdownBlockKind::FencedCode && item.block.source == range; });
                    bool diagram = oldDiagram != oldNodes.end() && newDiagram != newNodes.end();
                    if (diagram)
                    {
                        const auto info = currentSyntax->SliceInBlock(newDiagram->block.info);
                        diagram         = info.starts_with(L"mermaid") && (info.size() == 7u || info[7u] == L' ' || info[7u] == L'\t');
                        diagram         = diagram && sameContext(oldDiagram->parent, newDiagram->parent);
                    }
                    if (math || diagram)
                        retained.push_back(fallback);
                }
            rejected.objects.swap(retained);
            rejected.syntax = currentSyntax;
            rejected.source = source;
            RetireSemanticAccessibility();
            state.semantic.Clear();
        }
        std::shared_ptr<const RichText::SemanticDocument> semanticDocument;
        if (! rejectedPreparation && state.markdownRendering && state.mode == RichText::ViewMode::Rich)
        {
            const auto syntax = GetMarkdownSyntax();
            semanticDocument  = GetSemanticDocument();
            if (syntax && ! semanticDocument && state.rejections.semantic != syntax)
            {
                try
                {
                    constexpr std::size_t sharedWorkBudget = 4096u;
                    // W10.2: with a borrowed scheduler the build is begun here and its first slice runs here when it is the
                    // request's first, exactly as without one; what is left goes to a work item, as the parse does. A returned
                    // item is reclaimed here; its document is published only when it was built from the current syntax.
                    const std::shared_ptr<IWorkScheduler> scheduler = host.GetWorkScheduler();
                    std::optional<RichText::MarkdownAdvance> returned;
                    if (state.semantic.Away())
                    {
                        const bool replaced = ! state.semantic.BelongsTo(scheduler);
                        if (! replaced && ! state.semantic.Returned())
                        {
                            // Still out. A stale item is stopped, taken back at once unless it runs now; waiting is reported only
                            // while an item is really away.
                            if (state.semanticItemSyntax != syntax)
                                state.semantic.Cancel();
                            if (state.semantic.Away())
                                return Detail::kContentPreparationWaiting;
                        }
                        else if (const auto outcome = state.semantic.TryReclaim())
                        {
                            if (outcome->kind == RichText::Detail::PreparationReturn::Dropped)
                                state.preparationSlice = State::PreparationSlice::Cooperative;
                            // Built, or begun, for an older parse, whatever way it came back: cancelled, as an edit cancels a
                            // cooperative build, and the build begins again below for the current syntax.
                            if (state.semanticItemSyntax != syntax)
                                state.semantic.Cancel();
                            else if (outcome->kind == RichText::Detail::PreparationReturn::Executed &&
                                     outcome->advance.status != RichText::MarkdownPreparationStatus::Pending)
                                returned = outcome->advance;
                        }
                        else
                        {
                            // Replaced or removed while it runs: it finishes alone, and the build begins again as a new request.
                            state.semantic.Replace();
                            state.preparationSlice = State::PreparationSlice::Owner;
                        }
                    }
                    if (! returned && state.lastAdvanceMarkdownWork >= sharedWorkBudget)
                    {
                        // The parse spent this turn's budget: with a scheduler, that was the request's first slice.
                        if (scheduler && state.preparationSlice == State::PreparationSlice::Owner)
                            state.preparationSlice = State::PreparationSlice::Scheduler;
                        return S_FALSE;
                    }
                    if (! returned && ! state.semantic.HasPendingPreparation())
                    {
                        const auto admission = state.rejections.nativeObjects || ! state.disclosureStates.empty()
                                                   ? RichText::Detail::SemanticExtensionAccess::TryBeginWithTypedPresentation(
                                                         state.semantic.Home(),
                                                         syntax,
                                                         state.rejections.nativeObjects
                                                             ? std::span<const RichText::Detail::NativeSourceFallback>(state.rejections.nativeObjects->objects)
                                                             : std::span<const RichText::Detail::NativeSourceFallback>{},
                                                         state.disclosureStates)
                                                   : state.semantic.TryBegin(syntax);
                        if (admission != RichText::SourceResult::Success)
                        {
                            if (admission != RichText::SourceResult::CapacityExceeded)
                                return E_FAIL;
                            state.semantic.Clear();
                            state.rejections.semantic = syntax;
                            return S_FALSE;
                        }
                    }
                    RichText::MarkdownAdvance advance{};
                    if (returned)
                        advance = *returned; // the owner built nothing this turn
                    else
                    {
                        ++state.semanticAdvances;
#if DXUI_ENABLE_DIAGNOSTICS
                        if (RichText::Detail::testRichPreparationFailure == 1u)
                        {
                            ++RichText::Detail::testRichPreparationFailureAttempts;
                            const std::logic_error failure("injected deterministic semantic staging failure");
                            SemanticStagingDiagnosticThrowOrigin(failure);
                        }
#endif
                        const bool lent       = scheduler && state.preparationSink;
                        bool submit           = lent && state.preparationSlice == State::PreparationSlice::Scheduler;
                        bool ownerSliced      = false;
                        const auto ownerSlice = [&]()
                        {
                            advance                       = state.semantic.Advance(sharedWorkBudget - state.lastAdvanceMarkdownWork);
                            state.lastAdvanceSemanticWork = advance.workUnits;
                            ownerSliced                   = true;
                        };
                        if (! submit)
                        {
                            ownerSlice();
                            // Decision A: the request's first slice ran here; what it left goes to the scheduler at once.
                            if (lent && advance.status == RichText::MarkdownPreparationStatus::Pending &&
                                state.preparationSlice == State::PreparationSlice::Owner)
                            {
                                state.preparationSlice = State::PreparationSlice::Scheduler;
                                submit                 = true;
                            }
                        }
                        if (submit)
                        {
                            state.semanticItemSyntax = syntax;
                            switch (state.semantic.Submit(scheduler, state.preparationSink, GetLifetimeToken()))
                            {
                                case RichText::Detail::PreparationSubmission::Gone: return S_FALSE;
                                case RichText::Detail::PreparationSubmission::Superseded:
                                    state.preparationSlice = State::PreparationSlice::Owner; // as the parse's
                                    return S_FALSE;
                                case RichText::Detail::PreparationSubmission::Waiting:
                                    ++DxUi::Detail::Work().rich.scheduledWorkItems;
                                    // As the parse: a Submit that replaced or removed the scheduler leaves this editor pending.
                                    return GetHost() == &host && host.GetWorkScheduler() == scheduler ? Detail::kContentPreparationWaiting : S_FALSE;
                                case RichText::Detail::PreparationSubmission::Completed:
                                {
                                    ++DxUi::Detail::Work().rich.scheduledWorkItems;
                                    // Completed inside Submit: Execute has returned or never runs, so the builder is home now.
                                    const auto outcome = state.semantic.TryReclaim();
                                    if (outcome && outcome->kind == RichText::Detail::PreparationReturn::Executed)
                                        advance = outcome->advance;
                                    else
                                    {
                                        state.preparationSlice = State::PreparationSlice::Cooperative;
                                        if (! ownerSliced)
                                            ownerSlice();
                                    }
                                    break;
                                }
                                case RichText::Detail::PreparationSubmission::Refused:
                                    state.preparationSlice = State::PreparationSlice::Cooperative;
                                    if (! ownerSliced)
                                        ownerSlice();
                                    break;
                            }
                        }
                    }
                    if (advance.status == RichText::MarkdownPreparationStatus::Pending)
                        return S_FALSE;
                    if (advance.status == RichText::MarkdownPreparationStatus::Failed)
                    {
                        if (advance.result != RichText::MarkdownResult::CapacityExceeded)
                            return E_FAIL;
                        state.semantic.Clear();
                        state.rejections.semantic = syntax;
                        return S_FALSE;
                    }
                    semanticDocument = GetSemanticDocument();
                }
                catch (const std::length_error&)
                {
                    Failure::FailUnexpected();
                }
            }
        }
        // W10.2: the Rich view's parse and build are done (or not needed): the next request's first slice runs on the owner. The
        // Source view parses in its visual preparation, which ends its own request.
        if (state.mode == RichText::ViewMode::Rich)
            state.preparationSlice = State::PreparationSlice::Owner;
        prepareSemanticBrushes();
        auto* factory = host.GetWriteFactory();
#if DXUI_ENABLE_DIAGNOSTICS
        if (RichText::Detail::testRichSemanticWriteFactory)
            factory = RichText::Detail::testRichSemanticWriteFactory;
#endif
        if (semanticDocument && state.RejectsNativeGeometry(semanticDocument, width, host.GetDpi(), IsRightToLeft(), typography, resources))
            semanticDocument.reset();
        if (semanticDocument)
        {
            if (! state.images.Begin(semanticDocument, state.documentFilePath, state.imageLocationRevision, state.bindingRevision) &&
                ! state.images.Advance(&state.lastAdvanceImageWork))
            {
                ++state.preparationAdvances;
                return S_FALSE;
            }
        }
        else
            state.images.Clear();
        const auto effectiveMode =
            state.markdownRendering && state.mode == RichText::ViewMode::Rich && ! semanticDocument ? RichText::ViewMode::Source : state.mode;
        const auto revision = Revision(), binding = state.bindingRevision;
        if (semanticDocument)
        {
            state.images.Publish();
            state.imageSource = Snapshot();
        }
        const State::LayoutKey requestKey{revision, binding, typography, resources, factory, width, state.mode};
        const bool sameRequest = state.requestActive && state.layout.HasPendingPreparation() && state.requestKey == requestKey;
        if (! sameRequest)
        {
            if (state.layout.HasPendingPreparation())
                ++state.cancelledPreparations;
            // Keep the first visible source line where it is across a reflow of the
            // same source (width, typography), in both Compose and Source views.
            state.CaptureViewportAnchor(revision);
            state.partialView.reset();
            state.layout.Invalidate();
            state.requestActive = false;
            auto* format        = host.GetTextFormat(FontRole::Body);
            auto* codeFormat    = host.GetTextFormat(FontRole::Monospace);
            if (! factory || ! format || ! codeFormat)
                return E_UNEXPECTED;
            RichText::LayoutOptions options;
            options.dpi         = host.GetDpi();
            options.widthDip    = width;
            options.fontSizeDip = format->GetFontSize();
            options.fontFamily.resize(static_cast<size_t>(format->GetFontFamilyNameLength()) + 1u);
            RETURN_IF_FAILED(format->GetFontFamilyName(options.fontFamily.data(), static_cast<UINT32>(options.fontFamily.size())));
            options.fontFamily.pop_back();
            options.codeFontFamily.resize(static_cast<size_t>(codeFormat->GetFontFamilyNameLength()) + 1u);
            RETURN_IF_FAILED(codeFormat->GetFontFamilyName(options.codeFontFamily.data(), static_cast<UINT32>(options.codeFontFamily.size())));
            options.codeFontFamily.pop_back();
            options.locale.resize(static_cast<size_t>(format->GetLocaleNameLength()) + 1u);
            RETURN_IF_FAILED(format->GetLocaleName(options.locale.data(), static_cast<UINT32>(options.locale.size())));
            options.locale.pop_back();
            const auto& appearance = state.appearance;
            if (appearance.bodyFontSizeDip > 0.0f)
                options.fontSizeDip = appearance.bodyFontSizeDip;
            options.codeFontSizeDip             = appearance.codeFontSizeDip;
            options.lineHeightMultiplier        = appearance.lineHeightMultiplier;
            options.headingScaleStep            = appearance.headingScaleStep;
            options.headingFontSizeDip          = appearance.headingFontSizeDip;
            options.headingLineHeightMultiplier = appearance.headingLineHeightMultiplier;
            options.paragraphSpacingAfterLines  = appearance.paragraphSpacingAfterLines;
            options.listItemSpacingDip          = appearance.listItemSpacingDip;
            options.semanticSpacing             = appearance.semanticSpacing;
            options.markdownPresentation        = appearance.markdownPresentation;
            options.strikeCompletedTasks        = appearance.strikeCompletedTasks;
            options.codeCopyAction              = state.HasCodeCopy();
            options.wrap                        = effectiveMode != RichText::ViewMode::Source || appearance.sourceWrap;

            if (! appearance.bodyFontFamily.empty())
                options.fontFamily = appearance.bodyFontFamily;
            if (! appearance.codeFontFamily.empty())
                options.codeFontFamily = appearance.codeFontFamily;
            if (! appearance.mathFontFamily.empty())
                options.mathFontFamily = appearance.mathFontFamily;
            if (effectiveMode == RichText::ViewMode::Rich && ! appearance.headingFontFamily.empty())
                options.headingFontFamily = appearance.headingFontFamily;
            if (effectiveMode == RichText::ViewMode::Rich && semanticDocument && appearance.paper)
            {
                options.paper            = appearance.paper;
                options.paperHeading     = appearance.paperHeading;
                options.paper->viewScale = std::clamp(width / options.paper->widthDip, .125f, options.paper->viewScale);
                const auto source        = state.document.Snapshot();
                options.paper->wideUntil = (std::min)(options.paper->wideUntil, source.Length());
                if (! source.IsBoundary(options.paper->wideUntil))
                    --options.paper->wideUntil;
                options.widthDip = options.paper->WidthFor(false);
                options.dpi      = 96.f;
            }
            if (effectiveMode == RichText::ViewMode::Source && appearance.sourceMonospace)
            {
                options.fontFamily = options.codeFontFamily;
                if (options.codeFontSizeDip > 0.0f)
                    options.fontSizeDip = options.codeFontSizeDip;
            }
            const auto scale    = [zoom = appearance.zoom](float size) noexcept { return std::clamp(size * zoom, 1.0f, 512.0f); };
            options.fontSizeDip = scale(options.fontSizeDip);
            if (options.codeFontSizeDip > 0.0f)
                options.codeFontSizeDip = scale(options.codeFontSizeDip);
            for (auto& headingSize : options.headingFontSizeDip)
                if (headingSize > 0.0f)
                    headingSize = scale(headingSize);
            options.mathAbsoluteUnitScale  = appearance.zoom;
            options.diagramLabelWidthDip   = appearance.diagramLabelWidthDip;
            options.tabStopDip             = appearance.tabStopDip;
            options.tableOverflow          = appearance.tableOverflow;
            options.autoParagraphDirection = appearance.autoParagraphDirection;
            options.readingDirection       = IsRightToLeft() ? DWRITE_READING_DIRECTION_RIGHT_TO_LEFT : DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
            state.sourceGuideOptions       = options;
            const auto layoutAdmission     = state.layout.BeginPreparation(factory,
                                                                           state.document.Snapshot(),
                                                                           revision,
                                                                           effectiveMode,
                                                                           options,
                                                                           semanticDocument,
                                                                           nullptr,
                                                                           {typography, resources},
                                                                           state.images.Snapshot(),
                                                                           host.GetDeviceContext());
            if (layoutAdmission == RichText::LayoutPreparationStatus::Failed)
            {
                const auto failure = state.layout.Result();
                if (failure == E_BOUNDS && semanticDocument && state.rejections.semantic != GetMarkdownSyntax())
                {
                    state.rejections.semantic = GetMarkdownSyntax();
                    state.semantic.Clear();
                    state.layout.Invalidate();
                    return S_FALSE;
                }
                return FAILED(failure) ? failure : E_FAIL;
            }
            state.requestKey    = requestKey;
            state.requestActive = true;
        }
        if (state.layout.HasPendingPreparation())
        {
            ++state.preparationAdvances;
#if DXUI_ENABLE_DIAGNOSTICS
            if (semanticDocument && RichText::Detail::testRichPreparationFailure == 2u)
            {
                ++RichText::Detail::testRichPreparationFailureAttempts;
                const std::logic_error failure("injected deterministic native geometry failure");
                NativeGeometryDiagnosticThrowOrigin(failure);
            }
#endif
            const auto shown           = TextViewport();
            const float viewportHeight = std::max(0.0f, shown.bottom - shown.top);
            // The next view follows a pending reveal or reflow anchor, so prepare that source location first (W7.3).
            const auto anchor          = ! state.revealCaret && state.viewportAnchor && state.viewportAnchor->binding == binding &&
                                                 state.viewportAnchor->source.IsSameRevision(state.document.Snapshot())
                                             ? &state.viewportAnchor.value()
                                             : nullptr;
            const auto anchorViewportY = anchor ? std::optional(anchor->viewportY) : std::nullopt;
            const auto focus           = state.revealCaret ? state.document.GetSelection().caret
                                         : anchor          ? anchor->position
                                                           : RichText::Detail::DocumentViewport::NoFocus;
            const auto advance =
                state.layout.AdvancePreparation({}, RichText::Detail::DocumentViewport::Of(state.scrollDip, state.scrollDip + viewportHeight, focus));
            if (const auto rejected = state.layout.RejectedNativeObjects(); ! rejected.empty())
                return rejectNativeObjects(rejected);
            state.lastAdvanceLayouts     = advance.layoutsPrepared;
            state.lastAdvanceBlockSteps  = advance.blockSteps;
            state.lastAdvanceUploadBytes = advance.uploadedBytes;
            if (advance.status == RichText::LayoutPreparationStatus::Failed)
            {
                state.requestActive = false;
                state.partialView.reset();
                if (advance.result == E_BOUNDS && semanticDocument && state.rejections.semantic != GetMarkdownSyntax())
                {
                    state.rejections.semantic = GetMarkdownSyntax();
                    state.semantic.Clear();
                    state.layout.Invalidate();
                    return S_FALSE;
                }
                return FAILED(advance.result) ? advance.result : E_FAIL;
            }
            if (advance.status == RichText::LayoutPreparationStatus::Pending)
            {
                // Viewport first (W7.3): the v0 layout published the viewport's chunks (laid chunks only; the rest are
                // stand-ins or estimated placeholders). Paint draws it; the layout stays not current, so input, caret,
                // selection, scrolling, find, UI Automation and text services wait for completion as for any pending
                // preparation. A pending reveal and an anchored reflow each use their own viewport origin.
                if (state.layout.TakeViewportPublication() && GetHost() == &host && Revision() == revision && state.bindingRevision == binding &&
                    std::max(1.0f, TextViewport().right - TextViewport().left) == width && host.GetResourceGeneration() == resources &&
                    host.GetTypographyRevision() == typography)
                {
                    auto scroll = state.scrollDip;
                    if (focus != RichText::Detail::DocumentViewport::NoFocus)
                    {
                        float caretTop{}, caretHeight{};
                        if (state.layout.PartialSourceTop(focus, caretTop, &caretHeight) != S_OK)
                        {
                            state.partialView.reset();
                            return S_FALSE;
                        }
                        if (anchorViewportY)
                            scroll = caretTop - *anchorViewportY;
                        else
                        {
                            if (caretTop < scroll)
                                scroll = caretTop;
                            if (caretTop + caretHeight > scroll + viewportHeight)
                                scroll = caretTop + caretHeight - viewportHeight;
                        }
                    }
                    state.partialView = State::PartialView{revision, binding, typography, resources, width, std::max(0.0f, scroll)};
                    Invalidate(host);
                }
                return S_FALSE;
            }
        }
        // No application callback crosses staging. Recheck the complete key
        // before acknowledging geometry; host publication follows rasterization.
        if (GetHost() != &host || Revision() != revision || state.bindingRevision != binding || state.mode != state.requestKey.mode ||
            host.GetResourceGeneration() != resources || host.GetTypographyRevision() != typography ||
            std::max(1.0f, TextViewport().right - TextViewport().left) != width)
        {
            state.layout.Invalidate();
            state.requestActive = false;
            return S_FALSE;
        }
        state.layoutWidth           = width;
        state.typographyRevision    = typography;
        state.resourceGeneration    = resources;
        state.requestActive         = false;
        state.overlaySelectionDirty = state.overlayHighlightsDirty = true;
        RETURN_IF_FAILED(UpdateCaretScroll());
        UpdateCaretLinkDisplayRange();
        RETURN_IF_FAILED(PrepareOverlayGeometry(host));
        const auto lifetime        = GetLifetimeToken();
        const auto callbackBinding = state.bindingRevision, callbackRevision = Revision();
        requestCosmetics();
        if (lifetime.expired() || GetHost() != &host || _state->bindingRevision != callbackBinding || Revision() != callbackRevision)
            return S_OK;
        PublishHorizontalScrollChanged();
        if (! lifetime.expired() && GetHost() == &host && _state->bindingRevision == callbackBinding && Revision() == callbackRevision)
            PublishScrollChanged();
        return S_OK;
    }
    catch (const std::length_error&)
    {
        Failure::FailUnexpected();
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::logic_error&)
    {
        Failure::FailUnexpected();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}
void RichTextEditor::RequireCurrentLayout(const ControlHost& host) const
{
    // Geometry queries, input and painting never drain pending preparation.
    if (! LayoutIsCurrent(host))
        Failure::FailContract(E_UNEXPECTED);
}
HRESULT RichTextEditor::UpdateCaretScroll() const
{
    auto& state                   = *_state;
    const auto previousScroll     = state.scrollDip;
    const auto previousHorizontal = state.horizontalScrollDip;
    const auto viewport           = TextViewport();
    const float height            = std::max(0.0f, viewport.bottom - viewport.top);
    if (state.viewportAnchor)
    {
        const auto& anchor = state.viewportAnchor.value();
        if (! state.revealCaret && anchor.binding == state.bindingRevision && anchor.source.IsSameRevision(state.document.Snapshot()))
        {
            RichText::CaretGeometry caret{};
            RETURN_IF_FAILED(state.layout.TrySourceCaret(anchor.position, RichText::MarkdownNoNode, caret));
            state.scrollDip = caret.y - anchor.viewportY;
        }
        state.viewportAnchor.reset();
    }
    if (state.revealCaret)
    {
        RichText::CaretGeometry caret{};
        const auto caretSource = state.document.GetSelection().caret;
        RETURN_IF_FAILED(
            state.layout.TrySourceCaret(caretSource, state.sourceCaretSite, state.CaretAffinityAt(caretSource, state.document._selectionEpoch), caret));
        if (caret.height >= height)
        {
            if (caret.y >= state.scrollDip + height || caret.y + caret.height <= state.scrollDip)
                state.scrollDip = caret.y;
        }
        else
        {
            if (caret.y < state.scrollDip)
                state.scrollDip = caret.y;
            if (caret.y + caret.height > state.scrollDip + height)
                state.scrollDip = caret.y + caret.height - height;
        }
        const float width    = std::max(0.0f, viewport.right - viewport.left);
        const bool reverse   = state.mode == RichText::ViewMode::Source && IsRightToLeft();
        const float visibleX = caret.x + (reverse ? state.horizontalScrollDip : -state.horizontalScrollDip);
        if (visibleX < 0.0f)
            state.horizontalScrollDip += reverse ? -visibleX : visibleX;
        else if (visibleX > width - 1.0f)
            state.horizontalScrollDip += reverse ? width - 1.0f - visibleX : visibleX - width + 1.0f;
        state.revealCaret = false;
    }
    state.scrollDip = std::clamp(state.scrollDip, 0.0f, std::max(0.0f, state.layout.Height() - height));
    state.horizontalScrollDip =
        std::clamp(state.horizontalScrollDip, 0.0f, std::max(0.0f, state.layout.Width() - std::max(0.0f, viewport.right - viewport.left)));
    if (state.scrollDip != previousScroll || state.horizontalScrollDip != previousHorizontal)
    {
        state.hoveredLink.reset();
        ++state.fileDropEpoch;
    }
    return S_OK;
}
RichTextEditorDebugState RichTextEditor::DebugGetState() const noexcept
{
    const auto preparation = _state->layout.LastPreparation();
    RichTextEditorDebugState value{_state->layout.Ready(),
                                   _state->layout.Generation(),
                                   _state->layout.Height(),
                                   _state->scrollDip,
                                   _state->IsPointerDragActive(),
                                   _state->layout.ChunkCount(),
                                   preparation.preparedChunks,
                                   preparation.reusedChunks,
                                   preparation.preparedSourceUnits,
                                   _state->layout.UsesWholeGeometry(),
                                   _state->layout.UsesWholeRaster(),
                                   preparation.wholeLayoutsPrepared,
                                   preparation.wholeLayoutSourceUnits,
                                   _state->layout.HasPendingPreparation() ||
                                       (_state->mode == RichText::ViewMode::Rich && _state->markdown.HasPendingPreparation()) ||
                                       _state->semantic.HasPendingPreparation() || _state->images.Pending(),
                                   _state->preparationAdvances,
                                   _state->cancelledPreparations,
                                   _state->lastAdvanceLayouts,
                                   _state->lastAdvanceBlockSteps,
                                   _state->markdown.HasPendingPreparation(),
                                   _state->markdownAdvances,
                                   _state->lastAdvanceMarkdownWork,
                                   _state->semantic.HasPendingPreparation(),
                                   _state->semanticAdvances,
                                   _state->lastAdvanceSemanticWork,
                                   _state->sourceInk.Pending(),
                                   _state->sourceInk.Ranges().size(),
                                   _state->selectionRectangles.size(),
                                   _state->highlightRectangles.size(),
                                   _state->decorationRectangles.size(),
                                   _state->overlaySelectionDirty || _state->overlayHighlightsDirty};
    value.codeInkPreparationPending      = _state->codeInkState.document && ! _state->codeInkState.complete;
    value.codeInkRangeCount              = _state->codeInkState.ranges.size();
    value.sourceGuidesPreparationPending = _state->sourceGuides.Pending();
    value.activeStage                    = value.markdownPreparationPending         ? RichTextPreparationStage::Markdown
                                           : value.semanticPreparationPending       ? RichTextPreparationStage::Semantic
                                           : _state->images.Pending()               ? RichTextPreparationStage::Images
                                           : _state->layout.HasPendingPreparation() ? RichTextPreparationStage::Geometry
                                           : value.codeInkPreparationPending        ? RichTextPreparationStage::CodeInk
                                           : value.sourceInkPreparationPending      ? RichTextPreparationStage::SourceInk
                                           : value.sourceGuidesPreparationPending   ? RichTextPreparationStage::SourceGuides
                                           : value.layoutReady                      ? RichTextPreparationStage::Ready
                                                                                    : RichTextPreparationStage::Idle;
    value.lastAdvanceUploadBytes         = _state->lastAdvanceUploadBytes;
    value.lastAdvanceImageWork           = _state->lastAdvanceImageWork;
    return value;
}
size_t RichTextEditor::DebugGetListStateAncestorSteps() const noexcept
{
    return _state->lastListStateAncestorSteps;
}
bool RichTextEditor::SupportsTextInput() const noexcept
{
    return true;
}
bool RichTextEditor::AcceptsTypedText() const noexcept
{
    return Editable();
}
std::optional<std::vector<RichText::MarkdownRange>> RichTextEditor::GetPreparedCaretWordSourceRanges(const ControlHost& host) const noexcept
{
    try
    {
        if (! LayoutIsCurrent(host))
            return std::nullopt;
        const auto& projection   = _state->layout;
        const auto source        = Snapshot();
        const auto displayLength = projection.DisplayLength();
        const auto displayCaret  = projection.ToDisplay(GetSelection().caret);
        const auto word = RichText::Detail::PreparedDisplayWordRange(displayLength, displayCaret, [&](size_t index) { return projection.DisplayUnit(index); });
        if (word.first == word.last)
            return std::optional<std::vector<RichText::MarkdownRange>>(std::in_place, 0u);
        if (const auto* semantic = projection.SemanticGeometry())
        {
            const auto ranges = semantic->Document().Map().SourceRanges({word.first, word.last});
            for (const auto range : ranges)
                if (! source.IsBoundary(range.first) || ! source.IsBoundary(range.last))
                    return std::nullopt;
            return std::optional<std::vector<RichText::MarkdownRange>>(std::in_place, ranges.begin(), ranges.end());
        }
        std::vector<RichText::MarkdownRange> ranges(0u);
        for (size_t index = word.first; index < word.last; ++index)
        {
            const auto first = projection.ToSource(index);
            const auto last  = projection.ToSource(index + 1u, true);
            if (first > last || (! ranges.empty() && first < ranges.back().first))
                return std::nullopt;
            if (! ranges.empty() && first <= ranges.back().last)
                ranges.back().last = std::max(ranges.back().last, last);
            else if (first != last)
                ranges.push_back({first, last});
        }
        for (const auto range : ranges)
            if (! source.IsBoundary(range.first) || ! source.IsBoundary(range.last))
                return std::nullopt;
        return std::optional<std::vector<RichText::MarkdownRange>>(std::in_place, ranges.begin(), ranges.end());
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}

std::optional<std::vector<std::pair<size_t, size_t>>> RichTextEditor::GetSourceVisualLineRanges(const ControlHost& host) const noexcept
{
    try
    {
        return SourceVisualLineRangesFallible(host);
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}
std::optional<std::vector<std::pair<size_t, size_t>>> RichTextEditor::SourceVisualLineRangesFallible(const ControlHost& host) const
{
    if (! LayoutIsCurrent(host))
        return std::nullopt;
    const auto& projection = _state->layout;
    std::vector<std::pair<size_t, size_t>> ranges(0u);
    if (const auto* semantic = projection.SemanticGeometry())
    {
        const auto lines = semantic->SourceLines();
        return std::optional<std::vector<std::pair<size_t, size_t>>>(std::in_place, lines.begin(), lines.end());
    }
    size_t displayStart = 0;
    size_t sourceStart  = 0;
    do
    {
        size_t displayEnd{};
        if (FAILED(_state->layout.TryLineBoundary(displayStart, true, displayEnd)))
            return std::nullopt;
        if (displayEnd < projection.DisplayLength() && projection.DisplayUnit(displayEnd) == L'\n')
            ++displayEnd;
        const size_t sourceEnd = displayEnd == projection.DisplayLength() ? projection.SourceLength() : projection.SourceBoundary(displayEnd);
        ranges.emplace_back(sourceStart, sourceEnd);
        if (displayEnd >= projection.DisplayLength() || displayEnd <= displayStart)
        {
            if (projection.DisplayLength() && projection.DisplayUnit(projection.DisplayLength() - 1u) == L'\n')
                ranges.emplace_back(projection.SourceLength(), projection.SourceLength());
            break;
        }
        sourceStart  = sourceEnd;
        displayStart = displayEnd;
    } while (true);
    return std::optional<std::vector<std::pair<size_t, size_t>>>(std::in_place, ranges);
}
bool RichTextEditor::ScrollSourceRangeIntoView(ControlHost& host, size_t sourceStart, size_t sourceEnd, bool alignToTop) noexcept
{
    try
    {
        const auto source = Snapshot();
        if (GetHost() != &host || ! IsEnabled() || sourceStart > sourceEnd || ! source.IsBoundary(sourceStart) || ! source.IsBoundary(sourceEnd))
            return false;
        // Scrolling is a geometry query too, but pending owner preparation is
        // ordinary control flow here. Do not throw/catch for the expected
        // not-current case; only a prepared current layout can reveal a range.
        if (! LayoutIsCurrent(host))
            return false;
        const auto& projection = _state->layout;
        std::vector<D2D1_RECT_F> rectangles;
        if (FAILED(projection.TrySourceRange(sourceStart, sourceEnd, rectangles)))
            return false;
        // Hidden-only syntax has no painted extent to reveal. Do not jump to
        // an offscreen marker's anchor or fabricate a visible rectangle.
        if (sourceStart != sourceEnd && rectangles.empty())
            return true;
        RichText::CaretGeometry caret{};
        if (FAILED(_state->layout.TrySourceCaret(sourceStart,
                                                 sourceStart == GetSelection().caret ? _state->sourceCaretSite : RichText::MarkdownNoNode,
                                                 _state->CaretAffinityAt(sourceStart, _state->document._selectionEpoch),
                                                 caret)))
            return false;
        float top    = caret.y;
        float bottom = caret.y + caret.height;
        if (! rectangles.empty())
        {
            top    = rectangles.front().top;
            bottom = rectangles.front().bottom;
            for (const auto& rectangle : rectangles)
            {
                top    = std::min(top, rectangle.top);
                bottom = std::max(bottom, rectangle.bottom);
            }
        }
        const auto viewport = TextViewport();
        const float height  = std::max(0.0f, viewport.bottom - viewport.top);
        const float offset  = std::clamp(alignToTop ? top : bottom - height, 0.0f, std::max(0.0f, _state->layout.Height() - height));
        return SetScrollOffsetDip(offset);
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}
std::optional<std::pair<size_t, size_t>> RichTextEditor::GetVisibleSourceRange(const ControlHost& host) const noexcept
{
    if (GetHost() != &host || ! GetTextInputViewportRect())
        return std::nullopt;
    try
    {
        if (! LayoutIsCurrent(host))
            return std::nullopt;
        const auto viewport = TextViewport();
        std::pair<size_t, size_t> range{};
        if (FAILED(_state->layout.TryVisibleSourceRange(_state->scrollDip, _state->scrollDip + viewport.bottom - viewport.top, range)))
            return std::nullopt;
        return range;
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}
std::optional<RichTextEditor::ScrollAnchor> RichTextEditor::TryGetScrollAnchor(const ControlHost& host) const noexcept
try
{
    const auto visible = GetVisibleSourceRange(host);
    if (! visible)
        return std::nullopt;
    RichText::CaretGeometry line{};
    if (FAILED(_state->layout.TrySourceCaret(visible->first, RichText::MarkdownNoNode, line)) || line.height <= 0.f)
        return std::nullopt;
    return ScrollAnchor{visible->first, std::clamp((_state->scrollDip - line.y) / line.height, -2.f, 1.f)};
}
catch (const std::exception&)
{
    Failure::FailUnexpected();
}

bool RichTextEditor::TryApplyScrollAnchor(ControlHost& host, ScrollAnchor anchor) noexcept
try
{
    if (GetHost() != &host || ! IsEnabled() || ! std::isfinite(anchor.lineFraction) || ! LayoutIsCurrent(host) || ! Snapshot().IsBoundary(anchor.source))
        return false;
    RichText::CaretGeometry line{};
    if (FAILED(_state->layout.TrySourceCaret(anchor.source, RichText::MarkdownNoNode, line)) || line.height <= 0.f)
        return false;
    // Applying a focus-independent placement must never alter the caret or
    // the source selection, even when the target is in the second column.
    return SetScrollOffsetDip(std::max(0.f, line.y + std::clamp(anchor.lineFraction, -2.f, 1.f) * line.height));
}
catch (const std::exception&)
{
    Failure::FailUnexpected();
}

std::optional<RichText::MarkdownRange> RichTextEditor::GetVisibleSemanticDisplayRange(const ControlHost& host) const noexcept
{
    if (! GetAcknowledgedSemanticDocument(host))
        return std::nullopt;
    try
    {
        const auto viewport = TextViewport();
        std::pair<size_t, size_t> range{};
        if (FAILED(_state->layout.TryVisibleRange(_state->scrollDip, _state->scrollDip + viewport.bottom - viewport.top, range)))
            return std::nullopt;
        return RichText::MarkdownRange{range.first, range.second};
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}
void RichTextEditor::DrawPreparedPage(ControlHost& host, D2D1_RECT_F destination, float sourceTopDip, const RichText::ExportDrawing& drawing) const
{
    if (const auto result = DrawPreparedPageResult(host, destination, sourceTopDip, drawing); FAILED(result))
        Failure::FailContract(result);
}
bool RichTextEditor::TryDrawPreparedPage(ControlHost& host, D2D1_RECT_F destination, float sourceTopDip, const RichText::ExportDrawing& drawing) const
{
    return SUCCEEDED(DrawPreparedPageResult(host, destination, sourceTopDip, drawing));
}
HRESULT RichTextEditor::DrawPreparedPageResult(ControlHost& host, D2D1_RECT_F destination, float sourceTopDip, const RichText::ExportDrawing& drawing) const
{
    if (GetHost() != &host || ! drawing.text || ! std::isfinite(destination.left) || ! std::isfinite(destination.top) || ! std::isfinite(destination.right) ||
        ! std::isfinite(destination.bottom) || destination.right <= destination.left || destination.bottom <= destination.top ||
        ! std::isfinite(sourceTopDip) || sourceTopDip < 0.f)
        return E_INVALIDARG;
    if (! LayoutIsCurrent(host))
        return E_UNEXPECTED;
    const auto viewport = TextViewport();
    const auto bottom   = sourceTopDip + destination.bottom - destination.top;
    const auto paper    = TryGetPreparedPaperPages(host);
    const auto width    = paper ? paper->widthDip : viewport.right - viewport.left;
    if (! std::isfinite(bottom) || std::abs(destination.right - destination.left - width) > .01f)
        return E_INVALIDARG;
    auto* context = host.GetDeviceContext();
    if (! context)
        return E_UNEXPECTED;
    RichText::LinkDrawing links;
    links.brush             = drawing.link;
    links.underline         = drawing.underlineLinks;
    links.markedTextFill    = drawing.markedTextFill;
    links.outlineMarkedText = drawing.outlineMarkedText;
    const RichText::Detail::DiagramColorContext diagramColors{drawing.pageText, drawing.pageStroke, drawing.pageFill};
    context->PushAxisAlignedClip(destination, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    const auto restoreClip = wil::scope_exit([context]() noexcept { context->PopAxisAlignedClip(); });
    return _state->layout.TryDraw(context,
                                  drawing.text,
                                  drawing.decoration ? drawing.decoration : drawing.text,
                                  D2D1::Point2F(destination.left, destination.top - sourceTopDip),
                                  sourceTopDip,
                                  bottom,
                                  drawing.fill,
                                  1.0f,
                                  &links,
                                  drawing.quoteFill,
                                  drawing.preserveAuthorColors ? &diagramColors : nullptr);
}
std::optional<RichText::PreparedPaperPages> RichTextEditor::TryGetPreparedPaperPages(const ControlHost& host) const noexcept
{
    if (GetHost() != &host || ! LayoutIsCurrent(host))
        return std::nullopt;
    const auto* semantic = _state->layout.SemanticGeometry();
    return semantic ? semantic->PaperPages() : std::nullopt;
}
std::optional<D2D1_RECT_F> RichTextEditor::GetTextInputViewportRect() const noexcept
{
    const auto viewport = TextViewport();
    if (! IsVisible() || viewport.right <= viewport.left || viewport.bottom <= viewport.top)
        return std::nullopt;
    return viewport;
}
std::optional<D2D1_RECT_F> RichTextEditor::GetTextInputCaretRect(const ControlHost& host, size_t sourceIndex) const noexcept
{
    if (GetHost() != &host || ! GetTextInputViewportRect() || ! Snapshot().IsBoundary(sourceIndex))
        return std::nullopt;
    try
    {
        if (! LayoutIsCurrent(host))
            return std::nullopt;
        RichText::CaretGeometry caret{};
        if (FAILED(_state->layout.TrySourceCaret(sourceIndex,
                                                 sourceIndex == GetSelection().caret ? _state->sourceCaretSite : RichText::MarkdownNoNode,
                                                 _state->CaretAffinityAt(sourceIndex, _state->document._selectionEpoch),
                                                 caret)))
            return std::nullopt;
        const auto viewport = TextViewport();
        // Keep the un-clipped caret for TSF's clipped flag; painting and native
        // screen transport clip it to the same prepared text viewport.
        return D2D1::RectF(viewport.left + HorizontalTranslation() + caret.x,
                           viewport.top + caret.y - _state->scrollDip,
                           viewport.left + HorizontalTranslation() + caret.x + 1,
                           viewport.top + caret.y + caret.height - _state->scrollDip);
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}
std::optional<std::vector<D2D1_RECT_F>> RichTextEditor::GetTextInputRangeRects(const ControlHost& host, size_t sourceStart, size_t sourceEnd) const
{
    if (GetHost() != &host || ! GetTextInputViewportRect() || sourceStart > sourceEnd || ! Snapshot().IsBoundary(sourceStart) ||
        ! Snapshot().IsBoundary(sourceEnd))
        return std::nullopt;
    try
    {
        if (! LayoutIsCurrent(host))
            return std::nullopt;
        const auto& projection = _state->layout;
        const auto viewport    = TextViewport();
        std::vector<D2D1_RECT_F> rectangles;
        if (FAILED(projection.TrySourceRange(sourceStart, sourceEnd, rectangles)))
            return std::nullopt;
        for (auto& rectangle : rectangles)
        {
            rectangle.left += viewport.left + HorizontalTranslation();
            rectangle.right += viewport.left + HorizontalTranslation();
            rectangle.top += viewport.top - _state->scrollDip;
            rectangle.bottom += viewport.top - _state->scrollDip;
        }
        // Service transport needs the raw extents to report clipping truthfully.
        // UIA clips these separately and keeps hidden delimiters pixel-empty.
        // Construct the contained vector fallibly in place. Converting a vector
        // temporary into optional would invoke MSVC Debug's noexcept move.
        return std::optional<std::vector<D2D1_RECT_F>>(std::in_place, rectangles);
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
std::optional<size_t> RichTextEditor::HitTestTextInputPoint(const ControlHost& host, D2D1_POINT_2F point) const noexcept
{
    if (GetHost() != &host || ! GetTextInputViewportRect() || ! std::isfinite(point.x) || ! std::isfinite(point.y))
        return std::nullopt;
    try
    {
        if (! LayoutIsCurrent(host))
            return std::nullopt;
        const auto viewport = TextViewport();
        RichText::Detail::SourceCaretHit hit{};
        if (FAILED(_state->layout.TryHitTestSource(point.x - viewport.left - HorizontalTranslation(), point.y - viewport.top + _state->scrollDip, hit)))
            return std::nullopt;
        return hit.position;
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}
bool RichTextEditor::ExportTextInputState(TextInputState& state) const
{
    state                = {};
    state.text           = GetText();
    const auto selection = GetSelection();
    state.caretIndex     = selection.caret;
    if (selection.anchor != selection.caret)
        state.selectionAnchorIndex = selection.anchor;
    state.readOnly  = ! Editable();
    state.multiline = true;
    return true;
}
bool RichTextEditor::KeepsDefaultTextInputState() const noexcept
{
    return typeid(*this) == typeid(RichTextEditor);
}
void RichTextEditor::ExportTextInputSource(SharedTextInputState& state) const
{
    // The same fields as ExportTextInputState, with the document as its immutable revision: no flatten and no copy. The
    // retained contiguous copy rides along only when it is of exactly this revision.
    const auto source    = Snapshot();
    const auto selection = GetSelection();
    state                = {};
    state.caretIndex     = selection.caret;
    if (selection.anchor != selection.caret)
        state.selectionAnchorIndex = selection.anchor;
    state.readOnly  = ! Editable();
    state.multiline = true;
    if (_state->textInputSource && _state->textInputText && _state->textInputSource->IsSameRevision(source))
        state.text = _state->textInputText;
    state.source = source;
}
SharedText RichTextEditor::TextInputText(const RichText::SourceSnapshot& source) const
{
    auto& state = *_state;
    if (state.textInputSource && state.textInputText && state.textInputSource->IsSameRevision(source))
        return state.textInputText;
    // Only the current revision is kept, and only while the editor has focus (text input reads only the focused control; a
    // store restoring a composition after focus left reads an unfocused one): an older revision or an unfocused editor gets
    // a one-off copy that the editor does not keep.
    if (! source.IsSameRevision(Snapshot()) || ! HasFocus())
        return MaterializeSharedText(source);
    if (state.textInputSource && state.textInputText && state.textInputText.use_count() == 1)
    {
        const auto range = source.ChangedRangeFrom(*state.textInputSource);
        if (range.kind == RichText::SourceChangeKind::TrackedEdits)
        {
            // Nothing else holds the copy (use_count is 1 and no weak reference exists), so MutableSharedText writes it in
            // place when its capacity suffices: only the changed range is read out of the tree. Otherwise it copies first.
            std::wstring replacement(0u, L'\0');
            if (source.TrySlice(range.begin, range.currentEnd, replacement) == RichText::SourceResult::Success)
            {
                auto& text = MutableSharedText(state.textInputText, source.Length());
                text.replace(range.begin, range.previousEnd - range.begin, replacement);
                state.textInputSource = source;
                return state.textInputText;
            }
        }
    }
    auto text             = MaterializeSharedText(source);
    state.textInputText   = text;
    state.textInputSource = source;
    return text;
}
SharedText SharedTextInputAccess::RetainedRichTextInputCopy(const Control& control, std::optional<RichText::SourceSnapshot>* source) noexcept
{
    const auto* editor = dynamic_cast<const RichTextEditor*>(&control);
    if (source)
        *source = editor ? editor->_state->textInputSource : std::nullopt;
    return editor ? editor->_state->textInputText : SharedText();
}
bool RichTextEditor::ShowsTextInputText(const SharedText& text) const noexcept
{
    if (! text)
        return false;
    const auto source = Snapshot();
    if (_state->textInputText == text && _state->textInputSource && _state->textInputSource->IsSameRevision(source))
        return true;
    return source.MatchesText(*text);
}
bool RichTextEditor::ImportTextInputText(ControlHost& host, SharedText text, const TextInputState& fields, bool notifyChange)
{
    if (! text)
        return false;
    // `text` (a parameter, so a reference of its own) pins the buffer while the import reads it in place, across the
    // notifications the import may re-enter, whatever the store, the host cache or this editor then hold.
    return ImportTextInputView(host, *text, fields, notifyChange, &text);
}
bool RichTextEditor::ImportTextInputState(ControlHost& host, const TextInputState& state, bool notifyChange)
{
    return ImportTextInputView(host, state.text, state, notifyChange, nullptr);
}
bool RichTextEditor::ImportTextInputView(ControlHost& host, std::wstring_view text, const TextInputState& state, bool notifyChange, const SharedText* buffer)
{
    if (GetHost() != &host || state.masked || ! state.multiline || (notifyChange && ! Editable()))
        return false;
    const RichText::Selection selection{state.selectionAnchorIndex.value_or(state.caretIndex), state.caretIndex};
    // Hosts restore entry source before a notifying commit. Preview updates,
    // cancellation and selection-only imports preserve both undo and redo.
    const auto previousSelection = GetSelection();
    bool changed{};
    const auto result =
        notifyChange ? _state->document.TryReplaceWholeText(text, selection, changed) : _state->document.TryReplaceTransient(text, selection, changed);
    if (result != RichText::SourceResult::Success)
        return false;
    if (buffer && *buffer && HasFocus())
    {
        // The document now shows exactly the buffer's text (the transaction validated and applied it whole). Keep the buffer
        // as the text-input copy of this revision before any notification runs, so the synchronization and reads that
        // follow share it instead of copying. A later edit (a callback's included) moves to a new revision and leaves this
        // copy stale, never wrong: it is keyed by revision identity. An unfocused editor (a restore after focus left) keeps
        // no copy, so it holds none after its focus loss.
        _state->textInputText   = *buffer;
        _state->textInputSource = Snapshot();
    }
    // A silent, exact no-op import must not discard prepared command state. The
    // document transaction above has already validated and normalized the source
    // and selection. An active gesture still needs its normal cancellation path.
    if (! notifyChange && ! changed && selection == previousSelection && ! _state->IsPointerDragActive())
    {
        // Composition clauses and conversion targets belong to the host's
        // native state, independently of source/selection and prepared commands.
        _state->overlaySelectionDirty = true;
        const auto lifetime           = GetLifetimeToken();
        auto* boundHost               = GetHost();
        RequestContentPreparation(false);
        if (! lifetime.expired() && GetHost() == boundHost)
            RequestInvalidate();
        return true;
    }
    _state->CancelPointerGesture();
    if (changed || selection != previousSelection)
        _state->sourceCaretSite = RichText::MarkdownNoNode;
    if (notifyChange)
        Changed(changed, false);
    else
    {
        if (changed)
        {
            _state->highlights.clear();
            _state->decorations.clear();
            _state->decorationStatus = RichTextDecorationStatus::None;
            _state->images.Cancel();
            UpdateSemanticSourceRegion();
            RetireSemanticAccessibility();
            _state->rejections.ResetForLayoutChange();
            RetireLayout(true);
        }
        SelectionChanged(false);
    }
    return true;
}
void RichTextEditor::Paint(ControlHost& host) const
{
    _state->caretInkKnown = false; // known again only where this paint works the caret's ink out
    // Hosts can paint a concrete control directly as their root. A hidden root
    // must not recreate the layout retired by OnHidden or expose its text.
    if (! IsVisible())
        return;
    auto* context = host.GetDeviceContext();
    if (! context)
        Failure::FailContract(E_UNEXPECTED);
    auto style             = ResolveTextFieldVisualStyle(host.GetTheme(), IsEnabled(), IsHovered(), HasFocus(), HasFocus() && host.IsKeyboardFocusVisible());
    const auto& appearance = _state->appearance;
    if (appearance.blendWithWindowBackground)
        style.fill = host.GetTheme().windowBackground;
    if (appearance.drawBorder)
        DrawRoundedRect(host, GetBounds(), style.fill, style.border, 4.0f);
    else if (auto* const fill = host.GetSolidBrush(style.fill))
        context->FillRectangle(GetBounds(), fill);
    const bool showFocusIndicator = appearance.drawFocusIndicator || host.GetTheme().highContrast;
    if (showFocusIndicator && ! appearance.drawBorder && (style.showFocus || (host.GetTheme().highContrast && HasFocus())))
    {
        if (auto* const focusStroke = host.GetSolidBrush(host.GetTheme().focusStroke))
        {
            const auto bounds = GetBounds();
            context->DrawRectangle(D2D1::RectF(bounds.left + 1.0f, bounds.top + 1.0f, bounds.right - 1.0f, bounds.bottom - 1.0f), focusStroke, 1.0f);
        }
    }
    if (showFocusIndicator && style.showFocus && appearance.drawBorder)
    {
        if (auto* const accent = host.GetSolidBrush(host.GetTheme().accent))
        {
            const auto bounds = GetBounds();
            context->DrawLine(D2D1::Point2F(bounds.left + 4, bounds.bottom - 1), D2D1::Point2F(bounds.right - 4, bounds.bottom - 1), accent, 2.0f);
        }
    }
    const auto reportLayoutDrawStatus = [](HRESULT status) noexcept
    {
        if (SUCCEEDED(status))
        {
            return true;
        }
        if (IsDeviceLossHResult(status) || status == D2DERR_INVALID_TARGET)
        {
            Debug::Warning(L"DxUi::RichTextEditor: recoverable graphics failure during paint (0x{:08X}); deferring to host recovery", status);
            return false;
        }
        Failure::FailContract(status);
    };
    const auto viewport = TextViewport();
    if (viewport.right <= viewport.left || viewport.bottom <= viewport.top)
        return;
    if (! LayoutIsCurrent(host))
    {
        // A partial (viewport-first) publication: its laid chunks' text only, at the anchored scroll offset (W7.3).
        const auto& partial = _state->partialView;
        if (partial && _state->layout.Partial() && GetHost() == &host && Revision() == partial->revision && _state->bindingRevision == partial->binding &&
            host.GetTypographyRevision() == partial->typography && host.GetResourceGeneration() == partial->resources &&
            std::max(1.0f, viewport.right - viewport.left) == partial->width)
        {
            auto* const textBrush = host.GetSolidBrush(style.text);
            if (! textBrush)
                return;
            context->PushAxisAlignedClip(viewport, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            const auto restoreClip = wil::scope_exit([context]() noexcept { context->PopAxisAlignedClip(); });
            const auto origin      = D2D1::Point2F(viewport.left + HorizontalTranslation(), viewport.top - partial->scrollDip);
            const HRESULT status =
                _state->layout.DrawPartial(context, textBrush, origin, partial->scrollDip, partial->scrollDip + viewport.bottom - viewport.top);
            if (! reportLayoutDrawStatus(status))
                return;
        }
        return;
    }
    auto& state                 = *_state;
    auto* textBrush             = host.GetSolidBrush(style.text);
    auto* selectedTextBrush     = host.GetSolidBrush(style.selectionText);
    auto* selectionBrush        = host.GetSolidBrush(style.selectionFill);
    auto* caretBrush            = host.GetSolidBrush(style.caret);
    const bool subtleMarkdown   = state.mode == RichText::ViewMode::Rich && appearance.markdownPresentation == RichText::MarkdownPresentationStyle::Subtle;
    auto* semanticDecoration    = subtleMarkdown ? host.GetSolidBrush(host.GetTheme().highContrast ? style.text : host.GetTheme().borderDefault) : caretBrush;
    auto* quoteFill             = subtleMarkdown ? host.GetSolidBrush(ResolveMarkdownQuoteFill(host.GetTheme(), style)) : nullptr;
    const auto* semanticInfo    = state.layout.SemanticGeometry();
    const bool hasNativeObjects = semanticInfo && semanticInfo->HasNativeObjects();
    ID2D1Brush* diagramFill     = nullptr;
    ID2D1Brush* selectedDiagramFill = nullptr;
    if (semanticInfo && (semanticInfo->HasNativeObjects() || subtleMarkdown || semanticInfo->HasMarkedText()))
    {
        auto opaque = style.fill;
        opaque.a    = 1.0f;
        diagramFill = host.GetSolidBrush(opaque);
        // Diagram nodes and crossing-label backing are opaque. Resolve the
        // selection surface first so their final pass cannot cover the
        // selected background with the ordinary input surface.
        selectedDiagramFill = host.GetSolidBrush(CompositeOverBackground(style.selectionFill, opaque));
    }
    const auto selection   = state.document.GetSelection();
    const auto& projection = state.layout;
    const std::span<const D2D1_RECT_F> rectangles =
        state.overlaySelectionDirty ? std::span<const D2D1_RECT_F>{} : std::span<const D2D1_RECT_F>(state.selectionRectangles);
    const auto origin = D2D1::Point2F(viewport.left + HorizontalTranslation(), viewport.top - state.scrollDip);
    Detail::NoteMotionOffsetPaint(Detail::ScrollGlides(state.scrollFeel.get()));
    {
        context->PushAxisAlignedClip(viewport, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        const auto restoreClip                                        = wil::scope_exit([context]() noexcept { context->PopAxisAlignedClip(); });
        const std::span<const State::DecorationRectangle> decorations = state.overlayHighlightsDirty
                                                                            ? std::span<const State::DecorationRectangle>{}
                                                                            : std::span<const State::DecorationRectangle>(state.decorationRectangles);
        const float visibleBottom                                     = state.scrollDip + viewport.bottom - viewport.top;
        if (semanticInfo && semanticInfo->Paged())
            semanticInfo->DrawPageOutlines(*context, semanticDecoration, origin, state.scrollDip, visibleBottom);
        if (! state.overlayHighlightsDirty)
            state.decorationPaintIndex.ForEach(state.scrollDip,
                                               visibleBottom,
                                               [&](size_t index)
            {
                const auto& decoration = decorations[index];
                if (decoration.kind != RichTextDecorationKind::Background)
                    return;
                auto color = DecorationColor(host.GetTheme(), decoration.role);
                if (! host.GetTheme().highContrast)
                    color.a *= .18f;
                auto* const brush = host.GetSolidBrush(color);
                if (! brush)
                    return;
                const auto& rectangle = decoration.rectangle;
                const auto bounds = D2D1::RectF(rectangle.left + origin.x, rectangle.top + origin.y, rectangle.right + origin.x, rectangle.bottom + origin.y);
                if (host.GetTheme().highContrast)
                    context->DrawRectangle(bounds, brush);
                else
                    context->FillRectangle(bounds, brush);
            });
        const std::span<const State::HighlightRectangle> highlights =
            state.overlayHighlightsDirty ? std::span<const State::HighlightRectangle>{} : std::span<const State::HighlightRectangle>(state.highlightRectangles);
        const auto firstHighlight = state.overlayHighlightsDirty
                                        ? 0u
                                        : static_cast<size_t>(std::upper_bound(state.highlightBottoms.begin(), state.highlightBottoms.end(), state.scrollDip) -
                                                              state.highlightBottoms.begin());
        for (size_t highlightIndex = firstHighlight; highlightIndex < highlights.size(); ++highlightIndex)
        {
            const auto& highlight = highlights[highlightIndex];
            if (highlight.rectangle.top >= state.scrollDip + viewport.bottom - viewport.top)
                break;
            auto color = host.GetTheme().selectionFill;
            color.a *= host.GetTheme().highContrast ? 1.0f : highlight.current ? 0.38f : 0.18f;
            auto* const brush = host.GetSolidBrush(color);
            if (! brush)
                continue;
            const auto& rectangle = highlight.rectangle;
            const auto bounds     = D2D1::RectF(rectangle.left + origin.x, rectangle.top + origin.y, rectangle.right + origin.x, rectangle.bottom + origin.y);
            if (host.GetTheme().highContrast)
                context->DrawRectangle(bounds, brush, highlight.current ? 2.0f : 1.0f);
            else
                context->FillRectangle(bounds, brush);
        }
        RichText::LinkDrawing links;
        if (semanticInfo && semanticInfo->HasMarkedText())
        {
            links.markedTextFill    = host.GetSolidBrush(ResolveMarkdownQuoteFill(host.GetTheme(), style));
            links.outlineMarkedText = host.GetTheme().highContrast;
        }
        links.brush     = appearance.useAccentLinkColor && IsEnabled() ? host.GetSolidBrush(host.GetTheme().accent) : nullptr;
        links.underline = state.linkUnderlinePolicy == RichTextLinkUnderlinePolicy::Always || host.GetTheme().highContrast;
        links.hover     = state.hoveredLink;
        links.caret     = CaretLinkDisplayRange();
        if (state.mode == RichText::ViewMode::Source && appearance.colorizeMarkdownSource && ! host.GetTheme().highContrast)
        {
            if (state.sourceInkPublishedRevision == Revision())
                links.inkRanges = state.sourceInk.Ranges();
            links.directSourceInkPreview = appearance.directSourceInkPreview;
            // Keep the ordinary first pass beneath true selection. Translucent
            // selection fill and antialiased selected glyph edges must never retain
            // colored syntax ink from underneath their selected-text pass.
            if (selection.anchor != selection.caret)
                links.inkExclusion = RichText::MarkdownRange{projection.ToDisplay(selection.Start()), projection.ToDisplay(selection.End())};
            links.inkBrushes = {
                host.GetSolidBrush(host.GetTheme().subduedText), host.GetSolidBrush(host.GetTheme().accent), host.GetSolidBrush(host.GetTheme().accent)};
        }
        if (state.mode == RichText::ViewMode::Rich && state.codeTokenizer && state.codeInkState.publishedGeneration == state.layout.Generation() &&
            ! state.codeInkState.ranges.empty() && ! host.GetTheme().highContrast)
        {
            links.inkRanges = state.codeInkState.ranges;
            if (selection.anchor != selection.caret)
                links.inkExclusion = RichText::MarkdownRange{projection.ToDisplay(selection.Start()), projection.ToDisplay(selection.End())};
            links.inkBrushes = {
                host.GetSolidBrush(host.GetTheme().subduedText), host.GetSolidBrush(host.GetTheme().accent), host.GetSolidBrush(host.GetTheme().accent)};
        }
        if (state.mode == RichText::ViewMode::Source && appearance.sourceWhitespaceMarks &&
            state.sourceGuides.HasPublication(state.layout.Generation(), appearance.sourceLineNumbers, true))
        {
            if (auto* const guideBrush = host.GetSolidBrush(host.GetTheme().highContrast ? style.text : host.GetTheme().subduedText))
            {
                const auto marks = state.sourceGuides.Marks();
                auto first       = std::lower_bound(marks.begin(), marks.end(), state.scrollDip, [](const auto& mark, float top) { return mark.y < top; });
                while (first != marks.begin() && (first - 1)->y + (first - 1)->height > state.scrollDip)
                    --first;
                for (auto item = first; item != marks.end() && item->y < state.scrollDip + viewport.bottom - viewport.top; ++item)
                {
                    const auto& mark = *item;
                    const float x = origin.x + mark.x, y = origin.y + mark.y + mark.height * 0.55f;
                    if (y < viewport.top || y >= viewport.bottom || x < viewport.left - 16.0f || x > viewport.right + 16.0f)
                        continue;
                    if (mark.kind == L' ')
                        context->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + mark.width * 0.5f, y), 1.0f, 1.0f), guideBrush);
                    else
                    {
                        const float end = x + (mark.kind == L'\t' ? std::max(3.0f, mark.width - 2.0f) : 5.0f);
                        context->DrawLine(D2D1::Point2F(x + 1.0f, y), D2D1::Point2F(end, y), guideBrush);
                        context->DrawLine(D2D1::Point2F(end - 2.0f, y - 2.0f), D2D1::Point2F(end, y), guideBrush);
                        context->DrawLine(D2D1::Point2F(end - 2.0f, y + 2.0f), D2D1::Point2F(end, y), guideBrush);
                    }
                }
            }
        }
        const bool dimmed = state.focusMode && state.mode == RichText::ViewMode::Rich && ! host.GetTheme().highContrast && IsEnabled();
        auto* subdued     = dimmed ? host.GetSolidBrush(host.GetTheme().subduedText) : textBrush;
        if (dimmed)
        {
            links.emphasis          = ActiveParagraphDisplayRange();
            links.emphasisBrush     = textBrush;
            links.inactiveLinkBrush = subdued;
        }
        const bool decorated =
            links.markedTextFill || ! links.inkRanges.empty() || dimmed || (state.mode == RichText::ViewMode::Rich && (links.brush || ! links.underline));
        const RichText::Detail::DiagramColorContext diagramColors{style.text, style.text, style.fill};
        auto diagramSurface = style.fill;
        diagramSurface.a    = 1.f;
        // Contrast and brush creation run in preparation. Selected, dimmed and
        // stale-color passes retain their caller-resolved opaque surface.
        auto* labelFill = ! host.GetTheme().highContrast && ! dimmed && state.diagramLabelFill && state.diagramLabelResources == host.GetResourceGeneration() &&
                                  state.diagramLabelBinding == state.bindingRevision && State::SameColor(state.diagramLabelInk, style.text) &&
                                  State::SameColor(state.diagramLabelSurface, diagramSurface)
                              ? state.diagramLabelFill.get()
                              : nullptr;
        auto* const baseDecoration = dimmed ? subdued : semanticDecoration;
        if (subdued && (! state.layout.Semantic() || (baseDecoration && (! hasNativeObjects || diagramFill))))
        {
            RichText::Detail::CalloutPalette callouts{};
            const bool useCallouts =
                ! dimmed && ! host.GetTheme().highContrast && state.callouts && state.callouts->Matches(host, State::PreparedCallouts::Colors(host.GetTheme()));
            if (useCallouts)
                for (std::size_t index = 0u; index < callouts.size(); ++index)
                    callouts[index] = {state.callouts->brushes[index * 2u].get(), state.callouts->brushes[index * 2u + 1u].get()};
            const HRESULT status = state.layout.TryDraw(
                context,
                subdued,
                baseDecoration,
                origin,
                state.scrollDip,
                state.scrollDip + viewport.bottom - viewport.top,
                diagramFill,
                1.0f,
                decorated ? &links : nullptr,
                quoteFill,
                ! host.GetTheme().highContrast && ! dimmed ? &diagramColors : nullptr,
                ! host.GetTheme().highContrast && ! dimmed && state.calloutAccent && state.calloutAccentResources == host.GetResourceGeneration() &&
                        state.calloutAccentBinding == state.bindingRevision && state.calloutAccentColor.r == host.GetTheme().accent.r &&
                        state.calloutAccentColor.g == host.GetTheme().accent.g && state.calloutAccentColor.b == host.GetTheme().accent.b &&
                        state.calloutAccentColor.a == host.GetTheme().accent.a
                    ? state.calloutAccent.get()
                    : subdued,
                ! host.GetTheme().highContrast && ! dimmed && state.propertiesInk && state.propertiesInkResources == host.GetResourceGeneration() &&
                        state.propertiesInkBinding == state.bindingRevision && state.propertiesInkColor.r == host.GetTheme().subduedText.r &&
                        state.propertiesInkColor.g == host.GetTheme().subduedText.g && state.propertiesInkColor.b == host.GetTheme().subduedText.b &&
                        state.propertiesInkColor.a == host.GetTheme().subduedText.a
                    ? state.propertiesInk.get()
                    : nullptr,
                true,
                labelFill,
                useCallouts ? &callouts : nullptr);
            if (! reportLayoutDrawStatus(status))
                return;
        }
        bool decorationDrawAborted = false;
        if (! state.overlayHighlightsDirty)
            state.decorationPaintIndex.ForEach(state.scrollDip,
                                               visibleBottom,
                                               [&](size_t index)
            {
                if (decorationDrawAborted)
                    return;
                const auto& decoration = decorations[index];
                if (decoration.kind == RichTextDecorationKind::Background)
                    return;
                const auto& rectangle = decoration.rectangle;
                const auto bounds = D2D1::RectF(rectangle.left + origin.x, rectangle.top + origin.y, rectangle.right + origin.x, rectangle.bottom + origin.y);
                if (bounds.bottom + 3.0f <= viewport.top || bounds.top - 3.0f >= viewport.bottom || bounds.right + 3.0f <= viewport.left ||
                    bounds.left - 3.0f >= viewport.right)
                    return;
                auto* const brush = host.GetSolidBrush(DecorationColor(host.GetTheme(), decoration.role));
                if (! brush)
                    return;
                if (decoration.kind == RichTextDecorationKind::Foreground)
                {
                    if (state.layout.Semantic() && hasNativeObjects && ! diagramFill)
                        return;
                    context->PushAxisAlignedClip(bounds, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                    const auto restoreDecorationClip = wil::scope_exit([context]() noexcept { context->PopAxisAlignedClip(); });
                    const HRESULT status =
                        state.layout.TryDraw(context, brush, brush, origin, rectangle.top, rectangle.bottom, diagramFill, 1.0f, nullptr, quoteFill);
                    if (! reportLayoutDrawStatus(status))
                        decorationDrawAborted = true;
                }
                else if (decoration.kind == RichTextDecorationKind::Underline)
                    context->DrawLine(D2D1::Point2F(bounds.left, bounds.bottom - 1.0f), D2D1::Point2F(bounds.right, bounds.bottom - 1.0f), brush, 1.0f);
                else
                {
                    DrawSquiggle(context, state.squiggle.get(), brush, bounds, viewport, origin.x);
                }
            });
        if (decorationDrawAborted)
            return;
        auto selectedLinks              = links;
        selectedLinks.brush             = selectedTextBrush;
        selectedLinks.emphasisBrush     = selectedTextBrush;
        selectedLinks.inactiveLinkBrush = selectedTextBrush;
        selectedLinks.inkBrushes.fill(selectedTextBrush);
        selectedLinks.markedTextFill   = selectedDiagramFill;
        const bool canDrawSelectedText = selectedTextBrush && (! state.layout.Semantic() || ! hasNativeObjects || selectedDiagramFill);
        bool selectionVisible          = false;
        for (const auto& rectangle : rectangles)
        {
            const auto translated = D2D1::RectF(rectangle.left + origin.x, rectangle.top + origin.y, rectangle.right + origin.x, rectangle.bottom + origin.y);
            if (translated.bottom <= viewport.top || translated.top >= viewport.bottom)
                continue;
            if (selectionBrush)
                context->FillRectangle(translated, selectionBrush);
            selectionVisible = true;
            if (state.selectionMask || ! canDrawSelectedText)
                continue;
            context->PushAxisAlignedClip(translated, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            const auto restoreSelectionClip = wil::scope_exit([context]() noexcept { context->PopAxisAlignedClip(); });
            const HRESULT status            = state.layout.TryDraw(context,
                                                                   selectedTextBrush,
                                                                   selectedTextBrush,
                                                                   origin,
                                                                   rectangle.top,
                                                                   rectangle.bottom,
                                                                   selectedDiagramFill,
                                                                   0.65f,
                                                                   decorated ? &selectedLinks : nullptr,
                                                                   subtleMarkdown ? selectedDiagramFill : nullptr);
            if (! reportLayoutDrawStatus(status))
                return;
        }
        if (selectionVisible && state.selectionMask && state.selectionLayer && canDrawSelectedText)
        {
            const auto parameters = D2D1::LayerParameters1(viewport,
                                                           state.selectionMask.get(),
                                                           D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                                           D2D1::Matrix3x2F::Translation(origin.x, origin.y),
                                                           1.0f,
                                                           nullptr,
                                                           D2D1_LAYER_OPTIONS1_INITIALIZE_FROM_BACKGROUND);
            const CountedPaintLayer selectionLayer(host, *context, parameters, state.selectionLayer.get());
            const HRESULT status = state.layout.TryDraw(context,
                                                        selectedTextBrush,
                                                        selectedTextBrush,
                                                        origin,
                                                        state.scrollDip,
                                                        state.scrollDip + viewport.bottom - viewport.top,
                                                        selectedDiagramFill,
                                                        0.65f,
                                                        decorated ? &selectedLinks : nullptr,
                                                        subtleMarkdown ? selectedDiagramFill : nullptr);
            if (! reportLayoutDrawStatus(status))
                return;
        }
        if (! state.overlaySelectionDirty && caretBrush && ! GetTableCellRange())
        {
            const auto underline = [&](std::span<const D2D1_RECT_F> ranges, float thickness)
            {
                for (const auto& rect : ranges)
                    context->DrawLine(D2D1::Point2F(rect.left + origin.x, rect.bottom + origin.y - 1),
                                      D2D1::Point2F(rect.right + origin.x, rect.bottom + origin.y - 1),
                                      caretBrush,
                                      thickness);
            };
            underline(state.compositionRectangles, 1.0f);
            underline(state.conversionRectangles, 2.0f);
        }
        if (semanticInfo && IsEnabled() && state.HasCodeCopy())
        {
            const auto& feedback = state.codeCopyFeedback;
            semanticInfo->DrawCodeCopyActions(context,
                                              textBrush,
                                              semanticDecoration,
                                              diagramFill,
                                              origin,
                                              state.scrollDip,
                                              visibleBottom,
                                              state.nativeCodeCopy,
                                              state.hoveredCode,
                                              feedback ? feedback->element : RichText::MarkdownNoNode,
                                              feedback ? feedback->progress : 0.f);
        }
        if (HasFocus() && IsEnabled() && state.keyboardNavigationElement != RichText::MarkdownNoNode &&
            state.keyboardNavigationDocument.lock() == GetAcknowledgedSemanticDocument(host))
        {
            if (auto* const focusStroke = host.GetSolidBrush(host.GetTheme().focusStroke))
                if (const auto bounds = GetSemanticElementBounds(host, state.keyboardNavigationElement))
                    context->DrawRectangle(*bounds, focusStroke, 1.0f);
        }
        if (HasFocus() && IsEnabled() && state.keyboardNavigationElement == RichText::MarkdownNoNode)
        {
            const auto caret =
                state.layout.SourceCaret(selection.caret, state.sourceCaretSite, state.CaretAffinityAt(selection.caret, state.document._selectionEpoch));
            const float x = std::clamp(origin.x + caret.x, viewport.left, std::max(viewport.left, viewport.right - 1.0f));
            // A 1 DIP line centred on x with flat caps, under the viewport clip; worked out while the caret is hidden too (W4.7).
            state.caretInkDip = D2D1::RectF(std::max(x - 0.5f, viewport.left),
                                            std::max(std::min(origin.y + caret.y, origin.y + caret.y + caret.height), viewport.top),
                                            std::min(x + 0.5f, viewport.right),
                                            std::min(std::max(origin.y + caret.y, origin.y + caret.y + caret.height), viewport.bottom));
            if (state.caretInkDip.right <= state.caretInkDip.left || state.caretInkDip.bottom <= state.caretInkDip.top)
                state.caretInkDip = {};
            state.caretInkKnown = true;
            if (caretBrush && CaretClockAccess::Shown(host, *this))
                context->DrawLine(D2D1::Point2F(x, origin.y + caret.y), D2D1::Point2F(x, origin.y + caret.y + caret.height), caretBrush, 1.0f);
        }
    }
    if (state.mode == RichText::ViewMode::Source && appearance.sourceLineNumbers &&
        state.sourceGuides.HasPublication(state.layout.Generation(), true, appearance.sourceWhitespaceMarks))
    {
        const auto outer       = GetBounds();
        const auto gutterWidth = std::min(SourceGutterWidth(), std::max(0.0f, viewport.right - viewport.left - 1.0f));
        const auto gutter = IsRightToLeft() ? D2D1::RectF(viewport.right, viewport.top, std::min(outer.right, viewport.right + gutterWidth), viewport.bottom)
                                            : D2D1::RectF(std::max(outer.left, viewport.left - gutterWidth), viewport.top, viewport.left, viewport.bottom);
        context->PushAxisAlignedClip(gutter, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        const auto restoreGutter = wil::scope_exit([context]() noexcept { context->PopAxisAlignedClip(); });
        if (auto* const brush = host.GetSolidBrush(host.GetTheme().highContrast ? style.text : host.GetTheme().subduedText))
        {
            const auto numbers = state.sourceGuides.Numbers();
            auto first = std::lower_bound(numbers.begin(), numbers.end(), state.scrollDip, [](const auto& number, float top) { return number.y < top; });
            while (first != numbers.begin() && (first - 1)->y + (first - 1)->layout->Height() > state.scrollDip)
                --first;
            for (auto item = first; item != numbers.end() && item->y < state.scrollDip + viewport.bottom - viewport.top; ++item)
                item->layout->Draw(context, brush, D2D1::Point2F(gutter.left + 2.0f, viewport.top + item->y - state.scrollDip));
        }
    }
    const float height = std::max(0.0f, viewport.bottom - viewport.top);
    const float extent = std::max(0.0f, state.layout.Height() - height);
    if (appearance.showVerticalScrollbar && extent > 0.0f)
    {
        const auto track = ScrollbarTrack();
        const auto thumb = ComputeScrollbarThumbRect(track, ScrollbarOrientation::Vertical, height, state.layout.Height(), state.scrollDip, extent);
        PaintScrollbar(host, track, thumb, ResolveScrollbarVisuals(host.GetTheme(), false, false, state.IsScrollbarDragging()));
    }
}
bool RichTextEditor::Tick(ControlHost& host, uint64_t nowTickMs)
{
    auto& state    = *_state;
    bool scrolling = false;
    if (state.scrollFeel && state.scrollFeel->vertical.IsMoving())
    {
        // W5.7: the wheel's spring. An offset something else set (a key, the scroll bar, the application) stops it there.
        const auto info = GetScrollInfo();
        if (! info)
            state.scrollFeel->vertical.Snap(state.scrollFeel->verticalDrawn);
        else
        {
            Detail::SyncScrollAxis(state.scrollFeel->vertical,
                                   state.scrollFeel->verticalDrawn,
                                   static_cast<double>(info->offsetDip),
                                   static_cast<double>((std::max)(0.0f, info->contentHeightDip - info->viewportHeightDip)),
                                   static_cast<double>(info->viewportHeightDip));
            const uint64_t nowUs = nowTickMs * 1'000u;
            state.scrollFeel->vertical.Advance(nowUs, Detail::ThemeMotionPolicy(host.GetTheme()));
            const auto lifetime = GetLifetimeToken();
            ApplyWheelScrollMotion(host, nowUs);
            if (lifetime.expired() || GetHost() != &host)
                return false; // the scroll callback retired this control
            scrolling = _state->scrollFeel && _state->scrollFeel->vertical.IsMoving();
        }
    }
    if (auto* autoScroll = std::get_if<State::MiddleAutoScrollGesture>(&state.pointerGesture); autoScroll && IsEnabled() && IsVisible())
    {
        const auto info      = GetScrollInfo();
        const float delta    = autoScroll->point.y - autoScroll->origin.y;
        const float velocity = std::abs(delta) <= 8.0f ? 0.0f : std::clamp(delta * 4.0f, -800.0f, 800.0f);
        if (! autoScroll->lastTickMs || nowTickMs < *autoScroll->lastTickMs)
            autoScroll->lastTickMs = nowTickMs;
        const auto elapsed     = std::min<uint64_t>(nowTickMs - *autoScroll->lastTickMs, 50u);
        autoScroll->lastTickMs = nowTickMs;
        if (info && velocity != 0.0f)
        {
            const float next = std::clamp(
                info->offsetDip + velocity * static_cast<float>(elapsed) / 1000.0f, 0.0f, std::max(0.0f, info->contentHeightDip - info->viewportHeightDip));
            if (next != info->offsetDip)
            {
                static_cast<void>(SetScrollOffsetDip(next));
                return true; // The scroll callback may retire this control.
            }
            if (elapsed == 0u)
                return true;
        }
    }
    bool copyAnimating = false;
    bool copyChanged   = false;
    if (auto& feedback = state.codeCopyFeedback; feedback && feedback->progress < 1.f && IsEnabled() && IsVisible())
    {
        constexpr uint64_t animationMs = 160u;
        const auto elapsed             = nowTickMs < feedback->started ? 0u : (std::min)(nowTickMs - feedback->started, animationMs);
        const bool draws               = Detail::ThemeMotionPolicy(host.GetTheme()).Allows(MotionClass::Spatial);
        const float progress           = draws ? static_cast<float>(elapsed) / static_cast<float>(animationMs) : 1.f;
        copyChanged                    = std::exchange(feedback->progress, progress) != progress;
        copyAnimating                  = progress < 1.f;
    }
    // The host's caret clock flips the phase on the host's (or the application's) clock and arms the next flip. No uptime,
    // private timer or thread is introduced by this control.
    const bool caretChanged = HasFocus() && IsVisible() && CaretClockAccess::Tick(host, *this, nowTickMs);
    if (copyChanged)
        RequestInvalidate();
    else if (caretChanged)
        InvalidateCaretFlip(host, *this, state.caretInkKnown ? &state.caretInkDip : nullptr);
    return scrolling || copyAnimating;
}

void RichTextEditor::ApplyWheelScrollMotion(ControlHost& host, uint64_t nowUs) noexcept
{
    // The offset stays a float (UI_ControlsAndLayout.md, "RichTextEditor"); SetScrollOffsetDip notifies the application, which
    // may retire this editor: nothing of it is read after.
    if (! _state->scrollFeel)
        return;
    auto& feel          = *_state->scrollFeel;
    const double value  = feel.vertical.Value(nowUs);
    const bool moving   = feel.vertical.IsMoving();
    const auto lifetime = GetLifetimeToken();
    if (moving && GetHost() == &host)
        host.RequestAnimation(*this);
    try
    {
        static_cast<void>(SetScrollOffsetDip(static_cast<float>(value)));
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
    if (! lifetime.expired() && _state->scrollFeel)
        _state->scrollFeel->verticalDrawn = static_cast<double>(_state->scrollDip);
}
void RichTextEditor::StopWheelScrollMotion(ControlHost& host) noexcept
{
    // W5.7 re-review (question 6): a press of any button stops the spring where the text is drawn (the last frame shown),
    // so the press hits the text the user saw, and that text stays there.
    if (! _state->scrollFeel || ! _state->scrollFeel->vertical.IsMoving())
        return;
    auto& feel = *_state->scrollFeel;
    if (const auto info = GetScrollInfo())
        Detail::SyncScrollAxis(feel.vertical,
                               feel.verticalDrawn,
                               static_cast<double>(info->offsetDip),
                               static_cast<double>((std::max)(0.0f, info->contentHeightDip - info->viewportHeightDip)),
                               static_cast<double>(info->viewportHeightDip));
    feel.vertical.Snap(feel.verticalDrawn);
    ApplyWheelScrollMotion(host, host.GetAnimationTickMs() * 1'000u);
}

size_t RichTextEditor::HitSource(ControlHost& host, D2D1_POINT_2F point) const
{
    RequireCurrentLayout(host);
    const auto viewport = TextViewport();
    RichText::CaretAffinity affinity{};
    const auto hit = _state->layout.HitTestSource(point.x - viewport.left - HorizontalTranslation(), point.y - viewport.top + _state->scrollDip, affinity);
    _state->sourceCaretSite = hit.site;
    // A hit past a wrapped line's end keeps the caret on that line if the
    // pointer gesture places the caret there next.
    _state->ChooseCaretAffinity(hit.position, affinity, _state->document._selectionEpoch);
    return hit.position;
}
bool RichTextEditor::TrySelectTableRange(ControlHost& host, RichTextTableSelection scope)
{
    if (GetHost() != &host || ! IsEnabled() || ! Editable() || _state->sourceEditing || MarkdownCommandInputBlocked(&host, this))
        return false;
    const auto document  = GetAcknowledgedSemanticDocument(host);
    const auto* geometry = document ? _state->layout.SemanticGeometry() : nullptr;
    if (! geometry || (scope != RichTextTableSelection::Row && scope != RichTextTableSelection::Column && scope != RichTextTableSelection::Table))
        return false;

    const auto selection = GetSelection();
    const auto selected  = GetTableCellRange();
    if (! selected && selection.anchor != selection.caret)
        return false;
    const auto site =
        selected ? geometry->SourceSiteForSyntaxNode(_state->tableSelection->activeNode) : geometry->SiteForSource(selection.caret, _state->sourceCaretSite);
    const auto cell = geometry->TableCellAtSite(site);
    if (! cell)
        return false;

    const auto& table = document->Elements()[cell->table];
    const bool row = scope == RichTextTableSelection::Row, column = scope == RichTextTableSelection::Column;
    const auto first = TableCellElement(*document, cell->table, row ? cell->row : 0u, column ? cell->column : 0u);
    const auto last  = TableCellElement(*document, cell->table, row ? cell->row : table.rows - 1u, column ? cell->column : table.columns - 1u);
    if (first == RichText::MarkdownNoNode || last == RichText::MarkdownNoNode)
        return false;
    return SelectTableCellRange(host,
                                geometry->SourceSiteForSyntaxNode(document->Elements()[first].syntaxNode),
                                geometry->SourceSiteForSyntaxNode(document->Elements()[last].syntaxNode),
                                false,
                                true);
}
bool RichTextEditor::SelectTableCellRange(ControlHost& host, std::size_t anchorSite, std::size_t activeSite, bool revealCaret, bool allowSingleCell)
{
    if (! Editable() || _state->sourceEditing || MarkdownCommandInputBlocked(&host, this))
        return false;
    const auto document  = GetAcknowledgedSemanticDocument(host);
    const auto* geometry = document ? _state->layout.SemanticGeometry() : nullptr;
    if (! geometry)
        return false;
    const auto anchor = geometry->TableCellAtSite(anchorSite);
    const auto active = geometry->TableCellAtSite(activeSite);
    if (! anchor || ! active || anchor->table != active->table || (! allowSingleCell && anchor->element == active->element && ! GetTableCellRange()))
        return false;
    const auto caret =
        active->emptyInsertion != RichText::MarkdownNoNode ? active->emptyInsertion : document->Syntax()->Nodes()[active->syntaxNode].block.content.first;
    _state->document.SetSelection({caret, caret});
    _state->sourceCaretSite = activeSite;
    const RichTextTableCellRange range{anchor->table,
                                       std::min(anchor->row, active->row),
                                       std::max(anchor->row, active->row),
                                       std::min(anchor->column, active->column),
                                       std::max(anchor->column, active->column)};
    _state->tableSelection = State::TableSelection{document, range, anchor->syntaxNode, active->syntaxNode, _state->document._selectionEpoch};
    SelectionChanged(true, false, true, revealCaret);
    return true;
}
bool RichTextEditor::ExtendTableCellRange(ControlHost& host, UINT key)
{
    const auto document  = GetAcknowledgedSemanticDocument(host);
    const auto* geometry = document ? _state->layout.SemanticGeometry() : nullptr;
    if (! geometry)
        return false;
    const auto selected   = GetTableCellRange();
    const auto activeSite = selected ? geometry->SourceSiteForSyntaxNode(_state->tableSelection->activeNode)
                                     : geometry->SiteForSource(GetSelection().caret, _state->sourceCaretSite);
    const auto cell       = geometry->TableCellAtSite(activeSite);
    if (! cell)
        return false;
    const auto anchorSite = selected ? geometry->SourceSiteForSyntaxNode(_state->tableSelection->anchorNode) : activeSite;
    const bool across     = key == VK_LEFT || key == VK_RIGHT;
    if (across && ! selected)
    {
        const auto next = geometry->StepSource(GetSelection().caret, activeSite, key == VK_RIGHT);
        return SelectTableCellRange(host, anchorSite, geometry->SiteForSource(next.position, next.site), true);
    }
    const bool forward = across ? (key == VK_RIGHT) != IsRightToLeft() : key == VK_DOWN;
    const auto index   = across ? cell->column : cell->row;
    if (! forward && index == 0u)
        return selected.has_value();
    const auto next    = forward ? index + 1u : index - 1u;
    const auto element = TableCellElement(*document, cell->table, across ? cell->row : next, across ? next : cell->column);
    if (element == RichText::MarkdownNoNode)
        return selected.has_value();
    return SelectTableCellRange(host, anchorSite, geometry->SourceSiteForSyntaxNode(document->Elements()[element].syntaxNode), true);
}
bool RichTextEditor::ReplaceTableCellRange(std::wstring_view tsv)
{
    using namespace RichText;
    const auto range = GetTableCellRange();
    if (! range)
        return false;
    const auto document = _state->tableSelection->document;
    const auto first    = TableCellElement(*document, range->table, range->firstRow, range->firstColumn);
    if (first == MarkdownNoNode)
        return false;
    const RichText::Detail::MarkdownTablePasteExtent extent{range->lastRow - range->firstRow + 1u, range->lastColumn - range->firstColumn + 1u};
    std::optional<MarkdownCommandPlan> plan;
    if (RichText::Detail::TryBuildSelectedTablePaste(
            Snapshot(), Revision(), document->Syntax(), GetSelection(), document->Elements()[first].syntaxNode, extent, tsv, plan) != SourceResult::Success ||
        ! plan->IsApplicable())
        return false;
    return ApplyMarkdownCommand(plan.value()) != MarkdownCommandStatus::Unavailable;
}
void RichTextEditor::MoveCaret(ControlHost& host, UINT key, bool extend, bool byWord)
{
    ClearTableCellRange();
    const bool paragraphKey = byWord && (key == VK_UP || key == VK_DOWN);
    if (paragraphKey && (! _state->markdownRendering || _state->mode == RichText::ViewMode::Source || _state->sourceEditing ||
                         GetMarkdownRenderingStatus() == MarkdownRenderingStatus::SourceFallback))
    {
        const auto snapshot  = Snapshot();
        const auto selection = GetSelection();
        const auto location  = snapshot.LocationAt(selection.caret);
        if (! location)
            return;
        const auto lineStart = selection.caret - location->column;
        const auto lineEnd   = [&](std::size_t line)
        {
            const auto next = snapshot.LineStart(line + 1u);
            if (! next)
                return snapshot.Length();
            const auto end = *next - 1u;
            return end > 0u && snapshot.UnitAt(end) == L'\n' && snapshot.UnitAt(end - 1u) == L'\r' ? end - 1u : end;
        };
        auto next = lineStart;
        if (key == VK_UP && selection.caret == lineStart && location->line > 0u)
            next = snapshot.LineStart(location->line - 1u).value_or(lineStart);
        else if (key == VK_DOWN)
        {
            if (extend)
            {
                const auto end = lineEnd(location->line);
                next           = selection.caret < end ? end : lineEnd(location->line + 1u);
            }
            else
                next = snapshot.LineStart(location->line + 1u).value_or(snapshot.Length());
        }
        SetSelection({extend ? selection.anchor : next, next});
        return;
    }
    if (! LayoutIsCurrent(host))
    {
        // Logical commands remain usable during reflow. Semantic preparation
        // falls back to exact source graphemes until its current map exists;
        // it must never apply the older renderer's grammar to another dialect.
        const auto selection = GetSelection();
        if (! extend && selection.Start() != selection.End() && (key == VK_LEFT || key == VK_RIGHT))
        {
            const auto source = key == VK_LEFT ? selection.Start() : selection.End();
            SetSelection({source, source});
            return;
        }
        if (key != VK_LEFT && key != VK_RIGHT && ! (byWord && (key == VK_HOME || key == VK_END)))
            return; // Wrapped/vertical movement needs published visual geometry.
        if (_state->markdownRendering || _state->mode == RichText::ViewMode::Source)
        {
            const auto source = Snapshot();
            size_t next{};
            if (key == VK_HOME)
                next = 0u;
            else if (key == VK_END)
                next = source.Length();
            else
            {
                using Operation = RichText::Detail::SourceWindowOperation;
                const auto operation =
                    key == VK_LEFT ? (byWord ? Operation::PreviousWord : Operation::Previous) : (byWord ? Operation::NextWord : Operation::Next);
                const auto range = RichText::Detail::SourceWindowRange(source, selection.caret, operation);
                next             = key == VK_LEFT ? range.first : range.last;
            }
            SetSelection({extend ? selection.anchor : next, next});
            return;
        }
        using Operation      = RichText::Detail::SourceWindowOperation;
        const auto operation = key == VK_HOME   ? Operation::Home
                               : key == VK_END  ? Operation::End
                               : key == VK_LEFT ? (byWord ? Operation::PreviousWord : Operation::Previous)
                                                : (byWord ? Operation::NextWord : Operation::Next);
        const auto range     = RichText::Detail::RichSourceWindowRange(Snapshot(), selection.caret, operation);
        const auto source    = key == VK_LEFT || key == VK_HOME ? range.first : range.last;
        SetSelection({extend ? selection.anchor : source, source});
        return;
    }
    auto& state            = *_state;
    const auto selection   = GetSelection();
    const auto& projection = state.layout;
    const auto position    = projection.ToDisplay(selection.caret);
    size_t next            = position;
    bool trailing          = false;
    std::optional<float> preferredX;
    if (! extend && selection.Start() != selection.End() && (key == VK_LEFT || key == VK_RIGHT))
    {
        const auto source = key == VK_LEFT ? selection.Start() : selection.End();
        SetSelection({source, source});
        return;
    }
    const auto affinity = state.CaretAffinityAt(selection.caret, state.document._selectionEpoch);
    if (const auto* geometry = state.layout.SemanticGeometry())
    {
        RichText::Detail::SourceCaretHit target{selection.caret, state.sourceCaretSite, affinity};
        if (byWord && (key == VK_HOME || key == VK_END))
        {
            target = {key == VK_HOME ? 0u : state.document.Length()};
            if (key == VK_HOME && ! extend && ! state.sourceEditing)
                target = geometry->SourceLineBoundary(0u, RichText::MarkdownNoNode, false);
        }
        else if (! byWord && (key == VK_LEFT || key == VK_RIGHT))
            target = geometry->StepSource(selection.caret, state.sourceCaretSite, key == VK_RIGHT);
        else if (key == VK_HOME || key == VK_END)
            target = geometry->SourceLineBoundary(selection.caret, state.sourceCaretSite, key == VK_END, affinity);
        else if (paragraphKey)
            target = geometry->SourceParagraphBoundary(selection.caret, state.sourceCaretSite, key == VK_DOWN, extend);
        else if (geometry->Paged() && (key == VK_UP || key == VK_DOWN))
        {
            const auto caret = geometry->FlowCaret(selection.caret, state.sourceCaretSite, affinity);
            preferredX       = state.preferredCaretX.value_or(caret.x);
            target           = geometry->AdjacentSourceLine(selection.caret, state.sourceCaretSite, preferredX.value(), key == VK_DOWN, affinity);
        }
        else if (key != VK_LEFT && key != VK_RIGHT)
        {
            const auto caret     = geometry->SourceCaret(selection.caret, state.sourceCaretSite, affinity);
            preferredX           = state.preferredCaretX.value_or(caret.x);
            const bool down      = key == VK_DOWN || key == VK_NEXT;
            const bool page      = key == VK_NEXT || key == VK_PRIOR;
            const float distance = page ? std::max(caret.height, TextViewport().bottom - TextViewport().top) : caret.height;
            target               = geometry->HitTestSource(*preferredX, caret.y + caret.height * .5f + (down ? distance : -distance));
            // Ordinary wrapped lines keep their existing SDK hit path. Only
            // a same-row tie must cross an explicitly requested larger gap.
            if (! page && std::abs(geometry->SourceCaret(target.position, target.site, target.affinity).y - caret.y) < .01f)
            {
                if (state.appearance.paragraphSpacingAfterLines || state.appearance.listItemSpacingDip || state.appearance.semanticSpacing)
                    target = geometry->AdjacentSourceLine(selection.caret, state.sourceCaretSite, preferredX.value(), down, affinity);
                else
                    target = geometry->HitTestSource(*preferredX, caret.y + caret.height * .5f + (down ? distance + 12.0f : -distance - 12.0f));
            }
        }
        else
        {
            const auto display = DisplayWordBoundary(projection, position, byWord && key == VK_LEFT);
            const auto raw     = projection.ToSource(display);
            target             = {key == VK_LEFT ? std::min(raw, selection.caret) : std::max(raw, selection.caret)};
        }
        state.ChooseCaretAffinity(target.position, target.affinity, state.document._selectionEpoch);
        state.document.SetSelection({extend ? selection.anchor : target.position, target.position});
        // Only a visual extension owns inline fragments. Ctrl+Shift+Home/End
        // and explicit selection setters retain exact source ownership.
        if (extend && ! (byWord && (key == VK_HOME || key == VK_END)))
            state.visualKeyboardSelection = State::CaretIdentity{Revision(), state.document._selectionEpoch, state.bindingRevision, target.position};
        state.sourceCaretSite = target.site;
        state.preferredCaretX = preferredX;
        SelectionChanged(true, true);
        return;
    }
    // A caret drawn at the end of the upper line belongs to that line for
    // Home, End and vertical movement; End and trailing-edge vertical hits
    // keep it there, every other move uses the default Downstream side.
    const auto onLine = affinity == RichText::CaretAffinity::Upstream && position > 0u ? state.layout.PreviousCluster(position) : position;
    auto nextAffinity = RichText::CaretAffinity::Downstream;
    switch (key)
    {
        case VK_LEFT: next = byWord ? DisplayWordBoundary(projection, position, true) : state.layout.PreviousCluster(position); break;
        case VK_RIGHT:
            next = byWord ? DisplayWordBoundary(projection, position, false) : state.layout.NextCluster(position);
            // At a semantic boundary, leading affinity belongs to the next
            // content span. Trailing would select a generated separator's old
            // source anchor and leave Right stuck at the preceding paragraph.
            trailing = ! projection.Semantic();
            break;
        case VK_HOME: next = byWord ? 0 : state.layout.LineBoundary(onLine, false); break;
        case VK_END:
            next     = byWord ? projection.DisplayLength() : state.layout.LineBoundary(onLine, true);
            trailing = true;
            if (! byWord)
                nextAffinity = RichText::CaretAffinity::Upstream;
            break;
        default:
        {
            const auto caret     = state.layout.Caret(position, affinity);
            preferredX           = state.preferredCaretX.value_or(caret.x);
            const bool down      = key == VK_DOWN || key == VK_NEXT;
            const float distance = (key == VK_NEXT || key == VK_PRIOR) ? std::max(caret.height, TextViewport().bottom - TextViewport().top) : caret.height;
            const auto hit       = state.layout.HitTest(*preferredX, caret.y + caret.height * 0.5f + (down ? distance : -distance));
            next                 = hit.position;
            trailing             = hit.trailing;
            if (hit.trailing)
                nextAffinity = RichText::CaretAffinity::Upstream;
            break;
        }
    }
    const auto source = byWord && key == VK_HOME ? 0u : byWord && key == VK_END ? state.document.Length() : projection.ToSource(next, trailing);
    state.ChooseCaretAffinity(source, nextAffinity, state.document._selectionEpoch);
    state.document.SetSelection({extend ? selection.anchor : source, source});
    state.preferredCaretX = preferredX;
    SelectionChanged(true, true);
}
std::optional<bool> RichTextEditor::ErasePendingMarkdownJoin(ControlHost& host, RichText::Selection selection, bool backwards)
{
    using namespace RichText;
    const auto syntax = _state->preparedRichSyntax;
    if (! syntax || syntax != _state->markdown.Published() || syntax->SourceRegion() || ! _state->preparedRichSource || ! _state->markdownProfile ||
        syntax->Profile() != *_state->markdownProfile)
        return std::nullopt;
    const auto previous       = *_state->preparedRichSource;
    const auto source         = Snapshot();
    const auto change         = source.ChangedRangeFrom(previous);
    const bool trackedErasure = change.kind == SourceChangeKind::TrackedEdits;
    if (change.kind == SourceChangeKind::FullReplacement || (trackedErasure && (selection.caret > change.begin || change.currentEnd != change.begin)) ||
        (! backwards && (! trackedErasure || selection.caret != change.begin)))
        return std::nullopt;

    // Match the visible boundary in the retained document. A forward deletion
    // moved the end of the body left, while Backspace left its start in place.
    const auto oldCaret = backwards ? selection.caret : change.previousEnd;
    const auto document = _state->semantic.Published();
    const auto& nodes   = syntax->Nodes();
    for (const auto& node : nodes)
    {
        const auto body    = node.block.content;
        const bool heading = backwards && IsMarkdownHeading(node.block.kind);
        const bool listItem =
            node.block.kind == MarkdownBlockKind::Paragraph && node.parent != MarkdownNoNode && nodes[node.parent].block.kind == MarkdownBlockKind::ListItem;
        const bool nextHeading = ! backwards && node.block.kind == MarkdownBlockKind::Paragraph && node.nextSibling != MarkdownNoNode &&
                                 nodes[node.nextSibling].block.kind == MarkdownBlockKind::AtxHeading;
        if ((! heading && ! listItem && ! nextHeading) || oldCaret < body.first || oldCaret > body.last)
            continue;
        if ((listItem || nextHeading) && (! trackedErasure || selection.caret != change.begin || ! document || document->Syntax() != syntax))
            continue;
        if (trackedErasure)
        {
            if (change.begin < body.first || change.previousEnd > body.last)
                continue;
            const auto bodyStart = previous.LocationAt(body.first);
            const auto eraseEnd  = previous.LocationAt(change.previousEnd);
            if (! bodyStart || ! eraseEnd || bodyStart->line != eraseEnd->line)
                continue;
        }
        const auto boundary = document && document->Syntax() == syntax ? MarkdownJoinBoundary(*document, node, backwards) : body.first;
        if (oldCaret != boundary)
            continue;
        if (MarkdownCommandInputBlocked(&host, this))
            return false;
        MarkdownCommandRequest request;
        request.command = backwards ? MarkdownCommand::JoinBackward : MarkdownCommand::JoinForward;
        std::optional<MarkdownCommandPlan> plan;
        if (TryBuildMarkdownCommand(previous, syntax->Revision(), syntax, {oldCaret, oldCaret}, request, plan) != SourceResult::Success ||
            ! plan->IsApplicable())
            return listItem || nextHeading ? std::nullopt : std::optional{false};

        if (! backwards)
        {
            // Both the join and any closing heading marker follow the erased
            // text. A range that overlaps the previous edit cannot be reused.
            if (plan->After().Start() < change.previousEnd)
                return false;
            const auto removed = change.previousEnd - change.begin;
            std::vector<SourceEdit> edits;
            edits.reserve(plan->Edits().size());
            for (const auto& edit : plan->Edits())
            {
                if (edit.source.first < change.previousEnd)
                    return false;
                edits.push_back({{edit.source.first - removed, edit.source.last - removed}, edit.replacement});
            }
            return ApplySourceEdits(source, Revision(), edits, {plan->After().anchor - removed, plan->After().caret - removed});
        }

        std::vector<SourceEdit> edits;
        edits.reserve(plan->Edits().size());
        auto retainedBoundary = change.begin;
        for (const auto& edit : plan->Edits())
        {
            auto range = edit.source;
            if (listItem)
            {
                // A list join can replace the earlier line break and marker
                // with a space. Its edits and resulting caret must precede the
                // body deletion so they apply without using stale source.
                if (range.last > change.begin)
                    return std::nullopt;
                retainedBoundary = retainedBoundary - (range.last - range.first) + edit.replacement.size();
            }
            else
            {
                if (! edit.replacement.empty())
                    return false;
                if (trackedErasure && range.last > change.begin)
                {
                    if (range.first < change.previousEnd)
                        return false;
                    const auto removed = change.previousEnd - change.currentEnd;
                    range.first -= removed;
                    range.last -= removed;
                }
            }
            edits.push_back({range, edit.replacement});
        }
        if (listItem && plan->After().End() > retainedBoundary)
            return std::nullopt;
        return ApplySourceEdits(source, Revision(), edits, plan->After());
    }
    return std::nullopt;
}
std::optional<bool> RichTextEditor::ErasePendingMarkdownInline(ControlHost& host, RichText::Selection selection, bool backwards, bool byWord)
{
    using namespace RichText;
    const auto syntax   = _state->preparedRichSyntax;
    const auto document = _state->semantic.Published();
    if (! syntax || syntax != _state->markdown.Published() || ! document || document->Syntax() != syntax || syntax->SourceRegion() ||
        ! _state->preparedRichSource || ! _state->markdownProfile || syntax->Profile() != *_state->markdownProfile)
        return std::nullopt;
    const auto previous = *_state->preparedRichSource;
    const auto source   = Snapshot();
    const auto change   = source.ChangedRangeFrom(previous);
    if (change.kind != SourceChangeKind::TrackedEdits || selection.caret != change.begin || change.currentEnd != change.begin ||
        change.previousEnd <= change.begin || change.previousEnd - change.begin > 64u)
        return std::nullopt;

    const auto& map    = document->Map();
    const auto start   = map.ToDisplay(change.begin);
    const auto removed = previous.Slice(change.begin, change.previousEnd);
    // Punctuation ends an undo run, but still belongs to the surrounding
    // inline. Accept one literal display grapheme as well as a word run.
    if (! IsHistoryWordElement(removed))
    {
        const auto glyph = RichText::Detail::SemanticEraseRange(map.Display(), start, false, false);
        std::wstring buffer;
        if (removed.find_first_of(L"\r\n") != std::wstring_view::npos || glyph.first != start || glyph.second != start + removed.size() ||
            map.DisplayText({glyph.first, glyph.second}, buffer) != removed)
            return std::nullopt;
    }
    const auto erased = map.SourceRanges({start, map.ToDisplay(change.previousEnd)});
    if (erased.size() != 1u || erased.front() != MarkdownRange{change.begin, change.previousEnd})
        return std::nullopt;
    const auto oldCaret      = backwards ? change.begin : change.previousEnd;
    const auto [first, last] = RichText::Detail::SemanticEraseRange(map.Display(), map.ToDisplay(oldCaret), byWord, backwards);
    auto ranges = map.SourceRanges({map.SnapDisplayBoundary(first, MappingAffinity::Leading), map.SnapDisplayBoundary(last, MappingAffinity::Trailing)});
    if (ranges.empty())
        return false;
    const auto line          = previous.LocationAt(oldCaret);
    const auto firstLocation = previous.LocationAt(ranges.front().first);
    const auto lastLocation  = previous.LocationAt(ranges.back().last);
    if (! line || ! firstLocation || ! lastLocation || firstLocation->line != line->line || lastLocation->line != line->line)
        return std::nullopt;

    // Reuse the last acknowledged inline ownership only for an exact tracked
    // erasure of visible text. Plan both erasures together so a wrapper whose
    // body becomes empty can be removed. Subtract the already applied edit.
    ranges.push_back(erased.front());
    std::optional<MarkdownCommandPlan> plan;
    if (TryBuildMarkdownDeletion(previous, syntax->Revision(), syntax, {oldCaret, oldCaret}, ranges, plan) != SourceResult::Success || ! plan->IsApplicable())
        return false;
    const auto rebase = [&](std::size_t offset) { return offset <= change.begin ? offset : offset - (std::min)(offset, change.previousEnd) + change.begin; };
    std::vector<SourceEdit> edits;
    for (const auto& edit : plan->Edits())
    {
        const MarkdownRange range{rebase(edit.source.first), rebase(edit.source.last)};
        if (range.first != range.last)
            edits.push_back({range, {}});
    }
    using Operation = RichText::Detail::SourceWindowOperation;
    const auto operation =
        byWord ? (backwards ? Operation::PreviousWord : Operation::NextWord) : (backwards ? Operation::DeleteBackward : Operation::DeleteForward);
    const auto raw = RichText::Detail::SourceWindowRange(source, selection.caret, operation);
    if (edits.size() == 1u && edits.front().source == MarkdownRange{raw.first, raw.last})
        return std::nullopt;
    if (MarkdownCommandInputBlocked(&host, this))
        return false;
    _state->typingRun.reset();
    return ApplySourceEdits(source, Revision(), edits, plan->After());
}
bool RichTextEditor::Erase(ControlHost& host, bool backwards, bool byWord, bool coalesceHistory)
{
    if (! Editable())
        return false;
    const auto selection = GetSelection();
    if (_state->sourceEditing || GetMarkdownRenderingStatus() == MarkdownRenderingStatus::SourceFallback)
    {
        // A view-capacity rejection can retain valid CPU semantics while the
        // visible layout is exact source. Never use that hidden atomic-object
        // map for Delete/Backspace in the source fallback presentation.
        const auto source = Snapshot();
        auto first = selection.Start(), last = selection.End();
        if (first == last)
        {
            // A window around the caret gives the whole-text word and grapheme answers without flattening (W7.4). The
            // source interval is presentation ownership, not an edit cage. Word deletion crosses it just like grapheme
            // deletion; change tracking then retires/reconciles the former scope.
            using Operation = RichText::Detail::SourceWindowOperation;
            const auto operation =
                byWord ? (backwards ? Operation::PreviousWord : Operation::NextWord) : (backwards ? Operation::DeleteBackward : Operation::DeleteForward);
            const auto range = RichText::Detail::SourceWindowRange(source, selection.caret, operation);
            first            = range.first;
            last             = range.last;
        }
        bool changed{};
        if (_state->document.TryReplaceImpl(first, last, {}, {first, first}, true, coalesceHistory, changed) != RichText::SourceResult::Success)
            return false;
        Changed(changed);
        return changed;
    }
    if (selection.Start() != selection.End())
    {
        if (_state->markdownRendering && _state->mode == RichText::ViewMode::Rich)
            if (const auto syntax = GetMarkdownSyntax())
            {
                const RichText::MarkdownRange selected{selection.Start(), selection.End()};
                std::vector<RichText::MarkdownRange> fragments;
                if (_state->visualKeyboardSelection ==
                    State::CaretIdentity{Revision(), _state->document._selectionEpoch, _state->bindingRevision, selection.caret})
                    if (const auto document = GetSemanticDocument())
                        fragments = SelectedInlineFragments(*document, selected);
                const auto ranges = fragments.empty() ? std::span(&selected, 1u) : std::span<const RichText::MarkdownRange>(fragments);
                std::optional<RichText::MarkdownCommandPlan> plan;
                if (RichText::TryBuildMarkdownDeletion(Snapshot(), Revision(), syntax, selection, ranges, plan) != RichText::SourceResult::Success)
                    return false;
                return ApplyMarkdownCommand(plan.value()) == RichText::MarkdownCommandStatus::Changed;
            }
        return ReplaceSelection({});
    }
    if (_state->markdownRendering && _state->mode == RichText::ViewMode::Rich)
    {
        if (const auto document = GetSemanticDocument())
        {
            for (const auto& node : document->Syntax()->Nodes())
            {
                if ((node.block.kind != RichText::MarkdownBlockKind::Paragraph && ! (backwards && IsMarkdownHeading(node.block.kind))) ||
                    selection.caret < node.block.content.first || selection.caret > node.block.content.last)
                    continue;
                if (selection.caret != MarkdownJoinBoundary(*document, node, backwards))
                    continue;
                RichText::MarkdownCommandRequest request;
                request.command = backwards ? RichText::MarkdownCommand::JoinBackward : RichText::MarkdownCommand::JoinForward;
                if (ExecuteMarkdownCommand(request) == RichText::MarkdownCommandStatus::Changed)
                    return true;
                break;
            }
        }
        else
        {
            if (const auto erased = ErasePendingMarkdownJoin(host, selection, backwards))
                return erased.value();
        }
    }
    if (LayoutIsCurrent(host))
        if (const auto* geometry = _state->layout.SemanticGeometry(); geometry && geometry->IsEmptySourceSite(selection.caret, _state->sourceCaretSite))
        {
            // A visual cell scaffold owns no raw token to delete. Structural
            // empty-cell erasure is not a column-deletion command. Empty physical lines
            // instead use exact raw graphemes, including indivisible CRLF.
            if (geometry->IsCellSourceSite(selection.caret, _state->sourceCaretSite))
                return false;
            using Operation      = RichText::Detail::SourceWindowOperation;
            const auto operation = byWord ? (backwards ? Operation::PreviousWord : Operation::NextWord) : (backwards ? Operation::Previous : Operation::Next);
            const auto range     = RichText::Detail::SourceWindowRange(Snapshot(), selection.caret, operation);
            const auto first     = range.first;
            const auto last      = range.last;
            bool changed{};
            if (_state->document.TryReplace(first, last, L"", {first, first}, changed) != RichText::SourceResult::Success)
                return false;
            Changed(changed);
            return changed;
        }
    if (_state->markdownRendering && _state->mode == RichText::ViewMode::Rich)
    {
        if (const auto document = GetSemanticDocument())
        {
            const auto& map     = document->Map();
            const auto position = map.ToDisplay(selection.caret);
            // The word and text-element rules read a window of the display text around the position (the stored pieces
            // there), never the whole document: the results equal the same rules over the whole text (W7.1).
            std::pair<size_t, size_t> range;
            if (! byWord && LayoutIsCurrent(host) && _state->layout.Semantic())
                range = _state->layout.DeletionRange(position, backwards);
            else
                range = RichText::Detail::SemanticEraseRange(map.Display(), position, byWord, backwards);
            // A raw source client may place its caret inside an entity/object.
            // Visual delete owns that complete token, in either direction.
            for (const auto& span : map.Spans())
                if (span.primary && (span.kind == RichText::DisplaySpanKind::Transformed || span.kind == RichText::DisplaySpanKind::Object) &&
                    span.source.first < selection.caret && selection.caret < span.source.last)
                {
                    range = {span.display.first, span.display.last};
                    break;
                }
            range.first       = map.SnapDisplayBoundary(range.first, RichText::MappingAffinity::Leading);
            range.second      = map.SnapDisplayBoundary(range.second, RichText::MappingAffinity::Trailing);
            const auto ranges = map.SourceRanges({range.first, range.second});
            if (ranges.empty())
                return false; // Generated separators need an explicit structural join command (M4e).
            std::optional<RichText::MarkdownCommandPlan> planned;
            if (RichText::TryBuildMarkdownDeletion(Snapshot(), Revision(), document->Syntax(), selection, ranges, planned) != RichText::SourceResult::Success)
                return false;
            const auto& plan = planned.value();
            // Only a single plain source erasure may join a typing run. Plans
            // that also remove markup or combine disjoint spans stay atomic.
            if (! byWord && plan.IsApplicable() && plan.Edits().size() == 1u && plan.Edits()[0].replacement.empty())
            {
                const auto& edit = plan.Edits()[0];
                const auto units = edit.source.last - edit.source.first;
                if (units <= 64u && IsHistoryWordElement(plan.ExpectedSource().Slice(edit.source.first, edit.source.last)))
                {
                    const auto composition = host.GetFocusControl() == this ? host.GetNativeTextCompositionActive(this) : std::optional<bool>{false};
                    if ((host.GetFocusControl() == this && host.HasActiveNativeTextInputSession() && ! composition) || composition.value_or(false))
                    {
                        _state->typingRun.reset();
                        return false;
                    }
                    const auto now      = GetTickCount64();
                    const auto previous = _state->typingRun;
                    const auto kind     = backwards ? State::TypingRun::Kind::Backspace : State::TypingRun::Kind::Delete;
                    const bool merge    = previous && previous->kind == kind && previous->revision == Revision() &&
                                          previous->selectionEpoch == _state->document._selectionEpoch && previous->caret == selection.caret &&
                                          now >= previous->lastTick && now - previous->lastTick <= 1000u && previous->units + units <= 64u &&
                                          _state->document.CanUndo();
                    bool changed{};
                    if (_state->document.TryReplaceImpl(edit.source.first, edit.source.last, {}, plan.After(), true, merge, changed) !=
                        RichText::SourceResult::Success)
                        return false;
                    if (changed)
                        _state->typingRun = State::TypingRun{
                            kind, Revision(), _state->document._selectionEpoch, now, plan.After().caret, merge ? previous->units + units : units};
                    else
                        _state->typingRun.reset();
                    _state->sourceCaretSite = RichText::MarkdownNoNode;
                    Changed(changed);
                    return changed;
                }
            }
            _state->typingRun.reset();
            return ApplyMarkdownCommand(plan) == RichText::MarkdownCommandStatus::Changed;
        }
    }
    if (! LayoutIsCurrent(host))
    {
        if (_state->markdownRendering || _state->mode == RichText::ViewMode::Source)
        {
            if (_state->markdownRendering && _state->mode == RichText::ViewMode::Rich)
                if (const auto erased = ErasePendingMarkdownInline(host, selection, backwards, byWord))
                    return erased.value();
            using Operation = RichText::Detail::SourceWindowOperation;
            const auto operation =
                byWord ? (backwards ? Operation::PreviousWord : Operation::NextWord) : (backwards ? Operation::DeleteBackward : Operation::DeleteForward);
            const auto range = RichText::Detail::SourceWindowRange(Snapshot(), selection.caret, operation);
            if (range.first == range.last)
                return false;
            bool changed{};
            if (_state->document.TryReplaceImpl(range.first, range.last, {}, {range.first, range.first}, true, coalesceHistory, changed) !=
                RichText::SourceResult::Success)
                return false;
            Changed(changed);
            return changed;
        }
        using Operation = RichText::Detail::SourceWindowOperation;
        const auto operation =
            byWord ? (backwards ? Operation::PreviousWord : Operation::NextWord) : (backwards ? Operation::DeleteBackward : Operation::DeleteForward);
        const auto range = RichText::Detail::RichSourceWindowRange(Snapshot(), selection.caret, operation, true);
        if (range.first == range.last)
            return false;
        bool changed{};
        if (_state->document.TryReplaceImpl(range.first, range.last, {}, {range.first, range.first}, true, coalesceHistory, changed) !=
            RichText::SourceResult::Success)
            return false;
        Changed(changed);
        return changed;
    }
    auto& state              = *_state;
    const auto& projection   = state.layout;
    const auto position      = projection.ToDisplay(selection.caret);
    const auto [first, last] = byWord ? (backwards ? std::pair{DisplayWordBoundary(projection, position, true), position}
                                                   : std::pair{position, DisplayWordBoundary(projection, position, false)})
                                      : state.layout.DeletionRange(position, backwards);
    if (first == last)
        return false;
    const auto begin = projection.ToSource(first);
    const auto end   = projection.ToSource(last, true);
    bool changed{};
    if (state.document.TryReplaceImpl(begin, end, {}, {begin, begin}, true, coalesceHistory, changed) != RichText::SourceResult::Success)
        return false;
    Changed(changed);
    return changed;
}
bool RichTextEditor::OnChar(ControlHost& host, wchar_t character, UINT modifiers) noexcept
{
    const Failure::Scope entryFailureScope;
    try
    {
        const bool taskSpace = std::exchange(_state->suppressTaskSpace, false);
        if (taskSpace && character == L' ')
            return true;
        // AltGr arrives as Ctrl+Alt on Windows. Its Unicode WM_CHAR must remain
        // insertable, while an isolated command modifier must not type a shortcut.
        if (! Editable() || (ModifiersContainCtrl(modifiers) != ModifiersContainAlt(modifiers)))
        {
            _state->pendingLeadSurrogate = 0;
            return false;
        }
        ClearTableCellRange();
        if (IsUtf16LeadSurrogate(character))
        {
            _state->pendingLeadSurrogate = character;
            return true;
        }
        // MSVC Debug's noexcept empty-string constructor allocates an iterator
        // proxy. The size constructor lets this input boundary catch failure.
        std::wstring text(0u, L' ');
        if (IsUtf16TrailSurrogate(character))
        {
            const auto lead = std::exchange(_state->pendingLeadSurrogate, wchar_t{});
            if (! lead)
                return true;
            text = {lead, character};
        }
        else
        {
            _state->pendingLeadSurrogate = 0;
            if (character == L'\r')
            {
                if (! _state->sourceEditing && _state->markdownRendering && _state->mode == RichText::ViewMode::Rich)
                {
                    RichText::MarkdownCommandRequest request;
                    request.command =
                        ModifiersContainShift(modifiers) ? RichText::MarkdownCommand::InsertHardBreak : RichText::MarkdownCommand::InsertParagraph;
                    request.enterPolicy = _state->appearance.enterPolicy;
                    if (! ModifiersContainShift(modifiers) && LayoutIsCurrent(host))
                        if (const auto* geometry = _state->layout.SemanticGeometry())
                        {
                            const auto node = geometry->SourceSyntaxNode(GetSelection().caret, _state->sourceCaretSite);
                            if (const auto syntax = GetMarkdownSyntax();
                                syntax && node < syntax->Nodes().size() && syntax->Nodes()[node].block.kind == RichText::MarkdownBlockKind::TableCell)
                            {
                                request.command    = RichText::MarkdownCommand::InsertTableRow;
                                request.targetCell = node;
                            }
                        }
                    if (ExecuteMarkdownCommand(request) != RichText::MarkdownCommandStatus::Unavailable)
                        return true;
                }
                // The document's first line ending, from the line summaries (W7.4): no flatten.
                text = RichText::Detail::FirstLineEnding(_state->document.Snapshot());
            }
            else if (character >= L' ' && character != L'\x7f')
                text.assign(1, character);
            else
                return false; // Tab is host traversal; control characters never enter the source.
        }
        if (_state->markdownAutoFormatEnabled && _state->markdownRendering && _state->mode == RichText::ViewMode::Rich && ! _state->sourceEditing &&
            text.size() == 1u && GetSelection().Start() == GetSelection().End() && (_state->autoFormatRun || MatchAutoFormat(text) != AutoFormatMatch::None))
        {
            const auto selection  = GetSelection();
            const auto source     = Snapshot();
            const auto now        = GetTickCount64();
            const auto previous   = _state->autoFormatRun;
            const bool continuing = previous && previous->revision == Revision() && previous->selectionEpoch == _state->document._selectionEpoch &&
                                    previous->caret == selection.caret && now >= previous->lastTick && now - previous->lastTick <= 1000u &&
                                    _state->document.CanUndo();
            const auto start      = continuing ? previous->lineStart : selection.caret;
            auto candidate        = source.Slice(start, selection.caret);
            candidate += text;
            const auto match        = MatchAutoFormat(candidate);
            bool allowed            = match != AutoFormatMatch::None;
            bool nested             = continuing && previous->nested;
            auto continuationPrefix = continuing ? previous->continuationPrefix : nullptr;
            const bool focused      = host.GetFocusControl() == this;
            const auto composition  = focused ? host.GetNativeTextCompositionActive(this) : std::optional<bool>{false};
            allowed = allowed && (! focused || ! host.HasActiveNativeTextInputSession() || composition.has_value()) && ! composition.value_or(false);
            if (allowed && ! continuing)
            {
                bool lineStart = selection.caret == 0u;
                if (! lineStart && source.IsBoundary(selection.caret - 1u))
                {
                    const auto preceding = source.Slice(selection.caret - 1u, selection.caret);
                    lineStart            = preceding == L"\r" || preceding == L"\n";
                }
                else if (! lineStart && selection.caret >= 2u && source.IsBoundary(selection.caret - 2u))
                    lineStart = source.Slice(selection.caret - 2u, selection.caret) == L"\r\n";
                bool lineEnd = selection.caret == source.Length();
                if (! lineEnd && source.IsBoundary(selection.caret + 1u))
                {
                    const auto following = source.Slice(selection.caret, selection.caret + 1u);
                    lineEnd              = following == L"\r" || following == L"\n";
                }
                else if (! lineEnd && selection.caret + 2u <= source.Length() && source.IsBoundary(selection.caret + 2u))
                    lineEnd = source.Slice(selection.caret, selection.caret + 2u) == L"\r\n";
                const auto syntax = GetMarkdownSyntax();
                if (syntax)
                    for (const auto& empty : syntax->EmptyLines())
                        if (empty.insertion == selection.caret && empty.owner < syntax->Nodes().size())
                        {
                            const auto kind = syntax->Nodes()[empty.owner].block.kind;
                            if (kind == RichText::MarkdownBlockKind::Document || kind == RichText::MarkdownBlockKind::BlockQuote ||
                                kind == RichText::MarkdownBlockKind::ListItem)
                            {
                                lineStart = true;
                                nested    = kind != RichText::MarkdownBlockKind::Document;
                                if (nested)
                                {
                                    const auto raw = syntax->Source();
                                    auto line      = selection.caret;
                                    while (line && raw[line - 1u] != L'\r' && raw[line - 1u] != L'\n')
                                        --line;
                                    std::wstring piece(0u, L' ');
                                    auto prefix = std::make_shared<std::wstring>(syntax->Slice({line, selection.caret}, piece));
                                    for (auto owner = empty.owner; owner != RichText::MarkdownNoNode; owner = syntax->Nodes()[owner].parent)
                                    {
                                        const auto& item = syntax->Nodes()[owner];
                                        if (item.block.kind != RichText::MarkdownBlockKind::ListItem || item.block.info.first < line ||
                                            item.block.info.last > selection.caret)
                                            continue;
                                        for (auto at = item.block.info.first; at < item.block.info.last; ++at)
                                            (*prefix)[at - line] = L' ';
                                    }
                                    continuationPrefix = std::move(prefix);
                                }
                            }
                        }
                allowed = lineStart && lineEnd && syntax != nullptr;
                if (syntax)
                    for (const auto& node : syntax->Nodes())
                        if (node.block.kind != RichText::MarkdownBlockKind::Document && node.block.kind != RichText::MarkdownBlockKind::BlankLine &&
                            node.block.kind != RichText::MarkdownBlockKind::BlockQuote && node.block.kind != RichText::MarkdownBlockKind::List &&
                            node.block.kind != RichText::MarkdownBlockKind::ListItem && node.block.source.first <= selection.caret &&
                            (selection.caret < node.block.source.last ||
                             (selection.caret == node.block.source.last && selection.caret == source.Length() &&
                              ((node.block.kind == RichText::MarkdownBlockKind::FencedCode && ! node.block.closed) ||
                               node.block.kind == RichText::MarkdownBlockKind::HtmlBlock))))
                            allowed = false;
            }
            if (allowed)
            {
                std::wstring insertion(text);
                auto caret = selection.caret + insertion.size();
                if (match == AutoFormatMatch::Fence)
                {
                    const std::wstring_view eol = RichText::Detail::FirstLineEnding(source);
                    insertion += eol;
                    caret += eol.size();
                    if (continuationPrefix)
                    {
                        insertion += *continuationPrefix;
                        caret += continuationPrefix->size();
                    }
                    insertion += eol;
                    if (continuationPrefix)
                        insertion += *continuationPrefix;
                    insertion += candidate;
                }
                _state->typingRun.reset();
                bool changed{};
                if (_state->document.TryReplaceImpl(selection.caret, selection.caret, insertion, {caret, caret}, true, continuing, changed) !=
                    RichText::SourceResult::Success)
                    return false;
                if (changed && match == AutoFormatMatch::Prefix)
                    _state->autoFormatRun = State::AutoFormatRun{Revision(), _state->document._selectionEpoch, now, caret, start, nested, continuationPrefix};
                else
                    _state->autoFormatRun.reset();
                Changed(changed);
                return true;
            }
            _state->autoFormatRun.reset();
        }
        const auto selection = GetSelection();
        const auto* geometry =
            _state->markdownRendering && _state->mode == RichText::ViewMode::Rich && LayoutIsCurrent(host) ? _state->layout.SemanticGeometry() : nullptr;
        const bool cellSourceSite = geometry && geometry->IsCellSourceSite(selection.caret, _state->sourceCaretSite);
        wchar_t pairedClosing{};
        if (_state->autoPairEnabled && text.size() == 1u &&
            (AutoPairClosing(text[0]) || std::wstring_view(L")]}'\"*_").find(text[0]) != std::wstring_view::npos))
        {
            const auto closing             = AutoPairClosing(text[0]);
            const bool focused             = host.GetFocusControl() == this;
            const auto composition         = focused ? host.GetNativeTextCompositionActive(this) : std::optional<bool>{false};
            const bool insideSourceSession = ! _state->sourceEditing || (selection.Start() >= _state->sourceEditing->region.source.first &&
                                                                         selection.End() <= _state->sourceEditing->region.source.last);
            if (insideSourceSession && (! focused || ! host.HasActiveNativeTextInputSession() || composition.has_value()) && ! composition.value_or(false))
            {
                if (selection.Start() != selection.End() || cellSourceSite)
                    pairedClosing = closing;
                else
                {
                    const auto source = Snapshot();
                    const auto after  = AutoPairAdjacentSource(source, selection.caret, false);
                    if (after.size() == 1u && after[0] == text[0] && std::wstring_view(L")]}'\"*_").find(text[0]) != std::wstring_view::npos)
                    {
                        _state->typingRun.reset();
                        SetSelection({selection.caret + 1u, selection.caret + 1u});
                        return true;
                    }
                    if (closing && ! IsHistoryWordElement(after) &&
                        (closing != text[0] || ! IsHistoryWordElement(AutoPairAdjacentSource(source, selection.caret, true))))
                        pairedClosing = closing;
                }
            }
        }
        if (geometry && cellSourceSite)
        {
            RichText::MarkdownCommandRequest request;
            request.command    = RichText::MarkdownCommand::SetTableCell;
            request.targetCell = geometry->SourceSyntaxNode(GetSelection().caret, _state->sourceCaretSite);
            request.text       = text;
            std::optional<std::wstring> pairedText;
            if (text == L"|")
                request.text = L"\\|";
            else if (text == L"\\")
                request.text = L"\\\\";
            else if (pairedClosing)
            {
                pairedText.emplace(text);
                pairedText.value().push_back(pairedClosing);
                request.text                 = pairedText.value();
                request.tableCellCaretOffset = 1u;
            }
            if (ExecuteMarkdownCommand(request) != RichText::MarkdownCommandStatus::Unavailable)
                return true;
        }
        if (pairedClosing)
        {
            std::wstring replacement(1u, text[0]);
            replacement += Snapshot().Slice(selection.Start(), selection.End());
            replacement += pairedClosing;
            const auto begin = selection.Start() + 1u, end = selection.End() + 1u;
            const RichText::Selection after = selection.anchor <= selection.caret ? RichText::Selection{begin, end} : RichText::Selection{end, begin};
            _state->typingRun.reset();
            bool changed{};
            if (_state->document.TryReplaceImpl(selection.Start(), selection.End(), replacement, after, true, false, changed) !=
                RichText::SourceResult::Success)
                return false;
            Changed(changed);
            return true;
        }
        if (_state->smartTypographyEnabled && ! _state->sourceEditing && _state->mode == RichText::ViewMode::Rich && text.size() == 1u &&
            selection.Start() == selection.End() && (text[0] == L'.' || text[0] == L'-' || text[0] == L'\'' || text[0] == L'"'))
        {
            const bool focused     = host.GetFocusControl() == this;
            const auto composition = focused ? host.GetNativeTextCompositionActive(this) : std::optional<bool>{false};
            bool permitted         = (! focused || ! host.HasActiveNativeTextInputSession() || composition.has_value()) && ! composition.value_or(false);
            if (permitted && _state->markdownRendering)
            {
                const auto syntax = GetMarkdownSyntax();
                permitted = syntax != nullptr ||
                            (_state->smartTypingSite && _state->smartTypingSite->revision == Revision() && _state->smartTypingSite->caret == selection.caret);
                if (syntax)
                {
                    for (const auto& node : syntax->Nodes())
                        if ((node.block.kind == RichText::MarkdownBlockKind::FencedCode || node.block.kind == RichText::MarkdownBlockKind::IndentedCode ||
                             node.block.kind == RichText::MarkdownBlockKind::HtmlBlock || node.block.kind == RichText::MarkdownBlockKind::FrontMatter) &&
                            node.block.source.first <= selection.caret &&
                            (selection.caret < node.block.source.last ||
                             (selection.caret == node.block.source.last && selection.caret == syntax->Source().size() && ! node.block.closed)))
                            permitted = false;
                    for (const auto& node : syntax->Inlines())
                        if ((node.kind == RichText::MarkdownInlineKind::Code || node.kind == RichText::MarkdownInlineKind::Html ||
                             node.kind == RichText::MarkdownInlineKind::Math || node.kind == RichText::MarkdownInlineKind::Image ||
                             node.kind == RichText::MarkdownInlineKind::Link) &&
                            node.source.first < selection.caret && selection.caret < node.source.last)
                            permitted = false;
                }
            }
            if (permitted)
            {
                const auto source = Snapshot();
                auto first        = selection.caret;
                wchar_t replacement{};
                if (text[0] == L'.' && first >= 2u && source.IsBoundary(first - 2u) && source.Slice(first - 2u, first) == L"..")
                {
                    first -= 2u;
                    replacement = L'\u2026';
                }
                else if (text[0] == L'-' && first && source.IsBoundary(first - 1u))
                {
                    const auto previous = source.Slice(first - 1u, first);
                    if (previous == L"-" || previous == L"\u2013")
                    {
                        --first;
                        replacement = previous == L"-" ? L'\u2013' : L'\u2014';
                    }
                }
                else if (text[0] == L'\'' || text[0] == L'"')
                {
                    bool opening = first == 0u;
                    if (first && source.IsBoundary(first - 1u))
                    {
                        const auto previous = source.Slice(first - 1u, first);
                        WORD type{};
                        opening = previous[0] == L'(' || previous[0] == L'[' || previous[0] == L'{' ||
                                  (GetStringTypeW(CT_CTYPE1, previous.data(), 1, &type) && (type & C1_SPACE) != 0u);
                        if (previous[0] == L'\\')
                            permitted = false;
                    }
                    replacement = text[0] == L'\'' ? (opening ? L'\u2018' : L'\u2019') : (opening ? L'\u201c' : L'\u201d');
                }
                if (permitted && replacement)
                {
                    _state->typingRun.reset();
                    const auto end = first + 1u;
                    bool changed{};
                    if (_state->document.TryReplaceImpl(first, selection.caret, std::wstring_view(&replacement, 1u), {end, end}, true, false, changed) !=
                        RichText::SourceResult::Success)
                        return false;
                    _state->smartTypingSite = changed ? std::optional{State::SmartTypingSite{Revision(), end}} : std::nullopt;
                    Changed(changed);
                    return true;
                }
                if (permitted)
                {
                    _state->typingRun.reset();
                    const auto end = selection.caret + text.size();
                    bool changed{};
                    if (_state->document.TryReplaceImpl(selection.caret, selection.caret, text, {end, end}, true, false, changed) !=
                        RichText::SourceResult::Success)
                        return false;
                    _state->smartTypingSite = changed ? std::optional{State::SmartTypingSite{Revision(), end}} : std::nullopt;
                    Changed(changed);
                    return true;
                }
            }
        }
        const bool word = IsHistoryWordElement(text);
        if (word && selection.Start() == selection.End())
        {
            const auto now      = GetTickCount64();
            const auto previous = _state->typingRun;
            const bool merge    = previous && previous->kind == State::TypingRun::Kind::Insert && previous->revision == Revision() &&
                                  previous->selectionEpoch == _state->document._selectionEpoch && previous->caret == selection.caret &&
                                  now >= previous->lastTick && now - previous->lastTick <= 1000u && previous->units + text.size() <= 64u &&
                                  _state->document.CanUndo();
            const auto end      = selection.caret + text.size();
            bool changed{};
            if (_state->document.TryReplaceImpl(selection.caret, selection.caret, text, {end, end}, true, merge, changed) != RichText::SourceResult::Success)
                return false;
            if (changed)
                _state->typingRun = State::TypingRun{State::TypingRun::Kind::Insert,
                                                     Revision(),
                                                     _state->document._selectionEpoch,
                                                     now,
                                                     end,
                                                     merge ? previous->units + text.size() : text.size()};
            else
                _state->typingRun.reset();
            Changed(changed);
        }
        else
        {
            _state->typingRun.reset();
            static_cast<void>(ReplaceSelection(std::move(text)));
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
bool RichTextEditor::OnKeyDown(ControlHost& host, UINT key, UINT modifiers) noexcept
{
    const Failure::Scope entryFailureScope;
    try
    {
        if (! IsEnabled())
            return false;
        if (! KeyKeepsPendingSurrogate(key))
            _state->pendingLeadSurrogate = 0;
        const bool control = ModifiersContainCtrl(modifiers), shift = ModifiersContainShift(modifiers);
        _state->suppressTaskSpace = false;
        if (_state->taskFocusIntent)
        {
            const auto intent = *_state->taskFocusIntent;
            if (Revision() != intent.revision || _state->document._selectionEpoch != intent.selectionEpoch ||
                (! Editable() && _state->taskTogglePolicy != RichTextTaskTogglePolicy::AlwaysInteractive))
                _state->taskFocusIntent.reset();
            else if (const auto document = GetAcknowledgedSemanticDocument(host))
            {
                _state->taskFocusIntent.reset();
                for (std::size_t element = 0u; element < document->Elements().size(); ++element)
                    if (document->Elements()[element].role == RichText::SemanticRole::Task && document->Elements()[element].taskMarker == intent.marker)
                    {
                        _state->keyboardNavigationDocument = document;
                        _state->keyboardNavigationElement  = element;
                        // Element navigation draws no caret: it holds no deadline until the selection moves again.
                        CaretClockAccess::Restart(host, *this, false);
                        break;
                    }
            }
        }
        if (! ModifiersContainAlt(modifiers))
        {
            if (key == VK_INSERT && control && ! shift)
                return OnKeyDown(host, 'C', MK_CONTROL);
            if (key == VK_INSERT && shift && ! control)
                return OnKeyDown(host, 'V', MK_CONTROL);
            if (key == VK_DELETE && shift && ! control)
                return OnKeyDown(host, 'X', MK_CONTROL);
        }
        if (control || key == VK_ESCAPE || key == VK_RETURN || key == VK_TAB || key == VK_F2 || key == VK_LEFT || key == VK_RIGHT || key == VK_UP ||
            key == VK_DOWN || key == VK_HOME || key == VK_END || key == VK_PRIOR || key == VK_NEXT)
        {
            _state->typingRun.reset();
            _state->autoFormatRun.reset();
            _state->smartTypingSite.reset();
        }
        if (_state->markdownShortcutsEnabled && Editable() && control && ! ModifiersContainAlt(modifiers) && shift && key >= '0' && key <= '6' &&
            _state->markdownRendering && _state->mode == RichText::ViewMode::Rich && ! _state->sourceEditing)
        {
            RichText::MarkdownCommandRequest request;
            request.command      = RichText::MarkdownCommand::SetHeading;
            request.headingLevel = key - static_cast<UINT>('0');
            static_cast<void>(ExecuteMarkdownCommand(request));
            return true;
        }
        if (ModifiersContainAlt(modifiers) && ! control && ! shift && (key == VK_UP || key == VK_DOWN) && Editable() && ! _state->sourceEditing)
        {
            if (_state->markdownRendering && _state->mode == RichText::ViewMode::Rich &&
                GetMarkdownRenderingStatus() != MarkdownRenderingStatus::SourceFallback)
            {
                RichText::MarkdownCommandRequest request;
                request.command = key == VK_UP ? RichText::MarkdownCommand::MoveLineUp : RichText::MarkdownCommand::MoveLineDown;
                return ExecuteMarkdownCommand(request) != RichText::MarkdownCommandStatus::Unavailable;
            }
            if (MarkdownCommandInputBlocked(&host, this))
                return false;
            const auto source    = Snapshot();
            const auto text      = source.Text();
            const auto selection = GetSelection();
            const auto start     = selection.Start() == 0u ? 0u : text.find_last_of(L"\r\n", selection.Start() - 1u) + 1u;
            const auto lineEnd   = [&](size_t at)
            {
                const auto found = text.find_first_of(L"\r\n", at);
                return found == std::wstring_view::npos ? text.size() : found;
            };
            const auto afterEol = [&](size_t at)
            {
                if (at < text.size() && text[at] == L'\r' && at + 1u < text.size() && text[at + 1u] == L'\n')
                    return at + 2u;
                return at < text.size() ? at + 1u : at;
            };
            const auto currentBody = lineEnd(start);
            if (selection.End() > currentBody)
                return false;
            size_t first = start, firstBody = currentBody, second = afterEol(currentBody), secondBody{};
            if (key == VK_UP)
            {
                if (start == 0u)
                    return false;
                auto boundary = start - 1u;
                if (text[boundary] == L'\n' && boundary > 0u && text[boundary - 1u] == L'\r')
                    --boundary;
                first      = boundary == 0u ? 0u : text.find_last_of(L"\r\n", boundary - 1u) + 1u;
                firstBody  = boundary;
                second     = start;
                secondBody = currentBody;
            }
            else
            {
                if (second == text.size())
                    return false;
                secondBody = lineEnd(second);
            }
            const auto end = afterEol(secondBody);
            std::wstring replacement(0u, L' ');
            replacement.append(text.substr(second, secondBody - second));
            replacement.append(text.substr(firstBody, second - firstBody));
            replacement.append(text.substr(first, firstBody - first));
            replacement.append(text.substr(secondBody, end - secondBody));
            const auto target = key == VK_UP ? first : first + secondBody - second + second - firstBody;
            const RichText::Selection after{target + selection.anchor - start, target + selection.caret - start};
            const RichText::SourceEdit edit{{first, end}, replacement};
            return ApplySourceEdits(source, Revision(), std::span(&edit, 1u), after);
        }
        if (ModifiersContainAlt(modifiers))
            return false;
        if (! control && shift && (key == VK_LEFT || key == VK_RIGHT || key == VK_UP || key == VK_DOWN) && ExtendTableCellRange(host, key))
            return true;
        if (key == VK_ESCAPE && ClearTableCellRange())
        {
            const auto release = ReleaseUnchangedCaptureOnExit(host, *this);
            _state->CancelPointerGesture();
            SelectionChanged(false);
            return true;
        }
        if (control && ! shift && (key == VK_OEM_PLUS || key == VK_ADD || key == VK_OEM_MINUS || key == VK_SUBTRACT || key == L'0'))
        {
            const float next = key == L'0' ? 1.0f : std::clamp(GetZoom() * ((key == VK_OEM_PLUS || key == VK_ADD) ? 1.1f : 1.0f / 1.1f), .25f, 4.0f);
            SetZoom(next);
            return true;
        }
        if (key == VK_ESCAPE && ! _state->sourceEditing && ! std::holds_alternative<std::monostate>(_state->pointerGesture))
        {
            const auto release = ReleaseUnchangedCaptureOnExit(host, *this);
            _state->CancelPointerGesture();
            PublishSelectionChanged();
            return true;
        }
        if (_state->markdownShortcutsEnabled && Editable() && control && _state->markdownRendering && _state->mode == RichText::ViewMode::Rich &&
            ! _state->sourceEditing)
        {
            if ((! shift && key == VK_OEM_3) || (shift && key == 'X'))
            {
                RichText::MarkdownCommandRequest request;
                request.command = RichText::MarkdownCommand::ToggleStyle;
                request.style   = shift ? RichText::MarkdownTextStyle::Strikethrough : RichText::MarkdownTextStyle::Code;
                static_cast<void>(ExecuteMarkdownCommand(request));
                return true;
            }
            if (! shift && key == 'K')
            {
                const auto composition = host.GetFocusControl() == this ? host.GetNativeTextCompositionActive(this) : std::optional<bool>{false};
                if ((host.GetFocusControl() == this && host.HasActiveNativeTextInputSession() && ! composition) || composition.value_or(false))
                    return true;
                const auto callback = _state->onLinkEditRequested;
                if (! callback)
                    return false;
                try
                {
                    const Failure::Scope callbackFailureScope;
                    (*callback)();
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
        }
        if (_state->searchShortcutsEnabled)
        {
            if (control && ! shift && key == 'F')
            {
                const auto callback = _state->onFindRequested;
                if (! callback)
                    return false;
                try
                {
                    const Failure::Scope callbackFailureScope;
                    (*callback)();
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
            if (! control && key == VK_F3 && ! _state->searchQuery.empty())
            {
                static_cast<void>(SelectSourceMatch(_state->searchQuery, shift, _state->searchOptions));
                return true;
            }
        }
        if (control && shift && key == 'C' && _state->HasCodeCopy() && _state->appearance.markdownPresentation == RichText::MarkdownPresentationStyle::Subtle)
        {
            if (const auto document = GetAcknowledgedSemanticDocument(host); document && ! document->Syntax()->SourceRegion())
            {
                const auto caret    = GetSelection().caret;
                const auto elements = document->Elements();
                for (size_t index = 0u; index < elements.size(); ++index)
                    if (elements[index].source.first <= caret && caret < elements[index].source.last && RichText::Detail::IsCodeBlock(*document, index))
                    {
                        static_cast<void>(InvokeSemanticCodeCopy(host, document, index));
                        return true;
                    }
            }
            return false;
        }
        if (_state->sourceEditing && (key == VK_ESCAPE || (control && key == VK_RETURN && ! shift) || (key == VK_F2 && ! control && ! shift)))
            return EndSemanticSourceEdit(host);
        if (key == VK_F8 && ! control)
            return SelectMarkdownDiagnostic(host, shift);
        if (key == VK_SPACE && ! control && ! shift && ! ModifiersContainAlt(modifiers) && _state->keyboardNavigationElement != RichText::MarkdownNoNode)
        {
            const auto document = _state->keyboardNavigationDocument.lock();
            const auto element  = _state->keyboardNavigationElement;
            if (document && GetAcknowledgedSemanticDocument(host) == document && element < document->Elements().size() &&
                document->Elements()[element].role == RichText::SemanticRole::Disclosure)
            {
                _state->suppressTaskSpace = true;
                return SetSemanticDisclosure(host, document, element, ! document->Elements()[element].disclosureExpanded);
            }
            if (document && GetAcknowledgedSemanticDocument(host) == document && element < document->Elements().size() &&
                document->Elements()[element].role == RichText::SemanticRole::Task &&
                (Editable() || (IsEnabled() && _state->taskTogglePolicy == RichTextTaskTogglePolicy::AlwaysInteractive)))
            {
                _state->suppressTaskSpace = true;
                if (Revision() != std::numeric_limits<uint64_t>::max())
                    _state->taskFocusIntent =
                        State::TaskFocusIntent{document->Elements()[element].taskMarker, Revision() + 1u, _state->document._selectionEpoch};
                return ToggleSemanticTask(host, document, element);
            }
        }
        if (key == VK_F2 && ! control && ! shift)
        {
            if (const auto document = GetAcknowledgedSemanticDocument(host))
            {
                const auto caret = GetSelection().caret;
                auto containing = RichText::MarkdownNoNode, trailing = RichText::MarkdownNoNode, leading = RichText::MarkdownNoNode;
                std::size_t containingLength = std::numeric_limits<std::size_t>::max(), trailingLength = containingLength, leadingLength = containingLength;
                for (std::size_t element = 0u; element < document->Elements().size(); ++element)
                    if (const auto range = document->SourceEditingRange(element))
                    {
                        const auto source = *range;
                        const auto length = source.last - source.first;
                        if (caret == source.first && length < leadingLength)
                        {
                            leading       = element;
                            leadingLength = length;
                        }
                        if (caret >= source.first && caret < source.last && length < containingLength)
                        {
                            containing       = element;
                            containingLength = length;
                        }
                        else if (caret == source.last && length < trailingLength)
                        {
                            trailing       = element;
                            trailingLength = length;
                        }
                    }
                if (leading != RichText::MarkdownNoNode)
                    return BeginSemanticSourceEdit(host, document, leading);
                if (trailing != RichText::MarkdownNoNode && trailingLength < containingLength)
                    return BeginSemanticSourceEdit(host, document, trailing);
                if (containing != RichText::MarkdownNoNode)
                    return BeginSemanticSourceEdit(host, document, containing);
                // A graphic exposes leading/trailing source carets. Its end
                // remains an entry site before following ordinary text. Prefer
                // a new object's leading site when two envelopes touch.
                if (trailing != RichText::MarkdownNoNode)
                    return BeginSemanticSourceEdit(host, document, trailing);
                const auto& syntax = document->Syntax();
                for (std::size_t node = 0u; node < syntax->Nodes().size(); ++node)
                {
                    const auto& block = syntax->Nodes()[node].block;
                    if ((block.kind == RichText::MarkdownBlockKind::ReferenceDefinition ||
                         std::ranges::binary_search(RichText::Detail::SemanticExtensionAccess::AbbreviationNodes(*document), node)) &&
                        caret >= block.source.first && caret < block.source.last)
                        return BeginReferenceDefinitionSourceEdit(host, syntax, node);
                }
            }
            return false;
        }
        if (control)
        {
            if (key == VK_TAB && ! _state->sourceEditing && CanChangeSemanticSourcePresentation(host))
            {
                const auto document = GetAcknowledgedSemanticDocument(host);
                if (document)
                {
                    std::size_t first = RichText::MarkdownNoNode, last = RichText::MarkdownNoNode;
                    std::size_t next = RichText::MarkdownNoNode, previous = RichText::MarkdownNoNode;
                    const auto current = _state->keyboardNavigationDocument.lock() == document ? _state->keyboardNavigationElement : RichText::MarkdownNoNode;
                    bool pastCurrent   = false;
                    for (std::size_t element = 0u; element < document->Elements().size(); ++element)
                    {
                        const auto role = document->Elements()[element].role;
                        if (role != RichText::SemanticRole::FootnoteBacklink && role != RichText::SemanticRole::Disclosure &&
                            (role != RichText::SemanticRole::Task || (! Editable() && _state->taskTogglePolicy != RichTextTaskTogglePolicy::AlwaysInteractive)))
                            continue;
                        if (first == RichText::MarkdownNoNode)
                            first = element;
                        if (pastCurrent && next == RichText::MarkdownNoNode)
                            next = element;
                        if (element == current)
                        {
                            previous    = last;
                            pastCurrent = true;
                        }
                        last = element;
                    }
                    const auto target = shift ? (previous != RichText::MarkdownNoNode ? previous : last) : (next != RichText::MarkdownNoNode ? next : first);
                    if (target != RichText::MarkdownNoNode)
                    {
                        const auto* geometry = _state->layout.SemanticGeometry();
                        std::optional<D2D1_RECT_F> bounds;
                        if (! geometry || FAILED(geometry->TryElementBounds(target, bounds)))
                            return false;
                        if (! bounds)
                            return false;
                        _state->keyboardNavigationDocument = document;
                        _state->keyboardNavigationElement  = target;
                        // Element navigation draws no caret: it holds no deadline until the selection moves again.
                        CaretClockAccess::Restart(host, *this, false);
                        _state->caretLink = document->Elements()[target].display;
                        // Even a no-op scroll needs the new keyboard adornment painted.
                        const auto lifetime = GetLifetimeToken();
                        RequestInvalidate();
                        if (lifetime.expired() || GetHost() != &host)
                            return true;
                        return SetScrollOffsetDip(bounds->top);
                    }
                }
            }
            if (key == VK_RETURN && ! shift && _state->keyboardNavigationElement != RichText::MarkdownNoNode)
            {
                const auto document = _state->keyboardNavigationDocument.lock();
                const auto element  = _state->keyboardNavigationElement;
                if (document && GetAcknowledgedSemanticDocument(host) == document)
                    return NavigateSemanticElement(host, document, element);
            }
            if (key == VK_RETURN && ! shift)
                if (const auto document = GetAcknowledgedSemanticDocument(host))
                {
                    for (const auto& navigation : document->Navigation())
                    {
                        const auto& source = document->Elements()[navigation.element].source;
                        if (source.first < source.last && GetSelection().caret >= source.first && GetSelection().caret < source.last)
                            return NavigateSemanticElement(host, document, navigation.element);
                    }
                    for (size_t element = 0u; element < document->Elements().size(); ++element)
                    {
                        const auto& link = document->Elements()[element];
                        if (link.role == RichText::SemanticRole::Link && link.source.first <= GetSelection().caret && GetSelection().caret < link.source.last)
                            return NavigateSemanticElement(host, document, element);
                    }
                    if (_state->onImageActivated)
                        for (size_t element = 0u; element < document->Elements().size(); ++element)
                        {
                            const auto& image = document->Elements()[element];
                            if (image.role == RichText::SemanticRole::Image && image.source.first <= GetSelection().caret &&
                                GetSelection().caret < image.source.last)
                                return ActivateSemanticImage(host, document, element);
                        }
                }
            switch (key)
            {
                case 'A': return OnSelectAll(host);
                case 'C': return OnCopy(host);
                case 'X':
                {
                    if (! Editable())
                        return false;
                    const auto lifetime  = GetLifetimeToken();
                    const auto revision  = Revision();
                    const auto binding   = _state->bindingRevision;
                    const auto selection = GetSelection();
                    const auto focus     = host.GetFocusControl();
                    if (OnCopy(host) && ! lifetime.expired() && GetHost() == &host && _state->bindingRevision == binding && Revision() == revision &&
                        GetSelection() == selection && host.GetFocusControl() == focus)
                        static_cast<void>(Erase(host, false, false));
                    return true;
                }
                case 'V':
                {
                    if (! Editable())
                        return false;
                    if (host.GetFocusControl() == this)
                    {
                        NativeTextInputState input{.text = std::wstring(0u, L' '), .compositionClauseBoundaries = std::vector<size_t>(0u)};
                        const bool available = host.TryReadNativeTextInputState(this, input);
                        if ((host.HasActiveNativeTextInputSession() && ! available) ||
                            (available && (input.compositionStartIndex || input.compositionEndIndex)))
                            return true;
                    }
                    const auto lifetime       = GetLifetimeToken();
                    const auto revision       = Revision();
                    const auto binding        = _state->bindingRevision;
                    const auto location       = _state->imageLocationRevision;
                    const auto selection      = GetSelection();
                    const auto focus          = host.GetFocusControl();
                    const auto selectionEpoch = _state->document._selectionEpoch, interaction = host.GetInteractionRevision();
                    const auto tableRange = GetTableCellRange();
                    if (tableRange)
                    {
                        const auto plain = host.ReadTextFromClipboard();
                        if (plain && ! lifetime.expired() && GetHost() == &host && host.GetFocusControl() == focus && _state->bindingRevision == binding &&
                            Revision() == revision && _state->document._selectionEpoch == selectionEpoch && host.GetInteractionRevision() == interaction &&
                            GetTableCellRange() == tableRange)
                            static_cast<void>(ReplaceTableCellRange(*plain));
                        return true;
                    }
                    if (shift)
                    {
                        const auto plain = host.ReadTextFromClipboard();
                        if (plain && ! plain->empty() && ! lifetime.expired() && GetHost() == &host && host.GetFocusControl() == focus &&
                            _state->bindingRevision == binding && Revision() == revision && _state->imageLocationRevision == location &&
                            _state->document._selectionEpoch == selectionEpoch && host.GetInteractionRevision() == interaction && GetSelection() == selection)
                            static_cast<void>(ReplaceSelection(*plain));
                        return true;
                    }
                    TextClipboardContent content;
                    const bool available =
                        host.ReadClipboardContent(content,
                                                  bool(_state->htmlPasteConverter) && _state->markdownRendering && _state->mode == RichText::ViewMode::Rich,
                                                  bool(_state->bitmapPasteHandler) && CanPasteMarkdownFileReferences(selection));
                    if (available && ! lifetime.expired() && GetHost() == &host && host.GetFocusControl() == focus && _state->bindingRevision == binding &&
                        Revision() == revision && _state->imageLocationRevision == location && _state->document._selectionEpoch == selectionEpoch &&
                        host.GetInteractionRevision() == interaction && GetSelection() == selection)
                    {
                        if (! content.filePaths.empty())
                            static_cast<void>(ApplyClipboardFilePaste(content));
                        else if (! content.bitmapDib.empty())
                            static_cast<void>(ApplyClipboardBitmapPaste(content));
                        else
                        {
                            if (_state->markdownRendering && _state->mode == RichText::ViewMode::Rich && ! _state->sourceEditing &&
                                selection.Start() == selection.End() && content.text.contains(L'\t'))
                            {
                                if (const auto* geometry = LayoutIsCurrent(host) ? _state->layout.SemanticGeometry() : nullptr)
                                {
                                    const auto syntax = GetMarkdownSyntax();
                                    const auto cell   = geometry->SourceSyntaxNode(selection.caret, _state->sourceCaretSite);
                                    if (syntax && cell < syntax->Nodes().size() && syntax->Nodes()[cell].block.kind == RichText::MarkdownBlockKind::TableCell)
                                    {
                                        RichText::MarkdownCommandRequest request;
                                        request.command          = RichText::MarkdownCommand::SetTableCell;
                                        request.targetCell       = cell;
                                        request.tableInputFormat = RichText::MarkdownTableInputFormat::Tsv;
                                        request.text             = content.text;
                                        static_cast<void>(ExecuteMarkdownCommand(request));
                                        return true;
                                    }
                                }
                            }
                            std::wstring replacement(0u, L' ');
                            bool stalePaste        = false;
                            const bool transformed = TryPrepareClipboardPaste(content, replacement, &stalePaste);
                            if (stalePaste || lifetime.expired() || GetHost() != &host || host.GetFocusControl() != focus ||
                                _state->bindingRevision != binding || Revision() != revision || _state->imageLocationRevision != location ||
                                _state->document._selectionEpoch != selectionEpoch || host.GetInteractionRevision() != interaction ||
                                GetSelection() != selection)
                                return true;
                            if (transformed)
                                static_cast<void>(ReplaceSelection(std::move(replacement)));
                            else if (! content.text.empty())
                                static_cast<void>(ReplaceSelection(std::move(content.text)));
                        }
                    }
                    return true;
                }
                case 'Z':
                    if (! Editable())
                        return false;
                    static_cast<void>(shift ? Redo() : Undo());
                    return true;
                case 'Y':
                    if (! Editable())
                        return false;
                    static_cast<void>(Redo());
                    return true;
                case 'B':
                case 'I':
                    if (! Editable())
                        return false;
                    if (_state->markdownRendering && _state->mode == RichText::ViewMode::Rich)
                    {
                        RichText::MarkdownCommandRequest request;
                        request.command = RichText::MarkdownCommand::ToggleStyle;
                        request.style   = key == 'B' ? RichText::MarkdownTextStyle::Strong : RichText::MarkdownTextStyle::Emphasis;
                        static_cast<void>(ExecuteMarkdownCommand(request));
                    }
                    else
                        static_cast<void>(ToggleFormatting(key == 'B' ? L"**" : L"*"));
                    return true;
                case VK_RETURN:
                    if (! Editable())
                        return false;
                    if (_state->markdownRendering && _state->mode == RichText::ViewMode::Rich)
                    {
                        RichText::MarkdownCommandRequest request;
                        request.command = RichText::MarkdownCommand::ExitCodeBlock;
                        if (ExecuteMarkdownCommand(request) != RichText::MarkdownCommandStatus::Unavailable)
                            return true;
                        request.command = RichText::MarkdownCommand::ToggleTask;
                        static_cast<void>(ExecuteMarkdownCommand(request));
                        return true;
                    }
                    break;
                default: break;
            }
        }
        switch (key)
        {
            case VK_TAB:
                if (! control && Editable() && _state->appearance.sourceTabSpaces != 0u)
                {
                    const auto selection = GetSelection();
                    const auto snapshot  = Snapshot();
                    const auto text      = snapshot.Text();
                    RichText::MarkdownRange scope{0u, text.size()};
                    std::shared_ptr<const RichText::MarkdownSyntax> codeSyntax;
                    std::optional<RichText::MarkdownNode> codeNode; // A copy: the sequence returns each record by value.
                    bool eligible = _state->mode == RichText::ViewMode::Source;
                    if (_state->sourceEditing)
                    {
                        scope    = _state->sourceEditing->region.source;
                        eligible = true;
                    }
                    else if (! eligible && _state->markdownRendering)
                    {
                        codeSyntax = GetMarkdownSyntax();
                        if (codeSyntax)
                            for (const auto& node : codeSyntax->Nodes())
                                if ((node.block.kind == RichText::MarkdownBlockKind::FencedCode ||
                                     node.block.kind == RichText::MarkdownBlockKind::IndentedCode) &&
                                    selection.Start() >= node.block.content.first && selection.End() <= node.block.content.last)
                                {
                                    scope    = node.block.content;
                                    codeNode = node;
                                    eligible = true;
                                    break;
                                }
                    }
                    if (eligible && selection.Start() >= scope.first && selection.End() <= scope.last)
                    {
                        NativeTextInputState input{.text = std::wstring(0u, L' '), .compositionClauseBoundaries = std::vector<size_t>(0u)};
                        if (host.GetFocusControl() == this)
                        {
                            const bool available = host.TryReadNativeTextInputState(this, input);
                            if ((host.HasActiveNativeTextInputSession() && ! available) ||
                                (available && (input.compositionStartIndex || input.compositionEndIndex)))
                                return true;
                        }
                        const std::wstring indent(_state->appearance.sourceTabUsesTabs ? 1u : _state->appearance.sourceTabSpaces,
                                                  _state->appearance.sourceTabUsesTabs ? L'\t' : L' ');
                        if (! shift && selection.Start() == selection.End())
                        {
                            const RichText::SourceEdit edit{{selection.Start(), selection.End()}, indent};
                            const auto end = selection.Start() + indent.size();
                            static_cast<void>(ApplySourceEdits(snapshot, Revision(), std::span(&edit, 1u), {end, end}));
                            return true;
                        }
                        auto line = selection.Start();
                        while (line > scope.first && text[line - 1u] != L'\n' && text[line - 1u] != L'\r')
                            --line;
                        std::vector<RichText::SourceEdit> edits(0u);
                        std::size_t contentLine{};
                        while (line <= selection.End() && line < scope.last)
                        {
                            if (line == selection.End() && selection.Start() != selection.End())
                                break;
                            auto lineEnd = line;
                            while (lineEnd < scope.last && text[lineEnd] != L'\r' && text[lineEnd] != L'\n')
                                ++lineEnd;
                            auto insertion  = line;
                            auto contentEnd = lineEnd;
                            if (codeNode)
                            {
                                while (contentLine < codeNode->lines.size() && codeNode->lines[contentLine].source.first < line)
                                    ++contentLine;
                                // The parser already removed quote/list prefixes.
                                // A partially consumed tab still belongs to its
                                // container: edit only concrete content after it.
                                if (contentLine < codeNode->lines.size() && codeNode->lines[contentLine].source.first <= lineEnd)
                                {
                                    insertion  = codeNode->lines[contentLine].source.first;
                                    contentEnd = std::min(contentEnd, codeNode->lines[contentLine].source.last);
                                }
                                else
                                    insertion = scope.last;
                            }
                            if (insertion < scope.last)
                            {
                                size_t remove = 0u;
                                if (shift)
                                {
                                    if (insertion < contentEnd && text[insertion] == L'\t')
                                        remove = 1u;
                                    else
                                        while (remove < _state->appearance.sourceTabSpaces && insertion + remove < contentEnd &&
                                               text[insertion + remove] == L' ')
                                            ++remove;
                                    if (remove != 0u)
                                        edits.push_back({{insertion, insertion + remove}, {}});
                                }
                                else
                                    edits.push_back({{insertion, insertion}, indent});
                            }
                            line = lineEnd;
                            if (line == scope.last)
                                break;
                            if (text[line++] == L'\r' && line < scope.last && text[line] == L'\n')
                                ++line;
                        }
                        if (! edits.empty())
                        {
                            const auto map = [&](size_t offset, bool leading)
                            {
                                size_t mapped = offset;
                                for (const auto& edit : edits)
                                {
                                    if (edit.source.first > offset || (leading && edit.source.first == offset))
                                        break;
                                    if (edit.source.first == edit.source.last)
                                        mapped += edit.replacement.size();
                                    else
                                        mapped -= (std::min)(offset, edit.source.last) - edit.source.first;
                                }
                                return mapped;
                            };
                            const auto start = map(selection.Start(), true);
                            const auto end   = map(selection.End(), false);
                            const RichText::Selection after =
                                selection.anchor <= selection.caret ? RichText::Selection{start, end} : RichText::Selection{end, start};
                            static_cast<void>(ApplySourceEdits(snapshot, Revision(), edits, after));
                        }
                        return true;
                    }
                }
                if (! control && ! _state->sourceEditing && _state->markdownRendering && _state->mode == RichText::ViewMode::Rich)
                {
                    RichText::MarkdownCommandRequest request;
                    request.command = shift ? RichText::MarkdownCommand::PreviousTableCell : RichText::MarkdownCommand::NextTableCell;
                    if (ExecuteMarkdownCommand(request) != RichText::MarkdownCommandStatus::Unavailable)
                        return true;
                    request.command = shift ? RichText::MarkdownCommand::OutdentList : RichText::MarkdownCommand::IndentList;
                    return ExecuteMarkdownCommand(request) != RichText::MarkdownCommandStatus::Unavailable;
                }
                return false;
            case VK_BACK:
            case VK_DELETE:
            {
                if (const auto range = GetTableCellRange())
                {
                    std::wstring row(range->lastColumn - range->firstColumn, L'\t');
                    if (row.empty())
                        row = L"\"\"";
                    std::wstring emptyCells = row;
                    for (auto index = range->firstRow; index < range->lastRow; ++index)
                    {
                        emptyCells += L'\n';
                        emptyCells += row;
                    }
                    static_cast<void>(ReplaceTableCellRange(emptyCells));
                    return true;
                }
                const bool backwards = key == VK_BACK;
                const auto selection = GetSelection();
                bool merge           = false;
                if (! control && Editable() && selection.Start() == selection.End() &&
                    (_state->sourceEditing || _state->mode == RichText::ViewMode::Source ||
                     GetMarkdownRenderingStatus() == MarkdownRenderingStatus::SourceFallback))
                {
                    const auto source = Snapshot();
                    auto range        = TextElementRange{};
                    if (! _state->sourceEditing && _state->mode == RichText::ViewMode::Source && LayoutIsCurrent(host))
                    {
                        const auto projected = _state->layout.DeletionRange(selection.caret, backwards);
                        range                = {projected.first, projected.second};
                    }
                    else
                        range = RichText::Detail::SourceWindowRange(source,
                                                                    selection.caret,
                                                                    backwards ? RichText::Detail::SourceWindowOperation::DeleteBackward
                                                                              : RichText::Detail::SourceWindowOperation::DeleteForward);
                    const auto units = range.last - range.first;
                    const bool word  = units <= 64u && IsHistoryWordElement(source.Slice(range.first, range.last));
                    if (word)
                    {
                        const auto now      = GetTickCount64();
                        const auto previous = _state->typingRun;
                        const auto kind     = backwards ? State::TypingRun::Kind::Backspace : State::TypingRun::Kind::Delete;
                        merge = previous && previous->kind == kind && previous->revision == Revision() &&
                                previous->selectionEpoch == _state->document._selectionEpoch && previous->caret == selection.caret &&
                                now >= previous->lastTick && now - previous->lastTick <= 1000u && previous->units + units <= 64u && _state->document.CanUndo();
                        _state->typingRun = State::TypingRun{
                            kind, Revision() + 1u, _state->document._selectionEpoch, now, range.first, merge ? previous->units + units : units};
                    }
                    else
                        _state->typingRun.reset();
                }
                else if (control || ! Editable() || selection.Start() != selection.End() || ! _state->markdownRendering ||
                         _state->mode != RichText::ViewMode::Rich)
                    _state->typingRun.reset();
                static_cast<void>(Erase(host, backwards, control, merge));
                return true;
            }
            case VK_LEFT:
            case VK_RIGHT:
            case VK_UP:
            case VK_DOWN:
            case VK_HOME:
            case VK_END:
            case VK_PRIOR:
            case VK_NEXT: MoveCaret(host, key, shift, control); return true;
            case VK_ESCAPE:
            {
                if (! _state->IsPointerDragActive())
                    return false;
                _state->CancelPointerGesture();
                const auto lifetime = GetLifetimeToken();
                // A drag a touch or pen contact's capture slot carries ends there (W5.8); the host's capture is the mouse's.
                if (! ControlCaptureAccess::ReleaseContactGestureOf(host, *this))
                    host.ReleaseMouseCapture();
                if (! lifetime.expired() && GetHost() == &host)
                    PublishSelectionChanged();
                return true;
            }
            case VK_RETURN:
                if (! Editable())
                    return false;
                host.AllowTranslatedCharacter(); // WM_CHAR / correlated DispatchCharacter performs the one insertion.
                return true;
            default: return false;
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
bool RichTextEditor::OnContextMenu(ControlHost& host, bool keyboardInvocation, D2D1_POINT_2F point) noexcept
{
    const Failure::Scope entryFailureScope;
    try
    {
        if (! IsEnabled() || ! IsVisible())
            return false;
        const auto lifetime = GetLifetimeToken();
        const auto geometry = host.GetInteractionRevision();
        host.SetFocusControl(this);
        if (lifetime.expired() || GetHost() != &host || host.GetInteractionRevision() != geometry || host.GetFocusControl() != this)
            return true;
        if (! keyboardInvocation && LayoutIsCurrent(host))
        {
            const auto previousSite = _state->sourceCaretSite;
            const auto source       = HitSource(host, point);
            const auto selection    = GetSelection();
            if (source < selection.Start() || source >= selection.End())
            {
                _state->document.SetSelection({source, source});
                const auto revision = Revision();
                SelectionChanged();
                if (lifetime.expired() || GetHost() != &host || host.GetInteractionRevision() != geometry || host.GetFocusControl() != this ||
                    Revision() != revision || GetSelection() != RichText::Selection{source, source})
                    return true;
            }
            else
                _state->sourceCaretSite = previousSite;
        }
        try
        {
            if (Control::OnContextMenu(host, keyboardInvocation, point))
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
        const auto hwnd = host.GetHwnd();
        if (! _state->contextMenuLabels || ! hwnd)
            return false;
        std::vector<MenuFlyoutItem> items(0u);
        BuildDefaultContextMenuItems(items);
        const auto anchor = ResolveContextMenuAnchor(host, keyboardInvocation, point);
        if (lifetime.expired() || GetHost() != &host)
            return true;
        auto* owner        = &host;
        const auto binding = _state->bindingRevision;
        ContextMenuSessionCallbacks options;
        options.focusFirstNavigableItem = keyboardInvocation;
        return ContextMenu::ShowAsync(hwnd,
                                      anchor,
                                      items,
                                      host.GetTheme(),
                                      [this, lifetime, owner, binding](std::optional<int> command)
        {
            if (lifetime.expired() || GetHost() != owner || _state->bindingRevision != binding || ! command)
                return;
            static_cast<void>(InvokeDefaultContextMenuCommand(*owner, command.value()));
        },
                                      options);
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
bool RichTextEditor::OnCopy(ControlHost& host) noexcept
{
    const Failure::Scope entryFailureScope;
    try
    {
        if (! IsEnabled())
            return false;
        const auto selection = GetSelection();
        if (selection.Start() == selection.End())
            return false;
        // Copy exact Markdown source, including delimiters and original EOLs.
        const auto text = Snapshot().Slice(selection.Start(), selection.End());
        return host.CopyTextToClipboard(text);
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}
bool RichTextEditor::OnSelectAll(ControlHost&) noexcept
{
    const Failure::Scope entryFailureScope;
    try
    {
        if (! IsEnabled())
            return false;
        SetSelection({0, _state->document.Length()});
        return true;
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}
bool HeldPressAccess::RichTextEditorPressIsHeldGesture(const RichTextEditor& editor) noexcept
{
    // The scrollbar thumb drag; a press on the text keeps the long press (its context menu).
    return editor._state && editor._state->IsScrollbarDragging();
}

bool RichTextEditor::OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) noexcept
{
    const Failure::Scope entryFailureScope;
    try
    {
        {
            const auto lifetime = GetLifetimeToken();
            StopWheelScrollMotion(host);
            if (lifetime.expired() || GetHost() != &host)
                return true;
        }
        if (_state->IsMiddleAutoScrolling())
        {
            const auto lifetime = GetLifetimeToken();
            _state->CancelPointerGesture();
            host.ReleaseMouseCapture();
            if (lifetime.expired() || GetHost() != &host)
                return true;
        }
        if (! IsEnabled() || rightButton || GetHost() != &host || ! LayoutIsCurrent(host))
            return false;
        if (! ModifiersContainCtrl(modifiers) && ! ModifiersContainShift(modifiers) && ! ModifiersContainAlt(modifiers))
        {
            const auto index = CodeCopyElementAt(host, point);
            if (index != RichText::MarkdownNoNode)
                if (const auto copy = GetSemanticCodeCopyBounds(host, index);
                    copy && point.x >= copy->left && point.x <= copy->right && point.y >= copy->top && point.y <= copy->bottom)
                {
                    _state->pointerGesture.emplace<State::CodeCopyPressGesture>(
                        State::CodeCopyPressGesture{GetAcknowledgedSemanticDocument(host), index, *copy});
                    host.CaptureMouse(this);
                    return true;
                }
        }
        const auto lifetime = GetLifetimeToken();
        const auto geometry = host.GetInteractionRevision();
        host.SetFocusControl(this);
        if (lifetime.expired() || GetHost() != &host || host.GetInteractionRevision() != geometry || ! IsEnabled() || ! IsVisible() ||
            host.GetFocusControl() != this || ! LayoutIsCurrent(host))
            return true;
        if (const auto info = GetScrollInfo(); info && info->contentHeightDip > info->viewportHeightDip)
        {
            const auto track = ScrollbarTrack();
            if (point.x >= track.left && point.x < track.right && point.y >= track.top && point.y < track.bottom)
            {
                const float extent = info->contentHeightDip - info->viewportHeightDip;
                const auto thumb   = ComputeScrollbarThumbHitRect(
                    track, ScrollbarOrientation::Vertical, info->viewportHeightDip, info->contentHeightDip, info->offsetDip, extent);
                if (point.y >= thumb.top && point.y < thumb.bottom)
                {
                    _state->pointerGesture.emplace<State::ScrollbarDragGesture>(State::ScrollbarDragGesture{point.y, info->offsetDip});
                    host.CaptureMouse(this);
                    if (! lifetime.expired() && GetHost() == &host)
                        RequestInvalidate();
                    return true;
                }
                const auto step = ComputeScrollbarPageStepDip(track, ScrollbarOrientation::Vertical, info->viewportHeightDip, info->contentHeightDip);
                return SetScrollOffsetDip(info->offsetDip + (point.y < thumb.top ? -step : step));
            }
        }
        if (! ModifiersContainCtrl(modifiers) && ! ModifiersContainShift(modifiers) && ! ModifiersContainAlt(modifiers))
            if (const auto document = GetAcknowledgedSemanticDocument(host))
                for (std::size_t index = 0u; index < document->Elements().size(); ++index)
                    if (document->Elements()[index].role == RichText::SemanticRole::Disclosure)
                        if (const auto bounds = GetSemanticElementBounds(host, index);
                            bounds && point.x >= bounds->left && point.x <= bounds->right && point.y >= bounds->top && point.y <= bounds->bottom)
                            return SetSemanticDisclosure(host, document, index, ! document->Elements()[index].disclosureExpanded);

        const auto* tableGeometry    = Editable() ? _state->layout.SemanticGeometry() : nullptr;
        const auto previousTableSite = ! tableGeometry       ? RichText::MarkdownNoNode
                                       : GetTableCellRange() ? tableGeometry->SourceSiteForSyntaxNode(_state->tableSelection->anchorNode)
                                                             : tableGeometry->SiteForSource(GetSelection().caret, _state->sourceCaretSite);
        const auto source            = HitSource(host, point);
        if (ModifiersContainCtrl(modifiers) && ! ModifiersContainShift(modifiers))
            if (const auto document = GetAcknowledgedSemanticDocument(host))
            {
                for (const auto& navigation : document->Navigation())
                    if (const auto bounds = GetSemanticElementBounds(host, navigation.element);
                        bounds && point.x >= bounds->left && point.x <= bounds->right && point.y >= bounds->top && point.y <= bounds->bottom)
                        return NavigateSemanticElement(host, document, navigation.element);
                for (size_t element = 0u; element < document->Elements().size(); ++element)
                    if (document->Elements()[element].role == RichText::SemanticRole::Link)
                        if (const auto bounds = GetSemanticElementBounds(host, element);
                            bounds && point.x >= bounds->left && point.x <= bounds->right && point.y >= bounds->top && point.y <= bounds->bottom)
                            return NavigateSemanticElement(host, document, element);
                if (_state->onImageActivated)
                    for (size_t element = 0u; element < document->Elements().size(); ++element)
                        if (document->Elements()[element].role == RichText::SemanticRole::Image)
                            if (const auto bounds = GetSemanticElementBounds(host, element);
                                bounds && point.x >= bounds->left && point.x <= bounds->right && point.y >= bounds->top && point.y <= bounds->bottom)
                                return ActivateSemanticImage(host, document, element);
            }
        std::shared_ptr<const RichText::MarkdownCommandPlan> taskPlan;
        D2D1_RECT_F taskRect{};
        if ((Editable() || (IsEnabled() && _state->taskTogglePolicy == RichTextTaskTogglePolicy::AlwaysInteractive)) && ! ModifiersContainShift(modifiers))
            if (const auto* semantic = _state->layout.SemanticGeometry())
            {
                const auto& document = semantic->Document();
                const auto viewport  = TextViewport();
                for (std::size_t i = 0u; i < document.Elements().size(); ++i)
                {
                    const auto& element = document.Elements()[i];
                    if (element.role != RichText::SemanticRole::Task)
                        continue;
                    std::optional<D2D1_RECT_F> bounds;
                    if (FAILED(semantic->TryElementBounds(i, bounds)))
                        return false;
                    if (! bounds)
                        continue;
                    bounds->left += viewport.left + HorizontalTranslation();
                    bounds->right += viewport.left + HorizontalTranslation();
                    bounds->top += viewport.top - _state->scrollDip;
                    bounds->bottom += viewport.top - _state->scrollDip;
                    if (point.x < bounds->left || point.x > bounds->right || point.y < bounds->top || point.y > bounds->bottom)
                        continue;
                    RichText::MarkdownCommandRequest request;
                    request.command = RichText::MarkdownCommand::ToggleTask;
                    std::optional<RichText::MarkdownCommandPlan> planned;
                    if (RichText::TryBuildMarkdownCommand(Snapshot(), Revision(), document.Syntax(), RichText::Selection{source, source}, request, planned) ==
                        RichText::SourceResult::Success)
                        taskPlan = std::make_shared<const RichText::MarkdownCommandPlan>(std::move(planned.value()));
                    taskRect = *bounds;
                    break;
                }
            }
        const auto selection = GetSelection();
        if (_state->onSourceDragRequested && Editable() && ! taskPlan && ! ModifiersContainShift(modifiers) && ! ModifiersContainCtrl(modifiers) &&
            ! ModifiersContainAlt(modifiers) && selection.Start() < source && source < selection.End())
        {
            _state->pointerGesture.emplace<State::SourceMovePressGesture>(
                State::SourceMovePressGesture{point, selection, Revision(), _state->document._selectionEpoch, _state->bindingRevision});
            host.CaptureMouse(this);
            return true;
        }
        const auto cell        = tableGeometry ? tableGeometry->TableCellAtSite(_state->sourceCaretSite) : std::nullopt;
        const auto anchor      = tableGeometry ? tableGeometry->TableCellAtSite(previousTableSite) : std::nullopt;
        const bool extendTable = ModifiersContainShift(modifiers) && cell && anchor && cell->table == anchor->table;
        const auto tableAnchor = extendTable ? anchor : cell;
        _state->pointerGesture.emplace<State::SelectionDragGesture>(
            State::SelectionDragGesture{std::move(taskPlan), taskRect, tableAnchor ? tableAnchor->syntaxNode : RichText::MarkdownNoNode, Revision()});
        if (extendTable)
        {
            host.CaptureMouse(this);
            if (lifetime.expired() || GetHost() != &host || SelectTableCellRange(host, previousTableSite, _state->sourceCaretSite, false))
                return true;
        }
        ClearTableCellRange();
        bool revealCaret = true;
        if (! ModifiersContainShift(modifiers))
        {
            const auto viewport  = TextViewport();
            const float vpHeight = std::max(0.0f, viewport.bottom - viewport.top);
            RichText::CaretGeometry caret{};
            if (vpHeight > 0.0f &&
                SUCCEEDED(
                    _state->layout.TrySourceCaret(source, _state->sourceCaretSite, _state->CaretAffinityAt(source, _state->document._selectionEpoch), caret)) &&
                caret.height > vpHeight * 0.45f && caret.y < _state->scrollDip + vpHeight && caret.y + caret.height > _state->scrollDip)
                revealCaret = false;
            else if (const auto document = GetAcknowledgedSemanticDocument(host))
            {
                // Native diagrams, images, and display equations report line-height
                // carets anchored at their top/bottom edge. Clicking inside a visible
                // object must not yank the viewport to an off-screen edge.
                for (std::size_t i = 0u; i < document->Elements().size(); ++i)
                {
                    const auto role = document->Elements()[i].role;
                    if (role != RichText::SemanticRole::Diagram && role != RichText::SemanticRole::Image && role != RichText::SemanticRole::Math)
                        continue;
                    if (const auto bounds = GetSemanticElementBounds(host, i);
                        bounds && point.x >= bounds->left && point.x < bounds->right && point.y >= bounds->top && point.y < bounds->bottom)
                    {
                        revealCaret = false;
                        break;
                    }
                }
            }
        }
        _state->document.SetSelection({ModifiersContainShift(modifiers) ? GetSelection().anchor : source, source});
        host.CaptureMouse(this);
        if (! lifetime.expired() && GetHost() == &host)
            SelectionChanged(true, false, true, revealCaret);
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
WindowHostCursorKind RichTextEditor::ResolveCursorKind(ControlHost&, D2D1_POINT_2F point) const noexcept
{
    const auto viewport = TextViewport();
    return IsEnabled() && IsVisible() && point.x >= viewport.left && point.x < viewport.right && point.y >= viewport.top && point.y < viewport.bottom
               ? WindowHostCursorKind::IBeam
               : WindowHostCursorKind::Default;
}

bool RichTextEditor::OnMouseMiddleDown(ControlHost& host, D2D1_POINT_2F point, UINT) noexcept
{
    const Failure::Scope entryFailureScope;
    {
        const auto lifetime = GetLifetimeToken();
        StopWheelScrollMotion(host);
        if (lifetime.expired() || GetHost() != &host)
            return true;
    }
    if (_state->IsMiddleAutoScrolling())
    {
        _state->CancelPointerGesture();
        host.ReleaseMouseCapture();
        return true;
    }
    // An existing pointer gesture owns capture until it completes or cancels.
    // Do not overlay autoscroll on that gesture or steal another control's capture.
    if (! std::holds_alternative<std::monostate>(_state->pointerGesture) || host.GetCapturedControl())
        return false;
    const auto info     = GetScrollInfo();
    const auto viewport = TextViewport();
    if (! IsEnabled() || ! IsVisible() || ! info || info->contentHeightDip <= info->viewportHeightDip || point.x < viewport.left || point.x >= viewport.right ||
        point.y < viewport.top || point.y >= viewport.bottom)
        return false;
    const auto lifetime = GetLifetimeToken();
    host.SetFocusControl(this);
    if (lifetime.expired() || GetHost() != &host || host.GetFocusControl() != this || ! IsEnabled() || ! IsVisible())
        return true;
    const auto currentInfo = GetScrollInfo();
    if (! currentInfo || currentInfo->contentHeightDip <= currentInfo->viewportHeightDip || ! std::holds_alternative<std::monostate>(_state->pointerGesture) ||
        host.GetCapturedControl())
        return false;
    _state->pointerGesture.emplace<State::MiddleAutoScrollGesture>(State::MiddleAutoScrollGesture{point, point, std::nullopt});
    host.CaptureMouse(this);
    return true;
}

bool RichTextEditor::OnMouseTripleClick(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT) noexcept
{
    const Failure::Scope entryFailureScope;
    try
    {
        {
            const auto lifetime = GetLifetimeToken();
            StopWheelScrollMotion(host);
            if (lifetime.expired() || GetHost() != &host)
                return true;
        }
        if (! IsEnabled() || rightButton || ! LayoutIsCurrent(host))
            return false;
        const auto& projection = _state->layout;
        const size_t caret     = projection.ToDisplay(HitSource(host, point));
        size_t first = caret, last = caret;
        if (const auto* geometry = projection.SemanticGeometry())
        {
            bool found = false;
            for (const auto& paragraph : geometry->Document().Paragraphs())
                if (paragraph.display.first <= caret &&
                    (caret < paragraph.display.last || (caret == paragraph.display.last && caret == projection.DisplayLength())))
                {
                    first = paragraph.display.first;
                    last  = paragraph.display.last;
                    found = true;
                    break;
                }
            if (! found)
                return false;
        }
        else
        {
            while (first > 0u && projection.DisplayUnit(first - 1u) != L'\r' && projection.DisplayUnit(first - 1u) != L'\n')
                --first;
            while (last < projection.DisplayLength() && projection.DisplayUnit(last) != L'\r' && projection.DisplayUnit(last) != L'\n')
                ++last;
        }
        _state->CancelPointerGesture();
        SetSelection({projection.ToSource(first), projection.ToSource(last, true)});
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

bool RichTextEditor::OnMouseDoubleClick(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT) noexcept
{
    const Failure::Scope entryFailureScope;
    try
    {
        {
            const auto lifetime = GetLifetimeToken();
            StopWheelScrollMotion(host);
            if (lifetime.expired() || GetHost() != &host)
                return true;
        }
        if (! IsEnabled() || rightButton || ! LayoutIsCurrent(host))
            return false;
        const auto source      = HitSource(host, point);
        const auto& projection = _state->layout;
        if (const auto* geometry = projection.SemanticGeometry(); geometry && geometry->IsEmptySourceSite(source, _state->sourceCaretSite))
        {
            // This line/cell has a source insertion site but no owned word.
            // Display-only lookup would select a neighboring paragraph or cell.
            // Keep the clicked affinity even when several cells share one ACP.
            _state->CancelPointerGesture();
            _state->document.SetSelection({source, source});
            SelectionChanged();
            return true;
        }
        size_t caret = projection.ToDisplay(source);
        std::optional<size_t> anchor;
        // The word under the hit, read in place (semantic) or through a window around it (v0); never a flattened display.
        if (const auto display = projection.ContiguousDisplayText())
            SelectSingleLineWordAt(*display, caret, caret, anchor);
        else
            RichText::Detail::WindowedSelectWordAt(
                projection.DisplayLength(), caret, caret, anchor, [&projection](size_t index) { return projection.DisplayUnit(index); });
        _state->CancelPointerGesture();
        SetSelection({projection.ToSource(anchor.value_or(caret)), projection.ToSource(caret, true)});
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
std::optional<RichText::MarkdownRange> RichTextEditor::HoveredLinkDisplayRange(ControlHost& host, D2D1_POINT_2F point) const
{
    if (! std::isfinite(point.x) || ! std::isfinite(point.y) || ! LayoutIsCurrent(host))
        return std::nullopt;
    const auto* geometry = _state->layout.SemanticGeometry();
    if (! geometry)
        return std::nullopt;
    const auto viewport = TextViewport();
    if (point.x < viewport.left || point.x >= viewport.right || point.y < viewport.top || point.y >= viewport.bottom)
        return std::nullopt;
    const auto x = point.x - viewport.left - HorizontalTranslation(), y = point.y - viewport.top + _state->scrollDip;
    RichText::Hit hit{};
    if (FAILED(geometry->TryHitTest(x, y, hit)))
        return std::nullopt;
    if (! hit.inside)
        return std::nullopt;
    const auto display = hit.trailing && hit.position > 0u ? hit.position - 1u : hit.position;
    // The prepared hover index answers with a binary search; no element is scanned.
    const auto element = geometry->HoverLinkElement(display);
    return element ? std::optional(geometry->Document().Elements()[*element].display) : std::nullopt;
}
std::wstring_view RichTextEditor::HoveredTitle(ControlHost& host, D2D1_POINT_2F point, UINT modifiers) const
{
    ++Detail::Work().rich.hoveredTitleCalls;
    if (! IsEnabled() || ! IsVisible() || (Editable() && ! ModifiersContainCtrl(modifiers)) || ! std::isfinite(point.x) || ! std::isfinite(point.y) ||
        ! LayoutIsCurrent(host))
        return {};
    const auto* geometry = _state->layout.SemanticGeometry();
    if (! geometry)
        return {};
    const auto viewport = TextViewport();
    if (point.x < viewport.left || point.x >= viewport.right || point.y < viewport.top || point.y >= viewport.bottom)
        return {};
    RichText::Hit hit{};
    if (FAILED(geometry->TryHitTest(point.x - viewport.left - HorizontalTranslation(), point.y - viewport.top + _state->scrollDip, hit)))
        return {};
    if (! hit.inside)
        return {};
    const auto display = hit.trailing && hit.position > 0u ? hit.position - 1u : hit.position;
    // The smallest titled span containing the hit, resolved by the prepared hover index without scanning elements.
    const auto element = geometry->HoverTitleElement(display);
    return element ? std::wstring_view(geometry->Document().Elements()[*element].title) : std::wstring_view{};
}
RichTextEditor::HoveredTitleKey RichTextEditor::GetHoveredTitleKey(const ControlHost& host) const noexcept
{
    const auto* geometry = _state->layout.SemanticGeometry();
    const auto viewport  = TextViewport();
    return {geometry ? geometry->Generation() : 0u,
            viewport.left,
            viewport.top,
            viewport.right,
            viewport.bottom,
            HorizontalTranslation(),
            _state->scrollDip,
            geometry != nullptr,
            LayoutIsCurrent(host),
            IsEnabled(),
            IsVisible(),
            Editable()};
}
bool RichTextEditor::CodeInkCoversViewport() const noexcept
{
    const auto viewport = TextViewport();
    return _state->codeInkState.generation == _state->layout.Generation() && _state->codeInkState.top <= _state->scrollDip &&
           _state->codeInkState.bottom >= _state->scrollDip + viewport.bottom - viewport.top;
}
HRESULT RichTextEditor::PrepareCodeInk(const std::shared_ptr<const RichText::SemanticDocument>& document)
{
    auto& state = *_state;
    if (! document || ! state.codeTokenizer)
    {
        state.codeInkState.document.reset();
        state.codeInkState.ranges.clear();
        state.codeInkState.staged.clear();
        state.codeInkState.elements.reset();
        state.codeInkState.complete = false;
        return S_OK;
    }
    if (state.codeInkState.document != document || ! CodeInkCoversViewport())
    {
        const auto viewport = TextViewport();
        const auto margin   = (std::max)(16.0f, viewport.bottom - viewport.top);
        const auto top = (std::max)(0.0f, state.scrollDip - margin), bottom = state.scrollDip + viewport.bottom - viewport.top + margin;
        const auto* geometry = state.layout.SemanticGeometry();
        if (! geometry)
            return S_OK;
        auto visible = std::make_unique<std::vector<size_t>>();
        RETURN_IF_FAILED(geometry->TryVisibleCodeElements(top, bottom, *visible));
        state.codeInkState.elements.swap(visible);
        state.codeInkState.top        = top;
        state.codeInkState.bottom     = bottom;
        state.codeInkState.generation = state.layout.Generation();
        state.codeInkState.document   = document;
        state.codeInkState.staged.clear();
        state.codeInkState.cursor   = 0u;
        state.codeInkState.complete = false;
    }
    if (state.codeInkState.complete)
        return S_OK;
    const auto elements = document->Elements();
    std::size_t work    = 0u;
    while (state.codeInkState.cursor < state.codeInkState.elements->size() && work++ < 256u)
    {
        const auto index    = (*state.codeInkState.elements)[state.codeInkState.cursor];
        const auto& element = elements[index];
        if (element.role != RichText::SemanticRole::Code || element.syntaxNode >= document->Syntax()->Nodes().size())
        {
            ++state.codeInkState.cursor;
            continue;
        }
        const auto& node = document->Syntax()->Nodes()[element.syntaxNode];
        if (node.block.kind != RichText::MarkdownBlockKind::FencedCode && node.block.kind != RichText::MarkdownBlockKind::IndentedCode)
        {
            ++state.codeInkState.cursor;
            continue;
        }
        const RichText::Detail::TextWindow display(document->Map().Display());
        if (element.display.last > display.size() || element.display.first > element.display.last)
        {
            ++state.codeInkState.cursor;
            continue;
        }
        const auto code = display.substr(element.display.first, element.display.last - element.display.first);
        auto language   = document->Syntax()->SliceInBlock(node.block.info);
        while (! language.empty() && (language.front() == L' ' || language.front() == L'\t'))
            language.remove_prefix(1u);
        const auto end = language.find_first_of(L" \t\r\n");
        if (end != language.npos)
            language = language.substr(0u, end);
        const auto callback = state.codeTokenizer;
        const auto lifetime = GetLifetimeToken();
        const auto revision = Revision(), binding = state.bindingRevision;
        const auto* host = GetHost();
        std::vector<RichText::CodeToken> tokens(0u);
        bool accepted = false, allocationFailure = false;
        state.codeInkState.callbackActive = true;
        try
        {
            const Failure::Scope callbackFailureScope;
            accepted = (*callback)(language, code, tokens);
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
        catch (const std::exception&)
        {
            Failure::FailUnexpected();
        }
        if (lifetime.expired())
            return E_ABORT;
        _state->codeInkState.callbackActive = false;
        if (GetHost() != host || Revision() != revision || _state->bindingRevision != binding || _state->codeTokenizer != callback ||
            _state->codeInkState.document != document)
            return S_FALSE;
        if (allocationFailure)
        {
            return E_OUTOFMEMORY;
        }
        const auto boundary = [&](std::size_t offset)
        {
            return offset == 0u || offset == code.size() ||
                   ! (code[offset] >= 0xDC00 && code[offset] <= 0xDFFF && code[offset - 1u] >= 0xD800 && code[offset - 1u] <= 0xDBFF);
        };
        std::size_t previous = 0u;
        bool valid           = accepted && tokens.size() <= RichText::MaximumCodeTokens - _state->codeInkState.staged.size();
        for (const auto& token : tokens)
        {
            if (token.text.first < previous || token.text.first >= token.text.last || token.text.last > code.size() ||
                static_cast<unsigned>(token.role) > static_cast<unsigned>(RichText::CodeTokenRole::Literal) || ! boundary(token.text.first) ||
                ! boundary(token.text.last))
            {
                valid = false;
                break;
            }
            previous = token.text.last;
        }
        if (valid)
        {
            _state->codeInkState.staged.reserve(_state->codeInkState.staged.size() + tokens.size());
            for (const auto& token : tokens)
                _state->codeInkState.staged.push_back(
                    {{element.display.first + token.text.first, element.display.first + token.text.last}, static_cast<RichText::TextInkRole>(token.role)});
        }
        ++_state->codeInkState.cursor;
        return S_FALSE; // One potentially expensive borrowed-input callback per owner turn.
    }
    if (state.codeInkState.cursor < state.codeInkState.elements->size())
        return S_FALSE;
    state.codeInkState.ranges.swap(state.codeInkState.staged);
    state.codeInkState.publishedGeneration = state.layout.Generation();
    state.codeInkState.complete            = true;
    return S_OK;
}
HRESULT RichTextEditor::PrepareSourceGuides(ControlHost& host)
{
    auto& state        = *_state;
    const bool numbers = state.mode == RichText::ViewMode::Source && state.appearance.sourceLineNumbers;
    const bool marks   = state.mode == RichText::ViewMode::Source && state.appearance.sourceWhitespaceMarks;
    if (! numbers && ! marks)
    {
        state.sourceGuides.Clear();
        return S_OK;
    }
    const auto revision = Revision(), generation = state.layout.Generation();
    const auto viewport = TextViewport();
    const auto left = -HorizontalTranslation(), right = left + viewport.right - viewport.left;
    if (state.sourceGuides.Current(revision, generation, numbers, marks) &&
        state.sourceGuides.Covers(state.scrollDip, state.scrollDip + viewport.bottom - viewport.top, left, right))
        return S_OK;
    const auto margin = (std::max)(16.0f, state.sourceGuideOptions.fontSizeDip * 2.5f);
    const auto top = (std::max)(0.0f, state.scrollDip - margin), bottom = state.scrollDip + viewport.bottom - viewport.top + margin;
    std::pair<size_t, size_t> range{};
    RETURN_IF_FAILED(state.layout.TryVisibleSourceRange(top, bottom, range));
    const RichText::Detail::RichSourceGuides::Window window{range.first, range.second, top, bottom, left - 16.0f, right + 16.0f};
    const auto gutterWidth = numbers ? std::min(SourceGutterWidth(), std::max(0.0f, viewport.right - viewport.left - 1.0f)) : 0.0f;
    state.sourceGuides.Begin(Snapshot(), revision, generation, numbers, marks, state.sourceGuideOptions, gutterWidth, window);
    static_cast<void>(host.GetSolidBrush(host.GetTheme().subduedText));
    return state.sourceGuides.Advance(host.GetWriteFactory(), state.layout);
}
bool RichTextEditor::SourceInkCoversViewport() const
{
    const auto viewport = TextViewport();
    std::pair<size_t, size_t> range{};
    return SUCCEEDED(_state->layout.TryVisibleSourceRange(_state->scrollDip, _state->scrollDip + viewport.bottom - viewport.top, range)) &&
           _state->sourceInk.Covers(range.first, range.second);
}
HRESULT RichTextEditor::PrepareSourceInk()
{
    const auto syntax = GetMarkdownSyntax();
    if (! _state->appearance.colorizeMarkdownSource || _state->mode != RichText::ViewMode::Source || ! syntax)
    {
        _state->sourceInk.Clear();
        return S_OK;
    }
    if (_state->sourceInk.Current(syntax) && SourceInkCoversViewport())
        return S_OK;
    const auto viewport = TextViewport();
    const auto margin   = (std::max)(16.0f, _state->sourceGuideOptions.fontSizeDip * 2.5f);
    std::pair<size_t, size_t> range{};
    RETURN_IF_FAILED(
        _state->layout.TryVisibleSourceRange((std::max)(0.0f, _state->scrollDip - margin), _state->scrollDip + viewport.bottom - viewport.top + margin, range));
    bool complete{};
    RETURN_IF_FAILED(_state->sourceInk.TryAdvance(syntax, [this](size_t source, size_t& output) {
        return _state->layout.TryToDisplay(source, output);
    }, complete, RichText::MarkdownRange{range.first, range.second}));
    if (complete)
        _state->sourceInkPublishedRevision = Revision();
    return complete ? S_OK : S_FALSE;
}
std::optional<RichText::MarkdownRange> RichTextEditor::ActiveParagraphDisplayRange() const
{
    const auto caret = _state->layout.ToDisplay(GetSelection().caret);
    if (const auto* geometry = _state->layout.SemanticGeometry())
    {
        for (const auto& paragraph : geometry->Document().Paragraphs())
            if (paragraph.display.first <= caret &&
                (caret < paragraph.display.last || (caret == paragraph.display.last && caret == _state->layout.DisplayLength())))
                return paragraph.display;
        return std::nullopt;
    }
    auto first = caret, last = caret;
    while (first > 0u && _state->layout.DisplayUnit(first - 1u) != L'\r' && _state->layout.DisplayUnit(first - 1u) != L'\n')
        --first;
    while (last < _state->layout.DisplayLength() && _state->layout.DisplayUnit(last) != L'\r' && _state->layout.DisplayUnit(last) != L'\n')
        ++last;
    return RichText::MarkdownRange{first, last};
}
bool RichTextEditor::OnMouseMove(ControlHost& host, D2D1_POINT_2F point, UINT) noexcept
{
    const Failure::Scope entryFailureScope;
    try
    {
        if (auto* autoScroll = std::get_if<State::MiddleAutoScrollGesture>(&_state->pointerGesture))
        {
            if (! std::isfinite(point.x) || ! std::isfinite(point.y))
                return false;
            autoScroll->point = point;
            host.RequestAnimation(*this);
            return true;
        }
        if (const auto* sourceMove = std::get_if<State::SourceMovePressGesture>(&_state->pointerGesture))
        {
            if (Revision() != sourceMove->revision || _state->document._selectionEpoch != sourceMove->selectionEpoch ||
                _state->bindingRevision != sourceMove->binding || GetSelection() != sourceMove->selection || ! Editable())
            {
                _state->CancelPointerGesture();
                host.ReleaseMouseCapture();
                return true;
            }
            const auto origin      = sourceMove->origin;
            const float thresholdX = std::max(1.0f, host.PixelsToDip(static_cast<float>(GetSystemMetrics(SM_CXDRAG))));
            const float thresholdY = std::max(1.0f, host.PixelsToDip(static_cast<float>(GetSystemMetrics(SM_CYDRAG))));
            if (std::abs(point.x - origin.x) < thresholdX && std::abs(point.y - origin.y) < thresholdY)
                return true;
            const auto lifetime       = GetLifetimeToken();
            const auto callback       = _state->onSourceDragRequested;
            const auto selection      = GetSelection();
            const auto selectionEpoch = _state->document._selectionEpoch;
            const auto revision       = Revision();
            const auto snapshot       = Snapshot();
            _state->CancelPointerGesture();
            host.ReleaseMouseCapture();
            if (lifetime.expired() || GetHost() != &host || ! callback || _state->onSourceDragRequested != callback || Revision() != revision ||
                _state->document._selectionEpoch != selectionEpoch || GetSelection() != selection || ! Snapshot().IsSameRevision(snapshot))
                return true;
            const auto move = BeginSourceMove();
            if (! move)
                return true;
            try
            {
                const auto text = snapshot.Slice(selection.Start(), selection.End());
                try
                {
                    const Failure::Scope callbackFailureScope;
                    (*callback)(*move, text);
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
        if (const auto* scrollbarDrag = std::get_if<State::ScrollbarDragGesture>(&_state->pointerGesture))
        {
            const auto info = GetScrollInfo();
            if (! info || ! IsEnabled() || ControlCaptureAccess::GestureOwner(host) != this || ! std::isfinite(point.y))
                return false;
            const auto track   = ScrollbarTrack();
            const float extent = std::max(0.0f, info->contentHeightDip - info->viewportHeightDip);
            const auto thumb =
                ComputeScrollbarThumbHitRect(track, ScrollbarOrientation::Vertical, info->viewportHeightDip, info->contentHeightDip, info->offsetDip, extent);
            const float travel = (track.bottom - track.top) - (thumb.bottom - thumb.top);
            return travel > 0.0f && SetScrollOffsetDip(scrollbarDrag->dragOffset + (point.y - scrollbarDrag->dragY) * extent / travel);
        }
        const auto hover         = IsEnabled() && IsVisible() && _state->linkUnderlinePolicy == RichTextLinkUnderlinePolicy::HoverOrCaret
                                       ? HoveredLinkDisplayRange(host, point)
                                       : std::nullopt;
        const auto hoveredCode   = _state->nativeCodeCopy ? CodeCopyElementAt(host, point) : RichText::MarkdownNoNode;
        const bool clearFeedback = _state->codeCopyFeedback && _state->codeCopyFeedback->element != hoveredCode;
        if (hover != _state->hoveredLink || hoveredCode != _state->hoveredCode || clearFeedback)
        {
            _state->hoveredLink = hover;
            _state->hoveredCode = hoveredCode;
            if (clearFeedback)
                _state->codeCopyFeedback.reset();
            const auto lifetime = GetLifetimeToken();
            RequestInvalidate();
            if (lifetime.expired() || GetHost() != &host)
                return true;
        }
        if (! _state->IsPointerDragActive() || ! IsEnabled())
            return false;
        if (auto* codeCopy = std::get_if<State::CodeCopyPressGesture>(&_state->pointerGesture))
        {
            const auto rect = codeCopy->rect;
            if (point.x < rect.left || point.x > rect.right || point.y < rect.top || point.y > rect.bottom)
                codeCopy->document.reset();
            return true;
        }
        if (auto* selectionDrag = std::get_if<State::SelectionDragGesture>(&_state->pointerGesture); selectionDrag && selectionDrag->taskPressPlan)
        {
            const auto rect = selectionDrag->taskPressRect;
            if (point.x < rect.left || point.x > rect.right || point.y < rect.top || point.y > rect.bottom)
                selectionDrag->taskPressPlan.reset();
            else
                return true;
        }
        const auto viewport = TextViewport();
        if (point.y < viewport.top || point.y > viewport.bottom)
        {
            const auto lifetime = GetLifetimeToken();
            static_cast<void>(SetScrollOffsetDip(_state->scrollDip + (point.y < viewport.top ? -20.0f : 20.0f)));
            if (lifetime.expired() || GetHost() != &host || ! LayoutIsCurrent(host) || ! _state->IsPointerDragActive())
                return true;
        }
        if (! LayoutIsCurrent(host))
            return true;
        const auto source = HitSource(host, point);
        if (const auto* drag = std::get_if<State::SelectionDragGesture>(&_state->pointerGesture);
            drag && drag->revision == Revision() && drag->tableAnchorNode != RichText::MarkdownNoNode)
            if (const auto* geometry = _state->layout.SemanticGeometry())
            {
                const auto anchorSite = geometry->SourceSiteForSyntaxNode(drag->tableAnchorNode);
                if (SelectTableCellRange(host, anchorSite, _state->sourceCaretSite, false) || GetTableCellRange())
                    return true;
            }
        _state->document.SetSelection({GetSelection().anchor, source});
        SelectionChanged();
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
bool RichTextEditor::OnMouseLeave(ControlHost&) noexcept
{
    const Failure::Scope entryFailureScope;
    if (! _state->hoveredLink && _state->hoveredCode == RichText::MarkdownNoNode && ! _state->codeCopyFeedback)
        return false;
    _state->hoveredLink.reset();
    _state->ClearCodeCopyInteraction();
    RequestInvalidate();
    return true;
}
bool RichTextEditor::OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT) noexcept
{
    const Failure::Scope entryFailureScope;
    if (! rightButton && _state->IsScrollbarDragging())
    {
        const auto release = ReleaseUnchangedCaptureOnExit(host, *this);
        _state->CancelPointerGesture();
        RequestInvalidate();
        return true;
    }
    if (rightButton || ! _state->IsPointerDragActive())
        return false;
    if (const auto* sourceMove = std::get_if<State::SourceMovePressGesture>(&_state->pointerGesture))
    {
        const auto lifetime = GetLifetimeToken();
        const bool current  = Revision() == sourceMove->revision && _state->document._selectionEpoch == sourceMove->selectionEpoch &&
                              _state->bindingRevision == sourceMove->binding && GetSelection() == sourceMove->selection && Editable();
        _state->CancelPointerGesture();
        if (! current || ! LayoutIsCurrent(host))
        {
            host.ReleaseMouseCapture();
            return true;
        }
        const auto source = HitSource(host, point);
        _state->document.SetSelection({source, source});
        host.ReleaseMouseCapture();
        if (! lifetime.expired() && GetHost() == &host)
            SelectionChanged();
        return true;
    }
    if (auto* codeCopy = std::get_if<State::CodeCopyPressGesture>(&_state->pointerGesture))
    {
        auto document      = std::move(codeCopy->document);
        const auto element = codeCopy->element;
        const auto rect    = codeCopy->rect;
        _state->CancelPointerGesture();
        const auto lifetime    = GetLifetimeToken();
        const auto interaction = host.GetInteractionRevision();
        const auto revision    = _state->codeCopyRevision;
        host.ReleaseMouseCapture();
        if (! lifetime.expired() && GetHost() == &host && host.GetInteractionRevision() == interaction && document && _state->codeCopyRevision == revision &&
            CodeCopyElementAt(host, point) == element && point.x >= rect.left && point.x <= rect.right && point.y >= rect.top && point.y <= rect.bottom)
            if (const auto current = GetSemanticCodeCopyBounds(host, element);
                current && point.x >= current->left && point.x <= current->right && point.y >= current->top && point.y <= current->bottom)
                static_cast<void>(InvokeSemanticCodeCopy(host, document, element));
        return true; // The callback may retire the control.
    }
    auto* selectionDrag = std::get_if<State::SelectionDragGesture>(&_state->pointerGesture);
    const auto plan     = selectionDrag ? std::exchange(selectionDrag->taskPressPlan, {}) : nullptr;
    const auto rect     = selectionDrag ? selectionDrag->taskPressRect : D2D1_RECT_F{};
    _state->CancelPointerGesture();
    const auto lifetime    = GetLifetimeToken();
    const auto interaction = host.GetInteractionRevision();
    host.ReleaseMouseCapture();
    if (plan && ! lifetime.expired() && GetHost() == &host && host.GetInteractionRevision() == interaction && point.x >= rect.left && point.x <= rect.right &&
        point.y >= rect.top && point.y <= rect.bottom)
        try
        {
            if (! Editable() && IsEnabled() && _state->taskTogglePolicy == RichTextTaskTogglePolicy::AlwaysInteractive && ! _state->sourceEditing &&
                GetMarkdownSyntax() == plan->Syntax() && ! MarkdownCommandInputBlocked(&host, this) && plan->IsApplicable())
            {
                bool changed{};
                if (RichText::TryApplyMarkdownCommand(_state->document, *plan, changed) == RichText::SourceResult::Success)
                {
                    _state->sourceCaretSite = RichText::MarkdownNoNode;
                    Changed(changed);
                    if (! lifetime.expired() && GetHost() == &host)
                        _state->revealCaret = false;
                }
            }
            else
                static_cast<void>(ApplyMarkdownCommand(*plan));
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
        catch (const std::exception&)
        {
            Failure::FailUnexpected();
        }
    if (! lifetime.expired() && GetHost() == &host)
        PublishSelectionChanged();
    return true;
}
bool RichTextEditor::OnMouseWheel(ControlHost& host, D2D1_POINT_2F, float delta, UINT modifiers) noexcept
{
    const Failure::Scope entryFailureScope;
    try
    {
        if (! IsEnabled() || ! std::isfinite(delta))
            return false;
        if (ModifiersContainCtrl(modifiers) && ! ModifiersContainAlt(modifiers))
        {
            const auto detents = std::clamp(delta / static_cast<float>(WHEEL_DELTA), -8.0f, 8.0f);
            SetZoom(std::clamp(GetZoom() * std::pow(1.1f, detents), .25f, 4.0f));
            return true;
        }
        if (! LayoutIsCurrent(host))
            return false;
        if (ModifiersContainShift(modifiers) && ! ModifiersContainAlt(modifiers))
        {
            const auto info = GetHorizontalScrollInfo();
            if (! info)
                return false;
            const float next = std::clamp(info->offsetDip - delta / WHEEL_DELTA * 48.0f, 0.0f, std::max(0.0f, info->contentWidthDip - info->viewportWidthDip));
            return next != info->offsetDip && SetHorizontalScrollOffsetDip(next);
        }
        const auto info = GetScrollInfo();
        if (! info)
            return false;
        // W5.7: a notch scrolls the user's wheel lines of kRichTextWheelLineDip and animates with the scrolling feel's spring;
        // a fraction of a notch moves at once, pixel-exact. At this view's edge a containing scroll panel takes the wheel.
        const size_t pageLines = (std::max<size_t>)(1u, static_cast<size_t>(std::floor((std::max)(0.0f, info->viewportHeightDip) / kRichTextWheelLineDip)));
        const size_t lines     = ResolveWheelScrollLineCount(pageLines);
        if (lines == 0u)
            return false;
        auto& feel = Detail::EnsureScrollFeel(_state->scrollFeel);
        Detail::SyncScrollAxis(feel.vertical,
                               feel.verticalDrawn,
                               static_cast<double>(info->offsetDip),
                               static_cast<double>((std::max)(0.0f, info->contentHeightDip - info->viewportHeightDip)),
                               static_cast<double>(info->viewportHeightDip));
        const uint64_t nowUs = host.GetAnimationTickMs() * 1'000u;
        if (! feel.vertical.Wheel(Detail::WheelScrollDip(delta, lines, static_cast<double>(kRichTextWheelLineDip)),
                                  Detail::IsFractionalWheelDelta(delta),
                                  nowUs,
                                  Detail::ThemeMotionPolicy(host.GetTheme())))
            return false;
        ApplyWheelScrollMotion(host, nowUs);
        return true;
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}
void RichTextEditor::PropagateHost(ControlHost* host) noexcept
{
    if (GetHost() != host)
    {
        _state->preparedCommand.reset();
        _state->images.Cancel();
        RetireSemanticAccessibility();
        ++_state->bindingRevision;
        RetireLayout();
        _state->pendingLeadSurrogate = 0;
        _state->CancelPointerGesture();
    }
    Control::PropagateHost(host);
}
void RichTextEditor::OnBoundsChanged() noexcept
{
    _state->overlaySelectionDirty = true;
    const auto viewport           = TextViewport();
    if (_state->layoutWidth != std::max(1.0f, viewport.right - viewport.left))
    {
        _state->CaptureViewportAnchor(Revision());
        RetireLayout(true);
    }
    else
    {
        RequestContentPreparation(false);
    }
}
void RichTextEditor::OnHostDpiChanged(ControlHost&) noexcept
{
    RetireLayout();
    if (auto* host = GetHost())
        host->InvalidateRichTitleTooltip(this);
}
void RichTextEditor::OnFlowDirectionChanged() noexcept
{
    RetireLayout();
    if (auto* host = GetHost())
        host->InvalidateRichTitleTooltip(this);
}
void RichTextEditor::OnDensityChanged() noexcept
{
    RetireLayout();
    if (auto* host = GetHost())
        host->InvalidateRichTitleTooltip(this);
}
void RichTextEditor::OnEnabledChanged(bool) noexcept
{
    auto* tooltipHost              = GetHost();
    const bool wasMiddleAutoScroll = _state->IsMiddleAutoScrolling();
    const bool wasSelecting        = _state->IsPointerDragActive();
    const auto tooltipLifetime     = GetLifetimeToken();
    if (tooltipHost)
        tooltipHost->InvalidateRichTitleTooltip(this);
    if (tooltipLifetime.expired() || GetHost() != tooltipHost)
        return;
    _state->preparedCommand.reset();
    _state->pendingLeadSurrogate = 0;
    _state->CancelPointerGesture();
    _state->ClearCodeCopyInteraction();
    // A focused editor disabled draws no caret, so its caret holds no deadline; enabled again, it blinks from now.
    if (tooltipHost && HasFocus())
        CaretClockAccess::Restart(*tooltipHost, *this, Editable());
    if (wasMiddleAutoScroll && tooltipHost && ControlCaptureAccess::GestureOwner(*tooltipHost) == this)
        tooltipHost->ReleaseMouseCapture();
    if (! tooltipLifetime.expired() && GetHost() == tooltipHost && wasSelecting)
        PublishSelectionChanged(); // Last: the observer can retire or rebind this editor.
}
void RichTextEditor::OnHidden() noexcept
{
    auto* tooltipHost              = GetHost();
    const bool wasMiddleAutoScroll = _state->IsMiddleAutoScrolling();
    const bool wasSelecting        = _state->IsPointerDragActive();
    const auto tooltipLifetime     = GetLifetimeToken();
    if (tooltipHost)
        tooltipHost->InvalidateRichTitleTooltip(this);
    if (tooltipLifetime.expired() || GetHost() != tooltipHost)
        return;
    _state->images.Cancel();
    RetireLayout();
    _state->pendingLeadSurrogate = 0;
    _state->CancelPointerGesture();
    if (wasMiddleAutoScroll && tooltipHost && ControlCaptureAccess::GestureOwner(*tooltipHost) == this)
        tooltipHost->ReleaseMouseCapture();
    if (! tooltipLifetime.expired() && GetHost() == tooltipHost && wasSelecting)
        PublishSelectionChanged(); // Last: the observer can retire or rebind this editor.
}
void RichTextEditor::OnFocusChanged(ControlHost& host, bool focused)
{
    const Failure::Scope entryFailureScope;
    Control::OnFocusChanged(host, focused);
    if (! focused && _state->IsMiddleAutoScrolling())
    {
        const auto lifetime = GetLifetimeToken();
        _state->CancelPointerGesture();
        if (ControlCaptureAccess::GestureOwner(host) == this)
            host.ReleaseMouseCapture();
        if (lifetime.expired() || GetHost() != &host)
            return;
    }
    ++_state->sourceMoveEpoch;
    _state->CancelPointerGesture();
    if (! focused)
    {
        // Text input reads only the focused control; the copy is rebuilt on demand if focus returns.
        _state->textInputText.reset();
        _state->textInputSource.reset();
        // The caret and middle-button scrolling are the editor's only ticks, and both end with focus.
        CaretClockAccess::Stop(host, *this);
        host.CancelAnimation(*this);
    }
    // Focus can visit a floating tool while the reader has scrolled away
    // from the caret. Keep a pending navigation request, but never invent
    // one on blur or restore. Resynchronize text input and the caret clock.
    SelectionChanged(true, true, true, _state->revealCaret);
}
void RichTextEditor::OnCaptureLost(ControlHost&)
{
    const Failure::Scope entryFailureScope;
    ++_state->sourceMoveEpoch;
    _state->CancelPointerGesture();
    PublishSelectionChanged();
}
} // namespace DxUi
