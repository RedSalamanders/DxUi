#pragma once
#include <DxUi/RichDocument.h>
#include <DxUi/RichRecords.h>
#include <array>
#include <optional>
#include <span>

namespace DxUi::RichText
{
// Requested dialect, carried in every result. Parser conformance and native
// semantic rendering/editing have separate qualification gates; see rich-text docs.
enum class MarkdownProfile
{
    CommonMark0312,
    Gfm029,
    RichMarkdown
};
enum class MarkdownExtensions : unsigned
{
    None             = 0u,
    Tables           = 1u,
    TaskLists        = 2u,
    Strikethrough    = 4u,
    Autolinks        = 8u,
    TagFilter        = 16u,
    All              = 31u,
    Highlight        = 32u,
    Superscript      = 64u,
    Subscript        = 128u,
    Inserted         = 256u,
    WikiLinks        = 512u,
    RichAll          = 1023u,
    DefinitionLists  = 1024u,
    Abbreviations    = 2048u,
    RichOptionalMask = 4095u
};
constexpr MarkdownExtensions operator|(MarkdownExtensions a, MarkdownExtensions b) noexcept
{
    return static_cast<MarkdownExtensions>(static_cast<unsigned>(a) | static_cast<unsigned>(b));
}
constexpr bool HasMarkdownExtension(MarkdownExtensions enabled, MarkdownExtensions feature) noexcept
{
    return (static_cast<unsigned>(enabled) & static_cast<unsigned>(feature)) != 0u;
}
struct MarkdownRange
{
    std::size_t first{}, last{};
    bool operator==(const MarkdownRange&) const = default;
};
enum class MarkdownBlockKind
{
    Paragraph,
    BlankLine,
    AtxHeading,
    SetextHeading,
    ThematicBreak,
    FencedCode,
    Document,
    BlockQuote,
    List,
    ListItem,
    IndentedCode,
    HtmlBlock,
    ReferenceDefinition,
    Table,
    TableRow,
    TableCell,
    FrontMatter,
    FootnoteDefinition,
    // Explicit source-edit presentation hint, never inferred by ordinary
    // CommonMark/GFM parsing. Its complete physical lines remain opaque.
    SourceEditor
};
struct MarkdownBlock
{
    MarkdownBlockKind kind{};
    MarkdownRange source, content;
    // Auxiliary source metadata varies by block kind: fence info, footnote
    // marker, front-matter opening marker, or the exact list-marker token.
    MarkdownRange info;
    unsigned heading{}, fenceIndent{};
    wchar_t fenceMarker{};
    std::size_t fenceLength{};
    bool closed = true;
};
inline constexpr std::size_t MarkdownNoNode = static_cast<std::size_t>(-1);
enum class MarkdownAlignment
{
    None,
    Left,
    Center,
    Right
};
enum class MarkdownTask
{
    None,
    Unchecked,
    Checked
};
// RichMarkdown alone recognizes a leading metadata envelope. This identifies
// its language, not a successful metadata validation or a reserialization API.
enum class MarkdownFrontMatterKind
{
    None,
    Yaml,
    Toml
};
enum class MarkdownDiagnosticCode
{
    UnclosedFrontMatter,
    DuplicateFootnoteDefinition,
    UndefinedFootnote,
    InvalidTomlFrontMatter,
    TomlFrontMatterCapacity,
    InvalidYamlFrontMatter,
    DuplicateYamlKey,
    UnresolvedYamlAlias,
    YamlFrontMatterCapacity
};
// Diagnostics name exact raw source ranges in this immutable publication.
// They do not change source or carry SDK/UI objects. Closed metadata envelopes
// are validated within documented admission limits; capacity is distinct from
// invalid content.
struct MarkdownDiagnostic
{
    MarkdownDiagnosticCode code{};
    MarkdownRange source;
    std::size_t node = MarkdownNoNode;
};
enum class MarkdownInlineKind
{
    Text,
    SoftBreak,
    HardBreak,
    Code,
    Emphasis,
    Strong,
    Strikethrough,
    Link,
    Image,
    Html,
    FootnoteReference,
    Math,
    SourceEditor,
    Highlight,
    Superscript,
    Subscript,
    Inserted
};
// Resolved inline values, with original spelling retained in Source(). Indices
// are revision-local. source encloses delimiters and any stripped line prefixes;
// value/destination/title are semantic values, not an editing coordinate map.
// A record read from MarkdownSyntax::Inlines(): its views borrow from the parse.
struct MarkdownInline
{
    MarkdownInlineKind kind{};
    MarkdownRange source;
    std::size_t firstChild = MarkdownNoNode, nextSibling = MarkdownNoNode;
    std::wstring_view value, destination, title;
    // UTF-16 offsets in an opaque Html value whose '<' is filtered by GFM.
    // This is the tagfilter extension, not an HTML sanitizer or execution API.
    RecordSequence<std::size_t> filteredHtmlOpeners;
    bool wiki = false; // Destination is an unresolved application-owned wiki target.
};
// Optional extension metadata does not enlarge every ordinary inline node.
struct MarkdownFootnoteReference
{
    std::size_t inlineNode{}, footnote = MarkdownNoNode, occurrence{};
};
// A record read from MarkdownSyntax::Footnotes(): its views borrow from the parse.
struct MarkdownFootnote
{
    std::wstring_view label; // Normalized identity; exact spelling stays in Source().
    std::size_t definition = MarkdownNoNode, ordinal{};
    RecordSequence<std::size_t> references; // Final dense inline indexes, reachable reading order.
};
// Tree indices are revision-local; identities belong to DocumentIdentity().
// Container source ranges include their prefixes and overlap their descendants.
// Blank trivia stays in Blocks()/Source(), rather than becoming semantic nodes.
struct MarkdownContentLine
{
    MarkdownRange source;
    unsigned leadingSpaces{}; // Unconsumed columns of a partially consumed tab.
};
// A physical line accepted as empty after the block recognizer consumed its
// container prefixes. This is source trivia, not a semantic text node. Offsets
// include the original EOL; insertion is before it. Owner is revision-local.
struct MarkdownEmptyLine
{
    MarkdownRange source;
    std::size_t insertion{}, owner{};
    unsigned indent{};
};
// A record read from MarkdownSyntax::Nodes(): its line sequence borrows from the parse.
struct MarkdownNode
{
    MarkdownBlock block;
    std::uint64_t identity{};
    std::size_t parent = MarkdownNoNode, firstChild = MarkdownNoNode, nextSibling = MarkdownNoNode;
    RecordSequence<MarkdownContentLine> lines;
    MarkdownRange label, destination, title;
    unsigned listStart{}, contentIndent{}, htmlType{};
    wchar_t listMarker{};
    bool tight              = true;
    std::size_t firstInline = MarkdownNoNode;
    MarkdownAlignment alignment{};
    MarkdownTask task{};
    bool tableHeader{};
    MarkdownFrontMatterKind frontMatterKind{};
};
namespace Detail
{
struct MarkdownSyntaxAccess;
// Library-private storage of a parse. The public records above are computed from it when read; no consumer names these.
struct MarkdownInlineData
{
    MarkdownInlineData() : value(0u, L' '), destination(0u, L' '), title(0u, L' '), filteredHtmlOpeners(0u)
    {
    }
    MarkdownInlineData(const MarkdownInlineData&)            = default;
    MarkdownInlineData& operator=(const MarkdownInlineData&) = default;
    MarkdownInlineKind kind{};
    MarkdownRange source;
    std::size_t firstChild = MarkdownNoNode, nextSibling = MarkdownNoNode;
    std::wstring value, destination, title;
    std::vector<std::size_t> filteredHtmlOpeners;
    bool wiki = false;
};
struct MarkdownFootnoteData
{
    MarkdownFootnoteData() : label(0u, L' '), references(0u)
    {
    }
    MarkdownFootnoteData(const MarkdownFootnoteData&)            = default;
    MarkdownFootnoteData& operator=(const MarkdownFootnoteData&) = default;
    std::wstring label;
    std::size_t definition = MarkdownNoNode, ordinal{};
    std::vector<std::size_t> references;
};
struct MarkdownNodeData
{
    // MSVC Debug's default/move vector constructors are noexcept but allocate
    // iterator proxies. Empty-size/copy construction is fallible, so allocation
    // injection can unwind staging rather than terminating the process.
    MarkdownNodeData() : lines(0u)
    {
    }
    MarkdownNodeData(const MarkdownNodeData&)            = default;
    MarkdownNodeData& operator=(const MarkdownNodeData&) = default;
    MarkdownBlock block;
    std::uint64_t identity{};
    std::size_t parent = MarkdownNoNode, firstChild = MarkdownNoNode, nextSibling = MarkdownNoNode;
    std::vector<MarkdownContentLine> lines;
    MarkdownRange label, destination, title;
    unsigned listStart{}, contentIndent{}, htmlType{};
    wchar_t listMarker{};
    bool tight              = true;
    std::size_t firstInline = MarkdownNoNode;
    MarkdownAlignment alignment{};
    MarkdownTask task{};
    bool tableHeader{};
    MarkdownFrontMatterKind frontMatterKind{};
};
} // namespace Detail
struct MarkdownBlockStatistics
{
    // Prefix metadata/cursor visits and container closure visits. These are
    // deterministic diagnostic counters, not elapsed-time or total CPU bounds.
    std::size_t prefixInspectionUnits{}, containerFinalizations{}, reusedClosedRoots{};
};
struct MarkdownInlineStatistics
{
    // Deterministic autolink indexing/candidate visits and suffix decoding.
    // These are algorithm diagnostics, not allocator or elapsed-time limits.
    std::size_t autolinkInspectionUnits{}, autolinkDecodedUnits{}, wikiInspectionUnits{};
};
enum class MarkdownSourceRegionKind
{
    Block,
    Inline
};
enum class MarkdownInlineSourceKind
{
    Math,
    Link,
    Image
};
struct MarkdownSourceRegion
{
    MarkdownRange source;
    std::uint64_t session{};
    MarkdownSourceRegionKind kind                      = MarkdownSourceRegionKind::Block;
    MarkdownInlineSourceKind inlineKind                = MarkdownInlineSourceKind::Math;
    bool operator==(const MarkdownSourceRegion&) const = default;
};
// Context-free lexical candidates. Inline precedence (code, HTML, links,
// delimiters) must resolve them before using their values for rich rendering.
// In particular, an entity-looking candidate inside code is still literal code.
enum class MarkdownLexemeKind
{
    Text,
    EscapedPunctuation,
    CharacterReference,
    LineEnding,
    NulReplacement
};
struct MarkdownLexeme
{
    MarkdownLexemeKind kind{};
    MarkdownRange source;
    std::array<wchar_t, 4> value{};
    std::size_t valueLength{};
};

// An owned exact source plus lossless partitions. Sibling block ranges and,
// separately, lexeme ranges cover every original UTF-16 unit exactly once.
// Delimiters, unknown syntax, CR/LF/CRLF and NUL are never reconstructed from
// decoded output. No public mutator; readers can retain a published revision.
class MarkdownSyntax
{
public:
    // Combined block/inline staging budget, independent of source length.
    // Temporary shells count until their compacting pass finishes. Capacity
    // failure throws length_error without publishing a partial syntax tree.
    static constexpr std::size_t MaximumNodeRecords  = 32768u;
    MarkdownSyntax(const MarkdownSyntax&)            = delete;
    MarkdownSyntax& operator=(const MarkdownSyntax&) = delete;
    // The exact source, read unit by unit or by range; not one contiguous string (API revision 6).
    TextSequence Source() const noexcept;
    std::uint64_t Revision() const noexcept;
    MarkdownProfile Profile() const noexcept;
    MarkdownExtensions Extensions() const noexcept;
    RecordSequence<MarkdownBlock> Blocks() const noexcept;
    // Node zero is the document. Follow firstChild/nextSibling for source order;
    // finalizing reference definitions can append nodes after their siblings.
    RecordSequence<MarkdownNode> Nodes() const noexcept;
    RecordSequence<MarkdownEmptyLine> EmptyLines() const noexcept;
    std::uint64_t DocumentIdentity() const noexcept;
    MarkdownBlockStatistics BlockStatistics() const noexcept;
    MarkdownInlineStatistics InlineStatistics() const noexcept;
    // A hinted syntax is an editing presentation, not a canonical grammar
    // result. The effective envelope expands to complete physical lines.
    std::optional<MarkdownSourceRegion> SourceRegion() const noexcept;
    std::size_t SourceRegionNode() const noexcept;
    RecordSequence<MarkdownLexeme> Lexemes() const noexcept;
    // Dense semantic forest rooted by each leaf's firstInline. Opaque HTML
    // blocks also have an Html value. Retired delimiter/bracket shells are gone.
    RecordSequence<MarkdownInline> Inlines() const noexcept;
    RecordSequence<MarkdownDiagnostic> Diagnostics() const noexcept;
    RecordSequence<MarkdownFootnote> Footnotes() const noexcept;
    RecordSequence<MarkdownFootnoteReference> FootnoteReferences() const noexcept;
    std::optional<MarkdownFootnoteReference> FootnoteReferenceFor(std::size_t inlineNode) const noexcept;
    // A view into the parse when the range lies in one stored piece, otherwise assembled in buffer. Either way it stays
    // valid while the parse and buffer do. An invalid range is a contract failure; TrySlice reports it instead.
    std::wstring_view Slice(MarkdownRange range, std::wstring& buffer) const;
    // A view of a range inside one top-level block (the own range of any node other than the document, of any inline,
    // content line or lexeme): the parse stores no range across top-level blocks contiguously, so such a range is a
    // contract failure (E_BOUNDS); use Slice(range, buffer) for a selection or any range a caller computes. An empty
    // range is accepted at every offset in [0, Source().size()]; a reversed or out-of-range one is E_INVALIDARG.
    std::wstring_view SliceInBlock(MarkdownRange range) const;
    std::wstring_view LexemeValue(std::size_t index) const;
    [[nodiscard]] SourceResult TrySlice(MarkdownRange range, std::wstring& buffer, std::wstring_view& result) const noexcept;
    [[nodiscard]] SourceResult TryLexemeValue(std::size_t index, std::wstring_view& result) const noexcept;
    [[nodiscard]] SourceResult TryLexemeSourceAnchor(std::size_t index, std::size_t valueOffset, bool trailing, std::size_t& result) const noexcept;
    // Text has source-backed interior ACPs; transformed values have explicit
    // leading/trailing anchors, including multi-scalar named entity expansion.
    // This is lexical affinity, not yet a formatted-document editing command.
    std::size_t LexemeSourceAnchor(std::size_t index, std::size_t valueOffset, bool trailing = false) const;

private:
    explicit MarkdownSyntax(std::wstring_view source,
                            std::uint64_t revision,
                            MarkdownProfile profile,
                            MarkdownExtensions extensions,
                            std::optional<MarkdownSourceRegion> sourceRegion);
    explicit MarkdownSyntax(std::shared_ptr<const MarkdownSyntax> parsedDataOwner,
                            std::uint64_t revision,
                            MarkdownProfile profile,
                            MarkdownExtensions extensions,
                            std::uint64_t documentIdentity);
    std::wstring source_;
    std::uint64_t revision_{};
    MarkdownProfile profile_{};
    MarkdownExtensions extensions_{};
    std::vector<MarkdownBlock> blocks_;
    std::vector<MarkdownLexeme> lexemes_;
    std::vector<Detail::MarkdownNodeData> nodes_;
    std::vector<MarkdownEmptyLine> emptyLines_;
    std::vector<Detail::MarkdownInlineData> inlines_;
    std::vector<MarkdownDiagnostic> diagnostics_;
    std::vector<Detail::MarkdownFootnoteData> footnotes_;
    std::vector<MarkdownFootnoteReference> footnoteReferences_;
    std::uint64_t documentIdentity_{};
    MarkdownBlockStatistics blockStatistics_;
    MarkdownInlineStatistics inlineStatistics_;
    std::optional<MarkdownSourceRegion> sourceRegionRequest_;
    // A borrowed parse wrapper owns no AST/string data. Its sole owner is an
    // original parsed result, never another wrapper; revision and document
    // identity remain local to the adopting parser.
    std::shared_ptr<const MarkdownSyntax> parsedDataOwner_;
    [[nodiscard]] const MarkdownSyntax& ParsedData() const noexcept;
    std::size_t sourceRegionNode_ = MarkdownNoNode;
    friend class MarkdownParser;
    friend struct Detail::MarkdownSyntaxAccess;
};

enum class MarkdownPreparationStatus
{
    Idle,
    Pending,
    Complete,
    Failed
};
enum class MarkdownResult
{
    Success,
    InvalidProfile,
    InvalidSource,
    InvalidRange,
    CapacityExceeded
};
struct MarkdownAdvance
{
    MarkdownPreparationStatus status{};
    std::size_t workUnits{};
    // Failed retires only staged work; the previous publication remains usable.
    MarkdownResult result{MarkdownResult::Success};
};
// Owned parser, no foreign implementation/dependency, worker, host or graphics.
// Begin copies/validates bounded source. Advance resumes source/lexical cursors,
// generated table cells, root partitions, reference/inline/autolink preparation, dense forest indexes
// and block identity reconciliation. A physical-line transition, reference
// finalization, construct lookahead and emphasis resolution are bounded
// indivisible operations; they can inspect more than one source unit. Budgets
// count steps, not character visits, allocator time or wall-clock deadlines.
// Each revision reparses blocks/inlines, so container/fence/reference dependencies cannot
// inherit the older v0 projection's line-local reuse assumptions.
class MarkdownParser
{
public:
    MarkdownParser() noexcept;
    ~MarkdownParser() noexcept;
    MarkdownParser(MarkdownParser&&) noexcept;
    MarkdownParser& operator=(MarkdownParser&&) noexcept;
    MarkdownParser(const MarkdownParser&)            = delete;
    MarkdownParser& operator=(const MarkdownParser&) = delete;
    [[nodiscard]] MarkdownResult TryBegin(std::wstring_view source,
                                          std::uint64_t revision,
                                          MarkdownProfile profile                      = MarkdownProfile::CommonMark0312,
                                          std::optional<MarkdownExtensions> extensions = std::nullopt);
    [[nodiscard]] MarkdownResult TryBegin(const SourceSnapshot& source,
                                          std::uint64_t revision,
                                          MarkdownProfile profile                      = MarkdownProfile::CommonMark0312,
                                          std::optional<MarkdownExtensions> extensions = std::nullopt);
    [[nodiscard]] MarkdownResult TryBeginSourceRegion(const SourceSnapshot& source,
                                                      std::uint64_t revision,
                                                      MarkdownSourceRegion region,
                                                      MarkdownProfile profile                      = MarkdownProfile::RichMarkdown,
                                                      std::optional<MarkdownExtensions> extensions = std::nullopt);
    // An identical pending/completed request coalesces. Equal revision numbers
    // with different source or profile are distinct requests. Failed Begin leaves
    // the previous request intact; failed Advance discards only staged work.
    // Defaults: no extensions for CommonMark; all specified GFM extensions for
    // Gfm029/RichMarkdown. Explicit options also reproduce original spec vectors
    // whose extension lists are per-example. CommonMark rejects GFM options.
    void Begin(std::wstring_view source,
               std::uint64_t revision,
               MarkdownProfile profile                      = MarkdownProfile::CommonMark0312,
               std::optional<MarkdownExtensions> extensions = std::nullopt);
    // Prefer snapshots for edits: tracked source ancestry distinguishes edits
    // among identical paragraphs. String callers use deterministic prefix/suffix
    // mapping; that fallback cannot recover which duplicate the caller deleted.
    void Begin(const SourceSnapshot& source,
               std::uint64_t revision,
               MarkdownProfile profile                      = MarkdownProfile::CommonMark0312,
               std::optional<MarkdownExtensions> extensions = std::nullopt);
    // One current-model, scalar/CRLF-safe editing envelope. A nonzero session
    // distinguishes independent scopes even at equal source/revision numbers.
    // All normal Begin overloads omit this noncanonical presentation hint.
    void BeginSourceRegion(const SourceSnapshot& source,
                           std::uint64_t revision,
                           MarkdownSourceRegion region,
                           MarkdownProfile profile                      = MarkdownProfile::RichMarkdown,
                           std::optional<MarkdownExtensions> extensions = std::nullopt);
    MarkdownAdvance Advance(std::size_t maximumWorkUnits = 4096);
    bool HasPendingPreparation() const noexcept;
    std::shared_ptr<const MarkdownSyntax> Published() const noexcept;
    // Adopt a completed immutable parse for an exact source/profile match.
    // The published wrapper receives this parser's local revision and fresh
    // document identity while sharing only the original parsed storage.
    [[nodiscard]] bool TryAdoptParsedSnapshot(const SourceSnapshot& source,
                                              std::uint64_t revision,
                                              const std::shared_ptr<const MarkdownSyntax>& syntax,
                                              MarkdownProfile profile,
                                              std::optional<MarkdownExtensions> extensions = std::nullopt);
    void Cancel() noexcept;
    void Clear() noexcept;

private:
    struct Preparation;
    std::unique_ptr<Preparation> preparation_;
    std::shared_ptr<const MarkdownSyntax> published_;
    std::uint64_t documentIdentity_{}, nextNodeIdentity_ = 1u;
    std::optional<SourceSnapshot> publishedSource_;
    void BeginSource(std::wstring_view source,
                     std::uint64_t revision,
                     MarkdownProfile profile,
                     MarkdownExtensions extensions,
                     std::optional<SourceChangeRange> change,
                     std::optional<MarkdownSourceRegion> sourceRegion = std::nullopt);
};
} // namespace DxUi::RichText
