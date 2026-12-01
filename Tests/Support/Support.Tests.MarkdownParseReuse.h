#pragma once
#include "Controls/DxUi.MarkdownSyntaxAccess.h"
// W7.2 incremental parse reuse: the AST-equality oracle. An incremental MarkdownParser, fed tracked snapshots (and a second
// one fed strings), must publish exactly the tree a brand-new parser publishes for the same text: blocks, nodes and their
// lines, empty lines, lexemes, inlines with their resolved links, diagnostics (front matter included) and footnotes. Node
// identities are the one revision-local difference; their lineage is checked separately. Shared by the EditorControls suite.
#include "Support.Tests.Revision5Shapes.h"
#include "Support/WorkCounters.h"
#include <DxUi/MarkdownSyntax.h>
#include <DxUi/RichDocument.h>
#include <array>
#include <cstdint>
#include <format>
#include <iostream>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace MarkdownParseReuseTests
{
using namespace DxUi::RichText;

template <typename Check> inline std::shared_ptr<const MarkdownSyntax> Complete(MarkdownParser& parser, Check&& check)
{
    while (parser.HasPendingPreparation())
        check(parser.Advance(1u << 16u).status != MarkdownPreparationStatus::Failed, "an oracle parse completes within the node capacity");
    return parser.Published();
}

// The first difference between two publications of the same text, or an empty string when they are equal in everything
// but node identity and the work statistics. It compares the revision-5 shapes (Support.Tests.Revision5Shapes.h), so this
// judgement does not change when the public types or the storage behind them do (W7.1).
inline std::string FirstDifference(const Revision5Shapes::Syntax& a, const Revision5Shapes::Syntax& b)
{
    if (a.source != b.source)
        return "source";
    if (a.profile != b.profile || a.extensions != b.extensions)
        return "profile";
    const auto sameBlock = [](const MarkdownBlock& x, const MarkdownBlock& y)
    {
        return x.kind == y.kind && x.source == y.source && x.content == y.content && x.info == y.info && x.heading == y.heading &&
               x.fenceIndent == y.fenceIndent && x.fenceMarker == y.fenceMarker && x.fenceLength == y.fenceLength && x.closed == y.closed;
    };
    if (a.blocks.size() != b.blocks.size())
        return std::format("root block count {} vs {}", a.blocks.size(), b.blocks.size());
    for (std::size_t i = 0u; i < a.blocks.size(); ++i)
        if (! sameBlock(a.blocks[i], b.blocks[i]))
            return std::format("root block {}", i);
    if (a.nodes.size() != b.nodes.size())
        return std::format("node count {} vs {}", a.nodes.size(), b.nodes.size());
    for (std::size_t i = 0u; i < a.nodes.size(); ++i)
    {
        const auto& x = a.nodes[i];
        const auto& y = b.nodes[i];
        if (! sameBlock(x.block, y.block) || x.parent != y.parent || x.firstChild != y.firstChild || x.nextSibling != y.nextSibling || x.label != y.label ||
            x.destination != y.destination || x.title != y.title || x.listStart != y.listStart || x.contentIndent != y.contentIndent ||
            x.htmlType != y.htmlType || x.listMarker != y.listMarker || x.tight != y.tight || x.firstInline != y.firstInline || x.alignment != y.alignment ||
            x.task != y.task || x.tableHeader != y.tableHeader || x.frontMatterKind != y.frontMatterKind || x.lines.size() != y.lines.size())
            return std::format("node {} (kind {})", i, static_cast<unsigned>(x.block.kind));
        for (std::size_t line = 0u; line < x.lines.size(); ++line)
            if (x.lines[line].source != y.lines[line].source || x.lines[line].leadingSpaces != y.lines[line].leadingSpaces)
                return std::format("node {} line {}", i, line);
    }
    for (std::size_t i = 0u; i < (std::min)(a.emptyLines.size(), b.emptyLines.size()); ++i)
    {
        const auto& x = a.emptyLines[i];
        const auto& y = b.emptyLines[i];
        if (x.source != y.source || x.insertion != y.insertion || x.owner != y.owner || x.indent != y.indent)
            return std::format("empty line {} [{}, {}) owner {} vs [{}, {}) owner {} (counts {} vs {})",
                               i,
                               x.source.first,
                               x.source.last,
                               x.owner,
                               y.source.first,
                               y.source.last,
                               y.owner,
                               a.emptyLines.size(),
                               b.emptyLines.size());
    }
    if (a.emptyLines.size() != b.emptyLines.size())
        return std::format("empty line count {} vs {}", a.emptyLines.size(), b.emptyLines.size());
    if (a.lexemes.size() != b.lexemes.size())
        return std::format("lexeme count {} vs {}", a.lexemes.size(), b.lexemes.size());
    for (std::size_t i = 0u; i < a.lexemes.size(); ++i)
        if (a.lexemes[i].kind != b.lexemes[i].kind || a.lexemes[i].source != b.lexemes[i].source || a.lexemeValues[i] != b.lexemeValues[i])
            return std::format("lexeme {}", i);
    if (a.inlines.size() != b.inlines.size())
        return std::format("inline count {} vs {}", a.inlines.size(), b.inlines.size());
    for (std::size_t i = 0u; i < a.inlines.size(); ++i)
    {
        const auto& x = a.inlines[i];
        const auto& y = b.inlines[i];
        if (x.kind != y.kind || x.source != y.source || x.firstChild != y.firstChild || x.nextSibling != y.nextSibling || x.value != y.value ||
            x.destination != y.destination || x.title != y.title || x.filteredHtmlOpeners != y.filteredHtmlOpeners || x.wiki != y.wiki)
            return std::format("inline {} (kind {})", i, static_cast<unsigned>(x.kind));
    }
    if (a.diagnostics.size() != b.diagnostics.size())
        return std::format("diagnostic count {} vs {}", a.diagnostics.size(), b.diagnostics.size());
    for (std::size_t i = 0u; i < a.diagnostics.size(); ++i)
        if (a.diagnostics[i].code != b.diagnostics[i].code || a.diagnostics[i].source != b.diagnostics[i].source ||
            a.diagnostics[i].node != b.diagnostics[i].node)
            return std::format("diagnostic {}", i);
    if (a.footnotes.size() != b.footnotes.size() || a.footnoteReferences.size() != b.footnoteReferences.size())
        return "footnote count";
    for (std::size_t i = 0u; i < a.footnotes.size(); ++i)
        if (a.footnotes[i].label != b.footnotes[i].label || a.footnotes[i].definition != b.footnotes[i].definition ||
            a.footnotes[i].ordinal != b.footnotes[i].ordinal || a.footnotes[i].references != b.footnotes[i].references)
            return std::format("footnote {}", i);
    for (std::size_t i = 0u; i < a.footnoteReferences.size(); ++i)
        if (a.footnoteReferences[i].inlineNode != b.footnoteReferences[i].inlineNode || a.footnoteReferences[i].footnote != b.footnoteReferences[i].footnote ||
            a.footnoteReferences[i].occurrence != b.footnoteReferences[i].occurrence)
            return std::format("footnote reference {}", i);
    if (a.sourceRegionNode != b.sourceRegionNode)
        return "source region node";
    return {};
}
inline std::string FirstDifference(const MarkdownSyntax& a, const MarkdownSyntax& b)
{
    return FirstDifference(Revision5Shapes::Flatten(a), Revision5Shapes::Flatten(b));
}

// Immutability (W7.1): a held publication reads the same after later parses. Every edit is checked in Debug and ASan
// builds; Release, where the oracle runs ten times as many edits, checks one edit in 16.
inline bool CheckImmutabilityOnThisEdit(std::size_t edit) noexcept
{
#ifdef _DEBUG
    static_cast<void>(edit);
    return true;
#else
    return edit % 16u == 0u;
#endif
}

// Identity lineage of a tracked incremental parse: identities stay unique, and a top-level root that lies wholly before
// or wholly after the edit, with the same kind and (shifted) range as an old root, keeps the old root's identity.
inline std::string IdentityDifference(const MarkdownSyntax& old, const MarkdownSyntax& changed, const SourceChangeRange& change)
{
    std::set<std::uint64_t> seen;
    for (const auto& node : changed.Nodes())
        if (! seen.insert(node.identity).second)
            return "duplicate node identity";
    if (change.kind != SourceChangeKind::TrackedEdits)
        return {};
    for (const auto& node : changed.Nodes())
    {
        if (node.parent != 0u)
            continue;
        MarkdownRange oldRange{};
        if (node.block.source.last < change.begin)
            oldRange = node.block.source;
        else if (node.block.source.first > change.currentEnd)
            oldRange = {node.block.source.first - change.currentEnd + change.previousEnd, node.block.source.last - change.currentEnd + change.previousEnd};
        else
            continue;
        for (const auto& candidate : old.Nodes())
            if (candidate.parent == 0u && candidate.block.kind == node.block.kind && candidate.block.source == oldRange &&
                candidate.block.content.last - candidate.block.content.first == node.block.content.last - node.block.content.first &&
                candidate.identity != node.identity)
                return std::format("unchanged root at {} lost its identity", node.block.source.first);
    }
    return {};
}

// ---- Seeded edit fuzz -------------------------------------------------------------------------------------------------

// Block pieces a fuzz document is assembled from; each also serves as a multi-line paste.
inline constexpr std::array<std::wstring_view, 31> kPieces{
    L"# Heading *one* with [ref]\n\n",
    L"Paragraph with [ref], [text][ref2], *em*, **strong**, `code`, <span>raw</span>, https://example.com/x and [[Wiki|label]].\n"
    L"Lazy second line with $x^2$ math and a note[^n1].\n\n",
    L"> quote line with *emphasis\nlazy continuation line*\n> - nested item\n> more\n\n",
    L"- item one\n- item two\nlazy item text\n\n  second paragraph\n  - nested\n1. ordered\n\n",
    L"[ref]: /url \"Title\"\n[ref2]: <other target> 'Second'\n\n",
    L"```js\ncode **not** [ref]\n```\n\n",
    L"~~~\nopen tilde fence\n~~~\n\n",
    L"Setext heading\n---\n\nAnother [ref2]\n===\n\n",
    L"<div>\nhtml *block*\n</div>\n\n",
    L"| a | b |\n| - | :-: |\n| c [ref] | d |\n| e \\| f | `g` |\n\n",
    L"    indented code\n    more code\n\n",
    L"[^n1]: Footnote text with [ref]\n    continued\n\n",
    L"Term\n: Definition of the term\n\n",
    L"*[HTML]: Hyper Text Markup Language\n\nHTML is used here.\n\n",
    L"$$\nx = \\frac{a}{b}\n$$\n\n",
    L"***\n\n",
    L"Final paragraph &amp; &copy; \\* ~~struck~~ ==marked== ^sup^ ~sub~ ++ins++ end.\n",
    L"Text right before a fence\n```\nfenced without a blank\n```\nText right after it\n",
    L"1. one\n2. two\n\n   indented\n3. three\n",
    L"<!-- comment\nspanning -->\nafter comment\n\n",
    L"A line\n    not code (lazy)\n> quote\ncontinued lazily\n\n",
    L"[ref]: /redefined\n\n",
    // Review F1: blocks born from a paragraph's tail or from definition extraction, which a fresh start parses differently.
    L"[a]: /u\n-\n\n",
    L"[a]: /u\n=\n\n",
    L"[a]: /u\n- - -\n\n",
    L"[a]: /u\n* * *\n\n",
    L"Para\n-\n\nPara\n- - -\n\nPara\n* * *\n\n",
    L"intro\nhead | er\n--- | ---\ncell | x\n\n",
    L"[r]: /u\n-|-\nrow\n\n",
    L"[a]: /u\nTitle\n===\n\n[b]: /v\nSub\n---\n\n",
    L"[o]:-->\n-\n",
};
inline constexpr std::array<std::wstring_view, 3> kFrontMatter{
    L"---\ntitle: Fuzz\ntags: [a, b]\n---\n",
    L"---\nkey: 1\nkey: 2\n---\n\n",
    L"+++\ntitle = \"Fuzz\"\n+++\n\n",
};
inline constexpr std::array<std::wstring_view, 45> kTokens{
    L"a",          L" ",    L"*",       L"_",      L"`",     L"[",     L"]",  L"|",     L"-",       L"=",      L">",
    L"#",          L"\n",   L"\r\n",    L"$",      L"~",     L"<",     L"&",  L"\\",    L":",       L"^",      L"!",
    L"```",        L"~~~",  L"---",     L"+++",    L"===",   L"> ",    L"- ", L"1. ",   L"    ",    L"[ref]",  L"[ref]: /new\n",
    L"[^n1]",      L"\n\n", L"<div>\n", L"</div>", L"| x |", L"| - |", L"$$", L"---\n", L"\n---\n", L"[x]: <", L"*[x]: y\n",
    L"[^n2]: z\n",
};

struct FuzzResult
{
    std::size_t edits{}, compared{}, inlineFullReparses{}, leavesParsed{}, frontMatterReused{}, frontMatterValidated{};
    std::size_t frontMatterCreated{}, frontMatterRemoved{}, fencesOpened{}, fencesClosed{}, referenceChanges{}, lazyDocuments{}, setextChanges{};
    std::size_t atStart{}, atEnd{}, deletions{}, pastes{};
    // W7.1: edits whose new parse shared blocks with the previous one (window parses) and those that rebuilt every block,
    // and of those the edits on documents with footnotes.
    std::size_t windowParses{}, wholeParses{}, footnoteEdits{}, footnoteWindowParses{}, footnoteWholeParses{};
};

inline std::size_t CountKind(const MarkdownSyntax& syntax, MarkdownBlockKind kind, bool closedOnly = false)
{
    std::size_t count{};
    for (const auto& node : syntax.Nodes())
        if (node.block.kind == kind && (! closedOnly || node.block.closed))
            ++count;
    return count;
}
inline bool HasFrontMatter(const MarkdownSyntax& syntax)
{
    return syntax.Nodes().size() > 1u && syntax.Nodes()[0].firstChild != MarkdownNoNode &&
           syntax.Nodes()[syntax.Nodes()[0].firstChild].block.kind == MarkdownBlockKind::FrontMatter;
}
// A paragraph line inside a block quote or list item whose physical line does not carry the container's prefix.
inline bool HasLazyLine(const MarkdownSyntax& syntax)
{
    const auto source = syntax.Source();
    for (const auto& node : syntax.Nodes())
    {
        if (node.block.kind != MarkdownBlockKind::Paragraph || node.parent == MarkdownNoNode || node.parent == 0u)
            continue;
        const auto parent = syntax.Nodes()[node.parent].block.kind;
        if (parent != MarkdownBlockKind::BlockQuote && parent != MarkdownBlockKind::ListItem)
            continue;
        for (std::size_t line = 1u; line < node.lines.size(); ++line)
        {
            auto start = node.lines[line].source.first;
            while (start > 0u && source[start - 1u] != L'\n' && source[start - 1u] != L'\r')
                --start;
            if (start == node.lines[line].source.first)
                return true;
        }
    }
    return false;
}

// An ASCII rendering of a failing fuzz document, so the report reproduces it.
inline std::string Escape(std::wstring_view text)
{
    std::string result;
    for (const auto c : text)
        if (c == L'\n')
            result += "\\n";
        else if (c == L'\r')
            result += "\\r";
        else if (c == L'\\')
            result += "\\\\";
        else if (c >= 0x20 && c < 0x7f)
            result += static_cast<char>(c);
        else
            result += std::format("\\u{:04X}", static_cast<unsigned>(c));
    return result;
}

template <typename Check> inline FuzzResult RunEditFuzz(std::uint64_t seed, std::size_t edits, MarkdownProfile profile, Check&& check)
{
    std::mt19937_64 random(seed);
    const auto pick = [&](std::size_t count) { return std::uniform_int_distribution<std::size_t>(0u, count - 1u)(random); };
    // Documents of a few thousand units keep 20,000 compared publications affordable; the edits still reach every construct.
    std::wstring text;
    const bool crlf = pick(4u) == 0u;
    if (profile == MarkdownProfile::RichMarkdown && pick(2u) == 0u)
        text += kFrontMatter[pick(kFrontMatter.size())];
    for (std::size_t piece = 0u, count = 8u + pick(10u); piece < count; ++piece)
        text += kPieces[pick(kPieces.size())];
    if (crlf)
    {
        std::wstring converted;
        for (const auto c : text)
            converted += c == L'\n' ? std::wstring(L"\r\n") : std::wstring(1u, c);
        text = converted;
    }
    Document document(text);
    MarkdownParser tracked, strings;
    tracked.Begin(document.Snapshot(), document.Revision(), profile);
    strings.Begin(document.Text(), document.Revision(), profile);
    auto previous = Complete(tracked, check);
    static_cast<void>(Complete(strings, check));
    FuzzResult result;
    for (std::size_t edit = 0u; edit < edits; ++edit)
    {
        const auto current = document.Text();
        const auto length  = current.size();
        std::size_t first{}, last{};
        const auto where = pick(10u);
        first            = where == 0u ? 0u : where == 1u ? length : pick(length + 1u);
        const auto kind  = length > 6000u ? 19u : pick(20u);
        std::wstring insert;
        if (kind < 11u)
            insert = kTokens[pick(kTokens.size())];
        else if (kind < 13u)
        {
            insert = kPieces[pick(kPieces.size())];
            if (pick(3u) == 0u)
                insert = std::wstring(insert.substr(0u, pick(insert.size()) + 1u));
            ++result.pastes;
        }
        else if (kind < 15u)
            insert = kFrontMatter[pick(kFrontMatter.size())];
        if (kind >= 15u || kind == 1u || (kind < 11u && pick(4u) == 0u))
        {
            last = first + 1u + pick(kind >= 18u ? 120u : 12u);
            ++result.deletions;
        }
        last = std::min(last, length);
        if (last < first)
            last = first;
        while (first > 0u && ! IsEditBoundary(current, first))
            --first;
        while (last < length && ! IsEditBoundary(current, last))
            ++last;
        if (length - (last - first) + insert.size() > Document::MaximumUnits)
            continue;
        bool changed{};
        const auto before = document.Snapshot();
        if (document.TryReplace(first, last, insert, {first + insert.size(), first + insert.size()}, changed) != SourceResult::Success || ! changed)
            continue;
        result.atStart += first == 0u;
        result.atEnd += last == length;
        const auto change = document.Snapshot().ChangedRangeFrom(before);
        ++result.edits;
        const bool immutability   = CheckImmutabilityOnThisEdit(edit);
        const auto previousDigest = immutability ? Revision5Shapes::Hash(*previous) : 0u;
        DxUi::Detail::WorkCounterScope scope;
        tracked.Begin(document.Snapshot(), document.Revision(), profile);
        const auto incremental = Complete(tracked, check);
        const auto work        = scope.Delta().rich;
        strings.Begin(document.Text(), document.Revision(), profile);
        const auto stringIncremental = Complete(strings, check);
        MarkdownParser fresh;
        fresh.Begin(document.Text(), document.Revision(), profile);
        const auto expected         = Complete(fresh, check);
        const auto difference       = FirstDifference(*incremental, *expected);
        const auto stringDifference = FirstDifference(*stringIncremental, *expected);
        if (! difference.empty() || ! stringDifference.empty())
            std::cout << "  previous source: " << Escape(Revision5Shapes::Flatten(*previous).source) << "\n  edited source: " << Escape(document.Text()) << "\n"
                      << std::format("  parse reuse fuzz seed 0x{:X} edit {} at [{}, {}) inserting {} units: {}{}\n",
                                     seed,
                                     edit,
                                     first,
                                     last,
                                     insert.size(),
                                     difference.empty() ? "" : "tracked: " + difference + " ",
                                     stringDifference.empty() ? "" : "strings: " + stringDifference);
        check(difference.empty(), "an incremental parse publishes the tree a full parse publishes (tracked snapshots)");
        check(stringDifference.empty(), "an incremental parse publishes the tree a full parse publishes (strings)");
        const auto identity = IdentityDifference(*previous, *incremental, change);
        if (! identity.empty())
            std::cout << std::format("  parse reuse fuzz seed 0x{:X} edit {}: {}\n", seed, edit, identity);
        check(identity.empty(), "incremental parse identities stay unique and unchanged roots keep theirs");
        check(! immutability || Revision5Shapes::Hash(*previous) == previousDigest,
              "the previous publication reads the same after the next incremental parse (immutability)");
        ++result.compared;
        result.inlineFullReparses += work.markdownInlineFullReparses;
        result.leavesParsed += work.markdownInlineLeavesParsed;
        result.frontMatterReused += work.markdownFrontMatterValidationsReused;
        result.frontMatterValidated += work.markdownFrontMatterValidations;
        const bool hadFrontMatter = HasFrontMatter(*previous), hasFrontMatter = HasFrontMatter(*incremental);
        result.frontMatterCreated += ! hadFrontMatter && hasFrontMatter;
        result.frontMatterRemoved += hadFrontMatter && ! hasFrontMatter;
        const auto fencesBefore = CountKind(*previous, MarkdownBlockKind::FencedCode), fencesAfter = CountKind(*incremental, MarkdownBlockKind::FencedCode);
        const auto closedBefore = CountKind(*previous, MarkdownBlockKind::FencedCode, true),
                   closedAfter  = CountKind(*incremental, MarkdownBlockKind::FencedCode, true);
        result.fencesOpened += fencesAfter - closedAfter > fencesBefore - closedBefore;
        result.fencesClosed += closedAfter > closedBefore && fencesAfter == fencesBefore;
        result.referenceChanges +=
            CountKind(*previous, MarkdownBlockKind::ReferenceDefinition) != CountKind(*incremental, MarkdownBlockKind::ReferenceDefinition) ||
            work.markdownInlineFullReparses != 0u;
        result.setextChanges += CountKind(*previous, MarkdownBlockKind::SetextHeading) != CountKind(*incremental, MarkdownBlockKind::SetextHeading);
        result.lazyDocuments += HasLazyLine(*incremental);
        {
            const auto old       = DxUi::RichText::Detail::MarkdownSyntaxAccess::Blocks(*previous);
            const auto now       = DxUi::RichText::Detail::MarkdownSyntaxAccess::Blocks(*incremental);
            const bool shared    = std::ranges::any_of(now, [&](const auto* block) { return std::ranges::find(old, block) != old.end(); });
            const bool footnotes = ! previous->Footnotes().empty() || ! previous->FootnoteReferences().empty() || ! incremental->Footnotes().empty() ||
                                   ! incremental->FootnoteReferences().empty();
            result.windowParses += shared;
            result.wholeParses += ! shared;
            result.footnoteEdits += footnotes;
            result.footnoteWindowParses += footnotes && shared;
            result.footnoteWholeParses += footnotes && ! shared;
        }
        previous = incremental;
    }
    return result;
}

// ---- Second, independent document source: the W7.2 second generator --------------------------------------------------
// Ported from an independent differential fuzz: container, setext, table, HTML-type, reference-folding and
// footnote pieces; LF, CRLF, CR or mixed line endings; edits biased to line starts (and one unit either side), long
// deletions to the next line start, undo and redo; tracked, string and mixed parsers (the mixed one is started on old
// snapshots, advanced partly, cancelled or given an adopted parse before each comparison).
inline const std::array<std::wstring_view, 59> kSecondGeneratorPieces{
    L"- a\n\t- b\n  \t- c\n    d\n",
    L"1) x\n   - y\n\n     z\n",
    L"* a\n\n\n  b\n",
    L"- a\n\n- b\n",
    L"-\n  foo\n",
    L"> ```\n> code\n> ```\n> - i\n>   cont\n",
    L"> - item\nlazy\n",
    L"> quote\n>\n> > nested\nlazy\n",
    L"Para\n---\n",
    L"Para\n- - -\n",
    L"Para\n* * *\n",
    L"Para\n===\n",
    L"Para\n- x\n",
    L"Para\n2. x\n",
    L"a | b\n--- | ---\nc | d\n",
    L"| x |\n|---|\n|y|\n",
    L"a | b\n",
    L"--- | ---\n",
    L"<script>\nx\n\ny\n</script>\n",
    L"<pre>\n\n</pre>\n",
    L"<style>a</style>\n",
    L"<!-- c\n\n-->\n",
    L"<?php\n\n?>\n",
    L"<!DOCTYPE html>\n",
    L"<![CDATA[\nx\n\n]]>\n",
    L"<div>\nx\n\ny\n",
    L"<custom-tag>\nx\n\n",
    L"<a href=\"x\">\n*b*\n",
    L"p\n    code\n",
    L"    code\n\n\n    more\n",
    L"\tcode tab\n",
    L"[Foo Bar]:\n  /url\n  'title'\n",
    L"[foo bar]: /other\n",
    L"[FOO\tbar]: /x \"t\"\n",
    L"[\u1E9E]: /sharp\n",
    L"[ss]: /ss\n",
    L"[a]: <b c>\n",
    L"[foo bar] [Foo  Bar] [ss] [SS] [\u1E9E] [a][] ![a] [x][a]\n",
    L"[^x]: note\n",
    L"see[^x] and [^y] and [^z]\n",
    L"[^y]:\n    indented\n\n    more\n",
    L"\U0001F600 *x\U0001F600* _\U0001F600_\n",
    L"$$\nx\n$$\n",
    L"**a*b***c _a_b_ __x__y\n",
    L"a  \nb\\\nc\n",
    L"&amp; &#x1F600; &nbsp &copy;\n",
    L"# H *x* #\n",
    L"   # h\n",
    L"~~~ info\n~~~~\n",
    L"````\n```\n````\n",
    L"https://a.b/c www.x.y foo@bar.com <http://u>\n",
    L"[[Wiki|label]] [[x]]\n",
    L"`a\nb`\n",
    L"\n",
    L"\n\n",
    L"  \n",
    L"\t\n",
    L"text\n",
    L"text",
};
inline const std::array<std::wstring_view, 8> kSecondGeneratorFrontMatter{
    L"---\na: 1\n---\n",
    L"---  \na: 1\n---\n",
    L"\uFEFF---\na: 1\n---\n",
    L"+++\na = 1\n+++\n",
    L"---\na: 1\nb: [\n---\n",
    L"\n---\na: 1\n---\n",
    L"---\na: 1\n...\n",
    L"---\na: 1\na: 2\n---\n",
};
inline const std::array<std::wstring_view, 61> kSecondGeneratorTokens{
    L"\n",
    L"\r",
    L"\r\n",
    L"\t",
    L" ",
    L">",
    L"-",
    L"*",
    L"_",
    L"=",
    L"#",
    L"`",
    L"~",
    L"|",
    L"[",
    L"]",
    L":",
    L"^",
    L"!",
    L"<",
    L"&",
    L"\\",
    L"$",
    L"+",
    L".",
    L"1",
    L"a",
    L"---",
    L"- ",
    L"1. ",
    L"2) ",
    L"    ",
    L"```",
    L"~~~",
    L"<div>",
    L"</div>",
    L"-->",
    L"]]>",
    L"?>",
    L"</script>",
    L"[foo bar]: /n\n",
    L"[^x]: n\n",
    L"[^y]",
    L"| - |",
    L"\n\n",
    L"\U0001F600",
    L"> ",
    L"* * *",
    L"- - -",
    L"===",
    L"+++",
    L"[ss]: /new\n",
    L"[SS]: /shadow\n",
    L"\n---\n",
    L"<!--",
    L"<?",
    L"<![CDATA[",
    L"<pre>",
    L"\uFEFF",
    L"\r\r",
    L"\n\r",
};

struct SecondGeneratorFuzzResult
{
    std::size_t compared{}, undoRedo{}, mixedOld{}, adoptions{};
};

template <typename Check> inline SecondGeneratorFuzzResult RunSecondGeneratorFuzz(std::uint64_t seed, std::size_t edits, MarkdownProfile profile, Check&& check)
{
    std::mt19937_64 random(seed);
    const auto pick    = [&](std::size_t count) { return static_cast<std::size_t>(random() % count); };
    const auto endings = [&](std::wstring_view text, std::size_t mode)
    {
        std::wstring out;
        for (const auto c : text)
        {
            if (c != L'\n')
            {
                out += c;
                continue;
            }
            const auto m = mode == 3u ? pick(3u) : mode;
            out += m == 0u ? L"\n" : m == 1u ? L"\r\n" : L"\r";
        }
        return out;
    };
    const auto ending = pick(5u) % 4u;
    std::wstring text;
    if (profile == MarkdownProfile::RichMarkdown && pick(2u) == 0u)
        text += kSecondGeneratorFrontMatter[pick(kSecondGeneratorFrontMatter.size())];
    for (std::size_t piece = 0u, count = 6u + pick(14u); piece < count; ++piece)
    {
        text += kSecondGeneratorPieces[pick(kSecondGeneratorPieces.size())];
        if (pick(2u))
            text += L"\n";
    }
    text = endings(text, ending);
    std::vector<std::wstring> pieces;
    for (const auto piece : kSecondGeneratorPieces)
        pieces.push_back(endings(piece, ending));
    const auto fresh = [&](std::wstring_view source, std::uint64_t revision)
    {
        MarkdownParser parser;
        parser.Begin(source, revision, profile);
        return Complete(parser, check);
    };
    const auto run = [&](MarkdownParser& parser, std::size_t budget)
    {
        while (parser.HasPendingPreparation())
            check(parser.Advance(budget).status != MarkdownPreparationStatus::Failed, "a review-fuzz parse completes within the node capacity");
        return parser.Published();
    };
    const auto compare = [&](const MarkdownSyntax& actual, const MarkdownSyntax& expected, const char* path, std::size_t step)
    {
        const auto difference = FirstDifference(actual, expected);
        if (! difference.empty())
            std::cout << std::format("  second-generator fuzz seed 0x{:X} step {} ({}): {}\n  source: {}\n",
                                     seed,
                                     step,
                                     path,
                                     difference,
                                     Escape(Revision5Shapes::Flatten(expected).source));
        check(difference.empty(), "an incremental parse (review generator) publishes the tree a full parse publishes");
    };
    Document document(text);
    MarkdownParser tracked, strings, mixed;
    tracked.Begin(document.Snapshot(), document.Revision(), profile);
    strings.Begin(document.Text(), document.Revision(), profile);
    mixed.Begin(document.Snapshot(), document.Revision(), profile);
    static_cast<void>(run(tracked, 1u << 16u));
    static_cast<void>(run(strings, 1u << 16u));
    static_cast<void>(run(mixed, 1u << 16u));
    std::vector<std::pair<SourceSnapshot, std::uint64_t>> history;
    SecondGeneratorFuzzResult result;
    for (std::size_t step = 0u; step < edits; ++step)
    {
        const auto current = document.Text();
        const auto length  = current.size();
        bool changed{};
        const auto operation = pick(40u);
        if (operation == 0u && document.CanUndo())
        {
            changed = document.Undo();
            result.undoRedo += changed;
        }
        else if (operation == 1u && document.CanRedo())
        {
            changed = document.Redo();
            result.undoRedo += changed;
        }
        else
        {
            std::vector<std::size_t> starts{0u};
            for (std::size_t at = 0u; at < length; ++at)
                if (current[at] == L'\n' || (current[at] == L'\r' && (at + 1u == length || current[at + 1u] != L'\n')))
                    starts.push_back(at + 1u);
            std::size_t first{}, last{};
            std::wstring insert;
            const auto where = pick(10u);
            if (where == 1u)
                first = length;
            else if (where >= 2u && where < 6u)
            {
                first            = starts[pick(starts.size())];
                const auto nudge = pick(5u);
                if (nudge == 1u && first > 0u)
                    --first;
                else if (nudge == 2u && first < length)
                    ++first;
            }
            else if (where >= 6u)
                first = pick(length + 1u);
            const auto kind = pick(20u);
            if (kind < 11u)
            {
                insert = kSecondGeneratorTokens[pick(kSecondGeneratorTokens.size())];
                if (pick(4u) == 0u)
                    insert += kSecondGeneratorTokens[pick(kSecondGeneratorTokens.size())];
            }
            else if (kind < 14u)
            {
                insert = pieces[pick(pieces.size())];
                if (pick(3u) == 0u)
                    insert += pieces[pick(pieces.size())];
                if (pick(3u) == 0u && insert.size() > 1u)
                    insert = insert.substr(pick(insert.size()));
            }
            else if (kind == 14u)
                insert = kSecondGeneratorFrontMatter[pick(kSecondGeneratorFrontMatter.size())];
            last = first;
            if (kind >= 15u || pick(5u) == 0u)
            {
                const auto mode = pick(4u);
                if (mode == 0u)
                    last = first + 1u;
                else if (mode == 1u)
                    last = first + 1u + pick(8u);
                else if (mode == 2u)
                    last = first + 1u + pick(200u);
                else
                {
                    const auto next  = std::upper_bound(starts.begin(), starts.end(), first);
                    last             = next == starts.end() ? length : *next;
                    const auto nudge = pick(3u);
                    if (nudge == 1u && last > first)
                        --last;
                    else if (nudge == 2u)
                        ++last;
                }
            }
            last = (std::min)(last, length);
            if (last < first)
                last = first;
            while (first > 0u && ! IsEditBoundary(current, first))
                --first;
            while (last < length && ! IsEditBoundary(current, last))
                ++last;
            if (length - (last - first) + insert.size() > 6000u)
            {
                first = 0u;
                last  = length / 2u;
                while (last < length && ! IsEditBoundary(current, last))
                    ++last;
                insert.clear();
            }
            if (document.TryReplace(first, last, insert, {first + insert.size(), first + insert.size()}, changed) != SourceResult::Success)
                continue;
        }
        if (! changed)
            continue;
        const auto now = document.Text();
        history.push_back({document.Snapshot(), document.Revision()});
        if (history.size() > 64u)
            history.erase(history.begin());
        const auto expected = fresh(now, document.Revision());
        tracked.Begin(document.Snapshot(), document.Revision(), profile);
        compare(*run(tracked, 1u + pick(1u << 12u)), *expected, "tracked", step);
        strings.Begin(now, document.Revision(), profile);
        compare(*run(strings, 1u << 16u), *expected, "strings", step);
        const auto how = pick(8u);
        if (how == 0u && history.size() > 2u)
        {
            const auto& old = history[pick(history.size())];
            mixed.Begin(old.first, old.second, profile);
            static_cast<void>(mixed.Advance(1u + pick(200u)));
        }
        else if (how == 1u && history.size() > 2u)
        {
            const auto& old = history[pick(history.size())];
            mixed.Begin(old.first, old.second, profile);
            compare(*run(mixed, 1u << 16u), *fresh(old.first.Text(), old.second), "mixed-old", step);
            ++result.mixedOld;
        }
        else if (how == 2u)
        {
            check(mixed.TryAdoptParsedSnapshot(document.Snapshot(), document.Revision(), expected, profile), "the mixed parser adopts an exact parse");
            ++result.adoptions;
        }
        else if (how == 3u)
        {
            mixed.Begin(now, document.Revision(), profile);
            static_cast<void>(mixed.Advance(1u + pick(50u)));
        }
        else if (how == 4u)
            mixed.Cancel();
        if (how != 2u)
        {
            mixed.Begin(document.Snapshot(), document.Revision(), profile);
            compare(*run(mixed, 1u + pick(1u << 10u)), *expected, "mixed", step);
        }
        ++result.compared;
    }
    return result;
}
} // namespace MarkdownParseReuseTests
