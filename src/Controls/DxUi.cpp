#include <DxUi/Failure.h>

#include "DxUi.CompositionLayers.h"
#include "DxUi.Internal.h"
#include "DxUi.PanelLayoutGlide.h"
#include "DxUi.RenderEffects.h"
#include "DxUi.ScrollMotion.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cwctype>
#include <exception>
#include <limits>
#include <typeinfo>
#include <utility>

#include <UIAutomation.h>
#include <d2d1effects.h>

#include "Support/Diagnostics.h"
#include "Support/LayoutScopes.Tests.Hooks.h"
#include "Support/RetainedCaches.Tests.Hooks.h"
#include "Support/Trace.h"

namespace DxUi
{
namespace
{
constexpr GUID kTransientSurfaceGaussianBlurEffectId = {0x1feb6d69, 0x2fe6, 0x4ac9, {0x8c, 0x58, 0x1d, 0x7f, 0x93, 0xe7, 0xa6, 0xa5}};

[[nodiscard]] wchar_t NormalizeMnemonicChar(wchar_t ch) noexcept
{
    return static_cast<wchar_t>(std::towupper(static_cast<wint_t>(ch)));
}

[[nodiscard]] bool ContinueModalLoopByDefault(void*) noexcept
{
    return true;
}
} // namespace

ModalLoopResult RunModalLoop(HWND hwnd, const ModalLoopOptions& options) noexcept
{
    const ModalLoopContinueCallback shouldContinue = options.shouldContinue ? options.shouldContinue : ContinueModalLoopByDefault;
    const std::wstring_view diagnosticName         = options.diagnosticName.empty() ? std::wstring_view(L"modal") : options.diagnosticName;

    MSG msg{};
    while (shouldContinue(options.context))
    {
        const BOOL getMessageResult = GetMessageW(&msg, nullptr, 0, 0);
        if (getMessageResult == -1)
        {
            const DWORD lastError = GetLastError();
            Debug::Warning(L"DxUi::RunModalLoop: GetMessageW failed for '{0}' (hwnd=0x{1:X}, lastError={2})",
                           diagnosticName,
                           reinterpret_cast<uintptr_t>(hwnd),
                           lastError);
            SetLastError(lastError);
            return ModalLoopResult::GetMessageFailed;
        }

        if (getMessageResult == 0)
        {
            if (options.onQuit)
            {
                options.onQuit(msg.wParam, options.context);
            }
            PostQuitMessage(static_cast<int>(msg.wParam));
            return ModalLoopResult::Quit;
        }

        if (! DispatchAttachedWindowHostKeyboardMessage(msg))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    return ModalLoopResult::Completed;
}

void TransientSurfaceBackdrop::SetCapture(WindowHostBitmapCapture value) noexcept
{
    capture = std::move(value);
    cachedBitmap.reset();
    cachedDevice.reset();
    ReleaseRetainedBlur();
}

void TransientSurfaceBackdrop::Reset() noexcept
{
    capture = {};
    cachedBitmap.reset();
    cachedDevice.reset();
    ReleaseRetainedBlur();
}

void TransientSurfaceBackdrop::ReleaseRetainedBlur() noexcept
{
    cachedClipGeometry.reset();
    cachedClipShape = {};
    cachedBlurredBitmap.reset();
    cachedBlurSource.reset();
    cachedBlurDip = 0.0f;
}

bool TransientSurfaceBackdrop::HasCapture() const noexcept
{
    const Failure::Scope outerFailureScope;
    const uint64_t expectedBytes = static_cast<uint64_t>(capture.widthPx) * static_cast<uint64_t>(capture.heightPx) * 4u;
    return capture.widthPx != 0u && capture.heightPx != 0u && expectedBytes == capture.bgraPixels.size();
}

// Kept for source compatibility (developer's decision of 7 December 2026): DxUi reads no screen pixels any more. The backdrop
// it returns holds no capture, so a surface painted with it blurs the host's own surface, exactly like a surface painted with a
// backdrop that never had a capture; nothing from outside the view (the desktop behind the window) shows through it.
bool CaptureTransientSurfaceBackdrop(const RECT&, TransientSurfaceBackdrop& outBackdrop, std::wstring_view) noexcept
{
    outBackdrop.Reset();
    return true;
}

namespace
{
[[nodiscard]] bool SameRoundedRect(const D2D1_ROUNDED_RECT& a, const D2D1_ROUNDED_RECT& b) noexcept
{
    return a.rect.left == b.rect.left && a.rect.top == b.rect.top && a.rect.right == b.rect.right && a.rect.bottom == b.rect.bottom && a.radiusX == b.radiusX &&
           a.radiusY == b.radiusY;
}

[[nodiscard]] ID2D1Bitmap1* EnsureTransientSurfaceBackdropBitmap(ControlHost& host, TransientSurfaceBackdrop& backdrop) noexcept
{
    if (! backdrop.HasCapture())
    {
        return nullptr;
    }

    ID2D1DeviceContext* const dc = host.GetDeviceContext();
    if (! dc)
    {
        return nullptr;
    }

    wil::com_ptr<ID2D1Device> device;
    dc->GetDevice(device.put());
    if (! device)
    {
        return nullptr;
    }

    float dpiX = 0.0f;
    float dpiY = 0.0f;
    dc->GetDpi(&dpiX, &dpiY);
    if (backdrop.cachedBitmap && backdrop.cachedDevice.get() == device.get())
    {
        float bitmapDpiX = 0.0f;
        float bitmapDpiY = 0.0f;
        backdrop.cachedBitmap->GetDpi(&bitmapDpiX, &bitmapDpiY);
        if (bitmapDpiX == dpiX && bitmapDpiY == dpiY)
            return backdrop.cachedBitmap.get();
    }

    const D2D1_BITMAP_PROPERTIES1 bitmapProperties =
        D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), dpiX, dpiY);
    wil::com_ptr<ID2D1Bitmap1> bitmap;
    const UINT32 pitch = backdrop.capture.widthPx * 4u;
    const HRESULT hr   = CountedCreateBitmap(
        dc, D2D1::SizeU(backdrop.capture.widthPx, backdrop.capture.heightPx), backdrop.capture.bgraPixels.data(), pitch, &bitmapProperties, bitmap.put());
    if (FAILED(hr) || ! bitmap)
    {
        Debug::Warning(L"DxUi::PaintTransientSurface: failed to create backdrop bitmap: 0x{:08X}", hr);
        return nullptr;
    }

    backdrop.cachedDevice = std::move(device);
    backdrop.cachedBitmap = std::move(bitmap);
    return backdrop.cachedBitmap.get();
}

void PaintTransientSurfaceBackdrop(ControlHost& host, const D2D1_RECT_F& surfaceRect, float cornerRadiusDip, TransientSurfaceBackdrop* backdrop) noexcept
{
    const ThemePalette& theme = host.GetTheme();
    const float opacity       = ResolveOverlayBackdropOpacity(theme);
    const float blurDip       = ResolveOverlayBackdropBlurDip(theme);
    if (theme.highContrast || ! backdrop || opacity <= 0.0f || blurDip <= 0.0f)
    {
        return;
    }

    ID2D1DeviceContext* const dc = host.GetDeviceContext();
    ID2D1Bitmap1* const bitmap   = EnsureTransientSurfaceBackdropBitmap(host, *backdrop);
    if (! dc || ! bitmap)
    {
        return;
    }

    const auto shape    = D2D1::RoundedRect(surfaceRect, cornerRadiusDip, cornerRadiusDip);
    const bool uncached = Detail::ArePopupSurfacesUncachedForTest();
    if (uncached || Detail::g_paintVerificationActive)
    {
        // The verifier compares the retained image with the same retained image in a whole frame.
        const bool retained = ! uncached && backdrop->cachedBlurredBitmap && backdrop->cachedBlurSource.get() == bitmap && backdrop->cachedBlurDip == blurDip &&
                              backdrop->cachedClipGeometry && SameRoundedRect(backdrop->cachedClipShape, shape);
        PopupBackdropState reference{};
        if (retained)
            reference = {.clipGeometry  = backdrop->cachedClipGeometry,
                         .clipShape     = backdrop->cachedClipShape,
                         .blurredBitmap = backdrop->cachedBlurredBitmap,
                         .blurSource    = backdrop->cachedBlurSource,
                         .blurDip       = backdrop->cachedBlurDip};
        PaintPopupBackdropLayer(host, *dc, reference, bitmap, surfaceRect, cornerRadiusDip, opacity, blurDip, 0.0f, retained, false);
        return;
    }
    // A capture bitmap made again (a new capture, a new device) takes what was made from the old one with it: the clip
    // belongs to that device's factory, the blurred bitmap to its device and capture.
    if (backdrop->cachedBlurSource.get() != bitmap)
        backdrop->ReleaseRetainedBlur();
    PopupBackdropState state{};
    state.clipGeometry  = std::move(backdrop->cachedClipGeometry);
    state.clipShape     = backdrop->cachedClipShape;
    state.blurredBitmap = std::move(backdrop->cachedBlurredBitmap);
    state.blurSource    = std::move(backdrop->cachedBlurSource);
    state.blurDip       = backdrop->cachedBlurDip;
    // As a popup's backdrop: the clip and the blurred capture are kept, made before the layer is drawn (a verifier's reference
    // paint makes nothing), and every paint draws from them, its first included, so whole and region frames draw the same.
    static_cast<void>(EnsurePopupClipGeometry(*dc, state, shape));
    EnsurePopupBlurredBackdrop(*dc, state, bitmap, blurDip);
    if (state.clipGeometry && SameRoundedRect(state.clipShape, shape))
        PaintPopupBackdropLayer(host, *dc, state, bitmap, surfaceRect, cornerRadiusDip, opacity, blurDip, 0.0f, true, false);
    else
    {
        PopupBackdropState fresh{};
        PaintPopupBackdropLayer(host, *dc, fresh, bitmap, surfaceRect, cornerRadiusDip, opacity, blurDip, 0.0f, false, false);
    }
    backdrop->cachedClipGeometry  = std::move(state.clipGeometry);
    backdrop->cachedClipShape     = state.clipShape;
    backdrop->cachedBlurredBitmap = std::move(state.blurredBitmap);
    backdrop->cachedBlurSource    = bitmap; // everything above was made from this capture's bitmap
    backdrop->cachedBlurDip       = state.blurDip;
}
} // namespace

namespace
{
[[nodiscard]] bool SameColor(const D2D1_COLOR_F& a, const D2D1_COLOR_F& b) noexcept
{
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

[[nodiscard]] bool SameMatrix(const D2D1_MATRIX_3X2_F& a, const D2D1_MATRIX_3X2_F& b) noexcept
{
    return a._11 == b._11 && a._12 == b._12 && a._21 == b._21 && a._22 == b._22 && a._31 == b._31 && a._32 == b._32;
}

[[nodiscard]] bool IsTranslation(const D2D1_MATRIX_3X2_F& m) noexcept
{
    return m._11 == 1.0f && m._12 == 0.0f && m._21 == 0.0f && m._22 == 1.0f;
}

[[nodiscard]] uint64_t PixelBytes(ID2D1Bitmap1* bitmap) noexcept
{
    if (! bitmap)
        return 0u;
    const D2D1_SIZE_U size = bitmap->GetPixelSize();
    return uint64_t(size.width) * size.height * 4u;
}

// A 32-bit premultiplied bitmap the context can draw into, at the context's DPI.
[[nodiscard]] wil::com_ptr<ID2D1Bitmap1> CreatePopupTargetBitmap(ID2D1DeviceContext& dc, UINT32 widthPx, UINT32 heightPx) noexcept
{
    float dpiX = 96.0f;
    float dpiY = 96.0f;
    dc.GetDpi(&dpiX, &dpiY);
    const D2D1_BITMAP_PROPERTIES1 properties =
        D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), dpiX, dpiY);
    wil::com_ptr<ID2D1Bitmap1> bitmap;
    if (FAILED(CountedCreateBitmap(&dc, D2D1::SizeU(widthPx, heightPx), nullptr, 0u, &properties, bitmap.put())))
        return {};
    return bitmap;
}

} // namespace

void NoteClipDependentEffectDraw(ControlHost& host, ID2D1DeviceContext& dc, ID2D1Effect& effect, D2D1_POINT_2F offset) noexcept
{
    D2D1_RECT_F bounds{};
    wil::com_ptr<ID2D1Image> output;
    effect.GetOutput(output.put());
    // Bounds that cannot be read count as the whole view.
    if (! output || FAILED(dc.GetImageLocalBounds(output.get(), &bounds)))
        bounds = D2D1::RectF(-1.0e6f, -1.0e6f, 1.0e6f, 1.0e6f);
    bounds = D2D1::RectF(bounds.left + offset.x, bounds.top + offset.y, bounds.right + offset.x, bounds.bottom + offset.y);
    D2D1_MATRIX_3X2_F transform{};
    dc.GetTransform(&transform);
    PaintExtentAccess::NoteClipDependentDraw(host, PaintExtentAccess::DipWorld(host, transform), bounds);
}

namespace
{
// The capture's blur, made for one draw (the code before W2.4, and every popup not on the target's pixel grid).
[[nodiscard]] wil::com_ptr<ID2D1Effect> CreatePopupBlurEffect(ID2D1DeviceContext& dc, ID2D1Bitmap1* source, float blurDip) noexcept
{
    wil::com_ptr<ID2D1Effect> effect;
    if (FAILED(CountedCreateEffect(&dc, kTransientSurfaceGaussianBlurEffectId, effect.put())) || ! effect)
        return {};
    effect->SetInput(0u, source);
    effect->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, blurDip);
    effect->SetValue(D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION, D2D1_GAUSSIANBLUR_OPTIMIZATION_BALANCED);
    effect->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_HARD);
    return effect;
}
} // namespace

uint64_t PopupResourceCreations() noexcept
{
    const auto& r = Detail::Work().resources;
    return r.effect.created + r.commandList.created + r.layer.created + r.geometry.created + r.gradientStops.created + r.brush.created + r.bitmap.created +
           r.deviceContext.created;
}

bool EnsurePopupClipGeometry(ID2D1DeviceContext& dc, PopupBackdropState& state, const D2D1_ROUNDED_RECT& shape) noexcept
{
    if (state.clipGeometry && SameRoundedRect(state.clipShape, shape))
        return true;
    state.clipGeometry.reset();
    wil::com_ptr<ID2D1Factory> factory;
    dc.GetFactory(factory.put());
    if (! factory || FAILED(CountedCreateRoundedRectangleGeometry(factory, shape, state.clipGeometry.put())) || ! state.clipGeometry)
    {
        state.clipGeometry.reset();
        return false;
    }
    state.clipShape = shape;
    return true;
}
// The capture blurred once into a bitmap of its size, made on the frame's context before the surface draws and drawn at the
// popup's position in every paint. Direct2D's blur result depends on the paint clip, so a blur drawn for each paint differs
// between a whole frame and a frame that repaints a region; the kept result is the same in both (developer's decision of 25
// November 2026, W2.4). Never made in a verifier's reference paint.
void EnsurePopupBlurredBackdrop(ID2D1DeviceContext& dc, PopupBackdropState& state, ID2D1Bitmap1* source, float blurDip) noexcept
{
    if (Detail::g_paintVerificationActive)
        return;
    float dpiX = 96.0f;
    float dpiY = 96.0f;
    dc.GetDpi(&dpiX, &dpiY);
    float blurredDpiX = 0.0f;
    float blurredDpiY = 0.0f;
    if (state.blurredBitmap)
        state.blurredBitmap->GetDpi(&blurredDpiX, &blurredDpiY);
    if (state.blurredBitmap && state.blurSource.get() == source && state.blurDip == blurDip && blurredDpiX == dpiX && blurredDpiY == dpiY)
        return;
    state.blurredBitmap.reset();
    state.blurSource.reset();
    const D2D1_SIZE_U sourcePx        = source->GetPixelSize();
    wil::com_ptr<ID2D1Effect> blur    = CreatePopupBlurEffect(dc, source, blurDip);
    wil::com_ptr<ID2D1Bitmap1> bitmap = blur ? CreatePopupTargetBitmap(dc, sourcePx.width, sourcePx.height) : nullptr;
    if (! bitmap)
        return;
    const D2D1_SIZE_F sourceSize = source->GetSize();
    const D2D1_RECT_F sourceRect = D2D1::RectF(0.0f, 0.0f, sourceSize.width, sourceSize.height);
    wil::com_ptr<ID2D1Image> previousTarget;
    dc.GetTarget(previousTarget.put());
    D2D1_MATRIX_3X2_F transform{};
    dc.GetTransform(&transform);
    dc.SetTarget(bitmap.get());
    dc.SetTransform(D2D1::Matrix3x2F::Identity());
    dc.Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
    dc.DrawImage(blur.get(), nullptr, &sourceRect, D2D1_INTERPOLATION_MODE_LINEAR, D2D1_COMPOSITE_MODE_SOURCE_OVER);
    ++Detail::Work().popups.backdropBlurPasses;
    dc.SetTransform(transform);
    dc.SetTarget(previousTarget.get());
    state.blurredBitmap = std::move(bitmap);
    state.blurSource    = source;
    state.blurDip       = blurDip;
}
// The blurred backdrop inside its rounded layer (ComboBox list, menu popup, transient surface). `retain` false is the code
// before W2.4: geometry and effect made for this paint and (createLayer) a created layer. Retained: the clip geometry and the
// blur's result, a bitmap EnsurePopupBlurredBackdrop made once, which every paint draws: 0 blur passes per steady frame. A
// paint that finds no current blurred bitmap (its source or radius changed, or it could not be made) blurs for this paint.
void PaintPopupBackdropLayer(ControlHost& host,
                             ID2D1DeviceContext& dc,
                             PopupBackdropState& state,
                             ID2D1Bitmap1* source,
                             const D2D1_RECT_F& rect,
                             float cornerRadiusDip,
                             float opacity,
                             float blurDip,
                             float detailOpacity,
                             bool retain,
                             bool createLayer) noexcept
{
    if (! EnsurePopupClipGeometry(dc, state, D2D1::RoundedRect(rect, cornerRadiusDip, cornerRadiusDip)))
        return;
    // Retained: the blurred bitmap (EnsurePopupBlurredBackdrop). The per-paint code blurs for this paint.
    ID2D1Bitmap1* const blurred = retain && state.blurSource.get() == source && state.blurDip == blurDip ? state.blurredBitmap.get() : nullptr;
    wil::com_ptr<ID2D1Effect> blur;
    if (! blurred)
    {
        blur = CreatePopupBlurEffect(dc, source, blurDip);
        if (! blur)
            return;
    }
    wil::com_ptr<ID2D1Layer> layer;
    if (createLayer && (FAILED(CountedCreateLayer(&dc, layer.put())) || ! layer))
        return;
    const D2D1_SIZE_F sourceSize                 = source->GetSize();
    const D2D1_RECT_F sourceRect                 = D2D1::RectF(0.0f, 0.0f, sourceSize.width, sourceSize.height);
    const D2D1_POINT_2F targetOffset             = D2D1::Point2F(rect.left, rect.top);
    const D2D1_LAYER_PARAMETERS1 layerParameters = D2D1::LayerParameters1(rect,
                                                                          state.clipGeometry.get(),
                                                                          D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                                                          D2D1::Matrix3x2F::Identity(),
                                                                          std::clamp(opacity, 0.0f, 1.0f),
                                                                          nullptr,
                                                                          D2D1_LAYER_OPTIONS1_NONE);
    const CountedPaintLayer pushed(host, dc, layerParameters, layer.get());
    if (blurred)
    {
        dc.DrawImage(blurred, &targetOffset, nullptr, D2D1_INTERPOLATION_MODE_LINEAR, D2D1_COMPOSITE_MODE_SOURCE_OVER);
    }
    else
    {
        // A blur drawn for this paint depends on the paint clip (W4.9).
        NoteClipDependentEffectDraw(host, dc, *blur.get(), targetOffset);
        dc.DrawImage(blur.get(), &targetOffset, &sourceRect, D2D1_INTERPOLATION_MODE_LINEAR, D2D1_COMPOSITE_MODE_SOURCE_OVER);
        ++Detail::Work().popups.backdropBlurPasses;
    }
    if (detailOpacity > 0.0f)
    {
        dc.DrawBitmap(source, rect, std::clamp(detailOpacity, 0.0f, 1.0f), D2D1_INTERPOLATION_MODE_LINEAR);
    }
}

// ---- Overlay backdrops over the view's own surface (W5.12) ------------------------------------------------------------

void Detail::SurfaceBackdropCacheDeleter::operator()(SurfaceBackdropCache* cache) const noexcept
{
    delete cache;
}

size_t SurfaceBackdropCache::Entries() const noexcept
{
    const auto present = [](const auto& object) noexcept { return object ? size_t{1u} : size_t{0u}; };
    size_t entries     = present(context) + present(copy) + present(padding) + present(input) + present(blurred) + present(crop) + present(blur);
    for (const auto& level : levels)
        entries += present(level);
    return entries;
}

uint64_t SurfaceBackdropCache::ResidentBytes() const noexcept
{
    uint64_t bytes = PixelBytes(copy.get()) + PixelBytes(padding.get()) + PixelBytes(input.get()) + PixelBytes(blurred.get());
    for (const auto& level : levels)
        bytes += PixelBytes(level.get());
    return bytes;
}

namespace
{
// Defined with the paint region below.
[[nodiscard]] bool IsEmptyExtent(const D2D1_RECT_F& rect) noexcept;
[[nodiscard]] bool IsFiniteExtent(const D2D1_RECT_F& rect) noexcept;
[[nodiscard]] D2D1_RECT_F TransformBox(const D2D1_MATRIX_3X2_F& transform, const D2D1_RECT_F& rect) noexcept;

constexpr GUID kSurfaceBackdropCropEffectId = {0xE23F7110, 0x0E9A, 0x4324, {0xAF, 0x47, 0x6A, 0x2C, 0x0C, 0x46, 0xF3, 0x5B}};

[[nodiscard]] bool BackdropMeets(const RECT& a, const RECT& b) noexcept
{
    return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
}

[[nodiscard]] bool BackdropEncloses(const RECT& outer, const RECT& inner) noexcept
{
    return outer.left <= inner.left && outer.top <= inner.top && outer.right >= inner.right && outer.bottom >= inner.bottom;
}

// Scratch bitmaps have power-of-two sides: the GPU samples a bitmap through coordinates divided by its size, and only a
// power-of-two size keeps every half-pixel position exact, so a linear sample at exactly half scale weighs its four pixels
// exactly 1/4 wherever the block lies in the bitmap and whatever the bitmap's size. Without it, two pyramids holding the same
// pixels at different places (a region frame's and a whole frame's) differed by a level.
[[nodiscard]] UINT32 BackdropSide(LONG length) noexcept
{
    return std::bit_ceil(UINT32((std::max)(length, 1L)));
}

// The bytes of the scratch that holds `rect` (power-of-two sides).
[[nodiscard]] uint64_t BackdropBytes(const RECT& rect) noexcept
{
    return uint64_t(BackdropSide(rect.right - rect.left)) * uint64_t(BackdropSide(rect.bottom - rect.top)) * 4u;
}

[[nodiscard]] LONG CeilDiv(LONG value, LONG divisor) noexcept
{
    return (value + divisor - 1) / divisor;
}

// A scratch bitmap of the cache's (96 DPI, so a DIP is a pixel) at least `width` by `height`, with power-of-two sides (see
// BackdropSide), kept while it is large enough. Never more than `maxBytes`: a request over it is refused (nullptr, the pane is
// the Solid surface), and a bitmap that grows takes the larger of what it held and what is asked only while that stays within
// `maxBytes`, else exactly what is asked (review M3: a landscape copy then a portrait one never makes their square).
[[nodiscard]] ID2D1Bitmap1* EnsureBackdropScratch(ID2D1DeviceContext& context,
                                                  wil::com_ptr<ID2D1Bitmap1>& bitmap,
                                                  UINT32 width,
                                                  UINT32 height,
                                                  D2D1_BITMAP_OPTIONS options,
                                                  DXGI_FORMAT format,
                                                  D2D1_ALPHA_MODE alpha,
                                                  uint64_t maxBytes) noexcept
{
    width  = BackdropSide(LONG(width));
    height = BackdropSide(LONG(height));
    if (uint64_t(width) * height * 4u > maxBytes)
        return nullptr;
    if (bitmap)
    {
        const D2D1_SIZE_U size              = bitmap->GetPixelSize();
        const D2D1_PIXEL_FORMAT pixelFormat = bitmap->GetPixelFormat();
        if (size.width >= width && size.height >= height && pixelFormat.format == format && pixelFormat.alphaMode == alpha)
            return bitmap.get();
        // Grows to the larger of what it held and what is asked, so alternating sizes do not make it again and again, unless
        // that exceeds the bound.
        const UINT32 grownWidth = (std::max)(width, size.width), grownHeight = (std::max)(height, size.height);
        if (uint64_t(grownWidth) * grownHeight * 4u <= maxBytes)
        {
            width  = grownWidth;
            height = grownHeight;
        }
        bitmap.reset();
    }
    const D2D1_BITMAP_PROPERTIES1 properties = D2D1::BitmapProperties1(options, D2D1::PixelFormat(format, alpha), 96.0f, 96.0f);
    if (FAILED(CountedCreateBitmap(&context, D2D1::SizeU((std::max)(width, 1u), (std::max)(height, 1u)), nullptr, 0u, &properties, bitmap.put())))
        bitmap.reset();
    return bitmap.get();
}

// The cache for the frame's context `dc`, made or made again on its device.
[[nodiscard]] SurfaceBackdropCache* EnsureSurfaceBackdropCache(std::unique_ptr<SurfaceBackdropCache, Detail::SurfaceBackdropCacheDeleter>& owner,
                                                               ID2D1DeviceContext& dc) noexcept
{
    wil::com_ptr<ID2D1Device> device;
    dc.GetDevice(device.put());
    if (! device)
        return nullptr;
    if (owner && owner->device.get() == device.get() && owner->frameContext == &dc && owner->context)
        return owner.get();
    if (! owner)
    {
        try
        {
            owner.reset(new SurfaceBackdropCache());
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation(sizeof(SurfaceBackdropCache));
        }
    }
    else
    {
        // Another device or context: everything made on the old one goes.
        SurfaceBackdropCache& stale = *owner;
        stale.context.reset();
        stale.copy.reset();
        stale.padding.reset();
        for (auto& level : stale.levels)
            level.reset();
        stale.input.reset();
        stale.blurred.reset();
        stale.crop.reset();
        stale.blur.reset();
    }
    SurfaceBackdropCache& cache = *owner;
    cache.device                = std::move(device);
    cache.frameContext          = &dc;
    if (FAILED(CountedCreateDeviceContext(cache.device, D2D1_DEVICE_CONTEXT_OPTIONS_NONE, cache.context.put())) || ! cache.context)
    {
        cache.context.reset();
        return nullptr;
    }
    return &cache;
}

thread_local bool t_surfaceBackdropCopyFails         = false; // Detail::SetSurfaceBackdropCopyFailureForTest
thread_local bool t_surfaceBackdropPaddingRunRefused = false; // Detail::SetSurfaceBackdropPaddingRunRefusedForTest

// Copies `regionPx` (one pane's read extent) of the frame's target to the origin of the copy and downsamples it `levelCount`
// times by half into the cache's levels.
[[nodiscard]] bool BuildBackdropPyramid(SurfaceBackdropCache& cache, ID2D1DeviceContext& dc, const RECT& regionPx, uint32_t factor) noexcept
{
    if (t_surfaceBackdropCopyFails) [[unlikely]]
        return false;
    wil::com_ptr<ID2D1Image> targetImage;
    dc.GetTarget(targetImage.put());
    wil::com_ptr<ID2D1Bitmap1> target = targetImage.try_query<ID2D1Bitmap1>();
    if (! target)
        return false;
    const D2D1_PIXEL_FORMAT targetFormat = target->GetPixelFormat();
    const UINT32 copiedWidth             = UINT32(regionPx.right - regionPx.left);
    const UINT32 copiedHeight            = UINT32(regionPx.bottom - regionPx.top);
    // Every level is exactly half the one above it, in whole pixels: the region a level halves is padded to the factor with
    // copies of its edge pixels (a region clamped to the view's edge otherwise drew a level at a fractional size, which Direct2D
    // draws through its antialiased path and which differed by a level from a pyramid of the same pixels at whole sizes).
    const UINT32 width          = UINT32(CeilDiv(LONG(copiedWidth), LONG(factor)) * LONG(factor));
    const UINT32 height         = UINT32(CeilDiv(LONG(copiedHeight), LONG(factor)) * LONG(factor));
    ID2D1DeviceContext& context = *cache.context;
    ID2D1Bitmap1* const copy    = EnsureBackdropScratch(
        context, cache.copy, width, height, D2D1_BITMAP_OPTIONS_TARGET, targetFormat.format, targetFormat.alphaMode, SurfaceBackdropCache::kMaxCopyBytes);
    if (! copy)
        return false;
    // What the frame drew so far reaches the target before it is read.
    static_cast<void>(dc.Flush());
    const D2D1_POINT_2U origin = D2D1::Point2U(0u, 0u);
    const D2D1_RECT_U source   = D2D1::RectU(UINT32(regionPx.left), UINT32(regionPx.top), UINT32(regionPx.right), UINT32(regionPx.bottom));
    if (FAILED(copy->CopyFromBitmap(&origin, target.get(), &source)))
        return false;
    // The padding (at most factor - 1 columns and rows, at the view's right and bottom edges) repeats the edge pixels: transparent
    // padding read as opaque black on a target that ignores alpha and darkened the blur there (review L3). Each copy command counts
    // popups.backdropPaddingCopies. Every padding column and row is one copy of the view's edge column or row; the corner block
    // (padded at both edges) repeats the corner pixel, which the padded columns already hold in the copy's last copied row: that
    // run is copied once into the padding scratch, then from it once per corner row (review N8: a copy per corner pixel was up to
    // 49 commands at a factor of 8; a bitmap is never copied onto itself). Without the scratch, the corner is copied pixel by pixel.
    auto& popups = Detail::Work().popups;
    for (UINT32 x = copiedWidth; x < width; ++x)
    {
        ++popups.backdropPaddingCopies;
        const D2D1_POINT_2U at = D2D1::Point2U(x, 0u);
        const D2D1_RECT_U edge = D2D1::RectU(UINT32(regionPx.right) - 1u, UINT32(regionPx.top), UINT32(regionPx.right), UINT32(regionPx.bottom));
        if (FAILED(copy->CopyFromBitmap(&at, target.get(), &edge)))
            return false;
    }
    ID2D1Bitmap1* run = nullptr;
    if (copiedWidth < width && copiedHeight < height && ! t_surfaceBackdropPaddingRunRefused)
    {
        run                       = EnsureBackdropScratch(context,
                                                          cache.padding,
                                                          width - copiedWidth,
                                                          1u,
                                                          D2D1_BITMAP_OPTIONS_NONE,
                                                          targetFormat.format,
                                                          targetFormat.alphaMode,
                                                          SurfaceBackdropCache::kMaxPaddingBytes);
        const D2D1_POINT_2U at    = D2D1::Point2U(0u, 0u);
        const D2D1_RECT_U lastRow = D2D1::RectU(copiedWidth, copiedHeight - 1u, width, copiedHeight);
        if (run)
        {
            ++popups.backdropPaddingCopies;
            if (FAILED(run->CopyFromBitmap(&at, copy, &lastRow)))
                run = nullptr;
        }
    }
    for (UINT32 y = copiedHeight; y < height; ++y)
    {
        ++popups.backdropPaddingCopies;
        const D2D1_POINT_2U at = D2D1::Point2U(0u, y);
        const D2D1_RECT_U edge = D2D1::RectU(UINT32(regionPx.left), UINT32(regionPx.bottom) - 1u, UINT32(regionPx.right), UINT32(regionPx.bottom));
        if (FAILED(copy->CopyFromBitmap(&at, target.get(), &edge)))
            return false;
        if (run)
        {
            ++popups.backdropPaddingCopies;
            const D2D1_POINT_2U corner = D2D1::Point2U(copiedWidth, y);
            const D2D1_RECT_U pixels   = D2D1::RectU(0u, 0u, width - copiedWidth, 1u);
            if (FAILED(copy->CopyFromBitmap(&corner, run, &pixels)))
                return false;
            continue;
        }
        for (UINT32 x = copiedWidth; x < width; ++x)
        {
            ++popups.backdropPaddingCopies;
            const D2D1_POINT_2U corner = D2D1::Point2U(x, y);
            const D2D1_RECT_U pixel = D2D1::RectU(UINT32(regionPx.right) - 1u, UINT32(regionPx.bottom) - 1u, UINT32(regionPx.right), UINT32(regionPx.bottom));
            if (FAILED(copy->CopyFromBitmap(&corner, target.get(), &pixel)))
                return false;
        }
    }
    ++popups.backdropPyramidBuilds;
    popups.backdropPyramidPixels += uint64_t(copiedWidth) * copiedHeight;

    // Each level halves the one above it: at exactly half scale, linear filtering averages each 2x2 block, and the region starts
    // on the factor's grid, so a level pixel depends on its block alone, whatever else the region holds.
    std::array<LONG, SurfaceBackdropCache::kMaxLevels + 1u> widths{{LONG(width)}}, heights{{LONG(height)}};
    uint32_t levelCount = 0u;
    for (uint32_t step = 2u; step <= factor; step *= 2u, ++levelCount)
    {
        widths[levelCount + 1u]  = CeilDiv(widths[levelCount], 2);
        heights[levelCount + 1u] = CeilDiv(heights[levelCount], 2);
        if (! EnsureBackdropScratch(context,
                                    cache.levels[levelCount],
                                    UINT32(widths[levelCount + 1u]),
                                    UINT32(heights[levelCount + 1u]),
                                    D2D1_BITMAP_OPTIONS_TARGET,
                                    DXGI_FORMAT_B8G8R8A8_UNORM,
                                    D2D1_ALPHA_MODE_PREMULTIPLIED,
                                    SurfaceBackdropCache::kMaxCopyBytes >> (2u * (levelCount + 1u))))
            return false;
    }
    if (levelCount > 0u)
    {
        context.SetTarget(cache.levels[0].get());
        context.BeginDraw();
        context.SetTransform(D2D1::Matrix3x2F::Identity());
        ID2D1Bitmap1* above = copy;
        for (uint32_t level = 0u; level < levelCount; ++level)
        {
            ID2D1Bitmap1* const bitmap = cache.levels[level].get();
            context.SetTarget(bitmap);
            context.Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
            context.DrawBitmap(above,
                               D2D1::RectF(0.0f, 0.0f, float(widths[level]) * 0.5f, float(heights[level]) * 0.5f),
                               1.0f,
                               D2D1_INTERPOLATION_MODE_LINEAR,
                               D2D1::RectF(0.0f, 0.0f, float(widths[level]), float(heights[level])));
            above = bitmap;
        }
        const HRESULT hr = context.EndDraw();
        context.SetTarget(nullptr);
        if (FAILED(hr))
            return false;
    }
    return true;
}

// Blurs the pyramid's smallest level (the pane's read extent, at the origin of the level) cropped to the extent, into the cache's
// blurred scratch.
[[nodiscard]] bool BlurBackdropPane(SurfaceBackdropCache& cache, const SurfaceBackdropPane& pane, float sigmaLevel) noexcept
{
    ID2D1DeviceContext& context = *cache.context;
    const LONG factor           = LONG(pane.factor);
    ID2D1Bitmap1* const level   = factor > 1 ? cache.levels[size_t(std::countr_zero(uint32_t(factor))) - 1u].get() : cache.copy.get();
    if (! level)
        return false;
    const LONG right        = CeilDiv(pane.extentPx.right - pane.extentPx.left, factor);
    const LONG bottom       = CeilDiv(pane.extentPx.bottom - pane.extentPx.top, factor);
    const UINT32 inputWidth = UINT32(right), inputHeight = UINT32(bottom);
    // The blur reads the extent's level pixels copied exactly (CopyFromBitmap) to the origin of a scratch of its own, `input`,
    // with a hard-border crop at the extent's size: what else `input` holds (it is grow-only, so its size depends on earlier
    // panes) is never read. Its size, which depends on that history, stays a power of two on each side (BackdropSide); the pane's
    // picture equals one made in a fresh cache only because that keeps Direct2D's sampling of it exact whatever the size is (review
    // N10: shown by the region-against-whole and verifier tests, not by Direct2D's documentation; the parity script
    // "combo-popup-acrylic" differed by a level of alpha when the Gaussian read the level at an offset from a bitmap whose size
    // depended on what the pyramid had copied).
    const D2D1_PIXEL_FORMAT levelFormat = level->GetPixelFormat();
    ID2D1Bitmap1* const input           = EnsureBackdropScratch(context,
                                                                cache.input,
                                                                inputWidth,
                                                                inputHeight,
                                                                D2D1_BITMAP_OPTIONS_NONE,
                                                                levelFormat.format,
                                                                levelFormat.alphaMode,
                                                                SurfaceBackdropCache::kMaxPaneBytes);
    if (! input)
        return false;
    const D2D1_POINT_2U inputOrigin = D2D1::Point2U(0u, 0u);
    const D2D1_RECT_U levelSource   = D2D1::RectU(0u, 0u, inputWidth, inputHeight);
    if (FAILED(input->CopyFromBitmap(&inputOrigin, level, &levelSource)))
        return false;
    ID2D1Bitmap1* const blurred = EnsureBackdropScratch(context,
                                                        cache.blurred,
                                                        inputWidth,
                                                        inputHeight,
                                                        D2D1_BITMAP_OPTIONS_TARGET,
                                                        DXGI_FORMAT_B8G8R8A8_UNORM,
                                                        D2D1_ALPHA_MODE_PREMULTIPLIED,
                                                        SurfaceBackdropCache::kMaxPaneBytes);
    if (! blurred)
        return false;
    if (! cache.crop && FAILED(CountedCreateEffect(&context, kSurfaceBackdropCropEffectId, cache.crop.put())))
        cache.crop.reset();
    if (! cache.blur && FAILED(CountedCreateEffect(&context, kTransientSurfaceGaussianBlurEffectId, cache.blur.put())))
        cache.blur.reset();
    if (! cache.crop || ! cache.blur)
        return false;
    // Only the extent's own pixels: what else the level holds never reaches the result.
    cache.crop->SetInput(0u, input);
    cache.crop->SetValue(D2D1_CROP_PROP_RECT, D2D1::Vector4F(0.0f, 0.0f, float(inputWidth), float(inputHeight)));
    cache.crop->SetValue(D2D1_CROP_PROP_BORDER_MODE, D2D1_BORDER_MODE_HARD);
    cache.blur->SetInputEffect(0u, cache.crop.get());
    cache.blur->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, sigmaLevel);
    cache.blur->SetValue(D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION, D2D1_GAUSSIANBLUR_OPTIMIZATION_QUALITY);
    cache.blur->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_HARD);
    context.SetTarget(blurred);
    context.BeginDraw();
    context.SetTransform(D2D1::Matrix3x2F::Identity());
    context.Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
    const D2D1_POINT_2F offset = D2D1::Point2F(0.0f, 0.0f);
    const D2D1_RECT_F output   = D2D1::RectF(0.0f, 0.0f, float(inputWidth), float(inputHeight));
    context.DrawImage(cache.blur.get(), &offset, &output, D2D1_INTERPOLATION_MODE_LINEAR, D2D1_COMPOSITE_MODE_SOURCE_OVER);
    const HRESULT hr = context.EndDraw();
    context.SetTarget(nullptr);
    // Let go of the level, so a later build may write it while this pane's blur stays.
    cache.crop->SetInput(0u, nullptr);
    if (FAILED(hr))
        return false;
    ++Detail::Work().popups.backdropSurfaceBlurs;
    return true;
}

// A pane asked for the scratch over `extentPx` (reviews N6 and N7): kept among the shown extents until a pass paints over it.
void NoteShownExtent(SurfaceBackdropCache& cache, const RECT& extentPx) noexcept
{
    for (size_t index = 0u; index < cache.shownCount; ++index)
        if (BackdropEncloses(cache.shownPx[index], extentPx))
            return;
    if (cache.shownCount < SurfaceBackdropCache::kMaxShownExtents)
    {
        cache.shownPx[cache.shownCount++] = extentPx;
        return;
    }
    RECT& last = cache.shownPx[SurfaceBackdropCache::kMaxShownExtents - 1u];
    last       = RECT{(std::min)(last.left, extentPx.left),
                      (std::min)(last.top, extentPx.top),
                      (std::max)(last.right, extentPx.right),
                      (std::max)(last.bottom, extentPx.bottom)};
}
} // namespace

void SurfaceBackdropAccess::Prepare(ControlHost& host, ID2D1DeviceContext& dc, const D2D1_RECT_F& rect, float blurDip, SurfaceBackdropPane& pane) noexcept
{
    pane = SurfaceBackdropPane{};
    // High Contrast draws the solid themed fill: nothing behind a surface shows through it.
    if (host.GetTheme().highContrast || ! (blurDip > 0.0f) || host._widthPx == 0u || host._heightPx == 0u)
        return;
    // W5.9: a compositor layer that paints this pane cannot read the main surface beneath it, and refuses its subtree.
    CompositionLayersAccess::NoteBackdropPane(host);
    // A layer the library pushed, open on the target, keeps what was drawn inside it out of the target until it closes, so a
    // copy would miss it: the pane is the Solid surface (reviews M4 and N2; a layer pushed by application code is not seen).
    if (host._paintLayersOpen != 0u)
        return;
    // Only the host's own surface of this pass is read: on another target (a page snapshot, an application's off-screen bitmap)
    // the pane is the Solid surface (review N2). The targets are compared, not their sizes.
    {
        wil::com_ptr<ID2D1Image> target;
        dc.GetTarget(target.put());
        if (! target || target.get() != host._surfaceBackdropPassTarget)
            return;
    }
    D2D1_MATRIX_3X2_F transform{};
    dc.GetTransform(&transform);
    const float scale     = PaintExtentAccess::PixelScale(host);
    const D2D1_RECT_F box = TransformBox(transform, rect);
    if (! IsFiniteExtent(box) || IsEmptyExtent(box))
        return;
    // The blur follows the pane's transform (W5.3): its radius scales with the transform's area scale.
    const float areaScale = std::sqrt(std::abs(transform._11 * transform._22 - transform._12 * transform._21));
    const float sigmaPx   = blurDip * scale * (areaScale > 0.0f ? areaScale : 1.0f);
    uint32_t factor       = 1u;
    while (factor < (1u << SurfaceBackdropCache::kMaxLevels) && sigmaPx / float(factor * 2u) >= 2.0f)
        factor *= 2u;
    const float sigmaLevel = sigmaPx / float(factor);
    // Direct2D's Gaussian reaches three deviations; two more level pixels cover the halving and the scaling back up.
    const LONG reachPx = (LONG(std::ceil(3.0f * sigmaLevel)) + 2) * LONG(factor);
    const LONG f       = LONG(factor);
    const LONG width = LONG(host._widthPx), height = LONG(host._heightPx);
    const auto floorTo = [f](LONG value) noexcept { return value >= 0 ? (value / f) * f : -(((-value) + f - 1) / f) * f; };
    const auto ceilTo  = [f](LONG value) noexcept { return value >= 0 ? ((value + f - 1) / f) * f : -((-value) / f) * f; };
    pane.panePx =
        RECT{LONG(std::floor(box.left * scale)), LONG(std::floor(box.top * scale)), LONG(std::ceil(box.right * scale)), LONG(std::ceil(box.bottom * scale))};
    pane.extentPx = RECT{(std::max)(floorTo(pane.panePx.left - reachPx), 0L),
                         (std::max)(floorTo(pane.panePx.top - reachPx), 0L),
                         (std::min)(ceilTo(pane.panePx.right + reachPx), width),
                         (std::min)(ceilTo(pane.panePx.bottom + reachPx), height)};
    pane.factor   = factor;
    if (pane.extentPx.right <= pane.extentPx.left || pane.extentPx.bottom <= pane.extentPx.top)
        return;
    // The read extent is a clip-dependent drawing: a region rectangle that meets it grows to it, one that cuts it makes the frame
    // repaint whole (W4.9).
    const float toDip = 1.0f / scale;
    PaintExtentAccess::NoteClipDependentDraw(
        host,
        D2D1::Matrix3x2F::Identity(),
        D2D1::RectF(
            float(pane.extentPx.left) * toDip, float(pane.extentPx.top) * toDip, float(pane.extentPx.right) * toDip, float(pane.extentPx.bottom) * toDip));
    if (BackdropBytes(pane.extentPx) > SurfaceBackdropCache::kMaxCopyBytes)
        return;
    // In the frame verifier's reference paint this is a cache of the reference paint's own, made here and released at its end
    // (PaintExtentAccess::VerificationScope; reviews N4 and N5): the frame's cache is neither read nor written.
    SurfaceBackdropCache* const cache = EnsureSurfaceBackdropCache(host._surfaceBackdropCache, dc);
    if (! cache)
        return;
    NoteShownExtent(*cache, pane.extentPx);
    // A region rectangle reads only what it repainted. One that does not meet the pane's read extent repaints none of the pane's
    // pixels: the pane keeps its material and draws no blur (review N3). One that meets the extent only in part cut the
    // clip-dependent drawing noted above, so the frame repaints whole after this pass (W4.9, the "cut" of the window and
    // embedded hosts' region loops): in this pass, which the whole repaint covers, the pane is the Solid surface.
    if (host._paintAreaBounded && ! BackdropEncloses(host._paintAreaPx, pane.extentPx))
    {
        if (! BackdropMeets(host._paintAreaPx, pane.extentPx))
            pane.state = SurfaceBackdropPaneState::OutsidePass;
        return;
    }
    // The pane copies its own read extent, at its own paint: never a copy made for another pane (review N1), whose content may
    // since have been drawn over by a control whose paint is still open.
    if (! BuildBackdropPyramid(*cache, dc, pane.extentPx, factor))
        return;
    if (BlurBackdropPane(*cache, pane, sigmaLevel))
        pane.state = SurfaceBackdropPaneState::Ready;
}

void SurfaceBackdropAccess::Draw(ControlHost& host,
                                 ID2D1DeviceContext& dc,
                                 PopupBackdropState& clip,
                                 const SurfaceBackdropPane& pane,
                                 const D2D1_RECT_F& rect,
                                 float cornerRadiusDip,
                                 float opacity) noexcept
{
    SurfaceBackdropCache* const cache = host._surfaceBackdropCache.get();
    if (! pane.Ready() || ! cache || ! cache->blurred || ! (opacity > 0.0f))
        return;
    if (! EnsurePopupClipGeometry(dc, clip, D2D1::RoundedRect(rect, cornerRadiusDip, cornerRadiusDip)))
        return;
    const D2D1_LAYER_PARAMETERS1 layerParameters = D2D1::LayerParameters1(rect,
                                                                          clip.clipGeometry.get(),
                                                                          D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                                                          D2D1::Matrix3x2F::Identity(),
                                                                          std::clamp(opacity, 0.0f, 1.0f),
                                                                          nullptr,
                                                                          D2D1_LAYER_OPTIONS1_NONE);
    {
        const CountedPaintLayer pushed(host, dc, layerParameters, nullptr);
        D2D1_MATRIX_3X2_F transform{};
        dc.GetTransform(&transform);
        dc.SetTransform(D2D1::Matrix3x2F::Identity());
        // The blur lies on the view's pixel grid: drawn back at the extent's place, scaled up by the factor.
        const float toDip         = 1.0f / PaintExtentAccess::PixelScale(host);
        const float factor        = float(pane.factor);
        const float levelWidth    = std::ceil(float(pane.extentPx.right - pane.extentPx.left) / factor);
        const float levelHeight   = std::ceil(float(pane.extentPx.bottom - pane.extentPx.top) / factor);
        const D2D1_RECT_F destDip = D2D1::RectF(float(pane.extentPx.left) * toDip,
                                                float(pane.extentPx.top) * toDip,
                                                (float(pane.extentPx.left) + levelWidth * factor) * toDip,
                                                (float(pane.extentPx.top) + levelHeight * factor) * toDip);
        dc.DrawBitmap(cache->blurred.get(), destDip, 1.0f, D2D1_INTERPOLATION_MODE_LINEAR, D2D1::RectF(0.0f, 0.0f, levelWidth, levelHeight));
        dc.SetTransform(transform);
    }
    // The scratch is drawn before the next pane's blur writes it again.
    static_cast<void>(dc.Flush());
}

void SurfaceBackdropAccess::EndFrame(ControlHost& host) noexcept
{
    SurfaceBackdropCache* const cache = host._surfaceBackdropCache.get();
    if (! cache || Detail::g_paintVerificationActive)
        return;
    // Every pane that asked was painted over by a pass of this frame or an earlier one without asking again: nothing shows a
    // backdrop any more (reviews L1 and N6). A pane culled by region frames elsewhere keeps the scratch (review N7).
    if (cache->shownCount == 0u)
        host._surfaceBackdropCache.reset();
}

void SurfaceBackdropAccess::Release(ControlHost& host) noexcept
{
    host._surfaceBackdropCache.reset();
}

void SurfaceBackdropAccess::BeginPass(ControlHost& host) noexcept
{
    host._surfaceBackdropPassTarget = nullptr;
    if (ID2D1DeviceContext* const dc = host.GetDeviceContext())
    {
        wil::com_ptr<ID2D1Image> target;
        dc->GetTarget(target.put());
        host._surfaceBackdropPassTarget = target.get();
    }
    // The pass paints over every shown extent its area encloses; a pane still there asks again in it (reviews N6 and N7). The
    // verifier's reference paints work on a cache of their own and change nothing here.
    SurfaceBackdropCache* const cache = host._surfaceBackdropCache.get();
    if (! cache || Detail::g_paintVerificationActive)
        return;
    size_t kept = 0u;
    for (size_t index = 0u; index < cache->shownCount; ++index)
        if (host._paintAreaBounded && ! BackdropEncloses(host._paintAreaPx, cache->shownPx[index]))
            cache->shownPx[kept++] = cache->shownPx[index];
    cache->shownCount = kept;
}

void SurfaceBackdropAccess::PushLayer(ControlHost& host, ID2D1DeviceContext& dc, const D2D1_LAYER_PARAMETERS1& parameters, ID2D1Layer* layer) noexcept
{
    dc.PushLayer(parameters, layer);
    ++host._paintLayersOpen;
}

void SurfaceBackdropAccess::PushLayer(ControlHost& host, ID2D1RenderTarget& target, const D2D1_LAYER_PARAMETERS& parameters, ID2D1Layer* layer) noexcept
{
    target.PushLayer(parameters, layer);
    ++host._paintLayersOpen;
}

void SurfaceBackdropAccess::PopLayer(ControlHost& host, ID2D1RenderTarget& target) noexcept
{
    NoteLayerPopped(host);
    target.PopLayer();
}

void SurfaceBackdropAccess::NoteLayerPopped(ControlHost& host) noexcept
{
    if (host._paintLayersOpen != 0u)
        --host._paintLayersOpen;
}

size_t SurfaceBackdropAccess::Entries(const ControlHost& host) noexcept
{
    return host._surfaceBackdropCache ? host._surfaceBackdropCache->Entries() : 0u;
}

uint64_t SurfaceBackdropAccess::ResidentBytes(const ControlHost& host) noexcept
{
    return host._surfaceBackdropCache ? host._surfaceBackdropCache->ResidentBytes() : 0u;
}
namespace
{
constexpr GUID kPopupShadowEffectId = {0xC67EA361, 0x1863, 0x4e69, {0x89, 0xDB, 0x69, 0x5D, 0x3E, 0x9A, 0x5B, 0x6B}};

// Records the pass's mask and makes its effect, as DrawShadowEffectPass does for one paint; kept while the shape and the
// transform the mask was recorded under stay the same.
[[nodiscard]] bool EnsurePopupShadowPass(ControlHost& host,
                                         ID2D1DeviceContext& dc,
                                         PopupShadowPass& pass,
                                         const D2D1_RECT_F& targetRect,
                                         float cornerRadiusDip,
                                         float blurDip,
                                         float opacity) noexcept
{
    if (blurDip <= 0.0f || opacity <= 0.0f)
        return false;
    D2D1_MATRIX_3X2_F transform{};
    dc.GetTransform(&transform);
    const D2D1_ROUNDED_RECT shape = D2D1::RoundedRect(targetRect, cornerRadiusDip, cornerRadiusDip);
    if (! pass.mask || ! SameRoundedRect(pass.shape, shape) || ! SameMatrix(pass.transform, transform))
    {
        // The new mask is made before the old one is released, so the caller can tell them apart by address.
        wil::com_ptr<ID2D1Image> previousTarget;
        dc.GetTarget(previousTarget.put());
        wil::com_ptr<ID2D1CommandList> mask;
        if (FAILED(CountedCreateCommandList(&dc, mask.put())) || ! mask)
            return false;
        // W5.9 round 2d: the mask is recorded in the shape's own space (identity): a command list keeps the world it was recorded
        // under, and the pass is drawn under the world again (a translated world, as a layer's, put the shadow off by it twice).
        dc.SetTarget(mask.get());
        dc.SetTransform(D2D1::Matrix3x2F::Identity());
        auto restoreTarget = wil::scope_exit([&]() noexcept
        {
            dc.SetTarget(previousTarget.get());
            dc.SetTransform(transform);
        });
        dc.Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
        auto* const maskBrush = host.GetSolidBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
        if (! maskBrush)
            return false;
        dc.FillRoundedRectangle(shape, maskBrush);
        restoreTarget.reset();
        if (FAILED(mask->Close()))
            return false;
        pass.mask      = std::move(mask);
        pass.shape     = shape;
        pass.transform = transform;
        if (pass.effect)
            pass.effect->SetInput(0u, pass.mask.get());
    }
    if (! pass.effect)
    {
        if (FAILED(CountedCreateEffect(&dc, kPopupShadowEffectId, pass.effect.put())) || ! pass.effect)
        {
            pass.effect.reset();
            return false;
        }
        // In DrawShadowEffectPass's order.
        pass.effect->SetInput(0u, pass.mask.get());
        pass.effect->SetValue(D2D1_SHADOW_PROP_BLUR_STANDARD_DEVIATION, blurDip);
        pass.effect->SetValue(D2D1_SHADOW_PROP_COLOR, D2D1::Vector4F(0.0f, 0.0f, 0.0f, opacity));
        pass.effect->SetValue(D2D1_SHADOW_PROP_OPTIMIZATION, D2D1_SHADOW_OPTIMIZATION_QUALITY);
        pass.blurDip = blurDip;
        pass.opacity = opacity;
    }
    if (pass.blurDip != blurDip)
    {
        pass.effect->SetValue(D2D1_SHADOW_PROP_BLUR_STANDARD_DEVIATION, blurDip);
        pass.blurDip = blurDip;
    }
    if (pass.opacity != opacity)
    {
        pass.effect->SetValue(D2D1_SHADOW_PROP_COLOR, D2D1::Vector4F(0.0f, 0.0f, 0.0f, opacity));
        pass.opacity = opacity;
    }
    return true;
}

// DrawShadowEffectPass switches the target to record each mask just before it draws, which flushes the drawing batched before
// the pass; a retained pass flushes there too, so its draw meets the target as the per-paint pass did.
void DrawPopupShadowPass(ID2D1DeviceContext& dc, const PopupShadowPass& pass, float yOffsetDip) noexcept
{
    static_cast<void>(dc.Flush());
    const D2D1_POINT_2F offset = D2D1::Point2F(0.0f, yOffsetDip);
    dc.DrawImage(pass.effect.get(), &offset, nullptr, D2D1_INTERPOLATION_MODE_LINEAR, D2D1_COMPOSITE_MODE_SOURCE_OVER);
    ++Detail::Work().frame.shadowPasses;
}

// OverClearedSurface: both passes rendered once into a bitmap that starts at the target's device pixel (0,0), under the same
// transform, so its pixels are those the passes leave on cleared transparent pixels; drawn back at (0,0) unscaled. A clip pushed
// on the surface (a region rectangle's, W4.9) does not reach the bitmap's own target (TestPopupShadowBakedInARegionFrameIsWhole).
[[nodiscard]] ID2D1Bitmap1* EnsurePopupShadowBitmap(ID2D1DeviceContext& dc, PopupSurfaceCache& cache, float yOffsetDip) noexcept
{
    const D2D1_SIZE_U targetPx = dc.GetPixelSize();
    // The target clips the bake, so target-only growth can expose shadow pixels missing from the old bitmap.
    if (cache.shadowBitmap && cache.shadowYOffsetDip == yOffsetDip && cache.shadowTargetSizePx.width == targetPx.width &&
        cache.shadowTargetSizePx.height == targetPx.height)
        return cache.shadowBitmap.get();
    cache.shadowBitmap.reset();
    if (targetPx.width == 0u || targetPx.height == 0u)
        return nullptr;
    wil::com_ptr<ID2D1Image> previousTarget;
    dc.GetTarget(previousTarget.put());
    if (! previousTarget)
        return nullptr;
    float dpiX = 96.0f;
    float dpiY = 96.0f;
    dc.GetDpi(&dpiX, &dpiY);
    D2D1_RECT_F bounds{};
    for (const PopupShadowPass& pass : cache.passes)
    {
        D2D1_RECT_F passBounds{};
        wil::com_ptr<ID2D1Image> output;
        pass.effect->GetOutput(output.put());
        if (! output || FAILED(dc.GetImageWorldBounds(output.get(), &passBounds)))
            return nullptr;
        bounds.right  = (std::max)(bounds.right, passBounds.right);
        bounds.bottom = (std::max)(bounds.bottom, passBounds.bottom + yOffsetDip);
    }
    const auto extentPx = [](float dip, float dpi, UINT32 limit) noexcept
    { return static_cast<UINT32>(std::clamp(std::ceil(dip * dpi / 96.0f) + 1.0f, 1.0f, static_cast<float>((std::max)(limit, 1u)))); };
    wil::com_ptr<ID2D1Bitmap1> bitmap =
        CreatePopupTargetBitmap(dc, extentPx(bounds.right, dpiX, targetPx.width), extentPx(bounds.bottom, dpiY, targetPx.height));
    if (! bitmap)
        return nullptr;
    dc.SetTarget(bitmap.get());
    dc.Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
    DrawPopupShadowPass(dc, cache.passes[0], yOffsetDip);
    DrawPopupShadowPass(dc, cache.passes[1], yOffsetDip);
    dc.SetTarget(previousTarget.get());
    cache.shadowBitmap       = std::move(bitmap);
    cache.shadowYOffsetDip   = yOffsetDip;
    cache.shadowTargetSizePx = targetPx;
    return cache.shadowBitmap.get();
}

// Makes (or keeps) both passes of DrawDropShadow and, over a cleared surface, the bitmap they are rendered into. False when
// a pass cannot be made or has nothing to draw: the caller then draws DrawDropShadow itself.
[[nodiscard]] bool PreparePopupShadow(ControlHost& host,
                                      ID2D1DeviceContext& dc,
                                      PopupSurfaceCache& cache,
                                      const D2D1_RECT_F& targetRect,
                                      float cornerRadiusDip,
                                      float yOffsetDip,
                                      float spreadDip,
                                      float outerOpacity,
                                      float innerOpacity,
                                      PopupShadowTarget shadowTarget) noexcept
{
    const D2D1_RECT_F innerTargetRect       = D2D1::RectF(targetRect.left - 0.5f, targetRect.top - 0.5f, targetRect.right + 0.5f, targetRect.bottom + 0.5f);
    const float innerBlurDip                = (std::max)(1.0f, spreadDip * 0.4f);
    const float innerCornerRadiusDip        = cornerRadiusDip + 0.5f;
    const ID2D1CommandList* const outerMask = cache.passes[0].mask.get();
    const ID2D1CommandList* const innerMask = cache.passes[1].mask.get();
    const ID2D1Effect* const outerEffect    = cache.passes[0].effect.get();
    const ID2D1Effect* const innerEffect    = cache.passes[1].effect.get();
    const float previousValues[4]           = {cache.passes[0].blurDip, cache.passes[0].opacity, cache.passes[1].blurDip, cache.passes[1].opacity};
    if (! EnsurePopupShadowPass(host, dc, cache.passes[0], targetRect, cornerRadiusDip, spreadDip, outerOpacity) ||
        ! EnsurePopupShadowPass(host, dc, cache.passes[1], innerTargetRect, innerCornerRadiusDip, innerBlurDip, innerOpacity))
    {
        cache.shadowBitmap.reset();
        return false;
    }
    // Any pass input changed: the bitmap rendered from the old passes goes.
    if (cache.passes[0].mask.get() != outerMask || cache.passes[1].mask.get() != innerMask || cache.passes[0].effect.get() != outerEffect ||
        cache.passes[1].effect.get() != innerEffect || previousValues[0] != cache.passes[0].blurDip || previousValues[1] != cache.passes[0].opacity ||
        previousValues[2] != cache.passes[1].blurDip || previousValues[3] != cache.passes[1].opacity)
        cache.shadowBitmap.reset();
    D2D1_MATRIX_3X2_F transform{};
    dc.GetTransform(&transform);
    if (shadowTarget == PopupShadowTarget::OverClearedSurface && IsTranslation(transform))
        static_cast<void>(EnsurePopupShadowBitmap(dc, cache, yOffsetDip));
    return true;
}

// Draws the prepared shadow: the bitmap over a cleared surface, else both passes.
void DrawPreparedPopupShadow(
    ControlHost& host, ID2D1DeviceContext& dc, const PopupSurfaceCache& cache, float yOffsetDip, PopupShadowTarget shadowTarget) noexcept
{
    D2D1_MATRIX_3X2_F transform{};
    dc.GetTransform(&transform);
    if (shadowTarget == PopupShadowTarget::OverClearedSurface && IsTranslation(transform) && cache.shadowBitmap && cache.shadowYOffsetDip == yOffsetDip)
    {
        dc.SetTransform(D2D1::Matrix3x2F::Identity());
        dc.DrawImage(cache.shadowBitmap.get(), nullptr, nullptr, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR, D2D1_COMPOSITE_MODE_SOURCE_OVER);
        dc.SetTransform(transform);
        // The per-paint passes switch the target to record their masks, which flushes the batch; the bitmap's draw is
        // flushed too, so what follows blends as it did after them.
        static_cast<void>(dc.Flush());
        return;
    }
    // Shadow passes drawn into the frame depend on the paint clip (W4.9): the region grows to them.
    for (const PopupShadowPass& pass : cache.passes)
        if (pass.effect)
            NoteClipDependentEffectDraw(host, dc, *pass.effect.get(), D2D1::Point2F(0.0f, yOffsetDip));
    DrawPopupShadowPass(dc, cache.passes[0], yOffsetDip);
    DrawPopupShadowPass(dc, cache.passes[1], yOffsetDip);
}

[[nodiscard]] ID2D1LinearGradientBrush* EnsurePopupGradient(ID2D1DeviceContext& dc,
                                                            PopupGradient& gradient,
                                                            const D2D1_RECT_F& rect,
                                                            const D2D1_COLOR_F (&colors)[3]) noexcept
{
    if (! gradient.stops || ! SameColor(gradient.colors[0], colors[0]) || ! SameColor(gradient.colors[1], colors[1]) ||
        ! SameColor(gradient.colors[2], colors[2]))
    {
        gradient.stops.reset();
        gradient.brush.reset();
        const D2D1_GRADIENT_STOP stops[3] = {
            D2D1::GradientStop(0.0f, colors[0]),
            D2D1::GradientStop(0.42f, colors[1]),
            D2D1::GradientStop(1.0f, colors[2]),
        };
        if (FAILED(CountedCreateGradientStopCollection(&dc, stops, static_cast<UINT32>(std::size(stops)), gradient.stops.put())) || ! gradient.stops)
        {
            gradient.stops.reset();
            return nullptr;
        }
        std::copy(std::begin(colors), std::end(colors), std::begin(gradient.colors));
    }
    if (! gradient.brush)
    {
        if (FAILED(
                CountedCreateLinearGradientBrush(&dc,
                                                 D2D1::LinearGradientBrushProperties(D2D1::Point2F(rect.left, rect.top), D2D1::Point2F(rect.left, rect.bottom)),
                                                 gradient.stops.get(),
                                                 gradient.brush.put())) ||
            ! gradient.brush)
        {
            gradient.brush.reset();
            return nullptr;
        }
    }
    else if (gradient.left != rect.left || gradient.top != rect.top || gradient.bottom != rect.bottom)
    {
        gradient.brush->SetStartPoint(D2D1::Point2F(rect.left, rect.top));
        gradient.brush->SetEndPoint(D2D1::Point2F(rect.left, rect.bottom));
    }
    gradient.left   = rect.left;
    gradient.top    = rect.top;
    gradient.bottom = rect.bottom;
    return gradient.brush.get();
}

// The code before W2.4, kept as the oracle's reference (SetPopupSurfacesUncachedForTest): every object made for this paint.
[[nodiscard]] wil::com_ptr<ID2D1LinearGradientBrush> CreatePopupGradientBrush(ID2D1DeviceContext& dc,
                                                                              const D2D1_RECT_F& rect,
                                                                              const D2D1_COLOR_F (&colors)[3]) noexcept
{
    PopupGradient fresh{};
    if (! EnsurePopupGradient(dc, fresh, rect, colors))
        return {};
    return std::move(fresh.brush);
}
} // namespace

void Detail::PopupSurfaceCacheDeleter::operator()(PopupSurfaceCache* cache) const noexcept
{
    delete cache;
}

void PopupSurfaceCache::Release() noexcept
{
    *this = PopupSurfaceCache{};
}

size_t PopupSurfaceCache::Entries() const noexcept
{
    const auto present = [](const auto& object) noexcept { return object ? size_t{1u} : size_t{0u}; };
    return present(passes[0].mask) + present(passes[0].effect) + present(passes[1].mask) + present(passes[1].effect) + present(shadowBitmap) +
           present(backdrop.clipGeometry) + present(backdrop.blurredBitmap) + present(glaze.stops) + present(glaze.brush) + present(shade.stops) +
           present(shade.brush);
}

uint64_t PopupSurfaceCache::ResidentBytes() const noexcept
{
    return PixelBytes(shadowBitmap.get()) + PixelBytes(backdrop.blurredBitmap.get());
}

void PaintPopupMaterialSurface(ControlHost& host,
                               PopupSurfaceCache& cache,
                               ID2D1Bitmap1* backdrop,
                               const D2D1_RECT_F& rect,
                               float cornerRadiusDip,
                               const PopupMaterialStyle& requestedMaterial,
                               PopupShadowTarget shadowTarget,
                               bool blurViewSurface,
                               const PopupMaterialStyle* solidMaterial) noexcept
{
    ID2D1DeviceContext* const dc = host.GetDeviceContext();
    if (! dc)
        return;
    CompositionLayersAccess::NotePopupMaterial(host);        // W5.9 round 2d: a layer that paints this surface is refused
    const PaintExtentAccess::HostScaleScope hostScale(host); // W5.13: the surface's bitmaps and blurs at the surface's DPI

    // W5.12: the view's own surface behind the popup, read before the popup draws anything (its shadow included). When the
    // blur cannot be made (refused, failed, too large, the target not readable), the surface is the Solid material for this
    // paint: never a translucent fill over sharp content.
    const bool requestedBlurs = requestedMaterial.backdropOpacity > 0.0f && requestedMaterial.backdropBlurDip > 0.0f;
    SurfaceBackdropPane livePane{};
    const bool wantsLive = ! backdrop && blurViewSurface && requestedBlurs && ! host.GetTheme().highContrast;
    if (wantsLive)
        SurfaceBackdropAccess::Prepare(host, *dc, rect, requestedMaterial.backdropBlurDip, livePane);
    // Outside this pass (a region rectangle elsewhere) the requested material stays, with no blur drawn (review N3).
    const bool fallsBackToSolid = wantsLive && livePane.Unavailable();
    // A caller that names no Solid material gets its own with no backdrop and an opaque base fill.
    PopupMaterialStyle opaqueMaterial{};
    if (fallsBackToSolid && ! solidMaterial)
    {
        opaqueMaterial                 = requestedMaterial;
        opaqueMaterial.baseFill.a      = 1.0f;
        opaqueMaterial.backdropOpacity = 0.0f;
        opaqueMaterial.backdropBlurDip = 0.0f;
    }
    const PopupMaterialStyle& material = ! fallsBackToSolid ? requestedMaterial : (solidMaterial ? *solidMaterial : opaqueMaterial);

    const D2D1_RECT_F shadowTargetRect = InflateRect(rect, -material.shadowInsetDip, -material.shadowInsetDip);
    const D2D1_ROUNDED_RECT rounded    = D2D1::RoundedRect(rect, cornerRadiusDip, cornerRadiusDip);
    // W5.13: the glaze and the shade cover the snapped rectangle, as the base fill does (DrawRoundedRect), so that nothing
    // spills a partial pixel outside the border.
    const D2D1_ROUNDED_RECT surfaceRounded = D2D1::RoundedRect(SnapRectToPixel(host, rect), cornerRadiusDip, cornerRadiusDip);
    const float shadowRadiusDip            = (std::max)(0.0f, cornerRadiusDip - material.shadowInsetDip);
    const bool materialBlurs               = material.backdropOpacity > 0.0f && material.backdropBlurDip > 0.0f;
    const bool liveBackdrop                = wantsLive && ! fallsBackToSolid;
    const auto drawLiveBackdrop            = [&](PopupBackdropState& clip) noexcept
    { SurfaceBackdropAccess::Draw(host, *dc, clip, livePane, rect, cornerRadiusDip, material.backdropOpacity); };
    const bool hasBackdrop = (backdrop && materialBlurs) || liveBackdrop;
    // Both paints reuse the pre-blended shadow under a blurred backdrop. Solid popups over content keep the live passes.
    const PopupShadowTarget preparedShadowTarget = hasBackdrop ? PopupShadowTarget::OverClearedSurface : shadowTarget;
    const D2D1_COLOR_F glazeColors[3]            = {
        material.glazeTop, material.glazeMid, D2D1::ColorF(material.glazeMid.r, material.glazeMid.g, material.glazeMid.b, 0.0f)};
    const D2D1_COLOR_F shadeColors[3] = {D2D1::ColorF(material.bottomShade.r, material.bottomShade.g, material.bottomShade.b, 0.0f),
                                         D2D1::ColorF(material.bottomShade.r, material.bottomShade.g, material.bottomShade.b, material.bottomShade.a * 0.35f),
                                         material.bottomShade};
    wil::com_ptr<ID2D1LinearGradientBrush> freshGlaze;
    wil::com_ptr<ID2D1LinearGradientBrush> freshShade;
    ID2D1LinearGradientBrush* glaze = nullptr;
    ID2D1LinearGradientBrush* shade = nullptr;

    // The code before W2.4: every object made for this paint.
    const auto paintPerPaint = [&]() noexcept
    {
        if (material.drawShadow)
            DrawDropShadow(host,
                           shadowTargetRect,
                           shadowRadiusDip,
                           material.shadowYOffsetDip,
                           material.shadowSpreadDip,
                           material.shadowOuterOpacity,
                           material.shadowInnerOpacity);
        if (liveBackdrop)
        {
            PopupBackdropState fresh{};
            drawLiveBackdrop(fresh);
        }
        else if (hasBackdrop)
        {
            PopupBackdropState fresh{};
            PaintPopupBackdropLayer(host,
                                    *dc,
                                    fresh,
                                    backdrop,
                                    rect,
                                    cornerRadiusDip,
                                    material.backdropOpacity,
                                    material.backdropBlurDip,
                                    material.backdropDetailOpacity,
                                    false,
                                    true);
        }
        DrawRoundedRect(host, rect, material.baseFill, D2D1::ColorF(0, 0, 0, 0), cornerRadiusDip);
        freshGlaze = CreatePopupGradientBrush(*dc, rect, glazeColors);
        glaze      = freshGlaze.get();
        if (glaze)
            dc->FillRoundedRectangle(surfaceRounded, glaze);
        freshShade = CreatePopupGradientBrush(*dc, rect, shadeColors);
        shade      = freshShade.get();
    };

    // The oracle, and a reference paint before anything was kept, draw the per-paint way and touch nothing retained.
    // The paint-region verifier's reference paint (W4.10) draws from what the frame kept, read-only (its reference means regions
    // and culling off, not retention off): only when everything is there, so it makes, replaces or ages nothing.
    const bool uncached        = Detail::ArePopupSurfacesUncachedForTest();
    bool referenceFromRetained = ! uncached && Detail::g_paintVerificationActive && cache.context == dc && cache.device &&
                                 (! material.drawShadow || (cache.passes[0].effect && cache.passes[1].effect)) && cache.glaze.brush && cache.shade.brush &&
                                 (! hasBackdrop || (liveBackdrop && cache.backdrop.clipGeometry && SameRoundedRect(cache.backdrop.clipShape, rounded)) ||
                                  (cache.backdrop.blurredBitmap && cache.backdrop.blurSource.get() == backdrop && cache.backdrop.clipGeometry &&
                                   cache.backdrop.blurDip == material.backdropBlurDip && SameRoundedRect(cache.backdrop.clipShape, rounded)));
    if (referenceFromRetained)
    {
        float dpiX = 0.0f;
        float dpiY = 0.0f;
        dc->GetDpi(&dpiX, &dpiY);
        wil::com_ptr<ID2D1Device> device;
        dc->GetDevice(device.put());
        referenceFromRetained = device.get() == cache.device.get() && dpiX == cache.dpiX && dpiY == cache.dpiY;
    }
    if (referenceFromRetained)
    {
        if (material.drawShadow)
            DrawPreparedPopupShadow(host, *dc, cache, material.shadowYOffsetDip, preparedShadowTarget);
        if (liveBackdrop)
        {
            drawLiveBackdrop(cache.backdrop);
        }
        else if (hasBackdrop)
        {
            PaintPopupBackdropLayer(host,
                                    *dc,
                                    cache.backdrop,
                                    backdrop,
                                    rect,
                                    cornerRadiusDip,
                                    material.backdropOpacity,
                                    material.backdropBlurDip,
                                    material.backdropDetailOpacity,
                                    true,
                                    false);
        }
        DrawRoundedRect(host, rect, material.baseFill, D2D1::ColorF(0, 0, 0, 0), cornerRadiusDip);
        glaze = cache.glaze.brush.get();
        shade = cache.shade.brush.get();
        dc->FillRoundedRectangle(surfaceRounded, glaze);
    }
    else if (uncached || Detail::g_paintVerificationActive)
    {
        paintPerPaint();
    }
    else
    {
        // Everything retained was made on one device context: another one (device loss, replacement) starts again.
        wil::com_ptr<ID2D1Device> device;
        dc->GetDevice(device.put());
        if (cache.device.get() != device.get() || cache.context != dc)
        {
            cache.Release();
            cache.device  = std::move(device);
            cache.context = dc;
        }
        float dpiX = 96.0f;
        float dpiY = 96.0f;
        dc->GetDpi(&dpiX, &dpiY);
        if (cache.dpiX != dpiX || cache.dpiY != dpiY)
        {
            cache.shadowBitmap.reset();
            cache.dpiX = dpiX;
            cache.dpiY = dpiY;
        }
        // Everything is made (or kept) before the surface draws, then a frame that had to make anything draws the per-paint
        // way: making objects records masks and switches targets, which changes how Direct2D batches and blends the draws
        // around it (a level on a few pixels). A frame that made nothing draws only from what is retained, and draws exactly
        // the per-paint pixels.
        const uint64_t createdBefore = PopupResourceCreations();
        const bool shadowReady       = ! material.drawShadow || PreparePopupShadow(host,
                                                                                   *dc,
                                                                                   cache,
                                                                                   shadowTargetRect,
                                                                                   shadowRadiusDip,
                                                                                   material.shadowYOffsetDip,
                                                                                   material.shadowSpreadDip,
                                                                                   material.shadowOuterOpacity,
                                                                                   material.shadowInnerOpacity,
                                                                                   preparedShadowTarget);
        if (hasBackdrop)
        {
            static_cast<void>(EnsurePopupClipGeometry(*dc, cache.backdrop, D2D1::RoundedRect(rect, cornerRadiusDip, cornerRadiusDip)));
            if (! liveBackdrop)
                EnsurePopupBlurredBackdrop(*dc, cache.backdrop, backdrop, material.backdropBlurDip);
        }
        glaze = EnsurePopupGradient(*dc, cache.glaze, rect, glazeColors);
        shade = EnsurePopupGradient(*dc, cache.shade, rect, shadeColors);
        // A blurred popup draws from what it keeps in every paint, its first included, so that every frame (whole or a region)
        // draws the same blur and shadow.
        if (! shadowReady || (PopupResourceCreations() != createdBefore && ! hasBackdrop))
        {
            glaze = nullptr;
            shade = nullptr;
            paintPerPaint();
        }
        else
        {
            if (material.drawShadow)
                DrawPreparedPopupShadow(host, *dc, cache, material.shadowYOffsetDip, preparedShadowTarget);
            if (liveBackdrop)
            {
                drawLiveBackdrop(cache.backdrop);
            }
            else if (hasBackdrop)
            {
                PaintPopupBackdropLayer(host,
                                        *dc,
                                        cache.backdrop,
                                        backdrop,
                                        rect,
                                        cornerRadiusDip,
                                        material.backdropOpacity,
                                        material.backdropBlurDip,
                                        material.backdropDetailOpacity,
                                        true,
                                        false);
            }
            DrawRoundedRect(host, rect, material.baseFill, D2D1::ColorF(0, 0, 0, 0), cornerRadiusDip);
            if (glaze)
                dc->FillRoundedRectangle(surfaceRounded, glaze);
        }
    }
    if (shade)
        dc->FillRoundedRectangle(surfaceRounded, shade);

    // W5.13: the outer border is a hairline inside the snapped rectangle; the inner border and the top rim lie on the whole device
    // pixels just inside it (translucent, as before).
    const HairlineBorder outerBorder = ResolveHairlineBorder(host, rect, cornerRadiusDip);
    const HairlineBorder innerBorder = ResolveHairlineBorder(
        host, InflateRect(outerBorder.outer, -outerBorder.widthDip, -outerBorder.widthDip), (std::max)(0.0f, cornerRadiusDip - outerBorder.widthDip));
    if (auto* const topRimBrush = host.GetSolidBrush(material.topRim))
    {
        const float rimY = innerBorder.stroke.rect.top;
        dc->DrawLine(D2D1::Point2F(rect.left + cornerRadiusDip - 1.0f, rimY),
                     D2D1::Point2F(rect.right - cornerRadiusDip + 1.0f, rimY),
                     topRimBrush,
                     innerBorder.widthDip);
    }
    if (auto* const outerBorderBrush = host.GetSolidBrush(material.outerBorder))
        dc->DrawRoundedRectangle(outerBorder.stroke, outerBorderBrush, outerBorder.widthDip);
    if (auto* const innerBorderBrush = host.GetSolidBrush(material.innerBorder))
        dc->DrawRoundedRectangle(innerBorder.stroke, innerBorderBrush, innerBorder.widthDip);
}

void PaintTransientSurface(ControlHost& host, const D2D1_RECT_F& surfaceRect, const TransientSurfaceOptions& options) noexcept
{
    ID2D1DeviceContext* const dc = host.GetDeviceContext();
    if (! dc)
    {
        return;
    }
    const PaintExtentAccess::HostScaleScope hostScale(host); // W5.13: the surface's bitmaps and blurs at the surface's DPI

    const ThemePalette& theme = host.GetTheme();
    const float radius        = theme.highContrast ? 0.0f : std::max(0.0f, options.cornerRadiusDip);
    // W5.12: a backdrop with no picture of its own blurs the view's surface behind the surface in this paint pass, read before
    // the shadow draws. High Contrast keeps the solid fill.
    const float backdropOpacity = ResolveOverlayBackdropOpacity(theme);
    const float backdropBlurDip = ResolveOverlayBackdropBlurDip(theme);
    const bool liveBackdrop = options.backdrop && ! options.backdrop->HasCapture() && ! theme.highContrast && backdropOpacity > 0.0f && backdropBlurDip > 0.0f;
    SurfaceBackdropPane livePane{};
    if (liveBackdrop)
        SurfaceBackdropAccess::Prepare(host, *dc, surfaceRect, backdropBlurDip, livePane);
    if (options.drawShadow && ! theme.highContrast)
    {
        for (int ring = 3; ring >= 1; --ring)
        {
            const float spread = static_cast<float>(ring) * 2.0f;
            const float alpha  = 0.025f * static_cast<float>(4 - ring);
            const D2D1_RECT_F shadowRect =
                D2D1::RectF(surfaceRect.left - spread, surfaceRect.top - spread + 2.0f, surfaceRect.right + spread, surfaceRect.bottom + spread + 2.0f);
            if (ID2D1SolidColorBrush* const shadow = host.GetSolidBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, alpha)))
            {
                dc->FillRoundedRectangle(D2D1::RoundedRect(shadowRect, radius + spread, radius + spread), shadow);
            }
        }
    }

    if (liveBackdrop)
    {
        // Only the layer's clip is kept on the application's backdrop object; the pixels are the pass's own.
        TransientSurfaceBackdrop& backdrop = *options.backdrop;
        PopupBackdropState clip{};
        clip.clipGeometry = std::move(backdrop.cachedClipGeometry);
        clip.clipShape    = backdrop.cachedClipShape;
        SurfaceBackdropAccess::Draw(host, *dc, clip, livePane, surfaceRect, radius, backdropOpacity);
        backdrop.cachedClipGeometry = std::move(clip.clipGeometry);
        backdrop.cachedClipShape    = clip.clipShape;
    }
    else
    {
        PaintTransientSurfaceBackdrop(host, surfaceRect, radius, options.backdrop);
    }

    D2D1_COLOR_F fillColor = theme.overlayBackground;
    if (theme.highContrast)
    {
        fillColor.a = 1.0f;
    }
    else
    {
        // W5.12: when the blur of the view cannot be made in this paint, the surface is the Solid material's.
        const bool solid = liveBackdrop && livePane.Unavailable();
        switch (solid ? OverlayMaterial::Solid : theme.overlayMaterial)
        {
            case OverlayMaterial::Solid: break;
            case OverlayMaterial::Mica: fillColor.a = std::min(fillColor.a, 0.86f); break;
            case OverlayMaterial::MicaAlt: fillColor.a = std::min(fillColor.a, 0.80f); break;
            case OverlayMaterial::Acrylic: fillColor.a = std::min(fillColor.a, 0.72f); break;
        }
    }
    // W5.13: the border (2 DIP under High Contrast) is whole device pixels inside the snapped rectangle, and the fill (translucent
    // or not) covers that rectangle, so nothing spills a partial pixel outside it; the inner rim lies on the pixels just inside.
    D2D1_COLOR_F borderColor = theme.overlayBorder;
    if (theme.highContrast)
    {
        borderColor.a = 1.0f;
    }
    const HairlineBorder surfaceBorder = ResolveBorder(host, surfaceRect, radius, theme.highContrast ? 2.0f : 1.0f);
    const D2D1_ROUNDED_RECT snappedSurface{surfaceBorder.outer, radius, radius};
    if (ID2D1SolidColorBrush* const fill = host.GetSolidBrush(fillColor))
    {
        dc->FillRoundedRectangle(snappedSurface, fill);
    }
    if (ID2D1SolidColorBrush* const border = host.GetSolidBrush(borderColor))
    {
        if (surfaceBorder.solid)
            dc->FillRoundedRectangle(snappedSurface, border);
        else
            dc->DrawRoundedRectangle(surfaceBorder.stroke, border, surfaceBorder.widthDip);
    }
    if (! theme.highContrast && surfaceRect.right - surfaceRect.left > 2.0f && surfaceRect.bottom - surfaceRect.top > 2.0f)
    {
        D2D1_COLOR_F innerRimColor = borderColor;
        innerRimColor.a *= 0.45f;
        if (ID2D1SolidColorBrush* const innerRim = host.GetSolidBrush(innerRimColor))
        {
            const HairlineBorder rim = ResolveHairlineBorder(
                host, InflateRect(surfaceBorder.outer, -surfaceBorder.widthDip, -surfaceBorder.widthDip), std::max(0.0f, radius - surfaceBorder.widthDip));
            dc->DrawRoundedRectangle(rim.stroke, innerRim, rim.widthDip);
        }
    }
    if (options.pressed)
    {
        if (ID2D1SolidColorBrush* const pressed = host.GetSolidBrush(theme.pressedFill))
        {
            dc->FillRoundedRectangle(snappedSurface, pressed);
        }
    }
}

void ControlHost::BeginIntrinsicArrange(const Control& owner) noexcept
{
    if (! _intrinsicArrangeBranch)
        return;
    const Control* ancestor = &owner;
    while (ancestor && ancestor != _intrinsicArrangeBranch)
        ancestor = ancestor->_parent;
    // A newer arrangement may supersede the caller, but cannot make geometry outside its active subtree look accepted.
    if (! ancestor)
        ++_intrinsicArrangeForeignRevision;
}

void Control::SetBounds(const D2D1_RECT_F& bounds) noexcept
{
    if (_bounds.left != bounds.left || _bounds.top != bounds.top || _bounds.right != bounds.right || _bounds.bottom != bounds.bottom)
    {
        if (IsRenderStageActiveForDebug())
        {
            EmitRenderMutationBlockedForDebug();
            return;
        }

        uint64_t interactionBefore = 0u;
        if (_host)
        {
            interactionBefore = _host->_interactionRevision;
            ++_host->_interactionRevision;
            if (_host->_intrinsicArrangeBranch)
            {
                const Control* ancestor = this;
                while (ancestor && ancestor != _host->_intrinsicArrangeBranch)
                    ancestor = ancestor->_parent;
                if (! ancestor)
                    ++_host->_intrinsicArrangeForeignRevision;
                else
                    ++_host->_intrinsicArrangeBoundsRevision;
            }
        }
#if defined(_DEBUG)
        _paintFlags = static_cast<uint8_t>(_paintFlags | PaintExtentAccess::kBoundsChanged);
#endif
        const bool hadArea = _bounds.right > _bounds.left && _bounds.bottom > _bounds.top;
        // W4.10: what the control painted at its old bounds leaves the view. Its own extent only: a panel's children keep
        // theirs. The new extent joins through RequestInvalidate below, and the panels above it extend again.
        if (_host)
            PaintExtentAccess::AddToRegion(*_host, *this, false);
        _bounds = bounds;
        PaintExtentAccess::ExtentChanged(*this);
        // UI Automation publishes this control's bounding rectangles again, and its subtree's (W8.2): marked once the bounds
        // are stored, before any override runs.
        if (_host)
            NoteAccessibilityGeometryMove(*this, interactionBefore, _host->_hitRevision);
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        OnBoundsChanged();
        if (lifetime.expired())
            return;
        // A caret owner that gains or loses its area starts or stops blinking (W3.2): with no area it draws nothing.
        if (ControlHost* const host = GetHost(); host && hadArea != (bounds.right > bounds.left && bounds.bottom > bounds.top))
        {
            host->OnCaretOwnerAreaChanged(*this);
            if (lifetime.expired() || GetHost() != host)
                return;
        }
        if (ControlHost* const host = GetHost())
        {
            host->NotifyTextInputLayoutChanged(this);
            if (lifetime.expired() || GetHost() != host)
                return;
        }
        const AttestedInvalidation geometry(GetHost()); // the move is marked above
        RequestInvalidate();
    }
}

D2D1_RECT_F Control::GetBounds() const noexcept
{
    return _bounds;
}

D2D1_RECT_F Control::GetHitBounds() const noexcept
{
    return _bounds;
}

std::optional<D2D1_RECT_F> Control::TryGetTextInputViewportRect() const noexcept
{
    return GetTextInputViewportRect();
}

std::optional<D2D1_RECT_F> Control::TryGetTextInputCaretRect(const ControlHost& host, size_t controlTextIndex) const noexcept
{
    return GetTextInputCaretRect(host, controlTextIndex);
}

std::optional<std::vector<D2D1_RECT_F>> Control::TryGetTextInputRangeRects(const ControlHost& host,
                                                                           size_t controlTextStartIndex,
                                                                           size_t controlTextEndIndex) const
{
    return GetTextInputRangeRects(host, controlTextStartIndex, controlTextEndIndex);
}

std::optional<size_t> Control::TryHitTestTextInputPoint(const ControlHost& host, D2D1_POINT_2F point) const noexcept
{
    return HitTestTextInputPoint(host, point);
}

void Control::SetVisible(bool visible) noexcept
{
    const Failure::Scope outerFailureScope;
    if (_visible != visible)
    {
        if (_host)
        {
            ++_host->_interactionRevision;
            // A pending or shown supplemental tooltip re-resolves its target at the next wake (this one, or an ancestor of it,
            // may be it); the OnFrameScheduleChanged calls below tell the dispatcher.
            static_cast<void>(_host->MarkTooltipTargetStale());
        }
        _visible = visible;
        // W4.10: the panels above it extend over it, or no longer do.
        PaintExtentAccess::ExtentChanged(*this);
        if (_host)
        {
            _host->_pendingStages.content = true;
            _host->_pendingStages.visual  = true;
            // A shown plain container can contain layout owners outside its own ancestor chain.
            if (visible)
                _host->_pendingStages.intrinsic = true;
        }
        if (_visualPreparationEnabled)
            _visualPreparationPending = true;
        // W6.3: work left below it while hidden is reached again (its marks stayed); a shown control is entered once more.
        LayoutScopeAccess::MarkPending(*this);
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        InvalidateMeasure();
        if (lifetime.expired())
            return;
        if (! visible)
        {
            OnHidden();
            if (lifetime.expired())
            {
                return;
            }
            if (ControlHost* const host = GetHost())
            {
                // W5.7 re-review M-a: a scroller hidden here, or below it, ends its pan and lands any overscroll at once.
                Detail::ScrollFeelAccess::EndGesturesIn(*this, *host);
                if (lifetime.expired() || GetHost() != host)
                    return;
                // A hidden control (and everything below it) keeps its frame-schedule request without being ticked or
                // waking anything; the request leaves the wake computation here.
                host->OnFrameScheduleChanged();
                if (lifetime.expired())
                    return;
                host->CancelPreparedVisualContent(this);
                if (lifetime.expired())
                    return;
            }
        }
        RequestInvalidate();
        if (lifetime.expired())
        {
            return;
        }
        if (ControlHost* const host = GetHost())
        {
            // Shown: the requests this control and its descendants held while hidden are ticked again from the next wake,
            // so a transition left part-way lands or resumes with no further input.
            if (visible)
            {
                host->OnFrameScheduleChanged();
                if (lifetime.expired() || GetHost() != host)
                    return;
            }
            RefreshWindowHostAccessibilitySnapshot(host->GetHwnd(), host);
        }
    }
}

bool Control::IsVisible() const noexcept
{
    return _visible;
}

void Control::SetEnabled(bool enabled) noexcept
{
    const Failure::Scope outerFailureScope;
    if (_enabled != enabled)
    {
        bool tooltipTargetStale = false;
        if (_host)
        {
            ++_host->_interactionRevision;
            // A disabled control (or one below it) is no supplemental-tooltip target.
            tooltipTargetStale = _host->MarkTooltipTargetStale();
        }
        _enabled                          = enabled;
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        OnEnabledChanged(enabled);
        if (lifetime.expired())
        {
            return;
        }
        if (ControlHost* const host = GetHost(); host && ! enabled)
        {
            // W5.7 re-review M-a: a scroller disabled here, or below it, ends its pan and lands any overscroll at once.
            Detail::ScrollFeelAccess::EndGesturesIn(*this, *host);
            if (lifetime.expired())
                return;
        }
        RequestInvalidate();
        if (lifetime.expired())
        {
            return;
        }
        if (ControlHost* const host = GetHost())
        {
            if (tooltipTargetStale)
            {
                host->OnTooltipScheduleChanged();
                if (lifetime.expired() || GetHost() != host)
                    return;
            }
            RefreshWindowHostAccessibilitySnapshot(host->GetHwnd(), host);
        }
    }
}

bool Control::IsEnabled() const noexcept
{
    return _enabled;
}

void Control::SetFocusable(bool focusable) noexcept
{
    const Failure::Scope outerFailureScope;
    Assign(_focusable, focusable, Affects::SemanticState);
}

bool Control::IsFocusable() const noexcept
{
    return _focusable && _enabled && _visible;
}

bool Control::HasFocus() const noexcept
{
    return _hasFocus;
}

bool Control::IsHovered() const noexcept
{
    return _hovered;
}

void Control::SetTooltipText(std::wstring tooltipText)
{
    // Read when the pointer next rests on the control (OnMouseMove): nothing paints, measures, hit-tests or publishes it. A
    // pending or shown supplemental tooltip shows the new text, or none, from the next wake.
    Assign(_tooltipText,
           std::move(tooltipText),
           Affects::None,
           [this]() noexcept
    {
        if (_host && _host->MarkTooltipTargetStale())
            _host->OnTooltipScheduleChanged();
    });
}

std::wstring_view Control::GetTooltipText() const noexcept
{
    return _tooltipText;
}

void Control::PaintOverlay(ControlHost& /*host*/) const
{
}

bool Control::Tick(ControlHost& /*host*/, uint64_t /*nowTickMs*/)
{
    return false;
}

bool Control::OnMouseMove(ControlHost& host, D2D1_POINT_2F point, UINT /*modifiers*/)
{
    const Failure::Scope entryFailureScope;
    if (! _tooltipText.empty() && PointInRect(GetHitBounds(), point))
    {
        static_cast<void>(host.SetTooltipDelayed(_tooltipText, RenderEffectsAccess::MapPointOut(*this, point))); // W5.3: where shown
    }
    return false;
}

bool Control::OnMouseLeave(ControlHost& host)
{
    static_cast<void>(host.ClearTooltip());
    return false;
}

bool Control::OnMouseDown(ControlHost& /*host*/, D2D1_POINT_2F /*point*/, bool /*rightButton*/, UINT /*modifiers*/)
{
    return false;
}

bool Control::OnMouseDoubleClick(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers)
{
    const Failure::Scope entryFailureScope;
    return OnMouseDown(host, point, rightButton, modifiers);
}

bool Control::OnMouseTripleClick(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers)
{
    const Failure::Scope entryFailureScope;
    return OnMouseDown(host, point, rightButton, modifiers);
}

bool Control::OnMouseMiddleDown(ControlHost&, D2D1_POINT_2F, UINT)
{
    return false;
}

bool Control::OnMouseMiddleUp(ControlHost&, D2D1_POINT_2F, UINT)
{
    return false;
}

bool Control::OnMouseUp(ControlHost& /*host*/, D2D1_POINT_2F /*point*/, bool /*rightButton*/, UINT /*modifiers*/)
{
    return false;
}

bool Control::OnMouseWheel(ControlHost& /*host*/, D2D1_POINT_2F /*point*/, float /*wheelDelta*/, UINT /*modifiers*/)
{
    return false;
}

bool Control::OnKeyDown(ControlHost& /*host*/, UINT /*virtualKey*/, UINT /*modifiers*/)
{
    return false;
}

bool Control::OnKeyUp(ControlHost& /*host*/, UINT /*virtualKey*/, UINT /*modifiers*/)
{
    return false;
}

bool Control::OnChar(ControlHost& /*host*/, wchar_t /*ch*/, UINT /*modifiers*/)
{
    return false;
}

bool Control::OnContextMenu(ControlHost& host, bool keyboardInvocation, D2D1_POINT_2F pointDip)
{
    const Failure::Scope entryFailureScope;
    if (! IsEnabled() || ! IsVisible() || ! _onContextMenu)
    {
        return false;
    }

    const auto onContextMenu = _onContextMenu;
    (*onContextMenu)(ResolveContextMenuAnchor(host, keyboardInvocation, pointDip), keyboardInvocation);
    return true;
}

bool Control::OnCopy(ControlHost& /*host*/)
{
    return false;
}

bool Control::OnSelectAll(ControlHost& /*host*/)
{
    return false;
}

bool Control::OnMnemonic(ControlHost& host)
{
    if (! IsEnabled() || ! IsVisible())
    {
        return false;
    }

    if (IsFocusable())
    {
        static_cast<void>(FocusControlAndSurvive(host, *this, true));
        return true;
    }

    return false;
}

bool FocusControlAndSurvive(ControlHost& host, Control& control, bool takeNativeFocus) noexcept
{
    const std::weak_ptr<int> lifetime = GetControlLifetimeToken(control);
    if (takeNativeFocus)
    {
        if (const HWND hwnd = host.GetHwnd())
        {
            SetFocus(hwnd);
            if (lifetime.expired())
                return false;
        }
    }
    host.SetFocusControl(&control);
    return ! lifetime.expired();
}

size_t Control::GetLogicalChildCount() const noexcept
{
    return 0u;
}

Control* Control::GetLogicalChild(size_t /*index*/) noexcept
{
    return nullptr;
}

const Control* Control::GetLogicalChild(size_t /*index*/) const noexcept
{
    return nullptr;
}

ControlHost* Control::GetHost() const noexcept
{
    return _host;
}

void Control::SetMnemonic(wchar_t mnemonic) noexcept
{
    // A plain Label is not prepared: a mnemonic makes it one that is, and clearing it makes it plain again (Label::Label).
    Assign(_mnemonic,
           NormalizeMnemonicChar(mnemonic),
           Affects::Paint,
           [this]() noexcept
    {
        RefreshLabelVisualPreparation();
        RequestVisualContentPreparation(false);
    });
}

wchar_t Control::GetMnemonic() const noexcept
{
    return _mnemonic;
}

void Control::SetFlowDirection(FlowDirection direction) noexcept
{
    if (_explicitFlowDirection.has_value() && _explicitFlowDirection.value() == direction)
    {
        return;
    }

    const auto invalidateGeometry = ControlModelQueryAccess::InvalidateGeometry(*this);
    _explicitFlowDirection        = direction;
    OnFlowDirectionChanged();
}

void Control::ClearFlowDirection() noexcept
{
    if (! _explicitFlowDirection.has_value())
    {
        return;
    }

    const auto invalidateGeometry = ControlModelQueryAccess::InvalidateGeometry(*this);
    _explicitFlowDirection.reset();
    OnFlowDirectionChanged();
}

bool Control::HasExplicitFlowDirection() const noexcept
{
    return _explicitFlowDirection.has_value();
}

FlowDirection Control::GetFlowDirection() const noexcept
{
    const Failure::Scope outerFailureScope;
    if (_explicitFlowDirection.has_value())
    {
        return _explicitFlowDirection.value();
    }

    return _parent ? _parent->GetFlowDirection() : _detachedFlowDirection.value_or(FlowDirection::LeftToRight);
}

bool Control::IsRightToLeft() const noexcept
{
    return GetFlowDirection() == FlowDirection::RightToLeft;
}

void Control::SetDensity(Density density) noexcept
{
    if (_explicitDensity.has_value() && _explicitDensity.value() == density)
    {
        return;
    }

    const auto invalidateGeometry = ControlModelQueryAccess::InvalidateGeometry(*this);
    _explicitDensity              = density;
    OnDensityChanged();
}

void Control::ClearDensity() noexcept
{
    if (! _explicitDensity.has_value())
    {
        return;
    }

    const auto invalidateGeometry = ControlModelQueryAccess::InvalidateGeometry(*this);
    _explicitDensity.reset();
    OnDensityChanged();
}

bool Control::HasExplicitDensity() const noexcept
{
    return _explicitDensity.has_value();
}

Density Control::GetDensity() const noexcept
{
    const Failure::Scope outerFailureScope;
    if (_explicitDensity.has_value())
    {
        return _explicitDensity.value();
    }

    if (_parent)
    {
        return _parent->GetDensity();
    }

    return _host ? _host->GetTheme().density : _detachedDensity.value_or(Density::Standard);
}

bool Control::IsCompactDensity() const noexcept
{
    return GetDensity() == Density::Compact;
}

void Control::SetConnectedAnimationKey(std::wstring key)
{
    // Read when a PageHost starts a transition, never painted.
    Assign(_connectedAnimationKey, std::move(key), Affects::None);
}

std::wstring_view Control::GetConnectedAnimationKey() const noexcept
{
    return _connectedAnimationKey;
}

void Control::SetAccessibleName(std::wstring name)
{
    const Failure::Scope outerFailureScope;
    Assign(_accessibleName, std::move(name), Affects::SemanticName);
}

std::wstring_view Control::GetAccessibleName() const noexcept
{
    return _accessibleName;
}

void Control::SetAccessibleHelpText(std::wstring helpText)
{
    const Failure::Scope outerFailureScope;
    Assign(_accessibleHelpText, std::move(helpText), Affects::SemanticName);
}

std::wstring_view Control::GetAccessibleHelpText() const noexcept
{
    return _accessibleHelpText;
}

HRESULT Control::SetAccessibleFormProperties(Control* label, bool required, bool dataValid, std::wstring itemStatus) noexcept
{
    const Failure::Scope outerFailureScope;
    if (label == this)
        return E_INVALIDARG;
    if (GetAccessibleLabelledBy() == label && IsAccessibleRequiredForForm() == required && IsAccessibleDataValidForForm() == dataValid &&
        GetAccessibleItemStatus() == itemStatus)
        return S_FALSE;
    try
    {
        std::optional<AccessibleFormProperties> properties;
        if (label || required || ! dataValid || ! itemStatus.empty())
        {
            properties.emplace();
            properties->label = label;
            if (label)
                properties->labelLifetime = GetControlLifetimeToken(*label);
            properties->required   = required;
            properties->dataValid  = dataValid;
            properties->itemStatus = std::move(itemStatus);
        }
        if (! _sideState && properties)
            _sideState = std::make_unique<SideState>();
        if (_sideState)
            _sideState->form.swap(properties);
        // Presentation metadata UI Automation reads (labelled-by, required, valid, item status); nothing paints it. Routed as
        // Control::Assign routes a semantic change, so an embedded view still prepares and republishes.
        RouteAffects(Affects::SemanticState);
        return S_OK;
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
}

Control* Control::GetAccessibleLabelledBy() const noexcept
{
    const AccessibleFormProperties* const form = _sideState && _sideState->form ? &*_sideState->form : nullptr;
    return form && ! form->labelLifetime.expired() ? form->label : nullptr;
}

bool Control::IsAccessibleRequiredForForm() const noexcept
{
    return _sideState && _sideState->form && _sideState->form->required;
}

bool Control::IsAccessibleDataValidForForm() const noexcept
{
    return ! _sideState || ! _sideState->form || _sideState->form->dataValid;
}

std::wstring_view Control::GetAccessibleItemStatus() const noexcept
{
    return _sideState && _sideState->form ? std::wstring_view(_sideState->form->itemStatus) : std::wstring_view{};
}

void Control::SetAccessibleAutomationId(std::wstring automationId)
{
    const Failure::Scope outerFailureScope;
    Assign(_accessibleAutomationId, std::move(automationId), Affects::SemanticName);
}

std::wstring_view Control::GetAccessibleAutomationId() const noexcept
{
    return _accessibleAutomationId;
}

void Control::SetAccessibilityRole(AccessibilityRole role) noexcept
{
    const Failure::Scope outerFailureScope;
    // The control type and patterns UI Automation reports: a state, never painted.
    Assign(_accessibilityRole, role, Affects::SemanticState);
}

AccessibilityRole Control::GetAccessibilityRole() const noexcept
{
    return _accessibilityRole;
}

void Control::SetAccessibleInvoke(std::function<void(ControlHost&)> onInvoke)
{
    if (! onInvoke)
    {
        SetAccessibleInvokeResult({});
        return;
    }
    SetAccessibleInvokeResult([onInvoke = std::move(onInvoke)](ControlHost& host)
    {
        onInvoke(host);
        return S_OK;
    });
}

void Control::SetAccessibleInvokeResult(std::function<HRESULT(ControlHost&)> onInvoke)
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    ReplaceControlCallback(_onAccessibleInvoke, std::move(onInvoke));
    if (lifetime.expired())
    {
        return;
    }
    if (ControlHost* const host = GetHost())
    {
        RefreshWindowHostAccessibilitySnapshot(host->GetHwnd(), host);
    }
}

bool Control::SupportsAccessibleInvoke() const noexcept
{
    return static_cast<bool>(_onAccessibleInvoke);
}

bool Control::InvokeAccessible(ControlHost& host)
{
    return SUCCEEDED(InvokeAccessibleResult(host));
}

HRESULT Control::InvokeAccessibleResult(ControlHost& host) noexcept
try
{
    const Failure::Scope outerFailureScope;
    if (! _onAccessibleInvoke || ! IsVisible())
        return UIA_E_NOTSUPPORTED;
    if (! IsEnabled())
        return UIA_E_ELEMENTNOTENABLED;
    const auto onAccessibleInvoke = _onAccessibleInvoke;
    return (*onAccessibleInvoke)(host);
}
catch (const std::bad_alloc&)
{
    Failure::FailAllocation();
}
catch (const std::exception&)
{
    Failure::FailUnexpected();
}

void Control::SetOnContextMenu(std::function<void(POINT screenPoint, bool keyboardInvocation)> onContextMenu)
{
    ReplaceControlCallback(_onContextMenu, std::move(onContextMenu));
}

void Control::InvalidateHitTest() noexcept
{
    if (_host)
    {
        // What a hit test reads of this control moved (a popup, a scroll offset, a separator, a declared Affects::Hit), and
        // the bounding rectangles UI Automation publishes read the same geometry: the host's geometry path marks it (W8.2).
        const uint64_t hitBefore         = _host->_hitRevision;
        const uint64_t interactionBefore = _host->_interactionRevision;
        _host->AdvanceHitRevision();
        NoteAccessibilityGeometryMove(*this, interactionBefore, hitBefore);
    }
}

void ControlModelQueryAccess::InvalidateHitTestForScroll(Control& control) noexcept
{
    if (ControlHost* const host = control._host)
    {
        const uint64_t hitBefore         = host->_hitRevision;
        const uint64_t interactionBefore = host->_interactionRevision;
        host->AdvanceHitRevision();
        NoteAccessibilityScrollMove(control, interactionBefore, hitBefore);
    }
}

void Control::RouteAffects(Affects affects) noexcept
{
    RouteAffectsAt(affects, static_cast<uint8_t>(HitRevisionSite::Assign));
}

// The routing of a changed assignment (UI_ControlsAndLayout.md, "Assigning a property"). Each step can run the application's
// code (an embedded invalidation callback, an accessibility event) that destroys this control, so each later step first
// checks that it is still alive.
void Control::RouteAffectsAt(Affects affects, uint8_t hitRevisionSite) noexcept
{
    if (affects == Affects::None)
        return;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    // What UI Automation publishes of this assignment (W8.2): a name or a value marks this control's record; a hit change, and a
    // painted change that declared no semantic aspect (a color, a scroll extent: drawn geometry a bounding rectangle may follow),
    // mark its geometry; a state is a whole-window mutation (patterns, control type, focus). The invalidations below declare
    // what they repaint, so they do not by themselves make the next publication whole.
    const bool semantic = HasAffects(affects, Affects::SemanticName | Affects::SemanticValue | Affects::SemanticState);
    if (HasAffects(affects, Affects::Hit))
        NoteHitTestChange(*this, static_cast<HitRevisionSite>(hitRevisionSite)); // marks its geometry (InvalidateHitTest)
    else if (HasAffects(affects, Affects::Paint) && ! semantic)
        NoteAccessibilityRecordChange(*this, AccessibilityRecordAspect::Geometry);
    if (HasAffects(affects, Affects::Layout))
    {
        const AttestedInvalidation declared(GetHost());
        // W6.3: its ancestors wait for the cutoff check before the next preparation or measurement reads them.
        LayoutScopeAccess::InvalidateMeasureOfAssignment(*this);
        if (lifetime.expired())
            return;
    }
    if (HasAffects(affects, Affects::Paint))
    {
        const AttestedInvalidation declared(GetHost());
        RequestInvalidate();
        if (lifetime.expired())
            return;
    }
    // A state can change patterns and focus (General); a name or value cannot, and marks its record. An embedded view publishes
    // at the application's UpdateAccessibility after a preparation, so a change it has not repainted asks for one.
    if (semantic)
    {
        if (ControlHost* const host = GetHost())
        {
            if (host->IsEmbedded() && ! HasAffects(affects, Affects::Paint))
            {
                const AttestedInvalidation declared(host);
                RequestInvalidate();
                if (lifetime.expired() || GetHost() != host)
                    return;
            }
            if (HasAffects(affects, Affects::SemanticState))
                RefreshWindowHostAccessibilitySnapshot(host->GetHwnd(), host, AccessibilityMutationKind::General);
            else
            {
                if (HasAffects(affects, Affects::SemanticName))
                    NoteAccessibilityRecordChange(*this, AccessibilityRecordAspect::Name);
                if (HasAffects(affects, Affects::SemanticValue))
                    NoteAccessibilityRecordChange(*this, AccessibilityRecordAspect::Value);
            }
        }
    }
}

namespace
{
// Classes outside the library that declared their hit test reported, each by the exact type whose constructor declared it.
// Bounded and allocation-free: a declaration that does not fit leaves its class unreported, which only turns reuse off.
constexpr size_t kMaxDeclaredHitTypes = 256u;
std::array<const std::type_info*, kMaxDeclaredHitTypes> g_declaredHitTypes{};
size_t g_declaredHitTypeCount  = 0u;
SRWLOCK g_declaredHitTypesLock = SRWLOCK_INIT;

[[nodiscard]] bool IsDeclaredHitType(const std::type_info& type) noexcept
{
    AcquireSRWLockShared(&g_declaredHitTypesLock);
    const auto release = wil::scope_exit([]() noexcept { ReleaseSRWLockShared(&g_declaredHitTypesLock); });
    for (size_t index = 0u; index < g_declaredHitTypeCount; ++index)
        if (*g_declaredHitTypes[index] == type)
            return true;
    return false;
}
} // namespace

void Control::DeclareHitTestReported() noexcept
{
    // In a constructor typeid(*this) is the class being constructed, so the declaration covers exactly that class.
    const std::type_info& type = typeid(*this);
    if (! IsDeclaredHitType(type))
    {
        AcquireSRWLockExclusive(&g_declaredHitTypesLock);
        const auto release = wil::scope_exit([]() noexcept { ReleaseSRWLockExclusive(&g_declaredHitTypesLock); });
        bool present       = false;
        for (size_t index = 0u; index < g_declaredHitTypeCount && ! present; ++index)
            present = *g_declaredHitTypes[index] == type;
        if (! present && g_declaredHitTypeCount < g_declaredHitTypes.size())
            g_declaredHitTypes[g_declaredHitTypeCount++] = &type;
    }
    // Declared while attached (not from a constructor): the host stops counting it once its exact type is declared.
    if (_host && (_hitTestReporting & kHitTestCounted) != 0u && IsHitTestReported())
    {
        --_host->_unreportedHitControls;
        _hitTestReporting = static_cast<uint8_t>(_hitTestReporting & ~kHitTestCounted);
    }
}

// The library's own control classes report every change their hit testing reads: bounds, visibility, enabled state and
// tree membership move the interaction revision, anything else calls InvalidateHitTest (UI_InputAndAccessibility.md,
// "Pointer hit result"). Only the exact class counts: a subclass defined elsewhere may override hit testing with state the
// host cannot see, so it is reported only when its own constructor declares so. A new library control class is added here.
bool Control::IsHitTestReported() const noexcept
{
    static const std::array<const std::type_info*, 36u> kLibraryTypes{
        &typeid(Panel),       &typeid(PageHost),      &typeid(CardPanel),       &typeid(Label),          &typeid(Separator),
        &typeid(Button),      &typeid(Toggle),        &typeid(Checkbox),        &typeid(RadioButton),    &typeid(RadioButtons),
        &typeid(ProgressBar), &typeid(PageIndicator), &typeid(ThroughputGraph), &typeid(Slider),         &typeid(Toolbar),
        &typeid(MenuBar),     &typeid(TabControl),    &typeid(ColorSwatch),     &typeid(RichTextEditor), &typeid(TextField),
        &typeid(ComboBox),    &typeid(TagPicker),     &typeid(StatusStrip),     &typeid(PopupLayer),     &typeid(StackPanel),
        &typeid(FormField),   &typeid(FormPanel),     &typeid(FlexPanel),       &typeid(ScrollPanel),    &typeid(TooltipLayer),
        &typeid(Tree),        &typeid(Grid),          &typeid(Splitter),        &typeid(NumericStepper), &typeid(ColorPicker),
        &typeid(Expander),
    };
    const std::type_info& type = typeid(*this);
    return std::ranges::any_of(kLibraryTypes, [&type](const std::type_info* library) noexcept { return *library == type; }) || IsDeclaredHitType(type);
}

namespace
{
// Classes outside the library that declared their painted extent (DeclarePaintOverhang), each by the exact type whose
// constructor declared it; bounded as the hit-test declarations: one that does not fit leaves its class undeclared.
std::array<const std::type_info*, kMaxDeclaredHitTypes> g_declaredPaintTypes{};
size_t g_declaredPaintTypeCount  = 0u;
SRWLOCK g_declaredPaintTypesLock = SRWLOCK_INIT;
bool g_paintRegionsEnabled       = true;

[[nodiscard]] bool IsDeclaredPaintType(const std::type_info& type) noexcept
{
    AcquireSRWLockShared(&g_declaredPaintTypesLock);
    const auto release = wil::scope_exit([]() noexcept { ReleaseSRWLockShared(&g_declaredPaintTypesLock); });
    for (size_t index = 0u; index < g_declaredPaintTypeCount; ++index)
        if (*g_declaredPaintTypes[index] == type)
            return true;
    return false;
}

// The library's own classes, whose painted extent the library declares (the hit-test list: the same classes).
[[nodiscard]] bool IsLibraryControlType(const std::type_info& type) noexcept
{
    static const std::array<const std::type_info*, 36u> kLibraryTypes{
        &typeid(Panel),       &typeid(PageHost),      &typeid(CardPanel),       &typeid(Label),          &typeid(Separator),
        &typeid(Button),      &typeid(Toggle),        &typeid(Checkbox),        &typeid(RadioButton),    &typeid(RadioButtons),
        &typeid(ProgressBar), &typeid(PageIndicator), &typeid(ThroughputGraph), &typeid(Slider),         &typeid(Toolbar),
        &typeid(MenuBar),     &typeid(TabControl),    &typeid(ColorSwatch),     &typeid(RichTextEditor), &typeid(TextField),
        &typeid(ComboBox),    &typeid(TagPicker),     &typeid(StatusStrip),     &typeid(PopupLayer),     &typeid(StackPanel),
        &typeid(FormField),   &typeid(FormPanel),     &typeid(FlexPanel),       &typeid(ScrollPanel),    &typeid(TooltipLayer),
        &typeid(Tree),        &typeid(Grid),          &typeid(Splitter),        &typeid(NumericStepper), &typeid(ColorPicker),
        &typeid(Expander),
    };
    return std::ranges::any_of(kLibraryTypes, [&type](const std::type_info* library) noexcept { return *library == type; });
}

[[nodiscard]] bool IsUnboundedOverhang(const PaintOverhang& overhang) noexcept
{
    return ! std::isfinite(overhang.left) || ! std::isfinite(overhang.top) || ! std::isfinite(overhang.right) || ! std::isfinite(overhang.bottom);
}

[[nodiscard]] D2D1_RECT_F UnionRect(const D2D1_RECT_F& a, const D2D1_RECT_F& b) noexcept
{
    return D2D1::RectF((std::min)(a.left, b.left), (std::min)(a.top, b.top), (std::max)(a.right, b.right), (std::max)(a.bottom, b.bottom));
}

[[nodiscard]] bool IsEmptyExtent(const D2D1_RECT_F& rect) noexcept
{
    return ! (rect.right > rect.left) || ! (rect.bottom > rect.top);
}

// W5.12: an extent mapped to the view that has no area but is not inverted: a control whose edge lies on a viewport's edge.
// Where that line falls inside a device pixel, the viewport's antialiased clip and the control's ink each cover part of that
// pixel, and Direct2D inks it (it multiplies the two coverages): it is damage, which AddDip snaps outward to that pixel. On a
// pixel boundary it snaps to nothing.
[[nodiscard]] bool IsInvertedExtent(const D2D1_RECT_F& rect) noexcept
{
    return ! (rect.right >= rect.left) || ! (rect.bottom >= rect.top);
}

[[nodiscard]] bool IsFiniteExtent(const D2D1_RECT_F& rect) noexcept
{
    return std::isfinite(rect.left) && std::isfinite(rect.top) && std::isfinite(rect.right) && std::isfinite(rect.bottom);
}

[[nodiscard]] bool Meets(const RECT& a, const RECT& b) noexcept
{
    return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
}

[[nodiscard]] bool Encloses(const RECT& outer, const RECT& inner) noexcept
{
    return outer.left <= inner.left && outer.top <= inner.top && outer.right >= inner.right && outer.bottom >= inner.bottom;
}

// The axis-aligned box of `rect` under `transform`.
[[nodiscard]] D2D1_RECT_F TransformBox(const D2D1_MATRIX_3X2_F& transform, const D2D1_RECT_F& rect) noexcept
{
    if (transform._12 == 0.0f && transform._21 == 0.0f)
    {
        const float x0 = rect.left * transform._11 + transform._31;
        const float x1 = rect.right * transform._11 + transform._31;
        const float y0 = rect.top * transform._22 + transform._32;
        const float y1 = rect.bottom * transform._22 + transform._32;
        return D2D1::RectF((std::min)(x0, x1), (std::min)(y0, y1), (std::max)(x0, x1), (std::max)(y0, y1));
    }
    const std::array<D2D1_POINT_2F, 4u> corners{
        D2D1::Point2F(rect.left, rect.top), D2D1::Point2F(rect.right, rect.top), D2D1::Point2F(rect.left, rect.bottom), D2D1::Point2F(rect.right, rect.bottom)};
    D2D1_RECT_F box = D2D1::RectF(std::numeric_limits<float>::infinity(),
                                  std::numeric_limits<float>::infinity(),
                                  -std::numeric_limits<float>::infinity(),
                                  -std::numeric_limits<float>::infinity());
    for (const D2D1_POINT_2F& corner : corners)
    {
        const float x = corner.x * transform._11 + corner.y * transform._21 + transform._31;
        const float y = corner.x * transform._12 + corner.y * transform._22 + transform._32;
        box           = D2D1::RectF((std::min)(box.left, x), (std::min)(box.top, y), (std::max)(box.right, x), (std::max)(box.bottom, y));
    }
    return box;
}
} // namespace

PaintOverhang Control::GetPaintOverhang(const ControlHost& /*host*/) const noexcept
{
    switch (PaintExtentAccess::Kind(*this))
    {
        case PaintKind::Unresolved:
        case PaintKind::Plain: return {};
        case PaintKind::PageHost:
        {
            // W5.6: everything a page transition draws is clipped to the PageHost's bounds: no reach while it runs.
            const auto* page = dynamic_cast<const PageHost*>(this);
            if (page && page->HasActiveTransition())
                return {};
            return {kLibraryPaintReachDip, kLibraryPaintReachDip, kLibraryPaintReachDip, kLibraryPaintReachDip};
        }
        case PaintKind::ComboBox:
        {
            // The open popup paints in the overlay pass, with its shadow and backdrop, outside the box: unbounded while open.
            const auto* combo = dynamic_cast<const ComboBox*>(this);
            if (combo && combo->IsPopupOpen())
                return {std::numeric_limits<float>::infinity(), 0.0f, 0.0f, 0.0f};
            return {kLibraryPaintReachDip, kLibraryPaintReachDip, kLibraryPaintReachDip, kLibraryPaintReachDip};
        }
        case PaintKind::Library:
        {
            // A Selector button's ring is drawn at its 6 DIP corner radius, and DrawRawFocusRing scales the ring's offset and
            // stroke by radius / 4: the outer stroke's outside edge lies 3 x 1.5 = 4.5 DIP out (finding E1).
            const auto* button = dynamic_cast<const Button*>(this);
            if (button && button->GetVariant() == ButtonVariant::Selector)
            {
                constexpr float reach = 3.0f * (6.0f / kButtonCornerRadiusDip);
                return {reach, reach, reach, reach};
            }
            // A tooltip layer placed in a control tree paints its tooltip at its origin, clamped to the view, wherever that is
            // and not within its bounds: unbounded while it has text to paint.
            const auto* tooltip = dynamic_cast<const TooltipLayer*>(this);
            if (tooltip && ! tooltip->GetTooltipText().empty())
                return {std::numeric_limits<float>::infinity(), 0.0f, 0.0f, 0.0f};
            break;
        }
        case PaintKind::Panel:
        case PaintKind::ScrollPanel:
        case PaintKind::PopupLayer: break;
    }
    return {kLibraryPaintReachDip, kLibraryPaintReachDip, kLibraryPaintReachDip, kLibraryPaintReachDip};
}

void Control::DeclarePaintOverhang() noexcept
{
    // In a constructor typeid(*this) is the class being constructed, so the declaration covers exactly that class.
    const std::type_info& type = typeid(*this);
    if (! IsDeclaredPaintType(type))
    {
        AcquireSRWLockExclusive(&g_declaredPaintTypesLock);
        const auto release = wil::scope_exit([]() noexcept { ReleaseSRWLockExclusive(&g_declaredPaintTypesLock); });
        bool present       = false;
        for (size_t index = 0u; index < g_declaredPaintTypeCount && ! present; ++index)
            present = *g_declaredPaintTypes[index] == type;
        if (! present && g_declaredPaintTypeCount < g_declaredPaintTypes.size())
            g_declaredPaintTypes[g_declaredPaintTypeCount++] = &type;
    }
    // Declared while attached (not from a constructor): resolved again, and every cached extent of the host is stale.
    if (_host)
    {
        PaintExtentAccess::Resolve(*this);
        ++_host->_paintTopologyRevision;
    }
}

namespace Detail
{
bool PaintRegionsEnabled() noexcept
{
    return g_paintRegionsEnabled;
}
void SetPaintRegionsEnabledForTest(bool enabled) noexcept
{
    g_paintRegionsEnabled = enabled;
}
void SetSurfaceBackdropCopyFailureForTest(bool enabled) noexcept
{
    t_surfaceBackdropCopyFails = enabled;
}
void SetSurfaceBackdropPaddingRunRefusedForTest(bool refused) noexcept
{
    t_surfaceBackdropPaddingRunRefused = refused;
}
namespace
{
PaintObserverForTest g_paintObserver = nullptr;
void* g_paintObserverContext         = nullptr;
} // namespace
void SetPaintObserverForTest(PaintObserverForTest observer, void* context) noexcept
{
    g_paintObserver        = observer;
    g_paintObserverContext = context;
}
PaintObserverForTest GetPaintObserverForTest(void*& context) noexcept
{
    context = g_paintObserverContext;
    return g_paintObserver;
}
namespace
{
void (*g_fullRegionObserver)() noexcept = nullptr;
} // namespace
void SetFullRegionObserverForTest(void (*observer)() noexcept) noexcept
{
    g_fullRegionObserver = observer;
}
void NoteFullRegionForTest() noexcept
{
    if (g_fullRegionObserver) [[unlikely]]
        g_fullRegionObserver();
}
} // namespace Detail

void PaintExtentAccess::Resolve(Control& control) noexcept
{
    PaintKind kind = PaintKind::Plain;
    if (dynamic_cast<const PageHost*>(&control))
        kind = PaintKind::PageHost;
    else if (dynamic_cast<const ScrollPanel*>(&control))
        kind = PaintKind::ScrollPanel;
    else if (dynamic_cast<const PopupLayer*>(&control))
        kind = PaintKind::PopupLayer;
    else if (dynamic_cast<const Panel*>(&control))
        kind = PaintKind::Panel;
    else if (dynamic_cast<const ComboBox*>(&control))
        kind = PaintKind::ComboBox;
    else if (dynamic_cast<const Label*>(&control) || dynamic_cast<const Separator*>(&control) || dynamic_cast<const Button*>(&control) ||
             dynamic_cast<const ProgressBar*>(&control) || dynamic_cast<const PageIndicator*>(&control) || dynamic_cast<const ThroughputGraph*>(&control) ||
             dynamic_cast<const Slider*>(&control) || dynamic_cast<const MenuBar*>(&control) || dynamic_cast<const ColorSwatch*>(&control) ||
             dynamic_cast<const RichTextEditor*>(&control) || dynamic_cast<const TextField*>(&control) || dynamic_cast<const StatusStrip*>(&control) ||
             dynamic_cast<const TooltipLayer*>(&control) || dynamic_cast<const Tree*>(&control) || dynamic_cast<const Grid*>(&control) ||
             dynamic_cast<const Splitter*>(&control))
        kind = PaintKind::Library;
    control._paintKind         = static_cast<uint8_t>(kind);
    const std::type_info& type = typeid(control);
    const bool declared        = IsLibraryControlType(type) || IsDeclaredPaintType(type);
    // Only the library classes themselves: a subclass may draw text of its own outside the clip.
    const bool clipsText = type == typeid(Tree) || type == typeid(Grid) || type == typeid(TextField) || type == typeid(ComboBox) ||
                           type == typeid(RichTextEditor) || type == typeid(TabControl);
    // TagPicker draws its field's frame in the hover colours of its inner ComboBox (finding B1; the sweep found no other
    // library Paint that reads another control's hover).
    const bool paintsInnerHover = dynamic_cast<const TagPicker*>(&control) != nullptr;
    control._paintFlags         = static_cast<uint8_t>((control._paintFlags & ~(kDeclared | kClipsText | kPaintsInnerHover)) | (declared ? kDeclared : 0u) |
                                                       (clipsText ? kClipsText : 0u) | (paintsInnerHover ? kPaintsInnerHover : 0u));
}

bool PaintExtentAccess::OwnExtent(const ControlHost& host, const Control& control, D2D1_RECT_F& extent) noexcept
{
    if (! IsDeclared(control) || (control._paintFlags & kInkEscaped) != 0u || Kind(control) == PaintKind::Unresolved)
        return false;
    const PaintOverhang overhang = control.GetPaintOverhang(host);
    if (IsUnboundedOverhang(overhang))
        return false;
    const D2D1_RECT_F bounds = control._bounds;
    extent                   = D2D1::RectF(bounds.left - (std::max)(0.0f, overhang.left),
                                           bounds.top - (std::max)(0.0f, overhang.top),
                                           bounds.right + (std::max)(0.0f, overhang.right),
                                           bounds.bottom + (std::max)(0.0f, overhang.bottom));
    return IsFiniteExtent(extent);
}

bool PaintExtentAccess::CoverOverSibling(const ControlHost& host, const Control& control, D2D1_RECT_F& cover) noexcept
{
    // W5.6 review 3, finding 1: a later panel covers by its descendants too (a floating button in a group panel left at empty
    // bounds). The walk runs once per transition, at its first painted frame (FullyVisibleInPage), over the visible subtree of
    // each later sibling: no allocation, one visit per visible descendant.
    bool any = false;
    cover    = D2D1::RectF();
    if (! AddSubtreeCover(host, control, 0.0f, nullptr, cover, any))
        return false;
    if (! any)
        cover = control._bounds; // empty: overlaps nothing
    return true;
}

bool PaintExtentAccess::AddSubtreeCover(
    const ControlHost& host, const Control& control, float shift, const D2D1_RECT_F* clip, D2D1_RECT_F& cover, bool& any) noexcept
{
    const auto include = [shift, clip, &cover, &any](D2D1_RECT_F rect) noexcept
    {
        rect.top -= shift;
        rect.bottom -= shift;
        if (clip)
            rect = D2D1::RectF(
                (std::max)(rect.left, clip->left), (std::max)(rect.top, clip->top), (std::min)(rect.right, clip->right), (std::min)(rect.bottom, clip->bottom));
        if (IsEmptyExtent(rect))
            return;
        cover = any ? UnionRect(cover, rect) : rect;
        any   = true;
    };
    // A control moved by a render transform is taken by its painted extent under that transform, its subtree included.
    if (RenderEffectsAccess::Has(control) && RenderEffectsAccess::Current(control).transformed)
    {
        D2D1_RECT_F extent{};
        if (! Extent(host, control, extent))
            return false;
        include(extent);
        return true;
    }
    // W5.6 review 2: the library's reach (a focus ring a control draws only while focused) is not counted, nor is anything of
    // a control that declared nothing: its bounds. An overhang a class outside the library declared counts; an unbounded
    // reach (an open ComboBox's list, a TooltipLayer with text, an infinite overhang) covers everything. A panel's own bounds
    // always count (whether it paints a background is not known here: counting them refuses a flight, the safe side).
    const D2D1_RECT_F bounds   = control._bounds;
    const std::type_info& type = typeid(control);
    const bool library         = IsLibraryControlType(type);
    const PaintKind kind       = Kind(control);
    if (kind != PaintKind::Unresolved && (library || IsDeclaredPaintType(type)))
    {
        const PaintOverhang overhang = control.GetPaintOverhang(host);
        if (IsUnboundedOverhang(overhang))
            return false;
        if (library)
            include(bounds);
        else
        {
            const D2D1_RECT_F reach = D2D1::RectF(bounds.left - (std::max)(0.0f, overhang.left),
                                                  bounds.top - (std::max)(0.0f, overhang.top),
                                                  bounds.right + (std::max)(0.0f, overhang.right),
                                                  bounds.bottom + (std::max)(0.0f, overhang.bottom));
            if (! IsFiniteExtent(reach))
                return false;
            include(reach);
        }
    }
    else
        include(bounds);
    if (kind == PaintKind::PageHost)
    {
        // In transition it draws inside its bounds alone; at rest its page is drawn as a panel's children are.
        const auto& pageHost      = static_cast<const PageHost&>(control);
        const Control* const page = pageHost.GetPage();
        if (pageHost.HasActiveTransition() || ! page || ! page->_visible)
            return true;
        return AddSubtreeCover(host, *page, shift, clip, cover, any);
    }
    if (kind != PaintKind::Panel && kind != PaintKind::ScrollPanel && kind != PaintKind::PopupLayer)
        return true;
    // A ScrollPanel draws its content moved by its offset and cut to its viewport; a PopupLayer's children are overlay
    // content, which no viewport cuts (they keep the offset, as LocalExtent maps them).
    float childShift = shift;
    D2D1_RECT_F viewport{};
    const D2D1_RECT_F* childClip = kind == PaintKind::PopupLayer ? nullptr : clip;
    if (kind == PaintKind::ScrollPanel)
    {
        const auto& scroll = static_cast<const ScrollPanel&>(control);
        viewport           = scroll.GetViewportRect();
        viewport.top -= shift;
        viewport.bottom -= shift;
        if (clip)
            viewport = D2D1::RectF((std::max)(viewport.left, clip->left),
                                   (std::max)(viewport.top, clip->top),
                                   (std::min)(viewport.right, clip->right),
                                   (std::min)(viewport.bottom, clip->bottom));
        childClip  = &viewport;
        childShift = shift + Detail::ScrollFeelAccess::DrawnScrollOffset(scroll);
    }
    for (const std::unique_ptr<Control>& child : static_cast<const Panel&>(control)._children)
    {
        if (child && child->_visible && ! AddSubtreeCover(host, *child, childShift, childClip, cover, any))
            return false;
    }
    return true;
}

bool PaintExtentAccess::Extent(const ControlHost& host, const Control& control, D2D1_RECT_F& extent) noexcept
{
    if (! LocalExtent(host, control, extent))
        return false;
    // W5.3: what the parent sees of it is its local extent under its render effects. Overlay content (a PopupLayer's children)
    // is drawn under its ancestors' transforms only, never their clips or opacities: a subtree holding some keeps its whole
    // extent under the transform (conservative: its other content is not cut by the clip either).
    RenderEffectsAccess::Apply(control, HoldsOverlay(control), extent);
    return true;
}

bool PaintExtentAccess::ChildrenMayHitOutside(const Panel& panel, D2D1_POINT_2F point) noexcept
{
    const ControlHost* const host = panel._host;
    if (! RenderEffectsAccess::AnyAlive() || ! host || ! panel._visible || ! panel._enabled)
        return false;
    D2D1_RECT_F extent{};
    const bool bounded = LocalExtent(*host, panel, extent);
    if (! panel._paintExtent.effects)
        return false;
    return ! bounded || (point.x >= extent.left && point.x < extent.right && point.y >= extent.top && point.y < extent.bottom);
}

bool PaintExtentAccess::HoldsOverlay(const Control& control) noexcept
{
    // After LocalExtent computed the panel's extent (its cached overlay flag).
    const PaintKind kind = Kind(control);
    return kind == PaintKind::PopupLayer ||
           ((kind == PaintKind::Panel || kind == PaintKind::ScrollPanel) && static_cast<const Panel&>(control)._paintExtent.overlay);
}

bool PaintExtentAccess::LocalExtent(const ControlHost& host, const Control& control, D2D1_RECT_F& extent) noexcept
{
    const PaintKind kind = Kind(control);
    if (kind == PaintKind::PageHost)
    {
        // W5.6: a transition draws inside the PageHost's bounds alone (its own extent, no reach while it runs); at rest the
        // PageHost reaches as far as its page does, as a panel reaches as far as its children. A transition's start and end
        // make every cached extent of the host stale (PageHost::SetPage, PageHost::FinishTransition).
        if (! OwnExtent(host, control, extent))
            return false;
        const auto& pageHost = static_cast<const PageHost&>(control);
        if (pageHost.HasActiveTransition())
            return true;
        const Control* const page = pageHost.GetPage();
        if (! page || ! page->_visible)
            return true;
        D2D1_RECT_F pageExtent{};
        if (! Extent(host, *page, pageExtent))
            return false;
        if (! IsEmptyExtent(pageExtent))
            extent = UnionRect(extent, pageExtent);
        return true;
    }
    if (kind != PaintKind::Panel && kind != PaintKind::ScrollPanel && kind != PaintKind::PopupLayer)
        return OwnExtent(host, control, extent);
    const auto& panel = static_cast<const Panel&>(control);
    auto& cached      = panel._paintExtent;
    if (cached.valid && cached.topology == host._paintTopologyRevision)
    {
        extent = cached.rect;
        return ! cached.unbounded;
    }
    D2D1_RECT_F rect = D2D1::RectF();
    bool unbounded   = ! OwnExtent(host, control, rect);
    bool overlay     = kind == PaintKind::PopupLayer;
    // A ScrollPanel's content is drawn translated by its offset: its overlay content (below) is mapped by it.
    const float offset = kind == PaintKind::ScrollPanel ? Detail::ScrollFeelAccess::DrawnScrollOffset(static_cast<const ScrollPanel&>(control)) : 0.0f;
    // W5.3: whether the subtree holds render effects (Panel::HitTest tests its children outside its bounds only then). An
    // unbounded subtree still finds it out, from its children's own cached extents.
    bool effects = false;
    // W5.5: a child of a layout glide extends the panel where it is drawn too (an overshoot outside the panel included).
    const Control::SideState::LayoutGlide* const glide = panel._sideState ? PaintedLayoutGlide(host, panel) : nullptr;
    for (const std::unique_ptr<Control>& child : panel._children)
    {
        if (! child || ! child->_visible)
            continue;
        D2D1_RECT_F childExtent{};
        bool childBounded = Extent(host, *child, childExtent);
        if (glide && childBounded) [[unlikely]]
        {
            RenderEffectsAccess::Sample drawn{};
            if (glide->Visual(host, *child, glide->shownUs, drawn) && ! IsEmptyExtent(childExtent))
            {
                const D2D1_RECT_F moved = RenderEffectsAccess::BoxOf(childExtent, drawn.matrix);
                childBounded            = IsFiniteExtent(moved);
                childExtent             = UnionRect(childExtent, moved);
            }
        }
        const PaintKind childKind = Kind(*child);
        const bool childPanel     = childKind == PaintKind::Panel || childKind == PaintKind::ScrollPanel || childKind == PaintKind::PopupLayer;
        effects                   = effects || RenderEffectsAccess::Has(*child) || (childPanel && static_cast<const Panel&>(*child)._paintExtent.effects);
        unbounded                 = unbounded || ! childBounded;
        if (unbounded)
            continue;
        const bool childOverlay = childPanel && static_cast<const Panel&>(*child)._paintExtent.overlay;
        overlay                 = overlay || childOverlay;
        if (IsEmptyExtent(childExtent))
            continue;
        // A ScrollPanel clips its content to its viewport, except overlay content (a PopupLayer's children, drawn by the overlay
        // pass through no viewport): a child that holds some extends it, at the content's offset.
        if (kind != PaintKind::ScrollPanel)
            rect = UnionRect(rect, childExtent);
        else if (childOverlay)
            rect = UnionRect(rect, D2D1::RectF(childExtent.left, childExtent.top - offset, childExtent.right, childExtent.bottom - offset));
    }
    // W5.5: the pictures of removed children extend the panel where they are drawn.
    if (glide && ! unbounded && kind != PaintKind::ScrollPanel) [[unlikely]]
    {
        for (const Control::SideState::LayoutGlide::Picture& picture : glide->pictures)
        {
            D2D1_RECT_F drawn{};
            float opacity = 0.0f;
            if (glide->PictureVisual(picture, panel._bounds, glide->shownUs, drawn, opacity))
                rect = UnionRect(rect, drawn);
        }
    }
    cached.rect      = rect;
    cached.unbounded = unbounded;
    cached.overlay   = overlay;
    cached.effects   = effects;
    cached.topology  = host._paintTopologyRevision;
    cached.valid     = true;
    extent           = rect;
    return ! unbounded;
}

bool PaintExtentAccess::MapToView(const ControlHost& host, const Control* ancestor, bool overlay, D2D1_RECT_F& rect, bool geometryOnly) noexcept
{
    for (; ancestor; ancestor = ancestor->_parent)
    {
        if (! IsDeclared(*ancestor))
            return false;
        switch (Kind(*ancestor))
        {
            case PaintKind::PageHost:
            {
                const auto* page = dynamic_cast<const PageHost*>(ancestor);
                if (! page)
                    return false;
                // W5.6: in transition its pages are drawn moved and clipped to its bounds, overlay content included: what they
                // draw lies in its bounds (a geometry query has no answer then, as before).
                if (page->HasActiveTransition())
                {
                    if (geometryOnly)
                        return false;
                    rect = page->GetBounds();
                }
                break;
            }
            case PaintKind::ScrollPanel:
            {
                const auto* scroll = static_cast<const ScrollPanel*>(ancestor);
                const float offset = Detail::ScrollFeelAccess::DrawnScrollOffset(*scroll);
                rect.top -= offset;
                rect.bottom -= offset;
                if (! overlay)
                {
                    const D2D1_RECT_F viewport = scroll->GetViewportRect();
                    rect                       = D2D1::RectF((std::max)(rect.left, viewport.left),
                                                             (std::max)(rect.top, viewport.top),
                                                             (std::min)(rect.right, viewport.right),
                                                             (std::min)(rect.bottom, viewport.bottom));
                }
                break;
            }
            case PaintKind::PopupLayer: overlay = true; break;
            case PaintKind::Unresolved: return false;
            case PaintKind::Plain:
            case PaintKind::Library:
            case PaintKind::Panel:
            case PaintKind::ComboBox: break;
        }
        // W5.3: the ancestor's render effects, after what it applies inside its own Paint (a viewport, a scroll offset).
        if (geometryOnly)
            RenderEffectsAccess::ApplyGeometry(*ancestor, overlay, rect);
        else
            RenderEffectsAccess::Apply(*ancestor, overlay, rect);
    }
    // A control in another tree than the host's root (a detached branch) is never drawn by it.
    const D2D1_RECT_F view = host.GetClientBoundsDip();
    rect =
        D2D1::RectF((std::max)(rect.left, view.left), (std::max)(rect.top, view.top), (std::min)(rect.right, view.right), (std::min)(rect.bottom, view.bottom));
    return true;
}

bool PaintExtentAccess::ViewExtent(const ControlHost& host, const Control& control, bool subtree, D2D1_RECT_F& extent) noexcept
{
    if (! Detail::PaintRegionsEnabled() || control._host != &host)
        return false;
    D2D1_RECT_F rect{};
    if (! (subtree ? Extent(host, control, rect) : OwnExtent(host, control, rect)))
        return false;
    if (! subtree)
        RenderEffectsAccess::Apply(control, false, rect); // W5.3: Extent applied them already
    // Overlay content (a PopupLayer's children) is not clipped by the viewports it is drawn through. A panel that holds some
    // has its overlay content in its extent already (Extent), and the viewports above it must not clip that part either: its
    // subtree extent is mapped as overlay (conservative: its other content is not clipped by them either).
    const bool overlay = Kind(control) == PaintKind::PopupLayer || (subtree && HoldsOverlay(control));
    if (! MapToView(host, control._parent, overlay, rect))
        return false;
    extent = rect;
    return true;
}

void MotionScheduleAccess::Request(ControlHost& host, const Control& control, uint64_t settleTickMs) noexcept
{
    // Exact library classes that state their motion only (State): a derived class may override Tick with code of its own,
    // which is never held.
    if (Facts stated; ! State(host, control, stated))
    {
        host.RequestAnimation(control);
        return;
    }
    const bool loop = settleTickMs == kMotionLoop;
    host.AddScheduleRequest(control, ControlHost::TickRequestKind::Continuous, 0u, true, loop, loop ? 0u : settleTickMs);
}

void MotionScheduleAccess::RequestMotion(ControlHost& host, const Control& control, bool loop, uint64_t settleTickMs) noexcept
{
    if (Facts stated; ! State(host, control, stated))
    {
        host.RequestAnimation(control);
        return;
    }
    host.AddScheduleRequest(control, ControlHost::TickRequestKind::Continuous, 0u, true, loop, settleTickMs);
}

void MotionScheduleAccess::RequestAt(ControlHost& host, const Control& control, uint64_t dueTickMs, bool loop, uint64_t settleTickMs) noexcept
{
    // A control has one deadline (a new one replaces the old): keep the earlier, so one field's later jump never delays
    // another's. A destroyed control's request at a reused address is not this control's.
    for (const ControlHost::TickRequest& request : host._tickRequests)
        if (request.control == &control && ! request.lifetime.expired() && request.kind == ControlHost::TickRequestKind::Deadline)
            dueTickMs = (std::min)(dueTickMs, request.dueTickMs);
    if (Facts stated; ! State(host, control, stated))
    {
        host.RequestAnimationAt(control, dueTickMs);
        return;
    }
    host.AddScheduleRequest(control, ControlHost::TickRequestKind::Deadline, dueTickMs, true, loop, settleTickMs);
}

void MotionScheduleAccess::RequestOnce(ControlHost& host, const Control& control) noexcept
{
    // A control that already has a motion request keeps its tags (its loop, its settle time, whether it is held unseen) and
    // gains the one tick (W5.4 fixes 2, L3): a plain request would strip them, and the control would be ticked as plain work,
    // seen or not. Anything else asks one plain tick.
    bool motion = false;
    for (const ControlHost::TickRequest& request : host._tickRequests)
        if (request.control == &control && ! request.lifetime.expired() && request.motion)
            motion = true;
    if (motion)
        host.AddScheduleRequest(control, ControlHost::TickRequestKind::Once, 0u, true, false, 0u);
    else
        host.RequestAnimationOnce(control);
}

#if DXUI_ENABLE_DIAGNOSTICS
namespace Detail
{
namespace
{
thread_local const std::type_info* g_motionStateTypeForTest = nullptr;
thread_local MotionStateForTestFn g_motionStateForTest      = nullptr;
} // namespace
void SetMotionStateForTest(const std::type_info* type, MotionStateForTestFn state) noexcept
{
    g_motionStateTypeForTest = state ? type : nullptr;
    g_motionStateForTest     = type ? state : nullptr;
}
} // namespace Detail
#endif

bool MotionScheduleAccess::State(const ControlHost& host, const Control& control, Facts& facts) noexcept
{
    // Exact library classes only, as Request: each tagged class states its own motion; a derived class is never asked. The
    // one exception is the test class registered with Detail::SetMotionStateForTest (diagnostics builds).
    facts                      = {};
    const std::type_info& type = typeid(control);
    if (type == typeid(ProgressBar))
        static_cast<const ProgressBar&>(control).StateMotion(host, facts.loop, facts.settleTickMs);
    else if (type == typeid(Slider))
        static_cast<const Slider&>(control).StateMotion(host, facts.loop, facts.settleTickMs);
    else if (type == typeid(ThroughputGraph))
        static_cast<const ThroughputGraph&>(control).StateMotion(host, facts.loop, facts.settleTickMs);
    else if (type == typeid(PageIndicator))
        static_cast<const PageIndicator&>(control).StateMotion(host, facts.loop, facts.settleTickMs);
    else if (type == typeid(TabControl))
        static_cast<const TabControl&>(control).StateMotion(host, facts.loop, facts.settleTickMs);
    else if (type == typeid(Button) || type == typeid(Toggle) || type == typeid(Checkbox) || type == typeid(RadioButton))
        static_cast<const Button&>(control).StateMotion(host, facts.loop, facts.settleTickMs);
    else if (type == typeid(Tree))
        static_cast<const Tree&>(control).StateMotion(host, facts.loop, facts.settleTickMs);
    else if (type == typeid(Grid))
        static_cast<const Grid&>(control).StateMotion(host, facts.loop, facts.settleTickMs);
#if DXUI_ENABLE_DIAGNOSTICS
    else if (Detail::g_motionStateTypeForTest && type == *Detail::g_motionStateTypeForTest)
        Detail::g_motionStateForTest(host, control, facts.loop, facts.settleTickMs);
#endif
    else
        return false;
    // W5.3: its render effects move under the same schedule (their frames are ticked through RenderEffectsAccess::Tick).
    RenderEffectsAccess::StateMotion(control, facts.loop, facts.settleTickMs);
    return true;
}

bool MotionScheduleAccess::IsSeen(const ControlHost& host, const Control& control) noexcept
{
    // The oracle's fresh scene holds nothing, so it shows the motion it ticked all along (Testing_Validation.md,
    // "Incremental-versus-fresh oracle").
    if (host._motionHoldOffForTest || control._host != &host)
        return true;
    // The mapping below the paint region (ViewExtent without its switch): turning regions off changes painting only.
    D2D1_RECT_F rect{};
    if (! PaintExtentAccess::OwnExtent(host, control, rect))
        return true;
    // W5.3: under the transforms and clips of its render effects and its ancestors' (an opacity holds nothing).
    RenderEffectsAccess::ApplyGeometry(control, false, rect);
    const D2D1_RECT_F view = host.GetClientBoundsDip();
    if (! (view.right > view.left) || ! (view.bottom > view.top))
        return true;
    if (! PaintExtentAccess::MapToView(host, control._parent, false, rect, true))
        return true;
    // W5.12: seen while it has a part of a device pixel. A control whose edge lies on a viewport's edge inside a pixel has no
    // area, yet the viewport's antialiased clip and its ink each cover part of that pixel, which Direct2D inks (as AddToRegion
    // takes that pixel as damage); on a pixel boundary it has no pixel and is not seen.
    if (IsInvertedExtent(rect))
        return false;
    const float scale = PaintExtentAccess::PixelScale(host);
    const auto low    = [scale](float dip) noexcept { return std::floor(dip * scale + 1.0f / 1024.0f); };
    const auto high   = [scale](float dip) noexcept { return std::ceil(dip * scale - 1.0f / 1024.0f); };
    return low(rect.left) < high(rect.right) && low(rect.top) < high(rect.bottom);
}

namespace Detail
{
namespace
{
thread_local bool g_motionCatchUpDisabledForTest = false;
} // namespace
void SetMotionCatchUpDisabledForTest(bool disabled) noexcept
{
    g_motionCatchUpDisabledForTest = disabled;
}
bool IsMotionCatchUpDisabledForTest() noexcept
{
    return g_motionCatchUpDisabledForTest;
}
} // namespace Detail

MotionScheduleAccess::CatchUpResult MotionScheduleAccess::CatchUp(ControlHost& host, bool* ticked) noexcept
{
    if (ticked)
        *ticked = false;
    if (Detail::IsMotionCatchUpDisabledForTest()) [[unlikely]]
        return CatchUpResult::Ready;
    bool any = false;
    if (! host.CatchUpShownMotion(&any))
        return CatchUpResult::HostGone;
    if (ticked)
        *ticked = any;
    if (! any || ! (host._pendingStages.page || host._pendingStages.intrinsic || host._pendingStages.content || host._pendingStages.visual))
        return CatchUpResult::Ready;
    // Library motion changes no layout; a catch-up that did is laid out once more, never in a loop.
    ++Detail::Work().frame.catchUpLayoutRepeats;
    return host.PreparePendingPageLayout() ? CatchUpResult::Ready : CatchUpResult::LayoutPending;
}

void PaintExtentAccess::ExtentChanged(const Control& control) noexcept
{
    // The control's own cached extent (a panel's) and every one above it, up to the first already stale: a stale extent's
    // ancestors are stale too, because computing an extent computes the stale extents below it first.
    const ControlHost* const host = control._host;
    if (! host)
        return;
    for (const Control* node = &control; node; node = node->_parent)
    {
        const PaintKind kind = Kind(*node);
        if (kind != PaintKind::Panel && kind != PaintKind::ScrollPanel && kind != PaintKind::PopupLayer)
            continue;
        auto& cached = static_cast<const Panel*>(node)->_paintExtent;
        if (! cached.valid || cached.topology != host->_paintTopologyRevision)
        {
            if (node == &control)
                continue; // the control's own may be stale while its ancestors are not
            return;
        }
        cached.valid = false;
    }
}

void PaintExtentAccess::AddToRegion(ControlHost& host, const Control& control, bool subtree) noexcept
{
    if (host._paintRegion.full)
        return;
    D2D1_RECT_F extent{};
    if (! ViewExtent(host, control, subtree, extent))
    {
        MarkFull(host);
        return;
    }
    if (! IsInvertedExtent(extent))
        AddDip(host, extent);
}

void PaintExtentAccess::Invalidate(ControlHost& host, const Control& control) noexcept
{
    // A control outside the library that declared its extent may change its reach with any invalidation.
    if (IsDeclared(control) && ! IsLibraryControlType(typeid(control)))
        ExtentChanged(control);
    AddToRegion(host, control, true);
    host.RequestRegionFrame();
}

void PaintExtentAccess::InvalidateInk(ControlHost& host, const Control& control, const D2D1_RECT_F& inkDip) noexcept
{
    if (! IsFiniteExtent(inkDip))
    {
        MarkFull(host);
        host.RequestRegionFrame();
        return;
    }
    if (inkDip.left == inkDip.right || inkDip.top == inkDip.bottom)
        return;
    D2D1_RECT_F own{};
    if (! Detail::PaintRegionsEnabled() || control._host != &host || (control._paintFlags & kClipsText) == 0u || inkDip.right < inkDip.left ||
        inkDip.bottom < inkDip.top || ! OwnExtent(host, control, own))
    {
        Invalidate(host, control);
        return;
    }
    // What the control draws lies inside its own extent; the ink is mapped through its ancestors as the extent is.
    D2D1_RECT_F rect = D2D1::RectF(
        (std::max)(inkDip.left, own.left), (std::max)(inkDip.top, own.top), (std::min)(inkDip.right, own.right), (std::min)(inkDip.bottom, own.bottom));
    if (IsEmptyExtent(rect))
        return;
    RenderEffectsAccess::Apply(control, false, rect); // W5.3
    if (! MapToView(host, control._parent, false, rect))
    {
        Invalidate(host, control);
        return;
    }
    if (IsEmptyExtent(rect))
        return;
    if (! host._paintRegion.full)
        AddDip(host, rect);
    host.RequestRegionFrame();
}

void PaintExtentAccess::AddHoverChange(ControlHost& host, const Control& control) noexcept
{
    AddToRegion(host, control, true);
    for (const Control* ancestor = control._parent; ancestor; ancestor = ancestor->_parent)
        if ((ancestor->_paintFlags & kPaintsInnerHover) != 0u)
            AddToRegion(host, *ancestor, false);
}

void PaintExtentAccess::RequestHoverFrame(ControlHost& host) noexcept
{
    const AttestedInvalidation hoverVisual(&host);
    host.RequestRegionFrame();
}

void PaintExtentAccess::ScrollMoved(const ScrollPanel& panel, float previousOffset) noexcept
{
    ControlHost* const host = panel._host;
    if (! host)
        return;
    // Its cached extent holds its overlay content at the old offset; every panel above it is stale with it.
    ExtentChanged(panel);
    if (host->_paintRegion.full || ! Detail::PaintRegionsEnabled())
        return;
    // The overlay content below it, in its content coordinates. Its viewport content is in its own extent, which the scroll's
    // own invalidation adds; overlay content is drawn wherever the offset puts it.
    D2D1_RECT_F content = D2D1::RectF();
    bool overlay        = false;
    for (const std::unique_ptr<Control>& child : panel._children)
    {
        if (! child || ! child->_visible)
            continue;
        const PaintKind childKind = Kind(*child);
        if (childKind != PaintKind::Panel && childKind != PaintKind::ScrollPanel && childKind != PaintKind::PopupLayer)
            continue;
        D2D1_RECT_F childExtent{};
        if (! Extent(*host, *child, childExtent))
        {
            MarkFull(*host);
            return;
        }
        if (static_cast<const Panel&>(*child)._paintExtent.overlay && ! IsEmptyExtent(childExtent))
        {
            content = overlay ? UnionRect(content, childExtent) : childExtent;
            overlay = true;
        }
    }
    if (! overlay)
        return;
    // Where the overlay content was drawn and is drawn: the drawn offsets (W5.13: whole device pixels), not the logical ones.
    for (const float offset : {Detail::ScrollFeelAccess::DrawnScrollOffsetAt(panel, previousOffset), Detail::ScrollFeelAccess::DrawnScrollOffset(panel)})
    {
        D2D1_RECT_F rect = D2D1::RectF(content.left, content.top - offset, content.right, content.bottom - offset);
        if (! MapToView(*host, panel._parent, true, rect))
        {
            MarkFull(*host);
            return;
        }
        if (! IsEmptyExtent(rect))
            AddDip(*host, rect);
    }
}

float PaintExtentAccess::PixelScale(const ControlHost& host) noexcept
{
    return (host._paintDpi > 0.0f ? host._paintDpi : host.GetDpi()) / 96.0f;
}

D2D1_MATRIX_3X2_F PaintExtentAccess::DipWorld(const ControlHost& host, const D2D1_MATRIX_3X2_F& transform) noexcept
{
    // The kept state (W5.13, round 3b-1): only the context the state was entered on, and only while it is the host's.
    const ID2D1DeviceContext* const dc = host.GetDeviceContext();
    if (! dc || host._deviceScaleContext != dc || ! (host._deviceScale > 0.0f))
        return transform;
    const float k = 1.0f / host._deviceScale;
    return D2D1::Matrix3x2F(transform._11 * k, transform._12 * k, transform._21 * k, transform._22 * k, transform._31 * k, transform._32 * k);
}

PaintExtentAccess::HostScaleScope::HostScaleScope(ControlHost& host) noexcept
{
    ID2D1DeviceContext* const dc = host.GetDeviceContext();
    if (! dc || host._deviceScaleContext != dc)
        return; // the context is at the surface's DPI
    _host  = &host;
    _dc    = dc;
    _dpi   = host._deviceScaleDpi;
    _scale = host._deviceScale;
    dc->GetTransform(&_world);
    dc->SetTransform(DipWorld(host, _world));
    // Exactly the DPI the context had before Push (never recomputed: the exact DPI compares of the kept bitmaps then hold).
    dc->SetDpi(_dpi, _dpi);
    host._deviceScaleContext = nullptr;
}

PaintExtentAccess::HostScaleScope::~HostScaleScope()
{
    if (! _host)
        return;
    _dc->SetDpi(96.0f, 96.0f);
    _dc->SetTransform(_world);
    _host->_deviceScaleContext = _dc;
    _host->_deviceScaleDpi     = _dpi;
    _host->_deviceScale        = _scale;
}

D2D1_RECT_F PaintExtentAccess::SnapOutward(const ControlHost& host, const D2D1_MATRIX_3X2_F& world, const D2D1_RECT_F& rect) noexcept
{
    const D2D1_MATRIX_3X2_F transform = DipWorld(host, world);
    const float scale                 = PixelScale(host);
    const D2D1_RECT_F box             = TransformBox(transform, rect);
    const D2D1_RECT_F px = D2D1::RectF(std::floor(box.left * scale), std::floor(box.top * scale), std::ceil(box.right * scale), std::ceil(box.bottom * scale));
    // Back through the translation and scale of the transform (it neither rotates nor skews).
    const float sx = transform._11 != 0.0f ? transform._11 : 1.0f;
    const float sy = transform._22 != 0.0f ? transform._22 : 1.0f;
    const float x0 = (px.left / scale - transform._31) / sx, x1 = (px.right / scale - transform._31) / sx;
    const float y0 = (px.top / scale - transform._32) / sy, y1 = (px.bottom / scale - transform._32) / sy;
    return D2D1::RectF((std::min)(x0, x1), (std::min)(y0, y1), (std::max)(x0, x1), (std::max)(y0, y1));
}

namespace Detail
{
void NoteFullRegionForTest() noexcept;
}

void PaintExtentAccess::MarkFull(const ControlHost& host) noexcept
{
    if (! host._paintRegion.full)
        Detail::NoteFullRegionForTest();
    host._paintRegion.full  = true;
    host._paintRegion.count = 0u;
}

namespace
{
[[nodiscard]] bool TrySnapDamagePixels(const D2D1_RECT_F& rectDip, float scale, UINT width, UINT height, RECT& pixels) noexcept
{
    const D2D1_RECT_F snapped =
        D2D1::RectF(std::floor(rectDip.left * scale), std::floor(rectDip.top * scale), std::ceil(rectDip.right * scale), std::ceil(rectDip.bottom * scale));
    if (! IsFiniteExtent(snapped))
        return false;
    const auto clampPx = [](float value, UINT limit) noexcept { return static_cast<LONG>(std::clamp(value, 0.0f, static_cast<float>(limit))); };
    pixels             = RECT{clampPx(snapped.left, width), clampPx(snapped.top, height), clampPx(snapped.right, width), clampPx(snapped.bottom, height)};
    return true;
}
} // namespace

void PaintExtentAccess::AddDip(ControlHost& host, const D2D1_RECT_F& rectDip) noexcept
{
    if (host._paintRegion.full)
        return;
    // Snapped outward to device pixels: every pixel the extent touches, partly or wholly. Antialiased coverage never reaches
    // beyond the pixels a shape's geometry touches, and a text extent is its glyphs' ink (overhang metrics). The scale is the one
    // the frame paints with (an embedded view's float DPI), so the rectangle is the pixels the paint clip later covers.
    RECT pixels{};
    if (! TrySnapDamagePixels(rectDip, PixelScale(host), host._widthPx, host._heightPx, pixels))
    {
        MarkFull(host);
        return;
    }
    AddPx(host, pixels);
}

RECT PaintExtentAccess::InkPixels(const ControlHost& host, const D2D1_MATRIX_3X2_F& transform, const D2D1_RECT_F& inkDip) noexcept
{
    const D2D1_RECT_F box = TransformBox(DipWorld(host, transform), inkDip);
    const float scale     = PixelScale(host);
    const auto clampPx    = [](float value, UINT limit) noexcept
    { return std::isnan(value) ? 0L : static_cast<LONG>(std::clamp(value, 0.0f, static_cast<float>(limit))); };
    RECT rect{clampPx(std::floor(box.left * scale), host._widthPx),
              clampPx(std::floor(box.top * scale), host._heightPx),
              clampPx(std::ceil(box.right * scale), host._widthPx),
              clampPx(std::ceil(box.bottom * scale), host._heightPx)};
    if (rect.right <= rect.left || rect.bottom <= rect.top)
        rect = RECT{};
    return rect;
}

void PaintExtentAccess::AddPx(const ControlHost& host, const RECT& rectPx) noexcept
{
    ControlHost::PaintRegion& region = host._paintRegion;
    if (region.full)
        return;
    const UINT width  = host._widthPx;
    const UINT height = host._heightPx;
    if (width == 0u || height == 0u)
    {
        MarkFull(host);
        return;
    }
    // Clamped to the view: a window's update region can reach past it (W4.9).
    RECT rect{(std::clamp)(rectPx.left, 0L, static_cast<LONG>(width)),
              (std::clamp)(rectPx.top, 0L, static_cast<LONG>(height)),
              (std::clamp)(rectPx.right, 0L, static_cast<LONG>(width)),
              (std::clamp)(rectPx.bottom, 0L, static_cast<LONG>(height))};
    if (rect.right <= rect.left || rect.bottom <= rect.top)
        return;
    const auto area  = [](const RECT& r) noexcept { return int64_t(r.right - r.left) * int64_t(r.bottom - r.top); };
    const auto unite = [](const RECT& a, const RECT& b) noexcept
    { return RECT{(std::min)(a.left, b.left), (std::min)(a.top, b.top), (std::max)(a.right, b.right), (std::max)(a.bottom, b.bottom)}; };
    const auto touches = [](const RECT& a, const RECT& b) noexcept { return a.left <= b.right && b.left <= a.right && a.top <= b.bottom && b.top <= a.bottom; };
    const auto removeAt = [&region](size_t index) noexcept
    {
        region.rects[index] = region.rects[region.count - 1u];
        --region.count;
    };
    // Rectangles that touch or overlap the new one merge into it, until it touches none; the stored ones never overlap.
    for (bool merged = true; merged;)
    {
        merged = false;
        for (size_t index = 0u; index < region.count; ++index)
        {
            if (touches(region.rects[index], rect))
            {
                rect = unite(rect, region.rects[index]);
                removeAt(index);
                merged = true;
                break;
            }
        }
    }
    if (region.count == region.rects.size())
    {
        // Full: the new rectangle merges with the stored one whose union grows least (then may touch others: merge again).
        size_t best        = 0u;
        int64_t bestGrowth = (std::numeric_limits<int64_t>::max)();
        for (size_t index = 0u; index < region.count; ++index)
        {
            const int64_t growth = area(unite(rect, region.rects[index])) - area(rect) - area(region.rects[index]);
            if (growth < bestGrowth)
            {
                bestGrowth = growth;
                best       = index;
            }
        }
        rect = unite(rect, region.rects[best]);
        removeAt(best);
        for (bool merged = true; merged;)
        {
            merged = false;
            for (size_t index = 0u; index < region.count; ++index)
            {
                if (touches(region.rects[index], rect))
                {
                    rect = unite(rect, region.rects[index]);
                    removeAt(index);
                    merged = true;
                    break;
                }
            }
        }
    }
    region.rects[region.count++] = rect;
    int64_t covered              = 0;
    for (size_t index = 0u; index < region.count; ++index)
        covered += area(region.rects[index]);
    // Above half the view a full repaint costs about as much and needs no clip per rectangle.
    if (covered * 2 > int64_t(width) * int64_t(height))
        MarkFull(host);
}

void PaintExtentAccess::NoteClipDependentDraw(ControlHost& host, const D2D1_MATRIX_3X2_F& transform, const D2D1_RECT_F& boundsDip) noexcept
{
    // The verifier's whole reference paint, and its repaint of a differing frame, change nothing the frame keeps.
    if (Detail::VerifierPaintDropsRequests())
        return;
    RECT rect{};
    if (! IsFiniteExtent(boundsDip) || ! TrySnapDamagePixels(TransformBox(transform, boundsDip), PixelScale(host), host._widthPx, host._heightPx, rect))
    {
        // Unknown effect bounds can cross the current clip and any later damage rectangle.
        if (host._paintAreaBounded)
            host._paintClipDependentCut = true;
        MarkFull(host);
        return;
    }
    if (rect.right <= rect.left || rect.bottom <= rect.top)
        return;
    // A partial overlap cuts the effect: the frame repaints whole, and later regions that meet it grow to it.
    if (host._paintAreaBounded && Meets(host._paintAreaPx, rect) && ! Encloses(host._paintAreaPx, rect))
        host._paintClipDependentCut = true;
    ControlHost::ClipDependentExtents& extents = host._clipDependentExtents;
    for (size_t index = 0u; index < extents.count; ++index)
    {
        RECT& stored = extents.rects[index];
        if (Encloses(stored, rect))
            return;
        if (Encloses(rect, stored))
        {
            stored = rect;
            return;
        }
    }
    if (extents.count < extents.rects.size())
    {
        extents.rects[extents.count++] = rect;
        return;
    }
    // Full: the drawing joins the extent whose union with it is the smallest. A union encloses both drawings, so a region
    // rectangle that meets it grows to all of it and cuts neither: always safe, at the cost of repainting more around them.
    const auto area     = [](const RECT& r) noexcept { return static_cast<uint64_t>(r.right - r.left) * static_cast<uint64_t>(r.bottom - r.top); };
    size_t best         = 0u;
    uint64_t bestGrowth = UINT64_MAX;
    for (size_t index = 0u; index < extents.count; ++index)
    {
        const RECT& stored = extents.rects[index];
        const RECT joined{
            (std::min)(stored.left, rect.left), (std::min)(stored.top, rect.top), (std::max)(stored.right, rect.right), (std::max)(stored.bottom, rect.bottom)};
        const uint64_t growth = area(joined) - area(stored);
        if (growth < bestGrowth)
        {
            bestGrowth = growth;
            best       = index;
        }
    }
    RECT& merged = extents.rects[best];
    merged       = RECT{
        (std::min)(merged.left, rect.left), (std::min)(merged.top, rect.top), (std::max)(merged.right, rect.right), (std::max)(merged.bottom, rect.bottom)};
    ++Detail::Work().frame.clipDependentMerges;
}

void PaintExtentAccess::GrowRegionForClipDependentDraws(const ControlHost& host) noexcept
{
    ControlHost::PaintRegion& region                 = host._paintRegion;
    const ControlHost::ClipDependentExtents& extents = host._clipDependentExtents;
    if (region.full || region.count == 0u || extents.count == 0u)
        return;
    // Each pass adds an extent some rectangle meets and none encloses; adding merges, so it ends after at most one pass per extent.
    for (size_t pass = 0u; pass <= extents.count && ! region.full; ++pass)
    {
        bool grown = false;
        for (size_t extent = 0u; extent < extents.count && ! grown; ++extent)
        {
            bool met = false, enclosed = false;
            for (size_t index = 0u; index < region.count; ++index)
            {
                met      = met || Meets(region.rects[index], extents.rects[extent]);
                enclosed = enclosed || Encloses(region.rects[index], extents.rects[extent]);
            }
            if (met && ! enclosed)
            {
                AddPx(host, extents.rects[extent]);
                grown = true;
            }
        }
        if (! grown)
            return;
    }
}

void PaintExtentAccess::SetPaintArea(ControlHost& host, const RECT* areaPx) noexcept
{
    host._paintAreaBounded = areaPx != nullptr;
    host._paintAreaPx      = areaPx ? *areaPx : RECT{};
    // A whole frame records every clip-dependent drawing afresh: one that no longer draws leaves none behind.
    if (! areaPx && ! Detail::VerifierPaintDropsRequests())
        host._clipDependentExtents = ControlHost::ClipDependentExtents{};
}

bool PaintExtentAccess::MissesClip(const ControlHost& host, const D2D1_MATRIX_3X2_F& transform, const D2D1_RECT_F& extent) noexcept
{
    if (! host._paintClipBounded)
        return false;
    const D2D1_RECT_F box  = TransformBox(DipWorld(host, transform), extent);
    const D2D1_RECT_F clip = host._paintClipDip;
    // W5.12: compared in whole device pixels, each rounded outward. A viewport's antialiased clip with a fractional edge covers
    // its edge pixel partly, and a control whose box ends on that same line covers the other part: their intersection is
    // empty, but Direct2D multiplies the two coverages and inks the pixel (a whole frame did, by a level, where the cull
    // skipped the control). A control misses the clip only when no pixel holds a part of both. An edge within 1/1024 pixel of
    // a pixel boundary is on it (float rounding of a DIP edge at a fractional scale, as ClipEnclosedBy reads the clip).
    const float scale = PixelScale(host);
    const auto low    = [scale](float dip) noexcept { return std::floor(dip * scale + 1.0f / 1024.0f); };
    const auto high   = [scale](float dip) noexcept { return std::ceil(dip * scale - 1.0f / 1024.0f); };
    return ! (low(box.left) < high(clip.right) && low(clip.left) < high(box.right) && low(box.top) < high(clip.bottom) && low(clip.top) < high(box.bottom));
}

bool PaintExtentAccess::PaintsPartOf(const ControlHost& host, const Control& control, const D2D1_MATRIX_3X2_F& transform, const D2D1_RECT_F& rect) noexcept
{
    if (! host._paintAreaBounded || ! host._paintClipBounded)
        return false;
    const D2D1_RECT_F box  = TransformBox(DipWorld(host, transform), rect);
    const D2D1_RECT_F clip = host._paintClipDip;
    if (clip.left <= box.left && clip.top <= box.top && box.right <= clip.right && box.bottom <= clip.bottom)
        return false;
    // The clip is the region rectangle narrowed by the ancestors' viewports and clips (W10.1 review H2): what it cuts off may
    // lie outside them or the view anyway. The control's visible part, mapped and snapped as its own invalidation is (so that
    // invalidation's rectangle encloses it), decides: a paint whose rectangle holds all of it paints all that can be seen.
    D2D1_RECT_F visible{};
    RECT visiblePx{};
    if (! ViewExtent(host, control, false, visible) || ! TrySnapDamagePixels(visible, PixelScale(host), host._widthPx, host._heightPx, visiblePx))
        return true;
    if (visiblePx.right <= visiblePx.left || visiblePx.bottom <= visiblePx.top)
        return true;
    return ! Encloses(host._paintAreaPx, visiblePx);
}

bool PaintExtentAccess::ClipEnclosedBy(const ControlHost& host, const D2D1_MATRIX_3X2_F& transform, const D2D1_RECT_F& rect) noexcept
{
    if (! host._paintClipBounded || transform._12 != 0.0f || transform._21 != 0.0f)
        return false;
    // The clip's pixels must each lie wholly inside the rectangle, where an antialiased clip to it covers them fully. That holds
    // only while the paint clip is whole pixels (a region rectangle, the surface): after an outer viewport narrowed it to a
    // fractional edge, its edge pixels are partly covered, and an inner antialiased clip covers them less again (the finding
    // D1), so the inner clip is pushed.
    const float scale      = PixelScale(host);
    const D2D1_RECT_F box  = TransformBox(DipWorld(host, transform), rect);
    const D2D1_RECT_F clip = host._paintClipDip;
    const auto pixel       = [scale](float dip, float& snapped) noexcept
    {
        const float px = dip * scale;
        snapped        = std::round(px);
        return std::abs(px - snapped) <= 1.0f / 1024.0f;
    };
    float left = 0.0f, top = 0.0f, right = 0.0f, bottom = 0.0f;
    if (! pixel(clip.left, left) || ! pixel(clip.top, top) || ! pixel(clip.right, right) || ! pixel(clip.bottom, bottom))
        return false;
    return left >= std::ceil(box.left * scale) && top >= std::ceil(box.top * scale) && right <= std::floor(box.right * scale) &&
           bottom <= std::floor(box.bottom * scale);
}

void PaintExtentAccess::NarrowTextBound(ControlHost& host, const D2D1_MATRIX_3X2_F& transform, const D2D1_RECT_F& rect) noexcept
{
    // W9.5, the invariant of a retained string's place: a region rectangle that meets _paintTextBoundPx makes every control whose
    // scope narrowed it paint (none of them is culled), so a string still shown there is drawn again. It holds because the
    // bound is a subset of what the cull compares with the region: the same box (TransformBox of the same rectangle under the
    // same world transform, which MissesClip and IntersectClip use too; under a rotation or skew the cull also takes the
    // axis-aligned box of the transformed rectangle, so the bound is that box as well), each edge rounded inward to whole
    // device pixels. Every pixel of the bound lies wholly inside the box, so a region that meets the bound shares a whole pixel
    // with it, and the cull's strict comparison in DIPs meets it by at least that pixel, whatever its float rounding. A bound a
    // pixel too small only delays a release; one a pixel too large would release a string its control still shows.
    const D2D1_RECT_F box = TransformBox(DipWorld(host, transform), rect);
    const float scale     = PixelScale(host);
    RECT& bound           = host._paintTextBoundPx;
    const float edges[]   = {box.left * scale, box.top * scale, box.right * scale, box.bottom * scale};
    for (const float edge : edges)
        if (! std::isfinite(edge))
        {
            bound = RECT{}; // a box the cull cannot place: the string it holds is on screen nowhere a region is known to meet
            return;
        }
    const auto inward = [](float value) noexcept { return static_cast<LONG>(std::clamp(value, -1.0e9f, 1.0e9f)); };
    bound.left        = (std::max)(bound.left, inward(std::ceil(edges[0])));
    bound.top         = (std::max)(bound.top, inward(std::ceil(edges[1])));
    bound.right       = (std::min)(bound.right, inward(std::floor(edges[2])));
    bound.bottom      = (std::min)(bound.bottom, inward(std::floor(edges[3])));
    if (bound.right < bound.left)
        bound.right = bound.left;
    if (bound.bottom < bound.top)
        bound.bottom = bound.top;
}

RECT PaintExtentAccess::PaintingControlPixels(const ControlHost& host) noexcept
{
    // The cull compares the control's Extent, under the world transform its parent paints it with, with the paint clip. Each
    // paint starts at the identity, and the transforms the walk sets between the root and a control are the ScrollPanel
    // offsets and viewports, which MapToView applies too, and a PageHost's slide, during which MapToView refuses. The box is
    // rounded outward to whole device pixels, so a sliver of a control under one pixel still has a place, but an edge counts a
    // pixel only when the box covers more than kSliver of it: a region that meets the place then shares at least that much of
    // a pixel with the box, which the cull's comparison in DIPs meets whatever its float rounding, and paints the control.
    constexpr float kSliver      = 1.0f / 64.0f;
    const Control* const control = host._paintingControl;
    D2D1_RECT_F box{};
    if (! control || ! ViewExtent(host, *control, true, box))
        return RECT{};
    const float scale   = PixelScale(host);
    const float edges[] = {box.left * scale, box.top * scale, box.right * scale, box.bottom * scale};
    for (const float edge : edges)
        if (! std::isfinite(edge))
            return RECT{};
    const auto clampPx = [](float value, UINT limit) noexcept { return static_cast<LONG>(std::clamp(value, 0.0f, static_cast<float>(limit))); };
    const RECT place{clampPx(std::floor(edges[0] + kSliver), host._widthPx),
                     clampPx(std::floor(edges[1] + kSliver), host._heightPx),
                     clampPx(std::ceil(edges[2] - kSliver), host._widthPx),
                     clampPx(std::ceil(edges[3] - kSliver), host._heightPx)};
    return place.right > place.left && place.bottom > place.top ? place : RECT{};
}

void PaintExtentAccess::IntersectClip(ControlHost& host, const D2D1_MATRIX_3X2_F& transform, const D2D1_RECT_F& rect) noexcept
{
    // A ScrollPanel's viewport: text below it is culled against it whatever region paints (W9.5).
    NarrowTextBound(host, transform, rect);
    if (! host._paintClipBounded)
        return;
    const D2D1_RECT_F box  = TransformBox(DipWorld(host, transform), rect);
    const D2D1_RECT_F clip = host._paintClipDip;
    host._paintClipDip =
        D2D1::RectF((std::max)(clip.left, box.left), (std::max)(clip.top, box.top), (std::min)(clip.right, box.right), (std::min)(clip.bottom, box.bottom));
    if (host._paintClipDip.right < host._paintClipDip.left)
        host._paintClipDip.right = host._paintClipDip.left;
    if (host._paintClipDip.bottom < host._paintClipDip.top)
        host._paintClipDip.bottom = host._paintClipDip.top;
}

void PaintExtentAccess::NoteTextInk(ControlHost& host, const D2D1_RECT_F& inkDip) noexcept
{
    if (! host._paintingControl || ! host._paintingLimitBounded || host._paintingInkEscaped)
        return;
    const D2D1_RECT_F limit = host._paintingLimitDip;
    if (inkDip.left >= limit.left && inkDip.top >= limit.top && inkDip.right <= limit.right && inkDip.bottom <= limit.bottom)
        return;
    host._paintingInkEscaped = true;
}

void PaintExtentAccess::NoteTextInk(ControlHost& host, IDWriteTextLayout* layout, D2D1_POINT_2F origin) noexcept
{
    if (! layout || ! host._paintingControl || ! host._paintingLimitBounded || host._paintingInkEscaped)
        return;
    DWRITE_OVERHANG_METRICS overhang{};
    if (FAILED(layout->GetOverhangMetrics(&overhang)))
    {
        NoteUnknownTextInk(host);
        return;
    }
    NoteTextInk(host,
                D2D1::RectF(origin.x - overhang.left,
                            origin.y - overhang.top,
                            origin.x + layout->GetMaxWidth() + overhang.right,
                            origin.y + layout->GetMaxHeight() + overhang.bottom));
}

void PaintExtentAccess::NoteUnknownTextInk(ControlHost& host) noexcept
{
    if (host._paintingControl && host._paintingLimitBounded)
        host._paintingInkEscaped = true;
}

size_t PaintExtentAccess::CachedExtents(const Control& control) noexcept
{
    const auto* panel = dynamic_cast<const Panel*>(&control);
    return panel && panel->_paintExtent.valid ? 1u : 0u;
}

void PaintExtentAccess::DropCachedExtent(Control& control) noexcept
{
    if (const auto* panel = dynamic_cast<const Panel*>(&control))
        panel->_paintExtent = Panel::PaintExtent{};
}

PaintExtentAccess::ClipScope::ClipScope(ControlHost& clipHost) noexcept
    : host(clipHost),
      clip(clipHost._paintClipDip),
      textBound(clipHost._paintTextBoundPx),
      bounded(clipHost._paintClipBounded)
{
}

PaintExtentAccess::ClipScope::~ClipScope()
{
    host._paintClipDip     = clip;
    host._paintTextBoundPx = textBound;
    host._paintClipBounded = bounded;
}

void PaintExtentAccess::SetClip(ControlHost& host, const D2D1_RECT_F& clipDip) noexcept
{
    // With regions off nothing is culled, as before W4.10. The text bound starts unbounded at the root of each paint (W9.5).
    host._paintTextBoundPx = RECT{LONG_MIN, LONG_MIN, LONG_MAX, LONG_MAX};
    host._paintClipDip     = clipDip;
    host._paintClipBounded = Detail::PaintRegionsEnabled() && ! Detail::g_paintVerificationActive;
    // W5.12: the surface this pass paints, the only target a blurred pane reads.
    SurfaceBackdropAccess::BeginPass(host);
}

#if defined(_DEBUG)
// ---- A control that paints outside its bounds, said to the developer (Debug builds only) --------------------------------
namespace
{
thread_local const PaintExtentAccess::PaintingScope* t_paintingScope = nullptr; // the innermost one on this thread

// The only place that knows where a report goes. It runs on the UI thread, inside the frame's paint, once the control's own
// painting scope has put the host's state back: a sink finds the host as it is between two controls, and nothing is read
// after it. `drawn`: what the control drew, in its parent's coordinates as its bounds are; `world`: the transform it painted
// under, to the view's DIPs, null for a paint on another context than the frame's; `text`: the whole message.
void DeliverPaintOutsideReport(
    ControlHost& host, const Control& control, const D2D1_RECT_F& drawn, const D2D1_MATRIX_3X2_F* world, const std::wstring& text) noexcept
{
    PaintExtentAccess::NotePaintMark(host, control, &drawn, world, true);
    Debug::Warning(L"{}", text);
    OutputDebugStringW(text.c_str());
    OutputDebugStringW(L"\n");
}

[[nodiscard]] std::wstring ClassName(const Control& control)
{
    std::string_view name = typeid(control).name();
    if (name.starts_with("class "))
        name.remove_prefix(6u);
    else if (name.starts_with("struct "))
        name.remove_prefix(7u);
    return std::wstring(name.begin(), name.end());
}

// The control's class, the name a user or a test knows it by, and where it is in the tree.
[[nodiscard]] std::wstring DescribeControl(const Control& control)
{
    std::wstring_view name = control.GetAccessibleName();
    if (name.empty())
    {
        if (const auto* const button = dynamic_cast<const Button*>(&control))
            name = button->GetText();
        else if (const auto* const label = dynamic_cast<const Label*>(&control))
            name = label->GetText();
    }
    std::wstring text = ClassName(control);
    if (! name.empty())
    {
        constexpr size_t kLongest = 60u;
        std::wstring shown(name.substr(0u, kLongest));
        std::ranges::replace_if(shown, [](wchar_t unit) noexcept { return unit < L' '; }, L' ');
        text += std::format(L" \"{}{}\"", shown, name.size() > kLongest ? L"..." : L"");
    }
    if (const std::wstring_view id = control.GetAccessibleAutomationId(); ! id.empty())
        text += std::format(L" (automation id {})", id);
    const Control* child = &control;
    for (const Control* parent = PaintExtentAccess::ParentOf(control); parent; child = parent, parent = PaintExtentAccess::ParentOf(*parent))
    {
        text += L", ";
        if (const auto* const panel = dynamic_cast<const Panel*>(parent))
        {
            const auto& children = panel->GetChildren();
            for (size_t index = 0u; index < children.size(); ++index)
                if (children[index].get() == child)
                    text += std::format(L"child {} ", index);
        }
        text += L"of " + ClassName(*parent);
    }
    return text;
}

// `limit`: the bounds plus the reach the library allows the control; `repaintsView`: a change of the control repaints the whole view.
[[nodiscard]] std::wstring PaintOutsideText(const Control& control, const D2D1_RECT_F& limit, const D2D1_RECT_F& drawn, bool textOutside, bool repaintsView)
{
    const D2D1_RECT_F bounds = control.GetBounds();
    const auto dip           = [](float value) { return std::format(L"{}", std::round(value * 10.0f) / 10.0f + 0.0f); };
    std::wstring past;
    const auto side = [&](float distance, const wchar_t* where)
    {
        if (distance >= 0.05f)
            past += std::format(L"{}{} DIP {}", past.empty() ? L"" : L", ", dip(distance), where);
    };
    side(bounds.left - drawn.left, L"on the left");
    side(bounds.top - drawn.top, L"above");
    side(drawn.right - bounds.right, L"on the right");
    side(drawn.bottom - bounds.bottom, L"below");
    const std::wstring reach[]{dip(bounds.left - limit.left), dip(bounds.top - limit.top), dip(limit.right - bounds.right), dip(limit.bottom - bounds.bottom)};
    const std::wstring margin = reach[0] == reach[1] && reach[0] == reach[2] && reach[0] == reach[3]
                                    ? std::format(L"{} DIP around them", reach[0])
                                    : std::format(L"{} DIP on the left, {} above, {} on the right and {} below", reach[0], reach[1], reach[2], reach[3]);
    // The box around the bounds and what was drawn: at least the box itself, and enough for parts placed from an edge.
    const float width  = std::ceil((std::max)(bounds.right, drawn.right) - (std::min)(bounds.left, drawn.left));
    const float height = std::ceil((std::max)(bounds.bottom, drawn.bottom) - (std::min)(bounds.top, drawn.top));
    return std::format(L"DxUi: a control paints outside its bounds.\n"
                       L"Control: {}.\n"
                       L"Its bounds: left {}, top {}, {} x {} DIP. The library allows it {}.\n"
                       L"It drew: left {}, top {}, {} x {} DIP, which goes past its bounds by {}.{}\n"
                       L"Why it matters: it paints over its neighbours, and {}.\n"
                       L"To fix it: give it at least {} x {} DIP, or let its panel measure it, or hide it with SetVisible(false) where the layout "
                       L"leaves it no room.\n"
                       L"Debug builds only. This is said once, until the control is given other bounds and paints inside them.",
                       DescribeControl(control),
                       dip(bounds.left),
                       dip(bounds.top),
                       dip(bounds.right - bounds.left),
                       dip(bounds.bottom - bounds.top),
                       margin,
                       dip(drawn.left),
                       dip(drawn.top),
                       dip(drawn.right - drawn.left),
                       dip(drawn.bottom - drawn.top),
                       past,
                       textOutside ? L" Its text goes outside too." : L"",
                       repaintsView ? L"every change of it repaints the whole view, which is slow"
                                    : L"the part outside is not repainted when it changes, moves or goes",
                       width,
                       height);
}

[[nodiscard]] D2D1_RECT_F CutTo(const D2D1_RECT_F& rect, const D2D1_RECT_F& clip) noexcept
{
    return D2D1::RectF(
        (std::max)(rect.left, clip.left), (std::max)(rect.top, clip.top), (std::min)(rect.right, clip.right), (std::min)(rect.bottom, clip.bottom));
}
} // namespace

void PaintExtentAccess::NoteShape(ControlHost& host, D2D1_RECT_F boxDip) noexcept
{
    const PaintingScope* const painting = t_paintingScope;
    ID2D1DeviceContext* const dc        = host.GetDeviceContext();
    if (! painting || &painting->host != &host || ! host._paintingLimitBounded || ! dc || painting->shapes.context != dc || ! IsFiniteExtent(boxDip))
        return;
    PaintingScope::Shapes& shapes = painting->shapes;
    // Drawn into another target (a mask, a snapshot): where it ends up is not known here.
    wil::com_ptr_nothrow<ID2D1Image> target;
    dc->GetTarget(target.put());
    if (target.get() != shapes.target)
        return;
    D2D1_MATRIX_3X2_F now{};
    dc->GetTransform(&now);
    now = DipWorld(host, now);
    if (std::memcmp(&now, &shapes.world, sizeof(now)) != 0)
    {
        // The control's Paint set a transform of its own: through it to the view, then back to the control's coordinates.
        D2D1::Matrix3x2F back = *D2D1::Matrix3x2F::ReinterpretBaseType(&shapes.world);
        if (! back.Invert())
            return;
        boxDip = TransformBox(*D2D1::Matrix3x2F::ReinterpretBaseType(&now) * back, boxDip);
    }
    boxDip = CutTo(boxDip, shapes.clip);
    if (IsEmptyExtent(boxDip))
        return;
    shapes.drawn = shapes.any ? UnionRect(shapes.drawn, boxDip) : boxDip;
    shapes.any   = true;
}

PaintExtentAccess::ShapeClipScope::ShapeClipScope(const ControlHost& host, const D2D1_RECT_F& rectDip) noexcept
{
    if (! t_paintingScope || &t_paintingScope->host != &host)
        return;
    _painting              = t_paintingScope;
    _outer                 = _painting->shapes.clip;
    _painting->shapes.clip = CutTo(_outer, rectDip);
}

PaintExtentAccess::ShapeClipScope::~ShapeClipScope()
{
    if (_painting)
        _painting->shapes.clip = _outer;
}

// The marks of one host. A place is what the last frame drew, or draws now: a change of one makes the frame whole. An entry stays
// while its control does, inside its bounds too (a control outside only while hovered builds its label once): a mark is shown for
// an entry outside whose control is seen, 16 at most, and the others outside wait for a place.
struct ControlHost::PaintMarks final
{
    static constexpr size_t kMost = 16u; // shown
    static constexpr size_t kHeld = 32u; // entries, so that some are not shown when the list is full
    struct Mark final
    {
        const Control* control = nullptr;
        std::weak_ptr<int> lifetime;
        D2D1_RECT_F drawn{};
        std::optional<D2D1_MATRIX_3X2_F> world; // of its last paint on the frame's own context (not a page's picture or a layer)
        std::wstring label;
        wil::com_ptr_nothrow<IDWriteTextLayout> layout; // of the label, made when it is first drawn
        bool outside = false;                           // the control's last paint was outside its bounds
        bool shown   = false;
        D2D1_RECT_F place{};
    };
    std::vector<Mark> marks;
    bool on      = false; // the switch, as this frame's start read it
    bool changed = false;
};

void ControlHost::PaintMarksDeleter::operator()(PaintMarks* marks) const noexcept
{
    delete marks;
}

bool PaintExtentAccess::PaintMarkPlace(const ControlHost& host, const Control& control, const D2D1_MATRIX_3X2_F* world, D2D1_RECT_F& rect) noexcept
{
    if (control._host != &host)
        return false;
    for (const Control* at = &control; at; at = at->_parent)
    {
        if (! at->_visible || (RenderEffectsAccess::Has(*at) && RenderEffectsAccess::Current(*at).opacity <= 0.0f))
            return false;
        // The pages of a PageHost in transition are drawn moved, scaled or as pictures: no place until the landing.
        if (const auto* const pages = at != &control && Kind(*at) == PaintKind::PageHost ? dynamic_cast<const PageHost*>(at) : nullptr;
            pages && pages->HasActiveTransition())
            return false;
    }
    D2D1_RECT_F mapped = rect;
    RenderEffectsAccess::ApplyGeometry(control, false, mapped);
    if (! MapToView(host, control._parent, false, mapped, true))
    {
        if (! world)
            return false;
        mapped = CutTo(TransformBox(*world, rect), host.GetClientBoundsDip());
    }
    rect = mapped;
    return ! IsEmptyExtent(rect);
}

namespace
{
template <typename Marks> [[nodiscard]] size_t ShownMarks(const Marks& held) noexcept
{
    return static_cast<size_t>(std::ranges::count(held.marks, true, &Marks::Mark::shown));
}

// Places `mark` where its control is now, when there is a place for it, and notes whether what is shown changed.
template <typename Marks> void PlaceMark(const ControlHost& host, Marks& held, typename Marks::Mark& mark) noexcept
{
    D2D1_RECT_F place = UnionRect(mark.control->GetBounds(), mark.drawn);
    const bool shown  = held.on && mark.outside && (mark.shown || ShownMarks(held) < Marks::kMost) &&
                        PaintExtentAccess::PaintMarkPlace(host, *mark.control, mark.world ? &*mark.world : nullptr, place);
    const bool moved  = shown && std::memcmp(&place, &mark.place, sizeof(place)) != 0;
    if (moved)
        mark.place = place;
    if (std::exchange(mark.shown, shown) != shown || moved)
        held.changed = true;
}

// Gives the places left to the entries that wait for one.
template <typename Marks> void PlaceWaitingMarks(const ControlHost& host, Marks& held) noexcept
{
    for (typename Marks::Mark& mark : held.marks)
        if (! mark.shown && ! mark.lifetime.expired())
            PlaceMark(host, held, mark);
}
} // namespace

void PaintExtentAccess::NotePaintMark(ControlHost& host, const Control& control, const D2D1_RECT_F* drawn, const D2D1_MATRIX_3X2_F* world, bool told) noexcept
{
    if (! host._paintMarks)
    {
        if (! drawn)
            return;
        host._paintMarks.reset(new ControlHost::PaintMarks());
        host._paintMarks->on = Diagnostics::paintBoundsMark.load(std::memory_order_relaxed);
        host._paintMarks->marks.reserve(ControlHost::PaintMarks::kHeld);
    }
    ControlHost::PaintMarks& held = *host._paintMarks;
    auto mark                     = std::ranges::find(held.marks, &control, &ControlHost::PaintMarks::Mark::control);
    if (! drawn)
    {
        if (mark == held.marks.end() || ! mark->outside)
            return;
        mark->outside = false;
        PlaceMark(host, held, *mark);
        PlaceWaitingMarks(host, held);
        return;
    }
    const bool known = mark != held.marks.end() && ! mark->lifetime.expired();
    if (! known || told)
    {
        if (mark == held.marks.end() && held.marks.size() >= ControlHost::PaintMarks::kHeld)
        {
            // Full: the entry of a control that is gone or inside its bounds goes first, then one of a control that is not seen. With
            // none of them, the control is reported as text only until one goes.
            const auto gone = [](const ControlHost::PaintMarks::Mark& entry) noexcept { return entry.lifetime.expired() || ! entry.outside; };
            auto leaving    = std::ranges::find_if(held.marks, gone);
            if (leaving == held.marks.end())
                leaving = std::ranges::find_if(held.marks,
                                               [&host](const ControlHost::PaintMarks::Mark& entry) noexcept
                {
                    D2D1_RECT_F place = UnionRect(entry.control->GetBounds(), entry.drawn);
                    return ! PaintMarkPlace(host, *entry.control, entry.world ? &*entry.world : nullptr, place);
                });
            if (leaving == held.marks.end())
                return;
            held.changed = held.changed || leaving->shown;
            held.marks.erase(leaving);
            mark = held.marks.end();
        }
        const D2D1_RECT_F bounds = control._bounds;
        const auto dip           = [](float value) { return std::format(L"{}", std::round(value * 10.0f) / 10.0f + 0.0f); };
        ControlHost::PaintMarks::Mark made;
        made.control  = &control;
        made.lifetime = control._lifetimeToken;
        if (known) // told again: the label's numbers follow, the mark stays where it is
        {
            made.world = mark->world;
            made.shown = mark->shown;
            made.place = mark->place;
        }
        // What a narrow view cuts is its end.
        made.label = std::format(L"{}: bounds {} x {}, draws {} x {} (paints outside its bounds; see the debugger output)",
                                 ClassName(control),
                                 dip(bounds.right - bounds.left),
                                 dip(bounds.bottom - bounds.top),
                                 dip(drawn->right - drawn->left),
                                 dip(drawn->bottom - drawn->top));
        if (mark == held.marks.end())
            mark = held.marks.insert(mark, std::move(made));
        else
            *mark = std::move(made);
    }
    mark->outside = true;
    mark->drawn   = *drawn;
    if (world)
        mark->world = *world;
    if (known && told && mark->shown)
        held.changed = true; // its label
    PlaceMark(host, held, *mark);
}

void PaintExtentAccess::RefreshPaintMarks(ControlHost& host) noexcept
{
    host._paintFrameContext = host.GetDeviceContext();
    if (! host._paintMarks)
        return;
    ControlHost::PaintMarks& held = *host._paintMarks;
    held.on                       = Diagnostics::paintBoundsMark.load(std::memory_order_relaxed);
    for (auto mark = held.marks.begin(); mark != held.marks.end();)
    {
        if (mark->lifetime.expired() || mark->control->_host != &host)
        {
            held.changed = held.changed || mark->shown;
            mark         = held.marks.erase(mark);
            continue;
        }
        ++mark;
    }
    // The ones shown first: a place one of them leaves goes to one that waits.
    for (ControlHost::PaintMarks::Mark& mark : held.marks)
        if (mark.shown)
            PlaceMark(host, held, mark);
    PlaceWaitingMarks(host, held);
    if (held.changed)
        MarkFull(host);
}

bool PaintExtentAccess::PaintMarksChanged(const ControlHost& host) noexcept
{
    return host._paintMarks && host._paintMarks->changed;
}

void PaintExtentAccess::PaintMarksShown(ControlHost& host) noexcept
{
    if (host._paintMarks)
        host._paintMarks->changed = false;
}

size_t PaintExtentAccess::PaintMarkCount(const ControlHost& host) noexcept
{
    return host._paintMarks ? ShownMarks(*host._paintMarks) : 0u;
}

std::wstring_view PaintExtentAccess::PaintMarkLabel(const ControlHost& host, const Control& control) noexcept
{
    if (host._paintMarks)
        for (const ControlHost::PaintMarks::Mark& mark : host._paintMarks->marks)
            if (mark.control == &control && mark.shown)
                return mark.label;
    return {};
}

void PaintExtentAccess::DrawPaintMarks(ControlHost& host) noexcept
{
    ID2D1DeviceContext* const dc = host.GetDeviceContext();
    if (! host._paintMarks || ! dc || ! host.GetWriteFactory())
        return;
    // One pair of colours in every theme, 6.7 to 1 between them, and at least 3 to 1 between the outline and a light or a dark page.
    const D2D1_COLOR_F markColor = D2D1::ColorF(1.0f, 0.0f, 1.0f);
    const D2D1_COLOR_F textColor = D2D1::ColorF(0.0f, 0.0f, 0.0f);
    constexpr float kLeastDip    = 12.0f;
    constexpr float kStrokeDip   = 2.0f;
    constexpr float kPaddingDip  = 4.0f;
    const D2D1_RECT_F view       = host.GetClientBoundsDip();
    for (ControlHost::PaintMarks::Mark& mark : host._paintMarks->marks)
    {
        if (! mark.shown)
            continue;
        ID2D1SolidColorBrush* const brush = host.GetSolidBrush(markColor);
        if (! brush)
            return;
        const float growX         = (std::max)(0.0f, kLeastDip - (mark.place.right - mark.place.left)) * 0.5f;
        const float growY         = (std::max)(0.0f, kLeastDip - (mark.place.bottom - mark.place.top)) * 0.5f;
        const D2D1_RECT_F outline = InflateRect(mark.place, growX + kStrokeDip * 0.5f, growY + kStrokeDip * 0.5f);
        dc->DrawRectangle(outline, brush, kStrokeDip);
        if (! mark.layout)
        {
            wil::com_ptr_nothrow<IDWriteTextFormat> format;
            if (FAILED(CountedCreateTextFormat(host.GetWriteFactory(),
                                               L"Segoe UI",
                                               nullptr,
                                               DWRITE_FONT_WEIGHT_NORMAL,
                                               DWRITE_FONT_STYLE_NORMAL,
                                               DWRITE_FONT_STRETCH_NORMAL,
                                               12.0f,
                                               L"en-us",
                                               format.put())) ||
                FAILED(format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP)) ||
                FAILED(CountedCreateTextLayout(
                    host.GetWriteFactory(), mark.label.data(), static_cast<UINT32>(mark.label.size()), format.get(), 0.0f, 0.0f, mark.layout.put())))
            {
                mark.layout.reset();
                continue;
            }
        }
        DWRITE_TEXT_METRICS metrics{};
        if (FAILED(mark.layout->GetMetrics(&metrics)))
            continue;
        // One line under the outline, above it where there is no room below, and inside the view.
        const float width     = (std::min)(std::ceil(metrics.width) + 2.0f * kPaddingDip, view.right);
        const float height    = std::ceil(metrics.height) + 2.0f;
        const float below     = outline.bottom + kStrokeDip * 0.5f;
        const float above     = outline.top - kStrokeDip * 0.5f - height;
        const float left      = (std::max)(0.0f, (std::min)(outline.left - kStrokeDip * 0.5f, view.right - width));
        const float top       = below + height <= view.bottom ? below : above >= 0.0f ? above : (std::max)(0.0f, view.bottom - height);
        const D2D1_RECT_F box = D2D1::RectF(left, top, left + width, top + height);
        dc->FillRectangle(box, brush);
        if (ID2D1SolidColorBrush* const ink = host.GetSolidBrush(textColor))
        {
            dc->PushAxisAlignedClip(box, D2D1_ANTIALIAS_MODE_ALIASED);
            dc->DrawTextLayout(D2D1::Point2F(left + kPaddingDip, top + 1.0f), mark.layout.get(), ink);
            dc->PopAxisAlignedClip();
        }
    }
}
#endif

PaintExtentAccess::PaintingScope::PaintingScope(ControlHost& paintingHost, const Control& control) noexcept : PaintingScope(paintingHost, control, nullptr)
{
}

PaintExtentAccess::PaintingScope::PaintingScope(ControlHost& paintingHost, const Control& control, const RenderEffectsAccess::Sample* glide) noexcept
    : host(paintingHost),
      lifetime(control._lifetimeToken),
      outerControl(paintingHost._paintingControl),
      outerLimit(paintingHost._paintingLimitDip),
      outerTextBound(paintingHost._paintTextBoundPx),
      outerBounded(paintingHost._paintingLimitBounded),
      outerEscaped(paintingHost._paintingInkEscaped)
{
#if defined(_DEBUG)
    shapes.outer = std::exchange(t_paintingScope, this);
#endif
    // W5.3: the control's render effects first, so everything below reads the world transform it paints under. W5.5: under a
    // panel's layout glide, composed with the glide (the same push: a child that only translates is painted at device scale).
    if (glide) [[unlikely]]
        RenderEffectsAccess::PushSample(host, control, RenderEffectsAccess::Compose(RenderEffectsAccess::Current(control), *glide), false, effects);
    else if (RenderEffectsAccess::Has(control))
        RenderEffectsAccess::Push(host, control, false, effects);
    host._paintingControl    = &control;
    host._paintingInkEscaped = false;
    // Nothing below an undeclared control is culled: its Paint may draw its children into another target, through an effect
    // or at a place the world transform does not say.
    if (! IsDeclared(control) && host._paintClipBounded)
    {
        clipSuspended          = true;
        outerClipBounded       = true;
        host._paintClipBounded = false;
    }
    // W9.5: a control that clips its text inside its bounds (kClipsText) is culled against its own extent, which its text may
    // overrun: the strings it draws have their place on screen bounded by that extent (NarrowTextBound).
    if ((control._paintFlags & kClipsText) != 0u)
    {
        D2D1_RECT_F extent{};
        ID2D1DeviceContext* const dc = host.GetDeviceContext();
        if (dc && OwnExtent(host, control, extent))
        {
            D2D1_MATRIX_3X2_F transform{};
            dc->GetTransform(&transform);
            NarrowTextBound(host, transform, extent);
        }
    }
    // The frame verifier's reference paint keeps no ink escape: a control the frame culled must not change state through it.
    if (Detail::g_paintVerificationActive) [[unlikely]]
    {
        host._paintingLimitBounded = false;
        return;
    }
    // A control its render effects hide (opacity 0, an empty clip) is not painted: it keeps the ink escape it had, or each fade
    // in from 0 would escape anew and repaint the whole view.
    if (effects.skip)
    {
        host._paintingLimitBounded = false;
        return;
    }
    // W5.4: the control has been seen on this host, so its state changes move from now on (kPainted).
    control._paintFlags = static_cast<uint8_t>(control._paintFlags | kPainted);
    // The limit is the control's bounds plus its declared reach; an undeclared or unbounded control escapes nothing.
    const bool wasEscaped      = (control._paintFlags & kInkEscaped) != 0u;
    control._paintFlags        = static_cast<uint8_t>(control._paintFlags & ~kInkEscaped);
    host._paintingLimitBounded = (control._paintFlags & kClipsText) == 0u && OwnExtent(host, control, host._paintingLimitDip);
    control._paintFlags        = static_cast<uint8_t>(control._paintFlags | (wasEscaped ? kInkEscaped : 0u));
#if defined(_DEBUG)
    if (ID2D1DeviceContext* const dc = host.GetDeviceContext(); dc && host._paintingLimitBounded)
    {
        wil::com_ptr_nothrow<ID2D1Image> target;
        dc->GetTarget(target.put());
        shapes.context = dc;
        shapes.target  = target.get();
        dc->GetTransform(&shapes.world);
        shapes.world = DipWorld(host, shapes.world);
        shapes.clip  = D2D1::InfiniteRect();
        if (RenderEffectsAccess::Has(control))
            if (const RenderEffectsAccess::Sample sample = RenderEffectsAccess::Current(control); sample.clip)
                shapes.clip = sample.clipRect.rect;
    }
#endif
}

PaintExtentAccess::PaintingScope::~PaintingScope()
{
    const Control* const control = host._paintingControl;
    if (control && host._paintingLimitBounded && ! lifetime.expired())
    {
        const bool escaped    = host._paintingInkEscaped;
        const bool wasEscaped = (control->_paintFlags & kInkEscaped) != 0u;
        if (escaped != wasEscaped)
        {
            control->_paintFlags = static_cast<uint8_t>(escaped ? (control->_paintFlags | kInkEscaped) : (control->_paintFlags & ~kInkEscaped));
            ExtentChanged(*control);
            if (escaped)
            {
                // Newly escaping: a region computed with its bounded extent may miss its ink; the frame repaints the view.
                host._paintInkEscapedNew = true;
                ++Detail::Work().frame.inkEscapes;
            }
        }
    }
#if defined(_DEBUG)
    t_paintingScope           = shapes.outer;
    bool tellShapesOutside    = false;
    bool shapesNoted          = false;
    bool shapesOutside        = false;
    const bool textOutside    = host._paintingInkEscaped;
    const D2D1_RECT_F allowed = host._paintingLimitDip;
    // The frame verifier's reference paint reports nothing and clears nothing: it is no paint of the application.
    if (control && host._paintingLimitBounded && ! lifetime.expired() && ! Detail::VerifierPaintDropsRequests())
    {
        // Outside: beyond the device pixels a region frame repaints for the control, its limit snapped outward in the view (a
        // border or a ring on whole device pixels may pass the limit by a part of a pixel).
        bool outside = false;
        if (shapes.any)
        {
            constexpr float kRounding = 1.0f / 64.0f;
            const float scale         = PixelScale(host);
            const D2D1_RECT_F held    = TransformBox(shapes.world, allowed);
            const D2D1_RECT_F drawn   = TransformBox(shapes.world, shapes.drawn);
            outside = drawn.left * scale < std::floor(held.left * scale) - kRounding || drawn.top * scale < std::floor(held.top * scale) - kRounding ||
                      drawn.right * scale > std::ceil(held.right * scale) + kRounding || drawn.bottom * scale > std::ceil(held.bottom * scale) + kRounding;
        }
        shapesNoted       = true;
        shapesOutside     = outside;
        tellShapesOutside = outside && (control->_paintFlags & kShapesOutside) == 0u;
        // Told once for its bounds: again only after a paint inside other bounds than those it was told of.
        if (tellShapesOutside)
            control->_paintFlags = static_cast<uint8_t>((control->_paintFlags | kShapesOutside) & ~kBoundsChanged);
        else if (! outside && (control->_paintFlags & kBoundsChanged) != 0u)
            control->_paintFlags = static_cast<uint8_t>(control->_paintFlags & ~kShapesOutside);
    }
#endif
    if (clipSuspended)
        host._paintClipBounded = outerClipBounded;
    host._paintingControl      = outerControl;
    host._paintingLimitDip     = outerLimit;
    host._paintTextBoundPx     = outerTextBound;
    host._paintingLimitBounded = outerBounded;
    host._paintingInkEscaped   = outerEscaped;
    RenderEffectsAccess::Pop(host, effects);
#if defined(_DEBUG)
    // Another context (a page's picture, a compositor layer) has an origin of its own: its transform says nothing of the view.
    const D2D1_MATRIX_3X2_F* const world = shapes.context == host._paintFrameContext ? &shapes.world : nullptr;
    if (tellShapesOutside) [[unlikely]]
    {
        // As Debug::Write: an unexpected formatting exception keeps the original throw for the fatal report.
        const Failure::Scope failureScope;
        // As Invalidate asks: no extent (its text escaped, or a panel above it declares none) repaints the whole view.
        D2D1_RECT_F extent{};
        const bool repaintsView = ! ViewExtent(host, *control, true, extent);
        DeliverPaintOutsideReport(host, *control, shapes.drawn, world, PaintOutsideText(*control, allowed, shapes.drawn, textOutside, repaintsView));
    }
    else if (shapesNoted && host._paintMarks)
    {
        const Failure::Scope failureScope; // as above: a control that had no entry gets one here
        NotePaintMark(host, *control, shapesOutside ? &shapes.drawn : nullptr, world, false);
    }
#endif
}

PaintExtentAccess::OverlayScope::OverlayScope(ControlHost& overlayHost, const Control& control) noexcept : OverlayScope(overlayHost, control, nullptr)
{
}

PaintExtentAccess::OverlayScope::OverlayScope(ControlHost& overlayHost, const Control& control, const RenderEffectsAccess::Sample* glide) noexcept
    : host(overlayHost)
{
    if (glide) [[unlikely]]
        RenderEffectsAccess::PushSample(host, control, RenderEffectsAccess::Compose(RenderEffectsAccess::Current(control), *glide), true, effects);
    else if (RenderEffectsAccess::Has(control))
        RenderEffectsAccess::Push(host, control, true, effects);
    if (! IsDeclared(control) && host._paintClipBounded)
    {
        clipSuspended          = true;
        host._paintClipBounded = false;
    }
}

PaintExtentAccess::OverlayScope::~OverlayScope()
{
    if (clipSuspended)
        host._paintClipBounded = true;
    RenderEffectsAccess::Pop(host, effects);
}

// ---- Render effects (W5.3) --------------------------------------------------------------------------------------------

namespace
{
// The effects' values (the transform's six components, an opacity, the clip's rectangle and radii) as a sample in the
// coordinates the control's parent draws it in.
[[nodiscard]] RenderEffectsAccess::Sample MakeEffectsSample(
    const D2D1_RECT_F& bounds, const std::array<float, 6u>& m, float opacity, bool hasClip, const std::array<float, 6u>& c) noexcept
{
    RenderEffectsAccess::Sample sample{};
    sample.transformed = ! (m[0] == 1.0f && m[1] == 0.0f && m[2] == 0.0f && m[3] == 1.0f && m[4] == 0.0f && m[5] == 0.0f);
    if (sample.transformed)
    {
        // About the centre c of the bounds: p' = (p - c) M + c. The centre's own shift (c - c M) is added to the translation, not
        // the translation to the centre: a pure translation keeps its value exactly (W5.13 round 3c: 0.8 + 330 - 330 is 0.7999878
        // in float, so a move of one device pixel at 125% landed 0.0000153 px short and shifted anti-aliased edges).
        const float cx    = (bounds.left + bounds.right) * 0.5f;
        const float cy    = (bounds.top + bounds.bottom) * 0.5f;
        sample.matrix     = D2D1::Matrix3x2F(m[0], m[1], m[2], m[3], m[4] + (cx - (cx * m[0] + cy * m[2])), m[5] + (cy - (cx * m[1] + cy * m[3])));
        const float det   = m[0] * m[3] - m[1] * m[2];
        sample.invertible = std::isfinite(det) && std::abs(det) > 1.0e-9f;
    }
    sample.opacity = std::clamp(opacity, 0.0f, 1.0f);
    if (hasClip)
    {
        sample.clip     = true;
        sample.clipRect = D2D1::RoundedRect(
            D2D1::RectF(bounds.left + c[0], bounds.top + c[1], bounds.left + c[2], bounds.top + c[3]), (std::max)(0.0f, c[4]), (std::max)(0.0f, c[5]));
    }
    return sample;
}
} // namespace

RenderEffectsAccess::Sample RenderEffectsAccess::SampleAt(const Control& control, uint64_t nowUs) noexcept
{
    if (! Has(control))
        return {};
    const Control::RenderEffects& effects = *control._sideState->effects;
    Sample sample                         = MakeEffectsSample(control._bounds,
                                                              effects.transform.SampleAt(nowUs),
                                                              effects.opacity.Motion().SampleAt(nowUs).value,
                                                              effects.hasClip,
                                                              effects.hasClip ? effects.clip.SampleAt(nowUs) : std::array<float, 6u>{});
    // W5.13: a pure translation (no scale, rotation or skew) moves the subtree, its box and its text together, by whole device
    // pixels vertically, so text never shimmers against its box; X is used as given (exact at rest, where the motion lands on
    // its target). Paint, the painted extent, hit testing and the mapping helpers all read this sample. The snap alone keeps
    // the box on whole rows; the text keeps its row at a fractional scale because Push paints such a subtree at 96 DPI with
    // the pixel scale in the world transform (DirectWrite adds the translation unscaled when it rounds a baseline).
    // Limits (decided, L6): the snap applies only when the control's own transform is exactly a pure translation (an exact compare).
    // Inside a scaled or rotated ancestor nothing lands on whole pixels, the snap included (exempt by the plan).
    // A scale that lands on exactly 1 while a translation still moves snaps from that frame on, so Y steps by up to half a pixel once.
    const D2D1_MATRIX_3X2_F& m = sample.matrix;
    if (sample.transformed && control._host && m._11 == 1.0f && m._12 == 0.0f && m._21 == 0.0f && m._22 == 1.0f)
        sample.matrix._32 = SnapDipToPixel(*control._host, m._32);
    return sample;
}

RenderEffectsAccess::Sample RenderEffectsAccess::Current(const Control& control) noexcept
{
    // The instant of the frame on screen (shownUs: the effects' last tick, or the change that moved them), never a clock read
    // now. The clock can move between the tick that built a paint region and the paint (an embedded preparation reads the
    // application's clock, a native frame painted outside a wake reads real time), and between two reads of one paint: the
    // paint, the region, the cull, hit testing and UI Automation all see the effects the region was built for.
    if (! Has(control))
        return {};
    return SampleAt(control, control._host ? control._sideState->effects->shownUs : 0u);
}

void RenderEffectsAccess::ApplyGeometry(const Control& control, bool overlay, D2D1_RECT_F& rect) noexcept
{
    if (! Has(control))
        return;
    const Control::RenderEffects& effects = *control._sideState->effects;
    Sample sample                         = Current(control);
    sample.opacity                        = 1.0f;
    if (! sample.invertible && ! effects.transform.IsAtRest())
    {
        sample.invertible  = true;
        sample.transformed = false;
    }
    const D2D1_RECT_F local = rect;
    Apply(sample, overlay, rect);
    // A moving transform or clip is judged by where it goes too (the box of its extent now and at its target): a slide in from
    // off the view, or a clip opening from empty, shows while it moves. At rest, only where it is.
    if (effects.transform.IsAtRest() && (! effects.hasClip || effects.clip.IsAtRest()))
        return;
    Sample target = MakeEffectsSample(control._bounds, effects.transform.Target(), 1.0f, effects.hasClip, effects.clip.Target());
    if (! target.invertible)
        return;
    D2D1_RECT_F atTarget = local;
    Apply(target, overlay, atTarget);
    if (IsEmptyExtent(atTarget))
        return;
    rect = IsEmptyExtent(rect) ? atTarget : UnionRect(rect, atTarget);
}

void RenderEffectsAccess::Apply(const Sample& sample, bool overlay, D2D1_RECT_F& rect) noexcept
{
    if (! sample.invertible || (! overlay && sample.opacity <= 0.0f))
    {
        rect = D2D1::RectF();
        return;
    }
    if (sample.clip && ! overlay)
    {
        const D2D1_RECT_F clip = sample.clipRect.rect;
        rect                   = D2D1::RectF(
            (std::max)(rect.left, clip.left), (std::max)(rect.top, clip.top), (std::min)(rect.right, clip.right), (std::min)(rect.bottom, clip.bottom));
        if (IsEmptyExtent(rect))
        {
            rect = D2D1::RectF();
            return;
        }
    }
    if (sample.transformed)
        rect = TransformBox(sample.matrix, rect);
}

namespace
{
// The clip's geometry for its target (in the control's own coordinates, origin at its bounds' top-left), made when the target
// or the factory changed: never per frame. `now` is the clip where it is (same coordinates): a dimension the target collapses
// to zero takes its extent from it (or 1 DIP), so the mask maps a shape of some size to the clip in flight.
// A template only so that it names no private type of Control (Effects is Control::RenderEffects).
template <typename Effects>
[[nodiscard]] ID2D1Geometry* EnsureEffectClipGeometry(ID2D1DeviceContext& dc,
                                                      Effects& effects,
                                                      const D2D1_ROUNDED_RECT& target,
                                                      const D2D1_RECT_F& now) noexcept
{
    wil::com_ptr_nothrow<ID2D1Factory> factory;
    dc.GetFactory(factory.put());
    if (! factory)
        return nullptr;
    wil::com_ptr_nothrow<ID2D1RoundedRectangleGeometry>& geometry = effects.clipGeometry;
    const D2D1_ROUNDED_RECT& held                                 = effects.clipGeometryRect;
    if (geometry && effects.clipGeometryFactory == factory.get() && held.rect.left == target.rect.left && held.rect.top == target.rect.top &&
        held.rect.right == target.rect.right && held.rect.bottom == target.rect.bottom && held.radiusX == target.radiusX && held.radiusY == target.radiusY)
        return geometry.get();
    geometry.reset();
    effects.clipGeometryFactory = nullptr;
    D2D1_ROUNDED_RECT shape     = target;
    if (! (target.rect.right > target.rect.left))
    {
        const float width = now.right > now.left ? now.right - now.left : 1.0f;
        shape.rect.left   = now.right > now.left ? now.left : target.rect.left;
        shape.rect.right  = shape.rect.left + width;
    }
    if (! (target.rect.bottom > target.rect.top))
    {
        const float height = now.bottom > now.top ? now.bottom - now.top : 1.0f;
        shape.rect.top     = now.bottom > now.top ? now.top : target.rect.top;
        shape.rect.bottom  = shape.rect.top + height;
    }
    if (FAILED(CountedCreateRoundedRectangleGeometry(factory, shape, geometry.put())) || ! geometry)
    {
        geometry.reset();
        return nullptr;
    }
    effects.clipGeometryRect    = target;
    effects.clipGeometryShape   = shape;
    effects.clipGeometryFactory = factory.get();
    return geometry.get();
}

thread_local bool g_translatedSubtreeAtDeviceScale = true;

[[nodiscard]] bool TranslatedSubtreeAtDeviceScale() noexcept
{
    return g_translatedSubtreeAtDeviceScale;
}

// W5.13 round 4a: the host whose Push entered the device-scale state last on this thread (Pushed::outerDeviceScaleHost puts the
// one before it back), so a drawing helper handed a context and no host (DrawButtonChrome) recognises that host's context.
thread_local const ControlHost* t_deviceScaleHost = nullptr;
} // namespace

namespace Detail
{
void SetTranslatedSubtreeAtDeviceScaleForTest(bool enabled) noexcept
{
    g_translatedSubtreeAtDeviceScale = enabled;
}
} // namespace Detail

float PaintExtentAccess::TargetPixelScale(const ID2D1RenderTarget& target) noexcept
{
    const ControlHost* const host = t_deviceScaleHost;
    if (! host || ! host->_deviceScaleContext || static_cast<const ID2D1RenderTarget*>(host->_deviceScaleContext) != &target ||
        host->GetDeviceContext() != host->_deviceScaleContext)
        return 0.0f;
    return PixelScale(*host);
}

void RenderEffectsAccess::Push(ControlHost& host, const Control& control, bool overlay, Pushed& pushed) noexcept
{
    if (! host.GetDeviceContext() || ! Has(control))
        return;
    if (const Control::RenderEffects& effects = *control._sideState->effects; ! overlay)
        Detail::NoteMotionOffsetPaint(! effects.transform.IsAtRest() || (effects.hasClip && ! effects.clip.IsAtRest()));
    PushSample(host, control, Current(control), overlay, pushed);
}

RenderEffectsAccess::Sample RenderEffectsAccess::Compose(const Sample& effects, const Sample& glide) noexcept
{
    Sample sample = effects;
    if (glide.transformed)
    {
        // Row vectors: the control's matrix first, then the glide's (E * G).
        const D2D1_MATRIX_3X2_F& e = effects.matrix;
        const D2D1_MATRIX_3X2_F& g = glide.matrix;
        sample.matrix              = D2D1::Matrix3x2F(e._11 * g._11 + e._12 * g._21,
                                                      e._11 * g._12 + e._12 * g._22,
                                                      e._21 * g._11 + e._22 * g._21,
                                                      e._21 * g._12 + e._22 * g._22,
                                                      e._31 * g._11 + e._32 * g._21 + g._31,
                                                      e._31 * g._12 + e._32 * g._22 + g._32);
        sample.transformed         = true;
        sample.invertible          = effects.invertible && glide.invertible;
    }
    sample.opacity = effects.opacity * glide.opacity;
    return sample;
}

void RenderEffectsAccess::PushSample(ControlHost& host, const Control& control, const Sample& sample, bool overlay, Pushed& pushed) noexcept
{
    ID2D1DeviceContext* const dc = host.GetDeviceContext();
    if (! dc)
        return;
    if (! sample.invertible || (! overlay && (sample.opacity <= 0.0f || (sample.clip && IsEmptyExtent(sample.clipRect.rect)))))
    {
        // Nothing of the subtree shows (an empty or inverted clip included: no mask is made of it). A caller that paints anyway
        // draws into an empty clip.
        pushed.skip     = true;
        pushed.axisClip = true;
        dc->PushAxisAlignedClip(D2D1::RectF(), D2D1_ANTIALIAS_MODE_ALIASED);
        ++Detail::Work().frame.renderEffectSkips;
        return;
    }
    if (sample.transformed)
    {
        dc->GetTransform(&pushed.outerTransform);
        const D2D1_MATRIX_3X2_F& e = sample.matrix;
        const D2D1_MATRIX_3X2_F& o = pushed.outerTransform;
        // The control's matrix first, then the world it is drawn in (row vectors: world = E * outer).
        D2D1_MATRIX_3X2_F world = D2D1::Matrix3x2F(e._11 * o._11 + e._12 * o._21,
                                                   e._11 * o._12 + e._12 * o._22,
                                                   e._21 * o._11 + e._22 * o._21,
                                                   e._21 * o._12 + e._22 * o._22,
                                                   e._31 * o._11 + e._32 * o._21 + o._31,
                                                   e._31 * o._12 + e._32 * o._22 + o._32);
        // W5.13: DirectWrite rounds a text baseline as dip * scale * pixelsPerDip + translation, the world's translation unscaled
        // (SnapCellGlyphRunAxis), so a translation of whole device pixels that is not whole DIPs puts the text a fraction of a
        // pixel off the row its box moved to. Where the surface's pixels per DIP is not whole, the subtree of a snapped pure
        // translation (SampleAt's exact test) is painted at 96 DPI with the pixel scale in the world transform: every DIP lands
        // on the same device pixel, and the translation DirectWrite adds is in device pixels. A nested translation inside it
        // finds 96 DPI and composes as usual; the paint extent arithmetic maps such a world back (PaintExtentAccess::DipWorld).
        // Not at a whole scale (200%): there the same paint rasterizes glyphs differently even where their row is right
        // (measured, W5.13 round 3), so an odd number of device pixels still puts the text a row off there (open).
        // The state is kept on the host (ControlHost::_deviceScaleContext), never inferred from the context's DPI. The world the
        // control composes with must be axis-aligned at unit scale too: inside a scaled or rotated ancestor the subtree is drawn
        // as before (exempt, W5.13 round 3b-1).
        if (control._host && e._11 == 1.0f && e._12 == 0.0f && e._21 == 0.0f && e._22 == 1.0f && TranslatedSubtreeAtDeviceScale() &&
            host._deviceScaleContext != dc && o._11 == 1.0f && o._12 == 0.0f && o._21 == 0.0f && o._22 == 1.0f)
        {
            float dpiX = 0.0f;
            float dpiY = 0.0f;
            dc->GetDpi(&dpiX, &dpiY);
            const float ppd = dpiY / 96.0f;
            if (dpiX == dpiY && ppd > 0.0f && std::isfinite(ppd) && ppd != std::floor(ppd))
            {
                world = D2D1::Matrix3x2F(world._11 * ppd, world._12 * ppd, world._21 * ppd, world._22 * ppd, world._31 * ppd, world._32 * ppd);
                // The snapped Y is whole device pixels up to float rounding: whole exactly, so the rounding cannot move the text.
                if (const float whole = std::round(world._32); std::abs(world._32 - whole) <= 1.0f / 1024.0f)
                    world._32 = whole;
                pushed.outerDeviceScaleContext = host._deviceScaleContext;
                pushed.outerDeviceScaleDpi     = host._deviceScaleDpi;
                pushed.outerDeviceScale        = host._deviceScale;
                pushed.outerDeviceScaleHost    = std::exchange(t_deviceScaleHost, &host);
                pushed.dpi                     = true;
                host._deviceScaleContext       = dc;
                host._deviceScaleDpi           = dpiX;
                host._deviceScale              = ppd;
                dc->SetDpi(96.0f, 96.0f);
            }
        }
        // A translated control inside the subtree already at device scale (its world axis-aligned at exactly the kept scale)
        // composes its snapped Y onto whole device pixels as the outer one is rounded: e._32 * scale + o._32 is whole only up to
        // float rounding (31 / 1.75 * 1.75 is 30.999998), and DirectWrite's rounding of a baseline on a half pixel could flip.
        else if (host._deviceScaleContext == dc && e._11 == 1.0f && e._12 == 0.0f && e._21 == 0.0f && e._22 == 1.0f && o._12 == 0.0f && o._21 == 0.0f &&
                 o._11 == host._deviceScale && o._22 == host._deviceScale)
        {
            if (const float whole = std::round(world._32); std::abs(world._32 - whole) <= 1.0f / 1024.0f)
                world._32 = whole;
        }
        dc->SetTransform(world);
        pushed.transform = true;
    }
    if (overlay)
        return;
    D2D1_MATRIX_3X2_F world{};
    dc->GetTransform(&world);
    const bool rounded      = sample.clip && (sample.clipRect.radiusX > 0.0f || sample.clipRect.radiusY > 0.0f);
    const bool needGeometry = sample.clip && (rounded || world._12 != 0.0f || world._21 != 0.0f);
    ID2D1Geometry* geometry = nullptr;
    D2D1_MATRIX_3X2_F mask  = D2D1::Matrix3x2F::Identity();
    if (sample.clip)
    {
        // The cull and the text bound below follow the clip (conservatively, its box under a rotation).
        pushed.outerClip        = host._paintClipDip;
        pushed.outerClipBounded = host._paintClipBounded;
        pushed.clipNarrowed     = true;
        PaintExtentAccess::IntersectClip(host, world, sample.clipRect.rect);
        Control::RenderEffects& effects = *control._sideState->effects;
        if (needGeometry)
        {
            // The geometry is made for the clip's target; a moving clip maps its shape to where the clip is now (scale and
            // offset of the rectangle; the radii scale with it until the clip lands).
            const auto target = effects.clip.Target();
            const D2D1_ROUNDED_RECT t =
                D2D1::RoundedRect(D2D1::RectF(target[0], target[1], target[2], target[3]), (std::max)(0.0f, target[4]), (std::max)(0.0f, target[5]));
            const D2D1_RECT_F now = sample.clipRect.rect;
            const D2D1_RECT_F nowLocal =
                D2D1::RectF(now.left - control._bounds.left, now.top - control._bounds.top, now.right - control._bounds.left, now.bottom - control._bounds.top);
            geometry            = EnsureEffectClipGeometry(*dc, effects, t, nowLocal);
            const D2D1_RECT_F s = effects.clipGeometryShape.rect;
            const float sw = s.right - s.left, sh = s.bottom - s.top;
            const float sx = sw != 0.0f ? (now.right - now.left) / sw : 1.0f;
            const float sy = sh != 0.0f ? (now.bottom - now.top) / sh : 1.0f;
            mask           = D2D1::Matrix3x2F(sx, 0.0f, 0.0f, sy, now.left - s.left * sx, now.top - s.top * sy);
        }
        if (! geometry)
        {
            // A rectangle in an axis-aligned world (or, should the geometry fail, the clip's rectangle).
            dc->PushAxisAlignedClip(sample.clipRect.rect, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            pushed.axisClip = true;
        }
    }
    if (sample.opacity < 1.0f || geometry)
    {
        // A group: the subtree is composited once at its opacity (overlapping fills, borders and text do not show through one
        // another), masked by the clip's geometry. No layer object: the device context keeps its own (no CreateLayer).
        const D2D1_LAYER_PARAMETERS1 parameters = D2D1::LayerParameters1(sample.clip ? sample.clipRect.rect : D2D1::InfiniteRect(),
                                                                         geometry,
                                                                         D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                                                         mask,
                                                                         sample.opacity,
                                                                         nullptr,
                                                                         D2D1_LAYER_OPTIONS1_NONE);
        SurfaceBackdropAccess::PushLayer(host, *dc, parameters, nullptr);
        pushed.layer = true;
        ++Detail::Work().frame.renderEffectLayers;
    }
}

void RenderEffectsAccess::Pop(ControlHost& host, const Pushed& pushed) noexcept
{
    if (! (pushed.transform || pushed.axisClip || pushed.layer || pushed.clipNarrowed))
        return;
    if (pushed.layer)
        SurfaceBackdropAccess::NoteLayerPopped(host);
    if (ID2D1DeviceContext* const dc = host.GetDeviceContext())
    {
        if (pushed.layer)
            dc->PopLayer();
        if (pushed.axisClip)
            dc->PopAxisAlignedClip();
        if (pushed.dpi)
            dc->SetDpi(host._deviceScaleDpi, host._deviceScaleDpi); // exactly the DPI Push found
        if (pushed.transform)
            dc->SetTransform(pushed.outerTransform);
    }
    if (pushed.dpi)
    {
        host._deviceScaleContext = pushed.outerDeviceScaleContext;
        host._deviceScaleDpi     = pushed.outerDeviceScaleDpi;
        host._deviceScale        = pushed.outerDeviceScale;
        t_deviceScaleHost        = pushed.outerDeviceScaleHost;
    }
    if (pushed.clipNarrowed)
    {
        host._paintClipDip     = pushed.outerClip;
        host._paintClipBounded = pushed.outerClipBounded;
    }
}

void RenderEffectsAccess::StateMotion(const Control& control, bool& loop, uint64_t& settleTickMs) noexcept
{
    if (! Has(control))
        return;
    const Control::RenderEffects& effects = *control._sideState->effects;
    Detail::StateAnimatedMotion(loop, settleTickMs, effects.transform, effects.opacity, effects.clip);
}

void PaintExtentAccess::AddEffectExtentAt(ControlHost& host, const Control& control, uint64_t nowUs) noexcept
{
    if (host._paintRegion.full || ! Detail::PaintRegionsEnabled() || control._host != &host)
        return;
    D2D1_RECT_F rect{};
    if (! LocalExtent(host, control, rect))
    {
        MarkFull(host);
        return;
    }
    // As Extent and ViewExtent map a subtree: a panel holding overlay content is mapped as overlay (its clip and opacity cut
    // none of it).
    const bool overlay = HoldsOverlay(control);
    RenderEffectsAccess::Apply(RenderEffectsAccess::SampleAt(control, nowUs), overlay, rect);
    if (! MapToView(host, control._parent, overlay, rect))
    {
        MarkFull(host);
        return;
    }
    if (! IsInvertedExtent(rect))
        AddDip(host, rect);
}

#if DXUI_ENABLE_DIAGNOSTICS
void Detail::GetReferencePaintDropsForTest(uint64_t& requests, uint64_t& invalidations) noexcept
{
    requests      = g_referencePaintDroppedRequests.load(std::memory_order_relaxed);
    invalidations = g_referencePaintDroppedInvalidations.load(std::memory_order_relaxed);
}

uint64_t Detail::GetReferencePaintDroppedWholeFramesForTest() noexcept
{
    return g_referencePaintDroppedWholeFrames.load(std::memory_order_relaxed);
}

PaintExtentAccess::VerificationScope::VerificationScope(ControlHost& host) noexcept
    : _host(host),
      _work(Detail::Work()),
      _region(host._paintRegion),
      _inkEscapedNew(host._paintInkEscapedNew),
      _brushAges(),
      _formatAges(),
      _layouts(),
      _transitionBrushes(0u),
      _transitionBrushesUsed(host._transitionBrushesUsed)
{
    _observer = Detail::GetPaintObserverForTest(_observerContext);
    Detail::SetPaintObserverForTest(nullptr, nullptr);
    // Swapped, not copied: the reference paint finds empty caches and fills its own, which the end releases.
    _brushAges.reserve(host._brushCache.size());
    for (const auto& [key, entry] : host._brushCache)
        _brushAges.emplace_back(key, entry.lastUse);
    std::ranges::sort(_brushAges);
    _formatAges.reserve(host._configuredTextFormats.size());
    for (const auto& [key, entry] : host._configuredTextFormats)
        _formatAges.emplace_back(key, entry.lastUse);
    _layouts.swap(host._textLayoutCache);
    _transitionBrushes.swap(host._transitionBrushes);
    _surfaceBackdrop.swap(host._surfaceBackdropCache);
    host._transitionBrushesUsed       = 0u;
    Detail::g_paintVerificationActive = true;
}

PaintExtentAccess::VerificationScope::~VerificationScope()
{
    Detail::g_paintVerificationActive = false;
    std::erase_if(_host._brushCache,
                  [this](auto& entry)
    {
        const auto found = std::ranges::lower_bound(_brushAges, entry.first, {}, &std::pair<uint32_t, uint64_t>::first);
        if (found == _brushAges.end() || found->first != entry.first)
            return true;
        entry.second.lastUse = found->second;
        return false;
    });
    for (const auto& [key, lastUse] : _formatAges)
        if (const auto found = _host._configuredTextFormats.find(key); found != _host._configuredTextFormats.end())
            found->second.lastUse = lastUse;
    _host._textLayoutCache.swap(_layouts);
    _host._transitionBrushes.swap(_transitionBrushes);
    // The reference paint's own backdrop cache goes; the frame's comes back as it was.
    _host._surfaceBackdropCache.swap(_surfaceBackdrop);
    _surfaceBackdrop.reset();
    _host._transitionBrushesUsed = _transitionBrushesUsed;
    _host._paintRegion           = _region;
    _host._paintInkEscapedNew    = _inkEscapedNew;
    Detail::SetPaintObserverForTest(_observer, _observerContext);
    Detail::Work() = _work;
}
#endif

namespace
{
// An attach that is running (Control::ReparentWithPreviousInheritance), innermost first. The control being attached is not yet
// among its parent's children, so it outlives a parent that application code destroys inside the attach. ~Control then clears
// the control's parent, at any depth of the attached subtree's walk: whatever reads the ancestors next ends at the control.
struct RunningAttach final
{
    Control* child        = nullptr;
    const Control* parent = nullptr;
    RunningAttach* outer  = nullptr;
};
thread_local RunningAttach* t_runningAttach = nullptr;

// `host` is being destroyed: `control`, or the children of `container`, leave it if they are on it. A PropagateHost override that keeps
// this call from the library would leave them naming a freed host: the library then takes them off itself, at any depth.
void TakeOffHost(Control& control, ControlHost& host) noexcept;
void TakeChildrenOffHost(Control& container, ControlHost& host) noexcept
{
    const std::weak_ptr<int> lifetime = GetControlLifetimeToken(container);
    // A panel's own children: a collapsed Expander's content is no logical child. A PageHost ends its transition as it leaves (it
    // is final: no override keeps the call from it), so its page is all it holds.
    Panel* const panel = dynamic_cast<Panel*>(&container);
    for (size_t index = 0u; ! lifetime.expired() && index < (panel ? panel->GetChildren().size() : container.GetLogicalChildCount()); ++index)
    {
        Control* const child = panel ? panel->GetChildren()[index].get() : container.GetLogicalChild(index);
        if (! child)
            continue;
        if (AssignAccess::Host(*child))
            TakeOffHost(*child, host);
        else
            TakeChildrenOffHost(*child, host); // it has left: a control below it may have kept the call
    }
}
// The call itself has been made: `control` leaves the host past an override that kept it, and so does whatever is below `control`.
void TakeOffHostPastOverrides(Control& control, ControlHost& host) noexcept
{
    const std::weak_ptr<int> lifetime = GetControlLifetimeToken(control);
    if (AssignAccess::Host(control) == &host) [[unlikely]]
        ControlModelQueryAccess::LeaveHostPastOverrides(control);
    if (! lifetime.expired())
        TakeChildrenOffHost(control, host);
}
void TakeOffHost(Control& control, ControlHost& host) noexcept
{
    if (AssignAccess::Host(control) != &host)
        return;
    const std::weak_ptr<int> lifetime = GetControlLifetimeToken(control);
    ControlModelQueryAccess::ChildPropagateHost(control, nullptr);
    if (! lifetime.expired())
        TakeOffHostPastOverrides(control, host);
}
// `control` leaves whatever host it is on for none, also where its override answers "no host" by staying there or going to another.
void TakeOffEveryHost(Control& control) noexcept
{
    const std::weak_ptr<int> lifetime = GetControlLifetimeToken(control);
    if (ControlHost* const host = AssignAccess::Host(control))
        TakeOffHost(control, *host);
    if (lifetime.expired())
        return;
    if (ControlHost* const host = AssignAccess::Host(control))
        TakeOffHostPastOverrides(control, *host);
}
// Whatever is below `container` and on a host that its own container is not on leaves it: an override kept it from following.
void TakeStraysOffTheirHosts(Control& container) noexcept
{
    const std::weak_ptr<int> lifetime = GetControlLifetimeToken(container);
    Panel* const panel                = dynamic_cast<Panel*>(&container); // its own children, as in TakeChildrenOffHost
    for (size_t index = 0u; ! lifetime.expired() && index < (panel ? panel->GetChildren().size() : container.GetLogicalChildCount()); ++index)
    {
        Control* const child = panel ? panel->GetChildren()[index].get() : container.GetLogicalChild(index);
        if (! child)
            continue;
        const std::weak_ptr<int> childLifetime = GetControlLifetimeToken(*child);
        if (AssignAccess::Host(*child) && AssignAccess::Host(*child) != AssignAccess::Host(container))
            TakeOffEveryHost(*child);
        if (! childLifetime.expired())
            TakeStraysOffTheirHosts(*child);
    }
}
} // namespace

void Detail::ReleaseHostChanges(ControlHost& host) noexcept
{
    // Releasing one runs application code too (a PropagateHost override): each record says itself whether its control still exists.
    const auto release = [&host](Control& control) noexcept { TakeOffHost(control, host); };
    for (RunningAttach* attach = t_runningAttach; attach; attach = attach->outer) [[unlikely]]
        if (attach->child)
            release(*attach->child);
    for (HostChange* move = g_hostMoves; move; move = move->outer) [[unlikely]]
    {
        if (move->left != &host && move->joined != &host)
            continue;
        // A control that has reached the host it joins stays there when only the host it left goes: the rest of its join is done.
        if (! move->arrived || move->joined == &host)
            move->superseded = true;
        if (! move->lifetime.expired())
            release(*move->control);
    }
    for (PageInHand* held = g_pagesInHand; held; held = held->outer) [[unlikely]]
        if (held->page && ! held->lifetime.expired())
            release(*held->page);
    for (HostChange* walk = g_hostWalks; walk; walk = walk->outer) [[unlikely]]
    {
        if (walk->held)
        {
            for (std::unique_ptr<Control>& child : *walk->held)
            {
                if (! child || (child.get() == walk->leaving && walk->leavingLifetime->expired()))
                    continue;
                const std::weak_ptr<int> childLifetime = GetControlLifetimeToken(*child);
                // One that has left may hold a control that kept the call. The one that is leaving may be in its destructor: not walked.
                if (child.get() == walk->leaving || AssignAccess::Host(*child))
                    release(*child);
                else
                    TakeChildrenOffHost(*child, host);
                if (childLifetime.expired())
                    static_cast<void>(child.release());
            }
            continue;
        }
        if ((walk->left != &host && walk->joined != &host) || walk->lifetime.expired())
            continue;
        // Its children follow it to where the last change asked of it ends: the host a running one joins, or else where it stands.
        // A walk to where it stands would supersede the running one, which is between two other places than `host`.
        ControlHost* endsOn = AssignAccess::Host(*walk->control);
        for (const HostChange* move = g_hostMoves; move; move = move->outer) [[unlikely]]
        {
            if (move->control != walk->control || move->lifetime.expired())
                continue;
            if (! move->arrived && ! move->superseded)
                endsOn = move->joined;
            break; // the innermost: every other one is over
        }
        ControlModelQueryAccess::ChildPropagateHost(*walk->control, endsOn == &host ? nullptr : endsOn);
        if (! walk->lifetime.expired())
            TakeOffHostPastOverrides(*walk->control, host); // nothing is left, unless an override kept that call from the library
    }
}

Control::~Control()
{
    for (RunningAttach* attach = t_runningAttach; attach; attach = attach->outer) [[unlikely]]
    {
        if (attach->child == this)
            attach->child = nullptr;
        if (attach->parent != this)
            continue;
        attach->parent = nullptr;
        if (attach->child && attach->child->_parent == this)
            attach->child->_parent = nullptr;
    }
    // Normally a control leaves its host (PropagateHost(nullptr)) before it is destroyed; one destroyed while attached must
    // not leave the host counting it, which would turn hit-result reuse off for the host's life.
    if (_host && (_hitTestReporting & kHitTestCounted) != 0u)
        --_host->_unreportedHitControls;
}

void Control::RefreshLabelVisualPreparation() noexcept
{
    const auto* const label = dynamic_cast<const Label*>(this);
    if (! label)
        return;
    const bool plain = ! label->GetTypographyOverride() && GetMnemonic() == L'\0' && typeid(*this) == typeid(Label);
    if (plain == ! _visualPreparationEnabled)
        return;
    if (! plain)
    {
        EnableVisualContentPreparation();
        return;
    }
    // Plain again: nothing to prepare, and a stale prepared layout is released.
    _visualPreparationEnabled = false;
    _visualPreparationPending = false;
    CancelVisualContentPreparation();
}
#if DXUI_ENABLE_DIAGNOSTICS
bool Control::DebugIsHitTestReported() const noexcept
{
    return IsHitTestReported();
}

bool Control::DebugVisualPreparationEnabled() const noexcept
{
    return _visualPreparationEnabled;
}
#endif

Control* Control::HitTest(D2D1_POINT_2F point)
{
    return (_visible && _enabled && PointInRect(GetHitBounds(), point)) ? this : nullptr;
}

const Control* Control::HitTest(D2D1_POINT_2F point) const
{
    return (_visible && _enabled && PointInRect(GetHitBounds(), point)) ? this : nullptr;
}

Control* Control::HitTestOverlay(D2D1_POINT_2F /*point*/)
{
    return nullptr;
}

const Control* Control::HitTestOverlay(D2D1_POINT_2F /*point*/) const
{
    return nullptr;
}

bool Control::DismissOverlayOnPointerDown(ControlHost& host, D2D1_POINT_2F point)
{
    if (! IsVisible() || ! IsEnabled())
    {
        return false;
    }

    const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
    for (size_t childIndex = GetLogicalChildCount(); childIndex > 0u; --childIndex)
    {
        Control* const child = GetLogicalChild(childIndex - 1u);
        // W5.3: each child is asked in its own coordinates (a ScrollPanel passes its content point); a child behind a singular
        // transform shows nothing and is not asked. A logical child parented elsewhere is asked with the point as it is.
        const std::optional<D2D1_POINT_2F> local = ! child                  ? std::nullopt
                                                   : child->_parent == this ? RenderEffectsAccess::PointFor(child, point, this)
                                                                            : std::optional<D2D1_POINT_2F>(point);
        if (local && child->DismissOverlayOnPointerDown(host, *local))
        {
            return true;
        }
        if (selfLifetime.expired())
        {
            return false;
        }
    }

    return false;
}

POINT Control::ResolveContextMenuAnchor(ControlHost& host, bool keyboardInvocation, D2D1_POINT_2F pointDip) const noexcept
{
    const Failure::Scope outerFailureScope;
    // Pointer dispatch delivers positions in the control's own coordinates (W5.3: under its and its ancestors' render effects
    // and scroll offsets); a menu opens in the host's, where the point is shown (RenderEffectsAccess::ToHost). Walk the
    // logical parents, including non-Panel owners such as PageHost, before the virtual hit-bounds query so no control state
    // is read after that query. The walk also gathers, in the host's coordinates, the part of the window the scroll
    // viewports show.
    const D2D1_MATRIX_3X2_F toHost = RenderEffectsAccess::ToHost(*this);
    bool clipped                   = false;
    D2D1_RECT_F shown{};
    for (const Control* ancestor = _parent; ancestor; ancestor = ancestor->_parent)
    {
        const auto* scroll = dynamic_cast<const ScrollPanel*>(ancestor);
        if (! scroll)
            continue;
        // A viewport is in its panel's own coordinates, shown where the panel is. An outer viewport that shows nothing of
        // the inner ones prevails.
        D2D1_RECT_F viewport     = scroll->GetViewportRect();
        viewport.right           = (std::max)(viewport.left, viewport.right);
        viewport.bottom          = (std::max)(viewport.top, viewport.bottom);
        viewport                 = RenderEffectsAccess::MapRectOut(*scroll, viewport);
        const D2D1_RECT_F common = D2D1::RectF((std::max)(shown.left, viewport.left),
                                               (std::max)(shown.top, viewport.top),
                                               (std::min)(shown.right, viewport.right),
                                               (std::min)(shown.bottom, viewport.bottom));
        shown                    = clipped && common.left <= common.right && common.top <= common.bottom ? common : viewport;
        clipped                  = true;
    }
    if (keyboardInvocation)
    {
        // A keyboard menu opens at the reading-order start of the control's rectangle as shown, inside what the viewports
        // show: a control scrolled partly or wholly out of view would otherwise open its menu away from the window.
        const bool rightToLeft   = IsRightToLeft();
        const D2D1_RECT_F bounds = RenderEffectsAccess::BoxOf(GetHitBounds(), toHost);
        const float startX       = rightToLeft ? (std::max)(bounds.left, bounds.right - 16.0f) : (std::min)(bounds.right, bounds.left + 16.0f);
        pointDip                 = D2D1::Point2F(startX, bounds.top + ((bounds.bottom - bounds.top) * 0.5f));
        if (clipped)
            pointDip = D2D1::Point2F(std::clamp(pointDip.x, shown.left, shown.right), std::clamp(pointDip.y, shown.top, shown.bottom));
        return host.DipPointToScreenPoint(pointDip);
    }
    return host.DipPointToScreenPoint(D2D1::Matrix3x2F::ReinterpretBaseType(&toHost)->TransformPoint(pointDip));
}

WindowHostCursorKind Control::ResolveCursorKind(ControlHost& /*host*/, D2D1_POINT_2F /*pointDip*/) const noexcept
{
    return WindowHostCursorKind::Default;
}

// Attributed invalidations (W4.10): the control's painted extent, with what it paints below it, joins its host's paint region.
// An undeclared or unbounded extent, or a host the control is not attached to, repaints the whole view.
void Control::Invalidate(ControlHost& host) const
{
    // A control that reports every change of its record repaints with nothing undeclared for UI Automation (W8.2).
    const AttestedInvalidation reported(&host, ReportsOwnAccessibilityChanges(*this));
    PaintExtentAccess::Invalidate(host, *this);
}

void InvalidateCaretFlip(ControlHost& host, const Control& control, const D2D1_RECT_F* inkDip) noexcept
{
    const AttestedInvalidation reported(&host, ReportsOwnAccessibilityChanges(control));
    if (inkDip)
        PaintExtentAccess::InvalidateInk(host, control, *inkDip);
    else
        PaintExtentAccess::Invalidate(host, control);
}

void Control::RequestInvalidate() const noexcept
{
    if (_host)
    {
        const AttestedInvalidation reported(_host, ReportsOwnAccessibilityChanges(*this));
        PaintExtentAccess::Invalidate(*_host, *this);
    }
}

bool LayoutScopeAccess::MarkMeasureAncestorsPending(Control& first) noexcept
{
    ++Detail::Work().layout.measureInvalidations;
    bool hasLayoutOwner = false;
    for (Control* control = &first; control; control = control->_parent)
    {
        ++control->_measureRevision;
        if (control->_intrinsicLayoutEnabled)
        {
            control->_intrinsicAllocationRetryUsed = false;
            control->_intrinsicLayoutPending       = true;
            hasLayoutOwner                         = true;
            LayoutScopeAccess::MarkPending(*control);
        }
    }
    return hasLayoutOwner;
}

void Control::InvalidateMeasure() noexcept
{
    const bool hasLayoutOwner = LayoutScopeAccess::MarkMeasureAncestorsPending(*this);
    // Geometry moves only when the next preparation arranges it, and SetBounds then advances the interaction revision.
    // Until then input keeps meeting the geometry on screen, so an edit (a validation message, a multiline field's text)
    // neither drops the next key nor cancels a press.
    if (hasLayoutOwner && _host)
    {
        _host->_pendingStages.intrinsic = true;
        // The layout it asks for moves controls through SetBounds, which adds what moves; until then this control's paint.
        PaintExtentAccess::Invalidate(*_host, *this);
    }
}

void LayoutScopeAccess::InvalidateMeasureOfAssignment(Control& control) noexcept
{
    ControlHost* const host = control._host;
    // A detached control, a root, or one with no intrinsic owner above it has no layout to spare: today's eager path.
    bool ownerAbove = false;
    for (const Control* ancestor = control._parent; ancestor && ! ownerAbove; ancestor = ancestor->_parent)
        ownerAbove = ancestor->_intrinsicLayoutEnabled;
    if (! host || ! ownerAbove || ! Detail::LayoutScopePruningEnabled())
    {
        control.InvalidateMeasure();
        return;
    }
    if ((control._layoutFlags & kMeasureDeferred) == 0u)
    {
        try
        {
            if (host->_deferredMeasures.capacity() == 0u)
                host->_deferredMeasures.reserve(kDeferredMeasureCapacity);
            if (host->_deferredMeasures.size() >= kDeferredMeasureCapacity)
            {
                control.InvalidateMeasure();
                return;
            }
            host->_deferredMeasures.push_back({&control, GetControlLifetimeToken(control)});
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
        static_cast<void>(TakeMeasureSnapshot(control));
        control._layoutFlags = static_cast<uint8_t>(control._layoutFlags | kMeasureDeferred);
    }
    ++Detail::Work().layout.measureInvalidations;
    ++control._measureRevision;
    if (control._intrinsicLayoutEnabled)
    {
        control._intrinsicAllocationRetryUsed = false;
        control._intrinsicLayoutPending       = true;
        MarkPending(control);
    }
    // The resolution runs at the next preparation: ask for one, as the eager path does for a control below an owner. A
    // preparation pass that is running resolves it before the walk enters its next child or when it ends, and takes another
    // turn if it left an owner pending (PreparePendingPageLayout).
    host->_pendingStages.intrinsic = true;
    PaintExtentAccess::Invalidate(*host, control);
}

const Control* LayoutScopeAccess::TopmostIncompleteAncestor(const Control& control) noexcept
{
    const Control* incomplete = nullptr;
    for (const Control* ancestor = control._parent; ancestor; ancestor = ancestor->_parent)
        if (IsArrangementIncomplete(*ancestor))
            incomplete = ancestor;
    return incomplete;
}

// One queue entry, taken out of the queue: level by level, a control whose FlexPanel never reads its measure (a declared size),
// or (`check`) whose results are unchanged under every constraint the current layout consumed from it, stops the propagation;
// otherwise its parent's revision moves and the parent is checked. Below an owner whose latest arrangement did not succeed
// nothing is a cutoff point: the propagation reaches that owner, which is laid out again, as the eager invalidation does on any
// change below it. Returns whether application code may have run. It can change the tree or destroy any control, so
// recheck lifetimes before reading anything held across the call.
bool LayoutScopeAccess::PropagateEntry(ControlHost& host, Control& entry, bool check) noexcept
{
    bool ran         = false;
    Control* control = &entry;
    // The topmost incomplete ancestor, found once per entry; the levels below it are not checked. While it is set no check runs,
    // so no application code can destroy it before the propagation reaches it.
    const Control* incomplete = TopmostIncompleteAncestor(*control);
    while (control)
    {
        if (control == incomplete)
            incomplete = nullptr;
        const std::weak_ptr<int> lifetime = GetControlLifetimeToken(*control);
        bool cutoff                       = Detail::LayoutCutoffUncheckedForTest();
        if (! cutoff && ! incomplete)
            cutoff = IsArrangedAtDeclaredSize(*control);
        if (! cutoff && ! incomplete && check)
        {
            bool measured = false;
            cutoff        = MeasureUnchanged(*control, host, measured);
            ran           = ran || measured;
        }
        // Application code may have run: the control's lifetime first, then everything read again.
        if (lifetime.expired())
            return ran;
        if (cutoff)
        {
            ++Detail::Work().layout.measureCutoffs;
            return ran;
        }
        if (control->_host != &host)
            return ran;
        Control* const parent = control->_parent;
        if (! parent)
            return ran;
        const bool snapshot = TakeMeasureSnapshot(*parent);
        ++parent->_measureRevision;
        if (parent->_intrinsicLayoutEnabled)
        {
            parent->_intrinsicAllocationRetryUsed = false;
            parent->_intrinsicLayoutPending       = true;
            MarkPending(*parent);
            host._pendingStages.intrinsic = true;
        }
        if (! snapshot)
        {
            // No complete record of what the parent was asked: everything above it is invalidated as before.
            if (Control* const grandparent = parent->_parent)
            {
                if (check)
                {
                    ran = true; // An embedded preparation callback can run even when the cutoff measured nothing.
                    grandparent->InvalidateMeasure();
                }
                // A revision read can run inside layout and cannot invoke the preparation callback. The assignment
                // already requested preparation and marked its paint; any geometry that layout changes adds its own damage.
                else if (MarkMeasureAncestorsPending(*grandparent))
                    host._pendingStages.intrinsic = true;
            }
            return ran;
        }
        control = parent;
    }
    return ran;
}

bool LayoutScopeAccess::HasQueuedAtOrBelow(const ControlHost& host, const Control& control) noexcept
{
    for (const ControlHost::DeferredMeasure& entry : host._deferredMeasures)
        if (! entry.lifetime.expired() && entry.control && entry.control->_host == &host)
            for (const Control* at = entry.control; at; at = at->_parent)
                if (at == &control)
                    return true;
    return false;
}

void LayoutScopeAccess::ResolveBelowWithoutChecks(ControlHost& host, const Control& control) noexcept
{
    // Entries are taken out from the back, as Resolve does; no application code runs, so the indices stay valid.
    for (size_t index = host._deferredMeasures.size(); index-- > 0u;)
    {
        if (index >= host._deferredMeasures.size())
            continue;
        ControlHost::DeferredMeasure& entry = host._deferredMeasures[index];
        Control* const queued               = entry.lifetime.expired() ? nullptr : entry.control;
        bool below                          = false;
        for (const Control* at = queued; at && ! below; at = at->_parent)
            below = at == &control;
        if (! below)
            continue;
        host._deferredMeasures.erase(host._deferredMeasures.begin() + static_cast<std::ptrdiff_t>(index));
        if ((queued->_layoutFlags & kMeasureDeferred) == 0u || queued->_host != &host)
            continue;
        queued->_layoutFlags = static_cast<uint8_t>(queued->_layoutFlags & ~kMeasureDeferred);
        static_cast<void>(PropagateEntry(host, *queued, false));
    }
}

void Control::EnableIntrinsicLayout() noexcept
{
    _intrinsicLayoutEnabled = true;
    RequestIntrinsicLayout();
}

void Control::RequestIntrinsicLayout() noexcept
{
    if (_intrinsicLayoutEnabled)
    {
        _intrinsicAllocationRetryUsed = false;
        _intrinsicLayoutPending       = true;
        LayoutScopeAccess::MarkPending(*this);
        if (_host)
        {
            _host->_pendingStages.intrinsic = true;
            // A layout request: what the layout then changes reaches UI Automation through each child's SetBounds, which
            // marks it (W8.2), so the repaint that asks for the layout is a declared one.
            const AttestedInvalidation layout(_host);
            _host->Invalidate();
        }
    }
}

HRESULT Control::PrepareIntrinsicLayout(const MeasureContext& /*context*/) noexcept
{
    return S_OK;
}
void Control::EnableContentPreparation() noexcept
{
    _contentPreparationEnabled = true;
    RequestContentPreparation(false);
}
void Control::RequestContentPreparation(bool requestWake) const noexcept
{
    if (! _contentPreparationEnabled)
        return;
    _contentPreparationState = ContentPreparationState::Pending;
    LayoutScopeAccess::MarkPending(*this);
    if (_host)
    {
        _host->_pendingStages.content = true;
        // Application scheduling may retire this control. All state is set
        // before crossing that boundary; nothing is read after it returns.
        if (requestWake)
            _host->Invalidate();
    }
}
HRESULT Control::PrepareContent(ControlHost&) noexcept
{
    return S_OK;
}
void Control::CancelContentPreparation() noexcept
{
}
void Control::EnableVisualContentPreparation() noexcept
{
    _visualPreparationEnabled = true;
    RequestVisualContentPreparation(false);
}
void Control::RequestVisualContentPreparation(bool requestWake) const noexcept
{
    if (! _visualPreparationEnabled)
        return;
    _visualPreparationPending = true;
    LayoutScopeAccess::MarkPending(*this);
    if (_host)
    {
        _host->_pendingStages.visual = true;
        if (requestWake)
            _host->Invalidate();
    }
}
void LayoutScopeAccess::ResumeAfterWorkItem(const Control& control, bool visual) noexcept
{
    if (visual)
        control.RequestVisualContentPreparation(false);
    control.RequestContentPreparation(false);
    ControlHost* const host = control._host;
    if (! host)
        return;
    // Application scheduling may retire the control: nothing of it is read from here on.
    if (host->_embedded)
    {
        if (host->_embeddedInvalidate)
            host->_embeddedInvalidate(host->_embeddedContext);
        return;
    }
    host->InvalidateFor(static_cast<uint8_t>(Detail::Trace::FrameReason::Continuation));
}
void Control::PrepareVisualContent(ControlHost& /*host*/) noexcept
{
}
void Control::CancelVisualContentPreparation() noexcept
{
}
bool Control::AcceptsTextInputDuringPreparation() const noexcept
{
    return false;
}

void Control::PropagateHost(ControlHost* host) noexcept
{
    // The last change asked of a control wins: one that is running for it stops at its next question, also where the control is on
    // `host` already because that change has not taken it off, or put it on the other, yet.
    for (Detail::HostChange* running = Detail::g_hostMoves; running; running = running->outer) [[unlikely]]
        if (running->control == this && (_host != host || ! running->arrived))
            running->superseded = true;
    if (_host == host)
        return;

    // Measurements belong to the host that made them: none survive a move, even to a later host at the same address.
    _measureCache.reset();
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    ControlHost* const previousHost   = _host;
    Detail::HostChange move(Detail::g_hostMoves, *this, lifetime, previousHost, host);
    // Asked after each step that runs application code: whether the change ends there. The control may be gone, on another host, or
    // to stay where it is; a host that is gone is not read again (ReleaseHostChanges).
    std::optional<bool> caretEditable; // of the caret the departing host blinks for this control
    const auto ended = [this, &lifetime, &move, &caretEditable, previousHost]() noexcept
    {
        if (lifetime.expired())
            return true;
        if (! move.superseded)
            return false;
        // It stays on the host it was leaving, which has forgotten its requests and its caret: the caret blinks again from now, unless
        // the focus has gone to another field, whose caret it is. A rich title tooltip shown for it stays closed until the pointer next
        // rests there.
        if (! move.arrived && previousHost && _host == previousHost)
        {
            RequestVisualContentPreparation(false);
            if (std::exchange(_tickRequestPending, false))
                previousHost->RequestAnimationOnce(*this);
            if (caretEditable && ! lifetime.expired() && _host == previousHost && HasFocus() && previousHost->_caretClock.ownerLifetime.expired())
                previousHost->RestartCaret(*this, *caretEditable);
        }
        return true;
    };
    if (previousHost)
    {
        // W5.7 re-review M-a: a scroller leaving its host ends its pan and lands any overscroll at once.
        Detail::ScrollFeelAccess::EndGesture(*this, *previousHost);
        if (ended())
            return;
    }
    if (previousHost && _visualPreparationEnabled)
    {
        CancelVisualContentPreparation();
        if (ended())
            return;
        _visualPreparationPending = true;
    }
    if (previousHost)
    {
        // The departing host forgets this control's frame-schedule request before anything can call back; the host it
        // joins next ticks it once instead, so a transition in flight lands or resumes there.
        if (previousHost->IsCaretOwner(*this))
            caretEditable = previousHost->_caretClock.editable;
        if (previousHost->ForgetControl(*this))
            _tickRequestPending = true;
        previousHost->InvalidateRichTitleTooltip(this);
        if (ended())
            return;
        ++previousHost->_interactionRevision;
        // A control leaving the host may be (or contain) the supplemental tooltip's target.
        if (previousHost->MarkTooltipTargetStale())
        {
            previousHost->OnTooltipScheduleChanged();
            if (ended())
                return;
        }
        previousHost->Invalidate();
        if (ended())
            return;
    }
    if (host)
    {
        ++host->_interactionRevision;
        // A control joining the host may cover the supplemental tooltip's target.
        if (host->MarkTooltipTargetStale())
        {
            host->OnTooltipScheduleChanged();
            if (ended())
                return;
        }
        host->Invalidate();
        if (ended())
            return;
    }
    // A host reuses no hit result while it holds a control whose hit testing it cannot see.
    if (previousHost && (_hitTestReporting & kHitTestCounted) != 0u)
    {
        --previousHost->_unreportedHitControls;
        _hitTestReporting = static_cast<uint8_t>(_hitTestReporting & ~kHitTestCounted);
    }
    // W4.10: a tree change makes every cached painted extent of both hosts stale (both repaint whole frames above).
    if (previousHost)
        ++previousHost->_paintTopologyRevision;
    if (host)
    {
        ++host->_paintTopologyRevision;
        PaintExtentAccess::Resolve(*this);
    }
    else
        _paintKind = static_cast<uint8_t>(PaintKind::Unresolved);
    // W5.4: not yet painted on the host it joins, so a state set before its first paint there lands at once.
    _paintFlags = static_cast<uint8_t>(_paintFlags & ~PaintExtentAccess::kPainted);
#if defined(_DEBUG)
    // Outside its bounds on the host it joins too, it is reported and marked there.
    _paintFlags = static_cast<uint8_t>(_paintFlags & ~PaintExtentAccess::kShapesOutside);
#endif
    _host        = host;
    move.arrived = true;
    // W6.3: a queued invalidation belonged to the previous host (the eager InvalidateMeasure below replaces it), and work
    // marked below this control is reached from its new ancestors.
    LayoutScopeAccess::Forget(*this);
    if (LayoutScopeAccess::IsPending(*this) && _parent)
    {
        LayoutScopeAccess::ClearPending(*this);
        LayoutScopeAccess::MarkPending(*this);
    }
    // The count and the marks come before anything that runs application code, and the tick request last: a control that is taken out
    // there and put back before it has left stays on the host with this join as it is, nothing of which is made again.
    if (host && ! IsHitTestReported())
    {
        if (host->_unreportedHitControls++ == 0u && Detail::Trace::Listening()) [[unlikely]]
            Detail::Trace::HitReuseOff(host->_trace);
        _hitTestReporting = static_cast<uint8_t>(_hitTestReporting | kHitTestCounted);
    }
    // A Label subclass keeps the visual preparation a plain Label does without (its dynamic type is known only now).
    if (host)
        RefreshLabelVisualPreparation();
    RequestContentPreparation(false);
    RequestVisualContentPreparation(false);
    InvalidateMeasure();
    if (ended())
        return;
    RequestIntrinsicLayout();
    // Stopped before this, a control that stays on the host has its tick asked for by the detach that did not take it off.
    if (! ended() && host && std::exchange(_tickRequestPending, false))
        host->RequestAnimationOnce(*this);
}

void Control::SetParent(Panel* parent) noexcept
{
    Reparent(parent, parent ? parent->_host : nullptr);
}

void Control::Reparent(Panel* parent, ControlHost* host) noexcept
{
    ReparentWithPreviousInheritance(parent, host, GetFlowDirection(), GetDensity());
}

void Control::ReparentWithPreviousInheritance(Control* parent, ControlHost* host, FlowDirection flowDirection, Density density) noexcept
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> lifetime       = GetLifetimeToken();
    const std::weak_ptr<int> parentLifetime = parent ? parent->GetLifetimeToken() : std::weak_ptr<int>{};
    // The flow direction and density a control inherits resolve through its parent chain (a root takes its host's
    // density). A parent's own change is announced to its children; a move changes them just the same, so the moved
    // control hears it the same way: once, after it stands in its final place, and only when a value differs. A child
    // that inherits what its parent already has, and a host being torn down, announce nothing. Snapshot the previous
    // values before callbacks can retire the old parent; this operation reads only the new parent chain.
    // W4.10: a move within one host leaves its host unchanged but the panels' painted extents stale.
    // Topology repaints the whole view.
    if (_parent != parent && _host)
    {
        ++_host->_paintTopologyRevision;
        PaintExtentAccess::MarkFull(*_host);
    }
    RunningAttach attach{.child = this, .parent = parent, .outer = t_runningAttach};
    t_runningAttach      = &attach;
    const auto endAttach = wil::scope_exit([&attach]() noexcept { t_runningAttach = attach.outer; });
    _parent              = parent;
    if (parent || host)
    {
        _detachedFlowDirection.reset();
        _detachedDensity.reset();
    }
    const bool followsParent = parent && parent->_host == host;
    // After each step that runs application code: whether the control and its parent still exist. A parent taken out of its
    // host there, or put in another, does not reach this control, which is not yet among its children: the control follows it.
    // That walk runs application code too, which may move the parent again or destroy the host it had reached: the control follows
    // again, but a few times only in one attach, or code that moves the parent at every change would never let it return. An override
    // that keeps the control from joining its parent's host, or puts it on another, is asked again as often. A control that is then
    // still on a host its parent is not on leaves it for no host, and so does, after each time, whatever is below it on a host that
    // its own container is not on: nothing would take them off when that host is destroyed.
    constexpr int kMostFollows  = 4;
    int follows                 = 0;
    const auto standsWithParent = [this, parent, followsParent, &lifetime, &parentLifetime, &follows]() noexcept
    {
        if (lifetime.expired())
            return false;
        if (! parent)
            return true;
        while (followsParent && ! parentLifetime.expired() && _host != parent->_host) [[unlikely]]
        {
            const bool leaves = follows == kMostFollows;
            if (! leaves)
            {
                ++follows;
                PropagateHost(parent->_host);
            }
            else
                TakeOffEveryHost(*this);
            if (! lifetime.expired())
                TakeStraysOffTheirHosts(*this);
            if (lifetime.expired())
                return false;
            if (leaves)
                break;
        }
        if (! parentLifetime.expired())
            return true;
        _parent = nullptr;
        return false;
    };
    PropagateHost(parent ? parent->_host : nullptr);
    if (! standsWithParent())
        return;
    if (! followsParent && host != _host)
    {
        PropagateHost(host);
        if (! standsWithParent())
            return;
    }
    if (GetFlowDirection() != flowDirection)
    {
        OnFlowDirectionChanged();
        if (! standsWithParent())
            return;
    }
    if (GetDensity() != density)
    {
        OnDensityChanged();
        static_cast<void>(standsWithParent());
    }
}

Panel* Control::GetParent() const noexcept
{
    return dynamic_cast<Panel*>(_parent);
}

void Control::OnBoundsChanged() noexcept
{
}

void Control::OnFlowDirectionChanged() noexcept
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    InvalidateMeasure();
    if (lifetime.expired())
        return;
    if (_host && _host->GetFocusControl() == this && SupportsTextInput())
    {
        _host->SyncTextInput(this);
        if (lifetime.expired())
        {
            return;
        }
    }
    RequestInvalidate();
}

void Control::OnDensityChanged() noexcept
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    InvalidateMeasure();
    if (lifetime.expired())
        return;
    if (_host && _host->GetFocusControl() == this && SupportsTextInput())
    {
        _host->SyncTextInput(this);
        if (lifetime.expired())
        {
            return;
        }
    }
    RequestInvalidate();
}

void Control::OnEnabledChanged(bool /*enabled*/) noexcept
{
}

void Control::OnHidden() noexcept
{
}

void Control::OnHostDpiChanged(ControlHost& /*host*/) noexcept
{
    InvalidateMeasure();
}

void Control::OnFocusChanged(ControlHost& /*host*/, bool focused)
{
    _hasFocus = focused;
}

void Control::OnHoverChanged(ControlHost& /*host*/, bool hovered)
{
    _hovered = hovered;
}

void Control::OnCaptureLost(ControlHost& /*host*/)
{
}

bool Control::SupportsTextInput() const noexcept
{
    return false;
}

bool Control::AcceptsTypedText() const noexcept
{
    return SupportsTextInput();
}

std::optional<D2D1_RECT_F> Control::GetTextInputViewportRect() const noexcept
{
    return std::nullopt;
}

std::optional<D2D1_RECT_F> Control::GetTextInputCaretRect(const ControlHost& /*host*/, size_t /*controlTextIndex*/) const noexcept
{
    return std::nullopt;
}

std::optional<std::vector<D2D1_RECT_F>> Control::GetTextInputRangeRects(const ControlHost& /*host*/,
                                                                        size_t /*controlTextStartIndex*/,
                                                                        size_t /*controlTextEndIndex*/) const
{
    return std::nullopt;
}

std::optional<size_t> Control::HitTestTextInputPoint(const ControlHost& /*host*/, D2D1_POINT_2F /*point*/) const noexcept
{
    return std::nullopt;
}

bool Control::ExportTextInputState(TextInputState& /*outState*/) const
{
    return false;
}

bool Control::ImportTextInputState(ControlHost& /*host*/, const TextInputState& /*state*/, bool /*notifyChange*/)
{
    return false;
}

std::vector<std::unique_ptr<Control>>& Panel::AccessChildren() noexcept
{
    return _children;
}

const std::vector<std::unique_ptr<Control>>& Panel::AccessChildren() const noexcept
{
    return _children;
}

} // namespace DxUi
