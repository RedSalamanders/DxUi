#include "DxUi.MarkdownLabels.h"
#include "DxUi.MarkdownSyntaxAccess.h"
#include "DxUi.RichSemanticHtml.h"
#include "DxUi.RichSourceWindow.h"
#include "DxUi.SemanticExtensions.h"
#include "DxUi.TextWindow.h"
#include "Support/WorkCounters.h"
#include <DxUi/Failure.h>
#include <algorithm>
#include <atomic>
#include <map>
#include <optional>
#include <set>

namespace DxUi
{
// DxUi.RetainedCaches.h: the incremental-versus-fresh oracle's fresh scene builds without reuse.
[[nodiscard]] bool IsFreshPreparationForTest() noexcept;
} // namespace DxUi
#if DXUI_ENABLE_DIAGNOSTICS
namespace DxUi::RichText::Detail
{
thread_local unsigned testSemanticMapDefect{};
thread_local unsigned testSemanticMisPairSharedBlock{};
thread_local unsigned testSemanticCopySharedBodies{};
thread_local std::uint64_t testSemanticIndexSearches{};
thread_local std::uint64_t testSemanticBlockRefs{};
} // namespace DxUi::RichText::Detail
#endif
namespace DxUi::RichText::Detail
{
namespace
{
std::atomic<std::uint64_t> pairingChecked{}, pairingFailed{};
std::atomic<SemanticPairingObserver> pairingObserver{};
} // namespace
SemanticPairingTotals ReadSemanticPairingTotals() noexcept
{
    return {pairingChecked.load(), pairingFailed.load()};
}
void RecordSemanticPairingCheck(bool holds) noexcept
{
    pairingChecked.fetch_add(1u);
    if (holds)
        return;
    const auto failed = pairingFailed.fetch_add(1u) + 1u;
    if (const auto observer = pairingObserver.load())
        observer(failed);
}
SemanticPairingObserver SetSemanticPairingObserverForTest(SemanticPairingObserver observer) noexcept
{
    return pairingObserver.exchange(observer);
}
void ForgetSemanticPairingFailuresForTest(std::uint64_t count) noexcept
{
    pairingFailed.fetch_sub(count);
}
} // namespace DxUi::RichText::Detail
namespace DxUi::RichText
{
namespace
{
struct ImagePresentation
{
    unsigned width{}, height{};
    MarkdownAlignment alignment{};
    MarkdownRange caption{};
};
template <class Text> std::optional<ImagePresentation> ParseImagePresentation(const Text& source, std::size_t first, std::size_t last)
{
    if (first >= last || last > source.size() || last - first > 512u || source[first] != L'{' || source[last - 1u] != L'}')
        return std::nullopt;
    ImagePresentation result;
    bool width = false, height = false, align = false, caption = false;
    auto at = first + 1u;
    while (at < last - 1u)
    {
        while (at < last - 1u && source[at] == L' ')
            ++at;
        if (at == last - 1u)
            break;
        const auto nameFirst = at;
        while (at < last - 1u && source[at] >= L'a' && source[at] <= L'z')
            ++at;
        const auto name = source.substr(nameFirst, at - nameFirst);
        if (at == last - 1u || source[at++] != L'=')
            return std::nullopt;
        if (name == L"caption")
        {
            if (caption || at >= last - 1u || source[at++] != L'"')
                return std::nullopt;
            const auto start = at;
            while (at < last - 1u && source[at] != L'"')
            {
                if (source[at] < L' ' || source[at] == 0x7fu || source[at] == L'\\' || source[at] == L'}')
                    return std::nullopt;
                ++at;
            }
            if (at == start || at - start > 256u || at >= last - 1u)
                return std::nullopt;
            result.caption = {start, at++};
            caption        = true;
        }
        else
        {
            const auto start = at;
            while (at < last - 1u && source[at] != L' ')
                ++at;
            const auto value = source.substr(start, at - start);
            if (name == L"align")
            {
                if (align)
                    return std::nullopt;
                if (value == L"left")
                    result.alignment = MarkdownAlignment::Left;
                else if (value == L"center")
                    result.alignment = MarkdownAlignment::Center;
                else if (value == L"right")
                    result.alignment = MarkdownAlignment::Right;
                else
                    return std::nullopt;
                align = true;
            }
            else if (name == L"width" || name == L"height")
            {
                if (value.empty() || value.size() > 4u || (name == L"width" ? width : height))
                    return std::nullopt;
                unsigned size = 0u;
                for (const auto unit : value)
                {
                    if (unit < L'0' || unit > L'9')
                        return std::nullopt;
                    size = size * 10u + static_cast<unsigned>(unit - L'0');
                }
                if (! size || size > 4096u)
                    return std::nullopt;
                if (name == L"width")
                    result.width = size, width = true;
                else
                    result.height = size, height = true;
            }
            else
                return std::nullopt;
        }
        if (at < last - 1u && source[at] != L' ')
            return std::nullopt;
    }
    return width || height || align || caption ? std::optional(result) : std::nullopt;
}
// Well-formed UTF-16 over the whole source, read one root block (one stored piece) at a time: a surrogate pair may span
// two pieces.
bool ValidSourcePieces(const MarkdownSyntax& syntax)
{
    bool lead = false;
    for (const auto& block : syntax.Blocks())
    {
        if (block.source.first == block.source.last)
            continue;
        for (const auto unit : syntax.SliceInBlock(block.source))
        {
            if (lead != IsUtf16TrailSurrogate(unit))
                return false;
            lead = ! lead && IsUtf16LeadSurrogate(unit);
        }
    }
    return ! lead;
}
} // namespace
SourceResult TryVisitSemanticWords(const SemanticDocument& document, MarkdownRange display, SemanticWordVisitor visitor, void* context, std::size_t& output)
{
    Failure::Scope failureScope;
    const Detail::TextWindow text(document.Map().Display());
    if (display.first > display.last || display.last > text.size())
        return SourceResult::InvalidRange;
    if (display.first == display.last)
    {
        output = 0u;
        return SourceResult::Success;
    }
    const auto requested     = display;
    const auto unitAt        = [&](std::size_t index) { return text[index]; };
    display.first            = Detail::PreparedDisplayWordRange(text.size(), display.first, unitAt).first;
    display.last             = Detail::PreparedDisplayWordRange(text.size(), display.last - 1u, unitAt).last;
    const auto tokenBoundary = [](wchar_t ch)
    {
        WORD kind{};
        return ch == L'<' || ch == L'>' || (GetStringTypeW(CT_CTYPE1, &ch, 1, &kind) && (kind & C1_SPACE) != 0u);
    };
    while (display.first > 0u && ! tokenBoundary(text[display.first - 1u]))
        --display.first;
    while (display.last < text.size() && ! tokenBoundary(text[display.last]))
        ++display.last;
    std::vector<MarkdownRange> excluded(0u);
    const auto exclude = [&](MarkdownRange range)
    {
        range.first = (std::max)(range.first, display.first);
        range.last  = (std::min)(range.last, display.last);
        if (range.first < range.last)
            excluded.push_back(range);
    };
    for (const auto& span : document.Map().Spans())
        if (! Detail::IsAuthoredSemanticSpan(span.kind))
            exclude(span.display);
    for (const auto& run : document.Runs())
        if ((run.flags & Code) != 0u)
            exclude({run.start, run.start + run.length});
    for (const auto& element : document.Elements())
    {
        if (element.role == SemanticRole::Code || element.role == SemanticRole::Html || element.role == SemanticRole::Metadata ||
            element.role == SemanticRole::Math || element.role == SemanticRole::Diagram || element.role == SemanticRole::Image)
            exclude(element.display);
        else if (element.role == SemanticRole::Link && element.display.last <= text.size())
        {
            const auto label = text.substr(element.display.first, element.display.last - element.display.first);
            const auto colon = label.find(L':');
            const bool scheme =
                colon != label.npos && colon > 0u && ((label.front() >= L'a' && label.front() <= L'z') || (label.front() >= L'A' && label.front() <= L'Z'));
            if ((label == element.destination && scheme) || (label.starts_with(L"www.") && element.destination.starts_with(L"http")) ||
                (element.destination.starts_with(L"mailto:") && label == std::wstring_view(element.destination).substr(7u)))
                exclude(element.display);
        }
    }
    std::sort(excluded.begin(), excluded.end(), [](auto a, auto b) { return a.first < b.first || (a.first == b.first && a.last < b.last); });
    std::size_t compact = 0u;
    for (const auto range : excluded)
        if (compact && range.first <= excluded[compact - 1u].last)
            excluded[compact - 1u].last = (std::max)(excluded[compact - 1u].last, range.last);
        else
            excluded[compact++] = range;
    excluded.resize(compact);
    const auto spans  = document.Map().Spans();
    std::size_t count = 0u, spanIndex = 0u;
    auto visitSegment = [&](std::size_t first, std::size_t last)
    {
        const auto segment = text.substr(first, last - first);
        for (std::size_t at = 0u; at < segment.size();)
        {
            const auto startsAscii = [&](std::wstring_view prefix)
            {
                if (prefix.size() > segment.size() - at)
                    return false;
                for (std::size_t i = 0u; i < prefix.size(); ++i)
                {
                    const auto ch = segment[at + i];
                    if ((ch >= L'A' && ch <= L'Z' ? ch + (L'a' - L'A') : ch) != prefix[i])
                        return false;
                }
                return true;
            };
            if ((at == 0u || ! IsWordCharacter(ReadCodePointAt(segment, StepToPreviousCodePoint(segment, at)).value)) &&
                (startsAscii(L"http://") || startsAscii(L"https://") || startsAscii(L"www.") || startsAscii(L"mailto:")))
            {
                while (at < segment.size())
                {
                    const auto ch = segment[at];
                    WORD kind{};
                    if ((GetStringTypeW(CT_CTYPE1, &ch, 1, &kind) && (kind & C1_SPACE) != 0u) || ch == L'<' || ch == L'>')
                        break;
                    ++at;
                }
                continue;
            }
            if (! IsWordCharacter(ReadCodePointAt(segment, at).value))
            {
                at = StepToNextTextElement(segment, at);
                continue;
            }
            auto word = Detail::PreparedDisplayWordRange(segment.size(), at, [&](std::size_t index) { return segment[index]; });
            if (word.last <= at)
                break;
            word.first = at;
            while (word.last > word.first)
            {
                const auto ch = segment[word.last - 1u];
                WORD kind{};
                if (! GetStringTypeW(CT_CTYPE1, &ch, 1, &kind) || (kind & C1_SPACE) == 0u)
                    break;
                --word.last;
            }
            const MarkdownRange absolute{first + word.first, first + word.last};
            at = (std::max)(at + 1u, word.last);
            if (absolute.first == absolute.last || absolute.first >= requested.last || absolute.last <= requested.first)
                continue;
            ++count;
            if (! visitor)
                continue;
            while (spanIndex < spans.size() && spans[spanIndex].display.last <= absolute.first)
                ++spanIndex;
            std::vector<MarkdownRange> source(0u);
            for (auto index = spanIndex; index < spans.size() && spans[index].display.first < absolute.last; ++index)
            {
                const auto& span = spans[index];
                const auto begin = (std::max)(absolute.first, span.display.first), end = (std::min)(absolute.last, span.display.last);
                if (begin >= end || span.kind == DisplaySpanKind::Generated)
                    continue;
                source.push_back(span.kind == DisplaySpanKind::Source
                                     ? MarkdownRange{span.source.first + begin - span.display.first, span.source.first + end - span.display.first}
                                     : span.source);
            }
            std::sort(source.begin(), source.end(), [](auto a, auto b) { return a.first < b.first || (a.first == b.first && a.last < b.last); });
            std::size_t size = 0u;
            for (const auto range : source)
                if (size && range.first <= source[size - 1u].last)
                    source[size - 1u].last = (std::max)(source[size - 1u].last, range.last);
                else
                    source[size++] = range;
            source.resize(size);
            if (! visitor(context, text.substr(absolute.first, absolute.last - absolute.first), absolute, source))
                return false;
        }
        return true;
    };
    auto start = display.first;
    for (const auto range : excluded)
    {
        if (! visitSegment(start, range.first))
        {
            output = count;
            return SourceResult::Success;
        }
        start = range.last;
    }
    static_cast<void>(visitSegment(start, display.last));
    output = count;
    return SourceResult::Success;
}
std::size_t VisitSemanticWords(const SemanticDocument& document, MarkdownRange display, SemanticWordVisitor visitor, void* context)
{
    Failure::Scope failureScope;
    std::size_t output{};
    if (TryVisitSemanticWords(document, display, visitor, context, output) != SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
    return output;
}
std::size_t CountWords(const SemanticDocument& document)
{
    return VisitSemanticWords(document, {0u, document.Map().DisplayLength()}, nullptr, nullptr);
}
SemanticDocument::SemanticDocument(std::shared_ptr<const MarkdownSyntax> syntax) : _syntax(std::move(syntax))
{
    static std::atomic<std::uint64_t> nextIdentity{1u};
    _identity = nextIdentity.fetch_add(1u, std::memory_order_relaxed);
}
std::optional<MarkdownRange> SemanticDocument::ResolveHeadingFragment(std::wstring_view fragment) const
{
    const Failure::Scope failureScope;
    if (! fragment.starts_with(L'#'))
        return std::nullopt;
    if (fragment.size() == 1u)
        return MarkdownRange{};
    std::wstring wanted(0u, L' ');
    if (! Detail::DecodeHeadingFragment(fragment, wanted))
        return std::nullopt;
    for (const auto& heading : Headings())
        if (heading.slug == wanted)
            return heading.target;
    return std::nullopt;
}
SourceResult TryBuildHeadingTableOfContents(const SemanticDocument& document, std::wstring& output)
{
    Failure::Scope failureScope;
    std::wstring result(0u, L' ');
    bool capacityExceeded = false;
    const auto push       = [&](wchar_t value)
    {
        if (result.size() == SourceDisplayMap::MaximumDisplayUnits)
        {
            capacityExceeded = true;
            return;
        }
        result.push_back(value);
    };
    constexpr wchar_t digits[] = L"0123456789ABCDEF";
    for (const auto& heading : document.Headings())
    {
        if (capacityExceeded)
            return SourceResult::CapacityExceeded;
        for (unsigned indent = 1u; indent < std::clamp(heading.level, 1u, 6u); ++indent)
        {
            push(L' ');
            push(L' ');
        }
        push(L'-');
        push(L' ');
        push(L'[');
        bool emitted = false;
        for (const auto value : heading.name)
        {
            if (value == L'\ufffc')
                continue;
            if (value == L'\n' || value == L'\r')
            {
                push(L' ');
                emitted = true;
                continue;
            }
            if (value == L'&')
            {
                for (const auto unit : std::wstring_view(L"&amp;"))
                    push(unit);
                emitted = true;
                continue;
            }
            if (std::wstring_view(L"\\`*_{}[]<>()#+-.!|~^$=").find(value) != std::wstring_view::npos)
                push(L'\\');
            push(value);
            emitted = true;
        }
        if (! emitted)
            for (const auto value : heading.slug)
                push(value);
        push(L']');
        push(L'(');
        push(L'#');
        for (const auto byte : EncodeUtf8(heading.slug))
        {
            const auto value = static_cast<unsigned char>(byte);
            if ((value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z') || (value >= '0' && value <= '9') || value == '-' || value == '_')
                push(static_cast<wchar_t>(value));
            else
            {
                push(L'%');
                push(digits[value >> 4u]);
                push(digits[value & 15u]);
            }
        }
        push(L')');
        push(L'\n');
    }
    if (capacityExceeded)
        return SourceResult::CapacityExceeded;
    output.swap(result);
    return SourceResult::Success;
}
std::wstring BuildHeadingTableOfContents(const SemanticDocument& document)
{
    Failure::Scope failureScope;
    std::wstring output(0u, L' ');
    if (TryBuildHeadingTableOfContents(document, output) != SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
    return std::wstring(output);
}
std::optional<MarkdownRange> SemanticDocument::NavigationTarget(std::size_t element) const noexcept
{
    const auto navigation = Navigation();
    const auto found      = std::lower_bound(navigation.begin(), navigation.end(), element, [](const auto& item, auto index) { return item.element < index; });
    return found != navigation.end() && found->element == element ? std::optional(found->target) : std::nullopt;
}
std::optional<std::size_t> SemanticDocument::SourceEditingNode(std::size_t element) const noexcept
{
    if (element >= _projection->elements)
        return std::nullopt;
    const auto node = Elements()[element].syntaxNode;
    if (node == MarkdownNoNode || node >= _syntax->Nodes().size())
        return std::nullopt;
    const auto& value = _syntax->Nodes()[node];
    if (value.firstChild != MarkdownNoNode)
        return std::nullopt;
    switch (value.block.kind)
    {
        case MarkdownBlockKind::FencedCode:
        case MarkdownBlockKind::IndentedCode:
        case MarkdownBlockKind::HtmlBlock:
        case MarkdownBlockKind::FrontMatter:
        case MarkdownBlockKind::SourceEditor: return node;
        case ::DxUi::RichText::MarkdownBlockKind::AtxHeading:
        case ::DxUi::RichText::MarkdownBlockKind::BlankLine:
        case ::DxUi::RichText::MarkdownBlockKind::BlockQuote:
        case ::DxUi::RichText::MarkdownBlockKind::Document:
        case ::DxUi::RichText::MarkdownBlockKind::FootnoteDefinition:
        case ::DxUi::RichText::MarkdownBlockKind::List:
        case ::DxUi::RichText::MarkdownBlockKind::ListItem:
        case ::DxUi::RichText::MarkdownBlockKind::Paragraph:
        case ::DxUi::RichText::MarkdownBlockKind::ReferenceDefinition:
        case ::DxUi::RichText::MarkdownBlockKind::SetextHeading:
        case ::DxUi::RichText::MarkdownBlockKind::Table:
        case ::DxUi::RichText::MarkdownBlockKind::TableCell:
        case ::DxUi::RichText::MarkdownBlockKind::TableRow:
        case ::DxUi::RichText::MarkdownBlockKind::ThematicBreak:
        default: return std::nullopt;
    }
}

std::optional<MarkdownRange> SemanticDocument::SourceEditingRange(std::size_t element) const noexcept
{
    if (element >= _projection->elements)
        return std::nullopt;
    const auto value = Elements()[element];
    if (value.role == SemanticRole::Math || (! value.nativeHtml && (value.role == SemanticRole::Link || value.role == SemanticRole::Image)))
        return value.source;
    const auto node = SourceEditingNode(element);
    return node ? std::optional(_syntax->Nodes()[*node].block.source) : std::nullopt;
}
bool SemanticDocument::IsSourceEditingElement(std::size_t element) const noexcept
{
    const auto range  = SourceEditingRange(element);
    const auto region = _syntax->SourceRegion();
    if (! range || ! region)
        return false;
    if (region->kind == MarkdownSourceRegionKind::Inline)
        return *range == region->source && ((region->inlineKind == MarkdownInlineSourceKind::Math && Elements()[element].role == SemanticRole::Math) ||
                                            (region->inlineKind == MarkdownInlineSourceKind::Link && Elements()[element].role == SemanticRole::Link) ||
                                            (region->inlineKind == MarkdownInlineSourceKind::Image && Elements()[element].role == SemanticRole::Image));
    const auto node = SourceEditingNode(element);
    return node && *node == SourceBlock();
}
// Block-shared storage readers (plan item W7.1): each record is computed from its block's body when read, with the bases the
// two-level index gives for the block (DxUi.SemanticExtensions.h).
namespace Detail
{
namespace
{
constexpr std::size_t kTailHint = static_cast<std::size_t>(-1);
std::size_t Absolute(std::size_t value, std::size_t base) noexcept
{
    return value == MarkdownNoNode ? MarkdownNoNode : value + base;
}
MarkdownRange Shift(MarkdownRange range, std::size_t delta) noexcept
{
    return {range.first + delta, range.last + delta};
}
std::size_t PieceStarts(std::size_t pieces, bool joins) noexcept
{
    return pieces - (pieces && joins ? 1u : 0u);
}
// The pieces of the source format partition a block contributes: its blank gap (stored, or one unformatted run), then its
// own pieces.
std::size_t GapPieces(const SemanticBlockEntry& entry) noexcept
{
    return entry.body->gapRuns.empty() ? (entry.gap ? 1u : 0u) : entry.body->gapRuns.size();
}
std::size_t SourceRunStarts(const SemanticBlockEntry& entry) noexcept
{
    const auto gap = GapPieces(entry);
    return gap - (gap && ! entry.sourceGapStarts ? 1u : 0u) + PieceStarts(entry.body->sourceRuns.size(), entry.sourceRunJoins);
}
std::size_t EntryCount(const SemanticBlockEntry& entry, SemanticBase kind) noexcept
{
    const auto& body = *entry.body;
    switch (kind)
    {
        case BaseDisplay: return body.display.size();
        case BaseElement: return body.elements.size();
        case BaseParagraph: return body.paragraphs.size();
        case BaseHeading: return body.headings.size();
        case BaseDiagnostic: return body.diagnostics.size();
        case BaseNavigation: return body.navigation.size();
        case BaseSpan: return PieceStarts(body.spans.size(), entry.spanJoins);
        case BaseRun: return PieceStarts(body.runs.size(), entry.runJoins);
        case BaseSourceRun: return SourceRunStarts(entry);
        case BaseMaths: return body.maths;
        case BaseImages: return body.images;
        case BaseDiagrams: return body.diagrams;
        case BaseRecords: return body.records;
        case BaseCandidates: return body.candidates;
        case BaseCallouts: return body.callouts;
        case BaseNode:
        case BaseSource:
        case BaseCount:
        default: return 0u;
    }
}
// A located block for the readers (plan item W7.1): its entry and leaf, with each base computed only when a reader asks for
// it. The reader's state (its hint) names the block it read last, so a read in that block, or in the next one, costs neither
// an index search nor a full block reference; the publication itself keeps no reading state (it is read from any thread).
struct LocatedEntry
{
    const SemanticProjectionIndex* index{};
    const SemanticBlockEntry* entry{};
    const SemanticRootEntry* leaf{}; // nullptr for the tail.
    std::size_t root{}, at{};
    std::size_t Base(SemanticBase kind) const noexcept
    {
        if (! leaf)
            return kind == BaseNode ? 0u : static_cast<std::size_t>(entry->base[kind]);
        if (kind == BaseNode)
            return index->topNodes[leaf->block + at];
        return static_cast<std::size_t>(leaf->base[kind]) + entry->base[kind];
    }
    std::size_t Source(std::size_t relative) const noexcept
    {
        return relative + (entry->body->absolute ? 0u : Base(BaseSource));
    }
    std::size_t Node(std::size_t relative) const noexcept
    {
        return relative == MarkdownNoNode ? MarkdownNoNode : relative + (entry->body->absolute ? 0u : Base(BaseNode));
    }
    std::size_t End(SemanticBase kind) const noexcept
    {
        return Base(kind) + EntryCount(*entry, kind);
    }
    std::size_t Hint() const noexcept
    {
        return leaf ? ((root << 8u) | at) + 1u : kTailHint;
    }
};
LocatedEntry EntryAt(const SemanticProjectionIndex& index, std::size_t root, std::size_t at) noexcept
{
    if (root >= index.root.size())
        return {&index, &index.tail, nullptr, index.root.size(), 0u};
    const auto& leaf = index.root[root];
    return {&index, &leaf.leaf->entries[at], &leaf, root, at};
}
// The block holding record `at` of kind: the hint's block, the one after it, or an index search (which sets the hint).
LocatedEntry LocateEntry(const SemanticProjectionIndex& index, SemanticBase kind, std::size_t at, std::size_t& hint) noexcept
{
    const auto& root    = index.root;
    const auto contains = [&](const LocatedEntry& located) noexcept
    {
        const auto base = located.Base(kind);
        return base <= at && at < base + EntryCount(*located.entry, kind);
    };
    if (hint)
    {
        if (hint == kTailHint)
        {
            const auto tail = EntryAt(index, root.size(), 0u);
            if (contains(tail))
                return tail;
        }
        else if (const auto r = (hint - 1u) >> 8u, e = (hint - 1u) & 0xffu; r < root.size() && e < root[r].leaf->entries.size())
        {
            const auto candidate = EntryAt(index, r, e);
            if (contains(candidate))
                return candidate;
            const auto next = e + 1u < root[r].leaf->entries.size() ? EntryAt(index, r, e + 1u) : EntryAt(index, r + 1u, 0u);
            if (contains(next))
            {
                hint = next.Hint();
                return next;
            }
        }
    }
    if (root.empty() || at >= index.tail.base[kind])
    {
        hint = kTailHint;
        return EntryAt(index, root.size(), 0u);
    }
#if DXUI_ENABLE_DIAGNOSTICS
    ++testSemanticIndexSearches;
#endif
    auto leaf        = static_cast<std::size_t>(std::upper_bound(root.begin(), root.end(), at, [&](std::size_t value, const SemanticRootEntry& item) {
        return value < item.base[kind];
    }) - root.begin());
    leaf             = leaf ? leaf - 1u : 0u;
    const auto& list = root[leaf].leaf->entries;
    const auto local = at - root[leaf].base[kind];
    auto entry       = static_cast<std::size_t>(std::upper_bound(list.begin(), list.end(), local, [&](std::size_t value, const SemanticBlockEntry& item) {
        return value < item.base[kind];
    }) - list.begin());
    entry            = entry ? entry - 1u : 0u;
    const auto found = EntryAt(index, leaf, entry);
    hint             = found.Hint();
    return found;
}
// The first top-level element after a block (absolute), or MarkdownNoNode: the later entries of its leaf, the later leaves,
// then the tail.
std::size_t NextTopLevelAfter(const LocatedEntry& located) noexcept
{
    const auto& index = *located.index;
    if (! located.leaf)
        return MarkdownNoNode;
    for (auto r = located.root, e = located.at + 1u; r < index.root.size(); ++r, e = 0u)
        for (const auto& entries = index.root[r].leaf->entries; e < entries.size(); ++e)
            if (entries[e].body->topElement != MarkdownNoNode)
                return EntryAt(index, r, e).Base(BaseElement) + entries[e].body->topElement;
    if (index.tail.body->topElement != MarkdownNoNode)
        return index.tail.base[BaseElement] + index.tail.body->topElement;
    return MarkdownNoNode;
}
} // namespace
SemanticBlockRef MakeBlockRef(const SemanticProjectionIndex& index, std::size_t root, std::size_t entry) noexcept
{
#if DXUI_ENABLE_DIAGNOSTICS
    ++testSemanticBlockRefs;
#endif
    SemanticBlockRef ref;
    if (root >= index.root.size())
    {
        ref.entry = &index.tail;
        for (unsigned kind = 0u; kind < BaseCount; ++kind)
            ref.base[kind] = index.tail.base[kind];
        ref.root           = index.root.size();
        ref.block          = index.blocks;
        ref.base[BaseNode] = 0u;
        return ref;
    }
    const auto& at = index.root[root];
    ref.entry      = &at.leaf->entries[entry];
    for (unsigned kind = 0u; kind < BaseCount; ++kind)
        ref.base[kind] = static_cast<std::size_t>(at.base[kind]) + ref.entry->base[kind];
    ref.root           = root;
    ref.index          = entry;
    ref.block          = at.block + entry;
    ref.base[BaseNode] = index.topNodes[ref.block];
    return ref;
}
SemanticBlockRef SemanticProjectionIndex::AtBlock(std::size_t block) const noexcept
{
    if (block >= blocks)
        return MakeBlockRef(*this, root.size(), 0u);
#if DXUI_ENABLE_DIAGNOSTICS
    ++testSemanticIndexSearches;
#endif
    const auto found = std::upper_bound(root.begin(), root.end(), block, [](std::size_t value, const SemanticRootEntry& item) { return value < item.block; });
    const auto at    = static_cast<std::size_t>(found - root.begin()) - 1u;
    return MakeBlockRef(*this, at, block - root[at].block);
}
SemanticBlockRef SemanticProjectionIndex::Next(const SemanticBlockRef& at) const noexcept
{
    if (at.root >= root.size())
        return {};
    if (at.index + 1u < root[at.root].leaf->entries.size())
        return MakeBlockRef(*this, at.root, at.index + 1u);
    return MakeBlockRef(*this, at.root + 1u, 0u);
}
SemanticBlockRef SemanticProjectionIndex::Previous(const SemanticBlockRef& at) const noexcept
{
    if (at.root >= root.size())
        return root.empty() ? SemanticBlockRef{} : MakeBlockRef(*this, root.size() - 1u, root.back().leaf->entries.size() - 1u);
    if (at.index)
        return MakeBlockRef(*this, at.root, at.index - 1u);
    if (! at.root)
        return {};
    return MakeBlockRef(*this, at.root - 1u, root[at.root - 1u].leaf->entries.size() - 1u);
}
std::size_t SemanticProjectionIndex::End(const SemanticBlockRef& at, SemanticBase kind) const noexcept
{
    return at.base[kind] + EntryCount(*at.entry, kind);
}
SemanticBlockRef SemanticProjectionIndex::Find(SemanticBase kind, std::size_t index, std::size_t& hint) const noexcept
{
    const auto located = LocateEntry(*this, kind, index, hint);
    return MakeBlockRef(*this, located.root, located.at);
}
std::size_t SemanticProjectionIndex::NextTopLevel(const SemanticBlockRef& at) const noexcept
{
    for (auto next = Next(at); next.entry; next = Next(next))
        if (next.entry->body->topElement != MarkdownNoNode)
            return next.base[BaseElement] + next.entry->body->topElement;
    return MarkdownNoNode;
}
const SemanticBlockBody* SemanticProjectionIndex::Body(std::size_t block) const noexcept
{
    return AtBlock(block).entry->body.get();
}
const SemanticSlugs* SemanticProjectionIndex::Slugs(std::size_t block) const noexcept
{
    return AtBlock(block).entry->slugs.get();
}
namespace
{
SemanticBlockCut ReadCut(const void* owner, std::size_t block, std::size_t&) noexcept
{
    const auto& index = *static_cast<const SemanticProjectionIndex*>(owner);
    const auto ref    = index.AtBlock(block);
    SemanticBlockCut cut;
    if (block < index.blocks)
    {
        cut.node   = ref.base[BaseNode];
        cut.source = {ref.base[BaseSource], ref.base[BaseSource] + ref.entry->body->sourceLength};
        cut.kind   = ref.entry->body->kind;
    }
    else
        cut.source = {index.sourceLength, index.sourceLength};
    cut.display     = ref.base[BaseDisplay];
    cut.element     = ref.base[BaseElement];
    cut.paragraph   = ref.base[BaseParagraph];
    cut.heading     = ref.base[BaseHeading];
    cut.maths       = ref.base[BaseMaths];
    cut.images      = ref.base[BaseImages];
    cut.diagrams    = ref.base[BaseDiagrams];
    cut.diagnostics = ref.base[BaseDiagnostic];
    cut.records     = ref.base[BaseRecords];
    cut.candidates  = ref.base[BaseCandidates];
    cut.callouts    = ref.base[BaseCallouts];
    cut.reusedFrom  = block < index.blocks ? index.ReusedFrom(block) : MarkdownNoNode;
    cut.htmlPending = ref.entry->htmlPending;
    return cut;
}
constexpr RecordReader<SemanticBlockCut> kCutReader{&ReadCut};
} // namespace
RecordSequence<SemanticBlockCut> SemanticProjectionIndex::Blocks() const noexcept
{
    return RecordSequence<SemanticBlockCut>(this, blocks + 1u, &kCutReader);
}
namespace
{
template <class Ref> std::wstring_view ResolveText(const SemanticProjectionIndex& index, const Ref& ref, const SemanticTextRef& text) noexcept
{
    const auto& body = *ref.entry->body;
    switch (text.kind)
    {
        case SemanticTextRef::Kind::Display: return std::wstring_view(body.display).substr(text.first, text.last - text.first);
        case SemanticTextRef::Kind::Source: return index.syntax->SliceInBlock({ref.Source(text.first), ref.Source(text.last)});
        case SemanticTextRef::Kind::Owned: return std::wstring_view(body.strings).substr(text.first, text.last - text.first);
        case SemanticTextRef::Kind::Empty:
        default: return {};
    }
}
SemanticElement DocumentElement(const SemanticProjectionIndex& index) noexcept
{
    const auto& data = index.document;
    SemanticElement element;
    element.role               = data.role;
    element.source             = data.source;
    element.display            = {0u, index.displayLength};
    element.taskMarker         = data.taskMarker;
    element.parent             = data.parent;
    element.firstChild         = MarkdownNoNode;
    element.nextSibling        = data.nextSibling;
    element.blockIdentity      = data.blockIdentity;
    element.syntaxNode         = data.syntaxNode;
    element.heading            = data.heading;
    element.task               = data.task;
    element.alignment          = data.alignment;
    element.tableHeader        = data.tableHeader;
    element.nativeHtml         = data.nativeHtml;
    element.wiki               = data.wiki;
    element.disclosureExpanded = data.disclosureExpanded;
    element.calloutTone        = data.calloutTone;
    element.rows               = data.rows;
    element.columns            = data.columns;
    element.imageWidth         = data.imageWidth;
    element.imageHeight        = data.imageHeight;
    if (! index.root.empty())
    {
        const auto first = EntryAt(index, 0u, 0u);
        element.firstChild =
            first.entry->body->topElement != MarkdownNoNode ? first.Base(BaseElement) + first.entry->body->topElement : NextTopLevelAfter(first);
    }
    else if (index.tail.body->topElement != MarkdownNoNode)
        element.firstChild = index.tail.base[BaseElement] + index.tail.body->topElement;
    return element;
}
SemanticElement ElementAt(const SemanticProjectionIndex& index, const LocatedEntry& ref, std::size_t local) noexcept
{
    const auto& data       = ref.entry->body->elements[local];
    const auto elementBase = ref.Base(BaseElement);
    SemanticElement element;
    element.role       = data.role;
    element.source     = {ref.Source(data.source.first), ref.Source(data.source.last)};
    element.display    = Shift(data.display, ref.Base(BaseDisplay));
    element.taskMarker = data.role == SemanticRole::Task ? MarkdownRange{ref.Source(data.taskMarker.first), ref.Source(data.taskMarker.last)} : data.taskMarker;
    element.parent     = data.parent == SemanticElementRecord::kDocumentParent ? 0u : Absolute(data.parent, elementBase);
    element.firstChild = Absolute(data.firstChild, elementBase);
    element.nextSibling        = data.nextSibling == SemanticElementRecord::kNextTopLevel ? NextTopLevelAfter(ref) : Absolute(data.nextSibling, elementBase);
    element.blockIdentity      = data.blockIdentity;
    element.syntaxNode         = ref.Node(data.syntaxNode);
    element.heading            = data.heading;
    element.task               = data.task;
    element.alignment          = data.alignment;
    element.tableHeader        = data.tableHeader;
    element.nativeHtml         = data.nativeHtml;
    element.wiki               = data.wiki;
    element.disclosureExpanded = data.disclosureExpanded;
    element.calloutTone        = data.calloutTone;
    element.rows               = data.rows;
    element.columns            = data.columns;
    element.imageWidth         = data.imageWidth;
    element.imageHeight        = data.imageHeight;
    element.name               = ResolveText(index, ref, data.name);
    element.destination        = ResolveText(index, ref, data.destination);
    element.title              = ResolveText(index, ref, data.title);
    return element;
}
SemanticElement ReadElement(const void* owner, std::size_t at, std::size_t& hint) noexcept
{
    const auto& index = *static_cast<const SemanticProjectionIndex*>(owner);
    if (! at)
        return DocumentElement(index);
    const auto ref = LocateEntry(index, BaseElement, at, hint);
    return ElementAt(index, ref, at - ref.Base(BaseElement));
}
SemanticParagraph ReadParagraph(const void* owner, std::size_t at, std::size_t& hint) noexcept
{
    const auto& index  = *static_cast<const SemanticProjectionIndex*>(owner);
    const auto ref     = LocateEntry(index, BaseParagraph, at, hint);
    auto paragraph     = ref.entry->body->paragraphs[at - ref.Base(BaseParagraph)];
    const auto display = ref.Base(BaseDisplay), element = ref.Base(BaseElement);
    paragraph.display = Shift(paragraph.display, display);
    paragraph.element += element;
    paragraph.syntaxNode = ref.Node(paragraph.syntaxNode);
    paragraph.table      = Absolute(paragraph.table, element);
    if (paragraph.markerEnd)
        paragraph.markerEnd += display;
    paragraph.markerOwner    = ref.Node(paragraph.markerOwner);
    paragraph.emptyInsertion = paragraph.emptyInsertion == MarkdownNoNode ? MarkdownNoNode : ref.Source(paragraph.emptyInsertion);
    return paragraph;
}
SemanticHeading ReadHeading(const void* owner, std::size_t at, std::size_t& hint) noexcept
{
    const auto& index = *static_cast<const SemanticProjectionIndex*>(owner);
    const auto ref    = LocateEntry(index, BaseHeading, at, hint);
    const auto local  = at - ref.Base(BaseHeading);
    const auto& data  = ref.entry->body->headings[local];
    SemanticHeading heading;
    heading.element = data.element + ref.Base(BaseElement);
    heading.level   = data.level;
    heading.source  = {ref.Source(data.source.first), ref.Source(data.source.last)};
    heading.target  = {ref.Source(data.target.first), ref.Source(data.target.last)};
    heading.name    = ResolveText(index, ref, data.name);
    heading.slug    = ref.entry->slugs->Slug(local);
    return heading;
}
SemanticNavigation ReadNavigation(const void* owner, std::size_t at, std::size_t& hint) noexcept
{
    const auto& index = *static_cast<const SemanticProjectionIndex*>(owner);
    const auto ref    = LocateEntry(index, BaseNavigation, at, hint);
    auto item         = ref.entry->body->navigation[at - ref.Base(BaseNavigation)];
    item.element += ref.Base(BaseElement);
    item.target = {ref.Source(item.target.first), ref.Source(item.target.last)};
    return item;
}
SemanticDiagnostic ReadDiagnostic(const void* owner, std::size_t at, std::size_t& hint) noexcept
{
    const auto& index = *static_cast<const SemanticProjectionIndex*>(owner);
    const auto ref    = LocateEntry(index, BaseDiagnostic, at, hint);
    auto item         = ref.entry->body->diagnostics[at - ref.Base(BaseDiagnostic)];
    item.element += ref.Base(BaseElement);
    item.source = {ref.Source(item.source.first), ref.Source(item.source.last)};
    return item;
}
// The piece where merged record `at` of a partition starts (spans or runs), given the record's base in its block.
std::size_t StartPieceIndex(std::size_t base, bool joins, std::size_t at) noexcept
{
    return at - base + (joins ? 1u : 0u);
}
std::size_t RunStart(const SemanticProjectionIndex& index, std::size_t at, std::size_t& hint) noexcept
{
    const auto ref = LocateEntry(index, BaseRun, at, hint);
    return ref.entry->body->runs[StartPieceIndex(ref.Base(BaseRun), ref.entry->runJoins, at)].start + ref.Base(BaseDisplay);
}
StyleRun ReadRun(const void* owner, std::size_t at, std::size_t& hint) noexcept
{
    const auto& index  = *static_cast<const SemanticProjectionIndex*>(owner);
    const auto ref     = LocateEntry(index, BaseRun, at, hint);
    const auto& runs   = ref.entry->body->runs;
    const auto local   = StartPieceIndex(ref.Base(BaseRun), ref.entry->runJoins, at);
    const auto display = ref.Base(BaseDisplay);
    const auto& piece  = runs[local];
    StyleRun run{piece.start + display, 0u, piece.flags, piece.heading};
    std::size_t end{};
    if (local + 1u < runs.size())
        end = runs[local + 1u].start + display;
    else if (at + 1u < index.runs)
    {
        auto next = hint;
        end       = RunStart(index, at + 1u, next);
    }
    else
        end = index.displayLength;
    run.length = end - run.start;
    return run;
}
std::size_t SpanStart(const SemanticProjectionIndex& index, std::size_t at, std::size_t& hint) noexcept
{
    const auto ref = LocateEntry(index, BaseSpan, at, hint);
    return ref.entry->body->spans[StartPieceIndex(ref.Base(BaseSpan), ref.entry->spanJoins, at)].display.first + ref.Base(BaseDisplay);
}
DisplaySpan ReadSpanAt(const SemanticProjectionIndex& index, std::size_t at, std::size_t& hint) noexcept
{
    const auto ref     = LocateEntry(index, BaseSpan, at, hint);
    const auto& spans  = ref.entry->body->spans;
    const auto local   = StartPieceIndex(ref.Base(BaseSpan), ref.entry->spanJoins, at);
    const auto display = ref.Base(BaseDisplay);
    const auto& piece  = spans[local];
    DisplaySpan span{{ref.Source(piece.source.first), ref.Source(piece.source.last)}, Shift(piece.display, display), piece.kind, piece.primary};
    if (local + 1u < spans.size())
        span.display.last = spans[local + 1u].display.first + display;
    else if (at + 1u < index.spans)
    {
        auto next         = hint;
        span.display.last = SpanStart(index, at + 1u, next);
    }
    else
        span.display.last = index.displayLength;
    if (span.kind == DisplaySpanKind::Source)
        span.source.last = span.source.first + (span.display.last - span.display.first);
    return span;
}
DisplaySpan ReadSpan(const void* owner, std::size_t at, std::size_t& hint) noexcept
{
    return ReadSpanAt(*static_cast<const SemanticProjectionIndex*>(owner), at, hint);
}
// Source format runs: the s-th run starting in a block's gap or own pieces.
StyleRun SourcePiece(const LocatedEntry& ref, std::size_t local) noexcept
{
    const auto& entry = *ref.entry;
    const auto gap    = GapPieces(entry);
    const auto source = ref.Base(BaseSource);
    if (local < gap)
    {
        if (entry.body->gapRuns.empty())
            return {source - entry.gap, entry.gap, Regular, 0u};
        auto piece  = entry.body->gapRuns[local];
        piece.start = ref.Source(piece.start);
        return piece;
    }
    auto piece  = entry.body->sourceRuns[local - gap];
    piece.start = ref.Source(piece.start);
    return piece;
}
std::size_t SourceStartPiece(const LocatedEntry& ref, std::size_t at) noexcept
{
    const auto& entry = *ref.entry;
    const auto gap    = GapPieces(entry);
    const auto skip   = gap && ! entry.sourceGapStarts ? 1u : 0u;
    const auto starts = gap - skip;
    const auto s      = at - ref.Base(BaseSourceRun);
    if (s < starts)
        return s + skip;
    return gap + (s - starts) + (entry.body->sourceRuns.empty() || ! entry.sourceRunJoins ? 0u : 1u);
}
std::size_t SourceRunStart(const SemanticProjectionIndex& index, std::size_t at, std::size_t& hint) noexcept
{
    const auto ref = LocateEntry(index, BaseSourceRun, at, hint);
    return SourcePiece(ref, SourceStartPiece(ref, at)).start;
}
StyleRun ReadSourceRun(const void* owner, std::size_t at, std::size_t& hint) noexcept
{
    const auto& index = *static_cast<const SemanticProjectionIndex*>(owner);
    const auto ref    = LocateEntry(index, BaseSourceRun, at, hint);
    const auto local  = SourceStartPiece(ref, at);
    auto run          = SourcePiece(ref, local);
    std::size_t end{};
    if (at + 1u < ref.End(BaseSourceRun))
        end = SourcePiece(ref, SourceStartPiece(ref, at + 1u)).start;
    else if (at + 1u < index.sourceRuns)
    {
        auto next = hint;
        end       = SourceRunStart(index, at + 1u, next);
    }
    else
        end = index.sourceLength;
    run.length = end - run.start;
    return run;
}
wchar_t ReadDisplayUnit(const void* owner, std::size_t at, std::size_t& hint) noexcept
{
    const auto& index = *static_cast<const SemanticProjectionIndex*>(owner);
    const auto ref    = LocateEntry(index, BaseDisplay, at, hint);
    return ref.entry->body->display[at - ref.Base(BaseDisplay)];
}
bool DisplayPiece(const void* owner, std::size_t first, std::size_t last, std::wstring_view& view, std::size_t& hint) noexcept
{
    const auto& index = *static_cast<const SemanticProjectionIndex*>(owner);
    if (first == last)
    {
        view = {};
        return true;
    }
    const auto ref  = LocateEntry(index, BaseDisplay, first, hint);
    const auto base = ref.Base(BaseDisplay);
    if (last > base + ref.entry->body->display.size())
        return false;
    view = std::wstring_view(ref.entry->body->display).substr(first - base, last - first);
    return true;
}
std::wstring_view SliceDisplay(const void* owner, std::size_t first, std::size_t last, std::wstring& buffer, std::size_t& hint)
{
    std::wstring_view view;
    if (DisplayPiece(owner, first, last, view, hint))
        return view;
    const auto& index = *static_cast<const SemanticProjectionIndex*>(owner);
    buffer.clear();
    buffer.reserve(last - first);
    for (auto at = first; at < last;)
    {
        const auto ref  = LocateEntry(index, BaseDisplay, at, hint);
        const auto base = ref.Base(BaseDisplay);
        const auto end  = std::min(last, base + ref.entry->body->display.size());
        buffer.append(std::wstring_view(ref.entry->body->display).substr(at - base, end - at));
        at = end;
    }
    return buffer;
}
constexpr RecordReader<SemanticElement> kElementReader{&ReadElement};
constexpr RecordReader<SemanticParagraph> kParagraphReader{&ReadParagraph};
constexpr RecordReader<SemanticHeading> kHeadingReader{&ReadHeading};
constexpr RecordReader<SemanticNavigation> kNavigationReader{&ReadNavigation};
constexpr RecordReader<SemanticDiagnostic> kDiagnosticReader{&ReadDiagnostic};
constexpr RecordReader<StyleRun> kRunReader{&ReadRun};
constexpr RecordReader<StyleRun> kSourceRunReader{&ReadSourceRun};
constexpr RecordReader<DisplaySpan> kSpanReader{&ReadSpan};
constexpr TextReader kDisplayReader{&ReadDisplayUnit, &SliceDisplay, &DisplayPiece};
} // namespace
} // namespace Detail
RecordSequence<SemanticElement> SemanticDocument::Elements() const noexcept
{
    return RecordSequence<SemanticElement>(_projection.get(), _projection->elements, &Detail::kElementReader);
}
RecordSequence<SemanticParagraph> SemanticDocument::Paragraphs() const noexcept
{
    return RecordSequence<SemanticParagraph>(_projection.get(), _projection->paragraphs, &Detail::kParagraphReader);
}
RecordSequence<SemanticHeading> SemanticDocument::Headings() const noexcept
{
    return RecordSequence<SemanticHeading>(_projection.get(), _projection->headings, &Detail::kHeadingReader);
}
RecordSequence<SemanticNavigation> SemanticDocument::Navigation() const noexcept
{
    return RecordSequence<SemanticNavigation>(_projection.get(), _projection->navigation, &Detail::kNavigationReader);
}
RecordSequence<SemanticDiagnostic> SemanticDocument::Diagnostics() const noexcept
{
    return RecordSequence<SemanticDiagnostic>(_projection.get(), _projection->diagnostics, &Detail::kDiagnosticReader);
}
RecordSequence<StyleRun> SemanticDocument::Runs() const noexcept
{
    return RecordSequence<StyleRun>(_projection.get(), _projection->runs, &Detail::kRunReader);
}
RecordSequence<StyleRun> SemanticDocument::SourceRuns() const noexcept
{
    return RecordSequence<StyleRun>(_projection.get(), _projection->sourceRuns, &Detail::kSourceRunReader);
}
// The map over the publication's block storage.
std::size_t SemanticDisplayMap::SourceLength() const noexcept
{
    return _index->sourceLength;
}
std::size_t SemanticDisplayMap::DisplayLength() const noexcept
{
    return _index->displayLength;
}
TextSequence SemanticDisplayMap::Display() const noexcept
{
    return TextSequence(_index, _index->displayLength, &Detail::kDisplayReader);
}
wchar_t SemanticDisplayMap::DisplayUnitAt(std::size_t displayOffset) const noexcept
{
    if (displayOffset >= _index->displayLength)
        Failure::FailContract(E_BOUNDS);
    std::size_t hint{};
    return Detail::ReadDisplayUnit(_index, displayOffset, hint);
}
std::wstring_view SemanticDisplayMap::DisplayText(MarkdownRange range, std::wstring& buffer) const
{
    const Failure::Scope failureScope;
    std::wstring_view output;
    if (TryDisplayText(range, buffer, output) != SourceResult::Success)
        Failure::FailContract(E_BOUNDS);
    return output;
}
SourceResult SemanticDisplayMap::TryDisplayText(MarkdownRange range, std::wstring& buffer, std::wstring_view& output) const
{
    const Failure::Scope failureScope;
    if (range.first > range.last || range.last > _index->displayLength)
        return SourceResult::InvalidRange;
    std::size_t hint{};
    output = Detail::SliceDisplay(_index, range.first, range.last, buffer, hint);
    return SourceResult::Success;
}
RecordSequence<DisplaySpan> SemanticDisplayMap::Spans() const noexcept
{
    return RecordSequence<DisplaySpan>(_index, _index->spans, &Detail::kSpanReader);
}
// The coordinate queries over the merged span sequence, with SourceDisplayMap's exact rules (DxUi.RichSemantic.cpp). Source
// lookups find the block holding a source offset by its top-level node's range and search the block's own primary spans
// (in display order when they are source-monotone, else through the block's primary order); blocks whose spans leave
// their range (the footnote footers) are searched apart.
namespace Detail
{
namespace
{
bool AtomicSpan(DisplaySpanKind kind) noexcept
{
    return kind == DisplaySpanKind::Transformed || kind == DisplaySpanKind::Object;
}
void AppendMappedRange(std::vector<MarkdownRange>& result, MarkdownRange range)
{
    if (range.first == range.last)
        return;
    if (! result.empty() && result.back().last >= range.first)
        result.back().last = std::max(result.back().last, range.last);
    else
        result.push_back(range);
}
// A primary piece of a block, by absolute source start.
struct PrimaryPiece
{
    SemanticBlockRef ref;
    std::size_t piece = MarkdownNoNode;
    std::size_t first{};
    bool Valid() const noexcept
    {
        return piece != MarkdownNoNode;
    }
};
class PrimaryLookup
{
public:
    explicit PrimaryLookup(const SemanticProjectionIndex& index) noexcept : _index(&index)
    {
    }
    // The primary piece with the greatest source start <= offset.
    PrimaryPiece AtOrBefore(std::size_t offset) const noexcept
    {
        PrimaryPiece best;
        auto block = BlockAtSource(offset);
        if (block.entry)
        {
            best = LastInBlock(block, offset);
            for (auto at = _index->Previous(block); ! best.Valid() && at.entry; at = _index->Previous(at))
                if (Searched(at))
                    best = LastInBlock(at, MarkdownNoNode);
        }
        Consider(best, offset, true);
        return best;
    }
    // The primary piece with the least source start > offset.
    PrimaryPiece After(std::size_t offset) const noexcept
    {
        PrimaryPiece best;
        auto block = BlockAtSource(offset);
        if (! block.entry)
        {
            block = _index->AtBlock(0u);
            if (block.root < _index->root.size() && Searched(block))
                best = FirstInBlock(block, offset);
        }
        else
            best = FirstInBlock(block, offset);
        for (auto at = _index->Next(block); ! best.Valid() && at.entry && at.root < _index->root.size(); at = _index->Next(at))
            if (Searched(at))
                best = FirstInBlock(at, offset);
        Consider(best, offset, false);
        return best;
    }

private:
    const SemanticProjectionIndex* _index;
    bool Searched(const SemanticBlockRef& ref) const noexcept
    {
        return ref.root < _index->root.size() && ref.entry->body->local;
    }
    // The last main block whose top-level node starts at or before offset (none before the first).
    SemanticBlockRef BlockAtSource(std::size_t offset) const noexcept
    {
        const auto& root = _index->root;
        if (root.empty() || offset < root.front().base[BaseSource])
            return {};
#if DXUI_ENABLE_DIAGNOSTICS
        ++testSemanticIndexSearches;
#endif
        const auto leaf =
            static_cast<std::size_t>(
                std::upper_bound(
                    root.begin(), root.end(), offset, [](std::size_t value, const SemanticRootEntry& item) { return value < item.base[BaseSource]; }) -
                root.begin()) -
            1u;
        const auto& list = root[leaf].leaf->entries;
        const auto local = offset - root[leaf].base[BaseSource];
        const auto entry = static_cast<std::size_t>(std::upper_bound(list.begin(),
                                                                     list.end(),
                                                                     local,
                                                                     [](std::size_t value, const SemanticBlockEntry& item)
        { return value < item.base[BaseSource]; }) - list.begin()) -
                           1u;
        auto ref         = MakeBlockRef(*_index, leaf, entry);
        if (! Searched(ref))
        {
            // A block searched apart: its own source range still orders the main blocks around it.
            for (auto at = ref; at.entry; at = _index->Previous(at))
                if (Searched(at))
                    return at;
            return {};
        }
        return ref;
    }
    std::size_t First(const SemanticBlockRef& ref, std::size_t piece) const noexcept
    {
        return ref.Source(ref.entry->body->spans[piece].source.first);
    }
    // In one block, the primary piece with the greatest source start <= offset (MarkdownNoNode: the block's last one).
    PrimaryPiece LastInBlock(const SemanticBlockRef& ref, std::size_t offset) const noexcept
    {
        const auto& body  = *ref.entry->body;
        const auto& spans = body.spans;
        if (! body.primaryOrder.empty())
        {
            const auto& order = body.primaryOrder;
            auto found        = order.end();
            if (offset == MarkdownNoNode)
                found = order.end();
            else
                found = std::upper_bound(order.begin(), order.end(), offset, [&](std::size_t value, std::uint32_t item) { return value < First(ref, item); });
            if (found == order.begin())
                return {};
            const auto piece = *std::prev(found);
            return {ref, piece, First(ref, piece)};
        }
        auto at = offset == MarkdownNoNode
                      ? spans.size()
                      : static_cast<std::size_t>(std::upper_bound(spans.begin(), spans.end(), offset, [&](std::size_t value, const DisplaySpan& span) {
            return value < ref.Source(span.source.first);
        }) - spans.begin());
        while (at)
        {
            --at;
            if (spans[at].primary)
                return {ref, at, First(ref, at)};
        }
        return {};
    }
    // In one block, the primary piece with the least source start > offset.
    PrimaryPiece FirstInBlock(const SemanticBlockRef& ref, std::size_t offset) const noexcept
    {
        const auto& body  = *ref.entry->body;
        const auto& spans = body.spans;
        if (! body.primaryOrder.empty())
        {
            const auto& order = body.primaryOrder;
            const auto found =
                std::upper_bound(order.begin(), order.end(), offset, [&](std::size_t value, std::uint32_t item) { return value < First(ref, item); });
            if (found == order.end())
                return {};
            return {ref, *found, First(ref, *found)};
        }
        auto at = static_cast<std::size_t>(std::upper_bound(spans.begin(), spans.end(), offset, [&](std::size_t value, const DisplaySpan& span) {
            return value < ref.Source(span.source.first);
        }) - spans.begin());
        for (; at < spans.size(); ++at)
            if (spans[at].primary)
                return {ref, at, First(ref, at)};
        return {};
    }
    // Blocks searched apart (each keeps a primary order by absolute source start).
    void Consider(PrimaryPiece& best, std::size_t offset, bool atOrBefore) const noexcept
    {
        const auto consider = [&](const SemanticBlockRef& ref)
        {
            const auto candidate = atOrBefore ? LastInBlock(ref, offset) : FirstInBlock(ref, offset);
            if (candidate.Valid() && (! best.Valid() || (atOrBefore ? candidate.first > best.first : candidate.first < best.first)))
                best = candidate;
        };
        for (const auto block : _index->nonLocal)
            consider(_index->AtBlock(block));
        if (! _index->tail.body->local)
            consider(_index->AtBlock(_index->blocks));
    }
};
// The merged span holding a piece.
std::size_t MergedSpan(const PrimaryPiece& piece) noexcept
{
    return piece.ref.base[BaseSpan] + piece.piece - (piece.ref.entry->spanJoins ? 1u : 0u);
}
// The merged span whose display range holds offset (upper_bound by display end), or the span count.
std::size_t SpanAtDisplay(const SemanticProjectionIndex& index, std::size_t offset, std::size_t& hint) noexcept
{
    if (offset >= index.displayLength)
        return index.spans;
    const auto ref    = LocateEntry(index, BaseDisplay, offset, hint);
    const auto& spans = ref.entry->body->spans;
    const auto local  = offset - ref.Base(BaseDisplay);
    const auto piece  = static_cast<std::size_t>(std::upper_bound(spans.begin(), spans.end(), local, [](std::size_t value, const DisplaySpan& span) {
        return value < span.display.last;
    }) - spans.begin());
    return ref.Base(BaseSpan) + piece - (ref.entry->spanJoins ? 1u : 0u);
}
// A reader's hint naming a piece's block: the span read next starts from it instead of searching the index.
std::size_t HintOf(const SemanticProjectionIndex& index, const SemanticBlockRef& ref) noexcept
{
    return ref.root >= index.root.size() ? kTailHint : ((ref.root << 8u) | ref.index) + 1u;
}
struct Primaries
{
    std::optional<DisplaySpan> previous, current, next;
};
Primaries FindPrimaries(const SemanticProjectionIndex& index, std::size_t offset) noexcept
{
    Primaries result;
    const PrimaryLookup lookup(index);
    std::size_t hint{};
    if (const auto current = lookup.AtOrBefore(offset); current.Valid())
    {
        hint           = HintOf(index, current.ref);
        result.current = ReadSpanAt(index, MergedSpan(current), hint);
        if (result.current->source.first)
            if (const auto previous = lookup.AtOrBefore(result.current->source.first - 1u); previous.Valid())
            {
                hint            = HintOf(index, previous.ref);
                result.previous = ReadSpanAt(index, MergedSpan(previous), hint);
            }
    }
    for (auto next = lookup.After(offset); next.Valid(); next = lookup.After(next.first))
    {
        hint            = HintOf(index, next.ref);
        const auto span = ReadSpanAt(index, MergedSpan(next), hint);
        if (span.source.first > offset)
        {
            result.next = span;
            break;
        }
    }
    return result;
}
bool ValidSourceOffset(const SemanticProjectionIndex& index, std::size_t offset) noexcept
{
    return offset <= index.sourceLength && IsEditBoundary(index.syntax->Source(), offset);
}
bool ValidDisplayRange(const SemanticDisplayMap& map, MarkdownRange range) noexcept
{
    const auto display = map.Display();
    return range.first <= range.last && range.last <= display.size() && IsEditBoundary(display, range.first) && IsEditBoundary(display, range.last);
}
bool ValidAffinityValue(MappingAffinity affinity) noexcept
{
    return affinity == MappingAffinity::Leading || affinity == MappingAffinity::Trailing;
}
} // namespace
std::size_t RunAtDisplay(const SemanticDocument& document, std::size_t offset) noexcept
{
    const auto& index = *SemanticExtensionAccess::ProjectionIndex(document);
    if (offset >= index.displayLength)
        return index.runs;
    std::size_t hint{};
    const auto ref   = LocateEntry(index, BaseDisplay, offset, hint);
    const auto& runs = ref.entry->body->runs;
    const auto local = offset - ref.Base(BaseDisplay);
    // The last piece of the block that starts at or before offset; none means the run that continues into the block.
    const auto after = static_cast<std::size_t>(
        std::upper_bound(runs.begin(), runs.end(), local, [](std::size_t value, const StyleRun& run) { return value < run.start; }) - runs.begin());
    // Merged run of piece p: the runs that start before the block, plus p, less the first piece when it continues the
    // previous block's last run.
    const auto base = ref.Base(BaseRun);
    return after ? base + (after - 1u) - (ref.entry->runJoins ? 1u : 0u) : (base ? base - 1u : 0u);
}
} // namespace Detail
SourceResult SemanticDisplayMap::TryToDisplay(std::size_t offset, MappingAffinity affinity, std::size_t& output) const noexcept
{
    if (! Detail::ValidAffinityValue(affinity) || ! Detail::ValidSourceOffset(*_index, offset))
        return SourceResult::InvalidRange;
    const auto found     = Detail::FindPrimaries(*_index, offset);
    const auto* current  = found.current ? &*found.current : nullptr;
    const auto* previous = found.previous ? &*found.previous : nullptr;
    const auto* next     = found.next ? &*found.next : nullptr;
    const auto inside    = [&](const DisplaySpan& span) noexcept
    {
        if (Detail::AtomicSpan(span.kind))
            return offset < span.source.last ? span.display.first : span.display.last;
        return span.display.first + offset - span.source.first;
    };
    if (affinity == MappingAffinity::Leading)
        output = current && offset <= current->source.last ? inside(*current) : next ? next->display.first : _index->displayLength;
    else if (current && current->source.first < offset && offset <= current->source.last)
        output = Detail::AtomicSpan(current->kind) ? current->display.last : current->display.first + offset - current->source.first;
    else if (current && current->source.first == offset)
        output = previous && previous->source.last == offset ? previous->display.last : current->display.first;
    else
        output = current ? current->display.last : 0u;
    return SourceResult::Success;
}
std::size_t SemanticDisplayMap::ToDisplay(std::size_t sourceOffset, MappingAffinity affinity) const
{
    std::size_t output{};
    if (TryToDisplay(sourceOffset, affinity, output) != SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
    return output;
}
SourceResult SemanticDisplayMap::TryToSource(std::size_t offset, MappingAffinity affinity, std::size_t& output) const noexcept
{
    if (! Detail::ValidAffinityValue(affinity) || ! Detail::ValidDisplayRange(*this, {offset, offset}))
        return SourceResult::InvalidRange;
    const auto count = _index->spans;
    if (! count)
    {
        output = affinity == MappingAffinity::Leading ? _index->sourceLength : 0u;
        return SourceResult::Success;
    }
    std::size_t hint{};
    auto found = Detail::SpanAtDisplay(*_index, offset, hint);
    if (found == count)
        found = count - 1u;
    else if (affinity == MappingAffinity::Trailing && found && offset == Detail::ReadSpanAt(*_index, found, hint).display.first)
        --found;
    const auto span = Detail::ReadSpanAt(*_index, found, hint);
    if (span.kind == DisplaySpanKind::Generated)
        output = span.source.first;
    else if (Detail::AtomicSpan(span.kind))
        output = offset == span.display.first           ? span.source.first
                 : offset == span.display.last          ? span.source.last
                 : affinity == MappingAffinity::Leading ? span.source.first
                                                        : span.source.last;
    else
        output = span.source.first + offset - span.display.first;
    return SourceResult::Success;
}
std::size_t SemanticDisplayMap::ToSource(std::size_t displayOffset, MappingAffinity affinity) const
{
    std::size_t output{};
    if (TryToSource(displayOffset, affinity, output) != SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
    return output;
}
SourceResult SemanticDisplayMap::TryDisplayRanges(MarkdownRange source, std::vector<MarkdownRange>& output) const
{
    const Failure::Scope failureScope;
    if (source.first > source.last || ! Detail::ValidSourceOffset(*_index, source.first) || ! Detail::ValidSourceOffset(*_index, source.last))
        return SourceResult::InvalidRange;
    std::vector<MarkdownRange> result(0u);
    if (source.first != source.last)
    {
        const auto appendBlock = [&](const Detail::SemanticBlockRef& block)
        {
            const auto displayBase = block.base[Detail::BaseDisplay];
            for (const auto& span : block.entry->body->spans)
            {
                const auto sourceStart = block.Source(span.source.first);
                const auto first = std::max(source.first, sourceStart), last = std::min(source.last, block.Source(span.source.last));
                if (span.kind == DisplaySpanKind::Generated || first >= last)
                    continue;
                const auto displayStart = displayBase + span.display.first;
                Detail::AppendMappedRange(result,
                                          Detail::AtomicSpan(span.kind) ? MarkdownRange{displayStart, displayBase + span.display.last}
                                                                        : MarkdownRange{displayStart + first - sourceStart, displayStart + last - sourceStart});
            }
        };
        // Local blocks map only their own source. Each piece still contributes in display order,
        // and adjacent pieces coalesce just as their merged public span would.
        const auto& index = *_index;
        const auto tail   = index.AtBlock(index.blocks);
        auto block        = tail;
        if (! index.root.empty() && index.root.front().base[Detail::BaseSource] < source.last)
        {
            std::size_t hint{};
            block = index.Find(Detail::BaseSource, std::max(source.first, std::size_t{index.root.front().base[Detail::BaseSource]}), hint);
        }
        // Nonlocal blocks and the tail can carry repetitions or relocated footnote content.
        auto nonLocal = index.nonLocal.begin();
        for (; nonLocal != index.nonLocal.end() && *nonLocal < block.block; ++nonLocal)
            appendBlock(index.AtBlock(*nonLocal));
        for (; block.block < index.blocks && block.base[Detail::BaseSource] < source.last; block = index.Next(block))
            appendBlock(block);
        for (; nonLocal != index.nonLocal.end(); ++nonLocal)
            if (*nonLocal >= block.block)
                appendBlock(index.AtBlock(*nonLocal));
        appendBlock(tail);
    }
    output.swap(result);
    return SourceResult::Success;
}
std::vector<MarkdownRange> SemanticDisplayMap::DisplayRanges(MarkdownRange source) const
{
    const Failure::Scope failureScope;
    std::vector<MarkdownRange> output(0u);
    if (TryDisplayRanges(source, output) != SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
    return std::vector<MarkdownRange>(output);
}
SourceResult SemanticDisplayMap::TrySourceRanges(MarkdownRange display, std::vector<MarkdownRange>& output) const
{
    const Failure::Scope failureScope;
    if (! Detail::ValidDisplayRange(*this, display))
        return SourceResult::InvalidRange;
    std::vector<MarkdownRange> ranges(0u);
    if (display.first != display.last)
    {
        const auto spans = Spans();
        std::size_t hint{};
        for (auto index = Detail::SpanAtDisplay(*_index, display.first, hint); index < spans.size(); ++index)
        {
            const auto span = spans[index];
            if (span.display.first >= display.last)
                break;
            const auto first = std::max(display.first, span.display.first), last = std::min(display.last, span.display.last);
            if (span.kind == DisplaySpanKind::Generated || first >= last)
                continue;
            ranges.push_back(Detail::AtomicSpan(span.kind)
                                 ? span.source
                                 : MarkdownRange{span.source.first + first - span.display.first, span.source.first + last - span.display.first});
        }
    }
    std::sort(ranges.begin(), ranges.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<MarkdownRange> result(0u);
    result.reserve(ranges.size());
    for (const auto range : ranges)
        Detail::AppendMappedRange(result, range);
    output.swap(result);
    return SourceResult::Success;
}
std::vector<MarkdownRange> SemanticDisplayMap::SourceRanges(MarkdownRange display) const
{
    const Failure::Scope failureScope;
    std::vector<MarkdownRange> output(0u);
    if (TrySourceRanges(display, output) != SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
    return std::vector<MarkdownRange>(output);
}
SourceResult SemanticDisplayMap::TrySnapDisplayBoundary(std::size_t offset, MappingAffinity affinity, std::size_t& output) const noexcept
{
    if (! Detail::ValidAffinityValue(affinity) || offset > _index->displayLength)
        return SourceResult::InvalidRange;
    std::size_t hint{};
    const auto found = Detail::SpanAtDisplay(*_index, offset, hint);
    const auto span  = found < _index->spans ? std::optional(Detail::ReadSpanAt(*_index, found, hint)) : std::nullopt;
    if (span && Detail::AtomicSpan(span->kind) && offset > span->display.first)
        output = affinity == MappingAffinity::Leading ? span->display.first : span->display.last;
    else
    {
        const auto display = Display();
        while (! IsEditBoundary(display, offset))
            offset = affinity == MappingAffinity::Leading ? offset - 1u : offset + 1u;
        output = offset;
    }
    return SourceResult::Success;
}
std::size_t SemanticDisplayMap::SnapDisplayBoundary(std::size_t displayOffset, MappingAffinity affinity) const
{
    std::size_t output{};
    if (TrySnapDisplayBoundary(displayOffset, affinity, output) != SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
    return output;
}
namespace Detail
{
namespace
{
template <class Visit> void VisitBlocks(const SemanticProjectionIndex& index, Visit&& visit) noexcept
{
    for (auto at = index.AtBlock(0u); at.entry; at = index.Next(at))
        visit(at);
}
} // namespace
std::size_t SemanticDisplayMapAccess::Bytes(const SemanticDisplayMap& map) noexcept
{
    std::size_t bytes{};
    VisitBlocks(*map._index,
                [&](const SemanticBlockRef& at)
    {
        const auto& body = *at.entry->body;
        bytes += body.display.size() * sizeof(wchar_t) + body.spans.size() * sizeof(DisplaySpan) + body.primaryOrder.size() * sizeof(std::uint32_t);
    });
    return bytes;
}
std::size_t SemanticDisplayMapAccess::ReservedBytes(const SemanticDisplayMap& map) noexcept
{
    std::size_t bytes{};
    VisitBlocks(*map._index,
                [&](const SemanticBlockRef& at)
    {
        const auto& body = *at.entry->body;
        bytes += body.display.capacity() * sizeof(wchar_t) + body.spans.capacity() * sizeof(DisplaySpan) + body.primaryOrder.capacity() * sizeof(std::uint32_t);
    });
    return bytes;
}
bool SemanticDisplayMapAccess::BorrowsSource(const SemanticDisplayMap& map, const MarkdownSyntax& syntax) noexcept
{
    const auto& index = *map._index;
    if (index.syntax != &syntax || index.sourceLength != syntax.Source().size())
        return false;
    const auto roots = syntax.Blocks();
    // The root partition entry holding a non-empty source range, as a view of the syntax's own storage.
    const auto rootView = [&](MarkdownRange range) -> std::optional<std::wstring_view>
    {
        const auto root =
            std::upper_bound(roots.begin(), roots.end(), range.first, [](std::size_t at, const MarkdownBlock& block) { return at < block.source.last; });
        if (root == roots.end() || root->source.first > range.first || range.last > root->source.last)
            return std::nullopt;
        return syntax.SliceInBlock(root->source);
    };
    bool borrowed = true;
    VisitBlocks(index,
                [&](const SemanticBlockRef& at)
    {
        const auto& body = *at.entry->body;
        if (at.block < index.blocks)
        {
            // Every top-level block is one root partition entry: its pieces read the syntax's storage of that entry.
            const MarkdownRange own{at.base[BaseSource], at.base[BaseSource] + body.sourceLength};
            const auto view = rootView(own);
            if (! view || view->size() != body.sourceLength)
                borrowed = false;
        }
        for (const auto& element : body.elements)
            for (const auto* text : {&element.name, &element.destination, &element.title})
            {
                if (text->kind != SemanticTextRef::Kind::Source)
                    continue;
                const MarkdownRange range{at.Source(text->first), at.Source(text->last)};
                const auto root     = rootView(range);
                const auto resolved = ResolveText(index, at, *text);
                if (! root || resolved.data() < root->data() || resolved.data() + resolved.size() > root->data() + root->size())
                    borrowed = false;
            }
    });
    return borrowed;
}
} // namespace Detail
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5027)
struct SemanticBuilder::Preparation
{
    struct Visit
    {
        enum class Kind : std::uint8_t
        {
            Block,
            BlockClose,
            FooterBlock,
            FooterClose,
            Inline,
            InlineClose,
            Backlink,
            DefinitionPart,
            DefinitionClose,
        };

        [[nodiscard]] constexpr bool IsClose() const noexcept
        {
            return kind == Kind::BlockClose || kind == Kind::FooterClose || kind == Kind::InlineClose;
        }

        [[nodiscard]] constexpr bool IsFooterRoot() const noexcept
        {
            return kind == Kind::FooterBlock || kind == Kind::FooterClose;
        }

        std::size_t node{}, parent = MarkdownNoNode, element = MarkdownNoNode, paragraph = MarkdownNoNode;
        std::size_t table = MarkdownNoNode, row{}, column{}, columns{}, skipUntil{};
        std::size_t clipFirst{}, clipLast = MarkdownNoNode, definitionLine{}, definitionInlineStart = MarkdownNoNode;
        std::size_t prefixedParagraph = MarkdownNoNode;
        unsigned flags{}, heading{}, indent{};
        Kind kind = Kind::Block;
        bool exactSource{};
    };
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
    struct HeadingCache
    {
        HeadingCache() : used(std::less<std::wstring>{}), suffixes(std::less<std::wstring>{})
        {
        }
        std::set<std::wstring> used;
        std::map<std::wstring, std::size_t> suffixes;
    };
    struct DiagramWork
    {
        DiagramWork(Visit value, std::wstring_view body, std::uint64_t revision) : visit(value)
        {
            admission = parser.Begin(body, revision);
        }
        Visit visit;
        Detail::NativeFlowchartParser parser;
        Detail::FlowchartAdmission admission{};
        std::shared_ptr<const Detail::FlowchartModel> graph;
        std::size_t cursor{};
        enum class Phase
        {
            Parse,
            Nodes,
            Groups,
            Edges,
            Publish
        } phase{};
    };
#pragma warning(pop)
    explicit Preparation(std::shared_ptr<const MarkdownSyntax> syntax,
                         std::size_t sourceBlock,
                         std::span<const Detail::NativeSourceFallback> sourceObjects,
                         std::span<const Detail::DisclosureOverride> disclosureStates,
                         SoftBreakPolicy softBreakPolicyValue,
                         std::shared_ptr<const PaperHeading> paperHeadingValue,
                         std::shared_ptr<const SemanticDocument> previousPublication)
        : document(new SemanticDocument(std::move(syntax))),
          visits(0u),
          stages(0u),
          placements(0u),
          ordinals(document->_syntax->Nodes().size(), 0u),
          footerByNode(0u),
          footerOrder(0u),
          abbreviations(0u),
          softBreakPolicy(softBreakPolicyValue),
          paperHeading(std::move(paperHeadingValue)),
          topNodes(0u),
          slugOverrides(0u)
    {
        document->_sourceBlock = sourceBlock;
        if (paperHeading)
            IndexPaperFigures();
        if (! sourceObjects.empty())
            Extensions().sourceObjects.assign(sourceObjects.begin(), sourceObjects.end());
        if (! disclosureStates.empty())
            Extensions().disclosures.assign(disclosureStates.begin(), disclosureStates.end());
        const auto notes = document->_syntax->Footnotes();
        if (std::ranges::any_of(notes, [](const auto& note) { return note.ordinal != 0u; }))
        {
            footerByNode.assign(document->_syntax->Nodes().size(), MarkdownNoNode);
            footerOrder.assign(notes.size(), MarkdownNoNode);
            std::size_t count{};
            for (std::size_t index = 0u; index < notes.size(); ++index)
                if (notes[index].ordinal)
                {
                    footerByNode[notes[index].definition]  = index;
                    footerOrder[notes[index].ordinal - 1u] = index;
                    ++count;
                }
            footerOrder.resize(count);
            if (paperHeading)
            {
                std::vector<std::size_t> headings;
                const auto nodes = document->_syntax->Nodes();
                for (auto node = nodes[0].firstChild; node != MarkdownNoNode; node = nodes[node].nextSibling)
                    if (nodes[node].block.heading > 0u && nodes[node].block.heading <= 2u)
                        headings.push_back(nodes[node].block.source.first);
                const auto boundary = [&](std::size_t index)
                {
                    if (notes[index].references.empty())
                        return document->_syntax->Source().size();
                    const auto firstUse = document->_syntax->Inlines()[notes[index].references[0]].source.first;
                    const auto after    = std::ranges::upper_bound(headings, firstUse);
                    return after == headings.end() ? document->_syntax->Source().size() : *after;
                };
                std::ranges::stable_sort(footerOrder, {}, boundary);
                for (const auto index : footerOrder)
                    footerBefore.push_back(boundary(index));
            }
        }
        abbreviationPending = HasMarkdownExtension(document->_syntax->Extensions(), MarkdownExtensions::Abbreviations);
        visits.push_back({});
        PlanReuse(std::move(previousPublication));
    }
    struct PaperFigure
    {
        std::wstring_view key;
        MarkdownRange source;
        std::size_t number{};
    };

    static bool PaperKeyUnit(wchar_t unit) noexcept
    {
        return (unit >= L'a' && unit <= L'z') || (unit >= L'A' && unit <= L'Z') || (unit >= L'0' && unit <= L'9') || unit == L'_' || unit == L'-' ||
               unit == L'.' || unit == L':';
    }

    [[nodiscard]] std::wstring_view FigureKey(const MarkdownInline& image) const
    {
        const auto raw     = document->_syntax->SliceInBlock(image.source);
        const auto closing = raw.rfind(L"](");
        if (! raw.starts_with(L"![") || closing == raw.npos)
            return {};
        const auto text   = raw.substr(2u, closing - 2u);
        const auto marker = text.rfind(L"\\label{");
        if (marker == text.npos || ! text.ends_with(L"}"))
            return {};
        const auto key = text.substr(marker + 7u, text.size() - marker - 8u);
        if (key.empty() || key.size() > 96u || ! std::ranges::all_of(key, PaperKeyUnit))
            return {};
        return key;
    }

    void IndexPaperFigures()
    {
        for (const auto& item : document->_syntax->Inlines())
        {
            if (item.kind != MarkdownInlineKind::Image)
                continue;
            const auto key = FigureKey(item);
            if (! key.empty() && figures.size() < 1024u)
                figures.push_back({key, item.source, 0u});
        }
        std::ranges::sort(figures, {}, [](const auto& figure) { return figure.source.first; });
        for (std::size_t index = 0u; index < figures.size(); ++index)
            figures[index].number = index + 1u;
        std::ranges::sort(figures, {}, &PaperFigure::key);
        document->_hasPaperFigures = ! figures.empty();
    }

    const PaperFigure* FindFigure(std::wstring_view key) const noexcept
    {
        const auto found = std::ranges::lower_bound(figures, key, {}, &PaperFigure::key);
        if (found == figures.end() || found->key != key || (std::next(found) != figures.end() && std::next(found)->key == key))
            return nullptr;
        return std::to_address(found);
    }

    const PaperReference* FindReference(std::wstring_view key) const noexcept
    {
        if (! paperHeading || paperHeading->citationStyle == PaperCitationStyle::None || ! paperHeading->references)
            return nullptr;
        const auto& records = *paperHeading->references;
        const auto found    = std::ranges::lower_bound(records, key, {}, &PaperReference::key);
        return found == records.end() || found->key != key ? nullptr : std::to_address(found);
    }

    std::wstring DescribeCitation(const PaperReference& reference, bool bracketed)
    {
        if (paperHeading->citationStyle == PaperCitationStyle::Apa && ! paperHeading->appendReferences)
            return bracketed ? L"(" + reference.author + L", " + reference.year + L")" : reference.author + L" (" + reference.year + L")";
        auto found = std::ranges::find(cited, &reference);
        if (found == cited.end())
        {
            cited.push_back(&reference);
            found = std::prev(cited.end());
        }
        if (paperHeading->citationStyle == PaperCitationStyle::Apa)
            return bracketed ? L"(" + reference.author + L", " + reference.year + L")" : reference.author + L" (" + reference.year + L")";
        const auto number = Number(static_cast<std::size_t>(found - cited.begin()) + 1u);
        return paperHeading->citationStyle == PaperCitationStyle::Ieee ? L"[" + number + L"]" : L"(" + number + L")";
    }

    void PaperText(const Detail::SemanticValue& value, const Visit& visit, std::size_t parent, unsigned flags)
    {
        const std::wstring_view text(value.text);
        const auto sourceText = document->_syntax->Source();
        for (std::size_t index = 0u; index < text.size();)
        {
            const auto tail      = text.substr(index);
            const bool figure    = tail.starts_with(L"\\ref:{");
            const bool bracketed = tail.starts_with(L"[@");
            const auto origin    = value.units[index].source.first;
            const auto preceding = index ? text[index - 1u] : origin ? sourceText[origin - 1u] : L'\0';
            const bool citation  = bracketed || (tail.front() == L'@' && ! PaperKeyUnit(preceding) && preceding != L'\\' && preceding != L'[');
            if (figure || citation)
            {
                const auto first = index + (figure ? 6u : bracketed ? 2u : 1u);
                auto last        = first;
                while (last < text.size() && last - first < 97u && PaperKeyUnit(text[last]))
                    ++last;
                if (! bracketed && ! figure)
                    while (last > first && text[last - 1u] == L'.')
                        --last;
                const auto delimiter = figure ? L'}' : L']';
                if (last > first && last - first <= 96u && (! (figure || bracketed) || (last < text.size() && text[last] == delimiter)))
                {
                    const auto end = last + (figure || bracketed ? 1u : 0u);
                    const auto key = text.substr(first, last - first);
                    bool exact     = true;
                    for (auto cursor = index; cursor < end; ++cursor)
                    {
                        const auto& unit = value.units[cursor];
                        exact            = exact && ! unit.generated && ! unit.transformed &&
                                           unit.source == MarkdownRange{origin + cursor - index, origin + cursor - index + 1u};
                    }
                    if (exact)
                    {
                        const MarkdownRange source{origin, origin + end - index};
                        if (const auto* target = figure ? FindFigure(key) : nullptr)
                        {
                            const auto element = Element(SemanticRole::Link, source, parent);
                            if (element == MarkdownNoNode)
                                return;
                            PushNavigation({element, target->source});
                            const auto label = L"Figure " + Number(target->number);
                            output.Emit(label, source, DisplaySpanKind::Transformed, flags | Link, visit.heading);
                            ElementAt(element).name.assign(label);
                            ElementAt(element).display.last = output.Size();
                            index                           = end;
                            continue;
                        }
                        if (const auto* record = ! figure ? FindReference(key) : nullptr)
                        {
                            output.Emit(DescribeCitation(*record, bracketed), source, DisplaySpanKind::Transformed, flags, visit.heading);
                            index = end;
                            continue;
                        }
                    }
                }
            }
            const auto& unit = value.units[index];
            output.Emit(text.substr(index, 1u),
                        unit.source,
                        unit.generated     ? DisplaySpanKind::Generated
                        : unit.transformed ? DisplaySpanKind::Transformed
                                           : DisplaySpanKind::Source,
                        flags,
                        visit.heading);
            ++index;
        }
    }

    void ContinuePaperText(const MarkdownInline& node, Detail::SemanticValue& value)
    {
        const auto& syntax = *document->_syntax;
        const auto inlines = syntax.Inlines();
        auto next          = node.nextSibling;
        auto end           = node.source.last;
        Detail::SemanticValue continuation;
        while (next != MarkdownNoNode)
        {
            const auto sibling = inlines[next];
            if (sibling.kind != MarkdownInlineKind::Text || sibling.source.first != end)
                break;
            Detail::ResolveSemanticValue(syntax, normalized, sibling, continuation);
            value.text.append(continuation.text);
            value.units.insert(value.units.end(), continuation.units.begin(), continuation.units.end());
            continuation.text.clear();
            continuation.units.clear();
            end  = sibling.source.last;
            next = sibling.nextSibling;
        }
        // The text leaf queued its next sibling before resolving its content.
        // Consume an adjoining plain-text run once without crossing into
        // emphasis, code, links, or another leaf.
        if (next != node.nextSibling)
        {
            if (next == MarkdownNoNode)
                visits.pop_back();
            else
                visits.back().node = next;
        }
    }

    std::vector<PaperFigure> figures;
    std::vector<const PaperReference*> cited;
    std::vector<std::size_t> footerBefore;
    std::size_t bibliographyLine{};

    void PaperBibliographyLine()
    {
        const auto anchor  = document->_syntax->Source().size();
        const bool heading = bibliographyLine == 0u;
        if (heading && paperHeading->citationStyle == PaperCitationStyle::Apa)
            std::ranges::stable_sort(cited,
                                     [](const auto* left, const auto* right)
            {
                return std::pair{std::wstring_view(left->author), std::wstring_view(left->year)} <
                       std::pair{std::wstring_view(right->author), std::wstring_view(right->year)};
            });
        const auto element = Element(heading ? SemanticRole::Heading : SemanticRole::Paragraph, {anchor, anchor}, 0u);
        if (element == MarkdownNoNode)
            return;
        auto visit           = Visit{};
        visit.heading        = heading ? 2u : 0u;
        const auto paragraph = Paragraph(visit, element);
        if (paragraph == MarkdownNoNode)
            return;
        ParagraphAt(paragraph).alignment = MarkdownAlignment::Left;
        if (heading)
            output.Generated(L"References", anchor, Bold, visit.heading);
        else
        {
            if (paperHeading->citationStyle != PaperCitationStyle::Apa)
                output.Generated(NumberLabel(paperHeading->citationStyle == PaperCitationStyle::Ieee ? L"[" : L"",
                                             bibliographyLine,
                                             paperHeading->citationStyle == PaperCitationStyle::Ieee ? L"] " : L". "),
                                 anchor);
            output.Generated(cited[bibliographyLine - 1u]->entry, anchor);
        }
        ParagraphAt(paragraph).display.last = output.Size();
        CloseElement(element);
        output.Generated(L"\n", anchor);
        ++bibliographyLine;
    }
    bool NativeSourceFallback(MarkdownRange source) const noexcept
    {
        const auto objects = Detail::SemanticExtensionAccess::SourceObjects(*document);
        return std::ranges::find(objects, source, &Detail::NativeSourceFallback::source) != objects.end();
    }
    bool NativeCapacityFallback(MarkdownRange source) const noexcept
    {
        const auto objects = Detail::SemanticExtensionAccess::SourceObjects(*document);
        const auto found   = std::ranges::find(objects, source, &Detail::NativeSourceFallback::source);
        return found != objects.end() && found->reason == Detail::NativeFallbackReason::Capacity;
    }
    std::shared_ptr<SemanticDocument> document;
    Detail::SemanticOutput output;
    bool capacityExceeded{};
    Detail::SemanticValue normalized;
    Detail::NativeHtmlPlan html;
    std::unique_ptr<DiagramWork> diagram;
    std::unique_ptr<HeadingCache> headingCache;
    std::size_t htmlDisplayFirst{};
    std::vector<Visit> visits;
    // Staging (plan item W7.1). The blocks this build makes, one Stage per top-level block plus the tail, in absolute values
    // until the publication turns each into a body; the builder reads and writes only the open stage (and element 0).
    struct Stage
    {
        Stage()
            : elements(0u),
              tails(0u),
              paragraphs(0u),
              headings(0u),
              diagnostics(0u),
              navigation(0u),
              text(0u, L' '),
              spans(0u),
              runs(0u),
              sourceRuns(0u),
              gapRuns(0u)
        {
        }
        std::size_t node = MarkdownNoNode; // Top-level syntax node; MarkdownNoNode for the tail.
        MarkdownRange source;
        MarkdownBlockKind kind{};
        // Absolute bases where the block starts, and the counters it starts from.
        std::size_t element{}, paragraph{}, heading{}, diagnostic{}, navigationBase{}, display{}, span{}, run{};
        std::size_t maths{}, images{}, diagrams{}, records{}, candidates{}, callouts{};
        bool htmlPending{}, spanJoins{}, runJoins{};
        std::vector<Detail::SemanticElementData> elements;
        std::vector<std::size_t> tails;
        std::vector<SemanticParagraph> paragraphs;
        std::vector<Detail::SemanticHeadingData> headings;
        std::vector<SemanticDiagnostic> diagnostics;
        std::vector<SemanticNavigation> navigation;
        std::wstring text;
        std::vector<DisplaySpan> spans;
        std::vector<StyleRun> runs, sourceRuns, gapRuns; // Source runs absolute; gap pieces only when not one unformatted run.
        // Block bounds of the counters when the stage closed.
        std::size_t mathsEnd{}, imagesEnd{}, diagramsEnd{}, recordsEnd{}, candidatesEnd{}, calloutsEnd{};
    };
    std::vector<Stage> stages;
    bool stageOpen{};
    // The final order of the top-level blocks: a stage, or a block of the previous publication taken unchanged.
    struct Placement
    {
        bool shared{};
        std::size_t first{}, last{}; // Stage index (last = first + 1), or old blocks [first, last).
    };
    std::vector<Placement> placements;
    // Committed totals: bases for the next block (element 0 counts once it exists).
    struct Totals
    {
        std::size_t element = 1u, paragraph{}, heading{}, diagnostic{}, navigation{}, display{}, span{}, run{};
    } totals;
    std::optional<DisplaySpan> lastSpan;
    std::optional<StyleRun> lastRun;
    wchar_t lastUnit{};
    bool hasDocument{};
    Detail::SemanticElementData documentElement;
    std::size_t documentTail = MarkdownNoNode;
    std::uint64_t bytesCopied{}; // semanticBytesCopied of this build.
    // Blocks taken from the previous publication: its first sharedPrefix blocks and its last sharedSuffix blocks, which start at
    // display offset suffixDisplay of this one.
    std::size_t sharedPrefix{}, sharedSuffix{}, suffixDisplay{};
    Stage& Open() noexcept
    {
        if (! stageOpen)
            Failure::FailContract(E_UNEXPECTED);
        return stages.back();
    }
    std::size_t ElementCount() const noexcept
    {
        if (! hasDocument)
            return 0u;
        return stageOpen ? stages.back().element + stages.back().elements.size() : totals.element;
    }
    Detail::SemanticElementData& ElementAt(std::size_t index) noexcept
    {
        if (! index && hasDocument)
            return documentElement;
        auto& stage = Open();
        if (index < stage.element || index - stage.element >= stage.elements.size())
            Failure::FailContract(E_UNEXPECTED);
        return stage.elements[index - stage.element];
    }
    std::size_t& TailAt(std::size_t index) noexcept
    {
        if (! index)
            return documentTail;
        auto& stage = Open();
        if (index < stage.element || index - stage.element >= stage.tails.size())
            Failure::FailContract(E_UNEXPECTED);
        return stage.tails[index - stage.element];
    }
    std::size_t ParagraphCount() const noexcept
    {
        return stageOpen ? stages.back().paragraph + stages.back().paragraphs.size() : totals.paragraph;
    }
    SemanticParagraph& ParagraphAt(std::size_t index) noexcept
    {
        auto& stage = Open();
        if (index < stage.paragraph || index - stage.paragraph >= stage.paragraphs.size())
            Failure::FailContract(E_UNEXPECTED);
        return stage.paragraphs[index - stage.paragraph];
    }
    // The last paragraph is always the open block's: a leaf's paragraph exists before any inline or tag that reads it.
    SemanticParagraph& LastParagraph() noexcept
    {
        auto& stage = Open();
        if (stage.paragraphs.empty())
            Failure::FailContract(E_UNEXPECTED);
        return stage.paragraphs.back();
    }
    void PushParagraph(const SemanticParagraph& paragraph)
    {
        Open().paragraphs.push_back(paragraph);
    }
    void PushNavigation(const SemanticNavigation& item)
    {
        Open().navigation.push_back(item);
    }
    std::size_t DiagnosticCount() const noexcept
    {
        return stageOpen ? stages.back().diagnostic + stages.back().diagnostics.size() : totals.diagnostic;
    }
    void PushDiagnostic(const SemanticDiagnostic& diagnostic)
    {
        Open().diagnostics.push_back(diagnostic);
    }
    std::size_t HeadingCount() const noexcept
    {
        return stageOpen ? stages.back().heading + stages.back().headings.size() : totals.heading;
    }
    static bool NameUsesDisplay(SemanticRole role) noexcept
    {
        switch (role)
        {
            case SemanticRole::Paragraph:
            case SemanticRole::Heading:
            case SemanticRole::Code:
            case SemanticRole::Html:
            case SemanticRole::Metadata:
            case SemanticRole::Cell:
            case SemanticRole::Link:
            case SemanticRole::Disclosure:
            case SemanticRole::Abbreviation:
            case SemanticRole::DefinitionTerm:
            case SemanticRole::DefinitionDescription: return true;
            case SemanticRole::Document:
            case SemanticRole::Quote:
            case SemanticRole::List:
            case SemanticRole::ListItem:
            case SemanticRole::Table:
            case SemanticRole::Row:
            case SemanticRole::Image:
            case SemanticRole::Task:
            case SemanticRole::Rule:
            case SemanticRole::Footnote:
            case SemanticRole::FootnoteReference:
            case SemanticRole::FootnoteBacklink:
            case SemanticRole::Diagram:
            case SemanticRole::Math:
            case SemanticRole::Callout:
            case SemanticRole::DefinitionList: return false;
        }
        return false;
    }
    using NameSource = Detail::SemanticElementData::NameSource;
    // Close the open block: its output moves into its stage and the totals move past it.
    void CloseStage()
    {
        if (! stageOpen)
            return;
        auto& stage = stages.back();
        // A block's display never ends with a CR: whatever display the next block starts with, no CR LF straddles them.
        output.EndLineAtCr();
        // A later span may normalize a CR already emitted for a closed element. Read names from the finished display.
        for (auto& element : stage.elements)
        {
            if (element.nameSource == NameSource::Explicit)
                continue;
            const auto length = element.display.last - element.display.first;
            const auto skip   = element.nameSource == NameSource::DisplayWithoutDisclosureGlyph ? std::min(length, std::size_t{2u}) : 0u;
            element.name.assign(output.text, element.display.first - output.DisplayBase() + skip, length - skip);
        }
        for (auto& heading : stage.headings)
        {
            heading.name.assign(stage.elements[heading.element - stage.element].name);
            // An incremental build assigns slugs once the reused headings around the rebuilt ones are known.
            if (! incremental)
                heading.slug.assign(HeadingSlug(HeadingBase(heading.name)));
        }
        stage.text.swap(output.text);
        stage.spans.swap(output.spans);
        stage.runs.swap(output.runs);
        stage.spanJoins = output.spanJoins;
        stage.runJoins  = output.runJoins;
        totals.element += stage.elements.size();
        totals.paragraph += stage.paragraphs.size();
        totals.heading += stage.headings.size();
        totals.diagnostic += stage.diagnostics.size();
        totals.navigation += stage.navigation.size();
        totals.display += stage.text.size();
        totals.span += stage.spans.size() - (stage.spanJoins ? 1u : 0u);
        totals.run += stage.runs.size() - (stage.runJoins ? 1u : 0u);
        if (! stage.spans.empty())
            lastSpan = stage.spans.back();
        if (! stage.runs.empty())
            lastRun = stage.runs.back();
        if (! stage.text.empty())
            lastUnit = stage.text.back();
        const auto* extensions = document->_extensions.get();
        stage.mathsEnd         = extensions ? extensions->maths.size() : 0u;
        stage.imagesEnd        = extensions ? extensions->images.size() : 0u;
        stage.diagramsEnd      = extensions ? extensions->diagrams.size() : 0u;
        stage.recordsEnd       = extensions ? extensions->records : 0u;
        stage.candidatesEnd    = extensions ? extensions->candidates : 0u;
        stage.calloutsEnd      = callouts;
        stageOpen              = false;
    }
    // Open the next block (a top-level node, or MarkdownNoNode for the tail).
    void OpenStage(std::size_t node)
    {
        CloseStage();
        const auto& syntax = *document->_syntax;
        auto& stage        = stages.emplace_back();
        stage.node         = node;
        if (node != MarkdownNoNode)
        {
            stage.source = syntax.Nodes()[node].block.source;
            stage.kind   = syntax.Nodes()[node].block.kind;
            placements.push_back({false, stages.size() - 1u, stages.size()});
        }
        else
            stage.source = {syntax.Source().size(), syntax.Source().size()};
        stage.element        = totals.element;
        stage.paragraph      = totals.paragraph;
        stage.heading        = totals.heading;
        stage.diagnostic     = totals.diagnostic;
        stage.navigationBase = totals.navigation;
        stage.display        = totals.display;
        stage.span           = totals.span;
        stage.run            = totals.run;
        if (const auto* extensions = document->_extensions.get())
        {
            stage.maths      = extensions->maths.size();
            stage.images     = extensions->images.size();
            stage.diagrams   = extensions->diagrams.size();
            stage.records    = extensions->records;
            stage.candidates = extensions->candidates;
        }
        stage.callouts    = callouts;
        stage.htmlPending = html.valid && htmlDisplayFirst == totals.display;
        output.Start(totals.display, totals.span, lastSpan, lastRun, lastUnit);
        stageOpen = true;
    }
    std::vector<unsigned> ordinals;
    std::vector<std::size_t> footerByNode, footerOrder;
    struct Abbreviation
    {
        std::wstring_view key, title;
        std::size_t node{};
    };
    std::vector<Abbreviation> abbreviations;
    struct AbbreviationWork
    {
        Detail::SemanticValue value;
        std::size_t parent{}, cursor{};
        unsigned flags{}, heading{};
        bool longWord{};
    };
    std::unique_ptr<AbbreviationWork> abbreviationWork;
    std::size_t abbreviationCursor = 1u;
    bool abbreviationPending{};
    SoftBreakPolicy softBreakPolicy;
    std::shared_ptr<const PaperHeading> paperHeading;
    std::size_t nextFooter{};

    // Block-incremental projection (DxUi.SemanticExtensions.h for the invariants). A compatible previous publication lends
    // its unchanged leading and trailing top-level blocks; only the blocks between them are built.
    std::vector<std::size_t> topNodes; // New top-level syntax nodes in sibling order.
    std::shared_ptr<const SemanticDocument> previous;
    std::size_t reusePrefix{}, reuseSuffix{}, topCursor{}, callouts{};
    bool incremental{}, admissionRefused{};
    enum class FullBuild
    {
        NoPrevious,
        Presentation,
        Footnotes,
        References,
        FrontMatter,
        Abbreviations,
        Capacity,
        Structure
    };
    static void CountFullBuild(FullBuild cause) noexcept
    {
        auto& rich = ::DxUi::Detail::Work().rich;
        switch (cause)
        {
            case FullBuild::Presentation: ++rich.semanticFullBuildPresentation; break;
            case FullBuild::Footnotes: ++rich.semanticFullBuildFootnotes; break;
            case FullBuild::References: ++rich.semanticFullBuildReferences; break;
            case FullBuild::FrontMatter: ++rich.semanticFullBuildFrontMatter; break;
            case FullBuild::Abbreviations: ++rich.semanticFullBuildAbbreviations; break;
            case FullBuild::Capacity: ++rich.semanticFullBuildCapacity; break;
            case FullBuild::Structure: ++rich.semanticFullBuildStructure; break;
            case FullBuild::NoPrevious:
            default: ++rich.semanticFullBuildNoPrevious; break;
        }
    }
    static MarkdownRange Shift(MarkdownRange range, std::size_t delta) noexcept
    {
        // Unsigned deltas wrap: adding (new - old) moves either direction.
        return {range.first + delta, range.last + delta};
    }
    // Whether a syntax subtree contains a node of the given kind. Bounded by
    // the subtree, which is only ever an edited block.
    static bool SubtreeContains(const MarkdownSyntax& syntax, std::size_t root, MarkdownBlockKind kind)
    {
        const auto& nodes = syntax.Nodes();
        if (nodes[root].block.kind == kind)
            return true;
        std::vector<std::size_t> pending(0u);
        if (nodes[root].firstChild != MarkdownNoNode)
            pending.push_back(nodes[root].firstChild);
        while (! pending.empty())
        {
            const auto index = pending.back();
            pending.pop_back();
            if (nodes[index].block.kind == kind)
                return true;
            if (nodes[index].nextSibling != MarkdownNoNode)
                pending.push_back(nodes[index].nextSibling);
            if (nodes[index].firstChild != MarkdownNoNode)
                pending.push_back(nodes[index].firstChild);
        }
        return false;
    }
    std::size_t Objects() const noexcept
    {
        const auto* extensions = document->_extensions.get();
        return extensions ? extensions->images.size() + extensions->maths.size() + extensions->diagrams.size() : 0u;
    }
    // Where a parse stores a node: its stored block and its place in that block. Two parses hold the same subtree (records,
    // inlines, block identities) exactly when these are equal, since a stored block is immutable and shared by pointer.
    struct SyntaxOrigin
    {
        const Detail::StoredBlock* block{};
        std::size_t local{};
        bool operator==(const SyntaxOrigin&) const = default;
    };
    static SyntaxOrigin SyntaxOriginOf(const MarkdownSyntax& syntax, std::size_t node, std::size_t& hint) noexcept
    {
        const auto& storage = Detail::MarkdownSyntaxAccess::Storage(syntax);
        if (! node || node > storage.Total(Detail::StoredKind::Node))
            return {};
        const auto at = Detail::Locate(storage, Detail::StoredKind::Node, node - 1u, hint);
        return {at.block, node - 1u - at.Base(Detail::StoredKind::Node)};
    }
    // The units two texts share at their start (at most limit), compared a stored piece at a time where both texts hold the
    // range in one piece (a keystroke compares the whole document), a unit at a time across piece edges (plan item W7.1).
    static std::size_t CommonPrefix(const TextSequence& a, const TextSequence& b, std::size_t limit) noexcept
    {
        const Detail::TextUnits x(a), y(b);
        std::size_t at = 0u;
        while (at < limit)
        {
            auto chunk = std::min<std::size_t>(limit - at, 1024u);
            std::wstring_view p, q;
            while (chunk > 8u && ! (x.Piece(at, at + chunk, p) && y.Piece(at, at + chunk, q)))
                chunk /= 4u;
            if (chunk <= 8u)
            {
                // Across a piece edge: the next units one by one, then pieces again.
                for (const auto end = std::min(limit, at + 16u); at < end; ++at)
                    if (a[at] != b[at])
                        return at;
                continue;
            }
            const auto same = static_cast<std::size_t>(std::mismatch(p.begin(), p.end(), q.begin()).first - p.begin());
            at += same;
            if (same < chunk)
                return at;
        }
        return at;
    }
    // The units two texts share at their end (at most limit), compared the same way from the end.
    static std::size_t CommonSuffix(const TextSequence& a, const TextSequence& b, std::size_t limit) noexcept
    {
        const Detail::TextUnits x(a), y(b);
        std::size_t matched = 0u;
        while (matched < limit)
        {
            auto chunk = std::min<std::size_t>(limit - matched, 1024u);
            std::wstring_view p, q;
            while (chunk > 8u && ! (x.Piece(a.size() - matched - chunk, a.size() - matched, p) && y.Piece(b.size() - matched - chunk, b.size() - matched, q)))
                chunk /= 4u;
            if (chunk <= 8u)
            {
                for (const auto end = std::min(limit, matched + 16u); matched < end; ++matched)
                    if (a[a.size() - 1u - matched] != b[b.size() - 1u - matched])
                        return matched;
                continue;
            }
            const auto same = static_cast<std::size_t>(std::mismatch(p.rbegin(), p.rend(), q.rbegin()).first - p.rbegin());
            matched += same;
            if (same < chunk)
                return matched;
        }
        return matched;
    }
    void PlanReuse(std::shared_ptr<const SemanticDocument> candidate)
    {
        const auto& syntax = *document->_syntax;
        if (! candidate || ! candidate->_projection || candidate->_syntax->Profile() != syntax.Profile() ||
            candidate->_syntax->Extensions() != syntax.Extensions())
            return CountFullBuild(FullBuild::NoPrevious);
        const auto& old       = *candidate;
        const auto& oldSyntax = *old._syntax;
        const auto& oldIndex  = *old._projection;
        const bool numberedReferences =
            paperHeading && paperHeading->references && (paperHeading->appendReferences || paperHeading->citationStyle != PaperCitationStyle::Apa);
        if (numberedReferences || document->_hasPaperFigures || old._hasPaperFigures || old._sourceBlock != MarkdownNoNode ||
            document->_sourceBlock != MarkdownNoNode || oldSyntax.SourceRegion() || syntax.SourceRegion() ||
            ! Detail::SemanticExtensionAccess::SourceObjects(old).empty() || ! Detail::SemanticExtensionAccess::SourceObjects(*document).empty() ||
            ! std::ranges::equal(Detail::SemanticExtensionAccess::Disclosures(old), Detail::SemanticExtensionAccess::Disclosures(*document)))
            return CountFullBuild(FullBuild::Presentation);
        if (! syntax.Footnotes().empty() || ! syntax.FootnoteReferences().empty() || ! oldSyntax.Footnotes().empty() ||
            ! oldSyntax.FootnoteReferences().empty())
            return CountFullBuild(FullBuild::Footnotes);
        if (! Detail::SemanticExtensionAccess::AbbreviationNodes(old).empty())
            return CountFullBuild(FullBuild::Abbreviations);
        const bool definitionLists = HasMarkdownExtension(syntax.Extensions(), MarkdownExtensions::DefinitionLists);
        if (oldIndex.admissionRefused ||
            (definitionLists && oldSyntax.Nodes().size() + old.Paragraphs().size() + DefinitionListMargin > SemanticDocument::MaximumParagraphs))
            return CountFullBuild(FullBuild::Capacity);
        // Edit envelope: the unchanged prefix and suffix of the two sources.
        const auto a = oldSyntax.Source(), b = syntax.Source();
        const auto limit  = std::min(a.size(), b.size());
        const auto prefix = CommonPrefix(a, b, limit);
        const auto suffix = CommonSuffix(a, b, limit - prefix);
        const auto& nodes = syntax.Nodes();
        for (auto child = nodes[0u].firstChild; child != MarkdownNoNode; child = nodes[child].nextSibling)
            topNodes.push_back(child);
        // Pair blocks by range: identical leading blocks inside the prefix and trailing blocks inside the suffix, shifted by
        // the length change. A block whose body may not be shared (its gap keeps its own pieces, or its spans leave its
        // range) ends the pairing.
        const auto cuts     = oldIndex.Blocks();
        const auto oldCount = oldIndex.BlockCount();
        const auto newCount = topNodes.size();
        const auto delta    = b.size() - a.size();
        std::size_t leading = 0u, trailing = 0u;
        // A block is shared only when its top-level node lies at the same place of the same stored block of the parse (the
        // parser shares an unchanged block by pointer): the whole subtree, every record and every block identity, is then the
        // one the old block was built from, by construction. A parser's reparsed window, or another parser, shares nothing.
        std::size_t oldHint{}, newHint{};
        for (; leading < oldCount && leading < newCount; ++leading)
        {
            const auto cut = cuts[leading];
            if (cut.kind != nodes[topNodes[leading]].block.kind || cut.source != nodes[topNodes[leading]].block.source || cut.source.last > prefix ||
                ! oldIndex.Body(leading)->shareable || SyntaxOriginOf(oldSyntax, cut.node, oldHint) != SyntaxOriginOf(syntax, topNodes[leading], newHint))
                break;
        }
        for (; trailing < oldCount - leading && trailing < newCount - leading; ++trailing)
        {
            const auto cut  = cuts[oldCount - 1u - trailing];
            const auto node = nodes[topNodes[newCount - 1u - trailing]];
            if (cut.kind != node.block.kind || cut.source.first < a.size() - suffix || Shift(cut.source, delta) != node.block.source ||
                ! oldIndex.Body(oldCount - 1u - trailing)->shareable ||
                SyntaxOriginOf(oldSyntax, cut.node, oldHint) != SyntaxOriginOf(syntax, topNodes[newCount - 1u - trailing], newHint))
                break;
        }
        // Constructs with document-wide effect in an edited block rebuild everything.
        for (auto index = leading; index < oldCount - trailing; ++index)
        {
            const auto node = cuts[index].node;
            if (SubtreeContains(oldSyntax, node, MarkdownBlockKind::ReferenceDefinition))
                return CountFullBuild(FullBuild::References);
            if (SubtreeContains(oldSyntax, node, MarkdownBlockKind::FrontMatter))
                return CountFullBuild(FullBuild::FrontMatter);
        }
        for (auto index = leading; index < newCount - trailing; ++index)
        {
            if (SubtreeContains(syntax, topNodes[index], MarkdownBlockKind::ReferenceDefinition))
                return CountFullBuild(FullBuild::References);
            if (SubtreeContains(syntax, topNodes[index], MarkdownBlockKind::FrontMatter))
                return CountFullBuild(FullBuild::FrontMatter);
        }
        if (abbreviationPending)
        {
            for (auto index = leading; index < newCount - trailing && abbreviations.empty(); ++index)
                PrepareAbbreviation(topNodes[index]);
            if (! abbreviations.empty())
            {
                abbreviations.clear();
                document->_extensions->abbreviationNodes.clear();
                return CountFullBuild(FullBuild::Abbreviations);
            }
        }
        abbreviationPending          = false;
        previous                     = std::move(candidate);
        reusePrefix                  = leading;
        reuseSuffix                  = trailing;
        incremental                  = true;
        document->_hasPropertiesBody = previous->_hasPropertiesBody;
    }
    // Abandon reuse and build from the beginning, counting why.
    void RestartFull(FullBuild cause)
    {
        CountFullBuild(cause);
        incremental = false;
        previous.reset();
        auto& value              = *document;
        value._hasCallouts       = false;
        value._hasPropertiesBody = false;
        if (value._extensions)
        {
            auto& extensions = *value._extensions;
            extensions.diagrams.clear();
            extensions.maths.clear();
            extensions.diagnostics.clear();
            extensions.images.clear();
            extensions.abbreviationNodes.clear();
            extensions.candidates = extensions.records = 0u;
        }
        stages.clear();
        stageOpen = false;
        placements.clear();
        totals = {};
        lastSpan.reset();
        lastRun.reset();
        lastUnit        = 0u;
        hasDocument     = false;
        documentElement = {};
        documentTail    = MarkdownNoNode;
        bytesCopied     = 0u;
        slugOverrides.clear();
        sharedPrefix = sharedSuffix = suffixDisplay = 0u;
        output.Start(0u, 0u, std::nullopt, std::nullopt, 0u);
        visits.clear();
        visits.push_back({});
        std::ranges::fill(ordinals, 0u);
        headingCache.reset();
        abbreviations.clear();
        abbreviationWork.reset();
        abbreviationCursor  = 1u;
        abbreviationPending = HasMarkdownExtension(value._syntax->Extensions(), MarkdownExtensions::Abbreviations);
        diagram.reset();
        html.Reset();
        htmlDisplayFirst = 0u;
        normalized.text.clear();
        normalized.units.clear();
        topNodes.clear();
        reusePrefix = reuseSuffix = topCursor = callouts = 0u;
        admissionRefused                                 = false;
    }
    void RecordCut(std::size_t node)
    {
        OpenStage(node);
    }
    // A shared suffix continues exactly where the rebuilt blocks stop only if the boundary state it was built after is the
    // same.
    bool SameBoundary(std::size_t oldBlock) const
    {
        const auto cut = previous->_projection->Blocks()[oldBlock];
        if (cut.htmlPending || (html.valid && htmlDisplayFirst == output.Size()))
            return false;
        if (output.Empty())
            return cut.display == 0u;
        const auto display = previous->Map().Display(); // Read by unit.
        const wchar_t unit = output.Back();
        return cut.display != 0u && display[cut.display - 1u] == (unit == L'\r' ? L'\n' : unit); // CloseStage normalizes a trailing CR.
    }
    static constexpr std::size_t DefinitionListMargin = 64u; // Reserve plus the 17-line maximum, with room.
#ifdef _DEBUG
    // Debug proof of the reuse invariant: the paired syntax subtrees are equal apart from the uniform source shift and
    // node index offset.
    bool ReusedSubtreeMatches(std::size_t oldRoot, std::size_t newRoot, std::size_t sourceDelta) const
    {
        const auto& oldSyntax = *previous->_syntax;
        const auto& newSyntax = *document->_syntax;
        std::vector<std::pair<std::size_t, std::size_t>> pending(1u, {oldRoot, newRoot});
        while (! pending.empty())
        {
            const auto [left, right] = pending.back();
            pending.pop_back();
            const auto a = oldSyntax.Nodes()[left];
            const auto b = newSyntax.Nodes()[right];
            if (a.block.kind != b.block.kind || Shift(a.block.source, sourceDelta) != b.block.source ||
                Shift(a.block.content, sourceDelta) != b.block.content || a.block.heading != b.block.heading || a.block.closed != b.block.closed ||
                a.lines.size() != b.lines.size() || a.listStart != b.listStart || a.listMarker != b.listMarker || a.tight != b.tight || a.task != b.task ||
                a.alignment != b.alignment || a.tableHeader != b.tableHeader || (a.firstChild == MarkdownNoNode) != (b.firstChild == MarkdownNoNode) ||
                (left != oldRoot && (a.nextSibling == MarkdownNoNode) != (b.nextSibling == MarkdownNoNode)))
                return false;
            for (auto x = a.firstInline, y = b.firstInline; x != MarkdownNoNode || y != MarkdownNoNode;)
            {
                if (x == MarkdownNoNode || y == MarkdownNoNode || ! ReusedInlineMatches(x, y, sourceDelta))
                    return false;
                x = oldSyntax.Inlines()[x].nextSibling;
                y = newSyntax.Inlines()[y].nextSibling;
            }
            if (left != oldRoot && a.nextSibling != MarkdownNoNode)
                pending.push_back({a.nextSibling, b.nextSibling});
            if (a.firstChild != MarkdownNoNode)
                pending.push_back({a.firstChild, b.firstChild});
        }
        return true;
    }
    bool ReusedInlineMatches(std::size_t left, std::size_t right, std::size_t sourceDelta) const
    {
        const auto a = previous->_syntax->Inlines()[left];
        const auto b = document->_syntax->Inlines()[right];
        if (a.kind != b.kind || Shift(a.source, sourceDelta) != b.source || a.value != b.value || a.destination != b.destination || a.title != b.title ||
            a.wiki != b.wiki || (a.firstChild == MarkdownNoNode) != (b.firstChild == MarkdownNoNode))
            return false;
        for (auto x = a.firstChild, y = b.firstChild; x != MarkdownNoNode || y != MarkdownNoNode;)
        {
            if (x == MarkdownNoNode || y == MarkdownNoNode || ! ReusedInlineMatches(x, y, sourceDelta))
                return false;
            x = previous->_syntax->Inlines()[x].nextSibling;
            y = document->_syntax->Inlines()[y].nextSibling;
        }
        return true;
    }
#endif
    // Take old blocks [oldFirst, oldLast) of the previous publication as new top-level blocks starting at topNodes[newFirst]:
    // nothing of them is copied, the index refers to their bodies. One indivisible event. False when the build restarted
    // or failed instead.
    bool ShareBlocks(std::size_t oldFirst, std::size_t oldLast, std::size_t newFirst, bool trailing)
    {
        CloseStage();
        const auto& old           = *previous;
        const auto& oldIndex      = *old._projection;
        const auto oldCuts        = oldIndex.Blocks();
        const auto from           = oldCuts[oldFirst];
        const auto to             = oldCuts[oldLast];
        const auto& newNodes      = document->_syntax->Nodes();
        const auto sourceDelta    = newNodes[topNodes[newFirst]].block.source.first - from.source.first;
        const auto* oldExtensions = old._extensions.get();
        // Admission: equal to what a fresh build would accept or refuse.
        if (to.element - from.element > SemanticDocument::MaximumElements - ElementCount() ||
            to.paragraph - from.paragraph > SemanticDocument::MaximumParagraphs - ParagraphCount())
        {
            capacityExceeded = true;
            return false;
        }
        if (trailing)
        {
            const auto* extensions     = document->_extensions.get();
            const auto records         = (extensions ? extensions->records : 0u) + (to.records - from.records);
            const auto candidates      = (extensions ? extensions->candidates : 0u) + (to.candidates - from.candidates);
            const auto objects         = Objects() + (to.maths - from.maths) + (to.images - from.images) + (to.diagrams - from.diagrams);
            const bool definitionLists = HasMarkdownExtension(document->_syntax->Extensions(), MarkdownExtensions::DefinitionLists);
            if (admissionRefused || objects > Detail::SemanticExtensions::MaximumObjects || records > Detail::SemanticExtensions::MaximumRecords ||
                candidates > Detail::SemanticExtensions::MaximumObjects ||
                (definitionLists && newNodes.size() + ParagraphCount() + (oldCuts[oldIndex.BlockCount()].paragraph - from.paragraph) + DefinitionListMargin >
                                        SemanticDocument::MaximumParagraphs))
            {
                RestartFull(FullBuild::Capacity);
                return false;
            }
        }
        else if (HasMarkdownExtension(document->_syntax->Extensions(), MarkdownExtensions::DefinitionLists) &&
                 newNodes.size() + to.paragraph + DefinitionListMargin > SemanticDocument::MaximumParagraphs)
        {
            RestartFull(FullBuild::Capacity);
            return false;
        }
        const auto displayDelta = totals.display - from.display;
        const auto elementDelta = totals.element - from.element;
        if (trailing)
            suffixDisplay = totals.display;
        // Bases of the shared range in the old index, and its first and last pieces in new coordinates.
        const auto first = oldIndex.AtBlock(oldFirst), last = oldIndex.AtBlock(oldLast);
        const auto shiftSpan = [&](const Detail::SemanticBlockRef& ref, const DisplaySpan& piece)
        {
            DisplaySpan span = piece;
            span.display     = Shift(span.display, ref.base[Detail::BaseDisplay] + displayDelta);
            span.source      = {ref.Source(span.source.first) + sourceDelta, ref.Source(span.source.last) + sourceDelta};
            return span;
        };
        // The merged spans and runs the range adds: its starts, re-judged at its first piece against the new predecessor.
        std::optional<DisplaySpan> firstSpan;
        std::optional<StyleRun> firstRun;
        bool oldSpanJoins = false, oldRunJoins = false;
        for (auto at = first; at.entry && at.block < oldLast && ! firstSpan; at = oldIndex.Next(at))
        {
            const auto& body = *at.entry->body;
            if (body.spans.empty())
                continue;
            firstSpan = shiftSpan(at, body.spans.front());
            firstRun  = StyleRun{body.runs.front().start + at.base[Detail::BaseDisplay] + displayDelta, 0u, body.runs.front().flags, body.runs.front().heading};
            oldSpanJoins = at.entry->spanJoins;
            oldRunJoins  = at.entry->runJoins;
        }
        const bool newSpanJoins = firstSpan && lastSpan && Detail::SpanContinues(*lastSpan, *firstSpan);
        const bool newRunJoins  = firstRun && lastRun && lastRun->flags == firstRun->flags && lastRun->heading == firstRun->heading;
        const auto spanStarts   = last.base[Detail::BaseSpan] - first.base[Detail::BaseSpan] + (oldSpanJoins ? 1u : 0u) - (newSpanJoins ? 1u : 0u);
        const auto runStarts    = last.base[Detail::BaseRun] - first.base[Detail::BaseRun] + (oldRunJoins ? 1u : 0u) - (newRunJoins ? 1u : 0u);
        if (totals.span + spanStarts > SourceDisplayMap::MaximumSpans)
        {
            capacityExceeded = true;
            return false;
        }
        // Document-level objects of the range (at most MaximumObjects in all): shifted copies.
        if (oldExtensions && (to.maths != from.maths || to.images != from.images || to.diagrams != from.diagrams || to.candidates != from.candidates))
        {
            auto& extensions = Extensions();
            for (auto index = from.maths; index < to.maths; ++index)
            {
                auto formula = oldExtensions->maths[index];
                formula.element += elementDelta;
                extensions.maths.push_back(std::move(formula));
                bytesCopied += sizeof(Detail::SemanticExtensions::Formula);
            }
            for (auto index = from.images; index < to.images; ++index)
            {
                extensions.images.push_back(oldExtensions->images[index] + elementDelta);
                bytesCopied += sizeof(std::size_t);
            }
            for (auto index = from.diagrams; index < to.diagrams; ++index)
            {
                auto graph = oldExtensions->diagrams[index];
                graph.element += elementDelta;
                graph.display = Shift(graph.display, displayDelta);
                for (auto& unit : graph.bodyUnits)
                    unit.source = Shift(unit.source, sourceDelta);
                graph.sourceEnd += sourceDelta;
                // A fresh build parses the body at the new syntax revision; the copied model carries it too (bounded by the
                // diagram admission).
                if (graph.graph && graph.graph->revision != document->_syntax->Revision())
                {
                    auto model      = std::make_shared<Detail::FlowchartModel>(*graph.graph);
                    model->revision = document->_syntax->Revision();
                    graph.graph     = std::move(model);
                }
                bytesCopied += sizeof(Detail::SemanticDiagram) + graph.bodyUnits.size() * sizeof(Detail::SemanticValueUnit);
                extensions.diagrams.push_back(std::move(graph));
            }
            extensions.records += to.records - from.records;
            extensions.candidates += to.candidates - from.candidates;
        }
        // The range's last pieces become the predecessor of whatever follows.
        for (auto at = oldIndex.AtBlock(oldLast - 1u); at.entry && at.block >= oldFirst; at = oldIndex.Previous(at))
        {
            const auto& body = *at.entry->body;
            if (body.spans.empty())
                continue;
            lastSpan       = shiftSpan(at, body.spans.back());
            const auto run = body.runs.back();
            lastRun        = StyleRun{run.start + at.base[Detail::BaseDisplay] + displayDelta, run.length, run.flags, run.heading};
            lastUnit       = body.display.back();
            break;
        }
        totals.element += to.element - from.element;
        totals.paragraph += to.paragraph - from.paragraph;
        totals.heading += to.heading - from.heading;
        totals.diagnostic += to.diagnostics - from.diagnostics;
        totals.navigation += last.base[Detail::BaseNavigation] - first.base[Detail::BaseNavigation];
        totals.display += to.display - from.display;
        totals.span += spanStarts;
        totals.run += runStarts;
        // The output continues after the shared range (its size and last unit judge the next boundary).
        output.Start(totals.display, totals.span, lastSpan, lastRun, lastUnit);
        placements.push_back({true, oldFirst, oldLast});
        if (trailing)
            sharedSuffix = oldLast - oldFirst;
        else
            sharedPrefix = oldLast;
        callouts += to.callouts - from.callouts;
        document->_hasCallouts = callouts != 0u;
        ::DxUi::Detail::Work().rich.semanticBlocksReused += oldLast - oldFirst;
        return true;
    }
    // The block identity a shared element must still have: its own syntax node's, or for a task marker the owning list
    // item's (parent: the element it hangs from, read from the same publication).
    std::uint64_t ReusedIdentity(const SemanticElement& element, const SemanticElement* parent) const noexcept
    {
        const auto& nodes = document->_syntax->Nodes();
        if (element.role != SemanticRole::Task)
            return element.syntaxNode < nodes.size() ? nodes[element.syntaxNode].identity : 0u;
        if (! parent)
            return 0u;
        for (auto node = parent->syntaxNode; node < nodes.size(); node = nodes[node].parent)
            if (nodes[node].block.kind == MarkdownBlockKind::ListItem)
                return nodes[node].identity;
        return 0u;
    }
    // Called for each top-level visit. False when the visit is consumed by a shared block range (or the build restarted).
    bool TopLevel(Visit& visit)
    {
        if (incremental)
        {
            const auto oldCount = previous->_projection->BlockCount();
            if (topCursor == 0u && reusePrefix)
            {
                if (! ShareBlocks(0u, reusePrefix, 0u, false))
                    return false;
                topCursor = reusePrefix;
                if (topCursor == topNodes.size())
                    return false;
                visit.node = topNodes[topCursor];
            }
            if (reuseSuffix && topCursor == topNodes.size() - reuseSuffix)
            {
                if (SameBoundary(oldCount - reuseSuffix))
                {
                    if (ShareBlocks(oldCount - reuseSuffix, oldCount, topCursor, true))
                        topCursor = topNodes.size();
                    return false;
                }
                --reuseSuffix;
            }
        }
        RecordCut(visit.node);
        ++topCursor;
        return true;
    }
    // Incremental slugs: when the rebuilt blocks hold the same heading bases as before, every slug is unchanged; otherwise
    // replay them all in order. A shared block whose slugs change gets a new slug table; its body stays shared.
    std::vector<std::pair<std::size_t, std::shared_ptr<const Detail::SemanticSlugs>>> slugOverrides; // Old block, its new slugs.
    void FinishHeadings()
    {
        if (! incremental)
            return;
        const auto oldCuts  = previous->_projection->Blocks();
        const auto oldCount = previous->_projection->BlockCount();
        const auto oldFirst = oldCuts[reusePrefix].heading, oldLast = oldCuts[oldCount - reuseSuffix].heading;
        std::vector<Detail::SemanticHeadingData*> rebuilt(0u);
        for (auto& stage : stages)
            if (stage.node != MarkdownNoNode)
                for (auto& heading : stage.headings)
                    rebuilt.push_back(&heading);
        const auto oldHeadings = previous->Headings();
        bool same              = oldLast - oldFirst == rebuilt.size();
        for (std::size_t index = 0u; same && index < rebuilt.size(); ++index)
            same = HeadingBase(oldHeadings[oldFirst + index].name) == HeadingBase(rebuilt[index]->name);
        if (same)
        {
            for (std::size_t index = 0u; index < rebuilt.size(); ++index)
                rebuilt[index]->slug.assign(oldHeadings[oldFirst + index].slug);
            return;
        }
        headingCache.reset();
        const auto& oldIndex = *previous->_projection;
        for (const auto& placement : placements)
        {
            if (! placement.shared)
            {
                for (auto& heading : stages[placement.first].headings)
                    heading.slug = HeadingSlug(HeadingBase(heading.name));
                continue;
            }
            for (auto block = placement.first; block < placement.last; ++block)
            {
                const auto ref   = oldIndex.AtBlock(block);
                const auto count = ref.entry->body->headings.size();
                if (! count)
                    continue;
                auto slugs   = std::make_shared<Detail::SemanticSlugs>();
                bool changed = false;
                for (std::size_t local = 0u; local < count; ++local)
                {
                    const auto heading = oldHeadings[ref.base[Detail::BaseHeading] + local];
                    const auto slug    = HeadingSlug(HeadingBase(heading.name));
                    changed            = changed || slug != heading.slug;
                    slugs->text.append(slug);
                    slugs->ends.push_back(static_cast<std::uint32_t>(slugs->text.size()));
                }
                if (changed)
                {
                    bytesCopied += slugs->text.size() * sizeof(wchar_t) + slugs->ends.size() * sizeof(std::uint32_t);
                    slugOverrides.emplace_back(block, std::move(slugs));
                }
            }
        }
    }
    static bool AbbreviationCharacter(wchar_t value) noexcept
    {
        return (value >= L'A' && value <= L'Z') || (value >= L'a' && value <= L'z') || (value >= L'0' && value <= L'9');
    }
    void PrepareAbbreviation(std::size_t index)
    {
        const auto& node = document->_syntax->Nodes()[index];
        if (node.parent != 0u || node.block.kind != MarkdownBlockKind::Paragraph || node.lines.size() != 1u || node.lines.front().leadingSpaces)
            return;
        const auto source = document->_syntax->Source();
        auto line         = node.lines.front().source;
        while (line.last > line.first && (source[line.last - 1u] == L'\r' || source[line.last - 1u] == L'\n'))
            --line.last;
        if (line.last - line.first > 580u)
            return;
        const auto text = document->_syntax->SliceInBlock(line); // One content line of a paragraph.
        if (! text.starts_with(L"*["))
            return;
        const auto close = text.find(L"]:", 2u);
        if (close == text.npos || close == 2u || close - 2u > 64u)
            return;
        const auto key = text.substr(2u, close - 2u);
        if (! std::ranges::all_of(key, AbbreviationCharacter))
            return;
        auto first = close + 2u;
        if (first == text.size() || (text[first] != L' ' && text[first] != L'\t'))
            return;
        while (first < text.size() && (text[first] == L' ' || text[first] == L'\t'))
            ++first;
        auto last = text.size();
        while (last > first && (text[last - 1u] == L' ' || text[last - 1u] == L'\t'))
            --last;
        const auto title = text.substr(first, last - first);
        if (first == last || last - first > 512u || title.find_first_of(L"<>") != title.npos ||
            std::ranges::any_of(title, [](wchar_t value) { return value < 0x20 || (value >= 0x7f && value <= 0x9f); }) ||
            std::ranges::any_of(abbreviations, [&](const auto& value) { return value.key == key; }))
            return;
        abbreviations.push_back({key, title, index});
        Extensions().abbreviationNodes.push_back(index);
    }
    void AdvanceAbbreviationText()
    {
        auto& work        = *abbreviationWork;
        const auto& value = work.value;
        auto emitUnit     = [&](std::size_t index)
        {
            const auto& unit = value.units[index];
            output.Emit(std::wstring_view(value.text).substr(index, 1u),
                        unit.source,
                        unit.generated     ? DisplaySpanKind::Generated
                        : unit.transformed ? DisplaySpanKind::Transformed
                                           : DisplaySpanKind::Source,
                        work.flags,
                        work.heading);
        };
        std::size_t budget = 256u;
        while (work.cursor < value.text.size() && budget)
        {
            const auto first = work.cursor;
            if (work.longWord)
            {
                if (AbbreviationCharacter(value.text[first]))
                {
                    emitUnit(first);
                    ++work.cursor;
                    --budget;
                    continue;
                }
                work.longWord = false;
            }
            if (! AbbreviationCharacter(value.text[first]))
            {
                emitUnit(first);
                ++work.cursor;
                --budget;
                continue;
            }
            auto last = first + 1u;
            while (last < value.text.size() && last - first <= 64u && AbbreviationCharacter(value.text[last]))
                ++last;
            if (last - first > 64u)
            {
                work.longWord = true;
                continue;
            }
            if (last - first > budget && budget != 256u)
                break;
            const auto word  = std::wstring_view(value.text).substr(first, last - first);
            const auto found = std::lower_bound(abbreviations.begin(), abbreviations.end(), word, [](const auto& item, auto key) { return item.key < key; });
            bool exact       = found != abbreviations.end() && found->key == word;
            for (auto index = first; exact && index < last; ++index)
                exact = ! value.units[index].generated && ! value.units[index].transformed &&
                        value.units[index].source.last == value.units[index].source.first + 1u &&
                        (index == first || value.units[index - 1u].source.last == value.units[index].source.first);
            if (exact)
            {
                const auto raw      = MarkdownRange{value.units[first].source.first, value.units[last - 1u].source.last};
                const auto source   = document->_syntax->Source();
                const auto boundary = [](wchar_t character) noexcept
                {
                    return character < 0x80 && ! AbbreviationCharacter(character) &&
                           std::wstring_view(L"*_`[]<>\\~^+=").find(character) == std::wstring_view::npos;
                };
                exact = (raw.first == 0u || boundary(source[raw.first - 1u])) && (raw.last == source.size() || boundary(source[raw.last]));
            }
            if (exact)
            {
                const auto raw     = MarkdownRange{value.units[first].source.first, value.units[last - 1u].source.last};
                const auto element = Element(SemanticRole::Abbreviation, raw, work.parent);
                if (element == MarkdownNoNode)
                    return;
                output.Emit(word, raw, DisplaySpanKind::Source, work.flags, work.heading);
                CloseElement(element);
                ElementAt(element).title.assign(found->title);
            }
            else
                for (auto index = first; index < last; ++index)
                    emitUnit(index);
            work.cursor = last;
            budget -= last - first;
        }
        if (work.cursor == value.text.size())
            abbreviationWork.reset();
    }
    struct CalloutHeader
    {
        MarkdownRange marker, label;
        std::size_t paragraph{}, skipUntil{};
        bool foldable{}, expanded{};
        CalloutTone tone{};
        std::wstring_view defaultLabel;
    };
    std::optional<CalloutHeader> FindCallout(const MarkdownNode& quote) const
    {
        if (document->_syntax->Profile() != MarkdownProfile::RichMarkdown || quote.block.kind != MarkdownBlockKind::BlockQuote ||
            quote.firstChild == MarkdownNoNode)
            return std::nullopt;
        const auto& nodes     = document->_syntax->Nodes();
        const auto& paragraph = nodes[quote.firstChild];
        if (paragraph.block.kind != MarkdownBlockKind::Paragraph)
            return std::nullopt;
        const auto source = document->_syntax->Source();
        const auto first  = paragraph.block.content.first;
        auto end          = source.find_first_of(L"\r\n", first);
        if (end == source.npos || end > paragraph.block.source.last)
            end = paragraph.block.source.last;
        if (end <= first || end - first > 512u)
            return std::nullopt;
        auto line = document->_syntax->SliceInBlock({first, end}); // Inside the quote's first paragraph.
        if (! line.starts_with(L"[!"))
            return std::nullopt;
        const auto close = line.find(L']', 2u);
        if (close == line.npos)
            return std::nullopt;
        const auto kind                     = line.substr(2u, close - 2u);
        constexpr std::wstring_view kinds[] = {L"note",
                                               L"tip",
                                               L"important",
                                               L"warning",
                                               L"stop",
                                               L"caution",
                                               L"info",
                                               L"information",
                                               L"todo",
                                               L"success",
                                               L"question",
                                               L"failure",
                                               L"danger",
                                               L"bug",
                                               L"example",
                                               L"quote"};
        if (std::ranges::none_of(kinds, [&](auto value) { return Detail::HtmlName(kind, value); }))
            return std::nullopt;
        auto cursor   = close + 1u;
        bool foldable = false, expanded = true;
        if (cursor < line.size() && (line[cursor] == L'+' || line[cursor] == L'-'))
        {
            foldable = true;
            expanded = line[cursor++] == L'+';
        }
        if (cursor < line.size() && line[cursor] != L' ' && line[cursor] != L'\t')
            return std::nullopt;
        while (cursor < line.size() && (line[cursor] == L' ' || line[cursor] == L'\t'))
            ++cursor;
        auto titleEnd = line.size();
        while (titleEnd > cursor && (line[titleEnd - 1u] == L' ' || line[titleEnd - 1u] == L'\t'))
            --titleEnd;
        const auto label = cursor < titleEnd ? MarkdownRange{first + cursor, first + titleEnd} : MarkdownRange{first + 2u, first + close};
        const auto title = document->_syntax->SliceInBlock(label);
        if (title.size() > 256u || title.find_first_of(L"*_`[]<>\\~^$=+") != title.npos)
            return std::nullopt;
        auto skip = end;
        if (skip < source.size() && source[skip] == L'\r')
            ++skip;
        if (skip < source.size() && source[skip] == L'\n')
            ++skip;
        // Never hide the leading part of a cross-line inline object/style.
        const auto& inlines = document->_syntax->Inlines();
        for (auto item = paragraph.firstInline; item != MarkdownNoNode; item = inlines[item].nextSibling)
            if (inlines[item].source.first < skip && inlines[item].source.last > skip)
                return std::nullopt;
        auto tone = CalloutTone::Default;
        std::wstring_view defaultLabel;
        if (Detail::HtmlName(kind, L"note"))
        {
            tone         = CalloutTone::Note;
            defaultLabel = L"Note";
        }
        else if (Detail::HtmlName(kind, L"warning"))
        {
            tone         = CalloutTone::Warning;
            defaultLabel = L"Warning";
        }
        else if (Detail::HtmlName(kind, L"stop"))
        {
            tone         = CalloutTone::Stop;
            defaultLabel = L"Stop";
        }
        else if (Detail::HtmlName(kind, L"info") || Detail::HtmlName(kind, L"information"))
        {
            tone         = CalloutTone::Information;
            defaultLabel = L"Information";
        }
        return CalloutHeader{{first, end}, label, quote.firstChild, skip, foldable, expanded, tone, cursor < titleEnd ? std::wstring_view{} : defaultLabel};
    }
    std::size_t Footer(std::size_t node) const noexcept
    {
        return footerByNode.empty() ? MarkdownNoNode : footerByNode[node];
    }
    static std::wstring Number(std::size_t number, bool superscript = false)
    {
        constexpr std::wstring_view superscripts = L"\u2070\u00b9\u00b2\u00b3\u2074\u2075\u2076\u2077\u2078\u2079";
        std::array<wchar_t, 32u> digits{};
        auto cursor = digits.data() + digits.size();
        do
        {
            const auto digit = number % 10u;
            *--cursor        = superscript ? superscripts[digit] : static_cast<wchar_t>(L'0' + digit);
            number /= 10u;
        } while (number);
        return std::wstring(cursor, digits.data() + digits.size());
    }
    std::wstring_view Label(AccessibilityTextId id) const noexcept
    {
        return AccessibilityLabels::Text(document->_labels.get(), id);
    }
    std::wstring NamedNumber(AccessibilityTextId id, std::size_t number, std::size_t second = 0u) const
    {
        return AccessibilityLabels::Number(document->_labels.get(), id, number, second);
    }
    static std::wstring NumberLabel(std::wstring_view prefix, std::size_t number, std::wstring_view suffix = {})
    {
        std::wstring text(prefix);
        text.append(Number(number)).append(suffix);
        // Explicit fallible copy: rvalue operator+ may move an allocating MSVC
        // Debug iterator proxy through a noexcept standard-library function.
        return std::wstring(text);
    }

    std::size_t Element(SemanticRole role, MarkdownRange source, std::size_t parent, std::uint64_t identity = 0u)
    {
        if (ElementCount() == SemanticDocument::MaximumElements)
        {
            capacityExceeded = true;
            return MarkdownNoNode;
        }
        const auto index = ElementCount();
        if (! hasDocument)
        {
            documentElement = {};
            documentTail    = MarkdownNoNode;
            hasDocument     = true;
        }
        else
        {
            Open().elements.emplace_back();
            Open().tails.push_back(MarkdownNoNode);
        }
        ++DxUi::Detail::Work().rich.elementsBuilt;
        auto& element         = ElementAt(index);
        element.role          = role;
        element.source        = source;
        element.display       = {output.Size(), output.Size()};
        element.parent        = parent;
        element.blockIdentity = identity;
        if (parent != MarkdownNoNode)
        {
            auto& tail = TailAt(parent);
            // A top-level element follows the previous one, which an earlier block holds: the index links them when read.
            if (tail == MarkdownNoNode)
                ElementAt(parent).firstChild = index;
            else if (parent != 0u || tail >= Open().element)
                ElementAt(tail).nextSibling = index;
            tail = index;
        }
        return index;
    }
    static SemanticRole BlockRole(MarkdownBlockKind kind)
    {
        switch (kind)
        {
            case MarkdownBlockKind::Document: return SemanticRole::Document;
            case MarkdownBlockKind::BlockQuote: return SemanticRole::Quote;
            case MarkdownBlockKind::List: return SemanticRole::List;
            case MarkdownBlockKind::ListItem: return SemanticRole::ListItem;
            case MarkdownBlockKind::AtxHeading:
            case MarkdownBlockKind::SetextHeading: return SemanticRole::Heading;
            case MarkdownBlockKind::FencedCode:
            case MarkdownBlockKind::SourceEditor:
            case MarkdownBlockKind::FootnoteDefinition:
            case MarkdownBlockKind::IndentedCode: return SemanticRole::Code;
            case MarkdownBlockKind::HtmlBlock: return SemanticRole::Html;
            case MarkdownBlockKind::FrontMatter: return SemanticRole::Metadata;
            case MarkdownBlockKind::Table: return SemanticRole::Table;
            case MarkdownBlockKind::TableRow: return SemanticRole::Row;
            case MarkdownBlockKind::TableCell: return SemanticRole::Cell;
            case MarkdownBlockKind::ThematicBreak: return SemanticRole::Rule;
            case ::DxUi::RichText::MarkdownBlockKind::BlankLine:
            case ::DxUi::RichText::MarkdownBlockKind::Paragraph:
            case ::DxUi::RichText::MarkdownBlockKind::ReferenceDefinition:
            default: return SemanticRole::Paragraph;
        }
    }
    static bool Leaf(MarkdownBlockKind kind) noexcept
    {
        switch (kind)
        {
            case MarkdownBlockKind::Paragraph:
            case MarkdownBlockKind::AtxHeading:
            case MarkdownBlockKind::SetextHeading:
            case MarkdownBlockKind::FencedCode:
            case MarkdownBlockKind::SourceEditor:
            case MarkdownBlockKind::IndentedCode:
            case MarkdownBlockKind::HtmlBlock:
            case MarkdownBlockKind::FrontMatter:
            case MarkdownBlockKind::FootnoteDefinition:
            case MarkdownBlockKind::TableCell:
            case MarkdownBlockKind::ThematicBreak: return true;
            case ::DxUi::RichText::MarkdownBlockKind::BlankLine:
            case ::DxUi::RichText::MarkdownBlockKind::BlockQuote:
            case ::DxUi::RichText::MarkdownBlockKind::Document:
            case ::DxUi::RichText::MarkdownBlockKind::List:
            case ::DxUi::RichText::MarkdownBlockKind::ListItem:
            case ::DxUi::RichText::MarkdownBlockKind::ReferenceDefinition:
            case ::DxUi::RichText::MarkdownBlockKind::Table:
            case ::DxUi::RichText::MarkdownBlockKind::TableRow:
            default: return false;
        }
    }
    std::wstring HeadingBase(std::wstring_view name) const
    {
        const auto folded = Detail::NormalizeMarkdownLabel(name, document->_syntax->Profile());
        std::wstring base(0u, L' ');
        for (const auto unit : folded)
        {
            if (unit == L' ')
                base.push_back(L'-');
            else if (unit != L'\ufffc' && (unit >= 128u || (unit >= L'a' && unit <= L'z') || (unit >= L'0' && unit <= L'9') || unit == L'_' || unit == L'-'))
                base.push_back(unit);
        }
        if (base.empty())
            base = L"section";
        return base;
    }
    // Slugs depend on every earlier heading, in document order.
    std::wstring HeadingSlug(const std::wstring& base)
    {
        if (! headingCache)
            headingCache = std::make_unique<HeadingCache>();
        auto [position, inserted] = headingCache->suffixes.try_emplace(base, 1u);
        static_cast<void>(inserted);
        std::wstring slug(base);
        while (headingCache->used.contains(slug))
        {
            slug.assign(base);
            slug.push_back(L'-');
            slug.append(Number(position->second++));
        }
        headingCache->used.insert(slug);
        return slug;
    }
    void RecordHeading(std::size_t index)
    {
        const auto& element = ElementAt(index);
        auto& heading       = Open().headings.emplace_back();
        heading.element     = index;
        heading.level       = element.heading;
        heading.source      = element.source;
        heading.target = element.syntaxNode < document->_syntax->Nodes().size() ? document->_syntax->Nodes()[element.syntaxNode].block.content : element.source;
    }
    void CloseElement(std::size_t index, NameSource nameSource = NameSource::Display)
    {
        auto& element        = ElementAt(index);
        element.display.last = output.Size();
        if (NameUsesDisplay(element.role))
            element.nameSource = nameSource;
        if (element.role == SemanticRole::Heading)
            RecordHeading(index);
    }
    std::wstring ImageAlternative(const MarkdownInline& image)
    {
        if (image.wiki && image.firstChild == MarkdownNoNode)
            return std::wstring(image.value);
        std::wstring result(0u, L' ');
        std::vector<std::size_t> pending(0u);
        if (image.firstChild != MarkdownNoNode)
            pending.push_back(image.firstChild);
        const auto& inlines = document->_syntax->Inlines();
        while (! pending.empty())
        {
            const auto index = pending.back();
            pending.pop_back();
            const auto& node = inlines[index];
            if (node.nextSibling != MarkdownNoNode)
                pending.push_back(node.nextSibling);
            if (node.firstChild != MarkdownNoNode)
                pending.push_back(node.firstChild);
            else if (node.kind == MarkdownInlineKind::SoftBreak || node.kind == MarkdownInlineKind::HardBreak)
            {
                if (result.size() == SourceDisplayMap::MaximumDisplayUnits)
                {
                    capacityExceeded = true;
                    return std::wstring(0u, L' ');
                }
                result.push_back(L' ');
            }
            else
            {
                if (node.value.size() > SourceDisplayMap::MaximumDisplayUnits - result.size())
                {
                    capacityExceeded = true;
                    return std::wstring(0u, L' ');
                }
                result.append(node.value);
            }
        }
        return std::wstring(result);
    }
    void CompleteImage(std::size_t element, MarkdownRange source, std::wstring_view alternative, unsigned flags, unsigned heading)
    {
        std::wstring value(0u, L' ');
        value.append(L"[image");
        if (! alternative.empty())
            value.append(L": ").append(alternative);
        value.push_back(L']');
        output.Emit(value, source, DisplaySpanKind::Object, flags, heading);
        auto& image        = ElementAt(element);
        image.display.last = output.Size();
        image.name         = alternative;
        auto& extensions   = Extensions();
        if (extensions.CanAdmitObject() && extensions.CanAdmitRecords(1u))
        {
            extensions.images.push_back(element);
            ++extensions.records;
        }
        else
        {
            admissionRefused = true;
            PushDiagnostic({SemanticDiagnosticKind::ImageCapacity, source, element});
        }
    }
    void HtmlTag(const Detail::NativeHtmlTag& tag, std::size_t parent, unsigned flags, unsigned heading)
    {
        if (tag.kind == Detail::NativeHtmlKind::Img)
        {
            const auto owner   = html.linkElement == MarkdownNoNode ? parent : html.linkElement;
            const auto element = Element(SemanticRole::Image, tag.source, owner);
            if (element == MarkdownNoNode)
                return;
            ElementAt(element).destination = tag.destination;
            ElementAt(element).title       = tag.title;
            ElementAt(element).nativeHtml  = true;
            ElementAt(element).imageWidth  = tag.imageWidth;
            ElementAt(element).imageHeight = tag.imageHeight;
            if (tag.alignment != MarkdownAlignment::None && ParagraphCount() != 0u)
                LastParagraph().alignment = tag.alignment;
            CompleteImage(element, tag.source, tag.alternative, flags | html.flags, html.heading ? html.heading : heading);
            if (! tag.caption.empty())
            {
                output.Generated(L"\n", tag.source.last, flags | html.flags, html.heading ? html.heading : heading);
                output.Generated(tag.caption, tag.source.last, flags | html.flags, html.heading ? html.heading : heading);
            }
        }
        if (tag.kind == Detail::NativeHtmlKind::A)
        {
            if (tag.closing)
            {
                if (html.linkElement == MarkdownNoNode)
                    Failure::FailContract(E_UNEXPECTED);
                CloseElement(html.linkElement);
                html.linkElement = MarkdownNoNode;
            }
            else
            {
                const auto element = Element(SemanticRole::Link, {tag.source.first, html.tags[tag.mate].source.last}, parent);
                if (element == MarkdownNoNode)
                    return;
                ElementAt(element).destination = tag.destination;
                ElementAt(element).title       = tag.title;
                html.linkElement               = element;
            }
        }
        html.flags   = tag.flagsAfter;
        html.heading = tag.headingAfter;
        if (tag.kind == Detail::NativeHtmlKind::Br)
            output.Emit(L"\n", tag.source, DisplaySpanKind::Transformed, flags | html.flags, html.heading ? html.heading : heading);
    }
    void HtmlBlock(const Visit& visit)
    {
        if (html.wrapper == Detail::NativeHtmlKind::Details)
        {
            const auto identity    = document->_syntax->Nodes()[visit.node].identity;
            const auto disclosures = Detail::SemanticExtensionAccess::Disclosures(*document);
            const auto found =
                std::lower_bound(disclosures.begin(), disclosures.end(), identity, [](const auto& value, auto key) { return value.identity < key; });
            const bool expanded = found == disclosures.end() || found->identity != identity ? html.disclosureOpen : found->expanded;
            const auto opening  = std::ranges::find_if(html.tags, [](const auto& tag) { return tag.kind == Detail::NativeHtmlKind::Summary && ! tag.closing; });
            const auto closing  = html.tags.begin() + static_cast<std::ptrdiff_t>(opening->mate);
            const auto summary  = Element(SemanticRole::Disclosure, {opening->source.first, closing->source.last}, visit.element, identity);
            if (summary == MarkdownNoNode)
                return;
            output.Generated(expanded ? L"\u25be " : L"\u25b8 ", opening->source.first, visit.flags, visit.heading);
            ElementAt(summary).syntaxNode         = visit.node;
            ElementAt(summary).disclosureExpanded = expanded;
            auto at                               = opening->last;
            for (auto tag = opening + 1; tag != closing; ++tag)
            {
                if (at < tag->first)
                    Detail::NativeHtmlText(normalized, at, tag->first, output, visit.flags | html.flags, html.heading ? html.heading : visit.heading);
                HtmlTag(*tag, summary, visit.flags, visit.heading);
                if (capacityExceeded)
                    return;
                at = tag->last;
            }
            if (at < closing->first)
                Detail::NativeHtmlText(normalized, at, closing->first, output, visit.flags | html.flags, html.heading ? html.heading : visit.heading);
            CloseElement(summary, NameSource::DisplayWithoutDisclosureGlyph);
            if (expanded)
            {
                auto first = closing->last;
                while (first < html.bodyLast && Detail::HtmlSpace(normalized.text[first]))
                    ++first;
                if (first < html.bodyLast)
                {
                    output.Generated(L"\n", closing->source.last, visit.flags, visit.heading);
                    at = first;
                    for (auto tag = closing + 1; tag != html.tags.end() && tag->first < html.bodyLast; ++tag)
                    {
                        if (at < tag->first)
                            Detail::NativeHtmlText(normalized, at, tag->first, output, visit.flags | html.flags, html.heading ? html.heading : visit.heading);
                        HtmlTag(*tag, visit.element, visit.flags, visit.heading);
                        if (capacityExceeded)
                            return;
                        at = tag->last;
                    }
                    if (at < html.bodyLast)
                        Detail::NativeHtmlText(normalized, at, html.bodyLast, output, visit.flags | html.flags, html.heading ? html.heading : visit.heading);
                }
            }
            return;
        }
        if (html.wrapper == Detail::NativeHtmlKind::Hr)
        {
            output.Emit(L"\ufffc", html.tags.front().source, DisplaySpanKind::Object, visit.flags, visit.heading);
            return;
        }
        std::size_t at = 0u;
        for (const auto& tag : html.tags)
        {
            const auto first = std::max(at, html.bodyFirst), last = std::min(tag.first, html.bodyLast);
            if (first < last)
                Detail::NativeHtmlText(normalized, first, last, output, visit.flags | html.flags, html.heading ? html.heading : visit.heading);
            HtmlTag(tag, visit.element, visit.flags, visit.heading);
            if (capacityExceeded)
                return;
            at = tag.last;
        }
        const auto first = std::max(at, html.bodyFirst);
        if (first < html.bodyLast)
            Detail::NativeHtmlText(normalized, first, html.bodyLast, output, visit.flags | html.flags, html.heading ? html.heading : visit.heading);
    }
    void Inline(Visit visit)
    {
        const auto& node = document->_syntax->Inlines()[visit.node];
        if (visit.kind == Visit::Kind::Inline && visit.clipLast != MarkdownNoNode && node.source.first >= visit.clipLast)
            return;
        if (visit.kind == Visit::Kind::InlineClose)
        {
            CloseElement(visit.element);
            return;
        }
        std::optional<ImagePresentation> presentation;
        std::size_t presentationEnd = node.source.last;
        bool literalPresentation    = false;
        if (node.kind == MarkdownInlineKind::Image && document->_syntax->Profile() == MarkdownProfile::RichMarkdown && node.nextSibling != MarkdownNoNode)
        {
            const auto& suffix = document->_syntax->Inlines()[node.nextSibling];
            const Detail::TextWindow source(document->_syntax->Source());
            if (suffix.source.first == node.source.last && suffix.source.first < source.size() && source[suffix.source.first] == L'{' &&
                ! normalized.units.empty() && suffix.source.first < normalized.units.back().source.last &&
                (visit.clipLast == MarkdownNoNode || suffix.source.first < visit.clipLast))
            {
                // A malformed suffix must never consume a brace from a later
                // leaf, line, or clipped inline region. The normalized units
                // are the current leaf's source-owned projection.
                auto leafEnd = normalized.units.back().source.last;
                if (visit.clipLast != MarkdownNoNode)
                    leafEnd = std::min(leafEnd, visit.clipLast);
                leafEnd            = std::min(leafEnd, source.size());
                auto available     = std::min<std::size_t>(512u, leafEnd - suffix.source.first);
                const auto lineEnd = source.substr(suffix.source.first, available).find_first_of(L"\r\n");
                if (lineEnd != std::wstring_view::npos)
                    available = lineEnd;
                const auto closing = source.substr(suffix.source.first, available).find(L'}');
                presentationEnd    = closing == std::wstring_view::npos ? suffix.source.first + available : suffix.source.first + closing + 1u;
                // Never split any non-text sibling crossed by the candidate.
                // Such a node may span a soft break but cannot leave this leaf.
                for (auto sibling = node.nextSibling; sibling != MarkdownNoNode; sibling = document->_syntax->Inlines()[sibling].nextSibling)
                {
                    const auto& item = document->_syntax->Inlines()[sibling];
                    if (item.source.first >= presentationEnd)
                        break;
                    if (item.kind != MarkdownInlineKind::Text && item.source.last > presentationEnd)
                        presentationEnd = std::min(item.source.last, leafEnd);
                }
                const auto parsed = ParseImagePresentation(source, node.source.last, presentationEnd);
                // Inline parsing may split the suffix into several nodes, and
                // Markdown punctuation in a quoted plain caption may form
                // inline nodes. They are opaque only when wholly contained by
                // the independently validated caption range.
                auto suffixNode = node.nextSibling;
                auto suffixEnd  = node.source.last;
                std::size_t suffixNodes{};
                while (suffixNode != MarkdownNoNode && suffixEnd < presentationEnd && suffixNodes++ < 512u)
                {
                    const auto& item       = document->_syntax->Inlines()[suffixNode];
                    const bool captionNode = parsed && parsed->caption.first < parsed->caption.last && item.source.first >= parsed->caption.first &&
                                             item.source.last <= parsed->caption.last && item.kind != MarkdownInlineKind::SourceEditor &&
                                             item.kind != MarkdownInlineKind::HardBreak && item.kind != MarkdownInlineKind::SoftBreak;
                    if ((item.kind != MarkdownInlineKind::Text && ! captionNode) || item.source.first != suffixEnd || item.source.last <= suffixEnd ||
                        item.source.last > presentationEnd)
                        break;
                    suffixEnd  = item.source.last;
                    suffixNode = item.nextSibling;
                }
                const bool standalone = ParagraphCount() != 0u && LastParagraph().element == visit.parent &&
                                        LastParagraph().syntaxNode < document->_syntax->Nodes().size() &&
                                        document->_syntax->Nodes()[LastParagraph().syntaxNode].block.kind == MarkdownBlockKind::Paragraph &&
                                        document->_syntax->Nodes()[LastParagraph().syntaxNode].firstInline == visit.node && suffixEnd == presentationEnd &&
                                        suffixNode == MarkdownNoNode;
                if (standalone && parsed)
                    presentation = parsed;
                else
                    literalPresentation = true;
            }
        }
        if (node.nextSibling != MarkdownNoNode)
        {
            auto sibling = visit;
            sibling.node = node.nextSibling;
            if (presentation || literalPresentation)
            {
                sibling.skipUntil = presentationEnd;
                sibling.clipFirst = std::max(sibling.clipFirst, presentationEnd);
                if (sibling.clipLast == MarkdownNoNode)
                    sibling.clipLast = document->_syntax->Source().size();
            }
            visits.push_back(sibling);
        }
        if (node.source.last <= visit.skipUntil || (visit.clipLast != MarkdownNoNode && node.source.last <= visit.clipFirst))
            return;
        auto markdownFlags = visit.flags;
        switch (node.kind)
        {
            case MarkdownInlineKind::Strong: markdownFlags |= Bold; break;
            case MarkdownInlineKind::Emphasis: markdownFlags |= Italic; break;
            case MarkdownInlineKind::Strikethrough: markdownFlags |= Strike; break;
            case MarkdownInlineKind::Highlight: markdownFlags |= Marked; break;
            case MarkdownInlineKind::Inserted: markdownFlags |= Underline; break;
            case MarkdownInlineKind::Superscript: markdownFlags = (markdownFlags & ~Subscript) | Superscript; break;
            case MarkdownInlineKind::Subscript: markdownFlags = (markdownFlags & ~Superscript) | Subscript; break;
            case MarkdownInlineKind::Link: markdownFlags |= Link; break;
            case ::DxUi::RichText::MarkdownInlineKind::Code:
            case ::DxUi::RichText::MarkdownInlineKind::FootnoteReference:
            case ::DxUi::RichText::MarkdownInlineKind::HardBreak:
            case ::DxUi::RichText::MarkdownInlineKind::Html:
            case ::DxUi::RichText::MarkdownInlineKind::Image:
            case ::DxUi::RichText::MarkdownInlineKind::SourceEditor:
            case ::DxUi::RichText::MarkdownInlineKind::Math:
            case ::DxUi::RichText::MarkdownInlineKind::SoftBreak:
            case ::DxUi::RichText::MarkdownInlineKind::Text:
            default: break;
        }
        if (node.kind == MarkdownInlineKind::Html && html.valid)
        {
            HtmlTag(html.At(node.source), visit.parent, markdownFlags, visit.heading);
            return;
        }
        auto flags = markdownFlags | html.flags;
        if ((flags & (Superscript | Subscript)) == (Superscript | Subscript))
            flags &= (markdownFlags & Subscript) != 0u ? ~Superscript : ~Subscript;
        auto parent = visit.parent;
        if (node.kind == MarkdownInlineKind::SourceEditor)
        {
            const auto region  = document->_syntax->SourceRegion();
            const auto role    = region && region->inlineKind == MarkdownInlineSourceKind::Link    ? SemanticRole::Link
                                 : region && region->inlineKind == MarkdownInlineSourceKind::Image ? SemanticRole::Image
                                                                                                   : SemanticRole::Math;
            const auto element = Element(role, node.source, parent);
            if (element == MarkdownNoNode)
                return;
            output.Emit(document->_syntax->SliceInBlock(node.source), node.source, DisplaySpanKind::Source, flags | Code, visit.heading);
            auto& formula        = ElementAt(element);
            formula.display.last = output.Size();
            formula.name         = node.value;
            formula.title        = Label(role == SemanticRole::Math ? AccessibilityTextId::EditingEquation : AccessibilityTextId::ExitSource);
            return;
        }
        if (node.kind == MarkdownInlineKind::Math)
        {
            const auto element = Element(SemanticRole::Math, node.source, parent);
            if (element == MarkdownNoNode)
                return;
            const bool sourceFallback = NativeSourceFallback(node.source);
            auto expression           = sourceFallback ? std::shared_ptr<MathExpression>{} : std::make_shared<MathExpression>(ParseMath(node.value));
            auto& extensions          = Extensions();
            bool rowTags{};
            const auto count = [&](auto&& self, const MathNode& value) -> std::size_t
            {
                rowTags            = rowTags || (value.kind == MathKind::Style && value.text == L"rowtag");
                std::size_t result = 1;
                for (const auto& child : value.children)
                    result += self(self, child);
                return result;
            };
            const auto records = expression ? count(count, expression->root) : 0u;
            const auto raw     = document->_syntax->SliceInBlock(node.source);
            const bool display = raw.starts_with(L"$$") || raw.starts_with(L"\\[");
            if (expression && *expression && (display || (expression->root.text != L"tag" && ! rowTags)) && extensions.CanAdmitRecords(records) &&
                extensions.CanAdmitObject())
            {
                output.Emit(L"\ufffc", node.source, DisplaySpanKind::Object, flags, visit.heading);
                auto& formula        = ElementAt(element);
                formula.display.last = output.Size();
                formula.name         = node.value;
                formula.title        = Label(AccessibilityTextId::Equation);
                extensions.maths.push_back({element, std::move(expression), display});
                extensions.records += records;
            }
            else
            {
                if (expression && *expression && (! extensions.CanAdmitRecords(records) || ! extensions.CanAdmitObject()))
                    admissionRefused = true;
                const bool capacity = NativeCapacityFallback(node.source) ||
                                      (expression && (expression->issue == MathIssue::Capacity ||
                                                      (*expression && (! extensions.CanAdmitRecords(records) || ! extensions.CanAdmitObject()))));
                PushDiagnostic({capacity ? SemanticDiagnosticKind::MathCapacity : SemanticDiagnosticKind::UnsupportedMath, node.source, element});
                auto& formula = ElementAt(element);
                formula.name  = node.value;
                formula.title = capacity         ? Label(AccessibilityTextId::EquationCapacity)
                                : sourceFallback ? Label(AccessibilityTextId::EquationViewFallback)
                                                 : Label(AccessibilityTextId::UnsupportedEquation);
                output.Emit(document->_syntax->SliceInBlock(node.source), node.source, DisplaySpanKind::Source, flags | Code, visit.heading);
                formula.display.last = output.Size();
            }
            return;
        }
        if (literalPresentation)
        {
            const MarkdownRange raw{node.source.first, presentationEnd};
            output.Emit(document->_syntax->SliceInBlock(raw), raw, DisplaySpanKind::Source, flags | Code, visit.heading);
            return;
        }
        if (node.kind == MarkdownInlineKind::Link || node.kind == MarkdownInlineKind::Image)
        {
            // A Markdown style container can cross an HTML anchor boundary.
            // Resolve its current native owner only when creating an element;
            // never capture a temporary HTML anchor in the style visit stack.
            const auto owner       = html.linkElement == MarkdownNoNode ? parent : html.linkElement;
            const auto ownedSource = presentation ? MarkdownRange{node.source.first, presentationEnd} : node.source;
            const auto element     = Element(node.kind == MarkdownInlineKind::Link ? SemanticRole::Link : SemanticRole::Image, ownedSource, owner);
            if (element == MarkdownNoNode)
                return;
            ElementAt(element).destination = node.destination;
            ElementAt(element).title       = node.title;
            ElementAt(element).wiki        = node.wiki;
            if (node.kind == MarkdownInlineKind::Image)
            {
                auto alternative = ImageAlternative(node);
                if (capacityExceeded)
                    return;
                if (presentation)
                {
                    ElementAt(element).imageWidth  = presentation->width;
                    ElementAt(element).imageHeight = presentation->height;
                    if (presentation->alignment != MarkdownAlignment::None)
                        LastParagraph().alignment = presentation->alignment;
                }
                const auto* figure = paperHeading ? FindFigure(FigureKey(node)) : nullptr;
                if (figure && figure->source == node.source)
                {
                    if (const auto label = alternative.rfind(L"\\label{"); label != alternative.npos)
                    {
                        alternative.resize(label);
                        while (! alternative.empty() && alternative.back() == L' ')
                            alternative.pop_back();
                    }
                }
                CompleteImage(element, ownedSource, alternative, flags, visit.heading);
                if (presentation && presentation->caption.first != presentation->caption.last)
                {
                    output.Generated(L"\n", presentation->caption.first, flags, visit.heading);
                    output.Generated(document->_syntax->SliceInBlock(presentation->caption), presentation->caption.first, flags, visit.heading);
                }
                else if (figure && figure->source == node.source && ParagraphCount() != 0u &&
                         document->_syntax->Nodes()[LastParagraph().syntaxNode].firstInline == visit.node && node.nextSibling == MarkdownNoNode)
                {
                    output.Generated(L"\n", node.source.last, flags, visit.heading);
                    const auto caption = L"Figure " + Number(figure->number) + L". ";
                    output.Generated(caption, node.source.last, flags | Bold, visit.heading);
                    output.Generated(alternative, node.source.last, flags, visit.heading);
                }
                return;
            }
            auto close    = visit;
            close.kind    = Visit::Kind::InlineClose;
            close.element = element;
            visits.push_back(close);
            parent = element;
        }
        if (node.firstChild != MarkdownNoNode)
        {
            auto child   = visit;
            child.node   = node.firstChild;
            child.parent = parent;
            // Native HTML style is traversal state, not inherited Markdown
            // state: a closing tag inside an emphasis node must end its style.
            child.flags = markdownFlags;
            visits.push_back(child);
            return;
        }
        if (node.kind == MarkdownInlineKind::SoftBreak || node.kind == MarkdownInlineKind::HardBreak)
            output.Emit(node.kind == MarkdownInlineKind::SoftBreak && softBreakPolicy == SoftBreakPolicy::Space ? L" " : L"\n",
                        node.source,
                        DisplaySpanKind::Transformed,
                        flags,
                        visit.heading);
        else if (node.kind == MarkdownInlineKind::FootnoteReference)
        {
            const auto binding = document->_syntax->FootnoteReferenceFor(visit.node);
            if (binding && binding->footnote != MarkdownNoNode && binding->occurrence)
            {
                const auto& note   = document->_syntax->Footnotes()[binding->footnote];
                const auto element = Element(SemanticRole::FootnoteReference, node.source, parent);
                if (element == MarkdownNoNode)
                    return;
                const auto insertion = document->_syntax->Nodes()[note.definition].block.content.first;
                PushNavigation({element, {insertion, insertion}});
                output.Emit(Number(note.ordinal, true), node.source, DisplaySpanKind::Transformed, flags | Link, visit.heading);
                auto& target        = ElementAt(element);
                target.display.last = output.Size();
                target.name.assign(NamedNumber(AccessibilityTextId::FootnoteName, note.ordinal));
                target.title.assign(NamedNumber(AccessibilityTextId::GoToFootnote, note.ordinal));
            }
            else
                output.Emit(node.value, node.source, DisplaySpanKind::Source, flags, visit.heading);
        }
        else if (! node.value.empty())
        {
            Detail::SemanticValue value;
            Detail::ResolveSemanticValue(*document->_syntax, normalized, node, value);
            if (visit.clipLast != MarkdownNoNode && (node.source.first < visit.clipFirst || node.source.last > visit.clipLast))
            {
                if (node.kind != MarkdownInlineKind::Text)
                    Failure::FailContract(E_UNEXPECTED);
                Detail::SemanticValue clipped;
                Detail::SliceSemanticValue(value, {visit.clipFirst, visit.clipLast}, clipped);
                value.text.swap(clipped.text);
                value.units.swap(clipped.units);
            }
            const auto valueFlags = flags | ((node.kind == MarkdownInlineKind::Code || node.kind == MarkdownInlineKind::Html) ? Code : 0u);
            if (node.kind == MarkdownInlineKind::Text && paperHeading && (paperHeading->references || ! figures.empty()) && (flags & (Code | Link)) == 0u &&
                value.text.find_first_of(L"[@\\") != value.text.npos)
            {
                if (visit.clipLast == MarkdownNoNode)
                    ContinuePaperText(node, value);
                PaperText(value, visit, parent, valueFlags);
            }
            else if (node.kind == MarkdownInlineKind::Text && ! abbreviations.empty())
            {
                auto work = std::make_unique<AbbreviationWork>();
                work->value.text.swap(value.text);
                work->value.units.swap(value.units);
                work->parent     = parent;
                work->flags      = valueFlags;
                work->heading    = visit.heading;
                abbreviationWork = std::move(work);
            }
            else
                output.Value(value, valueFlags, visit.heading);
        }
    }
    std::optional<MarkdownRange> DefinitionRange(const MarkdownNode& node, std::size_t index) const
    {
        const auto source = document->_syntax->Source();
        const auto& line  = node.lines[index];
        if (line.leadingSpaces)
            return std::nullopt;
        auto first = line.source.first, last = line.source.last;
        while (last > first && (source[last - 1u] == L'\r' || source[last - 1u] == L'\n'))
            --last;
        if (index)
        {
            if (last - first < 3u || source[first] != L':' || (source[first + 1u] != L' ' && source[first + 1u] != L'\t'))
                return std::nullopt;
            first += 2u;
            while (first < last && (source[first] == L' ' || source[first] == L'\t'))
                ++first;
        }
        while (last > first && (source[last - 1u] == L' ' || source[last - 1u] == L'\t'))
            --last;
        const auto text = document->_syntax->SliceInBlock({first, last}); // Inside one content line.
        if (text.empty() || text.size() > 1024u || text.find_first_of(L"<>") != text.npos || (! index && text.find_first_of(L"*_`[]\\~^$=+") != text.npos))
            return std::nullopt;
        return MarkdownRange{first, last};
    }
    bool DefinitionList(const Visit& visit)
    {
        const auto& syntax = *document->_syntax;
        const auto& node   = syntax.Nodes()[visit.node];
        if (! HasMarkdownExtension(syntax.Extensions(), MarkdownExtensions::DefinitionLists) || visit.skipUntil ||
            node.block.kind != MarkdownBlockKind::Paragraph || node.lines.size() < 2u || node.lines.size() > 17u)
            return false;
        // Leave enough capacity for every remaining syntax node plus bounded
        // generated owners. An unsafe expansion stays an ordinary paragraph.
        constexpr std::size_t reserve = 16u;
        const auto maximum            = SemanticDocument::MaximumParagraphs;
        if (syntax.Nodes().size() > maximum - reserve || ParagraphCount() > maximum - reserve - syntax.Nodes().size() ||
            node.lines.size() > maximum - reserve - syntax.Nodes().size() - ParagraphCount())
            return false;
        std::array<MarkdownRange, 17u> ranges{};
        std::array<std::size_t, 17u> starts{};
        for (std::size_t index = 0u; index < node.lines.size(); ++index)
        {
            const auto range = DefinitionRange(node, index);
            if (! range)
                return false;
            ranges[index] = *range;
        }
        // A style/object that straddles lines cannot be split into independent
        // definition paragraphs without inventing source ownership. Both the
        // validation and start-index pass are linear in inline roots + lines.
        const auto& inlines        = syntax.Inlines();
        std::size_t validationLine = 0u;
        for (auto item = node.firstInline; item != MarkdownNoNode; item = inlines[item].nextSibling)
        {
            const auto& inlineNode = inlines[item];
            while (validationLine < node.lines.size() && inlineNode.source.first >= ranges[validationLine].last)
                ++validationLine;
            if (validationLine == node.lines.size())
                break;
            if (inlineNode.kind == MarkdownInlineKind::Text || inlineNode.kind == MarkdownInlineKind::SoftBreak ||
                inlineNode.kind == MarkdownInlineKind::HardBreak || inlineNode.source.last <= ranges[validationLine].first)
                continue;
            if (inlineNode.source.first < ranges[validationLine].first || inlineNode.source.last > ranges[validationLine].last)
                return false;
        }
        auto firstInline = node.firstInline;
        for (std::size_t index = 0u; index < node.lines.size(); ++index)
        {
            while (firstInline != MarkdownNoNode && inlines[firstInline].source.last <= ranges[index].first)
                firstInline = inlines[firstInline].nextSibling;
            starts[index] = firstInline;
        }
        Detail::NormalizeSemanticLeaf(syntax, visit.node, normalized);
        html.Reset();
        const auto list = Element(SemanticRole::DefinitionList, node.block.source, visit.parent, node.identity);
        if (list == MarkdownNoNode)
            return true;
        ElementAt(list).syntaxNode = visit.node;
        auto close                 = visit;
        close.kind                 = Visit::Kind::BlockClose;
        close.element              = list;
        visits.push_back(close);
        for (auto line = node.lines.size(); line > 0u; --line)
        {
            auto part                  = visit;
            part.kind                  = Visit::Kind::DefinitionPart;
            part.parent                = list;
            part.definitionLine        = line - 1u;
            part.definitionInlineStart = starts[line - 1u];
            visits.push_back(part);
        }
        return true;
    }
    void DefinitionPart(Visit visit)
    {
        const auto& node   = document->_syntax->Nodes()[visit.node];
        const auto range   = *DefinitionRange(node, visit.definitionLine);
        const auto owned   = visit.definitionLine ? MarkdownRange{node.lines[visit.definitionLine].source.first, range.last} : range;
        const auto element = Element(visit.definitionLine ? SemanticRole::DefinitionDescription : SemanticRole::DefinitionTerm, owned, visit.parent);
        if (element == MarkdownNoNode)
            return;
        ElementAt(element).syntaxNode = visit.node;
        auto paragraphVisit           = visit;
        if (visit.definitionLine)
            ++paragraphVisit.indent;
        const auto paragraph = Paragraph(paragraphVisit, element);
        if (paragraph == MarkdownNoNode)
            return;
        if (! visit.definitionLine)
        {
            ParagraphPrefix(visit, element, paragraph);
            if (capacityExceeded)
                return;
        }
        auto close      = visit;
        close.kind      = Visit::Kind::DefinitionClose;
        close.element   = element;
        close.paragraph = paragraph;
        close.clipLast  = range.last;
        visits.push_back(close);
        if (visit.definitionInlineStart != MarkdownNoNode)
        {
            auto inlineVisit      = visit;
            inlineVisit.kind      = Visit::Kind::Inline;
            inlineVisit.node      = visit.definitionInlineStart;
            inlineVisit.parent    = element;
            inlineVisit.clipFirst = range.first;
            inlineVisit.clipLast  = range.last;
            if (! visit.definitionLine)
                inlineVisit.flags |= Bold;
            visits.push_back(inlineVisit);
        }
    }
    void FinishDefinitionPart(Visit visit)
    {
        ParagraphAt(visit.paragraph).display.last = output.Size();
        CloseElement(visit.element);
        output.Generated(L"\n", visit.clipLast, visit.flags, visit.heading);
    }
    std::size_t Paragraph(const Visit& visit, std::size_t element)
    {
        if (ParagraphCount() == SemanticDocument::MaximumParagraphs)
        {
            capacityExceeded = true;
            return MarkdownNoNode;
        }
        const auto index = ParagraphCount();
        PushParagraph({{output.Size(), output.Size()},
                       element,
                       visit.node,
                       visit.table,
                       visit.row,
                       visit.column,
                       visit.columns,
                       visit.indent,
                       visit.flags,
                       visit.heading,
                       document->_syntax->Nodes()[visit.node].block.kind == MarkdownBlockKind::HtmlBlock && ElementAt(element).nativeHtml
                           ? ElementAt(element).alignment
                           : document->_syntax->Nodes()[visit.node].alignment});
        return index;
    }
    static std::size_t FirstVisibleChild(const RecordSequence<MarkdownNode>& nodes, const MarkdownNode& owner)
    {
        auto child = owner.firstChild;
        while (child != MarkdownNoNode &&
               (nodes[child].block.kind == MarkdownBlockKind::ReferenceDefinition || nodes[child].block.kind == MarkdownBlockKind::BlankLine))
            child = nodes[child].nextSibling;
        return child;
    }
    static bool SeparateMarker(const RecordSequence<MarkdownNode>& nodes, const MarkdownNode& item)
    {
        const auto first = FirstVisibleChild(nodes, item);
        if (first == MarkdownNoNode)
            return true;
        const auto kind = nodes[first].block.kind;
        return kind == MarkdownBlockKind::List || kind == MarkdownBlockKind::Table || kind == MarkdownBlockKind::FencedCode ||
               kind == MarkdownBlockKind::IndentedCode || kind == MarkdownBlockKind::HtmlBlock || kind == MarkdownBlockKind::FrontMatter ||
               kind == MarkdownBlockKind::ThematicBreak;
    }
    void Marker(std::size_t itemIndex, std::size_t anchor, unsigned flags, unsigned heading)
    {
        const auto& nodes = document->_syntax->Nodes();
        const auto& item  = nodes[itemIndex];
        const auto& list  = nodes[item.parent];
        if (list.listMarker == L'.' || list.listMarker == L')')
        {
            std::array<wchar_t, 16u> digits{};
            auto end    = digits.data() + digits.size();
            end[-1]     = L' ';
            end[-2]     = list.listMarker;
            auto cursor = end - 2u;
            auto number = ordinals[itemIndex];
            do
            {
                *--cursor = static_cast<wchar_t>(L'0' + number % 10u);
                number /= 10u;
            } while (number);
            output.Generated(std::wstring_view(cursor, static_cast<std::size_t>(end - cursor)), anchor, flags, heading);
        }
        else
            output.Generated(L"\u2022 ", anchor, flags, heading);
    }
    void Prefix(const Visit& visit, std::size_t element)
    {
        const auto& nodes = document->_syntax->Nodes();
        auto child        = visit.node;
        // The first visible descendant carries its note number. Following
        // paragraphs retain the definition's indentation without another label.
        for (auto owner = nodes[child].parent; owner != MarkdownNoNode; child = owner, owner = nodes[owner].parent)
        {
            if (FirstVisibleChild(nodes, nodes[owner]) != child)
                break;
            const auto row = Footer(owner);
            if (row != MarkdownNoNode)
            {
                output.Generated(
                    NumberLabel({}, document->_syntax->Footnotes()[row].ordinal, L". "), nodes[visit.node].block.content.first, visit.flags, visit.heading);
                break;
            }
        }
        child = visit.node;
        for (auto parent = nodes[child].parent; parent != MarkdownNoNode; child = parent, parent = nodes[parent].parent)
        {
            const auto& owner = nodes[parent];
            if (Footer(parent) != MarkdownNoNode)
                break; // The footer has its own root; outer source lists stay in main content.
            if (FirstVisibleChild(nodes, owner) != child)
                break;
            if (owner.block.kind != MarkdownBlockKind::ListItem)
                continue;
            if (SeparateMarker(nodes, owner))
                break;
            const auto& leaf  = nodes[visit.node];
            const auto anchor = leaf.firstInline == MarkdownNoNode ? leaf.block.content.last : document->_syntax->Inlines()[leaf.firstInline].source.first;
            const bool hasTaskMarker = owner.task != MarkdownTask::None && normalized.units.size() >= 3u;
            const auto markerKind    = nodes[owner.parent].listMarker;
            if (! hasTaskMarker || markerKind == L'.' || markerKind == L')')
                Marker(parent, anchor, visit.flags, visit.heading);
            if (hasTaskMarker)
            {
                const MarkdownRange marker{normalized.units[0u].source.first, normalized.units[2u].source.last};
                const auto task = Element(SemanticRole::Task, marker, element, owner.identity);
                if (task == MarkdownNoNode)
                    return;
                auto& target      = ElementAt(task);
                target.task       = owner.task;
                target.taskMarker = marker;
                taskMarkerLeaf    = visit.node;
                taskMarkerEnd     = marker.last;
                output.Emit(owner.task == MarkdownTask::Checked ? L"\u2611" : L"\u2610", marker, DisplaySpanKind::Object, visit.flags, visit.heading);
                target.display.last = output.Size();
                output.Generated(L" ", anchor, visit.flags, visit.heading);
            }
            break;
        }
    }
    // The leaf whose task marker the last prefix projected, and where that marker's source ends: those units are the marker
    // object's, so the leaf's own text starts after them (and the blanks that follow), as its inlines do.
    std::size_t taskMarkerLeaf = MarkdownNoNode, taskMarkerEnd{};
    // A leaf's normalized text without the units its list item's task marker took. A paragraph whose marker line holds
    // nothing else (an empty task item followed by a table, a fence, a heading or another interrupting block) has no inline
    // to start after the marker, and its literal text would claim the marker's source a second time.
    const Detail::SemanticValue& WithoutTaskMarker(std::size_t node, Detail::SemanticValue& scratch) const
    {
        if (node != taskMarkerLeaf)
            return normalized;
        auto first        = taskMarkerEnd;
        const auto source = document->_syntax->Source();
        while (first < source.size() && (source[first] == L' ' || source[first] == L'\t'))
            ++first;
        Detail::SliceSemanticValue(normalized, {first, document->_syntax->Nodes()[node].block.source.last}, scratch);
        return scratch;
    }
    void ParagraphPrefix(const Visit& visit, std::size_t element, std::size_t paragraphIndex)
    {
        Prefix(visit, element);
        if (capacityExceeded)
            return;
        auto& paragraph = ParagraphAt(paragraphIndex);
        if (output.Size() <= paragraph.display.first)
            return;
        paragraph.markerEnd = output.Size();
        const auto& nodes   = document->_syntax->Nodes();
        for (auto owner = nodes[visit.node].parent; owner != MarkdownNoNode; owner = nodes[owner].parent)
        {
            if (Footer(owner) != MarkdownNoNode)
                break;
            if (nodes[owner].block.kind == MarkdownBlockKind::ListItem)
            {
                paragraph.markerOwner = owner;
                break;
            }
        }
    }
    Detail::SemanticExtensions& Extensions()
    {
        if (! document->_extensions)
            document->_extensions = std::make_shared<Detail::SemanticExtensions>();
        return *document->_extensions;
    }
    void DiagramDiagnostic(Visit visit, SemanticDiagnosticKind kind, MarkdownRange source, std::wstring_view message)
    {
        static_cast<void>(Extensions());
        if (DiagnosticCount() == SemanticDocument::MaximumElements)
        {
            capacityExceeded = true;
            return;
        }
        PushDiagnostic({kind, source, visit.element});
        ElementAt(visit.element).title.assign(message);
    }
    bool StartDiagram(Visit visit)
    {
        const auto& syntax = *document->_syntax;
        const auto& node   = syntax.Nodes()[visit.node];
        if (syntax.Profile() != MarkdownProfile::RichMarkdown || node.block.kind != MarkdownBlockKind::FencedCode)
            return false;
        auto info = syntax.SliceInBlock(node.block.info);
        while (! info.empty() && (info.back() == L' ' || info.back() == L'\t'))
            info.remove_suffix(1u);
        if (! info.starts_with(L"mermaid") || (info.size() > 7u && info[7u] != L' ' && info[7u] != L'\t'))
            return false;
        auto& extensions = Extensions();
        if (++extensions.candidates > Detail::SemanticExtensions::MaximumObjects)
        {
            admissionRefused = true;
            DiagramDiagnostic(visit, SemanticDiagnosticKind::DiagramCapacity, node.block.source, Label(AccessibilityTextId::TooManyDiagrams));
        }
        else if (info.size() != 7u)
            DiagramDiagnostic(visit, SemanticDiagnosticKind::UnsupportedDiagram, node.block.info, Label(AccessibilityTextId::DiagramOptions));
        else if (! node.block.closed)
            DiagramDiagnostic(visit, SemanticDiagnosticKind::UnclosedDiagram, node.block.source, Label(AccessibilityTextId::UnclosedDiagram));
        else if (normalized.text.size() > Detail::NativeFlowchartParser::MaximumSourceUnits)
            DiagramDiagnostic(visit, SemanticDiagnosticKind::DiagramCapacity, node.block.content, Label(AccessibilityTextId::DiagramSourceCapacity));
        else
        {
            diagram = std::make_unique<DiagramWork>(visit, normalized.text, syntax.Revision());
            if (diagram->admission == Detail::FlowchartAdmission::Accepted)
                return true;
            const auto capacity = diagram->admission == Detail::FlowchartAdmission::CapacityExceeded;
            diagram.reset();
            DiagramDiagnostic(visit,
                              capacity ? SemanticDiagnosticKind::DiagramCapacity : SemanticDiagnosticKind::MalformedDiagram,
                              node.block.content,
                              Label(capacity ? AccessibilityTextId::DiagramSourceCapacity : AccessibilityTextId::MalformedDiagram));
        }
        return false;
    }
    void RejectDiagram(SemanticDiagnosticKind kind, MarkdownRange source, std::wstring_view message)
    {
        const auto visit = diagram->visit;
        DiagramDiagnostic(visit, kind, source, message);
        diagram.reset();
        if (capacityExceeded)
            return;
        LeafBlock(visit, false);
    }
    MarkdownRange DiagramSource(MarkdownRange body) const
    {
        if (body.first > body.last || body.last > normalized.units.size())
            Failure::FailContract(E_UNEXPECTED);
        if (body.first == body.last)
        {
            const auto at = body.first < normalized.units.size() ? normalized.units[body.first].source.first
                                                                 : document->_syntax->Nodes()[diagram->visit.node].block.content.last;
            return {at, at};
        }
        return {normalized.units[body.first].source.first, normalized.units[body.last - 1u].source.last};
    }
    bool DiagramAlternative(std::initializer_list<std::wstring_view> pieces)
    {
        constexpr std::size_t maximum = 32768u;
        auto& alternative             = ElementAt(diagram->visit.element).name;
        auto available                = maximum - alternative.size();
        for (const auto piece : pieces)
        {
            if (piece.size() > available)
            {
                RejectDiagram(
                    SemanticDiagnosticKind::DiagramCapacity, ElementAt(diagram->visit.element).source, Label(AccessibilityTextId::DiagramAlternativeCapacity));
                return false;
            }
            available -= piece.size();
        }
        for (const auto piece : pieces)
            alternative.append(piece);
        return true;
    }
    void AdvanceDiagram()
    {
        using Phase      = DiagramWork::Phase;
        auto& work       = *diagram;
        const auto& node = document->_syntax->Nodes()[work.visit.node];
        if (work.phase == Phase::Parse)
        {
            const auto advance = work.parser.Advance(1u);
            if (advance.status == MarkdownPreparationStatus::Failed)
            {
                const bool capacity = advance.result == MarkdownResult::CapacityExceeded;
                RejectDiagram(capacity ? SemanticDiagnosticKind::DiagramCapacity : SemanticDiagnosticKind::MalformedDiagram,
                              node.block.content,
                              Label(capacity ? AccessibilityTextId::DiagramSourceCapacity : AccessibilityTextId::MalformedDiagram));
                return;
            }
            if (advance.status != MarkdownPreparationStatus::Complete)
                return;
            work.graph        = work.parser.Published();
            const auto& graph = *work.graph;
            if (graph.outcome != Detail::FlowchartOutcome::Prepared)
            {
                const auto source = DiagramSource(graph.diagnostic.source);
                const auto kind   = graph.outcome == Detail::FlowchartOutcome::Capacity      ? SemanticDiagnosticKind::DiagramCapacity
                                    : graph.outcome == Detail::FlowchartOutcome::Unsupported ? SemanticDiagnosticKind::UnsupportedDiagram
                                                                                             : SemanticDiagnosticKind::MalformedDiagram;
                RejectDiagram(kind,
                              source,
                              graph.outcome == Detail::FlowchartOutcome::Unsupported ? Label(AccessibilityTextId::UnsupportedDiagram)
                              : graph.outcome == Detail::FlowchartOutcome::Capacity  ? Label(AccessibilityTextId::DiagramCapacity)
                                                                                     : Label(AccessibilityTextId::MalformedDiagram));
                return;
            }
            if (graph.nodes.empty())
            {
                RejectDiagram(SemanticDiagnosticKind::EmptyDiagram,
                              node.block.content,
                              graph.family == Detail::NativeDiagramFamily::Pie                  ? Label(AccessibilityTextId::EmptyPie)
                              : graph.family == Detail::NativeDiagramFamily::Gantt              ? Label(AccessibilityTextId::EmptyGantt)
                              : graph.family == Detail::NativeDiagramFamily::Mindmap            ? Label(AccessibilityTextId::EmptyMindmap)
                              : graph.family == Detail::NativeDiagramFamily::Sequence           ? Label(AccessibilityTextId::EmptySequence)
                              : graph.family == Detail::NativeDiagramFamily::EntityRelationship ? Label(AccessibilityTextId::EmptyEntityRelationship)
                                                                                                : Label(AccessibilityTextId::EmptyDiagram));
                return;
            }
            if (! Extensions().CanAdmitRecords(graph.nodes.size() + graph.edges.size() + graph.groups.size()))
            {
                admissionRefused = true;
                RejectDiagram(SemanticDiagnosticKind::DiagramCapacity, node.block.source, Label(AccessibilityTextId::NativeObjectCapacity));
                return;
            }
            std::wstring_view direction = Label(AccessibilityTextId::DirectionTopBottom);
            if (graph.direction == Detail::FlowchartDirection::BottomTop)
                direction = Label(AccessibilityTextId::DirectionBottomTop);
            else if (graph.direction == Detail::FlowchartDirection::LeftRight)
                direction = Label(AccessibilityTextId::DirectionLeftRight);
            else if (graph.direction == Detail::FlowchartDirection::RightLeft)
                direction = Label(AccessibilityTextId::DirectionRightLeft);
            const auto family = graph.family == Detail::NativeDiagramFamily::State                ? Label(AccessibilityTextId::StateDiagramHeader)
                                : graph.family == Detail::NativeDiagramFamily::Class              ? Label(AccessibilityTextId::ClassDiagramHeader)
                                : graph.family == Detail::NativeDiagramFamily::Sequence           ? Label(AccessibilityTextId::SequenceDiagramHeader)
                                : graph.family == Detail::NativeDiagramFamily::EntityRelationship ? Label(AccessibilityTextId::EntityRelationshipHeader)
                                                                                                  : Label(AccessibilityTextId::FlowchartHeader);
            const bool initialized =
                graph.family == Detail::NativeDiagramFamily::Pie
                    ? DiagramAlternative({Label(AccessibilityTextId::PieHeader), graph.pieTitle, Label(AccessibilityTextId::PieSlices)})
                : graph.family == Detail::NativeDiagramFamily::Gantt
                    ? DiagramAlternative({Label(AccessibilityTextId::GanttHeader), graph.ganttTitle, Label(AccessibilityTextId::GanttTasks)})
                : graph.family == Detail::NativeDiagramFamily::Timeline ? DiagramAlternative({L"timeline, ", direction, L". "})
                : graph.family == Detail::NativeDiagramFamily::Mindmap  ? DiagramAlternative({Label(AccessibilityTextId::MindmapHeader)})
                                                                        : DiagramAlternative({family, direction, Label(AccessibilityTextId::DiagramNodes)});
            if (! initialized)
                return;
            work.phase = Phase::Nodes;
            return;
        }
        const auto& graph = *work.graph;
        const auto id     = [&](std::size_t index)
        {
            const auto range = graph.nodes[index].identifier;
            return std::wstring_view(graph.source).substr(range.first, range.last - range.first);
        };
        if (work.phase == Phase::Nodes)
        {
            if (work.cursor == graph.nodes.size())
            {
                if (graph.family == Detail::NativeDiagramFamily::Pie || graph.family == Detail::NativeDiagramFamily::Gantt ||
                    graph.family == Detail::NativeDiagramFamily::Timeline)
                {
                    work.phase = Phase::Publish;
                    return;
                }
                if (! DiagramAlternative({graph.groups.empty() ? Label(AccessibilityTextId::DiagramConnections) : Label(AccessibilityTextId::DiagramGroups)}))
                    return;
                work.cursor = 0u;
                work.phase  = graph.groups.empty() ? Phase::Edges : Phase::Groups;
                return;
            }
            const auto index = work.cursor++;
            if (graph.family == Detail::NativeDiagramFamily::Timeline)
            {
                const auto& item = graph.nodes[index];
                const bool more  = index + 1u < graph.nodes.size() && graph.nodes[index + 1u].timelineItem == Detail::TimelineItem::Event;
                DiagramAlternative({item.label,
                                    item.timelineItem == Detail::TimelineItem::Title     ? L". "
                                    : item.timelineItem == Detail::TimelineItem::Section ? L" / "
                                    : item.timelineItem == Detail::TimelineItem::Period  ? L": "
                                    : more                                               ? L", "
                                                                                         : L"; "});
                return;
            }
            if (graph.family == Detail::NativeDiagramFamily::Gantt)
            {
                const auto& task  = graph.nodes[index];
                const auto source = std::wstring_view(graph.source);
                DiagramAlternative({task.ganttSection,
                                    task.ganttSection.empty() ? L"" : L" / ",
                                    task.label,
                                    L": ",
                                    source.substr(task.ganttStartSource.first, task.ganttStartSource.last - task.ganttStartSource.first),
                                    L", ",
                                    source.substr(task.ganttEndSource.first, task.ganttEndSource.last - task.ganttEndSource.first),
                                    L"; "});
                return;
            }
            if (graph.family == Detail::NativeDiagramFamily::Pie)
            {
                const auto value = graph.nodes[index].valueSource;
                DiagramAlternative({graph.nodes[index].label, L": ", std::wstring_view(graph.source).substr(value.first, value.last - value.first), L"; "});
                return;
            }
            if (graph.family == Detail::NativeDiagramFamily::Mindmap)
            {
                DiagramAlternative({graph.nodes[index].label, L"; "});
                return;
            }
            if (graph.nodes[index].shape == Detail::FlowchartShape::Note)
            {
                if (graph.nodes[index].noteTarget == MarkdownNoNode)
                    DiagramAlternative({Label(AccessibilityTextId::StandaloneDiagramNote), graph.nodes[index].label, L"; "});
                return;
            }
            DiagramAlternative({id(index), L" = ", graph.nodes[index].label, L"; "});
            return;
        }
        if (work.phase == Phase::Groups)
        {
            if (work.cursor == graph.groups.size())
            {
                if (! DiagramAlternative({Label(AccessibilityTextId::DiagramConnections)}))
                    return;
                work.cursor = 0u;
                work.phase  = Phase::Edges;
                return;
            }
            const auto index = work.cursor++;
            if (! DiagramAlternative({graph.groups[index].title, L": "}))
                return;
            const auto mask = static_cast<std::uint16_t>(1u << index);
            for (std::size_t member = 0u; member < graph.nodes.size(); ++member)
                if (graph.nodes[member].groupMask & mask)
                {
                    const auto name = graph.nodes[member].shape == Detail::FlowchartShape::Note ? std::wstring_view(graph.nodes[member].label) : id(member);
                    if (! DiagramAlternative({name, L"; "}))
                        return;
                }
            return;
        }
        if (work.phase == Phase::Edges)
        {
            if (work.cursor == graph.edges.size())
            {
                work.phase = Phase::Publish;
                return;
            }
            const auto& edge = graph.edges[work.cursor++];
            if (graph.family == Detail::NativeDiagramFamily::Mindmap)
            {
                DiagramAlternative({graph.nodes[edge.from].label, L" → ", graph.nodes[edge.to].label, L"; "});
                return;
            }
            if (graph.family == Detail::NativeDiagramFamily::Sequence)
            {
                if (edge.sequenceNote != Detail::SequenceNotePlacement::None)
                {
                    DiagramAlternative({id(edge.from),
                                        Label(AccessibilityTextId::DiagramNote),
                                        edge.label,
                                        edge.from == edge.to ? L"; " : Label(AccessibilityTextId::SequenceTo),
                                        edge.from == edge.to ? std::wstring_view{} : id(edge.to),
                                        edge.from == edge.to ? std::wstring_view{} : L"; "});
                    return;
                }
                // MSVC Debug's noexcept default string constructor allocates an
                // iterator proxy. Keep that failure inside staged preparation.
                std::wstring numbered(0u, L' ');
                if (edge.sequenceNumber)
                    numbered = Detail::SequenceMessageText(edge);
                DiagramAlternative({id(edge.from),
                                    edge.openArrow ? Label(AccessibilityTextId::SequenceAsyncSends) : Label(AccessibilityTextId::SequenceSends),
                                    edge.sequenceNumber ? std::wstring_view(numbered) : std::wstring_view(edge.label),
                                    Label(AccessibilityTextId::SequenceTo),
                                    id(edge.to),
                                    edge.style == Detail::FlowchartLineStyle::Dotted ? Label(AccessibilityTextId::SequenceDottedEnd) : L"; "});
                return;
            }
            if (graph.family == Detail::NativeDiagramFamily::EntityRelationship)
            {
                DiagramAlternative({id(edge.from),
                                    L" [",
                                    edge.fromCardinality,
                                    edge.style == Detail::FlowchartLineStyle::Dotted ? Label(AccessibilityTextId::NonIdentifyingRelationship)
                                                                                     : Label(AccessibilityTextId::IdentifyingRelationship),
                                    edge.label,
                                    L" ",
                                    id(edge.to),
                                    L" [",
                                    edge.toCardinality,
                                    L"]; "});
                return;
            }
            if (edge.relation == Detail::FlowchartRelation::Note)
            {
                DiagramAlternative({id(edge.from), Label(AccessibilityTextId::DiagramNote), graph.nodes[edge.to].label, L"; "});
                return;
            }
            const auto relationFrom     = edge.markerAtStart ? edge.to : edge.from;
            const auto relationTo       = edge.markerAtStart ? edge.from : edge.to;
            const auto& fromCardinality = edge.markerAtStart ? edge.toCardinality : edge.fromCardinality;
            const auto& toCardinality   = edge.markerAtStart ? edge.fromCardinality : edge.toCardinality;
            if (! fromCardinality.empty() || ! toCardinality.empty())
            {
                const auto action = edge.relation == Detail::FlowchartRelation::Realization   ? Label(AccessibilityTextId::DiagramImplements)
                                    : edge.relation == Detail::FlowchartRelation::Inheritance ? Label(AccessibilityTextId::DiagramInherits)
                                    : edge.relation == Detail::FlowchartRelation::Composition ? Label(AccessibilityTextId::DiagramPartOf)
                                    : edge.relation == Detail::FlowchartRelation::Aggregation ? Label(AccessibilityTextId::DiagramAggregatedBy)
                                    : edge.arrow                                              ? L" \u2192 "
                                                                                              : L" \u2014 ";
                DiagramAlternative({id(relationFrom), L" [", fromCardinality, L"]", action, id(relationTo), L" [", toCardinality, L"] ", edge.label, L"; "});
                return;
            }
            if (edge.relation == Detail::FlowchartRelation::Inheritance || edge.relation == Detail::FlowchartRelation::Realization ||
                edge.relation == Detail::FlowchartRelation::Composition || edge.relation == Detail::FlowchartRelation::Aggregation)
            {
                const auto action      = edge.relation == Detail::FlowchartRelation::Realization ? Label(AccessibilityTextId::DiagramImplements)
                                                                                                 : Label(AccessibilityTextId::DiagramInherits);
                const auto description = edge.relation == Detail::FlowchartRelation::Composition   ? Label(AccessibilityTextId::DiagramPartOf)
                                         : edge.relation == Detail::FlowchartRelation::Aggregation ? Label(AccessibilityTextId::DiagramAggregatedBy)
                                                                                                   : action;
                if (edge.label.empty())
                    DiagramAlternative({id(relationFrom), description, id(relationTo), L"; "});
                else
                    DiagramAlternative({id(relationFrom), L" (", edge.label, L")", description, id(relationTo), L"; "});
            }
            else if (edge.label.empty())
                DiagramAlternative({id(edge.from), edge.arrow ? L" \u2192 " : L" \u2014 ", id(edge.to), L"; "});
            else
                DiagramAlternative({id(edge.from), L" (", edge.label, edge.arrow ? L") \u2192 " : L") \u2014 ", id(edge.to), L"; "});
            return;
        }
        auto& extensions = Extensions();
        if (! extensions.CanAdmitObject())
        {
            admissionRefused = true;
            RejectDiagram(SemanticDiagnosticKind::DiagramCapacity, node.block.source, Label(AccessibilityTextId::NativeObjectCapacity));
            return;
        }
        auto& result   = extensions.diagrams.emplace_back();
        result.element = work.visit.element;
        result.graph   = work.graph;
        result.bodyUnits.assign(normalized.units.begin(), normalized.units.end());
        result.sourceEnd = node.block.content.last;
        extensions.records += graph.nodes.size() + graph.edges.size() + graph.groups.size();
        auto& element = ElementAt(work.visit.element);
        element.role  = SemanticRole::Diagram;
        element.title = graph.family == Detail::NativeDiagramFamily::State                ? Label(AccessibilityTextId::StateDiagramHelp)
                        : graph.family == Detail::NativeDiagramFamily::Class              ? Label(AccessibilityTextId::ClassDiagramHelp)
                        : graph.family == Detail::NativeDiagramFamily::Sequence           ? Label(AccessibilityTextId::SequenceDiagramHelp)
                        : graph.family == Detail::NativeDiagramFamily::Pie                ? Label(AccessibilityTextId::PieHelp)
                        : graph.family == Detail::NativeDiagramFamily::EntityRelationship ? Label(AccessibilityTextId::EntityRelationshipHelp)
                        : graph.family == Detail::NativeDiagramFamily::Gantt              ? Label(AccessibilityTextId::GanttHelp)
                        : graph.family == Detail::NativeDiagramFamily::Timeline           ? Label(AccessibilityTextId::EnterSource)
                        : graph.family == Detail::NativeDiagramFamily::Mindmap            ? Label(AccessibilityTextId::MindmapHelp)
                                                                                          : Label(AccessibilityTextId::FlowchartHelp);
        if (! graph.accessibleTitle.empty())
        {
            if (graph.accessibleDescription.empty())
                element.title = element.name;
            element.name = graph.accessibleTitle;
        }
        if (! graph.accessibleDescription.empty())
            element.title = graph.accessibleDescription;
        auto close = BeginLeafParagraph(work.visit);
        if (capacityExceeded)
            return;
        result.display = {output.Size(), output.Size() + 1u};
        output.Emit(L"\ufffc", node.block.source, DisplaySpanKind::Object, work.visit.flags, work.visit.heading);
        visits.push_back(close);
        diagram.reset();
    }
    Visit BeginLeafParagraph(Visit visit, bool exactSource = false)
    {
        auto close        = visit;
        close.kind        = visit.IsFooterRoot() ? Visit::Kind::FooterClose : Visit::Kind::BlockClose;
        close.exactSource = exactSource;
        close.paragraph   = Paragraph(visit, visit.element);
        if (close.paragraph == MarkdownNoNode)
            return close;
        // Only the header's actual source paragraph already owns its prefix.
        // A source clip may also reach a later nested list or sibling.
        if (! exactSource && visit.node != visit.prefixedParagraph)
            ParagraphPrefix(visit, visit.element, close.paragraph);
        if (capacityExceeded)
            return close;
        htmlDisplayFirst = output.Size();
        return close;
    }
    void LeafBlock(Visit visit, bool analyzeNative = true)
    {
        const auto& syntax = *document->_syntax;
        const auto& node   = syntax.Nodes()[visit.node];
        auto close         = visit;
        if (document->_sourceBlock == visit.node)
        {
            // A scoped editor needs the original envelope, not a reconstructed
            // or normalized body. One linear span keeps all Unicode source
            // ACPs, container prefixes and CRLF pairs directly addressable.
            visit.flags     = Code;
            visit.heading   = 0u;
            auto& element   = ElementAt(visit.element);
            element.role    = SemanticRole::Code;
            element.heading = 0u;
            element.title   = Label(AccessibilityTextId::EditingBlock);
            html.Reset();
            close = BeginLeafParagraph(visit, true);
            if (capacityExceeded)
                return;
            output.Emit(syntax.SliceInBlock(node.block.source), node.block.source, DisplaySpanKind::Source, Code, 0u);
            visits.push_back(close);
            return;
        }
        if (node.block.kind == MarkdownBlockKind::FrontMatter && node.block.closed && node.frontMatterKind != MarkdownFrontMatterKind::None &&
            std::ranges::none_of(syntax.Diagnostics(), [&](const auto& issue) { return issue.node == visit.node; }))
        {
            const auto states = Detail::SemanticExtensionAccess::Disclosures(*document);
            const auto found  = std::lower_bound(states.begin(), states.end(), node.identity, [](const auto& value, auto key) { return value.identity < key; });
            const bool expanded = found != states.end() && found->identity == node.identity && found->expanded;
            const auto header   = Element(SemanticRole::Disclosure, node.block.source, visit.element, node.identity);
            if (header == MarkdownNoNode)
                return;
            ElementAt(header).syntaxNode         = visit.node;
            ElementAt(header).disclosureExpanded = expanded;
            auto headerVisit                     = visit;
            headerVisit.flags &= ~Code;
            const auto paper = paperHeading && node.frontMatterKind == MarkdownFrontMatterKind::Yaml && visit.node == syntax.Nodes()[0].firstChild &&
                               ! paperHeading->title.empty();
            if (paper)
                headerVisit.heading = 1u;
            const auto paragraph = Paragraph(headerVisit, header);
            if (paragraph == MarkdownNoNode)
                return;
            if (paper)
                ParagraphAt(paragraph).alignment = MarkdownAlignment::Center;
            if (! paper)
                output.Generated(expanded ? L"\u25be " : L"\u25b8 ", node.block.content.first, headerVisit.flags, 0u);
            const auto title = paper ? std::wstring_view(paperHeading->title) : Label(AccessibilityTextId::Properties);
            output.Generated(title, node.block.content.first, headerVisit.flags | Bold, headerVisit.heading);
            ParagraphAt(paragraph).display.last = output.Size();
            if (paper && ! paperHeading->authors.empty())
            {
                output.Generated(L"\n", node.block.content.first, headerVisit.flags, 0u);
                headerVisit.heading = 0u;
                const auto authors  = Paragraph(headerVisit, header);
                if (authors == MarkdownNoNode)
                    return;
                ParagraphAt(authors).alignment = MarkdownAlignment::Center;
                output.Generated(paperHeading->authors, node.block.content.first, headerVisit.flags, 0u);
                ParagraphAt(authors).display.last = output.Size();
            }
            if (paper && ! paperHeading->authorDetails.empty())
            {
                output.Generated(L"\n", node.block.content.first, headerVisit.flags, 0u);
                headerVisit.heading = 0u;
                const auto details  = Paragraph(headerVisit, header);
                if (details == MarkdownNoNode)
                    return;
                output.Generated(paperHeading->authorDetails, node.block.content.first, headerVisit.flags, 0u);
                ParagraphAt(details).display.last = output.Size();
            }
            CloseElement(header, NameSource::Explicit);
            ElementAt(header).name.assign(title);
            output.Generated(L"\n", node.block.content.first, headerVisit.flags, 0u);
            if (expanded)
            {
                Detail::NormalizeSemanticLeaf(syntax, visit.node, normalized);
                Detail::SemanticValue content;
                Detail::SliceSemanticValue(normalized, node.block.content, content);
                document->_hasPropertiesBody = ! content.text.empty();
                close                        = BeginLeafParagraph(visit);
                if (capacityExceeded)
                    return;
                output.Value(content, visit.flags, 0u);
            }
            else
                close.kind = visit.IsFooterRoot() ? Visit::Kind::FooterClose : Visit::Kind::BlockClose;
            visits.push_back(close);
            return;
        }
        auto fenceInfo = syntax.SliceInBlock(node.block.info);
        while (! fenceInfo.empty() && (fenceInfo.back() == L' ' || fenceInfo.back() == L'\t'))
            fenceInfo.remove_suffix(1u);
        const bool mathFence = syntax.Profile() == MarkdownProfile::RichMarkdown && node.block.kind == MarkdownBlockKind::FencedCode &&
                               (fenceInfo == L"math" || fenceInfo == L"latex" || node.block.fenceMarker == L'$' || node.block.fenceMarker == L'[');
        if (mathFence && analyzeNative)
        {
            Detail::NormalizeSemanticLeaf(syntax, visit.node, normalized);
            auto& extensions          = Extensions();
            const bool sourceFallback = NativeSourceFallback(node.block.source);
            auto expression =
                node.block.closed && ! sourceFallback ? std::make_shared<MathExpression>(ParseMath(normalized.text)) : std::shared_ptr<MathExpression>{};
            const auto count = [](auto&& self, const MathNode& value) -> std::size_t
            {
                std::size_t result = 1u;
                for (const auto& child : value.children)
                    result += self(self, child);
                return result;
            };
            const auto records = expression ? count(count, expression->root) : 0u;
            if (expression && *expression && (! extensions.CanAdmitRecords(records) || ! extensions.CanAdmitObject()))
                admissionRefused = true;
            const bool capacity = NativeCapacityFallback(node.block.source) ||
                                  (expression && (expression->issue == MathIssue::Capacity ||
                                                  (*expression && (! extensions.CanAdmitRecords(records) || ! extensions.CanAdmitObject()))));
            auto& formula       = ElementAt(visit.element);
            formula.role        = SemanticRole::Math;
            formula.name        = normalized.text;
            const bool prepared = expression && *expression && ! capacity;
            if (prepared)
                visit.flags &= ~Code;
            close = BeginLeafParagraph(visit, ! prepared);
            if (capacityExceeded)
                return;
            if (prepared)
            {
                formula.title = Label(AccessibilityTextId::Equation);
                output.Emit(L"\ufffc", node.block.source, DisplaySpanKind::Object, visit.flags, visit.heading);
                extensions.maths.push_back({visit.element, std::move(expression), true});
                extensions.records += records;
            }
            else
            {
                PushDiagnostic({capacity ? SemanticDiagnosticKind::MathCapacity : SemanticDiagnosticKind::UnsupportedMath, node.block.source, visit.element});
                formula.title = ! node.block.closed && (node.block.fenceMarker == L'$' || node.block.fenceMarker == L'[')
                                    ? Label(AccessibilityTextId::UnclosedDisplayMath)
                                : ! node.block.closed ? Label(AccessibilityTextId::UnclosedMathFence)
                                : capacity            ? Label(AccessibilityTextId::EquationCapacity)
                                : sourceFallback      ? Label(AccessibilityTextId::EquationViewFallback)
                                                      : Label(AccessibilityTextId::UnsupportedEquation);
                output.Emit(syntax.SliceInBlock(node.block.source), node.block.source, DisplaySpanKind::Source, Code, 0u);
            }
            visits.push_back(close);
            return;
        }
        if (NativeSourceFallback(node.block.source))
        {
            if (node.block.kind == MarkdownBlockKind::FencedCode)
                DiagramDiagnostic(
                    visit,
                    NativeCapacityFallback(node.block.source) ? SemanticDiagnosticKind::DiagramCapacity : SemanticDiagnosticKind::UnsupportedDiagram,
                    node.block.source,
                    Label(NativeCapacityFallback(node.block.source) ? AccessibilityTextId::DiagramGeometryCapacity : AccessibilityTextId::UnsupportedDiagram));
            visit.flags   = Code;
            visit.heading = 0u;
            close         = BeginLeafParagraph(visit, true);
            if (capacityExceeded)
                return;
            output.Emit(syntax.SliceInBlock(node.block.source), node.block.source, DisplaySpanKind::Source, Code, 0u);
            visits.push_back(close);
            return;
        }
        Detail::NormalizeSemanticLeaf(syntax, visit.node, normalized);
        if (node.block.kind == MarkdownBlockKind::HtmlBlock)
            html.Block(normalized);
        else if (node.block.kind != MarkdownBlockKind::FencedCode && node.block.kind != MarkdownBlockKind::IndentedCode &&
                 node.block.kind != MarkdownBlockKind::FrontMatter && node.block.kind != MarkdownBlockKind::FootnoteDefinition)
            html.Inline(syntax, node, normalized);
        else
            html.Reset();
        ElementAt(visit.element).nativeHtml = html.valid;
        if (analyzeNative && StartDiagram(visit))
            return;
        if (capacityExceeded)
            return;
        if (node.block.kind == MarkdownBlockKind::HtmlBlock)
        {
            if (! html.valid)
                visit.flags |= Code;
            else if (html.wrapper)
            {
                const auto kind = *html.wrapper;
                if (kind == Detail::NativeHtmlKind::P || kind == Detail::NativeHtmlKind::Div)
                    for (const auto& tag : html.tags)
                        if (tag.kind == kind && ! tag.closing)
                        {
                            ElementAt(visit.element).alignment = tag.alignment;
                            break;
                        }
                if (Detail::HtmlHeading(kind))
                {
                    visit.heading                    = Detail::HtmlHeading(kind);
                    ElementAt(visit.element).role    = SemanticRole::Heading;
                    ElementAt(visit.element).heading = visit.heading;
                }
                else if (kind == Detail::NativeHtmlKind::Pre)
                    ElementAt(visit.element).role = SemanticRole::Code;
                else if (kind == Detail::NativeHtmlKind::Hr)
                    ElementAt(visit.element).role = SemanticRole::Rule;
                else
                    ElementAt(visit.element).role = SemanticRole::Paragraph;
            }
        }
        close = BeginLeafParagraph(visit);
        if (capacityExceeded)
            return;
        if (html.present && ! html.valid)
        {
            Detail::SemanticValue literal;
            // A callout's own paragraph has already projected its header line
            // (marker and label); the literal body starts after it, exactly
            // where the inline visits of a valid body would (skipUntil).
            if (node.block.kind != MarkdownBlockKind::HtmlBlock && node.firstInline != MarkdownNoNode)
                Detail::SliceSemanticValue(
                    normalized, {std::max(syntax.Inlines()[node.firstInline].source.first, visit.skipUntil), node.block.source.last}, literal);
            else if (visit.skipUntil > node.block.source.first)
                Detail::SliceSemanticValue(normalized, {visit.skipUntil, node.block.source.last}, literal);
            else
                literal = WithoutTaskMarker(visit.node, literal);
            output.Value(literal, visit.flags | Code, visit.heading);
        }
        else if (node.block.kind == MarkdownBlockKind::HtmlBlock)
            HtmlBlock(visit);
        else if (node.firstInline != MarkdownNoNode)
        {
            visits.push_back(close);
            auto inlineVisit   = visit;
            inlineVisit.kind   = Visit::Kind::Inline;
            inlineVisit.node   = node.firstInline;
            inlineVisit.parent = visit.element;
            visits.push_back(inlineVisit);
            return;
        }
        else if (node.block.kind == MarkdownBlockKind::ThematicBreak)
            output.Emit(L"\ufffc", node.block.source, DisplaySpanKind::Object, visit.flags, visit.heading);
        else
        {
            Detail::SemanticValue content;
            output.Value(WithoutTaskMarker(visit.node, content), visit.flags, visit.heading);
        }

        visits.push_back(close);
    }
    void Block(Visit visit)
    {
        const auto& syntax = *document->_syntax;
        const auto& nodes  = syntax.Nodes();
        const auto& node   = nodes[visit.node];
        if (visit.IsClose())
        {
            if (visit.IsFooterRoot())
            {
                Visit backlinks;
                backlinks.kind   = Visit::Kind::Backlink;
                backlinks.node   = Footer(visit.node);
                backlinks.parent = visit.element;
                backlinks.indent = visit.indent;
                visits.push_back(backlinks);
                return;
            }
            if (visit.paragraph != MarkdownNoNode)
            {
                auto& paragraph = ParagraphAt(visit.paragraph);
                if (html.valid && output.Size() == htmlDisplayFirst)
                {
                    paragraph.emptyInsertion = html.emptyInsertion;
                    output.Generated(L" ", html.emptyInsertion, visit.flags, visit.heading);
                }
                if (output.Size() == paragraph.display.first)
                    output.Generated(L" ", node.block.content.first, visit.flags, visit.heading);
                paragraph.display.last = output.Size();
                CloseElement(visit.element);
                const bool hasNextCell = visit.table != MarkdownNoNode && visit.column + 1u < visit.columns;
                // An exact-source leaf already ends its line with its own CR (a CR-only line end): a generated LF after it
                // would join the two into one CRLF across spans, which no map admits.
                if (hasNextCell || output.Empty() || (output.Back() != L'\n' && output.Back() != L'\r'))
                    output.Generated(hasNextCell ? L"\t" : L"\n", visit.exactSource ? node.block.source.last : node.block.content.last);
            }
            else
                CloseElement(visit.element);
            return;
        }
        if (! visit.IsFooterRoot() && node.nextSibling != MarkdownNoNode)
        {
            auto sibling = visit;
            sibling.node = node.nextSibling;
            if (visit.table != MarkdownNoNode && nodes[visit.node].block.kind == MarkdownBlockKind::TableCell)
                ++sibling.column;
            visits.push_back(sibling);
        }
        if (node.block.kind == MarkdownBlockKind::BlankLine || node.block.kind == MarkdownBlockKind::ReferenceDefinition)
            return;
        if (std::ranges::binary_search(Detail::SemanticExtensionAccess::AbbreviationNodes(*document), visit.node))
            return;
        if (DefinitionList(visit))
            return;
        // Used primary definitions are projected once at the document root in
        // reference order. Unused/duplicate definitions stay literal in place.
        if (Footer(visit.node) != MarkdownNoNode && ! visit.IsFooterRoot())
            return;
        const auto callout = FindCallout(node);
        visit.element      = Element(visit.IsFooterRoot() ? SemanticRole::Footnote
                                     : callout            ? SemanticRole::Callout
                                                          : BlockRole(node.block.kind),
                                     node.block.source,
                                     visit.parent,
                                     node.identity);
        if (visit.element == MarkdownNoNode)
            return;
        ElementAt(visit.element).syntaxNode  = visit.node;
        ElementAt(visit.element).heading     = node.block.heading;
        ElementAt(visit.element).alignment   = node.alignment;
        ElementAt(visit.element).tableHeader = node.tableHeader;
        ElementAt(visit.element).task        = node.task;
        if (visit.IsFooterRoot())
        {
            ElementAt(visit.element).name.assign(NamedNumber(AccessibilityTextId::FootnoteName, syntax.Footnotes()[Footer(visit.node)].ordinal));
            ++visit.indent;
        }
        if (node.block.kind == MarkdownBlockKind::ListItem || node.block.kind == MarkdownBlockKind::BlockQuote)
            ++visit.indent;
        visit.heading = node.block.heading;
        if (node.block.kind == MarkdownBlockKind::FencedCode || node.block.kind == MarkdownBlockKind::IndentedCode ||
            node.block.kind == MarkdownBlockKind::FrontMatter || (node.block.kind == MarkdownBlockKind::FootnoteDefinition && ! visit.IsFooterRoot()))
            visit.flags |= Code;
        if (node.block.kind == MarkdownBlockKind::FrontMatter && ! node.block.closed)
            ElementAt(visit.element).title =
                node.frontMatterKind == MarkdownFrontMatterKind::Yaml ? Label(AccessibilityTextId::UnclosedYaml) : Label(AccessibilityTextId::UnclosedToml);
        if (node.block.kind == MarkdownBlockKind::FrontMatter && node.block.closed && node.frontMatterKind == MarkdownFrontMatterKind::Toml)
        {
            for (const auto& issue : syntax.Diagnostics())
            {
                if (issue.node != visit.node)
                    continue;
                if (issue.code == MarkdownDiagnosticCode::InvalidTomlFrontMatter)
                    ElementAt(visit.element).title = Label(AccessibilityTextId::InvalidToml);
                else if (issue.code == MarkdownDiagnosticCode::TomlFrontMatterCapacity)
                    ElementAt(visit.element).title = Label(AccessibilityTextId::TomlCapacity);
            }
        }
        if (node.block.kind == MarkdownBlockKind::FrontMatter && node.block.closed && node.frontMatterKind == MarkdownFrontMatterKind::Yaml)
        {
            for (const auto& issue : syntax.Diagnostics())
            {
                if (issue.node != visit.node)
                    continue;
                switch (issue.code)
                {
                    case MarkdownDiagnosticCode::InvalidYamlFrontMatter: ElementAt(visit.element).title = Label(AccessibilityTextId::InvalidYaml); break;
                    case MarkdownDiagnosticCode::DuplicateYamlKey: ElementAt(visit.element).title = Label(AccessibilityTextId::YamlDuplicateKey); break;
                    case MarkdownDiagnosticCode::UnresolvedYamlAlias: ElementAt(visit.element).title = Label(AccessibilityTextId::YamlUnresolvedAlias); break;
                    case MarkdownDiagnosticCode::YamlFrontMatterCapacity: ElementAt(visit.element).title = Label(AccessibilityTextId::YamlCapacity); break;
                    case MarkdownDiagnosticCode::UnclosedFrontMatter:
                    case MarkdownDiagnosticCode::DuplicateFootnoteDefinition:
                    case MarkdownDiagnosticCode::UndefinedFootnote:
                    case MarkdownDiagnosticCode::InvalidTomlFrontMatter:
                    case MarkdownDiagnosticCode::TomlFrontMatterCapacity:
                    default: break;
                }
            }
        }
        if (node.tableHeader)
            visit.flags |= Bold;
        if (node.block.kind == MarkdownBlockKind::Table)
        {
            visit.table = visit.element;
            if (node.firstChild != MarkdownNoNode)
                for (auto cell = nodes[node.firstChild].firstChild; cell != MarkdownNoNode; cell = nodes[cell].nextSibling)
                    ++visit.columns;
            ElementAt(visit.element).columns = visit.columns;
        }
        if (node.block.kind == MarkdownBlockKind::TableRow && visit.table != MarkdownNoNode)
            visit.row = ElementAt(visit.table).rows++;
        if (node.block.kind == MarkdownBlockKind::List)
        {
            auto number = node.listStart;
            for (auto item = node.firstChild; item != MarkdownNoNode; item = nodes[item].nextSibling)
                ordinals[item] = number++;
        }
        if (node.block.kind == MarkdownBlockKind::ListItem && SeparateMarker(nodes, node))
        {
            const auto paragraph = Paragraph(visit, visit.element);
            if (paragraph == MarkdownNoNode)
                return;
            Marker(visit.node, node.block.content.first, visit.flags, visit.heading);
            ParagraphAt(paragraph).display.last = output.Size();
            ParagraphAt(paragraph).markerEnd    = output.Size();
            ParagraphAt(paragraph).markerOwner  = visit.node;
            output.Generated(L"\n", node.block.content.first);
        }
        bool calloutExpanded = true;
        if (callout)
        {
            ElementAt(visit.element).calloutTone = callout->tone;
            document->_hasCallouts               = true;
            ++callouts;
            const auto states = Detail::SemanticExtensionAccess::Disclosures(*document);
            const auto found  = std::lower_bound(states.begin(), states.end(), node.identity, [](const auto& value, auto key) { return value.identity < key; });
            calloutExpanded   = ! callout->foldable || (found == states.end() || found->identity != node.identity ? callout->expanded : found->expanded);
            const auto role   = callout->foldable ? SemanticRole::Disclosure : SemanticRole::Paragraph;
            const auto header = Element(role, callout->marker, visit.element, node.identity);
            if (header == MarkdownNoNode)
                return;
            ElementAt(header).syntaxNode         = visit.node;
            ElementAt(header).disclosureExpanded = calloutExpanded;
            ElementAt(header).calloutTone        = callout->tone;
            auto headingVisit                    = visit;
            headingVisit.node                    = callout->paragraph;
            const auto paragraph                 = Paragraph(headingVisit, header);
            if (paragraph == MarkdownNoNode)
                return;
            Detail::NormalizeSemanticLeaf(syntax, headingVisit.node, normalized);
            ParagraphPrefix(headingVisit, header, paragraph);
            if (capacityExceeded)
                return;
            if (callout->foldable)
                output.Generated(calloutExpanded ? L"\u25be " : L"\u25b8 ", callout->marker.first, Bold, 0u);
            if (callout->tone != CalloutTone::Default)
            {
                const auto icon = callout->tone == CalloutTone::Information ? L"\u24d8 "
                                  : callout->tone == CalloutTone::Note      ? L"\u25cb "
                                  : callout->tone == CalloutTone::Stop      ? L"\u2298 "
                                                                            : L"! ";
                output.Generated(icon, callout->marker.first, Bold, 0u);
            }
            const auto label = callout->defaultLabel.empty() ? syntax.SliceInBlock(callout->label) : callout->defaultLabel;
            output.Emit(label, callout->label, callout->defaultLabel.empty() ? DisplaySpanKind::Source : DisplaySpanKind::Transformed, Bold, 0u);
            ParagraphAt(paragraph).display.last = output.Size();
            CloseElement(header, NameSource::Explicit);
            ElementAt(header).name.assign(label);
            ElementAt(visit.element).name.assign(label);
            output.Generated(L"\n", callout->marker.last, visit.flags, 0u);
        }
        auto close = visit;
        close.kind = visit.IsFooterRoot() ? Visit::Kind::FooterClose : Visit::Kind::BlockClose;
        if (visit.IsFooterRoot() && FirstVisibleChild(nodes, node) == MarkdownNoNode)
        {
            const auto paragraph = Paragraph(visit, visit.element);
            if (paragraph == MarkdownNoNode)
                return;
            ParagraphAt(paragraph).emptyInsertion = node.block.content.first;
            output.Generated(NumberLabel({}, syntax.Footnotes()[Footer(visit.node)].ordinal, L". "), node.block.content.first);
            ParagraphAt(paragraph).display.last = output.Size();
            output.Generated(L"\n", node.block.content.last);
        }
        else if (Leaf(node.block.kind) && ! visit.IsFooterRoot())
        {
            LeafBlock(visit);
            return;
        }
        visits.push_back(close);
        if ((! Leaf(node.block.kind) || visit.IsFooterRoot()) && node.firstChild != MarkdownNoNode && (! callout || calloutExpanded))
        {
            auto child = visit;
            child.node = callout && nodes[node.firstChild].block.source.last <= callout->skipUntil ? nodes[node.firstChild].nextSibling : node.firstChild;
            if (child.node == MarkdownNoNode)
                return;
            if (callout)
            {
                child.skipUntil         = callout->skipUntil;
                child.prefixedParagraph = callout->paragraph;
            }
            child.parent = visit.element;
            child.column = 0u;
            child.kind   = Visit::Kind::Block;
            visits.push_back(child);
        }
    }
    void Backlink(Visit visit)
    {
        const auto& note       = document->_syntax->Footnotes()[visit.node];
        const auto& definition = document->_syntax->Nodes()[note.definition];
        const auto anchor      = definition.block.source.last;
        if (! visit.column)
        {
            visit.element = Element(SemanticRole::Paragraph, {anchor, anchor}, visit.parent);
            if (visit.element == MarkdownNoNode)
                return;
            auto paragraphVisit = visit;
            paragraphVisit.node = note.definition;
            visit.paragraph     = Paragraph(paragraphVisit, visit.element);
            if (visit.paragraph == MarkdownNoNode)
                return;
            ParagraphAt(visit.paragraph).emptyInsertion = anchor;
        }
        if (visit.column < note.references.size())
        {
            if (visit.column)
                output.Generated(L" ", anchor);
            const auto element = Element(SemanticRole::FootnoteBacklink, {anchor, anchor}, visit.element);
            if (element == MarkdownNoNode)
                return;
            PushNavigation({element, document->_syntax->Inlines()[note.references[visit.column]].source});
            output.Generated(NumberLabel(L"\u21a9", visit.column + 1u), anchor, Link);
            auto& target        = ElementAt(element);
            target.display.last = output.Size();
            target.name.assign(NamedNumber(AccessibilityTextId::ReturnToReference, visit.column + 1u, note.ordinal));
            target.title.assign(NamedNumber(AccessibilityTextId::ReturnToReferenceHelp, visit.column + 1u, note.ordinal));
            ++visit.column;
            visits.push_back(visit);
            return;
        }
        ParagraphAt(visit.paragraph).display.last = output.Size();
        CloseElement(visit.element);
        output.Generated(L"\n", anchor);
        CloseElement(visit.parent);
    }
    bool Step()
    {
        if (abbreviationWork)
        {
            AdvanceAbbreviationText();
            return false;
        }
        if (abbreviationPending)
        {
            if (abbreviationCursor < document->_syntax->Nodes().size() && abbreviations.size() < 128u)
            {
                PrepareAbbreviation(abbreviationCursor++);
                return false;
            }
            std::ranges::sort(abbreviations, {}, &Abbreviation::key);
            abbreviationPending = false;
            return false;
        }
        if (diagram)
        {
            AdvanceDiagram();
            return false;
        }
        if (visits.empty())
        {
            if (nextFooter < footerOrder.size())
            {
                Visit footer;
                footer.kind   = Visit::Kind::FooterBlock;
                footer.node   = document->_syntax->Footnotes()[footerOrder[nextFooter++]].definition;
                footer.parent = 0u;
                visits.push_back(footer);
                return false;
            }
            if (paperHeading && paperHeading->appendReferences && ! cited.empty() && bibliographyLine <= cited.size())
            {
                PaperBibliographyLine();
                return false;
            }
            CloseElement(0u);
            CloseStage();
#if DXUI_ENABLE_DIAGNOSTICS
            if (Detail::testSemanticMapDefect)
                for (auto stage = stages.rbegin(); stage != stages.rend(); ++stage)
                    if (! stage->spans.empty())
                    {
                        stage->spans.pop_back();
                        break;
                    }
#endif
            return Publish();
        }
        auto visit = visits.back();
        visits.pop_back();
        switch (visit.kind)
        {
            case Visit::Kind::Backlink: Backlink(visit); break;
            case Visit::Kind::DefinitionPart: DefinitionPart(visit); break;
            case Visit::Kind::DefinitionClose: FinishDefinitionPart(visit); break;
            case Visit::Kind::Inline:
            case Visit::Kind::InlineClose: Inline(visit); break;
            case Visit::Kind::Block:
                if (visit.parent == 0u && visit.node != 0u && nextFooter < footerBefore.size() &&
                    footerBefore[nextFooter] <= document->_syntax->Nodes()[visit.node].block.source.first)
                {
                    visits.push_back(visit);
                    Visit footer;
                    footer.kind   = Visit::Kind::FooterBlock;
                    footer.node   = document->_syntax->Footnotes()[footerOrder[nextFooter++]].definition;
                    footer.parent = 0u;
                    visits.push_back(footer);
                    return false;
                }
                if (visit.parent == 0u && visit.node != 0u && ! TopLevel(visit))
                    return false;
                Block(visit);
                break;
            case Visit::Kind::BlockClose:
                if (visit.node == 0u)
                {
                    RecordCut(MarkdownNoNode);
                    FinishHeadings();
                }
                Block(visit);
                break;
            case Visit::Kind::FooterBlock:
            case Visit::Kind::FooterClose: Block(visit); break;
        }
        return false;
    }
    // ---- Publication (plan item W7.1): staged blocks become bodies; the index shares every other body and leaf. ----
    static void AppendSourceFormat(std::vector<StyleRun>& result, std::size_t first, std::size_t last, unsigned flags, unsigned heading)
    {
        if (first == last)
            return;
        if (! result.empty() && result.back().start + result.back().length == first && result.back().flags == flags && result.back().heading == heading)
            result.back().length += last - first;
        else
            result.push_back({first, last - first, flags, heading});
    }
    // Format units for source [sourceFirst, sourceLast) from the display window [displayFirst, displayLast) that projects
    // exactly that source, read from the staged pieces (runs and spans, absolute and in display order).
    static void SourceFormats(const std::vector<StyleRun>& runs,
                              const std::vector<DisplaySpan>& spans,
                              std::size_t displayFirst,
                              std::size_t displayLast,
                              std::size_t sourceFirst,
                              std::size_t sourceLast,
                              std::vector<StyleRun>& result)
    {
        // Runs are a sorted, complete display partition. Convert only primary source owners, then fill hidden syntax with the
        // unformatted style. This happens once with map publication, never in UIA or composition.
        std::vector<StyleRun> mapped(0u);
        for (auto item = std::upper_bound(spans.begin(), spans.end(), displayFirst, [](auto value, const auto& span) { return value < span.display.last; });
             item != spans.end() && item->display.first < displayLast;
             ++item)
        {
            if (! item->primary || item->source.first == item->source.last)
                continue;
            auto span    = *item;
            span.display = {std::max(displayFirst, item->display.first), std::min(displayLast, item->display.last)};
            if (span.kind == DisplaySpanKind::Source)
                span.source = {item->source.first + span.display.first - item->display.first, item->source.first + span.display.last - item->display.first};
            auto run = std::lower_bound(
                runs.begin(), runs.end(), span.display.first, [](const auto& entry, auto first) { return entry.start + entry.length <= first; });
            for (; run != runs.end() && run->start < span.display.last; ++run)
            {
                const bool exact = span.kind == DisplaySpanKind::Source;
                const auto first = exact ? span.source.first + std::max(run->start, span.display.first) - span.display.first : span.source.first;
                const auto last  = exact ? span.source.first + std::min(run->start + run->length, span.display.last) - span.display.first : span.source.last;
                if (first < last)
                    mapped.push_back({first, last - first, run->flags, run->heading});
            }
        }
        std::ranges::sort(mapped, {}, &StyleRun::start);
        std::size_t cursor = sourceFirst;
        for (const auto& run : mapped)
        {
            if (run.start < cursor)
            {
                // A multi-scalar transformed object can have several identical display runs. Conflicting attributes would
                // be ambiguous.
                if (result.empty() || run.start < result.back().start || run.start + run.length > cursor || result.back().flags != run.flags ||
                    result.back().heading != run.heading)
                    Failure::FailContract(E_UNEXPECTED);
                continue;
            }
            AppendSourceFormat(result, cursor, run.start, Regular, 0u);
            AppendSourceFormat(result, run.start, run.start + run.length, run.flags, run.heading);
            cursor = run.start + run.length;
        }
        AppendSourceFormat(result, cursor, sourceLast, Regular, 0u);
    }
    // The pieces of a source partition that lie in [first, last), clipped.
    static void ClipRuns(const std::vector<StyleRun>& runs, std::size_t first, std::size_t last, std::vector<StyleRun>& output)
    {
        output.clear();
        auto run = std::upper_bound(runs.begin(), runs.end(), first, [](auto value, const auto& item) { return value < item.start + item.length; });
        for (; run != runs.end() && run->start < last; ++run)
        {
            const auto begin = std::max(first, run->start), end = std::min(last, run->start + run->length);
            if (begin < end)
                output.push_back({begin, end - begin, run->flags, run->heading});
        }
    }
    static bool PlainGap(const std::vector<StyleRun>& pieces, std::size_t gap) noexcept
    {
        return pieces.empty() ? gap == 0u
                              : pieces.size() == 1u && pieces.front().flags == Regular && pieces.front().heading == 0u && pieces.front().length == gap;
    }
    // Library-private admission of one staged block with the public map rules (SourceDisplayMap::TryBuild): ranges in
    // bounds on scalar/CRLF boundaries, one contiguous display partition, kind and primary rules, and source-backed text
    // equal to its source. local reports whether every span's source lies in the block's own source range; a block that
    // is not local is admitted again with the whole publication.
    SourceResult AdmitStage(const Stage& stage, bool& local) const
    {
        const auto& syntax = *document->_syntax;
        const auto source  = syntax.Source();
        if (! IsValidSourceUtf16(stage.text))
            return SourceResult::InvalidSource;
        local           = true;
        auto displayEnd = stage.display;
        std::wstring buffer(0u, L' ');
        for (const auto& span : stage.spans)
        {
            const auto first = span.display.first - stage.display, last = span.display.last - stage.display;
            if (span.source.first > span.source.last || span.source.last > source.size() || ! IsEditBoundary(source, span.source.first) ||
                ! IsEditBoundary(source, span.source.last) || span.display.first != displayEnd || span.display.first >= span.display.last ||
                last > stage.text.size() || ! IsEditBoundary(stage.text, first) || ! IsEditBoundary(stage.text, last))
                return SourceResult::InvalidRange;
            displayEnd = span.display.last;
            switch (span.kind)
            {
                case DisplaySpanKind::Generated:
                    if (span.primary || span.source.first != span.source.last)
                        return SourceResult::InvalidRange;
                    break;
                case DisplaySpanKind::Source:
                    if (span.source.last - span.source.first != last - first ||
                        syntax.Slice(span.source, buffer) != std::wstring_view(stage.text).substr(first, last - first))
                        return SourceResult::InvalidRange;
                    [[fallthrough]];
                case DisplaySpanKind::Transformed:
                case DisplaySpanKind::Object:
                    if (span.source.first == span.source.last)
                        return SourceResult::InvalidRange;
                    break;
                default: return SourceResult::InvalidRange;
            }
            if (stage.node == MarkdownNoNode || span.source.first < stage.source.first || span.source.last > stage.source.last)
                local = false;
        }
        if (displayEnd != stage.display + stage.text.size())
            return SourceResult::InvalidRange;
        // Primary ownership: disjoint primary sources; every repetition names an exact primary of the same kind.
        std::vector<std::uint32_t> primary(0u);
        for (std::size_t i = 0u; i < stage.spans.size(); ++i)
            if (stage.spans[i].primary)
                primary.push_back(static_cast<std::uint32_t>(i));
        std::ranges::sort(primary, [&](auto a, auto b) { return stage.spans[a].source.first < stage.spans[b].source.first; });
        for (std::size_t i = 1u; i < primary.size(); ++i)
            if (stage.spans[primary[i]].source.first < stage.spans[primary[i - 1u]].source.last)
                return SourceResult::InvalidRange;
        if (local)
            for (const auto& span : stage.spans)
            {
                if (span.primary || span.kind == DisplaySpanKind::Generated)
                    continue;
                const auto found = std::upper_bound(primary.begin(), primary.end(), span.source.first, [&](std::size_t value, std::uint32_t index) {
                    return value < stage.spans[index].source.first;
                });
                if (found == primary.begin())
                    return SourceResult::InvalidRange;
                const auto ownerIndex = *std::prev(found);
                const auto& owner     = stage.spans[ownerIndex];
                if (owner.source != span.source || owner.kind != span.kind)
                    return SourceResult::InvalidRange;
            }
        return SourceResult::Success;
    }
    // Whether range lies inside one root partition entry of the syntax (a view of it is then one stored piece).
    bool InOneRoot(MarkdownRange range) const noexcept
    {
        if (range.first >= range.last)
            return false;
        const auto roots = document->_syntax->Blocks();
        const auto root =
            std::upper_bound(roots.begin(), roots.end(), range.first, [](std::size_t at, const MarkdownBlock& block) { return at < block.source.last; });
        return root != roots.end() && root->source.first <= range.first && range.last <= root->source.last;
    }
    // A stored text: a view of the block's display text, of the syntax source, or the body's pool.
    Detail::SemanticTextRef StoreText(Detail::SemanticBlockBody& body,
                                      std::wstring_view text,
                                      MarkdownRange display,
                                      MarkdownRange source,
                                      std::size_t displayBase,
                                      std::size_t sourceBase) const
    {
        using Kind = Detail::SemanticTextRef::Kind;
        if (text.empty())
            return {};
        if (display.first >= displayBase && display.first <= display.last && display.last - displayBase <= body.display.size())
        {
            const auto view = std::wstring_view(body.display).substr(display.first - displayBase, display.last - display.first);
            if (view.ends_with(text))
                return {Kind::Display,
                        static_cast<std::uint32_t>(display.last - displayBase - text.size()),
                        static_cast<std::uint32_t>(display.last - displayBase)};
        }
        if (InOneRoot(source))
        {
            const auto slice = document->_syntax->SliceInBlock(source);
            if (const auto at = slice.find(text); at != slice.npos)
                return {Kind::Source,
                        static_cast<std::uint32_t>(source.first + at - sourceBase),
                        static_cast<std::uint32_t>(source.first + at + text.size() - sourceBase)};
        }
        const auto first = body.strings.size();
        body.strings.append(text);
        return {Kind::Owned, static_cast<std::uint32_t>(first), static_cast<std::uint32_t>(body.strings.size())};
    }
    // One staged block as a body, every value made block-relative (the tail keeps source and node values as they are).
    std::shared_ptr<Detail::SemanticBlockBody> MakeBody(Stage& stage, std::size_t nodeBase, bool local)
    {
        using Record           = Detail::SemanticElementRecord;
        const bool tail        = stage.node == MarkdownNoNode;
        const auto sourceBase  = tail ? 0u : stage.source.first;
        const auto nodeOffset  = tail ? 0u : nodeBase;
        const auto elementBase = stage.element, displayBase = stage.display;
        const auto relative = [](std::size_t value, std::size_t base) { return value == MarkdownNoNode ? MarkdownNoNode : value - base; };
        const auto range    = [](MarkdownRange value, std::size_t base) { return MarkdownRange{value.first - base, value.last - base}; };
        auto body           = std::make_shared<Detail::SemanticBlockBody>();
        body->kind          = stage.kind;
        body->absolute      = tail;
        body->local         = local;
        body->sourceLength  = tail ? 0u : stage.source.last - stage.source.first;
        body->display.swap(stage.text);
        body->elements.reserve(stage.elements.size());
        const auto end = elementBase + stage.elements.size();
        for (std::size_t at = 0u; at < stage.elements.size(); ++at)
        {
            const auto& data   = stage.elements[at];
            auto& record       = body->elements.emplace_back();
            record.role        = data.role;
            record.source      = range(data.source, sourceBase);
            record.display     = range(data.display, displayBase);
            record.taskMarker  = data.role == SemanticRole::Task ? range(data.taskMarker, sourceBase) : data.taskMarker;
            record.parent      = data.parent == 0u ? Record::kDocumentParent : relative(data.parent, elementBase);
            record.firstChild  = relative(data.firstChild, elementBase);
            record.nextSibling = data.parent == 0u && (data.nextSibling == MarkdownNoNode || data.nextSibling >= end) ? Record::kNextTopLevel
                                                                                                                      : relative(data.nextSibling, elementBase);
            if (data.parent == 0u && body->topElement == MarkdownNoNode)
                body->topElement = at;
            record.blockIdentity      = data.blockIdentity;
            record.syntaxNode         = relative(data.syntaxNode, nodeOffset);
            record.heading            = data.heading;
            record.task               = data.task;
            record.alignment          = data.alignment;
            record.tableHeader        = data.tableHeader;
            record.nativeHtml         = data.nativeHtml;
            record.wiki               = data.wiki;
            record.disclosureExpanded = data.disclosureExpanded;
            record.calloutTone        = data.calloutTone;
            record.rows               = data.rows;
            record.columns            = data.columns;
            record.imageWidth         = data.imageWidth;
            record.imageHeight        = data.imageHeight;
            record.name               = StoreText(*body, data.name, data.display, data.source, displayBase, sourceBase);
            record.destination        = StoreText(*body, data.destination, data.display, data.source, displayBase, sourceBase);
            record.title              = StoreText(*body, data.title, data.display, data.source, displayBase, sourceBase);
        }
        body->paragraphs.reserve(stage.paragraphs.size());
        for (auto paragraph : stage.paragraphs)
        {
            paragraph.display = range(paragraph.display, displayBase);
            paragraph.element -= elementBase;
            paragraph.syntaxNode = relative(paragraph.syntaxNode, nodeOffset);
            paragraph.table      = relative(paragraph.table, elementBase);
            if (paragraph.markerEnd)
                paragraph.markerEnd -= displayBase;
            paragraph.markerOwner    = relative(paragraph.markerOwner, nodeOffset);
            paragraph.emptyInsertion = relative(paragraph.emptyInsertion, sourceBase);
            body->paragraphs.push_back(paragraph);
        }
        body->headings.reserve(stage.headings.size());
        for (const auto& heading : stage.headings)
        {
            const auto& element = stage.elements[heading.element - elementBase];
            body->headings.push_back({heading.element - elementBase,
                                      heading.level,
                                      range(heading.source, sourceBase),
                                      range(heading.target, sourceBase),
                                      StoreText(*body, heading.name, element.display, element.source, displayBase, sourceBase)});
        }
        for (auto diagnostic : stage.diagnostics)
        {
            diagnostic.element -= elementBase;
            diagnostic.source = range(diagnostic.source, sourceBase);
            body->diagnostics.push_back(diagnostic);
        }
        for (auto item : stage.navigation)
        {
            item.element -= elementBase;
            item.target = range(item.target, sourceBase);
            body->navigation.push_back(item);
        }
        body->spans.reserve(stage.spans.size());
        for (auto span : stage.spans)
        {
            span.display = range(span.display, displayBase);
            span.source  = range(span.source, sourceBase);
            body->spans.push_back(span);
        }
        for (auto run : stage.runs)
        {
            run.start -= displayBase;
            body->runs.push_back(run);
        }
        for (auto run : stage.sourceRuns)
        {
            run.start -= sourceBase;
            body->sourceRuns.push_back(run);
        }
        for (auto run : stage.gapRuns)
        {
            run.start -= sourceBase;
            body->gapRuns.push_back(run);
        }
        // Source order of the primary spans when the display order is not (or a long run of repetitions separates them):
        // the rule of SourceDisplayMap's primary index, applied to the block.
        constexpr std::size_t MaximumSecondaryRun = 16u;
        bool monotonic                            = local;
        std::size_t run                           = 0u;
        for (std::size_t i = 0u; i < body->spans.size() && monotonic; ++i)
        {
            if (i && body->spans[i].source.first < body->spans[i - 1u].source.first)
                monotonic = false;
            run = body->spans[i].primary ? 0u : run + 1u;
            if (run > MaximumSecondaryRun)
                monotonic = false;
        }
        if (! monotonic)
        {
            for (std::size_t i = 0u; i < body->spans.size(); ++i)
                if (body->spans[i].primary)
                    body->primaryOrder.push_back(static_cast<std::uint32_t>(i));
            std::ranges::sort(body->primaryOrder,
                              [&](auto a, auto b) { return body->spans[a].source.first + sourceBase < body->spans[b].source.first + sourceBase; });
        }
        body->maths      = stage.mathsEnd - stage.maths;
        body->images     = stage.imagesEnd - stage.images;
        body->diagrams   = stage.diagramsEnd - stage.diagrams;
        body->records    = stage.recordsEnd - stage.records;
        body->candidates = stage.candidatesEnd - stage.candidates;
        body->callouts   = stage.calloutsEnd - stage.callouts;
        body->shareable  = local && body->gapRuns.empty();
        return body;
    }
    static std::shared_ptr<const Detail::SemanticSlugs> MakeSlugs(const Stage& stage)
    {
        if (stage.headings.empty())
            return {};
        auto slugs = std::make_shared<Detail::SemanticSlugs>();
        for (const auto& heading : stage.headings)
        {
            slugs->text.append(heading.slug);
            slugs->ends.push_back(static_cast<std::uint32_t>(slugs->text.size()));
        }
        return slugs;
    }
    // The state a block's join and gap flags are judged against: the previous block's last pieces.
    struct Predecessor
    {
        std::optional<DisplaySpan> span;
        std::optional<StyleRun> run, sourcePiece;
        std::size_t sourceEnd{};
    };
    using Bases = std::array<std::size_t, Detail::BaseCount>;
    // Fill a new entry's flags from its body and predecessor, and move the predecessor past it.
    static void Judge(Detail::SemanticBlockEntry& entry, const Bases& base, Predecessor& predecessor) noexcept
    {
        const auto& body       = *entry.body;
        const auto sourceBase  = body.absolute ? 0u : base[Detail::BaseSource];
        const auto displayBase = base[Detail::BaseDisplay];
        const auto absolute    = [&](const DisplaySpan& piece)
        {
            return DisplaySpan{{piece.source.first + sourceBase, piece.source.last + sourceBase}, Shift(piece.display, displayBase), piece.kind, piece.primary};
        };
        const auto same              = [](const StyleRun& a, const StyleRun& b) noexcept { return a.flags == b.flags && a.heading == b.heading; };
        entry.spanJoins              = ! body.spans.empty() && predecessor.span && Detail::SpanContinues(*predecessor.span, absolute(body.spans.front()));
        entry.runJoins               = ! body.runs.empty() && predecessor.run && same(*predecessor.run, body.runs.front());
        entry.gap                    = static_cast<std::uint32_t>(base[Detail::BaseSource] - predecessor.sourceEnd);
        std::optional<StyleRun> last = predecessor.sourcePiece;
        const auto gapPieces         = body.gapRuns.empty() ? (entry.gap ? 1u : 0u) : body.gapRuns.size();
        if (gapPieces)
        {
            const StyleRun first  = body.gapRuns.empty() ? StyleRun{0u, entry.gap, Regular, 0u} : body.gapRuns.front();
            entry.sourceGapStarts = ! last || ! same(*last, first);
            last                  = body.gapRuns.empty() ? first : body.gapRuns.back();
        }
        entry.sourceRunJoins = ! body.sourceRuns.empty() && last && same(*last, body.sourceRuns.front());
        if (! body.sourceRuns.empty())
            last = body.sourceRuns.back();
        predecessor.sourcePiece = last;
        if (! body.spans.empty())
            predecessor.span = absolute(body.spans.back());
        if (! body.runs.empty())
            predecessor.run = body.runs.back();
        predecessor.sourceEnd = base[Detail::BaseSource] + body.sourceLength;
    }
    static void Advance(Bases& base, const Detail::SemanticBlockEntry& entry) noexcept
    {
        for (const auto kind : {Detail::BaseDisplay,
                                Detail::BaseElement,
                                Detail::BaseParagraph,
                                Detail::BaseHeading,
                                Detail::BaseDiagnostic,
                                Detail::BaseNavigation,
                                Detail::BaseSpan,
                                Detail::BaseRun,
                                Detail::BaseSourceRun,
                                Detail::BaseMaths,
                                Detail::BaseImages,
                                Detail::BaseDiagrams,
                                Detail::BaseRecords,
                                Detail::BaseCandidates,
                                Detail::BaseCallouts})
            base[kind] += Detail::EntryCount(entry, kind);
    }
    static Detail::SemanticBases Relative(const Bases& base, const Bases& leaf) noexcept
    {
        Detail::SemanticBases result{};
        for (unsigned kind = 0u; kind < Detail::BaseCount; ++kind)
            result[kind] = static_cast<std::uint32_t>(base[kind] - leaf[kind]);
        return result;
    }
#if DXUI_ENABLE_DIAGNOSTICS
    // The negative control of block sharing: a copy of a body (the same values, another object).
    static std::shared_ptr<const Detail::SemanticBlockBody> CopyBody(const Detail::SemanticBlockBody& from)
    {
        auto copy          = std::make_shared<Detail::SemanticBlockBody>();
        copy->elements     = from.elements;
        copy->paragraphs   = from.paragraphs;
        copy->headings     = from.headings;
        copy->diagnostics  = from.diagnostics;
        copy->navigation   = from.navigation;
        copy->display      = from.display;
        copy->spans        = from.spans;
        copy->runs         = from.runs;
        copy->sourceRuns   = from.sourceRuns;
        copy->gapRuns      = from.gapRuns;
        copy->primaryOrder = from.primaryOrder;
        copy->strings      = from.strings;
        copy->kind         = from.kind;
        copy->sourceLength = from.sourceLength;
        copy->topElement   = from.topElement;
        copy->maths        = from.maths;
        copy->images       = from.images;
        copy->diagrams     = from.diagrams;
        copy->records      = from.records;
        copy->candidates   = from.candidates;
        copy->callouts     = from.callouts;
        copy->absolute     = from.absolute;
        copy->local        = from.local;
        copy->shareable    = from.shareable;
        return copy;
    }
#endif
    // The whole publication with the public admission rules, when some block's spans leave its own range (a full build:
    // footnote footers). One linear pass over copies of the source and display text, as the former flat map's was.
    bool AdmitWhole(const Detail::SemanticProjectionIndex& index)
    {
        std::wstring source(0u, L' '), display(0u, L' ');
        document->_syntax->Source().CopyTo(source);
        TextSequence(&index, index.displayLength, &Detail::kDisplayReader).CopyTo(display);
        const RecordSequence<DisplaySpan> sequence(&index, index.spans, &Detail::kSpanReader);
        std::vector<DisplaySpan> spans(sequence.begin(), sequence.end());
        std::shared_ptr<const SourceDisplayMap> map;
        const auto result = Detail::SourceDisplayMapAccess::TryBuildBorrowed({}, source, std::move(display), std::move(spans), map);
        if (result == SourceResult::CapacityExceeded)
        {
            capacityExceeded = true;
            return false;
        }
        if (result != SourceResult::Success)
            Failure::FailContract(E_UNEXPECTED);
        return true;
    }
#ifdef _DEBUG
    // Debug: every element and paragraph of every shared block still pairs with the new syntax (kind, shifted range,
    // identity) and its subtree is equal apart from the shift; the parser's reuse fact the Release build trusts.
    bool PairingHolds(const Detail::SemanticProjectionIndex& index) const
    {
        const auto& oldIndex     = *previous->_projection;
        const auto& oldNodes     = previous->_syntax->Nodes();
        const auto& newNodes     = document->_syntax->Nodes();
        const auto oldElements   = previous->Elements();
        const auto oldParagraphs = previous->Paragraphs();
        const RecordSequence<SemanticElement> newElements(&index, index.elements, &Detail::kElementReader);
        const RecordSequence<SemanticParagraph> newParagraphs(&index, index.paragraphs, &Detail::kParagraphReader);
        const auto paired = [&](std::size_t oldNode, std::size_t newNode, std::size_t delta)
        {
            if (oldNode == MarkdownNoNode || newNode == MarkdownNoNode)
                return oldNode == newNode;
            return oldNode < oldNodes.size() && newNode < newNodes.size() && oldNodes[oldNode].block.kind == newNodes[newNode].block.kind &&
                   Shift(oldNodes[oldNode].block.source, delta) == newNodes[newNode].block.source;
        };
        const auto check = [&](std::size_t oldBlock, std::size_t newBlock)
        {
            const auto from  = oldIndex.AtBlock(oldBlock);
            const auto to    = index.AtBlock(newBlock);
            const auto delta = to.base[Detail::BaseSource] - from.base[Detail::BaseSource];
            if (! paired(from.base[Detail::BaseNode], to.base[Detail::BaseNode], delta) ||
                ! ReusedSubtreeMatches(from.base[Detail::BaseNode], to.base[Detail::BaseNode], delta))
                return false;
            for (std::size_t local = 0u; local < from.entry->body->elements.size(); ++local)
            {
                const auto a = oldElements[from.base[Detail::BaseElement] + local];
                const auto b = newElements[to.base[Detail::BaseElement] + local];
                if (! paired(a.syntaxNode, b.syntaxNode, delta))
                    return false;
                const auto parent = b.parent == MarkdownNoNode ? std::optional<SemanticElement>{} : std::optional(newElements[b.parent]);
                if (b.blockIdentity && b.blockIdentity != ReusedIdentity(b, parent ? &*parent : nullptr))
                    return false;
            }
            for (std::size_t local = 0u; local < from.entry->body->paragraphs.size(); ++local)
            {
                const auto a = oldParagraphs[from.base[Detail::BaseParagraph] + local];
                const auto b = newParagraphs[to.base[Detail::BaseParagraph] + local];
                if (! paired(a.syntaxNode, b.syntaxNode, delta) || ! paired(a.markerOwner, b.markerOwner, delta))
                    return false;
            }
            return true;
        };
        for (std::size_t block = 0u; block < sharedPrefix; ++block)
            if (! check(block, block))
                return false;
        for (std::size_t block = 0u; block < sharedSuffix; ++block)
            if (! check(oldIndex.BlockCount() - sharedSuffix + block, index.BlockCount() - sharedSuffix + block))
                return false;
        return true;
    }
#endif
    // Build the publication: source formats of the rebuilt window, admission, bodies, then the index.
    bool Publish()
    {
        const auto& syntax = *document->_syntax;
        const auto& nodes  = syntax.Nodes();
        if (! incremental)
        {
            topNodes.clear();
            for (auto child = nodes[0u].firstChild; child != MarkdownNoNode; child = nodes[child].nextSibling)
                topNodes.push_back(child);
        }
        const auto* old       = incremental ? previous->_projection.get() : nullptr;
        const auto blockCount = topNodes.size();
        // Positions of the placements, the shared prefix and suffix.
        const std::size_t prefix = old ? sharedPrefix : 0u, suffix = old ? sharedSuffix : 0u;

        const auto nodeStart = [&](std::size_t position) { return nodes[topNodes[position]].block.source.first; };
        const auto nodeEnd   = [&](std::size_t position) { return nodes[topNodes[position]].block.source.last; };
        // Source formats of the rebuilt window [sourceFirst, sourceLast), from its display window.
        {
            std::vector<StyleRun> runs(0u);
            std::vector<DisplaySpan> spans(0u);
            for (const auto& stage : stages)
            {
                runs.insert(runs.end(), stage.runs.begin(), stage.runs.end());
                spans.insert(spans.end(), stage.spans.begin(), stage.spans.end());
            }
            const auto sourceFirst  = prefix ? nodeEnd(prefix - 1u) : 0u;
            const auto sourceLast   = suffix ? nodeStart(blockCount - suffix) : syntax.Source().size();
            const auto displayFirst = stages.empty() ? 0u : stages.front().display;
            const auto displayLast  = suffix ? suffixDisplay : SIZE_MAX;
            std::vector<StyleRun> formats(0u), pieces(0u);
            if (! stages.empty())
                SourceFormats(runs, spans, displayFirst, displayLast, sourceFirst, sourceLast, formats);
            // Distribute: each rebuilt block takes its own range, and the blank gap before it when that gap is not one
            // unformatted run.
            std::size_t position = prefix;
            for (auto& stage : stages)
            {
                if (stage.node == MarkdownNoNode)
                {
                    if (! suffix)
                    {
                        const auto gapFirst = blockCount ? nodeEnd(blockCount - 1u) : 0u;
                        ClipRuns(formats, gapFirst, syntax.Source().size(), pieces);
                        if (! PlainGap(pieces, syntax.Source().size() - gapFirst))
                            stage.gapRuns = pieces;
                    }
                    else if (! old->tail.body->gapRuns.empty())
                    {
                        for (auto run : old->tail.body->gapRuns)
                        {
                            run.start += syntax.Source().size() - old->sourceLength;
                            stage.gapRuns.push_back(run);
                        }
                    }
                    continue;
                }
                const auto gapFirst = position ? nodeEnd(position - 1u) : 0u;
                ClipRuns(formats, gapFirst, stage.source.first, pieces);
                if (! PlainGap(pieces, stage.source.first - gapFirst))
                    stage.gapRuns = pieces;
                ClipRuns(formats, stage.source.first, stage.source.last, stage.sourceRuns);
                ++position;
            }
            if (suffix)
            {
                // The gap before the first shared suffix block lies in the window: the shared body cannot keep its pieces.
                const auto first    = blockCount - suffix;
                const auto gapFirst = first ? nodeEnd(first - 1u) : 0u;
                ClipRuns(formats, gapFirst, nodeStart(first), pieces);
                if (! PlainGap(pieces, nodeStart(first) - gapFirst))
                {
                    RestartFull(FullBuild::Structure);
                    return false;
                }
            }
        }
        // Admission and bodies of the staged blocks.
        std::vector<std::shared_ptr<const Detail::SemanticBlockBody>> bodies(0u);
        std::vector<std::shared_ptr<const Detail::SemanticSlugs>> slugs(0u);
        bool global = false;
        {
            std::size_t position = prefix;
            for (auto& stage : stages)
            {
                bool local       = true;
                const auto admit = AdmitStage(stage, local);
                if (admit == SourceResult::CapacityExceeded)
                {
                    capacityExceeded = true;
                    return false;
                }
                if (admit != SourceResult::Success)
                    Failure::FailContract(E_UNEXPECTED);
                if (stage.node == MarkdownNoNode)
                    local = stage.spans.empty();
                global = global || ! local;
                slugs.push_back(MakeSlugs(stage));
                bodies.push_back(MakeBody(stage, stage.node == MarkdownNoNode ? 0u : topNodes[position], local));
                if (stage.node != MarkdownNoNode)
                    ++position;
            }
        }
        // The index: leaves before the rebuilt window and after its last neighbour are shared; the window is re-chunked.
        auto index          = std::make_shared<Detail::SemanticProjectionIndex>();
        index->syntax       = document->_syntax.get();
        index->sourceLength = syntax.Source().size();
        index->blocks       = blockCount;
        index->topNodes.reserve(topNodes.size());
        for (const auto node : topNodes)
            index->topNodes.push_back(static_cast<std::uint32_t>(node));
#if DXUI_ENABLE_DIAGNOSTICS
        if (Detail::testSemanticMisPairSharedBlock && prefix)
            ++index->topNodes[0u];
#endif
        // Each final position: the body, slug table and old entry it comes from.
        struct Source
        {
            std::shared_ptr<const Detail::SemanticBlockBody> body;
            std::shared_ptr<const Detail::SemanticSlugs> slugs;
            const Detail::SemanticBlockEntry* old{};
            bool htmlPending{};
        };
        const auto oldBlocks = old ? old->BlockCount() : 0u;
        const auto sourceAt  = [&](std::size_t position) -> Source
        {
            if (position < prefix || (suffix && position < blockCount && position >= blockCount - suffix))
            {
                const auto block = position < prefix ? position : position - blockCount + oldBlocks;
                const auto ref   = old->AtBlock(block);
                auto table       = ref.entry->slugs;
                for (const auto& [overridden, replacement] : slugOverrides)
                    if (overridden == block)
                        table = replacement;
#if DXUI_ENABLE_DIAGNOSTICS
                if (Detail::testSemanticCopySharedBodies)
                    return {CopyBody(*ref.entry->body), table, ref.entry, ref.entry->htmlPending};
#endif
                return {ref.entry->body, table, ref.entry, ref.entry->htmlPending};
            }
            const auto stage = position == blockCount ? stages.size() - 1u : position - prefix;
            return {bodies[stage], slugs[stage], nullptr, stages[stage].htmlPending};
        };
        // The window [windowFirst, windowLast) of new positions, and the old leaves [firstLeaf, lastLeaf] it replaces.
        std::size_t windowFirst = 0u, windowLast = blockCount, firstLeaf = 0u, lastLeaf = 0u;
#if DXUI_ENABLE_DIAGNOSTICS
        const bool chunkAll = ! old || old->root.empty() || ! old->BlockCount() || Detail::testSemanticCopySharedBodies;
#else
        const bool chunkAll = ! old || old->root.empty() || ! old->BlockCount();
#endif
        if (! chunkAll)
        {
            const auto oldCount = old->BlockCount();
            const auto leafOf   = [&](std::size_t block)
            {
                return static_cast<std::size_t>(std::upper_bound(old->root.begin(),
                                                                 old->root.end(),
                                                                 block,
                                                                 [](std::size_t value, const Detail::SemanticRootEntry& item) { return value < item.block; }) -
                                                old->root.begin()) -
                       1u;
            };
            firstLeaf               = leafOf(std::min(prefix, oldCount - 1u));
            lastLeaf                = leafOf(suffix ? oldCount - suffix : oldCount - 1u);
            const auto leafEnd      = [&](std::size_t leaf) { return old->root[leaf].block + old->root[leaf].leaf->entries.size(); };
            const auto windowBlocks = [&] { return leafEnd(lastLeaf) - old->root[firstLeaf].block + blockCount - oldCount; };
            while (windowBlocks() < 16u && (firstLeaf || lastLeaf + 1u < old->root.size()))
            {
                if (firstLeaf)
                    --firstLeaf;
                else
                    ++lastLeaf;
            }
            windowFirst = old->root[firstLeaf].block;
            windowLast  = windowFirst + windowBlocks();
        }
        // Bases at the window's start (or the document's).
        Bases base{};
        base[Detail::BaseElement] = 1u;
        Predecessor predecessor;
        if (! chunkAll && windowFirst)
        {
            const auto ref = old->AtBlock(windowFirst);
            for (unsigned kind = 0u; kind < Detail::BaseCount; ++kind)
                base[kind] = ref.base[kind];
            const auto previousRef = old->AtBlock(windowFirst - 1u);
            const auto& body       = *previousRef.entry->body;
            for (auto at = previousRef; at.entry && ! predecessor.span; at = old->Previous(at))
                if (! at.entry->body->spans.empty())
                {
                    const auto& piece = at.entry->body->spans.back();
                    predecessor.span  = DisplaySpan{{at.Source(piece.source.first), at.Source(piece.source.last)},
                                                    Shift(piece.display, at.base[Detail::BaseDisplay]),
                                                    piece.kind,
                                                    piece.primary};
                    predecessor.run   = at.entry->body->runs.back();
                }
            predecessor.sourcePiece = body.sourceRuns.empty() ? std::optional<StyleRun>{} : std::optional(body.sourceRuns.back());
            predecessor.sourceEnd   = previousRef.base[Detail::BaseSource] + body.sourceLength;
        }
        std::uint64_t copied = bytesCopied;
        const auto entryFor  = [&](std::size_t position, Bases& at) -> Detail::SemanticBlockEntry
        {
            const auto from = sourceAt(position);
            Detail::SemanticBlockEntry entry;
            entry.body             = from.body;
            entry.slugs            = from.slugs;
            entry.htmlPending      = from.htmlPending;
            at[Detail::BaseNode]   = index->topNodes[position];
            at[Detail::BaseSource] = nodeStart(position);
            Judge(entry, at, predecessor);
            if (from.old)
                copied += sizeof(Detail::SemanticBlockEntry);
            return entry;
        };
        std::vector<Detail::SemanticRootEntry> root(0u);
        const auto chunk = [&](std::size_t first, std::size_t last)
        {
            const auto count  = last - first;
            const auto leaves = std::max<std::size_t>(1u, (count + 63u) / 64u);
            auto position     = first;
            for (std::size_t leaf = 0u; leaf < leaves && count; ++leaf)
            {
                const auto size = count / leaves + (leaf < count % leaves ? 1u : 0u);
                auto made       = std::make_shared<Detail::SemanticLeaf>();
                made->entries.reserve(size);
                auto& item                   = root.emplace_back();
                item.block                   = static_cast<std::uint32_t>(position);
                Bases leafBase               = base;
                leafBase[Detail::BaseNode]   = index->topNodes[position];
                leafBase[Detail::BaseSource] = nodeStart(position);
                for (unsigned kind = 0u; kind < Detail::BaseCount; ++kind)
                    item.base[kind] = static_cast<std::uint32_t>(leafBase[kind]);
                for (std::size_t at = 0u; at < size; ++at, ++position)
                {
                    auto entry = entryFor(position, base);
                    entry.base = Relative(base, leafBase);
                    Advance(base, entry);
                    made->entries.push_back(std::move(entry));
                }
                item.leaf = std::move(made);
            }
        };
        // A shared leaf: the same entries (a slug table replaced if a renumbering changed it), at new absolute bases.
        const auto share = [&](std::size_t leaf, std::size_t position)
        {
            const auto& from = old->root[leaf];
            auto& item       = root.emplace_back();
            item.block       = static_cast<std::uint32_t>(position);
            for (unsigned kind = 0u; kind < Detail::BaseCount; ++kind)
                item.base[kind] = static_cast<std::uint32_t>(base[kind]);
            item.base[Detail::BaseNode]   = static_cast<std::uint32_t>(index->topNodes[position]);
            item.base[Detail::BaseSource] = static_cast<std::uint32_t>(nodeStart(position));
            bool replaced                 = false;
            for (const auto& [block, replacement] : slugOverrides)
                replaced = replaced || (block >= from.block && block < from.block + from.leaf->entries.size());
            if (! replaced)
                item.leaf = from.leaf;
            else
            {
                auto made     = std::make_shared<Detail::SemanticLeaf>();
                made->entries = from.leaf->entries;
                for (std::size_t at = 0u; at < made->entries.size(); ++at)
                    for (const auto& [block, replacement] : slugOverrides)
                        if (block == from.block + at)
                            made->entries[at].slugs = replacement;
                copied += made->entries.size() * sizeof(Detail::SemanticBlockEntry);
                item.leaf = std::move(made);
            }
            const auto& last = from.leaf->entries.back();
            for (unsigned kind = 0u; kind < Detail::BaseCount; ++kind)
                base[kind] = item.base[kind] + last.base[kind];
            Advance(base, last);
            const auto lastRef      = old->AtBlock(from.block + from.leaf->entries.size() - 1u);
            const auto& body        = *last.body;
            const auto sourceDelta  = nodeStart(position + from.leaf->entries.size() - 1u) - lastRef.base[Detail::BaseSource];
            const auto displayDelta = base[Detail::BaseDisplay] - (lastRef.base[Detail::BaseDisplay] + body.display.size());
            for (auto at = lastRef; at.entry && at.block >= from.block; at = old->Previous(at))
                if (! at.entry->body->spans.empty())
                {
                    const auto& piece = at.entry->body->spans.back();
                    predecessor.span  = DisplaySpan{{at.Source(piece.source.first) + sourceDelta, at.Source(piece.source.last) + sourceDelta},
                                                    Shift(piece.display, at.base[Detail::BaseDisplay] + displayDelta),
                                                    piece.kind,
                                                    piece.primary};
                    predecessor.run   = at.entry->body->runs.back();
                    break;
                }
            if (! body.sourceRuns.empty())
                predecessor.sourcePiece = body.sourceRuns.back();
            predecessor.sourceEnd = nodeEnd(position + from.leaf->entries.size() - 1u);
            return position + from.leaf->entries.size();
        };
        if (chunkAll)
            chunk(0u, blockCount);
        else
        {
            for (std::size_t leaf = 0u; leaf < firstLeaf; ++leaf)
                root.push_back(old->root[leaf]);
            chunk(windowFirst, windowLast);
            auto position = windowLast;
            // The rechunked window can end with only empty-display blocks. Until we reach display ink again, the
            // preceding span and run can still come from the rebuilt block, and must be compared before sharing its leaf.
            bool needsDisplayJoinCheck = true;
            for (auto leaf = lastLeaf + 1u; leaf < old->root.size(); ++leaf)
            {
                if (needsDisplayJoinCheck)
                {
                    const auto& entries     = old->root[leaf].leaf->entries;
                    const auto firstDisplay = std::ranges::find_if(entries, [](const auto& entry) { return ! entry.body->display.empty(); });
                    if (firstDisplay != entries.end())
                    {
                        needsDisplayJoinCheck = false;
                        auto candidate        = *firstDisplay;
                        auto before           = predecessor;
                        auto at               = base;
                        at[Detail::BaseDisplay] += firstDisplay->base[Detail::BaseDisplay];
                        at[Detail::BaseSource] = nodeStart(position + static_cast<std::size_t>(firstDisplay - entries.begin()));
                        Judge(candidate, at, before);
                        if (candidate.spanJoins != firstDisplay->spanJoins || candidate.runJoins != firstDisplay->runJoins)
                        {
                            const auto end = position + entries.size();
                            chunk(position, end);
                            position = end;
                            continue;
                        }
                    }
                }
                position = share(leaf, position);
            }
            if (position != blockCount)
                Failure::FailContract(E_UNEXPECTED);
        }
        copied += root.size() * sizeof(Detail::SemanticRootEntry);
        // The tail.
        {
            auto& tail               = index->tail;
            const auto at            = sourceAt(blockCount);
            tail.body                = bodies.back();
            tail.slugs               = slugs.back();
            tail.htmlPending         = at.htmlPending;
            base[Detail::BaseNode]   = 0u;
            base[Detail::BaseSource] = syntax.Source().size();
            Judge(tail, base, predecessor);
            for (unsigned kind = 0u; kind < Detail::BaseCount; ++kind)
                tail.base[kind] = static_cast<std::uint32_t>(base[kind]);
            Advance(base, tail);
        }
        index->root.swap(root);
        index->displayLength = base[Detail::BaseDisplay];
        index->elements      = base[Detail::BaseElement];
        index->paragraphs    = base[Detail::BaseParagraph];
        index->headings      = base[Detail::BaseHeading];
        index->diagnostics   = base[Detail::BaseDiagnostic];
        index->navigation    = base[Detail::BaseNavigation];
        index->spans         = base[Detail::BaseSpan];
        index->runs          = base[Detail::BaseRun];
        index->sourceRuns    = base[Detail::BaseSourceRun];
        index->document      = documentElement;
        {
            std::size_t position = 0u;
            for (const auto& placement : placements)
            {
                const auto count = placement.shared ? placement.last - placement.first : 1u;
                for (std::size_t at = 0u; at < count; ++at, ++position)
                    if (! placement.shared && ! bodies[placement.first]->local)
                        index->nonLocal.push_back(position);
            }
        }
        if (incremental)
        {
            index->previousIdentity = previous->_identity;
            index->reusedPrefix     = prefix;
            index->reusedSuffix     = suffix;
            index->previousBlocks   = old->BlockCount();
        }
        index->admissionRefused = admissionRefused;
        // The whole publication is admitted again when some block's spans leave its range (footnote footers).
        if (global && ! AdmitWhole(*index))
            return false;
#ifdef _DEBUG
        // Debug proof of the pairing (every shared element and paragraph against the new syntax: kind, shifted range,
        // subtree and identity). It decides nothing: a failure is counted and reported to the test program, which fails the
        // test that made it, and the publication is the one Release makes.
        if (incremental)
            Detail::RecordSemanticPairingCheck(PairingHolds(*index));
#endif
        if (document->_extensions)
            document->_extensions->diagnostics.clear();
        document->_projection = index;
        document->_map._index = index.get();
        auto& work            = ::DxUi::Detail::Work().rich;
        work.semanticBytesCopied += copied;
        if (incremental)
            ++work.semanticIncrementalBuilds;
        return true;
    }
};
#pragma warning(pop)

SemanticBuilder::SemanticBuilder() noexcept  = default;
SemanticBuilder::~SemanticBuilder() noexcept = default;
void SemanticBuilder::SetSoftBreakPolicy(SoftBreakPolicy policy)
{
    if (TrySetSoftBreakPolicy(policy) != SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
}
SourceResult SemanticBuilder::TrySetSoftBreakPolicy(SoftBreakPolicy policy)
{
    if (policy != SoftBreakPolicy::Space && policy != SoftBreakPolicy::LineBreak)
        return SourceResult::InvalidSource;
    if (_softBreakPolicy == policy)
        return SourceResult::Success;
    Clear();
    _softBreakPolicy = policy;
    return SourceResult::Success;
}
void SemanticBuilder::SetAccessibilityLabels(std::shared_ptr<const AccessibilityLabels> labels) noexcept
{
    if (_labels == labels)
        return;
    // Keep a caller-owned custom deleter alive until all member work is complete.
    [[maybe_unused]] auto previous = std::move(_labels);
    Clear();
    _labels = std::move(labels);
}
void SemanticBuilder::SetPaperHeading(std::shared_ptr<const PaperHeading> paperHeading) noexcept
{
    if (_paperHeading == paperHeading)
        return;
    Clear();
    _paperHeading = std::move(paperHeading);
}
void SemanticBuilder::Begin(std::shared_ptr<const MarkdownSyntax> syntax)
{
    if (TryBegin(std::move(syntax)) != SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
}
SourceResult SemanticBuilder::TryBegin(std::shared_ptr<const MarkdownSyntax> syntax)
{
    const auto sourceBlock = syntax ? syntax->SourceRegionNode() : MarkdownNoNode;
    return TryBegin(std::move(syntax), sourceBlock);
}
void SemanticBuilder::Begin(std::shared_ptr<const MarkdownSyntax> syntax, std::size_t sourceBlock)
{
    if (TryBegin(std::move(syntax), sourceBlock) != SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
}
SourceResult SemanticBuilder::TryBegin(std::shared_ptr<const MarkdownSyntax> syntax, std::size_t sourceBlock)
{
    return TryBeginWithNativeFallbacks(std::move(syntax), sourceBlock, {});
}
void SemanticBuilder::BeginWithNativeFallbacks(std::shared_ptr<const MarkdownSyntax> syntax,
                                               std::size_t sourceBlock,
                                               std::span<const Detail::NativeSourceFallback> sourceObjects,
                                               std::span<const Detail::DisclosureOverride> disclosures)
{
    if (TryBeginWithNativeFallbacks(std::move(syntax), sourceBlock, sourceObjects, disclosures) != SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
}
SourceResult SemanticBuilder::TryBeginWithNativeFallbacks(std::shared_ptr<const MarkdownSyntax> syntax,
                                                          std::size_t sourceBlock,
                                                          std::span<const Detail::NativeSourceFallback> sourceObjects,
                                                          std::span<const Detail::DisclosureOverride> disclosures)
{
    Failure::Scope failureScope;
    if (! syntax)
        return SourceResult::InvalidSource;
    if (syntax->SourceRegionNode() != MarkdownNoNode && sourceBlock != syntax->SourceRegionNode())
        return SourceResult::InvalidRange;
    if (! ValidSourcePieces(*syntax))
        return SourceResult::InvalidSource;
    if (syntax->Source().size() > Document::MaximumUnits || syntax->Nodes().size() > SemanticDocument::MaximumElements ||
        syntax->Inlines().size() > SemanticDocument::MaximumElements - syntax->Nodes().size())
        return SourceResult::CapacityExceeded;
    if (sourceObjects.size() > Detail::SemanticExtensions::MaximumObjects)
        return SourceResult::CapacityExceeded;
    if (disclosures.size() > 4096u)
        return SourceResult::CapacityExceeded;
    std::uint64_t previousDisclosure{};
    for (const auto& value : disclosures)
    {
        if (! value.identity || value.identity <= previousDisclosure)
            return SourceResult::InvalidRange;
        previousDisclosure = value.identity;
    }
    std::size_t previousEnd{};
    for (const auto& fallback : sourceObjects)
    {
        if (fallback.reason != Detail::NativeFallbackReason::Unsupported && fallback.reason != Detail::NativeFallbackReason::Capacity)
            return SourceResult::InvalidRange;
        const auto range = fallback.source;
        if (range.first >= range.last || range.last > syntax->Source().size() || range.first < previousEnd)
            return SourceResult::InvalidRange;
        const bool inlineMath =
            std::ranges::any_of(syntax->Inlines(), [&](const auto& node) { return node.kind == MarkdownInlineKind::Math && node.source == range; });
        const bool diagram = ! inlineMath && std::ranges::any_of(syntax->Nodes(),
                                                                 [&](const auto& node)
        {
            // Only a fenced code node (never the document node) has its info read.
            if (node.block.kind != MarkdownBlockKind::FencedCode || node.block.source != range)
                return false;
            auto info = syntax->SliceInBlock(node.block.info);
            while (! info.empty() && (info.back() == L' ' || info.back() == L'\t'))
                info.remove_suffix(1u);
            return ((info.starts_with(L"mermaid") && (info.size() == 7u || info[7u] == L' ' || info[7u] == L'\t')) || info == L"math" || info == L"latex" ||
                    node.block.fenceMarker == L'$' || node.block.fenceMarker == L'[');
        });
        bool scriptHtml = false, scriptMarkdown = false;
        if (! inlineMath && ! diagram)
        {
            const auto& nodes = syntax->Nodes();
            const auto leaf   = std::ranges::find_if(nodes,
                                                     [&](const auto& node)
            {
                return node.block.source == range && (node.block.kind == MarkdownBlockKind::HtmlBlock || node.block.kind == MarkdownBlockKind::Paragraph ||
                                                      node.block.kind == MarkdownBlockKind::AtxHeading || node.block.kind == MarkdownBlockKind::SetextHeading ||
                                                      node.block.kind == MarkdownBlockKind::TableCell);
            });
            if (leaf != nodes.end())
            {
                scriptMarkdown = std::ranges::any_of(syntax->Inlines(),
                                                     [&](const auto& node)
                {
                    return (node.kind == MarkdownInlineKind::Superscript || node.kind == MarkdownInlineKind::Subscript) && node.source.first >= range.first &&
                           node.source.last <= range.last;
                });
                Detail::SemanticValue normalized;
                const auto index = static_cast<std::size_t>(leaf - nodes.begin());
                Detail::NormalizeSemanticLeaf(*syntax, index, normalized);
                Detail::NativeHtmlPlan plan;
                if (leaf->block.kind == MarkdownBlockKind::HtmlBlock)
                    plan.Block(normalized);
                else
                    plan.Inline(*syntax, *leaf, normalized);
                scriptHtml = plan.valid && std::ranges::any_of(plan.tags, [](const auto& tag) {
                    return tag.kind == Detail::NativeHtmlKind::Sup || tag.kind == Detail::NativeHtmlKind::Sub;
                });
            }
        }
        if (! scriptHtml && ! scriptMarkdown && (syntax->Profile() != MarkdownProfile::RichMarkdown || (! inlineMath && ! diagram)))
            return SourceResult::InvalidRange;
        previousEnd = range.last;
    }
    if (sourceBlock != MarkdownNoNode)
    {
        if (sourceBlock >= syntax->Nodes().size())
            return SourceResult::InvalidRange;
        const auto& node = syntax->Nodes()[sourceBlock];
        const auto kind  = node.block.kind;
        if (node.firstChild != MarkdownNoNode ||
            (kind != MarkdownBlockKind::FencedCode && kind != MarkdownBlockKind::IndentedCode && kind != MarkdownBlockKind::HtmlBlock &&
             kind != MarkdownBlockKind::FrontMatter && kind != MarkdownBlockKind::SourceEditor))
            return SourceResult::InvalidRange;
        // Unreferenced/duplicate note declarations are themselves one literal
        // semantic leaf. Their parsed descendants are not rendered targets.
        // Reject before staging so a reported scope always has a live element.
        for (auto parent = node.parent; parent != MarkdownNoNode; parent = syntax->Nodes()[parent].parent)
            if (syntax->Nodes()[parent].block.kind == MarkdownBlockKind::FootnoteDefinition)
            {
                const auto note = std::ranges::find(syntax->Footnotes(), parent, &MarkdownFootnote::definition);
                if (note == syntax->Footnotes().end() || ! note->ordinal)
                    return SourceResult::InvalidRange;
            }
    }
    const auto sameFallbacks = [&](const SemanticDocument& document)
    {
        return std::ranges::equal(Detail::SemanticExtensionAccess::SourceObjects(document), sourceObjects) &&
               std::ranges::equal(Detail::SemanticExtensionAccess::Disclosures(document), disclosures);
    };
    if (_next && _next->document->_syntax == syntax && _next->document->_sourceBlock == sourceBlock && sameFallbacks(*_next->document))
        return SourceResult::Success;
    if (_published && _published->_syntax == syntax && _published->_sourceBlock == sourceBlock && sameFallbacks(*_published))
    {
        _next.reset();
        return SourceResult::Success;
    }
    // The current publication, when compatible, lends its unchanged blocks.
    auto next = std::make_unique<Preparation>(
        std::move(syntax), sourceBlock, sourceObjects, disclosures, _softBreakPolicy, _paperHeading, IsFreshPreparationForTest() ? nullptr : _published);
    next->document->_labels = _labels;
    _next.swap(next);
    return SourceResult::Success;
}
MarkdownAdvance SemanticBuilder::Advance(std::size_t maximumEvents)
{
    Failure::Scope failureScope;
    if (! maximumEvents)
        return {MarkdownPreparationStatus::Failed, 0u, MarkdownResult::InvalidRange};
    if (! _next)
        return {};
    ++::DxUi::Detail::Work().rich.semanticAdvances;
    std::size_t work = 0u;
    while (work < maximumEvents)
    {
        ++work;
        const bool complete = _next->Step();
        if (_next->capacityExceeded || _next->output.capacityExceeded)
        {
            _next.reset();
            return {MarkdownPreparationStatus::Failed, work, MarkdownResult::CapacityExceeded};
        }
        if (complete)
        {
            _published = _next->document;
            _next.reset();
            return {MarkdownPreparationStatus::Complete, work};
        }
    }
    return {MarkdownPreparationStatus::Pending, work};
}
void SemanticBuilder::Cancel() noexcept
{
    _next.reset();
}
void SemanticBuilder::Clear() noexcept
{
    _next.reset();
    _published.reset();
}
bool SemanticBuilder::HasPendingPreparation() const noexcept
{
    return static_cast<bool>(_next);
}
std::shared_ptr<const SemanticDocument> SemanticBuilder::Published() const noexcept
{
    return _published;
}
} // namespace DxUi::RichText
