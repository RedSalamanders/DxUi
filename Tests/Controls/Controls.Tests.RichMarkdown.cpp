#include "Controls.Tests.RichMarkdown.h"
#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls.Tests.MarkdownCorpus.h"
#include "Controls.Tests.MetadataCorpus.h"
#include "Controls/DxUi.MarkdownSyntaxAccess.h"
#pragma warning(push)
#pragma warning(disable : 4464)
#include "../../src/Controls/DxUi.MarkdownMetadata.h"
#pragma warning(pop)
#include "Support.Tests.FlowchartLayout.h"
#include "Support.Tests.Footnotes.h"
#include "Support.Tests.MarkdownBlockStorage.h"
#include "Support.Tests.MarkdownBlocks.h"
#include "Support.Tests.MarkdownCapacity.h"
#include "Support.Tests.MarkdownHtml.h"
#include "Support.Tests.MarkdownInlines.h"
#include "Support.Tests.MarkdownParseReuse.h"
#include "Support.Tests.MarkdownSourceCorrelation.h"
#include <DxUi/MarkdownSyntax.h>
#include <DxUi/RichMarkdown.h>
#include <DxUi/RichMath.h>
#include <algorithm>
#include <array>
#include <iostream>
#include <random>
#include <set>
#include <span>
#include <type_traits>
#include <utility>
namespace
{
using namespace DxUi::RichText;
using MarkdownBlockTests::BlockSignature;
static_assert(! std::is_constructible_v<MarkdownSyntax, std::wstring_view>);
static_assert(! std::is_copy_assignable_v<MarkdownSyntax>);
void CheckInlineForest(const MarkdownSyntax& syntax);
void TestRichMarkdownPrototypeContracts()
{
    Document document(L"# Title\r\nA **bold** and *italic* with "
                      L"`code`.\r\nUnknown $x$ and [^note].");
    const auto original = document.Text();
    const auto revision = document.Revision();
    auto rich           = Project(document.Snapshot(), revision, ViewMode::Rich);
    Require(rich.text == L"Title\nA bold and italic with code.\nUnknown $x$ and [^note].", "defined rich projection");
    Require(document.Text() == original && document.Revision() == revision, "view creation does not edit source");
    Require(rich.runs.front().heading == 1, "heading style");
    const auto bold = rich.text.find(L"bold"), source = original.find(L"bold");
    Require(rich.ToSource(bold) == source, "leading source mapping");
    Require(rich.ToSource(bold + 4, true) == source + 4, "trailing closing-delimiter affinity");
    document.SetSelection({rich.ToSource(bold), rich.ToSource(bold + 4, true)});
    document.ReplaceSelection(L"strong");
    Require(document.Text().find(L"**strong**") != std::wstring::npos, "rich edit retains surrounding delimiter");
    document.Undo();
    Require(document.Text() == original, "rich edit undo preserves exact source");
    auto sourceView = Project(document.Snapshot(), document.Revision(), ViewMode::Source);
    Require(sourceView.text.find(L"**bold**") != std::wstring::npos, "source view keeps delimiters");
    for (std::size_t i = 0; i < rich.sourceToDisplay.size(); ++i)
    {
        Require(rich.sourceToDisplay[i] <= rich.text.size(), "all source offsets mapped");
        if (i)
            Require(rich.sourceToDisplay[i] >= rich.sourceToDisplay[i - 1], "mapping monotonic");
    }
    Document simple(L"hello world");
    simple.SetSelection({0, 5});
    ToggleMarker(simple, L"**");
    Require(simple.Text() == L"**hello** world", "bold transaction");
    Require(simple.GetSelection() == Selection{2, 7}, "format keeps content selected");
    ToggleMarker(simple, L"**");
    Require(simple.Text() == L"hello world", "bold toggle removes delimiters");
    simple.Undo();
    Require(simple.Text() == L"**hello** world", "format undo");
    simple.Redo();
    Require(simple.Text() == L"hello world", "format redo");
    Document nested(L"**a *b* c** and `*literal*` and *unclosed");
    auto projection = Project(nested.Snapshot(), 1, ViewMode::Rich);
    Require(projection.text == L"a b c and *literal* and *unclosed", "nested formats literal code and incomplete input");
    bool combined = false;
    for (const auto& run : projection.runs)
        if ((run.flags & (Bold | Italic)) == (Bold | Italic))
            combined = true;
    Require(combined, "combined style runs");
    Document unicode(L"**\U0001f600\u0301**\r\n");
    auto u = Project(unicode.Snapshot(), 1, ViewMode::Rich);
    Require(u.text == L"\U0001f600\u0301\n", "supplementary and combining projection");
    Require(u.ToSource(3, true) == 5, "UTF-16 source positions");
    Document backwards(L"hello");
    backwards.SetSelection({5, 0});
    ToggleMarker(backwards, L"**");
    Require(backwards.GetSelection() == Selection{7, 2}, "format preserves backwards anchor/caret");
    ToggleMarker(backwards, L"**");
    Require(backwards.Text() == L"hello" && backwards.GetSelection() == Selection{5, 0}, "unformat preserves backwards selection");
    backwards.Undo();
    Require(backwards.GetSelection() == Selection{7, 2}, "undo preserves backwards selection");
    Document headingOnly(L"# ");
    auto emptyHeading = Project(headingOnly.Snapshot(), 1, ViewMode::Rich);
    Require(emptyHeading.text.empty() && emptyHeading.ToSource(0) == 2, "empty heading maps caret after its marker");
    Document empty;
    auto p = Project(empty.Snapshot(), 0, ViewMode::Rich);
    Require(p.ToSource(0) == 0 && p.ToDisplay(0) == 0, "empty source maps");
}
void TestRichMarkdownSnapshotAndValidationContracts()
{
    Document document(L"**old**");
    const auto old      = document.Snapshot();
    const auto revision = document.Revision();
    document.Reset(L"new");
    auto projection = Project(old, revision, ViewMode::Rich);
    Require(projection.text == L"old" && projection.revision == revision && projection.source == L"**old**",
            "worker snapshot/revision is explicit and immutable");
    std::size_t mapped = 42u;
    Require(TryProject(old, revision, static_cast<ViewMode>(99), projection) == SourceResult::InvalidSource && projection.text == L"old",
            "invalid public mode leaves projection intact");
    Require(projection.TryToSource(999, false, mapped) == SourceResult::InvalidRange && projection.TryToDisplay(999, mapped) == SourceResult::InvalidRange &&
                mapped == 42u,
            "mapping bounds rejected");
    const auto before = document.Text();
    bool changed      = true;
    Require(TryToggleMarker(document, L"not-a-supported-marker", changed) == SourceResult::InvalidSource && ! changed,
            "unsupported formatting command rejected");
    Require(document.Text() == before && ! document.CanUndo(), "invalid format command is atomic");
    Document full(std::wstring(Document::MaximumUnits, L'x'));
    full.SetSelection({1u, 2u});
    const auto fullSource    = full.Snapshot();
    const auto fullRevision  = full.Revision();
    const auto fullSelection = full.GetSelection();
    changed                  = true;
    Require(TryToggleMarker(full, L"**", changed) == SourceResult::CapacityExceeded && ! changed && full.Snapshot().IsSameRevision(fullSource) &&
                full.Revision() == fullRevision && full.GetSelection() == fullSelection && ! full.CanUndo(),
            "full source refuses marker insertion without publishing an edit");
}
void TestRichMarkdownV0StylesCommandsAndMalformedMappings()
{
    for (unsigned heading = 1; heading <= 6; ++heading)
    {
        Document document(std::wstring(heading, L'#') + L" Heading");
        const auto projection = Project(document.Snapshot(), document.Revision(), ViewMode::Rich);
        Require(projection.text == L"Heading" && projection.runs.front().heading == heading, "six supported heading levels");
    }
    for (const auto* literal : {L"####### literal", L"#no-space", L"***", L"`unclosed", L"[^note] $x$"})
    {
        Document document(literal);
        Require(Project(document.Snapshot(), document.Revision(), ViewMode::Rich).text == literal, "unsupported/incomplete v0 source retained");
    }
    Document strikes(L"~~gone~~ `**literal**`");
    auto projection = Project(strikes.Snapshot(), strikes.Revision(), ViewMode::Rich);
    Require(projection.text == L"gone **literal**" && projection.runs.front().flags == Strike, "strike and literal code");
    Document newlines(L"a\r\nb\rc\n");
    const auto sourceView = Project(newlines.Snapshot(), newlines.Revision(), ViewMode::Source);
    Require(sourceView.text == L"a\nb\nc\n" && sourceView.source == L"a\r\nb\rc\n", "display newline normalization preserves exact source");
    Require(sourceView.ToSource(2) == 3 && sourceView.ToDisplay(2) == 1, "CRLF source/display affinity");
    for (const auto* marker : {L"*", L"**", L"`", L"~~"})
    {
        Document document(L"\U0001f600word");
        document.SetSelection({2, 6});
        Require(ToggleMarker(document, marker), "supported format marker applied after supplementary scalar");
        Require(ToggleMarker(document, marker) && document.Text() == L"\U0001f600word", "supported format marker removed without scalar split");
    }
    Document empty;
    ToggleMarker(empty, L"**");
    Require(empty.Text() == L"****" && empty.GetSelection() == Selection{2, 2}, "collapsed formatting inserts a typing position");
    auto malformed     = projection;
    std::size_t mapped = 42u;
    malformed.units.clear();
    Require(malformed.TryToSource(1, true, mapped) == SourceResult::InvalidRange, "mapping query rejects missing display units");
    malformed                   = projection;
    malformed.units.front().end = projection.source.size() + 1;
    Require(malformed.TryToSource(1, true, mapped) == SourceResult::InvalidRange, "mapping query rejects invalid source range");
    malformed                         = projection;
    malformed.sourceToDisplay.front() = projection.text.size() + 1;
    Require(malformed.TryToDisplay(0, mapped) == SourceResult::InvalidRange && mapped == 42u, "mapping query rejects invalid display result");
}
std::shared_ptr<const MarkdownSyntax> CompleteMarkdown(MarkdownParser& parser, std::size_t budget = 7u)
{
    const auto previousUnits = parser.Published() ? parser.Published()->Source().size() : 0u;
    std::size_t total        = 0u;
    for (std::size_t turn = 0u; turn < Document::MaximumUnits * 16u + 32u; ++turn)
    {
        const auto advance = parser.Advance(budget);
        Require(advance.workUnits <= budget, "Markdown advance respects the supplied operation budget");
        total += advance.workUnits;
        if (advance.status == MarkdownPreparationStatus::Complete)
        {
            const auto syntax = parser.Published();
            Require(syntax && total <= (syntax->Source().size() + previousUnits) * 16u + 32u,
                    "scanner/index steps resume with bounded work and atomically publish");
            return syntax;
        }
        Require(advance.status == MarkdownPreparationStatus::Pending, "started Markdown parse remains pending until publication");
    }
    throw std::runtime_error("Markdown preparation failed to finish bounded source");
}
void CheckMarkdownPartitions(const MarkdownSyntax& syntax, std::wstring_view original)
{
    Require(syntax.Source() == original, "lossless source keeps every original UTF-16 unit");
    std::size_t end = 0u;
    for (const auto& block : syntax.Blocks())
    {
        Require(block.source.first == end && block.source.last > end && block.source.last <= original.size(), "root blocks partition exact source");
        Require(block.content.first >= block.source.first && block.content.first <= block.content.last && block.content.last <= block.source.last,
                "content is a bounded original source range");
        static_cast<void>(syntax.SliceInBlock(block.info));
        end = block.source.last;
    }
    Require(end == original.size(), "no gaps at block/EOF boundaries");
    end = 0u;
    for (std::size_t index = 0u; index < syntax.Lexemes().size(); ++index)
    {
        const auto& token = syntax.Lexemes()[index];
        Require(token.source.first == end && token.source.last > end && token.source.last <= original.size(), "lexemes independently partition exact source");
        Require(syntax.LexemeSourceAnchor(index, 0u) == token.source.first &&
                    syntax.LexemeSourceAnchor(index, syntax.LexemeValue(index).size(), true) == token.source.last,
                "lexical values have explicit source boundary anchors");
        end = token.source.last;
    }
    Require(end == original.size(), "no lost delimiters, trivia or unknown lexical source");
    const auto& nodes = syntax.Nodes();
    Require(! nodes.empty() && nodes[0].block.kind == MarkdownBlockKind::Document && syntax.DocumentIdentity() != 0u, "syntax has a scoped document root");
    std::set<std::uint64_t> identities;
    std::vector<bool> seen(nodes.size());
    seen[0] = true;
    for (std::size_t parent = 0; parent < nodes.size(); ++parent)
    {
        const auto& node = nodes[parent];
        Require(node.identity && identities.insert(node.identity).second, "node identities are unique in a document revision");
        auto last = node.block.source.first;
        for (auto child = node.firstChild; child != MarkdownNoNode; child = nodes[child].nextSibling)
        {
            Require(child < nodes.size() && ! seen[child], "tree edges are bounded, unique and acyclic");
            seen[child]        = true;
            const auto& nested = nodes[child];
            Require(nested.parent == parent && nested.block.source.first >= last && nested.block.source.last <= node.block.source.last,
                    "siblings remain source-ordered inside their actual parent");
            last = nested.block.source.last;
        }
        for (const auto& line : node.lines)
            Require(line.source.first >= node.block.source.first && line.source.last <= node.block.source.last && line.source.first <= line.source.last,
                    "prefix-stripped lines retain bounded exact source spans");
    }
    Require(std::all_of(seen.begin(), seen.end(), [](bool value) { return value; }), "no retired or unreachable staging nodes are published");
}
void TestLosslessMarkdownIndependentBlockCorpus()
{
    std::size_t checked = 0, failures = 0;
    for (const auto profile : {MarkdownProfile::CommonMark0312, MarkdownProfile::Gfm029})
    {
        const auto expectations = profile == MarkdownProfile::CommonMark0312 ? std::span<const MarkdownCorpus::BlockExample>(MarkdownCorpus::kCommonMarkBlocks)
                                                                             : std::span<const MarkdownCorpus::BlockExample>(MarkdownCorpus::kGfmBlocks);
        const auto inputs       = profile == MarkdownProfile::CommonMark0312 ? std::span<const std::wstring_view>(MarkdownCorpus::kCommonMark)
                                                                             : std::span<const std::wstring_view>(MarkdownCorpus::kGfm);
        for (std::size_t example = 0; example < expectations.size(); ++example)
        {
            const auto& expected = expectations[example];
            if (expected.section != L"Thematic breaks" && expected.section != L"ATX headings" && expected.section != L"Setext headings" &&
                expected.section != L"Indented code blocks" && expected.section != L"Fenced code blocks" && expected.section != L"HTML blocks" &&
                expected.section != L"Link reference definitions" && expected.section != L"Paragraphs" && expected.section != L"Blank lines" &&
                expected.section != L"Block quotes" && expected.section != L"List items" && expected.section != L"Lists")
                continue;
            MarkdownParser parser;
            parser.Begin(inputs[example], example, profile);
            const auto syntax = CompleteMarkdown(parser);
            auto html         = std::wstring(expected.html);
            // Raw HTML is an opaque block, including tags which happen to spell p,
            // li or pre. Remove its exact literal payload before reading the oracle's
            // structural tags. This does not execute/parse HTML as a browser would.
            for (const auto& node : syntax->Nodes())
                if (node.block.kind == MarkdownBlockKind::HtmlBlock)
                {
                    std::wstring raw;
                    for (const auto& line : node.lines)
                    {
                        raw.append(line.leadingSpaces, L' ');
                        raw += syntax->SliceInBlock(line.source);
                    }
                    if (! raw.empty() && raw.back() != L'\n')
                        raw += L'\n';
                    if (const auto found = html.find(raw); found != std::wstring::npos)
                        html.replace(found, raw.size(), L"<htmlblock></htmlblock>");
                }
            std::wstring signature;
            std::vector<std::wstring> tags;
            std::vector<unsigned> expectedStarts, actualStarts;
            std::vector<std::wstring> expectedCode, actualCode;
            for (std::size_t at = 0u; (at = html.find(L"<pre><code", at)) != std::wstring::npos;)
            {
                const auto first = html.find(L'>', at + 5u) + 1u, last = html.find(L"</code></pre>", first);
                Require(last != std::wstring::npos, "pinned code-block HTML oracle is complete");
                auto text = html.substr(first, last - first);
                for (const auto& escape : {std::pair{L"&lt;", L"<"}, std::pair{L"&gt;", L">"}, std::pair{L"&quot;", L"\""}, std::pair{L"&amp;", L"&"}})
                    for (std::size_t pos = 0; (pos = text.find(escape.first, pos)) != std::wstring::npos; pos += std::wstring_view(escape.second).size())
                        text.replace(pos, std::wstring_view(escape.first).size(), escape.second);
                expectedCode.push_back(std::move(text));
                at = last + 12u;
            }
            for (const auto& node : syntax->Nodes())
            {
                if (node.block.kind == MarkdownBlockKind::List && (node.listMarker == L'.' || node.listMarker == L')'))
                    actualStarts.push_back(node.listStart);
                if (node.block.kind != MarkdownBlockKind::FencedCode && node.block.kind != MarkdownBlockKind::IndentedCode)
                    continue;
                std::wstring text;
                for (const auto& line : node.lines)
                {
                    text.append(line.leadingSpaces, L' ');
                    for (auto offset = line.source.first; offset < line.source.last; ++offset)
                    {
                        auto c = syntax->Source()[offset];
                        if (c == L'\r')
                        {
                            if (offset + 1u < line.source.last && syntax->Source()[offset + 1u] == L'\n')
                                ++offset;
                            c = L'\n';
                        }
                        text += c ? c : L'\ufffd';
                    }
                }
                if (! text.empty() && text.back() != L'\n')
                    text += L'\n';
                actualCode.push_back(std::move(text));
            }
            for (std::size_t i = 0; i < html.size(); ++i)
                if (html[i] == L'<')
                {
                    const auto end = html.find(L'>', i);
                    if (end == std::wstring::npos)
                        break;
                    auto tag = html.substr(i + 1u, end - i - 1u);
                    if (tag == L"ol" || tag.starts_with(L"ol "))
                    {
                        const auto start = tag.find(L"start=\"");
                        expectedStarts.push_back(start == std::wstring::npos ? 1u : static_cast<unsigned>(std::stoul(tag.substr(start + 7u))));
                    }
                    const bool close = tag.starts_with(L"/");
                    if (close)
                        tag.erase(0u, 1u);
                    tag = tag.substr(0u, tag.find_first_of(L" /"));
                    if (tag == L"p" || tag == L"ul" || tag == L"ol" || tag == L"li" || tag == L"blockquote" || tag == L"pre" || tag == L"htmlblock" ||
                        (tag.size() == 2u && tag[0] == L'h' && tag[1] >= L'1' && tag[1] <= L'6'))
                    {
                        if (! close)
                        {
                            tags.push_back(tag);
                            signature += L"<" + tag + L">";
                        }
                        else if (! tags.empty() && tags.back() == tag)
                        {
                            tags.pop_back();
                            signature += L"</" + tag + L">";
                        }
                        // Unmatched literal closing HTML is inline source, not an
                        // independent semantic block (CommonMark example 148).
                    }
                    else if (tag == L"hr")
                        signature += L"<hr></hr>";
                    i = end;
                }
            ++checked;
            if (BlockSignature(*syntax) != signature || actualStarts != expectedStarts || actualCode != expectedCode)
            {
                ++failures;
                std::wcerr << L"block profile " << static_cast<int>(profile) << L" example " << expected.number << L": expected " << signature << L" actual "
                           << BlockSignature(*syntax) << L"; starts match=" << (actualStarts == expectedStarts) << L"; code matches="
                           << (actualCode == expectedCode) << L'\n';
            }
        }
    }
    std::cout << "independent block-section structural expectations: " << checked << "; failures: " << failures << '\n';
    Require(checked > 560u && failures == 0u, "every pinned CommonMark/GFM block-section example matches independent structural HTML expectations");
}
void TestLosslessMarkdownIndependentSemanticCorpora()
{
    std::size_t checked = 0, failures = 0;
    for (const auto profile : {MarkdownProfile::CommonMark0312, MarkdownProfile::Gfm029})
    {
        const auto expectations = profile == MarkdownProfile::CommonMark0312 ? std::span<const MarkdownCorpus::BlockExample>(MarkdownCorpus::kCommonMarkBlocks)
                                                                             : std::span<const MarkdownCorpus::BlockExample>(MarkdownCorpus::kGfmBlocks);
        const auto inputs       = profile == MarkdownProfile::CommonMark0312 ? std::span<const std::wstring_view>(MarkdownCorpus::kCommonMark)
                                                                             : std::span<const std::wstring_view>(MarkdownCorpus::kGfm);
        for (std::size_t i = 0; i < inputs.size(); ++i)
        {
            MarkdownParser parser;
            auto extensions     = MarkdownExtensions::None;
            const auto declared = expectations[i].extensions;
            if (declared.find(L"table") != std::wstring_view::npos)
                extensions = extensions | MarkdownExtensions::Tables;
            if (declared.find(L"strikethrough") != std::wstring_view::npos)
                extensions = extensions | MarkdownExtensions::Strikethrough;
            if (declared.find(L"autolink") != std::wstring_view::npos)
                extensions = extensions | MarkdownExtensions::Autolinks;
            if (declared.find(L"tagfilter") != std::wstring_view::npos)
                extensions = extensions | MarkdownExtensions::TagFilter;
            // The original harness skips two 'disabled' task examples. Retain
            // and execute both here with task recognition and the printed HTML.
            if (declared.find(L"disabled") != std::wstring_view::npos)
                extensions = extensions | MarkdownExtensions::TaskLists;
            parser.Begin(inputs[i], 1u, profile, extensions);
            while (parser.HasPendingPreparation())
                parser.Advance(31u);
            const auto syntax = parser.Published();
            CheckInlineForest(*syntax);
            const auto actual = MarkdownHtmlTests::Html(*syntax);
            if (actual != expectations[i].html)
            {
                ++failures;
                std::wcerr << L"SEMANTIC " << (profile == MarkdownProfile::CommonMark0312 ? L"CM " : L"GFM ") << expectations[i].number << L" ["
                           << expectations[i].section << L"]\nINPUT:\n"
                           << inputs[i] << L"EXPECTED:\n"
                           << expectations[i].html << L"ACTUAL:\n"
                           << actual << L"\n";
            }
            ++checked;
        }
    }
    std::cout << "Independent original semantic expectations: " << checked << "; failures: " << failures << '\n';
    Require(checked == 1324u && failures == 0u, "all original pinned CommonMark and strict GFM semantic expectations");
}
void CheckInlineForest(const MarkdownSyntax& syntax)
{
    const auto& inlines = syntax.Inlines();
    std::vector<bool> seen(inlines.size());
    struct Visit
    {
        std::size_t index;
        MarkdownRange parent;
    };
    std::vector<Visit> pending;
    for (const auto& block : syntax.Nodes())
        if (block.firstInline != MarkdownNoNode)
            pending.push_back({block.firstInline, block.block.source});
    while (! pending.empty())
    {
        const auto visit = pending.back();
        pending.pop_back();
        Require(visit.index < inlines.size() && ! seen[visit.index], "published inline edges are bounded, unique and acyclic");
        seen[visit.index] = true;
        const auto& node  = inlines[visit.index];
        Require(node.source.first >= visit.parent.first && node.source.first <= node.source.last && node.source.last <= visit.parent.last,
                "inline values retain bounded raw source enclosures");
        if (node.firstChild != MarkdownNoNode)
            pending.push_back({node.firstChild, node.source});
        if (node.nextSibling != MarkdownNoNode)
            pending.push_back({node.nextSibling, {node.source.last, visit.parent.last}});
        std::size_t previous = 0u;
        for (const auto offset : node.filteredHtmlOpeners)
        {
            Require(node.kind == MarkdownInlineKind::Html && HasMarkdownExtension(syntax.Extensions(), MarkdownExtensions::TagFilter) && offset >= previous &&
                        offset < node.value.size() && node.value[offset] == L'<',
                    "tagfilter metadata points only to ordered opaque HTML openers");
            previous = offset + 1u;
        }
    }
    Require(std::all_of(seen.begin(), seen.end(), [](bool value) { return value; }), "no retired delimiter or bracket shells are published");
}
void TestLosslessMarkdownInlineScenariosAndExtensionIdentity()
{
    std::cout << "Directed inline scenarios: " << std::size(MarkdownInlineTests::scenarios) << "; profiles: 3\n";
    MarkdownParser parser;
    for (const auto profile : {MarkdownProfile::Gfm029, MarkdownProfile::RichMarkdown})
    {
        const std::wstring_view table = L"| a\\|b | `\\|` |\n| --- | --- |\n";
        parser.Begin(table, 1u, profile);
        const auto syntax = CompleteMarkdown(parser, 1u);
        const auto text =
            std::ranges::find_if(syntax->Inlines(), [](const auto& node) { return node.kind == MarkdownInlineKind::Text && node.value == L"a|b"; });
        const auto code = std::ranges::find_if(syntax->Inlines(), [](const auto& node) { return node.kind == MarkdownInlineKind::Code && node.value == L"|"; });
        Require(text != syntax->Inlines().end() && text->source.first == 2u && text->source.last == 6u,
                "escaped table pipe includes its backslash in the contiguous text source");
        Require(code != syntax->Inlines().end() && code->source.first == 9u && code->source.last == 13u,
                "escaped table pipe inside code retains the complete code source");
    }
    const wchar_t nulLabel[] = L"[a\0b]: /url\n[a\0b]\n";
    for (const auto profile : {MarkdownProfile::CommonMark0312, MarkdownProfile::Gfm029, MarkdownProfile::RichMarkdown})
    {
        const std::wstring_view source(nulLabel, std::size(nulLabel) - 1u);
        parser.Begin(source, 1u, profile);
        const auto syntax = CompleteMarkdown(parser, 1u);
        CheckMarkdownPartitions(*syntax, source);
        Require(MarkdownHtmlTests::Html(*syntax) == L"<p><a href=\"/url\">a\ufffdb</a></p>\n",
                "raw NUL is replaced consistently in reference definitions and inline label lookup");
    }
    for (const auto profile : {MarkdownProfile::CommonMark0312, MarkdownProfile::Gfm029, MarkdownProfile::RichMarkdown})
        for (const auto& scenario : MarkdownInlineTests::scenarios)
        {
            parser.Begin(scenario.source, 1u, profile);
            const auto syntax = CompleteMarkdown(parser, 1u);
            CheckMarkdownPartitions(*syntax, scenario.source);
            CheckInlineForest(*syntax);
            const auto actual = MarkdownHtmlTests::Html(*syntax);
            if (actual != MarkdownInlineTests::Expected(scenario, profile))
                std::wcerr << L"SCENARIO " << scenario.name << L" ACTUAL " << actual;
            Require(actual == MarkdownInlineTests::Expected(scenario, profile),
                    "resolved inline and extension scenario matches literal independent expectation");
        }
    for (const auto profile : {MarkdownProfile::Gfm029, MarkdownProfile::RichMarkdown})
    {
        parser.Begin(MarkdownInlineTests::paddedTable, 2u, profile);
        const auto before = CompleteMarkdown(parser, 1u);
        const auto cells  = MarkdownInlineTests::TableCellIdentities(*before);
        Require(cells.size() == 6u, "three-column table pads two missing body cells");
        for (unsigned revision = 3u; revision <= 4u; ++revision)
        {
            parser.Begin(MarkdownInlineTests::paddedTable, revision, profile);
            const auto after = CompleteMarkdown(parser, 1u);
            CheckMarkdownPartitions(*after, MarkdownInlineTests::paddedTable);
            Require(MarkdownInlineTests::UniqueNodeIdentities(*after) && MarkdownInlineTests::TableCellIdentities(*after) == cells,
                    "same-range generated cells retain distinct stable identities across repeated revisions");
        }
        parser.Begin(std::wstring(MarkdownInlineTests::paddedTable) + L"outside\n", 5u, profile);
        const auto edited = CompleteMarkdown(parser, 1u);
        Require(MarkdownInlineTests::UniqueNodeIdentities(*edited) && MarkdownInlineTests::TableCellIdentities(*edited) == cells,
                "an unrelated paragraph edit preserves every source-backed and padded cell identity");
    }
    parser.Begin(L"~~x~~", 7u, MarkdownProfile::Gfm029);
    const auto all = CompleteMarkdown(parser);
    parser.Begin(L"~~x~~", 7u, MarkdownProfile::Gfm029, MarkdownExtensions::None);
    const auto disabled = CompleteMarkdown(parser);
    Require(all != disabled && all->Extensions() == MarkdownExtensions::All && disabled->Extensions() == MarkdownExtensions::None &&
                MarkdownHtmlTests::Html(*disabled) == L"<p>~~x~~</p>\n",
            "extension options participate in same-revision request identity");
    parser.Begin(L"pending", 8u, MarkdownProfile::Gfm029);
    Require(parser.TryBegin(L"bad", 8u, MarkdownProfile::Gfm029, static_cast<MarkdownExtensions>(64u)) == MarkdownResult::InvalidProfile,
            "unknown extension bits rejected");
    Require(parser.TryBegin(L"bad", 8u, MarkdownProfile::CommonMark0312, MarkdownExtensions::All) == MarkdownResult::InvalidProfile,
            "CommonMark cannot silently enable GFM extensions");
    Require(CompleteMarkdown(parser)->Source() == L"pending", "invalid extension admission retains the preceding pending request");
    const std::wstring flat(Document::MaximumUnits, L'x');
    parser.Begin(flat, 9u);
    const auto large = CompleteMarkdown(parser);
    Require(large->Inlines().size() == 1u && large->Inlines()[0u].value == flat, "ordinary literal text coalesces without per-character retained strings");
    const std::wstring nested = std::wstring(4096u, L'*') + L'x' + std::wstring(4096u, L'*');
    parser.Begin(nested, 10u);
    const auto deep = CompleteMarkdown(parser, 1u);
    CheckInlineForest(*deep);
    Require(deep->Inlines().size() == 2049u, "deep emphasis has a dense iterative forest without retired delimiter nodes");
    const auto held = parser.Published();
    std::wstring cancelSource;
    for (unsigned i = 0; i < 1024u; ++i)
        cancelSource += L"**a** ";
    parser.Begin(cancelSource, 11u, MarkdownProfile::Gfm029);
    parser.Advance(cancelSource.size() * 2u + 16u);
    Require(parser.HasPendingPreparation() && parser.Published() == held, "inline staging never publishes partial forests");
    parser.Cancel();
    Require(parser.Published() == held && ! parser.HasPendingPreparation(), "inline cancellation retains the immutable previous publication");
    parser.Begin(cancelSource, 12u, MarkdownProfile::Gfm029);
    CheckInlineForest(*CompleteMarkdown(parser, 13u));
}
void TestLosslessMarkdownBlockScenariosAndNodeIdentity()
{
    {
        constexpr std::wstring_view source = L"> [a]: /u\n> text\n";
        MarkdownParser reference;
        reference.Begin(source, 1u);
        const auto syntax = CompleteMarkdown(reference, 1u);
        CheckMarkdownPartitions(*syntax, source);
        MarkdownBlockTests::CheckReferencePrefix(*syntax, Require);
    }
    {
        constexpr std::wstring_view source = L"> [a]: /u\r\n> [b]: /v\r\n> text\r\n";
        MarkdownParser reference;
        reference.Begin(source, 1u);
        const auto syntax = CompleteMarkdown(reference, 1u);
        CheckMarkdownPartitions(*syntax, source);
        MarkdownBlockTests::CheckReferencePrefixesCrLf(*syntax, Require);
    }
    for (const auto profile : {MarkdownProfile::Gfm029, MarkdownProfile::RichMarkdown})
        for (const auto& scenario : MarkdownBlockTests::splitTables)
        {
            MarkdownParser split;
            split.Begin(scenario.source, 1u, profile);
            const auto syntax = CompleteMarkdown(split, 1u);
            CheckMarkdownPartitions(*syntax, scenario.source);
            MarkdownBlockTests::CheckSplitTable(*syntax, scenario, Require);
        }
    for (const auto profile : {MarkdownProfile::Gfm029, MarkdownProfile::CommonMark0312, MarkdownProfile::RichMarkdown})
    {
        MarkdownParser lazyHtml;
        lazyHtml.Begin(L"> a\n<custom>", 1u, profile);
        MarkdownBlockTests::CheckLazyHtmlProfile(*CompleteMarkdown(lazyHtml, 1u), Require);
    }
    for (const auto profile : {MarkdownProfile::Gfm029, MarkdownProfile::CommonMark0312, MarkdownProfile::RichMarkdown})
        for (const bool uppercase : {false, true})
        {
            MarkdownParser declaration;
            declaration.Begin(uppercase ? L"<!DOCTYPE html>\nfoo" : L"<!doctype html>\nfoo", 1u, profile);
            MarkdownBlockTests::CheckDeclarationProfile(*CompleteMarkdown(declaration, 1u), uppercase, Require);
        }
    for (const auto& scenario : MarkdownBlockTests::scenarios)
    {
        MarkdownParser parser;
        parser.Begin(scenario.source, 1u);
        const auto syntax = CompleteMarkdown(parser, 1u);
        CheckMarkdownPartitions(*syntax, scenario.source);
        if (BlockSignature(*syntax) != scenario.signature)
            std::wcerr << scenario.name << L": " << BlockSignature(*syntax) << L'\n';
        Require(BlockSignature(*syntax) == scenario.signature, "independent named block behavior");
    }
    MarkdownParser parser;
    const std::wstring source = L"# head\n\n> alpha\n> beta\n\n- one\n- two\n\ntail\n";
    parser.Begin(source, 1u);
    const auto old      = CompleteMarkdown(parser);
    const auto document = old->DocumentIdentity();
    auto edited         = source;
    edited.insert(edited.find(L"alpha"), L"Unicode \U0001f600 ");
    parser.Begin(edited, 2u);
    parser.Advance(1u);
    parser.Cancel();
    Require(parser.Published() == old, "cancelled structural edit cannot mutate stable identities");
    parser.Begin(edited, 2u);
    const auto current = CompleteMarkdown(parser, 1u);
    CheckMarkdownPartitions(*current, edited);
    Require(current->DocumentIdentity() == document && current->Nodes().size() == old->Nodes().size(), "ordinary edits retain document identity");
    for (std::size_t i = 0; i < old->Nodes().size(); ++i)
        Require(current->Nodes()[i].identity == old->Nodes()[i].identity, "mapped unchanged and enclosing nodes retain identity across an edit");
    edited.replace(0u, 1u, L"---\n");
    parser.Begin(edited, 3u);
    const auto structural = CompleteMarkdown(parser);
    CheckMarkdownPartitions(*structural, edited);
    Require(structural->Nodes()[0].identity == old->Nodes()[0].identity, "document node survives structural grammar changes");
    Require(structural->Nodes()[structural->Nodes()[0].firstChild].identity != old->Nodes()[old->Nodes()[0].firstChild].identity,
            "a changed block kind cannot inherit another node's identity");
    Require(old->Source() == source, "held old source/tree remains immutable");
    MarkdownParser other;
    other.Begin(source, 1u);
    Require(CompleteMarkdown(other)->DocumentIdentity() != document, "parsers do not share document identity");
    parser.Clear();
    parser.Begin(source, 1u);
    Require(CompleteMarkdown(parser)->DocumentIdentity() != document, "Clear starts a fresh identity namespace");
    Document duplicates(L"same\n\nsame\n\nsame\n");
    MarkdownParser tracked;
    tracked.Begin(duplicates.Snapshot(), duplicates.Revision());
    const auto before = CompleteMarkdown(tracked);
    const auto first  = before->Nodes()[0].firstChild;
    const auto second = before->Nodes()[first].nextSibling;
    duplicates.SetSelection({0u, 6u});
    duplicates.ReplaceSelection(L"");
    tracked.Begin(duplicates.Snapshot(), duplicates.Revision());
    const auto after = CompleteMarkdown(tracked);
    Require(after->Nodes()[after->Nodes()[0].firstChild].identity == before->Nodes()[second].identity,
            "tracked deletion of the first duplicate preserves the second duplicate's identity");
    MarkdownParser nested;
    nested.Begin(L"> > alpha\n", 1u);
    const auto nestedOld = CompleteMarkdown(nested);
    nested.Begin(L"> > alpha more\n", 2u);
    const auto nestedNew = CompleteMarkdown(nested);
    for (std::size_t i = 0; i < nestedOld->Nodes().size(); ++i)
        Require(nestedNew->Nodes()[i].identity == nestedOld->Nodes()[i].identity, "identical nested quote ranges reconcile using their parent identity");
    MarkdownParser moved(std::move(tracked));
    tracked.Begin(L"reused moved-from parser", 1u);
    Require(CompleteMarkdown(tracked)->DocumentIdentity() != moved.Published()->DocumentIdentity(), "moved-from reuse cannot alias a live identity namespace");
}
void TestLosslessMarkdownOriginalCorporaPreservation()
{
    std::size_t examples = 0u;
    for (const auto profile : {MarkdownProfile::CommonMark0312, MarkdownProfile::Gfm029})
    {
        const auto cases = profile == MarkdownProfile::CommonMark0312 ? std::span<const std::wstring_view>(MarkdownCorpus::kCommonMark)
                                                                      : std::span<const std::wstring_view>(MarkdownCorpus::kGfm);
        for (const auto input : cases)
        {
            MarkdownParser parser;
            parser.Begin(input, examples, profile);
            const auto syntax = CompleteMarkdown(parser, 13u);
            CheckMarkdownPartitions(*syntax, input);
            Require(syntax->Profile() == profile && syntax->Revision() == examples, "corpora remain separate keyed grammar targets");
            ++examples;
        }
    }
    Require(examples == 1324u, "all 652 CommonMark and 672 GFM original examples retained without exclusions");
}
void TestLosslessMarkdownContentSpansAndDependencies()
{
    MarkdownParser parser;
    parser.Begin(L">\t\tcode\r\n", 1u);
    auto syntax      = CompleteMarkdown(parser, 1u);
    const auto& code = syntax->Nodes()[2u];
    Require(code.block.kind == MarkdownBlockKind::IndentedCode && code.lines.size() == 1u && code.lines[0].leadingSpaces == 2u &&
                syntax->SliceInBlock(code.lines[0].source) == L"code\r\n",
            "a partially consumed tab retains exact raw spelling and its remaining code columns");
    parser.Begin(L"> [a\n> b]:\n>  <dest>\n>  'title'\n> rest\n", 2u);
    syntax                = CompleteMarkdown(parser, 1u);
    const auto& quote     = syntax->Nodes()[syntax->Nodes()[0u].firstChild];
    const auto& reference = syntax->Nodes()[quote.firstChild];
    Require(reference.block.kind == MarkdownBlockKind::ReferenceDefinition && syntax->SliceInBlock(reference.destination) == L"dest" &&
                syntax->SliceInBlock(reference.title) == L"title" && reference.lines.size() == 4u,
            "multiline container reference retains destination/title and prefix-stripped source fragments");
    Require(syntax->Nodes()[reference.nextSibling].block.kind == MarkdownBlockKind::Paragraph,
            "definition prefix leaves its residual paragraph in source order");
    const std::wstring fenced = L"```\n# inside\n```\n# after\n";
    parser.Begin(fenced, 3u);
    const auto old = CompleteMarkdown(parser);
    auto changed   = fenced;
    changed.erase(changed.find(L"```", 3u), 3u);
    parser.Begin(changed, 4u);
    syntax = CompleteMarkdown(parser, 1u);
    Require(syntax->Blocks().size() == 1u && syntax->Blocks()[0u].kind == MarkdownBlockKind::FencedCode && ! syntax->Blocks()[0u].closed &&
                old->Blocks().size() == 2u,
            "removing a fence closer reparses dependent suffixes rather than reusing a stale heading");
    CheckMarkdownPartitions(*syntax, changed);
    for (const auto profile : {MarkdownProfile::CommonMark0312, MarkdownProfile::Gfm029})
    {
        parser.Begin(L"<textarea>\n\n# text\n</textarea>\n", 5u, profile);
        syntax = CompleteMarkdown(parser);
        Require(syntax->Nodes()[syntax->Nodes()[0u].firstChild].htmlType == (profile == MarkdownProfile::CommonMark0312 ? 1u : 7u),
                "version-specific raw-text HTML boundaries stay distinct");
    }
    for (const auto count : {997u, 998u})
    {
        parser.Begin(L"[" + std::wstring(count, L'a') + L"\\]]: /url\n", 7u);
        syntax = CompleteMarkdown(parser);
        Require((syntax->Nodes()[syntax->Nodes()[0u].firstChild].block.kind == MarkdownBlockKind::ReferenceDefinition) == (count == 997u),
                "escaped label punctuation counts both source characters against the 999-character limit");
    }
    parser.Begin(L"[\u00a0]: /url\n", 8u);
    syntax = CompleteMarkdown(parser);
    Require(syntax->Nodes()[syntax->Nodes()[0u].firstChild].block.kind == MarkdownBlockKind::ReferenceDefinition,
            "non-ASCII space is not an empty ASCII-whitespace link label");
}
void TestLosslessMarkdownNestedPrefixWorkIsBounded()
{
    for (const auto depth : {128u, 512u, 4096u})
    {
        std::wstring source;
        for (unsigned level = 0u; level < depth; ++level)
            source += L"- ";
        source += L"alpha\n";
        source.append(depth * 2u, L' ');
        source += L"beta\n";
        MarkdownParser parser;
        parser.Begin(source, depth);
        const auto syntax = CompleteMarkdown(parser, 17u);
        CheckMarkdownPartitions(*syntax, source);
        Require(syntax->Nodes().size() == depth * 2u + 2u, "deep lists retain every container and the continued paragraph");
        const auto work = syntax->BlockStatistics();
        Require(work.prefixInspectionUnits <= source.size() * 40u && work.containerFinalizations <= syntax->Nodes().size(),
                "indentation and thematic-prefix lookahead do not multiply nesting depth by suffix length");
    }
    std::wstring lazy(2048u, L'>');
    lazy += L"alpha\n";
    for (unsigned line = 0u; line < 512u; ++line)
        lazy += L"beta\n";
    MarkdownParser parser;
    parser.Begin(lazy, 1u);
    const auto syntax = CompleteMarkdown(parser, 17u);
    CheckMarkdownPartitions(*syntax, lazy);
    Require(syntax->Nodes().size() == 2050u && syntax->BlockStatistics().containerFinalizations == 2049u,
            "lazy continuation finalizes each ancestor once rather than extending every ancestor on every line");
    Require(syntax->BlockStatistics().prefixInspectionUnits <= lazy.size() * 40u, "lazy nested paragraphs retain bounded prefix inspection work");
}
void TestLosslessMarkdownIdentityAtUnicodeParagraphEdges()
{
    for (const auto& edge : MarkdownBlockTests::identityEdges)
        for (const bool snapshots : {false, true})
        {
            Document document(std::wstring(edge.source));
            MarkdownParser parser;
            const auto begin = [&]
            {
                if (snapshots)
                    parser.Begin(document.Snapshot(), document.Revision());
                else
                    parser.Begin(document.Text(), document.Revision());
            };
            begin();
            const auto old = CompleteMarkdown(parser);
            document.SetSelection(edge.selection);
            document.ReplaceSelection(L"");
            begin();
            const auto current = CompleteMarkdown(parser, 1u);
            CheckMarkdownPartitions(*current, document.Text());
            Require(current->Nodes()[current->Nodes()[0u].firstChild].identity == old->Nodes()[old->Nodes()[0u].firstChild].identity,
                    "deleting first/last ASCII or supplementary scalar preserves the compatible paragraph identity");
        }
}
void TestLosslessMarkdownHtmlRawNameAndVersionBoundaries()
{
    MarkdownParser parser;
    for (const auto profile : {MarkdownProfile::CommonMark0312, MarkdownProfile::Gfm029, MarkdownProfile::RichMarkdown})
    {
        for (const auto raw : {L"pre", L"SCRIPT", L"style"})
        {
            const auto input = L"<" + std::wstring(raw) + L"/>\n# heading\n";
            parser.Begin(input, 1u, profile);
            const auto syntax = CompleteMarkdown(parser);
            Require(BlockSignature(*syntax) == L"<p></p><h1></h1>", "type seven excludes raw opening names which failed the type-one boundary");
            CheckMarkdownPartitions(*syntax, input);
        }
        parser.Begin(L"<textarea/>\n# heading\n", 2u, profile);
        auto syntax = CompleteMarkdown(parser);
        Require(BlockSignature(*syntax) == (profile == MarkdownProfile::Gfm029 ? L"<htmlblock></htmlblock>" : L"<p></p><h1></h1>"),
                "textarea opening-name exclusion follows the pinned dialect");
        parser.Begin(L"alpha\n<search>\ntext\n", 3u, profile);
        syntax = CompleteMarkdown(parser);
        Require(BlockSignature(*syntax) == (profile == MarkdownProfile::Gfm029 ? L"<p></p>" : L"<p></p><htmlblock></htmlblock>"),
                "search block-tag interruption belongs to CommonMark 0.31.2 rather than strict GFM 0.29");
    }
}
void TestLosslessMarkdownRootLeafBlocks()
{
    for (const auto profile : {MarkdownProfile::CommonMark0312, MarkdownProfile::Gfm029, MarkdownProfile::RichMarkdown})
    {
        MarkdownParser parser;
        const std::wstring source = L"  ## H\u00e9ading ### \r\n\t \rparagraph\rcontinuation\n---\n\n* * *\r\n";
        parser.Begin(source, 1u, profile);
        const auto syntax = CompleteMarkdown(parser, 1u);
        CheckMarkdownPartitions(*syntax, source);
        const auto& blocks = syntax->Blocks();
        Require(blocks.size() == 5u && blocks[0].kind == MarkdownBlockKind::AtxHeading && blocks[0].heading == 2u &&
                    syntax->SliceInBlock(blocks[0].content) == L"H\u00e9ading",
                "ATX indentation, closing hashes and source trivia are distinct");
        Require(blocks[1].kind == MarkdownBlockKind::BlankLine && blocks[2].kind == MarkdownBlockKind::SetextHeading && blocks[2].heading == 2u &&
                    syntax->SliceInBlock(blocks[2].content) == L"paragraph\rcontinuation",
                "setext underline takes precedence over a thematic break after a multiline paragraph");
        Require(blocks[4].kind == MarkdownBlockKind::ThematicBreak, "spaced same-character thematic marker recognized");
        for (const auto input : {L"#", L"# ", L"# ###", L"###### six", L"   # one\t", L"# content ## more"})
        {
            parser.Begin(input, 2u, profile);
            const auto heading = CompleteMarkdown(parser);
            Require(heading->Blocks()[0].kind == MarkdownBlockKind::AtxHeading, "empty, six-level and trailing-content headings recognized");
        }
        for (const auto input : {L"####### literal", L"#no-space", L"\\# escaped", L"&#35; not heading", L"&#10;&#10;still one block"})
        {
            parser.Begin(input, 2u, profile);
            Require(CompleteMarkdown(parser)->Blocks()[0].kind == MarkdownBlockKind::Paragraph, "invalid root marker remains exact paragraph source");
        }
        parser.Begin(L"# abc ## def", 2u, profile);
        const auto heading = CompleteMarkdown(parser);
        Require(heading->SliceInBlock(heading->Blocks()[0].content) == L"abc ## def", "interior hash run never truncates later content");
    }
}
void TestLosslessMarkdownFencedCodeBoundaries()
{
    MarkdownParser parser;
    const std::wstring source = L"   ```` c++\t\r\n# literal &amp;\r\n```\n~~~~\r\n  ````` \t\nnext";
    parser.Begin(source, 7u);
    const auto syntax = CompleteMarkdown(parser, 1u);
    CheckMarkdownPartitions(*syntax, source);
    const auto& code = syntax->Blocks()[0];
    Require(syntax->Blocks().size() == 2u && code.kind == MarkdownBlockKind::FencedCode && code.closed && code.fenceIndent == 3u && code.fenceLength == 4u &&
                code.fenceMarker == L'`' && syntax->SliceInBlock(code.info) == L"c++",
            "fence identity, info trivia and longer whitespace-only closing run retained");
    Require(syntax->SliceInBlock(code.content) == L"# literal &amp;\r\n```\n~~~~\r\n", "shorter or opposite fence cannot close code or start a heading");
    for (const auto input : {L"~~~lang`\nbody", L"```\n", L"```\n# still code\n``` trailing\n"})
    {
        parser.Begin(input, 7u);
        const auto unclosed = CompleteMarkdown(parser);
        CheckMarkdownPartitions(*unclosed, input);
        Require(unclosed->Blocks().size() == 1u && unclosed->Blocks()[0].kind == MarkdownBlockKind::FencedCode && ! unclosed->Blocks()[0].closed,
                "unfinished code retains source through EOF without inventing a closing delimiter");
    }
    parser.Begin(L"``` invalid`info", 7u);
    Require(CompleteMarkdown(parser)->Blocks()[0].kind == MarkdownBlockKind::Paragraph, "backtick in backtick-fence info prevents opening");
}
void TestLosslessMarkdownLexicalValuesAndAffinity()
{
    MarkdownParser parser;
    for (const auto& entity : MarkdownCorpus::kEntities)
    {
        parser.Begin(entity.source, 0u);
        const auto syntax = CompleteMarkdown(parser, 1u);
        Require(syntax->Lexemes().size() == 1u && syntax->Lexemes()[0].kind == MarkdownLexemeKind::CharacterReference &&
                    syntax->LexemeValue(0u) == entity.expected,
                "every authoritative semicolon name decodes to its independent Unicode string");
        for (std::size_t offset = 1u; offset < entity.expected.size(); ++offset)
            Require(syntax->LexemeSourceAnchor(0u, offset) == 0u && syntax->LexemeSourceAnchor(0u, offset, true) == entity.source.size(),
                    "one source span expands to several UTF-16 units with explicit reverse affinity");
    }
    for (const auto& item : {std::pair{L"&#0;", L"\ufffd"},
                             {L"&#xD800;", L"\ufffd"},
                             {L"&#1114112;", L"\ufffd"},
                             {L"&#X1f600;", L"\U0001f600"},
                             {L"&#128;", L"\u0080"},
                             {L"&#0000001;", L"\x0001"}})
    {
        parser.Begin(item.first, 0u);
        Require(CompleteMarkdown(parser)->LexemeValue(0u) == item.second, "numeric digit limits, scalar validation and NUL replacement");
    }
    for (const auto input : {L"&amp", L"&MadeUp;", L"&#;", L"&#x;", L"&#12345678;", L"&#x1234567;", L"\\a"})
    {
        parser.Begin(input, 0u);
        const auto syntax = CompleteMarkdown(parser);
        Require(syntax->Lexemes().size() == 1u && syntax->Lexemes()[0].kind == MarkdownLexemeKind::Text && syntax->LexemeValue(0u) == input,
                "malformed references and nonpunctuation escapes remain original text");
    }
    for (const wchar_t punctuation : std::wstring_view(L"!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~"))
    {
        const std::wstring escaped{L'\\', punctuation};
        parser.Begin(escaped, 0u);
        const auto syntax = CompleteMarkdown(parser);
        Require(syntax->Lexemes().size() == 1u && syntax->Lexemes()[0].kind == MarkdownLexemeKind::EscapedPunctuation &&
                    syntax->LexemeValue(0u) == escaped.substr(1u),
                "all ASCII punctuation escapes keep original spelling");
    }
    const std::wstring original(L"a\0\U0001f600\r\nb\rc\n", 10u);
    parser.Begin(original, 9u);
    const auto syntax = CompleteMarkdown(parser, 1u);
    CheckMarkdownPartitions(*syntax, original);
    Require(syntax->Source()[1u] == L'\0' && syntax->LexemeValue(1u) == L"\ufffd", "NUL replacement never modifies the admitted parser source");
    std::wstring_view value = L"unchanged";
    std::size_t anchor      = 42u;
    std::wstring sliceBuffer(0u, L' ');
    Require(syntax->TrySlice({2u, original.size() + 1u}, sliceBuffer, value) == SourceResult::InvalidRange &&
                syntax->TryLexemeValue(999u, value) == SourceResult::InvalidRange && value == L"unchanged",
            "invalid syntax slices leave output intact");
    Require(syntax->TryLexemeSourceAnchor(1u, 9u, false, anchor) == SourceResult::InvalidRange && anchor == 42u, "out of bounds transformed offset rejected");
}
void TestLosslessMarkdownFrontMatterFencesAndProfileIsolation()
{
    for (const auto profile : {MarkdownProfile::CommonMark0312, MarkdownProfile::Gfm029, MarkdownProfile::RichMarkdown})
        for (const auto& scenario : FrontMatterTests::scenarios)
        {
            MarkdownParser parser;
            parser.Begin(scenario.source, 1u, profile);
            const auto syntax = CompleteMarkdown(parser, 1u);
            FrontMatterTests::CheckSyntax(*syntax, scenario, Require);
            CheckMarkdownPartitions(*syntax, scenario.source);
            CheckInlineForest(*syntax);
        }
    MarkdownParser parser;
    parser.Begin(L"---\nkey: old\n---\n# suffix\n", 1u, MarkdownProfile::RichMarkdown);
    const auto old      = CompleteMarkdown(parser);
    const auto identity = old->Nodes()[old->Nodes()[0].firstChild].identity;
    parser.Begin(L"---\nkey: new\n---\n# suffix\n", 2u, MarkdownProfile::RichMarkdown);
    parser.Advance(5u);
    Require(parser.Published() == old, "pending metadata cannot replace the last immutable publication");
    parser.Cancel();
    Require(parser.Published() == old && ! parser.HasPendingPreparation(), "metadata cancellation retires staging without changing the old source");
    parser.Begin(L"---\nkey: new\n---\n# suffix\n", 2u, MarkdownProfile::RichMarkdown);
    const auto current = CompleteMarkdown(parser, 1u);
    Require(current->Nodes()[current->Nodes()[0].firstChild].identity == identity && old->Source().find(L"old") != std::wstring_view::npos,
            "compatible envelope identity survives a body edit without mutating a held revision");
    parser.Begin(L"+++\nkey = 'new'\n+++\n", 3u, MarkdownProfile::RichMarkdown);
    Require(CompleteMarkdown(parser)->Nodes()[1u].frontMatterKind == MarkdownFrontMatterKind::Toml, "a later TOML request cannot inherit YAML envelope state");
}
void TestYamlFrontMatterValidationAndSourcePreservation()
{
    using DxUi::RichText::Detail::MetadataIssue;
    using DxUi::RichText::Detail::ValidateYamlMetadata;
    Require(ValidateYamlMetadata(L"key: *missing\n") == MetadataIssue::UnresolvedAlias, "a single-document unresolved alias retains its distinct diagnosis");
    Require(ValidateYamlMetadata(L"key: *missing\n---\nother: value\n") == MetadataIssue::Invalid,
            "the single-document envelope rejects a second document before alias diagnostics");
    Require(ValidateYamlMetadata(L"key: *missing\nbroken: [unterminated\n") == MetadataIssue::Invalid,
            "a later YAML syntax failure takes precedence over graph diagnostics");
    struct Case
    {
        std::wstring_view source;
        std::optional<MarkdownDiagnosticCode> issue;
    };
    // YAML 1.2.2 examples: https://yaml.org/spec/1.2.2/ . Complex keys,
    // schema-resolved equality and undefined aliases are independent of fences.
    constexpr Case cases[] = {
        {L"---\rtitle: a\rtags: b\r---\r# Doc\r", {}},
        {L"---\r\ntitle: a\rtags: b\n---\r\n# Doc\n", {}},
        {L"---\nname:\tvalue\nsequence: [one, two]\n---\n", {}},
        {L"---\n? [alpha, beta]\n: one\n? [alpha, gamma]\n: two\n---\n", {}},
        {L"---\na: &anchor [one, two]\nb: *anchor\n---\n", {}},
        {L"---\n11: number\n\"11\": text\n---\n", {}},
        {L"---\ntrue: bool\n\"true\": text\n---\n", {}},
        // P76L from pinned yaml-test-suite, with the inner document marker
        // commented so the exact front-matter fence remains unambiguous.
        {L"---\n%TAG !! tag:example.com,2000:app/\n--- # YAML document\n!!int 1 - 3 # Interval, not integer\n---\n", {}},
        // The syntax corpus admits these as event streams; this validator also
        // enforces YAML mapping-key uniqueness at the representation layer.
        {L"---\n: a\n: b\n---\n", MarkdownDiagnosticCode::DuplicateYamlKey},
        {L"---\n{ &a [a, &b b]: *b, *a : [c, *b, d]}\n---\n", MarkdownDiagnosticCode::DuplicateYamlKey},
        {L"---\na: &same first\nb: &same second\nc: *same\n---\n", {}},
        {L"---\n? {a: 1, b: 2}\n: one\n? {b: 2, a: 1}\n: two\n---\n", MarkdownDiagnosticCode::DuplicateYamlKey},
        {L"---\na: [one, two\n---\n", MarkdownDiagnosticCode::InvalidYamlFrontMatter},
        {L"---\nvalue: \x0001\n---\n", MarkdownDiagnosticCode::InvalidYamlFrontMatter},
        {L"---\nkey: *missing\n---\n", MarkdownDiagnosticCode::UnresolvedYamlAlias},
        {L"---\na: one\n\"a\": two\n---\n", MarkdownDiagnosticCode::DuplicateYamlKey},
        {L"---\n0xB: one\n11: two\n---\n", MarkdownDiagnosticCode::DuplicateYamlKey},
        {L"---\n1.0: one\n1e0: two\n---\n", MarkdownDiagnosticCode::DuplicateYamlKey},
        {L"---\n!!int \"11\": one\n0xB: two\n---\n", MarkdownDiagnosticCode::DuplicateYamlKey},
        {L"---\n? &first [one, two]\n: a\n? *first\n: b\n---\n", MarkdownDiagnosticCode::DuplicateYamlKey},
        {L"---\nitem: !!int nope\n---\n", MarkdownDiagnosticCode::InvalidYamlFrontMatter},
        {L"---\n? [one, two]\n: a\n? [one, two]\n: b\n---\n", MarkdownDiagnosticCode::DuplicateYamlKey},
        {L"---\n? &cycle [*cycle]\n: value\n---\n", MarkdownDiagnosticCode::YamlFrontMatterCapacity},
    };
    for (const auto& item : cases)
    {
        MarkdownParser parser;
        parser.Begin(item.source, 1u, MarkdownProfile::RichMarkdown);
        const auto syntax = CompleteMarkdown(parser, 1u);
        Require(syntax->Source() == item.source, "YAML validation preserves exact raw source");
        const auto issues = syntax->Diagnostics();
        Require(item.issue ? issues.size() == 1u && issues[0].code == item.issue.value() : issues.empty(),
                "YAML 1.2.2 syntax, duplicate keys and aliases have independent outcomes");
        if (item.issue)
        {
            const auto& issue = issues[0];
            const auto& node  = syntax->Nodes()[issue.node];
            Require(node.block.kind == MarkdownBlockKind::FrontMatter && issue.source.first >= node.block.content.first &&
                        issue.source.last <= node.block.content.last && issue.source.first <= issue.source.last,
                    "YAML diagnostic stays within its source-owned payload");
        }
    }
    std::wstring manyNodes = L"---\nvalues: [";
    for (std::size_t i = 0; i < 4097u; ++i)
        manyNodes += i ? L", a" : L"a";
    manyNodes += L"]\n---\n";
    MarkdownParser parser;
    parser.Begin(manyNodes, 2u, MarkdownProfile::RichMarkdown);
    const auto bounded = CompleteMarkdown(parser, 1u);
    Require(bounded->Diagnostics().size() == 1u && bounded->Diagnostics()[0].code == MarkdownDiagnosticCode::YamlFrontMatterCapacity,
            "large YAML graphs report capacity instead of invalid content");
}
void TestReadYamlFrontMatterForNativeLayout()
{
    const std::wstring source = L"---\r\ntitle: \"東京 \U0001f600\"\r\nauthor:\r\n  - name: \"Mira Vale\"\r\npaper: {columns: 2, line-spacing: 1.15}\r\n"
                                L"fonts: {body: &family \"Libertinus Serif\", abstract: *family}\r\ngraph: &graph [*graph]\r\n---\r\n"
                                L"## Abstract\r\n\r\nA **formatted** paragraph.\r\n";
    const auto parse          = [](std::wstring_view input)
    {
        MarkdownParser parser;
        Require(parser.TryBegin(input, 1u, MarkdownProfile::RichMarkdown) == MarkdownResult::Success, "begin the metadata source revision");
        return CompleteMarkdown(parser);
    };
    const auto syntax = parse(source);
    std::optional<YamlFrontMatter> metadata;
    Require(TryReadYamlFrontMatter(*syntax, metadata) == SourceResult::Success && metadata && metadata->Root(),
            "read a leading YAML mapping from an acknowledged lossless parse");
    const auto& yaml         = *metadata;
    const auto* originalRoot = yaml.Root();
    const auto* title        = yaml.Member(yaml.Root(), L"title");
    const auto* paper        = yaml.Member(yaml.Root(), L"paper");
    const auto* fonts        = yaml.Member(yaml.Root(), L"fonts");
    const auto* authors      = yaml.Member(yaml.Root(), L"author");
    const auto* cyclic       = yaml.Member(yaml.Root(), L"graph");
    Require(title && title->kind == YamlMetadataKind::String && title->scalar == L"東京 \U0001f600", "quoted Unicode is decoded exactly");
    const auto* columns = yaml.Member(paper, L"columns");
    const auto* spacing = yaml.Member(paper, L"line-spacing");
    const auto* family  = yaml.Member(fonts, L"body");
    Require(columns && columns->kind == YamlMetadataKind::Integer && columns->scalar == L"2" &&
                source.substr(columns->source.first, columns->source.last - columns->source.first) == L"2",
            "integer token offsets identify the original source after Unicode and CRLF");
    Require(spacing && spacing->kind == YamlMetadataKind::Real && spacing->scalar == L"1.15", "spacing preserves its scalar type and spelling");
    Require(family && family->scalar == L"Libertinus Serif" && yaml.Member(fonts, L"abstract") == family, "aliases reuse the bounded original node");
    Require(authors && authors->kind == YamlMetadataKind::Sequence && authors->children.size() == 1u, "authors are an ordered sequence");
    const auto* authorName = yaml.Member(yaml.Node(authors->children.front()), L"name");
    Require(authorName && authorName->scalar == L"Mira Vale", "the author mapping is available as typed metadata");
    Require(cyclic && cyclic->children.size() == 1u && yaml.Node(cyclic->children.front()) == cyclic, "a cyclic alias remains finite");
    Require(yaml.Source().last <= source.find(L"## Abstract") && yaml.Member(yaml.Root(), L"abstract") == nullptr,
            "the formatted abstract belongs to the regular Markdown body");
    const auto bad = parse(L"---\npaper: {columns: 1, columns: 2}\n---\n");
    Require(TryReadYamlFrontMatter(*bad, metadata) == SourceResult::InvalidSource && metadata && metadata->Root() == originalRoot,
            "refused metadata preserves the previous successful read");
    const auto ordinary = parse(L"## Abstract\n\nThe **paper** key is only mentioned in prose.\n");
    Require(TryReadYamlFrontMatter(*ordinary, metadata) == SourceResult::Success && ! metadata, "ordinary Markdown has no front matter");
}
void TestReadYamlFrontMatterCollectionRanges()
{
    struct Expected
    {
        std::wstring_view yaml;
        // The source of every collection, in the order of the nodes: the root first.
        std::vector<std::wstring_view> collections;
    };
    const Expected cases[] = {
        {L"title: x\nauthor:\n  - y\n", {L"title: x\nauthor:\n  - y", L"- y"}},
        {L"title: \"\u6771\U0001f600\"\r\nauthor:\r\n  - name: \"Mira Vale\"\r\n    mail: 'm'\r\npaper: {columns: 2, notes: [a, 'b']}\r\n",
         {L"title: \"\u6771\U0001f600\"\r\nauthor:\r\n  - name: \"Mira Vale\"\r\n    mail: 'm'\r\npaper: {columns: 2, notes: [a, 'b']}",
          L"- name: \"Mira Vale\"\r\n    mail: 'm'",
          L"name: \"Mira Vale\"\r\n    mail: 'm'",
          L"{columns: 2, notes: [a, 'b']}",
          L"[a, 'b']"}},
        // Blank lines and comments after the last value belong to no collection; a comment between two values does.
        {L"\n# before\na:\n  b: 1 # one\n  # inside\n  c: 2 # two\n\n# after\n\"d\": 3\n\n# end\n",
         {L"a:\n  b: 1 # one\n  # inside\n  c: 2 # two\n\n# after\n\"d\": 3", L"b: 1 # one\n  # inside\n  c: 2"}},
        // A sequence at the indentation of its key, before a key that starts with a quote or an anchor.
        {L"a:\n- 1\n- \"2\"\n\"b\":\n- 3\n&k c: 4\n", {L"a:\n- 1\n- \"2\"\n\"b\":\n- 3\n&k c: 4", L"- 1\n- \"2\"", L"- 3"}},
        // Collections that end without a scalar of their own: an empty value, an alias, an anchor, a '#' in a value.
        {L"a:\n  b:\nc: &n [x]\nd:\n  e: *n\nf:\n  - &o\ng: h#i\n",
         {L"a:\n  b:\nc: &n [x]\nd:\n  e: *n\nf:\n  - &o\ng: h#i", L"b:", L"[x]", L"e: *n", L"- &o"}},
        {L"a: {}\nb: [ ]\nc: [d: 1, e]\nf: { g: [1], # note\n  h: }\n",
         {L"a: {}\nb: [ ]\nc: [d: 1, e]\nf: { g: [1], # note\n  h: }", L"{}", L"[ ]", L"[d: 1, e]", L"d: 1", L"{ g: [1], # note\n  h: }", L"[1]"}},
        {L"{a: [1, 2]}\n", {L"{a: [1, 2]}", L"[1, 2]"}},
        // The one-pair mappings of a flow sequence, after every kind of entry.
        {L"a: &n [\"x\", \"b, c\": 1, # , no\n  &k d: *n , *n , [e]: {f: g}, ? h : i, j: ]\n",
         {L"a: &n [\"x\", \"b, c\": 1, # , no\n  &k d: *n , *n , [e]: {f: g}, ? h : i, j: ]",
          L"[\"x\", \"b, c\": 1, # , no\n  &k d: *n , *n , [e]: {f: g}, ? h : i, j: ]",
          L"\"b, c\": 1",
          L"&k d: *n",
          L"[e]: {f: g}",
          L"[e]",
          L"{f: g}",
          L"? h : i",
          L"j:"}},
        // Explicit keys, first keys that start with a quote or an anchor, and an empty value at the end of the text.
        {L"? a\n:\n- 1\n? \"b\"\n: 'c': 2\nd:\n  &e f: |\n    text\n\n# end\ng:\n",
         {L"? a\n:\n- 1\n? \"b\"\n: 'c': 2\nd:\n  &e f: |\n    text\n\n# end\ng:", L"- 1", L"'c': 2", L"&e f: |\n    text"}},
        {L"a:\n  b: | # empty\n\nc: [\"\", ' ', \"#\": 1]\n",
         {L"a:\n  b: | # empty\n\nc: [\"\", ' ', \"#\": 1]", L"b: |", L"[\"\", ' ', \"#\": 1]", L"\"#\": 1"}},
        {L"a: [&o , !!str , b: \" c \"]\nd: \"e \"\n", {L"a: [&o , !!str , b: \" c \"]\nd: \"e \"", L"[&o , !!str , b: \" c \"]", L"b: \" c \""}},
    };
    std::string failures;
    for (const auto& item : cases)
    {
        const auto source = L"---\n" + std::wstring(item.yaml) + L"---\nBody.\n";
        MarkdownParser parser;
        Require(parser.TryBegin(source, 1u, MarkdownProfile::RichMarkdown) == MarkdownResult::Success, "begin the collection range source");
        const auto syntax = CompleteMarkdown(parser);
        std::optional<YamlFrontMatter> metadata;
        Require(TryReadYamlFrontMatter(*syntax, metadata) == SourceResult::Success && metadata, "read the collection range source");
        std::size_t collection = 0u;
        for (std::size_t index = 0u; const auto* node = metadata->Node(index); ++index)
        {
            if (node->kind != YamlMetadataKind::Mapping && node->kind != YamlMetadataKind::Sequence)
                continue;
            const auto expected = collection < item.collections.size() ? item.collections[collection] : std::wstring_view();
            const auto actual   = std::wstring_view(source).substr(node->source.first, node->source.last - node->source.first);
            if (actual != expected)
            {
                const auto first = source.find(expected);
                failures += "\n  case " + std::to_string(&item - cases) + " collection " + std::to_string(collection) + ": range " +
                            std::to_string(node->source.first) + ".." + std::to_string(node->source.last) + ", expected " + std::to_string(first) + ".." +
                            std::to_string(first + expected.size());
            }
            ++collection;
        }
        Require(collection == item.collections.size(), "every collection of the front matter is compared");
    }
    Require(failures.empty(), ("a YAML collection's range runs from its first character to its last" + failures).c_str());
}
// A guard for a documented property, not a corrected fault: an escaped NUL is valid YAML 1.2.2 and the text is counted.
void TestReadYamlFrontMatterScalarHoldsNul()
{
    MarkdownParser parser;
    Require(parser.TryBegin(L"---\nshort: \"a\\0b\"\nlong: \"a\\u0000b\"\n---\n", 1u, MarkdownProfile::RichMarkdown) == MarkdownResult::Success,
            "begin the escaped NUL source");
    const auto syntax = CompleteMarkdown(parser);
    std::optional<YamlFrontMatter> metadata;
    Require(TryReadYamlFrontMatter(*syntax, metadata) == SourceResult::Success && metadata, "an escaped NUL is valid YAML");
    for (const auto* name : {L"short", L"long"})
    {
        const auto* value = metadata->Member(metadata->Root(), name);
        Require(value && value->kind == YamlMetadataKind::String && value->scalar == std::wstring_view(L"a\0b", 3u),
                "a scalar keeps an escaped NUL and the text after it");
    }
}
void TestMetadataIndependentValidityCorpora()
{
    using DxUi::RichText::Detail::MetadataIssue;
    std::size_t tomlCount = 0u, yamlCount = 0u, skipped = 0u, failures = 0u;
    const auto check = [&](const MetadataCorpus::Case& item, bool yaml)
    {
        if (item.expected == MetadataCorpus::Expected::MultiDocument)
        {
            ++skipped;
            return;
        }
        const int length           = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, item.bytes.data(), static_cast<int>(item.bytes.size()), nullptr, 0);
        const bool invalidEncoding = length == 0 && ! item.bytes.empty();
        std::wstring source(static_cast<std::size_t>(length), L'\0');
        if (length > 0)
            Require(MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, item.bytes.data(), static_cast<int>(item.bytes.size()), source.data(), length) == length,
                    "metadata corpus UTF-8 conversion succeeds");
        const auto actual  = invalidEncoding
                                 ? MetadataIssue::Invalid
                                 : (yaml ? DxUi::RichText::Detail::ValidateYamlMetadata(source) : DxUi::RichText::Detail::ValidateTomlMetadata(source));
        const bool correct = item.expected == MetadataCorpus::Expected::Valid       ? actual == MetadataIssue::None
                             : item.expected == MetadataCorpus::Expected::Duplicate ? actual == MetadataIssue::DuplicateKey
                                                                                    : actual != MetadataIssue::None && actual != MetadataIssue::Capacity;
        if (! correct)
        {
            std::cerr << "Metadata corpus failure " << item.name << " actual=" << static_cast<int>(actual) << '\n';
            ++failures;
        }
        if (yaml && ! invalidEncoding)
        {
            // The same independently classified YAML stream in each permitted
            // line-break spelling; TOML's stricter CR rule remains unchanged.
            std::wstring lf;
            for (std::size_t at = 0u; at < source.size(); ++at)
            {
                const auto unit = source[at];
                lf.push_back(unit == L'\r' ? L'\n' : unit);
                if (unit == L'\r' && at + 1u < source.size() && source[at + 1u] == L'\n')
                    ++at;
            }
            for (const std::wstring_view eol : {L"\n", L"\r", L"\r\n"})
            {
                std::wstring variant;
                for (const auto unit : lf)
                    if (unit == L'\n')
                        variant.append(eol);
                    else
                        variant.push_back(unit);
                if (DxUi::RichText::Detail::ValidateYamlMetadata(variant) != actual)
                {
                    std::cerr << "YAML line-ending mismatch " << item.name << '\n';
                    ++failures;
                }
            }
        }
        if (yaml)
            ++yamlCount;
        else
            ++tomlCount;
    };
    for (const auto& item : MetadataCorpus::Toml)
        check(item, false);
    for (const auto& item : MetadataCorpus::Yaml)
        check(item, true);
    Require(tomlCount == 717u && yamlCount == 382u && skipped == 20u, "all pinned single-document metadata cases were exercised");
    Require(failures == 0u, "independent metadata validity expectations");
    std::wstring blankLines = L"value: |-\n";
    for (std::size_t i = 0; i < 20000u; ++i)
        blankLines += L" \n";
    blankLines += L" x\n";
    Require(DxUi::RichText::Detail::ValidateYamlMetadata(blankLines) == MetadataIssue::None, "long block-scalar trailing-break staging stays bounded");
}

void TestYamlMetadataBoundaries()
{
    using DxUi::RichText::Detail::MetadataIssue;
    using DxUi::RichText::Detail::ValidateYamlMetadata;

    Require(ValidateYamlMetadata(L": a\r\n: b\r\n") == MetadataIssue::DuplicateKey, "empty mapping keys are compared after parsing CRLF input");
    Require(ValidateYamlMetadata(L"!!int 11: a\n!<tag:yaml.org,2002:int> 0xB: b\n") == MetadataIssue::DuplicateKey,
            "shorthand and verbatim tags resolve to the same typed key");
    Require(ValidateYamlMetadata(L"%TAG !e! tag:example.com,2026:\n---\n!e!int 11: a\n11: b\n") == MetadataIssue::None,
            "a custom tag prefix remains distinct from the YAML core schema");
    Require(ValidateYamlMetadata(L"a: *missing\nb: [unterminated\n") == MetadataIssue::Invalid,
            "a later malformed event takes precedence over an unresolved alias");

    std::wstring deepAfterAlias = L"a: *missing\nb: ";
    deepAfterAlias.append(130u, L'[');
    deepAfterAlias += L"value";
    deepAfterAlias.append(130u, L']');
    deepAfterAlias += L"\n";
    Require(ValidateYamlMetadata(deepAfterAlias) == MetadataIssue::Capacity, "nesting capacity is enforced even after an unresolved alias");

    const auto makeDirectives = [](std::size_t count)
    {
        std::wstring source;
        for (std::size_t i = 0; i < count; ++i)
            source += L"%TAG !h" + std::to_wstring(i) + L"! tag:example.com,2026:\n";
        source += L"---\nvalue: ok\n";
        return source;
    };
    Require(ValidateYamlMetadata(makeDirectives(128u)) == MetadataIssue::None, "128 tag directives are admitted");
    Require(ValidateYamlMetadata(makeDirectives(129u)) == MetadataIssue::Capacity, "129 tag directives report capacity");

    std::wstring budgetSource = L"values: [";
    for (std::size_t i = 0; i < 64u; ++i)
        budgetSource += i ? L", item" : L"item";
    budgetSource += L"]\ntext: \"";
    for (std::size_t i = 0; i < 18000u; ++i)
        budgetSource += L"\\n";
    budgetSource += L"\"\n";
    for (const std::size_t budget : {0u, 1u, 4096u, 8192u, 16384u})
    {
        Require(ValidateYamlMetadata(budgetSource, budget) == MetadataIssue::Capacity, "backend allocation budgets refuse with a capacity result");
        Require(ValidateYamlMetadata(L"value: [\n") == MetadataIssue::Invalid, "a malformed request remains invalid after backend refusal");
        Require(ValidateYamlMetadata(budgetSource) == MetadataIssue::None, "a valid retry succeeds after backend refusal");
    }

    std::wstring oversizedTags;
    for (std::size_t i = 0; i < 128u; ++i)
    {
        oversizedTags += L"%TAG !h" + std::to_wstring(i) + L"! tag:example.com,";
        oversizedTags.append(40000u, L'x');
        oversizedTags += L":\n";
    }
    oversizedTags += L"---\nvalue: ok\n";
    Require(ValidateYamlMetadata(oversizedTags) == MetadataIssue::Capacity, "backend allocation refusal for long tag prefixes is capacity");
    Require(ValidateYamlMetadata(L"value: ok\n") == MetadataIssue::None, "a valid request succeeds after long-tag refusal");

    const std::wstring_view prefix = L"---\nvalue: \"";
    const std::wstring_view suffix = L"\"\n---\n";
    std::wstring boundary(prefix);
    boundary.append(Document::MaximumUnits - prefix.size() - suffix.size(), L'a');
    boundary.append(suffix);
    MarkdownParser parser;
    Require(parser.TryBegin(boundary, 1u, MarkdownProfile::RichMarkdown) == MarkdownResult::Success, "front matter at the public source limit is admitted");
    const auto syntax = CompleteMarkdown(parser);
    Require(syntax->Source() == boundary && syntax->Diagnostics().empty(), "limit-sized valid YAML preserves its exact source and has no diagnostic");
}

void TestTomlFrontMatterValidationAndSourcePreservation()
{
    struct Case
    {
        std::wstring_view source;
        bool valid;
    };
    // Independent examples from https://toml.io/en/v1.0.0: nested tables, heterogeneous
    // arrays, Unicode, dates and invalid duplicate/table/value spellings.
    constexpr Case cases[] = {
        {L"+++\nname = \"caf\u00e9 \U0001f600\"\nvalues = [1, \"two\", true]\n[db]\nport = 8000\n+++\ntext\n", true},
        {L"+++\r\nwhen = 1979-05-27T07:32:00Z\r\nquoted.\"a.b\" = 'v'\r\n+++\r\n", true},
        {L"+++\nkey = 1\nkey = 2\n+++\n", false},
        {L"+++\n[a]\nx = 1\n[a]\ny = 2\n+++\n", false},
        {L"+++\nx = 01\n+++\n", false},
        {L"+++\n[\n+++\n", false},
        {L"+++\nx = \"unterminated\n+++\n", false},
        {L"+++\nx = { a = 1, a = 2 }\n+++\n", false},
        {L"+++\nx = 2024-02-30\n+++\n", false},
    };
    for (const auto& item : cases)
    {
        MarkdownParser parser;
        parser.Begin(item.source, 1u, MarkdownProfile::RichMarkdown);
        const auto syntax = CompleteMarkdown(parser, 1u);
        Require(syntax->Source() == item.source, "TOML validation preserves raw source and line endings");
        const auto diagnostics = syntax->Diagnostics();
        Require(item.valid ? diagnostics.empty() : diagnostics.size() == 1u && diagnostics[0].code == MarkdownDiagnosticCode::InvalidTomlFrontMatter,
                "TOML 1.0 validity and duplicate definitions must be reported");
        if (! item.valid)
        {
            const auto& diagnostic = diagnostics[0];
            const auto& node       = syntax->Nodes()[diagnostic.node];
            Require(node.block.kind == MarkdownBlockKind::FrontMatter && diagnostic.source.first == node.block.content.first &&
                        diagnostic.source.last == node.block.content.last,
                    "TOML diagnostic identifies its exact source content and owner");
        }
    }
    std::wstring deep = L"+++\nx = ";
    deep.append(129u, L'[');
    deep += L"0";
    deep.append(129u, L']');
    deep += L"\n+++\n";
    MarkdownParser parser;
    parser.Begin(deep, 2u, MarkdownProfile::RichMarkdown);
    const auto capacity = CompleteMarkdown(parser, 1u);
    Require(capacity->Diagnostics().size() == 1u && capacity->Diagnostics()[0].code == MarkdownDiagnosticCode::TomlFrontMatterCapacity,
            "excess nesting is a capacity diagnostic, not invalid TOML");
    std::wstring deepKey = L"+++\n";
    for (std::size_t i = 0; i < 129u; ++i)
        deepKey += i ? L".a" : L"a";
    deepKey += L" = 1\n+++\n";
    parser.Begin(deepKey, 3u, MarkdownProfile::RichMarkdown);
    const auto keyCapacity = CompleteMarkdown(parser, 1u);
    Require(keyCapacity->Diagnostics().size() == 1u && keyCapacity->Diagnostics()[0].code == MarkdownDiagnosticCode::TomlFrontMatterCapacity,
            "excess dotted-key nesting is reported as capacity before materializing an unbounded graph");
    std::wstring manyKeys = L"+++\n";
    for (std::size_t i = 0; i < 1025u; ++i)
        manyKeys += L"key" + std::to_wstring(i) + L" = 1\n";
    manyKeys += L"+++\n";
    parser.Begin(manyKeys, 4u, MarkdownProfile::RichMarkdown);
    const auto totalCapacity = CompleteMarkdown(parser, 1u);
    Require(totalCapacity->Diagnostics().size() == 1u && totalCapacity->Diagnostics()[0].code == MarkdownDiagnosticCode::TomlFrontMatterCapacity,
            "excess total key segments report capacity independently of duplicate validation");
    const auto held = totalCapacity;
    parser.Begin(L"+++\nx = 1\n+++\n", 5u, MarkdownProfile::RichMarkdown);
    parser.Advance(1u);
    parser.Cancel();
    Require(parser.Published() == held, "cancelled validation preserves the previous complete publication");
}
void TestLosslessMarkdownFootnoteBlockGrammarAndProfileIsolation()
{
    for (const auto profile : {MarkdownProfile::CommonMark0312, MarkdownProfile::Gfm029, MarkdownProfile::RichMarkdown})
        for (const auto& scenario : FootnoteBlockTests::scenarios)
        {
            MarkdownParser parser;
            parser.Begin(scenario.source, 1u, profile);
            const auto syntax = CompleteMarkdown(parser, 1u);
            FootnoteBlockTests::CheckSyntax(*syntax, scenario, Require);
            CheckMarkdownPartitions(*syntax, scenario.source);
            CheckInlineForest(*syntax);
        }
    MarkdownParser parser;
    parser.Begin(L"[^n]: first\n\n    second\n", 1u, MarkdownProfile::RichMarkdown);
    const auto old      = CompleteMarkdown(parser);
    const auto identity = old->Nodes()[1u].identity;
    parser.Begin(L"[^n]: edited\n\n    second\n", 2u, MarkdownProfile::RichMarkdown);
    parser.Advance(1u);
    parser.Cancel();
    Require(parser.Published() == old, "cancelled note block staging preserves held source and identities");
    parser.Begin(L"[^n]: edited\n\n    second\n", 2u, MarkdownProfile::RichMarkdown);
    std::wstring firstLine(0u, L' ');
    Require(CompleteMarkdown(parser)->Nodes()[1u].identity == identity && old->Slice({0u, 11u}, firstLine) == L"[^n]: first",
            "body edits retain compatible note ownership without mutating the held source revision");
}
void TestLosslessMarkdownFootnoteLabelCapacityCountsRawScalars()
{
    const auto check = [](const std::wstring& label, bool expected)
    {
        std::wstring source = L"[^";
        source += label;
        source += L"]: body\n";
        MarkdownParser parser;
        parser.Begin(source, 1u, MarkdownProfile::RichMarkdown);
        const auto syntax = CompleteMarkdown(parser, 1u);
        std::size_t notes{};
        for (const auto& node : syntax->Nodes())
            if (node.block.kind == MarkdownBlockKind::FootnoteDefinition)
                ++notes;
        Require((notes == 1u) == expected && syntax->Source() == source,
                "footnote label admission counts raw Unicode scalars including escape spelling without discarding source");
    };
    check(std::wstring(999u, L'a'), true);
    check(std::wstring(1000u, L'a'), false);
    std::wstring escaped;
    for (unsigned i = 0u; i < 499u; ++i)
        escaped += L"\\]";
    check(escaped + L"a", true);
    check(escaped + L"\\]", false);
    std::wstring supplementary;
    for (unsigned i = 0u; i < 999u; ++i)
        supplementary += L"\U0001f600";
    check(supplementary, true);
    check(supplementary + L"\U0001f600", false);
}
void TestLosslessMarkdownFootnoteResolutionAndReachableNumbering()
{
    for (const auto& scenario : FootnoteResolutionTests::scenarios)
    {
        MarkdownParser parser;
        parser.Begin(scenario.source, 1u, MarkdownProfile::RichMarkdown);
        const auto syntax = FootnoteResolutionTests::Complete(parser);
        FootnoteResolutionTests::CheckSyntax(*syntax, scenario, Require);
        CheckMarkdownPartitions(*syntax, scenario.source);
        CheckInlineForest(*syntax);
    }
}
void TestLosslessMarkdownFootnoteBindingRevisionAndCancellation()
{
    const std::wstring original = L"main[^a]\n\n[^a]: body\n";
    MarkdownParser parser;
    parser.Begin(original, 1u, MarkdownProfile::RichMarkdown);
    const auto old = FootnoteResolutionTests::Complete(parser);
    Require(old->Footnotes().size() == 1u && old->Footnotes()[0u].ordinal == 1u, "note binding starts with a reachable immutable revision");
    auto changed = original;
    changed.replace(changed.find(L"[^a]") + 2u, 1u, L"b");
    parser.Begin(changed, 1u, MarkdownProfile::RichMarkdown);
    parser.Advance(5u);
    parser.Cancel();
    Require(parser.Published() == old && old->Footnotes()[0u].ordinal == 1u, "cancelled numbering cannot mutate a held row/reference publication");
    parser.Begin(changed, 1u, MarkdownProfile::RichMarkdown);
    const auto current = FootnoteResolutionTests::Complete(parser);
    Require(current != old && current->Source() == changed && current->Footnotes()[0u].ordinal == 0u && current->Diagnostics().size() == 1u &&
                old->Source() == original && old->Diagnostics().empty(),
            "same numeric revision cannot alias different raw labels or inherit stale reference numbers");
    parser.Begin(changed, 1u, MarkdownProfile::Gfm029);
    Require(FootnoteResolutionTests::Complete(parser)->Footnotes().empty(), "a base-profile replacement cannot inherit extension binding rows");
    parser.Begin(L"main[^x] then[^y]\n\n[^x]: X\n[^y]: Y\n", 2u, MarkdownProfile::RichMarkdown);
    const auto ordered = FootnoteResolutionTests::Complete(parser);
    parser.Begin(L"main[^y] then[^x]\n\n[^x]: X\n[^y]: Y\n", 3u, MarkdownProfile::RichMarkdown);
    const auto reordered = FootnoteResolutionTests::Complete(parser);
    Require(ordered->Footnotes()[0u].ordinal == 1u && ordered->Footnotes()[1u].ordinal == 2u && reordered->Footnotes()[0u].ordinal == 2u &&
                reordered->Footnotes()[1u].ordinal == 1u,
            "reference-order edits renumber the current rows while a held revision keeps its original numbering");
}
void TestSeededRichTextAdversarialCorpus()
{
    constexpr std::array<std::wstring_view, 16u> markdownTokens{L"plain ",
                                                                L"**bold",
                                                                L"[name](",
                                                                L"`code`",
                                                                L"> ",
                                                                L"\r\n",
                                                                L"\n",
                                                                L"~~~\n",
                                                                L"$x_1$",
                                                                L"\\(x<y\\)",
                                                                L"&amp;",
                                                                L"[^n]: value\n",
                                                                L"|a|b|\n",
                                                                L"- [x] ",
                                                                L"\u6771\U0001f600",
                                                                L"<i>text</i>"};
    constexpr std::array<std::wstring_view, 16u> mathTokens{L"x",
                                                            L"+",
                                                            L"{",
                                                            L"}",
                                                            L"_1",
                                                            L"^2",
                                                            L"\\frac{a}{b}",
                                                            L"\\sqrt{x}",
                                                            L"\\left(",
                                                            L"\\right)",
                                                            L"\\text{word}",
                                                            L"\\unknown",
                                                            L"\\begin{matrix}",
                                                            L"\\end{matrix}",
                                                            L"&",
                                                            L"\\\\"};
    const auto witness = [](const char* domain, unsigned seed, std::size_t iteration, std::wstring_view source)
    {
        std::cout << "adversarial domain=" << domain << " seed=" << seed << " case=" << iteration << " utf16=";
        for (const auto unit : source)
            std::cout << static_cast<unsigned>(unit) << ',';
        std::cout << '\n';
    };
    constexpr unsigned markdownSeed = 0x4d443031u, diagramSeed = 0x464c3031u, mathSeed = 0x4d543031u;
    std::mt19937 markdownRandom(markdownSeed), diagramRandom(diagramSeed), mathRandom(mathSeed);
    std::size_t admittedMath{}, declinedMath{}, admittedGraphs{}, declinedGraphs{};
    for (std::size_t iteration = 0u; iteration < 64u; ++iteration)
    {
        std::wstring source = L"# Seeded notebook\n\n";
        for (unsigned token = 0u; token < 64u; ++token)
            source += markdownTokens[markdownRandom() % markdownTokens.size()];
        witness("markdown", markdownSeed, iteration, source);
        MarkdownParser parser;
        parser.Begin(L"retained publication", 1u, MarkdownProfile::RichMarkdown);
        while (parser.HasPendingPreparation())
            parser.Advance(113u);
        const auto held = parser.Published();
        parser.Begin(source, 2u, MarkdownProfile::RichMarkdown);
        Require(parser.Advance(0u).workUnits == 0u && parser.Published() == held, "zero-budget fuzz preparation cannot publish or consume work");
        for (unsigned step = 0u; step < 3u; ++step)
            Require(parser.HasPendingPreparation() && parser.Advance(1u).workUnits == 1u, "fuzz cancellation reaches actual pending Markdown work");
        parser.Cancel();
        Require(! parser.HasPendingPreparation() && parser.Published() == held, "seeded Markdown cancellation preserves the exact immutable publication");
        parser.Begin(source, 3u, MarkdownProfile::RichMarkdown);
        const std::size_t budget = iteration % 3u == 0u ? 1u : iteration % 3u == 1u ? 7u : 113u;
        std::size_t total{};
        while (parser.HasPendingPreparation() && total < 131072u)
        {
            const auto advance = parser.Advance(budget);
            Require(advance.workUnits > 0u && advance.workUnits <= budget && advance.result == MarkdownResult::Success,
                    "seeded Markdown resumes within its deterministic event budget");
            total += advance.workUnits;
        }
        Require(! parser.HasPendingPreparation() && parser.Published() && parser.Published()->Source() == source && held->Source() == L"retained publication",
                "seeded Markdown terminates without editing the candidate or held source");
        CheckMarkdownPartitions(*parser.Published(), source);
        CheckInlineForest(*parser.Published());

        std::wstring math;
        for (unsigned token = 0u; token < 48u; ++token)
            math += mathTokens[mathRandom() % mathTokens.size()];
        if (iteration % 4u == 0u)
            math.insert(0u, L"\\unsupportedSeededCommand ");
        else if (iteration % 4u == 1u)
        {
            constexpr std::array<std::wstring_view, 4u> terms{L"x", L"\\frac{a}{b}", L"\\sqrt{x}", L"\\hat{y}"};
            math = L"x";
            for (unsigned term = 0u; term < 16u; ++term)
                math += L"+" + std::wstring(terms[mathRandom() % terms.size()]);
        }
        witness("math", mathSeed, iteration, math);
        const auto expression = ParseMath(math);
        if (! expression)
        {
            ++declinedMath;
            Require(expression.issue != MathIssue::None && ! expression.diagnostic.empty() && expression.root.kind == MathKind::Row &&
                        expression.root.text.empty() && expression.root.children.empty(),
                    "seeded malformed math publishes a typed refusal without a partial AST");
        }
        else
        {
            ++admittedMath;
            std::vector<std::pair<const MathNode*, unsigned>> pending{{&expression.root, 1u}};
            std::size_t nodes{};
            while (! pending.empty() && nodes < MathMaximumNodes)
            {
                const auto [node, depth] = pending.back();
                pending.pop_back();
                ++nodes;
                Require(depth <= MathMaximumNodeDepth, "seeded math AST depth stays within the independent public bound");
                for (const auto& child : node->children)
                    pending.emplace_back(&child, depth + 1u);
            }
            Require(pending.empty() && expression.issue == MathIssue::None, "seeded admitted math stays within the public node bound");
        }

        const std::array<std::wstring_view, 4u> directions{L"TD", L"BT", L"LR", L"RL"};
        std::wstring graph = L"graph " + std::wstring(directions[diagramRandom() % directions.size()]) + L";";
        for (unsigned node = 0u; node < 8u; ++node)
            graph += L"N" + std::to_wstring(node) + L"[Node " + std::to_wstring(node) + L"];";
        for (unsigned edge = 0u; edge < 12u; ++edge)
        {
            const auto from = diagramRandom() % 8u;
            const auto to   = diagramRandom() % 8u;
            graph += L"N" + std::to_wstring(from) + L"-->N" + std::to_wstring(to) + L";";
        }
        if (iteration % 4u == 0u)
            graph += L"Broken[";
        witness("diagram", diagramSeed, iteration, graph);
        using namespace DxUi::RichText::Detail;
        NativeFlowchartParser diagram;
        diagram.Begin(L"graph TD;Held-->Stable", 1u);
        while (diagram.HasPendingPreparation())
            diagram.Advance(113u);
        const auto heldGraph = diagram.Published();
        diagram.Begin(graph, 2u);
        Require(diagram.Advance(0u).workUnits == 0u && diagram.Published() == heldGraph, "zero-budget seeded diagram work preserves its publication");
        for (unsigned step = 0u; step < 3u; ++step)
            Require(diagram.HasPendingPreparation() && diagram.Advance(1u).workUnits == 1u, "diagram cancellation reaches actual staged work");
        diagram.Cancel();
        Require(! diagram.HasPendingPreparation() && diagram.Published() == heldGraph, "seeded diagram cancellation preserves the held model");
        diagram.Begin(graph, 3u);
        total = 0u;
        while (diagram.HasPendingPreparation() && total < 131072u)
        {
            const auto advance = diagram.Advance(budget);
            Require(advance.workUnits > 0u && advance.workUnits <= budget, "seeded diagram work stays inside its event allowance");
            total += advance.workUnits;
        }
        Require(! diagram.HasPendingPreparation() && diagram.Published() && diagram.Published()->source == graph &&
                    heldGraph->source == L"graph TD;Held-->Stable",
                "seeded diagrams terminate and preserve exact candidate and held source");
        const auto model = diagram.Published();
        if (model->outcome == FlowchartOutcome::Prepared)
        {
            ++admittedGraphs;
            Require(model->nodes.size() == 8u && model->edges.size() <= 12u,
                    "admitted generated graph retains its independently bounded authored nodes and edges");
            for (const auto& edge : model->edges)
                Require(edge.from < 8u && edge.to < 8u, "every seeded edge refers to one of the eight authored nodes");
            const auto plan = FlowchartLayoutTests::Place(model, Require, budget);
            Require(plan && (plan->issue == FlowchartLayoutIssue::None || plan->issue == FlowchartLayoutIssue::DiagramExtent),
                    "seeded graph geometry either completes or has an explicit bounded-layout refusal");
            if (plan->issue == FlowchartLayoutIssue::None)
                FlowchartLayoutTests::Invariants(*plan, Require);
        }
        else
        {
            ++declinedGraphs;
            Require(model->nodes.empty() && model->edges.empty(), "seeded malformed diagrams publish no partial graph");
        }
    }
    Require(admittedMath >= 16u && declinedMath >= 16u && admittedGraphs >= 16u && declinedGraphs >= 16u,
            "the fixed-seed corpus actually reaches both admitted and refused math/diagram paths");
}
void TestNativeFlowchartDeterministicGeometry()
{
    FlowchartLayoutTests::Geometry(Require);
    FlowchartLayoutTests::ReadableFeedbackRoutes(Require);
    FlowchartLayoutTests::NotesAvoidRoutes(Require);
}
void TestNativeFlowchartTrimmedStyledLabelsRemainAdmissible()
{
    using namespace DxUi::RichText::Detail;
    for (const std::wstring_view source : {L"flowchart LR\nA[<b>Warning: </b>] --> B\n",
                                           L"flowchart TD\nA -- <b>yes </b> --> B\n",
                                           L"flowchart TD\nA -->|<i>maybe </i>| B\n",
                                           L"flowchart TD\nA[<b>x<br></b>]\n",
                                           L"flowchart TD\nA[a<b> </b>]\n",
                                           L"flowchart TD\nA>text <b>x </b>]\n",
                                           L"flowchart TD\r\nA[😀<b>x </b>] --> B\r\n"})
    {
        const auto graph = FlowchartLayoutTests::Graph(source);
        Require(graph && graph->outcome == FlowchartOutcome::Prepared && graph->source == source,
                "styled labels with trailing whitespace retain their exact diagram source");
        for (const auto& node : graph->nodes)
            Require(ValidLabelStyles(node.styles, node.label.size(), true), "node styles stay within the final decoded label");
        for (const auto& edge : graph->edges)
            Require(ValidLabelStyles(edge.styles, edge.label.size(), true), "edge styles stay within the final decoded label");
        const auto plan = FlowchartLayoutTests::Place(graph, Require);
        Require(plan && plan->issue == FlowchartLayoutIssue::None, "published styled-label models are accepted by native layout");
    }
}
void TestNativeRelationshipFanPortsAndCardinalities()
{
    using namespace DxUi::RichText::Detail;
    for (const std::wstring_view source :
         {L"erDiagram\nCUSTOMER ||--o{ ORDER : places\nORDER ||--|{ LINE-ITEM : contains\nCUSTOMER }|..|{ DELIVERY-ADDRESS : uses\n",
          L"erDiagram\nA ||--o{ B : first\nA ||--o{ C : second\n",
          L"erDiagram\nA ||--o{ C : first\nB ||--o{ C : second\n",
          L"classDiagram\nA \"1\" --> \"*\" B\nA \"1\" --> \"*\" C\n",
          L"classDiagram\ndirection LR\nA \"1\" --> \"*\" B\nA \"1\" --> \"*\" C\n",
          L"classDiagram\ndirection BT\nA \"1\" --> \"*\" B\nA \"1\" --> \"*\" C\n",
          L"classDiagram\ndirection RL\nA \"1\" --> \"*\" B\nA \"1\" --> \"*\" C\n"})
    {
        const auto graph = FlowchartLayoutTests::Graph(source);
        Require(graph && graph->outcome == FlowchartOutcome::Prepared, "ordinary relationship fans are admitted by the bounded grammar");
        const auto plan = FlowchartLayoutTests::Place(graph, Require);
        Require(plan && plan->issue == FlowchartLayoutIssue::None, "ordinary ER and class fans remain rendered instead of falling back to source");
        FlowchartLayoutTests::Invariants(*plan, Require);
        const auto overlap = [](const FlowchartRect& a, const FlowchartRect& b)
        {
            return a.width > 0.0 && a.height > 0.0 && b.width > 0.0 && b.height > 0.0 && a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height &&
                   b.y < a.y + a.height;
        };
        for (std::size_t first = 0u; first < plan->edges.size(); ++first)
            for (std::size_t second = first + 1u; second < plan->edges.size(); ++second)
            {
                const auto& a = plan->edges[first];
                const auto& b = plan->edges[second];
                for (const auto& firstLabel : {a.fromCardinality, a.toCardinality})
                    for (const auto& secondLabel : {b.fromCardinality, b.toCardinality})
                        Require(! overlap(firstLabel, secondLabel), "relationship endpoint labels have independently disjoint rectangles");
                if (graph->edges[first].from == graph->edges[second].from && a.route == b.route)
                    Require(! FlowchartLayoutTests::Near(a.path.front().x, b.path.front().x) ||
                                ! FlowchartLayoutTests::Near(a.path.front().y, b.path.front().y),
                            "same-side fan-out relationships have distinct actual shape attachments");
                if (graph->edges[first].to == graph->edges[second].to && a.route == b.route)
                    Require(! FlowchartLayoutTests::Near(a.path.back().x, b.path.back().x) || ! FlowchartLayoutTests::Near(a.path.back().y, b.path.back().y),
                            "same-side fan-in relationships have distinct actual shape attachments");
            }
    }
}
void TestNativeLabeledRankCorridors()
{
    using namespace DxUi::RichText::Detail;
    const auto overlaps = [](const FlowchartRect& a, const FlowchartRect& b)
    { return a.width > 0.0 && b.width > 0.0 && a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height && b.y < a.y + a.height; };
    for (const std::wstring_view direction : {L"LR", L"RL", L"TB", L"BT"})
    {
        const auto graph =
            FlowchartLayoutTests::Graph(std::wstring(L"flowchart ") + std::wstring(direction) + L"\nA[<b>Warning: </b>] -->|<i>continue </i>| B[Continue]\n");
        Require(graph && graph->outcome == FlowchartOutcome::Prepared, "styled corridor fixture parses in each direction");
        const std::array<FlowchartSize, 2> nodes{{{68.0, 20.0}, {72.0, 20.0}}};
        const bool horizontal = direction == L"LR" || direction == L"RL";
        double smallGap{};
        for (const auto label : {FlowchartSize{20.0, 12.0}, FlowchartSize{180.0, 52.0}})
        {
            const std::array labels{label};
            NativeFlowchartLayout layout;
            layout.Begin(graph, nodes, labels);
            const auto plan = FlowchartLayoutTests::Complete(layout, Require, 1u);
            Require(plan && plan->issue == FlowchartLayoutIssue::None, "measured label corridor publishes under a one-unit budget");
            FlowchartLayoutTests::Invariants(*plan, Require);
            const auto& a = plan->nodes[0u].bounds;
            const auto& b = plan->nodes[1u].bounds;
            const auto gap =
                horizontal ? std::max(a.x, b.x) - std::min(a.x + a.width, b.x + b.width) : std::max(a.y, b.y) - std::min(a.y + a.height, b.y + b.height);
            const auto& edge = plan->edges[0u];
            Require(gap >= (horizontal ? label.width : label.height) + 16.0 && ! overlaps(edge.label, a) && ! overlaps(edge.label, b),
                    "inter-box space contains the full measured label and a visible inset on both sides");
            for (const auto point : edge.path)
                Require(horizontal ? point.y >= a.y && point.y <= a.y + a.height : point.x >= a.x && point.x <= a.x + a.width,
                        "a simple labeled link follows the shared centerline instead of an exterior detour");
            if (label.width == 20.0)
                smallGap = gap;
            else
                Require(gap > smallGap, "a wider or taller label increases separation along the actual graph direction");
        }
    }
    for (const std::wstring_view direction : {L"LR", L"RL", L"TB", L"BT"})
    {
        const auto fan = FlowchartLayoutTests::Graph(std::wstring(L"flowchart ") + std::wstring(direction) +
                                                     L"\nA -->|a long relationship label| B\nA -->|another long relationship label| C\n");
        const std::array<FlowchartSize, 3> nodes{{{68.0, 20.0}, {72.0, 20.0}, {72.0, 20.0}}};
        const std::array<FlowchartSize, 2> labels{{{180.0, 52.0}, {180.0, 52.0}}};
        NativeFlowchartLayout layout;
        layout.Begin(fan, nodes, labels);
        const auto plan = FlowchartLayoutTests::Complete(layout, Require);
        Require(plan && plan->issue == FlowchartLayoutIssue::None && ! overlaps(plan->edges[0u].label, plan->edges[1u].label),
                "branching arrows reserve cross-axis room for adjacent long labels in each direction");
    }
    const auto dense =
        FlowchartLayoutTests::Place(FlowchartLayoutTests::Graph(L"flowchart TD\nA -->|one| C\nB -->|two| D\nA -->|three| D\nB -->|four| C\n"), Require);
    Require(dense && dense->issue == FlowchartLayoutIssue::None, "a dense labeled rank remains native");
    FlowchartLayoutTests::Invariants(*dense, Require);
    const auto graph =
        FlowchartLayoutTests::Graph(L"erDiagram\nCUSTOMER ||--o{ ORDER : places\nORDER ||--|{ LINE-ITEM : contains\nCUSTOMER }|..|{ DELIVERY-ADDRESS : uses\n");
    std::vector<FlowchartSize> nodes;
    for (const auto& node : graph->nodes)
        nodes.push_back({static_cast<double>(node.label.size()) * 8.0, 20.0});
    const std::array<FlowchartSize, 3> labels{{{48.0, 20.0}, {64.0, 20.0}, {32.0, 20.0}}};
    const std::array<FlowchartSize, 3> cardinalities{{{24.0, 16.0}, {24.0, 16.0}, {24.0, 16.0}}};
    NativeFlowchartLayout layout;
    layout.Begin(graph, nodes, labels, cardinalities, cardinalities);
    const auto plan = FlowchartLayoutTests::Complete(layout, Require);
    Require(plan && plan->issue == FlowchartLayoutIssue::None, "the supplied ER fan remains a native diagram");
    FlowchartLayoutTests::Invariants(*plan, Require);
    for (std::size_t i = 0u; i < plan->edges.size(); ++i)
    {
        const auto& edge = plan->edges[i];
        for (const auto& node : plan->nodes)
            Require(! overlaps(edge.label, node.bounds), "ER relationship text clears every entity");
        for (std::size_t j = 0u; j < plan->edges.size(); ++j)
        {
            const auto& other = plan->edges[j];
            Require((i == j || ! overlaps(edge.label, other.label)) && ! overlaps(edge.label, other.fromCardinality) &&
                        ! overlaps(edge.label, other.toCardinality),
                    "relationship labels and endpoint cardinalities have separate rectangles");
        }
    }
}
void TestNativeFlowchartLayoutIndependentCorpusAndRouting()
{
    FlowchartLayoutTests::Corpus(Require);
    FlowchartLayoutTests::CrossingReduction(Require);
    FlowchartLayoutTests::LayeredFlowcharts(Require);
    FlowchartLayoutTests::StraightSharedPorts(Require);
}
void TestNativeSequenceActorsNotesNumbersAndDefaultDirection()
{
    using namespace DxUi::RichText::Detail;
    const std::wstring source = L"sequenceDiagram\r\nactor\tWriter\tas\tNotebook author\r\nparticipant App as Draft editor\r\n"
                                L"autonumber\r\nNote left of Writer: Draft ready\r\nWriter->App: Save draft\r\n"
                                L"Note over App, Writer: One exact document\r\nApp-->Writer: Saved\r\n"
                                L"note right of App: Keep revision\r\nWriter-)Writer: Continue\r\n";
    const auto graph          = FlowchartLayoutTests::Graph(source);
    Require(graph && graph->outcome == FlowchartOutcome::Prepared && graph->source == source && ValidFlowchartModel(*graph),
            "extended sequence syntax publishes one admissible model with exact CRLF source");
    Require(graph->nodes.size() == 2u && graph->nodes[0u].sequenceActor && ! graph->nodes[1u].sequenceActor && graph->nodes[0u].label == L"Notebook author" &&
                graph->nodes[1u].label == L"Draft editor" && graph->edges.size() == 6u,
            "actor kind, aliases and chronological note/message records survive later endpoint lookups");
    Require(graph->edges[0u].sequenceNote == SequenceNotePlacement::Left && graph->edges[2u].sequenceNote == SequenceNotePlacement::Over &&
                graph->edges[4u].sequenceNote == SequenceNotePlacement::Right && graph->edges[2u].from == 1u && graph->edges[2u].to == 0u &&
                ! graph->edges[1u].arrow && ! graph->edges[3u].arrow && graph->edges[3u].style == FlowchartLineStyle::Dotted && graph->edges[5u].openArrow,
            "notes keep authored associations and unheaded/dotted/asynchronous messages stay distinct");
    Require(graph->sequenceAutonumber && graph->edges[1u].sequenceNumber == 1u && graph->edges[3u].sequenceNumber == 2u &&
                graph->edges[5u].sequenceNumber == 3u && graph->edges[0u].sequenceNumber == 0u && graph->edges[1u].label == L"Save draft" &&
                SequenceMessageText(graph->edges[1u]) == L"1. Save draft",
            "numbering counts messages rather than notes and never rewrites the authored label");
    const auto plan = FlowchartLayoutTests::Place(graph, Require);
    Require(plan && plan->issue == FlowchartLayoutIssue::None && plan->nodes.size() == 2u && plan->edges.size() == 6u,
            "extended sequence events have a complete bounded CPU layout");
    const auto center = [](const FlowchartRect& bounds) { return bounds.x + bounds.width / 2.0; };
    double previousBottom{};
    for (std::size_t index = 0u; index < graph->edges.size(); ++index)
    {
        const auto& placed = plan->edges[index];
        Require(placed.label.y >= previousBottom && placed.label.x >= 0.0 && placed.label.x + placed.label.width <= plan->extent.width &&
                    placed.label.y + placed.label.height <= plan->extent.height,
                "timeline labels remain chronological, finite and inside the published extent");
        if (graph->edges[index].sequenceNote != SequenceNotePlacement::None)
        {
            Require(placed.sequenceNote && ! placed.hasArrow && placed.path[0u].x < placed.label.x && placed.path[0u].y < placed.label.y &&
                        placed.path[1u].x > placed.label.x + placed.label.width && placed.path[1u].y > placed.label.y + placed.label.height,
                    "a note is a padded frame enclosing its actual text, without a connecting route");
            previousBottom = placed.path[1u].y;
        }
        else
        {
            Require(! placed.sequenceNote && placed.hasArrow == graph->edges[index].arrow, "message geometry preserves the authored arrowhead kind");
            previousBottom = placed.path.back().y;
        }
    }
    Require(plan->edges[0u].path[1u].x < center(plan->nodes[0u].bounds) && plan->edges[4u].path[0u].x > center(plan->nodes[1u].bounds) &&
                plan->edges[2u].path[0u].x < center(plan->nodes[0u].bounds) && plan->edges[2u].path[1u].x > center(plan->nodes[1u].bounds) &&
                plan->nodes[0u].label.y >= plan->nodes[0u].bounds.y + NativeFlowchartLayout::SequenceActorHeight,
            "left/right/spanning notes and actor text use independent placement oracles");
    for (const std::wstring_view header : {L"flowchart", L"graph", L"flowchart\t"})
    {
        const auto body   = std::wstring(header) + L"\nFirst --> Second\n";
        const auto flow   = FlowchartLayoutTests::Graph(body);
        const auto layout = FlowchartLayoutTests::Place(flow, Require);
        Require(flow->outcome == FlowchartOutcome::Prepared && flow->direction == FlowchartDirection::TopBottom && flow->source == body && layout &&
                    layout->issue == FlowchartLayoutIssue::None && layout->nodes[0u].bounds.y < layout->nodes[1u].bounds.y,
                "directionless flowchart headers follow the pinned grammar's top-to-bottom default");
    }
    for (const auto invalid : {L"sequenceDiagram\nautonumber 10 5\nA->>B: x\n",
                               L"sequenceDiagram\nNote beside A: x\n",
                               L"sequenceDiagram\nNote left of A,B: x\n",
                               L"sequenceDiagram\nNote over A,B: \n",
                               L"sequenceDiagram\nactivate A\nA->>B: x\n",
                               L"sequenceDiagram\nloop test\nA->>B: x\nend\n"})
    {
        const auto rejected = FlowchartLayoutTests::Graph(invalid);
        Require(rejected->outcome != FlowchartOutcome::Prepared && rejected->source == invalid && rejected->nodes.empty() && rejected->edges.empty(),
                "excluded and malformed extensions keep exact source without exposing partial timeline records");
    }
    for (unsigned variant = 0u; variant < 5u; ++variant)
    {
        auto invalid = std::make_shared<FlowchartModel>(*graph);
        if (variant == 0u)
            invalid->edges[0u].sequenceNote = static_cast<SequenceNotePlacement>(255u);
        else if (variant == 1u)
            invalid->edges[0u].sequenceNumber = 1u;
        else if (variant == 2u)
            invalid->edges[1u].sequenceNumber = 3u;
        else if (variant == 3u)
            invalid->edges[1u].openArrow = true;
        else
            invalid->family = NativeDiagramFamily::Flowchart;
        Require(! ValidFlowchartModel(*invalid), "shared model admission rejects forged note, numbering, arrow and cross-family state");
    }
}
void TestNativeFlowchartLayoutAdmissionAndCancellation()
{
    FlowchartLayoutTests::Admission(Require);
}
void TestNativeFlowchartGrammarAndGraphValues()
{
    using namespace NativeFlowchartTests;
    NativeFlowchartParser parser;
    for (const auto& scenario : scenarios)
    {
        parser.Begin(scenario.source, 1u);
        CheckModel(*Complete(parser), scenario, Require);
    }
    parser.Begin(L"graph LR;A-->B((second));B-->A;A-->|yes|A", 2u);
    const auto model = Complete(parser);
    Require(model->nodes[1u].shape == FlowchartShape::Circle && model->edges[1u].from == 1u && model->edges[1u].to == 0u && model->edges[2u].from == 0u &&
                model->edges[2u].to == 0u && model->edges[2u].label == L"yes" && model->edges[2u].arrow,
            "native graph retains circle declaration, cycle/back-edge, self-loop, arrow and edge label");
    parser.Begin(L"graph TB;A[\"a\\n\u03b2\"];A --- B", 3u);
    const auto second = Complete(parser);
    Require(second->nodes[0u].label == L"a\n\u03b2" && ! second->edges[0u].arrow && model->revision == 2u,
            "escaped Unicode labels and line edges do not mutate held native graphs");
    parser.Begin(L"graph TD;A-->|yes%%keep|B", 4u);
    Require(Complete(parser)->edges[0u].label == L"yes%%keep", "comment markers inside a plain edge label remain literal label text");
}
void TestNativeFlowchartPinnedIndependentCorpus()
{
    NativeFlowchartTests::CheckOriginalCorpus(Require);
}
void TestNativeFlowchartSchedulingAndAtomicAdmission()
{
    using namespace NativeFlowchartTests;
    NativeFlowchartParser parser;
    Require(parser.Advance().status == MarkdownPreparationStatus::Idle, "native graph starts idle");
    parser.Begin(L"graph TB;A", 1u);
    const auto old      = Complete(parser);
    std::wstring caller = L"graph LR;A[latest]-->B";
    parser.Begin(caller, 2u);
    caller.assign(L"caller buffer changed");
    Require(parser.Advance(0u).workUnits == 0u && parser.Published() == old, "zero budget does not publish or scan native graphs");
    const auto first = parser.Advance(3u);
    parser.Begin(L"graph LR;A[latest]-->B", 2u);
    std::size_t total = first.workUnits;
    while (parser.HasPendingPreparation())
        total += parser.Advance(1u).workUnits;
    const auto held = parser.Published();
    Require(total <= held->source.size() + 1u && held->source == L"graph LR;A[latest]-->B", "identical pending native requests coalesce and own caller data");
    parser.Begin(held->source, held->revision);
    Require(! parser.HasPendingPreparation() && parser.Published() == held, "identical completed native request reuses immutable graph");
    parser.Begin(L"graph TB;C", 3u);
    Require(parser.Begin(std::wstring(1u, 0xd800), 4u) == FlowchartAdmission::InvalidSource, "native graph rejects unpaired surrogate");
    Require(parser.Begin(std::wstring(Document::MaximumUnits + 1u, L'x'), 4u) == FlowchartAdmission::CapacityExceeded,
            "native graph rejects unbounded source before copying");
    Require(Complete(parser)->source == L"graph TB;C", "failed native Begin preserves the previous pending request");
    parser.Begin(L"graph TB;D", 3u);
    parser.Advance(2u);
    parser.Cancel();
    Require(! parser.HasPendingPreparation() && parser.Published()->source == L"graph TB;C", "native graph cancellation retires staging only");
    parser.Begin(L"graph TB;D", 3u);
    Require(Complete(parser)->source == L"graph TB;D" && held->source.find(L"latest") != std::wstring::npos,
            "equal numeric revision cannot alias another native body or mutate held readers");
    parser.Clear();
    Require(! parser.Published() && parser.Advance().status == MarkdownPreparationStatus::Idle, "native graph Clear releases parser ownership");
}
void TestNativeFlowchartCapacityBeforeGeneratedAllocation()
{
    using namespace NativeFlowchartTests;
    const auto check = [](const std::wstring& source, FlowchartIssue issue)
    {
        NativeFlowchartParser parser;
        parser.Begin(source, 1u);
        const auto model = Complete(parser, 7u);
        Require(model->source == source && model->outcome == FlowchartOutcome::Capacity && model->diagnostic.issue == issue && model->nodes.empty() &&
                    model->edges.empty(),
                "native graph capacity is explicit, source-exact and never a partially prepared graph");
    };
    check(std::wstring(NativeFlowchartParser::MaximumSourceUnits + 1u, L' '), FlowchartIssue::SourceCapacity);
    check(L"graph TD;" + std::wstring(NativeFlowchartParser::MaximumIdentifierUnits + 1u, L'a'), FlowchartIssue::IdentifierCapacity);
    check(L"graph TD;A[\"" + std::wstring(NativeFlowchartParser::MaximumLabelUnits + 1u, L'a') + L"\"]", FlowchartIssue::LabelCapacity);
    std::wstring nodes = L"graph TD;";
    for (std::size_t i = 0u; i <= NativeFlowchartParser::MaximumNodes; ++i)
        nodes += L"N" + std::to_wstring(i) + L";";
    check(nodes, FlowchartIssue::NodeCapacity);
    std::wstring edges = L"graph TD;A";
    for (std::size_t i = 0u; i <= NativeFlowchartParser::MaximumEdges; ++i)
        edges += L"-->A";
    check(edges, FlowchartIssue::EdgeCapacity);
    std::wstring statements = L"graph TD;";
    for (std::size_t i = 0u; i < NativeFlowchartParser::MaximumStatements; ++i)
        statements += L"A;";
    check(statements, FlowchartIssue::StatementCapacity);
    NativeFlowchartParser parser;
    auto boundary = L"graph TD;A[\"" + std::wstring(NativeFlowchartParser::MaximumLabelUnits, L'a') + L"\"];";
    boundary.resize(NativeFlowchartParser::MaximumSourceUnits, L' ');
    parser.Begin(boundary, 1u);
    Require(Complete(parser, 1u)->outcome == FlowchartOutcome::Prepared &&
                parser.Published()->nodes[0u].label.size() == NativeFlowchartParser::MaximumLabelUnits,
            "exact native source/label boundaries remain admitted");
}
void TestLosslessMarkdownSchedulingCancellationAndIdentity()
{
    MarkdownParser parser;
    Require(parser.Advance().status == MarkdownPreparationStatus::Idle, "default parser is idle");
    std::wstring borrowed = L"owned source";
    parser.Begin(borrowed, 0u);
    borrowed.assign(L"caller changed input");
    Require(CompleteMarkdown(parser)->Source() == L"owned source", "Begin owns source independently of the caller's mutable buffer");
    parser.Begin(L"old", 1u);
    const auto old = CompleteMarkdown(parser);
    const std::wstring latest(Document::MaximumUnits, L'&');
    parser.Begin(latest, 2u);
    Require(parser.Advance(0u).workUnits == 0u && parser.Published() == old, "zero budget cannot publish or consume work");
    const auto first = parser.Advance(3u);
    parser.Begin(latest, 2u);
    std::size_t total = first.workUnits;
    while (parser.HasPendingPreparation())
        total += parser.Advance(17u).workUnits;
    Require(total <= latest.size() * 16u + 32u && parser.Published()->Source() == latest,
            "same pending request coalesces without restarting or quadratic hostile ampersand scans");
    const auto published = parser.Published();
    parser.Begin(latest, 2u);
    Require(! parser.HasPendingPreparation() && parser.Published() == published, "same completed request retains immutable identity");
    parser.Begin(L"pending", 3u);
    parser.Advance(1u);
    Require(parser.TryBegin(std::wstring(1u, 0xd800), 3u) == MarkdownResult::InvalidSource, "malformed UTF-16 request rejected");
    Require(parser.TryBegin(std::wstring(Document::MaximumUnits + 1u, L'x'), 3u) == MarkdownResult::CapacityExceeded, "oversized request rejected");
    Require(parser.TryBegin(L"pending", 3u, static_cast<MarkdownProfile>(99)) == MarkdownResult::InvalidProfile, "unknown profile rejected");
    Require(parser.HasPendingPreparation() && CompleteMarkdown(parser)->Source() == L"pending", "invalid Begin preserves the previous pending request");
    parser.Begin(L"new same revision", 3u);
    Require(CompleteMarkdown(parser)->Source() == L"new same revision", "equal numeric revision cannot alias different source");
    parser.Begin(L"new same revision", 3u, MarkdownProfile::Gfm029);
    Require(CompleteMarkdown(parser)->Profile() == MarkdownProfile::Gfm029, "profile changes cannot reuse another grammar result");
    parser.Begin(L"cancel", 4u);
    parser.Cancel();
    Require(! parser.HasPendingPreparation() && parser.Published()->Revision() == 3u, "cancellation discards staging only");
    MarkdownParser moved(std::move(parser));
    Require(moved.Published()->Revision() == 3u && old->Source() == L"old", "parser moves and later revisions never mutate held syntax");
    moved.Clear();
    Require(! moved.Published() && moved.Advance().status == MarkdownPreparationStatus::Idle, "clear returns parser to idle");
}

void TestMarkdownParserAdoptsExactParsedSnapshot()
{
    using namespace DxUi::RichText;
    const std::wstring text = L"# Heading\r\n\r\nA **strong** [link](https://example.test) &amp; text\n\n"
                              L"| A | B |\n| --- | --- |\n| x | y |\n\n"
                              L"- [x] task\n\n<div>raw HTML</div>\n\n[^note]: footnote\n\nref [^note]\n";
    Document sourceDocument(text);
    const auto source = sourceDocument.Snapshot();
    MarkdownParser ownerParser;
    ownerParser.Begin(source, 11u, MarkdownProfile::RichMarkdown);
    auto original = CompleteMarkdown(ownerParser, 3u);
    Require(original && original->Revision() == 11u && original->Profile() == MarkdownProfile::RichMarkdown,
            "source parser publishes the expected exact profile");
    Require(std::ranges::any_of(original->Lexemes(), [](const auto& value) { return value.kind == MarkdownLexemeKind::CharacterReference; }) &&
                std::ranges::any_of(original->Blocks(), [](const auto& value) { return value.kind == MarkdownBlockKind::Table; }) &&
                std::ranges::any_of(original->Blocks(), [](const auto& value) { return value.kind == MarkdownBlockKind::HtmlBlock; }) &&
                std::ranges::any_of(original->Nodes(), [](const auto& value) { return value.task == MarkdownTask::Checked; }) &&
                ! original->Footnotes().empty(),
            "fixture exercises character references, GFM tables/tasks, raw HTML and footnotes");

    MarkdownParser target;
    target.Begin(L"pending target request", 1u);
    target.Advance(1u);
    Require(target.HasPendingPreparation(), "target starts with an independent staged request");
    Require(! target.TryAdoptParsedSnapshot(source, 77u, original, MarkdownProfile::Gfm029) && target.HasPendingPreparation(),
            "profile mismatch refuses without replacing the target request");
    auto otherText = text;
    otherText.replace(otherText.find(L"[^note]"), 7u, L"[^notf]");
    Document otherDocument(otherText);
    Require(! target.TryAdoptParsedSnapshot(otherDocument.Snapshot(), 77u, original, MarkdownProfile::RichMarkdown),
            "same-length but different source refuses adoption");
    Require(! target.TryAdoptParsedSnapshot(source, 77u, original, MarkdownProfile::RichMarkdown, MarkdownExtensions::None),
            "extension mismatch refuses adoption");
    Require(target.HasPendingPreparation(), "all refused adoptions preserve pending work");

    MarkdownParser regionParser;
    regionParser.BeginSourceRegion(source, 19u, MarkdownSourceRegion{{0u, text.size()}, 91u}, MarkdownProfile::RichMarkdown);
    auto regionSyntax = CompleteMarkdown(regionParser, 3u);
    Require(regionSyntax && ! target.TryAdoptParsedSnapshot(source, 77u, regionSyntax, MarkdownProfile::RichMarkdown),
            "a source-region parse is not canonical even when its current resolved region is absent");

    Require(target.TryAdoptParsedSnapshot(source, 77u, original, MarkdownProfile::RichMarkdown), "exact complete parse is adopted");
    const auto adopted = target.Published();
    Require(adopted && adopted != original && ! target.HasPendingPreparation(), "adoption publishes a local wrapper and retires staged target work");
    Require(adopted->Revision() == 77u &&
                std::pair{adopted->DocumentIdentity(), adopted->Nodes().front().identity} !=
                    std::pair{original->DocumentIdentity(), original->Nodes().front().identity} &&
                adopted->Source() == original->Source() && adopted->Profile() == original->Profile() && adopted->Extensions() == original->Extensions() &&
                ! adopted->SourceRegion() && adopted->SourceRegionNode() == MarkdownNoNode,
            "wrapper binds the target revision and a distinct document identity without changing the parse contract");
    // The wrapper reads the original parse's storage (every collection of it), not a copy.
    Require(DxUi::RichText::Detail::MarkdownSyntaxAccess::ParsedStorage(*adopted) == original.get() &&
                adopted->BlockStatistics().prefixInspectionUnits == original->BlockStatistics().prefixInspectionUnits,
            "all immutable parse collections and statistics directly reuse canonical storage");
    std::wstring adoptedSlice(0u, L' '), originalSlice(0u, L' ');
    Require(! original->FootnoteReferences().empty(), "the adopted fixture has footnote references");
    const auto adoptedReference  = adopted->FootnoteReferenceFor(original->FootnoteReferences().front().inlineNode);
    const auto originalReference = original->FootnoteReferenceFor(original->FootnoteReferences().front().inlineNode);
    Require(adopted->Slice({0u, 9u}, adoptedSlice) == original->Slice({0u, 9u}, originalSlice) && adopted->LexemeValue(0u) == original->LexemeValue(0u) &&
                adopted->LexemeSourceAnchor(0u, 0u) == original->LexemeSourceAnchor(0u, 0u) && adoptedReference && originalReference &&
                adoptedReference->inlineNode == originalReference->inlineNode && adoptedReference->footnote == originalReference->footnote &&
                adoptedReference->occurrence == originalReference->occurrence,
            "source-backed helper accessors preserve exact behavior and owner pointers");
    const auto publication = adopted;
    Require(target.TryAdoptParsedSnapshot(source, 77u, original, MarkdownProfile::RichMarkdown) && target.Published() == publication,
            "repeated identical adoption keeps the same wrapper publication");
    target.Begin(L"superseded pending request", 78u, MarkdownProfile::RichMarkdown);
    target.Advance(1u);
    Require(target.HasPendingPreparation(), "a different request can be staged behind the adopted publication");
    Require(target.TryAdoptParsedSnapshot(source, 77u, original, MarkdownProfile::RichMarkdown) && target.Published() == publication &&
                ! target.HasPendingPreparation(),
            "reasserting the current adopted snapshot discards superseded pending work without replacing publication");
    ownerParser.Clear();
    original.reset();
    Require(target.Published()->Source() == text && target.Published()->Nodes().size() > 1u,
            "the wrapper retains its single parsed-data owner after the source parser retires");

    MarkdownParser secondTarget;
    Require(secondTarget.TryAdoptParsedSnapshot(source, 88u, adopted, MarkdownProfile::RichMarkdown) &&
                DxUi::RichText::Detail::MarkdownSyntaxAccess::ParsedStorage(*secondTarget.Published()) ==
                    DxUi::RichText::Detail::MarkdownSyntaxAccess::ParsedStorage(*adopted),
            "adopting an existing wrapper keeps one direct canonical storage owner rather than building an owner chain");

    target.Begin(L"cancelled post-adoption request", 78u);
    target.Advance(1u);
    target.Cancel();
    MarkdownParser movedTarget(std::move(target));
    movedTarget.Begin(L"next independent parse", 79u);
    auto next = CompleteMarkdown(movedTarget, 1u);
    Require(next && std::pair{next->DocumentIdentity(), next->Nodes().front().identity} !=
                        std::pair{adopted->DocumentIdentity(), adopted->Nodes().front().identity},
            "first ordinary parse after adoption starts a fresh document/node identity pair");
    movedTarget.Begin(L"next independent edit", 80u);
    auto later = CompleteMarkdown(movedTarget, 1u);
    Require(later->DocumentIdentity() == next->DocumentIdentity(), "subsequent ordinary revisions retain the new parser identity");

    Document emptyDocument;
    MarkdownParser emptyOwner, emptyTarget;
    emptyOwner.Begin(emptyDocument.Snapshot(), 1u);
    auto emptySyntax = CompleteMarkdown(emptyOwner);
    Require(emptyTarget.TryAdoptParsedSnapshot(emptyDocument.Snapshot(), 2u, emptySyntax, MarkdownProfile::CommonMark0312) &&
                emptyTarget.Published()->Source().empty() &&
                DxUi::RichText::Detail::MarkdownSyntaxAccess::ParsedStorage(*emptyTarget.Published()) == emptySyntax.get(),
            "valid empty snapshots adopt a completed canonical empty parse");
    const std::weak_ptr<const MarkdownSyntax> weakOwner = emptySyntax;
    emptyOwner.Clear();
    emptySyntax.reset();
    Require(! weakOwner.expired(), "adopted wrapper retains its original empty parse");
    emptyTarget.Clear();
    Require(weakOwner.expired() && ! emptyTarget.Published(), "clearing the final wrapper releases canonical parsed storage");
}
void TestLosslessMarkdownGlobalNodeAdmissionAndCooperativePadding()
{
    MarkdownCapacityTests::ParserBounds(Require);
    MarkdownCapacityTests::AutolinkSuffixes(Require);
    MarkdownCapacityTests::DisplayBlockInterruption(Require);
    MarkdownCapacityTests::InlineScanBudgets(Require);
    MarkdownCapacityTests::TableReferenceBudgets(Require);
}
void TestRichMarkdownInlineExtensions()
{
    MarkdownParser parser;
    constexpr std::wstring_view input = L"==highlight== ++insert++ ^high^ ~low~ ~~strike~~";
    parser.Begin(input, 1u, MarkdownProfile::RichMarkdown);
    const auto rich = CompleteMarkdown(parser, 1u);
    CheckInlineForest(*rich);
    Require(MarkdownHtmlTests::Html(*rich) == L"<p><mark>highlight</mark> <ins>insert</ins> <sup>high</sup> <sub>low</sub> <del>strike</del></p>\n",
            "RichMarkdown parses each extension delimiter and preserves GFM strike");
    parser.Begin(input, 2u, MarkdownProfile::Gfm029);
    const auto gfm = CompleteMarkdown(parser, 1u);
    Require(MarkdownHtmlTests::Html(*gfm) == L"<p>==highlight== ++insert++ ^high^ ~low~ <del>strike</del></p>\n",
            "GFM keeps RichMarkdown-only delimiters literal");
    parser.Begin(input, 3u, MarkdownProfile::RichMarkdown, MarkdownExtensions::All);
    const auto disabled = CompleteMarkdown(parser, 1u);
    Require(MarkdownHtmlTests::Html(*disabled) == MarkdownHtmlTests::Html(*gfm), "explicit extension mask can disable all four new delimiters");
    parser.Begin(L"==**bold**== [++label++](dest) `^literal^`", 4u, MarkdownProfile::RichMarkdown);
    const auto nested = CompleteMarkdown(parser, 1u);
    CheckInlineForest(*nested);
    Require(MarkdownHtmlTests::Html(*nested) == L"<p><mark><strong>bold</strong></mark> <a href=\"dest\"><ins>label</ins></a> <code>^literal^</code></p>\n",
            "extension nesting respects Markdown link and code ownership");
    Require(parser.TryBegin(input, 5u, MarkdownProfile::Gfm029, MarkdownExtensions::Highlight) == MarkdownResult::InvalidProfile,
            "RichMarkdown delimiter flags cannot change GFM parsing");
}
void TestRichMarkdownWikiLinks()
{
    MarkdownParser parser;
    constexpr std::wstring_view source = L"[[Folder/Page|alias]] ![[image.png]]";
    parser.Begin(source, 1u, MarkdownProfile::RichMarkdown);
    const auto rich = CompleteMarkdown(parser, 1u);
    CheckInlineForest(*rich);
    const auto link  = std::ranges::find_if(rich->Inlines(), [](const auto& node) { return node.kind == MarkdownInlineKind::Link && node.wiki; });
    const auto image = std::ranges::find_if(rich->Inlines(), [](const auto& node) { return node.kind == MarkdownInlineKind::Image && node.wiki; });
    Require(link != rich->Inlines().end() && link->destination == L"Folder/Page" && rich->SliceInBlock(link->source) == L"[[Folder/Page|alias]]" &&
                image != rich->Inlines().end() && image->destination == L"image.png" && rich->SliceInBlock(image->source) == L"![[image.png]]",
            "wiki objects preserve unresolved targets and exact source envelopes");
    Require(MarkdownHtmlTests::Html(*rich) == L"<p><a href=\"Folder/Page\">alias</a> <img src=\"image.png\" alt=\"image.png\" /></p>\n",
            "wiki aliases and embedded alternatives project independently from targets");
    parser.Begin(source, 2u, MarkdownProfile::Gfm029);
    const auto gfm = CompleteMarkdown(parser, 1u);
    Require(std::ranges::none_of(gfm->Inlines(), [](const auto& node) { return node.wiki; }), "GFM never enables wiki syntax");
    parser.Begin(source, 3u, MarkdownProfile::RichMarkdown, MarkdownExtensions::All);
    const auto disabled = CompleteMarkdown(parser, 1u);
    Require(std::ranges::none_of(disabled->Inlines(), [](const auto& node) { return node.wiki; }), "explicit earlier extension mask disables wiki syntax");
    parser.Begin(L"[[bad||alias]] [[unterminated `[[code]]`", 4u, MarkdownProfile::RichMarkdown);
    const auto malformed = CompleteMarkdown(parser, 1u);
    Require(std::ranges::none_of(malformed->Inlines(), [](const auto& node) { return node.wiki; }), "malformed and code-owned wiki candidates remain literal");
    std::wstring adversarial(0u, L' ');
    for (unsigned i = 0u; i < 5000u; ++i)
        adversarial += L"[[x";
    parser.Begin(adversarial, 5u, MarkdownProfile::RichMarkdown);
    const auto bounded = CompleteMarkdown(parser, 1024u);
    Require(bounded->InlineStatistics().wikiInspectionUnits <= adversarial.size() * 8u &&
                std::ranges::none_of(bounded->Inlines(), [](const auto& node) { return node.wiki; }),
            "many unmatched wiki openers have linearly bounded inspected work");
    parser.Begin(adversarial, 6u, MarkdownProfile::RichMarkdown);
    static_cast<void>(parser.Advance(4u));
    parser.Begin(L"[[target]]", 7u, MarkdownProfile::RichMarkdown);
    const auto restarted = CompleteMarkdown(parser, 1u);
    Require(std::ranges::any_of(restarted->Inlines(), [](const auto& node) { return node.wiki && node.destination == L"target"; }),
            "superseded wiki scan clears its cached closer state");
    parser.Begin(L"[[A]][[B]] `[[hidden]]`", 8u, MarkdownProfile::RichMarkdown);
    const auto adjacent = CompleteMarkdown(parser, 1u);
    Require(std::ranges::count_if(adjacent->Inlines(), [](const auto& node) { return node.wiki; }) == 2,
            "adjacent wiki objects each own their closer and code remains opaque");
}
} // namespace

void TestLosslessMarkdownCorrelationSourceReadBudget()
{
    MarkdownSourceCorrelationTests::Reads(Require);
}
void TestLosslessMarkdownCorrelationSnapshotIdentity()
{
    MarkdownSourceCorrelationTests::ParserIdentities(Require);
    MarkdownSourceCorrelationTests::LexicalEdits(Require);
    MarkdownSourceCorrelationTests::ClosedRootDifferential(Require);
    MarkdownSourceCorrelationTests::ClosedRootCancellation(Require);
}
// W7.2: front-matter validation is skipped exactly when the edit lies past the closed fence and neither creates nor
// destroys it; every other edit validates again. Each publication equals a fresh parse, diagnostics included.
void TestMarkdownParseReuseFrontMatterValidation()
{
    struct Case
    {
        std::wstring_view source, find;
        std::size_t offset, erase;
        std::wstring_view insert;
        std::uint64_t validations, reused;
        const char* what;
    };
    const Case cases[] = {
        {L"---\nkey: 1\nkey: 2\n---\n\nBody text\n\nMore\n", L"Body", 4u, 0u, L"x", 0u, 1u, "prose edit past an invalid YAML fence"},
        {L"---\nkey: 1\n---\n\nBody text\n", L"---\n\nBody", 4u, 0u, L"Line\n", 0u, 1u, "insert at the start of the line after the closing fence"},
        {L"---\ntitle: a\n---\n# Heading\n\nBody\n", L"Heading", 7u, 0u, L"s", 0u, 1u, "heading directly after the fence, no blank line"},
        {L"+++\ntitle = \"a\"\nbad = \n+++\n\nBody\n", L"Body", 0u, 0u, L"x", 0u, 1u, "prose edit past an invalid TOML fence"},
        {L"---\r\ntitle: a\r\n---\r\n\r\nBody\r\n", L"Body", 2u, 0u, L"x", 0u, 1u, "CRLF prose edit"},
        {L"title: a\n---\n\nBody\n", L"title", 0u, 0u, L"---\n", 1u, 0u, "an opening fence typed at document start creates front matter"},
        {L"---\ntitle: a\n\nBody\n", L"Body", 0u, 0u, L"---\n", 1u, 0u, "a closing fence typed after an unclosed envelope"},
        {L"---\ntitle: a\n---\n\nBody\n", L"---\ntitle", 0u, 1u, L"", 0u, 0u, "deleting a unit of the opening fence destroys front matter"},
        {L"---\ntitle: a\n---\n\nBody\n", L"---\n\nBody", 0u, 1u, L"", 0u, 0u, "deleting a unit of the closing fence unclosed the envelope"},
        {L"---\ntitle: a\n---\n\nBody\n", L"title", 0u, 0u, L"x", 1u, 0u, "an edit inside the envelope validates again"},
        {L"---\ntitle: a\n---", L"---", 16u, 0u, L"\n\nBody", 1u, 0u, "text appended to a closing fence at document end changes its line"},
        {L"---\rtitle: a\r---\rBody", L"Body", 0u, 0u, L"\n", 1u, 0u, "LF after a CR-terminated closing fence joins its line ending"},
        {L"---\ntitle: a\n---\n\nBody\n", L"---", 0u, 0u, L"x", 0u, 0u, "a unit typed before the fence destroys front matter"},
        {L"---\ntitle: a\n---\n\n[r]: /a\n\nUse [r]\n", L"/a", 1u, 0u, L"b", 0u, 1u, "a reference definition edit keeps the front-matter result"},
    };
    for (const auto& item : cases)
    {
        Document document(item.source);
        MarkdownParser tracked;
        tracked.Begin(document.Snapshot(), document.Revision(), MarkdownProfile::RichMarkdown);
        static_cast<void>(MarkdownParseReuseTests::Complete(tracked, Require));
        const auto at = std::wstring(item.source).find(item.find);
        Require(at != std::wstring::npos, "front-matter case finds its edit site");
        const auto position = at + item.offset;
        document.Replace(position, position + item.erase, item.insert, {position + item.insert.size(), position + item.insert.size()});
        MarkdownBlockStorageTests::PairingProbe probe;
        DxUi::Detail::WorkCounterScope scope;
        tracked.Begin(document.Snapshot(), document.Revision(), MarkdownProfile::RichMarkdown);
        const auto changed = MarkdownParseReuseTests::Complete(tracked, Require);
        const auto work    = scope.Delta().rich;
        const auto window  = probe.window;
        MarkdownParser fresh;
        fresh.Begin(document.Text(), document.Revision(), MarkdownProfile::RichMarkdown);
        const auto expected   = MarkdownParseReuseTests::Complete(fresh, Require);
        const auto difference = MarkdownParseReuseTests::FirstDifference(*changed, *expected);
        if (! difference.empty() || work.markdownFrontMatterValidations != item.validations || work.markdownFrontMatterValidationsReused != item.reused)
            std::cout << std::format("  front matter case '{}': difference '{}', validations {} (expected {}), reused {} (expected {})\n",
                                     item.what,
                                     difference,
                                     work.markdownFrontMatterValidations,
                                     item.validations,
                                     work.markdownFrontMatterValidationsReused,
                                     item.reused);
        Require(difference.empty(), "a front-matter edit publishes the tree and diagnostics of a full parse");
        Require(work.markdownFrontMatterValidations == item.validations, "front matter is validated exactly when its envelope may have changed");
        Require(work.markdownFrontMatterValidationsReused == item.reused, "an unchanged closed envelope carries its previous result");
    }
}
// W7.2: leaves outside the reparse window copy their inline forest while every link reference definition resolves as
// before; an edit that changes the definitions reparses every leaf (counted), and both equal a full parse.
void TestMarkdownParseReuseInlineReferences()
{
    struct Case
    {
        std::wstring_view find;
        std::size_t offset, erase;
        std::wstring_view insert;
        bool fullReparse;
        const char* what;
    };
    const std::wstring source = L"[ref]: /a \"T\"\n\nPara [ref] one *em*\n\nPara [two] two\n\n| a | b |\n| - | - |\n| [ref] | c |\n\n<div>\nraw\n</div>\n\n"
                                L"Para three with [[Wiki]] and $x$\n\nLast [^n] note\n\n[^n]: The note\n";
    const Case cases[]        = {
        {L"three", 5u, 0u, L"!", false, "prose edit"},
        {L"/a", 2u, 0u, L"b", true, "definition destination edited"},
        {L"\n\nPara three", 0u, 0u, L"\n\n[two]: /t", true, "definition added"},
        {L"[ref]: /a", 0u, 1u, L"", true, "definition destroyed"},
        // W7.1: a window parse is admitted only when the window defines exactly what it did, so a shadowed duplicate
        // definition (no change of resolution) now takes the full path, counted.
        {L"*em*", 4u, 0u, L"\n\n[ref]: /shadowed", true, "a later duplicate label changes no resolution"},
        {L"Last", 0u, 0u, L"x", false, "edit in a leaf with a footnote reference"},
    };
    for (const auto& item : cases)
    {
        Document document(source);
        MarkdownParser tracked;
        tracked.Begin(document.Snapshot(), document.Revision(), MarkdownProfile::RichMarkdown);
        const auto before   = MarkdownParseReuseTests::Complete(tracked, Require);
        const auto position = source.find(item.find) + item.offset;
        document.Replace(position, position + item.erase, item.insert, {position + item.insert.size(), position + item.insert.size()});
        MarkdownBlockStorageTests::PairingProbe probe;
        DxUi::Detail::WorkCounterScope scope;
        tracked.Begin(document.Snapshot(), document.Revision(), MarkdownProfile::RichMarkdown);
        const auto changed = MarkdownParseReuseTests::Complete(tracked, Require);
        const auto work    = scope.Delta().rich;
        const auto window  = probe.window;
        MarkdownParser fresh;
        fresh.Begin(document.Text(), document.Revision(), MarkdownProfile::RichMarkdown);
        const auto expected   = MarkdownParseReuseTests::Complete(fresh, Require);
        const auto difference = MarkdownParseReuseTests::FirstDifference(*changed, *expected);
        std::cout << std::format("  inline reuse case '{}': leaves parsed {}, full reparses {}{}\n",
                                 item.what,
                                 work.markdownInlineLeavesParsed,
                                 work.markdownInlineFullReparses,
                                 difference.empty() ? "" : ", difference " + difference);
        Require(difference.empty(), "an inline-reuse edit publishes the tree of a full parse");
        Require((work.markdownInlineFullReparses == 1u) == item.fullReparse, "only a change of reference resolution reparses every leaf");
        // W7.1: unchanged leaves are neither parsed nor copied: every block outside the window, with its inline forest, IS the
        // previous parse's block (by pointer).
        if (! item.fullReparse)
        {
            const auto outside = MarkdownBlockStorageTests::CheckOutsideWindow(*before, *changed, window);
            Require(outside.failure.empty() && outside.shared >= 3u && work.markdownInlineLeavesParsed <= 2u &&
                        DxUi::RichText::Detail::MarkdownSyntaxAccess::Blocks(*changed).size() >= 4u,
                    "unchanged leaves are shared with the previous parse, not parsed or copied");
        }
    }
}
// W7.2 review F1: a top-level block whose first line did not begin with nothing open (a paragraph left over after
// reference-definition extraction, a table whose header was a paragraph's last line) is never imported after the edit.
// Each case is one edit from a fresh parse, on the tracked and on the string path, against a full parse.
void TestMarkdownParseReuseDirectedCases()
{
    struct Case
    {
        std::wstring_view previous;
        std::size_t first, last;
        std::wstring_view insert;
        MarkdownProfile profile;
    };
    const Case cases[] = {
        {L"[a]: /u\n-\n", 0u, 7u, L"", MarkdownProfile::CommonMark0312},
        {L"[SS]: /shadow\n-", 0u, 13u, L"", MarkdownProfile::RichMarkdown},
        {L"[o]:-->\n-", 0u, 0u, L"<!--", MarkdownProfile::RichMarkdown},
        {L"[a]: /u\n-\n\nnext\n", 0u, 7u, L"", MarkdownProfile::RichMarkdown},
        {L"]\n[r]:n\n-|", 1u, 1u, L"\n", MarkdownProfile::Gfm029},
        {L"[x]:&\n-", 5u, 5u, L"\n", MarkdownProfile::Gfm029},
        {L"[r]:\"\n-", 5u, 5u, L"\n", MarkdownProfile::RichMarkdown},
        {L"[\u1E9E]:p\r-", 5u, 5u, L"\n", MarkdownProfile::CommonMark0312},
        {L"[^x]: n\n-", 1u, 7u, L"\n", MarkdownProfile::CommonMark0312},
        {L"a\nb|c\n-|-\n", 0u, 2u, L"", MarkdownProfile::Gfm029},
        {L"a\n[r]: /u\n-|-\n", 0u, 2u, L"", MarkdownProfile::Gfm029},
        {L"[a]: /u\n2. x\n", 7u, 7u, L"\n", MarkdownProfile::CommonMark0312},
        {L"Text\n\n[a]: /u\n---\n\nAfter\n", 4u, 4u, L"!", MarkdownProfile::CommonMark0312},
        {L"Text\n[a]: /u\n---\n\nAfter\n", 4u, 4u, L"\n", MarkdownProfile::CommonMark0312},
        {L"Intro\n[r]: /u\n-|-\n\nAfter\n", 5u, 5u, L"\n", MarkdownProfile::Gfm029},
        {L"[a]: /u\n<span>\n", 7u, 7u, L"\n", MarkdownProfile::CommonMark0312},
        {L"[a]: /u\n    code\n", 7u, 7u, L"\n", MarkdownProfile::CommonMark0312},
        {L"[a]: /u\n-\n", 7u, 7u, L"\n", MarkdownProfile::CommonMark0312},
        {L"Intro\n[a]: /u\n-|-\n\nnext\n", 5u, 5u, L"\n", MarkdownProfile::Gfm029},
        {L"[a]: /u\nPara\n===\n\nnext\n", 0u, 0u, L"x", MarkdownProfile::CommonMark0312},
        {L"[a]: /u\ntext\n\nnext [a]\n", 0u, 7u, L"[a]: /v", MarkdownProfile::CommonMark0312},
        {L"[a]: /u\n- x\n", 0u, 7u, L"", MarkdownProfile::CommonMark0312},
        {L"[a]: /u\n2. x\n", 0u, 7u, L"", MarkdownProfile::CommonMark0312},
        {L"[a]: /u\n    code\n", 0u, 7u, L"", MarkdownProfile::CommonMark0312},
        {L"[a]: /u\nb\n", 0u, 1u, L"", MarkdownProfile::CommonMark0312},
        {L"x\n\n[a]: /u\n===\n", 0u, 1u, L"y", MarkdownProfile::CommonMark0312},
        {L"intro\nhead | er\n--- | ---\ncell\n\nafter\n", 0u, 6u, L"", MarkdownProfile::Gfm029},
        // A block that began fresh but was still open at the next line (its last line became a table header).
        {L"```\n```\n\n\np\n    d\n-|", 8u, 8u, L"|", MarkdownProfile::RichMarkdown},
        {L"x\n\np\nhead\n-|\n", 0u, 1u, L"y", MarkdownProfile::Gfm029},
        // W7.1 window cuts: each edge of a stored block, blank lines removed and added, setext underlines, fences, lazy
        // lines, a table header after a definition paragraph, HTML blocks, front matter at offset 0, CR/LF joins across a
        // cut, an end without a final line break, and documents with no clean block at all.
        {L"a\n\nb\n\nc\n", 3u, 3u, L"x", MarkdownProfile::RichMarkdown},
        {L"a\n\nb\n\nc\n", 4u, 4u, L"x", MarkdownProfile::RichMarkdown},
        {L"a\n\nb\n\nc\n", 5u, 5u, L"x", MarkdownProfile::RichMarkdown},
        {L"a\n\nb\n\nc\n", 2u, 2u, L"x", MarkdownProfile::RichMarkdown},
        {L"a\n\nb\n\nc\n", 6u, 6u, L"x", MarkdownProfile::RichMarkdown},
        {L"a\n\nb\n\nc\n", 2u, 3u, L"", MarkdownProfile::RichMarkdown},
        {L"a\n\nb\n\nc\n", 1u, 1u, L"\n", MarkdownProfile::RichMarkdown},
        {L"Head\n\nx\n\nnext\n", 6u, 7u, L"===", MarkdownProfile::RichMarkdown},
        {L"Head\nx\n\nnext\n", 5u, 6u, L"===", MarkdownProfile::RichMarkdown},
        {L"Head\n===\n\nnext\n", 5u, 8u, L"", MarkdownProfile::RichMarkdown},
        {L"Head\n===\n\nnext\n", 5u, 8u, L"x", MarkdownProfile::RichMarkdown},
        {L"a\n\nb\n\nc\n\nd\n", 3u, 3u, L"```\n", MarkdownProfile::RichMarkdown},
        {L"a\n\n```\nb\n\nc\n\nd\n", 3u, 7u, L"", MarkdownProfile::RichMarkdown},
        {L"a\n\n```\nb\n\nc\n\nd\n", 10u, 10u, L"```\n", MarkdownProfile::RichMarkdown},
        {L"> a\nb\n\nc\n", 4u, 4u, L"x", MarkdownProfile::RichMarkdown},
        {L"> a\n\nb\n\nc\n", 4u, 5u, L"", MarkdownProfile::RichMarkdown},
        {L"- a\n\nb\n\nc\n", 5u, 5u, L"  ", MarkdownProfile::RichMarkdown},
        {L"[r]: /u\nh|h\n-|-\n\nx\n", 8u, 8u, L"g", MarkdownProfile::RichMarkdown},
        {L"[r]: /u\nh|h\n-|-\n\nx\n", 17u, 17u, L"y", MarkdownProfile::RichMarkdown},
        {L"x\n\n[r]: /u\nh|h\n\nz\n", 14u, 14u, L"-|-\n", MarkdownProfile::RichMarkdown},
        {L"a\n\nb\n\nc\n\nd\n", 3u, 3u, L"<div>\n", MarkdownProfile::RichMarkdown},
        {L"a\n\n<div>\nb\n\nc\n", 3u, 9u, L"", MarkdownProfile::RichMarkdown},
        {L"a\n\n<script>\nb\n\nc\n\nd\n", 15u, 15u, L"</script>\n", MarkdownProfile::RichMarkdown},
        {L"---\nk: v\n---\n\nb\n\nc\n", 5u, 5u, L"x", MarkdownProfile::RichMarkdown},
        {L"---\nk: v\n---\n\nb\n\nc\n", 15u, 15u, L"x", MarkdownProfile::RichMarkdown},
        {L"b\n\n---\nk: v\n---\n\nc\n", 0u, 3u, L"", MarkdownProfile::RichMarkdown},
        {L"---\nk: v\n---\n\nb\n", 0u, 0u, L"intro\n\n", MarkdownProfile::RichMarkdown},
        {L"a\n\nb\r\n\r\nc\n", 3u, 3u, L"\r", MarkdownProfile::RichMarkdown},
        {L"a\r\r\nb\r\n", 1u, 2u, L"", MarkdownProfile::RichMarkdown},
        {L"a\n\nb", 4u, 4u, L"c", MarkdownProfile::RichMarkdown},
        {L"a\n\nb", 4u, 4u, L"\n", MarkdownProfile::RichMarkdown},
        {L"a\n\nb", 3u, 4u, L"", MarkdownProfile::RichMarkdown},
        {L"a\n\nb\n", 5u, 5u, L"c", MarkdownProfile::RichMarkdown},
        {L"> a\n>\n> b\n>\n> c\n>\n> d", 9u, 9u, L"x", MarkdownProfile::RichMarkdown},
        {L"```\na\n\nb\n\nc\n\nd", 8u, 8u, L"x", MarkdownProfile::RichMarkdown},
        {L"- a\n\n  b\n\n  c\n\n- d\n", 12u, 12u, L"x", MarkdownProfile::RichMarkdown},
        {L"    a\n\n    b\n\n    c\n", 13u, 13u, L"x", MarkdownProfile::RichMarkdown},
        // W7.1 footnotes: references before and after their definition, a duplicate definition, an undefined reference, a
        // reference inside a definition, definitions inside and outside the window, labels changed by one unit or by case,
        // references made, broken and left intact next to an edit.
        {L"x[^a]\n\n[^a]: note\n\ny[^a]\n\nz\n", 13u, 13u, L"k", MarkdownProfile::RichMarkdown},
        {L"x[^a]\n\n[^a]: note\n\ny[^a]\n\nz\n", 1u, 1u, L"k", MarkdownProfile::RichMarkdown},
        {L"x[^a]\n\n[^a]: one\n\n[^a]: two\n\nz\n", 18u, 18u, L"k", MarkdownProfile::RichMarkdown},
        {L"x[^a]\n\n[^a]: one\n\n[^a]: two\n\nz\n", 7u, 7u, L"k", MarkdownProfile::RichMarkdown},
        {L"x[^b]\n\n[^a]: note\n\nz\n", 0u, 0u, L"k", MarkdownProfile::RichMarkdown},
        {L"x[^a]\n\n[^a]: see[^b]\n\n[^b]: inner\n\nz\n", 12u, 12u, L"k", MarkdownProfile::RichMarkdown},
        {L"x[^a]\n\n[^a]: see[^b]\n\n[^b]: inner\n\nz\n", 25u, 25u, L"k", MarkdownProfile::RichMarkdown},
        {L"x[^a] y[^b]\n\n[^a]: one\n\n[^b]: two\n\nz\n", 21u, 21u, L"k", MarkdownProfile::RichMarkdown},
        {L"x[^a]\n\n[^a]: note\n\nz\n", 9u, 10u, L"b", MarkdownProfile::RichMarkdown},
        {L"x[^a]\n\n[^a]: note\n\nz\n", 9u, 10u, L"A", MarkdownProfile::RichMarkdown},
        {L"x[^a]\n\n[^a]: note\n\nz\n", 3u, 4u, L"A", MarkdownProfile::RichMarkdown},
        {L"x[^a]\n\n[^a]: note\n\nz\n", 5u, 5u, L"k", MarkdownProfile::RichMarkdown},
        {L"x[^a]\n\n[^a]: note\n\nz\n", 1u, 1u, L"k", MarkdownProfile::RichMarkdown},
        {L"x[^a\n\n[^a]: note\n\nz\n", 4u, 4u, L"]", MarkdownProfile::RichMarkdown},
        {L"x[^a]\n\n[^a]: note\n\nz\n", 4u, 5u, L"", MarkdownProfile::RichMarkdown},
        {L"p\n\nx[^a]\n\nq\n\n[^a]: note\n\nz\n", 0u, 0u, L"k", MarkdownProfile::RichMarkdown},
        {L"p\n\nx[^a]\n\nq\n\n[^a]: note\n\nz\n", 18u, 18u, L"k", MarkdownProfile::RichMarkdown},
    };
    for (const auto& item : cases)
        for (const bool strings : {false, true})
        {
            Document document(item.previous);
            MarkdownParser parser;
            if (strings)
                parser.Begin(document.Text(), document.Revision(), item.profile);
            else
                parser.Begin(document.Snapshot(), document.Revision(), item.profile);
            static_cast<void>(MarkdownParseReuseTests::Complete(parser, Require));
            bool changed{};
            const bool applied = document.TryReplace(item.first, item.last, item.insert, {item.first, item.first}, changed) == SourceResult::Success && changed;
            if (! applied)
                std::cout << std::format(
                    "  directed reuse case \"{}\" [{}, {}) does not apply\n", MarkdownParseReuseTests::Escape(item.previous), item.first, item.last);
            Require(applied, "a directed reuse case applies its edit");
            if (strings)
                parser.Begin(document.Text(), document.Revision(), item.profile);
            else
                parser.Begin(document.Snapshot(), document.Revision(), item.profile);
            const auto changedSyntax = MarkdownParseReuseTests::Complete(parser, Require);
            MarkdownParser fresh;
            fresh.Begin(document.Text(), document.Revision(), item.profile);
            const auto expected   = MarkdownParseReuseTests::Complete(fresh, Require);
            const auto difference = MarkdownParseReuseTests::FirstDifference(*changedSyntax, *expected);
            if (! difference.empty())
                std::cout << std::format("  directed reuse case \"{}\" [{}, {}) \"{}\" ({}): {}\n",
                                         MarkdownParseReuseTests::Escape(item.previous),
                                         item.first,
                                         item.last,
                                         MarkdownParseReuseTests::Escape(item.insert),
                                         strings ? "strings" : "tracked",
                                         difference);
            Require(difference.empty(), "a block not begun with nothing open is parsed again, never imported");
        }
}
// W7.2 oracle: seeded edits (inserts, deletions, multi-line pastes, front matter pasted and broken, edits at document start
// and end) against a fresh full parse after every edit. At least 20,000 compared edits in Release. It runs as five tests,
// each a fixed share of the same seeds and edit counts (eleven seeded runs of the first generator, twelve of the second),
// so that no one test comes near the per-test deadline under ASan; together they compare exactly what the single test did.
struct ParseReuseOracleScale
{
    std::size_t scale{};
    std::uint64_t seedOffset{};
};
ParseReuseOracleScale ReadParseReuseOracleScale()
{
#ifdef _DEBUG
    std::size_t scale = 1u;
#else
    std::size_t scale = 10u;
#endif
    // A one-off long run multiplies the suite's bounded count (DXUI_MARKDOWN_REUSE_FUZZ_SCALE=N); the suite never sets it.
    char multiplier[16]{};
    std::size_t multiplierLength{};
    if (getenv_s(&multiplierLength, multiplier, "DXUI_MARKDOWN_REUSE_FUZZ_SCALE") == 0 && multiplierLength > 1u)
        scale *= (std::max)(std::size_t{1u}, static_cast<std::size_t>(std::strtoull(multiplier, nullptr, 10)));
    // ... and DXUI_MARKDOWN_REUSE_FUZZ_SEED=<hex> offsets every seed, for a run on fresh documents.
    std::uint64_t seedOffset = 0u;
    if (getenv_s(&multiplierLength, multiplier, "DXUI_MARKDOWN_REUSE_FUZZ_SEED") == 0 && multiplierLength > 1u)
        seedOffset = std::strtoull(multiplier, nullptr, 16);
    return {scale, seedOffset};
}
struct ParseReuseOracleRun
{
    MarkdownProfile profile;
    std::uint64_t seed;
    std::size_t edits; // per unit of scale
};
constexpr ParseReuseOracleRun kParseReuseOracleRuns[] = {
    {MarkdownProfile::RichMarkdown, 0x7202'0001u, 250u},
    {MarkdownProfile::RichMarkdown, 0x7202'0002u, 250u},
    {MarkdownProfile::RichMarkdown, 0x7202'0003u, 250u},
    {MarkdownProfile::RichMarkdown, 0x7202'0004u, 250u},
    {MarkdownProfile::RichMarkdown, 0x7202'0005u, 250u},
    {MarkdownProfile::RichMarkdown, 0x7202'0006u, 250u},
    {MarkdownProfile::RichMarkdown, 0x7202'0007u, 250u},
    {MarkdownProfile::RichMarkdown, 0x7202'0008u, 250u},
    {MarkdownProfile::Gfm029, 0x7202'0101u, 100u},
    {MarkdownProfile::Gfm029, 0x7202'0102u, 100u},
    {MarkdownProfile::CommonMark0312, 0x7202'0201u, 100u},
};
// The first generator's runs [first, last). The single test required 2,000 compared edits per 2,300 requested and coverage
// of every construct over all eleven runs; each part requires the same share of its own requests, and the coverage is
// required of each part that holds it: every construct in the RichMarkdown parts (front matter exists only there); in the
// other profiles' part, whose three runs close no fence at the suite's Debug scale, all but front matter and closed fences.
void RunParseReuseOraclePart(std::size_t first, std::size_t last, bool everyConstruct)
{
    const auto [scale, seedOffset] = ReadParseReuseOracleScale();
    MarkdownParseReuseTests::FuzzResult total;
    std::size_t requested = 0u;
    for (auto at = first; at < last; ++at)
    {
        const auto& run   = kParseReuseOracleRuns[at];
        const auto result = MarkdownParseReuseTests::RunEditFuzz(run.seed + seedOffset, run.edits * scale, run.profile, Require);
        requested += run.edits * scale;
        std::cout << std::format("  parse reuse fuzz seed 0x{:X} profile {}: {} edits compared ({} deletions, {} pastes, {} at start, {} at end); "
                                 "leaves parsed {}; full inline reparses {}; front matter validated {}, reused {}\n",
                                 run.seed,
                                 static_cast<unsigned>(run.profile),
                                 result.compared,
                                 result.deletions,
                                 result.pastes,
                                 result.atStart,
                                 result.atEnd,
                                 result.leavesParsed,
                                 result.inlineFullReparses,
                                 result.frontMatterValidated,
                                 result.frontMatterReused);
        total.compared += result.compared;
        total.deletions += result.deletions;
        total.pastes += result.pastes;
        total.atStart += result.atStart;
        total.atEnd += result.atEnd;
        total.inlineFullReparses += result.inlineFullReparses;
        total.frontMatterReused += result.frontMatterReused;
        total.frontMatterCreated += result.frontMatterCreated;
        total.frontMatterRemoved += result.frontMatterRemoved;
        total.fencesOpened += result.fencesOpened;
        total.fencesClosed += result.fencesClosed;
        total.referenceChanges += result.referenceChanges;
        total.lazyDocuments += result.lazyDocuments;
        total.setextChanges += result.setextChanges;
        total.windowParses += result.windowParses;
        total.wholeParses += result.wholeParses;
        total.footnoteEdits += result.footnoteEdits;
        total.footnoteWindowParses += result.footnoteWindowParses;
        total.footnoteWholeParses += result.footnoteWholeParses;
    }
    std::cout << std::format(
        "  parse reuse fuzz W7.1: {} window parses (blocks shared), {} whole-text parses; on documents with footnotes {} edits: {} window, {} whole\n",
        total.windowParses,
        total.wholeParses,
        total.footnoteEdits,
        total.footnoteWindowParses,
        total.footnoteWholeParses);
    std::cout << std::format("  parse reuse fuzz runs {} to {}: {} edits equal to a full parse; front matter created {}, removed {}; fences opened {}, "
                             "closed {}; reference resolution changes {}; edits on documents with lazy lines {}; setext changes {}\n",
                             first,
                             last - 1u,
                             total.compared,
                             total.frontMatterCreated,
                             total.frontMatterRemoved,
                             total.fencesOpened,
                             total.fencesClosed,
                             total.referenceChanges,
                             total.lazyDocuments,
                             total.setextChanges);
    Require(total.compared * 2300u >= requested * 2000u, "the oracle compares at least 2,000 of every 2,300 requested edits (20,000 in Release in all)");
    Require((! everyConstruct || (total.frontMatterCreated > 0u && total.frontMatterRemoved > 0u && total.fencesClosed > 0u)) && total.fencesOpened > 0u &&
                total.referenceChanges > 0u && total.lazyDocuments > 0u && total.setextChanges > 0u && total.atStart > 0u && total.atEnd > 0u &&
                total.deletions > 0u && total.pastes > 0u,
            "the oracle's edits cover front matter created and removed, fences opened and closed, reference changes and lazy lines");
}
// The second, independent source of documents and edits, seeds [first, last) of twelve (three profiles in turn).
void RunParseReuseOracleSecondGeneratorPart(std::uint64_t first, std::uint64_t last)
{
    const auto [scale, seedOffset] = ReadParseReuseOracleScale();
    std::size_t compared = 0u, undo = 0u, old = 0u;
    const MarkdownProfile profiles[] = {MarkdownProfile::RichMarkdown, MarkdownProfile::Gfm029, MarkdownProfile::CommonMark0312};
    for (auto seed = first; seed < last; ++seed)
    {
        const auto result = MarkdownParseReuseTests::RunSecondGeneratorFuzz(0x7202'A000u + seedOffset + seed, 100u * scale, profiles[seed % 3u], Require);
        compared += result.compared;
        undo += result.undoRedo;
        old += result.mixedOld;
    }
    std::cout << std::format("  parse reuse second-generator fuzz, seeds {} to {}: {} edits equal to a full parse (tracked, strings and mixed parsers; "
                             "{} undo or redo, {} old-snapshot parses)\n",
                             first,
                             last - 1u,
                             compared,
                             undo,
                             old);
    // The single test required 1,000 compared edits per 1,200 requested; each part requires the same share.
    Require(compared * 1200u >= (last - first) * 100u * scale * 1000u, "the second generator compares at least 1,000 of every 1,200 requested edits");
}
void TestMarkdownParseReuseOracleFuzzRichFirst()
{
    RunParseReuseOraclePart(0u, 4u, true);
}
void TestMarkdownParseReuseOracleFuzzRichSecond()
{
    RunParseReuseOraclePart(4u, 8u, true);
}
void TestMarkdownParseReuseOracleFuzzOtherProfiles()
{
    RunParseReuseOraclePart(8u, 11u, false);
}
void TestMarkdownParseReuseOracleFuzzSecondGeneratorFirst()
{
    RunParseReuseOracleSecondGeneratorPart(0u, 6u);
}
void TestMarkdownParseReuseOracleFuzzSecondGeneratorSecond()
{
    RunParseReuseOracleSecondGeneratorPart(6u, 12u);
}
void TestMarkdownWindowBoundaryEscapeAndCarriageReturn()
{
    const auto parseSyntax = [](const Document& doc)
    {
        MarkdownParser parser;
        parser.Begin(doc.Snapshot(), doc.Revision(), MarkdownProfile::RichMarkdown);
        while (parser.HasPendingPreparation())
            parser.Advance(64u);
        return parser.Published();
    };

    const std::wstring source = L"Alpha \\*escaped\\* and backslash\\\\\nBeta line\\";
    Document fullDoc(source);
    const auto fullSyntax = parseSyntax(fullDoc);
    Require(fullSyntax != nullptr, "full escape syntax builds");

    // Split right after trailing '\' and right on '\r' vs '\r\n' seam, verifying bounded windowing matches whole document.
    const std::wstring crSource = L"# Heading\rSecond line *em*\r\nThird \\*lit\\\r\nFourth";
    Document crDoc(crSource);
    const auto crFull = parseSyntax(crDoc);
    Require(crFull != nullptr, "CR seam syntax builds");

    const auto slashBoundary = crSource.find(L"\\*lit\\") + 5u;
    Require(slashBoundary < crSource.size() && crSource[slashBoundary] == L'\\', "test witness locates trailing backslash");
    const auto crBoundary = crSource.find(L'\r');
    Require(crBoundary != std::wstring::npos, "test witness locates lone CR");

    const std::wstring prefixEndsBackslash = L"Line one with trailing \\";
    Document slashDoc(prefixEndsBackslash);
    const auto slashSyntax   = parseSyntax(slashDoc);
    const auto slashFullProj = Project(slashDoc.Snapshot(), slashDoc.Revision(), ViewMode::Rich);
    Require(slashSyntax != nullptr && slashFullProj.text == prefixEndsBackslash, "trailing backslash at document end stays literal and bounded");

    const std::wstring endsLoneCr = L"# Head\r";
    Document loneCrDoc(endsLoneCr);
    const auto loneCrSyntax = parseSyntax(loneCrDoc);
    const auto loneCrProj   = Project(loneCrDoc.Snapshot(), loneCrDoc.Revision(), ViewMode::Rich);
    Require(loneCrSyntax != nullptr && loneCrProj.text == L"Head\n", "trailing lone CR at document end projects as single newline without out-of-bounds read");

    // Incremental re-parse crossing the trailing '\' and '\r' boundaries must match whole-document syntax & tokens.
    Document edited = crDoc;
    const size_t at = slashBoundary + 1u;
    edited.Replace(at, at, L"*", Selection{at + 1u, at + 1u});
    MarkdownParser incrementalParser;
    incrementalParser.Begin(edited.Snapshot(), edited.Revision(), MarkdownProfile::RichMarkdown);
    while (incrementalParser.HasPendingPreparation())
        incrementalParser.Advance(64u);
    const auto incremental = incrementalParser.Published();
    Document whole(edited.Text());
    const auto rebuilt     = parseSyntax(whole);
    const auto incProj     = Project(edited.Snapshot(), edited.Revision(), ViewMode::Rich);
    const auto rebuiltProj = Project(whole.Snapshot(), whole.Revision(), ViewMode::Rich);
    Require(incremental != nullptr && rebuilt != nullptr && incremental->Nodes().size() == rebuilt->Nodes().size() && incProj.text == rebuiltProj.text,
            "DX-14 incremental Markdown parse across backslash and CR boundaries matches whole-document tokens");
}

void RunRichMarkdownTests()
{
    DXUI_RUN_TEST(TestMarkdownWindowBoundaryEscapeAndCarriageReturn);
    DXUI_RUN_TEST(TestRichMarkdownInlineExtensions);
    DXUI_RUN_TEST(TestRichMarkdownWikiLinks);
    DXUI_RUN_TEST(TestLosslessMarkdownCorrelationSourceReadBudget);
    DXUI_RUN_TEST(TestLosslessMarkdownCorrelationSnapshotIdentity);
    DXUI_RUN_TEST(TestMarkdownParseReuseFrontMatterValidation);
    DXUI_RUN_TEST(TestMarkdownParseReuseInlineReferences);
    DXUI_RUN_TEST(TestMarkdownParseReuseDirectedCases);
    DXUI_RUN_TEST(TestMarkdownParseReuseOracleFuzzRichFirst);
    DXUI_RUN_TEST(TestMarkdownParseReuseOracleFuzzRichSecond);
    DXUI_RUN_TEST(TestMarkdownParseReuseOracleFuzzOtherProfiles);
    DXUI_RUN_TEST(TestMarkdownParseReuseOracleFuzzSecondGeneratorFirst);
    DXUI_RUN_TEST(TestMarkdownParseReuseOracleFuzzSecondGeneratorSecond);
    RunMarkdownBlockStorageTests();
    DXUI_RUN_TEST(TestRichMarkdownPrototypeContracts);
    DXUI_RUN_TEST(TestRichMarkdownSnapshotAndValidationContracts);
    DXUI_RUN_TEST(TestRichMarkdownV0StylesCommandsAndMalformedMappings);
    DXUI_RUN_TEST(TestLosslessMarkdownOriginalCorporaPreservation);
    DXUI_RUN_TEST(TestLosslessMarkdownIndependentBlockCorpus);
    DXUI_RUN_TEST(TestLosslessMarkdownIndependentSemanticCorpora);
    DXUI_RUN_TEST(TestLosslessMarkdownInlineScenariosAndExtensionIdentity);
    DXUI_RUN_TEST(TestLosslessMarkdownBlockScenariosAndNodeIdentity);
    DXUI_RUN_TEST(TestLosslessMarkdownContentSpansAndDependencies);
    DXUI_RUN_TEST(TestLosslessMarkdownNestedPrefixWorkIsBounded);
    DXUI_RUN_TEST(TestLosslessMarkdownIdentityAtUnicodeParagraphEdges);
    DXUI_RUN_TEST(TestLosslessMarkdownHtmlRawNameAndVersionBoundaries);
    DXUI_RUN_TEST(TestLosslessMarkdownRootLeafBlocks);
    DXUI_RUN_TEST(TestLosslessMarkdownFencedCodeBoundaries);
    DXUI_RUN_TEST(TestLosslessMarkdownLexicalValuesAndAffinity);
    DXUI_RUN_TEST(TestLosslessMarkdownSchedulingCancellationAndIdentity);
    DXUI_RUN_TEST(TestMarkdownParserAdoptsExactParsedSnapshot);
    DXUI_RUN_TEST(TestLosslessMarkdownFrontMatterFencesAndProfileIsolation);
    DXUI_RUN_TEST(TestYamlFrontMatterValidationAndSourcePreservation);
    DXUI_RUN_TEST(TestReadYamlFrontMatterForNativeLayout);
    DXUI_RUN_TEST(TestReadYamlFrontMatterCollectionRanges);
    DXUI_RUN_TEST(TestReadYamlFrontMatterScalarHoldsNul);
    DXUI_RUN_TEST(TestYamlMetadataBoundaries);
    DXUI_RUN_TEST(TestTomlFrontMatterValidationAndSourcePreservation);
    DXUI_RUN_TEST(TestMetadataIndependentValidityCorpora);
    DXUI_RUN_TEST(TestNativeFlowchartGrammarAndGraphValues);
    DXUI_RUN_TEST(TestSeededRichTextAdversarialCorpus);
    DXUI_RUN_TEST(TestNativeFlowchartDeterministicGeometry);
    DXUI_RUN_TEST(TestNativeFlowchartTrimmedStyledLabelsRemainAdmissible);
    DXUI_RUN_TEST(TestNativeRelationshipFanPortsAndCardinalities);
    DXUI_RUN_TEST(TestNativeLabeledRankCorridors);
    DXUI_RUN_TEST(TestNativeSequenceActorsNotesNumbersAndDefaultDirection);
    DXUI_RUN_TEST(TestNativeFlowchartLayoutIndependentCorpusAndRouting);
    DXUI_RUN_TEST(TestNativeFlowchartLayoutAdmissionAndCancellation);
    DXUI_RUN_TEST(TestLosslessMarkdownFootnoteBlockGrammarAndProfileIsolation);
    DXUI_RUN_TEST(TestLosslessMarkdownFootnoteLabelCapacityCountsRawScalars);
    DXUI_RUN_TEST(TestLosslessMarkdownFootnoteResolutionAndReachableNumbering);
    DXUI_RUN_TEST(TestLosslessMarkdownFootnoteBindingRevisionAndCancellation);
    DXUI_RUN_TEST(TestNativeFlowchartPinnedIndependentCorpus);
    DXUI_RUN_TEST(TestNativeFlowchartSchedulingAndAtomicAdmission);
    DXUI_RUN_TEST(TestNativeFlowchartCapacityBeforeGeneratedAllocation);
    DXUI_RUN_TEST(TestLosslessMarkdownGlobalNodeAdmissionAndCooperativePadding);
}
