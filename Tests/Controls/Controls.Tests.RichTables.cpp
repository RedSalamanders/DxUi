#include "Controls.Tests.RichTables.h"
#include "Controls.Tests.DxUiTestHelpers.h"
#include "Support.Tests.RichSemanticGeometry.h"
#include "Support/WorkCounters.h"
#include <DxUi/MarkdownSyntax.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <format>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <wil/resource.h>
#include <wil/result.h>

// W7.5 Tables: a Subtle table's width-independent column measurements are carried from the published geometry into the
// next one, and a table's source is compared once per preparation for the reuse of its cells. Every carried measurement
// is checked against a geometry prepared with no previous generation.
namespace
{
using namespace DxUi::RichText;
using DxUi::RichText::Detail::FlowchartResourceEpoch;
using DxUi::RichText::Detail::PreparedSemanticGeometry;

// One editor's chain of publications: one parser and one builder, so that each edit builds incrementally from the one
// before (unchanged top-level blocks are copied), as the editor does.
class Chain
{
public:
    Chain()                        = default;
    Chain(const Chain&)            = delete;
    Chain& operator=(const Chain&) = delete;
    Chain(Chain&&)                 = delete;
    Chain& operator=(Chain&&)      = delete;
    ~Chain()                       = default;
    std::shared_ptr<const SemanticDocument> Publish(const std::wstring& text)
    {
        _parser.Begin(text, _revision++, MarkdownProfile::RichMarkdown);
        while (_parser.HasPendingPreparation())
            _parser.Advance(1u << 20u);
        _builder.Begin(_parser.Published());
        while (_builder.HasPendingPreparation())
            static_cast<void>(_builder.Advance(1u << 20u));
        auto document = _builder.Published();
        Require(document != nullptr, "the table document publishes");
        return document;
    }

private:
    MarkdownParser _parser;
    SemanticBuilder _builder;
    std::uint64_t _revision = 1u;
};

struct TableWork
{
    std::uint64_t probes = 0u, cells = 0u, compared = 0u;
};
TableWork Prepare(PreparedSemanticGeometry& geometry,
                  IDWriteFactory* factory,
                  const std::shared_ptr<const SemanticDocument>& document,
                  const LayoutOptions& options,
                  FlowchartResourceEpoch epochs = {})
{
    const DxUi::Detail::WorkCounterScope scope;
    geometry.Begin(factory, document, options, nullptr, epochs);
    RichSemanticGeometryTests::Complete(geometry);
    const auto delta = scope.Delta().rich;
    return {delta.tableProbeLayouts, delta.tableCellLayouts, delta.tableReuseUnitsCompared};
}

bool SameBits(float a, float b) noexcept
{
    return std::bit_cast<std::uint32_t>(a) == std::bit_cast<std::uint32_t>(b);
}
bool SameRect(const D2D1_RECT_F& a, const D2D1_RECT_F& b) noexcept
{
    return SameBits(a.left, b.left) && SameBits(a.top, b.top) && SameBits(a.right, b.right) && SameBits(a.bottom, b.bottom);
}

// Two geometries place everything alike: the same extent, every element's bounds and the rectangles of the whole display,
// bit for bit. A column width carried wrongly moves the cells' frames and the glyphs inside them.
bool SameGeometry(const PreparedSemanticGeometry& a, const PreparedSemanticGeometry& b)
{
    if (! SameBits(a.Height(), b.Height()) || ! SameBits(a.Width(), b.Width()) || a.BoxCount() != b.BoxCount())
        return false;
    const auto elements = a.Document().Elements().size();
    if (elements != b.Document().Elements().size())
        return false;
    for (std::size_t element = 0u; element < elements; ++element)
    {
        const auto x = a.ElementBounds(element), y = b.ElementBounds(element);
        if (x.has_value() != y.has_value() || (x && ! SameRect(*x, *y)))
            return false;
    }
    const auto size = a.Document().Map().DisplayLength();
    const auto x = a.Range(0u, size), y = b.Range(0u, size);
    return x.size() == y.size() && std::ranges::equal(x, y, SameRect);
}

// The pixels a geometry draws in a software target: what a stale layout with the same metrics (a missing strike, another
// run's style) would still show.
std::vector<std::uint8_t> Pixels(const PreparedSemanticGeometry& geometry)
{
    const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const auto uninitialize   = wil::scope_exit([&]() noexcept
    {
        if (SUCCEEDED(initialized))
            CoUninitialize();
    });
    wil::com_ptr<IWICImagingFactory> imaging;
    THROW_IF_FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(imaging.put())));
    wil::com_ptr<ID2D1Factory> drawing;
    THROW_IF_FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, drawing.put()));
    const auto width = static_cast<UINT>(std::ceil(geometry.Width())) + 2u, height = static_cast<UINT>(std::ceil(geometry.Height())) + 2u;
    wil::com_ptr<IWICBitmap> bitmap;
    THROW_IF_FAILED(imaging->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bitmap.put()));
    wil::com_ptr<ID2D1RenderTarget> target;
    const auto properties = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
    THROW_IF_FAILED(drawing->CreateWicBitmapRenderTarget(bitmap.get(), properties, target.put()));
    target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    wil::com_ptr<ID2D1SolidColorBrush> ink, rule;
    THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(0.1f, 0.1f, 0.1f), ink.put()));
    THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(0.6f, 0.3f, 0.2f), rule.put()));
    target->BeginDraw();
    target->Clear(D2D1::ColorF(D2D1::ColorF::White));
    geometry.Draw(target.get(), ink.get(), rule.get(), {}, 0.0f, static_cast<float>(height));
    THROW_IF_FAILED(target->EndDraw());
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width) * height * 4u);
    THROW_IF_FAILED(bitmap->CopyPixels(nullptr, width * 4u, static_cast<UINT>(pixels.size()), pixels.data()));
    return pixels;
}

// A document of two tables (alignments, cells of different widths, one that wraps) between prose paragraphs.
std::wstring TableSource(std::wstring_view prose = L"alpha", std::wstring_view cell = L"wide cell text")
{
    std::wstring text = L"# Tables\n\nParagraph " + std::wstring(prose) + L" before the tables.\n\n| Name | Kind | Note |\n| --- | :-: | --: |\n";
    for (int row = 0; row < 12; ++row)
        text += std::format(L"| item{} | k{} | {} |\n", row, row % 3, row == 5 ? std::wstring(cell) : std::to_wstring(row * 7));
    text += L"\nBetween the tables.\n\n| x | y |\n| - | - |\n| short | a much longer cell of several words that wraps when the width is narrow |\n"
            L"| **bold** `code` | [link](https://example.test/) |\n\nEnd paragraph.\n";
    return text;
}
std::size_t TableUnits(const std::wstring& text)
{
    std::size_t units = 0u;
    for (std::size_t at = text.find(L"\n|"); at != std::wstring::npos; at = text.find(L"\n|", at + 1u))
    {
        const auto first = at + 1u, last = text.find(L"\n\n", first);
        units += last + 1u - first;
        at = last;
    }
    return units;
}
LayoutOptions TableOptions()
{
    LayoutOptions options;
    options.widthDip             = 520.0f;
    options.fontSizeDip          = 15.0f;
    options.markdownPresentation = MarkdownPresentationStyle::Subtle;
    return options;
}
void TestRichTableFitsIntrinsicWords()
{
    const std::wstring source = L"| Quantity | Symbol |\n| --- | --- |\n| Width | w |\n\n"
                                L"| Session | Status | Samples | Mean |\n| :--- | :---: | ---: | ---: |\n"
                                L"| Evening | Complete | 12 | 4.25 |\n| Midnight | Review | 8 | 4.50 |\n| Morning | Planned | 0 | — |\n";
    const auto factory        = RichSemanticGeometryTests::Factory();
    Chain chain;
    const auto document = chain.Publish(source);
    const auto& map     = document->Map();
    for (unsigned scale = 75u; scale <= 200u; scale += 5u)
    {
        auto options        = TableOptions();
        options.fontSizeDip = 16.0f * static_cast<float>(scale) / 100.0f;
        // Keep the 520-DIP reproduction at 90%. Let the pane grow with the
        // text so the two tables' widest words still fit at the upper scales.
        options.widthDip *= std::max(1.0f, static_cast<float>(scale) / 100.0f);
        PreparedSemanticGeometry geometry;
        Prepare(geometry, factory.get(), document, options);
        for (const std::wstring_view word : {L"Quantity", L"Samples", L"Complete"})
        {
            const auto first = source.find(word);
            const auto start = geometry.Caret(map.ToDisplay(first));
            const auto last  = geometry.Caret(map.ToDisplay(first + word.size() - 1u));
            Require(std::abs(start.y - last.y) < .01f,
                    std::format("{} stays on one baseline at {} percent text size with room for its measured width", EncodeUtf8(word), scale).c_str());
        }
    }
}
// How a carried geometry's drawing compares with a fresh one's. Windows draws some font faces slightly differently for a
// fraction of a second after a face and size is first used on the machine, then switches once (sometimes in two steps), so
// two drawings made at different moments can differ although the geometries are equal. The drawings are therefore made in
// the order carried, fresh, carried again. When the two carried drawings agree with each other, the renderer did not change
// between the three and the carried drawing is compared with the fresh one: a difference then is real. When they differ from
// each other the renderer changed under the comparison, and the three are drawn again, at most MaxDrawingRounds rounds in all;
// a comparison that never settles fails.
constexpr int MaxDrawingRounds = 5;
enum class DrawingVerdict
{
    Same,
    Different,
    Unsettled
};
struct DrawingComparison
{
    DrawingVerdict verdict = DrawingVerdict::Unsettled;
    int rounds             = 0;
    int repeated           = 0;               // rounds drawn again because the renderer changed during them
    std::vector<std::uint8_t> carried, fresh; // the last round's drawings
};
std::size_t CountDifferences(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) noexcept
{
    std::size_t differ = a.size() > b.size() ? a.size() - b.size() : b.size() - a.size();
    for (std::size_t i = 0u; i < std::min(a.size(), b.size()); ++i)
        differ += a[i] != b[i];
    return differ;
}
// `pause` is the time to wait between two drawings (zero in the ordinary comparison).
DrawingComparison CompareDrawings(const PreparedSemanticGeometry& carried, const PreparedSemanticGeometry& fresh, DWORD pause = 0u)
{
    const auto wait = [&]
    {
        if (pause)
            Sleep(pause);
    };
    DrawingComparison result;
    for (result.rounds = 1; result.rounds <= MaxDrawingRounds; ++result.rounds)
    {
        result.carried = Pixels(carried);
        wait();
        result.fresh = Pixels(fresh);
        wait();
        const auto again = Pixels(carried);
        if (result.carried == again)
        {
            result.verdict = result.carried == result.fresh ? DrawingVerdict::Same : DrawingVerdict::Different;
            return result;
        }
        ++result.repeated;
        std::cout << "    the renderer changed during the comparison (the carried geometry's two drawings differ by " << CountDifferences(result.carried, again)
                  << " bytes): round " << result.rounds << " of " << MaxDrawingRounds << " discarded" << std::endl;
        wait();
    }
    result.rounds = MaxDrawingRounds;
    return result;
}
void CheckFresh(const PreparedSemanticGeometry& carried,
                IDWriteFactory* factory,
                const std::shared_ptr<const SemanticDocument>& document,
                const LayoutOptions& options,
                const char* what)
{
    PreparedSemanticGeometry fresh;
    static_cast<void>(Prepare(fresh, factory, document, options));
    Require(SameGeometry(carried, fresh), what);
    const auto comparison = CompareDrawings(carried, fresh);
    const auto& a         = comparison.carried;
    const auto& b         = comparison.fresh;
    std::cout << "    pixels: " << a.size() << " vs " << b.size() << " bytes, " << CountDifferences(a, b) << " differ, settled in " << comparison.rounds
              << " round(s)" << std::endl;
    if (comparison.verdict == DrawingVerdict::Different && a.size() == b.size())
    {
        const auto width = static_cast<std::size_t>(std::ceil(fresh.Width())) + 2u;
        std::size_t left = SIZE_MAX, top = SIZE_MAX, right = 0u, bottom = 0u;
        for (std::size_t i = 0u; i < a.size(); ++i)
            if (a[i] != b[i])
            {
                const auto x = (i / 4u) % width, y = (i / 4u) / width;
                left = std::min(left, x), top = std::min(top, y), right = std::max(right, x), bottom = std::max(bottom, y);
            }
        const auto hit  = fresh.HitTest(static_cast<float>(left + right) * 0.5f, static_cast<float>(top + bottom) * 0.5f);
        const auto text = TextCopy(fresh.Document().Map().Display());
        const auto from = hit.position > 8u ? hit.position - 8u : 0u;
        std::wcout << L"    differing pixels in (" << left << L',' << top << L")-(" << right << L',' << bottom << L") near display \""
                   << std::wstring(text.substr(from, std::min<std::size_t>(16u, text.size() - from))) << L"\"" << std::endl;
    }
    Require(comparison.verdict != DrawingVerdict::Unsettled, "the renderer settles: the carried geometry draws alike twice within the bounded rounds");
    Require(comparison.verdict == DrawingVerdict::Same, "the carried geometry draws the pixels a fresh one draws");
}
// Whether the document's table lies inside a checked or unchecked task item, as the task case means it to.
bool TableInsideTask(const SemanticDocument& document)
{
    const auto elements = document.Elements();
    for (const auto& element : elements)
        if (element.role == SemanticRole::Table)
            for (auto owner = element.parent; owner != MarkdownNoNode && owner < elements.size(); owner = elements[owner].parent)
                if (elements[owner].role == SemanticRole::Task || elements[owner].role == SemanticRole::ListItem)
                    return true;
    return false;
}

// The work of each kind of change: a prose edit or a width step measures nothing again, an edit inside a table measures that
// table again and carries the other, and each table's source is compared once per preparation in both presentations.
void TestRichTableMeasurementsCarryAcrossEdits()
{
    const auto factory = RichSemanticGeometryTests::Factory();
    for (const auto style : {MarkdownPresentationStyle::Subtle, MarkdownPresentationStyle::Default})
    {
        const bool subtle            = style == MarkdownPresentationStyle::Subtle;
        auto options                 = TableOptions();
        options.markdownPresentation = style;
        Chain chain;
        PreparedSemanticGeometry geometry;
        auto text        = TableSource();
        const auto base  = Prepare(geometry, factory.get(), chain.Publish(text), options);
        const auto cells = std::size_t{13u * 3u + 3u * 2u};
        std::cout << "  " << (subtle ? "Subtle" : "Default") << " first preparation: " << base.probes << " measurements, " << base.cells << " cell layouts\n";
        Require(base.probes == (subtle ? cells : 0u) && base.cells > 0u, "the first preparation measures every cell (Subtle only) and lays every cell");
        // A prose insert before the tables.
        text             = TableSource(L"alphax");
        auto document    = chain.Publish(text);
        const auto prose = Prepare(geometry, factory.get(), document, options);
        std::cout << "  prose insert: " << prose.probes << " measurements, " << prose.cells << " cell layouts, " << prose.compared << " units compared (tables "
                  << TableUnits(text) << " units)\n";
        Require(prose.probes == 0u && prose.cells == 0u, "a prose insert measures and lays no table cell");
        Require(prose.compared > 0u && prose.compared <= TableUnits(text), "a prose insert compares each table's source once");
        CheckFresh(geometry, factory.get(), document, options, "after a prose insert the geometry equals a fresh one");
        // A width step.
        auto narrow      = options;
        narrow.widthDip  = 333.0f;
        const auto width = Prepare(geometry, factory.get(), document, narrow);
        std::cout << "  width step: " << width.probes << " measurements, " << width.cells << " cell layouts, " << width.compared << " units compared\n";
        Require(width.probes == 0u && width.cells > 0u && width.compared == 0u, "a width step measures nothing again and lays the cells at their widths");
        CheckFresh(geometry, factory.get(), document, narrow, "after a width step the geometry equals a fresh one");
        // An insert inside a cell of the first table: that table is measured again, the second is carried.
        text              = TableSource(L"alphax", L"wide cell text that grew");
        document          = chain.Publish(text);
        const auto inside = Prepare(geometry, factory.get(), document, narrow);
        std::cout << "  insert in a cell: " << inside.probes << " measurements, " << inside.cells << " cell layouts\n";
        Require(inside.probes == (subtle ? 13u * 3u : 0u), "an edit in a table measures that table again and carries the other");
        CheckFresh(geometry, factory.get(), document, narrow, "after an edit in a cell the geometry equals a fresh one");
    }
}

// Anything a measurement is made from is in its key: after each change, the geometry equals one prepared with no previous
// generation, and a change of an input measures again.
void TestRichTableMeasurementsAreNeverStale()
{
    const auto factory = RichSemanticGeometryTests::Factory();
    struct Change
    {
        const char* name;
        void (*apply)(LayoutOptions&);
        bool measures;
    };
    const Change changes[] = {
        {"font family", [](LayoutOptions& options) { options.fontFamily = L"Arial"; }, true},
        {"font size", [](LayoutOptions& options) { options.fontSizeDip = 17.0f; }, true},
        {"code font size", [](LayoutOptions& options) { options.codeFontSizeDip = 19.0f; }, true},
        {"dpi", [](LayoutOptions& options) { options.dpi = 144.0f; }, true},
        {"locale", [](LayoutOptions& options) { options.locale = L"ar-sa"; }, true},
        {"reading direction", [](LayoutOptions& options) { options.readingDirection = DWRITE_READING_DIRECTION_RIGHT_TO_LEFT; }, true},
        {"first-strong paragraph direction", [](LayoutOptions& options) { options.autoParagraphDirection = true; }, true},
        {"line height", [](LayoutOptions& options) { options.lineHeightMultiplier = 1.6f; }, true},
        {"text alignment", [](LayoutOptions& options) { options.textAlignment = DWRITE_TEXT_ALIGNMENT_CENTER; }, true},
        {"table overflow", [](LayoutOptions& options) { options.tableOverflow = true; }, true},
        {"width (no measurement input)", [](LayoutOptions& options) { options.widthDip = 260.0f; }, false},
        {"wider still (no measurement input)", [](LayoutOptions& options) { options.widthDip = 1400.0f; }, false},
    };
    const auto document = Chain().Publish(TableSource());
    // Every typography is used once before the comparisons. Windows draws a font face at a size slightly differently (a
    // hundred bytes or so of a drawing) for a fraction of a second after the first use of that face and size on the
    // machine, then switches once, sometimes in two steps, and never again. The effect belongs to the machine, per face and
    // size, and to time: it is not tied to the first layouts of a process, and the carried and the fresh geometries are
    // equal throughout. Warming here only helps when the switch is over before the comparisons start, so each comparison
    // also draws carried, fresh and carried again and repeats a round in which the renderer changed (CompareDrawings).
    for (const auto& change : changes)
    {
        auto options = TableOptions();
        change.apply(options);
        PreparedSemanticGeometry warm;
        static_cast<void>(Prepare(warm, factory.get(), document, options));
        static_cast<void>(Pixels(warm));
    }
    {
        PreparedSemanticGeometry carried;
        static_cast<void>(Prepare(carried, factory.get(), document, TableOptions(), {1u, 1u}));
        const auto work = Prepare(carried, factory.get(), document, TableOptions(), {2u, 1u});
        Require(work.probes > 0u, "a typography generation change measures the table again even when its options are unchanged");
        PreparedSemanticGeometry fresh;
        static_cast<void>(Prepare(fresh, factory.get(), document, TableOptions(), {2u, 1u}));
        Require(SameGeometry(carried, fresh), "after a typography generation change the geometry equals a fresh one");
    }
    for (const auto& change : changes)
    {
        PreparedSemanticGeometry carried;
        static_cast<void>(Prepare(carried, factory.get(), document, TableOptions()));
        auto options = TableOptions();
        change.apply(options);
        const auto work = Prepare(carried, factory.get(), document, options);
        std::cout << "  " << change.name << ": " << work.probes << " measurements" << std::endl;
        CheckFresh(carried, factory.get(), document, options, "after an option change the carried geometry equals a fresh one");
        Require(change.measures ? work.probes > 0u : work.probes == 0u, "an input of a measurement measures again, and only an input does");
    }
    // Document changes, with or without an option change between the two edits. A table whose display may have changed, or
    // whose block was rebuilt, is measured again; one whose block was reused and whose options are unchanged is carried.
    // Whatever the work, the geometry equals a fresh one.
    enum class Expect
    {
        Measures,  // at least one measurement
        Carries,   // none
        FirstTable // exactly the cells of the edited one of two equal tables
    };
    struct Edit
    {
        const char* name;
        std::wstring before, after;
        LayoutOptions optionsBefore, optionsAfter;
        Expect expect;
    };
    auto strike                 = TableOptions();
    strike.strikeCompletedTasks = true;
    auto dpi                    = TableOptions();
    dpi.dpi                     = 144.0f;
    auto arial                  = TableOptions();
    arial.fontFamily            = L"Arial";
    const std::wstring table    = L"| cell | note |\n| --- | --- |\n";
    const std::wstring equal    = table + L"| same | x |\n";
    const Edit edits[]          = {
        {"footnote renumbered in a cell",
         L"Intro.\n\n" + table + L"| a[^b] | x |\n\n[^a]: First.\n[^b]: Second.\n",
         L"Intro[^a].\n\n" + table + L"| a[^b] | x |\n\n[^a]: First.\n[^b]: Second.\n",
         TableOptions(),
         TableOptions(),
         Expect::Measures},
        {"link reference definition removed",
         L"Intro.\n\n" + table + L"| [label][r] | x |\n\n[r]: https://example.test/\n",
         L"Intro.\n\n" + table + L"| [label][r] | x |\n\nNo definition.\n",
         TableOptions(),
         TableOptions(),
         Expect::Measures},
        {"task checked around a table",
         L"- [ ] task\n\n  | cell | note |\n  | --- | --- |\n  | done | x |\n\nEnd.\n",
         L"- [x] task\n\n  | cell | note |\n  | --- | --- |\n  | done | x |\n\nEnd.\n",
         strike,
         strike,
         Expect::Measures},
        {"prose edit and a DPI change between the edits", TableSource(), TableSource(L"alphax"), TableOptions(), dpi, Expect::Measures},
        {"prose edit and a font change between the edits", TableSource(), TableSource(L"alphax"), TableOptions(), arial, Expect::Measures},
        // The heading a cell's link targets is renamed in another block; the table's source is unchanged.
        {"heading a cell links to renamed",
         L"# Target\n\nIntro.\n\n" + table + L"| [go](#target) | x |\n\nEnd.\n",
         L"# Renamed\n\nIntro.\n\n" + table + L"| [go](#target) | x |\n\nEnd.\n",
         TableOptions(),
         TableOptions(),
         Expect::Carries},
        // Two tables of identical source: an edit in one measures that one only, and the other keeps its own sizing.
        {"first of two equal tables edited",
         L"Intro.\n\n" + equal + L"\nBetween.\n\n" + equal + L"\nEnd.\n",
         L"Intro.\n\n" + table + L"| same, now a much wider cell | x |\n\nBetween.\n\n" + equal + L"\nEnd.\n",
         TableOptions(),
         TableOptions(),
         Expect::FirstTable},
        {"second of two equal tables edited",
         L"Intro.\n\n" + equal + L"\nBetween.\n\n" + equal + L"\nEnd.\n",
         L"Intro.\n\n" + equal + L"\nBetween.\n\n" + table + L"| same, now a much wider cell | x |\n\nEnd.\n",
         TableOptions(),
         TableOptions(),
         Expect::FirstTable},
    };
    for (const auto& edit : edits)
    {
        Chain chain;
        PreparedSemanticGeometry carried;
        static_cast<void>(Prepare(carried, factory.get(), chain.Publish(edit.before), edit.optionsBefore));
        const auto edited = chain.Publish(edit.after);
        if (std::string_view(edit.name).starts_with("task"))
            Require(TableInsideTask(*edited), "the task case's table lies inside the task item");
        const auto work = Prepare(carried, factory.get(), edited, edit.optionsAfter);
        std::cout << "  " << edit.name << ": " << work.probes << " measurements" << std::endl;
        CheckFresh(carried, factory.get(), edited, edit.optionsAfter, "after a document change the carried geometry equals a fresh one");
        if (edit.expect == Expect::Measures)
            Require(work.probes > 0u, "a table whose display or options may have changed is measured again");
        else if (edit.expect == Expect::Carries)
            Require(work.probes == 0u, "a table whose block was reused under the same options is carried");
        else
            Require(work.probes == 4u, "of two equal tables only the edited one is measured again (its four cells)");
    }
    // A presentation change, and another factory: measured again.
    {
        PreparedSemanticGeometry carried;
        auto plain                 = TableOptions();
        plain.markdownPresentation = MarkdownPresentationStyle::Default;
        static_cast<void>(Prepare(carried, factory.get(), document, plain));
        const auto work = Prepare(carried, factory.get(), document, TableOptions());
        Require(work.probes > 0u, "a change to the Subtle presentation measures");
        CheckFresh(carried, factory.get(), document, TableOptions(), "after a presentation change the geometry equals a fresh one");
        wil::com_ptr<IDWriteFactory> isolated;
        THROW_IF_FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(isolated.put())));
        const auto other = Prepare(carried, isolated.get(), document, TableOptions());
        Require(other.probes > 0u, "another factory measures again: no layout of one factory is carried to another");
        CheckFresh(carried, isolated.get(), document, TableOptions(), "after a factory change the geometry equals a fresh one");
    }
}

#if DXUI_ENABLE_DIAGNOSTICS
// Negative control: a carry that ignores the options (a deliberately wrong key) is caught by both comparisons of
// TestRichTableMeasurementsAreNeverStale, the geometry's and the three-drawing comparison of the pixels.
void TestRichTableCarryIgnoringOptionsIsCaught()
{
    const auto factory                                       = RichSemanticGeometryTests::Factory();
    const auto document                                      = Chain().Publish(TableSource());
    DxUi::RichText::Detail::testRichTableCarryIgnoresOptions = true;
    const auto restore = wil::scope_exit([]() noexcept { DxUi::RichText::Detail::testRichTableCarryIgnoresOptions = false; });
    PreparedSemanticGeometry wrong;
    static_cast<void>(Prepare(wrong, factory.get(), document, TableOptions()));
    auto larger        = TableOptions();
    larger.fontSizeDip = 21.0f;
    const auto work    = Prepare(wrong, factory.get(), document, larger);
    PreparedSemanticGeometry fresh;
    static_cast<void>(Prepare(fresh, factory.get(), document, larger));
    const auto comparison = CompareDrawings(wrong, fresh);
    std::cout << "  negative control (carry ignoring the options): " << work.probes << " measurements, geometry "
              << (SameGeometry(wrong, fresh) ? "equal" : "different") << ", drawings "
              << (comparison.verdict == DrawingVerdict::Different ? "different" : "not reported different") << " (" << comparison.carried.size() << " vs "
              << comparison.fresh.size() << " bytes, " << CountDifferences(comparison.carried, comparison.fresh) << " differ, " << comparison.rounds
              << " round(s))" << std::endl;
    Require(work.probes == 0u && ! SameGeometry(wrong, fresh), "a deliberately wrong carry is caught by the comparison with a fresh geometry");
    Require(comparison.verdict == DrawingVerdict::Different, "a deliberately wrong carry is reported by the three-drawing comparison of the pixels");
}
#endif

// The three-drawing comparison passes while the system's drawing of a font face changes under it. A face and size no other
// test uses is prepared (the carried geometry from another typography, the fresh one with none), then compared again and
// again for longer than the effect lasts (a fraction of a second after the first use of the face and size on the machine),
// with a pause between drawings so that a switch falls inside some comparison. Every comparison must settle and agree. The
// effect cannot be forced twice on one machine, because the system keeps the face warm afterwards (and no system cache is
// reset here): when the face is already warm the test reports that the effect did not occur and still passes.
void TestRichTableComparisonSurvivesTheFirstUseOfAFont()
{
    const auto factory  = RichSemanticGeometryTests::Factory();
    const auto document = Chain().Publish(TableSource());
    auto options        = TableOptions();
    options.fontFamily  = L"Palatino Linotype";
    options.fontSizeDip = 16.37f;
    PreparedSemanticGeometry carried;
    static_cast<void>(Prepare(carried, factory.get(), document, TableOptions()));
    const auto start = GetTickCount64();
    static_cast<void>(Prepare(carried, factory.get(), document, options));
    PreparedSemanticGeometry fresh;
    static_cast<void>(Prepare(fresh, factory.get(), document, options));
    Require(SameGeometry(carried, fresh), "the carried and the fresh geometries are equal");
    constexpr DWORD pause = 40u, windowMs = 1500u;
    int comparisons = 0, repeated = 0;
    do
    {
        const auto comparison = CompareDrawings(carried, fresh, pause);
        ++comparisons;
        repeated += comparison.repeated;
        Require(comparison.verdict != DrawingVerdict::Unsettled, "the comparison settles within its bounded rounds");
        Require(comparison.verdict == DrawingVerdict::Same, "the carried geometry draws the pixels a fresh one draws, whenever the comparison is made");
        Sleep(pause);
    } while (GetTickCount64() - start < windowMs);
    std::cout << "  " << comparisons << " comparisons over " << (GetTickCount64() - start) << " ms from the first use of the face: ";
    if (repeated)
        std::cout << repeated << " round(s) repeated because the renderer changed; the effect occurred and every comparison still agreed" << std::endl;
    else
        std::cout << "the effect did not occur in this run (the face was already warm on this machine)" << std::endl;
}

// What bounds one Advance call when every measurement is carried: each cell is still one block step of the measuring
// phase, so a turn stays within its block-step budget. On a 200x5 table.
void TestRichTableTurnsAreBoundedWhenCarried()
{
    const auto factory = RichSemanticGeometryTests::Factory();
    const auto options = TableOptions();
    const auto source  = [](std::wstring_view prose)
    {
        std::wstring text = L"Paragraph " + std::wstring(prose) + L".\n\n| Name | Kind | Size | Owner | State |\n| --- | --- | --- | --- | --- |\n";
        for (int row = 0; row < 200; ++row)
            text += std::format(L"| item{} | k{} | {} | o{} | ok |\n", row, row % 7, row * 3, row % 5);
        return text + L"\nAfter the table.\n";
    };
    Chain chain;
    PreparedSemanticGeometry geometry;
    static_cast<void>(Prepare(geometry, factory.get(), chain.Publish(source(L"a")), options));
    int edit = 0;
    for (const std::size_t steps : {std::size_t{16u}, std::size_t{64u}, std::size_t{256u}})
    {
        const auto document = chain.Publish(source(std::wstring(static_cast<std::size_t>(++edit) + 1u, L'a')));
        const DxUi::Detail::WorkCounterScope scope;
        geometry.Begin(factory.get(), document, options);
        std::size_t turns = 0u, largestSteps = 0u, totalSteps = 0u;
        while (geometry.Pending())
        {
            const auto result = geometry.Advance({1u, steps});
            ++turns;
            largestSteps = std::max(largestSteps, result.blockSteps);
            totalSteps += result.blockSteps;
            Require(turns < 100000u, "the preparation finishes");
        }
        const auto delta = scope.Delta().rich;
        std::cout << "  200x5 table, every measurement carried, " << steps << " block steps per turn: " << turns << " owner turns, " << totalSteps
                  << " block steps, at most " << largestSteps << " in one turn, " << delta.tableProbeLayouts << " measurements, " << delta.tableCellLayouts
                  << " cell layouts\n";
        Require(geometry.Ready() && delta.tableProbeLayouts == 0u && delta.tableCellLayouts == 0u, "every measurement and cell was carried or reused");
        Require(largestSteps <= steps, "a turn of carried measurements stays within the block-step budget");
        Require(turns >= 1000u / steps, "the 1,000 cells need at least that many turns of the budget's size");
    }
}
} // namespace

void RunRichTableTests()
{
    DXUI_RUN_TEST(TestRichTableFitsIntrinsicWords);
    DXUI_RUN_TEST(TestRichTableMeasurementsCarryAcrossEdits);
    DXUI_RUN_TEST(TestRichTableMeasurementsAreNeverStale);
#if DXUI_ENABLE_DIAGNOSTICS
    DXUI_RUN_TEST(TestRichTableCarryIgnoringOptionsIsCaught);
#endif
    DXUI_RUN_TEST(TestRichTableComparisonSurvivesTheFirstUseOfAFont);
    DXUI_RUN_TEST(TestRichTableTurnsAreBoundedWhenCarried);
}
