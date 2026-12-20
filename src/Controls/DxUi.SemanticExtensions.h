#pragma once
#include "DxUi.NativeFlowchart.h"
#include "DxUi.RichSemanticValues.h"
#include <DxUi/RichMath.h>
#include <algorithm>
#include <array>

namespace DxUi::RichText::Detail
{
// Shared authored-text admission for first-strong direction and semantic words.
// Generated chrome and object alternatives never contribute language characters.
inline bool IsAuthoredSemanticSpan(DisplaySpanKind kind) noexcept
{
    return kind != DisplaySpanKind::Generated && kind != DisplaySpanKind::Object;
}
struct SemanticDiagram
{
    SemanticDiagram() : bodyUnits(0u)
    {
    }
    SemanticDiagram(const SemanticDiagram&)            = default;
    SemanticDiagram& operator=(const SemanticDiagram&) = default;
    std::size_t element{};
    MarkdownRange display;
    std::shared_ptr<const FlowchartModel> graph;
    // Logical code bodies omit container prefixes and normalize EOLs. Keep
    // provenance to translate private graph ranges back to original source.
    std::vector<SemanticValueUnit> bodyUnits;
    std::size_t sourceEnd{};
    std::optional<MarkdownRange> SourceRange(MarkdownRange body) const noexcept
    {
        if (body.first > body.last || body.last > bodyUnits.size())
            return std::nullopt;
        if (body.first == body.last)
        {
            const auto at = body.first < bodyUnits.size() ? bodyUnits[body.first].source.first : sourceEnd;
            return MarkdownRange{at, at};
        }
        return MarkdownRange{bodyUnits[body.first].source.first, bodyUnits[body.last - 1u].source.last};
    }
};
// A native rejection is presentation state for an exact source owner. Keep its
// checked cause through rebuilding; capacity is not unsupported notation.
enum class NativeFallbackReason
{
    Unsupported,
    Capacity
};
struct NativeSourceFallback
{
    MarkdownRange source;
    NativeFallbackReason reason{};
    bool operator==(const NativeSourceFallback&) const = default;
};
struct SemanticExtensions
{
    static constexpr std::size_t MaximumObjects = 128u, MaximumRecords = MathMaximumDocumentNodes;
    SemanticExtensions() : diagrams(0u), maths(0u), diagnostics(0u), images(0u), sourceObjects(0u), disclosures(0u), abbreviationNodes(0u)
    {
    }
    std::vector<SemanticDiagram> diagrams;
    struct Formula
    {
        std::size_t element{};
        std::shared_ptr<const MathExpression> expression;
        bool display{};
    };
    std::vector<Formula> maths;
    std::vector<SemanticDiagnostic> diagnostics;
    std::vector<std::size_t> images;
    std::vector<NativeSourceFallback> sourceObjects;
    std::vector<DisclosureOverride> disclosures;
    std::vector<std::size_t> abbreviationNodes;
    std::size_t candidates{}, records{};
    bool CanAdmitObject() const noexcept
    {
        return images.size() + maths.size() + diagrams.size() < MaximumObjects;
    }
    bool CanAdmitRecords(std::size_t count) const noexcept
    {
        return count <= MaximumRecords - records;
    }
};
// Block-shared semantic storage (Specs/UI/UI_ControlsAndLayout.md, "Block-incremental semantic projection"; plan item
// W7.1). A publication stores one immutable body per top-level syntax block, in sibling order, plus one tail body for the
// output that follows the last top-level block (footnote footers). Bodies are shared by reference between publications: a
// publication after an edit builds the edited blocks and takes every other body from the previous publication unchanged.
//
// Every value in a body is block-relative: display positions to the block's display start, element, paragraph and heading
// indices to the block's first ones, source positions to the top-level node's source start and syntax node indices to the
// top-level node's index (the tail stores source and node values as they are). MarkdownNoNode stays MarkdownNoNode. A
// reader adds the bases the index gives for the block, so every record comes back with the absolute values a fresh build
// gives. The index has two levels: leaves of at most 64 entries hold each block's bases relative to the leaf, and a root
// holds each leaf's absolute bases; leaves are shared between publications as long as their blocks and the block before
// them are.
//
// Reuse invariants, checked by SemanticBuilder before it shares a block:
// - A top-level block's output (elements, paragraphs, display text, spans, runs, headings, extension records) depends only
//   on its own syntax subtree, on document-wide inputs and on the boundary state the index records. Document-wide inputs
//   (footnotes, link reference definitions, front matter, abbreviation definitions, admission bounds, presentation
//   overrides) force a full build when they could change; that full build is counted by cause.
// - Every source coordinate a shared block emits lies inside its own block range, so a shared block's values follow its
//   top-level node when the edit moves it. Element and paragraph syntax indices move with the top-level node's index (the
//   parser numbers a reused subtree in the same order); Debug builds check every shared element against the new syntax.
// - The display spans, style runs and source format runs are partitions. A body keeps its pieces merged within the block;
//   the index records whether a block's first piece continues the previous block's last one (SemanticOutput::Emit's rule
//   for spans and runs, equal attributes for source runs), so the merged sequence a reader sees equals a fresh build's.
//   Blank trivia between top-level nodes has unformatted source runs; a gap that does not keeps its pieces in the block
//   after it, which is then never shared.
// - Heading slugs depend on every earlier heading: they live in a small table per block, replaced when a renumbering changes
//   a shared block's slugs while its body stays shared.
// A publication never mutates a body or a leaf after it is published, so held publications stay valid and readable from
// any thread; there is no lazy state.
struct SemanticTextRef
{
    enum class Kind : std::uint8_t
    {
        Empty,
        Display, // [first, last) of the block's display text.
        Source,  // [first, last) of the syntax source, block-relative; read through the current syntax.
        Owned    // [first, last) of the body's string pool.
    };
    Kind kind{};
    std::uint32_t first{}, last{};
};
// Builder staging of one element and one heading while a block is built (absolute values, owned strings).
struct SemanticElementData
{
    enum class NameSource : std::uint8_t
    {
        Explicit,
        Display,
        DisplayWithoutDisclosureGlyph
    };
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
    CalloutTone calloutTone{};
    NameSource nameSource{};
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
// A stored element: block-relative positions; parent kDocumentParent names element 0, nextSibling kNextTopLevel the first
// top-level element of a later block.
struct SemanticElementRecord
{
    static constexpr std::size_t kDocumentParent = MarkdownNoNode - 1u, kNextTopLevel = MarkdownNoNode - 1u;
    SemanticRole role{};
    MarkdownRange source, display, taskMarker;
    std::size_t parent = MarkdownNoNode, firstChild = MarkdownNoNode, nextSibling = MarkdownNoNode;
    std::uint64_t blockIdentity{};
    std::size_t syntaxNode = MarkdownNoNode;
    unsigned heading{};
    MarkdownTask task{};
    MarkdownAlignment alignment{};
    bool tableHeader{}, nativeHtml{}, wiki{}, disclosureExpanded{};
    CalloutTone calloutTone{};
    std::size_t rows{}, columns{};
    unsigned imageWidth{}, imageHeight{};
    SemanticTextRef name, destination, title;
};
struct SemanticHeadingRecord
{
    std::size_t element{}; // Block-relative.
    unsigned level{};
    MarkdownRange source, target;
    SemanticTextRef name; // Usually its element's name (the same display range).
};
struct SemanticBlockBody
{
    SemanticBlockBody()
        : elements(0u),
          paragraphs(0u),
          headings(0u),
          diagnostics(0u),
          navigation(0u),
          display(0u, L' '),
          spans(0u),
          runs(0u),
          sourceRuns(0u),
          gapRuns(0u),
          primaryOrder(0u),
          strings(0u, L' ')
    {
    }
    SemanticBlockBody(const SemanticBlockBody&)            = delete;
    SemanticBlockBody& operator=(const SemanticBlockBody&) = delete;
    std::vector<SemanticElementRecord> elements;
    std::vector<SemanticParagraph> paragraphs;
    std::vector<SemanticHeadingRecord> headings;
    std::vector<SemanticDiagnostic> diagnostics;
    std::vector<SemanticNavigation> navigation;
    std::wstring display;
    // Pieces of the three partitions, merged within the block. sourceRuns cover the top-level node's own source range;
    // gapRuns, when not empty, cover the blank trivia before it (a gap that is not one unformatted run).
    std::vector<DisplaySpan> spans;
    std::vector<StyleRun> runs, sourceRuns, gapRuns;
    // The primary spans in source order, when the spans are not source-monotone or hold a long run of non-primary spans.
    std::vector<std::uint32_t> primaryOrder;
    std::wstring strings;
    MarkdownBlockKind kind{};
    std::size_t sourceLength{};              // The top-level node's source length (0 for the tail).
    std::size_t topElement = MarkdownNoNode; // First top-level element (block-relative).
    std::size_t maths{}, images{}, diagrams{}, records{}, candidates{}, callouts{};
    bool absolute{};       // Source and syntax node values are stored as they are (the tail).
    bool local     = true; // Every span's source lies in the block's own source range.
    bool shareable = true; // A later publication may take this body (false when its gap keeps its own pieces).
};
// Heading slugs of one block, in heading order.
struct SemanticSlugs
{
    SemanticSlugs() : text(0u, L' '), ends(0u)
    {
    }
    SemanticSlugs(const SemanticSlugs&)            = delete;
    SemanticSlugs& operator=(const SemanticSlugs&) = delete;
    std::wstring text;
    std::vector<std::uint32_t> ends;
    std::wstring_view Slug(std::size_t index) const noexcept
    {
        const auto first = index ? ends[index - 1u] : 0u;
        return std::wstring_view(text).substr(first, ends[index] - first);
    }
};
enum SemanticBase : unsigned
{
    BaseNode,
    BaseSource,
    BaseDisplay,
    BaseElement,
    BaseParagraph,
    BaseHeading,
    BaseDiagnostic,
    BaseNavigation,
    BaseSpan,      // Merged spans that start before the block.
    BaseRun,       // Merged style runs that start before the block.
    BaseSourceRun, // Merged source format runs that start before the block's gap.
    BaseMaths,
    BaseImages,
    BaseDiagrams,
    BaseRecords,
    BaseCandidates,
    BaseCallouts,
    BaseCount
};
using SemanticBases = std::array<std::uint32_t, BaseCount>;
struct SemanticBlockEntry
{
    std::shared_ptr<const SemanticBlockBody> body;
    std::shared_ptr<const SemanticSlugs> slugs;
    SemanticBases base{}; // Relative to the leaf (absolute for the tail entry).
    std::uint32_t gap{};  // Source units of blank trivia before the block.
    bool spanJoins{}, runJoins{}, sourceGapStarts{}, sourceRunJoins{}, htmlPending{};
};
struct SemanticLeaf
{
    SemanticLeaf() : entries(0u)
    {
    }
    SemanticLeaf(const SemanticLeaf&)            = delete;
    SemanticLeaf& operator=(const SemanticLeaf&) = delete;
    std::vector<SemanticBlockEntry> entries;
};
struct SemanticRootEntry
{
    std::shared_ptr<const SemanticLeaf> leaf;
    std::uint32_t block{}; // Index of the leaf's first block.
    SemanticBases base{};  // Absolute bases of the leaf's first block.
};
// A cut: the state where a top-level block's output starts (read from the index, absolute).
struct SemanticBlockCut
{
    std::size_t node = MarkdownNoNode; // Top-level syntax node; MarkdownNoNode for the terminal cut.
    MarkdownRange source;
    MarkdownBlockKind kind{};
    std::size_t display{}, element{}, paragraph{}, heading{};
    std::size_t maths{}, images{}, diagrams{}, diagnostics{}, records{}, candidates{}, callouts{};
    std::size_t reusedFrom = MarkdownNoNode; // Block index in the previous publication, when taken from it unchanged.
    bool htmlPending{};                      // A native HTML empty insertion still waits at this display offset.
};
// A located block: its entry and absolute bases.
struct SemanticBlockRef
{
    const SemanticBlockEntry* entry{};
    std::array<std::size_t, BaseCount> base{};
    std::size_t root{}, index{}; // Root entry and entry in its leaf; root == root size for the tail.
    std::size_t block{};         // Block index (block count for the tail).
    const SemanticBlockBody& Body() const noexcept;
    std::size_t Source(std::size_t relative) const noexcept
    {
        return relative + (entry->body->absolute ? 0u : base[BaseSource]);
    }
    std::size_t Node(std::size_t relative) const noexcept
    {
        return relative == MarkdownNoNode ? MarkdownNoNode : relative + (entry->body->absolute ? 0u : base[BaseNode]);
    }
};
// The publication's storage: the index over its bodies, the document element (element 0) and the reuse fact.
struct SemanticProjectionIndex
{
public:
    SemanticProjectionIndex() : root(0u), topNodes(0u), nonLocal(0u)
    {
    }
    SemanticProjectionIndex(const SemanticProjectionIndex&)            = delete;
    SemanticProjectionIndex& operator=(const SemanticProjectionIndex&) = delete;
    // Cuts of every top-level block plus the terminal cut, computed on read.
    RecordSequence<SemanticBlockCut> Blocks() const noexcept;
    std::size_t BlockCount() const noexcept
    {
        return blocks;
    }
    std::size_t LeafCount() const noexcept
    {
        return root.size();
    }
    // The body and slug table of a top-level block (block count names the tail), for identity checks.
    const SemanticBlockBody* Body(std::size_t block) const noexcept;
    const SemanticSlugs* Slugs(std::size_t block) const noexcept;
    const SemanticLeaf* Leaf(std::size_t leaf) const noexcept
    {
        return root[leaf].leaf.get();
    }
    // Locate the block holding index of kind (BaseDisplay, BaseElement, ...); hint is a reader's last block.
    SemanticBlockRef Find(SemanticBase kind, std::size_t index, std::size_t& hint) const noexcept;
    SemanticBlockRef AtBlock(std::size_t block) const noexcept;
    SemanticBlockRef Next(const SemanticBlockRef& at) const noexcept;
    SemanticBlockRef Previous(const SemanticBlockRef& at) const noexcept;
    std::size_t End(const SemanticBlockRef& at, SemanticBase kind) const noexcept;
    // The first top-level element after block (absolute), or MarkdownNoNode.
    std::size_t NextTopLevel(const SemanticBlockRef& at) const noexcept;
    std::size_t ReusedFrom(std::size_t block) const noexcept
    {
        if (! previousIdentity)
            return MarkdownNoNode;
        if (block < reusedPrefix)
            return block;
        if (block < blocks && block >= blocks - reusedSuffix)
            return block - blocks + previousBlocks;
        return MarkdownNoNode;
    }
    std::vector<SemanticRootEntry> root;
    SemanticBlockEntry tail; // Absolute bases; its source base is the source length.
    std::size_t blocks{};    // Top-level blocks.
    std::size_t sourceLength{}, displayLength{}, elements{}, paragraphs{}, headings{}, diagnostics{}, navigation{}, spans{}, runs{}, sourceRuns{};
    // Each top-level block's syntax node in the publication's syntax (the node base its records' syntax indices add).
    std::vector<std::uint32_t> topNodes;
    SemanticElementData document;      // Element 0, with an empty name.
    std::vector<std::size_t> nonLocal; // Blocks whose spans leave their source range (searched apart by source lookups).
    const MarkdownSyntax* syntax{};
    // Identity of the publication this one took blocks from (0 for a full build), and which blocks it took: the first
    // reusedPrefix blocks and the last reusedSuffix blocks of previousBlocks. Later preparation stages follow this pairing
    // instead of an identity map.
    std::uint64_t previousIdentity{};
    std::size_t reusedPrefix{}, reusedSuffix{}, previousBlocks{};
    bool admissionRefused{}; // Some object, record or diagram admission was refused.
};
inline const SemanticBlockBody& SemanticBlockRef::Body() const noexcept
{
    return *entry->body;
}
struct SemanticExtensionAccess
{
    static const SemanticProjectionIndex* ProjectionIndex(const SemanticDocument& document) noexcept
    {
        return document._projection.get();
    }
    static std::span<const NativeSourceFallback> SourceObjects(const SemanticDocument& document) noexcept
    {
        return document._extensions ? std::span<const NativeSourceFallback>(document._extensions->sourceObjects) : std::span<const NativeSourceFallback>{};
    }
    static std::span<const std::size_t> AbbreviationNodes(const SemanticDocument& document) noexcept
    {
        return document._extensions ? std::span<const std::size_t>(document._extensions->abbreviationNodes) : std::span<const std::size_t>{};
    }
    static std::span<const DisclosureOverride> Disclosures(const SemanticDocument& document) noexcept
    {
        return document._extensions ? std::span<const DisclosureOverride>(document._extensions->disclosures) : std::span<const DisclosureOverride>{};
    }
    static void BeginWithNativeFallbacks(SemanticBuilder& builder, std::shared_ptr<const MarkdownSyntax> syntax, std::span<const MarkdownRange> sourceObjects)
    {
        const auto sourceBlock = syntax ? syntax->SourceRegionNode() : MarkdownNoNode;
        const auto fallbacks   = CapacityFallbacks(sourceObjects);
        builder.BeginWithNativeFallbacks(std::move(syntax), sourceBlock, fallbacks);
    }
    static void BeginWithPresentation(SemanticBuilder& builder,
                                      std::shared_ptr<const MarkdownSyntax> syntax,
                                      std::span<const MarkdownRange> sourceObjects,
                                      std::span<const DisclosureOverride> disclosures)
    {
        const auto sourceBlock = syntax ? syntax->SourceRegionNode() : MarkdownNoNode;
        const auto fallbacks   = CapacityFallbacks(sourceObjects);
        builder.BeginWithNativeFallbacks(std::move(syntax), sourceBlock, fallbacks, disclosures);
    }
    [[nodiscard]] static SourceResult TryBeginWithPresentation(SemanticBuilder& builder,
                                                               std::shared_ptr<const MarkdownSyntax> syntax,
                                                               std::span<const MarkdownRange> sourceObjects,
                                                               std::span<const DisclosureOverride> disclosures)
    {
        const auto sourceBlock = syntax ? syntax->SourceRegionNode() : MarkdownNoNode;
        if (sourceObjects.size() > SemanticExtensions::MaximumObjects)
            return SourceResult::CapacityExceeded;
        const auto fallbacks = CapacityFallbacks(sourceObjects);
        return builder.TryBeginWithNativeFallbacks(std::move(syntax), sourceBlock, fallbacks, disclosures);
    }
    [[nodiscard]] static SourceResult TryBeginWithTypedPresentation(SemanticBuilder& builder,
                                                                    std::shared_ptr<const MarkdownSyntax> syntax,
                                                                    std::span<const NativeSourceFallback> sourceObjects,
                                                                    std::span<const DisclosureOverride> disclosures)
    {
        const auto sourceBlock = syntax ? syntax->SourceRegionNode() : MarkdownNoNode;
        return builder.TryBeginWithNativeFallbacks(std::move(syntax), sourceBlock, sourceObjects, disclosures);
    }
    static std::span<const SemanticExtensions::Formula> Maths(const SemanticDocument& document) noexcept
    {
        return document._extensions ? std::span<const SemanticExtensions::Formula>(document._extensions->maths)
                                    : std::span<const SemanticExtensions::Formula>{};
    }
    static std::span<const std::size_t> Images(const SemanticDocument& document) noexcept
    {
        return document._extensions ? std::span<const std::size_t>(document._extensions->images) : std::span<const std::size_t>{};
    }
    static std::span<const SemanticDiagram> Diagrams(const SemanticDocument& document) noexcept
    {
        return document._extensions ? std::span<const SemanticDiagram>(document._extensions->diagrams) : std::span<const SemanticDiagram>{};
    }
    static const SemanticDiagram* Diagram(const SemanticDocument& document, std::size_t element) noexcept
    {
        if (! document._extensions)
            return nullptr;
        const auto& diagrams = document._extensions->diagrams;
        const auto found = std::lower_bound(diagrams.begin(), diagrams.end(), element, [](const auto& diagram, auto index) { return diagram.element < index; });
        return found != diagrams.end() && found->element == element ? &*found : nullptr;
    }

private:
    static std::vector<NativeSourceFallback> CapacityFallbacks(std::span<const MarkdownRange> ranges)
    {
        // Legacy internal fixtures supply capacity-only ranges. The editor
        // supplies typed records through TryBeginWithTypedPresentation.
        std::vector<NativeSourceFallback> result(0u);
        result.reserve(std::min(ranges.size(), SemanticExtensions::MaximumObjects + 1u));
        for (const auto range : ranges.first(std::min(ranges.size(), SemanticExtensions::MaximumObjects + 1u)))
            result.push_back({range, NativeFallbackReason::Capacity});
        return result;
    }
};
// The merged style run whose display range holds offset, or the run count at or past the display's end: the run a binary
// search of Runs() by run end finds, with one index search instead of one per probe (plan item W7.1).
std::size_t RunAtDisplay(const SemanticDocument& document, std::size_t offset) noexcept;
} // namespace DxUi::RichText::Detail
