#include "Support/CountedCreation.h"
#include <DxUi/DxUi.h>
#include <DxUi/NativeDiagramExport.h>
#include <algorithm>
#include <cmath>
#include <format>

#include <objidl.h>

#include <wincodec.h>
// WRL owns the Windows SDK's volatile model. Scope C4746 to this SDK header.
// Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4746)
#include <wrl/implements.h>
#pragma warning(pop)

namespace DxUi::RichText
{
namespace
{
constexpr std::size_t svgLimit = 16u * 1024u * 1024u;
constexpr UINT32 rasterLimit   = 4096u;
constexpr auto capacity        = HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
using Microsoft::WRL::ClassicCom;
using Microsoft::WRL::RuntimeClass;
using Microsoft::WRL::RuntimeClassFlags;

bool ValidDiagram(const DiagramDrawing& diagram) noexcept
{
    return diagram.content && std::isfinite(diagram.size.width) && std::isfinite(diagram.size.height) && diagram.size.width > 0.0f &&
           diagram.size.height > 0.0f && diagram.size.width <= 65536.0f && diagram.size.height <= 65536.0f;
}

bool ValidBackground(const D2D1_COLOR_F& color) noexcept
{
    return std::isfinite(color.r) && std::isfinite(color.g) && std::isfinite(color.b) && std::isfinite(color.a) && color.a >= 0.0f && color.a <= 1.0f;
}

unsigned ColorByte(float channel) noexcept
{
    return static_cast<unsigned>(std::lround(255.0f * std::clamp(channel, 0.0f, 1.0f)));
}

class SvgGeometrySink final : public RuntimeClass<RuntimeClassFlags<ClassicCom>, ID2D1SimplifiedGeometrySink>
{
public:
    SvgGeometrySink()                                  = default;
    SvgGeometrySink(const SvgGeometrySink&)            = delete;
    SvgGeometrySink& operator=(const SvgGeometrySink&) = delete;
    void STDMETHODCALLTYPE SetFillMode(D2D1_FILL_MODE mode) noexcept override
    {
        _mode = mode;
    }
    void STDMETHODCALLTYPE SetSegmentFlags(D2D1_PATH_SEGMENT) noexcept override
    {
    }
    void STDMETHODCALLTYPE BeginFigure(D2D1_POINT_2F start, D2D1_FIGURE_BEGIN) noexcept override
    {
        Append(std::format("M{:.7g} {:.7g}", start.x, start.y));
    }
    void STDMETHODCALLTYPE AddLines(const D2D1_POINT_2F* points, UINT32 count) noexcept override
    {
        for (UINT32 i = 0u; i < count && SUCCEEDED(_result); ++i)
            Append(std::format("L{:.7g} {:.7g}", points[i].x, points[i].y));
    }
    void STDMETHODCALLTYPE AddBeziers(const D2D1_BEZIER_SEGMENT* curves, UINT32 count) noexcept override
    {
        for (UINT32 i = 0u; i < count && SUCCEEDED(_result); ++i)
        {
            const auto& c = curves[i];
            Append(std::format("C{:.7g} {:.7g} {:.7g} {:.7g} {:.7g} {:.7g}", c.point1.x, c.point1.y, c.point2.x, c.point2.y, c.point3.x, c.point3.y));
        }
    }
    void STDMETHODCALLTYPE EndFigure(D2D1_FIGURE_END end) noexcept override
    {
        if (end == D2D1_FIGURE_END_CLOSED)
            Append("Z");
    }
    HRESULT STDMETHODCALLTYPE Close() noexcept override
    {
        return _result;
    }
    const std::string& Path() const noexcept
    {
        return _path;
    }
    const char* Rule() const noexcept
    {
        return _mode == D2D1_FILL_MODE_WINDING ? "nonzero" : "evenodd";
    }

private:
    void Append(std::string_view fragment)
    {
        if (FAILED(_result))
            return;
        if (fragment.size() > svgLimit - _path.size())
            _result = capacity;
        else
            _path.append(fragment);
    }
    std::string _path;
    HRESULT _result      = S_OK;
    D2D1_FILL_MODE _mode = D2D1_FILL_MODE_ALTERNATE;
};

class SvgDiagramSink final : public RuntimeClass<RuntimeClassFlags<ClassicCom>, ID2D1CommandSink>
{
public:
    SvgDiagramSink(ID2D1Factory* factory, std::string& svg) noexcept : _factory(factory), _svg(svg)
    {
    }
    SvgDiagramSink(const SvgDiagramSink&)            = delete;
    SvgDiagramSink& operator=(const SvgDiagramSink&) = delete;
    HRESULT STDMETHODCALLTYPE BeginDraw() noexcept override
    {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE EndDraw() noexcept override
    {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetAntialiasMode(D2D1_ANTIALIAS_MODE) noexcept override
    {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetTags(D2D1_TAG, D2D1_TAG) noexcept override
    {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE) noexcept override
    {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetTextRenderingParams(IDWriteRenderingParams*) noexcept override
    {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetTransform(const D2D1_MATRIX_3X2_F* transform) noexcept override
    {
        _transform = *transform;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND blend) noexcept override
    {
        return blend == D2D1_PRIMITIVE_BLEND_SOURCE_OVER ? S_OK : E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE SetUnitMode(D2D1_UNIT_MODE mode) noexcept override
    {
        return mode == D2D1_UNIT_MODE_DIPS ? S_OK : E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE Clear(const D2D1_COLOR_F* color) noexcept override
    {
        return ! color || color->a == 0.0f ? S_OK : E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE DrawGlyphRun(
        D2D1_POINT_2F origin, const DWRITE_GLYPH_RUN* run, const DWRITE_GLYPH_RUN_DESCRIPTION*, ID2D1Brush* brush, DWRITE_MEASURING_MODE) noexcept override
    {
        auto path = Microsoft::WRL::Make<SvgGeometrySink>();
        if (! path)
            Failure::FailAllocation();
        RETURN_IF_FAILED(run->fontFace->GetGlyphRunOutline(run->fontEmSize,
                                                           run->glyphIndices,
                                                           run->glyphAdvances,
                                                           run->glyphOffsets,
                                                           run->glyphCount,
                                                           run->isSideways,
                                                           (run->bidiLevel & 1u) != 0u,
                                                           path.Get()));
        return AddPath(*path.Get(), *brush, D2D1::Matrix3x2F::Translation(origin.x, origin.y) * _transform);
    }
    HRESULT STDMETHODCALLTYPE DrawLine(D2D1_POINT_2F from, D2D1_POINT_2F to, ID2D1Brush* brush, FLOAT width, ID2D1StrokeStyle* style) noexcept override
    {
        wil::com_ptr_nothrow<ID2D1PathGeometry> line;
        RETURN_IF_FAILED(CountedCreatePathGeometry(_factory, line.put()));
        wil::com_ptr_nothrow<ID2D1GeometrySink> path;
        RETURN_IF_FAILED(line->Open(path.put()));
        path->BeginFigure(from, D2D1_FIGURE_BEGIN_HOLLOW);
        path->AddLine(to);
        path->EndFigure(D2D1_FIGURE_END_OPEN);
        RETURN_IF_FAILED(path->Close());
        return DrawGeometry(line.get(), brush, width, style);
    }
    HRESULT STDMETHODCALLTYPE DrawGeometry(ID2D1Geometry* geometry, ID2D1Brush* brush, FLOAT width, ID2D1StrokeStyle* style) noexcept override
    {
        auto path = Microsoft::WRL::Make<SvgGeometrySink>();
        if (! path)
            Failure::FailAllocation();
        RETURN_IF_FAILED(geometry->Widen(width, style, nullptr, 0.1f, path.Get()));
        return AddPath(*path.Get(), *brush, _transform);
    }
    HRESULT STDMETHODCALLTYPE DrawRectangle(const D2D1_RECT_F* rect, ID2D1Brush* brush, FLOAT width, ID2D1StrokeStyle* style) noexcept override
    {
        wil::com_ptr_nothrow<ID2D1RectangleGeometry> geometry;
        RETURN_IF_FAILED(CountedCreateRectangleGeometry(_factory, *rect, geometry.put()));
        return DrawGeometry(geometry.get(), brush, width, style);
    }
    HRESULT STDMETHODCALLTYPE FillGeometry(ID2D1Geometry* geometry, ID2D1Brush* brush, ID2D1Brush* opacity) noexcept override
    {
        if (opacity)
            return E_NOTIMPL;
        auto path = Microsoft::WRL::Make<SvgGeometrySink>();
        if (! path)
            Failure::FailAllocation();
        RETURN_IF_FAILED(geometry->Simplify(D2D1_GEOMETRY_SIMPLIFICATION_OPTION_CUBICS_AND_LINES, nullptr, 0.1f, path.Get()));
        return AddPath(*path.Get(), *brush, _transform);
    }
    HRESULT STDMETHODCALLTYPE FillRectangle(const D2D1_RECT_F* rect, ID2D1Brush* brush) noexcept override
    {
        wil::com_ptr_nothrow<ID2D1RectangleGeometry> geometry;
        RETURN_IF_FAILED(CountedCreateRectangleGeometry(_factory, *rect, geometry.put()));
        return FillGeometry(geometry.get(), brush, nullptr);
    }

    HRESULT STDMETHODCALLTYPE
    DrawBitmap(ID2D1Bitmap*, const D2D1_RECT_F*, FLOAT, D2D1_INTERPOLATION_MODE, const D2D1_RECT_F*, const D2D1_MATRIX_4X4_F*) noexcept override
    {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE DrawImage(ID2D1Image*, const D2D1_POINT_2F*, const D2D1_RECT_F*, D2D1_INTERPOLATION_MODE, D2D1_COMPOSITE_MODE) noexcept override
    {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE DrawGdiMetafile(ID2D1GdiMetafile*, const D2D1_POINT_2F*) noexcept override
    {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE FillMesh(ID2D1Mesh*, ID2D1Brush*) noexcept override
    {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE FillOpacityMask(ID2D1Bitmap*, ID2D1Brush*, const D2D1_RECT_F*, const D2D1_RECT_F*) noexcept override
    {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE PushAxisAlignedClip(const D2D1_RECT_F*, D2D1_ANTIALIAS_MODE) noexcept override
    {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE PushLayer(const D2D1_LAYER_PARAMETERS1*, ID2D1Layer*) noexcept override
    {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE PopAxisAlignedClip() noexcept override
    {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE PopLayer() noexcept override
    {
        return E_NOTIMPL;
    }

private:
    HRESULT AddPath(SvgGeometrySink& path, ID2D1Brush& brush, const D2D1_MATRIX_3X2_F& transform)
    {
        RETURN_IF_FAILED(path.Close());
        if (path.Path().empty())
            return S_OK;
        wil::com_ptr_nothrow<ID2D1SolidColorBrush> solid;
        RETURN_IF_FAILED(brush.QueryInterface(IID_PPV_ARGS(solid.put())));
        const auto color  = solid->GetColor();
        const auto header = std::format("<path fill=\"#{:02x}{:02x}{:02x}\" fill-opacity=\"{:.6g}\" fill-rule=\"{}\" "
                                        "transform=\"matrix({:.7g} {:.7g} {:.7g} {:.7g} {:.7g} {:.7g})\" d=\"",
                                        ColorByte(color.r),
                                        ColorByte(color.g),
                                        ColorByte(color.b),
                                        color.a * solid->GetOpacity(),
                                        path.Rule(),
                                        transform._11,
                                        transform._12,
                                        transform._21,
                                        transform._22,
                                        transform._31,
                                        transform._32);
        if (header.size() + path.Path().size() + 16u > svgLimit - _svg.size())
            return capacity;
        _svg.append(header);
        _svg.append(path.Path());
        _svg.append("\"/>\n");
        return S_OK;
    }

    ID2D1Factory* _factory{};
    std::string& _svg;
    D2D1_MATRIX_3X2_F _transform = D2D1::Matrix3x2F::Identity();
};

HRESULT WritePng(UINT width, UINT height, const D2D1_MAPPED_RECT& mapped, std::string& bytes)
{
    const auto apartment = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(apartment) && apartment != RPC_E_CHANGED_MODE)
        return apartment;
    const auto uninitialize = wil::scope_exit([&]() noexcept
    {
        if (SUCCEEDED(apartment))
            CoUninitialize();
    });
    wil::com_ptr_nothrow<IWICImagingFactory> factory;
    RETURN_IF_FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.put())));
    wil::com_ptr_nothrow<IWICBitmap> bitmap;
    RETURN_IF_FAILED(
        factory->CreateBitmapFromMemory(width, height, GUID_WICPixelFormat32bppPBGRA, mapped.pitch, mapped.pitch * height, mapped.bits, bitmap.put()));
    wil::com_ptr_nothrow<IWICFormatConverter> converter;
    RETURN_IF_FAILED(factory->CreateFormatConverter(converter.put()));
    RETURN_IF_FAILED(converter->Initialize(bitmap.get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom));
    wil::com_ptr_nothrow<IStream> stream;
    RETURN_IF_FAILED(CreateStreamOnHGlobal(nullptr, TRUE, stream.put()));
    wil::com_ptr_nothrow<IWICBitmapEncoder> encoder;
    RETURN_IF_FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put()));
    RETURN_IF_FAILED(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache));
    wil::com_ptr_nothrow<IWICBitmapFrameEncode> frame;
    RETURN_IF_FAILED(encoder->CreateNewFrame(frame.put(), nullptr));
    RETURN_IF_FAILED(frame->Initialize(nullptr));
    RETURN_IF_FAILED(frame->SetSize(width, height));
    auto format = GUID_WICPixelFormat32bppBGRA;
    RETURN_IF_FAILED(frame->SetPixelFormat(&format));
    if (! IsEqualGUID(format, GUID_WICPixelFormat32bppBGRA))
        return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    RETURN_IF_FAILED(frame->WriteSource(converter.get(), nullptr));
    RETURN_IF_FAILED(frame->Commit());
    RETURN_IF_FAILED(encoder->Commit());
    STATSTG stat{};
    RETURN_IF_FAILED(stream->Stat(&stat, STATFLAG_NONAME));
    if (! stat.cbSize.QuadPart || stat.cbSize.QuadPart > 80u * 1024u * 1024u)
        return capacity;
    const auto size = static_cast<ULONG>(stat.cbSize.QuadPart);
    std::string staged(size, '\0');
    RETURN_IF_FAILED(stream->Seek({}, STREAM_SEEK_SET, nullptr));
    ULONG actual{};
    RETURN_IF_FAILED(stream->Read(staged.data(), size, &actual));
    if (actual != size)
        return HRESULT_FROM_WIN32(ERROR_READ_FAULT);
    bytes.swap(staged);
    return S_OK;
}
} // namespace

HRESULT EncodeDiagramSvg(const DiagramDrawing& diagram, std::string& bytes, const D2D1_COLOR_F& background)
{
    const Failure::Scope scope;
    if (! ValidDiagram(diagram) || ! ValidBackground(background))
        return E_INVALIDARG;
    wil::com_ptr_nothrow<ID2D1Factory> factory;
    diagram.content->GetFactory(factory.put());
    if (! factory)
        return E_INVALIDARG;
    auto staged = std::format("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"{0:.7g}\" height=\"{1:.7g}\" viewBox=\"0 0 {0:.7g} {1:.7g}\">\n",
                              diagram.size.width,
                              diagram.size.height);
    if (background.a > 0.0f)
        staged.append(std::format("<rect width=\"100%\" height=\"100%\" fill=\"#{:02x}{:02x}{:02x}\" fill-opacity=\"{:.6g}\"/>\n",
                                  ColorByte(background.r),
                                  ColorByte(background.g),
                                  ColorByte(background.b),
                                  background.a));
    auto sink = Microsoft::WRL::Make<SvgDiagramSink>(factory.get(), staged);
    if (! sink)
        Failure::FailAllocation();
    RETURN_IF_FAILED(diagram.content->Stream(sink.Get()));
    staged.append("</svg>\n");
    bytes.swap(staged);
    return S_OK;
}

HRESULT EncodeDiagramPng(ID2D1DeviceContext* owner, const DiagramDrawing& diagram, std::string& bytes, const D2D1_COLOR_F& background)
{
    const Failure::Scope scope;
    if (! owner || ! ValidDiagram(diagram) || ! ValidBackground(background))
        return E_INVALIDARG;
    wil::com_ptr_nothrow<ID2D1Device> device;
    owner->GetDevice(device.put());
    if (! device)
        return HRESULT_FROM_WIN32(ERROR_INVALID_STATE);
    wil::com_ptr_nothrow<ID2D1DeviceContext> context;
    RETURN_IF_FAILED(CountedCreateDeviceContext(device, D2D1_DEVICE_CONTEXT_OPTIONS_NONE, context.put()));
    const auto scale  = std::min({2.0f, static_cast<float>(rasterLimit) / diagram.size.width, static_cast<float>(rasterLimit) / diagram.size.height});
    const auto pixels = [&](float dimension) { return static_cast<UINT32>(std::clamp(std::ceil(dimension * scale), 1.0f, static_cast<float>(rasterLimit))); };
    const auto size   = D2D1::SizeU(pixels(diagram.size.width), pixels(diagram.size.height));
    const auto format = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
    auto props        = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, format, 96.0f, 96.0f);
    wil::com_ptr_nothrow<ID2D1Bitmap1> target, readback;
    RETURN_IF_FAILED(CountedCreateBitmap(context, size, nullptr, 0u, &props, target.put()));
    context->SetTarget(target.get());
    context->SetDpi(96.0f, 96.0f);
    HRESULT result{};
    {
        context->BeginDraw();
        const auto end = wil::scope_exit([&]() noexcept { result = context->EndDraw(); });
        context->Clear(background);
        context->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
        context->DrawImage(diagram.content.get());
    }
    context->SetTarget(nullptr);
    RETURN_IF_FAILED(result);
    props.bitmapOptions = D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW;
    RETURN_IF_FAILED(CountedCreateBitmap(context, size, nullptr, 0u, &props, readback.put()));
    RETURN_IF_FAILED(readback->CopyFromBitmap(nullptr, target.get(), nullptr));
    D2D1_MAPPED_RECT mapped{};
    RETURN_IF_FAILED(readback->Map(D2D1_MAP_OPTIONS_READ, &mapped));
    const auto unmap = wil::scope_exit([&]() noexcept { (void)readback->Unmap(); });
    if (mapped.pitch < size.width * 4u || mapped.pitch > 32768u || ! mapped.bits)
        return E_UNEXPECTED;
    return WritePng(size.width, size.height, mapped, bytes);
}
} // namespace DxUi::RichText
