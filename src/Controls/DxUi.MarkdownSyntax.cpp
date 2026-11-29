#include "DxUi.MarkdownBlocks.h"
#include "DxUi.MarkdownCharacterReference.h"
#include "DxUi.MarkdownEntityData.h"
#include "DxUi.MarkdownInlines.h"
#include "DxUi.MarkdownMetadata.h"
#include "DxUi.MarkdownSourceCorrelation.h"
#include "DxUi.TextElements.h"
#include "DxUi.TextWindow.h"
#include "Support/WorkCounters.h"
#include <DxUi/Failure.h>
#include <DxUi/MarkdownSyntax.h>
#include <atomic>
#include <iterator>
#include <stdexcept>

namespace DxUi::RichText
{
namespace
{
std::atomic<std::uint64_t> nextDocumentIdentity{1u};
bool Punctuation(wchar_t value) noexcept
{
    return (value >= L'!' && value <= L'/') || (value >= L':' && value <= L'@') || (value >= L'[' && value <= L'`') || (value >= L'{' && value <= L'~');
}
bool TryResolveExtensions(MarkdownProfile profile, std::optional<MarkdownExtensions> extensions, MarkdownExtensions& result) noexcept
{
    if (profile != MarkdownProfile::CommonMark0312 && profile != MarkdownProfile::Gfm029 && profile != MarkdownProfile::RichMarkdown)
        return false;
    result = extensions.value_or(profile == MarkdownProfile::CommonMark0312 ? MarkdownExtensions::None
                                 : profile == MarkdownProfile::RichMarkdown ? MarkdownExtensions::RichAll
                                                                            : MarkdownExtensions::All);
    return ! (static_cast<unsigned>(result) &
              ~static_cast<unsigned>(profile == MarkdownProfile::RichMarkdown ? MarkdownExtensions::RichOptionalMask : MarkdownExtensions::All)) &&
           (profile != MarkdownProfile::CommonMark0312 || result == MarkdownExtensions::None);
}
void RequireSuccess(MarkdownResult result)
{
    if (result != MarkdownResult::Success)
        Failure::FailContract(E_INVALIDARG);
}
MarkdownResult ValidateSource(std::wstring_view text) noexcept
{
    if (text.size() > Document::MaximumUnits)
        return MarkdownResult::CapacityExceeded;
    // NUL is a valid source scalar here. Its lexical replacement does not edit
    // the original. The existing editor Document admission remains separate.
    return IsValidSourceUtf16(text) ? MarkdownResult::Success : MarkdownResult::InvalidSource;
}
void AppendScalar(MarkdownLexeme& token, std::uint32_t scalar) noexcept
{
    if (! scalar || scalar > 0x10ffffu || (scalar >= 0xd800u && scalar <= 0xdfffu))
        scalar = 0xfffdu;
    if (scalar < 0x10000u)
        token.value[token.valueLength++] = static_cast<wchar_t>(scalar);
    else
    {
        scalar -= 0x10000u;
        token.value[token.valueLength++] = static_cast<wchar_t>(0xd800u + (scalar >> 10u));
        token.value[token.valueLength++] = static_cast<wchar_t>(0xdc00u + (scalar & 1023u));
    }
}
bool CharacterReference(std::wstring_view source, std::size_t first, MarkdownLexeme& token) noexcept
{
    auto cursor = first + 1u;
    if (cursor == source.size())
        return false;
    if (source[cursor] == L'#')
    {
        ++cursor;
        unsigned base = 10u, maximumDigits = 7u;
        if (cursor < source.size() && (source[cursor] == L'x' || source[cursor] == L'X'))
        {
            ++cursor;
            base          = 16u;
            maximumDigits = 6u;
        }
        std::uint32_t scalar = 0u;
        unsigned digits      = 0u;
        while (cursor < source.size() && digits < maximumDigits)
        {
            const auto character = source[cursor];
            unsigned digit       = 16u;
            if (character >= L'0' && character <= L'9')
                digit = static_cast<unsigned>(character - L'0');
            else if (character >= L'a' && character <= L'f')
                digit = 10u + static_cast<unsigned>(character - L'a');
            else if (character >= L'A' && character <= L'F')
                digit = 10u + static_cast<unsigned>(character - L'A');
            if (digit >= base)
                break;
            scalar = scalar * base + digit;
            ++cursor;
            ++digits;
        }
        if (! digits || cursor == source.size() || source[cursor] != L';')
            return false;
        token = {MarkdownLexemeKind::CharacterReference, {first, cursor + 1u}};
        AppendScalar(token, scalar);
        return true;
    }
    // Longest authoritative spelling is 33 UTF-16/ASCII units including & and ;.
    // No suffix rescans of arbitrary document length, even for hostile '&aaaa'.
    while (cursor < source.size() && cursor - first < 33u)
    {
        const auto character = source[cursor++];
        if (character == L';')
        {
            const auto name   = source.substr(first, cursor - first);
            const auto* entry = std::lower_bound(std::begin(MarkdownEntityData::kEntities),
                                                 std::end(MarkdownEntityData::kEntities),
                                                 name,
                                                 [](const auto& candidate, std::wstring_view wanted) { return candidate.name < wanted; });
            if (entry == std::end(MarkdownEntityData::kEntities) || entry->name != name)
                return false;
            token = {MarkdownLexemeKind::CharacterReference, {first, cursor}};
            AppendScalar(token, entry->first);
            if (entry->second)
                AppendScalar(token, entry->second);
            return true;
        }
        if (! ((character >= L'a' && character <= L'z') || (character >= L'A' && character <= L'Z') || (character >= L'0' && character <= L'9')))
            break;
    }
    return false;
}

// Incremental parse reuse (plan item W7.2). What a publication carries for its parser's next parse travels in the
// deleter of the publication's own shared_ptr control block, so the public type keeps its layout: the effective link
// reference definitions, the inline staging of each leaf, the physical line count and the fresh top-level starts. A
// publication without it (an adopted parse) is never a reuse source.
struct ReuseState
{
    ReuseState() : references(0u), leafStaging(0u), freshRoots(0u)
    {
    }
    std::vector<Detail::MarkdownReferenceValue> references;
    std::vector<std::uint32_t> leafStaging;
    // Sorted source starts of the top-level blocks whose first line the block recognizer began with no document-level
    // leaf or table row open (containers that line closed do not matter). Only these can be imported: a block born from a paragraph's tail (a table header, the
    // leftover of reference-definition extraction) or from a container's leftover depended on what was open before it.
    std::vector<std::size_t> freshRoots;
    std::size_t physicalLines{};
};
struct SyntaxDeleter
{
    std::shared_ptr<ReuseState> state;
    void operator()(MarkdownSyntax* syntax) const noexcept
    {
        delete syntax;
    }
};
const ReuseState* ReuseOf(const std::shared_ptr<const MarkdownSyntax>& syntax) noexcept
{
    const auto* deleter = syntax ? std::get_deleter<SyntaxDeleter>(syntax) : nullptr;
    return deleter ? deleter->state.get() : nullptr;
}
// Line breaks counted at their last unit (LF, or CR not followed by LF) in [first, last): with the unit before a window
// included, the counts of an unchanged prefix and suffix are equal in both revisions.
std::size_t LineBreaks(std::wstring_view text, std::size_t first, std::size_t last) noexcept
{
    std::size_t count{};
    for (auto at = first; at < last; ++at)
        if (text[at] == L'\n' || (text[at] == L'\r' && (at + 1u == text.size() || text[at + 1u] != L'\n')))
            ++count;
    return count;
}
// The new revision's flat source from the previous publication's source and the tracked edit window: only the window
// is read out of the piece tree. False when the metadata does not fit the previous source.
bool ComposeSource(const SourceSnapshot& source,
                   const std::shared_ptr<const MarkdownSyntax>& published,
                   const std::optional<SourceChangeRange>& change,
                   std::wstring& result)
{
    if (! published || ! change || change->kind != SourceChangeKind::TrackedEdits)
        return false;
    const auto previous = published->Source();
    const auto length   = source.Length();
    if (change->begin > change->previousEnd || change->previousEnd > previous.size() || change->begin > change->currentEnd || change->currentEnd > length ||
        previous.size() - change->previousEnd != length - change->currentEnd)
        return false;
    std::wstring window(0u, L' ');
    if (source.TrySlice(change->begin, change->currentEnd, window) != SourceResult::Success)
        return false;
    result.reserve(length);
    const Detail::TextWindow text(previous); // Reads one stored piece in place; assembles only across pieces.
    result.append(text.substr(0u, change->begin));
    result.append(window);
    result.append(text.substr(change->previousEnd));
    ::DxUi::Detail::Work().rich.markdownSourceUnitsMaterialized += window.size();
    return true;
}

} // namespace

bool Detail::DecodeMarkdownCharacterReference(std::wstring_view input, std::size_t first, MarkdownLexeme& token) noexcept
{
    return CharacterReference(input, first, token);
}

MarkdownSyntax::MarkdownSyntax(
    std::wstring_view source, std::uint64_t revision, MarkdownProfile profile, MarkdownExtensions extensions, std::optional<MarkdownSourceRegion> sourceRegion)
    : source_(source),
      revision_(revision),
      profile_(profile),
      extensions_(extensions),
      blocks_(0u),
      lexemes_(0u),
      nodes_(0u),
      emptyLines_(0u),
      inlines_(0u),
      diagnostics_(0u),
      footnotes_(0u),
      footnoteReferences_(0u),
      sourceRegionRequest_(sourceRegion)
{
}
MarkdownSyntax::MarkdownSyntax(std::shared_ptr<const MarkdownSyntax> parsedDataOwner,
                               std::uint64_t revision,
                               MarkdownProfile profile,
                               MarkdownExtensions extensions,
                               std::uint64_t documentIdentity)
    : source_(0u, L'\0'),
      revision_(revision),
      profile_(profile),
      extensions_(extensions),
      blocks_(0u),
      lexemes_(0u),
      nodes_(0u),
      emptyLines_(0u),
      inlines_(0u),
      diagnostics_(0u),
      footnotes_(0u),
      footnoteReferences_(0u),
      documentIdentity_(documentIdentity),
      sourceRegionRequest_(std::nullopt),
      parsedDataOwner_(std::move(parsedDataOwner))
{
}
const MarkdownSyntax& MarkdownSyntax::ParsedData() const noexcept
{
    return parsedDataOwner_ ? *parsedDataOwner_ : *this;
}
namespace
{
// Readers of the revision-6 records over the parse's own vectors (plan item W7.1, commit 3): each record is built from its
// stored twin when read. Block-shared storage replaces these readers without changing the records.
MarkdownNode ReadNode(const void* owner, std::size_t index, std::size_t&) noexcept
{
    const auto& data = static_cast<const Detail::MarkdownNodeData*>(owner)[index];
    MarkdownNode node;
    node.block           = data.block;
    node.identity        = data.identity;
    node.parent          = data.parent;
    node.firstChild      = data.firstChild;
    node.nextSibling     = data.nextSibling;
    node.lines           = RecordSequence<MarkdownContentLine>(data.lines.data(), data.lines.size(), &Detail::ContiguousReader<MarkdownContentLine>);
    node.label           = data.label;
    node.destination     = data.destination;
    node.title           = data.title;
    node.listStart       = data.listStart;
    node.contentIndent   = data.contentIndent;
    node.htmlType        = data.htmlType;
    node.listMarker      = data.listMarker;
    node.tight           = data.tight;
    node.firstInline     = data.firstInline;
    node.alignment       = data.alignment;
    node.task            = data.task;
    node.tableHeader     = data.tableHeader;
    node.frontMatterKind = data.frontMatterKind;
    return node;
}
MarkdownInline ReadInline(const void* owner, std::size_t index, std::size_t&) noexcept
{
    const auto& data = static_cast<const Detail::MarkdownInlineData*>(owner)[index];
    MarkdownInline item;
    item.kind        = data.kind;
    item.source      = data.source;
    item.firstChild  = data.firstChild;
    item.nextSibling = data.nextSibling;
    item.value       = data.value;
    item.destination = data.destination;
    item.title       = data.title;
    item.filteredHtmlOpeners =
        RecordSequence<std::size_t>(data.filteredHtmlOpeners.data(), data.filteredHtmlOpeners.size(), &Detail::ContiguousReader<std::size_t>);
    item.wiki = data.wiki;
    return item;
}
MarkdownFootnote ReadFootnote(const void* owner, std::size_t index, std::size_t&) noexcept
{
    const auto& data = static_cast<const Detail::MarkdownFootnoteData*>(owner)[index];
    MarkdownFootnote footnote;
    footnote.label      = data.label;
    footnote.definition = data.definition;
    footnote.ordinal    = data.ordinal;
    footnote.references = RecordSequence<std::size_t>(data.references.data(), data.references.size(), &Detail::ContiguousReader<std::size_t>);
    return footnote;
}
constexpr Detail::RecordReader<MarkdownNode> kNodeReader{&ReadNode};
constexpr Detail::RecordReader<MarkdownInline> kInlineReader{&ReadInline};
constexpr Detail::RecordReader<MarkdownFootnote> kFootnoteReader{&ReadFootnote};
template <class T> RecordSequence<T> Contiguous(const std::vector<T>& values) noexcept
{
    return RecordSequence<T>(values.data(), values.size(), &Detail::ContiguousReader<T>);
}
} // namespace
TextSequence MarkdownSyntax::Source() const noexcept
{
    const auto& source = ParsedData().source_;
    return TextSequence(source.data(), source.size(), &Detail::ContiguousTextReader);
}
std::optional<MarkdownSourceRegion> MarkdownSyntax::SourceRegion() const noexcept
{
    if (! sourceRegionRequest_)
        return std::nullopt;
    if (sourceRegionRequest_->kind == MarkdownSourceRegionKind::Inline)
        return sourceRegionRequest_;
    if (sourceRegionNode_ == MarkdownNoNode)
        return std::nullopt;
    return MarkdownSourceRegion{nodes_[sourceRegionNode_].block.source, sourceRegionRequest_->session};
}
std::size_t MarkdownSyntax::SourceRegionNode() const noexcept
{
    return sourceRegionNode_;
}
std::uint64_t MarkdownSyntax::Revision() const noexcept
{
    return revision_;
}
MarkdownProfile MarkdownSyntax::Profile() const noexcept
{
    return profile_;
}
MarkdownExtensions MarkdownSyntax::Extensions() const noexcept
{
    return extensions_;
}
RecordSequence<MarkdownBlock> MarkdownSyntax::Blocks() const noexcept
{
    return Contiguous(ParsedData().blocks_);
}
RecordSequence<MarkdownNode> MarkdownSyntax::Nodes() const noexcept
{
    const auto& nodes = ParsedData().nodes_;
    return RecordSequence<MarkdownNode>(nodes.data(), nodes.size(), &kNodeReader);
}
RecordSequence<MarkdownEmptyLine> MarkdownSyntax::EmptyLines() const noexcept
{
    return Contiguous(ParsedData().emptyLines_);
}
std::uint64_t MarkdownSyntax::DocumentIdentity() const noexcept
{
    return documentIdentity_;
}
MarkdownBlockStatistics MarkdownSyntax::BlockStatistics() const noexcept
{
    return ParsedData().blockStatistics_;
}
MarkdownInlineStatistics MarkdownSyntax::InlineStatistics() const noexcept
{
    return ParsedData().inlineStatistics_;
}
RecordSequence<MarkdownLexeme> MarkdownSyntax::Lexemes() const noexcept
{
    return Contiguous(ParsedData().lexemes_);
}
RecordSequence<MarkdownInline> MarkdownSyntax::Inlines() const noexcept
{
    const auto& inlines = ParsedData().inlines_;
    return RecordSequence<MarkdownInline>(inlines.data(), inlines.size(), &kInlineReader);
}
RecordSequence<MarkdownDiagnostic> MarkdownSyntax::Diagnostics() const noexcept
{
    return Contiguous(ParsedData().diagnostics_);
}
RecordSequence<MarkdownFootnote> MarkdownSyntax::Footnotes() const noexcept
{
    const auto& footnotes = ParsedData().footnotes_;
    return RecordSequence<MarkdownFootnote>(footnotes.data(), footnotes.size(), &kFootnoteReader);
}
RecordSequence<MarkdownFootnoteReference> MarkdownSyntax::FootnoteReferences() const noexcept
{
    return Contiguous(ParsedData().footnoteReferences_);
}
std::optional<MarkdownFootnoteReference> MarkdownSyntax::FootnoteReferenceFor(std::size_t inlineNode) const noexcept
{
    const auto& references = ParsedData().footnoteReferences_;
    const auto found =
        std::lower_bound(references.begin(), references.end(), inlineNode, [](const auto& reference, auto wanted) { return reference.inlineNode < wanted; });
    if (found != references.end() && found->inlineNode == inlineNode)
        return *found;
    return std::nullopt;
}
SourceResult MarkdownSyntax::TrySlice(MarkdownRange range, std::wstring& buffer, std::wstring_view& output) const noexcept
{
    const auto& source = ParsedData().source_;
    if (range.first > range.last || range.last > source.size())
        return SourceResult::InvalidRange;
    static_cast<void>(buffer); // The flat source is one piece: every range is a view of it.
    output = std::wstring_view(source).substr(range.first, range.last - range.first);
    return SourceResult::Success;
}
SourceResult MarkdownSyntax::TryLexemeValue(std::size_t index, std::wstring_view& output) const noexcept
{
    if (parsedDataOwner_)
        return parsedDataOwner_->TryLexemeValue(index, output);
    if (index >= lexemes_.size())
        return SourceResult::InvalidRange;
    const auto& token = lexemes_[index];
    if (token.kind == MarkdownLexemeKind::Text)
    {
        if (token.source.first > token.source.last || token.source.last > source_.size())
            return SourceResult::InvalidRange;
        output = std::wstring_view(source_).substr(token.source.first, token.source.last - token.source.first);
        return SourceResult::Success;
    }
    if (token.valueLength > token.value.size())
        return SourceResult::InvalidRange;
    output = std::wstring_view(token.value.data(), token.valueLength);
    return SourceResult::Success;
}
SourceResult MarkdownSyntax::TryLexemeSourceAnchor(std::size_t index, std::size_t valueOffset, bool trailing, std::size_t& output) const noexcept
{
    if (parsedDataOwner_)
        return parsedDataOwner_->TryLexemeSourceAnchor(index, valueOffset, trailing, output);
    std::wstring_view value;
    if (TryLexemeValue(index, value) != SourceResult::Success)
        return SourceResult::InvalidRange;
    const auto& token = lexemes_[index];
    const auto length = value.size();
    if (valueOffset > length)
        return SourceResult::InvalidRange;
    if (token.kind == MarkdownLexemeKind::Text)
        output = token.source.first + valueOffset;
    else if (! valueOffset)
        output = token.source.first;
    else
        output = valueOffset == length || trailing ? token.source.last : token.source.first;
    return SourceResult::Success;
}
std::wstring_view MarkdownSyntax::Slice(MarkdownRange range, std::wstring& buffer) const
{
    std::wstring_view output;
    if (TrySlice(range, buffer, output) != SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
    return output;
}
std::wstring_view MarkdownSyntax::SliceInBlock(MarkdownRange range) const
{
    const auto& data   = ParsedData();
    const auto& source = data.source_;
    if (range.first > range.last || range.last > source.size())
        Failure::FailContract(E_INVALIDARG);
    // Inside one top-level block: the root partition entry holding range.first also holds range.last.
    if (range.first != range.last)
    {
        const auto& roots = data.blocks_;
        const auto root   = std::upper_bound(roots.begin(), roots.end(), range.first, [](auto at, const auto& block) { return at < block.source.last; });
        if (root == roots.end() || range.last > root->source.last)
            Failure::FailContract(E_BOUNDS);
    }
    return std::wstring_view(source).substr(range.first, range.last - range.first);
}
std::wstring_view MarkdownSyntax::LexemeValue(std::size_t index) const
{
    std::wstring_view output;
    if (TryLexemeValue(index, output) != SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
    return output;
}
std::size_t MarkdownSyntax::LexemeSourceAnchor(std::size_t index, std::size_t valueOffset, bool trailing) const
{
    std::size_t output{};
    if (TryLexemeSourceAnchor(index, valueOffset, trailing, output) != SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
    return output;
}

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4626 5027)
struct MarkdownParser::Preparation
{
    explicit Preparation(std::wstring_view source,
                         std::uint64_t revision,
                         MarkdownProfile profile,
                         MarkdownExtensions extensions,
                         std::optional<MarkdownSourceRegion> sourceRegion,
                         std::wstring* owned)
        : syntax(Create(source, revision, profile, extensions, sourceRegion, owned))
    {
    }
    // The private constructor prevents exposing unparsed mutable shells. shared_ptr owns immediately and deletes on
    // control-block failure too; its deleter carries the reuse state (W7.2). An owned (composed) source is moved in
    // before any later member views it, so the source is copied once.
    static std::shared_ptr<MarkdownSyntax> Create(std::wstring_view source,
                                                  std::uint64_t revision,
                                                  MarkdownProfile profile,
                                                  MarkdownExtensions extensions,
                                                  std::optional<MarkdownSourceRegion> sourceRegion,
                                                  std::wstring* owned)
    {
        auto state = std::make_shared<ReuseState>();
        std::shared_ptr<MarkdownSyntax> created(new MarkdownSyntax(owned ? std::wstring_view{} : source, revision, profile, extensions, sourceRegion),
                                                SyntaxDeleter{std::move(state)});
        if (owned)
            created->source_.swap(*owned);
        return created;
    }
    // MarkdownParser::BeginSource, with an optional owned copy of source to adopt instead of copying it.
    static void Begin(MarkdownParser& parser,
                      std::wstring_view source,
                      std::uint64_t revision,
                      MarkdownProfile profile,
                      MarkdownExtensions extensions,
                      std::optional<SourceChangeRange> change,
                      std::optional<MarkdownSourceRegion> sourceRegion,
                      std::wstring* owned)
    {
        const auto same = [&](const auto& syntax)
        {
            return syntax && syntax->Revision() == revision && syntax->Profile() == profile && syntax->Extensions() == extensions &&
                   std::wstring_view(syntax->ParsedData().source_) == source && syntax->sourceRegionRequest_ == sourceRegion;
        };
        const auto sameChange = [](const auto& a, const auto& b)
        {
            return (! a && ! b) || (a && b && a->kind == b->kind && a->begin == b->begin && a->previousEnd == b->previousEnd && a->currentEnd == b->currentEnd);
        };
        if (parser.preparation_ && same(parser.preparation_->syntax) && sameChange(parser.preparation_->change, change))
            return;
        if (same(parser.published_) && (! change || change->kind == SourceChangeKind::Unchanged))
        {
            parser.Cancel();
            return;
        }
        const auto borrowed     = parser.published_ && parser.published_->parsedDataOwner_;
        const auto document     = borrowed                   ? nextDocumentIdentity.fetch_add(1u, std::memory_order_relaxed)
                                  : parser.documentIdentity_ ? parser.documentIdentity_
                                                             : nextDocumentIdentity.fetch_add(1u, std::memory_order_relaxed);
        const auto nextIdentity = borrowed ? 1u : parser.nextNodeIdentity_;
        const auto units        = source.size();
        auto staged             = std::make_unique<Preparation>(source, revision, profile, extensions, sourceRegion, owned);
        ++::DxUi::Detail::Work().rich.markdownParses;
        ::DxUi::Detail::Work().rich.markdownSourceUnitsCopied += units;
        staged->change = change;
        staged->SetPrevious(borrowed ? std::shared_ptr<const MarkdownSyntax>{} : parser.published_, document, nextIdentity);
        parser.preparation_      = std::move(staged);
        parser.documentIdentity_ = document;
        parser.nextNodeIdentity_ = nextIdentity;
    }
    static std::optional<std::wstring> BlockSource(const MarkdownSyntax& syntax)
    {
        if (! syntax.sourceRegionRequest_ || syntax.sourceRegionRequest_->kind != MarkdownSourceRegionKind::Inline)
            return std::nullopt;
        std::wstring source(syntax.source_);
        std::fill(source.begin() + static_cast<std::ptrdiff_t>(syntax.sourceRegionRequest_->source.first),
                  source.begin() + static_cast<std::ptrdiff_t>(syntax.sourceRegionRequest_->source.last),
                  L'x');
        // A deleted object between delimiter runs must not turn its containing
        // paragraph into a thematic break before inline parsing.
        const auto range = syntax.sourceRegionRequest_->source;
        if (range.first == range.last && ! source.empty())
        {
            const auto before = range.first ? source.find_last_of(L"\r\n", range.first - 1u) : std::wstring::npos;
            const auto first  = before == std::wstring::npos ? 0u : before + 1u;
            const auto after  = source.find_first_of(L"\r\n", range.first);
            const auto last   = after == std::wstring::npos ? source.size() : after;
            const auto line   = std::wstring_view(source).substr(first, last - first);
            if (line.size() >= 3u && line.find_first_not_of(L"*_ -\t") == std::wstring_view::npos && range.first < last)
                source[range.first] = L'x';
        }
        return source;
    }
    std::shared_ptr<MarkdownSyntax> syntax;
    std::optional<std::wstring> blockSourceStorage = BlockSource(*syntax);
    std::wstring_view blockSource                  = blockSourceStorage ? std::wstring_view(*blockSourceStorage) : std::wstring_view(syntax->source_);
    std::shared_ptr<const MarkdownSyntax> previous;
    std::optional<SourceSnapshot> snapshot;
    std::optional<SourceChangeRange> change;
    // Old-to-new identity pairing by block range (W7.1): the old nodes that imported subtrees did not carry form a few
    // contiguous index gaps (the reparse window's old blocks, plus any nodes appended after their siblings). A new node
    // looks its old twin up in those gaps by source start, without an identity map. Generated missing table cells can
    // have identical empty source ranges: the first unconsumed one in old index order wins, and each old identity is
    // consumed only once.
    struct OldGap
    {
        std::size_t first{}, last{}, consumed{}; // Old node indices [first, last); consumed indexes oldConsumed.
        bool ordered = true;                     // Source starts never decrease, so a binary search finds the twins.
    };
    std::vector<OldGap> oldGaps   = std::vector<OldGap>(0u);
    std::vector<bool> oldConsumed = std::vector<bool>(0u);
    std::size_t commonFirst{}, commonOldEnd{}, commonNewEnd{}, identityCursor{}, oldIndexCursor{};
    std::size_t lexicalPrefixLimit{}, lexicalPrefixIndex{}, lexicalSuffixIndex = MarkdownNoNode, lexicalSuffixStart{};
    bool copyingLexicalSuffix{};
    std::uint64_t nextIdentity = 1u;
    bool identitiesComplete{};
    bool discardOldIdentities{};
    // Incremental reuse (plan item W7.2): admitted for a compatible previous publication that carries reuse state. The
    // reuse window is the correlation envelope with its unchanged edge units trimmed, so a conservative tracked range
    // does not widen the reparse; identity reconciliation keeps the trusted envelope.
    bool reuse{};
    const ReuseState* previousState{};
    std::size_t reuseFirst{}, reuseOldEnd{}, reuseNewEnd{}, sourceLines{};
    std::vector<Detail::MarkdownImportedSubtree> importedSubtrees = std::vector<Detail::MarkdownImportedSubtree>(0u);
    std::size_t importedRootCursor{}, identitySubtree{}, oldSkip{};
    // Line starts this parse reached with no document-level leaf or table row open, then the top-level starts among them (W7.2).
    std::vector<std::size_t> freshLines = std::vector<std::size_t>(0u);
    std::vector<std::size_t> freshRoots = std::vector<std::size_t>(0u);
    std::size_t freshCursor{};
    bool FreshInPrevious(std::size_t start) const noexcept
    {
        return std::binary_search(previousState->freshRoots.begin(), previousState->freshRoots.end(), start);
    }
    // After an imported block the new parse continues with nothing open. That matches the previous parse only if it too
    // had nothing open at the next top-level block: separated by document-level blank lines alone, the next block began
    // fresh, or the block reached the end. A paragraph whose last line became a table header, for example, was still
    // open at the next line.
    bool EndsAtFreshStart(std::size_t start) const noexcept
    {
        const auto& roots = previous->ParsedData().blocks_;
        const auto blanks = std::span<const MarkdownEmptyLine>(previous->ParsedData().emptyLines_);
        auto at           = std::lower_bound(roots.begin(), roots.end(), start, [](const auto& block, auto position) { return block.source.first < position; });
        if (at == roots.end() || at->source.first != start)
            return false;
        for (++at; at != roots.end() && at->kind == MarkdownBlockKind::BlankLine; ++at)
        {
            const auto blank =
                std::lower_bound(blanks.begin(), blanks.end(), at->source.first, [](const auto& line, auto position) { return line.source.first < position; });
            if (blank == blanks.end() || blank->source.first != at->source.first || blank->owner != 0u)
                return false;
        }
        return at == roots.end() || FreshInPrevious(at->source.first);
    }
    void SetPrevious(std::shared_ptr<const MarkdownSyntax> old, std::uint64_t document, std::uint64_t next)
    {
        syntax->documentIdentity_ = document;
        previous                  = std::move(old);
        nextIdentity              = next;
        if (previous && previous->Profile() != syntax->Profile())
            previous.reset();
        const auto b = std::wstring_view(syntax->ParsedData().source_);
        if (! previous)
        {
            ReserveLines(LineBreaks(b, 0u, b.size()) + 1u);
            return;
        }
        const auto a           = std::wstring_view(previous->ParsedData().source_);
        const auto correlation = Detail::CorrelateMarkdownSource(
            a.size(), b.size(), change, [&](std::size_t at) noexcept { return a[at]; }, [&](std::size_t at) noexcept { return b[at]; });
        commonFirst          = correlation.first;
        commonOldEnd         = correlation.previousEnd;
        commonNewEnd         = correlation.currentEnd;
        discardOldIdentities = correlation.discardPrevious;
        reuseFirst           = commonFirst;
        reuseOldEnd          = commonOldEnd;
        reuseNewEnd          = commonNewEnd;
        const bool envelope  = ! discardOldIdentities && (! change || change->kind == SourceChangeKind::TrackedEdits);
        if (envelope)
        {
            // A tracked range may include unchanged units; trimming reads only the window.
            while (reuseFirst < reuseOldEnd && reuseFirst < reuseNewEnd && a[reuseFirst] == b[reuseFirst])
                ++reuseFirst;
            while (reuseOldEnd > reuseFirst && reuseNewEnd > reuseFirst && a[reuseOldEnd - 1u] == b[reuseNewEnd - 1u])
            {
                --reuseOldEnd;
                --reuseNewEnd;
            }
        }
        previousState = ReuseOf(previous);
        reuse =
            envelope && previousState && previous->Extensions() == syntax->Extensions() && ! previous->sourceRegionRequest_ && ! syntax->sourceRegionRequest_;
        if (reuse)
        {
            // Physical lines of the unchanged prefix and suffix are the previous publication's; count the window only.
            const auto from = reuseFirst ? reuseFirst - 1u : 0u;
            ReserveLines(previousState->physicalLines - LineBreaks(a, from, reuseOldEnd) + LineBreaks(b, from, reuseNewEnd));
        }
        else
            ReserveLines(LineBreaks(b, 0u, b.size()) + 1u);
        if (envelope)
        {
            // Lexical constructs have a maximum 33-unit named reference (or a
            // two-unit escape/CRLF). Keep a safety margin on both edit edges.
            // No lexeme crosses a line break (a CR can still join a following
            // LF), so the margins also stop at the edit's own line (W7.2).
            constexpr std::size_t margin = 34u;
            lexicalPrefixLimit           = reuseFirst > margin ? reuseFirst - margin : 0u;
            for (auto at = reuseFirst; at > lexicalPrefixLimit; --at)
                if (a[at - 1u] == L'\n' || a[at - 1u] == L'\r')
                {
                    lexicalPrefixLimit = a[at - 1u] == L'\n' ? at : at - 1u;
                    break;
                }
            auto oldSafe = reuseOldEnd + std::min(margin, a.size() - reuseOldEnd);
            for (auto at = reuseOldEnd; at < oldSafe; ++at)
                if (a[at] == L'\n' || a[at] == L'\r')
                {
                    oldSafe = at;
                    break;
                }
            const auto& lexemes = previous->ParsedData().lexemes_;
            auto suffix         = std::lower_bound(lexemes.begin(), lexemes.end(), oldSafe, [](const auto& token, auto at) { return token.source.first < at; });
            while (suffix != lexemes.end() && suffix->kind == MarkdownLexemeKind::Text)
                ++suffix;
            if (suffix != lexemes.end())
            {
                lexicalSuffixIndex = static_cast<std::size_t>(suffix - lexemes.begin());
                lexicalSuffixStart = reuseNewEnd + (suffix->source.first - reuseOldEnd);
            }
        }
    }
    // The exact physical line count of this source, carried to the next parse; the block recognizer reserves its
    // empty-line vector for the lines of its (possibly region-masked) block source, which has the same line breaks
    // except under a source-region request.
    void ReserveLines(std::size_t lines)
    {
        sourceLines = lines;
        blocks.ReserveEmptyLines(blockSourceStorage ? LineBreaks(blockSource, 0u, blockSource.size()) + 1u : lines);
    }
    // An unchanged closed envelope imported from the previous parse: its validation result is the previous one (W7.2).
    void CarryFrontMatterResult(const Detail::MarkdownNodeData& node, std::size_t nodeIndex, std::size_t oldIndex)
    {
        const auto content     = previous->ParsedData().nodes_[oldIndex].block.content;
        const auto diagnostics = std::span<const MarkdownDiagnostic>(previous->ParsedData().diagnostics_);
        auto found = std::lower_bound(diagnostics.begin(), diagnostics.end(), content.first, [](const auto& item, auto at) { return item.source.first < at; });
        for (; found != diagnostics.end() && found->source.first == content.first; ++found)
            if (found->node == oldIndex && found->code != MarkdownDiagnosticCode::UnclosedFrontMatter &&
                found->code != MarkdownDiagnosticCode::DuplicateFootnoteDefinition && found->code != MarkdownDiagnosticCode::UndefinedFootnote)
                syntax->diagnostics_.push_back({found->code, node.block.content, nodeIndex});
        ++::DxUi::Detail::Work().rich.markdownFrontMatterValidationsReused;
    }
    // The first unconsumed old node, in old index order, with this parent identity, source range and kind; MarkdownNoNode
    // when none. Ordered gaps are binary-searched by source start; an unordered gap is read in full (it is part of the
    // reparse window, so it is bounded by the edited block and its neighbour).
    std::size_t FindOldTwin(std::uint64_t parentIdentity, std::size_t first, std::size_t last, MarkdownBlockKind kind) const noexcept
    {
        const auto& nodes = previous->ParsedData().nodes_;
        for (const auto& gap : oldGaps)
        {
            auto index = gap.first;
            if (gap.ordered)
                index =
                    static_cast<std::size_t>(std::partition_point(nodes.begin() + static_cast<std::ptrdiff_t>(gap.first),
                                                                  nodes.begin() + static_cast<std::ptrdiff_t>(gap.last),
                                                                  [first](const Detail::MarkdownNodeData& item) { return item.block.source.first < first; }) -
                                             nodes.begin());
            for (; index < gap.last && (! gap.ordered || nodes[index].block.source.first == first); ++index)
            {
                const auto& old = nodes[index];
                if (oldConsumed[gap.consumed + (index - gap.first)] || old.block.source.first != first || old.block.source.last != last ||
                    old.block.kind != kind)
                    continue;
                if ((old.parent == MarkdownNoNode ? 0u : nodes[old.parent].identity) == parentIdentity)
                    return index;
            }
        }
        return MarkdownNoNode;
    }
    void ConsumeOldTwin(std::size_t index) noexcept
    {
        for (const auto& gap : oldGaps)
            if (gap.first <= index && index < gap.last)
            {
                oldConsumed[gap.consumed + (index - gap.first)] = true;
                return;
            }
    }
    void IdentityUnit()
    {
        if (previous && ! discardOldIdentities && oldIndexCursor < previous->ParsedData().nodes_.size())
        {
            // Imported subtrees keep their identities directly (W7.2); only the other old nodes are indexed.
            while (oldSkip < importedSubtrees.size() && importedSubtrees[oldSkip].oldFirst + importedSubtrees[oldSkip].count <= oldIndexCursor)
                ++oldSkip;
            if (oldSkip < importedSubtrees.size() && importedSubtrees[oldSkip].oldFirst <= oldIndexCursor)
            {
                oldIndexCursor = importedSubtrees[oldSkip].oldFirst + importedSubtrees[oldSkip].count;
                return;
            }
            // One old node per unit joins the current gap (or opens the next one); nothing is indexed.
            const auto& oldNodes = previous->ParsedData().nodes_;
            if (oldGaps.empty() || oldGaps.back().last != oldIndexCursor)
                oldGaps.push_back({oldIndexCursor, oldIndexCursor, oldConsumed.size()});
            auto& gap = oldGaps.back();
            if (gap.last > gap.first && oldNodes[oldIndexCursor].block.source.first < oldNodes[gap.last - 1u].block.source.first)
                gap.ordered = false;
            gap.last = ++oldIndexCursor;
            oldConsumed.push_back(false);
            return;
        }
        if (identityCursor == syntax->nodes_.size())
        {
            std::sort(syntax->diagnostics_.begin(), syntax->diagnostics_.end(), [](const auto& a, const auto& b) {
                return std::tie(a.source.first, a.source.last, a.code) < std::tie(b.source.first, b.source.last, b.code);
            });
            identitiesComplete = true;
            return;
        }
        const auto nodeIndex = identityCursor++;
        auto& node           = syntax->nodes_[nodeIndex];
        // The old node an imported subtree copied this node from (W7.2).
        auto carried = MarkdownNoNode;
        while (identitySubtree < importedSubtrees.size() && importedSubtrees[identitySubtree].first + importedSubtrees[identitySubtree].count <= nodeIndex)
            ++identitySubtree;
        if (identitySubtree < importedSubtrees.size() && importedSubtrees[identitySubtree].first <= nodeIndex)
            carried = importedSubtrees[identitySubtree].oldFirst + (nodeIndex - importedSubtrees[identitySubtree].first);
        if (node.block.kind == MarkdownBlockKind::SourceEditor)
            syntax->sourceRegionNode_ = nodeIndex;
        // Reuse the existing resumable final-node pass; never rescan all nodes
        // on a host input/read path just to discover incomplete envelopes.
        if (node.block.kind == MarkdownBlockKind::FrontMatter && ! node.block.closed)
            syntax->diagnostics_.push_back({MarkdownDiagnosticCode::UnclosedFrontMatter, node.block.info, nodeIndex});
        else if (node.block.kind == MarkdownBlockKind::FrontMatter && carried != MarkdownNoNode)
            CarryFrontMatterResult(node, nodeIndex, carried);
        else if (node.block.kind == MarkdownBlockKind::FrontMatter && node.frontMatterKind == MarkdownFrontMatterKind::Toml)
        {
            ++::DxUi::Detail::Work().rich.markdownFrontMatterValidations;
            const auto issue = Detail::ValidateTomlMetadata(
                std::wstring_view(syntax->ParsedData().source_).substr(node.block.content.first, node.block.content.last - node.block.content.first));
            if (issue != Detail::MetadataIssue::None)
                syntax->diagnostics_.push_back({issue == Detail::MetadataIssue::Capacity ? MarkdownDiagnosticCode::TomlFrontMatterCapacity
                                                                                         : MarkdownDiagnosticCode::InvalidTomlFrontMatter,
                                                node.block.content,
                                                nodeIndex});
        }
        else if (node.block.kind == MarkdownBlockKind::FrontMatter && node.frontMatterKind == MarkdownFrontMatterKind::Yaml)
        {
            ++::DxUi::Detail::Work().rich.markdownFrontMatterValidations;
            const auto issue = Detail::ValidateYamlMetadata(
                std::wstring_view(syntax->ParsedData().source_).substr(node.block.content.first, node.block.content.last - node.block.content.first));
            if (issue != Detail::MetadataIssue::None)
            {
                const auto code = issue == Detail::MetadataIssue::Capacity          ? MarkdownDiagnosticCode::YamlFrontMatterCapacity
                                  : issue == Detail::MetadataIssue::DuplicateKey    ? MarkdownDiagnosticCode::DuplicateYamlKey
                                  : issue == Detail::MetadataIssue::UnresolvedAlias ? MarkdownDiagnosticCode::UnresolvedYamlAlias
                                                                                    : MarkdownDiagnosticCode::InvalidYamlFrontMatter;
                syntax->diagnostics_.push_back({code, node.block.content, nodeIndex});
            }
        }
        if (identityCursor == 1u && previous)
        {
            node.identity = previous->ParsedData().nodes_[0].identity;
            return;
        }
        if (carried != MarkdownNoNode)
        {
            node.identity = previous->ParsedData().nodes_[carried].identity;
            return;
        }
        auto first = node.block.source.first, last = node.block.source.last;
        bool mapped = previous && ! discardOldIdentities;
        if (node.block.kind == MarkdownBlockKind::SourceEditor && (! previous || ! previous->sourceRegionRequest_ || ! syntax->sourceRegionRequest_ ||
                                                                   previous->sourceRegionRequest_->session != syntax->sourceRegionRequest_->session))
            mapped = false;
        // Only unchanged prefix/suffix and a single enclosing edited node map.
        // The ancestry check prevents identities migrating between containers.
        if (first >= commonNewEnd && previous)
        {
            first = commonOldEnd + (first - commonNewEnd);
            last  = commonOldEnd + (last - commonNewEnd);
        }
        else if (last <= commonFirst)
        {
        }
        else if (first <= commonFirst && last >= commonNewEnd && previous)
            last = commonOldEnd + (last - commonNewEnd);
        else
            mapped = false;
        if (mapped)
        {
            const auto parentIdentity = node.parent == MarkdownNoNode ? 0u : syntax->nodes_[node.parent].identity;
            const auto reuseIdentity  = [&](std::size_t candidateFirst, std::size_t candidateLast)
            {
                const auto found = FindOldTwin(parentIdentity, candidateFirst, candidateLast, node.block.kind);
                if (found == MarkdownNoNode)
                    return std::uint64_t{};
                const auto& old   = previous->ParsedData().nodes_[found];
                const bool parent = node.parent == MarkdownNoNode ? old.parent == MarkdownNoNode
                                                                  : old.parent != MarkdownNoNode && syntax->nodes_[node.parent].identity ==
                                                                                                        previous->ParsedData().nodes_[old.parent].identity;
                if (! parent)
                    return std::uint64_t{};
                const auto identity = old.identity;
                ConsumeOldTwin(found);
                return identity;
            };
            node.identity = reuseIdentity(first, last);
            // At a deletion boundary a surviving suffix/prefix and an edited
            // enclosing node are both possible. Prefer an exact surviving node;
            // otherwise retain the compatible enclosure (e.g. EOF Backspace).
            const auto original = node.block.source;
            if (! node.identity && original.first <= commonFirst && original.last >= commonNewEnd)
                node.identity = reuseIdentity(original.first, commonOldEnd + (original.last - commonNewEnd));
        }
        if (! node.identity)
            node.identity = nextIdentity++;
    }
    Detail::MarkdownBlocks blocks{
        blockSource,
        syntax->profile_,
        syntax->nodes_,
        syntax->emptyLines_,
        syntax->extensions_,
        syntax->sourceRegionRequest_ && syntax->sourceRegionRequest_->kind == MarkdownSourceRegionKind::Block ? syntax->sourceRegionRequest_ : std::nullopt,
        syntax->sourceRegionRequest_ && syntax->sourceRegionRequest_->kind == MarkdownSourceRegionKind::Inline && syntax->source_.empty(),
        false};
    Detail::MarkdownInlines inlines{syntax->sourceRegionRequest_ && syntax->sourceRegionRequest_->kind == MarkdownSourceRegionKind::Inline &&
                                            syntax->sourceRegionRequest_->source.first == syntax->sourceRegionRequest_->source.last
                                        ? std::wstring_view(syntax->source_)
                                        : blockSource,
                                    syntax->source_,
                                    syntax->sourceRegionRequest_,
                                    syntax->profile_,
                                    syntax->extensions_,
                                    syntax->nodes_,
                                    syntax->inlines_,
                                    syntax->footnotes_,
                                    syntax->footnoteReferences_,
                                    syntax->diagnostics_,
                                    CharacterReference};
    std::size_t cursor{}, lineFirst{}, lexicalCursor{}, literalFirst{}, rootCursor{}, rootNode = MarkdownNoNode;
    std::size_t reusableRootIndex = 1u;
    struct ClosedRootReuse
    {
        ClosedRootReuse() : remap(0u)
        {
        }
        enum class Phase
        {
            ValidateNodes,
            ValidateLinks,
            ValidateEmpty,
            CopyNodes,
            CopyLines,
            CopyEmpty
        };
        Phase phase = Phase::ValidateNodes;
        std::size_t root{}, scan{}, end{}, line = MarkdownNoNode, emptyBegin{}, emptyCursor{}, newFirst{};
        std::vector<std::size_t> remap;
    };
    std::optional<ClosedRootReuse> closedRoot;
    bool blocksComplete{}, lexemesComplete{}, rootsComplete{}, inlinesComplete{};
    void ClosedRootUnit()
    {
        auto& work          = *closedRoot;
        const auto& nodes   = previous->ParsedData().nodes_;
        const auto blanks   = std::span<const MarkdownEmptyLine>(previous->ParsedData().emptyLines_);
        const auto& root    = nodes[work.root];
        const auto oldFirst = root.block.source.first, oldLast = root.block.source.last;
        const auto validRange = [&](MarkdownRange range) noexcept
        { return (range.first == 0u && range.last == 0u) || (range.first >= oldFirst && range.first <= range.last && range.last <= oldLast); };
        const auto fail = [&]() noexcept { closedRoot.reset(); };
        if (work.phase == ClosedRootReuse::Phase::ValidateNodes)
        {
            if (work.scan == nodes.size() || (work.scan > work.root && nodes[work.scan].parent == 0u))
            {
                work.end = work.scan;
                if ((root.nextSibling == MarkdownNoNode ? work.end != nodes.size() : root.nextSibling != work.end) ||
                    ! blocks.CanImportNodeCount(work.end - work.root))
                {
                    fail();
                    return;
                }
                work.scan  = work.root;
                work.phase = ClosedRootReuse::Phase::ValidateLinks;
                return;
            }
            const auto index = work.scan;
            const auto& node = nodes[index];
            if (work.line == MarkdownNoNode)
            {
                const bool parentValid = index == work.root ? node.parent == 0u : node.parent >= work.root && node.parent < index;
                const bool childValid =
                    node.firstChild == MarkdownNoNode || (node.firstChild > index && node.firstChild < nodes.size() && nodes[node.firstChild].parent == index);
                const bool siblingValid = index == work.root || node.nextSibling == MarkdownNoNode ||
                                          (node.nextSibling > index && node.nextSibling < nodes.size() && nodes[node.nextSibling].parent == node.parent);
                if (! parentValid || ! childValid || ! siblingValid ||
                    (node.block.kind == MarkdownBlockKind::SourceEditor || node.block.kind == MarkdownBlockKind::ReferenceDefinition) ||
                    (node.block.source.first < oldFirst || node.block.source.first > node.block.source.last || node.block.source.last > oldLast) ||
                    (node.block.content.first < oldFirst || node.block.content.first > node.block.content.last || node.block.content.last > oldLast) ||
                    ! validRange(node.block.info) || ! validRange(node.label) || ! validRange(node.destination) || ! validRange(node.title) ||
                    // A code, HTML or envelope leaf whose content reaches the end of the source can still be the open
                    // leaf when a full parse finishes, which then records no final insertion line; the previous parse
                    // shows that by a source ending in a line break without that line. Parse it again instead.
                    ((node.block.kind == MarkdownBlockKind::FencedCode || node.block.kind == MarkdownBlockKind::IndentedCode ||
                      node.block.kind == MarkdownBlockKind::HtmlBlock || node.block.kind == MarkdownBlockKind::FrontMatter) &&
                     node.block.content.last == std::wstring_view(previous->ParsedData().source_).size() && PreviousEndedInLeaf()))
                {
                    fail();
                    return;
                }
                work.line = 0u;
                return;
            }
            if (work.line < node.lines.size())
            {
                const auto line = node.lines[work.line++].source;
                if (line.first < oldFirst || line.first > line.last || line.last > oldLast)
                    fail();
                return;
            }
            ++work.scan;
            work.line = MarkdownNoNode;
            return;
        }
        if (work.phase == ClosedRootReuse::Phase::ValidateLinks)
        {
            if (work.scan < work.end)
            {
                const auto index = work.scan++;
                const auto& node = nodes[index];
                if ((node.firstChild != MarkdownNoNode && node.firstChild >= work.end) ||
                    (index != work.root && node.nextSibling != MarkdownNoNode && node.nextSibling >= work.end))
                    fail();
                return;
            }
            const auto blank =
                std::lower_bound(blanks.begin(), blanks.end(), oldFirst, [](const auto& value, auto position) { return value.source.first < position; });
            work.emptyBegin = work.emptyCursor = static_cast<std::size_t>(blank - blanks.begin());
            work.phase                         = ClosedRootReuse::Phase::ValidateEmpty;
            return;
        }
        if (work.phase == ClosedRootReuse::Phase::ValidateEmpty)
        {
            if (work.emptyCursor < blanks.size() && blanks[work.emptyCursor].source.first < oldLast)
            {
                const auto& blank            = blanks[work.emptyCursor++];
                const auto retainedEnd       = root.lines.empty() ? oldFirst : root.lines.back().source.last;
                const bool trailingCodeBlank = root.block.kind == MarkdownBlockKind::IndentedCode && blank.owner == 0u && blank.source.first >= retainedEnd &&
                                               blank.source.last <= oldLast;
                if ((! trailingCodeBlank && (blank.owner < work.root || blank.owner >= work.end)) || ! validRange(blank.source) ||
                    blank.insertion < blank.source.first || blank.insertion > blank.source.last)
                    fail();
                return;
            }
            work.remap.reserve(work.end - work.root);
            work.scan  = work.root;
            work.line  = 0u;
            work.phase = ClosedRootReuse::Phase::CopyNodes;
            return;
        }
        if (work.phase == ClosedRootReuse::Phase::CopyNodes)
        {
            if (work.scan == work.end)
            {
                work.emptyCursor = work.emptyBegin;
                work.phase       = ClosedRootReuse::Phase::CopyEmpty;
                return;
            }
            const auto& node    = nodes[work.scan];
            const auto parent   = work.scan == work.root ? 0u : work.remap[node.parent - work.root];
            const auto imported = blocks.ImportClosedNode(node, parent, oldFirst, work.newFirst);
            if (imported == MarkdownNoNode)
                return;
            ++::DxUi::Detail::Work().rich.markdownNodesCopied;
            work.remap.push_back(imported);
            work.line  = 0u;
            work.phase = ClosedRootReuse::Phase::CopyLines;
            return;
        }
        if (work.phase == ClosedRootReuse::Phase::CopyLines)
        {
            const auto& node = nodes[work.scan];
            if (work.line < node.lines.size())
            {
                blocks.ImportClosedLine(work.remap.back(), node.lines[work.line++], oldFirst, work.newFirst);
                return;
            }
            ++work.scan;
            work.phase = ClosedRootReuse::Phase::CopyNodes;
            return;
        }
        if (work.emptyCursor < blanks.size() && blanks[work.emptyCursor].source.first < oldLast)
        {
            const auto& blank = blanks[work.emptyCursor++];
            blocks.ImportClosedEmptyLine(blank, blank.owner == 0u ? 0u : work.remap[blank.owner - work.root], oldFirst, work.newFirst);
            return;
        }
        cursor    = work.newFirst + (oldLast - oldFirst);
        lineFirst = cursor;
        blocks.FinishClosedRoot(cursor);
        reusableRootIndex = work.end;
        importedSubtrees.push_back({MarkdownNoNode, work.end - work.root, work.root, oldFirst, work.newFirst});
        closedRoot.reset();
    }
    // The unchanged prefix line that ends at `last` is terminated there, before the edit: text typed at the edit cannot
    // continue it (an EOF line without a line ending would continue; an LF typed after a CR would join its CRLF).
    bool PreviousEndedInLeaf() const noexcept
    {
        const auto source = std::wstring_view(previous->ParsedData().source_);
        const auto blanks = std::span<const MarkdownEmptyLine>(previous->ParsedData().emptyLines_);
        return ! source.empty() && (source.back() == L'\n' || source.back() == L'\r') && (blanks.empty() || blanks.back().source.first != source.size());
    }
    bool LineEndsBefore(std::size_t last) const noexcept
    {
        const auto source = std::wstring_view(previous->ParsedData().source_);
        return last > 0u && last <= reuseFirst && (source[last - 1u] == L'\n' || (source[last - 1u] == L'\r' && last < reuseFirst));
    }
    void ScanBlockUnit()
    {
        if (closedRoot)
        {
            ClosedRootUnit();
            return;
        }
        if (blocks.AdvanceTableCell())
            return;
        if (cursor == lineFirst && blocks.StartsFresh() && (freshLines.empty() || freshLines.back() != cursor))
            freshLines.push_back(cursor);
        const auto& source = blockSource;
        if (reuse && cursor == lineFirst && blocks.CanImportClosedRoot())
        {
            const bool prefix = cursor < reuseFirst;
            const bool suffix = cursor >= reuseNewEnd;
            if (prefix || suffix)
            {
                const auto oldPosition    = prefix ? cursor : reuseOldEnd + (cursor - reuseNewEnd);
                const auto& previousNodes = previous->ParsedData().nodes_;
                if (reusableRootIndex < previousNodes.size())
                {
                    const auto& old = previousNodes[reusableRootIndex];
                    if (old.parent != 0u || old.block.source.first < oldPosition)
                    {
                        ++reusableRootIndex;
                        return;
                    }
                    if (old.block.source.first == oldPosition)
                    {
                        ++reusableRootIndex;
                        const auto& blanks = std::span<const MarkdownEmptyLine>(previous->ParsedData().emptyLines_);
                        const auto blank   = std::lower_bound(
                            blanks.begin(), blanks.end(), old.block.source.last, [](const auto& line, auto position) { return line.source.first < position; });
                        const bool followingBlank = blank != blanks.end() && blank->owner == 0u && blank->source.first == old.block.source.last &&
                                                    blank->source.last > blank->source.first &&
                                                    (! prefix || (blank->source.last <= reuseFirst && LineEndsBefore(blank->source.last)));
                        // A closed front-matter envelope ends at its closing line: nothing after it can extend it. Its
                        // line ending must precede the edit, or an LF typed after a CR would join that line.
                        const auto envelopeLast = old.block.source.last;
                        const bool closedEnvelope =
                            prefix && old.block.kind == MarkdownBlockKind::FrontMatter && envelopeLast <= reuseFirst && LineEndsBefore(envelopeLast);
                        // Front matter depends on absolute document start. A
                        // suffix crossing that boundary must be recognized again
                        // in either direction, even when its bytes are unchanged.
                        const bool sameStartContext = (cursor == 0u) == (oldPosition == 0u);
                        // Other suffix closure remains valid through EOF; prefix
                        // roots require an unchanged document-owned separator.
                        // The old block must also have begun with nothing open: then it parses the same from this
                        // state, which is the state the new parse has here (nothing open but the document).
                        if (sameStartContext && (followingBlank || suffix || closedEnvelope) && old.block.closed &&
                            old.block.source.last > old.block.source.first && FreshInPrevious(old.block.source.first) &&
                            (! suffix || followingBlank || EndsAtFreshStart(old.block.source.first)))
                        {
                            closedRoot.emplace();
                            closedRoot->root = closedRoot->scan = reusableRootIndex - 1u;
                            closedRoot->newFirst                = cursor;
                            return;
                        }
                    }
                }
                // A document-level blank line between unchanged blocks is copied too (W7.2): with nothing open, Line
                // records any whitespace-only line the same way, so no unit of it needs scanning.
                const auto& blanks = std::span<const MarkdownEmptyLine>(previous->ParsedData().emptyLines_);
                const auto blank =
                    std::lower_bound(blanks.begin(), blanks.end(), oldPosition, [](const auto& line, auto position) { return line.source.first < position; });
                if (blank != blanks.end() && blank->source.first == oldPosition && blank->owner == 0u && blank->source.last > blank->source.first &&
                    (suffix || (blank->source.last <= reuseFirst && LineEndsBefore(blank->source.last))))
                {
                    blocks.ImportDocumentBlankLine(*blank, oldPosition, cursor);
                    cursor    = cursor + (blank->source.last - blank->source.first);
                    lineFirst = cursor;
                    return;
                }
            }
        }
        if (cursor == source.size())
        {
            if (lineFirst < cursor)
            {
                blocks.Line(lineFirst, cursor, cursor);
                lineFirst = cursor;
                return; // A final row's generated cells must finish before compaction.
            }
            blocks.Finish();
            syntax->blockStatistics_ = blocks.Statistics();
            rootNode                 = syntax->nodes_[0].firstChild;
            blocksComplete           = true;
            return;
        }
        const auto character = source[cursor++];
        ++::DxUi::Detail::Work().rich.markdownBlockUnitsScanned;
        if (character == L'\r' || character == L'\n')
        {
            const auto bodyEnd = cursor - 1u;
            if (character == L'\r' && cursor < source.size() && source[cursor] == L'\n')
            {
                ++cursor;
                ++::DxUi::Detail::Work().rich.markdownBlockUnitsScanned;
            }
            blocks.Line(lineFirst, bodyEnd, cursor);
            lineFirst = cursor;
        }
    }
    void RootUnit()
    {
        auto& roots = syntax->blocks_;
        if (rootNode != MarkdownNoNode && rootCursor == syntax->nodes_[rootNode].block.source.first)
        {
            // Locate each imported subtree in the compacted tree (W7.2): imports and roots are both in source order.
            const auto& root = syntax->nodes_[rootNode];
            while (importedRootCursor < importedSubtrees.size() && importedSubtrees[importedRootCursor].newSource < root.block.source.first)
                ++importedRootCursor;
            if (importedRootCursor < importedSubtrees.size() && importedSubtrees[importedRootCursor].newSource == root.block.source.first &&
                previous->ParsedData().nodes_[importedSubtrees[importedRootCursor].oldFirst].block.kind == root.block.kind &&
                rootNode + importedSubtrees[importedRootCursor].count <= syntax->nodes_.size())
                importedSubtrees[importedRootCursor++].first = rootNode;
            while (freshCursor < freshLines.size() && freshLines[freshCursor] < root.block.source.first)
                ++freshCursor;
            if (freshCursor < freshLines.size() && freshLines[freshCursor] == root.block.source.first)
                freshRoots.push_back(root.block.source.first);
            roots.push_back(syntax->nodes_[rootNode].block);
            rootCursor = roots.back().source.last;
            rootNode   = syntax->nodes_[rootNode].nextSibling;
        }
        else if (rootCursor < syntax->source_.size())
        {
            const auto first = rootCursor;
            // An unchanged trivia line keeps its previous partition entry, shifted (W7.2): no unit of it is read.
            if (reuse && (first < reuseFirst || first >= reuseNewEnd))
            {
                const auto oldFirst  = first < reuseFirst ? first : reuseOldEnd + (first - reuseNewEnd);
                const auto& oldRoots = previous->ParsedData().blocks_;
                const auto old       = std::lower_bound(
                    oldRoots.begin(), oldRoots.end(), oldFirst, [](const auto& block, auto position) { return block.source.first < position; });
                if (old != oldRoots.end() && old->kind == MarkdownBlockKind::BlankLine && old->source.first == oldFirst && old->source.last > oldFirst &&
                    (first >= reuseNewEnd || LineEndsBefore(old->source.last)) &&
                    (rootNode == MarkdownNoNode || first + (old->source.last - oldFirst) <= syntax->nodes_[rootNode].block.source.first))
                {
                    rootCursor = first + (old->source.last - oldFirst);
                    roots.push_back({MarkdownBlockKind::BlankLine, {first, rootCursor}, {first, first + (old->content.last - oldFirst)}});
                    return;
                }
            }
            do
            {
                ++rootCursor;
            } while (rootCursor < syntax->source_.size() && syntax->source_[rootCursor - 1u] != L'\r' && syntax->source_[rootCursor - 1u] != L'\n');
            if (syntax->source_[rootCursor - 1u] == L'\r' && rootCursor < syntax->source_.size() && syntax->source_[rootCursor] == L'\n')
                ++rootCursor;
            auto bodyEnd = rootCursor;
            while (bodyEnd > first && (syntax->source_[bodyEnd - 1u] == L'\r' || syntax->source_[bodyEnd - 1u] == L'\n'))
                --bodyEnd;
            ::DxUi::Detail::Work().rich.markdownRootTriviaUnitsScanned += rootCursor - first;
            roots.push_back({MarkdownBlockKind::BlankLine, {first, rootCursor}, {first, bodyEnd}});
        }
        else
        {
            std::erase_if(importedSubtrees, [](const auto& subtree) { return subtree.first == MarkdownNoNode; });
            if (reuse && ! importedSubtrees.empty())
                inlines.EnableReuse({&previous->ParsedData().nodes_,
                                     &previous->ParsedData().inlines_,
                                     &previousState->references,
                                     &previousState->leafStaging,
                                     &importedSubtrees});
            rootsComplete = true;
        }
    }
    void FlushLiteral(std::size_t end)
    {
        if (literalFirst < end)
            syntax->lexemes_.push_back({MarkdownLexemeKind::Text, {literalFirst, end}});
    }
    void ScanLexicalUnit()
    {
        const auto& source = syntax->source_;
        if (previous && lexicalPrefixIndex < previous->ParsedData().lexemes_.size())
        {
            const auto& token = previous->ParsedData().lexemes_[lexicalPrefixIndex];
            if (token.source.first == lexicalCursor && token.source.last <= lexicalPrefixLimit)
            {
                syntax->lexemes_.push_back(token);
                lexicalCursor = literalFirst = token.source.last;
                ++lexicalPrefixIndex;
                return;
            }
        }
        if (lexicalSuffixIndex != MarkdownNoNode && (copyingLexicalSuffix || lexicalCursor == lexicalSuffixStart))
        {
            if (! copyingLexicalSuffix)
            {
                FlushLiteral(lexicalCursor);
                copyingLexicalSuffix = true;
            }
            const auto& old = previous->ParsedData().lexemes_;
            if (lexicalSuffixIndex < old.size())
            {
                auto token         = old[lexicalSuffixIndex++];
                token.source.first = commonNewEnd + (token.source.first - commonOldEnd);
                token.source.last  = commonNewEnd + (token.source.last - commonOldEnd);
                syntax->lexemes_.push_back(token);
                lexicalCursor = literalFirst = token.source.last;
                return;
            }
            lexemesComplete = true;
            return;
        }
        if (lexicalCursor == source.size())
        {
            FlushLiteral(lexicalCursor);
            lexemesComplete = true;
            return;
        }
        const auto first     = lexicalCursor;
        const auto character = source[first];
        MarkdownLexeme token;
        if (character == L'&' && CharacterReference(source, first, token))
            lexicalCursor = token.source.last;
        else if (character == L'\\' && first + 1u < source.size() && Punctuation(source[first + 1u]))
        {
            lexicalCursor += 2u;
            token = {MarkdownLexemeKind::EscapedPunctuation, {first, lexicalCursor}};
            AppendScalar(token, source[first + 1u]);
        }
        else if (character == L'\r' || character == L'\n' || character == L'\0')
        {
            ++lexicalCursor;
            if (character == L'\r' && lexicalCursor < source.size() && source[lexicalCursor] == L'\n')
                ++lexicalCursor;
            token = {character == L'\0' ? MarkdownLexemeKind::NulReplacement : MarkdownLexemeKind::LineEnding, {first, lexicalCursor}};
            AppendScalar(token, character == L'\0' ? 0xfffdu : static_cast<std::uint32_t>(L'\n'));
        }
        else
        {
            lexicalCursor = StepToNextCodePoint(source, first);
            ::DxUi::Detail::Work().rich.markdownLexicalUnitsScanned += lexicalCursor - first;
            return;
        }
        ::DxUi::Detail::Work().rich.markdownLexicalUnitsScanned += lexicalCursor - first;
        FlushLiteral(first);
        syntax->lexemes_.push_back(token);
        literalFirst = lexicalCursor;
    }
};
#pragma warning(pop)

MarkdownParser::MarkdownParser() noexcept  = default;
MarkdownParser::~MarkdownParser() noexcept = default;
MarkdownParser::MarkdownParser(MarkdownParser&& other) noexcept
    : preparation_(std::move(other.preparation_)),
      published_(std::move(other.published_)),
      documentIdentity_(std::exchange(other.documentIdentity_, 0u)),
      nextNodeIdentity_(std::exchange(other.nextNodeIdentity_, 1u)),
      publishedSource_(std::move(other.publishedSource_))
{
    other.publishedSource_.reset();
}
MarkdownParser& MarkdownParser::operator=(MarkdownParser&& other) noexcept
{
    if (this != &other)
    {
        preparation_      = std::move(other.preparation_);
        published_        = std::move(other.published_);
        documentIdentity_ = std::exchange(other.documentIdentity_, 0u);
        nextNodeIdentity_ = std::exchange(other.nextNodeIdentity_, 1u);
        publishedSource_  = std::move(other.publishedSource_);
        other.publishedSource_.reset();
    }
    return *this;
}
bool MarkdownParser::HasPendingPreparation() const noexcept
{
    return static_cast<bool>(preparation_);
}
std::shared_ptr<const MarkdownSyntax> MarkdownParser::Published() const noexcept
{
    return published_;
}
bool MarkdownParser::TryAdoptParsedSnapshot(const SourceSnapshot& source,
                                            std::uint64_t revision,
                                            const std::shared_ptr<const MarkdownSyntax>& syntax,
                                            MarkdownProfile profile,
                                            std::optional<MarkdownExtensions> extensions)
{
    Failure::Scope failureScope;
    MarkdownExtensions resolved{};
    if (! syntax || ! TryResolveExtensions(profile, extensions, resolved) || syntax->Profile() != profile || syntax->Extensions() != resolved ||
        syntax->sourceRegionRequest_)
        return false;

    const auto& canonical = syntax->parsedDataOwner_ ? syntax->parsedDataOwner_ : syntax;
    if (canonical->parsedDataOwner_ || canonical->sourceRegionRequest_ || canonical->Profile() != profile || canonical->Extensions() != resolved)
        return false;

    if (published_ && published_->parsedDataOwner_ && published_->Revision() == revision && published_->Profile() == profile &&
        published_->Extensions() == resolved && publishedSource_ && publishedSource_->IsSameRevision(source) && published_->parsedDataOwner_ == canonical)
    {
        // The exact immutable source revision was already validated against this
        // canonical parse. Retire later staged work without walking its pieces.
        Cancel();
        return true;
    }
    if (! source.MatchesText(std::wstring_view(canonical->ParsedData().source_)))
        return false;

    const auto identity = nextDocumentIdentity.fetch_add(1u, std::memory_order_relaxed);
    auto staged         = std::shared_ptr<MarkdownSyntax>(new MarkdownSyntax(canonical, revision, profile, resolved, identity));

    // All potentially throwing validation/allocation completed. Commit only
    // no-throw ownership and scalar updates so a refused/failed adoption keeps
    // the old staged and published state intact.
    preparation_.reset();
    published_        = std::move(staged);
    documentIdentity_ = identity;
    nextNodeIdentity_ = 1u;
    publishedSource_  = source;
    return true;
}
void MarkdownParser::Cancel() noexcept
{
    preparation_.reset();
}
void MarkdownParser::Clear() noexcept
{
    Cancel();
    published_.reset();
    documentIdentity_ = 0u;
    nextNodeIdentity_ = 1u;
    publishedSource_.reset();
}
void MarkdownParser::Begin(std::wstring_view source, std::uint64_t revision, MarkdownProfile profile, std::optional<MarkdownExtensions> extensions)
{
    RequireSuccess(TryBegin(source, revision, profile, extensions));
}
MarkdownResult MarkdownParser::TryBegin(std::wstring_view source, std::uint64_t revision, MarkdownProfile profile, std::optional<MarkdownExtensions> extensions)
{
    Failure::Scope failureScope;
    MarkdownExtensions enabled{};
    if (! TryResolveExtensions(profile, extensions, enabled))
        return MarkdownResult::InvalidProfile;
    const auto result = ValidateSource(source);
    if (result != MarkdownResult::Success)
        return result;
    BeginSource(source, revision, profile, enabled, std::nullopt);
    return MarkdownResult::Success;
}
void MarkdownParser::Begin(const SourceSnapshot& source, std::uint64_t revision, MarkdownProfile profile, std::optional<MarkdownExtensions> extensions)
{
    RequireSuccess(TryBegin(source, revision, profile, extensions));
}
MarkdownResult MarkdownParser::TryBegin(const SourceSnapshot& source,
                                        std::uint64_t revision,
                                        MarkdownProfile profile,
                                        std::optional<MarkdownExtensions> extensions)
{
    Failure::Scope failureScope;
    MarkdownExtensions enabled{};
    if (! TryResolveExtensions(profile, extensions, enabled))
        return MarkdownResult::InvalidProfile;
    const auto change = publishedSource_ ? std::optional(source.ChangedRangeFrom(*publishedSource_)) : std::nullopt;
    if (change && change->kind == SourceChangeKind::Unchanged && published_ && published_->Revision() == revision && published_->Profile() == profile &&
        published_->Extensions() == enabled && ! published_->sourceRegionRequest_)
    {
        Cancel();
        publishedSource_ = source;
        return MarkdownResult::Success;
    }
    std::wstring flat(0u, L' ');
    if (! ComposeSource(source, published_, change, flat))
    {
        flat = source.Text();
        ::DxUi::Detail::Work().rich.markdownSourceUnitsMaterialized += flat.size();
    }
    Preparation::Begin(*this, flat, revision, profile, enabled, change, std::nullopt, &flat);
    if (preparation_)
        preparation_->snapshot = source;
    else
        publishedSource_ = source;
    return MarkdownResult::Success;
}
void MarkdownParser::BeginSourceRegion(
    const SourceSnapshot& source, std::uint64_t revision, MarkdownSourceRegion region, MarkdownProfile profile, std::optional<MarkdownExtensions> extensions)
{
    RequireSuccess(TryBeginSourceRegion(source, revision, region, profile, extensions));
}
MarkdownResult MarkdownParser::TryBeginSourceRegion(
    const SourceSnapshot& source, std::uint64_t revision, MarkdownSourceRegion region, MarkdownProfile profile, std::optional<MarkdownExtensions> extensions)
{
    Failure::Scope failureScope;
    if (! region.session)
        return MarkdownResult::InvalidRange;
    if ((region.kind != MarkdownSourceRegionKind::Block && region.kind != MarkdownSourceRegionKind::Inline) ||
        (region.inlineKind != MarkdownInlineSourceKind::Math && region.inlineKind != MarkdownInlineSourceKind::Link &&
         region.inlineKind != MarkdownInlineSourceKind::Image) ||
        (region.kind == MarkdownSourceRegionKind::Block && region.inlineKind != MarkdownInlineSourceKind::Math))
        return MarkdownResult::InvalidRange;
    if (region.source.first > region.source.last || ! source.IsBoundary(region.source.first) || ! source.IsBoundary(region.source.last))
        return MarkdownResult::InvalidRange;
    MarkdownExtensions enabled{};
    if (! TryResolveExtensions(profile, extensions, enabled))
        return MarkdownResult::InvalidProfile;
    const auto change = publishedSource_ ? std::optional(source.ChangedRangeFrom(*publishedSource_)) : std::nullopt;
    std::wstring flat(0u, L' ');
    if (! ComposeSource(source, published_, change, flat))
    {
        flat = source.Text();
        ::DxUi::Detail::Work().rich.markdownSourceUnitsMaterialized += flat.size();
    }
    Preparation::Begin(*this, flat, revision, profile, enabled, change, region, &flat);
    if (preparation_)
        preparation_->snapshot = source;
    else
        publishedSource_ = source;
    return MarkdownResult::Success;
}
void MarkdownParser::BeginSource(std::wstring_view source,
                                 std::uint64_t revision,
                                 MarkdownProfile profile,
                                 MarkdownExtensions extensions,
                                 std::optional<SourceChangeRange> change,
                                 std::optional<MarkdownSourceRegion> sourceRegion)
{
    Preparation::Begin(*this, source, revision, profile, extensions, change, sourceRegion, nullptr);
}
MarkdownAdvance MarkdownParser::Advance(std::size_t maximumWorkUnits)
{
    Failure::Scope failureScope;
    if (! preparation_)
        return {published_ ? MarkdownPreparationStatus::Complete : MarkdownPreparationStatus::Idle};
    MarkdownAdvance result{MarkdownPreparationStatus::Pending};
    auto& pending = *preparation_;
    while (result.workUnits < maximumWorkUnits)
    {
        ++result.workUnits;
        if (! pending.blocksComplete)
            pending.ScanBlockUnit();
        else if (! pending.rootsComplete)
            pending.RootUnit();
        else if (! pending.lexemesComplete)
            pending.ScanLexicalUnit();
        else if (! pending.inlinesComplete)
        {
            pending.inlinesComplete = pending.inlines.Step();
            if (pending.inlinesComplete)
                pending.syntax->inlineStatistics_ = {
                    pending.inlines.AutolinkInspectionUnits(), pending.inlines.AutolinkDecodedUnits(), pending.inlines.WikiInspectionUnits()};
        }
        else if (! pending.identitiesComplete)
            pending.IdentityUnit();
        else
        {
            // What the next parse may reuse travels with this publication (W7.2).
            if (const auto* deleter = std::get_deleter<SyntaxDeleter>(pending.syntax); deleter && deleter->state)
            {
                pending.inlines.TakeReuseState(deleter->state->references, deleter->state->leafStaging);
                deleter->state->physicalLines = pending.sourceLines;
                deleter->state->freshRoots.swap(pending.freshRoots);
            }
            nextNodeIdentity_ = pending.nextIdentity;
            publishedSource_  = std::move(pending.snapshot);
            published_        = std::move(pending.syntax);
            preparation_.reset();
            result.status = MarkdownPreparationStatus::Complete;
            break;
        }
        if (pending.blocks.CapacityExceeded() || pending.inlines.CapacityExceeded())
        {
            preparation_.reset();
            result.status = MarkdownPreparationStatus::Failed;
            result.result = MarkdownResult::CapacityExceeded;
            break;
        }
    }
    return result;
}
} // namespace DxUi::RichText
