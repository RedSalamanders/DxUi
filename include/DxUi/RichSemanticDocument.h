#pragma once
#include <DxUi/RichAccessibilityText.h>
#include <DxUi/RichMarkdown.h>
#include <DxUi/RichSemantic.h>
#include <optional>

namespace DxUi::RichText
{
namespace Detail
{
struct SemanticExtensions;
struct SemanticExtensionAccess;
struct SemanticProjectionIndex;
struct NativeSourceFallback;
struct DisclosureOverride
{
    std::uint64_t identity{};
    bool expanded{};
    bool operator==(const DisclosureOverride&) const = default;
};
} // namespace Detail
enum class SemanticRole
{
    Document,
    Paragraph,
    Heading,
    Quote,
    List,
    ListItem,
    Code,
    Html,
    Table,
    Row,
    Cell,
    Link,
    Image,
    Task,
    Rule,
    Metadata,
    Footnote,
    FootnoteReference,
    FootnoteBacklink,
    Diagram,
    Math,
    Disclosure,
    Callout,
    DefinitionList,
    DefinitionTerm,
    DefinitionDescription,
    Abbreviation
};
// A record read from SemanticDocument::Elements() (API revision 6): a value with absolute positions and indices, whose
// name, destination and title are views borrowed from the publication (keep the SemanticDocument alive while you use
// them; copy into a std::wstring to keep one longer).
struct SemanticElement
{
    SemanticRole role{};
    MarkdownRange source, display, taskMarker;
    std::size_t parent = MarkdownNoNode, firstChild = MarkdownNoNode, nextSibling = MarkdownNoNode;
    std::uint64_t blockIdentity{};
    std::size_t syntaxNode = MarkdownNoNode;
    unsigned heading{};
    MarkdownTask task{};
    MarkdownAlignment alignment{};
    bool tableHeader{}, nativeHtml{}, wiki{}, disclosureExpanded{};
    std::size_t rows{}, columns{};
    unsigned imageWidth{}, imageHeight{}; // Authored DIP size; zero means intrinsic.
    std::wstring_view name, destination, title;
};
struct SemanticParagraph
{
    MarkdownRange display;
    std::size_t element{}, syntaxNode{}, table = MarkdownNoNode, row{}, column{}, columns{};
    unsigned indent{}, flags{}, heading{};
    MarkdownAlignment alignment{};
    // Native preparation measures a shared gutter per List. The generated
    // prefix retains its original display ownership and syntax ListItem owner.
    std::size_t markerEnd{}, markerOwner = MarkdownNoNode;
    std::size_t emptyInsertion = MarkdownNoNode;
};
// Immutable source-ordered heading index. `source` is the whole authored
// owner, `target` is the same source range used by fragment navigation.
// A record read from SemanticDocument::Headings(): name and slug are views borrowed from the publication.
struct SemanticHeading
{
    std::size_t element{};
    unsigned level{};
    MarkdownRange source, target;
    std::wstring_view name, slug;
};
namespace Detail
{
// Library-private storage of a semantic publication. The public records above are computed from it when read; no
// consumer names these.
struct SemanticElementData
{
    SemanticElementData() : name(0u, L' '), destination(0u, L' '), title(0u, L' ')
    {
    }
    SemanticElementData(const SemanticElementData&)            = default;
    SemanticElementData& operator=(const SemanticElementData&) = default;
    SemanticRole role{};
    MarkdownRange source, display, taskMarker;
    std::size_t parent = MarkdownNoNode, firstChild = MarkdownNoNode, nextSibling = MarkdownNoNode;
    std::uint64_t blockIdentity{};
    std::size_t syntaxNode = MarkdownNoNode;
    unsigned heading{};
    MarkdownTask task{};
    MarkdownAlignment alignment{};
    bool tableHeader{}, nativeHtml{}, wiki{}, disclosureExpanded{};
    std::size_t rows{}, columns{};
    unsigned imageWidth{}, imageHeight{};
    std::wstring name, destination, title;
};
struct SemanticHeadingData
{
    SemanticHeadingData() : name(0u, L' '), slug(0u, L' ')
    {
    }
    SemanticHeadingData(const SemanticHeadingData&)            = default;
    SemanticHeadingData& operator=(const SemanticHeadingData&) = default;
    std::size_t element{};
    unsigned level{};
    MarkdownRange source, target;
    std::wstring name, slug;
};
struct SemanticDisplayMapAccess;
} // namespace Detail
// Internal navigation never changes source. Generated backlinks own an empty
// source range; their target points to the complete original reference marker.
struct SemanticNavigation
{
    std::size_t element{};
    MarkdownRange target;
};
enum class SemanticDiagnosticKind
{
    UnsupportedDiagram,
    MalformedDiagram,
    DiagramCapacity,
    UnclosedDiagram,
    EmptyDiagram,
    UnsupportedMath,
    MathCapacity,
    ImageCapacity
};
struct SemanticDiagnostic
{
    SemanticDiagnosticKind kind{};
    MarkdownRange source;
    std::size_t element{};
};
// A semantic publication's map between source and display coordinates (API revision 6). Its display text and spans are
// part of the publication and, like its records, are not one contiguous array: read the display text by unit, through
// Display() or by range with DisplayText(range, buffer), and the spans through a sequence. The coordinate queries have
// SourceDisplayMap's signatures and meaning. The source is the publication's Syntax()->Source(). An offset or index at or
// past the end, and a reversed or out-of-range display range given to DisplayText, is a contract failure in every
// configuration (E_BOUNDS); TryDisplayText reports it instead.
class SemanticDisplayMap
{
public:
    SemanticDisplayMap(const SemanticDisplayMap&)            = delete;
    SemanticDisplayMap& operator=(const SemanticDisplayMap&) = delete;
    std::size_t SourceLength() const noexcept;
    std::size_t DisplayLength() const noexcept;
    // The display text, read by unit or by range; not one contiguous string.
    TextSequence Display() const noexcept;
    wchar_t DisplayUnitAt(std::size_t displayOffset) const noexcept;
    // [range.first, range.last) of the display text: a view of the publication when it lies in one stored piece,
    // otherwise assembled in buffer; valid while the publication and buffer are.
    std::wstring_view DisplayText(MarkdownRange range, std::wstring& buffer) const;
    [[nodiscard]] SourceResult TryDisplayText(MarkdownRange range, std::wstring& buffer, std::wstring_view& output) const;
    RecordSequence<DisplaySpan> Spans() const noexcept;
    std::size_t ToDisplay(std::size_t sourceOffset, MappingAffinity affinity = MappingAffinity::Leading) const;
    std::size_t ToSource(std::size_t displayOffset, MappingAffinity affinity = MappingAffinity::Leading) const;
    [[nodiscard]] SourceResult TryToDisplay(std::size_t sourceOffset, MappingAffinity affinity, std::size_t& output) const noexcept;
    [[nodiscard]] SourceResult TryToSource(std::size_t displayOffset, MappingAffinity affinity, std::size_t& output) const noexcept;
    std::vector<MarkdownRange> DisplayRanges(MarkdownRange source) const;
    std::vector<MarkdownRange> SourceRanges(MarkdownRange display) const;
    [[nodiscard]] SourceResult TryDisplayRanges(MarkdownRange source, std::vector<MarkdownRange>& output) const;
    [[nodiscard]] SourceResult TrySourceRanges(MarkdownRange display, std::vector<MarkdownRange>& output) const;
    std::size_t SnapDisplayBoundary(std::size_t displayOffset, MappingAffinity affinity) const;
    [[nodiscard]] SourceResult TrySnapDisplayBoundary(std::size_t displayOffset, MappingAffinity affinity, std::size_t& output) const noexcept;

private:
    SemanticDisplayMap() noexcept = default;
    // Today the publication keeps one flat map; block-shared storage replaces it without changing this surface.
    std::shared_ptr<const SourceDisplayMap> map_;
    friend class SemanticDocument;
    friend class SemanticBuilder;
    friend struct Detail::SemanticDisplayMapAccess;
};
// One immutable semantic publication. Raw source remains in Syntax(); rendered
// values never replace source ACPs. Only the documented balanced native HTML
// subset is projected; other HTML stays literal. There is no DOM, script,
// remote fetching or implicit navigation. Images are atomic alternatives.
class SemanticDocument
{
public:
    static constexpr std::size_t MaximumElements         = 32768u;
    static constexpr std::size_t MaximumParagraphs       = 4096u;
    SemanticDocument(const SemanticDocument&)            = delete;
    SemanticDocument& operator=(const SemanticDocument&) = delete;
    const std::shared_ptr<const MarkdownSyntax>& Syntax() const noexcept
    {
        return syntax_;
    }
    const std::shared_ptr<const AccessibilityLabels>& AccessibilityLabelSet() const noexcept
    {
        return labels_;
    }
    // Process-local publication identity, distinct even when the same syntax
    // is rendered again after disabling/re-enabling semantic presentation.
    std::uint64_t Identity() const noexcept
    {
        return identity_;
    }
    const SemanticDisplayMap& Map() const noexcept
    {
        return map_;
    }
    bool HasCallouts() const noexcept
    {
        return hasCallouts_;
    }
    bool HasPropertiesBody() const noexcept
    {
        return hasPropertiesBody_;
    }
    // Records are read by value (RichRecords.h): see the lifetime note there.
    RecordSequence<SemanticElement> Elements() const noexcept;
    RecordSequence<SemanticParagraph> Paragraphs() const noexcept;
    RecordSequence<SemanticHeading> Headings() const noexcept;
    // Accepts a leading # and percent-encoded UTF-8; # alone addresses document start.
    std::optional<MarkdownRange> ResolveHeadingFragment(std::wstring_view fragment) const;
    RecordSequence<SemanticNavigation> Navigation() const noexcept;
    std::optional<MarkdownRange> NavigationTarget(std::size_t element) const noexcept;
    // Visible source-bearing code/HTML/metadata leaf, or the active opaque
    // editor. Revision-local eligibility only; the retained owner guards actions.
    std::optional<std::size_t> SourceEditingNode(std::size_t element) const noexcept;
    std::optional<MarkdownRange> SourceEditingRange(std::size_t element) const noexcept;
    bool IsSourceEditingElement(std::size_t element) const noexcept;
    // Native extension diagnostics own exact raw source ranges. Human-readable
    // explanations live in the named element's title; Syntax() remains immutable.
    RecordSequence<SemanticDiagnostic> Diagnostics() const noexcept;
    // Revision-local syntax index of the code/HTML/metadata leaf presented as
    // exact source, including fences/prefixes/EOLs. Other leaves keep semantics.
    // MarkdownNoNode denotes the ordinary semantic presentation.
    std::size_t SourceBlock() const noexcept
    {
        return sourceBlock_;
    }
    RecordSequence<StyleRun> Runs() const noexcept;
    // Complete source partition for accessibility Format units. Hidden syntax
    // has Regular style; transformed values retain their complete raw owner.
    // Generated/repeated display text never invents another source interval.
    RecordSequence<StyleRun> SourceRuns() const noexcept;

private:
    explicit SemanticDocument(std::shared_ptr<const MarkdownSyntax> syntax);
    std::shared_ptr<const MarkdownSyntax> syntax_;
    std::shared_ptr<const AccessibilityLabels> labels_;
    std::uint64_t identity_{};
    bool hasCallouts_{}, hasPropertiesBody_{};
    SemanticDisplayMap map_;
    std::vector<Detail::SemanticElementData> elements_;
    std::vector<SemanticParagraph> paragraphs_;
    std::vector<SemanticNavigation> navigation_;
    std::vector<Detail::SemanticHeadingData> headings_;
    std::vector<StyleRun> runs_, sourceRuns_;
    // Optional document-level state keeps native graphs out of ordinary inline
    // values and unrelated controls. No SDK/host resource belongs to semantics.
    std::shared_ptr<Detail::SemanticExtensions> extensions_;
    // Where each top-level block's output starts, so the next revision can
    // reuse unchanged blocks. Library-private; never part of the published values.
    std::shared_ptr<const Detail::SemanticProjectionIndex> projection_;
    std::size_t sourceBlock_ = MarkdownNoNode;
    friend class SemanticBuilder;
    friend struct Detail::SemanticExtensionAccess;
};
// Visit prose word units in an explicit display interval. Text and source ranges
// are borrowed for each synchronous callback; false stops traversal. A word
// intersecting the interval is returned whole. The
// caller keeps the immutable document alive and checks its publication identity
// before applying suggestions or decorations. Passing a null callback counts
// without producing ranges; invalid display ranges are checked before callbacks.
using SemanticWordVisitor = bool (*)(void* context, std::wstring_view text, MarkdownRange display, std::span<const MarkdownRange> source);
std::size_t VisitSemanticWords(const SemanticDocument& document, MarkdownRange display, SemanticWordVisitor visitor, void* context);
[[nodiscard]] SourceResult TryVisitSemanticWords(
    const SemanticDocument& document, MarkdownRange display, SemanticWordVisitor visitor, void* context, std::size_t& count);
std::size_t CountWords(const SemanticDocument& document);
// Generate bounded Markdown links from the immutable heading index. It does
// not mutate source or create an in-document [TOC] object.
std::wstring BuildHeadingTableOfContents(const SemanticDocument& document);
[[nodiscard]] SourceResult TryBuildHeadingTableOfContents(const SemanticDocument& document, std::wstring& output);
// Owner-serialized pure preparation. Each advance resumes block/inline events;
// one bounded leaf normalization/value tokenization, image alternative or final
// map/index build is indivisible. Budgets count events, not wall-clock deadlines.
// Checked Begin refusals retain pending and published work. An Advance capacity
// failure retires staged work and retains the previous publication; a zero
// budget is rejected without retiring staging. Explicit retry is legal.
enum class SoftBreakPolicy
{
    Space,
    LineBreak
};
class SemanticBuilder
{
public:
    SemanticBuilder() noexcept;
    ~SemanticBuilder() noexcept;
    SemanticBuilder(const SemanticBuilder&)            = delete;
    SemanticBuilder& operator=(const SemanticBuilder&) = delete;
    // Changed immutable labels retire pending/published semantics. Held documents
    // remain immutable; source and the next Begin request are otherwise unchanged.
    void SetAccessibilityLabels(std::shared_ptr<const AccessibilityLabels> labels) noexcept;
    void SetSoftBreakPolicy(SoftBreakPolicy policy);
    [[nodiscard]] SourceResult TrySetSoftBreakPolicy(SoftBreakPolicy policy);
    const std::shared_ptr<const AccessibilityLabels>& AccessibilityLabelSet() const noexcept
    {
        return labels_;
    }
    void Begin(std::shared_ptr<const MarkdownSyntax> syntax);
    [[nodiscard]] SourceResult TryBegin(std::shared_ptr<const MarkdownSyntax> syntax);
    // One current source-bearing block; this does not alter syntax or source.
    // Invalid/non-leaf and hidden literal-declaration descendants are rejected
    // before replacing pending work.
    void Begin(std::shared_ptr<const MarkdownSyntax> syntax, std::size_t sourceBlock);
    [[nodiscard]] SourceResult TryBegin(std::shared_ptr<const MarkdownSyntax> syntax, std::size_t sourceBlock);
    MarkdownAdvance Advance(std::size_t maximumEvents = 4096u);
    void Cancel() noexcept;
    void Clear() noexcept;
    bool HasPendingPreparation() const noexcept;
    std::shared_ptr<const SemanticDocument> Published() const noexcept;

private:
    // Host-owned geometry rejection is presentation state for one layout key.
    // It never edits syntax and is not a consumer-authored source mask.
    void BeginWithNativeFallbacks(std::shared_ptr<const MarkdownSyntax> syntax,
                                  std::size_t sourceBlock,
                                  std::span<const Detail::NativeSourceFallback> sourceObjects,
                                  std::span<const Detail::DisclosureOverride> disclosures = {});
    [[nodiscard]] SourceResult TryBeginWithNativeFallbacks(std::shared_ptr<const MarkdownSyntax> syntax,
                                                           std::size_t sourceBlock,
                                                           std::span<const Detail::NativeSourceFallback> sourceObjects,
                                                           std::span<const Detail::DisclosureOverride> disclosures = {});
    struct Preparation;
    std::unique_ptr<Preparation> next_;
    std::shared_ptr<const SemanticDocument> published_;
    std::shared_ptr<const AccessibilityLabels> labels_;
    SoftBreakPolicy softBreakPolicy_ = SoftBreakPolicy::Space;
    friend struct Detail::SemanticExtensionAccess;
};
} // namespace DxUi::RichText
