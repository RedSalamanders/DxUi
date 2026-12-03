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
void TestMarkdownBlockStorageRetiredReferenceShells()
{
    using DxUi::RichText::Document;
    using DxUi::RichText::MarkdownParser;
    using DxUi::RichText::Detail::StoredKind;
    using MarkdownBlockStorageTests::Access;
    constexpr std::size_t definitions = 1024u;
    std::wstring source;
    for (std::size_t index = 0u; index < definitions; ++index)
        source += L"[x]: y\n\n";
    source += L"[x]\n";
    Document document(source);
    MarkdownParser incremental;
    const auto original = MarkdownBlockStorageTests::Parse(incremental, document, Require);

    const auto checkStaging = [](const DxUi::RichText::MarkdownSyntax& syntax)
    {
        const auto nodes   = syntax.Nodes();
        std::size_t node   = 1u; // The document record is outside the block partition.
        std::size_t shells = 0u;
        for (const auto* block : Access::Blocks(syntax))
        {
            const auto staged      = block->Count(StoredKind::BlockStaging);
            const auto nodeCount   = block->Count(StoredKind::Node);
            std::size_t references = 0u;
            for (std::size_t end = node + nodeCount; node < end; ++node)
                references += nodes[node].block.kind == DxUi::RichText::MarkdownBlockKind::ReferenceDefinition;
            Require(staged == nodeCount + references, "each retired shell belongs to the block holding its reference definition");
            shells += references;
        }
        Require(shells == definitions, "every retired reference shell is counted exactly once");
    };
    checkStaging(*original);
    const auto edit = source.size() - 3u;
    document.Replace(edit, edit + 1u, L"z", {edit + 1u, edit + 1u});
    const auto updated = MarkdownBlockStorageTests::Parse(incremental, document, Require);
    MarkdownParser fresh;
    const auto whole = MarkdownBlockStorageTests::Parse(fresh, document, Require);
    checkStaging(*updated);
    checkStaging(*whole);
    Require(MarkdownParseReuseTests::FirstDifference(*updated, *whole).empty(), "duplicate reference definitions retain fresh parse parity after an edit");
}
void TestMarkdownBlockStorageReferenceTitles()
{
    using namespace DxUi::RichText;
    constexpr std::wstring_view source = L"Before\n\n[a]: https://a\n[b]: https://b\n[c]: https://c \"\"\n[d]: https://d \"named\"\n\nUse [a] and [b].\n";
    Document document(source);
    MarkdownParser incremental;
    const auto checkTitles = [](const MarkdownSyntax& syntax)
    {
        const auto nodes = syntax.Nodes();
        const auto find  = [&](std::wstring_view label)
        {
            const auto match = std::find_if(nodes.begin(), nodes.end(), [&](const auto& node) {
                return node.block.kind == MarkdownBlockKind::ReferenceDefinition && syntax.SliceInBlock(node.label) == label;
            });
            Require(match != nodes.end(), "the reference definition publishes");
            return *match;
        };
        const auto absent = find(L"b"), empty = find(L"c"), named = find(L"d");
        std::wstring buffer;
        std::wstring_view value;
        const auto quotes = syntax.Source().find(L"\"\"");
        Require(quotes != TextSequence::npos, "the explicitly empty title's quotes are present in source");
        const auto emptyTitle = quotes + 1u;
        Require(absent.title == MarkdownRange{absent.block.source.first, absent.block.source.first} &&
                    syntax.TrySlice(absent.title, buffer, value) == SourceResult::Success && value.empty(),
                "the second reference's absent title is a valid empty range at its own definition");
        Require(empty.title == MarkdownRange{emptyTitle, emptyTitle} && syntax.TrySlice(empty.title, buffer, value) == SourceResult::Success && value.empty(),
                "an explicitly empty title still points between its quotes");
        Require(syntax.TrySlice(named.title, buffer, value) == SourceResult::Success && value == L"named", "an authored title retains its full range");
    };
    const auto before = MarkdownBlockStorageTests::Parse(incremental, document, Require);
    checkTitles(*before);

    // The paragraph is still open before its closing blank line. Editing that line reparses the unchanged definitions.
    const auto first = source.find(L"\n\nUse") + 1u;
    document.Replace(first, first, L" ", {first + 1u, first + 1u});
    MarkdownBlockStorageTests::PairingProbe probe;
    const auto updated = MarkdownBlockStorageTests::Parse(incremental, document, Require);
    const auto reuse   = MarkdownBlockStorageTests::CheckOutsideWindow(*before, *updated, probe.window);
    Require(reuse.failure.empty() && reuse.shared != 0u, "unchanged reference definitions do not force the edit to reparse the whole document");
    checkTitles(*updated);
    MarkdownParser fresh;
    const auto whole = MarkdownBlockStorageTests::Parse(fresh, document, Require);
    Require(MarkdownParseReuseTests::FirstDifference(*updated, *whole).empty(), "reference title ranges match a fresh parse after the edit");
}
void TestMarkdownBlockStorageMiddleDeletion()
{
    using namespace DxUi::RichText;
    using MarkdownBlockStorageTests::Access;
    Document document(L"a\n\nb\n\nc\n\nd\n");
    MarkdownParser incremental;
    auto before = MarkdownBlockStorageTests::Parse(incremental, document, Require);
    for (std::size_t edit = 0u; edit < 2u; ++edit)
    {
        document.Replace(3u, 6u, L"", {3u, 3u});
        MarkdownBlockStorageTests::PairingProbe probe;
        const auto updated = MarkdownBlockStorageTests::Parse(incremental, document, Require);
        const auto reuse   = MarkdownBlockStorageTests::CheckOutsideWindow(*before, *updated, probe.window);
        Require(reuse.failure.empty() && reuse.shared != 0u, "removing the middle paragraph keeps the unedited blocks");
        MarkdownParser fresh;
        const auto whole = MarkdownBlockStorageTests::Parse(fresh, document, Require);
        Require(Access::Blocks(*updated).size() == Access::Blocks(*whole).size(), "an empty middle window leaves no storage block behind");
        Require(MarkdownParseReuseTests::FirstDifference(*updated, *whole).empty(), "a deletion across whole middle blocks matches a fresh parse");
        before = updated;
    }
    document.Replace(0u, before->Source().size(), L"", {0u, 0u});
    const auto empty = MarkdownBlockStorageTests::Parse(incremental, document, Require);
    Require(empty->EmptyLines().size() == 1u && empty->EmptyLines().front().source == MarkdownRange{0u, 0u},
            "deleting to an empty document retains its insertion line");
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
    using DxUi::RichText::Document;
    using DxUi::RichText::MarkdownParser;
    using DxUi::RichText::MarkdownSyntax;
    constexpr auto capacity = MarkdownSyntax::MaximumNodeRecords;
    std::wstring atCapSource;
    atCapSource.reserve(Document::MaximumUnits);
    for (std::size_t heading = 0u; heading < capacity - 2u; ++heading)
        atCapSource += L"#\n";
    atCapSource += L" \n";
    Document document(atCapSource);
    MarkdownParser incremental;
    Require(parse(incremental, document), "a document one node below the limit publishes");
    const auto previous = incremental.Published();
    const auto edit     = atCapSource.size() - 2u;
    document.Replace(edit, edit + 1u, L"#", {edit + 1u, edit + 1u});
    {
        MarkdownBlockStorageTests::PairingProbe probe;
        Require(parse(incremental, document), "a local edit to exactly the node limit publishes");
        const auto reuse = MarkdownBlockStorageTests::CheckOutsideWindow(*previous, *incremental.Published(), probe.window);
        Require(reuse.failure.empty() && reuse.shared != 0u, "a local edit to exactly the node limit reuses blocks outside its parse window");
    }
    const auto capped = incremental.Published();
    MarkdownParser fresh;
    Require(parse(fresh, document) && capped->Nodes().size() == capacity && MarkdownParseReuseTests::FirstDifference(*capped, *fresh.Published()).empty(),
            "the exact-limit incremental publication matches a fresh parse");

    const auto end = atCapSource.size();
    document.Replace(end, end, L"#\n", {end + 2u, end + 2u});
    MarkdownParser freshOverCap;
    const bool incrementalOverCap = parse(incremental, document);
    const bool freshAccepted      = parse(freshOverCap, document);
    Require(! incrementalOverCap && incremental.Published() == capped && ! freshAccepted,
            "both parsers refuse one node over the limit and the incremental parser keeps its prior publication");
    std::cout << std::format("  W7.1 cap documents: {} rounds, {} parses ({} refused for capacity), no crash\n", repeat, parses, refused);
}
} // namespace
__declspec(noinline) void RunMarkdownBlockStorageTests()
{
    DXUI_RUN_TEST(TestMarkdownBlockStorageSharesUneditedBlocks);
    DXUI_RUN_TEST(TestMarkdownBlockStorageRetiredReferenceShells);
    DXUI_RUN_TEST(TestMarkdownBlockStorageReferenceTitles);
    DXUI_RUN_TEST(TestMarkdownBlockStorageMiddleDeletion);
    DXUI_RUN_TEST(TestMarkdownBlockStorageTextAcrossPieces);
    DXUI_RUN_TEST(TestMarkdownBlockStorageIndexShape);
    DXUI_RUN_TEST(TestMarkdownCommandReadersAtPieceEdges);
    DXUI_RUN_TEST(TestMarkdownPairingReadsAreBoundedInAnyOrder);
    DXUI_RUN_TEST(TestMarkdownPairingChoosesTheReferenceTwin);
    DXUI_RUN_TEST(TestMarkdownParseAtTheRootEntryCap);
}
