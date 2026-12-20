#pragma once
#include "Controls/DxUi.NativeColorPalette.h"
#include "Controls/DxUi.PaintIndex.h"
#include "Controls/DxUi.PreparedLayoutAccess.h"
#include "Controls/DxUi.PreparedMath.h"
#include "Controls/DxUi.RichImageResources.h"
#include "Controls/DxUi.RichSemanticGeometry.h"
#include "Controls/DxUi.SemanticExtensions.h"
#include "GraphicsFixture.h"
#include "Support.Tests.RichSemanticDocument.h"
#include <cmath>
#include <d2d1_3.h>
#include <dwrite_2.h>
#include <iostream>
#include <limits>
#include <span>
#include <type_traits>
#include <wil/resource.h>
#include <wil/result.h>
#include <wincodec.h>

namespace RichSemanticGeometryTests
{
using namespace DxUi::RichText;
using DxUi::RichText::Detail::PreparedSemanticGeometry;
using DxUi::RichText::Detail::SourceCaretHit;
using RichSemanticTests::Check;
inline wil::com_ptr<IDWriteFactory> Factory()
{
    wil::com_ptr<IDWriteFactory> result;
    THROW_IF_FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(result.put())));
    return result;
}
inline void Complete(PreparedSemanticGeometry& geometry, std::size_t* layoutCalls = nullptr)
{
    std::size_t steps = 0u;
    while (geometry.Pending())
    {
        const auto result = geometry.Advance({1u, 3u});
        if (layoutCalls)
            *layoutCalls += result.layoutsPrepared;
        Check(result.layoutsPrepared <= 1u && result.blockSteps <= 3u, "semantic geometry respects independent SDK/event budgets");
        Check(++steps < 100000u, "semantic geometry finishes its bounded staging graph");
    }
    Check(geometry.Ready(), "semantic geometry publishes one complete ready state");
}
inline void ReorderedFootnoteCaretSitesAndSourceLines()
{
    auto factory                    = Factory();
    const std::wstring_view cases[] = {
        L"[^z]: Z body\n[^a]: A first\n\n    A second\n\nmain[^a] then[^z].\n",
        L"[^n]:\n\nmain[^n]\n",
        L"main[^n]\r\n\r\n[^n]: first\r\n\r\n    second\r\n",
        L"[^n]:\n    | h | other |\n    | --- | --- |\n    | x |\n\nmain[^n]\n",
    };
    for (const auto source : cases)
    {
        const auto document = RichSemanticDocumentTests::Build(source, MarkdownProfile::RichMarkdown);
        PreparedSemanticGeometry geometry;
        LayoutOptions options;
        options.widthDip = 360.0f;
        geometry.Begin(factory.get(), document, options);
        std::size_t turns{};
        while (geometry.Pending())
        {
            const auto step = geometry.Advance({1u, 1u});
            Check(step.blockSteps <= 1u && step.layoutsPrepared <= 1u && ++turns < 20000u,
                  "footnote sorting/indexing yields between declared owner events and SDK calls");
        }
        Check(geometry.Ready(), "reordered footnotes publish complete native geometry");
        std::size_t raw{};
        for (const auto& line : geometry.SourceLines())
        {
            Check(line.first == raw && line.second >= line.first && line.second <= source.size() && IsEditBoundary(source, line.first) &&
                      IsEditBoundary(source, line.second),
                  "source visual line units stay an ordered raw-source partition after footer reordering");
            raw = line.second;
        }
        Check(raw == source.size() && geometry.SourceLines().back() == std::pair{source.size(), source.size()},
              "reordered source lines include the exact source extent and one trailing EOF unit");
        if (source == cases[0u])
        {
            const std::pair<std::size_t, std::size_t> expected[] = {{0u, 13u}, {13u, 27u}, {27u, 28u}, {28u, 41u}, {41u, 42u}, {42u, 61u}, {61u, 61u}};
            Check(std::ranges::equal(geometry.SourceLines(), expected), "adjacent reordered definition lines retain their own exact original newline units");
        }
        const auto main      = source.find(L"main");
        const auto mainCaret = geometry.SourceCaret(main);
        for (const auto& note : document->Syntax()->Footnotes())
            if (note.ordinal && document->Syntax()->Nodes()[note.definition].block.source.last == source.size())
                Check(geometry.SourceCaret(source.size()).y > mainCaret.y,
                      "a trailing source EOF site follows its owning footer rather than the main-text segment");
        for (std::size_t i = 0u; i < document->Elements().size(); ++i)
            if (document->Elements()[i].role == SemanticRole::Footnote)
            {
                const auto bounds = geometry.ElementBounds(i);
                Check(bounds && bounds->top > mainCaret.y, "used definitions appear below main text regardless of their source position");
            }
        for (const auto needle : {L"Z body", L"A first", L"A second", L"second", L"x"})
        {
            const auto at = source.find(needle);
            if (at == std::wstring_view::npos)
                continue;
            const auto caret = geometry.SourceCaret(at);
            const auto hit   = geometry.HitTestSource(caret.x, caret.y + caret.height * .5f);
            Check(hit.position == at, "footer body hit testing returns the exact earlier raw source ACP");
        }
        for (const auto& empty : document->Syntax()->EmptyLines())
        {
            auto owner = empty.owner;
            while (owner != MarkdownNoNode && document->Syntax()->Nodes()[owner].block.kind != MarkdownBlockKind::FootnoteDefinition)
                owner = document->Syntax()->Nodes()[owner].parent;
            if (owner == MarkdownNoNode)
                continue;
            const auto caret = geometry.SourceCaret(empty.insertion);
            Check(caret.y > mainCaret.y, "definition-only and internal blank caret sites follow their footer instead of source-order main text");
        }
        const auto ranges = geometry.SourceRange({0u, source.size()});
        Check(! ranges.empty(), "whole-source selection paints reordered real text without owning generated backlinks");
    }
    {
        constexpr std::wstring_view source = L"[^n]: note\n\nmain[^n]\n";
        const auto document                = RichSemanticDocumentTests::Build(source, MarkdownProfile::RichMarkdown);
        PreparedSemanticGeometry geometry;
        LayoutOptions options;
        options.widthDip = 360.0f;
        geometry.Begin(factory.get(), document, options);
        Complete(geometry);
        const auto main = source.find(L"main"), note = source.find(L"note");
        auto forward       = SourceCaretHit{main + 4u, MarkdownNoNode};
        bool enteredFooter = false;
        for (unsigned step = 0u; step != 32u; ++step)
        {
            const auto next = geometry.StepSource(forward.position, forward.site, true);
            if (next.position == forward.position && next.site == forward.site)
                break;
            forward = next;
            if (forward.position >= note && forward.position < note + 4u)
            {
                enteredFooter = true;
                break;
            }
        }
        Check(enteredFooter, "Right enters a visually later footnote whose source occurs before main text");
        auto backward    = SourceCaretHit{note, MarkdownNoNode};
        bool enteredMain = false;
        for (unsigned step = 0u; step != 32u; ++step)
        {
            const auto next = geometry.StepSource(backward.position, backward.site, false);
            if (next.position == backward.position && next.site == backward.site)
                break;
            backward = next;
            if (backward.position >= main && backward.position <= source.size())
            {
                enteredMain = true;
                break;
            }
        }
        Check(enteredMain, "Left from the footer returns to visually earlier main text at a later raw source offset");
    }
    const auto atomic = RichSemanticDocumentTests::Build(L"![a very long image alternative that wraps over many SDK lines](local)\n");
    PreparedSemanticGeometry wrapped;
    LayoutOptions narrow;
    narrow.widthDip = 36.0f;
    wrapped.Begin(factory.get(), atomic, narrow);
    Complete(wrapped);
    const auto end                                          = atomic->Map().SourceLength();
    const std::pair<std::size_t, std::size_t> atomicLines[] = {{0u, end}, {end, end}};
    Check(std::ranges::equal(wrapped.SourceLines(), atomicLines), "a wrapped atomic alternative and its EOL own one raw line without an EOL-only duplicate");
    std::optional<float> footerTextEdge;
    for (const auto source : {L"[^n]: note\n\nmain[^n]\n",
                              L"- [^n]: note\n\nmain[^n]\n",
                              L"> [^n]: note\n\nmain[^n]\n",
                              L"> - [^n]: note\n\nmain[^n]\n",
                              L"- outer\n  [^n]: note\n\nmain[^n]\n"})
    {
        const auto footer = RichSemanticDocumentTests::Build(source, MarkdownProfile::RichMarkdown);
        PreparedSemanticGeometry relocated;
        LayoutOptions options;
        options.widthDip = 360.0f;
        relocated.Begin(factory.get(), footer, options);
        Complete(relocated);
        const auto caret = relocated.SourceCaret(std::wstring_view(source).find(L"note"));
        if (! footerTextEdge)
            footerTextEdge = caret.x;
        Check(std::abs(caret.x - *footerTextEdge) < .01f, "a root footer excludes its former outside list/quote gutter while preserving its own body geometry");
    }
}
inline void LiteralFootnoteBlockCaretSites()
{
    auto factory = Factory();
    for (const bool trailing : {false, true})
    {
        std::wstring source = L"[^n]: first\n\n    second";
        if (trailing)
            source += L'\n';
        const auto document = RichSemanticDocumentTests::Build(source, MarkdownProfile::RichMarkdown);
        PreparedSemanticGeometry geometry;
        LayoutOptions options;
        options.widthDip = 480.0f;
        geometry.Begin(factory.get(), document, options);
        Complete(geometry);
        Check(geometry.BoxCount() == (trailing ? 2u : 1u), "literal note child blank trivia cannot create duplicate visual boxes");
        const auto at    = source.find(L"second");
        const auto caret = geometry.SourceCaret(at);
        const auto hit   = geometry.HitTestSource(caret.x, caret.y + caret.height * .5f);
        Check(hit.position == at, "literal note body caret retains its raw indented source ACP");
    }
    const auto manyBlankSource = L"[^n]: first\n" + std::wstring(1024u, L'\n') + L"    second";
    const auto manyBlank       = RichSemanticDocumentTests::Build(manyBlankSource, MarkdownProfile::RichMarkdown);
    PreparedSemanticGeometry geometry;
    LayoutOptions options;
    options.widthDip = 480.0f;
    geometry.Begin(factory.get(), manyBlank, options);
    std::size_t turns{};
    while (geometry.Pending())
    {
        const auto result = geometry.Advance({1u, 1u});
        Check(result.blockSteps <= 1u && result.layoutsPrepared <= 1u, "literal blank-body preparation yields under an independent one-event/one-SDK budget");
        Check(++turns < 20000u, "large literal blank body completes without spinning an idle owner");
    }
    Check(geometry.Ready() && geometry.BoxCount() == 1u && geometry.SourceLines().size() == 1026u,
          "many literal note blank lines remain real source lines without creating duplicate layout boxes");
}
template <typename Observe = std::nullptr_t> inline void ScriptColorTargetCapability(Observe observe = nullptr)
{
    const auto initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(initialized) && initialized != RPC_E_CHANGED_MODE)
        THROW_IF_FAILED(initialized);
    const auto apartment = wil::scope_exit([&]() noexcept
    {
        if (SUCCEEDED(initialized))
            CoUninitialize();
    });
#if DXUI_ENABLE_DIAGNOSTICS
    const auto previousQueries               = Detail::testRichScriptColorTargetQueries;
    const auto previousFailure               = Detail::testRichScriptColorTargetFailure;
    const auto restore                       = wil::scope_exit([=]() noexcept
    {
        Detail::testRichScriptColorTargetQueries = previousQueries;
        Detail::testRichScriptColorTargetFailure = previousFailure;
    });
    Detail::testRichScriptColorTargetQueries = 0u;
    Detail::testRichScriptColorTargetFailure = S_OK;
#endif
    GraphicsFixture graphics;
    THROW_IF_FAILED(graphics.Create());
    wil::com_ptr<ID2D1Factory1> drawing;
    THROW_IF_FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_PPV_ARGS(drawing.put())));
    wil::com_ptr<IDXGIDevice> dxgi;
    THROW_IF_FAILED(graphics.device.query_to(dxgi.put()));
    wil::com_ptr<ID2D1Device> device;
    THROW_IF_FAILED(drawing->CreateDevice(dxgi.get(), device.put()));
    wil::com_ptr<ID2D1DeviceContext> target;
    THROW_IF_FAILED(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, target.put()));
    wil::com_ptr<ID2D1DeviceContext7> colorTarget;
    THROW_IF_FAILED(target->QueryInterface(IID_PPV_ARGS(colorTarget.put())));
    wil::com_ptr<IDXGISurface> surface;
    THROW_IF_FAILED(graphics.target.query_to(surface.put()));
    wil::com_ptr<ID2D1Bitmap1> targetBitmap;
    const auto properties = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                                    D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    THROW_IF_FAILED(target->CreateBitmapFromDxgiSurface(surface.get(), &properties, targetBitmap.put()));
    target->SetTarget(targetBitmap.get());
    auto factory              = Factory();
    const std::wstring source = L"A^2^ \U0001f600\n\nB~3~ \U0001f600\n\n<p>C<sup>4</sup> \U0001f600</p>\n\n**tail**\n";
    const auto document       = RichSemanticDocumentTests::Build(source, MarkdownProfile::RichMarkdown);
    Check(document->Syntax()->Source() == source && document->Map().Display().find(L"A2 \U0001f600") != std::wstring_view::npos &&
              document->Map().Display().find(L"B3 \U0001f600") != std::wstring_view::npos &&
              document->Map().Display().find(L"C4 \U0001f600") != std::wstring_view::npos,
          "three independently specified Markdown/HTML script paragraphs retain emoji and exact source");
    LayoutOptions options;
    options.widthDip    = 400.f;
    options.fontSizeDip = 18.f;
    PreparedSemanticGeometry geometry;
    geometry.Begin(factory.get(), document, options, drawing.get(), {}, {}, target.get());
    Complete(geometry);
    Check(geometry.RejectedNativeObjects().empty(), "a real color-capable target admits script paragraphs after staging raster retirement");
#if DXUI_ENABLE_DIAGNOSTICS
    Check(Detail::testRichScriptColorTargetQueries == 1u, "three script paragraphs query target capability once per preparation");
#endif
    geometry.Begin(factory.get(), document, options, drawing.get(), {}, {}, target.get());
    Check(! geometry.Pending() && geometry.Ready(), "an unchanged script publication needs no preparation");
    wil::com_ptr<ID2D1SolidColorBrush> ink;
    THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Black), ink.put()));
    target->BeginDraw();
    target->Clear(D2D1::ColorF(D2D1::ColorF::White));
    if constexpr (! std::is_same_v<Observe, std::nullptr_t>)
        observe(true);
    geometry.Draw(target.get(), ink.get(), ink.get(), {}, 0.f, 240.f);
    if constexpr (! std::is_same_v<Observe, std::nullptr_t>)
        observe(false);
    THROW_IF_FAILED(target->EndDraw());
    std::vector<uint8_t> pixels;
    THROW_IF_FAILED(graphics.Read(pixels));
    std::size_t colored{};
    for (std::size_t i = 0u; i + 3u < pixels.size(); i += 4u)
        if (std::max({pixels[i], pixels[i + 1u], pixels[i + 2u]}) - std::min({pixels[i], pixels[i + 1u], pixels[i + 2u]}) > 32)
            ++colored;
    Check(colored > 16u, "actual WARP pixels retain colored emoji beside prepared scripts");
#if DXUI_ENABLE_DIAGNOSTICS
    Check(Detail::testRichScriptColorTargetQueries == 1u, "unchanged preparation and warm drawing do not repeat the preparation capability query");
#endif
    const auto generation = geometry.Generation();
    auto changed          = options;
    changed.widthDip += 20.f;
    geometry.Begin(factory.get(), document, changed, drawing.get(), {}, {}, target.get());
    static_cast<void>(geometry.Advance({1u, 1u}));
    geometry.Cancel();
    Check(geometry.Ready() && geometry.Generation() == generation && geometry.Document().Syntax()->Source() == source,
          "cancelling a new script preparation retains the complete prior publication and exact source");
#if DXUI_ENABLE_DIAGNOSTICS
    Detail::testRichScriptColorTargetFailure = E_ACCESSDENIED;
    const auto beforeFailure                 = Detail::testRichScriptColorTargetQueries;
    geometry.Begin(factory.get(), document, changed, drawing.get(), {}, {}, target.get());
    const auto failed = geometry.Advance({1u, 1u});
    Check(failed.status == LayoutPreparationStatus::Failed && failed.result == E_ACCESSDENIED && geometry.Ready() && geometry.Generation() == generation &&
              Detail::testRichScriptColorTargetQueries == beforeFailure,
          "unexpected native query failure remains a checked HRESULT and preserves the prior publication");
    Detail::testRichScriptColorTargetFailure = S_OK;
#endif
    geometry.Begin(factory.get(), document, changed, drawing.get(), {}, {}, target.get());
    Complete(geometry);
    Check(geometry.RejectedNativeObjects().empty(), "a later supported preparation retries the unchanged script source");
    wil::com_ptr<IWICImagingFactory> imaging;
    THROW_IF_FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(imaging.put())));
    wil::com_ptr<IWICBitmap> bitmap;
    THROW_IF_FAILED(imaging->CreateBitmap(400u, 240u, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bitmap.put()));
    wil::com_ptr<ID2D1RenderTarget> wicTarget;
    THROW_IF_FAILED(drawing->CreateWicBitmapRenderTarget(bitmap.get(), D2D1::RenderTargetProperties(), wicTarget.put()));
    wil::com_ptr<ID2D1DeviceContext7> wicColor;
    const auto wicCapability = wicTarget->QueryInterface(IID_PPV_ARGS(wicColor.put()));
    Check(SUCCEEDED(wicCapability) || wicCapability == E_NOINTERFACE, "observe the actual WIC color capability without assuming a platform implementation");
    PreparedSemanticGeometry wicGeometry;
    wicGeometry.Begin(factory.get(), document, options, drawing.get(), {}, {}, wicTarget.get());
    std::size_t wicTurns{};
    while (wicGeometry.Pending())
        Check(wicGeometry.Advance({1u, 3u}).status != LayoutPreparationStatus::Failed && ++wicTurns < 10000u,
              "actual WIC target preparation finishes bounded work with its observed capability");
    Check(SUCCEEDED(wicCapability) ? wicGeometry.Ready() && wicGeometry.RejectedNativeObjects().empty()
                                   : ! wicGeometry.Ready() && wicGeometry.RejectedNativeObjects().size() == 3u,
          "actual WIC target admission follows its observed interface support");
    const auto requireFallback = [&](ID2D1RenderTarget* unsupported)
    {
        PreparedSemanticGeometry fallback;
        fallback.Begin(factory.get(), document, options, drawing.get(), {}, {}, unsupported);
        std::size_t turns{};
        while (fallback.Pending())
        {
            const auto step = fallback.Advance({1u, 3u});
            Check(step.status != LayoutPreparationStatus::Failed && ++turns < 10000u, "unsupported targets finish bounded checked preparation");
        }
        Check(! fallback.Ready() && fallback.RejectedNativeObjects().size() == 3u,
              "unavailable and absent targets reject only the three color/script paragraphs");
        for (const auto rejected : fallback.RejectedNativeObjects())
        {
            Check(rejected.element < document->Elements().size() && rejected.reason == Detail::NativeFallbackReason::Unsupported,
                  "a color fallback names an admitted semantic element and preserves its unsupported-target cause");
            const auto range = document->Elements()[rejected.element].source;
            Check(source.substr(range.first, range.last - range.first).find(L"\U0001f600") != std::wstring::npos,
                  "fallback ownership includes an original emoji paragraph rather than unrelated tail text");
        }
    };
#if DXUI_ENABLE_DIAGNOSTICS
    Detail::testRichScriptColorTargetFailure = E_NOINTERFACE;
    requireFallback(wicTarget.get());
    Detail::testRichScriptColorTargetFailure = S_OK;
#else
    if (wicCapability == E_NOINTERFACE)
        requireFallback(wicTarget.get());
#endif
    requireFallback(nullptr);
    const auto plainScripts = RichSemanticDocumentTests::Build(L"A^2^\n\nB~3~\n", MarkdownProfile::RichMarkdown);
    PreparedSemanticGeometry plain;
#if DXUI_ENABLE_DIAGNOSTICS
    Detail::testRichScriptColorTargetFailure = E_NOINTERFACE;
#endif
    plain.Begin(factory.get(), plainScripts, options, drawing.get(), {}, {}, wicTarget.get());
    Complete(plain);
    Check(plain.RejectedNativeObjects().empty(), "legacy targets still admit ordinary noncolor superscripts and subscripts");
#if DXUI_ENABLE_DIAGNOSTICS
    Detail::testRichScriptColorTargetFailure = S_OK;
    const auto beforeOrdinary                = Detail::testRichScriptColorTargetQueries;
#endif
    const auto ordinaryDocument = RichSemanticDocumentTests::Build(L"ordinary \U0001f600 paragraph\n", MarkdownProfile::RichMarkdown);
    PreparedSemanticGeometry ordinary;
    ordinary.Begin(factory.get(), ordinaryDocument, options, drawing.get(), {}, {}, target.get());
    Complete(ordinary);
#if DXUI_ENABLE_DIAGNOSTICS
    Check(Detail::testRichScriptColorTargetQueries == beforeOrdinary, "a paragraph without scripts does not query script color capability");
#endif
    std::cout << "script color capability actualTarget=1 wicTarget=1 wicColorTarget=" << SUCCEEDED(wicCapability)
              << " unavailableCapability=1 absentTarget=1 paragraphs=3 coloredPixels=" << colored << " cancellationPreserved=1 checkedFailurePreserved=1\n";
}
// Keep the raster matrix and block cases out of each observer specialization. Optimizing all these
// loops in one function exhausted the ARM64 Release compiler heap (C1002).
__declspec(noinline) inline void ScriptRasterMatrix(IDWriteFactory* factory, ID2D1Factory* drawing, IWICImagingFactory* imaging, const LayoutOptions& options)
{
    for (const auto mode : {0u, 1u})
        for (const auto direction : {DWRITE_READING_DIRECTION_LEFT_TO_RIGHT, DWRITE_READING_DIRECTION_RIGHT_TO_LEFT})
            for (const float dpi : {96.f, 120.f, 144.f, 192.f})
                for (const float translation : {0.f, .25f, -.25f, .6f})
                {
                    const auto sample = RichSemanticDocumentTests::Build(
                        mode == 0u ? L"<p><sup><s><u>abc</u></s></sup></p>\n" : L"<p><sub><s><u>abc</u></s></sub></p>\n", MarkdownProfile::RichMarkdown);
                    PreparedSemanticGeometry sampleGeometry;
                    auto sampleOptions             = options;
                    sampleOptions.readingDirection = direction;
                    sampleGeometry.Begin(factory, sample, sampleOptions);
                    Complete(sampleGeometry);
                    std::array<std::vector<BYTE>, 2u> comparison{std::vector<BYTE>(640000u), std::vector<BYTE>(640000u)};
                    for (std::size_t pass = 0u; pass < comparison.size(); ++pass)
                    {
                        wil::com_ptr<IWICBitmap> surface;
                        THROW_IF_FAILED(imaging->CreateBitmap(800u, 200u, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, surface.put()));
                        wil::com_ptr<ID2D1RenderTarget> raster;
                        THROW_IF_FAILED(drawing->CreateWicBitmapRenderTarget(surface.get(), D2D1::RenderTargetProperties(), raster.put()));
                        raster->SetDpi(dpi, dpi);
                        raster->SetTransform(D2D1::Matrix3x2F::Translation(translation, translation));
                        wil::com_ptr<ID2D1SolidColorBrush> text;
                        THROW_IF_FAILED(raster->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Black), text.put()));
                        raster->BeginDraw();
                        raster->Clear(D2D1::ColorF(D2D1::ColorF::White));
                        if (! pass)
                        {
                            // A transient ink effect splits the underline without changing its prepared shift.
                            const std::array<TextInkRange, 1u> splitInk = {{{{1u, 2u}, TextInkRole::Accent}}};
                            LinkDrawing linkDrawing;
                            linkDrawing.inkRanges                                                 = splitInk;
                            linkDrawing.inkBrushes[static_cast<std::size_t>(TextInkRole::Accent)] = text.get();
                            sampleGeometry.Draw(raster.get(), text.get(), text.get(), {}, 0.f, 100.f, nullptr, 1.f, &linkDrawing);
                        }
                        else
                        {
                            wil::com_ptr<IDWriteTextFormat> format;
                            THROW_IF_FAILED(factory->CreateTextFormat(L"Segoe UI",
                                                                      nullptr,
                                                                      DWRITE_FONT_WEIGHT_NORMAL,
                                                                      DWRITE_FONT_STYLE_NORMAL,
                                                                      DWRITE_FONT_STRETCH_NORMAL,
                                                                      13.5f,
                                                                      L"en-us",
                                                                      format.put()));
                            THROW_IF_FAILED(format->SetReadingDirection(direction));
                            wil::com_ptr<IDWriteTextLayout> reference;
                            THROW_IF_FAILED(factory->CreateTextLayout(L"abc", 3u, format.get(), 400.f, 1000.f, reference.put()));
                            THROW_IF_FAILED(reference->SetUnderline(TRUE, {0u, 3u}));
                            THROW_IF_FAILED(reference->SetStrikethrough(TRUE, {0u, 3u}));
                            DWRITE_LINE_METRICS line{};
                            UINT32 count{};
                            THROW_IF_FAILED(reference->GetLineMetrics(&line, 1u, &count));
                            wil::com_ptr<IDWriteTextFormat> parentFormat;
                            THROW_IF_FAILED(factory->CreateTextFormat(L"Segoe UI",
                                                                      nullptr,
                                                                      DWRITE_FONT_WEIGHT_NORMAL,
                                                                      DWRITE_FONT_STYLE_NORMAL,
                                                                      DWRITE_FONT_STRETCH_NORMAL,
                                                                      18.f,
                                                                      L"en-us",
                                                                      parentFormat.put()));
                            wil::com_ptr<IDWriteTextLayout> parentLayout;
                            THROW_IF_FAILED(factory->CreateTextLayout(L"abc", 3u, parentFormat.get(), 400.f, 1000.f, parentLayout.put()));
                            THROW_IF_FAILED(parentLayout->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, 18.f * 1.45f, 18.f * 1.05f));
                            DWRITE_LINE_METRICS parentLine{};
                            THROW_IF_FAILED(parentLayout->GetLineMetrics(&parentLine, 1u, &count));
                            const float pixelsPerDip = dpi / 96.f;
                            const float expectedBaseline =
                                (translation == 0.f ? std::round(parentLine.baseline * pixelsPerDip) / pixelsPerDip : parentLine.baseline) +
                                (mode == 0u ? -18.f * .30f : 18.f * .20f);
                            raster->DrawTextLayout(
                                {0.f, expectedBaseline - line.baseline}, reference.get(), text.get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
                        }
                        THROW_IF_FAILED(raster->EndDraw());
                        THROW_IF_FAILED(surface->CopyPixels(nullptr, 3200u, static_cast<UINT>(comparison[pass].size()), comparison[pass].data()));
                    }
                    std::size_t inkPixels{}, disagreement{};
                    for (std::size_t index = 0u; index < comparison[0u].size(); index += 4u)
                    {
                        const bool actual = comparison[0u][index] < 200u, expected = comparison[1u][index] < 200u;
                        inkPixels += expected;
                        disagreement += actual != expected;
                    }
                    if (translation == 0.f)
                        Check(inkPixels > 0u && disagreement == 0u,
                              "script glyph, underline and strike pixels match independently positioned DirectWrite reference ink at each DPI");
                    else
                    {
                        std::size_t unmatched{};
                        for (std::size_t pass = 0u; pass < 2u; ++pass)
                            for (int y = 0; y < 200; ++y)
                                for (int x = 0; x < 800; ++x)
                                {
                                    if (comparison[pass][static_cast<std::size_t>((y * 800 + x) * 4)] >= 200u)
                                        continue;
                                    bool nearby = false;
                                    for (int dy = -1; dy <= 1 && ! nearby; ++dy)
                                        for (int dx = -1; dx <= 1 && ! nearby; ++dx)
                                            if (x + dx >= 0 && x + dx < 800 && y + dy >= 0 && y + dy < 200)
                                                nearby = comparison[1u - pass][static_cast<std::size_t>(((y + dy) * 800 + x + dx) * 4)] < 200u;
                                    unmatched += ! nearby;
                                }
                        if (unmatched)
                            std::cerr << "script translated reference mode=" << mode << " dir=" << static_cast<unsigned>(direction) << " dpi=" << dpi
                                      << " unmatched=" << unmatched << '\n';
                        Check(inkPixels > 0u && unmatched == 0u,
                              "fractionally translated glyphs and decorations stay within one device pixel of independent DirectWrite ink");
                    }
                }
}

// Borrow the same offscreen surface, ink and layout settings throughout one invocation.
struct HtmlBlockChecks
{
    IDWriteFactory* factory;
    ID2D1RenderTarget* target;
    ID2D1SolidColorBrush* ink;
    IWICBitmap* bitmap;
    std::span<BYTE> pixels;

    void Disclosures(const LayoutOptions& options) const;
    void Callouts(const LayoutOptions& options) const;
    void PropertiesAndSourceCarets(const LayoutOptions& options) const;
};

template <typename Observe = std::nullptr_t> inline void HtmlScripts(Observe observe = nullptr)
{
    const auto initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(initialized) && initialized != RPC_E_CHANGED_MODE)
        THROW_IF_FAILED(initialized);
    const auto apartment      = wil::scope_exit([&]() noexcept
    {
        if (SUCCEEDED(initialized))
            CoUninitialize();
    });
    const std::wstring source = L"<p>x<sup>abc</sup> and y<sub>def</sub></p>\n";
    const auto document       = RichSemanticDocumentTests::Build(source, MarkdownProfile::RichMarkdown);
    Check(document->Syntax()->Source() == source && document->Map().Display() == L"xabc and ydef\n",
          "arbitrary HTML script content retains text and exact source");
    const auto runs = document->Runs();
    Check(std::ranges::any_of(runs, [](const auto& run) { return (run.flags & Superscript) && run.length == 3u; }) &&
              std::ranges::any_of(runs, [](const auto& run) { return (run.flags & Subscript) && run.length == 3u; }),
          "script styles retain exact independent ranges");
    auto factory = Factory();
    wil::com_ptr<ID2D1Factory> drawing;
    THROW_IF_FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, drawing.put()));
    wil::com_ptr<IWICImagingFactory> imaging;
    THROW_IF_FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(imaging.put())));
    wil::com_ptr<IWICBitmap> bitmap;
    THROW_IF_FAILED(imaging->CreateBitmap(400u, 100u, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bitmap.put()));
    wil::com_ptr<ID2D1RenderTarget> target;
    THROW_IF_FAILED(drawing->CreateWicBitmapRenderTarget(bitmap.get(), D2D1::RenderTargetProperties(), target.put()));
    wil::com_ptr<ID2D1SolidColorBrush> ink;
    THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Black), ink.put()));
    LayoutOptions options;
    options.widthDip = 400.f;
    PreparedSemanticGeometry geometry;
    geometry.Begin(factory.get(), document, options);
    Complete(geometry);
    target->BeginDraw();
    target->Clear(D2D1::ColorF(D2D1::ColorF::White));
    if constexpr (! std::is_same_v<Observe, std::nullptr_t>)
        observe(true);
    geometry.Draw(target.get(), ink.get(), ink.get(), {}, 0.f, 100.f);
    if constexpr (! std::is_same_v<Observe, std::nullptr_t>)
        observe(false);
    THROW_IF_FAILED(target->EndDraw());
    std::vector<BYTE> pixels(400u * 100u * 4u);
    THROW_IF_FAILED(bitmap->CopyPixels(nullptr, 1600u, static_cast<UINT>(pixels.size()), pixels.data()));
    const auto top = [&](std::size_t start, std::size_t end)
    {
        const auto a = geometry.SourceCaret(start).x, b = geometry.SourceCaret(end).x;
        const auto x1 = static_cast<unsigned>(std::ceil(std::min(a, b))), x2 = static_cast<unsigned>(std::floor(std::max(a, b)));
        unsigned result = 100u;
        for (unsigned y = 0u; y < 100u; ++y)
            for (unsigned x = x1; x < x2 && x < 400u; ++x)
            {
                const auto offset = (static_cast<std::size_t>(y) * 400u + x) * 4u;
                if (pixels[offset] < 180u && pixels[offset + 1u] < 180u && pixels[offset + 2u] < 180u)
                    result = std::min(result, y);
            }
        return result;
    };
    const auto upper = source.find(L"abc"), lower = source.find(L"def");
    const auto upperTop = top(upper, upper + 3u), lowerTop = top(lower, lower + 3u);
    Check(upperTop < 100u && lowerTop < 100u && upperTop + 4u < lowerTop, "actual WIC pixels put arbitrary superscript glyphs above subscript glyphs");
    for (auto position : {upper, upper + 1u, upper + 2u, lower, lower + 1u, lower + 2u})
    {
        const auto caret = geometry.SourceCaret(position);
        const auto hit   = geometry.HitTestSource(caret.x + .1f, caret.y + caret.height * .5f);
        Check(hit.position == position, "script glyph caret and hit testing retain each original source ACP");
    }
    ScriptRasterMatrix(factory.get(), drawing.get(), imaging.get(), options);
    const std::wstring rtlSource = L"<p>אב <a href=\"local\"><sup><u>דהו</u></sup></a> ז</p>\n";
    const auto rtlDocument       = RichSemanticDocumentTests::Build(rtlSource, MarkdownProfile::RichMarkdown);
    Check(rtlDocument->Syntax()->Source() == rtlSource && rtlDocument->Map().Display() == L"אב דהו ז\n",
          "RTL nested link and underline preserve original HTML source and text");
    LayoutOptions rtlOptions    = options;
    rtlOptions.readingDirection = DWRITE_READING_DIRECTION_RIGHT_TO_LEFT;
    PreparedSemanticGeometry rtlGeometry;
    rtlGeometry.Begin(factory.get(), rtlDocument, rtlOptions, drawing.get(), {}, {}, target.get());
    Complete(rtlGeometry);
    LinkDrawing links;
    links.brush = ink.get();
    target->BeginDraw();
    target->Clear(D2D1::ColorF(D2D1::ColorF::White));
    if constexpr (! std::is_same_v<Observe, std::nullptr_t>)
        observe(true);
    rtlGeometry.Draw(target.get(), ink.get(), ink.get(), {}, 0.f, 100.f, nullptr, 1.f, &links);
    if constexpr (! std::is_same_v<Observe, std::nullptr_t>)
        observe(false);
    THROW_IF_FAILED(target->EndDraw());
    const auto rtlStart = rtlSource.find(L"דהו");
    for (std::size_t index = 0u; index < 3u; ++index)
    {
        const auto caret = rtlGeometry.SourceCaret(rtlStart + index);
        const auto hit   = rtlGeometry.HitTestSource(caret.x - .1f, caret.y + caret.height * .5f);
        Check(hit.position == rtlStart + index, "RTL script glyphs retain source ACP hit and caret ownership");
    }
    const auto nested = RichSemanticDocumentTests::Build(L"<p>x<sup><b><u>word</u></b></sup></p>\n", MarkdownProfile::RichMarkdown);
    Check(nested->Map().Display() == L"xword\n" &&
              std::ranges::any_of(nested->Runs(),
                                  [](const auto& run) { return (run.flags & (Superscript | Bold | Underline)) == (Superscript | Bold | Underline); }),
          "nested bold and underline styles retain script ownership");
    const std::wstring unsupported = L"<p><sup><sub>x</sub></sup></p>\n";
    const auto literal             = RichSemanticDocumentTests::Build(unsupported, MarkdownProfile::RichMarkdown);
    Check(literal->Syntax()->Source() == unsupported && literal->Map().Display() == unsupported,
          "nested conflicting script baselines remain exact literal HTML");
    for (const auto sourceWithObject : {L"x<sup>![alt](image.png)</sup>\n", L"<p>x<sup><img src=\"image.png\"></sup></p>\n"})
    {
        const auto rejectedObject = RichSemanticDocumentTests::Build(sourceWithObject, MarkdownProfile::RichMarkdown);
        Check(rejectedObject->Syntax()->Source() == sourceWithObject && rejectedObject->Map().Display() == sourceWithObject,
              "an image inside a script retains the whole HTML leaf as exact source");
    }
    const auto colored            = RichSemanticDocumentTests::Build(L"<p>x<sup>😀</sup></p>\n", MarkdownProfile::RichMarkdown);
    const auto previousGeneration = geometry.Generation();
    auto emojiOptions             = options;
    emojiOptions.fontFamily       = L"Segoe UI Emoji";
    geometry.Begin(factory.get(), colored, emojiOptions);
    while (geometry.Pending())
        geometry.Advance({1u, 3u});
    const auto rejectedElements = geometry.RejectedNativeObjects();
    const bool rejected         = rejectedElements.size() == 1u && colored->Elements()[rejectedElements[0u].element].nativeHtml &&
                                  rejectedElements[0u].reason == Detail::NativeFallbackReason::Unsupported;
    Check(rejected && geometry.Ready() && geometry.Generation() == previousGeneration,
          "a script color glyph without a compatible target rejects only its source-owned HTML leaf and preserves prior geometry");
    const HtmlBlockChecks blocks{factory.get(), target.get(), ink.get(), bitmap.get(), pixels};
    blocks.Disclosures(options);
    blocks.Callouts(options);
    blocks.PropertiesAndSourceCarets(options);
}

__declspec(noinline) inline void HtmlBlockChecks::Disclosures(const LayoutOptions& options) const
{
    for (const auto profile : {MarkdownProfile::CommonMark0312, MarkdownProfile::RichMarkdown})
        for (const bool initiallyOpen : {false, true})
        {
            const std::wstring disclosureSource = initiallyOpen ? L"<details open>\n<summary><b>More</b></summary>\nBody text\n</details>\n\n**After**\n"
                                                                : L"<details>\n<summary><b>More</b></summary>\nBody text\n</details>\n\n**After**\n";
            const auto syntax                   = RichSemanticDocumentTests::Parse(disclosureSource, profile);
            SemanticBuilder builder;
            builder.Begin(syntax);
            const auto initial = RichSemanticDocumentTests::Complete(builder, *syntax);
            const auto summary = std::ranges::find(initial->Elements(), SemanticRole::Disclosure, &SemanticElement::role);
            Check(summary != initial->Elements().end() && summary->name == L"More" && summary->disclosureExpanded == initiallyOpen &&
                      initial->Syntax()->Source() == disclosureSource && TextCopy(initial->Map().Display()).ends_with(L"After\n") &&
                      (initial->Map().Display().find(L"Body text") != std::wstring::npos) == initiallyOpen,
                  "bounded HTML disclosure keeps exact source, authored summary and initial open state");
            const std::array states{Detail::DisclosureOverride{summary->blockIdentity, ! initiallyOpen}};
            Detail::SemanticExtensionAccess::BeginWithPresentation(builder, syntax, {}, states);
            const auto toggled = RichSemanticDocumentTests::Complete(builder, *syntax);
            const auto next    = std::ranges::find(toggled->Elements(), SemanticRole::Disclosure, &SemanticElement::role);
            Check(next != toggled->Elements().end() && next->disclosureExpanded != initiallyOpen && toggled->Syntax()->Source() == disclosureSource &&
                      (toggled->Map().Display().find(L"Body text") != std::wstring::npos) != initiallyOpen && initial->Syntax()->Source() == disclosureSource,
                  "view-state override reverses presentation without changing immutable source/publication");
            PreparedSemanticGeometry initialGeometry, toggledGeometry;
            initialGeometry.Begin(factory, initial, options);
            toggledGeometry.Begin(factory, toggled, options);
            Complete(initialGeometry);
            Complete(toggledGeometry);
            const auto initialIndex = static_cast<std::size_t>(summary - initial->Elements().begin());
            const auto toggledIndex = static_cast<std::size_t>(next - toggled->Elements().begin());
            Check(initialGeometry.ElementBounds(initialIndex).has_value() && toggledGeometry.ElementBounds(toggledIndex).has_value() &&
                      (initialGeometry.Height() > toggledGeometry.Height()) == initiallyOpen,
                  "disclosure summary has independently actionable bounds and its body changes actual native layout height");
            const auto wordPosition = disclosureSource.find(L"More");
            const auto caret        = initialGeometry.SourceCaret(wordPosition);
            Check(initialGeometry.HitTestSource(caret.x + .1f, caret.y + caret.height * .5f).position == wordPosition,
                  "summary caret and hit testing retain the exact authored source ACP");
            std::array<std::size_t, 2u> inkCounts{};
            for (std::size_t pass = 0u; pass < 2u; ++pass)
            {
                target->BeginDraw();
                target->Clear(D2D1::ColorF(D2D1::ColorF::White));
                (pass ? toggledGeometry : initialGeometry).Draw(target, ink, ink, {}, 0.f, 100.f);
                THROW_IF_FAILED(target->EndDraw());
                THROW_IF_FAILED(bitmap->CopyPixels(nullptr, 1600u, static_cast<UINT>(pixels.size()), pixels.data()));
                for (std::size_t byte = 0u; byte < pixels.size(); byte += 4u)
                    inkCounts[pass] += pixels[byte] < 180u;
            }
            const auto expandedInk  = inkCounts[initiallyOpen ? 0u : 1u];
            const auto collapsedInk = inkCounts[initiallyOpen ? 1u : 0u];
            Check(collapsedInk > 10u && expandedInk > collapsedInk + 10u,
                  "actual offscreen pixels contain a summary in both states and additional visible body ink only when expanded");
            builder.Begin(syntax);
            const auto restored        = RichSemanticDocumentTests::Complete(builder, *syntax);
            const auto restoredSummary = std::ranges::find(restored->Elements(), SemanticRole::Disclosure, &SemanticElement::role);
            Check(restoredSummary != restored->Elements().end() && restoredSummary->disclosureExpanded == initiallyOpen,
                  "removing view overrides restores authored default even when syntax and native fallbacks are unchanged");
        }
}

__declspec(noinline) inline void HtmlBlockChecks::Callouts(const LayoutOptions& options) const
{
    for (const auto& sample : {std::pair{std::wstring_view(L"> [!NOTE]\n> text **bold**\n"), std::wstring_view(L"Note")},
                               std::pair{std::wstring_view(L"> [!tip]+ Custom title\n> text **bold**\n"), std::wstring_view(L"Custom title")},
                               std::pair{std::wstring_view(L"> [!WARNING]\n>\n> separate body\n"), std::wstring_view(L"Warning")}})
    {
        const auto calloutDoc = RichSemanticDocumentTests::Build(sample.first, MarkdownProfile::RichMarkdown);
        const auto callout    = std::ranges::find(calloutDoc->Elements(), SemanticRole::Callout, &SemanticElement::role);
        const auto display    = TextCopy(calloutDoc->Map().Display());
        Check(calloutDoc->HasCallouts() && callout != calloutDoc->Elements().end() && callout->name == sample.second &&
                  calloutDoc->Syntax()->Source() == sample.first && display.find(L"[!") == std::wstring::npos &&
                  (display.find(L"body") != std::wstring::npos || display.find(L"text bold") != std::wstring::npos),
              "callout semantics project the expected status or custom title and retain the authored body and inline styles");
        if (sample.second == L"Custom title")
            Check(display.find(L"\u25be Custom title") != std::wstring::npos, "ordinary callouts retain their disclosure marker without a status icon");
        PreparedSemanticGeometry calloutGeometry;
        calloutGeometry.Begin(factory, calloutDoc, options);
        Complete(calloutGeometry);
        wil::com_ptr<ID2D1SolidColorBrush> accent;
        THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(1.f, 0.f, 0.f), accent.put()));
        target->BeginDraw();
        target->Clear(D2D1::ColorF(D2D1::ColorF::White));
        DxUi::RichText::Detail::CalloutPalette palette{};
        for (auto& style : palette)
            style.edge = accent.get();
        calloutGeometry.Draw(target, ink, ink, {}, 0.f, 100.f, nullptr, 1.f, nullptr, nullptr, nullptr, accent.get(), nullptr, false, nullptr, &palette);
        THROW_IF_FAILED(target->EndDraw());
        THROW_IF_FAILED(bitmap->CopyPixels(nullptr, 1600u, static_cast<UINT>(pixels.size()), pixels.data()));
        std::size_t accentPixels{};
        for (std::size_t byte = 0u; byte < pixels.size(); byte += 4u)
            accentPixels += pixels[byte] < 100u && pixels[byte + 1u] < 100u && pixels[byte + 2u] > 180u;
        Check(accentPixels > 5u && accent->GetOpacity() == 1.f, "native callout paints its panel outline or side stroke without mutating the borrowed brush");
    }
    {
        const std::wstring calloutSource = L"> [!tip]- Closed title\n> hidden **body**\n";
        const auto syntax                = RichSemanticDocumentTests::Parse(calloutSource, MarkdownProfile::RichMarkdown);
        SemanticBuilder builder;
        builder.Begin(syntax);
        const auto collapsed  = RichSemanticDocumentTests::Complete(builder, *syntax);
        const auto disclosure = std::ranges::find(collapsed->Elements(), SemanticRole::Disclosure, &SemanticElement::role);
        Check(disclosure != collapsed->Elements().end() && ! disclosure->disclosureExpanded && disclosure->name == L"Closed title" &&
                  collapsed->Map().Display().find(L"hidden") == std::wstring::npos && collapsed->Syntax()->Source() == calloutSource,
              "folded Obsidian callout hides its body without changing raw source");
        const std::array states{Detail::DisclosureOverride{disclosure->blockIdentity, true}};
        Detail::SemanticExtensionAccess::BeginWithPresentation(builder, syntax, {}, states);
        const auto opened = RichSemanticDocumentTests::Complete(builder, *syntax);
        Check(opened->Map().Display().find(L"hidden body") != std::wstring::npos && opened->Syntax()->Source() == calloutSource &&
                  collapsed->Map().Display().find(L"hidden") == std::wstring::npos,
              "expanded callout restores body formatting while held collapsed publication remains immutable");
        for (const auto profile : {MarkdownProfile::CommonMark0312, MarkdownProfile::Gfm029})
        {
            const auto standard = RichSemanticDocumentTests::Build(calloutSource, profile);
            Check(! standard->HasCallouts() &&
                      std::ranges::none_of(standard->Elements(), [](const auto& element) { return element.role == SemanticRole::Callout; }) &&
                      standard->Map().Display().find(L"[!tip]") != std::wstring::npos,
                  "callout extensions do not change CommonMark or GFM quote behavior");
        }
    }
    for (const std::wstring_view sourceText : {L"> [!unknown]\n> body\n", L"> [!NOTE] *formatted*\n> body\n", L"> prefix [!NOTE]\n> body\n"})
    {
        const auto ordinary = RichSemanticDocumentTests::Build(sourceText, MarkdownProfile::RichMarkdown);
        Check(std::ranges::none_of(ordinary->Elements(), [](const auto& element) { return element.role == SemanticRole::Callout; }) &&
                  ordinary->Syntax()->Source() == sourceText,
              "unknown or unsupported callout headings retain ordinary quote semantics and exact source");
    }
}

__declspec(noinline) inline void HtmlBlockChecks::PropertiesAndSourceCarets(const LayoutOptions& options) const
{
    for (const std::wstring_view propertiesSource : {L"---\nname: \u03b2\ncount: 2\n---\n\nAfter\n", L"+++\nname = \"\u03b2\"\ncount = 2\n+++\n\nAfter\n"})
    {
        const auto syntax = RichSemanticDocumentTests::Parse(propertiesSource, MarkdownProfile::RichMarkdown);
        SemanticBuilder builder;
        builder.Begin(syntax);
        const auto closed = RichSemanticDocumentTests::Complete(builder, *syntax);
        const auto header = std::ranges::find(closed->Elements(), SemanticRole::Disclosure, &SemanticElement::role);
        Check(syntax->Diagnostics().empty() && header != closed->Elements().end() && header->name == L"Properties" && ! header->disclosureExpanded &&
                  ! closed->HasPropertiesBody() && closed->Syntax()->Source() == propertiesSource &&
                  closed->Map().Display().find(L"name") == std::wstring::npos && TextCopy(closed->Map().Display()).ends_with(L"After\n"),
              "validated YAML/TOML default to a local collapsed properties header");
        const std::array states{Detail::DisclosureOverride{header->blockIdentity, true}};
        Detail::SemanticExtensionAccess::BeginWithPresentation(builder, syntax, {}, states);
        const auto opened = RichSemanticDocumentTests::Complete(builder, *syntax);
        Check(opened->HasPropertiesBody() && opened->Syntax()->Source() == propertiesSource && opened->Map().Display().find(L"name") != std::wstring::npos &&
                  opened->Map().Display().find(L"count") != std::wstring::npos && opened->Map().Display().find(L"---") == std::wstring::npos &&
                  opened->Map().Display().find(L"+++") == std::wstring::npos && closed->Map().Display().find(L"name") == std::wstring::npos,
              "expanded validated properties show raw body text, hide fences, and preserve the held source publication");
        PreparedSemanticGeometry propertiesGeometry;
        propertiesGeometry.Begin(factory, opened, options);
        Complete(propertiesGeometry);
        const auto openHeader   = std::ranges::find(opened->Elements(), SemanticRole::Disclosure, &SemanticElement::role);
        const auto headerBounds = propertiesGeometry.ElementBounds(static_cast<std::size_t>(openHeader - opened->Elements().begin()));
        Check(headerBounds.has_value(), "properties header has prepared interactive geometry");
        const auto headerHit =
            propertiesGeometry.HitTestSource((headerBounds->left + headerBounds->right) * .5f, (headerBounds->top + headerBounds->bottom) * .5f);
        const auto bodySource        = propertiesSource.find(L"count");
        const auto bodyCaret         = propertiesGeometry.SourceCaret(bodySource);
        const auto previousSiteCaret = propertiesGeometry.SourceCaret(bodySource, headerHit.site);
        Check(std::abs(bodyCaret.y - previousSiteCaret.y) < .01f && bodyCaret.y > headerBounds->top,
              "moving from the generated properties header into source text selects the body caret site");
        wil::com_ptr<ID2D1SolidColorBrush> dim;
        THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(.55f, .55f, .55f), dim.put()));
        std::array<std::vector<BYTE>, 2u> rendered{std::vector<BYTE>(pixels.size()), std::vector<BYTE>(pixels.size())};
        for (std::size_t pass = 0u; pass < 2u; ++pass)
        {
            target->BeginDraw();
            target->Clear(D2D1::ColorF(D2D1::ColorF::White));
            propertiesGeometry.Draw(target, ink, ink, {}, 0.f, 100.f, nullptr, 1.f, nullptr, nullptr, nullptr, nullptr, pass ? dim.get() : nullptr);
            THROW_IF_FAILED(target->EndDraw());
            THROW_IF_FAILED(bitmap->CopyPixels(nullptr, 1600u, static_cast<UINT>(rendered[pass].size()), rendered[pass].data()));
        }
        std::size_t dimmedPixels{};
        for (std::size_t byte = 0u; byte < rendered[0u].size(); byte += 4u)
            dimmedPixels += rendered[1u][byte] > rendered[0u][byte] + 30u && rendered[1u][byte] < 240u;
        Check(dimmedPixels > 10u && dim->GetOpacity() == 1.f, "expanded property body uses the borrowed subdued ink without modifying the brush");
        builder.Begin(syntax);
        const auto restored = RichSemanticDocumentTests::Complete(builder, *syntax);
        Check(! restored->HasPropertiesBody() && restored->Map().Display().find(L"name") == std::wstring::npos,
              "clearing the properties view override restores the collapsed default");
    }
    {
        const auto syntax = RichSemanticDocumentTests::Parse(L"---\nname: value\n---\n", MarkdownProfile::RichMarkdown);
        const std::array entries{AccessibilityTextOverride{AccessibilityTextId::Properties, L"Eigenschaften"}};
        SemanticBuilder builder;
        builder.SetAccessibilityLabels(std::make_shared<AccessibilityLabels>(entries));
        builder.Begin(syntax);
        const auto localized = RichSemanticDocumentTests::Complete(builder, *syntax);
        const auto header    = std::ranges::find(localized->Elements(), SemanticRole::Disclosure, &SemanticElement::role);
        Check(header != localized->Elements().end() && header->name == L"Eigenschaften" &&
                  localized->Map().Display().find(L"Eigenschaften") != std::wstring::npos,
              "properties visible and accessibility text come from the same immutable per-document label set");
    }
    {
        const std::wstring definitionSource = L"Term\n: first description\n: second description\n";
        MarkdownParser parser;
        parser.Begin(definitionSource, 1u, MarkdownProfile::RichMarkdown, MarkdownExtensions::RichAll | MarkdownExtensions::DefinitionLists);
        while (parser.HasPendingPreparation())
            parser.Advance(7u);
        const auto syntax = parser.Published();
        SemanticBuilder builder;
        builder.Begin(syntax);
        const auto definition = RichSemanticDocumentTests::Complete(builder, *syntax);
        PreparedSemanticGeometry definitionGeometry;
        definitionGeometry.Begin(factory, definition, options);
        Complete(definitionGeometry);
        const auto term = definitionSource.find(L"Term"), description = definitionSource.find(L"second description");
        const auto termCaret  = definitionGeometry.SourceCaret(term);
        const auto termHit    = definitionGeometry.HitTestSource(termCaret.x + .1f, termCaret.y + termCaret.height * .5f);
        const auto expected   = definitionGeometry.SourceCaret(description);
        const auto reusedSite = definitionGeometry.SourceCaret(description, termHit.site);
        Check(termHit.position == term && std::abs(expected.y - reusedSite.y) < .01f && expected.y > termCaret.y,
              "moving between source-owned definition paragraphs cannot reuse the prior term's caret site");
    }
    for (const std::wstring disclosureSource : {L"<details><summary></summary>body</details>\n",
                                                L"<details><summary>x</summary><summary>y</summary></details>\n",
                                                L"<details onclick=\"run()\"><summary>x</summary>body</details>\n",
                                                L"<details><summary>x</summary><p>body</p></details>\n",
                                                L"<details><summary><a href=\"x\">x</a></summary>body</details>\n"})
    {
        const auto literalDisclosure = RichSemanticDocumentTests::Build(disclosureSource, MarkdownProfile::RichMarkdown);
        Check(literalDisclosure->Syntax()->Source() == disclosureSource && literalDisclosure->Map().Display() == disclosureSource,
              "unsupported disclosure syntax remains an exact literal HTML leaf");
    }
}

inline void HtmlBlockAlignment()
{
    const auto initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(initialized) && initialized != RPC_E_CHANGED_MODE)
        THROW_IF_FAILED(initialized);
    const auto apartment = wil::scope_exit([&]() noexcept
    {
        if (SUCCEEDED(initialized))
            CoUninitialize();
    });
    auto factory         = Factory();
    wil::com_ptr<ID2D1Factory> drawing;
    THROW_IF_FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, drawing.put()));
    wil::com_ptr<IWICImagingFactory> imaging;
    THROW_IF_FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(imaging.put())));
    for (const auto direction : {DWRITE_READING_DIRECTION_LEFT_TO_RIGHT, DWRITE_READING_DIRECTION_RIGHT_TO_LEFT})
    {
        std::array<float, 3u> left{};
        std::array<unsigned, 3u> firstInk{};
        const std::array<std::wstring_view, 3u> sources = {
            L"<p align=\"left\">word</p>\n", L"<div align=\"center\">word</div>\n", L"<p align=\"right\">word</p>\n"};
        const std::array expected = {MarkdownAlignment::Left, MarkdownAlignment::Center, MarkdownAlignment::Right};
        for (std::size_t i = 0u; i < sources.size(); ++i)
        {
            const auto document = RichSemanticDocumentTests::Build(sources[i], MarkdownProfile::RichMarkdown);
            Check(document->Syntax()->Source() == sources[i] && document->Map().Display() == L"word\n" && document->Paragraphs().size() == 1u &&
                      document->Paragraphs()[0u].alignment == expected[i],
                  "balanced alignment wrapper preserves exact source and typed semantic paragraph alignment");
            LayoutOptions options;
            options.widthDip         = 400.f;
            options.readingDirection = direction;
            PreparedSemanticGeometry geometry;
            geometry.Begin(factory.get(), document, options);
            Complete(geometry);
            left[i]              = geometry.SourceCaret(sources[i].find(L"word")).x;
            constexpr UINT width = 400u, height = 100u, stride = width * 4u;
            wil::com_ptr<IWICBitmap> bitmap;
            THROW_IF_FAILED(imaging->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bitmap.put()));
            wil::com_ptr<ID2D1RenderTarget> target;
            THROW_IF_FAILED(drawing->CreateWicBitmapRenderTarget(bitmap.get(), D2D1::RenderTargetProperties(), target.put()));
            wil::com_ptr<ID2D1SolidColorBrush> ink;
            THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Black), ink.put()));
            target->BeginDraw();
            target->Clear(D2D1::ColorF(D2D1::ColorF::White));
            geometry.Draw(target.get(), ink.get(), ink.get(), {}, 0.f, 100.f);
            THROW_IF_FAILED(target->EndDraw());
            std::vector<BYTE> pixels(static_cast<std::size_t>(stride) * height);
            THROW_IF_FAILED(bitmap->CopyPixels(nullptr, stride, static_cast<UINT>(pixels.size()), pixels.data()));
            firstInk[i] = width;
            for (UINT y = 0u; y < height; ++y)
                for (UINT x = 0u; x < width; ++x)
                {
                    const auto offset = static_cast<std::size_t>(y) * stride + static_cast<std::size_t>(x) * 4u;
                    if (pixels[offset] < 200u && pixels[offset + 1u] < 200u && pixels[offset + 2u] < 200u)
                        firstInk[i] = std::min(firstInk[i], x);
                }
        }
        Check(firstInk[0u] < 400u && firstInk[0u] + 80u < firstInk[1u] && firstInk[1u] + 80u < firstInk[2u],
              "rendered pixels follow physical left, center and right alignment in both reading directions");
        Check(left[0u] + 80.f < left[1u] && left[1u] + 80.f < left[2u],
              "left, center and right HTML alignment produce distinct physical caret positions in both reading directions");
    }
    for (const auto source :
         {L"<p align=\"justify\">word</p>\n", L"<p align=\"left\" align=\"right\">word</p>\n", L"<div style=\"text-align:center\">word</div>\n"})
    {
        const auto document = RichSemanticDocumentTests::Build(source, MarkdownProfile::RichMarkdown);
        Check(document->Syntax()->Source() == source && document->Map().Display() == source,
              "unsupported or duplicate alignment attributes preserve the complete literal source");
    }
}
inline void DiagramLabelWidthReflow()
{
    const auto initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(initialized) && initialized != RPC_E_CHANGED_MODE)
        THROW_IF_FAILED(initialized);
    const auto apartment = wil::scope_exit([&]() noexcept
    {
        if (SUCCEEDED(initialized))
            CoUninitialize();
    });
    wil::com_ptr<ID2D1Factory> drawing;
    THROW_IF_FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, drawing.put()));
    auto factory        = Factory();
    const auto document = RichSemanticDocumentTests::Build(L"```mermaid\ngraph TD;A[\"Unicode αβ words and several more words for wrapping\"]\n```\n",
                                                           MarkdownProfile::RichMarkdown);
    const auto elements = document->Elements();
    const auto found    = std::ranges::find_if(elements, [](const auto& element) { return element.role == SemanticRole::Diagram; });
    Check(found != elements.end(), "width reflow fixture has a native diagram");
    const auto element = static_cast<std::size_t>(found - elements.begin());
    LayoutOptions options;
    options.widthDip             = 600.f;
    options.diagramLabelWidthDip = 100.f;
    PreparedSemanticGeometry geometry;
    geometry.Begin(factory.get(), document, options, drawing.get());
    Complete(geometry);
    const auto narrow            = geometry.ElementBounds(element);
    const auto generation        = geometry.Generation();
    options.diagramLabelWidthDip = 300.f;
    Check(geometry.Begin(factory.get(), document, options, drawing.get()) == LayoutPreparationStatus::Pending,
          "diagram label cap participates in semantic reuse identity");
    Complete(geometry);
    const auto wide = geometry.ElementBounds(element);
    Check(narrow && wide && wide->right - wide->left > narrow->right - narrow->left && wide->bottom - wide->top < narrow->bottom - narrow->top &&
              geometry.Generation() > generation,
          "semantic reflow replaces cached native diagram with its new measured label width");
}
inline void DiagramPaletteTargetReplacement()
{
    const auto initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(initialized) && initialized != RPC_E_CHANGED_MODE)
        THROW_IF_FAILED(initialized);
    const auto apartment = wil::scope_exit([&]() noexcept
    {
        if (SUCCEEDED(initialized))
            CoUninitialize();
    });
    wil::com_ptr<IWICImagingFactory> imaging;
    THROW_IF_FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(imaging.put())));
    wil::com_ptr<IWICBitmap> bitmap, otherBitmap;
    THROW_IF_FAILED(imaging->CreateBitmap(600u, 400u, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bitmap.put()));
    THROW_IF_FAILED(imaging->CreateBitmap(600u, 400u, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, otherBitmap.put()));
    wil::com_ptr<ID2D1Factory> drawing;
    THROW_IF_FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, drawing.put()));
    wil::com_ptr<ID2D1RenderTarget> target, replacement;
    THROW_IF_FAILED(drawing->CreateWicBitmapRenderTarget(bitmap.get(), D2D1::RenderTargetProperties(), target.put()));
    THROW_IF_FAILED(drawing->CreateWicBitmapRenderTarget(otherBitmap.get(), D2D1::RenderTargetProperties(), replacement.put()));
    auto factory = Factory();
    const auto document =
        RichSemanticDocumentTests::Build(L"```mermaid\nflowchart TD\nA[Alpha]-->B[Beta]\nstyle A fill:#000,color:#fff\n```\n", MarkdownProfile::RichMarkdown);
    LayoutOptions options;
    options.widthDip = 500.f;
    PreparedSemanticGeometry geometry;
    geometry.Begin(factory.get(), document, options, drawing.get(), {1u, 1u}, {}, target.get());
    Complete(geometry);
    const auto generation = geometry.Generation();
    PreparedSemanticGeometry withoutTarget;
    withoutTarget.Begin(factory.get(), document, options, drawing.get(), {1u, 1u});
    while (withoutTarget.Pending())
        withoutTarget.Advance({1u, 3u});
    const auto rejectedElements = withoutTarget.RejectedNativeObjects();
    const bool rejected         = rejectedElements.size() == 1u && document->Elements()[rejectedElements[0u].element].role == SemanticRole::Diagram &&
                                  rejectedElements[0u].reason == Detail::NativeFallbackReason::Unsupported;
    Check(rejected && geometry.Ready() && geometry.Generation() == generation,
          "a missing palette target rejects only its owning object without replacing prior geometry");
    Check(geometry.Begin(factory.get(), document, options, drawing.get(), {1u, 1u}, {}, replacement.get()) == LayoutPreparationStatus::Pending,
          "replacing a raster target retires target-bound diagram brushes");
    Complete(geometry);
    Check(geometry.Generation() > generation, "replacement target publishes new palette resources");
    wil::com_ptr<ID2D1SolidColorBrush> text, stroke, fill;
    THROW_IF_FAILED(replacement->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Black), text.put()));
    THROW_IF_FAILED(replacement->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Blue), stroke.put()));
    THROW_IF_FAILED(replacement->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), fill.put()));
    const DxUi::RichText::Detail::DiagramColorContext colors{
        D2D1::ColorF(D2D1::ColorF::Black), D2D1::ColorF(D2D1::ColorF::Blue), D2D1::ColorF(D2D1::ColorF::White)};
    replacement->BeginDraw();
    geometry.Draw(replacement.get(), text.get(), stroke.get(), {}, 0.f, 400.f, fill.get(), 1.f, nullptr, nullptr, &colors);
    THROW_IF_FAILED(replacement->EndDraw());
    Check(geometry.TryDraw(target.get(), text.get(), stroke.get(), {}, 0.f, 400.f, fill.get(), 1.f, nullptr, nullptr, &colors) == E_INVALIDARG,
          "old target cannot borrow a palette prepared on its replacement");
}
#if DXUI_ENABLE_DIAGNOSTICS
inline void ImagePlaceholderParagraphDirection()
{
    auto factory = Factory();
    LayoutOptions options;
    options.widthDip               = 600.f;
    options.autoParagraphDirection = true;
    const auto source              = L"![x](pending.png) \u05e9\u05dc\u05d5\u05dd";
    const auto document            = RichSemanticDocumentTests::Build(source, MarkdownProfile::RichMarkdown);
    const auto image               = std::ranges::find(document->Elements(), SemanticRole::Image, &SemanticElement::role);
    Check(image != document->Elements().end(), "direction fixture actually contains an image object");
    PreparedSemanticGeometry geometry;
    geometry.Begin(factory.get(), document, options);
    Complete(geometry);
    const auto imageBounds = geometry.Range(image->display.first, image->display.last);
    const auto hebrew      = document->Map().Display().find(L"\u05e9\u05dc\u05d5\u05dd");
    const auto wordBounds  = geometry.Range(hebrew, hebrew + 4u);
    Check(! imageBounds.empty() && ! wordBounds.empty() && imageBounds.front().left >= wordBounds.back().right - .1f,
          "a leading generated image placeholder does not override the authored RTL paragraph");
    // Neutral authored punctuation keeps an inline paragraph, so standalone
    // block-image alignment cannot hide the paragraph's direction decision.
    const auto only          = RichSemanticDocumentTests::Build(L"![Latin alternative](pending.png) ...", MarkdownProfile::RichMarkdown);
    options.readingDirection = DWRITE_READING_DIRECTION_RIGHT_TO_LEFT;
    geometry.Begin(factory.get(), only, options);
    Complete(geometry);
    const auto bounds                       = geometry.Range(0u, only->Map().DisplayLength());
    auto referenceOptions                   = options;
    referenceOptions.autoParagraphDirection = false;
    PreparedSemanticGeometry reference;
    reference.Begin(factory.get(), only, referenceOptions);
    Complete(reference);
    const auto expected = reference.Range(0u, only->Map().DisplayLength());
    Check(! bounds.empty() && bounds.size() == expected.size(), "the neutral paragraph has complete auto and explicit direction ranges");
    for (std::size_t index = 0u; index < bounds.size(); ++index)
        Check(std::abs(bounds[index].left - expected[index].left) < .1f && std::abs(bounds[index].right - expected[index].right) < .1f,
              "an object/neutral paragraph inherits the explicit RTL host instead of generated Latin text");
    Check(document->Syntax()->Source() == source, "direction filtering preserves the exact authored image and text");
}
inline void MathWidthReflowAndTargetReplacement()
{
    const auto initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(initialized) && initialized != RPC_E_CHANGED_MODE)
        THROW_IF_FAILED(initialized);
    const auto apartment = wil::scope_exit([&]() noexcept
    {
        if (SUCCEEDED(initialized))
            CoUninitialize();
    });
    wil::com_ptr<IWICImagingFactory> imaging;
    THROW_IF_FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(imaging.put())));
    wil::com_ptr<ID2D1Factory> drawing;
    THROW_IF_FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, drawing.put()));
    wil::com_ptr<IWICBitmap> bitmap;
    THROW_IF_FAILED(imaging->CreateBitmap(512u, 512u, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bitmap.put()));
    const auto properties = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
    wil::com_ptr<ID2D1RenderTarget> target, replacement;
    THROW_IF_FAILED(drawing->CreateWicBitmapRenderTarget(bitmap.get(), properties, target.put()));
    THROW_IF_FAILED(drawing->CreateWicBitmapRenderTarget(bitmap.get(), properties, replacement.put()));
    {
        const std::array<std::uint32_t, 3u> colors{0xff0000u, 0x112233u, 0xff0000u};
        Detail::NativeColorPalette palette(target.get(), colors);
        Check(! palette.Ready() && palette.Matches(target.get()) && ! palette.Matches(replacement.get()) && ! palette.Brush(0xff0000u),
              "math palette is target-bound and stays unpublished while staging");
        Check(! palette.Advance() && palette.Advance() && palette.Ready() && palette.Advance() && palette.Brush(0xff0000u) && palette.Brush(0x112233u) &&
                  ! palette.Brush(0x445566u),
              "math palette stages distinct colors one per step and shares duplicates");
        const auto color = palette.Brush(0x112233u)->GetColor();
        Check(std::abs(color.r - 17.f / 255.f) < .0001f && std::abs(color.g - 34.f / 255.f) < .0001f && std::abs(color.b - 51.f / 255.f) < .0001f &&
                  color.a == 1.f,
              "math palette publishes the requested opaque SDK color");
        const std::array<std::uint32_t, 1u> invalid{0x1000000u};
        Detail::NativeColorPalette invalidPalette(target.get(), invalid);
        Check(invalidPalette.Result() == E_INVALIDARG && ! invalidPalette.Ready(), "math palette rejects out-of-domain colors before publication");
        Detail::NativeColorPalette pending(target.get(), colors);
        const auto savedFailure                    = Detail::testNativeColorPaletteBrushFailure;
        const auto restoreFailure                  = wil::scope_exit([&]() noexcept { Detail::testNativeColorPaletteBrushFailure = savedFailure; });
        Detail::testNativeColorPaletteBrushFailure = E_OUTOFMEMORY;
        const bool failed                          = ! pending.Advance() && pending.Result() == E_OUTOFMEMORY;
        Detail::testNativeColorPaletteBrushFailure = S_OK;
        Check(failed && ! pending.Ready() && ! pending.Brush(0xff0000u) && palette.Ready() && palette.Brush(0xff0000u),
              "failed palette staging preserves the prior publication and exposes no partial brushes");
        Check(! pending.Advance() && pending.Advance() && pending.Ready(), "failed palette staging retries from the same color");
    }
    const auto document = RichSemanticDocumentTests::Build(L"Body $x^2$\n\n# Heading $\\frac{1}{2}$\n", MarkdownProfile::RichMarkdown);
    auto factory        = Factory();
    PreparedSemanticGeometry geometry;
    LayoutOptions options;
    options.widthDip        = 360.0f;
    const auto firstImages  = std::make_shared<const Detail::RichImageResourceSet>();
    const auto preparations = DxUi::RichText::Detail::testRichMathPreparations;
    const auto reads        = DxUi::RichText::Detail::testRichMathConstantReads;
    geometry.Begin(factory.get(), document, options, drawing.get(), {}, firstImages, target.get());
    Complete(geometry);
    Check(DxUi::RichText::Detail::testRichMathPreparations == preparations + 2u && DxUi::RichText::Detail::testRichMathConstantReads == reads + 1u,
          "two formulas share one font-constant read");
    for (float width : {180.0f, 240.0f, 360.0f})
    {
        options.widthDip = width;
        geometry.Begin(factory.get(), document, options, drawing.get(), {}, firstImages, target.get());
        Complete(geometry);
    }
    Check(DxUi::RichText::Detail::testRichMathPreparations == preparations + 2u && DxUi::RichText::Detail::testRichMathConstantReads == reads + 1u,
          "width-only reflows reuse finalized formulas");
    const auto nextImages = std::make_shared<const Detail::RichImageResourceSet>();
    geometry.Begin(factory.get(), document, options, drawing.get(), {}, nextImages, target.get());
    Complete(geometry);
    Check(DxUi::RichText::Detail::testRichMathPreparations == preparations + 2u && DxUi::RichText::Detail::testRichMathConstantReads == reads + 1u,
          "publishing a different immutable image snapshot does not reprepare unchanged math");
    options.widthDip = 220.0f;
    geometry.Begin(factory.get(), document, options, drawing.get(), {}, {}, replacement.get());
    Complete(geometry);
    Check(DxUi::RichText::Detail::testRichMathPreparations == preparations + 4u && DxUi::RichText::Detail::testRichMathConstantReads == reads + 2u,
          "target replacement retires prior generation resources");
    options.fontSizeDip += 2.0f;
    geometry.Begin(factory.get(), document, options, drawing.get(), {}, {}, replacement.get());
    Complete(geometry);
    Check(DxUi::RichText::Detail::testRichMathPreparations == preparations + 6u && DxUi::RichText::Detail::testRichMathConstantReads == reads + 3u,
          "font change rebuilds math rather than reusing stale geometry");
    options.mathFontFamily = L"Segoe UI";
    options.locale         = L"fr-FR";
    geometry.Begin(factory.get(), document, options, drawing.get(), {}, {}, replacement.get());
    Complete(geometry);
    Check(DxUi::RichText::Detail::testRichMathPreparations == preparations + 8u && DxUi::RichText::Detail::testRichMathConstantReads == reads + 4u,
          "mathematical family and locale changes retire the native math generation");
    options.widthDip += 10.f;
    geometry.Begin(factory.get(), document, options, drawing.get(), {}, {}, replacement.get());
    Complete(geometry);
    Check(DxUi::RichText::Detail::testRichMathPreparations == preparations + 8u && DxUi::RichText::Detail::testRichMathConstantReads == reads + 4u,
          "the configured mathematical family still reuses finalized geometry across width-only reflow");
    const auto beforeScale   = DxUi::RichText::Detail::testRichMathPreparations;
    const auto previousWidth = geometry.Width();
    for (const float invalid : {0.f, -1.f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()})
    {
        auto rejected                  = options;
        rejected.mathAbsoluteUnitScale = invalid;
        Check(geometry.Begin(factory.get(), document, rejected, drawing.get(), {}, {}, replacement.get()) == LayoutPreparationStatus::Failed &&
                  geometry.Result() == E_INVALIDARG,
              "invalid math absolute-unit scale rejects before staging");
        Check(geometry.Width() == previousWidth && DxUi::RichText::Detail::testRichMathPreparations == beforeScale,
              "invalid unit scale retains the published generation");
    }
    options.mathAbsoluteUnitScale = 2.f;
    geometry.Begin(factory.get(), document, options, drawing.get(), {}, {}, replacement.get());
    Complete(geometry);
    Check(DxUi::RichText::Detail::testRichMathPreparations == beforeScale + 2u,
          "absolute-unit scale change rebuilds math even when font size and source are unchanged");
    options.widthDip += 10.f;
    geometry.Begin(factory.get(), document, options, drawing.get(), {}, {}, replacement.get());
    Complete(geometry);
    Check(DxUi::RichText::Detail::testRichMathPreparations == beforeScale + 2u, "width-only reflow still reuses the new math scale");
    {
        const auto previousGeneration = geometry.Generation();
        const auto previousDocument   = &geometry.Document();
        const auto coloredDocument    = RichSemanticDocumentTests::Build(L"$\\textcolor{red}{x}$\n", MarkdownProfile::RichMarkdown);
        geometry.Begin(factory.get(), coloredDocument, options, drawing.get(), {}, {}, replacement.get());
        const auto savedFailure                    = Detail::testNativeColorPaletteBrushFailure;
        const auto restoreFailure                  = wil::scope_exit([&]() noexcept { Detail::testNativeColorPaletteBrushFailure = savedFailure; });
        Detail::testNativeColorPaletteBrushFailure = E_OUTOFMEMORY;
        LayoutAdvance failed;
        while (geometry.Pending())
        {
            failed = geometry.Advance({4u, 4096u});
            if (failed.status == LayoutPreparationStatus::Failed)
                break;
        }
        Check(failed.status == LayoutPreparationStatus::Failed && failed.result == E_OUTOFMEMORY && ! geometry.Pending() && geometry.Ready() &&
                  geometry.Generation() == previousGeneration && &geometry.Document() == previousDocument,
              "math palette SDK failure preserves its HRESULT and the preceding publication");
        Detail::testNativeColorPaletteBrushFailure = S_OK;
        geometry.Begin(factory.get(), coloredDocument, options, drawing.get(), {}, {}, replacement.get());
        Complete(geometry);
        Check(&geometry.Document() == coloredDocument.get(), "an explicit retry publishes after palette recovery");
    }
    {
        Detail::PreparedMath regular(factory.get(), std::make_shared<const MathExpression>(ParseMath(L"\\mu")), 48.f);
        Detail::PreparedMath shadow(factory.get(), std::make_shared<const MathExpression>(ParseMath(L"\\pmb{\\mu}")), 48.f);
        while (! regular.Advance())
        {
        }
        while (! shadow.Advance())
        {
        }
        wil::com_ptr<ID2D1SolidColorBrush> black;
        THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Black), black.put()));
        const auto pixelsFor = [&](const Detail::PreparedMath& value)
        {
            target->BeginDraw();
            target->Clear(D2D1::ColorF(D2D1::ColorF::White));
            value.Draw(target.get(), black.get(), D2D1::Point2F(20.f, 20.f), 1.f);
            THROW_IF_FAILED(target->EndDraw());
            std::vector<BYTE> pixels(512u * 512u * 4u, 0u);
            THROW_IF_FAILED(bitmap->CopyPixels(nullptr, 512u * 4u, static_cast<UINT>(pixels.size()), pixels.data()));
            return std::vector<BYTE>(pixels);
        };
        const auto regularPixels = pixelsFor(regular);
        const auto shadowPixels  = pixelsFor(shadow);
        Check(regularPixels != shadowPixels, "poor-man bold's staged offset changes actual WIC raster pixels");
        Detail::PreparedMath colored(factory.get(), std::make_shared<const MathExpression>(ParseMath(L"\\textcolor{red}{x}")), 48.f);
        Detail::PreparedMath coloredShadow(factory.get(), std::make_shared<const MathExpression>(ParseMath(L"\\textcolor{red}{\\pmb{x}}")), 48.f);
        while (! colored.Advance())
        {
        }
        while (! coloredShadow.Advance())
        {
        }
        Check(pixelsFor(colored) != pixelsFor(coloredShadow), "colored paint operations retain the poor-man-bold overprint");
        Detail::PreparedMath fraction(factory.get(), std::make_shared<const MathExpression>(ParseMath(L"\\frac{x}{y}")), 48.f);
        while (! fraction.Advance())
        {
        }
        Check(fraction.GlyphLayouts().size() == 2u && fraction.StrokeLayouts().size() == 1u && fraction.VariantLayouts().empty(),
              "fraction oracle contains exactly two text layouts and one rule");
        for (const float dpi : {120.f, 144.f, 168.f})
        {
            target->SetDpi(dpi, dpi);
            const auto fractionPixels = [&](bool sdkReference)
            {
                const auto origin = D2D1::Point2F(20.375f, 20.625f);
                target->BeginDraw();
                target->Clear(D2D1::ColorF(D2D1::ColorF::White));
                if (sdkReference)
                {
                    target->SetTransform(D2D1::Matrix3x2F::Translation(origin.x, origin.y));
                    for (const auto& glyph : fraction.GlyphLayouts())
                        target->DrawTextLayout(glyph.origin, glyph.layout.get(), black.get());
                    for (const auto& line : fraction.StrokeLayouts())
                        target->DrawLine(line.first, line.last, black.get(), line.thickness);
                    target->SetTransform(D2D1::Matrix3x2F::Identity());
                }
                else
                    fraction.Draw(target.get(), black.get(), origin, 1.f);
                THROW_IF_FAILED(target->EndDraw());
                std::vector<BYTE> pixels(512u * 512u * 4u);
                THROW_IF_FAILED(bitmap->CopyPixels(nullptr, 512u * 4u, static_cast<UINT>(pixels.size()), pixels.data()));
                return pixels;
            };
            const auto preparedPixels = fractionPixels(false);
            Check(preparedPixels == fractionPixels(true) && std::ranges::any_of(preparedPixels, [](BYTE value) { return value < 200u; }),
                  "fraction glyph and rule pixels match direct Direct2D at fractional origin and each DPI");
        }
        target->SetDpi(96.f, 96.f);
    }
    const auto tagged = RichSemanticDocumentTests::Build(L"$$\nx+1\\tag{Eq. 1}\n$$\n", MarkdownProfile::RichMarkdown);
    geometry.Clear();
    const auto beforeTagged = DxUi::RichText::Detail::testRichMathPreparations;
    wil::com_ptr<ID2D1SolidColorBrush> ink;
    THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Black), ink.put()));
    for (const float width : {240.f, 360.f})
    {
        options.widthDip = width;
        geometry.Begin(factory.get(), tagged, options, drawing.get(), {}, {}, target.get());
        Complete(geometry);
        target->BeginDraw();
        target->Clear(D2D1::ColorF(D2D1::ColorF::White));
        geometry.Draw(target.get(), ink.get(), ink.get(), D2D1::Point2F(0.f, 0.f), 0.f, 512.f);
        THROW_IF_FAILED(target->EndDraw());
        constexpr UINT stride = 512u * 4u;
        std::vector<BYTE> pixels(stride * 512u);
        THROW_IF_FAILED(bitmap->CopyPixels(nullptr, stride, static_cast<UINT>(pixels.size()), pixels.data()));
        unsigned centerInk{}, trailingInk{};
        for (UINT y = 0; y < 120u; ++y)
            for (UINT x = 0; x < static_cast<UINT>(width); ++x)
                if (pixels[y * stride + x * 4u] < 240u)
                {
                    const auto position = static_cast<float>(x);
                    if (position > width * .35f && position < width * .65f)
                        ++centerInk;
                    if (position > width - 60.f)
                        ++trailingInk;
                }
        Check(centerInk && trailingInk, "tagged display paints centered body and independent trailing label at both widths");
    }
    Check(DxUi::RichText::Detail::testRichMathPreparations == beforeTagged + 2u,
          "tagged body and label both retain their immutable shapes across width reflow");
    const auto inlineTag = RichSemanticDocumentTests::Build(L"Before $x\\tag{A}$ after", MarkdownProfile::RichMarkdown);
    Check(inlineTag->Map().Display().find(L"$x\\tag{A}$") != std::wstring_view::npos &&
              std::ranges::any_of(inlineTag->Diagnostics(), [](const auto& item) { return item.kind == SemanticDiagnosticKind::UnsupportedMath; }),
          "inline tagged equations retain exact source with an unsupported diagnostic");
    const auto nestedTag = RichSemanticDocumentTests::Build(L"> $$\n> x+1\\tag{Eq. 1}\n> $$\n", MarkdownProfile::RichMarkdown);
    geometry.Clear();
    options.widthDip = 240.f;
    geometry.Begin(factory.get(), nestedTag, options, drawing.get(), {}, {}, target.get());
    Complete(geometry);
    const auto taggedElement = std::ranges::find(nestedTag->Elements(), SemanticRole::Math, &SemanticElement::role);
    Check(taggedElement != nestedTag->Elements().end(), "nested tagged equation retains its math source element");
    const auto taggedBounds = geometry.ElementBounds(static_cast<std::size_t>(taggedElement - nestedTag->Elements().begin()));
    Check(taggedBounds && taggedBounds->left > 0.f && taggedBounds->right <= options.widthDip && taggedBounds->right > taggedBounds->left,
          "tagged placeholder occupies the containing quote width after its indentation");
    const auto rowTagged =
        RichSemanticDocumentTests::Build(L"> $$\n> \\begin{align}a&=b\\tag{ONE}\\\\c&=d\\tag*{TWO}\\end{align}\n> $$\n", MarkdownProfile::RichMarkdown);
    geometry.Clear();
    const auto beforeRowTags = DxUi::RichText::Detail::testRichMathPreparations;
    for (const float rowWidth : {240.f, 360.f})
    {
        options.widthDip = rowWidth;
        geometry.Begin(factory.get(), rowTagged, options, drawing.get(), {}, {}, target.get());
        Complete(geometry);
        target->BeginDraw();
        target->Clear(D2D1::ColorF(D2D1::ColorF::White));
        geometry.Draw(target.get(), ink.get(), ink.get(), D2D1::Point2F(0.f, 0.f), 0.f, 512.f);
        THROW_IF_FAILED(target->EndDraw());
        constexpr UINT rowStride = 512u * 4u;
        std::vector<BYTE> rowPixels(rowStride * 512u);
        THROW_IF_FAILED(bitmap->CopyPixels(nullptr, rowStride, static_cast<UINT>(rowPixels.size()), rowPixels.data()));
        unsigned bands{};
        bool previousInk{};
        for (UINT y = 0u; y < 160u; ++y)
        {
            bool inkOnRow{};
            for (UINT x = static_cast<UINT>(rowWidth - 65.f); x < static_cast<UINT>(rowWidth); ++x)
                inkOnRow = inkOnRow || rowPixels[y * rowStride + x * 4u] < 240u;
            if (inkOnRow && ! previousInk)
                ++bands;
            previousInk = inkOnRow;
        }
        Check(bands >= 2u, "independent row tags paint in distinct trailing bands within the containing quote");
    }
    Check(DxUi::RichText::Detail::testRichMathPreparations == beforeRowTags + 3u, "row body and both labels retain prepared shapes across width-only reflow");
    const auto inlineRowTag = RichSemanticDocumentTests::Build(L"Before $\\begin{align}a\\tag{1}\\end{align}$ after", MarkdownProfile::RichMarkdown);
    Check(inlineRowTag->Map().Display().find(L"$\\begin{align}a\\tag{1}\\end{align}$") != std::wstring_view::npos &&
              std::ranges::any_of(inlineRowTag->Diagnostics(), [](const auto& item) { return item.kind == SemanticDiagnosticKind::UnsupportedMath; }),
          "inline row-tagged equations retain complete source with an unsupported diagnostic");
    const auto coloredDocument = RichSemanticDocumentTests::Build(L"$a\\textcolor{blue}{+}b+\\fcolorbox{blue}{white}{hi}$\n", MarkdownProfile::RichMarkdown);
    geometry.Clear();
    geometry.Begin(factory.get(), coloredDocument, options, drawing.get(), {}, {}, target.get());
    Complete(geometry);
    Check(geometry.HasNativeObjects() && coloredDocument->Map().Display().find(L'\ufffc') != std::wstring_view::npos,
          "authored-color equation publishes a native source-owned object");
    const Detail::DiagramColorContext authorContext{D2D1::ColorF(D2D1::ColorF::Black), D2D1::ColorF(D2D1::ColorF::Black), D2D1::ColorF(D2D1::ColorF::White)};
    const auto countBlue = [&](const Detail::DiagramColorContext* context)
    {
        target->BeginDraw();
        target->Clear(D2D1::ColorF(D2D1::ColorF::White));
        geometry.Draw(target.get(), ink.get(), ink.get(), D2D1::Point2F(0.f, 0.f), 0.f, 512.f, nullptr, 1.f, nullptr, nullptr, context);
        THROW_IF_FAILED(target->EndDraw());
        constexpr UINT stride = 512u * 4u;
        std::vector<BYTE> pixels(stride * 512u);
        THROW_IF_FAILED(bitmap->CopyPixels(nullptr, stride, static_cast<UINT>(pixels.size()), pixels.data()));
        std::size_t blue{};
        for (std::size_t offset = 0u; offset < pixels.size(); offset += 4u)
            if (pixels[offset] > 100u && pixels[offset + 2u] < 100u)
                ++blue;
        return blue;
    };
    auto unknownBackdrop   = authorContext;
    unknownBackdrop.fill.a = .5f;
    for (const auto direction : {DWRITE_READING_DIRECTION_LEFT_TO_RIGHT, DWRITE_READING_DIRECTION_RIGHT_TO_LEFT})
    {
        for (const float dpi : {120.f, 144.f, 168.f})
        {
            target->SetDpi(dpi, dpi);
            options.dpi              = dpi;
            options.readingDirection = direction;
            geometry.Begin(factory.get(), coloredDocument, options, drawing.get(), {}, {}, target.get());
            Complete(geometry);
            Check(countBlue(&authorContext) > 0u && countBlue(nullptr) == 0u,
                  "math author color raster follows the palette gate at each DPI and text direction");
            Check(countBlue(&unknownBackdrop) == 0u, "math color raster falls back for translucent backdrop at each DPI");
        }
    }
    target->SetDpi(96.f, 96.f);
    options.dpi              = 96.f;
    options.readingDirection = DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
    const auto mathElement   = std::ranges::find(coloredDocument->Elements(), SemanticRole::Math, &SemanticElement::role);
    Check(mathElement != coloredDocument->Elements().end(), "visible atomic-object fixture retains its math element");
    const auto mathBounds = geometry.ElementBounds(static_cast<std::size_t>(mathElement - coloredDocument->Elements().begin()));
    Check(mathBounds.has_value(), "visible atomic-object fixture has prepared bounds");
    const auto mathVisible = geometry.VisibleSourceRange(mathBounds->top + 1.f, mathBounds->bottom - 1.f);
    Check(mathVisible.first <= mathElement->source.first && mathVisible.second >= mathElement->source.last,
          "a visible atomic math object retains its complete source range");
    const auto quotedColor = RichSemanticDocumentTests::Build(L"> $a\\textcolor{blue}{+}b$\n", MarkdownProfile::RichMarkdown);
    geometry.Clear();
    geometry.Begin(factory.get(), quotedColor, options, drawing.get(), {}, {}, target.get());
    Complete(geometry);
    Check(countBlue(&authorContext) == 0u, "math author color yields to the theme on an unknown quote backdrop");
    const auto nestedColor = RichSemanticDocumentTests::Build(L"$\\colorbox{black}{\\textcolor{white}{hello}}$\n", MarkdownProfile::RichMarkdown);
    geometry.Clear();
    geometry.Begin(factory.get(), nestedColor, options, drawing.get(), {}, {}, target.get());
    Complete(geometry);
    const auto darkPixels = [&](const Detail::DiagramColorContext* context)
    {
        target->BeginDraw();
        target->Clear(D2D1::ColorF(D2D1::ColorF::White));
        geometry.Draw(target.get(), ink.get(), ink.get(), D2D1::Point2F(0.f, 0.f), 0.f, 512.f, nullptr, 1.f, nullptr, nullptr, context);
        THROW_IF_FAILED(target->EndDraw());
        constexpr UINT stride = 512u * 4u;
        std::vector<BYTE> pixels(stride * 512u);
        THROW_IF_FAILED(bitmap->CopyPixels(nullptr, stride, static_cast<UINT>(pixels.size()), pixels.data()));
        std::size_t dark{};
        for (std::size_t offset = 0u; offset < pixels.size(); offset += 4u)
            if (pixels[offset] < 40u && pixels[offset + 1u] < 40u && pixels[offset + 2u] < 40u)
                ++dark;
        return dark;
    };
    Check(darkPixels(&authorContext) > darkPixels(nullptr) * 2u,
          "nested white text retains a readable dark colorbox and selection suppresses its authored background");
    const auto diagram = RichSemanticDocumentTests::Build(L"```mermaid\nflowchart LR\nA[Start] --> B[Finish]\n```\n", MarkdownProfile::RichMarkdown);
    geometry.Clear();
    geometry.Begin(factory.get(), diagram, options, nullptr, {}, {}, target.get());
    Complete(geometry);
    const auto generation = geometry.Generation();
    Check(geometry.Ready() && geometry.BoxCount() != 0u, "native objects derive their factory from the supplied raster target");
    Check(geometry.Begin(factory.get(), diagram, options, drawing.get(), {}, {}, target.get()) == LayoutPreparationStatus::Complete &&
              geometry.Generation() == generation,
          "derived and explicit factory identities reuse the same prepared native objects");
}
#endif
inline void LinkRasterOracle()
{
    const auto initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(initialized) && initialized != RPC_E_CHANGED_MODE)
        THROW_IF_FAILED(initialized);
    const auto apartment = wil::scope_exit([&]() noexcept
    {
        if (SUCCEEDED(initialized))
            CoUninitialize();
    });
    wil::com_ptr<IWICImagingFactory> imaging;
    THROW_IF_FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(imaging.put())));
    wil::com_ptr<ID2D1Factory> drawing;
    THROW_IF_FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, drawing.put()));
    auto factory      = Factory();
    const auto pixels = [&](std::wstring_view source, bool reference, bool underline)
    {
        constexpr UINT width = 128u, height = 48u, stride = width * 4u;
        wil::com_ptr<IWICBitmap> bitmap;
        THROW_IF_FAILED(imaging->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bitmap.put()));
        wil::com_ptr<ID2D1RenderTarget> target;
        const auto properties = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
        THROW_IF_FAILED(drawing->CreateWicBitmapRenderTarget(bitmap.get(), properties, target.put()));
        target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        wil::com_ptr<ID2D1SolidColorBrush> brush;
        THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(.2f, .4f, .7f), brush.put()));
        target->BeginDraw();
        target->Clear(D2D1::ColorF(D2D1::ColorF::White));
        if (reference)
        {
            // Independent SDK oracle: literal label, explicitly declared font,
            // dimensions and underline, without the semantic builder/layout adapter.
            wil::com_ptr<IDWriteTextFormat> format;
            THROW_IF_FAILED(factory->CreateTextFormat(
                L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 18.0f, L"en-us", format.put()));
            wil::com_ptr<IDWriteTextLayout> layout;
            THROW_IF_FAILED(factory->CreateTextLayout(L"label", 5u, format.get(), static_cast<float>(width), 1000000.0f, layout.put()));
            THROW_IF_FAILED(layout->SetUnderline(underline ? TRUE : FALSE, {0u, 5u}));
            target->DrawTextLayout(D2D1::Point2F(0.0f, 0.0f), layout.get(), brush.get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
        }
        else
        {
            PreparedSemanticGeometry geometry;
            LayoutOptions options;
            options.widthDip = static_cast<float>(width);
            geometry.Begin(factory.get(), RichSemanticDocumentTests::Build(source), options);
            Complete(geometry);
            geometry.Draw(target.get(), brush.get(), brush.get(), D2D1::Point2F(0.0f, 0.0f), 0.0f, static_cast<float>(height));
        }
        THROW_IF_FAILED(target->EndDraw());
        std::vector<BYTE> result(stride * height);
        THROW_IF_FAILED(bitmap->CopyPixels(nullptr, stride, static_cast<UINT>(result.size()), result.data()));
        return std::vector<BYTE>(result);
    };
    const auto expected = pixels({}, true, true), plain = pixels({}, true, false);
    Check(expected != plain, "independent native SDK underline has visible pixels");
    for (const auto source : {L"[label](local)", L"<p><a href='#target'>label</a></p>", L"<u>label</u>"})
        Check(pixels(source, false, false) == expected, "Markdown link, HTML anchor and underline exactly match declared SDK pixels and inherited text ink");
    Check(pixels(L"label", false, false) == plain, "ordinary text remains unchanged by native link presentation");
}
inline void HangingMarkersLinksAndHtml()
{
    auto factory = Factory();
    for (const bool rtl : {false, true})
    {
        const std::wstring word = rtl ? L"\u05d0\u05d1\u05d2" : L"word";
        std::wstring source     = L"9. ";
        const auto first        = source.size();
        for (unsigned i = 0u; i < 18u; ++i)
            source += word + L" ";
        const auto firstEnd = source.size();
        source += L"\n10. ";
        const auto second = source.size();
        source += word + L"\n\n    ";
        const auto continuation = source.size();
        source += word + L"\n\n    - ";
        const auto nested = source.size();
        source += word + L"\n";
        const auto document = RichSemanticDocumentTests::Build(source);
        PreparedSemanticGeometry geometry;
        LayoutOptions options;
        options.widthDip         = 200.0f;
        options.readingDirection = rtl ? DWRITE_READING_DIRECTION_RIGHT_TO_LEFT : DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
        geometry.Begin(factory.get(), document, options);
        Complete(geometry);
        const auto lines = geometry.SourceRange({first, firstEnd});
        Check(lines.size() > 1u, "list body wraps through native geometry");
        const auto edge = [&](const auto& rectangle) { return rtl ? rectangle.right : rectangle.left; };
        for (const auto& line : lines)
            Check(std::abs(edge(line) - edge(lines.front())) < .15f, "wrapped list text retains its measured leading gutter");
        const auto secondRange       = geometry.SourceRange({second, second + word.size()});
        const auto continuationRange = geometry.SourceRange({continuation, continuation + word.size()});
        const auto nestedRange       = geometry.SourceRange({nested, nested + word.size()});
        Check(! secondRange.empty() && ! continuationRange.empty() && ! nestedRange.empty(),
              "list sibling, continuation and nested text have owned native glyphs");
        Check(std::abs(edge(secondRange.front()) - edge(lines.front())) < .15f && std::abs(edge(continuationRange.front()) - edge(lines.front())) < .15f,
              "9./10. siblings and loose continuation paragraphs share the list's maximum measured marker column");
        Check(rtl ? edge(nestedRange.front()) < edge(lines.front()) : edge(nestedRange.front()) > edge(lines.front()),
              "nested list text adds the ancestor marker column in either direction");
        Check(geometry.SourceRange({0u, 3u}).empty(), "generated marker ink has no owned source-selection glyphs");
        for (auto raw : {first, second, continuation, nested})
        {
            const auto caret = geometry.SourceCaret(raw);
            const auto hit   = geometry.HitTestSource(caret.x, caret.y + caret.height * .5f);
            Check(hit.position == raw, "list text leading caret and real point hit agree on its source ACP");
        }
        const auto generation = geometry.Generation();
        options.widthDip      = 80.0f;
        geometry.Begin(factory.get(), document, options);
        bool measured = false;
        for (unsigned turn = 0u; turn < 10000u && ! measured; ++turn)
            measured = geometry.Advance({1u, 1u}).layoutsPrepared != 0u;
        Check(measured && geometry.Ready() && geometry.Generation() == generation,
              "a measured marker remains staged while the old coherent geometry is published");
        geometry.Cancel();
        Check(geometry.Generation() == generation, "marker preparation cancellation preserves publication");
        options.widthDip = 1.0f;
        geometry.Begin(factory.get(), document, options);
        Complete(geometry);
        const auto narrow = geometry.SourceCaret(first);
        Check(std::isfinite(narrow.x) && std::isfinite(narrow.y) && narrow.height > 0.0f, "narrow gutters keep finite native insertion geometry");
    }
    {
        const std::wstring tableSource = L"- body\n\n  | left | right |\n  | :--- | ---: |\n  | a | b |\n";
        const auto table               = RichSemanticDocumentTests::Build(tableSource);
        PreparedSemanticGeometry nestedTable;
        LayoutOptions placement;
        placement.widthDip = 300.0f;
        nestedTable.Begin(factory.get(), table, placement);
        Complete(nestedTable);
        const auto textEdge = nestedTable.SourceCaret(tableSource.find(L"body")).x;
        const auto left = tableSource.find(L"left"), right = tableSource.find(L"right");
        const auto leftInk = nestedTable.SourceRange({left, left + 4u}), rightInk = nestedTable.SourceRange({right, right + 5u});
        Check(! leftInk.empty() && ! rightInk.empty() && std::abs(leftInk.front().left - textEdge - 6.0f) < .15f &&
                  std::abs(rightInk.back().right - 294.0f) < .15f,
              "nested table text inherits the measured list gutter and declared physical alignment");
        const auto element =
            std::find_if(table->Elements().begin(), table->Elements().end(), [](const auto& value) { return value.role == SemanticRole::Table; });
        Check(element != table->Elements().end(), "nested table source is a real semantic table");
        const auto bounds = nestedTable.ElementBounds(static_cast<std::size_t>(element - table->Elements().begin()));
        Check(bounds && std::abs(bounds->left - textEdge) < .15f && std::abs(bounds->right - 300.0f) < .15f,
              "table frame/clip placement uses the same measured content width as its glyphs");
    }
    const std::wstring source = L"- [x] task <b>bold</b> [go](local)\n\n<p><a href='https://example.invalid'>link</a><br/>&fjlig;</p>\n\n<p><b></b></p>\n";
    const auto document       = RichSemanticDocumentTests::Build(source);
    PreparedSemanticGeometry geometry;
    LayoutOptions options;
    options.widthDip = 300.0f;
    geometry.Begin(factory.get(), document, options);
    Complete(geometry);
    const auto task = source.find(L"[x]"), bold = source.find(L"bold"), link = source.find(L"link</a>"), entity = source.find(L"&fjlig;"),
               empty = source.find(L"<p><b></b></p>") + 6u;
    Check(! geometry.SourceRange({task, task + 3u}).empty() && geometry.SourceRange({source.find(L"<b>"), source.find(L"<b>") + 3u}).empty(),
          "task object keeps real marker-column geometry while native HTML tags stay hidden");
    Check(! geometry.SourceRange({bold, bold + 4u}).empty() && ! geometry.SourceRange({link, link + 4u}).empty(),
          "styled and linked Unicode source has native range geometry");
    const auto entityRect = geometry.SourceRange({entity, entity + 7u});
    Check(! entityRect.empty(), "HTML reference geometry owns its original raw token");
    const auto caret = geometry.SourceCaret(empty);
    const auto hit   = geometry.HitTestSource(caret.x, caret.y + caret.height * .5f);
    Check(hit.position == empty && geometry.IsEmptySourceSite(empty, hit.site), "an empty native HTML wrapper has a real interior caret and point hit");
    const auto units = geometry.SourceLines();
    for (std::size_t i = 1u; i < units.size(); ++i)
        Check(units[i - 1u].second == units[i].first, "marker splitting and native HTML retain gap-free raw source line units");
    std::wstring many;
    for (unsigned item = 0u; item < 2049u; ++item)
        many += L"- text\n";
    const auto overflow = RichSemanticDocumentTests::Build(many);
    geometry.Begin(factory.get(), overflow, options);
    std::size_t sdkCalls = 0u;
    HRESULT admission    = S_OK;
    while (geometry.Pending())
    {
        const auto advance = geometry.Advance({1u, 7u});
        sdkCalls += advance.layoutsPrepared;
        if (advance.status == LayoutPreparationStatus::Failed)
            admission = advance.result;
    }
    Check(admission == E_BOUNDS && sdkCalls == 0u && geometry.Ready() && &geometry.Document() == document.get(),
          "marker admission rejects before SDK work and retains the old publication");
}
inline void TaskCheckboxAlignment()
{
    auto factory              = Factory();
    const std::wstring label  = L"same Unicode \u6771\u4eac task body wraps across the available text column";
    const std::wstring source = L"- [ ] " + label + L"\r\n- [x] " + label + L"\r\n";
    const auto second         = source.find(L"[x]");
    const auto document       = RichSemanticDocumentTests::Build(source);
    for (const auto family : {L"Segoe UI", L"Consolas"})
        for (const float size : {12.0f, 18.0f, 28.0f})
            for (const bool rtl : {false, true})
            {
                LayoutOptions options;
                options.widthDip         = 240.0f;
                options.fontSizeDip      = size;
                options.fontFamily       = family;
                options.readingDirection = rtl ? DWRITE_READING_DIRECTION_RIGHT_TO_LEFT : DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
                PreparedSemanticGeometry geometry;
                geometry.Begin(factory.get(), document, options);
                Complete(geometry);
                const auto empty = geometry.SourceRange({2u, 5u}), checked = geometry.SourceRange({second, second + 3u});
                Check(empty.size() == 1u && checked.size() == 1u, "each task state owns one atomic source hit rectangle");
                Check(std::abs(empty.front().left - checked.front().left) < .01f && std::abs(empty.front().right - checked.front().right) < .01f,
                      "checked and unchecked siblings keep exactly the same checkbox column and advance");
                const auto before = geometry.SourceCaret(6u);
                auto changed      = source;
                changed[3u]       = L'x';
                PreparedSemanticGeometry toggled;
                toggled.Begin(factory.get(), RichSemanticDocumentTests::Build(changed), options);
                Complete(toggled);
                const auto after = toggled.SourceCaret(6u);
                const auto box   = toggled.SourceRange({2u, 5u});
                Check(box.size() == 1u && std::abs(box.front().left - empty.front().left) < .01f && std::abs(box.front().right - empty.front().right) < .01f &&
                          std::abs(box.front().top - empty.front().top) < .01f && std::abs(box.front().bottom - empty.front().bottom) < .01f,
                      "toggling the only unchecked item never moves or resizes its hit box");
                Check(std::abs(before.x - after.x) < .01f && std::abs(before.y - after.y) < .01f && std::abs(before.height - after.height) < .01f &&
                          std::abs(geometry.Height() - toggled.Height()) < .01f,
                      "task toggles retain body caret, wrapping and total geometry in both reading directions and custom body fonts");
                const auto singleSource = source.substr(0u, source.find(L'\r') + 2u);
                auto checkedSingle      = singleSource;
                checkedSingle[3u]       = L'x';
                PreparedSemanticGeometry uncheckedOnly, checkedOnly;
                uncheckedOnly.Begin(factory.get(), RichSemanticDocumentTests::Build(singleSource), options);
                checkedOnly.Begin(factory.get(), RichSemanticDocumentTests::Build(checkedSingle), options);
                Complete(uncheckedOnly);
                Complete(checkedOnly);
                const auto singleBefore = uncheckedOnly.SourceCaret(6u), singleAfter = checkedOnly.SourceCaret(6u);
                Check(std::abs(singleBefore.x - singleAfter.x) < .01f && std::abs(singleBefore.y - singleAfter.y) < .01f &&
                          std::abs(uncheckedOnly.Height() - checkedOnly.Height()) < .01f,
                      "a list containing just one task keeps its gutter and wrapping when toggled, without a wider sibling to reserve space");
            }
}
inline void SemanticSpacingPolicy()
{
    auto factory = Factory();
    for (const auto& [size, multiplier] : {std::pair{16.0f, 1.65f}, {15.0f, 1.65f}, {18.0f, 1.65f}, {18.0f, 0.0f}})
    {
        LayoutOptions options;
        options.widthDip                   = 420.0f;
        options.fontSizeDip                = size;
        options.lineHeightMultiplier       = multiplier;
        options.paragraphSpacingAfterLines = 1.0f;
        options.listItemSpacingDip         = 10.0f;
        // Independent native body measurement; the baseline value does not
        // affect line height and deliberately differs from editor positioning.
        wil::com_ptr<IDWriteTextFormat> format;
        THROW_IF_FAILED(factory->CreateTextFormat(options.fontFamily.c_str(),
                                                  nullptr,
                                                  DWRITE_FONT_WEIGHT_NORMAL,
                                                  DWRITE_FONT_STYLE_NORMAL,
                                                  DWRITE_FONT_STRETCH_NORMAL,
                                                  size,
                                                  options.locale.c_str(),
                                                  format.put()));
        wil::com_ptr<IDWriteTextLayout> measured;
        THROW_IF_FAILED(factory->CreateTextLayout(L"x", 1u, format.get(), options.widthDip, 100000.0f, measured.put()));
        if (multiplier > 0.0f)
            THROW_IF_FAILED(measured->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, size * multiplier, size * multiplier * .75f));
        DWRITE_LINE_METRICS metric{};
        UINT32 actual{};
        THROW_IF_FAILED(measured->GetLineMetrics(&metric, 1u, &actual));
        Check(actual == 1u && metric.height > 0.0f, "spacing oracle obtains a real native body line");
        const auto line = metric.height;
        for (const unsigned blanks : {1u, 2u})
        {
            const std::wstring source = L"a" + std::wstring(blanks + 1u, L'\n') + L"b";
            const auto document       = RichSemanticDocumentTests::Build(source);
            PreparedSemanticGeometry geometry;
            geometry.Begin(factory.get(), document, options);
            std::size_t calls{};
            Complete(geometry, &calls);
            Check(calls == 2u + blanks + (multiplier == 0.0f ? 1u : 0u),
                  "native body-line measurement is one budgeted SDK layout and explicit line height adds none");
            const auto first = geometry.SourceCaret(0u), last = geometry.SourceCaret(source.size() - 1u);
            const auto firstBounds = geometry.ElementBounds(document->Paragraphs().front().element);
            const auto lastBounds  = geometry.ElementBounds(document->Paragraphs().back().element);
            // A native caret is a font hit-test extent, not the complete line
            // advance. Assert block geometry and equal-role caret advances
            // independently rather than treating caret.bottom as box.bottom.
            const bool spacingMatches = firstBounds && lastBounds && std::abs(firstBounds.value().bottom - firstBounds.value().top - line) < .02f &&
                                        std::abs(lastBounds.value().bottom - lastBounds.value().top - line) < .02f &&
                                        std::abs(lastBounds.value().top - firstBounds.value().bottom - line * static_cast<float>(blanks)) < .04f &&
                                        first.height > 0.0f && last.height > 0.0f && std::abs(last.y - first.y - line * static_cast<float>(blanks + 1u)) < .04f;
            if (! spacingMatches)
            {
                std::cout << "semantic spacing diagnostic size=" << size << " multiplier=" << multiplier << " blanks=" << blanks << " nativeLine=" << line
                          << " firstY=" << first.y << " firstHeight=" << first.height << " lastY=" << last.y << " lastHeight=" << last.height
                          << " totalHeight=" << geometry.Height() << " boxes=" << geometry.BoxCount() << " paragraphs=" << document->Paragraphs().size()
                          << " emptySites=" << document->Syntax()->EmptyLines().size() << '\n';
                for (const auto& paragraph : document->Paragraphs())
                {
                    const auto bounds = geometry.ElementBounds(paragraph.element);
                    std::cout << "spacing paragraph element=" << paragraph.element << " display=" << paragraph.display.first << ',' << paragraph.display.last
                              << " boundsPresent=" << bounds.has_value();
                    if (bounds)
                        std::cout << " top=" << bounds.value().top << " bottom=" << bounds.value().bottom;
                    std::cout << '\n';
                }
                for (const auto& empty : document->Syntax()->EmptyLines())
                {
                    const auto caret = geometry.SourceCaret(empty.insertion);
                    std::cout << "spacing empty source=" << empty.source.first << ',' << empty.source.last << " insertion=" << empty.insertion
                              << " caretY=" << caret.y << " caretHeight=" << caret.height << '\n';
                }
                std::cout << std::flush;
            }
            Check(spacingMatches, "real separator caret lines fill the one-line paragraph margin without stacking another blank gap");
            float previous = first.y;
            for (const auto& empty : document->Syntax()->EmptyLines())
            {
                const auto caret = geometry.SourceCaret(empty.insertion);
                const auto hit   = geometry.HitTestSource(caret.x, caret.y + caret.height * .5f);
                Check(caret.y > previous && hit.position == empty.insertion && geometry.IsEmptySourceSite(hit.position, hit.site),
                      "every separator retains a distinct exact ACP caret and native hit site under collapsed spacing");
                previous = caret.y;
            }
            Check(last.y > previous && document->Syntax()->Source() == source, "paragraph spacing retains source bytes and ordered source sites");
            const auto generation = geometry.Generation();
            Check(geometry.Begin(factory.get(), document, options) == LayoutPreparationStatus::Complete && geometry.Generation() == generation,
                  "identical semantic spacing reuses the complete geometry generation");
            auto changed                       = options;
            changed.paragraphSpacingAfterLines = 2.0f;
            geometry.Begin(factory.get(), document, changed);
            geometry.Cancel();
            Check(geometry.Generation() == generation && geometry.SourceCaret(source.size() - 1u).y == last.y,
                  "cancelled spacing change retains the prior exact geometry publication");
            geometry.Begin(factory.get(), document, changed);
            Complete(geometry);
            Check(geometry.Generation() != generation, "spacing values participate in geometry reuse identity");
        }
        for (const std::wstring_view source : {L"- one\n- two", L"- outer\n  - inner\n  - second\n- final"})
        {
            const auto document = RichSemanticDocumentTests::Build(source);
            PreparedSemanticGeometry geometry;
            geometry.Begin(factory.get(), document, options);
            Complete(geometry);
            float previousBottom{};
            bool first = true;
            for (const auto& paragraph : document->Paragraphs())
            {
                const auto bounds = geometry.ElementBounds(paragraph.element);
                Check(bounds.has_value(), "each list body has complete real layout bounds");
                if (! first)
                    Check(std::abs(bounds.value().top - previousBottom - 10.0f) < .04f,
                          "sibling, nested-entry and outer-sibling list transitions use exactly the requested ten DIP gap");
                previousBottom = bounds.value().bottom;
                first          = false;
            }
        }
        for (const std::wstring_view source : {L"- one\n\n- two", L"- one\n\n  continuation\n\n- two"})
        {
            const auto document = RichSemanticDocumentTests::Build(source);
            PreparedSemanticGeometry geometry;
            geometry.Begin(factory.get(), document, options);
            Complete(geometry);
            float previousBottom{};
            bool first = true;
            for (const auto& paragraph : document->Paragraphs())
            {
                const auto bounds = geometry.ElementBounds(paragraph.element);
                Check(bounds.has_value(), "loose list body has native layout bounds");
                if (! first)
                    Check(std::abs(bounds.value().top - previousBottom - line) < .04f,
                          "a loose-list separator or continuation supplies its real body line instead of stacking a list gap");
                previousBottom = bounds.value().bottom;
                first          = false;
            }
        }
        const auto document = RichSemanticDocumentTests::Build(L"a\n# b");
        PreparedSemanticGeometry geometry;
        geometry.Begin(factory.get(), document, options);
        Complete(geometry);
        const auto first = geometry.SourceCaret(0u), heading = geometry.SourceCaret(4u);
        const auto firstBody   = geometry.ElementBounds(document->Paragraphs().front().element);
        const auto headingBody = geometry.ElementBounds(document->Paragraphs().back().element);
        Check(firstBody && headingBody && std::abs(headingBody.value().top - firstBody.value().bottom - line) < .04f && first.height > 0.0f &&
                  heading.height > 0.0f,
              "a paragraph without a physical blank separator still receives one nominal body line of bottom margin");
        auto legacy = options;
        legacy.paragraphSpacingAfterLines.reset();
        legacy.listItemSpacingDip.reset();
        const auto tight = RichSemanticDocumentTests::Build(L"- one\n- two");
        geometry.Begin(factory.get(), tight, legacy);
        Complete(geometry);
        const auto one = geometry.ElementBounds(tight->Paragraphs()[0u].element), two = geometry.ElementBounds(tight->Paragraphs()[1u].element);
        Check(one && two && std::abs(two.value().top - one.value().bottom - 8.0f) < .04f,
              "absent spacing options preserve the exact established eight DIP semantic box gap");
        geometry.Begin(factory.get(), tight, options);
        Complete(geometry);
        const auto listGeneration    = geometry.Generation();
        auto widerList               = options;
        widerList.listItemSpacingDip = 20.0f;
        geometry.Begin(factory.get(), tight, widerList);
        Complete(geometry);
        const auto widerOne = geometry.ElementBounds(tight->Paragraphs()[0u].element), widerTwo = geometry.ElementBounds(tight->Paragraphs()[1u].element);
        Check(widerOne && widerTwo && std::abs(widerTwo.value().top - widerOne.value().bottom - 20.0f) < .04f && geometry.Generation() != listGeneration,
              "list minimum alone participates in same-document geometry reuse and actual placement");
        const auto separated = RichSemanticDocumentTests::Build(L"a\n\nb");
        geometry.Begin(factory.get(), separated, legacy);
        Complete(geometry);
        const auto oldA = geometry.SourceCaret(0u), oldB = geometry.SourceCaret(3u);
        Check(std::abs(oldB.y - oldA.y - 2.0f * line - 16.0f) < .04f, "null/null also preserves legacy eight DIP after each real separator caret box");
        auto listOnly               = legacy;
        listOnly.listItemSpacingDip = 10.0f;
        geometry.Begin(factory.get(), tight, listOnly);
        Complete(geometry);
        const auto listOne = geometry.ElementBounds(tight->Paragraphs()[0u].element), listTwo = geometry.ElementBounds(tight->Paragraphs()[1u].element);
        Check(listOne && listTwo && std::abs(listTwo.value().top - listOne.value().bottom - 10.0f) < .04f,
              "list-only engagement applies its ten DIP minimum to tight items");
        geometry.Begin(factory.get(), separated, listOnly);
        Complete(geometry);
        Check(std::abs(geometry.SourceCaret(3u).y - geometry.SourceCaret(0u).y - 2.0f * line) < .04f,
              "list-only engagement uses an eight DIP paragraph minimum credited by the real blank line");
        geometry.Begin(factory.get(), document, listOnly);
        Complete(geometry);
        const auto listA       = geometry.ElementBounds(document->Paragraphs().front().element),
                   listHeading = geometry.ElementBounds(document->Paragraphs().back().element);
        Check(listA && listHeading && std::abs(listHeading.value().top - listA.value().bottom - 8.0f) < .04f,
              "list-only engagement keeps the unset paragraph minimum at eight DIP without a source separator");
        auto paragraphOnly                       = legacy;
        paragraphOnly.paragraphSpacingAfterLines = 1.0f;
        geometry.Begin(factory.get(), tight, paragraphOnly);
        Complete(geometry);
        const auto paragraphOne = geometry.ElementBounds(tight->Paragraphs()[0u].element),
                   paragraphTwo = geometry.ElementBounds(tight->Paragraphs()[1u].element);
        Check(paragraphOne && paragraphTwo && std::abs(paragraphTwo.value().top - paragraphOne.value().bottom - line) < .04f,
              "paragraph-only engagement applies its paragraph minimum when no list-specific override is supplied");
        geometry.Begin(factory.get(), tight, legacy);
        Complete(geometry);
        const auto generation = geometry.Generation();
        for (const float invalid : {-1.0f, 257.0f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()})
        {
            auto rejected               = options;
            rejected.listItemSpacingDip = invalid;
            Check(geometry.Begin(factory.get(), tight, rejected) == LayoutPreparationStatus::Failed && geometry.Result() == E_INVALIDARG,
                  "invalid list spacing rejects admission");
            rejected                            = options;
            rejected.paragraphSpacingAfterLines = invalid == 257.0f ? 4.01f : invalid;
            Check(geometry.Begin(factory.get(), tight, rejected) == LayoutPreparationStatus::Failed && geometry.Result() == E_INVALIDARG,
                  "invalid paragraph spacing rejects admission");
            Check(geometry.Ready() && ! geometry.Pending() && geometry.Generation() == generation && &geometry.Document() == tight.get(),
                  "invalid spacing cannot change the previous complete publication");
        }
        auto zero                       = options;
        zero.paragraphSpacingAfterLines = 0.0f;
        zero.listItemSpacingDip         = 0.0f;
        geometry.Begin(factory.get(), tight, zero);
        Complete(geometry);
        const auto zeroOne = geometry.ElementBounds(tight->Paragraphs()[0u].element), zeroTwo = geometry.ElementBounds(tight->Paragraphs()[1u].element);
        Check(zeroOne && zeroTwo && std::abs(zeroTwo.value().top - zeroOne.value().bottom) < .04f, "explicit zero spacing is valid and distinct from null");
    }
}
inline void ParagraphsTablesAndSourceRanges()
{
    auto factory              = Factory();
    const std::wstring source = L"# Heading\n\n| left | right |\n| :--- | ---: |\n| a | b |\n\n> quote **strong**\n\n![alt](local)\n";
    const auto document       = RichSemanticDocumentTests::Build(source);
    PreparedSemanticGeometry geometry;
    LayoutOptions options;
    options.widthDip = 300.0f;
    geometry.Begin(factory.get(), document, options);
    Check(geometry.Pending() && ! geometry.Ready(), "new semantic geometry never exposes partially placed cells");
    Complete(geometry);
    Check(geometry.Revision() == document->Syntax()->Revision() && geometry.Height() > 0.0f && &geometry.Document() == document.get(),
          "geometry publication retains its exact semantic source revision");
    const auto generation = geometry.Generation();
    Check(geometry.Begin(factory.get(), document, options) == LayoutPreparationStatus::Complete && ! geometry.Pending() && geometry.Generation() == generation,
          "completed semantic geometry request coalesces without a new generation");
    Check(geometry.SourceRange({0u, 2u}).empty(), "hidden heading syntax never receives a viewport rectangle");
    const auto left = source.find(L"left"), right = source.find(L"right"), quote = source.find(L"quote");
    const auto leftRectangles  = geometry.SourceRange({left, left + 4u});
    const auto rightRectangles = geometry.SourceRange({right, right + 5u});
    Check(! leftRectangles.empty() && ! rightRectangles.empty() && std::abs(leftRectangles.front().left - 6.0f) < .1f &&
              std::abs(rightRectangles.back().right - 294.0f) < .1f,
          "LTR table glyphs obey physical left/right alignment and cell padding");
    Check(std::abs(leftRectangles.front().top - rightRectangles.front().top) < .1f, "same table row cells share one prepared origin");
    const auto quoteCaret = geometry.Caret(document->Map().ToDisplay(quote));
    Check(quoteCaret.x >= 16.0f && quoteCaret.height > 0.0f, "quote text has retained indentation and real SDK caret metrics");
    const auto imageSource = source.find(L"local");
    Check(! geometry.SourceRange({imageSource, imageSource + 5u}).empty(), "atomic image metadata maps to its displayed alternative");
    const auto visible = geometry.VisibleRange(0.0f, geometry.Height());
    Check(visible.first <= visible.second && visible.second <= document->Map().DisplayLength(), "semantic visible ranges remain bounded display intervals");
    options.readingDirection = DWRITE_READING_DIRECTION_RIGHT_TO_LEFT;
    geometry.Begin(factory.get(), document, options);
    Complete(geometry);
    const auto rtlLeft  = geometry.SourceRange({left, left + 4u});
    const auto rtlRight = geometry.SourceRange({right, right + 5u});
    Check(! rtlLeft.empty() && ! rtlRight.empty() && std::abs(rtlLeft.front().left - 156.0f) < .1f && std::abs(rtlRight.back().right - 144.0f) < .1f,
          "RTL table columns reverse while declared physical alignment stays explicit");
    geometry.Invalidate();
    Check(! geometry.Ready(), "semantic invalidation rejects stale geometry immediately");
    CaretGeometry staleCaret{};
    Check(geometry.TryCaret(0u, staleCaret) == E_UNEXPECTED, "invalidated semantic geometry is unavailable");
    Check(geometry.Begin(factory.get(), document, options) == LayoutPreparationStatus::Complete && geometry.Ready(),
          "matching invalidated geometry can be acknowledged again");
    geometry.Clear();
    Check(! geometry.Ready() && ! geometry.Pending() && geometry.Height() == 0.0f, "semantic retirement releases both staged and published SDK graphs");
    SemanticSpacingPolicy();
}
inline void PaddedCodePresentation()
{
    {
        using Access     = DxUi::RichText::Detail::PreparedLayoutAccess;
        const auto write = Factory();
        PreparedLayout layout;
        LayoutOptions options;
        options.widthDip = 200.0f;
        Access::SemanticInput input;
        input.text = L"semantic text";
        input.runs.push_back({0u, 8u, Bold, 0u});
        Access::PrepareSemantic(layout, write.get(), input, options);
        Check(layout.Content().text == L"semantic text" && layout.Content().runs.size() == 1u && layout.Content().source.empty() &&
                  layout.Content().units.empty() && layout.Content().sourceToDisplay.empty(),
              "semantic layout retains only display text and runs without a fabricated source map");
        const auto generation = layout.Generation();
        Access::SemanticInput invalid;
        invalid.text = L"x";
        invalid.runs.push_back({0u, 2u, Bold, 0u});
        Check(Access::PrepareSemantic(layout, write.get(), invalid, options) == E_INVALIDARG, "semantic display still validates run bounds");
        Check(layout.Generation() == generation && layout.Content().text == L"semantic text",
              "invalid semantic staging leaves the previous published layout intact");
    }
    const auto factory        = Factory();
    const std::wstring source = L"```cpp\nint x;\n```\n";
    const auto document       = RichSemanticDocumentTests::Build(source);
    const auto code           = std::ranges::find(document->Elements(), SemanticRole::Code, &SemanticElement::role);
    Check(code != document->Elements().end(), "code frame fixture has a semantic code element");
    const auto element = static_cast<std::size_t>(code - document->Elements().begin());
    const auto prepare = [&](float width, MarkdownPresentationStyle style)
    {
        auto geometry = std::make_unique<PreparedSemanticGeometry>();
        LayoutOptions options;
        options.widthDip             = width;
        options.markdownPresentation = style;
        geometry->Begin(factory.get(), document, options);
        Complete(*geometry);
        return geometry;
    };
    const auto legacy   = prepare(200.0f, MarkdownPresentationStyle::Default);
    const auto subtle   = prepare(200.0f, MarkdownPresentationStyle::Subtle);
    const auto oldFrame = legacy->ElementBounds(element), frame = subtle->ElementBounds(element);
    const auto position = source.find(L"int");
    const auto caret    = subtle->SourceCaret(position);
    Check(oldFrame && frame && frame->bottom - frame->top >= oldFrame->bottom - oldFrame->top + 11.9f && caret.x >= frame->left + 5.9f &&
              caret.y >= frame->top + 5.9f,
          "subtle code frame reserves inner padding and preserves source caret geometry");
    const auto unlabeled = RichSemanticDocumentTests::Build(L"```\nint x;\n```\n");
    PreparedSemanticGeometry noLabel;
    LayoutOptions labelOptions;
    labelOptions.widthDip             = 200.0f;
    labelOptions.markdownPresentation = MarkdownPresentationStyle::Subtle;
    noLabel.Begin(factory.get(), unlabeled, labelOptions);
    Complete(noLabel);
    const auto noLabelCode   = std::ranges::find(unlabeled->Elements(), SemanticRole::Code, &SemanticElement::role);
    const auto noLabelBounds = noLabel.ElementBounds(static_cast<std::size_t>(noLabelCode - unlabeled->Elements().begin()));
    Check(noLabelBounds && frame && frame->bottom - frame->top >= noLabelBounds->bottom - noLabelBounds->top &&
              subtle->HitTestSource(caret.x, caret.y + caret.height * 0.5f).position == position,
          "language badge reserves nonselectable header space while code caret still resolves to source");
    const auto narrow = prepare(5.0f, MarkdownPresentationStyle::Subtle);
    const auto bounds = narrow->ElementBounds(element);
    Check(bounds && bounds->right - bounds->left <= 5.01f, "narrow code frame clamps its horizontal padding to the viewport");
}
inline void MarkdownSubtlePresentation()
{
    const std::array<D2D1_RECT_F, 6> alternating{{{0, 0, 10, 10}, {0, 100, 10, 110}, {0, 5, 10, 25}, {0, 120, 10, 130}, {0, 8, 10, 15}, {0, 90, 10, 100}}};
    DxUi::RichText::Detail::PaintIndex paintIndex;
    paintIndex.Build(alternating.size(), [&](size_t i) { return alternating[i]; });
    std::vector<size_t> visited(0u);
    paintIndex.ForEach(9.0f, 20.0f, [&](size_t i) { visited.push_back(i); });
    Check(visited == std::vector<size_t>({0u, 2u, 4u}), "viewport index preserves original order for interleaved overlapping intervals");
    visited.clear();
    paintIndex.ForEach(40.0f, 50.0f, [&](size_t i) { visited.push_back(i); });
    Check(visited.empty(), "viewport index excludes alternating offscreen intervals");
    const auto factory        = Factory();
    const std::wstring source = L"# Main title\n\n## Section\n\n### Plain heading\n\n| tiny | a much wider second column |\n| --- | --- |\n| x | content |\n";
    const auto document       = RichSemanticDocumentTests::Build(source);
    const auto makeGeometry   = [&](float width, DWRITE_READING_DIRECTION direction, MarkdownPresentationStyle style, float dpi = 96.f)
    {
        auto geometry = std::make_unique<PreparedSemanticGeometry>();
        LayoutOptions options;
        options.widthDip             = width;
        options.readingDirection     = direction;
        options.markdownPresentation = style;
        options.dpi                  = dpi;
        geometry->Begin(factory.get(), document, options);
        Complete(*geometry);
        return geometry;
    };
    const auto regular  = makeGeometry(520.0f, DWRITE_READING_DIRECTION_LEFT_TO_RIGHT, MarkdownPresentationStyle::Default);
    const auto subtle   = makeGeometry(520.0f, DWRITE_READING_DIRECTION_LEFT_TO_RIGHT, MarkdownPresentationStyle::Subtle);
    const auto headings = document->Paragraphs();
    Check(headings.size() == 7u, "presentation fixture has three headings and four table-cell paragraphs");
    for (const auto index : {0u, 1u})
    {
        const auto defaultBounds = regular->ElementBounds(headings[index].element);
        const auto subtleBounds  = subtle->ElementBounds(headings[index].element);
        Check(defaultBounds && subtleBounds && subtleBounds->bottom - subtleBounds->top > defaultBounds->bottom - defaultBounds->top + 2.0f,
              "opt-in H1/H2 rule contributes retained geometry below the heading");
    }
    const auto h3Default = regular->ElementBounds(headings[2u].element);
    const auto h3Subtle  = subtle->ElementBounds(headings[2u].element);
    Check(h3Default && h3Subtle && std::abs((h3Default->bottom - h3Default->top) - (h3Subtle->bottom - h3Subtle->top)) < 0.1f,
          "subtle heading rules are limited to H1 and H2");
    const auto tableRole = std::ranges::find(document->Elements(), SemanticRole::Table, &SemanticElement::role);
    Check(tableRole != document->Elements().end(), "presentation fixture contains a semantic table");
    const auto tableIndex   = static_cast<std::size_t>(tableRole - document->Elements().begin());
    const auto defaultTable = regular->ElementBounds(tableIndex);
    const auto subtleTable  = subtle->ElementBounds(tableIndex);
    Check(defaultTable && subtleTable && defaultTable->right - defaultTable->left > 500.0f && subtleTable->right - subtleTable->left < 520.0f,
          "default table retains full-width grid geometry while opt-in table fits its content");
    const auto cellIndices = [&]
    {
        std::vector<std::size_t> result;
        for (std::size_t i = 0; i < document->Elements().size(); ++i)
            if (document->Elements()[i].role == SemanticRole::Cell)
                result.push_back(i);
        return result;
    }();
    Check(cellIndices.size() == 4u, "table has two rows of two semantic cells");
    const auto first  = subtle->ElementBounds(cellIndices[0u]);
    const auto second = subtle->ElementBounds(cellIndices[1u]);
    Check(first && second && second->right - second->left > first->right - first->left, "intrinsic table sizing gives unequal content-driven column widths");
    // A long wrappable neighbor must not steal a word's intrinsic minimum.
    // Obtain the independent SDK oracle directly, rather than calling the
    // private helper used by semantic table allocation.
    const std::wstring word = L"UnbreakableIdentifier";
    wil::com_ptr<IDWriteTextFormat> wordFormat;
    THROW_IF_FAILED(factory->CreateTextFormat(
        L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 18.0f, L"en-us", wordFormat.put()));
    wil::com_ptr<IDWriteTextLayout> wordLayout;
    THROW_IF_FAILED(factory->CreateTextLayout(word.data(), static_cast<UINT32>(word.size()), wordFormat.get(), 4096.0f, 4096.0f, wordLayout.put()));
    float wordMinimum{};
    THROW_IF_FAILED(wordLayout->DetermineMinWidth(&wordMinimum));
    const auto minimumDocument = RichSemanticDocumentTests::Build(
        L"| id | description |\n| --- | --- |\n| UnbreakableIdentifier | many short words which can wrap without breaking words across a long column |\n");
    for (const auto direction : {DWRITE_READING_DIRECTION_LEFT_TO_RIGHT, DWRITE_READING_DIRECTION_RIGHT_TO_LEFT})
    {
        PreparedSemanticGeometry minimumTable;
        LayoutOptions minimumOptions;
        minimumOptions.widthDip             = 360.0f;
        minimumOptions.markdownPresentation = MarkdownPresentationStyle::Subtle;
        minimumOptions.readingDirection     = direction;
        minimumTable.Begin(factory.get(), minimumDocument, minimumOptions);
        Complete(minimumTable);
        const auto cells = minimumDocument->Elements();
        const auto cell =
            std::ranges::find_if(cells, [](const auto& value) { return value.role == SemanticRole::Cell && value.name == L"UnbreakableIdentifier"; });
        Check(cell != cells.end(), "intrinsic minimum fixture owns the exact body cell");
        const auto bounds = minimumTable.ElementBounds(static_cast<std::size_t>(cell - cells.begin()));
        Check(bounds && bounds->right - bounds->left + .1f >= wordMinimum + 12.0f, "wrappable column yields space to an unbreakable word in either direction");
        const auto wordSource = minimumDocument->Syntax()->Source().find(word);
        const auto caret      = minimumTable.SourceCaret(wordSource);
        Check(caret.height > 0.0f && minimumTable.HitTestSource(caret.x, caret.y + caret.height * .5f).position == wordSource,
              "minimum-width allocation keeps the source caret aligned with its cell");
        minimumOptions.widthDip      = 80.0f;
        minimumOptions.tableOverflow = true;
        minimumTable.Begin(factory.get(), minimumDocument, minimumOptions);
        Complete(minimumTable);
        const auto overflow = minimumTable.ElementBounds(static_cast<std::size_t>(cell - cells.begin()));
        Check(overflow && overflow->left >= 0.0f && overflow->right - overflow->left + .1f >= wordMinimum + 12.0f && minimumTable.Width() > 80.0f,
              "opt-in table overflow preserves minimum content widths and a positive physical extent in either direction");
        minimumOptions.tableOverflow = false;
        minimumTable.Begin(factory.get(), minimumDocument, minimumOptions);
        Complete(minimumTable);
        Check(minimumTable.Width() <= 80.1f, "disabling overflow retires oversized widths and restores bounded wrapping");
    }
    for (const auto [width, direction] : {std::pair{520.0f, DWRITE_READING_DIRECTION_LEFT_TO_RIGHT},
                                          std::pair{230.0f, DWRITE_READING_DIRECTION_LEFT_TO_RIGHT},
                                          std::pair{520.0f, DWRITE_READING_DIRECTION_RIGHT_TO_LEFT}})
    {
        const auto layout     = makeGeometry(width, direction, MarkdownPresentationStyle::Subtle);
        const auto leftSource = source.find(L"tiny"), rightSource = source.find(L"a much wider");
        const auto leftCaret = layout->SourceCaret(leftSource), rightCaret = layout->SourceCaret(rightSource);
        Check(leftCaret.height > 0.0f && rightCaret.height > 0.0f &&
                  layout->HitTestSource(leftCaret.x, leftCaret.y + leftCaret.height * 0.5f).position == leftSource &&
                  layout->HitTestSource(rightCaret.x, rightCaret.y + rightCaret.height * 0.5f).position == rightSource,
              "wide, narrow and RTL content-sized tables preserve source caret hit affinity");
        const auto bounds = layout->ElementBounds(tableIndex);
        Check(bounds && bounds->right - bounds->left <= width + 0.1f, "content-sized table remains within its available width after wrapping");
        if (direction == DWRITE_READING_DIRECTION_RIGHT_TO_LEFT && width >= 500.f)
        {
            const auto shortCell = layout->ElementBounds(cellIndices[0u]);
            const auto wideCell  = layout->ElementBounds(cellIndices[1u]);
            Check(shortCell && wideCell && (wideCell->right - wideCell->left) > (shortCell->right - shortCell->left) + 40.f && shortCell->left > wideCell->left,
                  "RTL Subtle table retains the independently unequal authored column widths rather than collapsing a text extent");
            // Keep this Latin paragraph's resolved direction identical in both
            // layouts: only the table columns mirror. Default host direction
            // intentionally also changes paragraph bidi and is covered above.
            LayoutOptions headerOptions;
            headerOptions.widthDip               = width;
            headerOptions.markdownPresentation   = MarkdownPresentationStyle::Subtle;
            headerOptions.autoParagraphDirection = true;
            PreparedSemanticGeometry referenceHeader, mirroredHeader;
            headerOptions.readingDirection = DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
            referenceHeader.Begin(factory.get(), document, headerOptions);
            Complete(referenceHeader);
            headerOptions.readingDirection = DWRITE_READING_DIRECTION_RIGHT_TO_LEFT;
            mirroredHeader.Begin(factory.get(), document, headerOptions);
            Complete(mirroredHeader);
            const auto headerText   = std::wstring_view(L"a much wider second column");
            const auto headerInk    = mirroredHeader.SourceRange({rightSource, rightSource + headerText.size()});
            const auto referenceInk = referenceHeader.SourceRange({rightSource, rightSource + headerText.size()});
            Check(! headerInk.empty() && headerInk.size() == referenceInk.size(),
                  "mirroring an unequal table preserves its first-strong header's prepared text fragments");
            for (std::size_t index = 0u; index < headerInk.size(); ++index)
            {
                const auto& actual   = headerInk[index];
                const auto& expected = referenceInk[index];
                Check(std::abs((actual.right - actual.left) - (expected.right - expected.left)) < .1f &&
                          std::abs((actual.bottom - actual.top) - (expected.bottom - expected.top)) < .1f &&
                          std::abs((actual.top - headerInk.front().top) - (expected.top - referenceInk.front().top)) < .1f,
                      "mirroring an unequal table preserves its first-strong header's prepared text geometry");
            }
        }
    }

    const auto initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(initialized) && initialized != RPC_E_CHANGED_MODE)
        THROW_IF_FAILED(initialized);
    const auto apartment = wil::scope_exit([&]() noexcept
    {
        if (SUCCEEDED(initialized))
            CoUninitialize();
    });
    wil::com_ptr<IWICImagingFactory> imaging;
    THROW_IF_FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(imaging.put())));
    wil::com_ptr<ID2D1Factory> drawing;
    THROW_IF_FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, drawing.put()));
    constexpr UINT rasterWidth = 520u, rasterHeight = 700u, stride = rasterWidth * 4u;
    wil::com_ptr<IWICBitmap> bitmap;
    THROW_IF_FAILED(imaging->CreateBitmap(rasterWidth, rasterHeight, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bitmap.put()));
    wil::com_ptr<ID2D1RenderTarget> target;
    const auto properties = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
    THROW_IF_FAILED(drawing->CreateWicBitmapRenderTarget(bitmap.get(), properties, target.put()));
    wil::com_ptr<ID2D1SolidColorBrush> textBrush, decorationBrush, fillBrush;
    THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Black), textBrush.put()));
    THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(1.0f, 0.0f, 0.0f, 1.0f), decorationBrush.put()));
    THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), fillBrush.put()));
    {
        constexpr std::wstring_view marked = L"A\u0302\u0302\u0302\u0302";
        wil::com_ptr<IDWriteTextFormat> format;
        THROW_IF_FAILED(factory->CreateTextFormat(
            L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 96.f, L"", format.put()));
        wil::com_ptr<IDWriteTextLayout> reference;
        THROW_IF_FAILED(factory->CreateTextLayout(marked.data(), static_cast<UINT32>(marked.size()), format.get(), 400.f, 10000.f, reference.put()));
        DWRITE_OVERHANG_METRICS overhang{};
        THROW_IF_FAILED(reference->GetOverhangMetrics(&overhang));
        Check(overhang.top > 10.f, "independent DirectWrite fixture has ink well above the logical line frame");
        const auto documentWithOverhang = RichSemanticDocumentTests::Build(marked);
        LayoutOptions optionsWithOverhang;
        optionsWithOverhang.widthDip    = 400.f;
        optionsWithOverhang.fontSizeDip = 96.f;
        PreparedSemanticGeometry geometryWithOverhang;
        geometryWithOverhang.Begin(factory.get(), documentWithOverhang, optionsWithOverhang);
        Complete(geometryWithOverhang);
        const auto clippedInk = [&](bool bounded)
        {
            target->BeginDraw();
            target->Clear(D2D1::ColorF(D2D1::ColorF::White));
            target->PushAxisAlignedClip(D2D1::RectF(0.f, 60.f, 400.f, 96.f), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            geometryWithOverhang.Draw(target.get(),
                                      textBrush.get(),
                                      decorationBrush.get(),
                                      D2D1::Point2F(0.f, 100.f),
                                      bounded ? -40.f : -100.f,
                                      bounded ? -4.f : geometryWithOverhang.Height(),
                                      fillBrush.get());
            target->PopAxisAlignedClip();
            THROW_IF_FAILED(target->EndDraw());
            std::vector<BYTE> bytes(stride * rasterHeight);
            THROW_IF_FAILED(bitmap->CopyPixels(nullptr, stride, static_cast<UINT>(bytes.size()), bytes.data()));
            return bytes;
        };
        const auto allInk = clippedInk(false);
        Check(std::ranges::any_of(allInk, [](BYTE value) { return value < 220u; }) && clippedInk(true) == allInk,
              "overhang beyond the logical frame remains painted when only that ink intersects the viewport");
    }
    const auto clippedRaster = [&](bool culled, float clipTop, float clipBottom)
    {
        target->BeginDraw();
        target->Clear(D2D1::ColorF(D2D1::ColorF::White));
        target->PushAxisAlignedClip(D2D1::RectF(0.0f, clipTop, static_cast<float>(rasterWidth), clipBottom), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        subtle->Draw(target.get(),
                     textBrush.get(),
                     decorationBrush.get(),
                     D2D1::Point2F(),
                     culled ? clipTop : 0.0f,
                     culled ? clipBottom : subtle->Height(),
                     fillBrush.get(),
                     1.0f,
                     nullptr,
                     fillBrush.get());
        target->PopAxisAlignedClip();
        THROW_IF_FAILED(target->EndDraw());
        std::vector<BYTE> pixels(stride * rasterHeight);
        THROW_IF_FAILED(bitmap->CopyPixels(nullptr, stride, static_cast<UINT>(pixels.size()), pixels.data()));
        return pixels;
    };
    Check(clippedRaster(false, 100.0f, 220.0f) == clippedRaster(true, 100.0f, 220.0f),
          "indexed viewport paint preserves every clipped pixel and original overlap order");
    const auto ruleBoundary = subtle->ElementBounds(headings[0u].element).value().bottom - 1.0f;
    Check(clippedRaster(false, 0.0f, ruleBoundary) == clippedRaster(true, 0.0f, ruleBoundary),
          "a heading rule centered exactly on the viewport edge retains its clipped antialiased pixels");
    const auto raster = [&](MarkdownPresentationStyle style, float dpi = 96.f)
    {
        auto geometry = makeGeometry(520.0f, DWRITE_READING_DIRECTION_LEFT_TO_RIGHT, style, dpi);
        target->BeginDraw();
        target->Clear(D2D1::ColorF(D2D1::ColorF::White));
        geometry->Draw(
            target.get(), textBrush.get(), decorationBrush.get(), D2D1::Point2F(0.0f, 0.0f), 0.0f, static_cast<float>(rasterHeight), fillBrush.get());
        THROW_IF_FAILED(target->EndDraw());
        std::vector<BYTE> pixels(stride * rasterHeight);
        THROW_IF_FAILED(bitmap->CopyPixels(nullptr, stride, static_cast<UINT>(pixels.size()), pixels.data()));
        return pixels;
    };
    const auto ordinaryPixels = raster(MarkdownPresentationStyle::Default);
    const auto subtlePixels   = raster(MarkdownPresentationStyle::Subtle);
    const auto isRed          = [](const std::vector<BYTE>& pixels, UINT x, UINT y)
    {
        const auto offset = static_cast<std::size_t>(y) * stride + static_cast<std::size_t>(x) * 4u;
        return pixels[offset] < 64u && pixels[offset + 1u] < 64u && pixels[offset + 2u] > 200u;
    };
    const auto ruleCount = [&](const std::vector<BYTE>& pixels, const D2D1_RECT_F& bounds)
    {
        const auto y = static_cast<UINT>(std::clamp(std::lround(bounds.bottom - 1.0f), 0l, static_cast<long>(rasterHeight - 1u)));
        UINT count{};
        for (UINT x = 4u; x + 4u < rasterWidth; ++x)
            count += isRed(pixels, x, y) ? 1u : 0u;
        return count;
    };
    const auto titleBounds = subtle->ElementBounds(headings[0u].element).value();
    Check(ruleCount(subtlePixels, titleBounds) > 100u && ruleCount(ordinaryPixels, titleBounds) == 0u,
          "subtle H1 separator raster appears only when the opt-in style is enabled");
    const auto firstRow      = subtle->ElementBounds(cellIndices[0u]).value();
    const auto secondRowCell = subtle->ElementBounds(cellIndices[1u]).value();
    Check(ruleCount(subtlePixels, firstRow) > 100u, "subtle table raster draws its horizontal row separator");
    for (const float dpi : {120.f, 144.f, 168.f})
    {
        target->SetDpi(dpi, dpi);
        const auto scaledGeometry = makeGeometry(520.f, DWRITE_READING_DIRECTION_LEFT_TO_RIGHT, MarkdownPresentationStyle::Subtle, dpi);
        const auto scaledRow      = scaledGeometry->ElementBounds(cellIndices[0u]);
        Check(scaledRow.has_value(), "DPI-specific table retains its header row bounds");
        const auto pixels = raster(MarkdownPresentationStyle::Subtle, dpi);
        const auto ruleY  = static_cast<long>(std::lround((scaledRow.value().bottom - 1.f) * dpi / 96.f));
        Check(ruleY >= 3l && ruleY + 3l < static_cast<long>(rasterHeight), "DPI-specific rule sample remains inside the raster");
        unsigned columns{};
        for (UINT x = 8u; x + 8u < rasterWidth; ++x)
        {
            bool red{};
            for (long y = std::max(0l, ruleY - 3l); y <= std::min(static_cast<long>(rasterHeight - 1u), ruleY + 3l); ++y)
            {
                const auto offset = static_cast<std::size_t>(y) * stride + static_cast<std::size_t>(x) * 4u;
                red               = red || (static_cast<unsigned>(pixels[offset + 2u]) > static_cast<unsigned>(pixels[offset + 1u]) + 40u &&
                                            static_cast<unsigned>(pixels[offset + 2u]) > static_cast<unsigned>(pixels[offset]) + 40u);
            }
            columns += red ? 1u : 0u;
        }
        Check(columns > 100u, "subtle table separator reaches actual pixels at fractional DPI");
    }
    target->SetDpi(96.f, 96.f);
    const auto paddingSource  = subtle->VisibleSourceRange(firstRow.top, firstRow.top + 1.f);
    const auto paddingDisplay = subtle->VisibleRange(firstRow.top, firstRow.top + 1.f);
    Check(paddingSource == std::pair<std::size_t, std::size_t>{0u, 0u} && paddingDisplay == std::pair<std::size_t, std::size_t>{0u, 0u},
          "viewport covering only table top padding does not report invisible source or display lines");
    const auto emptyDocument = RichSemanticDocumentTests::Build(L"| a | b |\n| - | - |\n| x | |\n");
    PreparedSemanticGeometry emptyTable;
    LayoutOptions emptyOptions;
    emptyOptions.widthDip = 520.f;
    emptyTable.Begin(factory.get(), emptyDocument, emptyOptions);
    Complete(emptyTable);
    std::vector<std::size_t> bodyCells(0u);
    for (std::size_t i = 0u; i < emptyDocument->Elements().size(); ++i)
        if (emptyDocument->Elements()[i].role == SemanticRole::Cell && ! emptyDocument->Elements()[i].tableHeader)
            bodyCells.push_back(i);
    Check(bodyCells.size() == 2u, "empty-cell visibility fixture has two body cells");
    const auto body = emptyTable.ElementBounds(bodyCells[0u]);
    Check(body.has_value(), "empty-cell visibility fixture retains its row frame");
    Check(emptyTable.VisibleSourceRange(body->top, body->top + 1.f) == std::pair<std::size_t, std::size_t>{0u, 0u},
          "empty and nonempty cells in a padding-only viewport do not claim source visibility");
    const auto bodyVisible = emptyTable.VisibleSourceRange(body->top + 7.f, body->bottom - 1.f);
    Check(bodyVisible.second > bodyVisible.first && bodyVisible.first <= emptyDocument->Elements()[bodyCells[0u]].source.first,
          "an intersecting body line remains visible beside an empty cell");
    const auto separatorX = static_cast<UINT>(std::clamp(std::lround((firstRow.right + secondRowCell.left) * 0.5f), 0l, static_cast<long>(rasterWidth - 1u)));
    const auto verticalY  = static_cast<UINT>(std::clamp(std::lround((firstRow.top + firstRow.bottom) * 0.5f), 0l, static_cast<long>(rasterHeight - 1u)));
    Check(! isRed(subtlePixels, separatorX, verticalY), "subtle table raster has no vertical grid line between intrinsic columns");
    const auto paletteDocument = RichSemanticDocumentTests::Build(L"plain `code` text\n\n| header |\n| --- |\n| body |\n");
    PreparedSemanticGeometry paletteGeometry;
    LayoutOptions paletteOptions;
    paletteOptions.widthDip             = 520.0f;
    paletteOptions.markdownPresentation = MarkdownPresentationStyle::Subtle;
    paletteGeometry.Begin(factory.get(), paletteDocument, paletteOptions);
    Complete(paletteGeometry);
    wil::com_ptr<ID2D1SolidColorBrush> surfaceBrush;
    THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(0.0f, 1.0f, 0.0f, 1.0f), surfaceBrush.put()));
    target->BeginDraw();
    target->Clear(D2D1::ColorF(D2D1::ColorF::White));
    paletteGeometry.Draw(target.get(),
                         textBrush.get(),
                         decorationBrush.get(),
                         D2D1::Point2F(),
                         0.0f,
                         static_cast<float>(rasterHeight),
                         fillBrush.get(),
                         1.0f,
                         nullptr,
                         surfaceBrush.get());
    THROW_IF_FAILED(target->EndDraw());
    std::vector<BYTE> palettePixels(stride * rasterHeight);
    THROW_IF_FAILED(bitmap->CopyPixels(nullptr, stride, static_cast<UINT>(palettePixels.size()), palettePixels.data()));
    const auto isGreen = [&](float x, float y)
    {
        const auto pixelX = static_cast<UINT>(std::clamp(std::lround(x), 0l, static_cast<long>(rasterWidth - 1u)));
        const auto pixelY = static_cast<UINT>(std::clamp(std::lround(y), 0l, static_cast<long>(rasterHeight - 1u)));
        const auto offset = static_cast<std::size_t>(pixelY) * stride + static_cast<std::size_t>(pixelX) * 4u;
        return palettePixels[offset] < 32u && palettePixels[offset + 1u] > 220u && palettePixels[offset + 2u] < 32u;
    };
    const auto chip = paletteGeometry.SourceRange({7u, 11u});
    Check(chip.size() == 1u && isGreen((chip.front().left + chip.front().right) * .5f, chip.front().top + 1.0f),
          "inline code paints a retained semantic surface below its text");
    bool sawHeader = false, sawBody = false;
    for (std::size_t elementIndex = 0u; elementIndex < paletteDocument->Elements().size(); ++elementIndex)
    {
        const auto& value = paletteDocument->Elements()[elementIndex];
        if (value.role != SemanticRole::Cell)
            continue;
        const auto bounds = paletteGeometry.ElementBounds(elementIndex);
        Check(bounds.has_value(), "palette fixture cells have retained frames");
        const bool colored = isGreen(bounds->left + 2.0f, bounds->top + 2.0f);
        if (value.tableHeader)
            sawHeader = colored;
        else
            sawBody = ! colored;
    }
    Check(sawHeader && sawBody, "semantic header fill stays distinct from ordinary body cells");
    const auto markDocument = RichSemanticDocumentTests::Build(L"before <mark>marked</mark> after\n");
    PreparedSemanticGeometry markedGeometry;
    LayoutOptions markedOptions;
    markedOptions.widthDip = 520.0f;
    markedGeometry.Begin(factory.get(), markDocument, markedOptions);
    Complete(markedGeometry);
    Check(markedGeometry.HasMarkedText(), "ordinary presentation retains marked text surface geometry");
    LinkDrawing markedDrawing;
    markedDrawing.markedTextFill = surfaceBrush.get();
    target->BeginDraw();
    target->Clear(D2D1::ColorF(D2D1::ColorF::White));
    markedGeometry.Draw(
        target.get(), textBrush.get(), decorationBrush.get(), D2D1::Point2F(), 0.0f, static_cast<float>(rasterHeight), fillBrush.get(), 1.0f, &markedDrawing);
    THROW_IF_FAILED(target->EndDraw());
    THROW_IF_FAILED(bitmap->CopyPixels(nullptr, stride, static_cast<UINT>(palettePixels.size()), palettePixels.data()));
    const auto markRange = markedGeometry.SourceRange({13u, 19u});
    Check(markRange.size() == 1u && isGreen((markRange.front().left + markRange.front().right) * .5f, markRange.front().top + 1.0f),
          "HTML mark paints its retained background without requiring Subtle presentation");
    const auto ruleDocument = RichSemanticDocumentTests::Build(L"<hr />\n");
    PreparedSemanticGeometry ruleGeometry;
    ruleGeometry.Begin(factory.get(), ruleDocument, markedOptions);
    Complete(ruleGeometry);
    const auto ruleElement = std::ranges::find(ruleDocument->Elements(), SemanticRole::Rule, &SemanticElement::role);
    Check(ruleElement != ruleDocument->Elements().end(), "HTML rule raster owns a native rule element");
    const auto ruleBounds = ruleGeometry.ElementBounds(static_cast<std::size_t>(ruleElement - ruleDocument->Elements().begin()));
    Check(ruleBounds.has_value(), "HTML rule retains its complete horizontal frame");
    target->BeginDraw();
    target->Clear(D2D1::ColorF(D2D1::ColorF::White));
    ruleGeometry.Draw(target.get(), textBrush.get(), decorationBrush.get(), D2D1::Point2F(), 0.0f, static_cast<float>(rasterHeight), fillBrush.get());
    THROW_IF_FAILED(target->EndDraw());
    THROW_IF_FAILED(bitmap->CopyPixels(nullptr, stride, static_cast<UINT>(palettePixels.size()), palettePixels.data()));
    const auto middle = static_cast<long>(std::lround((ruleBounds->top + ruleBounds->bottom) * .5f));
    unsigned redColumns{};
    for (UINT x = 4u; x + 4u < rasterWidth; ++x)
    {
        bool red{};
        for (long y = std::max(0l, middle - 2l); y <= std::min(static_cast<long>(rasterHeight - 1u), middle + 2l); ++y)
        {
            const auto offset = static_cast<std::size_t>(y) * stride + static_cast<std::size_t>(x) * 4u;
            red               = red || (palettePixels[offset + 2u] > 200u && palettePixels[offset] < 240u && palettePixels[offset + 1u] < 240u);
        }
        redColumns += red ? 1u : 0u;
    }
    Check(redColumns > 450u, "HTML rule raster spans the native document width instead of painting a replacement glyph");
}
inline void AtomicNavigationAndCancellation()
{
    auto factory        = Factory();
    const auto document = RichSemanticDocumentTests::Build(L"&fjlig; A\U0001f600\u0301\n");
    PreparedSemanticGeometry geometry;
    LayoutOptions options;
    options.widthDip = 180.0f;
    geometry.Begin(factory.get(), document, options);
    Complete(geometry);
    Check(geometry.NextCluster(0u) == 2u && geometry.PreviousCluster(2u) == 0u, "decoded two-scalar entity remains one visual edit stop");
    Check(geometry.DeletionRange(1u, false) == std::pair<std::size_t, std::size_t>{0u, 2u} &&
              geometry.DeletionRange(1u, true) == std::pair<std::size_t, std::size_t>{0u, 2u},
          "interior decoded token deletion expands in either direction");
    const auto last = geometry.Document().Map().Display().find(L"\U0001f600");
    Check(geometry.NextCluster(last) == last + 3u, "semantic navigation keeps supplementary-plus-combining graphemes together");
    const auto generation = geometry.Generation();
    const auto previous   = geometry.ElementBounds(1u);
    auto different        = options;
    different.widthDip    = 80.0f;
    geometry.Begin(factory.get(), document, different);
    const auto invalidBudget = geometry.Advance({0u, 1u});
    Check(invalidBudget.status == LayoutPreparationStatus::Failed && invalidBudget.result == E_INVALIDARG, "zero SDK budget rejected before changing staging");
    Check(geometry.Pending() && geometry.Generation() == generation, "rejected advance preserves its prior request and publication");
    geometry.Cancel();
    Check(geometry.Ready() && ! geometry.Pending() && geometry.Generation() == generation && geometry.ElementBounds(1u).has_value() == previous.has_value(),
          "semantic cancellation preserves the previous complete geometry");
    const auto empty = RichSemanticDocumentTests::Build(L"");
    geometry.Begin(factory.get(), empty, options);
    Complete(geometry);
    Check(geometry.Caret(0u).height > 0.0f && geometry.HitTest(0.0f, 0.0f).position == 0u,
          "empty semantic document has an SDK caret without invented source text");
    std::vector<D2D1_RECT_F> rejectedRange;
    Check(geometry.TryRange(0u, 1u, rejectedRange) == E_INVALIDARG, "semantic range bound validation");
}
inline void SourceCaretSitesPolicy(bool spacing)
{
    auto factory = Factory();
    LayoutOptions options;
    options.widthDip = 360.0f;
    if (spacing)
    {
        options.paragraphSpacingAfterLines = 1.0f;
        options.listItemSpacingDip         = 10.0f;
    }
    std::wstring source(0u, L' ');
    std::vector<std::size_t> insertions(0u);
    const std::array<std::pair<std::wstring_view, std::wstring_view>, 6u> lines{
        {{L"", L"\r\n"}, {L" \t", L"\r"}, {L">", L"\r\n"}, {L"> >", L"\n"}, {L"- ", L"\r\n"}, {L"", L"\n"}}};
    for (const auto& [body, eol] : lines)
    {
        insertions.push_back(source.size() + body.size());
        source.append(body);
        source.append(eol);
    }
    source.append(L"text\r\n");
    insertions.push_back(source.size());
    const auto document = RichSemanticDocumentTests::Build(source);
    Check(document->Syntax()->EmptyLines().size() == insertions.size(), "block recognizer preserves physical empty/container/trailing source sites");
    PreparedSemanticGeometry geometry;
    geometry.Begin(factory.get(), document, options);
    Complete(geometry);
    float previousY = -1.0f;
    for (std::size_t i = 0u; i < insertions.size(); ++i)
    {
        const auto& line = document->Syntax()->EmptyLines()[i];
        Check(line.insertion == insertions[i] && IsEditBoundary(source, line.insertion) && line.owner < document->Syntax()->Nodes().size(),
              "source caret metadata retains exact admitted raw ACPs and current container owners");
        const auto caret = geometry.SourceCaret(line.insertion);
        Check(caret.height > 0.0f && caret.y > previousY, "every empty/container/trailing physical source line has distinct native vertical geometry");
        const auto hit = geometry.HitTestSource(caret.x, caret.y + caret.height * .5f);
        Check(hit.position == line.insertion && hit.site != MarkdownNoNode, "empty source caret and pointer hit round-trip without invented source units");
        const auto boundary = geometry.SourceLineBoundary(line.insertion, hit.site, true);
        Check(boundary.position == line.insertion && boundary.site == hit.site, "Home/End preserve the empty visual line affinity");
        Check(geometry.SourceRange({line.source.first, line.source.last}).empty(), "empty caret scaffolding contributes no source-selection glyphs");
        if (i == 2u || i == 3u)
            Check(caret.x >= 16.0f * static_cast<float>(i - 1u), "empty nested quotes retain parsed container indentation");
        previousY = caret.y;
    }
    const auto partitions = geometry.SourceLines();
    Check(! partitions.empty() && partitions.front().first == 0u && partitions.back() == std::pair{source.size(), source.size()},
          "source line units include the final raw insertion line");
    for (std::size_t i = 1u; i < partitions.size(); ++i)
        Check(partitions[i - 1u].second == partitions[i].first, "empty visual source lines retain ordered gap-free ACP partitions");
    CaretGeometry rejectedCaret{};
    Check(geometry.TrySourceCaret(1u, MarkdownNoNode, rejectedCaret) == E_INVALIDARG, "source caret rejects the interior of a CRLF pair");

    const std::wstring table = L"| a | b | c |\n| - | - | - |\n| value |\n";
    const auto cells         = RichSemanticDocumentTests::Build(table);
    for (const bool rtl : {false, true})
    {
        options.readingDirection = rtl ? DWRITE_READING_DIRECTION_RIGHT_TO_LEFT : DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
        geometry.Begin(factory.get(), cells, options);
        Complete(geometry);
        const auto anchor = table.rfind(L'\n');
        std::array<SourceCaretHit, 2u> hits{};
        for (std::size_t column = 1u; column < 3u; ++column)
        {
            const auto physical  = rtl ? 2u - column : column;
            const auto valueRect = geometry.SourceRange({table.find(L"value"), table.find(L"value") + 5u});
            hits[column - 1u]    = geometry.HitTestSource((static_cast<float>(physical) + .5f) * 120.0f, valueRect.front().top + 5.0f);
            Check(hits[column - 1u].position == anchor, "padded cells expose the real end-of-row ACP in both flow directions");
        }
        Check(hits[0].site != hits[1].site, "padded cells with equal raw ACPs have distinct native site identities");
        const auto first = geometry.SourceCaret(anchor, hits[0].site), second = geometry.SourceCaret(anchor, hits[1].site);
        Check(std::abs(first.x - second.x) > 100.0f && std::abs(first.y - second.y) < .1f,
              "padded cell affinity disambiguates caret geometry without text mutation");
        const auto next = geometry.StepSource(anchor, hits[0].site, true);
        Check(next.position == anchor && next.site == hits[1].site, "logical Right can move between padded cells without changing the raw ACP");
        const auto previous = geometry.StepSource(anchor, hits[1].site, false);
        Check(previous.position == anchor && previous.site == hits[0].site, "logical Left reverses an equal-ACP cell move");
        auto narrower     = options;
        narrower.widthDip = 240.0f;
        geometry.Begin(factory.get(), cells, narrower);
        Complete(geometry);
        const auto reflowed = geometry.SourceCaret(anchor, hits[1].site);
        Check(reflowed.height > 0.0f && geometry.HitTestSource(reflowed.x, reflowed.y + reflowed.height * .5f).site == hits[1].site,
              "same-source reflow retains equal-ACP cell identity across layout widths");
        geometry.Begin(factory.get(), cells, options);
        geometry.Cancel();
        Check(geometry.SourceCaret(anchor, hits[1].site).x == reflowed.x, "cancelled reflow retains the previous complete source caret site");
        geometry.Invalidate();
        CaretGeometry stale{};
        Check(geometry.TrySourceCaret(anchor, hits[1].site, stale) == E_UNEXPECTED, "invalidated source caret sites reject stale geometry");
        geometry.Begin(factory.get(), cells, narrower);
        Complete(geometry);
    }
    for (const auto suffix : {L"\r\n", L"\r", L""})
    {
        const std::wstring ending     = std::wstring(L"| a | b | c |\r\n| - | - | - |\r\n| value |") + suffix;
        const auto documentWithEnding = RichSemanticDocumentTests::Build(ending);
        geometry.Begin(factory.get(), documentWithEnding, options);
        Complete(geometry);
        const auto value      = ending.find(L"value");
        const auto rectangles = geometry.SourceRange({value, value + 5u});
        const auto hit        = geometry.HitTestSource(180.0f, rectangles.front().top + 5.0f);
        Check(hit.position == ending.size() - std::wstring_view(suffix).size() && IsEditBoundary(ending, hit.position),
              "padded cell insertion is before whole CRLF/CR or exact un-terminated row EOF");
    }
    for (const auto text : {L"", L"[ref]: local", L"```\n\n\n```\n", L"```\n\n", L"#\n", L"-\n", L">\n"})
    {
        const auto special = RichSemanticDocumentTests::Build(text);
        geometry.Begin(factory.get(), special, options);
        Complete(geometry);
        Check(geometry.SourceCaret(std::wstring_view(text).size()).height > 0.0f && geometry.BoxCount() > 0u,
              "empty/hidden/code/heading/marker documents retain a source EOF caret");
        if (std::wstring_view(text) == L"```\n\n")
            Check(special->Syntax()->EmptyLines().empty() && geometry.BoxCount() == 1u, "unclosed code-body blank lines do not acquire duplicate scaffolding");
    }
    const auto previousDocument   = &geometry.Document();
    const auto previousGeneration = geometry.Generation();
    const auto overflow           = RichSemanticDocumentTests::Build(std::wstring(SemanticDocument::MaximumParagraphs + 1u, L'\n'));
    geometry.Begin(factory.get(), overflow, options);
    std::size_t sdkCalls = 0u;
    bool rejected        = false;
    while (geometry.Pending())
    {
        const auto advance = geometry.Advance({1u, 3u});
        sdkCalls += advance.layoutsPrepared;
        if (advance.status == LayoutPreparationStatus::Failed)
        {
            rejected = advance.result == E_BOUNDS;
            break;
        }
    }
    Check(rejected && sdkCalls == 0u && geometry.Ready() && ! geometry.Pending() && &geometry.Document() == previousDocument &&
              geometry.Generation() == previousGeneration,
          "caret-site admission rejects before SDK calls and preserves the prior complete native publication");
    for (const auto sourceText : {L"- [ ] one", L"- words", L"# heading", L"**bold**"})
    {
        const auto prefixed = RichSemanticDocumentTests::Build(sourceText);
        geometry.Begin(factory.get(), prefixed, options);
        Complete(geometry);
        Check(geometry.StepSource(0u, MarkdownNoNode, false).position == 0u, "source-zero Left never follows a generated marker anchor forward into content");
        for (std::size_t raw = 0u; raw <= std::wstring_view(sourceText).size(); ++raw)
            if (IsEditBoundary(sourceText, raw))
                Check(geometry.StepSource(raw, MarkdownNoNode, false).position <= raw && geometry.StepSource(raw, MarkdownNoNode, true).position >= raw,
                      "every legal source ACP preserves logical arrow direction across marker and body boxes");
    }
    const auto checkLines = [&](std::wstring_view text, std::initializer_list<std::pair<std::size_t, std::size_t>> expected)
    {
        const auto lineDocument = RichSemanticDocumentTests::Build(text);
        geometry.Begin(factory.get(), lineDocument, options);
        Complete(geometry);
        Check(std::ranges::equal(geometry.SourceLines(), expected),
              "source line units attach original EOLs to their line and expose exactly one empty EOF unit");
    };
    checkLines(L"a\n", {{0u, 2u}, {2u, 2u}});
    checkLines(L"a\r\n", {{0u, 3u}, {3u, 3u}});
    checkLines(L"a\n\nb", {{0u, 2u}, {2u, 3u}, {3u, 4u}});
    checkLines(L"a\r\n\r\nb\r\n", {{0u, 3u}, {3u, 5u}, {5u, 8u}, {8u, 8u}});
    checkLines(L"**a**\r\n\r\nb", {{0u, 7u}, {7u, 9u}, {9u, 10u}});
    checkLines(L"\r\n\r\n", {{0u, 2u}, {2u, 4u}, {4u, 4u}});
    checkLines(L"", {{0u, 0u}});
    for (const auto sourceText : {L"&amp;", L"&fjlig;", L"![alt](local)"})
    {
        const auto atomicDocument = RichSemanticDocumentTests::Build(sourceText);
        geometry.Begin(factory.get(), atomicDocument, options);
        Complete(geometry);
        Check(geometry.StepSource(1u, MarkdownNoNode, false).position == 0u &&
                  geometry.StepSource(1u, MarkdownNoNode, true).position == std::wstring_view(sourceText).size(),
              "raw interior entity/image ACPs move to the atomic source boundary in either direction");
    }
}
inline void DocumentHeadingMarginsAndIndentation()
{
    const auto factory        = Factory();
    const std::wstring source = L"# Title\nMeta\n## Section\n- one\n- two";
    const auto document       = RichSemanticDocumentTests::Build(source);
    LayoutOptions options;
    options.widthDip                    = 600.f;
    options.fontSizeDip                 = 16.f;
    options.lineHeightMultiplier        = 1.65f;
    options.headingFontSizeDip          = {34.f, 23.f, 20.f, 18.f, 16.f, 16.f};
    options.headingLineHeightMultiplier = {1.2f, 1.3f, 1.3f, 1.3f, 1.3f, 1.3f};
    options.paragraphSpacingAfterLines  = 18.f / 26.4f;
    options.listItemSpacingDip          = 10.f;
    SemanticSpacing spacing;
    spacing.headingBeforeDip[1] = 40.f;
    spacing.headingAfterDip[0]  = 0.f;
    spacing.headingAfterDip[1]  = 14.f;
    spacing.containerIndentDip  = 10.f;
    options.semanticSpacing     = spacing;
    PreparedSemanticGeometry geometry;
    geometry.Begin(factory.get(), document, options);
    Complete(geometry);
    const auto paragraphs = document->Paragraphs();
    Check(paragraphs.size() == 5u, "the margin oracle contains exactly five real semantic paragraphs");
    const auto title = geometry.ElementBounds(paragraphs[0].element), meta = geometry.ElementBounds(paragraphs[1].element),
               heading = geometry.ElementBounds(paragraphs[2].element), one = geometry.ElementBounds(paragraphs[3].element),
               two = geometry.ElementBounds(paragraphs[4].element);
    Check(title && meta && heading && one && two, "all document margin oracle paragraphs retain actual native bounds");
    Check(std::abs(meta->top - title->bottom) < .04f && std::abs(heading->top - meta->bottom - 40.f) < .04f &&
              std::abs(one->top - heading->bottom - 14.f) < .04f && std::abs(two->top - one->bottom - 10.f) < .04f,
          "heading, paragraph and list gaps follow their independent declared DIP values");
    const auto body            = source.find(L"one");
    const auto compact         = geometry.SourceCaret(body);
    const auto generation      = geometry.Generation();
    spacing.containerIndentDip = 16.f;
    options.semanticSpacing    = spacing;
    geometry.Begin(factory.get(), document, options);
    Complete(geometry);
    Check(std::abs(geometry.SourceCaret(body).x - compact.x - 6.f) < .04f && geometry.Generation() != generation && document->Syntax()->Source() == source,
          "container indentation participates in reuse while retaining exact source and marker ownership");
    auto rejected                                 = options;
    rejected.semanticSpacing->headingBeforeDip[1] = std::numeric_limits<float>::quiet_NaN();
    Check(geometry.Begin(factory.get(), document, rejected) == LayoutPreparationStatus::Failed && geometry.Result() == E_INVALIDARG && geometry.Ready(),
          "invalid heading margins fail before replacing a complete geometry publication");
}

inline void SourceCaretSites()
{
    SourceCaretSitesPolicy(false);
    SourceCaretSitesPolicy(true);
}
} // namespace RichSemanticGeometryTests
