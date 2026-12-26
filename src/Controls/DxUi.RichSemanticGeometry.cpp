#include "DxUi.RichSemanticGeometry.h"
#include "DxUi.PaintIndex.h"
#include "DxUi.PreparedLayoutAccess.h"
#include "DxUi.PreparedMath.h"
#include "DxUi.RichBidi.h"
#include "DxUi.RichCodeLayoutCache.h"
#include "DxUi.RichImageResources.h"
#include "DxUi.RichLayoutOptions.h"
#include "DxUi.RichPageFlow.h"
#include "DxUi.SemanticExtensions.h"
#include "DxUi.TextWindow.h"
#include "Support/CountedCreation.h"
#include "Support/Diagnostics.h"
#include "Support/NativeRendering.h"
#include <array>
#include <cmath>
#include <d2d1_3.h>
#include <limits>
#include <map>
#include <shlwapi.h>
#include <stdexcept>
#include <tuple>
#include <variant>
#include <wil/resource.h>
#include <wil/result.h>
// Windows SDK WRL owns its interlocked/volatile implementation and target semantics.
// Scope is this system header only. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4746)
#include <wrl/implements.h>
#pragma warning(pop)
#pragma comment(lib, "shlwapi.lib")

namespace DxUi
{
// DxUi.RetainedCaches.h: the incremental-versus-fresh oracle's fresh scene prepares without carrying objects (W2.3).
[[nodiscard]] bool IsFreshPreparationForTest() noexcept;
} // namespace DxUi
namespace DxUi::RichText::Detail
{
namespace
{
constexpr float calloutVerticalPaddingDip   = 6.f;
constexpr float calloutSpacingAfterDip      = 5.f;
constexpr float calloutHorizontalPaddingDip = 10.f;
constexpr float calloutStrokeInsetDip       = 0.75f;
bool IsCalloutPanel(const SemanticElement& element) noexcept
{
    return element.role == SemanticRole::Callout && element.calloutTone != CalloutTone::Default;
}
const CalloutBrushes* FindCalloutBrushes(const CalloutPalette* palette, CalloutTone tone) noexcept
{
    return palette && tone != CalloutTone::Default ? &(*palette)[static_cast<std::size_t>(tone) - 1u] : nullptr;
}
} // namespace
#if DXUI_ENABLE_DIAGNOSTICS
thread_local const RichImageRasterCalls* testRichImageRasterCalls{};
thread_local bool testRichSvgTargetUnsupported{};
thread_local std::size_t testRichSvgRasterizations{};
thread_local IDWriteFactory* testRichSemanticWriteFactory{};
thread_local HRESULT testRichMathLineMetricsFailure{S_OK};
thread_local bool testRichScriptTargetUnsupported{};
thread_local std::size_t testRichScriptColorTargetQueries{};
thread_local HRESULT testRichScriptColorTargetFailure{S_OK};
thread_local unsigned testRichPreparationFailure{};
thread_local std::size_t testRichPreparationFailureAttempts{};
thread_local HRESULT testRichMathGlyphMetricsFailure{S_OK};
thread_local HRESULT testRichMathGlyphIndexFailure{S_OK};
thread_local std::size_t testRichMathConstantReads{};
thread_local std::size_t testRichMathPreparations{};
thread_local std::size_t testRichLiveMathPreparations{};
thread_local bool testRichMathCarryIgnoresSource{};
thread_local bool testRichTableCarryIgnoresOptions{};
thread_local std::size_t testRichMathTextFormats{};
thread_local std::span<const std::uint8_t> testRichMathTableOverride{};
thread_local IDWriteFontCollection* testRichMathCollection{};
#endif
SvgStripPlan PlanSvgStrips(std::uint32_t width, std::uint32_t height, std::size_t elements, std::size_t turnBytes) noexcept
{
    constexpr std::size_t pixelsPerElement = 64u;
    const std::size_t turnPixels           = std::max<std::size_t>(1u, turnBytes / 4u);
    const std::size_t walk                 = elements * pixelsPerElement;
    const std::size_t capacity             = std::max(turnPixels > walk ? turnPixels - walk : std::size_t{}, std::max<std::size_t>(1u, turnPixels / 2u));
    if (width == 0u || height == 0u)
        return {width, height};
    if (capacity < width)
        return {static_cast<std::uint32_t>(capacity), 1u};
    return {width, static_cast<std::uint32_t>(std::min<std::size_t>(height, capacity / width))};
}
std::size_t SvgElementEstimate(std::span<const std::byte> document) noexcept
{
    std::size_t elements{};
    for (std::size_t index = 0u; index + 1u < document.size(); ++index)
    {
        if (document[index] != std::byte{'<'})
            continue;
        const auto next = static_cast<unsigned char>(document[index + 1u]);
        if ((next >= 'A' && next <= 'Z') || (next >= 'a' && next <= 'z') || next == '_' || next == ':')
            ++elements;
    }
    return elements;
}
namespace
{
DWRITE_READING_DIRECTION ParagraphDirection(const SemanticDocument& document, const SemanticParagraph& paragraph, const LayoutOptions& options) noexcept
{
    if (! options.autoParagraphDirection)
        return options.readingDirection;
    const ::DxUi::RichText::Detail::TextUnits text(document.Map().Display());
    const auto first =
        paragraph.markerEnd > paragraph.display.first && paragraph.markerEnd <= paragraph.display.last ? paragraph.markerEnd : paragraph.display.first;
    if (first > paragraph.display.last || paragraph.display.last > text.size())
        return options.readingDirection;
    const auto spans = document.Map().Spans();
    auto span        = std::lower_bound(spans.begin(), spans.end(), first, [](const auto& value, auto at) { return value.display.last <= at; });
    std::size_t isolateDepth{};
    for (auto at = first; at < paragraph.display.last;)
    {
        while (span != spans.end() && span->display.last <= at)
            ++span;
        const auto unit = text[at];
        std::uint32_t scalar{static_cast<std::uint16_t>(unit)};
        auto next = at + 1u;
        if (IsUtf16LeadSurrogate(unit) && next < paragraph.display.last && IsUtf16TrailSurrogate(text[next]))
        {
            scalar = 0x10000u + ((static_cast<std::uint32_t>(unit) - 0xd800u) << 10u) + (static_cast<std::uint32_t>(text[next]) - 0xdc00u);
            ++next;
        }
        const bool included = span == spans.end() || at < span->display.first || IsAuthoredSemanticSpan(span->kind);
        at                  = next;
        if (! included)
            continue;
        if (scalar >= 0x2066u && scalar <= 0x2068u)
        {
            ++isolateDepth;
            continue;
        }
        if (scalar == 0x2069u)
        {
            if (isolateDepth)
                --isolateDepth;
            continue;
        }
        if (isolateDepth)
            continue;
        if (BidiRangeContains(MarkdownUnicodeData::kBidiL, scalar))
            return DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
        if (BidiRangeContains(MarkdownUnicodeData::kBidiR, scalar))
            return DWRITE_READING_DIRECTION_RIGHT_TO_LEFT;
    }
    return options.readingDirection;
}
HRESULT UploadImageBitmap(
    ID2D1RenderTarget* target, D2D1_SIZE_U size, const void* pixels, UINT32 stride, const D2D1_BITMAP_PROPERTIES& properties, ID2D1Bitmap** bitmap) noexcept
{
    if (pixels)
        DxUi::Detail::Work().rich.imageUploadBytes += static_cast<std::uint64_t>(stride) * size.height;
#if DXUI_ENABLE_DIAGNOSTICS
    if (testRichImageRasterCalls && testRichImageRasterCalls->createBitmap)
        return testRichImageRasterCalls->createBitmap(target, size, pixels, stride, properties, bitmap);
#endif
    return CountedCreateBitmap(target, size, pixels, stride, properties, bitmap);
}
HRESULT CopyImageBitmap(ID2D1Bitmap* bitmap, const D2D1_RECT_U& rectangle, const void* pixels, UINT32 stride) noexcept
{
    DxUi::Detail::Work().rich.imageUploadBytes += static_cast<std::uint64_t>(stride) * (rectangle.bottom - rectangle.top);
#if DXUI_ENABLE_DIAGNOSTICS
    if (testRichImageRasterCalls && testRichImageRasterCalls->copyBitmap)
        return testRichImageRasterCalls->copyBitmap(bitmap, rectangle, pixels, stride);
#endif
    return bitmap->CopyFromMemory(&rectangle, pixels, stride);
}
// DirectWrite reserves and hit-tests one atomic graphic. Graphics are painted
// later on the known owner target; the opaque drawingContext is never cast.
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class SemanticObjectPlaceholder final : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IDWriteInlineObject>
{
public:
    explicit SemanticObjectPlaceholder(DWRITE_INLINE_OBJECT_METRICS metrics) noexcept : _metrics(metrics)
    {
    }
    HRESULT STDMETHODCALLTYPE Draw(void*, IDWriteTextRenderer*, FLOAT, FLOAT, BOOL, BOOL, IUnknown*) noexcept override
    {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetMetrics(DWRITE_INLINE_OBJECT_METRICS* metrics) noexcept override
    {
        if (! metrics)
            return E_POINTER;
        *metrics = _metrics;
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

private:
    DWRITE_INLINE_OBJECT_METRICS _metrics;
};
#pragma warning(pop)
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626)
struct NativeDiagramPlacement
{
    std::size_t element{}, display{};
    std::shared_ptr<PreparedFlowchart> paint;
    std::shared_ptr<DiagramPalette> palette;
    D2D1_RECT_F bounds{}; // Relative to the containing DirectWrite paragraph.
    float caretHeight{};
    float scale{1.0f};
    bool rtl{};
};
#pragma warning(pop)
struct NativeDiagramGeometry
{
    NativeDiagramGeometry(std::size_t count, ID2D1Factory* factory, FlowchartResourceEpoch inputEpochs, ID2D1RenderTarget* raster, bool needsPalette)
        : drawing(factory),
          epochs(inputEpochs),
          placements(count),
          targetIdentity(raster),
          targetBound(needsPalette)
    {
    }
    wil::com_ptr<ID2D1Factory> drawing;
    FlowchartResourceEpoch epochs;
    std::vector<NativeDiagramPlacement> placements;
    ID2D1RenderTarget* targetIdentity{}; // Identity only; each staged palette retains its target.
    bool targetBound{};
    NativeDiagramPlacement* Find(std::size_t element) noexcept
    {
        const auto found = std::lower_bound(placements.begin(), placements.end(), element, [](const auto& value, auto index) { return value.element < index; });
        return found != placements.end() && found->element == element ? &*found : nullptr;
    }
};
HRESULT RecordPreparedDiagram(const NativeDiagramPlacement& placement,
                              ID2D1DeviceContext& owner,
                              const DiagramColors& colors,
                              bool preserveAuthorColors,
                              const std::shared_ptr<const FlowchartModel>& source,
                              DiagramDrawing& output)
{
    wil::com_ptr_nothrow<ID2D1Device> device;
    owner.GetDevice(device.put());
    if (! device)
        return HRESULT_FROM_WIN32(ERROR_INVALID_STATE);
    wil::com_ptr_nothrow<ID2D1DeviceContext> context;
    RETURN_IF_FAILED(CountedCreateDeviceContext(device, D2D1_DEVICE_CONTEXT_OPTIONS_NONE, context.put()));
    context->SetDpi(96.0f, 96.0f);
    context->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    DiagramDrawing staged;
    RETURN_IF_FAILED(CountedCreateCommandList(context, staged.content.put()));
    wil::com_ptr_nothrow<ID2D1SolidColorBrush> text, stroke, fill;
    RETURN_IF_FAILED(CountedCreateSolidColorBrush(context, colors.text, text.put()));
    RETURN_IF_FAILED(CountedCreateSolidColorBrush(context, colors.stroke, stroke.put()));
    RETURN_IF_FAILED(CountedCreateSolidColorBrush(context, colors.fill, fill.put()));
    std::optional<DiagramPalette> palette;
    if (preserveAuthorColors && DiagramPalette::Needed(*source))
    {
        palette.emplace(source, context.get());
        while (! palette->Ready() && SUCCEEDED(palette->Result()))
            palette->Advance();
        RETURN_IF_FAILED(palette->Result());
    }
    const DiagramColorContext paletteColors{colors.text, colors.stroke, colors.fill};
    // Record the same opaque backing as the inline diagram. High contrast
    // always uses the supplied system colors, including in SVG and PNG.
    wil::com_ptr_nothrow<ID2D1SolidColorBrush> labelFill;
    if (preserveAuthorColors && colors.fill.a == 1.f)
    {
        const auto labelColor = ResolveDiagramLabelBackground(colors.text, colors.fill);
        if (labelColor.r != colors.fill.r || labelColor.g != colors.fill.g || labelColor.b != colors.fill.b)
            RETURN_IF_FAILED(CountedCreateSolidColorBrush(context, labelColor, labelFill.put()));
    }
    context->SetTarget(staged.content.get());
    bool drawn{};
    HRESULT result{};
    {
        context->BeginDraw();
        const auto end = wil::scope_exit([&]() noexcept { result = context->EndDraw(); });
        drawn          = placement.paint->Draw(context.get(),
                                               text.get(),
                                               stroke.get(),
                                               fill.get(),
                                               {},
                                               palette ? &palette.value() : nullptr,
                                               &paletteColors,
                                               labelFill ? labelFill.get() : fill.get(),
                                               1.0f,
                                               D2D1_DRAW_TEXT_OPTIONS_NONE);
    }
    context->SetTarget(nullptr);
    RETURN_IF_FAILED(result);
    if (! drawn)
        return E_INVALIDARG;
    RETURN_IF_FAILED(staged.content->Close());
    const auto extent = placement.paint->Geometry()->extent;
    staged.size       = D2D1::SizeF(static_cast<float>(extent.width), static_cast<float>(extent.height));
    output            = std::move(staged);
    return S_OK;
}
struct SemanticBox;
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626)
struct NativeImagePlacement
{
    struct RowTag
    {
        std::shared_ptr<PreparedMath> label;
        bool ready{};
    };
    struct RasterPlacementState
    {
        std::shared_ptr<const RichImage> pixels;
        wil::com_ptr<ID2D1Bitmap> bitmap;
        unsigned imageWidth{}, imageHeight{};
        UINT32 uploadedX{}, uploadedY{}; // Staging only; never published partially.
    };
    struct SvgPlacementState
    {
        std::shared_ptr<const RichImage> pixels;
        wil::com_ptr<ID2D1Bitmap> bitmap;
        wil::com_ptr<ID2D1SvgDocument> svgDocument;
        wil::com_ptr<ID2D1Bitmap1> svgTarget;
        std::size_t svgElements{}; // SvgElementEstimate of this SVG, for the strip plan of each turn (PlanSvgStrips).
        unsigned imageWidth{}, imageHeight{};
        UINT32 uploadedX{}, uploadedY{}; // Staging only; never published partially.
        UINT32 svgWidth{}, svgHeight{};
    };
    struct MathPlacementState
    {
        std::shared_ptr<PreparedMath> math;
        std::shared_ptr<PreparedMath> tag;
        std::shared_ptr<std::vector<RowTag>> rowTags;
        std::shared_ptr<NativeColorPalette> mathPalette;
        // A formula's content key (W2.3): the exact source its expression was parsed from (a view of its element's name, valid
        // while the owning document lives), the font size it was prepared at and display mode. Every other input of a prepared
        // formula is a geometry-wide option, a factory or a target that the carry checks before it reads this generation.
        std::wstring_view mathSource;
        float mathFont{}, mathCaretTop{}, tagScale{1.f};
        bool mathDisplay{}, bodyReady{}, tagReady{}, hasMathCaret{};
    };

    static D2D1_SIZE_F ImageSize(const RichImage& image, unsigned imageWidth, unsigned imageHeight) noexcept
    {
        const float width = static_cast<float>(image.Width()), height = static_cast<float>(image.Height());
        if (imageWidth && imageHeight)
            return D2D1::SizeF(static_cast<float>(imageWidth), static_cast<float>(imageHeight));
        if (imageWidth)
            return D2D1::SizeF(static_cast<float>(imageWidth), height * static_cast<float>(imageWidth) / width);
        if (imageHeight)
            return D2D1::SizeF(width * static_cast<float>(imageHeight) / height, static_cast<float>(imageHeight));
        return D2D1::SizeF(width, height);
    }

    RasterPlacementState* AsRaster() noexcept
    {
        return std::get_if<RasterPlacementState>(&payload);
    }
    const RasterPlacementState* AsRaster() const noexcept
    {
        return std::get_if<RasterPlacementState>(&payload);
    }
    SvgPlacementState* AsSvg() noexcept
    {
        return std::get_if<SvgPlacementState>(&payload);
    }
    const SvgPlacementState* AsSvg() const noexcept
    {
        return std::get_if<SvgPlacementState>(&payload);
    }
    MathPlacementState* AsMath() noexcept
    {
        return std::get_if<MathPlacementState>(&payload);
    }
    const MathPlacementState* AsMath() const noexcept
    {
        return std::get_if<MathPlacementState>(&payload);
    }
    ID2D1Bitmap* Bitmap() const noexcept
    {
        if (const auto* raster = AsRaster())
            return raster->bitmap.get();
        if (const auto* svg = AsSvg())
            return svg->bitmap.get();
        return nullptr;
    }

    std::size_t element{};
    MarkdownRange display;
    std::variant<std::monostate, RasterPlacementState, SvgPlacementState, MathPlacementState> payload;
    D2D1_RECT_F bounds{};
    const SemanticBox* owner{};
    float caretHeight{};

    D2D1_SIZE_F Size() const noexcept
    {
        if (const auto* raster = AsRaster())
            return ImageSize(*raster->pixels, raster->imageWidth, raster->imageHeight);
        if (const auto* svg = AsSvg())
            return ImageSize(*svg->pixels, svg->imageWidth, svg->imageHeight);
        if (const auto* m = AsMath())
        {
            if (! m->tag && ! m->rowTags)
                return m->math->Size();
            if (m->rowTags)
            {
                const auto body = m->math->Size();
                float maxWidth{}, top{}, bottom = body.height;
                const auto& anchors = m->math->RowTags();
                for (std::size_t i = 0u; i < m->rowTags->size(); ++i)
                {
                    if (! (*m->rowTags)[i].label || ! (*m->rowTags)[i].ready)
                        continue;
                    const auto label = (*m->rowTags)[i].label->Size();
                    maxWidth         = std::max(maxWidth, label.width);
                    top              = std::min(top, anchors[i].baseline - (*m->rowTags)[i].label->Baseline());
                    bottom           = std::max(bottom, anchors[i].baseline + label.height - (*m->rowTags)[i].label->Baseline());
                }
                return D2D1::SizeF(body.width + 2.f * (maxWidth + 8.f), bottom - top);
            }
            const auto body = m->math->Size(), label = m->tag->Size();
            const float baseline = std::max(m->math->Baseline(), m->tag->Baseline());
            return D2D1::SizeF(body.width + 2.f * (label.width + 8.f),
                               baseline + std::max(body.height - m->math->Baseline(), label.height - m->tag->Baseline()));
        }
        return {};
    }
    float Baseline() const noexcept
    {
        const auto* m = AsMath();
        if (! m)
            return Size().height;
        if (m->tag)
            return std::max(m->math->Baseline(), m->tag->Baseline());
        float top{};
        const auto& anchors = m->math->RowTags();
        if (m->rowTags)
            for (std::size_t i = 0u; i < m->rowTags->size(); ++i)
                if ((*m->rowTags)[i].label && (*m->rowTags)[i].ready)
                    top = std::min(top, anchors[i].baseline - (*m->rowTags)[i].label->Baseline());
        return m->math->Baseline() - top;
    }
    bool HasTags() const noexcept
    {
        const auto* m = AsMath();
        return m && (m->tag || static_cast<bool>(m->rowTags));
    }
    bool TagsReady() const noexcept
    {
        const auto* m = AsMath();
        return m && (! m->tag || m->tagReady) && (! m->rowTags || std::ranges::all_of(*m->rowTags, [](const RowTag& row) { return row.ready; }));
    }
};
#pragma warning(pop)
struct NativeImageGeometry
{
    NativeImageGeometry(const RichImageResourceSet& resources,
                        const SemanticDocument& document,
                        ID2D1RenderTarget* target,
                        IDWriteFactory* write,
                        const LayoutOptions& options,
                        const NativeImageGeometry* previous,
                        std::vector<NativeObjectRejection>& rejected)
        : placements(resources.placements.size() + SemanticExtensionAccess::Maths(document).size()),
          unsupportedPixels(0u),
          targetIdentity(target),
          owner(&document)
    {
        if (! target)
            Failure::FailContract(E_INVALIDARG);
        if (placements.size() > RichImageResources::MaximumPlacements)
            Failure::FailContract(E_BOUNDS);
        std::size_t bytes{};
        for (std::size_t index = 0u; index < resources.placements.size(); ++index)
        {
            const auto& resource = resources.placements[index];
            if (! resource.image || resource.element >= document.Elements().size() || document.Elements()[resource.element].role != SemanticRole::Image)
                Failure::FailContract(E_INVALIDARG);
            auto& placement        = placements[index];
            placement.element      = resource.element;
            placement.display      = document.Elements()[resource.element].display;
            const auto imageWidth  = document.Elements()[resource.element].imageWidth;
            const auto imageHeight = document.Elements()[resource.element].imageHeight;
            if (resource.image->SvgBytes().empty())
            {
                auto& raster       = placement.payload.emplace<NativeImagePlacement::RasterPlacementState>();
                raster.pixels      = resource.image;
                raster.imageWidth  = imageWidth;
                raster.imageHeight = imageHeight;
                if (previous)
                {
                    const auto priorRaster = std::ranges::find_if(previous->placements,
                                                                  [&](const auto& prior)
                    {
                        const auto* r = prior.AsRaster();
                        return r && r->pixels == raster.pixels && r->bitmap;
                    });
                    if (priorRaster != previous->placements.end())
                    {
                        raster.bitmap    = priorRaster->AsRaster()->bitmap;
                        raster.uploadedY = raster.pixels->Height();
                    }
                }
            }
            else
            {
                auto& svg              = placement.payload.emplace<NativeImagePlacement::SvgPlacementState>();
                svg.pixels             = resource.image;
                svg.imageWidth         = imageWidth;
                svg.imageHeight        = imageHeight;
                const auto size        = NativeImagePlacement::ImageSize(*resource.image, imageWidth, imageHeight);
                const auto scale       = std::min(1.f, options.widthDip / size.width) * options.dpi / 96.f;
                const auto rasterWidth = std::ceil(size.width * scale), rasterHeight = std::ceil(size.height * scale);
                if (std::isfinite(rasterWidth) && std::isfinite(rasterHeight) && rasterWidth >= 1.f && rasterHeight >= 1.f &&
                    rasterWidth <= RichImage::MaximumDimension && rasterHeight <= RichImage::MaximumDimension &&
                    rasterWidth * rasterHeight <= RichImage::MaximumPixels)
                {
                    svg.svgWidth  = static_cast<UINT32>(rasterWidth);
                    svg.svgHeight = static_cast<UINT32>(rasterHeight);
                    if (previous)
                    {
                        const auto priorSvg = std::ranges::find_if(previous->placements,
                                                                   [&](const auto& prior)
                        {
                            const auto* s = prior.AsSvg();
                            return s && s->pixels == svg.pixels && s->svgWidth == svg.svgWidth && s->svgHeight == svg.svgHeight && s->bitmap;
                        });
                        if (priorSvg != previous->placements.end())
                            svg.bitmap = priorSvg->AsSvg()->bitmap;
                    }
                }
            }
            const auto prior = std::find_if(resources.placements.begin(),
                                            resources.placements.begin() + static_cast<std::ptrdiff_t>(index),
                                            [&](const auto& value) { return value.image == resource.image; });
            if (prior == resources.placements.begin() + static_cast<std::ptrdiff_t>(index))
            {
                if (resource.image->RetainedBytes() > RichImageResources::MaximumDecodedBytes - bytes)
                    Failure::FailContract(E_BOUNDS);
                bytes += resource.image->RetainedBytes();
            }
        }
        retainedImageBytes            = bytes;
        const auto maths              = SemanticExtensionAccess::Maths(document);
        const PreparedMath* constants = nullptr;
        std::shared_ptr<MathTextFormats> textFormats;
        // Each previous formula carries to at most one new formula, so equal formulas keep one prepared object each, as a
        // fresh preparation gives them.
        std::vector<std::uint8_t> claimed(previous && ! maths.empty() ? previous->placements.size() : 0u, std::uint8_t{});
        for (std::size_t index = 0; index < maths.size(); ++index)
        {
            auto& placement       = placements[resources.placements.size() + index];
            placement.element     = maths[index].element;
            placement.display     = document.Elements()[placement.element].display;
            auto& mathState       = placement.payload.emplace<NativeImagePlacement::MathPlacementState>();
            mathState.mathSource  = document.Elements()[placement.element].name;
            mathState.mathDisplay = maths[index].display;
            float font            = options.fontSizeDip;
            const auto runs       = document.Runs();
            const auto run        = std::upper_bound(
                runs.begin(), runs.end(), placement.display.first, [](std::size_t offset, const StyleRun& candidate) { return offset < candidate.start; });
            if (run != runs.begin())
            {
                const auto& candidate = *std::prev(run);
                if (placement.display.first - candidate.start < candidate.length)
                {
                    if ((candidate.flags & Code) && options.codeFontSizeDip > 0.0f)
                        font = options.codeFontSizeDip;
                    if (candidate.heading > 0u && candidate.heading <= options.headingFontSizeDip.size())
                    {
                        const float overrideSize = options.headingFontSizeDip[candidate.heading - 1u];
                        font = overrideSize > 0.0f ? overrideSize : font * (1.0f + options.headingScaleStep * static_cast<float>(7u - candidate.heading));
                    }
                }
            }
            // PreparedMath construction validates bounded AST storage and reads
            // optional MATH constants without HRESULT propagation. Font-local
            // SDK operations occur only in PrepareMath below, where the exact
            // affected formula is known. Bounded AST validation can still
            // reject this formula as a local geometry-capacity failure.
            {
                mathState.mathFont = font;
                // W2.3: carry a finished formula of the previous publication by content, not by element index, so that an
                // edit elsewhere (a block inserted before it included) reuses it. The caller passes `previous` only for
                // the same factory, target, resource epochs and options (width aside), which cover every other input.
                for (std::size_t prior = 0u; prior < claimed.size(); ++prior)
                {
                    const auto* candidate = previous->placements[prior].AsMath();
                    if (! candidate)
                        continue;
#if DXUI_ENABLE_DIAGNOSTICS
                    const bool sameSource = testRichMathCarryIgnoresSource || candidate->mathSource == mathState.mathSource;
#else
                    const bool sameSource = candidate->mathSource == mathState.mathSource;
#endif
                    if (claimed[prior] || ! candidate->math || ! candidate->bodyReady || ! previous->placements[prior].TagsReady() ||
                        (! candidate->math->Colors().empty() && (! candidate->mathPalette || ! candidate->mathPalette->Ready())) ||
                        candidate->mathDisplay != mathState.mathDisplay || candidate->mathFont != font || ! sameSource)
                        continue;
                    claimed[prior]        = 1u;
                    mathState.math        = candidate->math;
                    mathState.tag         = candidate->tag;
                    mathState.rowTags     = candidate->rowTags;
                    mathState.mathPalette = candidate->mathPalette;
                    mathState.bodyReady   = candidate->bodyReady;
                    mathState.tagReady    = candidate->tagReady;
                    break;
                }
                if (! mathState.math)
                {
                    const auto& expression = maths[index].expression;
                    const bool tagged      = expression->root.kind == MathKind::Style && expression->root.text == L"tag";
                    if ((tagged && (! maths[index].display || expression->root.children.size() != 2u ||
                                    ! PreparedMath::CanPrepareSyntax(expression->root.children[0u], true) ||
                                    ! PreparedMath::CanPrepareSyntax(expression->root.children[1u], false))) ||
                        (! tagged && ! PreparedMath::CanPrepareSyntax(expression->root, maths[index].display)))
                    {
                        placement.payload.emplace<std::monostate>();
                        rejected.push_back({placement.element, NativeFallbackReason::Capacity});
                        continue;
                    }
                    if (! textFormats)
                        textFormats =
                            std::make_shared<MathTextFormats>(write, options.mathFontFamily, options.locale, options.fontFamily, options.codeFontFamily);
                    if (tagged)
                    {
                        const std::wstring empty(0u, L' ');
                        const auto body  = std::make_shared<const MathExpression>(expression->root.children[0], empty);
                        const auto label = std::make_shared<const MathExpression>(expression->root.children[1], empty);
                        mathState.math =
                            std::make_shared<PreparedMath>(write, body, font * 1.15f, true, constants, options.dpi, textFormats, options.mathAbsoluteUnitScale);
                        mathState.tag = std::make_shared<PreparedMath>(
                            write, label, font * 1.15f, false, mathState.math.get(), options.dpi, textFormats, options.mathAbsoluteUnitScale);
                    }
                    else
                        mathState.math = std::make_shared<PreparedMath>(
                            write, expression, font * 1.15f, maths[index].display, constants, options.dpi, textFormats, options.mathAbsoluteUnitScale);
                    if (! mathState.math->RowTags().empty())
                        mathState.rowTags = std::make_shared<std::vector<NativeImagePlacement::RowTag>>(mathState.math->RowTags().size());
                }
                if (! constants)
                    constants = mathState.math.get();
            }
        }
        std::erase_if(placements, [](const auto& placement) { return std::holds_alternative<std::monostate>(placement.payload); });
        std::ranges::sort(placements, {}, &NativeImagePlacement::element);
    }
    std::vector<NativeImagePlacement> placements;
    std::vector<const RichImage*> unsupportedPixels;
    // The one private same-device context every SVG placement of this preparation rasterizes through (W7.7): created at the
    // first SVG that needs a raster, retargeted to each placement's bitmap at each strip and released when the preparation's
    // images are done.
    wil::com_ptr<ID2D1DeviceContext5> svgContext;
    std::size_t retainedImageBytes{};
    HRESULT nativeResult = S_OK;
    ID2D1RenderTarget* targetIdentity; // Identity only after staging; never dereferenced here.
    // The document whose element names the placements' mathSource views read (W2.3). The owning State keeps it alive;
    // Begin checks that a geometry it carries from still belongs to the published State's document before reading them.
    const SemanticDocument* owner;
    struct UploadProgress
    {
        bool complete{}, attempted{}, unsupported{};
        std::size_t bytes{};
        HRESULT result = S_OK;
    };
    // `maximumBytes` is what this turn has left of its upload budget and `turnBytes` the whole of it.
    UploadProgress PrepareOne(std::size_t index, ID2D1RenderTarget* target, std::size_t maximumBytes, std::size_t turnBytes)
    {
        auto& placement            = placements[index];
        auto* svg                  = placement.AsSvg();
        auto* raster               = placement.AsRaster();
        const RichImage* pixelsPtr = svg ? svg->pixels.get() : raster ? raster->pixels.get() : nullptr;
        if (! pixelsPtr)
            Failure::FailContract(E_UNEXPECTED);
        if (std::ranges::find(unsupportedPixels, pixelsPtr) != unsupportedPixels.end())
            return {true, false, true, 0u};
        const auto reject = [&]
        {
            unsupportedPixels.push_back(pixelsPtr);
            Debug::Warning(L"DxUi: image upload is unsupported by this target; the image alternative is retained.");
            return UploadProgress{true, true, true, 0u};
        };
        const auto width = pixelsPtr->Width(), height = pixelsPtr->Height();
        if (svg)
        {
#if DXUI_ENABLE_DIAGNOSTICS
            if (testRichSvgTargetUnsupported)
                return reject();
#endif
            if (! svg->svgWidth || ! svg->svgHeight)
                return {true, true, true, 0u};
            if (! svg->svgTarget)
            {
                const auto found = std::find_if(placements.begin(),
                                                placements.begin() + static_cast<std::ptrdiff_t>(index),
                                                [&](const auto& prior)
                {
                    const auto* priorSvg = prior.AsSvg();
                    return priorSvg && priorSvg->pixels == svg->pixels && priorSvg->svgWidth == svg->svgWidth && priorSvg->svgHeight == svg->svgHeight;
                });
                if (found != placements.begin() + static_cast<std::ptrdiff_t>(index))
                {
                    svg->bitmap = found->AsSvg()->bitmap;
                    return {true, false, false, 0u};
                }
                const auto pixelBytes = static_cast<std::size_t>(svg->svgWidth) * svg->svgHeight * 4u;
                if (pixelBytes > RichImageResources::MaximumDecodedBytes - retainedImageBytes)
                    return {true, true, true, 0u};
                if (svg->bitmap)
                {
                    retainedImageBytes += pixelBytes;
                    return {true, false, false, 0u};
                }
                if (! svgContext)
                {
                    // The preparation's one private context, shared by every SVG placement (W7.7).
                    wil::com_ptr<ID2D1DeviceContext> ownerContext;
                    const auto query = target->QueryInterface(IID_PPV_ARGS(ownerContext.put()));
                    if (query == E_NOINTERFACE || query == E_NOTIMPL || query == D2DERR_UNSUPPORTED_OPERATION)
                        return reject();
                    if (FAILED(query))
                        return {false, true, false, 0u, query};
                    wil::com_ptr<ID2D1Device> device;
                    ownerContext->GetDevice(device.put());
                    if (! device)
                        return reject();
                    wil::com_ptr<ID2D1DeviceContext> privateContext;
                    const auto contextResult = CountedCreateDeviceContext(device, D2D1_DEVICE_CONTEXT_OPTIONS_NONE, privateContext.put());
                    if (contextResult == E_NOTIMPL || contextResult == D2DERR_UNSUPPORTED_OPERATION)
                        return reject();
                    if (FAILED(contextResult))
                        return {false, true, false, 0u, contextResult};
                    wil::com_ptr<ID2D1DeviceContext5> svgCapable;
                    const auto svgQuery = privateContext->QueryInterface(IID_PPV_ARGS(svgCapable.put()));
                    if (svgQuery == E_NOINTERFACE || svgQuery == E_NOTIMPL || svgQuery == D2DERR_UNSUPPORTED_OPERATION)
                        return reject();
                    if (FAILED(svgQuery))
                        return {false, true, false, 0u, svgQuery};
                    svgCapable->SetDpi(96.f, 96.f);
                    svgContext = std::move(svgCapable);
                }
                const auto bytes = svg->pixels->SvgBytes();
                wil::com_ptr<IStream> stream;
                stream.attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(bytes.data()), static_cast<UINT>(bytes.size())));
                if (! stream)
                    return {false, true, false, 0u, E_OUTOFMEMORY};
                const auto create =
                    svgContext->CreateSvgDocument(stream.get(), D2D1::SizeF(static_cast<float>(width), static_cast<float>(height)), svg->svgDocument.put());
                const bool deviceLoss = create == D2DERR_RECREATE_TARGET || create == DXGI_ERROR_DEVICE_REMOVED || create == DXGI_ERROR_DEVICE_RESET ||
                                        create == DXGI_ERROR_DEVICE_HUNG || create == DXGI_ERROR_DRIVER_INTERNAL_ERROR;
                if (FAILED(create) && create != E_OUTOFMEMORY && ! deviceLoss)
                    return reject();
                if (FAILED(create))
                    return {false, true, false, 0u, create};
                const auto properties = D2D1::BitmapProperties1(
                    D2D1_BITMAP_OPTIONS_TARGET, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.f, 96.f);
                const auto bitmapResult =
                    CountedCreateBitmap(svgContext, D2D1::SizeU(svg->svgWidth, svg->svgHeight), nullptr, 0u, &properties, svg->svgTarget.put());
                if (bitmapResult == E_NOTIMPL || bitmapResult == D2DERR_UNSUPPORTED_OPERATION)
                    return reject();
                if (FAILED(bitmapResult))
                    return {false, true, false, 0u, bitmapResult};
                retainedImageBytes += pixelBytes;
                svg->svgElements = SvgElementEstimate(bytes);
            }
            // The strip is planned again at every turn from that turn's whole budget (PlanSvgStrips), so it never exceeds the
            // budget of the turn that draws it, whatever the budgets of the turns before it. One that fits this turn's whole
            // budget but not what the turn has left waits for the next turn, which has the whole of it.
            const auto plan    = PlanSvgStrips(svg->svgWidth, svg->svgHeight, svg->svgElements, turnBytes);
            const auto columns = std::min(svg->svgWidth - svg->uploadedX, plan.columns);
            const auto rows    = svg->uploadedX == 0u && columns == svg->svgWidth ? std::min(svg->svgHeight - svg->uploadedY, plan.rows) : 1u;
            if (static_cast<std::size_t>(columns) * rows * 4u > maximumBytes)
                return {false, true, false, 0u};
            auto* context = svgContext.get();
            context->SetTarget(svg->svgTarget.get());
            context->BeginDraw();
            context->SetTransform(D2D1::Matrix3x2F::Identity());
            context->PushAxisAlignedClip(D2D1::RectF(static_cast<float>(svg->uploadedX),
                                                     static_cast<float>(svg->uploadedY),
                                                     static_cast<float>(svg->uploadedX + columns),
                                                     static_cast<float>(svg->uploadedY + rows)),
                                         D2D1_ANTIALIAS_MODE_ALIASED);
            context->Clear(D2D1::ColorF(0.f, 0.f, 0.f, 0.f));
            context->SetTransform(D2D1::Matrix3x2F::Scale(static_cast<float>(svg->svgWidth) / static_cast<float>(width),
                                                          static_cast<float>(svg->svgHeight) / static_cast<float>(height)));
            context->DrawSvgDocument(svg->svgDocument.get());
            context->PopAxisAlignedClip();
            const HRESULT endDrawResult = DxUi::Detail::EndDrawNative(context);
            if (FAILED(endDrawResult))
                return {false, true, false, 0u, endDrawResult};
#if DXUI_ENABLE_DIAGNOSTICS
            ++testRichSvgRasterizations;
#endif
            ++DxUi::Detail::Work().rich.svgRasterizations;
            svg->uploadedX += columns;
            if (svg->uploadedX == svg->svgWidth)
            {
                svg->uploadedX = 0u;
                svg->uploadedY += rows;
            }
            const bool complete = svg->uploadedY == svg->svgHeight;
            if (complete)
            {
                context->SetTarget(nullptr);
                svg->bitmap = svg->svgTarget.get();
                svg->svgTarget.reset();
                svg->svgDocument.reset();
            }
            return {complete, true, false, static_cast<std::size_t>(columns) * rows * 4u};
        }
        if (raster->bitmap && raster->uploadedY == height)
            return {true, false, false, 0u};
        if (! raster->bitmap)
        {
            const auto found = std::find_if(placements.begin(),
                                            placements.begin() + static_cast<std::ptrdiff_t>(index),
                                            [&](const auto& prior)
            {
                const auto* priorRaster = prior.AsRaster();
                return priorRaster && priorRaster->pixels == raster->pixels;
            });
            if (found != placements.begin() + static_cast<std::ptrdiff_t>(index))
            {
                raster->bitmap = found->AsRaster()->bitmap;
                return {true, false, false, 0u};
            }
            const auto bytes      = static_cast<std::size_t>(width) * height * 4u;
            const bool whole      = bytes <= maximumBytes;
            const auto properties = D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
            const auto result     = UploadImageBitmap(target,
                                                      D2D1::SizeU(width, height),
                                                      whole ? raster->pixels->Pixels().data() : nullptr,
                                                      whole ? raster->pixels->Stride() : 0u,
                                                      properties,
                                                      raster->bitmap.put());
            if (result == D2DERR_UNSUPPORTED_OPERATION)
                return reject();
            if (FAILED(result))
                return {false, true, false, 0u, result};
            if (whole)
                return {true, true, false, bytes};
        }
        const auto columns = static_cast<UINT32>(std::min(static_cast<std::size_t>(width - raster->uploadedX), maximumBytes / 4u));
        const auto rows =
            raster->uploadedX == 0u && columns == width
                ? static_cast<UINT32>(std::min(static_cast<std::size_t>(height - raster->uploadedY), maximumBytes / (static_cast<std::size_t>(width) * 4u)))
                : 1u;
        const D2D1_RECT_U rectangle{raster->uploadedX, raster->uploadedY, raster->uploadedX + columns, raster->uploadedY + rows};
        const auto* pixels = raster->pixels->Pixels().data() + static_cast<std::size_t>(raster->uploadedY) * raster->pixels->Stride() + raster->uploadedX * 4u;
        const auto result  = CopyImageBitmap(raster->bitmap.get(), rectangle, pixels, raster->pixels->Stride());
        if (result == D2DERR_UNSUPPORTED_OPERATION)
            return reject();
        if (FAILED(result))
            return {false, true, false, 0u, result};
        raster->uploadedX += columns;
        if (raster->uploadedX == width)
        {
            raster->uploadedX = 0u;
            raster->uploadedY += rows;
        }
        return {raster->uploadedY == height, true, false, static_cast<std::size_t>(columns) * rows * 4u};
    }
    enum class MathProgress
    {
        Complete,
        Layout,
        Resource,
        Unsupported,
        Capacity,
        Failed
    };
    MathProgress PrepareMath(std::size_t index, ID2D1RenderTarget* target)
    {
        {
            auto& placement = placements[index];
            auto* m         = placement.AsMath();
            if (! m)
                Failure::FailContract(E_UNEXPECTED);
            if (! m->bodyReady)
            {
                const auto advance = m->math->TryAdvance();
                if (advance == PreparedMath::AdvanceResult::Failed)
                {
                    nativeResult = m->math->Result();
                    return nativeResult == DWRITE_E_UNSUPPORTEDOPERATION ? MathProgress::Unsupported : MathProgress::Failed;
                }
                if (advance == PreparedMath::AdvanceResult::Capacity)
                    return MathProgress::Capacity;
                m->bodyReady = advance == PreparedMath::AdvanceResult::Complete;
                if (! m->bodyReady)
                    return MathProgress::Layout;
                if (placement.HasTags() || ! m->math->Colors().empty())
                    return MathProgress::Resource;
                return MathProgress::Complete;
            }
            if (m->tag && ! m->tagReady)
            {
                const auto advance = m->tag->TryAdvance();
                if (advance == PreparedMath::AdvanceResult::Failed)
                {
                    nativeResult = m->tag->Result();
                    return nativeResult == DWRITE_E_UNSUPPORTEDOPERATION ? MathProgress::Unsupported : MathProgress::Failed;
                }
                if (advance == PreparedMath::AdvanceResult::Capacity)
                    return MathProgress::Capacity;
                m->tagReady = advance == PreparedMath::AdvanceResult::Complete;
                if (! m->tagReady)
                    return MathProgress::Layout;
                if (m->rowTags || ! m->math->Colors().empty())
                    return MathProgress::Resource;
                return MathProgress::Complete;
            }
            for (std::size_t rowIndex = 0u; m->rowTags && rowIndex < m->rowTags->size(); ++rowIndex)
            {
                auto& row = (*m->rowTags)[rowIndex];
                if (row.ready)
                    continue;
                if (! row.label)
                {
                    row.label = m->math->PrepareRowTag(rowIndex);
                    return MathProgress::Resource;
                }
                const auto advance = row.label->TryAdvance();
                if (advance == PreparedMath::AdvanceResult::Failed)
                {
                    nativeResult = row.label->Result();
                    return nativeResult == DWRITE_E_UNSUPPORTEDOPERATION ? MathProgress::Unsupported : MathProgress::Failed;
                }
                if (advance == PreparedMath::AdvanceResult::Capacity)
                    return MathProgress::Capacity;
                row.ready = advance == PreparedMath::AdvanceResult::Complete;
                if (! row.ready)
                    return MathProgress::Layout;
                return MathProgress::Resource;
            }
            const auto colors = m->math->Colors();
            if (! colors.empty())
            {
                if (! m->mathPalette)
                {
                    m->mathPalette = std::make_shared<NativeColorPalette>(target, colors);
                    nativeResult   = m->mathPalette->Result();
                    return FAILED(nativeResult) ? MathProgress::Failed : MathProgress::Resource;
                }
                if (! m->mathPalette->Ready())
                {
                    m->mathPalette->Advance();
                    nativeResult = m->mathPalette->Result();
                    return FAILED(nativeResult) ? MathProgress::Failed : MathProgress::Resource;
                }
            }
            return MathProgress::Complete;
        }
    }
    bool Placed(std::size_t element) const noexcept
    {
        const auto found = std::lower_bound(placements.begin(), placements.end(), element, [](const auto& value, auto index) { return value.element < index; });
        return found != placements.end() && found->element == element && found->owner;
    }
};
struct SemanticBox
{
    PreparedLayout layout;
    std::vector<D2D1_RECT_F> codeChips{0u};
    std::vector<D2D1_RECT_F> markChips{0u};
    SemanticParagraph paragraph;
    float x{}, y{}, width{}, height{}, codeGutter{};
    D2D1_RECT_F frame{};
    std::optional<MarkdownEmptyLine> sourceCaret;
    std::optional<D2D1_RECT_F> taskBounds;
    bool caretOnly{}, markerOnly{}, markerLayout{}, rtl{}, taskChecked{};
    bool authoredColorSurfaceKnown = true;
    const NativeDiagramPlacement* native{};
    const NativeImageGeometry* images{};
    HRESULT TryCaret(std::size_t local, CaretGeometry& output, CaretAffinity affinity = CaretAffinity::Downstream) const
    {
        if (! native)
        {
            CaretGeometry caret{};
            HRESULT hr = layout.TryCaret(local, affinity, caret);
            if (FAILED(hr))
                return hr;
            if (images)
                for (const auto& image : images->placements)
                    if (image.owner == this &&
                        (paragraph.display.first + local == image.display.first || paragraph.display.first + local == image.display.last))
                    {
                        std::size_t localLine{}, imageLine{};
                        const auto* mathState = image.AsMath();
                        if (mathState && mathState->hasMathCaret)
                        {
                            hr = layout.TryLineBoundary(local, false, localLine);
                            if (SUCCEEDED(hr))
                                hr = layout.TryLineBoundary(image.display.first - paragraph.display.first, false, imageLine);
                            if (FAILED(hr))
                                return hr;
                        }
                        if (mathState && mathState->hasMathCaret &&
                            (localLine == imageLine || (local == layout.Content().text.size() && image.display.last == paragraph.display.last)))
                        {
                            caret.y      = mathState->mathCaretTop;
                            caret.height = image.caretHeight;
                        }
                        else if (! mathState)
                        {
                            caret.height = std::min(image.caretHeight, image.bounds.bottom - image.bounds.top);
                            caret.y      = image.bounds.bottom - caret.height;
                        }
                        break;
                    }
            output = caret;
            return S_OK;
        }
        const auto object = native->display - paragraph.display.first;
        if (local < object)
        {
            CaretGeometry caret{};
            const HRESULT hr = layout.TryCaret(local, affinity, caret);
            if (FAILED(hr))
                return hr;
            caret.height = std::min(caret.height, native->caretHeight);
            output       = caret;
            return S_OK;
        }
        const auto& bounds     = native->bounds;
        const auto caretHeight = std::min(native->caretHeight, bounds.bottom - bounds.top);
        const bool after       = local > object;
        output                 = {after != native->rtl ? bounds.right : bounds.left, after ? bounds.bottom - caretHeight : bounds.top, caretHeight};
        return S_OK;
    }
};
struct MarkdownDecorations
{
    // Debug iterator proxies allocate: choose fallible size constructors.
    MarkdownDecorations() : tableRows(0u), headingRules(0u)
    {
    }
    std::vector<D2D1_RECT_F> tableRows, headingRules;
};
bool SameOptions(const LayoutOptions& a, const LayoutOptions& b) noexcept
{
    return SameLayoutOptions(a, b, LayoutOptionsUse::Semantic);
}
void Union(std::optional<D2D1_RECT_F>& bounds, const D2D1_RECT_F& rectangle) noexcept
{
    if (! bounds)
        bounds = rectangle;
    else
    {
        bounds->left   = std::min(bounds->left, rectangle.left);
        bounds->top    = std::min(bounds->top, rectangle.top);
        bounds->right  = std::max(bounds->right, rectangle.right);
        bounds->bottom = std::max(bounds->bottom, rectangle.bottom);
    }
}
// Stack-only rounding/observation barrier; no inter-thread synchronization or memory-mapped I/O.
// Both target volatile models preserve these accesses. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4746)
float AddHeight(float y, float height, HRESULT& failure)
{
    volatile float next = y + height;
    if (! std::isfinite(next) || next < y)
    {
        failure = E_BOUNDS;
        return y;
    }
    return next;
}
#pragma warning(pop)
// The first style run that ends after offset (std::lower_bound by run end), located with one index search: a binary search
// through the sequence would search the block index at every probe (plan item W7.1).
RecordSequence<StyleRun>::iterator FirstRunEndingAfter(const SemanticDocument& document, const RecordSequence<StyleRun>& runs, std::size_t offset) noexcept
{
    auto run = runs.begin() + static_cast<std::ptrdiff_t>(RunAtDisplay(document, offset));
    while (run != runs.end() && run->start + run->length <= offset)
        ++run;
    return run;
}
void SemanticDisplayInput(const SemanticDocument& document, MarkdownRange range, PreparedLayoutAccess::SemanticInput& projection)
{
    const ::DxUi::RichText::Detail::TextWindow display(document.Map().Display());
    const auto text     = display.substr(range.first, range.last - range.first);
    projection.revision = document.Syntax()->Revision();
    projection.text.assign(text);
    const auto runs = document.Runs();
    for (auto run = FirstRunEndingAfter(document, runs, range.first); run != runs.end() && run->start < range.last; ++run)
    {
        const auto begin = std::max(run->start, range.first), end = std::min(run->start + run->length, range.last);
        projection.runs.push_back({begin - range.first, end - begin, run->flags, run->heading});
    }
}
// A Subtle table's column sizing (W7.5). The natural and minimum width of each column and the widest leading-aligned
// cell's layout (its probe) are measured at a width no table reaches, so they do not depend on the document's width;
// only the allocated widths do. The published geometry keeps the measurements, and the next preparation carries them
// when nothing they are made from changed (Preparation::CarryTableSizing).
struct TableSizing
{
    TableSizing() : preferred(0u), minimum(0u), widths(0u), probeWidths(0u), probeParagraphs(0u), probes(0u)
    {
    }
    std::size_t table{}, columns{};
    std::size_t widthIndex{};
    std::size_t firstParagraph{}; // The paragraph of the table's first cell.
    float indent{}, preferredTotal{}, minimumTotal{}, scale{};
    bool compressMinimum{};
    bool objects{}; // An image, formula or diagram lies in the table: its measurements are never carried.
    bool carried{}; // Measurements carried from the published geometry: no cell is measured.
    SemanticParagraph firstContent;
    std::vector<float> preferred, minimum, widths, probeWidths;
    std::vector<std::size_t> probeParagraphs;
    std::vector<std::unique_ptr<SemanticBox>> probes;
};
} // namespace
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626)
struct PreparedSemanticGeometry::State
{
    State(std::shared_ptr<const SemanticDocument> input,
          IDWriteFactory* writeFactory,
          const LayoutOptions& inputOptions,
          ID2D1Factory* drawing,
          FlowchartResourceEpoch epochs,
          std::shared_ptr<const RichImageResourceSet> inputImages,
          ID2D1RenderTarget* raster,
          const NativeImageGeometry* previousImages)
        : document(std::move(input)),
          factory(writeFactory),
          options(inputOptions),
          imageResources(std::move(inputImages)),
          imageEpochs(epochs),
          rejected(0u),
          boxes(0u),
          codeNumbers(0u),
          glyphBoxes(0u),
          nodeElements(document->Syntax()->Nodes().size(), MarkdownNoNode),
          bounds(document->Elements().size()),
          sourceLines(0u) // Fallible size constructor: MSVC Debug's noexcept default allocates an iterator proxy.
    {
        if (options.paper)
        {
            options.widthDip = options.paper->WidthFor(false);
            wideDisplay      = options.paper->wideUntil ? document->Map().ToDisplay(options.paper->wideUntil) : 0u;
        }
        width      = options.widthDip;
        hasScripts = std::ranges::any_of(document->Runs(), [](const auto& run) { return (run.flags & (Superscript | Subscript)) != 0u; });
        if (hasScripts)
            scriptTarget = raster;
        if (options.markdownPresentation == MarkdownPresentationStyle::Subtle)
        {
            decorations = std::make_unique<MarkdownDecorations>();
            if (! document->Syntax()->SourceRegion())
                codeLabels = std::make_unique<std::vector<std::shared_ptr<const PreparedLayout>>>(document->Elements().size());
        }
        if ((imageResources && ! imageResources->placements.empty()) || ! SemanticExtensionAccess::Maths(*document).empty())
        {
            const RichImageResourceSet empty;
            images = std::make_unique<NativeImageGeometry>(
                imageResources ? *imageResources : empty, *document, raster, factory.get(), options, previousImages, rejected);
        }
        const auto diagrams = SemanticExtensionAccess::Diagrams(*document);
        if (! diagrams.empty())
        {
            const bool needsPalette = std::ranges::any_of(diagrams, [](const auto& diagram) { return DiagramPalette::Needed(*diagram.graph); });
            native                  = std::make_unique<NativeDiagramGeometry>(diagrams.size(), drawing, epochs, raster, needsPalette);
            for (std::size_t index = 0u; index < diagrams.size(); ++index)
            {
                native->placements[index].element = diagrams[index].element;
                native->placements[index].display = diagrams[index].display.first;
            }
        }
    }
    std::shared_ptr<const SemanticDocument> document;
    wil::com_ptr<IDWriteFactory> factory;
    LayoutOptions options;
    std::shared_ptr<const RichImageResourceSet> imageResources;
    FlowchartResourceEpoch imageEpochs;
    wil::com_ptr<ID2D1RenderTarget> scriptTarget;
    bool hasScripts{};
    std::vector<NativeObjectRejection> rejected;
    bool nativeCapacityRejected{};
    void Reject(std::size_t element, NativeFallbackReason reason = NativeFallbackReason::Capacity)
    {
        if (std::ranges::find(rejected, element, &NativeObjectRejection::element) == rejected.end())
        {
            if (rejected.size() == SemanticExtensions::MaximumObjects)
            {
                nativeCapacityRejected = true;
                return;
            }
            rejected.push_back({element, reason});
        }
    }
    std::unique_ptr<NativeImageGeometry> images;
    std::unique_ptr<NativeDiagramGeometry> native;
    std::vector<std::unique_ptr<SemanticBox>> boxes;
    std::unique_ptr<MarkdownDecorations> decorations;
    std::unique_ptr<std::vector<std::shared_ptr<const PreparedLayout>>> codeLabels; // Badges are shared through CodeLayoutCache (W7.6).
    // The Subtle presentation's table sizing of this generation, in document order, which the next preparation may carry
    // (W7.5): at most one natural and minimum width and one probe layout per column of each table. Null in Default.
    std::unique_ptr<std::vector<std::unique_ptr<TableSizing>>> tableSizing;
    struct CodeNumber
    {
        std::shared_ptr<const PreparedLayout> layout; // Shared through CodeLayoutCache (W7.6): never prepared again.
        D2D1_POINT_2F origin{};
        D2D1_RECT_F clip{};
    };
    std::vector<CodeNumber> codeNumbers;
    PaintIndex paintBoxes, paintElements, paintNumbers, paintHeadingRules, paintTableRows;
    // Source caret boxes are in physical source order, while their zero-width
    // display anchors may coincide with or follow generated marker text. Keep
    // the glyph search index in display order instead of assuming both orders
    // are interchangeable.
    std::vector<std::size_t> glyphBoxes;
    std::vector<std::size_t> nodeElements;
    std::vector<std::optional<D2D1_RECT_F>> bounds;
    std::vector<std::pair<std::size_t, std::size_t>> sourceLines;
    std::unique_ptr<PaperFlow> paper;
    std::size_t wideDisplay{};
    [[nodiscard]] float WidthFor(std::size_t display) const noexcept
    {
        return options.paper ? options.paper->WidthFor(display < wideDisplay) : options.widthDip;
    }

    HRESULT BuildPaperFlow(const PaperFlow* priorFlow)
    {
        if (! options.paper)
            return S_OK;
        std::vector<PaperBand> bands(0u);
        bands.reserve(boxes.size());
        for (const auto& box : boxes)
        {
            if (box->markerOnly)
                continue;
            const auto wide = box->paragraph.display.first < wideDisplay;
            if (box->paragraph.heading)
            {
                if (box->height > 0.f)
                    bands.push_back({box->y, box->y + box->height, wide, true});
                continue;
            }
            auto top         = box->y;
            const auto first = bands.size();
            for (const auto& line : PreparedLayoutAccess::LineMetrics(box->layout))
            {
                const auto bottom = top + line.height;
                if (bottom > top)
                    bands.push_back({top, bottom, wide, false});
                top = bottom;
            }
            if (bands.size() > first)
                bands.back().bottom = (std::max)(bands.back().bottom, box->y + box->height);
            else if (box->height > 0.f)
                bands.push_back({box->y, box->y + box->height, wide, false});
        }
        std::ranges::sort(bands, {}, &PaperBand::top);
        const auto lineBands = bands.size();
        const auto elements  = document->Elements();
        for (std::size_t index = 0u; index < elements.size(); ++index)
        {
            if (! bounds[index])
                continue;
            const auto& element = elements[index];
            const auto& frame   = *bounds[index];
            if (IsCalloutPanel(element) && frame.bottom > frame.top)
            {
                // Tie each pad to its adjacent line without keeping a long
                // callout on one page. The rounded border stays inside the
                // page span even when the first body line begins a column.
                const auto pad  = std::min(calloutVerticalPaddingDip + .25f, frame.bottom - frame.top);
                const bool wide = element.display.first < wideDisplay;
                // The width can change inside the callout: its end keeps the width of the line above it.
                const auto lines   = std::span(bands).first(lineBands);
                const auto below   = std::ranges::lower_bound(lines, frame.bottom - pad, {}, &PaperBand::top);
                const bool wideEnd = below == lines.begin() ? wide : std::prev(below)->wide;
                bands.push_back({frame.top, frame.top + pad, wide, false});
                bands.push_back({frame.bottom - pad, frame.bottom, wideEnd, false});
                continue;
            }
            if (element.role != SemanticRole::Row && element.role != SemanticRole::Diagram && element.role != SemanticRole::Image &&
                element.role != SemanticRole::Math)
                continue;
            if (frame.bottom > frame.top)
                bands.push_back({frame.top, frame.bottom, element.display.first < wideDisplay, false});
        }
        std::ranges::sort(bands, {}, &PaperBand::top);
        std::size_t merged{};
        for (const auto band : bands)
        {
            if (merged && band.top < bands[merged - 1u].bottom)
            {
                auto& previous        = bands[merged - 1u];
                previous.bottom       = (std::max)(previous.bottom, band.bottom);
                previous.keepWithNext = previous.keepWithNext || band.keepWithNext;
            }
            else
                bands[merged++] = band;
        }
        auto pages = std::make_unique<PaperFlow>(*options.paper);
        RETURN_IF_FAILED(pages->PrepareHeader(*factory.get(), options.paperHeading.get(), options.fontFamily.c_str(), options.fontSizeDip, priorFlow));
        pages->Prepare(std::span(bands).first(merged));
        paper = std::move(pages);
        return S_OK;
    }
    // The hover index of this generation, built once when the state is published: titles (link, image and abbreviation
    // titles, minus an expanded source owner) and hover-underlined links (links, footnote references and backlinks).
    HoverSpanIndex hoverTitles, hoverLinks;
    void BuildHoverIndex()
    {
        const auto elements = document->Elements();
        std::vector<HoverSpan> titles(0u), links(0u);
        for (std::size_t index = 0u; index < elements.size(); ++index)
        {
            const auto& element = elements[index];
            const auto role     = element.role;
            if ((role == SemanticRole::Link || role == SemanticRole::Image || role == SemanticRole::Abbreviation) && ! element.title.empty() &&
                ! document->IsSourceEditingElement(index))
                titles.push_back({element.display.first, element.display.last, index});
            if (role == SemanticRole::Link || role == SemanticRole::FootnoteReference || role == SemanticRole::FootnoteBacklink)
                links.push_back({element.display.first, element.display.last, index});
        }
        hoverTitles.Build(titles, HoverSpanPick::Smallest);
        hoverLinks.Build(links, HoverSpanPick::First);
    }
    float height{}, width{};
    std::size_t codeChipCount{};
    bool codeChipsAvailable = true;
    bool markedText{};
    std::size_t reusedBoxes{};
    std::size_t BoxIndexAt(std::size_t position) const
    {
        if (position > document->Map().DisplayLength() || boxes.empty())
            Failure::FailContract(E_INVALIDARG);
        if (glyphBoxes.empty())
            return 0u;
        auto found = std::lower_bound(
            glyphBoxes.begin(), glyphBoxes.end(), position, [&](auto index, auto offset) { return boxes[index]->paragraph.display.last <= offset; });
        if (found == glyphBoxes.end())
            found = std::prev(glyphBoxes.end());
        else if (boxes[*found]->paragraph.display.first > position && found != glyphBoxes.begin())
            --found;
        return *found;
    }
    const SemanticBox& BoxAt(std::size_t position) const
    {
        return *boxes[BoxIndexAt(position)];
    }
    bool Belongs(const SemanticBox& box, std::size_t source) const noexcept
    {
        if (box.sourceCaret)
        {
            const auto& line = *box.sourceCaret;
            return source == line.insertion || (source >= line.source.first && source < line.source.last);
        }
        const auto& owner = document->Elements()[box.paragraph.element];
        const auto& node  = document->Syntax()->Nodes()[box.paragraph.syntaxNode];
        if (owner.role == SemanticRole::DefinitionTerm || owner.role == SemanticRole::DefinitionDescription)
            return source >= owner.source.first && source <= owner.source.last;
        if (owner.role == SemanticRole::Disclosure)
        {
            if (node.block.kind == MarkdownBlockKind::FrontMatter)
                return source <= node.block.content.first;
            return source >= owner.source.first && source <= owner.source.last;
        }
        if (owner.role == SemanticRole::Metadata && document->HasPropertiesBody())
            return source >= node.block.content.first && source <= node.block.content.last;
        const auto range = node.block.source;
        return source >= range.first && source <= range.last;
    }
    std::size_t SourceBox(std::size_t source, std::size_t site) const
    {
        if (! IsEditBoundary(document->Syntax()->Source(), source))
            Failure::FailContract(E_INVALIDARG);
        if (site < boxes.size() && Belongs(*boxes[site], source))
            return site;
        for (std::size_t i = 0u; i < boxes.size(); ++i)
            if (boxes[i]->sourceCaret && Belongs(*boxes[i], source))
            {
                const auto& owner = document->Elements()[boxes[i]->paragraph.element];
                if (owner.role != SemanticRole::Paragraph || owner.source.first != owner.source.last)
                    return i; // Generated backlinks cannot steal a shared source seam.
            }
        return BoxIndexAt(document->Map().ToDisplay(source));
    }
    std::size_t NearestBox(float x, float y) const
    {
        if (! std::isfinite(x) || ! std::isfinite(y))
            Failure::FailContract(E_INVALIDARG);
        std::size_t chosen = 0u;
        double best        = std::numeric_limits<double>::max();
        for (std::size_t i = 0u; i < boxes.size(); ++i)
        {
            const auto& frame     = boxes[i]->frame;
            const float dy        = y < frame.top ? frame.top - y : y > frame.bottom ? y - frame.bottom : 0.0f;
            const float dx        = x < frame.left ? frame.left - x : x > frame.right ? x - frame.right : 0.0f;
            const double distance = static_cast<double>(dy) * 100000.0 + static_cast<double>(dx);
            if (distance < best || (distance == best && boxes[chosen]->markerOnly && ! boxes[i]->markerOnly))
            {
                chosen = i;
                best   = distance;
            }
        }
        return chosen;
    }
    HRESULT TryHitSourceBox(std::size_t index, float x, float y, SourceCaretHit& output) const
    {
        const auto& box = *boxes[index];
        if (box.sourceCaret)
        {
            output = {box.sourceCaret->insertion, index};
            return S_OK;
        }
        Hit hit{};
        const HRESULT hr = box.layout.TryHitTest(x - box.x, y - box.y, hit);
        if (FAILED(hr))
            return hr;
        const auto affinity = hit.trailing ? MappingAffinity::Trailing : MappingAffinity::Leading;
        const auto display  = document->Map().SnapDisplayBoundary(box.paragraph.display.first + hit.position, affinity);
        output              = {document->Map().ToSource(display, affinity), index, hit.trailing ? CaretAffinity::Upstream : CaretAffinity::Downstream};
        return S_OK;
    }
};
#pragma warning(pop)
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626)
struct PreparedSemanticGeometry::Preparation
{
    enum class Phase
    {
        IndexReuse,
        IndexElements,
        IndexLiteralDefinitions,
        IndexCaretAnchors,
        IndexCaretSites,
        CountSites,
        BodyLine,
        NativeObjects,
        NativeImages,
        CodeLabels,
        MarkerLayouts,
        TableAllocate,
        Layouts,
        CodeNumbers,
        RowPlacement,
        IndexSourceBoxes,
        SourceLines,
        InlineBounds,
        ParentBounds,
        PaintIndex,
        Publish
    };
    explicit Preparation(std::shared_ptr<const SemanticDocument> document,
                         IDWriteFactory* factory,
                         const LayoutOptions& options,
                         ID2D1Factory* drawing,
                         FlowchartResourceEpoch epochs,
                         std::shared_ptr<const RichImageResourceSet> images,
                         ID2D1RenderTarget* target,
                         const NativeImageGeometry* previousImages,
                         const State* previous,
                         const State* previousNative)
        : state(std::make_unique<State>(std::move(document), factory, options, drawing, epochs, std::move(images), target, previousImages)),
          raster(state->images || state->hasScripts || (state->native && state->native->targetBound) ? target : nullptr),
          previousState(previous),
          previousNativeState(previousNative),
          nativeClaimed(previousNative && previousNative->native ? previousNative->native->placements.size() : 0u, std::uint8_t{}),

          emptyLayouts(0u),
          markers(state->document->Paragraphs().size()),
          gutters(state->document->Syntax()->Nodes().size(), 0.0f),
          literalDefinitionNodes(0u),
          footerRanges(0u),
          nodeSections(0u),
          caretAnchors(0u),
          caretSites(0u),
          sourceBoxes(0u)
    {
        // NativeImages retires the staging raster before paragraph layout.
        // Keep its capability as one preparation-local scalar, not a later
        // query against that released pointer or another retained interface.
        if (state->hasScripts && target)
        {
            wil::com_ptr<ID2D1DeviceContext7> color;
#if DXUI_ENABLE_DIAGNOSTICS
            auto result = testRichScriptColorTargetFailure;
            if (SUCCEEDED(result))
            {
                ++testRichScriptColorTargetQueries;
                result = target->QueryInterface(IID_PPV_ARGS(color.put()));
            }
#else
            const auto result = target->QueryInterface(IID_PPV_ARGS(color.put()));
#endif
            if (result != E_NOINTERFACE)
            {
                nativeFailure              = result;
                scriptColorTargetAvailable = SUCCEEDED(result);
            }
        }
        if (options.markdownPresentation == MarkdownPresentationStyle::Subtle)
            tableSizing = std::make_unique<std::vector<std::unique_ptr<TableSizing>>>(0u);
        if (options.listItemSpacingDip)
            spacingItems = std::make_unique<std::vector<std::size_t>>(state->document->Syntax()->Nodes().size(), MarkdownNoNode);
        if (options.paragraphSpacingAfterLines && options.lineHeightMultiplier > 0.0f)
            SetBodyLineHeight(options.fontSizeDip * options.lineHeightMultiplier);
    }
    ~Preparation()
    {
        if (codeLayouts)
            codeLayouts->Cancel();
    }
    std::unique_ptr<State> state;
    wil::com_ptr<ID2D1RenderTarget> raster; // Retained only across cooperative staging; released before publication.
    bool scriptColorTargetAvailable{};
    const State* previousState{};
    const State* previousNativeState{};
    std::vector<std::uint8_t> nativeClaimed; // Previous diagram placements already carried into this generation (W2.3).

    enum class PaintIndexSubphase : std::uint8_t
    {
        CountLeaves,
        AllocateNodes,
        PopulateLeaves,
        ReduceParents,
    };
    std::size_t paintGroup{}, paintCursor{}, paintCount{};
    PaintIndexSubphase paintPhase = PaintIndexSubphase::CountLeaves;
    struct EmptyLayout
    {
        float width{};
        DWRITE_TEXT_ALIGNMENT alignment{};
        PreparedLayout layout;
    };
    std::vector<std::unique_ptr<EmptyLayout>> emptyLayouts;
    std::size_t nativeIndex{}, codeLabelIndex{}, codeNumberBox{}, codeNumberLine{}, codeNumberOffset{}, codeNumberValue = 1u;
    float codeNumberY{};
    bool codeNumberNeeded = true;
    // The shared line number and badge layouts (W7.6); null while the oracle's fresh scene prepares, which builds them all.
    CodeLayoutCache* codeLayouts{};
    // The options every number layout of the fence in hand is made with, and every badge layout of the document.
    LayoutOptions codeNumberOptions, codeBadgeOptions;
    bool codeNumberOptionsReady{}, codeBadgeOptionsReady{};
    std::size_t imageIndex{};
    std::vector<std::unique_ptr<SemanticBox>> markers;
    std::vector<float> gutters;
    std::vector<bool> literalDefinitionNodes;
    struct FooterRange
    {
        MarkdownRange source, display;
        std::size_t section{};
    };
    struct CaretAnchor
    {
        MarkdownRange source, display;
        std::size_t section{};
    };
    struct CaretSite
    {
        std::size_t index{}, display{};
    };
    std::vector<FooterRange> footerRanges;
    std::vector<std::size_t> nodeSections;
    std::vector<CaretAnchor> caretAnchors;
    std::vector<CaretSite> caretSites;
    std::vector<std::size_t> sourceBoxes;
    // Stable owners avoid MSVC Debug's allocating noexcept vector moves when
    // another table grows this collection during an allocation sweep.
    std::unique_ptr<std::vector<std::unique_ptr<TableSizing>>> tableSizing;
    // Only an opted-in list policy needs this bounded parent-first metadata.
    // A nullable owner avoids even Debug STL proxy allocation for legacy calls.
    std::unique_ptr<std::vector<std::size_t>> spacingItems;
    Phase phase = Phase::IndexReuse;
    std::size_t paragraph{}, rowStart{}, rowPlacement{}, rowTable = MarkdownNoNode, rowIndex{}, boundsIndex{}, tableAllocateIndex{};
    float y{}, rowHeight{}, rowCalloutSpacing{};
    float rowLeft = std::numeric_limits<float>::max(), rowRight{};
    float flowBottom{}, emptyHeight{}, gapAfter{}, paragraphGap{};
    std::size_t flowItem = MarkdownNoNode;
    bool rowActive{};
    std::size_t emptyLine{}, plannedBoxes{}, markerIndex{}, lastLayoutCalls{};
    bool markerTableMeasured{};
    std::size_t lineBox{}, lineOffset{}, sourceLineStart{};
    bool HasSpacingPolicy() const noexcept
    {
        return state->options.paragraphSpacingAfterLines.has_value() || state->options.listItemSpacingDip.has_value() ||
               state->options.semanticSpacing.has_value();
    }
    void SetBodyLineHeight(float height)
    {
        paragraphGap = height * state->options.paragraphSpacingAfterLines.value();
        if (! std::isfinite(height) || height <= 0.0f || ! std::isfinite(paragraphGap))
        {
            nativeFailure = E_BOUNDS;
            return;
        }
    }
    struct MathCaretFontMetric
    {
        unsigned flags{}, heading{};
        float size{}, ascent{}, gap{}, height{};
    };
    std::array<MathCaretFontMetric, 128u> mathCaretFonts{};
    std::size_t mathCaretFontCount{};
    wil::com_ptr<IDWriteFontCollection> mathCaretCollection;
    HRESULT nativeFailure = S_OK;
    CaretGeometry StandaloneMathCaret(const SemanticBox& box, std::size_t position, const LayoutOptions& options, float lineTop, float baseline)
    {
        const auto checked = [&](HRESULT result) noexcept
        {
            nativeFailure = result;
            return SUCCEEDED(result);
        };
        const auto& runs   = box.layout.Content().runs;
        const auto found   = std::ranges::find_if(runs, [&](const auto& run) { return run.start <= position && position - run.start < run.length; });
        const auto flags   = found == runs.end() ? 0u : found->flags;
        const auto heading = found == runs.end() ? 0u : found->heading;
        const auto& family = (flags & Code)                                   ? options.codeFontFamily
                             : heading && ! options.headingFontFamily.empty() ? options.headingFontFamily
                                                                              : options.fontFamily;
        float size         = (flags & Code) && options.codeFontSizeDip > 0.f ? options.codeFontSizeDip : options.fontSizeDip;
        if (heading)
            size = options.headingFontSizeDip[heading - 1u] > 0.f ? options.headingFontSizeDip[heading - 1u]
                                                                  : size * (1.f + options.headingScaleStep * static_cast<float>(7u - heading));
        const auto styleFlags = flags & (Bold | Italic | Code);
        for (std::size_t i = 0u; i < mathCaretFontCount; ++i)
        {
            const auto& metric = mathCaretFonts[i];
            if (metric.flags == styleFlags && metric.heading == heading && metric.size == size)
                return {0.f, lineTop + baseline - metric.ascent - metric.gap * .5f, metric.height};
        }
        const auto weight = heading ? ((flags & Bold) ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_SEMI_BOLD)
                                    : ((flags & Bold) ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL);
        const auto style  = (flags & Italic) ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL;
        if (! mathCaretCollection)
            if (! checked(state->factory->GetSystemFontCollection(mathCaretCollection.put())))
                return {};
        UINT32 index{};
        BOOL exists{};
        if (! checked(mathCaretCollection->FindFamilyName(family.c_str(), &index, &exists)))
            return {};
        if (! exists)
            if (! checked(mathCaretCollection->FindFamilyName(L"Segoe UI", &index, &exists)))
                return {};
        if (! exists)
            index = 0u;
        wil::com_ptr<IDWriteFontFamily> selected;
        if (! checked(mathCaretCollection->GetFontFamily(index, selected.put())))
            return {};
        wil::com_ptr<IDWriteFont> font;
        if (! checked(selected->GetFirstMatchingFont(weight, DWRITE_FONT_STRETCH_NORMAL, style, font.put())))
            return {};
        DWRITE_FONT_METRICS metrics{};
        font->GetMetrics(&metrics);
        if (! metrics.designUnitsPerEm)
        {
            nativeFailure = E_FAIL;
            return {};
        }
        const float scale  = size / static_cast<float>(metrics.designUnitsPerEm);
        const float gap    = static_cast<float>(metrics.lineGap) * scale;
        const float ascent = static_cast<float>(metrics.ascent) * scale;
        const float height = (static_cast<float>(metrics.ascent) + static_cast<float>(metrics.descent) + static_cast<float>(metrics.lineGap)) * scale;
        if (! std::isfinite(height) || height <= 0.f)
        {
            nativeFailure = E_FAIL;
            return {};
        }
        if (mathCaretFontCount < mathCaretFonts.size())
            mathCaretFonts[mathCaretFontCount++] = {styleFlags, heading, size, ascent, gap, height};
        return {0.f, lineTop + baseline - ascent - gap * .5f, height};
    }
    void MeasureBodyLine()
    {
        // Only native-height opt-in calls need an SDK measurement. Uniform
        // body heights are known from the same public size/multiplier policy.
        PreparedLayoutAccess::SemanticInput projection;
        PreparedLayout line;
        nativeFailure = PreparedLayoutAccess::PrepareSemantic(line, state->factory.get(), projection, state->options);
        if (FAILED(nativeFailure))
            return;
        const auto metrics = PreparedLayoutAccess::LineMetrics(line);
        if (metrics.empty())
            Failure::FailContract(E_UNEXPECTED);
        SetBodyLineHeight(metrics.front().height);
    }
    float IncomingGap(const SemanticParagraph& content) const noexcept
    {
        if (spacingItems && flowItem != MarkdownNoNode && content.markerOwner != MarkdownNoNode && content.markerOwner != flowItem)
            return state->options.listItemSpacingDip.value();
        if (state->options.semanticSpacing && content.heading > 0 && content.heading <= 6)
            return std::max(gapAfter, state->options.semanticSpacing->headingBeforeDip[content.heading - 1]);
        return gapAfter;
    }
    std::size_t ItemOwner(const SemanticParagraph& content) const noexcept
    {
        return spacingItems ? (*spacingItems)[content.syntaxNode] : MarkdownNoNode;
    }
    std::size_t EmptyIndex(std::size_t index) const noexcept
    {
        return caretSites.empty() ? index : caretSites[index].index;
    }
    MarkdownEmptyLine EmptyLine(std::size_t index) const noexcept
    {
        return state->document->Syntax()->EmptyLines()[EmptyIndex(index)];
    }
    std::size_t SectionAt(std::size_t source) const noexcept
    {
        const auto next =
            std::upper_bound(footerRanges.begin(), footerRanges.end(), source, [](auto offset, const auto& row) { return offset < row.source.first; });
        if (next == footerRanges.begin())
            return 0u;
        const auto& row = *std::prev(next);
        return source < row.source.last ? row.section : 0u;
    }
    std::size_t CaretSection(const MarkdownEmptyLine& line) const noexcept
    {
        auto section    = nodeSections[line.owner];
        const auto size = state->document->Map().SourceLength();
        if (! section && line.source.first == size && size)
            section = SectionAt(size - 1u);
        return section;
    }
    std::size_t CaretDisplay(const MarkdownEmptyLine& line) const
    {
        const auto section = CaretSection(line);
        const auto found   = std::lower_bound(caretAnchors.begin(), caretAnchors.end(), std::pair{section, line.insertion}, [](const auto& anchor, auto key) {
            return anchor.section < key.first || (anchor.section == key.first && anchor.source.last <= key.second);
        });
        if (found != caretAnchors.end() && found->section == section)
        {
            if (found->source.first <= line.insertion)
                return state->document->Map().ToDisplay(line.insertion);
            const auto paragraphs     = state->document->Paragraphs();
            const auto foundParagraph = std::lower_bound(
                paragraphs.begin(), paragraphs.end(), found->display.first, [](const auto& content, auto display) { return content.display.last <= display; });
            // Generated number/marker prefixes precede their first raw glyph.
            // A preceding empty site belongs before the complete paragraph/row,
            // never between that prefix and its table cells or body glyphs.
            return foundParagraph == paragraphs.end() ? found->display.first : foundParagraph->display.first;
        }
        if (found != caretAnchors.begin() && std::prev(found)->section == section)
            return std::prev(found)->display.last;
        if (section)
        {
            const auto owner = state->nodeElements[section - 1u];
            return state->document->Elements()[owner].display.first;
        }
        // An all-hidden main document has a source insertion before its footer.
        return 0u;
    }
    bool EmptyBefore(std::size_t index, const SemanticParagraph& content) const
    {
        if (caretSites.empty())
            return EmptyLine(index).source.first <= SourceFirst(content);
        auto first = content.display.first;
        if (content.table != MarkdownNoNode)
        {
            const auto row = state->document->Syntax()->Nodes()[content.syntaxNode].parent;
            first          = state->document->Elements()[state->nodeElements[row]].display.first;
        }
        return caretSites[index].display <= first;
    }
    bool EmptyOwnsParagraph(std::size_t index, const SemanticParagraph& content) const noexcept
    {
        const auto& owner = state->document->Elements()[content.element];
        return content.syntaxNode == EmptyLine(index).owner && (owner.role != SemanticRole::Paragraph || owner.source.first != owner.source.last);
    }
    bool LiteralDefinitionLine(std::size_t index) const noexcept
    {
        const auto& syntax = *state->document->Syntax();
        // This membership is prepared once per node, not an ancestor walk per
        // blank line. Deep containers and repeated prefix-free blank lines must
        // not multiply geometry work. No table is allocated without a fallback.
        return ! literalDefinitionNodes.empty() && literalDefinitionNodes[syntax.EmptyLines()[EmptyIndex(index)].owner];
    }
    static bool SplitMarker(const SemanticParagraph& paragraph) noexcept
    {
        return paragraph.markerOwner != MarkdownNoNode && paragraph.markerEnd > paragraph.display.first && paragraph.markerEnd < paragraph.display.last;
    }
    float Gutter(const SemanticParagraph& content)
    {
        float result        = 0.0f;
        const auto& nodes   = state->document->Syntax()->Nodes();
        const auto elements = state->document->Elements(); // One reader for the walk: the ancestors share its block.
        auto node           = content.syntaxNode;
        // Container indentation already caps at 64 levels. Marker columns use
        // the same bounded ancestor walk and are clamped again to the viewport.
        for (unsigned depth = 0u; node != MarkdownNoNode && depth < 64u; ++depth, node = nodes[node].parent)
        {
            const auto element = state->nodeElements[node];
            if (element != MarkdownNoNode && elements[element].role == SemanticRole::Footnote)
                break;
            if (nodes[node].block.kind == MarkdownBlockKind::ListItem)
                result += gutters[nodes[node].parent];
        }
        if (! std::isfinite(result))
        {
            nativeFailure = E_BOUNDS;
            return 0.0f;
        }
        return result;
    }
    float QuoteInset(const SemanticParagraph& content, float available) const noexcept
    {
        float padding{};
        const auto elements = state->document->Elements();
        auto owner          = content.element;
        for (unsigned depth = 0u; owner != MarkdownNoNode && depth < 64u; ++depth)
        {
            const auto element = elements[owner]; // One read per level.
            if (IsCalloutPanel(element))
                padding += calloutHorizontalPaddingDip;
            else if (element.role == SemanticRole::Quote || element.role == SemanticRole::Callout)
                padding += 6.f;
            owner = element.parent;
        }
        // The frame expansion in ParentBounds mirrors this content reservation.
        // Keep one DIP of text even inside deeply nested, narrow containers.
        return std::min(padding, std::max(0.0f, (available - 1.0f) * 0.5f));
    }
    struct PanelSpacing
    {
        float before{}, after{};
    };
    PanelSpacing SpacingAtCalloutEdges(const SemanticParagraph& content, const RecordSequence<SemanticParagraph>& paragraphs) const noexcept
    {
        PanelSpacing result;
        if (! state->document->HasCallouts())
            return result;
        const auto following = paragraph + 1u < paragraphs.size() ? paragraphs[paragraph + 1u].display.first : state->document->Map().DisplayLength();
        const auto elements  = state->document->Elements();
        auto owner           = content.element;
        for (unsigned depth = 0u; owner != MarkdownNoNode && depth < 64u; ++depth)
        {
            const auto element = elements[owner];
            if (IsCalloutPanel(element))
            {
                if (content.display.first == element.display.first)
                    result.before += calloutVerticalPaddingDip;
                if (following >= element.display.last)
                    result.after += calloutVerticalPaddingDip + calloutSpacingAfterDip;
            }
            owner = element.parent;
        }
        return result;
    }
    void PrepareBodyInput(const SemanticParagraph& content, PreparedLayoutAccess::SemanticInput& projection) const
    {
        SemanticDisplayInput(*state->document, content.display, projection);
        projection.padInlineCode =
            state->options.markdownPresentation == MarkdownPresentationStyle::Subtle && state->document->Elements()[content.element].role != SemanticRole::Code;
        if (const auto strike = CompletedStrike(content))
            for (auto& run : projection.runs)
                run.flags |= strike;
    }
    unsigned CompletedStrike(const SemanticParagraph& content) const noexcept
    {
        if (! state->options.strikeCompletedTasks)
            return 0u;
        const auto& nodes = state->document->Syntax()->Nodes();
        for (auto node = content.syntaxNode; node != MarkdownNoNode; node = nodes[node].parent)
            if (nodes[node].block.kind == MarkdownBlockKind::ListItem)
            {
                // The nearest item owns completion. Nested unchecked/ordinary
                // items never inherit a parent's checked presentation.
                return nodes[node].task == MarkdownTask::Checked ? Strike : 0u;
            }
        return 0u;
    }
    // Whether a prepared layout's input equals this document's display text and
    // runs over range, compared in place without building the input copy.
    bool SameDisplayInput(MarkdownRange range, unsigned extraFlags, const Projection& prior) const noexcept
    {
        const auto& document = *state->document;
        // In place: the range as a view of its stored piece when it lies in one (one comparison), otherwise unit by unit;
        // this check never assembles a range of the display text.
        const auto display = document.Map().Display();
        if (prior.text.size() != range.last - range.first)
            return false;
        if (std::wstring_view piece; TextUnits(display).Piece(range.first, range.last, piece))
        {
            if (piece != std::wstring_view(prior.text))
                return false;
        }
        else
            for (std::size_t index = 0u; index < prior.text.size(); ++index)
                if (prior.text[index] != display[range.first + index])
                    return false;
        const auto runs  = document.Runs();
        std::size_t used = 0u;
        for (auto run = FirstRunEndingAfter(document, runs, range.first); run != runs.end() && run->start < range.last; ++run, ++used)
        {
            const auto begin = std::max(run->start, range.first), end = std::min(run->start + run->length, range.last);
            if (used == prior.runs.size())
                return false;
            const auto& old = prior.runs[used];
            if (old.start != begin - range.first || old.length != end - begin || old.flags != (run->flags | extraFlags) || old.heading != run->heading)
                return false;
        }
        return used == prior.runs.size();
    }
    // Old-to-new box pairing without an identity map (W7.1). Unchanged
    // paragraphs keep their order, so each pass walks the previous boxes with a
    // cursor and looks a bounded window ahead; markers and bodies keep separate
    // cursors. A block the semantic builder reused names its old paragraph, so
    // a cursor that lost alignment after a large insertion or deletion jumps
    // there. A candidate is reused only if accept() confirms every input.
    static constexpr std::size_t ReuseWindow = 64u, ScanLimit = 4u * ReuseWindow;
    std::size_t markerReuseCursor{}, bodyReuseCursor{};
    std::size_t PairedBoxCursor(std::size_t newParagraph) const noexcept
    {
        const auto* index    = SemanticExtensionAccess::ProjectionIndex(*state->document);
        const auto* oldIndex = SemanticExtensionAccess::ProjectionIndex(*previousState->document);
        if (! index || ! oldIndex || index->previousIdentity != previousState->document->Identity())
            return MarkdownNoNode;
        const auto blocks    = index->Blocks();
        const auto oldBlocks = oldIndex->Blocks();
        const auto block     = std::upper_bound(blocks.begin(), blocks.end(), newParagraph, [](auto value, const auto& cut) { return value < cut.paragraph; });
        if (block == blocks.begin() || std::prev(block)->reusedFrom >= oldBlocks.size())
            return MarkdownNoNode;
        const auto cut           = *std::prev(block);
        const auto oldParagraph  = newParagraph - cut.paragraph + oldBlocks[cut.reusedFrom].paragraph;
        const auto oldParagraphs = previousState->document->Paragraphs();
        if (oldParagraph >= oldParagraphs.size())
            return MarkdownNoNode;
        const auto target = oldParagraphs[oldParagraph].display.first;
        const auto& boxes = previousState->boxes;
        return static_cast<std::size_t>(
            std::partition_point(boxes.begin(), boxes.end(), [&](const auto& box) { return box->paragraph.display.first < target; }) - boxes.begin());
    }
    template <typename Accept> bool FindReusableBox(std::uint64_t identity, bool marker, std::size_t newParagraph, std::size_t& cursor, Accept&& accept)
    {
        if (! previousState || ! identity)
            return false;
        const auto& boxes = previousState->boxes;
        const auto& nodes = previousState->document->Syntax()->Nodes();
        const auto scan   = [&](std::size_t from)
        {
            // At most ReuseWindow candidates of this kind, and at most
            // ScanLimit boxes in all (caret-only and other-kind boxes included).
            std::size_t seen = 0u;
            for (auto index = from; index < boxes.size() && seen < ReuseWindow && index - from < ScanLimit; ++index)
            {
                const auto& box = *boxes[index];
                if (box.caretOnly || (box.markerOnly && ! box.markerLayout) || box.markerLayout != marker || ! box.layout.Ready() ||
                    box.paragraph.syntaxNode >= nodes.size())
                    continue;
                ++seen;
                if (nodes[box.paragraph.syntaxNode].identity == identity && accept(box))
                {
                    cursor = index + 1u;
                    return true;
                }
            }
            return false;
        };
        if (scan(cursor))
            return true;
        const auto jump = PairedBoxCursor(newParagraph);
        return jump != MarkdownNoNode && jump != cursor && scan(jump);
    }
    bool MeasureMarkerOne()
    {
        const auto paragraphs = state->document->Paragraphs();
        if (markerIndex == paragraphs.size())
        {
            phase = state->options.markdownPresentation == MarkdownPresentationStyle::Subtle ? Phase::TableAllocate : Phase::Layouts;
            return false;
        }
        const auto index    = markerIndex;
        const auto& content = paragraphs[index];
        if (state->options.markdownPresentation == MarkdownPresentationStyle::Subtle && content.table != MarkdownNoNode && ! markerTableMeasured)
        {
            markerTableMeasured = true;
            return MeasureTableOne(index, content);
        }
        markerTableMeasured = false;
        ++markerIndex;
        if (content.markerOwner == MarkdownNoNode)
            return false;
        if (content.markerEnd <= content.display.first || content.markerEnd > content.display.last)
            Failure::FailContract(E_UNEXPECTED);
        auto box                    = std::make_unique<SemanticBox>();
        box->paragraph              = content;
        box->markerLayout           = true;
        box->paragraph.display.last = content.markerEnd;
        auto options                = state->options;
        options.readingDirection    = ParagraphDirection(*state->document, content, state->options);
        // Native no-wrap measurement is separate from the body's width. Its
        // cached metrics retain the natural advance even for an unusual font.
        options.widthDip      = std::max(options.widthDip, options.fontSizeDip * 32.0f);
        options.textAlignment = DWRITE_TEXT_ALIGNMENT_LEADING;
        const ::DxUi::RichText::Detail::TextWindow markerDisplay(state->document->Map().Display());
        const auto markerText = markerDisplay.substr(box->paragraph.display.first, box->paragraph.display.last - box->paragraph.display.first);
        // SemanticBuilder emits the owned checkbox followed by one generated
        // space, after any ordered-list number. Authored body glyphs never
        // enter this marker-only input.
        const auto taskGlyph = markerText.size() >= 2u ? markerText[markerText.size() - 2u] : L'\0';
        const bool task      = taskGlyph == L'\u2610' || taskGlyph == L'\u2611';
        box->taskChecked     = taskGlyph == L'\u2611';
        const auto& node     = state->document->Syntax()->Nodes()[content.syntaxNode];
        // Reuse is decided against the document's own display and runs, before
        // any input copy (W7.1).
        const bool reused = FindReusableBox(node.identity,
                                            true,
                                            index,
                                            markerReuseCursor,
                                            [&](const SemanticBox& old)
        {
            const auto& oldNodes = previousState->document->Syntax()->Nodes();
            if (old.paragraph.markerOwner == MarkdownNoNode || content.markerOwner == MarkdownNoNode || old.paragraph.markerOwner >= oldNodes.size() ||
                content.markerOwner >= state->document->Syntax()->Nodes().size() ||
                oldNodes[old.paragraph.markerOwner].identity != state->document->Syntax()->Nodes()[content.markerOwner].identity)
                return false;
            if (! SameDisplayInput(box->paragraph.display, 0u, old.layout.Content()) ||
                previousState->document->Syntax()->SliceInBlock(oldNodes[old.paragraph.syntaxNode].block.source) !=
                    state->document->Syntax()->SliceInBlock(node.block.source))
                return false;
            box->layout     = old.layout;
            box->taskBounds = old.taskBounds;
            ++state->reusedBoxes;
            return true;
        });
        if (! reused)
        {
            PreparedLayoutAccess::SemanticInput projection;
            SemanticDisplayInput(*state->document, box->paragraph.display, projection);
            wil::com_ptr<IDWriteInlineObject> placeholder;
            const auto offset = task ? static_cast<UINT32>(markerText.size() - 2u) : 0u;
            if (task)
            {
                const auto em     = options.fontSizeDip;
                const auto object = Microsoft::WRL::Make<SemanticObjectPlaceholder>(DWRITE_INLINE_OBJECT_METRICS{em, em, em * .8f, FALSE});
                if (! object)
                    Failure::FailAllocation();
                placeholder = object.Get();
            }
            const PreparedLayoutAccess::InlineObject marker{.object = placeholder.get(), .first = offset, .length = 1u};
            nativeFailure = PreparedLayoutAccess::PrepareSemantic(box->layout,
                                                                  state->factory.get(),
                                                                  projection,
                                                                  options,
                                                                  true,
                                                                  nullptr,
                                                                  0u,
                                                                  task ? std::span(&marker, 1u) : std::span<const PreparedLayoutAccess::InlineObject>{});
            if (FAILED(nativeFailure))
                return false;
            if (task)
            {
                std::vector<D2D1_RECT_F> slot(0u);
                nativeFailure = box->layout.TryRange(offset, static_cast<std::size_t>(offset) + 1u, slot);
                if (FAILED(nativeFailure))
                    return false;
                if (slot.size() != 1u)
                    Failure::FailContract(E_UNEXPECTED);
                box->taskBounds = slot.front();
            }
        }
        const auto width = PreparedLayoutAccess::HorizontalTextBounds(box->layout).second;
        if (! std::isfinite(width) || width < 0.0f)
        {
            nativeFailure = E_BOUNDS;
            return false;
        }
        const auto list = state->document->Syntax()->Nodes()[content.markerOwner].parent;
        gutters[list]   = std::max(gutters[list], width);
        box->height     = box->layout.Height();
        markers[index]  = std::move(box);
        return ! reused;
    }
    std::size_t SourceFirst(const SemanticParagraph& content) const
    {
        const auto& nodes = state->document->Syntax()->Nodes();
        const auto& node  = nodes[content.syntaxNode];
        // Padded cells may be anchored after their row's EOL. Order every cell
        // by the physical row start, so an EOF/blank caret can never split a
        // table row between its real and generated cells.
        return content.table == MarkdownNoNode ? node.block.source.first : nodes[node.parent].block.source.first;
    }
    void FinishRow()
    {
        rowPlacement = rowStart;
        phase        = Phase::RowPlacement;
    }
    TableSizing* FindTableSizing(std::size_t table) noexcept
    {
        if (! tableSizing)
            return nullptr;
        const auto found = std::ranges::find_if(*tableSizing, [table](const auto& sizing) { return sizing->table == table; });
        return found == tableSizing->end() ? nullptr : found->get();
    }
    const TableSizing* FindTableSizing(std::size_t table) const noexcept
    {
        if (! tableSizing)
            return nullptr;
        const auto& tables = *tableSizing;
        const auto found   = std::ranges::find_if(tables, [table](const auto& sizing) { return sizing->table == table; });
        return found == tables.end() ? nullptr : found->get();
    }
    // The published generation tables are carried from (W7.5): set by Begin only when it was prepared with the same factory,
    // in the Subtle presentation, outside the oracle's fresh scene. Its options may differ from this preparation's.
    const State* previousTableState{};
    // A table's source is compared with the previous generation's once per preparation, and the result is recorded here
    // for every cell's reuse check and for the carry of its sizing (W7.5). In table order.
    struct TableMatch
    {
        std::size_t table = MarkdownNoNode, previous = MarkdownNoNode;
        bool same{};
    };
    std::vector<TableMatch> tableMatches = std::vector<TableMatch>(0u);
    const State* TablePrevious() const noexcept
    {
        return previousState ? previousState : previousTableState;
    }
    // Whether table `previous` of the previous generation and `table` of this one are the same table with the same source:
    // the role, block identity and shape, then one comparison of the table's whole source, recorded on the table.
    bool SameTableSource(std::size_t previous, std::size_t table)
    {
        const auto* old = TablePrevious();
        if (! old || previous >= old->document->Elements().size() || table >= state->document->Elements().size())
            return false;
        const auto found = std::ranges::lower_bound(tableMatches, table, {}, &TableMatch::table);
        if (found != tableMatches.end() && found->table == table && found->previous == previous)
            return found->same;
        const auto& left  = old->document->Elements()[previous];
        const auto& right = state->document->Elements()[table];
        bool same         = left.role == SemanticRole::Table && right.role == SemanticRole::Table && left.blockIdentity != 0u &&
                            left.blockIdentity == right.blockIdentity && left.rows == right.rows && left.columns == right.columns;
        // The same document holds the same table at the same index: nothing to compare.
        if (same && (old->document != state->document || previous != table))
        {
            if (left.source.last - left.source.first == right.source.last - right.source.first)
                DxUi::Detail::Work().rich.tableReuseUnitsCompared += right.source.last - right.source.first;
            // A table element's source is its table node's own range, inside one top-level block: views, no copy.
            same = old->document->Syntax()->SliceInBlock(left.source) == state->document->Syntax()->SliceInBlock(right.source);
        }
        if (found != tableMatches.end() && found->table == table)
            *found = {table, previous, same};
        else
            tableMatches.insert(found, {table, previous, same});
        return same;
    }
    // The previous generation's element of `table` when the semantic builder took the top-level block holding it from the
    // previous publication unchanged (W7.1), or MarkdownNoNode. The carry of a table's sizing (W7.5) rests on exactly this
    // fact from the builder, and this function is the only place that grants a carry (PairedBoxCursor reads the same reuse
    // fact, but only as a search hint: a starting position that accept() then checks). A block the projection index marks
    // as reused from block `b` of the previous publication has the display text, the spans (their kinds decide the
    // first-strong direction), the style runs and the enclosing list items' task states of that block, shifted only; its
    // element indices move by the difference of the two cuts. The builder shares the block's body by reference
    // (SemanticBuilder ShareBlocks); whatever its storage becomes, this function must keep returning an element only when
    // that holds, or the carried measurements could be stale.
    std::size_t CopiedTable(std::size_t table) const noexcept
    {
        const auto* old = previousTableState;
        if (old->document == state->document)
            return table;
        const auto* index    = SemanticExtensionAccess::ProjectionIndex(*state->document);
        const auto* oldIndex = SemanticExtensionAccess::ProjectionIndex(*old->document);
        if (! index || ! oldIndex || index->previousIdentity != old->document->Identity())
            return MarkdownNoNode;
        const auto blocks    = index->Blocks();
        const auto oldBlocks = oldIndex->Blocks();
        const auto block     = std::upper_bound(blocks.begin(), blocks.end(), table, [](auto value, const auto& cut) { return value < cut.element; });
        if (block == blocks.begin() || block == blocks.end() || std::prev(block)->reusedFrom >= oldBlocks.size())
            return MarkdownNoNode;
        const auto cut      = *std::prev(block);
        const auto previous = table - cut.element + oldBlocks[cut.reusedFrom].element;
        return previous < old->document->Elements().size() ? previous : MarkdownNoNode;
    }
    // Whether an image, formula or diagram lies in the table's display: their sizes enter the measurement.
    bool TableHasObjects(std::size_t table) const noexcept
    {
        const auto display = state->document->Elements()[table].display;
        const auto inside  = [&](MarkdownRange range) noexcept { return range.first < display.last && range.last > display.first; };
        if (state->images && std::ranges::any_of(state->images->placements, [&](const auto& image) { return inside(image.display); }))
            return true;
        return state->native && std::ranges::any_of(state->native->placements, [&](const auto& placement) {
            return placement.display >= display.first && placement.display < display.last;
        });
    }
    // Carries a table's sizing from the published generation (W7.5) when every input of its measurements is unchanged:
    // the same factory (Begin), the same layout options apart from the width while both are below the measuring width,
    // the same table source (recorded), a display copied unchanged by the semantic builder, and no inline object.
    // Only the allocated widths and the drawn cells depend on the width; they are computed and laid again.
    void CarryTableSizing(TableSizing& sizing)
    {
        const auto* old = previousTableState;
        if (! old || ! old->tableSizing || sizing.objects)
            return;
        auto prior = old->options;
        if (std::max(prior.widthDip, MeasuringWidth) != std::max(state->options.widthDip, MeasuringWidth))
            return;
        prior.widthDip   = state->options.widthDip;
        bool sameOptions = SameOptions(prior, state->options);
#if DXUI_ENABLE_DIAGNOSTICS
        sameOptions = sameOptions || testRichTableCarryIgnoresOptions;
#endif
        if (! sameOptions)
            return;
        const auto previous = CopiedTable(sizing.table);
        if (previous == MarkdownNoNode || ! SameTableSource(previous, sizing.table))
            return;
        const auto& tables = *old->tableSizing;
        const auto found   = std::ranges::lower_bound(tables, previous, {}, [](const auto& entry) { return entry->table; });
        if (found == tables.end() || (*found)->table != previous || (*found)->objects || (*found)->columns != sizing.columns)
            return;
        const auto& from      = **found;
        const auto paragraphs = state->document->Paragraphs();
        std::vector<std::size_t> probeParagraphs(sizing.columns, MarkdownNoNode);
        for (std::size_t column = 0u; column < sizing.columns; ++column)
        {
            if (from.probeParagraphs[column] == MarkdownNoNode)
                continue;
            if (! from.probes[column] || from.probeParagraphs[column] < from.firstParagraph)
                return;
            const auto owner = from.probeParagraphs[column] - from.firstParagraph + sizing.firstParagraph;
            if (owner >= paragraphs.size() || paragraphs[owner].table != sizing.table || paragraphs[owner].column != column)
                return;
            probeParagraphs[column] = owner;
        }
        sizing.preferred       = from.preferred;
        sizing.minimum         = from.minimum;
        sizing.preferredTotal  = from.preferredTotal;
        sizing.minimumTotal    = from.minimumTotal;
        sizing.probeWidths     = from.probeWidths;
        sizing.probeParagraphs = std::move(probeParagraphs);
        for (std::size_t column = 0u; column < sizing.columns; ++column)
            if (sizing.probeParagraphs[column] != MarkdownNoNode)
            {
                auto probe            = std::make_unique<SemanticBox>();
                probe->paragraph      = paragraphs[sizing.probeParagraphs[column]];
                probe->width          = from.probes[column]->width;
                probe->layout         = from.probes[column]->layout;
                sizing.probes[column] = std::move(probe);
            }
        sizing.carried = true;
    }
    // Cells are measured unwrapped at this width (or the document's, if wider).
    static constexpr float MeasuringWidth = 1048576.0f;
    // Measures one cell for its table's column sizing; true when a layout was prepared. A carried table's cells take one
    // block step each and prepare nothing.
    bool MeasureTableOne(std::size_t paragraphIndex, const SemanticParagraph& content)
    {
        if (! content.columns || content.column >= content.columns || content.columns > SemanticDocument::MaximumParagraphs)
            Failure::FailContract(E_UNEXPECTED);
        auto* sizing = FindTableSizing(content.table);
        if (! sizing)
        {
            if (! tableSizing)
                Failure::FailContract(E_UNEXPECTED);
            tableSizing->push_back(std::make_unique<TableSizing>());
            sizing                 = tableSizing->back().get();
            sizing->table          = content.table;
            sizing->columns        = content.columns;
            sizing->firstContent   = content;
            sizing->firstParagraph = paragraphIndex;
            sizing->preferred.assign(content.columns, 24.0f);
            sizing->preferredTotal = 24.0f * static_cast<float>(content.columns);
            sizing->minimum.assign(content.columns, 24.0f);
            sizing->minimumTotal = sizing->preferredTotal;
            sizing->probeWidths.assign(content.columns, -1.0f);
            sizing->probeParagraphs.assign(content.columns, MarkdownNoNode);
            sizing->probes.resize(content.columns);
            sizing->objects = TableHasObjects(content.table);
            CarryTableSizing(*sizing);
        }
        if (sizing->columns != content.columns)
            Failure::FailContract(E_UNEXPECTED);
        if (sizing->carried)
            return false;
        LayoutOptions options    = state->options;
        options.readingDirection = ParagraphDirection(*state->document, content, state->options);
        options.widthDip         = std::max(state->options.widthDip, MeasuringWidth);
        options.textAlignment    = DWRITE_TEXT_ALIGNMENT_LEADING;
        PreparedLayoutAccess::SemanticInput projection;
        PrepareBodyInput(content, projection);
        PreparedLayout measured;
        nativeFailure = PreparedLayoutAccess::PrepareSemantic(measured, state->factory.get(), projection, options, true);
        if (FAILED(nativeFailure))
            return false;
        ++DxUi::Detail::Work().rich.tableProbeLayouts;
        const auto textBounds         = PreparedLayoutAccess::HorizontalTextBounds(measured);
        float textWidth               = std::max(0.0f, textBounds.second);
        float minimumWidth            = PreparedLayoutAccess::MinimumTextWidth(measured);
        const auto includeObjectWidth = [&](MarkdownRange object, float objectWidth)
        {
            if (object.first < content.display.first || object.last > content.display.last || object.first >= object.last)
                return;
            const auto local = object.first - content.display.first;
            CaretGeometry leading{}, trailing{};
            if (FAILED(nativeFailure))
                return;
            nativeFailure = measured.TryCaret(local, leading);
            if (SUCCEEDED(nativeFailure))
                nativeFailure = measured.TryCaret(local + (object.last - object.first), trailing);
            if (FAILED(nativeFailure))
                return;
            textWidth += std::max(0.0f, std::min(objectWidth, options.widthDip) - std::abs(trailing.x - leading.x));
            minimumWidth = std::max(minimumWidth, std::min(objectWidth, options.widthDip));
        };
        if (state->images)
            for (const auto& image : state->images->placements)
                if (image.display.first >= content.display.first && image.display.last <= content.display.last)
                    includeObjectWidth(image.display, image.Size().width);
        if (const auto* diagram = state->native ? state->native->Find(content.element) : nullptr)
        {
            const auto extent = diagram->paint->Geometry()->extent;
            includeObjectWidth(state->document->Elements()[diagram->element].display, static_cast<float>(extent.width));
        }
        if (FAILED(nativeFailure))
            return false;
        // Keep a fractional guard even when the measured text width is a whole DIP.
        // DirectWrite shapes again at the final width after cell padding is subtracted.
        constexpr float cellPaddingAndGuard = 20.125f;
        const auto minimum                  = std::ceil(minimumWidth) + cellPaddingAndGuard;
        const auto width                    = std::max(std::ceil(textWidth) + cellPaddingAndGuard, minimum);
        if (! std::isfinite(width) || ! std::isfinite(minimum) || width <= 0.0f)
        {
            nativeFailure = E_BOUNDS;
            return false;
        }
        const auto previous               = sizing->preferred[content.column];
        sizing->preferred[content.column] = std::max(previous, width);
        sizing->preferredTotal += sizing->preferred[content.column] - previous;
        const auto previousMinimum      = sizing->minimum[content.column];
        sizing->minimum[content.column] = std::max(previousMinimum, minimum);
        sizing->minimumTotal += sizing->minimum[content.column] - previousMinimum;
        const bool hasInlineObjects =
            (state->native && state->native->Find(content.element)) || (state->images && std::ranges::any_of(state->images->placements, [&](const auto& image) {
            return image.display.first >= content.display.first && image.display.last <= content.display.last;
        }));
        const bool leadingAligned = options.readingDirection == DWRITE_READING_DIRECTION_LEFT_TO_RIGHT &&
                                    state->options.textAlignment == DWRITE_TEXT_ALIGNMENT_LEADING &&
                                    (content.alignment == MarkdownAlignment::None || content.alignment == MarkdownAlignment::Left);
        if (! hasInlineObjects && leadingAligned && textWidth > sizing->probeWidths[content.column])
        {
            auto probe                              = std::make_unique<SemanticBox>();
            probe->paragraph                        = content;
            probe->width                            = textWidth;
            probe->layout                           = std::move(measured);
            sizing->probeWidths[content.column]     = textWidth;
            sizing->probeParagraphs[content.column] = paragraphIndex;
            sizing->probes[content.column]          = std::move(probe);
        }
        return true;
    }
    void AllocateTableOne()
    {
        if (! tableSizing || tableAllocateIndex == tableSizing->size())
        {
            phase = Phase::Layouts;
            return;
        }
        auto& sizing = *(*tableSizing)[tableAllocateIndex];
        if (sizing.widthIndex == 0u)
        {
            const auto baseIndent = static_cast<float>(std::min(sizing.firstContent.indent, 64u)) *
                                    (state->options.semanticSpacing ? state->options.semanticSpacing->containerIndentDip : 16.0f);
            const auto tableWidth = state->WidthFor(sizing.firstContent.display.first);
            sizing.indent         = std::min(tableWidth - 1.0f, baseIndent + Gutter(sizing.firstContent));
            const auto outerWidth = tableWidth - sizing.indent;
            const auto available  = std::max(1.0f, outerWidth - 2.0f * QuoteInset(sizing.firstContent, outerWidth));
            if (! std::isfinite(sizing.preferredTotal) || sizing.preferredTotal <= 0.0f || ! std::isfinite(sizing.minimumTotal) || sizing.minimumTotal <= 0.0f)
            {
                nativeFailure = E_BOUNDS;
                return;
            }
            // First preserve each column's widest nonbreaking word/object.
            // Remaining width is shared by its capacity to wrap. Only when
            // even the summed minima do not fit do we permit emergency breaks.
            sizing.compressMinimum = sizing.minimumTotal > available && ! state->options.tableOverflow;
            const auto flexible    = sizing.preferredTotal - sizing.minimumTotal;
            sizing.scale           = sizing.compressMinimum ? available / sizing.minimumTotal
                                     : flexible > 0.0f      ? std::clamp((available - sizing.minimumTotal) / flexible, 0.0f, 1.0f)
                                                            : 0.0f;
            sizing.widths.reserve(sizing.columns);
        }
        const auto column  = sizing.widthIndex++;
        const auto minimum = sizing.minimum[column];
        const auto width   = sizing.compressMinimum ? minimum * sizing.scale : minimum + (sizing.preferred[column] - minimum) * sizing.scale;
        sizing.widths.push_back(std::max(0.01f, width));
        if (sizing.widthIndex == sizing.columns)
        {
            ++tableAllocateIndex;
            if (tableAllocateIndex < tableSizing->size())
                (*tableSizing)[tableAllocateIndex]->widthIndex = 0u;
        }
    }
    void LayoutOne()
    {
        lastLayoutCalls       = 0u;
        auto& next            = *state;
        const auto paragraphs = next.document->Paragraphs();
        const auto emptyLines = next.document->Syntax()->EmptyLines();
        if (emptyLine < emptyLines.size() && LiteralDefinitionLine(emptyLine))
        {
            ++emptyLine;
            return;
        }
        const bool atEnd = paragraph == paragraphs.size() && emptyLine == emptyLines.size();
        if (atEnd)
        {
            if (rowActive)
            {
                FinishRow();
                return;
            }
            if (! next.boxes.empty())
            {
                next.height = std::max(next.options.fontSizeDip, y);
                phase       = Phase::CodeNumbers;
                return;
            }
        }
        SemanticParagraph content;
        std::optional<MarkdownEmptyLine> caretLine;
        bool caretOnly = false, consumeParagraph = false, consumeEmptyLine = false;
        if (atEnd)
        {
            // A definitions-only document still has a real source insertion
            // site even though it contributes neither a paragraph nor glyphs.
            caretLine = MarkdownEmptyLine{{0u, next.document->Map().SourceLength()}, next.document->Map().SourceLength(), 0u, 0u};
            caretOnly = true;
        }
        if (paragraph < paragraphs.size())
        {
            content          = paragraphs[paragraph];
            consumeParagraph = true;
        }
        if (emptyLine < emptyLines.size() && (paragraph == paragraphs.size() || EmptyBefore(emptyLine, content)))
        {
            caretLine        = EmptyLine(emptyLine);
            consumeEmptyLine = true;
            // An empty list item's generated marker already owns this visual
            // line. Attach its insertion site instead of making a second row.
            consumeParagraph = paragraph < paragraphs.size() && EmptyOwnsParagraph(emptyLine, content);
            if (! consumeParagraph)
            {
                content            = {};
                content.syntaxNode = caretLine->owner;
                content.element    = next.nodeElements[caretLine->owner];
                content.indent     = caretLine->indent + (! nodeSections.empty() && CaretSection(*caretLine) ? 1u : 0u);
                const auto display = caretSites.empty() ? next.document->Map().ToDisplay(caretLine->insertion) : caretSites[emptyLine].display;
                content.display    = {display, display};
                caretOnly          = true;
            }
        }
        const bool table = content.table != MarkdownNoNode;
        if (rowActive && (! table || content.table != rowTable || content.row != rowIndex))
        {
            FinishRow();
            return;
        }
        if (next.boxes.size() == SemanticDocument::MaximumParagraphs)
        {
            nativeFailure = E_BOUNDS;
            return;
        }
        auto marker      = consumeParagraph ? std::move(markers[paragraph]) : nullptr;
        const bool split = marker && SplitMarker(content);
        if (split)
            content.display.first = content.markerEnd;
        auto box         = marker && ! split ? std::move(marker) : std::make_unique<SemanticBox>();
        box->paragraph   = content;
        box->caretOnly   = caretOnly;
        box->sourceCaret = caretLine;
        // The optional color context describes the document fill. Quote and
        // header shading use another borrowed brush whose color is unknown to
        // this layout; prepare the decision rather than walking during paint.
        auto surfaceOwner = content.element;
        for (unsigned depth = 0u; surfaceOwner != MarkdownNoNode; ++depth)
        {
            if (depth == 64u)
            {
                box->authoredColorSurfaceKnown = false;
                break;
            }
            const auto& element = next.document->Elements()[surfaceOwner];
            if (element.role == SemanticRole::Quote || element.role == SemanticRole::Callout ||
                (element.tableHeader && next.options.markdownPresentation == MarkdownPresentationStyle::Subtle))
            {
                box->authoredColorSurfaceKnown = false;
                break;
            }
            surfaceOwner = element.parent;
        }
        const auto& node = next.document->Syntax()->Nodes()[content.syntaxNode];
        if (content.emptyInsertion != MarkdownNoNode)
        {
            const auto& owner = next.document->Elements()[content.element];
            if (! box->sourceCaret || owner.role != SemanticRole::Footnote)
                box->sourceCaret = MarkdownEmptyLine{owner.source, content.emptyInsertion, content.syntaxNode, content.indent};
        }
        if (! box->sourceCaret && node.block.content.first == node.block.content.last)
        {
            box->sourceCaret = MarkdownEmptyLine{table ? node.block.content : node.block.source, node.block.content.first, content.syntaxNode, content.indent};
            if (table)
            {
                const auto row = next.document->Syntax()->Nodes()[node.parent].block.content;
                auto insertion = node.block.content.first;
                // M3's padded token is anchored at the full source row end,
                // which can include CRLF. Its visual insertion site is before
                // that EOL, never on the following physical source line.
                if (insertion == row.last)
                    while (insertion > row.first &&
                           (next.document->Syntax()->Source()[insertion - 1u] == L'\r' || next.document->Syntax()->Source()[insertion - 1u] == L'\n'))
                        --insertion;
                box->sourceCaret->source    = {insertion, insertion};
                box->sourceCaret->insertion = insertion;
            }
        }
        const auto paragraphDirection = ParagraphDirection(*next.document, content, next.options);
        const bool localRtl           = paragraphDirection == DWRITE_READING_DIRECTION_RIGHT_TO_LEFT;
        const bool rtl                = table ? next.options.readingDirection == DWRITE_READING_DIRECTION_RIGHT_TO_LEFT : localRtl;
        box->rtl                      = localRtl;
        if (HasSpacingPolicy() && ! rowActive)
        {
            // Empty source sites fill the requested margin. A second source
            // blank adds another real line; no extra synthetic ACP is needed.
            y = AddHeight(flowBottom, caretOnly ? emptyHeight : std::max(IncomingGap(content), emptyHeight), nativeFailure);
        }
        const auto panelSpacing = ! caretOnly && consumeParagraph ? SpacingAtCalloutEdges(content, paragraphs) : PanelSpacing{};
        if (panelSpacing.before > 0.f)
            y = AddHeight(y, panelSpacing.before, nativeFailure);
        const float baseIndent =
            static_cast<float>(std::min(content.indent, 64u)) * (next.options.semanticSpacing ? next.options.semanticSpacing->containerIndentDip : 16.0f);
        const auto flowWidth     = next.WidthFor(content.display.first);
        const float indent       = std::min(flowWidth - 1.0f, baseIndent + Gutter(content));
        const float quoteInset   = QuoteInset(content, flowWidth - indent);
        box->x                   = (rtl ? 0.0f : indent) + quoteInset;
        box->y                   = y;
        box->width               = flowWidth - indent - 2.0f * quoteInset;
        LayoutOptions options    = next.options;
        options.readingDirection = paragraphDirection;
        const bool paperTitle    = options.paperHeading && content.heading && node.block.kind == MarkdownBlockKind::FrontMatter;
        if (options.paper)
        {
            const auto& paper = options.paper.value();
            const auto source = node.block.source.first;
            const auto role   = next.document->Elements()[content.element].role;
            if (paperTitle)
            {
                options.headingFontSizeDip[0] = 24.f;
                options.headingFontFamily     = options.paperHeading->titleFontFamily;
            }
            else if (node.block.kind == MarkdownBlockKind::FrontMatter)
                options.fontSizeDip *= content.alignment == MarkdownAlignment::Center ? .96f : .83f;
            else if (caretOnly)
                options.fontSizeDip *= .48f;
            else if (source >= paper.referencesFrom && source < paper.referencesUntil)
                options.textAlignment = DWRITE_TEXT_ALIGNMENT_LEADING;
            else if (paper.justifyText && ! content.heading && ! content.indent && ! table && role == SemanticRole::Paragraph && source >= paper.wideUntil)
                options.textAlignment = DWRITE_TEXT_ALIGNMENT_JUSTIFIED;
            if (content.heading && source == paper.abstractFrom)
                options.textAlignment = DWRITE_TEXT_ALIGNMENT_CENTER;
        }
        if (table)
        {
            if (! content.columns || content.column >= content.columns)
                Failure::FailContract(E_UNEXPECTED);
            if (! rowActive)
            {
                rowActive         = true;
                rowStart          = next.boxes.size();
                rowTable          = content.table;
                rowIndex          = content.row;
                rowHeight         = 0.0f;
                rowCalloutSpacing = 0.0f;
                rowLeft           = std::numeric_limits<float>::max();
                rowRight          = 0.0f;
            }
            const auto column = rtl ? content.columns - content.column - 1u : content.column;
            float cellWidth   = box->width / static_cast<float>(content.columns);
            if (next.options.markdownPresentation == MarkdownPresentationStyle::Subtle)
            {
                const auto* sizing = FindTableSizing(content.table);
                if (! sizing || sizing->widths.size() != content.columns)
                    Failure::FailContract(E_UNEXPECTED);
                cellWidth = sizing->widths[content.column];
                float preceding{};
                for (std::size_t index = 0u; index < column; ++index)
                    preceding += sizing->widths[rtl ? content.columns - index - 1u : index];
                if (rtl)
                {
                    float tableWidth{};
                    for (const float width : sizing->widths)
                        tableWidth += width;
                    box->x += (next.options.tableOverflow ? std::max(0.0f, box->width - tableWidth) : box->width - tableWidth) + preceding;
                }
                else
                    box->x += preceding;
            }
            else
                box->x += cellWidth * static_cast<float>(column);
            const auto inset =
                std::min(next.options.markdownPresentation == MarkdownPresentationStyle::Subtle ? 10.0f : 6.0f, std::max(0.0f, (cellWidth - 1.0f) * .5f));
            box->x += inset;
            box->y += 6.0f;
            box->width = std::max(1.0f, cellWidth - 2.0f * inset);
        }
        else if (next.options.markdownPresentation == MarkdownPresentationStyle::Subtle)
        {
            const auto& element = next.document->Elements()[content.element];
            if (element.role == SemanticRole::Diagram || std::ranges::any_of(SemanticExtensionAccess::Maths(*next.document), [&](const auto& formula) {
                return formula.display && next.document->Elements()[formula.element].display == content.display;
            }))
                options.textAlignment = DWRITE_TEXT_ALIGNMENT_CENTER;
        }
        if (content.alignment == MarkdownAlignment::Center)
            options.textAlignment = DWRITE_TEXT_ALIGNMENT_CENTER;
        else if (content.alignment == MarkdownAlignment::Left)
            options.textAlignment = localRtl ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING;
        else if (content.alignment == MarkdownAlignment::Right)
            options.textAlignment = localRtl ? DWRITE_TEXT_ALIGNMENT_LEADING : DWRITE_TEXT_ALIGNMENT_TRAILING;
        const bool paddedCode = ! table && ! caretOnly && next.options.markdownPresentation == MarkdownPresentationStyle::Subtle &&
                                ! next.document->Syntax()->SourceRegion() &&
                                (node.block.kind == MarkdownBlockKind::FencedCode || node.block.kind == MarkdownBlockKind::IndentedCode) &&
                                next.document->Elements()[content.element].role == SemanticRole::Code;
        const auto* label     = paddedCode && next.codeLabels ? (*next.codeLabels)[content.element].get() : nullptr;
        const float codeHeader =
            paddedCode ? std::max(label ? label->Height() + 3.0f : 0.0f, next.options.codeCopyAction && box->width >= 96.0f ? 18.0f : 0.0f) : 0.0f;
        const float codeInset = paddedCode ? std::min(6.0f, std::max(0.0f, (box->width - 1.0f) * 0.5f)) : 0.0f;
        if (paddedCode)
        {
            auto remainingLines = node.lines.size() + 1u;
            unsigned digits     = 1u;
            while (remainingLines >= 10u)
            {
                remainingLines /= 10u;
                ++digits;
            }
            const float codeSize     = options.codeFontSizeDip > 0.0f ? options.codeFontSizeDip : options.fontSizeDip;
            const float wantedGutter = std::max(40.0f, static_cast<float>(digits) * codeSize * 0.75f + 8.0f);
            box->codeGutter          = box->width >= wantedGutter + 56.0f ? wantedGutter : 0.0f;
            box->x += codeInset + (rtl ? 0.0f : box->codeGutter);
            box->y += 6.0f + codeHeader;
            box->width -= 2.0f * codeInset + box->codeGutter;
        }
        options.widthDip = std::max(1.0f, box->width);
        auto* native     = next.native ? next.native->Find(content.element) : nullptr;
        if (native && (native->display < content.display.first || native->display >= content.display.last))
            native = nullptr;
        if (table && next.options.markdownPresentation == MarkdownPresentationStyle::Subtle)
        {
            auto* sizing = FindTableSizing(content.table);
            if (! sizing || content.column >= sizing->probes.size())
                Failure::FailContract(E_UNEXPECTED);
            auto& measured              = sizing->probes[content.column];
            const bool hasInlineObjects = native || (next.images && std::ranges::any_of(next.images->placements, [&](const auto& image) {
                return image.display.first >= content.display.first && image.display.last <= content.display.last;
            }));
            const bool ownsProbe        = sizing->probeParagraphs[content.column] == paragraph;
            // The probe stays with the sizing, which the published generation keeps for the next one to carry (W7.5).
            if (ownsProbe && measured && measured->paragraph.display == content.display && ! hasInlineObjects && ! localRtl &&
                options.textAlignment == DWRITE_TEXT_ALIGNMENT_LEADING && measured->width <= options.widthDip)
            {
                box->layout = measured->layout;
                box->height = box->layout.Height();
            }
        }
        if (! box->layout.Ready())
        {
            wil::com_ptr<IDWriteInlineObject> placeholder;
            if (native)
            {
                const auto extent       = native->paint->Geometry()->extent;
                const auto naturalWidth = static_cast<float>(extent.width);
                const auto width        = std::min(naturalWidth, options.widthDip);
                native->scale           = width / naturalWidth;
                const auto height       = static_cast<float>(extent.height) * native->scale;
                const auto object =
                    Microsoft::WRL::Make<SemanticObjectPlaceholder>(DWRITE_INLINE_OBJECT_METRICS{width, height, std::min(options.fontSizeDip, height), FALSE});
                if (! object)
                    Failure::FailAllocation();
                placeholder = object.Get();
            }
            const auto objectOffset = native ? static_cast<UINT32>(native->display - content.display.first) : 0u;
            struct ImageInlines
            {
                std::array<PreparedLayoutAccess::InlineObject, RichImageResources::MaximumPlacements> ranges{};
                std::array<wil::com_ptr<IDWriteInlineObject>, RichImageResources::MaximumPlacements> objects{};
                std::size_t count{};
            };
            std::optional<ImageInlines> imageInlines;
            if (next.images)
            {
                imageInlines.emplace();
                for (auto& image : next.images->placements)
                    if (image.display.first >= content.display.first && image.display.last <= content.display.last && image.display.first < image.display.last)
                    {
                        const auto* mathState = image.AsMath();
                        const auto size       = image.Size();
                        const auto scale      = std::min(1.0f, options.widthDip / size.width);
                        const auto width = mathState && mathState->tag ? options.widthDip : size.width * scale, height = size.height * scale;
                        const auto object =
                            Microsoft::WRL::Make<SemanticObjectPlaceholder>(DWRITE_INLINE_OBJECT_METRICS{width, height, image.Baseline() * scale, FALSE});
                        if (! object)
                            Failure::FailAllocation();
                        const auto index             = imageInlines->count++;
                        imageInlines->objects[index] = object.Get();
                        imageInlines->ranges[index]  = {object.Get(),
                                                        static_cast<UINT32>(image.display.first - content.display.first),
                                                        static_cast<UINT32>(image.display.last - image.display.first)};
                    }
                std::sort(imageInlines->ranges.begin(),
                          imageInlines->ranges.begin() + static_cast<std::ptrdiff_t>(imageInlines->count),
                          [](const auto& a, const auto& b) { return a.first < b.first; });
            }
            const auto imageRanges =
                imageInlines ? std::span(imageInlines->ranges.data(), imageInlines->count) : std::span<PreparedLayoutAccess::InlineObject>{};
            // Reuse is decided against the document's own display and runs,
            // before any input copy, and paired without an identity map (W7.1).
            // Generated bibliography paragraphs are anchored to the document
            // root, which spans many stored source blocks. They have no
            // authored paragraph range to use as a reuse key.
            if (previousState && content.syntaxNode != 0u && node.identity != 0u && ! caretOnly && ! marker)
            {
                static_cast<void>(FindReusableBox(node.identity,
                                                  false,
                                                  paragraph,
                                                  bodyReuseCursor,
                                                  [&](const SemanticBox& old)
                {
                    const auto& priorNode = previousState->document->Syntax()->Nodes()[old.paragraph.syntaxNode];
                    const auto& prior     = old.layout.Content();
                    const auto& oldNodes  = previousState->document->Syntax()->Nodes();
                    const auto& newNodes  = next.document->Syntax()->Nodes();
                    const auto sameOwner  = [&](std::size_t left, std::size_t right)
                    {
                        return left == MarkdownNoNode ? right == MarkdownNoNode
                                                      : right != MarkdownNoNode && left < oldNodes.size() && right < newNodes.size() &&
                                                            oldNodes[left].identity != 0u && oldNodes[left].identity == newNodes[right].identity;
                    };
                    // The table's source is compared once per preparation, not once per cell (W7.5).
                    bool sameTable = old.paragraph.table == MarkdownNoNode && content.table == MarkdownNoNode;
                    if (old.paragraph.table != MarkdownNoNode && content.table != MarkdownNoNode)
                        sameTable = SameTableSource(old.paragraph.table, content.table);
                    bool sameNative = (! old.native && ! native);
                    if (old.native && native)
                    {
                        const auto oldExtent = old.native->paint->Geometry()->extent;
                        const auto newExtent = native->paint->Geometry()->extent;
                        sameNative = oldExtent.width == newExtent.width && oldExtent.height == newExtent.height && old.native->scale == native->scale &&
                                     old.native->display - old.paragraph.display.first == native->display - content.display.first;
                    }
                    bool sameImages = ! old.images && imageRanges.empty();
                    if (old.images && ! imageRanges.empty() && next.images)
                    {
                        std::size_t matched = 0u, priorCount = 0u;
                        for (const auto& item : old.images->placements)
                            if (item.owner == &old)
                                ++priorCount;
                        for (const auto& item : next.images->placements)
                        {
                            if (item.display.first < content.display.first || item.display.last > content.display.last ||
                                item.display.first == item.display.last)
                                continue;
                            const auto first = item.display.first - content.display.first, last = item.display.last - content.display.first;
                            const auto foundImage = std::ranges::find_if(old.images->placements,
                                                                         [&](const auto& candidate)
                            {
                                const auto* candidateMath = candidate.AsMath();
                                const auto* itemMath      = item.AsMath();
                                if (candidate.owner != &old || candidate.display.first - old.paragraph.display.first != first ||
                                    candidate.display.last - old.paragraph.display.first != last || bool(candidateMath) != bool(itemMath) ||
                                    bool(candidateMath && candidateMath->tag) != bool(itemMath && itemMath->tag))
                                    return false;
                                const auto a = candidate.Size(), b = item.Size();
                                return a.width == b.width && a.height == b.height && candidate.Baseline() == item.Baseline();
                            });
                            if (foundImage != old.images->placements.end())
                                ++matched;
                        }
                        sameImages = matched == imageRanges.size() && matched == priorCount;
                    }
                    if (! old.markerLayout && sameNative && sameImages && sameTable && sameOwner(old.paragraph.markerOwner, content.markerOwner) &&
                        old.paragraph.row == content.row && old.paragraph.column == content.column && old.paragraph.columns == content.columns &&
                        old.width == box->width && old.paragraph.indent == content.indent && old.paragraph.flags == content.flags &&
                        old.paragraph.heading == content.heading && old.paragraph.alignment == content.alignment &&
                        previousState->document->Syntax()->SliceInBlock(priorNode.block.source) == next.document->Syntax()->SliceInBlock(node.block.source) &&
                        SameDisplayInput(content.display, CompletedStrike(content), prior))
                    {
                        box->layout = old.layout;
                        ++next.reusedBoxes;
                        return true;
                    }
                    return false;
                }));
            }
            // An empty display range projects empty text, and no runs unless it
            // lies strictly inside a run (SemanticDisplayInput then keeps that
            // run with zero length); decided without building the input.
            const bool emptySite = caretOnly && ! table && ! native && imageRanges.empty() && content.display.first == content.display.last && [&]
            {
                const auto runs = next.document->Runs();
                const auto run  = std::lower_bound(
                    runs.begin(), runs.end(), content.display.first, [](const auto& item, auto offset) { return item.start + item.length <= offset; });
                return run == runs.end() || run->start >= content.display.first;
            }();
            if (! box->layout.Ready() && emptySite)
            {
                const auto found = std::ranges::find_if(
                    emptyLayouts, [&](const auto& entry) { return entry->width == options.widthDip && entry->alignment == options.textAlignment; });
                if (found != emptyLayouts.end())
                {
                    box->layout = (*found)->layout;
                }
            }
            if (! box->layout.Ready())
            {
                PreparedLayoutAccess::SemanticInput projection;
                PrepareBodyInput(content, projection);
                nativeFailure = PreparedLayoutAccess::PrepareSemantic(
                    box->layout, next.factory.get(), projection, options, false, placeholder.get(), objectOffset, imageRanges);
                if (FAILED(nativeFailure))
                    return;
                lastLayoutCalls = 1u;
                if (table)
                    ++DxUi::Detail::Work().rich.tableCellLayouts;
                if (emptySite)
                {
                    auto cached       = std::make_unique<EmptyLayout>();
                    cached->width     = options.widthDip;
                    cached->alignment = options.textAlignment;
                    cached->layout    = box->layout;
                    emptyLayouts.push_back(std::move(cached));
                }
            }
            if (imageInlines && imageInlines->count)
                for (auto& image : next.images->placements)
                    if (image.display.first >= content.display.first && image.display.last <= content.display.last && image.display.first < image.display.last)
                    {
                        std::vector<D2D1_RECT_F> rectangles;
                        nativeFailure =
                            box->layout.TryRange(image.display.first - content.display.first, image.display.last - content.display.first, rectangles);
                        if (FAILED(nativeFailure))
                            return;
                        if (rectangles.size() != 1u)
                            Failure::FailContract(E_UNEXPECTED);
                        image.bounds     = rectangles.front();
                        const auto local = image.display.first - content.display.first;
                        std::size_t lineStart{};
                        float lineTop{};
                        bool located{};
                        for (const auto& line : PreparedLayoutAccess::LineMetrics(box->layout))
                        {
                            if (local < lineStart + line.length)
                            {
                                // HitTestTextRange reports the complete line
                                // cell, including neighboring font descent.
                                // Paint the image at its actual inline baseline
                                // and pixel aspect ratio, never stretched to
                                // that larger SDK selection rectangle.
                                if (auto* mathState = image.AsMath())
                                {
                                    const auto lineEnd  = lineStart + line.length;
                                    const auto inObject = [&](std::size_t position)
                                    {
                                        const auto global = content.display.first + position;
                                        return std::ranges::any_of(next.images->placements, [&](const auto& item) {
                                            return item.display.first <= global && global < item.display.last;
                                        });
                                    };
                                    const auto usable = [&](std::size_t position)
                                    {
                                        return position >= lineStart && position < lineEnd && position < box->layout.Content().text.size() &&
                                               box->layout.Content().text[position] != L'\n' && ! inObject(position);
                                    };
                                    const auto after = image.display.last - content.display.first;
                                    auto before      = lineEnd;
                                    if (local > lineStart)
                                        nativeFailure = box->layout.TryPreviousCluster(local, before);
                                    if (FAILED(nativeFailure))
                                        return;
                                    const auto neighbor = usable(before) ? before : usable(after) ? after : lineEnd;
                                    CaretGeometry textCaret{};
                                    if (neighbor < lineEnd)
                                        nativeFailure = box->layout.TryCaret(neighbor, textCaret);
                                    else
                                        textCaret = StandaloneMathCaret(*box, local, options, lineTop, line.baseline);
                                    if (FAILED(nativeFailure))
                                        return;
                                    mathState->mathCaretTop = textCaret.y;
                                    image.caretHeight       = textCaret.height;
                                    mathState->hasMathCaret = true;
                                }
                                const auto size     = image.Size();
                                const auto scale    = std::min(1.0f, options.widthDip / size.width);
                                image.bounds.top    = lineTop + line.baseline - image.Baseline() * scale;
                                image.bounds.bottom = image.bounds.top + size.height * scale;
                                if (image.HasTags())
                                {
                                    image.bounds.left  = 0.f;
                                    image.bounds.right = options.widthDip;
                                }
                                else
                                    image.bounds.right = image.bounds.left + size.width * scale;
                                if (auto* mathState = image.AsMath())
                                    mathState->tagScale = scale;
                                located = true;
                                break;
                            }
                            lineStart += line.length;
                            lineTop += line.height;
                        }
                        if (! located)
                            Failure::FailContract(E_UNEXPECTED);
                        image.owner = box.get();
                        if (const auto* mathState = image.AsMath(); ! mathState || ! mathState->hasMathCaret)
                            image.caretHeight = options.fontSizeDip;
                        box->images = next.images.get();
                    }
            if (native)
            {
                std::vector<D2D1_RECT_F> rectangles(0u);
                nativeFailure = box->layout.TryRange(objectOffset, objectOffset + 1u, rectangles);
                if (FAILED(nativeFailure))
                    return;
                if (rectangles.size() != 1u)
                    Failure::FailContract(E_UNEXPECTED);
                // A fence is one graphic. DirectWrite's paragraph metrics
                // also count trailing whitespace and may exceed the layout
                // width when a centered graphic fills its column. Use the
                // measured placeholder origin and the actual drawing extent.
                const auto extent   = native->paint->Geometry()->extent;
                const auto width    = std::min(options.widthDip, static_cast<float>(extent.width) * native->scale);
                const auto height   = static_cast<float>(extent.height) * native->scale;
                const auto slot     = rectangles.front();
                const auto left     = std::clamp(slot.left, 0.0f, options.widthDip - width);
                native->bounds      = D2D1::RectF(left, slot.top, left + width, slot.top + height);
                native->caretHeight = options.fontSizeDip;
                native->rtl         = localRtl;
                box->native         = native;
            }
        }
        // A native diagram replaces its fence with one object. The fence's code
        // flags do not provide a backdrop for that object.
        if (next.codeChipsAvailable && ! box->native && next.document->Elements()[content.element].role != SemanticRole::Code && ! caretOnly)
            for (const auto& run : box->layout.Content().runs)
            {
                const bool marked = (run.flags & Marked) != 0u;
                next.markedText   = next.markedText || marked;
                if ((! marked && ((run.flags & Code) == 0u || next.options.markdownPresentation != MarkdownPresentationStyle::Subtle)) || run.length == 0u)
                    continue;
                std::vector<D2D1_RECT_F> chips;
                nativeFailure = box->layout.TryRange(run.start, run.start + run.length, chips);
                if (FAILED(nativeFailure))
                    return;
                // Cosmetic chip storage is independent of source/geometry
                // admission. Retain at most this many rectangles and omit all
                // chips consistently if a pathological document exceeds it.
                constexpr std::size_t maximumCodeChips = 16384u;
                if (chips.size() > maximumCodeChips - next.codeChipCount)
                {
                    next.codeChipsAvailable = false;
                    break;
                }
                next.codeChipCount += chips.size();
                auto& destination = marked ? box->markChips : box->codeChips;
                destination.insert(destination.end(), chips.begin(), chips.end());
            }
        bool scriptSupported = PreparedLayoutAccess::ScriptTargetSupported(box->layout, scriptColorTargetAvailable);
#if DXUI_ENABLE_DIAGNOSTICS
        if (testRichScriptTargetUnsupported &&
            std::ranges::any_of(box->layout.Content().runs, [](const auto& run) { return (run.flags & (Superscript | Subscript)) != 0u; }))
            scriptSupported = false;
#endif
        if (! scriptSupported)
            next.Reject(content.element, NativeFallbackReason::Unsupported);
        box->height = box->layout.Height();
        box->frame  = D2D1::RectF(box->x, box->y, box->x + box->width, box->y + box->height);
        if (paddedCode)
            box->frame = D2D1::RectF(box->x - codeInset - (rtl ? 0.0f : box->codeGutter),
                                     box->y - 6.0f - codeHeader,
                                     box->x + box->width + codeInset + (rtl ? box->codeGutter : 0.0f),
                                     box->y + box->height + 6.0f);
        if (native)
            box->frame = D2D1::RectF(box->x + native->bounds.left, box->y + native->bounds.top, box->x + native->bounds.right, box->y + native->bounds.bottom);
        float bottom = box->frame.bottom;
        if (content.markerOwner != MarkdownNoNode && ! split && consumeParagraph)
        {
            const auto [left, width] = PreparedLayoutAccess::HorizontalTextBounds(box->layout);
            const auto actualLeft    = rtl ? flowWidth - indent - quoteInset : indent + quoteInset - width;
            box->x                   = actualLeft - left;
            box->width               = width;
            box->frame               = D2D1::RectF(actualLeft, box->y, actualLeft + width, box->y + box->height);
        }
        if (marker)
        {
            // Two real layouts share one first baseline. The marker column is
            // measured once per list, so 9./10., tasks and continuation leaves
            // agree on the same text edge in either reading direction.
            const auto [left, width] = PreparedLayoutAccess::HorizontalTextBounds(marker->layout);
            const auto markerLines = PreparedLayoutAccess::LineMetrics(marker->layout), bodyLines = PreparedLayoutAccess::LineMetrics(box->layout);
            const float markerBaseline = markerLines.empty() ? 0.0f : markerLines.front().baseline;
            const float bodyBaseline   = bodyLines.empty() ? 0.0f : bodyLines.front().baseline;
            const float baseline       = std::max(markerBaseline, bodyBaseline);
            marker->markerOnly         = true;
            marker->y                  = y + baseline - markerBaseline;
            box->y                     = y + baseline - bodyBaseline;
            box->frame.top             = box->y;
            box->frame.bottom          = box->y + box->height;
            const auto actualLeft      = rtl ? flowWidth - indent - quoteInset : indent + quoteInset - width;
            marker->x                  = actualLeft - left;
            marker->width              = width;
            marker->frame              = D2D1::RectF(actualLeft, marker->y, actualLeft + width, marker->y + marker->height);
            bottom                     = std::max(marker->frame.bottom, box->frame.bottom);
            Union(next.bounds[content.element], marker->frame);
            next.glyphBoxes.push_back(next.boxes.size());
            next.boxes.push_back(std::move(marker));
        }
        if (table)
        {
            rowHeight         = std::max(rowHeight, box->height);
            rowCalloutSpacing = std::max(rowCalloutSpacing, panelSpacing.after);
            flowItem          = ItemOwner(content);
        }
        else if (HasSpacingPolicy())
        {
            if (caretOnly)
                emptyHeight = AddHeight(emptyHeight, box->height, nativeFailure);
            else
            {
                flowBottom  = panelSpacing.after > 0.f ? AddHeight(bottom, panelSpacing.after, nativeFailure) : bottom;
                emptyHeight = 0.0f;
                gapAfter =
                    next.options.paragraphSpacingAfterLines && next.document->Elements()[content.element].role == SemanticRole::Paragraph ? paragraphGap : 8.0f;
                if (next.options.semanticSpacing && content.heading > 0 && content.heading <= 6)
                    gapAfter = next.options.semanticSpacing->headingAfterDip[content.heading - 1];
                if (! next.options.paper && next.options.markdownPresentation == MarkdownPresentationStyle::Subtle && content.heading > 0u &&
                    content.heading <= 2u)
                    gapAfter = std::max(gapAfter, 14.0f);
                flowItem = ItemOwner(content);
            }
            y = AddHeight(flowBottom, std::max(gapAfter, emptyHeight), nativeFailure);
        }
        else
        {
            const auto gap =
                next.options.markdownPresentation == MarkdownPresentationStyle::Subtle && content.heading > 0u && content.heading <= 2u ? 14.f : 8.f;
            y = AddHeight(bottom, gap + panelSpacing.after, nativeFailure);
        }
        const bool headingRule = next.options.paper
                                     ? paperTitle && next.options.paper->titleUnderline
                                     : next.options.markdownPresentation == MarkdownPresentationStyle::Subtle && content.heading > 0u && content.heading <= 2u;
        if (headingRule && ! caretOnly)
        {
            const auto lineY = bottom + 3.0f;
            next.decorations->headingRules.push_back(D2D1::RectF(box->x, lineY, box->x + box->width, lineY + 1.0f));
            Union(next.bounds[content.element], next.decorations->headingRules.back());
        }
        if (consumeParagraph)
            ++paragraph;
        if (consumeEmptyLine)
            ++emptyLine;
        Union(next.bounds[content.element], box->frame);
        if (! caretOnly)
            next.glyphBoxes.push_back(next.boxes.size());
        next.boxes.push_back(std::move(box));
    }
    void PlaceRowOne()
    {
        auto& next = *state;
        if (rowPlacement < next.boxes.size())
        {
            auto& box = *next.boxes[rowPlacement++];
            const float outerWidth =
                next.options.widthDip - std::min(next.options.widthDip - 1.0f,
                                                 static_cast<float>(std::min(box.paragraph.indent, 64u)) *
                                                         (next.options.semanticSpacing ? next.options.semanticSpacing->containerIndentDip : 16.0f) +
                                                     Gutter(box.paragraph));
            float cellWidth = (outerWidth - 2.0f * QuoteInset(box.paragraph, outerWidth)) / static_cast<float>(box.paragraph.columns);
            if (next.options.markdownPresentation == MarkdownPresentationStyle::Subtle)
            {
                const auto* sizing = FindTableSizing(box.paragraph.table);
                if (! sizing || sizing->widths.size() != box.paragraph.columns)
                    Failure::FailContract(E_UNEXPECTED);
                cellWidth = sizing->widths[box.paragraph.column];
            }
            const auto inset =
                std::min(next.options.markdownPresentation == MarkdownPresentationStyle::Subtle ? 10.0f : 6.0f, std::max(0.0f, (cellWidth - 1.0f) * .5f));
            const auto left                    = box.x - inset;
            rowLeft                            = std::min(rowLeft, left);
            rowRight                           = std::max(rowRight, left + cellWidth);
            box.frame                          = D2D1::RectF(left, y, left + cellWidth, y + rowHeight + 12.0f);
            next.width                         = std::max(next.width, box.frame.right);
            next.bounds[box.paragraph.element] = box.frame;
            return;
        }
        if (next.options.markdownPresentation == MarkdownPresentationStyle::Subtle && rowLeft < rowRight)
            next.decorations->tableRows.push_back(D2D1::RectF(rowLeft, y, rowRight, y + rowHeight + 12.0f));
        y = AddHeight(y, rowHeight + 12.0f + rowCalloutSpacing, nativeFailure);
        if (HasSpacingPolicy())
        {
            flowBottom  = y; // Row frame already includes its original padding.
            gapAfter    = 0.0f;
            emptyHeight = 0.0f;
        }
        rowActive = false;
        phase     = Phase::Layouts;
    }
};
#pragma warning(pop)
PreparedSemanticGeometry::PreparedSemanticGeometry() noexcept  = default;
PreparedSemanticGeometry::~PreparedSemanticGeometry() noexcept = default;
LayoutPreparationStatus PreparedSemanticGeometry::Begin(IDWriteFactory* factory,
                                                        std::shared_ptr<const SemanticDocument> document,
                                                        const LayoutOptions& options,
                                                        ID2D1Factory* drawing,
                                                        FlowchartResourceEpoch epochs,
                                                        std::shared_ptr<const RichImageResourceSet> images,
                                                        ID2D1RenderTarget* raster)
{
    const Failure::Scope failureScope;
    _beginResult            = S_OK;
    const auto validSpacing = [](const std::optional<float>& value, float maximum) noexcept
    { return ! value || (std::isfinite(value.value()) && value.value() >= 0.0f && value.value() <= maximum); };
    const auto validFontName = [](std::wstring_view name, bool emptyAllowed) noexcept
    { return (emptyAllowed || ! name.empty()) && name.size() <= 255u && IsValidUtf16(name); };
    if (! validFontName(options.fontFamily, false) || ! validFontName(options.codeFontFamily, false) || ! validFontName(options.mathFontFamily, false) ||
        ! validFontName(options.locale, true))
    {
        _beginResult = E_INVALIDARG;
        return LayoutPreparationStatus::Failed;
    }
    if (! factory || ! document || ! std::isfinite(options.widthDip) || options.widthDip <= 0.0f || ! std::isfinite(options.fontSizeDip) ||
        ! std::isfinite(options.dpi) || options.dpi <= 0.0f || options.dpi > 4096.0f || options.fontSizeDip <= 0.0f ||
        ! std::isfinite(options.mathAbsoluteUnitScale) || options.mathAbsoluteUnitScale <= 0.f || options.mathAbsoluteUnitScale > 16.f ||
        ! std::isfinite(options.diagramLabelWidthDip) || options.diagramLabelWidthDip < 0.f || options.diagramLabelWidthDip > 4096.f ||
        (options.diagramLabelWidthDip > 0.f && options.diagramLabelWidthDip < 1.f) || ! validSpacing(options.paragraphSpacingAfterLines, 4.0f) ||
        ! validSpacing(options.listItemSpacingDip, 256.0f) || (options.semanticSpacing && ! options.semanticSpacing->IsValid()) ||
        (options.paper && (! options.paper->IsValid() || ! IsEditBoundary(document->Syntax()->Source(), options.paper->wideUntil))) ||
        (options.markdownPresentation != MarkdownPresentationStyle::Default && options.markdownPresentation != MarkdownPresentationStyle::Subtle))
    {
        _beginResult = E_INVALIDARG;
        return LayoutPreparationStatus::Failed;
    }
    const auto diagrams    = SemanticExtensionAccess::Diagrams(*document);
    const auto nativeCount = diagrams.size() + SemanticExtensionAccess::Maths(*document).size();
    if (nativeCount > RichImageResources::MaximumPlacements || (images && images->placements.size() > RichImageResources::MaximumPlacements - nativeCount))
    {
        _beginResult = E_BOUNDS;
        return LayoutPreparationStatus::Failed;
    }
    const auto maths = SemanticExtensionAccess::Maths(*document);
    if (((images && ! images->placements.empty()) || ! maths.empty()) && ! raster)
    {
        _beginResult = E_INVALIDARG;
        return LayoutPreparationStatus::Failed;
    }
    std::size_t retainedBytes{};
    if (images)
        for (std::size_t index = 0u; index < images->placements.size(); ++index)
        {
            const auto& resource = images->placements[index];
            if (! resource.image || resource.element >= document->Elements().size() || document->Elements()[resource.element].role != SemanticRole::Image)
            {
                _beginResult = E_INVALIDARG;
                return LayoutPreparationStatus::Failed;
            }
            const auto prior = std::find_if(images->placements.begin(),
                                            images->placements.begin() + static_cast<std::ptrdiff_t>(index),
                                            [&](const auto& value) { return value.image == resource.image; });
            if (prior == images->placements.begin() + static_cast<std::ptrdiff_t>(index))
            {
                if (resource.image->RetainedBytes() > RichImageResources::MaximumDecodedBytes - retainedBytes)
                {
                    _beginResult = E_BOUNDS;
                    return LayoutPreparationStatus::Failed;
                }
                retainedBytes += resource.image->RetainedBytes();
            }
        }
    // Hosting supplies its raster target, not knowledge of extension storage.
    // CPU-only callers may still supply a factory without a raster target.
    wil::com_ptr<ID2D1Factory> targetFactory;
    if (! diagrams.empty() && ! drawing && raster)
    {
        raster->GetFactory(targetFactory.put());
        drawing = targetFactory.get();
    }
    if (! diagrams.empty() && ! drawing)
    {
        _beginResult = E_INVALIDARG;
        return LayoutPreparationStatus::Failed;
    }
    _rejectedNativeObjects.clear();
    const bool carry = ! IsFreshPreparationForTest();
    const auto same  = [&](const State& state)
    {
        return state.factory.get() == factory && state.document == document && SameOptions(state.options, options) && state.imageResources == images &&
               state.imageEpochs.typography == epochs.typography &&
               (! state.images || (state.images->targetIdentity == raster && state.imageEpochs == epochs)) &&
               (! state.hasScripts || state.scriptTarget.get() == raster) &&
               (! state.native || (state.native->drawing.get() == drawing && state.native->epochs == epochs &&
                                   (! state.native->targetBound || state.native->targetIdentity == raster)));
    };
    if (carry && _next && same(*_next->state))
        return LayoutPreparationStatus::Pending;
    if (carry && _state && same(*_state))
    {
        _next.reset();
        _valid = true;
        return LayoutPreparationStatus::Complete;
    }
    // Completion/frame publication replaces the immutable snapshot. Prepared
    // objects carry from the published generation only (W2.3, never from an
    // abandoned preparation and never across two generations): rasters by
    // decoded-pixel identity, SVG rasters by pixels and raster size, formulas
    // and diagrams by exact content, while factory, target, resource epochs and
    // options stay compatible. Placement geometry is rebuilt for the new
    // snapshot, and what the new one does not claim is released when it is
    // published. The oracle's fresh scene carries nothing.
    const NativeImageGeometry* previousImages = nullptr;
    if (carry && _state && _state->images && _state->factory.get() == factory && _state->images->targetIdentity == raster && _state->imageEpochs == epochs)
    {
        LayoutOptions priorOptions = _state->options;
        priorOptions.widthDip      = options.widthDip;
        if (SameOptions(priorOptions, options))
            previousImages = _state->images.get();
    }
    // Carried formulas compare their sources through views of the previous document's element names: that document must
    // be the one the published State keeps alive for the whole preparation (it is released only after publication).
    if (previousImages && previousImages->owner != _state->document.get())
        Failure::FailContract(E_UNEXPECTED);
    const auto* previous =
        carry && _state && _state->factory.get() == factory && _state->imageEpochs == epochs && SameOptions(_state->options, options) ? _state.get() : nullptr;
    const auto* previousNative = carry && _state && _state->factory.get() == factory && _state->native && _state->native->drawing.get() == drawing &&
                                         _state->native->epochs == epochs && _state->options.fontFamily == options.fontFamily &&
                                         _state->options.fontSizeDip == options.fontSizeDip && _state->options.locale == options.locale &&
                                         _state->options.readingDirection == options.readingDirection &&
                                         _state->options.diagramLabelWidthDip == options.diagramLabelWidthDip &&
                                         _state->options.autoParagraphDirection == options.autoParagraphDirection &&
                                         _state->options.mathAbsoluteUnitScale == options.mathAbsoluteUnitScale
                                     ? _state.get()
                                     : nullptr;
    auto next                  = std::make_unique<Preparation>(
        std::move(document), factory, options, drawing, epochs, std::move(images), raster, previousImages, previous, previousNative);
    // The line number and badge layouts are shared with the published geometry (W7.6). The oracle's fresh scene builds them
    // all: IsFreshPreparationForTest is the seam W2.3 added for carrying (above), a thread-local flag read in every
    // configuration and set only by Detail::SetFreshPreparationForTest (not a public API, called by the oracle alone), so a
    // shipping process always uses the cache.
    // A Subtle table's column sizing carries from the published generation, as the prepared objects above do (W7.5): with
    // the same factory, never into the oracle's fresh scene; the options are compared per table, apart from the width.
    if (carry && _state && _state->factory.get() == factory && _state->tableSizing && _state->imageEpochs.typography == epochs.typography &&
        options.markdownPresentation == MarkdownPresentationStyle::Subtle)
        next->previousTableState = _state.get();
    if (carry && options.markdownPresentation == MarkdownPresentationStyle::Subtle)
    {
        if (! _codeLayouts)
            _codeLayouts = std::make_unique<CodeLayoutCache>();
        _codeLayouts->Bind(factory, epochs.typography);
        next->codeLayouts = _codeLayouts.get();
    }
    _next.swap(next);
    return LayoutPreparationStatus::Pending;
}
LayoutAdvance PreparedSemanticGeometry::Advance(LayoutWorkBudget budget)
{
    const Failure::Scope failureScope;
    if (! budget.maximumLayouts || ! budget.maximumBlockSteps || budget.maximumUploadBytes < 4u)
        return {LayoutPreparationStatus::Failed, 0u, 0u, 0u, E_INVALIDARG};
    if (! _next)
        return {};
    LayoutAdvance result{LayoutPreparationStatus::Pending};
    try
    {
        while (result.blockSteps < budget.maximumBlockSteps)
        {
            auto& work = *_next;
            if (FAILED(work.nativeFailure))
            {
                result.status = LayoutPreparationStatus::Failed;
                result.result = work.nativeFailure;
                _next.reset();
                return result;
            }
            if (work.state->nativeCapacityRejected)
            {
                result.status = LayoutPreparationStatus::Failed;
                result.result = E_BOUNDS;
                _next.reset();
                return result;
            }
            if (work.phase == Preparation::Phase::IndexReuse)
            {
                // Previous boxes pair by order and block range (FindReusableBox);
                // no identity map of the previous boxes is built (W7.1).
                work.phase = Preparation::Phase::IndexElements;
                continue;
            }
            else if (work.phase == Preparation::Phase::IndexElements)
            {
                const auto elements = work.state->document->Elements();
                if (work.boundsIndex == elements.size())
                {
                    work.boundsIndex = 0u;
                    std::ranges::sort(work.footerRanges, {}, [](const auto& row) { return row.source.first; });
                    work.phase = work.literalDefinitionNodes.empty() && work.footerRanges.empty() && ! work.spacingItems
                                     ? Preparation::Phase::CountSites
                                     : Preparation::Phase::IndexLiteralDefinitions;
                    continue;
                }
                const auto index = work.boundsIndex++;
                if (elements[index].syntaxNode != MarkdownNoNode)
                {
                    work.state->nodeElements[elements[index].syntaxNode] = index;
                    if (elements[index].role == SemanticRole::Footnote)
                    {
                        if (work.nodeSections.empty())
                            work.nodeSections.assign(work.state->nodeElements.size(), 0u);
                        work.footerRanges.push_back({elements[index].source, elements[index].display, elements[index].syntaxNode + 1u});
                    }
                    if (elements[index].role == SemanticRole::Code &&
                        work.state->document->Syntax()->Nodes()[elements[index].syntaxNode].block.kind == MarkdownBlockKind::FootnoteDefinition &&
                        work.literalDefinitionNodes.empty())
                        work.literalDefinitionNodes.assign(work.state->nodeElements.size(), false);
                }
            }
            else if (work.phase == Preparation::Phase::IndexLiteralDefinitions)
            {
                const auto& nodes = work.state->document->Syntax()->Nodes();
                if (work.boundsIndex == nodes.size())
                {
                    work.boundsIndex = 0u;
                    work.phase       = work.footerRanges.empty() ? Preparation::Phase::CountSites : Preparation::Phase::IndexCaretAnchors;
                    continue;
                }
                const auto index  = work.boundsIndex++;
                const auto parent = nodes[index].parent;
                if (parent != MarkdownNoNode && parent >= index)
                    Failure::FailContract(E_UNEXPECTED);
                const auto element = work.state->nodeElements[index];
                if (work.spacingItems)
                    (*work.spacingItems)[index] = nodes[index].block.kind == MarkdownBlockKind::ListItem ? index
                                                  : parent == MarkdownNoNode                             ? MarkdownNoNode
                                                                                                         : (*work.spacingItems)[parent];
                if (! work.literalDefinitionNodes.empty())
                    work.literalDefinitionNodes[index] = (parent != MarkdownNoNode && work.literalDefinitionNodes[parent]) ||
                                                         (nodes[index].block.kind == MarkdownBlockKind::FootnoteDefinition && element != MarkdownNoNode &&
                                                          work.state->document->Elements()[element].role == SemanticRole::Code);
                if (! work.nodeSections.empty())
                    work.nodeSections[index] = element != MarkdownNoNode && work.state->document->Elements()[element].role == SemanticRole::Footnote
                                                   ? index + 1u
                                               : parent != MarkdownNoNode ? work.nodeSections[parent]
                                                                          : 0u;
            }
            else if (work.phase == Preparation::Phase::IndexCaretAnchors)
            {
                const auto spans = work.state->document->Map().Spans();
                if (work.boundsIndex == spans.size())
                {
                    std::ranges::sort(work.caretAnchors, {}, [](const auto& anchor) { return std::pair{anchor.section, anchor.source.first}; });
                    work.boundsIndex = 0u;
                    work.phase       = Preparation::Phase::IndexCaretSites;
                    continue;
                }
                const auto& span = spans[work.boundsIndex++];
                if (span.primary && span.source.first != span.source.last)
                    work.caretAnchors.push_back({span.source, span.display, work.SectionAt(span.source.first)});
            }
            else if (work.phase == Preparation::Phase::IndexCaretSites)
            {
                const auto lines = work.state->document->Syntax()->EmptyLines();
                if (work.boundsIndex == lines.size())
                {
                    std::ranges::sort(
                        work.caretSites, {}, [&](const auto& site) { return std::tuple{site.display, lines[site.index].source.first, site.index}; });
                    work.boundsIndex = 0u;
                    work.phase       = Preparation::Phase::CountSites;
                    continue;
                }
                const auto index = work.boundsIndex++;
                work.caretSites.push_back({index, work.CaretDisplay(lines[index])});
            }
            else if (work.phase == Preparation::Phase::CountSites)
            {
                // Preflight the same display-order merge, one metadata event at
                // a time. Overflow never spends thousands of SDK layout calls
                // before discovering that source fallback was required.
                const auto paragraphs = work.state->document->Paragraphs();
                const auto lines      = work.state->document->Syntax()->EmptyLines();
                if (work.emptyLine < lines.size() && work.LiteralDefinitionLine(work.emptyLine))
                {
                    ++work.emptyLine;
                    ++result.blockSteps;
                    continue;
                }
                if (work.paragraph == paragraphs.size() && work.emptyLine == lines.size())
                {
                    work.paragraph = work.emptyLine = 0u;
                    work.phase = work.state->options.paragraphSpacingAfterLines.value_or(0.0f) > 0.0f && work.state->options.lineHeightMultiplier == 0.0f
                                     ? Preparation::Phase::BodyLine
                                     : Preparation::Phase::NativeObjects;
                    continue;
                }
                std::size_t additional = 1u;
                if (work.emptyLine < lines.size() && (work.paragraph == paragraphs.size() || work.EmptyBefore(work.emptyLine, paragraphs[work.paragraph])))
                {
                    if (work.paragraph < paragraphs.size() && work.EmptyOwnsParagraph(work.emptyLine, paragraphs[work.paragraph]))
                    {
                        if (Preparation::SplitMarker(paragraphs[work.paragraph]))
                            ++additional;
                        ++work.paragraph;
                    }
                    ++work.emptyLine;
                }
                else
                {
                    if (Preparation::SplitMarker(paragraphs[work.paragraph]))
                        ++additional;
                    ++work.paragraph;
                }
                work.plannedBoxes += additional;
                if (work.plannedBoxes > SemanticDocument::MaximumParagraphs)
                {
                    result.status = LayoutPreparationStatus::Failed;
                    result.result = E_BOUNDS;
                    _next.reset();
                    return result;
                }
            }
            else if (work.phase == Preparation::Phase::BodyLine)
            {
                if (result.layoutsPrepared == budget.maximumLayouts)
                    break;
                work.MeasureBodyLine();
                if (FAILED(work.nativeFailure))
                {
                    result.status = LayoutPreparationStatus::Failed;
                    result.result = work.nativeFailure;
                    _next.reset();
                    return result;
                }
                ++result.layoutsPrepared;
                work.phase = Preparation::Phase::NativeObjects;
            }
            else if (work.phase == Preparation::Phase::NativeObjects)
            {
                auto& state         = *work.state;
                const auto diagrams = SemanticExtensionAccess::Diagrams(*state.document);
                if (work.nativeIndex == diagrams.size())
                {
                    if (state.native)
                        std::erase_if(state.native->placements, [](const auto& item) { return ! item.paint; });
                    work.phase = Preparation::Phase::NativeImages;
                    continue;
                }
                auto& placement = state.native->placements[work.nativeIndex];
                if ((! placement.paint || placement.paint->Pending()) && result.layoutsPrepared == budget.maximumLayouts)
                    break;
                if (state.options.fontSizeDip > 512.0f)
                {
                    state.Reject(placement.element);
                    ++work.nativeIndex;
                    ++result.blockSteps;
                    continue;
                }
                if (! placement.paint && work.previousNativeState && work.previousNativeState->native)
                {
                    // W2.3: carry a finished diagram of the previous publication by its exact graph source, each previous
                    // diagram to at most one new one. The model's revision field only names the syntax revision that
                    // parsed it; a model is a function of its source. Typography, factories and epochs were checked
                    // before this generation was read (Begin); the palette also needs the same raster target.
                    const auto& graph   = *diagrams[work.nativeIndex].graph;
                    const auto& retired = work.previousNativeState->native->placements;
                    for (std::size_t prior = 0u; prior < retired.size() && prior < work.nativeClaimed.size(); ++prior)
                    {
                        const auto& retained = retired[prior];
                        if (work.nativeClaimed[prior] || ! retained.paint || ! retained.paint->Ready())
                            continue;
                        const auto* source = SemanticExtensionAccess::Diagram(*work.previousNativeState->document, retained.element);
                        if (! source || ! source->graph || source->graph->source != graph.source)
                            continue;
                        work.nativeClaimed[prior] = 1u;
                        placement.paint           = retained.paint;
                        if (retained.palette && retained.palette->Ready() && retained.palette->target.get() == work.raster.get())
                            placement.palette = retained.palette;
                        break;
                    }
                    if (placement.paint)
                    {
                        ++result.blockSteps;
                        continue;
                    }
                }
                if (! placement.paint)
                {
                    placement.paint = std::make_shared<PreparedFlowchart>();
                    ++DxUi::Detail::Work().rich.diagramPreparations;
                    const auto admission = placement.paint->Begin(
                        state.factory.get(), state.native->drawing.get(), diagrams[work.nativeIndex].graph, state.options, state.native->epochs);
                    if (admission == LayoutPreparationStatus::Failed)
                    {
                        result.status = LayoutPreparationStatus::Failed;
                        result.result = FAILED(placement.paint->Result()) ? placement.paint->Result() : E_FAIL;
                        _next.reset();
                        return result;
                    }
                    ++result.blockSteps;
                    continue;
                }
                if (placement.paint->Pending())
                {
                    const auto advance =
                        placement.paint->Advance({budget.maximumLayouts - result.layoutsPrepared, budget.maximumBlockSteps - result.blockSteps});
                    result.layoutsPrepared += advance.layoutsPrepared;
                    result.blockSteps += advance.blockSteps;
                    if (advance.status == LayoutPreparationStatus::Failed)
                    {
                        result.status = LayoutPreparationStatus::Failed;
                        result.result = FAILED(advance.result) ? advance.result : E_FAIL;
                        _next.reset();
                        return result;
                    }
                    if (advance.status == LayoutPreparationStatus::Complete && ! placement.paint->Ready())
                    {
                        state.Reject(placement.element);
                        placement.paint.reset();
                        ++work.nativeIndex;
                    }
                    if (! advance.blockSteps && ! advance.layoutsPrepared)
                        break;
                    continue;
                }
                const auto& graph = diagrams[work.nativeIndex].graph;
                if (DiagramPalette::Needed(*graph))
                {
                    if (! work.raster)
                    {
                        state.Reject(placement.element, NativeFallbackReason::Unsupported);
                        placement.paint.reset();
                        ++work.nativeIndex;
                        ++result.blockSteps;
                        continue;
                    }
                    if (! placement.palette)
                    {
                        placement.palette = std::make_shared<DiagramPalette>(graph, work.raster.get());
                        if (FAILED(placement.palette->Result()))
                        {
                            result.status = LayoutPreparationStatus::Failed;
                            result.result = placement.palette->Result();
                            _next.reset();
                            return result;
                        }
                        ++result.blockSteps;
                        continue;
                    }
                    if (! placement.palette->Ready())
                    {
                        placement.palette->Advance();
                        if (FAILED(placement.palette->Result()))
                        {
                            result.status = LayoutPreparationStatus::Failed;
                            result.result = placement.palette->Result();
                            _next.reset();
                            return result;
                        }
                        ++result.blockSteps;
                        continue;
                    }
                }
                ++work.nativeIndex;
                ++result.blockSteps;
                continue;
            }
            else if (work.phase == Preparation::Phase::NativeImages)
            {
                if (! work.state->images || work.imageIndex == work.state->images->placements.size())
                {
                    if (work.state->images)
                        work.state->images->svgContext.reset();
                    work.raster.reset();
                    work.phase = Preparation::Phase::CodeLabels;
                    continue;
                }
                if (const auto* mathState = work.state->images->placements[work.imageIndex].AsMath())
                {
                    const auto& placement = work.state->images->placements[work.imageIndex];
                    if ((! mathState->bodyReady || ! placement.TagsReady()) && result.layoutsPrepared == budget.maximumLayouts)
                        break;
                    const auto progress = work.state->images->PrepareMath(work.imageIndex, work.raster.get());
                    if (progress == NativeImageGeometry::MathProgress::Failed)
                    {
                        result.status = LayoutPreparationStatus::Failed;
                        result.result = work.state->images->nativeResult;
                        _next.reset();
                        return result;
                    }
                    if (progress == NativeImageGeometry::MathProgress::Complete)
                        ++work.imageIndex;
                    else if (progress == NativeImageGeometry::MathProgress::Layout)
                        ++result.layoutsPrepared;
                    else if (progress == NativeImageGeometry::MathProgress::Unsupported || progress == NativeImageGeometry::MathProgress::Capacity)
                    {
                        ++result.layoutsPrepared;
                        work.state->Reject(placement.element,
                                           progress == NativeImageGeometry::MathProgress::Capacity ? NativeFallbackReason::Capacity
                                                                                                   : NativeFallbackReason::Unsupported);
                        work.state->images->placements.erase(work.state->images->placements.begin() + static_cast<std::ptrdiff_t>(work.imageIndex));
                    }
                    ++result.blockSteps;
                    continue;
                }
                if (budget.maximumUploadBytes - result.uploadedBytes < 4u)
                    break;
                const auto upload = work.state->images->PrepareOne(
                    work.imageIndex, work.raster.get(), budget.maximumUploadBytes - result.uploadedBytes, budget.maximumUploadBytes);
                if (FAILED(upload.result))
                {
                    result.status = LayoutPreparationStatus::Failed;
                    result.result = upload.result;
                    _next.reset();
                    return result;
                }
                if (upload.unsupported)
                    work.state->images->placements.erase(work.state->images->placements.begin() + static_cast<std::ptrdiff_t>(work.imageIndex));
                else if (upload.complete)
                    ++work.imageIndex;
                result.uploadedBytes += upload.bytes;
                ++result.blockSteps;
                // One bounded data upload per turn. Large bitmaps remain
                // private until every tile is ready; duplicates share pixels.
                if (upload.attempted)
                    break;
                // A reused placement already consumed its one event above.
                // Do not count it again in the common phase-step tail.
                continue;
            }
            else if (work.phase == Preparation::Phase::CodeLabels)
            {
                const auto elements = work.state->document->Elements();
                if (! work.state->codeLabels || work.codeLabelIndex == elements.size())
                {
                    work.phase = Preparation::Phase::MarkerLayouts;
                    continue;
                }
                if (result.layoutsPrepared == budget.maximumLayouts)
                    break;
                const auto index    = work.codeLabelIndex++;
                const auto& element = elements[index];
                const auto& nodes   = work.state->document->Syntax()->Nodes();
                if (element.role == SemanticRole::Code && element.syntaxNode < nodes.size() &&
                    nodes[element.syntaxNode].block.kind == MarkdownBlockKind::FencedCode)
                {
                    auto language = work.state->document->Syntax()->SliceInBlock(nodes[element.syntaxNode].block.info);
                    while (! language.empty() && (language.front() == L' ' || language.front() == L'\t'))
                        language.remove_prefix(1u);
                    const auto end = language.find_first_of(L" \t\r\n");
                    if (end != language.npos)
                        language = language.substr(0u, end);
                    if (! language.empty() && language.size() <= 128u)
                    {
                        // One badge per language (W7.6): fences of the same language share one layout, and so does
                        // the next generation of the geometry.
                        if (! work.codeBadgeOptionsReady)
                        {
                            work.codeBadgeOptions                      = work.state->options;
                            work.codeBadgeOptions.widthDip             = std::max(1.0f, work.codeBadgeOptions.widthDip - 12.0f);
                            work.codeBadgeOptions.fontSizeDip          = std::max(1.0f, work.codeBadgeOptions.fontSizeDip * 0.75f);
                            work.codeBadgeOptions.lineHeightMultiplier = 0.0f;
                            work.codeBadgeOptionsReady                 = true;
                        }
                        auto label = work.codeLayouts ? work.codeLayouts->Find(CodeLayoutCache::Kind::Badge, language, work.codeBadgeOptions)
                                                      : std::shared_ptr<const PreparedLayout>{};
                        if (! label)
                        {
                            ::DxUi::RichText::Document labelSource{std::wstring(language)};
                            auto projection = Project(labelSource.Snapshot(), labelSource.Revision(), ViewMode::Source);
                            auto prepared   = std::make_shared<PreparedLayout>();
                            const HRESULT prepareResult =
                                PreparedLayoutAccess::Prepare(*prepared, work.state->factory.get(), projection, work.codeBadgeOptions);
                            if (FAILED(prepareResult))
                            {
                                result.status = LayoutPreparationStatus::Failed;
                                result.result = prepareResult;
                                _next.reset();
                                return result;
                            }
                            ++DxUi::Detail::Work().rich.codeBadgeLayouts;
                            ++result.layoutsPrepared;
                            label = std::move(prepared);
                            if (work.codeLayouts)
                                work.codeLayouts->Insert(CodeLayoutCache::Kind::Badge, language, work.codeBadgeOptions, label);
                        }
                        (*work.state->codeLabels)[index] = std::move(label);
                    }
                }
            }
            else if (work.phase == Preparation::Phase::MarkerLayouts)
            {
                if (result.layoutsPrepared == budget.maximumLayouts)
                    break;
                if (work.MeasureMarkerOne())
                    ++result.layoutsPrepared;
                if (FAILED(work.nativeFailure))
                {
                    result.status = LayoutPreparationStatus::Failed;
                    result.result = work.nativeFailure;
                    _next.reset();
                    return result;
                }
            }
            else if (work.phase == Preparation::Phase::TableAllocate)
                work.AllocateTableOne();
            else if (work.phase == Preparation::Phase::Layouts)
            {
                if (result.layoutsPrepared == budget.maximumLayouts)
                    break;
                work.LayoutOne();
                result.layoutsPrepared += work.lastLayoutCalls;
                if (FAILED(work.nativeFailure))
                {
                    result.status = LayoutPreparationStatus::Failed;
                    result.result = work.nativeFailure;
                    _next.reset();
                    return result;
                }
            }
            else if (work.phase == Preparation::Phase::CodeNumbers)
            {
                const auto& boxes = work.state->boxes;
                if (work.codeNumberBox == boxes.size())
                {
                    work.phase = work.footerRanges.empty() ? Preparation::Phase::SourceLines : Preparation::Phase::IndexSourceBoxes;
                    continue;
                }
                const auto& box  = *boxes[work.codeNumberBox];
                const auto lines = PreparedLayoutAccess::LineMetrics(box.layout);
                if (box.codeGutter == 0.0f || lines.size() > 4096u || work.codeNumberLine == lines.size() || work.state->codeNumbers.size() == 4096u)
                {
                    ++work.codeNumberBox;
                    work.codeNumberLine = work.codeNumberOffset = 0u;
                    work.codeNumberValue                        = 1u;
                    work.codeNumberY                            = 0.0f;
                    work.codeNumberNeeded                       = true;
                    work.codeNumberOptionsReady                 = false;
                    continue;
                }
                const auto line  = lines[work.codeNumberLine];
                const auto& text = box.layout.Content().text;
                if (work.codeNumberNeeded && line.length > 0u)
                {
                    // The options of a fence's numbers: its gutter format and reading direction (W7.6).
                    if (! work.codeNumberOptionsReady)
                    {
                        auto& options               = work.codeNumberOptions;
                        options                     = work.state->options;
                        options.widthDip            = box.codeGutter - 8.0f;
                        options.fontFamily          = options.codeFontFamily;
                        options.fontSizeDip         = options.codeFontSizeDip > 0.0f ? options.codeFontSizeDip : options.fontSizeDip;
                        options.textAlignment       = DWRITE_TEXT_ALIGNMENT_TRAILING;
                        options.readingDirection    = box.rtl ? DWRITE_READING_DIRECTION_RIGHT_TO_LEFT : DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
                        work.codeNumberOptionsReady = true;
                    }
                    const std::wstring digits = std::to_wstring(work.codeNumberValue);
                    auto layout               = work.codeLayouts ? work.codeLayouts->Find(CodeLayoutCache::Kind::Number, digits, work.codeNumberOptions)
                                                                 : std::shared_ptr<const PreparedLayout>{};
                    if (! layout)
                    {
                        if (result.layoutsPrepared == budget.maximumLayouts)
                            break;
                        ::DxUi::RichText::Document labelSource{digits};
                        auto projection             = Project(labelSource.Snapshot(), labelSource.Revision(), ViewMode::Source);
                        auto prepared               = std::make_shared<PreparedLayout>();
                        const HRESULT prepareResult = PreparedLayoutAccess::Prepare(*prepared, work.state->factory.get(), projection, work.codeNumberOptions);
                        if (FAILED(prepareResult))
                        {
                            result.status = LayoutPreparationStatus::Failed;
                            result.result = prepareResult;
                            _next.reset();
                            return result;
                        }
                        ++DxUi::Detail::Work().rich.codeNumberLayouts;
                        ++result.layoutsPrepared;
                        layout = std::move(prepared);
                        if (work.codeLayouts)
                            work.codeLayouts->Insert(CodeLayoutCache::Kind::Number, digits, work.codeNumberOptions, layout);
                    }
                    const bool rtl = box.rtl;
                    const float x  = rtl ? box.x + box.width + 4.0f : box.x - box.codeGutter + 4.0f;
                    work.state->codeNumbers.push_back({std::move(layout), D2D1::Point2F(x, box.y + work.codeNumberY), box.frame});
                }
                const auto end        = std::min(text.size(), work.codeNumberOffset + static_cast<std::size_t>(line.length));
                work.codeNumberNeeded = end > work.codeNumberOffset && (text[end - 1u] == L'\r' || text[end - 1u] == L'\n');
                if (work.codeNumberNeeded)
                    ++work.codeNumberValue;
                work.codeNumberOffset = end;
                work.codeNumberY += line.height;
                ++work.codeNumberLine;
            }
            else if (work.phase == Preparation::Phase::RowPlacement)
                work.PlaceRowOne();
            else if (work.phase == Preparation::Phase::IndexSourceBoxes)
            {
                const auto& boxes = work.state->boxes;
                if (work.lineBox == boxes.size())
                {
                    // UIA Line units remain an ordered raw-source partition,
                    // independently of footer display order. Each native line
                    // is still measured once, never duplicated for backlinks.
                    const auto first = [&](std::size_t index)
                    {
                        const auto& box = *boxes[index];
                        if (box.sourceCaret && box.paragraph.table == MarkdownNoNode)
                            return box.sourceCaret->source.first;
                        return work.SourceFirst(box.paragraph);
                    };
                    std::ranges::sort(work.sourceBoxes, {}, [&](auto index) { return std::pair{first(index), index}; });
                    work.lineBox = 0u;
                    work.phase   = Preparation::Phase::SourceLines;
                    continue;
                }
                work.sourceBoxes.push_back(work.lineBox++);
            }
            else if (work.phase == Preparation::Phase::SourceLines)
            {
                auto& prepared  = *work.state;
                const auto& map = prepared.document->Map();
                if (work.lineBox == prepared.boxes.size())
                {
                    if (prepared.sourceLines.empty())
                        prepared.sourceLines.emplace_back(0u, map.SourceLength());
                    else
                        prepared.sourceLines.back().second = map.SourceLength();
                    if (const auto source = prepared.document->Syntax()->Source();
                        ! source.empty() && (source.back() == L'\n' || source.back() == L'\r') &&
                        prepared.sourceLines.back() != std::pair{map.SourceLength(), map.SourceLength()})
                        prepared.sourceLines.emplace_back(map.SourceLength(), map.SourceLength());
                    work.phase = Preparation::Phase::InlineBounds;
                    continue;
                }
                const auto boxIndex = work.sourceBoxes.empty() ? work.lineBox : work.sourceBoxes[work.lineBox];
                const auto& box     = *prepared.boxes[boxIndex];
                const auto& owner   = prepared.document->Elements()[box.paragraph.element];
                if (box.markerOnly || (owner.role == SemanticRole::Paragraph && owner.source.first == owner.source.last))
                {
                    ++work.lineBox;
                    work.lineOffset = 0u;
                    ++result.blockSteps;
                    continue; // Its body's first line owns the same raw prefix.
                }
                if (box.sourceCaret && box.paragraph.table == MarkdownNoNode)
                {
                    const auto& line = *box.sourceCaret;
                    // Keep hidden closing syntax and EOL with the preceding
                    // mapped line, rather than creating an EOL-only line unit.
                    if (! prepared.sourceLines.empty() && line.source.first > work.sourceLineStart)
                    {
                        prepared.sourceLines.back().second = line.source.first;
                        work.sourceLineStart               = line.source.first;
                    }
                    if (line.source.first == map.SourceLength() && line.source.last == map.SourceLength())
                    {
                        if (prepared.sourceLines.empty())
                            prepared.sourceLines.emplace_back(0u, map.SourceLength());
                        else
                            prepared.sourceLines.back().second = map.SourceLength();
                        // Finalization adds the single empty EOF unit below.
                    }
                    else if (line.source.last > work.sourceLineStart)
                        prepared.sourceLines.emplace_back(work.sourceLineStart, line.source.last);
                    work.sourceLineStart = std::max(work.sourceLineStart, line.source.last);
                    ++work.lineBox;
                    work.lineOffset = 0u;
                    ++result.blockSteps;
                    continue;
                }
                const auto length = box.paragraph.display.last - box.paragraph.display.first;
                std::size_t end{};
                work.nativeFailure = box.layout.TryLineBoundary(work.lineOffset, true, end);
                if (FAILED(work.nativeFailure))
                    continue;
                if (end < length && map.Display()[box.paragraph.display.first + end] == L'\n')
                    ++end;
                const auto snapped = map.SnapDisplayBoundary(box.paragraph.display.first + end, MappingAffinity::Trailing);
                auto sourceEnd     = map.ToSource(snapped, MappingAffinity::Trailing);
                if (snapped >= box.paragraph.display.last && box.paragraph.table == MarkdownNoNode &&
                    (owner.role == SemanticRole::Paragraph || owner.role == SemanticRole::Heading || owner.role == SemanticRole::Code ||
                     owner.role == SemanticRole::Html || owner.role == SemanticRole::Metadata))
                {
                    // The final raw line owns its hidden closing syntax/EOL,
                    // even when the next source leaf is displayed elsewhere.
                    // An atomic value can snap to this end on its first SDK
                    // fragment; absorb the EOL there rather than inventing an
                    // EOL-only source line when that object wraps visually.
                    sourceEnd = std::max(sourceEnd, owner.source.last);
                }
                // Atomic objects can wrap over several SDK lines. One source
                // line unit owns the whole object; later overlapping fragments
                // must not create reversed or duplicate raw ACP intervals.
                if (sourceEnd > work.sourceLineStart)
                {
                    prepared.sourceLines.emplace_back(work.sourceLineStart, sourceEnd);
                    work.sourceLineStart = sourceEnd;
                }
                if (end >= length || end <= work.lineOffset)
                {
                    ++work.lineBox;
                    work.lineOffset = 0u;
                }
                else
                    work.lineOffset = end;
            }
            else if (work.phase == Preparation::Phase::InlineBounds)
            {
                const auto elements = work.state->document->Elements();
                if (work.boundsIndex == elements.size())
                {
                    work.phase = Preparation::Phase::ParentBounds;
                    continue;
                }
                const auto index    = work.boundsIndex++;
                const auto& element = elements[index];
                if (element.role == SemanticRole::Link || element.role == SemanticRole::Image || element.role == SemanticRole::Math ||
                    element.role == SemanticRole::Task || element.role == SemanticRole::Disclosure || element.role == SemanticRole::Abbreviation ||
                    element.role == SemanticRole::FootnoteReference || element.role == SemanticRole::FootnoteBacklink)
                {
                    std::vector<D2D1_RECT_F> rectangles;
                    work.nativeFailure = TryRangeFromState(*work.state, element.display.first, element.display.last, rectangles);
                    if (FAILED(work.nativeFailure))
                        continue;
                    for (const auto& rectangle : rectangles)
                        Union(work.state->bounds[index], rectangle);
                }
            }
            else if (work.phase == Preparation::Phase::ParentBounds)
            {
                if (! work.boundsIndex)
                {
                    work.phase = Preparation::Phase::PaintIndex;
                    continue;
                }
                const auto index    = --work.boundsIndex;
                const auto& element = work.state->document->Elements()[index];
                const auto parent   = element.parent;
                if ((element.role == SemanticRole::Quote || element.role == SemanticRole::Callout) && work.state->bounds[index])
                {
                    auto& frame = work.state->bounds[index].value();
                    if (IsCalloutPanel(element))
                    {
                        const auto width = work.state->WidthFor(element.display.first);
                        const auto inset = std::min(calloutStrokeInsetDip, width * .25f);
                        frame.left       = std::clamp(frame.left - calloutHorizontalPaddingDip, inset, width - inset);
                        frame.right      = std::clamp(frame.right + calloutHorizontalPaddingDip, inset, width - inset);
                        frame.top        = std::max(0.f, frame.top - calloutVerticalPaddingDip);
                        frame.bottom     = AddHeight(frame.bottom, calloutVerticalPaddingDip, work.nativeFailure);
                    }
                    else
                    {
                        frame.left -= std::min(6.0f, std::max(0.0f, frame.left));
                        frame.right += std::min(6.0f, std::max(0.0f, work.state->WidthFor(element.display.first) - frame.right));
                    }
                }
                if (parent != MarkdownNoNode && work.state->bounds[index])
                    Union(work.state->bounds[parent], *work.state->bounds[index]);
            }
            else if (work.phase == Preparation::Phase::PaintIndex)
            {
                auto& state = *work.state;
                if (work.paintGroup == 5u)
                {
                    work.phase = Preparation::Phase::Publish;
                    continue;
                }
                PaintIndex* index = work.paintGroup == 0u   ? &state.paintBoxes
                                    : work.paintGroup == 1u ? &state.paintElements
                                    : work.paintGroup == 2u ? &state.paintNumbers
                                    : work.paintGroup == 3u ? &state.paintHeadingRules
                                                            : &state.paintTableRows;
                switch (work.paintPhase)
                {
                    case Preparation::PaintIndexSubphase::CountLeaves:
                    {
                        work.paintCount = work.paintGroup == 0u   ? state.boxes.size()
                                          : work.paintGroup == 1u ? state.bounds.size()
                                          : work.paintGroup == 2u ? state.codeNumbers.size()
                                          : ! state.decorations   ? 0u
                                          : work.paintGroup == 3u ? state.decorations->headingRules.size()
                                                                  : state.decorations->tableRows.size();
                        if (! work.paintCount)
                        {
                            ++work.paintGroup;
                            continue;
                        }
                        index->leaves = 1u;
                        while (index->leaves < work.paintCount)
                            index->leaves *= 2u;
                        index->nodes.reserve(index->leaves * 2u);
                        work.paintCursor = 0u;
                        work.paintPhase  = Preparation::PaintIndexSubphase::AllocateNodes;
                        break;
                    }
                    case Preparation::PaintIndexSubphase::AllocateNodes:
                    {
                        index->nodes.emplace_back();
                        if (index->nodes.size() == index->leaves * 2u)
                        {
                            work.paintCursor = 0u;
                            work.paintPhase  = Preparation::PaintIndexSubphase::PopulateLeaves;
                        }
                        break;
                    }
                    case Preparation::PaintIndexSubphase::PopulateLeaves:
                    {
                        if (work.paintCursor == work.paintCount)
                        {
                            work.paintCursor = index->leaves;
                            work.paintPhase  = Preparation::PaintIndexSubphase::ReduceParents;
                            continue;
                        }
                        const auto i = work.paintCursor++;
                        std::optional<D2D1_RECT_F> rect;
                        if (work.paintGroup == 0u)
                        {
                            const auto& box = *state.boxes[i];
                            rect            = box.frame;
                            const auto ink  = PreparedLayoutAccess::DrawingVerticalBounds(box.layout);
                            rect->top       = std::min(rect->top, box.y + ink.first);
                            rect->bottom    = std::max(rect->bottom, box.y + ink.second);
                        }
                        else if (work.paintGroup == 1u)
                            rect = state.bounds[i];
                        else if (work.paintGroup == 2u)
                            rect = state.codeNumbers[i].clip;
                        else if (work.paintGroup == 3u)
                            rect = state.decorations->headingRules[i];
                        else
                            rect = state.decorations->tableRows[i];
                        if (rect)
                            index->nodes[index->leaves + i] = {rect->top, rect->bottom};
                        break;
                    }
                    case Preparation::PaintIndexSubphase::ReduceParents:
                    {
                        if (work.paintCursor <= 1u)
                        {
                            ++work.paintGroup;
                            work.paintPhase = Preparation::PaintIndexSubphase::CountLeaves;
                            continue;
                        }
                        const auto i    = --work.paintCursor;
                        const auto& a   = index->nodes[i * 2u];
                        const auto& b   = index->nodes[i * 2u + 1u];
                        index->nodes[i] = {std::min(a.top, b.top), std::max(a.bottom, b.bottom)};
                        break;
                    }
                }
            }
            else
            {
                if (! work.state->rejected.empty())
                {
                    _rejectedNativeObjects.swap(work.state->rejected);
                    _next.reset();
                    result.status = LayoutPreparationStatus::Idle;
                    return result;
                }
                work.state->BuildHoverIndex();
                if (const auto hr = work.state->BuildPaperFlow(work.previousState ? work.previousState->paper.get() : nullptr); FAILED(hr))
                {
                    result.status = LayoutPreparationStatus::Failed;
                    result.result = hr;
                    _next.reset();
                    return result;
                }
                work.state->tableSizing = std::move(work.tableSizing); // Carried by the next preparation (W7.5).
                _state                  = std::move(work.state);
                if (_codeLayouts)
                {
                    _codeLayouts->Publish();
                    work.codeLayouts = nullptr;
                }
                _next.reset();
                _valid = true;
                ++_generation;
                result.status = LayoutPreparationStatus::Complete;
                ++result.blockSteps;
                return result;
            }
            ++result.blockSteps;
        }
        if (_next && FAILED(_next->nativeFailure))
        {
            result.status = LayoutPreparationStatus::Failed;
            result.result = _next->nativeFailure;
            _next.reset();
        }
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
    return result;
}
std::span<const NativeObjectRejection> PreparedSemanticGeometry::RejectedNativeObjects() const noexcept
{
    return _rejectedNativeObjects;
}
void PreparedSemanticGeometry::Cancel() noexcept
{
    _next.reset();
}
void PreparedSemanticGeometry::Invalidate() noexcept
{
    Cancel();
    _valid = false;
}
void PreparedSemanticGeometry::Clear() noexcept
{
    Cancel();
    _state.reset();
    _codeLayouts.reset();
    _valid = false;
}
bool PreparedSemanticGeometry::Ready() const noexcept
{
    return _valid && static_cast<bool>(_state);
}
bool PreparedSemanticGeometry::Pending() const noexcept
{
    return static_cast<bool>(_next);
}
std::uint64_t PreparedSemanticGeometry::Generation() const noexcept
{
    return _generation;
}
std::uint64_t PreparedSemanticGeometry::Revision() const noexcept
{
    return _state ? _state->document->Syntax()->Revision() : 0u;
}
float PreparedSemanticGeometry::Height() const noexcept
{
    return ! _state ? 0.f : _state->paper ? _state->paper->Height() : _state->height;
}
float PreparedSemanticGeometry::Width() const noexcept
{
    return ! _state ? 0.f : _state->paper ? _state->paper->Width() : _state->width;
}
bool PreparedSemanticGeometry::Paged() const noexcept
{
    return Ready() && static_cast<bool>(_state->paper);
}
std::optional<PreparedPaperPages> PreparedSemanticGeometry::PaperPages() const noexcept
{
    if (! Paged())
        return std::nullopt;
    const auto& paper = *_state->paper;
    return PreparedPaperPages{paper.PageCount(), paper.Width(), paper.PageHeight(), paper.Stride()};
}
void PreparedSemanticGeometry::DrawPageOutlines(ID2D1RenderTarget& target, ID2D1Brush* border, D2D1_POINT_2F origin, float top, float bottom) const noexcept
{
    if (! border || ! Paged() || ! std::isfinite(top) || ! std::isfinite(bottom) || top > bottom)
        return;
    const auto& paper = *_state->paper;
    const auto last   = paper.PageAt(bottom);
    for (auto page = paper.PageAt(top); page <= last; ++page)
    {
        const auto start = paper.PageTop(page) + origin.y;
        target.DrawRectangle({origin.x, start, origin.x + paper.Width(), start + paper.PageHeight()}, border);
    }
}
bool PreparedSemanticGeometry::HasMarkedText() const noexcept
{
    return _state && _state->markedText;
}
std::size_t PreparedSemanticGeometry::BoxCount() const noexcept
{
    return _state ? _state->boxes.size() : 0u;
}
std::size_t PreparedSemanticGeometry::ReusedBoxCount() const noexcept
{
    return _state ? _state->reusedBoxes : 0u;
}
bool PreparedSemanticGeometry::HasNativeObjects() const noexcept
{
    return _state && (_state->native || _state->images);
}
const PreparedSemanticGeometry::State& PreparedSemanticGeometry::Current() const
{
    if (! Ready())
        Failure::FailContract(E_UNEXPECTED);
    return *_state;
}
const SemanticDocument& PreparedSemanticGeometry::Document() const
{
    return *Current().document;
}
void HoverSpanIndex::Build(std::span<const HoverSpan> spans, HoverSpanPick pick)
{
    constexpr auto none = std::numeric_limits<std::size_t>::max();
    std::vector<HoverSpan> sorted(0u);
    std::vector<std::size_t> boundaries(0u);
    sorted.reserve(spans.size());
    boundaries.reserve(spans.size() * 2u);
    for (const auto& span : spans)
        if (span.first < span.last)
        {
            sorted.push_back(span);
            boundaries.push_back(span.first);
            boundaries.push_back(span.last);
        }
    std::ranges::sort(sorted, {}, &HoverSpan::first);
    std::ranges::sort(boundaries);
    boundaries.erase(std::unique(boundaries.begin(), boundaries.end()), boundaries.end());
    // Heap order: the front is the span a hover resolves to among those that have started.
    const auto worse = [pick](const HoverSpan& left, const HoverSpan& right) noexcept
    {
        if (pick == HoverSpanPick::First)
            return left.element > right.element;
        const auto leftLength = left.last - left.first, rightLength = right.last - right.first;
        return leftLength != rightLength ? leftLength > rightLength : left.element < right.element;
    };
    std::vector<HoverSpan> active(0u);
    std::vector<std::size_t> starts(0u), elements(0u);
    active.reserve(sorted.size());
    std::size_t next = 0u;
    for (const auto boundary : boundaries)
    {
        while (next < sorted.size() && sorted[next].first <= boundary)
        {
            active.push_back(sorted[next++]);
            std::ranges::push_heap(active, worse);
        }
        // Boundaries only increase, so a span that ended before this segment never contains a later one.
        while (! active.empty() && active.front().last <= boundary)
        {
            std::ranges::pop_heap(active, worse);
            active.pop_back();
        }
        const auto element = active.empty() ? none : active.front().element;
        if (elements.empty() ? element != none : element != elements.back())
        {
            starts.push_back(boundary);
            elements.push_back(element);
        }
    }
    _starts.swap(starts);
    _elements.swap(elements);
}
std::optional<std::size_t> HoverSpanIndex::At(std::size_t display) const noexcept
{
    const auto found = std::ranges::upper_bound(_starts, display);
    if (found == _starts.begin())
        return std::nullopt;
    const auto element = _elements[static_cast<std::size_t>(found - _starts.begin()) - 1u];
    return element == std::numeric_limits<std::size_t>::max() ? std::nullopt : std::optional<std::size_t>(element);
}
std::optional<std::size_t> PreparedSemanticGeometry::HoverTitleElement(std::size_t displayOffset) const
{
    return Current().hoverTitles.At(displayOffset);
}
std::optional<std::size_t> PreparedSemanticGeometry::HoverLinkElement(std::size_t displayOffset) const
{
    return Current().hoverLinks.At(displayOffset);
}
HRESULT PreparedSemanticGeometry::TryCaret(std::size_t offset, CaretGeometry& output) const
{
    const Failure::Scope failureScope;
    if (! Ready())
        return E_UNEXPECTED;
    const auto& state = *_state;
    if (offset > state.document->Map().DisplayLength() || state.boxes.empty())
        return E_INVALIDARG;
    const auto& box = state.BoxAt(offset);
    CaretGeometry result{};
    const HRESULT hr = box.TryCaret(std::clamp(offset, box.paragraph.display.first, box.paragraph.display.last) - box.paragraph.display.first, result);
    if (FAILED(hr))
        return hr;
    result.x += box.x;
    result.y += box.y;
    output = state.paper ? state.paper->Place(result) : result;
    return S_OK;
}
CaretGeometry PreparedSemanticGeometry::Caret(std::size_t offset) const
{
    CaretGeometry result{};
    const HRESULT hr = TryCaret(offset, result);
    if (FAILED(hr))
        Failure::FailContract(hr);
    return result;
}
HRESULT PreparedSemanticGeometry::TryHitTest(float x, float y, Hit& output) const
{
    const Failure::Scope failureScope;
    if (! Ready())
        return E_UNEXPECTED;
    if (! std::isfinite(x) || ! std::isfinite(y) || _state->boxes.empty())
        return E_INVALIDARG;
    const auto& state = *_state;
    if (state.paper)
    {
        const auto flow = state.paper->Hit(x, y);
        x               = flow.x;
        y               = flow.y;
    }
    const auto& chosen = *state.boxes[state.NearestBox(x, y)];
    Hit hit{};
    const HRESULT hr = chosen.layout.TryHitTest(x - chosen.x, y - chosen.y, hit);
    if (FAILED(hr))
        return hr;
    hit.position += chosen.paragraph.display.first;
    hit.position = state.document->Map().SnapDisplayBoundary(hit.position, hit.trailing ? MappingAffinity::Trailing : MappingAffinity::Leading);
    output       = hit;
    return S_OK;
}
Hit PreparedSemanticGeometry::HitTest(float x, float y) const
{
    Hit result{};
    const HRESULT hr = TryHitTest(x, y, result);
    if (FAILED(hr))
        Failure::FailContract(hr);
    return result;
}
HRESULT PreparedSemanticGeometry::TrySourceCaret(std::size_t source, std::size_t site, CaretGeometry& output, CaretAffinity affinity) const
{
    const auto hr = TryFlowCaret(source, site, output, affinity);
    if (SUCCEEDED(hr) && _state->paper)
        output = _state->paper->Place(output);
    return hr;
}
CaretGeometry PreparedSemanticGeometry::FlowCaret(std::size_t source, std::size_t site, CaretAffinity affinity) const
{
    CaretGeometry result{};
    const auto hr = TryFlowCaret(source, site, result, affinity);
    if (FAILED(hr))
        Failure::FailContract(hr);
    return result;
}
HRESULT PreparedSemanticGeometry::TryFlowCaret(std::size_t source, std::size_t site, CaretGeometry& output, CaretAffinity affinity) const
{
    const Failure::Scope failureScope;
    if (! Ready())
        return E_UNEXPECTED;
    const auto& state = *_state;
    if (! IsEditBoundary(state.document->Syntax()->Source(), source) || state.boxes.empty())
        return E_INVALIDARG;
    const auto& box    = *state.boxes[state.SourceBox(source, site)];
    const auto display = box.sourceCaret ? (box.caretOnly ? box.paragraph.display.first
                                            : state.document->Syntax()->Nodes()[box.paragraph.syntaxNode].block.kind == MarkdownBlockKind::ListItem
                                                ? box.paragraph.display.last
                                                : box.paragraph.display.first)
                                         : state.document->Map().ToDisplay(source);
    CaretGeometry result{};
    const HRESULT hr =
        box.TryCaret(std::clamp(display, box.paragraph.display.first, box.paragraph.display.last) - box.paragraph.display.first, result, affinity);
    if (FAILED(hr))
        return hr;
    result.x += box.x;
    result.y += box.y;
    output = result;
    return S_OK;
}
CaretGeometry PreparedSemanticGeometry::SourceCaret(std::size_t source, std::size_t site, CaretAffinity affinity) const
{
    CaretGeometry result{};
    const HRESULT hr = TrySourceCaret(source, site, result, affinity);
    if (FAILED(hr))
        Failure::FailContract(hr);
    return result;
}
HRESULT PreparedSemanticGeometry::TryHitTestSource(float x, float y, SourceCaretHit& output) const
{
    const Failure::Scope failureScope;
    if (! Ready())
        return E_UNEXPECTED;
    if (! std::isfinite(x) || ! std::isfinite(y) || _state->boxes.empty())
        return E_INVALIDARG;
    const auto& state = *_state;
    if (state.paper)
    {
        const auto flow = state.paper->Hit(x, y);
        x               = flow.x;
        y               = flow.y;
    }
    return state.TryHitSourceBox(state.NearestBox(x, y), x, y, output);
}
SourceCaretHit PreparedSemanticGeometry::HitTestSource(float x, float y) const
{
    SourceCaretHit result{};
    const HRESULT hr = TryHitTestSource(x, y, result);
    if (FAILED(hr))
        Failure::FailContract(hr);
    return result;
}
HRESULT PreparedSemanticGeometry::TryAdjacentSourceLine(
    std::size_t source, std::size_t site, float x, bool down, SourceCaretHit& output, CaretAffinity affinity) const
{
    const Failure::Scope failureScope;
    if (! Ready())
        return E_UNEXPECTED;
    const auto& state = *_state;
    if (! IsEditBoundary(state.document->Syntax()->Source(), source) || state.boxes.empty())
        return E_INVALIDARG;
    if (! std::isfinite(x))
        return E_INVALIDARG;
    const auto index = state.SourceBox(source, site);
    CaretGeometry caret{};
    HRESULT hr = TryFlowCaret(source, index, caret, affinity);
    if (FAILED(hr))
        return hr;
    SourceCaretHit result{source, index, affinity};
    float best = std::numeric_limits<float>::max(), bestX = best;
    // Boxes are bounded and placed in visual flow order; tables can share a
    // row. Scan toward the requested direction so ordinary nearest lines win
    // before more distant SDK hits. Span reads and scalar queries allocate no
    // storage; atomic objects retain their existing source hit/caret policy.
    for (std::size_t offset = 0u; offset < state.boxes.size(); ++offset)
    {
        const auto boxIndex = down ? offset : state.boxes.size() - 1u - offset;
        const auto& box     = *state.boxes[boxIndex];
        if (box.markerOnly)
            continue;
        const auto lines = PreparedLayoutAccess::LineMetrics(box.layout);
        float lineY      = box.y;
        for (const auto& line : lines)
        {
            const auto bottom    = lineY + line.height;
            const auto potential = down ? std::max(0.0f, lineY - caret.y) : std::max(0.0f, caret.y - bottom);
            if (potential <= best + .01f && (down ? bottom > caret.y + .01f : lineY < caret.y - .01f))
            {
                SourceCaretHit hit{};
                hr = state.TryHitSourceBox(boxIndex, x, lineY + line.height * .5f, hit);
                if (FAILED(hr))
                    return hr;
                CaretGeometry candidate{};
                hr = TryFlowCaret(hit.position, hit.site, candidate, hit.affinity);
                if (FAILED(hr))
                    return hr;
                const auto distance = down ? candidate.y - caret.y : caret.y - candidate.y;
                const auto dx       = std::abs(candidate.x - x);
                if (distance > .01f && (distance < best - .01f || (std::abs(distance - best) <= .01f && dx < bestX)))
                {
                    best   = distance;
                    bestX  = dx;
                    result = hit;
                }
            }
            lineY = bottom;
        }
    }
    output = result;
    return S_OK;
}
SourceCaretHit PreparedSemanticGeometry::AdjacentSourceLine(std::size_t source, std::size_t site, float x, bool down, CaretAffinity affinity) const
{
    SourceCaretHit result{};
    const HRESULT hr = TryAdjacentSourceLine(source, site, x, down, result, affinity);
    if (FAILED(hr))
        Failure::FailContract(hr);
    return result;
}
HRESULT PreparedSemanticGeometry::TryStepSource(std::size_t source, std::size_t site, bool forwards, SourceCaretHit& output) const
{
    const Failure::Scope failureScope;
    if (! Ready())
        return E_UNEXPECTED;
    const auto& state = *_state;
    if (! IsEditBoundary(state.document->Syntax()->Source(), source) || state.boxes.empty())
        return E_INVALIDARG;
    const auto index = state.SourceBox(source, site);
    const auto& box  = *state.boxes[index];
    const auto& map  = state.document->Map();
    auto display     = std::clamp(map.ToDisplay(source), box.paragraph.display.first, box.paragraph.display.last);
    if (! box.sourceCaret && ! forwards)
    {
        const auto spans = map.Spans();
        const auto token = std::upper_bound(spans.begin(), spans.end(), display, [](auto offset, const auto& span) { return offset < span.display.last; });
        // A legal raw ACP can be inside an atomic token whose leading projection
        // is already its first display stop. Left still reaches its leading raw
        // source boundary instead of stalling at that projected display stop.
        if (token != spans.end() && (token->kind == DisplaySpanKind::Transformed || token->kind == DisplaySpanKind::Object) && token->source.first < source &&
            source < token->source.last)
        {
            output = {token->source.first, index};
            return S_OK;
        }
    }
    if (! box.sourceCaret)
        while (forwards ? display < box.paragraph.display.last : display > box.paragraph.display.first)
        {
            const auto local = display - box.paragraph.display.first;
            std::size_t next{};
            const HRESULT hr = forwards ? box.layout.TryNextCluster(local, next) : box.layout.TryPreviousCluster(local, next);
            if (FAILED(hr))
                return hr;
            next += box.paragraph.display.first;
            if (next == display)
                break;
            display           = map.SnapDisplayBoundary(next, forwards ? MappingAffinity::Trailing : MappingAffinity::Leading);
            const auto result = map.ToSource(display, forwards ? MappingAffinity::Trailing : MappingAffinity::Leading);
            // Generated marker anchors can lie ahead of a raw caret inside
            // opening syntax. Left must not follow them forward, nor Right
            // backward. Those anchors are not owned logical source stops.
            if (forwards ? result > source : result < source)
            {
                output = {result, index};
                return S_OK;
            }
        }
    auto neighbor            = index;
    const auto footnoteOwner = [&](const SemanticBox& candidate) noexcept
    {
        const auto& nodes = state.document->Syntax()->Nodes();
        for (auto node = candidate.paragraph.syntaxNode; node < nodes.size(); node = nodes[node].parent)
            if (nodes[node].block.kind == MarkdownBlockKind::FootnoteDefinition)
                return node;
        return MarkdownNoNode;
    };
    const auto currentFootnote = footnoteOwner(box);
    while (forwards ? neighbor + 1u < state.boxes.size() : neighbor > 0u)
    {
        neighbor           = forwards ? neighbor + 1u : neighbor - 1u;
        const auto& target = *state.boxes[neighbor];
        if (target.markerOnly)
            continue;
        const auto targetFootnote = footnoteOwner(target);
        const bool reordered      = currentFootnote != targetFootnote && (currentFootnote != MarkdownNoNode || targetFootnote != MarkdownNoNode);
        if (target.sourceCaret)
        {
            const auto insertion = target.sourceCaret->insertion;
            // Equal ACPs are meaningful only for explicit visual source sites,
            // such as padded cells. Generated marker anchors must not reverse
            // direction or add an invisible extra arrow stop between layouts.
            if (reordered || (forwards ? insertion >= source : insertion <= source))
            {
                output = {insertion, neighbor};
                return S_OK;
            }
            continue;
        }
        auto position = forwards ? target.paragraph.display.first : target.paragraph.display.last;
        auto raw      = map.ToSource(position, forwards ? MappingAffinity::Leading : MappingAffinity::Trailing);
        if (reordered ? raw != source && state.Belongs(target, raw) : (forwards ? raw > source : raw < source))
        {
            output = {raw, neighbor};
            return S_OK;
        }
        while (forwards ? position < target.paragraph.display.last : position > target.paragraph.display.first)
        {
            const auto local = position - target.paragraph.display.first;
            std::size_t next{};
            const HRESULT hr = forwards ? target.layout.TryNextCluster(local, next) : target.layout.TryPreviousCluster(local, next);
            if (FAILED(hr))
                return hr;
            next += target.paragraph.display.first;
            if (next == position)
                break;
            position = map.SnapDisplayBoundary(next, forwards ? MappingAffinity::Trailing : MappingAffinity::Leading);
            raw      = map.ToSource(position, forwards ? MappingAffinity::Trailing : MappingAffinity::Leading);
            if (reordered ? raw != source && state.Belongs(target, raw) : (forwards ? raw > source : raw < source))
            {
                output = {raw, neighbor};
                return S_OK;
            }
        }
    }
    output = {source, index};
    return S_OK;
}
SourceCaretHit PreparedSemanticGeometry::StepSource(std::size_t source, std::size_t site, bool forwards) const
{
    SourceCaretHit result{};
    const HRESULT hr = TryStepSource(source, site, forwards, result);
    if (FAILED(hr))
        Failure::FailContract(hr);
    return result;
}
HRESULT PreparedSemanticGeometry::TrySourceLineBoundary(std::size_t source, std::size_t site, bool end, SourceCaretHit& output, CaretAffinity affinity) const
{
    const Failure::Scope failureScope;
    if (! Ready())
        return E_UNEXPECTED;
    const auto& state = *_state;
    if (! IsEditBoundary(state.document->Syntax()->Source(), source) || state.boxes.empty())
        return E_INVALIDARG;
    const auto index = state.SourceBox(source, site);
    const auto& box  = *state.boxes[index];
    if (box.sourceCaret)
    {
        output = {box.sourceCaret->insertion, index};
        return S_OK;
    }
    const auto& map = state.document->Map();
    auto local      = std::clamp(map.ToDisplay(source), box.paragraph.display.first, box.paragraph.display.last) - box.paragraph.display.first;
    if (affinity == CaretAffinity::Upstream && local > 0u)
    {
        std::size_t previous{};
        RETURN_IF_FAILED(box.layout.TryPreviousCluster(local, previous));
        local = previous;
    }
    std::size_t localBoundary{};
    const HRESULT hr = box.layout.TryLineBoundary(local, end, localBoundary);
    if (FAILED(hr))
        return hr;
    const auto boundary = map.SnapDisplayBoundary(box.paragraph.display.first + localBoundary, end ? MappingAffinity::Trailing : MappingAffinity::Leading);
    output              = {
        map.ToSource(boundary, end ? MappingAffinity::Trailing : MappingAffinity::Leading), index, end ? CaretAffinity::Upstream : CaretAffinity::Downstream};
    return S_OK;
}
SourceCaretHit PreparedSemanticGeometry::SourceLineBoundary(std::size_t source, std::size_t site, bool end, CaretAffinity affinity) const
{
    SourceCaretHit result{};
    const HRESULT hr = TrySourceLineBoundary(source, site, end, result, affinity);
    if (FAILED(hr))
        Failure::FailContract(hr);
    return result;
}
SourceCaretHit PreparedSemanticGeometry::SourceParagraphBoundary(std::size_t source, std::size_t site, bool down, bool extend) const
{
    const auto& state   = Current();
    const auto& map     = state.document->Map();
    const auto index    = state.SourceBox(source, site);
    const auto boundary = [&](std::size_t boxIndex, bool end)
    {
        const auto& box = *state.boxes[boxIndex];
        if (box.sourceCaret)
            return SourceCaretHit{box.sourceCaret->insertion, boxIndex};
        return SourceCaretHit{
            map.ToSource(end ? box.paragraph.display.last : box.paragraph.display.first, end ? MappingAffinity::Trailing : MappingAffinity::Leading),
            boxIndex,
            end ? CaretAffinity::Upstream : CaretAffinity::Downstream};
    };
    const auto current = boundary(index, down && extend);
    if ((! down && source > current.position) || (down && extend && source < current.position))
        return current;

    // Follow visible paragraphs in document order. Separator geometry and list
    // marker boxes are skipped, while an empty editable table cell is a stop.
    for (auto next = index; down ? next + 1u < state.boxes.size() : next > 0u;)
    {
        next            = down ? next + 1u : next - 1u;
        const auto& box = *state.boxes[next];
        if (box.markerOnly || (box.caretOnly && box.paragraph.table == MarkdownNoNode))
            continue;
        return boundary(next, down && extend);
    }
    return down ? boundary(index, true) : current;
}
bool PreparedSemanticGeometry::IsEmptySourceSite(std::size_t source, std::size_t site) const
{
    const auto& state = Current();
    return state.boxes[state.SourceBox(source, site)]->sourceCaret.has_value();
}
bool PreparedSemanticGeometry::IsCellSourceSite(std::size_t source, std::size_t site) const
{
    const auto& state = Current();
    const auto& box   = *state.boxes[state.SourceBox(source, site)];
    return box.sourceCaret && box.paragraph.table != MarkdownNoNode;
}
std::size_t PreparedSemanticGeometry::SourceSyntaxNode(std::size_t source, std::size_t site) const
{
    const auto& state = Current();
    return state.boxes[state.SourceBox(source, site)]->paragraph.syntaxNode;
}
std::size_t PreparedSemanticGeometry::SourceSiteForSyntaxNode(std::size_t node) const
{
    const auto& state = Current();
    for (std::size_t i = 0u; i < state.boxes.size(); ++i)
        if (! state.boxes[i]->markerOnly && state.boxes[i]->paragraph.syntaxNode == node)
            return i;
    return MarkdownNoNode;
}
std::optional<SemanticParagraph> PreparedSemanticGeometry::TableCellAtSite(std::size_t site) const
{
    const auto& state = Current();
    if (site >= state.boxes.size())
        return std::nullopt;
    const auto& box = *state.boxes[site];
    if (box.markerOnly || box.paragraph.table == MarkdownNoNode || state.document->Elements()[box.paragraph.element].role != SemanticRole::Cell)
        return std::nullopt;
    return box.paragraph;
}
std::size_t PreparedSemanticGeometry::SiteForSource(std::size_t source, std::size_t previousSite) const
{
    return Current().SourceBox(source, previousSite);
}
HRESULT PreparedSemanticGeometry::TryVisibleSourceRange(float top, float bottom, std::pair<std::size_t, std::size_t>& output) const
{
    if (Paged() && std::isfinite(top) && std::isfinite(bottom) && top <= bottom)
        return _state->paper->VisibleRange(
            top, bottom, [&](float first, float last, auto& range) { return VisibleSourceRangeOf(first, last, range, false); }, output);
    return VisibleSourceRangeOf(top, bottom, output, false);
}
HRESULT PreparedSemanticGeometry::TryVisibleSourceRangeByFullScan(float top, float bottom, std::pair<std::size_t, std::size_t>& output) const
{
    return VisibleSourceRangeOf(top, bottom, output, true);
}
// The boxes whose frame meets the window are found through the paint index (W7.6), whose leaves are each box's frame and
// ink, so a superset of them, visited in box order; the frame test below is the same test the full scan applies to every
// box. Whether a box's own lines meet the window is decided by its layout.
HRESULT PreparedSemanticGeometry::VisibleSourceRangeOf(float top, float bottom, std::pair<std::size_t, std::size_t>& output, bool fullScan) const
{
    const Failure::Scope failureScope;
    if (! Ready())
        return E_UNEXPECTED;
    const auto& state = *_state;
    if (! std::isfinite(top) || ! std::isfinite(bottom) || top > bottom)
        return E_INVALIDARG;
    const auto& map   = state.document->Map();
    std::size_t first = map.SourceLength(), last = 0u;
    HRESULT failure  = S_OK;
    const auto visit = [&](std::size_t index)
    {
        const auto& box = state.boxes[index];
        if (FAILED(failure) || ! (box->frame.bottom > top && box->frame.top < bottom))
            return;
        if (box->sourceCaret)
        {
            if (box->y >= bottom || box->y + box->height <= top)
                return; // Empty source sites still require an intersecting caret line.
            first = std::min(first, box->sourceCaret->source.first);
            last  = std::max(last, box->sourceCaret->source.last);
        }
        else
        {
            std::pair<std::size_t, std::size_t> range{};
            const HRESULT hr = box->layout.TryVisibleRange(top - box->y, bottom - box->y, range);
            if (FAILED(hr))
            {
                failure = hr;
                return;
            }
            if (range.first == range.second && (range.first != box->layout.Content().text.size() || box->y >= bottom || box->y + box->height <= top))
                return; // A padded frame may intersect even though none of its text lines do.
            first = std::min(first, map.ToSource(box->paragraph.display.first + range.first));
            last  = std::max(last, map.ToSource(box->paragraph.display.first + range.second, MappingAffinity::Trailing));
        }
    };
    if (fullScan)
        for (std::size_t index = 0u; index < state.boxes.size(); ++index)
            visit(index);
    else
        state.paintBoxes.ForEach(top, bottom, visit);
    if (FAILED(failure))
        return failure;
    output = first <= last ? std::pair{first, last} : std::pair{std::size_t{0u}, std::size_t{0u}};
    return S_OK;
}
std::pair<std::size_t, std::size_t> PreparedSemanticGeometry::VisibleSourceRange(float top, float bottom) const
{
    std::pair<std::size_t, std::size_t> result{};
    const HRESULT hr = TryVisibleSourceRange(top, bottom, result);
    if (FAILED(hr))
        Failure::FailContract(hr);
    return result;
}
HRESULT PreparedSemanticGeometry::TryRangeFromState(const State& state, std::size_t first, std::size_t last, std::vector<D2D1_RECT_F>& output)
{
    const Failure::Scope failureScope;
    if (first > last || last > state.document->Map().DisplayLength())
        return E_INVALIDARG;
    std::vector<D2D1_RECT_F> result(0u);
    const auto initial = std::lower_bound(
        state.glyphBoxes.begin(), state.glyphBoxes.end(), first, [&](auto index, auto offset) { return state.boxes[index]->paragraph.display.last <= offset; });
    if (first != last)
        for (auto entry = initial; entry != state.glyphBoxes.end() && state.boxes[*entry]->paragraph.display.first < last; ++entry)
        {
            const auto& box  = *state.boxes[*entry];
            const auto begin = std::max(first, box.paragraph.display.first), end = std::min(last, box.paragraph.display.last);
            if (begin >= end)
                continue;
            const auto append = [&](D2D1_RECT_F rectangle)
            {
                rectangle.left += box.x;
                rectangle.right += box.x;
                rectangle.top += box.y;
                rectangle.bottom += box.y;
                if (box.paragraph.table != MarkdownNoNode)
                {
                    rectangle.left   = std::max(rectangle.left, box.frame.left);
                    rectangle.right  = std::min(rectangle.right, box.frame.right);
                    rectangle.top    = std::max(rectangle.top, box.frame.top);
                    rectangle.bottom = std::min(rectangle.bottom, box.frame.bottom);
                }
                if (rectangle.right > rectangle.left && rectangle.bottom > rectangle.top)
                    result.push_back(rectangle);
            };
            const NativeImagePlacement* atomic{};
            if (box.images)
                for (const auto& image : box.images->placements)
                    if (image.owner == &box && begin >= image.display.first && end <= image.display.last)
                    {
                        atomic = &image;
                        break;
                    }
            if (atomic)
                append(atomic->bounds);
            else
            {
                std::vector<D2D1_RECT_F> rectangles;
                const HRESULT hr = box.layout.TryRange(begin - box.paragraph.display.first, end - box.paragraph.display.first, rectangles);
                if (FAILED(hr))
                    return hr;
                for (const auto rectangle : rectangles)
                    append(rectangle);
            }
        }
    output.swap(result);
    return S_OK;
}
HRESULT PreparedSemanticGeometry::TryRange(std::size_t first, std::size_t last, std::vector<D2D1_RECT_F>& output) const
{
    const Failure::Scope failureScope;
    if (! Ready())
        return E_UNEXPECTED;
    const auto hr = TryRangeFromState(*_state, first, last, output);
    if (SUCCEEDED(hr) && _state->paper)
        _state->paper->Place(output);
    return hr;
}
std::vector<D2D1_RECT_F> PreparedSemanticGeometry::Range(std::size_t first, std::size_t last) const
{
    std::vector<D2D1_RECT_F> output;
    const HRESULT hr = TryRange(first, last, output);
    if (FAILED(hr))
        Failure::FailContract(hr);
    return output;
}
HRESULT PreparedSemanticGeometry::TrySourceRange(MarkdownRange source, std::vector<D2D1_RECT_F>& output) const
{
    const Failure::Scope failureScope;
    if (! Ready())
        return E_UNEXPECTED;
    const auto& state = *_state;
    const auto& text  = state.document->Syntax()->Source();
    if (source.first > source.last || ! IsEditBoundary(text, source.first) || ! IsEditBoundary(text, source.last))
        return E_INVALIDARG;
    std::vector<D2D1_RECT_F> result(0u);
    for (const auto fragment : state.document->Map().DisplayRanges(source))
    {
        std::vector<D2D1_RECT_F> rectangles;
        const HRESULT hr = TryRangeFromState(state, fragment.first, fragment.last, rectangles);
        if (FAILED(hr))
            return hr;
        for (const auto& rectangle : rectangles)
            result.push_back(rectangle);
    }
    if (state.paper)
        state.paper->Place(result);
    output.swap(result);
    return S_OK;
}
std::vector<D2D1_RECT_F> PreparedSemanticGeometry::SourceRange(MarkdownRange source) const
{
    std::vector<D2D1_RECT_F> result;
    const HRESULT hr = TrySourceRange(source, result);
    if (FAILED(hr))
        Failure::FailContract(hr);
    return result;
}
std::span<const std::pair<std::size_t, std::size_t>> PreparedSemanticGeometry::SourceLines() const
{
    return Current().sourceLines;
}
HRESULT PreparedSemanticGeometry::TryElementBounds(std::size_t element, std::optional<D2D1_RECT_F>& output) const
{
    const Failure::Scope failureScope;
    if (! Ready())
        return E_UNEXPECTED;
    if (element >= _state->bounds.size())
        return E_INVALIDARG;
    output = _state->bounds[element];
    if (output && _state->paper)
        output = _state->paper->Extent(*output);
    return S_OK;
}
HRESULT PreparedSemanticGeometry::RecordDiagram(
    ID2D1DeviceContext& owner, std::size_t element, const DiagramColors& colors, bool preserveAuthorColors, DiagramDrawing& drawing) const
{
    const auto valid = [](const D2D1_COLOR_F& color) noexcept
    { return std::ranges::all_of(std::array{color.r, color.g, color.b, color.a}, [](float channel) noexcept { return channel >= 0.0f && channel <= 1.0f; }); };
    if (! Ready() || ! _state->native || ! valid(colors.text) || ! valid(colors.stroke) || ! valid(colors.fill))
        return E_INVALIDARG;
    const auto* placement = _state->native->Find(element);
    const auto* source    = SemanticExtensionAccess::Diagram(*_state->document, element);
    if (! placement || ! placement->paint || ! source || ! source->graph)
        return E_INVALIDARG;
    return RecordPreparedDiagram(*placement, owner, colors, preserveAuthorColors, source->graph, drawing);
}
std::optional<D2D1_RECT_F> PreparedSemanticGeometry::ElementBounds(std::size_t element) const
{
    std::optional<D2D1_RECT_F> result;
    const HRESULT hr = TryElementBounds(element, result);
    if (FAILED(hr))
        Failure::FailContract(hr);
    return result;
}
HRESULT PreparedSemanticGeometry::TryPreviousCluster(std::size_t offset, std::size_t& output) const
{
    const Failure::Scope failureScope;
    if (! Ready())
        return E_UNEXPECTED;
    const auto& state = *_state;
    if (offset > state.document->Map().DisplayLength() || state.boxes.empty())
        return E_INVALIDARG;
    const auto& box      = state.BoxAt(offset);
    const auto local     = std::clamp(offset, box.paragraph.display.first, box.paragraph.display.last) - box.paragraph.display.first;
    std::size_t previous = offset ? offset - 1u : 0u;
    if (local)
    {
        const HRESULT hr = box.layout.TryPreviousCluster(local, previous);
        if (FAILED(hr))
            return hr;
        previous += box.paragraph.display.first;
    }
    output = state.document->Map().SnapDisplayBoundary(previous, MappingAffinity::Leading);
    return S_OK;
}
std::size_t PreparedSemanticGeometry::CodeBlockAt(float x, float y) const noexcept
{
    if (! Ready() || ! std::isfinite(x) || ! std::isfinite(y) || _state->document->Syntax()->SourceRegion())
        return MarkdownNoNode;
    const auto& state = *_state;
    auto hit          = MarkdownNoNode;
    state.paintElements.ForEach(y,
                                y,
                                [&](std::size_t index)
    {
        const auto& bounds = state.bounds[index];
        if (bounds && x >= bounds->left && x < bounds->right && y >= bounds->top && y < bounds->bottom && IsCodeBlock(*state.document, index))
            hit = index;
    });
    return hit;
}
void PreparedSemanticGeometry::DrawCodeCopyActions(ID2D1RenderTarget* target,
                                                   ID2D1Brush* ink,
                                                   ID2D1Brush* border,
                                                   ID2D1Brush* fill,
                                                   D2D1_POINT_2F origin,
                                                   float top,
                                                   float bottom,
                                                   bool hoverOnly,
                                                   std::size_t hovered,
                                                   std::size_t copied,
                                                   float progress) const noexcept
{
    if (! Ready() || ! ink || ! border || ! fill)
        return;
    const auto& state = *_state;
    if (! state.options.codeCopyAction || state.options.markdownPresentation != MarkdownPresentationStyle::Subtle || state.document->Syntax()->SourceRegion())
        return;
    const auto draw = [&](std::size_t index)
    {
        if (! IsCodeBlock(*state.document, index) || ! state.bounds[index])
            return;
        const auto button = CodeCopyBounds(*state.bounds[index], state.options.readingDirection == DWRITE_READING_DIRECTION_RIGHT_TO_LEFT);
        if (! button || button->bottom <= top || button->top >= bottom)
            return;
        const auto rect    = D2D1::RectF(button->left + origin.x, button->top + origin.y, button->right + origin.x, button->bottom + origin.y);
        const auto rounded = D2D1::RoundedRect(rect, 4.f, 4.f);
        target->FillRoundedRectangle(rounded, fill);
        target->DrawRoundedRectangle(rounded, border);
        const auto point = [&](float x, float y) { return D2D1::Point2F(rect.left + x, rect.top + y); };
        if (index == copied)
        {
            DxUi::Detail::NoteMotionOffsetPaint(progress < 1.f);
            constexpr float turn = .38f;
            const auto corner    = point(7.5f, 12.f);
            if (progress <= turn)
                target->DrawLine(point(4.5f, 9.f), point(std::lerp(4.5f, 7.5f, progress / turn), std::lerp(9.f, 12.f, progress / turn)), ink, 1.5f);
            else
            {
                const auto tail = (progress - turn) / (1.f - turn);
                target->DrawLine(point(4.5f, 9.f), corner, ink, 1.5f);
                target->DrawLine(corner, point(std::lerp(7.5f, 13.5f, tail), std::lerp(12.f, 6.f, tail)), ink, 1.5f);
            }
            return;
        }
        target->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(rect.left + 5.5f, rect.top + 6.f, rect.left + 12.5f, rect.top + 14.f), 1.f, 1.f), ink, 1.2f);
        target->DrawLine(point(7.5f, 4.f), point(14.5f, 4.f), ink, 1.2f);
        target->DrawLine(point(14.5f, 4.f), point(14.5f, 12.f), ink, 1.2f);
    };
    if (! hoverOnly)
        state.paintElements.ForEach(top, bottom, draw);
    else
    {
        draw(hovered);
        if (copied != hovered)
            draw(copied);
    }
}
std::vector<std::size_t> PreparedSemanticGeometry::VisibleCodeElements(float top, float bottom) const
{
    const Failure::Scope failureScope;
    std::vector<std::size_t> result(0u);
    const HRESULT hr = TryVisibleCodeElements(top, bottom, result);
    if (FAILED(hr))
        Failure::FailContract(hr);
    return result;
}
HRESULT PreparedSemanticGeometry::TryVisibleCodeElements(float top, float bottom, std::vector<std::size_t>& output) const
{
    const Failure::Scope failureScope;
    if (! Ready())
        return E_UNEXPECTED;
    if (! std::isfinite(top) || ! std::isfinite(bottom) || top > bottom)
        return E_INVALIDARG;
    const auto& state = *_state;
    std::vector<std::size_t> result(0u);
    const auto elements = state.document->Elements();
    const auto collect  = [&](float first, float last)
    {
        state.paintElements.ForEach(first,
                                    last,
                                    [&](std::size_t index)
        {
            if (elements[index].role == SemanticRole::Code)
                result.push_back(index);
        });
    };
    if (state.paper)
    {
        state.paper->VisitVisible(top, bottom, [&](const PaperSpan&, float first, float last) { collect(first, last); });
        // A fenced block can intersect multiple columns or pages.
        std::ranges::sort(result);
        result.erase(std::ranges::unique(result).begin(), result.end());
    }
    else
        collect(top, bottom);
    output.swap(result);
    return S_OK;
}
std::size_t PreparedSemanticGeometry::PreviousCluster(std::size_t offset) const
{
    std::size_t result{};
    const HRESULT hr = TryPreviousCluster(offset, result);
    if (FAILED(hr))
        Failure::FailContract(hr);
    return result;
}
HRESULT PreparedSemanticGeometry::TryNextCluster(std::size_t offset, std::size_t& output) const
{
    const Failure::Scope failureScope;
    if (! Ready())
        return E_UNEXPECTED;
    const auto& state = *_state;
    if (offset > state.document->Map().DisplayLength() || state.boxes.empty())
        return E_INVALIDARG;
    const auto& box  = state.BoxAt(offset);
    const auto local = std::clamp(offset, box.paragraph.display.first, box.paragraph.display.last) - box.paragraph.display.first;
    auto next        = std::min(state.document->Map().DisplayLength(), offset + 1u);
    if (local < box.paragraph.display.last - box.paragraph.display.first)
    {
        const HRESULT hr = box.layout.TryNextCluster(local, next);
        if (FAILED(hr))
            return hr;
        next += box.paragraph.display.first;
    }
    output = state.document->Map().SnapDisplayBoundary(next, MappingAffinity::Trailing);
    return S_OK;
}
std::size_t PreparedSemanticGeometry::NextCluster(std::size_t offset) const
{
    std::size_t result{};
    const HRESULT hr = TryNextCluster(offset, result);
    if (FAILED(hr))
        Failure::FailContract(hr);
    return result;
}
HRESULT PreparedSemanticGeometry::TryDeletionRange(std::size_t offset, bool backwards, std::pair<std::size_t, std::size_t>& output) const
{
    const Failure::Scope failureScope;
    if (! Ready())
        return E_UNEXPECTED;
    const auto& map = _state->document->Map();
    if (offset > map.DisplayLength())
        return E_INVALIDARG;
    const auto leading  = map.SnapDisplayBoundary(offset, MappingAffinity::Leading);
    const auto trailing = map.SnapDisplayBoundary(offset, MappingAffinity::Trailing);
    if (leading != trailing)
    {
        output = {leading, trailing};
        return S_OK;
    }
    std::size_t adjacent{};
    const HRESULT hr = backwards ? TryPreviousCluster(offset, adjacent) : TryNextCluster(offset, adjacent);
    if (FAILED(hr))
        return hr;
    output = backwards ? std::pair{adjacent, offset} : std::pair{offset, adjacent};
    return S_OK;
}
std::pair<std::size_t, std::size_t> PreparedSemanticGeometry::DeletionRange(std::size_t offset, bool backwards) const
{
    std::pair<std::size_t, std::size_t> result{};
    const HRESULT hr = TryDeletionRange(offset, backwards, result);
    if (FAILED(hr))
        Failure::FailContract(hr);
    return result;
}
HRESULT PreparedSemanticGeometry::TryLineBoundary(std::size_t offset, bool end, std::size_t& output) const
{
    const Failure::Scope failureScope;
    if (! Ready())
        return E_UNEXPECTED;
    const auto& state = *_state;
    if (offset > state.document->Map().DisplayLength() || state.boxes.empty())
        return E_INVALIDARG;
    const auto& box  = state.BoxAt(offset);
    const auto local = std::clamp(offset, box.paragraph.display.first, box.paragraph.display.last) - box.paragraph.display.first;
    std::size_t boundary{};
    const HRESULT hr = box.layout.TryLineBoundary(local, end, boundary);
    if (FAILED(hr))
        return hr;
    output = box.paragraph.display.first + boundary;
    return S_OK;
}
std::size_t PreparedSemanticGeometry::LineBoundary(std::size_t offset, bool end) const
{
    std::size_t result{};
    const HRESULT hr = TryLineBoundary(offset, end, result);
    if (FAILED(hr))
        Failure::FailContract(hr);
    return result;
}
HRESULT PreparedSemanticGeometry::TryVisibleRange(float top, float bottom, std::pair<std::size_t, std::size_t>& output) const
{
    if (Paged() && std::isfinite(top) && std::isfinite(bottom) && top <= bottom)
        return _state->paper->VisibleRange(
            top, bottom, [&](float first, float last, auto& range) { return VisibleRangeOf(first, last, range, false); }, output);
    return VisibleRangeOf(top, bottom, output, false);
}
HRESULT PreparedSemanticGeometry::TryVisibleRangeByFullScan(float top, float bottom, std::pair<std::size_t, std::size_t>& output) const
{
    return VisibleRangeOf(top, bottom, output, true);
}
HRESULT PreparedSemanticGeometry::VisibleRangeOf(float top, float bottom, std::pair<std::size_t, std::size_t>& output, bool fullScan) const
{
    const Failure::Scope failureScope;
    if (! Ready())
        return E_UNEXPECTED;
    const auto& state = *_state;
    if (! std::isfinite(top) || ! std::isfinite(bottom) || top > bottom)
        return E_INVALIDARG;
    std::size_t first = state.document->Map().DisplayLength(), last = 0u;
    HRESULT failure  = S_OK;
    const auto visit = [&](std::size_t index)
    {
        const auto& box = state.boxes[index];
        if (FAILED(failure) || ! (box->frame.bottom > top && box->frame.top < bottom))
            return;
        std::pair<std::size_t, std::size_t> range{};
        const HRESULT hr = box->layout.TryVisibleRange(top - box->y, bottom - box->y, range);
        if (FAILED(hr))
        {
            failure = hr;
            return;
        }
        if (range.first == range.second && (range.first != box->layout.Content().text.size() || box->y >= bottom || box->y + box->height <= top))
            return; // Do not broaden visibility to an offscreen cell's first ACP.
        first = std::min(first, box->paragraph.display.first + range.first);
        last  = std::max(last, box->paragraph.display.first + range.second);
    };
    if (fullScan)
        for (std::size_t index = 0u; index < state.boxes.size(); ++index)
            visit(index);
    else
        state.paintBoxes.ForEach(top, bottom, visit);
    if (FAILED(failure))
        return failure;
    output = first <= last ? std::pair{first, last} : std::pair{std::size_t{0u}, std::size_t{0u}};
    return S_OK;
}
std::size_t PreparedSemanticGeometry::CodeNumberCount() const noexcept
{
    return _state ? _state->codeNumbers.size() : 0u;
}
const PreparedLayout& PreparedSemanticGeometry::CodeNumberLayout(std::size_t index) const
{
    if (! _state || index >= _state->codeNumbers.size())
        Failure::FailContract(E_INVALIDARG);
    return *_state->codeNumbers[index].layout;
}
D2D1_POINT_2F PreparedSemanticGeometry::CodeNumberOrigin(std::size_t index) const
{
    if (! _state || index >= _state->codeNumbers.size())
        Failure::FailContract(E_INVALIDARG);
    return _state->codeNumbers[index].origin;
}
std::size_t PreparedSemanticGeometry::CodeLayoutCacheEntries() const noexcept
{
    return _codeLayouts ? _codeLayouts->Entries() : 0u;
}
std::uint64_t PreparedSemanticGeometry::CodeLayoutCacheBytes() const noexcept
{
    return _codeLayouts ? _codeLayouts->ResidentBytes() : 0u;
}
void PreparedSemanticGeometry::ReleaseCodeLayoutCache() noexcept
{
    if (_codeLayouts)
        _codeLayouts->Clear();
}
std::pair<std::size_t, std::size_t> PreparedSemanticGeometry::VisibleRange(float top, float bottom) const
{
    std::pair<std::size_t, std::size_t> result{};
    const HRESULT hr = TryVisibleRange(top, bottom, result);
    if (FAILED(hr))
        Failure::FailContract(hr);
    return result;
}
HRESULT PreparedSemanticGeometry::TryDraw(ID2D1RenderTarget* target,
                                          ID2D1Brush* text,
                                          ID2D1Brush* decoration,
                                          D2D1_POINT_2F origin,
                                          float top,
                                          float bottom,
                                          ID2D1Brush* fill,
                                          float imageOpacity,
                                          const LinkDrawing* links,
                                          ID2D1Brush* quoteFill,
                                          const DiagramColorContext* diagramColors,
                                          ID2D1Brush* calloutAccent,
                                          ID2D1Brush* propertiesInk,
                                          bool diagramContentInk,
                                          ID2D1Brush* diagramLabelFill,
                                          const CalloutPalette* callouts) const
{
    if (! Paged())
        return TryDrawFlow(target,
                           text,
                           decoration,
                           origin,
                           top,
                           bottom,
                           fill,
                           imageOpacity,
                           links,
                           quoteFill,
                           diagramColors,
                           calloutAccent,
                           propertiesInk,
                           diagramContentInk,
                           diagramLabelFill,
                           callouts);
    if (! target || ! text || ! decoration || ! std::isfinite(top) || ! std::isfinite(bottom) || top > bottom)
        return E_INVALIDARG;
    HRESULT result = S_OK;
    D2D1_MATRIX_3X2_F saved{};
    target->GetTransform(&saved);
    _state->paper->DrawHeaders(*target, text, origin, top, bottom, saved);
    _state->paper->VisitVisible(top,
                                bottom,
                                [&](const PaperSpan& span, float first, float last)
    {
        if (FAILED(result))
            return;
        const auto bounds = span.bounds;
        target->PushAxisAlignedClip({origin.x + bounds.left, origin.y + bounds.top, origin.x + bounds.right, origin.y + bounds.bottom},
                                    D2D1_ANTIALIAS_MODE_ALIASED);
        const auto restore = wil::scope_exit([&]() noexcept
        {
            target->SetTransform(saved);
            target->PopAxisAlignedClip();
        });
        target->SetTransform(D2D1::Matrix3x2F::Scale(span.scale, span.scale) *
                             D2D1::Matrix3x2F::Translation(origin.x + bounds.left, origin.y + bounds.top - span.scale * span.top) * saved);
        result = TryDrawFlow(target,
                             text,
                             decoration,
                             {},
                             first,
                             last,
                             fill,
                             imageOpacity,
                             links,
                             quoteFill,
                             diagramColors,
                             calloutAccent,
                             propertiesInk,
                             diagramContentInk,
                             diagramLabelFill,
                             callouts);
    });
    return result;
}
HRESULT PreparedSemanticGeometry::TryDrawFlow(ID2D1RenderTarget* target,
                                              ID2D1Brush* text,
                                              ID2D1Brush* decoration,
                                              D2D1_POINT_2F origin,
                                              float top,
                                              float bottom,
                                              ID2D1Brush* fill,
                                              float imageOpacity,
                                              const LinkDrawing* links,
                                              ID2D1Brush* quoteFill,
                                              const DiagramColorContext* diagramColors,
                                              ID2D1Brush* calloutAccent,
                                              ID2D1Brush* propertiesInk,
                                              bool diagramContentInk,
                                              ID2D1Brush* diagramLabelFill,
                                              const CalloutPalette* callouts) const
{
    const Failure::Scope failureScope;
    if (! Ready())
        return E_UNEXPECTED;
    const auto& state = *_state;
    if (! target || ! text || ! decoration || ! std::isfinite(top) || ! std::isfinite(bottom) || top > bottom || ! std::isfinite(imageOpacity) ||
        imageOpacity < 0.0f || imageOpacity > 1.0f)
        return E_INVALIDARG;
    if (state.images && state.images->targetIdentity != target)
        return E_INVALIDARG;
    if (state.native && ! fill)
        return E_INVALIDARG;
    const auto elements = state.document->Elements();
    state.paintElements.ForEach(top,
                                bottom,
                                [&](std::size_t i)
    {
        const auto& bounds = state.bounds[i];
        if (! bounds)
            return;
        const auto rectangle  = D2D1::RectF(bounds->left + origin.x, bounds->top + origin.y, bounds->right + origin.x, bounds->bottom + origin.y);
        const bool styledCode = state.options.markdownPresentation == MarkdownPresentationStyle::Subtle && ! state.document->Syntax()->SourceRegion() &&
                                IsCodeBlock(*state.document, i);
        const bool tableHeader =
            elements[i].role == SemanticRole::Cell && elements[i].tableHeader && state.options.markdownPresentation == MarkdownPresentationStyle::Subtle;
        const bool panel = IsCalloutPanel(elements[i]);
        if (panel)
        {
            const auto* ink  = FindCalloutBrushes(callouts, elements[i].calloutTone);
            const auto frame = D2D1::RoundedRect(rectangle, 4.f, 4.f);
            if (auto* panelFill = ink && ink->fill ? ink->fill : quoteFill)
                target->FillRoundedRectangle(frame, panelFill);
            target->DrawRoundedRectangle(frame, ink && ink->edge ? ink->edge : decoration);
        }
        else if ((elements[i].role == SemanticRole::Quote || elements[i].role == SemanticRole::Callout || styledCode || tableHeader) && quoteFill)
            target->FillRectangle(rectangle, quoteFill);
        const auto copy = styledCode && state.options.codeCopyAction
                              ? CodeCopyBounds(rectangle, state.options.readingDirection == DWRITE_READING_DIRECTION_RIGHT_TO_LEFT)
                              : std::nullopt;
        if (styledCode && state.codeLabels && (*state.codeLabels)[i])
        {
            auto clip = rectangle;
            if (copy)
            {
                if (state.options.readingDirection == DWRITE_READING_DIRECTION_RIGHT_TO_LEFT)
                    clip.left = copy->right + 2.0f;
                else
                    clip.right = copy->left - 2.0f;
            }
            target->PushAxisAlignedClip(clip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            const auto restore = wil::scope_exit([&]() noexcept { target->PopAxisAlignedClip(); });
            (*state.codeLabels)[i]->Draw(target, text, D2D1::Point2F(clip.left + 6.0f, clip.top + 3.0f));
        }
        if (elements[i].role == SemanticRole::Image && state.images && state.images->Placed(i))
            return;
        if (elements[i].role == SemanticRole::Cell && state.options.markdownPresentation == MarkdownPresentationStyle::Subtle)
            return;
        if (elements[i].role == SemanticRole::Cell || elements[i].role == SemanticRole::Code || elements[i].role == SemanticRole::Image)
            target->DrawRectangle(rectangle, decoration);
        else if (elements[i].role == SemanticRole::Quote || (elements[i].role == SemanticRole::Callout && ! panel))
        {
            const float x = state.options.readingDirection == DWRITE_READING_DIRECTION_RIGHT_TO_LEFT ? rectangle.right + 8.0f : rectangle.left - 8.0f;
            target->DrawLine(D2D1::Point2F(x, rectangle.top),
                             D2D1::Point2F(x, rectangle.bottom),
                             elements[i].role == SemanticRole::Callout && calloutAccent ? calloutAccent : decoration,
                             2.0f);
        }
    });
    state.paintNumbers.ForEach(top,
                               bottom,
                               [&](std::size_t i)
    {
        const auto& number = state.codeNumbers[i];
        const auto clip    = D2D1::RectF(number.clip.left + origin.x, number.clip.top + origin.y, number.clip.right + origin.x, number.clip.bottom + origin.y);
        target->PushAxisAlignedClip(clip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        const auto restore = wil::scope_exit([&]() noexcept { target->PopAxisAlignedClip(); });
        number.layout->Draw(target, text, D2D1::Point2F(number.origin.x + origin.x, number.origin.y + origin.y));
    });
    if (const auto* decorations = state.decorations.get())
    {
        state.paintHeadingRules.ForEach(top,
                                        bottom,
                                        [&](std::size_t i)
        {
            const auto& rule = decorations->headingRules[i];
            target->DrawLine(D2D1::Point2F(rule.left + origin.x, rule.top + origin.y), D2D1::Point2F(rule.right + origin.x, rule.top + origin.y), decoration);
        });
        state.paintTableRows.ForEach(top,
                                     bottom,
                                     [&](std::size_t i)
        {
            const auto& row = decorations->tableRows[i];
            target->DrawLine(D2D1::Point2F(row.left + origin.x, row.bottom - 1.0f + origin.y),
                             D2D1::Point2F(row.right + origin.x, row.bottom - 1.0f + origin.y),
                             decoration);
        });
    }
    HRESULT drawResult = S_OK;
    state.paintBoxes.ForEach(top,
                             bottom,
                             [&](std::size_t i)
    {
        if (FAILED(drawResult))
            return;
        const auto& box       = state.boxes[i];
        const auto* boxColors = box->authoredColorSurfaceKnown && box->markChips.empty() ? diagramColors : nullptr;
        const bool emphasized = links && links->emphasis && links->emphasisBrush && links->emphasis->first < box->paragraph.display.last &&
                                box->paragraph.display.first < links->emphasis->last;
        const auto& element   = elements[box->paragraph.element];
        const auto* panelInk  = FindCalloutBrushes(callouts, element.calloutTone);
        auto* boxText         = element.role == SemanticRole::Metadata && propertiesInk ? propertiesInk
                                : emphasized                                            ? links->emphasisBrush
                                : panelInk && panelInk->edge                            ? panelInk->edge
                                                                                        : text;
        if (element.role == SemanticRole::Rule)
            target->DrawLine(D2D1::Point2F(origin.x + box->x, origin.y + box->y + box->height * .5f),
                             D2D1::Point2F(origin.x + box->x + box->width, origin.y + box->y + box->height * .5f),
                             decoration);
        else
        {
            if (box->paragraph.table != MarkdownNoNode)
                target->PushAxisAlignedClip(
                    D2D1::RectF(origin.x + box->frame.left, origin.y + box->frame.top, origin.x + box->frame.right, origin.y + box->frame.bottom),
                    D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            const auto restoreClip = wil::scope_exit([&]() noexcept
            {
                if (box->paragraph.table != MarkdownNoNode)
                    target->PopAxisAlignedClip();
            });
            if (quoteFill && state.codeChipsAvailable)
                for (const auto& chip : box->codeChips)
                {
                    const auto rectangle = D2D1::RectF(
                        origin.x + box->x + chip.left, origin.y + box->y + chip.top, origin.x + box->x + chip.right, origin.y + box->y + chip.bottom);
                    if (rectangle.bottom > origin.y + top && rectangle.top < origin.y + bottom)
                        target->FillRoundedRectangle(D2D1::RoundedRect(rectangle, 2.0f, 2.0f), quoteFill);
                }
            if (links && links->markedTextFill && state.codeChipsAvailable)
                for (const auto& chip : box->markChips)
                {
                    const auto rectangle = D2D1::RectF(
                        origin.x + box->x + chip.left, origin.y + box->y + chip.top, origin.x + box->x + chip.right, origin.y + box->y + chip.bottom);
                    if (rectangle.bottom <= origin.y + top || rectangle.top >= origin.y + bottom)
                        continue;
                    if (links->outlineMarkedText)
                        target->DrawRectangle(rectangle, text);
                    else
                        target->FillRectangle(rectangle, links->markedTextFill);
                }
            auto localLinks = links ? *links : LinkDrawing{};
            localLinks.displayOrigin += box->paragraph.display.first;
            const auto boxOrigin = D2D1::Point2F(origin.x + box->x, origin.y + box->y);
            drawResult           = box->layout.TryDraw(target, boxText, boxOrigin, links ? &localLinks : nullptr);
            if (FAILED(drawResult))
                return;
            if (box->taskBounds)
            {
                const auto slot        = box->taskBounds.value();
                const auto size        = (slot.right - slot.left) * .83f;
                const auto x           = boxOrigin.x + (slot.left + slot.right - size) / 2.0f;
                const auto y           = boxOrigin.y + (slot.top + slot.bottom - size) / 2.0f;
                const auto rounded     = D2D1::RoundedRect(D2D1::RectF(x, y, x + size, y + size), size * .20f, size * .20f);
                auto* ink              = emphasized || ! calloutAccent ? boxText : calloutAccent;
                auto* check            = ink;
                const auto strokeWidth = std::max(1.0f, size * .09f);
                if (box->taskChecked && fill && ! emphasized)
                {
                    target->FillRoundedRectangle(rounded, ink);
                    check = fill;
                }
                else
                    target->DrawRoundedRectangle(rounded, ink, strokeWidth);
                if (box->taskChecked)
                {
                    const auto bend = D2D1::Point2F(x + size * .43f, y + size * .67f);
                    target->DrawLine(D2D1::Point2F(x + size * .24f, y + size * .49f), bend, check, strokeWidth * 1.25f);
                    target->DrawLine(bend, D2D1::Point2F(x + size * .76f, y + size * .32f), check, strokeWidth * 1.25f);
                }
            }
            if (box->native &&
                ! box->native->paint->Draw(target,
                                           boxText,
                                           diagramContentInk ? boxText : decoration,
                                           fill,
                                           D2D1::Point2F(origin.x + box->x + box->native->bounds.left, origin.y + box->y + box->native->bounds.top),
                                           box->native->palette.get(),
                                           boxColors,
                                           emphasized ? nullptr : diagramLabelFill,
                                           box->native->scale))
            {
                drawResult = E_INVALIDARG;
                return;
            }
            if (box->images)
                for (const auto& image : box->images->placements)
                    if (image.owner == box.get() && image.bounds.bottom + box->y > top && image.bounds.top + box->y < bottom)
                    {
                        if (const auto* mathState = image.AsMath())
                        {
                            const MathColorContext mathColors{boxColors ? boxColors->text : D2D1_COLOR_F{}, boxColors ? boxColors->fill : D2D1_COLOR_F{}};
                            const auto* colorContext = boxColors ? &mathColors : nullptr;
                            if (image.HasTags())
                            {
                                const float scale    = mathState->tagScale;
                                const float baseline = origin.y + box->y + image.bounds.top + image.Baseline() * scale;
                                const float left     = origin.x + box->x + image.bounds.left;
                                const float width    = image.bounds.right - image.bounds.left;
                                const float bodyX    = left + (width - mathState->math->Size().width * scale) * .5f;
                                const float bodyY    = baseline - mathState->math->Baseline() * scale;
                                mathState->math->Draw(target, boxText, D2D1::Point2F(bodyX, bodyY), scale, mathState->mathPalette.get(), colorContext);
                                if (mathState->tag)
                                {
                                    const float tagX = left + width - mathState->tag->Size().width * scale;
                                    mathState->tag->Draw(target, boxText, D2D1::Point2F(tagX, baseline - mathState->tag->Baseline() * scale), scale);
                                }
                                const auto& anchors = mathState->math->RowTags();
                                for (std::size_t tagIndex = 0u; mathState->rowTags && tagIndex < mathState->rowTags->size(); ++tagIndex)
                                {
                                    const auto& row  = (*mathState->rowTags)[tagIndex];
                                    const float tagX = left + width - row.label->Size().width * scale;
                                    const float tagY = bodyY + (anchors[tagIndex].baseline - row.label->Baseline()) * scale;
                                    row.label->Draw(target, boxText, D2D1::Point2F(tagX, tagY), scale);
                                }
                                continue;
                            }
                            mathState->math->Draw(target,
                                                  boxText,
                                                  D2D1::Point2F(origin.x + box->x + image.bounds.left, origin.y + box->y + image.bounds.top),
                                                  (image.bounds.right - image.bounds.left) / image.Size().width,
                                                  mathState->mathPalette.get(),
                                                  colorContext);
                            continue;
                        }
                        target->DrawBitmap(image.Bitmap(),
                                           D2D1::RectF(origin.x + box->x + image.bounds.left,
                                                       origin.y + box->y + image.bounds.top,
                                                       origin.x + box->x + image.bounds.right,
                                                       origin.y + box->y + image.bounds.bottom),
                                           imageOpacity,
                                           D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                    }
        }
    });
    return drawResult;
}
void PreparedSemanticGeometry::Draw(ID2D1RenderTarget* target,
                                    ID2D1Brush* text,
                                    ID2D1Brush* decoration,
                                    D2D1_POINT_2F origin,
                                    float top,
                                    float bottom,
                                    ID2D1Brush* fill,
                                    float imageOpacity,
                                    const LinkDrawing* links,
                                    ID2D1Brush* quoteFill,
                                    const DiagramColorContext* diagramColors,
                                    ID2D1Brush* calloutAccent,
                                    ID2D1Brush* propertiesInk,
                                    bool diagramContentInk,
                                    ID2D1Brush* diagramLabelFill,
                                    const CalloutPalette* callouts) const
{
    const HRESULT hr = TryDraw(target,
                               text,
                               decoration,
                               origin,
                               top,
                               bottom,
                               fill,
                               imageOpacity,
                               links,
                               quoteFill,
                               diagramColors,
                               calloutAccent,
                               propertiesInk,
                               diagramContentInk,
                               diagramLabelFill,
                               callouts);
    if (FAILED(hr))
        Failure::FailContract(hr);
}
} // namespace DxUi::RichText::Detail
