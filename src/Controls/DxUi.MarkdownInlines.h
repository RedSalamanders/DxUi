#pragma once
#include "DxUi.MarkdownLabels.h"
#include "DxUi.MarkdownUnicodeData.h"
#include "DxUi.MarkdownWork.h"
#include "DxUi.TextElements.h"
#include "Support/WorkCounters.h"
#include <DxUi/Configuration.h>
#include <DxUi/Failure.h>
#include <DxUi/MarkdownSyntax.h>
#include <DxUi/RichMath.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
#include <limits>

namespace DxUi::RichText::Detail
{
#if DXUI_ENABLE_DIAGNOSTICS
inline thread_local std::size_t testMathOwnershipProbeWork{};
#endif
// Incremental parse reuse (plan item W7.2). A link reference definition as resolution sees it: the first definition of
// each normalized label, in label order. Two parses resolve every link alike exactly when these lists are equal.
struct MarkdownReferenceValue
{
    MarkdownReferenceValue() : label(0u, L' '), destination(0u, L' '), title(0u, L' ')
    {
    }
    std::wstring label, destination, title;
    bool operator==(const MarkdownReferenceValue&) const = default;
};
// A closed top-level subtree the block pass imported from the previous parse: new node indices [first, first + count)
// are old indices [oldFirst, oldFirst + count), and its source moved from oldSource to newSource.
struct MarkdownImportedSubtree
{
    std::size_t first = MarkdownNoNode, count{}, oldFirst{}, oldSource{}, newSource{};
};
// What an incremental inline pass may copy from: the previous parse's nodes and inlines, its effective definitions and
// the inline staging of each of its leaves, and the imported subtrees in node order.
struct MarkdownInlineReuse
{
    const std::vector<Detail::MarkdownNodeData>* oldBlocks{};
    const std::vector<Detail::MarkdownInlineData>* oldInlines{};
    const std::vector<MarkdownReferenceValue>* oldReferences{};
    const std::vector<std::uint32_t>* oldLeafStaging{};
    const std::vector<MarkdownImportedSubtree>* subtrees{};
};
// Owned Unicode inline recognizer. The block pass must finish before global
// references are collected. No decoding is applied inside code or raw HTML.
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4626 5027)
class MarkdownInlines
{
    using Kind             = MarkdownInlineKind;
    using ReferenceDecoder = bool (*)(std::wstring_view, std::size_t, MarkdownLexeme&) noexcept;
    std::wstring_view source_;
    std::wstring_view rawSource_;
    std::optional<MarkdownSourceRegion> sourceRegion_;
    bool sourceRegionEmitted_{};
    std::size_t wikiClose_   = MarkdownNoNode;
    std::size_t wikiScanned_ = 0u;
    MarkdownProfile profile_;
    MarkdownExtensions extensions_;
    std::vector<Detail::MarkdownNodeData>& blocks_;
    std::vector<Detail::MarkdownInlineData>& nodes_;
    std::vector<Detail::MarkdownFootnoteData>& footnotes_;
    std::vector<MarkdownFootnoteReference>& footnoteReferences_;
    std::vector<MarkdownDiagnostic>& diagnostics_;
    ReferenceDecoder referenceDecoder_;
    struct Reference
    {
        Reference() : label(0u, L' '), destination(0u, L' '), title(0u, L' ')
        {
        }
        Reference(const Reference&)            = default;
        Reference& operator=(const Reference&) = default;
        std::wstring label, destination, title;
        std::size_t source{};
    };
    struct Delimiter
    {
        std::size_t node{}, length{}, previous = MarkdownNoNode, next = MarkdownNoNode;
        wchar_t marker{};
        bool open{}, close{};
        std::size_t originalLength{};
    };
    struct Bracket
    {
        std::size_t node{}, offset{}, delimiter = MarkdownNoNode;
        bool image{}, active = true, nested{};
    };
    struct AutolinkVisit
    {
        std::size_t node, parent;
    };
    struct AutolinkFacts
    {
        std::size_t hostEnd{}, emailEnd{}, nextAt = MarkdownNoNode, nextDoubleDot = MarkdownNoNode;
        std::size_t previousDot = MarkdownNoNode, nonDotEnd{}, nonUnderscoreEnd{}, underscores{};
    };
    struct AutolinkRegion
    {
        AutolinkVisit visit;
        std::size_t end{}, next = MarkdownNoNode, current{}, deferred = MarkdownNoNode;
        bool scanning{};
    };
    struct FootnoteVisit
    {
        std::size_t node{};
        bool inlineNode{}, definitionRoot{}, followSibling = true;
    };
    std::vector<Reference> references_;
    std::vector<Delimiter> delimiters_;
    std::vector<Bracket> brackets_;
    std::vector<AutolinkVisit> autolinkWalk_;
    std::vector<AutolinkFacts> autolinkFacts_;
    std::optional<AutolinkRegion> autolinkRegion_;
    std::size_t autolinkFactsCursor_{};
    unsigned autolinkFactsPhase_{};
    std::size_t autolinkInspectionUnits_{}, autolinkDecodedUnits_{}, wikiInspectionUnits_{};
    std::vector<FootnoteVisit> footnoteWalk_;
    std::vector<std::size_t> reachableDefinitions_;
    std::vector<std::size_t> previous_, offsets_, backtickNext_;
    std::vector<std::array<std::uint32_t, 9u>> htmlNext_;
    std::array<std::size_t, 4u> htmlLast_{};
    std::wstring text_;
    // Incremental reuse (W7.2): this parse's effective definitions and per-leaf staging (both carried to the next
    // parse), the subtree walk of a copied leaf, and the staging copied leaves stand for beyond the nodes they copy.
    std::vector<MarkdownReferenceValue> effectiveReferences_;
    std::vector<std::uint32_t> leafStaging_;
    std::vector<std::size_t> copyStack_;
    std::optional<MarkdownInlineReuse> reuse_;
    std::size_t reuseCursor_{}, virtualStaging_{}, leafStart_{};
    bool reuseActive_{};
    std::size_t blockCursor_{}, referenceCursor_{}, cursor_{}, root_ = MarkdownNoNode, tail_ = MarkdownNoNode;
    std::size_t delimiterTail_ = MarkdownNoNode, delimiterHead_ = MarkdownNoNode;
    std::size_t lastLiteral_ = MarkdownNoNode, compactCursor_{}, compactCount_{};
    unsigned compactPhase_{};
    std::size_t inlineFirst_{}, inlineLimit_{};
    std::size_t autolinkDelimiter_ = MarkdownNoNode, underscoreOpen_{};
    bool autolinkBoundary_{}, emailBoundary_{};
    bool referencesComplete_{}, leafActive_{}, autolinksActive_{};
    bool referencesSorted_{}, compactComplete_{}, footnoteWalkStarted_{};
    bool footnoteReferencesFinal_{};
    bool capacityExceeded_{};
    std::size_t footnoteReferenceCursor_{}, footnoteReferenceCount_{};
    std::size_t footnoteUniqueCursor_{}, footnoteUniqueCount_{}, footnoteOrdinal_{}, footnoteQueueHead_{};

    static bool AsciiLetter(wchar_t c) noexcept
    {
        return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z');
    }
    static bool Digit(wchar_t c) noexcept
    {
        return c >= L'0' && c <= L'9';
    }
    static bool AsciiPunctuation(wchar_t c) noexcept
    {
        return (c >= L'!' && c <= L'/') || (c >= L':' && c <= L'@') || (c >= L'[' && c <= L'`') || (c >= L'{' && c <= L'~');
    }
    static bool SourceSpace(wchar_t c) noexcept
    {
        return c == L' ' || c == L'\t' || c == L'\n' || c == L'\r';
    }
    static bool GfmSpace(wchar_t c) noexcept
    {
        return SourceSpace(c) || c == L'\v' || c == L'\f';
    }
    bool GrammarSpace(wchar_t c) const noexcept
    {
        return SourceSpace(c) || (profile_ == MarkdownProfile::Gfm029 && (c == L'\v' || c == L'\f'));
    }
    template <std::size_t N> static bool Contains(const MarkdownUnicodeData::Range (&ranges)[N], std::uint32_t scalar) noexcept
    {
        const auto* entry = std::lower_bound(std::begin(ranges), std::end(ranges), scalar, [](const auto& range, auto value) { return range.last < value; });
        return entry != std::end(ranges) && entry->first <= scalar;
    }
    static std::uint32_t Scalar(std::wstring_view text, std::size_t offset) noexcept
    {
        const auto c = static_cast<std::uint32_t>(text[offset]);
        return IsUtf16LeadSurrogate(text[offset]) && offset + 1u < text.size()
                   ? 0x10000u + ((c - 0xd800u) << 10u) + static_cast<std::uint32_t>(text[offset + 1u]) - 0xdc00u
                   : c;
    }
    static bool White(std::uint32_t c) noexcept
    {
        return c == 0u || c == 9u || c == 10u || c == 12u || c == 13u || Contains(MarkdownUnicodeData::kSpace, c);
    }
    bool Punctuation(std::uint32_t c) const noexcept
    {
        // CommonMark 0.31.2 added Unicode symbols; strict GFM retains its older
        // wording: ASCII punctuation plus Unicode general category P.
        return Contains(MarkdownUnicodeData::kPunctuation, c) &&
               (profile_ != MarkdownProfile::Gfm029 || c < 128u || ! Contains(MarkdownUnicodeData::kSymbol, c));
    }
    static void AppendScalar(std::wstring& result, std::uint32_t scalar)
    {
        if (scalar < 0x10000u)
            result.push_back(static_cast<wchar_t>(scalar));
        else
        {
            scalar -= 0x10000u;
            result.push_back(static_cast<wchar_t>(0xd800u + (scalar >> 10u)));
            result.push_back(static_cast<wchar_t>(0xdc00u + (scalar & 1023u)));
        }
    }
    std::wstring FoldLabel(std::wstring_view text) const
    {
        return NormalizeMarkdownLabel(text, profile_);
    }
    std::wstring Decode(std::wstring_view input) const
    {
        std::wstring result(0u, L' ');
        for (std::size_t i = 0; i < input.size();)
        {
            MarkdownLexeme entity;
            if (input[i] == L'&' && referenceDecoder_(input, i, entity))
            {
                result.append(entity.value.data(), entity.valueLength);
                i = entity.source.last;
            }
            else if (input[i] == L'\\' && i + 1u < input.size() && AsciiPunctuation(input[i + 1u]))
            {
                result.push_back(input[i + 1u]);
                i += 2u;
            }
            else
            {
                result.push_back(input[i] ? input[i] : L'\ufffd');
                ++i;
            }
        }
        return result;
    }
    std::wstring Fragment(const Detail::MarkdownNodeData& block, MarkdownRange range) const
    {
        std::wstring result(0u, L' ');
        for (const auto& line : block.lines)
            for (auto i = std::max(line.source.first, range.first); i < std::min(line.source.last, range.last); ++i)
            {
                if (source_[i] == L'\r')
                {
                    result.push_back(L'\n');
                    if (i + 1u < line.source.last && source_[i + 1u] == L'\n')
                        ++i;
                }
                else
                    result.push_back(source_[i]);
            }
        return result;
    }
    void CollectReference()
    {
        const auto& block = blocks_[referenceCursor_++];
        if (block.block.kind == MarkdownBlockKind::ReferenceDefinition || block.block.kind == MarkdownBlockKind::FootnoteDefinition)
            ::DxUi::Detail::Work().rich.markdownReferenceUnitsRead +=
                (block.label.last - block.label.first) + (block.destination.last - block.destination.first) + (block.title.last - block.title.first);
        if (block.block.kind == MarkdownBlockKind::FootnoteDefinition)
        {
            footnotes_.emplace_back();
            auto& note      = footnotes_.back();
            note.label      = FoldLabel(source_.substr(block.label.first, block.label.last - block.label.first));
            note.definition = referenceCursor_ - 1u;
            return;
        }
        if (block.block.kind != MarkdownBlockKind::ReferenceDefinition)
            return;
        references_.emplace_back();
        auto& reference       = references_.back();
        reference.label       = FoldLabel(Fragment(block, block.label));
        reference.destination = Decode(Fragment(block, block.destination));
        reference.title       = Decode(Fragment(block, block.title));
        reference.source      = block.block.source.first;
    }
    const Reference* Lookup(std::wstring_view label) const
    {
        if (label.empty())
            return nullptr;
        std::size_t characters = 0;
        for (std::size_t i = 0; i < label.size(); i = StepToNextCodePoint(label, i))
            if (++characters > 999u)
                return nullptr;
        const auto folded = FoldLabel(label);
        if (folded.empty())
            return nullptr;
        const auto entry = std::lower_bound(
            references_.begin(), references_.end(), folded, [](const auto& reference, const auto& wanted) { return reference.label < wanted; });
        return entry != references_.end() && entry->label == folded ? &*entry : nullptr;
    }
    MarkdownRange Range(std::size_t first, std::size_t last) const noexcept
    {
        return {offsets_[first],
                last > first ? offsets_[last - 1u] + (((text_[last - 1u] == L'\n' && source_[offsets_[last - 1u]] == L'\r') ||
                                                       (text_[last - 1u] == L'|' && source_[offsets_[last - 1u]] == L'\\')) &&
                                                              offsets_[last - 1u] + 1u < source_.size() && source_[offsets_[last - 1u] + 1u] == text_[last - 1u]
                                                          ? 2u
                                                          : 1u)
                             : offsets_[first]};
    }
    // Staging records for node-capacity admission: the nodes staged so far plus, for each copied leaf, the shells its
    // parse would have staged beyond the nodes it published, so a copy admits exactly what a full parse admits.
    std::size_t Staged() const noexcept
    {
        return nodes_.size() + virtualStaging_;
    }
    void FinishLeafStaging(std::size_t staging) noexcept
    {
        if (blockCursor_ < leafStaging_.size())
            leafStaging_[blockCursor_] = static_cast<std::uint32_t>(staging);
    }
    // W7.2: once the definitions are known, copying is admitted when they resolve every label as the previous parse did.
    void DecideReuse()
    {
        leafStaging_.assign(blocks_.size(), 0u);
        for (const auto& reference : references_)
            if (effectiveReferences_.empty() || effectiveReferences_.back().label != reference.label)
            {
                effectiveReferences_.emplace_back();
                effectiveReferences_.back().label       = reference.label;
                effectiveReferences_.back().destination = reference.destination;
                effectiveReferences_.back().title       = reference.title;
            }
        if (! reuse_ || reuse_->subtrees->empty())
            return;
        reuseActive_ = *reuse_->oldReferences == effectiveReferences_;
        if (! reuseActive_)
            ++::DxUi::Detail::Work().rich.markdownInlineFullReparses;
    }
    // W7.2: the current block lies in an imported subtree whose old leaf can be copied: returns its old node index.
    std::size_t ImportedOldBlock() noexcept
    {
        if (! reuseActive_)
            return MarkdownNoNode;
        const auto& subtrees = *reuse_->subtrees;
        while (reuseCursor_ < subtrees.size() && subtrees[reuseCursor_].first + subtrees[reuseCursor_].count <= blockCursor_)
            ++reuseCursor_;
        if (reuseCursor_ == subtrees.size() || subtrees[reuseCursor_].first > blockCursor_)
            return MarkdownNoNode;
        return subtrees[reuseCursor_].oldFirst + (blockCursor_ - subtrees[reuseCursor_].first);
    }
    // W7.2: copies the unchanged leaf's inline forest from the previous parse, shifted, instead of scanning its text.
    // Refuses (the leaf is parsed) for a forest with a footnote reference or source editor, or one that is not a single
    // contiguous index range of the old dense forest. Indivisible, proportional to the leaf's nodes.
    bool CopyLeaf(std::size_t oldIndex)
    {
        const auto& oldBlocks  = *reuse_->oldBlocks;
        const auto& oldInlines = *reuse_->oldInlines;
        if (oldIndex >= oldBlocks.size() || oldBlocks[oldIndex].block.kind != blocks_[blockCursor_].block.kind || oldIndex >= reuse_->oldLeafStaging->size())
            return false;
        const auto& subtree = (*reuse_->subtrees)[reuseCursor_];
        const auto root     = oldBlocks[oldIndex].firstInline;
        std::size_t low = root, high = root, count = 0u;
        copyStack_.clear();
        if (root != MarkdownNoNode)
            copyStack_.push_back(root);
        while (! copyStack_.empty())
        {
            const auto index = copyStack_.back();
            copyStack_.pop_back();
            if (index >= oldInlines.size() || count == oldInlines.size())
                return false;
            const auto& node = oldInlines[index];
            if (node.kind == Kind::FootnoteReference || node.kind == Kind::SourceEditor)
                return false;
            ++count;
            low  = (std::min)(low, index);
            high = (std::max)(high, index);
            if (node.firstChild != MarkdownNoNode)
                copyStack_.push_back(node.firstChild);
            if (node.nextSibling != MarkdownNoNode)
                copyStack_.push_back(node.nextSibling);
        }
        if (count && high - low + 1u != count)
            return false;
        const std::size_t staging = (std::max)(static_cast<std::size_t>((*reuse_->oldLeafStaging)[oldIndex]), count);
        // A full parse of this leaf stages `staging` records; it fails exactly when they do not all fit.
        if (blocks_.size() >= MarkdownSyntax::MaximumNodeRecords || Staged() + staging > MarkdownSyntax::MaximumNodeRecords - blocks_.size())
        {
            capacityExceeded_ = true;
            return true;
        }
        const auto base  = nodes_.size();
        const auto shift = [&](std::size_t at) noexcept { return subtree.newSource + (at - subtree.oldSource); };
        for (std::size_t index = low; count && index <= high; ++index)
        {
            nodes_.push_back(oldInlines[index]);
            previous_.push_back(MarkdownNoNode);
            auto& node        = nodes_.back();
            node.source.first = shift(node.source.first);
            node.source.last  = shift(node.source.last);
            if (node.firstChild != MarkdownNoNode)
                node.firstChild = base + (node.firstChild - low);
            if (node.nextSibling != MarkdownNoNode)
                node.nextSibling = base + (node.nextSibling - low);
        }
        virtualStaging_ += staging - count;
        FinishLeafStaging(staging);
        blocks_[blockCursor_].firstInline = count ? base + (root - low) : MarkdownNoNode;
        ++blockCursor_;
        auto& work = ::DxUi::Detail::Work().rich;
        ++work.markdownInlineLeavesCopied;
        work.markdownNodesCopied += count;
        return true;
    }
    std::size_t Append(Kind kind, std::size_t first, std::size_t last, std::wstring_view value = {}, bool mergeText = true)
    {
        const auto range = Range(first, last);
        if (kind == Kind::Text && mergeText && tail_ != MarkdownNoNode && tail_ == lastLiteral_ && nodes_[tail_].source.last == range.first)
        {
            nodes_[tail_].value.append(value);
            nodes_[tail_].source.last = range.last;
            return tail_;
        }
        if (blocks_.size() >= MarkdownSyntax::MaximumNodeRecords || Staged() >= MarkdownSyntax::MaximumNodeRecords - blocks_.size())
        {
            capacityExceeded_ = true;
            return MarkdownNoNode;
        }
        const auto index = nodes_.size();
        nodes_.emplace_back();
        previous_.push_back(tail_);
        auto& node  = nodes_.back();
        node.kind   = kind;
        node.source = range;
        node.value  = value;
        if (tail_ == MarkdownNoNode)
            root_ = index;
        else
            nodes_[tail_].nextSibling = index;
        tail_        = index;
        lastLiteral_ = kind == Kind::Text && mergeText ? index : MarkdownNoNode;
        return index;
    }
    void FilterHtml(std::size_t index)
    {
        if (! HasMarkdownExtension(extensions_, MarkdownExtensions::TagFilter))
            return;
        auto& node                               = nodes_[index];
        const auto raw                           = std::wstring_view(node.value);
        constexpr std::wstring_view disallowed[] = {L"title", L"textarea", L"style", L"xmp", L"iframe", L"noembed", L"noframes", L"script", L"plaintext"};
        for (std::size_t i = 0u; i < raw.size(); ++i)
        {
            if (raw[i] != L'<')
                continue;
            auto first = i + 1u;
            if (first < raw.size() && raw[first] == L'/')
                ++first;
            for (const auto tag : disallowed)
            {
                if (first + tag.size() >= raw.size())
                    continue;
                bool equal = true;
                for (std::size_t j = 0; j < tag.size(); ++j)
                {
                    auto c = raw[first + j];
                    if (c >= L'A' && c <= L'Z')
                        c = static_cast<wchar_t>(c + 32);
                    if (c != tag[j])
                    {
                        equal = false;
                        break;
                    }
                }
                const auto boundary = first + tag.size();
                const bool end =
                    GfmSpace(raw[boundary]) || raw[boundary] == L'>' || (raw[boundary] == L'/' && boundary + 1u < raw.size() && raw[boundary + 1u] == L'>');
                if (equal && end)
                {
                    node.filteredHtmlOpeners.push_back(i);
                    break;
                }
            }
        }
    }
    void OpaqueHtmlBlock()
    {
        if (blocks_.size() >= MarkdownSyntax::MaximumNodeRecords || Staged() >= MarkdownSyntax::MaximumNodeRecords - blocks_.size())
        {
            capacityExceeded_ = true;
            return;
        }
        const auto index = nodes_.size();
        nodes_.emplace_back();
        previous_.push_back(MarkdownNoNode);
        FinishLeafStaging(1u);
        auto& block       = blocks_[blockCursor_++];
        block.firstInline = index;
        auto& node        = nodes_[index];
        node.kind         = Kind::Html;
        node.source       = block.block.source;
        ++::DxUi::Detail::Work().rich.markdownInlineLeavesParsed;
        for (const auto& line : block.lines)
        {
            ::DxUi::Detail::Work().rich.markdownInlineUnitsScanned += line.source.last - line.source.first;
            node.value.append(line.leadingSpaces, L' ');
            for (auto i = line.source.first; i < line.source.last; ++i)
            {
                if (source_[i] == L'\r')
                {
                    node.value.push_back(L'\n');
                    if (i + 1u < line.source.last && source_[i + 1u] == L'\n')
                        ++i;
                }
                else
                    node.value.push_back(source_[i] ? source_[i] : L'\ufffd');
            }
        }
        if (! node.value.empty() && node.value.back() != L'\n')
            node.value.push_back(L'\n');
        FilterHtml(index);
    }
    bool Compact()
    {
        // Delimiter/bracket shells are staging only. Publish a dense semantic
        // forest; each marking, index and copy transition is separately budgeted.
        if (! compactPhase_)
        {
            previous_.assign(nodes_.size(), MarkdownNoNode);
            offsets_.clear();
            compactCursor_ = 0u;
            compactPhase_  = 1u;
        }
        else if (compactPhase_ == 1u)
        {
            if (compactCursor_ < blocks_.size())
            {
                const auto root = blocks_[compactCursor_++].firstInline;
                if (root != MarkdownNoNode)
                    offsets_.push_back(root);
            }
            else
            {
                compactPhase_  = 2u;
                compactCursor_ = 0u;
            }
        }
        else if (compactPhase_ == 2u)
        {
            if (! offsets_.empty())
            {
                const auto index = offsets_.back();
                offsets_.pop_back();
                if (previous_[index] != MarkdownNoNode)
                    DxUi::Failure::FailContract(E_UNEXPECTED);
                previous_[index] = 0u;
                if (nodes_[index].firstChild != MarkdownNoNode)
                    offsets_.push_back(nodes_[index].firstChild);
                if (nodes_[index].nextSibling != MarkdownNoNode)
                    offsets_.push_back(nodes_[index].nextSibling);
            }
            else
                compactPhase_ = 3u;
        }
        else if (compactPhase_ == 3u)
        {
            if (compactCursor_ < nodes_.size())
            {
                auto& entry = previous_[compactCursor_++];
                if (entry != MarkdownNoNode)
                    entry = compactCount_++;
            }
            else
            {
                compactPhase_  = 4u;
                compactCursor_ = 0u;
            }
        }
        else if (compactPhase_ == 4u)
        {
            if (compactCursor_ < blocks_.size())
            {
                auto& root = blocks_[compactCursor_++].firstInline;
                if (root != MarkdownNoNode)
                    root = previous_[root];
            }
            else
            {
                compactPhase_  = 5u;
                compactCursor_ = 0u;
            }
        }
        else if (compactCursor_ < nodes_.size())
        {
            const auto index = compactCursor_++, target = previous_[index];
            if (target == MarkdownNoNode)
                return false;
            if (target != index)
                nodes_[target] = nodes_[index];
            auto& node = nodes_[target];
            if (node.firstChild != MarkdownNoNode)
                node.firstChild = previous_[node.firstChild];
            if (node.nextSibling != MarkdownNoNode)
                node.nextSibling = previous_[node.nextSibling];
        }
        else
        {
            nodes_.resize(compactCount_);
            return true;
        }
        return false;
    }
    void Remove(std::size_t index)
    {
        const auto next = nodes_[index].nextSibling, previous = previous_[index];
        if (previous == MarkdownNoNode)
            root_ = next;
        else
            nodes_[previous].nextSibling = next;
        if (next == MarkdownNoNode)
            tail_ = previous;
        else
            previous_[next] = previous;
        nodes_[index].nextSibling = MarkdownNoNode;
    }
    void RemoveDelimiter(std::size_t index) noexcept
    {
        auto& delimiter = delimiters_[index];
        if (delimiter.previous != MarkdownNoNode)
            delimiters_[delimiter.previous].next = delimiter.next;
        else
            delimiterHead_ = delimiter.next;
        if (delimiter.next != MarkdownNoNode)
            delimiters_[delimiter.next].previous = delimiter.previous;
        else
            delimiterTail_ = delimiter.previous;
    }
    void Emphasis(std::size_t bottom)
    {
        // Six failed-opener floors per marker distinguish whether the closer
        // can also open and its length modulo three. The CommonMark rule of
        // three rejects ambiguous matches; floors avoid rescanning failed runs.
        std::array<std::array<std::size_t, 6>, 6> lower;
        for (auto& marker : lower)
            marker.fill(bottom);
        auto closer = bottom == MarkdownNoNode ? delimiterHead_ : delimiters_[bottom].next;
        while (closer != MarkdownNoNode)
        {
            const auto close = delimiters_[closer];
            if (! close.close)
            {
                closer = close.next;
                continue;
            }
            const auto marker   = close.marker == L'*'   ? 0u
                                  : close.marker == L'_' ? 1u
                                  : close.marker == L'~' ? 2u
                                  : close.marker == L'^' ? 3u
                                  : close.marker == L'=' ? 4u
                                                         : 5u;
            const auto category = (close.open ? 3u : 0u) + close.originalLength % 3u;
            auto opener         = close.previous;
            while (opener != bottom && opener != MarkdownNoNode)
            {
                if (lower[marker][category] != MarkdownNoNode && opener <= lower[marker][category])
                {
                    opener = bottom;
                    break;
                }
                const auto& open = delimiters_[opener];
                const bool odd = (close.marker == L'*' || close.marker == L'_') && (close.open || open.close) &&
                                 (close.originalLength + open.originalLength) % 3u == 0u && (close.originalLength % 3u != 0u || open.originalLength % 3u != 0u);
                if (open.marker == close.marker && open.open && ! odd && ((close.marker == L'*' || close.marker == L'_') || open.length == close.length))
                    break;
                opener = open.previous;
            }
            if (opener == bottom || opener == MarkdownNoNode)
            {
                lower[marker][category] = close.previous;
                const auto index        = closer;
                closer                  = close.next;
                if (! close.open)
                    RemoveDelimiter(index);
                continue;
            }
            auto& open          = delimiters_[opener];
            const auto use      = close.marker != L'*' && close.marker != L'_' ? close.length : open.length >= 2u && close.length >= 2u ? 2u : 1u;
            const auto openNode = open.node, closeNode = close.node;
            const auto first = nodes_[openNode].nextSibling, last = previous_[closeNode];
            const auto wrapper = nodes_.size();
            if (blocks_.size() >= MarkdownSyntax::MaximumNodeRecords || Staged() >= MarkdownSyntax::MaximumNodeRecords - blocks_.size())
            {
                capacityExceeded_ = true;
                return;
            }
            nodes_.emplace_back();
            previous_.push_back(openNode);
            nodes_[wrapper].kind         = close.marker == L'~'   ? (use == 2u ? Kind::Strikethrough : Kind::Subscript)
                                           : close.marker == L'^' ? Kind::Superscript
                                           : close.marker == L'=' ? Kind::Highlight
                                           : close.marker == L'+' ? Kind::Inserted
                                           : use == 2u            ? Kind::Strong
                                                                  : Kind::Emphasis;
            nodes_[wrapper].source       = {nodes_[openNode].source.last - use, nodes_[closeNode].source.first + use};
            nodes_[wrapper].firstChild   = first;
            nodes_[wrapper].nextSibling  = closeNode;
            nodes_[openNode].nextSibling = wrapper;
            previous_[closeNode]         = wrapper;
            previous_[first]             = MarkdownNoNode;
            nodes_[last].nextSibling     = MarkdownNoNode;
            auto between                 = open.next;
            while (between != closer)
            {
                const auto next = delimiters_[between].next;
                RemoveDelimiter(between);
                between = next;
            }
            open.length -= use;
            delimiters_[closer].length -= use;
            nodes_[openNode].value.resize(open.length);
            nodes_[openNode].source.last -= use;
            nodes_[closeNode].value.erase(0u, use);
            nodes_[closeNode].source.first += use;
            if (! open.length)
            {
                Remove(openNode);
                RemoveDelimiter(opener);
            }
            if (! delimiters_[closer].length)
            {
                const auto next = delimiters_[closer].next;
                Remove(closeNode);
                RemoveDelimiter(closer);
                closer = next;
            }
        }
        auto remove = bottom == MarkdownNoNode ? delimiterTail_ : delimiters_[bottom].next;
        if (bottom == MarkdownNoNode)
            while (remove != MarkdownNoNode)
            {
                const auto previous = delimiters_[remove].previous;
                RemoveDelimiter(remove);
                remove = previous;
            }
        else
            while (remove != MarkdownNoNode)
            {
                const auto next = delimiters_[remove].next;
                RemoveDelimiter(remove);
                remove = next;
            }
    }
    void StartLeaf()
    {
        const auto& block = blocks_[blockCursor_];
        text_.clear();
        wikiClose_   = MarkdownNoNode;
        wikiScanned_ = 0u;
        offsets_.clear();
        delimiters_.clear();
        brackets_.clear();
        cursor_ = 0u;
        root_ = tail_ = delimiterTail_ = delimiterHead_ = lastLiteral_ = MarkdownNoNode;
        leafStart_                                                     = Staged();
        ++::DxUi::Detail::Work().rich.markdownInlineLeavesParsed;
        for (const auto& line : block.lines)
        {
            ::DxUi::Detail::Work().rich.markdownInlineUnitsScanned += line.source.last - line.source.first;
            for (unsigned space = 0; space < line.leadingSpaces; ++space)
            {
                text_.push_back(L' ');
                offsets_.push_back(line.source.first);
            }
            for (auto i = line.source.first; i < line.source.last; ++i)
            {
                // Table row splitting precedes inline parsing: an escaped pipe
                // loses its backslash even inside a code span.
                offsets_.push_back(i);
                if (block.block.kind == MarkdownBlockKind::TableCell && source_[i] == L'\\' && i + 1u < line.source.last && source_[i + 1u] == L'|')
                    ++i;
                if (source_[i] == L'\r')
                {
                    text_.push_back(L'\n');
                    if (i + 1u < line.source.last && source_[i + 1u] == L'\n')
                        ++i;
                }
                else
                    text_.push_back(source_[i] ? source_[i] : L'\ufffd');
            }
        }
        const bool taskWhitespace =
            text_.size() > 3u && GfmSpace(text_[3]) && (text_[3] != L'\n' || text_.find_first_not_of(L" \t\r\n", 4u) != std::wstring::npos);
        while (! text_.empty() && SourceSpace(text_.back()))
        {
            text_.pop_back();
            offsets_.pop_back();
        }
        // A zero-length active interval still needs a token boundary: without
        // one, a delimiter run on either side could consume the insertion site.
        if (! sourceRegionEmitted_ && sourceRegion_ && sourceRegion_->kind == MarkdownSourceRegionKind::Inline &&
            sourceRegion_->source.first == sourceRegion_->source.last && sourceRegion_->source.first >= block.block.content.first &&
            sourceRegion_->source.first <= block.block.content.last)
        {
            const auto found = std::lower_bound(offsets_.begin(), offsets_.end(), sourceRegion_->source.first);
            const auto index = static_cast<std::size_t>(found - offsets_.begin());
            offsets_.insert(found, sourceRegion_->source.first);
            text_.insert(text_.begin() + static_cast<std::ptrdiff_t>(index), L'\ufffc');
        }
        offsets_.push_back(block.block.content.last);
        // The math ownership probes share one leaf-local index. Multiple
        // unmatched openers must never each search the remaining leaf anew.
        htmlNext_.clear();
        htmlLast_.fill(std::wstring::npos);
        const bool htmlTerminators = text_.find(L'<') != std::wstring::npos;
        AccountMarkdownWork(&MarkdownWorkCounts::htmlIndexUnits, text_.size());
        constexpr auto none = std::numeric_limits<std::uint32_t>::max();
        std::array<std::uint32_t, 9u> next{{none, none, none, none, none, none, none, none, none}};
        if (profile_ == MarkdownProfile::RichMarkdown && text_.find_first_of(L"$\\") != std::wstring::npos)
        {
            if (text_.size() >= none)
            {
                capacityExceeded_ = true;
                return;
            }
            htmlNext_.resize(text_.size() + 1u);
            htmlNext_.back() = next;
            std::size_t slashes{};
            for (std::size_t i = 0u; i < text_.size(); ++i)
            {
                std::uint32_t flags{};
                const bool escaped = slashes % 2u != 0u;
                if (! escaped && text_[i] == L'\\' && i + 1u < text_.size())
                {
                    if (text_[i + 1u] == L')')
                        flags |= 1u;
                    if (text_[i + 1u] == L']')
                        flags |= 2u;
                }
                if (! escaped && text_[i] == L'$')
                {
                    if (i && ! SourceSpace(text_[i - 1u]) && (i + 1u == text_.size() || ! Digit(text_[i + 1u])))
                        flags |= 4u;
                    if (i + 1u < text_.size() && text_[i + 1u] == L'$')
                        flags |= 8u;
                }
                htmlNext_[i][4] = flags;
                slashes         = text_[i] == L'\\' ? slashes + 1u : 0u;
#if DXUI_ENABLE_DIAGNOSTICS
                ++testMathOwnershipProbeWork;
#endif
            }
        }
        const auto indexTerminator = [&](std::size_t i)
        {
            if (! htmlTerminators && htmlNext_.empty())
                return;
            AccountMarkdownWork(&MarkdownWorkCounts::htmlIndexUnits);
            const auto remember = [&](std::size_t slot)
            {
                if (htmlLast_[slot] == std::wstring::npos)
                    htmlLast_[slot] = i;
                next[slot] = static_cast<std::uint32_t>(i);
            };
            if (text_[i] == L'>')
                remember(0u);
            if (i + 2u < text_.size() && text_[i] == L'-' && text_[i + 1u] == L'-' && text_[i + 2u] == L'>')
                remember(1u);
            if (i + 1u < text_.size() && text_[i] == L'?' && text_[i + 1u] == L'>')
                remember(2u);
            if (i + 2u < text_.size() && text_[i] == L']' && text_[i + 1u] == L']' && text_[i + 2u] == L'>')
                remember(3u);
            if (htmlNext_.empty())
                return;
#if DXUI_ENABLE_DIAGNOSTICS
            ++testMathOwnershipProbeWork;
#endif
            const auto flags = htmlNext_[i][4];
            for (std::size_t bit = 0u; bit < 4u; ++bit)
                if ((flags & (1u << bit)) != 0u)
                    next[4u + bit] = static_cast<std::uint32_t>(i);
            if (text_[i] == L'\n')
                next[8] = static_cast<std::uint32_t>(i);
            htmlNext_[i] = next;
        };
        // Index equal-length backtick runs once, so unmatched runs cannot cause
        // repeated scans over an entire paragraph.
        backtickNext_.assign(text_.size(), MarkdownNoNode);
        std::vector<std::size_t> last(text_.size() + 1u, MarkdownNoNode);
        for (std::size_t end = text_.size(); end > 0u;)
        {
            if (text_[end - 1u] != L'`')
            {
                indexTerminator(end - 1u);
                --end;
                continue;
            }
            auto first = end - 1u;
            while (first > 0u && text_[first - 1u] == L'`')
                --first;
            for (auto i = end; i > first; --i)
                indexTerminator(i - 1u);
            const auto length    = end - first;
            backtickNext_[first] = last[length];
            last[length]         = first;
            end                  = first;
        }
        // GFM task markers apply only to the first paragraph of a list item.
        if (HasMarkdownExtension(extensions_, MarkdownExtensions::TaskLists) && block.block.kind == MarkdownBlockKind::Paragraph &&
            block.parent != MarkdownNoNode && blocks_[block.parent].block.kind == MarkdownBlockKind::ListItem &&
            blocks_[block.parent].firstChild == blockCursor_ && text_.size() >= 3u && text_[0] == L'[' && text_[2] == L']' &&
            (GfmSpace(text_[1]) || text_[1] == L'x' || text_[1] == L'X') && taskWhitespace)
        {
            blocks_[block.parent].task = GfmSpace(text_[1]) ? MarkdownTask::Unchecked : MarkdownTask::Checked;
            cursor_                    = 3u;
            while (cursor_ < text_.size() && GfmSpace(text_[cursor_]))
                ++cursor_;
        }
        leafActive_ = true;
    }
    void SkipSpace(std::wstring_view text, std::size_t& i) const noexcept
    {
        while (i < text.size() && GrammarSpace(text[i]))
            ++i;
    }
    bool InlineLink(std::size_t& end, std::wstring& destination, std::wstring& title) const
    {
        auto i = end;
        if (i == text_.size() || text_[i++] != L'(')
            return false;
        SkipSpace(text_, i);
        auto first = i;
        if (i < text_.size() && text_[i] == L'<')
        {
            first = ++i;
            while (i < text_.size() && text_[i] != L'>')
            {
                if (text_[i] == L'\n' || text_[i] == L'<')
                    return false;
                if (text_[i] == L'\\' && i + 1u < text_.size() && AsciiPunctuation(text_[i + 1u]))
                    ++i;
                ++i;
            }
            if (i == text_.size())
                return false;
            destination = Decode(std::wstring_view(text_).substr(first, i - first));
            ++i;
        }
        else
        {
            unsigned depth = 0;
            while (i < text_.size())
            {
                AccountMarkdownWork(&MarkdownWorkCounts::linkDestinationUnits);
                const auto c = text_[i];
                if (c <= L' ' || c == 127)
                    break;
                if (c == L'\\' && i + 1u < text_.size() && AsciiPunctuation(text_[i + 1u]))
                {
                    i += 2u;
                    continue;
                }
                if (c == L'(')
                {
                    if (++depth > 32u)
                        return false;
                }
                if (c == L')')
                {
                    if (! depth)
                        break;
                    --depth;
                }
                ++i;
            }
            if (depth)
                return false;
            destination = Decode(std::wstring_view(text_).substr(first, i - first));
        }
        const auto afterDestination = i;
        SkipSpace(text_, i);
        if (i > afterDestination && i < text_.size() && (text_[i] == L'\'' || text_[i] == L'"' || text_[i] == L'('))
        {
            const auto open = text_[i++], close = open == L'(' ? L')' : open;
            first = i;
            while (i < text_.size() && text_[i] != close)
            {
                if (open == L'(' && text_[i] == L'(')
                    return false;
                if (text_[i] == L'\\' && i + 1u < text_.size() && AsciiPunctuation(text_[i + 1u]))
                    ++i;
                ++i;
            }
            if (i == text_.size())
                return false;
            title = Decode(std::wstring_view(text_).substr(first, i - first));
            ++i;
            SkipSpace(text_, i);
        }
        if (i == text_.size() || text_[i] != L')')
            return false;
        end = i + 1u;
        return true;
    }
    std::size_t FootnoteFor(std::wstring_view rawLabel) const
    {
        const auto label = FoldLabel(rawLabel);
        const auto found =
            std::lower_bound(footnotes_.begin(), footnotes_.end(), label, [](const auto& note, const auto& wanted) { return note.label < wanted; });
        return found != footnotes_.end() && found->label == label ? static_cast<std::size_t>(found - footnotes_.begin()) : MarkdownNoNode;
    }
    bool Footnote(const Bracket& bracket, std::size_t end)
    {
        if (profile_ != MarkdownProfile::RichMarkdown || bracket.image || bracket.nested || ! brackets_.empty())
            return false;
        const auto range = Range(bracket.offset, end);
        const auto raw   = source_.substr(range.first, range.last - range.first);
        if (raw.size() < 4u || ! raw.starts_with(L"[^") || raw.back() != L']')
            return false;
        const auto label = raw.substr(2u, raw.size() - 3u);
        if (! ValidFootnoteLabel(label))
            return false;
        const auto binding = FootnoteFor(label);
        Emphasis(bracket.delimiter);
        if (capacityExceeded_)
            return true;
        auto& node  = nodes_[bracket.node];
        node.kind   = Kind::FootnoteReference;
        node.source = range;
        node.value.assign(raw);
        node.firstChild = node.nextSibling = MarkdownNoNode;
        footnoteReferences_.push_back({bracket.node, binding, 0u});
        tail_        = bracket.node;
        lastLiteral_ = MarkdownNoNode;
        cursor_      = end;
        if (binding == MarkdownNoNode)
            diagnostics_.push_back({MarkdownDiagnosticCode::UndefinedFootnote, range, blockCursor_});
        return true;
    }
    bool CloseBracket()
    {
        if (brackets_.empty())
            return false;
        const auto bracket = brackets_.back();
        brackets_.pop_back();
        if (! bracket.active)
            return false;
        auto end = cursor_ + 1u;
        std::wstring destination(0u, L' '), title(0u, L' ');
        bool found = InlineLink(end, destination, title);
        if (! found)
        {
            end                        = cursor_ + 1u;
            const Reference* reference = nullptr;
            bool explicitLabel         = false;
            if (end < text_.size() && text_[end] == L'[')
            {
                auto last = end + 1u;
                while (last < text_.size() && text_[last] != L']' && text_[last] != L'[')
                {
                    if (text_[last] == L'\\' && last + 1u < text_.size() && AsciiPunctuation(text_[last + 1u]))
                        ++last;
                    ++last;
                }
                if (last < text_.size() && text_[last] == L']')
                {
                    explicitLabel    = last > end + 1u;
                    const auto label = explicitLabel ? std::wstring_view(text_).substr(end + 1u, last - end - 1u)
                                                     : std::wstring_view(text_).substr(bracket.offset + (bracket.image ? 2u : 1u),
                                                                                       cursor_ - bracket.offset - (bracket.image ? 2u : 1u));
                    reference        = Lookup(label);
                    if (reference)
                        end = last + 1u;
                }
            }
            if (! reference && ! explicitLabel && ! bracket.nested)
                reference =
                    Lookup(std::wstring_view(text_).substr(bracket.offset + (bracket.image ? 2u : 1u), cursor_ - bracket.offset - (bracket.image ? 2u : 1u)));
            if (reference)
            {
                destination = reference->destination;
                title       = reference->title;
                found       = true;
            }
        }
        if (! found && Footnote(bracket, cursor_ + 1u))
            return true;
        if (! brackets_.empty())
            brackets_.back().nested = true;
        if (! found)
            return false;
        Emphasis(bracket.delimiter);
        if (capacityExceeded_)
            return true;
        const auto first = nodes_[bracket.node].nextSibling;
        if (first != MarkdownNoNode)
        {
            nodes_[tail_].nextSibling = MarkdownNoNode;
            previous_[first]          = MarkdownNoNode;
        }
        auto& node = nodes_[bracket.node];
        node.kind  = bracket.image ? Kind::Image : Kind::Link;
        node.value.clear();
        node.destination = destination;
        node.title       = title;
        node.firstChild  = first;
        node.nextSibling = MarkdownNoNode;
        node.source      = Range(bracket.offset, end);
        tail_            = bracket.node;
        if (! bracket.image)
            for (auto& earlier : brackets_)
                if (! earlier.image)
                    earlier.active = false;
        cursor_ = end;
        return true;
    }
    static bool Email(std::wstring_view text, bool extended, std::size_t* work = nullptr) noexcept
    {
        std::size_t at = 0u;
        while (at < text.size() && text[at] != L'@')
        {
            if (work)
                ++*work;
            if (! AsciiLetter(text[at]) && ! Digit(text[at]) &&
                std::wstring_view(extended ? L".-_+" : L".!#$%&'*+-/=?^_`{|}~").find(text[at]) == std::wstring_view::npos)
                return false;
            ++at;
        }
        if (! at || at + 1u >= text.size())
            return false;
        std::size_t label = 0u, dots = 0u;
        for (auto i = at + 1u; i <= text.size(); ++i)
        {
            if (work)
                ++*work;
            if (i == text.size() || text[i] == L'.')
            {
                if (! label || label > 63u || text[i - 1u] == L'-')
                    return false;
                label = 0u;
                if (i < text.size())
                    ++dots;
            }
            else
            {
                if ((! AsciiLetter(text[i]) && ! Digit(text[i]) && text[i] != L'-' && ! (extended && text[i] == L'_')) || (! label && text[i] == L'-'))
                    return false;
                ++label;
            }
        }
        return ! extended || (dots && (AsciiLetter(text.back()) || Digit(text.back())));
    }
    std::optional<std::size_t> AngleAutolinkEnd(std::size_t start,
                                                std::optional<std::size_t> knownEnd = std::nullopt,
                                                std::size_t* work                   = nullptr) const noexcept
    {
        auto end = knownEnd.value_or(std::wstring::npos);
        if (! knownEnd)
        {
            for (auto i = start + 1u; i < text_.size(); ++i)
            {
                if (work)
                    ++*work;
                const auto c = text_[i];
                if (c == L'>')
                {
                    end = i;
                    break;
                }
                if (c <= L' ' || c == L'<' || c == 127)
                    return std::nullopt;
            }
        }
        if (end == std::wstring::npos)
            return std::nullopt;
        const auto content = std::wstring_view(text_).substr(start + 1u, end - start - 1u);
        if (work)
            *work += std::min(content.size(), size_t{33u});
        const auto colon = content.substr(0u, 33u).find(L':');
        bool uri         = colon >= 2u && colon <= 32u && colon != std::wstring_view::npos && AsciiLetter(content.front());
        if (uri)
        {
            for (std::size_t i = 1u; i < colon; ++i)
            {
                if (work)
                    ++*work;
                if (! AsciiLetter(content[i]) && ! Digit(content[i]) && content[i] != L'+' && content[i] != L'.' && content[i] != L'-')
                {
                    uri = false;
                    break;
                }
            }
            for (const auto c : content)
            {
                if (work)
                    ++*work;
                if (c <= L' ' || c == L'<' || c == 127)
                {
                    uri = false;
                    break;
                }
            }
        }
        const bool email = ! uri && Email(content, false, work);
        if (! uri && ! email)
            return std::nullopt;
        return end;
    }
    bool AngleAutolink()
    {
        const auto found = AngleAutolinkEnd(cursor_, std::nullopt, &autolinkInspectionUnits_);
        if (! found)
            return false;
        const auto end     = found.value();
        const auto content = std::wstring_view(text_).substr(cursor_ + 1u, end - cursor_ - 1u);
        const bool email   = content.find(L':') == std::wstring_view::npos;
        const auto link    = Append(Kind::Link, cursor_, end + 1u);
        if (link == MarkdownNoNode)
            return true;
        nodes_[link].destination = email ? std::wstring(L"mailto:") + std::wstring(content) : std::wstring(content);
        const auto child         = nodes_.size();
        if (blocks_.size() >= MarkdownSyntax::MaximumNodeRecords || Staged() >= MarkdownSyntax::MaximumNodeRecords - blocks_.size())
        {
            capacityExceeded_ = true;
            return true;
        }
        nodes_.emplace_back();
        previous_.push_back(MarkdownNoNode);
        nodes_[child].kind      = Kind::Text;
        nodes_[child].source    = Range(cursor_ + 1u, end);
        nodes_[child].value     = content;
        nodes_[link].firstChild = child;
        for (auto& bracket : brackets_)
            if (! bracket.image)
                bracket.active = false;
        cursor_ = end + 1u;
        return true;
    }
    struct HtmlLookahead
    {
        std::size_t angle{}, comment{}, processing{}, cdata{};
    };
    std::size_t FindHtmlTerminator(std::size_t start, std::wstring_view suffix, std::size_t first, std::size_t slot) const noexcept
    {
        // Last-occurrence facts reject impossible searches in constant work;
        // successful searches consume the complete resulting HTML node.
        if (htmlLast_[slot] == std::wstring::npos || htmlLast_[slot] < start + first)
            return std::wstring::npos;
        const auto input = std::wstring_view(text_).substr(start);
        const auto end   = input.find(suffix, first);
        AccountMarkdownWork(&MarkdownWorkCounts::htmlSearchedUnits,
                            first > input.size()             ? 0u
                            : end == std::wstring_view::npos ? input.size() - first
                                                             : end - first + suffix.size());
        return end;
    }
    std::size_t HtmlEnd(std::size_t start, const HtmlLookahead* lookahead = nullptr, std::size_t* work = nullptr) const noexcept
    {
        const auto input = std::wstring_view(text_).substr(start);
        const auto tick  = [&]() noexcept
        {
            if (work)
                ++*work;
        };
        const auto skipSpace = [&](std::size_t& at) noexcept
        {
            while (at < input.size() && GrammarSpace(input[at]))
            {
                tick();
                ++at;
            }
        };
        auto terminated = [&](std::wstring_view prefix, std::wstring_view suffix)
        {
            if (! input.starts_with(prefix))
                return std::size_t{};
            auto end = std::wstring_view::npos;
            if (lookahead)
            {
                const auto absolute = suffix == L"-->" ? lookahead->comment : suffix == L"?>" ? lookahead->processing : lookahead->cdata;
                if (absolute != std::wstring::npos && absolute >= start + prefix.size())
                    end = absolute - start;
            }
            else
                end = FindHtmlTerminator(start, suffix, prefix.size(), suffix == L"-->" ? 1u : suffix == L"?>" ? 2u : 3u);
            return end == std::wstring_view::npos ? 0u : end + suffix.size();
        };
        if (input.starts_with(L"<!--"))
        {
            const auto length = terminated(L"<!--", L"-->");
            if (input.starts_with(L"<!-->"))
                return 5u;
            if (input.starts_with(L"<!--->"))
                return 6u;
            return length;
        }
        if (input.starts_with(L"<?"))
            return terminated(L"<?", L"?>");
        if (input.starts_with(L"<![CDATA["))
            return terminated(L"<![CDATA[", L"]]>");
        if (profile_ != MarkdownProfile::Gfm029 && input.size() > 2u && input[1] == L'!' && AsciiLetter(input[2]))
        {
            const auto end = lookahead ? (lookahead->angle == std::wstring::npos ? std::wstring_view::npos : lookahead->angle - start)
                                       : FindHtmlTerminator(start, L">", 3u, 0u);
            return end == std::wstring_view::npos ? 0u : end + 1u;
        }
        if (input.size() > 2u && input[1] == L'!' && input[2] >= L'A' && input[2] <= L'Z')
        {
            auto i = 3u;
            while (i < input.size() && input[i] >= L'A' && input[i] <= L'Z')
            {
                tick();
                ++i;
            }
            if (i == input.size() || ! GrammarSpace(input[i]))
                return 0u;
            const auto end = lookahead ? (lookahead->angle == std::wstring::npos ? std::wstring_view::npos : lookahead->angle - start)
                                       : FindHtmlTerminator(start, L">", i, 0u);
            return end == std::wstring_view::npos ? 0u : end + 1u;
        }
        std::size_t i      = 1u;
        const bool closing = i < input.size() && input[i] == L'/';
        if (closing)
            ++i;
        if (i == input.size() || ! AsciiLetter(input[i]))
            return 0u;
        ++i;
        while (i < input.size() && (AsciiLetter(input[i]) || Digit(input[i]) || input[i] == L'-'))
        {
            tick();
            ++i;
        }
        while (i < input.size())
        {
            tick();
            const auto first = i;
            skipSpace(i);
            if (i == input.size())
                return 0u;
            if (input[i] == L'>')
                return i + 1u;
            if (! closing && input[i] == L'/' && i + 1u < input.size() && input[i + 1u] == L'>')
                return i + 2u;
            if (closing || i == first || ! (AsciiLetter(input[i]) || input[i] == L'_' || input[i] == L':'))
                return 0u;
            ++i;
            while (i < input.size() && (AsciiLetter(input[i]) || Digit(input[i]) || std::wstring_view(L"_.:-").find(input[i]) != std::wstring_view::npos))
            {
                tick();
                ++i;
            }
            const auto afterName = i;
            skipSpace(i);
            if (i == input.size() || input[i] != L'=')
            {
                i = afterName;
                continue;
            }
            ++i;
            skipSpace(i);
            if (i == input.size())
                return 0u;
            if (input[i] == L'\'' || input[i] == L'"')
            {
                const auto quote = input[i++];
                while (i < input.size() && input[i] != quote)
                {
                    tick();
                    ++i;
                }
                if (i == input.size())
                    return 0u;
                ++i;
            }
            else
            {
                const auto attributeStart = i;
                while (i < input.size() && ! GrammarSpace(input[i]) && input[i] != L'>')
                {
                    tick();
                    if (std::wstring_view(L"\"'=<>`").find(input[i]) != std::wstring_view::npos)
                        return 0u;
                    ++i;
                }
                if (i == attributeStart)
                    return 0u;
            }
        }
        return 0u;
    }
    bool ExtendedAutolink()
    {
        const auto rest     = std::wstring_view(text_).substr(cursor_, inlineLimit_ - cursor_);
        const bool boundary = autolinkBoundary_;
        const auto starts   = [&](std::wstring_view scheme)
        {
            if (rest.size() < scheme.size())
                return false;
            for (std::size_t i = 0; i < scheme.size(); ++i)
            {
                auto c = rest[i];
                if (c >= L'A' && c <= L'Z')
                    c = static_cast<wchar_t>(c + 32);
                if (c != scheme[i])
                    return false;
            }
            return true;
        };
        std::size_t scheme = 0u;
        if (boundary)
        {
            if (starts(L"https://"))
                scheme = 8u;
            else if (starts(L"http://"))
                scheme = 7u;
            else if (starts(L"ftp://"))
                scheme = 6u;
            else if (starts(L"www."))
                scheme = 4u;
        }
        std::size_t length = 0u;
        bool email         = false;
        if (scheme)
        {
            const auto hostFirst  = cursor_ + (scheme == 4u ? 0u : scheme);
            const auto hostEnd    = std::min(inlineLimit_, autolinkFacts_[hostFirst].hostEnd);
            const auto domainEnd  = std::max(hostFirst, autolinkFacts_[hostEnd].nonDotEnd);
            const auto dot        = autolinkFacts_[domainEnd].previousDot;
            const auto prior      = dot == MarkdownNoNode ? dot : autolinkFacts_[dot].previousDot;
            const auto lastLabels = prior == MarkdownNoNode ? hostFirst : std::max(hostFirst, prior + 1u);
            ++autolinkInspectionUnits_;
            if (domainEnd == hostFirst || dot == MarkdownNoNode || dot < hostFirst || text_[hostFirst] == L'.' ||
                autolinkFacts_[hostFirst].nextDoubleDot < domainEnd - 1u || autolinkFacts_[domainEnd].underscores != autolinkFacts_[lastLabels].underscores)
                return false;
            length = hostEnd - cursor_;
            while (length < rest.size() && ! White(Scalar(rest, length)) && rest[length] != L'<')
                ++length;
            while (length && std::wstring_view(L"?!.,:*_~").find(rest[length - 1u]) != std::wstring_view::npos)
                --length;
            if (length && rest[length - 1u] == L')')
            {
                std::size_t opens = 0u, closes = 0u;
                for (std::size_t i = 0; i < length; ++i)
                {
                    if (rest[i] == L'(')
                        ++opens;
                    else if (rest[i] == L')')
                        ++closes;
                }
                while (length && rest[length - 1u] == L')' && closes > opens)
                {
                    --length;
                    --closes;
                }
            }
            if (length && rest[length - 1u] == L';')
            {
                auto i = length - 1u;
                while (i && (AsciiLetter(rest[i - 1u]) || Digit(rest[i - 1u])))
                    --i;
                if (i && rest[i - 1u] == L'&' && i < length - 1u)
                    length = i - 1u;
            }
        }
        else
        {
            if (! emailBoundary_)
                return false;
            auto end = std::min(inlineLimit_, autolinkFacts_[cursor_].emailEnd);
            end      = std::max(cursor_, autolinkFacts_[end].nonDotEnd);
            if (underscoreOpen_)
                end = std::max(cursor_, autolinkFacts_[end].nonUnderscoreEnd);
            const auto at = autolinkFacts_[cursor_].nextAt;
            ++autolinkInspectionUnits_;
            if (at == MarkdownNoNode || at <= cursor_ || at + 1u >= end || autolinkFacts_[at + 1u].nextAt < end)
                return false;
            // The suffix index already proves the complete local-part alphabet.
            // Validate the domain once per '@', rather than rescanning every
            // failed suffix of a long a@a@... candidate.
            if (! Email(std::wstring_view(text_).substr(at - 1u, end - at + 1u), true))
                return false;
            length = end - cursor_;
            email  = true;
        }
        if (! length)
            return false;
        const auto link = Append(Kind::Link, cursor_, cursor_ + length);
        if (link == MarkdownNoNode)
            return true;
        nodes_[link].destination = email          ? std::wstring(L"mailto:") + std::wstring(rest.substr(0u, length))
                                   : scheme == 4u ? std::wstring(L"http://") + std::wstring(rest.substr(0u, length))
                                                  : std::wstring(rest.substr(0u, length));
        const auto child         = nodes_.size();
        if (blocks_.size() >= MarkdownSyntax::MaximumNodeRecords || Staged() >= MarkdownSyntax::MaximumNodeRecords - blocks_.size())
        {
            capacityExceeded_ = true;
            return true;
        }
        nodes_.emplace_back();
        previous_.push_back(MarkdownNoNode);
        nodes_[child].kind      = Kind::Text;
        nodes_[child].value     = rest.substr(0u, length);
        nodes_[child].source    = Range(cursor_, cursor_ + length);
        nodes_[link].firstChild = child;
        cursor_ += length;
        return true;
    }
    std::size_t NormalizedOffset(std::size_t raw) const noexcept
    {
        return static_cast<std::size_t>(std::lower_bound(offsets_.begin(), offsets_.end(), raw) - offsets_.begin());
    }
    void DelimiterHistory(std::size_t raw, std::optional<MarkdownRange> consumed = std::nullopt)
    {
        // Source-ordered cursor: autolinks retire only delimiter runs they own.
        // Runs outside a URL remain on the ordinary emphasis stack. The small
        // underscore balance permits _mail@example.org_ without accepting an
        // otherwise invalid email domain ending in an unmatched underscore.
        while (autolinkDelimiter_ != MarkdownNoNode && nodes_[delimiters_[autolinkDelimiter_].node].source.last <= raw)
        {
            const auto index     = autolinkDelimiter_;
            const auto delimiter = delimiters_[index];
            const auto range     = nodes_[delimiter.node].source;
            autolinkDelimiter_   = delimiter.next;
            if (consumed && range.first >= consumed->first && range.last <= consumed->last)
            {
                RemoveDelimiter(index);
                continue;
            }
            if (delimiter.marker != L'_')
                continue;
            auto remaining = delimiter.length;
            if (delimiter.close)
            {
                const auto used = std::min(underscoreOpen_, remaining);
                underscoreOpen_ -= used;
                remaining -= used;
            }
            if (delimiter.open && remaining)
            {
                underscoreOpen_ += remaining;
                if (range.last == raw)
                    emailBoundary_ = true;
            }
        }
    }
    void DecodeAutolinkSuffix()
    {
        auto& deferred = autolinkRegion_->deferred;
        if (deferred == MarkdownNoNode)
            return;
        auto& node       = nodes_[deferred];
        const auto first = NormalizedOffset(node.source.first), last = NormalizedOffset(node.source.last);
        node.value = Decode(std::wstring_view(text_).substr(first, last - first));
        autolinkDecodedUnits_ += last - first;
        deferred = MarkdownNoNode;
    }
    void AutolinkSplice(std::size_t link, std::size_t first, std::size_t last, std::size_t& current, std::size_t parent)
    {
        const auto range = nodes_[link].source;
        if (autolinkRegion_->deferred != MarkdownNoNode && nodes_[autolinkRegion_->deferred].source.last <= range.first)
            DecodeAutolinkSuffix();
        while (nodes_[current].source.last <= range.first)
            current = nodes_[current].nextSibling;
        const auto beginNode = current;
        // A deferred node containing this URL is about to become a final prefix
        // or be unlinked. It must not be decoded again at region completion.
        if (autolinkRegion_->deferred == beginNode)
            autolinkRegion_->deferred = MarkdownNoNode;
        auto endNode = current;
        while (nodes_[endNode].source.last < range.last)
            endNode = nodes_[endNode].nextSibling;
        const auto oldFirst = nodes_[beginNode].source.first, oldLast = nodes_[endNode].source.last;
        const auto before = previous_[beginNode], after = nodes_[endNode].nextSibling;
        auto prefix = before;
        if (oldFirst < range.first)
        {
            nodes_[beginNode].value = Decode(std::wstring_view(text_).substr(NormalizedOffset(oldFirst), first - NormalizedOffset(oldFirst)));
            autolinkDecodedUnits_ += first - NormalizedOffset(oldFirst);
            nodes_[beginNode].source.last = range.first;
            prefix                        = beginNode;
        }
        if (prefix != MarkdownNoNode)
            nodes_[prefix].nextSibling = link;
        else if (parent != MarkdownNoNode)
            nodes_[parent].firstChild = link;
        else
            blocks_[blockCursor_].firstInline = link;
        previous_[link] = prefix;
        current         = after;
        if (range.last < oldLast)
        {
            const auto end = NormalizedOffset(oldLast);
            // Defer this suffix until it becomes a final prefix or the region
            // finishes. Decoding the complete remaining suffix after each URL
            // made a paragraph of small links quadratic.
            current = Append(Kind::Text, last, end);
            if (current == MarkdownNoNode)
                return;
            autolinkRegion_->deferred = current;
        }
        nodes_[tail_].nextSibling = after;
        if (after != MarkdownNoNode)
            previous_[after] = tail_;
    }
    void PrepareAutolinkFactsUnit()
    {
        if (! autolinkFactsPhase_)
        {
            autolinkFacts_.assign(text_.size() + 1u, AutolinkFacts{});
            autolinkFactsCursor_ = 0u;
            autolinkFactsPhase_  = 1u;
        }
        else if (autolinkFactsPhase_ == 1u)
        {
            if (autolinkFactsCursor_ == text_.size())
            {
                autolinkFacts_.back().hostEnd = autolinkFacts_.back().emailEnd = text_.size();
                autolinkFactsPhase_                                            = 2u;
                return;
            }
            const auto at         = autolinkFactsCursor_++;
            const auto& prior     = autolinkFacts_[at];
            auto& next            = autolinkFacts_[at + 1u];
            next.previousDot      = text_[at] == L'.' ? at : prior.previousDot;
            next.nonDotEnd        = text_[at] == L'.' ? prior.nonDotEnd : at + 1u;
            next.nonUnderscoreEnd = text_[at] == L'_' ? prior.nonUnderscoreEnd : at + 1u;
            next.underscores      = prior.underscores + (text_[at] == L'_' ? 1u : 0u);
            ++autolinkInspectionUnits_;
        }
        else if (autolinkFactsCursor_)
        {
            const auto at       = --autolinkFactsCursor_;
            auto& facts         = autolinkFacts_[at];
            const auto& next    = autolinkFacts_[at + 1u];
            const auto scalar   = Scalar(text_, IsUtf16TrailSurrogate(text_[at]) && at ? at - 1u : at);
            const bool host     = Contains(MarkdownUnicodeData::kAlphanumeric, scalar) || scalar == L'_' || scalar == L'-' || scalar == L'.';
            const auto c        = text_[at];
            const bool email    = AsciiLetter(c) || Digit(c) || std::wstring_view(L".-_+@").find(c) != std::wstring_view::npos;
            facts.hostEnd       = host ? next.hostEnd : at;
            facts.emailEnd      = email ? next.emailEnd : at;
            facts.nextAt        = c == L'@' ? at : next.nextAt;
            facts.nextDoubleDot = c == L'.' && at + 1u < text_.size() && text_[at + 1u] == L'.' ? at : next.nextDoubleDot;
            ++autolinkInspectionUnits_;
        }
        else
            autolinkFactsPhase_ = 3u;
    }
    std::optional<std::size_t> ResolveAutolinks(AutolinkVisit visit)
    {
        // Brackets/code/HTML already own their contents. Outside them, scan a
        // whole contiguous text region BEFORE emphasis: www.example.org*a*
        // belongs to the URL through its interior '*a', with only the trailing
        // '*' excluded. Splice links while preserving untouched delimiter nodes.
        if (! autolinkRegion_)
            autolinkRegion_.emplace(AutolinkRegion{visit, visit.node, MarkdownNoNode, visit.node});
        auto& region = autolinkRegion_.value();
        if (! region.scanning)
        {
            const auto next = nodes_[region.end].nextSibling;
            if (next != MarkdownNoNode && nodes_[next].kind == Kind::Text)
            {
                region.end = next;
                ++autolinkInspectionUnits_;
                return std::nullopt;
            }
            region.next      = next;
            const auto first = NormalizedOffset(nodes_[visit.node].source.first);
            inlineFirst_ = cursor_ = first;
            inlineLimit_           = NormalizedOffset(nodes_[region.end].source.last);
            autolinkBoundary_      = ! first || White(Scalar(text_, StepToPreviousCodePoint(text_, first))) ||
                                     std::wstring_view(L"*_~(").find(text_[first - 1u]) != std::wstring_view::npos;
            emailBoundary_         = true;
            region.scanning        = true;
            return std::nullopt;
        }
        if (cursor_ < inlineLimit_)
        {
            ++autolinkInspectionUnits_;
            DelimiterHistory(offsets_[cursor_]);
            const auto at = cursor_;
            root_ = tail_ = lastLiteral_ = MarkdownNoNode;
            if (ExtendedAutolink())
            {
                if (capacityExceeded_)
                    return std::nullopt;
                const auto link = root_;
                AutolinkSplice(link, at, cursor_, region.current, visit.parent);
                if (capacityExceeded_)
                    return std::nullopt;
                DelimiterHistory(nodes_[link].source.last, nodes_[link].source);
                autolinkBoundary_ = emailBoundary_ = false;
                return std::nullopt;
            }
            MarkdownLexeme entity;
            std::uint32_t previous = Scalar(text_, cursor_);
            if (text_[cursor_] == L'&' && referenceDecoder_(text_, cursor_, entity))
            {
                previous = entity.valueLength >= 2u && IsUtf16TrailSurrogate(entity.value[entity.valueLength - 1u])
                               ? Scalar(std::wstring_view(entity.value.data(), entity.valueLength), entity.valueLength - 2u)
                               : entity.value[entity.valueLength - 1u];
                cursor_  = entity.source.last;
            }
            else if (text_[cursor_] == L'\\' && cursor_ + 1u < inlineLimit_ && AsciiPunctuation(text_[cursor_ + 1u]))
            {
                previous = text_[cursor_ + 1u];
                cursor_ += 2u;
            }
            else
                cursor_ = StepToNextCodePoint(text_, cursor_);
            autolinkBoundary_ =
                White(previous) || (previous < 128u && std::wstring_view(L"*_~(").find(static_cast<wchar_t>(previous)) != std::wstring_view::npos);
            emailBoundary_ = previous >= 128u || (! AsciiLetter(static_cast<wchar_t>(previous)) && ! Digit(static_cast<wchar_t>(previous)) &&
                                                  std::wstring_view(L".-_+").find(static_cast<wchar_t>(previous)) == std::wstring_view::npos);
            return std::nullopt;
        }
        DecodeAutolinkSuffix();
        const auto next = region.next;
        autolinkRegion_.reset();
        return next;
    }
    void Scan()
    {
        const auto first = cursor_;
        const auto c     = text_[first];
        if (profile_ == MarkdownProfile::RichMarkdown && std::wstring_view(text_).substr(first, 2u) == L"$$")
        {
            cursor_ += 2u;
            Append(Kind::Text, first, cursor_, std::wstring_view(text_).substr(first, 2u));
            return;
        }
        if (profile_ == MarkdownProfile::RichMarkdown && (c == L'$' || (c == L'\\' && first + 1u < text_.size() && text_[first + 1u] == L'(')))
        {
            const bool dollars = c == L'$';
            const auto width   = dollars && std::wstring_view(text_).substr(first, 2u) != L"$$" ? 1u : 2u;
            const bool display = width == 2u && (dollars || text_[first + 1u] == L'[');
            const auto closer  = dollars ? (width == 1u ? L"$" : L"$$") : text_[first + 1u] == L'(' ? L"\\)" : L"\\]";
            const auto content = first + width;
            if (content < text_.size() && (! dollars || display || ! SourceSpace(text_[content])))
            {
                bool endedLine         = false;
                std::size_t* probeWork = nullptr;
#if DXUI_ENABLE_DIAGNOSTICS
                probeWork = &testMathOwnershipProbeWork;
#endif
                const auto limit         = std::min(text_.size(), content + MathMaximumSourceUnits + 1u);
                const auto slot          = dollars ? (display ? 7u : 6u) : (display ? 5u : 4u);
                const auto candidate     = htmlNext_[content + 1u][slot];
                const auto newline       = htmlNext_[content][8];
                const bool endsAtNewline = ! display && newline != std::numeric_limits<std::uint32_t>::max() && newline < limit;
                const bool noCandidate =
                    candidate == std::numeric_limits<std::uint32_t>::max() || candidate >= limit || (endsAtNewline && candidate >= newline);
                // A failed opener below capacity, or before a physical newline,
                // cannot own an opaque fallback. The shared index proves the
                // absence of any eligible closer without rescanning its suffix.
                if (noCandidate && (endsAtNewline || text_.size() - content <= MathMaximumSourceUnits))
                    endedLine = true;
                for (auto end = content; ! endedLine && end < limit; ++end)
                {
                    if (probeWork)
                        ++*probeWork;
                    if (! display && text_[end] == L'\n')
                    {
                        endedLine = true;
                        break;
                    }
                    if (text_[end] == L'`' || text_[end] == L'<')
                    {
                        HtmlLookahead htmlLookahead{std::wstring::npos, std::wstring::npos, std::wstring::npos, std::wstring::npos};
                        if (text_[end] == L'<')
                        {
                            const auto& next  = htmlNext_[end];
                            const auto offset = [](std::uint32_t value) -> std::size_t
                            { return value == std::numeric_limits<std::uint32_t>::max() ? std::wstring::npos : value; };
                            htmlLookahead = {offset(next[0]), offset(next[1]), offset(next[2]), offset(next[3])};
                            if (probeWork)
                                *probeWork += 4u;
                        }
                        std::size_t slashes{};
                        for (auto index = end; index > content && text_[index - 1u] == L'\\'; --index)
                            ++slashes;
                        if (slashes % 2u == 0u && ((text_[end] == L'`' && backtickNext_[end] != MarkdownNoNode) ||
                                                   (text_[end] == L'<' && htmlLookahead.angle != std::wstring::npos &&
                                                    (HtmlEnd(end, &htmlLookahead, probeWork) || AngleAutolinkEnd(end, htmlLookahead.angle, probeWork)))))
                        {
                            endedLine = true; // Let the regular inline scanner own this opaque token.
                            break;
                        }
                    }
                    if (std::wstring_view(text_).substr(end, width) != closer)
                        continue;
                    std::size_t slashes{};
                    for (auto index = end; index > content && text_[index - 1u] == L'\\'; --index)
                        ++slashes;
                    if (slashes % 2u || end == content ||
                        (dollars && ! display && (SourceSpace(text_[end - 1u]) || (end + width < text_.size() && Digit(text_[end + width])))))
                        continue;
                    cursor_ = end + width;
                    Append(Kind::Math, first, cursor_, std::wstring_view(text_).substr(content, end - content));
                    return;
                }
                if (! endedLine && text_.size() - content > MathMaximumSourceUnits)
                {
                    // Conservative capacity fallback: retain the remaining line
                    // (display: leaf) as one opaque source owner. Do not resume
                    // Markdown emphasis/link parsing inside oversized notation.
                    const auto end = display ? text_.size() : text_.find(L'\n', content + MathMaximumSourceUnits + 1u);
                    cursor_        = end == std::wstring::npos ? text_.size() : end;
                    Append(Kind::Math, first, cursor_, std::wstring_view(text_).substr(content, cursor_ - content));
                    return;
                }
            }
        }
        if (c == L'`')
        {
            auto end = first;
            while (end < text_.size() && text_[end] == L'`')
                ++end;
            const auto close = backtickNext_[first];
            if (close != MarkdownNoNode)
            {
                auto value = text_.substr(end, close - end);
                std::replace(value.begin(), value.end(), L'\n', L' ');
                if (value.size() >= 2u && value.front() == L' ' && value.back() == L' ' && value.find_first_not_of(L' ') != std::wstring::npos)
                    value = value.substr(1u, value.size() - 2u);
                cursor_ = close + end - first;
                Append(Kind::Code, first, cursor_, value);
                return;
            }
            cursor_ = end;
            Append(Kind::Text, first, end, std::wstring_view(text_).substr(first, end - first));
            return;
        }
        if (c == L'<' && AngleAutolink())
            return;
        if (c == L'<')
            if (const auto length = HtmlEnd(cursor_))
            {
                cursor_ += length;
                const auto node = Append(Kind::Html, first, cursor_, std::wstring_view(text_).substr(first, length));
                if (node == MarkdownNoNode)
                    return;
                FilterHtml(node);
                return;
            }
        if (c == L'\\' && first + 1u < text_.size())
        {
            if (AsciiPunctuation(text_[first + 1u]))
            {
                cursor_ += 2u;
                Append(Kind::Text, first, cursor_, std::wstring_view(text_).substr(first + 1u, 1u));
                return;
            }
            if (text_[first + 1u] == L'\n')
            {
                cursor_ += 2u;
                Append(Kind::HardBreak, first, cursor_);
                return;
            }
        }
        if (c == L'&')
        {
            MarkdownLexeme entity;
            if (referenceDecoder_(text_, first, entity))
            {
                cursor_ = entity.source.last;
                Append(Kind::Text, first, cursor_, std::wstring_view(entity.value.data(), entity.valueLength));
                return;
            }
        }
        if (c == L'\n')
        {
            auto start = first;
            while (start && (text_[start - 1u] == L' ' || text_[start - 1u] == L'\t'))
                --start;
            auto spaces = first;
            while (spaces && text_[spaces - 1u] == L' ')
                --spaces;
            if (tail_ != MarkdownNoNode && nodes_[tail_].kind == Kind::Text && nodes_[tail_].source.last > offsets_[start])
            {
                auto& node      = nodes_[tail_];
                const auto trim = node.source.last - std::max(node.source.first, offsets_[start]);
                node.value.resize(node.value.size() - trim);
                node.source.last -= trim;
                if (node.value.empty())
                    Remove(tail_);
            }
            ++cursor_;
            Append(first - spaces >= 2u ? Kind::HardBreak : Kind::SoftBreak, start, cursor_);
            return;
        }
        const bool wikiImage = c == L'!' && first + 2u < text_.size() && text_[first + 1u] == L'[' && text_[first + 2u] == L'[';
        const bool wikiLink  = c == L'[' && first + 1u < text_.size() && text_[first + 1u] == L'[';
        if ((wikiImage || wikiLink) && HasMarkdownExtension(extensions_, MarkdownExtensions::WikiLinks))
        {
            const auto body = first + (wikiImage ? 3u : 2u);
            if (wikiClose_ != MarkdownNoNode && wikiClose_ < body)
                wikiClose_ = MarkdownNoNode;
            const auto limit = (std::min)(text_.size(), body + (std::min)(std::size_t{4098u}, text_.size() - body));
            if (wikiClose_ == MarkdownNoNode && wikiScanned_ < limit)
            {
                const auto start = (std::max)(body, wikiScanned_ ? wikiScanned_ - 1u : 0u);
                auto found       = MarkdownNoNode;
                for (auto at = start; at + 1u < limit; ++at)
                {
                    ++wikiInspectionUnits_;
                    if (text_[at] == L']' && text_[at + 1u] == L']')
                    {
                        found = at;
                        break;
                    }
                }
                if (found != MarkdownNoNode)
                {
                    wikiClose_   = found;
                    wikiScanned_ = wikiClose_ + 2u;
                }
                else
                    wikiScanned_ = limit;
            }
            if (wikiClose_ != MarkdownNoNode && wikiClose_ >= body && wikiClose_ - body <= 4096u)
            {
                auto separator = wikiClose_;
                bool valid     = body < wikiClose_;
                for (auto at = body; valid && at < wikiClose_; ++at)
                {
                    ++wikiInspectionUnits_;
                    const auto value = text_[at];
                    if (value == L'[' || value == L']' || value == L'\\' || value == L'`' || value == L'<' || value < 0x20u || value == 0x7fu)
                        valid = false;
                    else if (value == L'|')
                    {
                        if (separator != wikiClose_)
                            valid = false;
                        else
                            separator = at;
                    }
                }
                const auto labelFirst = separator == wikiClose_ ? body : separator + 1u;
                valid                 = valid && separator > body && labelFirst < wikiClose_ && separator - body <= 2048u && wikiClose_ - labelFirst <= 2048u;
                if (valid && sourceRegion_ && sourceRegion_->kind == MarkdownSourceRegionKind::Inline)
                {
                    const auto envelope = Range(first, wikiClose_ + 2u);
                    valid               = envelope.last <= sourceRegion_->source.first || envelope.first >= sourceRegion_->source.last;
                }
                if (valid)
                {
                    const auto owner = Append(wikiImage ? Kind::Image : Kind::Link, first, wikiClose_ + 2u, {}, false);
                    if (owner == MarkdownNoNode)
                        return;
                    nodes_[owner].wiki = true;
                    nodes_[owner].destination.assign(text_.data() + body, separator - body);
                    const auto child = Append(Kind::Text, labelFirst, wikiClose_, std::wstring_view(text_).substr(labelFirst, wikiClose_ - labelFirst), false);
                    if (child == MarkdownNoNode)
                        return;
                    Remove(child);
                    previous_[child]         = MarkdownNoNode;
                    nodes_[owner].firstChild = child;
                    cursor_                  = wikiClose_ + 2u;
                    if (! wikiImage)
                        for (auto& earlier : brackets_)
                            if (! earlier.image)
                                earlier.active = false;
                    return;
                }
            }
        }
        if (c == L'[' || (c == L'!' && first + 1u < text_.size() && text_[first + 1u] == L'['))
        {
            const bool image = c == L'!';
            cursor_ += image ? 2u : 1u;
            const auto node = Append(Kind::Text, first, cursor_, std::wstring_view(text_).substr(first, cursor_ - first), false);
            if (node == MarkdownNoNode)
                return;
            brackets_.push_back({node, first, delimiterTail_, image});
            return;
        }
        if (c == L']' && CloseBracket())
            return;
        if (c == L'*' || c == L'_' ||
            (c == L'~' &&
             (HasMarkdownExtension(extensions_, MarkdownExtensions::Strikethrough) || HasMarkdownExtension(extensions_, MarkdownExtensions::Subscript))) ||
            (c == L'^' && HasMarkdownExtension(extensions_, MarkdownExtensions::Superscript)) ||
            (c == L'=' && HasMarkdownExtension(extensions_, MarkdownExtensions::Highlight)) ||
            (c == L'+' && HasMarkdownExtension(extensions_, MarkdownExtensions::Inserted)))
        {
            while (cursor_ < text_.size() && text_[cursor_] == c)
                ++cursor_;
            const auto length = cursor_ - first;
            const auto node   = Append(Kind::Text, first, cursor_, std::wstring_view(text_).substr(first, length), false);
            if (node == MarkdownNoNode)
                return;
            if ((c == L'~' && ! ((length == 2u && HasMarkdownExtension(extensions_, MarkdownExtensions::Strikethrough)) ||
                                 (length == 1u && HasMarkdownExtension(extensions_, MarkdownExtensions::Subscript)))) ||
                (c == L'^' && length != 1u) || ((c == L'=' || c == L'+') && length != 2u))
                return;
            const auto before = first ? Scalar(text_, StepToPreviousCodePoint(text_, first)) : 0u;
            const auto after  = cursor_ < text_.size() ? Scalar(text_, cursor_) : 0u;
            const bool left   = ! White(after) && (! Punctuation(after) || White(before) || Punctuation(before));
            const bool right  = ! White(before) && (! Punctuation(before) || White(after) || Punctuation(after));
            const bool open   = c == L'_' ? left && (! right || Punctuation(before)) : left;
            const bool close  = c == L'_' ? right && (! left || Punctuation(after)) : right;
            const auto index  = delimiters_.size();
            delimiters_.push_back({node, length, delimiterTail_, MarkdownNoNode, c, open, close, length});
            if (delimiterTail_ != MarkdownNoNode)
                delimiters_[delimiterTail_].next = index;
            else
                delimiterHead_ = index;
            delimiterTail_ = index;
            return;
        }
        cursor_ = StepToNextCodePoint(text_, first);
        Append(Kind::Text, first, cursor_, std::wstring_view(text_).substr(first, cursor_ - first));
    }

    bool ResolveFootnoteStep()
    {
        if (! footnoteReferencesFinal_)
        {
            if (footnoteReferenceCursor_ < footnoteReferences_.size())
            {
                auto reference       = footnoteReferences_[footnoteReferenceCursor_++];
                reference.inlineNode = previous_[reference.inlineNode];
                if (reference.inlineNode != MarkdownNoNode)
                    footnoteReferences_[footnoteReferenceCount_++] = reference;
                return false;
            }
            footnoteReferences_.resize(footnoteReferenceCount_);
            std::sort(footnoteReferences_.begin(), footnoteReferences_.end(), [](const auto& a, const auto& b) { return a.inlineNode < b.inlineNode; });
            footnoteReferencesFinal_ = true;
            return false;
        }
        if (footnotes_.empty())
            return true;
        if (! footnoteWalkStarted_)
        {
            footnoteWalkStarted_ = true;
            footnoteWalk_.push_back({0u, false, false, false});
            return false;
        }
        if (! footnoteWalk_.empty())
        {
            const auto visit = footnoteWalk_.back();
            footnoteWalk_.pop_back();
            if (visit.inlineNode)
            {
                auto& node = nodes_[visit.node];
                if (node.nextSibling != MarkdownNoNode)
                    footnoteWalk_.push_back({node.nextSibling, true});
                if (node.kind == Kind::FootnoteReference)
                {
                    const auto reference =
                        std::lower_bound(footnoteReferences_.begin(), footnoteReferences_.end(), visit.node, [](const auto& binding, auto wanted) {
                        return binding.inlineNode < wanted;
                    });
                    if (reference == footnoteReferences_.end() || reference->inlineNode != visit.node)
                        DxUi::Failure::FailContract(E_UNEXPECTED);
                    if (reference->footnote != MarkdownNoNode)
                    {
                        auto& note = footnotes_[reference->footnote];
                        if (! note.ordinal)
                        {
                            note.ordinal = ++footnoteOrdinal_;
                            reachableDefinitions_.push_back(note.definition);
                        }
                        note.references.push_back(visit.node);
                        reference->occurrence = note.references.size();
                    }
                }
                if (node.firstChild != MarkdownNoNode)
                    footnoteWalk_.push_back({node.firstChild, true});
            }
            else
            {
                const auto& block = blocks_[visit.node];
                if (visit.followSibling && block.nextSibling != MarkdownNoNode)
                    footnoteWalk_.push_back({block.nextSibling});
                // Main content never gets numbered by a definition's original
                // source position. Only a newly reachable primary body enters
                // the queue, once, so chains and cycles have a finite traversal.
                if (block.block.kind == MarkdownBlockKind::FootnoteDefinition && ! visit.definitionRoot)
                    return false;
                if (block.firstChild != MarkdownNoNode)
                    footnoteWalk_.push_back({block.firstChild});
                if (block.firstInline != MarkdownNoNode)
                    footnoteWalk_.push_back({block.firstInline, true});
            }
            return false;
        }
        if (footnoteQueueHead_ < reachableDefinitions_.size())
        {
            footnoteWalk_.push_back({reachableDefinitions_[footnoteQueueHead_++], false, true, false});
            return false;
        }
        return true;
    }

public:
    bool CapacityExceeded() const noexcept
    {
        return capacityExceeded_;
    }
    MarkdownInlines(std::wstring_view source,
                    std::wstring_view rawSource,
                    std::optional<MarkdownSourceRegion> sourceRegion,
                    MarkdownProfile profile,
                    MarkdownExtensions extensions,
                    std::vector<Detail::MarkdownNodeData>& blocks,
                    std::vector<Detail::MarkdownInlineData>& inlines,
                    std::vector<Detail::MarkdownFootnoteData>& footnotes,
                    std::vector<MarkdownFootnoteReference>& footnoteReferences,
                    std::vector<MarkdownDiagnostic>& diagnostics,
                    ReferenceDecoder decoder)
        : source_(source),
          rawSource_(rawSource),
          sourceRegion_(sourceRegion),
          profile_(profile),
          extensions_(extensions),
          blocks_(blocks),
          nodes_(inlines),
          footnotes_(footnotes),
          footnoteReferences_(footnoteReferences),
          diagnostics_(diagnostics),
          referenceDecoder_(decoder),
          references_(0u),
          delimiters_(0u),
          brackets_(0u),
          autolinkWalk_(0u),
          autolinkFacts_(0u),
          footnoteWalk_(0u),
          reachableDefinitions_(0u),
          previous_(0u),
          offsets_(0u),
          backtickNext_(0u),
          htmlNext_(0u),
          text_(0u, L' '),
          effectiveReferences_(0u),
          leafStaging_(0u),
          copyStack_(0u)
    {
    }
    // W7.2: the previous parse this one may copy unchanged leaves from. Call before the first Step.
    void EnableReuse(const MarkdownInlineReuse& reuse) noexcept
    {
        reuse_ = reuse;
    }
    // Carried to the next parse with the publication (swapped out; the parser holds no further use for them).
    void TakeReuseState(std::vector<MarkdownReferenceValue>& references, std::vector<std::uint32_t>& leafStaging) noexcept
    {
        references.swap(effectiveReferences_);
        leafStaging.swap(leafStaging_);
    }
    [[nodiscard]] std::size_t AutolinkInspectionUnits() const noexcept
    {
        return autolinkInspectionUnits_;
    }
    [[nodiscard]] std::size_t AutolinkDecodedUnits() const noexcept
    {
        return autolinkDecodedUnits_;
    }
    [[nodiscard]] std::size_t WikiInspectionUnits() const noexcept
    {
        return wikiInspectionUnits_;
    }
    bool Step()
    {
        if (! referencesComplete_)
        {
            if (referenceCursor_ < blocks_.size())
                CollectReference();
            else if (! referencesSorted_)
            {
                std::sort(references_.begin(), references_.end(), [](const auto& a, const auto& b) {
                    return a.label != b.label ? a.label < b.label : a.source < b.source;
                });
                std::sort(footnotes_.begin(),
                          footnotes_.end(),
                          [&](const auto& a, const auto& b)
                {
                    if (a.label != b.label)
                        return a.label < b.label;
                    const auto first = blocks_[a.definition].block.source.first, second = blocks_[b.definition].block.source.first;
                    return first != second ? first < second : a.definition < b.definition;
                });
                referencesSorted_ = true;
            }
            else if (footnoteUniqueCursor_ < footnotes_.size())
            {
                const auto index = footnoteUniqueCursor_++;
                const auto& note = footnotes_[index];
                if (footnoteUniqueCount_ && footnotes_[footnoteUniqueCount_ - 1u].label == note.label)
                    diagnostics_.push_back({MarkdownDiagnosticCode::DuplicateFootnoteDefinition, blocks_[note.definition].label, note.definition});
                else
                {
                    if (index != footnoteUniqueCount_)
                        footnotes_[footnoteUniqueCount_] = note;
                    ++footnoteUniqueCount_;
                }
            }
            else
            {
                footnotes_.resize(footnoteUniqueCount_);
                DecideReuse();
                referencesComplete_ = true;
            }
            return false;
        }
        if (leafActive_)
        {
            if (autolinksActive_)
            {
                if (autolinkFactsPhase_ < 3u)
                {
                    PrepareAutolinkFactsUnit();
                    return false;
                }
                if (autolinkRegion_ || ! autolinkWalk_.empty())
                {
                    const auto visit = autolinkRegion_ ? autolinkRegion_->visit : autolinkWalk_.back();
                    if (! autolinkRegion_)
                        autolinkWalk_.pop_back();
                    auto next        = nodes_[visit.node].nextSibling;
                    const auto child = nodes_[visit.node].firstChild;
                    const auto kind  = nodes_[visit.node].kind;
                    if (kind == Kind::Text)
                    {
                        const auto resolved = ResolveAutolinks(visit);
                        if (! resolved)
                            return false;
                        next = resolved.value();
                    }
                    if (next != MarkdownNoNode)
                        autolinkWalk_.push_back({next, visit.parent});
                    if (child != MarkdownNoNode && (kind == Kind::Emphasis || kind == Kind::Strong || kind == Kind::Strikethrough || kind == Kind::Highlight ||
                                                    kind == Kind::Superscript || kind == Kind::Subscript || kind == Kind::Inserted))
                        autolinkWalk_.push_back({child, visit.node});
                }
                else
                {
                    root_ = blocks_[blockCursor_].firstInline;
                    tail_ = root_;
                    if (tail_ != MarkdownNoNode)
                        while (nodes_[tail_].nextSibling != MarkdownNoNode)
                            tail_ = nodes_[tail_].nextSibling;
                    Emphasis(MarkdownNoNode);
                    blocks_[blockCursor_].firstInline = root_;
                    FinishLeafStaging(Staged() - leafStart_);
                    ++blockCursor_;
                    leafActive_ = autolinksActive_ = false;
                }
            }
            else if (! sourceRegionEmitted_ && sourceRegion_ && sourceRegion_->kind == MarkdownSourceRegionKind::Inline &&
                     offsets_[cursor_] == sourceRegion_->source.first && sourceRegion_->source.last <= offsets_.back())
            {
                const auto first = cursor_;
                cursor_          = static_cast<std::size_t>(
                    std::lower_bound(offsets_.begin() + static_cast<std::ptrdiff_t>(cursor_), offsets_.end(), sourceRegion_->source.last) - offsets_.begin());
                // A zero-width source owner has a synthetic U+FFFC boundary in
                // this private scan buffer. Consume that sentinel here; if it
                // is scanned again as text it aliases the next real source
                // unit and can detach or corrupt the empty editable owner.
                if (sourceRegion_->source.first == sourceRegion_->source.last && cursor_ == first && cursor_ < text_.size() && text_[cursor_] == L'\ufffc')
                    ++cursor_;
                const auto index = Append(Kind::SourceEditor,
                                          first,
                                          cursor_,
                                          rawSource_.substr(sourceRegion_->source.first, sourceRegion_->source.last - sourceRegion_->source.first));
                if (index == MarkdownNoNode)
                    return false;
                nodes_[index].source = sourceRegion_->source;
                sourceRegionEmitted_ = true;
            }
            else if (cursor_ < text_.size())
                Scan();
            else
            {
                blocks_[blockCursor_].firstInline = root_;
                if (HasMarkdownExtension(extensions_, MarkdownExtensions::Autolinks))
                {
                    autolinksActive_    = true;
                    autolinkFactsPhase_ = 0u;
                    autolinkRegion_.reset();
                    autolinkWalk_.clear();
                    autolinkDelimiter_ = delimiterHead_;
                    underscoreOpen_    = 0u;
                    if (root_ != MarkdownNoNode)
                        autolinkWalk_.push_back({root_, MarkdownNoNode});
                }
                else
                {
                    Emphasis(MarkdownNoNode);
                    blocks_[blockCursor_].firstInline = root_;
                    FinishLeafStaging(Staged() - leafStart_);
                    ++blockCursor_;
                    leafActive_ = false;
                }
            }
            return false;
        }
        if (blockCursor_ == blocks_.size())
        {
            if (! compactComplete_)
            {
                compactComplete_ = Compact();
                return false;
            }
            return ResolveFootnoteStep();
        }
        const auto kind = blocks_[blockCursor_].block.kind;
        if (kind == MarkdownBlockKind::HtmlBlock || kind == MarkdownBlockKind::Paragraph || kind == MarkdownBlockKind::AtxHeading ||
            kind == MarkdownBlockKind::SetextHeading || kind == MarkdownBlockKind::TableCell)
            if (const auto old = ImportedOldBlock(); old != MarkdownNoNode && CopyLeaf(old))
                return false;
        if (kind == MarkdownBlockKind::HtmlBlock)
        {
            OpaqueHtmlBlock();
            return false;
        }
        if (kind == MarkdownBlockKind::Paragraph || kind == MarkdownBlockKind::AtxHeading || kind == MarkdownBlockKind::SetextHeading ||
            kind == MarkdownBlockKind::TableCell)
            StartLeaf();
        else
            ++blockCursor_;
        return false;
    }
};
#pragma warning(pop)
} // namespace DxUi::RichText::Detail
