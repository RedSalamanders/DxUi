#include "Controls.Tests.RichTextLayout.h"
#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls/DxUi.PreparedLayoutAccess.h"
#include "Controls/DxUi.RichSourceInk.h"
#include "Controls/DxUi.RichTextSourceInkRenderer.h"
#include "GraphicsFixture.h"
#include "Support.Tests.FatalChildren.h"
#include "Support.Tests.LayoutFaultScenarios.h"
#include "Support.Tests.PreparedFlowchart.h"
#include <DxUi/RichTextLayout.h>
#include <cmath>
#include <dwrite_3.h>
#include <format>
#include <iostream>
#include <limits>
#include <utility>
#include <wil/result.h>
// Windows SDK WRL owns its interlocked/volatile implementation and target semantics.
// Scope is this system header only. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4746)
#include <wrl/implements.h>
#pragma warning(pop)
namespace
{
using namespace DxUi::RichText;
template <typename F> void Reject(F&& operation, const char* description)
{
    Require(FAILED(operation()), description);
}

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class SourceInkTestPositioning final : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IDWriteInlineObject>
{
public:
    HRESULT metricsResult = S_OK;
    unsigned metricQueries{};
    HRESULT STDMETHODCALLTYPE Draw(void*, IDWriteTextRenderer*, FLOAT, FLOAT, BOOL, BOOL, IUnknown*) noexcept override
    {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetMetrics(DWRITE_INLINE_OBJECT_METRICS* metrics) noexcept override
    {
        ++metricQueries;
        if (! metrics)
            return E_POINTER;
        if (FAILED(metricsResult))
            return metricsResult;
        *metrics = {0.0f, 20.0f, 10.0f, FALSE};
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetOverhangMetrics(DWRITE_OVERHANG_METRICS* metrics) noexcept override
    {
        if (! metrics)
            return E_POINTER;
        *metrics = {};
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetBreakConditions(DWRITE_BREAK_CONDITION* before, DWRITE_BREAK_CONDITION* after) noexcept override
    {
        if (! before || ! after)
            return E_POINTER;
        *before = *after = DWRITE_BREAK_CONDITION_NEUTRAL;
        return S_OK;
    }
};
#pragma warning(pop)

struct SourceInkRunDiagnostic
{
    UINT32 position{}, glyphCount{}, stringLength{}, bidiLevel{};
    bool description{}, textMatch{}, monospaced{}, colorFont{}, effect{}, sideways{}, clusterMap{}, cjkText{}, familyKnown{}, requestedFamily{};
};

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class SourceInkDiagnosticRenderer final
    : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IDWriteTextRenderer>
{
public:
    SourceInkDiagnosticRenderer(ID2D1RenderTarget* target,
                                std::wstring_view expectedText,
                                const LinkDrawing* drawing,
                                IDWriteInlineObject* positioning,
                                UINT32 textOffset,
                                std::wstring_view requestedFamily = {}) noexcept
        : _target(target),
          _expectedText(expectedText),
          _drawing(drawing),
          _positioning(positioning),
          _textOffset(textOffset),
          _requestedFamily(requestedFamily)
    {
    }
    std::span<const SourceInkRunDiagnostic> Runs() const noexcept
    {
        return std::span(_runs).first(_runCount);
    }
    bool InlineIdentity() const noexcept
    {
        return _inlineIdentity;
    }
    UINT32 Underlines() const noexcept
    {
        return _underlines;
    }
    UINT32 Strikes() const noexcept
    {
        return _strikes;
    }
    HRESULT STDMETHODCALLTYPE IsPixelSnappingDisabled(void*, BOOL* disabled) noexcept override
    {
        if (! disabled)
            return E_POINTER;
        *disabled = FALSE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetCurrentTransform(void*, DWRITE_MATRIX* transform) noexcept override
    {
        if (! transform)
            return E_POINTER;
        D2D1_MATRIX_3X2_F current{};
        _target->GetTransform(&current);
        *transform = {current._11, current._12, current._21, current._22, current._31, current._32};
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPixelsPerDip(void*, FLOAT* pixelsPerDip) noexcept override
    {
        if (! pixelsPerDip)
            return E_POINTER;
        FLOAT x{}, y{};
        _target->GetDpi(&x, &y);
        if (x != y || x <= 0.0f)
            return E_NOTIMPL;
        *pixelsPerDip = x / 96.0f;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DrawGlyphRun(void*,
                                           FLOAT,
                                           FLOAT,
                                           DWRITE_MEASURING_MODE,
                                           const DWRITE_GLYPH_RUN* run,
                                           const DWRITE_GLYPH_RUN_DESCRIPTION* description,
                                           IUnknown* effect) noexcept override
    {
        if (_runCount == _runs.size())
            return E_BOUNDS;
        auto& output  = _runs[_runCount++];
        output.effect = effect != nullptr;
        if (! run || ! description)
            return S_OK;
        output.description  = true;
        output.position     = description->textPosition;
        output.glyphCount   = run->glyphCount;
        output.stringLength = description->stringLength;
        output.bidiLevel    = run->bidiLevel;
        output.sideways     = run->isSideways != FALSE;
        if (description->string && description->textPosition >= _textOffset)
        {
            const auto local = static_cast<std::size_t>(description->textPosition - _textOffset);
            output.textMatch = local <= _expectedText.size() && description->stringLength <= _expectedText.size() - local &&
                               std::wstring_view(description->string, description->stringLength) == _expectedText.substr(local, description->stringLength);
            output.cjkText   = std::ranges::any_of(std::wstring_view(description->string, description->stringLength),
                                                   [](wchar_t character) { return character >= 0x4e00 && character <= 0x9fff; });
        }
        if (run->fontFace)
        {
            wil::com_ptr<IDWriteFontFace1> face1;
            wil::com_ptr<IDWriteFontFace2> face2;
            output.monospaced = SUCCEEDED(run->fontFace->QueryInterface(IID_PPV_ARGS(face1.put()))) && face1->IsMonospacedFont();
            output.colorFont  = SUCCEEDED(run->fontFace->QueryInterface(IID_PPV_ARGS(face2.put()))) && face2->IsColorFont();
            if (! _requestedFamily.empty())
            {
                wil::com_ptr<IDWriteFontFace3> face3;
                if (SUCCEEDED(run->fontFace->QueryInterface(IID_PPV_ARGS(face3.put()))) && face3)
                {
                    wil::com_ptr<IDWriteLocalizedStrings> familyNames;
                    BOOL exists{};
                    if (SUCCEEDED(face3->GetInformationalStrings(DWRITE_INFORMATIONAL_STRING_WIN32_FAMILY_NAMES, familyNames.put(), &exists)) && exists &&
                        familyNames && familyNames->GetCount() != 0u)
                    {
                        UINT32 localizedIndex{};
                        BOOL localeExists{};
                        if (FAILED(familyNames->FindLocaleName(L"en-us", &localizedIndex, &localeExists)) || ! localeExists)
                            localizedIndex = 0u;
                        UINT32 length{};
                        if (SUCCEEDED(familyNames->GetStringLength(localizedIndex, &length)))
                        {
                            std::wstring family(length + 1u, L'\0');
                            if (SUCCEEDED(familyNames->GetString(localizedIndex, family.data(), static_cast<UINT32>(family.size()))))
                            {
                                family.resize(length);
                                if (! family.empty())
                                {
                                    const int comparison   = CompareStringOrdinal(family.data(),
                                                                                  static_cast<int>(family.size()),
                                                                                  _requestedFamily.data(),
                                                                                  static_cast<int>(_requestedFamily.size()),
                                                                                  TRUE);
                                    output.familyKnown     = comparison != 0;
                                    output.requestedFamily = comparison == CSTR_EQUAL;
                                }
                            }
                        }
                    }
                }
            }
        }
        if (! description->clusterMap || ! run->glyphCount || run->glyphCount > 256u || description->stringLength > 512u)
            return S_OK;
        std::array<int, 256> clusterRoles{};
        clusterRoles.fill(-2);
        bool valid = true;
        for (UINT32 unit = 0; unit < description->stringLength; ++unit)
        {
            const auto glyph    = description->clusterMap[unit];
            const auto position = _drawing->displayOrigin + description->textPosition + unit - _textOffset;
            int role            = -1;
            for (const auto& ink : _drawing->inkRanges)
            {
                const auto roleIndex = static_cast<size_t>(ink.role);
                if (ink.display.first <= position && position < ink.display.last && roleIndex < _drawing->inkBrushes.size() && _drawing->inkBrushes[roleIndex])
                    role = static_cast<int>(roleIndex);
            }
            if (glyph >= run->glyphCount || (clusterRoles[glyph] != -2 && clusterRoles[glyph] != role))
            {
                valid = false;
                break;
            }
            clusterRoles[glyph] = role;
        }
        if (valid)
        {
            UINT32 glyph = 0u;
            while (glyph < run->glyphCount)
            {
                if (clusterRoles[glyph] == -2)
                {
                    valid = false;
                    break;
                }
                UINT32 next = glyph + 1u;
                while (next < run->glyphCount && clusterRoles[next] == -2)
                    ++next;
                glyph = next;
            }
        }
        output.clusterMap = valid;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DrawUnderline(void*, FLOAT, FLOAT, const DWRITE_UNDERLINE*, IUnknown*) noexcept override
    {
        ++_underlines;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DrawStrikethrough(void*, FLOAT, FLOAT, const DWRITE_STRIKETHROUGH*, IUnknown*) noexcept override
    {
        ++_strikes;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DrawInlineObject(void*, FLOAT, FLOAT, IDWriteInlineObject* object, BOOL, BOOL, IUnknown*) noexcept override
    {
        _inlineIdentity = _inlineIdentity || object == _positioning;
        return S_OK;
    }

private:
    ID2D1RenderTarget* _target{};
    std::wstring_view _expectedText;
    const LinkDrawing* _drawing{};
    IDWriteInlineObject* _positioning{};
    UINT32 _textOffset{};
    std::wstring_view _requestedFamily;
    std::array<SourceInkRunDiagnostic, 32> _runs{};
    UINT32 _runCount{}, _underlines{}, _strikes{};
    bool _inlineIdentity{};
};
#pragma warning(pop)

void TestRichTextLayoutPrototypeContracts()
{
    wil::com_ptr<IDWriteFactory> factory;
    THROW_IF_FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(factory.put())));
    Document document(L"# Heading\nRegular **bold** \u03b2 \U0001f600 "
                      L"a\u0301\n\u05d0\u05d1\u05d2 mixed text");
    PreparedLayout layout;
    layout.Prepare(factory.get(), Project(document.Snapshot(), document.Revision(), ViewMode::Rich), 300);
    Require(layout.Ready() && layout.Height() > 50, "real mixed-style DirectWrite layout");
    const auto& text = layout.Content().text;
    auto emoji       = text.find(L"\U0001f600");
    Require(layout.NextCluster(emoji) == emoji + 2, "surrogate cluster navigation");
    Require(layout.PreviousCluster(emoji + 2) == emoji, "surrogate reverse navigation");
    const auto accent = text.find(L"a\u0301");
    Require(layout.NextCluster(accent) == accent + 2, "combining cluster navigation");
    const auto caret = layout.Caret(0);
    Require(std::isfinite(caret.x) && caret.height > 18, "heading caret geometry");
    const auto hit = layout.HitTest(caret.x + 0.1f, caret.y + caret.height / 2);
    Require(hit.position == 0, "caret hit test");
    CaretGeometry checkedCaret{};
    Hit checkedHit{};
    Require(SUCCEEDED(layout.TryCaret(0u, checkedCaret)) && checkedCaret.x == caret.x && checkedCaret.y == caret.y && checkedCaret.height == caret.height &&
                SUCCEEDED(layout.TryHitTest(caret.x + 0.1f, caret.y + caret.height / 2, checkedHit)) && checkedHit.position == hit.position &&
                checkedHit.trailing == hit.trailing && checkedHit.inside == hit.inside,
            "checked caret and hit queries match ordinary geometry");
    const auto rectangles = layout.Range(0, text.size());
    Require(rectangles.size() >= 3, "multiline bidi selection geometry");
    std::vector<D2D1_RECT_F> checkedRectangles;
    Require(SUCCEEDED(layout.TryRange(0u, text.size(), checkedRectangles)) && checkedRectangles.size() == rectangles.size(),
            "checked range returns the same multiline geometry count");
    for (const auto& r : rectangles)
        Require(r.right >= r.left && r.bottom > r.top, "valid selection bounds");
    Require(layout.LineBoundary(0, false) == 0 && layout.LineBoundary(0, true) == 7, "line home and end");
    const auto generation = layout.Generation();
    layout.Prepare(factory.get(), Project(document.Snapshot(), document.Revision(), ViewMode::Rich), 80);
    Require(layout.Generation() == generation + 1, "new width prepares new layout");
    Reject([&] { return layout.TryPrepare(nullptr, {}, LayoutOptions{}); }, "null borrowed factory rejected");
    Require(layout.Generation() == generation + 1 && layout.Ready(), "failed preparation retains previous consistent layout");
    Reject(
        [&]
    {
        CaretGeometry output{};
        return layout.TryCaret(text.size() + 1000, output);
    },
        "invalid caret rejected");
    Hit invalidHit{42u, true, true};
    Require(layout.TryHitTest(std::numeric_limits<float>::quiet_NaN(), 0.0f, invalidHit) == E_INVALIDARG && invalidHit.position == 42u && invalidHit.trailing &&
                invalidHit.inside,
            "invalid hit coordinates preserve caller output");
    std::vector<D2D1_RECT_F> retainedRange{{1.f, 2.f, 3.f, 4.f}};
    Require(layout.TryRange(text.size() + 1u, text.size() + 2u, retainedRange) == E_INVALIDARG && retainedRange.size() == 1u &&
                retainedRange.front().left == 1.f,
            "invalid range preserves caller output");
    Document plain(L"MMMM"), strong(L"**MMMM**");
    PreparedLayout regular, bold;
    regular.Prepare(factory.get(), Project(plain.Snapshot(), 1, ViewMode::Rich), 500);
    bold.Prepare(factory.get(), Project(strong.Snapshot(), 1, ViewMode::Rich), 500);
    Require(bold.Caret(4).x > regular.Caret(4).x, "bold style changes actual glyph advances");
    Document empty;
    layout.Prepare(factory.get(), Project(empty.Snapshot(), 1, ViewMode::Rich), 100);
    Require(layout.Caret(0).height > 0, "empty document caret");
}
wil::com_ptr<IDWriteFactory> CreateRichTextTestFactory()
{
    wil::com_ptr<IDWriteFactory> factory;
    THROW_IF_FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(factory.put())));
    return factory;
}

void TestRichTextLayoutOptionsFailureAtomicityAndRetirement()
{
    const auto factory = CreateRichTextTestFactory();
    Document document(L"Plain **bold** \U0001f600");
    const auto projection = Project(document.Snapshot(), document.Revision(), ViewMode::Rich);
    PreparedLayout layout;
    Reject(
        [&]
    {
        std::size_t output{};
        return layout.TryPreviousCluster(0, output);
    },
        "unprepared reverse navigation rejects");
    Reject(
        [&]
    {
        std::size_t output{};
        return layout.TryNextCluster(0, output);
    },
        "unprepared navigation rejects");
    Reject(
        [&]
    {
        std::size_t output{};
        return layout.TryLineBoundary(0, false, output);
    },
        "unprepared line navigation rejects");
    Reject(
        [&]
    {
        Hit output{};
        return layout.TryHitTest(0, 0, output);
    },
        "unprepared hit test rejects");
    Reject(
        [&]
    {
        std::vector<D2D1_RECT_F> output;
        return layout.TryRange(0, 0, output);
    },
        "unprepared selection geometry rejects");
    Reject([&] { return layout.TryDraw(nullptr, nullptr, {}); }, "unprepared raster preparation rejects");
    LayoutOptions options;
    options.widthDip       = 360;
    options.fontFamily     = L"Consolas";
    options.codeFontFamily = L"Segoe UI";
    options.locale         = L"fr-FR";
    options.fontSizeDip    = 16;
    layout.Prepare(factory.get(), projection, options);
    const auto smallAdvance = layout.Caret(5).x;
    options.fontSizeDip     = 32;
    layout.Prepare(factory.get(), projection, options);
    Require(layout.Caret(5).x > smallAdvance * 1.5f, "caller font settings change real prepared geometry");
    const auto generation = layout.Generation();
    auto invalid          = options;
    invalid.widthDip      = std::numeric_limits<float>::quiet_NaN();
    Reject([&] { return layout.TryPrepare(factory.get(), projection, invalid); }, "nonfinite geometry rejected");
    invalid = options;
    invalid.fontFamily.clear();
    Reject([&] { return layout.TryPrepare(factory.get(), projection, invalid); }, "empty font family rejected");
    invalid        = options;
    invalid.locale = std::wstring(L"fr\0FR", 5);
    Reject([&] { return layout.TryPrepare(factory.get(), projection, invalid); }, "embedded NUL locale rejected");
    invalid                            = options;
    invalid.paragraphSpacingAfterLines = std::numeric_limits<float>::quiet_NaN();
    Reject([&] { return layout.TryPrepare(factory.get(), projection, invalid); }, "nonfinite semantic paragraph spacing rejected at public layout admission");
    invalid                    = options;
    invalid.listItemSpacingDip = 257.0f;
    Reject([&] { return layout.TryPrepare(factory.get(), projection, invalid); }, "out-of-range semantic list spacing rejected at public layout admission");
    invalid     = options;
    invalid.dpi = 0.f;
    Reject([&] { return layout.TryPrepare(factory.get(), projection, invalid); }, "invalid device DPI rejected at public layout admission");
    auto malformed                = projection;
    malformed.runs.front().length = projection.text.size() + 1;
    Reject([&] { return layout.TryPrepare(factory.get(), malformed, options); }, "out-of-range public style rejected");
    malformed                      = projection;
    malformed.runs.front().heading = 7;
    Reject([&] { return layout.TryPrepare(factory.get(), malformed, options); }, "invalid heading rejected");
    malformed = projection;
    malformed.text.assign(1, 0xd800);
    Reject([&] { return layout.TryPrepare(factory.get(), malformed, options); }, "invalid display UTF-16 rejected");
    malformed                         = projection;
    malformed.sourceToDisplay.front() = projection.text.size() + 1;
    Reject([&] { return layout.TryPrepare(factory.get(), malformed, options); }, "invalid source/display map rejected");
    malformed                   = projection;
    malformed.units.front().end = projection.source.size() + 1;
    Reject([&] { return layout.TryPrepare(factory.get(), malformed, options); }, "invalid display/source map rejected");
    malformed = projection;
    malformed.units.clear();
    Reject([&] { return layout.TryPrepare(factory.get(), malformed, options); }, "missing display mapping rejected");
    malformed                    = projection;
    malformed.runs.front().flags = 0x200;
    Reject([&] { return layout.TryPrepare(factory.get(), malformed, options); }, "unknown style bits rejected");
    malformed                     = projection;
    malformed.runs.front().start  = projection.text.size() - 1;
    malformed.runs.front().length = 1;
    Reject([&] { return layout.TryPrepare(factory.get(), malformed, options); }, "surrogate-splitting style rejected");
    Require(layout.Generation() == generation && layout.Caret(5).x > smallAdvance * 1.5f,
            "failed preparations retain matching previous projection and geometry");
    const auto source = document.Text();
    layout.Clear();
    Require(! layout.Ready() && layout.Height() == 0 && layout.Generation() == generation + 1, "clear retires layout and generation");
    Reject(
        [&]
    {
        CaretGeometry output{};
        return layout.TryCaret(0, output);
    },
        "retired caret rejected");
    Reject(
        [&]
    {
        std::size_t output{};
        return layout.TryPreviousCluster(0, output);
    },
        "retired navigation rejected");
    Require(document.Text() == source, "retiring prepared resources preserves document");
    layout.Prepare(factory.get(), projection, options);
    Require(layout.Ready() && layout.Content().revision == document.Revision(), "prepare resumes after retirement");
}

void TestRichTextLayoutBorrowedWarpTargetsAndDeviceReplacement()
{
    const auto factory = CreateRichTextTestFactory();
    Document document(L"# Shared layout\n**Unicode** \u03b2 \U0001f600");
    document.SetSelection({2, 2});
    document.ReplaceSelection(L"Owned ");
    const auto source    = document.Text();
    const auto selection = document.GetSelection();
    PreparedLayout layout;
    layout.Prepare(factory.get(), Project(document.Snapshot(), document.Revision(), ViewMode::Rich), 420);
    const auto generation = layout.Generation();
    // All device/target ownership is in this caller fixture. The same prepared
    // DirectWrite state must work with a second unrelated WARP device/target.
    for (unsigned view = 0; view < 2; ++view)
    {
        GraphicsFixture graphics;
        THROW_IF_FAILED(graphics.Create());
        wil::com_ptr<ID2D1Factory1> d2dFactory;
        THROW_IF_FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_PPV_ARGS(d2dFactory.put())));
        wil::com_ptr<IDXGIDevice> dxgiDevice;
        THROW_IF_FAILED(graphics.device.query_to(dxgiDevice.put()));
        wil::com_ptr<ID2D1Device> device;
        THROW_IF_FAILED(d2dFactory->CreateDevice(dxgiDevice.get(), device.put()));
        wil::com_ptr<ID2D1DeviceContext> context;
        THROW_IF_FAILED(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, context.put()));
        wil::com_ptr<IDXGISurface> surface;
        THROW_IF_FAILED(graphics.target.query_to(surface.put()));
        const auto properties = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                                        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        wil::com_ptr<ID2D1Bitmap1> bitmap;
        THROW_IF_FAILED(context->CreateBitmapFromDxgiSurface(surface.get(), &properties, bitmap.put()));
        context->SetTarget(bitmap.get());
        wil::com_ptr<ID2D1SolidColorBrush> brush;
        THROW_IF_FAILED(context->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), brush.put()));
        context->BeginDraw();
        context->Clear(D2D1::ColorF(0, 0));
        layout.Draw(context.get(), brush.get(), D2D1::Point2F(8, 8));
        THROW_IF_FAILED(context->EndDraw());
        std::vector<uint8_t> pixels;
        THROW_IF_FAILED(graphics.Read(pixels));
        std::size_t visible = 0;
        for (std::size_t i = 3; i < pixels.size(); i += 4)
            visible += pixels[i] != 0;
        Require(visible > 150, "actual borrowed-target text produces visible WARP pixels");
        Require(layout.Generation() == generation && document.Text() == source && document.GetSelection() == selection,
                "target replacement does not recreate layout or modify document");
    }
    Require(document.Undo() && document.Redo() && document.Text() == source, "history survives caller device retirement");
}

void TestRichTextSourceInkRendererMatchesCanonicalRaster()
{
    const auto factory = CreateRichTextTestFactory();
    Document document(L"alpha **beta** omega");
    const auto projection = Project(document.Snapshot(), document.Revision(), ViewMode::Source);
    PreparedLayout layout;
    LayoutOptions options;
    options.widthDip       = 420.0f;
    options.fontSizeDip    = 20.0f;
    options.fontFamily     = L"Consolas";
    options.codeFontFamily = L"Consolas";
    layout.Prepare(factory.get(), projection, options);
    PreparedLayout shared(layout);

    GraphicsFixture graphics;
    graphics.height = 1024u;
    THROW_IF_FAILED(graphics.Create());
    wil::com_ptr<ID2D1Factory1> d2dFactory;
    THROW_IF_FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_PPV_ARGS(d2dFactory.put())));
    wil::com_ptr<IDXGIDevice> dxgiDevice;
    THROW_IF_FAILED(graphics.device.query_to(dxgiDevice.put()));
    wil::com_ptr<ID2D1Device> device;
    THROW_IF_FAILED(d2dFactory->CreateDevice(dxgiDevice.get(), device.put()));
    wil::com_ptr<ID2D1DeviceContext> context;
    THROW_IF_FAILED(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, context.put()));
    wil::com_ptr<IDXGISurface> surface;
    THROW_IF_FAILED(graphics.target.query_to(surface.put()));
    const auto properties = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                                    D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    wil::com_ptr<ID2D1Bitmap1> bitmap;
    THROW_IF_FAILED(context->CreateBitmapFromDxgiSurface(surface.get(), &properties, bitmap.put()));
    context->SetTarget(bitmap.get());
    wil::com_ptr<ID2D1SolidColorBrush> white, red, green;
    THROW_IF_FAILED(context->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), white.put()));
    THROW_IF_FAILED(context->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Red), red.put()));
    THROW_IF_FAILED(context->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Green), green.put()));
    const std::array<D2D1_GRADIENT_STOP, 2> gradientStops{D2D1::GradientStop(0.0f, D2D1::ColorF(0.95f, 0.15f, 0.1f, 1.0f)),
                                                          D2D1::GradientStop(1.0f, D2D1::ColorF(0.1f, 0.25f, 0.95f, 0.65f))};
    wil::com_ptr<ID2D1GradientStopCollection> gradientStopCollection;
    THROW_IF_FAILED(context->CreateGradientStopCollection(gradientStops.data(), static_cast<UINT32>(gradientStops.size()), gradientStopCollection.put()));
    wil::com_ptr<ID2D1LinearGradientBrush> gradientInkBrush;
    THROW_IF_FAILED(context->CreateLinearGradientBrush(
        D2D1::LinearGradientBrushProperties(D2D1::Point2F(3.0f, 0.0f), D2D1::Point2F(42.0f, 24.0f)), gradientStopCollection.get(), gradientInkBrush.put()));
    gradientInkBrush->SetOpacity(0.72f);
    gradientInkBrush->SetTransform(D2D1::Matrix3x2F(1.0f, 0.03f, 0.16f, 1.0f, 1.25f, 0.75f));

    const std::array ink{TextInkRange{{0u, 5u}, TextInkRole::Accent}, TextInkRange{{6u, 14u}, TextInkRole::Link}};
    LinkDrawing drawing;
    Require(! drawing.directSourceInkPreview, "direct source renderer is disabled by default independently of source colors");
    drawing.directSourceInkPreview                               = true;
    drawing.brush                                                = red.get(); // RTE supplies its accent brush even when Source has no link runs.
    drawing.inkRanges                                            = ink;
    drawing.inkBrushes[static_cast<size_t>(TextInkRole::Accent)] = red.get();
    drawing.inkBrushes[static_cast<size_t>(TextInkRole::Link)]   = green.get();
    LinkDrawing legacy                                           = drawing;
    // A present, empty emphasis interval is inert in the legacy path and
    // deliberately opts out of the narrow source-only renderer.
    legacy.emphasis   = MarkdownRange{0u, 0u};
    const auto render = [&](const PreparedLayout& value, const LinkDrawing& presentation, D2D1_POINT_2F origin)
    {
        context->BeginDraw();
        context->Clear(D2D1::ColorF(0u, 0.0f));
        value.Draw(context.get(), white.get(), origin, &presentation);
        THROW_IF_FAILED(context->EndDraw());
        std::vector<uint8_t> pixels;
        THROW_IF_FAILED(graphics.Read(pixels));
        return pixels;
    };

    // Exercise the exact renderer helper used by PreparedLayout::Draw so the
    // oracle proves admission, fallback, and colored output rather than merely
    // comparing two paths that might both have fallen back.
    Document directDocument(L"alpha **beta** omega");
    const auto directProjection = Project(directDocument.Snapshot(), directDocument.Revision(), ViewMode::Source);
    auto positioned             = Microsoft::WRL::Make<SourceInkTestPositioning>();
    Require(positioned.Get() != nullptr, "test positioning object is allocated");
    const auto makeTestLayout = [&](const Projection& value, const LayoutOptions& layoutOptions, bool withPositioning)
    {
        wil::com_ptr<IDWriteTextFormat> format;
        THROW_IF_FAILED(factory->CreateTextFormat(layoutOptions.fontFamily.c_str(),
                                                  nullptr,
                                                  DWRITE_FONT_WEIGHT_NORMAL,
                                                  DWRITE_FONT_STYLE_NORMAL,
                                                  DWRITE_FONT_STRETCH_NORMAL,
                                                  layoutOptions.fontSizeDip,
                                                  L"en-us",
                                                  format.put()));
        THROW_IF_FAILED(format->SetReadingDirection(layoutOptions.readingDirection));
        THROW_IF_FAILED(format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING));
        THROW_IF_FAILED(format->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP));
        std::wstring layoutText;
        if (withPositioning)
            layoutText.assign(L"\ufffc\n");
        layoutText.append(value.text);
        wil::com_ptr<IDWriteTextLayout> result;
        THROW_IF_FAILED(
            factory->CreateTextLayout(layoutText.data(), static_cast<UINT32>(layoutText.size()), format.get(), layoutOptions.widthDip, 10000.0f, result.put()));
        if (withPositioning)
        {
            THROW_IF_FAILED(result->SetFontSize(0.01f, {0u, 2u}));
            THROW_IF_FAILED(result->SetInlineObject(positioned.Get(), {0u, 1u}));
        }
        else if (layoutOptions.lineHeightMultiplier > 0.0f)
        {
            const FLOAT ascent  = layoutOptions.fontSizeDip * 0.8f;
            const FLOAT descent = layoutOptions.fontSizeDip * 0.2f;
            const FLOAT height  = (std::max)(layoutOptions.fontSizeDip * layoutOptions.lineHeightMultiplier, ascent + descent);
            THROW_IF_FAILED(result->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, height, ascent + (height - ascent - descent) * 0.5f));
        }
        return result;
    };
    auto directOptions             = options;
    directOptions.fontFamily       = L"Consolas";
    directOptions.fontSizeDip      = 20.0f;
    directOptions.readingDirection = DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
    auto directDrawing             = drawing;
    directDrawing.displayOrigin    = 7u;
    const auto betaStart           = directProjection.text.find(L"**beta**");
    Require(betaStart != std::wstring::npos, "monospaced source fixture includes the second colored segment");
    const auto tailStart = directProjection.text.size() - 2u;
    const std::array directInk{TextInkRange{{7u, 12u}, TextInkRole::Accent},
                               TextInkRange{{7u + betaStart, 7u + betaStart + 8u}, TextInkRole::Link},
                               TextInkRange{{7u + tailStart, 7u + directProjection.text.size() + 4u}, TextInkRole::Accent}};
    directDrawing.inkRanges                                            = directInk;
    directDrawing.inkBrushes[static_cast<size_t>(TextInkRole::Accent)] = red.get();
    directDrawing.inkBrushes[static_cast<size_t>(TextInkRole::Link)]   = green.get();
    directDrawing.brush                                                = red.get();
    const auto compareDirectHelperWithCanonical                        = [&](const Projection& value,
                                                                             const LayoutOptions& layoutOptions,
                                                                             const LinkDrawing& presentation,
                                                                             IDWriteInlineObject* positioning,
                                                                             UINT32 textOffset,
                                                                             D2D1_POINT_2F origin)
    {
        auto fastLayout = makeTestLayout(value, layoutOptions, positioning != nullptr);
        context->BeginDraw();
        context->Clear(D2D1::ColorF(0u, 0.0f));
        const auto result =
            Detail::DrawSourceInkIfSupported(context.get(), white.get(), fastLayout.get(), positioning, textOffset, value, presentation, origin);
        if (result != Detail::SourceInkDrawResult::Drawn)
        {
            auto diagnostic = Microsoft::WRL::Make<SourceInkDiagnosticRenderer>(context.get(), value.text, &presentation, positioning, textOffset);
            Require(diagnostic.Get() != nullptr, "diagnostic renderer is allocated after bounded fixture rejection");
            const auto diagnosticResult = fastLayout->Draw(nullptr, diagnostic.Get(), origin.x, origin.y);
            std::cerr << std::format("[SOURCE INK FIXTURE] result={} diagnosticHr=0x{:08X} units={} ranges={} fontSize={} lineHeight={} offset={} runs={}\n",
                                     static_cast<unsigned>(result),
                                     static_cast<unsigned>(diagnosticResult),
                                     value.text.size(),
                                     presentation.inkRanges.size(),
                                     layoutOptions.fontSizeDip,
                                     layoutOptions.lineHeightMultiplier,
                                     textOffset,
                                     diagnostic->Runs().size());
            for (const auto& run : diagnostic->Runs())
                std::cerr << std::format(
                    "[SOURCE INK FIXTURE RUN] pos={} glyphs={} units={} bidi={} textMatch={} mono={} color={} effect={} sideways={} clusters={}\n",
                    run.position,
                    run.glyphCount,
                    run.stringLength,
                    run.bidiLevel,
                    run.textMatch,
                    run.monospaced,
                    run.colorFont,
                    run.effect,
                    run.sideways,
                    run.clusterMap);
        }
        Require(result == Detail::SourceInkDrawResult::Drawn, "eligible typography and ink input is admitted to the direct renderer");
        THROW_IF_FAILED(context->EndDraw());
        std::vector<uint8_t> fastPixels;
        THROW_IF_FAILED(graphics.Read(fastPixels));

        auto canonicalLayout         = makeTestLayout(value, layoutOptions, positioning != nullptr);
        const std::size_t displayEnd = presentation.displayOrigin + value.text.size();
        for (const auto& range : presentation.inkRanges)
        {
            const auto role = static_cast<std::size_t>(range.role);
            if (role >= presentation.inkBrushes.size() || ! presentation.inkBrushes[role])
                continue;
            const auto first = (std::max)(range.display.first, presentation.displayOrigin);
            const auto last  = (std::min)(range.display.last, displayEnd);
            if (first < last)
                THROW_IF_FAILED(canonicalLayout->SetDrawingEffect(
                    presentation.inkBrushes[role], {textOffset + static_cast<UINT32>(first - presentation.displayOrigin), static_cast<UINT32>(last - first)}));
        }
        context->BeginDraw();
        context->Clear(D2D1::ColorF(0u, 0.0f));
        context->DrawTextLayout(origin, canonicalLayout.get(), white.get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
        THROW_IF_FAILED(context->EndDraw());
        std::vector<uint8_t> canonicalPixels;
        THROW_IF_FAILED(graphics.Read(canonicalPixels));
        Require(fastPixels == canonicalPixels, "direct helper pixels equal the whole-layout DirectWrite ink oracle");
        return fastPixels;
    };
    auto directLayout = makeTestLayout(directProjection, directOptions, true);
    context->SetDpi(120.0f, 120.0f);
    context->SetTransform(D2D1::Matrix3x2F(1.25f, 0.0f, 0.0f, 1.25f, 0.37f, 0.63f));
    const auto directOrigin = D2D1::Point2F(8.375f, 8.625f);
    context->BeginDraw();
    context->Clear(D2D1::ColorF(0u, 0.0f));
    const auto directResult =
        Detail::DrawSourceInkIfSupported(context.get(), white.get(), directLayout.get(), positioned.Get(), 2u, directProjection, directDrawing, directOrigin);
    if (directResult != Detail::SourceInkDrawResult::Drawn)
    {
        auto diagnostic = Microsoft::WRL::Make<SourceInkDiagnosticRenderer>(context.get(), directProjection.text, &directDrawing, positioned.Get(), 2u);
        Require(diagnostic.Get() != nullptr, "diagnostic renderer is allocated after direct-path rejection");
        const HRESULT diagnosticResult = directLayout->Draw(nullptr, diagnostic.Get(), directOrigin.x, directOrigin.y);
        std::cerr << std::format("[SOURCE INK DIAGNOSTIC] helperResult={} layoutResult=0x{:08X} runs={} inlineIdentity={} underlines={} strikes={}\n",
                                 static_cast<unsigned>(directResult),
                                 static_cast<unsigned>(diagnosticResult),
                                 diagnostic->Runs().size(),
                                 diagnostic->InlineIdentity(),
                                 diagnostic->Underlines(),
                                 diagnostic->Strikes());
        std::cerr << std::format("[SOURCE INK INPUT] textLength={} textOffset={} displayOrigin={} inkRanges={} positioningPresent={}\n",
                                 directProjection.text.size(),
                                 2u,
                                 directDrawing.displayOrigin,
                                 directDrawing.inkRanges.size(),
                                 positioned.Get() != nullptr);
        for (const auto& inkRange : directDrawing.inkRanges)
            std::cerr << std::format("[SOURCE INK RANGE] first={} last={} role={} brushPresent={}\n",
                                     inkRange.display.first,
                                     inkRange.display.last,
                                     static_cast<unsigned>(inkRange.role),
                                     directDrawing.inkBrushes[static_cast<size_t>(inkRange.role)] != nullptr);
        for (const auto& run : diagnostic->Runs())
            std::cerr << std::format(
                "[SOURCE INK RUN] pos={} glyphs={} units={} bidi={} desc={} textMatch={} mono={} color={} effect={} sideways={} clusters={}\n",
                run.position,
                run.glyphCount,
                run.stringLength,
                run.bidiLevel,
                run.description,
                run.textMatch,
                run.monospaced,
                run.colorFont,
                run.effect,
                run.sideways,
                run.clusterMap);
    }
    Require(directResult == Detail::SourceInkDrawResult::Drawn, "supported positioned monospaced source actually takes the direct renderer pass");
    THROW_IF_FAILED(context->EndDraw());
    std::vector<uint8_t> directPixels;
    THROW_IF_FAILED(graphics.Read(directPixels));
    std::size_t coloredPixels = 0u;
    for (std::size_t index = 0u; index + 3u < directPixels.size(); index += 4u)
        coloredPixels += directPixels[index + 3u] != 0u &&
                         (directPixels[index + 2u] > directPixels[index + 1u] + 30u || directPixels[index + 1u] > directPixels[index + 2u] + 30u);
    Require(coloredPixels != 0u, "direct source pass paints visible role-colored glyph pixels");

    auto canonicalLayout = makeTestLayout(directProjection, directOptions, true);
    const auto betaLocal = betaStart + 2u;
    THROW_IF_FAILED(canonicalLayout->SetDrawingEffect(red.get(), {2u, 5u}));
    THROW_IF_FAILED(canonicalLayout->SetDrawingEffect(green.get(), {static_cast<UINT32>(betaLocal), 8u}));
    THROW_IF_FAILED(canonicalLayout->SetDrawingEffect(red.get(), {static_cast<UINT32>(tailStart + 2u), 2u}));
    context->BeginDraw();
    context->Clear(D2D1::ColorF(0u, 0.0f));
    context->DrawTextLayout(directOrigin, canonicalLayout.get(), white.get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    THROW_IF_FAILED(context->EndDraw());
    std::vector<uint8_t> canonicalPixels;
    THROW_IF_FAILED(graphics.Read(canonicalPixels));
    Require(directPixels == canonicalPixels, "direct subruns match canonical DirectWrite colored glyph pixels with prefix and nonzero display origin");

    LinkDrawing typographyDrawing                                          = drawing;
    typographyDrawing.brush                                                = red.get();
    typographyDrawing.inkBrushes[static_cast<size_t>(TextInkRole::Accent)] = red.get();
    typographyDrawing.inkBrushes[static_cast<size_t>(TextInkRole::Link)]   = green.get();
    const std::array<std::pair<FLOAT, FLOAT>, 2> typography{{{13.5f, 1.75f}, {20.0f, 0.0f}}};
    const std::array<D2D1_POINT_2F, 2> origins{D2D1::Point2F(8.125f, 8.375f), D2D1::Point2F(8.375f, 8.625f)};
    for (const auto& [fontSize, lineHeight] : typography)
    {
        auto typographyOptions                 = directOptions;
        typographyOptions.fontSizeDip          = fontSize;
        typographyOptions.lineHeightMultiplier = lineHeight;
        for (const FLOAT dpi : {96.0f, 120.0f, 144.0f, 192.0f})
        {
            context->SetDpi(dpi, dpi);
            context->SetTransform(D2D1::Matrix3x2F(1.25f, 0.0f, 0.0f, 1.25f, 0.37f, 0.63f));
            for (const auto origin : origins)
                static_cast<void>(compareDirectHelperWithCanonical(directProjection, typographyOptions, typographyDrawing, nullptr, 0u, origin));
        }
    }

    // A non-axis-aligned context transform and a separately transformed,
    // translucent gradient exercise segmented monochrome drawing with a
    // borrowed non-solid brush and a fractional baseline.
    const auto nonAxisTransform                                                   = D2D1::Matrix3x2F(1.0f, 0.07f, -0.05f, 1.0f, 0.37f, 0.63f);
    auto segmentedGradientDrawing                                                 = directDrawing;
    segmentedGradientDrawing.inkBrushes[static_cast<size_t>(TextInkRole::Accent)] = gradientInkBrush.get();
    for (const FLOAT dpi : {96.0f, 144.0f})
    {
        context->SetDpi(dpi, dpi);
        context->SetTransform(nonAxisTransform);
        static_cast<void>(
            compareDirectHelperWithCanonical(directProjection, directOptions, segmentedGradientDrawing, nullptr, 0u, D2D1::Point2F(8.375f, 8.625f)));
    }

    auto clippedInkDrawing = directDrawing;
    const std::array clippedInk{TextInkRange{{5u, 12u}, TextInkRole::Accent},
                                TextInkRange{{7u + betaStart, 7u + betaStart + 8u}, TextInkRole::Link},
                                TextInkRange{{7u + tailStart, 7u + directProjection.text.size() + 4u}, TextInkRole::Accent}};
    clippedInkDrawing.inkRanges = clippedInk;
    context->SetDpi(120.0f, 120.0f);
    context->SetTransform(D2D1::Matrix3x2F(1.25f, 0.0f, 0.0f, 1.25f, 0.37f, 0.63f));
    const auto clippedStartPixels = compareDirectHelperWithCanonical(directProjection, directOptions, clippedInkDrawing, positioned.Get(), 2u, directOrigin);
    Require(clippedStartPixels == directPixels, "ink span clipped from before the chunk start matches the exact in-range rendering");

    auto retainedOptions                 = directOptions;
    retainedOptions.fontSizeDip          = 13.5f;
    retainedOptions.lineHeightMultiplier = 1.75f;
    PreparedLayout retainedLayout;
    retainedLayout.Prepare(factory.get(), directProjection, retainedOptions);
    PreparedLayout oldLayoutCopy(retainedLayout);
    GraphicsFixture replacementGraphics;
    THROW_IF_FAILED(replacementGraphics.Create());
    wil::com_ptr<ID2D1Factory1> replacementD2dFactory;
    THROW_IF_FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_PPV_ARGS(replacementD2dFactory.put())));
    wil::com_ptr<IDXGIDevice> replacementDxgiDevice;
    THROW_IF_FAILED(replacementGraphics.device.query_to(replacementDxgiDevice.put()));
    wil::com_ptr<ID2D1Device> replacementDevice;
    THROW_IF_FAILED(replacementD2dFactory->CreateDevice(replacementDxgiDevice.get(), replacementDevice.put()));
    wil::com_ptr<ID2D1DeviceContext> replacementContext;
    THROW_IF_FAILED(replacementDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, replacementContext.put()));
    wil::com_ptr<IDXGISurface> replacementSurface;
    THROW_IF_FAILED(replacementGraphics.target.query_to(replacementSurface.put()));
    wil::com_ptr<ID2D1Bitmap1> replacementBitmap;
    THROW_IF_FAILED(replacementContext->CreateBitmapFromDxgiSurface(replacementSurface.get(), &properties, replacementBitmap.put()));
    replacementContext->SetTarget(replacementBitmap.get());
    wil::com_ptr<ID2D1SolidColorBrush> replacementWhite, replacementRed, replacementGreen;
    THROW_IF_FAILED(replacementContext->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), replacementWhite.put()));
    THROW_IF_FAILED(replacementContext->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Red), replacementRed.put()));
    THROW_IF_FAILED(replacementContext->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Green), replacementGreen.put()));
    LinkDrawing replacementDrawing                                          = typographyDrawing;
    replacementDrawing.brush                                                = replacementRed.get();
    replacementDrawing.inkBrushes[static_cast<size_t>(TextInkRole::Accent)] = replacementRed.get();
    replacementDrawing.inkBrushes[static_cast<size_t>(TextInkRole::Link)]   = replacementGreen.get();
    replacementContext->SetDpi(144.0f, 144.0f);
    replacementContext->SetTransform(D2D1::Matrix3x2F(1.25f, 0.0f, 0.0f, 1.25f, 0.37f, 0.63f));
    replacementContext->BeginDraw();
    replacementContext->Clear(D2D1::ColorF(0u, 0.0f));
    oldLayoutCopy.Draw(replacementContext.get(), replacementWhite.get(), directOrigin, &replacementDrawing);
    THROW_IF_FAILED(replacementContext->EndDraw());
    std::vector<uint8_t> copiedTargetPixels;
    THROW_IF_FAILED(replacementGraphics.Read(copiedTargetPixels));
    auto replacementRaw = makeTestLayout(directProjection, retainedOptions, false);
    replacementContext->BeginDraw();
    replacementContext->Clear(D2D1::ColorF(0u, 0.0f));
    const auto replacementResult = Detail::DrawSourceInkIfSupported(
        replacementContext.get(), replacementWhite.get(), replacementRaw.get(), nullptr, 0u, directProjection, replacementDrawing, directOrigin);
    Require(replacementResult == Detail::SourceInkDrawResult::Drawn, "fresh target and brushes admit the retained source layout copy");
    THROW_IF_FAILED(replacementContext->EndDraw());
    std::vector<uint8_t> replacementFastPixels;
    THROW_IF_FAILED(replacementGraphics.Read(replacementFastPixels));
    Require(replacementFastPixels == copiedTargetPixels, "old prepared copy matches direct rendering after device and target replacement");
    Require(std::ranges::any_of(replacementFastPixels, [](uint8_t value) { return value != 0u; }), "fresh target direct path paints visible glyph pixels");
    auto replacementCanonical = makeTestLayout(directProjection, retainedOptions, false);
    for (const auto& inkRange : replacementDrawing.inkRanges)
    {
        const auto role = static_cast<size_t>(inkRange.role);
        THROW_IF_FAILED(replacementCanonical->SetDrawingEffect(
            replacementDrawing.inkBrushes[role],
            {static_cast<UINT32>(inkRange.display.first), static_cast<UINT32>(inkRange.display.last - inkRange.display.first)}));
    }
    replacementContext->BeginDraw();
    replacementContext->Clear(D2D1::ColorF(0u, 0.0f));
    replacementContext->DrawTextLayout(directOrigin, replacementCanonical.get(), replacementWhite.get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    THROW_IF_FAILED(replacementContext->EndDraw());
    std::vector<uint8_t> replacementCanonicalPixels;
    THROW_IF_FAILED(replacementGraphics.Read(replacementCanonicalPixels));
    Require(replacementFastPixels == replacementCanonicalPixels, "fresh target direct helper remains pixel-identical to canonical ink rendering");

    const auto requirePreflightRejectsWithoutPainting = [&](const Projection& candidateProjection,
                                                            const LinkDrawing& candidateDrawing,
                                                            IDWriteTextLayout* candidateLayout,
                                                            IDWriteInlineObject* candidatePositioning,
                                                            UINT32 candidateTextOffset,
                                                            Detail::SourceInkDrawResult expected,
                                                            const char* message)
    {
        context->SetDpi(120.0f, 120.0f);
        context->SetTransform(D2D1::Matrix3x2F::Identity());
        context->BeginDraw();
        context->Clear(D2D1::ColorF(0u, 0.0f));
        const auto result = Detail::DrawSourceInkIfSupported(context.get(),
                                                             white.get(),
                                                             candidateLayout,
                                                             candidatePositioning,
                                                             candidateTextOffset,
                                                             candidateProjection,
                                                             candidateDrawing,
                                                             D2D1::Point2F(8.0f, 8.0f));
        Require(result == expected, message);
        THROW_IF_FAILED(context->EndDraw());
        std::vector<uint8_t> pixels;
        THROW_IF_FAILED(graphics.Read(pixels));
        bool empty = true;
        for (std::size_t index = 3u; index < pixels.size(); index += 4u)
            empty = empty && pixels[index] == 0u;
        Require(empty, "unsupported source renderer conditions reject before painting any glyphs");
    };

    Document mixedBidiDocument(L"alpha \u05d0\u05d1\u05d2 beta");
    const auto mixedBidiProjection = Project(mixedBidiDocument.Snapshot(), mixedBidiDocument.Revision(), ViewMode::Source);
    const auto mixedBetaStart      = mixedBidiProjection.text.find(L"beta");
    Require(mixedBetaStart != std::wstring::npos, "mixed-bidi source fixture includes trailing Latin text");
    const std::array mixedBidiInk{TextInkRange{{0u, 5u}, TextInkRole::Accent}, TextInkRange{{mixedBetaStart, mixedBetaStart + 4u}, TextInkRole::Link}};
    LinkDrawing mixedBidiDrawing;
    mixedBidiDrawing.brush                                                = red.get();
    mixedBidiDrawing.inkRanges                                            = mixedBidiInk;
    mixedBidiDrawing.inkBrushes[static_cast<size_t>(TextInkRole::Accent)] = red.get();
    mixedBidiDrawing.inkBrushes[static_cast<size_t>(TextInkRole::Link)]   = green.get();
    auto mixedBidiLayout                                                  = makeTestLayout(mixedBidiProjection, directOptions, true);
    auto mixedDiagnostic = Microsoft::WRL::Make<SourceInkDiagnosticRenderer>(context.get(), mixedBidiProjection.text, &mixedBidiDrawing, positioned.Get(), 2u);
    Require(mixedDiagnostic.Get() != nullptr, "mixed-bidi diagnostic renderer is allocated");
    context->BeginDraw();
    context->Clear(D2D1::ColorF(0u, 0.0f));
    const HRESULT mixedDiagnosticResult = mixedBidiLayout->Draw(nullptr, mixedDiagnostic.Get(), directOrigin.x, directOrigin.y);
    THROW_IF_FAILED(context->EndDraw());
    Require(SUCCEEDED(mixedDiagnosticResult) &&
                std::ranges::any_of(mixedDiagnostic->Runs(), [](const SourceInkRunDiagnostic& run) { return (run.bidiLevel & 1u) != 0u; }),
            "actual Hebrew text produces an observed odd-bidi glyph run");
    requirePreflightRejectsWithoutPainting(mixedBidiProjection,
                                           mixedBidiDrawing,
                                           mixedBidiLayout.get(),
                                           positioned.Get(),
                                           2u,
                                           Detail::SourceInkDrawResult::Rejected,
                                           "mixed Hebrew source stays on the whole-layout canonical renderer");
    PreparedLayout mixedBidiPrepared;
    mixedBidiPrepared.Prepare(factory.get(), mixedBidiProjection, directOptions);
    auto mixedBidiCanonical     = mixedBidiDrawing;
    mixedBidiCanonical.emphasis = MarkdownRange{0u, 0u};
    const auto mixedBidiPixels  = render(mixedBidiPrepared, mixedBidiDrawing, directOrigin);
    Require(mixedBidiPixels == render(mixedBidiPrepared, mixedBidiCanonical, directOrigin),
            "odd-bidi source uses the pixel-identical whole-layout canonical fallback");
    Require(std::ranges::any_of(mixedBidiPixels, [](uint8_t value) { return value != 0u; }), "mixed-bidi canonical fallback paints source pixels");

    Document boundaryDocument(L"a\u0301 fi");
    const auto boundaryProjection = Project(boundaryDocument.Snapshot(), boundaryDocument.Revision(), ViewMode::Source);
    const std::array boundaryInk{TextInkRange{{0u, 1u}, TextInkRole::Accent}};
    LinkDrawing boundaryDrawing;
    boundaryDrawing.inkRanges                                            = boundaryInk;
    boundaryDrawing.inkBrushes[static_cast<size_t>(TextInkRole::Accent)] = red.get();
    auto boundaryLayout                                                  = makeTestLayout(boundaryProjection, directOptions, false);
    requirePreflightRejectsWithoutPainting(boundaryProjection,
                                           boundaryDrawing,
                                           boundaryLayout.get(),
                                           nullptr,
                                           0u,
                                           Detail::SourceInkDrawResult::Rejected,
                                           "combining-cluster range boundary rejects before painting");

    const auto requireBoundedSpanAdmission = [&](std::size_t rangeCount, std::wstring_view lineBreak, Detail::SourceInkDrawResult expected, bool expectPaint)
    {
        FLOAT priorDpiX{}, priorDpiY{};
        context->GetDpi(&priorDpiX, &priorDpiY);
        D2D1_MATRIX_3X2_F priorTransform{};
        context->GetTransform(&priorTransform);
        const auto restoreContext = wil::scope_exit([&]() noexcept
        {
            context->SetDpi(priorDpiX, priorDpiY);
            context->SetTransform(priorTransform);
        });

        Projection manyLines;
        manyLines.mode = ViewMode::Source;
        std::vector<TextInkRange> manyInk;
        manyInk.reserve(rangeCount);
        for (std::size_t index = 0u; index < rangeCount; ++index)
        {
            if (index != 0u)
                manyLines.text.append(lineBreak);
            const auto first = manyLines.text.size();
            manyLines.text.push_back(L'x');
            manyInk.push_back({{first, first + 1u}, index % 2u ? TextInkRole::Link : TextInkRole::Accent});
        }
        manyLines.source = manyLines.text;
        LinkDrawing manyDrawing;
        manyDrawing.inkRanges                                            = manyInk;
        manyDrawing.inkBrushes[static_cast<size_t>(TextInkRole::Accent)] = red.get();
        manyDrawing.inkBrushes[static_cast<size_t>(TextInkRole::Link)]   = green.get();
        auto manyLayout                                                  = makeTestLayout(manyLines, directOptions, false);
        constexpr FLOAT testDpi                                          = 120.0f;
        context->SetDpi(testDpi, testDpi);
        context->SetTransform(D2D1::Matrix3x2F::Identity());
        const auto origin = D2D1::Point2F(8.0f, 8.0f);
        DWRITE_TEXT_METRICS metrics{};
        THROW_IF_FAILED(manyLayout->GetMetrics(&metrics));
        const FLOAT pixelsPerDip    = testDpi / 96.0f;
        const FLOAT targetWidthDip  = static_cast<FLOAT>(graphics.width) / pixelsPerDip;
        const FLOAT targetHeightDip = static_cast<FLOAT>(graphics.height) / pixelsPerDip;
        Require(metrics.lineCount == rangeCount && metrics.height > 0.0f && origin.x + metrics.left + metrics.width <= targetWidthDip &&
                    origin.y + metrics.top + metrics.height <= targetHeightDip,
                "DirectWrite metrics place every bounded-test line inside the target at the active DPI and origin");

        if (expected == Detail::SourceInkDrawResult::Drawn)
        {
            const auto pixels  = compareDirectHelperWithCanonical(manyLines, directOptions, manyDrawing, nullptr, 0u, origin);
            const bool painted = std::ranges::any_of(pixels, [](uint8_t value) { return value != 0u; });
            Require(painted == expectPaint, "admitted bounded source ink ranges paint the full canonical-comparison target");
        }
        else
        {
            requirePreflightRejectsWithoutPainting(
                manyLines, manyDrawing, manyLayout.get(), nullptr, 0u, expected, "more than thirty-two clipped ink spans reject before painting");
            Require(! expectPaint, "range overflow is expected to leave the target unpainted");
        }
    };
    requireBoundedSpanAdmission(26u, L"\n", Detail::SourceInkDrawResult::Drawn, true);
    requireBoundedSpanAdmission(32u, L"\n", Detail::SourceInkDrawResult::Drawn, true);
    requireBoundedSpanAdmission(26u, L"\r\n", Detail::SourceInkDrawResult::Drawn, true);
    requireBoundedSpanAdmission(33u, L"\n", Detail::SourceInkDrawResult::Rejected, false);

    const auto requireEmptyRunPolicy =
        [&](std::wstring_view source, std::wstring_view callbackText, UINT32 position, bool sideways, UINT32 bidi, bool withEffect, bool accepted)
    {
        LinkDrawing emptyDrawing;
        const std::array emptyInk{TextInkRange{{0u, 1u}, TextInkRole::Accent}};
        emptyDrawing.inkRanges                                            = emptyInk;
        emptyDrawing.inkBrushes[static_cast<size_t>(TextInkRole::Accent)] = red.get();
        Detail::SourceInkRenderer renderer(context.get(), white.get(), &emptyDrawing, nullptr, 0u, source);
        DWRITE_GLYPH_RUN run{};
        run.isSideways = sideways;
        run.bidiLevel  = bidi;
        DWRITE_GLYPH_RUN_DESCRIPTION description{};
        description.string       = callbackText.data();
        description.stringLength = static_cast<UINT32>(callbackText.size());
        description.textPosition = position;
        const auto result = renderer.DrawGlyphRun(nullptr, 0.0f, 0.0f, DWRITE_MEASURING_MODE_NATURAL, &run, &description, withEffect ? red.get() : nullptr);
        Require((result == S_OK) == accepted && renderer.Accepted() == accepted,
                "only exact source CR/LF callbacks without ink, effects, sideways or odd-bidi state are accepted");
    };
    requireEmptyRunPolicy(L"\n", L"\n", 0u, false, 0u, false, true);
    requireEmptyRunPolicy(L"\r", L"\r", 0u, false, 0u, false, true);
    requireEmptyRunPolicy(L"\r\n", L"\r\n", 0u, false, 0u, false, true);
    requireEmptyRunPolicy(L"a", L"\n", 0u, false, 0u, false, false);
    requireEmptyRunPolicy(L"\t", L"\t", 0u, false, 0u, false, false);
    requireEmptyRunPolicy(L"\n", L"\n", 1u, false, 0u, false, false);
    requireEmptyRunPolicy(L"\n", L"\n", 0u, true, 0u, false, false);
    requireEmptyRunPolicy(L"\n", L"\n", 0u, false, 1u, false, false);
    requireEmptyRunPolicy(L"\n", L"\n", 0u, false, 0u, true, false);

    auto selectionDrawing         = directDrawing;
    selectionDrawing.inkExclusion = MarkdownRange{8u, 12u};
    requirePreflightRejectsWithoutPainting(directProjection,
                                           selectionDrawing,
                                           directLayout.get(),
                                           positioned.Get(),
                                           2u,
                                           Detail::SourceInkDrawResult::NotApplicable,
                                           "selected source ink stays on the canonical renderer");

    Document colorDocument(L"\U0001f600\U0001f601");
    const auto colorProjection = Project(colorDocument.Snapshot(), colorDocument.Revision(), ViewMode::Source);
    const std::array colorInk{TextInkRange{{0u, colorProjection.text.size()}, TextInkRole::Accent}};
    LinkDrawing colorDrawing;
    colorDrawing.inkRanges                                            = colorInk;
    colorDrawing.inkBrushes[static_cast<size_t>(TextInkRole::Accent)] = red.get();
    auto colorOptions                                                 = directOptions;
    colorOptions.fontFamily                                           = L"Segoe UI";
    auto colorLayout                                                  = makeTestLayout(colorProjection, colorOptions, false);
    auto colorDiagnostic = Microsoft::WRL::Make<SourceInkDiagnosticRenderer>(context.get(), colorProjection.text, &colorDrawing, nullptr, 0u);
    Require(colorDiagnostic.Get() != nullptr, "color-font diagnostic renderer is allocated");
    context->BeginDraw();
    context->Clear(D2D1::ColorF(0u, 0.0f));
    THROW_IF_FAILED(colorLayout->Draw(nullptr, colorDiagnostic.Get(), 8.375f, 8.625f));
    THROW_IF_FAILED(context->EndDraw());
    const bool observedColorFont = std::ranges::any_of(colorDiagnostic->Runs(), [](const SourceInkRunDiagnostic& run) { return run.colorFont; });
    Require(observedColorFont, "emoji fixture is shaped by an actual DirectWrite color font");
    wil::com_ptr<ID2D1DeviceContext7> colorContext;
    const HRESULT colorContextQuery = context->QueryInterface(IID_PPV_ARGS(colorContext.put()));
    std::cerr << std::format("[SOURCE INK COLOR FIXTURE] colorFont={} deviceContext7={}\n", observedColorFont, SUCCEEDED(colorContextQuery));
    const auto colorFallbackOrigin    = D2D1::Point2F(8.375f, 8.625f);
    const auto colorFallbackTransform = D2D1::Matrix3x2F(1.25f, 0.0f, 0.0f, 1.25f, 0.37f, 0.63f);
    const auto drawCanonicalColor     = [&](D2D1_POINT_2F origin)
    {
        auto canonicalLayout = makeTestLayout(colorProjection, colorOptions, false);
        for (const auto& range : colorDrawing.inkRanges)
        {
            const auto first = (std::max)(range.display.first, colorDrawing.displayOrigin);
            const auto last  = (std::min)(range.display.last, colorDrawing.displayOrigin + colorProjection.text.size());
            if (first < last)
                THROW_IF_FAILED(
                    canonicalLayout->SetDrawingEffect(colorDrawing.inkBrushes[static_cast<size_t>(range.role)],
                                                      {static_cast<UINT32>(first - colorDrawing.displayOrigin), static_cast<UINT32>(last - first)}));
        }
        context->BeginDraw();
        context->Clear(D2D1::ColorF(0u, 0.0f));
        context->DrawTextLayout(origin, canonicalLayout.get(), white.get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
        THROW_IF_FAILED(context->EndDraw());
        std::vector<uint8_t> pixels;
        THROW_IF_FAILED(graphics.Read(pixels));
        return pixels;
    };
    if (SUCCEEDED(colorContextQuery))
    {
        for (const FLOAT dpi : {96.0f, 120.0f, 144.0f, 192.0f})
        {
            context->SetDpi(dpi, dpi);
            for (const auto transform : {D2D1::Matrix3x2F::Identity(), D2D1::Matrix3x2F(1.25f, 0.0f, 0.0f, 1.25f, 0.37f, 0.63f)})
            {
                context->SetTransform(transform);
                for (const auto origin : {D2D1::Point2F(8.125f, 8.375f), D2D1::Point2F(8.375f, 8.625f)})
                    static_cast<void>(compareDirectHelperWithCanonical(colorProjection, colorOptions, colorDrawing, nullptr, 0u, origin));
            }
        }

        auto gradientColorDrawing                                                 = colorDrawing;
        gradientColorDrawing.inkBrushes[static_cast<size_t>(TextInkRole::Accent)] = gradientInkBrush.get();
        for (const FLOAT dpi : {96.0f, 144.0f})
        {
            context->SetDpi(dpi, dpi);
            context->SetTransform(nonAxisTransform);
            static_cast<void>(
                compareDirectHelperWithCanonical(colorProjection, colorOptions, gradientColorDrawing, nullptr, 0u, D2D1::Point2F(8.375f, 8.625f)));
        }

        const auto positionedColorOrigin = D2D1::Point2F(8.375f, 8.625f);
        context->SetDpi(144.0f, 144.0f);
        context->SetTransform(D2D1::Matrix3x2F(1.25f, 0.0f, 0.0f, 1.25f, 0.37f, 0.63f));
        auto positionedColorLayout = makeTestLayout(colorProjection, colorOptions, true);
        auto positionedColorDiagnostic =
            Microsoft::WRL::Make<SourceInkDiagnosticRenderer>(context.get(), colorProjection.text, &colorDrawing, positioned.Get(), 2u, L"Segoe UI");
        Require(positionedColorDiagnostic.Get() != nullptr, "positioned color-font diagnostic renderer is allocated");
        context->BeginDraw();
        context->Clear(D2D1::ColorF(0u, 0.0f));
        THROW_IF_FAILED(positionedColorLayout->Draw(nullptr, positionedColorDiagnostic.Get(), positionedColorOrigin.x, positionedColorOrigin.y));
        THROW_IF_FAILED(context->EndDraw());
        const bool positionedColorDescription = std::ranges::any_of(positionedColorDiagnostic->Runs(), [](const SourceInkRunDiagnostic& run) {
            return run.colorFont && run.position >= 2u && run.textMatch && run.stringLength != 0u;
        });
        Require(positionedColorDescription, "positioned color glyph run retains its original description after the two-unit prefix");
        static_cast<void>(compareDirectHelperWithCanonical(colorProjection, colorOptions, colorDrawing, positioned.Get(), 2u, positionedColorOrigin));
    }
    else
    {
        requirePreflightRejectsWithoutPainting(colorProjection,
                                               colorDrawing,
                                               colorLayout.get(),
                                               nullptr,
                                               0u,
                                               Detail::SourceInkDrawResult::Rejected,
                                               "missing Direct2D 7 color context rejects before painting");
        PreparedLayout colorPrepared;
        colorPrepared.Prepare(factory.get(), colorProjection, colorOptions);
        context->SetDpi(144.0f, 144.0f);
        context->SetTransform(colorFallbackTransform);
        context->BeginDraw();
        context->Clear(D2D1::ColorF(0u, 0.0f));
        colorPrepared.Draw(context.get(), white.get(), colorFallbackOrigin, &colorDrawing);
        THROW_IF_FAILED(context->EndDraw());
        std::vector<uint8_t> preparedFallbackPixels;
        THROW_IF_FAILED(graphics.Read(preparedFallbackPixels));
        const auto canonicalColorPixels = drawCanonicalColor(colorFallbackOrigin);
        Require(preparedFallbackPixels == canonicalColorPixels, "missing Direct2D 7 reaches PreparedLayout's pixel-identical canonical color fallback");
    }
    const std::array splitColorInk{TextInkRange{{0u, 2u}, TextInkRole::Accent}, TextInkRange{{2u, 4u}, TextInkRole::Link}};
    auto splitColorDrawing                                               = colorDrawing;
    splitColorDrawing.inkRanges                                          = splitColorInk;
    splitColorDrawing.inkBrushes[static_cast<size_t>(TextInkRole::Link)] = green.get();
    requirePreflightRejectsWithoutPainting(colorProjection,
                                           splitColorDrawing,
                                           colorLayout.get(),
                                           nullptr,
                                           0u,
                                           Detail::SourceInkDrawResult::Rejected,
                                           "color-font runs with heterogeneous brushes reject before painting");

    // The rejection helper uses its own DPI/transform. Both color oracles below
    // must start from the same explicitly restored drawing state.
    context->SetDpi(144.0f, 144.0f);
    context->SetTransform(colorFallbackTransform);
    const auto colorFallbackReference = drawCanonicalColor(colorFallbackOrigin);
    context->BeginDraw();
    context->Clear(D2D1::ColorF(0u, 0.0f));
    const auto missingColorContextResult = Detail::DrawSourceInkIfSupported(context.get(),
                                                                            white.get(),
                                                                            colorLayout.get(),
                                                                            nullptr,
                                                                            0u,
                                                                            colorProjection,
                                                                            colorDrawing,
                                                                            colorFallbackOrigin,
                                                                            Detail::SourceInkColorContextLookup::Unavailable);
    Require(missingColorContextResult == Detail::SourceInkDrawResult::Rejected, "explicitly missing color-context capability rejects before paint");
    THROW_IF_FAILED(context->EndDraw());
    std::vector<uint8_t> missingColorContextPixels;
    THROW_IF_FAILED(graphics.Read(missingColorContextPixels));
    bool missingColorContextEmpty = true;
    for (std::size_t index = 3u; index < missingColorContextPixels.size(); index += 4u)
        missingColorContextEmpty = missingColorContextEmpty && missingColorContextPixels[index] == 0u;
    Require(missingColorContextEmpty, "forced capability-unavailable preflight leaves the target untouched before manual canonical fallback");

    auto colorFallbackLayout = makeTestLayout(colorProjection, colorOptions, false);
    THROW_IF_FAILED(colorFallbackLayout->SetDrawingEffect(red.get(), {0u, static_cast<UINT32>(colorProjection.text.size())}));
    context->BeginDraw();
    context->Clear(D2D1::ColorF(0u, 0.0f));
    context->DrawTextLayout(colorFallbackOrigin, colorFallbackLayout.get(), white.get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    THROW_IF_FAILED(context->EndDraw());
    std::vector<uint8_t> colorFallbackPixels;
    THROW_IF_FAILED(graphics.Read(colorFallbackPixels));
    Require(colorFallbackPixels == colorFallbackReference, "explicit capability refusal reaches pixel-identical canonical color-font drawing");

    const std::wstring_view mixedMarkup = L"**Caf\u00e9 \u6f22\u5b57 \U0001f600**";
    Document mixedFontDocument(L"// **Caf\u00e9 \u6f22\u5b57 \U0001f600**\r\nconst value = 42;\r\n");
    const auto mixedFontProjection = Project(mixedFontDocument.Snapshot(), mixedFontDocument.Revision(), ViewMode::Source);
    const auto mixedMarkupStart    = mixedFontProjection.text.find(mixedMarkup);
    Require(mixedMarkupStart != std::wstring::npos, "mixed-font Source fixture retains its exact colored markup substring");
    Require(mixedFontDocument.Text().find(L"\r\n") != std::wstring::npos, "mixed-font Source input retains its CRLF line breaks");
    Require(mixedFontProjection.text.find(L"\n") != std::wstring::npos, "mixed-font Source projection retains its normalized line break");
    Require(std::wstring_view(mixedFontProjection.text).substr(mixedMarkupStart, mixedMarkup.size()) == mixedMarkup,
            "mixed-font ink coordinates are derived from the displayed Source projection");
    const std::array mixedFontInk{TextInkRange{{mixedMarkupStart, mixedMarkupStart + mixedMarkup.size()}, TextInkRole::Accent}};
    LinkDrawing mixedFontDrawing;
    mixedFontDrawing.inkRanges                                            = mixedFontInk;
    mixedFontDrawing.inkBrushes[static_cast<size_t>(TextInkRole::Accent)] = red.get();
    auto mixedFontOptions                                                 = directOptions;
    mixedFontOptions.fontFamily                                           = L"Consolas";
    mixedFontOptions.fontSizeDip                                          = 16.0f;
    auto mixedFontLayout                                                  = makeTestLayout(mixedFontProjection, mixedFontOptions, false);
    auto mixedFontDiagnostic =
        Microsoft::WRL::Make<SourceInkDiagnosticRenderer>(context.get(), mixedFontProjection.text, &mixedFontDrawing, nullptr, 0u, L"Consolas");
    Require(mixedFontDiagnostic.Get() != nullptr, "mixed-font DirectWrite diagnostic renderer is allocated");
    context->SetDpi(96.0f, 96.0f);
    context->SetTransform(D2D1::Matrix3x2F::Identity());
    context->BeginDraw();
    context->Clear(D2D1::ColorF(0u, 0.0f));
    THROW_IF_FAILED(mixedFontLayout->Draw(nullptr, mixedFontDiagnostic.Get(), 8.375f, 8.625f));
    THROW_IF_FAILED(context->EndDraw());
    const bool mixedObservedConsolas = std::ranges::any_of(
        mixedFontDiagnostic->Runs(), [](const SourceInkRunDiagnostic& run) { return run.familyKnown && run.requestedFamily && ! run.cjkText; });
    const bool mixedObservedFallback = std::ranges::any_of(
        mixedFontDiagnostic->Runs(), [](const SourceInkRunDiagnostic& run) { return run.familyKnown && run.cjkText && ! run.requestedFamily; });
    const bool mixedObservedColor = std::ranges::any_of(mixedFontDiagnostic->Runs(), [](const SourceInkRunDiagnostic& run) { return run.colorFont; });
    Require(mixedObservedConsolas, "mixed-font Source fixture contains an actual Consolas run");
    Require(mixedObservedFallback, "mixed-font Source fixture routes CJK through a fallback face");
    Require(mixedObservedColor, "mixed-font Source fixture routes emoji through an actual color font");
    std::cerr << std::format("[SOURCE INK MIXED FONT FIXTURE] consolas={} cjkFallback={} colorFont={} crlf=true\n",
                             mixedObservedConsolas,
                             mixedObservedFallback,
                             mixedObservedColor);

    const auto mixedFontOrigin = D2D1::Point2F(8.375f, 8.625f);
    wil::com_ptr<ID2D1DeviceContext7> mixedColorContext;
    const HRESULT mixedColorContextQuery = context->QueryInterface(IID_PPV_ARGS(mixedColorContext.put()));
    std::vector<uint8_t> mixedColorReference;
    if (SUCCEEDED(mixedColorContextQuery))
    {
        mixedColorReference = compareDirectHelperWithCanonical(mixedFontProjection, mixedFontOptions, mixedFontDrawing, nullptr, 0u, mixedFontOrigin);
    }
    else
    {
        context->BeginDraw();
        context->Clear(D2D1::ColorF(0u, 0.0f));
        const auto unavailableMixedResult = Detail::DrawSourceInkIfSupported(
            context.get(), white.get(), mixedFontLayout.get(), nullptr, 0u, mixedFontProjection, mixedFontDrawing, mixedFontOrigin);
        Require(unavailableMixedResult == Detail::SourceInkDrawResult::Rejected, "missing target Direct2D 7 rejects mixed runs before painting");
        THROW_IF_FAILED(context->EndDraw());
        std::vector<uint8_t> noPartialMixedPixels;
        THROW_IF_FAILED(graphics.Read(noPartialMixedPixels));
        bool noPartialMixedPaint = true;
        for (std::size_t index = 3u; index < noPartialMixedPixels.size(); index += 4u)
            noPartialMixedPaint = noPartialMixedPaint && noPartialMixedPixels[index] == 0u;
        Require(noPartialMixedPaint, "missing Direct2D 7 leaves mixed-font Source output untouched before fallback");
    }

    context->BeginDraw();
    context->Clear(D2D1::ColorF(0u, 0.0f));
    const auto unavailableMixedResult = Detail::DrawSourceInkIfSupported(context.get(),
                                                                         white.get(),
                                                                         mixedFontLayout.get(),
                                                                         nullptr,
                                                                         0u,
                                                                         mixedFontProjection,
                                                                         mixedFontDrawing,
                                                                         mixedFontOrigin,
                                                                         Detail::SourceInkColorContextLookup::Unavailable);
    Require(unavailableMixedResult == Detail::SourceInkDrawResult::Rejected, "forced Direct2D 7 miss rejects mixed fonts during shared production preflight");
    THROW_IF_FAILED(context->EndDraw());
    std::vector<uint8_t> noPartialMixedPixels;
    THROW_IF_FAILED(graphics.Read(noPartialMixedPixels));
    bool noPartialMixedPaint = true;
    for (std::size_t index = 3u; index < noPartialMixedPixels.size(); index += 4u)
        noPartialMixedPaint = noPartialMixedPaint && noPartialMixedPixels[index] == 0u;
    Require(noPartialMixedPaint, "forced Direct2D 7 miss leaves no mixed-font partial pixels before canonical fallback");

    auto mixedFallbackLayout = makeTestLayout(mixedFontProjection, mixedFontOptions, false);
    THROW_IF_FAILED(mixedFallbackLayout->SetDrawingEffect(red.get(), {static_cast<UINT32>(mixedMarkupStart), static_cast<UINT32>(mixedMarkup.size())}));
    context->BeginDraw();
    context->Clear(D2D1::ColorF(0u, 0.0f));
    context->DrawTextLayout(mixedFontOrigin, mixedFallbackLayout.get(), white.get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    THROW_IF_FAILED(context->EndDraw());
    std::vector<uint8_t> mixedFallbackPixels;
    THROW_IF_FAILED(graphics.Read(mixedFallbackPixels));
    if (SUCCEEDED(mixedColorContextQuery))
        Require(mixedFallbackPixels == mixedColorReference, "mixed-font QI-miss follows the exact canonical color-enabled fallback pixels");

    PreparedLayout retainedMixedPrepared;
    retainedMixedPrepared.Prepare(factory.get(), mixedFontProjection, mixedFontOptions);
    PreparedLayout retainedMixedCopy(retainedMixedPrepared);
    LinkDrawing replacementMixedDrawing                                          = mixedFontDrawing;
    replacementMixedDrawing.inkBrushes[static_cast<size_t>(TextInkRole::Accent)] = replacementRed.get();
    wil::com_ptr<ID2D1DeviceContext7> replacementColorContext;
    const bool replacementHasColorContext7 = SUCCEEDED(replacementContext->QueryInterface(IID_PPV_ARGS(replacementColorContext.put())));
    std::cerr << std::format("[SOURCE INK SECOND TARGET] deviceContext7={} retainedCopy=true\n", replacementHasColorContext7);
    replacementContext->SetDpi(96.0f, 96.0f);
    replacementContext->SetTransform(D2D1::Matrix3x2F::Identity());
    replacementContext->BeginDraw();
    replacementContext->Clear(D2D1::ColorF(0u, 0.0f));
    retainedMixedCopy.Draw(replacementContext.get(), replacementWhite.get(), mixedFontOrigin, &replacementMixedDrawing);
    THROW_IF_FAILED(replacementContext->EndDraw());
    std::vector<uint8_t> retainedMixedPixels;
    THROW_IF_FAILED(replacementGraphics.Read(retainedMixedPixels));
    auto replacementMixedCanonical = makeTestLayout(mixedFontProjection, mixedFontOptions, false);
    THROW_IF_FAILED(
        replacementMixedCanonical->SetDrawingEffect(replacementRed.get(), {static_cast<UINT32>(mixedMarkupStart), static_cast<UINT32>(mixedMarkup.size())}));
    replacementContext->BeginDraw();
    replacementContext->Clear(D2D1::ColorF(0u, 0.0f));
    replacementContext->DrawTextLayout(mixedFontOrigin, replacementMixedCanonical.get(), replacementWhite.get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    THROW_IF_FAILED(replacementContext->EndDraw());
    std::vector<uint8_t> replacementMixedCanonicalPixels;
    THROW_IF_FAILED(replacementGraphics.Read(replacementMixedCanonicalPixels));
    Require(retainedMixedPixels == replacementMixedCanonicalPixels,
            "retained mixed-font layout copy on a second target matches independent canonical color-enabled layout pixels");

    auto proportionalOptions       = directOptions;
    proportionalOptions.fontFamily = L"Segoe UI";
    Document proportionalDocument(L"plain proportional source");
    const auto proportionalProjection = Project(proportionalDocument.Snapshot(), proportionalDocument.Revision(), ViewMode::Source);
    auto proportionalLayout           = makeTestLayout(proportionalProjection, proportionalOptions, false);
    const std::array proportionalMixedInk{TextInkRange{{0u, 5u}, TextInkRole::Accent},
                                          TextInkRange{{5u, proportionalProjection.text.size()}, TextInkRole::Link}};
    auto proportionalMixedDrawing                                               = colorDrawing;
    proportionalMixedDrawing.inkRanges                                          = proportionalMixedInk;
    proportionalMixedDrawing.inkBrushes[static_cast<size_t>(TextInkRole::Link)] = green.get();
    requirePreflightRejectsWithoutPainting(proportionalProjection,
                                           proportionalMixedDrawing,
                                           proportionalLayout.get(),
                                           nullptr,
                                           0u,
                                           Detail::SourceInkDrawResult::Rejected,
                                           "proportional source font rejects before painting");

    auto proportionalUniformDrawing = colorDrawing;
    const std::array proportionalUniformInk{TextInkRange{{0u, proportionalProjection.text.size()}, TextInkRole::Accent}};
    proportionalUniformDrawing.inkRanges = proportionalUniformInk;
    static_cast<void>(
        compareDirectHelperWithCanonical(proportionalProjection, proportionalOptions, proportionalUniformDrawing, nullptr, 0u, D2D1::Point2F(8.375f, 8.625f)));

    auto proportionalGradientDrawing                                                 = proportionalUniformDrawing;
    proportionalGradientDrawing.inkBrushes[static_cast<size_t>(TextInkRole::Accent)] = gradientInkBrush.get();
    for (const FLOAT dpi : {96.0f, 144.0f})
    {
        context->SetDpi(dpi, dpi);
        context->SetTransform(nonAxisTransform);
        static_cast<void>(compareDirectHelperWithCanonical(
            proportionalProjection, proportionalOptions, proportionalGradientDrawing, nullptr, 0u, D2D1::Point2F(8.375f, 8.625f)));
    }

    Document cjkDocument(L"plain proportional \u6f22\u5b57 fallback");
    const auto cjkProjection = Project(cjkDocument.Snapshot(), cjkDocument.Revision(), ViewMode::Source);
    auto cjkLayout           = makeTestLayout(cjkProjection, proportionalOptions, false);
    auto cjkDrawing          = proportionalUniformDrawing;
    const std::array cjkInk{TextInkRange{{0u, cjkProjection.text.size()}, TextInkRole::Accent}};
    cjkDrawing.inkRanges = cjkInk;
    auto cjkDiagnostic   = Microsoft::WRL::Make<SourceInkDiagnosticRenderer>(context.get(), cjkProjection.text, &cjkDrawing, nullptr, 0u, L"Segoe UI");
    Require(cjkDiagnostic.Get() != nullptr, "CJK fallback diagnostic renderer is allocated");
    context->BeginDraw();
    context->Clear(D2D1::ColorF(0u, 0.0f));
    THROW_IF_FAILED(cjkLayout->Draw(nullptr, cjkDiagnostic.Get(), 8.375f, 8.625f));
    THROW_IF_FAILED(context->EndDraw());
    const bool observedCjkFallback =
        std::ranges::any_of(cjkDiagnostic->Runs(), [](const SourceInkRunDiagnostic& run) { return run.familyKnown && run.cjkText && ! run.requestedFamily; });
    Require(observedCjkFallback, "CJK fixture actually uses a fallback face instead of the requested Segoe UI face");
    std::cerr << std::format("[SOURCE INK CJK FIXTURE] fallbackFace={} requestedFamily=Segoe UI\n", observedCjkFallback);
    for (const FLOAT dpi : {96.0f, 144.0f})
    {
        context->SetDpi(dpi, dpi);
        for (const auto transform : {D2D1::Matrix3x2F::Identity(), D2D1::Matrix3x2F(1.25f, 0.0f, 0.0f, 1.25f, 0.37f, 0.63f)})
        {
            context->SetTransform(transform);
            static_cast<void>(compareDirectHelperWithCanonical(cjkProjection, proportionalOptions, cjkDrawing, nullptr, 0u, D2D1::Point2F(8.375f, 8.625f)));
        }
    }
    auto cjkGradientDrawing                                                 = cjkDrawing;
    cjkGradientDrawing.inkBrushes[static_cast<size_t>(TextInkRole::Accent)] = gradientInkBrush.get();
    for (const FLOAT dpi : {96.0f, 144.0f})
    {
        context->SetDpi(dpi, dpi);
        context->SetTransform(nonAxisTransform);
        static_cast<void>(compareDirectHelperWithCanonical(cjkProjection, proportionalOptions, cjkGradientDrawing, nullptr, 0u, D2D1::Point2F(8.375f, 8.625f)));
    }
    context->SetDpi(144.0f, 144.0f);
    context->SetTransform(D2D1::Matrix3x2F::Identity());

    Document overflowDocument(std::wstring(300u, L'a'));
    const auto overflowProjection = Project(overflowDocument.Snapshot(), overflowDocument.Revision(), ViewMode::Source);
    auto overflowOptions          = directOptions;
    overflowOptions.widthDip      = 10000.0f;
    auto overflowLayout           = makeTestLayout(overflowProjection, overflowOptions, false);
    const std::array overflowInk{TextInkRange{{0u, 4u}, TextInkRole::Accent}};
    LinkDrawing overflowDrawing;
    overflowDrawing.inkRanges                                            = overflowInk;
    overflowDrawing.inkBrushes[static_cast<size_t>(TextInkRole::Accent)] = red.get();
    requirePreflightRejectsWithoutPainting(overflowProjection,
                                           overflowDrawing,
                                           overflowLayout.get(),
                                           nullptr,
                                           0u,
                                           Detail::SourceInkDrawResult::Rejected,
                                           "more than 256 glyphs reject before painting");

    context->SetDpi(120.0f, 144.0f);
    context->BeginDraw();
    context->Clear(D2D1::ColorF(0u, 0.0f));
    const auto asymmetricDpiResult =
        Detail::DrawSourceInkIfSupported(context.get(), white.get(), directLayout.get(), positioned.Get(), 2u, directProjection, directDrawing, directOrigin);
    Require(asymmetricDpiResult == Detail::SourceInkDrawResult::Rejected, "nonuniform DPI rejects before fast drawing");
    THROW_IF_FAILED(context->EndDraw());
    std::vector<uint8_t> asymmetricDpiPixels;
    THROW_IF_FAILED(graphics.Read(asymmetricDpiPixels));
    bool asymmetricEmpty = true;
    for (std::size_t index = 3u; index < asymmetricDpiPixels.size(); index += 4u)
        asymmetricEmpty = asymmetricEmpty && asymmetricDpiPixels[index] == 0u;
    Require(asymmetricEmpty, "nonuniform DPI fallback leaves the fast renderer target untouched");

    for (const auto family : {L"Consolas", L"Cascadia Mono"})
    {
        options.fontFamily     = family;
        options.codeFontFamily = family;
        for (const auto direction : {DWRITE_READING_DIRECTION_LEFT_TO_RIGHT, DWRITE_READING_DIRECTION_RIGHT_TO_LEFT})
        {
            options.readingDirection = direction;
            layout.Prepare(factory.get(), projection, options);
#if DXUI_ENABLE_DIAGNOSTICS
            auto canonicalDefault                   = drawing;
            canonicalDefault.directSourceInkPreview = false;
            const auto attemptsBefore               = Detail::testSourceInkRendererAttempts;
            const auto canonicalDefaultPixels       = render(layout, canonicalDefault, D2D1::Point2F(8.375f, 8.625f));
            Require(Detail::testSourceInkRendererAttempts == attemptsBefore, "default source coloring avoids direct-renderer preflight");
            const auto attemptsBeforePreview = Detail::testSourceInkRendererAttempts;
            const auto previewPixels         = render(layout, drawing, D2D1::Point2F(8.375f, 8.625f));
            Require(Detail::testSourceInkRendererAttempts > attemptsBeforePreview && previewPixels == canonicalDefaultPixels,
                    "explicit preview exercises the direct renderer while retaining canonical colored pixels");
#endif
            shared = layout;
            for (const FLOAT dpi : {96.0f, 120.0f, 144.0f, 192.0f})
            {
                context->SetDpi(dpi, dpi);
                for (const auto transform : {D2D1::Matrix3x2F::Identity(), D2D1::Matrix3x2F(1.25f, 0.0f, 0.0f, 1.25f, 0.37f, 0.63f)})
                {
                    context->SetTransform(transform);
                    const auto fastPixels   = render(layout, drawing, D2D1::Point2F(8.375f, 8.625f));
                    const auto legacyPixels = render(layout, legacy, D2D1::Point2F(8.375f, 8.625f));
                    Require(fastPixels == legacyPixels,
                            "source glyph splitting matches canonical DirectWrite pixels across font, direction, DPI, transform and fractional origin");
                    Require(render(shared, drawing, D2D1::Point2F(8.375f, 8.625f)) == fastPixels,
                            "copied prepared layouts draw the same source ink without retained brushes or altered canonical pixels");
                }
            }
        }
    }

    const auto requireLegacyPixels = [&](Document& candidateDocument, LayoutOptions candidateOptions, MarkdownRange inkRange, bool selected)
    {
        auto candidateProjection = Project(candidateDocument.Snapshot(), candidateDocument.Revision(), ViewMode::Source);
        layout.Prepare(factory.get(), candidateProjection, candidateOptions);
        const std::array candidateInk{TextInkRange{inkRange, TextInkRole::Accent}};
        LinkDrawing candidateDrawing;
        candidateDrawing.inkRanges                                            = candidateInk;
        candidateDrawing.inkBrushes[static_cast<size_t>(TextInkRole::Accent)] = red.get();
        if (selected)
            candidateDrawing.inkExclusion = inkRange;
        auto canonicalDrawing     = candidateDrawing;
        canonicalDrawing.emphasis = MarkdownRange{0u, 0u};
        Require(render(layout, candidateDrawing, D2D1::Point2F(8.375f, 8.625f)) == render(layout, canonicalDrawing, D2D1::Point2F(8.375f, 8.625f)),
                "unsupported source ink shape preserves the whole-layout canonical DirectWrite raster");
    };
    Document combining(L"a\u0301 fi alpha");
    requireLegacyPixels(combining, options, {0u, 1u}, false); // The ink boundary cuts one DirectWrite cluster.
    Document ligature(L"office fi");
    auto ligatureOptions       = options;
    ligatureOptions.fontFamily = L"Cascadia Code";
    requireLegacyPixels(ligature, ligatureOptions, {3u, 4u}, false);
    Document colorGlyph(L"plain \U0001f600 text");
    requireLegacyPixels(colorGlyph, options, {0u, 5u}, false);
    Document selectedSource(L"plain **selected** text");
    requireLegacyPixels(selectedSource, options, {6u, 14u}, true);
    auto proportional       = options;
    proportional.fontFamily = L"Segoe UI";
    Document proportionalSource(L"plain source text");
    requireLegacyPixels(proportionalSource, proportional, {0u, 5u}, false);
    Document overflow(std::wstring(300u, L'a'));
    auto wide     = options;
    wide.widthDip = 10000.0f;
    requireLegacyPixels(overflow, wide, {0u, 4u}, false);
    Document styledSource(L"plain styled source");
    auto styledProjection = Project(styledSource.Snapshot(), styledSource.Revision(), ViewMode::Source);
    styledProjection.runs.push_back({0u, 5u, Bold, 0u});
    layout.Prepare(factory.get(), styledProjection, options);
    const std::array styledInk{TextInkRange{{0u, 5u}, TextInkRole::Accent}};
    LinkDrawing styledDrawing;
    styledDrawing.inkRanges                                            = styledInk;
    styledDrawing.inkBrushes[static_cast<size_t>(TextInkRole::Accent)] = red.get();
    auto styledRawLayout                                               = makeTestLayout(styledProjection, options, false);
    requirePreflightRejectsWithoutPainting(styledProjection,
                                           styledDrawing,
                                           styledRawLayout.get(),
                                           nullptr,
                                           0u,
                                           Detail::SourceInkDrawResult::NotApplicable,
                                           "styled Source projection is not admitted to the direct renderer");
    auto styledLegacy     = styledDrawing;
    styledLegacy.emphasis = MarkdownRange{0u, 0u};
    Require(render(layout, styledDrawing, D2D1::Point2F(8.375f, 8.625f)) == render(layout, styledLegacy, D2D1::Point2F(8.375f, 8.625f)),
            "styled Source projections retain their canonical fallback raster");
    PreparedLayout styledCopy(layout);
    Require(render(styledCopy, styledLegacy, D2D1::Point2F(8.375f, 8.625f)) == render(layout, styledLegacy, D2D1::Point2F(8.375f, 8.625f)),
            "style changes keep shared copies on the canonical fallback raster");
}
} // namespace

void TestRichTextLayoutHostLocaleAndReadingDirection()
{
    wil::com_ptr<IDWriteFactory> factory;
    THROW_IF_FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(factory.put())));
    Document document(L"abc");
    const auto projection = Project(document.Snapshot(), document.Revision(), ViewMode::Source);
    PreparedLayout layout;
    LayoutOptions options;
    options.widthDip = 240;
    options.locale.clear(); // ControlHost uses DirectWrite's valid default locale.
    layout.Prepare(factory.get(), projection, options);
    const auto leadingX      = layout.Caret(0).x;
    options.readingDirection = DWRITE_READING_DIRECTION_RIGHT_TO_LEFT;
    layout.Prepare(factory.get(), projection, options);
    Require(layout.Caret(0).x > leadingX + 100, "host RTL direction changes real paragraph placement");
    const auto generation    = layout.Generation();
    options.readingDirection = static_cast<DWRITE_READING_DIRECTION>(99);
    Reject([&] { return layout.TryPrepare(factory.get(), projection, options); }, "invalid reading direction rejected");
    Require(layout.Generation() == generation && layout.Ready(), "direction failure keeps prior prepared geometry");
}

void TestRichTextLayoutUnicode17NavigationAndHitStops()
{
    const auto factory = CreateRichTextTestFactory();
    for (const std::wstring cluster : {L"\u1100\u1161\u11a8", L"\u0915\u094d\u0915", L"\U0001f469\u200d\U0001f469\u200d\U0001f467", L"a\u200d"})
    {
        Document document(L"A" + cluster + L"B");
        PreparedLayout layout;
        layout.Prepare(factory.get(), Project(document.Snapshot(), document.Revision(), ViewMode::Source), 600);
        const auto end = 1u + cluster.size();
        Require(layout.NextCluster(1) == end && layout.PreviousCluster(end) == 1,
                "prepared navigation uses complete Unicode graphemes independently of font glyph clusters");
        const auto first = layout.Caret(1), last = layout.Caret(end);
        for (size_t part = 0; part <= 12; ++part)
        {
            const auto hit = layout.HitTest(first.x + (last.x - first.x) * static_cast<float>(part) / 12.0f, first.y + first.height * 0.5f);
            Require(hit.position <= 1u || hit.position >= end, "mouse hit never stops inside a Unicode grapheme");
        }
        const auto scalarAcp = DxUi::StepToNextCodePoint(layout.Content().text, 1u);
        Require(layout.Caret(scalarAcp).height > 0 && ! layout.Range(1, end).empty(), "explicit scalar ACP geometry remains available to text services");
    }
}

void TestRichTextLayoutDeletionRangesAndRetirement()
{
    const auto factory = CreateRichTextTestFactory();
    PreparedLayout layout;
    Document document(L"Aa\u0301B");
    layout.Prepare(factory.get(), Project(document.Snapshot(), document.Revision(), ViewMode::Source), 240);
    for (const bool backwards : {false, true})
        Require(layout.DeletionRange(2u, backwards) == std::pair<size_t, size_t>{1u, 3u},
                "prepared deletion encloses an interior ACP independent of direction");
    Require(layout.DeletionRange(1u, true) == std::pair<size_t, size_t>{0u, 1u} && layout.DeletionRange(3u, false) == std::pair<size_t, size_t>{3u, 4u},
            "exact boundary deletion uses its preceding or following complete element");
    Reject(
        [&]
    {
        std::pair<std::size_t, std::size_t> output{};
        return layout.TryDeletionRange(5u, true, output);
    },
        "prepared deletion validates its display offset");
    layout.Clear();
    Reject(
        [&]
    {
        std::pair<std::size_t, std::size_t> output{};
        return layout.TryDeletionRange(0u, false, output);
    },
        "retirement invalidates prepared deletion queries");
}
void TestRichTextLayoutTrailingEmptyLineBoundary()
{
    const auto factory = CreateRichTextTestFactory();
    for (const auto text : {L"", L"a\n", L"a\r\n", L"# Heading\n# "})
    {
        Document document(text);
        PreparedLayout layout;
        layout.Prepare(factory.get(), Project(document.Snapshot(), document.Revision(), ViewMode::Rich), 240.0f);
        const auto& content = layout.Content();
        const auto end      = content.text.size();
        Require(layout.LineBoundary(end, false) == end && layout.LineBoundary(end, true) == end,
                "Home and End of a trailing empty display line stay at its caret, including hidden-only final source");
        const auto* retainedMember = &layout.Content();
        const auto* retainedText   = &layout.Content().text;
        layout.Clear();
        Require(&layout.Content() == retainedMember && &layout.Content().text == retainedText && retainedText->empty(),
                "retirement preserves projection member identity while releasing its active data");
        layout.Prepare(factory.get(), Project(document.Snapshot(), document.Revision(), ViewMode::Rich), 240.0f);
        Require(&layout.Content() == retainedMember && &layout.Content().text == retainedText, "preparation preserves projection object reference identity");
    }
}

void TestRichTextLayoutCaretAffinityAtSoftWrap()
{
    const auto factory = CreateRichTextTestFactory();
    Document document(L"alpha bravo charlie delta echo foxtrot golf hotel india juliet\nkilo lima");
    PreparedLayout layout;
    layout.Prepare(factory.get(), Project(document.Snapshot(), document.Revision(), ViewMode::Source), 160.0f);
    const auto& text = layout.Content().text;
    const auto wrap  = layout.LineBoundary(0u, true);
    Require(wrap > 0u && wrap < text.find(L'\n') && text[wrap - 1u] != L'\n', "the fixture's first visual line ends at a soft wrap");
    const auto first = layout.Caret(0u), downstream = layout.Caret(wrap), upstream = layout.Caret(wrap, CaretAffinity::Upstream);
    Require(downstream.y > first.y && downstream.x == layout.Caret(wrap, CaretAffinity::Downstream).x &&
                downstream.y == layout.Caret(wrap, CaretAffinity::Downstream).y,
            "Caret(position) is the Downstream affinity at the start of the next line");
    Require(upstream.y == first.y && upstream.x > layout.Caret(wrap - 1u).x && upstream.height == first.height,
            "Upstream places the soft-wrap caret at the end of the upper line");
    CaretGeometry checked{};
    Require(SUCCEEDED(layout.TryCaret(wrap, CaretAffinity::Upstream, checked)) && checked.x == upstream.x && checked.y == upstream.y,
            "checked Upstream geometry matches the contract query");
    const auto hard = text.find(L'\n') + 1u;
    for (const size_t position : {size_t{0u}, size_t{3u}, wrap - 1u, wrap + 1u, hard, text.size()})
    {
        const auto down = layout.Caret(position), up = layout.Caret(position, CaretAffinity::Upstream);
        Require(down.x == up.x && down.y == up.y && down.height == up.height, "away from a soft wrap, including a hard break, both affinities agree");
    }
    Require(FAILED(layout.TryCaret(text.size() + 1u, CaretAffinity::Upstream, checked)) && FAILED(layout.TryCaret(0u, static_cast<CaretAffinity>(7), checked)),
            "invalid positions and affinities are checked refusals");
    PreparedDocumentLayout retained;
    retained.Prepare(factory.get(), document.Snapshot(), document.Revision(), ViewMode::Source, LayoutOptions{.widthDip = 160.0f});
    const auto retainedWrap = retained.LineBoundary(0u, true);
    Require(retainedWrap == wrap && retained.Caret(wrap, CaretAffinity::Upstream).y == retained.Caret(0u).y &&
                retained.Caret(wrap).y == retained.Caret(wrap, CaretAffinity::Downstream).y && retained.Caret(wrap).y > retained.Caret(0u).y,
            "document layouts carry the same affinity through their chunks");
}

void TestRichTextLayoutCopyMoveOwnership()
{
    using namespace DxUi::RichText;
    const auto factory = CreateRichTextTestFactory();
    Document document(L"**owned** \U0001f600\nsecond");
    PreparedLayout original;
    original.Prepare(factory.get(), Project(document.Snapshot(), document.Revision(), ViewMode::Rich), 240.0f);
    const auto height = original.Height();
    PreparedLayout copied(original), assigned;
    assigned = copied;
    original.Clear();
    copied.Clear();
    Require(assigned.Ready() && assigned.Height() == height && assigned.Content().source == document.Text(),
            "copied layout owns independent source/index/retirement state and keeps immutable DirectWrite geometry alive");
    const auto* member = &assigned.Content();
    PreparedLayout moved(std::move(assigned));
    Require(! assigned.Ready() && assigned.Content().text.empty() && moved.Ready() && moved.Height() == height && &assigned.Content() == member,
            "move construction preserves member identity and leaves a safely retired source");
    PreparedLayout target;
    const auto* targetMember = &target.Content();
    target                   = std::move(moved);
    Require(target.Ready() && ! moved.Ready() && moved.Content().text.empty() && &target.Content() == targetMember,
            "move assignment transfers geometry without moving the destination projection member");
    auto* self = &target;
    target     = *self;
    target     = std::move(*self);
    Require(target.Ready() && target.Height() == height && target.Content().source == document.Text(), "self copy/move preserve the complete layout");
}
void TestPreparedFlowchartSdkBudgetAndLifetime()
{
    PreparedFlowchartTests::BudgetAndLifecycle(Require);
    PreparedFlowchartTests::RepeatedEdgeLabels(Require);
}
void TestPreparedFlowchartIndependentSdkRasterOracle()
{
    PreparedFlowchartTests::RasterOracle(Require);
}
void TestPreparedFlowchartBorrowedWarpTargets()
{
    PreparedFlowchartTests::BorrowedTargets(Require);
}
void TestPreparedFlowchartEdgeLabelsCannotBeObscured()
{
    PreparedFlowchartTests::EdgeLabelRasterOracle(Require);
    PreparedFlowchartTests::LineStyleRasterOracle(Require);
    PreparedFlowchartTests::CardinalityRaster(Require);
    PreparedFlowchartTests::GroupRaster(Require);
    PreparedFlowchartTests::SequenceRaster(Require);
    PreparedFlowchartTests::PieRaster(Require);
    PreparedFlowchartTests::ErRaster(Require);
    PreparedFlowchartTests::GanttRaster(Require);
    PreparedFlowchartTests::TimelineRaster(Require);
    PreparedFlowchartTests::MindmapRaster(Require);
    PreparedFlowchartTests::NodeStrokeRaster(Require);
    PreparedFlowchartTests::ExpandedShapeRaster(Require);
    PreparedFlowchartTests::LegacyPolygonRaster(Require);
    PreparedFlowchartTests::StyledLabelRaster(Require);
    PreparedFlowchartTests::ThemeStyleRaster(Require);
    PreparedFlowchartTests::PaletteRaster(Require);
    PreparedFlowchartTests::ConfiguredLabelWidth(Require);
    PreparedFlowchartTests::StateNoteRaster(Require);
}
void TestRichTextLayoutTransientLinkInkAndUnderlineRestoreSharedState()
{
    const auto factory = CreateRichTextTestFactory();
    Document document(L"link plain");
    auto projection = Project(document.Snapshot(), document.Revision(), ViewMode::Rich);
    projection.runs.clear();
    projection.runs.push_back({0u, 4u, Link, 0u});
    projection.runs.push_back({4u, 6u, Regular, 0u});
    PreparedLayout layout;
    layout.Prepare(factory.get(), projection, 420.0f, 24.0f);
    PreparedLayout shared(layout);
    const auto generation    = layout.Generation();
    const auto originalCaret = layout.Caret(4u);
    GraphicsFixture graphics;
    THROW_IF_FAILED(graphics.Create());
    wil::com_ptr<ID2D1Factory1> d2dFactory;
    THROW_IF_FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_PPV_ARGS(d2dFactory.put())));
    wil::com_ptr<IDXGIDevice> dxgiDevice;
    THROW_IF_FAILED(graphics.device.query_to(dxgiDevice.put()));
    wil::com_ptr<ID2D1Device> device;
    THROW_IF_FAILED(d2dFactory->CreateDevice(dxgiDevice.get(), device.put()));
    wil::com_ptr<ID2D1DeviceContext> context;
    THROW_IF_FAILED(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, context.put()));
    wil::com_ptr<IDXGISurface> surface;
    THROW_IF_FAILED(graphics.target.query_to(surface.put()));
    const auto properties = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                                    D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    wil::com_ptr<ID2D1Bitmap1> bitmap;
    THROW_IF_FAILED(context->CreateBitmapFromDxgiSurface(surface.get(), &properties, bitmap.put()));
    context->SetTarget(bitmap.get());
    wil::com_ptr<ID2D1SolidColorBrush> white, red;
    THROW_IF_FAILED(context->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), white.put()));
    THROW_IF_FAILED(context->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Red), red.put()));
    const auto render = [&](const PreparedLayout& value, const LinkDrawing* drawing)
    {
        context->BeginDraw();
        context->Clear(D2D1::ColorF(0u, 0.0f));
        value.Draw(context.get(), white.get(), D2D1::Point2F(8.0f, 8.0f), drawing);
        THROW_IF_FAILED(context->EndDraw());
        std::vector<uint8_t> pixels;
        THROW_IF_FAILED(graphics.Read(pixels));
        return pixels;
    };
    const auto persistent = render(layout, nullptr);
    LinkDrawing dormant;
    dormant.underline    = false;
    const auto unadorned = render(layout, &dormant);
    Require(persistent != unadorned, "native DirectWrite removes the actual link underline in dormant presentation");
    Require(render(shared, nullptr) == persistent, "drawing restores canonical styles on the SDK layout shared with copies");
    dormant.hover = MarkdownRange{0u, 4u};
    Require(render(layout, &dormant) == persistent, "hover draws the exact native persistent underline");
    dormant.hover.reset();
    dormant.caret = MarkdownRange{0u, 4u};
    Require(render(layout, &dormant) == persistent, "caret draws the same native underline without hand-painted geometry");
    dormant.caret.reset();
    dormant.brush = red.get();
    Require(render(layout, &dormant) != unadorned && render(shared, nullptr) == persistent,
            "link ink is borrowed only during synchronous rasterization and never leaks to another view");
    dormant.brush         = nullptr;
    dormant.emphasis      = MarkdownRange{5u, 10u};
    dormant.emphasisBrush = red.get();
    Require(render(layout, &dormant) != unadorned && render(shared, nullptr) == persistent,
            "active paragraph ink is borrowed and restored with no duplicate glyph overpainting");
    Require(layout.Generation() == generation && layout.Caret(4u).x == originalCaret.x && layout.Caret(4u).height == originalCaret.height,
            "decoration and emphasis preserve all prepared glyph geometry");
    projection.runs.front().flags |= Underline;
    layout.Prepare(factory.get(), projection, 420.0f, 24.0f);
    dormant.emphasis.reset();
    dormant.emphasisBrush = nullptr;
    Require(render(layout, &dormant) == render(layout, nullptr), "explicit underline survives hover-only link policy");
    const auto normal = render(layout, nullptr);
    const std::array inkRanges{TextInkRange{{5u, 10u}, TextInkRole::Accent}};
    dormant.inkRanges                                            = inkRanges;
    dormant.inkBrushes[static_cast<size_t>(TextInkRole::Accent)] = red.get();
    Require(render(layout, &dormant) != normal && render(layout, nullptr) == normal,
            "prepared source ink borrows brushes and restores shared DirectWrite drawing state");

    const auto plainProjection = Project(document.Snapshot(), document.Revision(), ViewMode::Source);
    Require(std::ranges::none_of(plainProjection.runs, [](const auto& run) { return (run.flags & Link) != 0u; }),
            "plain source fixture has no link drawing transaction");
    PreparedLayout plain;
    plain.Prepare(factory.get(), plainProjection, 420.0f, 24.0f);
    PreparedLayout plainShared(plain);
    const auto plainGeneration      = plain.Generation();
    const auto plainCaret           = plain.Caret(4u);
    const auto plainRange           = plain.Range(0u, plainProjection.text.size());
    const auto plainPixels          = render(plain, nullptr);
    const auto requirePlainGeometry = [&]
    {
        const auto caret = plain.Caret(4u);
        const auto range = plain.Range(0u, plainProjection.text.size());
        Require(plain.Generation() == plainGeneration && plain.Content().source == document.Text() && plainShared.Content().source == document.Text() &&
                    caret.x == plainCaret.x && caret.y == plainCaret.y && caret.height == plainCaret.height && range.size() == plainRange.size(),
                "plain decoration preserves source, shared copy and prepared caret geometry");
        for (size_t index = 0u; index < range.size(); ++index)
            Require(range[index].left == plainRange[index].left && range[index].top == plainRange[index].top && range[index].right == plainRange[index].right &&
                        range[index].bottom == plainRange[index].bottom,
                    "plain decoration preserves every source range rectangle");
    };
    const auto requirePlainPixels = [&](const LinkDrawing& drawing, const char* message)
    {
        Require(render(plain, &drawing) == plainPixels && render(plainShared, nullptr) == plainPixels, message);
        requirePlainGeometry();
    };
    LinkDrawing plainDrawing;
    plainDrawing.underline = false;
    requirePlainPixels(plainDrawing, "dormant link policy leaves plain paragraph pixels canonical");
    plainDrawing.brush = red.get();
    requirePlainPixels(plainDrawing, "accent link policy without link runs leaves plain paragraph pixels canonical");
    plainDrawing.emphasis      = MarkdownRange{plainProjection.text.size(), plainProjection.text.size() + 4u};
    plainDrawing.emphasisBrush = red.get();
    requirePlainPixels(plainDrawing, "nonintersecting emphasis leaves plain paragraph pixels canonical");
    plainDrawing.emphasis.reset();
    plainDrawing.emphasisBrush = nullptr;
    plainDrawing.inkRanges     = inkRanges;
    requirePlainPixels(plainDrawing, "prepared ink without an effective role brush leaves plain paragraph pixels canonical");
    plainDrawing.inkBrushes[static_cast<size_t>(TextInkRole::Accent)] = red.get();
    plainDrawing.inkExclusion                                         = MarkdownRange{5u, 10u};
    requirePlainPixels(plainDrawing, "fully excluded prepared ink leaves plain paragraph and shared-copy pixels canonical");
    plainDrawing.inkExclusion   = MarkdownRange{7u, 10u};
    const auto partialInkPixels = render(plain, &plainDrawing);
    const std::array partialInkRanges{TextInkRange{{5u, 7u}, TextInkRole::Accent}};
    plainDrawing.inkRanges = partialInkRanges;
    plainDrawing.inkExclusion.reset();
    Require(partialInkPixels != plainPixels && render(plainShared, &plainDrawing) == partialInkPixels && render(plainShared, nullptr) == plainPixels,
            "partially excluded valid ink changes only its surviving range and restores shared canonical pixels");
    requirePlainGeometry();
    plain.Clear();
    Require(! plain.Ready() && plainShared.Ready() && render(plainShared, nullptr) == plainPixels && plainShared.Content().source == document.Text(),
            "retiring the plain owner preserves the shared layout's restored pixels and source");
}
void TestRichTextSourceInkPreparationRolesAndCapacity()
{
    const auto parse = [](std::wstring_view source, MarkdownProfile profile = MarkdownProfile::Gfm029)
    {
        MarkdownParser parser;
        parser.Begin(source, 1u, profile);
        for (size_t turn = 0u; turn < 100000u; ++turn)
            if (parser.Advance().status == MarkdownPreparationStatus::Complete)
                return parser.Published();
        throw std::runtime_error("source ink syntax fixture did not complete");
    };
    const std::wstring source = L"# Heading\r\n\r\n- **strong** [label](https://example.invalid/a\\(b\\))\r\n";
    const auto syntax         = parse(source);
    Detail::RichSourceInk ink;
    std::vector<TextInkRange> previousInk(0u);
    const auto rememberInk         = [&] { previousInk.assign(ink.Ranges().begin(), ink.Ranges().end()); };
    const auto previousInkIsIntact = [&]
    { return std::ranges::equal(previousInk, ink.Ranges(), [](const auto& a, const auto& b) { return a.display == b.display && a.role == b.role; }); };
    size_t turns = 0u;
    rememberInk();
    while (! ink.Advance(syntax, [](size_t value) { return value; }))
    {
        Require(ink.LastWork() <= Detail::RichSourceInk::WorkPerTurn, "source ink shares one bounded preparation budget");
        ++turns;
        Require(previousInkIsIntact() && turns < 1000u, "staged source ink never publishes partial ranges");
    }
    Require(ink.LastWork() <= Detail::RichSourceInk::WorkPerTurn, "final source ink turn stays within its work budget");
    const auto roleAt = [&](size_t offset) -> std::optional<TextInkRole>
    {
        for (const auto& range : ink.Ranges())
            if (range.display.first <= offset && offset < range.display.last)
                return range.role;
        return std::nullopt;
    };
    Require(roleAt(0u) == TextInkRole::Accent, "ATX heading marker receives accent ink");
    Require(roleAt(source.find(L"- ")) == TextInkRole::Accent, "list marker receives accent ink");
    Require(roleAt(source.find(L"**")) == TextInkRole::Subtle, "strong delimiter receives subtle ink");
    Require(roleAt(source.find(L"https:")) == TextInkRole::Link && roleAt(source.find(L"\\(")) == TextInkRole::Link,
            "escaped explicit-link destination receives exact source link ink");
    Require(! roleAt(source.find(L"Heading")) && ! roleAt(source.find(L"strong")), "ordinary heading and strong content retain their normal ink");
    size_t previous = 0u;
    for (const auto& range : ink.Ranges())
    {
        Require(previous <= range.display.first && range.display.first < range.display.last && range.display.last <= source.size(),
                "published source ink is bounded, sorted and disjoint");
        previous = range.display.last;
    }
    rememberInk();
    bool complete       = true;
    const auto identity = [](size_t value, size_t& mapped) -> HRESULT
    {
        mapped = value;
        return S_OK;
    };
    Require(ink.TryAdvance(syntax, identity, complete, MarkdownRange{source.size(), 0u}) == E_INVALIDARG && complete && previousInkIsIntact() &&
                ink.Current(syntax) && ink.Covers(0u, source.size()),
            "invalid source ink window preserves the complete publication and output flag");
    complete = true;
    Require(ink.TryAdvance(syntax, identity, complete, MarkdownRange{0u, source.size() + 1u}) == E_INVALIDARG && complete && previousInkIsIntact() &&
                ink.Current(syntax) && ink.Covers(0u, source.size()),
            "out-of-range source ink window preserves the complete publication and output flag");
    const auto replacementSyntax = parse(L"# replacement with **visible** ink\n");
    size_t mapCalls              = 0u;
    const auto refuseMapping     = [&](size_t, size_t&) -> HRESULT
    {
        ++mapCalls;
        return E_ACCESSDENIED;
    };
    HRESULT result      = S_OK;
    size_t refusalTurns = 0u;
    do
    {
        complete = true;
        result   = ink.TryAdvance(replacementSyntax, refuseMapping, complete);
        Require(++refusalTurns < 1000u, "checked source ink mapping reaches its refusal");
    } while (result == S_OK && ! complete);
    Require(result == E_ACCESSDENIED && mapCalls > 0u && complete && previousInkIsIntact() && ink.Current(syntax) && ink.Covers(0u, source.size()),
            "checked mapper refusal preserves the previous source ink publication and output flag");
    turns = 0u;
    do
    {
        Require(ink.TryAdvance(replacementSyntax, identity, complete) == S_OK, "checked source ink retry succeeds");
        Require(++turns < 1000u, "checked source ink retry completes in bounded turns");
    } while (! complete);
    Require(ink.Current(replacementSyntax) && ink.Covers(0u, replacementSyntax->Source().size()) && ! ink.Ranges().empty(),
            "healthy mapper retry publishes replacement source ink");
    const std::wstring nativeSyntax = L"www.example.com user@example.com \\(x\\)\n\n\\[\ny\n\\]\n";
    const auto nativeInkSyntax      = parse(nativeSyntax, MarkdownProfile::RichMarkdown);
    rememberInk();
    while (! ink.Advance(nativeInkSyntax, [](size_t value) { return value; }))
        Require(ink.LastWork() <= Detail::RichSourceInk::WorkPerTurn, "native source ink remains cooperatively prepared");
    for (const auto text : {std::wstring_view(L"www.example.com"), std::wstring_view(L"user@example.com")})
    {
        const auto first = nativeSyntax.find(text);
        Require(roleAt(first) == TextInkRole::Link && roleAt(first + text.size() - 1u) == TextInkRole::Link,
                "bare URL and email source receive link ink at both exact boundaries");
    }
    for (const auto marker : {L"\\(", L"\\)", L"\\[", L"\\]"})
    {
        const auto first = nativeSyntax.find(marker);
        Require(roleAt(first) == TextInkRole::Subtle && roleAt(first + 1u) == TextInkRole::Subtle,
                "escaped math source delimiters receive two-unit subtle ink");
    }
    Require(! roleAt(nativeSyntax.find(L"x\\)")) && ! roleAt(nativeSyntax.find(L"y\n\\]")),
            "ordinary mathematical source retains its normal ink between delimiter pairs");

    // Bracketed display delimiters embedded in a paragraph are ordinary source, not a math object.
    const std::wstring literalBrackets = L"prose \\[y\\] remains literal\n";
    const auto literalSyntax           = parse(literalBrackets, MarkdownProfile::RichMarkdown);
    rememberInk();
    while (! ink.Advance(literalSyntax, [](size_t value) { return value; }))
        Require(ink.LastWork() <= Detail::RichSourceInk::WorkPerTurn, "literal bracket source ink remains cooperatively prepared");
    const auto literalFirst = literalBrackets.find(L"\\[");
    const auto literalLast  = literalBrackets.find(L"\\]");
    Require(! roleAt(literalFirst) && ! roleAt(literalFirst + 1u) && ! roleAt(literalLast) && ! roleAt(literalLast + 1u),
            "inline bracket escapes remain literal instead of receiving display math ink");
    const std::wstring listFixture = L"- outer\n  - nested\n-\t- tab nested\n12. ordered\n> - quoted\n- [x] task\n";
    const auto listSyntax          = parse(listFixture);
    const std::array<std::wstring_view, 7> markers{L"-", L"-", L"-", L"-", L"12.", L"-", L"-"};
    const std::array<size_t, 7> markerOffsets{listFixture.find(L"- outer"),
                                              listFixture.find(L"- nested"),
                                              listFixture.find(L"-\t- tab nested"),
                                              listFixture.find(L"- tab nested"),
                                              listFixture.find(L"12."),
                                              listFixture.find(L"- quoted"),
                                              listFixture.find(L"- [x]")};
    for (size_t index = 0u; index < markers.size(); ++index)
    {
        Require(markerOffsets[index] != std::wstring::npos, "list marker fixture offset exists");
        const auto found = std::ranges::find_if(listSyntax->Nodes(),
                                                [&](const auto& node)
        {
            return node.block.kind == MarkdownBlockKind::ListItem && node.block.info.first == markerOffsets[index] &&
                   node.block.info.last == markerOffsets[index] + markers[index].size() &&
                   listFixture.substr(node.block.info.first, node.block.info.last - node.block.info.first) == markers[index];
        });
        Require(found != listSyntax->Nodes().end(), "list parser publishes exact source ranges for nested, ordered, quote, tab and task markers");
    }
    turns = 0u;
    rememberInk();
    while (! ink.Advance(listSyntax, [](size_t value) { return value; }))
    {
        Require(ink.LastWork() <= Detail::RichSourceInk::WorkPerTurn && previousInkIsIntact(),
                "list marker preparation remains bounded and preserves the previous publication while pending");
        ++turns;
    }
    for (const auto offset : markerOffsets)
    {
        const auto found = std::ranges::any_of(
            ink.Ranges(), [&](const auto& range) { return range.role == TextInkRole::Accent && range.display.first <= offset && offset < range.display.last; });
        Require(found, "each parsed list marker receives accent ink at its exact source offset");
    }

    std::wstring longCode(700u, L'`');
    longCode += L"x";
    longCode.append(700u, L'`');
    const auto longCodeSyntax = parse(longCode);
    turns                     = 0u;
    rememberInk();
    while (! ink.Advance(longCodeSyntax, [](size_t value) { return value; }))
    {
        Require(ink.LastWork() <= Detail::RichSourceInk::WorkPerTurn && previousInkIsIntact(),
                "long inline delimiter scan yields without partial ranges or budget overflow");
        ++turns;
    }
    const auto codeRoleAt = [&](size_t offset)
    {
        return std::ranges::any_of(
            ink.Ranges(), [&](const auto& range) { return range.role == TextInkRole::Subtle && range.display.first <= offset && offset < range.display.last; });
    };
    Require(turns >= 2u && ink.LastWork() <= Detail::RichSourceInk::WorkPerTurn && codeRoleAt(0u) && codeRoleAt(699u) && ! codeRoleAt(700u),
            "long code delimiter runs are colored exactly after resumable scanning");

    std::wstring manyChildren = L"[";
    for (size_t i = 0u; i < 300u; ++i)
        manyChildren.append(L"**x** ");
    manyChildren.append(L"](https://example.invalid/");
    manyChildren.append(1400u, L'a');
    manyChildren.append(L")");
    const auto manyChildrenSyntax = parse(manyChildren);
    turns                         = 0u;
    rememberInk();
    while (! ink.Advance(manyChildrenSyntax, [](size_t value) { return value; }))
    {
        Require(ink.LastWork() <= Detail::RichSourceInk::WorkPerTurn && previousInkIsIntact(),
                "link label and destination scans share the bounded turn budget");
        ++turns;
    }
    const auto linkedRoleAt = [&](size_t offset)
    {
        return std::ranges::any_of(
            ink.Ranges(), [&](const auto& range) { return range.role == TextInkRole::Link && range.display.first <= offset && offset < range.display.last; });
    };
    const auto destination = manyChildren.find(L"https:");
    Require(turns >= 3u && ink.LastWork() <= Detail::RichSourceInk::WorkPerTurn && linkedRoleAt(destination) && linkedRoleAt(manyChildren.find_last_of(L'a')),
            "many-child link and long destination publish exact link ink after yielding");

    std::wstring mergeFixture;
    for (size_t i = 0u; i < 6000u; ++i)
        mergeFixture.append(L"```\nx\n```\n");
    const auto mergeSyntax = parse(mergeFixture);
    turns                  = 0u;
    rememberInk();
    while (! ink.Advance(mergeSyntax, [](size_t value) { return value; }))
    {
        Require(ink.LastWork() <= Detail::RichSourceInk::WorkPerTurn && previousInkIsIntact(),
                "incremental event merge does not publish partial ranges or exceed its per-turn budget");
        ++turns;
    }
    Require(turns > 200u && ink.LastWork() <= Detail::RichSourceInk::WorkPerTurn && ! ink.Ranges().empty(),
            "multiple merge passes complete incrementally for a dense admitted source");

    const std::vector<TextInkRange> wholeInk(ink.Ranges().begin(), ink.Ranges().end());
    Detail::RichSourceInk windowed;
    for (const auto first : {std::size_t{0u}, std::size_t{30001u}, mergeFixture.size() - 40u})
    {
        const MarkdownRange window{first, first + 40u};
        const std::vector<TextInkRange> previousWindow(windowed.Ranges().begin(), windowed.Ranges().end());
        turns = 0u;
        while (! windowed.Advance(mergeSyntax, [](size_t value) { return value; }, window))
        {
            Require(windowed.LastWork() <= Detail::RichSourceInk::WorkPerTurn && ++turns < 1000u,
                    "windowed source ink shares its bounded metadata and scan budget");
            Require(
                std::ranges::equal(previousWindow, windowed.Ranges(), [](const auto& a, const auto& b) { return a.display == b.display && a.role == b.role; }),
                "scrolling retains the preceding complete source ink publication");
        }
        std::vector<TextInkRange> expected(0u);
        for (const auto& range : wholeInk)
        {
            const MarkdownRange clipped{(std::max)(window.first, range.display.first), (std::min)(window.last, range.display.last)};
            if (clipped.first < clipped.last)
                expected.push_back({clipped, range.role});
        }
        Require(! expected.empty() && expected.size() <= 10u && windowed.Covers(window.first, window.last) &&
                    std::ranges::equal(expected, windowed.Ranges(), [](const auto& a, const auto& b) { return a.display == b.display && a.role == b.role; }),
                "deep source windows publish exact independently clipped whole-source roles with bounded retained spans");
    }

    // Keep the published window independently identifiable while a distant
    // replacement spends multiple turns staging and its second mapping fails.
    Detail::RichSourceInk transactional;
    const MarkdownRange windowA{0u, 40u}, windowB{30001u, 30041u};
    const auto finishWindow = [&](MarkdownRange window)
    {
        bool done    = false;
        size_t steps = 0u;
        while (! done)
        {
            Require(transactional.TryAdvance(mergeSyntax, identity, done, window) == S_OK && ++steps < 1000u,
                    "checked windowed source ink completes within its work budget");
        }
    };
    finishWindow(windowA);
    const std::vector<TextInkRange> retainedA(transactional.Ranges().begin(), transactional.Ranges().end());
    const auto retainsA = [&]
    {
        return transactional.Current(mergeSyntax) && transactional.Covers(windowA.first, windowA.last) && ! transactional.Covers(windowB.first, windowB.last) &&
               std::ranges::equal(retainedA, transactional.Ranges(), [](const auto& a, const auto& b) { return a.display == b.display && a.role == b.role; });
    };
    Require(! retainedA.empty() && retainsA(), "first window establishes a complete source ink publication");
    bool done = true;
    Require(transactional.TryAdvance(mergeSyntax, identity, done, windowB) == S_OK && ! done && transactional.Pending() && retainsA(),
            "distant replacement begins without replacing the first publication");
    transactional.CancelPending();
    Require(! transactional.Pending() && retainsA(), "cancelling a replacement retains its predecessor and coverage");
    done = true;
    Require(transactional.TryAdvance(mergeSyntax, identity, done, windowB) == S_OK && ! done && transactional.Pending() && retainsA(),
            "distant replacement can restart after cancellation");
    done = false;
    Require(transactional.TryAdvance(mergeSyntax, identity, done, windowA) == S_OK && done && ! transactional.Pending() && retainsA(),
            "requesting the covered window cancels obsolete staging and returns its cached publication");
    size_t endpointCalls    = 0u;
    const auto refuseSecond = [&](size_t value, size_t& mapped) -> HRESULT
    {
        if (++endpointCalls == 2u)
            return E_ACCESSDENIED;
        mapped = value;
        return S_OK;
    };
    size_t pendingTurns = 0u;
    HRESULT refusal     = S_OK;
    do
    {
        done    = true;
        refusal = transactional.TryAdvance(mergeSyntax, refuseSecond, done, windowB);
        Require(++pendingTurns < 1000u, "second-endpoint refusal is reached in bounded turns");
        if (refusal == S_OK && ! done)
            Require(transactional.Pending() && retainsA(), "every pending turn retains the first window");
    } while (refusal == S_OK && ! done);
    Require(pendingTurns > 1u && refusal == E_ACCESSDENIED && endpointCalls == 2u && done && ! transactional.Pending() && retainsA(),
            "second mapping refusal after multiple turns preserves output and the prior window");
    finishWindow(windowB);
    Require(transactional.Current(mergeSyntax) && transactional.Covers(windowB.first, windowB.last) && ! transactional.Covers(windowA.first, windowA.last) &&
                ! transactional.Ranges().empty(),
            "healthy retry replaces the publication with the requested distant window");
    transactional.Clear();
    Require(! transactional.Current(mergeSyntax) && ! transactional.Covers(windowB.first, windowB.last) && transactional.Ranges().empty() &&
                ! transactional.Pending(),
            "clear retires the window publication identity and ranges");

    std::wstring crowded;
    for (size_t i = 0u; i < 10000u; ++i)
        crowded.append(L"# `x`\n");
    Require(crowded.size() <= Document::MaximumUnits, "source ink overflow fixture stays within the admitted Markdown source limit");
    const auto crowdedSyntax = parse(crowded);
    turns                    = 0u;
    rememberInk();
    while (! ink.Advance(crowdedSyntax, [](size_t value) { return value; }))
    {
        Require(ink.LastWork() <= Detail::RichSourceInk::WorkPerTurn && previousInkIsIntact(), "capacity-bound source ink yields without partial publication");
        Require(++turns < 10000u, "capacity fallback remains bounded");
    }
    Require(ink.LastWork() <= Detail::RichSourceInk::WorkPerTurn && ink.Ranges().empty() && ! ink.Pending(),
            "source ink capacity overflow falls back to the complete ordinary view");
    Require(ink.Current(crowdedSyntax) && ink.Covers(0u, crowded.size()), "capacity fallback publishes the replacement identity and complete coverage");
    Require(ink.Advance(crowdedSyntax, [](size_t value) { return value; }) && ink.Ranges().empty(), "capacity rejection coalesces for exact syntax identity");
    ink.Clear();
    Require(! ink.Pending() && ink.Ranges().empty() && ! ink.Current(crowdedSyntax) && ! ink.Covers(0u, crowded.size()),
            "source retirement cancels staged and published ink and its identity");
}
void TestRichTextDocumentLinePitchMatchesCanonicalAcrossChunks()
{
    const auto factory = CreateRichTextTestFactory();
    std::wstring source;
    for (unsigned line = 0u; line < 180u; ++line)
        source.append(L"0123456789 abcdefghijklmnopqrstuvwxyz\n");
    Document document(source);
    const auto projection = Project(document.Snapshot(), document.Revision(), ViewMode::Source);
    LayoutOptions options;
    options.widthDip             = 280.0f;
    options.fontSizeDip          = 16.0f;
    options.lineHeightMultiplier = 1.65f;
    // W7.3: chunks sit at the exact sum of the line heights before them; one whole layout sums its 180 line tops in single
    // precision. Their coordinates agree within the contract's 1/64 DIP plus that accumulation (half a unit per line).
    constexpr float kPitchTolerance = 1.0f / 64.0f + 180.0f * 0.5f / 2048.0f;
    PreparedLayout canonical;
    canonical.Prepare(factory.get(), projection, options);
    PreparedDocumentLayout retained;
    retained.Prepare(factory.get(), document.Snapshot(), document.Revision(), ViewMode::Source, options);
    Require(! retained.UsesWholeGeometry() && ! retained.UsesWholeRaster() && retained.LastPreparation().wholeLayoutsPrepared == 0u &&
                retained.LastPreparation().preparedChunks > 1u && std::abs(retained.Height() - canonical.Height()) <= kPitchTolerance,
            "explicit Source line pitch retains bounded chunks and the canonical document height");
    for (const size_t position : {size_t{0u}, size_t{1024u}, size_t{2048u}, size_t{4096u}, source.size()})
    {
        const auto expected = canonical.Caret(position), actual = retained.Caret(position);
        Require(expected.x == actual.x && std::abs(expected.y - actual.y) <= kPitchTolerance && expected.height == actual.height,
                "line pitch and caret geometry stay canonical across all three chunk boundaries");
        const auto expectedHit = canonical.HitTest(expected.x + .1f, expected.y + expected.height * .5f);
        const auto actualHit   = retained.HitTest(expected.x + .1f, expected.y + expected.height * .5f);
        Require(expectedHit.position == actualHit.position && expectedHit.trailing == actualHit.trailing && expectedHit.inside == actualHit.inside,
                "uniform chunk hit testing retains the canonical source position and affinity");
        const auto last          = std::min(position + 10u, source.size());
        const auto expectedRange = canonical.Range(position, last), actualRange = retained.Range(position, last);
        Require(expectedRange.size() == actualRange.size(), "uniform chunk selection keeps canonical rectangle ownership");
        for (size_t index = 0u; index < expectedRange.size(); ++index)
            Require(expectedRange[index].left == actualRange[index].left && std::abs(expectedRange[index].top - actualRange[index].top) <= kPitchTolerance &&
                        expectedRange[index].right == actualRange[index].right &&
                        std::abs(expectedRange[index].bottom - actualRange[index].bottom) <= kPitchTolerance,
                    "uniform chunk selection retains canonical coordinates");
    }
    GraphicsFixture graphics;
    THROW_IF_FAILED(graphics.Create());
    wil::com_ptr<ID2D1Factory1> d2dFactory;
    THROW_IF_FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_PPV_ARGS(d2dFactory.put())));
    wil::com_ptr<IDXGIDevice> dxgi;
    THROW_IF_FAILED(graphics.device.query_to(dxgi.put()));
    wil::com_ptr<ID2D1Device> device;
    THROW_IF_FAILED(d2dFactory->CreateDevice(dxgi.get(), device.put()));
    wil::com_ptr<ID2D1DeviceContext> context;
    THROW_IF_FAILED(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, context.put()));
    wil::com_ptr<IDXGISurface> surface;
    THROW_IF_FAILED(graphics.target.query_to(surface.put()));
    const auto properties = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                                    D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    wil::com_ptr<ID2D1Bitmap1> bitmap;
    THROW_IF_FAILED(context->CreateBitmapFromDxgiSurface(surface.get(), &properties, bitmap.put()));
    context->SetTarget(bitmap.get());
    wil::com_ptr<ID2D1SolidColorBrush> brush;
    THROW_IF_FAILED(context->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), brush.put()));
    // W7.3: chunk pixels are compared with a fresh preparation of the same chunking (the incremental oracle's reference),
    // not with one whole layout, whose single-precision line tops may round to other device pixels.
    PreparedDocumentLayout fresh;
    fresh.Prepare(factory.get(), document.Snapshot(), document.Revision(), ViewMode::Source, options);
    for (const float dpi : {96.0f, 144.0f})
        for (const size_t position : {size_t{0u}, size_t{2048u}, size_t{4096u}})
        {
            context->SetDpi(dpi, dpi);
            const auto top    = canonical.Caret(position).y;
            const auto origin = D2D1::Point2F(4.0f, 4.0f - top);
            context->BeginDraw();
            context->Clear(D2D1::ColorF(0u, 0.0f));
            fresh.Draw(context.get(), brush.get(), origin, top, top + 300.0f);
            THROW_IF_FAILED(context->EndDraw());
            std::vector<uint8_t> expected;
            THROW_IF_FAILED(graphics.Read(expected));
            context->BeginDraw();
            context->Clear(D2D1::ColorF(0u, 0.0f));
            retained.Draw(context.get(), brush.get(), origin, top, top + 300.0f);
            THROW_IF_FAILED(context->EndDraw());
            std::vector<uint8_t> actual;
            THROW_IF_FAILED(graphics.Read(actual));
            Require(expected == actual, "explicit-pitch retained drawing matches a fresh preparation's WARP pixels at 96 and 144 DPI");
        }
}

void TestRichTextLayoutExplicitTypographyAndInvalidOptions()
{
    const auto factory = CreateRichTextTestFactory();
    Document document(L"# Heading\nbody `code`");
    const auto projection = Project(document.Snapshot(), document.Revision(), ViewMode::Rich);
    PreparedLayout layout;
    LayoutOptions options;
    options.widthDip              = 500.0f;
    options.fontSizeDip           = 16.0f;
    options.headingFontSizeDip[0] = 34.0f;
    options.codeFontSizeDip       = 13.5f;
    options.lineHeightMultiplier  = 1.65f;
    layout.Prepare(factory.get(), projection, options);
    const auto generation        = layout.Generation();
    const auto height            = layout.Height();
    auto invalid                 = options;
    invalid.lineHeightMultiplier = std::numeric_limits<float>::infinity();
    Reject([&] { return layout.TryPrepare(factory.get(), projection, invalid); }, "nonfinite line spacing rejected");
    invalid                       = options;
    invalid.headingFontSizeDip[4] = -1.0f;
    Reject([&] { return layout.TryPrepare(factory.get(), projection, invalid); }, "invalid explicit heading size rejected");
    invalid                                = options;
    invalid.headingLineHeightMultiplier[0] = 0.5f;
    Reject([&] { return layout.TryPrepare(factory.get(), projection, invalid); }, "clipping-prone heading line spacing rejected");
    Require(layout.Generation() == generation && layout.Height() == height, "invalid typography retains prior source/geometry publication");
}
void TestRichTextLayoutDeferredNativeFormatting()
{
    const auto factory = CreateRichTextTestFactory();
    // DirectWrite formats lazily when metrics are requested. This bounded,
    // unbroken local-source line exercises its internally handled exception
    // path on supported Windows builds without an injected SDK exception.
    const std::wstring source = L"$" + std::wstring(65534u, L'x') + L"$";
    Document document(source);
    PreparedLayout layout;
    LayoutOptions options;
    options.widthDip  = 1024.f;
    const auto status = layout.TryPrepare(factory.get(), Project(document.Snapshot(), document.Revision(), ViewMode::Source), options);
    Require(SUCCEEDED(status) && layout.Ready() && layout.Content().source == source && std::isfinite(layout.Height()) && layout.Height() > 0.f,
            "deferred native formatting publishes the entire bounded source without a false fatal exception");
    const auto caret = layout.Caret(65000u);
    Require(std::isfinite(caret.x) && std::isfinite(caret.y) && caret.height > 0.f, "large local-source formatting retains usable caret geometry");
}
void TestRichTextInlineMetricsFailurePreservesPreparedLayout()
{
    const auto factory = CreateRichTextTestFactory();
    Document original(L"retained source geometry");
    Document candidate(L"\ufffc replacement inline object");
    PreparedLayout layout;
    LayoutOptions options;
    options.widthDip             = 320.f;
    options.lineHeightMultiplier = 1.65f;
    layout.Prepare(factory.get(), Project(original.Snapshot(), original.Revision(), ViewMode::Source), options);
    const auto generation = layout.Generation();
    const auto height     = layout.Height();
    const auto caret      = layout.Caret(2u);
    const auto hit        = layout.HitTest(caret.x + .1f, caret.y + caret.height * .5f);
    auto object           = Microsoft::WRL::Make<SourceInkTestPositioning>();
    Require(object.Get() != nullptr, "inline metrics failure fixture allocates its object");
    for (const bool useSpan : {false, true})
    {
        auto projection       = Project(candidate.Snapshot(), candidate.Revision(), ViewMode::Source);
        object->metricQueries = 0u;
        object->metricsResult = useSpan ? E_FAIL : E_OUTOFMEMORY;
        const std::array inlineObjects{Detail::PreparedLayoutAccess::InlineObject{object.Get(), 0u, 1u}};
        const HRESULT result = Detail::PreparedLayoutAccess::Prepare(layout,
                                                                     factory.get(),
                                                                     projection,
                                                                     options,
                                                                     true,
                                                                     false,
                                                                     useSpan ? nullptr : object.Get(),
                                                                     0u,
                                                                     useSpan ? std::span<const Detail::PreparedLayoutAccess::InlineObject>(inlineObjects)
                                                                             : std::span<const Detail::PreparedLayoutAccess::InlineObject>{});
        Require(result == object->metricsResult && object->metricQueries > 0u, "inline metrics failure returns its exact native status");
        Require(layout.Ready() && layout.Generation() == generation && layout.Height() == height && layout.Content().source == original.Text(),
                "failed inline preparation retains the previous source and layout");
        const auto retainedCaret = layout.Caret(2u);
        const auto retainedHit   = layout.HitTest(retainedCaret.x + .1f, retainedCaret.y + retainedCaret.height * .5f);
        Require(retainedCaret.x == caret.x && retainedCaret.y == caret.y && retainedCaret.height == caret.height && retainedHit.position == hit.position &&
                    retainedHit.trailing == hit.trailing && retainedHit.inside == hit.inside,
                "failed inline preparation retains the previous source and hit geometry");
    }
}
namespace
{
[[maybe_unused]] const bool registeredLayoutRollbackChildren = DxUiFailureTests::RegisterFatalChildCase({L"layout-effect-rollback",
                                                                                                         "LayoutRollbackFailureOrigin",
                                                                                                         RichLayoutFaultTests::RollbackFailureChild<true>,
                                                                                                         DxUiFailureTests::FatalFaultClass::ContractViolation,
                                                                                                         true,
                                                                                                         static_cast<std::uint32_t>(E_ACCESSDENIED)}) &&
                                                               DxUiFailureTests::RegisterFatalChildCase({L"layout-underline-rollback",
                                                                                                         "LayoutRollbackFailureOrigin",
                                                                                                         RichLayoutFaultTests::RollbackFailureChild<false>,
                                                                                                         DxUiFailureTests::FatalFaultClass::ContractViolation,
                                                                                                         true,
                                                                                                         static_cast<std::uint32_t>(E_ACCESSDENIED)});
}
void TestRichTextLayoutNativeFailureTransactions()
{
    Require(RichLayoutFaultTests::PreparationPreservesPublishedState(), "line metric native refusal preserves published layout and exact HRESULT");
    Require(RichLayoutFaultTests::InlineCodeQueryPreservesPublishedState(), "inline code layout query refusal preserves publication and exact HRESULT");
    Require(RichLayoutFaultTests::SetterFailureRestores(true), "effect setter refusal restores its mutation and returns its HRESULT");
    Require(RichLayoutFaultTests::SetterFailureRestores(false), "underline setter refusal restores its mutation and returns its HRESULT");
    Require(DxUiFailureTests::ExpectFatalChild(L"layout-effect-rollback"), "failed effect rollback is fatal");
    Require(DxUiFailureTests::ExpectFatalChild(L"layout-underline-rollback"), "failed underline rollback is fatal");
}
void RunRichTextLayoutTests()
{
    DXUI_RUN_TEST(TestRichTextLayoutNativeFailureTransactions);
    DXUI_RUN_TEST(TestRichTextLayoutDeferredNativeFormatting);
    DXUI_RUN_TEST(TestRichTextInlineMetricsFailurePreservesPreparedLayout);
    DXUI_RUN_TEST(TestRichTextLayoutTransientLinkInkAndUnderlineRestoreSharedState);
    DXUI_RUN_TEST(TestRichTextLayoutExplicitTypographyAndInvalidOptions);
    DXUI_RUN_TEST(TestRichTextDocumentLinePitchMatchesCanonicalAcrossChunks);
    DXUI_RUN_TEST(TestRichTextSourceInkPreparationRolesAndCapacity);
    DXUI_RUN_TEST(TestPreparedFlowchartSdkBudgetAndLifetime);
    DXUI_RUN_TEST(TestPreparedFlowchartIndependentSdkRasterOracle);
    DXUI_RUN_TEST(TestPreparedFlowchartBorrowedWarpTargets);
    DXUI_RUN_TEST(TestPreparedFlowchartEdgeLabelsCannotBeObscured);
    DXUI_RUN_TEST(TestRichTextLayoutCopyMoveOwnership);
    DXUI_RUN_TEST(TestRichTextLayoutTrailingEmptyLineBoundary);
    DXUI_RUN_TEST(TestRichTextLayoutCaretAffinityAtSoftWrap);
    DXUI_RUN_TEST(TestRichTextLayoutPrototypeContracts);
    DXUI_RUN_TEST(TestRichTextLayoutOptionsFailureAtomicityAndRetirement);
    DXUI_RUN_TEST(TestRichTextLayoutBorrowedWarpTargetsAndDeviceReplacement);
    DXUI_RUN_TEST(TestRichTextSourceInkRendererMatchesCanonicalRaster);
    DXUI_RUN_TEST(TestRichTextLayoutHostLocaleAndReadingDirection);
    DXUI_RUN_TEST(TestRichTextLayoutUnicode17NavigationAndHitStops);
    DXUI_RUN_TEST(TestRichTextLayoutDeletionRangesAndRetirement);
}
