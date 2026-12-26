#include "Controls.Tests.RichSemanticGeometry.h"
#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls/DxUi.RichPageFlow.h"
#include "Controls/DxUi.SemanticExtensions.h"
#include "Support.Tests.FatalChildren.h"
#include "Support.Tests.PreparedFlowchart.h"
#include "Support.Tests.RichHoverIndex.h"
#include "Support.Tests.RichReuseAcrossEdits.h"
#include "Support.Tests.RichSemanticEditor.h"
#include "Support.Tests.RichSemanticGeometry.h"
#include "Support.Tests.RichSvgStrips.h"
#include "Support/Utilities.h"
namespace
{
void TestRichPaperVisibleCodeUsesPageViewport()
{
    using namespace DxUi::RichText;
    using namespace DxUi::RichText::Detail;
    std::wstring source = L"```cpp\n";
    for (unsigned line = 0u; line < 48u; ++line)
        source += L"int early = 0;\n";
    source += L"```\n\n";
    for (unsigned paragraph = 0u; paragraph < 26u; ++paragraph)
        source += L"A paragraph of intervening prose.\n\n";
    source += L"```cpp\nreturn 42;\n```\n";

    const auto write    = RichSemanticGeometryTests::Factory();
    const auto document = RichSemanticDocumentTests::Build(source);
    LayoutOptions options;
    options.widthDip    = 500.f;
    options.fontSizeDip = 16.f;
    options.paper       = PaperLayout{.widthDip     = 500.f,
                                      .heightDip    = 245.f,
                                      .leftDip      = 25.f,
                                      .topDip       = 22.f,
                                      .rightDip     = 25.f,
                                      .bottomDip    = 22.f,
                                      .columnGapDip = 20.f,
                                      .pageGapDip   = 18.f,
                                      .columns      = 2u,
                                      .viewScale    = .75f};
    PreparedSemanticGeometry geometry;
    geometry.Begin(write.get(), document, options);
    RichSemanticGeometryTests::Complete(geometry);

    std::vector<std::size_t> code;
    const auto elements = document->Elements();
    for (std::size_t index = 0u; index < elements.size(); ++index)
        if (elements[index].role == SemanticRole::Code)
            code.push_back(index);
    const auto pages = geometry.PaperPages();
    Require(code.size() == 2u && pages && pages->count > 2u, "fixture prepares two code blocks across several physical pages");
    const auto early = geometry.SourceCaret(source.find(L"int early"));
    const auto late  = geometry.SourceCaret(source.find(L"return 42;"));
    Require(late.y > pages->strideDip * 2.f, "the second code block is on a later page");
    Require(geometry.VisibleCodeElements(early.y + early.height * .25f, early.y + early.height * .75f) == std::vector{code.front()},
            "visible code in the first paper viewport comes from the first block");
    Require(geometry.VisibleCodeElements(late.y + late.height * .25f, late.y + late.height * .75f) == std::vector{code.back()},
            "visible code in a later paper viewport comes from the physically visible block");
    Require(geometry.VisibleCodeElements(pages->heightDip + 1.f, pages->strideDip - 1.f).empty(), "a page gap has no code to prepare");
    Require(geometry.VisibleCodeElements(0.f, geometry.Height()) == code, "each visible block is returned once in source order");
}

void TestRichPaperNativeColumnCaretAndSelection()
{
    using namespace DxUi::RichText;
    AttachedHostWindow window;
    auto& host          = window.Host();
    std::wstring source = L"---\r\ntitle: Source paper\r\npaper: {}\r\n---\r\n\r\n## Abstract\r\n\r\nA **formatted** paragraph across the full width.\r\n\r\n";
    const auto body     = source.size();
    std::array<std::size_t, 24u> paragraphs{};
    for (auto& start : paragraphs)
    {
        start = source.size();
        source += L"Paragraph with findings.\r\n\r\n";
    }
    auto root    = std::make_unique<DxUi::RichTextEditor>(source);
    auto* editor = root.get();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    editor->SetBounds(D2D1::RectF(0.f, 0.f, 520.f, 380.f));
    DxUi::RichTextEditorAppearance appearance;
    appearance.paddingDip         = 0.f;
    appearance.bodyFontSizeDip    = 14.f;
    appearance.bodyFontFamily     = L"Segoe UI";
    appearance.headingFontSizeDip = {22.f, 18.f, 16.f, 16.f, 16.f, 16.f};
    appearance.paper              = PaperLayout{.widthDip     = 500.f,
                                                .heightDip    = 320.f,
                                                .leftDip      = 20.f,
                                                .topDip       = 16.f,
                                                .rightDip     = 20.f,
                                                .bottomDip    = 16.f,
                                                .columnGapDip = 20.f,
                                                .pageGapDip   = 20.f,
                                                .columns      = 2u,
                                                .wideUntil    = body};
    auto heading                  = std::make_shared<PaperHeading>();
    heading->title                = L"Source paper";
    heading->authors              = L"Mira Vale";
    appearance.paperHeading       = heading;
    editor->SetAppearance(appearance);
    host.SetRoot(std::move(root));
    host.SetFocusControl(editor, false);
    Require(PrepareNativeContentForTests(host), "prepare source-backed paper geometry");
    const auto semantic = editor->GetAcknowledgedSemanticDocument(host);
    Require(semantic && semantic->Map().Display().find(L"Source paper\nMira Vale\n") != std::wstring_view::npos &&
                semantic->Map().Display().find(L"title:") == std::wstring_view::npos,
            "title and authors replace the Properties label without changing the manuscript header source");
    const auto viewport = editor->TryGetTextInputViewportRect();
    Require(viewport.has_value(), "the hidden host exposes its text viewport for fit-to-pane");
    const auto scale = std::clamp((viewport->right - viewport->left) / 500.f, .125f, 1.f);
    const auto pages = editor->TryGetPreparedPaperPages(host);
    Require(pages && pages->count > 1u && std::abs(pages->widthDip - 500.f * scale) < .01f && std::abs(pages->heightDip - 320.f * scale) < .01f &&
                std::abs(pages->strideDip - 340.f * scale) < .01f,
            "fit-to-pane scales the accepted paper, margins and page stride together");
    const auto originalHeading = editor->TryGetTextInputCaretRect(host, source.find(L"Abstract") + 8u);
    Require(originalHeading.has_value(), "the heading has a native source caret");
    appearance.headingFontFamily = L"Consolas";
    editor->SetAppearance(appearance);
    Require(PrepareNativeContentForTests(host), "changing the heading family retires the previous native geometry");
    const auto changedHeading = editor->TryGetTextInputCaretRect(host, source.find(L"Abstract") + 8u);
    Require(changedHeading && std::abs(changedHeading->left - originalHeading->left) > .5f && editor->GetText() == source && ! editor->CanUndo(),
            "paper typography changes the real native line while source and history stay exact");
    const auto first = editor->TryGetTextInputCaretRect(host, paragraphs.front());
    Require(first && std::abs(first->left - viewport->left - 20.f * scale) < .1f && first->top > changedHeading->top,
            "body starts below the full-width abstract");

    std::optional<std::size_t> right, later;
    for (const auto offset : paragraphs)
    {
        const auto caret = editor->TryGetTextInputCaretRect(host, offset);
        Require(caret.has_value(), "parsed body text retains a source caret on each page");
        if (caret->left > viewport->left + 250.f * scale && caret->top < viewport->top + 320.f * scale && ! right)
            right = offset;
        if (caret->top > viewport->top + 340.f * scale && ! later)
            later = offset;
    }
    Require(right && later && *later > *right, "body flows through the right column before moving to the next physical page");
    const auto rightCaret = editor->TryGetTextInputCaretRect(host, *right);
    const auto hit        = editor->HitTestSourceDropPoint(host, {rightCaret->left + .15f, (rightCaret->top + rightCaret->bottom) * .5f});
    Require(hit == right, "pointer hit on the right column returns the authored source offset");
    editor->SetSelection({*right, *right});
    Require(editor->OnKeyDown(host, VK_UP, MK_SHIFT), "extend the source selection across a column with the keyboard");
    const auto selected = editor->GetSelection();
    Require(selected.anchor == *right && selected.caret < *right, "vertical navigation follows manuscript reading order and retains the anchor");
    Require(editor->OnKeyDown(host, VK_DELETE, 0u) && editor->Undo() && editor->GetText() == source && editor->GetSelection() == selected,
            "erasure and Undo round trip the selection across columns through the shared Markdown history");
}

void TestRichPaperNativeLineSpacingAndJustification()
{
    using namespace DxUi::RichText;
    using namespace DxUi::RichText::Detail;
    const auto initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (initialized != RPC_E_CHANGED_MODE)
        THROW_IF_FAILED(initialized);
    const auto apartment = wil::scope_exit([&]() noexcept
    {
        if (SUCCEEDED(initialized))
            CoUninitialize();
    });
    wil::com_ptr<IWICImagingFactory> imaging;
    THROW_IF_FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(imaging.put())));
    wil::com_ptr<IWICBitmap> bitmap;
    THROW_IF_FAILED(imaging->CreateBitmap(300u, 500u, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bitmap.put()));
    wil::com_ptr<ID2D1Factory> drawing;
    THROW_IF_FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, drawing.put()));
    wil::com_ptr<ID2D1RenderTarget> raster;
    THROW_IF_FAILED(drawing->CreateWicBitmapRenderTarget(bitmap.get(), D2D1::RenderTargetProperties(), raster.put()));
    raster->SetDpi(96.f, 96.f);
    const auto write          = RichSemanticGeometryTests::Factory();
    const std::wstring source = L"Initial $\\frac{\\frac{a}{b}}{\\frac{c}{d}}$ line.  \nSecond plain line.  \nThird plain line.\n\n"
                                L"Alpha beta gamma delta epsilon zeta eta theta iota kappa lambda mu nu xi omicron pi rho.\n\n"
                                L"## References\n\nAlpha beta gamma delta epsilon zeta eta theta iota kappa lambda mu nu xi omicron pi rho.\n";
    const auto document       = RichSemanticDocumentTests::Build(source, MarkdownProfile::RichMarkdown);
    LayoutOptions options;
    options.widthDip             = 290.f;
    options.fontSizeDip          = 15.f;
    options.lineHeightMultiplier = 1.15f;
    options.paper = PaperLayout{.widthDip = 290.f, .heightDip = 490.f, .leftDip = 30.f, .topDip = 25.f, .rightDip = 30.f, .bottomDip = 25.f, .columns = 1u};
    options.paper->pageNumbers     = false;
    options.paper->referencesFrom  = source.find(L"## References");
    options.paper->referencesUntil = source.size();
    const auto bodyBeta            = source.find(L"beta");
    const auto referencesBeta      = source.rfind(L"beta");
    options.paper->justifyText     = false;
    PreparedSemanticGeometry leading;
    leading.Begin(write.get(), document, options, drawing.get(), {}, {}, raster.get());
    RichSemanticGeometryTests::Complete(leading);
    options.paper->justifyText = true;
    PreparedSemanticGeometry manuscript;
    manuscript.Begin(write.get(), document, options, drawing.get(), {}, {}, raster.get());
    RichSemanticGeometryTests::Complete(manuscript);
    const auto initial = manuscript.SourceCaret(0u);
    const auto second  = manuscript.SourceCaret(source.find(L"Second"));
    const auto third   = manuscript.SourceCaret(source.find(L"Third"));
    Require(second.y - initial.y > third.y - second.y + 2.f, "a tall native equation expands its line while following plain lines use normal leading");
    Require(manuscript.SourceCaret(bodyBeta).x > leading.SourceCaret(bodyBeta).x + .25f,
            "column justification distributes extra width between words of a wrapped body line");
    Require(std::abs(manuscript.SourceCaret(referencesBeta).x - leading.SourceCaret(referencesBeta).x) < .02f,
            "the same text inside References remains leading-aligned");

    constexpr std::wstring_view panelText = L"> [!INFO]\n> First line.  \n> Last line.\n\nFollowing paragraph.\n";
    const auto panelDocument              = RichSemanticDocumentTests::Build(panelText, MarkdownProfile::RichMarkdown);
    const auto elements                   = panelDocument->Elements();
    const auto panelElement               = std::ranges::find(elements, CalloutTone::Information, &SemanticElement::calloutTone);
    Require(panelElement != elements.end() && panelElement->name == L"Information", "INFO defaults to a visible Information status");
    options.paper->columns      = 2u;
    options.paper->columnGapDip = 12.f;
    PreparedSemanticGeometry panelGeometry;
    panelGeometry.Begin(write.get(), panelDocument, options);
    RichSemanticGeometryTests::Complete(panelGeometry);
    const auto card        = panelGeometry.ElementBounds(static_cast<std::size_t>(panelElement - elements.begin()));
    const auto lastLine    = panelGeometry.SourceCaret(panelText.find(L"Last line"));
    const auto following   = panelGeometry.SourceCaret(panelText.find(L"Following"));
    const auto columnRight = options.paper->leftDip + options.paper->WidthFor(false);
    Require(card.has_value(), "a visible Information callout has bounds");
    Require(card->right <= columnRight - .5f, "the callout reserves space for the right stroke inside the column");
    Require(card->bottom >= lastLine.y + lastLine.height + 4.f, "the callout has padding below its last line");
    Require(following.y >= card->bottom + 4.f, "the callout leaves a gap before the following paragraph");
    wil::com_ptr<ID2D1SolidColorBrush> text, border;
    THROW_IF_FAILED(raster->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Black), text.put()));
    THROW_IF_FAILED(raster->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Magenta), border.put()));
    raster->BeginDraw();
    raster->Clear(D2D1::ColorF(D2D1::ColorF::White));
    panelGeometry.Draw(raster.get(), text.get(), border.get(), {}, 0.f, 490.f);
    THROW_IF_FAILED(raster->EndDraw());
    const WICRect sample{static_cast<INT>(card->right) - 2, static_cast<INT>((card->top + card->bottom) * .5f), 5, 1};
    std::array<BYTE, 20> pixels{};
    THROW_IF_FAILED(bitmap->CopyPixels(&sample, static_cast<UINT>(pixels.size()), static_cast<UINT>(pixels.size()), pixels.data()));
    bool visibleRightStroke = false;
    for (std::size_t pixel = 0u; pixel < pixels.size(); pixel += 4u)
        visibleRightStroke = visibleRightStroke || (pixels[pixel] > 170u && pixels[pixel + 1u] < 180u && pixels[pixel + 2u] > 170u);
    Require(visibleRightStroke, "a colored right border survives the physical column clip");
}

// A software picture of prepared paper geometry: magenta decoration on white, one device pixel per DIP.
struct PaperPicture
{
    static constexpr UINT width = 300u, height = 500u;
    PaperPicture()
    {
        THROW_IF_FAILED(imaging->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bitmap.put()));
        THROW_IF_FAILED(drawing->CreateWicBitmapRenderTarget(bitmap.get(), D2D1::RenderTargetProperties(), target.put()));
        target->SetDpi(96.f, 96.f);
        THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Black), text.put()));
        THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Magenta), decoration.put()));
    }
    template <class Draw> void Paint(Draw&& draw)
    {
        target->BeginDraw();
        target->Clear(D2D1::ColorF(D2D1::ColorF::White));
        draw();
        THROW_IF_FAILED(target->EndDraw());
        const WICRect all{0, 0, static_cast<INT>(width), static_cast<INT>(height)};
        THROW_IF_FAILED(bitmap->CopyPixels(&all, width * 4u, static_cast<UINT>(pixels.size()), pixels.data()));
    }
    [[nodiscard]] bool Blank() const noexcept
    {
        return std::ranges::all_of(pixels, [](BYTE value) { return value == 255u; });
    }
    // The rows in [first, last) that a horizontal decoration stroke crosses, seen at one column of pixels.
    [[nodiscard]] unsigned StrokeRows(float x, float first, float last) const noexcept
    {
        unsigned rows{};
        for (auto y = static_cast<std::size_t>(first); y < static_cast<std::size_t>(last) && y < height; ++y)
        {
            const auto* pixel = pixels.data() + (y * width + static_cast<std::size_t>(x)) * 4u;
            rows += pixel[0] > 170u && pixel[1] < 200u && pixel[2] > 170u;
        }
        return rows;
    }

    wil::com_ptr<IWICImagingFactory> imaging = CreateWicFactoryForTest();
    wil::com_ptr<ID2D1Factory> drawing       = PreparedFlowchartTests::DrawingFactory();
    wil::com_ptr<IWICBitmap> bitmap;
    wil::com_ptr<ID2D1RenderTarget> target;
    wil::com_ptr<ID2D1SolidColorBrush> text, decoration;
    std::vector<BYTE> pixels = std::vector<BYTE>(std::size_t{width} * height * 4u);
};

void TestPaperFlowWideBandStartsBelowBothColumns()
{
    using namespace DxUi::RichText;
    using namespace DxUi::RichText::Detail;
    // Columns of 90 DIP from 10 to 110 down the page: three lines in the first, one in the second.
    const PaperLayout paper{
        .widthDip = 220.f, .heightDip = 120.f, .leftDip = 10.f, .topDip = 10.f, .rightDip = 10.f, .bottomDip = 10.f, .columnGapDip = 20.f, .columns = 2u};
    for (const bool fits : {true, false})
    {
        const std::array bands{PaperBand{0.f, 20.f, true},
                               PaperBand{20.f, 40.f},
                               PaperBand{40.f, 60.f},
                               PaperBand{60.f, 80.f},
                               PaperBand{80.f, 100.f},
                               PaperBand{100.f, fits ? 108.f : 120.f, true},
                               PaperBand{fits ? 108.f : 120.f, 140.f}};
        PaperFlow flow(paper);
        flow.Prepare(bands);
        const auto first = flow.SpansAt(0u);
        Require(first.size() >= 3u && first[1].bounds.left == 10.f && first[1].bounds.bottom == 96.f && first[2].bounds.left == 120.f &&
                    first[2].bounds.bottom == 56.f,
                "the narrow lines fill the first column and begin the second");
        const auto& wide = fits ? first[3] : flow.SpansAt(1u)[0];
        Require(wide.top == 100.f && wide.bounds.left == 10.f && wide.bounds.right == 210.f,
                "a full-width band after the second column starts at the left margin");
        Require(wide.bounds.top == (fits ? 102.f : 130.f), "a full-width band starts below the lowest column, or on the next page when it does not fit there");
    }
}

void TestRichPaperCalloutBottomEdgeFollowsItsLastLine()
{
    using namespace DxUi::RichText;
    using namespace DxUi::RichText::Detail;
    const auto initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (initialized != RPC_E_CHANGED_MODE)
        THROW_IF_FAILED(initialized);
    const auto apartment = wil::scope_exit([&]() noexcept
    {
        if (SUCCEEDED(initialized))
            CoUninitialize();
    });
    PaperPicture picture;
    const auto write  = RichSemanticGeometryTests::Factory();
    std::wstring code = L"> [!NOTE]\n> Opening.\n>\n> ```text\n", prose = L"> [!NOTE]\n> Opening.\n>\n> Closing.";
    for (unsigned line = 0u; line < 14u; ++line)
    {
        code += L"> row\n";
        prose += line < 11u ? L"  \n> row" : L"";
    }
    code += L"> last\n> ```\n\nFollowing.\n";
    prose += L"  \n> last\n\nFollowing.\n";
    struct Case
    {
        const std::wstring* text;
        std::size_t wideUntil;
        bool wideEnd;
        const char* message;
    };
    // The width changes inside the panel each time. Its last lines are in a column, except where a code block that begins
    // before the change keeps the full width to its end.
    for (const auto& [text, wideUntil, wideEnd, message] :
         {Case{&code, code.find(L"```text"), false, "a panel that ends with a code block in the second column closes under that block"},
          Case{&prose, prose.find(L"Closing"), false, "a panel that ends with text in the second column closes under that text"},
          Case{&code, code.find(L"row", code.find(L"row") + 1u), true, "a panel that ends with a full-width code block closes across the full width"}})
    {
        const auto& source  = *text;
        const auto document = RichSemanticDocumentTests::Build(source, MarkdownProfile::RichMarkdown);
        LayoutOptions options;
        options.fontSizeDip          = 14.f;
        options.markdownPresentation = MarkdownPresentationStyle::Subtle;
        options.paper                = PaperLayout{.widthDip     = 290.f,
                                                   .heightDip    = wideEnd ? 480.f : 280.f,
                                                   .leftDip      = 20.f,
                                                   .topDip       = 20.f,
                                                   .rightDip     = 20.f,
                                                   .bottomDip    = 20.f,
                                                   .columnGapDip = 10.f,
                                                   .columns      = 2u,
                                                   .wideUntil    = wideUntil};
        options.widthDip             = options.paper->WidthFor(false);
        PreparedSemanticGeometry geometry;
        geometry.Begin(write.get(), document, options);
        RichSemanticGeometryTests::Complete(geometry);
        const auto last = geometry.SourceCaret(source.find(L"last"));
        const auto end  = last.y + last.height;
        Require((last.x > 150.f) != wideEnd && end + 34.f < options.paper->heightDip - 20.f, "the panel ends on the first page with room for its bottom edge");
        picture.Paint([&] { geometry.Draw(picture.target.get(), picture.text.get(), picture.decoration.get(), {}, 0.f, 480.f); });
        // Seen at the right of the second column, clear of the text. A code block has a trailing empty line and its own
        // bottom edge above the edge of the panel.
        Require(picture.StrokeRows(240.f, end + 3.f, end + 34.f) != 0u, message);
    }
}

void TestRichPaperOutlinesRefuseAnUnusableViewport()
{
    using namespace DxUi::RichText;
    using namespace DxUi::RichText::Detail;
    const auto initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (initialized != RPC_E_CHANGED_MODE)
        THROW_IF_FAILED(initialized);
    const auto apartment = wil::scope_exit([&]() noexcept
    {
        if (SUCCEEDED(initialized))
            CoUninitialize();
    });
    PaperPicture picture;
    const auto write    = RichSemanticGeometryTests::Factory();
    const auto document = RichSemanticDocumentTests::Build(L"One page.\n");
    LayoutOptions options;
    options.paper    = PaperLayout{.widthDip = 290.f, .heightDip = 400.f, .leftDip = 20.f, .topDip = 20.f, .rightDip = 20.f, .bottomDip = 20.f};
    options.widthDip = options.paper->WidthFor(false);
    PreparedSemanticGeometry geometry;
    geometry.Begin(write.get(), document, options);
    RichSemanticGeometryTests::Complete(geometry);
    const auto outlines = [&](float top, float bottom)
    { picture.Paint([&] { geometry.DrawPageOutlines(*picture.target.get(), picture.decoration.get(), {2.f, 2.f}, top, bottom); }); };
    outlines(0.f, 400.f);
    Require(! picture.Blank(), "an ordinary viewport draws the outline of its page");
    constexpr auto nan      = std::numeric_limits<float>::quiet_NaN();
    constexpr auto infinity = std::numeric_limits<float>::infinity();
    // A top that is a number with a bottom that is not walked page numbers without end before the function refused it.
    for (const auto& [top, bottom] :
         {std::pair{nan, nan}, std::pair{nan, 400.f}, std::pair{0.f, nan}, std::pair{400.f, 0.f}, std::pair{0.f, infinity}, std::pair{-infinity, 400.f}})
    {
        outlines(top, bottom);
        Require(picture.Blank(), "a viewport that is not finite, or is reversed, draws no page outline");
    }
}
void TestRichPaperGeneratedBibliographyReprepares()
{
    using namespace DxUi::RichText;
    using namespace DxUi::RichText::Detail;
    const auto write  = RichSemanticGeometryTests::Factory();
    const auto syntax = RichSemanticDocumentTests::Parse(L"## Findings\n\nA cited result [@park2025].\n\nA second paragraph.\n", MarkdownProfile::RichMarkdown);
    auto heading      = std::make_shared<PaperHeading>();
    heading->citationStyle    = PaperCitationStyle::Apa;
    heading->appendReferences = true;
    heading->references       = std::make_shared<const std::vector<PaperReference>>(
        std::initializer_list<PaperReference>{{L"park2025", L"Park", L"2025", L"Park, A. (2025). A cited result."}});
    SemanticBuilder builder;
    builder.SetPaperHeading(heading);
    builder.Begin(syntax);
    const auto document = RichSemanticDocumentTests::Complete(builder, *syntax);
    Require(document->Map().Display().find(L"Park, A. (2025). A cited result.") != std::wstring_view::npos,
            "fixture includes a generated bibliography outside all authored paragraph ranges");
    LayoutOptions options;
    options.paper    = PaperLayout{.widthDip = 290.f, .heightDip = 490.f, .leftDip = 30.f, .topDip = 25.f, .rightDip = 30.f, .bottomDip = 25.f};
    options.widthDip = options.paper->WidthFor(false);
    PreparedSemanticGeometry geometry;
    geometry.Begin(write.get(), document, options);
    RichSemanticGeometryTests::Complete(geometry);
    const auto height   = geometry.Height();
    const auto previous = geometry.Generation();
    Require(geometry.Begin(write.get(), document, options, nullptr, {}, std::make_shared<const RichImageResourceSet>()) == LayoutPreparationStatus::Pending,
            "a new resource publication begins geometry reuse with the same manuscript");
    RichSemanticGeometryTests::Complete(geometry);
    Require(geometry.Generation() > previous && geometry.Height() == height,
            "bibliography reflow retains the complete page geometry when resource publication changes");
}
#if DXUI_ENABLE_DIAGNOSTICS
template <unsigned Stage> void RichPreparationStageChild()
{
    RequireSucceeded(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED), "initialize preparation child apartment");
    const auto apartment = wil::scope_exit([] { CoUninitialize(); });
    AttachedHostWindow window;
    auto editor = std::make_unique<DxUi::RichTextEditor>(L"**retained** and $x$\n");
    editor->SetMarkdownAnalysisProfile(DxUi::RichText::MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    window.Host().SetRoot(std::move(editor));
    DxUi::RichText::Detail::testRichPreparationFailure = Stage;
    static_cast<void>(PrepareNativeContentForTests(window.Host()));
}
[[maybe_unused]] const bool richPreparationChildrenRegistered =
    DxUiFailureTests::RegisterFatalChildCase({L"rich-preparation-stage1", "SemanticStagingDiagnosticThrowOrigin", RichPreparationStageChild<1u>}) &&
    DxUiFailureTests::RegisterFatalChildCase({L"rich-preparation-stage2", "NativeGeometryDiagnosticThrowOrigin", RichPreparationStageChild<2u>});
#endif
void TestRichSemanticNativeObjectFailureContainment()
{
    AttachedHostWindow window;
    RichSemanticTests::Run([&]
    {
        RichSemanticEditorTests::NativeObjectFailureContainment(
            window.Host(), [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare native local object fallback"); });
    });
}
void TestRichSemanticNativeFallbackSyntaxOwnership()
{
    using namespace DxUi::RichText;
    const auto syntax = RichSemanticDocumentTests::Parse(L"# Heading\n\n$x$ **after**\n", MarkdownProfile::RichMarkdown);
    SemanticBuilder builder;
    builder.Begin(syntax);
    const auto original = RichSemanticDocumentTests::Complete(builder, *syntax);
    const auto math     = std::ranges::find(syntax->Inlines(), MarkdownInlineKind::Math, &MarkdownInline::kind);
    Require(math != syntax->Inlines().end(), "fallback ownership fixture contains one native object");
    for (const auto bad : {MarkdownRange{0u, 1u}, MarkdownRange{math->source.first + 1u, math->source.last}, MarkdownRange{3u, 2u}})
    {
        const std::array ranges{bad};
        Require(Detail::SemanticExtensionAccess::TryBeginWithPresentation(builder, syntax, ranges, {}) == SourceResult::InvalidRange,
                "fallback cannot mask arbitrary or partial source");
        Require(builder.Published() == original && ! builder.HasPendingPreparation(), "invalid fallback keeps the prior coherent publication");
    }
    const std::array ranges{math->source};
    Detail::SemanticExtensionAccess::BeginWithNativeFallbacks(builder, syntax, ranges);
    const auto fallback = RichSemanticDocumentTests::Complete(builder, *syntax);
    Require(fallback->Map().Display() == L"Heading\n$x$ after\n" && fallback->Diagnostics().size() == 1u &&
                original->Map().Display().find(L'\ufffc') != std::wstring::npos,
            "source fallback preserves one exact object while old native publications remain immutable");
    builder.Begin(syntax);
    const auto retry = RichSemanticDocumentTests::Complete(builder, *syntax);
    Require(retry->Diagnostics().empty() && retry->Map().Display() == original->Map().Display(),
            "clearing presentation rejection retries the unchanged syntax");
    std::array typed{Detail::NativeSourceFallback{math->source, Detail::NativeFallbackReason::Capacity}};
    Require(Detail::SemanticExtensionAccess::TryBeginWithTypedPresentation(builder, syntax, typed, {}) == SourceResult::Success,
            "typed capacity fallback admits its exact math owner");
    const auto capacity = RichSemanticDocumentTests::Complete(builder, *syntax);
    Require(capacity->Diagnostics().size() == 1u && capacity->Diagnostics()[0u].kind == SemanticDiagnosticKind::MathCapacity,
            "a checked native capacity cause survives rebuilding without reparsing it as unsupported syntax");
    typed[0u].reason = Detail::NativeFallbackReason::Unsupported;
    Require(Detail::SemanticExtensionAccess::TryBeginWithTypedPresentation(builder, syntax, typed, {}) == SourceResult::Success,
            "the same source owner may publish a different checked cause");
    const auto unsupported = RichSemanticDocumentTests::Complete(builder, *syntax);
    Require(unsupported != capacity && unsupported->Map().Display() == capacity->Map().Display() &&
                unsupported->Diagnostics()[0u].kind == SemanticDiagnosticKind::UnsupportedMath &&
                capacity->Diagnostics()[0u].kind == SemanticDiagnosticKind::MathCapacity,
            "fallback identity includes the cause and held publications retain their original diagnostic");
    typed[0u].reason = static_cast<Detail::NativeFallbackReason>(99u);
    Require(Detail::SemanticExtensionAccess::TryBeginWithTypedPresentation(builder, syntax, typed, {}) == SourceResult::InvalidRange &&
                builder.Published() == unsupported && ! builder.HasPendingPreparation(),
            "invalid typed causes preserve pending and published state atomically");
    for (const auto profile : {MarkdownProfile::CommonMark0312, MarkdownProfile::RichMarkdown})
        for (const std::wstring source : {L"<p>x<sup>word</sup></p>\n", L"x<sub>word</sub>\n"})
        {
            const auto htmlSyntax = RichSemanticDocumentTests::Parse(source, profile);
            builder.Begin(htmlSyntax);
            const auto htmlOriginal = RichSemanticDocumentTests::Complete(builder, *htmlSyntax);
            const auto owner        = std::ranges::find_if(htmlOriginal->Elements(), [](const auto& element) { return element.nativeHtml; });
            Require(owner != htmlOriginal->Elements().end(), "HTML fallback fixture has an admitted native owner");
            const std::array htmlRanges{owner->source};
            Detail::SemanticExtensionAccess::BeginWithNativeFallbacks(builder, htmlSyntax, htmlRanges);
            const auto htmlFallback = RichSemanticDocumentTests::Complete(builder, *htmlSyntax);
            Require(htmlFallback->Syntax()->Source() == source && htmlFallback->Map().Display().find(source) != std::wstring::npos &&
                        htmlFallback->Diagnostics().empty(),
                    "exact HTML leaf falls back without a diagram diagnostic");
            builder.Begin(htmlSyntax);
            const auto htmlRetry = RichSemanticDocumentTests::Complete(builder, *htmlSyntax);
            Require(htmlRetry->Map().Display() == htmlOriginal->Map().Display(), "clearing the target rejection retries native HTML");
        }
    const std::wstring markdownScript = L"a ^script^ b\n\nother text\n";
    const auto scriptSyntax           = RichSemanticDocumentTests::Parse(markdownScript, MarkdownProfile::RichMarkdown);
    builder.Begin(scriptSyntax);
    const auto scriptOriginal = RichSemanticDocumentTests::Complete(builder, *scriptSyntax);
    const auto scriptOwner    = std::ranges::find_if(scriptOriginal->Elements(),
                                                     [&](const auto& element)
    {
        std::wstring buffer(0u, L' ');
        return element.role == SemanticRole::Paragraph && scriptSyntax->Slice(element.source, buffer).find(L"^script^") != std::wstring_view::npos;
    });
    Require(scriptOwner != scriptOriginal->Elements().end(), "Markdown script has an exact owning paragraph");
    const std::array scriptRanges{scriptOwner->source};
    Detail::SemanticExtensionAccess::BeginWithNativeFallbacks(builder, scriptSyntax, scriptRanges);
    const auto scriptFallback = RichSemanticDocumentTests::Complete(builder, *scriptSyntax);
    Require(scriptFallback->Map().Display().find(L"a ^script^ b") != std::wstring_view::npos &&
                scriptFallback->Map().Display().find(L"other text") != std::wstring_view::npos,
            "rejected Markdown script falls back only its exact source leaf");
    builder.Begin(scriptSyntax);
    Require(RichSemanticDocumentTests::Complete(builder, *scriptSyntax)->Map().Display() == scriptOriginal->Map().Display(),
            "Markdown script target replacement retries the original semantic leaf");
    const std::wstring fenceSource = L"```math\n\\frac{1}{2}\n```\n";
    const auto fenceSyntax         = RichSemanticDocumentTests::Parse(fenceSource, MarkdownProfile::RichMarkdown);
    builder.Begin(fenceSyntax);
    const auto fenceOriginal = RichSemanticDocumentTests::Complete(builder, *fenceSyntax);
    const auto formula       = std::ranges::find(fenceOriginal->Elements(), SemanticRole::Math, &SemanticElement::role);
    Require(formula != fenceOriginal->Elements().end(), "math fence owns a source-backed native formula");
    const std::array fenceRanges{formula->source};
    Detail::SemanticExtensionAccess::BeginWithNativeFallbacks(builder, fenceSyntax, fenceRanges);
    const auto fenceFallback = RichSemanticDocumentTests::Complete(builder, *fenceSyntax);
    Require(fenceFallback->Syntax()->Source() == fenceSource && fenceFallback->Map().Display().find(fenceSource) != std::wstring::npos &&
                fenceFallback->Diagnostics().size() == 1u,
            "native math fence failure falls back to the complete exact source");
}
void TestRichSemanticNativeObjectSharedContract()
{
    AttachedHostWindow window;
    RichSemanticTests::Run([&]
    {
        RichSemanticEditorTests::TransientPreviewRetainsChunks(
            window.Host(), [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare native transient preview"); });
        RichSemanticEditorTests::PendingPointerPreservesFocus(window.Host(),
                                                              [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare native pending pointer"); });
        RichSemanticEditorTests::ReusedEditorGeometryMatchesFresh(
            window.Host(), [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare native geometry parity"); });
        RichSemanticEditorTests::OverCapacityPaddedCellTyping(
            window.Host(), [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare native over-capacity table"); });
        RichSemanticEditorTests::ImagePreparationWorkMetric(window.Host(),
                                                            [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare native image work metric"); });
        RichSemanticEditorTests::NativeObjectSourceContract(
            window.Host(), [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare shared native object contract"); });
    });
}
void TestRichSemanticInlineBoundaryErase()
{
    AttachedHostWindow window;
    RichSemanticTests::Run([&]
    {
        RichSemanticEditorTests::InlineBoundaryEraseContract(
            window.Host(), [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare wrapped Markdown inline text"); });
    });
}
#if DXUI_ENABLE_DIAGNOSTICS
void TestRichSemanticNativeTitleTooltips()
{
    AttachedHostWindow window;
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    RichSemanticTests::Run([&]
    {
        RichSemanticEditorTests::SelectionCancellationPublication(
            window.Host(), [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare native selection cancellation"); });
        RichSemanticEditorTests::TitleTooltipContract(window.Host(),
                                                      [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare native title tooltip"); },
                                                      [&](D2D1_POINT_2F point, UINT modifiers)
        {
            const auto scale = static_cast<float>(window.Host().GetDpi()) / 96.f;
            SendMessageW(window.Hwnd(),
                         WM_MOUSEMOVE,
                         modifiers,
                         MAKELPARAM(static_cast<int>(std::lround(point.x * scale)), static_cast<int>(std::lround(point.y * scale))));
            // W3.7: a move that arrived while a frame was in flight is dispatched once that frame retires (the frame credit).
            Require(AwaitFrameCreditForTest(window.Host()), "the move is dispatched by the next frame");
        },
                                                      [&](bool down) { SendMessageW(window.Hwnd(), down ? WM_KEYDOWN : WM_KEYUP, VK_CONTROL, 0); });
    });
}
// W7.9: a pointer over a link resolves through the prepared hover index, an unmoved pointer reuses the host's remembered
// title, and plain-text moves invalidate nothing.
void TestRichHoverIndexNativeGate()
{
    AttachedHostWindow window;
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    auto& host = window.Host();
    RichSemanticTests::Run([&]
    {
        RichHoverIndexTests::HoverGate(host,
                                       "native",
                                       [&] { Require(PrepareNativeContentForTests(host), "prepare the native hover scenario"); },
                                       [&](D2D1_POINT_2F point, UINT modifiers)
        {
            const auto scale  = static_cast<float>(host.GetDpi()) / 96.f;
            const auto before = host.DebugGetInvalidateCount();
            SendMessageW(window.Hwnd(),
                         WM_MOUSEMOVE,
                         modifiers,
                         MAKELPARAM(static_cast<int>(std::lround(point.x * scale)), static_cast<int>(std::lround(point.y * scale))));
            // W3.7: a move that arrived while a frame was in flight is dispatched once that frame retires (the frame credit).
            Require(AwaitFrameCreditForTest(host), "the move is dispatched by the next frame");
            return host.DebugGetInvalidateCount() != before;
        },
                                       [&]
        {
            static_cast<void>(host.DebugAnimationTickForTest(host.GetAnimationTickMs() + 1u));
            return true;
        });
    });
}
// W7.9: a document edit, scroll, zoom, width, theme or re-preparation under an unmoved pointer never leaves the host's
// remembered title stale.
void TestRichHoverIndexNativeStaleness()
{
    AttachedHostWindow window;
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    auto& host = window.Host();
    RichSemanticTests::Run([&]
    {
        RichHoverIndexTests::HoverStaleness(host,
                                            [&] { Require(PrepareNativeContentForTests(host), "prepare the native staleness scenario"); },
                                            [&](D2D1_POINT_2F point, UINT modifiers)
        {
            const auto scale = static_cast<float>(host.GetDpi()) / 96.f;
            SendMessageW(window.Hwnd(),
                         WM_MOUSEMOVE,
                         modifiers,
                         MAKELPARAM(static_cast<int>(std::lround(point.x * scale)), static_cast<int>(std::lround(point.y * scale))));
            // W3.7: a move that arrived while a frame was in flight is dispatched once that frame retires (the frame credit).
            Require(AwaitFrameCreditForTest(host), "the move is dispatched by the next frame");
            return true;
        },
                                            [&] { return host.DebugAnimationTickForTest(host.GetAnimationTickMs() + 1u); });
    });
}
#endif
// W7.9: the prepared hover index resolves every display offset exactly as the full element scans did, over seeded
// documents, and the index alone matches a brute-force answer over random overlapping spans.
void TestRichHoverIndexMatchesFullScan()
{
    RichSemanticTests::Run([]
    {
        RichHoverIndexTests::HoverSpanIndexMatchesBruteForce();
        wil::com_ptr<IDWriteFactory> factory;
        THROW_IF_FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(factory.put())));
        RichHoverIndexTests::HoverIndexMatchesFullScan(factory.get());
    });
}
void TestRichSemanticNativeMathCaretMetrics()
{
    using namespace DxUi;
    using namespace DxUi::RichText;
    AttachedHostWindow window;
    auto root    = std::make_unique<RichTextEditor>(L"Before $\\frac{1}{2}$ after");
    auto* editor = root.get();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    window.Host().SetRoot(std::move(root));
    auto* format  = window.Host().GetTextFormat(FontRole::Body);
    auto* factory = window.Host().GetWriteFactory();
    Require(format && factory, "body format and DirectWrite factory are available");
    wil::com_ptr<IDWriteTextLayout> plain;
    THROW_IF_FAILED(factory->CreateTextLayout(L"Before", 6u, format, 400.f, 400.f, plain.put()));
    DWRITE_LINE_METRICS line{};
    UINT32 lineCount{};
    THROW_IF_FAILED(plain->GetLineMetrics(&line, 1u, &lineCount));
    float x{}, y{};
    DWRITE_HIT_TEST_METRICS text{};
    THROW_IF_FAILED(plain->HitTestTextPosition(3u, FALSE, &x, &y, &text));
    Require(lineCount == 1u && text.height > 0.f && line.baseline > 0.f, "standalone SDK body-line oracle has a baseline and text caret");
    for (const UINT dpi : {96u, 144u, 192u})
    {
        bool handled{};
        static_cast<void>(window.Host().HandleMessage(window.Hwnd(), WM_DPICHANGED, MAKEWPARAM(dpi, dpi), 0, handled));
        Require(handled && PrepareNativeContentForTests(window.Host()), "prepare equation caret at requested DPI");
        const auto adjacent = editor->TryGetTextInputCaretRect(window.Host(), 3u);
        const auto edge     = editor->TryGetTextInputCaretRect(window.Host(), 7u);
        Require(adjacent && edge && std::abs((adjacent->bottom - adjacent->top) - text.height) < .1f &&
                    std::abs((edge->bottom - edge->top) - text.height) < .1f && std::abs(adjacent->top - edge->top) < .1f,
                "formula-edge caret matches adjacent body text and the independent SDK line height at every DPI");
        std::cout << "math caret dpi=" << dpi << " textTop=" << adjacent->top << " edgeTop=" << edge->top << " height=" << text.height
                  << " standaloneBaseline=" << line.baseline << '\n';
    }
    const std::wstring isolated = L"$\\frac{1}{2}$";
    editor->SetText(isolated);
    Require(PrepareNativeContentForTests(window.Host()), "prepare isolated formula caret");
    const auto isolatedStart = editor->TryGetTextInputCaretRect(window.Host(), 0u);
    const auto isolatedEnd   = editor->TryGetTextInputCaretRect(window.Host(), isolated.size());
    Require(isolatedStart && isolatedEnd && std::isfinite(isolatedStart->top) && std::isfinite(isolatedEnd->top) &&
                std::abs((isolatedStart->bottom - isolatedStart->top) - text.height) < .1f &&
                std::abs((isolatedEnd->bottom - isolatedEnd->top) - text.height) < .1f && std::abs(isolatedStart->top - isolatedEnd->top) < .1f,
            "an isolated formula without a neighboring text glyph retains usable caret geometry");
    std::cout << "isolated math caret start=" << isolatedStart->top << "," << isolatedStart->bottom << " end=" << isolatedEnd->top << "," << isolatedEnd->bottom
              << '\n';
    auto styled                   = editor->GetAppearance();
    styled.codeFontSizeDip        = 32.f;
    styled.headingFontSizeDip[0u] = 48.f;
    editor->SetAppearance(styled);
    for (const bool code : {false, true})
    {
        const std::wstring value = code ? L"<code>$x$</code>" : L"# $x$";
        editor->SetText(value);
        Require(PrepareNativeContentForTests(window.Host()), "prepare isolated styled equation caret");
        auto* textFormat = window.Host().GetTextFormat(code ? FontRole::Monospace : FontRole::Body);
        wil::com_ptr<IDWriteTextLayout> styledOracle;
        THROW_IF_FAILED(factory->CreateTextLayout(L"x", 1u, textFormat, 400.f, 400.f, styledOracle.put()));
        THROW_IF_FAILED(styledOracle->SetFontSize(code ? 32.f : 48.f, {0u, 1u}));
        if (! code)
            THROW_IF_FAILED(styledOracle->SetFontWeight(DWRITE_FONT_WEIGHT_SEMI_BOLD, {0u, 1u}));
        DWRITE_HIT_TEST_METRICS hit{};
        THROW_IF_FAILED(styledOracle->HitTestTextPosition(0u, FALSE, &x, &y, &hit));
        const auto sourceCaret = editor->TryGetTextInputCaretRect(window.Host(), value.find(L'$'));
        Require(sourceCaret && std::abs((sourceCaret->bottom - sourceCaret->top) - hit.height) < .1f,
                "isolated formula caret uses the enclosing code or heading font metrics");
    }
    editor->SetAppearance(RichTextEditorAppearance{});
    auto appearance                = editor->GetAppearance();
    appearance.maximumTextWidthDip = 80.f;
    editor->SetAppearance(appearance);
    const std::wstring wrapped = L"prefix words before $\\frac{1}{2}$ followed by more words";
    editor->SetText(wrapped);
    Require(PrepareNativeContentForTests(window.Host()), "prepare wrapped formula caret");
    const auto mathStart    = wrapped.find(L'$');
    const auto mathEnd      = wrapped.find(L'$', mathStart + 1u) + 1u;
    const auto wrappedStart = editor->TryGetTextInputCaretRect(window.Host(), mathStart);
    const auto wrappedEnd   = editor->TryGetTextInputCaretRect(window.Host(), mathEnd);
    const auto after        = editor->TryGetTextInputCaretRect(window.Host(), mathEnd + 1u);
    Require(wrappedStart && wrappedEnd && after && wrappedStart->bottom > wrappedStart->top && wrappedEnd->bottom > wrappedEnd->top &&
                after->bottom > after->top && editor->GetText() == wrapped,
            "wrapped formula edges and following text retain valid source caret geometry");
    std::cout << "wrapped math caret start=" << wrappedStart->top << "," << wrappedStart->bottom << " end=" << wrappedEnd->top << "," << wrappedEnd->bottom
              << " following=" << after->top << "," << after->bottom << '\n';
}
void TestRichSemanticMixedMathGeometry()
{
    using namespace DxUi::RichText;
    using namespace DxUi::RichText::Detail;
    constexpr std::wstring_view fraction  = LR"($\frac{1}{2}$)";
    constexpr std::wstring_view sum       = LR"($\displaystyle\sum_{j=1}^{n} j$)";
    constexpr std::wstring_view matrix    = L"$$\r\n"
                                            LR"(\begin{matrix}111&222\\333&444\\555&666\end{matrix})"
                                            L"\r\n$$\r\n";
    constexpr std::wstring_view rejection = LR"($\unknowncommand{x}$)";
    const std::wstring source = L"Before " + std::wstring(fraction) + L" and " + std::wstring(sum) + L" [link](#result).\r\n\r\n" + std::wstring(matrix) +
                                L"\r\nRejected " + std::wstring(rejection) + L" stays exact.\r\n\r\n# Result\r\n";
    const auto document       = RichSemanticDocumentTests::Build(source, MarkdownProfile::RichMarkdown);
    const auto elements       = document->Elements();
    const auto display        = document->Map().Display();
    const auto rangeOf        = [&](std::wstring_view text)
    {
        const auto first = source.find(text);
        return MarkdownRange{first, first + text.size()};
    };
    const auto mathIndex = [&](std::wstring_view text)
    {
        const auto index =
            std::ranges::find_if(elements, [&](const auto& element) { return element.role == SemanticRole::Math && element.source == rangeOf(text); });
        Require(index != elements.end() && index->display.last == index->display.first + 1u && display[index->display.first] == L'\ufffc',
                "each exact formula envelope maps to one atomic native object");
        return static_cast<std::size_t>(index - elements.begin());
    };
    const auto fractionIndex = mathIndex(fraction), sumIndex = mathIndex(sum), matrixIndex = mathIndex(matrix);
    const auto link = std::ranges::find(elements, SemanticRole::Link, &SemanticElement::role);
    Require(link != elements.end() && link->destination == L"#result", "neighboring link retains its destination");
    const auto issues = document->Diagnostics();
    Require(issues.size() == 1u && issues.front().kind == SemanticDiagnosticKind::UnsupportedMath && issues.front().source == rangeOf(rejection) &&
                display.find(rejection) != std::wstring_view::npos && document->Syntax()->Source() == source,
            "the refused formula stays exact and owns the only diagnostic");

    const auto imaging       = CreateWicFactoryForTest();
    const auto drawing       = PreparedFlowchartTests::DrawingFactory();
    const auto write         = RichSemanticGeometryTests::Factory();
    constexpr float bodySize = 18.0f;
    wil::com_ptr<IDWriteTextFormat> textFormat;
    THROW_IF_FAILED(write->CreateTextFormat(
        L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, bodySize, L"en-us", textFormat.put()));
    wil::com_ptr<IDWriteTextLayout> plain;
    THROW_IF_FAILED(write->CreateTextLayout(L"Before", 6u, textFormat.get(), 280.f, 100.f, plain.put()));
    float plainX{}, plainY{};
    DWRITE_HIT_TEST_METRICS plainMetrics{};
    THROW_IF_FAILED(plain->HitTestTextPosition(2u, FALSE, &plainX, &plainY, &plainMetrics));
    Require(plainMetrics.height > 0.f, "the independent DirectWrite text layout supplies a nonzero body caret height");

    PreparedSemanticGeometry geometry;
    for (const auto& [widthDip, dpi] : {std::pair{280.f, 144.f}, std::pair{520.f, 96.f}})
    {
        LayoutOptions options;
        options.widthDip    = widthDip;
        options.fontSizeDip = bodySize;
        options.dpi         = dpi;
        const float scale   = dpi / 96.0f;
        const auto width    = static_cast<UINT>(std::ceil(widthDip * scale));
        const auto height   = static_cast<UINT>(std::ceil(420.f * scale));
        const UINT stride   = width * 4u;
        wil::com_ptr<IWICBitmap> bitmap;
        THROW_IF_FAILED(imaging->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bitmap.put()));
        wil::com_ptr<ID2D1RenderTarget> target;
        const auto properties = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), dpi, dpi);
        THROW_IF_FAILED(drawing->CreateWicBitmapRenderTarget(bitmap.get(), properties, target.put()));
        Require(geometry.Begin(write.get(), document, options, drawing.get(), {}, {}, target.get()) != LayoutPreparationStatus::Failed,
                "mixed native math admits the owned raster target");
        RichSemanticGeometryTests::Complete(geometry);
        Require(geometry.RejectedNativeObjects().empty() && geometry.HasNativeObjects(), "admitted equations keep their native geometry after layout");
        Require(geometry.Height() <= 420.f, "all mixed fixture lines fit the owned raster");
        const auto bounds = [&](std::size_t index)
        {
            const auto frame = geometry.ElementBounds(index);
            Require(frame && frame->left >= -.125f && frame->right <= widthDip + .125f && frame->right > frame->left && frame->top >= 0.f &&
                        frame->bottom > frame->top && frame->bottom <= geometry.Height(),
                    "native formula bounds are nonempty and fit the prepared document");
            return *frame;
        };
        const auto inlineFraction = bounds(fractionIndex), inlineSum = bounds(sumIndex), displayMatrix = bounds(matrixIndex);
        constexpr float caretTolerance = .125f;
        const auto before              = geometry.SourceCaret(2u);
        for (const auto offset : {rangeOf(fraction).first, rangeOf(fraction).last, rangeOf(sum).first, rangeOf(sum).last, link->source.first + 2u})
        {
            const auto caret = geometry.SourceCaret(offset);
            Require(std::abs(caret.y - before.y) <= caretTolerance && std::abs(caret.height - plainMetrics.height) <= caretTolerance,
                    "both inline objects and the adjacent link share the text caret baseline and independent body metrics");
        }
        const auto rejectedText = geometry.SourceCaret(source.find(L"Rejected") + 2u);
        Require(inlineFraction.right <= inlineSum.left && inlineSum.bottom <= displayMatrix.top && displayMatrix.bottom <= rejectedText.y,
                "inline formulas, the display matrix, and the following literal paragraph have separate extents");

        target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        wil::com_ptr<ID2D1SolidColorBrush> ink;
        THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Black), ink.put()));
        target->BeginDraw();
        target->Clear(D2D1::ColorF(D2D1::ColorF::White));
        geometry.Draw(target.get(), ink.get(), ink.get(), {0.f, 0.f}, 0.f, geometry.Height());
        THROW_IF_FAILED(target->EndDraw());
        std::vector<BYTE> pixels(static_cast<std::size_t>(stride) * height);
        THROW_IF_FAILED(bitmap->CopyPixels(nullptr, stride, static_cast<UINT>(pixels.size()), pixels.data()));
        const auto top    = static_cast<UINT>(std::floor(displayMatrix.top * scale));
        const auto bottom = static_cast<UINT>(std::ceil(displayMatrix.bottom * scale));
        const auto left   = static_cast<UINT>(std::max(0.f, std::floor(displayMatrix.left * scale)));
        const auto right  = std::min(width, static_cast<UINT>(std::ceil(displayMatrix.right * scale)));
        unsigned inkBands{};
        bool previousInk{};
        for (UINT y = top; y < bottom; ++y)
        {
            bool rowInk{};
            for (UINT x = left; x < right; ++x)
                rowInk = rowInk || pixels[static_cast<std::size_t>(y) * stride + x * 4u] < 128u;
            inkBands += rowInk && ! previousInk;
            previousInk = rowInk;
        }
        std::cout << "mixed math width=" << widthDip << " dpi=" << dpi << " matrix ink bands=" << inkBands << " text caret height=" << before.height << '\n';
        Require(inkBands == 3u, "three authored matrix rows paint inside the formula bounds with visible clearance between rows");
    }
}
void TestRichSemanticNativeMathAndBroaderDiagrams()
{
    AttachedHostWindow window;
    RichSemanticTests::Run([&]
    {
        RichSemanticEditorTests::MathAndBroaderDiagrams(
            window.Host(), [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare in-document native math and diagrams"); });
        RichSemanticEditorTests::InlineMathSourceEditing(window.Host(),
                                                         [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare inline math source session"); });
        for (const UINT dpi : {96u, 144u, 192u})
        {
            bool handled{};
            static_cast<void>(window.Host().HandleMessage(window.Hwnd(), WM_DPICHANGED, MAKEWPARAM(dpi, dpi), 0, handled));
            Require(handled && window.Host().GetDpi() == static_cast<float>(dpi), "owned native fixture adopts the requested DPI without activation");
            // Element bounds are viewport-clipped. Keep every styled line visible
            // at each DPI so the height oracle measures complete objects.
            const auto width = static_cast<int>(640u * dpi / 96u), height = static_cast<int>(480u * dpi / 96u);
            window.AllowOuterSizeBeyondDesktop({width, height});
            Require(SetWindowPos(window.Hwnd(), nullptr, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE,
                    "size the styled math viewport in DIPs without activation");
            RichSemanticEditorTests::MathRunFontSize(window.Host(),
                                                     [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare styled math at the requested DPI"); });
        }
    });
}
void TestRichSemanticGeometryParagraphsTablesAndSourceRanges()
{
    RichSemanticTests::Run(RichSemanticGeometryTests::ParagraphsTablesAndSourceRanges);
}
void TestRichSemanticGeometryMarkdownSubtlePresentation()
{
    RichSemanticTests::Run(RichSemanticGeometryTests::MarkdownSubtlePresentation);
    RichSemanticTests::Run(RichSemanticGeometryTests::PaddedCodePresentation);
}
void TestRichSemanticQuoteInsets()
{
    using namespace DxUi::RichText;
    using namespace DxUi::RichText::Detail;
    const auto nativeWrite = RichSemanticGeometryTests::Factory();
    const auto write       = Microsoft::WRL::Make<NativeTextTests::CountingWriteFactory>(nativeWrite.get());
    if (! write)
        throw std::bad_alloc();
    const std::wstring source = L"> A useful notebook keeps the observation beside its explanation.\n>\n"
                                L"> Keep one thought per paragraph, and leave room for the next question.\n\n"
                                L"> [!NOTE]\n> Callout body\n\n> - List body\n>   - Child body\n\n"
                                L"> Outer body\n>\n> > Nested body\n\n"
                                L"> | Field | Value |\n> | --- | --- |\n> | Name | Lantern |\n";
    const auto document       = RichSemanticDocumentTests::Build(source);
    for (const auto style : {MarkdownPresentationStyle::Default, MarkdownPresentationStyle::Subtle})
        for (const bool rtl : {false, true})
        {
            LayoutOptions options;
            options.widthDip             = 420.0f;
            options.fontSizeDip          = 16.0f;
            options.markdownPresentation = style;
            options.readingDirection     = rtl ? DWRITE_READING_DIRECTION_RIGHT_TO_LEFT : DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
            PreparedSemanticGeometry geometry;
            geometry.Begin(write.Get(), document, options);
            RichSemanticGeometryTests::Complete(geometry);
            std::size_t containers{};
            for (std::size_t index = 0u; index < document->Elements().size(); ++index)
            {
                const auto& element = document->Elements()[index];
                if (element.role != SemanticRole::Quote && element.role != SemanticRole::Callout)
                    continue;
                ++containers;
                const auto frame = geometry.ElementBounds(index);
                Require(frame.has_value(), "quote has a prepared shaded frame");
                for (std::size_t child = index + 1u; child < document->Elements().size(); ++child)
                    if (document->Elements()[child].parent == index)
                        if (const auto bounds = geometry.ElementBounds(child))
                            Require(bounds->left >= frame->left + 5.9f && bounds->right <= frame->right - 5.9f,
                                    "quote and callout frames leave six DIP around paragraphs, lists, tables and nested containers");
            }
            Require(containers >= 5u, "fixture exercises ordinary, callout, list, nested and table containers");
            for (const auto word : {L"A useful", L"Keep one", L"Callout body", L"List body", L"Child body", L"Outer body", L"Nested body", L"Lantern"})
            {
                const auto first = source.find(word);
                const auto caret = geometry.SourceCaret(first);
                Require(geometry.HitTestSource(caret.x, caret.y + caret.height * .5f).position == first,
                        "quote insets preserve source ACP hit testing at actual glyph origins");
            }
            const auto layouts = write->layouts;
            geometry.Begin(write.Get(), document, options);
            Require(geometry.Ready() && write->layouts == layouts, "unchanged quote geometry reuses prepared native layouts");
            options.widthDip = 20.0f;
            geometry.Begin(write.Get(), document, options);
            RichSemanticGeometryTests::Complete(geometry);
            const auto narrow = geometry.SourceCaret(source.find(L"A useful"));
            Require(geometry.Height() > 0.0f && std::isfinite(narrow.x) && std::isfinite(narrow.y) && narrow.height > 0.0f &&
                        geometry.Document().Syntax()->Source() == source,
                    "narrow quote padding retains finite positive text geometry and exact source");
        }
}
void TestRichPaperWideQuoteInsets()
{
    using namespace DxUi::RichText;
    using namespace DxUi::RichText::Detail;
    const auto write          = RichSemanticGeometryTests::Factory();
    const std::wstring source = L"> A useful notebook keeps the observation beside its explanation.\n\n> Outer body\n>\n> > Nested body\n\n"
                                L"> | Field | Value |\n> | --- | --- |\n> | Name | Lantern |\n\n";
    const auto body           = source.size();
    const auto document       = RichSemanticDocumentTests::Build(source + L"> A quote of the column that wraps over some lines.\n");
    for (const auto style : {MarkdownPresentationStyle::Default, MarkdownPresentationStyle::Subtle})
        for (const bool rtl : {false, true})
        {
            LayoutOptions options;
            options.fontSizeDip          = 16.f;
            options.markdownPresentation = style;
            options.readingDirection     = rtl ? DWRITE_READING_DIRECTION_RIGHT_TO_LEFT : DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
            options.paper                = PaperLayout{.widthDip     = 500.f,
                                                       .heightDip    = 2000.f,
                                                       .leftDip      = 20.f,
                                                       .topDip       = 20.f,
                                                       .rightDip     = 20.f,
                                                       .bottomDip    = 20.f,
                                                       .columnGapDip = 20.f,
                                                       .columns      = 2u,
                                                       .wideUntil    = body};
            options.widthDip             = options.paper->WidthFor(false);
            PreparedSemanticGeometry geometry;
            geometry.Begin(write.get(), document, options);
            RichSemanticGeometryTests::Complete(geometry);
            std::size_t children{};
            const auto elements = document->Elements();
            for (std::size_t child = 0u; child < elements.size(); ++child)
            {
                const auto parent = elements[child].parent;
                if (parent == MarkdownNoNode || elements[parent].role != SemanticRole::Quote)
                    continue;
                const auto frame  = geometry.ElementBounds(parent);
                const auto bounds = geometry.ElementBounds(child);
                Require(frame && bounds, "a quote of the paper and its content have prepared frames");
                ++children;
                Require(bounds->left >= frame->left + 5.9f && bounds->right <= frame->right - 5.9f,
                        "a quote leaves six DIP on both sides of its content at the full width and in a column");
            }
            Require(children >= 5u, "fixture exercises full-width, nested, table and column quotes");
        }
}
void TestRichSemanticInsetsAndCompletedTasks()
{
    using namespace DxUi::RichText;
    using namespace DxUi::RichText::Detail;
    const auto imaging     = CreateWicFactoryForTest();
    const auto drawing     = PreparedFlowchartTests::DrawingFactory();
    const auto nativeWrite = RichSemanticGeometryTests::Factory();
    const auto write       = Microsoft::WRL::Make<NativeTextTests::CountingWriteFactory>(nativeWrite.get());
    if (! write)
        throw std::bad_alloc();
    const std::wstring source = L"| Field | Value |\n| --- | --- |\n| `title` | Lantern |\n| `draft` | true |\n| `session.samples` | 12 |\n\n"
                                L"- [ ] Open **work**\n- [x] Completed **work**\n  - [ ] Nested work\n\n"
                                L"1. [x] Ordered `code` and 😀\n\nOutside `x` and `😀` neighbors.\n";
    const auto document       = RichSemanticDocumentTests::Build(source);
    for (const bool rtl : {false, true})
    {
        LayoutOptions options;
        options.widthDip    = 420.0f;
        options.fontSizeDip = options.codeFontSizeDip = 18.0f;
        options.markdownPresentation                  = MarkdownPresentationStyle::Subtle;
        options.readingDirection                      = rtl ? DWRITE_READING_DIRECTION_RIGHT_TO_LEFT : DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
        PreparedSemanticGeometry ordinary, completed;
        const auto firstLayouts = write->layouts;
        ordinary.Begin(write.Get(), document, options);
        RichSemanticGeometryTests::Complete(ordinary);
        const auto ordinaryLayouts   = write->layouts - firstLayouts;
        options.strikeCompletedTasks = true;
        completed.Begin(write.Get(), document, options);
        RichSemanticGeometryTests::Complete(completed);
        Require(std::abs(ordinary.Height() - completed.Height()) < .01f && ordinary.Document().Syntax()->Source() == source &&
                    completed.Document().Syntax()->Source() == source,
                "completion presentation keeps source and native line geometry exact");
        Require(write->layouts - firstLayouts == ordinaryLayouts * 2u, "completion styling adds no extra SDK layouts");
        const auto range = [&](std::wstring_view text)
        {
            const auto first      = source.find(text);
            const auto rectangles = ordinary.SourceRange({first, first + text.size()});
            Require(rectangles.size() == 1u, "inset/task oracle owns one actual glyph rectangle");
            return rectangles.front();
        };
        for (const auto word : {L"title", L"draft", L"session.samples"})
        {
            const auto cell = std::ranges::find_if(document->Elements(),
                                                   [&](const auto& element)
            {
                std::wstring buffer(0u, L' ');
                return element.role == SemanticRole::Cell && document->Syntax()->Slice(element.source, buffer).find(word) != std::wstring_view::npos;
            });
            Require(cell != document->Elements().end(), "code word belongs to a source-backed table cell");
            const auto frame = ordinary.ElementBounds(static_cast<std::size_t>(cell - document->Elements().begin())).value();
            const auto text  = range(word);
            Require(text.left >= frame.left + 9.9f && text.right <= frame.right - 9.9f, "table text clears both cell borders in either reading direction");
            wil::com_ptr<IDWriteTextFormat> format;
            THROW_IF_FAILED(write->CreateTextFormat(
                L"Consolas", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 18.0f, L"en-us", format.put()));
            wil::com_ptr<IDWriteTextLayout> plain;
            THROW_IF_FAILED(write->CreateTextLayout(word, static_cast<UINT32>(std::wstring_view(word).size()), format.get(), 1000.0f, 1000.0f, plain.put()));
            DWRITE_TEXT_METRICS metrics{};
            THROW_IF_FAILED(plain->GetMetrics(&metrics));
            Require(text.right - text.left >= metrics.widthIncludingTrailingWhitespace + 5.9f,
                    "inline-code native metrics reserve three DIP on both sides of the independently shaped word");
        }
        constexpr UINT width = 440u, height = 520u, stride = width * 4u;
        for (unsigned theme = 0u; theme < 3u; ++theme)
        {
            const bool dark = theme != 0u;
            wil::com_ptr<IWICBitmap> bitmap;
            THROW_IF_FAILED(imaging->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bitmap.put()));
            wil::com_ptr<ID2D1RenderTarget> target;
            THROW_IF_FAILED(drawing->CreateWicBitmapRenderTarget(
                bitmap.get(),
                D2D1::RenderTargetProperties(
                    D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f),
                target.put()));
            target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
            wil::com_ptr<ID2D1SolidColorBrush> text, accent, chip;
            THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(dark ? D2D1::ColorF::White : D2D1::ColorF::Black), text.put()));
            THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(.85f, .15f, .25f), accent.put()));
            THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(dark ? .2f : .9f, dark ? .2f : .9f, dark ? .2f : .9f), chip.put()));
            const auto raster = [&](const PreparedSemanticGeometry& geometry)
            {
                target->BeginDraw();
                target->Clear(D2D1::ColorF(dark ? D2D1::ColorF::Black : D2D1::ColorF::White));
                geometry.Draw(target.get(),
                              text.get(),
                              text.get(),
                              {0.0f, 0.0f},
                              0.0f,
                              static_cast<float>(height),
                              nullptr,
                              1.0f,
                              nullptr,
                              chip.get(),
                              nullptr,
                              theme == 2u ? text.get() : accent.get());
                THROW_IF_FAILED(target->EndDraw());
                std::vector<BYTE> pixels(stride * height);
                THROW_IF_FAILED(bitmap->CopyPixels(nullptr, stride, static_cast<UINT>(pixels.size()), pixels.data()));
                return pixels;
            };
            const auto before = raster(ordinary), after = raster(completed);
            const auto differences = [&](D2D1_RECT_F region)
            {
                std::size_t count{};
                for (UINT y = 0u; y < height; ++y)
                    for (UINT x = 0u; x < width; ++x)
                        if (static_cast<float>(x) >= region.left && static_cast<float>(x) < region.right && static_cast<float>(y) >= region.top &&
                            static_cast<float>(y) < region.bottom)
                            count += before[y * stride + x * 4u] != after[y * stride + x * 4u];
                return count;
            };
            Require(differences(range(L"Completed")) > 0u && differences(range(L"Ordered")) > 0u && differences(range(L"Open")) == 0u &&
                        differences(range(L"Nested")) == 0u,
                    "real strike-through pixels affect checked bodies, including ordered tasks, while unchecked and nested tasks stay exact");
            for (const auto& element : document->Elements())
                if (element.role == SemanticRole::Task)
                {
                    const auto rectangles = ordinary.SourceRange(element.taskMarker);
                    Require(rectangles.size() == 1u && differences(rectangles.front()) == 0u,
                            "completed-task strike-through never changes checkbox metrics or pixels");
                    std::size_t colored{};
                    for (UINT y = 0u; y < height; ++y)
                        for (UINT x = 0u; x < width; ++x)
                            if (static_cast<float>(x) >= rectangles.front().left && static_cast<float>(x) < rectangles.front().right &&
                                static_cast<float>(y) >= rectangles.front().top && static_cast<float>(y) < rectangles.front().bottom)
                            {
                                const auto offset = y * stride + x * 4u;
                                colored += before[offset + 2u] > before[offset + 1u] + 40u;
                            }
                    Require(theme == 2u ? colored == 0u : colored > 0u, "both task states use accent ink and preserve explicit high-contrast foreground");
                }
            const auto generation  = ordinary.Generation();
            const auto warmLayouts = write->layouts;
            Require(before == raster(ordinary) && ordinary.Generation() == generation && ! ordinary.Pending() && write->layouts == warmLayouts,
                    "warm task/code drawing is deterministic and does no preparation");
        }
    }
}
void TestRichSemanticCodeChromeUsesReadableTextInk()
{
    using namespace DxUi::RichText;
    using namespace DxUi::RichText::Detail;
    const auto imaging        = CreateWicFactoryForTest();
    const auto drawing        = PreparedFlowchartTests::DrawingFactory();
    const auto write          = RichSemanticGeometryTests::Factory();
    const std::wstring source = L"```cpp\nint value = 1;\n```\n";
    const auto document       = RichSemanticDocumentTests::Build(source);
    const auto code           = std::ranges::find(document->Elements(), SemanticRole::Code, &SemanticElement::role);
    Require(code != document->Elements().end(), "code chrome regression has one real fenced code element");
    PreparedSemanticGeometry geometry;
    LayoutOptions options;
    options.widthDip             = 220.0f;
    options.markdownPresentation = MarkdownPresentationStyle::Subtle;
    geometry.Begin(write.get(), document, options);
    RichSemanticGeometryTests::Complete(geometry);
    const auto frame     = geometry.ElementBounds(static_cast<std::size_t>(code - document->Elements().begin())).value();
    const auto caret     = geometry.SourceCaret(source.find(L"int"));
    constexpr UINT width = 240u, height = 128u, stride = width * 4u;
    for (const bool dark : {false, true})
    {
        wil::com_ptr<IWICBitmap> bitmap;
        THROW_IF_FAILED(imaging->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bitmap.put()));
        wil::com_ptr<ID2D1RenderTarget> target;
        const auto properties = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
        THROW_IF_FAILED(drawing->CreateWicBitmapRenderTarget(bitmap.get(), properties, target.put()));
        target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        wil::com_ptr<ID2D1SolidColorBrush> text, border;
        THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(dark ? D2D1::ColorF::White : D2D1::ColorF::Black), text.put()));
        const float muted = dark ? .25f : .75f;
        THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(muted, muted, muted), border.put()));
        target->BeginDraw();
        target->Clear(D2D1::ColorF(dark ? D2D1::ColorF::Black : D2D1::ColorF::White));
        geometry.Draw(target.get(), text.get(), border.get(), {0.0f, 0.0f}, 0.0f, static_cast<float>(height));
        THROW_IF_FAILED(target->EndDraw());
        std::vector<BYTE> pixels(stride * height);
        THROW_IF_FAILED(bitmap->CopyPixels(nullptr, stride, static_cast<UINT>(pixels.size()), pixels.data()));
        const auto readablePixels = [&](D2D1_RECT_F region)
        {
            std::size_t count{};
            for (UINT y = 0u; y < height; ++y)
                for (UINT x = 0u; x < width; ++x)
                    if (static_cast<float>(x) >= region.left && static_cast<float>(x) < region.right && static_cast<float>(y) >= region.top &&
                        static_cast<float>(y) < region.bottom)
                    {
                        const auto ink = pixels[y * stride + x * 4u];
                        count += dark ? ink > 128u : ink < 128u;
                    }
            return count;
        };
        Require(readablePixels({frame.left + 2.0f, frame.top + 2.0f, frame.right - 2.0f, caret.y - 1.0f}) > 0u,
                "language badge uses foreground ink independently of the faint decorative border");
        Require(readablePixels({frame.left + 2.0f, caret.y, caret.x - 2.0f, frame.bottom - 2.0f}) > 0u,
                "physical line numbers use readable foreground ink in both light and dark presentation");
    }
}
void TestRichSemanticDocumentHeadingMarginsAndIndentation()
{
    RichSemanticTests::Run(RichSemanticGeometryTests::DocumentHeadingMarginsAndIndentation);
}
void TestNativeDiagramLabelBrushRetirement()
{
    using namespace DxUi;
    using namespace DxUi::RichText;
    AttachedHostWindow window;
    auto& host                = window.Host();
    const std::wstring source = L"```mermaid\nstateDiagram-v2\ndirection LR\nDraft --> Reviewed: Review\n```\n";
    auto root                 = std::make_unique<RichTextEditor>(source);
    auto* editor              = root.get();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    auto appearance                      = editor->GetAppearance();
    appearance.blendWithWindowBackground = true;
    appearance.markdownPresentation      = MarkdownPresentationStyle::Default;
    editor->SetAppearance(appearance);
    host.SetRoot(std::move(root));
    Require(PrepareNativeContentForTests(host), "prepare real diagram editor before brush retirement");
    const auto semantic = editor->GetAcknowledgedSemanticDocument(host);
    Require(semantic && RichText::Detail::SemanticExtensionAccess::Diagrams(*semantic).size() == 1u && ! host.GetTheme().highContrast,
            "retirement fixture admits one native diagram with its ordinary label surface");
    const auto style = ResolveTextFieldVisualStyle(host.GetTheme(), editor->IsEnabled(), editor->IsHovered(), editor->HasFocus(), false);
    auto surface     = host.GetTheme().windowBackground;
    surface.a        = 1.f;
    const auto color = RichText::Detail::ResolveDiagramLabelBackground(style.text, surface);
    wil::com_ptr<ID2D1SolidColorBrush> retired = host.GetSolidBrush(color);
    Require(retired != nullptr, "retain the old target brush independently of its host cache");
    const auto generation = host.GetResourceGeneration();
    for (std::size_t index = 0u; index <= ControlHost::kSolidBrushCacheLimit; ++index)
        Require(host.GetSolidBrush(D2D1::ColorF(static_cast<float>(index % 256u) / 255.f, static_cast<float>(index / 256u) / 255.f, .25f)) != nullptr,
                "overfill the bounded brush cache before the next preparation boundary");
    // Brushes are evicted by last use (W2.8): the editor stops drawing for three frames, so its label brush, unused by the
    // last two, leaves the over-bound map at the third.
    editor->SetVisible(false);
    for (int frame = 0; frame < 3; ++frame)
    {
        WindowHostBitmapCapture hidden;
        Require(host.DebugCaptureBitmap(hidden, true), "render a frame without the editor");
    }
    editor->SetVisible(true);
    editor->SetText(source + L"\n");
    retired->SetColor(D2D1::ColorF(D2D1::ColorF::Magenta));
    Require(PrepareNativeContentForTests(host), "replacement source completes after retiring its prior diagram layout");
    WindowHostBitmapCapture capture;
    Require(host.DebugCaptureBitmap(capture, true) && ! capture.bgraPixels.empty(), "capture the owned hidden editor after cache eviction");
    Require(host.GetResourceGeneration() == generation && host.GetSolidBrush(color) != retired.get(),
            "cache eviction replaces the poisoned brush without a device-generation change");
    std::size_t poisonPixels{};
    for (std::size_t index = 0u; index + 3u < capture.bgraPixels.size(); index += 4u)
        poisonPixels += capture.bgraPixels[index] > 240u && capture.bgraPixels[index + 1u] < 16u && capture.bgraPixels[index + 2u] > 240u;
    Require(poisonPixels == 0u, "retired diagram brushes cannot paint a later source revision after host-cache eviction");
    // The claim is about this host: another application may change the desktop foreground while the test runs.
    Require(editor->GetText() == source + L"\n" && GetForegroundWindow() != window.Hwnd(),
            "brush retirement preserves the latest source and never takes the foreground");
}
void TestNativeDiagramOmitsCodeBackdrop()
{
    using namespace DxUi::RichText;
    const auto imaging   = CreateWicFactoryForTest();
    const auto drawing   = PreparedFlowchartTests::DrawingFactory();
    const auto writing   = PreparedFlowchartTests::WriteFactory();
    constexpr UINT width = 400u, height = 240u, stride = width * 4u;
    wil::com_ptr<IWICBitmap> bitmap;
    THROW_IF_FAILED(imaging->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bitmap.put()));
    wil::com_ptr<ID2D1RenderTarget> target;
    THROW_IF_FAILED(drawing->CreateWicBitmapRenderTarget(
        bitmap.get(),
        D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.f, 96.f),
        target.put()));
    wil::com_ptr<ID2D1SolidColorBrush> ink, surface, chip;
    THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Black), ink.put()));
    THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), surface.put()));
    THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Magenta), chip.put()));
    const auto raster = [&](std::wstring_view source, bool diagram)
    {
        const auto document = RichSemanticDocumentTests::Build(source, MarkdownProfile::RichMarkdown);
        Require(Detail::SemanticExtensionAccess::Diagrams(*document).size() == (diagram ? 1u : 0u), "admit the expected native graph fixture");
        Detail::PreparedSemanticGeometry geometry;
        LayoutOptions options;
        options.widthDip             = static_cast<float>(width);
        options.markdownPresentation = MarkdownPresentationStyle::Subtle;
        geometry.Begin(writing.get(), document, options, drawing.get(), {1u, 1u});
        RichSemanticGeometryTests::Complete(geometry);
        target->BeginDraw();
        target->Clear(D2D1::ColorF(D2D1::ColorF::White));
        geometry.Draw(target.get(), ink.get(), ink.get(), {}, 0.f, static_cast<float>(height), surface.get(), 1.f, nullptr, chip.get());
        THROW_IF_FAILED(target->EndDraw());
        std::vector<BYTE> pixels(stride * height);
        THROW_IF_FAILED(bitmap->CopyPixels(nullptr, stride, static_cast<UINT>(pixels.size()), pixels.data()));
        unsigned inkPixels{};
        unsigned chipPixels{};
        for (std::size_t offset = 0u; offset < pixels.size(); offset += 4u)
        {
            inkPixels += pixels[offset] < 64u && pixels[offset + 1u] < 64u && pixels[offset + 2u] < 64u;
            chipPixels += pixels[offset] > 240u && pixels[offset + 1u] < 16u && pixels[offset + 2u] > 240u;
        }
        Require(inkPixels > 0u, "the fixture paints visible ink on the supplied surface");
        return chipPixels;
    };
    Require(raster(L"`dispatch`\n", false) > 0u, "ordinary inline code paints the supplied chip brush");
    Require(raster(L"```mermaid\nflowchart LR\nA[Write] --> B[Review]\n```\n", true) == 0u,
            "a native graph paints no pixels with the inline-code backdrop brush");
}
bool RoutesShareTrack(const DxUi::RichText::Detail::FlowchartPlacedEdge& first,
                      const DxUi::RichText::Detail::FlowchartPlacedEdge& second,
                      bool checkGap = false)
{
    using namespace DxUi::RichText::Detail;
    const auto crowded = [checkGap](double distance, double a, double b, double c, double d)
    {
        const auto length = std::min(std::max(a, b), std::max(c, d)) - std::max(std::min(a, b), std::min(c, d));
        return (FlowchartLayoutTests::Near(distance, 0.0) && length > 0.0) || (checkGap && std::abs(distance) < 7.99 && length > 16.0);
    };
    const auto samePoint = [](FlowchartPoint first, FlowchartPoint last)
    { return FlowchartLayoutTests::Near(first.x, last.x) && FlowchartLayoutTests::Near(first.y, last.y); };
    for (std::size_t a = 1u; a < first.path.size(); ++a)
    {
        const auto a0 = first.path[a - 1u], a1 = first.path[a];
        if (samePoint(a0, a1))
            continue;
        for (std::size_t b = 1u; b < second.path.size(); ++b)
        {
            const auto b0 = second.path[b - 1u], b1 = second.path[b];
            if (samePoint(b0, b1))
                continue;
            const bool verticalA = FlowchartLayoutTests::Near(a0.x, a1.x);
            const bool verticalB = FlowchartLayoutTests::Near(b0.x, b1.x);
            if (verticalA && verticalB && crowded(a0.x - b0.x, a0.y, a1.y, b0.y, b1.y))
                return true;
            if (! verticalA && ! verticalB && crowded(a0.y - b0.y, a0.x, a1.x, b0.x, b1.x))
                return true;
        }
    }
    return false;
}
void TestNativeFlowchartFeedbackCorridors()
{
    using namespace DxUi::RichText::Detail;
    const auto write      = PreparedFlowchartTests::WriteFactory();
    const auto drawing    = PreparedFlowchartTests::DrawingFactory();
    const auto lifecycle  = SemanticDiagramTests::DiagramFitBody(2u);
    auto groupedLifecycle = std::wstring{L"flowchart RL\nsubgraph Lifecycle[Lifecycle]\n"};
    groupedLifecycle.append(lifecycle.substr(lifecycle.find(L'\n') + 1u)).append(L"\nend\n");
    auto nested = groupedLifecycle;
    nested.insert(nested.find(L"Input("), L"subgraph Review[Review]\n");
    nested.append(L"end\n");
    const std::array sources{
        SemanticDiagramTests::DiagramFitBody(0u),
        SemanticDiagramTests::DiagramFitBody(1u),
        lifecycle,
        SemanticDiagramTests::dependencyOrderingBody,
        std::wstring_view{L"flowchart TD\nDraft -->|review| Summary\nNotes -->|check| Preview\nDraft -->|preview| Preview\nNotes -->|summarize| Summary"},
        std::wstring_view{groupedLifecycle},
        std::wstring_view{nested}};
    constexpr std::array<std::size_t, 7u> nodeCounts{20u, 14u, 8u, 9u, 4u, 8u, 8u}, edgeCounts{26u, 20u, 12u, 10u, 4u, 12u, 12u};
    for (std::size_t sample = 0u; sample < sources.size(); ++sample)
    {
        const auto graph = FlowchartLayoutTests::Graph(sources[sample]);
        Require(graph && graph->source == sources[sample] && graph->nodes.size() == nodeCounts[sample] && graph->edges.size() == edgeCounts[sample],
                std::format("flowchart fixture {} retains its exact source and topology", sample + 1u).c_str());
        PreparedFlowchart prepared;
        prepared.Begin(write.get(), drawing.get(), graph, {}, {1u, 1u});
        PreparedFlowchartTests::Complete(prepared, Require);
        const auto plan = prepared.Geometry();
        Require(prepared.Ready() && plan && plan->nodes.size() == nodeCounts[sample] && plan->edges.size() == edgeCounts[sample],
                std::format("flowchart fixture {} retains measured native geometry", sample + 1u).c_str());
        FlowchartLayoutTests::Invariants(*plan, Require);

        const auto crossingCount = FlowchartLayoutTests::ProperRouteCrossings(plan->edges);
        if (sample != 4u)
        {
            // Changing the direction is a new layout, not a rotation of text.
            // Re-measure every node, label and actual orthogonal segment.
            for (const auto direction : {L"TB", L"BT", L"LR", L"RL"})
            {
                std::wstring variant(sources[sample]);
                variant.replace(variant.find(L' ') + 1u, 2u, direction);
                const auto alternate = FlowchartLayoutTests::Graph(variant);
                Require(alternate && alternate->outcome == FlowchartOutcome::Prepared && alternate->edges.size() == edgeCounts[sample],
                        "orientation preserves each authored relationship");
                PreparedFlowchart rotated;
                rotated.Begin(write.get(), drawing.get(), alternate, {}, {1u, 1u});
                PreparedFlowchartTests::Complete(rotated, Require);
                const auto result = rotated.Geometry();
                Require(rotated.Ready() && result && result->edges.size() == edgeCounts[sample], "every orientation has complete geometry");
                FlowchartLayoutTests::Invariants(*result, Require);
                const bool sideways = *direction == L'L' || *direction == L'R';
                const auto cap      = sample == 1u ? (sideways ? 3u : 4u) : 0u;
                Require(FlowchartLayoutTests::ProperRouteCrossings(result->edges) <= cap,
                        std::format("flowchart {} direction {} stays within the measured crossing budget", sample, static_cast<int>(*direction)).c_str());
                for (std::size_t i = 0u; i < result->edges.size(); ++i)
                    for (std::size_t j = 0u; j < i; ++j)
                        Require(! RoutesShareTrack(result->edges[i], result->edges[j], true), "long parallel strokes have at least eight DIPs of separation");
            }
        }
        if (sample == 1u || sample == 4u)
        {
            // Use the visible label rectangle and the other connectors'
            // orthogonal segments. The edge's own stroke can carry its label.
            const auto overlap = [](double a, double b, double c, double d) { return std::max(std::min(a, b), c) < std::min(std::max(a, b), d); };
            for (std::size_t edge = 0u; edge < plan->edges.size(); ++edge)
            {
                const auto& labeled = plan->edges[edge];
                if (! labeled.hasLabel)
                    continue;
                const auto& box = labeled.label;
                for (std::size_t other = 0u; other < plan->edges.size(); ++other)
                {
                    if (other == edge)
                        continue;
                    const auto& path = plan->edges[other].path;
                    for (std::size_t leg = 1u; leg < path.size(); ++leg)
                    {
                        const auto a = path[leg - 1u], b = path[leg];
                        const bool covers = (a.x == b.x && box.x < a.x && a.x < box.x + box.width && overlap(a.y, b.y, box.y, box.y + box.height)) ||
                                            (a.y == b.y && box.y < a.y && a.y < box.y + box.height && overlap(a.x, b.x, box.x, box.x + box.width));
                        Require(! covers, "the native route cannot cover another relationship's label");
                    }
                }
            }
        }
        if (sample == 1u)
        {
            Require(crossingCount <= 3u, "F02 keeps incoming branches in actual lane order at all three joins");
            const auto& entry = plan->edges.front().path;
            Require(std::ranges::all_of(entry, [&](const auto point) { return FlowchartLayoutTests::Near(point.y, entry.front().y); }),
                    "the independent entry follows the first decision axis without a half-port jog");
            for (auto e : {2u, 5u, 10u, 12u, 15u})
            {
                const auto& route = plan->edges[e];
                Require(route.hasArrow && FlowchartLayoutTests::Near(route.arrow[0u].x, route.path.back().x) &&
                            FlowchartLayoutTests::Near(route.arrow[0u].y, route.path.back().y),
                        "the arrow moves with its exact circular port");
            }
            const auto backoff = std::ranges::find_if(
                graph->edges, [&](const auto& model) { return graph->nodes[model.from].key == L"Backoff" && graph->nodes[model.to].key == L"Queue"; });
            Require(backoff != graph->edges.end(), "the authored retry returns to the bounded queue");
            const auto& retry = plan->edges[static_cast<std::size_t>(backoff - graph->edges.begin())];
            double retryLength{};
            for (std::size_t leg = 1u; leg < retry.path.size(); ++leg)
                retryLength += std::abs(retry.path[leg].x - retry.path[leg - 1u].x) + std::abs(retry.path[leg].y - retry.path[leg - 1u].y);
            const auto [low, high] = std::minmax(retry.path.front().y, retry.path.back().y);
            Require(retry.route == FlowchartRoute::Back && retry.hasArrow && retry.arrow[1u].x > retry.arrow[0u].x &&
                        std::ranges::all_of(retry.path, [&](auto point) { return point.y > low - 225.0 && point.y < high + 225.0; }),
                    "F02's leftward retry uses a closer measured lane");
            Require(retryLength < 1200.0 && retry.hasLabel == ! backoff->label.empty() && FlowchartLayoutTests::Near(retry.arrow[0u].x, retry.path.back().x) &&
                        FlowchartLayoutTests::Near(retry.arrow[0u].y, retry.path.back().y),
                    "the shorter retry keeps its authored caption ownership and attachment");

            PreparedFlowchart batched;
            batched.Begin(write.get(), drawing.get(), graph, {}, {1u, 1u});
            for (std::size_t turn = 0u; batched.Pending(); ++turn)
            {
                Require(turn < 20000u, "large preparation turns finish the bounded search");
                batched.Advance({16u, 256u});
            }
            const auto other = batched.Geometry();
            Require(batched.Ready() && other && other->edges.size() == plan->edges.size(), "batched search publishes the same authored routes");
            for (std::size_t edge = 0u; edge < plan->edges.size(); ++edge)
                Require(std::ranges::equal(plan->edges[edge].path, other->edges[edge].path, [](auto a, auto b) { return a.x == b.x && a.y == b.y; }),
                        "every vertex is deterministic across small and large preparation turns");
        }
        if (sample == 2u)
            Require(crossingCount == 0u, "F03 packs parallel transitions without crossings");
        if (sample == 3u)
        {
            const auto found = std::ranges::find_if(
                graph->edges, [&](const auto& model) { return graph->nodes[model.from].key == L"Geometry" && graph->nodes[model.to].key == L"Paint"; });
            Require(found != graph->edges.end(), "the authored central dependency remains in F04");
            const auto& straight = plan->edges[static_cast<std::size_t>(found - graph->edges.begin())];
            Require(crossingCount == 0u && std::ranges::all_of(straight.path, [&](auto point) { return point.x == straight.path.front().x; }),
                    "F04's straight Geometry to Paint link and crossing-free branches remain clear");
        }
        if (sample >= 5u)
        {
            Require(plan->groups.size() == sample - 4u && crossingCount == 0u, "single and nested enclosures preserve the flat F03 crossing budget");
            const auto box = plan->groups.back().bounds;
            for (const auto& edge : plan->edges)
            {
                for (auto point : edge.path)
                    Require(point.x > box.x && point.x < box.x + box.width && point.y > box.y && point.y < box.y + box.height,
                            "all bends and the return lane stay inside the inner frame");
                if (edge.hasLabel)
                    Require(edge.label.x > box.x && edge.label.y > box.y && edge.label.x + edge.label.width < box.x + box.width &&
                                edge.label.y + edge.label.height < box.y + box.height,
                            "the caption fits inside the inner frame");
            }
            for (const auto& node : plan->nodes)
                Require(node.bounds.x >= box.x && node.bounds.y >= box.y && node.bounds.x + node.bounds.width <= box.x + box.width &&
                            node.bounds.y + node.bounds.height <= box.y + box.height,
                        "the grouped fixture keeps every node inside its measured subgraph");
        }
        if (sample == 4u)
        {
            Require(crossingCount == 1u, "four dense joins retain the single proper crossing");
            for (const auto index : {0u, 1u})
            {
                const auto& parallel = plan->edges[index];
                Require(std::ranges::all_of(parallel.path, [&](auto point) { return FlowchartLayoutTests::Near(point.x, parallel.path.front().x); }) &&
                            parallel.path.front().y < parallel.path.back().y && parallel.hasArrow && parallel.hasLabel &&
                            FlowchartLayoutTests::Near(parallel.arrow[0u].x, parallel.path.back().x) &&
                            FlowchartLayoutTests::Near(parallel.arrow[0u].y, parallel.path.back().y),
                        "the outer dense joins straighten and keep the label and arrow on their own path");
            }
        }
        if (sample != 0u)
            continue;
        Require(crossingCount == 0u, "the simple F01 corridors stay crossing-free");

        const auto connection = [&](std::wstring_view from, std::wstring_view to) -> const FlowchartPlacedEdge&
        {
            const auto found =
                std::ranges::find_if(graph->edges, [&](const auto& edge) { return graph->nodes[edge.from].key == from && graph->nodes[edge.to].key == to; });
            Require(found != graph->edges.end(), "the authored connection remains in the exact F01 model");
            return plan->edges[static_cast<std::size_t>(found - graph->edges.begin())];
        };
        const auto& saveReturn  = connection(L"Save", L"Frame");
        const auto& retry       = connection(L"Failed", L"Stage");
        const auto& keepReturn  = connection(L"Reject", L"Start");
        const auto& frameToEdit = connection(L"Frame", L"Edited");
        Require(saveReturn.path.front().x > connection(L"Edited", L"Save").path.back().x &&
                    saveReturn.path.back().x > connection(L"Frame", L"Edited").path.front().x &&
                    retry.path.front().x > connection(L"Replace", L"Failed").path.back().x &&
                    retry.path.back().x > connection(L"Stage", L"Replace").path.front().x,
                "F01 feedback uses right-side ports separate from the forward reading path");
        Require(std::ranges::all_of(retry.path, [&](auto point) { return FlowchartLayoutTests::Near(point.x, retry.path.front().x); }),
                "F01 retry is straight through the clear shared attachment column");

        const auto distance = [](FlowchartPoint a, FlowchartPoint b) { return std::abs(a.x - b.x) + std::abs(a.y - b.y); };
        double returnLength{};
        for (std::size_t leg = 1u; leg < keepReturn.path.size(); ++leg)
            returnLength += distance(keepReturn.path[leg - 1u], keepReturn.path[leg]);
        Require(keepReturn.route == FlowchartRoute::Back && keepReturn.hasArrow && ! keepReturn.hasLabel &&
                    returnLength <= distance(keepReturn.path.front(), keepReturn.path.back()) + 32.0,
                "the Keep existing document return uses a nearby clear feedback corridor");
        Require(std::ranges::all_of(frameToEdit.path, [&](auto point) { return FlowchartLayoutTests::Near(point.x, frameToEdit.path.front().x); }),
                "Complete native frame connects straight down to Source edited");
        const auto& returning = connection(L"Snapshot", L"Parse");
        const auto& math      = connection(L"Parse", L"Math");
        Require(math.path[2].y - returning.path[4].y >= 16.0 && math.path.front().x - returning.path.back().x >= 16.0,
                "a full lane separates the parallel recovery and equation paths at Analyze Markdown");

        const auto onSegment = [&](FlowchartPoint point, FlowchartPoint first, FlowchartPoint last)
        {
            if (FlowchartLayoutTests::Near(distance(first, last), 0.0))
                return false;
            const auto euclidean = [](auto a, auto b) { return std::hypot(a.x - b.x, a.y - b.y); };
            return FlowchartLayoutTests::Near(euclidean(first, point) + euclidean(point, last), euclidean(first, last));
        };
        for (const auto* edge : {&saveReturn, &retry})
        {
            Require(edge->route == FlowchartRoute::Back && edge->hasArrow && edge->hasLabel &&
                        FlowchartLayoutTests::Near(edge->arrow[0u].x, edge->path.back().x) &&
                        FlowchartLayoutTests::Near(edge->arrow[0u].y, edge->path.back().y) && edge->arrow[1u].y > edge->arrow[0u].y,
                    "the caption and upward arrow remain on the authored return");
            double length{};
            std::size_t bends{};
            bool hadLeg{}, horizontal{};
            for (std::size_t leg = 1u; leg < edge->path.size(); ++leg)
            {
                const auto a = edge->path[leg - 1u], b = edge->path[leg];
                length += distance(a, b);
                if (FlowchartLayoutTests::Near(distance(a, b), 0.0))
                    continue;
                const bool nextHorizontal = FlowchartLayoutTests::Near(a.y, b.y);
                bends += hadLeg && nextHorizontal != horizontal;
                hadLeg     = true;
                horizontal = nextHorizontal;
                for (const auto& other : plan->edges)
                {
                    if (&other == edge)
                        continue;
                    for (std::size_t peer = 1u; peer < other.path.size(); ++peer)
                    {
                        const auto c = other.path[peer - 1u], d = other.path[peer];
                        Require(! FlowchartLayoutTests::ProperIntersection(a, b, c, d) && ! onSegment(a, c, d) && ! onSegment(b, c, d) &&
                                    ! onSegment(c, a, b) && ! onSegment(d, a, b),
                                "the local return has exclusive clearance from other connectors");
                    }
                }
            }
            Require(bends <= 2u && FlowchartLayoutTests::Near(length, distance(edge->path.front(), edge->path.back())),
                    "the local return uses the Manhattan length with at most two bends");
        }
    }
}
void TestNativeStateAndClassRoutingSamples()
{
    using namespace DxUi::RichText::Detail;
    const auto write   = PreparedFlowchartTests::WriteFactory();
    const auto drawing = PreparedFlowchartTests::DrawingFactory();
    // These are the exact S01, S02 and C01 samples in
    // RedTilde/docs/examples/complex-state-and-class-diagrams.md.
    constexpr std::array<std::size_t, 3u> sampleIndexes{3u, 4u, 5u};
    constexpr std::array<std::size_t, 3u> nodeCounts{11u, 6u, 10u};
    constexpr std::array<std::size_t, 3u> edgeCounts{20u, 10u, 12u};
    // Count logical intersections even where paint separates the two paths.
    // The pinned gallery formerly had 86, 9 and 20 proper intersections.
    constexpr std::array<std::size_t, 3u> crossingLimits{1u, 0u, 0u};
    constexpr std::array<std::size_t, 3u> bendLimits{45u, 20u, 22u};

    const auto overlap = [](double a, double b, double c, double d)
    { return std::max(std::min(a, b), std::min(c, d)) < std::min(std::max(a, b), std::max(c, d)); };
    const auto samePoint = [](FlowchartPoint first, FlowchartPoint last)
    { return FlowchartLayoutTests::Near(first.x, last.x) && FlowchartLayoutTests::Near(first.y, last.y); };

    for (std::size_t sample = 0u; sample < sampleIndexes.size(); ++sample)
    {
        for (const bool reverse : {false, true})
        {
            std::wstring source(SemanticDiagramTests::DiagramFitBody(sampleIndexes[sample]));
            if (reverse)
                source.replace(source.find(L"direction ") + 10u, 2u, sample == 1u ? L"BT" : L"RL");
            const auto graph = FlowchartLayoutTests::Graph(source);
            Require(graph && graph->outcome == FlowchartOutcome::Prepared && graph->nodes.size() == nodeCounts[sample] &&
                        graph->edges.size() == edgeCounts[sample],
                    std::format("state/class sample {} retains its exact authored topology", sample + 1u).c_str());

            PreparedFlowchart prepared;
            prepared.Begin(write.get(), drawing.get(), graph, {}, {1u, 1u});
            PreparedFlowchartTests::Complete(prepared, Require);
            const auto plan = prepared.Geometry();
            Require(prepared.Ready() && plan && plan->nodes.size() == nodeCounts[sample] && plan->edges.size() == edgeCounts[sample],
                    std::format("state/class sample {} publishes complete measured geometry", sample + 1u).c_str());
            FlowchartLayoutTests::Invariants(*plan, Require);

            const auto crossings = FlowchartLayoutTests::ProperRouteCrossings(plan->edges);
            Require(crossings <= crossingLimits[sample],
                    std::format("state/class sample {} stays within its independent proper-crossing budget", sample + 1u).c_str());

            if (sample == 0u)
            {
                const auto& cancel = plan->edges[15u].path;
                const auto& feeder = plan->edges[8u];
                Require(crossings == 1u && cancel.size() >= 4u &&
                            FlowchartLayoutTests::ProperIntersection(cancel[2u], cancel[3u], feeder.path.front(), feeder.path.back()),
                        "the cancellation crosses the straight feed once instead of crossing both digest exits");
                const auto bridgeX = cancel[2u].x;
                Require(std::abs(bridgeX - feeder.path.back().x) >= 19.99 &&
                            (bridgeX <= feeder.label.x - 19.99 || bridgeX >= feeder.label.x + feeder.label.width + 19.99) &&
                            std::abs(feeder.path.back().y - cancel[2u].y) >= 19.99 && std::abs(feeder.path.back().y - cancel[3u].y) >= 19.99,
                        "the single bridge clears the caption, arrow and both elbows by 20 DIPs in LR and RL");
            }

            // Every node-side incidence receives a different geometric port. A
            // self-transition contributes both its entry and exit port.
            std::size_t bends{};
            std::vector<std::vector<FlowchartPoint>> ports(plan->nodes.size());
            for (std::size_t edge = 0u; edge < plan->edges.size(); ++edge)
            {
                const auto& route = plan->edges[edge];
                Require(route.path.size() >= 2u, "every state/class relationship has a visible route");
                ports[graph->edges[edge].from].push_back(route.path.front());
                ports[graph->edges[edge].to].push_back(route.path.back());
                bool vertical{}, started{};
                for (std::size_t leg = 1u; leg < route.path.size(); ++leg)
                {
                    const auto a = route.path[leg - 1u], b = route.path[leg];
                    if (samePoint(a, b))
                        continue;
                    const bool next = FlowchartLayoutTests::Near(a.x, b.x);
                    Require(next || FlowchartLayoutTests::Near(a.y, b.y), "state/class routes are orthogonal");
                    Require(std::abs(a.x - b.x) + std::abs(a.y - b.y) >= 10.0, "avoid a short jog between two corners");
                    bends += started && next != vertical;
                    vertical = next;
                    started  = true;
                }
            }
            Require(bends <= bendLimits[sample], "state/class routes retain the gallery bend budget");
            if (sample == 1u)
            {
                for (const auto i : {0u, 8u, 9u})
                {
                    const auto& path = plan->edges[i].path;
                    Require(std::ranges::all_of(path, [&](auto point) { return FlowchartLayoutTests::Near(point.x, path.front().x); }),
                            "S02 entry, direct shutdown and exit stay on their respective axes");
                }
                const auto& quiet = plan->edges[3u];
                Require(quiet.hasLabel && FlowchartLayoutTests::Near(quiet.label.x + quiet.label.width / 2.0, quiet.path.back().x) &&
                            FlowchartLayoutTests::Near(quiet.path[2u].x, quiet.path.back().x),
                        "S02 quiet interval runs straight from its caption into the probe");
            }
            for (const auto& nodePorts : ports)
                for (std::size_t first = 0u; first < nodePorts.size(); ++first)
                    for (std::size_t second = first + 1u; second < nodePorts.size(); ++second)
                        Require(! samePoint(nodePorts[first], nodePorts[second]), "state/class transitions use separate ports on each node");

            // Overlapping collinear tracks hide one or both transitions even when
            // the route counter does not call that overlap a proper crossing.
            for (std::size_t first = 0u; first < plan->edges.size(); ++first)
                for (std::size_t second = first + 1u; second < plan->edges.size(); ++second)
                    Require(! RoutesShareTrack(plan->edges[first], plan->edges[second]), "different state/class transitions never share a visible track");

            // Keep captions readable by preventing unrelated routes from running
            // through their measured rectangles.
            for (std::size_t labeledIndex = 0u; labeledIndex < plan->edges.size(); ++labeledIndex)
            {
                const auto& labeled = plan->edges[labeledIndex];
                if (! labeled.hasLabel)
                    continue;
                for (std::size_t routeIndex = 0u; routeIndex < plan->edges.size(); ++routeIndex)
                {
                    if (routeIndex == labeledIndex)
                        continue;
                    const auto& route = plan->edges[routeIndex];
                    for (std::size_t leg = 1u; leg < route.path.size(); ++leg)
                    {
                        const auto first = route.path[leg - 1u], last = route.path[leg];
                        const auto& box   = labeled.label;
                        const bool covers = (FlowchartLayoutTests::Near(first.x, last.x) && box.x < first.x && first.x < box.x + box.width &&
                                             overlap(first.y, last.y, box.y, box.y + box.height)) ||
                                            (FlowchartLayoutTests::Near(first.y, last.y) && box.y < first.y && first.y < box.y + box.height &&
                                             overlap(first.x, last.x, box.x, box.x + box.width));
                        Require(! covers, "an unrelated transition stays clear of each measured state/class label");
                    }
                }
            }
        }
    }

    // Repeat the same join with a non-arrow relation and equal captions.
    // The order of arrival changes. The owner of each marker must not.
    std::wstring mixed(SemanticDiagramTests::DiagramFitBody(sampleIndexes[0u]));
    const auto transition = mixed.find(L"Backoff --> Cancelled");
    Require(transition != std::wstring::npos, "the cancellation branch is present in the authored state fixture");
    mixed.replace(transition, std::wstring_view{L"Backoff --> Cancelled"}.size(), L"Backoff --- Cancelled");
    const auto graph = FlowchartLayoutTests::Graph(mixed);
    Require(graph && graph->outcome == FlowchartOutcome::Prepared, "state transition without an arrow parses");
    PreparedFlowchart prepared;
    prepared.Begin(write.get(), drawing.get(), graph, {}, {1u, 1u});
    PreparedFlowchartTests::Complete(prepared, Require);
    const auto plan = prepared.Geometry();
    Require(prepared.Ready() && plan && plan->edges.size() == edgeCounts[0u] && ! plan->edges[15u].hasArrow && plan->edges[16u].hasArrow &&
                FlowchartLayoutTests::ProperRouteCrossings(plan->edges) <= 1u,
            "equal labels do not exchange the authored arrow");
}
void TestNativeFileOperationDiagrams()
{
    using namespace DxUi::RichText::Detail;
    const auto write   = PreparedFlowchartTests::WriteFactory();
    const auto drawing = PreparedFlowchartTests::DrawingFactory();
    struct Budget
    {
        std::wstring_view body;
        std::size_t nodes, edges, crossings, bends;
        double width, height;
    };
    // At 14-DIP text the corridor router alone drew Copy with 6 crossings at 1744 DIPs and
    // Move with 53 at 2257. The state diagram was 1981 DIPs wide.
    constexpr std::array budgets{Budget{SemanticDiagramTests::copyDecisionsBody, 11u, 15u, 1u, 26u, 1000.0, 1000.0},
                                 Budget{SemanticDiagramTests::moveDecisionsBody, 12u, 20u, 2u, 50u, 1300.0, 920.0},
                                 Budget{SemanticDiagramTests::operationStatesBody, 10u, 21u, 2u, 62u, 1060.0, 1320.0}};
    for (const auto& budget : budgets)
    {
        const auto graph = FlowchartLayoutTests::Graph(budget.body);
        Require(graph && graph->outcome == FlowchartOutcome::Prepared && graph->nodes.size() == budget.nodes && graph->edges.size() == budget.edges,
                "the file-operation diagram retains its authored topology");
        PreparedFlowchart prepared;
        DxUi::RichText::LayoutOptions options;
        options.fontSizeDip = 14.0f;
        prepared.Begin(write.get(), drawing.get(), graph, options, {1u, 1u});
        PreparedFlowchartTests::Complete(prepared, Require);
        const auto plan = prepared.Geometry();
        Require(prepared.Ready() && plan && plan->issue == FlowchartLayoutIssue::None, "the file-operation diagram publishes native geometry");
        FlowchartLayoutTests::Invariants(*plan, Require);
        FlowchartLayoutTests::SeparateContent(*graph, *plan, Require);
        const auto crossings = FlowchartLayoutTests::ProperRouteCrossings(plan->edges);
        std::size_t bends{};
        for (const auto& edge : plan->edges)
        {
            bool started{}, vertical{};
            for (std::size_t leg = 1u; leg < edge.path.size(); ++leg)
            {
                const auto a = edge.path[leg - 1u], b = edge.path[leg];
                if (std::abs(a.x - b.x) + std::abs(a.y - b.y) < .001)
                    continue;
                const bool next = std::abs(a.x - b.x) < .001;
                bends += started && next != vertical;
                started  = true;
                vertical = next;
            }
        }
        std::cerr << "    [FILE_OPERATION_DIAGRAM] crossings=" << crossings << " bends=" << bends << " size=" << plan->extent.width << 'x'
                  << plan->extent.height << '\n';
        Require(crossings <= budget.crossings && bends <= budget.bends, "the file-operation diagram stays within its crossing and bend budget");
        Require(plan->extent.width <= budget.width && plan->extent.height <= budget.height, "staggered captions keep the diagram close to one page wide");
        for (std::size_t first = 0u; first < plan->edges.size(); ++first)
            for (std::size_t second = first + 1u; second < plan->edges.size(); ++second)
                Require(! RoutesShareTrack(plan->edges[first], plan->edges[second]), "separate connectors never share a visible track");
    }
}
void TestNativeDiagramCentersWrappedLabels()
{
    using namespace DxUi::RichText::Detail;
    auto counting = Microsoft::WRL::Make<NativeTextTests::CountingWriteFactory>(PreparedFlowchartTests::WriteFactory().get());
    Require(counting != nullptr, "create the observing text factory");
    std::vector<wil::com_ptr<IDWriteTextLayout>> layouts;
    counting->wrapContext = &layouts;
    counting->wrapLayout  = [](void* context, IDWriteTextLayout* layout, IDWriteTextLayout** result) noexcept -> HRESULT
    {
        static_cast<std::vector<wil::com_ptr<IDWriteTextLayout>>*>(context)->emplace_back(layout);
        layout->AddRef();
        *result = layout;
        return S_OK;
    };
    const auto drawing = PreparedFlowchartTests::DrawingFactory();
    const auto lines   = [&](std::wstring_view source)
    {
        layouts.clear();
        PreparedFlowchart prepared;
        prepared.Begin(counting.Get(), drawing.get(), FlowchartLayoutTests::Graph(source), {}, {1u, 1u});
        PreparedFlowchartTests::Complete(prepared, Require);
        Require(prepared.Ready() && ! layouts.empty(), "the labeled diagram is prepared through the observed factory");
        std::vector<std::pair<UINT32, DWRITE_TEXT_ALIGNMENT>> result;
        for (const auto& layout : layouts)
        {
            DWRITE_TEXT_METRICS metrics{};
            RequireSucceeded(layout->GetMetrics(&metrics), "read the prepared label's line count");
            result.emplace_back(metrics.lineCount, layout->GetTextAlignment());
        }
        return result;
    };
    const auto flow =
        lines(L"flowchart TD\nA[Short] -->|a caption that is long enough to wrap onto a second line| B[A box label that is long enough to wrap too]\n");
    Require(flow.size() == 3u && std::ranges::count_if(flow, [](const auto& item) { return item.first > 1u; }) == 2 &&
                std::ranges::all_of(
                    flow, [](const auto& item) { return item.second == (item.first > 1u ? DWRITE_TEXT_ALIGNMENT_CENTER : DWRITE_TEXT_ALIGNMENT_LEADING); }),
            "wrapped box and connector labels are centered line by line");
    const auto members = lines(L"classDiagram\nDocument <|-- Markdown\nMarkdown : +save()\n");
    Require(std::ranges::any_of(members, [](const auto& item) { return item.first > 1u; }) &&
                std::ranges::all_of(members, [](const auto& item) { return item.second == DWRITE_TEXT_ALIGNMENT_LEADING; }),
            "class members keep their leading edge");
}
void TestNativeDiagramLabelBackdrops()
{
    using namespace DxUi::RichText;
    using namespace DxUi::RichText::Detail;
    const auto imaging = CreateWicFactoryForTest();
    const auto drawing = PreparedFlowchartTests::DrawingFactory();
    const auto write   = PreparedFlowchartTests::WriteFactory();
    const auto calls   = Microsoft::WRL::Make<NativeTextTests::CountingWriteFactory>(write.get());
    if (! calls)
        throw std::bad_alloc();
    struct Fixture
    {
        std::wstring_view source;
        bool contained{};
    };
    const Fixture fixtures[]{
        {L"stateDiagram-v2\n[*] --> Draft\nDraft --> Reviewed: Review\nReviewed --> Saved: Save\n"},
        {L"flowchart LR\nA[Draft]-->|Review|B[Reviewed]\n"},
        {L"sequenceDiagram\nparticipant A\nparticipant B\nA->>B: Review\n"},
        {L"classDiagram\nDraft \"1\" --> \"*\" Review : reviews\n"},
        {L"erDiagram\nDRAFT ||--o{ REVIEW : contains\n"},
        {L"flowchart LR\nsubgraph Team\nA[Draft]-->|Review|B[Reviewed]\nend\n", true},
        {L"flowchart LR\nsubgraph Team\nA --> B\nend\nB ---->|Review| C\n"},
        {L"flowchart TD\nsubgraph Team\nA[Draft]-->|Review|B[Reviewed]\nend\n", true},
        {L"flowchart TD\nsubgraph Team\nA --> B\nend\nB ---->|Review| C\n"},
        {L"flowchart TD\nsubgraph Team[Notebook review team with a long summary]\nA[Draft]-->|Review|B[Reviewed]\nend\n", true},
        {L"sequenceDiagram\nparticipant A\nNote right of A: Review\n", true},
    };
    struct Colors
    {
        D2D1_COLOR_F ink, surface, node;
        bool adjusted{};
    };
    const Colors themes[]{
        {D2D1::ColorF(0.f, 0.f, 0.f), D2D1::ColorF(.92f, .92f, .92f), D2D1::ColorF(1.f, 1.f, 1.f)},
        {D2D1::ColorF(1.f, 1.f, 1.f), D2D1::ColorF(.20f, .20f, .20f), D2D1::ColorF(.10f, .10f, .10f)},
        {D2D1::ColorF(.55f, .55f, .55f), D2D1::ColorF(.55f, .55f, .55f), D2D1::ColorF(.05f, .05f, .05f), true},
        {D2D1::ColorF(.30f, .30f, .30f), D2D1::ColorF(.30f, .30f, .30f), D2D1::ColorF(.98f, .98f, .98f), true},
    };
    const auto luminance = [](D2D1_COLOR_F color) { return DxUi::Detail::RelativeLuminanceFromSrgb(color.r, color.g, color.b); };
    const auto equal     = [](D2D1_COLOR_F a, D2D1_COLOR_F b) { return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a; };
    const auto nearDark  = ResolveDiagramLabelBackground(D2D1::ColorF(.46f, .46f, .46f), D2D1::ColorF(.05f, .05f, .05f));
    Require(nearDark.r < .05f && nearDark.r > 0.f, "when both neutral extremes are readable, a slight darkening wins over an almost white badge");
    for (const auto& fixture : fixtures)
    {
        const auto graph = FlowchartLayoutTests::Graph(fixture.source);
        Require(graph->outcome == FlowchartOutcome::Prepared, "each arrow-label fixture uses an admitted native family");
        PreparedFlowchart prepared;
        prepared.Begin(calls.Get(), drawing.get(), graph, {}, {1u, 1u});
        PreparedFlowchartTests::Complete(prepared, Require, calls.Get());
        const auto plan = prepared.Geometry();
        Require(prepared.Ready() && plan && plan->issue == FlowchartLayoutIssue::None, "label fixture prepares bounded native geometry");
        // A shared enclosure surrounds the complete route. An outgoing caption must clear the frame.
        for (const auto& group : plan->groups)
            for (const auto& edge : plan->edges)
                if (edge.hasLabel)
                {
                    const auto& text = edge.label;
                    const auto& box  = group.bounds;
                    const bool inside =
                        text.x >= box.x && text.y >= box.y && text.x + text.width <= box.x + box.width && text.y + text.height <= box.y + box.height;
                    const bool outside =
                        text.x + text.width <= box.x || text.y + text.height <= box.y || text.x >= box.x + box.width || text.y >= box.y + box.height;
                    Require(fixture.contained ? inside : outside, "the entire caption belongs to its expected surface");
                }
        const auto generation = prepared.Generation();
        const auto layouts    = calls->layouts;
        for (const UINT dpi : {96u, 192u})
            for (const auto& theme : themes)
                for (const bool overrideFill : {false, true})
                {
                    const auto labelColor = ResolveDiagramLabelBackground(theme.ink, theme.surface);
                    Require(labelColor.a == 1.f && (theme.adjusted ? ! equal(labelColor, theme.surface) : equal(labelColor, theme.surface)),
                            "readable text keeps the exact graph surface; insufficient contrast alone introduces a background adjustment");
                    Require(DxUi::Detail::ContrastRatioFromRelativeLuminance(luminance(theme.ink), luminance(labelColor)) >= 4.5,
                            "opaque label ink reaches the independent 4.5 contrast threshold");
                    if (theme.adjusted)
                    {
                        Require(labelColor.r > .01f && labelColor.r < .99f && labelColor.r == labelColor.g && labelColor.g == labelColor.b,
                                "low-contrast fallback is a subtle neutral adjustment rather than an extreme black/white badge");
                        const auto closer = D2D1::ColorF(labelColor.r + (theme.surface.r - labelColor.r) * .01f,
                                                         labelColor.g + (theme.surface.g - labelColor.g) * .01f,
                                                         labelColor.b + (theme.surface.b - labelColor.b) * .01f);
                        Require(DxUi::Detail::ContrastRatioFromRelativeLuminance(luminance(theme.ink), luminance(closer)) < 4.5,
                                "a weaker adjustment would fail the contrast requirement");
                    }
                    const float scale = static_cast<float>(dpi) / 96.f;
                    const auto width  = static_cast<UINT>(std::ceil(plan->extent.width * scale + 4.f));
                    const auto height = static_cast<UINT>(std::ceil(plan->extent.height * scale + 4.f));
                    const auto stride = width * 4u;
                    wil::com_ptr<IWICBitmap> bitmap;
                    THROW_IF_FAILED(imaging->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bitmap.put()));
                    wil::com_ptr<ID2D1RenderTarget> target;
                    THROW_IF_FAILED(drawing->CreateWicBitmapRenderTarget(
                        bitmap.get(),
                        D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                                                     D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                                                     static_cast<float>(dpi),
                                                     static_cast<float>(dpi)),
                        target.put()));
                    wil::com_ptr<ID2D1SolidColorBrush> ink, node, backing;
                    THROW_IF_FAILED(target->CreateSolidColorBrush(theme.ink, ink.put()));
                    THROW_IF_FAILED(target->CreateSolidColorBrush(theme.node, node.put()));
                    THROW_IF_FAILED(target->CreateSolidColorBrush(labelColor, backing.put()));
                    target->BeginDraw();
                    target->Clear(theme.surface);
                    Require(prepared.Draw(target.get(), ink.get(), ink.get(), node.get(), {}, nullptr, nullptr, overrideFill ? backing.get() : nullptr),
                            "native arrow labels draw with the supplied prepared surface");
                    THROW_IF_FAILED(target->EndDraw());
                    std::vector<BYTE> pixels(stride * height);
                    THROW_IF_FAILED(bitmap->CopyPixels(nullptr, stride, static_cast<UINT>(pixels.size()), pixels.data()));
                    unsigned labels{};
                    for (const auto& edge : plan->edges)
                        if (edge.hasLabel)
                        {
                            ++labels;
                            const auto x = static_cast<UINT>(std::floor((edge.label.x - 1.f) * scale));
                            const auto y = static_cast<UINT>(std::floor((edge.label.y - 1.f) * scale));
                            Require(x < width && y < height, "label-backing sample is inside its real raster");
                            const auto expected = ! overrideFill || fixture.contained ? theme.node : labelColor;
                            const auto offset   = y * stride + x * 4u;
                            Require(std::abs(static_cast<int>(pixels[offset]) - static_cast<int>(std::lround(expected.b * 255.f))) <= 2 &&
                                        std::abs(static_cast<int>(pixels[offset + 1u]) - static_cast<int>(std::lround(expected.g * 255.f))) <= 2 &&
                                        std::abs(static_cast<int>(pixels[offset + 2u]) - static_cast<int>(std::lround(expected.r * 255.f))) <= 2,
                                    std::format("label backing family {}, DPI {}, contained {} at {},{}: actual BGR {},{},{}; expected {},{},{}",
                                                static_cast<unsigned>(graph->family),
                                                dpi,
                                                fixture.contained,
                                                x,
                                                y,
                                                pixels[offset],
                                                pixels[offset + 1u],
                                                pixels[offset + 2u],
                                                std::lround(expected.b * 255.f),
                                                std::lround(expected.g * 255.f),
                                                std::lround(expected.r * 255.f))
                                        .c_str());
                        }
                    Require(labels > 0u && calls->layouts == layouts && prepared.Generation() == generation && ! prepared.Pending(),
                            "theme/DPI painting retains prepared geometry and creates no native text layouts");
                    for (std::size_t index = 0u; index < plan->edges.size(); ++index)
                        for (const bool from : {false, true})
                        {
                            const auto& source = from ? graph->edges[index].fromCardinality : graph->edges[index].toCardinality;
                            if (source.empty())
                                continue;
                            const auto bounds = from ? plan->edges[index].fromCardinality : plan->edges[index].toCardinality;
                            const auto x      = static_cast<UINT>(std::floor((bounds.x + .5f) * scale));
                            const auto y      = static_cast<UINT>(std::floor((bounds.y + .5f) * scale));
                            Require(x < width && y < height, "cardinality sample lies inside its native bitmap");
                            const auto expected = overrideFill ? labelColor : theme.node;
                            const auto offset   = y * stride + x * 4u;
                            Require(std::abs(static_cast<int>(pixels[offset]) - static_cast<int>(std::lround(expected.b * 255.f))) <= 2 &&
                                        std::abs(static_cast<int>(pixels[offset + 1u]) - static_cast<int>(std::lround(expected.g * 255.f))) <= 2 &&
                                        std::abs(static_cast<int>(pixels[offset + 2u]) - static_cast<int>(std::lround(expected.r * 255.f))) <= 2,
                                    "class/ER endpoint labels share the graph backing; an explicit caller fill remains authoritative");
                        }
                    Require(equal(backing->GetColor(), labelColor) && backing->GetOpacity() == 1.f, "drawing preserves the caller's brush color and opacity");
                }
    }
}
void TestNativeSequenceExtensionsRasterAndResources()
{
    using namespace DxUi::RichText;
    using namespace DxUi::RichText::Detail;
    const auto imaging = CreateWicFactoryForTest();
    const auto drawing = PreparedFlowchartTests::DrawingFactory();
    const auto write   = PreparedFlowchartTests::WriteFactory();
    const auto calls   = Microsoft::WRL::Make<NativeTextTests::CountingWriteFactory>(write.get());
    if (! calls)
        throw std::bad_alloc();
    const auto graph = FlowchartLayoutTests::Graph(L"sequenceDiagram\nactor Author as Writer\nparticipant App as Editor\nautonumber\n"
                                                   L"Note left of Author: Draft\nAuthor->App: Save\nNote over Author,App: Shared\n"
                                                   L"App-->Author: Saved\nNote right of App: Stored\nAuthor->>App: Done\n");
    LayoutOptions options;
    options.fontFamily  = L"Segoe UI";
    options.fontSizeDip = 16.f;
    options.locale      = L"en-US";
    PreparedFlowchart prepared;
    prepared.Begin(calls.Get(), drawing.get(), graph, options, {1u, 1u});
    Require(PreparedFlowchartTests::Complete(prepared, Require, calls.Get()) == 8u && calls->layouts == 8u,
            "each actor, participant, message and note consumes one budgeted SDK layout");
    const auto plan = prepared.Geometry();
    Require(prepared.Ready() && plan && plan->issue == FlowchartLayoutIssue::None && plan->edges.size() == 6u,
            "extended sequence prepares complete paint resources");
    wil::com_ptr<IDWriteTextFormat> plainFormat;
    THROW_IF_FAILED(write->CreateTextFormat(
        L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 16.f, L"en-US", plainFormat.put()));
    wil::com_ptr<IDWriteTextLayout> plainLabel;
    THROW_IF_FAILED(write->CreateTextLayout(L"Save", 4u, plainFormat.get(), 200.f, 200.f, plainLabel.put()));
    DWRITE_TEXT_METRICS plainMetrics{};
    THROW_IF_FAILED(plainLabel->GetMetrics(&plainMetrics));
    Require(plan->edges[1u].label.width > plainMetrics.widthIncludingTrailingWhitespace + 10.0,
            "numbered label reserves the independently shaped message plus readable prefix width");
    const auto width  = static_cast<UINT>(std::ceil(plan->extent.width));
    const auto height = static_cast<UINT>(std::ceil(plan->extent.height));
    Require(width < 2048u && height < 1024u, "small sequence fixture has bounded raster storage");
    const auto stride = width * 4u;
    for (const bool dark : {false, true})
    {
        wil::com_ptr<IWICBitmap> bitmap;
        THROW_IF_FAILED(imaging->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bitmap.put()));
        wil::com_ptr<ID2D1RenderTarget> target;
        const auto properties = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.f, 96.f);
        THROW_IF_FAILED(drawing->CreateWicBitmapRenderTarget(bitmap.get(), properties, target.put()));
        target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        wil::com_ptr<ID2D1SolidColorBrush> text, stroke, fill;
        THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(dark ? D2D1::ColorF::White : D2D1::ColorF::Black), text.put()));
        THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Blue), stroke.put()));
        THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(dark ? D2D1::ColorF::Black : D2D1::ColorF::White), fill.put()));
        const auto before = calls->layouts;
        for (unsigned frame = 0u; frame < 3u; ++frame)
        {
            target->BeginDraw();
            target->Clear(D2D1::ColorF(dark ? D2D1::ColorF::Black : D2D1::ColorF::White));
            Require(prepared.Draw(target.get(), text.get(), stroke.get(), fill.get(), {}), "warm sequence paint accepts caller-owned targets");
            THROW_IF_FAILED(target->EndDraw());
        }
        Require(calls->layouts == before && ! prepared.Pending(), "warm light/dark frames create no SDK label layouts or preparation work");
        std::vector<BYTE> pixels(stride * height);
        THROW_IF_FAILED(bitmap->CopyPixels(nullptr, stride, static_cast<UINT>(pixels.size()), pixels.data()));
        const auto inkNear = [&](double x, double y, bool blue)
        {
            for (int dy = -2; dy <= 2; ++dy)
                for (int dx = -2; dx <= 2; ++dx)
                {
                    const auto px = static_cast<int>(x) + dx, py = static_cast<int>(y) + dy;
                    if (px < 0 || py < 0 || px >= static_cast<int>(width) || py >= static_cast<int>(height))
                        continue;
                    const auto offset = static_cast<std::size_t>(py) * stride + static_cast<std::size_t>(px) * 4u;
                    if (blue ? pixels[offset] > 150u && pixels[offset + 1u] < 100u && pixels[offset + 2u] < 100u
                             : (dark ? pixels[offset + 2u] >= 128u : pixels[offset + 2u] < 128u && pixels[offset] < 128u))
                        return true;
                }
            return false;
        };
        const auto& actor = plan->nodes[0u].bounds;
        const auto center = actor.x + actor.width / 2.0;
        Require(inkNear(center - 6.0, actor.y + 10.0, false) && inkNear(center - 10.0, actor.y + 21.0, false) && inkNear(center + 9.0, actor.y + 37.0, false),
                "actor head, arms and legs have actual foreground pixels in light and dark presentation");
        for (const auto index : {0u, 2u, 4u})
        {
            const auto& note = plan->edges[index];
            Require(inkNear((note.path[0u].x + note.path[1u].x) / 2.0, note.path[0u].y, true) &&
                        inkNear(note.path[1u].x, (note.path[0u].y + note.path[1u].y) / 2.0, true),
                    "left, spanning and right notes paint their padded frames");
        }
        for (const auto index : {1u, 3u})
        {
            const auto& message = plan->edges[index];
            Require(! message.hasArrow && ! inkNear(message.path[3u].x - (index == 1u ? 5.0 : -5.0), message.path[3u].y + 4.0, true),
                    "plain solid and dotted message endpoints have no painted arrowhead");
        }
        const auto& numbered = plan->edges[1u].label;
        bool prefixInk{};
        for (double y = numbered.y + 2.0; y < numbered.y + numbered.height - 2.0; y += 2.0)
            prefixInk = prefixInk || inkNear(numbered.x + 5.0, y, false);
        Require(prefixInk, "derived message numbering has actual foreground pixels in the reserved prefix region");
    }
    const auto generation = prepared.Generation();
    prepared.Begin(calls.Get(), drawing.get(), graph, options, {1u, 1u});
    Require(! prepared.Pending() && prepared.Generation() == generation && calls->layouts == 8u, "identical extended sequence reuses resources");
    options.fontSizeDip = 20.f;
    prepared.Begin(calls.Get(), drawing.get(), graph, options, {2u, 1u});
    prepared.Advance({1u, 3u});
    prepared.Cancel();
    Require(prepared.Ready() && prepared.Geometry() == plan && prepared.Generation() == generation,
            "cancellation preserves the last complete actor/note publication");
    prepared.Invalidate();
    Require(! prepared.Ready(), "resource invalidation prevents stale sequence drawing");
    prepared.Clear();
    Require(! prepared.Geometry() && ! prepared.Pending(), "clear retires actor, note and number resources");
}
void TestRichSemanticGeometryAtomicNavigationAndCancellation()
{
    RichSemanticTests::Run(RichSemanticGeometryTests::AtomicNavigationAndCancellation);
}
void TestRichSemanticGeometrySourceCaretSites()
{
    RichSemanticTests::Run(RichSemanticGeometryTests::SourceCaretSites);
}
void TestRichSemanticGeometryHangingMarkersLinksAndHtml()
{
    RichSemanticTests::Run(RichSemanticGeometryTests::HangingMarkersLinksAndHtml);
}
void TestRichSemanticGeometryLinkRasterOracle()
{
    RichSemanticTests::Run(RichSemanticGeometryTests::LinkRasterOracle);
    RichSemanticTests::Run(RichSemanticGeometryTests::DiagramPaletteTargetReplacement);
    RichSemanticTests::Run(RichSemanticGeometryTests::DiagramLabelWidthReflow);
    RichSemanticTests::Run(RichSemanticGeometryTests::HtmlBlockAlignment);
    RichSemanticTests::Run([] { RichSemanticGeometryTests::HtmlScripts(); });
#if DXUI_ENABLE_DIAGNOSTICS
    RichSemanticTests::Run(RichSemanticGeometryTests::MathWidthReflowAndTargetReplacement);
#endif
}
#if DXUI_ENABLE_DIAGNOSTICS
// W2.3: prepared formulas, diagrams, SVG rasters and image uploads carry across edits by content, equal a fresh preparation
// and are released at publication.
void TestRichSvgStripsFollowTheTurnBudget()
{
    RichSemanticTests::Run(RichSvgStripTests::StripsFollowTheTurnBudget);
}
void TestRichSemanticGeometryReuseAcrossEdits()
{
    RichSemanticTests::Run(RichReuseAcrossEditsTests::CarryAcrossEdits);
}
// W2.3 on the native window host: a device loss between two edits carries no GPU-bound object (the resource generation
// changes), and the next edit carries every object again. This is not the negative control of the epoch guard: the new
// device context has a different address, so the target check alone would also refuse the carry. That control is the
// "resource generation" row of RichReuseAcrossEditsTests::CarryAcrossEdits, which changes only the epoch.
void TestRichSemanticNativeCarryAcrossDeviceLoss()
{
    using namespace DxUi::RichText;
    RichSemanticTests::Run([]
    {
        const RichReuseAcrossEditsTests::Pictures pictures;
        AttachedHostWindow window;
        auto owned   = std::make_unique<DxUi::RichTextEditor>(RichReuseAcrossEditsTests::Source());
        auto* editor = owned.get();
        editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
        editor->SetMarkdownRenderingEnabled(true);
        editor->SetDocumentFilePath(L"C:\\fixture\\objects.md"); // resolves relative image sources; never opened
        editor->SetSvgImagesEnabled(true);
        window.Host().SetRoot(std::move(owned));
        const auto scale = window.Host().GetDpi() / 96.f;
        Require(
            SetWindowPos(
                window.Hwnd(), nullptr, 0, 0, static_cast<int>(640.f * scale), static_cast<int>(900.f * scale), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) !=
                FALSE,
            "native carry fixture has a stable DIP viewport");
        ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
        window.PumpMessages();
        const auto prepare = [&]
        {
            Require(PrepareNativeContentForTests(window.Host()), "prepare the native carry fixture");
            std::vector<RichImageRequest> requests;
            editor->TakePendingImageRequests(requests);
            for (const auto& request : requests)
                static_cast<void>(editor->CompleteImageRequest(request, request.Source().ends_with(L".svg") ? pictures.vector : pictures.raster));
            if (! requests.empty())
                Require(PrepareNativeContentForTests(window.Host()), "prepare the native carry fixture with completed images");
        };
        const auto edit = [&]
        {
            const DxUi::Detail::WorkCounterScope scope;
            const auto text = editor->GetText();
            const auto at   = text.find(L"Intro paragraph") + 15u;
            editor->SetSelection({at, at});
            Require(editor->ReplaceSelection(L"x"), "native carry fixture prose edit");
            prepare();
            return RichReuseAcrossEditsTests::Measure(scope);
        };
        prepare();
        prepare();
        auto work = edit();
        Require(work.None(), "a prose edit carries every prepared object on the native host");
        window.Host().DebugSimulateDeviceLoss();
        work = edit();
        std::cout << "  native edit after device loss: maths " << work.maths << ", diagrams " << work.diagrams << ", SVG rasterizations " << work.svgs
                  << ", upload bytes " << work.uploadBytes << '\n';
        Require(work.maths == 3u && work.diagrams == 1u && work.svgs >= 1u && work.uploadBytes > 0u,
                "after a device loss every formula, diagram, SVG raster and image is prepared again on the new device");
        std::vector<RichImageRequest> requests;
        editor->TakePendingImageRequests(requests);
        Require(requests.empty(), "device recovery re-uploads held pixels without asking the application again");
        work = edit();
        Require(work.None(), "the next edit after device recovery carries every object again");
    });
}
#endif
void TestRichSemanticGeometryTaskCheckboxAlignment()
{
    RichSemanticTests::Run(RichSemanticGeometryTests::TaskCheckboxAlignment);
}
void TestRichSemanticGeometryLiteralFootnoteBlockCaretSites()
{
    RichSemanticTests::Run(RichSemanticGeometryTests::LiteralFootnoteBlockCaretSites);
}
void TestRichSemanticGeometryReorderedFootnoteCaretSitesAndSourceLines()
{
    RichSemanticTests::Run(RichSemanticGeometryTests::ReorderedFootnoteCaretSitesAndSourceLines);
}
void TestRichSemanticNativeTaskCheckboxAlignment()
{
    AttachedHostWindow window;
    RichSemanticTests::Run([&]
    {
        RichSemanticEditorTests::TaskCheckboxAlignment(window.Host(),
                                                       [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare native task checkbox alignment"); });
    });
}
void TestRichSemanticNativeSourceCaretSites()
{
    AttachedHostWindow window;
    RichSemanticTests::Run([&]
    {
        RichSemanticEditorTests::SourceCaretSites(window.Host(),
                                                  [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare native source caret sites"); });
    });
}
void TestRichSemanticNativeHangingMarkersLinksAndHtml()
{
    AttachedHostWindow window;
    RichSemanticTests::Run([&]
    {
        RichSemanticEditorTests::HangingMarkersLinksAndHtml(
            window.Host(), [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare native hanging markers and HTML"); });
    });
}
// The callout whose body is unsupported inline HTML (W7.1 fuzz finding) renders in both presentations and both profiles
// that parse it: native preparation settles, publishes the same semantic display a fresh build gives, and places a caret
// in the literal body.
void TestRichSemanticCalloutLiteralHtmlRenders()
{
    using namespace DxUi::RichText;
    AttachedHostWindow window;
    RichSemanticTests::Run([&]
    {
        for (const std::wstring_view source : {L">[!tip]\n<s>", L"> [!note] Title\n> <s>\n", L">[!tip]-\n<s>", L">[!tip]\r\n<b>\r\n"})
            for (const auto profile : {MarkdownProfile::RichMarkdown, MarkdownProfile::Gfm029})
                for (const auto presentation : {MarkdownPresentationStyle::Default, MarkdownPresentationStyle::Subtle})
                {
                    auto root    = std::make_unique<RichSemanticEditorTests::DirectPrepareRichTextEditor>(std::wstring(source));
                    auto* editor = root.get();
                    editor->SetBounds(D2D1::RectF(0.f, 0.f, 420.f, 200.f));
                    editor->SetMarkdownAnalysisProfile(profile);
                    editor->SetMarkdownRenderingEnabled(true);
                    auto appearance                 = editor->GetAppearance();
                    appearance.markdownPresentation = presentation;
                    editor->SetAppearance(appearance);
                    window.Host().SetRoot(std::move(root));
                    Require(RichSemanticEditorTests::PrepareUntilSettled(*editor, window.Host()) == S_OK, "the callout literal body prepares natively");
                    const auto document = editor->GetAcknowledgedSemanticDocument(window.Host());
                    Require(document && editor->DebugGetState().layoutReady, "the callout literal body publishes semantic geometry");
                    Require(document->Map().Display() == RichSemanticDocumentTests::Build(source, profile)->Map().Display(),
                            "the rendered semantic display equals a fresh build");
                    const auto body = source.find(L'<');
                    Require(editor->TryGetTextInputCaretRect(window.Host(), body).has_value(), "the literal body has caret geometry");
                    Require(PrepareNativeContentForTests(window.Host()), "the callout literal body paints");
                }
    });
}
// W7.1 review: semantic geometry pairs previous boxes without an identity map. More than 64 inserted or deleted boxes,
// and a block moved far away, must still reuse the unchanged paragraphs' layouts (the block pairing realigns the cursor).
void TestRichSemanticGeometryReuseAcrossLargeEdits()
{
    using namespace DxUi::RichText;
    RichSemanticTests::Run([&]
    {
        const auto factory   = RichSemanticGeometryTests::Factory();
        const auto paragraph = [](std::size_t index) { return std::format(L"Paragraph {} with plain text.\n\n", index); };
        std::wstring base;
        for (std::size_t index = 0u; index < 200u; ++index)
            base += paragraph(index);
        struct Edit
        {
            const char* name;
            std::wstring text;
            std::size_t minimumReused;
        };
        std::wstring inserted;
        for (std::size_t index = 0u; index < 100u; ++index)
            inserted += std::format(L"New {} paragraph.\n\n", index);
        std::wstring moved = base;
        const auto block   = paragraph(10u);
        moved.erase(moved.find(block), block.size());
        moved.insert(moved.find(paragraph(190u)) + paragraph(190u).size(), block);
        std::wstring deleted = base;
        deleted.erase(deleted.find(paragraph(50u)), deleted.find(paragraph(150u)) - deleted.find(paragraph(50u)));
        const Edit edits[] = {
            {"100 paragraphs inserted first", inserted + base, 200u},
            {"100 paragraphs inserted in the middle", base.substr(0u, base.find(paragraph(100u))) + inserted + base.substr(base.find(paragraph(100u))), 200u},
            {"100 paragraphs deleted", deleted, 99u}, // The paragraph after the cut starts inside the edit envelope.
            // A move is one edit envelope from the old to the new position: the parser gives every paragraph inside it a new
            // identity (as before W7.1), so only the 19 paragraphs outside the envelope can keep their layouts.
            {"a paragraph moved 180 blocks later", moved, 19u}};
        for (const auto& edit : edits)
        {
            MarkdownParser parser;
            SemanticBuilder builder;
            Detail::PreparedSemanticGeometry geometry;
            LayoutOptions options;
            options.widthDip       = 360.0f;
            std::uint64_t revision = 1u;
            const auto prepare     = [&](const std::wstring& text)
            {
                parser.Begin(text, revision++, MarkdownProfile::RichMarkdown);
                while (parser.HasPendingPreparation())
                    parser.Advance(1u << 20u);
                builder.Begin(parser.Published());
                while (builder.HasPendingPreparation())
                    builder.Advance(1u << 20u);
                geometry.Begin(factory.get(), builder.Published(), options);
                RichSemanticGeometryTests::Complete(geometry);
            };
            prepare(base);
            prepare(edit.text);
            std::cout << "  geometry reuse, " << edit.name << ": " << geometry.ReusedBoxCount() << " of " << geometry.BoxCount() << " boxes reused\n";
            Require(geometry.ReusedBoxCount() >= edit.minimumReused, "unchanged paragraphs keep their layouts across a large edit");
        }
    });
}
void TestRichSemanticNativeRetainedRendering()
{
    AttachedHostWindow window;
    RichSemanticTests::Run([&]
    { RichSemanticEditorTests::Rendering(window.Host(), [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare native semantic rendering"); }); });
}
void TestRichSemanticNativeRenderingAdmissionFallback()
{
    AttachedHostWindow window;
    RichSemanticTests::Run([&]
    {
        RichSemanticEditorTests::RenderingAdmissionFallback(window.Host(),
                                                            [&]
        { Require(PrepareNativeContentForTests(window.Host()), "prepare native semantic admission fallback"); },
                                                            [&](UINT dpi)
        {
            bool handled{};
            static_cast<void>(window.Host().HandleMessage(window.Hwnd(), WM_DPICHANGED, MAKEWPARAM(dpi, dpi), 0, handled));
            Require(handled && PrepareNativeContentForTests(window.Host()), "prepare native fallback at changed DPI");
        });
    });
}
void TestRichSemanticNativePaperReferenceText()
{
    AttachedHostWindow window;
    RichSemanticTests::Run([&] {
        RichSemanticEditorTests::PaperReferenceText(window.Host(),
                                                    [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare native paper heading"); });
    });
}
void TestRichSemanticNativePaperCitationStyles()
{
    AttachedHostWindow window;
    RichSemanticTests::Run([&]
    {
        RichSemanticEditorTests::PaperCitationStyles(window.Host(),
                                                     [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare native paper heading"); });
    });
}
void TestRichSemanticNativePaperReferenceOrder()
{
    AttachedHostWindow window;
    RichSemanticTests::Run([&]
    {
        RichSemanticEditorTests::PaperReferenceOrder(window.Host(),
                                                     [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare native paper heading"); });
    });
}
void TestRichSemanticNativePaperHeadingChangeRetriesSemantics()
{
    AttachedHostWindow window;
    RichSemanticTests::Run([&]
    {
        RichSemanticEditorTests::PaperHeadingChangeRetriesSemantics(
            window.Host(), [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare native paper heading"); });
    });
}
void TestRichSemanticScriptColorTargetCapability()
{
    RichSemanticTests::Run([] { RichSemanticGeometryTests::ScriptColorTargetCapability(); });
}
} // namespace
void TestRichSemanticImagePlaceholderParagraphDirection()
{
    RichSemanticTests::Run(RichSemanticGeometryTests::ImagePlaceholderParagraphDirection);
}
void RunRichSemanticGeometryTests()
{
    DXUI_RUN_TEST(TestRichSvgStripsFollowTheTurnBudget);
    DXUI_RUN_TEST(TestRichSemanticImagePlaceholderParagraphDirection);
    DXUI_RUN_TEST(TestRichPaperNativeColumnCaretAndSelection);
    DXUI_RUN_TEST(TestRichPaperNativeLineSpacingAndJustification);
    DXUI_RUN_TEST(TestRichPaperGeneratedBibliographyReprepares);
    DXUI_RUN_TEST(TestRichPaperVisibleCodeUsesPageViewport);
    DXUI_RUN_TEST(TestRichPaperWideQuoteInsets);
    DXUI_RUN_TEST(TestPaperFlowWideBandStartsBelowBothColumns);
    DXUI_RUN_TEST(TestRichPaperCalloutBottomEdgeFollowsItsLastLine);
    DXUI_RUN_TEST(TestRichPaperOutlinesRefuseAnUnusableViewport);
#if DXUI_ENABLE_DIAGNOSTICS
    DXUI_RUN_TEST(TestRichSemanticNativeTitleTooltips);
    DXUI_RUN_TEST(TestRichHoverIndexNativeGate);
    DXUI_RUN_TEST(TestRichHoverIndexNativeStaleness);
#endif
    DXUI_RUN_TEST(TestRichHoverIndexMatchesFullScan);
    DXUI_RUN_TEST(TestRichSemanticNativeObjectFailureContainment);
    DXUI_RUN_TEST(TestRichSemanticNativeFallbackSyntaxOwnership);
    DXUI_RUN_TEST(TestRichSemanticScriptColorTargetCapability);
    DXUI_RUN_TEST(TestRichSemanticNativeObjectSharedContract);
    DXUI_RUN_TEST(TestRichSemanticInlineBoundaryErase);
    DXUI_RUN_TEST(TestRichSemanticNativeMathCaretMetrics);
    DXUI_RUN_TEST(TestRichSemanticMixedMathGeometry);
    DXUI_RUN_TEST(TestRichSemanticNativeMathAndBroaderDiagrams);
    DXUI_RUN_TEST(TestRichSemanticGeometryParagraphsTablesAndSourceRanges);
    DXUI_RUN_TEST(TestRichSemanticGeometryMarkdownSubtlePresentation);
    DXUI_RUN_TEST(TestRichSemanticQuoteInsets);
    DXUI_RUN_TEST(TestRichSemanticInsetsAndCompletedTasks);
    DXUI_RUN_TEST(TestRichSemanticCodeChromeUsesReadableTextInk);
    DXUI_RUN_TEST(TestNativeSequenceExtensionsRasterAndResources);
    DXUI_RUN_TEST(TestNativeDiagramLabelBrushRetirement);
    DXUI_RUN_TEST(TestNativeDiagramOmitsCodeBackdrop);
    DXUI_RUN_TEST(TestNativeFlowchartFeedbackCorridors);
    DXUI_RUN_TEST(TestNativeStateAndClassRoutingSamples);
    DXUI_RUN_TEST(TestNativeFileOperationDiagrams);
    DXUI_RUN_TEST(TestNativeDiagramCentersWrappedLabels);
    DXUI_RUN_TEST(TestNativeDiagramLabelBackdrops);
    DXUI_RUN_TEST(TestRichSemanticDocumentHeadingMarginsAndIndentation);
    DXUI_RUN_TEST(TestRichSemanticGeometryAtomicNavigationAndCancellation);
    DXUI_RUN_TEST(TestRichSemanticGeometrySourceCaretSites);
    DXUI_RUN_TEST(TestRichSemanticGeometryHangingMarkersLinksAndHtml);
    DXUI_RUN_TEST(TestRichSemanticGeometryLinkRasterOracle);
    DXUI_RUN_TEST(TestRichSemanticGeometryTaskCheckboxAlignment);
    DXUI_RUN_TEST(TestRichSemanticGeometryLiteralFootnoteBlockCaretSites);
    DXUI_RUN_TEST(TestRichSemanticGeometryReorderedFootnoteCaretSitesAndSourceLines);
    DXUI_RUN_TEST(TestRichSemanticNativeTaskCheckboxAlignment);
    DXUI_RUN_TEST(TestRichSemanticNativeSourceCaretSites);
    DXUI_RUN_TEST(TestRichSemanticNativeHangingMarkersLinksAndHtml);
    DXUI_RUN_TEST(TestRichSemanticCalloutLiteralHtmlRenders);
    DXUI_RUN_TEST(TestRichSemanticGeometryReuseAcrossLargeEdits);
#if DXUI_ENABLE_DIAGNOSTICS
    DXUI_RUN_TEST(TestRichSemanticGeometryReuseAcrossEdits);
    DXUI_RUN_TEST(TestRichSemanticNativeCarryAcrossDeviceLoss);
#endif
    DXUI_RUN_TEST(TestRichSemanticNativeRetainedRendering);
    DXUI_RUN_TEST(TestRichSemanticNativeRenderingAdmissionFallback);
    DXUI_RUN_TEST(TestRichSemanticNativePaperReferenceText);
    DXUI_RUN_TEST(TestRichSemanticNativePaperCitationStyles);
    DXUI_RUN_TEST(TestRichSemanticNativePaperReferenceOrder);
    DXUI_RUN_TEST(TestRichSemanticNativePaperHeadingChangeRetriesSemantics);
}
