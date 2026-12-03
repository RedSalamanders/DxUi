#pragma once
#include "Support/WorkCounters.h"
#include <DxUi/Configuration.h>
#include <DxUi/Failure.h>
#include <DxUi/RichSemanticDocument.h>
#include <optional>
#include <span>
#include <stdexcept>

namespace DxUi::RichText::Detail
{
// Library-private construction of a semantic publication's map. The builder
// moves its display text and spans in and lends the immutable syntax source,
// which the map keeps alive through sourceOwner instead of copying it. Every
// configuration runs the complete public admission validation and rejects
// ambiguous primary ownership.
struct SourceDisplayMapAccess
{
    [[nodiscard]] static SourceResult TryBuildBorrowed(std::shared_ptr<const void> sourceOwner,
                                                       std::wstring_view source,
                                                       std::wstring&& display,
                                                       std::vector<DisplaySpan>&& spans,
                                                       std::shared_ptr<const SourceDisplayMap>& output);
    // Bytes of the map's own storage: display text, spans, any source order and
    // any owned source copy (by size, and by reserved capacity).
    static std::size_t Bytes(const SourceDisplayMap& map) noexcept;
    static std::size_t ReservedBytes(const SourceDisplayMap& map) noexcept;
};
// Library-private view of a semantic publication's map storage (its block bodies), for byte accounting and the oracle.
struct SemanticDisplayMapAccess
{
    // Bytes of the map's own storage over every body: display text, spans and any primary order (by size, and by reserved
    // capacity). No body holds source text.
    static std::size_t Bytes(const SemanticDisplayMap& map) noexcept;
    static std::size_t ReservedBytes(const SemanticDisplayMap& map) noexcept;
    // Whether the map reads the syntax's own source rather than a copy of it: the map reads this syntax, every top-level
    // block's source range is a root partition entry of it, and every name resolved from a source range is a view into
    // the syntax's own storage of that root block.
    static bool BorrowsSource(const SemanticDisplayMap& map, const MarkdownSyntax& syntax) noexcept;
};
#if DXUI_ENABLE_DIAGNOSTICS
// Test seam: while nonzero on the calling thread, the semantic builder drops the
// last display span before it publishes the map, a malformed publication that
// map validation must refuse in every configuration (a fatal contract failure).
extern thread_local unsigned testSemanticMapDefect;
// Test seams of the pairing of shared blocks (plan item W7.1): while testSemanticMisPairSharedBlock is nonzero, the builder
// gives the first shared block of an incremental publication the wrong top-level node; while testSemanticCopySharedBodies is
// nonzero, it publishes a copy of every body it would share (both are negative controls).
extern thread_local unsigned testSemanticMisPairSharedBlock, testSemanticCopySharedBodies;
// Work of the readers of a semantic publication on the calling thread (plan item W7.1): index searches (a binary search of the
// root and a leaf) and block references built with every base.
extern thread_local std::uint64_t testSemanticIndexSearches, testSemanticBlockRefs;
#endif
// Debug's proof of the pairing of shared blocks (plan item W7.1). Every incremental Debug publication checks every element
// and paragraph of every shared block against the new syntax; the check decides nothing (the publication is Release's), it
// is counted here, and a failure is reported to the observer a test program installs, which fails the test under way. The
// test programs print the totals per suite and require no failure. Release never checks, so its totals stay zero.
struct SemanticPairingTotals
{
    std::uint64_t checked{}, failed{};
};
SemanticPairingTotals ReadSemanticPairingTotals() noexcept;
void RecordSemanticPairingCheck(bool holds) noexcept;
// Returns the previous observer; nullptr removes it. Called on the building thread, after the failure is counted.
using SemanticPairingObserver = void (*)(std::uint64_t failed) noexcept;
SemanticPairingObserver SetSemanticPairingObserverForTest(SemanticPairingObserver observer) noexcept;
// A negative control that makes a failure on purpose takes it back, so the suite's total stays the count of real ones.
void ForgetSemanticPairingFailuresForTest(std::uint64_t count) noexcept;
struct SemanticValueUnit
{
    MarkdownRange source;
    bool generated{}, transformed{};
};
struct SemanticValue
{
    SemanticValue() : text(0u, L' '), units(0u)
    {
    }
    SemanticValue(const SemanticValue&)            = default;
    SemanticValue& operator=(const SemanticValue&) = default;
    std::wstring text;
    std::vector<SemanticValueUnit> units;
    void Append(wchar_t value, MarkdownRange source, bool generated = false, bool transformed = false)
    {
        text.push_back(value);
        units.push_back({source, generated, transformed});
    }
};
inline void NormalizeSemanticLeaf(const MarkdownSyntax& syntax, std::size_t nodeIndex, SemanticValue& result, bool preserveCountedNul = false)
{
    result.text.clear();
    result.units.clear();
    const auto source = syntax.Source();
    const auto& node  = syntax.Nodes()[nodeIndex];
    // Until metadata validation/presentation is prepared, show the complete
    // envelope literally, including its fences. Content lines still exclude
    // those fences for the metadata parser; no decoded value edits the source.
    const MarkdownContentLine envelope{node.block.source, 0u};
    const bool whole = node.block.kind == MarkdownBlockKind::FrontMatter || node.block.kind == MarkdownBlockKind::FootnoteDefinition;
    for (std::size_t lineIndex = 0u, lineCount = whole ? 1u : node.lines.size(); lineIndex < lineCount; ++lineIndex)
    {
        const auto line = whole ? envelope : node.lines[lineIndex];
        for (unsigned space = 0u; space < line.leadingSpaces; ++space)
            result.Append(L' ', {line.source.first, line.source.first}, true);
        for (auto offset = line.source.first; offset < line.source.last;)
        {
            const auto first = offset;
            if (node.block.kind == MarkdownBlockKind::TableCell && source[offset] == L'\\' && offset + 1u < line.source.last && source[offset + 1u] == L'|')
            {
                result.Append(L'|', {first, offset + 2u}, false, true);
                offset += 2u;
            }
            else if (source[offset] == L'\r')
            {
                ++offset;
                if (offset < line.source.last && source[offset] == L'\n')
                    ++offset;
                result.Append(L'\n', {first, offset}, false, true);
            }
            else if (source[offset] == L'\0')
            {
                ++offset;
                result.Append(preserveCountedNul ? L'\0' : L'\ufffd', {first, offset}, false, ! preserveCountedNul);
            }
            else
            {
                result.Append(source[offset], {first, offset + 1u});
                ++offset;
            }
        }
    }
}
inline void SliceSemanticValue(const SemanticValue& input, MarkdownRange source, SemanticValue& result)
{
    const auto first = std::lower_bound(input.units.begin(), input.units.end(), source.first, [](const auto& unit, auto offset) {
        return unit.source.last < offset || (unit.source.last == offset && ! unit.generated);
    });
    for (auto entry = first; entry != input.units.end() && entry->source.first < source.last; ++entry)
    {
        const auto index = static_cast<std::size_t>(entry - input.units.begin());
        result.Append(input.text[index], entry->source, entry->generated, entry->transformed);
    }
}
inline void DecodeSemanticText(const MarkdownSyntax& syntax, const SemanticValue& input, SemanticValue& result)
{
    const auto& lexemes = syntax.Lexemes();
    for (std::size_t index = 0u; index < input.units.size();)
    {
        const auto& unit = input.units[index];
        const auto lexeme =
            std::lower_bound(lexemes.begin(), lexemes.end(), unit.source.first, [](const auto& value, auto offset) { return value.source.last <= offset; });
        if (! unit.generated && lexeme != lexemes.end() && lexeme->source.first == unit.source.first &&
            (lexeme->kind == MarkdownLexemeKind::EscapedPunctuation || lexeme->kind == MarkdownLexemeKind::CharacterReference))
        {
            auto end = index;
            while (end < input.units.size() && input.units[end].source.first < lexeme->source.last)
                ++end;
            // A lexical candidate clipped by an inline/URL boundary is literal.
            if (end > index && input.units[end - 1u].source.last == lexeme->source.last)
            {
                for (std::size_t value = 0u; value < lexeme->valueLength; ++value)
                    result.Append(lexeme->value[value], lexeme->source, false, true);
                index = end;
                continue;
            }
        }
        result.Append(input.text[index], unit.source, unit.generated, unit.transformed);
        ++index;
    }
}
inline void ResolveSemanticValue(const MarkdownSyntax& syntax, const SemanticValue& normalized, const MarkdownInline& node, SemanticValue& result)
{
    auto range = node.source;
    if (node.kind == MarkdownInlineKind::Code)
    {
        const auto source = syntax.Source();
        std::size_t fence = 0u;
        while (range.first + fence < range.last && source[range.first + fence] == L'\x60')
            ++fence;
        if (! fence || range.last - range.first < fence * 2u)
            Failure::FailContract(E_UNEXPECTED);
        range.first += fence;
        range.last -= fence;
    }
    SemanticValue literal;
    SliceSemanticValue(normalized, range, literal);
    if (node.kind == MarkdownInlineKind::Code)
    {
        for (std::size_t i = 0u; i < literal.text.size(); ++i)
            if (literal.text[i] == L'\n')
            {
                literal.text[i]              = L' ';
                literal.units[i].transformed = true;
            }
        if (literal.text.size() >= 2u && literal.text.front() == L' ' && literal.text.back() == L' ' &&
            literal.text.find_first_not_of(L' ') != std::wstring::npos)
        {
            literal.text.erase(literal.text.begin());
            literal.text.pop_back();
            literal.units.erase(literal.units.begin());
            literal.units.pop_back();
        }
    }
    if (node.kind == MarkdownInlineKind::Html && node.value.size() == literal.text.size() + 1u && node.value.back() == L'\n' &&
        std::wstring_view(node.value).substr(0u, literal.text.size()) == literal.text)
        literal.Append(L'\n', {node.source.last, node.source.last}, true);
    if (literal.text == node.value)
    {
        result = literal;
        return;
    }
    if (node.kind == MarkdownInlineKind::Text)
    {
        SemanticValue decoded;
        DecodeSemanticText(syntax, literal, decoded);
        if (decoded.text == node.value)
        {
            result = decoded;
            return;
        }
        // A partially consumed indentation tab can give generated leading
        // spaces the same enclosing raw range as a following delimiter. Only
        // that verified all-generated prefix may exclude a raw suffix.
        if (! node.value.empty() && literal.text.starts_with(node.value) && literal.units.size() >= node.value.size() &&
            std::ranges::all_of(std::span(literal.units).first(node.value.size()), [](const auto& unit) { return unit.generated; }))
        {
            for (std::size_t i = 0u; i < node.value.size(); ++i)
                result.Append(literal.text[i], literal.units[i].source, true);
            return;
        }
    }
    // Never guess interior source coordinates from an enclosing semantic range.
    Failure::FailContract(E_UNEXPECTED);
}

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4626 5027)
// Emit's merge rule: whether span continues back (same kind, and contiguous source or, for a non-source kind, the same source).
inline bool SpanContinues(const DisplaySpan& back, const DisplaySpan& span) noexcept
{
    return back.kind == span.kind && ((span.kind == DisplaySpanKind::Source && back.source.last == span.source.first) ||
                                      (back.source == span.source && span.kind != DisplaySpanKind::Source));
}
// The builder's display output for one top-level block at a time (plan item W7.1): the text, spans and runs of the block
// being built, with absolute display positions. Start() begins the next block after displayBase units and spanBase merged
// spans, given the previous block's last span and run: a first span or run that a fresh build would merge into them is
// kept as this block's first piece and recorded as joining (spanJoins, runJoins), with exactly Emit's merge rule.
class SemanticOutput
{
public:
    SemanticOutput() : text(0u, L' '), spans(0u), runs(0u)
    {
    }
    std::wstring text;              // This block's display units.
    std::vector<DisplaySpan> spans; // This block's spans.
    std::vector<StyleRun> runs;     // This block's style runs.
    bool capacityExceeded{}, spanJoins{}, runJoins{};
    void Start(std::size_t displayBase,
               std::size_t spanBase,
               const std::optional<DisplaySpan>& previousSpan,
               const std::optional<StyleRun>& previousRun,
               wchar_t lastUnit)
    {
        text.clear();
        spans.clear();
        runs.clear();
        _displayBase  = displayBase;
        _spanBase     = spanBase;
        _previousSpan = previousSpan;
        _previousRun  = previousRun;
        _lastUnit     = lastUnit;
        spanJoins = runJoins = false;
    }
    std::size_t Size() const noexcept
    {
        return _displayBase + text.size();
    }
    bool Empty() const noexcept
    {
        return Size() == 0u;
    }
    // The last display unit so far, in this block or before it.
    wchar_t Back() const noexcept
    {
        return text.empty() ? _lastUnit : text.back();
    }
    std::size_t DisplayBase() const noexcept
    {
        return _displayBase;
    }
    // The document's merged spans so far (what a fresh build's span count is).
    std::size_t SpanCount() const noexcept
    {
        return _spanBase + spans.size() - (spanJoins ? 1u : 0u);
    }
    void Emit(std::wstring_view value, MarkdownRange source, DisplaySpanKind kind, unsigned flags, unsigned heading)
    {
        if (value.empty() || capacityExceeded)
            return;
        if (value.size() > SourceDisplayMap::MaximumDisplayUnits - Size())
        {
            capacityExceeded = true;
            return;
        }
        // An LF of another span after a CR would join the two into one CR LF across a span edge, which no map admits.
        if (value.front() == L'\n' && ! text.empty() && text.back() == L'\r' &&
            ! (kind == DisplaySpanKind::Source && spans.back().kind == DisplaySpanKind::Source && spans.back().source.last == source.first))
        {
            EndLineAtCr();
            if (capacityExceeded)
                return;
        }
        const auto first     = Size();
        const auto last      = first + value.size();
        const bool generated = kind == DisplaySpanKind::Generated;
        const auto merges    = [&](const DisplaySpan& back) noexcept { return SpanContinues(back, {source, {first, last}, kind, ! generated}); };
        if (! spans.empty() && merges(spans.back()))
        {
            spans.back().display.last = last;
            if (kind == DisplaySpanKind::Source)
                spans.back().source.last = source.last;
        }
        else if (spans.empty() && _previousSpan && merges(*_previousSpan))
        {
            // A fresh build extends the previous block's last span here: this block keeps the continuation as its first piece.
            spans.push_back({source, {first, last}, kind, ! generated});
            spanJoins = true;
        }
        else
        {
            if (SpanCount() == SourceDisplayMap::MaximumSpans)
            {
                capacityExceeded = true;
                return;
            }
            spans.push_back({source, {first, last}, kind, ! generated});
        }
        text.append(value);
        ::DxUi::Detail::Work().rich.displayUnitsWritten += value.size();
        if (! runs.empty() && runs.back().start + runs.back().length == first && runs.back().flags == flags && runs.back().heading == heading)
            runs.back().length += value.size();
        else
        {
            if (runs.empty() && _previousRun && _previousRun->flags == flags && _previousRun->heading == heading)
                runJoins = true;
            runs.push_back({first, value.size(), flags, heading});
        }
    }
    void Value(const SemanticValue& value, unsigned flags, unsigned heading)
    {
        for (std::size_t i = 0u; i < value.text.size(); ++i)
        {
            const auto& unit = value.units[i];
            Emit(std::wstring_view(value.text).substr(i, 1u),
                 unit.source,
                 unit.generated     ? DisplaySpanKind::Generated
                 : unit.transformed ? DisplaySpanKind::Transformed
                                    : DisplaySpanKind::Source,
                 flags,
                 heading);
        }
    }
    void Generated(std::wstring_view value, std::size_t anchor, unsigned flags = 0u, unsigned heading = 0u)
    {
        Emit(value, {anchor, anchor}, DisplaySpanKind::Generated, flags, heading);
    }
    // The display's rule at span edges: a CR that ends a span is never followed by an LF of another span. A block's display
    // therefore never ends with a CR (whatever starts the next block), and CRs met by another span's LF inside a block are
    // shown the same way: the run of CRs that ends the display so far is shown as transformed LFs (one line break each, as
    // its CR line ends were), so no CR is left before the LF. Called when the block closes and before an LF of another span.
    // Display offsets and style runs do not change; a source span that holds the start of the run ends where the run starts,
    // and the run's part of each span becomes a transformed span over the same source.
    void EndLineAtCr()
    {
        if (text.empty() || text.back() != L'\r' || spans.empty() || capacityExceeded)
            return;
        auto run = text.size();
        while (run && text[run - 1u] == L'\r')
            --run;
        const auto runFirst = _displayBase + run;
        auto index          = spans.size();
        while (index && spans[index - 1u].display.last > runFirst)
            --index;
        // At most one more span: the source span the run starts inside, or the first span when it no longer continues the
        // previous block's last one.
        const bool split   = spans[index].kind == DisplaySpanKind::Source && spans[index].display.first < runFirst;
        const bool unjoins = index == 0u && ! split && spanJoins && spans[0u].kind == DisplaySpanKind::Source;
        if ((split || unjoins) && SpanCount() == SourceDisplayMap::MaximumSpans)
        {
            capacityExceeded = true;
            return;
        }
        if (unjoins)
            spanJoins = false; // A transformed span continues no earlier span (it has another source).
        if (split)
        {
            auto& head = spans[index];
            const DisplaySpan part{
                {head.source.first + (runFirst - head.display.first), head.source.last}, {runFirst, head.display.last}, DisplaySpanKind::Transformed, true};
            head.display.last = runFirst;
            head.source.last  = part.source.first;
            spans.insert(spans.begin() + static_cast<std::ptrdiff_t>(index + 1u), part);
        }
        for (auto at = split ? index + 2u : index; at < spans.size(); ++at)
            if (spans[at].kind == DisplaySpanKind::Source)
                spans[at].kind = DisplaySpanKind::Transformed;
        for (auto at = run; at < text.size(); ++at)
            text[at] = L'\n';
    }

private:
    std::size_t _displayBase{}, _spanBase{};
    std::optional<DisplaySpan> _previousSpan;
    std::optional<StyleRun> _previousRun;
    wchar_t _lastUnit{};
};
#pragma warning(pop)
} // namespace DxUi::RichText::Detail
