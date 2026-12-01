#pragma once
// The price of typing where a parse needs the whole document (W7.1 commit 5, measured against the landed parser): on the
// FX8 full text with one footnote, a one-character insert far from it; and with reference-style links, a one-character
// insert inside a link reference definition. Per insert: block units scanned, leaves parsed, top-level roots reused, full
// inline reparses and parse time. Also the allocations of a first (whole) parse of FX8 default and full. Only counters both
// parsers have are read. Included by Embedded.Tests.Embedded.cpp after Embedded.Tests.MarkdownParseReuse.h (and its
// allocation counters).
#include <DxUi/MarkdownSyntax.h>
#include <DxUi/RichDocument.h>
#include <algorithm>
#include <chrono>
#include <format>
#include <iostream>
#include <string>

namespace ParseFullPathPrice
{
using namespace DxUi::RichText;

inline void MeasureTyping(const char* name, const std::wstring& text, std::size_t position, std::size_t inserts)
{
    Document document(text);
    MarkdownParser parser;
    const auto complete = [&]
    {
        parser.Begin(document.Snapshot(), document.Revision(), MarkdownProfile::RichMarkdown);
        while (parser.HasPendingPreparation())
            parser.Advance(1u << 16u);
        return parser.Published();
    };
    static_cast<void>(complete());
    std::uint64_t blockUnits = 0u, leaves = 0u, fullReparses = 0u, reusedRoots = 0u, pairingReads = 0u;
    double seconds = 0.0, best = 1e30;
    for (std::size_t insert = 0u; insert < inserts; ++insert)
    {
        const auto at = position + insert;
        document.Replace(at, at, std::wstring(1u, static_cast<wchar_t>(L'a' + insert % 26u)), {at + 1u, at + 1u});
        DxUi::Detail::WorkCounterScope scope;
        const auto start   = std::chrono::steady_clock::now();
        const auto syntax  = complete();
        const auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        seconds += elapsed;
        best            = (std::min)(best, elapsed);
        const auto work = scope.Delta().rich;
        pairingReads += work.markdownPairingOldNodesRead;
        blockUnits += work.markdownBlockUnitsScanned;
        leaves += work.markdownInlineLeavesParsed;
        fullReparses += work.markdownInlineFullReparses;
        reusedRoots += syntax->BlockStatistics().reusedClosedRoots;
    }
    const auto n = static_cast<double>(inserts);
    std::cout << std::format("  full-path price {}: {} inserts; per insert avg: block units scanned {:.0f}, leaves parsed {:.1f}, closed roots reused {:.1f}, "
                             "full inline reparses {:.2f}, pairing old nodes read {:.0f}, parse time {:.3f} ms, best {:.3f} ms (not judged, machine busy)\n",
                             name,
                             inserts,
                             static_cast<double>(blockUnits) / n,
                             static_cast<double>(leaves) / n,
                             static_cast<double>(reusedRoots) / n,
                             static_cast<double>(fullReparses) / n,
                             static_cast<double>(pairingReads) / n,
                             1000.0 * seconds / n,
                             1000.0 * best);
}
// The first parse of a document (a parser with no previous parse): C++ allocations and bytes requested, the most this
// thread's heap held during it and what the publication alone keeps (live bytes), after one warm-up parse so process-wide
// first-use state is not counted.
inline void MeasureFirstParse(const char* name, const std::wstring& text)
{
    const auto parse = [&]
    {
        MarkdownParser parser;
        parser.Begin(text, 1u, MarkdownProfile::RichMarkdown);
        while (parser.HasPendingPreparation())
            parser.Advance(1u << 16u);
        return parser.Published();
    };
    static_cast<void>(parse());
    allocations      = 0u;
    allocationBytes  = 0u;
    liveBytes        = 0;
    ptrdiff_t peak   = 0;
    liveBytesPeak    = &peak;
    countLiveBytes   = true;
    countAllocations = true;
    auto syntax      = parse();
    countAllocations = false;
    // What the publication holds once its parser and every transient are gone, and the most this thread held meanwhile.
    const auto retained = liveBytes;
    const auto units    = syntax->Source().size();
    syntax.reset();
    const auto left = liveBytes;
    countLiveBytes  = false;
    liveBytesPeak   = nullptr;
    std::cout << std::format("  first full parse {} ({} units): {} allocations, {} bytes requested; peak {} bytes, retained {} bytes, left after release {}\n",
                             name,
                             units,
                             allocations,
                             allocationBytes,
                             peak,
                             retained,
                             left);
}
inline void Measure()
{
    MeasureFirstParse("FX8 default", PerformanceFixtures::Fx8::BuildSource(PerformanceFixtures::Fx8::kSmallShape));
    MeasureFirstParse("FX8 full", PerformanceFixtures::Fx8::BuildSource(PerformanceFixtures::Fx8::kFullShape));
    const auto text = PerformanceFixtures::Fx8::BuildSource(PerformanceFixtures::Fx8::kFullShape);
    // One footnote: a reference in the second paragraph, its definition at the end; typing in the prose far from both.
    {
        auto withNote = text;
        withNote.insert(withNote.find(L"Paragraph 1 "), L"A sentence with a note[^n].\n\n");
        withNote += L"\n[^n]: The note's text.\n";
        MeasureTyping("FX8 full + one footnote, prose insert", withNote, withNote.find(L"Paragraph 40 ") + 9u, 40u);
    }
    // Reference-style links: three definitions and three uses; typing inside the first definition's destination.
    {
        auto withReferences = text;
        withReferences.insert(withReferences.find(L"Paragraph 2 "), L"[r1]: https://example.com/one\n\n[r2]: https://example.com/two\n\n[r3]: /three\n\n");
        withReferences.insert(withReferences.find(L"Paragraph 30 "), L"Uses [one][r1], [two][r2] and [r3].\n\n");
        const auto destination = withReferences.find(L"https://example.com/one") + 19u;
        MeasureTyping("FX8 full + reference links, insert inside a definition", withReferences, destination, 40u);
        MeasureTyping("FX8 full + reference links, prose insert", withReferences, withReferences.find(L"Paragraph 40 ") + 9u, 40u);
    }
    // The same with each definition followed by text in its paragraph, which leaves the old nodes out of source order (W7.1).
    {
        auto withReferences = text;
        withReferences.insert(withReferences.find(L"Paragraph 2 "),
                              L"[r1]: https://example.com/one\nText after it.\n\n[r2]: https://example.com/two\nMore text.\n\n[r3]: /three\nAnd more.\n\n");
        withReferences.insert(withReferences.find(L"Paragraph 30 "), L"Uses [one][r1], [two][r2] and [r3].\n\n");
        const auto destination = withReferences.find(L"https://example.com/one") + 19u;
        MeasureTyping("FX8 full + reference links followed by text, insert inside a definition", withReferences, destination, 40u);
        MeasureTyping("FX8 full + reference links followed by text, prose insert", withReferences, withReferences.find(L"Paragraph 40 ") + 9u, 40u);
    }
}
} // namespace ParseFullPathPrice
