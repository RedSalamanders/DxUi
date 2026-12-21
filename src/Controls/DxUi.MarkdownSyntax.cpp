#include "DxUi.MarkdownBlocks.h"
#include "DxUi.MarkdownCharacterReference.h"
#include "DxUi.MarkdownEntityData.h"
#include "DxUi.MarkdownInlines.h"
#include "DxUi.MarkdownMetadata.h"
#include "DxUi.MarkdownSourceCorrelation.h"
#include "DxUi.MarkdownStorage.h"
#include "DxUi.MarkdownSyntaxAccess.h"
#include "DxUi.TextElements.h"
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
// Line breaks counted at their last unit (LF, or CR not followed by LF) in [first, last).
std::size_t LineBreaks(std::wstring_view text, std::size_t first, std::size_t last) noexcept
{
    std::size_t count{};
    for (auto at = first; at < last; ++at)
        if (text[at] == L'\n' || (text[at] == L'\r' && (at + 1u == text.size() || text[at + 1u] != L'\n')))
            ++count;
    return count;
}
} // namespace

bool Detail::DecodeMarkdownCharacterReference(std::wstring_view input, std::size_t first, MarkdownLexeme& token) noexcept
{
    return CharacterReference(input, first, token);
}

// ---------------------------------------------------------------------------------------------------------------------
// Readers of the block-shared storage (plan item W7.1). Each record is computed from its block's relative record when read,
// with the absolute bases of the block in the publication being read added.
namespace
{
using Detail::kAbsentRange;
using Detail::kLocalDocument;
using Detail::kLocalNextBlock;
using Detail::LocatedBlock;
using Detail::MarkdownStorage;
using Detail::StoredKind;

using Detail::kStoredNone;
MarkdownRange Absolute(Detail::StoredRange range, std::size_t base) noexcept
{
    return {range.first + base, range.last + base};
}
MarkdownRange AbsoluteOptional(Detail::StoredRange range, std::size_t base) noexcept
{
    return range == kAbsentRange ? MarkdownRange{} : Absolute(range, base);
}
MarkdownBlock AbsoluteBlock(const Detail::StoredBlockRecord& record, std::size_t base) noexcept
{
    MarkdownBlock block;
    block.kind        = record.kind;
    block.source      = Absolute(record.source, base);
    block.content     = Absolute(record.content, base);
    block.info        = AbsoluteOptional(record.info, base);
    block.heading     = record.heading;
    block.fenceIndent = record.fenceIndent;
    block.fenceMarker = record.fenceMarker;
    block.fenceLength = record.fenceLength;
    block.closed      = record.closed;
    return block;
}
// A local link of a block's record: absolute when stored, MarkdownNoNode when none.
std::size_t AbsoluteLink(std::uint32_t local, std::size_t base) noexcept
{
    return local == kStoredNone ? MarkdownNoNode : base + local;
}
const MarkdownStorage& StorageOf(const void* owner) noexcept
{
    return *static_cast<const MarkdownStorage*>(owner);
}
const wchar_t* TextOf(const LocatedBlock& at) noexcept
{
    return at.block->store->text.data() + at.block->textFirst;
}
wchar_t ReadUnit(const void* owner, std::size_t index, std::size_t& hint) noexcept
{
    const auto at = Detail::Locate(StorageOf(owner), StoredKind::Source, index, hint);
    return TextOf(at)[index - at.Base(StoredKind::Source)];
}
// [first, last) as a view when it lies in one root partition entry: the stored pieces are exactly those entries.
bool ReadPiece(const void* owner, std::size_t first, std::size_t last, std::wstring_view& view, std::size_t& hint) noexcept
{
    const auto& storage = StorageOf(owner);
    const auto size     = storage.Total(StoredKind::Source);
    if (first > last || last > size)
        return false;
    if (first == last)
    {
        if (first < size)
        {
            const auto at = Detail::Locate(storage, StoredKind::Source, first, hint);
            view          = std::wstring_view(TextOf(at) + (first - at.Base(StoredKind::Source)), 0u);
        }
        else
            view = {};
        return true;
    }
    const auto at       = Detail::Locate(storage, StoredKind::Source, first, hint);
    const auto relative = first - at.Base(StoredKind::Source);
    const auto* roots   = at.block->store->roots.data() + at.block->rootFirst;
    for (std::size_t root = 0u; root < at.block->Count(StoredKind::Root); ++root)
        if (roots[root].source.first <= relative && relative < roots[root].source.last)
        {
            if (last - at.Base(StoredKind::Source) > roots[root].source.last)
                return false;
            view = std::wstring_view(TextOf(at) + relative, last - first);
            return true;
        }
    return false;
}
std::wstring_view ReadSlice(const void* owner, std::size_t first, std::size_t last, std::wstring& buffer, std::size_t& hint)
{
    std::wstring_view view;
    if (ReadPiece(owner, first, last, view, hint))
        return view;
    const auto& storage = StorageOf(owner);
    buffer.clear();
    buffer.reserve(last - first);
    for (auto at = first; at < last;)
    {
        const auto block = Detail::Locate(storage, StoredKind::Source, at, hint);
        const auto end   = (std::min)(last, block.Base(StoredKind::Source) + block.block->Count(StoredKind::Source));
        buffer.append(TextOf(block) + (at - block.Base(StoredKind::Source)), end - at);
        at = end;
    }
    return buffer;
}
constexpr Detail::TextReader kSourceReader{&ReadUnit, &ReadSlice, &ReadPiece};

MarkdownBlock ReadRoot(const void* owner, std::size_t index, std::size_t& hint) noexcept
{
    const auto at = Detail::Locate(StorageOf(owner), StoredKind::Root, index, hint);
    return AbsoluteBlock(at.block->store->roots[at.block->rootFirst + (index - at.Base(StoredKind::Root))], at.Base(StoredKind::Source));
}
// A nested line sequence starts with its block's absolute source start as immutable context (never rewritten).
MarkdownContentLine ReadLine(const void* owner, std::size_t index, std::size_t& base) noexcept
{
    const auto& line = static_cast<const Detail::StoredLine*>(owner)[index];
    return {Absolute(line.source, base), line.leadingSpaces};
}
constexpr Detail::RecordReader<MarkdownContentLine> kLineReader{&ReadLine};
// The absolute index of the first root after a block's nodes, or MarkdownNoNode.
std::size_t NextRoot(const MarkdownStorage& storage, const LocatedBlock& at) noexcept
{
    const auto next = at.Base(StoredKind::Node) + at.block->Count(StoredKind::Node);
    if (next >= storage.Total(StoredKind::Node))
        return MarkdownNoNode;
    auto hint        = at.hint;
    const auto after = Detail::Locate(storage, StoredKind::Node, next, hint);
    return 1u + after.Base(StoredKind::Node) + after.block->firstRoot;
}
MarkdownNode ReadNode(const void* owner, std::size_t index, std::size_t& hint) noexcept
{
    const auto& storage = StorageOf(owner);
    MarkdownNode node;
    if (index == 0u)
    {
        node.block      = storage.document;
        node.identity   = storage.documentIdentity;
        node.firstChild = storage.documentFirstChild;
        return node;
    }
    const auto at        = Detail::Locate(storage, StoredKind::Node, index - 1u, hint);
    const auto& data     = at.block->store->nodes[at.block->nodeFirst + (index - 1u - at.Base(StoredKind::Node))];
    const auto source    = at.Base(StoredKind::Source);
    const auto nodeBase  = 1u + at.Base(StoredKind::Node);
    node.block           = AbsoluteBlock(data.block, source);
    node.identity        = data.identity;
    node.parent          = data.parent == kLocalDocument ? 0u : AbsoluteLink(data.parent, nodeBase);
    node.firstChild      = AbsoluteLink(data.firstChild, nodeBase);
    node.nextSibling     = data.nextSibling == kLocalNextBlock ? NextRoot(storage, at) : AbsoluteLink(data.nextSibling, nodeBase);
    node.lines           = RecordSequence<MarkdownContentLine>(at.block->store->lines.data() + data.lineFirst, data.lineCount, &kLineReader, source);
    node.label           = AbsoluteOptional(data.label, source);
    node.destination     = AbsoluteOptional(data.destination, source);
    node.title           = AbsoluteOptional(data.title, source);
    node.listStart       = data.listStart;
    node.contentIndent   = data.contentIndent;
    node.htmlType        = data.htmlType;
    node.listMarker      = data.listMarker;
    node.tight           = data.tight;
    node.firstInline     = AbsoluteLink(data.firstInline, at.Base(StoredKind::Inline));
    node.alignment       = data.alignment;
    node.task            = data.task;
    node.tableHeader     = data.tableHeader;
    node.frontMatterKind = data.frontMatterKind;
    return node;
}
MarkdownInline ReadInline(const void* owner, std::size_t index, std::size_t& hint) noexcept
{
    const auto at       = Detail::Locate(StorageOf(owner), StoredKind::Inline, index, hint);
    const auto& store   = *at.block->store;
    const auto& data    = store.inlines[at.block->inlineFirst + (index - at.Base(StoredKind::Inline))];
    const auto base     = at.Base(StoredKind::Inline);
    const auto* strings = store.strings.data();
    MarkdownInline item;
    item.kind                = data.kind;
    item.source              = Absolute(data.source, at.Base(StoredKind::Source));
    item.firstChild          = AbsoluteLink(data.firstChild, base);
    item.nextSibling         = AbsoluteLink(data.nextSibling, base);
    item.value               = std::wstring_view(strings + data.valueFirst, data.valueSize);
    item.destination         = std::wstring_view(strings + data.destinationFirst, data.destinationSize);
    item.title               = std::wstring_view(strings + data.titleFirst, data.titleSize);
    item.filteredHtmlOpeners = RecordSequence<std::size_t>(store.openers.data() + data.openerFirst, data.openerCount, &Detail::ContiguousReader<std::size_t>);
    item.wiki                = data.wiki;
    return item;
}
MarkdownLexeme ReadLexeme(const void* owner, std::size_t index, std::size_t& hint) noexcept
{
    const auto at    = Detail::Locate(StorageOf(owner), StoredKind::Lexeme, index, hint);
    const auto& data = at.block->store->lexemes[at.block->lexemeFirst + (index - at.Base(StoredKind::Lexeme))];
    MarkdownLexeme token;
    token.kind        = data.kind;
    token.source      = Absolute(data.source, at.Base(StoredKind::Source));
    token.value       = data.value;
    token.valueLength = data.valueLength;
    return token;
}
MarkdownEmptyLine ReadEmptyLine(const void* owner, std::size_t index, std::size_t& hint) noexcept
{
    const auto at    = Detail::Locate(StorageOf(owner), StoredKind::EmptyLine, index, hint);
    const auto& data = at.block->store->emptyLines[at.block->emptyLineFirst + (index - at.Base(StoredKind::EmptyLine))];
    MarkdownEmptyLine line;
    line.source    = Absolute(data.source, at.Base(StoredKind::Source));
    line.insertion = at.Base(StoredKind::Source) + data.insertion;
    line.owner     = data.owner == kLocalDocument ? 0u : 1u + at.Base(StoredKind::Node) + data.owner;
    line.indent    = data.indent;
    return line;
}
MarkdownDiagnostic ReadDiagnostic(const void* owner, std::size_t index, std::size_t& hint) noexcept
{
    const auto at    = Detail::Locate(StorageOf(owner), StoredKind::Diagnostic, index, hint);
    const auto& data = at.block->store->diagnostics[at.block->diagnosticFirst + (index - at.Base(StoredKind::Diagnostic))];
    MarkdownDiagnostic diagnostic;
    diagnostic.code   = data.code;
    diagnostic.source = Absolute(data.source, at.Base(StoredKind::Source));
    diagnostic.node   = AbsoluteLink(data.node, 1u + at.Base(StoredKind::Node));
    return diagnostic;
}
MarkdownFootnote ReadFootnote(const void* owner, std::size_t index, std::size_t&) noexcept
{
    const auto& storage = StorageOf(owner);
    const auto& data    = storage.footnotes[index];
    MarkdownFootnote footnote;
    footnote.label      = std::wstring_view(storage.footnoteLabels->data() + data.labelFirst, data.labelSize);
    footnote.definition = data.definition;
    footnote.ordinal    = data.ordinal;
    footnote.references =
        RecordSequence<std::size_t>(storage.footnoteReferenceList.data() + data.referenceFirst, data.referenceCount, &Detail::ContiguousReader<std::size_t>);
    return footnote;
}
constexpr Detail::RecordReader<MarkdownBlock> kRootReader{&ReadRoot};
constexpr Detail::RecordReader<MarkdownNode> kNodeReader{&ReadNode};
constexpr Detail::RecordReader<MarkdownInline> kInlineReader{&ReadInline};
constexpr Detail::RecordReader<MarkdownLexeme> kLexemeReader{&ReadLexeme};
constexpr Detail::RecordReader<MarkdownEmptyLine> kEmptyLineReader{&ReadEmptyLine};
constexpr Detail::RecordReader<MarkdownDiagnostic> kDiagnosticReader{&ReadDiagnostic};
constexpr Detail::RecordReader<MarkdownFootnote> kFootnoteReader{&ReadFootnote};
} // namespace

MarkdownSyntax::MarkdownSyntax(std::shared_ptr<const Detail::MarkdownStorage> storage,
                               std::uint64_t revision,
                               MarkdownProfile profile,
                               MarkdownExtensions extensions,
                               std::optional<MarkdownSourceRegion> sourceRegion,
                               std::uint64_t documentIdentity)
    : _storage(std::move(storage)),
      _revision(revision),
      _profile(profile),
      _extensions(extensions),
      _documentIdentity(documentIdentity),
      _sourceRegionRequest(sourceRegion)
{
}
MarkdownSyntax::MarkdownSyntax(std::shared_ptr<const MarkdownSyntax> parsedDataOwner,
                               std::uint64_t revision,
                               MarkdownProfile profile,
                               MarkdownExtensions extensions,
                               std::uint64_t documentIdentity)
    : _revision(revision),
      _profile(profile),
      _extensions(extensions),
      _documentIdentity(documentIdentity),
      _sourceRegionRequest(std::nullopt),
      _parsedDataOwner(std::move(parsedDataOwner))
{
}
const MarkdownSyntax& MarkdownSyntax::ParsedData() const noexcept
{
    return _parsedDataOwner ? *_parsedDataOwner : *this;
}
const Detail::MarkdownStorage& MarkdownSyntax::Storage() const noexcept
{
    return *ParsedData()._storage;
}
TextSequence MarkdownSyntax::Source() const noexcept
{
    const auto& storage = Storage();
    return TextSequence(&storage, storage.Total(StoredKind::Source), &kSourceReader);
}
std::optional<MarkdownSourceRegion> MarkdownSyntax::SourceRegion() const noexcept
{
    if (! _sourceRegionRequest)
        return std::nullopt;
    if (_sourceRegionRequest->kind == MarkdownSourceRegionKind::Inline)
        return _sourceRegionRequest;
    if (SourceRegionNode() == MarkdownNoNode)
        return std::nullopt;
    return MarkdownSourceRegion{Nodes()[SourceRegionNode()].block.source, _sourceRegionRequest->session};
}
std::size_t MarkdownSyntax::SourceRegionNode() const noexcept
{
    return _parsedDataOwner ? MarkdownNoNode : Storage().sourceRegionNode;
}
std::uint64_t MarkdownSyntax::Revision() const noexcept
{
    return _revision;
}
MarkdownProfile MarkdownSyntax::Profile() const noexcept
{
    return _profile;
}
MarkdownExtensions MarkdownSyntax::Extensions() const noexcept
{
    return _extensions;
}
RecordSequence<MarkdownBlock> MarkdownSyntax::Blocks() const noexcept
{
    const auto& storage = Storage();
    return RecordSequence<MarkdownBlock>(&storage, storage.Total(StoredKind::Root), &kRootReader);
}
RecordSequence<MarkdownNode> MarkdownSyntax::Nodes() const noexcept
{
    const auto& storage = Storage();
    return RecordSequence<MarkdownNode>(&storage, storage.Total(StoredKind::Node) + 1u, &kNodeReader);
}
RecordSequence<MarkdownEmptyLine> MarkdownSyntax::EmptyLines() const noexcept
{
    const auto& storage = Storage();
    return RecordSequence<MarkdownEmptyLine>(&storage, storage.Total(StoredKind::EmptyLine), &kEmptyLineReader);
}
std::uint64_t MarkdownSyntax::DocumentIdentity() const noexcept
{
    return _documentIdentity;
}
MarkdownBlockStatistics MarkdownSyntax::BlockStatistics() const noexcept
{
    return Storage().blockStatistics;
}
MarkdownInlineStatistics MarkdownSyntax::InlineStatistics() const noexcept
{
    return Storage().inlineStatistics;
}
RecordSequence<MarkdownLexeme> MarkdownSyntax::Lexemes() const noexcept
{
    const auto& storage = Storage();
    return RecordSequence<MarkdownLexeme>(&storage, storage.Total(StoredKind::Lexeme), &kLexemeReader);
}
RecordSequence<MarkdownInline> MarkdownSyntax::Inlines() const noexcept
{
    const auto& storage = Storage();
    return RecordSequence<MarkdownInline>(&storage, storage.Total(StoredKind::Inline), &kInlineReader);
}
RecordSequence<MarkdownDiagnostic> MarkdownSyntax::Diagnostics() const noexcept
{
    const auto& storage = Storage();
    return RecordSequence<MarkdownDiagnostic>(&storage, storage.Total(StoredKind::Diagnostic), &kDiagnosticReader);
}
RecordSequence<MarkdownFootnote> MarkdownSyntax::Footnotes() const noexcept
{
    const auto& storage = Storage();
    return RecordSequence<MarkdownFootnote>(&storage, storage.footnotes.size(), &kFootnoteReader);
}
RecordSequence<MarkdownFootnoteReference> MarkdownSyntax::FootnoteReferences() const noexcept
{
    const auto& references = Storage().footnoteReferences;
    return RecordSequence<MarkdownFootnoteReference>(references.data(), references.size(), &Detail::ContiguousReader<MarkdownFootnoteReference>);
}
std::optional<MarkdownFootnoteReference> MarkdownSyntax::FootnoteReferenceFor(std::size_t inlineNode) const noexcept
{
    const auto& references = Storage().footnoteReferences;
    const auto found =
        std::lower_bound(references.begin(), references.end(), inlineNode, [](const auto& reference, auto wanted) { return reference.inlineNode < wanted; });
    if (found != references.end() && found->inlineNode == inlineNode)
        return *found;
    return std::nullopt;
}
SourceResult MarkdownSyntax::TrySlice(MarkdownRange range, std::wstring& buffer, std::wstring_view& output) const noexcept
{
    const auto& storage = Storage();
    if (range.first > range.last || range.last > storage.Total(StoredKind::Source))
        return SourceResult::InvalidRange;
    std::size_t hint{};
    if (ReadPiece(&storage, range.first, range.last, output, hint))
        return SourceResult::Success;
    // Across stored pieces: assembled in the caller's buffer (the one allocation of this call).
    try
    {
        output = ReadSlice(&storage, range.first, range.last, buffer, hint);
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation((range.last - range.first) * sizeof(wchar_t));
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
    return SourceResult::Success;
}
SourceResult MarkdownSyntax::TryLexemeValue(std::size_t index, std::wstring_view& output) const noexcept
{
    const auto& storage = Storage();
    if (index >= storage.Total(StoredKind::Lexeme))
        return SourceResult::InvalidRange;
    std::size_t hint{};
    const auto at     = Detail::Locate(storage, StoredKind::Lexeme, index, hint);
    const auto& token = at.block->store->lexemes[at.block->lexemeFirst + (index - at.Base(StoredKind::Lexeme))];
    if (token.kind == MarkdownLexemeKind::Text)
    {
        // A lexeme never crosses a line, so it lies in its block: a view of the block's text.
        if (token.source.first > token.source.last || token.source.last > at.block->Count(StoredKind::Source))
            return SourceResult::InvalidRange;
        output = std::wstring_view(TextOf(at) + token.source.first, token.source.last - token.source.first);
        return SourceResult::Success;
    }
    if (token.valueLength > token.value.size())
        return SourceResult::InvalidRange;
    output = std::wstring_view(token.value.data(), token.valueLength);
    return SourceResult::Success;
}
SourceResult MarkdownSyntax::TryLexemeSourceAnchor(std::size_t index, std::size_t valueOffset, bool trailing, std::size_t& output) const noexcept
{
    std::wstring_view value;
    if (TryLexemeValue(index, value) != SourceResult::Success)
        return SourceResult::InvalidRange;
    const auto token  = Lexemes()[index];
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
    const auto& storage = Storage();
    if (range.first > range.last || range.last > storage.Total(StoredKind::Source))
        Failure::FailContract(E_INVALIDARG);
    // Inside one top-level block: the root partition entry holding range.first also holds range.last.
    std::wstring_view view;
    std::size_t hint{};
    if (! ReadPiece(&storage, range.first, range.last, view, hint))
        Failure::FailContract(E_BOUNDS);
    return view;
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

// ---------------------------------------------------------------------------------------------------------------------
// Parsing (plan items W7.2 and W7.1). A parse reads one window of the new revision's text: the whole text, or, after an edit,
// the stored blocks the edit touched (moved back to a block the recognizer began with nothing open, and forward until the new
// parse again has nothing open where an old block began with nothing open). Its blocks replace those; every other block of
// the previous publication is shared, by pointer, with its absolute bases shifted in the index.
namespace
{
// Appends the publication's units [first, last) to output, piece by piece.
void AppendStored(const MarkdownStorage& storage, std::size_t first, std::size_t last, std::wstring& output)
{
    std::size_t hint{};
    for (auto at = first; at < last;)
    {
        const auto block = Detail::Locate(storage, StoredKind::Source, at, hint);
        const auto end   = (std::min)(last, block.Base(StoredKind::Source) + block.block->Count(StoredKind::Source));
        output.append(TextOf(block) + (at - block.Base(StoredKind::Source)), end - at);
        at = end;
    }
}
// The block with ordinal `ordinal`.
LocatedBlock BlockAt(const MarkdownStorage& storage, std::size_t ordinal) noexcept
{
    std::size_t hint{};
    return Detail::Locate(storage, StoredKind::Block, ordinal, hint);
}
// The ordinal of the block holding unit `offset`; the last block for the end of the text.
std::size_t BlockOrdinalAt(const MarkdownStorage& storage, std::size_t offset) noexcept
{
    if (offset >= storage.Total(StoredKind::Source))
        return storage.blockCount - 1u;
    std::size_t hint{};
    return Detail::Locate(storage, StoredKind::Source, offset, hint).Base(StoredKind::Block);
}
// The store that owns a block, from the leaf that holds it.
std::shared_ptr<const Detail::MarkdownBlockStore> OwnerOf(const Detail::IndexLeaf& leaf, const Detail::StoredBlock* block) noexcept
{
    for (const auto& owner : leaf.owners)
        if (owner.get() == block->store)
            return owner;
    Failure::FailContract(E_UNEXPECTED);
}
} // namespace

// The text of a new revision: one string, or the previous publication with one tracked edit window.
struct MarkdownNewSource
{
    MarkdownNewSource() : flat(0u, L' '), edit(0u, L' ')
    {
    }
    std::wstring flat;
    const std::wstring* flatAt{}; // where flat went when a full parse took it as its text
    bool composed{};
    std::shared_ptr<const MarkdownSyntax> previous; // the composed text's base
    TextSequence previousText;
    std::wstring edit;
    std::size_t begin{}, previousEnd{}, currentEnd{}, length{};
    const std::wstring& Flat() const noexcept
    {
        return flatAt ? *flatAt : flat;
    }
    std::size_t size() const noexcept
    {
        return composed ? length : Flat().size();
    }
    wchar_t operator[](std::size_t at) const noexcept
    {
        if (! composed)
            return Flat()[at];
        if (at < begin)
            return previousText[at];
        if (at < currentEnd)
            return edit[at - begin];
        return previousText[at - currentEnd + previousEnd];
    }
    void Append(std::wstring& output, std::size_t first, std::size_t last) const
    {
        if (! composed)
        {
            output.append(Flat(), first, last - first);
            return;
        }
        const auto& storage = Detail::MarkdownSyntaxAccess::Storage(*previous);
        if (first < begin)
            AppendStored(storage, first, (std::min)(last, begin), output);
        if (last > begin && first < currentEnd)
        {
            const auto from = (std::max)(first, begin), to = (std::min)(last, currentEnd);
            output.append(edit, from - begin, to - from);
        }
        if (last > currentEnd)
        {
            const auto from = (std::max)(first, currentEnd);
            AppendStored(storage, from - currentEnd + previousEnd, last - currentEnd + previousEnd, output);
        }
    }
    bool Equals(const MarkdownSyntax& syntax) const noexcept
    {
        const auto other = syntax.Source();
        if (other.size() != size())
            return false;
        if (composed && previous.get() == &syntax)
        {
            // The same base: only the window can differ.
            for (auto at = begin; at < currentEnd; ++at)
                if (edit[at - begin] != other[at])
                    return false;
            return true;
        }
        for (std::size_t at = 0u; at < size(); ++at)
            if ((*this)[at] != other[at])
                return false;
        return true;
    }
    bool Equals(const MarkdownNewSource& other) const noexcept
    {
        if (other.size() != size())
            return false;
        for (std::size_t at = 0u; at < size(); ++at)
            if ((*this)[at] != other[at])
                return false;
        return true;
    }
};

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4626 5027)
struct MarkdownParser::Preparation
{
    Preparation()
        : text(0u, L' '),
          roots(0u),
          rootNodes(0u),
          lexemes(0u),
          nodes(0u),
          emptyLines(0u),
          inlines(0u),
          diagnostics(0u),
          footnotes(0u),
          footnoteReferences(0u),
          cleanStarts(0u),
          oldGap(0u),
          pairing(0u),
          pairingScratch(0u),
          newBlocks(0u)
    {
    }
    // The request.
    std::uint64_t revision{};
    MarkdownProfile profile{};
    MarkdownExtensions extensions{};
    std::optional<MarkdownSourceRegion> sourceRegion;
    std::optional<SourceChangeRange> change;
    std::optional<SourceSnapshot> snapshot;
    MarkdownNewSource source;
    std::uint64_t documentIdentity{}, nextIdentity = 1u;
    std::shared_ptr<const MarkdownSyntax> previous;

    // The window: [ws, oldEnd) of the previous text, [ws, newEnd) of the new one, replacing old blocks [oldBlockFirst,
    // oldBlockEnd). A full parse is the window of the whole text.
    bool window{};
    std::size_t ws{}, oldEnd{}, newEnd{}, oldBlockFirst{}, oldBlockEnd{};
    bool documentEnd = true;
    std::size_t commonFirst{}, commonOldEnd{}, commonNewEnd{}, reuseFirst{}, reuseOldEnd{}, reuseNewEnd{};
    bool discardOldIdentities{};

    // Staging, in the parsed text's coordinates.
    std::wstring text;
    std::optional<std::wstring> blockSourceStorage;
    std::wstring_view blockSource;
    std::vector<MarkdownBlock> roots;
    std::vector<std::size_t> rootNodes; // the node of each root entry, or MarkdownNoNode for trivia
    std::vector<MarkdownLexeme> lexemes;
    std::vector<Detail::MarkdownNodeStaging> nodes;
    std::vector<MarkdownEmptyLine> emptyLines;
    std::vector<Detail::MarkdownInlineStaging> inlines;
    std::vector<MarkdownDiagnostic> diagnostics;
    std::vector<Detail::MarkdownFootnoteStaging> footnotes;
    std::vector<MarkdownFootnoteReference> footnoteReferences;
    std::vector<std::size_t> cleanStarts; // line starts at which nothing was open
    std::optional<Detail::MarkdownBlocks> blocks;
    std::optional<Detail::MarkdownInlines> inlinePass;
    MarkdownBlockStatistics blockStatistics;
    MarkdownInlineStatistics inlineStatistics;
    std::size_t sourceRegionNode = MarkdownNoNode;

    std::size_t cursor{}, lineFirst{}, lexicalCursor{}, literalFirst{}, rootCursor{}, rootNode = MarkdownNoNode;
    bool blocksComplete{}, rootsComplete{}, lexemesComplete{}, inlinesComplete{}, identitiesComplete{}, assembled{};

    // Identity pairing against the previous parse's nodes of the window (W7.1 commit 1): one gap of old indices. A gap whose
    // old nodes are in source order is searched by bisection over the old nodes themselves; any other gap is searched through
    // its pairing index (PairingIndexUnit), so the pairing reads O((old + new) log old) old nodes in any order.
    RecordSequence<MarkdownNode> oldNodes;
    struct OldGap
    {
        std::size_t first{}, last{};
        bool ordered = true;
    };
    struct PairingEntry
    {
        std::size_t start{}, index{};
    };
    std::vector<bool> oldGap;
    std::vector<PairingEntry> pairing, pairingScratch;
    OldGap gap;
    std::size_t oldIndexCursor{}, identityCursor{}, previousOldStart{};
    std::size_t pairingWidth{}, pairingRun{}, pairingLeft{}, pairingRight{}, pairingOut{};
    bool pairingIndexed{};

    // Assembly.
    struct NewBlock
    {
        std::uint32_t entryFirst{}, entryLast{}, nodeFirst{}, nodeLast{}, inlineFirst{}, inlineLast{};
        std::uint32_t lexemeFirst{}, lexemeLast{}, emptyFirst{}, emptyLast{}, diagnosticFirst{}, diagnosticLast{}, sourceFirst{}, sourceLast{};
        std::uint32_t retiredShells{};
    };
    std::vector<NewBlock> newBlocks;
    std::shared_ptr<Detail::MarkdownBlockStore> store;
    // The blocks this parse built, each with the store that owns it (W7.1 text retention: in a window parse a block keeps
    // the window's buffer only if it uses at least half of it; every other block gets a store of its own).
    std::vector<std::pair<const Detail::StoredBlock*, std::shared_ptr<const Detail::MarkdownBlockStore>>> built =
        std::vector<std::pair<const Detail::StoredBlock*, std::shared_ptr<const Detail::MarkdownBlockStore>>>(0u);
    std::size_t assembleCursor{};
    bool partitioned{};
    std::shared_ptr<MarkdownSyntax> published;

    // -----------------------------------------------------------------------------------------------------------------
    // Set-up
    const MarkdownStorage* Old() const noexcept
    {
        return previous ? &previous->Storage() : nullptr;
    }
    void SetPrevious(std::shared_ptr<const MarkdownSyntax> old)
    {
        previous = std::move(old);
        if (previous && previous->Profile() != profile)
            previous.reset();
        if (previous)
            oldNodes = previous->Nodes();
        if (! previous)
        {
            Full(false);
            return;
        }
        const auto oldText     = previous->Source();
        const auto correlation = Detail::CorrelateMarkdownSource(
            oldText.size(), source.size(), change, [&](std::size_t at) noexcept { return oldText[at]; }, [&](std::size_t at) noexcept { return source[at]; });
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
            while (reuseFirst < reuseOldEnd && reuseFirst < reuseNewEnd && oldText[reuseFirst] == source[reuseFirst])
                ++reuseFirst;
            while (reuseOldEnd > reuseFirst && reuseNewEnd > reuseFirst && oldText[reuseOldEnd - 1u] == source[reuseNewEnd - 1u])
            {
                --reuseOldEnd;
                --reuseNewEnd;
            }
        }
        const bool shareable = envelope && previous->Storage().shareable && previous->Extensions() == extensions && ! previous->_sourceRegionRequest &&
                               ! sourceRegion && ! previous->_parsedDataOwner;
        if (shareable)
            ChooseWindow();
        else
            Full(false);
    }
    // The whole text in one window. restart: a window parse found a document-wide dependency changed (counted).
    void Full(bool restart)
    {
        window        = false;
        ws            = 0u;
        oldEnd        = previous ? previous->Source().size() : 0u;
        newEnd        = source.size();
        oldBlockFirst = 0u;
        oldBlockEnd   = previous ? previous->Storage().blockCount : 0u;
        documentEnd   = true;
        if (restart)
        {
            ++::DxUi::Detail::Work().rich.markdownInlineFullReparses;
            ResetStaging();
        }
        if (! source.composed && ! restart && ! source.flatAt)
        {
            text.swap(source.flat); // The request's own string becomes the parsed text: it is copied once.
            source.flatAt = &text;
        }
        else
        {
            text.clear();
            text.reserve(source.size());
            source.Append(text, 0u, source.size());
        }
        ::DxUi::Detail::Work().rich.markdownSourceUnitsCopied += text.size();
        if (previous)
        {
            gap            = {1u, oldNodes.size()};
            oldIndexCursor = gap.first;
        }
        StartRecognizers();
    }
    void ChooseWindow()
    {
        const auto& old     = previous->Storage();
        const auto oldText  = previous->Source();
        const auto oldSize  = oldText.size();
        auto first          = BlockOrdinalAt(old, reuseFirst);
        const auto crlfJoin = [&](std::size_t start) noexcept
        { return start > 0u && start < source.size() && oldText[start - 1u] == L'\r' && source[start] == L'\n'; };
        for (;;)
        {
            const auto block = BlockAt(old, first);
            if (first == 0u || (block.block->clean && ! crlfJoin(block.Base(StoredKind::Source))))
                break;
            --first;
        }
        const auto q    = reuseOldEnd > reuseFirst ? reuseOldEnd - 1u : reuseFirst;
        auto last       = (std::max)(BlockOrdinalAt(old, q), first);
        const auto tail = BlockAt(old, last);
        window          = true;
        ws              = BlockAt(old, first).Base(StoredKind::Source);
        oldEnd          = tail.Base(StoredKind::Source) + tail.block->Count(StoredKind::Source);
        oldBlockFirst   = first;
        oldBlockEnd     = last + 1u;
        // Blocks of no length after the text's end (a zero-span root) go with the window that reaches the end.
        if (oldEnd == oldSize)
            oldBlockEnd = old.blockCount;
        documentEnd = oldBlockEnd == old.blockCount;
        if (documentEnd)
            oldEnd = oldSize;
        newEnd = oldEnd - reuseOldEnd + reuseNewEnd;
        text.reserve(newEnd - ws);
        source.Append(text, ws, newEnd);
        ::DxUi::Detail::Work().rich.markdownSourceUnitsCopied += text.size();
        // A CR at the window's end followed by an LF after it is one line ending: never cut between them.
        while (! documentEnd && ! text.empty() && text.back() == L'\r' && oldText[oldEnd] == L'\n')
            ExtendText();
        gap            = {OldNodeFirst(), OldNodeEnd()};
        oldIndexCursor = gap.first;
        StartRecognizers();
    }
    // The window grows by the next old block.
    void ExtendText()
    {
        const auto& old   = previous->Storage();
        const auto next   = BlockAt(old, oldBlockEnd);
        const auto length = next.block->Count(StoredKind::Source);
        AppendStored(old, oldEnd, oldEnd + length, text);
        ::DxUi::Detail::Work().rich.markdownSourceUnitsCopied += length;
        oldEnd += length;
        newEnd += length;
        ++oldBlockEnd;
        if (oldEnd == previous->Source().size())
            oldBlockEnd = old.blockCount;
        documentEnd = oldBlockEnd == old.blockCount;
    }
    void ResetStaging()
    {
        blocks.reset();
        inlinePass.reset();
        roots.clear();
        rootNodes.clear();
        lexemes.clear();
        nodes.clear();
        emptyLines.clear();
        inlines.clear();
        diagnostics.clear();
        footnotes.clear();
        footnoteReferences.clear();
        cleanStarts.clear();
        oldGap.clear();
        pairing.clear();
        pairingScratch.clear();
        pairingWidth = pairingRun = pairingLeft = pairingRight = pairingOut = 0u;
        pairingIndexed                                                      = false;
        gap                                                                 = {};
        oldIndexCursor = identityCursor = 0u;
        cursor = lineFirst = lexicalCursor = literalFirst = rootCursor = 0u;
        rootNode                                                       = MarkdownNoNode;
        blocksComplete = rootsComplete = lexemesComplete = inlinesComplete = identitiesComplete = false;
        sourceRegionNode                                                                        = MarkdownNoNode;
    }
    void StartRecognizers()
    {
        // A source-region request masks an inline envelope before block parsing (full parses only).
        blockSourceStorage.reset();
        if (sourceRegion && sourceRegion->kind == MarkdownSourceRegionKind::Inline)
        {
            std::wstring masked(text);
            std::fill(masked.begin() + static_cast<std::ptrdiff_t>(sourceRegion->source.first),
                      masked.begin() + static_cast<std::ptrdiff_t>(sourceRegion->source.last),
                      L'x');
            // A deleted object between delimiter runs must not turn its containing
            // paragraph into a thematic break before inline parsing.
            const auto range = sourceRegion->source;
            if (range.first == range.last && ! masked.empty())
            {
                const auto before = range.first ? masked.find_last_of(L"\r\n", range.first - 1u) : std::wstring::npos;
                const auto first  = before == std::wstring::npos ? 0u : before + 1u;
                const auto after  = masked.find_first_of(L"\r\n", range.first);
                const auto last   = after == std::wstring::npos ? masked.size() : after;
                const auto line   = std::wstring_view(masked).substr(first, last - first);
                if (line.size() >= 3u && line.find_first_not_of(L"*_ -\t") == std::wstring_view::npos && range.first < last)
                    masked[range.first] = L'x';
            }
            blockSourceStorage = std::move(masked);
        }
        blockSource = blockSourceStorage ? std::wstring_view(*blockSourceStorage) : std::wstring_view(text);
        blocks.emplace(blockSource,
                       profile,
                       nodes,
                       emptyLines,
                       extensions,
                       sourceRegion && sourceRegion->kind == MarkdownSourceRegionKind::Block ? sourceRegion : std::nullopt,
                       sourceRegion && sourceRegion->kind == MarkdownSourceRegionKind::Inline && text.empty(),
                       false);
        blocks->SetDocumentStart(ws == 0u);
        blocks->ReserveEmptyLines(LineBreaks(blockSource, 0u, blockSource.size()) + 1u);
        inlinePass.emplace(sourceRegion && sourceRegion->kind == MarkdownSourceRegionKind::Inline && sourceRegion->source.first == sourceRegion->source.last
                               ? std::wstring_view(text)
                               : blockSource,
                           std::wstring_view(text),
                           sourceRegion,
                           profile,
                           extensions,
                           nodes,
                           inlines,
                           footnotes,
                           footnoteReferences,
                           diagnostics,
                           CharacterReference);
    }

    // -----------------------------------------------------------------------------------------------------------------
    // Block pass
    bool CutHolds() const noexcept
    {
        const auto next = BlockAt(previous->Storage(), oldBlockEnd);
        return blocks->NothingOpen() && next.block->clean && ((newEnd == 0u) == (oldEnd == 0u));
    }
    void ScanBlockUnit()
    {
        if (blocks->AdvanceTableCell())
            return;
        if (cursor == lineFirst && blocks->NothingOpen() && (cleanStarts.empty() || cleanStarts.back() != cursor))
            cleanStarts.push_back(cursor);
        const auto& scanned = blockSource;
        if (cursor == scanned.size())
        {
            if (! documentEnd && (lineFirst < cursor || ! CutHolds()))
            {
                // The last line runs on into the next block, or the next block would not parse as it did: take it in.
                ExtendText();
                while (! documentEnd && ! text.empty() && text.back() == L'\r' && previous->Source()[oldEnd] == L'\n')
                    ExtendText();
                blockSource = text;
                blocks->Rebind(blockSource);
                inlinePass->Rebind(blockSource, blockSource);
                gap.last = OldNodeEnd();
                return;
            }
            if (lineFirst < cursor)
            {
                blocks->Line(lineFirst, cursor, cursor);
                lineFirst = cursor;
                return; // A final row's generated cells must finish before compaction.
            }
            blocks->Finish(documentEnd);
            blockStatistics = blocks->Statistics();
            rootNode        = nodes[0].firstChild;
            blocksComplete  = true;
            return;
        }
        const auto character = scanned[cursor++];
        ++::DxUi::Detail::Work().rich.markdownBlockUnitsScanned;
        if (character == L'\r' || character == L'\n')
        {
            const auto bodyEnd = cursor - 1u;
            if (character == L'\r' && cursor < scanned.size() && scanned[cursor] == L'\n')
            {
                ++cursor;
                ++::DxUi::Detail::Work().rich.markdownBlockUnitsScanned;
            }
            blocks->Line(lineFirst, bodyEnd, cursor);
            lineFirst = cursor;
        }
    }
    void RootUnit()
    {
        if (rootNode != MarkdownNoNode && rootCursor == nodes[rootNode].block.source.first)
        {
            roots.push_back(nodes[rootNode].block);
            rootNodes.push_back(rootNode);
            rootCursor = roots.back().source.last;
            rootNode   = nodes[rootNode].nextSibling;
        }
        else if (rootCursor < text.size())
        {
            const auto first = rootCursor;
            do
            {
                ++rootCursor;
            } while (rootCursor < text.size() && text[rootCursor - 1u] != L'\r' && text[rootCursor - 1u] != L'\n');
            if (text[rootCursor - 1u] == L'\r' && rootCursor < text.size() && text[rootCursor] == L'\n')
                ++rootCursor;
            auto bodyEnd = rootCursor;
            while (bodyEnd > first && (text[bodyEnd - 1u] == L'\r' || text[bodyEnd - 1u] == L'\n'))
                --bodyEnd;
            ::DxUi::Detail::Work().rich.markdownRootTriviaUnitsScanned += rootCursor - first;
            roots.push_back({MarkdownBlockKind::BlankLine, {first, rootCursor}, {first, bodyEnd}});
            rootNodes.push_back(MarkdownNoNode);
        }
        else
        {
            // A root may be empty (a source region's zero-span leaf): it is still an entry.
            while (rootNode != MarkdownNoNode)
            {
                roots.push_back(nodes[rootNode].block);
                rootNodes.push_back(rootNode);
                rootNode = nodes[rootNode].nextSibling;
            }
            rootsComplete = true;
            if (window && ! WindowDefinitionsUnchanged())
            {
                Full(true);
                return;
            }
            if (window)
                UseDocumentDefinitions();
        }
    }
    // -----------------------------------------------------------------------------------------------------------------
    // Document-wide definitions (W7.1). A window parse resolves links and footnotes with the document's definitions; it is
    // valid only if the window defines exactly what the old window did, in the same order.
    std::size_t OldNodeFirst() const noexcept
    {
        return oldBlockFirst < previous->Storage().blockCount ? 1u + BlockAt(previous->Storage(), oldBlockFirst).Base(StoredKind::Node)
                                                              : 1u + previous->Storage().Total(StoredKind::Node);
    }
    std::size_t OldNodeEnd() const noexcept
    {
        return oldBlockEnd < previous->Storage().blockCount ? 1u + BlockAt(previous->Storage(), oldBlockEnd).Base(StoredKind::Node)
                                                            : 1u + previous->Storage().Total(StoredKind::Node);
    }
    std::size_t OldInlineFirst() const noexcept
    {
        return oldBlockFirst < previous->Storage().blockCount ? BlockAt(previous->Storage(), oldBlockFirst).Base(StoredKind::Inline)
                                                              : previous->Storage().Total(StoredKind::Inline);
    }
    std::size_t OldInlineEnd() const noexcept
    {
        return oldBlockEnd < previous->Storage().blockCount ? BlockAt(previous->Storage(), oldBlockEnd).Base(StoredKind::Inline)
                                                            : previous->Storage().Total(StoredKind::Inline);
    }
    std::wstring_view NewText(MarkdownRange range) const noexcept
    {
        return std::wstring_view(text).substr(range.first, range.last - range.first);
    }
    bool WindowDefinitionsUnchanged() const
    {
        // Reference and footnote definitions of the old window, in node order, against the new window's.
        std::vector<std::size_t> oldDefinitions(0u), newDefinitions(0u);
        const auto nodesOld = previous->Nodes();
        for (auto index = OldNodeFirst(); index < OldNodeEnd(); ++index)
        {
            const auto kind = nodesOld[index].block.kind;
            if (kind == MarkdownBlockKind::ReferenceDefinition || kind == MarkdownBlockKind::FootnoteDefinition)
                oldDefinitions.push_back(index);
        }
        for (std::size_t index = 1u; index < nodes.size(); ++index)
            if (nodes[index].block.kind == MarkdownBlockKind::ReferenceDefinition || nodes[index].block.kind == MarkdownBlockKind::FootnoteDefinition)
                newDefinitions.push_back(index);
        if (oldDefinitions.size() != newDefinitions.size())
            return false;
        for (std::size_t at = 0u; at < oldDefinitions.size(); ++at)
        {
            const auto old   = nodesOld[oldDefinitions[at]];
            const auto& node = nodes[newDefinitions[at]];
            if (old.block.kind != node.block.kind)
                return false;
            if (node.block.kind == MarkdownBlockKind::FootnoteDefinition)
            {
                if (previous->SliceInBlock(old.label) != NewText(node.label))
                    return false;
                continue;
            }
            const auto oldStart = old.block.source.first, newStart = node.block.source.first;
            const auto same = [&](MarkdownRange a, MarkdownRange b)
            { return a.first - oldStart == b.first - newStart && a.last - oldStart == b.last - newStart; };
            if (previous->SliceInBlock(old.block.source) != NewText(node.block.source) || ! same(old.label, node.label) ||
                ! same(old.destination, node.destination) || ! same(old.title, node.title))
                return false;
        }
        return true;
    }
    void UseDocumentDefinitions()
    {
        const auto& old = previous->Storage();
        std::vector<std::wstring_view> labels(0u);
        for (const auto& footnote : old.footnotes)
            labels.push_back(std::wstring_view(old.footnoteLabels->data() + footnote.labelFirst, footnote.labelSize));
        inlinePass->UseDocumentDefinitions(*old.references, labels);
    }
    // The footnote references of the old window and of the new one: inline index, raw spelling and the window footnote
    // definition (by order) that encloses it, in inline order.
    struct WindowReference
    {
        std::size_t inlineNode{};
        std::wstring_view raw;
        std::size_t definition = MarkdownNoNode;
    };
    std::vector<WindowReference> OldWindowReferences() const
    {
        std::vector<WindowReference> found(0u);
        const auto nodesOld   = previous->Nodes();
        const auto inlinesOld = previous->Inlines();
        std::vector<std::size_t> definitions(0u), stack(0u);
        for (auto index = OldNodeFirst(); index < OldNodeEnd(); ++index)
        {
            const auto node = nodesOld[index];
            if (node.block.kind == MarkdownBlockKind::FootnoteDefinition)
                definitions.push_back(index);
            if (node.firstInline == MarkdownNoNode)
                continue;
            auto enclosing = MarkdownNoNode;
            for (auto parent = node.parent; parent != MarkdownNoNode && parent != 0u; parent = nodesOld[parent].parent)
                if (nodesOld[parent].block.kind == MarkdownBlockKind::FootnoteDefinition)
                {
                    enclosing = static_cast<std::size_t>(std::find(definitions.begin(), definitions.end(), parent) - definitions.begin());
                    break;
                }
            stack.assign(1u, node.firstInline);
            while (! stack.empty())
            {
                const auto at = stack.back();
                stack.pop_back();
                const auto item = inlinesOld[at];
                if (item.kind == MarkdownInlineKind::FootnoteReference)
                    found.push_back({at, item.value, enclosing});
                if (item.nextSibling != MarkdownNoNode)
                    stack.push_back(item.nextSibling);
                if (item.firstChild != MarkdownNoNode)
                    stack.push_back(item.firstChild);
            }
        }
        std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.inlineNode < b.inlineNode; });
        return found;
    }
    std::vector<WindowReference> NewWindowReferences() const
    {
        std::vector<WindowReference> found(0u);
        std::vector<std::size_t> definitions(0u), stack(0u);
        for (std::size_t index = 1u; index < nodes.size(); ++index)
        {
            const auto& node = nodes[index];
            if (node.block.kind == MarkdownBlockKind::FootnoteDefinition)
                definitions.push_back(index);
            if (node.firstInline == MarkdownNoNode)
                continue;
            auto enclosing = MarkdownNoNode;
            for (auto parent = node.parent; parent != MarkdownNoNode && parent != 0u; parent = nodes[parent].parent)
                if (nodes[parent].block.kind == MarkdownBlockKind::FootnoteDefinition)
                {
                    enclosing = static_cast<std::size_t>(std::find(definitions.begin(), definitions.end(), parent) - definitions.begin());
                    break;
                }
            stack.assign(1u, node.firstInline);
            while (! stack.empty())
            {
                const auto at = stack.back();
                stack.pop_back();
                const auto& item = inlines[at];
                if (item.kind == MarkdownInlineKind::FootnoteReference)
                    found.push_back({at, item.value, enclosing});
                if (item.nextSibling != MarkdownNoNode)
                    stack.push_back(item.nextSibling);
                if (item.firstChild != MarkdownNoNode)
                    stack.push_back(item.firstChild);
            }
        }
        std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.inlineNode < b.inlineNode; });
        return found;
    }
    std::vector<WindowReference> oldReferences = std::vector<WindowReference>(0u), newReferences = std::vector<WindowReference>(0u);
    bool WindowReferencesUnchanged()
    {
        oldReferences = OldWindowReferences();
        newReferences = NewWindowReferences();
        if (oldReferences.size() != newReferences.size())
            return false;
        for (std::size_t at = 0u; at < oldReferences.size(); ++at)
            if (oldReferences[at].raw != newReferences[at].raw || oldReferences[at].definition != newReferences[at].definition)
                return false;
        // Duplicate definitions in the window keep their status (the label set is unchanged): re-derive their diagnostics.
        const auto& old     = previous->Storage();
        const auto nodesOld = previous->Nodes();
        std::size_t ordinal = 0u;
        for (auto index = OldNodeFirst(); index < OldNodeEnd(); ++index)
        {
            if (nodesOld[index].block.kind != MarkdownBlockKind::FootnoteDefinition)
                continue;
            const bool first = std::ranges::any_of(old.footnotes, [&](const auto& footnote) { return footnote.definition == index; });
            std::size_t seen = 0u, node = MarkdownNoNode;
            for (std::size_t candidate = 1u; candidate < nodes.size(); ++candidate)
                if (nodes[candidate].block.kind == MarkdownBlockKind::FootnoteDefinition && seen++ == ordinal)
                {
                    node = candidate;
                    break;
                }
            if (! first && node != MarkdownNoNode)
                diagnostics.push_back({MarkdownDiagnosticCode::DuplicateFootnoteDefinition, nodes[node].label, node});
            ++ordinal;
        }
        return true;
    }

    // -----------------------------------------------------------------------------------------------------------------
    // Lexemes
    void FlushLiteral(std::size_t end)
    {
        if (literalFirst < end)
            lexemes.push_back({MarkdownLexemeKind::Text, {literalFirst, end}});
    }
    void ScanLexicalUnit()
    {
        const auto& lexed = text;
        if (lexicalCursor == lexed.size())
        {
            FlushLiteral(lexicalCursor);
            lexemesComplete = true;
            return;
        }
        const auto first     = lexicalCursor;
        const auto character = lexed[first];
        MarkdownLexeme token;
        if (character == L'&' && CharacterReference(lexed, first, token))
            lexicalCursor = token.source.last;
        else if (character == L'\\' && first + 1u < lexed.size() && Punctuation(lexed[first + 1u]))
        {
            lexicalCursor += 2u;
            token = {MarkdownLexemeKind::EscapedPunctuation, {first, lexicalCursor}};
            AppendScalar(token, lexed[first + 1u]);
        }
        else if (character == L'\r' || character == L'\n' || character == L'\0')
        {
            ++lexicalCursor;
            if (character == L'\r' && lexicalCursor < lexed.size() && lexed[lexicalCursor] == L'\n')
                ++lexicalCursor;
            token = {character == L'\0' ? MarkdownLexemeKind::NulReplacement : MarkdownLexemeKind::LineEnding, {first, lexicalCursor}};
            AppendScalar(token, character == L'\0' ? 0xfffdu : static_cast<std::uint32_t>(L'\n'));
        }
        else
        {
            lexicalCursor = StepToNextCodePoint(lexed, first);
            ::DxUi::Detail::Work().rich.markdownLexicalUnitsScanned += lexicalCursor - first;
            return;
        }
        ::DxUi::Detail::Work().rich.markdownLexicalUnitsScanned += lexicalCursor - first;
        FlushLiteral(first);
        lexemes.push_back(token);
        literalFirst = lexicalCursor;
    }

    // -----------------------------------------------------------------------------------------------------------------
    // Identities
    // The first unconsumed old node of the window, in old index order, with this parent identity, source range and kind;
    // MarkdownNoNode when none. A gap in source order is bisected by source start; any other through its pairing index.
    std::size_t FindOldTwin(std::uint64_t parentIdentity, std::size_t first, std::size_t last, MarkdownBlockKind kind) const noexcept
    {
        const auto chosen = SearchOldTwin(parentIdentity, first, last, kind);
        if (const auto observer = Detail::markdownParseObserverForTest)
            observer->TwinChosen({&oldNodes, gap.first, gap.last, gap.ordered, &oldGap, parentIdentity, first, last, kind, chosen});
        return chosen;
    }
    // The pairing index of a gap out of source order (W7.1): its old indices sorted by (source start, old index), so that a
    // search bisects it and then reads forward over the old nodes with that start, which yields the first in old index order.
    // Built over units: each unit reads at most kPairingReadsPerUnit old nodes into it, then a bottom-up merge sort moves at
    // most kPairingMovesPerUnit entries per unit, so no unit grows with the gap. Its two vectors are scratch of this
    // preparation, allocated only for such a gap.
    static constexpr std::size_t kPairingReadsPerUnit = 16u, kPairingMovesPerUnit = 64u;
    static bool PairingBefore(const PairingEntry& a, const PairingEntry& b) noexcept
    {
        return a.start < b.start || (a.start == b.start && a.index < b.index);
    }
    void StartPairingRun(std::size_t run) noexcept
    {
        pairingRun   = run;
        pairingLeft  = run;
        pairingRight = (std::min)(run + pairingWidth, gap.last - gap.first);
        pairingOut   = run;
    }
    void StartPairingPass(std::size_t width) noexcept
    {
        pairingWidth   = width;
        pairingIndexed = width >= gap.last - gap.first;
        StartPairingRun(0u);
    }
    void PairingIndexUnit()
    {
        const auto count = gap.last - gap.first;
        if (pairing.size() < count)
        {
            if (pairing.empty())
            {
                pairing.reserve(count);
                pairingScratch.reserve(count);
            }
            for (std::size_t step = 0u; step < kPairingReadsPerUnit && pairing.size() < count; ++step)
            {
                const auto index = gap.first + pairing.size();
                const PairingEntry entry{ReadOld(index).block.source.first, index};
                pairing.push_back(entry);
                pairingScratch.push_back(entry);
                ++::DxUi::Detail::Work().rich.identityMapNodes;
            }
            if (pairing.size() == count)
                StartPairingPass(1u);
            return;
        }
        for (std::size_t step = 0u; step < kPairingMovesPerUnit && ! pairingIndexed; ++step)
        {
            const auto middle = (std::min)(pairingRun + pairingWidth, count), end = (std::min)(pairingRun + 2u * pairingWidth, count);
            if (pairingLeft < middle && (pairingRight == end || PairingBefore(pairing[pairingLeft], pairing[pairingRight])))
                pairingScratch[pairingOut++] = pairing[pairingLeft++];
            else
                pairingScratch[pairingOut++] = pairing[pairingRight++];
            if (pairingLeft == middle && pairingRight == end)
            {
                if (end < count)
                    StartPairingRun(end);
                else
                {
                    pairing.swap(pairingScratch);
                    StartPairingPass(2u * pairingWidth);
                }
            }
        }
    }
    // One old node read by the pairing (counted).
    MarkdownNode ReadOld(std::size_t index) const noexcept
    {
        ++::DxUi::Detail::Work().rich.markdownPairingOldNodesRead;
        return oldNodes[index];
    }
    std::size_t SearchOldTwin(std::uint64_t parentIdentity, std::size_t first, std::size_t last, MarkdownBlockKind kind) const noexcept
    {
        if (! gap.ordered)
        {
            // The pairing index (PairingIndexUnit): bisection to the first entry with this start, then forward over that run.
            std::size_t low = 0u, high = pairing.size();
            while (low < high)
            {
                const auto middle = low + (high - low) / 2u;
                if (pairing[middle].start < first)
                    low = middle + 1u;
                else
                    high = middle;
            }
            for (; low < pairing.size() && pairing[low].start == first; ++low)
            {
                const auto candidate = pairing[low].index;
                if (oldGap[candidate - gap.first])
                    continue;
                const auto old = ReadOld(candidate);
                if (old.block.source.last != last || old.block.kind != kind)
                    continue;
                if ((old.parent == MarkdownNoNode ? 0u : ReadOld(old.parent).identity) == parentIdentity)
                    return candidate;
            }
            return MarkdownNoNode;
        }
        auto index = gap.first;
        if (gap.ordered)
        {
            std::size_t low = gap.first, high = gap.last;
            while (low < high)
            {
                const auto middle = low + (high - low) / 2u;
                if (ReadOld(middle).block.source.first < first)
                    low = middle + 1u;
                else
                    high = middle;
            }
            index = low;
        }
        for (; index < gap.last; ++index)
        {
            const auto old = ReadOld(index);
            if (gap.ordered && old.block.source.first != first)
                break;
            if (oldGap[index - gap.first] || old.block.source.first != first || old.block.source.last != last || old.block.kind != kind)
                continue;
            if ((old.parent == MarkdownNoNode ? 0u : ReadOld(old.parent).identity) == parentIdentity)
                return index;
        }
        return MarkdownNoNode;
    }
    // A closed envelope parsed again with exactly the previous publication's text and range (a parse that had to start at
    // the document's first block) carries the previous validation result (W7.2).
    bool CarryFrontMatterResult(const Detail::MarkdownNodeStaging& node, std::size_t nodeIndex)
    {
        if (! previous || ws != 0u || node.parent != 0u || ! node.block.closed || oldNodes.size() < 2u)
            return false;
        const auto oldIndex = oldNodes[0].firstChild;
        if (oldIndex == MarkdownNoNode)
            return false;
        const auto old = oldNodes[oldIndex];
        if (old.block.kind != MarkdownBlockKind::FrontMatter || ! old.block.closed || old.frontMatterKind != node.frontMatterKind ||
            old.block.source != node.block.source || old.block.content != node.block.content ||
            previous->SliceInBlock(old.block.source) != NewText(node.block.source))
            return false;
        for (const auto& found : previous->Diagnostics())
            if (found.node == oldIndex && found.code != MarkdownDiagnosticCode::UnclosedFrontMatter &&
                found.code != MarkdownDiagnosticCode::DuplicateFootnoteDefinition && found.code != MarkdownDiagnosticCode::UndefinedFootnote)
                diagnostics.push_back({found.code, node.block.content, nodeIndex});
        ++::DxUi::Detail::Work().rich.markdownFrontMatterValidationsReused;
        return true;
    }
    void IdentityUnit()
    {
        if (previous && ! discardOldIdentities && oldIndexCursor < gap.last)
        {
            // One old node of the window per unit joins the gap; a gap found out of source order is indexed next.
            const auto index = oldIndexCursor++;
            const auto start = ReadOld(index).block.source.first;
            if (index > gap.first && start < previousOldStart)
                gap.ordered = false;
            previousOldStart = start;
            oldGap.push_back(false);
            return;
        }
        if (previous && ! discardOldIdentities && ! gap.ordered && ! pairingIndexed)
        {
            PairingIndexUnit();
            return;
        }
        if (identityCursor == nodes.size())
        {
            std::sort(diagnostics.begin(), diagnostics.end(), [](const auto& a, const auto& b) {
                return std::tie(a.source.first, a.source.last, a.code) < std::tie(b.source.first, b.source.last, b.code);
            });
            identitiesComplete = true;
            return;
        }
        const auto nodeIndex = identityCursor++;
        auto& node           = nodes[nodeIndex];
        if (node.block.kind == MarkdownBlockKind::SourceEditor)
            sourceRegionNode = nodeIndex;
        // Reuse the existing resumable final-node pass; never rescan all nodes
        // on a host input/read path just to discover incomplete envelopes.
        if (node.block.kind == MarkdownBlockKind::FrontMatter && ! node.block.closed)
            diagnostics.push_back({MarkdownDiagnosticCode::UnclosedFrontMatter, node.block.info, nodeIndex});
        else if (node.block.kind == MarkdownBlockKind::FrontMatter && CarryFrontMatterResult(node, nodeIndex))
        {
        }
        else if (node.block.kind == MarkdownBlockKind::FrontMatter && node.frontMatterKind == MarkdownFrontMatterKind::Toml)
        {
            ++::DxUi::Detail::Work().rich.markdownFrontMatterValidations;
            const auto issue = Detail::ValidateTomlMetadata(NewText(node.block.content));
            if (issue != Detail::MetadataIssue::None)
                diagnostics.push_back({issue == Detail::MetadataIssue::Capacity ? MarkdownDiagnosticCode::TomlFrontMatterCapacity
                                                                                : MarkdownDiagnosticCode::InvalidTomlFrontMatter,
                                       node.block.content,
                                       nodeIndex});
        }
        else if (node.block.kind == MarkdownBlockKind::FrontMatter && node.frontMatterKind == MarkdownFrontMatterKind::Yaml)
        {
            ++::DxUi::Detail::Work().rich.markdownFrontMatterValidations;
            const auto issue = Detail::ValidateYamlMetadata(NewText(node.block.content));
            if (issue != Detail::MetadataIssue::None)
            {
                const auto code = issue == Detail::MetadataIssue::Capacity          ? MarkdownDiagnosticCode::YamlFrontMatterCapacity
                                  : issue == Detail::MetadataIssue::DuplicateKey    ? MarkdownDiagnosticCode::DuplicateYamlKey
                                  : issue == Detail::MetadataIssue::UnresolvedAlias ? MarkdownDiagnosticCode::UnresolvedYamlAlias
                                                                                    : MarkdownDiagnosticCode::InvalidYamlFrontMatter;
                diagnostics.push_back({code, node.block.content, nodeIndex});
            }
        }
        if (nodeIndex == 0u && previous)
        {
            node.identity = ReadOld(0u).identity;
            return;
        }
        // Absolute positions of the new revision.
        auto first = ws + node.block.source.first, last = ws + node.block.source.last;
        bool mapped = previous && ! discardOldIdentities && nodeIndex != 0u;
        if (node.block.kind == MarkdownBlockKind::SourceEditor &&
            (! previous || ! previous->_sourceRegionRequest || ! sourceRegion || previous->_sourceRegionRequest->session != sourceRegion->session))
            mapped = false;
        // Only unchanged prefix/suffix and a single enclosing edited node map.
        // The ancestry check prevents identities migrating between containers.
        const MarkdownRange original{first, last};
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
            const auto parentIdentity = node.parent == MarkdownNoNode ? 0u : nodes[node.parent].identity;
            const auto reuseIdentity  = [&](std::size_t candidateFirst, std::size_t candidateLast)
            {
                const auto found = FindOldTwin(parentIdentity, candidateFirst, candidateLast, node.block.kind);
                if (found == MarkdownNoNode)
                    return std::uint64_t{};
                const auto old    = ReadOld(found);
                const bool parent = node.parent == MarkdownNoNode ? old.parent == MarkdownNoNode
                                                                  : old.parent != MarkdownNoNode && nodes[node.parent].identity == ReadOld(old.parent).identity;
                if (! parent)
                    return std::uint64_t{};
                oldGap[found - gap.first] = true;
                return old.identity;
            };
            node.identity = reuseIdentity(first, last);
            // At a deletion boundary a surviving suffix/prefix and an edited
            // enclosing node are both possible. Prefer an exact surviving node;
            // otherwise retain the compatible enclosure (e.g. EOF Backspace).
            if (! node.identity && original.first <= commonFirst && original.last >= commonNewEnd)
                node.identity = reuseIdentity(original.first, commonOldEnd + (original.last - commonNewEnd));
        }
        if (! node.identity)
            node.identity = nextIdentity++;
    }

    // -----------------------------------------------------------------------------------------------------------------
    // Assembly: the window's blocks, then the index and the publication.
    std::size_t WindowNodeBase() const noexcept
    {
        return window ? OldNodeFirst() - 1u : 0u;
    }
    std::size_t WindowInlineBase() const noexcept
    {
        return window ? OldInlineFirst() : 0u;
    }
    void Partition()
    {
        using Index          = std::uint32_t;
        constexpr Index none = Detail::kStoredNone;
        const auto count     = nodes.size();
        const auto entries   = roots.size();
        // Per node, the root partition entry of its top-level ancestor.
        std::vector<Index> entryOf(count, none);
        {
            std::vector<Index> entryOfRoot(count, none);
            for (std::size_t entry = 0u; entry < entries; ++entry)
                if (rootNodes[entry] != MarkdownNoNode)
                    entryOfRoot[rootNodes[entry]] = static_cast<Index>(entry);
            for (std::size_t index = 1u; index < count; ++index)
            {
                const auto parent = nodes[index].parent;
                if (parent == MarkdownNoNode || parent >= index)
                    Failure::FailContract(E_UNEXPECTED);
                entryOf[index] = parent == 0u ? entryOfRoot[index] : entryOf[parent];
                if (entryOf[index] == none)
                    Failure::FailContract(E_UNEXPECTED);
            }
        }
        const auto entryOfNode = [&](std::size_t node) noexcept { return node == 0u || node >= count ? none : entryOf[node]; };
        // Per entry: the node and inline index ranges of its subtree, and how far records it holds owned by an entry after
        // it force the entries to stay together.
        std::vector<Index> maxNode(entries, 0u), minNode(entries, none), maxInline(entries, 0u), minInline(entries, none), joinUntil(entries, 0u);
        for (std::size_t entry = 0u; entry < entries; ++entry)
            joinUntil[entry] = static_cast<Index>(entry);
        {
            std::vector<std::size_t> stack(0u);
            for (std::size_t index = 1u; index < count; ++index)
            {
                const auto entry = entryOf[index];
                minNode[entry]   = (std::min)(minNode[entry], static_cast<Index>(index));
                maxNode[entry]   = (std::max)(maxNode[entry], static_cast<Index>(index));
                if (nodes[index].firstInline == MarkdownNoNode)
                    continue;
                stack.assign(1u, nodes[index].firstInline);
                while (! stack.empty())
                {
                    const auto at = stack.back();
                    stack.pop_back();
                    minInline[entry] = (std::min)(minInline[entry], static_cast<Index>(at));
                    maxInline[entry] = (std::max)(maxInline[entry], static_cast<Index>(at));
                    if (inlines[at].nextSibling != MarkdownNoNode)
                        stack.push_back(inlines[at].nextSibling);
                    if (inlines[at].firstChild != MarkdownNoNode)
                        stack.push_back(inlines[at].firstChild);
                }
            }
        }
        // The entry holding a position (the last entry for the end of the text).
        const auto entryAt = [&](std::size_t position) noexcept
        {
            const auto found = std::upper_bound(roots.begin(), roots.end(), position, [](auto at, const auto& root) { return at < root.source.last; });
            return found == roots.end() ? static_cast<Index>(entries - 1u) : static_cast<Index>(found - roots.begin());
        };
        const auto join = [&](Index a, Index b) noexcept
        {
            if (a == none || b == none)
                return;
            const auto low = (std::min)(a, b), high = (std::max)(a, b);
            joinUntil[low] = (std::max)(joinUntil[low], high);
        };
        if (entries)
        {
            for (const auto& line : emptyLines)
                if (line.owner != 0u)
                    join(entryAt(line.source.first), entryOfNode(line.owner));
            for (const auto& diagnostic : diagnostics)
                if (diagnostic.node != MarkdownNoNode && diagnostic.node != 0u)
                    join(entryAt(diagnostic.source.first), entryOfNode(diagnostic.node));
        }
        // Boundaries: after entry e when every index before it is below every index after it and no join spans it.
        std::vector<Index> suffixMinNode(entries + 1u, none), suffixMinInline(entries + 1u, none);
        for (auto entry = entries; entry > 0u; --entry)
        {
            suffixMinNode[entry - 1u]   = (std::min)(suffixMinNode[entry], minNode[entry - 1u]);
            suffixMinInline[entry - 1u] = (std::min)(suffixMinInline[entry], minInline[entry - 1u]);
        }
        std::size_t prefixMaxNode = 0u, prefixMaxInline = 0u, joinedTo = 0u;
        bool anyInline         = false;
        std::size_t entryFirst = 0u, nodeFirst = 1u, inlineFirst = 0u;
        const auto emit = [&](std::size_t entryLast, std::size_t nodeLast, std::size_t inlineLast)
        {
            NewBlock block;
            block.entryFirst  = static_cast<Index>(entryFirst);
            block.entryLast   = static_cast<Index>(entryLast);
            block.nodeFirst   = static_cast<Index>(nodeFirst);
            block.nodeLast    = static_cast<Index>(nodeLast);
            block.inlineFirst = static_cast<Index>(inlineFirst);
            block.inlineLast  = static_cast<Index>(inlineLast);
            block.sourceFirst = static_cast<Index>(entryFirst < entries ? roots[entryFirst].source.first : 0u);
            block.sourceLast  = static_cast<Index>(entryLast > entryFirst ? roots[entryLast - 1u].source.last : block.sourceFirst);
            newBlocks.push_back(block);
            entryFirst  = entryLast;
            nodeFirst   = nodeLast;
            inlineFirst = inlineLast;
        };
        newBlocks.reserve(entries + 1u);
        for (std::size_t entry = 0u; entry < entries; ++entry)
        {
            if (maxNode[entry])
                prefixMaxNode = (std::max<std::size_t>)(prefixMaxNode, maxNode[entry]);
            if (minInline[entry] != none)
            {
                prefixMaxInline = (std::max<std::size_t>)(prefixMaxInline, maxInline[entry]);
                anyInline       = true;
            }
            joinedTo = (std::max<std::size_t>)(joinedTo, joinUntil[entry]);
            if (entry + 1u == entries)
                break;
            const bool nodesSplit   = suffixMinNode[entry + 1u] == none || prefixMaxNode < suffixMinNode[entry + 1u];
            const bool inlinesSplit = ! anyInline || suffixMinInline[entry + 1u] == none || prefixMaxInline < suffixMinInline[entry + 1u];
            if (nodesSplit && inlinesSplit && joinedTo <= entry)
                emit(entry + 1u,
                     suffixMinNode[entry + 1u] == none ? (std::max)(nodeFirst, prefixMaxNode + 1u) : suffixMinNode[entry + 1u],
                     suffixMinInline[entry + 1u] == none ? (anyInline ? (std::max)(inlineFirst, prefixMaxInline + 1u) : inlineFirst)
                                                         : suffixMinInline[entry + 1u]);
        }
        // A deletion can leave an empty window before a shared suffix. Only EOF can have records with no root entry.
        if (entries || documentEnd)
            emit(entries, count, inlines.size());
        // A retired paragraph still counts toward block staging. Its source start belongs to one partition block;
        // place each shell once, including duplicate starts, with positions at the end assigned to the last block.
        for (const auto start : blocks->RetiredShells())
        {
            const auto block = std::upper_bound(
                newBlocks.begin(), newBlocks.end(), start, [](std::size_t offset, const NewBlock& candidate) { return offset < candidate.sourceLast; });
            ++(block == newBlocks.end() ? newBlocks.back() : *block).retiredShells;
        }
        // Records placed by source position; those at the end of the text go to the last block.
        const auto place = [&](const auto& records, auto firstOf, auto setRange)
        {
            std::size_t at = 0u;
            for (std::size_t block = 0u; block < newBlocks.size(); ++block)
            {
                const auto begin = at;
                const bool last  = block + 1u == newBlocks.size();
                while (at < records.size() && (last || firstOf(records[at]) < newBlocks[block].sourceLast))
                    ++at;
                setRange(newBlocks[block], static_cast<Index>(begin), static_cast<Index>(at));
            }
        };
        place(lexemes,
              [](const MarkdownLexeme& item) { return item.source.first; },
              [](NewBlock& block, Index a, Index b)
        {
            block.lexemeFirst = a;
            block.lexemeLast  = b;
        });
        place(emptyLines,
              [](const MarkdownEmptyLine& item) { return item.source.first; },
              [](NewBlock& block, Index a, Index b)
        {
            block.emptyFirst = a;
            block.emptyLast  = b;
        });
        place(diagnostics,
              [](const MarkdownDiagnostic& item) { return item.source.first; },
              [](NewBlock& block, Index a, Index b)
        {
            block.diagnosticFirst = a;
            block.diagnosticLast  = b;
        });
        store = std::make_shared<Detail::MarkdownBlockStore>();
        store->text.swap(text);
        if (source.flatAt == &text)
            source.flatAt = &store->text;
        store->blocks.reserve(newBlocks.size());
        built.reserve(newBlocks.size());
        owners.reserve(newBlocks.size());
        records.reserve(newBlocks.size());
    }
    // Whether a block keeps the parse's buffer: always in a full parse, in a window parse only when it uses half of it.
    bool KeepsBuffer(const NewBlock& block) const noexcept
    {
        return ! window || 2u * (block.sourceLast - block.sourceFirst) >= store->text.size();
    }
    static std::uint32_t Relative(std::size_t at, std::size_t base) noexcept
    {
        return static_cast<std::uint32_t>(at - base);
    }
    static Detail::StoredRange Relative(MarkdownRange range, std::size_t base) noexcept
    {
        return {Relative(range.first, base), Relative(range.last, base)};
    }
    // Optional ranges are {0, 0} when a parse leaves them unset. In a parsed text that starts after the document's first
    // unit, a range that is set never reads {0, 0} there (list markers and footnote labels are not empty; fence info
    // follows its fence) except a reference definition's absent title, which sits empty at the definition's start:
    // definitions always store theirs.
    static Detail::StoredRange Optional(MarkdownRange range, std::size_t base, bool present) noexcept
    {
        if (! present && range.first == 0u && range.last == 0u)
            return kAbsentRange;
        return Relative(range, base);
    }
    static Detail::StoredBlockRecord Record(const MarkdownBlock& block, std::size_t base) noexcept
    {
        Detail::StoredBlockRecord record;
        record.source      = Relative(block.source, base);
        record.content     = Relative(block.content, base);
        record.info        = Optional(block.info, base, false);
        record.fenceLength = static_cast<std::uint32_t>(block.fenceLength);
        record.fenceIndent = block.fenceIndent;
        record.heading     = static_cast<std::uint16_t>(block.heading);
        record.fenceMarker = block.fenceMarker;
        record.kind        = block.kind;
        record.closed      = block.closed;
        return record;
    }
    // Local index of a record of the block, or kStoredNone.
    static std::uint32_t Local(std::size_t index, std::size_t first, std::size_t last) noexcept
    {
        if (index == MarkdownNoNode)
            return Detail::kStoredNone;
        if (index < first || index >= last)
            Failure::FailContract(E_UNEXPECTED);
        return static_cast<std::uint32_t>(index - first);
    }
    // Assembly runs kind by kind over the new blocks, so the parse's staging of a kind is released before the next kind
    // is stored (the peak is the previous publication, the staging and one kind's records, not two full copies).
    enum class AssemblePhase
    {
        Headers,
        Roots,
        Nodes,
        Inlines,
        Lexemes,
        EmptyLines,
        Diagnostics,
        Index
    };
    AssemblePhase assemblePhase                     = AssemblePhase::Headers;
    bool phaseBegun                                 = false;
    std::vector<Detail::MarkdownBlockStore*> owners = std::vector<Detail::MarkdownBlockStore*>(0u);
    std::vector<Detail::StoredBlock*> records       = std::vector<Detail::StoredBlock*>(0u);
    void AssembleHeader(const NewBlock& block)
    {
        auto owner = store;
        if (! KeepsBuffer(block))
        {
            // A store of its own: the block's text is copied (counted) and its records go there.
            owner = std::make_shared<Detail::MarkdownBlockStore>();
            owner->text.assign(store->text, block.sourceFirst, block.sourceLast - block.sourceFirst);
            owner->blocks.reserve(1u);
            ::DxUi::Detail::Work().rich.markdownSourceUnitsCopied += block.sourceLast - block.sourceFirst;
        }
        Detail::StoredBlock stored;
        stored.store     = owner.get();
        stored.textFirst = owner == store ? block.sourceFirst : 0u;
        stored.clean     = std::binary_search(cleanStarts.begin(), cleanStarts.end(), static_cast<std::size_t>(block.sourceFirst));
        const auto set   = [&](StoredKind kind, std::size_t value) { stored.counts[static_cast<std::size_t>(kind)] = static_cast<std::uint32_t>(value); };
        set(StoredKind::Source, block.sourceLast - block.sourceFirst);
        set(StoredKind::Root, block.entryLast - block.entryFirst);
        set(StoredKind::Node, block.nodeLast - block.nodeFirst);
        set(StoredKind::Inline, block.inlineLast - block.inlineFirst);
        set(StoredKind::Lexeme, block.lexemeLast - block.lexemeFirst);
        set(StoredKind::EmptyLine, block.emptyLast - block.emptyFirst);
        set(StoredKind::Diagnostic, block.diagnosticLast - block.diagnosticFirst);
        set(StoredKind::Block, 1u);
        std::size_t closedRoots = 0u;
        for (auto entry = block.entryFirst; entry < block.entryLast; ++entry)
            if (rootNodes[entry] != MarkdownNoNode)
            {
                if (stored.firstRoot == Detail::kStoredNone)
                    stored.firstRoot = static_cast<std::uint32_t>(rootNodes[entry] - block.nodeFirst);
                closedRoots += nodes[rootNodes[entry]].block.closed ? 1u : 0u;
            }
        set(StoredKind::ClosedRoot, closedRoots);
        std::size_t inlineStaging = 0u;
        const auto& leafStaging   = inlinePass->LeafStaging();
        for (auto index = block.nodeFirst; index < block.nodeLast && index < leafStaging.size(); ++index)
            inlineStaging += leafStaging[index];
        set(StoredKind::BlockStaging, block.nodeLast - block.nodeFirst + block.retiredShells);
        set(StoredKind::InlineStaging, inlineStaging);
        owner->blocks.push_back(stored);
        records.push_back(&owner->blocks.back());
        owners.push_back(owner.get());
        built.emplace_back(&owner->blocks.back(), std::shared_ptr<const Detail::MarkdownBlockStore>(owner));
    }
    void AssembleKind(std::size_t at)
    {
        const auto& block = newBlocks[at];
        auto& out         = *owners[at];
        auto& stored      = *records[at];
        const auto base   = static_cast<std::size_t>(block.sourceFirst);
        switch (assemblePhase)
        {
            case AssemblePhase::Roots:
                stored.rootFirst = static_cast<std::uint32_t>(out.roots.size());
                for (auto entry = block.entryFirst; entry < block.entryLast; ++entry)
                    out.roots.push_back(Record(roots[entry], base));
                break;
            case AssemblePhase::Nodes:
                stored.nodeFirst = static_cast<std::uint32_t>(out.nodes.size());
                for (auto index = block.nodeFirst; index < block.nodeLast; ++index)
                {
                    const auto& node = nodes[index];
                    Detail::StoredNode data;
                    data.block       = Record(node.block, base);
                    data.identity    = node.identity;
                    data.parent      = node.parent == 0u ? kLocalDocument : Local(node.parent, block.nodeFirst, block.nodeLast);
                    data.firstChild  = Local(node.firstChild, block.nodeFirst, block.nodeLast);
                    data.nextSibling = node.parent == 0u
                                           ? (node.nextSibling != MarkdownNoNode && node.nextSibling < block.nodeLast && node.nextSibling >= block.nodeFirst
                                                  ? static_cast<std::uint32_t>(node.nextSibling - block.nodeFirst)
                                                  : kLocalNextBlock)
                                           : Local(node.nextSibling, block.nodeFirst, block.nodeLast);
                    data.lineFirst   = static_cast<std::uint32_t>(out.lines.size());
                    data.lineCount   = static_cast<std::uint32_t>(node.lines.size());
                    for (const auto& line : node.lines)
                        out.lines.push_back({Relative(line.source, base), line.leadingSpaces});
                    const bool definition = node.block.kind == MarkdownBlockKind::ReferenceDefinition;
                    data.label            = Optional(node.label, base, definition);
                    data.destination      = Optional(node.destination, base, definition);
                    data.title            = Optional(node.title, base, definition);
                    data.listStart        = node.listStart;
                    data.contentIndent    = node.contentIndent;
                    data.htmlType         = node.htmlType;
                    data.listMarker       = node.listMarker;
                    data.tight            = node.tight;
                    data.firstInline      = Local(node.firstInline, block.inlineFirst, block.inlineLast);
                    data.alignment        = node.alignment;
                    data.task             = node.task;
                    data.tableHeader      = node.tableHeader;
                    data.frontMatterKind  = node.frontMatterKind;
                    out.nodes.push_back(data);
                }
                break;
            case AssemblePhase::Inlines:
                stored.inlineFirst = static_cast<std::uint32_t>(out.inlines.size());
                for (auto index = block.inlineFirst; index < block.inlineLast; ++index)
                {
                    const auto& item = inlines[index];
                    Detail::StoredInline data;
                    data.kind        = item.kind;
                    data.source      = Relative(item.source, base);
                    data.firstChild  = Local(item.firstChild, block.inlineFirst, block.inlineLast);
                    data.nextSibling = Local(item.nextSibling, block.inlineFirst, block.inlineLast);
                    const auto pool  = [&](const std::wstring& value, std::uint32_t& first, std::uint32_t& size)
                    {
                        first = static_cast<std::uint32_t>(out.strings.size());
                        size  = static_cast<std::uint32_t>(value.size());
                        out.strings.append(value);
                    };
                    pool(item.value, data.valueFirst, data.valueSize);
                    pool(item.destination, data.destinationFirst, data.destinationSize);
                    pool(item.title, data.titleFirst, data.titleSize);
                    data.openerFirst = static_cast<std::uint32_t>(out.openers.size());
                    data.openerCount = static_cast<std::uint32_t>(item.filteredHtmlOpeners.size());
                    out.openers.insert(out.openers.end(), item.filteredHtmlOpeners.begin(), item.filteredHtmlOpeners.end());
                    data.wiki = item.wiki;
                    out.inlines.push_back(data);
                }
                break;
            case AssemblePhase::Lexemes:
                stored.lexemeFirst = static_cast<std::uint32_t>(out.lexemes.size());
                for (auto index = block.lexemeFirst; index < block.lexemeLast; ++index)
                {
                    const auto& token = lexemes[index];
                    if (token.source.last > block.sourceLast || token.valueLength > token.value.size())
                        Failure::FailContract(E_UNEXPECTED); // A lexeme never crosses a root partition entry.
                    out.lexemes.push_back({Relative(token.source, base), token.value, static_cast<std::uint8_t>(token.valueLength), token.kind});
                }
                break;
            case AssemblePhase::EmptyLines:
                stored.emptyLineFirst = static_cast<std::uint32_t>(out.emptyLines.size());
                for (auto index = block.emptyFirst; index < block.emptyLast; ++index)
                {
                    const auto& line = emptyLines[index];
                    out.emptyLines.push_back({Relative(line.source, base),
                                              Relative(line.insertion, base),
                                              line.owner == 0u ? kLocalDocument : Local(line.owner, block.nodeFirst, block.nodeLast),
                                              line.indent});
                }
                break;
            case AssemblePhase::Diagnostics:
                stored.diagnosticFirst = static_cast<std::uint32_t>(out.diagnostics.size());
                for (auto index = block.diagnosticFirst; index < block.diagnosticLast; ++index)
                {
                    const auto& diagnostic = diagnostics[index];
                    out.diagnostics.push_back({Relative(diagnostic.source, base), Local(diagnostic.node, block.nodeFirst, block.nodeLast), diagnostic.code});
                }
                break;
            case AssemblePhase::Headers:
            case AssemblePhase::Index: break;
        }
    }
    // Before a phase: the parse's store takes the room it needs at once; after it, the staging of that kind goes.
    void BeginPhase()
    {
        switch (assemblePhase)
        {
            case AssemblePhase::Roots: store->roots.reserve(roots.size()); break;
            case AssemblePhase::Nodes:
            {
                std::size_t lineCount = 0u;
                for (const auto& node : nodes)
                    lineCount += node.lines.size();
                store->nodes.reserve(nodes.size());
                store->lines.reserve(lineCount);
                break;
            }
            case AssemblePhase::Inlines:
            {
                std::size_t stringUnits = 0u, openerCount = 0u;
                for (const auto& item : inlines)
                {
                    stringUnits += item.value.size() + item.destination.size() + item.title.size();
                    openerCount += item.filteredHtmlOpeners.size();
                }
                store->inlines.reserve(inlines.size());
                store->strings.reserve(stringUnits);
                store->openers.reserve(openerCount);
                break;
            }
            case AssemblePhase::Lexemes: store->lexemes.reserve(lexemes.size()); break;
            case AssemblePhase::EmptyLines: store->emptyLines.reserve(emptyLines.size()); break;
            case AssemblePhase::Diagnostics: store->diagnostics.reserve(diagnostics.size()); break;
            case AssemblePhase::Headers:
            case AssemblePhase::Index: break;
        }
    }
    void EndPhase()
    {
        switch (assemblePhase)
        {
            case AssemblePhase::Headers: cleanStarts = std::vector<std::size_t>(0u); break;
            case AssemblePhase::Roots:
                roots     = std::vector<MarkdownBlock>(0u);
                rootNodes = std::vector<std::size_t>(0u);
                break;
            case AssemblePhase::Lexemes: lexemes = std::vector<MarkdownLexeme>(0u); break;
            case AssemblePhase::EmptyLines: emptyLines = std::vector<MarkdownEmptyLine>(0u); break;
            case AssemblePhase::Diagnostics: diagnostics = std::vector<MarkdownDiagnostic>(0u); break;
            case AssemblePhase::Nodes:
            case AssemblePhase::Inlines:
            case AssemblePhase::Index: break;
        }
    }
    // A leaf over blocks, each with the store that owns it.
    static std::shared_ptr<const Detail::IndexLeaf> MakeLeaf(
        const std::vector<std::pair<const Detail::StoredBlock*, std::shared_ptr<const Detail::MarkdownBlockStore>>>& items, std::size_t first, std::size_t last)
    {
        auto leaf = std::make_shared<Detail::IndexLeaf>();
        for (auto at = first; at < last; ++at)
        {
            auto& slot = leaf->slots[leaf->size++];
            slot.block = items[at].first;
            for (std::size_t kind = 0u; kind < Detail::kLocateKinds; ++kind)
                slot.bases[kind] = leaf->totals[kind];
            for (std::size_t kind = 0u; kind < leaf->totals.size(); ++kind)
                leaf->totals[kind] += items[at].first->counts[kind];
            if (std::ranges::none_of(leaf->owners, [&](const auto& owner) { return owner == items[at].second; }))
                leaf->owners.push_back(items[at].second);
        }
        ::DxUi::Detail::Work().rich.markdownBytesCopied += sizeof(Detail::IndexLeaf) + leaf->owners.size() * sizeof(leaf->owners[0]);
        return leaf;
    }
    // The publication: the previous index with its touched leaves rebuilt around the window's blocks.
    void Publish()
    {
        auto storage = std::make_shared<MarkdownStorage>();
        ::DxUi::Detail::Work().rich.markdownBytesCopied += sizeof(MarkdownStorage);
        using Item = std::pair<const Detail::StoredBlock*, std::shared_ptr<const Detail::MarkdownBlockStore>>;
        std::vector<Item> items(0u);
        const auto* old       = window ? Old() : nullptr;
        std::size_t leafFirst = 0u, leafLast = 0u; // old leaves [leafFirst, leafLast) are replaced
        if (old)
        {
            leafFirst = BlockAt(*old, oldBlockFirst).hint / Detail::kLeafCapacity;
            leafLast  = BlockAt(*old, oldBlockEnd - 1u).hint / Detail::kLeafCapacity + 1u;
        }
        const auto collect = [&](std::size_t leaf, std::size_t firstOrdinal, std::size_t lastOrdinal, std::vector<Item>& into)
        {
            const auto& entry = old->root[leaf];
            for (std::size_t slot = 0u; slot < entry.leaf->size; ++slot)
            {
                const auto ordinal = entry.bases[static_cast<std::size_t>(StoredKind::Block)] + slot;
                if (ordinal >= firstOrdinal && ordinal < lastOrdinal)
                    into.emplace_back(entry.leaf->slots[slot].block, OwnerOf(*entry.leaf, entry.leaf->slots[slot].block));
            }
        };
        if (old)
        {
            for (auto leaf = leafFirst; leaf < leafLast; ++leaf)
                collect(leaf, 0u, oldBlockFirst, items);
        }
        items.insert(items.end(), built.begin(), built.end());
        if (old)
        {
            for (auto leaf = leafFirst; leaf < leafLast; ++leaf)
                collect(leaf, oldBlockEnd, old->blockCount, items);
            // Merge: a rebuilt run below the minimum takes in a neighbouring leaf.
            while (items.size() < Detail::kLeafMinimum && (leafFirst > 0u || leafLast < old->root.size()))
            {
                std::vector<Item> merged(0u);
                if (leafFirst > 0u)
                {
                    --leafFirst;
                    collect(leafFirst, 0u, old->blockCount, merged);
                    merged.insert(merged.end(), items.begin(), items.end());
                }
                else
                {
                    merged = items;
                    collect(leafLast, 0u, old->blockCount, merged);
                    ++leafLast;
                }
                items.swap(merged);
            }
        }
        // Split evenly into leaves of at most kLeafCapacity blocks.
        const auto leaves = (items.size() + Detail::kLeafCapacity - 1u) / Detail::kLeafCapacity;
        std::vector<std::shared_ptr<const Detail::IndexLeaf>> rebuilt(0u);
        for (std::size_t leaf = 0u; leaf < leaves; ++leaf)
            rebuilt.push_back(MakeLeaf(items, items.size() * leaf / leaves, items.size() * (leaf + 1u) / leaves));
        // The root: unchanged leaves before, the rebuilt ones, unchanged leaves after with shifted bases.
        const auto oldLeaves = old ? old->root.size() : 0u;
        storage->root.reserve(leafFirst + rebuilt.size() + (oldLeaves - leafLast));
        Detail::StoredCounts bases{};
        for (std::size_t leaf = 0u; leaf < leafFirst; ++leaf)
            storage->root.push_back(old->root[leaf]);
        if (leafFirst)
        {
            bases = old->root[leafFirst - 1u].bases;
            for (std::size_t kind = 0u; kind < bases.size(); ++kind)
                bases[kind] += old->root[leafFirst - 1u].leaf->totals[kind];
        }
        for (const auto& leaf : rebuilt)
        {
            storage->root.push_back({leaf, bases});
            for (std::size_t kind = 0u; kind < bases.size(); ++kind)
                bases[kind] += leaf->totals[kind];
        }
        for (auto leaf = leafLast; leaf < oldLeaves; ++leaf)
        {
            storage->root.push_back({old->root[leaf].leaf, bases});
            for (std::size_t kind = 0u; kind < bases.size(); ++kind)
                bases[kind] += old->root[leaf].leaf->totals[kind];
        }
        storage->totals     = bases;
        storage->blockCount = storage->Total(StoredKind::Block);
        ::DxUi::Detail::Work().rich.markdownBytesCopied += storage->root.size() * sizeof(Detail::IndexEntry);
        // Node zero.
        const auto size             = storage->Total(StoredKind::Source);
        storage->document           = nodes[0].block;
        storage->document.source    = {0u, window && ! documentEnd ? old->document.source.last - oldEnd + newEnd : ws + nodes[0].block.source.last};
        storage->document.content   = {0u, size};
        storage->documentIdentity   = nodes[0].identity;
        storage->documentFirstChild = MarkdownNoNode;
        if (storage->Total(StoredKind::Node))
        {
            std::size_t hint{};
            const auto firstNodes       = Detail::Locate(*storage, StoredKind::Node, 0u, hint);
            storage->documentFirstChild = 1u + firstNodes.Base(StoredKind::Node) + firstNodes.block->firstRoot;
        }
        // Document-wide tables.
        if (window)
            CarryTables(*old, *storage);
        else
            MakeTables(*storage);
        storage->sourceRegionNode                  = sourceRegionNode;
        storage->blockStatistics                   = blockStatistics;
        storage->blockStatistics.reusedClosedRoots = storage->Total(StoredKind::ClosedRoot) - [&]
        {
            std::size_t closed = 0u;
            for (const auto& block : built)
                closed += block.first->Count(StoredKind::ClosedRoot);
            return closed;
        }();
        storage->inlineStatistics = inlineStatistics;
        storage->shareable        = ! sourceRegion;
        if (window && oldBlockFirst > 0u)
        {
            // A closed front-matter envelope in a shared block keeps its validation result.
            const auto head = BlockAt(*old, 0u);
            if (head.block->firstRoot != Detail::kStoredNone)
            {
                const auto& root = head.block->store->nodes[head.block->nodeFirst + head.block->firstRoot];
                if (root.block.kind == MarkdownBlockKind::FrontMatter && root.block.closed && root.frontMatterKind != MarkdownFrontMatterKind::None)
                    ++::DxUi::Detail::Work().rich.markdownFrontMatterValidationsReused;
            }
        }
        published = std::shared_ptr<MarkdownSyntax>(new MarkdownSyntax(std::move(storage), revision, profile, extensions, sourceRegion, documentIdentity));
    }
    void MakeTables(MarkdownStorage& storage)
    {
        std::vector<Detail::MarkdownReferenceValue> references(0u);
        std::vector<std::uint32_t> unused(0u);
        inlinePass->TakeReuseState(references, unused);
        storage.references = std::make_shared<const std::vector<Detail::MarkdownReferenceValue>>(std::move(references));
        auto labels        = std::make_shared<std::wstring>(0u, L' ');
        for (const auto& footnote : footnotes)
        {
            Detail::StoredFootnote stored;
            stored.labelFirst     = labels->size();
            stored.labelSize      = footnote.label.size();
            stored.definition     = footnote.definition;
            stored.ordinal        = footnote.ordinal;
            stored.referenceFirst = storage.footnoteReferenceList.size();
            stored.referenceCount = footnote.references.size();
            labels->append(footnote.label);
            storage.footnoteReferenceList.insert(storage.footnoteReferenceList.end(), footnote.references.begin(), footnote.references.end());
            storage.footnotes.push_back(stored);
        }
        storage.footnoteLabels     = std::move(labels);
        storage.footnoteReferences = footnoteReferences;
        auto& bytes                = ::DxUi::Detail::Work().rich.markdownBytesCopied;
        for (const auto& reference : *storage.references)
            bytes += sizeof(reference) + (reference.label.size() + reference.destination.size() + reference.title.size()) * sizeof(wchar_t);
        bytes += storage.footnoteLabels->size() * sizeof(wchar_t) + storage.footnotes.size() * sizeof(Detail::StoredFootnote) +
                 storage.footnoteReferenceList.size() * sizeof(std::size_t) + storage.footnoteReferences.size() * sizeof(MarkdownFootnoteReference);
    }
    // A window parse with the document's definitions unchanged: the previous tables, their node and inline indices moved
    // (unchanged before the window, the k-th old window entry to the k-th new one, shifted after it).
    void CarryTables(const MarkdownStorage& old, MarkdownStorage& storage)
    {
        storage.references     = old.references;
        storage.footnoteLabels = old.footnoteLabels;
        if (old.footnotes.empty() && old.footnoteReferences.empty())
            return;
        const auto nodeFirst = OldNodeFirst(), nodeEnd = OldNodeEnd(), inlineFirst = OldInlineFirst(), inlineEnd = OldInlineEnd();
        const auto nodeBase = WindowNodeBase(), inlineBase = WindowInlineBase();
        const auto nodeShift   = static_cast<std::ptrdiff_t>(nodes.size() - 1u) - static_cast<std::ptrdiff_t>(nodeEnd - nodeFirst);
        const auto inlineShift = static_cast<std::ptrdiff_t>(inlines.size()) - static_cast<std::ptrdiff_t>(inlineEnd - inlineFirst);
        std::vector<std::size_t> oldDefinitions(0u), newDefinitions(0u);
        const auto nodesOld = previous->Nodes();
        for (auto index = nodeFirst; index < nodeEnd; ++index)
            if (nodesOld[index].block.kind == MarkdownBlockKind::FootnoteDefinition)
                oldDefinitions.push_back(index);
        for (std::size_t index = 1u; index < nodes.size(); ++index)
            if (nodes[index].block.kind == MarkdownBlockKind::FootnoteDefinition)
                newDefinitions.push_back(1u + nodeBase + (index - 1u));
        const auto mapNode = [&](std::size_t node) noexcept
        {
            if (node == MarkdownNoNode || node < nodeFirst)
                return node;
            if (node >= nodeEnd)
                return static_cast<std::size_t>(static_cast<std::ptrdiff_t>(node) + nodeShift);
            const auto at = std::find(oldDefinitions.begin(), oldDefinitions.end(), node);
            return at == oldDefinitions.end() ? MarkdownNoNode : newDefinitions[static_cast<std::size_t>(at - oldDefinitions.begin())];
        };
        const auto mapInline = [&](std::size_t node) noexcept
        {
            if (node < inlineFirst)
                return node;
            if (node >= inlineEnd)
                return static_cast<std::size_t>(static_cast<std::ptrdiff_t>(node) + inlineShift);
            const auto at = std::ranges::find(oldReferences, node, &WindowReference::inlineNode);
            return at == oldReferences.end() ? MarkdownNoNode : inlineBase + newReferences[static_cast<std::size_t>(at - oldReferences.begin())].inlineNode;
        };
        storage.footnotes = old.footnotes;
        storage.footnoteReferenceList.reserve(old.footnoteReferenceList.size());
        for (const auto reference : old.footnoteReferenceList)
            storage.footnoteReferenceList.push_back(mapInline(reference));
        for (auto& footnote : storage.footnotes)
            footnote.definition = mapNode(footnote.definition);
        storage.footnoteReferences = old.footnoteReferences;
        for (auto& reference : storage.footnoteReferences)
            reference.inlineNode = mapInline(reference.inlineNode);
        ::DxUi::Detail::Work().rich.markdownBytesCopied += storage.footnotes.size() * sizeof(Detail::StoredFootnote) +
                                                           storage.footnoteReferenceList.size() * sizeof(std::size_t) +
                                                           storage.footnoteReferences.size() * sizeof(MarkdownFootnoteReference);
    }
    // One unit of assembly: the partition, one kind of one block, the start of a kind whose room is counted over the whole
    // parse (nodes and inlines), then the index and the publication. Every other change of kind is O(1) (one reservation
    // or one release of trivially destructible records) and costs no unit of its own, so at most the seven kinds follow
    // one another within one unit, and an empty text assembles in four units.
    static constexpr bool CountsRoom(AssemblePhase phase) noexcept
    {
        return phase == AssemblePhase::Nodes || phase == AssemblePhase::Inlines;
    }
    void AssembleUnit()
    {
        if (! partitioned)
        {
            Partition();
            partitioned = true;
            return;
        }
        while (assemblePhase != AssemblePhase::Index)
        {
            if (! phaseBegun)
            {
                BeginPhase();
                phaseBegun = true;
                if (CountsRoom(assemblePhase))
                    return;
            }
            if (assembleCursor < newBlocks.size())
            {
                if (assemblePhase == AssemblePhase::Headers)
                    AssembleHeader(newBlocks[assembleCursor]);
                else
                    AssembleKind(assembleCursor);
                ++assembleCursor;
                return;
            }
            EndPhase();
            assemblePhase  = static_cast<AssemblePhase>(static_cast<int>(assemblePhase) + 1);
            assembleCursor = 0u;
            phaseBegun     = false;
        }
        Publish();
        assembled = true;
        if (const auto observer = Detail::markdownParseObserverForTest)
            observer->Published({window, oldBlockFirst, oldBlockEnd, previous ? previous->Storage().blockCount : 0u});
    }
    bool CapacityExceeded() const noexcept
    {
        return blocks->CapacityExceeded() || inlinePass->CapacityExceeded();
    }
    // W7.1: a window parse admits what a full parse of the whole text would: within the node-record ceiling with every block
    // the document keeps and every block the window builds.
    bool WithinDocumentCapacity() const noexcept
    {
        if (! window)
            return true;
        const auto& old  = previous->Storage();
        const auto total = [&](StoredKind kind) noexcept
        {
            const auto first = Detail::FullBase(old, BlockAt(old, oldBlockFirst), kind);
            const auto end   = oldBlockEnd < old.blockCount ? Detail::FullBase(old, BlockAt(old, oldBlockEnd), kind) : old.Total(kind);
            return old.Total(kind) - (end - first);
        };
        std::size_t inlineStaging = 0u;
        for (const auto value : inlinePass->LeafStaging())
            inlineStaging += value;
        const auto blockRecords  = total(StoredKind::BlockStaging) + blocks->StagedNodes();
        const auto nodeRecords   = total(StoredKind::Node) + nodes.size();
        const auto inlineRecords = total(StoredKind::InlineStaging) + inlineStaging;
        // The whole parser checks the count before adding a record, so ending exactly at the limit is valid.
        return blockRecords <= MarkdownSyntax::MaximumNodeRecords && nodeRecords + inlineRecords <= MarkdownSyntax::MaximumNodeRecords;
    }

    // -----------------------------------------------------------------------------------------------------------------
    static void Begin(MarkdownParser& parser,
                      MarkdownNewSource&& source,
                      std::uint64_t revision,
                      MarkdownProfile profile,
                      MarkdownExtensions extensions,
                      std::optional<SourceChangeRange> change,
                      std::optional<MarkdownSourceRegion> sourceRegion,
                      const std::optional<SourceSnapshot>& snapshot)
    {
        const auto sameChange = [](const auto& a, const auto& b)
        {
            return (! a && ! b) || (a && b && a->kind == b->kind && a->begin == b->begin && a->previousEnd == b->previousEnd && a->currentEnd == b->currentEnd);
        };
        if (const auto& pending = parser._preparation;
            pending && pending->revision == revision && pending->profile == profile && pending->extensions == extensions &&
            pending->sourceRegion == sourceRegion && sameChange(pending->change, change) &&
            ((snapshot && pending->snapshot && pending->snapshot->IsSameRevision(*snapshot)) || pending->Requested().Equals(source)))
            return;
        if (const auto& published = parser._published; published && published->Revision() == revision && published->Profile() == profile &&
                                                       published->Extensions() == extensions && published->_sourceRegionRequest == sourceRegion &&
                                                       (! change || change->kind == SourceChangeKind::Unchanged) && source.Equals(*published))
        {
            parser.Cancel();
            return;
        }
        const auto borrowed     = parser._published && parser._published->_parsedDataOwner;
        const auto document     = borrowed                   ? nextDocumentIdentity.fetch_add(1u, std::memory_order_relaxed)
                                  : parser._documentIdentity ? parser._documentIdentity
                                                             : nextDocumentIdentity.fetch_add(1u, std::memory_order_relaxed);
        const auto nextIdentity = borrowed ? 1u : parser._nextNodeIdentity;
        auto staged             = std::make_unique<Preparation>();
        ++::DxUi::Detail::Work().rich.markdownParses;
        staged->revision         = revision;
        staged->profile          = profile;
        staged->extensions       = extensions;
        staged->sourceRegion     = sourceRegion;
        staged->change           = change;
        staged->source           = std::move(source);
        staged->documentIdentity = document;
        staged->nextIdentity     = nextIdentity;
        staged->SetPrevious(borrowed ? std::shared_ptr<const MarkdownSyntax>{} : parser._published);
        parser._preparation      = std::move(staged);
        parser._documentIdentity = document;
        parser._nextNodeIdentity = nextIdentity;
    }
    // The request's text, for coalescing: what the window was composed from.
    const MarkdownNewSource& Requested() const noexcept
    {
        return source;
    }
    // One unit of preparation; false when the parse failed for capacity.
    bool Step()
    {
        if (! blocksComplete)
            ScanBlockUnit();
        else if (! rootsComplete)
            RootUnit();
        else if (! lexemesComplete)
            ScanLexicalUnit();
        else if (! inlinesComplete)
        {
            inlinesComplete = inlinePass->Step();
            if (inlinesComplete)
            {
                inlineStatistics = {inlinePass->AutolinkInspectionUnits(), inlinePass->AutolinkDecodedUnits(), inlinePass->WikiInspectionUnits()};
                if (window && (! WindowReferencesUnchanged() || ! WithinDocumentCapacity()))
                {
                    Full(true);
                    return true;
                }
            }
        }
        else if (! identitiesComplete)
            IdentityUnit();
        else
            AssembleUnit();
        if (CapacityExceeded())
        {
            if (! window)
                return false;
            // The window alone exceeds what a document may stage: decide on the whole text.
            Full(true);
        }
        return true;
    }
};
#pragma warning(pop)

MarkdownParser::MarkdownParser() noexcept  = default;
MarkdownParser::~MarkdownParser() noexcept = default;
MarkdownParser::MarkdownParser(MarkdownParser&& other) noexcept
    : _preparation(std::move(other._preparation)),
      _published(std::move(other._published)),
      _documentIdentity(std::exchange(other._documentIdentity, 0u)),
      _nextNodeIdentity(std::exchange(other._nextNodeIdentity, 1u)),
      _publishedSource(std::move(other._publishedSource))
{
    other._publishedSource.reset();
}
MarkdownParser& MarkdownParser::operator=(MarkdownParser&& other) noexcept
{
    if (this != &other)
    {
        _preparation      = std::move(other._preparation);
        _published        = std::move(other._published);
        _documentIdentity = std::exchange(other._documentIdentity, 0u);
        _nextNodeIdentity = std::exchange(other._nextNodeIdentity, 1u);
        _publishedSource  = std::move(other._publishedSource);
        other._publishedSource.reset();
    }
    return *this;
}
bool MarkdownParser::HasPendingPreparation() const noexcept
{
    return static_cast<bool>(_preparation);
}
std::shared_ptr<const MarkdownSyntax> MarkdownParser::Published() const noexcept
{
    return _published;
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
        syntax->_sourceRegionRequest)
        return false;

    const auto& canonical = syntax->_parsedDataOwner ? syntax->_parsedDataOwner : syntax;
    if (canonical->_parsedDataOwner || canonical->_sourceRegionRequest || canonical->Profile() != profile || canonical->Extensions() != resolved)
        return false;

    if (_published && _published->_parsedDataOwner && _published->Revision() == revision && _published->Profile() == profile &&
        _published->Extensions() == resolved && _publishedSource && _publishedSource->IsSameRevision(source) && _published->_parsedDataOwner == canonical)
    {
        // The exact immutable source revision was already validated against this
        // canonical parse. Retire later staged work without walking its pieces.
        Cancel();
        return true;
    }
    if (! source.MatchesText(canonical->Source()))
        return false;

    const auto identity = nextDocumentIdentity.fetch_add(1u, std::memory_order_relaxed);
    auto staged         = std::shared_ptr<MarkdownSyntax>(new MarkdownSyntax(canonical, revision, profile, resolved, identity));

    // All potentially throwing validation/allocation completed. Commit only
    // no-throw ownership and scalar updates so a refused/failed adoption keeps
    // the old staged and published state intact.
    _preparation.reset();
    _published        = std::move(staged);
    _documentIdentity = identity;
    _nextNodeIdentity = 1u;
    _publishedSource  = source;
    return true;
}
void MarkdownParser::Cancel() noexcept
{
    _preparation.reset();
}
void MarkdownParser::Clear() noexcept
{
    Cancel();
    _published.reset();
    _documentIdentity = 0u;
    _nextNodeIdentity = 1u;
    _publishedSource.reset();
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
namespace
{
// The new revision's text from a snapshot: the previous publication with the tracked edit window read out of the piece tree,
// or the whole text when the change does not fit the previous source.
MarkdownNewSource SnapshotSource(const SourceSnapshot& source,
                                 const std::shared_ptr<const MarkdownSyntax>& published,
                                 const std::optional<SourceChangeRange>& change)
{
    MarkdownNewSource result;
    if (published && change && change->kind == SourceChangeKind::TrackedEdits)
    {
        const auto previous = published->Source();
        const auto length   = source.Length();
        if (change->begin <= change->previousEnd && change->previousEnd <= previous.size() && change->begin <= change->currentEnd &&
            change->currentEnd <= length && previous.size() - change->previousEnd == length - change->currentEnd &&
            source.TrySlice(change->begin, change->currentEnd, result.edit) == SourceResult::Success)
        {
            result.composed     = true;
            result.previous     = published;
            result.previousText = previous;
            result.begin        = change->begin;
            result.previousEnd  = change->previousEnd;
            result.currentEnd   = change->currentEnd;
            result.length       = length;
            ::DxUi::Detail::Work().rich.markdownSourceUnitsMaterialized += result.edit.size();
            return result;
        }
    }
    result.flat = source.Text();
    ::DxUi::Detail::Work().rich.markdownSourceUnitsMaterialized += result.flat.size();
    return result;
}
} // namespace
MarkdownResult MarkdownParser::TryBegin(const SourceSnapshot& source,
                                        std::uint64_t revision,
                                        MarkdownProfile profile,
                                        std::optional<MarkdownExtensions> extensions)
{
    Failure::Scope failureScope;
    MarkdownExtensions enabled{};
    if (! TryResolveExtensions(profile, extensions, enabled))
        return MarkdownResult::InvalidProfile;
    const auto change = _publishedSource ? std::optional(source.ChangedRangeFrom(*_publishedSource)) : std::nullopt;
    if (change && change->kind == SourceChangeKind::Unchanged && _published && _published->Revision() == revision && _published->Profile() == profile &&
        _published->Extensions() == enabled && ! _published->_sourceRegionRequest)
    {
        Cancel();
        _publishedSource = source;
        return MarkdownResult::Success;
    }
    Preparation::Begin(*this, SnapshotSource(source, _published, change), revision, profile, enabled, change, std::nullopt, source);
    if (_preparation)
        _preparation->snapshot = source;
    else
        _publishedSource = source;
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
    const auto change = _publishedSource ? std::optional(source.ChangedRangeFrom(*_publishedSource)) : std::nullopt;
    Preparation::Begin(*this, SnapshotSource(source, _published, change), revision, profile, enabled, change, region, source);
    if (_preparation)
        _preparation->snapshot = source;
    else
        _publishedSource = source;
    return MarkdownResult::Success;
}
void MarkdownParser::BeginSource(std::wstring_view source,
                                 std::uint64_t revision,
                                 MarkdownProfile profile,
                                 MarkdownExtensions extensions,
                                 std::optional<SourceChangeRange> change,
                                 std::optional<MarkdownSourceRegion> sourceRegion)
{
    MarkdownNewSource text;
    text.flat.assign(source);
    Preparation::Begin(*this, std::move(text), revision, profile, extensions, change, sourceRegion, std::nullopt);
}
MarkdownAdvance MarkdownParser::Advance(std::size_t maximumWorkUnits)
{
    Failure::Scope failureScope;
    if (! _preparation)
        return {_published ? MarkdownPreparationStatus::Complete : MarkdownPreparationStatus::Idle};
    ++::DxUi::Detail::Work().rich.markdownAdvances;
    MarkdownAdvance result{MarkdownPreparationStatus::Pending};
    auto& pending = *_preparation;
    while (result.workUnits < maximumWorkUnits)
    {
        ++result.workUnits;
        if (pending.assembled)
        {
            _nextNodeIdentity = pending.nextIdentity;
            _publishedSource  = std::move(pending.snapshot);
            _published        = std::move(pending.published);
            _preparation.reset();
            result.status = MarkdownPreparationStatus::Complete;
            break;
        }
        if (! pending.Step())
        {
            _preparation.reset();
            result.status = MarkdownPreparationStatus::Failed;
            result.result = MarkdownResult::CapacityExceeded;
            break;
        }
    }
    return result;
}
} // namespace DxUi::RichText
