#include "Controls.Tests.RichDocument.h"
#include "Controls.Tests.DxUiTestHelpers.h"
#include "Support.Tests.RichTextStateReplacement.h"
#include <DxUi/RichDocument.h>
#include <atomic>
#include <random>
#include <thread>
namespace
{
using namespace DxUi::RichText;
void TestRichDocumentPrototypeContracts()
{
    Document document(L"A\U0001f600\r\n\u03b2");
    const auto saved    = document.Snapshot();
    const auto revision = document.Revision();
    document.SetSelection({1, 3});
    Require(document.ReplaceSelection(L"Unicode"), "replace supplementary scalar");
    Require(saved.Text() == L"A\U0001f600\r\n\u03b2", "immutable snapshot");
    Require(document.Text() == L"AUnicode\r\n\u03b2", "replace retains CRLF and Greek");
    Require(document.Undo() && document.Text() == saved.Text(), "undo text");
    Require(document.GetSelection() == Selection{1, 3}, "undo selection");
    Require(document.Revision() > revision, "revision monotonic on undo");
    Require(document.Redo(), "redo");
    Require(document.GetSelection() == Selection{8, 8}, "redo selection");
    document.Undo();
    document.SetSelection({0, 0});
    document.ReplaceSelection(L"Z");
    Require(! document.CanRedo(), "new edit clears redo");
    const auto before         = document.Text();
    const auto beforeRevision = document.Revision();
    bool changed              = true;
    Require(document.TrySetSelection({3, 3}) == SourceResult::InvalidRange && document.TryReplace(3, 3, L"X", {0, 0}, changed) == SourceResult::InvalidRange &&
                ! changed,
            "checked admission rejects a split surrogate without a transaction");
    Require(document.TryReplace(0, 0, std::wstring(1, 0xd800), {0, 0}, changed) == SourceResult::InvalidSource && ! changed &&
                document.TryReplace(0, 0, L"X", {999, 999}, changed) == SourceResult::InvalidRange && ! changed,
            "checked admission rejects invalid source and future selection");
    Require(document.TryReset(std::wstring(Document::MaximumUnits + 1u, L'x')) == SourceResult::CapacityExceeded && document.Text() == before &&
                document.Revision() == beforeRevision,
            "checked reset refuses over-capacity source atomically");
    const auto beforeSelection = document.GetSelection();
    Require(document.TryReplaceWholeText(L"ok", {3u, 3u}, changed) == SourceResult::InvalidRange && ! changed &&
                document.TryReplaceTransient(std::wstring(1u, 0xd800), {}, changed) == SourceResult::InvalidSource && ! changed && document.Text() == before &&
                document.Revision() == beforeRevision && document.GetSelection() == beforeSelection,
            "checked whole and transient refusals preserve the active document");
    Require(document.Text() == before && document.Revision() == beforeRevision, "rejected edits atomic");
    Require(document.TrySetSelection({5, 5}) == SourceResult::InvalidRange, "CRLF split rejected");
    const std::string utf8 = "\xef\xbb\xbf# caf\xc3\xa9\r\n\xf0\x9f\x98\x80";
    Require(EncodeUtf8(DecodeUtf8(utf8)) == utf8, "UTF-8 BOM line endings byte identity");
    std::wstring decoded;
    Require(TryDecodeUtf8("\xc0\x80", decoded) == SourceResult::InvalidSource, "overlong UTF-8 rejected");
    const std::string countedUtf8("a\0b\0", 4u);
    const auto countedUtf16 = DecodeUtf8(countedUtf8);
    Require(countedUtf16 == std::wstring(L"a\0b\0", 4u) && EncodeUtf8(countedUtf16) == countedUtf8,
            "source codecs preserve counted NUL and all following bytes");
    Require(IsValidSourceUtf16(countedUtf16) && ! IsValidUtf16(countedUtf16), "source admission is independent of strict Win32 string validation");
    Document countedDocument(countedUtf16);
    countedDocument.SetSelection({2u, 2u});
    Require(countedDocument.Length() == 4u && countedDocument.ReplaceSelection(L"X") && countedDocument.Undo() && countedDocument.Text() == countedUtf16,
            "counted source edits and undo retain the entire NUL-containing document");
    Document full(std::wstring(Document::MaximumUnits, L'x'));
    Require(full.TryReplace(0u, 0u, L"x", {1u, 1u}, changed) == SourceResult::CapacityExceeded && ! changed && full.Length() == Document::MaximumUnits &&
                ! full.CanUndo(),
            "checked replacement refuses capacity without changing history");
    Require(full.TryReplaceSelection(L"x", changed) == SourceResult::CapacityExceeded && ! changed, "prototype size limit");
    Require(full.Length() == Document::MaximumUnits, "limit atomic");
    Document random;
    Require(random.TryReplace(0u, 0u, L"a", {1u, 1u}, changed) == SourceResult::Success && changed && random.Undo() && random.Text().empty(),
            "checked replacement records the ordinary undo transaction");
    std::wstring oracle;
    std::mt19937 generator(47);
    for (unsigned i = 0; i < 1000; ++i)
    {
        const auto first = generator() % (oracle.size() + 1), last = first + generator() % (oracle.size() - first + 1);
        std::wstring insert(generator() % 5, static_cast<wchar_t>(L'a' + generator() % 26));
        oracle.replace(first, last - first, insert);
        const auto caret = first + insert.size();
        random.Replace(first, last, insert, {caret, caret});
        Require(random.Text() == oracle, "independent randomized string oracle");
    }
    Document bounded;
    for (std::size_t i = 0; i < Document::MaximumHistory + 20; ++i)
        bounded.ReplaceSelection(L"x");
    std::size_t count = 0;
    while (bounded.Undo())
        ++count;
    Require(count == Document::MaximumHistory, "bounded history");
}
void TestRichDocumentSlicesAndJoinedBoundaries()
{
    Document document(L"A\rB\U0001f600C");
    const auto before = document.Snapshot();
    document.Replace(2, 2, L"\n", {3, 3});
    const auto joined = document.Snapshot();
    Require(joined.Text() == L"A\r\nB\U0001f600C", "piece join creates exact CRLF source");
    Require(! joined.IsBoundary(2) && ! joined.IsBoundary(5), "joined CRLF and scalar cannot be split");
    Require(joined.Slice(1, 3) == L"\r\n" && joined.Slice(4, 6) == L"\U0001f600", "slices span immutable pieces");
    Require(joined.Slice(0, 0).empty() && before.Text() == L"A\rB\U0001f600C", "empty range and earlier snapshot");
    std::wstring slice = L"unchanged";
    Require(joined.TrySlice(0, 2, slice) == SourceResult::InvalidRange && joined.TrySlice(6, 5, slice) == SourceResult::InvalidRange &&
                joined.TrySlice(0, 999, slice) == SourceResult::InvalidRange && slice == L"unchanged",
            "invalid slices leave output unchanged");
    Require(! joined.IsBoundary(999), "snapshot boundary out of range is false");
    const auto revision = document.Revision();
    bool changed        = false;
    Require(document.TryReplace(0, 0, L"", {2, 2}, changed) == SourceResult::InvalidRange && ! changed, "future no-op selection rejects CRLF split");
    Require(document.Revision() == revision && document.GetSelection() == Selection{3, 3}, "rejection preserves selection/revision");
    document.Undo();
    const auto undone = document.Revision();
    Require(! document.Replace(0, 1, L"A", {1, 1}), "identical replacement is no transaction");
    Require(document.Revision() == undone && document.CanRedo(), "no-op preserves redo and revision");
    document.Redo();
    document.Reset(L"reset");
    Require(document.GetSelection() == Selection{} && ! document.CanUndo() && ! document.CanRedo(), "reset clears history and selection");
    Require(joined.Text() == L"A\r\nB\U0001f600C", "snapshot survives reset and history retirement");
    Document cr(L"A\rB");
    Require(cr.TryReplace(2, 2, L"\n", {2, 2}, changed) == SourceResult::InvalidRange && ! changed, "future selection rejected across a new piece join");
    Require(cr.Text() == L"A\rB" && ! cr.CanUndo(), "joined-boundary failure publishes nothing");
}

void TestRichDocumentSnapshotMatchesText()
{
    Document document(L"A\rB\U0001f600C\nD");
    auto snapshot = document.Snapshot();
    document.Replace(2u, 2u, L"\n", {3u, 3u});
    snapshot = document.Snapshot();
    Require(snapshot.MatchesText(L"A\r\nB\U0001f600C\nD"), "exact comparison walks fragmented UTF-16/CRLF source");
    Require(! snapshot.MatchesText(L"A\r\nB\U0001f600C\nE") && ! snapshot.MatchesText(L"A\r\nB\U0001f600C"),
            "comparison rejects same-length content and length mismatches");
    document.Replace(1u, 3u, L"xy", {3u, 3u});
    const auto edited = document.Snapshot();
    Require(edited.MatchesText(document.Text()) && ! edited.MatchesText(L"A\r\nB\U0001f600C\nD") && snapshot.MatchesText(L"A\r\nB\U0001f600C\nD"),
            "comparison follows current pieces while an earlier tree remains immutable");
    Document empty;
    Require(empty.Snapshot().MatchesText(L"") && ! SourceSnapshot{}.MatchesText(L""), "valid empty revisions match; default snapshots are not admitted");
}

void TestRichDocumentCrossPieceUnicodeOracle()
{
    const std::array<std::wstring, 5> tokens{L"a", L"\U0001f600", L"\r\n", L"\u03b2", L"a\u0301"};
    Document document;
    std::wstring oracle;
    std::mt19937 random(619);
    std::vector<SourceSnapshot> snapshots;
    std::vector<std::wstring> expected;
    for (unsigned round = 0; round < 1200; ++round)
    {
        std::vector<std::size_t> offsets;
        for (std::size_t i = 0; i <= oracle.size(); ++i)
            if (IsEditBoundary(oracle, i))
                offsets.push_back(i);
        auto first = offsets[random() % offsets.size()], last = offsets[random() % offsets.size()];
        if (first > last)
            std::swap(first, last);
        const auto& inserted = tokens[random() % tokens.size()];
        if (round % 31 == 0)
        {
            snapshots.push_back(document.Snapshot());
            expected.push_back(oracle);
        }
        oracle.replace(first, last - first, inserted);
        document.Replace(first, last, inserted, {first + inserted.size(), first + inserted.size()});
        Require(document.Text() == oracle, "independent Unicode/CRLF edit oracle across pieces");
        const auto snapshot = document.Snapshot();
        for (std::size_t i = 0; i <= oracle.size(); ++i)
            Require(snapshot.IsBoundary(i) == IsEditBoundary(oracle, i), "piece-aware boundary equals independent text boundary");
    }
    for (std::size_t i = 0; i < snapshots.size(); ++i)
        Require(snapshots[i].Text() == expected[i], "historical snapshots remain immutable across randomized edits");
}
void TestRichDocumentUnicodeCodecRejections()
{
    Require(EncodeUtf8(L"").empty() && DecodeUtf8("").empty(), "empty Unicode codec identity");
    std::wstring decoded = L"unchanged";
    std::string encoded  = "unchanged";
    for (const std::string bytes : {"\xc0\x80", "\xe2\x82", "\xed\xa0\x80", "\xf4\x90\x80\x80"})
        Require(TryDecodeUtf8(bytes, decoded) == SourceResult::InvalidSource && decoded == L"unchanged", "invalid UTF-8 rejected without output mutation");
    for (const auto& text : {std::wstring(1, 0xd800), std::wstring(1, 0xdc00)})
    {
        Require(! IsValidUtf16(text), "invalid UTF-16 detected without conversion");
        Require(TryEncodeUtf8(text, encoded) == SourceResult::InvalidSource && encoded == "unchanged", "invalid UTF-16 encoding rejected");
    }
    Require(TryEncodeUtf8(std::wstring(Document::MaximumUnits + 1, L'x'), encoded) == SourceResult::CapacityExceeded, "UTF-16 codec bound enforced");
    Require(TryDecodeUtf8(std::string(Document::MaximumUnits + 1, 'x'), decoded) == SourceResult::CapacityExceeded, "UTF-8 decoded bound enforced");
    const std::wstring counted(L"a\0b", 3u);
    Require(IsValidSourceUtf16(counted) && ! IsValidUtf16(counted) && DecodeUtf8(EncodeUtf8(counted)) == counted,
            "counted NUL round trips through explicit-length UTF-8 codecs");
    std::wstring maximum(Document::MaximumUnits, L'x');
    maximum.back() = L'\0';
    Require(DecodeUtf8(EncodeUtf8(maximum)) == maximum && Document(maximum).Length() == Document::MaximumUnits,
            "counted NUL remains valid at the unchanged 65,536-unit source limit");
    Document nulDocument(counted);
    nulDocument.SetSelection({1u, 2u});
    Require(nulDocument.ReplaceSelection(L"z") && nulDocument.Undo() && nulDocument.Text() == counted && nulDocument.Redo() && nulDocument.Text() == L"azb",
            "counted NUL remains an exact reversible source unit");
    const std::wstring source = L"\ufeff\u03b2\U0001f600\r\nx\ry\n";
    Require(DecodeUtf8(EncodeUtf8(source)) == source, "BOM supplementary scalar and mixed-newline codec identity");
}
void TestRichDocumentFragmentedSnapshotOracle()
{
    Document document(L"A\rB");
    document.Replace(2, 2, L"\n", {3, 3});
    std::wstring oracle = L"A\r\nB";
    document.SetSelection({document.Length(), document.Length()});
    constexpr std::size_t insertions = 4096u;
    const std::wstring token         = L"u\U0001f600\r\nv";
    for (std::size_t index = 0u; index < insertions; ++index)
    {
        Require(document.ReplaceSelection(token), "fragmented source appends one independent Unicode transaction");
        oracle += token;
    }
    const auto snapshot = document.Snapshot();
    Require(snapshot.Text() == oracle && snapshot.Length() == oracle.size(), "fragmented source matches an independent flat string");
    std::array<std::size_t, 8192> queries{};
    std::mt19937 random(638221u);
    std::size_t expected = 0u;
    for (auto& offset : queries)
    {
        offset = random() % (oracle.size() + 1u);
        expected += IsEditBoundary(oracle, offset) ? 1u : 0u;
    }
    std::array<double, 5> elapsed{};
    for (auto& trial : elapsed)
    {
        std::size_t actual = 0u;
        const auto started = std::chrono::steady_clock::now();
        for (const auto offset : queries)
            actual += snapshot.IsBoundary(offset) ? 1u : 0u;
        trial = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
        Require(actual == expected, "fragmented random-access boundary checksum matches flat UTF-16/CRLF oracle");
    }
    // Descriptive diagnostics only: no elapsed-time assertion on an uncontrolled host.
    // The root runner separately binds the test/source/artifact profile and default benchmark.
    std::cout << "RichDocument fragmented lookup diagnostic: insertions=" << insertions << " units=" << oracle.size() << " queries=" << queries.size()
              << " expected=" << expected << " documentBytes=" << sizeof(Document) << " snapshotBytes=" << sizeof(SourceSnapshot) << " trialMs=";
    for (const auto trial : elapsed)
        std::cout << trial << ',';
    std::cout << '\n';
    std::vector<std::size_t> boundaries;
    for (std::size_t offset = 0u; offset <= oracle.size(); ++offset)
        if (IsEditBoundary(oracle, offset))
            boundaries.push_back(offset);
    for (std::size_t probe = 0u; probe < 512u; ++probe)
    {
        const auto firstIndex = random() % boundaries.size();
        const auto lastIndex  = std::min(firstIndex + random() % 32u, boundaries.size() - 1u);
        const auto first = boundaries[firstIndex], last = boundaries[lastIndex];
        Require(snapshot.Slice(first, last) == oracle.substr(first, last - first), "fragmented slice skips unrelated pieces and preserves exact Unicode");
    }
    Require(snapshot.Slice(oracle.size(), oracle.size()).empty() && ! snapshot.IsBoundary(oracle.size() + 1u), "fragmented end and outside bounds");
    document.Reset(L"replacement");
    Require(snapshot.Slice(0u, oracle.size()) == oracle, "fragmented snapshot survives complete document/history retirement");
    Document coalesced(L"a\U0001f600\r\nb");
    coalesced.Replace(1u, 1u, L"Q", {2u, 2u});
    coalesced.Replace(1u, 2u, L"", {1u, 1u});
    Require(coalesced.Snapshot().Slice(1u, 5u) == L"\U0001f600\r\n", "removing an inserted piece rejoins the original buffer at correct offsets");
    Require(coalesced.Undo() && coalesced.Redo() && coalesced.Text() == L"a\U0001f600\r\nb", "coalesced offsets survive undo and redo");
}
void TestRichDocumentConcurrentSnapshotReads()
{
    Document document(L"A\rB");
    document.Replace(2u, 2u, L"\n", {3u, 3u});
    document.SetSelection({document.Length(), document.Length()});
    for (std::size_t index = 0u; index < 256u; ++index)
        document.ReplaceSelection(L"\U0001f600z");
    const auto snapshot = document.Snapshot();
    const auto expected = snapshot.Text();
    std::atomic<bool> valid{true};
    std::atomic<unsigned> publishedRound{0u}, observedRound{0u};
    std::thread reader([snapshot, &valid, &expected, &publishedRound, &observedRound]
    {
        for (unsigned round = 1u; round <= 256u; ++round)
        {
            while (publishedRound.load(std::memory_order_acquire) < round)
                std::this_thread::yield();
            if (snapshot.Slice(1u, 3u) != L"\r\n" || snapshot.Slice(4u, snapshot.Length()) != std::wstring_view(expected).substr(4u) ||
                snapshot.IsBoundary(2u) || snapshot.IsBoundary(5u))
                valid.store(false, std::memory_order_relaxed);
            observedRound.store(round, std::memory_order_release);
        }
    });
    for (unsigned round = 1u; round <= 256u; ++round)
    {
        document.Reset(L"new revision");
        document.ReplaceSelection(L"x");
        document.Undo();
        document.Redo();
        publishedRound.store(round, std::memory_order_release);
        while (observedRound.load(std::memory_order_acquire) < round)
            std::this_thread::yield();
    }
    reader.join();
    Require(valid.load(std::memory_order_relaxed) && snapshot.Text() == expected,
            "background snapshot reads remain immutable while the owner edits/resets history");
}
void TestRichDocumentUtf8ExactAdmissionLimits()
{
    const std::wstring maximumBmp(Document::MaximumUnits, L'\u4e00');
    const auto maximumBytes = EncodeUtf8(maximumBmp);
    Require(maximumBytes.size() == Document::MaximumUnits * 3u && DecodeUtf8(maximumBytes) == maximumBmp,
            "exact maximum three-byte BMP UTF8 source is admitted");
    std::wstring supplementary;
    for (size_t index = 0; index < Document::MaximumUnits / 2u; ++index)
        supplementary += L"\U0001f600";
    Require(DecodeUtf8(EncodeUtf8(supplementary)) == supplementary, "exact maximum supplementary UTF16 source is admitted");
    for (const auto bytes : {Document::MaximumUnits + 1u, Document::MaximumUnits * 3u + 1u})
    {
        std::wstring output;
        Require(TryDecodeUtf8(std::string(bytes, 'a'), output) == SourceResult::CapacityExceeded,
                "both impossible byte size and excessive decoded size have explicit capacity results");
    }
}
void TestRichDocumentFragmentedEditFixedTrials()
{
    std::wstring expected;
    for (size_t index = 0u; index < 4096u; ++index)
        expected += L"aX";
    expected.append(4096u, L'a');
    for (size_t trial = 0u; trial < 5u; ++trial)
    {
        Document document(std::wstring(8192u, L'a'));
        const auto started = std::chrono::steady_clock::now();
        for (size_t index = 0u; index < 4096u; ++index)
        {
            const auto position = index * 2u + 1u;
            document.Replace(position, position, L"X", {position + 1u, position + 1u});
        }
        const auto milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
        Require(document.Text() == expected, "fragmented edit trials match independently constructed source");
        size_t undos = 0u;
        while (document.Undo())
            ++undos;
        Require(undos == 128u, "timed fragmented transactions retain exactly the declared history bound");
        std::cout << "RichDocument edit trial=" << trial << " edits=4096 sourceUnits=" << expected.size() << " elapsedMs=" << milliseconds << '\n';
    }
}
void TestRichDocumentPersistentSplitMergeOracle()
{
    using namespace DxUi::RichText;
    Document document;
    std::wstring expected;
    std::vector<std::pair<SourceSnapshot, std::wstring>> retained;
    std::uint32_t random = 0x5a17421du;
    const auto next      = [&]()
    {
        random = random * 1664525u + 1013904223u;
        return random;
    };
    const auto boundary = [](std::wstring_view text, size_t position)
    {
        if (! position || position == text.size())
            return true;
        const auto left = static_cast<unsigned>(text[position - 1u]), right = static_cast<unsigned>(text[position]);
        return ! (left >= 0xd800u && left <= 0xdbffu && right >= 0xdc00u && right <= 0xdfffu) && ! (left == '\r' && right == '\n');
    };
    for (size_t round = 0u; round < 32u; ++round)
    {
        document.Reset(std::wstring(8192u, L'a'));
        expected.assign(8192u, L'a');
        for (size_t index = 0u; index < 2048u; ++index)
        {
            const auto position = index * 2u + 1u;
            document.Replace(position, position, L"X", {0u, 0u});
            expected.insert(position, L"X");
        }
        retained.emplace_back(document.Snapshot(), expected);
        // Keep tiny prefixes/suffixes after crossing many internal nodes,
        // then alternate prepend, append and interior edits on the survivors.
        const auto left = static_cast<size_t>(next() % 7u), right = expected.size() - static_cast<size_t>(next() % 7u);
        document.Replace(left, right, L"\U0001f600\r\n", {0u, 0u});
        expected.replace(left, right - left, L"\U0001f600\r\n");
        for (size_t operation = 0u; operation < 256u; ++operation)
        {
            size_t first = next() % (expected.size() + 1u), last = next() % (expected.size() + 1u);
            if (first > last)
                std::swap(first, last);
            while (! boundary(expected, first))
                --first;
            while (! boundary(expected, last))
                ++last;
            const std::wstring insertion = (operation % 3u == 0u) ? L"\r\n\U0001f600" : L"\u0915\u094d\u0915";
            const auto before            = expected;
            const auto changed           = document.Replace(first, last, insertion, {0u, 0u});
            expected.replace(first, last - first, insertion);
            Require(document.Text() == expected, "split/merge edits agree with an independent flat Unicode oracle");
            if (changed)
            {
                Require(document.Undo() && document.Text() == before, "cross-node undo preserves exact Unicode source");
                Require(document.Redo() && document.Text() == expected, "cross-node redo restores the expected source");
            }
            const auto snapshot = document.Snapshot();
            for (size_t position = 0u; position <= expected.size(); ++position)
                Require(snapshot.IsBoundary(position) == boundary(expected, position), "tree boundaries agree at every independent scalar/CRLF edge");
        }
        if (retained.size() > 8u)
            retained.erase(retained.begin());
        for (const auto& [snapshot, original] : retained)
            Require(snapshot.Text() == original, "retained snapshots survive later splits, merges, reset and history retirement");
    }
}

void TestRichDocumentEmptyMovedSnapshotsAndCrossNodeJoins()
{
    SourceSnapshot empty;
    Require(empty.Length() == 0u && empty.Text().empty() && empty.Slice(0u, 0u).empty() && empty.IsBoundary(0u) && ! empty.IsBoundary(SIZE_MAX),
            "default empty snapshot safely handles all empty and outside queries");
    Document document(L"\r");
    for (size_t index = 0u; index < 2048u; ++index)
        document.Replace(document.Length(), document.Length(), L"x", {0u, 0u});
    document.Replace(document.Length(), document.Length(), L"\n", {0u, 0u});
    const auto before   = document.Snapshot();
    const auto revision = document.Revision();
    bool changed        = false;
    Require(document.TryReplace(1u, document.Length() - 1u, L"", {1u, 1u}, changed) == SourceResult::InvalidRange && ! changed,
            "cross-node deletion cannot leave selection inside newly joined CRLF");
    Require(document.Snapshot().Text() == before.Text() && document.Revision() == revision, "invalid virtual future selection publishes no tree");
    document.Replace(1u, document.Length() - 1u, L"", {2u, 2u});
    Require(document.Text() == L"\r\n" && ! document.Snapshot().IsBoundary(1u), "cross-node deletion joins CRLF and retires removed subtrees");
    auto original    = document.Snapshot();
    const auto moved = std::move(original);
    Require(original.Length() == 0u && original.Text().empty() && moved.Text() == L"\r\n", "moved snapshot remains an empty queryable value");
    document.Replace(0u, 2u, L"", {0u, 0u});
    Require(document.Length() == 0u && document.Text().empty() && moved.Text() == L"\r\n" && before.Length() == 2050u,
            "deleting every subtree publishes empty storage without retiring captured snapshots");
    Require(document.Undo() && document.Text() == L"\r\n" && document.Redo() && document.Text().empty(), "empty-root undo and redo preserve source");
}
void TestRichDocumentMaximumFragmentationAndRepeatedRootCollapse()
{
    constexpr auto alternatingPairs = Document::MaximumUnits / 2u;
    Document document(std::wstring(alternatingPairs, L'a'));
    std::wstring expected;
    for (size_t index = 0u; index < alternatingPairs; ++index)
    {
        const auto position = index * 2u + 1u;
        document.Replace(position, position, L"X", {0u, 0u});
        expected += L"aX";
    }
    const auto maximum = document.Snapshot();
    Require(document.Length() == Document::MaximumUnits && document.Text() == expected,
            "maximum fragmented source matches an independent alternating flat oracle");
    for (size_t position = 0u; position <= expected.size(); ++position)
        Require(maximum.IsBoundary(position), "every ASCII boundary is reachable through the maximum-depth tree");
    for (size_t probe = 0u; probe < 512u; ++probe)
    {
        const auto first = probe * 127u;
        Require(maximum.Slice(first, first + 128u) == expected.substr(first, 128u), "cross-node slices retain exact maximum-size source");
    }
    bool changed = false;
    Require(document.TryReplace(1u, 1u, L"!", {0u, 0u}, changed) == SourceResult::CapacityExceeded && ! changed,
            "full fragmented source still rejects capacity overflow atomically");
    Require(document.Text() == expected, "capacity rejection preserves the maximum tree");
    document.Replace(1u, document.Length() - 1u, L"", {0u, 0u});
    Require(document.Text() == L"aX", "a multi-level middle deletion keeps only its two boundary pieces");
    for (size_t cycle = 0u; cycle < 128u; ++cycle)
    {
        for (size_t index = 0u; index < 256u; ++index)
            document.Replace(1u, 1u, L"y", {0u, 0u});
        Require(document.Text() == L"a" + std::wstring(256u, L'y') + L"X", "repeated prepend growth preserves the independent source");
        document.Replace(1u, document.Length() - 1u, L"", {0u, 0u});
        Require(document.Text() == L"aX", "repeated root collapse preserves both surviving ends");
    }
    Require(maximum.Text() == expected, "a maximum snapshot survives deep cuts and subsequent history retirement");
}

void TestRichDocumentManuscriptBufferBoundaries()
{
    constexpr size_t oldLimit = 65536u, manuscriptLimit = 262144u;
    Require(Document::MaximumUnits == manuscriptLimit, "the admitted manuscript has the agreed UTF-16 limit");
    for (const size_t units : {oldLimit - 1u, oldLimit, oldLimit + 1u, manuscriptLimit - 1u, manuscriptLimit})
    {
        std::wstring source(units, L'界');
        source.replace(9u, 2u, L"\r\n");
        if (units > oldLimit)
            source.replace(oldLimit - 1u, 2u, L"\r\n");
        if (units > 2u * oldLimit)
        {
            source.replace(2u * oldLimit - 2u, 2u, L"\U0001f600");
            source.replace(3u * oldLimit - 1u, 1u, L"\r");
        }
        Document opened(source);
        const auto snapshot = opened.Snapshot();
        Require(snapshot.Length() == units && snapshot.Text() == source, "large reads retain exact source at both document boundaries");
        Require(snapshot.LineStart(1u) == 11u, "an earlier CRLF retains its indexed line start");
        if (units > oldLimit)
        {
            Require(! snapshot.IsBoundary(oldLimit) && snapshot.LineStart(2u) == oldLimit + 1u, "a CRLF at the old limit is one break");
            Require(snapshot.Slice(oldLimit - 2u, oldLimit + 1u) == L"界\r\n", "a cross-buffer range returns its exact Unicode source");
        }
        if (units > 2u * oldLimit)
        {
            Require(! snapshot.IsBoundary(2u * oldLimit - 1u) && snapshot.UnitAt(2u * oldLimit - 2u) == L'\xd83d' && snapshot.LineStart(3u) == 3u * oldLimit,
                    "a surrogate pair and a later isolated CR keep their full-width source positions");
        }
        Document pasted;
        // Force the large insertion through a nontrivial splice with live text
        // on both sides, rather than only testing the reset/whole-root path.
        pasted.Reset(L"AB");
        pasted.SetSelection({2u, 1u});
        const auto inserted = units == manuscriptLimit ? units - 2u : (std::min)(units, manuscriptLimit - 2u);
        const std::wstring_view middle(source.data(), inserted);
        bool changed{};
        Require(pasted.TryReplace(1u, 1u, middle, {1u + inserted, 1u + inserted}, changed) == SourceResult::Success && changed &&
                    pasted.Text() == L"A" + std::wstring(middle) + L"B",
                "a multi-buffer paste publishes one complete source revision");
        Require(pasted.Undo() && pasted.Text() == L"AB" && pasted.GetSelection() == Selection{2u, 1u} && pasted.Redo() &&
                    pasted.GetSelection() == Selection{1u + inserted, 1u + inserted},
                "large paste keeps directed selection and exact undo/redo");
        Require(opened.TryReset(source + L'界') == (units == manuscriptLimit ? SourceResult::CapacityExceeded : SourceResult::Success),
                "the SDK rejects one unit over the manuscript limit");
        if (units == manuscriptLimit)
            Require(opened.Snapshot().IsSameRevision(snapshot), "overflow retains the manuscript revision");
    }
}

void TestRichDocumentBorrowedInputLifetime()
{
    std::wstring input = L"A\U0001f600\r\nB";
    const auto initial = input;
    Document document{std::wstring_view(input)};
    input.assign(2048u, L'x');
    Require(document.Text() == initial, "construction copies borrowed Unicode source before returning");
    const auto initialSnapshot = document.Snapshot();
    {
        std::wstring replacement = L"prefix\u0915\u094d\u0915suffix";
        document.Replace(0u, document.Length(), std::wstring_view(replacement).substr(6u, 3u), {3u, 3u});
        replacement.assign(4096u, L'z');
    }
    Require(document.Text() == L"\u0915\u094d\u0915" && initialSnapshot.Text() == initial,
            "replacement copies the borrowed substring while earlier snapshots remain immutable");
    document.SetSelection({0u, document.Length()});
    document.ReplaceSelection(std::wstring(L"\U0001f469\u200d\U0001f4bb"));
    Require(document.Text() == L"\U0001f469\u200d\U0001f4bb", "selection replacement outlives a temporary owning argument");
    document.Undo();
    const bool undo = document.CanUndo(), redo = document.CanRedo();
    const auto entryText      = document.Text();
    const auto entrySelection = document.GetSelection();
    {
        std::wstring preview = L"transient\r\n\U0001f600";
        document.ReplaceTransient(std::wstring_view(preview), {0u, 0u});
        preview.clear();
    }
    Require(document.Text() == L"transient\r\n\U0001f600" && ! document.CanUndo() && ! document.CanRedo() && ! document.Undo() && ! document.Redo(),
            "transient replacement owns its source and declines history commands while preview is active");
    document.ReplaceTransient(entryText, entrySelection);
    Require(document.Text() == entryText && document.CanUndo() == undo && document.CanRedo() == redo,
            "restoring transient entry re-enables the unchanged history");
    Document superseded;
    superseded.ReplaceSelection(L"base");
    superseded.ReplaceTransient(L"base\u4eee", {5u, 5u});
    Require(! superseded.Undo() && ! superseded.Redo() && superseded.Text() == L"base\u4eee",
            "undo and redo cannot publish an uncommitted composition preview");
    Require(superseded.ReplaceSelection(L"!") && superseded.Undo() && superseded.Text() == L"base" && superseded.Redo() && superseded.Text() == L"base\u4eee!",
            "an explicit recorded edit supersedes the preview and undoes to its entry source");
    {
        std::wstring reset = L"reset\r\n\U0001f600";
        document.Reset(std::wstring_view(reset));
        reset.assign(1024u, L'q');
    }
    Require(document.Text() == L"reset\r\n\U0001f600" && ! document.CanUndo() && ! document.CanRedo(),
            "reset owns the borrowed source and retires history only after success");
    const auto revision = document.Revision();
    const auto same     = document.Text();
    Require(! document.Replace(0u, document.Length(), std::wstring_view(same), {document.Length(), 0u}) &&
                document.GetSelection() == Selection{document.Length(), 0u} && document.Revision() == revision && same == document.Text(),
            "same-content view acknowledges selection without consuming caller storage");
}

} // namespace

void TestRichDocumentLocalizedRecordedStateReplacement()
{
    RichTextStateReplacementTests::Core(Require);
}
void RunRichDocumentTests()
{
    DXUI_RUN_TEST(TestRichDocumentLocalizedRecordedStateReplacement);
    DXUI_RUN_TEST(TestRichDocumentPrototypeContracts);
    DXUI_RUN_TEST(TestRichDocumentSlicesAndJoinedBoundaries);
    DXUI_RUN_TEST(TestRichDocumentSnapshotMatchesText);
    DXUI_RUN_TEST(TestRichDocumentCrossPieceUnicodeOracle);
    DXUI_RUN_TEST(TestRichDocumentUnicodeCodecRejections);
    DXUI_RUN_TEST(TestRichDocumentFragmentedSnapshotOracle);
    DXUI_RUN_TEST(TestRichDocumentConcurrentSnapshotReads);
    DXUI_RUN_TEST(TestRichDocumentUtf8ExactAdmissionLimits);
    DXUI_RUN_TEST(TestRichDocumentFragmentedEditFixedTrials);
    DXUI_RUN_TEST(TestRichDocumentPersistentSplitMergeOracle);
    DXUI_RUN_TEST(TestRichDocumentEmptyMovedSnapshotsAndCrossNodeJoins);
    DXUI_RUN_TEST(TestRichDocumentMaximumFragmentationAndRepeatedRootCollapse);
    DXUI_RUN_TEST(TestRichDocumentManuscriptBufferBoundaries);
    DXUI_RUN_TEST(TestRichDocumentBorrowedInputLifetime);
}
