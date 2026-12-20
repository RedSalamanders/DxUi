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

// The edit in flight, printed if a check ends the process (the projection oracle exits on its first difference).
struct Repro
{
    bool armed{};
    std::wstring before, after;
    std::string operation, profile;
};
Repro& CurrentRepro()
{
    static Repro repro;
    return repro;
}
void PrintRepro() noexcept
{
    const auto& repro = CurrentRepro();
    if (! repro.armed)
        return;
    std::cerr << "REPRO profile: " << repro.profile << "\nREPRO operation: " << repro.operation << "\nREPRO before (" << repro.before.size() << " units): \""
              << Escape(repro.before) << "\"\nREPRO after (" << repro.after.size() << " units): \"" << Escape(repro.after) << "\"\n"
              << std::flush;
}
void ArmRepro()
{
    static const bool registered = [] { return std::atexit(PrintRepro) == 0; }();
    static_cast<void>(registered);
    CurrentRepro().armed = true;
}
[[noreturn]] void SeamFail(const std::string& what)
{
    std::cerr << "FAIL semantic seam probe: " << what << '\n' << std::flush;
    std::exit(1);
}
void Expect(bool condition, const std::string& context, std::string_view what)
{
    if (! condition)
        SeamFail(std::format("{}: {}", context, what));
}

Revision5Shapes::Element Shape(const SemanticElement& element)
{
    Revision5Shapes::Element copy;
    copy.role               = element.role;
    copy.source             = element.source;
    copy.display            = element.display;
    copy.taskMarker         = element.taskMarker;
    copy.parent             = element.parent;
    copy.firstChild         = element.firstChild;
    copy.nextSibling        = element.nextSibling;
    copy.blockIdentity      = element.blockIdentity;
    copy.syntaxNode         = element.syntaxNode;
    copy.heading            = element.heading;
    copy.task               = element.task;
    copy.alignment          = element.alignment;
    copy.tableHeader        = element.tableHeader;
    copy.nativeHtml         = element.nativeHtml;
    copy.wiki               = element.wiki;
    copy.disclosureExpanded = element.disclosureExpanded;
    copy.calloutTone        = element.calloutTone;
    copy.rows               = element.rows;
    copy.columns            = element.columns;
    copy.imageWidth         = element.imageWidth;
    copy.imageHeight        = element.imageHeight;
    copy.name               = std::wstring(element.name);
    copy.destination        = std::wstring(element.destination);
    copy.title              = std::wstring(element.title);
    return copy;
}

std::vector<std::size_t> Permutation(std::size_t size, SP::Random& random)
{
    std::vector<std::size_t> order(size);
    std::iota(order.begin(), order.end(), std::size_t{0u});
    for (std::size_t index = size; index > 1u; --index)
        std::swap(order[index - 1u], order[random.Below(index)]);
    return order;
}

// Every sequence read in a random order through one sequence object (its hint is then stale at almost every read), read
// backwards through an iterator, and the display text read by unit and by random ranges: the same values as the in-order
// copy. The projection oracle only reads in order.
void CheckRandomAccess(const SemanticDocument& document, const Revision5Shapes::Semantic& flat, SP::Random& random, const std::string& context)
{
    {
        const auto elements = document.Elements();
        Expect(elements.size() == flat.elements.size(), context, "element count");
        for (const auto index : Permutation(elements.size(), random))
            if (! SP::SameElement(Shape(elements[index]), flat.elements[index]))
                SeamFail(std::format("{}: element {} read out of order differs from the in-order read", context, index));
        std::size_t index = elements.size();
        for (auto at = elements.end(); at != elements.begin();)
        {
            --at;
            --index;
            if (! SP::SameElement(Shape(*at), flat.elements[index]) || at->role != flat.elements[index].role)
                SeamFail(std::format("{}: element {} read backwards differs", context, index));
        }
    }
    {
        const auto paragraphs = document.Paragraphs();
        for (const auto index : Permutation(paragraphs.size(), random))
            if (! SP::SameParagraph(paragraphs[index], flat.paragraphs[index]))
                SeamFail(std::format("{}: paragraph {} read out of order differs", context, index));
    }
    {
        const auto headings = document.Headings();
        for (const auto index : Permutation(headings.size(), random))
        {
            const auto heading = headings[index];
            const auto& want   = flat.headings[index];
            if (heading.element != want.element || heading.level != want.level || heading.source != want.source || heading.target != want.target ||
                heading.name != want.name || heading.slug != want.slug)
                SeamFail(std::format("{}: heading {} read out of order differs", context, index));
        }
    }
    {
        const auto navigation = document.Navigation();
        for (const auto index : Permutation(navigation.size(), random))
            if (navigation[index].element != flat.navigation[index].element || navigation[index].target != flat.navigation[index].target)
                SeamFail(std::format("{}: navigation {} read out of order differs", context, index));
        const auto diagnostics = document.Diagnostics();
        for (const auto index : Permutation(diagnostics.size(), random))
            if (diagnostics[index].kind != flat.diagnostics[index].kind || diagnostics[index].source != flat.diagnostics[index].source ||
                diagnostics[index].element != flat.diagnostics[index].element)
                SeamFail(std::format("{}: diagnostic {} read out of order differs", context, index));
    }
    {
        const auto runs = document.Runs();
        for (const auto index : Permutation(runs.size(), random))
            if (! SP::SameRun(runs[index], flat.runs[index]))
                SeamFail(std::format("{}: style run {} read out of order differs", context, index));
        const auto sourceRuns = document.SourceRuns();
        for (const auto index : Permutation(sourceRuns.size(), random))
            if (! SP::SameRun(sourceRuns[index], flat.sourceRuns[index]))
                SeamFail(std::format("{}: source run {} read out of order differs", context, index));
        const auto spans = document.Map().Spans();
        for (const auto index : Permutation(spans.size(), random))
            if (! SP::SameSpan(spans[index], flat.spans[index]))
                SeamFail(std::format("{}: span {} read out of order differs", context, index));
        std::size_t index = spans.size();
        for (auto at = spans.end(); at != spans.begin();)
        {
            --at;
            --index;
            if (! SP::SameSpan(*at, flat.spans[index]))
                SeamFail(std::format("{}: span {} read backwards differs", context, index));
        }
    }
    const auto& map    = document.Map();
    const auto display = map.Display();
    const auto& whole  = flat.display;
    Expect(display.size() == whole.size() && map.DisplayLength() == whole.size(), context, "display length");
    for (const auto index : Permutation(whole.size(), random))
        if (display[index] != whole[index] || map.DisplayUnitAt(index) != whole[index])
            SeamFail(std::format("{}: display unit {} read out of order differs", context, index));
    std::wstring buffer;
    for (int probe = 0; probe < 64 && ! whole.empty(); ++probe)
    {
        auto first = random.Below(whole.size() + 1u), last = random.Below(whole.size() + 1u);
        if (first > last)
            std::swap(first, last);
        if (random.Below(4u) == 0u)
            last = std::min(whole.size(), first + random.Below(3u));
        const auto view = map.DisplayText({first, last}, buffer);
        if (view != std::wstring_view(whole).substr(first, last - first))
            SeamFail(std::format("{}: DisplayText [{}, {}) differs", context, first, last));
        std::wstring_view tried;
        if (map.TryDisplayText({first, last}, buffer, tried) != SourceResult::Success || tried != std::wstring_view(whole).substr(first, last - first))
            SeamFail(std::format("{}: TryDisplayText [{}, {}) differs", context, first, last));
        const auto slice = display.Slice(first, last, buffer);
        if (slice != std::wstring_view(whole).substr(first, last - first))
            SeamFail(std::format("{}: Display().Slice [{}, {}) differs", context, first, last));
    }
    std::wstring_view refused;
    Expect(map.TryDisplayText({0u, whole.size() + 1u}, buffer, refused) != SourceResult::Success, context, "TryDisplayText refuses a range past the end");
}

// The range queries the projection oracle does not compare: DisplayRanges and SourceRanges, against the fresh build's.
void CheckRangeQueries(const SemanticDocument& a, const SemanticDocument& b, SP::Random& random, const std::string& context)
{
    const auto& left  = a.Map();
    const auto& right = b.Map();
    std::vector<MarkdownRange> x, y;
    for (int probe = 0; probe < 48; ++probe)
    {
        auto first = random.Below(left.SourceLength() + 1u), last = random.Below(left.SourceLength() + 1u);
        if (first > last)
            std::swap(first, last);
        x.clear();
        y.clear();
        const auto p = left.TryDisplayRanges({first, last}, x);
        const auto q = right.TryDisplayRanges({first, last}, y);
        if (p != q || x != y)
            SeamFail(std::format("{}: DisplayRanges [{}, {}) differ ({} vs {} ranges)", context, first, last, x.size(), y.size()));
        first = random.Below(left.DisplayLength() + 1u);
        last  = random.Below(left.DisplayLength() + 1u);
        if (first > last)
            std::swap(first, last);
        x.clear();
        y.clear();
        const auto s = left.TrySourceRanges({first, last}, x);
        const auto t = right.TrySourceRanges({first, last}, y);
        if (s != t || x != y)
            SeamFail(std::format("{}: SourceRanges [{}, {}) differ ({} vs {} ranges)", context, first, last, x.size(), y.size()));
    }
    for (const auto& heading : b.Headings())
    {
        const auto fragment = std::wstring(L"#") + std::wstring(heading.slug);
        if (a.ResolveHeadingFragment(fragment) != b.ResolveHeadingFragment(fragment))
            SeamFail(std::format("{}: ResolveHeadingFragment differs", context));
    }
    if (BuildHeadingTableOfContents(a) != BuildHeadingTableOfContents(b) || CountWords(a) != CountWords(b))
        SeamFail(std::format("{}: table of contents or word count differs", context));
}

// Per display unit: its span's kind, primary flag and source offset (for source spans), and its style run's flags and heading.
struct UnitFacts
{
    DisplaySpanKind kind{};
    bool primary{};
    std::size_t source{};
    unsigned flags{}, heading{};
    bool operator==(const UnitFacts&) const = default;
};
std::vector<UnitFacts> Facts(const Revision5Shapes::Semantic& flat)
{
    std::vector<UnitFacts> facts(flat.display.size());
    for (const auto& span : flat.spans)
        for (auto at = span.display.first; at < span.display.last && at < facts.size(); ++at)
        {
            facts[at].kind    = span.kind;
            facts[at].primary = span.primary;
            facts[at].source  = span.kind == DisplaySpanKind::Source ? span.source.first + (at - span.display.first) : span.source.first;
        }
    for (const auto& run : flat.runs)
        for (auto at = run.start; at < run.start + run.length && at < facts.size(); ++at)
        {
            facts[at].flags   = run.flags;
            facts[at].heading = run.heading;
        }
    return facts;
}
// The task states of an element's enclosing elements, nearest first.
std::vector<MarkdownTask> EnclosingTasks(const Revision5Shapes::Semantic& flat, std::size_t element)
{
    std::vector<MarkdownTask> tasks;
    for (auto at = flat.elements[element].parent; at != MarkdownNoNode && at < flat.elements.size(); at = flat.elements[at].parent)
    {
        tasks.push_back(flat.elements[at].task);
        if (! at)
            break;
    }
    return tasks;
}

// The fact the table carry (W7.5) rests on: a block the index marks as reused from block r of the previous publication has
// r's display text, spans (kinds, source shifted), style runs, elements (shifted) and enclosing task states.
std::size_t CheckReuseFact(const SemanticDocument& previous,
                           const Revision5Shapes::Semantic& before,
                           const SemanticDocument& next,
                           const Revision5Shapes::Semantic& after,
                           const std::string& context)
{
    const auto* oldIndex = Detail::SemanticExtensionAccess::ProjectionIndex(previous);
    const auto* index    = Detail::SemanticExtensionAccess::ProjectionIndex(next);
    if (! oldIndex || ! index || index->previousIdentity != previous.Identity())
        return 0u;
    const auto oldCuts  = oldIndex->Blocks();
    const auto cuts     = index->Blocks();
    const auto oldFacts = Facts(before), newFacts = Facts(after);
    std::size_t checked{};
    for (std::size_t block = 0u; block < index->BlockCount(); ++block)
    {
        const auto cut = cuts[block];
        if (cut.reusedFrom == MarkdownNoNode)
            continue;
        Expect(cut.reusedFrom < oldIndex->BlockCount(), context, "a reused block names a block of the previous publication");
        const auto end = cuts[block + 1u], oldCut = oldCuts[cut.reusedFrom], oldEnd = oldCuts[cut.reusedFrom + 1u];
        const auto where = std::format("{}: block {} reused from {}", context, block, cut.reusedFrom);
        Expect(end.display - cut.display == oldEnd.display - oldCut.display &&
                   std::wstring_view(after.display).substr(cut.display, end.display - cut.display) ==
                       std::wstring_view(before.display).substr(oldCut.display, oldEnd.display - oldCut.display),
               where,
               "the display text of a reused block is the old block's");
        Expect(cut.kind == oldCut.kind && cut.source.last - cut.source.first == oldCut.source.last - oldCut.source.first &&
                   std::wstring_view(after.source).substr(cut.source.first, cut.source.last - cut.source.first) ==
                       std::wstring_view(before.source).substr(oldCut.source.first, oldCut.source.last - oldCut.source.first),
               where,
               "a reused block has the old block's source");
        const auto sourceDelta = cut.source.first - oldCut.source.first;
        for (std::size_t unit = 0u; unit < end.display - cut.display; ++unit)
        {
            auto want = oldFacts[oldCut.display + unit];
            auto have = newFacts[cut.display + unit];
            want.source += sourceDelta;
            if (! (want == have))
                SeamFail(std::format("{}: display unit {} of the block: span kind {} vs {}, source {} vs {}, flags {} vs {}, heading {} vs {}",
                                     where,
                                     unit,
                                     static_cast<int>(have.kind),
                                     static_cast<int>(want.kind),
                                     have.source,
                                     want.source,
                                     have.flags,
                                     want.flags,
                                     have.heading,
                                     want.heading));
        }
        Expect(end.element - cut.element == oldEnd.element - oldCut.element, where, "element count of a reused block");
        for (std::size_t local = 0u; local < end.element - cut.element; ++local)
        {
            const auto& a      = before.elements[oldCut.element + local];
            const auto& b      = after.elements[cut.element + local];
            const auto shifted = [&](MarkdownRange range, std::size_t delta) { return MarkdownRange{range.first + delta, range.last + delta}; };
            if (a.role != b.role || a.task != b.task || a.heading != b.heading || a.alignment != b.alignment || a.tableHeader != b.tableHeader ||
                a.rows != b.rows || a.columns != b.columns || a.nativeHtml != b.nativeHtml || a.name != b.name || a.destination != b.destination ||
                a.title != b.title || shifted(a.display, cut.display - oldCut.display) != b.display || shifted(a.source, sourceDelta) != b.source)
                SeamFail(std::format("{}: element {} of the block differs from the old block's", where, local));
            if (EnclosingTasks(before, oldCut.element + local) != EnclosingTasks(after, cut.element + local))
                SeamFail(std::format("{}: element {} of the block has other enclosing task states", where, local));
        }
        ++checked;
    }
    return checked;
}

// The seam generator: blocks whose values depend on other blocks (headings with equal text, links to fragments, footnotes,
// reference links, abbreviations, tasks around tables, ordered lists) joined by every separator form, edited at the seams.
constexpr std::wstring_view kBlocks[]     = {L"# A",
                                             L"# A",
                                             L"## A",
                                             L"# B",
                                             L"### A b",
                                             L"A\n===",
                                             L"A\n---",
                                             L"Para [to a](#a) and [to a-1](#a-1).",
                                             L"Text *em* **strong** `code` here.",
                                             L"Plain words only",
                                             L"- [ ] t1\n- [x] t2\n  - [ ] nested",
                                             L"1. one\n2. two\n3. three",
                                             L"3) x\n4) y",
                                             L"- a\n\n- b",
                                             L"- item\n\n  | a | b |\n  | - | - |\n  | [x](#a) | y |",
                                             L"- [ ] task\n\n  | a | b |\n  | - | - |\n  | 1 | 2 |",
                                             L"- [x] done\n  | h |\n  | - |\n  | c |",
                                             L"| a | b |\n| - | - |\n| [x](#a) | y |",
                                             L"| t |\n| :-: |\n| \U0001F600 |",
                                             L"> q\n> more",
                                             L"> [!note] N\n> body",
                                             L"```\ncode\n```",
                                             L"~~~\nx\n~~~",
                                             L"    indented",
                                             L"<details>\n<summary>S</summary>\n\nbody\n</details>",
                                             L"<div>\nhtml\n</div>",
                                             L"<!-- c -->",
                                             L"<p align=\"center\">c <b>b</b></p>",
                                             L"$$\nx^2\n$$",
                                             L"Inline $y$ math",
                                             L"Term\n: Def",
                                             L"![i](p.png)",
                                             L"---",
                                             L"***",
                                             L"\U0001F600 emoji é \U0001F1EB\U0001F1F7",
                                             L"line\rcr",
                                             L"hard  \nbreak",
                                             L"lazy\ncontinuation",
                                             L"[r] use and [r][]",
                                             L"[r]: https://r.test",
                                             L"[^1] ref",
                                             L"[^1]: note",
                                             L"*[HTML]: Hyper",
                                             L"HTML text",
                                             L"---\ntitle: x\n---"};
constexpr std::wstring_view kSeparators[] = {L"\n\n", L"\n\n", L"\n", L"\r\n\r\n", L"\r\r", L"\n \n", L"\n\t\n", L"\n\n\n", L"\r\n", L"\r", L"\r\n\n"};
constexpr std::wstring_view kInserts[]    = {L"a",          L"A",        L" ",          L"\n",        L"\n\n",      L"\r",        L"\r\n",
                                             L"# ",         L"## A\n\n", L"# A\n\n",    L"=\n",       L"===",       L"---",       L"- ",
                                             L"- [ ] ",     L"[x]",      L"[ ]",        L"1. ",       L"2) ",       L"> ",        L"| c |",
                                             L"| - |",      L"```",      L"```\n",      L"<details>", L"</div>",    L"$$",        L"*",
                                             L"`",          L"[l](#a)",  L"[r]",        L"[^1]",      L"    ",      L"\t",        L": d\n",
                                             L"\U0001F600", L"́",         L"\U0001F1EB", L"[r]: /u\n", L"*[A]: x\n", L"[^2]: y\n", L"---\nt: 1\n---\n",
                                             L"<!--",       L"-->"};

bool DocumentWide(std::wstring_view text) noexcept
{
    return text.find(L"[^") != text.npos || text.find(L"]: ") != text.npos || text.find(L"---\nt") != text.npos || text.find(L"*[") != text.npos;
}
std::wstring_view Pick(std::span<const std::wstring_view> pool, SP::Random& random, bool documentWide)
{
    for (;;)
    {
        const auto item = pool[random.Below(pool.size())];
        if (documentWide || ! DocumentWide(item))
            return item;
    }
}
std::wstring MakeDocument(SP::Random& random, std::size_t blocks, bool documentWide)
{
    std::wstring text;
    for (std::size_t block = 0u; block < blocks; ++block)
    {
        text += Pick(kBlocks, random, documentWide);
        text += Pick(kSeparators, random, true);
    }
    return text;
}
std::size_t ExtendBoundary(std::wstring_view text, std::size_t at)
{
    while (at < text.size() && ! IsEditBoundary(text, at))
        ++at;
    return at;
}
// Positions of every occurrence of needle.
std::vector<std::size_t> Occurrences(std::wstring_view text, std::wstring_view needle)
{
    std::vector<std::size_t> found;
    for (auto at = text.find(needle); at != text.npos; at = text.find(needle, at + 1u))
        found.push_back(at);
    return found;
}
std::size_t LineStart(std::wstring_view text, SP::Random& random)
{
    std::vector<std::size_t> starts{0u};
    for (std::size_t at = 0u; at < text.size(); ++at)
        if ((text[at] == L'\n' || (text[at] == L'\r' && (at + 1u == text.size() || text[at + 1u] != L'\n'))))
            starts.push_back(at + 1u);
    return starts[random.Below(starts.size())];
}
std::string ApplyEdit(std::wstring& text, SP::Random& random, bool documentWide)
{
    const auto boundary = [&](std::size_t at) { return SP::Boundary(text, at); };
    switch (random.Below(14u))
    {
        case 0u:
        case 1u:
        {
            auto at = boundary(random.Below(text.size() + 1u));
            if (random.Below(6u) == 0u)
                at = random.Below(2u) ? 0u : text.size();
            const auto snippet = Pick(kInserts, random, documentWide);
            text.insert(at, snippet);
            return std::format("insert \"{}\" at {}", Escape(snippet), at);
        }
        case 2u:
        {
            // At a seam: just after a line end, or just before one.
            const auto ends = Occurrences(text, L"\n");
            const auto crs  = Occurrences(text, L"\r");
            if (ends.empty() && crs.empty())
                break;
            const auto& pool   = ends.empty() || (! crs.empty() && random.Below(3u) == 0u) ? crs : ends;
            const auto at      = boundary(pool[random.Below(pool.size())] + random.Below(2u));
            const auto snippet = Pick(kInserts, random, documentWide);
            text.insert(at, snippet);
            return std::format("insert \"{}\" at seam {}", Escape(snippet), at);
        }
        case 3u:
        {
            if (text.empty())
                break;
            const auto at   = boundary(random.Below(text.size()));
            const auto last = ExtendBoundary(text, std::min(text.size(), at + 1u + random.Below(3u)));
            text.erase(at, last - at);
            return std::format("delete [{}, {})", at, last);
        }
        case 4u:
        {
            if (text.empty())
                break;
            const auto at   = boundary(random.Below(text.size()));
            const auto last = ExtendBoundary(text, std::min(text.size(), at + 1u + random.Below(48u)));
            text.erase(at, last - at);
            return std::format("delete [{}, {})", at, last);
        }
        case 5u:
        {
            // Across several blocks: from one line start to a later one.
            auto first = LineStart(text, random), last = LineStart(text, random);
            if (first > last)
                std::swap(first, last);
            if (last - first > 1500u)
                last = ExtendBoundary(text, first + 1500u);
            text.erase(first, last - first);
            return std::format("delete lines [{}, {})", first, last);
        }
        case 6u:
        {
            // Paste a copy of another part of the document (several blocks).
            if (text.empty())
                break;
            const auto first = boundary(random.Below(text.size()));
            const auto last  = ExtendBoundary(text, std::min(text.size(), first + 1u + random.Below(400u)));
            const std::wstring copy(text.substr(first, last - first));
            const auto at = random.Below(2u) ? LineStart(text, random) : boundary(random.Below(text.size() + 1u));
            text.insert(at, copy);
            return std::format("paste [{}, {}) at {}", first, last, at);
        }
        case 7u:
        {
            const auto gaps = Occurrences(text, L"\n\n");
            if (gaps.empty())
                break;
            const auto at        = gaps[random.Below(gaps.size())];
            const auto separator = Pick(kSeparators, random, true);
            text.replace(at, 2u, separator);
            return std::format("separator at {} becomes \"{}\"", at, Escape(separator));
        }
        case 8u:
        {
            // Rename a heading: add or remove a unit after its marker, or retype its text.
            const auto headings = Occurrences(text, L"# ");
            if (headings.empty())
                break;
            const auto at = headings[random.Below(headings.size())] + 2u;
            switch (random.Below(3u))
            {
                case 0u: text.insert(at, random.Below(2u) ? L"A" : L"B"); return std::format("heading insert at {}", at);
                case 1u:
                    if (at < text.size() && text[at] != L'\n' && text[at] != L'\r')
                    {
                        const auto last = ExtendBoundary(text, at + 1u);
                        text.erase(at, last - at);
                        return std::format("heading delete at {}", at);
                    }
                    break;
                default:
                    if (at < text.size() && text[at] >= 0x20 && text[at] < 0x7f) // Never half of a surrogate pair.
                    {
                        text[at] = text[at] == L'A' ? L'B' : L'A';
                        return std::format("heading retype at {}", at);
                    }
                    break;
            }
            break;
        }
        case 9u:
        {
            auto open = Occurrences(text, L"[ ]"), done = Occurrences(text, L"[x]");
            if (open.empty() && done.empty())
                break;
            const bool check = done.empty() || (! open.empty() && random.Below(2u));
            const auto at    = check ? open[random.Below(open.size())] : done[random.Below(done.size())];
            text[at + 1u]    = check ? L'x' : L' ';
            return std::format("task {} at {}", check ? "check" : "uncheck", at);
        }
        case 10u:
        {
            // Line end forms: add a CR before an LF, or remove one.
            const auto crlf = Occurrences(text, L"\r\n");
            if (! crlf.empty() && random.Below(2u))
            {
                const auto at = crlf[random.Below(crlf.size())];
                text.erase(at, 1u);
                return std::format("drop CR at {}", at);
            }
            const auto lf = Occurrences(text, L"\n");
            if (lf.empty())
                break;
            const auto at = lf[random.Below(lf.size())];
            if (at && text[at - 1u] == L'\r')
                break;
            text.insert(at, 1u, L'\r');
            return std::format("add CR at {}", at);
        }
        case 11u:
        {
            const auto at = LineStart(text, random);
            std::wstring block(Pick(kBlocks, random, documentWide));
            block += Pick(kSeparators, random, true);
            text.insert(at, block);
            return std::format("insert block \"{}\" at {}", Escape(block), at);
        }
        case 12u:
        {
            // Change a block's kind in place: prefix its line with a marker or drop the first unit of a line.
            const auto at = LineStart(text, random);
            if (random.Below(2u) && at < text.size() && text[at] != L'\n' && text[at] != L'\r')
            {
                const auto last = ExtendBoundary(text, at + 1u);
                text.erase(at, last - at);
                return std::format("drop line start at {}", at);
            }
            constexpr std::wstring_view markers[] = {L"# ", L"- ", L"> ", L"1. ", L"    ", L"| ", L"```\n", L"- [ ] "};
            const auto marker                     = markers[random.Below(std::size(markers))];
            text.insert(at, marker);
            return std::format("prefix \"{}\" at {}", Escape(marker), at);
        }
        default:
        {
            if (random.Below(40u) == 0u)
            {
                text.clear();
                return "clear the document";
            }
            if (random.Below(10u) == 0u)
            {
                text = MakeDocument(random, 1u + random.Below(3u), documentWide);
                return "replace with a small document";
            }
            const auto at    = boundary(random.Below(text.size() + 1u));
            const auto chunk = MakeDocument(random, 2u + random.Below(8u), documentWide);
            text.insert(at, chunk);
            return std::format("paste {} new units at {}", chunk.size(), at);
        }
    }
    const auto at = boundary(random.Below(text.size() + 1u));
    text.insert(at, L"a");
    return std::format("insert \"a\" at {}", at);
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

struct Held
{
    std::shared_ptr<const SemanticDocument> document;
    std::uint64_t digest{};
    std::size_t edit{};
};

struct SeamTotals
{
    std::size_t publications{}, incremental{}, reusedBlocks{}, heldChecks{};
};

SeamTotals RunSeamFuzz(std::uint64_t seed, std::size_t edits, const SeamProfile& profile)
{
    SP::Random random{seed};
    std::wstring text = MakeDocument(random, 8u + random.Below(40u), profile.documentWide);
    MarkdownParser parser;
    SemanticBuilder incremental;
    incremental.SetSoftBreakPolicy(profile.softBreaks);
    std::shared_ptr<const SemanticDocument> previous;
    Revision5Shapes::Semantic previousFlat;
    std::vector<Held> held;
    SeamTotals totals;
    std::uint64_t revision = 1u;
    auto& repro            = CurrentRepro();
    repro.profile          = std::format("{} seed 0x{:X}", profile.name, seed);
    for (std::size_t edit = 0u; edit <= edits; ++edit)
    {
        repro.before    = text;
        repro.operation = "initial";
        if (edit)
            repro.operation = ApplyEdit(text, random, profile.documentWide);
        if (text.size() > 6000u)
        {
            const auto first = SP::Boundary(text, text.size() / 3u);
            text.erase(first, SP::Boundary(text, first + text.size() / 3u) - first);
            repro.operation += " (then trimmed)";
        }
        repro.after = text;
        ArmRepro();
        // DXUI_SEMANTIC_SEAM_TRACE: every edit is written out before it is parsed and built, so a fatal failure (which
        // ends the process without exit handlers) leaves its input behind.
        static const bool trace = EnvironmentNumber("DXUI_SEMANTIC_SEAM_TRACE", 0u) != 0u;
        if (trace)
        {
            std::ofstream file("semantic-seam-current.txt", std::ios::trunc);
            file << "profile " << repro.profile << "\nedit " << edit << ": " << repro.operation << "\nbefore \"" << Escape(repro.before) << "\"\nafter \""
                 << Escape(repro.after) << "\"\n";
        }
        parser.Begin(text, revision++, profile.profile, profile.extensions);
        while (parser.HasPendingPreparation())
            parser.Advance(4096u);
        const auto syntax = parser.Published();
        Expect(syntax && syntax->Source() == text, repro.profile, "the parser publishes the edited source");
        const auto before   = ::DxUi::Detail::Work().rich;
        const auto document = SP::CompleteBuild(incremental, syntax, random.Below(4u) ? 1u + random.Below(64u) : 1u << 20u);
        const auto after    = ::DxUi::Detail::Work().rich;
        SemanticBuilder fresh;
        fresh.SetSoftBreakPolicy(profile.softBreaks);
        const auto reference = SP::CompleteBuild(fresh, syntax, 4096u);
        const auto context   = std::format("{} edit {} ({})", repro.profile, edit, repro.operation);
        Expect(static_cast<bool>(document) == static_cast<bool>(reference), context, "incremental and fresh builds both publish or both fail");
        if (! document)
            continue;
        // Every published value against the fresh build, identities included, and both maps under the public admission.
        SP::CompareDocuments(*document, *reference, context);
        const auto flat = Revision5Shapes::Flatten(*document);
        CheckRandomAccess(*document, flat, random, context);
        CheckRangeQueries(*document, *reference, random, context);
        if (previous)
            totals.reusedBlocks += CheckReuseFact(*previous, previousFlat, *document, flat, context);
        if (after.semanticIncrementalBuilds != before.semanticIncrementalBuilds)
            ++totals.incremental;
        ++totals.publications;
        // Held publications: one in 25 is kept with its digest and read again after every 50 later edits and at the end.
        if (edit % 25u == 0u)
            held.push_back({document, Revision5Shapes::Hash(flat), edit});
        if (edit % 50u == 0u || edit == edits)
        {
            for (const auto& item : held)
            {
                Expect(Revision5Shapes::Hash(*item.document) == item.digest,
                       context,
                       std::format("a publication held since edit {} reads the same values", item.edit));
                ++totals.heldChecks;
            }
            while (held.size() > 24u)
                held.erase(held.begin() + static_cast<std::ptrdiff_t>(random.Below(held.size())));
        }
        previous     = document;
        previousFlat = flat;
    }
    CurrentRepro().armed = false;
    return totals;
}
} // namespace

// The seam generator against a fresh build, with random-order reads, range queries, the reuse fact and held publications.
// Every configuration runs it (Release 6 seeds x 5 profiles x 150 edits, Debug and ASan 1 x 5 x 40); DXUI_SEMANTIC_SEAM_SEEDS (count),
// DXUI_SEMANTIC_SEAM_EDITS and DXUI_SEMANTIC_SEAM_FIRST_SEED scale a long run.
void TestSemanticSeamFuzzEqualsFreshBuild()
{
#ifdef _DEBUG
    const auto seeds = EnvironmentNumber("DXUI_SEMANTIC_SEAM_SEEDS", 1u);
    const auto edits = EnvironmentNumber("DXUI_SEMANTIC_SEAM_EDITS", 40u);
#else
    const auto seeds = EnvironmentNumber("DXUI_SEMANTIC_SEAM_SEEDS", 6u);
    const auto edits = EnvironmentNumber("DXUI_SEMANTIC_SEAM_EDITS", 150u);
#endif
    const auto first = EnvironmentNumber("DXUI_SEMANTIC_SEAM_FIRST_SEED", 0x5EA70000u);
    SeamTotals all;
    const auto start = std::chrono::steady_clock::now();
    for (std::size_t index = 0u; index < seeds; ++index)
        for (const auto& profile : kSeamProfiles)
        {
            const auto totals = RunSeamFuzz(first + index, edits, profile);
            all.publications += totals.publications;
            all.incremental += totals.incremental;
            all.reusedBlocks += totals.reusedBlocks;
            all.heldChecks += totals.heldChecks;
        }
    const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - start).count();
    std::cout << std::format("  seam fuzz: {} seeds x {} profiles x {} edits: {} publications equal to fresh with identities and both maps admitted ({} "
                             "incremental), {} reused blocks "
                             "checked against their old blocks, {} held-publication rereads, {} s\n",
                             seeds,
                             std::size(kSeamProfiles),
                             edits,
                             all.publications,
                             all.incremental,
                             all.reusedBlocks,
                             all.heldChecks,
                             seconds);
    Require(all.incremental > all.publications / 4u, "the seam fuzz exercises incremental builds");
}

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

// Every profile a seam test builds with: the parse, a fresh build, the public admission of its whole map, then an edit at
// the end (one unit appended) built by the same builder and compared with a fresh build of that edit.
namespace
{
struct Built
{
    std::shared_ptr<const SemanticDocument> document;
    Revision5Shapes::Semantic flat;
};
Built BuildAndCheck(std::wstring_view text, const SeamProfile& profile, const std::string& context)
{
    MarkdownParser parser;
    SemanticBuilder builder;
    builder.SetSoftBreakPolicy(profile.softBreaks);
    parser.Begin(text, 1u, profile.profile, profile.extensions);
    while (parser.HasPendingPreparation())
        parser.Advance(4096u);
    Built built;
    built.document = SP::CompleteBuild(builder, parser.Published(), 4096u);
    Expect(built.document != nullptr, context, "the document publishes");
    built.flat = Revision5Shapes::Flatten(*built.document);
    std::shared_ptr<const SourceDisplayMap> whole;
    const auto admitted = SourceDisplayMap::TryBuild(built.flat.source, built.flat.display, built.flat.spans, whole);
    Expect(admitted == SourceResult::Success, context, std::format("the published map passes the public map admission ({})", static_cast<int>(admitted)));
    const std::wstring edited = std::wstring(text) + L"z";
    parser.Begin(edited, 2u, profile.profile, profile.extensions);
    while (parser.HasPendingPreparation())
        parser.Advance(4096u);
    const auto next = SP::CompleteBuild(builder, parser.Published(), 4096u);
    SemanticBuilder fresh;
    fresh.SetSoftBreakPolicy(profile.softBreaks);
    const auto reference = SP::CompleteBuild(fresh, parser.Published(), 4096u);
    Expect(next && reference, context, "the edited document publishes");
    SP::CompareDocuments(*next, *reference, context + " (then a unit appended)");
    return built;
}
} // namespace

// The task marker of a list item whose marker line holds nothing else, followed by a block that interrupts the marker's
// paragraph (a table, a fence, a heading, a rule, a quote, an HTML block, display math, a nested list). The marker's
// paragraph then has no inline to start after the marker, and its literal text claimed the marker's source a second time:
// two primary spans on one source range, a fatal contract failure in SourceFormats (in every configuration, and before
// the block storage in the whole-map admission). Each shape, in bullet and ordered lists, nested in a quote, with each
// marker state and line ending, publishes, passes the public admission, shows the marker as one task object over exactly
// "[ ]" or "[x]", and equals a fresh build after an edit.
void TestSemanticSeamEmptyTaskItemHoldingATable()
{
    constexpr std::wstring_view interrupting[] = {L"a|b\n-|-",
                                                  L"| h |\n| - |\n| c |",
                                                  L"a||\n-|-\nx",
                                                  L"```\ncode\n```",
                                                  L"# Heading",
                                                  L"---",
                                                  L"> quoted",
                                                  L"<div>\nhtml\n</div>",
                                                  L"$$\nx^2\n$$",
                                                  L"- nested"};
    constexpr std::wstring_view items[]        = {L"- [ ] ", L"- [x]", L"* [X] ", L"1. [ ] ", L"> - [ ] "};
    constexpr std::wstring_view endings[]      = {L"\n", L"\r\n", L"\r"};
    std::size_t cases = 0u, tasks = 0u;
    for (const auto& profile : kSeamProfiles)
        for (const auto item : items)
            for (const auto block : interrupting)
                for (const auto ending : endings)
                    for (const bool indented : {true, false})
                    {
                        // The block on the next lines, indented under the item (or lazily, unindented), then a paragraph.
                        const std::wstring indent = indented ? std::wstring(item.starts_with(L"1.") ? 3u : 2u, L' ') : std::wstring();
                        const std::wstring prefix = item.starts_with(L">") ? L"> " : L"";
                        std::wstring text(item);
                        text += ending;
                        for (std::size_t at = 0u, start = 0u; at <= block.size(); ++at)
                            if (at == block.size() || block[at] == L'\n')
                            {
                                text += prefix + indent + std::wstring(block.substr(start, at - start));
                                text += ending;
                                start = at + 1u;
                            }
                        text += ending;
                        text += L"after";
                        text += ending;
                        const auto context = std::format("{} \"{}\"", profile.name, Escape(text));
                        const auto built   = BuildAndCheck(text, profile, context);
                        for (const auto& element : built.flat.elements)
                            if (element.role == SemanticRole::Task)
                            {
                                const auto marker =
                                    std::wstring_view(text).substr(element.taskMarker.first, element.taskMarker.last - element.taskMarker.first);
                                Expect(
                                    marker == L"[ ]" || marker == L"[x]" || marker == L"[X]", context, "a task element's marker is exactly the item's marker");
                                ++tasks;
                            }
                        ++cases;
                    }
    std::cout << std::format("  empty task items followed by an interrupting block: {} documents publish, pass the public admission and equal a "
                             "fresh build after an edit ({} task markers)\n",
                             cases,
                             tasks);
    Require(tasks > 0u, "the empty task item cases project task markers");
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

// A CR at the end of one block's display followed by an LF at the start of the next (generated or copied from source)
// joined into one CR LF across two blocks' spans, which no map admits: the per-block admission did not see it, so a fresh
// build published a map the public admission refuses, and with footnotes (the whole publication admitted at once) the build
// ended fatally. Reduced from the seam fuzz: display math closed by a lone CR, a lone CR blank line, then an HTML block whose
// display starts with its own LF. Each exact-source block (unsupported or unclosed math, the HTML comment and div blocks)
// is followed by each block whose display can start with an LF, with lone CR line ends and with footnotes in the document;
// every one publishes, passes the public admission, ends no block's display with a CR, and equals a fresh build after an
// edit. The display's rule: a CR that ends a span is never followed by an LF of another span (it is shown as its own
// transformed LF), so a block's display never ends with a CR.
void TestSemanticSeamPublishedMapPassesPublicAdmission()
{
    {
        // The changed paragraph still ends in LF, but its final run stops being bold. The untouched definitions between
        // it and the next paragraph span multiple index leaves and contribute no display pieces of their own.
        constexpr std::wstring_view first = L"**edge&#10;**";
        constexpr std::wstring_view plain = L"edge&#10;";
        std::wstring text(first);
        text += L"\n\n";
        for (std::size_t definition = 0u; definition < 130u; ++definition)
            text += std::format(L"[ref{}]: https://example.invalid\n", definition);
        text += L"\n";
        for (std::size_t paragraph = 0u; paragraph < 60u; ++paragraph)
            text += L"Tail text.\n\n";
        MarkdownParser parser;
        const auto parse = [&](std::uint64_t revision)
        {
            parser.Begin(text, revision, MarkdownProfile::RichMarkdown);
            while (parser.HasPendingPreparation())
                parser.Advance(4096u);
        };
        SemanticBuilder incremental;
        parse(1u);
        const auto original = SP::CompleteBuild(incremental, parser.Published(), 4096u);
        Require(original && original->Runs().front().flags == Bold, "the original paragraph ends its display with a bold line feed");
        text.replace(0u, first.size(), plain);
        parse(2u);
        const auto updated = SP::CompleteBuild(incremental, parser.Published(), 4096u);
        SemanticBuilder fresh;
        const auto whole = SP::CompleteBuild(fresh, parser.Published(), 4096u);
        Require(updated && whole, "the edit before the empty display leaves publishes in both builders");
        const auto* index = Detail::SemanticExtensionAccess::ProjectionIndex(*updated);
        Require(index->reusedSuffix >= 130u, "the incremental edit shares the empty-display bodies and following paragraphs");
        Require(updated->Runs().size() == 1u && updated->Runs().front().length == updated->Map().DisplayLength(),
                "a regular run joins across the empty shared leaf to the following paragraph");
        SP::CompareDocuments(*updated, *whole, "updated style run across shared leaves of reference definitions");
    }
    constexpr std::wstring_view hardBreak = L"Before\n\n[label&#13;](https://example.invalid/line)  \ntext [keep&#13;tail](https://example.invalid/keep)";
    const auto breakContext               = std::format("link name at an intra-block span edge: \"{}\"", Escape(hardBreak));
    const auto named                      = BuildAndCheck(hardBreak, kSeamProfiles[0], breakContext);
    const auto findLink                   = [&](std::wstring_view destination)
    {
        return std::ranges::find_if(named.flat.elements,
                                    [&](const auto& element) { return element.role == SemanticRole::Link && element.destination == destination; });
    };
    const auto link = findLink(L"https://example.invalid/line");
    Expect(link != named.flat.elements.end(), breakContext, "the link before a hard break is published");
    const auto display = std::wstring_view(named.flat.display);
    Expect(display.substr(link->display.first, link->display.last - link->display.first) == L"label\n" &&
               display.substr(link->display.last).starts_with(L"\ntext") && link->name == L"label\n",
           breakContext,
           "both the name and the link's display range use LF before the following hard break");
    const auto keep = findLink(L"https://example.invalid/keep");
    Expect(keep != named.flat.elements.end() && keep->name == L"keep\rtail", breakContext, "a carriage return without an adjacent LF stays in the name");

    constexpr std::wstring_view firsts[]  = {L"$$\r$$\r",
                                             L"$$\rx = \\frac{1\r",
                                             L"$$\r\\unsupportedcommand{x}\r$$\r",
                                             L"<!---->\r",
                                             L"<div>\rhtml\r</div>\r",
                                             L"```\rcode\r```\r",
                                             L"    indented\r",
                                             L"| a |\r| - |\r| b |\r",
                                             L"- $$\r  $$\r"};
    constexpr std::wstring_view gaps[]    = {L"", L"\r", L"\r\r", L"\r\n"};
    constexpr std::wstring_view seconds[] = {
        L"<div>\n</div>", L"<!---->\n", L"<div>\r</div>\r", L"\n", L"para", L"$$\nx\n$$", L"<details>\n<summary>S</summary>\n\nbody\n</details>"};
    constexpr std::wstring_view heads[] = {L"", L"[^1]\n\n[^1]: x\n\n", L"[^1]:---\r[^1]\n"};
    std::size_t cases                   = 0u;
    for (const auto& profile : kSeamProfiles)
        for (const auto head : heads)
            for (const auto first : firsts)
                for (const auto gap : gaps)
                    for (const auto second : seconds)
                    {
                        const auto text    = std::wstring(head) + std::wstring(first) + std::wstring(gap) + std::wstring(second);
                        const auto context = std::format("{} \"{}\"", profile.name, Escape(text));
                        const auto built   = BuildAndCheck(text, profile, context);
                        const auto* index  = Detail::SemanticExtensionAccess::ProjectionIndex(*built.document);
                        for (const auto& cut : index->Blocks())
                            Expect(! cut.display || built.flat.display[cut.display - 1u] != L'\r', context, "no block's display ends with a CR");
                        ++cases;
                    }
    std::cout << std::format("  CR at a block seam: {} documents publish, pass the public admission and equal a fresh build after an edit\n", cases);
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

// Readers on other threads read held publications (random order, display ranges, views) while the owner keeps editing,
// publishing and dropping publications. Run under ASan for the lifetime half.
void TestSemanticSeamConcurrentReadsWhileEditing()
{
    SP::Random random{0xC0C0A000u};
    std::wstring text = MakeDocument(random, 120u, false);
    MarkdownParser parser;
    SemanticBuilder builder;
    std::uint64_t revision = 1u;
    std::atomic<bool> stop{false};
    std::atomic<std::size_t> reads{0u}, failures{0u};
    struct Slot
    {
        std::shared_ptr<const SemanticDocument> document;
        std::uint64_t digest{};
    };
    std::mutex lock;
    std::vector<Slot> slots;
    std::vector<std::thread> readers;
    for (unsigned thread = 0u; thread < 4u; ++thread)
        readers.emplace_back([&, thread]
        {
            SP::Random local{0xBEEF0000u + thread};
            while (! stop.load())
            {
                Slot slot;
                {
                    std::lock_guard guard(lock);
                    if (slots.empty())
                        continue;
                    slot = slots[local.Below(slots.size())];
                }
                const auto flat = Revision5Shapes::Flatten(*slot.document);
                if (Revision5Shapes::Hash(flat) != slot.digest)
                    ++failures;
                // Views taken here outlive the owner's release of its own reference (the slot keeps the publication).
                std::vector<std::wstring_view> names;
                for (const auto& element : slot.document->Elements())
                    names.push_back(element.name);
                std::wstring buffer;
                const auto& map = slot.document->Map();
                for (int probe = 0; probe < 32 && map.DisplayLength(); ++probe)
                {
                    auto first = local.Below(map.DisplayLength() + 1u), last = local.Below(map.DisplayLength() + 1u);
                    if (first > last)
                        std::swap(first, last);
                    if (map.DisplayText({first, last}, buffer) != std::wstring_view(flat.display).substr(first, last - first))
                        ++failures;
                }
                for (std::size_t index = 0u; index < names.size(); ++index)
                    if (names[index] != flat.elements[index].name)
                        ++failures;
                ++reads;
            }
        });
    const auto edits = EnvironmentNumber("DXUI_SEMANTIC_SEAM_THREAD_EDITS", 400u);
    for (std::size_t edit = 0u; edit < edits; ++edit)
    {
        if (edit)
            static_cast<void>(ApplyEdit(text, random, false));
        if (text.size() > 5000u)
            text.erase(SP::Boundary(text, text.size() / 2u), SP::Boundary(text, text.size() / 2u + 1500u) - SP::Boundary(text, text.size() / 2u));
        parser.Begin(text, revision++, MarkdownProfile::RichMarkdown, MarkdownExtensions::RichOptionalMask);
        while (parser.HasPendingPreparation())
            parser.Advance(4096u);
        auto document = SP::CompleteBuild(builder, parser.Published(), 1u + random.Below(64u));
        if (! document)
            continue;
        Slot slot{document, Revision5Shapes::Hash(*document)};
        std::lock_guard guard(lock);
        if (slots.size() < 8u)
            slots.push_back(std::move(slot));
        else
            slots[random.Below(slots.size())] = std::move(slot);
    }
    stop = true;
    for (auto& reader : readers)
        reader.join();
    std::cout << std::format("  concurrent reads: {} edits, {} reads on 4 threads, {} differences\n", edits, reads.load(), failures.load());
    Require(failures.load() == 0u, "held publications read the same values on other threads while the owner edits");
}
