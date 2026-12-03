#pragma once
// W7.2 gate on FX8 (plan item W7.2, incremental parse reuse): a one-character insert re-lexes no more source than the
// top-level block that encloses it plus the block after it, in each of the parser's three scans (block lines, lexemes and
// inline leaves), and validates no front matter. Two measurements:
//   - the fixture itself: FX8 default and source, every measured insert step, through the editor;
//   - the parser alone on the fixture's text at both scales (default 7,936 units, full 65,280 units, the text of the
//     source-full variant), per insert kind: prose, fenced block and next to the table as in the fixture, plus a table
//     cell, a list item and the block right after a closed front-matter fence. The last two edit the fixture's text with a
//     list and a YAML front matter added, since FX8 has neither. The per-kind lines are the W7.2 receipt.
// Included by Embedded.Tests.Embedded.cpp after Embedded.Tests.BenchmarkInstrument.h (its allocation counters) and the
// headers Embedded.Tests.PerformanceFixtures.h needs before it; uses its Check.
#include "Controls/DxUi.MarkdownSyntaxAccess.h"
#include "Embedded.Tests.MemoryMetrics.h"
#include "Embedded.Tests.PerformanceFixtures.h"
#include "Support.Tests.MarkdownBlockStorage.h"
#include "Support.Tests.MarkdownParseReuse.h"

#include <DxUi/MarkdownSyntax.h>

#include <algorithm>
#include <format>
#include <iostream>
#include <string>
#include <vector>

namespace MarkdownParseReuseFx8
{
using namespace DxUi::RichText;

// The source span from the start of the top-level block that encloses `position` to the end of the top-level block after
// it: the gate's "enclosing block plus the next". A position in trivia between blocks belongs to the block after it.
inline std::size_t EnclosingAndNext(const MarkdownSyntax& syntax, std::size_t position)
{
    const auto& nodes = syntax.Nodes();
    auto root         = nodes[0].firstChild;
    auto last         = root;
    while (root != MarkdownNoNode && nodes[root].block.source.last < position)
    {
        last = root;
        root = nodes[root].nextSibling;
    }
    if (root == MarkdownNoNode)
        root = last;
    if (root == MarkdownNoNode)
        return syntax.Source().size();
    const auto first = (std::min)(nodes[root].block.source.first, position);
    const auto next  = nodes[root].nextSibling;
    return (next == MarkdownNoNode ? syntax.Source().size() : nodes[next].block.source.last) - first;
}

struct InsertKind
{
    std::string name;
    std::size_t inserts{}, boundMinimum = static_cast<std::size_t>(-1), boundMaximum{}, overBound{};
    std::uint64_t blockMaximum{}, lexicalMaximum{}, inlineMaximum{}, blockTotal{}, lexicalTotal{}, inlineTotal{};
    std::uint64_t leavesParsed{}, identityMapNodes{}, frontMatterValidations{}, sourceCopied{}, sourceMaterialized{};
    std::uint64_t allocations{}, allocationBytes{}, fullInlineReparses{}, triviaMaximum{}, referenceMaximum{}, sourceCopiedMaximum{};
};

inline std::shared_ptr<const MarkdownSyntax> Parse(MarkdownParser& parser, const Document& document)
{
    parser.Begin(document.Snapshot(), document.Revision(), MarkdownProfile::RichMarkdown);
    return MarkdownParseReuseTests::Complete(parser, Check);
}

// `inserts` one-character inserts at `position`, each followed by a complete parse, measured one by one.
inline InsertKind MeasureInserts(std::string name, const std::wstring& text, std::size_t position, std::size_t inserts)
{
    Check(position != std::wstring::npos && text.size() + inserts <= Document::MaximumUnits, "the W7.2 insert site exists within the cap");
    Document document(text);
    MarkdownParser parser;
    static_cast<void>(Parse(parser, document));
    InsertKind kind;
    kind.name    = std::move(name);
    kind.inserts = inserts;
    for (std::size_t insert = 0u; insert < inserts; ++insert)
    {
        const auto at = position + insert;
        document.Replace(at, at, std::wstring(1u, static_cast<wchar_t>(L'a' + insert % 26u)), {at + 1u, at + 1u});
        allocations      = 0u;
        allocationBytes  = 0u;
        countAllocations = true;
        DxUi::Detail::WorkCounterScope scope;
        const auto syntax = Parse(parser, document);
        const auto work   = scope.Delta().rich;
        countAllocations  = false;
        const auto bound  = EnclosingAndNext(*syntax, at);
        kind.boundMinimum = (std::min)(kind.boundMinimum, bound);
        kind.boundMaximum = (std::max)(kind.boundMaximum, bound);
        kind.overBound += work.markdownBlockUnitsScanned > bound || work.markdownLexicalUnitsScanned > bound || work.markdownInlineUnitsScanned > bound ||
                          work.markdownRootTriviaUnitsScanned > bound || work.markdownReferenceUnitsRead > bound;
        kind.triviaMaximum    = (std::max)(kind.triviaMaximum, work.markdownRootTriviaUnitsScanned);
        kind.referenceMaximum = (std::max)(kind.referenceMaximum, work.markdownReferenceUnitsRead);
        kind.blockMaximum     = (std::max)(kind.blockMaximum, work.markdownBlockUnitsScanned);
        kind.lexicalMaximum   = (std::max)(kind.lexicalMaximum, work.markdownLexicalUnitsScanned);
        kind.inlineMaximum    = (std::max)(kind.inlineMaximum, work.markdownInlineUnitsScanned);
        kind.blockTotal += work.markdownBlockUnitsScanned;
        kind.lexicalTotal += work.markdownLexicalUnitsScanned;
        kind.inlineTotal += work.markdownInlineUnitsScanned;
        kind.leavesParsed += work.markdownInlineLeavesParsed;
        kind.identityMapNodes += work.identityMapNodes;
        kind.frontMatterValidations += work.markdownFrontMatterValidations;
        kind.sourceCopied += work.markdownSourceUnitsCopied;
        kind.sourceCopiedMaximum = (std::max)(kind.sourceCopiedMaximum, work.markdownSourceUnitsCopied);
        kind.sourceMaterialized += work.markdownSourceUnitsMaterialized;
        kind.fullInlineReparses += work.markdownInlineFullReparses;
        kind.allocations += allocations;
        kind.allocationBytes += allocationBytes;
    }
    return kind;
}

inline void Print(std::string_view shape, std::size_t units, const InsertKind& kind)
{
    const auto n = static_cast<double>(kind.inserts);
    std::cout << std::format(
        "  W7.2 parse {} ({} units) {}: {} inserts; bound (enclosing + next block) {}..{} units; scanned per insert max/avg: "
        "block {}/{:.0f}, lexical {}/{:.0f}, inline {}/{:.0f}; over bound {}; per insert avg: leaves parsed {:.1f}; "
        "pairing index entries (identityMapNodes) {:.0f}; front-matter validations {:.2f}; source units copied {:.0f} (maximum {}), from the "
        "piece tree {:.0f}; full inline reparses {}; allocations {:.0f} ({:.0f} bytes); root trivia scanned max {}, reference units read max {}\n",
        shape,
        units,
        kind.name,
        kind.inserts,
        kind.boundMinimum,
        kind.boundMaximum,
        kind.blockMaximum,
        static_cast<double>(kind.blockTotal) / n,
        kind.lexicalMaximum,
        static_cast<double>(kind.lexicalTotal) / n,
        kind.inlineMaximum,
        static_cast<double>(kind.inlineTotal) / n,
        kind.overBound,
        static_cast<double>(kind.leavesParsed) / n,
        static_cast<double>(kind.identityMapNodes) / n,
        static_cast<double>(kind.frontMatterValidations) / n,
        static_cast<double>(kind.sourceCopied) / n,
        kind.sourceCopiedMaximum,
        static_cast<double>(kind.sourceMaterialized) / n,
        kind.fullInlineReparses,
        static_cast<double>(kind.allocations) / n,
        static_cast<double>(kind.allocationBytes) / n,
        kind.triviaMaximum,
        kind.referenceMaximum);
}

// The fixture's text with a YAML front matter in front and a list (with a lazy continuation line) before the first math
// block: FX8 has neither construct.
inline std::wstring WithFrontMatterAndList(const std::wstring& text)
{
    std::wstring derived = L"---\ntitle: Rich typing fixture\ntags: [fx8, w7]\n---\n" + text;
    derived.insert(derived.find(L"$$\n"), L"- first item of the list\n- second item\nlazy continuation\n\n");
    return derived;
}

inline void TestFx8ParserInsertKinds()
{
    using PerformanceFixtures::Fx8::DocumentShape;
    std::vector<InsertKind> kinds;
    for (const auto* shape : {&PerformanceFixtures::Fx8::kSmallShape, &PerformanceFixtures::Fx8::kFullShape})
    {
        const auto text               = PerformanceFixtures::Fx8::BuildSource(*shape);
        const auto derived            = WithFrontMatterAndList(text);
        const auto fenceLine          = L"\nv" + std::to_wstring(shape->fenceLines / 2u) + L";";
        const auto row                = std::to_wstring(shape->tableRows / 2u);
        const auto shapeName          = shape == &PerformanceFixtures::Fx8::kFullShape ? "full" : "default";
        constexpr std::size_t inserts = 40u;
        const InsertKind measured[]   = {
            MeasureInserts("prose", text, text.find(L" extend.") + 7u, inserts),
            MeasureInserts("fenced block", text, text.find(fenceLine) + fenceLine.size() - 1u, inserts),
            MeasureInserts("next to the table", text, text.find(PerformanceFixtures::Fx8::kAfterTableMarker), inserts),
            MeasureInserts("table cell", text, text.find(L"| item" + row + L" |") + 6u + row.size(), inserts),
            MeasureInserts("list item", derived, derived.find(L"second item") + 11u, inserts),
            MeasureInserts("next to front matter", derived, derived.find(L"# Rich typing fixture") + 21u, inserts),
        };
        for (const auto& kind : measured)
        {
            Print(shapeName, text.size(), kind);
            kinds.push_back(kind);
        }
    }
    for (const auto& kind : kinds)
    {
        Check(kind.overBound == 0u, "FX8 one-character inserts re-lex no more than the enclosing block plus the next, in every scan");
        Check(kind.frontMatterValidations == 0u, "FX8 inserts past a closed front-matter fence validate no YAML or TOML");
        Check(kind.identityMapNodes == 0u, "FX8 inserts index no pairing gap: their old nodes are in source order (identityMapNodes 0, W7.1)");
    }
}

// The same gate through the editor on the fixture: every measured insert step of FX8 default and source.
inline void TestFx8ParseWorkPerInsert()
{
    const auto& definition = PerformanceFixtures::Fx8::kDefinition;
    for (const std::size_t variantIndex : {std::size_t{0u}, std::size_t{2u}})
    {
        const auto& variant = PerformanceFixtures::Fx8::kVariants[variantIndex];
        const auto& shape   = PerformanceFixtures::Fx8::ShapeOf(variant);
        const auto text     = PerformanceFixtures::Fx8::BuildSource(shape);
        Document document(text);
        MarkdownParser parser;
        const auto initial   = Parse(parser, document);
        const auto fenceLine = L"\nv" + std::to_wstring(shape.fenceLines / 2u) + L";";
        struct Site
        {
            std::string_view phase;
            std::size_t position, inserts;
        };
        const Site sites[] = {
            {"prose-insert", text.find(L" extend.") + 7u, PerformanceFixtures::Fx8::kProseInserts},
            {"fence-insert", text.find(fenceLine) + fenceLine.size() - 1u, PerformanceFixtures::Fx8::kFenceInserts},
            {"table-insert", text.find(PerformanceFixtures::Fx8::kAfterTableMarker), PerformanceFixtures::Fx8::kTableInserts},
        };
        const auto run        = PerformanceFixtures::RunEmbedded(definition, variant);
        std::size_t overBound = 0u, unparsed = 0u;
        std::uint64_t frontMatter = 0u, identityMapNodes = 0u;
        for (const auto& site : sites)
        {
            // The block grows by one unit per insert; the bound grants the phase's every insert from the start.
            const auto bound    = EnclosingAndNext(*initial, site.position) + site.inserts;
            const auto& steps   = run.Phase(site.phase).steps;
            std::uint64_t block = 0u, lexical = 0u, inlineUnits = 0u;
            for (const auto& step : steps)
            {
                const auto& work = step.work.rich;
                block            = (std::max)(block, work.markdownBlockUnitsScanned);
                lexical          = (std::max)(lexical, work.markdownLexicalUnitsScanned);
                inlineUnits      = (std::max)(inlineUnits, work.markdownInlineUnitsScanned);
                overBound += work.markdownBlockUnitsScanned > bound || work.markdownLexicalUnitsScanned > bound || work.markdownInlineUnitsScanned > bound ||
                             work.markdownRootTriviaUnitsScanned > bound || work.markdownReferenceUnitsRead > bound;
                unparsed += work.markdownParses == 0u;
                frontMatter += work.markdownFrontMatterValidations;
                identityMapNodes += work.identityMapNodes;
            }
            std::cout << std::format("  W7.2 FX8 {} {}: {} steps; scanned per insert max: block {}, lexical {}, inline {}; bound {} units\n",
                                     variant.name,
                                     site.phase,
                                     steps.size(),
                                     block,
                                     lexical,
                                     inlineUnits,
                                     bound);
        }
        Check(unparsed == 0u, "every FX8 insert step parses the edited document");
        Check(overBound == 0u, "FX8 inserts re-lex no more than the enclosing block plus the next, in every scan");
        Check(frontMatter == 0u, "FX8 inserts validate no front matter");
        Check(identityMapNodes == 0u, "FX8 insert steps index no pairing gap (identityMapNodes 0, W7.1)");
    }
}
// W7.1 commit 5 (block-shared parser storage), measured on FX8 for commit 7's gate: per one-character insert, the bytes
// written beyond the rebuilt blocks (markdownBytesCopied), the source units copied against the enclosing block plus the
// next, and that every block outside the window is the previous parse's own, by pointer (nothing of it is copied); then a long random session on FX8 full
// (index shape, text the publication keeps alive), and the most blocks a document at the cap can hold (the root's bound). The committed bound of the bytes a
// parse writes into its publication beyond the blocks it rebuilt, on FX8 (W7.1).
inline constexpr std::uint64_t kCopiedBytes = 24u * 1024u;

inline void TestFx8BlockStorage()
{
    using Access = DxUi::RichText::Detail::MarkdownSyntaxAccess;
    for (const auto* shape : {&PerformanceFixtures::Fx8::kSmallShape, &PerformanceFixtures::Fx8::kFullShape})
    {
        const auto shapeName = shape == &PerformanceFixtures::Fx8::kFullShape ? "full" : "default";
        const auto text      = PerformanceFixtures::Fx8::BuildSource(*shape);
        struct Site
        {
            const char* name;
            std::size_t position;
        };
        const auto fenceLine = L"\nv" + std::to_wstring(shape->fenceLines / 2u) + L";";
        const Site sites[]   = {
            {"prose", text.find(L" extend.") + 7u},
            {"fence", text.find(fenceLine) + fenceLine.size() - 1u},
            {"next to the table", text.find(PerformanceFixtures::Fx8::kAfterTableMarker)},
        };
        for (const auto& site : sites)
        {
            Document document(text);
            MarkdownParser parser;
            auto previous          = Parse(parser, document);
            std::uint64_t bytesMax = 0u, sourceMax = 0u, overSource = 0u, identityMap = 0u, wholeText = 0u;
            std::size_t shared = 0u, notShared = 0u;
            std::string firstFailure;
            bool controlled       = false;
            std::size_t blocksMax = 0u, rebuiltMax = 0u, unitsRebuiltMax = 0u;
            for (std::size_t insert = 0u; insert < 100u; ++insert)
            {
                const auto at = site.position + insert;
                document.Replace(at, at, std::wstring(1u, static_cast<wchar_t>(L'a' + insert % 26u)), {at + 1u, at + 1u});
                MarkdownBlockStorageTests::PairingProbe probe;
                DxUi::Detail::WorkCounterScope scope;
                const auto syntax = Parse(parser, document);
                const auto work   = scope.Delta().rich;
                const auto window = probe.window;
                bytesMax          = (std::max)(bytesMax, work.markdownBytesCopied);
                sourceMax         = (std::max)(sourceMax, work.markdownSourceUnitsCopied);
                identityMap += work.identityMapNodes;
                wholeText += work.markdownInlineFullReparses;
                overSource += work.markdownSourceUnitsCopied > EnclosingAndNext(*syntax, at);
                const auto old = Access::Blocks(*previous), now = Access::Blocks(*syntax);
                std::size_t rebuilt = 0u;
                for (const auto* block : now)
                    rebuilt += std::find(old.begin(), old.end(), block) == old.end();
                rebuiltMax      = (std::max)(rebuiltMax, rebuilt);
                blocksMax       = (std::max)(blocksMax, now.size());
                unitsRebuiltMax = (std::max)(unitsRebuiltMax, static_cast<std::size_t>(work.markdownSourceUnitsCopied));
                // Nothing outside the window is copied: every old block outside it IS the new parse's block at its place.
                const auto outside = MarkdownBlockStorageTests::CheckOutsideWindow(*previous, *syntax, window);
                shared += outside.shared;
                notShared += ! outside.failure.empty();
                if (firstFailure.empty())
                    firstFailure = outside.failure;
                if (! controlled)
                {
                    MarkdownBlockStorageTests::CheckOutsideWindowCanFail(*previous, *syntax, window, Check);
                    controlled = true;
                }
                previous = syntax;
            }
            std::cout << std::format("  W7.1 FX8 {} {}: 100 inserts; bytes copied max {} (gate 24 KiB beyond the rebuilt window); source units copied max {} "
                                     "(over enclosing + next {} times); old blocks outside the window shared by pointer {} (not shared at {} inserts{}); "
                                     "blocks {}, largest window {} blocks, {} units; leaves {}, root bytes {}\n",
                                     shapeName,
                                     site.name,
                                     bytesMax,
                                     sourceMax,
                                     overSource,
                                     shared,
                                     notShared,
                                     firstFailure.empty() ? std::string() : ": " + firstFailure,
                                     blocksMax,
                                     rebuiltMax,
                                     unitsRebuiltMax,
                                     Access::Leaves(*previous),
                                     Access::RootBytes(*previous));
            const auto where = std::format("FX8 {} {} (parser alone)", shapeName, site.name);
            Check(bytesMax <= kCopiedBytes,
                  std::format("{}: markdownBytesCopied at most 24 KiB beyond the rebuilt window at every one of 100 inserts (largest {})", where, bytesMax)
                      .c_str());
            Check(identityMap == 0u, std::format("{}: pairing index entries (identityMapNodes) 0 at every one of 100 inserts", where).c_str());
            Check(wholeText == 0u, std::format("{}: whole-text parses (markdownInlineFullReparses) 0 at every one of 100 inserts", where).c_str());
            Check(notShared == 0u && shared > 0u,
                  std::format("{}: every block outside the window is the previous parse's own (by pointer) at every one of 100 inserts", where).c_str());
            Check(overSource == 0u, "FX8 inserts copy no more source than the enclosing block plus the next (W7.1)");
        }
    }
    // A long random session of single-unit edits on FX8 full: the index stays within its leaf bound, and the text that
    // the publication keeps alive is measured against the live text.
    {
        const auto text = PerformanceFixtures::Fx8::BuildSource(PerformanceFixtures::Fx8::kFullShape);
        Document document(text);
        MarkdownParser parser;
        auto syntax         = Parse(parser, document);
        std::uint64_t state = 0x7105u;
        const auto next     = [&](std::size_t count)
        {
            state = state * 6364136223846793005ull + 1442695040888963407ull;
            return static_cast<std::size_t>((state >> 33u) % count);
        };
#ifdef _DEBUG
        constexpr std::size_t edits = 400u;
#else
        constexpr std::size_t edits = 3000u;
#endif
        double worstRetention   = 0.0;
        std::size_t worstLeaves = 0u, violations = 0u;
        std::uint64_t worstBytes = 0u;
        for (std::size_t edit = 0u; edit < edits; ++edit)
        {
            const auto length = document.Length();
            auto at           = next(length + 1u);
            while (at > 0u && ! document.Snapshot().IsBoundary(at))
                --at;
            const auto kind = next(10u);
            if (kind == 0u && at < length)
            {
                auto end = at + 1u;
                while (end < length && ! document.Snapshot().IsBoundary(end))
                    ++end;
                document.Replace(at, end, L"", {at, at});
            }
            else if (length < Document::MaximumUnits)
                document.Replace(at, at, kind == 1u ? L"\n" : L"e", {at + 1u, at + 1u});
            DxUi::Detail::WorkCounterScope scope;
            syntax            = Parse(parser, document);
            worstBytes        = (std::max)(worstBytes, scope.Delta().rich.markdownBytesCopied);
            const auto blocks = Access::Blocks(*syntax).size();
            const auto leaves = Access::Leaves(*syntax);
            worstLeaves       = (std::max)(worstLeaves, leaves);
            violations += leaves > (blocks + DxUi::RichText::Detail::kLeafMinimum - 1u) / DxUi::RichText::Detail::kLeafMinimum + 1u;
            worstRetention = (std::max)(worstRetention, static_cast<double>(Access::RetainedTextUnits(*syntax)) / static_cast<double>(syntax->Source().size()));
        }
        std::cout << std::format("  W7.1 FX8 full random session: {} edits; worst retained/live text {:.2f}; worst leaves {}; leaf bound violations {}; "
                                 "bytes copied max {}\n",
                                 edits,
                                 worstRetention,
                                 worstLeaves,
                                 violations,
                                 worstBytes);
        Check(violations == 0u, "the index keeps at most ceil(N / 32) + 1 leaves after every edit (W7.1)");
    }
    // The adversarial document at the cap: one stored block per line (every line a blank line), so the root is at its
    // largest. The root grows with N / 32..64 entries; the 24 KiB gate is committed for FX8, not for this document.
    {
        const std::wstring text(Document::MaximumUnits - 8u, L'\n');
        Document document(text);
        MarkdownParser parser;
        auto syntax              = Parse(parser, document);
        const auto blocks        = Access::Blocks(*syntax).size();
        std::uint64_t worstBytes = 0u;
        for (std::size_t insert = 0u; insert < 4u; ++insert)
        {
            const auto at = text.size() / 2u + insert;
            document.Replace(at, at, L"x", {at + 1u, at + 1u});
            DxUi::Detail::WorkCounterScope scope;
            syntax     = Parse(parser, document);
            worstBytes = (std::max)(worstBytes, scope.Delta().rich.markdownBytesCopied);
        }
        const auto leaves = Access::Leaves(*syntax);
        std::cout << std::format("  W7.1 adversarial document at the cap: {} blocks, {} leaves, root {} bytes ({} per entry); bytes copied per insert max {}\n",
                                 blocks,
                                 leaves,
                                 Access::RootBytes(*syntax),
                                 sizeof(DxUi::RichText::Detail::IndexEntry),
                                 worstBytes);
        // The bytes per insert over positions: the start, the middle and the end of the document, and on and next to a leaf
        // boundary (the last block of a leaf, the first of the next, one either side) at the first, a middle and the last
        // boundary; each on a fresh parse, and then all of them in turn on one session, so earlier inserts have re-chunked
        // the leaves a later one meets. A blank line is one unit and one block, so a block's ordinal is its offset.
        // The sweep's document is 16 blank lines shorter, so the session of every insert stays within the cap.
        const std::wstring sweepText(Document::MaximumUnits - 24u, L'\n');
        std::vector<std::pair<std::string, std::size_t>> positions{{"start", 0u}, {"middle", sweepText.size() / 2u}, {"end", sweepText.size()}};
        {
            Document fresh(sweepText);
            MarkdownParser freshParser;
            const auto initial = Parse(freshParser, fresh);
            std::vector<std::size_t> boundaries;
            std::size_t at = 0u;
            for (const auto& entry : DxUi::RichText::Detail::MarkdownSyntaxAccess::Storage(*initial).root)
            {
                at += entry.leaf->size;
                boundaries.push_back(at);
            }
            boundaries.pop_back(); // the document's end
            for (const auto boundary : {boundaries.front(), boundaries[boundaries.size() / 2u], boundaries.back()})
                for (const auto offset : {-2, -1, 0, 1})
                    positions.emplace_back(std::format("leaf boundary at block {} {:+}", boundary, offset),
                                           static_cast<std::size_t>(static_cast<std::ptrdiff_t>(boundary) + offset));
        }
        std::uint64_t sweepWorst = 0u;
        std::string sweepWhere;
        const auto measure = [&](MarkdownParser& sweepParser, Document& sweepDocument, std::size_t at, const std::string& where)
        {
            sweepDocument.Replace(at, at, L"x", {at + 1u, at + 1u});
            DxUi::Detail::WorkCounterScope scope;
            static_cast<void>(Parse(sweepParser, sweepDocument));
            const auto bytes = scope.Delta().rich.markdownBytesCopied;
            std::cout << std::format("    cap document insert, {}: {} B\n", where, bytes);
            if (bytes > sweepWorst)
            {
                sweepWorst = bytes;
                sweepWhere = where;
            }
        };
        for (const auto& [where, at] : positions)
        {
            Document sweepDocument(sweepText);
            MarkdownParser sweepParser;
            static_cast<void>(Parse(sweepParser, sweepDocument));
            measure(sweepParser, sweepDocument, at, where + ", fresh parse");
        }
        {
            Document sweepDocument(sweepText);
            MarkdownParser sweepParser;
            static_cast<void>(Parse(sweepParser, sweepDocument));
            std::size_t inserted = 0u; // every earlier insert lies before every later position
            std::vector<std::pair<std::string, std::size_t>> ordered(positions);
            std::sort(ordered.begin(), ordered.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
            for (const auto& [where, at] : ordered)
                measure(sweepParser, sweepDocument, at + inserted++, where + ", after the inserts before it");
        }
        std::cout << std::format(
            "  W7.1 adversarial document at the cap, {} positions: bytes copied per insert max {} ({})\n", positions.size(), sweepWorst, sweepWhere);
        Check(leaves <= (Access::Blocks(*syntax).size() + DxUi::RichText::Detail::kLeafMinimum - 1u) / DxUi::RichText::Detail::kLeafMinimum + 1u &&
                  Access::RootBytes(*syntax) == leaves * sizeof(DxUi::RichText::Detail::IndexEntry),
              "at the cap the index keeps its leaf bound: root bytes = leaves x entry size, leaves <= ceil(N / 32) + 1");
    }
}
} // namespace MarkdownParseReuseFx8
