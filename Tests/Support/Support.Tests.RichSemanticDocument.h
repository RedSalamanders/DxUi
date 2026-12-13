#pragma once
#include "Support.Tests.RichSemantic.h"
#include <DxUi/AccessibilityTextUnits.h>
#include <DxUi/RichSemanticDocument.h>

namespace RichSemanticDocumentTests
{
using namespace DxUi::RichText;
using RichSemanticTests::Check;
inline std::shared_ptr<const MarkdownSyntax> Parse(std::wstring_view source, MarkdownProfile profile = MarkdownProfile::Gfm029)
{
    MarkdownParser parser;
    parser.Begin(source, 1u, profile);
    while (parser.HasPendingPreparation())
        parser.Advance(4096u);
    return parser.Published();
}
inline std::shared_ptr<const SemanticDocument> Complete(SemanticBuilder& builder, const MarkdownSyntax& syntax)
{
    std::size_t work            = 0u;
    const bool nativeCandidates = syntax.Profile() == MarkdownProfile::RichMarkdown && std::ranges::any_of(syntax.Nodes(), [&](const auto& node) {
        return node.block.kind == MarkdownBlockKind::FencedCode && syntax.SliceInBlock(node.block.info).starts_with(L"mermaid");
    });
    const auto bound =
        4u * (syntax.Nodes().size() + syntax.Inlines().size()) + 1u + (nativeCandidates ? 8u * syntax.Source().size() + 32u : 0u) +
        (HasMarkdownExtension(syntax.Extensions(), MarkdownExtensions::Abbreviations) ? syntax.Nodes().size() + syntax.Source().size() / 128u + 32u : 0u);
    while (builder.HasPendingPreparation())
    {
        const auto step = builder.Advance(7u);
        Check(step.workUnits > 0u && step.workUnits <= 7u, "semantic owner turns obey the declared event budget");
        work += step.workUnits;
        Check(work <= bound, "semantic traversal and native source scanning have a linear event bound");
    }
    const auto result = builder.Published();
    Check(result && result->Syntax().get() == &syntax, "semantic publication retains the exact requested immutable syntax");
    return result;
}
inline std::shared_ptr<const SemanticDocument> Build(std::wstring_view source, MarkdownProfile profile = MarkdownProfile::Gfm029)
{
    const auto syntax = Parse(source, profile);
    SemanticBuilder builder;
    builder.Begin(syntax);
    return Complete(builder, *syntax);
}
inline void CheckGraph(const SemanticDocument& document)
{
    const auto& map     = document.Map();
    const auto source   = document.Syntax()->Source();
    const auto elements = document.Elements();
    Check(! elements.empty() && elements[0u].role == SemanticRole::Document && elements[0u].parent == MarkdownNoNode,
          "semantic document has one parentless document root");
    std::vector<bool> visited(elements.size(), false);
    std::vector<std::size_t> pending(1u, 0u);
    while (! pending.empty())
    {
        const auto index = pending.back();
        pending.pop_back();
        Check(index < elements.size() && ! visited[index], "semantic ownership graph is dense, acyclic and singly owned");
        visited[index]      = true;
        const auto& element = elements[index];
        Check(element.source.first <= element.source.last && element.source.last <= source.size() && IsEditBoundary(source, element.source.first) &&
                  IsEditBoundary(source, element.source.last) && element.display.first <= element.display.last && element.display.last <= map.DisplayLength(),
              "semantic element ranges use valid bounded source/display coordinates");
        if (element.parent != MarkdownNoNode)
        {
            Check(element.parent < elements.size() && elements[element.parent].display.first <= element.display.first &&
                      element.display.last <= elements[element.parent].display.last,
                  "semantic children fit their enclosing display range");
        }
        std::size_t siblings = 0u;
        for (auto child = element.firstChild; child != MarkdownNoNode; child = elements[child].nextSibling)
        {
            Check(++siblings <= elements.size(), "semantic sibling chains terminate");
            Check(child < elements.size() && elements[child].parent == index, "semantic child edges retain their actual parent");
            pending.push_back(child);
        }
    }
    Check(std::all_of(visited.begin(), visited.end(), [](bool value) { return value; }), "semantic forest has no unreachable element");
    std::size_t styled = 0u;
    for (const auto& run : document.Runs())
    {
        Check(styled <= map.DisplayLength() && run.start == styled && run.length > 0u && run.length <= map.DisplayLength() - styled &&
                  ! (run.flags & ~(Bold | Italic | Code | Strike | Underline | Link | Marked)) && run.heading <= 6u,
              "semantic styles partition the complete display");
        styled += run.length;
    }
    Check(styled == map.DisplayLength(), "semantic style coverage is complete");
    std::size_t sourceStyled = 0u;
    for (const auto& run : document.SourceRuns())
    {
        Check(run.start == sourceStyled && run.length > 0u && run.length <= source.size() - sourceStyled && IsEditBoundary(source, run.start) &&
                  IsEditBoundary(source, run.start + run.length),
              "source format units partition raw UTF-16 without splitting scalar or CRLF ownership");
        sourceStyled += run.length;
    }
    Check(sourceStyled == source.size(), "hidden syntax and transformed values have complete source format coverage");
    std::size_t previous = 0u;
    for (const auto& paragraph : document.Paragraphs())
    {
        Check(paragraph.element < elements.size() && paragraph.syntaxNode < document.Syntax()->Nodes().size() && paragraph.display.first >= previous &&
                  paragraph.display.first < paragraph.display.last && paragraph.display.last <= map.DisplayLength(),
              "semantic geometry paragraphs are bounded ordered leaf ranges");
        previous = paragraph.display.last;
    }
    for (std::size_t offset = 0u; offset <= map.DisplayLength(); ++offset)
        if (IsEditBoundary(map.Display(), offset))
        {
            Check(IsEditBoundary(source, map.ToSource(offset)) && IsEditBoundary(source, map.ToSource(offset, MappingAffinity::Trailing)),
                  "every display hit returns a legal source ACP");
        }
}
inline void DirectedValues()
{
    struct Example
    {
        std::wstring_view source, display;
    };
    constexpr Example examples[] = {{L"# A &amp; **B**\r\n\r\nText \\*literal\\* and \x0060\x0060 code \x0060\x0060.\n", L"A & B\nText *literal* and code.\n"},
                                    {L"> one\r\n> \x0060two\r\n> three\x0060\n", L"one two three\n"},
                                    {L"\x0060 a\r\nb \x0060\n", L"a b\n"},
                                    {L"one  \r\ntwo\\\nthree\n", L"one\ntwo\nthree\n"},
                                    {L"- [x] done\n- [ ] todo\n", L"\u2611 done\n\u2610 todo\n"},
                                    {L"3) one\n4) two\n   - child\n", L"3) one\n4) two\n\u2022 child\n"},
                                    {L"| h | j |\n| :--- | ---: |\n| x |\n", L"h\tj\nx\t \n"},
                                    {L"[go](https://example.invalid \"hint\") ![a *b*](local \"pic\")\n", L"go [image: a b]\n"},
                                    {L"<script>alert(1)</script>\n", L"<script>alert(1)</script>\n"},
                                    {L"    a &amp; \\*\r\n", L"a &amp; \\*\n"},
                                    {L"[only]: /definition\n", L""},
                                    {L"&fjlig; &#x1f600; &NotEqualTilde;\n", L"fj \U0001f600 \u2242\u0338\n"}};
    for (const auto profile : {MarkdownProfile::CommonMark0312, MarkdownProfile::Gfm029, MarkdownProfile::RichMarkdown})
    {
        for (std::size_t index = 0u; index < std::size(examples); ++index)
        {
            // Tasks and tables are explicitly GFM extensions, not CommonMark.
            if (profile == MarkdownProfile::CommonMark0312 && (index == 4u || index == 6u))
                continue;
            const auto document = Build(examples[index].source, profile);
            if (document->Map().Display() != examples[index].display)
                std::wcerr << L"semantic directed index=" << index << L" profile=" << static_cast<int>(profile) << L"\nexpected:\n"
                           << examples[index].display << L"actual:\n"
                           << TextCopy(document->Map().Display()) << L'\n';
            Check(document->Syntax()->Source() == examples[index].source && document->Map().Display() == examples[index].display,
                  "independent directed semantic output retains exact source");
            CheckGraph(*document);
        }
    }
    const auto code = Build(L"\x0060 a\r\nb \x0060\n");
    RichSemanticTests::CheckRanges(code->Map().SourceRanges({1u, 2u}), {{3u, 5u}}, "normalized code space owns the complete raw CRLF");
    RichSemanticTests::CheckRanges(code->Map().DisplayRanges({0u, 2u}), {}, "code delimiter and trimmed leading space have no glyph selection");
    const auto entities = Build(L"&fjlig; &#x1f600;\n");
    RichSemanticTests::CheckRanges(entities->Map().SourceRanges({1u, 2u}), {{0u, 7u}}, "named two-scalar entity is one source edit target");
    const auto table = Build(examples[6u].source);
    const auto tableRole =
        std::find_if(table->Elements().begin(), table->Elements().end(), [](const auto& element) { return element.role == SemanticRole::Table; });
    Check(tableRole != table->Elements().end() && tableRole->rows == 2u && tableRole->columns == 2u && table->Paragraphs().size() == 4u,
          "table metadata retains exact row/column geometry including padding");
    Check(table->Paragraphs()[0u].alignment == MarkdownAlignment::Left && table->Paragraphs()[1u].alignment == MarkdownAlignment::Right,
          "semantic table cells retain declared independent alignments");
    const auto links = Build(examples[7u].source);
    const auto image =
        std::find_if(links->Elements().begin(), links->Elements().end(), [](const auto& element) { return element.role == SemanticRole::Image; });
    Check(image != links->Elements().end() && image->name == L"a b" && image->destination == L"local" && image->title == L"pic",
          "atomic image alternative retains editable source, accessible name and inert destination/title");
    const auto breakSyntax = Parse(L"one\r\ntwo\n");
    SemanticBuilder breakBuilder;
    breakBuilder.Begin(breakSyntax);
    const auto ordinaryBreak = Complete(breakBuilder, *breakSyntax);
    Check(ordinaryBreak->Map().Display() == L"one two\n", "default soft break remains a space");
    breakBuilder.SetSoftBreakPolicy(SoftBreakPolicy::LineBreak);
    Check(! breakBuilder.Published(), "changing soft-break policy retires the builder publication");
    breakBuilder.Begin(breakSyntax);
    const auto visibleBreak = Complete(breakBuilder, *breakSyntax);
    Check(visibleBreak->Syntax()->Source() == L"one\r\ntwo\n" && visibleBreak->Map().Display() == L"one\ntwo\n" &&
              ordinaryBreak->Map().Display() == L"one two\n",
          "line-break policy changes only presentation and retains the previous immutable document");
    RichSemanticTests::CheckRanges(visibleBreak->Map().SourceRanges({3u, 4u}), {{3u, 5u}}, "displayed soft break maps to its full source CRLF");
    Check(breakBuilder.TrySetSoftBreakPolicy(static_cast<SoftBreakPolicy>(99)) == SourceResult::InvalidSource, "invalid soft-break policy is rejected");
    Check(breakBuilder.Published() == visibleBreak, "invalid soft-break policy leaves the current publication intact");
}
static_assert(static_cast<unsigned>(MarkdownExtensions::WikiLinks) == 512u);
static_assert(static_cast<unsigned>(MarkdownExtensions::RichAll) == 1023u);
static_assert(static_cast<unsigned>(MarkdownExtensions::DefinitionLists) == 1024u);
static_assert(static_cast<unsigned>(MarkdownExtensions::Abbreviations) == 2048u);
static_assert(static_cast<unsigned>(MarkdownExtensions::RichOptionalMask) == 4095u);
inline void HeadingOutlineAndFragments()
{
    const std::wstring source = L"# Hello *world*\n\n## Hello world\n\n# Hello world-1\n\n# Hello world\n\n# Caf\u00e9\n\n# A &amp; B\n";
    const auto document       = Build(source, MarkdownProfile::RichMarkdown);
    const auto headings       = document->Headings();
    Check(headings.size() == 6u && headings[0].level == 1u && headings[1].level == 2u && headings[0].name == L"Hello world" &&
              headings[0].slug == L"hello-world" && headings[1].slug == L"hello-world-1" && headings[2].slug == L"hello-world-1-1" &&
              headings[3].slug == L"hello-world-2" && headings[4].slug == L"caf\u00e9" && headings[5].name == L"A & B",
          "outline retains heading order, levels, formatted names and collision-safe fragment ids");
    Check(headings[0].source.first == 0u && headings[0].target.first == 2u && document->ResolveHeadingFragment(L"#hello-world-2") == headings[3].target &&
              document->ResolveHeadingFragment(L"#caf%C3%A9") == headings[4].target && ! document->ResolveHeadingFragment(L"#caf%ZZ") &&
              ! document->ResolveHeadingFragment(L"#%C0%80") && ! document->ResolveHeadingFragment(L"https://example.test"),
          "fragment resolution shares exact source targets and rejects malformed external references");
    const auto toc          = BuildHeadingTableOfContents(*document);
    std::wstring checkedToc = L"old";
    Check(TryBuildHeadingTableOfContents(*document, checkedToc) == SourceResult::Success && checkedToc == toc,
          "checked heading export matches the complete value-returning result");
    std::size_t count = 42u;
    Check(TryVisitSemanticWords(*document, {1u, document->Map().DisplayLength() + 1u}, nullptr, nullptr, count) == SourceResult::InvalidRange && count == 42u,
          "invalid word interval preserves the caller's count");
    Check(toc == L"- [Hello world](#hello-world)\n  - [Hello world](#hello-world-1)\n- [Hello world\\-1](#hello-world-1-1)\n- [Hello world](#hello-world-2)\n- "
                 L"[Caf\u00e9](#caf%C3%A9)\n- [A &amp; B](#a--b)\n",
          "generated Markdown outline escapes and percent-encodes stable heading references");
    const auto parsedToc = Build(toc, MarkdownProfile::RichMarkdown);
    Check(parsedToc->Map().Display().find(L"Hello world-1") != std::wstring_view::npos && std::ranges::any_of(parsedToc->Elements(),
                                                                                                              [](const auto& item)
    { return item.role == SemanticRole::Link && item.name == L"Hello world-1" && item.destination == L"#hello-world-1-1"; }),
          "escaped outline label and fragment round-trip through the Markdown semantic parser");
    Check(document->Syntax()->Source() == source, "outline generation leaves source intact");
}
inline void SupplementaryWordNavigation()
{
    struct Fixture
    {
        std::wstring_view text;
        std::size_t end;
    };
    for (const auto& fixture : std::array{Fixture{L"\U0002000Ba next", 3u}, Fixture{L"a\U0001d7d8b next", 4u}, Fixture{L"\U0001e900a next", 3u}})
    {
        const auto word = DxUi::GetEnclosingAccessibilityTextUnitSpan(fixture.text, 1u, TextUnit_Word);
        Check(word.start == 0u && word.end == fixture.end, "native/UIA word units retain mixed BMP and supplementary letters/digits");
    }
    const auto beforeEmoji = DxUi::GetEnclosingAccessibilityTextUnitSpan(L"a\U0001f600b", 0u, TextUnit_Word);
    const auto emoji       = DxUi::GetEnclosingAccessibilityTextUnitSpan(L"a\U0001f600b", 2u, TextUnit_Word);
    Check(beforeEmoji.start == 0u && beforeEmoji.end == 1u && emoji.start == 1u && emoji.end == 3u,
          "emoji word boundaries remain distinct and preserve their complete surrogate pair");
}
inline void SupplementaryWordStarts()
{
    const auto adlam = Build(L"\U0001e900\U0001e901 \U0001e902\n");
    Check(CountWords(*adlam) == 2u, "supplementary-script words are counted from their first complete scalar");
    const auto mixed = Build(L"\U0002000Ba b\n");
    const auto unit  = DxUi::GetEnclosingAccessibilityTextUnitSpan(L"\U0002000Ba b\n", 1u, TextUnit_Word);
    Check(unit.start == 0u && unit.end == 3u, "native UIA word boundaries share complete supplementary-letter admission");
    struct Words
    {
        std::vector<std::wstring> text;
        std::vector<MarkdownRange> display, source;
    } words;
    const auto visitor = +[](void* context, std::wstring_view text, MarkdownRange display, std::span<const MarkdownRange> source)
    {
        auto& result = *static_cast<Words*>(context);
        Check(source.size() == 1u, "plain supplementary words retain one complete source interval");
        result.text.emplace_back(text);
        result.display.push_back(display);
        result.source.push_back(source.front());
        return true;
    };
    Check(VisitSemanticWords(*mixed, {0u, mixed->Map().DisplayLength()}, visitor, &words) == 2u && words.text.size() == 2u && words.text[0] == L"\U0002000Ba" &&
              words.display[0] == MarkdownRange{0u, 3u} && words.source[0] == MarkdownRange{0u, 3u},
          "word visitors never truncate a supplementary leading letter or its source range");
    Check(CountWords(*Build(L"\U0001f600 a\n")) == 1u, "an emoji is not admitted as an alphanumeric word start");
    Check(VisitSemanticWords(*mixed, {1u, 2u}, nullptr, nullptr) == 1u, "an interior supplementary ACP visits its complete word once");
}
inline void ContainerPrefixOwnership()
{
    struct Fixture
    {
        std::wstring_view source, prefix;
        SemanticRole role;
    };
    for (const auto& fixture : std::array{Fixture{L"- Term\n  : description\n", L"\u2022 ", SemanticRole::DefinitionList},
                                          Fixture{L"1. Term\n   : description\n", L"1. ", SemanticRole::DefinitionList},
                                          Fixture{L"- > [!note] Title\n", L"\u2022 ", SemanticRole::Callout},
                                          Fixture{L"- > [!note] Title\n  > body\n", L"\u2022 ", SemanticRole::Callout}})
    {
        MarkdownParser parser;
        parser.Begin(fixture.source, 1u, MarkdownProfile::RichMarkdown, MarkdownExtensions::RichAll | MarkdownExtensions::DefinitionLists);
        while (parser.HasPendingPreparation())
            parser.Advance(17u);
        const auto syntax = parser.Published();
        SemanticBuilder builder;
        builder.Begin(syntax);
        const auto document = Complete(builder, *syntax);
        Check(std::ranges::any_of(document->Elements(), [&](const auto& element) { return element.role == fixture.role; }),
              "the marker fixture actually exercises the requested semantic extension");
        const auto text = TextCopy(document->Map().Display());
        Check(text.starts_with(fixture.prefix) && ! document->Paragraphs().empty(), "the first visible extension paragraph retains its outer marker");
        const auto& first = document->Paragraphs().front();
        Check(first.markerOwner != MarkdownNoNode && first.markerEnd > first.display.first &&
                  syntax->Nodes()[first.markerOwner].block.kind == MarkdownBlockKind::ListItem,
              "the visible prefix retains its actual list-item owner and marker gutter");
        Check(text.find(fixture.prefix, fixture.prefix.size()) == text.npos, "a callout body or definition continuation never duplicates the prefix");
        Check(document->Syntax()->Source() == fixture.source, "semantic extension prefixes never rewrite authored source");
        CheckGraph(*document);
    }
    const auto nested = Build(L"- > [!note] Title\n  > body\n  >\n  > - child\n", MarkdownProfile::RichMarkdown);
    Check(std::ranges::any_of(nested->Elements(), [](const auto& element) { return element.role == SemanticRole::Callout; }) &&
              std::ranges::count(TextCopy(nested->Map().Display()), L'\u2022') == 2,
          "a prefixed callout body retains the independent nested-list marker");
    CheckGraph(*nested);

    MarkdownParser footerParser;
    footerParser.Begin(L"reference[^1]\n\n[^1]: Term\n    : description\n",
                       1u,
                       MarkdownProfile::RichMarkdown,
                       MarkdownExtensions::RichAll | MarkdownExtensions::DefinitionLists);
    while (footerParser.HasPendingPreparation())
        footerParser.Advance(17u);
    const auto footerSyntax = footerParser.Published();
    SemanticBuilder footerBuilder;
    footerBuilder.Begin(footerSyntax);
    const auto footer = Complete(footerBuilder, *footerSyntax);
    const auto term   = std::ranges::find(footer->Elements(), SemanticRole::DefinitionTerm, &SemanticElement::role);
    Check(term != footer->Elements().end(), "the footer fixture actually projects a definition term");
    const auto termIndex = static_cast<std::size_t>(term - footer->Elements().begin());
    const auto paragraph = std::ranges::find(footer->Paragraphs(), termIndex, &SemanticParagraph::element);
    Check(paragraph != footer->Paragraphs().end() && paragraph->markerEnd > paragraph->display.first &&
              TextCopy(footer->Map().Display()).substr(paragraph->display.first).starts_with(L"1. "),
          "a definition term retains the independent footer label exactly once");
    CheckGraph(*footer);
}
inline void OptionalDefinitionsAndAbbreviations()
{
    const std::wstring source =
        L"HTML and HTML5 and html. `HTML`\n\n*[HTML]: Hyper Text Markup Language\n\nTerm\n: first **description**\n: second description\n\nAfter\n";
    const auto defaults = Build(source, MarkdownProfile::RichMarkdown);
    Check(std::ranges::none_of(defaults->Elements(),
                               [](const auto& element) { return element.role == SemanticRole::DefinitionList || element.role == SemanticRole::Abbreviation; }),
          "definition and abbreviation extensions are off by default");
    MarkdownParser parser;
    const auto extensions = MarkdownExtensions::RichAll | MarkdownExtensions::DefinitionLists | MarkdownExtensions::Abbreviations;
    parser.Begin(source, 1u, MarkdownProfile::RichMarkdown, extensions);
    while (parser.HasPendingPreparation())
        parser.Advance(7u);
    const auto syntax = parser.Published();
    SemanticBuilder builder;
    builder.Begin(syntax);
    const auto document = Complete(builder, *syntax);
    CheckGraph(*document);
    Check(document->Syntax()->Source() == source && document->Map().Display().find(L"*[HTML]:") == std::wstring::npos &&
              document->Map().Display().find(L"HTML and HTML5 and html.") != std::wstring::npos && TextCopy(document->Map().Display()).ends_with(L"After\n"),
          "opt-in definitions hide only the recognized declaration while preserving the exact raw source and surrounding text");
    const auto abbreviation = std::ranges::find(document->Elements(), SemanticRole::Abbreviation, &SemanticElement::role);
    Check(abbreviation != document->Elements().end() && abbreviation->name == L"HTML" && abbreviation->title == L"Hyper Text Markup Language" &&
              std::ranges::count(document->Elements(), SemanticRole::Abbreviation, &SemanticElement::role) == 1u,
          "only the exact case-sensitive standalone word has the authored expansion; code and longer words stay ordinary");
    const auto list = std::ranges::find(document->Elements(), SemanticRole::DefinitionList, &SemanticElement::role);
    Check(list != document->Elements().end() && std::ranges::count(document->Elements(), SemanticRole::DefinitionTerm, &SemanticElement::role) == 1u &&
              std::ranges::count(document->Elements(), SemanticRole::DefinitionDescription, &SemanticElement::role) == 2u,
          "one term and two descriptions receive distinct source-owned list roles");
    const auto strongOffset = document->Map().Display().find(L"description");
    Check(strongOffset != std::wstring::npos &&
              std::ranges::any_of(document->Runs(),
                                  [&](const auto& run) { return run.start <= strongOffset && strongOffset < run.start + run.length && (run.flags & Bold); }),
          "Markdown inline emphasis inside a description retains native semantic styling");
    for (const auto profile : {MarkdownProfile::CommonMark0312, MarkdownProfile::Gfm029})
    {
        Check(parser.TryBegin(source, 2u, profile, extensions) == MarkdownResult::InvalidProfile,
              "opt-in rich extensions are unavailable to standard profiles");
        Check(parser.Published() == syntax && ! parser.HasPendingPreparation(), "invalid profile options leave the prior parser publication intact");
    }
    const std::wstring malformed = L"*[X]: First\n\n*[X]: Second\n\nBad term\n: <formatted>\n\nX Xray\n";
    parser.Begin(malformed, 3u, MarkdownProfile::RichMarkdown, extensions);
    while (parser.HasPendingPreparation())
        parser.Advance(7u);
    const auto malformedSyntax = parser.Published();
    builder.Begin(malformedSyntax);
    const auto rejected = Complete(builder, *malformedSyntax);
    Check(rejected->Syntax()->Source() == malformed && rejected->Map().Display().find(L"Second") != std::wstring::npos &&
              std::ranges::none_of(rejected->Elements(), [](const auto& element) { return element.role == SemanticRole::DefinitionList; }) &&
              std::ranges::count(rejected->Elements(), SemanticRole::Abbreviation, &SemanticElement::role) == 1u,
          "duplicate definitions and unsupported HTML lists stay ordinary, and longer words do not gain a tooltip");
    std::wstring capped(L"K0 K128\n\n");
    for (unsigned index = 0u; index < 129u; ++index)
        capped.append(L"*[K").append(std::to_wstring(index)).append(L"]: expansion\n\n");
    parser.Begin(capped, 4u, MarkdownProfile::RichMarkdown, extensions);
    while (parser.HasPendingPreparation())
        parser.Advance(7u);
    const auto cappedSyntax = parser.Published();
    builder.Begin(cappedSyntax);
    const auto cappedDocument = Complete(builder, *cappedSyntax);
    Check(cappedDocument->Syntax()->Source() == capped && cappedDocument->Map().Display().find(L"*[K128]: expansion") != std::wstring::npos &&
              std::ranges::count(cappedDocument->Elements(), SemanticRole::Abbreviation, &SemanticElement::role) == 1u,
          "the 129th declaration stays ordinary while the first 128 remain bounded and source-exact");
    std::wstring manyLists(0u, L' ');
    for (unsigned index = 0u; index < 242u; ++index)
    {
        manyLists.append(L"term-").append(std::to_wstring(index)).append(L"\n");
        for (unsigned line = 0u; line < 16u; ++line)
            manyLists.append(L": line-").append(std::to_wstring(line)).append(L"\n");
        manyLists.append(L"\n");
    }
    parser.Begin(manyLists, 5u, MarkdownProfile::RichMarkdown, extensions);
    while (parser.HasPendingPreparation())
        parser.Advance(7u);
    const auto manySyntax = parser.Published();
    builder.Begin(manySyntax);
    const auto many  = Complete(builder, *manySyntax);
    const auto lists = std::ranges::count(many->Elements(), SemanticRole::DefinitionList, &SemanticElement::role);
    Check(many->Syntax()->Source() == manyLists && many->Paragraphs().size() <= SemanticDocument::MaximumParagraphs && lists > 0 && lists < 242 &&
              many->Map().Display().find(L"term-241") != std::wstring::npos,
          "aggregate paragraph admission preserves late ordinary content instead of failing the whole document");
    std::wstring lengthy(L"HTML ");
    lengthy.append(8192u, L'a');
    lengthy.append(L"\n\n*[HTML]: Hyper Text\n");
    parser.Begin(lengthy, 6u, MarkdownProfile::RichMarkdown, extensions);
    while (parser.HasPendingPreparation())
        parser.Advance(7u);
    const auto lengthySyntax = parser.Published();
    builder.Begin(lengthySyntax);
    const auto first = builder.Advance(1u);
    Check(first.workUnits == 1u && builder.HasPendingPreparation() && builder.Published() == many,
          "abbreviation collection yields and retains the previous publication");
    builder.Cancel();
    Check(! builder.HasPendingPreparation() && builder.Published() == many, "cancelling abbreviation staging leaves published semantics intact");
    builder.Begin(lengthySyntax);
    std::size_t turns{};
    while (builder.HasPendingPreparation())
    {
        const auto step = builder.Advance(1u);
        Check(step.workUnits == 1u, "abbreviation source scan respects each one-unit owner turn");
        ++turns;
    }
    Check(turns > 32u && builder.Published()->Syntax()->Source() == lengthy &&
              std::ranges::count(builder.Published()->Elements(), SemanticRole::Abbreviation, &SemanticElement::role) == 1u,
          "long text is processed cooperatively without matching a suffix of an oversized word");
}
inline void AuthoredImagePresentation()
{
    const std::wstring source = L"![map](map.png){width=48 height=40 align=center caption=\"Map overview\"}\n";
    const auto syntax         = Parse(source, MarkdownProfile::RichMarkdown);
    Check(std::ranges::count_if(syntax->Inlines(), [](const auto& node) { return node.kind == MarkdownInlineKind::Text && node.source.first >= 15u; }) > 1,
          "valid image attributes exercise multiple contiguous inline text siblings");
    const auto document = Build(source, MarkdownProfile::RichMarkdown);
    CheckGraph(*document);
    const auto image = std::ranges::find(document->Elements(), SemanticRole::Image, &SemanticElement::role);
    Check(image != document->Elements().end() && image->imageWidth == 48u && image->imageHeight == 40u && image->name == L"map" && image->source.first == 0u &&
              image->source.last == source.size() - 1u && document->Syntax()->Source() == source,
          "standalone Markdown image retains exact complete source ownership and authored size");
    Check(document->Map().Display().find(L"Map overview") != std::wstring::npos && document->Map().Display().find(L"width=") == std::wstring::npos &&
              document->Paragraphs().front().alignment == MarkdownAlignment::Center,
          "caption is explicitly authored and the standalone paragraph is centered");
    const auto captionAt  = document->Map().Display().find(L"Map overview");
    const auto imageIndex = static_cast<std::size_t>(image - document->Elements().begin());
    Check(document->Map().ToSource(captionAt) == source.find(L"Map overview") && document->SourceEditingRange(imageIndex) == std::optional(image->source),
          "generated caption maps to its authored anchor and F2 owns the complete image syntax");
    const std::wstring htmlSource = L"<img src='map.png' alt='map' width='48' height='40' align='right' data-caption='Map overview'>\n";
    const auto html               = Build(htmlSource, MarkdownProfile::RichMarkdown);
    CheckGraph(*html);
    const auto htmlImage = std::ranges::find(html->Elements(), SemanticRole::Image, &SemanticElement::role);
    Check(htmlImage != html->Elements().end() && htmlImage->imageWidth == 48u && htmlImage->imageHeight == 40u && htmlImage->title.empty() &&
              html->Map().Display().find(L"Map overview") != std::wstring::npos && html->Paragraphs().front().alignment == MarkdownAlignment::Right &&
              html->Syntax()->Source() == htmlSource,
          "standalone HTML image accepts explicit caption and alignment without treating title as caption");
    for (const auto invalid : {L"![map](map.png){width=0}\n",
                               L"![map](map.png){width=12 width=24}\n",
                               L"prefix ![map](map.png){align=center}\n",
                               L"![map](map.png){caption=\"A *cross} brace*\"}\n",
                               L"![map](map.png){caption=\"A\x7f B\"}\n"})
    {
        const auto rejected = Build(invalid, MarkdownProfile::RichMarkdown);
        Check(rejected->Map().Display().find(L"![map](map.png){") != std::wstring::npos && rejected->Syntax()->Source() == invalid &&
                  std::ranges::none_of(rejected->Elements(), [](const auto& item) { return item.role == SemanticRole::Image; }),
              "invalid and non-standalone Markdown presentation attributes remain literal");
    }
    for (const auto caption : {L"A *styled* text", L"[see](url)"})
    {
        const std::wstring input    = L"![map](map.png){caption=\"" + std::wstring(caption) + L"\"}\n";
        const auto literalCaption   = Build(input, MarkdownProfile::RichMarkdown);
        const auto literalCaptionAt = literalCaption->Map().Display().find(caption);
        CheckGraph(*literalCaption);
        Check(literalCaptionAt != std::wstring_view::npos && literalCaption->Map().ToSource(literalCaptionAt) == input.find(caption) &&
                  std::ranges::count(literalCaption->Elements(), SemanticRole::Image, &SemanticElement::role) == 1u &&
                  std::ranges::none_of(literalCaption->Elements(), [](const auto& item) { return item.role == SemanticRole::Link; }),
              "quoted caption punctuation remains literal and maps to its original source");
    }
    for (const auto input :
         {L"![map](map.png){width=2\n\nordinary } text\n", L"![map](map.png){width=2\nordinary } text\n", L"![map](map.png){width=2 *bad*}\n\nnext } text\n"})
    {
        const auto rejected = Build(input, MarkdownProfile::RichMarkdown);
        CheckGraph(*rejected);
        const auto display = TextCopy(rejected->Map().Display());
        const auto marker  = display.find(L"ordinary } text");
        const auto tail    = display.find(L"next } text");
        Check(rejected->Syntax()->Source() == input && display.find(L"![map](map.png){width=2") != display.npos &&
                  std::ranges::none_of(rejected->Elements(), [](const auto& item) { return item.role == SemanticRole::Image; }) &&
                  ((marker != display.npos && display.find(L"ordinary } text", marker + 1u) == display.npos) ||
                   (tail != display.npos && display.find(L"next } text", tail + 1u) == display.npos && display.find(L"*bad*}") != display.npos)),
              "malformed image suffix stays in its leaf and line without duplicating later content or split inline owners");
    }
    const auto standard = Build(source, MarkdownProfile::Gfm029);
    Check(standard->Map().Display().find(L"{width=") != std::wstring::npos, "the ordinary GFM profile does not consume RichMarkdown image presentation syntax");
    const auto invalidHtml = Build(L"<img src='map.png' width='0' data-caption='bad'>\n", MarkdownProfile::RichMarkdown);
    Check(invalidHtml->Map().Display().find(L"<img") != std::wstring::npos &&
              std::ranges::none_of(invalidHtml->Elements(), [](const auto& item) { return item.role == SemanticRole::Image; }),
          "invalid HTML presentation preserves the complete source leaf");
    const auto htmlMixed = Build(L"text <img src='map.png' align='center'>\n", MarkdownProfile::RichMarkdown);
    Check(htmlMixed->Map().Display().find(L"<img") != std::wstring::npos, "non-standalone HTML alignment preserves the complete literal leaf");
}
inline void NativeHtmlAndLinkPresentation()
{
    struct TagStyle
    {
        std::wstring_view name;
        unsigned flags;
    };
    constexpr TagStyle tagStyles[] = {
        {L"b", Bold}, {L"strong", Bold}, {L"i", Italic}, {L"em", Italic}, {L"u", Underline}, {L"s", Strike}, {L"del", Strike}, {L"code", Code}, {L"span", 0u}};
    for (const auto& tag : tagStyles)
    {
        const auto document = Build(std::wstring(L"one <") + std::wstring(tag.name) + L">x</" + std::wstring(tag.name) + L">\n");
        Check(document->Map().Display() == L"one x\n", "every accepted inline style tag has an independent display oracle");
        const auto run = std::find_if(
            document->Runs().begin(), document->Runs().end(), [](const auto& value) { return value.start <= 4u && 4u < value.start + value.length; });
        Check(run != document->Runs().end() && run->flags == tag.flags, "each native style alias maps to its declared style flags");
        CheckGraph(*document);
    }
    for (unsigned level = 1u; level <= 6u; ++level)
    {
        const auto digit    = static_cast<wchar_t>(L'0' + level);
        const auto document = Build(std::wstring(L"<h") + digit + L">heading</h" + digit + L">\n");
        Check(document->Map().Display() == L"heading\n" && document->Elements()[1u].role == SemanticRole::Heading &&
                  document->Elements()[1u].heading == level && document->Runs().front().heading == level,
              "all six native HTML heading levels retain explicit native role/style metadata");
    }
    for (const auto destination : {L"http://example.invalid", L"mailto:a@example.invalid", L"relative/path#part", L"#fragment", L""})
    {
        const auto document = Build(std::wstring(L"one <a title='hint' href='") + destination + L"'>label</a>\n");
        Check(document->Map().Display() == L"one label\n", "supported HTML URI forms and title-before-href stay inert native text");
    }
    for (const auto breakTag : {L"<br>", L"<br/>", L"<br />", L"<BR />"})
        Check(Build(std::wstring(L"one") + breakTag + L"two\n")->Map().Display() == L"one\ntwo\n", "all declared void-break spellings have one native LF");
    for (const auto profile : {MarkdownProfile::Gfm029, MarkdownProfile::RichMarkdown})
    {
        constexpr std::wstring_view source = L"| a<br> | b |\n| --- | --- |\n";
        const auto table                   = Build(source, profile);
        Check(table->Syntax()->Source() == source && table->Map().Display() == L"a\n\tb\n",
              "a cell ending in an HTML break retains its following generated column separator");
        const auto tab = std::ranges::find_if(table->Map().Spans(), [](const auto& span) {
            return span.kind == DisplaySpanKind::Generated && span.display.first == 2u && span.display.last == 3u;
        });
        Check(tab != table->Map().Spans().end() && tab->source.first == tab->source.last, "the column separator is generated at an empty source boundary");
        Check(Build(L"one<br>\n", profile)->Map().Display() == L"one\n", "a trailing HTML break still ends an ordinary paragraph without an extra line");
    }
    for (const auto ruleSource : {L"<hr>\n", L"<HR />\r\n", L"  <hr/>\n"})
    {
        const auto ruleDocument = Build(ruleSource);
        const auto ruleElement  = std::ranges::find(ruleDocument->Elements(), SemanticRole::Rule, &SemanticElement::role);
        Check(ruleElement != ruleDocument->Elements().end() && ruleElement->nativeHtml && ruleDocument->Map().Display() == L"\ufffc\n" &&
                  ruleDocument->Syntax()->Source() == ruleSource,
              "a standalone attribute-free HTML rule uses native thematic geometry and exact source");
        CheckGraph(*ruleDocument);
    }
    for (const auto invalidRule : {L"one <hr> two\n", L"<hr class='x'>\n", L"</hr>\n"})
        Check(Build(invalidRule)->Map().Display() == invalidRule, "inline or attributed HTML rules remain a literal complete leaf");
    for (const auto profile : {MarkdownProfile::CommonMark0312, MarkdownProfile::Gfm029, MarkdownProfile::RichMarkdown})
    {
        const std::wstring imageSource = L"one <IMG alt='A &amp; B' SRC='pictures/item.png' title='hint' /> end\n";
        const auto imageDocument       = Build(imageSource, profile);
        Check(imageDocument->Map().Display() == L"one [image: A & B] end\n", "HTML images share the atomic Markdown image alternative");
        const auto imageElement = std::ranges::find(imageDocument->Elements(), SemanticRole::Image, &SemanticElement::role);
        std::wstring imageRaw(0u, L' ');
        Check(imageElement != imageDocument->Elements().end() && imageElement->nativeHtml && imageElement->name == L"A & B" &&
                  imageElement->destination == L"pictures/item.png" && imageElement->title == L"hint" &&
                  imageDocument->Syntax()->Slice(imageElement->source, imageRaw) == L"<IMG alt='A &amp; B' SRC='pictures/item.png' title='hint' />",
              "HTML image metadata decodes once and retains the exact whole-tag source owner");
        RichSemanticTests::CheckRanges(
            imageDocument->Map().SourceRanges(imageElement->display), {imageElement->source}, "HTML image alternative maps atomically to its original tag");
        CheckGraph(*imageDocument);
        for (const auto invalidImage : {L"one <img alt='x'> end\n",
                                        L"one <img src='x' src='y'> end\n",
                                        L"one <img src=x> end\n",
                                        L"one <img src='javascript:bad'> end\n",
                                        L"one <img src='x' onerror='bad'> end\n",
                                        L"one </img> end\n"})
            Check(Build(invalidImage, profile)->Map().Display() == invalidImage, "unsupported image attributes or schemes preserve the complete leaf");
    }
    Check(Build(L"<div>text</div>\n")->Map().Display() == L"text\n", "a single div wrapper uses native paragraph content");
    Check(Build(L"one <A HREF='#x' TITLE='hint'>label</A>\n")->Map().Display() == L"one label\n",
          "native HTML tag/attribute names use ASCII case-insensitive matching");
    struct Example
    {
        std::wstring_view source, display;
    };
    constexpr Example examples[] = {{L"one <b>bold &amp; **nested**</b> end\n", L"one bold & nested end\n"},
                                    {L"*a <b>b</b> c*\n", L"a b c\n"},
                                    {L"<p>native <strong>bold</strong><br/>line &fjlig;</p>\r\n", L"native bold\nline fj\n"},
                                    {L"<h2>Title <i>x</i></h2>\n", L"Title x\n"},
                                    {L"<pre>a &amp;\r\n  b</pre>\n", L"a &\n  b\n"},
                                    {L"one <a href='https://example.invalid?q=1&amp;x=2' title='A &quot;B&quot;'>go **now**</a>\n", L"one go now\n"},
                                    {L"a <U>u</U><s>s</s><del>d</del><code>c</code><span>x</span><br>z\n", L"a usdcx\nz\n"},
                                    {L"<b></b>\n", L" \n"},
                                    {L"<p></p>\n", L" \n"},
                                    {L"<script>alert(1)</script>\n", L"<script>alert(1)</script>\n"},
                                    {L"one <b>**x**</i> end\n", L"one <b>**x**</i> end\n"},
                                    {L"one <b>ok</b> <span class='x'>**literal**</span>\n", L"one <b>ok</b> <span class='x'>**literal**</span>\n"},
                                    {L"<div><p>nested block</p></div>\n", L"<div><p>nested block</p></div>\n"},
                                    {L"[MD](local) and <a href='data:text/plain,hi'>bad</a>\n", L"[MD](local) and <a href='data:text/plain,hi'>bad</a>\n"},
                                    {L"<p>**HTML block text**</p>\n", L"**HTML block text**\n"},
                                    {L"<p>a  b\r\n c</p>\n", L"a  b\n c\n"},
                                    {L"<p>&lt;script&gt;x&lt;/script&gt;</p>\n", L"<script>x</script>\n"},
                                    {L"one <a href='#x'>*x</a> ![alt](local)*\n", L"one x [image: alt]\n"},
                                    {L"one <a href='#x'>*x</a> [tail](local)*\n", L"one x tail\n"}};
    for (const auto profile : {MarkdownProfile::CommonMark0312, MarkdownProfile::Gfm029, MarkdownProfile::RichMarkdown})
        for (std::size_t index = 0u; index < std::size(examples); ++index)
        {
            const auto document = Build(examples[index].source, profile);
            if (document->Map().Display() != examples[index].display)
                std::wcerr << L"native HTML example=" << index << L" profile=" << static_cast<unsigned>(profile) << L" expected=" << examples[index].display
                           << L" actual=" << TextCopy(document->Map().Display()) << L'\n';
            Check(document->Syntax()->Source() == examples[index].source && document->Map().Display() == examples[index].display,
                  "native HTML independent literal/value oracle and exact raw source");
            CheckGraph(*document);
        }
    const auto styles  = Build(L"*a <b>b</b> c* <u>d</u> [go](local)\n");
    const auto flagsAt = [&](std::size_t at)
    {
        for (const auto& run : styles->Runs())
            if (run.start <= at && at < run.start + run.length)
                return run.flags;
        return 0u;
    };
    Check(flagsAt(0u) == Italic && flagsAt(2u) == (Italic | Bold) && flagsAt(4u) == Italic && flagsAt(6u) == Underline && flagsAt(8u) == Link,
          "HTML style closure and Markdown style inheritance are independent; links are explicit underlined roles");
    const auto anchor = Build(examples[5u].source);
    const auto link =
        std::find_if(anchor->Elements().begin(), anchor->Elements().end(), [](const auto& element) { return element.role == SemanticRole::Link; });
    Check(link != anchor->Elements().end() && link->name == L"go now" && link->destination == L"https://example.invalid?q=1&x=2" && link->title == L"A \"B\"",
          "HTML anchors retain decoded inert destination/title and resolved label");
    const auto opening = examples[5u].source.find(L"<a"), label = examples[5u].source.find(L"go");
    Check(anchor->Map().DisplayRanges({opening, label}).empty(), "validated HTML tags/attributes have no source selection glyphs");
    const auto entity = Build(L"<p>&fjlig; &#x1f600; &NotEqualTilde;</p>\n");
    RichSemanticTests::CheckRanges(entity->Map().SourceRanges({0u, 2u}), {{3u, 10u}}, "HTML two-scalar entity owns its exact atomic raw token");
    for (const auto unsafe : {L"javascript&#x3a;alert(1)", L"vbscript:x", L"data:x", L"java&#10;script:x", L"file:///x", L"https://a b"})
    {
        const std::wstring source = std::wstring(L"one <b>ok</b> <a href='") + unsafe + L"'>link</a>\n";
        Check(Build(source)->Map().Display() == source, "unsupported/obfuscated HTML destinations reject the whole leaf without partial tag hiding");
    }
    for (const auto invalid : {L"one <b onclick='x'>x</b>\n",
                               L"one <b/>x\n",
                               L"one </br>x\n",
                               L"one <a href='x' href='y'>x</a>\n",
                               L"one <a href=x>x</a>\n",
                               L"one <b>x\n",
                               L"one <a href='x'>[nested](y)</a>\n",
                               L"[<a href='x'>nested</a>](y)\n"})
        Check(Build(invalid)->Map().Display() == invalid, "malformed/active/nested-anchor HTML is literal atomically");
    for (const auto profile : {MarkdownProfile::CommonMark0312, MarkdownProfile::Gfm029, MarkdownProfile::RichMarkdown})
    {
        const auto comments = Build(L"one <!-- <b>inert &amp; comment</b> -->x\n", profile);
        Check(comments->Map().Display() == L"one x\n" && comments->Map().DisplayRanges({4u, comments->Syntax()->Source().find(L"-->") + 3u}).empty(),
              "HTML comment contents are hidden without interpreting nested tags or entities");
        const auto aliases = Build(L"one <kbd>x</kbd> <ins>y</ins>\n", profile);
        Check(aliases->Map().Display() == L"one x y\n", "keyboard and inserted-text aliases render their source text");
        const auto flags = [&](size_t at)
        {
            for (const auto& run : aliases->Runs())
                if (run.start <= at && at < run.start + run.length)
                    return run.flags;
            return 0u;
        };
        Check(flags(4u) == Code && flags(6u) == Underline, "keyboard and inserted aliases retain monospace and underline styles");
        const auto marked = Build(L"one <mark>x <b>y</b></mark> z\n", profile);
        Check(marked->Map().Display() == L"one x y z\n", "marked HTML text retains its exact nested label and source");
        bool plainMarked = false, strongMarked = false, followingPlain = false;
        for (const auto& run : marked->Runs())
        {
            plainMarked    = plainMarked || (run.start <= 4u && 4u < run.start + run.length && run.flags == Marked);
            strongMarked   = strongMarked || (run.start <= 6u && 6u < run.start + run.length && run.flags == (Marked | Bold));
            followingPlain = followingPlain || (run.start <= 8u && 8u < run.start + run.length && run.flags == Regular);
        }
        Check(plainMarked && strongMarked && followingPlain, "marked style combines with nested emphasis and ends at its matching close");
        Check(Build(L"one <mark onclick='x'>bad</mark>\n", profile)->Map().Display() == L"one <mark onclick='x'>bad</mark>\n",
              "marked text never admits active or unknown attributes");
        CheckGraph(*marked);
        CheckGraph(*comments);
        CheckGraph(*aliases);
    }
    std::wstring deep = L"one ";
    for (unsigned i = 0u; i < 33u; ++i)
        deep += L"<b>";
    deep += L"x";
    for (unsigned i = 0u; i < 33u; ++i)
        deep += L"</b>";
    deep += L"\n";
    Check(Build(deep)->Map().Display() == deep, "native HTML nesting admission has a literal fallback");
    deep.erase(4u, 3u);
    deep.erase(deep.size() - 5u, 4u);
    Check(Build(deep)->Map().Display() == L"one x\n", "the exact supported HTML nesting depth is admitted");
    std::wstring many = L"one ";
    for (unsigned i = 0u; i < 4096u; ++i)
        many += L"<br>";
    many += L"\n";
    Check(Build(many)->Map().Display() == std::wstring(L"one ") + std::wstring(4096u, L'\n'), "the exact native HTML tag-count bound is admitted");
    many.insert(many.size() - 1u, L"<br>");
    Check(Build(many)->Map().Display() == many, "native HTML tag overflow retains the whole leaf literally");
    const auto whitespace = Build(L"<p>a  b\r\n c</p>\n");
    RichSemanticTests::CheckRanges(whitespace->Map().SourceRanges({4u, 5u}), {{7u, 9u}}, "native HTML normalized line ending owns its exact raw CRLF");
    const auto empty = Build(L"<p><b></b></p>\n");
    Check(empty->Paragraphs()[0u].emptyInsertion == 6u && empty->Map().DisplayRanges({0u, empty->Map().SourceLength()}).empty(),
          "empty balanced HTML has a real interior source insertion without generated selection glyphs");
}
inline void FootnoteHtmlActionAdmission()
{
    const auto overlapping = Build(L"one <a href='#x'>known[^n]</a>\n\n[^n]: note\n", MarkdownProfile::RichMarkdown);
    Check(overlapping->Map().Display() == L"one <a href='#x'>known[^n]</a>\n1. note\n\u21a91\n",
          "resolved footnote actions inside native HTML anchors retain the entire overlapping leaf literally");
    Check(overlapping->Navigation().size() == 1u &&
              std::ranges::none_of(overlapping->Elements(),
                                   [](const auto& item) { return item.role == SemanticRole::Link || item.role == SemanticRole::FootnoteReference; }),
          "literal overlapping anchors publish no competing forward actions while preserving a source-exact footer backlink");
    const auto styling = Build(L"one <b>known[^n]</b>\n\n[^n]: note\n", MarkdownProfile::RichMarkdown);
    Check(styling->Map().Display() == L"one known\u00b9\n1. note\n\u21a91\n" && styling->Navigation().size() == 2u,
          "noninteractive native HTML styles do not suppress supported footnote links");
    const auto missing = Build(L"one <a href='#x'>missing[^n]</a>\n", MarkdownProfile::RichMarkdown);
    Check(missing->Map().Display() == L"one missing[^n]\n" && missing->Navigation().empty() && missing->Syntax()->Diagnostics().size() == 1u,
          "an unresolved literal footnote marker does not invent a nested HTML action or hide its diagnostic");
}
inline void SchedulingAndAdmission()
{
    const auto oldSyntax = Parse(L"old\n");
    const auto newSyntax = Parse(L"new **value** &amp;\r\n");
    SemanticBuilder builder;
    builder.Begin(oldSyntax);
    const auto old = Complete(builder, *oldSyntax);
    builder.Begin(newSyntax);
    const auto first = builder.Advance(1u);
    Check(first.status == MarkdownPreparationStatus::Pending && first.workUnits == 1u && builder.Published() == old,
          "semantic owner yields without publishing a partial document");
    builder.Begin(newSyntax);
    const auto zeroBudget = builder.Advance(0u);
    Check(zeroBudget.status == MarkdownPreparationStatus::Failed && zeroBudget.result == MarkdownResult::InvalidRange && zeroBudget.workUnits == 0u,
          "zero semantic event budget rejected");
    Check(builder.TryBegin(nullptr) == SourceResult::InvalidSource, "null semantic request rejected");
    Check(builder.HasPendingPreparation() && builder.Published() == old, "rejected arguments preserve pending and published ownership");
    builder.Begin(oldSyntax);
    Check(! builder.HasPendingPreparation() && builder.Published() == old, "returning to a published request cancels superseded preparation");
    builder.Begin(newSyntax);
    builder.Advance(1u);
    builder.Cancel();
    Check(! builder.HasPendingPreparation() && builder.Published() == old, "semantic cancellation retains the previous immutable publication");
    builder.Begin(newSyntax);
    const auto current = Complete(builder, *newSyntax);
    Check(current != old && current->Map().Display() == L"new value &\n" && old->Map().Display() == L"old\n",
          "equal numeric syntax revisions with different source never coalesce");
    builder.Clear();
    Check(! builder.Published() && ! builder.HasPendingPreparation() && current->Syntax()->Source() == newSyntax->Source(),
          "semantic retirement releases ownership without invalidating held documents");
    const auto nul = Parse(std::wstring_view(L"a\0b", 3u));
    builder.Begin(nul);
    const auto countedNul = Complete(builder, *nul);
    Check(countedNul->Syntax()->Source() == std::wstring_view(L"a\0b", 3u) && countedNul->Map().Display() == L"a\ufffdb\n" &&
              countedNul->Map().ToDisplay(1u) == 1u && countedNul->Map().ToSource(1u) == 1u,
          "semantic publication retains source NUL and presents its replacement character at the same coordinate");
    for (const auto& source : {std::wstring(L"`a\0b`", 5u),
                               std::wstring(L"```\na\0b\n```\n", 12u),
                               std::wstring(L"<span>a\0b</span>", 16u),
                               std::wstring(L"[a\0b](https://example.test)", 27u)})
    {
        const auto result     = Build(source);
        const auto sourceNul  = source.find(L'\0');
        const auto displayNul = result->Map().ToDisplay(sourceNul);
        Check(result->Syntax()->Source() == source && displayNul < result->Map().DisplayLength() && result->Map().Display()[displayNul] == L'\ufffd' &&
                  result->Map().Display().find(L'\0') == std::wstring_view::npos && result->Map().ToSource(displayNul) == sourceNul,
              "inline code, fenced code, HTML and link text normalize NUL while retaining its exact source mapping");
    }
    const wchar_t unpaired = static_cast<wchar_t>(0xd800u);
    MarkdownParser invalidParser;
    Check(invalidParser.TryBegin(std::wstring_view(&unpaired, 1u), 1u) == MarkdownResult::InvalidSource,
          "raw Markdown parser rejects an unpaired source surrogate");
    std::wstring many;
    for (std::size_t i = 0u; i <= SemanticDocument::MaximumParagraphs; ++i)
        many.append(L"a\n\n");
    const auto excessive = Parse(many);
    builder.Begin(oldSyntax);
    Complete(builder, *oldSyntax);
    builder.Begin(excessive);
    MarkdownAdvance failed{};
    while (builder.HasPendingPreparation())
        failed = builder.Advance(7u);
    Check(failed.status == MarkdownPreparationStatus::Failed && failed.result == MarkdownResult::CapacityExceeded,
          "semantic geometry leaf admission fails before unbounded SDK work");
    Check(builder.Published()->Syntax() == oldSyntax && ! builder.HasPendingPreparation(), "failed semantic advance preserves publication and retires staging");
    std::wstring table(L"|");
    for (unsigned cell = 0u; cell < 128u; ++cell)
        table.append(L"a|");
    table.append(L"\n|");
    for (unsigned cell = 0u; cell < 128u; ++cell)
        table.append(L"---|");
    table.push_back(L'\n');
    for (unsigned row = 0u; row < 300u; ++row)
        table.append(L"| |\n");
    MarkdownParser oversizedTable;
    oversizedTable.Begin(L"prior publication", 1u, MarkdownProfile::Gfm029);
    while (oversizedTable.HasPendingPreparation())
        oversizedTable.Advance();
    const auto beforeTable = oversizedTable.Published();
    Check(oversizedTable.TryBegin(table, 2u, MarkdownProfile::Gfm029) == MarkdownResult::Success,
          "table source admission accepts bounded source before graph preparation");
    MarkdownAdvance tableResult{};
    while (oversizedTable.HasPendingPreparation())
        tableResult = oversizedTable.Advance();
    Check(tableResult.status == MarkdownPreparationStatus::Failed && tableResult.result == MarkdownResult::CapacityExceeded,
          "sparse table amplification is rejected before allocating an excessive parser graph");
    Check(oversizedTable.Published() == beforeTable && ! oversizedTable.HasPendingPreparation(),
          "table graph capacity refusal preserves the prior parser publication");
    Check(builder.Published()->Syntax() == oldSyntax && ! builder.HasPendingPreparation(), "failed semantic admission preserves its previous request state");
}
inline void LocalizedAccessibilityLabels()
{
    using LabelId             = AccessibilityTextId;
    const std::wstring source = L"Text[^n] $x$.\n\n[^n]: body\n\n```mermaid\nflowchart LR\nA[User Nodes: literal]-->B[Finish]\n```\n";
    const auto original       = Build(source, MarkdownProfile::RichMarkdown);
    std::wstring borrowed(L"Note {0}");
    const std::array entries{AccessibilityTextOverride{LabelId::FootnoteName, borrowed},
                             AccessibilityTextOverride{LabelId::GoToFootnote, L"Aller à la note {0}."},
                             AccessibilityTextOverride{LabelId::ReturnToReference, L"Note {1}, référence {0}"},
                             AccessibilityTextOverride{LabelId::ReturnToReferenceHelp, L"Retour {0}, note {1}."},
                             AccessibilityTextOverride{LabelId::Equation, L"Expression mathématique; source exacte disponible."},
                             AccessibilityTextOverride{LabelId::FlowchartHeader, L"Diagramme, "},
                             AccessibilityTextOverride{LabelId::DirectionLeftRight, L"vers la droite"},
                             AccessibilityTextOverride{LabelId::EnterSource, L"F2 pour modifier la source."},
                             AccessibilityTextOverride{LabelId::DiagramNodes, L". Sommets: "},
                             AccessibilityTextOverride{LabelId::DiagramConnections, L" Liens: "},
                             AccessibilityTextOverride{LabelId::SequenceDiagramHeader, L"Séquence, "},
                             AccessibilityTextOverride{LabelId::SequenceSends, L" envoie "},
                             AccessibilityTextOverride{LabelId::SequenceAsyncSends, L" envoie plus tard "},
                             AccessibilityTextOverride{LabelId::SequenceTo, L" vers "},
                             AccessibilityTextOverride{LabelId::SequenceDottedEnd, L" (pointillé); "},
                             AccessibilityTextOverride{LabelId::StandaloneDiagramNote, L"Remarque: "},
                             AccessibilityTextOverride{LabelId::PieHeader, L"Répartition : "},
                             AccessibilityTextOverride{LabelId::PieSlices, L". Parts : "},
                             AccessibilityTextOverride{LabelId::PieHelp, L"Source de la répartition disponible."},
                             AccessibilityTextOverride{LabelId::EntityRelationshipHeader, L"Relations, "},
                             AccessibilityTextOverride{LabelId::EntityRelationshipHelp, L"Source des relations disponible."},
                             AccessibilityTextOverride{LabelId::IdentifyingRelationship, L"] identifie "},
                             AccessibilityTextOverride{LabelId::NonIdentifyingRelationship, L"] associe "},
                             AccessibilityTextOverride{LabelId::GanttHeader, L"Calendrier : "},
                             AccessibilityTextOverride{LabelId::GanttTasks, L". Tâches : "},
                             AccessibilityTextOverride{LabelId::GanttHelp, L"Source du calendrier disponible."},
                             AccessibilityTextOverride{LabelId::MindmapHeader, L"Carte. Sujets : "},
                             AccessibilityTextOverride{LabelId::MindmapHelp, L"Source de la carte disponible."},
                             AccessibilityTextOverride{LabelId::UnclosedDisplayMath, L"Délimiteur mathématique manquant."},
                             AccessibilityTextOverride{LabelId::UnclosedMathFence, L"Clôture mathématique manquante."}};
    const auto labels          = std::make_shared<const AccessibilityLabels>(entries);
    std::wstring invalidNumber = L"unchanged";
    Check(AccessibilityLabels::TryNumber(labels.get(), LabelId::Equation, 1u, 2u, invalidNumber) == SourceResult::InvalidSource &&
              invalidNumber == L"unchanged",
          "non-numbered labels refuse formatting without changing output");
    borrowed.assign(L"caller storage changed");
    SemanticBuilder builder;
    builder.Begin(original->Syntax());
    const auto previous = Complete(builder, *original->Syntax());
    builder.SetAccessibilityLabels(labels);
    Check(! builder.Published() && ! builder.HasPendingPreparation(), "changed labels withdraw builder staging and publication");
    builder.Begin(original->Syntax());
    const auto localized = Complete(builder, *original->Syntax());
    Check(localized->AccessibilityLabelSet() == labels && localized->Syntax()->Source() == original->Syntax()->Source() &&
              localized->Map().Display() == original->Map().Display() && localized->Elements().size() == original->Elements().size(),
          "localized semantic metadata preserves source, visible text and element structure");
    for (std::size_t index = 0u; index < localized->Elements().size(); ++index)
    {
        const auto& element = localized->Elements()[index];
        Check(element.source == original->Elements()[index].source && element.display == original->Elements()[index].display,
              "localized names never change source or display ownership");
        if (element.role == SemanticRole::FootnoteReference || element.role == SemanticRole::Footnote)
            Check(element.name == L"Note 1", "numbered footnote name uses owned localized configuration");
        if (element.role == SemanticRole::FootnoteBacklink)
            Check(element.name == L"Note 1, référence 1" && element.title == L"Retour 1, note 1.", "two numbered label arguments may reorder");
        if (element.role == SemanticRole::Math)
            Check(element.title == L"Expression mathématique; source exacte disponible.", "math help is localized independently of its exact source name");
        if (element.role == SemanticRole::Diagram)
            Check(element.name.starts_with(L"Diagramme, vers la droite. Sommets: ") && element.name.find(L"User Nodes: literal") != element.name.npos &&
                      element.name.find(L" Liens: ") != element.name.npos,
                  "diagram vocabulary is localized while authored labels remain exact");
    }
    Check(std::ranges::any_of(previous->Elements(), [](const auto& element) { return element.name == L"Footnote 1"; }),
          "a held earlier document retains its original English labels");
    const auto sequence =
        Build(L"```mermaid\nsequenceDiagram\nparticipant A as Authored sends alias\nA->>B: first\nB--)A: second\n```\n", MarkdownProfile::RichMarkdown);
    builder.Begin(sequence->Syntax());
    const auto translatedSequence = Complete(builder, *sequence->Syntax());
    Check(translatedSequence->Map().Display() == sequence->Map().Display() && std::ranges::any_of(translatedSequence->Elements(),
                                                                                                  [](const auto& element)
    {
        return element.role == SemanticRole::Diagram && element.name.starts_with(L"Séquence, ") &&
               element.name.find(L"Authored sends alias") != element.name.npos && element.name.find(L"A envoie first vers B;") != element.name.npos &&
               element.name.find(L"B envoie plus tard second vers A (pointillé);") != element.name.npos;
    }),
          "sequence message vocabulary localizes without rewriting aliases, message text or display");
    const auto notes = Build(L"```mermaid\nclassDiagram\nclass A\nnote \"Authored Note: body\"\n```\n", MarkdownProfile::RichMarkdown);
    builder.Begin(notes->Syntax());
    const auto translatedNotes = Complete(builder, *notes->Syntax());
    Check(std::ranges::any_of(translatedNotes->Elements(),
                              [](const auto& element)
    { return element.role == SemanticRole::Diagram && element.name.find(L"Remarque: Authored Note: body;") != element.name.npos; }),
          "standalone class-note vocabulary localizes while authored note text remains literal");
    struct FamilyLabelCase
    {
        std::wstring_view source, prefix, help, authored;
    };
    for (const auto& fixture : std::array{FamilyLabelCase{L"```mermaid\npie\ntitle Authored title\n\"Authored slice\": 1\n```\n",
                                                          L"Répartition : Authored title. Parts : ",
                                                          L"Source de la répartition disponible.",
                                                          L"Authored slice: 1; "},
                                          FamilyLabelCase{L"```mermaid\nerDiagram\nA ||--o{ B : Authored relation\n```\n",
                                                          L"Relations, ",
                                                          L"Source des relations disponible.",
                                                          L"A [1] identifie Authored relation B [0..*]"},
                                          FamilyLabelCase{L"```mermaid\nerDiagram\nA ||..o{ B : Authored relation\n```\n",
                                                          L"Relations, ",
                                                          L"Source des relations disponible.",
                                                          L"A [1] associe Authored relation B [0..*]"},
                                          FamilyLabelCase{L"```mermaid\ngantt\ntitle Authored title\nAuthored task : 2026-11-01, 2d\n```\n",
                                                          L"Calendrier : Authored title. Tâches : ",
                                                          L"Source du calendrier disponible.",
                                                          L"Authored task: 2026-11-01, 2d; "},
                                          FamilyLabelCase{L"```mermaid\ntimeline\ntitle Survey\nDay : Start : Finish\n```\n",
                                                          L"timeline, vers la droite. Survey. ",
                                                          L"F2 pour modifier la source.",
                                                          L"Day: Start, Finish; "},
                                          FamilyLabelCase{L"```mermaid\nmindmap\nAuthored root\n  Authored child\n```\n",
                                                          L"Carte. Sujets : ",
                                                          L"Source de la carte disponible.",
                                                          L"Authored root; Authored child; "}})
    {
        const auto english = Build(fixture.source, MarkdownProfile::RichMarkdown);
        builder.Begin(english->Syntax());
        const auto translated = Complete(builder, *english->Syntax());
        const auto element    = std::ranges::find(translated->Elements(), SemanticRole::Diagram, &SemanticElement::role);
        Check(element != translated->Elements().end() && translated->Diagnostics().empty() && element->name.starts_with(fixture.prefix) &&
                  element->name.find(fixture.authored) != element->name.npos && element->title == fixture.help &&
                  translated->Map().Display() == english->Map().Display() && translated->Syntax()->Source() == fixture.source,
              "new native diagram families localize generated vocabulary and preserve authored content and geometry input");
    }
    for (const auto& fixture : std::array{FamilyLabelCase{L"$$\nx\n", {}, L"Délimiteur mathématique manquant.", {}},
                                          FamilyLabelCase{L"```math\nx\n", {}, L"Clôture mathématique manquante.", {}},
                                          FamilyLabelCase{L"```math\nx\n```\n", {}, L"Expression mathématique; source exacte disponible.", {}}})
    {
        const auto english = Build(fixture.source, MarkdownProfile::RichMarkdown);
        builder.Begin(english->Syntax());
        const auto translated = Complete(builder, *english->Syntax());
        const auto math       = std::ranges::find(translated->Elements(), SemanticRole::Math, &SemanticElement::role);
        Check(math != translated->Elements().end() && math->title == fixture.help && translated->Syntax()->Source() == fixture.source &&
                  translated->Map().Display() == english->Map().Display(),
              "display and fenced equation help localizes without changing source or fallback display");
    }
    for (const auto pattern : {L"missing", L"{0}{0}", L"{1}", L"{0:02}", L"}{0}"})
    {
        const std::array invalid{AccessibilityTextOverride{LabelId::FootnoteName, pattern}};
        auto retained = labels;
        Check(AccessibilityLabels::TryCreate(invalid, retained) == SourceResult::InvalidSource && retained == labels,
              "invalid numbered label preserves the existing dictionary");
    }
    const std::array duplicate{AccessibilityTextOverride{LabelId::Equation, L"first"}, AccessibilityTextOverride{LabelId::Equation, L"second"}};
    auto retained = labels;
    Check(AccessibilityLabels::TryCreate(duplicate, retained) == SourceResult::InvalidSource && retained == labels, "duplicate label identity is rejected");
    const std::array<AccessibilityTextOverride, static_cast<std::size_t>(LabelId::Count) + 1u> tooMany{};
    Check(AccessibilityLabels::TryCreate(tooMany, retained) == SourceResult::CapacityExceeded && retained == labels,
          "label-count capacity refusal preserves the existing dictionary");
    const std::wstring nul(L"a\0b", 3u);
    const std::array invalidUnicode{AccessibilityTextOverride{LabelId::Equation, nul}};
    Check(AccessibilityLabels::TryCreate(invalidUnicode, retained) == SourceResult::InvalidSource && retained == labels,
          "label transport rejects embedded NUL");
    const std::wstring surrogate(1u, static_cast<wchar_t>(0xd800u));
    const std::array invalidSurrogate{AccessibilityTextOverride{LabelId::Equation, surrogate}};
    Check(AccessibilityLabels::TryCreate(invalidSurrogate, retained) == SourceResult::InvalidSource && retained == labels,
          "label transport rejects malformed UTF-16");
    const std::array invalidId{AccessibilityTextOverride{LabelId::Count, L"invalid"}};
    Check(AccessibilityLabels::TryCreate(invalidId, retained) == SourceResult::InvalidSource && retained == labels,
          "label transport rejects unknown identities");
    const std::array empty{AccessibilityTextOverride{LabelId::Equation, L""}};
    Check(AccessibilityLabels::TryCreate(empty, retained) == SourceResult::InvalidSource && retained == labels,
          "empty override cannot erase required accessibility help");
    const std::wstring maximum(AccessibilityLabels::MaximumTextUnits, L'a');
    const std::array atLimit{AccessibilityTextOverride{LabelId::Equation, maximum}};
    const AccessibilityLabels maximumLabels(atLimit);
    Check(maximumLabels.Get(LabelId::Equation) == maximum, "label admission accepts its exact per-entry bound");
    const std::wstring tooLong(AccessibilityLabels::MaximumTextUnits + 1u, L'a');
    const std::array overLimit{AccessibilityTextOverride{LabelId::Equation, tooLong}};
    Check(AccessibilityLabels::TryCreate(overLimit, retained) == SourceResult::InvalidSource && retained == labels,
          "label transport rejects its first excess code unit");
    Check(AccessibilityLabels::Text(nullptr, LabelId::Equation) == L"Mathematical expression. Exact TeX source is available as document text.",
          "default label lookup remains byte-identical without allocating a dictionary");
    builder.SetAccessibilityLabels(nullptr);
    builder.Begin(original->Syntax());
    const auto restored = Complete(builder, *original->Syntax());
    Check(! restored->AccessibilityLabelSet() && std::ranges::any_of(restored->Elements(), [](const auto& element) { return element.name == L"Footnote 1"; }),
          "null label configuration restores English on the same immutable syntax");
}
} // namespace RichSemanticDocumentTests

namespace RichSemanticDocumentTests
{
inline void SourceFormatOwnership()
{
    const std::wstring source = L"# Head\r\n\r\n**bold &fjlig; \U0001f600** and <i>slant</i> and `code`\n";
    const auto document       = Build(source);
    CheckGraph(*document);
    const auto at = [&](std::size_t offset)
    {
        for (const auto& run : document->SourceRuns())
            if (run.start <= offset && offset < run.start + run.length)
                return run;
        throw std::logic_error("Missing source format owner");
    };
    Check(at(source.find(L"Head")).heading == 1u && at(0u).heading == 0u, "heading syntax stays raw while rendered heading text owns heading style");
    const auto entity = source.find(L"&fjlig;");
    for (auto offset = entity; offset < entity + 7u; ++offset)
        Check(at(offset).flags == Bold, "every raw unit of a multi-scalar entity has the rendered value's style");
    Check(at(source.find(L"**")).flags == Regular && at(source.find(L"slant")).flags == Italic && at(source.find(L"<i>")).flags == Regular &&
              at(source.find(L"code")).flags == Code,
          "hidden delimiters and native HTML retain regular source style; bodies retain actual native style");
    const auto repeated = Build(source);
    Check(document->Identity() != repeated->Identity(), "distinct semantic publications cannot reuse a UIA fragment epoch even for identical source");
}
inline void StructuralStyleValues()
{
    for (const auto profile : {MarkdownProfile::CommonMark0312, MarkdownProfile::Gfm029, MarkdownProfile::RichMarkdown})
        for (const std::wstring_view spelling : {L"word",
                                                 L" a ",
                                                 L"a**b",
                                                 L"a*b",
                                                 L"a~~b",
                                                 L"**a** **b**",
                                                 L"&copy;",
                                                 L"\\*literal\\*",
                                                 L"\U0001f600\u0301",
                                                 L"**# heading**",
                                                 L"**- item**",
                                                 L"**1. item**"})
            for (const auto style : {MarkdownTextStyle::Strong, MarkdownTextStyle::Emphasis, MarkdownTextStyle::Strikethrough, MarkdownTextStyle::Code})
            {
                Document document(spelling);
                document.SetSelection({0u, spelling.size()});
                MarkdownCommandRequest request;
                request.command   = MarkdownCommand::ToggleStyle;
                request.style     = style;
                const auto before = Build(spelling, profile);
                const auto plan   = BuildMarkdownCommand(
                    document.Snapshot(), document.Revision(), RichCommandTests::Parse(document, profile), document.GetSelection(), request);
                if (profile == MarkdownProfile::CommonMark0312 && style == MarkdownTextStyle::Strikethrough)
                {
                    Check(! plan.IsApplicable(), "strike style respects dialect admission");
                    continue;
                }
                Check(plan.IsApplicable() && ApplyMarkdownCommand(document, plan), "semantic style oracle exercises a committed change");
                const auto after = Build(document.Text(), profile);
                Check(before->Map().Display() == after->Map().Display(),
                      "independent semantic lowering preserves Unicode value through literal punctuation, encoded text and block-like prefixes");
                if (spelling == L"word")
                {
                    const auto flags = style == MarkdownTextStyle::Strong          ? Bold
                                       : style == MarkdownTextStyle::Emphasis      ? Italic
                                       : style == MarkdownTextStyle::Strikethrough ? Strike
                                                                                   : Code;
                    Check(std::ranges::any_of(after->Runs(), [&](const auto& run) { return (run.flags & flags) != 0u; }),
                          "new style changes actual semantic flags, not merely source delimiters");
                }
            }
    for (const std::wstring_view spelling : {L"a]b", L"a[b", L"&copy;", L"**label**"})
    {
        Document document(spelling);
        document.SetSelection({spelling.size(), 0u});
        MarkdownCommandRequest request;
        request.command     = MarkdownCommand::SetLink;
        request.destination = L"#target";
        const auto plan = BuildMarkdownCommand(document.Snapshot(), document.Revision(), RichCommandTests::Parse(document), document.GetSelection(), request);
        Check(plan.IsApplicable() && ApplyMarkdownCommand(document, plan), "link source conversion admitted");
        const auto after = Build(document.Text());
        Check(Build(spelling)->Map().Display() == after->Map().Display() &&
                  std::ranges::any_of(after->Elements(),
                                      [](const auto& element) { return element.role == SemanticRole::Link && element.destination == L"#target"; }),
              "literal brackets and encoded labels retain visible Unicode and create an actual inert semantic link");
    }
    Document table(L"a\\|b | next\n- | -\n");
    table.SetSelection({0u, 4u});
    MarkdownCommandRequest request;
    request.command = MarkdownCommand::ToggleStyle;
    request.style   = MarkdownTextStyle::Code;
    const auto plan = BuildMarkdownCommand(table.Snapshot(), table.Revision(), RichCommandTests::Parse(table), table.GetSelection(), request);
    Check(ApplyMarkdownCommand(table, plan) && table.Text() == L"`a\\|b` | next\n- | -\n", "code conversion inside a table retains raw pipe escaping");
    Check(Build(table.Text())->Map().Display() == Build(L"a\\|b | next\n- | -\n")->Map().Display(),
          "code table conversion preserves actual visible cell values");
    table.SetSelection({0u, 6u});
    request.command     = MarkdownCommand::SetLink;
    request.destination = L"/a|b";
    const auto link     = BuildMarkdownCommand(table.Snapshot(), table.Revision(), RichCommandTests::Parse(table), table.GetSelection(), request);
    Check(ApplyMarkdownCommand(table, link) && table.Text() == L"[`a\\|b`](</a&#124;b>) | next\n- | -\n", "link metadata cannot create a table separator");
    Document html(L"<a href='#target'>*word* &copy;</a>");
    html.SetSelection({20u, 20u});
    request.command   = MarkdownCommand::RemoveLink;
    const auto unlink = BuildMarkdownCommand(html.Snapshot(), html.Revision(), RichCommandTests::Parse(html), html.GetSelection(), request);
    Check(ApplyMarkdownCommand(html, unlink) && html.Text() == L"*word* &copy;" &&
              Build(html.Text())->Map().Display() == Build(L"<a href='#target'>*word* &copy;</a>")->Map().Display(),
          "native inline unlink retains its existing Markdown semantics and raw label spelling");
    Document block(L"<a href='#target'>\n*word* &copy;\n</a>\n");
    const auto original = block.Snapshot();
    block.SetSelection({20u, 20u});
    const auto opaque = BuildMarkdownCommand(original, block.Revision(), RichCommandTests::Parse(block), block.GetSelection(), request);
    Check(! opaque.IsApplicable() && ! ApplyMarkdownCommand(block, opaque) && block.Snapshot().IsSameRevision(original),
          "unlink rejects an opening HTML-block anchor rather than reinterpreting a literal body as Markdown");
    for (const std::wstring_view source : {L"<https://example.invalid/a?x&copy;>",
                                           L"https://example.invalid/a?x&copy;",
                                           L"www.example.invalid",
                                           L"person@example.invalid",
                                           L"[https://example.invalid](target)",
                                           L"[**www.example.invalid**](target)"})
    {
        Document value(source);
        value.SetSelection({4u, 4u});
        const auto before = Build(source);
        MarkdownCommandRequest unlinkRequest;
        unlinkRequest.command = MarkdownCommand::RemoveLink;
        const auto remove     = BuildMarkdownCommand(value.Snapshot(), value.Revision(), RichCommandTests::Parse(value), value.GetSelection(), unlinkRequest);
        const auto autolinkSnapshot = value.Snapshot();
        Check(remove.IsApplicable() && ApplyMarkdownCommand(value, remove), "angle, bare, email and URL-label unlink changes actual source ownership");
        const auto after = Build(value.Text());
        Check(before->Map().Display() == after->Map().Display() &&
                  std::ranges::none_of(after->Elements(), [](const auto& node) { return node.role == SemanticRole::Link; }),
              "unlink preserves Unicode value and prevents GFM from automatically recreating the same link");
        Check(value.Undo() && value.Snapshot().IsSameRevision(autolinkSnapshot), "autolink unlink restores original URI spelling in one undo");
        unlinkRequest.command     = MarkdownCommand::SetLink;
        unlinkRequest.destination = L"#target";
        const auto update     = BuildMarkdownCommand(value.Snapshot(), value.Revision(), RichCommandTests::Parse(value), value.GetSelection(), unlinkRequest);
        const bool updated    = ApplyMarkdownCommand(value, update);
        const auto retargeted = Build(value.Text());
        if (! updated || retargeted->Map().Display() != before->Map().Display())
            std::wcerr << L"retarget source=[" << source << L"] result=[" << value.Text() << L"] before=[" << TextCopy(before->Map().Display()) << L"] after=["
                       << TextCopy(retargeted->Map().Display()) << L"]\n";
        Check(
            updated && retargeted->Map().Display() == before->Map().Display() &&
                std::ranges::any_of(retargeted->Elements(), [](const auto& node) { return node.role == SemanticRole::Link && node.destination == L"#target"; }),
            "autolink retargeting preserves literal entity-looking URL labels and changes actual inert metadata");
    }
}
} // namespace RichSemanticDocumentTests
