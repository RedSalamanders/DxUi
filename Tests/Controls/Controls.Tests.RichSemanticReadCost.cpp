// Attribution of the semantic projection fuzz's run time (plan item W7.1): the same fuzz steps timed by stage, record and
// text reads timed per unit on the FX8 full document, and the parse and build of a keystroke on it. Self-contained so that
// the same file builds against the trees before and after the block storage; it asserts nothing.
#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls/DxUi.RichSemanticValues.h"
#include "Support.Tests.SemanticProjection.h"
#include <chrono>
#include <cstdlib>

void TestSemanticSeamFuzzTiming();

namespace
{
using namespace DxUi::RichText;
namespace SP = SemanticProjectionTests;
using Clock  = std::chrono::steady_clock;

double Seconds(Clock::duration value)
{
    return std::chrono::duration<double>(value).count();
}

// The fuzz corpus as it stood before the block storage commit (c43e82760), so both trees run the same edits.
constexpr std::wstring_view kFixedSnippets[] = {L"a",
                                                L"Z",
                                                L" ",
                                                L"\n",
                                                L"\n\n",
                                                L"\r\n",
                                                L"# ",
                                                L"## H\n",
                                                L"- ",
                                                L"1. ",
                                                L"> ",
                                                L"> [!tip] T\n",
                                                L"| c |",
                                                L"| --- |\n",
                                                L"```",
                                                L"```\n",
                                                L"$$",
                                                L"$y$",
                                                L"*",
                                                L"**",
                                                L"`",
                                                L"[t](u)",
                                                L"![i](p.png)",
                                                L"<b>",
                                                L"</b>",
                                                L"<details><summary>S</summary>x</details>\n",
                                                L"---\n",
                                                L"    ",
                                                L": def\n",
                                                L"\U0001F600",
                                                L"[r]: https://r.test\n",
                                                L"[r]",
                                                L"[^n]",
                                                L"[^n]: note\n",
                                                L"---\ntitle: x\n---\n",
                                                L"*[HTML]: Hyper Text\n",
                                                L"HTML ",
                                                L"```mermaid\nflowchart LR\nC-->D\n```\n"};

struct Buckets
{
    Clock::duration parse{}, incremental{}, fresh{}, flatten{}, compare{}, sparse{}, immutability{};
    std::size_t publications{}, displayUnits{}, sourceUnits{};
};

// The loop of SemanticProjectionTests::RunEditFuzz with each stage timed apart; fixedCorpus picks the c43e82760 snippets.
void TimedFuzz(std::uint64_t seed,
               std::size_t edits,
               MarkdownProfile profile,
               std::optional<MarkdownExtensions> extensions,
               bool documentWide,
               bool fixedCorpus,
               Buckets& buckets)
{
    SP::Random random{seed};
    std::wstring text = SP::RichBase();
    MarkdownParser parser;
    SemanticBuilder incremental;
    std::shared_ptr<const SemanticDocument> previous;
    std::uint64_t revision = 1u;
    const auto snippet     = [&]() -> std::wstring_view
    {
        if (! fixedCorpus)
            return SP::Snippet(random, documentWide);
        for (;;)
        {
            const auto value = kFixedSnippets[random.Below(std::size(kFixedSnippets))];
            if (documentWide || (value.find(L"[^") == value.npos && value.find(L"]: ") == value.npos && value.find(L"---\ntitle") == value.npos &&
                                 value.find(L"*[") == value.npos))
                return value;
        }
    };
    for (std::size_t edit = 0u; edit <= edits; ++edit)
    {
        if (edit)
        {
            std::size_t at = random.Below(text.size() + 1u);
            if (const auto syntax = parser.Published(); syntax && random.Below(2u))
            {
                const auto node = syntax->Nodes()[random.Below(syntax->Nodes().size())];
                at              = node.block.source.first + random.Below(node.block.source.last - node.block.source.first + 1u);
            }
            switch (random.Below(8u))
            {
                case 0u: at = 0u; break;
                case 1u: at = text.size(); break;
                default: break;
            }
            at              = SP::Boundary(text, at);
            const auto kind = random.Below(5u);
            if (kind <= 1u || text.size() < 8u)
                text.insert(at, snippet());
            else if (kind <= 3u)
            {
                auto last = SP::Boundary(text, at + 1u + random.Below(kind == 2u ? 3u : 24u));
                if (last <= at)
                    last = std::min(text.size(), at + 1u);
                while (last < text.size() && ! IsEditBoundary(text, last))
                    ++last;
                text.erase(at, last - at);
            }
            else
            {
                auto last = SP::Boundary(text, at + random.Below(12u));
                while (last < text.size() && ! IsEditBoundary(text, last))
                    ++last;
                text.replace(at, last - at, snippet());
            }
            if (text.size() > 12000u)
            {
                const auto first = SP::Boundary(text, text.size() / 2u);
                text.erase(first, SP::Boundary(text, first + text.size() / 4u) - first);
                text.insert(first, L"\n\n");
            }
        }
#ifdef _DEBUG
        const bool immutability = previous != nullptr;
#else
        const bool immutability = previous != nullptr && edit % 16u == 0u;
#endif
        auto start                = Clock::now();
        const auto previousDigest = immutability ? Revision5Shapes::Hash(*previous) : 0u;
        const auto previousSyntax = immutability ? Revision5Shapes::Hash(*previous->Syntax()) : 0u;
        buckets.immutability += Clock::now() - start;
        start = Clock::now();
        parser.Begin(text, revision++, profile, extensions);
        while (parser.HasPendingPreparation())
            parser.Advance(4096u);
        const auto syntax = parser.Published();
        buckets.parse += Clock::now() - start;
        start               = Clock::now();
        const auto document = SP::CompleteBuild(incremental, syntax, 1u + random.Below(64u));
        buckets.incremental += Clock::now() - start;
        start = Clock::now();
        SemanticBuilder fresh;
        const auto reference = SP::CompleteBuild(fresh, syntax, 4096u);
        buckets.fresh += Clock::now() - start;
        start = Clock::now();
        if (immutability && (Revision5Shapes::Hash(*previous) != previousDigest || Revision5Shapes::Hash(*previous->Syntax()) != previousSyntax))
            Require(false, "timing fuzz: immutability");
        buckets.immutability += Clock::now() - start;
        if (! document || ! reference)
            continue;
        previous = document;
        start    = Clock::now();
        static_cast<void>(Revision5Shapes::Flatten(*document));
        static_cast<void>(Revision5Shapes::Flatten(*reference));
        buckets.flatten += Clock::now() - start;
        start = Clock::now();
        SP::CompareDocuments(*document, *reference, "timing fuzz");
        buckets.compare += Clock::now() - start;
        if (edit % 16u == 0u)
        {
            start = Clock::now();
            SP::CheckSparseMapAgainstDense(*document, "timing fuzz");
            buckets.sparse += Clock::now() - start;
        }
        ++buckets.publications;
        buckets.displayUnits += document->Map().DisplayLength();
        buckets.sourceUnits += text.size();
    }
}

// The FX8 document (Tests/Embedded/Embedded.Tests.PerformanceFixtureFx8.h, BuildSource), copied so ControlTests can build it
// (one diagram label differs in its letters, not in its length).
std::wstring Fx8Source(std::size_t units, std::size_t fenceLines, std::size_t tableRows)
{
    std::wstring source;
    source += L"# Rich typing fixture\n\nTyping starts at the end of this paragraph, which the first inserts and Enter presses extend";
    source += L".\n\n";
    const auto prose = [&](std::size_t index)
    {
        source += L"Paragraph " + std::to_wstring(index) + L" carries **strong** and *emphasised* words, `inline code` and a [link](https://example.com/" +
                  std::to_wstring(index) + L") so that every edit crosses styled runs of an ordinary semantic paragraph.\n\n";
    };
    for (std::size_t index = 0u; index < 4u; ++index)
        prose(index);
    source += L"$$\n\\frac{a+b}{c^2} + \\textcolor{red}{\\sqrt{x_1^2 + x_2^2}}\n$$\n\n";
    source += L"```mermaid\nflowchart TD\nA[Draft]-->B[Revise]\nB-->C[Ready]\nB-->A\nstyle A fill:#204080,color:#ffffff\n";
    source += L"linkStyle 0 stroke:#c04040,stroke-width:3px\nlinkStyle 2 stroke-dasharray:5 5\n```\n\n";
    source += L"![first raster](first.png)\n\n";
    source += L"$$\n\\sum_{k=1}^{n} k^2 = \\frac{n(n+1)(2n+1)}{6}\n$$\n\n";
    source += L"| Name | Kind | Size | Owner | State |\n| --- | --- | --- | --- | --- |\n";
    for (std::size_t row = 0u; row < tableRows; ++row)
        source += L"| item" + std::to_wstring(row) + L" | k" + std::to_wstring(row % 7u) + L" | " + std::to_wstring(row * 3u) + L" | o" +
                  std::to_wstring(row % 5u) + L" | ok |\n";
    source += L"\nAfter the table comes this paragraph, whose start receives the inserts next to the table.\n\n";
    source += L"```mermaid\nsequenceDiagram\nparticipant A\nparticipant B\nA->>B: request\nB-->>A: reply\n```\n\n";
    source += L"![second raster](second.jpg)\n\n$$\n\\int_0^1 x^2 \\, dx = \\frac{1}{3}\n$$\n\n![vector](shape.svg)\n\n![second vector](shape2.svg)\n\n";
    source += L"```cpp\n";
    for (std::size_t line = 0u; line < fenceLines; ++line)
        source += L"v" + std::to_wstring(line) + L";\n";
    source += L"```\n\n";
    for (std::size_t index = 4u; source.size() + 600u < units; ++index)
        prose(index);
    std::wstring tail = L"Final paragraph";
    while (source.size() + tail.size() + 2u < units)
        tail += tail.size() % 10u == 9u ? L' ' : L'z';
    source += tail + L".\n";
    source.resize(units, L'\n');
    return source;
}

// The readers' index searches and full block references per read (DxUi.RichSemanticValues.h), beside the time.
std::string& ReadWork()
{
    static std::string text;
    return text;
}
template <typename Body> double NanosecondsPer(std::size_t count, Body&& body, const char* name = nullptr)
{
    const auto searches = DxUi::RichText::Detail::testSemanticIndexSearches, refs = DxUi::RichText::Detail::testSemanticBlockRefs;
    const auto start = Clock::now();
    body();
    const auto elapsed = Clock::now() - start;
    if (name && count)
        ReadWork() += std::format("{} {:.3f} searches and {:.3f} block references per read; ",
                                  name,
                                  static_cast<double>(DxUi::RichText::Detail::testSemanticIndexSearches - searches) / static_cast<double>(count),
                                  static_cast<double>(DxUi::RichText::Detail::testSemanticBlockRefs - refs) / static_cast<double>(count));
    return count ? Seconds(elapsed) * 1e9 / static_cast<double>(count) : 0.0;
}
} // namespace

void TestSemanticSeamFuzzTiming()
{
    // Opt-in (DXUI_SEMANTIC_SEAM_TIMING=1): it runs the projection fuzz twice and is a measurement, not a check.
    char* value   = nullptr;
    size_t length = 0u;
    if (_dupenv_s(&value, &length, "DXUI_SEMANTIC_SEAM_TIMING") != 0 || ! value)
        return;
    std::free(value);
#ifdef _DEBUG
    const char* configuration = "Debug";
#else
    const char* configuration = "Release";
#endif
    // 1. The fuzz, both corpora, stage by stage (the test's seeds, edits and profiles).
    for (const bool fixedCorpus : {true, false})
    {
        Buckets buckets;
        const auto start = Clock::now();
        for (const auto seed : {0x7E1A0001ull, 0x7E1A0002ull, 0x7E1A0003ull, 0x7E1A0004ull})
            for (const auto& [profile, extensions, documentWide] :
                 {std::tuple{MarkdownProfile::RichMarkdown, std::optional<MarkdownExtensions>{}, true},
                  std::tuple{MarkdownProfile::RichMarkdown, std::optional(MarkdownExtensions::RichOptionalMask), true},
                  std::tuple{MarkdownProfile::Gfm029, std::optional<MarkdownExtensions>{}, true},
                  std::tuple{MarkdownProfile::RichMarkdown, std::optional(MarkdownExtensions::RichOptionalMask), false}})
                TimedFuzz(seed, 160u, profile, extensions, documentWide, fixedCorpus, buckets);
        const auto total = Seconds(Clock::now() - start);
        std::cout << std::format("TIMING {} fuzz corpus={}: total {:.2f} s, {} publications, mean source {} units, mean display {} units; parse {:.2f} s, "
                                 "incremental build {:.2f} s, fresh build {:.2f} s, two Flatten {:.2f} s, CompareDocuments {:.2f} s, sparse-vs-dense {:.2f} s, "
                                 "immutability hashes {:.2f} s; per publication {:.2f} ms\n",
                                 configuration,
                                 fixedCorpus ? "c43e82760" : "tree",
                                 total,
                                 buckets.publications,
                                 buckets.publications ? buckets.sourceUnits / buckets.publications : 0u,
                                 buckets.publications ? buckets.displayUnits / buckets.publications : 0u,
                                 Seconds(buckets.parse),
                                 Seconds(buckets.incremental),
                                 Seconds(buckets.fresh),
                                 Seconds(buckets.flatten),
                                 Seconds(buckets.compare),
                                 Seconds(buckets.sparse),
                                 Seconds(buckets.immutability),
                                 buckets.publications ? total * 1000.0 / static_cast<double>(buckets.publications) : 0.0)
                  << std::flush;
    }
    // 2. Reads on the FX8 full document (65,280 units), per record or unit.
    auto text = Fx8Source(65536u - 256u, 2000u, 200u);
    MarkdownParser parser;
    SemanticBuilder builder;
    std::uint64_t revision = 1u;
    const auto parse       = [&]
    {
        parser.Begin(text, revision++, MarkdownProfile::RichMarkdown);
        while (parser.HasPendingPreparation())
            parser.Advance(4096u);
        return parser.Published();
    };
    auto startFirst   = Clock::now();
    auto syntax       = parse();
    const auto parse0 = Seconds(Clock::now() - startFirst);
    startFirst        = Clock::now();
    auto document     = SP::CompleteBuild(builder, syntax, 4096u);
    const auto build0 = Seconds(Clock::now() - startFirst);
    Require(document != nullptr, "FX8 full publishes");
    std::size_t sink{};
    const auto elements        = document->Elements();
    const auto display         = document->Map().Display();
    const auto spans           = document->Map().Spans();
    const auto runs            = document->Runs();
    const auto source          = syntax->Source();
    const auto nodes           = syntax->Nodes();
    const auto elementNs       = NanosecondsPer(elements.size(),
                                                [&]
    {
        for (const auto& element : elements)
            sink += element.display.last + element.name.size();
    },
                                          "element in order");
    const auto randomElementNs = NanosecondsPer(elements.size(),
                                                [&]
    {
        for (std::size_t index = 0u; index < elements.size(); ++index)
            sink += elements[(index * 7919u) % elements.size()].source.first;
    },
                                                "element at random");
    const auto unitNs          = NanosecondsPer(display.size(),
                                                [&]
    {
        for (std::size_t index = 0u; index < display.size(); ++index)
            sink += display[index];
    },
                                       "display unit");
    const auto spanNs          = NanosecondsPer(spans.size(),
                                                [&]
    {
        for (const auto& span : spans)
            sink += span.display.last;
    },
                                       "span");
    const auto runNs           = NanosecondsPer(runs.size(),
                                                [&]
    {
        for (const auto& run : runs)
            sink += run.length;
    },
                                      "run");
    const auto sourceNs        = NanosecondsPer(source.size(),
                                                [&]
    {
        for (std::size_t index = 0u; index < source.size(); ++index)
            sink += source[index];
    });
    const auto nodeNs          = NanosecondsPer(nodes.size(),
                                                [&]
    {
        for (const auto& node : nodes)
            sink += node.block.source.last;
    });
    const auto& map            = document->Map();
    const auto toDisplayNs     = NanosecondsPer(map.SourceLength() + 1u,
                                                [&]
    {
        for (std::size_t offset = 0u; offset <= map.SourceLength(); ++offset)
        {
            std::size_t output{};
            if (map.TryToDisplay(offset, MappingAffinity::Leading, output) == SourceResult::Success)
                sink += output;
        }
    },
                                            "ToDisplay");
    const auto toSourceNs      = NanosecondsPer(map.DisplayLength() + 1u,
                                                [&]
    {
        for (std::size_t offset = 0u; offset <= map.DisplayLength(); ++offset)
        {
            std::size_t output{};
            if (map.TryToSource(offset, MappingAffinity::Leading, output) == SourceResult::Success)
                sink += output;
        }
    },
                                           "ToSource");
    const auto flattenStart    = Clock::now();
    static_cast<void>(Revision5Shapes::Flatten(*document));
    const auto flattenMs = Seconds(Clock::now() - flattenStart) * 1000.0;
    std::cout << std::format(
                     "TIMING {} FX8 full reads: first parse {:.1f} ms, first build {:.1f} ms; {} elements {:.1f} ns each in order, {:.1f} ns at random; "
                     "{} display units {:.1f} ns; {} spans {:.1f} ns; {} runs {:.1f} ns; {} source units {:.1f} ns; {} nodes {:.1f} ns; "
                     "ToDisplay {:.1f} ns; ToSource {:.1f} ns; Flatten {:.1f} ms (sink {})\n",
                     configuration,
                     parse0 * 1000.0,
                     build0 * 1000.0,
                     elements.size(),
                     elementNs,
                     randomElementNs,
                     display.size(),
                     unitNs,
                     spans.size(),
                     spanNs,
                     runs.size(),
                     runNs,
                     source.size(),
                     sourceNs,
                     nodes.size(),
                     nodeNs,
                     toDisplayNs,
                     toSourceNs,
                     flattenMs,
                     sink % 10u)
              << std::flush;
    std::cout << "TIMING " << configuration << " FX8 full read work: " << ReadWork() << '\n' << std::flush;
    // 3. A keystroke on FX8 full: 100 one-character prose inserts, parse and incremental build each.
    const auto site = text.find(L" extend.") + 7u;
    Clock::duration parseTime{}, buildTime{}, worst{};
    for (std::size_t insert = 0u; insert < 100u; ++insert)
    {
        text.insert(site + insert, 1u, static_cast<wchar_t>(L'a' + insert % 26u));
        auto start        = Clock::now();
        syntax            = parse();
        const auto parsed = Clock::now();
        document          = SP::CompleteBuild(builder, syntax, 4096u);
        const auto built  = Clock::now();
        parseTime += parsed - start;
        buildTime += built - parsed;
        worst = std::max(worst, built - start);
    }
    std::cout << std::format("TIMING {} FX8 full keystroke (100 prose inserts, parser + semantic builder, no layout): parse {:.2f} ms, build {:.2f} ms, "
                             "worst step {:.2f} ms\n",
                             configuration,
                             Seconds(parseTime) * 10.0,
                             Seconds(buildTime) * 10.0,
                             Seconds(worst) * 1000.0)
              << std::flush;
}
