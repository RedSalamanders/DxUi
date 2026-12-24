#include <DxUi/Failure.h>

#include "DxUi.CompositionLayers.h"
#include "DxUi.Internal.h"
#include "DxUi.MotionPolicy.h"
#include "DxUi.RetainedCaches.h"
#include "TextClipboard.h"
#include "TextStoreTarget.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <cwctype>
#include <format>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <random>
#include <ranges>
#include <string>
#include <typeinfo>
#include <unordered_map>
#include <utility>
#include <vector>

#include <UIAutomation.h>
#include <d3d11_4.h>
#include <dcomp.h>
#include <dwmapi.h>
#include <dxgi1_6.h>
#include <imm.h>
#include <richedit.h>
#include <windowsx.h>

#include "DxUi.FramePacer.h"
#include "DxUi.GridGlyphRuns.h"
#include "DxUi.PageTransition.h"
#include "DxUi.PointerContacts.h"
#include "DxUi.ScrollMotion.h"
#include "DxUi.Typography.h"
#include "DxUi/FrameRuntime.h"
#include "Support/AnimationDispatcher.h"
#include "Support/Diagnostics.h"
#include "Support/FramePacing.Tests.Hooks.h"
#include "Support/NativeRendering.h"
#include "Support/RetainedCaches.Tests.Hooks.h"
#include "Support/Trace.h"
#include "Support/WindowMessages.h"

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dcomp.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dwrite.lib")

namespace DxUi
{
[[nodiscard]] bool IsDeviceLossHResult(HRESULT hr) noexcept
{
    return hr == D2DERR_RECREATE_TARGET || hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET || hr == DXGI_ERROR_DEVICE_HUNG ||
           hr == DXGI_ERROR_DRIVER_INTERNAL_ERROR;
}

[[nodiscard]] HRESULT CreateD3D11DeviceWithWarpFallback(UINT creationFlags,
                                                        std::span<const D3D_FEATURE_LEVEL> featureLevels,
                                                        bool forceWarp,
                                                        ID3D11Device** device,
                                                        D3D_FEATURE_LEVEL* featureLevel,
                                                        ID3D11DeviceContext** context,
                                                        D3D_DRIVER_TYPE* driverType) noexcept
{
    return Detail::CreateD3D11DeviceWithWarpFallback(
        creationFlags, featureLevels, forceWarp, device, featureLevel, context, driverType, Detail::SystemD3D11DeviceCreator());
}

[[nodiscard]] HRESULT Detail::CreateD3D11DeviceWithWarpFallback(UINT creationFlags,
                                                                std::span<const D3D_FEATURE_LEVEL> featureLevels,
                                                                bool forceWarp,
                                                                ID3D11Device** device,
                                                                D3D_FEATURE_LEVEL* featureLevel,
                                                                ID3D11DeviceContext** context,
                                                                D3D_DRIVER_TYPE* driverType,
                                                                Detail::D3D11DeviceCreator creator) noexcept
{
    if (! device || ! featureLevel || ! context)
    {
        return E_POINTER;
    }

    *device       = nullptr;
    *featureLevel = D3D_FEATURE_LEVEL{};
    *context      = nullptr;
    if (driverType)
    {
        *driverType = D3D_DRIVER_TYPE_UNKNOWN;
    }

    if (! creator || featureLevels.empty() || featureLevels.size() > std::numeric_limits<UINT>::max())
    {
        return E_INVALIDARG;
    }

    wil::com_ptr_nothrow<ID3D11Device> createdDevice;
    wil::com_ptr_nothrow<ID3D11DeviceContext> createdContext;
    D3D_FEATURE_LEVEL createdFeatureLevel = D3D_FEATURE_LEVEL{};

    const auto tryCreateDevice = [&](D3D_DRIVER_TYPE requestedDriverType) noexcept
    {
        createdDevice.reset();
        createdContext.reset();
        createdFeatureLevel = D3D_FEATURE_LEVEL{};

        // Drivers may handle a C++ exception internally before returning an
        // HRESULT. Keep the allowance at the native ABI, including each retry.
        const HRESULT created = Failure::InvokeNative(creator,
                                                      nullptr,
                                                      requestedDriverType,
                                                      nullptr,
                                                      creationFlags,
                                                      featureLevels.data(),
                                                      static_cast<UINT>(featureLevels.size()),
                                                      static_cast<UINT>(D3D11_SDK_VERSION),
                                                      createdDevice.addressof(),
                                                      &createdFeatureLevel,
                                                      createdContext.addressof());
        if (SUCCEEDED(created))
            Detail::NoteResourceCreated(Detail::ResourceKind::d3d11Device, createdDevice.get());
        return created;
    };

    D3D_DRIVER_TYPE createdDriverType = D3D_DRIVER_TYPE_WARP;
    HRESULT hr                        = S_OK;
    if (forceWarp)
    {
        hr = tryCreateDevice(D3D_DRIVER_TYPE_WARP);
    }
    else
    {
        createdDriverType = D3D_DRIVER_TYPE_HARDWARE;
        hr                = tryCreateDevice(D3D_DRIVER_TYPE_HARDWARE);
        if (FAILED(hr))
        {
            createdDriverType = D3D_DRIVER_TYPE_WARP;
            hr                = tryCreateDevice(D3D_DRIVER_TYPE_WARP);
        }
    }

    // SDK layers are optional on deployment machines and native ARM64 CI. Preserve all other flags and
    // hardware/WARP policy; retry exactly once only for the documented missing-debug-component error.
    if (hr == DXGI_ERROR_SDK_COMPONENT_MISSING && (creationFlags & D3D11_CREATE_DEVICE_DEBUG))
    {
        Debug::Warning(L"DxUi::ControlHost: D3D11 SDK debug layer unavailable; retrying without the optional layer.");
        return Detail::CreateD3D11DeviceWithWarpFallback(
            creationFlags & ~D3D11_CREATE_DEVICE_DEBUG, featureLevels, forceWarp, device, featureLevel, context, driverType, creator);
    }

    if (FAILED(hr) || ! createdDevice || ! createdContext)
    {
        return FAILED(hr) ? hr : E_FAIL;
    }

    *device       = createdDevice.detach();
    *featureLevel = createdFeatureLevel;
    *context      = createdContext.detach();
    if (driverType)
    {
        *driverType = createdDriverType;
    }
    return hr;
}

namespace
{
constexpr wchar_t kDiagnosticsProp[]           = L"DxUi.Diagnostics";
constexpr uint64_t kTooltipFallbackShowDelayMs = 500u;
constexpr uint64_t kTooltipMinShowDelayMs      = 100u;
constexpr uint64_t kTooltipMaxShowDelayMs      = 2500u;

// Native callbacks can destroy their host before the operation that invoked them unwinds. Keep the
// retirement marker on the owner thread's stack so a detach or a new object at the same address cannot reset it.
class NativeHostCall final
{
public:
    explicit NativeHostCall(const ControlHost& host) noexcept : _host(&host), _previous(_active)
    {
        _active = this;
    }
    NativeHostCall(const NativeHostCall&)            = delete;
    NativeHostCall(NativeHostCall&&)                 = delete;
    NativeHostCall& operator=(const NativeHostCall&) = delete;
    NativeHostCall& operator=(NativeHostCall&&)      = delete;
    ~NativeHostCall()
    {
        _active = _previous;
    }

    [[nodiscard]] bool IsAlive() const noexcept
    {
        return _host != nullptr;
    }

    static void Abandon(const ControlHost& host) noexcept
    {
        for (auto* call = _active; call; call = call->_previous)
            if (call->_host == &host)
                call->_host = nullptr;
    }

private:
    static inline thread_local NativeHostCall* _active = nullptr;
    const ControlHost* _host;
    NativeHostCall* const _previous;
};

// W9.2 (Rendering_Win32Host.md, "Video memory"): the cap of Direct2D's texture caches on the thread's native device.
constexpr UINT64 kNativeDirect2DTextureMemoryBytes = 32ull * 1024ull * 1024ull;
#if DXUI_ENABLE_DIAGNOSTICS
// Tests only (SetUnseenVideoMemoryReleaseForTest): false keeps a minimized or hidden host's memory as before W9.2.
thread_local bool unseenVideoMemoryRelease = true;
// Tests only (SetHiddenReleaseAtNextMessageForTest): false releases a hidden host's memory inside the hide.
thread_local bool hiddenReleaseAtNextMessage = true;
// Tests only (SetNextCompositionContentResultForTest): the result the next composition content commit reports; S_OK: none.
thread_local HRESULT t_nextCompositionContentResultForTest = S_OK;
#else
constexpr bool unseenVideoMemoryRelease   = true;
constexpr bool hiddenReleaseAtNextMessage = true;
#endif

#if DXUI_ENABLE_DIAGNOSTICS
// W4.9: what each window presents, as far as the window frame verifier knows it (Rendering_Win32Host.md, "Partial present", the
// duty to invalidate): the image after the host's last S_OK present, built from the back buffer of each frame the verifier read
// (all of it for a whole frame; the previous image with the region's rectangles replaced for a region frame). It is current
// while `presents` equals the host's count of S_OK presents and the window and chain are the same; any other present, a chain
// released or made again, or a presented frame the verifier did not read makes it unknown until the next whole frame.
// The rectangles that present updated (all of it when `whole`) are kept too: the next Present1 copies them, outside its own
// rectangles, from that image into the buffer it presents, and the rest of that buffer is what it held when the frame drew.
struct PresentedRecord final
{
    const ControlHost* host = nullptr;
    HWND hwnd               = nullptr;
    const void* chain       = nullptr;
    uint64_t presents       = 0u;
    WindowHostBitmapCapture image;
    std::array<RECT, 8u> rects{}; // ControlHost::kPaintRegionRects (asserted where it is written)
    size_t rectCount = 0u;
    bool whole       = true;
};
thread_local std::vector<PresentedRecord> t_presentedRecords;
[[nodiscard]] PresentedRecord* FindPresentedRecord(const ControlHost* host) noexcept
{
    for (PresentedRecord& record : t_presentedRecords)
        if (record.host == host)
            return &record;
    return nullptr;
}
void ErasePresentedRecord(const ControlHost* host) noexcept
{
    std::erase_if(t_presentedRecords, [host](const PresentedRecord& record) noexcept { return record.host == host; });
}
#endif

struct TopLevelDxgiFactory
{
    wil::com_ptr_nothrow<IDXGIFactory2> factory;
    uint32_t refCount            = 0u;
    uint32_t associationAttempts = 0u;
    bool associated              = false;
};

struct SharedWindowHostGraphicsResources
{
    wil::com_ptr_nothrow<ID3D11Device> d3dDevice;
    wil::com_ptr_nothrow<ID3D11DeviceContext> d3dContext;
    wil::com_ptr_nothrow<IDXGIFactory2> dxgiFactory;
    std::unordered_map<HWND, TopLevelDxgiFactory> topLevelDxgiFactories;
    wil::com_ptr_nothrow<IDCompositionDesktopDevice> dcompDevice;
    wil::com_ptr_nothrow<ID2D1Factory1> d2dFactory;
    wil::com_ptr_nothrow<ID2D1Device> d2dDevice;
    wil::com_ptr_nothrow<IDWriteFactory> dwriteFactory;
    DWORD ownerThreadId            = 0u;
    D3D_FEATURE_LEVEL featureLevel = D3D_FEATURE_LEVEL_11_0;
    uint64_t generation            = 1u;
    uint32_t attachedHostCount     = 0u;
    uint32_t retiringFrameCount    = 0u;
    // W2.4: EmbeddedHosts attached on the thread. While any is, the stack outlives the last native host (a retained resource:
    // Rendering_Win32Host.md, "Shared device stack").
    uint32_t embeddedHostCount = 0u;
    bool lostForTest           = false;
    bool forceWarp             = false;

    [[nodiscard]] bool HasNativeUsers() const noexcept
    {
        return attachedHostCount != 0u || retiringFrameCount != 0u;
    }
};

struct WindowHostDirtyRectMetrics
{
    bool isPartialDirty = false;
    uint64_t count      = 0u;
    uint64_t areaPx     = 0u;
};

// W4.9: what Render receives from WM_PAINT: "the paint region" (the update region was already folded into it). Any other
// rectangle is folded first; nullptr renders the whole window.
constexpr RECT kPaintRegionFrame{};

// W4.9: why the next native frame is whole (ControlHost::_wholeFrameReason; one work counter each).
namespace WholeFrame
{
constexpr uint8_t kBufferReset   = 1u; // a new, resized or recovered swap chain: its buffers hold no presented frame
constexpr uint8_t kDpi           = 2u;
constexpr uint8_t kTextRendering = 3u;
constexpr uint8_t kShown         = 4u; // a show after hide, a restore from minimized
constexpr uint8_t kPresentFailed = 5u; // the previous present returned something other than S_OK
constexpr uint8_t kUnpresented   = 6u; // a render drew into the back buffer and presented nothing
constexpr uint8_t kTargetRead    = 7u; // a caller read the target (a capture)
} // namespace WholeFrame

// W9.2: what a message delivered while the host is inside its frame asked for, carried out when the frame has ended
// (ControlHost::_frameEndWork, EndFrameInFlight).
namespace FrameEndWork
{
constexpr uint8_t kReleaseHidden     = 1u << 0u; // ReleaseVideoMemoryWhileUnseen(L"hidden")
constexpr uint8_t kReleaseMinimized  = 1u << 1u; // ReleaseVideoMemoryWhileUnseen(L"minimized")
constexpr uint8_t kDiscardSize       = 1u << 2u; // DiscardSizeDependentResources (a zero size, a detach, a device loss)
constexpr uint8_t kDiscardDevice     = 1u << 3u; // DiscardDeviceResources (a detach, a device loss)
constexpr uint8_t kResetTarget       = 1u << 4u; // PrepareForSwapChainResize (a DPI change)
constexpr uint8_t kRepaint           = 1u << 5u; // a nested render was refused: its region is painted by a frame of its own
constexpr uint8_t kRetireSharedStack = 1u << 6u; // a detached frame still uses the shared device stack
constexpr uint8_t kProcessExit       = 1u << 7u;
// The frame in flight no longer paints what will be shown: it presents nothing.
constexpr uint8_t kTeardown = kReleaseHidden | kReleaseMinimized | kDiscardSize | kDiscardDevice | kResetTarget;
} // namespace FrameEndWork

void CountWholeFrame(uint8_t reason) noexcept
{
    auto& frame = Detail::Work().frame;
    switch (reason)
    {
        case WholeFrame::kBufferReset: ++frame.wholeFramesBufferReset; break;
        case WholeFrame::kDpi: ++frame.wholeFramesDpi; break;
        case WholeFrame::kTextRendering: ++frame.wholeFramesTextRendering; break;
        case WholeFrame::kShown: ++frame.wholeFramesShown; break;
        case WholeFrame::kPresentFailed: ++frame.wholeFramesPresentFailed; break;
        case WholeFrame::kUnpresented: ++frame.wholeFramesUnpresented; break;
        case WholeFrame::kTargetRead: ++frame.wholeFramesTargetRead; break;
        default: ++frame.wholeFramesBufferReset; break; // a flag set by a path that names no reason: treated as a reset
    }
}

// Test seam (FramePacing.Tests.Hooks.h): the next partial Present1 on this thread passes one rectangle reaching past the
// buffer, so DXGI itself fails the call.
thread_local bool t_nextPresentRectOutOfBufferForTest = false;

void EmitWindowHostFrameMetrics(
    uint64_t totalUs, uint64_t updateUs, uint64_t renderUs, uint64_t presentUs, const WindowHostDirtyRectMetrics& dirtyMetrics) noexcept
{
    EmitFrameMetric(L"dxui.frame.total_us", totalUs);
    EmitFrameMetric(L"dxui.frame.update_us", updateUs);
    EmitFrameMetric(L"dxui.frame.render_us", renderUs);
    EmitFrameMetric(L"dxui.frame.present_us", presentUs);
    Debug::Perf::EmitValue(L"dxui.frame.dirty_rect_count", dirtyMetrics.count);
    Debug::Perf::EmitValue(L"dxui.frame.dirty_rect_area_px", dirtyMetrics.areaPx);
}

// The trace provider's input-received event for one native input message; any other message writes nothing.
template <typename Correlation> void TraceWindowHostInput(Correlation& correlation, UINT msg) noexcept
{
    using Detail::Trace::InputKind;
    InputKind kind{};
    switch (msg)
    {
        case WM_MOUSEMOVE: kind = InputKind::PointerMove; break;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONDBLCLK:
        case WM_MBUTTONDOWN:
        case WM_MBUTTONDBLCLK:
        case WM_XBUTTONDOWN:
        case WM_XBUTTONDBLCLK: kind = InputKind::PointerDown; break;
        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
        case WM_MBUTTONUP:
        case WM_XBUTTONUP: kind = InputKind::PointerUp; break;
        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL: kind = InputKind::Wheel; break;
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN: kind = InputKind::KeyDown; break;
        case WM_KEYUP:
        case WM_SYSKEYUP: kind = InputKind::KeyUp; break;
        case WM_CHAR: kind = InputKind::Character; break;
        default: return;
    }
    Detail::Trace::InputReceived(correlation, kind);
}

// W3.7: the messages that dispatch a pending pointer move before they are handled (Rendering_Win32Host.md, "Pointer-move
// pacing"). WM_SETCURSOR is not one: its cursor query is answered at its own point, and it precedes every uncaptured move.
[[nodiscard]] bool FlushesPendingPointerMove(UINT msg, WPARAM wp) noexcept
{
    if (msg >= WM_KEYFIRST && msg <= WM_KEYLAST)
        return true; // key down and up, system keys, characters, dead characters
    if (msg >= WM_IME_STARTCOMPOSITION && msg <= WM_IME_KEYLAST)
        return true; // IME composition start, change and end
    switch (msg)
    {
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
        case WM_RBUTTONDBLCLK:
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP:
        case WM_MBUTTONDBLCLK:
        case WM_XBUTTONDOWN:
        case WM_XBUTTONUP:
        case WM_XBUTTONDBLCLK:
        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL:
        case WM_MOUSEHOVER:
        case WM_MOUSELEAVE:
        case WM_NCMOUSEMOVE:
        case WM_NCMOUSELEAVE:
        case WM_NCLBUTTONDOWN:
        case WM_NCRBUTTONDOWN:
        case WM_NCMBUTTONDOWN:
        case WM_CONTEXTMENU:
        case WM_CAPTURECHANGED:
        case WM_CANCELMODE:
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
        case WM_ACTIVATE:
        case WM_ACTIVATEAPP:
        case WM_ENTERMENULOOP:
        case WM_ENTERSIZEMOVE:
        case WM_DPICHANGED:
        case WM_DPICHANGED_AFTERPARENT:
        case WM_IME_CHAR:
        case WM_IME_REQUEST:
        case WM_POINTERDOWN:
        case WM_POINTERUP:
        case WM_POINTERUPDATE:
        case WM_POINTERLEAVE:
        case WM_POINTERCAPTURECHANGED:
        case WM_TOUCH:
        case WM_GESTURE: return true;
        case WM_SHOWWINDOW: return wp == FALSE;
        case WM_SIZE: return wp == SIZE_MINIMIZED;
        default: return false;
    }
}

[[nodiscard]] wchar_t NormalizeMnemonicChar(wchar_t ch) noexcept
{
    return static_cast<wchar_t>(std::towupper(static_cast<wint_t>(ch)));
}

[[nodiscard]] bool IsPointerButtonDownMessage(UINT msg) noexcept
{
    return msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN;
}

[[nodiscard]] bool IsPointerDoubleClickMessage(UINT msg) noexcept
{
    return msg == WM_LBUTTONDBLCLK || msg == WM_RBUTTONDBLCLK;
}

[[nodiscard]] const wchar_t* TraceWindowHostMessageName(UINT msg) noexcept
{
    switch (msg)
    {
        case WM_MOUSEMOVE: return L"WM_MOUSEMOVE";
        case WM_LBUTTONDOWN: return L"WM_LBUTTONDOWN";
        case WM_LBUTTONUP: return L"WM_LBUTTONUP";
        case WM_LBUTTONDBLCLK: return L"WM_LBUTTONDBLCLK";
        case WM_RBUTTONDOWN: return L"WM_RBUTTONDOWN";
        case WM_RBUTTONUP: return L"WM_RBUTTONUP";
        case WM_RBUTTONDBLCLK: return L"WM_RBUTTONDBLCLK";
        case WM_MOUSEWHEEL: return L"WM_MOUSEWHEEL";
        case WM_MOUSEHWHEEL: return L"WM_MOUSEHWHEEL";
        case WM_MOUSEACTIVATE: return L"WM_MOUSEACTIVATE";
        case WM_SETCURSOR: return L"WM_SETCURSOR";
        case WM_CAPTURECHANGED: return L"WM_CAPTURECHANGED";
        case WM_CANCELMODE: return L"WM_CANCELMODE";
        case WM_SETFOCUS: return L"WM_SETFOCUS";
        case WM_KILLFOCUS: return L"WM_KILLFOCUS";
        case WM_ACTIVATE: return L"WM_ACTIVATE";
        case WM_ACTIVATEAPP: return L"WM_ACTIVATEAPP";
        default: return L"message";
    }
}

[[nodiscard]] bool ShouldTraceWindowHostMessage(UINT msg) noexcept
{
    switch (msg)
    {
        case WM_MOUSEMOVE:
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
        case WM_RBUTTONDBLCLK:
        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL:
        case WM_MOUSEACTIVATE:
        case WM_SETCURSOR:
        case WM_CAPTURECHANGED:
        case WM_CANCELMODE:
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
        case WM_ACTIVATE:
        case WM_ACTIVATEAPP: return true;
        default: return false;
    }
}

[[nodiscard]] bool ShouldResolveScreenHitWindowForWindowHostTrace(UINT msg) noexcept
{
    switch (msg)
    {
        case WM_MOUSEMOVE:
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
        case WM_RBUTTONDBLCLK:
        case WM_MOUSEACTIVATE: return true;
        default: return false;
    }
}

[[nodiscard]] bool IsClientMouseMessageForWindowHostTrace(UINT msg) noexcept
{
    return msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST && msg != WM_MOUSEWHEEL && msg != WM_MOUSEHWHEEL;
}

[[nodiscard]] std::wstring TraceLimitedText(std::wstring_view value)
{
    constexpr size_t kMaxTraceTextChars = 80u;
    std::wstring text;
    text.reserve((std::min)(value.size(), kMaxTraceTextChars + 3u));
    for (const wchar_t ch : value)
    {
        if (text.size() >= kMaxTraceTextChars)
        {
            text.append(L"...");
            break;
        }
        text.push_back((ch == L'\r' || ch == L'\n' || ch == L'\t') ? L' ' : ch);
    }
    return text;
}

[[nodiscard]] std::wstring TraceRect(const D2D1_RECT_F& rect)
{
    return std::format(L"({:.1f},{:.1f},{:.1f},{:.1f})", rect.left, rect.top, rect.right, rect.bottom);
}

[[nodiscard]] std::wstring TraceWindowClassName(HWND hwnd)
{
    if (! hwnd)
    {
        return L"null";
    }

    wchar_t className[128]{};
    const int length = GetClassNameW(hwnd, className, static_cast<int>(std::size(className)));
    if (length <= 0)
    {
        return L"<unknown>";
    }
    return std::wstring(className, static_cast<size_t>(length));
}

[[nodiscard]] const wchar_t* TraceButtonVariantName(ButtonVariant variant) noexcept
{
    switch (variant)
    {
        case ButtonVariant::Standard: return L"Standard";
        case ButtonVariant::DropDown: return L"DropDown";
        case ButtonVariant::Selector: return L"Selector";
        case ButtonVariant::Split: return L"Split";
        case ButtonVariant::Hyperlink: return L"Hyperlink";
        case ButtonVariant::IconOnly: return L"IconOnly";
        case ButtonVariant::Disclosure: return L"Disclosure";
        case ButtonVariant::Repeat: return L"Repeat";
        default: return L"Unknown";
    }
}

[[nodiscard]] const wchar_t* TraceComboBoxVariantName(ComboBoxVariant variant) noexcept
{
    switch (variant)
    {
        case ComboBoxVariant::Window: return L"Window";
        case ComboBoxVariant::Modern: return L"Modern";
        case ComboBoxVariant::Edit: return L"Edit";
        default: return L"Unknown";
    }
}

[[nodiscard]] std::wstring DescribeWindowHostTraceControl(const Control* control)
{
    if (! control)
    {
        return L"null";
    }

    std::wstring type = L"Control";
    std::wstring detail;
    if (const auto* const comboBox = dynamic_cast<const ComboBox*>(control))
    {
        type   = L"ComboBox";
        detail = std::format(L" variant={} text=\"{}\" display=\"{}\" editable={}",
                             TraceComboBoxVariantName(comboBox->GetVariant()),
                             TraceLimitedText(comboBox->GetText()),
                             TraceLimitedText(comboBox->GetDisplayedText()),
                             comboBox->IsEditable() ? 1 : 0);
    }
    else if (const auto* const textField = dynamic_cast<const TextField*>(control))
    {
        type   = L"TextField";
        detail = std::format(L" text=\"{}\" multiline={}", TraceLimitedText(textField->GetText()), textField->IsMultiline() ? 1 : 0);
    }
    else if (const auto* const checkbox = dynamic_cast<const Checkbox*>(control))
    {
        type   = L"Checkbox";
        detail = std::format(L" text=\"{}\" checked={} indeterminate={}",
                             TraceLimitedText(checkbox->GetDisplayedText()),
                             checkbox->IsChecked() ? 1 : 0,
                             checkbox->IsIndeterminate() ? 1 : 0);
    }
    else if (const auto* const toggle = dynamic_cast<const Toggle*>(control))
    {
        type   = L"Toggle";
        detail = std::format(L" text=\"{}\" checked={}", TraceLimitedText(toggle->GetDisplayedText()), toggle->IsChecked() ? 1 : 0);
    }
    else if (const auto* const radioButton = dynamic_cast<const RadioButton*>(control))
    {
        type   = L"RadioButton";
        detail = std::format(L" text=\"{}\" checked={}", TraceLimitedText(radioButton->GetText()), radioButton->IsChecked() ? 1 : 0);
    }
    else if (const auto* const button = dynamic_cast<const Button*>(control))
    {
        type   = L"Button";
        detail = std::format(L" text=\"{}\" variant={} primary={}",
                             TraceLimitedText(button->GetText()),
                             TraceButtonVariantName(button->GetVariant()),
                             button->IsPrimary() ? 1 : 0);
    }
    else if (const auto* const label = dynamic_cast<const Label*>(control))
    {
        type   = L"Label";
        detail = std::format(L" text=\"{}\"", TraceLimitedText(label->GetText()));
    }
    else if (const auto* const statusStrip = dynamic_cast<const StatusStrip*>(control))
    {
        type   = L"StatusStrip";
        detail = std::format(L" text=\"{}\" sections={}", TraceLimitedText(statusStrip->GetText()), statusStrip->GetSectionCount());
    }
    else if (dynamic_cast<const Grid*>(control))
    {
        type = L"Grid";
    }
    else if (dynamic_cast<const PopupLayer*>(control))
    {
        type = L"PopupLayer";
    }
    else if (dynamic_cast<const ScrollPanel*>(control))
    {
        type = L"ScrollPanel";
    }
    else if (dynamic_cast<const PageHost*>(control))
    {
        type = L"PageHost";
    }
    else if (dynamic_cast<const Panel*>(control))
    {
        type = L"Panel";
    }

    return std::format(L"{}@{:#x} bounds={} hit={} visible={} enabled={} focus={} hover={} acc=\"{}\"{}",
                       type,
                       reinterpret_cast<uintptr_t>(control),
                       TraceRect(control->GetBounds()),
                       TraceRect(control->GetHitBounds()),
                       control->IsVisible() ? 1 : 0,
                       control->IsEnabled() ? 1 : 0,
                       control->HasFocus() ? 1 : 0,
                       control->IsHovered() ? 1 : 0,
                       TraceLimitedText(control->GetAccessibleName()),
                       detail);
}

template <typename... Args> void TraceWindowHostDiagnostics(std::wstring_view eventName, std::wformat_string<Args...> format, Args&&... args) noexcept
{
    if (! IsContextMenuDiagnosticsEnabled())
    {
        return;
    }

    try
    {
        TraceContextMenuDiagnostics(eventName, std::format(format, std::forward<Args>(args)...));
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::format_error&)
    {
        Failure::FailUnexpected();
    }
}

[[nodiscard]] UINT PointerButtonDownMessageFor(UINT msg) noexcept
{
    switch (msg)
    {
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK: return WM_LBUTTONDOWN;
        case WM_RBUTTONDOWN:
        case WM_RBUTTONDBLCLK: return WM_RBUTTONDOWN;
        default: return 0u;
    }
}

// The show delay for a mouse hover time as SPI_GETMOUSEHOVERTIME reports it (0: not read).
[[nodiscard]] uint64_t ClampTooltipShowDelayMs(UINT hoverTimeMs) noexcept
{
    return hoverTimeMs > 0u ? std::clamp<uint64_t>(hoverTimeMs, kTooltipMinShowDelayMs, kTooltipMaxShowDelayMs) : kTooltipFallbackShowDelayMs;
}

[[nodiscard]] bool IsWithinSystemDoubleClickBounds(POINT firstPointPx, POINT secondPointPx) noexcept
{
    const int halfWidthPx  = std::max(1, GetSystemMetrics(SM_CXDOUBLECLK) / 2);
    const int halfHeightPx = std::max(1, GetSystemMetrics(SM_CYDOUBLECLK) / 2);
    return std::abs(secondPointPx.x - firstPointPx.x) <= halfWidthPx && std::abs(secondPointPx.y - firstPointPx.y) <= halfHeightPx;
}

[[nodiscard]] std::map<DWORD, SharedWindowHostGraphicsResources>& GetSharedWindowHostGraphicsResourcesByThread() noexcept
{
    const Failure::Scope failureScope;
    static auto* const resourcesByThread = []() noexcept
    {
        auto* resources = new (std::nothrow) std::map<DWORD, SharedWindowHostGraphicsResources>();
        if (resources == nullptr)
        {
            Failure::FailAllocation(sizeof(std::map<DWORD, SharedWindowHostGraphicsResources>));
        }
        return resources;
    }();
    return *resourcesByThread;
}

[[nodiscard]] bool IsInteractionDiagnosticsEnabled(HWND hwnd) noexcept
{
    return hwnd && GetPropW(hwnd, kDiagnosticsProp) != nullptr;
}

[[nodiscard]] std::mutex& GetSharedWindowHostGraphicsResourcesMutex() noexcept
{
    static std::mutex mutex;
    return mutex;
}

[[nodiscard]] std::mutex& GetAttachedWindowHostsMutex() noexcept
{
    static std::mutex mutex;
    return mutex;
}

struct WindowHostAttachment
{
    ControlHost* host;
    HWND hwnd;
    DWORD ownerThreadId;
    HIMC previousImeContext    = nullptr;
    uint64_t imePolicyRevision = 0u;
    bool imeSuppressed         = false;
};

// Only advanced under GetAttachedWindowHostsMutex; an operation cannot claim a replacement attachment.
[[nodiscard]] uint64_t NextImePolicyRevision() noexcept
{
    static uint64_t revision = 0u;
    if (++revision == 0u)
        ++revision;
    return revision;
}

#if DXUI_ENABLE_DIAGNOSTICS
thread_local bool failNextAccessibilityRegistrationForTest = false;
#endif

[[nodiscard]] std::vector<WindowHostAttachment>& GetAttachedWindowHosts() noexcept
{
    static std::vector<WindowHostAttachment> hosts;
    return hosts;
}

[[nodiscard]] bool IsAttachedWindowHostRegistered(ControlHost* host) noexcept
{
    if (! host)
    {
        return false;
    }

    const std::scoped_lock lock(GetAttachedWindowHostsMutex());
    const auto& hosts = GetAttachedWindowHosts();
    return std::ranges::find(hosts, host, &WindowHostAttachment::host) != hosts.end();
}
} // namespace

namespace
{
// The native host attached to `hwnd` on this thread, or nullptr.
[[nodiscard]] ControlHost* FindThreadWindowHost(HWND hwnd) noexcept
{
    const std::scoped_lock lock(GetAttachedWindowHostsMutex());
    for (const WindowHostAttachment& attachment : GetAttachedWindowHosts())
        if (attachment.hwnd == hwnd && attachment.ownerThreadId == GetCurrentThreadId())
            return attachment.host;
    return nullptr;
}
} // namespace

bool IsThreadWindowHost(HWND hwnd) noexcept
{
    return hwnd && FindThreadWindowHost(hwnd) != nullptr;
}

uint32_t MenuLoopOpeningContact(HWND ownerHwnd, bool* secondButton) noexcept
{
    // W5.8 review 5 M-a: the contact a host of this thread is delivering now, whichever host (an embedded one, a native one on
    // another window than the owner): only when nothing is being delivered, the owner window's host.
    if (const Detail::ContactDelivery* const delivery = Detail::ContactDelivery::Current())
    {
        ControlHost* const host = delivery->Host();
        if (! host || delivery->Id() == 0u || delivery->Ending())
            return 0u;
        const std::optional<bool> pressedSecond = PointerContactAccess::PressedContactSecondButton(*host, delivery->Id());
        if (! pressedSecond)
            return 0u;
        if (secondButton)
            *secondButton = *pressedSecond;
        return delivery->Id();
    }
    ControlHost* const host = ownerHwnd ? FindThreadWindowHost(ownerHwnd) : nullptr;
    const uint32_t id       = host ? PointerContactAccess::DispatchedContactId(*host) : 0u;
    if (id != 0u && secondButton)
        *secondButton = PointerContactAccess::PressedContactSecondButton(*host, id).value_or(false);
    return id;
}

std::optional<bool> TakeMenuLoopOpeningContactLift(HWND ownerHwnd, uint32_t pointerId) noexcept
{
    // The loop runs inside the opening contact's delivery, so its host is the delivering one; the owner window's host only
    // when nothing is being delivered (as MenuLoopOpeningContact found it).
    const Detail::ContactDelivery* const delivery = Detail::ContactDelivery::Current();
    ControlHost* const host = delivery && delivery->Id() == pointerId ? delivery->Host() : delivery ? nullptr : FindThreadWindowHost(ownerHwnd);
    if (! host)
        return std::nullopt;
    const std::optional<bool> secondButton = PointerContactAccess::PressedContactSecondButton(*host, pointerId);
    PointerContactAccess::ContactLiftedElsewhere(*host, pointerId);
    return secondButton;
}

void EndMenuLoopMouseHold(HWND ownerHwnd) noexcept
{
    // As MenuLoopOpeningContact: the delivering host (an embedded one has no button state to clear the flag later), only when
    // nothing is being delivered the owner window's host.
    const Detail::ContactDelivery* const delivery = Detail::ContactDelivery::Current();
    ControlHost* const host                       = delivery ? delivery->Host() : ownerHwnd ? FindThreadWindowHost(ownerHwnd) : nullptr;
    if (host)
        PointerContactAccess::ForgetMouseHeld(*host);
}

std::optional<bool> TakeMenuLoopContactLift(HWND hwnd, uint32_t pointerId) noexcept
{
    ControlHost* const host = FindThreadWindowHost(hwnd);
    if (! host)
        return std::nullopt;
    const std::optional<bool> secondButton = PointerContactAccess::PressedContactSecondButton(*host, pointerId);
    PointerContactAccess::ContactLiftedElsewhere(*host, pointerId);
    return secondButton;
}

namespace
{
[[nodiscard]] uint64_t NextNativeAttachmentRevision() noexcept
{
    thread_local uint64_t revision = 0u;
    if (++revision == 0u)
        ++revision;
    return revision;
}

[[nodiscard]] SharedWindowHostGraphicsResources& GetSharedWindowHostGraphicsResourcesLocked(const DWORD threadId) noexcept
{
    auto& resourcesByThread   = GetSharedWindowHostGraphicsResourcesByThread();
    const auto [it, inserted] = resourcesByThread.try_emplace(threadId);
    if (inserted)
    {
        it->second.ownerThreadId = threadId;
    }
    return it->second;
}

[[nodiscard]] SharedWindowHostGraphicsResources& GetSharedWindowHostGraphicsResources() noexcept
{
    const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
    return GetSharedWindowHostGraphicsResourcesLocked(GetCurrentThreadId());
}

void ResetSharedWindowHostGraphicsResourcesLocked(SharedWindowHostGraphicsResources& resources) noexcept
{
    resources.dwriteFactory.reset();
    resources.d2dDevice.reset();
    resources.d2dFactory.reset();
    resources.dcompDevice.reset();
    resources.topLevelDxgiFactories.clear();
    resources.dxgiFactory.reset();
    resources.d3dContext.reset();
    resources.d3dDevice.reset();
    ++resources.generation;
}

void ResetSharedWindowHostGraphicsResources() noexcept
{
    const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
    auto& resourcesByThread = GetSharedWindowHostGraphicsResourcesByThread();
    if (const auto it = resourcesByThread.find(GetCurrentThreadId()); it != resourcesByThread.end())
    {
        ResetSharedWindowHostGraphicsResourcesLocked(it->second);
    }
}

void ResetAllSharedWindowHostGraphicsResourcesForProcessExit() noexcept
{
    const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
    auto& resourcesByThread = GetSharedWindowHostGraphicsResourcesByThread();
    for (auto& [threadId, resources] : resourcesByThread)
    {
        static_cast<void>(threadId);
        ResetSharedWindowHostGraphicsResourcesLocked(resources);
    }
    resourcesByThread.clear();
}

// W2.4 (developer's decision of 1 December 2026): a kept stack that no native host has used for the idle time is released, as
// ReleaseRetainedNativeDeviceStack releases it. One one-shot deadline on the owning thread's AnimationDispatcher (the thread's
// native wake source: a message-only window and one coalescable one-shot timer), armed when the last native attachment goes
// and the stack stays kept; cancelled when a native attachment registers, at ReleaseRetainedNativeDeviceStack and the
// registry's drop, when the last EmbeddedHost of the thread detaches and at thread exit. Never periodic: with no kept stack,
// and once the deadline has fired or been cancelled, nothing is armed. The callback has no context: it finds the stack by its
// thread, under the registry's lock, and releases only a stack that no native host uses at that moment. A thread that
// dispatches no messages never runs it, and keeps the stack as before. Rendering_Win32Host.md, "Shared device stack".
constexpr uint64_t kSharedDeviceStackIdleReleaseMs        = 30'000u;
thread_local uint64_t t_sharedDeviceStackIdleSubscription = 0u;
#if DXUI_ENABLE_DIAGNOSTICS
thread_local uint64_t t_sharedDeviceStackIdleMsForTest = 0u; // 0: kSharedDeviceStackIdleReleaseMs
thread_local SharedDeviceStackIdleReleaseCounts t_sharedDeviceStackIdleCounts{};
thread_local void (*t_sharedDeviceStackIdleHookForTest)(void*) = nullptr;
thread_local void* t_sharedDeviceStackIdleHookContextForTest   = nullptr;
#endif

void CancelSharedDeviceStackIdleRelease() noexcept
{
    const uint64_t subscription = std::exchange(t_sharedDeviceStackIdleSubscription, 0u);
    if (subscription == 0u)
        return;
    // At thread exit the dispatcher may already be gone: it dropped the subscription without calling it.
    if (auto* const dispatcher = Ui::AnimationDispatcher::TryGetInstance())
        dispatcher->Unsubscribe(subscription);
#if DXUI_ENABLE_DIAGNOSTICS
    ++t_sharedDeviceStackIdleCounts.cancels;
#endif
}

Ui::AnimationDispatcher::Wake SharedDeviceStackIdleDeadline(void*, uint64_t) noexcept
{
    const uint64_t subscription = std::exchange(t_sharedDeviceStackIdleSubscription, 0u);
    if (subscription != 0u)
        if (auto* const dispatcher = Ui::AnimationDispatcher::TryGetInstance())
            dispatcher->Unsubscribe(subscription);
#if DXUI_ENABLE_DIAGNOSTICS
    ++t_sharedDeviceStackIdleCounts.fires;
    if (t_sharedDeviceStackIdleHookForTest)
        t_sharedDeviceStackIdleHookForTest(t_sharedDeviceStackIdleHookContextForTest);
#endif
    // A native attachment registered before this point (on this thread, so in order) holds the stack: it is not released.
    bool released = false;
    {
        const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
        auto& resourcesByThread = GetSharedWindowHostGraphicsResourcesByThread();
        if (const auto it = resourcesByThread.find(GetCurrentThreadId());
            it != resourcesByThread.end() && ! it->second.HasNativeUsers() && it->second.d3dDevice)
        {
            ResetSharedWindowHostGraphicsResourcesLocked(it->second);
            released = true;
        }
    }
#if DXUI_ENABLE_DIAGNOSTICS
    if (released)
        ++t_sharedDeviceStackIdleCounts.releases;
#else
    static_cast<void>(released);
#endif
    return {};
}

// After the last native detach on `threadId`: arms the deadline when the stack stays kept and the calling thread owns it.
void ArmSharedDeviceStackIdleRelease(DWORD threadId) noexcept
{
    if (threadId != GetCurrentThreadId() || t_sharedDeviceStackIdleSubscription != 0u || RetainedSharedDeviceStacks(threadId) == 0u)
        return;
    auto* const dispatcher = Ui::AnimationDispatcher::TryGetInstance();
    if (! dispatcher)
        return;
    uint64_t idleMs = kSharedDeviceStackIdleReleaseMs;
#if DXUI_ENABLE_DIAGNOSTICS
    if (t_sharedDeviceStackIdleMsForTest != 0u)
        idleMs = t_sharedDeviceStackIdleMsForTest;
#endif
    const Ui::AnimationDispatcher::Wake wake{Ui::AnimationDispatcher::WakeKind::Deadline, dispatcher->GetCurrentTickMs() + idleMs};
    // No window or no subscription (out of resources): nothing is armed and the stack stays kept, as before the idle release.
    t_sharedDeviceStackIdleSubscription = dispatcher->SubscribeSchedule(&SharedDeviceStackIdleDeadline, nullptr, wake);
#if DXUI_ENABLE_DIAGNOSTICS
    if (t_sharedDeviceStackIdleSubscription != 0u)
        ++t_sharedDeviceStackIdleCounts.arms;
#endif
}

// W2.4: a thread that may keep a shared stack past its last native host releases it when the thread exits (not during process
// shutdown, when graphics objects are left to ExitProcess as everywhere else).
struct SharedDeviceStackThreadExit final
{
    SharedDeviceStackThreadExit() noexcept                                     = default;
    SharedDeviceStackThreadExit(const SharedDeviceStackThreadExit&)            = delete;
    SharedDeviceStackThreadExit& operator=(const SharedDeviceStackThreadExit&) = delete;
    SharedDeviceStackThreadExit(SharedDeviceStackThreadExit&&)                 = delete;
    SharedDeviceStackThreadExit& operator=(SharedDeviceStackThreadExit&&)      = delete;
    ~SharedDeviceStackThreadExit()
    {
        if (wil::ProcessShutdownInProgress())
            return;
        // A thread ending after the application's failure host closed (the main thread returning from main) leaves its
        // objects to ExitProcess, as every other teardown then does.
        const Failure::Scope failureScope(std::nothrow);
        if (! failureScope.IsActive())
            return;
        CancelSharedDeviceStackIdleRelease();
        const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
        auto& resourcesByThread = GetSharedWindowHostGraphicsResourcesByThread();
        if (const auto it = resourcesByThread.find(GetCurrentThreadId()); it != resourcesByThread.end() && ! it->second.HasNativeUsers())
            resourcesByThread.erase(it);
    }
};

void NoteSharedDeviceStackThread() noexcept
{
    static thread_local SharedDeviceStackThreadExit threadExit;
    static_cast<void>(threadExit);
}
[[nodiscard]] bool RegisterSharedWindowHostAttachment(ControlHost* host, HWND hwnd, DWORD ownerThreadId, bool forceWarp) noexcept
{
    const std::scoped_lock lock(GetAttachedWindowHostsMutex(), GetSharedWindowHostGraphicsResourcesMutex());
    auto& hosts = GetAttachedWindowHosts();
    if (std::ranges::find(hosts, hwnd, &WindowHostAttachment::hwnd) != hosts.end())
    {
        SetLastError(ERROR_ALREADY_EXISTS);
        return false;
    }
    if (hosts.size() == 128u)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return false;
    }
    auto& resourcesByThread = GetSharedWindowHostGraphicsResourcesByThread();
    const auto existing     = resourcesByThread.find(ownerThreadId);
    if (existing != resourcesByThread.end() && ! existing->second.HasNativeUsers())
    {
        // A stack retained past the last native host (W2.4) serves this host only if it is still usable and was made under
        // this host's device policy; otherwise this host starts from none, as on a thread that never kept one.
        SharedWindowHostGraphicsResources& retained = existing->second;
        const bool lost                             = retained.lostForTest || (retained.d3dDevice && retained.d3dDevice->GetDeviceRemovedReason() != S_OK);
        if (lost || retained.forceWarp != forceWarp)
            ResetSharedWindowHostGraphicsResourcesLocked(retained);
        retained.forceWarp   = forceWarp;
        retained.lostForTest = false;
    }
    if (forceWarp && existing != resourcesByThread.end() && ! existing->second.forceWarp && (existing->second.HasNativeUsers() || existing->second.d3dDevice))
    {
        SetLastError(ERROR_INVALID_STATE);
        return false;
    }
    try
    {
        hosts.push_back({host, hwnd, ownerThreadId});
        try
        {
            const auto [it, inserted] = resourcesByThread.try_emplace(ownerThreadId);
            if (inserted)
                it->second.ownerThreadId = ownerThreadId;
            it->second.forceWarp = it->second.forceWarp || forceWarp;
            ++it->second.attachedHostCount;
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
        return true;
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
}

void ReleaseSharedWindowHostAttachment(ControlHost* host, DWORD ownerThreadId, bool holdForFrame, bool processExit) noexcept
{
    if (host)
    {
        const std::scoped_lock hostLock(GetAttachedWindowHostsMutex());
        auto& hosts = GetAttachedWindowHosts();
        if (const auto it = std::ranges::find(hosts, host, &WindowHostAttachment::host); it != hosts.end())
        {
            hosts.erase(it);
        }
    }

    const DWORD currentThreadId = GetCurrentThreadId();
    if (ownerThreadId == 0u)
    {
        ownerThreadId = currentThreadId;
    }
    else if (ownerThreadId != currentThreadId)
    {
        Debug::Warning(L"DxUi::ControlHost: cross-thread detach releasing thread-local graphics bucket owner={} current={}", ownerThreadId, currentThreadId);
    }

    {
        const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
        auto& resourcesByThread = GetSharedWindowHostGraphicsResourcesByThread();
        const auto it           = resourcesByThread.find(ownerThreadId);
        if (it == resourcesByThread.end())
        {
            Debug::Warning(L"DxUi::ControlHost: missing shared graphics bucket during detach owner={} current={}", ownerThreadId, currentThreadId);
            return;
        }

        auto& resources = it->second;
        auto& count     = host ? resources.attachedHostCount : resources.retiringFrameCount;
        if (count == 0u)
            return;
        --count;
        if (holdForFrame)
            ++resources.retiringFrameCount;
        if (resources.HasNativeUsers())
            return;
        // W2.4: while an EmbeddedHost is attached on the thread, the stack is kept for the next native popup.
        if (resources.embeddedHostCount != 0u)
            NoteSharedDeviceStackThread();
        else
            resourcesByThread.erase(it);
    }
    if (! processExit)
        ArmSharedDeviceStackIdleRelease(ownerThreadId);
    // DestroyWindow can reenter dispatch, so retire the dispatcher's idle window outside both registry locks.
    if (auto* const dispatcher = Ui::AnimationDispatcher::TryGetInstance())
        dispatcher->RetireIdleWindow();
}

[[nodiscard]] bool EnsureSharedWindowHostGraphicsResources() noexcept
{
    const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
    SharedWindowHostGraphicsResources& resources = GetSharedWindowHostGraphicsResourcesLocked(GetCurrentThreadId());

    if (resources.d3dDevice && resources.d3dContext && resources.dxgiFactory && resources.d2dFactory && resources.d2dDevice && resources.dwriteFactory)
    {
        return true;
    }

    if (resources.d3dDevice || resources.d3dContext || resources.dxgiFactory || resources.d2dFactory || resources.d2dDevice || resources.dwriteFactory)
    {
        ResetSharedWindowHostGraphicsResourcesLocked(resources);
    }

    UINT creationFlags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
#if defined(_DEBUG)
    creationFlags |= D3D11_CREATE_DEVICE_DEBUG;
#endif
    D3D_FEATURE_LEVEL levels[]        = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1};
    D3D_DRIVER_TYPE createdDriverType = D3D_DRIVER_TYPE_UNKNOWN;
    const HRESULT hr                  = CreateD3D11DeviceWithWarpFallback(creationFlags,
                                                                          levels,
                                                                          resources.forceWarp,
                                                                          resources.d3dDevice.addressof(),
                                                                          &resources.featureLevel,
                                                                          resources.d3dContext.addressof(),
                                                                          &createdDriverType);
    if (FAILED(hr) || ! resources.d3dDevice || ! resources.d3dContext)
    {
        Debug::Error(L"DxUi::ControlHost: shared D3D11CreateDevice failed: 0x{:08X}", hr);
        ResetSharedWindowHostGraphicsResourcesLocked(resources);
        return false;
    }
    if (createdDriverType == D3D_DRIVER_TYPE_WARP)
    {
        Debug::Warning(L"DxUi::ControlHost: shared D3D11CreateDevice fell back to WARP.");
    }

    wil::com_ptr_nothrow<IDXGIDevice> dxgiDevice;
    wil::com_ptr_nothrow<IDXGIAdapter> adapter;
    const HRESULT hrDxgi        = resources.d3dDevice->QueryInterface(IID_PPV_ARGS(dxgiDevice.addressof()));
    const HRESULT hrAdapter     = SUCCEEDED(hrDxgi) && dxgiDevice ? dxgiDevice->GetAdapter(adapter.addressof()) : E_FAIL;
    const HRESULT hrDxgiFactory = SUCCEEDED(hrAdapter) && adapter ? adapter->GetParent(IID_PPV_ARGS(resources.dxgiFactory.addressof())) : E_FAIL;
    if (FAILED(hrDxgi) || ! dxgiDevice || FAILED(hrAdapter) || ! adapter || FAILED(hrDxgiFactory) || ! resources.dxgiFactory)
    {
        Debug::Error(L"DxUi::ControlHost: shared DXGI factory chain failed ({:08X}, {:08X}, {:08X})", hrDxgi, hrAdapter, hrDxgiFactory);
        ResetSharedWindowHostGraphicsResourcesLocked(resources);
        return false;
    }

    D2D1_FACTORY_OPTIONS options{};
#if defined(_DEBUG)
    // The D2D debug layer calls DebugBreak from process teardown when graphics
    // plugins are intentionally retained until ExitProcess to avoid driver
    // unload hangs. Keep D2D diagnostics opt-in; D3D debug remains enabled.
    options.debugLevel = D2D1_DEBUG_LEVEL_NONE;
#endif
    const HRESULT hrD2dFactory = Detail::CreateHostD2DFactory(options, resources.d2dFactory.addressof());
    if (FAILED(hrD2dFactory) || ! resources.d2dFactory)
    {
        Debug::Error(L"DxUi::ControlHost: shared D2D1CreateFactory failed: 0x{:08X}", hrD2dFactory);
        ResetSharedWindowHostGraphicsResourcesLocked(resources);
        return false;
    }

    const HRESULT hrDevice = resources.d2dFactory->CreateDevice(dxgiDevice.get(), resources.d2dDevice.addressof());
    if (FAILED(hrDevice) || ! resources.d2dDevice)
    {
        Debug::Error(L"DxUi::ControlHost: shared ID2D1Factory1::CreateDevice failed: 0x{:08X}", hrDevice);
        ResetSharedWindowHostGraphicsResourcesLocked(resources);
        return false;
    }
    ++Detail::Work().frame.d2dDevices;
    // W9.2: Direct2D purges its image caches and cached texture allocations once they pass this, instead of its default.
    resources.d2dDevice->SetMaximumTextureMemory(kNativeDirect2DTextureMemoryBytes);

    const HRESULT hrWrite = Detail::CreateHostWriteFactory(resources.dwriteFactory.addressof());
    if (FAILED(hrWrite) || ! resources.dwriteFactory)
    {
        Debug::Error(L"DxUi::ControlHost: shared DWriteCreateFactory failed: 0x{:08X}", hrWrite);
        ResetSharedWindowHostGraphicsResourcesLocked(resources);
        return false;
    }

    return true;
}

[[nodiscard]] bool EnsureSharedWindowHostCompositionDevice() noexcept
{
    const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
    SharedWindowHostGraphicsResources& resources = GetSharedWindowHostGraphicsResourcesLocked(GetCurrentThreadId());
    if (resources.dcompDevice)
    {
        return true;
    }
    if (! resources.d3dDevice)
    {
        return false;
    }

    wil::com_ptr_nothrow<IDXGIDevice> dxgiDevice;
    const HRESULT hrDxgiDevice = resources.d3dDevice->QueryInterface(IID_PPV_ARGS(dxgiDevice.addressof()));
    if (FAILED(hrDxgiDevice) || ! dxgiDevice)
    {
        Debug::Error(L"DxUi::ControlHost: shared QueryInterface(IDXGIDevice) for DirectComposition failed: 0x{:08X}", hrDxgiDevice);
        return false;
    }

    const HRESULT hrDComp =
        DCompositionCreateDevice2(dxgiDevice.get(), __uuidof(IDCompositionDesktopDevice), reinterpret_cast<void**>(resources.dcompDevice.addressof()));
    if (FAILED(hrDComp) || ! resources.dcompDevice)
    {
        Debug::Error(L"DxUi::ControlHost: DCompositionCreateDevice2 failed: 0x{:08X}", hrDComp);
        resources.dcompDevice.reset();
        return false;
    }
    ++Detail::Work().frame.compositionDevices;

    return true;
}

[[nodiscard]] bool IsHostWindowEffectivelyVisible(HWND hwnd) noexcept
{
    if (! hwnd || IsWindow(hwnd) == FALSE || IsWindowVisible(hwnd) == FALSE)
    {
        return false;
    }

    const HWND root = GetAncestor(hwnd, GA_ROOT);
    return ! root || IsIconic(root) == FALSE;
}

[[nodiscard]] bool IsSwapChainActiveHostWindow(HWND hwnd, UINT widthPx, UINT heightPx) noexcept
{
    return widthPx != 0u && heightPx != 0u && IsHostWindowEffectivelyVisible(hwnd);
}

[[nodiscard]] uint64_t PackTextFormatKey(FontRole role,
                                         DWRITE_TEXT_ALIGNMENT alignment,
                                         DWRITE_PARAGRAPH_ALIGNMENT paragraphAlignment,
                                         bool wrap,
                                         DWRITE_READING_DIRECTION readingDirection) noexcept
{
    return (static_cast<uint64_t>(static_cast<uint8_t>(role)) << 32u) | (static_cast<uint64_t>(alignment) << 24u) |
           (static_cast<uint64_t>(paragraphAlignment) << 16u) | (static_cast<uint64_t>(wrap ? 1u : 0u) << 8u) | static_cast<uint64_t>(readingDirection);
}

[[nodiscard]] bool HasFontFamily(IDWriteFactory* factory, PCWSTR familyName) noexcept
{
    return Typography::IsFontFamilyAvailable(factory, familyName);
}

// Whether the key produces a printable character in the thread's keyboard layout (dead keys carry the top bit). Enter,
// Backspace, Escape and Tab map to control characters and stay keys of their own.
[[nodiscard]] bool KeyProducesPrintableCharacter(UINT virtualKey) noexcept
{
    const UINT mapped = MapVirtualKeyW(virtualKey, MAPVK_VK_TO_CHAR) & 0x7FFF'FFFFu;
    return mapped >= 0x20u && mapped != 0x7Fu;
}

// The process-exit detach request carries a value only this process knows: another process that sends the well-known
// registered message can neither detach (and blank) a host nor dismiss its menus.
[[nodiscard]] WPARAM ProcessExitDetachNonce() noexcept
{
    static const WPARAM nonce = []() noexcept -> WPARAM
    {
        uint64_t value = 0u;
        try
        {
            // MSVC draws random_device from the operating system's cryptographic generator.
            std::random_device device;
            value = (static_cast<uint64_t>(device()) << 32u) | device();
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
        catch (const std::exception&)
        {
            Failure::FailUnexpected();
        }
        if (value == 0u)
        {
            LARGE_INTEGER counter{};
            static_cast<void>(QueryPerformanceCounter(&counter));
            value = static_cast<uint64_t>(counter.QuadPart) ^ (static_cast<uint64_t>(GetCurrentProcessId()) << 32u);
        }
        return static_cast<WPARAM>(value | 1u);
    }();
    return nonce;
}

[[nodiscard]] bool NativeImeCompositionOwnsKey(UINT virtualKey, UINT modifiers) noexcept
{
    if (ModifiersContainCtrl(modifiers) || ModifiersContainShift(modifiers) || ModifiersContainAlt(modifiers))
    {
        return false;
    }

    switch (virtualKey)
    {
        case VK_RETURN:
        case VK_SPACE:
        case VK_ESCAPE:
        case VK_TAB:
        case VK_UP:
        case VK_DOWN:
        case VK_LEFT:
        case VK_RIGHT:
        case VK_HOME:
        case VK_END:
        case VK_PRIOR:
        case VK_NEXT:
        case VK_BACK:
        case VK_DELETE: return true;
        default: return false;
    }
}

[[nodiscard]] bool IsWindowOrDescendant(HWND root, HWND candidate) noexcept
{
    return root && candidate && (root == candidate || IsChild(root, candidate) != FALSE);
}

#if DXUI_ENABLE_DIAGNOSTICS
[[nodiscard]] std::mutex& GetClipboardFallbackMutex() noexcept
{
    static std::mutex mutex;
    return mutex;
}

[[nodiscard]] std::optional<std::wstring>& GetClipboardFallbackTextStorage() noexcept
{
    static std::optional<std::wstring> text;
    return text;
}
#endif

[[nodiscard]] bool SetClipboardUnicodeText(HWND ownerWindow, std::wstring_view text) noexcept
{
    if (! ownerWindow)
        return false;
    const HRESULT hr = ActiveTextClipboard().Write(ownerWindow, text);
#if DXUI_ENABLE_DIAGNOSTICS
    if (hr == S_OK)
        static_cast<void>(DebugSetClipboardFallbackText(text));
#endif
    return hr == S_OK;
}

[[nodiscard]] std::optional<std::wstring> TryReadClipboardUnicodeText(HWND ownerWindow) noexcept
{
    if (! ownerWindow)
        return std::nullopt;
    std::wstring text;
    if (ActiveTextClipboard().Read(ownerWindow, text) != S_OK)
        return std::nullopt;
    return text;
}

void CollectFocusableControls(Control* control, std::vector<Control*>& out)
{
    if (! control || ! control->IsVisible() || ! control->IsEnabled())
    {
        return;
    }

    if (control->IsFocusable())
    {
        out.push_back(control);
    }

    for (size_t index = 0u; index < control->GetLogicalChildCount(); ++index)
    {
        CollectFocusableControls(control->GetLogicalChild(index), out);
    }
}

struct FocusAdvanceResult
{
    Control* control    = nullptr;
    bool wrapped        = false;
    size_t currentIndex = std::numeric_limits<size_t>::max();
    size_t nextIndex    = std::numeric_limits<size_t>::max();
};

[[nodiscard]] FocusAdvanceResult FindAdjacentFocusable(Control* root, Control* current, bool reverse)
{
    std::vector<Control*> focusableControls;
    CollectFocusableControls(root, focusableControls);
    if (focusableControls.empty())
    {
        return {};
    }

    if (! current)
    {
        return FocusAdvanceResult{.control   = reverse ? focusableControls.back() : focusableControls.front(),
                                  .nextIndex = reverse ? focusableControls.size() - 1u : 0u};
    }

    const auto it = std::ranges::find(focusableControls, current);
    if (it == focusableControls.end())
    {
        return FocusAdvanceResult{.control   = reverse ? focusableControls.back() : focusableControls.front(),
                                  .nextIndex = reverse ? focusableControls.size() - 1u : 0u};
    }

    const size_t currentIndex = static_cast<size_t>(std::distance(focusableControls.begin(), it));
    if (reverse)
    {
        const bool wrapped = it == focusableControls.begin();
        return FocusAdvanceResult{.control      = wrapped ? focusableControls.back() : *(it - 1),
                                  .wrapped      = wrapped,
                                  .currentIndex = currentIndex,
                                  .nextIndex    = wrapped ? focusableControls.size() - 1u : currentIndex - 1u};
    }

    const auto nextIt  = it + 1;
    const bool wrapped = nextIt == focusableControls.end();
    return FocusAdvanceResult{.control      = wrapped ? focusableControls.front() : *nextIt,
                              .wrapped      = wrapped,
                              .currentIndex = currentIndex,
                              .nextIndex    = wrapped ? 0u : currentIndex + 1u};
}

[[nodiscard]] Control* FindMnemonicControl(Control* control, wchar_t mnemonic) noexcept
{
    if (! control || ! control->IsVisible() || ! control->IsEnabled())
    {
        return nullptr;
    }

    if (NormalizeMnemonicChar(control->GetMnemonic()) == mnemonic)
    {
        return control;
    }

    for (size_t childIndex = 0u; childIndex < control->GetLogicalChildCount(); ++childIndex)
    {
        if (Control* child = control->GetLogicalChild(childIndex))
        {
            if (Control* match = FindMnemonicControl(child, mnemonic))
            {
                return match;
            }
        }
    }

    return nullptr;
}

[[nodiscard]] Control* RevalidateDispatchedControl(const std::weak_ptr<int>& lifetime, const Control* root, Control* control) noexcept
{
    if (! control || lifetime.expired() || ! IsControlInTree(root, control))
    {
        return nullptr;
    }

    return control;
}

// Whether a control the host has focused is still alive and, when the host has a tree, still in it: a rootless host
// may focus a control it does not own (SetFocusControl allows it).
[[nodiscard]] bool IsFocusedControlStillHeld(const std::weak_ptr<int>& lifetime, const Control* root, Control* control) noexcept
{
    return root ? RevalidateDispatchedControl(lifetime, root, control) != nullptr : control && ! lifetime.expired();
}

struct ControlInteractionState
{
    bool inTree                 = false;
    bool effectivelyInteractive = false;
};

[[nodiscard]] ControlInteractionState ResolveControlInteractionState(const Control* root,
                                                                     const Control* target,
                                                                     bool ancestorsVisible = true,
                                                                     bool ancestorsEnabled = true
#if DXUI_ENABLE_DIAGNOSTICS
                                                                     ,
                                                                     uint64_t* nodeVisits = nullptr
#endif
                                                                     ,
                                                                     std::span<uint16_t> reverseChildIndices = {},
                                                                     size_t* pathDepth                       = nullptr,
                                                                     bool* pathFits                          = nullptr) noexcept
{
#if DXUI_ENABLE_DIAGNOSTICS
    if (nodeVisits)
        ++*nodeVisits;
#endif
    if (! root || ! target)
    {
        return {};
    }

    const bool visible = ancestorsVisible && root->IsVisible();
    const bool enabled = ancestorsEnabled && root->IsEnabled();
    if (root == target)
    {
        return ControlInteractionState{.inTree = true, .effectivelyInteractive = visible && enabled};
    }

    for (size_t childIndex = 0u; childIndex < root->GetLogicalChildCount(); ++childIndex)
    {
        if (const Control* const child = root->GetLogicalChild(childIndex))
        {
            const size_t previousPathDepth           = pathDepth ? *pathDepth : 0u;
            const bool previousPathFits              = pathFits ? *pathFits : true;
            const ControlInteractionState childState = ResolveControlInteractionState(child,
                                                                                      target,
                                                                                      visible,
                                                                                      enabled
#if DXUI_ENABLE_DIAGNOSTICS
                                                                                      ,
                                                                                      nodeVisits
#endif
                                                                                      ,
                                                                                      reverseChildIndices,
                                                                                      pathDepth,
                                                                                      pathFits);
            if (childState.inTree)
            {
                if (pathDepth && pathFits)
                {
                    if (! *pathFits || childIndex > static_cast<size_t>(std::numeric_limits<uint16_t>::max()) || *pathDepth >= reverseChildIndices.size())
                    {
                        *pathFits = false;
                    }
                    else
                    {
                        reverseChildIndices[*pathDepth] = static_cast<uint16_t>(childIndex);
                        ++*pathDepth;
                    }
                }
                return childState;
            }
            if (pathDepth)
                *pathDepth = previousPathDepth;
            if (pathFits)
                *pathFits = previousPathFits;
        }
    }

    return {};
}

enum class MessagePruneObserverIndex : size_t
{
    Capture = 0u,
    Hover,
    Focus,
    NativeTextInput,
    PointerDoubleClick,
};

[[nodiscard]] Control* RevalidateInteractiveDispatchedControl(const std::weak_ptr<int>& lifetime, const Control* root, Control* control) noexcept
{
    if (! control || lifetime.expired())
    {
        return nullptr;
    }

    const ControlInteractionState state = ResolveControlInteractionState(root, control);
    return state.effectivelyInteractive ? control : nullptr;
}

[[nodiscard]] const Button* ResolveTreeButton(const std::unique_ptr<Control>& root, const Button* button) noexcept
{
    if (! button)
    {
        return nullptr;
    }

    return root && IsControlInTree(root.get(), button) ? button : nullptr;
}

[[nodiscard]] Button* ResolveTreeButton(const std::unique_ptr<Control>& root, Button*& button) noexcept
{
    if (! button)
    {
        return nullptr;
    }

    if (! root || ! IsControlInTree(root.get(), button))
    {
        button = nullptr;
        return nullptr;
    }

    return button;
}

} // namespace

namespace
{
[[nodiscard]] bool IsControlInTreeWalk(const Control* root, const Control* target) noexcept
{
    if (! root || ! target)
    {
        return false;
    }
    if (root == target)
    {
        return true;
    }
    for (size_t childIndex = 0u; childIndex < root->GetLogicalChildCount(); ++childIndex)
    {
        if (IsControlInTreeWalk(root->GetLogicalChild(childIndex), target))
        {
            return true;
        }
    }
    return false;
}
} // namespace

// The one membership walk, through logical children (a Panel's children and a PageHost's current page). It compares
// addresses only, so a removed or destroyed `target` is never dereferenced.
bool IsControlInTree(const Control* root, const Control* target) noexcept
{
    if (g_hostPreparationDepth != 0u)
        ++Detail::Work().frame.preparationMembershipSearches;
    return IsControlInTreeWalk(root, target);
}

bool IsControlEffectivelyInteractive(const Control* root, const Control* target) noexcept
{
    return ResolveControlInteractionState(root, target).effectivelyInteractive;
}

bool PressStillOwnsPointer(const ControlHost& host, bool rightButton) noexcept
{
    // A contact that lifted in a nested loop its handler ran owns nothing, in either host (W5.8).
    const std::optional<bool> contactPressed = PointerContactAccess::DispatchedContactPressed(host);
    if (contactPressed && ! *contactPressed)
        return false;
    const HWND hwnd = host.GetHwnd();
    if (! hwnd || host.IsEmbedded())
    {
        return true;
    }
    if (const HWND capture = GetCapture(); capture && capture != hwnd)
    {
        return false;
    }
    // A touch or pen contact the host handles as WM_POINTER (W5.8) sets no mouse button state: its press still owns the pointer
    // while the contact is tracked and pressed (checked above).
    if (contactPressed)
    {
        return true;
    }
    // The thread's button state advances as its loops read pointer messages. Either button covers swapped buttons.
    return ! rightButton || GetKeyState(VK_RBUTTON) < 0 || GetKeyState(VK_LBUTTON) < 0;
}

void ShutdownAllWindowHostsForProcessExit() noexcept
{
    // Popup hosts are owned by their menu controllers. Close those controllers before taking a host snapshot.
    DismissAsyncMenusForProcessExit();
    struct ShutdownTarget final
    {
        ControlHost* host   = nullptr;
        HWND hwnd           = nullptr;
        DWORD ownerThreadId = 0u;
    };

    std::array<ShutdownTarget, 128u> attachedHosts{};
    size_t attachedHostCount = 0u;
    {
        const std::scoped_lock lock(GetAttachedWindowHostsMutex());
        for (const auto& attachment : GetAttachedWindowHosts())
        {
            if (attachment.host)
            {
                attachedHosts[attachedHostCount++] = ShutdownTarget{attachment.host, attachment.hwnd, attachment.ownerThreadId};
            }
        }
    }

    const DWORD currentThreadId                   = GetCurrentThreadId();
    const WndMsg::RegisteredMessage detachMessage = WndMsg::WindowHostProcessExitDetach();
    for (const ShutdownTarget& target : std::span(attachedHosts).first(attachedHostCount))
    {
        if (! target.host)
        {
            continue;
        }
        if (target.ownerThreadId == 0u || target.ownerThreadId == currentThreadId)
        {
            if (IsAttachedWindowHostRegistered(target.host))
            {
                target.host->DetachForProcessExit();
            }
            continue;
        }
        // Without its registered message the detach cannot be marshaled: the host stays registered, as when the send fails.
        if (! detachMessage || ! target.hwnd || IsWindow(target.hwnd) == FALSE || GetWindowThreadProcessId(target.hwnd, nullptr) != target.ownerThreadId)
        {
            Debug::Error(L"DxUi::ControlHost: cannot marshal process-exit detach for foreign owner thread {}.", target.ownerThreadId);
            continue;
        }

        DWORD_PTR detachResult = 0u;
        if (SendMessageTimeoutW(target.hwnd, detachMessage.value, ProcessExitDetachNonce(), 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 5000u, &detachResult) == 0)
        {
            Debug::ErrorWithLastError(L"DxUi::ControlHost: owner-thread process-exit detach timed out for thread {}.", target.ownerThreadId);
        }
    }

    size_t remainingHostCount = 0u;
    {
        const std::scoped_lock lock(GetAttachedWindowHostsMutex());
        remainingHostCount = GetAttachedWindowHosts().size();
    }
    if (remainingHostCount != 0u)
    {
        Debug::Error(L"DxUi::ControlHost: process-exit host registry is not empty after owner-thread teardown ({} host(s)).", remainingHostCount);
        ShutdownNativeTextInputForCurrentThread();
        return;
    }

    ResetAllSharedWindowHostGraphicsResourcesForProcessExit();
    ShutdownNativeTextInputForCurrentThread();
}

#if DXUI_ENABLE_DIAGNOSTICS
void DebugFailNextWindowHostAccessibilityRegistrationForTest() noexcept
{
    failNextAccessibilityRegistrationForTest = true;
}

size_t DebugGetAttachedWindowHostCount() noexcept
{
    const std::scoped_lock lock(GetAttachedWindowHostsMutex());
    return GetAttachedWindowHosts().size();
}

uint32_t DebugGetSharedWindowHostAttachmentCountForThread(DWORD threadId) noexcept
{
    const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
    const auto& resourcesByThread = GetSharedWindowHostGraphicsResourcesByThread();
    if (const auto it = resourcesByThread.find(threadId); it != resourcesByThread.end())
    {
        return it->second.attachedHostCount;
    }

    return 0u;
}
#endif

void SetNativeWindowImeSuppressed(ControlHost* host, bool suppressed) noexcept
{
    HWND hwnd          = nullptr;
    HIMC previous      = nullptr;
    bool wasSuppressed = false;
    uint64_t revision  = 0u;
    {
        const std::scoped_lock lock(GetAttachedWindowHostsMutex());
        auto& hosts   = GetAttachedWindowHosts();
        const auto it = std::ranges::find(hosts, host, &WindowHostAttachment::host);
        if (it == hosts.end() || it->ownerThreadId != GetCurrentThreadId())
            return;
        hwnd          = it->hwnd;
        previous      = it->previousImeContext;
        wasSuppressed = it->imeSuppressed;
        if (! suppressed && ! wasSuppressed)
            return;
        revision = it->imePolicyRevision = NextImePolicyRevision();
    }
    // IMM may call application window procedures. Never hold the attachment lock across a native call.
    const HIMC current = Failure::InvokeNative(&ImmGetContext, hwnd);
    if (current)
        static_cast<void>(Failure::InvokeNative(&ImmReleaseContext, hwnd, current));
    {
        const std::scoped_lock lock(GetAttachedWindowHostsMutex());
        auto& hosts   = GetAttachedWindowHosts();
        const auto it = std::ranges::find(hosts, host, &WindowHostAttachment::host);
        if (it == hosts.end() || it->hwnd != hwnd || it->imePolicyRevision != revision)
            return;
        // Commit before a potentially reentrant association change. A successor owns its own revision.
        it->imeSuppressed      = suppressed;
        it->previousImeContext = suppressed ? (current ? current : previous) : nullptr;
    }
    if (suppressed)
    {
        if (current)
            static_cast<void>(Failure::InvokeNative(&ImmAssociateContext, hwnd, static_cast<HIMC>(nullptr)));
    }
    else if (! current && wasSuppressed && previous)
    {
        // A host-installed replacement wins. Restore the exact borrowed context, never a thread default.
        static_cast<void>(Failure::InvokeNative(&ImmAssociateContext, hwnd, previous));
    }
}

struct ControlHost::FileDropState
{
    bool live = true;
    bool busy = false;
};

ControlHost::ControlHost() = default;
ControlHost::~ControlHost()
{
    NativeHostCall::Abandon(*this);
    Detail::ContactDelivery::Abandon(*this);
    if (_fileDropState)
        _fileDropState->live = false;
    Detach();
    // In a render catch-up, Detach leaves device and tree retirement to the frame. The abandoned frame cannot run it.
    if (_frameInFlight)
        EndFrameInFlight();
    Detail::ReleaseHostChanges(*this);
}

bool ControlHost::Attach(HWND hwnd) noexcept
{
    return Attach(hwnd, AttachOptions{});
}

bool ControlHost::Attach(HWND hwnd, const AttachOptions& options) noexcept
{
    if (_detachInProgress.load(std::memory_order_acquire))
    {
        SetLastError(ERROR_BUSY);
        return false;
    }
    if (_embedded)
        return false;
    if (! hwnd)
    {
        return false;
    }

    DWORD processId            = 0u;
    const DWORD windowThreadId = GetWindowThreadProcessId(hwnd, &processId);
    if (windowThreadId == 0u || processId != GetCurrentProcessId() || windowThreadId != GetCurrentThreadId())
    {
        SetLastError(windowThreadId == 0u ? ERROR_INVALID_WINDOW_HANDLE : ERROR_ACCESS_DENIED);
        return false;
    }
    if (_hwnd)
    {
        if (_hwnd == hwnd && _presentationMode == options.presentationMode && _batchInitialRootChildren == options.batchInitialRootChildren)
        {
            if (! options.forceWarp)
                return true;
            const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
            const auto& resources = GetSharedWindowHostGraphicsResourcesByThread();
            const auto current    = resources.find(windowThreadId);
            if (current != resources.end() && current->second.forceWarp)
                return true;
            SetLastError(ERROR_INVALID_STATE);
            return false;
        }
        SetLastError(ERROR_ALREADY_EXISTS);
        return false;
    }
    // The property also detects ownership by another independently linked DxUi module.
    // All attachment changes occur on this HWND's owner thread.
    if (GetPropW(hwnd, kNativeAccessibilityTargetProperty))
    {
        SetLastError(ERROR_ALREADY_EXISTS);
        return false;
    }
    if (! RegisterSharedWindowHostAttachment(this, hwnd, windowThreadId, options.forceWarp))
    {
        Debug::Error(L"DxUi::ControlHost: attachment ownership/registry reservation failed ({})", GetLastError());
        return false;
    }
    // W2.4: this attachment uses the kept stack, if any: its idle deadline is cancelled (this is the stack's own thread).
    CancelSharedDeviceStackIdleRelease();
    Ui::AnimationDispatcher::GetInstance().RetainIdleWindow();
    _attachmentOwnerThreadId  = windowThreadId;
    _nativeAttachmentRevision = NextNativeAttachmentRevision();

    _hwnd                     = hwnd;
    _presentationMode         = options.presentationMode;
    _batchInitialRootChildren = options.batchInitialRootChildren;
    if (! InitPostedPayloadWindow(_hwnd))
    {
        Debug::Error(L"DxUi::ControlHost: bounded posted-payload window registry is exhausted ({})", GetLastError());
        Detach();
        return false;
    }
#if DXUI_ENABLE_DIAGNOSTICS
    if (std::exchange(failNextAccessibilityRegistrationForTest, false))
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    else
#endif
        RegisterWindowHostAccessibilityTarget(_hwnd, this);
    const DWORD accessibilityRegistrationError = GetLastError();
    if (! GetPropW(_hwnd, kNativeAccessibilityTargetProperty))
    {
        Debug::Error(L"DxUi::ControlHost: accessibility registration failed ({})", accessibilityRegistrationError);
        Detach();
        SetLastError(accessibilityRegistrationError ? accessibilityRegistrationError : ERROR_NOT_ENOUGH_MEMORY);
        return false;
    }
    _dpi = GetDpiForWindow(hwnd);
    RECT client{};
    GetClientRect(hwnd, &client);
    _widthPx  = static_cast<UINT>(std::max(0L, client.right - client.left));
    _heightPx = static_cast<UINT>(std::max(0L, client.bottom - client.top));
    // Requests made before the host had a window (SetRoot, then a transition, then Attach) reach the dispatcher now.
    ++_paintAttachmentEpoch;
    OnFrameScheduleChanged();
    return true;
}

void ControlHost::Detach() noexcept
{
    Detach(false);
}

void ControlHost::DetachForProcessExit() noexcept
{
    Detach(true);
}

#if DXUI_ENABLE_DIAGNOSTICS
void ControlHost::DebugDetachForProcessExit() noexcept
{
    DetachForProcessExit();
}
#endif

void ControlHost::AbandonRetainedControlObserversForProcessExit() noexcept
{
    // The process-exit sweep is a quiet-point teardown, not an interactive state
    // transition. Clear every non-owning observer before ReleaseCapture or TSF can
    // synchronously re-enter the host and before any retained-tree membership walk.
    ClearPendingPointerDoubleClick();
    ResetPointerContacts(false);
    _capturedControl = nullptr;
    _hoveredControl  = nullptr;
    _focusedControl  = nullptr;
    _defaultButton   = nullptr;
    _cancelButton    = nullptr;
    _onTabBoundary   = {};
    _onEscape        = {};
    _onFocusChanged  = {};

    // Keep the pointer until DeactivateNativeTextInputSession accounts for the active
    // session and destroys the native caret, but make it provably non-live so TSF
    // disconnects its store without traversing a tree that is being abandoned.
    _nativeTextInputControlLifetime.reset();
    _tsfSession.controlLifetime.reset();
    ClearNativeTextInputCompositionState();
}

void ControlHost::Detach(bool processExit) noexcept
{
    if (_attachmentOwnerThreadId != 0u && _attachmentOwnerThreadId != GetCurrentThreadId())
    {
        Debug::Error(L"DxUi::ControlHost: refusing foreign-thread detach owner={} current={}.", _attachmentOwnerThreadId, GetCurrentThreadId());
        return;
    }
    if (_fileDropState)
    {
        _fileDropState->live = false;
        _fileDropState.reset();
    }
    if (_detachInProgress.exchange(true, std::memory_order_acq_rel))
    {
        return;
    }
    const auto clearDetachFlag = wil::scope_exit([&] { _detachInProgress.store(false, std::memory_order_release); });

    const HWND attachedHwnd  = _hwnd;
    const bool hadAttachment = attachedHwnd != nullptr;
    ++_paintAttachmentEpoch;
    if (processExit)
    {
        AbandonRetainedControlObserversForProcessExit();
    }
    if (attachedHwnd && GetCapture() == attachedHwnd)
    {
        ReleaseCapture();
    }
    if (hadAttachment)
    {
        // TSF may synchronously ask the text store for HWND/layout during deactivation.
        // Keep the host HWND valid until native text input is fully detached.
        DeactivateTextInput();
        // Retirement callbacks can supersede a session's ordinary cancellation.
        // The HWND association still belongs to this attachment until it is severed below.
        SetNativeWindowImeSuppressed(this, false);
    }
    const DWORD attachmentOwnerThreadId = _attachmentOwnerThreadId;
    if (hadAttachment)
    {
        // Some owners explicitly detach before DestroyWindow, so WM_NCDESTROY may no longer
        // route through this host. Drain posted payloads while the attachment is still known.
        static_cast<void>(DrainPostedPayloadsForWindow(attachedHwnd));
        // Sever the Win32 attachment before tearing down retained state so any nested
        // message delivery cannot re-enter this host while its tree is partially cleared.
        UnregisterWindowHostAccessibilityTarget(attachedHwnd, this);
    }
    CancelRecoveryRetry();
    // W3.7: a move still pending is dropped, never dispatched into a tree being torn down; a flush still queued is stale.
    DropPendingPointerMove();
    // Discarding the resources can wait until EndFrameInFlight. The pacer is reset here, so give back its timeline now.
    StopPacedContinuous(true);
    _pointerMoveOwesFrame     = false;
    _recoveryRetryNextDelayMs = 0u;
    _nativeAttachmentRevision = 0u;
    _nativeRedrawSuppressed   = false;
    _frameReadyForShow        = {};
    _releasedWhileUnseen      = false;
    _hiddenReleaseRequest     = 0u;
    _compositionContent       = CompositionContent::None;
    _attachmentOwnerThreadId  = 0u;
    _hwnd                     = nullptr;

    // The one place a host leaves the dispatcher. A wake in progress learns through its stack frame that this host is
    // gone and does not touch it again; the schedule is dropped with the tree.
    for (TickWakeFrame* frame = _tickWakeFrame; frame; frame = frame->previous)
        frame->abandoned = true;
    _tickWakeFrame = nullptr;
    if (_animationSubscriptionId != 0u)
    {
        if (auto* const dispatcher = Ui::AnimationDispatcher::TryGetInstance())
            dispatcher->Unsubscribe(_animationSubscriptionId);
        _animationSubscriptionId = 0u;
    }
    _dispatcherWakeKind = FrameScheduleWake::Kind::None;
    _tickRequests.clear();
    _tickDue.clear();
    _tickTreeRequested             = false;
    _tickTreeDiscovery             = false;
    _animationSuspendedWhileHidden = false;
    _hiddenThroughAncestor         = false;
    _motionHostUnseen              = false;
    _nativePresentationVisible     = true;
#if DXUI_ENABLE_DIAGNOSTICS
    _debugTextStoreLayoutObserver.reset();
#endif

    ResetRootInteractionState();
    if (_root)
    {
        _root->PropagateHost(nullptr);
    }
    // W9.2: a detach delivered while a frame is in flight (a control's Paint destroying its window) keeps the tree that frame is
    // painting, and the resources it draws with, until the frame has ended (EndFrameInFlight).
    if (_root && _activePaintTree)
        _activePaintTree->RetireRoot(std::move(_root));
    else if (_frameInFlight && _root && ! _rootDetachedInFrame)
        _rootDetachedInFrame = std::move(_root);
    _root.reset();
    _tooltipLayer.Clear();
    _tooltipLayer.LandFade(); // W5.4: a detached host draws nothing; a fade out's picture goes now
    DiscardSizeDependentResources(L"detach");
    DiscardDeviceResources();
    // W9.2: the last window of the thread holding a chain closes while another is unseen: that one's skipped trim is given now.
    if (! processExit)
        GiveOwedUnseenTrim();
    _unseenTrimOwed = false;
    // The pacer's wait is drained and its handle closed with the chain; a paced-frame message still queued names a request
    // no later pacer can hold, so it is ignored after a re-attach.
    _framePacer.reset();
    _configuredTextFormats.clear();
    _defaultButton  = nullptr;
    _cancelButton   = nullptr;
    _onTabBoundary  = {};
    _onEscape       = {};
    _onFocusChanged = {};
    if (hadAttachment)
    {
        // Free the HWND identity immediately. An in-flight render keeps one device-stack hold until its tree and resources retire.
        const bool holdForFrame = _frameInFlight && (_frameEndWork & FrameEndWork::kRetireSharedStack) == 0u;
        if (holdForFrame)
            _frameEndWork |= FrameEndWork::kRetireSharedStack;
        if (processExit && _frameInFlight)
            _frameEndWork |= FrameEndWork::kProcessExit;
        ReleaseSharedWindowHostAttachment(this, attachmentOwnerThreadId, holdForFrame, processExit);
    }
}

void ControlHost::SetTheme(const ThemePalette& palette) noexcept
{
    const bool densityChanged       = _palette.density != palette.density;
    const bool reducedMotionChanged = Detail::ThemeMotionPolicy(_palette).Mode() != Detail::ThemeMotionPolicy(palette).Mode();
    // Density changes hit geometry. A theme assigned while painting also invalidates that mixed-palette frame;
    // ordinary color-only changes keep paint-dirty pointer dispatch available until preparation.
    if (densityChanged || IsRenderStageActive())
        ++_interactionRevision;
    _palette = palette;
    // Typography and metrics of the theme size popups and headers (a ComboBox popup, TabControl headers) without moving
    // bounds; theme changes are rare, so every one moves the hit revision.
    if (HitRevisionSiteLive(HitRevisionSite::HostTheme))
        AdvanceHitRevision();
    RecreateBrushCache();
    // Every control prepares its visual content again for the new palette: each one in the tree (an outgoing page's too) is
    // marked, visible or not, so a control hidden now prepares when it is shown.
    if (_root)
    {
        const auto mark = [](const auto& self, Control& control) noexcept -> void
        {
            if (control._visualPreparationEnabled)
            {
                control._visualPreparationPending = true;
                LayoutScopeAccess::MarkPending(control);
            }
            const size_t count = control.GetLogicalChildCount();
            for (size_t index = 0u; index < count; ++index)
                if (Control* const child = control.GetLogicalChild(index))
                    self(self, *child);
            if (auto* const page = dynamic_cast<PageHost*>(&control); page && page->_outgoingPage && page->_outgoingPage != page->_currentPage)
                self(self, *page->_outgoingPage);
        };
        mark(mark, *_root);
    }
    _pendingStages.visual = true;
    if (_root && densityChanged)
    {
        _root->OnDensityChanged();
    }
    // Reduced motion makes a focused caret steady, and lifting it lets the caret blink again.
    if (reducedMotionChanged)
    {
        RearmCaret();
        // W3.4: a held loop goes out of motion, or into it again, when a seen one does: at the next wake. Held motion gets no
        // tick of its own, so that wake walks the visible tree once, and each held loop stops at the phase the clock gives
        // it then (as a pause or a disable stops it) or starts again from where it stopped; it stays held. Nothing walks
        // when no motion is held.
        bool heldMotion = false;
        for (const TickRequest& request : _tickRequests)
            heldMotion = heldMotion || (request.motion && request.motionHeld);
        if (heldMotion)
            RequestAnimation();
    }
    Invalidate();
}

const ThemePalette& ControlHost::GetTheme() const noexcept
{
    return _palette;
}

void ControlHost::SetRoot(std::unique_ptr<Control> root)
{
    const Failure::Scope failureScope;
    // Test seam: the oracle's fresh scene installs its root under IsFreshPreparationForTest; that host holds no motion for the
    // rest of its life (W3.4), even when another window's pump renders it while the seam is off.
    if (IsFreshPreparationForTest())
        _motionHoldOffForTest = true;
    const bool wasReplacingRoot = std::exchange(_replacingRoot, true);
    const auto endReplacingRoot = wil::scope_exit([this, wasReplacingRoot]() noexcept { _replacingRoot = wasReplacingRoot; });
    // A promoted child still points at its original parent. Reset callbacks may replace or detach that tree,
    // so read its inherited values while the parent is alive, before publishing or invoking any callback.
    const FlowDirection previousFlowDirection = root ? root->GetFlowDirection() : FlowDirection::LeftToRight;
    const Density previousDensity             = root ? root->GetDensity() : Density::Standard;
    PublishEmptyWindowHostAccessibilitySnapshot(_hwnd, this);
    ResetRootInteractionState();
    // Keep the currently installed owner alive through the new root's inheritance notifications
    // and through any active paint unwind.
    std::unique_ptr<Control> previousRoot = std::move(_root);
    _root                                 = std::move(root);
    if (previousRoot && _activePaintTree)
        _activePaintTree->RetireRoot(std::move(previousRoot));
    _defaultButton = nullptr;
    _cancelButton  = nullptr;
    if (_root)
    {
        Control* const rootTarget         = _root.get();
        const std::weak_ptr<int> lifetime = rootTarget->GetLifetimeToken();
        rootTarget->ReparentWithPreviousInheritance(nullptr, this, previousFlowDirection, previousDensity);
        if (! lifetime.expired() && _root.get() == rootTarget)
        {
            rootTarget->SetBounds(D2D1::RectF(0.0f, 0.0f, PixelsToDip(static_cast<float>(_widthPx)), PixelsToDip(static_cast<float>(_heightPx))));
        }
    }
    // A reset callback may have explicitly focused another control in the old tree. Retire that choice while
    // its owner is still alive; callbacks may choose a successor from the newly installed tree instead.
    Control* const retiredFocus = _focusedControl;
    if (retiredFocus && previousRoot && IsControlInTree(previousRoot.get(), retiredFocus) && ! IsControlInTree(_root.get(), retiredFocus))
    {
        const std::weak_ptr<int> lifetime = retiredFocus->GetLifetimeToken();
        _focusedControl                   = nullptr;
        DeactivateTextInput();
        if (! lifetime.expired() && _focusedControl != retiredFocus)
        {
            static_cast<void>(TryControlCallback([&] { retiredFocus->OnFocusChanged(*this, false); }));
            if (! lifetime.expired() && _focusedControl != retiredFocus)
                retiredFocus->Control::OnFocusChanged(*this, false);
        }
    }
    PruneStaleInteractionState();
    if (previousRoot)
    {
        previousRoot->PropagateHost(nullptr);
    }
    RefreshWindowHostAccessibilitySnapshot(_hwnd, this);
    // An embedded root gets one discovery tick: the whole tree is ticked once so a control that animates from the start
    // (a derived control that only returns true from Tick) is found. The library's own controls request for themselves.
    if (_embedded && _root && ! _detachInProgress.load(std::memory_order_acquire))
    {
        _tickTreeRequested = true;
        _tickTreeDiscovery = true;
        OnFrameScheduleChanged();
    }
    Invalidate();
}

Control* ControlHost::GetRoot() noexcept
{
    return _root.get();
}

const Control* ControlHost::GetRoot() const noexcept
{
    return _root.get();
}

bool ControlHost::SetTooltip(std::wstring text, const D2D1_POINT_2F& originDip)
{
    const bool changed = _tooltipLayer.SetTooltip(std::move(text), originDip);
    if (changed)
    {
        // A tracking tooltip ends any pending show or hide.
        OnTooltipScheduleChanged();
        Invalidate();
    }
    return changed;
}

bool ControlHost::InspectTooltip(std::wstring text, const D2D1_POINT_2F& originDip)
{
    Control* const sourceRoot                   = _root.get();
    const std::weak_ptr<int> sourceRootLifetime = sourceRoot ? sourceRoot->GetLifetimeToken() : std::weak_ptr<int>{};
    const uint64_t inspectionRevision           = ++_tooltipInspectionRevision;
    CancelCapturedControlInteraction();
    if (_tooltipInspectionRevision != inspectionRevision || _root.get() != sourceRoot || (sourceRoot && sourceRootLifetime.expired()))
    {
        return _tooltipLayer.IsInspecting();
    }
    ClearPendingPointerDoubleClick();
    const bool active = _tooltipLayer.Inspect(std::move(text), originDip);
    // An inspection waits for no deadline.
    OnTooltipScheduleChanged();
    Invalidate();
    return active;
}

bool ControlHost::IsTooltipInspectionActive() const noexcept
{
    return _tooltipLayer.IsInspecting();
}

bool ControlHost::HandleTooltipInspectionKey(UINT virtualKey) noexcept
{
    return _tooltipLayer.HandleInspectionKey(*this, virtualKey);
}

bool ControlHost::HandleTooltipInspectionPointer(UINT message, D2D1_POINT_2F point, float wheelDelta) noexcept
{
    const bool dismissGestureBefore = _tooltipLayer.IsDismissGestureActive();
    const bool handled              = _tooltipLayer.HandleInspectionPointer(*this, message, point, wheelDelta);
    const bool dismissGestureAfter  = _tooltipLayer.IsDismissGestureActive();
    if (! dismissGestureBefore && dismissGestureAfter && _hwnd)
    {
        // The dismissed overlay owns native capture through the initiating button-up so a leave cannot
        // route the remainder of the gesture to another window or the underlying control.
        SetCapture(_hwnd);
    }
    else if (dismissGestureBefore && ! dismissGestureAfter && _hwnd && GetCapture() == _hwnd)
    {
        const bool wasReleasingDismissCapture = _releasingTooltipDismissCapture;
        _releasingTooltipDismissCapture       = true;
        const auto restoreCaptureReleaseFlag =
            wil::scope_exit([this, wasReleasingDismissCapture]() noexcept { _releasingTooltipDismissCapture = wasReleasingDismissCapture; });
        ReleaseCapture();
    }
    return handled;
}

bool ControlHost::SetTooltipDelayed(std::wstring text, const D2D1_POINT_2F& originDip)
{
    if (! _embedded && _hwnd)
    {
        if ((_animationSuspendedWhileHidden || _hiddenThroughAncestor) && ! _nativeRedrawSuppressed && IsHostWindowEffectivelyVisible(_hwnd))
        {
            _animationSuspendedWhileHidden = false;
            const bool wasHiddenAncestor   = std::exchange(_hiddenThroughAncestor, false);
            RearmCaret();
            CountHeldDeadlines();
            if (wasHiddenAncestor)
            {
                RequireWholeFrame(WholeFrame::kShown);
                PaintExtentAccess::MarkFull(*this);
                InvalidateFor(static_cast<uint8_t>(Detail::Trace::FrameReason::Visibility));
            }
        }
        const bool hiddenWithStyle = (GetWindowLongPtrW(_hwnd, GWL_STYLE) & WS_VISIBLE) != 0 && ! IsHostWindowEffectivelyVisible(_hwnd);
        if (IsScheduleSuspended() || _hiddenThroughAncestor || hiddenWithStyle)
        {
            DropPendingTooltipShowWhileHidden();
            if (! IsScheduleSuspended() && hiddenWithStyle && ! IsIconic(_hwnd))
            {
                _motionHostUnseen = true;
                if (! std::exchange(_hiddenThroughAncestor, true))
                {
                    RequireWholeFrame(WholeFrame::kShown);
                    PaintExtentAccess::MarkFull(*this);
                }
            }
            return false;
        }
    }
    // The host's animation clock: an idle native host reads the dispatcher's current time rather than its own stale
    // tick, and an embedded host its timeline, which its ticks advance.
    const uint64_t nowTickMs = GetAnimationTickMs();
    const bool changed       = _tooltipLayer.SetTooltipDelayed(std::wstring(text), originDip, nowTickMs, GetTooltipShowDelayMs());
    if (changed)
    {
        // Entering, replacing or ending a pending show: the dispatcher learns the one deadline that is left.
        OnTooltipScheduleChanged();
        Invalidate();
    }
    return changed;
}

bool ControlHost::BeginTooltipHideDelay(uint64_t delayMs) noexcept
{
    // The host's animation clock: an idle native host reads the dispatcher's current time rather than its own stale
    // tick, and an embedded host its timeline, which its ticks advance.
    const uint64_t nowTickMs = GetAnimationTickMs();
    const bool changed       = _tooltipLayer.BeginHideDelay(nowTickMs, delayMs);
    if (changed)
    {
        OnTooltipScheduleChanged();
    }
    return changed;
}

bool ControlHost::ClearTooltip() noexcept
{
    ++_tooltipInspectionRevision;
    const bool dismissGesture = _tooltipLayer.IsDismissGestureActive();
    const bool changed        = _tooltipLayer.Clear();
    if (dismissGesture && _hwnd && GetCapture() == _hwnd)
    {
        const bool wasReleasingDismissCapture = _releasingTooltipDismissCapture;
        _releasingTooltipDismissCapture       = true;
        const auto restoreCaptureReleaseFlag =
            wil::scope_exit([this, wasReleasingDismissCapture]() noexcept { _releasingTooltipDismissCapture = wasReleasingDismissCapture; });
        ReleaseCapture();
    }
    if (changed)
    {
        OnTooltipScheduleChanged();
        Invalidate();
    }
    return changed;
}

bool ControlHost::HasTooltip() const noexcept
{
    return _tooltipLayer.HasTooltip();
}

std::wstring_view ControlHost::GetTooltipText() const noexcept
{
    return _tooltipLayer.GetTooltipText();
}

#if DXUI_ENABLE_DIAGNOSTICS
std::wstring_view ControlHost::DebugGetPendingTooltipText() const noexcept
{
    return _tooltipLayer.DebugGetPendingTooltipText();
}

bool ControlHost::DebugAdvanceTooltipDelayForTest() noexcept
{
    // The host's animation clock: an idle native host reads the dispatcher's current time rather than its own stale
    // tick, and an embedded host its timeline, which its ticks advance.
    const uint64_t nowTickMs = GetAnimationTickMs();
    const bool wasShown      = _tooltipLayer.HasTooltip();
    static_cast<void>(_tooltipLayer.Tick(*this, nowTickMs + GetTooltipShowDelayMs() + 1u));
    OnTooltipScheduleChanged();
    const bool changed = _tooltipLayer.HasTooltip() != wasShown;
    if (changed)
    {
        Invalidate();
    }
    return changed;
}

void ControlHost::DebugSetTooltipHoverTimeForTest(std::optional<UINT> hoverTimeMs) noexcept
{
    _tooltipHoverTimeForTestOn = hoverTimeMs.has_value();
    _tooltipHoverTimeForTestMs = hoverTimeMs.value_or(0u);
}

uint64_t ControlHost::DebugGetTooltipShowDelayMsForTest() noexcept
{
    return GetTooltipShowDelayMs();
}
#endif

void ControlHost::RefreshTooltipHoverTime() noexcept
{
    UINT hoverTimeMs = 0u;
    if (_tooltipHoverTimeForTestOn)
        hoverTimeMs = _tooltipHoverTimeForTestMs;
    // Read, never written: the setting belongs to the user.
    else if (SystemParametersInfoW(SPI_GETMOUSEHOVERTIME, 0u, &hoverTimeMs, 0u) == FALSE)
        hoverTimeMs = 0u;
    _tooltipHoverTimeMs   = hoverTimeMs;
    _tooltipHoverTimeRead = true;
}

uint64_t ControlHost::GetTooltipShowDelayMs() noexcept
{
    // Read once per host, then only on a settings change (RefreshTooltipHoverTime).
    if (! _tooltipHoverTimeRead)
        RefreshTooltipHoverTime();
    return ClampTooltipShowDelayMs(_tooltipHoverTimeMs);
}

void ControlHost::SetSmokeOverlayVisible(bool visible) noexcept
{
    if (_smokeOverlayVisible != visible)
    {
        _smokeOverlayVisible = visible;
        Invalidate();
    }
}

bool ControlHost::IsSmokeOverlayVisible() const noexcept
{
    return _smokeOverlayVisible;
}

bool ControlHost::SetSystemBackdrop(BackdropType type) noexcept
{
    if (! _hwnd)
    {
        return false;
    }

    // DWMWA_SYSTEMBACKDROP_TYPE = 38 — available on the supported Windows 11 baseline.
    constexpr DWORD kDwmwaSystemBackdropType = 38;
    const auto value                         = static_cast<int>(type);
    const HRESULT hr                         = DwmSetWindowAttribute(_hwnd, kDwmwaSystemBackdropType, &value, sizeof(value));
    return SUCCEEDED(hr);
}

namespace
{
thread_local Detail::PopupWindowBackdropStep t_popupWindowBackdropFailingStep =
    Detail::PopupWindowBackdropStep::None; // Detail::SetPopupWindowSystemBackdropFailureForTest
}

void Detail::SetPopupWindowSystemBackdropFailureForTest(PopupWindowBackdropStep failing) noexcept
{
    t_popupWindowBackdropFailingStep = failing;
}

bool ApplyPopupWindowSystemBackdrop(HWND hwnd, bool dark) noexcept
{
    if (! hwnd)
        return false;
    const Detail::PopupWindowBackdropStep failing = t_popupWindowBackdropFailingStep;
    const auto attribute                          = [hwnd, failing](Detail::PopupWindowBackdropStep step, DWORD name, const void* value, DWORD size) noexcept
    { return failing == step ? E_FAIL : DwmSetWindowAttribute(hwnd, name, value, size); };
    // Review M6: DWM's transient backdrop tint and its border follow the window's light or dark mode: the theme's. A popup window
    // lives for one menu session, whose theme does not change; each window is given it when it is made.
    const BOOL darkMode          = dark ? TRUE : FALSE;
    const HRESULT darkModeResult = attribute(Detail::PopupWindowBackdropStep::DarkMode, DWMWA_USE_IMMERSIVE_DARK_MODE, &darkMode, sizeof(darkMode));
    // W5.12 (A1, A12): the DWM transient backdrop (Desktop Acrylic) behind the whole popup window, unconditionally on the
    // supported baseline; DWM draws the small rounded corners, the border and the shadow around the tight window. The frame is
    // extended over the whole client area (a "sheet of glass"), so nothing of the window's own covers the backdrop where the
    // popup's composition content is transparent.
    const DWM_SYSTEMBACKDROP_TYPE backdrop     = DWMSBT_TRANSIENTWINDOW;
    const DWM_WINDOW_CORNER_PREFERENCE corners = DWMWCP_ROUNDSMALL;
    const MARGINS sheet{-1, -1, -1, -1};
    const HRESULT backdropResult = attribute(Detail::PopupWindowBackdropStep::Backdrop, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop));
    const HRESULT cornersResult  = attribute(Detail::PopupWindowBackdropStep::Corners, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof(corners));
    const HRESULT frameResult    = failing == Detail::PopupWindowBackdropStep::Frame ? E_FAIL : DwmExtendFrameIntoClientArea(hwnd, &sheet);
    if (FAILED(backdropResult) || FAILED(cornersResult) || FAILED(frameResult) || FAILED(darkModeResult))
    {
        Debug::Warning(L"DxUi::ApplyPopupWindowSystemBackdrop: hwnd=0x{:X} backdrop=0x{:08X} corners=0x{:08X} frame=0x{:08X} darkMode=0x{:08X}",
                       reinterpret_cast<uintptr_t>(hwnd),
                       static_cast<uint32_t>(backdropResult),
                       static_cast<uint32_t>(cornersResult),
                       static_cast<uint32_t>(frameResult),
                       static_cast<uint32_t>(darkModeResult));
    }
    // Any failed step resolves the popup to Solid (review M6): without the frame's extension the window's own surface covers
    // the backdrop, and without the theme's mode or the corners DWM draws a tint and border that do not match the popup.
    return SUCCEEDED(backdropResult) && SUCCEEDED(cornersResult) && SUCCEEDED(frameResult) && SUCCEEDED(darkModeResult);
}
#if DXUI_ENABLE_DIAGNOSTICS
D2D1_RECT_F ControlHost::DebugGetTooltipBoundsDip() const noexcept
{
    return _tooltipLayer.DebugGetBoundsDip(*this);
}

bool ControlHost::DebugIsTooltipInspectionAtEnd() const noexcept
{
    return _tooltipLayer.DebugIsInspectionFinalGlyphVisible(*this);
}
#endif

void ControlHost::Invalidate() const noexcept
{
    InvalidateFor(static_cast<uint8_t>(Detail::Trace::FrameReason::Invalidate));
}

void ControlHost::InvalidateFor(uint8_t traceFrameReason) const noexcept
{
#if DXUI_ENABLE_DIAGNOSTICS
    // W4.9: a verifier's reference paint (or its repaint of a differing frame) invalidates nothing (its paint region is put back
    // when it ends).
    if (Detail::VerifierPaintDropsRequests()) [[unlikely]]
    {
        Detail::g_referencePaintDroppedInvalidations.fetch_add(1u, std::memory_order_relaxed);
        return;
    }
#endif
    // An invalidation no control is named for repaints the whole view (W4.10).
    PaintExtentAccess::MarkFull(*this);
    ++Detail::Work().frame.invalidations;
    ++_frameInvalidationEpoch; // W2.4: a frame presented before this is no longer current
    // Read and cleared before any application code runs here (the embedded callback), so an invalidation it makes in turn
    // is never taken for the declared one (W8.2).
    if (_accessibilityMarks && ! std::exchange(_accessibilityMarks->attestNextInvalidate, false))
    {
        _accessibilityMarks->unattested = true;
        ++_accessibilityMarks->epoch;
        ++Detail::Work().accessibility.undeclaredInvalidations;
    }
    if (_embedded)
    {
        if (_embeddedInvalidate)
            _embeddedInvalidate(_embeddedContext);
        return;
    }
#if DXUI_ENABLE_DIAGNOSTICS
    ++_debugInvalidateCount;
#endif
    if (_hwnd && _nativePresentationVisible && IsHostWindowEffectivelyVisible(_hwnd))
    {
        InvalidateRect(_hwnd, nullptr, FALSE);
        if (Detail::Trace::Listening()) [[unlikely]]
            Detail::Trace::FrameRequested(_trace, static_cast<Detail::Trace::FrameReason>(traceFrameReason));
    }
}

void ControlHost::RequestRegionFrame() const noexcept
{
#if DXUI_ENABLE_DIAGNOSTICS
    if (Detail::VerifierPaintDropsRequests()) [[unlikely]] // W4.9, as InvalidateFor
    {
        Detail::g_referencePaintDroppedInvalidations.fetch_add(1u, std::memory_order_relaxed);
        return;
    }
#endif
    ++Detail::Work().frame.invalidations;
    ++_frameInvalidationEpoch; // W2.4, as InvalidateFor
    // As InvalidateFor (W8.2): an invalidation no attestation declares may change what UI Automation reads.
    if (_accessibilityMarks && ! std::exchange(_accessibilityMarks->attestNextInvalidate, false))
    {
        _accessibilityMarks->unattested = true;
        ++_accessibilityMarks->epoch;
        ++Detail::Work().accessibility.undeclaredInvalidations;
    }
    if (_embedded)
    {
        if (_embeddedInvalidate)
            _embeddedInvalidate(_embeddedContext);
        return;
    }
#if DXUI_ENABLE_DIAGNOSTICS
    ++_debugInvalidateCount;
#endif
    // W4.9: the window's update region gets the region's rectangles, so WM_PAINT comes and the frame repaints them. Regions off
    // (a test switch), the whole window, as before W4.10.
    if (! Detail::PaintRegionsEnabled())
        PaintExtentAccess::MarkFull(*this);
    if (_hwnd && _nativePresentationVisible && IsHostWindowEffectivelyVisible(_hwnd))
    {
        InvalidatePaintRegion();
        if (Detail::Trace::Listening()) [[unlikely]]
            Detail::Trace::FrameRequested(_trace, Detail::Trace::FrameReason::Invalidate);
    }
}

void ControlHost::RefreshAccessibilitySnapshot() noexcept
{
    const Failure::Scope failureScope;
    RefreshWindowHostAccessibilitySnapshot(_hwnd, this);
}

HRESULT ControlHost::SetNativePresentationVisible(bool visible) noexcept
{
    if (_embedded || ! _hwnd)
        return E_UNEXPECTED;
    if (_attachmentOwnerThreadId != GetCurrentThreadId())
        return RPC_E_WRONG_THREAD;
    if (_nativePresentationVisible == visible)
        return S_FALSE;
    _nativePresentationVisible = visible;
    ++_nativePresentationRevision;
    if (! visible)
    {
        CancelRecoveryRetry();
        _motionHostUnseen = true; // its motion is held with it and caught up by the first frame after the show (W3.4)
        // The schedule is held, not dropped: the host stops waking until it is shown. A tooltip still waiting to show is
        // dropped: its pointer is not known when the host returns. A hidden host paints nothing, so it keeps no retained
        // text layout.
        DropPendingTooltipShowWhileHidden();
        TextLayoutCacheAccess::Release(*this);
        SurfaceBackdropAccess::Release(*this); // nor any overlay backdrop scratch (W5.12, review L1)
        // W10.1: nor the picture of a motion in flight (a page transition or change, a panel's glide, a Tree collapse): it lands
        // through its control's own landing. That can run application code: a host it destroyed or detached touches nothing more.
        {
            const NativeHostCall hostCall(*this);
            const uint64_t attachment = _nativeAttachmentRevision;
            PageTransitionAccess::LandUnseenPictures(*this);
            if (! hostCall.IsAlive() || _nativeAttachmentRevision != attachment || ! _hwnd || _nativePresentationVisible)
                return S_OK;
        }
        // It presents no frame now: a deferred geometry-only accessibility publication is published, not held (W8.2).
        SettleAccessibilityGeometry(*this, GetAnimationTickMs(), true);
        OnFrameScheduleChanged();
    }
    else
    {
        RequireWholeFrame(WholeFrame::kShown);
        ResumeScheduleAfterShow();
        Invalidate();
    }
    return S_OK;
}

bool ControlHost::IsNativeWindowNotShown() const noexcept
{
    return ! _embedded && (! _nativePresentationVisible || _nativeRedrawSuppressed || (_hwnd && ! IsHostWindowEffectivelyVisible(_hwnd)));
}

bool ControlHost::IsNativePresentationVisible() const noexcept
{
    return _nativePresentationVisible;
}

bool ControlHost::PrimeForShow() noexcept
{
    return _nativePresentationVisible && EnsureSizeDependentResources(true);
}

bool ControlHost::IsFrameReadyForShowCurrent() const noexcept
{
    const FrameReadyForShow& frame = _frameReadyForShow;
    return frame.valid && _nativePresentationVisible && frame.invalidationEpoch == _frameInvalidationEpoch && frame.swapChain == _swapChain.get() &&
           frame.widthPx == _widthPx && frame.heightPx == _heightPx && frame.dpi == _dpi;
}

bool ControlHost::DebugIsFrameReadyForShowForTest() const noexcept
{
    return IsFrameReadyForShowCurrent();
}

bool ControlHost::RenderInitialFrameForShow() noexcept
{
    const Failure::Scope failureScope;
    if (! _nativePresentationVisible)
        return false;
    // W3.7: the frame the caller shows next includes the latest pointer position.
    const uint64_t attachment = _nativeAttachmentRevision;
    FlushPendingPointerMove();
    if (! _hwnd || _nativeAttachmentRevision != attachment || ! _nativePresentationVisible)
        return false;
    const auto presentationRevision = _nativePresentationRevision;
    if (! EnsureSizeDependentResources(true))
    {
        return false;
    }

    // The caller shows the window next and reads this frame: a bounded wait for a credit (W3.6).
    const RenderPresentMode previousMode = std::exchange(_renderPresentMode, RenderPresentMode::WaitForCredit);
    const auto restoreMode               = wil::scope_exit([&]() noexcept { _renderPresentMode = previousMode; });
    // W2.4: read before the render, so an invalidation the render itself raises leaves the frame not current.
    const uint64_t invalidationEpoch = _frameInvalidationEpoch;
    const uint64_t presentsBefore    = _presentsSucceeded;
    const uint64_t hiddenRelease     = _hiddenReleaseRequest;
    Render(nullptr, true);
    const bool current = _nativeAttachmentRevision == attachment && _nativePresentationVisible && _nativePresentationRevision == presentationRevision;
    // W9.2: the release a hide posted before this render would discard the frame just presented for the show. A hide made
    // during the render keeps its own request.
    if (current && _presentsSucceeded != presentsBefore && _hiddenReleaseRequest == hiddenRelease)
        _hiddenReleaseRequest = 0u;
    // A whole frame presented (S_OK, so it spent the credit and is what the window will show): the show needs no other.
    if (current && _presentsSucceeded != presentsBefore && _swapChain && _compositionContent == CompositionContent::None)
        _frameReadyForShow = {true, invalidationEpoch, _swapChain.get(), _widthPx, _heightPx, _dpi};
    return current;
}

bool ControlHost::IsScheduleCallerOnOwnerThread() const noexcept
{
    // The schedule and the dispatcher are the attachment owner thread's: a call from another thread is refused (nothing
    // changes) with ERROR_INVALID_THREAD_ID, a checked refusal. A host not attached anywhere has no owner yet.
    if (_attachmentOwnerThreadId == 0u || _attachmentOwnerThreadId == GetCurrentThreadId())
        return true;
    SetLastError(ERROR_INVALID_THREAD_ID);
    return false;
}

void ControlHost::RequestAnimation() noexcept
{
    if (_detachInProgress.load(std::memory_order_acquire) || ! IsScheduleCallerOnOwnerThread())
        return;
    _tickTreeRequested = true;
    OnFrameScheduleChanged();
}

void ControlHost::RequestAnimation(const Control& control) noexcept
{
    AddTickRequest(control, TickRequestKind::Continuous, 0u);
}

void ControlHost::RequestAnimationAt(const Control& control, uint64_t dueTickMs) noexcept
{
    // A deadline already passed is due at the next wake.
    AddTickRequest(control, TickRequestKind::Deadline, dueTickMs);
}

void ControlHost::RequestAnimationOnce(const Control& control) noexcept
{
    AddTickRequest(control, TickRequestKind::Once, 0u);
}

void ControlHost::CancelAnimation(const Control& control) noexcept
{
    if (! IsScheduleCallerOnOwnerThread())
        return;
    // A wake in progress does not tick a control cancelled earlier in it.
    BlankDueControl(control);
    const size_t before = _tickRequests.size();
    std::erase_if(_tickRequests, [&control](const TickRequest& request) noexcept { return request.control == &control; });
    if (_tickRequests.size() != before)
        OnFrameScheduleChanged();
}

void ControlHost::BlankDueControl(const Control& control) noexcept
{
    for (TickRequest& due : _tickDue)
    {
        if (due.control == &control)
        {
            due.control = nullptr;
            due.lifetime.reset();
        }
    }
}

void ControlHost::AddTickRequest(const Control& control, TickRequestKind kind, uint64_t dueTickMs) noexcept
{
    AddScheduleRequest(control, kind, dueTickMs, false, false, 0u);
}

void ControlHost::AddScheduleRequest(
    const Control& control, TickRequestKind kind, uint64_t dueTickMs, bool motion, bool motionLoop, uint64_t motionSettleTickMs, const bool* knownHeld) noexcept
{
    // The earlier of two transition settle times; 0 is none (W3.4: a loop or a landed residue never hides a deadline).
    const auto earlierSettle = [](uint64_t a, uint64_t b) noexcept { return a == 0u ? b : b == 0u ? a : (std::min)(a, b); };
#if DXUI_ENABLE_DIAGNOSTICS
    // W4.9: a verifier's reference paint (or repaint) asks the schedule for nothing (the frame it verifies made its own requests).
    if (Detail::VerifierPaintDropsRequests()) [[unlikely]]
    {
        Detail::g_referencePaintDroppedRequests.fetch_add(1u, std::memory_order_relaxed);
        return;
    }
#endif
    // A detaching host and a control of another host take no requests: the schedule names only this host's controls.
    if (_detachInProgress.load(std::memory_order_acquire) || control.GetHost() != this || ! IsScheduleCallerOnOwnerThread())
        return;
    const Failure::Scope failureScope;
    for (TickRequest& request : _tickRequests)
    {
        if (request.control != &control)
            continue;
        // One request per control. Every frame wins over the next frame, which wins over a deadline; a new deadline
        // replaces the control's previous one, since the control knows when it next needs to be ticked.
        const auto rank = [](TickRequestKind value) noexcept { return value == TickRequestKind::Continuous ? 2 : value == TickRequestKind::Once ? 1 : 0; };
        if (request.lifetime.expired())
        {
            // A destroyed control's request at a reused address: it belongs to the new control now, as a fresh request.
            request.lifetime           = control.GetLifetimeToken();
            request.kind               = TickRequestKind::Deadline;
            request.dueTickMs          = UINT64_MAX;
            request.motion             = motion;
            request.motionLoop         = motion && motionLoop;
            request.motionSettleTickMs = motion ? motionSettleTickMs : 0u;
            request.motionHeld         = motion && ! MotionScheduleAccess::IsTickableAndSeen(*this, control);
        }
        else if (request.motion && motion)
        {
            // Two motions of one control: a loop stays a loop, and the earlier transition settle time is the next wake while
            // held; the Tick there states what is left (MotionScheduleAccess::State), so each transition gets its tick.
            request.motionLoop         = request.motionLoop || motionLoop;
            request.motionSettleTickMs = earlierSettle(request.motionSettleTickMs, motionSettleTickMs);
        }
        else if (request.motion)
        {
            // Anything else the control asks for is ticked as asked, seen or not (W3.4: unknown work is never held).
            request.motion             = false;
            request.motionLoop         = false;
            request.motionSettleTickMs = 0u;
            request.motionHeld         = false;
        }
        if (rank(kind) >= rank(request.kind))
        {
            request.kind      = kind;
            request.dueTickMs = kind == TickRequestKind::Deadline ? dueTickMs : 0u;
        }
        OnFrameScheduleChanged();
        return;
    }
    // The vector keeps its capacity: requests reuse it, bounded by the controls that animate at once.
    TickRequest added{const_cast<Control*>(&control), control.GetLifetimeToken(), kind == TickRequestKind::Deadline ? dueTickMs : 0u, kind};
    if (motion)
    {
        added.motion             = true;
        added.motionLoop         = motionLoop;
        added.motionSettleTickMs = motionSettleTickMs;
        // A motion that starts unseen costs nothing from its start (W3.4). A request a wake puts back keeps what that wake
        // found, without testing again.
        if (knownHeld)
            added.motionHeld = *knownHeld;
        else
        {
            added.motionHeld = ! MotionScheduleAccess::IsTickableAndSeen(*this, control);
            if (added.motionHeld && IsControlTickable(control))
                ++Detail::Work().frame.tickHeldUnseen;
        }
    }
    _tickRequests.push_back(std::move(added));
    // W5.6: a wake moves its due requests into _tickDue; it grows here, where the schedule grows, never inside a wake.
    if (_tickDue.capacity() < _tickRequests.capacity())
        _tickDue.reserve(_tickRequests.capacity());
    OnFrameScheduleChanged();
}

void ControlHost::RequestAfterTick(const Control& control, uint64_t nowTickMs, const bool* knownHeld) noexcept
{
    // A library control that tags its motion states it (MotionScheduleAccess::State); a settle time already reached is none.
    MotionScheduleAccess::Facts facts;
    if (! MotionScheduleAccess::State(*this, control, facts))
    {
        AddTickRequest(control, TickRequestKind::Continuous, 0u);
        return;
    }
    const uint64_t settleTickMs = facts.settleTickMs > nowTickMs ? facts.settleTickMs : 0u;
    AddScheduleRequest(control, TickRequestKind::Continuous, 0u, true, facts.loop, settleTickMs, knownHeld);
}

void ControlHost::RestoreTickRequest(const TickRequest& request) noexcept
{
    if (! request.control || request.lifetime.expired() || request.control->GetHost() != this)
        return;
    // W5.6 review 8: `request` may be an element of _tickDue, which AddScheduleRequest may reallocate: copied first.
    const Control& control            = *request.control;
    const TickRequestKind kind        = request.kind;
    const uint64_t dueTickMs          = request.dueTickMs;
    const bool motion                 = request.motion;
    const bool motionLoop             = request.motionLoop;
    const uint64_t motionSettleTickMs = request.motionSettleTickMs;
    const bool motionHeld             = request.motionHeld;
    AddScheduleRequest(control, kind, dueTickMs, motion, motionLoop, motionSettleTickMs, &motionHeld);
}

bool ControlHost::ForgetControl(const Control& control) noexcept
{
    const size_t before = _tickRequests.size();
    std::erase_if(_tickRequests, [&control](const TickRequest& request) noexcept { return request.control == &control; });
    // A caret whose deadline is dropped is shown steady until its owner restarts it.
    if (_caretClock.owner == &control)
    {
        _caretClock.owner = nullptr;
        _caretClock.ownerLifetime.reset();
        _caretClock.visible = true;
    }
    // A wake in progress holds a snapshot: blank the control there too, so the wake never reaches it.
    bool held = false;
    for (const TickRequest& due : _tickDue)
        held = held || due.control == &control;
    BlankDueControl(control);
    held = held || _tickRequests.size() != before;
    if (_tickRequests.size() != before)
        OnFrameScheduleChanged();
    // The pointer event's hit result, and the one a held move carries (W3.7), never name a forgotten control (W2.9). The one caller, Control::PropagateHost,
    // moves the interaction revision right after (the result's key compares it), so the hit revision is not moved again here.
    for (PointerHitCache* const hit : {&_pointerHitCache, &_pendingPointerMove.hit})
    {
        if (hit->target == &control)
        {
            hit->valid  = false;
            hit->target = nullptr;
            hit->targetLifetime.reset();
        }
    }
    return held;
}

void ControlHost::ReleaseHiddenLatch() noexcept
{
    if (! _animationSuspendedWhileHidden)
        return;
    _animationSuspendedWhileHidden = false;
    ResumeScheduleAfterShow();
}

std::optional<uint64_t> ControlHost::GetTooltipWakeDueTickMs() const noexcept
{
    // A Ctrl change over a rich title resolves the supplemental tooltip at the next wake.
    if (_supplementalTooltipNeedsResolve || _tooltipTargetStale)
        return 0u;
    if (const auto deadline = _tooltipLayer.GetPendingDeadline())
        return deadline->dueTickMs;
    return std::nullopt;
}

void ControlHost::OnTooltipScheduleChanged() noexcept
{
    if (_detachInProgress.load(std::memory_order_acquire) || ! IsScheduleCallerOnOwnerThread())
        return;
    OnFrameScheduleChanged();
}

bool ControlHost::MarkTooltipTargetStale() noexcept
{
    if ((! _supplementalTooltipControl && ! _hoveredControl) || (! _tooltipLayer.GetPendingDeadline() && ! _tooltipLayer.HasTooltip()))
        return false;
    ++Detail::Work().frame.tooltipTargetMarks;
    _tooltipTargetStale = true;
    return true;
}

void ControlHost::DropPendingTooltipShowWhileHidden() noexcept
{
    // W5.4: every way a host is seen hidden ends here; the tooltip picture's fade lands with it (no tick for a picture nobody
    // sees; each caller reads its schedule after this), and the frame that shows the host again is whole. An embedded view
    // that loses its size is paused, not hidden: EmbeddedHost::Prepare lands the fade there and keeps the pending show.
    _tooltipLayer.LandFade();
    const auto deadline = _tooltipLayer.GetPendingDeadline();
    if (! deadline || ! deadline->show)
        return;
    // Ending the pending show is the layer's own ShowScheduled -> Hidden transition (the pointer leaving during the delay).
    static_cast<void>(_tooltipLayer.BeginHideDelay(GetAnimationTickMs(), 0u));
    ++Detail::Work().frame.tooltipShowsDropped;
    OnTooltipScheduleChanged();
}

ControlHost::FrameScheduleWake ControlHost::GetFrameScheduleWake() const noexcept
{
    using Kind = FrameScheduleWake::Kind;
    if (_tickTreeRequested)
        return {Kind::Continuous, 0u};
    // W5.4: the tooltip picture's fade takes every frame while it moves (a host that presents no frame has landed it).
    if (_tooltipLayer.IsFading())
        return {Kind::Continuous, 0u};
    // The tooltip's state waits for one deadline and never for every frame.
    const std::optional<uint64_t> tooltipDue = GetTooltipWakeDueTickMs();
    bool hasDeadline                         = tooltipDue.has_value();
    uint64_t earliestDue                     = tooltipDue.value_or(0u);
    // W5.3: an effect moved under the resting mouse: the next wake resolves its hover (at once).
    if (_effectHoverDue && _restingMouse == RestingMouse::Free)
    {
        hasDeadline = true;
        earliestDue = 0u;
    }
    // A deferred geometry-only accessibility publication wakes at its settle or interval (W8.2).
    if (const std::optional<uint64_t> accessibilityDue = AccessibilityGeometryWakeDueTickMs(*this);
        accessibilityDue && (! hasDeadline || *accessibilityDue < earliestDue))
    {
        hasDeadline = true;
        earliestDue = *accessibilityDue;
    }
    for (const TickRequest& request : _tickRequests)
    {
        // A request of a hidden control (or one below a hidden control) is held and costs no wake until it is shown.
        if (request.lifetime.expired() || request.control->GetHost() != this || ! IsControlTickable(*request.control))
            continue;
        uint64_t due = 0u;
        if (request.motion && request.motionHeld)
        {
            // Unseen motion (W3.4): a loop or a landed residue wakes nothing; a transition in flight wakes once, when it settles,
            // loop or not (its tick releases what it holds).
            if (request.motionSettleTickMs == 0u)
                continue;
            due = request.kind == TickRequestKind::Deadline ? (std::max)(request.dueTickMs, request.motionSettleTickMs) : request.motionSettleTickMs;
        }
        else if (request.kind == TickRequestKind::Continuous)
            return {Kind::Continuous, 0u};
        else
            due = request.kind == TickRequestKind::Once ? 0u : request.dueTickMs;
        if (! hasDeadline || due < earliestDue)
        {
            hasDeadline = true;
            earliestDue = due;
        }
    }
    return hasDeadline ? FrameScheduleWake{Kind::Deadline, earliestDue} : FrameScheduleWake{};
}

bool ControlHost::IsEarlierWake(FrameScheduleWake wake, FrameScheduleWake published) noexcept
{
    using Kind = FrameScheduleWake::Kind;
    switch (wake.kind)
    {
        case Kind::None: return false;
        case Kind::Continuous: return published.kind != Kind::Continuous;
        case Kind::Deadline: return published.kind == Kind::None || (published.kind == Kind::Deadline && wake.dueTickMs < published.dueTickMs);
    }
    return false;
}

bool ControlHost::HasScheduledTicks() const noexcept
{
    return GetFrameScheduleWake().kind != FrameScheduleWake::Kind::None;
}

bool ControlHost::IsScheduleSuspended() const noexcept
{
    const uint8_t reasons = GetAnimationSuspendReasons();
    return ! _embedded && (reasons & ~static_cast<uint8_t>(AnimationSuspendReason::AncestorHidden)) != 0u;
}

bool ControlHost::IsControlTickable(const Control& control) const noexcept
{
    // A hidden control or a control below a hidden one is not ticked; the root is ticked whatever its own visibility.
    for (const Control* node = &control; node && node->_parent; node = node->_parent)
    {
        if (! node->_visible)
            return false;
    }
    return true;
}

// The dispatcher's view of a native host's schedule.
struct FrameScheduleAccess final
{
    [[nodiscard]] static Ui::AnimationDispatcher::Wake ToDispatcher(ControlHost::FrameScheduleWake wake) noexcept
    {
        using DispatcherKind = Ui::AnimationDispatcher::WakeKind;
        switch (wake.kind)
        {
            case ControlHost::FrameScheduleWake::Kind::None: return {};
            case ControlHost::FrameScheduleWake::Kind::Continuous: return {DispatcherKind::Continuous, 0u};
            case ControlHost::FrameScheduleWake::Kind::Deadline: return {DispatcherKind::Deadline, wake.dueTickMs};
        }
        return {};
    }

    static Ui::AnimationDispatcher::Wake Wake(void* context, uint64_t nowTickMs) noexcept
    {
        auto* const self = static_cast<ControlHost*>(context);
        if (! self || ! IsAttachedWindowHostRegistered(self))
            return {};
        // A test whose clock owns the wakes (the oracle's native scenes) never sees a tick at the dispatcher's real time.
        const uint64_t wakeTickMs =
            self->_animationClockOwnsWakesForTest && self->_animationClockForTest.has_value() ? *self->_animationClockForTest : nowTickMs;
        return ToDispatcher(self->OnScheduledWake(wakeTickMs));
    }

    // The schedule's own view of whether a host presents frames. Window host: the conditions under which OnScheduledWake and
    // OnFrameScheduleChanged hold the schedule instead of running it. Embedded view: hidden or of no size, where its request
    // is None and AdvanceAnimation ticks nothing.
    [[nodiscard]] static bool PresentsNoFrame(const ControlHost& host) noexcept
    {
        if (host._embedded)
            return host._embeddedViewHiddenOrEmpty;
        return ! host._hwnd || host.IsScheduleSuspended() || host._hiddenThroughAncestor || ! IsHostWindowEffectivelyVisible(host._hwnd) ||
               ! Ui::AnimationDispatcher::TryGetInstance();
    }
};

bool HostPresentsNoFrame(const ControlHost& host) noexcept
{
    return FrameScheduleAccess::PresentsNoFrame(host);
}

bool AnimationClockHoldsAtTick(uint64_t tickMs) noexcept
{
    const auto* const dispatcher = Ui::AnimationDispatcher::TryGetInstance();
    return dispatcher && dispatcher->HoldsAtPeriodicTick(tickMs);
}

void ControlHost::OnFrameScheduleChanged() noexcept
{
    if (_embedded)
    {
        // A wake in progress hands the application its next request when AdvanceAnimation returns.
        if (_tickWakeFrame)
            return;
        // Wake the application only when the schedule needs it sooner than the request it last learned of (anything after
        // nothing, every frame after a deadline, an earlier deadline), so an application that sleeps until its request is
        // never left asleep, and a control that requests the same while painting (an indeterminate progress bar, a busy
        // grid) does not re-dirty the view inside every preparation.
        const FrameScheduleWake wake = GetFrameScheduleWake();
        if (IsEarlierWake(wake, _embeddedPublishedWake))
        {
            // Nothing ticked the view while it was idle, so the next tick starts the clock again rather than counting the gap.
            if (_embeddedPublishedWake.kind == FrameScheduleWake::Kind::None)
                _animationTimelineRebase = true;
            _embeddedPublishedWake = wake;
            // The wake changes nothing UI Automation reads (what moves declares its own repaint): declared, so a motion
            // that starts from idle (a wheel notch's spring) keeps the next publication incremental (W5.7 re-review). For the
            // same reason it asks for a frame without marking a region: the whole view is not repainted for a motion's start.
            const AttestedInvalidation wakeOnly(this);
            RequestRegionFrame();
        }
        else if (wake.kind == FrameScheduleWake::Kind::None)
            // Emptied outside a wake (a cancel, a forgotten control): the next request is a new start that rebases the
            // timeline and wakes the application.
            _embeddedPublishedWake = {};
        return;
    }
    // A wake in progress reports its outcome to the dispatcher when it ends.
    if (_tickWakeFrame || ! _hwnd || _detachInProgress.load(std::memory_order_acquire))
        return;
    // A host latched hidden (directly or through an ancestor) that is visible again resumes with any change to its
    // schedule, whatever message it missed.
    if ((_animationSuspendedWhileHidden || _hiddenThroughAncestor) && ! _nativeRedrawSuppressed && IsHostWindowEffectivelyVisible(_hwnd))
    {
        _animationSuspendedWhileHidden = false;
        const bool wasHiddenAncestor   = std::exchange(_hiddenThroughAncestor, false);
        // A focused caret is shown at once and restarts its blink, replacing the flip it held.
        RearmCaret();
        CountHeldDeadlines();
        if (wasHiddenAncestor)
            InvalidateFor(static_cast<uint8_t>(Detail::Trace::FrameReason::Visibility));
    }
    FrameScheduleWake wake{};
    if (! IsScheduleSuspended())
    {
        const bool visibleStyle = (GetWindowLongPtrW(_hwnd, GWL_STYLE) & WS_VISIBLE) != 0;
        if ((_hiddenThroughAncestor || visibleStyle) && ! IsHostWindowEffectivelyVisible(_hwnd))
        {
            _motionHostUnseen = true;
            DropPendingTooltipShowWhileHidden();
            if (IsIconic(_hwnd))
                _animationSuspendedWhileHidden = true;
            else
            {
                if (! std::exchange(_hiddenThroughAncestor, true))
                {
                    RequireWholeFrame(WholeFrame::kShown);
                    PaintExtentAccess::MarkFull(*this);
                }
                const uint64_t nowMs = GetAnimationTickMs();
                const uint64_t dueMs = nowMs <= (std::numeric_limits<uint64_t>::max)() - kHiddenAncestorProbeMs ? nowMs + kHiddenAncestorProbeMs
                                                                                                                : (std::numeric_limits<uint64_t>::max)();
                wake                 = HasScheduledTicks() ? FrameScheduleWake{FrameScheduleWake::Kind::Deadline, dueMs} : FrameScheduleWake{};
            }
        }
        else
            wake = GetFrameScheduleWake();
    }
    SyncDispatcherSubscription(wake);
}

void ControlHost::SyncDispatcherSubscription(FrameScheduleWake wake) noexcept
{
    // W3.6: a paced host's every-frame requests come from its swap chain, not from the dispatcher's periodic timer; its
    // deadlines are served by those frames meanwhile. Anything else stops the pacer's every-frame work. A host driven by a
    // test's animation clock keeps the dispatcher: the test, not the display, decides when it ticks.
    // Whether the host's schedule still wants frames, read before the pacer takes the every-frame request from the dispatcher
    // below: a host animating through paced frames still presents them, so its geometry deferral waits for W8.2's interval.
    const bool presentsFrames = wake.kind != FrameScheduleWake::Kind::None;
    if (_framePacer)
    {
        if (wake.kind == FrameScheduleWake::Kind::Continuous && _framePacer->IsPaced() && ! HostPresentsNoFrame(*this) && ! _animationClockForTest.has_value())
        {
            StartPacedContinuous();
            wake = {};
        }
        else
        {
            const bool hidden = _framePacer->HasDeferred() && (IsScheduleSuspended() || ! _hwnd || ! IsHostWindowEffectivelyVisible(_hwnd));
            StopPacedContinuous(hidden);
        }
    }
    // The one place a host joins, reschedules or leaves the dispatcher (Detach also leaves it): subscribed exactly while
    // its schedule waits for something. Safe during the dispatcher's own wake, which defers adds and removals. After the
    // thread's dispatcher is destroyed (thread-local destruction) there is nothing to join or leave.
    // A host that stops presenting frames, however (every way of holding the schedule ends here), publishes a deferred
    // geometry-only accessibility publication now instead of holding it (W8.2).
    if (! presentsFrames || HostPresentsNoFrame(*this))
        SettleAccessibilityGeometry(*this, GetAnimationTickMs(), true);
    auto* const instance = Ui::AnimationDispatcher::TryGetInstance();
    if (! instance)
    {
        _animationSubscriptionId = 0u;
        _dispatcherWakeKind      = FrameScheduleWake::Kind::None;
        return;
    }
    auto& dispatcher = *instance;
    if (_animationSubscriptionId != 0u && ! dispatcher.IsSubscribed(_animationSubscriptionId))
        _animationSubscriptionId = 0u;
    if (wake.kind == FrameScheduleWake::Kind::None)
    {
        dispatcher.Unsubscribe(std::exchange(_animationSubscriptionId, 0u));
        _dispatcherWakeKind = wake.kind;
        return;
    }
    if (_animationSubscriptionId == 0u)
        _animationSubscriptionId = dispatcher.SubscribeSchedule(&FrameScheduleAccess::Wake, this, FrameScheduleAccess::ToDispatcher(wake));
    else
        dispatcher.Reschedule(_animationSubscriptionId, FrameScheduleAccess::ToDispatcher(wake));
    _dispatcherWakeKind = _animationSubscriptionId != 0u ? wake.kind : FrameScheduleWake::Kind::None;
}

void ControlHost::ResumeScheduleAfterShow() noexcept
{
    // Requests that came due while the host was hidden fire once now, at the first wake after the show.
    if (! IsScheduleSuspended())
    {
        // A focused caret is shown at once and restarts its blink, replacing the flip it held. A message announced this show,
        // so the wake need not resume an ancestor's hide again.
        _hiddenThroughAncestor = false;
        RearmCaret();
        CountHeldDeadlines();
    }
    OnFrameScheduleChanged();
}

void ControlHost::CountHeldDeadlines() noexcept
{
    const uint64_t nowTickMs = GetAnimationTickMs();
    for (const TickRequest& request : _tickRequests)
    {
        if (request.kind == TickRequestKind::Deadline && request.dueTickMs <= nowTickMs && ! request.lifetime.expired())
            ++Detail::Work().frame.tickHeldWhileHidden;
    }
    // A shown tooltip's hide that came due meanwhile (a pending show was dropped when the host was seen hidden).
    if (const auto deadline = _tooltipLayer.GetPendingDeadline(); deadline && ! deadline->show && deadline->dueTickMs <= nowTickMs)
        ++Detail::Work().frame.tickHeldWhileHidden;
}

// Caret clock (W3.2; Specs/Rendering/Rendering_Win32Host.md, "Caret clock").
namespace
{
constexpr UINT kDefaultCaretBlinkTimeMs = 530u;  // Windows' default when GetCaretBlinkTime fails
constexpr UINT kDefaultCaretTimeoutMs   = 5000u; // Windows' default when SPI_GETCARETTIMEOUT cannot be read

[[nodiscard]] constexpr bool CaretTimeoutApplies(UINT timeoutMs) noexcept
{
    return timeoutMs != 0u && timeoutMs != INFINITE;
}

[[nodiscard]] constexpr uint64_t SaturatingAddMs(uint64_t tickMs, uint64_t addMs) noexcept
{
    return addMs > UINT64_MAX - tickMs ? UINT64_MAX : tickMs + addMs;
}
} // namespace

void ControlHost::ReadCaretBlinkSettings() noexcept
{
    CaretClock& clock = _caretClock;
    if (clock.settingsForTest)
    {
        clock.blinkTimeMs = clock.settingsForTest->blinkTimeMs;
        clock.timeoutMs   = clock.settingsForTest->timeoutMs;
    }
    else
    {
        // Read, never written: the user's settings belong to the user.
        const UINT blinkTimeMs = GetCaretBlinkTime();
        clock.blinkTimeMs      = blinkTimeMs == 0u ? kDefaultCaretBlinkTimeMs : blinkTimeMs;
        DWORD timeoutMs        = 0u;
        clock.timeoutMs = SystemParametersInfoW(SPI_GETCARETTIMEOUT, 0u, &timeoutMs, 0u) != FALSE ? static_cast<UINT>(timeoutMs) : kDefaultCaretTimeoutMs;
    }
    clock.settingsRead = true;
}

bool ControlHost::IsCaretOwner(const Control& control) const noexcept
{
    // A destroyed owner's token has expired, so a new control at a reused address is never taken for it.
    return _caretClock.owner == &control && ! _caretClock.ownerLifetime.expired();
}

bool ControlHost::CaretBlinks() const noexcept
{
    const CaretClock& clock = _caretClock;
    return clock.editable && clock.blinkTimeMs != 0u && clock.blinkTimeMs != INFINITE && Detail::ThemeMotionPolicy(_palette).Allows(MotionClass::Loop);
}

namespace
{
// An owner with empty bounds draws no caret, so its caret holds no deadline.
[[nodiscard]] bool CaretOwnerHasArea(const Control& owner) noexcept
{
    const D2D1_RECT_F bounds = owner.GetBounds();
    return bounds.right > bounds.left && bounds.bottom > bounds.top;
}
} // namespace

bool ControlHost::IsCaretShown(const Control& control) const noexcept
{
    return ! IsCaretOwner(control) || _caretClock.visible;
}

void ControlHost::CancelAnimationDeadline(const Control& control) noexcept
{
    const size_t before = _tickRequests.size();
    std::erase_if(_tickRequests,
                  [&control](const TickRequest& request) noexcept { return request.control == &control && request.kind == TickRequestKind::Deadline; });
    if (_tickRequests.size() != before)
        OnFrameScheduleChanged();
}

void ControlHost::ArmCaret(const Control& owner) noexcept
{
    // A blinking caret sleeps until its first flip; a steady one (read-only, disabled, INFINITE, reduced motion) or one whose
    // owner has no area holds nothing.
    const CaretClock& clock = _caretClock;
    if (CaretBlinks() && CaretOwnerHasArea(owner))
        RequestAnimationAt(owner, NextCaretBlinkFlipTickMs(clock.anchorTickMs, clock.anchorTickMs, clock.blinkTimeMs));
    else
        CancelAnimationDeadline(owner);
}

void ControlHost::RestartCaret(const Control& owner, bool editable) noexcept
{
    if (_detachInProgress.load(std::memory_order_acquire) || owner.GetHost() != this)
        return;
    CaretClock& clock = _caretClock;
    if (! clock.settingsRead)
        ReadCaretBlinkSettings();
    // One caret per host. Focus that moves between two caret owners in one frame leaves the previous owner nothing armed,
    // whichever of its blur and the new owner's gain comes first.
    if (clock.owner && clock.owner != &owner && IsCaretOwner(*clock.owner) && clock.owner->GetHost() == this)
        CancelAnimationDeadline(*clock.owner);
    clock.owner         = &owner;
    clock.ownerLifetime = owner.GetLifetimeToken();
    clock.editable      = editable;
    clock.visible       = true;
    clock.anchorTickMs  = GetAnimationTickMs();
    ArmCaret(owner);
}

void ControlHost::StopCaret(const Control& owner) noexcept
{
    if (_caretClock.owner != &owner)
        return;
    _caretClock.owner = nullptr;
    _caretClock.ownerLifetime.reset();
    _caretClock.visible = true;
    CancelAnimationDeadline(owner);
}

bool ControlHost::TickCaret(const Control& owner, uint64_t nowTickMs) noexcept
{
    // A flip for a control that no longer owns the caret is not re-armed.
    if (! IsCaretOwner(owner))
        return false;
    CaretClock& clock        = _caretClock;
    const bool wasVisible    = clock.visible;
    const uint64_t elapsedMs = ElapsedTickMs(clock.anchorTickMs, nowTickMs);
    if (! CaretBlinks() || ! CaretOwnerHasArea(owner))
        clock.visible = true;
    else if (CaretTimeoutApplies(clock.timeoutMs) && elapsedMs >= clock.timeoutMs)
    {
        // The caret timeout: blinking stops with the caret shown, and nothing wakes until input restarts it.
        clock.visible = true;
    }
    else
    {
        clock.visible                 = (elapsedMs / clock.blinkTimeMs) % 2u == 0u;
        const uint64_t nextFlipTickMs = NextCaretBlinkFlipTickMs(clock.anchorTickMs, nowTickMs, clock.blinkTimeMs);
        // The last flip before the timeout shows the caret; a caret already shown at that point simply stays.
        const bool timedOut = CaretTimeoutApplies(clock.timeoutMs) && nextFlipTickMs >= SaturatingAddMs(clock.anchorTickMs, clock.timeoutMs);
        if (! timedOut || ! clock.visible)
            RequestAnimationAt(owner, nextFlipTickMs);
    }
    return clock.visible != wasVisible;
}

void ControlHost::RearmCaret() noexcept
{
    CaretClock& clock = _caretClock;
    if (! clock.owner || ! IsCaretOwner(*clock.owner) || clock.owner->GetHost() != this || ! clock.owner->HasFocus())
        return;
    const bool wasVisible = clock.visible;
    clock.visible         = true;
    clock.anchorTickMs    = GetAnimationTickMs();
    ArmCaret(*clock.owner);
    if (! wasVisible)
        Invalidate();
}

void ControlHost::OnCaretOwnerAreaChanged(const Control& control) noexcept
{
    if (IsCaretOwner(control))
        RearmCaret();
}

void ControlHost::RefreshCaretBlinkSettings() noexcept
{
    const bool wasRead     = _caretClock.settingsRead;
    const UINT blinkTimeMs = _caretClock.blinkTimeMs;
    const UINT timeoutMs   = _caretClock.timeoutMs;
    ReadCaretBlinkSettings();
    if (! wasRead || blinkTimeMs != _caretClock.blinkTimeMs || timeoutMs != _caretClock.timeoutMs)
        RearmCaret();
}

void ControlHost::RefreshUserSettings() noexcept
{
    // One entry point for WM_SETTINGCHANGE, a window host's and an embedded application's alike, so no setting the host
    // keeps can be left stale by forwarding only some of them.
    RefreshCaretBlinkSettings();
    RefreshTooltipHoverTime();
}

#if DXUI_ENABLE_DIAGNOSTICS
void ControlHost::DebugSetCaretBlinkSettingsForTest(std::optional<CaretBlinkSettingsForTest> settings) noexcept
{
    _caretClock.settingsForTest = settings;
    // Read again at the next refresh or caret start, as a real change would be.
    _caretClock.settingsRead = false;
}

bool ControlHost::DebugIsCaretClockVisibleForTest() const noexcept
{
    return _caretClock.visible;
}
#endif

void ControlHost::FollowEmbeddedApplicationClock() const noexcept
{
    // The same arithmetic as AdvanceAnimation at that tick, without a Tick, with two differences that keep a read harmless: a
    // pending baseline (after a hidden period, a zero size, a new attachment or a pause with nothing requested) is left for
    // the next advance, and a value at or below the last one seen changes nothing, so a read never moves time back.
    if (! _embeddedNowTickMs || _animationTimelineRebase)
        return;
    const uint64_t nowTickMs = _embeddedNowTickMs(_embeddedClockContext);
    if (nowTickMs <= _lastSuppliedAnimationTickMs)
        return;
    const uint64_t deltaMs       = nowTickMs - _lastSuppliedAnimationTickMs;
    const uint64_t remainingMs   = UINT64_MAX - _animationTimelineMs;
    _animationTimelineMs         = deltaMs > remainingMs ? UINT64_MAX : _animationTimelineMs + deltaMs;
    _lastSuppliedAnimationTickMs = nowTickMs;
}

#if DXUI_ENABLE_DIAGNOSTICS
namespace
{
// The animation clock of the frame the window verifier is checking on this thread (W4.9): the host, and the frame's first reading.
struct VerifiedFrameClockHold
{
    const ControlHost* host = nullptr;
    std::optional<uint64_t> tickMs;
};
thread_local VerifiedFrameClockHold t_verifiedFrameClockHold;

// Opens a hold for `host`'s verified frame and, on every exit from the scope (a return, an aborted or failed frame, an
// exception), restores the hold that was open before: a frame of another host that runs inside this one (a nested pump in a
// paint) neither reads this host's hold, which is keyed by host, nor ends it.
class VerifiedFrameClockHoldScope final
{
public:
    VerifiedFrameClockHoldScope(const ControlHost* host, bool active) noexcept : _active(active)
    {
        if (! _active)
            return;
        _previous = std::exchange(t_verifiedFrameClockHold, VerifiedFrameClockHold{.host = host});
    }
    ~VerifiedFrameClockHoldScope()
    {
        if (_active)
            t_verifiedFrameClockHold = _previous;
    }
    VerifiedFrameClockHoldScope(const VerifiedFrameClockHoldScope&)            = delete;
    VerifiedFrameClockHoldScope& operator=(const VerifiedFrameClockHoldScope&) = delete;
    VerifiedFrameClockHoldScope(VerifiedFrameClockHoldScope&&)                 = delete;
    VerifiedFrameClockHoldScope& operator=(VerifiedFrameClockHoldScope&&)      = delete;

private:
    VerifiedFrameClockHold _previous;
    bool _active = false;
};

// The extents the window verifier's reference paint drew from the animation clock, for the frame it checks on this thread
// (PaintExtentAccess::NoteTimeDependentPaint): the host, and device pixels of its view.
struct TimeDependentPaint final
{
    const ControlHost* host = nullptr;
    std::vector<RECT> rects;
};
thread_local TimeDependentPaint t_timeDependentPaint;
} // namespace

void PaintExtentAccess::NoteTimeDependentPaint(const ControlHost& host) noexcept
{
    const Control* const control = host._paintingControl;
    if (! control)
        return;
    // Only content that is animating: a control that reads the clock while it holds no request draws the same at any time, and
    // a difference there is still reported.
    bool animating = false;
    for (const auto& request : host._tickRequests)
        animating = animating || (request.control == control && ! request.lifetime.expired());
    if (! animating)
        return;
    RECT px{0, 0, static_cast<LONG>(host._widthPx), static_cast<LONG>(host._heightPx)};
    if (D2D1_RECT_F extent{}; ViewExtent(host, *control, false, extent))
    {
        const float scale  = PixelScale(host);
        const auto clampPx = [](float value, UINT limit) noexcept { return static_cast<LONG>(std::clamp(value, 0.0f, static_cast<float>(limit))); };
        px                 = RECT{clampPx(std::floor(extent.left * scale), host._widthPx),
                                  clampPx(std::floor(extent.top * scale), host._heightPx),
                                  clampPx(std::ceil(extent.right * scale), host._widthPx),
                                  clampPx(std::ceil(extent.bottom * scale), host._heightPx)};
    }
    if (px.right <= px.left || px.bottom <= px.top)
        return;
    try
    {
        t_timeDependentPaint.rects.push_back(px);
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
}
#endif

uint64_t ControlHost::GetAnimationTickMs() const noexcept
{
#if DXUI_ENABLE_DIAGNOSTICS
    // W4.9: a reference paint of the window verifier reading the clock (see PaintExtentAccess::NoteTimeDependentPaint).
    if (t_timeDependentPaint.host == this && Detail::g_paintVerificationActive) [[unlikely]]
        PaintExtentAccess::NoteTimeDependentPaint(*this);
#endif
    if (_embedded)
    {
        // A stamp taken outside an advance (input, a setter, a caret restart) is taken at the application's current time.
        // Inside a wake every Tick sees the advance's own time.
        if (! _tickWakeFrame)
            FollowEmbeddedApplicationClock();
        return _animationTimelineMs;
    }
    if (_animationClockForTest.has_value())
    {
        return *_animationClockForTest;
    }
    const auto* const dispatcher = Ui::AnimationDispatcher::TryGetInstance();
#if DXUI_ENABLE_DIAGNOSTICS
    // A frame the window verifier checks (W4.9): its first reading is kept until its reference paint is done.
    if (t_verifiedFrameClockHold.host == this) [[unlikely]]
    {
        if (! t_verifiedFrameClockHold.tickMs.has_value())
            t_verifiedFrameClockHold.tickMs = dispatcher ? dispatcher->GetCurrentTickMs() : GetTickCount64();
        return *t_verifiedFrameClockHold.tickMs;
    }
#endif
    return dispatcher ? dispatcher->GetCurrentTickMs() : GetTickCount64();
}

void ControlHost::SetDefaultButton(Button* button) noexcept
{
    if (button && _root && ! IsControlInTree(_root.get(), button))
    {
        return;
    }
    _defaultButton = button;
    Invalidate();
}

Button* ControlHost::GetDefaultButton() const noexcept
{
    return const_cast<Button*>(ResolveTreeButton(_root, _defaultButton));
}

void ControlHost::SetCancelButton(Button* button) noexcept
{
    if (button && _root && ! IsControlInTree(_root.get(), button))
    {
        return;
    }
    _cancelButton = button;
}

Button* ControlHost::GetCancelButton() const noexcept
{
    return const_cast<Button*>(ResolveTreeButton(_root, _cancelButton));
}

void ControlHost::SetOnTabBoundary(std::function<bool(bool reverse)> onTabBoundary)
{
    ReplaceControlCallback(_onTabBoundary, std::move(onTabBoundary));
}

void ControlHost::SetOnEscape(std::function<bool()> onEscape)
{
    ReplaceControlCallback(_onEscape, std::move(onEscape));
}

void ControlHost::SetOnFocusChanged(std::function<void(Control* control)> onFocusChanged)
{
    ReplaceControlCallback(_onFocusChanged, std::move(onFocusChanged));
}

void ControlHost::ResetInteractionState() noexcept
{
    ResetRootInteractionState();
    Invalidate();
}

void ControlHost::SetFocusControl(Control* control, bool transferNativeFocus) noexcept
{
    const Failure::Scope failureScope;
    if (_detachInProgress.load(std::memory_order_acquire))
        return;
    // A target this host would refuse (disabled, hidden, unfocusable or outside the tree) changes nothing, not even the
    // request revision: a blur handler that asks for one must not cancel the request it runs inside, which had already
    // cleared the old focus and would then leave nothing focused.
    if (control)
    {
        const std::weak_ptr<int> lifetime = control->GetLifetimeToken();
        Control* const live =
            _root ? RevalidateInteractiveDispatchedControl(lifetime, _root.get(), control) : (_replacingRoot || lifetime.expired() ? nullptr : control);
        if (! live || ! live->IsFocusable())
        {
            // Rejecting another unavailable target must not disturb an outer focus request. A stale current owner
            // still needs the normal focus/native-session cleanup, without starting a new focus request.
            if (control == _focusedControl)
                PruneStaleInteractionState();
            return;
        }
    }
    const uint64_t requestRevision = ++_focusRequestRevision;
    const auto isCurrentRequest    = [this, requestRevision]() noexcept
    { return _focusRequestRevision == requestRevision && ! _detachInProgress.load(std::memory_order_acquire); };
    Control* const requestedControl            = control;
    const std::weak_ptr<int> requestedLifetime = control ? control->GetLifetimeToken() : std::weak_ptr<int>{};
    CancelStaleCapture();
    if (! isCurrentRequest())
        return;
    PruneStaleInteractionState();
    if (! isCurrentRequest())
        return;
    const auto validateFocusTarget = [this](Control* candidate, const std::weak_ptr<int>& lifetime) noexcept -> Control*
    {
        Control* const liveCandidate = _root ? RevalidateInteractiveDispatchedControl(lifetime, _root.get(), candidate)
                                             : (_replacingRoot || ! candidate || lifetime.expired() ? nullptr : candidate);
        if (! liveCandidate || ! liveCandidate->IsFocusable())
        {
            return nullptr;
        }

        return liveCandidate;
    };

    control = validateFocusTarget(control, requestedLifetime);
    if (requestedControl && ! control)
    {
        return;
    }
    if (_focusedControl == control)
    {
        bool restoredFocus = false;
        if (_focusedControl && ! _focusedControl->HasFocus())
        {
            Control* const focused                   = _focusedControl;
            const std::weak_ptr<int> focusedLifetime = focused->GetLifetimeToken();
            NotifyControlFocusChanged(focused, true);
            if (! isCurrentRequest())
                return;
            _focusedControl = validateFocusTarget(focused, focusedLifetime);
            restoredFocus   = _focusedControl != nullptr;
        }
        if (_focusedControl && _focusedControl->SupportsTextInput())
        {
            ActivateTextInput(_focusedControl, transferNativeFocus);
            if (! isCurrentRequest())
                return;
        }
        // The focus stays where it was (a click on the focused control, W8.3): its record's focus is marked, as a move marks
        // the two records below, so the republish is incremental and the scroll or change the click makes is not a whole build.
        if (_focusedControl)
            NoteAccessibilityRecordChange(*_focusedControl, AccessibilityRecordAspect::Focus);
        RefreshWindowHostAccessibilitySnapshot(_hwnd, this, AccessibilityMutationKind::MarkedFocus);
        if (restoredFocus)
        {
            const AttestedInvalidation focusVisual(this);
            Invalidate();
        }
        return;
    }

    Control* const oldFocus                   = _focusedControl;
    const std::weak_ptr<int> oldFocusLifetime = oldFocus ? oldFocus->GetLifetimeToken() : std::weak_ptr<int>{};
    const bool oldFocusSupportsTextInput      = oldFocus && oldFocus->SupportsTextInput();
    if (oldFocusSupportsTextInput)
    {
        DeactivateTextInput();
        if (! isCurrentRequest())
            return;
    }
    ++_keyboardOwnerEpoch;
    _focusedControl = nullptr;
    if (oldFocus && ! oldFocusLifetime.expired() && IsControlInTree(_root.get(), oldFocus))
    {
        NotifyControlFocusChanged(oldFocus, false);
        if (! isCurrentRequest())
            return;
    }

    control         = validateFocusTarget(control, requestedLifetime);
    _focusedControl = control;
    if (_focusedControl)
    {
        Control* const focused                   = _focusedControl;
        const std::weak_ptr<int> focusedLifetime = focused->GetLifetimeToken();
        NotifyControlFocusChanged(focused, true);
        if (! isCurrentRequest())
            return;
        _focusedControl = validateFocusTarget(focused, focusedLifetime);
    }
    if (_focusedControl && _focusedControl->SupportsTextInput())
    {
        ActivateTextInput(_focusedControl, transferNativeFocus);
    }
    else if (transferNativeFocus && _hwnd && _focusedControl && IsWindowVisible(_hwnd) && _widthPx != 0u && _heightPx != 0u && GetFocus() != _hwnd)
    {
        // Hidden and suspended hosts keep logical focus without activating their HWND.
        SetFocus(_hwnd);
    }
    if (! isCurrentRequest())
        return;
    if (IsInteractionDiagnosticsEnabled(_hwnd))
    {
#ifdef _DEBUG
        const uint64_t renderCount = DebugGetRenderCount();
        const uint64_t resizeCount = DebugGetResizeCount();
#else
        const uint64_t renderCount = 0;
        const uint64_t resizeCount = 0;
#endif
        Debug::Info(L"DxUi::ControlHost: focus-change hwnd={:#x} focus={} hovered={} captured={} textInput={} size={}x{} renderCount={} resizeCount={}",
                    reinterpret_cast<uintptr_t>(_hwnd),
                    static_cast<const void*>(_focusedControl),
                    static_cast<const void*>(_hoveredControl),
                    static_cast<const void*>(_capturedControl),
                    HasActiveTextInput() ? L"true" : L"false",
                    _widthPx,
                    _heightPx,
                    renderCount,
                    resizeCount);
    }
    Debug::Perf::Emit(L"DxUi::FocusChange", L"", 0u, _focusedControl ? 1u : 0u, HasActiveTextInput() ? 1u : 0u);
    if (_onFocusChanged)
    {
        Control* const notified                   = _focusedControl;
        const std::weak_ptr<int> notifiedLifetime = notified ? notified->GetLifetimeToken() : std::weak_ptr<int>{};
        auto onFocusChanged                       = _onFocusChanged;
        static_cast<void>(TryControlCallback([&] { (*onFocusChanged)(notified); }));
        onFocusChanged.reset();
        if (! isCurrentRequest())
            return;
        // The callback may remove the control it was told about; a removed control is never published or announced.
        if (notified && _focusedControl == notified && ! IsFocusedControlStillHeld(notifiedLifetime, _root.get(), notified))
        {
            _focusedControl = nullptr;
            if (! notifiedLifetime.expired())
            {
                // A returned child remains alive, but no longer belongs to this host.
                notified->Control::OnFocusChanged(*this, false);
            }
            DeactivateTextInput();
            if (! isCurrentRequest())
                return;
        }
    }
    // The republish raises the UIA focus change for the newly focused element (see RefreshWindowHostAccessibilitySnapshot). The
    // move marks the two records whose keyboard focus changed (W8.2); anything a focus handler changed besides reports itself.
    if (oldFocus && ! oldFocusLifetime.expired())
        NoteAccessibilityRecordChange(*oldFocus, AccessibilityRecordAspect::Focus);
    if (_focusedControl)
        NoteAccessibilityRecordChange(*_focusedControl, AccessibilityRecordAspect::Focus);
    RefreshWindowHostAccessibilitySnapshot(_hwnd, this, AccessibilityMutationKind::MarkedFocus);
    const AttestedInvalidation focusVisual(this);
    Invalidate();
}

void ControlHost::NotifyControlFocusChanged(Control* control, bool focused) noexcept
{
    const Failure::Scope failureScope;
    const std::weak_ptr<int> lifetime = control->GetLifetimeToken();
    const uint64_t requestRevision    = _focusRequestRevision;
    if (! TryControlCallback([&] { control->OnFocusChanged(*this, focused); }) && IsFocusedControlStillHeld(lifetime, _root.get(), control) &&
        (focused ? requestRevision == _focusRequestRevision && _focusedControl == control
                 : requestRevision == _focusRequestRevision || _focusedControl != control))
    {
        // A failing override still acknowledges the transition, without invoking application code again.
        // A failed blur still clears an old target after a different control wins. A refocused same target is spared.
        control->Control::OnFocusChanged(*this, focused);
    }
}

Control* ControlHost::GetFocusControl() const noexcept
{
    return _focusedControl;
}

bool ControlHost::HandleMnemonic(wchar_t mnemonic) noexcept
{
    const Failure::Scope failureScope;
    if (! _root)
    {
        return false;
    }

    const wchar_t normalizedMnemonic = NormalizeMnemonicChar(mnemonic);
    if (normalizedMnemonic == L'\0')
    {
        return false;
    }

    if (Control* target = FindMnemonicControl(_root.get(), normalizedMnemonic))
    {
        SetInputModality(InputModality::Keyboard);
        // A mnemonic whose handler throws is taken, as a failed message is: it is not offered to another handler.
        bool taken = true;
        static_cast<void>(TryControlCallback([&] { taken = target->OnMnemonic(*this); }));
        if (! taken)
        {
            return false;
        }
        // A mnemonic that toggled, selected or invoked its control changes what UI Automation reads, as a handled key does.
        RefreshWindowHostAccessibilitySnapshot(_hwnd, this);
        return true;
    }

    return false;
}

void ControlHost::RecordNativeTextInputKeyToStateMetric(
    std::chrono::steady_clock::time_point inputStartedAt, const wchar_t* detail, uint64_t value0, uint64_t value1, bool armPaintMetric) noexcept
{
    Debug::Perf::Emit(L"dxui.textinput.key_to_state_us", detail, Debug::Perf::ElapsedUs(inputStartedAt), value0, value1, S_OK);
    if (! armPaintMetric || ! Debug::Perf::IsCaptureEnabled())
    {
        return;
    }

    _pendingNativeTextInputPaintMetric = PendingNativeTextInputPaintMetric{inputStartedAt, detail ? detail : L"", value0, value1};
}

void ControlHost::EmitPendingNativeTextInputPaintMetric(HRESULT hr) noexcept
{
    if (! _pendingNativeTextInputPaintMetric.has_value())
    {
        return;
    }

    const PendingNativeTextInputPaintMetric metric = _pendingNativeTextInputPaintMetric.value();
    _pendingNativeTextInputPaintMetric.reset();
    Debug::Perf::Emit(L"dxui.textinput.key_to_paint_us",
                      metric.detail ? metric.detail : L"",
                      Debug::Perf::ElapsedUs(metric.inputStartedAt),
                      metric.value0,
                      metric.value1,
                      hr);
}

bool ControlHost::RouteFocusedCharInput(wchar_t ch, UINT modifiers, const wchar_t* perfDetail) noexcept
{
    if (! _focusedControl)
    {
        return false;
    }

    Control* const charTarget                   = _focusedControl;
    const std::weak_ptr<int> charTargetLifetime = charTarget->GetLifetimeToken();
    const auto inputStartedAt                   = std::chrono::steady_clock::now();
    // A character whose handler throws is taken, as a failed message is: it does not reach DefWindowProc.
    bool controlHandled                   = true;
    const uint64_t synchronizationsBefore = _nativeTextInputEventCounters.synchronizationCount;
    static_cast<void>(TryControlCallback([&] { controlHandled = charTarget->OnChar(*this, ch, modifiers); }));
    Control* const liveCharTarget = RevalidateInteractiveDispatchedControl(charTargetLifetime, _root.get(), charTarget);
    if (! liveCharTarget && charTarget == _focusedControl)
    {
        PruneStaleInteractionState();
    }
    if (controlHandled && liveCharTarget && liveCharTarget == _focusedControl && liveCharTarget->SupportsTextInput())
    {
        // Once per input event: a control that already synchronized the state it now shows is not synchronized again.
        SyncNativeTextInputAfterDispatch(liveCharTarget, synchronizationsBefore);
        RecordNativeTextInputKeyToStateMetric(inputStartedAt, perfDetail, static_cast<uint64_t>(ch), modifiers);
    }
    return controlHandled;
}

bool ControlHost::HandleTabNavigation(bool reverse) noexcept
{
    const Failure::Scope failureScope;
    if (! _root)
    {
        return false;
    }

    const FocusAdvanceResult next = FindAdjacentFocusable(_root.get(), _focusedControl, reverse);
    Debug::Perf::Emit(L"dxui.focus.tab_navigation",
                      L"",
                      reverse ? 1u : 0u,
                      next.currentIndex == std::numeric_limits<size_t>::max() ? UINT64_MAX : static_cast<uint64_t>(next.currentIndex),
                      next.nextIndex == std::numeric_limits<size_t>::max() ? UINT64_MAX : static_cast<uint64_t>(next.nextIndex),
                      S_OK);
    if (next.wrapped && _focusedControl && _onTabBoundary)
    {
        const std::weak_ptr<int> nextLifetime = next.control ? next.control->GetLifetimeToken() : std::weak_ptr<int>{};
        auto onTabBoundary                    = _onTabBoundary;
        // Application code inside a noexcept path: a boundary callback that throws handles nothing, and Tab wraps.
        bool handled = false;
        static_cast<void>(TryControlCallback([&] { handled = (*onTabBoundary)(reverse); }));
        onTabBoundary.reset();
        if (handled)
        {
            return true;
        }
        if (next.control && ! RevalidateInteractiveDispatchedControl(nextLifetime, _root.get(), next.control))
        {
            return true;
        }
    }

    SetFocusControl(next.control);
    return true;
}

void ControlHost::CaptureMouse(Control* control) noexcept
{
    if (control && _root && ! IsControlInTree(_root.get(), control))
    {
        return;
    }
    // A secondary touch or pen contact's capture is its own slot (W5.8): Windows already delivers its messages here, and the
    // host's capture and the window's mouse capture belong to the mouse and the primary contact.
    if (_contactCaptureScope.id != 0u)
    {
        if (auto* const contact = _pointerContacts ? _pointerContacts->Find(_contactCaptureScope) : nullptr)
        {
            contact->captured         = control;
            contact->capturedLifetime = control ? control->GetLifetimeToken() : std::weak_ptr<int>{};
            contact->capturedBounds   = control ? control->GetBounds() : D2D1_RECT_F{};
        }
        return;
    }
    ++_captureRequestRevision;
    _capturedControl = control;
    _capturedBounds  = control ? control->GetBounds() : D2D1_RECT_F{};
    // Some controls capture during their own mouse-down handling; avoid a
    // redundant SetCapture that can immediately re-enter capture-lost cleanup.
    if (_hwnd && GetCapture() != _hwnd)
    {
        SetCapture(_hwnd);
    }
    if (IsInteractionDiagnosticsEnabled(_hwnd))
    {
        Debug::Info(L"DxUi::ControlHost: capture hwnd={:#x} target={} focus={} textInput={}",
                    reinterpret_cast<uintptr_t>(_hwnd),
                    static_cast<const void*>(_capturedControl),
                    static_cast<const void*>(_focusedControl),
                    HasActiveTextInput() ? L"true" : L"false");
    }
}

Control* ControlHost::GetCapturedControl() const noexcept
{
    // While the host calls a secondary contact's control, that contact's slot (nothing once the contact has ended).
    if (_contactCaptureScope.id != 0u)
    {
        const auto* const contact = _pointerContacts ? _pointerContacts->Find(_contactCaptureScope) : nullptr;
        return contact ? contact->LiveCaptured() : nullptr;
    }
    return _capturedControl;
}

void ControlHost::ReleaseMouseCapture() noexcept
{
    if (_contactCaptureScope.id != 0u)
    {
        if (auto* const contact = _pointerContacts ? _pointerContacts->Find(_contactCaptureScope) : nullptr)
        {
            contact->captured = nullptr;
            contact->capturedLifetime.reset();
        }
        return;
    }
    ++_captureRequestRevision;
    _capturedControl = nullptr;
    if (_hwnd && GetCapture() == _hwnd)
    {
        ReleaseCapture();
    }
    if (IsInteractionDiagnosticsEnabled(_hwnd))
    {
        Debug::Info(L"DxUi::ControlHost: release-capture hwnd={:#x} focus={} hovered={} textInput={}",
                    reinterpret_cast<uintptr_t>(_hwnd),
                    static_cast<const void*>(_focusedControl),
                    static_cast<const void*>(_hoveredControl),
                    HasActiveTextInput() ? L"true" : L"false");
    }
}

void ControlHost::ClearPendingPointerDoubleClick() noexcept
{
    _pendingPointerDoubleClick = {};
}

bool ControlHost::ShouldTreatButtonDownAsDoubleClick(Control* target, UINT buttonDownMessage, LPARAM lp) const noexcept
{
    if (! target || ! IsPointerButtonDownMessage(buttonDownMessage))
    {
        return false;
    }

    const auto& candidate = _pendingPointerDoubleClick;
    if (! candidate.target || candidate.target != target || candidate.downMessage != buttonDownMessage || candidate.tickMs == 0u)
    {
        return false;
    }

    const uint64_t nowTickMs = GetTickCount64();
    if (nowTickMs - candidate.tickMs > static_cast<uint64_t>(GetDoubleClickTime()))
    {
        return false;
    }

    const POINT pointPx{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    return IsWithinSystemDoubleClickBounds(candidate.pointPx, pointPx);
}

void ControlHost::RememberPointerButtonDown(Control* target, UINT buttonDownMessage, LPARAM lp) noexcept
{
    if (! target || ! IsPointerButtonDownMessage(buttonDownMessage))
    {
        ClearPendingPointerDoubleClick();
        return;
    }

    _pendingPointerDoubleClick.target      = target;
    _pendingPointerDoubleClick.downMessage = buttonDownMessage;
    _pendingPointerDoubleClick.pointPx     = POINT{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    _pendingPointerDoubleClick.tickMs      = GetTickCount64();
    _pendingPointerDoubleClick.doubleClick = false;
    if (_pointerContacts)
        _pointerContacts->doubleClickOwnerId = _pointerDetails.id; // W5.8: the pointer whose click this is
}

bool ControlHost::ShouldTreatPointerDownAsDoubleClick(Control* target, D2D1_POINT_2F pointDip) const noexcept
{
    if (! target)
    {
        return false;
    }

    const auto& candidate = _pendingPointerDoubleClick;
    if (! candidate.target || candidate.target != target || candidate.tickMs == 0u)
    {
        return false;
    }

    if (GetTickCount64() - candidate.tickMs > static_cast<uint64_t>(GetDoubleClickTime()))
    {
        return false;
    }

    const float slopPx = (std::max)(static_cast<float>(GetSystemMetrics(SM_CXDOUBLECLK) / 2), DipsToPixels(16.0f));
    const float dx     = DipsToPixels(pointDip.x) - static_cast<float>(candidate.pointPx.x);
    const float dy     = DipsToPixels(pointDip.y) - static_cast<float>(candidate.pointPx.y);
    return std::abs(dx) <= slopPx && std::abs(dy) <= slopPx;
}

void ControlHost::RememberPointerDownDip(Control* target, D2D1_POINT_2F pointDip) noexcept
{
    if (! target)
    {
        ClearPendingPointerDoubleClick();
        return;
    }

    _pendingPointerDoubleClick.target      = target;
    _pendingPointerDoubleClick.downMessage = WM_LBUTTONDOWN;
    _pendingPointerDoubleClick.pointPx =
        POINT{static_cast<LONG>(std::lround(DipsToPixels(pointDip.x))), static_cast<LONG>(std::lround(DipsToPixels(pointDip.y)))};
    _pendingPointerDoubleClick.tickMs      = GetTickCount64();
    _pendingPointerDoubleClick.doubleClick = false;
    if (_pointerContacts)
        _pointerContacts->doubleClickOwnerId = _pointerDetails.id; // W5.8: the pointer whose click this is
}

HWND ControlHost::GetHwnd() const noexcept
{
    return _hwnd;
}

D2D1_RECT_F ControlHost::GetClientBoundsDip() const noexcept
{
    return D2D1::RectF(0.0f, 0.0f, PixelsToDip(static_cast<float>(_widthPx)), PixelsToDip(static_cast<float>(_heightPx)));
}

float ControlHost::GetDpi() const noexcept
{
    return static_cast<float>(_dpi == 0 ? USER_DEFAULT_SCREEN_DPI : _dpi);
}

float ControlHost::GetPaintScale() const noexcept
{
    return PaintExtentAccess::PixelScale(*this);
}

float ControlHost::PixelsToDip(float pixels) const noexcept
{
    return (pixels * USER_DEFAULT_SCREEN_DPI) / GetDpi();
}

float ControlHost::DipsToPixels(float dips) const noexcept
{
    return (dips * GetDpi()) / USER_DEFAULT_SCREEN_DPI;
}

PointDip ControlHost::PixelsToDipPoint(POINT pointPx) const noexcept
{
    return MakePointDip(PixelsToDip(static_cast<float>(pointPx.x)), PixelsToDip(static_cast<float>(pointPx.y)));
}

std::optional<PointDip> ControlHost::ScreenPointToDipPoint(POINT screenPointPx) const noexcept
{
    if (! _hwnd || IsWindow(_hwnd) == FALSE)
    {
        return std::nullopt;
    }

    POINT clientPointPx = screenPointPx;
    if (ScreenToClient(_hwnd, &clientPointPx) == FALSE)
    {
        return std::nullopt;
    }

    return PixelsToDipPoint(clientPointPx);
}

POINT ControlHost::DipPointToScreenPoint(D2D1_POINT_2F pointDip) const noexcept
{
    POINT pointPx{static_cast<LONG>(std::lround(DipsToPixels(pointDip.x))), static_cast<LONG>(std::lround(DipsToPixels(pointDip.y)))};
    if (_hwnd)
    {
        ClientToScreen(_hwnd, &pointPx);
    }
    return pointPx;
}

PointerDevice PointerDeviceFromMessageExtraInfo(LPARAM extraInfo) noexcept
{
    // MI_WP_SIGNATURE under SIGNATURE_MASK ("System Events and Mouse Messages"); the touch bit tells touch from pen.
    constexpr ULONG_PTR kSignatureMask       = 0xFFFFFF00u;
    constexpr ULONG_PTR kPenOrTouchSignature = 0xFF515700u;
    constexpr ULONG_PTR kTouchBit            = 0x80u;
    const auto info                          = static_cast<ULONG_PTR>(extraInfo);
    if ((info & kSignatureMask) != kPenOrTouchSignature)
    {
        return PointerDevice::Mouse;
    }
    return (info & kTouchBit) != 0u ? PointerDevice::Touch : PointerDevice::Pen;
}

InputModality ControlHost::GetInputModality() const noexcept
{
    return _inputModality;
}

PointerDevice ControlHost::GetPointerDevice() const noexcept
{
    return _pointerDetails.device;
}

const PointerDetails& ControlHost::GetPointerDetails() const noexcept
{
    return _pointerDetails;
}

bool ControlHost::IsKeyboardFocusVisible() const noexcept
{
    return _inputModality == InputModality::Keyboard;
}

ID2D1DeviceContext* ControlHost::GetDeviceContext() const noexcept
{
    return _d2dContext.get();
}

IDWriteFactory* ControlHost::GetWriteFactory() const noexcept
{
    if (! _dwriteFactory)
    {
        if (! EnsureDeviceIndependentResources())
        {
            return nullptr;
        }
    }
    return _dwriteFactory.get();
}

uint64_t ControlHost::GetTypographyRevision() const noexcept
{
    return _typographyRevision;
}
uint64_t ControlHost::GetResourceGeneration() const noexcept
{
    return _resourceGeneration;
}
bool ControlHost::HasPendingContentPreparation() const noexcept
{
    return _pendingStages.content || _contentPreparationWaiting || _preparedContentResources != GetResourceGeneration() ||
           _preparedContentTypography != GetTypographyRevision();
}

uint64_t ControlHost::GetInteractionRevision() const noexcept
{
    return _interactionRevision;
}
bool ControlHost::PreviewFileDrop(D2D1_POINT_2F point) noexcept
try
{
    if (_attachmentOwnerThreadId != GetCurrentThreadId() || (! _hwnd && ! _embedded) || _capturedControl || HasPendingContentPreparation() ||
        _imeSession.composing || _imeSession.tsfComposing || _imeSession.compositionStartIndex || _imeSession.compositionEndIndex)
        return false;
    const auto bounds = GetClientBoundsDip();
    if (! std::isfinite(point.x) || ! std::isfinite(point.y) || point.x < bounds.left || point.x >= bounds.right || point.y < bounds.top ||
        point.y >= bounds.bottom)
        return false;
    auto* editor = dynamic_cast<RichTextEditor*>(HitTestControlUncached(point));
    return editor && editor->FileDropCaret(*this, point).has_value();
}
catch (const std::bad_alloc&)
{
    Failure::FailAllocation();
}
catch (const std::exception&)
{
    Failure::FailUnexpected();
}
bool ControlHost::CommitFileDrop(D2D1_POINT_2F point, IDataObject& dataObject, bool (*validate)(void*) noexcept, void* context) noexcept
{
    return CommitFileDropCore(point, dataObject, validate, context);
}
bool ControlHost::CommitFileDropCore(D2D1_POINT_2F point, IDataObject& dataObject, bool (*validate)(void*) noexcept, void* context) noexcept
try
{
    if (! PreviewFileDrop(point))
        return false;
    if (! _fileDropState)
        _fileDropState = std::make_shared<FileDropState>();
    const auto state = _fileDropState;
    if (! state->live || state->busy)
        return false;
    state->busy       = true;
    const auto finish = wil::scope_exit([state] noexcept { state->busy = false; });
    auto* root        = _root.get();
    if (! root)
        return false;
    const auto rootLifetime = root->GetLifetimeToken();
    auto* editor            = dynamic_cast<RichTextEditor*>(HitTestControlUncached(point));
    if (! editor)
        return false;
    const auto editorLifetime = editor->GetLifetimeToken();
    const auto caret          = editor->FileDropCaret(*this, point);
    if (! caret)
        return false;
    const auto source      = editor->Snapshot();
    const auto revision    = editor->Revision();
    const auto selection   = editor->GetSelection();
    const auto epoch       = editor->FileDropEpoch();
    const auto interaction = _interactionRevision;
    TextClipboardContent content;
    if (ReadDataObjectFilePaths(&dataObject, content) != S_OK || ! state->live || rootLifetime.expired() || editorLifetime.expired())
        return false;
    if (_root.get() != root || _interactionRevision != interaction || editor->GetHost() != this || editor->Revision() != revision ||
        ! editor->Snapshot().IsSameRevision(source) || editor->GetSelection() != selection || editor->FileDropEpoch() != epoch)
        return false;
    if (! PreviewFileDrop(point) || ! state->live || rootLifetime.expired() || editorLifetime.expired() || (validate && ! validate(context)))
        return false;
    if (! state->live || rootLifetime.expired() || editorLifetime.expired() || _root.get() != root || _interactionRevision != interaction ||
        editor->GetHost() != this || editor->Revision() != revision || editor->GetSelection() != selection || editor->FileDropEpoch() != epoch)
        return false;
    if (HitTestControlUncached(point) != editor || ! state->live || rootLifetime.expired() || editorLifetime.expired() || _interactionRevision != interaction ||
        editor->FileDropEpoch() != epoch || editor->Revision() != revision)
        return false;
    const auto currentCaret = editor->FileDropCaret(*this, point);
    if (! currentCaret || *currentCaret != *caret)
        return false;
    return editor->CommitFileDrop(*caret, content);
}
catch (const std::bad_alloc&)
{
    Failure::FailAllocation();
}
catch (const std::exception&)
{
    Failure::FailUnexpected();
}

IDWriteTextFormat* ControlHost::GetTextFormat(FontRole role) const noexcept
{
    if ((! _dwriteFactory || ! _bodyTextFormat || ! _bodyStrongTextFormat || ! _bodyLargeTextFormat || ! _listItemTextFormat || ! _titleTextFormat ||
         ! _subtitleTextFormat || ! _titleLargeTextFormat || ! _displayTextFormat || ! _headerTextFormat || ! _smallTextFormat || ! _monoTextFormat ||
         (_fluentIconFontAvailable && (! _iconTextFormat || ! _heroIconTextFormat || ! _iconLargeTextFormat))))
    {
        if (! EnsureDeviceIndependentResources())
        {
            return nullptr;
        }
    }

    switch (role)
    {
        case FontRole::BodyStrong: return _bodyStrongTextFormat.get();
        case FontRole::BodyLarge: return _bodyLargeTextFormat.get();
        case FontRole::ListItem: return _listItemTextFormat.get();
        case FontRole::Title: return _titleTextFormat.get();
        case FontRole::Subtitle: return _subtitleTextFormat.get();
        case FontRole::TitleLarge: return _titleLargeTextFormat.get();
        case FontRole::Display: return _displayTextFormat.get();
        case FontRole::Header: return _headerTextFormat.get();
        case FontRole::Small: return _smallTextFormat.get();
        case FontRole::Icon: return _iconTextFormat ? _iconTextFormat.get() : _smallTextFormat.get();
        case FontRole::HeroIcon: return _heroIconTextFormat ? _heroIconTextFormat.get() : (_iconTextFormat ? _iconTextFormat.get() : _smallTextFormat.get());
        case FontRole::IconLarge: return _iconLargeTextFormat ? _iconLargeTextFormat.get() : (_iconTextFormat ? _iconTextFormat.get() : _smallTextFormat.get());
        case FontRole::Monospace: return _monoTextFormat.get();
        case FontRole::Body:
        default: return _bodyTextFormat.get();
    }
}

IDWriteTextFormat* ControlHost::GetTextFormat(FontRole role,
                                              DWRITE_TEXT_ALIGNMENT alignment,
                                              DWRITE_PARAGRAPH_ALIGNMENT paragraphAlignment,
                                              bool wrap,
                                              DWRITE_READING_DIRECTION readingDirection) const noexcept
{
    if (! _dwriteFactory)
    {
        if (! EnsureDeviceIndependentResources())
        {
            return nullptr;
        }
    }

    const uint64_t key = PackTextFormatKey(role, alignment, paragraphAlignment, wrap, readingDirection);
    const auto it      = _configuredTextFormats.find(key);
    if (it != _configuredTextFormats.end())
    {
        it->second.lastUse = _paintFrame;
        return it->second.format.get();
    }

    if ((role == FontRole::Icon || role == FontRole::HeroIcon || role == FontRole::IconLarge) && ! HasFluentIconFont())
    {
        return GetTextFormat(FontRole::Small, alignment, paragraphAlignment, wrap, readingDirection);
    }

    if (! _dwriteFactory)
    {
        return GetTextFormat(role);
    }

    const Typography::Spec spec = Typography::GetSpec(role);
    wil::com_ptr<IDWriteTextFormat> format;
    const HRESULT hrCreate = CountedCreateTypographyTextFormat(_dwriteFactory.get(), spec, format.addressof());
    if (FAILED(hrCreate) || ! format)
    {
        Debug::Warning(L"DxUi::ControlHost: CreateTextFormat failed for configured font role {}: 0x{:08X}", static_cast<uint32_t>(role), hrCreate);
        return GetTextFormat(role);
    }

    const HRESULT hrAlignment        = format->SetTextAlignment(alignment);
    const HRESULT hrParagraph        = format->SetParagraphAlignment(paragraphAlignment);
    const HRESULT hrWrapping         = format->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
    const HRESULT hrReadingDirection = format->SetReadingDirection(readingDirection);
    if (FAILED(hrAlignment) || FAILED(hrParagraph) || FAILED(hrWrapping) || FAILED(hrReadingDirection))
    {
        Debug::Warning(L"DxUi::ControlHost: failed to configure text format role {} alignment/paragraph/wrap/reading ({:08X}, {:08X}, {:08X}, {:08X})",
                       static_cast<uint32_t>(role),
                       hrAlignment,
                       hrParagraph,
                       hrWrapping,
                       hrReadingDirection);
        return GetTextFormat(role);
    }

    return _configuredTextFormats.emplace(key, ConfiguredTextFormatEntry{std::move(format), _paintFrame}).first->second.format.get();
}

IDWriteTextFormat* ControlHost::GetTextFormat(FontRole role,
                                              float fontSizeDip,
                                              DWRITE_FONT_WEIGHT fontWeight,
                                              DWRITE_TEXT_ALIGNMENT alignment,
                                              DWRITE_PARAGRAPH_ALIGNMENT paragraphAlignment,
                                              bool wrap,
                                              DWRITE_READING_DIRECTION readingDirection) const noexcept
{
    if (! std::isfinite(fontSizeDip) || fontSizeDip < 6.0f || fontSizeDip > 96.0f || fontWeight < 100 || fontWeight > 900)
        return GetTextFormat(role, alignment, paragraphAlignment, wrap, readingDirection);
    const uint64_t sizeKey          = static_cast<uint64_t>(std::lround(fontSizeDip * 64.0f));
    const Typography::Spec roleSpec = Typography::GetSpec(role);
    // The cache key and the created format use the same 1/64-DIP normalized size.
    const float normalizedSize = static_cast<float>(sizeKey) / 64.0f;
    const uint64_t customKey =
        PackTextFormatKey(role, alignment, paragraphAlignment, wrap, readingDirection) | (sizeKey << 40u) | (static_cast<uint64_t>(fontWeight) << 53u);
    const bool isIconRole         = role == FontRole::Icon || role == FontRole::HeroIcon || role == FontRole::IconLarge;
    const bool matchesRoleDefault = normalizedSize == roleSpec.sizeDip && fontWeight == roleSpec.weight;
    bool useRoleDefaultKey        = matchesRoleDefault && ! isIconRole;
    if (matchesRoleDefault && isIconRole)
    {
        // Preserve existing custom-key hits before checking optional font availability.
        if (const auto it = _configuredTextFormats.find(customKey); it != _configuredTextFormats.end())
        {
            it->second.lastUse = _paintFrame;
            return it->second.format.get();
        }
        if (! _dwriteFactory && ! EnsureDeviceIndependentResources())
            return GetTextFormat(role, alignment, paragraphAlignment, wrap, readingDirection);
        // Only canonicalize icon defaults when the configured icon family exists. Otherwise the default path
        // falls back to Small, while this explicit request keeps its existing custom creation and retry path.
        useRoleDefaultKey = HasFluentIconFont();
    }
    const uint64_t key = useRoleDefaultKey ? PackTextFormatKey(role, alignment, paragraphAlignment, wrap, readingDirection) : customKey;
    if (const auto it = _configuredTextFormats.find(key); it != _configuredTextFormats.end())
    {
        it->second.lastUse = _paintFrame;
        return it->second.format.get();
    }
    if (! _dwriteFactory && ! EnsureDeviceIndependentResources())
        return GetTextFormat(role, alignment, paragraphAlignment, wrap, readingDirection);
    Typography::Spec spec = roleSpec;
    spec.sizeDip          = normalizedSize;
    spec.weight           = fontWeight;
    wil::com_ptr<IDWriteTextFormat> format;
    const HRESULT hr = CountedCreateTypographyTextFormat(_dwriteFactory.get(), spec, format.addressof());
    if (FAILED(hr) || ! format)
        return GetTextFormat(role, alignment, paragraphAlignment, wrap, readingDirection);
    if (FAILED(format->SetTextAlignment(alignment)) || FAILED(format->SetParagraphAlignment(paragraphAlignment)) ||
        FAILED(format->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP)) ||
        FAILED(format->SetReadingDirection(readingDirection)))
        return GetTextFormat(role, alignment, paragraphAlignment, wrap, readingDirection);
    return _configuredTextFormats.emplace(key, ConfiguredTextFormatEntry{std::move(format), _paintFrame}).first->second.format.get();
}

bool ControlHost::HasFluentIconFont() const noexcept
{
    if (! _dwriteFactory || ! _fluentIconFontAvailabilityChecked)
    {
        if (! EnsureDeviceIndependentResources())
        {
            return false;
        }
    }

    return _fluentIconFontAvailable;
}

ID2D1SolidColorBrush* ControlHost::GetSolidBrush(const D2D1_COLOR_F& color) const
{
#if DXUI_ENABLE_DIAGNOSTICS
    if (_debugForceNullSolidBrushes)
    {
        return nullptr;
    }
#endif

    const uint32_t key = PackColor(color);
    // A color noted in between by the paint's noted-colors scope (W5.4) is drawn exactly, through a transition brush.
    if (_transitionBrushScopes != 0u && TransitionBrushScope::IsNoted(*this, key, color))
        return GetTransitionBrush(color, true);
    const auto it = _brushCache.find(key);
    if (it != _brushCache.end())
    {
        it->second.lastUse = _paintFrame;
        if (it->second.brush)
            return it->second.brush.get();
    }
    if (! _d2dContext)
    {
        return nullptr;
    }
    // A key draws the exact color it was first asked for with, whoever asks for it later.
    const D2D1_COLOR_F keyColor = it != _brushCache.end() ? it->second.color : color;
    // A transition in progress draws a color no keyed brush holds through the frame's next transition brush, so no brush is
    // created per animated color (TransitionBrushScope; a noted-colors scope only for the colors noted in between). Nor is a
    // key recorded for it (W5.4): an in-between color is drawn for one frame, and an entry per frame's color was an
    // allocation per animated frame and lasting cache growth. Past the pool's limit the shared fallback brush serves it,
    // counted, never a keyed entry.
    if (_transitionBrushScopes != 0u && TransitionBrushScope::TakesTransitionBrush(*this, key, color))
    {
        if (! TransitionBrushScope::SharesColors(*this))
            return GetTransitionBrush(keyColor, true);
        // W5.5: a plain scope's color that an earlier plain request of this frame took a brush for takes that brush, which
        // still holds exactly it (_sharedTransitionColors).
        for (size_t index = 0u; index < _sharedTransitionColorCount; ++index)
        {
            const SharedTransitionColor& shared = _sharedTransitionColors[index];
            if (shared.slot >= _transitionBrushesUsed || _transitionBrushes[shared.slot].get() != shared.brush)
                continue;
            const D2D1_COLOR_F held = shared.brush->GetColor();
            if (held.r == keyColor.r && held.g == keyColor.g && held.b == keyColor.b && held.a == keyColor.a)
                return shared.brush;
        }
        const size_t slot                 = _transitionBrushesUsed;
        ID2D1SolidColorBrush* const brush = GetTransitionBrush(keyColor, true);
        if (brush && _transitionBrushesUsed == slot + 1u && _sharedTransitionColorCount < kSharedTransitionColors)
            _sharedTransitionColors[_sharedTransitionColorCount++] = SharedTransitionColor{brush, slot};
        return brush;
    }

    wil::com_ptr<ID2D1SolidColorBrush> brush;
    const HRESULT hr = CountedCreateSolidColorBrush(_d2dContext, keyColor, brush.addressof());
    if (FAILED(hr) || ! brush)
    {
        if (std::ranges::find(_brushFailureLogKeys, key) == _brushFailureLogKeys.end())
        {
            _brushFailureLogKeys.push_back(key);
            Debug::Warning(L"DxUi::ControlHost: CreateSolidColorBrush failed for ARGB 0x{:08X}: 0x{:08X}", key, hr);
        }
        if (! _fallbackBrush && _d2dContext)
        {
            static_cast<void>(CountedCreateSolidColorBrush(_d2dContext, D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f), _fallbackBrush.addressof()));
        }
        if (_fallbackBrush)
        {
            _fallbackBrush->SetColor(color);
            return _fallbackBrush.get();
        }
        return nullptr;
    }
#if DXUI_ENABLE_DIAGNOSTICS
    ++_debugSolidBrushCreateCount;
#endif
    _brushCache[key] = SolidBrushEntry{brush, keyColor, _paintFrame};
    return brush.get();
}

ID2D1SolidColorBrush* ControlHost::GetTransitionBrush(const D2D1_COLOR_F& color, bool orFallback) const
{
    if (! _d2dContext)
        return nullptr;
    if (_transitionBrushesUsed < _transitionBrushes.size())
    {
        // Used by no earlier request of this frame: its last color belongs to an earlier frame, already submitted.
        ID2D1SolidColorBrush* const brush = _transitionBrushes[_transitionBrushesUsed++].get();
        brush->SetColor(color);
        ++Detail::Work().frame.brushColorReuses;
        return brush;
    }
    // The pool grows to the frame's need (W5.4: every in-between color of every control moving in the frame), once: the next
    // frames of the motion reuse it.
    if (_transitionBrushes.size() < kTransitionBrushPoolLimit)
    {
        wil::com_ptr<ID2D1SolidColorBrush> brush;
        if (SUCCEEDED(CountedCreateSolidColorBrush(_d2dContext, color, brush.addressof())) && brush)
        {
#if DXUI_ENABLE_DIAGNOSTICS
            ++_debugSolidBrushCreateCount;
#endif
            _transitionBrushes.push_back(std::move(brush));
            ++_transitionBrushesUsed;
            return _transitionBrushes.back().get();
        }
    }
    if (! orFallback)
        return nullptr;
    // One shared brush for every request past the pool's limit (or when none can be made): a degradation, counted, in which a
    // caller that fetched two before drawing draws both in the last color.
    ++Detail::Work().frame.transitionBrushFallbacks;
    if (! _fallbackBrush)
        static_cast<void>(CountedCreateSolidColorBrush(_d2dContext, color, _fallbackBrush.addressof()));
    if (_fallbackBrush)
        _fallbackBrush->SetColor(color);
    return _fallbackBrush.get();
}

void ControlHost::ReleaseBrushes() const noexcept
{
    _brushCache.clear();
    _transitionBrushes.clear();
    _transitionBrushesUsed      = 0u;
    _sharedTransitionColorCount = 0u;
}

bool ControlHost::CopyTextToClipboard(std::wstring_view text) const noexcept
{
    return SetClipboardUnicodeText(_hwnd, text);
}

std::optional<std::wstring> ControlHost::ReadTextFromClipboard() const noexcept
{
    return TryReadClipboardUnicodeText(_hwnd);
}
bool ControlHost::ReadClipboardContent(TextClipboardContent& content) const noexcept
{
    return ReadClipboardContent(content, false);
}
bool ControlHost::ReadClipboardContent(TextClipboardContent& content, bool includeHtml) const noexcept
{
    return ReadClipboardContent(content, includeHtml, false);
}
bool ControlHost::ReadClipboardContent(TextClipboardContent& content, bool includeHtml, bool includeBitmap) const noexcept
{
    return _hwnd && ReadTextClipboardContent(ActiveTextClipboard(), _hwnd, content, true, includeHtml, includeBitmap, _clipboardPreference) == S_OK;
}
void ControlHost::SetClipboardPreference(TextClipboardPreference preference) noexcept
{
    if ((preference == TextClipboardPreference::TextFirst || preference == TextClipboardPreference::ImageFirst) && preference != _clipboardPreference)
    {
        _clipboardPreference = preference;
        ++_interactionRevision;
    }
}
TextClipboardPreference ControlHost::GetClipboardPreference() const noexcept
{
    return _clipboardPreference;
}

#if DXUI_ENABLE_DIAGNOSTICS
void ControlHost::DebugSetPointerDevice(PointerDevice device) noexcept
{
    SetPointerDevice(device);
}

void ControlHost::DebugSetPointerDetails(const PointerDetails& details) noexcept
{
    SetPointerDetails(details);
}

uint64_t ControlHost::DebugGetInvalidateCount() const noexcept
{
    return _debugInvalidateCount;
}

uint64_t ControlHost::DebugGetFocusAnnouncementCount() const noexcept
{
    return _debugFocusAnnouncementCount;
}

uint64_t ControlHost::DebugGetFocusMovesLeftToSystemCount() const noexcept
{
    return _debugFocusMovesLeftToSystemCount;
}

bool ControlHost::DebugIsInFocusGainTurn() const noexcept
{
    return IsInFocusGainTurn();
}

uint64_t ControlHost::DebugGetReactivationAnnouncementCount() const noexcept
{
    return _debugReactivationAnnouncementCount;
}

UINT ControlHost::DebugGetModifierState() const noexcept
{
    return _modifierState;
}

void DebugClearClipboardFallbackText() noexcept
{
    const std::lock_guard lock(GetClipboardFallbackMutex());
    GetClipboardFallbackTextStorage().reset();
}

bool DebugSetClipboardFallbackText(std::wstring_view text) noexcept
{
    const std::lock_guard lock(GetClipboardFallbackMutex());
    GetClipboardFallbackTextStorage() = std::wstring(text);
    return true;
}

std::optional<std::wstring> DebugReadClipboardFallbackText() noexcept
{
    const std::lock_guard lock(GetClipboardFallbackMutex());
    return GetClipboardFallbackTextStorage();
}

bool DebugWriteClipboardUnicodeText(HWND ownerWindow, std::wstring_view text) noexcept
{
    return SetClipboardUnicodeText(ownerWindow, text);
}

uint64_t ControlHost::DebugGetRenderCount() const noexcept
{
    return _debugRenderCount;
}

uint64_t ControlHost::DebugGetResizeCount() const noexcept
{
    return _debugResizeCount;
}

uint64_t ControlHost::DebugGetResizeFailureCount() const noexcept
{
    return _debugResizeFailureCount;
}

uint64_t ControlHost::DebugGetSwapChainPrepareD2DFlushFailureCount() const noexcept
{
    return _debugSwapChainPrepareD2DFlushFailureCount;
}

uint64_t ControlHost::DebugGetPresentFailureCount() const noexcept
{
    return _debugPresentFailureCount;
}

uint64_t ControlHost::DebugGetFullPresentAttemptCount() const noexcept
{
    return _debugFullPresentAttemptCount;
}

uint64_t ControlHost::DebugGetPartialPresentAttemptCount() const noexcept
{
    return _debugPartialPresentAttemptCount;
}

uint64_t ControlHost::DebugGetInitialRootChildBatchFlushCount() const noexcept
{
    return _debugInitialRootChildBatchFlushCount;
}

void ControlHost::DebugSetNextInitialRootChildBatchFlushResultForTest(const HRESULT result) noexcept
{
    _debugNextInitialRootChildBatchFlushResult = FAILED(result) ? result : S_OK;
}

void ControlHost::DebugSetNextInitialRootChildBatchEndDrawResultForTest(const HRESULT result) noexcept
{
    _debugNextInitialRootChildBatchEndDrawResult = FAILED(result) ? result : S_OK;
}

HRESULT ControlHost::DebugGetLastPresentResult() const noexcept
{
    return _debugLastPresentResult;
}

void ControlHost::DebugRenderDirtyRectForTest(const RECT& dirtyRectPx) noexcept
{
    if (_hwnd)
    {
        // W3.7: a render whose caller reads the result shows the latest pointer position.
        FlushPendingPointerMove();
        // The test reads what this render presented: a bounded wait for a credit (W3.6).
        const RenderPresentMode previousMode = std::exchange(_renderPresentMode, RenderPresentMode::WaitForCredit);
        const auto restoreMode               = wil::scope_exit([&]() noexcept { _renderPresentMode = previousMode; });
        Render(&dirtyRectPx);
    }
}

bool ControlHost::DebugRenderDirtyRectForTest(const RECT& dirtyRectPx, WindowHostBitmapCapture& prePresentBackBuffer) noexcept
{
    prePresentBackBuffer = {};
    if (! _hwnd)
        return false;
    FlushPendingPointerMove(); // W3.7, as above
    if (! _hwnd)
        return false;
    const RenderPresentMode previousMode = std::exchange(_renderPresentMode, RenderPresentMode::WaitForCredit);
    const auto restoreMode               = wil::scope_exit([&]() noexcept { _renderPresentMode = previousMode; });
    Render(&dirtyRectPx, &prePresentBackBuffer);
    return prePresentBackBuffer.widthPx > 0u && prePresentBackBuffer.heightPx > 0u && ! prePresentBackBuffer.bgraPixels.empty();
}

bool ControlHost::DebugHasActiveAnimationSubscription() const noexcept
{
    // Whether the dispatcher will wake this host: it holds a subscription that waits for something. A host without a
    // window has no dispatcher: whether its schedule waits for something.
    if (! _hwnd)
        return ! _embedded && ! IsScheduleSuspended() && HasScheduledTicks();
    // A paced host (W3.6) takes its every-frame wakes from its swap chain instead.
    if (_framePacer && _framePacer->continuous)
        return true;
    return _animationSubscriptionId != 0u && _dispatcherWakeKind != FrameScheduleWake::Kind::None;
}

namespace
{
// Defined with the frame pacing code below.
[[nodiscard]] bool RestoreDeferredPaintWake(Detail::FramePacer& pacer) noexcept;
void CheckFramePacerInvariant(const Detail::FramePacer& pacer) noexcept;
} // namespace

ControlHost::DebugFramePacerState ControlHost::DebugGetFramePacerStateForTest() const noexcept
{
    DebugFramePacerState state{};
    if (! _framePacer)
        return state;
    state.paced              = _framePacer->IsPaced();
    state.credit             = _framePacer->HasCredit();
    state.waitArmed          = _framePacer->IsWaitArmed();
    state.continuous         = _framePacer->continuous;
    state.deferred           = _framePacer->HasDeferred();
    state.skipTimerArmed     = _framePacer->skipTimerId != 0u;
    state.armedRequest       = _framePacer->ArmedRequestForTest();
    state.pointerMovePending = _framePacer->pointerMovePending;
    return state;
}

void ControlHost::DebugSetFramePacerWaitableForTest(HANDLE waitable, DWORD waitTimeoutMs) noexcept
{
    if (! _framePacer)
        return;
    const uint64_t attachment = _nativeAttachmentRevision;
    const uint64_t chain      = _framePacer->ChainGeneration();
    // W3.7: the wait a pending move relies on is about to be replaced: the move is dispatched first.
    FlushPendingPointerMove();
    if (_nativeAttachmentRevision != attachment || ! _framePacer || _framePacer->ChainGeneration() != chain)
        return;
    const bool wasContinuous = _framePacer->continuous;
    StopPacedContinuous(true);
    _framePacer->ReplaceWaitableForTest(waitable);
    _framePacer->SetWaitTimeoutForTest(waitTimeoutMs);
    if (wasContinuous)
        OnFrameScheduleChanged();
    CheckFramePacerInvariant(*_framePacer);
}

void ControlHost::DebugSetCompositorStatsForTest(std::optional<CompositorStatsForTest> stats) noexcept
{
    _debugCompositorStatsSet    = stats.has_value();
    _debugCompositorStatsResult = stats ? stats->result : S_OK;
    _debugCompositorTargetQpc   = stats ? stats->targetQpc : 0u;
    _debugCompositorPeriodQpc   = stats ? stats->periodQpc : 0u;
}

bool ControlHost::DebugWaitForFrameCreditForTest(DWORD timeoutMs) noexcept
{
    if (! _framePacer || ! _framePacer->IsPaced())
        return true;
    const bool credit = _framePacer->AcquireWithin(timeoutMs);
    // Taking the credit cancelled the wait a deferred paint relied on: give it its wake back (the pacer's invariant).
    if (RestoreDeferredPaintWake(*_framePacer))
        InvalidatePaintRegion();
    // W3.7: a pending pointer move is dispatched once the credit is held, as one arriving now would be; without a credit its
    // wait is armed again.
    if (credit)
        FlushPendingPointerMove();
    else
        EnsurePendingPointerMoveWake();
    if (_framePacer)
        CheckFramePacerInvariant(*_framePacer);
    return credit;
}

SIZE ControlHost::DebugGetSwapChainSizeForTest() const noexcept
{
    return _swapChain ? SIZE{static_cast<LONG>(_swapChainWidthPx), static_cast<LONG>(_swapChainHeightPx)} : SIZE{};
}

bool ControlHost::DebugGetPresentStatisticsForTest(UINT& lastPresentCount, DXGI_FRAME_STATISTICS& displayed) const noexcept
{
    lastPresentCount = 0u;
    displayed        = {};
    return _swapChain && SUCCEEDED(_swapChain->GetLastPresentCount(&lastPresentCount)) && SUCCEEDED(_swapChain->GetFrameStatistics(&displayed));
}

void ControlHost::DebugPostPacedFrameForTest(uint64_t request) noexcept
{
    if (_hwnd)
        static_cast<void>(PostMessagePayload<Detail::PacedFramePost>(
            _hwnd, WndMsg::WindowHostPacedFrame().value, static_cast<WPARAM>(request), std::unique_ptr<Detail::PacedFramePost>{}));
}

bool ControlHost::DebugAnimationTickForTest(uint64_t nowTickMs) noexcept
{
    // The dispatcher's wake, driven by a test clock. It never touches the subscription: OnFrameScheduleChanged tells the
    // dispatcher what the schedule needs afterwards, so the host and the dispatcher cannot disagree.
    if (_embedded)
    {
        if (! RunScheduledTicks(nowTickMs))
            return false;
        _embeddedPublishedWake = GetFrameScheduleWake();
        return _embeddedPublishedWake.kind != FrameScheduleWake::Kind::None;
    }
    bool hostGone                   = false;
    const auto presentationRevision = _nativePresentationRevision;
    static_cast<void>(OnScheduledWake(nowTickMs, &hostGone));
    if (hostGone)
        return false;
    OnFrameScheduleChanged();
    // A wake that a presentation change interrupted reports false; what it had not done waits in the schedule.
    return _nativePresentationRevision == presentationRevision && ! IsScheduleSuspended() && HasScheduledTicks();
}

ControlHost::DebugFrameScheduleWake ControlHost::DebugGetFrameScheduleWakeForTest() const noexcept
{
    const FrameScheduleWake wake = IsScheduleSuspended() ? FrameScheduleWake{} : GetFrameScheduleWake();
    return {static_cast<uint8_t>(wake.kind), wake.dueTickMs};
}

size_t ControlHost::DebugGetTickRequestCountForTest() const noexcept
{
    return _tickRequests.size() + (_tickTreeRequested ? 1u : 0u) + (GetTooltipWakeDueTickMs().has_value() ? 1u : 0u) + (_tooltipLayer.IsFading() ? 1u : 0u);
}

bool ControlHost::DebugScheduleHoldsControlForTest(const void* controlAddress) const noexcept
{
    for (const TickRequest& request : _tickRequests)
        if (request.control == controlAddress)
            return true;
    for (const TickRequest& due : _tickDue)
        if (due.control == controlAddress)
            return true;
    return false;
}

void ControlHost::DebugSetAnimationClockForTest(std::optional<uint64_t> nowTickMs) noexcept
{
    if (_embedded)
    {
        if (nowTickMs.has_value())
        {
            _animationTimelineMs     = *nowTickMs;
            _animationTimelineRebase = true;
        }
        return;
    }
    _animationClockForTest = nowTickMs;
}

void ControlHost::DebugSetAnimationClockOwnsWakesForTest(bool owns) noexcept
{
    _animationClockOwnsWakesForTest = owns;
}

IRawElementProviderFragmentRoot* ControlHost::DebugCreateAccessibilityProvider() const noexcept
{
    return _hwnd ? CreateWindowHostAccessibilityProvider(_hwnd) : nullptr;
}

void ControlHost::DebugSetNextSizeResourceFailureForTest(unsigned stage, HRESULT failure) noexcept
{
    _debugSizeResourceFailureStage = stage;
    _debugSizeResourceFailure      = failure;
}

void ControlHost::DebugSetRecoveryRetryClockForTest(std::optional<uint64_t> nowTickMs) noexcept
{
    // A retry armed on one clock is not carried to the other.
    CancelRecoveryRetry();
    _debugRecoveryRetryClockMs = nowTickMs;
    _debugRecoveryRetryDueMs   = 0u;
}

void ControlHost::DebugAdvanceRecoveryRetryClockForTest(uint64_t elapsedMs) noexcept
{
    if (! _debugRecoveryRetryClockMs.has_value())
        return;
    *_debugRecoveryRetryClockMs = SaturatingAddMs(*_debugRecoveryRetryClockMs, elapsedMs);
    if (_recoveryRetryArmedDelayMs != 0u && *_debugRecoveryRetryClockMs >= _debugRecoveryRetryDueMs)
        OnRecoveryRetryDue();
}

uint32_t ControlHost::DebugGetArmedRecoveryRetryDelayMs() const noexcept
{
    return _recoveryRetryArmedDelayMs;
}

uint64_t ControlHost::DebugGetSolidBrushCreateCount() const noexcept
{
    return _debugSolidBrushCreateCount;
}
void ControlHost::DebugSimulateDeviceLoss() noexcept
{
    DiscardSizeDependentResources(L"debug-simulate-device-loss");
    DiscardDeviceResources();
    ResetSharedWindowHostGraphicsResources();
    RequireWholeFrame(WholeFrame::kBufferReset);
    Invalidate();
}

size_t ControlHost::DebugGetBrushCacheSize() const noexcept
{
    return _brushCache.size();
}

bool ControlHost::DebugHasFallbackBrush() const noexcept
{
    return _fallbackBrush != nullptr;
}

bool ControlHost::DebugHasD2DContext() const noexcept
{
    return _d2dContext != nullptr;
}

size_t ControlHost::DebugGetConfiguredTextFormatCount() const noexcept
{
    return _configuredTextFormats.size();
}

void ControlHost::DebugSetForceNullSolidBrushes(const bool force) noexcept
{
    _debugForceNullSolidBrushes = force;
}

const Control* ControlHost::DebugHitTestControl(D2D1_POINT_2F pointDip) noexcept
{
    return HitTestControlUncached(pointDip);
}

WindowHostCursorKind ControlHost::DebugResolveCursorKindForPoint(D2D1_POINT_2F pointDip) noexcept
{
    BeginPointerHitEvent(true);
    return ResolveCursorKindForPoint(pointDip);
}

void ControlHost::DebugSetPointerHitResultEnabled(bool enabled) noexcept
{
    _pointerHitResultEnabled = enabled;
    if (! enabled)
        EndPointerHitEvent();
}

bool ControlHost::DebugHasPointerHitResult() const noexcept
{
    return _pointerHitCache.valid;
}

Control* ControlHost::DebugGetHoveredControl() const noexcept
{
    return _hoveredControl;
}

uint64_t ControlHost::DebugGetHitRevision() const noexcept
{
    return _hitRevision;
}

uint32_t ControlHost::DebugGetUnreportedHitControlCount() const noexcept
{
    return _unreportedHitControls;
}

const char* ControlHost::DebugGetFirstUnreportedHitControlType() const noexcept
{
    const auto find = [](const auto& self, const Control* control) noexcept -> const Control*
    {
        if (! control)
            return nullptr;
        if ((control->_hitTestReporting & Control::kHitTestCounted) != 0u)
            return control;
        for (size_t index = 0u; index < control->GetLogicalChildCount(); ++index)
            if (const Control* const found = self(self, control->GetLogicalChild(index)))
                return found;
        return nullptr;
    };
    const Control* const first = find(find, _root.get());
    return first ? typeid(*first).name() : nullptr;
}

bool ControlHost::DebugCaptureBitmap(WindowHostBitmapCapture& out) noexcept
{
    return DebugCaptureBitmap(out, false);
}

bool ControlHost::DebugCaptureBitmap(WindowHostBitmapCapture& out, bool allowHidden) noexcept
{
    out = {};
    if (! _hwnd)
    {
        return false;
    }
    // W3.7: the capture shows the latest pointer position.
    const uint64_t attachment = _nativeAttachmentRevision;
    FlushPendingPointerMove();
    if (! _hwnd || _nativeAttachmentRevision != attachment)
        return false;

    // A capture reads the back buffer before presentation and does not present: it neither takes nor needs a credit
    // (W3.6), so it never waits and never queues a frame.
    const RenderPresentMode previousMode = std::exchange(_renderPresentMode, RenderPresentMode::CaptureOnly);
    const auto restoreMode               = wil::scope_exit([&]() noexcept { _renderPresentMode = previousMode; });
    Render(nullptr, &out, allowHidden);
    return out.widthPx > 0u && out.heightPx > 0u && ! out.bgraPixels.empty();
}
#endif

bool ControlHost::IsInitialRootChildBatchActive(const Panel& root) const noexcept
{
    const InitialRootChildBatchFrame* const frame = _initialRootChildBatchFrame;
    return frame && _batchInitialRootChildren && ! _embedded && _swapChain && _d2dContext && frame->root == &root && frame->flushesRemaining != 0u &&
           SUCCEEDED(frame->firstFlushFailure) && _nativePresentationVisible && _root.get() == &root && _interactionRevision == frame->interactionRevision &&
           PaintTreeAccess::IsCurrent(*this);
}

void ControlHost::FlushInitialRootChildBatch(const Panel& root) noexcept
{
    if (! IsInitialRootChildBatchActive(root))
        return;
    InitialRootChildBatchFrame* const frame = _initialRootChildBatchFrame;

    --frame->flushesRemaining;
    const HRESULT actualResult = _d2dContext->Flush();
#if DXUI_ENABLE_DIAGNOSTICS
    ++_debugInitialRootChildBatchFlushCount;
    const HRESULT injectedResult = std::exchange(_debugNextInitialRootChildBatchFlushResult, S_OK);
    const HRESULT result         = FAILED(actualResult) ? actualResult : (FAILED(injectedResult) ? injectedResult : actualResult);
#else
    const HRESULT result = actualResult;
#endif
    if (FAILED(result))
        frame->firstFlushFailure = result;
}

void ControlHost::NotifyRetainedTreeMutation() noexcept
{
    ++_interactionRevision;
}

void ControlHost::OnDpiChanged(HWND hwnd, UINT newDpi, const RECT* suggestedRect) noexcept
{
    Debug::Perf::Scope perf(L"dxui.windowhost.dpi_change_us");

    const UINT resolvedDpi = newDpi != 0u ? newDpi : (hwnd ? GetDpiForWindow(hwnd) : USER_DEFAULT_SCREEN_DPI);
    if (resolvedDpi == 0u)
    {
        return;
    }

    _dpi = resolvedDpi;
    RequireWholeFrame(WholeFrame::kDpi); // W4.9: the region was snapped at the old scale
    if (HitRevisionSiteLive(HitRevisionSite::HostDpi))
        AdvanceHitRevision(); // the same pixel is another DIP point; geometry may be arranged again
    if (_d2dContext)
    {
        _d2dContext->SetDpi(static_cast<float>(_dpi), static_cast<float>(_dpi));
    }
    if (_targetBitmap)
    {
        PrepareForSwapChainResize();
    }

    if (_root)
    {
        _root->OnHostDpiChanged(*this);
    }
    if (_root)
    {
        _root->SetBounds(D2D1::RectF(0.0f, 0.0f, PixelsToDip(static_cast<float>(_widthPx)), PixelsToDip(static_cast<float>(_heightPx))));
    }

    _tooltipLayer.OnHostDpiChanged(*this);

    if (hwnd && ((GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_CHILD) == 0) && suggestedRect)
    {
        SetWindowPos(hwnd,
                     nullptr,
                     suggestedRect->left,
                     suggestedRect->top,
                     suggestedRect->right - suggestedRect->left,
                     suggestedRect->bottom - suggestedRect->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }

    // Every bounding rectangle and point hit UI Automation holds is in the old DPI's pixels.
    RefreshWindowHostAccessibilitySnapshot(_hwnd, this);
    Invalidate();
    NotifyTextInputLayoutChanged(_nativeTextInputControl);
}

void ControlHost::AllowTranslatedCharacter() noexcept
{
    if (_keyCharacterDispatch && _keyCharacterDispatch->messageRoute &&
        (_keyCharacterDispatch->virtualKey == VK_RETURN || _keyCharacterDispatch->virtualKey == VK_SPACE))
        _keyCharacterDispatch->allowCharacter = true;
}

bool ControlHost::DispatchKeyboardMessage(const MSG& message) noexcept
{
    const Failure::Scope failureScope;
    if (message.message != WM_KEYDOWN || (message.wParam != VK_RETURN && message.wParam != VK_SPACE) || ! message.hwnd ||
        GetWindowThreadProcessId(message.hwnd, nullptr) != GetCurrentThreadId())
        return false;
    if (message.hwnd != _hwnd || _detachInProgress.load(std::memory_order_acquire) ||
        (_imeSession.composing && NativeImeCompositionOwnsKey(static_cast<UINT>(message.wParam), GetModifierState())))
        return false;

    Control* const owner                   = _focusedControl;
    const std::weak_ptr<int> ownerLifetime = owner && IsControlInTree(_root.get(), owner) ? owner->GetLifetimeToken() : std::weak_ptr<int>{};
    Control* const root                    = _root.get();
    const std::weak_ptr<int> rootLifetime  = root ? root->GetLifetimeToken() : std::weak_ptr<int>{};
    const uint64_t ownerEpoch              = _keyboardOwnerEpoch;
    KeyCharacterDispatch dispatch{.previous = _keyCharacterDispatch, .virtualKey = static_cast<UINT>(message.wParam)};
    _keyCharacterDispatch      = &dispatch;
    const auto restoreDispatch = wil::scope_exit([this, &dispatch]() noexcept { _keyCharacterDispatch = dispatch.previous; });

    // Translating after dispatch gives the key's actual command/text route authority over character
    // production. No queued text is inspected, removed, delayed or heuristically suppressed.
    DispatchMessageW(&message);
    if (dispatch.allowCharacter && _hwnd == message.hwnd && ownerEpoch == _keyboardOwnerEpoch && _root.get() == root && ! rootLifetime.expired() && owner &&
        ! ownerLifetime.expired() && _focusedControl == owner && RevalidateInteractiveDispatchedControl(ownerLifetime, _root.get(), owner) == owner &&
        owner->SupportsTextInput())
        TranslateMessage(&message);
    return true;
}

bool DispatchAttachedWindowHostKeyboardMessage(const MSG& message) noexcept
{
    if (message.message != WM_KEYDOWN || (message.wParam != VK_RETURN && message.wParam != VK_SPACE) || ! message.hwnd ||
        GetWindowThreadProcessId(message.hwnd, nullptr) != GetCurrentThreadId())
        return false;
    ControlHost* host = nullptr;
    {
        const std::scoped_lock lock(GetAttachedWindowHostsMutex());
        const auto& hosts = GetAttachedWindowHosts();
        const auto found  = std::ranges::find(hosts, message.hwnd, &WindowHostAttachment::hwnd);
        if (found != hosts.end() && found->ownerThreadId == GetCurrentThreadId())
            host = found->host;
    }
    // All attachment changes are owner-thread-only. No registry lock crosses user dispatch.
    return host && host->DispatchKeyboardMessage(message);
}

LRESULT ControlHost::HandleMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, bool& handled) noexcept
try
{
    const Failure::Scope failureScope;
    handled = false;
    if (hwnd != _hwnd)
    {
        return 0;
    }
    const uint64_t attachment = _nativeAttachmentRevision;
    const NativeHostCall hostCall(*this);
    // W3.7: whether a handler of this host is pumping messages (a pending move then never renders its owed frame from here).
    ++_messageDepth;
    const auto leaveMessage = wil::scope_exit([&]() noexcept
    {
        if (hostCall.IsAlive())
            --_messageDepth;
    });
    // W5.8: every message resolves the capture a control asks for to the host's own, even one that arrives inside a secondary
    // contact's handler (a nested message loop): only that handler's own calls act on its contact's slot.
    const ContactCaptureKey outerCaptureScope = std::exchange(_contactCaptureScope, ContactCaptureKey{});
    // W5.8: a touch or pen contact's client WM_POINTER* message is this host's (UI_InputAndAccessibility.md, "Touch and pen
    // contacts"): handled here, so DefWindowProc never promotes it to mouse messages. The primary contact's message becomes
    // the mouse message promotion would have produced and runs the mouse path below with the contact's details; a secondary
    // contact, a rejected one and an ending are handled whole. The mouse, a touchpad and non-client messages stay Windows'.
    PointerMessagePlan pointerPlan;
    const ContactDispatch outerDispatch = _contactDispatch;
    bool contactFrame                   = _contactDispatch == ContactDispatch::PrimaryNext;
    _contactDispatch                    = contactFrame ? ContactDispatch::Primary : ContactDispatch::None;
    // The contact whose event is dispatched: none for any message but a primary contact's own (a mouse message pumped inside a
    // contact's handler is the mouse's); a synthetic frame (the long press's press and release) keeps the value its caller set.
    const ContactCaptureKey outerDispatched =
        _pointerContacts ? std::exchange(_pointerContacts->dispatched, contactFrame ? _pointerContacts->dispatched : ContactCaptureKey{}) : ContactCaptureKey{};
    // W5.8 review 5 M-a: what this host delivers, for a menu loop the message's handler runs (MenuLoopOpeningContact): no
    // contact for any message but a primary contact's own; a synthetic frame (the long press's release) is that contact's,
    // and keeps whether its caller's delivery is the contact's end. Declared before endContactFrame, so the frames
    // FinishPrimaryContactMessage sends are still this delivery's.
    const uint32_t frameContactId                      = contactFrame && _pointerContacts ? _pointerContacts->dispatched.id : 0u;
    const Detail::ContactDelivery* const outerDelivery = Detail::ContactDelivery::Current();
    Detail::ContactDelivery delivery(*this,
                                     frameContactId,
                                     frameContactId != 0u && outerDelivery && outerDelivery->Host() == this && outerDelivery->Id() == frameContactId &&
                                         outerDelivery->Ending());
    const auto endContactFrame = wil::scope_exit([&]() noexcept
    {
        // The pointer message is the host's whatever the mouse path did with it: DefWindowProc must never promote it.
        if (pointerPlan.route == PointerMessageRoute::Mouse)
            handled = true;
        if (! hostCall.IsAlive())
            return;
        _contactDispatch = outerDispatch == ContactDispatch::PrimaryNext ? ContactDispatch::None : outerDispatch;
        if (_pointerContacts)
            _pointerContacts->dispatched = outerDispatched;
        _contactCaptureScope = outerCaptureScope;
        if (pointerPlan.route != PointerMessageRoute::Mouse)
            return;
        // The frames FinishPrimaryContactMessage sends (the long press) are the contact's own: they dispatch its key.
        if (_pointerContacts)
            _pointerContacts->dispatched = ContactCaptureKey{pointerPlan.details.id, pointerPlan.generation};
        FinishPrimaryContactMessage(hwnd, pointerPlan);
        if (hostCall.IsAlive() && _pointerContacts)
            _pointerContacts->dispatched = outerDispatched;
    });
    if (msg >= WM_POINTERUPDATE && msg <= WM_POINTERCAPTURECHANGED)
    {
        // A captured control removed (and perhaps destroyed) since the last message is pruned before any contact path reads it.
        PruneStaleInteractionStateForMessage();
        if (! hostCall.IsAlive() || _hwnd != hwnd)
        {
            handled = true;
            return 0;
        }
        pointerPlan = RoutePointerMessage(msg, wp, lp);
        if (pointerPlan.route == PointerMessageRoute::Consumed)
        {
            handled = true;
            if (hostCall.IsAlive())
                EndPointerHitEvent();
            return 0;
        }
        contactFrame = pointerPlan.route == PointerMessageRoute::Mouse;
        if (contactFrame)
        {
            _contactDispatch = ContactDispatch::Primary;
            if (_pointerContacts)
                _pointerContacts->dispatched = ContactCaptureKey{pointerPlan.details.id, pointerPlan.generation};
            // The contact's own lift (its release, or a long press's click) ends it: a menu that opens there has no
            // opening contact.
            delivery.Retarget(pointerPlan.details.id, pointerPlan.finish.has_value());
        }
    }
    if (Detail::Trace::Listening()) [[unlikely]]
        TraceWindowHostInput(_trace, msg);
    NoteRestingMouseMessage(msg, wp, lp, contactFrame);

    // A pointer event lasts from a client-area WM_SETCURSOR for this window to the end of the next message this host
    // handles, which is the client mouse message Windows delivers with it: any other message this host handles, and that one
    // when it returns, drops the hit result. Work that reaches the host without a message of its own (a TIMERPROC such as
    // the recovery retry, a message to another window of the thread, a non-client WM_SETCURSOR) does not end the event;
    // that is safe because every change a hit test reads moves the interaction or hit revision, which the key compares.
    // A mouse message without a cursor query (captured, or synthesized) is an event of its own. A move held for the next
    // paced frame (W3.7) takes its event's result with it (DeferPointerMove) and is dispatched in that event again.
    const bool pointerHitMessage = msg == WM_MOUSEMOVE || msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN || msg == WM_LBUTTONDBLCLK ||
                                   msg == WM_RBUTTONDBLCLK || msg == WM_LBUTTONUP || msg == WM_RBUTTONUP || msg == WM_MBUTTONDOWN || msg == WM_MBUTTONUP;
    if (msg != WM_SETCURSOR)
    {
        if (pointerHitMessage)
            BeginPointerHitEvent(false);
        else
            EndPointerHitEvent();
        // The screen point of the input Windows is delivering: WM_NCHITTEST precedes the WM_SETCURSOR of the same delivery,
        // and GetMessagePos still describes the previously retrieved message while the new one is being delivered.
        _nonClientHitPointValid = msg == WM_NCHITTEST;
        if (msg == WM_NCHITTEST)
            _nonClientHitPoint = POINT{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    }
    const auto endPointerHitEvent = wil::scope_exit([&]() noexcept
    {
        if (pointerHitMessage && hostCall.IsAlive())
            EndPointerHitEvent();
    });

    if (WndMsg::WindowHostProcessExitDetach().Matches(msg))
    {
        handled = true;
        // Only this process's own shutdown sweep carries the nonce; anyone else's message does nothing.
        if (wp != ProcessExitDetachNonce())
        {
            return 0;
        }
        DismissAsyncMenusForProcessExit();
        if (! IsAttachedWindowHostRegistered(this))
        {
            return TRUE;
        }
        DetachForProcessExit();
        return TRUE;
    }
    if (WndMsg::WindowHostPacedFrame().Matches(msg))
    {
        // W3.6: a paced-frame message from the pacer's thread-pool wait; its request identity rejects a stale one.
        handled = true;
        OnPacedFrameMessage(wp);
        return 0;
    }
    if (WndMsg::WindowHostPointerMoveFlush().Matches(msg))
    {
        // W3.7: posted when a pending move lost its pacer wait. Only the flush this host posted for the move still pending
        // dispatches it; one that outlived a detach, a re-attach or an earlier flush is ignored by its identity.
        handled = true;
        if (wp != 0u && _framePacer && _framePacer->pointerMovePending && static_cast<uint64_t>(wp) == _pendingPointerMove.flushRequest)
            FlushPendingPointerMove();
        else
            ++Detail::Work().frame.pointerFlushesStale;
        return 0;
    }
    if (WndMsg::WindowHostHiddenRelease().Matches(msg))
    {
        // W9.2: the release a hide posted. Only the request still pending releases, and only while the window is still hidden:
        // a show in between, or a frame presented for one, cancelled it, as did a detach or WM_DESTROY; a minimize meanwhile has
        // released already.
        handled = true;
        if (wp == 0u || static_cast<uint64_t>(wp) != _hiddenReleaseRequest || _hwnd != hwnd)
            return 0;
        _hiddenReleaseRequest = 0u;
        if (IsWindowVisible(hwnd) != FALSE)
            return 0;
        // A frame in flight (a nested pump) presents through the chain: its end posts the release again.
        if (_frameInFlight)
            _frameEndWork |= FrameEndWork::kReleaseHidden;
        else
            ReleaseUnseenVideoMemoryNow(L"hidden");
        return 0;
    }
    if (WndMsg::NativeTextStoreDeferredWork().Matches(msg))
    {
        handled = true;
        if (static_cast<UINT_PTR>(wp) != _nativeTextStoreDispatchCookie || ! _nativeTextStoreNotificationPosted || ! _tsfSession.active ||
            ! _tsfSession.textStore)
            return 0;
        _nativeTextStoreNotificationPosted = false;
        wil::com_ptr_nothrow<ITextStoreACP> textStore;
        if (SUCCEEDED(_tsfSession.textStore.query_to(textStore.put())) && textStore)
            static_cast<void>(DispatchPendingTextStoreLock(textStore.get()));
        return 0;
    }
    if (WndMsg::WindowHostFocusGainTurnEnd().Matches(msg))
    {
        handled = true;
        // Only the message of the turn still running ends it: one posted at an earlier gain, which the window lost before
        // the loop turned, arrives while a later turn runs or none does.
        if (wp == _focusGainTurn.turnId && _focusGainTurn.IsActive())
        {
            _focusGainTurn.Reset();
            EndWindowHostFocusGainTurn(hwnd, this);
        }
        return 0;
    }

    PruneStaleInteractionStateForMessage();
    if (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST)
    {
        // A touch or pen contact promoted to this mouse message says so in the extra information of the message being
        // handled now, and the control that handles it reads the device from the host. A contact this host handles as
        // WM_POINTER (W5.8) brings its own details; a promoted message (another window's contact, or Windows' own) is counted.
        if (pointerPlan.route == PointerMessageRoute::Mouse)
            SetPointerDetails(pointerPlan.details);
        else if (! contactFrame)
        {
            const PointerDevice device = PointerDeviceFromMessageExtraInfo(GetMessageExtraInfo());
            if (device != PointerDevice::Mouse)
                ++Detail::Work().frame.promotedMouseMessages;
            SetPointerDevice(device);
            // The mouse's own message: the hover is the mouse's again, and its press counts against a pending long press.
            if (_pointerContacts)
            {
                if (msg == WM_MOUSEMOVE)
                    _pointerContacts->hoverOwnerId = 0u;
                if (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN || msg == WM_MBUTTONDOWN || msg == WM_LBUTTONDBLCLK || msg == WM_RBUTTONDBLCLK)
                    ++_pointerContacts->pressSerial;
            }
        }
    }

    LRESULT accessibilityResult = 0;
    if (TryHandleWindowHostAccessibilityMessage(hwnd, msg, wp, lp, accessibilityResult))
    {
        handled = true;
        return accessibilityResult;
    }

    // W3.7: input other than a client move, and every change of capture, focus, activation, mode or visibility, sees the latest
    // position: a pending move is dispatched first, so the order of events is kept.
    if (_framePacer && _framePacer->pointerMovePending && FlushesPendingPointerMove(msg, wp))
    {
        FlushPendingPointerMove();
        if (! hostCall.IsAlive() || _nativeAttachmentRevision != attachment || _hwnd != hwnd)
        {
            return 0;
        }
    }

    // The trace's arguments (an extra hit test, WindowFromPoint, class names) are gathered only while a sink listens:
    // otherwise every pointer message paid for them.
    if (IsContextMenuDiagnosticsEnabled() && ShouldTraceWindowHostMessage(msg))
    {
        POINT cursorScreenPt{};
        const bool haveCursorScreenPt = GetCursorPos(&cursorScreenPt) != FALSE; // getcursorpos-allow: diagnostic-only
        POINT cursorClientPt          = cursorScreenPt;
        const bool haveCursorClientPt = haveCursorScreenPt && ScreenToClient(hwnd, &cursorClientPt) != FALSE;
        POINT messageClientPt{};
        bool haveMessageClientPt = false;
        POINT messageScreenPt{};
        bool haveMessageScreenPt   = false;
        Control* messageHitControl = nullptr;
        if (IsClientMouseMessageForWindowHostTrace(msg))
        {
            messageClientPt     = POINT{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            haveMessageClientPt = true;
            messageScreenPt     = messageClientPt;
            haveMessageScreenPt = ClientToScreen(hwnd, &messageScreenPt) != FALSE;
            if (_root)
            {
                messageHitControl = HitTestControlUncached(PointFromLParam(lp));
            }
        }
        const POINT hitScreenPt    = haveMessageScreenPt ? messageScreenPt : cursorScreenPt;
        const bool haveHitScreenPt = haveMessageScreenPt || haveCursorScreenPt;
        const HWND windowAtPoint   = (haveHitScreenPt && ShouldResolveScreenHitWindowForWindowHostTrace(msg)) ? WindowFromPoint(hitScreenPt) : nullptr;
        const HWND parentHwnd      = GetParent(hwnd);
        const HWND ownerHwnd       = GetWindow(hwnd, GW_OWNER);
        TraceWindowHostDiagnostics(L"dxui.windowhost.raw",
                                   L"phase=enter hwnd={:#x} class=\"{}\" parent={:#x} owner={:#x} message={} msg=0x{:x} wParam={:#x} "
                                   L"lParam={:#x} cursorClientPt=({}, {}) haveCursorClient={} cursorScreenPt=({}, {}) haveCursorScreen={} "
                                   L"messageClientPt=({}, {}) haveMessageClient={} messageScreenPt=({}, {}) haveMessageScreen={} "
                                   L"windowAtPoint={:#x} windowAtPointClass=\"{}\" focus={:#x} active={:#x} foreground={:#x} capture={:#x} "
                                   L"messageHitControl={} focusedControl={} hoveredControl={} capturedControl={} root={} size={}x{}",
                                   reinterpret_cast<uintptr_t>(hwnd),
                                   TraceWindowClassName(hwnd),
                                   reinterpret_cast<uintptr_t>(parentHwnd),
                                   reinterpret_cast<uintptr_t>(ownerHwnd),
                                   TraceWindowHostMessageName(msg),
                                   msg,
                                   static_cast<uintptr_t>(wp),
                                   static_cast<uintptr_t>(lp),
                                   cursorClientPt.x,
                                   cursorClientPt.y,
                                   haveCursorClientPt ? 1 : 0,
                                   cursorScreenPt.x,
                                   cursorScreenPt.y,
                                   haveCursorScreenPt ? 1 : 0,
                                   messageClientPt.x,
                                   messageClientPt.y,
                                   haveMessageClientPt ? 1 : 0,
                                   messageScreenPt.x,
                                   messageScreenPt.y,
                                   haveMessageScreenPt ? 1 : 0,
                                   reinterpret_cast<uintptr_t>(windowAtPoint),
                                   TraceWindowClassName(windowAtPoint),
                                   reinterpret_cast<uintptr_t>(GetFocus()),
                                   reinterpret_cast<uintptr_t>(GetActiveWindow()),
                                   reinterpret_cast<uintptr_t>(GetForegroundWindow()),
                                   reinterpret_cast<uintptr_t>(GetCapture()),
                                   DescribeWindowHostTraceControl(messageHitControl),
                                   DescribeWindowHostTraceControl(_focusedControl),
                                   DescribeWindowHostTraceControl(_hoveredControl),
                                   DescribeWindowHostTraceControl(_capturedControl),
                                   DescribeWindowHostTraceControl(_root.get()),
                                   _widthPx,
                                   _heightPx);
    }

    switch (msg)
    {
        case WM_WINDOWPOSCHANGED:
            // W9.2: a show cancels the release its hide posted, before anything is asked about visibility: a redraw block or an
            // ancestor's hide after this show makes the window read as not visible at the message, and releases nothing.
            if (const auto* shown = reinterpret_cast<const WINDOWPOS*>(lp); shown && (shown->flags & SWP_SHOWWINDOW) != 0u)
                _hiddenReleaseRequest = 0u;
            // Shown (also through SetWindowPos alone): a hidden-host latch is re-examined at the next wake.
            if (const auto* position = reinterpret_cast<const WINDOWPOS*>(lp);
                position && (position->flags & SWP_SHOWWINDOW) != 0u && IsHostWindowEffectivelyVisible(hwnd))
            {
                ReleaseHiddenLatch();
                // W9.2: a chain the hide released is made again by a whole frame, even where the show exposes nothing (a
                // window off every monitor gets no WM_PAINT from the system).
                if (! _swapChain && IsSwapChainActiveHostWindow(hwnd, _widthPx, _heightPx) && ! IsFrameReadyForShowCurrent())
                    InvalidateFor(static_cast<uint8_t>(Detail::Trace::FrameReason::Visibility));
            }
            else if (position && (position->flags & SWP_HIDEWINDOW) != 0u && IsWindowVisible(hwnd) == FALSE)
            {
                // W9.2: a real hide (never WM_SETREDRAW's); the show (SWP_SHOWWINDOW) releases the latch and repaints whole. The
                // latch is taken first, as a minimize takes it, so releasing the chain hands no every-frame request to a timer.
                _motionHostUnseen = true;
                if (! _animationSuspendedWhileHidden)
                {
                    _animationSuspendedWhileHidden = true;
                    DropPendingTooltipShowWhileHidden();
                }
                TextLayoutCacheAccess::Release(*this);
                ReleaseVideoMemoryWhileUnseen(L"hidden");
                if (! hostCall.IsAlive() || _nativeAttachmentRevision != attachment)
                    return 0;
                SettleAccessibilityGeometry(*this, GetAnimationTickMs(), true);
                if (! hostCall.IsAlive() || _nativeAttachmentRevision != attachment)
                    return 0;
                OnFrameScheduleChanged();
            }
            break;
        case WM_SETREDRAW:
            // WM_SETREDRAW TRUE restores WS_VISIBLE without WM_SHOWWINDOW: release the latch, the next wake looks again.
            if (wp != FALSE)
            {
                const bool resumeRedraw = std::exchange(_nativeRedrawSuppressed, false);
                ReleaseHiddenLatch();
                if (resumeRedraw && _nativeAttachmentRevision == attachment)
                    InvalidatePaintRegion();
            }
            else if (! std::exchange(_nativeRedrawSuppressed, true))
            {
                ++_nativePresentationRevision;
                _frameReadyForShow.valid       = false;
                _motionHostUnseen              = true;
                _animationSuspendedWhileHidden = true;
                CancelRecoveryRetry();
                DropPendingTooltipShowWhileHidden();
                OnFrameScheduleChanged();
            }
            break;
        case WM_PAINT:
            handled = true;
            if (_framePacer)
            {
                const WPARAM missedFrame = _framePacer->TakeFailedPost();
                if (missedFrame != 0u)
                {
                    OnPacedFrameMessage(missedFrame);
                    if (! hostCall.IsAlive())
                        return 0;
                    if (! IsAttachedWindowHostRegistered(this) || _nativeAttachmentRevision != attachment || _hwnd != hwnd)
                    {
                        handled = false;
                        return 0;
                    }
                    if (GetUpdateRect(hwnd, nullptr, FALSE) == FALSE)
                        return 0;
                }
            }
            // A window painting again is visible again, whatever message (or none) the host saw on the way.
            if (! _nativeRedrawSuppressed && (_animationSuspendedWhileHidden || _hiddenThroughAncestor) && IsHostWindowEffectivelyVisible(hwnd))
            {
                RequireWholeFrame(WholeFrame::kShown);
                _animationSuspendedWhileHidden = false;
                ResumeScheduleAfterShow();
                if (! hostCall.IsAlive() || _nativeAttachmentRevision != attachment)
                    return 0;
            }
            ++Detail::Work().wakes.paintMessage;
            if (Detail::Trace::Listening()) [[unlikely]]
                Detail::Trace::Wake(Detail::Trace::WakeSource::PaintMessage, Detail::Trace::HostIdOf(_trace));
            {
                // W4.9: the update region (DxUi's own rectangles and what Windows added) is read before BeginPaint validates it.
                const int updateRegionType = ReadUpdateRegion(hwnd);
                // An internal paint can wake the pacer without adding any damage. It may also coincide with a real update.
                if (updateRegionType == NULLREGION)
                    return 0;
                PAINTSTRUCT paint{};
                wil::unique_hdc_paint paintHdc = wil::BeginPaint(hwnd, &paint);
                if (! hostCall.IsAlive() || _nativeAttachmentRevision != attachment)
                    return 0;
                // W2.4: the frame presented for this show is still current: validated, nothing renders and no credit is taken.
                if (paintHdc && IsFrameReadyForShowCurrent())
                {
                    _frameReadyForShow.valid = false;
                    ++Detail::Work().frame.showPaintsValidated;
                    return 0;
                }
                _frameReadyForShow.valid = false;
                // The frame repaints the paint region: the host's own changes and the update region's rectangles. A deferred
                // paint keeps them there for its paced frame.
                FoldUpdateRegion(updateRegionType);
                // W3.6: without a frame-latency credit the region is validated and rendered at the next paced frame.
                if (paintHdc && ! _nativeRedrawSuppressed && PacedPaintMayRender(paint.rcPaint))
                {
                    Render(&kPaintRegionFrame);
                }
            }
            return 0;
        case WM_ERASEBKGND: handled = true; return 1;
        case WM_SIZE:
        {
            handled                  = true;
            const bool minimize      = wp == SIZE_MINIMIZED;
            const bool firstMinimize = minimize && ! std::exchange(_animationSuspendedWhileHidden, true);
            // W9.2: a minimized window releases its swap chain and trims its device; the restore's WM_SIZE invalidates whole.
            if (minimize && IsIconic(hwnd) != FALSE)
                ReleaseVideoMemoryWhileUnseen(L"minimized");
            if (! hostCall.IsAlive() || _nativeAttachmentRevision != attachment)
                return 0;
            OnSize(static_cast<UINT>(LOWORD(lp)), static_cast<UINT>(HIWORD(lp)));
            if (! hostCall.IsAlive() || _nativeAttachmentRevision != attachment)
                return 0;
            if (minimize)
            {
                TextLayoutCacheAccess::Release(*this); // a minimized window paints nothing and keeps no retained text layout
                SurfaceBackdropAccess::Release(*this); // nor any overlay backdrop scratch (W5.12, review L1)
                _motionHostUnseen = true;              // its motion is caught up by the first frame after the restore (W3.4)
            }
            if (firstMinimize)
            {
                // A minimized host holds its schedule and does not wake until it is restored. A deferred geometry-only
                // accessibility publication is not held: it publishes now (W8.2).
                SettleAccessibilityGeometry(*this, GetAnimationTickMs(), true);
                if (! hostCall.IsAlive() || _nativeAttachmentRevision != attachment)
                    return 0;
                DropPendingTooltipShowWhileHidden();
                OnFrameScheduleChanged();
            }
            else if ((wp == SIZE_RESTORED || wp == SIZE_MAXIMIZED) && _hwnd && IsHostWindowEffectivelyVisible(_hwnd) && _animationSuspendedWhileHidden)
            {
                RequireWholeFrame(WholeFrame::kShown); // W4.9: a restore from minimized, as a show
                ReleaseHiddenLatch();
            }
            return 0;
        }
        case WM_SHOWWINDOW:
            Debug::Warning(L"DxUi::ControlHost: WM_SHOWWINDOW hwnd=0x{:X}  show={}", reinterpret_cast<uintptr_t>(hwnd), static_cast<int>(wp));
            // Do NOT discard the swap chain when the window is hidden.
            // WM_SETREDRAW FALSE on a parent sends WM_SHOWWINDOW FALSE
            // to children, but WM_SETREDRAW TRUE does NOT reliably send
            // WM_SHOWWINDOW TRUE back.  Discarding here permanently
            // breaks the swap chain for ScopedWindowRedrawBlock users.
            // The swap chain is cleaned up on Detach() / WM_NCDESTROY.
            if (wp != FALSE)
            {
                // W4.9: what the compositor shows after a hide is not known to be the last presented frame: the next frame is whole.
                RequireWholeFrame(WholeFrame::kShown);
                if (! HasActiveNativeTextInputSession() && GetFocus() == _hwnd && _focusedControl && _focusedControl->HasFocus() &&
                    _focusedControl->SupportsTextInput() && _widthPx != 0u && _heightPx != 0u)
                {
                    ActivateNativeTextInputSession(_focusedControl);
                }
                if (! IsIconic(_hwnd))
                    ReleaseHiddenLatch();
                // W2.4: a first show of the frame RenderInitialFrameForShow presented needs no new frame.
                if (! IsFrameReadyForShowCurrent())
                    InvalidateFor(static_cast<uint8_t>(Detail::Trace::FrameReason::Visibility));
            }
            else
            {
                _frameReadyForShow.valid = false; // a later show paints as before W2.4
                _motionHostUnseen        = true;  // the first frame after the show catches its motion up (W3.4)
                // An ancestor redraw block can send this notification with no matching show. Preserve a whole
                // repaint even if a deferred update is validated now and the next visible invalidation is small.
                RequireWholeFrame(WholeFrame::kShown);
                PaintExtentAccess::MarkFull(*this);
                CancelRecoveryRetry();
                // Retire staged/published control content without discarding
                // the swap chain (including WM_SETREDRAW's asymmetric hide).
                // The next real visible preparation rebuilds current geometry.
                CancelPreparedContent();
                CancelPreparedVisualContent();
                DeactivateNativeTextInputSession();
                TextLayoutCacheAccess::Release(*this); // a hidden window keeps no retained text layout
                // A deferred geometry-only accessibility publication is not held while hidden: it publishes now (W8.2).
                SettleAccessibilityGeometry(*this, GetAnimationTickMs(), true);
                // A deferred paint is dropped (the show repaints); an animating host observes the hide at its next frame.
                if (_framePacer)
                {
                    _framePacer->DropDeferred();
                    if (! _framePacer->continuous)
                        _framePacer->Cancel();
                }
            }
            handled = false;
            return 0;
        case WM_DESTROY:
            _hiddenReleaseRequest = 0u; // W9.2: a hide's posted release never reaches a window being destroyed
            NotifyWindowHostAccessibilityDestroyed(hwnd);
            handled = false;
            return 0;
        case WM_MOVE:
            NotifyTextInputLayoutChanged(_nativeTextInputControl);
            NoteTextRenderingMonitorMayHaveChanged(false);
            handled = false;
            return 0;
        case WM_SETTINGCHANGE:
            // Lines per wheel notch (Grid, Tree, TextField) follow the user's setting; reading it is one system call.
            RefreshWheelScrollLines();
            // So does the text antialias mode on an opaque target, and the monitor's rendering parameters.
            RefreshTextRenderingSetting(wp);
            // And the settings the host keeps: the caret's blink time and timeout, the tooltip's show delay.
            RefreshUserSettings();
            handled = false;
            return 0;
        case WM_DPICHANGED:
            NoteTextRenderingMonitorMayHaveChanged(true);
            OnDpiChanged(hwnd, static_cast<UINT>(HIWORD(wp)), reinterpret_cast<const RECT*>(lp));
            handled = true;
            return 0;
        case WM_DPICHANGED_AFTERPARENT:
            NoteTextRenderingMonitorMayHaveChanged(true);
            OnDpiChanged(hwnd, GetDpiForWindow(hwnd), nullptr);
            handled = true;
            return 0;
        case WM_SETFOCUS:
            handled = true;
            OnSetFocus();
            return 0;
        case WM_KILLFOCUS:
            handled = true;
            if (IsWindowOrDescendant(hwnd, reinterpret_cast<HWND>(wp)))
            {
                return 0;
            }
            OnKillFocus(false);
            return 0;
        case WM_ACTIVATE:
            if (LOWORD(static_cast<DWORD_PTR>(wp)) != WA_INACTIVE)
            {
                break;
            }
            handled = true;
            // A deactivated window's touch and pen contacts end (W5.8); the mouse's capture is left as before.
            EndEveryPointerContact();
            if (! hostCall.IsAlive() || _hwnd != hwnd)
                return 0;
            OnKillFocus(false);
            return 0;
        case WM_ACTIVATEAPP:
            if (wp != FALSE)
            {
                break;
            }
            handled = true;
            EndEveryPointerContact();
            if (! hostCall.IsAlive() || _hwnd != hwnd)
                return 0;
            OnKillFocus(false);
            return 0;
        case WM_MOUSEACTIVATE: handled = true; return MA_ACTIVATE;
        case WM_NCMOUSEMOVE:
        case WM_MOUSEMOVE:
        {
            const bool nonClient = msg == WM_NCMOUSEMOVE;
            handled              = ! nonClient; // Preserve native maximize-hover/Snap processing.
            if (nonClient && wp != HTMINBUTTON && wp != HTMAXBUTTON && wp != HTCLOSE)
            {
                if (_hoveredControl || _supplementalTooltipControl)
                {
                    bool ignored{};
                    static_cast<void>(HandleMessage(hwnd, WM_MOUSELEAVE, 0, 0, ignored));
                }
                return 0;
            }
            POINT client{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            if (nonClient && ! ScreenToClient(hwnd, &client))
                return 0;
            const auto point = D2D1::Point2F(PixelsToDip(static_cast<float>(client.x)), PixelsToDip(static_cast<float>(client.y)));
            if (HandleTooltipInspectionPointer(msg, point))
                return 0;
            // A touch or pen contact (W5.8) does not move the cursor: its WM_POINTERLEAVE ends its hover, not the mouse's leave.
            if (! contactFrame)
            {
                TRACKMOUSEEVENT tme{};
                tme.cbSize    = sizeof(tme);
                tme.dwFlags   = TME_LEAVE | (nonClient ? TME_NONCLIENT : 0u);
                tme.hwndTrack = hwnd;
                TrackMouseEvent(&tme);
            }
            if (nonClient)
            {
                ++_pointerMoveRevision;
                UpdateHover(point, 0u);
                return 0;
            }
            // W5.8: the mouse never drives a primary contact's gesture, nor the rest of its own consumed press; consumed here,
            // its move never replaces or merges with a contact's pending move.
            if (! contactFrame && PointerContactAccess::ConsumeNativeMouseInput(*this, PointerContactAccess::MouseInput::Move, static_cast<UINT>(wp)))
                return 0;
            // W3.7: while a frame is in flight the move waits for the next paced frame, merged with any move already waiting.
            if (DeferPointerMove(wp, lp))
                return 0;
            uint64_t arrivalQpc = 0u;
            if (Detail::Trace::Listening()) [[unlikely]]
            {
                LARGE_INTEGER now{};
                QueryPerformanceCounter(&now);
                arrivalQpc = static_cast<uint64_t>(now.QuadPart);
            }
            DispatchPointerMove(wp, lp, _trace.inputSequence, _trace.inputSequence, arrivalQpc, arrivalQpc, 1u);
            return 0;
        }
        case WM_SETCURSOR:
        {
            if (LOWORD(lp) != HTCLIENT)
            {
                handled = false;
                return 0;
            }

            // Windows sends WM_SETCURSOR while it delivers a mouse message, after the WM_NCHITTEST that carries the screen
            // point of that same input; GetMessagePos describes the last message retrieved, which may be the previous one.
            // Only a cursor query for this window itself opens a pointer event: the mouse message it announces reuses its
            // hit test (HandleMessage keeps the event open across this message only). One forwarded from a child window
            // answers the cursor from a fresh hit test, as before.
            const bool ownCursorQuery = reinterpret_cast<HWND>(wp) == hwnd;
            POINT pointPx =
                ownCursorQuery && _nonClientHitPointValid ? _nonClientHitPoint : POINT{GET_X_LPARAM(GetMessagePos()), GET_Y_LPARAM(GetMessagePos())};
            _nonClientHitPointValid = false;
            ScreenToClient(hwnd, &pointPx);
            const D2D1_POINT_2F pointDip = D2D1::Point2F(PixelsToDip(static_cast<float>(pointPx.x)), PixelsToDip(static_cast<float>(pointPx.y)));
            if (ownCursorQuery)
                BeginPointerHitEvent(true);
            else
                EndPointerHitEvent();
            SetCursor(ResolveCursorHandle(ResolveCursorKindForPoint(pointDip)));
            handled = true;
            return TRUE;
        }
        case WM_NCMOUSELEAVE:
        case WM_MOUSELEAVE:
        {
            handled = msg == WM_MOUSELEAVE;
            // W5.8 review 5: the mouse left without the host holding its capture, so a held press's release never comes here.
            if (msg == WM_MOUSELEAVE && ! _capturedControl)
                _mouseHeld = false;
            if (HandleTooltipInspectionPointer(msg, D2D1::Point2F()))
                return 0;
            Control* const originalRoot     = _root.get();
            const auto originalRootLifetime = originalRoot ? GetControlLifetimeToken(*originalRoot) : std::weak_ptr<int>{};
            const auto originalInteraction  = GetInteractionRevision();
            if (_hoveredControl)
            {
                Control* const oldHover                   = _hoveredControl;
                const std::weak_ptr<int> oldHoverLifetime = oldHover->GetLifetimeToken();
                _hoveredControl                           = nullptr;
                static_cast<void>(TryControlCallback([&] { oldHover->OnHoverChanged(*this, false); }));
                if ((originalRoot && (originalRootLifetime.expired() || _root.get() != originalRoot)) || GetInteractionRevision() != originalInteraction)
                    return 0;
                if (Control* const liveOldHover = RevalidateDispatchedControl(oldHoverLifetime, _root.get(), oldHover))
                {
                    static_cast<void>(TryControlCallback([&] { liveOldHover->OnMouseLeave(*this); }));
                    if ((originalRoot && (originalRootLifetime.expired() || _root.get() != originalRoot)) || GetInteractionRevision() != originalInteraction)
                        return 0;
                }
            }
            _supplementalTooltipControl = nullptr;
            _supplementalTooltipLifetime.reset();
            _supplementalTooltipText.clear();
            _supplementalTooltipIsRichTitle  = false;
            _supplementalTooltipNeedsResolve = false;
            _tooltipTargetStale              = false;
            ClearTooltip();
            Invalidate();
            return 0;
        }
        case WM_MBUTTONDOWN:
        {
            SetInputModality(InputModality::Pointer);
            // W5.8: a primary contact's gesture, or the rest of a consumed mouse press, consumes the middle press too.
            if (PointerContactAccess::ConsumeNativeMouseInput(*this, PointerContactAccess::MouseInput::Down, static_cast<UINT>(wp)))
            {
                handled = true;
                return 0;
            }
            const auto point = PointFromLParam(lp);
            Control* target  = _capturedControl ? _capturedControl : HitTestControl(point);
            // One control serves one pointer at a time (W5.8): a middle press on a control a contact's slot holds is consumed.
            if (! _capturedControl && HoldsAnyPointerCapture(target))
            {
                PointerContactAccess::ConsumePress(*this, 0u);
                handled = true;
                return 0;
            }
            const auto local = RenderEffectsAccess::PointFor(target, point); // W5.3: in the target's own coordinates
            // W5.8 reviews 5 and 6: a handled mouse press holds the mouse, marked before its handler so a clear inside it sticks.
            const bool marks                        = target && local;
            const std::weak_ptr<int> targetLifetime = marks ? target->GetLifetimeToken() : std::weak_ptr<int>{};
            const bool heldBefore                   = marks && PointerContactAccess::MarkMouseHeld(*this);
            handled                                 = marks && target->OnMouseMiddleDown(*this, *local, static_cast<UINT>(wp));
            if (marks && hostCall.IsAlive() && (! handled || targetLifetime.expired()))
                PointerContactAccess::RestoreMouseHeld(*this, heldBefore);
            if (handled)
                return 0;
            break;
        }
        case WM_MBUTTONUP:
        {
            // The release reaches the control as its press did; a gesture holding the capture consumes it either way.
            if (PointerContactAccess::ConsumeNativeMouseInput(*this, PointerContactAccess::MouseInput::Up, static_cast<UINT>(wp)))
            {
                handled = true;
                return 0;
            }
            const auto point      = PointFromLParam(lp);
            Control* const target = _capturedControl ? _capturedControl : HitTestControl(point);
            if (! _capturedControl && HoldsAnyPointerCapture(target))
            {
                handled = true; // W5.8: a release over a control another pointer holds is not its own
                return 0;
            }
            const auto local          = RenderEffectsAccess::PointFor(target, point); // W5.3: in the target's own coordinates
            const bool controlHandled = target && local && target->OnMouseMiddleUp(*this, *local, static_cast<UINT>(wp));
            handled                   = controlHandled || _capturedControl != nullptr;
            if (handled)
                return 0;
            break;
        }
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDBLCLK:
        {
            handled = true;
            SetInputModality(InputModality::Pointer);
            // W5.8: while a contact is pressed as primary the gesture is that contact's; the rest of a consumed mouse press
            // stays consumed.
            if (! contactFrame && PointerContactAccess::ConsumeNativeMouseInput(*this, PointerContactAccess::MouseInput::Down, static_cast<UINT>(wp)))
                return 0;
            const D2D1_POINT_2F point = PointFromLParam(lp);
            if (HandleTooltipInspectionPointer(msg, point))
                return 0;
            Control* target              = _capturedControl;
            const bool pressInGesture    = target != nullptr;
            const UINT buttonDownMessage = PointerButtonDownMessageFor(msg);
            if (! target && _root)
            {
                // A dismissed popup no longer covers the point: the cursor query's hit result is stale.
                if (_root->DismissOverlayOnPointerDown(*this, point) && HitRevisionSiteLive(HitRevisionSite::OverlayDismissal))
                    AdvanceHitRevision();
            }
            if (! target && IsPointerDoubleClickMessage(msg))
            {
                const auto& candidate = _pendingPointerDoubleClick;
                const POINT pointPx{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                if (candidate.target && candidate.downMessage == buttonDownMessage && candidate.tickMs != 0u &&
                    GetTickCount64() - candidate.tickMs <= static_cast<uint64_t>(GetDoubleClickTime()) &&
                    IsWithinSystemDoubleClickBounds(candidate.pointPx, pointPx) && IsControlInTree(_root.get(), candidate.target))
                {
                    target = candidate.target;
                }
            }
            if (! target)
            {
                target = HitTestControl(point);
            }
            // One control serves one pointer at a time (W5.8): a press of the mouse or of a new primary contact on a control a
            // contact's capture slot holds is consumed, and so is the rest of that pointer's gesture there (no capture is taken).
            if (! pressInGesture && HoldsAnyPointerCapture(target))
            {
                // The refused pointer stays refused until it ends (a contact: rejected; the mouse: until its buttons are up).
                PointerContactAccess::ConsumePress(*this, contactFrame && _pointerContacts ? _pointerContacts->dispatched.id : 0u);
                return 0;
            }
            const bool rightButton = msg == WM_RBUTTONDOWN || msg == WM_RBUTTONDBLCLK;
            // Many DxUi hosts attach to existing STATIC/custom windows that never emit
            // WM_*BUTTONDBLCLK, so detect the second down here and route it through the
            // same control-level double-click path.
            const bool sameClickSequence            = ShouldTreatButtonDownAsDoubleClick(target, buttonDownMessage, lp);
            const bool tripleClick                  = ! rightButton && sameClickSequence && _pendingPointerDoubleClick.doubleClick;
            const bool doubleClick                  = ! tripleClick && (IsPointerDoubleClickMessage(msg) || sameClickSequence);
            const std::weak_ptr<int> targetLifetime = target ? target->GetLifetimeToken() : std::weak_ptr<int>{};
            const uint64_t focusBeforeDispatch      = _focusRequestRevision;
            const auto local                        = RenderEffectsAccess::PointFor(target, point); // W5.3: in the target's own coordinates
            // W5.8 reviews 5 and 6: a handled mouse press holds the mouse (never a contact's frame), marked before its handler so
            // a clear inside it (a deactivation, the end of a menu loop it ran) sticks; a press that holds nothing restores it.
            const bool marksMouse      = ! contactFrame && target && local;
            const bool mouseHeldBefore = marksMouse && PointerContactAccess::MarkMouseHeld(*this);
            const auto unmarkMouse     = [&]() noexcept
            {
                if (marksMouse)
                    PointerContactAccess::RestoreMouseHeld(*this, mouseHeldBefore);
            };
            const bool controlHandled = target && local &&
                                        (tripleClick   ? target->OnMouseTripleClick(*this, *local, rightButton, static_cast<UINT>(wp))
                                         : doubleClick ? target->OnMouseDoubleClick(*this, *local, rightButton, static_cast<UINT>(wp))
                                                       : target->OnMouseDown(*this, *local, rightButton, static_cast<UINT>(wp)));
            Control* liveControl      = RevalidateInteractiveDispatchedControl(targetLifetime, _root.get(), target);
            if (IsContextMenuDiagnosticsEnabled())
            {
                const POINT messagePointPx{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                POINT liveScreenPx{};
                const bool haveLiveScreen = GetCursorPos(&liveScreenPx) != FALSE; // getcursorpos-allow: diagnostic-only
                POINT liveClientPx        = liveScreenPx;
                const bool haveLiveClient = haveLiveScreen && ScreenToClient(hwnd, &liveClientPx) != FALSE;
                RECT liveClientRectPx{};
                const bool haveClientRect    = GetClientRect(hwnd, &liveClientRectPx) != FALSE;
                const bool liveInClient      = haveLiveClient && haveClientRect && PtInRect(&liveClientRectPx, liveClientPx) != FALSE;
                const HWND liveWindowAtPoint = haveLiveScreen ? WindowFromPoint(liveScreenPx) : nullptr;
                TraceWindowHostDiagnostics(L"dxui.windowhost.pointer-down",
                                           L"hwnd={:#x} message={} point=({:.1f}, {:.1f}) messageClientPx=({}, {}) liveClientPx=({}, {}) haveLiveClient={} "
                                           L"liveInClient={} liveWindowAtPoint={:#x} target={} controlHandled={} doubleClick={} rightButton={} focusBefore={} "
                                           L"hovered={} capturedBefore={}",
                                           reinterpret_cast<uintptr_t>(hwnd),
                                           TraceWindowHostMessageName(msg),
                                           point.x,
                                           point.y,
                                           messagePointPx.x,
                                           messagePointPx.y,
                                           liveClientPx.x,
                                           liveClientPx.y,
                                           haveLiveClient ? 1 : 0,
                                           liveInClient ? 1 : 0,
                                           reinterpret_cast<uintptr_t>(liveWindowAtPoint),
                                           DescribeWindowHostTraceControl(liveControl),
                                           controlHandled ? 1 : 0,
                                           doubleClick ? 1 : 0,
                                           rightButton ? 1 : 0,
                                           DescribeWindowHostTraceControl(_focusedControl),
                                           DescribeWindowHostTraceControl(_hoveredControl),
                                           DescribeWindowHostTraceControl(_capturedControl));
            }
            if (! controlHandled || ! liveControl)
                unmarkMouse();
            if (controlHandled && liveControl)
            {
                if (IsTooltipInspectionActive())
                {
                    unmarkMouse();
                    ClearPendingPointerDoubleClick();
                    return 0;
                }
                if (liveControl->IsFocusable())
                {
                    if (liveControl->SupportsTextInput())
                    {
                        SetFocusControl(liveControl);
                    }
                    else
                    {
                        SetFocus(hwnd);
                        liveControl = RevalidateInteractiveDispatchedControl(targetLifetime, _root.get(), target);
                        if (liveControl)
                        {
                            SetFocusControl(liveControl);
                        }
                    }
                }
                liveControl = RevalidateInteractiveDispatchedControl(targetLifetime, _root.get(), target);
                if (! liveControl)
                {
                    unmarkMouse();
                    ClearPendingPointerDoubleClick();
                    return 0;
                }
                if (PressStillOwnsPointer(*this, rightButton))
                {
                    CaptureMouse(liveControl);
                }
                else
                {
                    unmarkMouse();
                }
                if (tripleClick || (doubleClick && rightButton))
                {
                    ClearPendingPointerDoubleClick();
                }
                else
                {
                    RememberPointerButtonDown(liveControl, buttonDownMessage, lp);
                    _pendingPointerDoubleClick.doubleClick = doubleClick;
                }
            }
            else if (controlHandled)
            {
                ClearPendingPointerDoubleClick();
            }
            // An unhandled press elsewhere clears the focus, unless it continued a captured gesture or its target moved
            // the focus itself: a container that forwards presses (a ScrollPanel) is the target of a press its child
            // declined after focusing itself, and blurring the child again would churn focus and text input.
            else if (_focusedControl && liveControl != _focusedControl && ! pressInGesture && _focusRequestRevision == focusBeforeDispatch)
            {
                SetFocusControl(nullptr);
                ClearPendingPointerDoubleClick();
            }
            else if (! controlHandled)
            {
                ClearPendingPointerDoubleClick();
            }
            return 0;
        }
        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
        {
            handled = true;
            if (! contactFrame && PointerContactAccess::ConsumeNativeMouseInput(*this, PointerContactAccess::MouseInput::Up, static_cast<UINT>(wp)))
                return 0;
            const D2D1_POINT_2F point = PointFromLParam(lp);
            if (HandleTooltipInspectionPointer(msg, point))
                return 0;
            Control* target                      = _capturedControl;
            const uint64_t captureBeforeDispatch = _captureRequestRevision;
            if (! target)
            {
                target = HitTestControl(point);
                // A release over a control another pointer's capture slot holds is not its own (W5.8): consumed.
                if (HoldsAnyPointerCapture(target))
                    return 0;
            }
            const bool rightButton                  = msg == WM_RBUTTONUP;
            const std::weak_ptr<int> targetLifetime = target ? target->GetLifetimeToken() : std::weak_ptr<int>{};
            bool controlHandled                     = false;
            if (const auto local = RenderEffectsAccess::PointFor(target, point); target && local) // W5.3: its own coordinates
            {
                controlHandled = target->OnMouseUp(*this, *local, rightButton, static_cast<UINT>(wp));
            }
            Control* const liveControl = RevalidateDispatchedControl(targetLifetime, _root.get(), target);
            // A control that reports its own record changes (W8.2) leaves nothing for a whole-window republish to find.
            if (controlHandled && liveControl && ! ReportsOwnAccessibilityChanges(*liveControl))
            {
                RefreshWindowHostAccessibilitySnapshot(_hwnd, this);
            }
            if (IsContextMenuDiagnosticsEnabled())
            {
                const POINT messagePointPx{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                POINT liveScreenPx{};
                const bool haveLiveScreen = GetCursorPos(&liveScreenPx) != FALSE; // getcursorpos-allow: diagnostic-only
                POINT liveClientPx        = liveScreenPx;
                const bool haveLiveClient = haveLiveScreen && ScreenToClient(hwnd, &liveClientPx) != FALSE;
                RECT liveClientRectPx{};
                const bool haveClientRect    = GetClientRect(hwnd, &liveClientRectPx) != FALSE;
                const bool liveInClient      = haveLiveClient && haveClientRect && PtInRect(&liveClientRectPx, liveClientPx) != FALSE;
                const HWND liveWindowAtPoint = haveLiveScreen ? WindowFromPoint(liveScreenPx) : nullptr;
                TraceWindowHostDiagnostics(L"dxui.windowhost.pointer-up",
                                           L"hwnd={:#x} message={} point=({:.1f}, {:.1f}) messageClientPx=({}, {}) liveClientPx=({}, {}) haveLiveClient={} "
                                           L"liveInClient={} liveWindowAtPoint={:#x} target={} rightButton={} focus={} hovered={} capturedBeforeRelease={}",
                                           reinterpret_cast<uintptr_t>(hwnd),
                                           TraceWindowHostMessageName(msg),
                                           point.x,
                                           point.y,
                                           messagePointPx.x,
                                           messagePointPx.y,
                                           liveClientPx.x,
                                           liveClientPx.y,
                                           haveLiveClient ? 1 : 0,
                                           liveInClient ? 1 : 0,
                                           reinterpret_cast<uintptr_t>(liveWindowAtPoint),
                                           DescribeWindowHostTraceControl(liveControl),
                                           rightButton ? 1 : 0,
                                           DescribeWindowHostTraceControl(_focusedControl),
                                           DescribeWindowHostTraceControl(_hoveredControl),
                                           DescribeWindowHostTraceControl(_capturedControl));
            }
            // A gesture lasts until its last routed button is up: releasing a second button pressed during a drag (a
            // right press while a slider's thumb is held) leaves the capture, and the drag's own release, to the drag.
            if ((static_cast<UINT>(wp) & (rightButton ? MK_LBUTTON : MK_RBUTTON)) == 0u && _captureRequestRevision == captureBeforeDispatch)
            {
                ReleaseMouseCapture();
            }
            return 0;
        }
        case WM_MOUSEWHEEL:
        {
            POINT pointPx{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ScreenToClient(hwnd, &pointPx);
            const D2D1_POINT_2F point = D2D1::Point2F(PixelsToDip(static_cast<float>(pointPx.x)), PixelsToDip(static_cast<float>(pointPx.y)));
            if (HandleTooltipInspectionPointer(msg, point, static_cast<float>(GET_WHEEL_DELTA_WPARAM(wp))))
            {
                handled = true;
                return 0;
            }
            Control* target = _capturedControl;
            if (! target)
            {
                target = HitTestControl(point);
            }
            if (target)
            {
                constexpr UINT kWheelKeys = MK_SHIFT | MK_CONTROL | MK_LBUTTON | MK_RBUTTON;
                const UINT wheelKeys      = GET_KEYSTATE_WPARAM(wp) & kWheelKeys;
                bool alt                  = ModifiersContainAlt(GetModifierState());
                if (IsWindowOrDescendant(hwnd, GetFocus()))
                {
                    // The wheel message has no Alt bit. The focused host can use the native input queue's Alt state.
                    alt = GetKeyState(VK_MENU) < 0;
                }
                const UINT modifiers = wheelKeys | (alt ? kModifierAlt : 0u);
                const auto local     = RenderEffectsAccess::PointFor(target, point); // W5.3: in the target's own coordinates
                handled              = local && target->OnMouseWheel(*this, *local, static_cast<float>(GET_WHEEL_DELTA_WPARAM(wp)), modifiers);
                // A scroll moves what the window shows: bounds, offscreen state and point hits are published again.
                if (handled)
                    RefreshWindowHostAccessibilitySnapshot(_hwnd, this);
                return 0;
            }
            handled = false;
            return 0;
        }
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
        {
            KeyCharacterDispatch keyDispatch{.previous = _keyCharacterDispatch, .virtualKey = static_cast<UINT>(wp), .messageRoute = true};
            _keyCharacterDispatch        = &keyDispatch;
            const int dispatchExceptions = std::uncaught_exceptions();
            const auto restoreDispatch   = wil::scope_exit([this, &keyDispatch, dispatchExceptions]() noexcept
            {
                _keyCharacterDispatch = keyDispatch.previous;
                if (keyDispatch.previous && ! keyDispatch.previous->messageRoute && keyDispatch.previous->virtualKey == keyDispatch.virtualKey)
                    keyDispatch.previous->allowCharacter = keyDispatch.allowCharacter && std::uncaught_exceptions() == dispatchExceptions;
            });
            handled                      = true;
            SetInputModality(InputModality::Keyboard);
            UpdateModifierStateForKey(static_cast<UINT>(wp), true, msg == WM_SYSKEYDOWN);
            if (HandleTooltipInspectionKey(static_cast<UINT>(wp)))
                return 0;
            UINT nativeImeModifiers = GetModifierState();
            if (msg == WM_SYSKEYDOWN && wp != VK_F10 && wp != VK_MENU)
            {
                nativeImeModifiers |= kModifierAlt;
            }
            if (_textInputBackend == TextInputBackend::Native && _imeSession.composing && _focusedControl && _focusedControl == _nativeTextInputControl &&
                _focusedControl->SupportsTextInput() && NativeImeCompositionOwnsKey(static_cast<UINT>(wp), nativeImeModifiers))
            {
                return 0;
            }
            if (wp == VK_TAB && _root)
            {
                Control* const keyTarget                   = _focusedControl;
                const std::weak_ptr<int> keyTargetLifetime = keyTarget ? keyTarget->GetLifetimeToken() : std::weak_ptr<int>{};
                const auto inputStartedAt                  = std::chrono::steady_clock::now();
                const UINT modifiers                       = GetModifierState();
                const uint64_t synchronizationsBefore      = _nativeTextInputEventCounters.synchronizationCount;
                const bool controlHandled                  = keyTarget && keyTarget->OnKeyDown(*this, static_cast<UINT>(wp), modifiers);
                Control* const liveKeyTarget               = RevalidateInteractiveDispatchedControl(keyTargetLifetime, _root.get(), keyTarget);
                if (! liveKeyTarget && keyTarget == _focusedControl)
                {
                    PruneStaleInteractionState();
                }
                if (controlHandled)
                {
                    if (_textInputBackend == TextInputBackend::Native && liveKeyTarget && liveKeyTarget == _focusedControl &&
                        liveKeyTarget->SupportsTextInput())
                    {
                        SyncNativeTextInputAfterDispatch(liveKeyTarget, synchronizationsBefore);
                        RecordNativeTextInputKeyToStateMetric(inputStartedAt, L"native-keydown", static_cast<uint64_t>(wp), modifiers);
                    }
                    if (liveKeyTarget && ! ReportsOwnAccessibilityChanges(*liveKeyTarget))
                    {
                        RefreshWindowHostAccessibilitySnapshot(_hwnd, this);
                    }
                    return 0;
                }
                if (keyTarget && (keyTargetLifetime.expired() || liveKeyTarget != keyTarget || _focusedControl != keyTarget))
                    return 0; // A declined callback retired/rebound the old interaction.
                handled = HandleTabNavigation(ModifiersContainShift(GetModifierState()));
                return 0;
            }
            {
                UINT modifiers = GetModifierState();
                if (msg == WM_SYSKEYDOWN && wp != VK_F10 && wp != VK_MENU)
                {
                    modifiers |= kModifierAlt;
                }
                const bool keyboardContextMenu = (wp == VK_APPS) || (wp == VK_F10 && ModifiersContainShift(modifiers) && ! ModifiersContainCtrl(modifiers));
                if (keyboardContextMenu && _focusedControl)
                {
                    Control* const contextTarget                   = _focusedControl;
                    const std::weak_ptr<int> contextTargetLifetime = contextTarget->GetLifetimeToken();
                    const bool contextHandled                      = contextTarget->OnContextMenu(*this, true, D2D1::Point2F());
                    if (! RevalidateInteractiveDispatchedControl(contextTargetLifetime, _root.get(), contextTarget) && contextTarget == _focusedControl)
                    {
                        PruneStaleInteractionState();
                    }
                    if (contextHandled)
                    {
                        return 0;
                    }
                }
                Control* const keyTarget                   = _focusedControl;
                const std::weak_ptr<int> keyTargetLifetime = keyTarget ? keyTarget->GetLifetimeToken() : std::weak_ptr<int>{};
                const auto inputStartedAt                  = std::chrono::steady_clock::now();
                const uint64_t synchronizationsBefore      = _nativeTextInputEventCounters.synchronizationCount;
                const bool controlHandled                  = keyTarget && keyTarget->OnKeyDown(*this, static_cast<UINT>(wp), modifiers);
                Control* const liveKeyTarget               = RevalidateInteractiveDispatchedControl(keyTargetLifetime, _root.get(), keyTarget);
                if (! liveKeyTarget && keyTarget == _focusedControl)
                {
                    PruneStaleInteractionState();
                }
                if (controlHandled)
                {
                    if (_textInputBackend == TextInputBackend::Native && liveKeyTarget && liveKeyTarget == _focusedControl &&
                        liveKeyTarget->SupportsTextInput())
                    {
                        // Once per input event: a control that already synchronized the state it now shows is not synchronized again.
                        SyncNativeTextInputAfterDispatch(liveKeyTarget, synchronizationsBefore);
                        RecordNativeTextInputKeyToStateMetric(inputStartedAt, L"native-keydown", static_cast<uint64_t>(wp), modifiers);
                    }
                    // As after a handled pointer release: a key the control handled may have changed what it exposes to
                    // UI Automation (a toggle state, a value, a selected tab), so the window publishes again. With no
                    // client listening this only marks the snapshot dirty.
                    if (liveKeyTarget && ! ReportsOwnAccessibilityChanges(*liveKeyTarget))
                    {
                        RefreshWindowHostAccessibilitySnapshot(_hwnd, this);
                    }
                    return 0;
                }
                if (msg == WM_KEYDOWN && ! ModifiersContainAlt(modifiers) && ! ModifiersContainCtrl(modifiers))
                {
                    if (Button* const defaultButton = ResolveTreeButton(_root, _defaultButton);
                        wp == VK_RETURN && defaultButton && defaultButton->Invoke(*this, false))
                    {
                        return 0;
                    }
                    if (Button* const cancelButton = ResolveTreeButton(_root, _cancelButton);
                        wp == VK_ESCAPE && cancelButton && cancelButton->Invoke(*this, false))
                    {
                        return 0;
                    }
                    if (wp == VK_ESCAPE && _onEscape)
                    {
                        const auto onEscape = _onEscape;
                        if ((*onEscape)())
                        {
                            return 0;
                        }
                    }
                }
                if (wp == VK_RETURN || wp == VK_SPACE)
                    if (Control* const characterOwner = RevalidateInteractiveDispatchedControl(keyTargetLifetime, _root.get(), keyTarget);
                        characterOwner && characterOwner == _focusedControl && characterOwner->SupportsTextInput())
                        AllowTranslatedCharacter();
                // A focused editor takes the character a printable key produces (its WM_CHAR follows), so the key-down
                // is not the application's as well. Preserve the guarded Space character permission before this return.
                if (msg == WM_KEYDOWN && ! ModifiersContainAlt(modifiers) && ! ModifiersContainCtrl(modifiers) && _focusedControl &&
                    _focusedControl->AcceptsTypedText() && KeyProducesPrintableCharacter(static_cast<UINT>(wp)))
                {
                    return 0;
                }
            }
            handled = false;
            return 0;
        }
        case WM_KEYUP:
        case WM_SYSKEYUP:
            UpdateModifierStateForKey(static_cast<UINT>(wp), false, msg == WM_SYSKEYUP);
            {
                UINT modifiers = GetModifierState();
                if (msg == WM_SYSKEYUP && wp != VK_F10 && wp != VK_MENU)
                {
                    modifiers |= kModifierAlt;
                }
                if (_textInputBackend == TextInputBackend::Native && _imeSession.composing && _focusedControl && _focusedControl == _nativeTextInputControl &&
                    _focusedControl->SupportsTextInput() && NativeImeCompositionOwnsKey(static_cast<UINT>(wp), modifiers))
                {
                    handled = true;
                    return 0;
                }
                Control* const keyTarget                   = _focusedControl;
                const std::weak_ptr<int> keyTargetLifetime = keyTarget ? keyTarget->GetLifetimeToken() : std::weak_ptr<int>{};
                const auto inputStartedAt                  = std::chrono::steady_clock::now();
                const uint64_t synchronizationsBefore      = _nativeTextInputEventCounters.synchronizationCount;
                const bool controlHandled                  = keyTarget && keyTarget->OnKeyUp(*this, static_cast<UINT>(wp), modifiers);
                Control* const liveKeyTarget               = RevalidateInteractiveDispatchedControl(keyTargetLifetime, _root.get(), keyTarget);
                if (! liveKeyTarget && keyTarget == _focusedControl)
                {
                    PruneStaleInteractionState();
                }
                if (controlHandled)
                {
                    handled = true;
                    if (_textInputBackend == TextInputBackend::Native && liveKeyTarget && liveKeyTarget == _focusedControl &&
                        liveKeyTarget->SupportsTextInput())
                    {
                        SyncNativeTextInputAfterDispatch(liveKeyTarget, synchronizationsBefore);
                        RecordNativeTextInputKeyToStateMetric(inputStartedAt, L"native-keyup", static_cast<uint64_t>(wp), modifiers);
                    }
                    return 0;
                }
            }
            handled = false;
            return 0;
        case WM_GETTEXTLENGTH:
        case WM_GETTEXT:
        case WM_SETTEXT: return 0; // Caption messages belong to the application's window procedure.
        case EM_GETSEL:
        case EM_SETSEL:
        case EM_REPLACESEL:
        case WM_COPY:
        case WM_CUT:
        case WM_PASTE:
        case WM_CLEAR:
        case WM_UNDO:
        {
            LRESULT result = 0;
            handled        = HandleNativeTextInputEditMessage(msg, wp, lp, result);
            if (handled)
            {
                return result;
            }
            handled = true;
            return DefWindowProcW(hwnd, msg, wp, lp);
        }
        case WM_IME_STARTCOMPOSITION:
        case WM_IME_COMPOSITION:
        case WM_IME_ENDCOMPOSITION: handled = HandleNativeTextInputImeMessage(msg, wp, lp); return 0;
        case WM_CHAR:
            handled = true;
            SetInputModality(InputModality::Keyboard);
            static_cast<void>(RouteFocusedCharInput(static_cast<wchar_t>(wp), GetModifierState(), L"native-char"));
            return 0;
        case WM_SYSCHAR:
            handled = true;
            SetInputModality(InputModality::Keyboard);
            if (HandleMnemonic(static_cast<wchar_t>(wp)))
            {
                return 0;
            }
            // Alt with a character that names no mnemonic is the system's, as over a Win32 edit control: Alt+Space opens
            // the window menu and a menu bar takes its access keys. An editor never types it (AltGr arrives as WM_CHAR).
            handled = false;
            return 0;
        case WM_CAPTURECHANGED:
        {
            handled = true;
            if (_releasingTooltipDismissCapture)
            {
                return 0;
            }
            if (HandleTooltipInspectionPointer(msg, D2D1::Point2F()))
            {
                return 0;
            }
            // Another window took the capture (a menu loop, a drag and drop, a modal size or move): every touch and pen contact
            // ends too (W5.8), each control told once. The host's own release (lParam NULL) ends only the host's capture.
            const Control* const told = _capturedControl;
            CancelCapturedControlInteraction();
            if (const HWND gaining = reinterpret_cast<HWND>(lp); gaining && gaining != hwnd && hostCall.IsAlive() && _hwnd == hwnd)
                ResetPointerContacts(true, told);
            else if (! gaining && hostCall.IsAlive())
                _mouseHeld = false; // W5.8 review 5: the release of a held mouse press may never come here
            if (! hostCall.IsAlive() || _hwnd != hwnd)
                return 0;
            // The capture-lost callback runs application code, which may remove or replace the hovered control. Resolve
            // the hover observer through the live tree before touching it; a removed control is never dereferenced.
            if (_hoveredControl)
            {
                Control* const oldHover = IsControlInTree(_root.get(), _hoveredControl) ? _hoveredControl : nullptr;
                _hoveredControl         = nullptr;
                if (oldHover)
                {
                    const std::weak_ptr<int> oldHoverLifetime = oldHover->GetLifetimeToken();
                    static_cast<void>(TryControlCallback([&] { oldHover->OnHoverChanged(*this, false); }));
                    if (Control* const liveOldHover = RevalidateDispatchedControl(oldHoverLifetime, _root.get(), oldHover))
                    {
                        static_cast<void>(TryControlCallback([&] { liveOldHover->OnMouseLeave(*this); }));
                    }
                }
            }
            // This is internal cleanup caused by capture changing; it must not invalidate an
            // InspectTooltip transaction whose capture-cancel callback is still running.
            static_cast<void>(_tooltipLayer.Clear());
            OnTooltipScheduleChanged();
            Invalidate();
            return 0;
        }
        case WM_CANCELMODE:
        {
            handled = true;
            if (HandleTooltipInspectionPointer(msg, D2D1::Point2F()))
            {
                return 0;
            }
            // Every touch and pen contact ends with the mouse's gesture (W5.8), each control told once.
            const Control* const told = _capturedControl;
            CancelCapturedControlInteraction();
            if (! hostCall.IsAlive() || _hwnd != hwnd)
                return 0;
            ResetPointerContacts(true, told);
            if (! hostCall.IsAlive() || _hwnd != hwnd)
                return 0;
            ClearPendingPointerDoubleClick();
            ClearTooltip();
            return 0;
        }
        case WM_NCDESTROY:
            handled = true;
            ReleaseMouseCapture();
            static_cast<void>(DrainPostedPayloadsForWindow(hwnd));
            Detach();
            return 0;
    }
    return 0;
}

// DWrite text formats are device-independent and do NOT need to be recreated on DPI changes.
// They are only cleared on Detach() when the ControlHost is fully torn down.
// DPI scaling is handled by the D2D device context, not by recreating text formats.
catch (const std::bad_alloc&)
{
    Failure::FailAllocation();
}
catch (const std::exception&)
{
    Failure::FailUnexpected();
}

bool ControlHost::EnsureDeviceIndependentResources() const noexcept
{
    const Failure::Scope failureScope;
    if (_embedded && ! _dwriteFactory)
        return false;
    if (! _dwriteFactory)
    {
        if (_hwnd)
        {
            if (! EnsureSharedWindowHostGraphicsResources())
            {
                return false;
            }
            _dwriteFactory = GetSharedWindowHostGraphicsResources().dwriteFactory;
        }
        else
        {
            // A host that is not attached only measures and lays out text. It borrows the
            // process-shared DirectWrite factory, the same object the thread's graphics pool
            // holds, and creates no pool: only the last attachment's detach releases a pool,
            // so one created here would outlive this host and its default adapter policy
            // would refuse every later forced-WARP attachment on this thread.
            const HRESULT hr = Detail::CreateHostWriteFactory(_dwriteFactory.put());
            if (FAILED(hr) || ! _dwriteFactory)
            {
                Debug::Error(L"DxUi::ControlHost: unattached DWriteCreateFactory failed: 0x{:08X}", hr);
                _dwriteFactory.reset();
                return false;
            }
        }
        ++_typographyRevision;
    }
    if (! _dwriteFactory)
    {
        return false;
    }
    if (! _bodyTextFormat)
    {
        const Typography::Spec spec = Typography::GetSpec(FontRole::Body);
        const HRESULT hr            = CountedCreateTypographyTextFormat(_dwriteFactory.get(), spec, _bodyTextFormat.addressof());
        if (FAILED(hr) || ! _bodyTextFormat)
        {
            Debug::Error(L"DxUi::ControlHost: CreateTextFormat failed for body text: 0x{:08X}", hr);
            return false;
        }
    }
    if (! _bodyStrongTextFormat)
    {
        const Typography::Spec spec = Typography::GetSpec(FontRole::BodyStrong);
        const HRESULT hr            = CountedCreateTypographyTextFormat(_dwriteFactory.get(), spec, _bodyStrongTextFormat.addressof());
        if (FAILED(hr) || ! _bodyStrongTextFormat)
        {
            Debug::Error(L"DxUi::ControlHost: CreateTextFormat failed for body-strong text: 0x{:08X}", hr);
            return false;
        }
    }
    if (! _bodyLargeTextFormat)
    {
        const Typography::Spec spec = Typography::GetSpec(FontRole::BodyLarge);
        const HRESULT hr            = CountedCreateTypographyTextFormat(_dwriteFactory.get(), spec, _bodyLargeTextFormat.addressof());
        if (FAILED(hr) || ! _bodyLargeTextFormat)
        {
            Debug::Error(L"DxUi::ControlHost: CreateTextFormat failed for body-large text: 0x{:08X}", hr);
            return false;
        }
    }
    if (! _listItemTextFormat)
    {
        const Typography::Spec spec = Typography::GetSpec(FontRole::ListItem);
        const HRESULT hr            = CountedCreateTypographyTextFormat(_dwriteFactory.get(), spec, _listItemTextFormat.addressof());
        if (FAILED(hr) || ! _listItemTextFormat)
        {
            Debug::Error(L"DxUi::ControlHost: CreateTextFormat failed for list-item text: 0x{:08X}", hr);
            return false;
        }
    }
    if (! _titleTextFormat)
    {
        const Typography::Spec spec = Typography::GetSpec(FontRole::Title);
        const HRESULT hr            = CountedCreateTypographyTextFormat(_dwriteFactory.get(), spec, _titleTextFormat.addressof());
        if (FAILED(hr) || ! _titleTextFormat)
        {
            Debug::Error(L"DxUi::ControlHost: CreateTextFormat failed for title text: 0x{:08X}", hr);
            return false;
        }
    }
    if (! _subtitleTextFormat)
    {
        const Typography::Spec spec = Typography::GetSpec(FontRole::Subtitle);
        const HRESULT hr            = CountedCreateTypographyTextFormat(_dwriteFactory.get(), spec, _subtitleTextFormat.addressof());
        if (FAILED(hr) || ! _subtitleTextFormat)
        {
            Debug::Error(L"DxUi::ControlHost: CreateTextFormat failed for subtitle text: 0x{:08X}", hr);
            return false;
        }
    }
    if (! _titleLargeTextFormat)
    {
        const Typography::Spec spec = Typography::GetSpec(FontRole::TitleLarge);
        const HRESULT hr            = CountedCreateTypographyTextFormat(_dwriteFactory.get(), spec, _titleLargeTextFormat.addressof());
        if (FAILED(hr) || ! _titleLargeTextFormat)
        {
            Debug::Error(L"DxUi::ControlHost: CreateTextFormat failed for title-large text: 0x{:08X}", hr);
            return false;
        }
    }
    if (! _displayTextFormat)
    {
        const Typography::Spec spec = Typography::GetSpec(FontRole::Display);
        const HRESULT hr            = CountedCreateTypographyTextFormat(_dwriteFactory.get(), spec, _displayTextFormat.addressof());
        if (FAILED(hr) || ! _displayTextFormat)
        {
            Debug::Error(L"DxUi::ControlHost: CreateTextFormat failed for display text: 0x{:08X}", hr);
            return false;
        }
    }
    if (! _headerTextFormat)
    {
        const Typography::Spec spec = Typography::GetSpec(FontRole::Header);
        const HRESULT hr            = CountedCreateTypographyTextFormat(_dwriteFactory.get(), spec, _headerTextFormat.addressof());
        if (FAILED(hr) || ! _headerTextFormat)
        {
            Debug::Error(L"DxUi::ControlHost: CreateTextFormat failed for header text: 0x{:08X}", hr);
            return false;
        }
    }
    if (! _smallTextFormat)
    {
        const Typography::Spec spec = Typography::GetSpec(FontRole::Small);
        const HRESULT hr            = CountedCreateTypographyTextFormat(_dwriteFactory.get(), spec, _smallTextFormat.addressof());
        if (FAILED(hr) || ! _smallTextFormat)
        {
            Debug::Error(L"DxUi::ControlHost: CreateTextFormat failed for small text: 0x{:08X}", hr);
            return false;
        }
    }
    if (! _fluentIconFontAvailabilityChecked)
    {
        _fluentIconFontAvailable           = HasFontFamily(_dwriteFactory.get(), Typography::kSegoeFluentIconsFamily);
        _fluentIconFontAvailabilityChecked = true;
    }
    if (_fluentIconFontAvailable && ! _iconTextFormat)
    {
        const Typography::Spec spec = Typography::GetSpec(FontRole::Icon);
        const HRESULT hr            = CountedCreateTypographyTextFormat(_dwriteFactory.get(), spec, _iconTextFormat.addressof());
        if (FAILED(hr) || ! _iconTextFormat)
        {
            Debug::Warning(L"DxUi::ControlHost: CreateTextFormat failed for fluent icon text: 0x{:08X}", hr);
            _fluentIconFontAvailable = false;
            _iconTextFormat.reset();
        }
    }
    if (_fluentIconFontAvailable && ! _heroIconTextFormat)
    {
        const Typography::Spec spec = Typography::GetSpec(FontRole::HeroIcon);
        const HRESULT hr            = CountedCreateTypographyTextFormat(_dwriteFactory.get(), spec, _heroIconTextFormat.addressof());
        if (FAILED(hr) || ! _heroIconTextFormat)
        {
            Debug::Warning(L"DxUi::ControlHost: CreateTextFormat failed for fluent hero icon text: 0x{:08X}", hr);
            _heroIconTextFormat.reset();
        }
    }
    if (_fluentIconFontAvailable && ! _iconLargeTextFormat)
    {
        const Typography::Spec spec = Typography::GetSpec(FontRole::IconLarge);
        const HRESULT hr            = CountedCreateTypographyTextFormat(_dwriteFactory.get(), spec, _iconLargeTextFormat.addressof());
        if (FAILED(hr) || ! _iconLargeTextFormat)
        {
            Debug::Warning(L"DxUi::ControlHost: CreateTextFormat failed for fluent large icon text: 0x{:08X}", hr);
            _iconLargeTextFormat.reset();
        }
    }
    if (! _monoTextFormat)
    {
        const Typography::Spec spec = Typography::GetSpec(FontRole::Monospace);
        const HRESULT hr            = CountedCreateTypographyTextFormat(_dwriteFactory.get(), spec, _monoTextFormat.addressof());
        if (FAILED(hr) || ! _monoTextFormat)
        {
            Debug::Error(L"DxUi::ControlHost: CreateTextFormat failed for monospace text: 0x{:08X}", hr);
            return false;
        }
    }
    return true;
}

namespace
{
// Not a FontSmoothing value: the setting has not been read yet.
constexpr uint8_t kFontSmoothingUnread = 0xFFu;
std::atomic<uint8_t> fontSmoothing{kFontSmoothingUnread};
#if DXUI_ENABLE_DIAGNOSTICS
std::atomic<bool> fontSmoothingOverridden{false};
std::atomic<uint8_t> fontSmoothingOverride{static_cast<uint8_t>(FontSmoothing::ClearType)};
#endif

[[nodiscard]] FontSmoothing ReadFontSmoothingSetting() noexcept
{
#if DXUI_ENABLE_DIAGNOSTICS
    if (fontSmoothingOverridden.load(std::memory_order_acquire))
        return static_cast<FontSmoothing>(fontSmoothingOverride.load(std::memory_order_relaxed));
#endif
    BOOL enabled = TRUE;
    if (SystemParametersInfoW(SPI_GETFONTSMOOTHING, 0u, &enabled, 0u) != FALSE && enabled == FALSE)
        return FontSmoothing::Off;
    UINT type = FE_FONTSMOOTHINGCLEARTYPE;
    if (SystemParametersInfoW(SPI_GETFONTSMOOTHINGTYPE, 0u, &type, 0u) != FALSE && type == FE_FONTSMOOTHINGSTANDARD)
        return FontSmoothing::Standard;
    return FontSmoothing::ClearType;
}
} // namespace

FontSmoothing ResolveFontSmoothing() noexcept
{
    uint8_t value = fontSmoothing.load(std::memory_order_relaxed);
    if (value == kFontSmoothingUnread)
    {
        value = static_cast<uint8_t>(ReadFontSmoothingSetting());
        fontSmoothing.store(value, std::memory_order_relaxed);
    }
    return static_cast<FontSmoothing>(value);
}

bool RefreshFontSmoothing() noexcept
{
    const uint8_t value = static_cast<uint8_t>(ReadFontSmoothingSetting());
    return fontSmoothing.exchange(value, std::memory_order_relaxed) != value;
}

#if DXUI_ENABLE_DIAGNOSTICS
void DebugSetFontSmoothingForTest(std::optional<FontSmoothingForTest> smoothing) noexcept
{
    fontSmoothingOverride.store(static_cast<uint8_t>(smoothing.value_or(FontSmoothingForTest::ClearType)), std::memory_order_relaxed);
    fontSmoothingOverridden.store(smoothing.has_value(), std::memory_order_release);
    static_cast<void>(RefreshFontSmoothing());
}
#endif

bool TextAntialiasModeAcceptsRenderingMode(D2D1_TEXT_ANTIALIAS_MODE antialias, DWRITE_RENDERING_MODE renderingMode) noexcept
{
    if (antialias == D2D1_TEXT_ANTIALIAS_MODE_DEFAULT)
        return true;
    if (renderingMode == DWRITE_RENDERING_MODE_ALIASED)
        return antialias == D2D1_TEXT_ANTIALIAS_MODE_ALIASED;
    if (renderingMode == DWRITE_RENDERING_MODE_OUTLINE)
        return antialias != D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE;
    if (antialias == D2D1_TEXT_ANTIALIAS_MODE_ALIASED)
        return renderingMode == DWRITE_RENDERING_MODE_DEFAULT;
    return true;
}

HRESULT MakeTextRenderingParamsFor(IDWriteFactory* factory,
                                   IDWriteRenderingParams* source,
                                   D2D1_TEXT_ANTIALIAS_MODE antialias,
                                   IDWriteRenderingParams** result) noexcept
{
    if (! result)
        return E_POINTER;
    *result = nullptr;
    if (! factory || ! source)
        return E_INVALIDARG;
    if (TextAntialiasModeAcceptsRenderingMode(antialias, source->GetRenderingMode()))
    {
        source->AddRef();
        *result = source;
        return S_OK;
    }
    return CountedCreateCustomRenderingParams(factory,
                                              source->GetGamma(),
                                              source->GetEnhancedContrast(),
                                              source->GetClearTypeLevel(),
                                              source->GetPixelGeometry(),
                                              DWRITE_RENDERING_MODE_DEFAULT,
                                              result);
}

void ControlHost::ResetTextRenderingBinding() noexcept
{
    // A new device context starts with the default antialias mode and no parameters.
    _textRenderingParamsBound = nullptr;
    _textAntialiasModeApplied = D2D1_TEXT_ANTIALIAS_MODE_DEFAULT;
    _textRenderingApplied     = false;
}

bool ControlHost::ApplyTextRendering() noexcept
{
    if (! _d2dContext)
        return false;
    // An embedded surface is premultiplied and stays grayscale, so it does not read the setting.
    const FontSmoothing smoothing = _embedded ? FontSmoothing::ClearType : ResolveFontSmoothing();
    if (_textRenderingApplied && ! _textRenderingParamsStale && _textRenderingSmoothingApplied == static_cast<uint8_t>(smoothing))
        return false;

    // Direct2D's default already gives ClearType on the opaque (IGNORE) swap chain and grayscale on a premultiplied target;
    // only an opaque target whose user turned ClearType off needs an explicit mode. Embedded keeps its explicit grayscale.
    D2D1_TEXT_ANTIALIAS_MODE antialias = D2D1_TEXT_ANTIALIAS_MODE_DEFAULT;
    if (_embedded)
        antialias = D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE;
    else if (_presentationMode == PresentationMode::HwndSwapChain && smoothing != FontSmoothing::ClearType)
        antialias = D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE;

    if (_textRenderingParamsStale || antialias != _textAntialiasModeApplied || ! _textRenderingApplied)
    {
        if (! _embedded)
            _textRenderingMonitor = _hwnd ? MonitorFromWindow(_hwnd, MONITOR_DEFAULTTONEAREST) : nullptr;
        wil::com_ptr_nothrow<IDWriteRenderingParams> params;
        if (_textRenderingMonitor && _dwriteFactory)
        {
            wil::com_ptr_nothrow<IDWriteRenderingParams> monitorParams;
            HRESULT hr = CountedCreateMonitorRenderingParams(_dwriteFactory, _textRenderingMonitor, monitorParams.put());
            if (SUCCEEDED(hr))
                hr = MakeTextRenderingParamsFor(_dwriteFactory.get(), monitorParams.get(), antialias, params.put());
            if (FAILED(hr))
            {
                // Without parameters the context draws as it did before any were bound.
                Debug::Warning(L"DxUi::ControlHost: monitor rendering parameters unavailable: 0x{:08X}", hr);
                params.reset();
            }
        }
        _textRenderingParams      = std::move(params);
        _textRenderingParamsStale = false;
    }

    if (! _textRenderingApplied || antialias != _textAntialiasModeApplied)
        _d2dContext->SetTextAntialiasMode(antialias);
    if (_textRenderingParams.get() != _textRenderingParamsBound)
    {
        ++Detail::Work().text.setTextRenderingParams;
        _d2dContext->SetTextRenderingParams(_textRenderingParams.get());
        _textRenderingParamsBound = _textRenderingParams.get();
    }
    _textAntialiasModeApplied      = antialias;
    _textRenderingSmoothingApplied = static_cast<uint8_t>(smoothing);
    _textRenderingApplied          = true;
    return true;
}

void ControlHost::RefreshTextRenderingSetting(WPARAM action) noexcept
{
    const bool changed = RefreshFontSmoothing();
    // A font-smoothing change, including ClearType tuning (contrast, orientation), reads the monitor's parameters again.
    const bool smoothingAction = action == SPI_SETFONTSMOOTHING || action == SPI_SETFONTSMOOTHINGTYPE || action == SPI_SETFONTSMOOTHINGCONTRAST ||
                                 action == SPI_SETFONTSMOOTHINGORIENTATION;
    if (changed || smoothingAction)
        _textRenderingParamsStale = true;
    if (_textRenderingApplied && (_textRenderingParamsStale || _textRenderingSmoothingApplied != static_cast<uint8_t>(ResolveFontSmoothing())))
        Invalidate();
}

void ControlHost::NoteTextRenderingMonitorMayHaveChanged(bool dpiChanged) noexcept
{
    if (! _hwnd || _embedded)
        return;
    if (dpiChanged || MonitorFromWindow(_hwnd, MONITOR_DEFAULTTONEAREST) != _textRenderingMonitor)
    {
        _textRenderingParamsStale = true;
        if (! dpiChanged && _textRenderingApplied)
            Invalidate();
    }
}

bool ControlHost::EnsureDeviceResources() noexcept
{
    const Failure::Scope failureScope;
    if (_embedded)
        return _d3dDevice && _d2dContext && _d2dFactory;
    SharedWindowHostGraphicsResources& shared = GetSharedWindowHostGraphicsResources();
    if (_sharedGraphicsGeneration != 0u && _sharedGraphicsGeneration != shared.generation)
    {
        ReleaseTopLevelDxgiFactory();
        CancelPreparedContent();
        CancelPreparedVisualContent();
        // W5.9: the layers were made on the old device and go with its target, uncommitted: the new chain's first present and its
        // content commit replace everything the old target showed (round 2a, review finding 6).
        CompositionLayersAccess::ReleaseAll(*this, false);
        DiscardSizeDependentResources(L"shared-generation-change");
        // A new device: the brushes of the old device context go with it.
        ReleaseBrushes();
        _fallbackBrush.reset();
        _dcompVisual.reset();
        _dcompTarget.reset();
        _dcompDevice.reset();
        _d2dContext.reset();
        _d2dDevice.reset();
        _d2dFactory.reset();
        _dwriteFactory.reset();
        ++_typographyRevision;
        _d3dContext.reset();
        _d3dDevice.reset();
        _sharedGraphicsGeneration = 0u;
    }

    if (_d3dDevice && _d2dContext && _d2dFactory && _sharedGraphicsGeneration == shared.generation)
    {
        return true;
    }

    if (! EnsureSharedWindowHostGraphicsResources())
    {
        return false;
    }

    _d3dDevice    = shared.d3dDevice;
    _d3dContext   = shared.d3dContext;
    _d2dFactory   = shared.d2dFactory;
    _d2dDevice    = shared.d2dDevice;
    _featureLevel = shared.featureLevel;

    if (_presentationMode == PresentationMode::CompositionSwapChain)
    {
        if (! EnsureSharedWindowHostCompositionDevice())
        {
            return false;
        }

        SharedWindowHostGraphicsResources& refreshedShared = GetSharedWindowHostGraphicsResources();
        _dcompDevice                                       = refreshedShared.dcompDevice;
        if (! _dcompDevice)
        {
            return false;
        }
    }

    const HRESULT hrContext = CountedCreateDeviceContext(_d2dDevice, D2D1_DEVICE_CONTEXT_OPTIONS_NONE, _d2dContext.addressof());
    if (FAILED(hrContext) || ! _d2dContext)
    {
        Debug::Error(L"DxUi::ControlHost: ID2D1Device::CreateDeviceContext failed: 0x{:08X}", hrContext);
        _d2dDevice.reset();
        _d2dFactory.reset();
        _d3dContext.reset();
        _d3dDevice.reset();
        return false;
    }

    _sharedGraphicsGeneration = shared.generation;
    ++_resourceGeneration;
    ResetTextRenderingBinding();
    _d2dContext->SetUnitMode(D2D1_UNIT_MODE_DIPS);
    _d2dContext->SetDpi(static_cast<float>(_dpi), static_cast<float>(_dpi));
    RecreateBrushCache();
    return true;
}

bool ControlHost::EnsureSizeDependentResources(const bool allowHidden) noexcept
{
    const Failure::Scope failureScope;
    if (! _hwnd || _widthPx == 0u || _heightPx == 0u)
    {
        return false;
    }
    // W9.2: inside a frame (a caller re-entered from it) the frame's chain and target are what they are: nothing is created,
    // resized or discarded until it has ended.
    if (_frameInFlight)
        return (_frameEndWork & FrameEndWork::kTeardown) == 0u && _swapChain && _targetBitmap;

    if (_nativeRedrawSuppressed || (! allowHidden && ! IsSwapChainActiveHostWindow(_hwnd, _widthPx, _heightPx)))
    {
        // Window is invisible or zero-sized.  Skip rendering but keep
        // existing resources alive — WM_SETREDRAW FALSE temporarily
        // hides children without a matching WM_SHOWWINDOW TRUE on
        // restore.  Destroying the swap chain here would permanently
        // break rendering until a full recreation event.
        return false;
    }

    if (! EnsureDeviceIndependentResources() || ! EnsureDeviceResources())
    {
        return false;
    }

    const auto recoverDeviceLoss = [&](HRESULT failure) noexcept
    {
        if (! IsDeviceLossHResult(failure))
            return;
        DiscardSizeDependentResources(L"size-resource-device-lost");
        DiscardDeviceResources();
        ResetSharedWindowHostGraphicsResources();
        RequireWholeFrame(WholeFrame::kBufferReset);
        ScheduleRecoveryRetry();
    };
    const auto injected = [&](unsigned stage, HRESULT actual) noexcept
    {
#if DXUI_ENABLE_DIAGNOSTICS
        if (_debugSizeResourceFailureStage == stage)
        {
            _debugSizeResourceFailureStage = 0u;
            return _debugSizeResourceFailure;
        }
#else
        static_cast<void>(stage);
#endif
        return actual;
    };
    if (! _swapChain)
    {
        wil::com_ptr_nothrow<IDXGIFactory2> swapChainFactory;
        HWND topLevelHwnd           = nullptr;
        bool topLevelAssociated     = false;
        uint64_t topLevelGeneration = 0u;
        if (_presentationMode == PresentationMode::CompositionSwapChain)
        {
            const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
            const SharedWindowHostGraphicsResources& lockedShared = GetSharedWindowHostGraphicsResourcesLocked(GetCurrentThreadId());
            swapChainFactory                                      = lockedShared.dxgiFactory;
        }
        else
        {
            topLevelHwnd = GetAncestor(_hwnd, GA_ROOT);
            if (! topLevelHwnd)
            {
                topLevelHwnd = _hwnd;
            }
            const DWORD currentThreadId = GetCurrentThreadId();
            wil::com_ptr_nothrow<IDXGIFactory2> retiredFactory;
            uint64_t expectedGeneration = 0u;
            bool needCreateFactory      = false;
            {
                const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
                auto& resourcesByThread                      = GetSharedWindowHostGraphicsResourcesByThread();
                SharedWindowHostGraphicsResources& resources = GetSharedWindowHostGraphicsResourcesLocked(currentThreadId);
                if (_topLevelFactoryHwnd &&
                    (_topLevelFactoryThreadId != currentThreadId || _topLevelFactoryHwnd != topLevelHwnd || _topLevelFactoryGeneration != resources.generation))
                {
                    if (const auto threadIt = resourcesByThread.find(_topLevelFactoryThreadId);
                        threadIt != resourcesByThread.end() && _topLevelFactoryGeneration == threadIt->second.generation)
                    {
                        auto& map = threadIt->second.topLevelDxgiFactories;
                        if (const auto oldIt = map.find(_topLevelFactoryHwnd); oldIt != map.end())
                        {
                            if (oldIt->second.refCount > 1u)
                            {
                                --oldIt->second.refCount;
                            }
                            else
                            {
                                retiredFactory = std::move(oldIt->second.factory);
                                map.erase(oldIt);
                            }
                        }
                    }
                    _topLevelFactoryHwnd       = nullptr;
                    _topLevelFactoryGeneration = 0u;
                    _topLevelFactoryThreadId   = 0u;
                }
                expectedGeneration = resources.generation;
                if (const auto it = resources.topLevelDxgiFactories.find(topLevelHwnd); it != resources.topLevelDxgiFactories.end() && it->second.factory)
                {
                    if (_topLevelFactoryHwnd != topLevelHwnd || _topLevelFactoryGeneration != resources.generation ||
                        _topLevelFactoryThreadId != currentThreadId)
                    {
                        ++it->second.refCount;
                        _topLevelFactoryHwnd       = topLevelHwnd;
                        _topLevelFactoryGeneration = resources.generation;
                        _topLevelFactoryThreadId   = currentThreadId;
                    }
                    swapChainFactory   = it->second.factory;
                    topLevelAssociated = it->second.associated;
                    topLevelGeneration = resources.generation;
                }
                else
                {
                    if (_topLevelFactoryHwnd == topLevelHwnd && _topLevelFactoryGeneration == resources.generation &&
                        _topLevelFactoryThreadId == currentThreadId)
                    {
                        _topLevelFactoryHwnd       = nullptr;
                        _topLevelFactoryGeneration = 0u;
                        _topLevelFactoryThreadId   = 0u;
                    }
                    needCreateFactory = true;
                }
            }
            retiredFactory.reset();

            if (needCreateFactory)
            {
                wil::com_ptr_nothrow<IDXGIFactory2> createdFactory;
                const HRESULT hrFactory = CreateDXGIFactory2(0u, IID_PPV_ARGS(createdFactory.addressof()));
                if (FAILED(hrFactory) || ! createdFactory)
                {
                    Debug::Error(L"DxUi::ControlHost: CreateDXGIFactory2 failed for top-level HWND 0x{:X}: 0x{:08X}",
                                 reinterpret_cast<uintptr_t>(topLevelHwnd),
                                 hrFactory);
                    return false;
                }
                const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
                SharedWindowHostGraphicsResources& resources = GetSharedWindowHostGraphicsResourcesLocked(currentThreadId);
                if (resources.generation != expectedGeneration)
                {
                    return false;
                }
                auto& entry = resources.topLevelDxgiFactories[topLevelHwnd];
                if (! entry.factory)
                {
                    entry.factory             = std::move(createdFactory);
                    entry.refCount            = 1u;
                    entry.associationAttempts = 0u;
                    entry.associated          = false;
                }
                else
                {
                    ++entry.refCount;
                }
                _topLevelFactoryHwnd       = topLevelHwnd;
                _topLevelFactoryGeneration = resources.generation;
                _topLevelFactoryThreadId   = currentThreadId;
                swapChainFactory           = entry.factory;
                topLevelAssociated         = entry.associated;
                topLevelGeneration         = resources.generation;
            }
        }
        if (! swapChainFactory)
        {
            return false;
        }

        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width            = std::max<UINT>(1u, _widthPx);
        desc.Height           = std::max<UINT>(1u, _heightPx);
        desc.Format           = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage      = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount      = 2;
        desc.Scaling          = DXGI_SCALING_STRETCH;
        desc.SwapEffect       = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        desc.AlphaMode        = _presentationMode == PresentationMode::CompositionSwapChain ? DXGI_ALPHA_MODE_PREMULTIPLIED : DXGI_ALPHA_MODE_IGNORE;
        // W3.6: a frame-latency waitable object paces presentation; the same flag goes to every ResizeBuffers.
        desc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;

        HRESULT hrSwapChain    = E_FAIL;
        const auto createChain = [&]() noexcept
        {
            return _presentationMode == PresentationMode::CompositionSwapChain
                       ? swapChainFactory->CreateSwapChainForComposition(_d3dDevice.get(), &desc, nullptr, _swapChain.addressof())
                       : swapChainFactory->CreateSwapChainForHwnd(_d3dDevice.get(), _hwnd, &desc, nullptr, nullptr, _swapChain.addressof());
        };
        hrSwapChain = createChain();
        if ((FAILED(hrSwapChain) || ! _swapChain) && ! IsDeviceLossHResult(hrSwapChain))
        {
            // A chain refused the waitable object: present unpaced, as before W3.6.
            Debug::Warning(L"DxUi::ControlHost: swap chain with a frame-latency waitable object failed (0x{:08X}); retrying unpaced", hrSwapChain);
            _swapChain.reset();
            desc.Flags  = 0u;
            hrSwapChain = createChain();
        }
        if (_presentationMode == PresentationMode::CompositionSwapChain)
        {
            if (SUCCEEDED(hrSwapChain) && _swapChain)
            {
                if (! _dcompDevice)
                {
                    Debug::Error(L"DxUi::ControlHost: composition swap chain created without DirectComposition device.");
                    _swapChain.reset();
                    return false;
                }

                if (! _dcompTarget)
                {
                    const HRESULT hrTarget = _dcompDevice->CreateTargetForHwnd(_hwnd, TRUE, _dcompTarget.addressof());
                    if (FAILED(hrTarget) || ! _dcompTarget)
                    {
                        Debug::Error(L"DxUi::ControlHost: IDCompositionDesktopDevice::CreateTargetForHwnd failed: 0x{:08X}", hrTarget);
                        _swapChain.reset();
                        return false;
                    }
                }

                if (! _dcompVisual)
                {
                    const HRESULT hrVisual = _dcompDevice->CreateVisual(_dcompVisual.addressof());
                    if (FAILED(hrVisual) || ! _dcompVisual)
                    {
                        Debug::Error(L"DxUi::ControlHost: IDCompositionDesktopDevice::CreateVisual failed: 0x{:08X}", hrVisual);
                        _swapChain.reset();
                        return false;
                    }
                }

                // W9.2: the visual takes this chain as its content, and the change is committed, only once a frame has been
                // presented into it (CommitPendingCompositionContent), so the compositor never shows a chain without a frame.
                const HRESULT hrSetRoot = _dcompTarget->SetRoot(_dcompVisual.get());
                if (FAILED(hrSetRoot))
                {
                    Debug::Error(L"DxUi::ControlHost: DirectComposition visual setup failed ({:08X})", hrSetRoot);
                    _dcompVisual.reset();
                    _dcompTarget.reset();
                    _swapChain.reset();
                    return false;
                }
                _compositionContent = CompositionContent::AwaitingPresent;
            }
        }
        hrSwapChain = injected(1u, hrSwapChain);
        if (FAILED(hrSwapChain) || ! _swapChain)
        {
            Debug::Error(L"DxUi::ControlHost: {} failed: 0x{:08X}",
                         _presentationMode == PresentationMode::CompositionSwapChain ? L"CreateSwapChainForComposition" : L"CreateSwapChainForHwnd",
                         hrSwapChain);
            _compositionContent = CompositionContent::None;
            _swapChain.reset();
            recoverDeviceLoss(hrSwapChain);
            return false;
        }
        if (_presentationMode == PresentationMode::HwndSwapChain && ! topLevelAssociated)
        {
            {
                const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
                SharedWindowHostGraphicsResources& resources = GetSharedWindowHostGraphicsResourcesLocked(GetCurrentThreadId());
                if (resources.generation == topLevelGeneration)
                {
                    if (const auto it = resources.topLevelDxgiFactories.find(topLevelHwnd); it != resources.topLevelDxgiFactories.end())
                    {
                        ++it->second.associationAttempts;
                    }
                }
            }
            HRESULT association = S_OK;
#if DXUI_ENABLE_DIAGNOSTICS
            if (_debugSizeResourceFailureStage == 5u)
            {
                association = injected(5u, S_OK);
            }
            else
#endif
            {
                association = swapChainFactory->MakeWindowAssociation(topLevelHwnd, DXGI_MWA_NO_ALT_ENTER);
            }
            if (FAILED(association))
            {
                if (IsDeviceLossHResult(association))
                {
                    Debug::Error(L"DxUi::ControlHost: MakeWindowAssociation failed with device loss: 0x{:08X}", association);
                    _swapChain.reset();
                    recoverDeviceLoss(association);
                    return false;
                }
                Debug::Warning(L"DxUi::ControlHost: MakeWindowAssociation failed recoverably: 0x{:08X}", association);
            }
            else
            {
                const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
                SharedWindowHostGraphicsResources& resources = GetSharedWindowHostGraphicsResourcesLocked(GetCurrentThreadId());
                if (resources.generation == topLevelGeneration)
                {
                    if (const auto it = resources.topLevelDxgiFactories.find(topLevelHwnd); it != resources.topLevelDxgiFactories.end())
                    {
                        it->second.associated = true;
                    }
                }
            }
        }
        ++Detail::Work().frame.swapChains;

        _releasedWhileUnseen = false; // a usable chain again: the next unseen transition has something to release
        _unseenTrimOwed      = false;
        _swapChainFlags      = desc.Flags;
        _swapChainWidthPx    = desc.Width;
        _swapChainHeightPx   = desc.Height;
        BindFramePacer();
        // FLIP_SEQUENTIAL buffers have no valid retained contents on creation. The first present
        // must therefore draw and present the complete target, even when WM_PAINT is partial.
        RequireWholeFrame(WholeFrame::kBufferReset);
        _initialRootChildBatchPending = true;
    }

    const UINT desiredWidthPx  = std::max<UINT>(1u, _widthPx);
    const UINT desiredHeightPx = std::max<UINT>(1u, _heightPx);
    const bool sizeChanged     = _swapChainWidthPx != desiredWidthPx || _swapChainHeightPx != desiredHeightPx;
    if (! sizeChanged && _targetBitmap)
    {
        return true;
    }

    const auto createTargetBitmap = [&]() noexcept
    {
        wil::com_ptr_nothrow<IDXGISurface> surface;
        const HRESULT hrBuffer = injected(2u, _swapChain->GetBuffer(0u, IID_PPV_ARGS(surface.addressof())));
        if (FAILED(hrBuffer) || ! surface)
        {
            Debug::Error(L"DxUi::ControlHost: IDXGISwapChain1::GetBuffer failed: 0x{:08X}", hrBuffer);
            recoverDeviceLoss(hrBuffer);
            return false;
        }
        const D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,
                              _presentationMode == PresentationMode::CompositionSwapChain ? D2D1_ALPHA_MODE_PREMULTIPLIED : D2D1_ALPHA_MODE_IGNORE),
            static_cast<float>(_dpi),
            static_cast<float>(_dpi));
        const HRESULT hrBitmap = injected(3u, CountedCreateSwapChainTargetBitmap(_d2dContext, surface.get(), &props, _targetBitmap.addressof()));
        if (FAILED(hrBitmap) || ! _targetBitmap)
        {
            Debug::Error(L"DxUi::ControlHost: CreateBitmapFromDxgiSurface failed: 0x{:08X}", hrBitmap);
            recoverDeviceLoss(hrBitmap);
            return false;
        }
        // Brushes belong to the device context, not to its target: a new back buffer keeps them.
        _d2dContext->SetTarget(_targetBitmap.get());
        return true;
    };

    if (sizeChanged)
    {
        Debug::Warning(L"DxUi::ControlHost: ResizeBuffers hwnd=0x{:X}  {}x{} -> {}x{}",
                       reinterpret_cast<uintptr_t>(_hwnd),
                       _swapChainWidthPx,
                       _swapChainHeightPx,
                       desiredWidthPx,
                       desiredHeightPx);
        PrepareForSwapChainResize();
        HRESULT hrResize{};
#if DXUI_ENABLE_DIAGNOSTICS
        if (_debugSizeResourceFailureStage == 4u)
            hrResize = injected(4u, S_OK);
        else
#endif
            // The creation flags again: a waitable chain refuses ResizeBuffers without its flag (E_INVALIDARG). Resizing
            // neither adds nor removes a frame-latency unit, so a credit the pacer holds stays valid (W3.6).
            hrResize = _swapChain->ResizeBuffers(0u, desiredWidthPx, desiredHeightPx, DXGI_FORMAT_UNKNOWN, _swapChainFlags);
        if (FAILED(hrResize))
        {
#if DXUI_ENABLE_DIAGNOSTICS
            ++_debugResizeFailureCount;
#endif
            Debug::Warning(L"DxUi::ControlHost: ResizeBuffers failed; deferring swap-chain recreation to a later visible render: 0x{:08X}", hrResize);
            DiscardSizeDependentResources(L"resize-buffers-failed");
            if (IsDeviceLossHResult(hrResize))
            {
                DiscardDeviceResources();
                ResetSharedWindowHostGraphicsResources();
                RequireWholeFrame(WholeFrame::kBufferReset);
                ScheduleRecoveryRetry();
            }
            return false;
        }

        _swapChainWidthPx  = desiredWidthPx;
        _swapChainHeightPx = desiredHeightPx;
        if (_compositionContent == CompositionContent::AwaitingCommit)
            _compositionContent = CompositionContent::AwaitingPresent;
        // ResizeBuffers discards the previous back-buffer contents; repopulate them before dirty presents.
        RequireWholeFrame(WholeFrame::kBufferReset);
        _initialRootChildBatchPending = true;
#if DXUI_ENABLE_DIAGNOSTICS
        ++_debugResizeCount;
#endif
    }

    return createTargetBitmap();
}

void ControlHost::PrepareForSwapChainResize() noexcept
{
    // W9.2: the frame in flight draws into this target: it is let go when that frame has ended.
    if (_frameInFlight)
    {
        _frameEndWork |= FrameEndWork::kResetTarget;
        return;
    }
    // W5.9: the compositor layers are demoted at a resize, a DPI change and every discard (their subtrees paint in the main surface
    // again; the frame after these is whole); a visual goes once a presented frame holds its subtree (round 2a, review finding 6).
    CompositionLayersAccess::DemoteAll(*this);
    if (_d2dContext && _targetBitmap)
    {
        // EndDraw has already submitted D2D work.  Flushing the D2D context
        // after detaching the target leaves transient menu/preferences hosts in
        // D2DERR_WRONG_STATE; the D3D flush below releases the swap-chain buffer.
        _d2dContext->SetTarget(nullptr);
    }
    _targetBitmap.reset();
    // The brush cache survives: brushes are device-context resources, which DiscardDeviceResources clears.
    // Embedded hosts release only their own D2D targets/resources. The supplied immediate context can still
    // contain the application's bindings and queued work; native swap-chain retirement alone clears/flushes it.
    if (_d3dContext && ! _embedded)
    {
        _d3dContext->ClearState();
        _d3dContext->Flush();
        ++Detail::Work().memory.immediateContextFlushes;
    }
}

void ControlHost::DiscardSizeDependentResources(const std::wstring_view reason) noexcept
{
    // W9.2: the frame in flight presents through this chain: it is discarded when that frame has ended.
    if (_frameInFlight)
    {
        Debug::Info(L"DxUi::ControlHost: DiscardSizeDependentResources hwnd=0x{:X} reason={} waits for the frame in flight",
                    reinterpret_cast<uintptr_t>(_hwnd),
                    reason.empty() ? L"(unspecified)" : reason);
        _frameEndWork |= FrameEndWork::kDiscardSize;
        return;
    }
    Debug::Warning(L"DxUi::ControlHost: DiscardSizeDependentResources hwnd=0x{:X} reason={} size={}x{} swap={}x{} visible={} focused={} hovered={} captured={} "
                   L"textInput={}",
                   reinterpret_cast<uintptr_t>(_hwnd),
                   reason.empty() ? L"(unspecified)" : reason,
                   _widthPx,
                   _heightPx,
                   _swapChainWidthPx,
                   _swapChainHeightPx,
                   (_hwnd && IsWindowVisible(_hwnd) != FALSE) ? L"true" : L"false",
                   static_cast<const void*>(_focusedControl),
                   static_cast<const void*>(_hoveredControl),
                   static_cast<const void*>(_capturedControl),
                   HasActiveTextInput() ? L"true" : L"false");
    PrepareForSwapChainResize();
    ReleaseFramePacerChain();
    // A hide shrinks only at the WindowHost.HiddenRelease message it posted (ReleaseVideoMemoryWhileUnseen), never inside the
    // hide: DXGI ends the process inside ResizeBuffers on an HwndSwapChain whose window is being destroyed (seen on Windows 11,
    // WARP and hardware adapters), and a window DestroyWindow hides is destroyed before that message arrives.
    if (reason == L"hidden" && _swapChain && (_swapChainWidthPx > 1u || _swapChainHeightPx > 1u))
    {
        // W9.2: an immediate hide can leave the first flip's buffers charged to the retained device. The visual, target
        // and pacer are detached. Retire the large buffers without presenting again or waiting for the compositor.
        HRESULT shrink{};
#if DXUI_ENABLE_DIAGNOSTICS
        if (_debugSizeResourceFailureStage == 4u)
        {
            _debugSizeResourceFailureStage = 0u;
            shrink                         = _debugSizeResourceFailure;
        }
        else
#endif
            shrink = _swapChain->ResizeBuffers(0u, 1u, 1u, DXGI_FORMAT_UNKNOWN, _swapChainFlags);
        if (FAILED(shrink))
        {
#if DXUI_ENABLE_DIAGNOSTICS
            ++_debugResizeFailureCount;
#endif
            // Always release the chain. A hidden host must not arm a retry or reset the device of a visible peer.
            Debug::Warning(L"DxUi::ControlHost: shrinking the hidden swap chain before release failed: 0x{:08X}", shrink);
        }
    }
    _compositionContent = CompositionContent::None;
    _swapChain.reset();
    _swapChainWidthPx  = 0u;
    _swapChainHeightPx = 0u;
#if DXUI_ENABLE_DIAGNOSTICS
    ErasePresentedRecord(this); // the verifier no longer knows what the window presents
#endif
}

// W9.2 (Rendering_Win32Host.md, "Video memory"): called when the host's own window is minimized (WM_SIZE) or hidden
// (WM_WINDOWPOSCHANGED with SWP_HIDEWINDOW). Its show (WM_SIZE restored, WM_SHOWWINDOW) invalidates the whole window, and the
// render that follows creates the chain again and presents a whole frame (_forceFullPresentAfterBufferReset).
void ControlHost::ReleaseVideoMemoryWhileUnseen(std::wstring_view reason) noexcept
{
    CancelRecoveryRetry();
    if (_embedded || ! _hwnd || ! unseenVideoMemoryRelease)
        return;
    // A hide or minimize delivered while the host is inside its frame (a control's Paint, a nested message pump) releases when
    // that frame has ended (EndFrameInFlight): the frame presents through the chain and draws into its target until then.
    if (_frameInFlight)
    {
        _frameEndWork |= reason == L"minimized" ? FrameEndWork::kReleaseMinimized : FrameEndWork::kReleaseHidden;
        return;
    }
    SurfaceBackdropAccess::Release(*this); // W5.12: a native hide paints no more overlay frames until the next show.
    // Once per unseen spell: a host that has released stays released until it has a swap chain again, so a hide of a minimized
    // window, a show-minimized and a minimize-hide-restore sequence release and trim at most once.
    if (_releasedWhileUnseen)
        return;
    // A hide releases at the WindowHost.HiddenRelease message it posts, never inside the hide: DestroyWindow hides a shown
    // window first, and DXGI ends the process inside the shrink of an HwndSwapChain whose window is being destroyed. That
    // window is destroyed before the message can arrive; WM_DESTROY and Detach cancel it as well. One message per unseen spell.
    if (reason == L"hidden" && hiddenReleaseAtNextMessage)
    {
        if (_hiddenReleaseRequest != 0u)
            return;
        const WndMsg::RegisteredMessage message = WndMsg::WindowHostHiddenRelease();
        // Identities come from the pacer's process-wide counter: never reused, never 0.
        const uint64_t request = Detail::FramePacerRequestCounter().fetch_add(1u, std::memory_order_relaxed) + 1u;
        if (message && PostMessageW(_hwnd, message.value, static_cast<WPARAM>(request), 0) != FALSE)
        {
            _hiddenReleaseRequest = request;
            return;
        }
        // Without the message the chain is released now, without the shrink (a hide that may be DestroyWindow's).
        Debug::Warning(L"DxUi::ControlHost: posting the hidden release failed ({}); the chain is released without the shrink", GetLastError());
        reason = L"hidden-unposted";
    }
    ReleaseUnseenVideoMemoryNow(reason);
}

void ControlHost::ReleaseUnseenVideoMemoryNow(std::wstring_view reason) noexcept
{
    if (_releasedWhileUnseen)
        return;
    _hiddenReleaseRequest    = 0u;
    _releasedWhileUnseen     = true;
    _frameReadyForShow.valid = false;
    // W5.9: the compositor layers go first, inside the commit below when there is one.
    CompositionLayersAccess::ReleaseAll(*this, ! (_dcompVisual && _dcompDevice));
    // A composition visual keeps its content alive: without this the released chain's buffers stay allocated.
    if (_dcompVisual && _dcompDevice)
    {
        static_cast<void>(_dcompVisual->SetContent(nullptr));
        static_cast<void>(_dcompDevice->Commit());
    }
    const bool hadSwapChain = _swapChain != nullptr;
    if (hadSwapChain)
    {
        DiscardSizeDependentResources(reason);
        ++Detail::Work().memory.swapChainsReleasedUnseen;
    }
    // W10.1: a motion that holds a picture (a page transition or change, a panel's glide, a Tree collapse) lands now, through its
    // control's own landing, so the trim below returns the picture's memory too. A landing can run application code (a page
    // that leaves is detached): a host it destroyed or detached touches nothing more.
    {
        const NativeHostCall hostCall(*this);
        const uint64_t attachment = _nativeAttachmentRevision;
        PageTransitionAccess::LandUnseenPictures(*this);
        if (! hostCall.IsAlive() || _nativeAttachmentRevision != attachment || ! _hwnd)
            return;
    }
    // Direct3D destroys a released object only once its immediate context is flushed, and the flush inside
    // DiscardSizeDependentResources runs before the chain is released. The trim flushes after the release; where it does not run
    // (another host of the thread holds a chain) this flush submits the destruction, so the chain's video memory returns now and
    // not at that other host's next present. The context is the library's own shared one (_embedded returned above), never an
    // application's, and this clears nothing.
    if (TrimSharedDeviceStackWhileUnseen())
        return;
    // The trim is owed: given once, when the last window of the thread holding a chain closes (GiveOwedUnseenTrim).
    _unseenTrimOwed = true;
    if (hadSwapChain && _d3dContext)
    {
        _d3dContext->Flush();
        ++Detail::Work().memory.immediateContextFlushes;
    }
}

// W9.2: a host that released beside another chain skipped its trim. When the last native host of the thread holding a chain
// lets it go by closing (Detach), the trim is given, once for all the hosts that were owed it. A host that is shown again,
// or a trim made meanwhile, settles what it was owed.
void ControlHost::GiveOwedUnseenTrim() noexcept
{
    const DWORD thread = GetCurrentThreadId();
    {
        const std::scoped_lock lock(GetAttachedWindowHostsMutex());
        bool owed = false;
        for (const WindowHostAttachment& attachment : GetAttachedWindowHosts())
        {
            if (attachment.ownerThreadId != thread || ! attachment.host)
                continue;
            if (attachment.host->_swapChain)
                return;
            owed = owed || attachment.host->_unseenTrimOwed;
        }
        if (! owed)
            return;
    }
    // TrimSharedDeviceStackWhileUnseen settles every owed host of the thread when it trims.
    static_cast<void>(TrimSharedDeviceStackWhileUnseen());
}

// W9.2: the frame in flight has ended (Render returns, or reaches its own device-loss discards). What a message delivered during
// it asked for is carried out in the order the messages' own handlers would have: the unseen release (only if the window is still
// minimized or hidden: a show during the frame cancels it), what is left of the size-dependent resources, the device resources,
// the target a DPI change let go; then the tree a detach let go, and a frame for a render that was refused.
void ControlHost::EndFrameInFlight() noexcept
{
    _frameInFlight     = false;
    const uint8_t work = std::exchange(_frameEndWork, uint8_t{0u});
    auto detachedRoot  = std::move(_rootDetachedInFrame);
    if (work == 0u)
        return;
    const bool releaseWasDeferred = (work & (FrameEndWork::kReleaseHidden | FrameEndWork::kReleaseMinimized)) != 0u;
    const bool stillUnseen        = _hwnd && (IsIconic(_hwnd) != FALSE || IsWindowVisible(_hwnd) == FALSE);
    if (releaseWasDeferred && stillUnseen)
    {
        // W10.1: the release lands the motions that hold a picture, which can run application code.
        const NativeHostCall hostCall(*this);
        ReleaseVideoMemoryWhileUnseen((work & FrameEndWork::kReleaseMinimized) != 0u ? L"minimized" : L"hidden");
        if (! hostCall.IsAlive())
            return;
    }
    if ((work & FrameEndWork::kDiscardSize) != 0u && (_swapChain || _targetBitmap))
        DiscardSizeDependentResources(L"after-frame");
    if ((work & FrameEndWork::kDiscardDevice) != 0u)
        DiscardDeviceResources();
    if ((work & FrameEndWork::kResetTarget) != 0u && _targetBitmap)
        PrepareForSwapChainResize();
    // A window closed during the frame let its chain go only now: an unseen host of the thread may be owed its trim.
    if ((work & (FrameEndWork::kDiscardSize | FrameEndWork::kDiscardDevice)) != 0u && ! _hwnd)
        GiveOwedUnseenTrim();
    if (releaseWasDeferred && _hwnd && ! stillUnseen)
    {
        // A hide aborted the old frame even though a nested show kept its chain. The first shown frame must still be whole.
        RequireWholeFrame(WholeFrame::kShown);
        InvalidateFor(static_cast<uint8_t>(Detail::Trace::FrameReason::Visibility));
    }
    else if ((work & FrameEndWork::kRepaint) != 0u && _hwnd)
        InvalidatePaintRegion();
    detachedRoot.reset();
    if ((work & FrameEndWork::kRetireSharedStack) != 0u)
        ReleaseSharedWindowHostAttachment(nullptr, GetCurrentThreadId(), false, (work & FrameEndWork::kProcessExit) != 0u);
}

// The first frame of a new composition chain has been presented: it becomes the visual's content in one commit, so the
// compositor takes the content change and its frame together. A failure arms the recovery retry (one frame, doubling to one
// second), whose due time commits again and asks for a frame, so an idle window does not stay blank until something else
// invalidates it.
void ControlHost::CommitPendingCompositionContent() noexcept
{
    if (_compositionContent != CompositionContent::AwaitingCommit || ! _swapChain || ! _dcompVisual || ! _dcompDevice)
        return;
    HRESULT hrSetContent = E_FAIL;
    HRESULT hrCommit     = E_FAIL;
#if DXUI_ENABLE_DIAGNOSTICS
    // The test seam fails the commit for real: no SetContent and no Commit are made, so the visual does not show the chain.
    if (const HRESULT injected = std::exchange(t_nextCompositionContentResultForTest, S_OK); injected != S_OK) [[unlikely]]
        hrSetContent = injected;
    else
#endif
    {
        hrSetContent = _dcompVisual->SetContent(_swapChain.get());
        hrCommit     = SUCCEEDED(hrSetContent) ? _dcompDevice->Commit() : E_FAIL;
    }
    if (FAILED(hrSetContent) || FAILED(hrCommit))
    {
        Debug::Error(L"DxUi::ControlHost: DirectComposition content commit failed ({:08X}, {:08X})", hrSetContent, hrCommit);
        ScheduleRecoveryRetry();
        return;
    }
    _compositionContent = CompositionContent::None;
}

// The thread's shared native device stack is DxUi's own device: nothing of an application lives on it. It is trimmed only
// when no native host of the thread holds a swap chain (every window minimized, hidden or closed). It flushes and trims the
// Direct3D device and keeps Direct2D's caches (TrimNativeDeviceStack).
bool ControlHost::TrimSharedDeviceStackWhileUnseen() noexcept
{
    const DWORD thread = GetCurrentThreadId();
    {
        const std::scoped_lock lock(GetAttachedWindowHostsMutex());
        for (const WindowHostAttachment& attachment : GetAttachedWindowHosts())
            if (attachment.ownerThreadId == thread && attachment.host && attachment.host->_swapChain)
                return false;
        // This trim is the one any host of the thread was owed (GiveOwedUnseenTrim).
        for (const WindowHostAttachment& attachment : GetAttachedWindowHosts())
            if (attachment.ownerThreadId == thread && attachment.host)
                attachment.host->_unseenTrimOwed = false;
    }
    TrimNativeDeviceStack();
    return true;
}

namespace
{
void TrimNativeDeviceStackParts(bool clearResources, bool flush, bool trim) noexcept;
}

// Product code: the unseen path above. The parts are tests-only (TrimNativeDeviceStackSteps). The trim makes no Direct2D
// ClearResources: on the AMD Radeon measured, every ClearResources followed by the next shown frame left 2,097,152 B of video
// memory (and as much private memory) on the device until it was released, so a window hidden and shown again grew without
// end; what the clear returned while unseen was at most 2,883,584 B, on a scene that filled Direct2D's caches (Rendering_Win32Host.md,
// "Video memory").
void TrimNativeDeviceStack() noexcept
{
    TrimNativeDeviceStackParts(false, true, true);
}

#if DXUI_ENABLE_DIAGNOSTICS
void DiagnoseNativeDeviceStackForTest(NativeDeviceStackDiagnosis diagnosis) noexcept
{
    const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
    auto& resourcesByThread = GetSharedWindowHostGraphicsResourcesByThread();
    const auto it           = resourcesByThread.find(GetCurrentThreadId());
    if (it == resourcesByThread.end() || ! it->second.d2dDevice)
        return;
    switch (diagnosis)
    {
        case NativeDeviceStackDiagnosis::PurgeDirect2DWithOneByteTextureCap:
            it->second.d2dDevice->SetMaximumTextureMemory(1u);
            it->second.d2dDevice->ClearResources(0u);
            it->second.d2dDevice->SetMaximumTextureMemory(kNativeDirect2DTextureMemoryBytes);
            break;
        case NativeDeviceStackDiagnosis::DropDirect2DDevice: it->second.d2dDevice.reset(); break;
    }
}

void TrimNativeDeviceStackSteps(bool clearResources, bool flush, bool trim) noexcept
{
    TrimNativeDeviceStackParts(clearResources, flush, trim);
}

void SetNextCompositionContentResultForTest(HRESULT failure) noexcept
{
    t_nextCompositionContentResultForTest = failure;
}
#endif

namespace
{
void TrimNativeDeviceStackParts(bool clearResources, bool flush, bool trim) noexcept
{
    const DWORD thread = GetCurrentThreadId();
    wil::com_ptr_nothrow<ID3D11Device> device;
    wil::com_ptr_nothrow<ID3D11DeviceContext> context;
    wil::com_ptr_nothrow<ID2D1Device> d2d;
    {
        const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
        auto& resourcesByThread = GetSharedWindowHostGraphicsResourcesByThread();
        const auto it           = resourcesByThread.find(thread);
        if (it == resourcesByThread.end() || ! it->second.d3dDevice)
            return;
        device  = it->second.d3dDevice;
        context = it->second.d3dContext;
        d2d     = it->second.d2dDevice;
    }
    if (d2d && clearResources)
    {
        d2d->ClearResources(0u);
        ++Detail::Work().memory.direct2dClears;
    }
    // Released buffers leave video memory once their destruction is submitted; Trim then returns the driver's own allocations.
    if (context && flush)
    {
        context->ClearState();
        context->Flush();
        ++Detail::Work().memory.immediateContextFlushes;
    }
    if (wil::com_ptr_nothrow<IDXGIDevice3> dxgi; trim && device && SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(dxgi.addressof()))) && dxgi)
    {
        dxgi->Trim();
        ++Detail::Work().memory.deviceTrims;
    }
}
} // namespace

void ControlHost::DiscardDeviceResources(bool cancelPrepared) noexcept
{
    // W9.2: the frame in flight draws with this device context: it is discarded when that frame has ended.
    if (_frameInFlight)
    {
        _frameEndWork |= FrameEndWork::kDiscardDevice;
        return;
    }
    // Device loss and detach end any pointer event; no hit result is kept across the recreation.
    EndPointerHitEvent();
    if (HitRevisionSiteLive(HitRevisionSite::DeviceLoss))
        AdvanceHitRevision();
    if (cancelPrepared)
    {
        CancelPreparedContent();
        CancelPreparedVisualContent();
    }
    ++_resourceGeneration;
    _contentGeometryChanged = false;
    CompositionLayersAccess::ReleaseAll(*this, true); // W5.9: before the device, context and visuals they were made on
    if (_d2dContext || _targetBitmap || _swapChain || _d3dContext)
    {
        PrepareForSwapChainResize();
    }
    // Device loss, replacement and detach keep no retained text layout: the next paint lays its strings out again.
    TextLayoutCacheAccess::Release(*this);
    ReleaseBrushes();
    _brushFailureLogKeys.clear();
    _fallbackBrush.reset();
    SurfaceBackdropAccess::Release(*this); // W5.12: the backdrop pyramid was made on this device
    _targetBitmap.reset();
    ReleaseFramePacerChain();
    _compositionContent = CompositionContent::None;
    _swapChain.reset();
    _swapChainWidthPx  = 0u;
    _swapChainHeightPx = 0u;
#if DXUI_ENABLE_DIAGNOSTICS
    ErasePresentedRecord(this); // as DiscardSizeDependentResources: the verifier no longer knows what the window presents
#endif
    _dcompVisual.reset();
    _dcompTarget.reset();
    _dcompDevice.reset();
    _d2dContext.reset();
    _d2dDevice.reset();
    _d2dFactory.reset();
    _d3dContext.reset();
    _d3dDevice.reset();
    _sharedGraphicsGeneration = 0u;
    ReleaseTopLevelDxgiFactory();
}

void ControlHost::EndTransitionBrushFrame(bool wholeFrame) noexcept
{
    // A painted frame that drew no transition color returns the pool to its first kTransitionBrushLimit brushes (W5.4) when it
    // was a whole frame, when no motion is pending in the frame schedule (nothing can ask for the brushes at the next frame: a
    // motion's landing frame on a view that then goes idle, with no further frame), or when it is the
    // kTransitionBrushIdleFrames-th such frame in a row (a view that keeps animating something else through region frames;
    // review A, L-A5). A motion of many controls keeps its pool for its whole run: each of its frames draws.
    _framesWithoutTransitionBrush = _transitionBrushesUsed != 0u ? 0u : std::min(_framesWithoutTransitionBrush + 1u, kTransitionBrushIdleFrames);
    if (_transitionBrushesUsed == 0u && _transitionBrushes.size() > kTransitionBrushLimit)
    {
        // Pending motion: a request that asks for frames or is tagged as motion (a deadline alone, such as a caret's blink, is
        // none).
        const auto motionPending = [this]() noexcept
        {
            return std::any_of(_tickRequests.begin(), _tickRequests.end(), [](const TickRequest& request) noexcept {
                return ! request.lifetime.expired() && (request.motion || request.kind != TickRequestKind::Deadline);
            });
        };
        if (wholeFrame || _framesWithoutTransitionBrush == kTransitionBrushIdleFrames || ! motionPending())
            _transitionBrushes.resize(kTransitionBrushLimit);
    }
    // The table's first kTransitionBrushLimit places are made at the end of the host's first painted frame, outside any
    // animated frame: the first fading frame of a motion then allocates nothing (W5.5, round 2b). Only a frame that needs more
    // brushes than that grows it.
    if (_transitionBrushes.capacity() == 0u)
    {
        try
        {
            _transitionBrushes.reserve(kTransitionBrushLimit);
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
    }
    _transitionBrushesUsed      = 0u;
    _sharedTransitionColorCount = 0u;
}

void ControlHost::TrimCaches(bool fullFrame) noexcept
{
    // The transition brushes are judged at the end of each painted frame (EndTransitionBrushFrame); a frame that ended early
    // starts the next one with none in use.
    _transitionBrushesUsed      = 0u;
    _sharedTransitionColorCount = 0u;
    const bool brushesOverBound = _brushCache.size() > kSolidBrushCacheLimit;
    const bool formatsOverBound = _configuredTextFormats.size() > kConfiguredTextFormatCacheLimit;
    // Ordinarily a region retains the cache frame for controls it does not draw. Under pressure it ages the maps as a
    // whole frame would, so a sequence of regional paints with new keys cannot retain every allocation it ever made.
    if (! fullFrame && ! brushesOverBound && ! formatsOverBound)
        return;
    // Called only at paint/preparation start, before any brush or format is borrowed for the frame. Each call is one frame
    // (_paintFrame): entries used by the frame that just ended or the one before it stay; above its bound a map releases
    // the others. Entries in use stay even above the bound, so a working set beyond it never thrashes. Nothing retains a
    // raw pointer from either map across frames, so eviction needs no re-preparation: holders keep formats by com_ptr.
    const uint64_t frame = _paintFrame;
    const auto stale     = [frame](const auto& entry) noexcept { return entry.second.lastUse + 1u < frame; };
    if (brushesOverBound)
    {
        const size_t evicted = std::erase_if(_brushCache, stale);
        Detail::Work().frame.brushEvictions += evicted;
        // A brush key is quantized and remembers the exact color of its first request. Repaint all of its users when
        // that color is forgotten, so a region never mixes old pixels with a recreated brush for the same key.
        if (evicted != 0u && ! fullFrame)
            PaintExtentAccess::MarkFull(*this);
    }
    if (formatsOverBound)
    {
        const size_t evicted = std::erase_if(_configuredTextFormats, stale);
        Detail::Work().text.formatEvictions += evicted;
        if (evicted != 0u)
            ++Detail::Work().text.formatCacheTrims;
        if (_configuredTextFormats.size() > kConfiguredTextFormatCacheLimit)
            ++Detail::Work().text.formatCacheOverBound;
    }
    ++_paintFrame;
}

#if defined(_DEBUG)
namespace
{
// A hash of the properties of `format` that the retained table's key does not hash. A layout answers with the properties of the
// format it was made from, so the hash taken from an entry's new layout is compared with the format of every later hit
// (RetainedTextLayout::debugFormatHash), whether the entry then holds its layout or glyph runs (W6.5).
[[nodiscard]] uint64_t RetainedFormatHash(IDWriteTextFormat& format) noexcept
{
    uint64_t hash   = 0xCBF29CE484222325ull;
    const auto feed = [&hash](const void* data, size_t bytes) noexcept
    {
        const auto* const at = static_cast<const unsigned char*>(data);
        for (size_t index = 0u; index < bytes; ++index)
            hash = (hash ^ at[index]) * 0x100000001B3ull;
    };
    DWRITE_TRIMMING trimming{};
    wil::com_ptr<IDWriteInlineObject> sign;
    if (SUCCEEDED(format.GetTrimming(&trimming, sign.put())))
    {
        feed(&trimming, sizeof(trimming));
        const auto signAddress = reinterpret_cast<uintptr_t>(sign.get());
        feed(&signAddress, sizeof(signAddress));
    }
    DWRITE_LINE_SPACING_METHOD method{};
    float spacing = 0.0f, baseline = 0.0f;
    if (SUCCEEDED(format.GetLineSpacing(&method, &spacing, &baseline)))
    {
        feed(&method, sizeof(method));
        feed(&spacing, sizeof(spacing));
        feed(&baseline, sizeof(baseline));
    }
    const DWRITE_FLOW_DIRECTION flow = format.GetFlowDirection();
    const float tabStop              = format.GetIncrementalTabStop();
    feed(&flow, sizeof(flow));
    feed(&tabStop, sizeof(tabStop));
    std::array<wchar_t, 128> name{};
    if (SUCCEEDED(format.GetLocaleName(name.data(), static_cast<UINT32>(name.size()))))
        feed(name.data(), std::wstring_view(name.data()).size() * sizeof(wchar_t));
    name.fill(L'\0');
    if (SUCCEEDED(format.GetFontFamilyName(name.data(), static_cast<UINT32>(name.size()))))
        feed(name.data(), std::wstring_view(name.data()).size() * sizeof(wchar_t));
    return hash;
}
} // namespace
#endif

namespace
{
// W9.5: a region paint ends a generation of the host's text layout table for the strings inside its region; off, as before
// (Detail::SetTextLayoutRegionReleaseForTest).
bool g_textLayoutRegionRelease = true;
// W6.5: a new retained string keeps the glyph runs captured from its layout in place of the layout; off, as before
// (Detail::SetTextGlyphRunsEnabledForTest).
bool g_textGlyphRuns = true;
// The region paints in a row that must paint over an entry's place without drawing it before it is released.
constexpr uint8_t kTextLayoutRegionAbsences = 2u;
// RetainedTextLayout::placeFlags. kTextLayoutPlaceKept: the last draw showed no ink and kept the place (or gave one to an entry
// that had none); a draw later in the same paint that shows ink places the entry as the first draw of the paint would.
// kTextLayoutSecondJoined: secondPx is the union of several places, gone only for a rectangle that encloses it.
// kTextLayoutDrawnFirst, kTextLayoutDrawnSecond: the paint lastPaint drew the string at drawnPx, at secondPx (a draw that showed
// no ink counts as both). The two bits under kTextLayoutSecondAbsences: the region paints in a row that painted over secondPx
// without drawing the string there.
constexpr uint8_t kTextLayoutPlaceKept           = 0x01u;
constexpr uint8_t kTextLayoutSecondJoined        = 0x02u;
constexpr uint8_t kTextLayoutDrawnFirst          = 0x04u;
constexpr uint8_t kTextLayoutDrawnSecond         = 0x08u;
constexpr uint8_t kTextLayoutSecondAbsences      = 0x30u;
constexpr uint8_t kTextLayoutSecondAbsencesShift = 4u;

template <typename Entry> [[nodiscard]] uint8_t SecondAbsences(const Entry& entry) noexcept
{
    return static_cast<uint8_t>((entry.placeFlags & kTextLayoutSecondAbsences) >> kTextLayoutSecondAbsencesShift);
}

template <typename Entry> void SetSecondAbsences(Entry& entry, uint8_t absences) noexcept
{
    const uint8_t stored = static_cast<uint8_t>((std::min)(absences, kTextLayoutRegionAbsences) << kTextLayoutSecondAbsencesShift);
    entry.placeFlags     = static_cast<uint8_t>((entry.placeFlags & ~kTextLayoutSecondAbsences) | stored);
}

// Forgets an entry's second place.
template <typename Entry> void ClearSecondPlace(Entry& entry) noexcept
{
    entry.secondPx   = RECT{};
    entry.placeFlags = static_cast<uint8_t>(entry.placeFlags & ~(kTextLayoutSecondJoined | kTextLayoutDrawnSecond | kTextLayoutSecondAbsences));
}

// Draws that showed none of their string's ink, by what became of the entry's place (TextLayoutCacheAccess::BeginPaint), since
// the process started: the test programs print them per suite (Detail::GetTextLayoutPlaceTotalsForTest).
enum class TextLayoutPlace : uint8_t
{
    Kept,    // the entry kept the place where its ink was last on screen
    Control, // it had none and took the visible part of the drawing control
    Nowhere, // it had none and the drawing control has no visible part or cannot be placed
};
std::atomic<uint64_t> g_textLayoutPlaceTotals[3]{};

void NoteTextLayoutPlace(TextLayoutPlace place) noexcept
{
    switch (place)
    {
        case TextLayoutPlace::Kept: ++Detail::Work().text.textLayoutCachePlaceKept; break;
        case TextLayoutPlace::Control: ++Detail::Work().text.textLayoutCachePlacedByControl; break;
        case TextLayoutPlace::Nowhere: ++Detail::Work().text.textLayoutCachePlacedNowhere; break;
    }
#if DXUI_ENABLE_DIAGNOSTICS
    // A frame verifier's reference paint or repaint works on a table of its own and puts the work counters back: its draws are
    // not the run's, and the process totals leave them out too.
    if (Detail::VerifierPaintDropsRequests())
        return;
#endif
    g_textLayoutPlaceTotals[static_cast<size_t>(place)].fetch_add(1u, std::memory_order_relaxed);
}

// Whether a retained string's place on screen is gone for a region paint of `region`: a rectangle encloses it, or the string was
// drawn at one place only and a rectangle meets it (TextLayoutCacheAccess::BeginPaint). The caller treats an empty place (an
// entry placed nowhere) as gone from every region paint.
[[nodiscard]] bool TextLayoutPlaceGone(const RECT& placePx, bool drawnTwice, std::span<const RECT> region) noexcept
{
    if (IsRectEmpty(&placePx) != FALSE)
        return true;
    bool meets = false;
    for (const RECT& rect : region)
    {
        if (rect.left <= placePx.left && rect.top <= placePx.top && rect.right >= placePx.right && rect.bottom >= placePx.bottom)
            return true;
        meets = meets || (rect.left < placePx.right && placePx.left < rect.right && rect.top < placePx.bottom && placePx.top < rect.bottom);
    }
    return meets && ! drawnTwice;
}
} // namespace

namespace Detail
{
void SetTextLayoutRegionReleaseForTest(bool enabled) noexcept
{
    g_textLayoutRegionRelease = enabled;
}

bool TextLayoutRegionReleaseEnabled() noexcept
{
    return g_textLayoutRegionRelease;
}

void SetTextGlyphRunsEnabledForTest(bool enabled) noexcept
{
    g_textGlyphRuns = enabled;
}

bool TextGlyphRunsEnabled() noexcept
{
    return g_textGlyphRuns;
}

void GetTextLayoutPlaceTotalsForTest(uint64_t& kept, uint64_t& control, uint64_t& nowhere) noexcept
{
    kept    = g_textLayoutPlaceTotals[static_cast<size_t>(TextLayoutPlace::Kept)].load(std::memory_order_relaxed);
    control = g_textLayoutPlaceTotals[static_cast<size_t>(TextLayoutPlace::Control)].load(std::memory_order_relaxed);
    nowhere = g_textLayoutPlaceTotals[static_cast<size_t>(TextLayoutPlace::Nowhere)].load(std::memory_order_relaxed);
}
} // namespace Detail

void TextLayoutCacheAccess::Draw(ControlHost& host,
                                 ID2D1RenderTarget* target,
                                 std::wstring_view text,
                                 IDWriteTextFormat* format,
                                 const D2D1_RECT_F& rect,
                                 ID2D1Brush* brush,
                                 D2D1_DRAW_TEXT_OPTIONS options) noexcept
{
    DrawBox(host, target, text, format, rect, rect.right - rect.left, rect.bottom - rect.top, brush, options);
}

void TextLayoutCacheAccess::Draw(ControlHost& host,
                                 ID2D1RenderTarget* target,
                                 std::wstring_view text,
                                 IDWriteTextFormat* format,
                                 D2D1_POINT_2F origin,
                                 D2D1_SIZE_F size,
                                 ID2D1Brush* brush,
                                 D2D1_DRAW_TEXT_OPTIONS options) noexcept
{
    DrawBox(
        host, target, text, format, D2D1::RectF(origin.x, origin.y, origin.x + size.width, origin.y + size.height), size.width, size.height, brush, options);
}

void TextLayoutCacheAccess::DrawBox(ControlHost& host,
                                    ID2D1RenderTarget* target,
                                    std::wstring_view text,
                                    IDWriteTextFormat* format,
                                    const D2D1_RECT_F& rect,
                                    const float width,
                                    const float height,
                                    ID2D1Brush* brush,
                                    D2D1_DRAW_TEXT_OPTIONS options) noexcept
{
    if (! target || ! format || ! brush)
        return;
    const auto drawText = [&]() noexcept
    {
        // Without a layout the ink is unknown: the painting control's extent becomes unbounded (W4.10, ink escape).
        PaintExtentAccess::NoteUnknownTextInk(host);
        CountedDrawText(target, text.data(), static_cast<UINT32>(text.size()), format, rect, brush, options, DWRITE_MEASURING_MODE_NATURAL);
    };
    const auto noteInk = [&](const DWRITE_OVERHANG_METRICS& overhang) noexcept
    {
        PaintExtentAccess::NoteTextInk(
            host, D2D1::RectF(rect.left - overhang.left, rect.top - overhang.top, rect.right + overhang.right, rect.bottom + overhang.bottom));
    };
    if (host._debugTextLayoutCacheDisabled)
    {
        ++Detail::Work().text.textLayoutCacheBypasses;
        drawText();
        return;
    }
    // DrawText of an empty string draws nothing (the equivalence oracle compares it).
    if (text.empty())
        return;
    IDWriteFactory* const factory = host._dwriteFactory.get();
    if (host._textLayoutPaintDepth == 0u || ! factory || text.size() > kMaxRetainedTextLayoutUnits || ! (width > 0.0f) || ! (height > 0.0f) ||
        ! std::isfinite(width) || ! std::isfinite(height))
    {
        ++Detail::Work().text.textLayoutCacheBypasses;
        drawText();
        return;
    }
    try
    {
        const uint64_t generation = host._textLayoutPaintGeneration;
        // The format enters the hash by what it lays out with, never by its address, so placement repeats from run to run;
        // strings drawn in several formats at one box then spread over sets instead of overflowing one.
        const uint64_t formatKey = (uint64_t(std::bit_cast<uint32_t>(format->GetFontSize())) << 32u) ^ (uint64_t(format->GetFontWeight()) << 16u) ^
                                   (uint64_t(format->GetFontStyle()) << 12u) ^ (uint64_t(format->GetFontStretch()) << 8u) ^
                                   (uint64_t(format->GetTextAlignment()) << 6u) ^ (uint64_t(format->GetParagraphAlignment()) << 4u) ^
                                   (uint64_t(format->GetWordWrapping()) << 1u) ^ uint64_t(format->GetReadingDirection()) * 0x9E37u;
        const uint64_t keyHash   = HashTextLayoutKey(text, width, height, formatKey);
        // Where this draw puts the string's ink, in device pixels of the view (W9.5); the box itself before the layout's
        // overhang is known. A target that is not the host's own context draws somewhere the host does not know.
        const bool ownTarget = target == static_cast<ID2D1RenderTarget*>(host._d2dContext.get());
        D2D1_MATRIX_3X2_F transform{};
        if (ownTarget)
            target->GetTransform(&transform);
        // The pixels of this draw's ink that are on screen, cut to where a region paint makes the drawing control paint
        // (ControlHost::_paintTextBoundPx): the ink a clipping control or a viewport cuts off is not on screen, and a region
        // meeting it would not paint that control. Empty when no ink is on screen.
        const auto inkPixels = [&](const DWRITE_OVERHANG_METRICS& overhang) noexcept
        {
            if (! ownTarget)
                return RECT{0, 0, static_cast<LONG>(host._widthPx), static_cast<LONG>(host._heightPx)};
            const RECT ink = PaintExtentAccess::InkPixels(
                host, transform, D2D1::RectF(rect.left - overhang.left, rect.top - overhang.top, rect.right + overhang.right, rect.bottom + overhang.bottom));
            const RECT& bound = host._paintTextBoundPx;
            const RECT place{
                (std::max)(ink.left, bound.left), (std::max)(ink.top, bound.top), (std::min)(ink.right, bound.right), (std::min)(ink.bottom, bound.bottom)};
            return place.right > place.left && place.bottom > place.top ? place : RECT{};
        };
        // The place of an entry that has none when a draw shows none of its ink: the visible part of the drawing control, rounded
        // outward (PaintExtentAccess::PaintingControlPixels), or nowhere (an empty place) when it has none.
        const auto placeUnseen = [&](RECT& placePx) noexcept
        {
            placePx = PaintExtentAccess::PaintingControlPixels(host);
            NoteTextLayoutPlace(IsRectEmpty(&placePx) != FALSE ? TextLayoutPlace::Nowhere : TextLayoutPlace::Control);
        };
        // A hit's places (the rule of TextLayoutCacheAccess::BeginPaint): a draw that shows ink renews them when it is the first
        // of a paint that is whole or whose region left every place gone; otherwise it is drawn at the place it lies at, or takes
        // the second place, or joins the place it enlarges least (which then is a union). A draw that shows none keeps the places
        // the entry has; an entry with none takes the drawing control's or stays nowhere.
        const auto notePlace = [&](ControlHost::RetainedTextLayout& entry, const RECT& inkPx, bool unknown) noexcept
        {
            const bool newPaint = entry.lastPaint != host._textLayoutPaintSerial;
            if (newPaint)
                entry.placeFlags = static_cast<uint8_t>(entry.placeFlags & ~(kTextLayoutPlaceKept | kTextLayoutDrawnFirst | kTextLayoutDrawnSecond));
            // The first draw of this paint, or the first that shows ink after draws that showed none.
            const bool first  = newPaint || (entry.placeFlags & kTextLayoutPlaceKept) != 0u;
            entry.lastPaint   = host._textLayoutPaintSerial;
            const bool placed = IsRectEmpty(&entry.drawnPx) == FALSE;
            if (IsRectEmpty(&inkPx) != FALSE)
            {
                // Drawn where it shows nothing: at whichever of its places, so neither counts an absence of this paint.
                entry.regionAbsences = 0u;
                SetSecondAbsences(entry, 0u);
                entry.placeFlags |= kTextLayoutDrawnFirst | kTextLayoutDrawnSecond;
                if (! newPaint)
                    return; // a draw of this paint already placed it
                if (placed)
                    NoteTextLayoutPlace(TextLayoutPlace::Kept);
                else
                {
                    placeUnseen(entry.drawnPx);
                    entry.drawnTwice = false;
                    ClearSecondPlace(entry);
                    entry.placeFlags |= kTextLayoutDrawnFirst;
                }
                entry.placeFlags |= kTextLayoutPlaceKept; // a draw later in this paint that shows ink places it as the first would
                return;
            }
            entry.placeFlags        = static_cast<uint8_t>(entry.placeFlags & ~kTextLayoutPlaceKept);
            const bool secondPlaced = IsRectEmpty(&entry.secondPx) == FALSE;
            const bool secondJoined = (entry.placeFlags & kTextLayoutSecondJoined) != 0u;
            const std::span<const RECT> region(host._textLayoutRegionRects.data(), host._textLayoutRegionCount);
            const bool gone = ! placed || (TextLayoutPlaceGone(entry.drawnPx, entry.drawnTwice, region) &&
                                           (! secondPlaced || TextLayoutPlaceGone(entry.secondPx, secondJoined, region)));
            if (first && (! host._textLayoutPaintPartial || gone))
            {
                entry.drawnPx        = inkPx;
                entry.drawnTwice     = unknown;
                entry.regionAbsences = 0u;
                ClearSecondPlace(entry);
                entry.placeFlags |= kTextLayoutDrawnFirst;
                return;
            }
            // Drawn at a place it has: that place's absences start again.
            const auto at = [&](const RECT& placePx, bool joined) noexcept
            {
                if (unknown)
                    return false;
                if (EqualRect(&placePx, &inkPx) != FALSE)
                    return true;
                return joined && inkPx.left >= placePx.left && inkPx.top >= placePx.top && inkPx.right <= placePx.right && inkPx.bottom <= placePx.bottom;
            };
            if (at(entry.drawnPx, entry.drawnTwice))
            {
                entry.regionAbsences = 0u;
                entry.placeFlags |= kTextLayoutDrawnFirst;
                return;
            }
            if (secondPlaced && at(entry.secondPx, secondJoined))
            {
                SetSecondAbsences(entry, 0u);
                entry.placeFlags |= kTextLayoutDrawnSecond;
                return;
            }
            if (! secondPlaced && ! unknown)
            {
                entry.secondPx = inkPx;
                SetSecondAbsences(entry, 0u);
                entry.placeFlags = static_cast<uint8_t>((entry.placeFlags & ~kTextLayoutSecondJoined) | kTextLayoutDrawnSecond);
                return;
            }
            // A third place, or one the host does not know: it joins the place it enlarges least, which only a rectangle that
            // encloses the union paints over.
            const auto area = [](const RECT& rect) noexcept { return int64_t(rect.right - rect.left) * int64_t(rect.bottom - rect.top); };
            RECT withFirst{}, withSecond{};
            static_cast<void>(UnionRect(&withFirst, &entry.drawnPx, &inkPx));
            static_cast<void>(UnionRect(&withSecond, &entry.secondPx, &inkPx));
            if (! secondPlaced || area(withFirst) - area(entry.drawnPx) <= area(withSecond) - area(entry.secondPx))
            {
                entry.drawnPx        = withFirst;
                entry.drawnTwice     = true;
                entry.regionAbsences = 0u;
                entry.placeFlags |= kTextLayoutDrawnFirst;
                return;
            }
            entry.secondPx = withSecond;
            SetSecondAbsences(entry, 0u);
            entry.placeFlags |= kTextLayoutSecondJoined | kTextLayoutDrawnSecond;
        };
        // W6.5: whether glyph runs reproduce this draw. They reproduce DrawTextLayout's snapping of the baseline under an
        // axis-aligned transform with positive scales; a mirrored, rotated or skewed transform, or a draw without snapping,
        // needs the layout.
        const auto runsDrawThis = [&]() noexcept
        {
            D2D1_MATRIX_3X2_F current{};
            target->GetTransform(&current);
            return (options & D2D1_DRAW_TEXT_OPTIONS_NO_SNAP) == 0 && current._12 == 0.0f && current._21 == 0.0f && current._11 > 0.0f && current._22 > 0.0f;
        };
        // Draws a live entry at the box's origin: from its captured runs when it holds them and they reproduce this draw (with
        // the box clipped per primitive as D2D1_DRAW_TEXT_OPTIONS_CLIP clips it), otherwise with its layout. An entry held as
        // runs that meets a draw they cannot make gets its layout back, rebuilt once and kept until the entry is released.
        const auto drawEntry = [&](ControlHost::RetainedTextLayout& entry)
        {
            const D2D1_POINT_2F origin = D2D1::Point2F(rect.left, rect.top);
            if (const Detail::CellGlyphRuns* const runs = entry.ink.GlyphRuns())
            {
                const Detail::CellGlyphRunDrawOptions runOptions{Detail::CellGlyphRunSnap::Vertical,
                                                                 (options & D2D1_DRAW_TEXT_OPTIONS_CLIP) != 0 ? Detail::CellGlyphRunClip::PerPrimitive
                                                                                                              : Detail::CellGlyphRunClip::Never};
                if (runsDrawThis() && Detail::DrawCellGlyphRuns(*target, *runs, origin, brush, runOptions))
                {
                    ++Detail::Work().text.textGlyphRunDraws;
                    return;
                }
                wil::com_ptr<IDWriteTextLayout> rebuilt;
                if (FAILED(CountedCreateTextLayout(factory, text.data(), static_cast<UINT32>(text.size()), format, width, height, rebuilt.put())) || ! rebuilt)
                {
                    drawText();
                    return;
                }
                ++Detail::Work().text.textGlyphRunRebuilds;
                ReleaseInk(host, entry);
                entry.ink.SetLayout(std::move(rebuilt));
            }
            target->DrawTextLayout(origin, entry.ink.Layout(), brush, options);
        };
        bool hit    = false;
        auto& entry = FindTextLayoutEntry(host._textLayoutCache,
                                          keyHash,
                                          generation,
                                          kTextLayoutCacheInitialEntries,
                                          host._debugTextLayoutCacheLimit != 0u ? host._debugTextLayoutCacheLimit : kTextLayoutCacheMaxEntries,
                                          [&](const ControlHost::RetainedTextLayout& candidate)
        { return candidate.format.get() == format && candidate.width == width && candidate.height == height && candidate.text == text; },
                                          hit);
        if (hit)
        {
#if defined(_DEBUG)
            // Host text formats are immutable once created: the key holds a format by identity and hashes only some of its
            // properties. The entry kept a hash of the rest from its layout when it was made, so a hit compares them.
            if (entry.debugFormatHash != RetainedFormatHash(*format))
                Debug::Error(L"DxUi::ControlHost: a text format changed after a retained layout was made from it; host formats must not change.");
#endif
            ++Detail::Work().text.textLayoutCacheHits;
            entry.lastUse = generation;
            notePlace(entry, inkPixels(entry.overhang), ! ownTarget);
            noteInk(entry.overhang);
            drawEntry(entry);
            return;
        }
        // At the bound a full set offers the least recently used way; when this paint drew every way, evicting one would
        // lay its string out again later in the paint, so the string is drawn without retention instead.
        if (entry.ink && entry.lastUse == generation)
        {
            ++Detail::Work().text.textLayoutCacheOverflows;
            drawText();
            return;
        }
        wil::com_ptr<IDWriteTextLayout> layout;
        if (FAILED(CountedCreateTextLayout(factory, text.data(), static_cast<UINT32>(text.size()), format, width, height, layout.put())) || ! layout)
        {
            ++Detail::Work().text.textLayoutCacheBypasses;
            drawText();
            return;
        }
        // Read once per layout; a layout that cannot answer is treated as reaching everywhere.
        DWRITE_OVERHANG_METRICS overhang{};
        if (FAILED(layout->GetOverhangMetrics(&overhang)))
            overhang = DWRITE_OVERHANG_METRICS{width + height, width + height, width + height, width + height};
        RECT placePx      = inkPixels(overhang);
        const bool unseen = IsRectEmpty(&placePx) != FALSE;
        if (unseen)
            placeUnseen(placePx);
        // W9.5: the string laid out again where a region paint released it (that slot of its set still holds its key).
        const auto ways = std::span(host._textLayoutCache).subspan(FindTextLayoutSetStart(keyHash, host._textLayoutCache.size()), kTextLayoutWays);
        for (ControlHost::RetainedTextLayout& way : ways)
            if (way.releasedByRegion && ! way.ink && way.keyHash == keyHash && way.width == width && way.height == height &&
                EqualRect(&way.drawnPx, &placePx) != FALSE && way.text == text)
            {
                ++Detail::Work().text.textLayoutCacheRegionRemisses;
                way.releasedByRegion = false;
                break;
            }
        ReserveTextStorage(entry.text, text.size());
        entry.text.assign(text);
        entry.format = format;
#if defined(_DEBUG)
        entry.debugFormatHash = RetainedFormatHash(*layout);
#endif
        ReleaseInk(host, entry); // the way this string takes may still hold an evicted string's runs
        entry.ink.SetLayout(std::move(layout));
        // W6.5: a layout that draws nothing but plain outline glyph runs on one line is kept as those runs, about 6 bytes a
        // glyph, and released (about 18 KB of DirectWrite storage). A layout that draws more (an underline, an inline object
        // such as a trimming sign, a colour or bitmap font, sideways text, several lines) is refused and kept; so is one first
        // drawn where the runs cannot reproduce the draw. The test seam keeps every layout. The runs' storage is a released
        // entry's when the table keeps one (TextLayoutCacheAccess::ReleaseInk), so a scroll step captures without allocating.
        if (g_textGlyphRuns && runsDrawThis())
        {
            ++Detail::Work().text.textGlyphRunCaptures;
            auto& spares = host._textGlyphRunSpares;
            if (spares.capacity() == 0u)
                spares.reserve(kTextGlyphRunSpareLimit);
            std::unique_ptr<Detail::CellGlyphRuns, Detail::CellGlyphRunsDeleter> runs;
            if (! spares.empty())
            {
                runs = std::move(spares.back());
                spares.pop_back();
            }
            else
                runs.reset(new Detail::CellGlyphRuns());
            if (Detail::CaptureCellGlyphRuns(*entry.ink.Layout(), *runs, text.size()))
                entry.ink.SetGlyphRuns(std::move(runs));
            else
            {
                ++Detail::Work().text.textGlyphRunRefusals;
                KeepSpare(host, std::move(runs));
            }
        }
        entry.keyHash          = keyHash;
        entry.lastUse          = generation;
        entry.width            = width;
        entry.height           = height;
        entry.overhang         = overhang;
        entry.drawnPx          = placePx;
        entry.secondPx         = RECT{};
        entry.drawnTwice       = ! ownTarget;
        entry.lastPaint        = host._textLayoutPaintSerial;
        entry.placeFlags       = unseen ? kTextLayoutPlaceKept | kTextLayoutDrawnFirst | kTextLayoutDrawnSecond : kTextLayoutDrawnFirst;
        entry.releasedByRegion = false;
        entry.regionAbsences   = 0u;
        noteInk(entry.overhang);
        ++Detail::Work().text.textLayoutCacheMisses;
        drawEntry(entry);
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}

void TextLayoutCacheAccess::BeginPaint(ControlHost& host, bool partial, std::span<const RECT> region) noexcept
{
    if (host._textLayoutPaintDepth++ != 0u)
        return;
    ++host._textLayoutPaintSerial;
    // A paint of a region only starts no generation: what it does not draw outside its region stays (W4.10).
    host._textLayoutPaintPartial    = partial;
    host._textLayoutRegionCompleted = false;
    host._textLayoutRegionCount     = 0u;
    if (partial)
    {
        const size_t count = (std::min)(region.size(), host._textLayoutRegionRects.size());
        std::copy_n(region.begin(), count, host._textLayoutRegionRects.begin());
        host._textLayoutRegionCount = static_cast<uint8_t>(count);
    }
    else
        ++host._textLayoutPaintGeneration;
    // A new typography revision (a new DirectWrite factory) retires every layout made under the old one.
    if (host._textLayoutCacheTypography != host._typographyRevision)
    {
        Release(host);
        host._textLayoutCacheTypography = host._typographyRevision;
    }
}

void TextLayoutCacheAccess::RegionCompleted(ControlHost& host) noexcept
{
    if (host._textLayoutPaintDepth != 0u && host._textLayoutPaintPartial)
        host._textLayoutRegionCompleted = true;
}

void TextLayoutCacheAccess::PaintWhole(ControlHost& host) noexcept
{
    if (host._textLayoutPaintDepth == 0u || ! host._textLayoutPaintPartial || ! g_textLayoutRegionRelease)
        return;
    // The rest of this paint is a whole paint: its own paint serial (so every string it draws renews its place) and generation.
    ++host._textLayoutPaintSerial;
    ++host._textLayoutPaintGeneration;
    host._textLayoutPaintPartial    = false;
    host._textLayoutRegionCompleted = false;
    host._textLayoutRegionCount     = 0u;
}

void TextLayoutCacheAccess::EndPaint(ControlHost& host) noexcept
{
    if (host._textLayoutPaintDepth == 0u || --host._textLayoutPaintDepth != 0u)
        return;
    if (std::exchange(host._textLayoutPaintPartial, false))
    {
        // W9.5: a completed region paint releases the strings it painted over and did not draw (the embedded host: its frame is
        // the application's to show; a window host counts after its present, RegionPresented).
        if (std::exchange(host._textLayoutRegionCompleted, false) && g_textLayoutRegionRelease)
            CountRegionAbsences(host);
        return;
    }
    EndTextLayoutPaint(host._textLayoutCache,
                       host._textLayoutPaintGeneration,
                       kTextLayoutCacheInitialEntries,
                       [&host](ControlHost::RetainedTextLayout& entry) noexcept
    {
        ReleaseInk(host, entry);
        entry.format.reset();
        // A whole paint that does not draw a string shows it nowhere: a later miss of it is not a region's early release.
        entry.releasedByRegion = false;
    });
}

void TextLayoutCacheAccess::RegionPresented(ControlHost& host) noexcept
{
    // The region paint that just ended (no paint has begun since: its rectangles and paint serial are still the host's).
    if (host._textLayoutPaintDepth == 0u && g_textLayoutRegionRelease)
        CountRegionAbsences(host);
}

void TextLayoutCacheAccess::CountRegionAbsences(ControlHost& host) noexcept
{
    {
        const std::span<const RECT> region(host._textLayoutRegionRects.data(), host._textLayoutRegionCount);
        if (region.empty())
            return; // it painted nothing: it says nothing about any string
        uint64_t released = 0u;
        for (ControlHost::RetainedTextLayout& entry : host._textLayoutCache)
        {
            if (! entry.ink)
                continue;
            // Each place this paint painted over without drawing the string there counts an absence. An entry placed nowhere
            // (an empty place) is absent from every completed region paint that does not draw it.
            const bool drawn        = entry.lastPaint == host._textLayoutPaintSerial;
            const bool secondPlaced = IsRectEmpty(&entry.secondPx) == FALSE;
            const bool firstAbsent =
                ! (drawn && (entry.placeFlags & kTextLayoutDrawnFirst) != 0u) && TextLayoutPlaceGone(entry.drawnPx, entry.drawnTwice, region);
            const bool secondAbsent = secondPlaced && ! (drawn && (entry.placeFlags & kTextLayoutDrawnSecond) != 0u) &&
                                      TextLayoutPlaceGone(entry.secondPx, (entry.placeFlags & kTextLayoutSecondJoined) != 0u, region);
            if (! firstAbsent && ! secondAbsent)
                continue;
            const auto counted = [](uint8_t absences, bool absent) noexcept
            { return absent ? static_cast<uint8_t>((std::min)(absences + 1u, unsigned{kTextLayoutRegionAbsences})) : absences; };
            const uint8_t firstAbsences  = counted(entry.regionAbsences, firstAbsent);
            const uint8_t secondAbsences = counted(SecondAbsences(entry), secondAbsent);
            // Two region paints in a row over a place without drawing the string there: the place is dropped. A string absent
            // from one frame only (a row sliding out and back, a value changed and changed back) keeps it. An entry with no
            // place left is released.
            const bool firstDropped  = firstAbsences >= kTextLayoutRegionAbsences;
            const bool secondDropped = secondPlaced && secondAbsences >= kTextLayoutRegionAbsences;
            if (firstDropped && (! secondPlaced || secondDropped) && ! drawn)
            {
                ReleaseInk(host, entry);
                entry.format.reset();
                entry.releasedByRegion = true;
                ++released;
                continue;
            }
            entry.regionAbsences = firstAbsences;
            SetSecondAbsences(entry, secondAbsences);
            if (secondDropped)
                ClearSecondPlace(entry);
            else if (firstDropped && secondPlaced)
            {
                // The second place becomes the only one.
                entry.drawnPx         = entry.secondPx;
                entry.drawnTwice      = (entry.placeFlags & kTextLayoutSecondJoined) != 0u;
                entry.regionAbsences  = secondAbsences;
                const bool drawnThere = (entry.placeFlags & kTextLayoutDrawnSecond) != 0u;
                ClearSecondPlace(entry);
                entry.placeFlags = static_cast<uint8_t>((entry.placeFlags & ~kTextLayoutDrawnFirst) | (drawnThere ? kTextLayoutDrawnFirst : 0u));
            }
        }
        Detail::Work().text.textLayoutCacheRegionReleases += released;
    }
}

void TextLayoutCacheAccess::Release(ControlHost& host) noexcept
{
#if defined(_WIN64) && ! defined(_DEBUG)
    // W9.5: two places and their flags fit the entry's 128 bytes in Release (Core_PerformanceAndResources.md).
    static_assert(sizeof(ControlHost::RetainedTextLayout) == 128u);
#endif
    std::vector<ControlHost::RetainedTextLayout>().swap(host._textLayoutCache);
    decltype(host._textGlyphRunSpares)().swap(host._textGlyphRunSpares);
}

void TextLayoutCacheAccess::KeepSpare(ControlHost& host, std::unique_ptr<Detail::CellGlyphRuns, Detail::CellGlyphRunsDeleter> runs) noexcept
{
    if (! runs)
        return;
    runs->Clear();
    // The spares' storage is reserved at the first capture, so keeping one never allocates; beyond the bound the runs are freed.
    auto& spares = host._textGlyphRunSpares;
    if (spares.size() < spares.capacity())
        spares.push_back(std::move(runs));
}

void TextLayoutCacheAccess::ReleaseInk(ControlHost& host, ControlHost::RetainedTextLayout& entry) noexcept
{
    KeepSpare(host, entry.ink.TakeGlyphRuns());
    entry.ink.Reset();
}

size_t TextLayoutCacheAccess::Entries(const ControlHost& host) noexcept
{
    return static_cast<size_t>(std::ranges::count_if(host._textLayoutCache, [](const ControlHost::RetainedTextLayout& entry) { return entry.IsLive(); }));
}

uint64_t TextLayoutCacheAccess::ResidentBytes(const ControlHost& host) noexcept
{
    // The MSVC standard library keeps up to 7 UTF-16 units inside the string object. (Not HoldsTextStorage: an empty
    // std::wstring allocates its debug iterator proxy, and a statistics query allocates nothing.)
    constexpr size_t inlineCapacity = (16u / sizeof(wchar_t)) - 1u;
    uint64_t bytes                  = uint64_t(host._textLayoutCache.capacity()) * sizeof(ControlHost::RetainedTextLayout);
    for (const ControlHost::RetainedTextLayout& entry : host._textLayoutCache)
    {
        if (entry.text.capacity() > inlineCapacity)
            bytes += uint64_t(entry.text.capacity() + 1u) * sizeof(wchar_t);
        // W6.5: captured glyph runs are DxUi's own storage, counted by capacity (a layout's is DirectWrite's, not seen here).
        if (const Detail::CellGlyphRuns* const runs = entry.ink.GlyphRuns())
            bytes += runs->ResidentBytes();
    }
    // The spare run storage released entries left for the next captures.
    bytes += uint64_t(host._textGlyphRunSpares.capacity()) * sizeof(void*);
    for (const auto& spare : host._textGlyphRunSpares)
        bytes += spare->ResidentBytes();
    return bytes;
}

size_t TextLayoutCacheAccess::GlyphRunEntries(const ControlHost& host) noexcept
{
    return static_cast<size_t>(
        std::ranges::count_if(host._textLayoutCache, [](const ControlHost::RetainedTextLayout& entry) { return entry.ink.GlyphRuns() != nullptr; }));
}

void DrawHostText(ControlHost& host,
                  ID2D1RenderTarget* target,
                  std::wstring_view text,
                  IDWriteTextFormat* format,
                  const D2D1_RECT_F& rect,
                  ID2D1Brush* brush,
                  D2D1_DRAW_TEXT_OPTIONS options) noexcept
{
    TextLayoutCacheAccess::Draw(host, target, text, format, rect, brush, options);
}

void DrawHostText(ControlHost& host,
                  ID2D1RenderTarget* target,
                  std::wstring_view text,
                  IDWriteTextFormat* format,
                  D2D1_POINT_2F origin,
                  D2D1_SIZE_F size,
                  ID2D1Brush* brush,
                  D2D1_DRAW_TEXT_OPTIONS options) noexcept
{
    TextLayoutCacheAccess::Draw(host, target, text, format, origin, size, brush, options);
}

#if DXUI_ENABLE_DIAGNOSTICS
void ControlHost::DebugSetTextLayoutCacheEnabledForTest(bool enabled) noexcept
{
    _debugTextLayoutCacheDisabled = ! enabled;
}

void ControlHost::DebugSetTextLayoutCacheLimitForTest(size_t maxEntries) noexcept
{
    // The table takes power-of-two sizes from 32 up.
    _debugTextLayoutCacheLimit = maxEntries == 0u ? 0u : (std::max)(kTextLayoutCacheInitialEntries, std::bit_floor(maxEntries));
}

size_t ControlHost::DebugGetTextLayoutCacheEntries() const noexcept
{
    return TextLayoutCacheAccess::Entries(*this);
}

size_t ControlHost::DebugGetTextLayoutCacheCapacity() const noexcept
{
    return _textLayoutCache.size();
}

size_t ControlHost::DebugCountGlyphRunEligibleTextLayouts() const noexcept
{
    size_t eligible = 0u;
    for (const RetainedTextLayout& entry : _textLayoutCache)
    {
        if (! entry.ink.Layout() || ! entry.format || std::ranges::any_of(entry.text, [](wchar_t unit) { return IS_HIGH_SURROGATE(unit); }))
            continue;
        DWRITE_TRIMMING trimming{};
        wil::com_ptr<IDWriteInlineObject> sign;
        DWRITE_LINE_METRICS line{};
        UINT32 lines = 0u;
        if (SUCCEEDED(entry.format->GetTrimming(&trimming, sign.put())) && trimming.granularity == DWRITE_TRIMMING_GRANULARITY_NONE &&
            SUCCEEDED(entry.ink.Layout()->GetLineMetrics(&line, 1u, &lines)) && lines == 1u)
            ++eligible;
    }
    return eligible;
}
#endif

void ControlHost::RecreateBrushCache() const
{
    ReleaseBrushes();
    _brushFailureLogKeys.clear();
    _fallbackBrush.reset();
    if (! _d2dContext)
    {
        return;
    }

    const HRESULT hr = CountedCreateSolidColorBrush(_d2dContext, D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f), _fallbackBrush.addressof());
    if (FAILED(hr) || ! _fallbackBrush)
    {
        Debug::Warning(L"DxUi::ControlHost: failed to create fallback solid brush: 0x{:08X}", hr);
    }
#if DXUI_ENABLE_DIAGNOSTICS
    else
    {
        ++_debugSolidBrushCreateCount;
    }
#endif
}

// Diagnostics are fixed on (Configuration.h), so the capturing overload is the one render path.
static_assert(DXUI_ENABLE_DIAGNOSTICS, "WindowHost renders through its capturing overload.");

void ControlHost::Render(const RECT* dirtyRectPx, bool allowHidden) noexcept
{
    Render(dirtyRectPx, nullptr, allowHidden);
}

namespace
{
// The first retry after a failed recreation or a device loss waits one frame; each further failure doubles the wait up
// to one second, and a successful Present returns it to one frame (Win32 host contract).
constexpr uint32_t kRecoveryRetryFirstDelayMs   = 16u;
constexpr uint32_t kRecoveryRetryMaximumDelayMs = 1000u;
// One timer on the host's own window; its procedure runs from that window's message loop, never from its window procedure.
constexpr UINT_PTR kRecoveryRetryTimerTag = 0x44785252u;

[[nodiscard]] UINT_PTR NextWindowHostTimerId(UINT_PTR tag) noexcept
{
    const uint64_t request = Detail::FramePacerRequestCounter().fetch_add(1u, std::memory_order_relaxed) + 1u;
    return static_cast<UINT_PTR>((request << 32u) | tag);
}
} // namespace

void ControlHost::ScheduleRecoveryRetry() noexcept
{
    if (_embedded || _nativeRedrawSuppressed || ! _nativePresentationVisible || ! IsSwapChainActiveHostWindow(_hwnd, _widthPx, _heightPx) ||
        _recoveryRetryArmedDelayMs != 0u)
        return;
    const uint32_t delayMs    = _recoveryRetryNextDelayMs == 0u ? kRecoveryRetryFirstDelayMs : _recoveryRetryNextDelayMs;
    _recoveryRetryNextDelayMs = std::min(delayMs * 2u, kRecoveryRetryMaximumDelayMs);
#if DXUI_ENABLE_DIAGNOSTICS
    if (_debugRecoveryRetryClockMs.has_value())
    {
        _recoveryRetryArmedDelayMs = delayMs;
        _debugRecoveryRetryDueMs   = SaturatingAddMs(*_debugRecoveryRetryClockMs, delayMs);
        return;
    }
#endif
    // A queued timer from an earlier attachment must not consume this one even when the HWND is reused.
    const UINT_PTR timerId = NextWindowHostTimerId(kRecoveryRetryTimerTag);
    if (SetTimer(_hwnd, timerId, delayMs, &ControlHost::RecoveryRetryTimerProc) == 0u)
    {
        // Without the timer the window would stay blank until something else repaints it: retry on the next paint instead.
        Debug::Error(L"DxUi::ControlHost: SetTimer for the recovery retry failed: {}", GetLastError());
        InvalidateFor(static_cast<uint8_t>(Detail::Trace::FrameReason::Recovery));
        return;
    }
    _recoveryRetryTimerId      = timerId;
    _recoveryRetryArmedDelayMs = delayMs;
}

void ControlHost::CancelRecoveryRetry() noexcept
{
    if (_recoveryRetryArmedDelayMs == 0u)
        return;
    _recoveryRetryArmedDelayMs = 0u;
#if DXUI_ENABLE_DIAGNOSTICS
    if (_debugRecoveryRetryClockMs.has_value())
        return;
#endif
    const UINT_PTR timerId = std::exchange(_recoveryRetryTimerId, 0u);
    if (_hwnd && timerId != 0u)
        static_cast<void>(KillTimer(_hwnd, timerId));
}

void ControlHost::OnRecoveryRetryDue() noexcept
{
    CancelRecoveryRetry();
    if (_nativeRedrawSuppressed || ! _nativePresentationVisible || ! IsSwapChainActiveHostWindow(_hwnd, _widthPx, _heightPx))
        return;
    // A composition chain whose first frame is presented but whose content commit failed: commit again (a failure arms the next,
    // longer retry), then ask for a frame as any retry does.
    CommitPendingCompositionContent();
    // The retry is an ordinary paint: a hidden window waits for its show, which paints anyway.
    InvalidateFor(static_cast<uint8_t>(Detail::Trace::FrameReason::Recovery));
}

void CALLBACK ControlHost::RecoveryRetryTimerProc(HWND hwnd, UINT, UINT_PTR timerId, DWORD) noexcept
{
    ControlHost* host = nullptr;
    {
        const std::scoped_lock lock(GetAttachedWindowHostsMutex());
        const auto& hosts = GetAttachedWindowHosts();
        const auto found  = std::ranges::find(hosts, hwnd, &WindowHostAttachment::hwnd);
        if (found != hosts.end() && found->ownerThreadId == GetCurrentThreadId())
            host = found->host;
    }
    // Attachment changes are owner-thread-only, so the host found here stays attached while it handles the retry.
    if (host && host->_recoveryRetryTimerId == timerId)
        host->OnRecoveryRetryDue();
}

// Native frame pacing (W3.6; Specs/Rendering/Rendering_Win32Host.md, "Frame pacing"). DxUi.FramePacer.h owns the credit and
// the thread-pool wait; the host decides when a frame is wanted, what a frame does and how a render may present.
void Detail::FramePacerDeleter::operator()(FramePacer* pacer) const noexcept
{
    delete pacer;
}

namespace
{
// The skip timer: a paced tick that presented nothing keeps its credit and ticks again one refresh period later.
constexpr UINT_PTR kPacedSkipTimerTag = 0x44785053u;

// The region a deferred frame must repaint: the given one, or the whole client area when there is none or it is empty. A
// render treats an empty rcPaint as a full frame (ResolveWindowHostDirtyRectMetrics), and a window that is not on any monitor
// receives an empty rcPaint for a full invalidation, so its deferral must keep the whole client area, not the empty rectangle.
[[nodiscard]] RECT DeferredRegion(HWND hwnd, const RECT* dirtyRectPx) noexcept
{
    if (dirtyRectPx && dirtyRectPx->left < dirtyRectPx->right && dirtyRectPx->top < dirtyRectPx->bottom)
        return *dirtyRectPx;
    RECT client{};
    static_cast<void>(GetClientRect(hwnd, &client));
    return client;
}

// The result the next present on this thread reports instead of its own (Support/FramePacing.Tests.Hooks.h); S_OK: none.
thread_local HRESULT t_nextPresentResultForTest = S_OK;

// Gives a deferred paint that lost its wake one again (the pacer's invariant, DxUi.FramePacer.h): with the credit held, the
// region goes back to the window's update region and the next WM_PAINT renders it with that credit; without it, the wait is
// armed. A paced frame running now renders what it holds itself.
// W4.9: the deferred region itself waits in the host's paint region; true when the caller must give the window's update
// region its rectangles again (ControlHost::InvalidatePaintRegion).
[[nodiscard]] bool RestoreDeferredPaintWake(Detail::FramePacer& pacer) noexcept
{
    if (! pacer.HasDeferred() || pacer.IsWaitArmed() || pacer.framing)
        return false;
    if (! pacer.HasCredit())
    {
        static_cast<void>(pacer.Arm());
        return false;
    }
    static_cast<void>(pacer.TakeDeferred());
    return true;
}

// Debug: after a pacer transition, a deferred paint has a wake (an armed wait, or the paced frame rendering it now).
void CheckFramePacerInvariant([[maybe_unused]] const Detail::FramePacer& pacer) noexcept
{
#if defined(_DEBUG)
    if (pacer.HasDeferred() && ! pacer.IsWaitArmed() && ! pacer.framing)
    {
        ++Detail::Work().frame.pacerInvariantViolations;
        Debug::Error(L"DxUi::ControlHost: a deferred paint has no wake (no armed wait, no paced frame rendering it)");
    }
    // W3.7: so does a pending pointer move (or a flush posted for it).
    if (pacer.pointerMovePending && ! pacer.IsWaitArmed() && ! pacer.framing && ! pacer.pointerFlushPosted)
    {
        ++Detail::Work().frame.pacerInvariantViolations;
        Debug::Error(L"DxUi::ControlHost: a pending pointer move has no wake (no armed wait, no paced frame, no posted flush)");
    }
#endif
}

// A compositor target the frame can be shown at lies after now and at most this many refresh periods ahead. The frame the
// compositor is composing (CONFIRMED) targets the next vertical blank, at most one period away, and the compositor composes
// at most one frame ahead of that, so a genuine target is within two periods; one more period absorbs the time between the
// clock read and the statistics read and rounding of the reported period. A latency-1 chain adds nothing: its frame is shown
// in the frame the target names, or later. A target beyond this, or a period longer than kFramePacerMaxPeriodMs (no display
// composes below 10 Hz), is not one the compositor could have meant: the frame samples now instead.
constexpr uint64_t kFramePacerMaxTargetPeriods = 3u;
constexpr uint64_t kFramePacerMaxPeriodMs      = 100u;
} // namespace

void Detail::SetNextPresentResultForTest(HRESULT result) noexcept
{
    t_nextPresentResultForTest = result;
}

void Detail::SetNextPresentRectOutOfBufferForTest() noexcept
{
    t_nextPresentRectOutOfBufferForTest = true;
}

void Detail::FailNextPacedFramePostForTest(HWND hwnd) noexcept
{
    g_failNextPacedFramePostWindowForTest = hwnd;
}

void ControlHost::BindFramePacer() noexcept
{
    if (_embedded || ! _swapChain || ! _hwnd)
        return;
    if (! _framePacer)
    {
        _framePacer.reset(new (std::nothrow) Detail::FramePacer());
        if (! _framePacer)
        {
            ++Detail::Work().frame.pacerUnavailable;
            return;
        }
    }
    if ((_swapChainFlags & DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT) == 0u || ! _framePacer->BindChain(_hwnd, _swapChain.get()))
    {
        ++Detail::Work().frame.pacerUnavailable;
        Debug::Warning(L"DxUi::ControlHost: no frame-latency waitable object; presenting unpaced hwnd=0x{:X}", reinterpret_cast<uintptr_t>(_hwnd));
        _framePacer->ReleaseChain();
        return;
    }
    // A chain recreated while something animates takes the every-frame requests back from the dispatcher.
    if (GetFrameScheduleWake().kind == FrameScheduleWake::Kind::Continuous)
        OnFrameScheduleChanged();
}

void ControlHost::ReleaseFramePacerChain() noexcept
{
    if (! _framePacer)
        return;
    const bool wasContinuous = _framePacer->continuous;
    StopPacedContinuous(true);
    // Cancel, drain, close the handle: only then may the caller release the swap chain.
    _framePacer->ReleaseChain();
    if (_framePacer->HoldsWaitable())
    {
        ++Detail::Work().frame.pacerTeardownOrderViolations;
        Debug::Error(L"DxUi::ControlHost: frame pacer still holds its wait or waitable object at swap-chain release");
    }
    // W3.7: a pending move lost its wait (this may run inside a render): it is dispatched from a posted flush, or dropped by a
    // detach.
    if (_framePacer->pointerMovePending)
    {
        if (_detachInProgress.load(std::memory_order_acquire) || ! _hwnd)
            DropPendingPointerMove();
        else
            EnsurePendingPointerMoveWake();
    }
    // Until a new chain binds, every-frame requests go back to the dispatcher's periodic timer.
    if (wasContinuous && _hwnd && ! _detachInProgress.load(std::memory_order_acquire))
        OnFrameScheduleChanged();
}

// W4.9, native partial present (Rendering_Win32Host.md, "Partial present").
void ControlHost::InvalidatePaintRegion() const noexcept
{
    if (! _hwnd)
        return;
    if (_paintRegion.full)
    {
        static_cast<void>(InvalidateRect(_hwnd, nullptr, FALSE));
        return;
    }
    // A frame is asked for, but nothing visible joined the region (a change scrolled out of view): the frame still runs (layout,
    // publication) and repaints one pixel.
    if (_paintRegion.count == 0u)
    {
        constexpr RECT kOnePixel{0, 0, 1, 1};
        static_cast<void>(InvalidateRect(_hwnd, &kOnePixel, FALSE));
        return;
    }
    for (size_t index = 0u; index < _paintRegion.count; ++index)
        static_cast<void>(InvalidateRect(_hwnd, &_paintRegion.rects[index], FALSE));
}

int ControlHost::ReadUpdateRegion(HWND hwnd) noexcept
{
    if (! _updateRegion)
        _updateRegion.reset(CreateRectRgn(0, 0, 0, 0));
    if (! _updateRegion)
        return ERROR;
    return GetUpdateRgn(hwnd, _updateRegion.get(), FALSE);
}

void ControlHost::FoldUpdateRegion(int updateRegionType) noexcept
{
    if (updateRegionType == SIMPLEREGION || updateRegionType == COMPLEXREGION)
    {
        // Up to 16 rectangles read without heap work; a region of more is taken as its bounding box.
        struct RegionData final
        {
            RGNDATAHEADER header;
            std::array<RECT, 16u> rects;
        };
        RegionData data{};
        const DWORD needed = GetRegionData(_updateRegion.get(), 0u, nullptr);
        if (needed != 0u && needed <= sizeof(data) && GetRegionData(_updateRegion.get(), sizeof(data), reinterpret_cast<RGNDATA*>(&data)) != 0u)
        {
            for (DWORD index = 0u; index < data.header.nCount && index < data.rects.size(); ++index)
                PaintExtentAccess::AddPx(*this, data.rects[index]);
            return;
        }
        RECT box{};
        if (GetRgnBox(_updateRegion.get(), &box) != ERROR)
        {
            PaintExtentAccess::AddPx(*this, box);
            return;
        }
        PaintExtentAccess::MarkFull(*this);
        return;
    }
    // Nothing readable (a window off every monitor may see its update region clipped away): the host's own region alone, or the
    // whole window when it holds nothing (as an empty rcPaint always did).
    if (! _paintRegion.full && _paintRegion.count == 0u)
        PaintExtentAccess::MarkFull(*this);
}

void ControlHost::RequireWholeFrame(uint8_t reason) noexcept
{
#if DXUI_ENABLE_DIAGNOSTICS
    // W4.9: a whole-frame requirement a verifier's reference paint (or repaint) raised, such as a show delivered by a message pump
    // a Paint ran, is dropped like its invalidations: the next frame is the region frame a program without the verifier presents.
    if (Detail::VerifierPaintDropsRequests()) [[unlikely]]
    {
        Detail::g_referencePaintDroppedWholeFrames.fetch_add(1u, std::memory_order_relaxed);
        return;
    }
#endif
    _forceFullPresentAfterBufferReset = true;
    // A frame with several reasons counts the first recorded.
    if (_wholeFrameReason == 0u)
        _wholeFrameReason = reason;
}

bool ControlHost::PacedPaintMayRender(const RECT& paintRectPx) noexcept
{
    if (! _framePacer || ! _framePacer->IsPaced())
        return true;
    // A render that cannot present (hidden, zero-sized) needs no credit: it returns before presenting.
    if (! _nativePresentationVisible || ! _hwnd || ! IsSwapChainActiveHostWindow(_hwnd, _widthPx, _heightPx))
        return true;
    if (_framePacer->TryAcquire())
        return true;
    // No credit: the region is validated now and rendered at the next paced frame. Never a wait here.
    _framePacer->Defer(DeferredRegion(_hwnd, &paintRectPx));
    ++Detail::Work().frame.pacerDeferredPaints;
    static_cast<void>(_framePacer->Arm());
    CheckFramePacerInvariant(*_framePacer);
    return false;
}

// W3.7, pointer-move pacing (Rendering_Win32Host.md, "Pointer-move pacing").
bool ControlHost::MayRenderOwedFrameForPointerMove() const noexcept
{
    // Never from inside a render, a paced frame, a tick wake or another handler of this host (one that pumps messages: a modal
    // loop a click opened, a drag loop, a foreign pump): the move then waits with a wake instead of rendering here.
    return _messageDepth <= 1u && ! _frameInFlight && ! _tickWakeFrame && _framePacer && ! _framePacer->framing;
}

bool ControlHost::DeferPointerMove(WPARAM wParam, LPARAM lParam) noexcept
{
    const uint64_t attachment = _nativeAttachmentRevision;
    const uint64_t revision   = ++_pointerMoveRevision;
    const bool presentable =
        _framePacer && _framePacer->IsPaced() && _hwnd && _nativePresentationVisible && IsSwapChainActiveHostWindow(_hwnd, _widthPx, _heightPx);
    if (! presentable)
    {
        // Unpaced, hidden or zero-sized: there is no frame to wait for. A move still pending from before goes first.
        FlushPendingPointerMove();
        return _nativeAttachmentRevision != attachment || _pointerMoveRevision != revision;
    }
    const bool merging = _framePacer->pointerMovePending;
    // W2.9: the hit result of this move's pointer event (the walk of its cursor query) goes with the move. The owed frame
    // rendered below (its nested WM_PAINT ends the event) and a hold until the next paced frame keep it, and the dispatch
    // reuses it while its key (point, root, interaction and hit revisions, a live target) holds; any change a hit test reads
    // in between moves a revision, and the dispatch then walks once more.
    const bool eventOpen     = _pointerHitEventOpen;
    PointerHitCache eventHit = eventOpen ? _pointerHitCache : PointerHitCache{};
    // A move delivered while this host renders (a control's paint that pumps or sends) is never dispatched into that render.
    const bool rendering = _frameInFlight;
    if (! merging && ! rendering)
    {
        bool credit = _framePacer->TryAcquire();
        // The credit is held, but the previous move's frame has not rendered yet (WM_PAINT ranks below input): that frame
        // renders now, with the credit, and this move waits for the next one. At most one dispatch per presented frame.
        if (credit && _pointerMoveOwesFrame && GetUpdateRect(_hwnd, nullptr, FALSE) != FALSE)
        {
            if (MayRenderOwedFrameForPointerMove())
            {
                ++Detail::Work().frame.pointerMoveOwedRenders;
                const HWND hwnd = _hwnd;
                static_cast<void>(UpdateWindow(hwnd));
                if (! IsAttachedWindowHostRegistered(this) || _nativeAttachmentRevision != attachment || _hwnd != hwnd || _pointerMoveRevision != revision)
                    return true; // The frame retired the attachment or dispatched a newer move.
                if (! _framePacer || ! _framePacer->IsPaced())
                    return false;
                credit = _framePacer->TryAcquire();
                if (credit && eventOpen)
                {
                    // Dispatched at once after all: the event the render's WM_PAINT ended is this move's again.
                    _pointerHitEventOpen = true;
                    _pointerHitCache     = std::move(eventHit);
                }
            }
            else
                credit = false;
        }
        if (credit)
            return false;
    }
    ++Detail::Work().frame.pointerMovesCoalesced;
    auto& pending   = _pendingPointerMove;
    pending.wParam  = wParam;
    pending.lParam  = lParam;
    pending.pointer = _pointerDetails;
    pending.moves   = merging ? pending.moves + 1u : 1u;
    // The latest move's event replaces a merged one's: the dispatch is at the latest point.
    pending.hit = std::move(eventHit);
    if (Detail::Trace::Listening()) [[unlikely]]
    {
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        if (! merging || pending.firstArrival == 0u)
        {
            pending.firstInput   = _trace.inputSequence;
            pending.firstArrival = static_cast<uint64_t>(now.QuadPart);
        }
        pending.lastInput   = _trace.inputSequence;
        pending.lastArrival = static_cast<uint64_t>(now.QuadPart);
    }
    _framePacer->pointerMovePending = true;
    EnsurePendingPointerMoveWake();
    if (_framePacer)
        CheckFramePacerInvariant(*_framePacer);
    return true;
}

void ControlHost::DispatchPointerMove(
    WPARAM wParam, LPARAM lParam, uint64_t firstInput, uint64_t lastInput, uint64_t firstArrivalQpc, uint64_t lastArrivalQpc, uint32_t moves) noexcept
{
    ++Detail::Work().frame.pointerMoveDispatches;
    const HWND hwnd           = _hwnd;
    const uint64_t attachment = _nativeAttachmentRevision;
    const uint64_t revision   = _pointerMoveRevision;
    const auto point          = D2D1::Point2F(PixelsToDip(static_cast<float>(GET_X_LPARAM(lParam))), PixelsToDip(static_cast<float>(GET_Y_LPARAM(lParam))));
    const NativeHostCall hostCall(*this);
    UpdateHover(point, static_cast<UINT>(wParam));
    if (! hostCall.IsAlive() || ! hwnd || _nativeAttachmentRevision != attachment || _hwnd != hwnd || _pointerMoveRevision != revision)
        return;
    const bool paced     = _framePacer && _framePacer->IsPaced();
    const bool listening = Detail::Trace::Listening();
    if (! paced && ! listening)
        return;
    // Whether the move left a frame owed: the window's update region, or a paint the pacer deferred.
    const bool owesFrame = GetUpdateRect(hwnd, nullptr, FALSE) != FALSE || (_framePacer && _framePacer->HasDeferred());
    if (owesFrame)
        _pointerMoveOwesFrame = true;
    else
        ++Detail::Work().frame.pointerMovesNoFrame;
    if (listening) [[unlikely]]
        Detail::Trace::InputDispatched(_trace, firstInput, lastInput, firstArrivalQpc, lastArrivalQpc, moves, owesFrame);
}

void ControlHost::FlushPendingPointerMove() noexcept
{
    if (! _framePacer || ! _framePacer->pointerMovePending)
        return;
    const NativeHostCall hostCall(*this);
    PendingPointerMove move         = std::move(_pendingPointerMove);
    _pendingPointerMove             = {};
    _framePacer->pointerMovePending = false;
    _framePacer->pointerFlushPosted = false;
    // The move's own device while it is dispatched; then the device of the message being handled, if any, again.
    const uint64_t attachment    = _nativeAttachmentRevision;
    const PointerDetails current = _pointerDetails;
    SetPointerDetails(move.pointer);
    // W2.9: the move is dispatched in its own pointer event, with the hit result its cursor query left (none when it had no
    // cursor query: an event of its own); then the event of the message being handled, if any, again.
    const bool outerEventOpen     = _pointerHitEventOpen;
    PointerHitCache outerEventHit = std::move(_pointerHitCache);
    _pointerHitEventOpen          = true;
    _pointerHitCache              = std::move(move.hit);
    DispatchPointerMove(move.wParam, move.lParam, move.firstInput, move.lastInput, move.firstArrival, move.lastArrival, move.moves);
    if (hostCall.IsAlive() && IsAttachedWindowHostRegistered(this) && _nativeAttachmentRevision == attachment)
    {
        SetPointerDetails(current);
        _pointerHitEventOpen = outerEventOpen;
        _pointerHitCache     = outerEventOpen ? std::move(outerEventHit) : PointerHitCache{};
    }
}

void ControlHost::DropPendingPointerMove() noexcept
{
    _pendingPointerMove = {};
    if (_framePacer)
    {
        _framePacer->pointerMovePending = false;
        _framePacer->pointerFlushPosted = false;
    }
}

void ControlHost::EnsurePendingPointerMoveWake() noexcept
{
    if (! _framePacer || ! _framePacer->pointerMovePending || _framePacer->IsWaitArmed() || _framePacer->pointerFlushPosted)
        return;
    // The next retired frame, when no credit is held; otherwise (the credit is held while this host may not render here, or the
    // chain is gone) a posted flush.
    if (_framePacer->IsPaced() && ! _framePacer->HasCredit() && _framePacer->Arm())
        return;
    PostPointerMoveFlush();
}

void ControlHost::PostPointerMoveFlush() noexcept
{
    const WndMsg::RegisteredMessage message = WndMsg::WindowHostPointerMoveFlush();
    // Identities come from the pacer's process-wide counter: never reused, never 0.
    const uint64_t request = Detail::FramePacerRequestCounter().fetch_add(1u, std::memory_order_relaxed) + 1u;
    if (_hwnd && message && PostMessageW(_hwnd, message.value, static_cast<WPARAM>(request), 0) != FALSE)
    {
        _pendingPointerMove.flushRequest = request;
        _framePacer->pointerFlushPosted  = true;
        return;
    }
    // A move is never lost: without a posted wake it is dispatched now.
    Debug::Error(L"DxUi::ControlHost: posting the pointer-move flush failed: {}", GetLastError());
    FlushPendingPointerMove();
}

bool ControlHost::AcquirePresentCredit(const RECT* dirtyRectPx) noexcept
{
    if (_renderPresentMode == RenderPresentMode::CaptureOnly)
        return false;
    if (! _framePacer || ! _framePacer->IsPaced() || _framePacer->TryAcquire())
        return true;
    if (_renderPresentMode == RenderPresentMode::WaitForCredit)
    {
        // A caller that reads the presented result (the first frame at show, a test's render): a bounded wait, never in
        // WM_PAINT or WM_SIZE.
        if (_framePacer->AcquireWithin(Detail::kFramePacerSynchronousWaitMs))
            return true;
        ++Detail::Work().frame.pacerSynchronousTimeouts;
    }
    // No credit: never present into a full queue. The frame stays deferred to the next paced frame.
    _framePacer->Defer(DeferredRegion(_hwnd, dirtyRectPx));
    static_cast<void>(_framePacer->Arm());
    return false;
}

void ControlHost::AfterPacedPresent() noexcept
{
    if (! _framePacer || ! _framePacer->IsPaced())
        return;
    KillPacedSkipTimer();
    if (_framePacer->HasCredit())
    {
        // The present did not return S_OK and kept the credit: nothing may wait for a unit no retirement may return. A deferred
        // paint goes back to the window's update region, and an animation ticks again a period later.
        if (RestoreDeferredPaintWake(*_framePacer))
            InvalidatePaintRegion();
        if (_framePacer->continuous)
            ArmPacedSkipTimer();
    }
    // The next frame: wanted while something animates or a paint waits. The present just spent the credit, so arming waits
    // for that frame to retire.
    else
    {
        // W3.7: the frame a dispatched move owed is presented; the next move waits for this one to retire.
        _pointerMoveOwesFrame = false;
        if (_framePacer->continuous || _framePacer->HasDeferred() || _framePacer->pointerMovePending)
            static_cast<void>(_framePacer->Arm());
    }
    EnsurePendingPointerMoveWake();
    CheckFramePacerInvariant(*_framePacer);
}

void ControlHost::StartPacedContinuous() noexcept
{
    if (! _framePacer || ! _framePacer->IsPaced() || _framePacer->continuous)
        return;
    _framePacer->continuous = true;
    if (_framePacer->HasCredit())
        ArmPacedSkipTimer();
    else
        static_cast<void>(_framePacer->Arm());
}

void ControlHost::DropDeferredPacedFrame() noexcept
{
    if (! _framePacer)
        return;
    const bool hadDeferred = _framePacer->HasDeferred();
    _framePacer->DropDeferred();
    if (hadDeferred)
    {
        RequireWholeFrame(WholeFrame::kShown);
        PaintExtentAccess::MarkFull(*this);
    }
}

void ControlHost::StopPacedContinuous(bool hidden) noexcept
{
    if (! _framePacer)
        return;
    _framePacer->continuous = false;
    KillPacedSkipTimer();
    if (_framePacer->timelineAcquired)
    {
        _framePacer->timelineAcquired = false;
        if (auto* const dispatcher = Ui::AnimationDispatcher::TryGetInstance())
            dispatcher->EndPacedTimeline();
    }
    // A hidden host paints nothing; dropping deferred damage requires a whole frame on show.
    if (hidden)
        DropDeferredPacedFrame();
    // Nothing wanted: nothing stays armed. A unit the wait took is kept as the credit. A pending pointer move (W3.7) wants the
    // next frame.
    if (! _framePacer->HasDeferred() && ! _framePacer->pointerMovePending)
        _framePacer->Cancel();
    CheckFramePacerInvariant(*_framePacer);
}

void ControlHost::ArmPacedSkipTimer() noexcept
{
    if (! _framePacer || ! _hwnd || _framePacer->skipTimerId != 0u)
        return;
    LARGE_INTEGER frequency{};
    static_cast<void>(QueryPerformanceFrequency(&frequency));
    const uint64_t periodMs =
        (_framePacer->periodQpc != 0u && frequency.QuadPart > 0) ? (_framePacer->periodQpc * 1'000u) / static_cast<uint64_t>(frequency.QuadPart) : 16u;
    const UINT elapseMs    = static_cast<UINT>(std::clamp<uint64_t>(periodMs, 1u, 100u));
    const UINT_PTR timerId = NextWindowHostTimerId(kPacedSkipTimerTag);
    if (SetCoalescableTimer(_hwnd, timerId, elapseMs, &ControlHost::PacedSkipTimerProc, TIMERV_NO_COALESCING) == 0u)
    {
        Debug::Error(L"DxUi::ControlHost: SetCoalescableTimer for the paced skip timer failed: {}", GetLastError());
        return;
    }
    _framePacer->skipTimerId = timerId;
}

void ControlHost::KillPacedSkipTimer() noexcept
{
    if (! _framePacer)
        return;
    const UINT_PTR timerId = std::exchange(_framePacer->skipTimerId, 0u);
    if (_hwnd && timerId != 0u)
        static_cast<void>(KillTimer(_hwnd, timerId));
}

void CALLBACK ControlHost::PacedSkipTimerProc(HWND hwnd, UINT, UINT_PTR timerId, DWORD) noexcept
{
    ControlHost* host = nullptr;
    {
        const std::scoped_lock lock(GetAttachedWindowHostsMutex());
        const auto& hosts = GetAttachedWindowHosts();
        const auto found  = std::ranges::find(hosts, hwnd, &WindowHostAttachment::hwnd);
        if (found != hosts.end() && found->ownerThreadId == GetCurrentThreadId())
            host = found->host;
    }
    if (! host || ! host->_framePacer || timerId != host->_framePacer->skipTimerId)
        return;
    host->KillPacedSkipTimer();
    // As the dispatcher's timers: a timer that fires after the failure host has gone does nothing.
    const Failure::Scope failureScope(std::nothrow);
    if (! failureScope.IsActive())
        return;
    ++Detail::Work().wakes.pacerTimer;
    if (Detail::Trace::Listening()) [[unlikely]]
        Detail::Trace::Wake(Detail::Trace::WakeSource::PacerTimer, Detail::Trace::HostIdOf(host->_trace));
    // The credit was spent meanwhile (a paint presented): the next frame comes from the wait instead.
    if (! host->_framePacer->HasCredit())
    {
        if (host->_framePacer->continuous)
            static_cast<void>(host->_framePacer->Arm());
        CheckFramePacerInvariant(*host->_framePacer);
        return;
    }
    host->RunPacedFrame();
}

void ControlHost::OnPacedFrameMessage(WPARAM request) noexcept
{
    ++Detail::Work().wakes.pacedFrame;
    if (Detail::Trace::Listening()) [[unlikely]]
        Detail::Trace::Wake(Detail::Trace::WakeSource::PacedFrame, Detail::Trace::HostIdOf(_trace));
    if (! _framePacer)
    {
        ++Detail::Work().frame.pacerStaleFrames;
        return;
    }
    switch (_framePacer->OnFrameMessage(request))
    {
        case Detail::FramePacer::FrameMessage::Stale: return;
        case Detail::FramePacer::FrameMessage::TimedOut:
        {
            // W3.7: a pending pointer move waits at most one timeout: it is dispatched now, without a present; the frame it
            // asks for defers like any other paint.
            if (_framePacer->pointerMovePending)
            {
                const NativeHostCall hostCall(*this);
                const uint64_t attachment       = _nativeAttachmentRevision;
                Detail::FramePacer* const pacer = _framePacer.get();
                const uint64_t chain            = pacer->ChainGeneration();
                _framePacer->framing            = true;
                FlushPendingPointerMove();
                if (! hostCall.IsAlive() || ! IsAttachedWindowHostRegistered(this) || _nativeAttachmentRevision != attachment || _framePacer.get() != pacer ||
                    pacer->ChainGeneration() != chain)
                    return;
                _framePacer->framing = false;
            }
            // A stalled compositor: nothing is presented into a full queue and the UI thread never waits. The frame stays
            // deferred and the wait is armed again, so a pending frame costs one wake per timeout and nothing else does.
            if (IsScheduleSuspended() || ! IsHostWindowEffectivelyVisible(_hwnd))
                DropDeferredPacedFrame();
            if (_framePacer->continuous || _framePacer->HasDeferred())
                static_cast<void>(_framePacer->Arm());
            CheckFramePacerInvariant(*_framePacer);
            // A frame still deferred cannot be presented while the compositor stalls: content its render prepared is published
            // now, so text services and UI Automation wait at most one timeout for it, not until the display composes again.
            if (_framePacer->HasDeferred())
                PublishPreparedContent();
            return;
        }
        case Detail::FramePacer::FrameMessage::Signaled: RunPacedFrame(); return;
    }
}

void ControlHost::RunPacedFrame() noexcept
{
    const HWND hwnd = _hwnd;
    if (! hwnd || ! _framePacer || _framePacer->framing)
        return;
    const NativeHostCall hostCall(*this);
    const uint64_t attachment       = _nativeAttachmentRevision;
    Detail::FramePacer* const pacer = _framePacer.get();
    const uint64_t chain            = pacer->ChainGeneration();
    const auto visible              = [&]() noexcept { return _nativePresentationVisible && ! IsScheduleSuspended() && IsHostWindowEffectivelyVisible(hwnd); };
    if (! visible())
        DropDeferredPacedFrame();
    // Until the deferred paint is handed to WM_PAINT below, this frame is its wake. A host or pacer gone meanwhile owns no flag.
    _framePacer->framing = true;
    const auto alive     = [&]() noexcept
    {
        return hostCall.IsAlive() && IsAttachedWindowHostRegistered(this) && _nativeAttachmentRevision == attachment && _hwnd == hwnd &&
               _framePacer.get() == pacer && pacer->ChainGeneration() == chain;
    };
    // W3.7: the pointer move that waited for this frame is dispatched first, before any Tick and before the frame renders.
    if (_framePacer->pointerMovePending)
    {
        FlushPendingPointerMove();
        if (! alive())
            return;
    }
    if (_framePacer->continuous)
    {
        ++Detail::Work().frame.pacedFrames;
        // A hidden host is not sampled: the wake observes it hidden and stops (the frame schedule's own rule).
        const uint64_t nowTickMs = visible() ? SamplePacedFrameTime() : GetAnimationTickMs();
        bool hostGone            = false;
        static_cast<void>(OnScheduledWake(nowTickMs, &hostGone));
        if (hostGone || ! alive())
        {
            if (alive())
            {
                if (! visible())
                    DropDeferredPacedFrame();
                _framePacer->framing = false;
            }
            return;
        }
    }
    if (visible())
    {
        if (_framePacer->HasDeferred())
        {
            // W4.9: the deferred region waits in the paint region; its rectangles become the update region again.
            static_cast<void>(_framePacer->TakeDeferred());
            InvalidatePaintRegion();
        }
        _framePacer->framing = false;
        // WM_PAINT now, with the credit held: it renders and presents.
        if (GetUpdateRect(hwnd, nullptr, FALSE) != FALSE)
            static_cast<void>(UpdateWindow(hwnd));
        if (! alive())
            return;
    }
    else
        DropDeferredPacedFrame();
    _framePacer->framing = false;
    if (_framePacer->continuous)
    {
        // A tick that presented nothing keeps its credit and ticks again one period later; never waits while holding it.
        if (_framePacer->HasCredit())
            ArmPacedSkipTimer();
        else
            static_cast<void>(_framePacer->Arm());
    }
    CheckFramePacerInvariant(*_framePacer);
}

uint64_t ControlHost::SamplePacedFrameTime() noexcept
{
    if (_animationClockForTest.has_value())
    {
        if (Detail::Trace::Listening()) [[unlikely]]
            Detail::Trace::FramePaced(_trace, Detail::Trace::PacedSampleSource::TestClock, 0u, 0u, 0u, false);
        return *_animationClockForTest;
    }
    auto* const dispatcher = Ui::AnimationDispatcher::TryGetInstance();
    if (! dispatcher || ! _framePacer)
        return GetAnimationTickMs();
    if (! _framePacer->timelineAcquired)
    {
        _framePacer->timelineAcquired = true;
        dispatcher->BeginPacedTimeline();
    }
    LARGE_INTEGER now{};
    static_cast<void>(QueryPerformanceCounter(&now));
    const auto nowQpc  = static_cast<uint64_t>(now.QuadPart);
    uint64_t targetQpc = 0u;
    uint64_t periodQpc = 0u;
    HRESULT hrStats    = S_OK;
    if (_debugCompositorStatsSet)
    {
        hrStats   = _debugCompositorStatsResult;
        targetQpc = _debugCompositorTargetQpc;
        periodQpc = _debugCompositorPeriodQpc;
    }
    else
    {
        // The frame the compositor is composing now (CONFIRMED; a CREATED frame has no statistics yet) names the next
        // vertical blank it targets and the refresh period.
        COMPOSITION_FRAME_ID frameId{};
        COMPOSITION_FRAME_STATS stats{};
        std::array<COMPOSITION_TARGET_ID, 4u> targets{};
        UINT targetCount = 0u;
        hrStats          = DCompositionGetFrameId(COMPOSITION_FRAME_ID_CONFIRMED, &frameId);
        if (SUCCEEDED(hrStats))
            hrStats = DCompositionGetStatistics(frameId, &stats, static_cast<UINT>(targets.size()), targets.data(), &targetCount);
        targetQpc = stats.targetTime;
        periodQpc = stats.framePeriod;
    }
    Detail::Trace::PacedSampleSource source = Detail::Trace::PacedSampleSource::Compositor;
    uint64_t presentQpc                     = nowQpc;
    LARGE_INTEGER frequency{};
    static_cast<void>(QueryPerformanceFrequency(&frequency));
    if (FAILED(hrStats) || periodQpc == 0u || targetQpc == 0u)
    {
        // Unavailable (some remote sessions report no period): sample the current time, with the hitch clamp.
        ++Detail::Work().frame.pacerStatsFallbacks;
        source    = Detail::Trace::PacedSampleSource::Fallback;
        targetQpc = 0u;
    }
    else
    {
        // The first target time after now: the frame this present will be shown in.
        presentQpc = targetQpc;
        if (presentQpc <= nowQpc)
            presentQpc += ((nowQpc - presentQpc) / periodQpc + 1u) * periodQpc;
        // Valid only between now and kFramePacerMaxTargetPeriods periods ahead: the timeline's anchor follows the target, so a
        // target the compositor could not have meant would hold the timeline until real time reached it. Such a frame samples
        // now and is counted; the anchor then never lies further ahead of real time than that bound.
        const auto maxPeriodQpc = static_cast<uint64_t>(frequency.QuadPart) * kFramePacerMaxPeriodMs / 1'000u;
        if (periodQpc > maxPeriodQpc || presentQpc - nowQpc > kFramePacerMaxTargetPeriods * periodQpc)
        {
            ++Detail::Work().frame.pacerTargetsOutOfRange;
            source     = Detail::Trace::PacedSampleSource::Fallback;
            targetQpc  = 0u;
            presentQpc = nowQpc;
        }
        else
        {
            targetQpc              = presentQpc;
            _framePacer->periodQpc = periodQpc;
        }
    }
    const uint64_t periodUs                           = (source == Detail::Trace::PacedSampleSource::Compositor && frequency.QuadPart > 0)
                                                            ? periodQpc * 1'000'000u / static_cast<uint64_t>(frequency.QuadPart)
                                                            : 0u;
    const Ui::AnimationDispatcher::PacedSample sample = dispatcher->AdvancePacedTimeline(presentQpc, periodUs);
    _framePacer->lastSample                           = sample.sampleQpc;
    if (Detail::Trace::Listening()) [[unlikely]]
        Detail::Trace::FramePaced(_trace, source, targetQpc, sample.sampleQpc, periodQpc, sample.clamped);
    return sample.tickMs;
}

#if DXUI_ENABLE_DIAGNOSTICS
bool ControlHost::CaptureCurrentBackBuffer(WindowHostBitmapCapture& out) noexcept
{
    const Failure::Scope failureScope;
    if (! _swapChain || ! _d3dDevice || ! _d3dContext)
    {
        return false;
    }

    wil::com_ptr_nothrow<ID3D11Texture2D> backBuffer;
    if (FAILED(_swapChain->GetBuffer(0, IID_PPV_ARGS(backBuffer.addressof()))) || ! backBuffer)
    {
        return false;
    }

    D3D11_TEXTURE2D_DESC desc{};
    backBuffer->GetDesc(&desc);
    desc.BindFlags      = 0u;
    desc.MiscFlags      = 0u;
    desc.Usage          = D3D11_USAGE_STAGING;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;

    wil::com_ptr_nothrow<ID3D11Texture2D> staging;
    if (FAILED(_d3dDevice->CreateTexture2D(&desc, nullptr, staging.addressof())) || ! staging)
    {
        return false;
    }

    _d3dContext->CopyResource(staging.get(), backBuffer.get());

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(_d3dContext->Map(staging.get(), 0u, D3D11_MAP_READ, 0u, &mapped)))
    {
        return false;
    }
    const auto unmapGuard = wil::scope_exit([&] { _d3dContext->Unmap(staging.get(), 0u); });

    out.widthPx  = desc.Width;
    out.heightPx = desc.Height;
    out.bgraPixels.resize(static_cast<size_t>(desc.Width) * static_cast<size_t>(desc.Height) * 4u);
    for (UINT rowIndex = 0u; rowIndex < desc.Height; ++rowIndex)
    {
        const auto* const sourceRow = static_cast<const uint8_t*>(mapped.pData) + (static_cast<size_t>(mapped.RowPitch) * rowIndex);
        auto* const targetRow       = out.bgraPixels.data() + (static_cast<size_t>(rowIndex) * static_cast<size_t>(desc.Width) * 4u);
        std::copy_n(sourceRow, static_cast<size_t>(desc.Width) * 4u, targetRow);
    }

    return true;
}

namespace
{
// W4.9: the window host's frame verifier keeps, per window, the whole reference of the last region frame it checked, for a test
// that compares the presented image with it (GetLastWindowFrameReferenceForTest).
struct WindowFrameReference final
{
    HWND hwnd = nullptr;
    WindowHostBitmapCapture reference;
};
thread_local WindowFrameReference t_windowFrameReference;
std::atomic<uint64_t> g_windowFramesVerified{0u};
std::atomic<uint64_t> g_windowFrameMismatches{0u};
// The outside check (Detail::GetWindowFrameCheckTotalsForTest): the region frames it ran in, and those in which, and the pixels
// at which, it skipped a difference inside content animating from the clock.
std::atomic<uint64_t> g_windowFramesOutsideChecked{0u};
std::atomic<uint64_t> g_windowFramesTimeDependent{0u};
std::atomic<uint64_t> g_windowPixelsTimeDependent{0u};

[[nodiscard]] bool ReadTexture(ID3D11Device& device, ID3D11DeviceContext& context, ID3D11Texture2D& texture, WindowHostBitmapCapture& out)
{
    D3D11_TEXTURE2D_DESC desc{};
    texture.GetDesc(&desc);
    desc.BindFlags      = 0u;
    desc.MiscFlags      = 0u;
    desc.Usage          = D3D11_USAGE_STAGING;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    wil::com_ptr_nothrow<ID3D11Texture2D> staging;
    if (FAILED(device.CreateTexture2D(&desc, nullptr, staging.put())) || ! staging)
        return false;
    context.CopyResource(staging.get(), &texture);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context.Map(staging.get(), 0u, D3D11_MAP_READ, 0u, &mapped)))
        return false;
    const auto unmap = wil::scope_exit([&]() noexcept { context.Unmap(staging.get(), 0u); });
    out.widthPx      = desc.Width;
    out.heightPx     = desc.Height;
    out.bgraPixels.resize(static_cast<size_t>(desc.Width) * desc.Height * 4u);
    for (UINT row = 0u; row < desc.Height; ++row)
        std::copy_n(static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(mapped.RowPitch) * row,
                    static_cast<size_t>(desc.Width) * 4u,
                    out.bgraPixels.data() + static_cast<size_t>(row) * desc.Width * 4u);
    return true;
}
} // namespace

namespace Detail
{
bool GetLastWindowFrameReferenceForTest(HWND hwnd, WindowHostBitmapCapture& reference)
{
    if (! hwnd || t_windowFrameReference.hwnd != hwnd || t_windowFrameReference.reference.bgraPixels.empty())
        return false;
    reference = t_windowFrameReference.reference;
    return true;
}
namespace
{
thread_local bool t_missedInvalidationCheck = true;
}
void SetMissedInvalidationCheckForTest(bool enabled) noexcept
{
    t_missedInvalidationCheck = enabled;
}
bool GetMissedInvalidationCheckForTest() noexcept
{
    return t_missedInvalidationCheck;
}
void GetWindowFrameVerificationTotalsForTest(uint64_t& verified, uint64_t& mismatches) noexcept
{
    verified   = g_windowFramesVerified.load(std::memory_order_relaxed);
    mismatches = g_windowFrameMismatches.load(std::memory_order_relaxed);
}
WindowFrameCheckTotals GetWindowFrameCheckTotalsForTest() noexcept
{
    WindowFrameCheckTotals totals;
    totals.regionFrames        = g_windowFramesVerified.load(std::memory_order_relaxed);
    totals.outsideChecked      = g_windowFramesOutsideChecked.load(std::memory_order_relaxed);
    totals.timeDependentFrames = g_windowFramesTimeDependent.load(std::memory_order_relaxed);
    totals.timeDependentPixels = g_windowPixelsTimeDependent.load(std::memory_order_relaxed);
    return totals;
}
} // namespace Detail

void ControlHost::VerifyRegionFrame(const WindowHostBitmapCapture& before,
                                    std::span<const RECT> rects,
                                    bool (*paintWhole)(void*),
                                    bool (*paintRegion)(void*),
                                    void* context,
                                    WindowHostBitmapCapture& drawn) noexcept
{
    drawn = WindowHostBitmapCapture{};
    if (! _swapChain || ! _d3dDevice || ! _d3dContext || ! _d2dContext || ! _targetBitmap || before.bgraPixels.empty())
        return;
    // Neither its allocations nor its creations are the frame's (the test program's allocation counts leave it out).
    if (const auto observer = Detail::verificationScopeObserver)
        observer(true);
    const auto leave = wil::scope_exit([]() noexcept
    {
        if (const auto observer = Detail::verificationScopeObserver)
            observer(false);
    });
    try
    {
        // A scratch texture of the back buffer's size and format, as a Direct2D target.
        const auto makeScratch = [&](wil::com_ptr_nothrow<ID3D11Texture2D>& backBuffer,
                                     wil::com_ptr_nothrow<ID3D11Texture2D>& scratch,
                                     wil::com_ptr_nothrow<ID2D1Bitmap1>& bitmap) -> bool
        {
            if (FAILED(_swapChain->GetBuffer(0, IID_PPV_ARGS(backBuffer.put()))) || ! backBuffer)
                return false;
            D3D11_TEXTURE2D_DESC desc{};
            backBuffer->GetDesc(&desc);
            desc.BindFlags      = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            desc.MiscFlags      = 0u;
            desc.Usage          = D3D11_USAGE_DEFAULT;
            desc.CPUAccessFlags = 0u;
            if (FAILED(_d3dDevice->CreateTexture2D(&desc, nullptr, scratch.put())) || ! scratch)
                return false;
            wil::com_ptr_nothrow<IDXGISurface> scratchSurface;
            if (FAILED(scratch->QueryInterface(IID_PPV_ARGS(scratchSurface.put()))))
                return false;
            const auto dpi = static_cast<float>(_dpi);
            const auto properties =
                D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, _targetBitmap->GetPixelFormat(), dpi, dpi);
            return SUCCEEDED(CountedCreateBitmapFromDxgiSurface(_d2dContext, scratchSurface.get(), &properties, bitmap.put())) && bitmap;
        };
        // What the reference paint draws from the animation clock (PaintExtentAccess::NoteTimeDependentPaint), per attempt.
        const auto endRecording = wil::scope_exit([]() noexcept { t_timeDependentPaint.host = nullptr; });
        // A frame that differs is painted again (`paintRegion`, its rectangles as it painted them) and checked once more: a
        // difference gone then is reported as such (RetainedCaches.Tests.Hooks.h), apart from a mismatch. The repaint goes into a
        // scratch copy of the back buffer, never into the back buffer: the verifier never changes what a frame presents.
        std::string firstDifference;
        WindowHostBitmapCapture presentedFrame; // the back buffer as the frame drew it, which it presents
        for (int attempt = 0; attempt < 2; ++attempt)
        {
            WindowHostBitmapCapture frame, reference;
            if (attempt == 0)
            {
                if (! CaptureCurrentBackBuffer(frame))
                    return;
            }
            else
            {
                const PaintExtentAccess::VerificationScope repainting(*this);
                // The frame as it painted (regions and culling on), asking nothing of the run (Detail::VerifierPaintDropsRequests).
                Detail::g_paintVerificationActive = false;
                Detail::g_verifierRepaintActive   = true;
                const auto restoreVerifying       = wil::scope_exit([]() noexcept
                {
                    Detail::g_verifierRepaintActive   = false;
                    Detail::g_paintVerificationActive = true;
                });
                wil::com_ptr_nothrow<ID3D11Texture2D> backBuffer, scratch;
                wil::com_ptr_nothrow<ID2D1Bitmap1> bitmap;
                if (! makeScratch(backBuffer, scratch, bitmap))
                    return;
                _d3dContext->CopyResource(scratch.get(), backBuffer.get());
                _d2dContext->SetTarget(bitmap.get());
                const auto restoreTarget = wil::scope_exit([&]() noexcept { _d2dContext->SetTarget(_targetBitmap.get()); });
                _d2dContext->BeginDraw();
                _d2dContext->SetTransform(D2D1::Matrix3x2F::Identity());
                const bool painted = paintRegion(context);
                if (FAILED(Detail::EndDrawNative(_d2dContext.get())) || ! painted)
                    return;
                if (! ReadTexture(*_d3dDevice, *_d3dContext, *scratch, frame))
                    return;
            }
            t_timeDependentPaint.host = this;
            t_timeDependentPaint.rects.clear();
            {
                const PaintExtentAccess::VerificationScope verifying(*this);
                wil::com_ptr_nothrow<ID3D11Texture2D> backBuffer, scratch;
                wil::com_ptr_nothrow<ID2D1Bitmap1> bitmap;
                if (! makeScratch(backBuffer, scratch, bitmap))
                    return;
                _d2dContext->SetTarget(bitmap.get());
                const auto restoreTarget = wil::scope_exit([&]() noexcept { _d2dContext->SetTarget(_targetBitmap.get()); });
                _d2dContext->BeginDraw();
                _d2dContext->SetTransform(D2D1::Matrix3x2F::Identity());
                const bool painted = paintWhole(context);
                if (FAILED(Detail::EndDrawNative(_d2dContext.get())) || ! painted)
                    return;
                if (! ReadTexture(*_d3dDevice, *_d3dContext, *scratch, reference))
                    return;
            }
            t_timeDependentPaint.host = nullptr;
            if (attempt == 0)
            {
                Detail::NotePaintRegionVerificationForTest(nullptr);
                g_windowFramesVerified.fetch_add(1u, std::memory_order_relaxed);
                presentedFrame = frame;
            }
            if (frame.bgraPixels.size() != reference.bgraPixels.size() || frame.bgraPixels.size() != before.bgraPixels.size())
                return;
            const UINT width = frame.widthPx;
            // Which pixels this frame's rectangles cover (1) and, below, the previous present's (2): the loops read plain memory, since
            // the Debug and ASan Debug test programs check every region frame and a per-pixel walk of the rectangles costs more than
            // the comparison itself.
            const size_t pixelCount = static_cast<size_t>(width) * frame.heightPx;
            std::vector<uint8_t> cover(pixelCount, uint8_t{0u});
            const auto mark = [&](const RECT& rect, uint8_t bit) noexcept
            {
                const LONG l = (std::clamp)(rect.left, 0L, static_cast<LONG>(width)), r = (std::clamp)(rect.right, 0L, static_cast<LONG>(width));
                const LONG t = (std::clamp)(rect.top, 0L, static_cast<LONG>(frame.heightPx)),
                           b = (std::clamp)(rect.bottom, 0L, static_cast<LONG>(frame.heightPx));
                for (LONG y = t; y < b; ++y)
                {
                    uint8_t* const row = cover.data() + static_cast<size_t>(y) * width;
                    for (LONG x = l; x < r; ++x)
                        row[x] |= bit;
                }
            };
            for (const RECT& rect : rects)
                mark(rect, 1u);
            // Content the reference paint drew from the animation clock while it animates (4): not stale between its own frames.
            for (const RECT& rect : t_timeDependentPaint.rects)
                mark(rect, 4u);
            uint64_t inside = 0u, outside = 0u;
            UINT left = frame.widthPx, top = frame.heightPx, right = 0u, bottom = 0u;
            size_t first = SIZE_MAX;
            {
                const uint8_t* const drawnPixels = frame.bgraPixels.data();
                const uint8_t* const wholePixels = reference.bgraPixels.data();
                const uint8_t* const foundPixels = before.bgraPixels.data();
                const uint8_t* const regionBits  = cover.data();
                for (size_t pixel = 0u; pixel < pixelCount; ++pixel)
                {
                    // Inside the rectangles the frame is the whole frame; outside them the buffer is as the frame found it.
                    const bool inRegion = (regionBits[pixel] & 1u) != 0u;
                    const size_t offset = pixel * 4u;
                    if (std::memcmp(drawnPixels + offset, (inRegion ? wholePixels : foundPixels) + offset, 4u) == 0)
                        continue;
                    ++(inRegion ? inside : outside);
                    if (first == SIZE_MAX)
                        first = offset;
                    const UINT x = static_cast<UINT>(pixel % width), y = static_cast<UINT>(pixel / width);
                    left   = (std::min)(left, x);
                    top    = (std::min)(top, y);
                    right  = (std::max)(right, x + 1u);
                    bottom = (std::max)(bottom, y + 1u);
                }
            }
            // The duty to invalidate (Rendering_Win32Host.md, "Partial present"): the image this frame presents is its rectangles as
            // drawn; outside them, where the previous present updated, the previous presented image (Present1 copies it from there);
            // and elsewhere the back buffer as the frame found it. Outside the rectangles that image must already equal the whole
            // frame: a pixel that does not is a visible change no invalidation reported, stale on the screen until a rectangle or a
            // whole frame covers it. Checked where the verifier knows the previous presented image (PresentedRecord), except inside
            // the extent of content that animates from the clock: the reference paints it at this frame's time while the screen shows
            // its last tick, so a difference there is skipped and counted (a missed invalidation there is not seen).
            uint64_t stale = 0u, skippedTime = 0u;
            UINT staleLeft = frame.widthPx, staleTop = frame.heightPx, staleRight = 0u, staleBottom = 0u;
            size_t staleFirst                            = SIZE_MAX;
            const PresentedRecord* const presentedRecord = FindPresentedRecord(this);
            const bool presentedKnown = presentedRecord && presentedRecord->hwnd == _hwnd && presentedRecord->chain == _swapChain.get() &&
                                        presentedRecord->presents == _presentsSucceeded &&
                                        presentedRecord->image.bgraPixels.size() == reference.bgraPixels.size() && presentedRecord->image.widthPx == width;
            WindowHostBitmapCapture predicted;
            const bool checkStale = Detail::GetMissedInvalidationCheckForTest();
            if (presentedKnown)
            {
                if (presentedRecord->whole)
                {
                    uint8_t* const bits = cover.data();
                    for (size_t pixel = 0u; pixel < pixelCount; ++pixel)
                        bits[pixel] |= 2u;
                }
                for (size_t index = 0u; index < presentedRecord->rectCount; ++index)
                    mark(presentedRecord->rects[index], 2u);
                predicted                     = presentedFrame; // the back buffer as the frame drew it (a repaint never touches it)
                uint8_t* const out            = predicted.bgraPixels.data();
                const uint8_t* const previous = presentedRecord->image.bgraPixels.data();
                const uint8_t* const found    = before.bgraPixels.data();
                const uint8_t* const whole    = reference.bgraPixels.data();
                const uint8_t* const covered  = cover.data();
                for (size_t pixel = 0u; pixel < pixelCount; ++pixel)
                {
                    if ((covered[pixel] & 1u) != 0u)
                        continue;
                    const size_t offset        = pixel * 4u;
                    const uint8_t* const shown = (covered[pixel] & 2u) != 0u ? previous + offset : found + offset;
                    std::memcpy(out + offset, shown, 4u);
                    if (! checkStale || std::memcmp(shown, whole + offset, 4u) == 0)
                        continue;
                    if ((covered[pixel] & 4u) != 0u)
                    {
                        ++skippedTime;
                        continue;
                    }
                    const UINT x = static_cast<UINT>(pixel % width), y = static_cast<UINT>(pixel / width);
                    if (stale++ == 0u)
                        staleFirst = offset;
                    staleLeft   = (std::min)(staleLeft, x);
                    staleTop    = (std::min)(staleTop, y);
                    staleRight  = (std::max)(staleRight, x + 1u);
                    staleBottom = (std::max)(staleBottom, y + 1u);
                }
            }
            if (attempt == 0)
            {
                if (presentedKnown && checkStale)
                    g_windowFramesOutsideChecked.fetch_add(1u, std::memory_order_relaxed);
                if (skippedTime != 0u)
                {
                    g_windowFramesTimeDependent.fetch_add(1u, std::memory_order_relaxed);
                    g_windowPixelsTimeDependent.fetch_add(skippedTime, std::memory_order_relaxed);
                }
            }
            const auto bgra = [](const std::vector<uint8_t>& pixels, size_t offset)
            { return std::format("{:02X}{:02X}{:02X}{:02X}", pixels[offset], pixels[offset + 1u], pixels[offset + 2u], pixels[offset + 3u]); };
            std::string list;
            for (const RECT& rect : rects)
                list += std::format(" [{},{},{},{})", rect.left, rect.top, rect.right, rect.bottom);
            if (inside != 0u || outside != 0u || stale != 0u)
            {
                if (attempt == 0)
                {
                    firstDifference = std::format("W4.9 window frame verifier: {} pixels inside the region differed from the whole frame, {} outside it "
                                                  "changed and {} outside it were stale, in a {}x{} window frame at {} DPI (rectangles{}), and none after "
                                                  "the frame was painted again into a scratch target",
                                                  inside,
                                                  outside,
                                                  stale,
                                                  frame.widthPx,
                                                  frame.heightPx,
                                                  _dpi,
                                                  list);
                    continue;
                }
                g_windowFrameMismatches.fetch_add(1u, std::memory_order_relaxed);
            }
            else if (attempt == 1)
                Detail::NotePaintRegionTransientForTest(Detail::DescribeDifferenceGoneAfterRepaint(firstDifference).c_str());
            if (stale != 0u)
            {
                std::string under;
                if (_root)
                    Detail::DescribeControlAt(*_root,
                                              D2D1::Point2F((static_cast<float>((staleFirst / 4u) % width) + 0.5f) * 96.0f / static_cast<float>(_dpi),
                                                            (static_cast<float>((staleFirst / 4u) / width) + 0.5f) * 96.0f / static_cast<float>(_dpi)),
                                              under);
                const std::string description = std::format(
                    "W4.9 window frame verifier: {} pixels outside the region are stale: the window presents them as an earlier frame painted them and "
                    "the whole frame paints them differently (a visible change without an invalidation), inside [{},{},{},{}) of a {}x{} window frame at {} "
                    "DPI (rectangles{}); first ({},{}) presented {} whole {}, under {}",
                    stale,
                    staleLeft,
                    staleTop,
                    staleRight,
                    staleBottom,
                    frame.widthPx,
                    frame.heightPx,
                    _dpi,
                    list,
                    (staleFirst / 4u) % width,
                    (staleFirst / 4u) / width,
                    bgra(predicted.bgraPixels, staleFirst),
                    bgra(reference.bgraPixels, staleFirst),
                    under.empty() ? std::string("no control") : under);
                Detail::NotePaintRegionVerificationForTest(description.c_str());
            }
            t_windowFrameReference.hwnd      = _hwnd;
            t_windowFrameReference.reference = std::move(reference);
            drawn                            = std::move(predicted); // what this frame will present, when the verifier knows it
            if (inside == 0u && outside == 0u)
                return;
            const std::string description = std::format(
                "W4.9 window frame verifier: {} pixels inside the region differ from the whole frame and {} outside it changed, inside [{},{},{},{}) of a "
                "{}x{} window frame at {} DPI (rectangles{}); first ({},{}) frame {} whole {} before {}",
                inside,
                outside,
                left,
                top,
                right,
                bottom,
                frame.widthPx,
                frame.heightPx,
                _dpi,
                list,
                (first / 4u) % width,
                (first / 4u) / width,
                bgra(frame.bgraPixels, first),
                bgra(t_windowFrameReference.reference.bgraPixels, first),
                bgra(before.bgraPixels, first));
            Detail::NotePaintRegionVerificationForTest(description.c_str());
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
}

void ControlHost::NotePresentedForVerifier(bool presentedOk, bool whole, std::span<const RECT> rects, WindowHostBitmapCapture& drawn) noexcept
{
    try
    {
        PresentedRecord* record = FindPresentedRecord(this);
        // A present that did not return S_OK may have queued nothing, and a frame the verifier did not read is unknown: so is the
        // image the window presents, until the next whole frame.
        if (! presentedOk || drawn.bgraPixels.empty() || ! _swapChain)
        {
            ErasePresentedRecord(this);
            return;
        }
        // A region frame's `drawn` is the image VerifyRegionFrame predicted it presents, which needs the previous record: it is
        // empty where there was none.
        static_assert(kPaintRegionRects <= 8u, "PresentedRecord keeps a region's rectangles");
        if (! whole && (! record || record->hwnd != _hwnd || record->chain != _swapChain.get() || record->presents + 1u != _presentsSucceeded))
        {
            ErasePresentedRecord(this);
            return;
        }
        if (! record)
            record = &t_presentedRecords.emplace_back();
        record->host      = this;
        record->hwnd      = _hwnd;
        record->chain     = _swapChain.get();
        record->presents  = _presentsSucceeded;
        record->image     = std::move(drawn);
        record->whole     = whole;
        record->rectCount = whole ? 0u : (std::min)(rects.size(), record->rects.size());
        std::copy_n(rects.begin(), record->rectCount, record->rects.begin());
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
}

void ControlHost::Render(const RECT* dirtyRectPx, WindowHostBitmapCapture* capture, bool allowHidden) noexcept
try
{
    const Failure::Scope failureScope;
    // W9.2: a render asked for from inside this host's frame (a WM_PAINT a control's Paint delivers, a capture) begins no second
    // frame on that frame's target: its region is painted by a frame of its own once this one has ended.
    if (_frameInFlight)
    {
        _frameEndWork |= FrameEndWork::kRepaint;
        // A frame drawing an initial root-child batch (set only while a frame is in flight) is abandoned as well: it submits no
        // further batch, publishes no capture and presents nothing, and the next whole frame starts a new batch sequence.
        if (InitialRootChildBatchFrame* const frame = _initialRootChildBatchFrame)
        {
            if (SUCCEEDED(frame->firstFlushFailure))
                frame->firstFlushFailure = E_ABORT;
            frame->flushesRemaining = 0u;
        }
        return;
    }
    _frameReadyForShow.valid = false; // W2.4: whatever this renders replaces the frame presented for the show
    if (! _nativePresentationVisible)
        return;
    const NativeHostCall hostCall(*this);
    // W5.9: what the frame changed in the compositor layers is committed once, after its present (one null test without layers).
    const auto endLayerFrame        = wil::scope_exit([&]() noexcept
    {
        if (hostCall.IsAlive())
            CompositionLayersAccess::EndFrame(*this);
    });
    const uint64_t attachment       = _nativeAttachmentRevision;
    const auto presentationRevision = _nativePresentationRevision;
    const auto frameStillCurrent    = [&]() noexcept
    {
        return hostCall.IsAlive() && _nativeAttachmentRevision == attachment && _nativePresentationVisible &&
               _nativePresentationRevision == presentationRevision && (_frameEndWork & FrameEndWork::kTeardown) == 0u;
    };
    // W4.9: a region frame paints and presents the paint region (W4.10). WM_PAINT has folded the update region into it; a test's
    // rectangle joins it here. nullptr is a whole frame.
    const bool regionFrame = dirtyRectPx != nullptr;
    if (regionFrame && dirtyRectPx != &kPaintRegionFrame)
        PaintExtentAccess::AddPx(*this, *dirtyRectPx);
    // Trim over-bound caches before any brush or format is borrowed for this paint. A likely region frame ordinarily keeps
    // the cache frame; trimming brushes can expand the damage to a whole frame.
    TrimCaches(! (regionFrame && ! _paintRegion.full && ! _forceFullPresentAfterBufferReset));
    FrameClock frameClock;
    FrameStage frameStage     = FrameStage::Idle;
    const auto frameStartedAt = frameClock.Now();
    uint64_t updateUs         = 0u;
    uint64_t renderUs         = 0u;
    uint64_t presentUs        = 0u;
    WindowHostDirtyRectMetrics dirtyRectMetrics{};
    const auto emitFrameMetrics = wil::scope_exit([&]
    { EmitWindowHostFrameMetrics(frameClock.ElapsedUs(frameStartedAt, frameClock.Now()), updateUs, renderUs, presentUs, dirtyRectMetrics); });

    Debug::Perf::Scope paintPerf(L"DxUi::Paint");
    paintPerf.SetValue0(_widthPx);
    paintPerf.SetValue1(_heightPx);

    // W9.2 (Rendering_Win32Host.md, "Video memory"): once its resources are ensured the frame is in flight until it returns. As
    // with a whole-frame requirement raised while it runs (below), what a message delivered meanwhile asks for (a release, a
    // discard, a resize, another render) is recorded and carried out after it, and the frame ends without presenting when its
    // chain or target is due to go (treeStillCurrent).
    const auto endFrameInFlight = wil::scope_exit([&]() noexcept
    {
        if (hostCall.IsAlive() && _frameInFlight)
            EndFrameInFlight();
    });
    {
        FrameStageScope updateScope(frameStage, FrameStage::Update);
        const auto updateStartedAt  = frameClock.Now();
        const auto recordUpdateTime = wil::scope_exit([&]() noexcept { updateUs = frameClock.ElapsedUs(updateStartedAt, frameClock.Now()); });
        // A window that can present but whose resources fail to recreate retries by itself: nothing else may repaint it.
        const bool presentable = _hwnd && _widthPx != 0u && _heightPx != 0u && IsSwapChainActiveHostWindow(_hwnd, _widthPx, _heightPx);
        if (! EnsureSizeDependentResources(allowHidden))
        {
            if (presentable)
                ScheduleRecoveryRetry();
            paintPerf.SetHr(E_FAIL);
            EmitPendingNativeTextInputPaintMetric(E_FAIL);
            return;
        }
        _frameInFlight = true;
        if (_root)
        {
            // A root installed by a paint callback receives its bounds in this update stage.
            _root->SetBounds(GetClientBoundsDip());
        }
        if (! frameStillCurrent() || ! PreparePendingPageLayout() || ! frameStillCurrent())
        {
            if (! hostCall.IsAlive())
                return;
            if (_contentPreparationContinues)
                InvalidateFor(static_cast<uint8_t>(Detail::Trace::FrameReason::Continuation));
            paintPerf.SetHr(E_ABORT);
            EmitPendingNativeTextInputPaintMetric(E_ABORT);
            return;
        }
        // Unseen motion shown again (a scroll, a reselected page, the host shown) is ticked to this frame's time before it
        // paints, so the first frame that shows it is never one frame late (W3.4).
        const auto catchUp = MotionScheduleAccess::CatchUp(*this);
        if (catchUp == MotionScheduleAccess::CatchUpResult::HostGone || ! hostCall.IsAlive())
            return;
        if (catchUp == MotionScheduleAccess::CatchUpResult::LayoutPending || ! frameStillCurrent())
        {
            if (_contentPreparationContinues)
                InvalidateFor(static_cast<uint8_t>(Detail::Trace::FrameReason::Continuation));
            paintPerf.SetHr(E_ABORT);
            EmitPendingNativeTextInputPaintMetric(E_ABORT);
            return;
        }
    }

#if DXUI_ENABLE_DIAGNOSTICS
    ++_debugRenderCount;
#endif

    // A changed text antialias mode or parameter set applies to the whole frame, never to a dirty rectangle alone.
    if (ApplyTextRendering())
        RequireWholeFrame(WholeFrame::kTextRendering);
    // A caller that reads the whole target (a capture) gets a whole frame (W4.9). It presents nothing, and its region waits for the
    // next presented frame: a completed whole draw leaves the buffer at the current state outside that region, so the next
    // frame may still be partial.
    const bool captureOnly = _renderPresentMode == RenderPresentMode::CaptureOnly;

    // W4.9 (Rendering_Win32Host.md, "Partial present"): with two flip-sequential buffers the buffer drawn into holds the frame
    // before last, complete except in the rectangles the last frame presented; Present1 copies those (outside this frame's)
    // from the last frame. So a region frame clears and repaints every pixel of each rectangle under an aliased clip, touches
    // nothing else, and presents exactly those rectangles. Any state in which the buffer is not that frame (a new or resized
    // chain, a draw that presented nothing, a present that did not return S_OK) makes the frame whole.
    // The frame takes the whole-frame requirement it starts with: one raised while it runs (a nested message pump delivering a
    // DPI change or a show) is the next frame's. The taken one returns unless this frame presents whole with S_OK.
    const bool forceFullPresentAfterBufferReset = std::exchange(_forceFullPresentAfterBufferReset, false);
    const uint8_t wholeFrameReason              = std::exchange(_wholeFrameReason, uint8_t{0u});
    bool wholeFramePresented                    = false;
    const auto keepWholeFrameRequirement        = wil::scope_exit([&]() noexcept
    {
        if (! forceFullPresentAfterBufferReset || wholeFramePresented)
            return;
        _forceFullPresentAfterBufferReset = true;
        if (wholeFrameReason != 0u)
            _wholeFrameReason = wholeFrameReason; // it was recorded before any raised during this frame
    });
    // The region this frame repaints, taken now (after layout, whose moves joined it); invalidations from here on belong to the
    // next frame. A frame that presents nothing leaves the next one whole.
#if defined(_DEBUG)
    PaintExtentAccess::RefreshPaintMarks(*this); // a mark that moved or went makes the region the whole view
#endif
    // A rectangle that meets a clip-dependent drawing (a shadow drawn for each paint) grows to it first.
    PaintExtentAccess::GrowRegionForClipDependentDraws(*this);
    const PaintRegion region = _paintRegion;
    _paintRegion             = PaintRegion{.rects = {}, .count = 0u, .full = false};
    bool isPartialDirty =
        regionFrame && ! captureOnly && Detail::PaintRegionsEnabled() && ! forceFullPresentAfterBufferReset && ! region.full && region.count != 0u;
    if (captureOnly)
        ++Detail::Work().frame.wholeFramesTargetRead;
    else if (regionFrame && ! isPartialDirty)
    {
        if (forceFullPresentAfterBufferReset)
            CountWholeFrame(wholeFrameReason);
        else
            ++Detail::Work().frame.wholeFramesRegion;
    }
    else if (! regionFrame && forceFullPresentAfterBufferReset)
        CountWholeFrame(wholeFrameReason);
    // Whether anything reached the back buffer, and whether it was presented with S_OK: a draw that was not leaves the next
    // frame whole, except a capture's completed whole draw, which gives its region back for the next presented frame.
    bool drewIntoBackBuffer = false;
    bool drawCompleted      = false;
    bool presentedOk        = false;
    const auto unpresented  = wil::scope_exit([&]() noexcept
    {
        if (! drewIntoBackBuffer || presentedOk)
            return;
        if (captureOnly && drawCompleted)
        {
            if (region.full)
                PaintExtentAccess::MarkFull(*this);
            for (size_t index = 0u; index < region.count && ! region.full; ++index)
                PaintExtentAccess::AddPx(*this, region.rects[index]);
            return;
        }
        RequireWholeFrame(WholeFrame::kUnpresented);
        PaintExtentAccess::MarkFull(*this);
    });
    paintPerf.SetDetail(isPartialDirty ? L"partial" : L"full");

    // The rectangles a region frame presents: the region's, clamped to the back buffer, empty ones skipped (W4.9).
    std::array<RECT, kPaintRegionRects> presentRects{};
    UINT presentRectCount = 0u;
    if (isPartialDirty)
    {
        const auto bufferWidth  = static_cast<LONG>(_swapChainWidthPx);
        const auto bufferHeight = static_cast<LONG>(_swapChainHeightPx);
        for (size_t index = 0u; index < region.count; ++index)
        {
            const RECT& rect = region.rects[index];
            const RECT clamped{(std::clamp)(rect.left, 0L, bufferWidth),
                               (std::clamp)(rect.top, 0L, bufferHeight),
                               (std::clamp)(rect.right, 0L, bufferWidth),
                               (std::clamp)(rect.bottom, 0L, bufferHeight)};
            if (clamped.right > clamped.left && clamped.bottom > clamped.top)
                presentRects[presentRectCount++] = clamped;
        }
        // Nothing left inside the buffer: a whole frame, never a whole Present of a buffer that holds an older frame.
        if (presentRectCount == 0u)
        {
            isPartialDirty = false;
            ++Detail::Work().frame.wholeFramesRegion;
        }
    }
    bool paintedWhole = ! isPartialDirty;

    HRESULT hrDraw       = S_OK;
    HRESULT hrCapture    = S_OK;
    HRESULT hrBatchFlush = S_OK;
#if DXUI_ENABLE_DIAGNOSTICS
    // The back buffer as this frame drew it, while the verifier is on: its record of what the window presents (PresentedRecord).
    WindowHostBitmapCapture verifyDrawn;
#endif
    // W9.5: the region frame painted every rectangle and its drawing ended well; its absences are counted once it is presented.
    bool textLayoutRegionCompleted = false;
    {
        FrameStageScope renderScope(frameStage, FrameStage::Render);
        const auto renderStartedAt = frameClock.Now();
        // The prepare-end event pairs with this begin even if a session starts or stops in between.
        const bool tracedPrepare = Detail::Trace::Listening();
        if (tracedPrepare) [[unlikely]]
            Detail::Trace::PrepareBegin(_trace);
        // One generation of the retained text layouts; the strings this paint does not draw release theirs when it ends. A region
        // frame starts none (W4.10) and releases only the strings inside its rectangles that it did not draw (W9.5).
        TextLayoutPaintScope textLayoutPaint(*this, isPartialDirty, std::span<const RECT>(presentRects.data(), presentRectCount));
        // The paint clip children are culled against (W4.10): each region rectangle in turn, or the whole window.
        const PaintTreeAccess::Scope paintTree(*this);
        const PaintExtentAccess::ClipScope paintClip(*this);
#if DXUI_ENABLE_DIAGNOSTICS
        // The frame verifier (W4.9, RetainedCaches.Tests.Hooks.h): the back buffer before this frame draws, to show that a region
        // frame touches nothing outside its rectangles.
        const bool verifyRegion = isPartialDirty && Detail::GetPaintRegionVerificationForTest();
        WindowHostBitmapCapture verifyBefore;
        if (verifyRegion) [[unlikely]]
        {
            if (const auto observer = Detail::verificationScopeObserver)
                observer(true);
            static_cast<void>(CaptureCurrentBackBuffer(verifyBefore));
            if (const auto observer = Detail::verificationScopeObserver)
                observer(false);
        }
        // Between paced samples a native host's clock runs on at real time, and controls paint their motion at it: the frame and
        // the verifier's reference paint, which comes after the read-backs, would sample different times. While a frame is
        // verified the clock holds at the time the frame starts painting (test programs only).
        // The hold starts at the frame's first reading, not here: reading a paced clock ratchets its floor, so an early read would
        // move the clock where the unverified frame does not (after a stall, past the dispatcher's hitch clamp).
        const VerifiedFrameClockHoldScope clockHold(this, verifyRegion && ! _animationClockForTest.has_value());
#endif
        ++Detail::Work().frame.renders;
        CompositionLayersAccess::BeginFrame(*this, captureOnly, ! isPartialDirty, region); // W5.9: the host's own frame (one null test without layers)
        _d2dContext->BeginDraw();
        drewIntoBackBuffer = true;
        auto endDrawGuard  = wil::scope_exit([&]() noexcept { (void)Detail::EndDrawNative(_d2dContext.get()); });
        _d2dContext->SetTransform(D2D1::Matrix3x2F::Identity());

        Control* const paintRoot           = _root.get();
        const auto rootLifetime            = paintRoot ? paintRoot->GetLifetimeToken() : std::weak_ptr<int>{};
        const uint64_t interactionRevision = _interactionRevision;
        const auto treeStillCurrent        = [&]() noexcept
        { return frameStillCurrent() && (! paintRoot || ! rootLifetime.expired()) && _root.get() == paintRoot && _interactionRevision == interactionRevision; };
        InitialRootChildBatchFrame initialBatchFrame{};
        const bool batchInitialFrame =
            _initialRootChildBatchPending && ! isPartialDirty && _batchInitialRootChildren && ! _embedded && _swapChain && dynamic_cast<Panel*>(paintRoot);
        if (batchInitialFrame)
        {
            initialBatchFrame.root                = static_cast<Panel*>(paintRoot);
            initialBatchFrame.interactionRevision = interactionRevision;
            initialBatchFrame.flushesRemaining    = 8u;
            _initialRootChildBatchFrame           = &initialBatchFrame;
        }
        auto batchFrameGuard = wil::scope_exit([&]
        {
            if (_initialRootChildBatchFrame == &initialBatchFrame)
                _initialRootChildBatchFrame = nullptr;
        });
        // Direct2D's whole-target and clipped clears can round a fractional channel differently. Use the same
        // representable BGRA8 color for both. Composition clears to transparent black.
        const D2D1_COLOR_F clearColor =
            _presentationMode == PresentationMode::CompositionSwapChain ? D2D1_COLOR_F{} : ColorFromArgb(PackColor(_palette.windowBackground));
        // Clears `clipDip` (the whole target when not clipped) and paints the tree, the smoke overlay, the overlays and the tooltip
        // into it; false when the tree changed under the paint.
        const auto paintArea = [&](const D2D1_RECT_F& clipDip, bool clipped)
        {
            if (! treeStillCurrent())
                return false;
            if (clipped)
                _d2dContext->PushAxisAlignedClip(clipDip, D2D1_ANTIALIAS_MODE_ALIASED);
            const auto popClip = wil::scope_exit([&]() noexcept
            {
                if (clipped)
                    _d2dContext->PopAxisAlignedClip();
            });
            PaintExtentAccess::SetClip(*this, clipDip);
            _d2dContext->Clear(clearColor);
            if (_root)
            {
                const PaintExtentAccess::PaintingScope painting(*this, *_root);
                if (! painting.SkipsPaint()) // W5.3: a root at opacity 0 paints nothing, as any control
                {
                    Detail::NotePaintDispatch();
                    _root->Paint(*this);
                }
            }
            if (_initialRootChildBatchFrame == &initialBatchFrame)
            {
                hrBatchFlush                = initialBatchFrame.firstFlushFailure;
                _initialRootChildBatchFrame = nullptr;
            }
            if (! treeStillCurrent())
                return false;
            if (_smokeOverlayVisible)
            {
                if (auto* brush = GetSolidBrush(_palette.smokeOverlay))
                {
                    _d2dContext->FillRectangle(GetClientBoundsDip(), brush);
                }
            }
            if (_root)
            {
                const PaintExtentAccess::OverlayScope overlay(*this, *_root);
                _root->PaintOverlay(*this);
            }
            if (! treeStillCurrent())
                return false;
            // W5.4: while its picture shows: its state, or a fade out drawing the picture its hide kept.
            if (_tooltipLayer.HasPicture())
            {
                _tooltipLayer.Paint(*this);
            }
#if defined(_DEBUG)
            PaintExtentAccess::DrawPaintMarks(*this);
#endif
            return treeStillCurrent();
        };
        const auto abortFrame = [&]() noexcept
        {
            if (tracedPrepare) [[unlikely]]
                Detail::Trace::PrepareEnd(_trace, E_ABORT, 0u);
            EmitPendingNativeTextInputPaintMetric(E_ABORT);
        };
        uint64_t pixelsPainted    = 0u;
        _paintInkEscapedNew       = false;
        const float dipPerPx      = 96.0f / static_cast<float>(_dpi);
        const auto rectangleInDip = [dipPerPx](const RECT& rect) noexcept
        {
            return D2D1::RectF(static_cast<float>(rect.left) * dipPerPx,
                               static_cast<float>(rect.top) * dipPerPx,
                               static_cast<float>(rect.right) * dipPerPx,
                               static_cast<float>(rect.bottom) * dipPerPx);
        };
        if (isPartialDirty)
        {
            // W4.9: each rectangle cleared and painted under its own aliased clip, the tree culled against it (W4.10).
            _paintClipDependentCut      = false;
            const auto unboundPaintArea = wil::scope_exit([&]() noexcept { _paintAreaBounded = false; });
            for (UINT index = 0u; index < presentRectCount; ++index)
            {
                PaintExtentAccess::SetPaintArea(*this, &presentRects[index]);
                if (! paintArea(rectangleInDip(presentRects[index]), true))
                {
                    abortFrame();
                    return;
                }
                const RECT& rect = presentRects[index];
                pixelsPainted += static_cast<uint64_t>(rect.right - rect.left) * static_cast<uint64_t>(rect.bottom - rect.top);
                if (_paintInkEscapedNew || _paintClipDependentCut)
                    break;
#if defined(_DEBUG)
                if (PaintExtentAccess::PaintMarksChanged(*this))
                    break;
#endif
            }
            // Text that newly escaped its control's extent may reach outside the region: the frame repaints and presents whole.
            if (_paintInkEscapedNew)
            {
                paintedWhole = true;
                ++Detail::Work().frame.wholeFramesInkEscape;
            }
            // A rectangle cut a clip-dependent drawing the region had not grown to (it drew there for the first time): whole.
            else if (_paintClipDependentCut)
            {
                paintedWhole = true;
                ++Detail::Work().frame.wholeFramesClipDependent;
            }
#if defined(_DEBUG)
            // The paint added, removed or moved a mark, which lies anywhere: whole, counted under no reason of a Release build.
            else if (PaintExtentAccess::PaintMarksChanged(*this))
                paintedWhole = true;
#endif
        }
        if (paintedWhole)
        {
            textLayoutPaint.PaintWhole();
            PaintExtentAccess::SetPaintArea(*this, nullptr);
            if (! paintArea(GetClientBoundsDip(), false))
            {
                abortFrame();
                return;
            }
            pixelsPainted += static_cast<uint64_t>(_widthPx) * _heightPx;
#if defined(_DEBUG)
            // A capture shows nothing: the window still owes the change a whole frame.
            if (! captureOnly)
                PaintExtentAccess::PaintMarksShown(*this);
#endif
        }
        Detail::Work().frame.pixelsPainted += pixelsPainted;
        SurfaceBackdropAccess::EndFrame(*this); // W5.12: released once no blurred pane is left on the surface
        EndTransitionBrushFrame(paintedWhole);

        endDrawGuard.release();
        const HRESULT actualEndDrawResult = Detail::EndDrawNative(_d2dContext.get());
        hrDraw                            = actualEndDrawResult;
#if DXUI_ENABLE_DIAGNOSTICS
        if (const HRESULT injectedEndDrawResult = std::exchange(_debugNextInitialRootChildBatchEndDrawResult, S_OK);
            SUCCEEDED(actualEndDrawResult) && FAILED(injectedEndDrawResult))
            hrDraw = injectedEndDrawResult;
#endif
        drawCompleted = hrDraw == S_OK && hrBatchFlush == S_OK;
        if (tracedPrepare) [[unlikely]]
            Detail::Trace::PrepareEnd(_trace, hrDraw, pixelsPainted);
#if DXUI_ENABLE_DIAGNOSTICS
        if (verifyRegion && ! paintedWhole && SUCCEEDED(hrDraw) && SUCCEEDED(hrBatchFlush)) [[unlikely]]
        {
            // The whole reference, and the frame's own rectangles painted again (the verifier's second check of a difference).
            const auto paintWhole  = [&]() { return paintArea(GetClientBoundsDip(), false); };
            const auto paintRegion = [&]()
            {
                const auto unbound = wil::scope_exit([&]() noexcept { PaintExtentAccess::SetPaintArea(*this, nullptr); });
                for (UINT index = 0u; index < presentRectCount; ++index)
                {
                    PaintExtentAccess::SetPaintArea(*this, &presentRects[index]);
                    if (! paintArea(rectangleInDip(presentRects[index]), true))
                        return false;
                }
                return true;
            };
            struct Painters final
            {
                const decltype(paintWhole)* whole;
                const decltype(paintRegion)* region;
            } painters{&paintWhole, &paintRegion};
            VerifyRegionFrame(verifyBefore, std::span<const RECT>(presentRects.data(), presentRectCount), [](void* context) {
                return (*static_cast<Painters*>(context)->whole)();
            }, [](void* context) { return (*static_cast<Painters*>(context)->region)(); }, &painters, verifyDrawn);
            if (! treeStillCurrent())
            {
                abortFrame();
                return;
            }
        }
        else if (paintedWhole && ! captureOnly && drawCompleted && Detail::GetPaintRegionVerificationForTest()) [[unlikely]]
        {
            // A whole frame is what the window will present: the verifier keeps it (neither the read nor its allocation is the frame's).
            if (const auto observer = Detail::verificationScopeObserver)
                observer(true);
            if (! CaptureCurrentBackBuffer(verifyDrawn))
                verifyDrawn = WindowHostBitmapCapture{};
            if (const auto observer = Detail::verificationScopeObserver)
                observer(false);
        }
#endif
        // W9.5: only a region frame that painted every rectangle, whose drawing ended well and that was presented (S_OK, below)
        // counts the absences of the strings it did not draw; a frame whose EndDraw or present failed, or that found no present
        // credit, is not on screen and counts nothing.
        textLayoutRegionCompleted = isPartialDirty && ! paintedWhole && drawCompleted;

        if (capture && FAILED(hrBatchFlush))
        {
            hrCapture = hrBatchFlush;
        }
        else if (capture && SUCCEEDED(hrDraw))
        {
            if (! CaptureCurrentBackBuffer(*capture))
            {
                hrCapture = E_FAIL;
            }
        }
        renderUs = frameClock.ElapsedUs(renderStartedAt, frameClock.Now());
    }

    // An occluded Present still follows a completed D2D draw. Do not repeat the
    // initial submission boundaries on hidden warm frames while full presentation remains pending.
    if (hrBatchFlush == S_OK && hrDraw == S_OK)
        _initialRootChildBatchPending = false;

    HRESULT hrPresent = S_OK;
    bool presented    = false;
    {
        FrameStageScope presentScope(frameStage, FrameStage::Present);
        const auto presentStartedAt = frameClock.Now();
        // W3.6: a present that returns S_OK spends the pacer's credit and any other result keeps it; without one the frame is
        // not presented (a capture never presents) (DxUi.FramePacer.h).
        // A render that painted a region but finds no credit presents nothing: the scope above makes the next frame whole.
        // W9.2: nor does a frame whose chain or target is due to go when it ends (a hide, a discard delivered during it).
        if (SUCCEEDED(hrDraw) && SUCCEEDED(hrBatchFlush) && frameStillCurrent() && AcquirePresentCredit(nullptr))
        {
            presented = true;
            if (_framePacer)
                _framePacer->BeforePresent();
            const bool partialPresent = ! paintedWhole;
            if (partialPresent)
            {
#if DXUI_ENABLE_DIAGNOSTICS
                ++_debugPartialPresentAttemptCount;
#endif
                // W4.9: the rectangles this frame repainted, and nothing else, are what changed. The present parameters are the one
                // place a scroll rectangle (pScrollRect, pScrollOffset; plan item W4.9's open clause) would join them.
                if (std::exchange(t_nextPresentRectOutOfBufferForTest, false)) [[unlikely]]
                    presentRects[0].right = static_cast<LONG>(_swapChainWidthPx) + 50;
                DXGI_PRESENT_PARAMETERS params{};
                params.DirtyRectsCount = presentRectCount;
                params.pDirtyRects     = presentRects.data();
                params.pScrollRect     = nullptr;
                params.pScrollOffset   = nullptr;
                auto& frameWork        = Detail::Work().frame;
                ++frameWork.presents;
                ++frameWork.presentsPartial;
                frameWork.presentDirtyRects += presentRectCount;
                for (UINT index = 0u; index < presentRectCount; ++index)
                    frameWork.presentPixels += static_cast<uint64_t>(presentRects[index].right - presentRects[index].left) *
                                               static_cast<uint64_t>(presentRects[index].bottom - presentRects[index].top);
                hrPresent = _swapChain->Present1(1u, 0u, &params);
            }
            else
            {
#if DXUI_ENABLE_DIAGNOSTICS
                ++_debugFullPresentAttemptCount;
#endif
                ++Detail::Work().frame.presents;
                Detail::Work().frame.presentPixels += static_cast<uint64_t>(_swapChainWidthPx) * _swapChainHeightPx;
                if (std::exchange(t_nextPresentRectOutOfBufferForTest, false)) [[unlikely]]
                {
                    // The test seam on a whole frame: the whole buffer as one rectangle, reaching past its right edge.
                    RECT outside{0, 0, static_cast<LONG>(_swapChainWidthPx) + 50, static_cast<LONG>(_swapChainHeightPx)};
                    DXGI_PRESENT_PARAMETERS params{};
                    params.DirtyRectsCount = 1u;
                    params.pDirtyRects     = &outside;
                    hrPresent              = _swapChain->Present1(1u, 0u, &params);
                }
                else
                    hrPresent = _swapChain->Present(1u, 0u);
            }
            if (const HRESULT injected = std::exchange(t_nextPresentResultForTest, S_OK); injected != S_OK) [[unlikely]]
                hrPresent = injected;
            if (hrPresent != S_OK && SUCCEEDED(hrPresent))
                ++Detail::Work().frame.presentStatuses;
            if (hrPresent == S_OK)
                ++_presentsSucceeded;
            if (hrPresent == S_OK && _compositionContent == CompositionContent::AwaitingPresent)
            {
                _compositionContent = CompositionContent::AwaitingCommit;
                CommitPendingCompositionContent();
            }
            else if (hrPresent == S_OK && _compositionContent == CompositionContent::AwaitingCommit && _recoveryRetryArmedDelayMs == 0u)
            {
                // A visibility change can cancel the timer without replacing the chain. Resume the pending commit
                // when the same chain presents again.
                CommitPendingCompositionContent();
            }
            else if (hrPresent != S_OK && ! IsDeviceLossHResult(hrPresent) && _compositionContent == CompositionContent::AwaitingPresent)
            {
                ScheduleRecoveryRetry();
            }
            if (_framePacer)
                _framePacer->AfterPresent(hrPresent);
            if (Detail::Trace::Listening()) [[unlikely]]
                Detail::Trace::Presented(_trace, Detail::Trace::Event::Present, partialPresent, hrPresent);
            presentedOk = hrPresent == S_OK;
            if (presentedOk && textLayoutRegionCompleted)
                TextLayoutCacheAccess::RegionPresented(*this);
#if DXUI_ENABLE_DIAGNOSTICS
            if (Detail::GetPaintRegionVerificationForTest() || FindPresentedRecord(this)) [[unlikely]]
                NotePresentedForVerifier(presentedOk, paintedWhole, std::span<const RECT>(presentRects.data(), presentRectCount), verifyDrawn);
#endif
            // W4.9: a present that did not return S_OK may have queued nothing, so the buffers no longer hold what the next
            // partial present assumes: the next frame is whole. A failed partial present (a bad rectangle) leaves a partly
            // painted buffer and the credit kept: the whole frame is asked for now. A failed whole present only forces it.
            if (hrPresent != S_OK && ! IsDeviceLossHResult(hrPresent))
            {
                RequireWholeFrame(WholeFrame::kPresentFailed);
                PaintExtentAccess::MarkFull(*this);
                if (FAILED(hrPresent) && partialPresent && _hwnd)
                    static_cast<void>(InvalidateRect(_hwnd, nullptr, FALSE));
            }
            if (partialPresent)
            {
                dirtyRectMetrics = WindowHostDirtyRectMetrics{.isPartialDirty = true, .count = presentRectCount, .areaPx = 0u};
                for (UINT index = 0u; index < presentRectCount; ++index)
                    dirtyRectMetrics.areaPx += static_cast<uint64_t>(presentRects[index].right - presentRects[index].left) *
                                               static_cast<uint64_t>(presentRects[index].bottom - presentRects[index].top);
            }
        }
#if DXUI_ENABLE_DIAGNOSTICS
        if (presented)
        {
            _debugLastPresentResult = hrPresent;
        }
#endif
        presentUs = frameClock.ElapsedUs(presentStartedAt, frameClock.Now());
    }

    const HRESULT hrLayers = CompositionLayersAccess::DeviceLoss(*this); // W5.9: a layer paint's device loss (one null test without layers)
    if (IsDeviceLossHResult(hrBatchFlush) || IsDeviceLossHResult(hrDraw) || IsDeviceLossHResult(hrPresent) || IsDeviceLossHResult(hrLayers))
    {
        const HRESULT renderHr = FAILED(hrBatchFlush) ? hrBatchFlush : (FAILED(hrDraw) ? hrDraw : (FAILED(hrPresent) ? hrPresent : hrLayers));
        paintPerf.SetHr(renderHr);
        EmitPendingNativeTextInputPaintMetric(renderHr);
        EndFrameInFlight();       // the frame is over: its own discards below run now
        if (! hostCall.IsAlive()) // W10.1: an unseen release at the frame's end can run application code
            return;
        DiscardSizeDependentResources(L"render-device-lost");
        DiscardDeviceResources();
        ResetSharedWindowHostGraphicsResources();
        RequireWholeFrame(WholeFrame::kBufferReset);
        ScheduleRecoveryRetry();
        return;
    }
    // A composition content commit that failed keeps its retry armed (and its backoff): a good present is not a recovery yet.
    // A succeeding present status such as DXGI_STATUS_OCCLUDED still proves recovery once no composition commit is pending.
    if (presented && SUCCEEDED(hrPresent) && _compositionContent == CompositionContent::None)
    {
        // The window presents again: the next failure retries after one frame.
        _recoveryRetryNextDelayMs = 0u;
        CancelRecoveryRetry();
    }
    // The requirement this frame took is met; one raised while it ran stays for the next frame.
    if (presented && forceFullPresentAfterBufferReset && hrBatchFlush == S_OK && hrDraw == S_OK && hrPresent == S_OK)
        wholeFramePresented = true;
    if (presented)
        AfterPacedPresent();
    const HRESULT renderHr = FAILED(hrBatchFlush) ? hrBatchFlush : (FAILED(hrDraw) ? hrDraw : (FAILED(hrCapture) ? hrCapture : hrPresent));
    paintPerf.SetHr(renderHr);
    EmitPendingNativeTextInputPaintMetric(renderHr);
    if (FAILED(hrDraw))
    {
        Debug::Error(L"DxUi::ControlHost: EndDraw failed: 0x{:08X}", hrDraw);
    }
    if (FAILED(hrBatchFlush))
    {
        Debug::Error(L"DxUi::ControlHost: initial root-child D2D flush failed: 0x{:08X}", hrBatchFlush);
    }
    if (FAILED(hrCapture))
    {
        Debug::Error(L"DxUi::ControlHost: Debug capture failed.");
    }
    if (FAILED(hrPresent))
    {
#if DXUI_ENABLE_DIAGNOSTICS
        ++_debugPresentFailureCount;
#endif
        Debug::Error(L"DxUi::ControlHost: Present failed: 0x{:08X}", hrPresent);
    }
    // Text services and UI Automation learn of content after its pixels were presented (a capture, which never presents,
    // publishes as it did before W3.6). A render that presented nothing for want of a credit publishes nothing: its deferred
    // paint publishes when it presents, or at the pacer's first wait timeout while the compositor stalls.
    if (SUCCEEDED(hrDraw) && SUCCEEDED(hrBatchFlush) && SUCCEEDED(hrPresent) && (presented || _renderPresentMode == RenderPresentMode::CaptureOnly))
    {
        if (_pendingStages.visual)
            Invalidate();
        PublishPreparedContent();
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
#endif

void ControlHost::OnSize(UINT widthPx, UINT heightPx) noexcept
{
    _widthPx  = widthPx;
    _heightPx = heightPx;
    if (HitRevisionSiteLive(HitRevisionSite::HostSize))
        AdvanceHitRevision(); // a host resize can move what lies under a client point before arrangement runs
    // Height-only suspension may leave a rich editor's shaping width unchanged.
    // Cancel explicitly before publishing zero-sized text/UIA geometry.
    if (_widthPx == 0u || _heightPx == 0u)
    {
        CancelPreparedContent();
        CancelPreparedVisualContent();
        TextLayoutCacheAccess::Release(*this); // a zero-sized host paints nothing and keeps no retained text layout
    }
    if (_root)
    {
        _root->SetBounds(D2D1::RectF(0.0f, 0.0f, PixelsToDip(static_cast<float>(_widthPx)), PixelsToDip(static_cast<float>(_heightPx))));
        RefreshWindowHostAccessibilitySnapshot(_hwnd, this);
        // Adaptive layout and publication run callbacks that can remove the focused control before it is used below.
        PruneStaleInteractionState();
    }
    if (_widthPx == 0u || _heightPx == 0u)
    {
        DeactivateNativeTextInputSession();
        if (IsInteractionDiagnosticsEnabled(_hwnd))
        {
            Debug::Info(L"DxUi::ControlHost: on-size-zero hwnd={:#x} size={}x{} focus={} textInput={} visible={}",
                        reinterpret_cast<uintptr_t>(_hwnd),
                        _widthPx,
                        _heightPx,
                        static_cast<const void*>(_focusedControl),
                        HasActiveTextInput() ? L"true" : L"false",
                        (_hwnd && IsWindowVisible(_hwnd) != FALSE) ? L"true" : L"false");
        }
        // W9.2: a host that holds no chain and no target (a minimize released them, and the hide of a minimized window reports
        // 0x0 again) has nothing to release: no discard, no ClearState and no Flush.
        if (_swapChain || _targetBitmap)
            DiscardSizeDependentResources(L"on-size-zero");
    }
    else if (! HasActiveNativeTextInputSession() && GetFocus() == _hwnd && _focusedControl && _focusedControl->HasFocus() &&
             _focusedControl->SupportsTextInput() && IsHostWindowEffectivelyVisible(_hwnd))
    {
        ActivateNativeTextInputSession(_focusedControl);
    }
    // A first show reports the size the window already had: the frame presented for it still shows that size (W2.4).
    if (IsSwapChainActiveHostWindow(_hwnd, _widthPx, _heightPx) && ! IsFrameReadyForShowCurrent())
    {
        Invalidate();
    }
}

void ControlHost::OnSetFocus() noexcept
{
    if (_resettingInteractionState)
        return;
    // Windows reports the window's new focus itself, and UI Automation answers that event (see BeginFocusGainTurn):
    // whatever this activation focuses or restores is published here and never announced on the way. In a window UI
    // Automation answers without asking for the focus, the host announces it once the turn of the gain ends.
    const bool wasGainingWindowFocus = std::exchange(_focusGainTurn.gainingWindowFocus, true);
    const auto endGainingWindowFocus = wil::scope_exit([this, wasGainingWindowFocus]() noexcept { _focusGainTurn.gainingWindowFocus = wasGainingWindowFocus; });
    const auto beginFocusGainTurn    = wil::scope_exit([this]() noexcept { BeginFocusGainTurn(); });
    if (! _focusGainTurn.IsActive())
        BeginWindowHostFocusGain(_hwnd, this);
    PruneStaleInteractionState();
    if (IsInteractionDiagnosticsEnabled(_hwnd))
    {
        Debug::Info(L"DxUi::ControlHost: on-set-focus hwnd={:#x} focus={} hovered={} captured={} textInput={}",
                    reinterpret_cast<uintptr_t>(_hwnd),
                    static_cast<const void*>(_focusedControl),
                    static_cast<const void*>(_hoveredControl),
                    static_cast<const void*>(_capturedControl),
                    HasActiveTextInput() ? L"true" : L"false");
    }
    if (_focusedControl)
    {
        const uint64_t requestRevision = _focusRequestRevision;
        bool restoredFocus             = false;
        if (! _focusedControl->HasFocus())
        {
            Control* const restored           = _focusedControl;
            const std::weak_ptr<int> lifetime = restored->GetLifetimeToken();
            NotifyControlFocusChanged(restored, true);
            if (requestRevision != _focusRequestRevision)
                return;
            if (! IsFocusedControlStillHeld(lifetime, _root.get(), restored) && restored == _focusedControl)
            {
                _focusedControl = nullptr;
            }
            restoredFocus = true;
        }
        if (_focusedControl && _focusedControl->SupportsTextInput())
        {
            ActivateTextInput(_focusedControl);
            if (requestRevision != _focusRequestRevision)
                return;
        }
        RefreshWindowHostAccessibilitySnapshot(_hwnd, this);
        if (restoredFocus)
        {
            Invalidate();
        }
        return;
    }

    if (! _focusedControl && _root)
    {
        SetFocusControl(FindAdjacentFocusable(_root.get(), nullptr, false).control);
    }
}

// The turn lasts until the message posted here is dispatched. A click's button-down comes from the same retrieval of
// the loop as the WM_SETFOCUS its activation sends, so it is handled first, before UI Automation has acted on the system's
// focus event for the gain. What that event reports depends on what UI Automation already knows of the window: its first
// focus event is answered by a call of the fragment root's GetFocus, which reads the snapshot published at that moment
// (the click's move, unless the call came first), while later ones are answered from the keyboard-focus property of the
// window's root element, which reports nothing while the focus is inside a control. A move in the turn is therefore the
// event's to report only while no GetFocus call has ever begun on the window, and the host announces it itself
// otherwise (ReporterOfFocusMove). For the same reason nothing reports what the gain itself focused or restored in a window
// a GetFocus call had begun on before, so the host announces that element when the turn ends, unless it already
// announced a move of the turn (EndWindowHostFocusGainTurn).
void ControlHost::BeginFocusGainTurn() noexcept
{
    if (_focusGainTurn.IsActive() || ! _hwnd)
    {
        return;
    }

    // Without its registered message no turn starts, as when the post fails: the host announces the turn's moves itself.
    const WndMsg::RegisteredMessage turnEnd = WndMsg::WindowHostFocusGainTurnEnd();
    const WPARAM turn                       = _focusGainTurn.turnId == (std::numeric_limits<WPARAM>::max)() ? WPARAM{1u} : _focusGainTurn.turnId + 1u;
    if (! turnEnd || PostMessageW(_hwnd, turnEnd.value, turn, 0) == FALSE)
    {
        return;
    }

    _focusGainTurn.turnId    = turn;
    _focusGainTurn.startedMs = (std::max)(GetTickCount64(), ULONGLONG{1u});
}

bool ControlHost::IsInFocusGainTurn() const noexcept
{
    return _focusGainTurn.IsInTurn();
}

void ControlHost::OnKillFocus(bool clearRetainedFocus) noexcept
{
    ++_keyboardOwnerEpoch;
    const uint64_t requestRevision = ++_focusRequestRevision;
    _focusGainTurn.Reset();
    DeactivateTextInput();
    if (requestRevision != _focusRequestRevision)
        return;
    PruneStaleInteractionState();
    if (requestRevision != _focusRequestRevision)
        return;
    _modifierState = 0u;
    if (_focusedControl && IsControlInTree(_root.get(), _focusedControl))
    {
        Control* const oldFocus                   = _focusedControl;
        const std::weak_ptr<int> oldFocusLifetime = oldFocus->GetLifetimeToken();
        if (oldFocus->HasFocus())
        {
            NotifyControlFocusChanged(oldFocus, false);
            if (requestRevision != _focusRequestRevision)
                return;
            if (! RevalidateDispatchedControl(oldFocusLifetime, _root.get(), oldFocus) && oldFocus == _focusedControl)
            {
                _focusedControl = nullptr;
            }
        }
    }
    if (clearRetainedFocus)
    {
        _focusedControl = nullptr;
    }
    RefreshWindowHostAccessibilitySnapshot(_hwnd, this);
    if (IsInteractionDiagnosticsEnabled(_hwnd))
    {
        Debug::Info(L"DxUi::ControlHost: on-kill-focus hwnd={:#x} focus={} hovered={} captured={} textInput={}",
                    reinterpret_cast<uintptr_t>(_hwnd),
                    static_cast<const void*>(_focusedControl),
                    static_cast<const void*>(_hoveredControl),
                    static_cast<const void*>(_capturedControl),
                    HasActiveTextInput() ? L"true" : L"false");
    }
    Invalidate();
}

ControlHost::MessagePruneSnapshot ControlHost::CaptureMessagePruneSnapshot() const noexcept
{
    MessagePruneSnapshot snapshot{};
    snapshot.root                = _root.get();
    snapshot.interactionRevision = _interactionRevision;
    if (snapshot.root)
        snapshot.rootLifetime = snapshot.root->GetLifetimeToken();
    snapshot.observers[static_cast<size_t>(MessagePruneObserverIndex::Capture)].control            = _capturedControl;
    snapshot.observers[static_cast<size_t>(MessagePruneObserverIndex::Hover)].control              = _hoveredControl;
    snapshot.observers[static_cast<size_t>(MessagePruneObserverIndex::Focus)].control              = _focusedControl;
    snapshot.observers[static_cast<size_t>(MessagePruneObserverIndex::NativeTextInput)].control    = _nativeTextInputControl;
    snapshot.observers[static_cast<size_t>(MessagePruneObserverIndex::PointerDoubleClick)].control = _pendingPointerDoubleClick.target;
    return snapshot;
}

bool ControlHost::CanReuseMessagePruneSnapshot(const MessagePruneSnapshot& current) const noexcept
{
    const MessagePruneSnapshot& cached = _messagePruneSnapshot;
    const uint64_t validationSerial    = _messagePrunePassSerial;
    if (! current.root || ! cached.valid || cached.root != current.root || (cached.root && cached.rootLifetime.expired()))
        return false;

    for (size_t index = 0u; index < cached.observers.size(); ++index)
    {
        if (cached.observers[index].control != current.observers[index].control ||
            (cached.observers[index].control && cached.observers[index].lifetime.expired()))
            return false;
    }

    for (const MessagePruneObserverSnapshot& observer : cached.observers)
    {
        if (! observer.control)
            continue;

        const MessagePruneObserverSnapshot::LogicalPath& path = observer.path;
        if (! path.valid || path.depth > path.reverseChildIndices.size())
            return false;

        const Control* currentControl = current.root;
        for (size_t remaining = path.depth; remaining > 0u; --remaining)
        {
            if (! currentControl->IsVisible() || ! currentControl->IsEnabled())
                return false;

            const size_t childIndex = path.reverseChildIndices[remaining - 1u];
            if (childIndex >= currentControl->GetLogicalChildCount())
                return false;
            currentControl = currentControl->GetLogicalChild(childIndex);
            if (! currentControl)
                return false;
        }
        if (currentControl != observer.control || ! currentControl->IsVisible() || ! currentControl->IsEnabled())
            return false;
    }

    // The live paths prove membership and effective interactivity even after unrelated mutations.
    // Still reject a change during validation; an in-progress pass has a stricter publication contract.
    if (_root.get() != current.root || current.rootLifetime.expired() || cached.rootLifetime.expired() || ! cached.valid ||
        _interactionRevision != current.interactionRevision || _messagePrunePassSerial != validationSerial)
        return false;
    const MessagePruneSnapshot validated = CaptureMessagePruneSnapshot();
    for (size_t index = 0u; index < cached.observers.size(); ++index)
    {
        if (validated.observers[index].control != current.observers[index].control || cached.observers[index].control != current.observers[index].control ||
            (cached.observers[index].control && cached.observers[index].lifetime.expired()))
            return false;
    }
    return true;
}

bool ControlHost::CanPublishMessagePrunePass(const MessagePrunePass& pass) const noexcept
{
    if (! pass.entry.root || pass.serial != _messagePrunePassSerial || pass.entry.root != _root.get() ||
        pass.entry.interactionRevision != _interactionRevision || (pass.entry.root && pass.entry.rootLifetime.expired()))
        return false;

    const MessagePruneSnapshot current = CaptureMessagePruneSnapshot();
    for (size_t index = 0u; index < pass.entry.observers.size(); ++index)
    {
        if (current.observers[index].control != pass.entry.observers[index].control ||
            (current.observers[index].control && (pass.validatedObserverLifetimes[index].expired() || ! pass.validatedObserverPaths[index].valid)))
            return false;
    }
    return true;
}

void ControlHost::PruneStaleInteractionStateForMessage() noexcept
{
    MessagePruneSnapshot const messagePruneSnapshot = CaptureMessagePruneSnapshot();
    if (CanReuseMessagePruneSnapshot(messagePruneSnapshot))
        return;
    MessagePrunePass pass{};
    pass.entry                  = messagePruneSnapshot;
    pass.serial                 = ++_messagePrunePassSerial;
    _messagePruneSnapshot.valid = false;
    CancelStaleCapture(&pass);
    PruneStaleInteractionState(&pass);
#if DXUI_ENABLE_DIAGNOSTICS
    _debugMessagePruneResolverNodeVisitCount += pass.resolverNodeVisits;
#endif
    if (CanPublishMessagePrunePass(pass))
    {
        MessagePruneSnapshot completed = pass.entry;
        for (size_t index = 0u; index < completed.observers.size(); ++index)
        {
            completed.observers[index].lifetime = pass.validatedObserverLifetimes[index];
            completed.observers[index].path     = pass.validatedObserverPaths[index];
        }
        completed.valid       = true;
        _messagePruneSnapshot = std::move(completed);
    }
}

void ControlHost::CancelStaleCapture([[maybe_unused]] MessagePrunePass* pass) noexcept
{
    // PruneStaleInteractionState drops such a capture silently, which would leave a disabled or hidden slider,
    // splitter, picker or tree mid-drag. A removed control is left to that prune and never dereferenced here.
    Control* const captured = _capturedControl;
    if (! captured || ! _root)
    {
        return;
    }
    const ControlInteractionState state = ResolveControlInteractionState(_root.get(),
                                                                         captured
#if DXUI_ENABLE_DIAGNOSTICS
                                                                         ,
                                                                         true,
                                                                         true,
                                                                         pass ? &pass->resolverNodeVisits : nullptr
#endif
    );
    if (! state.inTree)
    {
        return;
    }
    if (state.effectivelyInteractive)
    {
        // Only inspect forwarding after proving the captured pointer is live. Its gesture record must stay
        // available even for an unavailable child, so OnCaptureLost can reach that child and restore its draft.
        Control* const gesture = ControlCaptureAccess::GestureOwner(*this);
        if (gesture == captured)
        {
            return;
        }
        const ControlInteractionState gestureState = ResolveControlInteractionState(_root.get(),
                                                                                    gesture
#if DXUI_ENABLE_DIAGNOSTICS
                                                                                    ,
                                                                                    true,
                                                                                    true,
                                                                                    pass ? &pass->resolverNodeVisits : nullptr
#endif
        );
        if (! gestureState.inTree || gestureState.effectivelyInteractive)
        {
            return;
        }
    }
    CancelCapturedControlInteraction();
}

void ControlHost::CancelCapturedControlInteraction() noexcept
{
    Control* const captured = _capturedControl;
    if (! captured)
    {
        return;
    }

    // A control removed from the tree (and perhaps destroyed) between messages is never dereferenced: its capture is dropped
    // silently, as the stale-capture prune drops it (W5.8 paths cancel outside the message prune too).
    const bool inTree                 = IsControlInTree(_root.get(), captured);
    const std::weak_ptr<int> lifetime = inTree ? captured->GetLifetimeToken() : std::weak_ptr<int>{};
    _capturedControl                  = nullptr;
    if (_hwnd && GetCapture() == _hwnd)
    {
        // Re-enters HandleMessage with no captured control; this method owns the one cancellation callback.
        ReleaseCapture();
    }
    if (Control* const live = RevalidateDispatchedControl(lifetime, _root.get(), captured))
    {
        try
        {
            live->OnCaptureLost(*this);
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
        catch (const std::exception&)
        {
            Failure::FailUnexpected();
        }
    }
}

void ControlHost::PruneStaleInteractionState(MessagePrunePass* pass) noexcept
{
    const auto classifyInteractionState = [this, pass](const Control* control, MessagePruneObserverIndex observer) noexcept
    {
        if (! control || ! _root)
        {
            return ControlInteractionState{};
        }
        MessagePruneObserverSnapshot::LogicalPath* const path = pass ? &pass->validatedObserverPaths[static_cast<size_t>(observer)] : nullptr;
        size_t pathDepth                                      = 0u;
        bool pathFits                                         = true;
        std::span<uint16_t> reverseChildIndices{};
        if (path)
            reverseChildIndices = path->reverseChildIndices;
        const ControlInteractionState state = ResolveControlInteractionState(_root.get(),
                                                                             control,
                                                                             true,
                                                                             true
#if DXUI_ENABLE_DIAGNOSTICS
                                                                             ,
                                                                             pass ? &pass->resolverNodeVisits : nullptr
#endif
                                                                             ,
                                                                             reverseChildIndices,
                                                                             path ? &pathDepth : nullptr,
                                                                             path ? &pathFits : nullptr);
        if (pass && state.effectivelyInteractive)
        {
            pass->validatedObserverLifetimes[static_cast<size_t>(observer)] = control->GetLifetimeToken();
            path->depth                                                     = pathDepth;
            path->valid                                                     = pathFits;
        }
        return state;
    };

    bool prunedCapture         = false;
    bool prunedHover           = false;
    bool prunedFocus           = false;
    bool prunedNativeTextInput = false;

    if (_capturedControl && ! classifyInteractionState(_capturedControl, MessagePruneObserverIndex::Capture).effectivelyInteractive)
    {
        _capturedControl = nullptr;
        prunedCapture    = true;
        if (_hwnd && GetCapture() == _hwnd)
        {
            ReleaseCapture();
        }
    }
    PruneContactCaptures();

    const ControlInteractionState hoveredState = classifyInteractionState(_hoveredControl, MessagePruneObserverIndex::Hover);
    if (_hoveredControl && ! hoveredState.effectivelyInteractive)
    {
        Control* const oldHover = _hoveredControl;
        _hoveredControl         = nullptr;
        if (hoveredState.inTree)
        {
            const std::weak_ptr<int> oldHoverLifetime = oldHover->GetLifetimeToken();
            static_cast<void>(TryControlCallback([&] { oldHover->OnHoverChanged(*this, false); }));
            if (Control* const liveOldHover = RevalidateDispatchedControl(oldHoverLifetime, _root.get(), oldHover))
            {
                static_cast<void>(TryControlCallback([&] { liveOldHover->OnMouseLeave(*this); }));
            }
        }
        prunedHover = true;
        ClearTooltip();
    }

    const ControlInteractionState focusedState = classifyInteractionState(_focusedControl, MessagePruneObserverIndex::Focus);
    if (_focusedControl && ! focusedState.effectivelyInteractive)
    {
        ++_keyboardOwnerEpoch;
        Control* const oldFocus = _focusedControl;
        _focusedControl         = nullptr;
        if (focusedState.inTree)
        {
            NotifyControlFocusChanged(oldFocus, false);
        }
        prunedFocus = true;
    }

    if (_nativeTextInputControl && ! classifyInteractionState(_nativeTextInputControl, MessagePruneObserverIndex::NativeTextInput).effectivelyInteractive)
    {
        DeactivateNativeTextInputSession();
        prunedNativeTextInput = true;
    }

    if (_pendingPointerDoubleClick.target &&
        ! classifyInteractionState(_pendingPointerDoubleClick.target, MessagePruneObserverIndex::PointerDoubleClick).effectivelyInteractive)
    {
        ClearPendingPointerDoubleClick();
    }

    if ((prunedCapture || prunedHover || prunedFocus || prunedNativeTextInput) && IsInteractionDiagnosticsEnabled(_hwnd))
    {
        Debug::Info(L"DxUi::ControlHost: prune hwnd={:#x} capture={} hover={} focus={} nativeTextInput={} remainingFocus={} remainingHover={} "
                    L"remainingCapture={} activeTextInput={}",
                    reinterpret_cast<uintptr_t>(_hwnd),
                    prunedCapture ? L"true" : L"false",
                    prunedHover ? L"true" : L"false",
                    prunedFocus ? L"true" : L"false",
                    prunedNativeTextInput ? L"true" : L"false",
                    static_cast<const void*>(_focusedControl),
                    static_cast<const void*>(_hoveredControl),
                    static_cast<const void*>(_capturedControl),
                    HasActiveTextInput() ? L"true" : L"false");
    }
    // A control disabled or removed while focused keeps the published focus until now: clients learn it left.
    if (prunedFocus)
    {
        RefreshWindowHostAccessibilitySnapshot(_hwnd, this);
    }
}

void ControlHost::ResetRootInteractionState() noexcept
{
    ++_keyboardOwnerEpoch;
    ++_focusRequestRevision;
    // Root replacement and detach: no hit result survives the tree it was found in.
    EndPointerHitEvent();
    if (HitRevisionSiteLive(HitRevisionSite::RootReset))
        AdvanceHitRevision();
    const bool wasResetting                   = std::exchange(_resettingInteractionState, true);
    const auto endResetting                   = wil::scope_exit([this, wasResetting]() noexcept { _resettingInteractionState = wasResetting; });
    Control* const captured                   = IsControlInTree(_root.get(), _capturedControl) ? _capturedControl : nullptr;
    Control* const hovered                    = IsControlInTree(_root.get(), _hoveredControl) ? _hoveredControl : nullptr;
    Control* const focused                    = IsControlInTree(_root.get(), _focusedControl) ? _focusedControl : nullptr;
    const std::weak_ptr<int> capturedLifetime = captured ? captured->GetLifetimeToken() : std::weak_ptr<int>{};
    const std::weak_ptr<int> hoveredLifetime  = hovered ? hovered->GetLifetimeToken() : std::weak_ptr<int>{};
    const std::weak_ptr<int> focusedLifetime  = focused ? focused->GetLifetimeToken() : std::weak_ptr<int>{};
    const uint64_t sessionRevision            = _nativeTextInputSessionRevision;
    // Clear observers before callbacks. A callback-selected successor must not be cleared by the old reset.
    _capturedControl = nullptr;
    _hoveredControl  = nullptr;
    _focusedControl  = nullptr;
    ClearPendingPointerDoubleClick();
    _modifierState              = 0u;
    _supplementalTooltipControl = nullptr;
    _supplementalTooltipLifetime.reset();
    _supplementalTooltipText.clear();
    _supplementalTooltipIsRichTitle  = false;
    _supplementalTooltipNeedsResolve = false;
    _tooltipTargetStale              = false;
    ClearTooltip();
    ReleaseMouseCapture();
    if (_nativeTextInputSessionRevision == sessionRevision)
        DeactivateTextInput();
    if (Control* const live = RevalidateDispatchedControl(capturedLifetime, _root.get(), captured); live && live != _capturedControl)
        static_cast<void>(TryControlCallback([&] { live->OnCaptureLost(*this); }));
    if (Control* const live = RevalidateDispatchedControl(hoveredLifetime, _root.get(), hovered); live && live != _hoveredControl)
    {
        static_cast<void>(TryControlCallback([&] { live->OnHoverChanged(*this, false); }));
        if (Control* const remaining = RevalidateDispatchedControl(hoveredLifetime, _root.get(), hovered); remaining && remaining != _hoveredControl)
            static_cast<void>(TryControlCallback([&] { remaining->OnMouseLeave(*this); }));
    }
    if (Control* const live = RevalidateDispatchedControl(focusedLifetime, _root.get(), focused); live && live != _focusedControl)
        NotifyControlFocusChanged(live, false);
    // W5.8: every touch and pen contact ends with the interaction state; a secondary contact's control still in the tree
    // loses its capture as the primary's does (a control told above is not told again), and the contacts' later messages are
    // consumed.
    ResetPointerContacts(true, captured);
}

void ControlHost::AdvanceHitRevision() noexcept
{
    ++Detail::Work().frame.hitRevisionMoves;
    ++_hitRevision;
}

void ControlHost::BeginPointerHitEvent(bool fresh) noexcept
{
    if (fresh)
        EndPointerHitEvent();
    _pointerHitEventOpen = true;
}

void ControlHost::EndPointerHitEvent() noexcept
{
    _pointerHitEventOpen    = false;
    _pointerHitCache.valid  = false;
    _pointerHitCache.root   = nullptr;
    _pointerHitCache.target = nullptr;
    _pointerHitCache.targetLifetime.reset();
}

// One hit result per pointer event, client point and hit revision (UI_InputAndAccessibility.md, "Pointer hit result").
// The key is the exact point, the root, the interaction revision (bounds, visibility, enabled state, tree membership,
// root and density) and the hit revision (everything else a hit test reads: popups, scroll offsets, page transitions,
// overlay dismissal, size, DPI, device loss and InvalidateHitTest). A result is kept only inside an open pointer event and
// only while every attached control's hit testing is visible to the host.
Control* ControlHost::HitTestControl(D2D1_POINT_2F pointDip) noexcept
{
    auto& cached = _pointerHitCache;
    if (cached.valid && _pointerHitEventOpen && _pointerHitResultEnabled && _unreportedHitControls == 0u && cached.pointDip.x == pointDip.x &&
        cached.pointDip.y == pointDip.y && cached.root == _root.get() && cached.interactionRevision == _interactionRevision &&
        (cached.hitRevision == _hitRevision || ! HitRevisionSiteLive(HitRevisionSite::Key)) &&
        (! cached.target || (! cached.targetLifetime.expired() && cached.target->GetHost() == this)))
    {
        ++Detail::Work().frame.hitTestReuses;
        return cached.target;
    }
    cached.valid = false;
    // Keyed by the revisions the walk started from: a walk that changed either (a control's HitTest callback) leaves a
    // result no later lookup matches.
    Control* const root            = _root.get();
    const auto interactionRevision = _interactionRevision;
    const auto hitRevision         = _hitRevision;
    Control* const target          = HitTestControlUncached(pointDip);
    if (_pointerHitEventOpen && _pointerHitResultEnabled && _unreportedHitControls == 0u && root && _root.get() == root)
    {
        cached.root                = root;
        cached.target              = target;
        cached.targetLifetime      = target ? target->GetLifetimeToken() : std::weak_ptr<int>{};
        cached.pointDip            = pointDip;
        cached.interactionRevision = interactionRevision;
        cached.hitRevision         = hitRevision;
        cached.valid               = true;
    }
    return target;
}

Control* ControlHost::HitTestControlUncached(D2D1_POINT_2F pointDip) noexcept
try
{
    const Failure::Scope failureScope;
    if (! _root)
    {
        return nullptr;
    }

    ++Detail::Work().frame.hitTests;
    Control* const root            = _root.get();
    const auto rootLifetime        = root->GetLifetimeToken();
    const auto interactionRevision = _interactionRevision;
    Control* const overlayTarget   = RenderEffectsAccess::HitTestOverlay(*root, pointDip); // W5.3: through the root's effects
    if (rootLifetime.expired() || _root.get() != root || _interactionRevision != interactionRevision)
    {
        return nullptr;
    }
    if (overlayTarget && IsControlEffectivelyInteractive(root, overlayTarget))
    {
        return overlayTarget;
    }

    ++Detail::Work().frame.treeVisitsHitTest;
    Control* const target = RenderEffectsAccess::HitTest(*root, pointDip);
    return ! rootLifetime.expired() && _root.get() == root && _interactionRevision == interactionRevision && target &&
                   IsControlEffectivelyInteractive(root, target)
               ? target
               : nullptr;
}
catch (const std::bad_alloc&)
{
    Failure::FailAllocation();
}
catch (const std::exception&)
{
    Failure::FailUnexpected();
}

WindowHostCursorKind ControlHost::ResolveCursorKindForPoint(D2D1_POINT_2F pointDip) noexcept
{
    Control* target = _capturedControl;
    if (! target)
    {
        target = HitTestControl(pointDip);
    }
    if (! target)
        return WindowHostCursorKind::Default;
    // W5.3: in the target's own coordinates, as its pointer events; a point that cannot be mapped gives the default cursor.
    const std::optional<D2D1_POINT_2F> local = RenderEffectsAccess::PointFor(target, pointDip);
    return local ? target->ResolveCursorKind(*this, *local) : WindowHostCursorKind::Default;
}

HCURSOR ControlHost::ResolveCursorHandle(WindowHostCursorKind cursorKind) const noexcept
{
    static const HCURSOR arrowCursor      = LoadCursorW(nullptr, IDC_ARROW);
    static const HCURSOR horizontalCursor = LoadCursorW(nullptr, IDC_SIZEWE);
    static const HCURSOR handCursor       = LoadCursorW(nullptr, IDC_HAND);
    static const HCURSOR verticalCursor   = LoadCursorW(nullptr, IDC_SIZENS);
    static const HCURSOR textCursor       = LoadCursorW(nullptr, IDC_IBEAM);

    switch (cursorKind)
    {
        case WindowHostCursorKind::HorizontalResize: return horizontalCursor ? horizontalCursor : arrowCursor;
        case WindowHostCursorKind::Hand: return handCursor ? handCursor : arrowCursor;
        case WindowHostCursorKind::VerticalResize: return verticalCursor ? verticalCursor : arrowCursor;
        case WindowHostCursorKind::IBeam: return textCursor ? textCursor : arrowCursor;
        case WindowHostCursorKind::Default:
        default: return arrowCursor;
    }
}

void ControlHost::NoteRestingMouseMessage(UINT msg, WPARAM wParam, LPARAM lParam, bool contactFrame) noexcept
{
    switch (msg)
    {
        case WM_MOUSEMOVE:
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
        case WM_RBUTTONDBLCLK:
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP:
        case WM_MBUTTONDBLCLK:
        case WM_XBUTTONDOWN:
        case WM_XBUTTONUP:
        case WM_XBUTTONDBLCLK:
            // A contact's frame (a mouse message Windows promoted, or one the host made for a contact) is no mouse at rest.
            if (contactFrame)
            {
                _restingMouse = RestingMouse::Away;
                return;
            }
            _restingMouse          = (LOWORD(wParam) & Detail::kMouseButtonKeys) != 0u ? RestingMouse::Held : RestingMouse::Free;
            _restingMouseModifiers = static_cast<UINT>(wParam);
            _restingMousePointDip = D2D1::Point2F(PixelsToDip(static_cast<float>(GET_X_LPARAM(lParam))), PixelsToDip(static_cast<float>(GET_Y_LPARAM(lParam))));
            return;
        case WM_MOUSELEAVE:
        case WM_NCMOUSEMOVE:
        case WM_NCMOUSELEAVE:
        case WM_POINTERDOWN:
        case WM_POINTERUPDATE:
        case WM_POINTERUP:
            // A contact's own input leaves no hover behind; the mouse's next move makes it rest again.
            _restingMouse = RestingMouse::Away;
            return;
        default: return;
    }
}

bool ControlHost::MarkEffectHoverDue() noexcept
{
    // A bool, whatever the pointer does; it runs no code of the application.
    return ! std::exchange(_effectHoverDue, true);
}

void ControlHost::AskEffectHoverWake() noexcept
{
    // Only a resting, free mouse makes the mark wake the schedule (GetFrameScheduleWake reads the same pair).
    if (_effectHoverDue && _restingMouse == RestingMouse::Free)
        OnFrameScheduleChanged();
}

bool ControlHost::UpdateHover(D2D1_POINT_2F pointDip, UINT modifiers) noexcept
{
    _supplementalTooltipModifiers    = modifiers;
    _supplementalTooltipNeedsResolve = false;
    // A pointer move resolves the hover itself.
    _tooltipTargetStale            = false;
    const auto interactionRevision = _interactionRevision;
    const auto attachment          = _nativeAttachmentRevision;
    const auto pointerRevision     = _pointerMoveRevision;
    const NativeHostCall hostCall(*this);
    const auto pointerTurnCurrent = [&]() noexcept
    { return hostCall.IsAlive() && _nativeAttachmentRevision == attachment && _pointerMoveRevision == pointerRevision; };
    const auto current         = [&]() noexcept { return pointerTurnCurrent() && _interactionRevision == interactionRevision; };
    const auto revalidateHover = [&](Control* hovered, const std::weak_ptr<int>& life) noexcept
    {
        if (pointerTurnCurrent() && _hoveredControl == hovered)
            _hoveredControl = RevalidateInteractiveDispatchedControl(life, _root.get(), hovered);
    };
    PruneStaleInteractionState();
    if (! current())
        return false;
    Control* target = _capturedControl;
    if (! target)
    {
        target = HitTestControl(pointDip);
    }
    if (! current())
        return false;
    const std::weak_ptr<int> targetLifetime = target ? target->GetLifetimeToken() : std::weak_ptr<int>{};
    const bool hoverChanged                 = _hoveredControl != target;
    const auto requestHoverFrame            = wil::scope_exit([&]() noexcept
    {
        // A nested move may have observed the newly published hover already and asked for no frame itself.
        // Which control is hovered is drawn, never published: the control declares its own accessibility changes.
        if (hoverChanged && hostCall.IsAlive() && _nativeAttachmentRevision == attachment)
        {
            const AttestedInvalidation hoverVisual(this);
            RequestRegionFrame();
        }
    });
    if (hoverChanged)
    {
        if (_hoveredControl)
        {
            Control* const oldHover                   = _hoveredControl;
            const std::weak_ptr<int> oldHoverLifetime = oldHover->GetLifetimeToken();
            // W4.10: hover is painted state no control invalidates for: the region takes the old and the new hovered control.
            PaintExtentAccess::AddHoverChange(*this, *oldHover);
            static_cast<void>(TryControlCallback([&] { oldHover->OnHoverChanged(*this, false); }));
            revalidateHover(oldHover, oldHoverLifetime);
            if (! current())
                return false;
            if (Control* const liveOldHover = RevalidateDispatchedControl(oldHoverLifetime, _root.get(), oldHover))
            {
                static_cast<void>(TryControlCallback([&] { liveOldHover->OnMouseLeave(*this); }));
                revalidateHover(oldHover, oldHoverLifetime);
                if (! current())
                    return false;
            }
        }
        _hoveredControl = RevalidateInteractiveDispatchedControl(targetLifetime, _root.get(), target);
        if (_hoveredControl)
        {
            Control* const newHover                   = _hoveredControl;
            const std::weak_ptr<int> newHoverLifetime = newHover->GetLifetimeToken();
            PaintExtentAccess::AddHoverChange(*this, *newHover);
            static_cast<void>(TryControlCallback([&] { newHover->OnHoverChanged(*this, true); }));
            revalidateHover(newHover, newHoverLifetime);
            if (! current())
                return false;
        }
    }
    // The move's one delivery: whether the hovered control handled it is what an embedded host's DispatchPointer reports.
    bool moveHandled = false;
    // A control a contact's capture slot holds moves only with that contact (W5.8): another pointer's hover move over it (the
    // mouse, a hovering pen, a consumed press) changes its hover but never drives its gesture.
    if (_hoveredControl && (_capturedControl || ! HoldsAnyPointerCapture(_hoveredControl)))
    {
        Control* const moveTarget                   = _hoveredControl;
        const std::weak_ptr<int> moveTargetLifetime = moveTarget->GetLifetimeToken();
        if (const auto local = RenderEffectsAccess::PointFor(moveTarget, pointDip)) // W5.3: in the target's own coordinates
            static_cast<void>(TryControlCallback([&] { moveHandled = moveTarget->OnMouseMove(*this, *local, modifiers); }));
        revalidateHover(moveTarget, moveTargetLifetime);
        if (! current())
            return moveHandled;
    }
    UpdateSupplementalTooltipTarget(pointDip);
    return moveHandled;
}

std::wstring_view ControlHost::SupplementalTooltipText(Control* target, D2D1_POINT_2F pointDip, bool* richTitle) noexcept
{
    if (richTitle)
        *richTitle = false;
    if (! target)
        return {};
    if (auto* editor = dynamic_cast<RichTextEditor*>(target))
    {
        try
        {
            // Hover revalidation asks for the same target twice per animation tick. Resolve the title again only when
            // the editor, point, modifiers or anything else the title depends on (the editor's hover key: geometry
            // generation, viewport, scroll, enabled, visible, editable) changed since the remembered resolution.
            auto& remembered  = _richTitleHoverCache;
            const auto key    = editor->GetHoveredTitleKey(*this);
            const bool reused = remembered.valid && remembered.editor == editor && ! remembered.lifetime.expired() && remembered.pointDip.x == pointDip.x &&
                                remembered.pointDip.y == pointDip.y && remembered.modifiers == _supplementalTooltipModifiers && remembered.key == key;
            if (! reused)
            {
                remembered.valid = false;
                remembered.title.assign(editor->HoveredTitle(*this, pointDip, _supplementalTooltipModifiers));
                remembered.editor    = editor;
                remembered.lifetime  = editor->GetLifetimeToken();
                remembered.pointDip  = pointDip;
                remembered.modifiers = _supplementalTooltipModifiers;
                remembered.key       = key;
                remembered.valid     = true;
            }
            if (! remembered.title.empty())
            {
                if (richTitle)
                    *richTitle = true;
                return remembered.title;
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
    }
    return target->GetTooltipText();
}

Control* ControlHost::FindSupplementalTooltipTarget(Control* root, D2D1_POINT_2F pointDip) noexcept
{
    if (! root || ! root->IsVisible() || ! root->IsEnabled() || ! PointInRect(root->GetHitBounds(), pointDip))
        return nullptr;
    for (size_t child = root->GetLogicalChildCount(); child > 0u; --child)
        if (auto* target = FindSupplementalTooltipTarget(root->GetLogicalChild(child - 1u), pointDip))
            return target;
    return SupplementalTooltipText(root, pointDip).empty() ? nullptr : root;
}

void ControlHost::UpdateSupplementalTooltipTarget(D2D1_POINT_2F pointDip) noexcept
try
{
    Control* target = FindSupplementalTooltipTarget(_root.get(), pointDip);
    // A copy that cannot be made (out of memory) shows no supplemental tooltip rather than leaving this noexcept path.
    std::wstring targetText(0u, L' ');
    bool richTitle{};
    if (target && ! TryControlCallback([&] { targetText.assign(SupplementalTooltipText(target, pointDip, &richTitle)); }))
        targetText.clear();
    const bool targetLifetimeExpired = _supplementalTooltipControl && _supplementalTooltipLifetime.expired();
    const bool targetChanged         = target != _supplementalTooltipControl || targetLifetimeExpired || targetText != _supplementalTooltipText ||
                                       richTitle != _supplementalTooltipIsRichTitle;
    _supplementalTooltipPointDip     = pointDip;
    if (targetChanged)
    {
        const auto lifetime        = target ? target->GetLifetimeToken() : std::weak_ptr<int>{};
        const auto interaction     = _interactionRevision;
        const auto tooltipRevision = _tooltipInspectionRevision;
        static_cast<void>(ClearTooltip());
        if (_tooltipInspectionRevision != tooltipRevision + 1u || _interactionRevision != interaction ||
            (target && (lifetime.expired() || ! IsControlInTree(_root.get(), target))))
            return;
        // Clearing a visible tooltip can synchronously notify an embedded
        // client. That callback may replace a rich document without changing
        // the hovered control or the former generic tooltip's owner. Resolve
        // again after the callback instead of publishing the copied old title.
        target = FindSupplementalTooltipTarget(_root.get(), pointDip);
        targetText.clear();
        richTitle = false;
        if (target && ! TryControlCallback([&] { targetText.assign(SupplementalTooltipText(target, pointDip, &richTitle)); }))
            targetText.clear();
        _supplementalTooltipControl  = target;
        _supplementalTooltipLifetime = target ? target->GetLifetimeToken() : std::weak_ptr<int>{};
        _supplementalTooltipText.swap(targetText);
        _supplementalTooltipIsRichTitle = richTitle;
    }

    if (target && ! _supplementalTooltipText.empty())
    {
        static_cast<void>(SetTooltipDelayed(std::wstring(_supplementalTooltipText), pointDip));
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

void ControlHost::ValidateSupplementalTooltipTarget() noexcept
{
    if (_supplementalTooltipNeedsResolve)
    {
        _supplementalTooltipNeedsResolve = false;
        UpdateSupplementalTooltipTarget(_supplementalTooltipPointDip);
        return;
    }
    if (! _supplementalTooltipControl)
    {
        return;
    }

    if (_supplementalTooltipLifetime.expired() || FindSupplementalTooltipTarget(_root.get(), _supplementalTooltipPointDip) != _supplementalTooltipControl ||
        SupplementalTooltipText(_supplementalTooltipControl, _supplementalTooltipPointDip) != _supplementalTooltipText)
    {
        UpdateSupplementalTooltipTarget(_supplementalTooltipPointDip);
    }
}

void ControlHost::InvalidateRichTitleTooltip(const Control* owner) noexcept
{
    if (_supplementalTooltipControl != owner || ! _supplementalTooltipIsRichTitle)
        return;
    _supplementalTooltipControl = nullptr;
    _supplementalTooltipLifetime.reset();
    _supplementalTooltipText.clear();
    _supplementalTooltipIsRichTitle = false;
    static_cast<void>(ClearTooltip());
}

void ControlHost::SetInputModality(InputModality modality) noexcept
{
    if (_inputModality == modality)
    {
        return;
    }

    _inputModality = modality;
    if (_focusedControl)
    {
        // Only whether a focus ring shows: nothing UI Automation publishes.
        const AttestedInvalidation focusVisual(this);
        Invalidate();
    }
}

void ControlHost::SetPointerDevice(PointerDevice device) noexcept
{
    _pointerDetails = PointerDetails{.device = device, .timeUs = Detail::PointerClockNowUs(*this)};
}

void ControlHost::SetPointerDetails(const PointerDetails& details) noexcept
{
    _pointerDetails = details;
    // W5.7: an event without a sample time is stamped at dispatch, so a fling always has times to fit: a window host from the
    // pointer clock, an embedded host from the application's clock (it reads no clock of its own).
    if (_pointerDetails.timeUs == 0u)
        _pointerDetails.timeUs = Detail::PointerClockNowUs(*this);
}

// W5.8 pointer input (UI_InputAndAccessibility.md, "Touch and pen contacts").
namespace Detail
{
namespace
{
struct PointerSampleOverride final
{
    PointerSampleReader reader = nullptr;
    void* context              = nullptr;
};
thread_local constinit PointerSampleOverride t_pointerSampleOverride{};
} // namespace

bool ReadPointerSample(UINT32 pointerId, PointerSample& sample) noexcept
{
    sample = PointerSample{};
#if DXUI_ENABLE_DIAGNOSTICS
    if (t_pointerSampleOverride.reader)
        return t_pointerSampleOverride.reader(t_pointerSampleOverride.context, pointerId, sample);
#endif
    if (GetPointerType(pointerId, &sample.type) == FALSE)
        return false;
    if (sample.type == PT_PEN)
    {
        if (GetPointerPenInfo(pointerId, &sample.pen) == FALSE)
            return false;
        sample.info = sample.pen.pointerInfo;
        return true;
    }
    return GetPointerInfo(pointerId, &sample.info) != FALSE;
}

#if DXUI_ENABLE_DIAGNOSTICS
void SetPointerSampleReaderForTest(PointerSampleReader reader, void* context) noexcept
{
    t_pointerSampleOverride = PointerSampleOverride{reader, reader ? context : nullptr};
}
#endif

PointerDetails PointerDetailsFromSample(const PointerSample& sample) noexcept
{
    PointerDetails details;
    details.device = sample.type == PT_PEN ? PointerDevice::Pen : PointerDevice::Touch;
    details.id     = sample.info.pointerId;
    // W5.7: the sample's own time, from its performance count (the clock PointerClockNowUs reads), else its tick count.
    details.timeUs =
        sample.info.PerformanceCount != 0u ? Detail::PerformanceCountToUs(sample.info.PerformanceCount) : static_cast<uint64_t>(sample.info.dwTime) * 1'000u;
    if (sample.type == PT_PEN)
    {
        // Pressure is 0..1024: dividing by a power of two keeps every value exact.
        if ((sample.pen.penMask & PEN_MASK_PRESSURE) != 0u)
            details.pressure = static_cast<float>((std::min)(sample.pen.pressure, UINT32{1024u})) / 1024.0f;
        if ((sample.pen.penMask & PEN_MASK_TILT_X) != 0u)
            details.tiltXDegrees = static_cast<float>(sample.pen.tiltX);
        if ((sample.pen.penMask & PEN_MASK_TILT_Y) != 0u)
            details.tiltYDegrees = static_cast<float>(sample.pen.tiltY);
        details.barrel   = (sample.pen.penFlags & PEN_FLAG_BARREL) != 0u;
        details.inverted = (sample.pen.penFlags & (PEN_FLAG_INVERTED | PEN_FLAG_ERASER)) != 0u;
    }
    else
        details.confident = (sample.info.pointerFlags & POINTER_FLAG_CONFIDENCE) != 0u;
    return details;
}
} // namespace Detail

void ControlHost::PointerContactsDeleter::operator()(PointerContacts* contacts) const noexcept
{
    delete contacts;
}

bool ControlHost::IsDispatchingPointerContact() const noexcept
{
    return _contactDispatch == ContactDispatch::Primary;
}

namespace
{
// Whether Windows still reports pointer `id` as a contact in progress (`pressed`) or a pen in range. A stale entry (an end
// Windows never sent here, or a pointer id Windows reused) is not.
[[nodiscard]] bool PointerStillLive(uint32_t id, bool pressed) noexcept
{
    Detail::PointerSample sample;
    if (! Detail::ReadPointerSample(id, sample) || (sample.type != PT_TOUCH && sample.type != PT_PEN))
        return false;
    const POINTER_FLAGS flags = sample.info.pointerFlags;
    if ((flags & POINTER_FLAG_CANCELED) != 0u)
        return false;
    return pressed ? (flags & POINTER_FLAG_INCONTACT) != 0u : (flags & POINTER_FLAG_INRANGE) != 0u;
}
} // namespace

bool PointerContactAccess::ConsumeNativeMouseInput(ControlHost& host, MouseInput input, UINT buttonsHeld) noexcept
{
    auto* const table         = host._pointerContacts.get();
    const auto* const primary = table && ! table->mouseConsumed ? table->PressedPrimary() : nullptr;
    if (primary && ! PointerStillLive(primary->id, true))
    {
        const NativeHostCall hostCall(host);
        host.EndPointerContact(primary->id);
        if (! hostCall.IsAlive())
            return true; // the host is gone: nothing more of this message
    }
    return ConsumeMouseInput(host, input, buttonsHeld);
}

ControlHost::ContactRoute ControlHost::TrackPointerContact(
    const PointerDetails& details, ContactEvent event, bool inContact, D2D1_POINT_2F pointDip, bool checkLiveness) noexcept
{
    using Contact = PointerContacts::Contact;
    // Pointer id 0 names no contact (the mouse, or a mouse message Windows promoted from a contact): never tracked.
    if (details.id == 0u)
        return ContactRoute{ContactRole::Primary, false, 0u};
    const NativeHostCall hostCall(*this);
    Contact* contact = _pointerContacts ? _pointerContacts->Find(details.id) : nullptr;
    if (contact && event == ContactEvent::Down && contact->phase != Contact::Phase::InRange)
    {
        // A press for an id still pressed here: its end never arrived, or Windows reused the id. The old contact ends as a
        // cancel (its control loses its capture) and this press starts a fresh one.
        EndPointerContact(details.id);
        if (! hostCall.IsAlive())
            return ContactRoute{ContactRole::Rejected, false, 0u};
        contact = _pointerContacts ? _pointerContacts->Find(details.id) : nullptr;
    }
    if (contact && event != ContactEvent::Down)
    {
        contact->details = details;
        return ContactRoute{contact->role, true, contact->generation};
    }
    // Tracking starts at a press, or at a hovering pen's first move (a pen in range rejects touch: palm rejection).
    const bool starts = event == ContactEvent::Down || (event == ContactEvent::Move && ! inContact && details.device == PointerDevice::Pen);
    if (! starts)
        return ContactRoute{ContactRole::Primary, false, 0u};
    if (! _pointerContacts)
    {
        _pointerContacts.reset(new (std::nothrow) PointerContacts());
        if (! _pointerContacts)
            return ContactRoute{ContactRole::Rejected, false, 0u};
    }
    // The contacts a press's role depends on (a primary contact, a pen in range) are checked to be still alive first; a dead
    // one is ended properly, its control told it lost its capture.
    if (event == ContactEvent::Down && checkLiveness)
    {
        EndDeadPointerContacts(details.id);
        if (! hostCall.IsAlive() || ! _pointerContacts)
            return ContactRoute{ContactRole::Rejected, false, 0u};
    }
    PointerContacts& table = *_pointerContacts;
    contact                = table.Find(details.id);
    if (! contact)
    {
        if (table.count == table.contacts.size())
            return ContactRoute{ContactRole::Rejected, false, 0u};
        contact             = &table.contacts[table.count++];
        *contact            = Contact{};
        contact->id         = details.id;
        contact->generation = ++table.nextGeneration;
        contact->role       = ContactRole::Primary;
    }
    contact->device  = details.device;
    contact->details = details;
    if (event != ContactEvent::Down)
        return ContactRoute{contact->role, true, contact->generation}; // a pen coming into range: hover only
    // Each press decides the contact's role: primary when no other contact is pressed as primary and no mouse press holds the
    // host's capture or is still held (W5.8 review 4); a touch while a pen is in range is a resting hand.
    ++table.pressSerial;
    // Each press is a contact of its own: a pen pressing again from its hover gets a new generation, so a slot key taken for an
    // earlier press never matches this one.
    contact->generation   = ++table.nextGeneration;
    contact->phase        = Contact::Phase::Pressed;
    contact->pressDip     = pointDip;
    contact->secondButton = details.barrel;
    contact->captured     = nullptr;
    contact->capturedLifetime.reset();
    contact->pressCapture = nullptr;
    contact->pressCaptureLifetime.reset();
    contact->pressSerial = table.pressSerial;
    bool penInRange      = false;
    for (size_t index = 0u; index < table.count; ++index)
        penInRange = penInRange || (table.contacts[index].id != details.id && table.contacts[index].device == PointerDevice::Pen);
    if (details.device == PointerDevice::Touch && penInRange)
        contact->role = ContactRole::Rejected;
    else if (table.PressedPrimary(details.id) || _capturedControl || _mouseHeld)
        contact->role = ContactRole::Secondary;
    else
        contact->role = ContactRole::Primary;
    return ContactRoute{contact->role, true, contact->generation};
}

void ControlHost::EndDeadPointerContacts(uint32_t except) noexcept
{
    const NativeHostCall hostCall(*this);
    // Each end may run a control's callback, which may change the table: start again after one, at most once per entry.
    for (size_t pass = 0u; pass < Detail::kMaxPointerContacts && hostCall.IsAlive() && _pointerContacts; ++pass)
    {
        uint32_t dead = 0u;
        for (size_t index = 0u; index < _pointerContacts->count && dead == 0u; ++index)
        {
            const auto& contact = _pointerContacts->contacts[index];
            if (contact.id != except && ! PointerStillLive(contact.id, contact.phase != PointerContacts::Contact::Phase::InRange))
                dead = contact.id;
        }
        if (dead == 0u)
            return;
        EndPointerContact(dead);
    }
}

void ControlHost::EndPointerContact(uint32_t id) noexcept
{
    auto* contact = _pointerContacts ? _pointerContacts->Find(id) : nullptr;
    if (! contact)
        return;
    const ContactCaptureKey key{id, contact->generation};
    const NativeHostCall hostCall(*this);
    // The pending paced move is dispatched first, as before any other input (W3.7).
    if (_framePacer && _framePacer->pointerMovePending)
    {
        FlushPendingPointerMove();
        if (! hostCall.IsAlive())
            return;
        contact = _pointerContacts ? _pointerContacts->Find(key) : nullptr;
        if (! contact)
            return;
    }
    const bool pressed = contact->phase != PointerContacts::Contact::Phase::InRange;
    if (pressed && contact->role == ContactRole::Secondary)
        static_cast<void>(DispatchSecondaryContact(id, ContactEvent::Cancel, D2D1::Point2F(), 0u));
    else if (pressed && contact->role == ContactRole::Primary)
    {
        // The primary contact's capture is the host's: its control loses it, never released or clicked.
        const ContactDispatch outerDispatch = std::exchange(_contactDispatch, ContactDispatch::Primary);
        CancelCapturedControlInteraction();
        if (! hostCall.IsAlive())
            return;
        _contactDispatch = outerDispatch;
        ClearPendingPointerDoubleClick();
    }
    if (! hostCall.IsAlive())
        return;
    if (_pointerContacts && _pointerContacts->Find(key))
        _pointerContacts->Remove(id);
    // The hover this contact gave ends with it: Windows may send this window no WM_POINTERLEAVE after the pointer's capture
    // moved elsewhere.
    if (_pointerContacts && _pointerContacts->hoverOwnerId == id)
    {
        _pointerContacts->hoverOwnerId = 0u;
        if (! _capturedControl)
            UpdateHover(D2D1::Point2F(-1e6f, -1e6f), 0u);
    }
}

void ControlHost::FinishPointerContact(uint32_t id, ContactEvent event) noexcept
{
    auto* const contact = _pointerContacts ? _pointerContacts->Find(id) : nullptr;
    if (! contact)
        return;
    // A pen that lifts stays in range, hovering, until it leaves; a refused press stays refused only until its lift, so the
    // hovering pen's role is primary again (its next press is decided afresh).
    if (event == ContactEvent::Up && contact->device == PointerDevice::Pen)
    {
        contact->role         = ContactRole::Primary;
        contact->phase        = PointerContacts::Contact::Phase::InRange;
        contact->secondButton = false;
        contact->captured     = nullptr;
        contact->capturedLifetime.reset();
        contact->pressCapture = nullptr;
        contact->pressCaptureLifetime.reset();
        return;
    }
    // Windows sends no WM_POINTERLEAVE while a contact is maintained: a leave never ends a pressed contact.
    if (event == ContactEvent::Leave && contact->phase != PointerContacts::Contact::Phase::InRange)
        return;
    if (event == ContactEvent::Up || event == ContactEvent::Cancel || event == ContactEvent::Leave)
        _pointerContacts->Remove(id);
}

bool ControlHost::HoldsAnyPointerCapture(const Control* control) const noexcept
{
    if (! control)
        return false;
    if (_capturedControl == control)
        return true;
    if (_pointerContacts)
        for (size_t index = 0u; index < _pointerContacts->count; ++index)
            if (_pointerContacts->contacts[index].LiveCaptured() == control)
                return true;
    return false;
}

bool ControlHost::ReleaseContactCapturesOf(const Control* control) noexcept
{
    bool released = false;
    if (control && _pointerContacts)
        for (size_t index = 0u; index < _pointerContacts->count; ++index)
        {
            auto& contact = _pointerContacts->contacts[index];
            // The slot of the control itself, or of a ScrollPanel that forwards the control's gesture.
            if (Control* const captured = contact.LiveCaptured();
                captured && IsControlInTree(_root.get(), captured) && (captured == control || ControlCaptureAccess::GestureOwnerOf(captured) == control))
            {
                contact.captured = nullptr;
                contact.capturedLifetime.reset();
                released = true;
            }
        }
    return released;
}

void ControlHost::CancelContactCapturesInSubtree(const Control* subtree) noexcept
{
    if (! subtree || ! _pointerContacts || _pointerContacts->count == 0u)
        return;
    // Each control is told once, after every slot that held it is cleared, in its contact's capture scope.
    struct Lost
    {
        Control* control = nullptr;
        std::weak_ptr<int> lifetime;
        ContactCaptureKey key{};
    };
    std::array<Lost, Detail::kMaxPointerContacts> lost{};
    size_t lostCount = 0u;
    for (size_t index = 0u; index < _pointerContacts->count; ++index)
    {
        auto& contact           = _pointerContacts->contacts[index];
        Control* const captured = contact.LiveCaptured();
        if (! captured || ! IsControlInTree(subtree, captured))
            continue;
        lost[lostCount++] = Lost{captured, std::move(contact.capturedLifetime), ContactCaptureKey{contact.id, contact.generation}};
        contact.captured  = nullptr;
    }
    const NativeHostCall hostCall(*this);
    for (size_t index = 0u; index < lostCount && hostCall.IsAlive(); ++index)
    {
        Control* const live = RevalidateDispatchedControl(lost[index].lifetime, _root.get(), lost[index].control);
        if (! live)
            continue;
        const ContactCaptureKey outerScope = std::exchange(_contactCaptureScope, lost[index].key);
        static_cast<void>(TryControlCallback([&] { live->OnCaptureLost(*this); }));
        if (hostCall.IsAlive())
            _contactCaptureScope = outerScope;
    }
}

bool ControlHost::DispatchSecondaryContact(uint32_t id, ContactEvent event, D2D1_POINT_2F pointDip, UINT modifiers) noexcept
{
    auto* contact = _pointerContacts ? _pointerContacts->Find(id) : nullptr;
    if (! contact || contact->role != ContactRole::Secondary)
        return false;
    const ContactCaptureKey key{id, contact->generation};
    // The contact's capture slot, through its lifetime token and the tree: a control destroyed or moved out of the tree is
    // never touched.
    Control* const held     = contact->LiveCaptured();
    Control* const captured = held && IsControlInTree(_root.get(), held) ? held : nullptr;
    if (contact->captured && ! captured)
    {
        contact->captured = nullptr;
        contact->capturedLifetime.reset();
    }
    const bool interactive = captured && IsControlEffectivelyInteractive(_root.get(), captured);
    Control* target        = nullptr;
    switch (event)
    {
        case ContactEvent::Down:
            if (captured)
                return true; // a pen pressing again in one gesture
            // No hover, no focus, no overlay dismissal and no double click: the hit test is its own.
            target = HitTestControl(pointDip);
            if (! target)
                return false;
            // One control, one contact: a control the mouse or another contact holds takes no second gesture, and the refused
            // contact stays refused until it ends.
            if (HoldsAnyPointerCapture(target))
            {
                PointerContactAccess::ConsumePress(*this, id);
                return true;
            }
            break;
        case ContactEvent::Move:
        case ContactEvent::Up:
            if (! captured)
                return false;
            if (! interactive)
                event = ContactEvent::Cancel; // disabled or hidden while held: its gesture is canceled
            target = captured;
            break;
        case ContactEvent::Cancel:
        case ContactEvent::Leave:
            if (! captured)
                return false;
            target = captured;
            break;
    }

    // The contact's slot is the capture while its control is called: a control reads, takes and releases its gesture through
    // GetCapturedControl, CaptureMouse and ReleaseMouseCapture as for the mouse, and the host's capture is untouched. A message
    // a handler pumps resolves to its own capture again (HandleMessage and every embedded entry open the host's scope).
    const NativeHostCall hostCall(*this);
    const ContactCaptureKey outerScope      = std::exchange(_contactCaptureScope, key);
    const ContactCaptureKey outerDispatched = std::exchange(_pointerContacts->dispatched, key);
    const auto restoreScope                 = wil::scope_exit([&]() noexcept
    {
        if (! hostCall.IsAlive())
            return;
        _contactCaptureScope = outerScope;
        if (_pointerContacts)
            _pointerContacts->dispatched = outerDispatched;
    });
    // W5.8 review 5 M-a: this contact's event, for a menu loop its handler runs; its lift, cancel or leave is its end.
    const Detail::ContactDelivery delivery(*this, id, event != ContactEvent::Down && event != ContactEvent::Move);
    const std::weak_ptr<int> targetLife = target->GetLifetimeToken();
    const bool secondButton             = contact->secondButton;
    _pointerDetails                     = contact->details;
    SetInputModality(InputModality::Pointer);
    bool handled     = false;
    const auto local = RenderEffectsAccess::PointFor(target, pointDip); // W5.3: in the target's own coordinates
    switch (event)
    {
        case ContactEvent::Down:
            static_cast<void>(TryControlCallback([&]
            { handled = local && target->OnMouseDown(*this, *local, secondButton, Detail::ContactKeys(modifiers, true, secondButton)); }));
            break;
        case ContactEvent::Move:
            static_cast<void>(
                TryControlCallback([&] { handled = local && target->OnMouseMove(*this, *local, Detail::ContactKeys(modifiers, true, secondButton)); }));
            break;
        case ContactEvent::Up:
            static_cast<void>(TryControlCallback([&]
            { handled = local && target->OnMouseUp(*this, *local, secondButton, Detail::ContactKeys(modifiers, false, secondButton)); }));
            break;
        case ContactEvent::Cancel:
        case ContactEvent::Leave:
            contact->captured = nullptr;
            contact->capturedLifetime.reset();
            static_cast<void>(TryControlCallback([&] { target->OnCaptureLost(*this); }));
            handled = true;
            break;
    }
    if (! hostCall.IsAlive())
        return handled;
    // The callbacks may have ended every contact (a detach, a new root, a cancel) or this one: an ended contact's control is
    // never installed again.
    contact = _pointerContacts ? _pointerContacts->Find(key) : nullptr;
    if (! contact)
        return handled;
    // A handled press holds its control for the contact, as the host captures a handled mouse press; a contact that lifted in
    // a nested loop its handler ran (a pen hovering on) holds nothing.
    if (event == ContactEvent::Down && handled && ! contact->LiveCaptured() && contact->phase != PointerContacts::Contact::Phase::InRange)
    {
        if (Control* const live = RevalidateInteractiveDispatchedControl(targetLife, _root.get(), target); live && ! HoldsAnyPointerCapture(live))
        {
            contact->captured         = live;
            contact->capturedLifetime = live->GetLifetimeToken();
            contact->capturedBounds   = live->GetBounds();
        }
    }
    if (event != ContactEvent::Down && event != ContactEvent::Move)
    {
        contact->captured = nullptr;
        contact->capturedLifetime.reset();
    }
    return handled;
}

void ControlHost::ResetPointerContacts(bool notify, const Control* alreadyTold) noexcept
{
    // A reset also frees a mouse press that was consumed or is held: its release may never come.
    _mouseHeld = false;
    if (! _pointerContacts)
        return;
    _pointerContacts->mouseConsumed = false;
    if (_pointerContacts->count == 0u)
        return;
    // Forget every contact first: a callback below cannot reach a contact being ended, and its capture calls act on nothing.
    struct Lost
    {
        Control* control = nullptr;
        std::weak_ptr<int> lifetime;
        ContactCaptureKey key{};
    };
    std::array<Lost, Detail::kMaxPointerContacts> lost{};
    size_t lostCount = 0u;
    for (size_t index = 0u; index < _pointerContacts->count; ++index)
    {
        auto& contact = _pointerContacts->contacts[index];
        if (Control* const captured = contact.LiveCaptured(); captured && captured != alreadyTold)
        {
            bool duplicate = false;
            for (size_t seen = 0u; seen < lostCount; ++seen)
                duplicate = duplicate || lost[seen].control == captured;
            if (! duplicate)
                lost[lostCount++] = Lost{captured, std::move(contact.capturedLifetime), ContactCaptureKey{contact.id, contact.generation}};
        }
        contact = PointerContacts::Contact{};
    }
    _pointerContacts->count = 0u;
    if (! notify)
        return;
    const NativeHostCall hostCall(*this);
    for (size_t index = 0u; index < lostCount && hostCall.IsAlive(); ++index)
    {
        Control* const live = RevalidateDispatchedControl(lost[index].lifetime, _root.get(), lost[index].control);
        if (! live)
            continue;
        const ContactCaptureKey outerScope = std::exchange(_contactCaptureScope, lost[index].key);
        static_cast<void>(TryControlCallback([&] { live->OnCaptureLost(*this); }));
        if (hostCall.IsAlive())
            _contactCaptureScope = outerScope;
    }
}

void ControlHost::EndEveryPointerContact() noexcept
{
    _mouseHeld = false; // a deactivation forgets a held mouse press too, with or without contacts (W5.8 review 5)
    if (! _pointerContacts || _pointerContacts->count == 0u)
        return;
    const NativeHostCall hostCall(*this);
    if (_framePacer && _framePacer->pointerMovePending)
    {
        FlushPendingPointerMove();
        if (! hostCall.IsAlive() || ! _pointerContacts)
            return;
    }
    // The primary contact's capture is the host's: it ends with the contacts (the mouse's own capture is left alone).
    const Control* told = nullptr;
    if (_pointerContacts->PressedPrimary())
    {
        told                                = _capturedControl;
        const ContactDispatch outerDispatch = std::exchange(_contactDispatch, ContactDispatch::Primary);
        CancelCapturedControlInteraction();
        if (! hostCall.IsAlive())
            return;
        _contactDispatch = outerDispatch;
        ClearPendingPointerDoubleClick();
    }
    ResetPointerContacts(true, told);
}

void ControlHost::PruneContactCaptures() noexcept
{
    if (! _pointerContacts || _pointerContacts->count == 0u)
        return;
    // Silent, as the primary capture's prune: a control that left the tree is never called; one still in the tree but no
    // longer interactive is canceled at its contact's next event (DispatchSecondaryContact).
    for (size_t index = 0u; index < _pointerContacts->count; ++index)
    {
        auto& contact = _pointerContacts->contacts[index];
        if (contact.captured && (contact.capturedLifetime.expired() || ! IsControlInTree(_root.get(), contact.captured)))
        {
            contact.captured = nullptr;
            contact.capturedLifetime.reset();
        }
    }
}

ControlHost::PointerMessagePlan ControlHost::RoutePointerMessage(UINT& msg, WPARAM& wp, LPARAM& lp) noexcept
{
    PointerMessagePlan plan;
    switch (msg)
    {
        case WM_POINTERDOWN:
        case WM_POINTERUPDATE:
        case WM_POINTERUP:
        case WM_POINTERENTER:
        case WM_POINTERLEAVE:
        case WM_POINTERCAPTURECHANGED: break;
        default: return plan;
    }
    using Contact   = PointerContacts::Contact;
    const UINT32 id = GET_POINTERID_WPARAM(wp);
    // Pointer id 0 names no contact: nothing of this host's.
    if (id == 0u)
        return plan;
    const NativeHostCall hostCall(*this);
    Contact* tracked = _pointerContacts ? _pointerContacts->Find(id) : nullptr;
    // Another window took the pointer's capture: Windows sends this contact nothing more. The pointer may already be gone.
    if (msg == WM_POINTERCAPTURECHANGED)
    {
        if (! tracked)
            return plan;
        ++Detail::Work().frame.pointerContactMessages;
        plan.route = PointerMessageRoute::Consumed;
        EndPointerContact(id);
        return plan;
    }
    Detail::PointerSample sample;
    if (! Detail::ReadPointerSample(id, sample) || (sample.type != PT_TOUCH && sample.type != PT_PEN))
    {
        // A contact this host tracks that Windows no longer knows has ended.
        if (tracked)
        {
            plan.route = PointerMessageRoute::Consumed;
            EndPointerContact(id);
        }
        return plan;
    }
    ++Detail::Work().frame.pointerContactMessages;
    plan.route                = PointerMessageRoute::Consumed;
    plan.details              = Detail::PointerDetailsFromSample(sample);
    const POINTER_FLAGS flags = sample.info.pointerFlags;
    const bool inContact      = (flags & POINTER_FLAG_INCONTACT) != 0u;
    const bool canceled       = (flags & POINTER_FLAG_CANCELED) != 0u;
    POINT clientPx            = sample.info.ptPixelLocation;
    if (_hwnd)
        static_cast<void>(ScreenToClient(_hwnd, &clientPx));
    const D2D1_POINT_2F pointDip = D2D1::Point2F(PixelsToDip(static_cast<float>(clientPx.x)), PixelsToDip(static_cast<float>(clientPx.y)));
    const UINT modifiers         = static_cast<UINT>(sample.info.dwKeyStates) & (MK_SHIFT | MK_CONTROL);
    const LPARAM clientLp        = MAKELPARAM(static_cast<short>(clientPx.x), static_cast<short>(clientPx.y));

    ContactEvent event = ContactEvent::Move;
    switch (msg)
    {
        case WM_POINTERDOWN: event = ContactEvent::Down; break;
        case WM_POINTERUP: event = ContactEvent::Up; break;
        case WM_POINTERLEAVE: event = ContactEvent::Leave; break;
        case WM_POINTERENTER:
            // A touch enters just before it presses; a pen enters when it comes in range and hovers.
            if (sample.type == PT_TOUCH)
                return plan;
            break;
        default: break;
    }
    // Windows cancels a contact it judged accidental (a palm) or lost: its gesture ends as a capture loss, never a click.
    if (canceled && event != ContactEvent::Leave)
    {
        if (tracked)
            EndPointerContact(id);
        return plan;
    }
    const ContactRoute route = TrackPointerContact(plan.details, event, inContact, pointDip, true);
    if (! hostCall.IsAlive())
        return plan;
    PointerContacts* const table = _pointerContacts.get();
    tracked                      = route.tracked && table ? table->Find(ContactCaptureKey{id, route.generation}) : nullptr;
    plan.generation              = route.generation;
    // A leave ends the host's hover only when this contact gave it (a finished, secondary or rejected contact's leave changes
    // nothing for the others); it forgets a contact no longer pressed.
    if (event == ContactEvent::Leave)
    {
        if (tracked)
            FinishPointerContact(id, ContactEvent::Leave);
        if (table && table->hoverOwnerId == id)
        {
            table->hoverOwnerId = 0u;
            msg                 = WM_MOUSELEAVE;
            wp                  = 0u;
            lp                  = 0;
            plan.route          = PointerMessageRoute::Mouse;
        }
        return plan;
    }
    // A contact the host does not track (no press seen here, no room) and a rejected one reach no control.
    if (! tracked || route.role == ContactRole::Rejected)
    {
        if (tracked && event == ContactEvent::Up)
            FinishPointerContact(id, ContactEvent::Up);
        return plan;
    }
    Contact& contact = *tracked;
    // A hovering pen gives the host's hover when no primary contact is down and no capture is held; otherwise it hovers nothing.
    if (contact.phase == Contact::Phase::InRange)
    {
        if (event == ContactEvent::Move && ! inContact && ! _capturedControl && ! table->PressedPrimary(id))
        {
            table->hoverOwnerId = id;
            msg                 = WM_MOUSEMOVE;
            wp                  = modifiers;
            lp                  = clientLp;
            plan.route          = PointerMessageRoute::Mouse;
        }
        return plan;
    }
    if (contact.role == ContactRole::Secondary)
    {
        if (_framePacer && _framePacer->pointerMovePending)
        {
            FlushPendingPointerMove();
            if (! hostCall.IsAlive() || ! _pointerContacts || ! _pointerContacts->Find(ContactCaptureKey{id, route.generation}))
                return plan;
        }
        if (event == ContactEvent::Down || event == ContactEvent::Up || inContact)
            static_cast<void>(DispatchSecondaryContact(id, event, pointDip, modifiers));
        if (hostCall.IsAlive() && event == ContactEvent::Up)
            FinishPointerContact(id, ContactEvent::Up);
        return plan;
    }
    // Primary: the contact's message becomes the mouse message promotion would have produced, handled by the mouse path.
    plan.route          = PointerMessageRoute::Mouse;
    table->hoverOwnerId = id;
    switch (event)
    {
        case ContactEvent::Down:
            msg                 = contact.secondButton ? WM_RBUTTONDOWN : WM_LBUTTONDOWN;
            wp                  = Detail::ContactKeys(modifiers, true, contact.secondButton);
            lp                  = clientLp;
            contact.pressLp     = clientLp;
            contact.pressTimeMs = sample.info.dwTime;
            plan.recordPress    = true;
            break;
        case ContactEvent::Move:
            if (inContact && contact.phase == Contact::Phase::Pressed)
            {
                const float dx = pointDip.x - contact.pressDip.x;
                const float dy = pointDip.y - contact.pressDip.y;
                if (dx * dx + dy * dy > Detail::kPointerHoldSlopDip * Detail::kPointerHoldSlopDip)
                    contact.phase = Contact::Phase::Moved;
            }
            msg = WM_MOUSEMOVE;
            wp  = Detail::ContactKeys(modifiers, inContact, contact.secondButton);
            lp  = clientLp;
            break;
        case ContactEvent::Up:
        {
            // A long press: a touch held still from its press for the hold time, with no other press meanwhile and its press's
            // capture kept, ends as a secondary-button click at its press point (as Windows' press-and-hold promoted it).
            const bool captureKept =
                contact.pressCapture ? ! contact.pressCaptureLifetime.expired() && _capturedControl == contact.pressCapture : _capturedControl == nullptr;
            const bool longPress = contact.device == PointerDevice::Touch && contact.phase == Contact::Phase::Pressed && ! contact.secondButton &&
                                   static_cast<DWORD>(sample.info.dwTime - contact.pressTimeMs) >= Detail::kPointerHoldMs &&
                                   table->pressSerial == contact.pressSerial && captureKept &&
                                   // A press that is itself a held gesture (a Slider set at the press, a thumb or splitter
                                   // drag, a password reveal) ends as its ordinary release.
                                   ! HeldPressAccess::PressIsHeldGesture(_capturedControl);
            if (! longPress)
            {
                msg         = contact.secondButton ? WM_RBUTTONUP : WM_LBUTTONUP;
                wp          = Detail::ContactKeys(modifiers, false, contact.secondButton);
                lp          = clientLp;
                plan.finish = ContactEvent::Up;
                break;
            }
            const LPARAM pressLp = contact.pressLp;
            const ContactCaptureKey key{id, route.generation};
            if (_framePacer && _framePacer->pointerMovePending)
            {
                FlushPendingPointerMove();
                if (! hostCall.IsAlive())
                    return PointerMessagePlan{PointerMessageRoute::Consumed};
            }
            // The press's control loses its capture (no primary click); then the secondary button presses and releases.
            const ContactDispatch outerDispatch = std::exchange(_contactDispatch, ContactDispatch::Primary);
            CancelCapturedControlInteraction();
            if (! hostCall.IsAlive())
                return PointerMessagePlan{PointerMessageRoute::Consumed};
            _contactDispatch = outerDispatch;
            ClearPendingPointerDoubleClick();
            if (! _pointerContacts || ! _pointerContacts->Find(key))
            {
                plan.route = PointerMessageRoute::Consumed; // ended meanwhile: no click
                return plan;
            }
            msg                = WM_RBUTTONDOWN;
            wp                 = Detail::ContactKeys(modifiers, true, true);
            lp                 = pressLp;
            plan.longPressUp   = true;
            plan.longPressKeys = Detail::ContactKeys(modifiers, false, true);
            plan.longPressLp   = pressLp;
            plan.finish        = ContactEvent::Up;
            break;
        }
        case ContactEvent::Leave:
        case ContactEvent::Cancel: break; // handled above
    }
    return plan;
}

void ControlHost::FinishPrimaryContactMessage(HWND hwnd, const PointerMessagePlan& plan) noexcept
{
    const NativeHostCall hostCall(*this);
    const ContactCaptureKey key{plan.details.id, plan.generation};
    // The capture the primary press took, which its long press must still hold at the lift.
    if (plan.recordPress)
    {
        if (auto* const contact = _pointerContacts ? _pointerContacts->Find(key) : nullptr)
        {
            Control* const captured       = _capturedControl && IsControlInTree(_root.get(), _capturedControl) ? _capturedControl : nullptr;
            contact->pressCapture         = captured;
            contact->pressCaptureLifetime = captured ? captured->GetLifetimeToken() : std::weak_ptr<int>{};
        }
    }
    // A long press's secondary press was this message: its release follows at the same point, as the mouse path's own message.
    if (plan.longPressUp && _hwnd == hwnd && _pointerContacts && _pointerContacts->Find(key))
    {
        const ContactDispatch outerDispatch = std::exchange(_contactDispatch, ContactDispatch::PrimaryNext);
        bool ignored                        = false;
        static_cast<void>(HandleMessage(hwnd, WM_RBUTTONUP, plan.longPressKeys, plan.longPressLp, ignored));
        if (! hostCall.IsAlive())
            return;
        _contactDispatch = outerDispatch;
    }
    if (plan.finish)
        FinishPointerContact(plan.details.id, *plan.finish);
}

void ControlHost::UpdateModifierStateForKey(UINT virtualKey, bool keyDown, bool /*systemKey*/) noexcept
{
    UINT bit = 0u;
    switch (virtualKey)
    {
        case VK_SHIFT:
        case VK_LSHIFT:
        case VK_RSHIFT: bit = MK_SHIFT; break;
        case VK_CONTROL:
        case VK_LCONTROL:
        case VK_RCONTROL: bit = MK_CONTROL; break;
        case VK_MENU:
        case VK_LMENU:
        case VK_RMENU: bit = kModifierAlt; break;
        default: return;
    }

    if (keyDown)
    {
        _modifierState |= bit;
    }
    else
    {
        _modifierState &= ~bit;
    }
    if (bit == MK_CONTROL && _hoveredControl)
    {
        _supplementalTooltipModifiers    = (_supplementalTooltipModifiers & ~MK_CONTROL) | (_modifierState & MK_CONTROL);
        _supplementalTooltipNeedsResolve = true;
        OnTooltipScheduleChanged();
    }
}

D2D1_POINT_2F ControlHost::PointFromLParam(LPARAM lp) const noexcept
{
    return D2D1::Point2F(PixelsToDip(static_cast<float>(GET_X_LPARAM(lp))), PixelsToDip(static_cast<float>(GET_Y_LPARAM(lp))));
}

UINT ControlHost::GetModifierState() const noexcept
{
    return _modifierState;
}

ControlHost::FrameScheduleWake ControlHost::OnScheduledWake(uint64_t nowTickMs, bool* hostGone) noexcept
{
    // Held, not run: a hidden host keeps its requests and does not wake until it is shown (ResumeScheduleAfterShow). A deferred
    // geometry-only accessibility publication is not held: it publishes now, so a hidden host holds no wake for it (W8.2).
    if (HostPresentsNoFrame(*this))
        SettleAccessibilityGeometry(*this, nowTickMs, true);
    if (! _nativePresentationVisible || _nativeRedrawSuppressed)
    {
        _motionHostUnseen = true;
        DropPendingTooltipShowWhileHidden();
        SyncDispatcherSubscription({});
        return {};
    }
    if (_hwnd && ! IsHostWindowEffectivelyVisible(_hwnd))
    {
        // Its motion is held with it (W3.4): the first frame after the show catches it up.
        _motionHostUnseen = true;
        // The host's own window hidden or minimized: its show (WM_SHOWWINDOW, WM_SIZE, WM_WINDOWPOSCHANGED, WM_SETREDRAW
        // TRUE, WM_PAINT or the next change to the schedule) releases the latch, and nothing wakes meanwhile.
        if (IsIconic(_hwnd) || (GetWindowLongPtrW(_hwnd, GWL_STYLE) & WS_VISIBLE) == 0)
        {
            _animationSuspendedWhileHidden = true;
            RequireWholeFrame(WholeFrame::kShown);
            PaintExtentAccess::MarkFull(*this);
            CancelRecoveryRetry();
            DropPendingTooltipShowWhileHidden();
            TextLayoutCacheAccess::Release(*this); // hidden without WM_SHOWWINDOW (SWP_HIDEWINDOW) keeps no retained layout
            SyncDispatcherSubscription({});
            return {};
        }
        if (! std::exchange(_hiddenThroughAncestor, true))
        {
            RequireWholeFrame(WholeFrame::kShown);
            PaintExtentAccess::MarkFull(*this);
        }
        CancelRecoveryRetry();
        DropPendingTooltipShowWhileHidden();
        // Hidden through an ancestor (a minimized top-level, a hidden parent, a parent's redraw block): no message reached
        // this window, and it paints nothing until it shows again.
        TextLayoutCacheAccess::Release(*this);
        // Hidden only through an ancestor (a minimized top-level, a hidden parent, a parent's redraw block): this window
        // receives no message when the ancestor shows again, so the held schedule looks once a second (no Tick runs).
        const FrameScheduleWake probe = HasScheduledTicks()
                                            ? FrameScheduleWake{FrameScheduleWake::Kind::Deadline, SaturatingAddMs(nowTickMs, kHiddenAncestorProbeMs)}
                                            : FrameScheduleWake{};
        SyncDispatcherSubscription(probe);
        return probe;
    }
    // Visible again after a hide only an ancestor made: no message announced the show, so this wake resumes as a show does,
    // before anything is ticked (a focused caret is shown and restarts; held deadlines are counted).
    if (std::exchange(_hiddenThroughAncestor, false))
    {
        RearmCaret();
        CountHeldDeadlines();
        InvalidateFor(static_cast<uint8_t>(Detail::Trace::FrameReason::Visibility));
    }
    // A wake that runs ticks every due motion request at its time: nothing the host held is left for a frame to catch up.
    _motionHostUnseen = false;
    if (! RunScheduledTicks(nowTickMs))
    {
        if (hostGone)
            *hostGone = true;
        return {};
    }
    const FrameScheduleWake next = IsScheduleSuspended() ? FrameScheduleWake{} : GetFrameScheduleWake();
    if (_hwnd)
        SyncDispatcherSubscription(next);
    return next;
}

bool ControlHost::RunScheduledTicks(uint64_t nowTickMs) noexcept
{
    // One wake at a time: a wake started from inside a Tick (a test seam, a nested message loop) runs nothing.
    if (_tickWakeFrame)
        return true;
    const Failure::Scope failureScope;
    TickWakeFrame frame;
    _tickWakeFrame = &frame;
    // A host destroyed or detached during the wake abandons the frame and must not be touched again.
    const auto endWake                  = wil::scope_exit([this, &frame]() noexcept
    {
        if (! frame.abandoned)
            _tickWakeFrame = nullptr;
    });
    const uint64_t presentationRevision = _nativePresentationRevision;

    // W3.7: a pending pointer move is dispatched before any Tick (a paced frame already did; a deadline wake does it here), so
    // every Tick and the tooltip's resolution read the latest position.
    if (! _embedded && _framePacer && _framePacer->pointerMovePending)
    {
        FlushPendingPointerMove();
        if (frame.abandoned)
            return false;
    }

    // A tooltip's target is resolved again only when a change marked it (MarkTooltipTargetStale), a Ctrl change asked for
    // the supplemental one, or the supplemental tooltip's own deadline is due: a wake for anything else, or an embedded
    // advance while the tooltip only waits, walks nothing for it. A marked target is resolved as a pointer move at the
    // resting point would resolve it (hover pruning, the hovered control's OnMouseMove, the supplemental target), so a
    // control that sets its own tooltip (Grid, Tree, TabControl) recomputes it too; under capture only the supplemental
    // target is resolved, so nothing is sent to the captured control.
    const bool tooltipTargetStale = std::exchange(_tooltipTargetStale, false);
    if (tooltipTargetStale && ! _capturedControl)
    {
        ++Detail::Work().frame.tooltipTargetValidations;
        UpdateHover(_supplementalTooltipPointDip, _supplementalTooltipModifiers);
        if (frame.abandoned)
            return false;
    }
    else if (const auto tooltipDeadline = _tooltipLayer.GetPendingDeadline();
             tooltipTargetStale || _supplementalTooltipNeedsResolve ||
             (_supplementalTooltipControl && tooltipDeadline && tooltipDeadline->dueTickMs <= nowTickMs))
    {
        ++Detail::Work().frame.tooltipTargetValidations;
        ValidateSupplementalTooltipTarget();
        if (frame.abandoned)
            return false;
    }

    // A deferred geometry-only accessibility publication whose layout settled, or whose interval passed, becomes due (W8.2).
    SettleAccessibilityGeometry(*this, nowTickMs);

    // Unseen motion (W3.4): whether each motion request's control can be seen, tested again only when something that can
    // change it moved since the last test.
    static_cast<void>(RefreshMotionSeen(false));

    // Snapshot the due requests; a request made from now on (a Tick re-arming) lands in the schedule for a later wake.
    _tickDue.clear();
    std::erase_if(_tickRequests,
                  [this, nowTickMs](TickRequest& request) noexcept
    {
        // The token is checked before the address is used: a destroyed control is dropped unread.
        if (request.lifetime.expired() || request.control->GetHost() != this)
            return true;
        if (request.kind == TickRequestKind::Deadline && request.dueTickMs > nowTickMs)
            return false;
        // A hidden control keeps its request without being ticked; it is ticked when it is shown again.
        if (! IsControlTickable(*request.control))
        {
            request.motionHeld = request.motion;
            return false;
        }
        // Unseen motion waits for its control to be seen (the catch-up before the frame that shows it), or for the time it
        // settles, when one Tick lands it; a loop never settles.
        if (request.motion && request.motionHeld && (request.motionSettleTickMs == 0u || request.motionSettleTickMs > nowTickMs))
            return false;
        _tickDue.push_back(request);
        return true;
    });
    Detail::Work().frame.tickRequesters += _tickDue.size();
    const bool tree     = std::exchange(_tickTreeRequested, false);
    const bool discover = std::exchange(_tickTreeDiscovery, false);

    // Whatever this wake has not done when the host is hidden mid-wake waits, with the rest of the schedule, for its show.
    // The tooltip's deadline lives in its layer, so it waits there by itself.
    const auto holdRemaining = [&](size_t firstDue, bool treePending) noexcept
    {
        for (size_t index = firstDue; index < _tickDue.size(); ++index)
            RestoreTickRequest(_tickDue[index]);
        _tickTreeRequested = _tickTreeRequested || treePending;
        _tickTreeDiscovery = _tickTreeDiscovery || (treePending && discover);
        _tickDue.clear();
    };

    if (tree && _root)
    {
        ++(discover ? Detail::Work().frame.tickDiscoveryWalks : Detail::Work().frame.tickLegacyTreeWalks);
        ++Detail::Work().frame.treeVisitsTick;
        if (! TickTreeForSchedule(*_root, nowTickMs, frame, presentationRevision))
        {
            if (frame.abandoned)
                return false;
            holdRemaining(0u, true);
            return true;
        }
    }

    switch (TickDueSnapshot(nowTickMs, frame, presentationRevision))
    {
        case DueTicksOutcome::Abandoned: return false;
        case DueTicksOutcome::Interrupted: return true;
        case DueTicksOutcome::Done: break;
    }

    // W5.3: a transform or clip effect moved (in these ticks, or by a change since the last wake): content moved under a mouse
    // at rest, so its hover is resolved again there, once, as a move at that point would. Never while a button is down, a
    // control holds the capture, or a contact is pressed or hovers; a tick in which no such effect moved does nothing here.
    if (std::exchange(_effectHoverDue, false) && _restingMouse == RestingMouse::Free && ! _capturedControl && ! _mouseHeld &&
        ! (_pointerContacts && (_pointerContacts->hoverOwnerId != 0u || _pointerContacts->PressedPrimary())))
    {
        ++Detail::Work().frame.effectHoverUpdates;
        UpdateHover(_restingMousePointDip, _restingMouseModifiers);
        if (frame.abandoned)
            return false;
    }

    // W5.4: the tooltip picture's fade, before its deadline (a fade the deadline starts is first advanced by the next wake). One
    // advance per wake while it moves, counted apart from the deadlines, and none once it has landed. Its frame repaints the
    // picture's rectangle as a region, never the view: only the drawn opacity moved, which UI Automation does not read.
    if (_tooltipLayer.IsFading())
    {
        ++Detail::Work().frame.tooltipFadeTicks;
        const D2D1_RECT_F pictureDip = _tooltipLayer.AdvanceFade(*this, nowTickMs);
        if (pictureDip.right > pictureDip.left && pictureDip.bottom > pictureDip.top)
        {
            const AttestedInvalidation drawnOnly(this);
            if (Detail::PaintRegionsEnabled())
                PaintExtentAccess::AddDip(*this, pictureDip);
            else
                PaintExtentAccess::MarkFull(*this);
            RequestRegionFrame();
            if (frame.abandoned)
                return false;
        }
    }

    // The tooltip's deadline, read now rather than at the start of the wake: a Tick above may have dismissed, replaced or
    // re-armed it, and a deadline whose waiting mode has ended is gone with it. The layer is ticked only when it is due;
    // between its deadlines it is never ticked.
    if (const auto tooltipDeadline = _tooltipLayer.GetPendingDeadline(); tooltipDeadline && tooltipDeadline->dueTickMs <= nowTickMs)
    {
        ++Detail::Work().frame.tooltipDeadlineTicks;
        static_cast<void>(TryControlCallback([&] { static_cast<void>(_tooltipLayer.Tick(*this, nowTickMs)); }));
        if (frame.abandoned)
            return false;
    }
    // Tick's return value requests future ticks, not a repaint. Controls invalidate only when pixels change, including
    // their settling tick, just as they do in embedded hosting.
    return true;
}

bool ControlHost::TickTreeForSchedule(Control& control, uint64_t nowTickMs, const TickWakeFrame& frame, uint64_t presentationRevision) noexcept
{
    // The compatibility walk: every visible control once, each whose Tick returns true keeping a request of its own.
    // Panel and PageHost see the wake frame and leave their children to this walk.
    const std::weak_ptr<int> lifetime = control.GetLifetimeToken();
    bool again                        = false;
    // One Tick per control per wake: the walk's Tick stands for a due request of the same control.
    BlankDueControl(control);
    static_cast<void>(TryControlCallback([&] { again = RenderEffectsAccess::Tick(control, *this, nowTickMs); }));
    if (frame.abandoned || _nativePresentationRevision != presentationRevision)
        return false;
    if (lifetime.expired() || control.GetHost() != this)
        return true;
    // A library control states its own motion (W3.4): the walk keeps it tagged, so a held request stays held and a tree
    // installed by SetRoot is held from its first advance. Anything else keeps a plain request.
    if (again)
        RequestAfterTick(control, nowTickMs, nullptr);
    for (size_t childIndex = 0u; childIndex < control.GetLogicalChildCount(); ++childIndex)
    {
        Control* const child = const_cast<Control*>(static_cast<const Control&>(control).GetLogicalChild(childIndex));
        ++Detail::Work().frame.treeVisitsTick;
        if (! child || ! child->IsVisible())
            continue;
        if (! TickTreeForSchedule(*child, nowTickMs, frame, presentationRevision))
            return false;
        if (lifetime.expired() || control.GetHost() != this)
            return true;
    }
    return true;
}

// W2.4: the thread's shared native device stack, kept past its last native host while an EmbeddedHost is attached on the
// thread (Rendering_Win32Host.md, "Shared device stack"). Native-host state: the embedded host never uses it.
void NoteEmbeddedHostAttachedToThread(DWORD threadId) noexcept
{
    const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
    try
    {
        const auto [it, inserted] = GetSharedWindowHostGraphicsResourcesByThread().try_emplace(threadId);
        if (inserted)
            it->second.ownerThreadId = threadId;
        ++it->second.embeddedHostCount;
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    if (threadId == GetCurrentThreadId())
        NoteSharedDeviceStackThread();
}

void NoteEmbeddedHostDetachedFromThread(DWORD threadId) noexcept
{
    bool lastEmbeddedHost = false;
    {
        const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
        auto& resourcesByThread = GetSharedWindowHostGraphicsResourcesByThread();
        const auto it           = resourcesByThread.find(threadId);
        if (it == resourcesByThread.end() || it->second.embeddedHostCount == 0u)
            return;
        lastEmbeddedHost = --it->second.embeddedHostCount == 0u;
        // The last EmbeddedHost of a thread with no native host: the retained stack (if any) goes with it.
        if (lastEmbeddedHost && ! it->second.HasNativeUsers())
            resourcesByThread.erase(it);
    }
    // Nothing is kept any more: the idle deadline (armed only on the stack's own thread) has nothing to release.
    if (lastEmbeddedHost && threadId == GetCurrentThreadId())
        CancelSharedDeviceStackIdleRelease();
}

size_t RetainedSharedDeviceStacks(DWORD threadId) noexcept
{
    const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
    const auto& resourcesByThread = GetSharedWindowHostGraphicsResourcesByThread();
    const auto it                 = resourcesByThread.find(threadId);
    return it != resourcesByThread.end() && ! it->second.HasNativeUsers() && it->second.d3dDevice ? 1u : 0u;
}

void DropRetainedSharedDeviceStack(DWORD threadId) noexcept
{
    // The registry's drop and ReleaseRetainedNativeDeviceStack release now what the idle deadline would release later.
    if (threadId == GetCurrentThreadId())
        CancelSharedDeviceStackIdleRelease();
    const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
    auto& resourcesByThread = GetSharedWindowHostGraphicsResourcesByThread();
    if (const auto it = resourcesByThread.find(threadId); it != resourcesByThread.end() && ! it->second.HasNativeUsers())
    {
        ResetSharedWindowHostGraphicsResourcesLocked(it->second);
    }
}

bool ReleaseRetainedNativeDeviceStack() noexcept
{
    const DWORD thread = GetCurrentThreadId();
    if (RetainedSharedDeviceStacks(thread) == 0u)
    {
        // Nothing kept now (a native host uses the stack, or there is none): no idle deadline can be pending either.
        CancelSharedDeviceStackIdleRelease();
        return false;
    }
    DropRetainedSharedDeviceStack(thread);
    return true;
}

#if DXUI_ENABLE_DIAGNOSTICS
SharedDeviceStackIdleReleaseCounts GetSharedDeviceStackIdleReleaseCountsForTest() noexcept
{
    return t_sharedDeviceStackIdleCounts;
}

bool IsSharedDeviceStackIdleReleaseArmedForTest() noexcept
{
    return t_sharedDeviceStackIdleSubscription != 0u;
}

void SetSharedDeviceStackIdleTimeForTest(uint64_t idleMs) noexcept
{
    t_sharedDeviceStackIdleMsForTest = idleMs;
}

void SetSharedDeviceStackIdleReleaseHookForTest(void (*hook)(void*), void* context) noexcept
{
    t_sharedDeviceStackIdleHookForTest        = hook;
    t_sharedDeviceStackIdleHookContextForTest = context;
}
#endif

#if DXUI_ENABLE_DIAGNOSTICS
void SetUnseenVideoMemoryReleaseForTest(bool enabled) noexcept
{
    unseenVideoMemoryRelease = enabled;
}

void SetHiddenReleaseAtNextMessageForTest(bool atNextMessage) noexcept
{
    hiddenReleaseAtNextMessage = atNextMessage;
}
#endif

bool QueryNativeVideoMemory(NativeVideoMemory& memory) noexcept
{
    wil::com_ptr_nothrow<ID3D11Device> device;
    {
        const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
        const auto& resourcesByThread = GetSharedWindowHostGraphicsResourcesByThread();
        if (const auto it = resourcesByThread.find(GetCurrentThreadId()); it != resourcesByThread.end())
            device = it->second.d3dDevice;
    }
    wil::com_ptr_nothrow<IDXGIDevice> dxgi;
    wil::com_ptr_nothrow<IDXGIAdapter> adapter;
    wil::com_ptr_nothrow<IDXGIAdapter3> adapter3;
    if (! device || FAILED(device->QueryInterface(IID_PPV_ARGS(dxgi.addressof()))) || FAILED(dxgi->GetAdapter(adapter.addressof())) ||
        FAILED(adapter->QueryInterface(IID_PPV_ARGS(adapter3.addressof()))))
        return false;
    DXGI_ADAPTER_DESC1 description{};
    DXGI_QUERY_VIDEO_MEMORY_INFO local{};
    DXGI_QUERY_VIDEO_MEMORY_INFO nonLocal{};
    if (FAILED(adapter3->GetDesc1(&description)) || FAILED(adapter3->QueryVideoMemoryInfo(0u, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &local)) ||
        FAILED(adapter3->QueryVideoMemoryInfo(0u, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &nonLocal)))
        return false;
    memory.softwareAdapter     = (description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0u;
    memory.localUsageBytes     = local.CurrentUsage;
    memory.localBudgetBytes    = local.Budget;
    memory.nonLocalUsageBytes  = nonLocal.CurrentUsage;
    memory.nonLocalBudgetBytes = nonLocal.Budget;
    return true;
}

bool HasSharedDeviceStackForTest(DWORD threadId) noexcept
{
    const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
    const auto& resourcesByThread = GetSharedWindowHostGraphicsResourcesByThread();
    const auto it                 = resourcesByThread.find(threadId);
    return it != resourcesByThread.end() && it->second.d3dDevice != nullptr;
}

bool HasSharedDeviceBucketForTest(DWORD threadId) noexcept
{
    const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
    const auto& resourcesByThread = GetSharedWindowHostGraphicsResourcesByThread();
    return resourcesByThread.find(threadId) != resourcesByThread.end();
}

void MarkRetainedSharedDeviceStackLostForTest(DWORD threadId) noexcept
{
    const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
    auto& resourcesByThread = GetSharedWindowHostGraphicsResourcesByThread();
    if (const auto it = resourcesByThread.find(threadId); it != resourcesByThread.end())
        it->second.lostForTest = true;
}

ControlHost::DueTicksOutcome ControlHost::TickDueSnapshot(uint64_t nowTickMs, const TickWakeFrame& frame, uint64_t presentationRevision) noexcept
{
    for (size_t index = 0u; index < _tickDue.size(); ++index)
    {
        // Copy what the Tick needs: ForgetControl may blank this entry while the Tick runs.
        Control* const control            = _tickDue[index].control;
        const std::weak_ptr<int> lifetime = _tickDue[index].lifetime;
        if (! control || lifetime.expired() || control->GetHost() != this)
            continue;
        if (! IsControlTickable(*control))
        {
            // Hidden by an earlier Tick of this wake: held like any hidden control's request.
            TickRequest held = _tickDue[index];
            held.motionHeld  = held.motion;
            RestoreTickRequest(held);
            continue;
        }
        ++Detail::Work().frame.tickCalls;
        const bool motion = _tickDue[index].motion;
        bool again        = false;
        // W5.3: a control's render effects advance with its Tick.
        static_cast<void>(TryControlCallback([&] { again = RenderEffectsAccess::Tick(*control, *this, nowTickMs); }));
        if (frame.abandoned)
            return DueTicksOutcome::Abandoned;
        // Whatever the request was, true asks for the next frame, unless the control was cancelled, forgotten or moved
        // during its own Tick (its snapshot entry is blanked then). A motion request is put back with what the control now
        // states (W3.4): its next transition settle time, whether it loops; a Tick that asks for more with neither (a
        // final repaint) has landed, and that residue is held while unseen, never woken for, caught up when seen, and replaced
        // by the next transition's settle time.
        if (again && _tickDue[index].control == control && ! lifetime.expired() && control->GetHost() == this)
        {
            const bool held = motion && _tickDue[index].motionHeld;
            if (motion)
                RequestAfterTick(*control, nowTickMs, &held);
            else
                AddTickRequest(*control, TickRequestKind::Continuous, 0u);
        }
        if (frame.abandoned || _nativePresentationRevision != presentationRevision)
        {
            for (size_t remaining = index + 1u; remaining < _tickDue.size(); ++remaining)
                RestoreTickRequest(_tickDue[remaining]);
            _tickDue.clear();
            return frame.abandoned ? DueTicksOutcome::Abandoned : DueTicksOutcome::Interrupted;
        }
    }
    _tickDue.clear();
    return DueTicksOutcome::Done;
}

bool ControlHost::RefreshMotionSeen(bool collectShown, bool hostShown) noexcept
{
    bool anyMotion = false;
    for (const TickRequest& request : _tickRequests)
        anyMotion = anyMotion || request.motion;
    if (! anyMotion)
        return false;
    // Gated (W3.4): whether a control can be seen changes only with its bounds, visibility or parent (the interaction
    // revision), a scroll offset, page transition, size or scale (the hit revision), the tree or a declared reach (the paint
    // topology), or the view's size. Between such changes the last answers stand, so a frame tests nothing. A native host
    // shown again after it could not be seen tests every request once: the window's own visibility is in no revision.
    const MotionSeenSignature signature{_interactionRevision, _hitRevision, _paintTopologyRevision, _widthPx, _heightPx, true};
    const MotionSeenSignature& last = _motionSeenSignature;
    if (! hostShown && last.valid && last.interactionRevision == signature.interactionRevision && last.hitRevision == signature.hitRevision &&
        last.topologyRevision == signature.topologyRevision && last.widthPx == signature.widthPx && last.heightPx == signature.heightPx)
        return false;
    _motionSeenSignature = signature;
    ++Detail::Work().frame.motionSeenRefreshes;
    const uint64_t nowTickMs = hostShown ? GetAnimationTickMs() : 0u;
    bool collected           = false;
    for (TickRequest& request : _tickRequests)
    {
        if (! request.motion || request.lifetime.expired() || request.control->GetHost() != this)
            continue;
        const bool tickable = IsControlTickable(*request.control);
        const bool held     = ! (tickable && MotionScheduleAccess::IsSeen(*this, *request.control));
        if (held && ! request.motionHeld && tickable)
            ++Detail::Work().frame.tickHeldUnseen;
        // Held by the host (its window could not be seen): a due request its control lets be seen is shown again with the
        // window, as one its own control held is (a deadline not yet due waits for its wake).
        const bool heldByHost = hostShown && ! (request.kind == TickRequestKind::Deadline && request.dueTickMs > nowTickMs);
        if (! held && (request.motionHeld || heldByHost) && collectShown)
        {
            // Shown again by something other than its own change: ticked before the frame that shows it paints.
            request.motionHeld = false;
            _tickDue.push_back(request);
            request.control = nullptr; // taken into the snapshot; erased below
            collected       = true;
            continue;
        }
        request.motionHeld = held;
    }
    if (collected)
        std::erase_if(_tickRequests, [](const TickRequest& request) noexcept { return request.control == nullptr; });
    return true;
}

bool ControlHost::CatchUpShownMotion(bool* ticked) noexcept
{
    if (ticked)
        *ticked = false;
    // A frame painted from inside a wake (a Tick that renders) leaves the shown motion to the wake's own next turn.
    if (_tickWakeFrame || _detachInProgress.load(std::memory_order_acquire))
        return true;
    // A native host that presents no frame (hidden, minimized, its presentation off) holds its whole schedule, motion included:
    // a capture of it shows what it last ticked, and its first frame after the show catches up. Whether it is visible is read
    // now, never from a latch only a wake clears (W3.4: a host hidden through an ancestor is shown again without a
    // message, and the frame that shows it must still catch up).
    if (! _embedded && (! _hwnd || ! _nativePresentationVisible || ! IsHostWindowEffectivelyVisible(_hwnd) || ! Ui::AnimationDispatcher::TryGetInstance()))
        return true;
    // The first frame of a native host that could not be seen (minimized, hidden, hidden through an ancestor, presentation off)
    // shows every loop at the phase the clock gives it and every transition that ended meanwhile at its end: all its motion
    // was held with the window, so this frame ticks every due motion request it shows, before it paints.
    const Failure::Scope failureScope;
    const bool hostShown = std::exchange(_motionHostUnseen, false);
    _tickDue.clear();
    if (! RefreshMotionSeen(true, hostShown) || _tickDue.empty())
        return true;
    // The frame's time: the time the frame's own wake ticked at, or the clock a stamp outside a wake reads.
    const uint64_t nowTickMs = GetAnimationTickMs();
    // Each is a due request of this frame (W3.1's count of requesters), found shown again before it paints.
    Detail::Work().frame.tickCatchUps += _tickDue.size();
    Detail::Work().frame.tickRequesters += _tickDue.size();
    if (ticked)
        *ticked = true;
    {
        TickWakeFrame frame;
        _tickWakeFrame     = &frame;
        const auto outcome = TickDueSnapshot(nowTickMs, frame, _nativePresentationRevision);
        if (outcome == DueTicksOutcome::Abandoned || frame.abandoned)
            return false;
        _tickWakeFrame = nullptr;
    }
    // What the shown motion asks for next reaches the scheduler now: a native host arms its dispatcher or pacer for the next
    // frame. An embedded host tells its application from the preparation (EmbeddedHost::Prepare), never by an undeclared
    // invalidation.
    if (! _embedded)
        OnFrameScheduleChanged();
    return true;
}

void ControlHost::ReleaseTopLevelDxgiFactory() noexcept
{
    if (! _topLevelFactoryHwnd)
    {
        return;
    }
    wil::com_ptr_nothrow<IDXGIFactory2> retired;
    {
        const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
        if (_topLevelFactoryThreadId != 0u)
        {
            auto& resourcesByThread = GetSharedWindowHostGraphicsResourcesByThread();
            if (const auto threadIt = resourcesByThread.find(_topLevelFactoryThreadId);
                threadIt != resourcesByThread.end() && _topLevelFactoryGeneration == threadIt->second.generation)
            {
                auto& map = threadIt->second.topLevelDxgiFactories;
                if (const auto it = map.find(_topLevelFactoryHwnd); it != map.end())
                {
                    if (it->second.refCount > 1u)
                    {
                        --it->second.refCount;
                    }
                    else
                    {
                        retired = std::move(it->second.factory);
                        map.erase(it);
                    }
                }
            }
        }
        _topLevelFactoryHwnd       = nullptr;
        _topLevelFactoryGeneration = 0u;
        _topLevelFactoryThreadId   = 0u;
    }
    retired.reset();
}

IDXGISwapChain1* WindowHostFactoryAccess::SwapChain(const ControlHost& host) noexcept
{
    return host._swapChain.get();
}

IDXGIFactory2* WindowHostFactoryAccess::TopLevelFactoryForCurrentThread(HWND topLevelHwnd) noexcept
{
    const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
    const auto& resourcesByThread = GetSharedWindowHostGraphicsResourcesByThread();
    const auto threadIt           = resourcesByThread.find(GetCurrentThreadId());
    if (threadIt == resourcesByThread.end())
    {
        return nullptr;
    }
    const auto it = threadIt->second.topLevelDxgiFactories.find(topLevelHwnd);
    return it != threadIt->second.topLevelDxgiFactories.end() ? it->second.factory.get() : nullptr;
}

HWND WindowHostFactoryAccess::TopLevelFactoryHwnd(const ControlHost& host) noexcept
{
    return host._topLevelFactoryHwnd;
}

size_t WindowHostFactoryAccess::TopLevelFactoryCountForCurrentThread() noexcept
{
    const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
    const auto& resourcesByThread = GetSharedWindowHostGraphicsResourcesByThread();
    const auto it                 = resourcesByThread.find(GetCurrentThreadId());
    return it != resourcesByThread.end() ? it->second.topLevelDxgiFactories.size() : 0u;
}

uint32_t WindowHostFactoryAccess::TopLevelFactoryRefCountForCurrentThread(HWND topLevelHwnd) noexcept
{
    const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
    const auto& resourcesByThread = GetSharedWindowHostGraphicsResourcesByThread();
    const auto threadIt           = resourcesByThread.find(GetCurrentThreadId());
    if (threadIt == resourcesByThread.end())
    {
        return 0u;
    }
    const auto it = threadIt->second.topLevelDxgiFactories.find(topLevelHwnd);
    return it != threadIt->second.topLevelDxgiFactories.end() ? it->second.refCount : 0u;
}

uint32_t WindowHostFactoryAccess::TopLevelFactoryAssociationAttemptsForCurrentThread(HWND topLevelHwnd) noexcept
{
    const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
    const auto& resourcesByThread = GetSharedWindowHostGraphicsResourcesByThread();
    const auto threadIt           = resourcesByThread.find(GetCurrentThreadId());
    if (threadIt == resourcesByThread.end())
    {
        return 0u;
    }
    const auto it = threadIt->second.topLevelDxgiFactories.find(topLevelHwnd);
    return it != threadIt->second.topLevelDxgiFactories.end() ? it->second.associationAttempts : 0u;
}

bool WindowHostFactoryAccess::TopLevelFactoryAssociatedForCurrentThread(HWND topLevelHwnd) noexcept
{
    const std::scoped_lock lock(GetSharedWindowHostGraphicsResourcesMutex());
    const auto& resourcesByThread = GetSharedWindowHostGraphicsResourcesByThread();
    const auto threadIt           = resourcesByThread.find(GetCurrentThreadId());
    if (threadIt == resourcesByThread.end())
    {
        return false;
    }
    const auto it = threadIt->second.topLevelDxgiFactories.find(topLevelHwnd);
    return it != threadIt->second.topLevelDxgiFactories.end() && it->second.associated;
}
} // namespace DxUi
