#include "Controls.Tests.RichSemanticSeams.h"
#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls/DxUi.Internal.h"
#include "Controls/DxUi.RichEditorLayout.h"
#include "Controls/DxUi.TextElements.h"
#include "Support.Tests.SemanticProjection.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <mutex>
#include <numeric>
#include <thread>
#include <tuple>

namespace
{
using namespace DxUi::RichText;
namespace SP = SemanticProjectionTests;

std::size_t EnvironmentNumber(const char* name, std::size_t fallback)
{
    char* value   = nullptr;
    size_t length = 0u;
    if (_dupenv_s(&value, &length, name) != 0 || ! value)
        return fallback;
    const auto result = static_cast<std::size_t>(std::strtoull(value, nullptr, 0));
    std::free(value);
    return result;
}

std::string Escape(std::wstring_view text)
{
    std::string out;
    for (const auto unit : text)
    {
        if (unit == L'\n')
            out += "\\n";
        else if (unit == L'\r')
            out += "\\r";
        else if (unit == L'\t')
            out += "\\t";
        else if (unit == L'\\')
            out += "\\\\";
        else if (unit == L'"')
            out += "\\\"";
        else if (unit >= 0x20 && unit < 0x7f)
            out += static_cast<char>(unit);
        else
            out += std::format("\\u{:04X}", static_cast<unsigned>(unit));
    }
    return out;
}

struct SeamProfile
{
    const char* name;
    MarkdownProfile profile;
    std::optional<MarkdownExtensions> extensions;
    SoftBreakPolicy softBreaks;
    bool documentWide;
};
constexpr SeamProfile kSeamProfiles[] = {
    {"rich", MarkdownProfile::RichMarkdown, std::nullopt, SoftBreakPolicy::Space, false},
    {"rich+optional", MarkdownProfile::RichMarkdown, MarkdownExtensions::RichOptionalMask, SoftBreakPolicy::Space, false},
    {"gfm", MarkdownProfile::Gfm029, std::nullopt, SoftBreakPolicy::Space, false},
    {"rich+optional line breaks", MarkdownProfile::RichMarkdown, MarkdownExtensions::RichOptionalMask, SoftBreakPolicy::LineBreak, false},
    {"rich document-wide", MarkdownProfile::RichMarkdown, MarkdownExtensions::RichOptionalMask, SoftBreakPolicy::Space, true}};

} // namespace

// Replays a sequence of documents (one per line of the file DXUI_SEMANTIC_SEAM_REPLAY, in the escaped form the seam fuzz
// prints) through one parser and one builder, as the fuzz does, with profile DXUI_SEMANTIC_SEAM_PROFILE (index into the
// seam profiles), printing each stage so a fatal failure names it; no file, nothing to do.
void TestSemanticSeamReplayFromFile()
{
    char* value   = nullptr;
    size_t length = 0u;
    if (_dupenv_s(&value, &length, "DXUI_SEMANTIC_SEAM_REPLAY") != 0 || ! value)
        return;
    const std::string path(value);
    std::free(value);
    const auto& profile = kSeamProfiles[std::min<std::size_t>(EnvironmentNumber("DXUI_SEMANTIC_SEAM_PROFILE", 0u), std::size(kSeamProfiles) - 1u)];
    std::ifstream file(path);
    std::vector<std::wstring> documents;
    for (std::string line; std::getline(file, line);)
    {
        if (! line.empty() && line.back() == '\r')
            line.pop_back();
        std::wstring text;
        for (std::size_t at = 0u; at < line.size(); ++at)
        {
            if (line[at] != '\\' || at + 1u == line.size())
            {
                text.push_back(static_cast<wchar_t>(static_cast<unsigned char>(line[at])));
                continue;
            }
            switch (line[++at])
            {
                case 'n': text.push_back(L'\n'); break;
                case 'r': text.push_back(L'\r'); break;
                case 't': text.push_back(L'\t'); break;
                case 'u':
                    text.push_back(static_cast<wchar_t>(std::stoul(line.substr(at + 1u, 4u), nullptr, 16)));
                    at += 4u;
                    break;
                default: text.push_back(static_cast<wchar_t>(line[at])); break;
            }
        }
        documents.push_back(std::move(text));
    }
    MarkdownParser parser;
    SemanticBuilder incremental;
    incremental.SetSoftBreakPolicy(profile.softBreaks);
    std::uint64_t revision = 1u;
    for (std::size_t index = 0u; index < documents.size(); ++index)
    {
        std::cout << std::format("  replay {} ({} units): parse\n", index, documents[index].size()) << std::flush;
        parser.Begin(documents[index], revision++, profile.profile, profile.extensions);
        static const auto parseBudget = EnvironmentNumber("DXUI_SEMANTIC_SEAM_PARSE_BUDGET", 4096u);
        while (parser.HasPendingPreparation())
            parser.Advance(parseBudget);
        const auto syntax = parser.Published();
        std::cout << "  fresh parse\n" << std::flush;
        MarkdownParser freshParser;
        freshParser.Begin(documents[index], 1u, profile.profile, profile.extensions);
        while (freshParser.HasPendingPreparation())
            freshParser.Advance(4096u);
        std::cout << "  fresh build of the fresh parse\n" << std::flush;
        SemanticBuilder fresh;
        fresh.SetSoftBreakPolicy(profile.softBreaks);
        static_cast<void>(SP::CompleteBuild(fresh, freshParser.Published(), 4096u));
        std::cout << "  fresh build of the incremental parse\n" << std::flush;
        SemanticBuilder fresh2;
        fresh2.SetSoftBreakPolicy(profile.softBreaks);
        const auto reference = SP::CompleteBuild(fresh2, syntax, 4096u);
        std::cout << "  incremental build\n" << std::flush;
        const auto document = SP::CompleteBuild(incremental, syntax, 4096u);
        std::cout << std::format("  compare (incremental publishes {}, fresh publishes {})\n", document != nullptr, reference != nullptr) << std::flush;
        // The public whole-map admission of the fresh publication: exit code 7 when it refuses it (for the reducer).
        if (reference)
        {
            const auto flat = Revision5Shapes::Flatten(*reference);
            std::shared_ptr<const SourceDisplayMap> whole;
            const auto admitted = SourceDisplayMap::TryBuild(flat.source, flat.display, flat.spans, whole);
            std::cout << std::format("  whole-map admission of the fresh publication: {}\n", static_cast<int>(admitted)) << std::flush;
            if (admitted != SourceResult::Success)
                std::exit(7);
        }
        if (document && reference)
            SP::CompareDocuments(*document, *reference, std::format("replay {}", index));
    }
}
// Reduced from the seam fuzz (rich+optional seed 0x5EB00000 edit 88): a table, a row, then a line holding one space whose
// space is deleted. The incremental publication must equal a fresh build of the same syntax.
void TestSemanticSeamTableThenBlankLineEdit()
{
    struct Pair
    {
        std::wstring_view before, after;
    };
    const Pair pairs[] = {{L"a||\n-|-\nx\n ", L"a||\n-|-\nx\n"}};
    std::size_t failures{};
    for (const auto& pair : pairs)
    {
        MarkdownParser parser;
        SemanticBuilder builder;
        parser.Begin(pair.before, 1u, MarkdownProfile::RichMarkdown);
        while (parser.HasPendingPreparation())
            parser.Advance(4096u);
        Require(SP::CompleteBuild(builder, parser.Published(), 4096u) != nullptr, "the first revision publishes");
        parser.Begin(pair.after, 2u, MarkdownProfile::RichMarkdown);
        while (parser.HasPendingPreparation())
            parser.Advance(4096u);
        const auto syntax   = parser.Published();
        const auto before   = ::DxUi::Detail::Work().rich;
        const auto document = SP::CompleteBuild(builder, syntax, 4096u);
        const auto after    = ::DxUi::Detail::Work().rich;
        SemanticBuilder fresh;
        const auto reference = SP::CompleteBuild(fresh, syntax, 4096u);
        Require(document && reference, "both builds publish");
        // The incremental parse against a fresh parse of the same text (block kinds and ranges).
        MarkdownParser freshParser;
        freshParser.Begin(pair.after, 1u, MarkdownProfile::RichMarkdown);
        while (freshParser.HasPendingPreparation())
            freshParser.Advance(4096u);
        const auto p = Revision5Shapes::Flatten(*syntax), q = Revision5Shapes::Flatten(*freshParser.Published());
        bool sameParse = p.nodes.size() == q.nodes.size() && p.inlines.size() == q.inlines.size();
        for (std::size_t index = 0u; sameParse && index < p.nodes.size(); ++index)
            sameParse = p.nodes[index].block.kind == q.nodes[index].block.kind && p.nodes[index].block.source == q.nodes[index].block.source &&
                        p.nodes[index].parent == q.nodes[index].parent && p.nodes[index].firstChild == q.nodes[index].firstChild &&
                        p.nodes[index].nextSibling == q.nodes[index].nextSibling;
        const auto x = Revision5Shapes::Flatten(*document), y = Revision5Shapes::Flatten(*reference);
        std::cout << std::format("  \"{}\" -> \"{}\": incremental build {}, blocks reused {}, incremental parse equal to a fresh parse (nodes) {}\n",
                                 Escape(pair.before),
                                 Escape(pair.after),
                                 after.semanticIncrementalBuilds != before.semanticIncrementalBuilds,
                                 after.semanticBlocksReused - before.semanticBlocksReused,
                                 sameParse);
        for (std::size_t index = 0u; index < std::min(x.elements.size(), y.elements.size()); ++index)
        {
            const auto& a = x.elements[index];
            const auto& b = y.elements[index];
            if (SP::SameElement(a, b))
                continue;
            ++failures;
            std::cout << std::format(
                "    element {}: role {} vs {}, source [{}, {}) vs [{}, {}), display [{}, {}) vs [{}, {}), parent {} vs {}, firstChild {} vs {}, "
                "nextSibling {} vs {}, blockIdentity {} vs {}, syntaxNode {} vs {}\n",
                index,
                static_cast<int>(a.role),
                static_cast<int>(b.role),
                a.source.first,
                a.source.last,
                b.source.first,
                b.source.last,
                a.display.first,
                a.display.last,
                b.display.first,
                b.display.last,
                a.parent,
                b.parent,
                a.firstChild,
                b.firstChild,
                a.nextSibling,
                b.nextSibling,
                a.blockIdentity,
                b.blockIdentity,
                a.syntaxNode,
                b.syntaxNode);
        }
    }
    Require(failures == 0u, "an incremental publication equals a fresh build of the same syntax");
}

// One builder fed parses from two parsers (or a parser cleared between them): the builder pairs blocks by source text, so a
// block it shares must still carry the new parse's block identity, as a fresh build would.
void TestSemanticSeamBuilderAcrossParsers()
{
    std::wstring base;
    for (int block = 0; block < 200; ++block)
        base += std::format(L"Paragraph {} text.\n\n", block);
    const auto parse = [](MarkdownParser& parser, const std::wstring& text, std::uint64_t revision)
    {
        parser.Begin(text, revision, MarkdownProfile::RichMarkdown);
        while (parser.HasPendingPreparation())
            parser.Advance(1u << 20u);
        return parser.Published();
    };
    std::size_t anyDiffering{};
    for (const bool clearInstead : {false, true})
    {
        MarkdownParser first;
        SemanticBuilder builder;
        auto text = base;
        Require(SP::CompleteBuild(builder, parse(first, text, 1u), 4096u) != nullptr, "the first publication builds");
        // A block inserted late in the document: the first parser gives it the next free identity, so from there on its
        // identities are no longer numbered in document order.
        text.insert(text.find(L"Paragraph 150 "), L"Inserted block.\n\n");
        Require(SP::CompleteBuild(builder, parse(first, text, 2u), 4096u) != nullptr, "the second publication builds");
        // The same text with an edit at the start, parsed afresh: identities are numbered again from the first block.
        text.insert(text.find(L"Paragraph 1 ") + 10u, L"y");
        MarkdownParser second;
        if (clearInstead)
            first.Clear();
        auto& parser        = clearInstead ? first : second;
        const auto syntax   = parse(parser, text, 3u);
        const auto counted  = ::DxUi::Detail::Work().rich.semanticIncrementalBuilds;
        const auto document = SP::CompleteBuild(builder, syntax, 4096u);
        Require(document != nullptr, "the third publication builds");
        const bool incrementalBuild = ::DxUi::Detail::Work().rich.semanticIncrementalBuilds != counted;
        SemanticBuilder fresh;
        const auto reference = SP::CompleteBuild(fresh, syntax, 4096u);
        const auto x = Revision5Shapes::Flatten(*document), y = Revision5Shapes::Flatten(*reference);
        std::size_t differing{}, firstDiffering               = MarkdownNoNode;
        for (std::size_t index = 0u; index < std::min(x.elements.size(), y.elements.size()); ++index)
            if (! SP::SameElement(x.elements[index], y.elements[index]))
            {
                ++differing;
                if (firstDiffering == MarkdownNoNode)
                    firstDiffering = index;
            }
        std::cout << std::format("  builder across parsers ({}): incremental {}, {} of {} elements differ from a fresh build",
                                 clearInstead ? "parser cleared" : "second parser",
                                 incrementalBuild,
                                 differing,
                                 y.elements.size());
        if (firstDiffering != MarkdownNoNode)
            std::cout << std::format("; first {}: blockIdentity {} vs fresh {}, syntaxNode {} vs {}",
                                     firstDiffering,
                                     x.elements[firstDiffering].blockIdentity,
                                     y.elements[firstDiffering].blockIdentity,
                                     x.elements[firstDiffering].syntaxNode,
                                     y.elements[firstDiffering].syntaxNode);
        std::cout << '\n';
        anyDiffering += differing;
        if (! differing)
            SP::CompareDocuments(*document, *reference, clearInstead ? "builder after the parser was cleared" : "builder fed by a second parser");
    }
    Require(anyDiffering == 0u, "a builder fed by another parse equals a fresh build (block identities of shared blocks)");
}

// The index at the editor's cap: the smallest top-level blocks up to Document::MaximumUnits, then one-character inserts at
// the first, a middle and the last block. Measures the root and what an insert copies; the item estimated 45 to 180 KB.
void TestSemanticSeamIndexAtTheCap()
{
    // A measurement for the contract's figures (DXUI_SEMANTIC_SEAM_CAP=1), about a minute in Release.
    if (! EnvironmentNumber("DXUI_SEMANTIC_SEAM_CAP", 0u))
        return;
    struct Shape
    {
        const char* name;
        std::wstring_view block;
    };
    const Shape shapes[] = {{"thematic breaks", L"---\n"},
                            {"blank-separated rules", L"***\n\n"},
                            {"paragraphs", L"a\n\n"},
                            {"html comments", L"<!---->\n"},
                            {"fences", L"```\n```\n"},
                            {"headings", L"#\n"},
                            {"reference definitions", L"[a]: b\n"}};
    const auto skip      = EnvironmentNumber("DXUI_SEMANTIC_SEAM_CAP_SKIP", 0u); // Bit i skips shape i.
    for (std::size_t shapeIndex = 0u; shapeIndex < std::size(shapes); ++shapeIndex)
    {
        const auto& shape = shapes[shapeIndex];
        if (skip & (std::size_t{1u} << shapeIndex))
            continue;
        // The most blocks of this shape that publish (at most the editor's cap in units), by bisection on fresh builds.
        const auto build = [&](std::size_t count)
        {
            std::wstring value;
            for (std::size_t block = 0u; block < count; ++block)
                value += shape.block;
            MarkdownParser probe;
            probe.Begin(value, 1u, MarkdownProfile::RichMarkdown);
            while (probe.HasPendingPreparation())
                probe.Advance(1u << 20u);
            SemanticBuilder once;
            // TryBegin: a syntax over the builder's node capacity is refused, not a contract failure.
            if (once.TryBegin(probe.Published()) != SourceResult::Success)
                return false;
            while (once.HasPendingPreparation())
                if (once.Advance(1u << 20u).status == MarkdownPreparationStatus::Failed)
                    return false;
            return once.Published() != nullptr;
        };
        std::size_t low = 1u, high = DxUi::RichText::Document::MaximumUnits / shape.block.size();
        if (! build(high))
        {
            while (low + 1u < high)
            {
                const auto middle            = (low + high) / 2u;
                (build(middle) ? low : high) = middle;
            }
            high = low > 16u ? low - 16u : low; // Headroom for the edits below.
        }
        std::wstring text;
        for (std::size_t block = 0u; block < high; ++block)
            text += shape.block;
        MarkdownParser parser;
        SemanticBuilder builder;
        std::uint64_t revision = 1u;
        const auto parse       = [&]
        {
            parser.Begin(text, revision++, MarkdownProfile::RichMarkdown);
            while (parser.HasPendingPreparation())
                parser.Advance(1u << 20u);
            return parser.Published();
        };
        std::cout << std::format("  cap, {}: {} units, parsing\n", shape.name, text.size()) << std::flush;
        auto syntax = parse();
        std::cout << std::format("  cap, {}: {} top-level syntax blocks, building\n", shape.name, syntax->Blocks().size()) << std::flush;
        DxUi::Detail::WorkCounterScope firstScope;
        auto document = SP::CompleteBuild(builder, syntax, 1u << 20u);
        if (! document)
        {
            std::cout << std::format("  cap, {}: {} units, {} top-level syntax blocks: the first build does not publish\n",
                                     shape.name,
                                     text.size(),
                                     syntax->Nodes()[0u].firstChild == MarkdownNoNode ? 0u : syntax->Blocks().size());
            continue;
        }
        const auto* index = Detail::SemanticExtensionAccess::ProjectionIndex(*document);
        std::cout << std::format("  cap, {}: {} units, {} top-level blocks, {} leaves, root {} B ({} B per entry), {} elements, {} paragraphs\n",
                                 shape.name,
                                 text.size(),
                                 index->BlockCount(),
                                 index->LeafCount(),
                                 index->LeafCount() * sizeof(Detail::SemanticRootEntry),
                                 sizeof(Detail::SemanticRootEntry),
                                 document->Elements().size(),
                                 document->Paragraphs().size());
        std::uint64_t maximumCopied{}, maximumRoot{};
        std::size_t full{};
        for (int insert = 0; insert < 30; ++insert)
        {
            const auto at = insert % 3 == 0   ? 0u
                            : insert % 3 == 1 ? (text.size() / 2u) - (text.size() / 2u) % shape.block.size()
                                              : text.size() - shape.block.size();
            // Keep the length: replace one unit of the block with an equivalent one is not possible, so insert then delete.
            text.insert(at, 1u, L'\n');
            text.erase(text.size() - 1u, 1u);
            syntax = parse();
            DxUi::Detail::WorkCounterScope scope;
            document = SP::CompleteBuild(builder, syntax, 1u << 20u);
            if (! document)
            {
                SemanticBuilder fresh;
                const bool freshPublishes = SP::CompleteBuild(fresh, syntax, 1u << 20u) != nullptr;
                std::cout << std::format("    insert {} at {}: the incremental build does not publish; a fresh build of the same syntax {}\n",
                                         insert,
                                         at,
                                         freshPublishes ? "publishes" : "does not publish either")
                          << std::flush;
                Require(! freshPublishes, "an incremental build refuses only what a fresh build refuses");
                break;
            }
            const auto delta = scope.Delta().rich;
            index            = Detail::SemanticExtensionAccess::ProjectionIndex(*document);
            maximumCopied    = std::max<std::uint64_t>(maximumCopied, delta.semanticBytesCopied);
            maximumRoot      = std::max<std::uint64_t>(maximumRoot, index->LeafCount() * sizeof(Detail::SemanticRootEntry));
            full += delta.semanticIncrementalBuilds ? 0u : 1u;
        }
        if (! document)
            continue;
        std::cout << std::format("    30 edits: semanticBytesCopied at most {} B, root at most {} B, {} full builds, {} leaves at the end\n",
                                 maximumCopied,
                                 maximumRoot,
                                 full,
                                 index->LeafCount());
        SemanticBuilder fresh;
        SP::CompareDocuments(*document, *SP::CompleteBuild(fresh, syntax, 1u << 20u), std::format("cap {}", shape.name));
    }
}

// The windowed erase against the whole-text rules over generated texts: surrogate pairs and clusters cut by the window's
// edge, regional indicators, CR LF, runs with no ASCII break longer than the window, at every caret.
void TestSemanticSeamWindowedEraseEqualsWholeText()
{
    constexpr std::wstring_view pieces[] = {L"a",
                                            L" ",
                                            L"word",
                                            L"\U0001F600",
                                            L"é",
                                            L"\U0001F1EB\U0001F1F7",
                                            L"\U0001F1EB",
                                            L"\r\n",
                                            L"\r",
                                            L"\n",
                                            L"一丁",
                                            L"\U0001F468‍\U0001F469",
                                            L"‍",
                                            L"́",
                                            L"C:",
                                            L"\\",
                                            L".",
                                            L"￼",
                                            L"\t"};
    SP::Random random{0xE4A5E000u};
    const auto rounds = EnvironmentNumber("DXUI_SEMANTIC_SEAM_ERASE_TEXTS", 60u);
    std::size_t probes{};
    for (std::size_t round = 0u; round < rounds; ++round)
    {
        std::wstring text;
        const auto length = 50u + random.Below(900u);
        // Long stretches with no ASCII-to-ASCII break: only non-ASCII pieces.
        const bool noAscii = round % 4u == 1u;
        while (text.size() < length)
        {
            const auto piece = pieces[random.Below(std::size(pieces))];
            if (noAscii && piece.front() < 0x80)
                continue;
            if (round % 4u == 2u && random.Below(3u) != 0u)
                text += L"\U0001F1EB"; // Long runs of regional indicators: pairs depend on the count before.
            else if (random.Below(40u) == 0u)
                text += static_cast<wchar_t>(random.Below(2u) ? 0xD800u : 0xDC00u); // A lone surrogate.
            else
                text += piece;
        }
        const TextSequence display(text.data(), text.size(), &Detail::ContiguousTextReader);
        for (std::size_t caret = 0u; caret <= text.size(); ++caret)
            for (const bool byWord : {false, true})
                for (const bool backwards : {false, true})
                {
                    std::pair<std::size_t, std::size_t> expected;
                    if (byWord)
                        expected = backwards ? std::pair{DxUi::FindPreviousWordBoundary(text, caret), caret}
                                             : std::pair{caret, DxUi::FindNextWordBoundary(text, caret)};
                    else
                    {
                        const auto element = DxUi::GetTextElementDeletionRange(text, caret, backwards);
                        expected           = {element.first, element.last};
                    }
                    const auto bounded = Detail::SemanticEraseRange(display, caret, byWord, backwards);
                    if (bounded != expected)
                    {
                        std::cerr << std::format("erase differs: text \"{}\" caret {} word {} backwards {}: [{}, {}) vs whole-text [{}, {})\n",
                                                 Escape(text),
                                                 caret,
                                                 byWord,
                                                 backwards,
                                                 bounded.first,
                                                 bounded.second,
                                                 expected.first,
                                                 expected.second);
                        Require(false, "the windowed erase equals the whole-text rule");
                    }
                    ++probes;
                }
    }
    std::cout << std::format("  windowed erase: {} texts, {} probes equal to the whole-text rules\n", rounds, probes);
}
