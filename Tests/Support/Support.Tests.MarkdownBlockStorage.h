#pragma once
// Block-shared parser storage (plan item W7.1, commit 5): what a publication shares with the one before it, the index's
// shape, readers across real storage boundaries (two top-level blocks are two stored pieces) and the library's
// non-assembling readers on ranges that touch or cross those boundaries.
#include "Controls/DxUi.MarkdownSyntaxAccess.h"
#include "Controls/DxUi.TextElements.h"
#include "Controls/DxUi.TextWindow.h"
#include "Support.Tests.MarkdownParseReuse.h"
#include "Support.Tests.Revision5Shapes.h"
#include <DxUi/MarkdownSyntax.h>
#include <DxUi/RichDocument.h>
#include <DxUi/RichTextCommands.h>
#include <format>
#include <iostream>
#include <random>
#include <string>
#include <vector>

namespace MarkdownBlockStorageTests
{
using namespace DxUi::RichText;
using Access = DxUi::RichText::Detail::MarkdownSyntaxAccess;

template <typename Check> std::shared_ptr<const MarkdownSyntax> Parse(MarkdownParser& parser, const Document& document, Check&& check)
{
    parser.Begin(document.Snapshot(), document.Revision(), MarkdownProfile::RichMarkdown);
    return MarkdownParseReuseTests::Complete(parser, check);
}
template <typename Check> std::shared_ptr<const MarkdownSyntax> ParseText(std::wstring_view text, Check&& check)
{
    MarkdownParser parser;
    parser.Begin(text, 1u, MarkdownProfile::RichMarkdown);
    return MarkdownParseReuseTests::Complete(parser, check);
}
// How many blocks of `after` are not blocks of `before` (by identity), and whether every block of `after` before the first
// rebuilt one and after the last one is shared.
struct Sharing
{
    std::size_t blocks{}, rebuilt{}, shared{};
    bool contiguous = true; // the rebuilt blocks are one run
};
inline Sharing Compare(const MarkdownSyntax& before, const MarkdownSyntax& after)
{
    const auto old = Access::Blocks(before), now = Access::Blocks(after);
    Sharing result;
    result.blocks    = now.size();
    std::size_t runs = 0u;
    bool inRun       = false;
    for (const auto* block : now)
    {
        const bool shared = std::find(old.begin(), old.end(), block) != old.end();
        result.shared += shared;
        result.rebuilt += ! shared;
        if (! shared && ! inRun)
            ++runs;
        inRun = ! shared;
    }
    result.contiguous = runs <= 1u;
    return result;
}

// ---- 1. Sharing after one-character and structural edits ---------------------------------------------------------------
template <typename Check> inline void SharingAfterEdits(Check&& check)
{
    std::wstring base;
    for (unsigned paragraph = 0u; paragraph < 12u; ++paragraph)
        base += std::format(L"Paragraph {} with *emphasis* and a [link](https://example.com/{}).\n\n", paragraph, paragraph);
    struct Case
    {
        const char* name;
        std::wstring source;
        std::size_t first, last;
        std::wstring insert;
        std::size_t maximumRebuilt; // stored blocks the edit may rebuild
        bool windowParse = true;    // no full parse (counted by markdownInlineFullReparses)
    };
    const auto at        = [&](std::wstring_view text, std::wstring_view marker) { return text.find(marker); };
    const auto openFence = base + L"```\ncode\n\nTail paragraph.\n\nMore.\n";
    const auto withRef   = std::wstring(L"[key]: /target\n\n") + base + L"Uses [key].\n";
    const auto withNote  = base + L"A note[^n].\n\n[^n]: The note.\n";
    const Case cases[]   = {
        {"first block", base, 3u, 3u, L"x", 2u},
        {"middle block", base, at(base, L"Paragraph 6") + 5u, at(base, L"Paragraph 6") + 5u, L"x", 2u},
        {"last block", base, base.size() - 4u, base.size() - 4u, L"x", 2u},
        {"split a block", base, at(base, L"Paragraph 6") + 12u, at(base, L"Paragraph 6") + 12u, L"\n\n", 4u},
        {"merge two blocks", base, at(base, L"Paragraph 7") - 2u, at(base, L"Paragraph 7"), L"", 3u},
        {"delete whole blocks", base, at(base, L"Paragraph 4"), at(base, L"Paragraph 7"), L"", 1u},
        {"open a fence", base, at(base, L"Paragraph 6"), at(base, L"Paragraph 6"), L"```\n", 64u},
        {"close a fence", openFence, at(openFence, L"code\n") + 5u, at(openFence, L"code\n") + 5u, L"```\n", 64u},
        {"change a reference definition", withRef, 7u, 8u, L"T", 64u, false},
        {"edit next to a footnote reference", withNote, at(withNote, L"A note") + 1u, at(withNote, L"A note") + 1u, L"x", 2u},
        {"change a footnote label", withNote, at(withNote, L"[^n]:") + 2u, at(withNote, L"[^n]:") + 3u, L"m", 64u, false},
    };
    for (const auto& item : cases)
    {
        Document document(item.source);
        MarkdownParser parser;
        const auto before       = Parse(parser, document, check);
        const auto beforeDigest = Revision5Shapes::Hash(*before);
        const auto selection    = item.first + item.insert.size();
        document.Replace(item.first, item.last, item.insert, {selection, selection});
        DxUi::Detail::WorkCounterScope scope;
        const auto after   = Parse(parser, document, check);
        const auto work    = scope.Delta().rich;
        const auto sharing = Compare(*before, *after);
        MarkdownParser fresh;
        fresh.Begin(document.Text(), document.Revision(), MarkdownProfile::RichMarkdown);
        const auto expected   = MarkdownParseReuseTests::Complete(fresh, check);
        const auto difference = MarkdownParseReuseTests::FirstDifference(*after, *expected);
        std::cout << std::format("  W7.1 sharing {}: {} blocks, {} rebuilt, {} shared, {} full parses, {} source units copied, {} bytes copied{}\n",
                                 item.name,
                                 sharing.blocks,
                                 sharing.rebuilt,
                                 sharing.shared,
                                 work.markdownInlineFullReparses,
                                 work.markdownSourceUnitsCopied,
                                 work.markdownBytesCopied,
                                 difference.empty() ? "" : " DIFFERENCE " + difference);
        check(difference.empty(), "a parse that shares blocks publishes what a fresh parse publishes");
        check(work.markdownNodesCopied == 0u, "no node is copied from the previous parse");
        check(item.windowParse == (work.markdownInlineFullReparses == 0u), "an edit with document-wide effect takes the full path, any other a window");
        if (item.windowParse)
            check(sharing.contiguous && sharing.rebuilt <= item.maximumRebuilt && sharing.shared + sharing.rebuilt == sharing.blocks,
                  "only the blocks around the edit are rebuilt; every other block of the new parse IS the previous parse's");
        check(Revision5Shapes::Hash(*before) == beforeDigest, "a held parse reads its old values after the next one exists");
    }
}

// ---- 2. The text sequence across real stored pieces --------------------------------------------------------------------
template <typename Check> inline void TextSequenceAcrossPieces(Check&& check)
{
    // Five root entries: "alpha\r\n" [0, 7), "\r\n" [7, 9), "beta gamma\n" [9, 20), "\n" [20, 21), "delta" [21, 26).
    const std::wstring_view text = L"alpha\r\n\r\nbeta gamma\n\ndelta";
    const auto syntax            = ParseText(text, check);
    const auto source            = syntax->Source();
    check(syntax->Blocks().size() == 5u && Access::Blocks(*syntax).size() == 5u, "each root entry is its own stored piece");
    std::wstring_view view;
    check(Detail::TextWindow::Piece(source, 0u, 7u, view) && view == L"alpha\r\n", "a range inside one piece is a view");
    check(! Detail::TextWindow::Piece(source, 6u, 8u, view), "a range across two pieces is not one piece");
    // Equality and searches whose match starts in one piece and ends in another.
    check(source == text && source.Equals(text) && text == source, "== and Equals compare across every piece");
    check(! source.Equals(L"alpha\r\n\r\nbeta gamma\n\ndeltA") && ! source.Equals(L"alpha"), "a difference in the last piece is seen");
    check(source.find(L"\r\n\r\nbeta") == 5u, "find of a text that crosses three pieces");
    check(source.find(L'b') == 9u && source.find(L'd') == 21u, "find of a unit that is a piece's first unit");
    check(source.find(L'\n', 7u) == 8u && source.find(L"a\n\nd") == 18u, "find of a piece's last unit, and a match through a one-unit piece");
    check(source.find_first_of(L"\r\n", 5u) == 5u && source.find_first_of(L"\n", 9u) == 19u && source.find_first_of(L"z") == TextSequence::npos,
          "find_first_of from inside one piece into the next");
    check(source.find_last_of(L"\r") == 7u && source.find_last_of(L"\n", 20u) == 20u && source.find_last_of(L"a", 8u) == 4u,
          "find_last_of backwards across pieces");
    // Slices: one piece is a view of the publication, two pieces assemble in the buffer.
    std::wstring buffer;
    check(source.Slice(5u, 12u, buffer) == L"\r\n\r\nbet" && ! buffer.empty(), "a slice across pieces assembles in the buffer");
    buffer.clear();
    check(source.Slice(9u, 20u, buffer) == L"beta gamma\n" && buffer.empty(), "a slice of exactly one piece is a view");
    check(syntax->Slice({20u, 22u}, buffer) == L"\nd", "the syntax's Slice assembles across a one-unit piece");
    std::wstring copy;
    source.CopyTo(copy);
    check(copy == text, "CopyTo assembles every piece");
    check(source.front() == L'a' && source.back() == L'a' && source[6u] == L'\n' && source[7u] == L'\r', "front, back and units at piece edges");
    // Edit boundaries at piece edges: CR|LF inside a piece is not a boundary, a piece edge between two line endings is.
    check(! IsEditBoundary(source, 6u) && IsEditBoundary(source, 7u) && IsEditBoundary(source, 9u) && IsEditBoundary(source, 21u) &&
              IsEditBoundary(source, 26u),
          "IsEditBoundary at piece edges is the answer over one string");
    for (std::size_t offset = 0u; offset <= text.size(); ++offset)
        check(IsEditBoundary(source, offset) == IsEditBoundary(text, offset), "IsEditBoundary equals the one-string answer at every offset");
    // A surrogate pair never has its halves in two pieces: pieces end at line ends.
    const auto pair = ParseText(L"a\U0001F600\n\n\U0001F600b", check);
    for (const auto& root : pair->Blocks())
        check(root.source.first == 0u || ! DxUi::IsUtf16TrailSurrogate(pair->Source()[root.source.first]), "a piece never starts inside a surrogate pair");
    // SliceInBlock: a range inside one block is a view; an empty range is accepted at every offset.
    check(syntax->SliceInBlock({9u, 13u}) == L"beta" && syntax->SliceInBlock({7u, 7u}).empty() && syntax->SliceInBlock({26u, 26u}).empty(),
          "SliceInBlock inside one block and empty anywhere");
}

// ---- 3. The same shared block read through two publications at different offsets -------------------------------------
template <typename Check> inline void SharedLinesAtTwoOffsets(Check&& check)
{
    const std::wstring tail = L"> quoted line one\n> quoted line two\n";
    Document document(L"Head.\n\n" + tail);
    MarkdownParser parser;
    const auto first = Parse(parser, document, check);
    document.Replace(0u, 0u, L"Longer ", {7u, 7u});
    const auto second  = Parse(parser, document, check);
    const auto quoteOf = [](const MarkdownSyntax& syntax)
    {
        for (std::size_t index = 0u; index < syntax.Nodes().size(); ++index)
            if (syntax.Nodes()[index].block.kind == MarkdownBlockKind::Paragraph && syntax.Nodes()[index].parent != 0u)
                return index;
        return MarkdownNoNode;
    };
    const auto a = quoteOf(*first), b = quoteOf(*second);
    check(a != MarkdownNoNode && b != MarkdownNoNode, "both publications hold the quoted paragraph");
    const auto blocksA = Access::Blocks(*first), blocksB = Access::Blocks(*second);
    check(std::find(blocksA.begin(), blocksA.end(), blocksB.back()) != blocksA.end(), "the quote's block is shared by both publications");
    // Both sequences and their iterators alive at once, each with its publication's absolute values.
    const auto linesA = first->Nodes()[a].lines, linesB = second->Nodes()[b].lines;
    auto itA = linesA.begin(), itB = linesB.begin();
    check(linesA.size() == 2u && linesB.size() == 2u, "the shared paragraph has its two lines in both");
    for (std::size_t line = 0u; line < 2u; ++line, ++itA, ++itB)
    {
        check(itB->source.first == itA->source.first + 7u && linesB[line].source.last == linesA[line].source.last + 7u,
              "the same stored lines read at each publication's offset");
        check(first->SliceInBlock(itA->source) == second->SliceInBlock(itB->source), "and name the same text");
    }
}

// ---- 4. The index's shape over a long random session -------------------------------------------------------------------
inline std::size_t LeafBound(std::size_t blocks) noexcept
{
    return (blocks + Detail::kLeafMinimum - 1u) / Detail::kLeafMinimum + 1u;
}
template <typename Check> inline void IndexShapeOverRandomSession(Check&& check, std::size_t edits)
{
    std::mt19937_64 random(0x5157u);
    const auto pick = [&](std::size_t count) { return std::uniform_int_distribution<std::size_t>(0u, count - 1u)(random); };
    std::wstring text;
    for (unsigned paragraph = 0u; paragraph < 400u; ++paragraph)
        text += std::format(L"Block {}.\n\n", paragraph);
    Document document(text);
    MarkdownParser parser;
    auto syntax          = Parse(parser, document, check);
    std::size_t lastFull = syntax->Source().size(), retentionViolations = 0u;
    std::size_t worstLeaves = 0u, worstRoot = 0u, violations = 0u, worstWindow = 0u, fullParses = 0u;
    double worstRetention = 0.0;
    for (std::size_t edit = 0u; edit < edits; ++edit)
    {
        const auto current = document.Text();
        const auto kind    = pick(4u);
        auto first         = pick(current.size() + 1u);
        while (first > 0u && current[first - 1u] != L'\n')
            --first;
        std::wstring insert;
        std::size_t last = first;
        if (kind == 0u)
            insert = std::format(L"New {}.\n\n", edit);
        else if (kind == 1u)
            insert = L"\n";
        else if (kind == 2u)
        {
            last = (std::min)(current.size(), first + 1u + pick(60u));
            while (last < current.size() && current[last - 1u] != L'\n')
                ++last;
        }
        else
            insert = L"x";
        if (current.size() - (last - first) + insert.size() > Document::MaximumUnits)
            continue;
        document.Replace(first, last, insert, {first + insert.size(), first + insert.size()});
        DxUi::Detail::WorkCounterScope scope;
        const auto before = syntax;
        syntax            = Parse(parser, document, check);
        if (Compare(*before, *syntax).shared == 0u)
            lastFull = syntax->Source().size();
        retentionViolations += Access::RetainedTextUnits(*syntax) > 2u * syntax->Source().size() + lastFull;
        const auto work = scope.Delta().rich;
        worstWindow     = (std::max<std::size_t>)(worstWindow, work.markdownSourceUnitsCopied);
        fullParses += work.markdownSourceUnitsCopied == syntax->Source().size() && syntax->Source().size() > 200u;
        const auto blocks = Access::Blocks(*syntax).size();
        const auto leaves = Access::Leaves(*syntax);
        const auto root   = Access::RootBytes(*syntax);
        worstLeaves       = (std::max)(worstLeaves, leaves);
        worstRoot         = (std::max)(worstRoot, root);
        violations += leaves > LeafBound(blocks) || root != leaves * sizeof(Detail::IndexEntry);
        const auto retained =
            static_cast<double>(Access::RetainedTextUnits(*syntax)) / static_cast<double>((std::max<std::size_t>)(1u, syntax->Source().size()));
        worstRetention = (std::max)(worstRetention, retained);
    }
    std::cout << std::format("  W7.1 index session: {} edits, worst leaves {}, worst root bytes {}, worst retained/live text {:.2f}, bound violations {}, "
                             "largest window {} units, whole-text parses {}\n",
                             edits,
                             worstLeaves,
                             worstRoot,
                             worstRetention,
                             violations,
                             worstWindow,
                             fullParses);
    check(violations == 0u, "after every edit the index has at most ceil(N / 32) + 1 leaves and one root entry per leaf");
    check(retentionViolations == 0u, "after every edit the text kept alive is at most twice the live text plus the last full parse's");
}

// ---- 5. Non-assembling readers on ranges that touch or cross a storage boundary -----------------------------------------
template <typename Check> inline void CommandReadersAtPieceEdges(Check&& check)
{
    // Thematic break at an empty line between two blocks: the rule's line ending is the document's CRLF (a literal).
    {
        const auto syntax = ParseText(L"alpha\r\n\r\nbeta\r\n", check);
        check(CanInsertThematicBreak(*syntax, Selection{7u, 7u}), "a rule fits the empty line between two blocks");
    }
    // IsSingleLineCommandSelection: across two pieces it is multi-line; up to a piece's last unit before its EOL it is not.
    {
        const auto syntax = ParseText(L"alpha\n\nbeta\n", check);
        check(! IsSingleLineCommandSelection(*syntax, Selection{2u, 9u}) && IsSingleLineCommandSelection(*syntax, Selection{7u, 11u}) &&
                  IsSingleLineCommandSelection(*syntax, Selection{0u, 5u}) && ! IsSingleLineCommandSelection(*syntax, Selection{0u, 6u}),
              "single-line selections are judged over units across pieces");
        check(! CanInsertMath(*syntax, Selection{2u, 9u}, L"", false) && CanInsertMath(*syntax, Selection{7u, 11u}, L"", false),
              "math over a selection across pieces is refused (multi-line); inside one piece it is admitted");
        check(! CanInsertEscapedText(*syntax, Selection{2u, 9u}, L"") && CanInsertEscapedText(*syntax, Selection{7u, 11u}, L""),
              "escaped text over a selection across pieces is refused; inside one piece it is admitted");
        check(CanInsertMath(*syntax, Selection{7u, 7u}, L"x", false) && CanInsertEscapedText(*syntax, Selection{7u, 7u}, L"*"),
              "an insertion at a piece's first unit reads the previous piece's last unit");
    }
    // JoinVisibleBody: a code span at the very start of a block (its range touches the piece edge).
    {
        const auto syntax = ParseText(L"first\n\n` code `\n", check);
        bool simple       = false;
        check(FindJoinLeaf(*syntax, Selection{7u, 7u}, true, &simple).has_value(), "a backward join at a block whose first inline is code");
    }
    // CodeExitPrefix: a fence inside a quote whose line starts its block; the prefix range starts at the piece edge.
    {
        const auto syntax = ParseText(L"para\n\n> ```\n> code\n> ```\n", check);
        const auto caret  = std::wstring_view(L"para\n\n> ```\n> co").size();
        check(FindExitCodeBlock(*syntax, Selection{caret, caret}).has_value(), "a fence in a quote is exited with its prefix read in its block");
        check(FindCodeLanguageTarget(*syntax, Selection{caret, caret}, L"cpp").has_value(), "its info line is found from the block's first unit");
    }
    // CommandOuterOffset (Columns over units): a heading inside a footnote definition that starts its block.
    {
        const auto syntax = ParseText(L"text[^n]\n\n[^n]:\ttabbed note\n", check);
        const auto caret  = std::wstring_view(L"text[^n]\n\n[^n]:\ttab").size();
        check(CanSetHeading(*syntax, Selection{caret, caret}, 2u), "heading admission in a footnote definition reads its prefix columns in place");
        check(FindCommandFootnoteOwner(*syntax, Selection{caret, caret}).has_value(), "the footnote owner is found from a block's first unit");
    }
}
// ---- 6. CR and LF that join across a cut (string requests: a document refuses an edit that joins them) ------------------
template <typename Check> inline void CrLfJoinsAcrossCuts(Check&& check)
{
    struct Case
    {
        std::wstring_view before, after;
    };
    const Case cases[] = {
        {L"a\rX\nb\n\nc\n", L"a\r\nb\n\nc\n"},
        {L"a\n\nb\rX\nc\n\nd\n", L"a\n\nb\r\nc\n\nd\n"},
        {L"a\r\rb\r\rc\r", L"a\r\n\rb\r\rc\r"},
        {L"a\r\n\r\nb\r\n\r\nc\r\n", L"a\r\n\r\nb\r\r\nc\r\n"},
        {L"p\n\nq\r", L"p\n\nq\r\n"},
        {L"p\n\nq\r\nr\n", L"p\n\nq\rr\n"},
    };
    for (const auto& item : cases)
    {
        MarkdownParser parser, fresh;
        parser.Begin(item.before, 1u, MarkdownProfile::RichMarkdown);
        static_cast<void>(MarkdownParseReuseTests::Complete(parser, check));
        parser.Begin(item.after, 2u, MarkdownProfile::RichMarkdown);
        const auto changed = MarkdownParseReuseTests::Complete(parser, check);
        fresh.Begin(item.after, 2u, MarkdownProfile::RichMarkdown);
        const auto expected   = MarkdownParseReuseTests::Complete(fresh, check);
        const auto difference = MarkdownParseReuseTests::FirstDifference(*changed, *expected);
        if (! difference.empty())
            std::cout << std::format("  CR/LF cut case \"{}\": {}\n", MarkdownParseReuseTests::Escape(item.after), difference);
        check(difference.empty(), "a CR and an LF that join across a window's edge parse as one line ending");
    }
}

// ---- 7. Text retention when small blocks are made beside a large one and the large one goes away ------------------------
template <typename Check> inline void RetentionBesideALargeBlock(Check&& check)
{
    std::wstring text = L"Intro paragraph.\n\n```\n";
    for (unsigned line = 0u; line < 1500u; ++line)
        text += std::format(L"line {} of the fence;\n", line);
    text += L"```\n\nAfter the fence.\n";
    Document document(text);
    MarkdownParser parser;
    auto syntax          = Parse(parser, document, check);
    const auto fenceEnd  = text.find(L"```\n\nAfter") + 4u;
    std::size_t lastFull = syntax->Source().size(), violations = 0u;
    double worst       = 0.0;
    const auto measure = [&](const std::shared_ptr<const MarkdownSyntax>& before)
    {
        if (Compare(*before, *syntax).shared == 0u)
            lastFull = syntax->Source().size();
        const auto retained = Access::RetainedTextUnits(*syntax);
        violations += retained > 2u * syntax->Source().size() + lastFull;
        worst = (std::max)(worst, static_cast<double>(retained) / static_cast<double>(syntax->Source().size()));
    };
    // Enter pressed repeatedly right after the fence: each window holds the fence, every new blank line is small.
    for (unsigned press = 0u; press < 200u; ++press)
    {
        document.Replace(fenceEnd, fenceEnd, L"\n", {fenceEnd + 1u, fenceEnd + 1u});
        const auto before = syntax;
        syntax            = Parse(parser, document, check);
        measure(before);
    }
    // Then the fence shrinks from its end, a few units at a time, and at last goes as a whole.
    const auto open = document.Text().find(L"```\n");
    for (unsigned cut = 0u; cut < 20u; ++cut)
    {
        const auto current = document.Text();
        const auto close   = current.find(L"```\n", open + 4u);
        if (close == std::wstring::npos || close < open + 40u)
            break;
        document.Replace(close - 30u, close, L"", {close - 30u, close - 30u});
        const auto before = syntax;
        syntax            = Parse(parser, document, check);
        measure(before);
    }
    {
        const auto current = document.Text();
        const auto close   = current.find(L"```\n", open + 4u) + 4u;
        document.Replace(open, close, L"", {open, open});
        const auto before = syntax;
        syntax            = Parse(parser, document, check);
        measure(before);
    }
    std::cout << std::format("  W7.1 retention beside a large block: worst retained/live text {:.2f}, bound violations {}\n", worst, violations);
    check(violations == 0u, "small blocks made beside a large one never keep its window alive beyond the bound");
}
} // namespace MarkdownBlockStorageTests
