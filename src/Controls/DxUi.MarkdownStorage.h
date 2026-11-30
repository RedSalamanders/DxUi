#pragma once
#include <DxUi/Failure.h>
#include <DxUi/MarkdownSyntax.h>
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// Block-shared storage of a Markdown parse (plan item W7.1, API revision 6).
//
// A publication is a sequence of stored blocks. A stored block is one entry of the root partition (a top-level node or one
// trivia line), or, where the parser interleaves the node indices of neighbouring entries, the smallest run of entries
// whose indices are contiguous; a final block of length zero holds the records that sit at the end of the source. Every
// record a block holds is relative: ranges count from the block's first unit, node and inline indices from the block's
// first node and inline. A block is immutable and is shared, by pointer, by every later publication in which its text and
// the state the parser began it with are unchanged; the readers add the absolute bases of the block in the publication that
// reads it. The source pieces a reader may view without copying are exactly the root partition entries.
//
// The records of all the blocks one parse builds live in one store (an arena per record kind), so a parse allocates per
// kind, not per block; a store lives while any of its blocks does.
//
// The index has two levels: leaves of at most 64 blocks with bases relative to the leaf, shared between publications
// while their blocks are, and a root per publication of {leaf, absolute bases}. A lookup is a search of the root and of
// one leaf; a reader's hint keeps the last block, so reads in order are amortised O(1).
namespace DxUi::RichText::Detail
{
// Staging of one parse: the records the block and inline recognizers build, with ranges in the parsed text's
// coordinates. They become the relative records of a store when the parse publishes.
struct MarkdownInlineStaging
{
    MarkdownInlineStaging() : value(0u, L' '), destination(0u, L' '), title(0u, L' '), filteredHtmlOpeners(0u)
    {
    }
    MarkdownInlineStaging(const MarkdownInlineStaging&)            = default;
    MarkdownInlineStaging& operator=(const MarkdownInlineStaging&) = default;
    MarkdownInlineKind kind{};
    MarkdownRange source;
    std::size_t firstChild = MarkdownNoNode, nextSibling = MarkdownNoNode;
    std::wstring value, destination, title;
    std::vector<std::size_t> filteredHtmlOpeners;
    bool wiki = false;
};
struct MarkdownFootnoteStaging
{
    MarkdownFootnoteStaging() : label(0u, L' '), references(0u)
    {
    }
    MarkdownFootnoteStaging(const MarkdownFootnoteStaging&)            = default;
    MarkdownFootnoteStaging& operator=(const MarkdownFootnoteStaging&) = default;
    std::wstring label;
    std::size_t definition = MarkdownNoNode, ordinal{};
    std::vector<std::size_t> references;
};
struct MarkdownNodeStaging
{
    // MSVC Debug's default/move vector constructors are noexcept but allocate
    // iterator proxies. Empty-size/copy construction is fallible, so allocation
    // injection can unwind staging rather than terminating the process.
    MarkdownNodeStaging() : lines(0u)
    {
    }
    MarkdownNodeStaging(const MarkdownNodeStaging&)            = default;
    MarkdownNodeStaging& operator=(const MarkdownNodeStaging&) = default;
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
// A link reference definition as resolution sees it: the first definition of each normalized label, in label order. Two
// parses resolve every link alike exactly when these lists are equal.
struct MarkdownReferenceValue
{
    MarkdownReferenceValue() : label(0u, L' '), destination(0u, L' '), title(0u, L' ')
    {
    }
    std::wstring label, destination, title;
    bool operator==(const MarkdownReferenceValue&) const = default;
};

// Local links: a root's parent is the document, a root's next sibling is the first root of the next block with nodes.
inline constexpr std::uint32_t kStoredNone     = 0xffffffffu;
inline constexpr std::uint32_t kLocalDocument  = 0xfffffffeu;
inline constexpr std::uint32_t kLocalNextBlock = 0xfffffffdu;
// A range relative to its block; an optional range that is absent ({0, 0} in every publication, as a parse states it)
// is stored as {kStoredNone, kStoredNone}.
struct StoredRange
{
    std::uint32_t first{}, last{};
    bool operator==(const StoredRange&) const = default;
};
inline constexpr StoredRange kAbsentRange{kStoredNone, kStoredNone};
// A MarkdownBlock (a root partition entry, or a node's block), relative.
struct StoredBlockRecord
{
    StoredRange source, content, info; // info absent or relative
    std::uint32_t fenceLength{}, fenceIndent{};
    std::uint16_t heading{};
    wchar_t fenceMarker{};
    MarkdownBlockKind kind{};
    bool closed = true;
};
struct StoredLine
{
    StoredRange source;
    std::uint32_t leadingSpaces{};
};
struct StoredNode
{
    StoredBlockRecord block;
    std::uint64_t identity{};
    std::uint32_t parent = kStoredNone, firstChild = kStoredNone, nextSibling = kStoredNone; // local
    std::uint32_t lineFirst{}, lineCount{};                                                  // into the store's lines
    std::uint32_t firstInline = kStoredNone;                                                 // local
    StoredRange label, destination, title;                                                   // absent or relative
    std::uint32_t listStart{}, contentIndent{}, htmlType{};
    wchar_t listMarker{};
    bool tight = true;
    MarkdownAlignment alignment{};
    MarkdownTask task{};
    bool tableHeader{};
    MarkdownFrontMatterKind frontMatterKind{};
};
struct StoredInline
{
    StoredRange source;                                                                                        // relative
    std::uint32_t firstChild = kStoredNone, nextSibling = kStoredNone;                                         // local
    std::uint32_t valueFirst{}, valueSize{}, destinationFirst{}, destinationSize{}, titleFirst{}, titleSize{}; // into the store's strings
    std::uint32_t openerFirst{}, openerCount{};                                                                // into the store's openers
    MarkdownInlineKind kind{};
    bool wiki = false;
};
struct StoredLexeme
{
    StoredRange source; // relative
    std::array<wchar_t, 4> value{};
    std::uint8_t valueLength{};
    MarkdownLexemeKind kind{};
};
struct StoredEmptyLine
{
    StoredRange source;              // relative
    std::uint32_t insertion{};       // relative
    std::uint32_t owner{}, indent{}; // owner local or kLocalDocument
};
struct StoredDiagnostic
{
    StoredRange source;               // relative
    std::uint32_t node = kStoredNone; // local
    MarkdownDiagnosticCode code{};
};

// Counted record kinds, each with a base per block: the sums of the counts of the blocks before it. The first eight are
// the kinds a record is looked up by; the index's leaves keep their bases per block.
enum class StoredKind : std::size_t
{
    Source,
    Root,
    Node,
    Inline,
    Lexeme,
    EmptyLine,
    Diagnostic,
    Block,         // one per block: the base is the block's ordinal
    BlockStaging,  // block records the recognizer staged (with retired shells), for exact capacity admission
    InlineStaging, // inline records the leaves staged
    ClosedRoot,    // top-level nodes that are closed
    Count
};
inline constexpr std::size_t kLocateKinds = static_cast<std::size_t>(StoredKind::Block) + 1u;
using StoredCounts                        = std::array<std::uint32_t, static_cast<std::size_t>(StoredKind::Count)>;

struct MarkdownBlockStore;
struct StoredBlock
{
    const MarkdownBlockStore* store{};
    StoredCounts counts{};
    std::uint32_t textFirst{}, rootFirst{}, nodeFirst{}, inlineFirst{}, lexemeFirst{}, emptyLineFirst{}, diagnosticFirst{};
    std::uint32_t firstRoot = kStoredNone; // local index of the first root in sibling order
    // The block recognizer had nothing open when it began this block's first line: a parse may start or stop here.
    bool clean{};
    std::size_t Count(StoredKind kind) const noexcept
    {
        return counts[static_cast<std::size_t>(kind)];
    }
};
// The records of the blocks one parse built (or of one block, when it does not keep its parse's buffer).
struct MarkdownBlockStore
{
    MarkdownBlockStore()
        : text(0u, L' '),
          strings(0u, L' '),
          roots(0u),
          nodes(0u),
          lines(0u),
          inlines(0u),
          openers(0u),
          lexemes(0u),
          emptyLines(0u),
          diagnostics(0u),
          blocks(0u)
    {
    }
    std::wstring text, strings;
    std::vector<StoredBlockRecord> roots;
    std::vector<StoredNode> nodes;
    std::vector<StoredLine> lines;
    std::vector<StoredInline> inlines;
    std::vector<std::size_t> openers;
    std::vector<StoredLexeme> lexemes;
    std::vector<StoredEmptyLine> emptyLines;
    std::vector<StoredDiagnostic> diagnostics;
    std::vector<StoredBlock> blocks;
};

inline constexpr std::size_t kLeafCapacity = 64u, kLeafMinimum = 32u;
struct IndexSlot
{
    const StoredBlock* block{};
    std::array<std::uint32_t, kLocateKinds> bases{}; // relative to the leaf
};
struct IndexLeaf
{
    IndexLeaf() : owners(0u)
    {
    }
    std::array<IndexSlot, kLeafCapacity> slots{};
    std::size_t size{};
    StoredCounts totals{};
    std::vector<std::shared_ptr<const MarkdownBlockStore>> owners; // the stores of its blocks, each once
};
struct IndexEntry
{
    std::shared_ptr<const IndexLeaf> leaf;
    StoredCounts bases{}; // absolute
};
struct StoredFootnote
{
    std::size_t labelFirst{}, labelSize{}; // into the label text
    std::size_t definition = MarkdownNoNode, ordinal{};
    std::size_t referenceFirst{}, referenceCount{};
};

// One publication's storage.
struct MarkdownStorage
{
    MarkdownStorage() : root(0u), footnotes(0u), footnoteReferenceList(0u), footnoteReferences(0u)
    {
    }
    std::vector<IndexEntry> root;
    StoredCounts totals{};
    std::size_t blockCount{};
    // Node zero.
    MarkdownBlock document;
    std::uint64_t documentIdentity{};
    std::size_t documentFirstChild = MarkdownNoNode;
    // Document-wide tables.
    std::shared_ptr<const std::vector<MarkdownReferenceValue>> references;
    std::shared_ptr<const std::wstring> footnoteLabels;
    std::vector<StoredFootnote> footnotes;
    std::vector<std::size_t> footnoteReferenceList; // inline indices of each footnote's references
    std::vector<MarkdownFootnoteReference> footnoteReferences;
    std::size_t sourceRegionNode = MarkdownNoNode;
    MarkdownBlockStatistics blockStatistics;
    MarkdownInlineStatistics inlineStatistics;
    // Physical lines (line breaks + 1), carried to the next parse's reservation.
    std::size_t physicalLines{};
    // A later parse may share this publication's blocks (an ordinary parse; not a source-region presentation).
    bool shareable{};

    std::size_t Total(StoredKind kind) const noexcept
    {
        return totals[static_cast<std::size_t>(kind)];
    }
};

// A located block: its record and its absolute bases in one publication for the kinds records are looked up by (FullBase
// gives the others). The hint a reader keeps is the block's place in the index (leaf * kLeafCapacity + slot).
struct LocatedBlock
{
    const StoredBlock* block{};
    StoredCounts bases{};
    std::size_t hint{};
    std::size_t Base(StoredKind kind) const noexcept
    {
        return bases[static_cast<std::size_t>(kind)];
    }
};
inline LocatedBlock LocateHint(const MarkdownStorage& storage, std::size_t hint) noexcept
{
    const auto leaf = hint / kLeafCapacity, slot = hint % kLeafCapacity;
    if (leaf >= storage.root.size() || slot >= storage.root[leaf].leaf->size)
        return {};
    const auto& entry = storage.root[leaf];
    const auto& item  = entry.leaf->slots[slot];
    LocatedBlock located{item.block, entry.bases, hint};
    for (std::size_t kind = 0u; kind < kLocateKinds; ++kind)
        located.bases[kind] += item.bases[kind];
    return located;
}
// A located block's absolute base of any kind (the kinds no record is looked up by sum the leaf's blocks before it).
inline std::size_t FullBase(const MarkdownStorage& storage, const LocatedBlock& block, StoredKind kind) noexcept
{
    const auto k = static_cast<std::size_t>(kind);
    if (k < kLocateKinds)
        return block.bases[k];
    const auto leaf = block.hint / kLeafCapacity, slot = block.hint % kLeafCapacity;
    std::size_t base = storage.root[leaf].bases[k];
    for (std::size_t before = 0u; before < slot; ++before)
        base += storage.root[leaf].leaf->slots[before].block->counts[k];
    return base;
}
// The next block in document order (block null at the end).
inline LocatedBlock NextBlock(const MarkdownStorage& storage, const LocatedBlock& block) noexcept
{
    const auto leaf = block.hint / kLeafCapacity, slot = block.hint % kLeafCapacity;
    if (leaf < storage.root.size() && slot + 1u < storage.root[leaf].leaf->size)
        return LocateHint(storage, block.hint + 1u);
    return LocateHint(storage, (leaf + 1u) * kLeafCapacity);
}
// The block holding record `index` of `kind` (for Source, the unit `index`): the last block whose base is at most index
// and whose count reaches past it. index must be below the publication's total. The hint is read and updated.
inline LocatedBlock Locate(const MarkdownStorage& storage, StoredKind kind, std::size_t index, std::size_t& hint) noexcept
{
    const auto k        = static_cast<std::size_t>(kind);
    const auto contains = [&](const LocatedBlock& at) noexcept { return at.block && at.bases[k] <= index && index < at.bases[k] + at.block->counts[k]; };
    if (auto at = LocateHint(storage, hint); at.block)
    {
        if (contains(at))
            return at;
        // Reads in order: the next block or two (trivia blocks hold no nodes).
        for (unsigned step = 0u; step < 2u && at.block && at.bases[k] <= index; ++step)
        {
            at = NextBlock(storage, at);
            if (contains(at))
            {
                hint = at.hint;
                return at;
            }
        }
    }
    const auto& root = storage.root;
    std::size_t low = 0u, high = root.size();
    while (high - low > 1u)
    {
        const auto middle = low + (high - low) / 2u;
        if (root[middle].bases[k] <= index)
            low = middle;
        else
            high = middle;
    }
    if (root.empty())
        Failure::FailContract(E_BOUNDS);
    // The last leaf whose base is at most index may hold none of this kind: step forward.
    for (auto leaf = low; leaf < root.size(); ++leaf)
    {
        const auto& entry = root[leaf];
        if (entry.bases[k] > index)
            break;
        if (index >= entry.bases[k] + entry.leaf->totals[k])
            continue;
        const auto relative = index - entry.bases[k];
        std::size_t first = 0u, last = entry.leaf->size;
        while (last - first > 1u)
        {
            const auto middle = first + (last - first) / 2u;
            if (entry.leaf->slots[middle].bases[k] <= relative)
                first = middle;
            else
                last = middle;
        }
        for (auto slot = first; slot < entry.leaf->size; ++slot)
        {
            const auto& item = entry.leaf->slots[slot];
            if (item.bases[k] > relative)
                break;
            if (relative < item.bases[k] + item.block->counts[k])
            {
                hint = leaf * kLeafCapacity + slot;
                return LocateHint(storage, hint);
            }
        }
    }
    Failure::FailContract(E_BOUNDS);
}
} // namespace DxUi::RichText::Detail
