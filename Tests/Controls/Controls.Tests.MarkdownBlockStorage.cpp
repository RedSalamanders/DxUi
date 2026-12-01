#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls.Tests.RichMarkdown.h"
#include "Support.Tests.MarkdownBlockStorage.h"
#include <algorithm>
#include <cstdlib>
#include <format>
#include <iostream>

// W7.1 commit 5: block-shared parser storage (its own translation unit: the Markdown tests' object reaches the section
// limit of an ASan build).
namespace
{
using DxUi::RichText::MarkdownProfile;
void TestMarkdownBlockStorageSharesUneditedBlocks()
{
    MarkdownBlockStorageTests::SharingAfterEdits(Require);
}
void TestMarkdownBlockStorageTextAcrossPieces()
{
    MarkdownBlockStorageTests::TextSequenceAcrossPieces(Require);
    MarkdownBlockStorageTests::SharedLinesAtTwoOffsets(Require);
    MarkdownBlockStorageTests::CrLfJoinsAcrossCuts(Require);
}
void TestMarkdownBlockStorageIndexShape()
{
#ifdef _DEBUG
    MarkdownBlockStorageTests::IndexShapeOverRandomSession(Require, 1500u);
#else
    MarkdownBlockStorageTests::IndexShapeOverRandomSession(Require, 6000u);
#endif
    MarkdownBlockStorageTests::RetentionBesideALargeBlock(Require);
}
void TestMarkdownCommandReadersAtPieceEdges()
{
    MarkdownBlockStorageTests::CommandReadersAtPieceEdges(Require);
}
// W7.1: the identity pairing reads O((old + new) log old) old nodes per parse, and O(log old) in any one unit of work,
// whether or not the old nodes are in source order, on the three shapes that made it quadratic. Times are printed as an
// indication and never asserted. Debug and ASan builds use smaller shapes (each still exceeds the bound on the old pairing
// ten times or more), so that the test, which steps every parse one unit at a time, stays far from the per-test deadline.
void TestMarkdownPairingReadsAreBoundedInAnyOrder()
{
    using MarkdownBlockStorageTests::CeilLog2;
#ifdef _DEBUG
    constexpr std::size_t proseUnits = 16384u, paragraphs = 4000u, items = 1000u;
#else
    constexpr std::size_t proseUnits = 65000u, paragraphs = 15000u, items = 3000u;
#endif
    bool parseWithin = true, unitWithin = true, indexed = true;
    for (const bool outOfOrder : {false, true})
        for (const auto& shape : MarkdownBlockStorageTests::PairingShapes(outOfOrder, proseUnits, paragraphs, items))
        {
            const auto cost = MarkdownBlockStorageTests::MeasurePairing(shape.text, shape.at, shape.insert, Require);
            const auto bits = CeilLog2(cost.oldNodes + 1u);
            // Joining the gap and indexing it read each old node at most once; each new node makes at most two searches, each
            // a bisection and the run of old nodes with its source start (one or two here), a parent and the twin read again.
            const auto parseBound = 2u * cost.oldNodes + 2u * cost.newNodes * (bits + 4u);
            const auto unitBound  = 2u * (bits + 4u) + 16u;
            std::cout << std::format("  W7.1 pairing, {}: {} parse, old nodes {}, new nodes {}; old nodes read {} (bound {}), longest unit {} (bound {}), "
                                     "indexed {}; {} units; edit best of 3 {:.2f} ms (indication only)\n",
                                     shape.name,
                                     cost.window ? "window" : "whole-text",
                                     cost.oldNodes,
                                     cost.newNodes,
                                     cost.reads,
                                     parseBound,
                                     cost.longestUnit,
                                     unitBound,
                                     cost.indexed,
                                     cost.units,
                                     cost.bestMilliseconds);
            // Every shape is measured before any verdict, so one run reports all six.
            parseWithin = parseWithin && cost.reads <= parseBound;
            unitWithin  = unitWithin && cost.longestUnit <= unitBound;
            indexed     = indexed && (outOfOrder ? cost.indexed > 0u && cost.indexed < cost.oldNodes : cost.indexed == 0u);
        }
    Require(parseWithin, "the pairing reads at most 2 old + 2 new (log2(old + 1) + 4) old nodes, in or out of source order");
    Require(unitWithin, "no unit of the pairing reads more than 2 (log2(old + 1) + 4) + 16 old nodes");
    Require(indexed, "only a gap out of source order is indexed");
}
// W7.1: the pairing chooses exactly the twin of the search it replaced (MarkdownBlockStorageTests::ReferenceTwin) for every new
// node, over the parse oracle's corpus, its second generator, the block-edge generator and the pairing shapes under edits.
void TestMarkdownPairingChoosesTheReferenceTwin()
{
#ifdef _DEBUG
    constexpr std::size_t scale = 1u;
#else
    constexpr std::size_t scale = 8u;
#endif
    using MarkdownBlockStorageTests::TwinComparison;
    TwinComparison oracle, second, edges, shapes;
    {
        MarkdownBlockStorageTests::PairingProbe probe;
        std::size_t edits = 0u;
        for (std::uint64_t seed = 0u; seed < 4u; ++seed)
            edits += MarkdownParseReuseTests::RunEditFuzz(
                         0x7105'7000u + seed, 100u * scale, seed == 3u ? MarkdownProfile::Gfm029 : MarkdownProfile::RichMarkdown, Require)
                         .compared;
        oracle = MarkdownBlockStorageTests::Compared(probe, edits);
    }
    {
        MarkdownBlockStorageTests::PairingProbe probe;
        std::size_t edits                = 0u;
        const MarkdownProfile profiles[] = {MarkdownProfile::RichMarkdown, MarkdownProfile::Gfm029, MarkdownProfile::CommonMark0312};
        for (std::uint64_t seed = 0u; seed < 3u; ++seed)
            edits += MarkdownParseReuseTests::RunSecondGeneratorFuzz(0x7105'8000u + seed, 100u * scale, profiles[seed], Require).compared;
        second = MarkdownBlockStorageTests::Compared(probe, edits);
    }
    const MarkdownProfile profiles[] = {MarkdownProfile::RichMarkdown, MarkdownProfile::Gfm029, MarkdownProfile::CommonMark0312, MarkdownProfile::RichMarkdown};
    for (std::uint64_t seed = 0u; seed < 4u; ++seed)
        edges += MarkdownBlockStorageTests::CompareTwinsOnEdgeEdits(0x7105'9000u + seed, 150u * scale, profiles[seed], Require);
    shapes = MarkdownBlockStorageTests::CompareTwinsOnPairingShapes(0x7105'A000u, 60u * scale, Require);
    TwinComparison total;
    for (const auto* part : {&oracle, &second, &edges, &shapes})
        total += *part;
    const auto print = [](const char* name, const TwinComparison& part)
    {
        std::cout << std::format("  W7.1 twin comparison, {}: {} edits, {} searches ({} in gaps out of source order), {} differences\n",
                                 name,
                                 part.edits,
                                 part.searches,
                                 part.unorderedSearches,
                                 part.differences);
    };
    print("parse oracle corpus", oracle);
    print("second generator", second);
    print("block-edge generator", edges);
    print("pairing shapes", shapes);
    print("total", total);
    Require(total.differences == 0u, "the pairing chooses the reference search's twin for every new node");
    Require(total.edits >= 1000u * scale && total.searches >= 10000u * scale, "the twin comparison covers thousands of edits and searches");
    Require(oracle.unorderedSearches > 0u && edges.unorderedSearches > 0u && shapes.unorderedSearches > 0u,
            "the twin comparison searches gaps out of source order in the oracle corpus, the block-edge generator and the shapes");
}
// A document of the most root entries the cap admits, made of one-character headings ("#\n", 32,768 of them) or of blank
// lines (65,528): a fresh parse, then edits at its start, middle and end, and the last parse compared with a fresh one.
// The headings exceed the record capacity: each of those parses is refused (MarkdownResult::CapacityExceeded), as a fresh
// parse of the same text is, and must end cleanly.
// DXUI_MARKDOWN_CAP_REPEAT=N repeats it N times (a one-off run); the suite runs it once.
void TestMarkdownParseAtTheRootEntryCap()
{
    std::size_t repeat = 1u;
    char value[16]{};
    std::size_t length{};
    if (getenv_s(&length, value, "DXUI_MARKDOWN_CAP_REPEAT") == 0 && length > 1u)
        repeat = (std::max)(std::size_t{1u}, static_cast<std::size_t>(std::strtoull(value, nullptr, 10)));
    struct Shape
    {
        const char* name;
        std::wstring_view line;
        std::size_t lines;
    };
    const Shape shapes[] = {{"32,768 one-character headings", L"#\n", 32768u}, {"65,528 blank lines", L"\n", 65528u}};
    std::size_t parses = 0u, refused = 0u;
    // One complete parse: true when published, false when refused for capacity.
    const auto parse = [&](DxUi::RichText::MarkdownParser& parser, const DxUi::RichText::Document& document)
    {
        parser.Begin(document.Snapshot(), document.Revision(), DxUi::RichText::MarkdownProfile::RichMarkdown);
        auto status = DxUi::RichText::MarkdownPreparationStatus::Pending;
        while (parser.HasPendingPreparation())
            status = parser.Advance(1u << 16u).status;
        ++parses;
        refused += status == DxUi::RichText::MarkdownPreparationStatus::Failed;
        return status != DxUi::RichText::MarkdownPreparationStatus::Failed;
    };
    for (std::size_t round = 0u; round < repeat; ++round)
        for (const auto& shape : shapes)
        {
            std::wstring text;
            text.reserve(shape.line.size() * shape.lines);
            for (std::size_t line = 0u; line < shape.lines; ++line)
                text += shape.line;
            DxUi::RichText::Document document(text);
            DxUi::RichText::MarkdownParser parser;
            const bool first = parse(parser, document);
            Require(! first || parser.Published()->Blocks().size() >= shape.lines, "a published cap document has one root entry per line");
            bool last = first;
            // Each edit replaces one unit, so the document at the cap stays within it.
            for (const auto at : {std::size_t{0u}, text.size() / 2u, text.size() - 1u})
            {
                const auto edit = at;
                document.Replace(edit, edit + 1u, L"x", {edit + 1u, edit + 1u});
                last = parse(parser, document);
            }
            DxUi::RichText::MarkdownParser freshParser;
            const bool fresh = parse(freshParser, document);
            Require(fresh == last, "the edited cap document is refused or published as a fresh parse of it is");
            if (! fresh)
                continue;
            const auto difference = MarkdownParseReuseTests::FirstDifference(*parser.Published(), *freshParser.Published());
            if (! difference.empty())
                std::cout << std::format("  cap document {}: {}\n", shape.name, difference);
            Require(difference.empty(), "the edited cap document parses as a fresh parse does");
        }
    std::cout << std::format("  W7.1 cap documents: {} rounds, {} parses ({} refused for capacity), no crash\n", repeat, parses, refused);
}
} // namespace
__declspec(noinline) void RunMarkdownBlockStorageTests()
{
    DXUI_RUN_TEST(TestMarkdownBlockStorageSharesUneditedBlocks);
    DXUI_RUN_TEST(TestMarkdownBlockStorageTextAcrossPieces);
    DXUI_RUN_TEST(TestMarkdownBlockStorageIndexShape);
    DXUI_RUN_TEST(TestMarkdownCommandReadersAtPieceEdges);
    DXUI_RUN_TEST(TestMarkdownPairingReadsAreBoundedInAnyOrder);
    DXUI_RUN_TEST(TestMarkdownPairingChoosesTheReferenceTwin);
    DXUI_RUN_TEST(TestMarkdownParseAtTheRootEntryCap);
}
