#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls.Tests.TextStoreComposition.h"
#include "Controls/DxUi.Internal.h"
#include "Controls/TextStoreTarget.h"
#include "GraphicsFixture.h"
#include "Support.Tests.FatalChildren.h"
#include "Support/WindowMessages.h"
#include <DxUi/Embedded.h>
#include <DxUi/Failure.h>
#include <thread>

#include <array>
#include <atomic>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include <msctf.h>
#include <olectl.h>
#include <textstor.h>

namespace
{
thread_local unsigned nativeTextFatalCase{};
// Distinct observable code preserves each origin under identical-code folding;
// this marker is evidence only and is not synchronization.
std::atomic<unsigned> nativeTextOriginMarker{};
[[noreturn]] __declspec(noinline) void NativeTextCallbackFailureOrigin(const std::runtime_error& error)
{
    nativeTextOriginMarker.store(102u, std::memory_order_relaxed);
    throw error;
}
[[noreturn]] void RaiseNativeTextCallbackFailure()
{
    const std::runtime_error error("isolated native text callback failure");
    NativeTextCallbackFailureOrigin(error);
}
[[noreturn]] __declspec(noinline) void NativeTextAllocationFailureOrigin()
{
    nativeTextOriginMarker.store(103u, std::memory_order_relaxed);
    throw std::bad_alloc{};
}

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class ReentrantExportTextField final : public DxUi::TextField
{
public:
    using DxUi::TextField::TextField;

    mutable std::function<void()> onExport;

    bool ExportTextInputState(DxUi::TextInputState& outState) const override
    {
        const bool exported            = DxUi::TextField::ExportTextInputState(outState);
        std::function<void()> callback = std::move(onExport);
        if (callback)
            callback();
        return exported;
    }
};
#pragma warning(pop)

class ScopedActivatingTestWindows final
{
public:
    ScopedActivatingTestWindows() noexcept : _previous(DxUiTestWindowsCanActivateFlag())
    {
        SetDxUiTestWindowsCanActivate(true);
    }

    ~ScopedActivatingTestWindows()
    {
        SetDxUiTestWindowsCanActivate(_previous);
    }

    ScopedActivatingTestWindows(const ScopedActivatingTestWindows&)            = delete;
    ScopedActivatingTestWindows& operator=(const ScopedActivatingTestWindows&) = delete;
    ScopedActivatingTestWindows(ScopedActivatingTestWindows&&)                 = delete;
    ScopedActivatingTestWindows& operator=(ScopedActivatingTestWindows&&)      = delete;

private:
    bool _previous;
};

class NativeTextStoreTestSink final : public ITextStoreACPSink
{
public:
    NativeTextStoreTestSink()                                          = default;
    NativeTextStoreTestSink(const NativeTextStoreTestSink&)            = delete;
    NativeTextStoreTestSink& operator=(const NativeTextStoreTestSink&) = delete;
    NativeTextStoreTestSink(NativeTextStoreTestSink&&)                 = delete;
    NativeTextStoreTestSink& operator=(NativeTextStoreTestSink&&)      = delete;

    std::function<HRESULT(DWORD)> onLockGranted;
    std::function<HRESULT(const TS_TEXTCHANGE*)> onTextChange;
    std::function<HRESULT(TsLayoutCode, TsViewCookie)> onLayoutChange;
    DWORD lastLockFlags                = 0u;
    uint32_t textChangeCount           = 0u;
    uint32_t selectionChangeCount      = 0u;
    uint32_t layoutChangeCount         = 0u;
    uint32_t statusChangeCount         = 0u;
    DWORD lastStatusFlags              = 0u;
    uint32_t editTransactionStartCount = 0u;
    uint32_t editTransactionEndCount   = 0u;
    uint32_t editTransactionDepth      = 0u;
    TS_TEXTCHANGE lastTextChange{};

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) noexcept override
    {
        if (! ppvObject)
        {
            return E_POINTER;
        }

        *ppvObject = nullptr;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(ITextStoreACPSink))
        {
            *ppvObject = static_cast<ITextStoreACPSink*>(this);
            AddRef();
            return S_OK;
        }

        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() noexcept override
    {
        return _referenceCount.fetch_add(1u, std::memory_order_relaxed) + 1u;
    }

    ULONG STDMETHODCALLTYPE Release() noexcept override
    {
        return _referenceCount.fetch_sub(1u, std::memory_order_acq_rel) - 1u;
    }

    HRESULT STDMETHODCALLTYPE OnTextChange(DWORD /*dwFlags*/, const TS_TEXTCHANGE* pChange) noexcept override
    {
        ++textChangeCount;
        if (pChange)
        {
            lastTextChange = *pChange;
        }
        return onTextChange ? onTextChange(pChange) : S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnSelectionChange() noexcept override
    {
        ++selectionChangeCount;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnLayoutChange(TsLayoutCode lcode, TsViewCookie vcView) noexcept override
    {
        ++layoutChangeCount;
        return onLayoutChange ? onLayoutChange(lcode, vcView) : S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnStatusChange(DWORD dwFlags) noexcept override
    {
        ++statusChangeCount;
        lastStatusFlags = dwFlags;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnAttrsChange(LONG /*acpStart*/, LONG /*acpEnd*/, ULONG /*cAttrs*/, const TS_ATTRID* /*paAttrs*/) noexcept override
    {
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnLockGranted(DWORD dwLockFlags) noexcept override
    {
        lastLockFlags = dwLockFlags;
        return onLockGranted ? onLockGranted(dwLockFlags) : S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnStartEditTransaction() noexcept override
    {
        ++editTransactionStartCount;
        ++editTransactionDepth;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnEndEditTransaction() noexcept override
    {
        ++editTransactionEndCount;
        if (editTransactionDepth > 0u)
        {
            --editTransactionDepth;
        }
        return S_OK;
    }

private:
    std::atomic<ULONG> _referenceCount{1u};
};

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class ReentrantNativeTextInputThreadMgrSink final : public ITfThreadMgrEventSink
{
public:
    std::function<void()> onPushContext;
    std::function<void()> onPopContext;
    std::function<void()> onSetFocus;
    bool pushCallbackEnabled = true;
    bool popCallbackEnabled  = true;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) noexcept override
    {
        if (! ppvObject)
            return E_POINTER;
        *ppvObject = nullptr;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(ITfThreadMgrEventSink))
        {
            *ppvObject = static_cast<ITfThreadMgrEventSink*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() noexcept override
    {
        return _referenceCount.fetch_add(1u, std::memory_order_relaxed) + 1u;
    }

    ULONG STDMETHODCALLTYPE Release() noexcept override
    {
        return _referenceCount.fetch_sub(1u, std::memory_order_acq_rel) - 1u;
    }

    HRESULT STDMETHODCALLTYPE OnInitDocumentMgr(ITfDocumentMgr* /*documentMgr*/) noexcept override
    {
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnUninitDocumentMgr(ITfDocumentMgr* /*documentMgr*/) noexcept override
    {
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnSetFocus(ITfDocumentMgr* /*focusDocumentMgr*/, ITfDocumentMgr* /*previousFocusDocumentMgr*/) noexcept override
    {
        if (! onSetFocus)
            return S_OK;
        try
        {
            const DxUi::Failure::Scope failureScope;
            onSetFocus();
            return S_OK;
        }
        catch (const std::exception&)
        {
            DxUi::Failure::FailUnexpected();
        }
    }

    HRESULT STDMETHODCALLTYPE OnPushContext(ITfContext* /*context*/) noexcept override
    {
        if (! pushCallbackEnabled || ! onPushContext)
            return S_OK;
        try
        {
            const DxUi::Failure::Scope failureScope;
            onPushContext();
            return S_OK;
        }
        catch (const std::exception&)
        {
            DxUi::Failure::FailUnexpected();
        }
    }

    HRESULT STDMETHODCALLTYPE OnPopContext(ITfContext* /*context*/) noexcept override
    {
        if (! popCallbackEnabled || ! onPopContext)
            return S_OK;
        try
        {
            const DxUi::Failure::Scope failureScope;
            onPopContext();
            return S_OK;
        }
        catch (const std::exception&)
        {
            DxUi::Failure::FailUnexpected();
        }
    }

private:
    std::atomic<ULONG> _referenceCount{1u};
};
#pragma warning(pop)

class ScopedNativeTextInputThreadMgrSink final
{
public:
    ScopedNativeTextInputThreadMgrSink(DxUi::ControlHost& host, DWORD cookie) noexcept : _host(&host), _cookie(cookie)
    {
    }
    ~ScopedNativeTextInputThreadMgrSink()
    {
        static_cast<void>(Unadvise());
    }
    ScopedNativeTextInputThreadMgrSink(const ScopedNativeTextInputThreadMgrSink&)            = delete;
    ScopedNativeTextInputThreadMgrSink& operator=(const ScopedNativeTextInputThreadMgrSink&) = delete;

    [[nodiscard]] HRESULT Unadvise() noexcept
    {
        if (! _host)
            return S_FALSE;
        DxUi::ControlHost* host = std::exchange(_host, nullptr);
        return host->DebugUnadviseNativeTextInputThreadMgrEventSinkForTest(_cookie);
    }

private:
    DxUi::ControlHost* _host;
    DWORD _cookie;
};

#include "Controls.Tests.ClipboardTransport.h"

void SendNativeKey(HWND hwnd, UINT virtualKey)
{
    static_cast<void>(SendMessageW(hwnd, WM_KEYDOWN, static_cast<WPARAM>(virtualKey), 0));
    static_cast<void>(SendMessageW(hwnd, WM_KEYUP, static_cast<WPARAM>(virtualKey), 0));
}

void SendNativeCtrlKey(HWND hwnd, UINT virtualKey)
{
    static_cast<void>(SendMessageW(hwnd, WM_KEYDOWN, VK_CONTROL, 0));
    SendNativeKey(hwnd, virtualKey);
    static_cast<void>(SendMessageW(hwnd, WM_KEYUP, VK_CONTROL, 0));
}

void SendNativeShiftKey(HWND hwnd, UINT virtualKey)
{
    static_cast<void>(SendMessageW(hwnd, WM_KEYDOWN, VK_SHIFT, 0));
    SendNativeKey(hwnd, virtualKey);
    static_cast<void>(SendMessageW(hwnd, WM_KEYUP, VK_SHIFT, 0));
}

void SendNativeAltKey(HWND hwnd, UINT virtualKey)
{
    static_cast<void>(SendMessageW(hwnd, WM_SYSKEYDOWN, static_cast<WPARAM>(virtualKey), 0));
    static_cast<void>(SendMessageW(hwnd, WM_SYSKEYUP, static_cast<WPARAM>(virtualKey), 0));
}

void SendNativeClick(HWND hwnd, POINT point)
{
    const LPARAM lp = MAKELPARAM(point.x, point.y);
    static_cast<void>(SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, lp));
    static_cast<void>(SendMessageW(hwnd, WM_LBUTTONUP, 0, lp));
}

[[nodiscard]] POINT DipPointToScreenPoint(AttachedHostWindow& window, D2D1_POINT_2F pointDip)
{
    POINT point{static_cast<LONG>(std::lround(window.Host().DipsToPixels(pointDip.x))), static_cast<LONG>(std::lround(window.Host().DipsToPixels(pointDip.y)))};
    MapWindowPoints(window.Hwnd(), nullptr, &point, 1);
    return point;
}

[[nodiscard]] RECT DipRectToScreenRect(AttachedHostWindow& window, const D2D1_RECT_F& rectDip)
{
    POINT points[2]{
        {static_cast<LONG>(std::lround(window.Host().DipsToPixels(rectDip.left))), static_cast<LONG>(std::lround(window.Host().DipsToPixels(rectDip.top)))},
        {static_cast<LONG>(std::lround(window.Host().DipsToPixels(rectDip.right))),
         static_cast<LONG>(std::lround(window.Host().DipsToPixels(rectDip.bottom)))}};
    MapWindowPoints(window.Hwnd(), nullptr, points, 2);
    return RECT{points[0].x, points[0].y, points[1].x, points[1].y};
}

[[nodiscard]] RECT DipRectToClientRect(AttachedHostWindow& window, const D2D1_RECT_F& rectDip)
{
    RECT rect = DipRectToScreenRect(window, rectDip);
    MapWindowPoints(nullptr, window.Hwnd(), reinterpret_cast<POINT*>(&rect), 2);
    return rect;
}

[[nodiscard]] POINT GetNativeTextClientPointForCaretIndex(AttachedHostWindow& window, DxUi::TextField& field, size_t caretIndex, const char* context)
{
    field.SetSelectionRange(caretIndex, caretIndex);
    window.Host().SyncTextInput(&field);

    D2D1_RECT_F caretRectDip{};
    RECT caretRectScreenPx{};
    Require(window.Host().DebugGetNativeTextInputCaretRect(caretRectDip, caretRectScreenPx), context);
    MapWindowPoints(nullptr, window.Hwnd(), reinterpret_cast<POINT*>(&caretRectScreenPx), 2);
    return POINT{caretRectScreenPx.left + 2, (caretRectScreenPx.top + caretRectScreenPx.bottom) / 2};
}

struct DirectWritePointerProbe
{
    D2D1_POINT_2F pointDip{};
    size_t expectedCaretIndex = 0u;
};

using DirectWritePointerSpan = std::pair<size_t, size_t>;

[[nodiscard]] float DirectWriteCaretOffsetDip(IDWriteTextLayout* layout, size_t textSize, size_t caretIndex, const char* context)
{
    Require(layout != nullptr, context);
    const size_t clampedCaret = (std::min)(caretIndex, textSize);
    float x                   = 0.0f;
    float y                   = 0.0f;
    DWRITE_HIT_TEST_METRICS positionMetrics{};
    const UINT32 textPosition = static_cast<UINT32>(clampedCaret == 0u ? 0u : clampedCaret - 1u);
    const BOOL trailingHit    = clampedCaret == 0u ? FALSE : TRUE;
    RequireSucceeded(layout->HitTestTextPosition(textPosition, trailingHit, &x, &y, &positionMetrics), context);
    return x;
}

[[nodiscard]] DirectWritePointerProbe CreateDirectWritePointerProbeForTextSpan(DxUi::WindowHost& host,
                                                                               std::wstring_view text,
                                                                               const D2D1_RECT_F& textRect,
                                                                               DxUi::FlowDirection flowDirection,
                                                                               size_t spanStart,
                                                                               size_t spanEnd,
                                                                               const char* context)
{
    using namespace DxUi;

    Require(spanStart < spanEnd && spanEnd <= text.size(), context);
    IDWriteFactory* factory = host.GetWriteFactory();
    Require(factory != nullptr, context);
    const DWRITE_READING_DIRECTION readingDirection = ResolveReadingDirection(flowDirection);
    IDWriteTextFormat* format = host.GetTextFormat(FontRole::Body, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, readingDirection);
    Require(format != nullptr, context);

    const float layoutWidthDip  = std::max(1.0f, textRect.right - textRect.left);
    const float layoutHeightDip = std::max(1.0f, textRect.bottom - textRect.top);
    wil::com_ptr<IDWriteTextLayout> layout;
    RequireSucceeded(factory->CreateTextLayout(text.data(), static_cast<UINT32>(text.size()), format, layoutWidthDip, layoutHeightDip, layout.addressof()),
                     context);
    Require(layout != nullptr, context);

    const float spanStartX              = DirectWriteCaretOffsetDip(layout.get(), text.size(), spanStart, context);
    const float spanEndX                = DirectWriteCaretOffsetDip(layout.get(), text.size(), spanEnd, context);
    const float localX                  = std::clamp((spanStartX + spanEndX) * 0.5f, 0.0f, std::max(0.0f, layoutWidthDip - 1.0f));
    const float localY                  = layoutHeightDip * 0.5f;
    const D2D1_POINT_2F clickedPointDip = D2D1::Point2F(host.PixelsToDip(static_cast<float>(std::round(host.DipsToPixels(textRect.left + localX)))),
                                                        host.PixelsToDip(static_cast<float>(std::round(host.DipsToPixels(textRect.top + localY)))));
    const float clickedLocalX           = std::clamp(clickedPointDip.x - textRect.left, 0.0f, std::max(0.0f, layoutWidthDip - 1.0f));
    const float clickedLocalY           = std::clamp(clickedPointDip.y - textRect.top, 0.0f, std::max(1.0f, layoutHeightDip) - 1.0f);
    BOOL isTrailingHit                  = FALSE;
    BOOL isInside                       = FALSE;
    DWRITE_HIT_TEST_METRICS pointMetrics{};
    RequireSucceeded(layout->HitTestPoint(clickedLocalX, clickedLocalY, &isTrailingHit, &isInside, &pointMetrics), context);
    Require(isInside != FALSE, context);

    const size_t expectedIndex =
        SnapCaretIndexToTextElementBoundary(text, static_cast<size_t>(pointMetrics.textPosition) + (isTrailingHit ? pointMetrics.length : 0u));
    return DirectWritePointerProbe{clickedPointDip, expectedIndex};
}

void VerifyNativeTextInputPointerScenarioMatchesDirectWrite(std::wstring_view text,
                                                            DxUi::FlowDirection flowDirection,
                                                            const std::array<DirectWritePointerSpan, 3u>& spans,
                                                            const char* context)
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root = std::make_unique<Panel>();
    root->SetFlowDirection(flowDirection);
    auto* field = root->AddChild<TextField>(std::wstring(text));
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 340.0f, 28.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    Require(FindTextInputBridgeEdit(window.Hwnd()) == nullptr, context);
    Require(window.Host().GetTextInputHwnd() == window.Hwnd(), context);

    TextFieldDebugSingleLinePaintState paint{};
    Require(field->DebugGetSingleLinePaintState(window.Host(), paint), context);

    std::array<DirectWritePointerProbe, 3u> probes{
        CreateDirectWritePointerProbeForTextSpan(window.Host(), text, paint.textRect, flowDirection, spans[0].first, spans[0].second, context),
        CreateDirectWritePointerProbeForTextSpan(window.Host(), text, paint.textRect, flowDirection, spans[1].first, spans[1].second, context),
        CreateDirectWritePointerProbeForTextSpan(window.Host(), text, paint.textRect, flowDirection, spans[2].first, spans[2].second, context),
    };
    std::sort(probes.begin(), probes.end(), [](const DirectWritePointerProbe& lhs, const DirectWritePointerProbe& rhs) noexcept {
        return lhs.pointDip.x < rhs.pointDip.x;
    });
    Require(probes[0].pointDip.x < probes[1].pointDip.x && probes[1].pointDip.x < probes[2].pointDip.x, context);

    for (size_t probeIndex = 0u; probeIndex < probes.size(); ++probeIndex)
    {
        const DirectWritePointerProbe& probe = probes[probeIndex];
        const POINT clickPoint{static_cast<LONG>(std::lround(window.Host().DipsToPixels(probe.pointDip.x))),
                               static_cast<LONG>(std::lround(window.Host().DipsToPixels(probe.pointDip.y)))};
        SendNativeClick(window.Hwnd(), clickPoint);

        NativeTextInputState state{};
        Require(window.Host().TryReadNativeTextInputState(field, state), context);
        Require(state.selectionAnchorIndex.value_or(state.caretIndex) == state.caretIndex, context);
        static_cast<void>(probeIndex);
        Require(state.caretIndex == probe.expectedCaretIndex, context);
    }
}

void RequireNativeTextSelection(DxUi::WindowHost& host, DxUi::TextField& field, size_t expectedStart, size_t expectedEnd, const char* context)
{
    const std::optional<std::pair<size_t, size_t>> selection = field.GetSelectionRange();
    Require(selection.has_value(), context);
    Require(selection.value().first == expectedStart && selection.value().second == expectedEnd, context);

    DxUi::NativeTextInputState state{};
    Require(host.TryReadNativeTextInputState(&field, state), context);
    Require(state.selectionAnchorIndex.has_value(), context);
    const size_t stateSelectionStart = (std::min)(state.selectionAnchorIndex.value(), state.caretIndex);
    const size_t stateSelectionEnd   = (std::max)(state.selectionAnchorIndex.value(), state.caretIndex);
    Require(stateSelectionStart == expectedStart && stateSelectionEnd == expectedEnd, context);
}

[[nodiscard]] std::wstring MakeWomanTechnologistTextElement()
{
    std::wstring text;
    text.push_back(static_cast<wchar_t>(0xD83D));
    text.push_back(static_cast<wchar_t>(0xDC69));
    text.push_back(static_cast<wchar_t>(0x200D));
    text.push_back(static_cast<wchar_t>(0xD83D));
    text.push_back(static_cast<wchar_t>(0xDCBB));
    return text;
}

[[nodiscard]] std::wstring MakeGrinningFaceTextElement()
{
    std::wstring text;
    text.push_back(static_cast<wchar_t>(0xD83D));
    text.push_back(static_cast<wchar_t>(0xDE00));
    return text;
}

[[nodiscard]] std::wstring MakeRainbowFlagTextElement()
{
    std::wstring text;
    text.push_back(static_cast<wchar_t>(0xD83C));
    text.push_back(static_cast<wchar_t>(0xDFF3));
    text.push_back(static_cast<wchar_t>(0xFE0F));
    text.push_back(static_cast<wchar_t>(0x200D));
    text.push_back(static_cast<wchar_t>(0xD83C));
    text.push_back(static_cast<wchar_t>(0xDF08));
    return text;
}

[[nodiscard]] std::wstring MakeUsFlagTextElement()
{
    std::wstring text;
    text.push_back(static_cast<wchar_t>(0xD83C));
    text.push_back(static_cast<wchar_t>(0xDDFA));
    text.push_back(static_cast<wchar_t>(0xD83C));
    text.push_back(static_cast<wchar_t>(0xDDF8));
    return text;
}

[[nodiscard]] std::wstring MakeHeartVariationTextElement()
{
    std::wstring text;
    text.push_back(static_cast<wchar_t>(0x2764));
    text.push_back(static_cast<wchar_t>(0xFE0F));
    return text;
}

[[nodiscard]] std::wstring MakeThumbsUpMediumSkinToneTextElement()
{
    std::wstring text;
    text.push_back(static_cast<wchar_t>(0xD83D));
    text.push_back(static_cast<wchar_t>(0xDC4D));
    text.push_back(static_cast<wchar_t>(0xD83C));
    text.push_back(static_cast<wchar_t>(0xDFFD));
    return text;
}

void TestWindowHostDefaultsToNativeTextInputBackend()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    Require(window.Host().GetTextInputBackend() == TextInputBackend::Native, "window host defaults to native text input backend");
    Require(! window.Host().DebugHasActiveNativeTextInputSession(), "native text input session is inactive by default");
}

void TestNativeTextInputBackendFocusesHostWithoutBridgeChild()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha");
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 220.0f, 44.0f));

    window.Host().SetRoot(std::move(root));
    if (! TryFocusDxUiTestWindow(window.Hwnd()))
    {
        SkipDxUiTest("native text input requires an interactive desktop for host focus assertions");
        return;
    }
    // Another application taking the foreground while the window pumps releases the native session: repeat until none does.
    const auto focusField = [&]
    {
        window.Host().SetFocusControl(field);
        window.PumpMessages();
    };
    if (! ForegroundHeldOrSkip(RunWhileForegroundHeld(window, focusField), "native text input host focus assertions"))
        return;

    Require(window.Host().GetTextInputBackend() == TextInputBackend::Native, "window host keeps the native backend after text focus");
    Require(window.Host().GetFocusControl() == field, "native text input keeps retained focus on the text field");
    Require(GetFocus() == window.Hwnd(), "native text input focuses the host hwnd instead of a child bridge");
    Require(FindTextInputBridgeEdit(window.Hwnd()) == nullptr, "native text input does not create a hidden bridge child window");
    Require(window.Host().GetTextInputHwnd() == window.Hwnd(), "native text input reports the host hwnd as its active input hwnd");
    Require(window.Host().DebugHasActiveNativeTextInputSession(), "native text input session is active while the text field is focused");
}

void TestNativeTextInputBackendActivatesTsfDocumentOnFocus()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta");
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 260.0f, 44.0f));

    window.Host().SetRoot(std::move(root));
    // Another application taking the foreground while the window pumps releases the TSF document, as designed: repeat the
    // focus until a run keeps the foreground, then make the assertions on that run.
    NativeTextInputEventCounters beforeCounters{};
    NativeTextInputEventCounters counters{};
    const auto focusField = [&]
    {
        window.Host().SetFocusControl(nullptr);
        beforeCounters = window.Host().DebugGetNativeTextInputEventCounters();
        window.Host().SetFocusControl(field);
        window.PumpMessages();
        counters = window.Host().DebugGetNativeTextInputEventCounters();
    };
    if (! ForegroundHeldOrSkip(RunWhileForegroundHeld(window, focusField), "native text input TSF document assertions"))
        return;

    Require(counters.tsfActivationAttemptCount > beforeCounters.tsfActivationAttemptCount,
            "native text input attempts TSF document activation when a text field gains focus");
    Require(counters.tsfActivationSuccessCount > beforeCounters.tsfActivationSuccessCount,
            "native text input activates a TSF document manager/context for the focused field");
    Require(window.Host().DebugHasActiveNativeTextInputTsfDocument(), "native text input keeps a TSF document/context alive while the field is focused");

    window.Host().SetFocusControl(nullptr);
    Require(! window.Host().DebugHasActiveNativeTextInputTsfDocument(), "native text input releases the TSF document/context when focus leaves the field");
    Require(window.Host().DebugGetNativeTextInputEventCounters().tsfDeactivationCount > counters.tsfDeactivationCount,
            "native text input counts TSF document deactivation when focus leaves the field");
}

void TestNativeTextInputHostFocusTransferPreservesNestedTsfActivation()
{
    using namespace DxUi;
    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"nested native focus");
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 260.0f, 44.0f));
    window.Host().SetRoot(std::move(root));
    if (! TryActivateDxUiTestWindow(window.Hwnd()))
    {
        SkipDxUiTest("native focus-transfer reentrancy requires an interactive desktop");
        return;
    }
    NativeTextInputEventCounters before{};
    NativeTextInputEventCounters after{};
    bool documentStayedActive         = false;
    bool sessionStayedActive          = false;
    bool retainedAndNativeFocusStayed = false;
    const auto run                    = [&]
    {
        window.Host().SetFocusControl(nullptr);
        // Keep the foreground while removing keyboard focus. SetFocusControl below
        // must transfer it and synchronously re-enter activation through WM_SETFOCUS.
        static_cast<void>(SetFocus(nullptr));
        before = window.Host().DebugGetNativeTextInputEventCounters();
        window.Host().SetFocusControl(field);
        window.PumpMessages();
        after                        = window.Host().DebugGetNativeTextInputEventCounters();
        documentStayedActive         = window.Host().DebugHasActiveNativeTextInputTsfDocument();
        sessionStayedActive          = window.Host().DebugHasActiveNativeTextInputSession();
        retainedAndNativeFocusStayed = window.Host().GetFocusControl() == field && GetFocus() == window.Hwnd();
    };
    if (! ForegroundHeldOrSkip(RunWhileForegroundHeld(window, run), "native focus-transfer reentrancy assertions"))
        return;
    Require(after.tsfActivationSuccessCount == before.tsfActivationSuccessCount + 1u, "the nested WM_SETFOCUS activation commits one TSF document");
    Require(after.tsfDeactivationCount == before.tsfDeactivationCount && after.deactivationCount == before.deactivationCount,
            "the outer focus-transfer request does not retire the newer same-field session");
    Require(documentStayedActive && sessionStayedActive && retainedAndNativeFocusStayed,
            "the nested TSF document, native session and field focus survive the outer activation");
}

void TestNativeTextInputInactiveResetAndRootReplacementPreserveKeyboardFocus()
{
    using namespace DxUi;
    AttachedHostWindow foreground;
    if (! TryActivateDxUiTestWindow(foreground.Hwnd()))
    {
        SkipDxUiTest("inactive editor reset needs a held foreground window");
        return;
    }
    bool cacheWasActive            = false;
    bool resetPreservedFocus       = false;
    bool replacementPreservedFocus = false;
    const auto run                 = [&]
    {
        cacheWasActive = resetPreservedFocus = replacementPreservedFocus = false;
        AttachedHostWindow inactive;
        SetWindowPos(inactive.Hwnd(), nullptr, 600, 120, 360, 220, SWP_NOZORDER | SWP_NOACTIVATE);
        ShowWindow(inactive.Hwnd(), SW_SHOWNOACTIVATE);
        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(L"background editor");
        field->SetBounds(D2D1::RectF(12.0f, 16.0f, 260.0f, 44.0f));
        inactive.Host().SetRoot(std::move(root));
        inactive.Host().SetFocusControl(field, false);
        cacheWasActive = inactive.Host().DebugHasActiveNativeTextInputSession() && ! inactive.Host().DebugHasActiveNativeTextInputTsfDocument() &&
                         GetFocus() == foreground.Hwnd();
        inactive.Host().ResetInteractionState();
        resetPreservedFocus =
            GetFocus() == foreground.Hwnd() && ! inactive.Host().GetFocusControl() && ! inactive.Host().DebugHasActiveNativeTextInputSession();
        inactive.Host().SetFocusControl(field, false);
        inactive.Host().SetRoot(std::make_unique<Panel>());
        replacementPreservedFocus =
            GetFocus() == foreground.Hwnd() && ! inactive.Host().GetFocusControl() && ! inactive.Host().DebugHasActiveNativeTextInputSession();
        foreground.PumpMessages();
    };
    if (! ForegroundHeldOrSkip(RunWhileForegroundHeld(foreground, run), "inactive editor reset assertions"))
        return;
    Require(cacheWasActive, "the inactive sized editor keeps a native cache without taking keyboard focus or activating TSF");
    Require(resetPreservedFocus, "resetting the inactive editor cache preserves the other window's keyboard focus");
    Require(replacementPreservedFocus, "replacing the inactive editor root preserves the other window's keyboard focus");
}

void TestNativeTextInputNonTextFocusHiddenAndZeroSizePreservesForegroundOwner()
{
    using namespace DxUi;
    const ScopedActivatingTestWindows activatingWindows;
    AttachedHostWindow owner;
    AttachedHostWindow targetWindow;
    auto ownerRoot = std::make_unique<Panel>();
    ownerRoot->AddChild<Button>(L"Foreground owner")->SetBounds(D2D1::RectF(12.0f, 12.0f, 180.0f, 44.0f));
    owner.Host().SetRoot(std::move(ownerRoot));
    auto targetRoot = std::make_unique<Panel>();
    auto* button    = targetRoot->AddChild<Button>(L"Logical focus target");
    auto* tree      = targetRoot->AddChild<Tree>();
    button->SetBounds(D2D1::RectF(12.0f, 12.0f, 180.0f, 44.0f));
    tree->SetBounds(D2D1::RectF(12.0f, 52.0f, 220.0f, 140.0f));
    targetWindow.Host().SetRoot(std::move(targetRoot));
    static_cast<void>(ShowWindow(owner.Hwnd(), SW_SHOWNOACTIVATE));
    Require(TryActivateDxUiTestWindow(owner.Hwnd()), "non-text focus fixture establishes its owned foreground window");

    enum class HostState
    {
        Hidden,
        ZeroWidth,
        ZeroHeight,
        Visible
    };
    struct Observation
    {
        const char* state             = "not-attempted";
        const char* control           = "not-attempted";
        bool requestedTransfer        = false;
        bool expectedTransfer         = false;
        bool setup                    = false;
        bool changedTarget            = false;
        bool visible                  = false;
        LONG clientWidth              = 0;
        LONG clientHeight             = 0;
        UINT hostWidth                = 0u;
        UINT hostHeight               = 0u;
        bool beforeOwner              = false;
        bool logicalRetained          = false;
        bool returnPolicy             = false;
        bool pumpedPolicy             = false;
        bool returnFocusAtTarget      = false;
        bool returnForegroundAtTarget = false;
        bool returnActiveAtTarget     = false;
    };
    std::array<Observation, 10u> observations{};
    size_t observationCount = 0u;
    const std::array<Control*, 2u> controls{button, tree};
    constexpr std::array<const char*, 2u> names{"Button", "Tree"};
    const auto run = [&]
    {
        observations     = {};
        observationCount = 0u;
        const auto check = [&](HostState state, size_t controlIndex, bool requestedTransfer, bool expectedTransfer)
        {
            Observation& observed      = observations[observationCount++];
            observed.state             = state == HostState::Hidden       ? "hidden-nonzero"
                                         : state == HostState::ZeroWidth  ? "visible-zero-width"
                                         : state == HostState::ZeroHeight ? "visible-zero-height"
                                                                          : "visible-nonzero";
            observed.control           = names[controlIndex];
            observed.requestedTransfer = requestedTransfer;
            observed.expectedTransfer  = expectedTransfer;
            Control* const target      = controls[controlIndex];
            targetWindow.Host().SetFocusControl(nullptr, false);
            observed.changedTarget = targetWindow.Host().GetFocusControl() != target;
            RECT frame{};
            RECT client{};
            const bool readable      = GetWindowRect(targetWindow.Hwnd(), &frame) != FALSE && GetClientRect(targetWindow.Hwnd(), &client) != FALSE;
            const LONG desiredWidth  = state == HostState::ZeroWidth ? 0 : 320;
            const LONG desiredHeight = state == HostState::ZeroHeight ? 0 : 180;
            // Measure the existing non-client border at this HWND's DPI instead of assuming frame metrics.
            const LONG borderWidth  = (frame.right - frame.left) - (client.right - client.left);
            const LONG borderHeight = (frame.bottom - frame.top) - (client.bottom - client.top);
            // The owned geometry fixture must reach zero client size instead of Windows' default minimum width.
            const bool resized = readable && SetWindowPos(targetWindow.Hwnd(),
                                                          nullptr,
                                                          0,
                                                          0,
                                                          desiredWidth + borderWidth,
                                                          desiredHeight + borderHeight,
                                                          SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSENDCHANGING) != FALSE;
            static_cast<void>(ShowWindow(targetWindow.Hwnd(), state == HostState::Hidden ? SW_HIDE : SW_SHOWNOACTIVATE));
            targetWindow.PumpMessages();
            const bool ownerActivated = TryActivateDxUiTestWindow(owner.Hwnd());
            const bool clientReadable = GetClientRect(targetWindow.Hwnd(), &client) != FALSE;
            observed.visible          = IsWindowVisible(targetWindow.Hwnd()) != FALSE;
            observed.clientWidth      = client.right - client.left;
            observed.clientHeight     = client.bottom - client.top;
            observed.hostWidth        = targetWindow.Host().DebugGetWidthPx();
            observed.hostHeight       = targetWindow.Host().DebugGetHeightPx();
            observed.beforeOwner      = GetFocus() == owner.Hwnd() && GetForegroundWindow() == owner.Hwnd() && GetActiveWindow() == owner.Hwnd();
            const bool dimensions     = state == HostState::ZeroWidth ? observed.clientWidth == 0 && observed.clientHeight > 0 && observed.hostWidth == 0u
                                        : state == HostState::ZeroHeight
                                            ? observed.clientHeight == 0 && observed.clientWidth > 0 && observed.hostHeight == 0u
                                            : observed.clientWidth > 0 && observed.clientHeight > 0 && observed.hostWidth > 0u && observed.hostHeight > 0u;
            observed.setup            = resized && clientReadable && ownerActivated && observed.beforeOwner && observed.changedTarget && dimensions &&
                                        observed.visible == (state != HostState::Hidden) && target->IsFocusable();
            if (! observed.setup)
                return;
            // Every request deliberately changes logical target; the separate same-target early-return contract is not altered.
            targetWindow.Host().SetFocusControl(target, requestedTransfer);
            const HWND expected               = expectedTransfer ? targetWindow.Hwnd() : owner.Hwnd();
            observed.logicalRetained          = targetWindow.Host().GetFocusControl() == target && target->HasFocus();
            observed.returnFocusAtTarget      = GetFocus() == targetWindow.Hwnd();
            observed.returnForegroundAtTarget = GetForegroundWindow() == targetWindow.Hwnd();
            observed.returnActiveAtTarget     = GetActiveWindow() == targetWindow.Hwnd();
            observed.returnPolicy             = GetFocus() == expected && GetForegroundWindow() == expected && GetActiveWindow() == expected;
            targetWindow.PumpMessages();
            observed.pumpedPolicy = GetFocus() == expected && GetForegroundWindow() == expected && GetActiveWindow() == expected;
        };
        for (const HostState state : {HostState::Hidden, HostState::ZeroWidth, HostState::ZeroHeight})
            for (size_t controlIndex = 0u; controlIndex < controls.size(); ++controlIndex)
                check(state, controlIndex, true, false);
        for (size_t controlIndex = 0u; controlIndex < controls.size(); ++controlIndex)
        {
            check(HostState::Visible, controlIndex, false, false);
            check(HostState::Visible, controlIndex, true, true);
        }
        static_cast<void>(TryActivateDxUiTestWindow(owner.Hwnd()));
    };
    const ForegroundRunResult foregroundRun = RunWhileForegroundHeld(owner, run, 1);
    bool setupPassed                        = observationCount == observations.size();
    bool inactivePassed                     = true;
    bool visiblePassed                      = true;
    bool unexpectedNativeTransfer           = false;
    for (size_t index = 0u; index < observationCount; ++index)
    {
        const Observation& observed = observations[index];
        std::cerr << std::format("    [NON-TEXT-FOCUS] state={} control={} requestedTransfer={} expectedTransfer={} setup={} changedTarget={} visible={} "
                                 "client={}x{} host={}x{} beforeOwner={} logical={} returnPolicy={} pumpedPolicy={} focusAtTarget={} "
                                 "foregroundAtTarget={} activeAtTarget={}\n",
                                 observed.state,
                                 observed.control,
                                 observed.requestedTransfer,
                                 observed.expectedTransfer,
                                 observed.setup,
                                 observed.changedTarget,
                                 observed.visible,
                                 observed.clientWidth,
                                 observed.clientHeight,
                                 observed.hostWidth,
                                 observed.hostHeight,
                                 observed.beforeOwner,
                                 observed.logicalRetained,
                                 observed.returnPolicy,
                                 observed.pumpedPolicy,
                                 observed.returnFocusAtTarget,
                                 observed.returnForegroundAtTarget,
                                 observed.returnActiveAtTarget);
        setupPassed              = setupPassed && observed.setup;
        unexpectedNativeTransfer = unexpectedNativeTransfer || (observed.setup && ! observed.expectedTransfer && observed.returnFocusAtTarget);
        const bool preserved     = observed.logicalRetained && observed.returnPolicy && observed.pumpedPolicy;
        if (index < 6u)
            inactivePassed = inactivePassed && preserved;
        else
            visiblePassed = visiblePassed && preserved;
    }
    Require(! unexpectedNativeTransfer, "an owned target never receives unexpected native focus before foreground availability is classified");
    if (! ForegroundHeldOrSkip(foregroundRun, "non-text hidden/suspended focus assertions"))
        return;
    Require(setupPassed, "all non-text focus variants establish their owned focus, exact host state and changed logical target");
    Require(inactivePassed, "hidden and zero-size hosts retain non-text logical focus without moving native focus, foreground or active window");
    Require(visiblePassed, "visible nonzero changed targets honor both explicit native-focus transfer and logical-only requests");
}

void TestNativeTextInputFocusNotificationRemovalRetiresEditorImmediately()
{
    using namespace DxUi;
    if (! nativeTextFatalCase)
    {
        Require(DxUiFailureTests::ExpectFatalChild(L"native-focus-destroy-callback"), "destroying focus callback failure is fatal in its child");
        Require(DxUiFailureTests::ExpectFatalChild(L"native-focus-retain-callback"), "retaining focus callback failure is fatal in its child");
    }
    for (const bool keepRemovedChild : {false, true})
    {
        {
            bool activatedWindow          = false;
            bool callbackRan              = false;
            bool editorWasActive          = false;
            bool editorRetired            = false;
            bool childBlurred             = false;
            const ForegroundRunResult run = RunUntilForegroundHeld([&]
            {
                activatedWindow = callbackRan = editorWasActive = editorRetired = childBlurred = false;
                AttachedHostWindow window;
                static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
                auto root          = std::make_unique<Panel>();
                Panel* const panel = root.get();
                auto* field        = root->AddChild<TextField>(L"removed editor cache");
                field->SetBounds(D2D1::RectF(12.0f, 16.0f, 260.0f, 44.0f));
                window.Host().SetTextInputBackend(TextInputBackend::Native);
                window.Host().SetRoot(std::move(root));
                std::unique_ptr<Control> removedChild;
                const uint32_t foregroundLossCount = window.ForegroundLossCount();
                activatedWindow                    = TryActivateDxUiTestWindow(window.Hwnd());
                const auto finish                  = [&]
                { return ForegroundAttempt{window.ForegroundLossCount() != foregroundLossCount, window.LastForegroundThiefThreadId()}; };
                if (! activatedWindow)
                    return finish();
                window.PumpMessages();
                window.Host().SetFocusControl(nullptr);
                window.Host().SetOnFocusChanged([&](Control* notified)
                {
                    if (notified != field)
                        return;
                    callbackRan = true;
                    NativeTextInputState activeState{};
                    editorWasActive = window.Host().DebugHasActiveNativeTextInputSession() && window.Host().DebugHasActiveNativeTextInputTsfDocument() &&
                                      window.Host().DebugGetNativeTextInputState(activeState) && activeState.text == L"removed editor cache";
                    if (keepRemovedChild)
                        removedChild = panel->TakeChild(0u);
                    else
                        panel->ClearChildren();
                });
                window.Host().SetFocusControl(field);
                // Assert the return state before pumping: a later prune must not repair a stale session for us.
                NativeTextInputState retiredState{};
                editorRetired = ! window.Host().GetFocusControl() && ! window.Host().DebugHasActiveNativeTextInputSession() &&
                                ! window.Host().DebugHasActiveNativeTextInputTsfDocument() && ! window.Host().DebugGetNativeTextInputState(retiredState);
                childBlurred  = ! keepRemovedChild || (removedChild && ! removedChild->HasFocus());
                window.Host().SetOnFocusChanged({});
                window.PumpMessages();
                return finish();
            });
            if (! ForegroundHeldOrSkip(run, "focus notification editor-removal assertions"))
                return;
            Require(activatedWindow && callbackRan && editorWasActive, "removal notification starts with a focused native editor, TSF document and cache");
            Require(editorRetired, "removing the notified editor retires retained focus, native session, TSF document and cache before the setter returns");
            Require(childBlurred, "a live returned editor acknowledges loss of focus when removed by its callback");
        }
    }
}

enum class NativeReconciliationDispatch
{
    CurrentTurn,
    WholeQueueCounterfactual,
};

void VerifyNativeTextInputTsfCallbacksPreserveReentrantSameControlSession(NativeReconciliationDispatch dispatch, bool queueFollowingGeometryChange)
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root         = std::make_unique<Panel>();
    auto* first       = root->AddChild<TextField>(L"first");
    auto* requested   = root->AddChild<TextField>(L"requested");
    auto* outerButton = root->AddChild<Button>(L"Superseded outer focus");
    window.Host().SetRoot(std::move(root));

    if (! TryActivateDxUiTestWindow(window.Hwnd()))
    {
        SkipDxUiTest("TSF context-pop reentrancy requires an interactive desktop");
        return;
    }

    ReentrantNativeTextInputThreadMgrSink sink;
    bool pushCallbackRan                     = false;
    bool pushedSessionStayedActive           = false;
    bool setFocusReentered                   = false;
    bool retiredStagedAssociationAbsent      = false;
    bool popCallbackRan                      = false;
    bool poppedSessionStayedActive           = false;
    bool initialSessionActive                = false;
    bool callbackTextChanged                 = false;
    bool callbackTextWasRetained             = false;
    bool activationWorkWasPosted             = false;
    bool activationWorkWasDrained            = false;
    bool externalThreadManagerFocusPreserved = false;
    bool activationNotifiedTextAndLayoutOnce = false;
    bool parentSetterPreservedCallbackEditor = false;
    bool reconciliationMessageHandled        = false;
    bool followingGeometryQueued             = false;
    bool followingGeometryApplied            = false;
    bool followingGeometryWasHeldBack        = false;
    bool followingLayoutWasSeparate          = false;
    bool wholeQueueIncludesSeparateLayout    = false;
    bool duplicateTurnWasInert               = false;
    constexpr UINT followingGeometryMessage  = WM_APP + 0x317;
    wil::com_ptr_nothrow<IUnknown> externalThreadManagerDocument;
    const auto run = [&]
    {
        sink.onPushContext       = {};
        sink.onPopContext        = {};
        sink.onSetFocus          = {};
        sink.pushCallbackEnabled = false;
        sink.popCallbackEnabled  = false;
        externalThreadManagerDocument.reset();
        pushCallbackRan = pushedSessionStayedActive = popCallbackRan = poppedSessionStayedActive = false;
        initialSessionActive = callbackTextChanged = callbackTextWasRetained = false;
        activationWorkWasPosted = activationWorkWasDrained = false;
        externalThreadManagerFocusPreserved = activationNotifiedTextAndLayoutOnce = false;
        parentSetterPreservedCallbackEditor                                       = false;
        reconciliationMessageHandled = followingGeometryQueued = followingGeometryApplied = false;
        followingGeometryWasHeldBack = followingLayoutWasSeparate = wholeQueueIncludesSeparateLayout = false;
        duplicateTurnWasInert                                                                        = false;
        window.Host().SetFocusControl(nullptr);
        first->SetText(L"first");
        requested->SetText(L"requested");
        requested->SetBounds(D2D1::RectF());
        window.Host().SetFocusControl(first);
        window.PumpMessages();
        initialSessionActive = window.Host().DebugHasActiveNativeTextInputTsfDocument();
        if (! initialSessionActive)
            return;

        DWORD sinkCookie = TF_INVALID_COOKIE;
        RequireSucceeded(window.Host().DebugAdviseNativeTextInputThreadMgrEventSinkForTest(&sink, &sinkCookie),
                         "TSF thread-manager event sink is advised on the host's active manager");
        ScopedNativeTextInputThreadMgrSink registration(window.Host(), sinkCookie);
        NativeTextInputEventCounters beforeOuterActivation = window.Host().DebugGetNativeTextInputEventCounters();
        pushCallbackRan                                    = false;
        sink.popCallbackEnabled                            = false;
        sink.pushCallbackEnabled                           = true;
        sink.onPushContext                                 = [&]
        {
            if (! pushCallbackRan)
            {
                pushCallbackRan = true;
                // The requested control and focus identity remain the same. This nested activation
                // must still retire the outer staged document by transition generation.
                window.Host().SetFocusControl(requested);
            }
        };

        window.Host().SetFocusControl(requested);
        window.PumpMessages();
        const NativeTextInputEventCounters afterOuterActivation = window.Host().DebugGetNativeTextInputEventCounters();
        pushedSessionStayedActive = pushCallbackRan && window.Host().GetFocusControl() == requested &&
                                    window.Host().DebugHasActiveNativeTextInputTsfDocument() &&
                                    afterOuterActivation.tsfActivationSuccessCount == beforeOuterActivation.tsfActivationSuccessCount + 1u &&
                                    afterOuterActivation.tsfActivationFailureCount == beforeOuterActivation.tsfActivationFailureCount + 1u;

        // Reenter from SetFocus, after the outer document was associated. The
        // successor must not restore that abandoned staged document on retirement.
        sink.pushCallbackEnabled = false;
        window.Host().SetFocusControl(nullptr);
        wil::com_ptr_nothrow<IUnknown> sentinelUnknown;
        RequireSucceeded(window.Host().DebugCreateFocusedNativeTextInputDocumentForTest(sentinelUnknown.put()), "create an external association sentinel");
        wil::com_ptr_nothrow<ITfDocumentMgr> sentinel;
        RequireSucceeded(sentinelUnknown.query_to(sentinel.put()), "query the external association sentinel");
        wil::com_ptr_nothrow<ITfDocumentMgr> oldAssociation;
        RequireSucceeded(window.Host().DebugSwapNativeTextInputAssociationForTest(sentinel.get(), oldAssociation.put()),
                         "install the external association sentinel");
        wil::com_ptr_nothrow<IUnknown> stagedDocument;
        setFocusReentered = false;
        sink.onSetFocus   = [&]
        {
            if (setFocusReentered || window.Host().GetFocusControl() != requested)
                return;
            wil::com_ptr_nothrow<IUnknown> focused;
            if (window.Host().DebugGetFocusedNativeTextInputDocumentForTest(focused.put()) != S_OK || ! focused || focused.get() == sentinelUnknown.get())
                return;
            setFocusReentered = true;
            stagedDocument    = focused;
            window.Host().SetFocusControl(requested);
        };
        window.Host().SetFocusControl(requested);
        sink.onSetFocus = {};
        window.Host().DebugDeactivateNativeTextInputTsfForTest();
        wil::com_ptr_nothrow<ITfDocumentMgr> afterNestedRetirement;
        RequireSucceeded(window.Host().DebugSwapNativeTextInputAssociationForTest(sentinel.get(), afterNestedRetirement.put()),
                         "observe the association restored after nested retirement");
        retiredStagedAssociationAbsent = setFocusReentered && stagedDocument && afterNestedRetirement.get() == sentinel.get();
        wil::com_ptr_nothrow<ITfDocumentMgr> replacedSentinel;
        RequireSucceeded(window.Host().DebugSwapNativeTextInputAssociationForTest(oldAssociation.get(), replacedSentinel.put()),
                         "restore the original test-window association");
        window.Host().SetFocusControl(requested);

        popCallbackRan           = false;
        sink.pushCallbackEnabled = false;
        sink.popCallbackEnabled  = true;
        sink.onPopContext        = [&]
        {
            if (! popCallbackRan)
            {
                popCallbackRan = true;
                // Deactivation's Pop callback reactivates the same pointer at the same focus id.
                window.Host().SetFocusControl(requested);
            }
        };
        const NativeTextInputEventCounters beforePop = window.Host().DebugGetNativeTextInputEventCounters();
        window.Host().DebugDeactivateNativeTextInputTsfForTest();
        window.PumpMessages();
        const NativeTextInputEventCounters afterPop = window.Host().DebugGetNativeTextInputEventCounters();
        poppedSessionStayedActive                   = popCallbackRan && window.Host().GetFocusControl() == requested &&
                                                      window.Host().DebugHasActiveNativeTextInputTsfDocument() &&
                                                      afterPop.tsfActivationSuccessCount == beforePop.tsfActivationSuccessCount + 1u;

        sink.onPopContext = [&]
        {
            if (window.Host().GetFocusControl() == requested)
                window.Host().SetFocusControl(first);
        };
        window.Host().SetFocusControl(outerButton);
        window.PumpMessages();
        parentSetterPreservedCallbackEditor = window.Host().GetFocusControl() == first && first->HasFocus() && ! requested->HasFocus() &&
                                              ! outerButton->HasFocus() && window.Host().DebugHasActiveNativeTextInputTsfDocument();
        sink.popCallbackEnabled             = false;
        window.Host().SetFocusControl(requested);

        sink.pushCallbackEnabled            = false;
        sink.popCallbackEnabled             = false;
        const HRESULT foreignDocumentResult = window.Host().DebugCreateFocusedNativeTextInputDocumentForTest(externalThreadManagerDocument.put());
        wil::com_ptr_nothrow<IUnknown> focusBeforeRetirement;
        const HRESULT focusBeforeResult = window.Host().DebugGetFocusedNativeTextInputDocumentForTest(focusBeforeRetirement.put());
        const bool foreignFocusEstablished =
            SUCCEEDED(foreignDocumentResult) && externalThreadManagerDocument && focusBeforeRetirement.get() == externalThreadManagerDocument.get();
        bool retirementReachedPop = false;
        sink.popCallbackEnabled   = true;
        sink.onPopContext         = [&] { retirementReachedPop = true; };
        sink.onSetFocus           = [&]
        {
            wil::com_ptr_nothrow<IUnknown> observed;
            const HRESULT observedResult = window.Host().DebugGetFocusedNativeTextInputDocumentForTest(observed.put());
            std::cerr << "    [TSF] foreign focus retirement callback: afterPop=" << retirementReachedPop << " query=" << observedResult
                      << " matchesForeign=" << (observed && observed.get() == externalThreadManagerDocument.get()) << '\n';
        };
        window.Host().DebugDeactivateNativeTextInputTsfForTest();
        sink.onSetFocus         = {};
        sink.popCallbackEnabled = false;
        if (SUCCEEDED(foreignDocumentResult) && externalThreadManagerDocument)
        {
            wil::com_ptr_nothrow<IUnknown> currentThreadManagerDocument;
            const HRESULT focusAfterResult = window.Host().DebugGetFocusedNativeTextInputDocumentForTest(currentThreadManagerDocument.put());
            externalThreadManagerFocusPreserved =
                foreignFocusEstablished && SUCCEEDED(focusAfterResult) && currentThreadManagerDocument.get() == externalThreadManagerDocument.get();
            std::cerr << "    [TSF] foreign focus retirement: create=" << foreignDocumentResult << " before=" << focusBeforeResult
                      << " established=" << foreignFocusEstablished << " after=" << focusAfterResult << " preserved=" << externalThreadManagerFocusPreserved
                      << '\n';
        }
        else
            std::cerr << "    [TSF] foreign focus setup failed: create=" << foreignDocumentResult << " before=" << focusBeforeResult << '\n';
        sink.onSetFocus = [&]
        {
            if (! callbackTextChanged)
            {
                callbackTextChanged = true;
                requested->SetText(L"changed during staged TSF focus");
                requested->SetBounds(D2D1::RectF(16.0f, 18.0f, 310.0f, 54.0f));
            }
        };
        // The previous step deliberately retired TSF. Re-enter the activation path;
        // SyncTextInput only synchronizes an existing session's retained cache.
        window.Host().SetFocusControl(requested);
        activationWorkWasPosted                 = window.Host().DebugHasPostedNativeTextStoreWorkForTest();
        callbackTextWasRetained                 = requested->GetText() == L"changed during staged TSF focus";
        uint64_t textChangesBeforeDispatch      = 0u;
        uint64_t selectionChangesBeforeDispatch = 0u;
        uint64_t layoutChangesBeforeDispatch    = 0u;
        window.Host().DebugGetActiveNativeTextStoreNotificationCountsForTest(
            textChangesBeforeDispatch, selectionChangesBeforeDispatch, layoutChangesBeforeDispatch);
        const UINT_PTR cookieBeforeDispatch = window.Host().DebugGetNativeTextStoreDispatchCookieForTest();
        const auto boundsBeforeDispatch     = requested->GetBounds();
        const auto eventsBeforeDispatch     = window.Host().DebugGetNativeTextInputEventCounters();
        if (queueFollowingGeometryChange)
        {
            window.SetApplicationMessageHandler([&](UINT message, WPARAM, LPARAM, LRESULT& result)
            {
                if (message != followingGeometryMessage)
                    return false;
                requested->SetBounds(D2D1::RectF(20.0f, 22.0f, 410.0f, 60.0f));
                followingGeometryApplied = true;
                result                   = 0;
                return true;
            });
            followingGeometryQueued = PostMessageW(window.Hwnd(), followingGeometryMessage, 0, 0) != FALSE;
        }
        if (dispatch == NativeReconciliationDispatch::CurrentTurn)
        {
            // Observe exactly the production generation-tagged turn, as in the dispatch-cookie regression below.
            // A general pump can also deliver independent geometry/input work and must not define this count boundary.
            const auto message = WndMsg::NativeTextStoreDeferredWork();
            if (message)
                static_cast<void>(
                    window.Host().HandleMessage(window.Hwnd(), message.value, static_cast<WPARAM>(cookieBeforeDispatch), 0, reconciliationMessageHandled));
        }
        else
            window.PumpMessages();
        uint64_t textChangesAfterDispatch      = 0u;
        uint64_t selectionChangesAfterDispatch = 0u;
        uint64_t layoutChangesAfterDispatch    = 0u;
        window.Host().DebugGetActiveNativeTextStoreNotificationCountsForTest(
            textChangesAfterDispatch, selectionChangesAfterDispatch, layoutChangesAfterDispatch);
        const auto boundsAfterDispatch = requested->GetBounds();
        const auto eventsAfterDispatch = window.Host().DebugGetNativeTextInputEventCounters();
        // One bounded scalar record per existing foreground attempt, after the observed turn. No text or desktop identities.
        std::cerr << "    [TSF] staged reconciliation: text=" << textChangesBeforeDispatch << '/' << textChangesAfterDispatch
                  << " selection=" << selectionChangesBeforeDispatch << '/' << selectionChangesAfterDispatch << " layout=" << layoutChangesBeforeDispatch << '/'
                  << layoutChangesAfterDispatch << " cookie=" << cookieBeforeDispatch << '/' << window.Host().DebugGetNativeTextStoreDispatchCookieForTest()
                  << " activation=" << eventsBeforeDispatch.tsfActivationSuccessCount << '/' << eventsAfterDispatch.tsfActivationSuccessCount
                  << " posted=" << activationWorkWasPosted << '/' << window.Host().DebugHasPostedNativeTextStoreWorkForTest()
                  << " active=" << window.Host().DebugHasActiveNativeTextInputTsfDocument() << " focus=" << (GetFocus() == window.Hwnd())
                  << " foreground=" << (GetForegroundWindow() == window.Hwnd()) << " bounds=" << boundsBeforeDispatch.left << ',' << boundsBeforeDispatch.top
                  << ',' << boundsBeforeDispatch.right << ',' << boundsBeforeDispatch.bottom << '/' << boundsAfterDispatch.left << ','
                  << boundsAfterDispatch.top << ',' << boundsAfterDispatch.right << ',' << boundsAfterDispatch.bottom << '\n';
        activationNotifiedTextAndLayoutOnce = textChangesAfterDispatch == textChangesBeforeDispatch + 1u &&
                                              layoutChangesAfterDispatch == layoutChangesBeforeDispatch + 1u &&
                                              selectionChangesAfterDispatch >= selectionChangesBeforeDispatch;
        followingGeometryWasHeldBack        = ! followingGeometryApplied;
        wholeQueueIncludesSeparateLayout    = followingGeometryApplied && textChangesAfterDispatch == textChangesBeforeDispatch + 1u &&
                                              layoutChangesAfterDispatch >= layoutChangesBeforeDispatch + 2u;
        // Consume remaining queued work, including the real post. Independent geometry/lock work belongs to later
        // observations, not the count measured above.
        window.PumpMessages();
        uint64_t textChangesAfterQueue      = 0u;
        uint64_t selectionChangesAfterQueue = 0u;
        uint64_t layoutChangesAfterQueue    = 0u;
        window.Host().DebugGetActiveNativeTextStoreNotificationCountsForTest(textChangesAfterQueue, selectionChangesAfterQueue, layoutChangesAfterQueue);
        // Preserve the original whole-queue lifecycle check: a sink can legitimately request another deferred lock.
        activationWorkWasDrained    = ! window.Host().DebugHasPostedNativeTextStoreWorkForTest();
        const auto duplicateMessage = WndMsg::NativeTextStoreDeferredWork();
        bool duplicateHandled       = false;
        if (duplicateMessage)
            static_cast<void>(
                window.Host().HandleMessage(window.Hwnd(), duplicateMessage.value, static_cast<WPARAM>(cookieBeforeDispatch), 0, duplicateHandled));
        uint64_t textChangesAfterDuplicate      = 0u;
        uint64_t selectionChangesAfterDuplicate = 0u;
        uint64_t layoutChangesAfterDuplicate    = 0u;
        window.Host().DebugGetActiveNativeTextStoreNotificationCountsForTest(
            textChangesAfterDuplicate, selectionChangesAfterDuplicate, layoutChangesAfterDuplicate);
        duplicateTurnWasInert = duplicateHandled && textChangesAfterDuplicate == textChangesAfterQueue &&
                                selectionChangesAfterDuplicate == selectionChangesAfterQueue && layoutChangesAfterDuplicate == layoutChangesAfterQueue &&
                                ! window.Host().DebugHasPostedNativeTextStoreWorkForTest();
        followingLayoutWasSeparate =
            followingGeometryApplied && textChangesAfterQueue == textChangesAfterDispatch && layoutChangesAfterQueue >= layoutChangesAfterDispatch + 1u;
        std::cerr << "    [TSF] following queue: geometry=" << queueFollowingGeometryChange << '/' << followingGeometryQueued << '/' << followingGeometryApplied
                  << " text=" << textChangesAfterDispatch << '/' << textChangesAfterQueue << " selection=" << selectionChangesAfterDispatch << '/'
                  << selectionChangesAfterQueue << " layout=" << layoutChangesAfterDispatch << '/' << layoutChangesAfterQueue
                  << " single-turn=" << (dispatch == NativeReconciliationDispatch::CurrentTurn) << " handled=" << reconciliationMessageHandled
                  << " duplicate-inert=" << duplicateTurnWasInert << " cookie=" << cookieBeforeDispatch << '/'
                  << window.Host().DebugGetNativeTextStoreDispatchCookieForTest() << " activation=" << eventsBeforeDispatch.tsfActivationSuccessCount << '/'
                  << window.Host().DebugGetNativeTextInputEventCounters().tsfActivationSuccessCount << " focus=" << (GetFocus() == window.Hwnd())
                  << " foreground=" << (GetForegroundWindow() == window.Hwnd()) << '\n';
        window.SetApplicationMessageHandler({});

        // Disable the callback before cleanup causes another document Pop.
        sink.onSetFocus = {};
        RequireSucceeded(registration.Unadvise(), "TSF thread-manager event sink is removed before host teardown");
        window.Host().SetFocusControl(nullptr);
        window.PumpMessages();
    };

    if (! ForegroundHeldOrSkip(RunWhileForegroundHeld(window, run), "TSF callback reentrancy assertions"))
        return;

    Require(initialSessionActive, "initial field has an active TSF document before the sink is advised");
    Require(pushCallbackRan, "pushing a TSF context synchronously raises OnPushContext");
    Require(pushedSessionStayedActive, "a same-control nested activation wins over the outer staged TSF context");
    Require(retiredStagedAssociationAbsent, "nested SetFocus retirement never restores the abandoned staged TSF document");
    Require(popCallbackRan, "popping the active TSF document synchronously raises OnPopContext");
    Require(poppedSessionStayedActive, "deactivation preserves the same-control TSF session installed by OnPopContext");
    Require(parentSetterPreservedCallbackEditor, "a parent focus setter cannot overwrite the different editor selected by its TSF Pop callback");
    Require(callbackTextChanged && callbackTextWasRetained && activationWorkWasPosted && activationWorkWasDrained,
            "text and layout changes during TSF SetFocus coalesce onto a post-commit reconciliation turn");
    Require(duplicateTurnWasInert, "a duplicate queued record for the drained turn cannot repeat any text, selection or layout notification");
    if (dispatch == NativeReconciliationDispatch::CurrentTurn)
    {
        Require(reconciliationMessageHandled, "the production handler accepts the current session's reconciliation turn");
        Require(activationNotifiedTextAndLayoutOnce, "the post-commit turn reports the combined text and layout change once");
        if (queueFollowingGeometryChange)
            Require(followingGeometryQueued && followingGeometryWasHeldBack && followingGeometryApplied && followingLayoutWasSeparate,
                    "queued geometry stays outside the exact reconciliation count and delivers its own layout change later");
    }
    else
        Require(followingGeometryQueued && wholeQueueIncludesSeparateLayout && ! activationNotifiedTextAndLayoutOnce,
                "the old whole-queue count predicate fails when an independent geometry change also runs");
    Require(externalThreadManagerFocusPreserved, "retiring a host TSF document preserves a different document that now owns thread-manager focus");
    Require(window.Host().GetFocusControl() == nullptr, "TSF event sink cleanup leaves no retained editor focus");
}

void TestNativeTextInputTsfCallbacksPreserveReentrantSameControlSession()
{
    VerifyNativeTextInputTsfCallbacksPreserveReentrantSameControlSession(NativeReconciliationDispatch::CurrentTurn, false);
}

void TestNativeTextInputTsfReconciliationExcludesFollowingQueuedGeometry()
{
    VerifyNativeTextInputTsfCallbacksPreserveReentrantSameControlSession(NativeReconciliationDispatch::CurrentTurn, true);
}

void TestNativeTextInputTsfWholeQueueCounterfactualIncludesSeparateLayout()
{
    VerifyNativeTextInputTsfCallbacksPreserveReentrantSameControlSession(NativeReconciliationDispatch::WholeQueueCounterfactual, true);
}

void TestNativeTextInputProcessExitPopCannotResurrectDetachedEditor()
{
    using namespace DxUi;

    bool desktopAvailable             = false;
    bool callbackCleanupSucceeded     = false;
    bool activationSucceeded          = false;
    bool sinkAdvised                  = false;
    bool popCallbackRan               = false;
    bool callbackAttemptedRefocus     = false;
    bool rootCleared                  = false;
    bool focusCleared                 = false;
    bool sessionCleared               = false;
    bool documentCleared              = false;
    bool deferredWorkCleared          = false;
    bool cacheCleared                 = false;
    ForegroundRunResult foregroundRun = RunUntilForegroundHeld([&]
    {
        // Process-exit detach is irreversible; every foreground retry gets a new host and control tree.
        desktopAvailable         = false;
        callbackCleanupSucceeded = false;
        activationSucceeded      = false;
        sinkAdvised              = false;
        popCallbackRan           = false;
        callbackAttemptedRefocus = false;
        rootCleared              = false;
        focusCleared             = false;
        sessionCleared           = false;
        documentCleared          = false;
        cacheCleared             = false;
        deferredWorkCleared      = false;
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(L"credential-secret");
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 36.0f));
        window.Host().SetTextInputBackend(TextInputBackend::Native);
        window.Host().SetRoot(std::move(root));

        const bool activatedWindow = TryActivateDxUiTestWindow(window.Hwnd());
        desktopAvailable           = activatedWindow;
        if (! activatedWindow)
            return ForegroundAttempt{};
        const uint32_t foregroundLossCount = window.ForegroundLossCount();
        window.Host().SetFocusControl(field);
        window.PumpMessages();
        activationSucceeded = window.Host().DebugHasActiveNativeTextInputTsfDocument();
        NativeTextInputState activeState{};
        activationSucceeded = activationSucceeded && window.Host().DebugGetNativeTextInputState(activeState) && activeState.text == L"credential-secret";
        if (! activationSucceeded)
            return ForegroundAttempt{window.ForegroundLossCount() != foregroundLossCount, window.LastForegroundThiefThreadId()};

        ReentrantNativeTextInputThreadMgrSink sink;
        DWORD sinkCookie           = TF_INVALID_COOKIE;
        const HRESULT adviseResult = window.Host().DebugAdviseNativeTextInputThreadMgrEventSinkForTest(&sink, &sinkCookie);
        sinkAdvised                = SUCCEEDED(adviseResult);
        if (! sinkAdvised)
            return ForegroundAttempt{window.ForegroundLossCount() != foregroundLossCount, window.LastForegroundThiefThreadId()};
        ScopedNativeTextInputThreadMgrSink registration(window.Host(), sinkCookie);
        sink.pushCallbackEnabled = false;
        sink.popCallbackEnabled  = true;
        sink.onPopContext        = [&]
        {
            popCallbackRan           = true;
            callbackAttemptedRefocus = true;
            window.Host().SetFocusControl(field);
        };

        window.Host().DebugDetachForProcessExit();
        NativeTextInputState detachedState{};
        rootCleared              = window.Host().GetRoot() == nullptr;
        focusCleared             = window.Host().GetFocusControl() == nullptr;
        sessionCleared           = ! window.Host().HasActiveTextInput() && ! window.Host().DebugHasActiveNativeTextInputSession();
        documentCleared          = ! window.Host().DebugHasActiveNativeTextInputTsfDocument();
        cacheCleared             = ! window.Host().DebugGetNativeTextInputState(detachedState);
        deferredWorkCleared      = ! window.Host().DebugHasPostedNativeTextStoreWorkForTest();
        sink.onPopContext        = {};
        callbackCleanupSucceeded = SUCCEEDED(registration.Unadvise());
        return ForegroundAttempt{window.ForegroundLossCount() != foregroundLossCount, window.LastForegroundThiefThreadId()};
    });

    if (! ForegroundHeldOrSkip(foregroundRun, "TSF process-exit detach callback assertions"))
        return;
    if (! desktopAvailable)
    {
        SkipDxUiTest("TSF process-exit detach requires an interactive native text-input host");
        return;
    }
    Require(activationSucceeded && sinkAdvised, "process-exit regression starts with a focused editor and advised TSF event sink");
    Require(callbackCleanupSucceeded, "process-exit regression removes its TSF callback before destroying the sink");
    Require(popCallbackRan && callbackAttemptedRefocus, "process-exit detach invokes OnPopContext and exercises same-field refocus reentry");
    Require(rootCleared && focusCleared && sessionCleared && documentCleared && cacheCleared && deferredWorkCleared,
            "TSF refocus reentry cannot resurrect the detached root, editor, document, cache, or posted work");
}

// A desktop application retaking the foreground makes the host release its native session, TSF document included. The
// takeover is delivered as Windows sends it; the sequence then repeats, so the TSF assertions of the test above keep their
// meaning on a run that kept the foreground and never fail because of a thief.
void TestNativeTextInputTsfSequenceRepeatsAfterTheForegroundIsTaken()
{
    using namespace DxUi;

    const ScopedNonActivatingTestWindows nonActivatingWindows; // The takeover is simulated: nothing real may add to it.
    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta");
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 260.0f, 44.0f));
    window.Host().SetRoot(std::move(root));

    int runs                                = 0;
    bool documentAliveAfterTheFirstTakeover = true;
    const auto focusField                   = [&]
    {
        ++runs;
        window.Host().SetFocusControl(nullptr);
        window.Host().SetFocusControl(field);
        if (runs == 1)
        {
            SimulateForegroundTheftForTest(window.Hwnd(), GetCurrentThreadId());
            documentAliveAfterTheFirstTakeover = window.Host().DebugHasActiveNativeTextInputTsfDocument();
        }
        window.PumpMessages();
    };
    const ForegroundRunResult run = RunWhileForegroundHeld(window, focusField);

    Require(! documentAliveAfterTheFirstTakeover, "a foreground taken from the window releases its TSF document");
    Require(run.held && run.runs == 2 && runs == 2, "a foreground taken in the first run repeats the sequence once");
    Require(window.Host().DebugHasActiveNativeTextInputTsfDocument(), "the run that kept the foreground left the TSF document active");
}

void TestForegroundHoldGivesUpAfterTheMaximumRunsAndNamesWhoTookIt()
{
    using namespace DxUi;

    const ScopedNonActivatingTestWindows nonActivatingWindows; // The takeover is simulated: nothing real may add to it.
    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha");
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 220.0f, 44.0f));
    window.Host().SetRoot(std::move(root));

    int runs              = 0;
    const auto focusField = [&]
    {
        ++runs;
        window.Host().SetFocusControl(field);
        SimulateForegroundTheftForTest(window.Hwnd(), GetCurrentThreadId());
        window.PumpMessages();
    };
    const ForegroundRunResult run = RunWhileForegroundHeld(window, focusField, 3);

    Require(! run.held && run.runs == 3 && runs == 3, "a foreground taken in every run stops after the maximum number of runs");
    Require(run.thiefThreadId == GetCurrentThreadId(), "the result keeps the thread of the window that took the foreground");
    const std::string thief  = DescribeThreadProcessForTest(run.thiefThreadId);
    const std::string reason = run.SkipReason("the TSF document assertions");
    Require(thief.find(".exe (process ") != std::string::npos, "the thief's process is named by its executable");
    Require(reason.find(thief) != std::string::npos && reason.find("3 runs") != std::string::npos, "the skip reason names the application and the runs");
}

void TestNativeTextInputBackendOwnsSystemCaretOnHostHwnd()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha");
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 220.0f, 44.0f));

    window.Host().SetRoot(std::move(root));
    if (! TryFocusDxUiTestWindow(window.Hwnd()))
    {
        SkipDxUiTest("native text input requires an interactive desktop for system caret assertions");
        return;
    }
    // Another application taking the foreground while the window pumps destroys the caret: repeat until none does.
    const auto focusField = [&]
    {
        window.Host().SetFocusControl(field);
        window.PumpMessages();
    };
    if (! ForegroundHeldOrSkip(RunWhileForegroundHeld(window, focusField), "native text input system caret assertions"))
        return;

    D2D1_RECT_F caretRectDip{};
    RECT caretRectScreenPx{};
    Require(window.Host().DebugGetNativeTextInputCaretRect(caretRectDip, caretRectScreenPx), "native text input exposes a caret debug rect");
    RequireRectHasArea(caretRectDip, "native text input caret DIP rect has area");
    Require(caretRectScreenPx.right > caretRectScreenPx.left && caretRectScreenPx.bottom > caretRectScreenPx.top,
            "native text input caret screen rect has area");

    GUITHREADINFO guiThreadInfo{};
    guiThreadInfo.cbSize = sizeof(guiThreadInfo);
    Require(GetGUIThreadInfo(GetCurrentThreadId(), &guiThreadInfo) != FALSE, "native text input can read GUI thread caret state");
    Require(guiThreadInfo.hwndCaret == window.Hwnd(), "native text input creates the system caret on the host hwnd");
    RECT guiCaretScreenRectPx = guiThreadInfo.rcCaret;
    MapWindowPoints(guiThreadInfo.hwndCaret, nullptr, reinterpret_cast<POINT*>(&guiCaretScreenRectPx), 2);
    RequireRectNear(guiCaretScreenRectPx, caretRectScreenPx, "native text input system caret follows the debug screen rect");
}

void TestNativeTextInputBackendMovesSystemCaretAfterKeyInput()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha");
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 220.0f, 44.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    D2D1_RECT_F beforeRectDip{};
    RECT beforeRectScreenPx{};
    Require(window.Host().DebugGetNativeTextInputCaretRect(beforeRectDip, beforeRectScreenPx), "native text input exposes the starting caret rect");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_LEFT, 0));

    D2D1_RECT_F afterRectDip{};
    RECT afterRectScreenPx{};
    Require(window.Host().DebugGetNativeTextInputCaretRect(afterRectDip, afterRectScreenPx), "native text input exposes the moved caret rect");
    Require(afterRectDip.left < beforeRectDip.left, "native text input caret DIP rect moves left after left arrow");
    Require(afterRectScreenPx.left < beforeRectScreenPx.left, "native text input caret screen rect moves left after left arrow");
}

void TestNativeTextInputBackendClearsSessionWhenRootResets()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha");
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 220.0f, 44.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    Require(window.Host().DebugHasActiveNativeTextInputSession(), "native text input session is active before root reset");

    D2D1_RECT_F caretRectDip{};
    RECT caretRectScreenPx{};
    Require(window.Host().DebugGetNativeTextInputCaretRect(caretRectDip, caretRectScreenPx), "native text input caret is active before root reset");

    window.Host().SetRoot(std::make_unique<Panel>());

    Require(! window.Host().DebugHasActiveNativeTextInputSession(), "native text input session clears after root reset");
    Require(! window.Host().DebugGetNativeTextInputCaretRect(caretRectDip, caretRectScreenPx), "native text input caret clears after root reset");
}

void TestNativeTextInputBackendClearsSessionWhenFocusedControlBecomesStale()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha");
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 220.0f, 44.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    Require(window.Host().DebugHasActiveNativeTextInputSession(), "native text input session is active before focused control is disabled");

    field->SetEnabled(false);
    window.Host().SetFocusControl(field);

    D2D1_RECT_F caretRectDip{};
    RECT caretRectScreenPx{};
    Require(! window.Host().DebugHasActiveNativeTextInputSession(), "native text input session clears after focused control is disabled");
    Require(! window.Host().DebugGetNativeTextInputCaretRect(caretRectDip, caretRectScreenPx),
            "native text input caret clears after focused control is disabled");
    Require(window.Host().GetFocusControl() == nullptr && ! field->HasFocus() && ! window.Host().HasActiveTextInput() && field->GetText() == L"alpha",
            "disabled current owner loses logical and backend-neutral focus without changing source");

    field->SetEnabled(true);
    window.Host().SetFocusControl(field);
    Require(window.Host().DebugHasActiveNativeTextInputSession(), "re-enabled current owner can start a new native session");
    field->SetVisible(false);
    window.Host().SetFocusControl(field);
    Require(! window.Host().DebugHasActiveNativeTextInputSession() && ! window.Host().HasActiveTextInput() && window.Host().GetFocusControl() == nullptr &&
                ! field->HasFocus(),
            "requesting a hidden current owner prunes logical and native input state");
    Require(! window.Host().DebugGetNativeTextInputCaretRect(caretRectDip, caretRectScreenPx) && field->GetText() == L"alpha",
            "hidden current owner loses its caret without changing source");

    field->SetVisible(true);
    window.Host().SetFocusControl(field);
    Require(window.Host().DebugHasActiveNativeTextInputSession(), "visible current owner can restart native input");
    window.Host().GetRoot()->SetEnabled(false);
    window.Host().SetFocusControl(field);
    Require(! window.Host().DebugHasActiveNativeTextInputSession() && ! window.Host().HasActiveTextInput() && window.Host().GetFocusControl() == nullptr &&
                ! field->HasFocus(),
            "requesting a current owner beneath a disabled ancestor prunes logical and native input state");
    Require(! window.Host().DebugGetNativeTextInputCaretRect(caretRectDip, caretRectScreenPx) && field->GetText() == L"alpha",
            "ancestor-disabled current owner loses its caret without changing source");
}

void TestNativeTextInputBackendUpdatesCaretWhenFocusedFieldMoves()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha");
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 220.0f, 44.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    D2D1_RECT_F beforeRectDip{};
    RECT beforeRectScreenPx{};
    Require(window.Host().DebugGetNativeTextInputCaretRect(beforeRectDip, beforeRectScreenPx), "native text input exposes caret before focused field moves");

    field->SetBounds(D2D1::RectF(52.0f, 16.0f, 260.0f, 44.0f));

    D2D1_RECT_F afterRectDip{};
    RECT afterRectScreenPx{};
    Require(window.Host().DebugGetNativeTextInputCaretRect(afterRectDip, afterRectScreenPx), "native text input exposes caret after focused field moves");
    Require(afterRectDip.left > beforeRectDip.left, "native text input caret DIP rect follows focused field movement");
    Require(afterRectScreenPx.left > beforeRectScreenPx.left, "native text input caret screen rect follows focused field movement");
}

void TestNativeTextInputBackendHostFocusLossControlsNativeSession()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    AttachedHostWindow externalWindow;
    static_cast<void>(ShowWindow(externalWindow.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha\nbeta");
    field->SetMultiline(true);
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 120.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    Require(window.Host().GetFocusControl() == field, "native focus-loss test starts with retained text-field focus");
    Require(field->HasFocus(), "native focus-loss test starts with active focus visuals");
    Require(window.Host().DebugHasActiveNativeTextInputSession(), "native focus-loss test starts with an active native text session");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_KILLFOCUS, reinterpret_cast<WPARAM>(window.Hwnd()), 0));
    Require(window.Host().GetFocusControl() == field, "native focus transfer inside the host keeps retained text-field focus");
    Require(field->HasFocus(), "native focus transfer inside the host keeps active focus visuals");
    Require(window.Host().DebugHasActiveNativeTextInputSession(), "native focus transfer inside the host keeps the native text session active");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_KILLFOCUS, reinterpret_cast<WPARAM>(externalWindow.Hwnd()), 0));
    Require(window.Host().GetFocusControl() == field, "native external focus loss keeps retained logical text-field focus");
    Require(! field->HasFocus(), "native external focus loss clears active focus visuals");
    Require(! window.Host().DebugHasActiveNativeTextInputSession(), "native external focus loss deactivates the native text session");
    Require(! window.Host().HasActiveTextInput(), "native external focus loss clears backend-neutral active text input");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_SETFOCUS, 0, 0));
    Require(window.Host().GetFocusControl() == field, "native focus regain preserves the retained logical text-field focus");
    Require(field->HasFocus(), "native focus regain restores active focus visuals");
    Require(window.Host().DebugHasActiveNativeTextInputSession(), "native focus regain reactivates the native text session");
}

void TestNativeTextInputBackendTabMovesFocusToNextControl()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root    = std::make_unique<Panel>();
    auto* field  = root->AddChild<TextField>(L"alpha");
    auto* button = root->AddChild<Button>(L"Next");
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 220.0f, 44.0f));
    button->SetBounds(D2D1::RectF(12.0f, 56.0f, 120.0f, 88.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_TAB, 0));

    Require(window.Host().GetFocusControl() == button, "native text input tab moves focus to the next focusable control");
    Require(! window.Host().DebugHasActiveNativeTextInputSession(), "native text input session deactivates after tab leaves the text field");
}

void TestNativeTextInputBackendMultilineDialogKeysStayHostOwned()
{
    using namespace DxUi;

    const auto runCase = [](bool wrapped)
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root            = std::make_unique<Panel>();
        auto* previousButton = root->AddChild<Button>(L"Previous");
        auto* field          = root->AddChild<TextField>(wrapped ? std::wstring(kWrappedMultilineClipboardTextForTest) : std::wstring(L"alpha"));
        auto* nextButton     = root->AddChild<Button>(L"Next");
        auto* cancelButton   = root->AddChild<Button>(L"Cancel");
        previousButton->SetBounds(D2D1::RectF(0.0f, 0.0f, 120.0f, 28.0f));
        field->SetMultiline(true);
        field->SetBounds(wrapped ? D2D1::RectF(0.0f, 40.0f, 120.0f, 136.0f) : D2D1::RectF(0.0f, 40.0f, 220.0f, 136.0f));
        nextButton->SetBounds(D2D1::RectF(0.0f, 152.0f, 120.0f, 180.0f));
        cancelButton->SetBounds(D2D1::RectF(140.0f, 152.0f, 260.0f, 180.0f));

        size_t defaultCount = 0u;
        size_t cancelCount  = 0u;
        nextButton->SetOnClick([&defaultCount] { ++defaultCount; });
        cancelButton->SetOnClick([&cancelCount] { ++cancelCount; });

        window.Host().SetRoot(std::move(root));
        window.Host().SetDefaultButton(nextButton);
        window.Host().SetCancelButton(cancelButton);
        window.Host().SetFocusControl(field);

        const std::wstring initialText(field->GetText());
        field->SetSelectionRange(field->GetText().size(), field->GetText().size());
        window.Host().SyncTextInput(field);

        static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_RETURN, 0));
        Require(defaultCount == 0u,
                wrapped ? "native wrapped multiline return stays text-owned instead of invoking the default button"
                        : "native multiline return stays text-owned instead of invoking the default button");
        static_cast<void>(SendMessageW(window.Hwnd(), WM_CHAR, static_cast<WPARAM>(L'\r'), 0));
        Require(field->GetText() == initialText + L"\n",
                wrapped ? "native wrapped multiline return inserts a logical newline" : "native multiline return inserts a logical newline");
        Require(window.Host().GetFocusControl() == field,
                wrapped ? "native wrapped multiline return keeps focus on the text field" : "native multiline return keeps focus on the text field");
        Require(window.Host().DebugHasActiveNativeTextInputSession(),
                wrapped ? "native wrapped multiline return keeps the native text session active"
                        : "native multiline return keeps the native text session active");

        SendNativeShiftKey(window.Hwnd(), VK_TAB);
        Require(window.Host().GetFocusControl() == previousButton,
                wrapped ? "native wrapped multiline shift+tab moves focus to the previous control"
                        : "native multiline shift+tab moves focus to the previous control");
        Require(! window.Host().DebugHasActiveNativeTextInputSession(),
                wrapped ? "native wrapped multiline shift+tab deactivates the native text session"
                        : "native multiline shift+tab deactivates the native text session");

        window.Host().SetFocusControl(field);
        static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_ESCAPE, 0));
        Require(cancelCount == 1u, wrapped ? "native wrapped multiline escape invokes the cancel button" : "native multiline escape invokes the cancel button");
        Require(window.Host().GetFocusControl() == field,
                wrapped ? "native wrapped multiline escape keeps retained focus on the text field"
                        : "native multiline escape keeps retained focus on the text field");
        Require(window.Host().DebugHasActiveNativeTextInputSession(),
                wrapped ? "native wrapped multiline escape keeps the native text session active"
                        : "native multiline escape keeps the native text session active");

        static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_TAB, 0));
        Require(window.Host().GetFocusControl() == nextButton,
                wrapped ? "native wrapped multiline tab moves focus to the next control" : "native multiline tab moves focus to the next control");
        Require(! window.Host().DebugHasActiveNativeTextInputSession(),
                wrapped ? "native wrapped multiline tab deactivates the native text session" : "native multiline tab deactivates the native text session");
    };

    runCase(false);
    runCase(true);
}

void TestNativeTextInputBackendEnterInvokesDefaultButton()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    int invokeCount = 0;
    auto root       = std::make_unique<Panel>();
    auto* field     = root->AddChild<TextField>(L"alpha");
    auto* button    = root->AddChild<Button>(L"OK");
    button->SetOnClick([&] { ++invokeCount; });
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 220.0f, 44.0f));
    button->SetBounds(D2D1::RectF(12.0f, 56.0f, 120.0f, 88.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetDefaultButton(button);
    window.Host().SetFocusControl(field);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_RETURN, 0));

    Require(invokeCount == 1, "native text input enter invokes the default button for single-line fields");
    Require(field->GetText() == L"alpha", "native text input enter does not mutate single-line text");
}

void TestNativeTextInputBackendEscapeInvokesCancelButton()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    int invokeCount = 0;
    auto root       = std::make_unique<Panel>();
    auto* field     = root->AddChild<TextField>(L"alpha");
    auto* button    = root->AddChild<Button>(L"Cancel");
    button->SetOnClick([&] { ++invokeCount; });
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 220.0f, 44.0f));
    button->SetBounds(D2D1::RectF(12.0f, 56.0f, 120.0f, 88.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetCancelButton(button);
    window.Host().SetFocusControl(field);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_ESCAPE, 0));

    Require(invokeCount == 1, "native text input escape invokes the cancel button for single-line fields");
}

void TestNativeTextInputBackendRevealedMaskedFieldRemasksBeforeEscapeCancel()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    int invokeCount = 0;
    auto root       = std::make_unique<Panel>();
    auto* field     = root->AddChild<TextField>(L"secret");
    field->SetMasked(true);
    field->SetPasswordRevealState(PasswordRevealState::Visible);
    auto* button = root->AddChild<Button>(L"Cancel");
    button->SetOnClick([&] { ++invokeCount; });
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 220.0f, 44.0f));
    button->SetBounds(D2D1::RectF(12.0f, 56.0f, 120.0f, 88.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetCancelButton(button);
    window.Host().SetFocusControl(field);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_ESCAPE, 0));

    Require(invokeCount == 1, "native revealed masked field escape still invokes the cancel button");
    Require(field->GetPasswordRevealState() == PasswordRevealState::Hidden, "native revealed masked field remasks before escape cancel");

    NativeTextInputState state{};
    Require(window.Host().TryReadNativeTextInputState(field, state), "native revealed masked field exposes state after escape cancel");
    Require(state.passwordRevealState == PasswordRevealState::Hidden && state.secretVisibleDotCount == 6u,
            "native revealed masked field syncs hidden state after escape cancel");
}

void TestNativeTextInputBackendMenuKeyInvokesContextMenu()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    int contextMenuCount    = 0;
    bool keyboardInvocation = false;
    auto root               = std::make_unique<Panel>();
    auto* field             = root->AddChild<TextField>(L"alpha");
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 220.0f, 44.0f));
    field->SetOnContextMenu([&](POINT /*screenPoint*/, bool invokedByKeyboard)
    {
        ++contextMenuCount;
        keyboardInvocation = invokedByKeyboard;
    });

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_APPS, 0));

    Require(contextMenuCount == 1, "native text input menu key invokes the focused text field context menu");
    Require(keyboardInvocation, "native text input menu key reports keyboard context-menu invocation");
}

void TestNativeTextInputBackendMultilineContextMenuKeysStayOnHostHwnd()
{
    using namespace DxUi;

    const auto runScenario = [](bool wrapped, bool shiftF10)
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        RecordingContextMenuInvocation contextMenu;
        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(wrapped ? std::wstring(kWrappedMultilineClipboardTextForTest) : std::wstring(L"alpha\nbeta"));
        field->SetMultiline(true);
        const D2D1_RECT_F fieldBounds = wrapped ? D2D1::RectF(12.0f, 16.0f, 132.0f, 112.0f) : D2D1::RectF(12.0f, 16.0f, 232.0f, 112.0f);
        field->SetBounds(fieldBounds);
        field->SetOnContextMenu([&](POINT point, bool keyboardInvocation) { contextMenu.Record(point, keyboardInvocation); });

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        Require(FindTextInputBridgeEdit(window.Hwnd()) == nullptr, "native multiline context-menu route does not create a hidden bridge child");
        Require(window.Host().GetTextInputHwnd() == window.Hwnd(), "native multiline context-menu route keeps the host hwnd as the input target");

        if (shiftF10)
        {
            static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_SHIFT, 0));
            static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_F10, 0));
            static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYUP, VK_SHIFT, 0));
        }
        else
        {
            static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_APPS, 0));
        }

        Require(contextMenu.count == 1u, "native multiline context-menu key invokes the focused field menu once");
        Require(contextMenu.lastKeyboardInvocation, "native multiline context-menu key reports keyboard invocation");
        const RECT fieldScreen = DipRectToScreenRect(window, fieldBounds);
        Require(contextMenu.lastPoint.x >= fieldScreen.left && contextMenu.lastPoint.x <= fieldScreen.right,
                "native multiline context-menu key anchor stays inside the field horizontally");
        Require(contextMenu.lastPoint.y >= fieldScreen.top && contextMenu.lastPoint.y <= fieldScreen.bottom,
                "native multiline context-menu key anchor stays inside the field vertically");
        Require(window.Host().GetFocusControl() == field, "native multiline context-menu key keeps focus on the text field");

        NativeTextInputState state{};
        Require(window.Host().TryReadNativeTextInputState(field, state), "native multiline context-menu route keeps session state readable");
        Require(state.multiline, "native multiline context-menu route keeps multiline session state");
    };

    runScenario(false, false);
    runScenario(false, true);
    runScenario(true, false);
    runScenario(true, true);
}

void TestNativeTextInputBackendImeStartEndUpdatesCompositionState()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha");
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 220.0f, 44.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    NativeTextInputState state;
    Require(window.Host().TryReadNativeTextInputState(field, state), "native session state is readable before ime composition starts");
    Require(! state.compositionStartIndex.has_value() && ! state.compositionEndIndex.has_value(),
            "native session state starts without an ime composition range");

    const size_t startingCaretIndex = state.caretIndex;
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));

    Require(window.Host().TryReadNativeTextInputState(field, state), "native session state is readable after ime composition starts");
    Require(state.compositionStartIndex.has_value() && state.compositionStartIndex.value() == startingCaretIndex,
            "native ime start records the composition start at the current caret");
    Require(state.compositionEndIndex.has_value() && state.compositionEndIndex.value() == startingCaretIndex,
            "native ime start records an empty composition range at the current caret");
    Require(! state.conversionTargetStartIndex.has_value() && ! state.conversionTargetEndIndex.has_value(),
            "native ime start does not report a conversion target before composition attributes arrive");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_ENDCOMPOSITION, 0, 0));

    Require(window.Host().TryReadNativeTextInputState(field, state), "native session state is readable after ime composition ends");
    Require(! state.compositionStartIndex.has_value() && ! state.compositionEndIndex.has_value(), "native ime end clears the composition range");
    Require(! state.conversionTargetStartIndex.has_value() && ! state.conversionTargetEndIndex.has_value(),
            "native ime end clears the conversion-target range");
}

void TestNativeTextInputBackendReadOnlySuppressesImeComposition()
{
    using namespace DxUi;

    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(L"alpha");
        field->SetReadOnly(true);
        field->SetBounds(D2D1::RectF(12.0f, 16.0f, 220.0f, 44.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        NativeTextInputState state;
        Require(window.Host().TryReadNativeTextInputState(field, state), "native read-only session state is readable before ime composition starts");
        Require(state.readOnly, "native read-only session state mirrors read-only text input");

        static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));

        Require(window.Host().TryReadNativeTextInputState(field, state), "native read-only session state is readable after ime composition start");
        Require(! state.compositionStartIndex.has_value() && ! state.compositionEndIndex.has_value(),
                "native read-only text input suppresses ime composition ranges");
        Require(! state.conversionTargetStartIndex.has_value() && ! state.conversionTargetEndIndex.has_value(),
                "native read-only text input suppresses ime conversion-target ranges");
    }

    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(L"alpha");
        field->SetBounds(D2D1::RectF(12.0f, 16.0f, 220.0f, 44.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        NativeTextInputState state;
        Require(window.Host().TryReadNativeTextInputState(field, state), "native mutable session state is readable before read-only changes");
        Require(! state.readOnly && ! state.masked, "native mutable session starts editable and unmasked");

        field->SetReadOnly(true);
        Require(window.Host().TryReadNativeTextInputState(field, state), "native session state is readable after focused read-only toggle");
        Require(state.readOnly, "native session state mirrors focused read-only toggles before the next IME message");

        static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));
        Require(window.Host().TryReadNativeTextInputState(field, state), "native focused read-only toggle test reads state after IME start");
        Require(! state.compositionStartIndex.has_value() && ! state.compositionEndIndex.has_value(),
                "native focused read-only toggles suppress the next IME start message");

        field->SetReadOnly(false);
        field->SetMasked(true);
        Require(window.Host().TryReadNativeTextInputState(field, state), "native session state is readable after focused masked toggle");
        Require(! state.readOnly && state.masked, "native session state mirrors focused masked toggles before the next native input message");
    }
}

enum class EligibilityPreviewLoss
{
    None,
    BeforePreview,
    AfterPreview,
};

bool VerifyNativeImeEligibilityTransition(bool masked, EligibilityPreviewLoss simulatedLoss = EligibilityPreviewLoss::None)
{
    using namespace DxUi;

    struct Observation
    {
        bool foreground        = false;
        bool focus             = false;
        bool logical           = false;
        bool native            = false;
        size_t textLength      = 0u;
        bool base              = false;
        bool preview           = false;
        unsigned notifications = 0u;
        uint32_t losses        = 0u;
    };
    struct Attempt
    {
        const char* terminalStage = "not-attempted";
        bool activated            = false;
        bool focused              = false;
        std::array<Observation, 4> stages{};
        size_t observedStages   = 0u;
        bool cancelled          = false;
        bool quiet              = false;
        bool stateReadable      = false;
        bool policy             = false;
        bool compositionCleared = false;
        bool tsfDisconnected    = false;
    };
    constexpr int maximumRuns = 5;
    std::array<Attempt, maximumRuns> attempts{};
    size_t attemptCount = 0u;
    const auto run      = RunUntilForegroundHeld(
        [&]
    {
        Attempt& attempt = attempts[attemptCount++];
        // A discarded attempt must not leave the next one read-only/masked or carrying old composition/history.
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);
        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(L"alpha");
        field->SetBounds(D2D1::RectF(12.0f, 16.0f, 220.0f, 44.0f));
        unsigned notifications = 0u;
        field->SetOnTextChanged([&](std::wstring_view) { ++notifications; });
        window.Host().SetRoot(std::move(root));

        const uint32_t lossesBefore = window.ForegroundLossCount();
        attempt.activated           = simulatedLoss != EligibilityPreviewLoss::None || TryActivateDxUiTestWindow(window.Hwnd(), 800u, &attempt.terminalStage);
        if (simulatedLoss != EligibilityPreviewLoss::None)
            attempt.terminalStage = "simulated-nonactivating";
        const auto observe = [&](size_t stage)
        {
            attempt.observedStages = stage + 1u;
            attempt.stages[stage]  = {GetForegroundWindow() == window.Hwnd(),
                                      GetFocus() == window.Hwnd(),
                                      window.Host().GetFocusControl() == field,
                                      window.Host().DebugHasActiveNativeTextInputSession(),
                                      field->GetText().size(),
                                      field->GetText() == L"alpha",
                                      field->GetText() == L"alphadraft",
                                      notifications,
                                      window.ForegroundLossCount()};
        };
        if (! attempt.activated)
        {
            observe(0u);
            return ForegroundAttempt{window.ForegroundLossCount() != lossesBefore, window.LastForegroundThiefThreadId(), false};
        }
        window.Host().SetFocusControl(field);
        window.PumpMessages();
        attempt.focused = GetFocus() == window.Hwnd() && window.Host().DebugHasActiveNativeTextInputSession();
        observe(0u);

        static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));
        observe(1u);
        const auto loseForeground = [&]
        {
            SimulateForegroundTheftForTest(window.Hwnd(), GetCurrentThreadId());
            static_cast<void>(SetFocus(nullptr)); // The real input state must also reject the late payload.
        };
        if (attemptCount == 1u && simulatedLoss == EligibilityPreviewLoss::BeforePreview)
            loseForeground();
        NativeTextInputImePayload preview{};
        preview.hasCompositionString = true;
        preview.compositionString    = L"draft";
        window.Host().DebugSetNativeTextInputImePayloadForTest(std::move(preview));
        static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_COMPSTR));
        observe(2u);
        if (attemptCount == 1u && simulatedLoss == EligibilityPreviewLoss::AfterPreview)
            loseForeground();

        if (masked)
            field->SetMasked(true);
        else
            field->SetReadOnly(true);

        NativeTextInputState state{};
        attempt.cancelled          = field->GetText() == L"alpha";
        attempt.quiet              = notifications == 0u;
        attempt.stateReadable      = window.Host().TryReadNativeTextInputState(field, state);
        attempt.policy             = state.readOnly == ! masked && state.masked == masked;
        attempt.compositionCleared = ! state.compositionStartIndex && ! state.compositionEndIndex && ! state.compositionCursorIndex;
        attempt.tsfDisconnected    = ! window.Host().DebugHasActiveNativeTextInputTsfDocument();
        observe(3u);
        return ForegroundAttempt{window.ForegroundLossCount() != lossesBefore, window.LastForegroundThiefThreadId(), true};
    },
        maximumRuns);
    for (size_t index = 0u; index < attemptCount; ++index)
    {
        const Attempt& attempt = attempts[index];
        for (size_t stage = 0u; stage < attempt.observedStages; ++stage)
        {
            const Observation& observation = attempt.stages[stage];
            std::cerr << std::format("    [IMM-ELIGIBILITY] masked={} attempt={} activated={} terminal={} stage={} foreground={} focus={} logical={} "
                                     "native={} textLength={} base={} preview={} notifications={} losses={}\n",
                                     masked,
                                     index + 1u,
                                     attempt.activated,
                                     attempt.terminalStage,
                                     stage,
                                     observation.foreground,
                                     observation.focus,
                                     observation.logical,
                                     observation.native,
                                     observation.textLength,
                                     observation.base,
                                     observation.preview,
                                     observation.notifications,
                                     observation.losses);
        }
    }
    if (! ForegroundHeldOrSkip(run, "native text input eligibility transition"))
        return false;
    if (simulatedLoss != EligibilityPreviewLoss::None)
    {
        Require(run.runs == 2 && attemptCount == 2u, "a foreground loss during the IMM sequence discards exactly one whole attempt");
        Require(attempts[0].stages[3].losses != 0u && attempts[1].stages[0].base,
                "the discarded sequence observes the loss and the fresh attempt starts with editable base text");
        if (simulatedLoss == EligibilityPreviewLoss::BeforePreview)
            Require(! attempts[0].stages[2].preview, "a loss before payload delivery reproduces the missing-preview predicate");
        else
            Require(attempts[0].stages[2].preview, "a loss after preview does not invalidate the earlier successful preview observation");
    }
    const Attempt& accepted = attempts[attemptCount - 1u];
    Require(accepted.focused, "eligibility transition fixture owns actual keyboard focus and an active native session");
    Require(accepted.stages[2].preview, "native IMM transition fixture exposes only its active preview");
    Require(accepted.stages[2].notifications == 0u, "native IMM transition preview does not notify the model");
    Require(accepted.cancelled, "becoming read-only or masked cancels the IMM preview to its pre-composition text");
    Require(accepted.quiet, "eligibility transition cancellation does not commit the preview");
    Require(accepted.stateReadable, "native IMM transition leaves a readable field state");
    Require(accepted.policy, "native IMM transition preserves the new field policy");
    Require(accepted.compositionCleared, "eligibility transition clears native composition and caret metadata");
    if (masked)
        Require(accepted.tsfDisconnected, "masking during IMM preview disconnects the TSF document");
    return true;
}

void TestNativeTextInputImePreviewCancelsWhenFieldBecomesIneligible()
{
    const ScopedActivatingTestWindows activatingWindows;
    static_cast<void>(VerifyNativeImeEligibilityTransition(false));
    static_cast<void>(VerifyNativeImeEligibilityTransition(true));
}

void TestNativeTextInputEligibilitySequenceDiscardsLossBeforeAndAfterPreview()
{
    const ScopedNonActivatingTestWindows nonActivatingWindows;
    for (const bool masked : {false, true})
        for (const EligibilityPreviewLoss loss : {EligibilityPreviewLoss::BeforePreview, EligibilityPreviewLoss::AfterPreview})
            Require(VerifyNativeImeEligibilityTransition(masked, loss), "the controlled IMM loss retains the original preview and cancellation assertions");
}

void TestNativeTextInputZeroSizeCancelsImeAndResumesOnlyWithRetainedFocus()
{
    using namespace DxUi;

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
    class ObservedTextField final : public TextField
    {
    public:
        using TextField::GetLifetimeToken;
        using TextField::TextField;
    };
#pragma warning(pop)
    const ScopedActivatingTestWindows activatingWindows;
    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);
    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<ObservedTextField>(L"alpha");
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 220.0f, 44.0f));
    window.Host().SetRoot(std::move(root));

    // Passive, fixed-size observations distinguish setup failure from the zero-size transition below.
    // No text, window titles, provider calls, extra pumping or activation requests are collected.
    struct FocusObservation
    {
        HWND foreground         = nullptr;
        HWND focus              = nullptr;
        HWND active             = nullptr;
        DWORD foregroundProcess = 0u;
        DWORD foregroundThread  = 0u;
        RECT client{};
        bool clientReadable       = false;
        bool visible              = false;
        bool fieldAlive           = false;
        bool logicalTarget        = false;
        bool acknowledgedFocus    = false;
        bool nativeSession        = false;
        bool tsfDocument          = false;
        UINT width                = 0u;
        UINT height               = 0u;
        uint32_t foregroundLosses = 0u;
        NativeTextInputEventCounters counters{};
    };
    struct FocusAttempt
    {
        const char* terminalStage = "not-attempted";
        bool activated            = false;
        size_t observedStages     = 0u;
        std::array<FocusObservation, 4u> observations{};
    };
    constexpr int maximumRuns = 5;
    std::array<FocusAttempt, maximumRuns> attempts{};
    size_t attemptCount                    = 0u;
    const std::weak_ptr<int> fieldLifetime = field->GetLifetimeToken();
    const auto observe                     = [&]
    {
        FocusObservation result{};
        result.foreground        = GetForegroundWindow();
        result.focus             = GetFocus();
        result.active            = GetActiveWindow();
        result.foregroundThread  = GetWindowThreadProcessId(result.foreground, &result.foregroundProcess);
        result.clientReadable    = GetClientRect(window.Hwnd(), &result.client) != FALSE;
        result.visible           = IsWindowVisible(window.Hwnd()) != FALSE;
        result.fieldAlive        = ! fieldLifetime.expired();
        result.logicalTarget     = window.Host().GetFocusControl() == field;
        result.acknowledgedFocus = result.fieldAlive && field->HasFocus();
        result.nativeSession     = window.Host().DebugHasActiveNativeTextInputSession();
        result.tsfDocument       = window.Host().DebugHasActiveNativeTextInputTsfDocument();
        result.width             = window.Host().DebugGetWidthPx();
        result.height            = window.Host().DebugGetHeightPx();
        result.foregroundLosses  = window.ForegroundLossCount();
        result.counters          = window.Host().DebugGetNativeTextInputEventCounters();
        return result;
    };
    bool focused                = false;
    const auto activateAndFocus = [&]
    {
        focused                                        = false;
        FocusAttempt& attempt                          = attempts[attemptCount++];
        attempt                                        = {};
        attempt.observations[attempt.observedStages++] = observe();
        attempt.activated                              = TryActivateDxUiTestWindow(window.Hwnd(), 800u, &attempt.terminalStage);
        attempt.observations[attempt.observedStages++] = observe();
        if (! attempt.activated)
            return;
        window.Host().SetFocusControl(field);
        attempt.observations[attempt.observedStages++] = observe();
        window.PumpMessages();
        focused                                        = GetFocus() == window.Hwnd() && window.Host().DebugHasActiveNativeTextInputSession();
        attempt.observations[attempt.observedStages++] = observe();
    };
    const auto run = RunWhileForegroundHeld(window, activateAndFocus, maximumRuns);
    constexpr std::array<const char*, 4u> stageNames{"before-activation", "after-activation", "after-logical-focus", "after-pump"};
    for (size_t attemptIndex = 0u; attemptIndex < attemptCount; ++attemptIndex)
    {
        const FocusAttempt& attempt = attempts[attemptIndex];
        std::cerr << std::format("    [FOCUS-SETUP] attempt={} activated={} terminal={} target={:x} process={} thread={} sequenceHeld={}\n",
                                 attemptIndex + 1u,
                                 attempt.activated,
                                 attempt.terminalStage,
                                 reinterpret_cast<uintptr_t>(window.Hwnd()),
                                 GetCurrentProcessId(),
                                 GetCurrentThreadId(),
                                 run.held);
        for (size_t stage = 0u; stage < attempt.observedStages; ++stage)
        {
            const auto& state    = attempt.observations[stage];
            const auto& counters = state.counters;
            std::cerr << std::format(
                "    [FOCUS-SETUP] stage={} foreground={:x} foregroundProcess={} foregroundThread={} focus={:x} active={:x} "
                "clientReadable={} client={}x{} host={}x{} visible={} fieldAlive={} logicalTarget={} acknowledgedFocus={} "
                "nativeSession={} tsfDocument={} losses={} activation={} deactivation={} tsfAttempts={} tsfSuccess={} tsfFailure={} tsfDeactivation={}\n",
                stageNames[stage],
                reinterpret_cast<uintptr_t>(state.foreground),
                state.foregroundProcess,
                state.foregroundThread,
                reinterpret_cast<uintptr_t>(state.focus),
                reinterpret_cast<uintptr_t>(state.active),
                state.clientReadable,
                state.client.right - state.client.left,
                state.client.bottom - state.client.top,
                state.width,
                state.height,
                state.visible,
                state.fieldAlive,
                state.logicalTarget,
                state.acknowledgedFocus,
                state.nativeSession,
                state.tsfDocument,
                state.foregroundLosses,
                counters.activationCount,
                counters.deactivationCount,
                counters.tsfActivationAttemptCount,
                counters.tsfActivationSuccessCount,
                counters.tsfActivationFailureCount,
                counters.tsfDeactivationCount);
        }
    }
    if (! ForegroundHeldOrSkip(run, "native text input zero-size suspension"))
        return;
    Require(focused, "zero-size suspension fixture owns actual keyboard focus and an active native session");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));
    NativeTextInputImePayload preview{};
    preview.hasCompositionString = true;
    preview.compositionString    = L"draft";
    window.Host().DebugSetNativeTextInputImePayloadForTest(preview);
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_COMPSTR));
    Require(field->GetText() == L"alphadraft", "zero-size fixture starts from an active inline IMM preview");

    Require(SetWindowPos(window.Hwnd(), nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE,
            "zero-size suspension is delivered through the actual host HWND size transition");
    Require(GetFocus() == window.Hwnd(), "zero-size suspension keeps the host's actual keyboard focus for this fixture");
    Require(field->GetText() == L"alpha", "zero-size suspension cancels the IMM preview to its base text");
    Require(! window.Host().DebugHasActiveNativeTextInputSession(), "zero-size host deactivates its native text session");

    NativeTextInputImePayload latePreview{};
    latePreview.hasCompositionString = true;
    latePreview.compositionString    = L"late";
    window.Host().DebugSetNativeTextInputImePayloadForTest(latePreview);
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_COMPSTR));
    Require(field->GetText() == L"alpha", "late IMM start and composition messages cannot restore preview while the HWND is zero-sized");
    Require(! window.Host().DebugHasActiveNativeTextInputSession(), "late zero-size IMM messages cannot reactivate native text input");
    window.Host().DebugSetNativeTextInputImePayloadForTest(NativeTextInputImePayload{});
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_ENDCOMPOSITION, 0, 0));

    Require(SetWindowPos(window.Hwnd(), nullptr, 0, 0, 320, 200, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE,
            "nonzero size is restored through the actual host HWND size transition");
    window.PumpMessages();
    Require(GetFocus() == window.Hwnd(), "restoring a nonzero client size does not move keyboard focus");
    Require(window.Host().DebugHasActiveNativeTextInputSession(), "native input resumes when the host retains actual keyboard focus and becomes nonzero");
    Require(field->GetText() == L"alpha", "resuming after zero size does not reapply a cancelled preview");
}

void TestNativeTextInputHiddenHostRejectsLateImeAndDoesNotStealFocusOnShow()
{
    using namespace DxUi;

    const ScopedActivatingTestWindows activatingWindows;
    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    AttachedHostWindow focusOwner;
    static_cast<void>(ShowWindow(focusOwner.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);
    focusOwner.Host().SetTextInputBackend(TextInputBackend::Native);
    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha");
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 220.0f, 44.0f));
    window.Host().SetRoot(std::move(root));

    bool focused                = false;
    const auto activateAndFocus = [&]
    {
        if (! TryActivateDxUiTestWindow(window.Hwnd()))
            return;
        window.Host().SetFocusControl(field);
        window.PumpMessages();
        focused = GetFocus() == window.Hwnd() && window.Host().DebugHasActiveNativeTextInputSession();
    };
    if (! ForegroundHeldOrSkip(RunWhileForegroundHeld(window, activateAndFocus), "native text input hide suspension"))
        return;
    Require(focused, "hide suspension fixture owns actual keyboard focus and an active native session");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));
    NativeTextInputImePayload preview{};
    preview.hasCompositionString = true;
    preview.compositionString    = L"draft";
    window.Host().DebugSetNativeTextInputImePayloadForTest(preview);
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_COMPSTR));
    Require(field->GetText() == L"alphadraft", "hidden-host fixture starts from an active inline IMM preview");

    static_cast<void>(ShowWindow(window.Hwnd(), SW_HIDE));
    Require(field->GetText() == L"alpha", "hiding the actual HWND cancels the IMM preview to its base text");
    Require(! window.Host().DebugHasActiveNativeTextInputSession(), "hiding the actual HWND deactivates native text input");
    NativeTextInputImePayload latePreview{};
    latePreview.hasCompositionString = true;
    latePreview.compositionString    = L"late";
    window.Host().DebugSetNativeTextInputImePayloadForTest(latePreview);
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_COMPSTR));
    Require(field->GetText() == L"alpha", "late IMM messages cannot restart preview while the actual HWND is hidden");
    Require(! window.Host().DebugHasActiveNativeTextInputSession(), "late hidden-HWND IMM messages cannot reactivate native text input");
    window.Host().DebugSetNativeTextInputImePayloadForTest(NativeTextInputImePayload{});
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_ENDCOMPOSITION, 0, 0));

    const auto activateOtherWindow = [&] { static_cast<void>(TryActivateDxUiTestWindow(focusOwner.Hwnd())); };
    if (! ForegroundHeldOrSkip(RunWhileForegroundHeld(focusOwner, activateOtherWindow), "native text input hidden-window focus owner"))
        return;
    Require(GetFocus() == focusOwner.Hwnd(), "a second host owns keyboard focus before the hidden host is shown");
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.PumpMessages();
    Require(GetFocus() == focusOwner.Hwnd(), "showing the host without activation preserves the other host's keyboard focus");
    Require(! window.Host().DebugHasActiveNativeTextInputSession(), "showing an unfocused host does not resume native text input");

    bool resumed                        = false;
    const auto reactivateOriginalWindow = [&]
    {
        if (! TryActivateDxUiTestWindow(window.Hwnd()))
            return;
        window.Host().SetFocusControl(field);
        window.PumpMessages();
        resumed = GetFocus() == window.Hwnd() && window.Host().DebugHasActiveNativeTextInputSession();
    };
    if (! ForegroundHeldOrSkip(RunWhileForegroundHeld(window, reactivateOriginalWindow), "native text input visible-window resume"))
        return;
    Require(resumed, "native text input resumes after the shown host regains actual keyboard focus");
    Require(field->GetText() == L"alpha", "resuming after hide does not reapply a cancelled preview");
}

void TestNativeTextInputNewerApplicationTextWinsImmCancellation()
{
    using namespace DxUi;

    const ScopedActivatingTestWindows activatingWindows;
    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);
    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha");
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 220.0f, 44.0f));
    window.Host().SetRoot(std::move(root));

    bool focused                = false;
    const auto activateAndFocus = [&]
    {
        if (! TryActivateDxUiTestWindow(window.Hwnd()))
            return;
        window.Host().SetFocusControl(field);
        window.PumpMessages();
        focused = GetFocus() == window.Hwnd() && window.Host().DebugHasActiveNativeTextInputSession();
    };
    if (! ForegroundHeldOrSkip(RunWhileForegroundHeld(window, activateAndFocus), "native IMM application-text cancellation"))
        return;
    Require(focused, "application-text cancellation fixture owns actual keyboard focus and an active native session");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));
    NativeTextInputImePayload preview{};
    preview.hasCompositionString = true;
    preview.compositionString    = L"draft";
    window.Host().DebugSetNativeTextInputImePayloadForTest(preview);
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_COMPSTR));
    Require(field->GetText() == L"alphadraft", "application-text cancellation fixture exposes its temporary IMM preview");

    field->SetTextAndNotify(L"application text");
    Require(field->GetText() == L"application text", "application replacement becomes the current retained text during composition");
    Require(field->GetCaretIndex() == 10u && ! field->GetSelectionRange(), "application replacement retains the clamped preview caret");
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_ENDCOMPOSITION, 0, 0));
    Require(field->GetText() == L"application text", "late IMM end does not restore the older pre-composition base over newer application text");
    Require(field->GetCaretIndex() == 10u && ! field->GetSelectionRange(), "late IMM end preserves the application's current insertion point");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));
    NativeTextInputImePayload secondPreview{};
    secondPreview.hasCompositionString = true;
    secondPreview.compositionString    = L"another draft";
    window.Host().DebugSetNativeTextInputImePayloadForTest(secondPreview);
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_COMPSTR));
    Require(field->GetText() == L"applicatioanother draftn text" && field->GetCaretIndex() == 23u,
            "a second IMM preview inserts into the newer application text at its retained caret");
    field->SetTextAndNotify(L"newest application text");
    Require(field->GetText() == L"newest application text", "the second application replacement is current before native deactivation");

    Require(SetWindowPos(window.Hwnd(), nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE,
            "application-text cancellation deactivation uses the actual zero-size HWND transition");
    Require(field->GetText() == L"newest application text", "native session deactivation preserves newer application text over the active IMM preview");
}

void TestNativeTextInputBackendMaskedFieldRejectsTextServices()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);
    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"secret");
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 220.0f, 44.0f));
    field->SetMasked(true);
    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    Require(! window.Host().DebugHasActiveNativeTextInputTsfDocument(), "masked native text fields do not activate a TSF document");
    const NativeTextInputEventCounters before = window.Host().DebugGetNativeTextInputEventCounters();
    NativeTextInputState state{};
    Require(window.Host().TryReadNativeTextInputState(field, state) && state.masked, "masked text service test reads only the masked state flag");
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));
    NativeTextInputImePayload payload{};
    payload.hasCompositionString = true;
    payload.compositionString    = L"replacement";
    window.Host().DebugSetNativeTextInputImePayloadForTest(payload);
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_COMPSTR));
    Require(field->GetText() == L"secret", "masked fields reject legacy IMM previews without changing the secret");
    Require(window.Host().TryReadNativeTextInputState(field, state) && ! state.compositionStartIndex && ! state.compositionEndIndex,
            "masked fields publish no IMM composition range");
    Require(window.Host().DebugGetNativeTextInputEventCounters().tsfActivationAttemptCount == before.tsfActivationAttemptCount,
            "masked focused text does not retry TSF activation");

    wil::com_ptr_nothrow<ITextStoreACP> store;
    store.attach(CreateNativeTextInputTextStore(window.Host(), *field));
    Require(store != nullptr, "masked field store rejection test creates the defensive native adapter");
    wil::com_ptr_nothrow<ITfContextOwnerCompositionSink> compositionSink;
    RequireSucceeded(store.query_to(compositionSink.put()), "masked field adapter exposes its composition policy to TSF");
    BOOL accepted = TRUE;
    Require(compositionSink->OnStartComposition(nullptr, &accepted) == E_ACCESSDENIED && accepted == FALSE,
            "native TSF refuses composition for a masked field");
    HRESULT session = S_OK;
    RequireSucceeded(store->RequestLock(TS_LF_READWRITE | TS_LF_SYNC, &session), "masked field write-lock request reaches the adapter");
    Require(session == E_ACCESSDENIED, "native TSF cannot read or mutate a masked field through a write lock");
}

void TestNativeTextInputBackendImeStartTracksSelectedCompositionRange()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta");
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 260.0f, 44.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    field->SetSelectionRange(0u, 5u);
    window.Host().SyncTextInput(field);

    NativeTextInputState state;
    Require(window.Host().TryReadNativeTextInputState(field, state), "native selected session state is readable before ime composition");
    Require(state.selectionAnchorIndex.has_value() && state.selectionAnchorIndex.value() == 0u && state.caretIndex == 5u,
            "native selected session state mirrors the selected range before ime composition");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));

    Require(window.Host().TryReadNativeTextInputState(field, state), "native selected session state is readable after ime composition starts");
    Require(state.compositionStartIndex.has_value() && state.compositionStartIndex.value() == 0u,
            "native ime composition over selection starts at the selection start");
    Require(state.compositionEndIndex.has_value() && state.compositionEndIndex.value() == 5u,
            "native ime composition over selection ends at the selection end");
}

void TestNativeTextInputImeNoGcsFlagsCancelsOwnedPreviewAndPreservesHistory()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);
    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha");
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 220.0f, 44.0f));
    unsigned notifications = 0u;
    field->SetOnTextChanged([&](std::wstring_view) { ++notifications; });
    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    Require(field->OnChar(window.Host(), L'Q', 0u) && field->GetText() == L"alphaQ", "cancellation fixture begins with an independent typed edit");
    notifications = 0u;

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));
    NativeTextInputImePayload preview{};
    preview.hasCompositionString = true;
    preview.compositionString    = L"draft";
    window.Host().DebugSetNativeTextInputImePayloadForTest(preview);
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_COMPSTR));
    Require(field->GetText() == L"alphaQdraft" && notifications == 0u, "the cancellation fixture exposes an uncommitted preview");
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_COMPREADSTR));
    NativeTextInputState state{};
    Require(window.Host().TryReadNativeTextInputState(field, state) && state.compositionStartIndex && field->GetText() == L"alphaQdraft",
            "an IME read-string update does not cancel an existing inline preview");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, 0));
    Require(window.Host().TryReadNativeTextInputState(field, state) && state.text == L"alphaQ" && field->GetText() == L"alphaQ" && state.caretIndex == 6u,
            "no-GCS cancellation restores only the owned composition-entry text and caret");
    Require(! state.compositionStartIndex && ! state.compositionEndIndex && ! state.conversionTargetStartIndex && ! state.conversionTargetEndIndex &&
                ! state.compositionCursorIndex && state.compositionClauseBoundaries.empty() && notifications == 0u,
            "no-GCS cancellation clears every composition marker without a model commit");
    preview.hasResultString = true;
    preview.resultString    = L"late";
    window.Host().DebugSetNativeTextInputImePayloadForTest(preview);
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_RESULTSTR | GCS_COMPSTR));
    Require(field->GetText() == L"alphaQ" && notifications == 0u, "late result and preview payloads remain rejected after no-GCS cancellation");
    Require(field->OnKeyDown(window.Host(), 'Z', MK_CONTROL) && field->GetText() == L"alpha" && notifications == 1u,
            "canceling the preview preserves the earlier typed edit as the next undo unit");
}

void TestNativeTextInputBackendImeNoPayloadWithoutActiveCompositionDoesNotStartRange()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha");
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 220.0f, 44.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, 0));

    NativeTextInputState state;
    Require(window.Host().TryReadNativeTextInputState(field, state), "native session state is readable after ime composition without payload");
    Require(! state.compositionStartIndex.has_value() && ! state.compositionEndIndex.has_value(),
            "native ime composition without payload does not create a composition range without an active composition");
    Require(! state.conversionTargetStartIndex.has_value() && ! state.conversionTargetEndIndex.has_value(),
            "native ime composition without payload does not create a conversion range without an active composition");
}

void TestNativeTextInputBackendImeWindowsTrackCaretRect()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta");
    field->SetBounds(D2D1::RectF(18.0f, 14.0f, 238.0f, 42.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    field->SetSelectionRange(4u, 4u);
    window.Host().SyncTextInput(field);

    D2D1_RECT_F caretRectDip{};
    RECT caretRectClientPx{};
    Require(window.Host().DebugGetNativeTextInputCaretRect(caretRectDip, caretRectClientPx), "native ime anchor test can read the native caret rect");
    MapWindowPoints(nullptr, window.Hwnd(), reinterpret_cast<POINT*>(&caretRectClientPx), 2);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));

    const auto compositionForm = ReadTextInputCompositionFormForTest(window.Hwnd());
    Require(compositionForm.has_value(), "native ime composition form is readable from the host hwnd");
    Require(compositionForm.value().dwStyle == CFS_FORCE_POSITION, "native ime composition form forces the caret position");
    RequirePointNear(compositionForm.value().ptCurrentPos,
                     POINT{caretRectClientPx.left, caretRectClientPx.top},
                     "native ime composition point tracks the host-owned caret rect");

    const auto candidateForm = ReadTextInputCandidateFormForTest(window.Hwnd(), 0u);
    Require(candidateForm.has_value(), "native ime candidate form is readable from the host hwnd");
    Require(candidateForm.value().dwStyle == CFS_EXCLUDE, "native ime candidate form excludes the caret rect");
    RequirePointNear(candidateForm.value().ptCurrentPos,
                     POINT{caretRectClientPx.left, caretRectClientPx.bottom},
                     "native ime candidate point tracks the host-owned caret baseline");
    RequireRectNear(candidateForm.value().rcArea, caretRectClientPx, "native ime candidate exclusion rect tracks the host-owned caret rect");
}

void TestNativeTextInputBackendMultilineImeWindowsTrackCaretAcrossLines()
{
    using namespace DxUi;

    const auto runCase = [](bool wrapped)
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(wrapped ? std::wstring(kWrappedMultilineClipboardTextForTest) : std::wstring(L"alpha\nbeta\ngamma"));
        field->SetMultiline(true);
        field->SetBounds(wrapped ? D2D1::RectF(0.0f, 0.0f, 120.0f, 96.0f) : D2D1::RectF(16.0f, 18.0f, 276.0f, 162.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        const size_t firstIndex = 1u;
        D2D1_RECT_F firstCaretDip{};
        Require(field->DebugGetCaretRect(window.Host(), firstIndex, firstCaretDip),
                wrapped ? "native wrapped ime anchor test can measure the first visual-line caret"
                        : "native multiline ime anchor test can measure the first-line caret");

        std::optional<size_t> laterIndex;
        if (wrapped)
        {
            const auto text = field->GetText();
            for (size_t candidateIndex = firstIndex + 1u; candidateIndex < text.size(); ++candidateIndex)
            {
                D2D1_RECT_F candidateCaretDip{};
                Require(field->DebugGetCaretRect(window.Host(), candidateIndex, candidateCaretDip),
                        "native wrapped ime anchor test can measure candidate wrapped carets");
                if (candidateCaretDip.top > firstCaretDip.top + 1.0f)
                {
                    laterIndex = candidateIndex;
                    break;
                }
            }
            Require(laterIndex.has_value(), "native wrapped ime anchor test can locate a caret on a later wrapped visual line");
        }
        else
        {
            laterIndex = field->GetText().find(L"gamma");
            Require(laterIndex.has_value() && laterIndex.value() != std::wstring::npos, "native multiline ime anchor test can locate a later-line token");
        }

        const auto requireImeFormsAtCaret = [&](size_t caretIndex, const char* context)
        {
            const std::optional<D2D1_RECT_F> expectedCaretDip = field->TryGetTextInputCaretRect(window.Host(), caretIndex);
            Require(expectedCaretDip.has_value(), context);
            const RECT expectedCaretClientPx = DipRectToClientRect(window, expectedCaretDip.value());

            const auto compositionForm = ReadTextInputCompositionFormForTest(window.Hwnd());
            Require(compositionForm.has_value(), context);
            RequirePointNear(compositionForm.value().ptCurrentPos, POINT{expectedCaretClientPx.left, expectedCaretClientPx.top}, context);

            const auto candidateForm = ReadTextInputCandidateFormForTest(window.Hwnd(), 0u);
            Require(candidateForm.has_value(), context);
            RequirePointNear(candidateForm.value().ptCurrentPos, POINT{expectedCaretClientPx.left, expectedCaretClientPx.bottom}, context);
            RequireRectNear(candidateForm.value().rcArea, expectedCaretClientPx, context);
            return compositionForm.value().ptCurrentPos;
        };

        field->SetSelectionRange(laterIndex.value(), laterIndex.value());
        window.Host().SyncTextInput(field);
        static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));

        const POINT laterPoint = requireImeFormsAtCaret(laterIndex.value(),
                                                        wrapped ? "native wrapped ime composition/candidate forms track a later wrapped visual-line caret"
                                                                : "native multiline ime composition/candidate forms track a later logical-line caret");
        Require(laterPoint.y > static_cast<LONG>(firstCaretDip.top),
                wrapped ? "native wrapped ime anchor starts on a later visual line" : "native multiline ime anchor starts on a later logical line");

        field->SetSelectionRange(firstIndex, firstIndex);
        window.Host().SyncTextInput(field);
        NativeTextInputState currentState{};
        Require(window.Host().TryReadNativeTextInputState(field, currentState) && currentState.compositionStartIndex,
                "caret synchronization retains active composition without a synthetic cancellation message");

        const POINT firstPoint =
            requireImeFormsAtCaret(firstIndex,
                                   wrapped ? "native wrapped ime composition/candidate forms update after caret moves during composition"
                                           : "native multiline ime composition/candidate forms update after caret moves during composition");
        Require(firstPoint.y < laterPoint.y,
                wrapped ? "native wrapped ime anchor returns to the first visual line during composition"
                        : "native multiline ime anchor returns to the first logical line during composition");
    };

    runCase(false);
    runCase(true);
}

void TestNativeTextInputBackendImeWindowsUpdateWhenFocusedFieldMoves()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta");
    field->SetBounds(D2D1::RectF(18.0f, 14.0f, 238.0f, 42.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    field->SetSelectionRange(4u, 4u);
    window.Host().SyncTextInput(field);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));

    const auto beforeCompositionForm = ReadTextInputCompositionFormForTest(window.Hwnd());
    Require(beforeCompositionForm.has_value(), "native ime composition form is readable before the focused field moves");

    field->SetBounds(D2D1::RectF(58.0f, 28.0f, 278.0f, 56.0f));

    D2D1_RECT_F caretRectDip{};
    RECT caretRectClientPx{};
    Require(window.Host().DebugGetNativeTextInputCaretRect(caretRectDip, caretRectClientPx),
            "native ime moved-field test can read the moved native caret rect");
    MapWindowPoints(nullptr, window.Hwnd(), reinterpret_cast<POINT*>(&caretRectClientPx), 2);

    const auto afterCompositionForm = ReadTextInputCompositionFormForTest(window.Hwnd());
    Require(afterCompositionForm.has_value(), "native ime composition form is readable after the focused field moves");
    RequirePointNear(afterCompositionForm.value().ptCurrentPos,
                     POINT{caretRectClientPx.left, caretRectClientPx.top},
                     "native ime composition point reanchors after the focused field moves");
    Require(afterCompositionForm.value().ptCurrentPos.x > beforeCompositionForm.value().ptCurrentPos.x,
            "native ime composition point moves right with the focused field");

    const auto afterCandidateForm = ReadTextInputCandidateFormForTest(window.Hwnd(), 0u);
    Require(afterCandidateForm.has_value(), "native ime candidate form is readable after the focused field moves");
    RequirePointNear(afterCandidateForm.value().ptCurrentPos,
                     POINT{caretRectClientPx.left, caretRectClientPx.bottom},
                     "native ime candidate point reanchors after the focused field moves");
    RequireRectNear(afterCandidateForm.value().rcArea, caretRectClientPx, "native ime candidate exclusion rect reanchors after the focused field moves");
}

void TestNativeTextInputBackendMultilineImeWindowsUpdateWhenFocusedFieldMoves()
{
    using namespace DxUi;

    const auto runCase = [](bool wrapped)
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(wrapped ? std::wstring(kWrappedMultilineClipboardTextForTest) : std::wstring(L"alpha\nbeta\ngamma"));
        field->SetMultiline(true);
        field->SetBounds(wrapped ? D2D1::RectF(0.0f, 0.0f, 120.0f, 96.0f) : D2D1::RectF(16.0f, 18.0f, 276.0f, 162.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        std::optional<size_t> laterIndex;
        if (wrapped)
        {
            laterIndex = field->GetText().find(L"foxtrot");
            Require(laterIndex.has_value() && laterIndex.value() != std::wstring::npos, "native wrapped ime move test can locate a later wrapped token");
        }
        else
        {
            laterIndex = field->GetText().find(L"gamma");
            Require(laterIndex.has_value() && laterIndex.value() != std::wstring::npos, "native multiline ime move test can locate a later-line token");
        }

        field->SetSelectionRange(laterIndex.value(), laterIndex.value());
        window.Host().SyncTextInput(field);
        static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));

        const auto beforeCompositionForm = ReadTextInputCompositionFormForTest(window.Hwnd());
        Require(beforeCompositionForm.has_value(),
                wrapped ? "native wrapped ime composition form is readable before the field moves"
                        : "native multiline ime composition form is readable before the field moves");

        field->SetBounds(wrapped ? D2D1::RectF(52.0f, 48.0f, 172.0f, 144.0f) : D2D1::RectF(52.0f, 48.0f, 312.0f, 192.0f));
        window.Host().SyncTextInput(field);

        const std::optional<D2D1_RECT_F> expectedCaretDip = field->TryGetTextInputCaretRect(window.Host(), laterIndex.value());
        Require(expectedCaretDip.has_value(),
                wrapped ? "native wrapped ime move test resolves the moved caret geometry"
                        : "native multiline ime move test resolves the moved caret geometry");
        const RECT expectedCaretClientPx = DipRectToClientRect(window, expectedCaretDip.value());

        const auto afterCompositionForm = ReadTextInputCompositionFormForTest(window.Hwnd());
        Require(afterCompositionForm.has_value(),
                wrapped ? "native wrapped ime composition form remains readable after the field moves"
                        : "native multiline ime composition form remains readable after the field moves");
        RequirePointNear(afterCompositionForm.value().ptCurrentPos,
                         POINT{expectedCaretClientPx.left, expectedCaretClientPx.top},
                         wrapped ? "native wrapped ime composition point reanchors after the field moves"
                                 : "native multiline ime composition point reanchors after the field moves");
        Require(afterCompositionForm.value().ptCurrentPos.x > beforeCompositionForm.value().ptCurrentPos.x,
                wrapped ? "native wrapped ime composition point moves right with the focused field"
                        : "native multiline ime composition point moves right with the focused field");
        Require(afterCompositionForm.value().ptCurrentPos.y > beforeCompositionForm.value().ptCurrentPos.y,
                wrapped ? "native wrapped ime composition point moves down with the focused field"
                        : "native multiline ime composition point moves down with the focused field");

        const auto afterCandidateForm = ReadTextInputCandidateFormForTest(window.Hwnd(), 0u);
        Require(afterCandidateForm.has_value(),
                wrapped ? "native wrapped ime candidate form remains readable after the field moves"
                        : "native multiline ime candidate form remains readable after the field moves");
        RequirePointNear(afterCandidateForm.value().ptCurrentPos,
                         POINT{expectedCaretClientPx.left, expectedCaretClientPx.bottom},
                         wrapped ? "native wrapped ime candidate point reanchors after the field moves"
                                 : "native multiline ime candidate point reanchors after the field moves");
        RequireRectNear(afterCandidateForm.value().rcArea,
                        expectedCaretClientPx,
                        wrapped ? "native wrapped ime candidate exclusion rect reanchors after the field moves"
                                : "native multiline ime candidate exclusion rect reanchors after the field moves");
    };

    runCase(false);
    runCase(true);
}

void TestNativeTextInputBackendImeWindowsUpdateWhenEditableComboMoves()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* combo = root->AddChild<ComboBox>();
    combo->SetEditable(true);
    combo->SetBounds(D2D1::RectF(18.0f, 14.0f, 238.0f, 46.0f));
    combo->SetItems({ComboBox::Item{L"alpha", L"Alpha"}, ComboBox::Item{L"beta", L"Beta"}});
    combo->SetText(L"alpha beta");

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(combo);
    combo->SetEditableSelectionRange(4u, 4u);
    window.Host().SyncTextInput(combo);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));

    const auto beforeCandidateForm = ReadTextInputCandidateFormForTest(window.Hwnd(), 0u);
    Require(beforeCandidateForm.has_value(), "native editable combo ime candidate form is readable before the combo moves");

    combo->SetBounds(D2D1::RectF(68.0f, 32.0f, 288.0f, 64.0f));

    D2D1_RECT_F caretRectDip{};
    RECT caretRectClientPx{};
    Require(window.Host().DebugGetNativeTextInputCaretRect(caretRectDip, caretRectClientPx),
            "native editable combo ime move test can read the moved native caret rect");
    MapWindowPoints(nullptr, window.Hwnd(), reinterpret_cast<POINT*>(&caretRectClientPx), 2);

    const auto afterCompositionForm = ReadTextInputCompositionFormForTest(window.Hwnd());
    Require(afterCompositionForm.has_value(), "native editable combo ime composition form is readable after the combo moves");
    RequirePointNear(afterCompositionForm.value().ptCurrentPos,
                     POINT{caretRectClientPx.left, caretRectClientPx.top},
                     "native editable combo ime composition point reanchors after the combo moves");

    const auto afterCandidateForm = ReadTextInputCandidateFormForTest(window.Hwnd(), 0u);
    Require(afterCandidateForm.has_value(), "native editable combo ime candidate form is readable after the combo moves");
    RequirePointNear(afterCandidateForm.value().ptCurrentPos,
                     POINT{caretRectClientPx.left, caretRectClientPx.bottom},
                     "native editable combo ime candidate point reanchors after the combo moves");
    RequireRectNear(afterCandidateForm.value().rcArea, caretRectClientPx, "native editable combo ime candidate exclusion rect reanchors after the combo moves");
    Require(afterCandidateForm.value().ptCurrentPos.x > beforeCandidateForm.value().ptCurrentPos.x,
            "native editable combo ime candidate point moves right with the focused combo");
}

void TestNativeTextInputBackendImeWindowsUpdateAfterProgrammaticTextFieldCaretMove()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta gamma");
    field->SetBounds(D2D1::RectF(18.0f, 14.0f, 320.0f, 42.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    field->SetSelectionRange(0u, 0u);
    window.Host().SyncTextInput(field);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));

    const auto beforeCandidateForm = ReadTextInputCandidateFormForTest(window.Hwnd(), 0u);
    Require(beforeCandidateForm.has_value(), "native ime candidate form is readable before programmatic TextField caret movement");

    const size_t targetCaret = field->GetText().size();
    field->SetSelectionRange(targetCaret, targetCaret);

    NativeTextInputState state{};
    Require(window.Host().TryReadNativeTextInputState(field, state), "native ime programmatic TextField caret test reads native state");
    Require(state.caretIndex == targetCaret, "native ime programmatic TextField caret movement refreshes native caret state");

    const std::optional<D2D1_RECT_F> expectedCaretDip = field->TryGetTextInputCaretRect(window.Host(), targetCaret);
    Require(expectedCaretDip.has_value(), "native ime programmatic TextField caret test resolves expected caret geometry");
    const RECT expectedCaretClientPx = DipRectToClientRect(window, expectedCaretDip.value());

    const auto afterCompositionForm = ReadTextInputCompositionFormForTest(window.Hwnd());
    Require(afterCompositionForm.has_value(), "native ime composition form is readable after programmatic TextField caret movement");
    RequirePointNear(afterCompositionForm.value().ptCurrentPos,
                     POINT{expectedCaretClientPx.left, expectedCaretClientPx.top},
                     "native ime composition point reanchors after programmatic TextField caret movement");

    const auto afterCandidateForm = ReadTextInputCandidateFormForTest(window.Hwnd(), 0u);
    Require(afterCandidateForm.has_value(), "native ime candidate form is readable after programmatic TextField caret movement");
    RequirePointNear(afterCandidateForm.value().ptCurrentPos,
                     POINT{expectedCaretClientPx.left, expectedCaretClientPx.bottom},
                     "native ime candidate point reanchors after programmatic TextField caret movement");
    RequireRectNear(
        afterCandidateForm.value().rcArea, expectedCaretClientPx, "native ime candidate exclusion rect reanchors after programmatic TextField caret movement");
    Require(afterCandidateForm.value().ptCurrentPos.x > beforeCandidateForm.value().ptCurrentPos.x,
            "native ime candidate point moves right after programmatic TextField caret movement");
}

void TestNativeTextInputBackendImeWindowsUpdateAfterProgrammaticEditableComboCaretMove()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* combo = root->AddChild<ComboBox>();
    combo->SetEditable(true);
    combo->SetText(L"alpha beta gamma");
    combo->SetBounds(D2D1::RectF(18.0f, 14.0f, 320.0f, 46.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(combo);
    combo->SetEditableSelectionRange(0u, 0u);
    window.Host().SyncTextInput(combo);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));

    const auto beforeCandidateForm = ReadTextInputCandidateFormForTest(window.Hwnd(), 0u);
    Require(beforeCandidateForm.has_value(), "native editable combo ime candidate form is readable before programmatic caret movement");

    const size_t targetCaret = combo->GetText().size();
    combo->SetEditableSelectionRange(targetCaret, targetCaret);

    NativeTextInputState state{};
    Require(window.Host().TryReadNativeTextInputState(combo, state), "native editable combo ime programmatic caret test reads native state");
    Require(state.caretIndex == targetCaret, "native editable combo ime programmatic caret movement refreshes native caret state");

    const std::optional<D2D1_RECT_F> expectedCaretDip = combo->TryGetTextInputCaretRect(window.Host(), targetCaret);
    Require(expectedCaretDip.has_value(), "native editable combo ime programmatic caret test resolves expected caret geometry");
    const RECT expectedCaretClientPx = DipRectToClientRect(window, expectedCaretDip.value());

    const auto afterCompositionForm = ReadTextInputCompositionFormForTest(window.Hwnd());
    Require(afterCompositionForm.has_value(), "native editable combo ime composition form is readable after programmatic caret movement");
    RequirePointNear(afterCompositionForm.value().ptCurrentPos,
                     POINT{expectedCaretClientPx.left, expectedCaretClientPx.top},
                     "native editable combo ime composition point reanchors after programmatic caret movement");

    const auto afterCandidateForm = ReadTextInputCandidateFormForTest(window.Hwnd(), 0u);
    Require(afterCandidateForm.has_value(), "native editable combo ime candidate form is readable after programmatic caret movement");
    RequirePointNear(afterCandidateForm.value().ptCurrentPos,
                     POINT{expectedCaretClientPx.left, expectedCaretClientPx.bottom},
                     "native editable combo ime candidate point reanchors after programmatic caret movement");
    RequireRectNear(afterCandidateForm.value().rcArea,
                    expectedCaretClientPx,
                    "native editable combo ime candidate exclusion rect reanchors after programmatic caret movement");
    Require(afterCandidateForm.value().ptCurrentPos.x > beforeCandidateForm.value().ptCurrentPos.x,
            "native editable combo ime candidate point moves right after programmatic caret movement");
}

void TestNativeTextInputBackendImeWindowsUpdateAfterFocusedTextFieldPaddingChange()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta gamma");
    field->SetBounds(D2D1::RectF(18.0f, 14.0f, 320.0f, 42.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    field->SetSelectionRange(5u, 5u);
    window.Host().SyncTextInput(field);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));

    const auto beforeCandidateForm = ReadTextInputCandidateFormForTest(window.Hwnd(), 0u);
    Require(beforeCandidateForm.has_value(), "native ime candidate form is readable before focused TextField padding changes");

    field->SetHorizontalTextPadding(26.0f, 8.0f);
    field->SetVerticalTextPadding(12.0f, 4.0f);

    const std::optional<D2D1_RECT_F> expectedCaretDip = field->TryGetTextInputCaretRect(window.Host(), 5u);
    Require(expectedCaretDip.has_value(), "native ime TextField padding test resolves expected caret geometry");
    const RECT expectedCaretClientPx = DipRectToClientRect(window, expectedCaretDip.value());

    const auto afterCompositionForm = ReadTextInputCompositionFormForTest(window.Hwnd());
    Require(afterCompositionForm.has_value(), "native ime composition form is readable after focused TextField padding changes");
    RequirePointNear(afterCompositionForm.value().ptCurrentPos,
                     POINT{expectedCaretClientPx.left, expectedCaretClientPx.top},
                     "native ime composition point reanchors after focused TextField padding changes");

    const auto afterCandidateForm = ReadTextInputCandidateFormForTest(window.Hwnd(), 0u);
    Require(afterCandidateForm.has_value(), "native ime candidate form is readable after focused TextField padding changes");
    RequirePointNear(afterCandidateForm.value().ptCurrentPos,
                     POINT{expectedCaretClientPx.left, expectedCaretClientPx.bottom},
                     "native ime candidate point reanchors after focused TextField padding changes");
    RequireRectNear(
        afterCandidateForm.value().rcArea, expectedCaretClientPx, "native ime candidate exclusion rect reanchors after focused TextField padding changes");
    Require(afterCandidateForm.value().ptCurrentPos.x > beforeCandidateForm.value().ptCurrentPos.x,
            "native ime candidate point moves right after focused TextField padding changes");
}

void TestNativeTextInputBackendImeWindowsUpdateAfterFocusedEditableComboDensityChange()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* combo = root->AddChild<ComboBox>();
    combo->SetEditable(true);
    combo->SetText(L"alpha beta gamma delta epsilon zeta");
    combo->SetBounds(D2D1::RectF(18.0f, 14.0f, 150.0f, 46.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(combo);
    combo->SetEditableSelectionRange(combo->GetText().size(), combo->GetText().size());
    window.Host().SyncTextInput(combo);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));

    const auto beforeCandidateForm = ReadTextInputCandidateFormForTest(window.Hwnd(), 0u);
    Require(beforeCandidateForm.has_value(), "native editable combo ime candidate form is readable before density changes");

    ThemePalette compactTheme = window.Host().GetTheme();
    compactTheme.density      = Density::Compact;
    window.Host().SetTheme(compactTheme);

    const std::optional<D2D1_RECT_F> expectedCaretDip = combo->TryGetTextInputCaretRect(window.Host(), combo->GetText().size());
    Require(expectedCaretDip.has_value(), "native ime editable combo density test resolves expected caret geometry");
    const RECT expectedCaretClientPx = DipRectToClientRect(window, expectedCaretDip.value());

    const auto afterCompositionForm = ReadTextInputCompositionFormForTest(window.Hwnd());
    Require(afterCompositionForm.has_value(), "native editable combo ime composition form is readable after density changes");
    RequirePointNear(afterCompositionForm.value().ptCurrentPos,
                     POINT{expectedCaretClientPx.left, expectedCaretClientPx.top},
                     "native editable combo ime composition point reanchors after density changes");

    const auto afterCandidateForm = ReadTextInputCandidateFormForTest(window.Hwnd(), 0u);
    Require(afterCandidateForm.has_value(), "native editable combo ime candidate form is readable after density changes");
    RequirePointNear(afterCandidateForm.value().ptCurrentPos,
                     POINT{expectedCaretClientPx.left, expectedCaretClientPx.bottom},
                     "native editable combo ime candidate point reanchors after density changes");
    RequireRectNear(
        afterCandidateForm.value().rcArea, expectedCaretClientPx, "native editable combo ime candidate exclusion rect reanchors after density changes");
    Require(afterCandidateForm.value().rcArea.right > beforeCandidateForm.value().rcArea.right,
            "native editable combo ime candidate exclusion rect widens with compact density text viewport");
}

void TestNativeTextInputBackendImeWindowsUpdateAfterDpiChange()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta");
    field->SetBounds(D2D1::RectF(18.0f, 14.0f, 238.0f, 42.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    field->SetSelectionRange(4u, 4u);
    window.Host().SyncTextInput(field);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));

    D2D1_RECT_F beforeCaretRectDip{};
    RECT beforeCaretClientPx{};
    Require(window.Host().DebugGetNativeTextInputCaretRect(beforeCaretRectDip, beforeCaretClientPx),
            "native ime dpi test can read the native caret before dpi change");
    MapWindowPoints(nullptr, window.Hwnd(), reinterpret_cast<POINT*>(&beforeCaretClientPx), 2);

    RECT windowRect{};
    Require(GetWindowRect(window.Hwnd(), &windowRect) != FALSE, "native ime dpi test can read the attached window rect");
    const LONG windowWidthPx  = std::max<LONG>(1, windowRect.right - windowRect.left);
    const LONG windowHeightPx = std::max<LONG>(1, windowRect.bottom - windowRect.top);
    RECT suggestedRect{windowRect.left,
                       windowRect.top,
                       windowRect.left + MulDiv(windowWidthPx, 144, USER_DEFAULT_SCREEN_DPI),
                       windowRect.top + MulDiv(windowHeightPx, 144, USER_DEFAULT_SCREEN_DPI)};

    bool handled = false;
    static_cast<void>(window.Host().HandleMessage(window.Hwnd(), WM_DPICHANGED, MAKELONG(144u, 144u), reinterpret_cast<LPARAM>(&suggestedRect), handled));
    Require(handled, "native ime dpi test handles WM_DPICHANGED");

    D2D1_RECT_F afterCaretRectDip{};
    RECT afterCaretClientPx{};
    Require(window.Host().DebugGetNativeTextInputCaretRect(afterCaretRectDip, afterCaretClientPx),
            "native ime dpi test can read the native caret after dpi change");
    MapWindowPoints(nullptr, window.Hwnd(), reinterpret_cast<POINT*>(&afterCaretClientPx), 2);
    Require(afterCaretClientPx.left > beforeCaretClientPx.left, "native ime caret client anchor scales after dpi change");

    const auto afterCompositionForm = ReadTextInputCompositionFormForTest(window.Hwnd());
    Require(afterCompositionForm.has_value(), "native ime composition form is readable after dpi change");
    RequirePointNear(afterCompositionForm.value().ptCurrentPos,
                     POINT{afterCaretClientPx.left, afterCaretClientPx.top},
                     "native ime composition point reanchors after dpi change");

    const auto afterCandidateForm = ReadTextInputCandidateFormForTest(window.Hwnd(), 0u);
    Require(afterCandidateForm.has_value(), "native ime candidate form is readable after dpi change");
    RequirePointNear(afterCandidateForm.value().ptCurrentPos,
                     POINT{afterCaretClientPx.left, afterCaretClientPx.bottom},
                     "native ime candidate point reanchors after dpi change");
    RequireRectNear(afterCandidateForm.value().rcArea, afterCaretClientPx, "native ime candidate exclusion rect reanchors after dpi change");
}

void TestNativeTextInputBackendImeWindowsUpdateAfterMultilineScroll()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"line 1\nline 2\nline 3\nline 4\nline 5\nline 6");
    field->SetMultiline(true);
    field->SetBounds(D2D1::RectF(18.0f, 14.0f, 238.0f, 74.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    field->SetSelectionRange(field->GetText().size(), field->GetText().size());
    window.Host().SyncTextInput(field);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));

    const auto beforeCandidateForm = ReadTextInputCandidateFormForTest(window.Hwnd(), 0u);
    Require(beforeCandidateForm.has_value(), "native ime candidate form is readable before multiline scroll");

    Require(field->OnMouseWheel(window.Host(), D2D1::Point2F(32.0f, 32.0f), -static_cast<float>(WHEEL_DELTA), 0u),
            "native multiline text field handles mouse-wheel scrolling during IME composition");

    D2D1_RECT_F afterCaretRectDip{};
    RECT afterCaretClientPx{};
    Require(window.Host().DebugGetNativeTextInputCaretRect(afterCaretRectDip, afterCaretClientPx),
            "native ime multiline scroll test can read the scrolled native caret");
    MapWindowPoints(nullptr, window.Hwnd(), reinterpret_cast<POINT*>(&afterCaretClientPx), 2);

    const auto afterCompositionForm = ReadTextInputCompositionFormForTest(window.Hwnd());
    Require(afterCompositionForm.has_value(), "native ime composition form is readable after multiline scroll");
    RequirePointNear(afterCompositionForm.value().ptCurrentPos,
                     POINT{afterCaretClientPx.left, afterCaretClientPx.top},
                     "native ime composition point reanchors after multiline scroll");

    const auto afterCandidateForm = ReadTextInputCandidateFormForTest(window.Hwnd(), 0u);
    Require(afterCandidateForm.has_value(), "native ime candidate form is readable after multiline scroll");
    RequirePointNear(afterCandidateForm.value().ptCurrentPos,
                     POINT{afterCaretClientPx.left, afterCaretClientPx.bottom},
                     "native ime candidate point reanchors after multiline scroll");
    RequireRectNear(afterCandidateForm.value().rcArea, afterCaretClientPx, "native ime candidate exclusion rect reanchors after multiline scroll");
    Require(afterCandidateForm.value().ptCurrentPos.y != beforeCandidateForm.value().ptCurrentPos.y,
            "native ime candidate point changes when multiline scrolling shifts the caret viewport");
}

void TestNativeTextInputBackendImeResultPayloadCommitsSelectionReplacement()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta");
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 260.0f, 44.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    field->SetSelectionRange(0u, 5u);
    window.Host().SyncTextInput(field);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));

    NativeTextInputImePayload previewPayload;
    previewPayload.hasCompositionString = true;
    previewPayload.compositionString    = L"draft";
    window.Host().DebugSetNativeTextInputImePayloadForTest(previewPayload);
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_COMPSTR));

    Require(field->GetText() == L"draft beta", "native ime preview replaces the active selected composition range");

    NativeTextInputImePayload payload;
    payload.hasResultString = true;
    payload.resultString    = L"kana";
    window.Host().DebugSetNativeTextInputImePayloadForTest(payload);
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_RESULTSTR));

    NativeTextInputState state;
    Require(field->GetText() == L"kana beta", "native ime result payload replaces the active selected composition range");
    Require(window.Host().TryReadNativeTextInputState(field, state), "native ime result payload leaves readable native session state");
    Require(state.text == field->GetText(), "native ime result payload syncs retained text into native state");
    Require(state.caretIndex == 4u, "native ime result payload places the caret after the committed result");
    Require(! state.selectionAnchorIndex.has_value(), "native ime result payload clears the replaced selection");
    Require(! state.compositionStartIndex.has_value() && ! state.compositionEndIndex.has_value(),
            "native ime result payload clears the active composition range");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_ENDCOMPOSITION, 0, 0));

    Require(field->GetText() == L"kana beta", "native ime end after result commit keeps the committed text");
    Require(window.Host().TryReadNativeTextInputState(field, state), "native ime end after result commit leaves readable native session state");
    Require(state.text == field->GetText(), "native ime end after result commit keeps native state synchronized with retained text");
}

bool VerifyNativeImeUndoGrouping(bool simulateFirstLoss, bool simulateFirstRefusal = false)
{
    using namespace DxUi;

    Require((! simulateFirstLoss && ! simulateFirstRefusal) || ! DxUiTestWindowsCanActivateFlag(),
            "the forced IME setup disturbance uses an explicitly nonactivating window fixture");

    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);
        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>();
        field->SetBounds(D2D1::RectF(12.0f, 16.0f, 220.0f, 44.0f));
        unsigned notifications = 0u;
        field->SetOnTextChanged([&notifications](std::wstring_view) { ++notifications; });
        window.Host().SetRoot(std::move(root));

        struct SetupAttempt
        {
            DxUiActivationObservation activation{};
            const char* terminalStage = "not-attempted";
            bool activated            = false;
            bool onChar               = false;
            size_t beforeLength       = 0u;
            bool beforeOneA           = false;
            size_t typedLength        = 0u;
            size_t pumpedLength       = 0u;
            bool typedOneA            = false;
            bool pumpedOneA           = false;
            HWND foreground           = nullptr;
            HWND focus                = nullptr;
            DWORD foregroundProcess   = 0u;
            bool logicalTarget        = false;
            bool nativeSession        = false;
            uint32_t foregroundLosses = 0u;
        };
        constexpr int maximumRuns = 5;
        std::array<SetupAttempt, maximumRuns> attempts{};
        size_t attemptCount        = 0u;
        bool setup                 = false;
        bool discardedTextSurvived = false;
        const auto focusAndType    = [&]
        {
            const uint32_t lossesBefore = window.ForegroundLossCount();
            SetupAttempt& attempt       = attempts[attemptCount++];
            attempt.beforeLength        = field->GetText().size();
            attempt.beforeOneA          = field->GetText() == L"a";
            setup                       = false;
            notifications               = 0u;
            attempt.activated           = (simulateFirstRefusal && attemptCount == 1u)
                                              ? false
                                              : (simulateFirstLoss || simulateFirstRefusal ||
                                                 TryActivateDxUiTestWindow(window.Hwnd(), 800u, &attempt.terminalStage, &attempt.activation));
            if (simulateFirstRefusal && attemptCount == 1u)
                attempt.terminalStage = "simulated-initial-refusal";
            else if (simulateFirstLoss || simulateFirstRefusal)
                attempt.terminalStage = "simulated-nonactivating";
            const auto observe = [&]
            {
                attempt.foreground = GetForegroundWindow();
                attempt.focus      = GetFocus();
                static_cast<void>(GetWindowThreadProcessId(attempt.foreground, &attempt.foregroundProcess));
                attempt.logicalTarget    = window.Host().GetFocusControl() == field;
                attempt.nativeSession    = window.Host().DebugHasActiveNativeTextInputSession();
                attempt.foregroundLosses = window.ForegroundLossCount();
            };
            if (! attempt.activated)
            {
                observe();
                return ForegroundAttempt{window.ForegroundLossCount() != lossesBefore, window.LastForegroundThiefThreadId(), false};
            }
            field->SetText(L"");
            window.Host().SetFocusControl(field);
            setup               = field->OnChar(window.Host(), L'a', 0u);
            attempt.onChar      = setup;
            attempt.typedLength = field->GetText().size();
            attempt.typedOneA   = field->GetText() == L"a";
            if (simulateFirstLoss && attemptCount == 1u)
            {
                SimulateForegroundTheftForTest(window.Hwnd(), GetCurrentThreadId());
                discardedTextSurvived = field->GetText() == L"a";
            }
            window.PumpMessages();
            attempt.pumpedLength = field->GetText().size();
            attempt.pumpedOneA   = field->GetText() == L"a";
            observe();
            return ForegroundAttempt{window.ForegroundLossCount() != lossesBefore, window.LastForegroundThiefThreadId(), true};
        };
        const auto run = RunUntilForegroundHeld(focusAndType, maximumRuns);
        for (size_t index = 0u; index < attemptCount; ++index)
        {
            const auto& attempt = attempts[index];
            PrintDxUiActivationObservation(attempt.activation, "ime-undo", index + 1u);
            std::cerr << std::format("    [IME-UNDO-SETUP] attempt={} activated={} terminal={} onChar={} textLengths={}/{}/{} oneA={}/{} "
                                     "foreground={:x} foregroundProcess={} focus={:x} target={:x} logicalTarget={} nativeSession={} losses={} sequenceHeld={} "
                                     "finalNotifications={}\n",
                                     index + 1u,
                                     attempt.activated,
                                     attempt.terminalStage,
                                     attempt.onChar,
                                     attempt.beforeLength,
                                     attempt.typedLength,
                                     attempt.pumpedLength,
                                     attempt.typedOneA,
                                     attempt.pumpedOneA,
                                     reinterpret_cast<uintptr_t>(attempt.foreground),
                                     attempt.foregroundProcess,
                                     reinterpret_cast<uintptr_t>(attempt.focus),
                                     reinterpret_cast<uintptr_t>(window.Hwnd()),
                                     attempt.logicalTarget,
                                     attempt.nativeSession,
                                     attempt.foregroundLosses,
                                     run.held,
                                     notifications);
        }
        if (! ForegroundHeldOrSkip(run, "native IME composition undo grouping"))
            return false;
        if (simulateFirstLoss)
        {
            Require(run.runs == 2 && attemptCount == 2u, "the forced first IME setup loss retries exactly once");
            Require(discardedTextSurvived && attempts[1].beforeOneA, "the discarded direct edit survives foreground loss until the next setup resets it");
        }
        if (simulateFirstRefusal)
        {
            Require(run.runs == 2 && attemptCount == 2u && ! attempts[0].activated && ! attempts[0].onChar && attempts[0].foregroundLosses == 0u &&
                        attempts[0].typedLength == 0u && attempts[1].activated,
                    "initial refusal without a loss event retries once before the original edit and undo assertions");
        }
        Require(setup && field->GetText() == L"a", "undo fixture creates one earlier independent typed edit");
        Require(GetFocus() == window.Hwnd() && window.Host().DebugHasActiveNativeTextInputSession(),
                "native IME undo grouping owns thread keyboard focus and an active native session");
        notifications = 0u;

        static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));
        NativeTextInputImePayload firstPreview{};
        firstPreview.hasCompositionString = true;
        firstPreview.compositionString    = L"draft";
        window.Host().DebugSetNativeTextInputImePayloadForTest(firstPreview);
        static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_COMPSTR));
        NativeTextInputImePayload finalPreview{};
        finalPreview.hasCompositionString = true;
        finalPreview.compositionString    = L"result";
        window.Host().DebugSetNativeTextInputImePayloadForTest(finalPreview);
        static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_COMPSTR));
        Require(field->GetText() == L"aresult" && notifications == 0u, "several IME previews remain uncommitted model state");

        NativeTextInputImePayload result{};
        result.hasResultString = true;
        result.resultString    = L"result";
        window.Host().DebugSetNativeTextInputImePayloadForTest(result);
        static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_RESULTSTR));
        Require(field->GetText() == L"aresult" && notifications == 1u, "a result equal to the final preview emits exactly one model notification");
        static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_ENDCOMPOSITION, 0, 0));

        Require(field->OnKeyDown(window.Host(), 'Z', MK_CONTROL), "committed IMM composition can be undone");
        Require(field->GetText() == L"a", "the first undo removes the complete composition and restores composition-entry text");
        Require(field->OnKeyDown(window.Host(), 'Z', MK_CONTROL), "the earlier typed edit remains independently undoable");
        Require(field->GetText().empty(), "the second undo removes only the earlier typed edit");
        if (simulateFirstLoss)
        {
            const unsigned previousNotifications = notifications;
            Require(! field->OnKeyDown(window.Host(), 'Z', MK_CONTROL), "the discarded setup leaves no earlier direct edit to undo");
            Require(field->GetText().empty() && notifications == previousNotifications,
                    "an empty undo history preserves text and emits no additional notification");
        }
    }

    return true;
}

void TestNativeImeUndoGroupingResetsDiscardedForegroundAttempt()
{
    const ScopedNonActivatingTestWindows nonActivatingWindows;
    Require(VerifyNativeImeUndoGrouping(true), "the forced first IME setup loss completes the original composition and two-undo assertions");
}

void TestNativeImeUndoGroupingRetriesInitialActivationRefusal()
{
    const ScopedNonActivatingTestWindows nonActivatingWindows;
    Require(VerifyNativeImeUndoGrouping(false, true), "an initial activation refusal preserves the original composition and two-undo assertions");
}

void TestNativeImeCommitOwnsOneUndoUnitAndLateResultPreservesApplicationText()
{
    using namespace DxUi;

    if (! VerifyNativeImeUndoGrouping(false))
        return;

    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);
        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(L"alpha");
        field->SetBounds(D2D1::RectF(12.0f, 16.0f, 220.0f, 44.0f));
        unsigned notifications = 0u;
        field->SetOnTextChanged([&notifications](std::wstring_view) { ++notifications; });
        window.Host().SetRoot(std::move(root));

        bool focused                = false;
        const auto activateAndFocus = [&]
        {
            if (! TryActivateDxUiTestWindow(window.Hwnd()))
                return;
            window.Host().SetFocusControl(field);
            window.PumpMessages();
            focused = GetFocus() == window.Hwnd();
        };
        if (! ForegroundHeldOrSkip(RunWhileForegroundHeld(window, activateAndFocus), "native late IMM result cancellation"))
            return;
        Require(focused, "late-result fixture owns actual keyboard focus");

        static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));
        NativeTextInputImePayload preview{};
        preview.hasCompositionString = true;
        preview.compositionString    = L"draft";
        window.Host().DebugSetNativeTextInputImePayloadForTest(preview);
        static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_COMPSTR));
        Require(field->GetText() == L"alphadraft" && notifications == 0u, "late-result fixture has an active uncommitted preview");

        field->SetTextAndNotify(L"application replacement");
        Require(field->GetText() == L"application replacement" && notifications == 1u, "new application text replaces the active IMM preview");
        NativeTextInputImePayload lateResult{};
        lateResult.hasResultString = true;
        lateResult.resultString    = L"stale result";
        window.Host().DebugSetNativeTextInputImePayloadForTest(lateResult);
        static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_RESULTSTR));
        Require(field->GetText() == L"application replacement" && notifications == 1u, "late IMM RESULTSTR cannot overwrite a newer application replacement");
    }
}

void TestNativeImeResultCallbacksPreserveNewerTextAndComposition()
{
    using namespace DxUi;

    enum class CallbackAction
    {
        Synchronize,
        ReplaceText,
        RestartComposition,
        FocusOtherEditor
    };
    for (const bool continues : {false, true})
    {
        for (const CallbackAction action :
             {CallbackAction::Synchronize, CallbackAction::ReplaceText, CallbackAction::RestartComposition, CallbackAction::FocusOtherEditor})
        {
            AttachedHostWindow window;
            static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
            window.Host().SetTextInputBackend(TextInputBackend::Native);
            auto root   = std::make_unique<Panel>();
            auto* field = root->AddChild<TextField>(L"alpha");
            auto* other = root->AddChild<TextField>(L"other");
            field->SetBounds(D2D1::RectF(12.0f, 16.0f, 220.0f, 44.0f));
            other->SetBounds(D2D1::RectF(12.0f, 56.0f, 220.0f, 84.0f));
            window.Host().SetRoot(std::move(root));
            window.Host().SetFocusControl(field);

            unsigned notifications   = 0u;
            bool callbackTextCorrect = false;
            field->SetOnTextChanged([&](std::wstring_view text)
            {
                ++notifications;
                callbackTextCorrect = text == L"alphaR";
                if (action == CallbackAction::Synchronize)
                {
                    window.Host().SyncTextInput(field);
                    return;
                }
                if (action == CallbackAction::FocusOtherEditor)
                    window.Host().SetFocusControl(other);
                else
                    field->SetText(L"winner");
                if (action == CallbackAction::ReplaceText)
                    return;
                static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));
                NativeTextInputImePayload nested{};
                nested.hasCompositionString = true;
                nested.compositionString    = L"nested";
                window.Host().DebugSetNativeTextInputImePayloadForTest(nested);
                static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_COMPSTR));
            });

            static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));
            NativeTextInputImePayload preview{};
            preview.hasCompositionString = true;
            preview.compositionString    = L"draft";
            window.Host().DebugSetNativeTextInputImePayloadForTest(preview);
            static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_COMPSTR));
            Require(field->GetText() == L"alphadraft" && notifications == 0u, "the callback fixture begins with an uncommitted preview");

            NativeTextInputImePayload result{};
            result.hasResultString      = true;
            result.resultString         = L"R";
            result.hasCompositionString = continues;
            result.compositionString    = L"outer preview";
            window.Host().DebugSetNativeTextInputImePayloadForTest(result);
            static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_RESULTSTR | (continues ? GCS_COMPSTR : 0)));
            Require(notifications == 1u, "the IMM result invokes the application callback once");
            Require(callbackTextCorrect, "the result callback receives the complete committed text");
            if (action == CallbackAction::FocusOtherEditor)
                Require(field->GetText() == L"alphaR", "focus transfer from the result callback preserves the committed result in the old editor");
            TextField* const winner = action == CallbackAction::FocusOtherEditor ? other : field;
            NativeTextInputState state{};
            Require(window.Host().TryReadNativeTextInputState(winner, state), "the callback's current editor retains readable native state");
            if (action == CallbackAction::Synchronize)
            {
                Require(field->GetText() == (continues ? L"alphaRouter preview" : L"alphaR"),
                        "ordinary callback synchronization preserves the result and its continuing preview");
                Require(state.compositionStartIndex.has_value() == continues, "ordinary callback synchronization preserves correct composition ownership");
            }
            else if (action == CallbackAction::ReplaceText)
            {
                Require(field->GetText() == L"winner" && state.text == L"winner" && ! state.compositionStartIndex && ! state.compositionEndIndex,
                        "application replacement cancels ranges and rejects the old message's continuing preview");
                NativeTextInputImePayload late{};
                late.hasResultString = true;
                late.resultString    = L"late";
                window.Host().DebugSetNativeTextInputImePayloadForTest(late);
                static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_RESULTSTR));
                Require(field->GetText() == L"winner" && notifications == 1u, "a late result cannot commit into the application's replacement");
            }
            else
            {
                const std::wstring_view expected = action == CallbackAction::FocusOtherEditor ? L"othernested" : L"winnernested";
                Require(winner->GetText() == expected && state.text == expected && state.compositionStartIndex && state.compositionEndIndex,
                        "the callback's newer composition survives old result publication and cleanup");
                Require(state.compositionStartIndex == (action == CallbackAction::FocusOtherEditor ? 5u : 6u) && state.compositionEndIndex == expected.size(),
                        "the newer composition retains its own base range rather than the older result range");
            }
            static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_ENDCOMPOSITION, 0, 0));
            const std::wstring_view expectedBase = action == CallbackAction::FocusOtherEditor ? L"other"
                                                   : action == CallbackAction::Synchronize    ? L"alphaR"
                                                                                              : L"winner";
            Require(winner->GetText() == expectedBase, "ending the current composition restores only its own entry text");
        }
    }
}

void TestNativeImeCancellationCallbacksPreserveNewerState()
{
    using namespace DxUi;
    if (! nativeTextFatalCase)
        for (const auto* name : {L"native-ime-export-callback", L"native-ime-replace-callback", L"native-ime-replace-allocation"})
            Require(DxUiFailureTests::ExpectFatalChild(name), "IME export callback failure is fatal in its owned child");

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);
    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<ReentrantExportTextField>(L"alpha");
    auto* other = root->AddChild<TextField>(L"other");
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 220.0f, 44.0f));
    other->SetBounds(D2D1::RectF(12.0f, 56.0f, 220.0f, 84.0f));
    window.Host().SetRoot(std::move(root));

    bool focused                = false;
    const auto activateAndFocus = [&]
    {
        if (! TryActivateDxUiTestWindow(window.Hwnd()))
            return;
        window.Host().SetFocusControl(field);
        window.PumpMessages();
        focused = GetFocus() == window.Hwnd() && window.Host().DebugHasActiveNativeTextInputSession();
    };
    if (! ForegroundHeldOrSkip(RunWhileForegroundHeld(window, activateAndFocus), "native IME cancellation reentrant control callbacks"))
        return;
    Require(focused, "IME cancellation callback fixture owns an active native text session");

    const auto beginPreview = [&]
    {
        field->SetText(L"alpha");
        window.Host().SetFocusControl(field);
        window.Host().SyncTextInput(field);
        static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));
        NativeTextInputImePayload preview{};
        preview.hasCompositionString = true;
        preview.compositionString    = L"draft";
        window.Host().DebugSetNativeTextInputImePayloadForTest(preview);
        static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_COMPSTR));
        Require(field->GetText() == L"alphadraft", "cancellation callback fixture starts from the owned IMM preview");
    };

    // Export returns the old preview, then application synchronization publishes newer text into the cache.
    beginPreview();
    field->onExport = [&]
    {
        field->SetText(L"application");
        window.Host().SyncTextInput(field);
    };
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_ENDCOMPOSITION, 0, 0));
    NativeTextInputState state{};
    Require(field->GetText() == L"application", "cancellation does not import the stale base after same-editor application text wins");
    Require(window.Host().TryReadNativeTextInputState(field, state) && state.text == L"application" && ! state.compositionStartIndex &&
                ! state.compositionEndIndex,
            "same-editor callback synchronization keeps its newer native cache and cleared composition ranges");

    // A nested fresh START and preview replace the cancelled generation on the same HWND and control.
    beginPreview();
    field->onExport = [&]
    {
        static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));
        NativeTextInputImePayload successor{};
        successor.hasCompositionString = true;
        successor.compositionString    = L"next";
        window.Host().DebugSetNativeTextInputImePayloadForTest(successor);
        static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_COMPSTR));
    };
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_ENDCOMPOSITION, 0, 0));
    Require(field->GetText() == L"alphadraftnext", "old cancellation does not overwrite the same-control successor preview");
    Require(window.Host().TryReadNativeTextInputState(field, state) && state.text == L"alphadraftnext" && state.compositionStartIndex &&
                state.compositionEndIndex,
            "same-control successor composition retains its own active native state");
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_ENDCOMPOSITION, 0, 0));
    Require(field->GetText() == L"alphadraft", "the successor cancellation restores only its own entry state");

    // The callback can replace the root and destroy the control whose virtual Export is still returning.
    window.Host().SetFocusControl(field);
    window.Host().SyncTextInput(field);
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));
    NativeTextInputImePayload destructionPreview{};
    destructionPreview.hasCompositionString = true;
    destructionPreview.compositionString    = L"draft";
    window.Host().DebugSetNativeTextInputImePayloadForTest(destructionPreview);
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_COMPSTR));
    auto replacementRoot = std::make_unique<Panel>();
    auto* replacement    = replacementRoot->AddChild<TextField>(L"replacement");
    replacement->SetBounds(D2D1::RectF(12.0f, 16.0f, 220.0f, 44.0f));
    field->onExport = [&]
    {
        window.Host().SetRoot(std::move(replacementRoot));
        window.Host().SetFocusControl(replacement);
    };
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_ENDCOMPOSITION, 0, 0));
    Require(window.Host().GetFocusControl() == replacement && replacement->GetText() == L"replacement",
            "cancellation does not use the destroyed control after its Export callback replaces the root");
    Require(window.Host().TryReadNativeTextInputState(replacement, state) && state.text == L"replacement",
            "root replacement during Export retains the successor native session");
}

void TestNativeTextInputProviderExposesImeTextEditRanges()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);
    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta");
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 32.0f));
    window.Host().SetRoot(std::move(root));

    bool focused                = false;
    const auto activateAndFocus = [&]
    {
        if (! TryActivateDxUiTestWindow(window.Hwnd()))
            return;
        window.Host().SetFocusControl(field);
        field->SetSelectionRange(5u, 5u);
        window.Host().SyncTextInput(field);
        window.PumpMessages();
        focused = GetFocus() == window.Hwnd() && window.Host().DebugHasActiveNativeTextInputSession();
    };
    if (! ForegroundHeldOrSkip(RunWhileForegroundHeld(window, activateAndFocus), "native IME TextEdit range query"))
        return;
    if (! focused)
    {
        SkipDxUiTest("native IME TextEdit ranges require an interactive focused host");
        return;
    }

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));
    NativeTextInputImePayload payload;
    payload.hasCompositionString  = true;
    payload.compositionString     = L"-ime";
    payload.compositionAttributes = {ATTR_INPUT, ATTR_TARGET_CONVERTED, ATTR_TARGET_CONVERTED, ATTR_INPUT};
    payload.hasCursorPosition     = true;
    payload.cursorPosition        = 3u;
    window.Host().DebugSetNativeTextInputImePayloadForTest(payload);
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_COMPSTR | GCS_COMPATTR | GCS_CURSORPOS));

    wil::com_ptr_nothrow<IRawElementProviderFragmentRoot> rootProvider;
    rootProvider.attach(CreateWindowHostAccessibilityProvider(window.Hwnd()));
    Require(rootProvider != nullptr, "native IME TextEditPattern test creates a root provider");

    wil::com_ptr_nothrow<IRawElementProviderFragment> fieldProvider =
        GetProviderAtDipPoint(window.Hwnd(), window.Host(), *rootProvider.get(), 40.0f, 16.0f, "native IME text field provider resolves by point");
    wil::com_ptr_nothrow<IRawElementProviderSimple> fieldSimple;
    RequireSucceeded(fieldProvider.query_to(fieldSimple.put()), "native IME text field provider exposes IRawElementProviderSimple");

    wil::com_ptr_nothrow<IUnknown> patternUnknown;
    RequireSucceeded(fieldSimple->GetPatternProvider(UIA_TextEditPatternId, patternUnknown.put()), "native IME TextEditPattern lookup succeeds");
    Require(patternUnknown != nullptr, "native IME text field exposes TextEditPattern");
    wil::com_ptr_nothrow<ITextEditProvider> textEditPattern;
    RequireSucceeded(patternUnknown.query_to(textEditPattern.put()), "native IME TextEditPattern supports ITextEditProvider");

    wil::com_ptr_nothrow<ITextRangeProvider> activeComposition;
    RequireSucceeded(textEditPattern->GetActiveComposition(activeComposition.put()), "native IME active-composition range lookup succeeds");
    Require(activeComposition != nullptr, "native IME TextEditPattern exposes active composition range");
    Require(ReadTextRangeText(*activeComposition.get(), -1, "native IME active-composition range reads text") == L"-ime",
            "native IME active-composition range returns the preview string");

    wil::com_ptr_nothrow<ITextRangeProvider> conversionTarget;
    RequireSucceeded(textEditPattern->GetConversionTarget(conversionTarget.put()), "native IME conversion-target range lookup succeeds");
    Require(conversionTarget != nullptr, "native IME TextEditPattern exposes conversion target range");
    Require(ReadTextRangeText(*conversionTarget.get(), -1, "native IME conversion-target range reads text") == L"im",
            "native IME conversion-target range returns the target-converted span");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_ENDCOMPOSITION, 0, 0));
}

void TestNativeTextInputRaisesTextAndTextEditEventCounters()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);
    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta");
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 32.0f));
    window.Host().SetRoot(std::move(root));

    bool focused                = false;
    const auto activateAndFocus = [&]
    {
        if (! TryActivateDxUiTestWindow(window.Hwnd()))
            return;
        window.Host().SetFocusControl(field);
        window.Host().SyncTextInput(field);
        window.PumpMessages();
        focused = GetFocus() == window.Hwnd() && window.Host().DebugHasActiveNativeTextInputSession();
    };
    if (! ForegroundHeldOrSkip(RunWhileForegroundHeld(window, activateAndFocus), "native text and TextEdit events"))
        return;
    if (! focused)
    {
        SkipDxUiTest("native text and TextEdit events require an interactive focused host");
        return;
    }

    const NativeTextInputEventCounters baselineCounters = window.Host().DebugGetNativeTextInputEventCounters();
    field->SetTextAndNotify(L"alpha beta edited");
    window.Host().SyncTextInput(field);

    NativeTextInputEventCounters counters = window.Host().DebugGetNativeTextInputEventCounters();
    Require(counters.uiaTextChangedCount == baselineCounters.uiaTextChangedCount + 1u,
            "native text input raises a UIA TextPattern text-changed event for retained text mutations");

    const NativeTextInputEventCounters afterTextCounters = counters;
    field->SetSelectionRange(6u, 10u);
    window.Host().SyncTextInput(field);
    counters = window.Host().DebugGetNativeTextInputEventCounters();
    Require(counters.uiaTextSelectionChangedCount == afterTextCounters.uiaTextSelectionChangedCount + 1u,
            "native text input raises a UIA TextPattern selection-changed event for retained selection mutations");

    const NativeTextInputEventCounters afterSelectionCounters = counters;
    field->SetSelectionRange(3u, 3u);
    window.Host().SyncTextInput(field);
    counters = window.Host().DebugGetNativeTextInputEventCounters();
    Require(counters.uiaActiveTextPositionChangedCount == afterSelectionCounters.uiaActiveTextPositionChangedCount + 1u,
            "native text input raises a UIA active text position event for retained caret moves");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));
    NativeTextInputImePayload payload;
    payload.hasCompositionString  = true;
    payload.compositionString     = L"-ime";
    payload.compositionAttributes = {ATTR_INPUT, ATTR_TARGET_CONVERTED, ATTR_TARGET_CONVERTED, ATTR_INPUT};
    window.Host().DebugSetNativeTextInputImePayloadForTest(payload);
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_COMPSTR | GCS_COMPATTR));

    counters = window.Host().DebugGetNativeTextInputEventCounters();
    Require(counters.uiaTextEditTextChangedCount >= baselineCounters.uiaTextEditTextChangedCount + 1u,
            "native IME composition raises a UIA TextEdit text-changed event");
    Require(counters.uiaTextEditConversionTargetChangedCount == baselineCounters.uiaTextEditConversionTargetChangedCount + 1u,
            "native IME target conversion raises a UIA TextEdit conversion-target-changed event");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_ENDCOMPOSITION, 0, 0));
}

void TestNativeTextInputBackendImeCompositionPayloadPreviewsAndCancelRestoresBase()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta");
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 260.0f, 44.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    field->SetSelectionRange(5u, 5u);
    window.Host().SyncTextInput(field);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));

    NativeTextInputImePayload payload;
    payload.hasCompositionString  = true;
    payload.compositionString     = L"-ime";
    payload.compositionAttributes = {ATTR_INPUT, ATTR_TARGET_CONVERTED, ATTR_TARGET_CONVERTED, ATTR_INPUT};
    payload.compositionClauses    = {0u, 1u, 4u};
    payload.hasCursorPosition     = true;
    payload.cursorPosition        = 3u;
    window.Host().DebugSetNativeTextInputImePayloadForTest(payload);
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_COMPSTR | GCS_COMPATTR | GCS_COMPCLAUSE | GCS_CURSORPOS));

    NativeTextInputState state;
    Require(field->GetText() == L"alpha-ime beta", "native ime composition payload previews inline in retained text");
    Require(window.Host().TryReadNativeTextInputState(field, state), "native ime composition payload leaves readable native session state");
    Require(state.text == field->GetText(), "native ime composition payload syncs preview text into native state");
    Require(state.compositionStartIndex.has_value() && state.compositionStartIndex.value() == 5u,
            "native ime composition payload starts at the composition anchor");
    Require(state.compositionEndIndex.has_value() && state.compositionEndIndex.value() == 9u,
            "native ime composition payload extends by the composition string length");
    Require(state.conversionTargetStartIndex.has_value() && state.conversionTargetStartIndex.value() == 6u,
            "native ime composition attributes mark the first target-converted character");
    Require(state.conversionTargetEndIndex.has_value() && state.conversionTargetEndIndex.value() == 8u,
            "native ime composition attributes mark the target-converted range end");
    Require(state.compositionCursorIndex.has_value() && state.compositionCursorIndex.value() == 8u,
            "native ime composition exposes an absolute debug cursor index");
    const std::vector<size_t> expectedClauseBoundaries{5u, 6u, 9u};
    Require(state.compositionClauseBoundaries == expectedClauseBoundaries, "native ime composition maps clause offsets to absolute debug boundaries");
    Require(state.caretIndex == 8u, "native ime composition cursor position maps inside the preview string");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_ENDCOMPOSITION, 0, 0));

    Require(field->GetText() == L"alpha beta", "native ime cancelled composition restores the pre-composition base text");
    Require(window.Host().TryReadNativeTextInputState(field, state), "native ime cancelled composition leaves readable native session state");
    Require(! state.compositionStartIndex.has_value() && ! state.compositionEndIndex.has_value(),
            "native ime cancelled composition clears the composition range");
    Require(! state.compositionCursorIndex.has_value() && state.compositionClauseBoundaries.empty(),
            "native ime cancelled composition clears debug cursor and clause diagnostics");
    Require(state.caretIndex == 5u, "native ime cancelled composition restores the base caret");
}

void TestNativeTextInputBackendImeCompositionPaintExposesStyledInlineRanges()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta");
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 260.0f, 44.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    field->SetSelectionRange(5u, 5u);
    window.Host().SyncTextInput(field);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));

    NativeTextInputImePayload payload;
    payload.hasCompositionString  = true;
    payload.compositionString     = L"-ime";
    payload.compositionAttributes = {ATTR_INPUT, ATTR_TARGET_CONVERTED, ATTR_TARGET_CONVERTED, ATTR_INPUT};
    window.Host().DebugSetNativeTextInputImePayloadForTest(payload);
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_COMPSTR | GCS_COMPATTR));

    NativeTextInputState state;
    Require(window.Host().TryReadNativeTextInputState(field, state), "native ime styled paint test reads native session state");
    Require(state.compositionStartIndex.has_value() && state.compositionStartIndex.value() == 5u, "native ime styled paint test has a composition start");
    Require(state.compositionEndIndex.has_value() && state.compositionEndIndex.value() == 9u, "native ime styled paint test has a composition end");
    Require(state.conversionTargetStartIndex.has_value() && state.conversionTargetStartIndex.value() == 6u,
            "native ime styled paint test has a conversion target start");
    Require(state.conversionTargetEndIndex.has_value() && state.conversionTargetEndIndex.value() == 8u,
            "native ime styled paint test has a conversion target end");

    const std::optional<std::vector<D2D1_RECT_F>> expectedCompositionRects = field->TryGetTextInputRangeRects(window.Host(), 5u, 9u);
    const std::optional<std::vector<D2D1_RECT_F>> expectedConversionRects  = field->TryGetTextInputRangeRects(window.Host(), 6u, 8u);
    Require(expectedCompositionRects.has_value() && ! expectedCompositionRects->empty(), "native ime styled paint test resolves composition range geometry");
    Require(expectedConversionRects.has_value() && ! expectedConversionRects->empty(),
            "native ime styled paint test resolves conversion target range geometry");

    TextFieldDebugSingleLinePaintState paint{};
    Require(field->DebugGetSingleLinePaintState(window.Host(), paint), "native ime styled paint test reads single-line paint state");
    Require(paint.compositionUnderlineRects.size() == expectedCompositionRects->size(),
            "native ime styled paint exposes one underline rect per composition range rect");
    Require(paint.conversionTargetUnderlineRects.size() == expectedConversionRects->size(),
            "native ime styled paint exposes one underline rect per conversion-target range rect");

    const D2D1_RECT_F& compositionUnderline = paint.compositionUnderlineRects.front();
    const D2D1_RECT_F& compositionRect      = expectedCompositionRects->front();
    RequireRectHasArea(compositionUnderline, "native ime composition underline has area");
    RequireFloatNear(compositionUnderline.left, compositionRect.left, 1.0f, "native ime composition underline follows range left");
    RequireFloatNear(compositionUnderline.right, compositionRect.right, 1.0f, "native ime composition underline follows range right");
    Require(compositionUnderline.top >= compositionRect.top && compositionUnderline.bottom <= compositionRect.bottom,
            "native ime composition underline stays inside the text range vertical bounds");

    const D2D1_RECT_F& targetUnderline = paint.conversionTargetUnderlineRects.front();
    const D2D1_RECT_F& targetRect      = expectedConversionRects->front();
    RequireRectHasArea(targetUnderline, "native ime conversion-target underline has area");
    RequireFloatNear(targetUnderline.left, targetRect.left, 1.0f, "native ime conversion-target underline follows range left");
    RequireFloatNear(targetUnderline.right, targetRect.right, 1.0f, "native ime conversion-target underline follows range right");
    Require(targetUnderline.top >= targetRect.top && targetUnderline.bottom <= targetRect.bottom,
            "native ime conversion-target underline stays inside the text range vertical bounds");
    Require(targetUnderline.left > compositionUnderline.left && targetUnderline.right < compositionUnderline.right,
            "native ime conversion-target underline is nested inside the broader composition underline");
}

void TestNativeTextInputBackendImeCompositionPaintExposesEditableComboInlineRanges()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* combo = root->AddChild<ComboBox>();
    combo->SetEditable(true);
    combo->SetText(L"alpha beta");
    combo->SetBounds(D2D1::RectF(12.0f, 16.0f, 260.0f, 48.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(combo);
    combo->SetEditableSelectionRange(5u, 5u);
    window.Host().SyncTextInput(combo);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));

    NativeTextInputImePayload payload;
    payload.hasCompositionString  = true;
    payload.compositionString     = L"-ime";
    payload.compositionAttributes = {ATTR_INPUT, ATTR_TARGET_CONVERTED, ATTR_TARGET_CONVERTED, ATTR_INPUT};
    window.Host().DebugSetNativeTextInputImePayloadForTest(payload);
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_COMPSTR | GCS_COMPATTR));

    NativeTextInputState state;
    Require(window.Host().TryReadNativeTextInputState(combo, state), "native editable combo ime styled paint test reads native session state");
    Require(state.compositionStartIndex.has_value() && state.compositionStartIndex.value() == 5u,
            "native editable combo ime styled paint test has a composition start");
    Require(state.compositionEndIndex.has_value() && state.compositionEndIndex.value() == 9u,
            "native editable combo ime styled paint test has a composition end");
    Require(state.conversionTargetStartIndex.has_value() && state.conversionTargetStartIndex.value() == 6u,
            "native editable combo ime styled paint test has a conversion target start");
    Require(state.conversionTargetEndIndex.has_value() && state.conversionTargetEndIndex.value() == 8u,
            "native editable combo ime styled paint test has a conversion target end");

    const std::optional<std::vector<D2D1_RECT_F>> expectedCompositionRects = combo->TryGetTextInputRangeRects(window.Host(), 5u, 9u);
    const std::optional<std::vector<D2D1_RECT_F>> expectedConversionRects  = combo->TryGetTextInputRangeRects(window.Host(), 6u, 8u);
    Require(expectedCompositionRects.has_value() && ! expectedCompositionRects->empty(),
            "native editable combo ime styled paint test resolves composition range geometry");
    Require(expectedConversionRects.has_value() && ! expectedConversionRects->empty(),
            "native editable combo ime styled paint test resolves conversion target range geometry");

    ComboBoxDebugEditablePaintState paint{};
    Require(combo->DebugGetEditablePaintState(window.Host(), paint), "native editable combo ime styled paint test reads editable paint state");
    Require(paint.compositionUnderlineRects.size() == expectedCompositionRects->size(),
            "native editable combo ime styled paint exposes one underline rect per composition range rect");
    Require(paint.conversionTargetUnderlineRects.size() == expectedConversionRects->size(),
            "native editable combo ime styled paint exposes one underline rect per conversion-target range rect");

    const D2D1_RECT_F& compositionUnderline = paint.compositionUnderlineRects.front();
    const D2D1_RECT_F& compositionRect      = expectedCompositionRects->front();
    RequireRectHasArea(compositionUnderline, "native editable combo ime composition underline has area");
    RequireFloatNear(compositionUnderline.left, compositionRect.left, 1.0f, "native editable combo ime composition underline follows range left");
    RequireFloatNear(compositionUnderline.right, compositionRect.right, 1.0f, "native editable combo ime composition underline follows range right");
    Require(compositionUnderline.top >= compositionRect.top && compositionUnderline.bottom <= compositionRect.bottom,
            "native editable combo ime composition underline stays inside the text range vertical bounds");

    const D2D1_RECT_F& targetUnderline = paint.conversionTargetUnderlineRects.front();
    const D2D1_RECT_F& targetRect      = expectedConversionRects->front();
    RequireRectHasArea(targetUnderline, "native editable combo ime conversion-target underline has area");
    RequireFloatNear(targetUnderline.left, targetRect.left, 1.0f, "native editable combo ime conversion-target underline follows range left");
    RequireFloatNear(targetUnderline.right, targetRect.right, 1.0f, "native editable combo ime conversion-target underline follows range right");
    Require(targetUnderline.top >= targetRect.top && targetUnderline.bottom <= targetRect.bottom,
            "native editable combo ime conversion-target underline stays inside the text range vertical bounds");
    Require(targetUnderline.left > compositionUnderline.left && targetUnderline.right < compositionUnderline.right,
            "native editable combo ime conversion-target underline is nested inside the broader composition underline");
}

void TestNativeTextInputBackendImeMultilineWrappedPreviewThenResultCommitsAtOriginalAnchor()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"first line\nalpha beta gamma wraps");
    field->SetMultiline(true);
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 124.0f, 96.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    field->SetSelectionRange(11u, 11u);
    window.Host().SyncTextInput(field);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));

    NativeTextInputImePayload previewPayload;
    previewPayload.hasCompositionString = true;
    previewPayload.compositionString    = L"kana-preview";
    previewPayload.hasCursorPosition    = true;
    previewPayload.cursorPosition       = previewPayload.compositionString.size();
    window.Host().DebugSetNativeTextInputImePayloadForTest(previewPayload);
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_COMPSTR | GCS_CURSORPOS));

    NativeTextInputState state;
    Require(field->GetText() == L"first line\nkana-previewalpha beta gamma wraps", "native multiline ime preview inserts at the retained composition anchor");
    Require(window.Host().TryReadNativeTextInputState(field, state), "native multiline ime preview leaves readable native state");
    Require(state.multiline, "native multiline ime preview keeps multiline session state");
    Require(state.compositionStartIndex.has_value() && state.compositionStartIndex.value() == 11u,
            "native multiline ime preview starts at the original anchor");
    Require(state.compositionEndIndex.has_value() && state.compositionEndIndex.value() == 23u, "native multiline ime preview exposes the active preview span");
    Require(state.caretIndex == 23u, "native multiline ime preview moves the caret to the preview cursor");

    NativeTextInputImePayload resultPayload;
    resultPayload.hasResultString = true;
    resultPayload.resultString    = L"done";
    window.Host().DebugSetNativeTextInputImePayloadForTest(resultPayload);
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_RESULTSTR));

    Require(field->GetText() == L"first line\ndonealpha beta gamma wraps",
            "native multiline ime result replaces the original anchor, not a preview-length span in the base text");
    Require(window.Host().TryReadNativeTextInputState(field, state), "native multiline ime result leaves readable native state");
    Require(state.text == field->GetText(), "native multiline ime result syncs retained text into native state");
    Require(state.caretIndex == 15u, "native multiline ime result places the caret after the committed result");
    Require(! state.selectionAnchorIndex.has_value(), "native multiline ime result leaves a collapsed selection");
    Require(! state.compositionStartIndex.has_value() && ! state.compositionEndIndex.has_value(),
            "native multiline ime result clears the active composition span");
}

void TestNativeTextInputBackendImeCompositionOwnsSpecialKeys()
{
    using namespace DxUi;

    const auto runScenario = []<typename TextControl>(const char* controlName)
    {
    // Count only retained callbacks while preserving each canonical editor's
    // behavior. The native IME gate must run before either override is called.
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
        class KeyProbe final : public TextControl
        {
        public:
            using TextControl::TextControl;
            size_t keyDowns = 0u, keyUps = 0u;
            bool OnKeyDown(ControlHost& host, UINT key, UINT modifiers) noexcept override
            {
                ++keyDowns;
                return TextControl::OnKeyDown(host, key, modifiers);
            }
            bool OnKeyUp(ControlHost& host, UINT key, UINT modifiers) noexcept override
            {
                ++keyUps;
                return TextControl::OnKeyUp(host, key, modifiers);
            }
        };
#pragma warning(pop)

        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);
        const char* failure = nullptr;
        const auto sequence = [&]
        {
            failure           = nullptr;
            const auto expect = [&](bool condition, const char* message)
            {
                if (! condition && ! failure)
                    failure = message;
            };
            // A foreground takeover can replay this sequence with a fresh tree.
            auto root          = std::make_unique<Panel>();
            auto* field        = root->AddChild<KeyProbe>(L"alpha");
            auto* nextButton   = root->AddChild<Button>(L"Next");
            auto* cancelButton = root->AddChild<Button>(L"Cancel");
            field->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));
            nextButton->SetBounds(D2D1::RectF(0.0f, 40.0f, 120.0f, 68.0f));
            cancelButton->SetBounds(D2D1::RectF(140.0f, 40.0f, 260.0f, 68.0f));
            size_t defaultCount = 0u, cancelCount = 0u;
            nextButton->SetOnClick([&] { ++defaultCount; });
            cancelButton->SetOnClick([&] { ++cancelCount; });
            window.Host().SetRoot(std::move(root));
            window.Host().SetDefaultButton(nextButton);
            window.Host().SetCancelButton(cancelButton);
            window.Host().SetFocusControl(field);
            NativeTextInputState entry;
            expect(window.Host().TryReadNativeTextInputState(field, entry), "native editor has a readable entry state");
            static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));
            NativeTextInputState state;
            expect(window.Host().TryReadNativeTextInputState(field, state) && state.compositionStartIndex.has_value(),
                   "native IME composition activates on the host HWND");
            const auto compositionStart = state.compositionStartIndex, compositionEnd = state.compositionEndIndex;

            MSG character{};
            expect(! PeekMessageW(&character, window.Hwnd(), WM_CHAR, WM_CHAR, PM_NOREMOVE), "IME setup queues no ordinary character");
            for (const UINT key : {UINT{VK_RETURN}, UINT{VK_SPACE}})
            {
                MSG ownedKey{};
                ownedKey.hwnd    = window.Hwnd();
                ownedKey.message = WM_KEYDOWN;
                ownedKey.wParam  = key;
                ownedKey.lParam  = 1 | static_cast<LPARAM>(MapVirtualKeyW(key, MAPVK_VK_TO_VSC) << 16);
                ownedKey.time    = GetTickCount();
                expect(! window.Host().DispatchKeyboardMessage(ownedKey),
                       key == VK_RETURN ? "command pump bypasses active IME-owned Return" : "command pump bypasses active IME-owned Space");
                expect(! PeekMessageW(&character, window.Hwnd(), WM_CHAR, WM_CHAR, PM_NOREMOVE),
                       key == VK_RETURN ? "IME Return bypass queues no WM_CHAR" : "IME Space bypass queues no WM_CHAR");
                static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, key, ownedKey.lParam));
                static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYUP, key, ownedKey.lParam | (LPARAM{3} << 30)));
                expect(field->keyDowns == 0u && field->keyUps == 0u,
                       key == VK_RETURN ? "native IME owns Return before retained key callbacks" : "native IME owns Space before retained key callbacks");
            }
            static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_ESCAPE, 0));
            static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_TAB, 0));
            expect(field->keyDowns == 0u && field->keyUps == 0u && defaultCount == 0u && cancelCount == 0u,
                   "IME-owned keys invoke no retained callback or host default/cancel button");
            expect(window.Host().TryReadNativeTextInputState(field, state) && state.text == entry.text && state.caretIndex == entry.caretIndex &&
                       state.selectionAnchorIndex == entry.selectionAnchorIndex && state.compositionStartIndex == compositionStart &&
                       state.compositionEndIndex == compositionEnd,
                   "IME-owned keys preserve source, selection and composition span");
            expect(window.Host().GetFocusControl() == field && window.Host().DebugHasActiveNativeTextInputSession(),
                   "IME-owned keys preserve editor focus and native session");
            if constexpr (std::is_same_v<TextControl, RichTextEditor>)
                expect(! field->CanUndo() && ! field->CanRedo(), "IME-owned keys create no rich-text history");

            static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_ENDCOMPOSITION, 0, 0));
            expect(window.Host().TryReadNativeTextInputState(field, state) && ! state.compositionStartIndex && ! state.compositionEndIndex,
                   "ending IME composition releases its ownership span");
            MSG ordinarySpace{};
            ordinarySpace.hwnd    = window.Hwnd();
            ordinarySpace.message = WM_KEYDOWN;
            ordinarySpace.wParam  = VK_SPACE;
            ordinarySpace.lParam  = 1 | static_cast<LPARAM>(MapVirtualKeyW(VK_SPACE, MAPVK_VK_TO_VSC) << 16);
            ordinarySpace.time    = GetTickCount();
            expect(window.Host().DispatchKeyboardMessage(ordinarySpace), "ordinary Space resumes canonical command-pump dispatch after IME ends");
            const bool translated = PeekMessageW(&character, window.Hwnd(), WM_CHAR, WM_CHAR, PM_REMOVE) != FALSE;
            expect(translated && character.wParam == L' ', "ordinary Space queues its exact translated character after IME ends");
            if (translated)
                static_cast<void>(DispatchMessageW(&character));
            expect(! PeekMessageW(&character, window.Hwnd(), WM_CHAR, WM_CHAR, PM_NOREMOVE), "ordinary Space queues exactly one character");
            static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYUP, VK_SPACE, ordinarySpace.lParam | (LPARAM{3} << 30)));
            auto expectedText = entry.text;
            expectedText.insert(entry.caretIndex, 1u, L' ');
            expect(window.Host().TryReadNativeTextInputState(field, state) && state.text == expectedText && state.caretIndex == entry.caretIndex + 1u,
                   "ordinary Space inserts exactly once into its original editor");
            expect(field->keyDowns == 1u && field->keyUps == 1u, "ordinary Space resumes one retained keydown and keyup after IME ends");
            if constexpr (std::is_same_v<TextControl, RichTextEditor>)
                expect(field->CanUndo() && field->Undo() && field->GetText() == entry.text && ! field->CanUndo(),
                       "one undo removes the single post-IME rich-text Space transaction");

            const auto beforeReturn = field->keyDowns;
            static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_RETURN, 0));
            expect(field->keyDowns == beforeReturn + 1u, "Return resumes the retained key callback after IME ends");
            expect(defaultCount == (std::is_same_v<TextControl, TextField> ? 1u : 0u),
                   "post-IME Return keeps single-line default routing and rich multiline ownership");
            window.Host().SetFocusControl(field);
            static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_ESCAPE, 0));
            expect(cancelCount == 1u, "Escape resumes host cancel-button routing after IME ends");
            window.Host().SetFocusControl(field);
            static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_TAB, 0));
            expect(window.Host().GetFocusControl() == nextButton && ! window.Host().DebugHasActiveNativeTextInputSession(),
                   "Tab resumes host focus traversal and retires the old native session after IME ends");
            window.Host().SetRoot(nullptr);
        };
        if (! ForegroundHeldOrSkip(RunWhileForegroundHeld(window, sequence), "native IME special-key ownership assertions"))
            return;
        const auto context = std::format("{}: {}", controlName, failure ? failure : "");
        Require(failure == nullptr, context.c_str());
    };
    runScenario.operator()<TextField>("TextField");
    runScenario.operator()<RichTextEditor>("RichTextEditor");
}

void TestNativeTextInputBackendImeCompositionLetsModifiedNavigationKeysRoute()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta gamma");
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 28.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    field->SetSelectionRange(field->GetText().size(), field->GetText().size());
    window.Host().SyncTextInput(field);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));

    NativeTextInputState state;
    Require(window.Host().TryReadNativeTextInputState(field, state) && state.compositionStartIndex.has_value(),
            "native ime modified-key routing test starts with active composition");
    Require(state.caretIndex == field->GetText().size(), "native ime modified-key routing starts at the end");

    SendNativeCtrlKey(window.Hwnd(), VK_LEFT);

    Require(window.Host().TryReadNativeTextInputState(field, state), "native ime modified ctrl+left leaves readable state");
    Require(state.caretIndex < field->GetText().size(), "native ime modified ctrl+left is routed to retained text navigation");
    Require(state.caretIndex == 11u, "native ime modified ctrl+left moves to the previous word boundary");
    Require(state.compositionStartIndex.has_value(), "native ime modified ctrl+left keeps the active composition state");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_LEFT, 0));
    Require(window.Host().TryReadNativeTextInputState(field, state), "native ime plain left leaves readable state");
    Require(state.caretIndex == 11u, "native ime plain left remains composition-owned and does not move the retained caret");
}

void TestNativeTextInputBackendMultilineImeCompositionOwnsSpecialKeys()
{
    using namespace DxUi;

    const auto runScenario = [](bool wrapped)
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root          = std::make_unique<Panel>();
        auto* field        = root->AddChild<TextField>(wrapped ? std::wstring(kWrappedMultilineClipboardTextForTest) : std::wstring(L"alpha\nbeta"));
        auto* nextButton   = root->AddChild<Button>(L"Next");
        auto* cancelButton = root->AddChild<Button>(L"Cancel");
        field->SetMultiline(true);
        field->SetBounds(wrapped ? D2D1::RectF(0.0f, 0.0f, 120.0f, 96.0f) : D2D1::RectF(0.0f, 0.0f, 220.0f, 96.0f));
        nextButton->SetBounds(D2D1::RectF(0.0f, 112.0f, 120.0f, 140.0f));
        cancelButton->SetBounds(D2D1::RectF(140.0f, 112.0f, 260.0f, 140.0f));
        const std::wstring originalText(field->GetText());

        size_t defaultCount = 0u;
        size_t cancelCount  = 0u;
        nextButton->SetOnClick([&defaultCount] { ++defaultCount; });
        cancelButton->SetOnClick([&cancelCount] { ++cancelCount; });

        window.Host().SetRoot(std::move(root));
        window.Host().SetDefaultButton(nextButton);
        window.Host().SetCancelButton(cancelButton);
        window.Host().SetFocusControl(field);

        static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));

        NativeTextInputState state;
        Require(window.Host().TryReadNativeTextInputState(field, state) && state.compositionStartIndex.has_value(),
                wrapped ? "native wrapped multiline ime composition activates on the host hwnd"
                        : "native multiline ime composition activates on the host hwnd");

        static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_RETURN, 0));
        Require(defaultCount == 0u,
                wrapped ? "native wrapped multiline ime keeps return from invoking the default button"
                        : "native multiline ime keeps return from invoking the default button");
        Require(field->GetText() == originalText,
                wrapped ? "native wrapped multiline ime return does not insert a newline during active composition"
                        : "native multiline ime return does not insert a newline during active composition");
        Require(window.Host().GetFocusControl() == field,
                wrapped ? "native wrapped multiline ime keeps focus after return" : "native multiline ime keeps focus after return");
        Require(window.Host().DebugHasActiveNativeTextInputSession(),
                wrapped ? "native wrapped multiline ime keeps session active after return" : "native multiline ime keeps session active after return");

        static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_ESCAPE, 0));
        Require(cancelCount == 0u,
                wrapped ? "native wrapped multiline ime keeps escape from invoking cancel" : "native multiline ime keeps escape from invoking cancel");
        Require(window.Host().GetFocusControl() == field,
                wrapped ? "native wrapped multiline ime keeps focus after escape" : "native multiline ime keeps focus after escape");

        static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_TAB, 0));
        Require(window.Host().GetFocusControl() == field,
                wrapped ? "native wrapped multiline ime keeps tab from advancing focus" : "native multiline ime keeps tab from advancing focus");
        Require(window.Host().DebugHasActiveNativeTextInputSession(),
                wrapped ? "native wrapped multiline ime keeps session active after tab" : "native multiline ime keeps session active after tab");

        static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_ENDCOMPOSITION, 0, 0));

        static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_RETURN, 0));
        Require(defaultCount == 0u,
                wrapped ? "native wrapped multiline return remains text-owned after composition ends"
                        : "native multiline return remains text-owned after composition ends");

        window.Host().SetFocusControl(field);
        static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_ESCAPE, 0));
        Require(cancelCount == 1u,
                wrapped ? "native wrapped multiline escape resumes cancel routing after composition ends"
                        : "native multiline escape resumes cancel routing after composition ends");

        window.Host().SetFocusControl(field);
        static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_TAB, 0));
        Require(window.Host().GetFocusControl() == nextButton,
                wrapped ? "native wrapped multiline tab resumes focus traversal after composition ends"
                        : "native multiline tab resumes focus traversal after composition ends");
        Require(! window.Host().DebugHasActiveNativeTextInputSession(),
                wrapped ? "native wrapped multiline session deactivates after tab leaves field"
                        : "native multiline session deactivates after tab leaves field");
    };

    runScenario(false);
    runScenario(true);
}

void TestNativeTextInputBackendImeResultOnlyResumesHostKeyRouting()
{
    using namespace DxUi;

    const auto runScenario = [](bool multiline, bool wrapped)
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root          = std::make_unique<Panel>();
        auto* field        = root->AddChild<TextField>(wrapped ? std::wstring(kWrappedMultilineClipboardTextForTest)
                                                               : (multiline ? std::wstring(L"alpha\nbeta") : std::wstring(L"alpha")));
        auto* nextButton   = root->AddChild<Button>(L"Next");
        auto* cancelButton = root->AddChild<Button>(L"Cancel");
        field->SetMultiline(multiline || wrapped);
        field->SetBounds(wrapped ? D2D1::RectF(0.0f, 0.0f, 120.0f, 96.0f)
                                 : (multiline ? D2D1::RectF(0.0f, 0.0f, 220.0f, 96.0f) : D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f)));
        nextButton->SetBounds(D2D1::RectF(0.0f, 112.0f, 120.0f, 140.0f));
        cancelButton->SetBounds(D2D1::RectF(140.0f, 112.0f, 260.0f, 140.0f));

        size_t defaultCount = 0u;
        size_t cancelCount  = 0u;
        nextButton->SetOnClick([&defaultCount] { ++defaultCount; });
        cancelButton->SetOnClick([&cancelCount] { ++cancelCount; });

        window.Host().SetRoot(std::move(root));
        window.Host().SetDefaultButton(nextButton);
        window.Host().SetCancelButton(cancelButton);
        window.Host().SetFocusControl(field);

        static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));

        NativeTextInputImePayload resultPayload;
        resultPayload.hasResultString = true;
        resultPayload.resultString    = L"R";
        window.Host().DebugSetNativeTextInputImePayloadForTest(resultPayload);
        static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_RESULTSTR));

        NativeTextInputState state;
        Require(window.Host().TryReadNativeTextInputState(field, state), "native ime result-only test reads native session state");
        Require(! state.compositionStartIndex.has_value() && ! state.compositionEndIndex.has_value(), "native ime result-only clears composition ownership");

        static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_RETURN, 0));
        if (multiline || wrapped)
        {
            Require(defaultCount == 0u,
                    wrapped ? "native wrapped multiline ime result-only keeps return text-owned" : "native multiline ime result-only keeps return text-owned");
            Require(window.Host().GetFocusControl() == field,
                    wrapped ? "native wrapped multiline ime result-only return keeps focus" : "native multiline ime result-only return keeps focus");
        }
        else
        {
            Require(defaultCount == 1u, "native single-line ime result-only return resumes default-button routing");
        }

        window.Host().SetFocusControl(field);
        static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_ESCAPE, 0));
        Require(cancelCount == 1u,
                wrapped ? "native wrapped multiline ime result-only escape resumes cancel routing"
                        : (multiline ? "native multiline ime result-only escape resumes cancel routing"
                                     : "native single-line ime result-only escape resumes cancel routing"));

        window.Host().SetFocusControl(field);
        static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_TAB, 0));
        Require(window.Host().GetFocusControl() == nextButton,
                wrapped ? "native wrapped multiline ime result-only tab resumes focus traversal"
                        : (multiline ? "native multiline ime result-only tab resumes focus traversal"
                                     : "native single-line ime result-only tab resumes focus traversal"));
        Require(! window.Host().DebugHasActiveNativeTextInputSession(), "native ime result-only tab deactivates the native session");
    };

    runScenario(false, false);
    runScenario(true, false);
    runScenario(true, true);
}

void TestNativeTextInputBackendImeResultAndCompositionKeepsKeyOwnership()
{
    using namespace DxUi;

    const auto runScenario = [](bool multiline, bool wrapped)
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root          = std::make_unique<Panel>();
        auto* field        = root->AddChild<TextField>(wrapped ? std::wstring(kWrappedMultilineClipboardTextForTest)
                                                               : (multiline ? std::wstring(L"alpha\nbeta") : std::wstring(L"alpha")));
        auto* nextButton   = root->AddChild<Button>(L"Next");
        auto* cancelButton = root->AddChild<Button>(L"Cancel");
        field->SetMultiline(multiline || wrapped);
        field->SetBounds(wrapped ? D2D1::RectF(0.0f, 0.0f, 120.0f, 96.0f)
                                 : (multiline ? D2D1::RectF(0.0f, 0.0f, 220.0f, 96.0f) : D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f)));
        nextButton->SetBounds(D2D1::RectF(0.0f, 112.0f, 120.0f, 140.0f));
        cancelButton->SetBounds(D2D1::RectF(140.0f, 112.0f, 260.0f, 140.0f));

        size_t defaultCount = 0u;
        size_t cancelCount  = 0u;
        nextButton->SetOnClick([&defaultCount] { ++defaultCount; });
        cancelButton->SetOnClick([&cancelCount] { ++cancelCount; });

        window.Host().SetRoot(std::move(root));
        window.Host().SetDefaultButton(nextButton);
        window.Host().SetCancelButton(cancelButton);
        window.Host().SetFocusControl(field);

        static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));

        NativeTextInputImePayload payload;
        payload.hasResultString      = true;
        payload.resultString         = L"R";
        payload.hasCompositionString = true;
        payload.compositionString    = L"ime";
        window.Host().DebugSetNativeTextInputImePayloadForTest(payload);
        static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_RESULTSTR | GCS_COMPSTR));

        NativeTextInputState state;
        Require(window.Host().TryReadNativeTextInputState(field, state), "native ime continuing-composition test reads native session state");
        Require(state.compositionStartIndex.has_value() && state.compositionEndIndex.has_value(),
                "native ime continuing-composition keeps active composition ownership");

        const std::wstring textBeforeReturn(field->GetText());
        static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_RETURN, 0));
        Require(defaultCount == 0u,
                wrapped ? "native wrapped multiline continuing ime keeps return owned"
                        : (multiline ? "native multiline continuing ime keeps return owned" : "native single-line continuing ime keeps return owned"));
        Require(field->GetText() == textBeforeReturn, "native continuing ime return does not mutate retained text");
        Require(window.Host().GetFocusControl() == field, "native continuing ime keeps focus after return");
        Require(window.Host().DebugHasActiveNativeTextInputSession(), "native continuing ime keeps session active after return");

        static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_ESCAPE, 0));
        Require(cancelCount == 0u,
                wrapped ? "native wrapped multiline continuing ime keeps escape owned"
                        : (multiline ? "native multiline continuing ime keeps escape owned" : "native single-line continuing ime keeps escape owned"));
        Require(window.Host().GetFocusControl() == field, "native continuing ime keeps focus after escape");

        static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_TAB, 0));
        Require(window.Host().GetFocusControl() == field, "native continuing ime keeps tab from advancing focus");
        Require(window.Host().DebugHasActiveNativeTextInputSession(), "native continuing ime keeps session active after tab");
    };

    runScenario(false, false);
    runScenario(true, false);
    runScenario(true, true);
}

void TestNativeTextInputBackendSyncsPrintableCharIntoSessionState()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha");
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_CHAR, L'Z', 0));

    NativeTextInputState state;
    Require(window.Host().TryReadNativeTextInputState(field, state), "native session state is readable after printable character input");
    Require(field->GetText() == L"alphaZ", "native host wm_char updates the retained text field");
    Require(state.text == L"alphaZ", "native session state mirrors retained text after printable character input");
    Require(state.caretIndex == 6u, "native session state mirrors caret after printable character input");
    Require(window.Host().DebugGetNativeTextInputEventCounters().synchronizationCount > 0u,
            "native text input counts synchronization after printable character input");
}

void TestNativeTextInputBackendSingleLineTabCharAndPasteReplacementSyncState()
{
    using namespace DxUi;

    const bool edited = RetryClipboardSensitiveAction([]()
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(L"alpha beta gamma");
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 28.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        static_cast<void>(SendMessageW(window.Hwnd(), WM_CHAR, L'\t', 0));
        NativeTextInputState state;
        if (field->GetText() != L"alpha beta gamma" || ! window.Host().TryReadNativeTextInputState(field, state) || state.text != L"alpha beta gamma" ||
            ! window.Host().DebugHasActiveNativeTextInputSession())
        {
            return false;
        }

        field->SetSelectionRange(6u, 10u);
        window.Host().SyncTextInput(field);
        Require(SetClipboardUnicodeTextForTest(window.Hwnd(), L"OMEGA"), "clipboard prepared before native partial-selection paste");
        SendNativeCtrlKey(window.Hwnd(), 'V');

        if (! window.Host().TryReadNativeTextInputState(field, state))
        {
            return false;
        }
        return field->GetText() == L"alpha OMEGA gamma" && state.text == field->GetText() && state.caretIndex == 11u &&
               ! state.selectionAnchorIndex.has_value();
    });
    Require(edited, "native single-line host ignores tab characters and syncs partial-selection paste state");
}

void TestNativeTextInputBackendStateMirrorsInheritedFlowDirection()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root = std::make_unique<Panel>();
    root->SetFlowDirection(FlowDirection::RightToLeft);
    auto* field = root->AddChild<TextField>(L"abc \x05D0\x05D1\x05D2 123");
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 28.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    NativeTextInputState state;
    Require(window.Host().TryReadNativeTextInputState(field, state), "native session state is readable after rtl inherited focus");
    Require(state.flowDirection == FlowDirection::RightToLeft, "native session state mirrors inherited rtl flow direction");
    Require(state.readingDirection == DWRITE_READING_DIRECTION_RIGHT_TO_LEFT, "native session state mirrors rtl DirectWrite reading direction");
}

void TestNativeTextInputBackendSyncsFocusedInheritedFlowDirectionChanges()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* panel = root.get();
    auto* field = root->AddChild<TextField>(L"abc \x05D0\x05D1\x05D2 123");
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 28.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    NativeTextInputState state;
    Require(window.Host().TryReadNativeTextInputState(field, state), "native session state is readable before inherited flow change");
    Require(state.flowDirection == FlowDirection::LeftToRight, "native session state starts with ltr inherited flow direction");

    const uint64_t beforeSyncCount = window.Host().DebugGetNativeTextInputEventCounters().synchronizationCount;
    panel->SetFlowDirection(FlowDirection::RightToLeft);

    Require(window.Host().TryReadNativeTextInputState(field, state), "native session state is readable after inherited flow change");
    Require(state.flowDirection == FlowDirection::RightToLeft, "native session state refreshes after inherited rtl flow direction change");
    Require(state.readingDirection == DWRITE_READING_DIRECTION_RIGHT_TO_LEFT, "native session state refreshes DirectWrite reading direction after flow change");
    Require(window.Host().DebugGetNativeTextInputEventCounters().synchronizationCount > beforeSyncCount,
            "native text input counts synchronization after inherited flow direction change");
}

void TestNativeTextInputBackendEditableComboSyncsTextAndFlowDirection()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* panel = root.get();
    auto* combo = root->AddChild<ComboBox>();
    combo->SetEditable(true);
    combo->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 32.0f));
    combo->SetItems({ComboBox::Item{L"alpha", L"Alpha"}, ComboBox::Item{L"beta", L"Beta"}});
    combo->SetText(L"al");

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(combo);

    NativeTextInputState state;
    Require(window.Host().TryReadNativeTextInputState(combo, state), "native editable combo session state is readable after focus");
    Require(FindTextInputBridgeEdit(window.Hwnd()) == nullptr, "native editable combo does not create a hidden bridge child window");
    Require(window.Host().DebugHasActiveNativeTextInputSession(), "native editable combo activates the native text input session");
    Require(state.text == L"al", "native editable combo session mirrors starting text");
    Require(state.caretIndex == 2u, "native editable combo session mirrors starting caret");
    Require(! state.multiline, "native editable combo session is single-line");
    Require(! state.masked, "native editable combo session is not masked");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_CHAR, L'p', 0));
    Require(window.Host().TryReadNativeTextInputState(combo, state), "native editable combo session state is readable after character input");
    Require(combo->GetText() == L"alp", "native editable combo host wm_char updates retained text");
    Require(state.text == L"alp", "native editable combo session mirrors character input");
    Require(state.caretIndex == 3u, "native editable combo session mirrors caret after character input");

    panel->SetFlowDirection(FlowDirection::RightToLeft);
    Require(window.Host().TryReadNativeTextInputState(combo, state), "native editable combo session state is readable after inherited flow change");
    Require(state.flowDirection == FlowDirection::RightToLeft, "native editable combo session refreshes inherited rtl flow direction");
    Require(state.readingDirection == DWRITE_READING_DIRECTION_RIGHT_TO_LEFT,
            "native editable combo session refreshes DirectWrite reading direction after inherited flow change");
}

void TestNativeTextInputBackendEditableComboCommandsAndPopupSyncState()
{
    using namespace DxUi;

    const bool edited = RetryClipboardSensitiveAction([]()
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* combo = root->AddChild<ComboBox>();
        combo->SetEditable(true);
        combo->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 32.0f));
        combo->SetItems(
            {ComboBox::Item{L"alpha", L"Alpha"}, ComboBox::Item{L"beta", L"Beta"}, ComboBox::Item{L"gamma", L"Gamma"}, ComboBox::Item{L"omega", L"Omega"}});
        combo->SetText(L"alpha beta");

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(combo);
        combo->SetEditableSelectionRange(6u, 10u);
        window.Host().SyncTextInput(combo);

        Require(SetClipboardUnicodeTextForTest(window.Hwnd(), L"sentinel"), "clipboard initialized before native editable combo copy");
        SendNativeCtrlKey(window.Hwnd(), 'C');
        std::optional<std::wstring> clipboardText = ReadClipboardUnicodeTextForTest(window.Hwnd());
        if (! clipboardText || clipboardText.value() != L"beta" || combo->GetText() != L"alpha beta")
        {
            return false;
        }

        SendNativeCtrlKey(window.Hwnd(), 'X');
        clipboardText = ReadClipboardUnicodeTextForTest(window.Hwnd());
        if (! clipboardText || clipboardText.value() != L"beta" || combo->GetText() != L"alpha ")
        {
            return false;
        }

        NativeTextInputState state;
        if (! window.Host().TryReadNativeTextInputState(combo, state) || state.text != L"alpha " || state.caretIndex != 6u ||
            state.selectionAnchorIndex.has_value())
        {
            return false;
        }

        SendNativeCtrlKey(window.Hwnd(), 'Z');
        const std::optional<std::pair<size_t, size_t>> restoredSelection = combo->GetEditableSelectionRange();
        if (combo->GetText() != L"alpha beta" || ! restoredSelection || restoredSelection.value().first != 6u || restoredSelection.value().second != 10u)
        {
            return false;
        }

        SendNativeCtrlKey(window.Hwnd(), 'Y');
        if (combo->GetText() != L"alpha " || ! window.Host().TryReadNativeTextInputState(combo, state) || state.text != L"alpha " || state.caretIndex != 6u ||
            state.selectionAnchorIndex.has_value())
        {
            return false;
        }

        Require(SetClipboardUnicodeTextForTest(window.Hwnd(), L"omega\r\npsi\t"), "clipboard initialized before native editable combo paste");
        SendNativeCtrlKey(window.Hwnd(), 'V');
        if (combo->GetText() != L"alpha omegapsi" || ! window.Host().TryReadNativeTextInputState(combo, state) || state.text != L"alpha omegapsi" ||
            state.caretIndex != combo->GetText().size() || state.selectionAnchorIndex.has_value())
        {
            return false;
        }

        SendNativeCtrlKey(window.Hwnd(), 'Z');
        if (combo->GetText() != L"alpha " || ! window.Host().TryReadNativeTextInputState(combo, state) || state.text != L"alpha " || state.caretIndex != 6u ||
            state.selectionAnchorIndex.has_value())
        {
            return false;
        }

        Require(SetClipboardUnicodeTextForTest(window.Hwnd(), L"XYZ"), "clipboard initialized before native editable combo shift+insert");
        SendNativeShiftKey(window.Hwnd(), VK_INSERT);
        if (combo->GetText() != L"alpha XYZ" || ! window.Host().TryReadNativeTextInputState(combo, state) || state.text != L"alpha XYZ" ||
            state.caretIndex != combo->GetText().size() || state.selectionAnchorIndex.has_value())
        {
            return false;
        }

        combo->SetEditableSelectionRange(6u, 9u);
        window.Host().SyncTextInput(combo);
        Require(SetClipboardUnicodeTextForTest(window.Hwnd(), L"sentinel"), "clipboard initialized before native editable combo shift+delete");
        SendNativeShiftKey(window.Hwnd(), VK_DELETE);
        clipboardText = ReadClipboardUnicodeTextForTest(window.Hwnd());
        if (! clipboardText || clipboardText.value() != L"XYZ" || combo->GetText() != L"alpha ")
        {
            return false;
        }

        SendNativeAltKey(window.Hwnd(), VK_DOWN);
        if (! combo->DebugIsPopupOpen() || ! window.Host().TryReadNativeTextInputState(combo, state) || state.text != L"alpha ")
        {
            return false;
        }

        SendNativeKey(window.Hwnd(), VK_ESCAPE);
        return ! combo->DebugIsPopupOpen() && window.Host().DebugHasActiveNativeTextInputSession() && window.Host().TryReadNativeTextInputState(combo, state) &&
               state.text == L"alpha ";
    });
    Require(edited, "native editable combo command keys, undo/redo, and popup keys mutate retained text and sync native state");
}

void TestNativeTextInputBackendEditableComboExactMatchCommandsSyncSelection()
{
    using namespace DxUi;

    const bool edited = RetryClipboardSensitiveAction([]()
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* combo = root->AddChild<ComboBox>();
        combo->SetEditable(true);
        combo->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 32.0f));
        combo->SetItems({ComboBox::Item{L"alpha", L"Alpha"},
                         ComboBox::Item{L"alphax", L"Alphax"},
                         ComboBox::Item{L"alphabeta", L"Alphabeta"},
                         ComboBox::Item{L"beta", L"Beta"}});
        combo->SetText(L"alpha");

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(combo);
        combo->SetEditableSelectionRange(combo->GetText().size(), combo->GetText().size());
        window.Host().SyncTextInput(combo);

        if (! combo->GetSelectedIndex().has_value() || combo->GetSelectedIndex().value() != 0u)
        {
            return false;
        }

        static_cast<void>(SendMessageW(window.Hwnd(), WM_CHAR, L'x', 0));
        NativeTextInputState state{};
        if (combo->GetText() != L"alphax" || ! combo->GetSelectedIndex().has_value() || combo->GetSelectedIndex().value() != 1u ||
            ! window.Host().TryReadNativeTextInputState(combo, state) || state.text != L"alphax" || state.caretIndex != 6u)
        {
            return false;
        }

        SendNativeCtrlKey(window.Hwnd(), 'Z');
        if (combo->GetText() != L"alpha" || ! combo->GetSelectedIndex().has_value() || combo->GetSelectedIndex().value() != 0u)
        {
            return false;
        }

        SendNativeCtrlKey(window.Hwnd(), 'Y');
        if (combo->GetText() != L"alphax" || ! combo->GetSelectedIndex().has_value() || combo->GetSelectedIndex().value() != 1u)
        {
            return false;
        }

        combo->SetText(L"alpha");
        combo->SetEditableSelectionRange(combo->GetText().size(), combo->GetText().size());
        window.Host().SyncTextInput(combo);
        if (! SetClipboardUnicodeTextForTest(window.Hwnd(), L"beta"))
        {
            return false;
        }

        SendNativeCtrlKey(window.Hwnd(), 'V');
        return combo->GetText() == L"alphabeta" && combo->GetSelectedIndex().has_value() && combo->GetSelectedIndex().value() == 2u &&
               window.Host().TryReadNativeTextInputState(combo, state) && state.text == L"alphabeta" && state.caretIndex == combo->GetText().size();
    });

    Require(edited, "native editable combo exact-match typing, undo/redo, and paste keep selected item synchronized");
}

void TestNativeTextInputBackendEditableComboDeleteKeysAndPathWordDeleteSyncState()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* combo = root->AddChild<ComboBox>();
    combo->SetEditable(true);
    combo->SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 32.0f));
    combo->SetText(L"alpha beta gamma");

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(combo);

    NativeTextInputState state{};
    combo->SetEditableSelectionRange(6u, 6u);
    window.Host().SyncTextInput(combo);
    SendNativeKey(window.Hwnd(), VK_DELETE);
    Require(combo->GetText() == L"alpha eta gamma", "native editable combo delete removes the next character");
    Require(window.Host().TryReadNativeTextInputState(combo, state), "native editable combo delete keeps state readable");
    Require(state.text == combo->GetText() && state.caretIndex == 6u && ! state.selectionAnchorIndex.has_value(),
            "native editable combo delete syncs collapsed caret state");

    combo->SetEditableSelectionRange(10u, 10u);
    window.Host().SyncTextInput(combo);
    SendNativeCtrlKey(window.Hwnd(), VK_DELETE);
    Require(combo->GetText() == L"alpha eta ", "native editable combo ctrl+delete removes the next word segment");
    Require(window.Host().TryReadNativeTextInputState(combo, state), "native editable combo ctrl+delete keeps state readable");
    Require(state.text == combo->GetText() && state.caretIndex == 10u && ! state.selectionAnchorIndex.has_value(),
            "native editable combo ctrl+delete syncs collapsed caret state");

    combo->SetText(L"select all candidate");
    window.Host().SyncTextInput(combo);
    SendNativeCtrlKey(window.Hwnd(), 'A');
    static_cast<void>(SendMessageW(window.Hwnd(), WM_CHAR, L'Z', 0));
    Require(combo->GetText() == L"Z", "native editable combo ctrl+a followed by typing replaces the full text");

    const std::wstring pathText = L"C:\\repo\\.build\\x64\\Debug";
    combo->SetText(pathText);
    combo->SetEditableSelectionRange(pathText.size(), pathText.size());
    window.Host().SyncTextInput(combo);
    SendNativeCtrlKey(window.Hwnd(), VK_BACK);
    Require(combo->GetText() == L"C:\\repo\\.build\\x64\\", "native editable combo ctrl+backspace deletes only the previous path segment");
    Require(combo->GetText().find(L'\x7F') == std::wstring_view::npos, "native editable combo ctrl+backspace does not insert the translated delete character");

    combo->SetText(pathText);
    combo->SetEditableSelectionRange(pathText.size(), pathText.size());
    window.Host().SyncTextInput(combo);
    SendNativeCtrlKey(window.Hwnd(), VK_BACK);
    SendNativeCtrlKey(window.Hwnd(), VK_BACK);
    Require(combo->GetText() == L"C:\\repo\\.build\\", "native editable combo repeated ctrl+backspace keeps deleting meaningful path segments");
    Require(window.Host().TryReadNativeTextInputState(combo, state), "native editable combo path deletion keeps state readable");
    Require(state.text == combo->GetText() && state.caretIndex == combo->GetText().size() && ! state.selectionAnchorIndex.has_value(),
            "native editable combo path deletion syncs native state");
}

// Q7 of the 10 October review: Alt with a character that names no mnemonic is the system's, as over a Win32 edit control
// (Alt+Space opens the window menu, a menu bar takes its access keys). The native backend typed it into the focused field.
void TestNativeTextInputBackendLeavesASystemCharacterToTheSystem()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha");
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    // Straight to the host: DefWindowProc would beep for a character no menu takes.
    bool handled = true;
    static_cast<void>(window.Host().HandleMessage(window.Hwnd(), WM_SYSCHAR, L'Z', 0, handled));

    NativeTextInputState state;
    Require(! handled, "the host leaves a system character that names no mnemonic to the system");
    Require(window.Host().TryReadNativeTextInputState(field, state), "native session state is readable after a system character");
    Require(field->GetText() == L"alpha" && state.text == L"alpha" && state.caretIndex == 5u, "the focused field types nothing");
}

void TestNativeTextInputBackendSyncsKeySelectionIntoSessionState()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha");
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_LEFT, 0));

    NativeTextInputState state;
    Require(window.Host().TryReadNativeTextInputState(field, state), "native session state is readable after key input");
    Require(state.text == L"alpha", "native session state preserves text after left arrow");
    Require(state.caretIndex == 4u, "native session state mirrors caret after left arrow");
}

void TestNativeTextInputBackendExposesBackendNeutralTextInputState()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha");
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_LEFT, 0));

    TextInputState state;
    Require(window.Host().TryReadTextInputState(field, state), "native session is readable through backend-neutral text input state");
    Require(state.text == L"alpha", "backend-neutral text input state mirrors native text");
    Require(state.caretIndex == 4u, "backend-neutral text input state mirrors native caret");
    Require(! state.selectionAnchorIndex.has_value(), "backend-neutral text input state mirrors collapsed native selection");
}

void TestNativeTextInputBackendSurrogatePairDeletionSyncsState()
{
    using namespace DxUi;

    auto makeText = []()
    {
        std::wstring text = L"A";
        text.push_back(static_cast<wchar_t>(0xD83D));
        text.push_back(static_cast<wchar_t>(0xDE00));
        text.push_back(L'B');
        return text;
    };

    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(makeText());
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        SendNativeKey(window.Hwnd(), VK_LEFT);
        SendNativeKey(window.Hwnd(), VK_BACK);

        NativeTextInputState state;
        Require(window.Host().TryReadNativeTextInputState(field, state), "native session state is readable after surrogate-pair backspace");
        Require(field->GetText() == L"AB", "native backspace removes the full surrogate pair instead of one code unit");
        Require(state.text == L"AB", "native session state mirrors surrogate-pair backspace text");
        Require(state.caretIndex == 1u, "native session state mirrors surrogate-pair backspace caret");
    }

    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(makeText());
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        SendNativeKey(window.Hwnd(), VK_HOME);
        SendNativeKey(window.Hwnd(), VK_RIGHT);
        SendNativeKey(window.Hwnd(), VK_DELETE);

        NativeTextInputState state;
        Require(window.Host().TryReadNativeTextInputState(field, state), "native session state is readable after surrogate-pair delete");
        Require(field->GetText() == L"AB", "native delete removes the full surrogate pair instead of one code unit");
        Require(state.text == L"AB", "native session state mirrors surrogate-pair delete text");
        Require(state.caretIndex == 1u, "native session state mirrors surrogate-pair delete caret");
    }
}

void TestNativeTextInputBackendEmojiZwJDeletionSyncsState()
{
    using namespace DxUi;

    auto makeText = []()
    {
        std::wstring text = L"A";
        text += MakeWomanTechnologistTextElement();
        text.push_back(L'B');
        return text;
    };

    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(makeText());
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        SendNativeKey(window.Hwnd(), VK_LEFT);
        SendNativeKey(window.Hwnd(), VK_BACK);

        NativeTextInputState state;
        Require(window.Host().TryReadNativeTextInputState(field, state), "native session state is readable after emoji ZWJ backspace");
        Require(field->GetText() == L"AB", "native backspace removes the full emoji ZWJ text element");
        Require(state.text == L"AB", "native session state mirrors emoji ZWJ backspace text");
        Require(state.caretIndex == 1u, "native session state mirrors emoji ZWJ backspace caret");
    }

    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(makeText());
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        SendNativeKey(window.Hwnd(), VK_HOME);
        SendNativeKey(window.Hwnd(), VK_RIGHT);
        SendNativeKey(window.Hwnd(), VK_DELETE);

        NativeTextInputState state;
        Require(window.Host().TryReadNativeTextInputState(field, state), "native session state is readable after emoji ZWJ delete");
        Require(field->GetText() == L"AB", "native delete removes the full emoji ZWJ text element");
        Require(state.text == L"AB", "native session state mirrors emoji ZWJ delete text");
        Require(state.caretIndex == 1u, "native session state mirrors emoji ZWJ delete caret");
    }
}

void TestNativeTextInputBackendRegionalIndicatorFlagDeletionSyncsState()
{
    using namespace DxUi;

    auto makeText = []()
    {
        std::wstring text = L"A";
        text += MakeUsFlagTextElement();
        text.push_back(L'B');
        return text;
    };

    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(makeText());
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        SendNativeKey(window.Hwnd(), VK_LEFT);
        SendNativeKey(window.Hwnd(), VK_BACK);

        NativeTextInputState state;
        Require(window.Host().TryReadNativeTextInputState(field, state), "native session state is readable after regional-indicator flag backspace");
        Require(field->GetText() == L"AB", "native backspace removes the full regional-indicator flag text element");
        Require(state.text == L"AB", "native session state mirrors regional-indicator flag backspace text");
        Require(state.caretIndex == 1u, "native session state mirrors regional-indicator flag backspace caret");
    }

    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(makeText());
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        SendNativeKey(window.Hwnd(), VK_HOME);
        SendNativeKey(window.Hwnd(), VK_RIGHT);
        SendNativeKey(window.Hwnd(), VK_DELETE);

        NativeTextInputState state;
        Require(window.Host().TryReadNativeTextInputState(field, state), "native session state is readable after regional-indicator flag delete");
        Require(field->GetText() == L"AB", "native delete removes the full regional-indicator flag text element");
        Require(state.text == L"AB", "native session state mirrors regional-indicator flag delete text");
        Require(state.caretIndex == 1u, "native session state mirrors regional-indicator flag delete caret");
    }
}

void TestNativeTextInputBackendEmojiSuffixDeletionSyncsState()
{
    using namespace DxUi;

    const auto verifyBackspace = [](const std::wstring& textElement, const char* textMessage, const char* stateMessage)
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root         = std::make_unique<Panel>();
        std::wstring text = L"A";
        text += textElement;
        text.push_back(L'B');
        auto* field = root->AddChild<TextField>(text);
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        SendNativeKey(window.Hwnd(), VK_LEFT);
        SendNativeKey(window.Hwnd(), VK_BACK);

        NativeTextInputState state;
        Require(window.Host().TryReadNativeTextInputState(field, state), "native session state is readable after emoji suffix backspace");
        Require(field->GetText() == L"AB", textMessage);
        Require(state.text == L"AB", stateMessage);
        Require(state.caretIndex == 1u, "native session state mirrors emoji suffix backspace caret");
    };

    const auto verifyDelete = [](const std::wstring& textElement, const char* textMessage, const char* stateMessage)
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root         = std::make_unique<Panel>();
        std::wstring text = L"A";
        text += textElement;
        text.push_back(L'B');
        auto* field = root->AddChild<TextField>(text);
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        SendNativeKey(window.Hwnd(), VK_HOME);
        SendNativeKey(window.Hwnd(), VK_RIGHT);
        SendNativeKey(window.Hwnd(), VK_DELETE);

        NativeTextInputState state;
        Require(window.Host().TryReadNativeTextInputState(field, state), "native session state is readable after emoji suffix delete");
        Require(field->GetText() == L"AB", textMessage);
        Require(state.text == L"AB", stateMessage);
        Require(state.caretIndex == 1u, "native session state mirrors emoji suffix delete caret");
    };

    verifyBackspace(MakeHeartVariationTextElement(),
                    "native backspace removes the variation-selector emoji text element",
                    "native session state mirrors variation-selector emoji backspace text");
    verifyDelete(MakeHeartVariationTextElement(),
                 "native delete removes the variation-selector emoji text element",
                 "native session state mirrors variation-selector emoji delete text");
    verifyBackspace(MakeThumbsUpMediumSkinToneTextElement(),
                    "native backspace removes the skin-tone emoji text element",
                    "native session state mirrors skin-tone emoji backspace text");
    verifyDelete(MakeThumbsUpMediumSkinToneTextElement(),
                 "native delete removes the skin-tone emoji text element",
                 "native session state mirrors skin-tone emoji delete text");
}

void TestNativeTextInputBackendEmojiShiftSelectionSyncsState()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    std::wstring text = L"A";
    text += MakeWomanTechnologistTextElement();
    text.push_back(L'B');

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(text);
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 28.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    SendNativeKey(window.Hwnd(), VK_LEFT);
    SendNativeShiftKey(window.Hwnd(), VK_LEFT);

    NativeTextInputState state;
    Require(window.Host().TryReadNativeTextInputState(field, state), "native session state is readable after emoji shift-selection");
    Require(state.caretIndex == 1u, "native shift-left lands at the start of the emoji text element");
    Require(state.selectionAnchorIndex.has_value() && state.selectionAnchorIndex.value() == 6u,
            "native shift-left anchors at the end of the emoji text element");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_CHAR, static_cast<WPARAM>(L'X'), 0));

    Require(window.Host().TryReadNativeTextInputState(field, state), "native session state is readable after emoji selection replacement");
    Require(field->GetText() == L"AXB", "native emoji shift-selection replacement removes the full text element");
    Require(state.text == L"AXB", "native session state mirrors emoji shift-selection replacement text");
    Require(state.caretIndex == 2u, "native session state mirrors emoji shift-selection replacement caret");
}

void TestNativeTextInputBackendCtrlWordDeletionSyncsState()
{
    using namespace DxUi;

    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(L"alpha beta");
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 28.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        SendNativeCtrlKey(window.Hwnd(), VK_BACK);

        NativeTextInputState state;
        Require(window.Host().TryReadNativeTextInputState(field, state), "native session state is readable after ctrl+backspace");
        Require(field->GetText() == L"alpha ", "native ctrl+backspace deletes the previous word");
        Require(state.text == L"alpha ", "native session state mirrors ctrl+backspace text");
        Require(state.caretIndex == field->GetText().size(), "native session state mirrors ctrl+backspace caret");
    }

    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(L"alpha beta gamma");
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 28.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        SendNativeKey(window.Hwnd(), VK_HOME);
        SendNativeCtrlKey(window.Hwnd(), VK_DELETE);

        NativeTextInputState state;
        Require(window.Host().TryReadNativeTextInputState(field, state), "native session state is readable after ctrl+delete");
        Require(field->GetText() == L"beta gamma", "native ctrl+delete deletes the next word and following spacing");
        Require(state.text == L"beta gamma", "native session state mirrors ctrl+delete text");
        Require(state.caretIndex == 0u, "native session state mirrors ctrl+delete caret");
    }
}

void TestNativeTextInputBackendPointerCaretPlacementSyncsState()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta");
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 28.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(50, 12)));
    static_cast<void>(SendMessageW(window.Hwnd(), WM_LBUTTONUP, 0, MAKELPARAM(50, 12)));
    static_cast<void>(SendMessageW(window.Hwnd(), WM_CHAR, L'X', 0));

    NativeTextInputState state;
    Require(window.Host().TryReadNativeTextInputState(field, state), "native session state is readable after pointer caret placement");
    const size_t insertionIndex = field->GetText().find(L'X');
    Require(insertionIndex >= 3u && insertionIndex <= 8u, "native pointer caret placement inserts text near the clicked location");
    Require(state.text == field->GetText(), "native session state mirrors pointer-placed character insertion text");
    Require(state.caretIndex == insertionIndex + 1u, "native session state mirrors pointer-placed character insertion caret");
}

void TestNativeTextInputBackendSingleLineDoubleClickSelectsWordOnHostHwnd()
{
    using namespace DxUi;

    constexpr std::wstring_view kText = L"Contact alpha@example-domain.com now";
    const size_t expectedStart        = kText.find(L"domain");
    Require(expectedStart != std::wstring_view::npos, "native double-click word-selection test locates target word");
    const size_t expectedEnd = expectedStart + std::wstring_view(L"domain").size();

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(std::wstring(kText));
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 420.0f, 28.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    Require(FindTextInputBridgeEdit(window.Hwnd()) == nullptr, "native double-click word-selection test does not create a hidden bridge child");
    Require(window.Host().GetTextInputHwnd() == window.Hwnd(), "native double-click word-selection test keeps input on the host hwnd");

    const POINT clickPoint =
        GetNativeTextClientPointForCaretIndex(window, *field, expectedStart + 1u, "native double-click word-selection test can locate the target caret");
    const LPARAM clickLp = MAKELPARAM(clickPoint.x, clickPoint.y);

    field->SetSelectionRange(0u, field->GetText().size());
    window.Host().SyncTextInput(field);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, clickLp));
    static_cast<void>(SendMessageW(window.Hwnd(), WM_LBUTTONUP, 0, clickLp));
    static_cast<void>(SendMessageW(window.Hwnd(), WM_LBUTTONDBLCLK, MK_LBUTTON, clickLp));
    static_cast<void>(SendMessageW(window.Hwnd(), WM_LBUTTONUP, 0, clickLp));

    RequireNativeTextSelection(
        window.Host(), *field, expectedStart, expectedEnd, "native host-HWND double-click selects exactly the punctuation-delimited word");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_CHAR, L'X', 0));

    NativeTextInputState state{};
    Require(window.Host().TryReadNativeTextInputState(field, state), "native double-click replacement keeps session state readable");
    Require(field->GetText() == L"Contact alpha@example-X.com now", "native double-click selected word is replaced by typed text");
    Require(state.text == field->GetText(), "native double-click replacement syncs retained text into native state");
}

void TestNativeTextInputBackendSingleLineRepeatedClicksWithoutClassDoubleClicksSelectWord()
{
    using namespace DxUi;

    constexpr std::wstring_view kText = L"Contact alpha@example-domain.com now";
    const size_t expectedStart        = kText.find(L"domain");
    Require(expectedStart != std::wstring_view::npos, "native repeated-click word-selection test locates target word");
    const size_t expectedEnd = expectedStart + std::wstring_view(L"domain").size();

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(std::wstring(kText));
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 420.0f, 28.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    Require((GetClassLongPtrW(window.Hwnd(), GCL_STYLE) & CS_DBLCLKS) == 0, "native repeated-click test uses a host class without CS_DBLCLKS");
    Require(FindTextInputBridgeEdit(window.Hwnd()) == nullptr, "native repeated-click word-selection test does not create a hidden bridge child");
    Require(window.Host().GetTextInputHwnd() == window.Hwnd(), "native repeated-click word-selection test keeps input on the host hwnd");

    const POINT clickPoint =
        GetNativeTextClientPointForCaretIndex(window, *field, expectedStart + 1u, "native repeated-click word-selection test can locate the target caret");
    const LPARAM clickLp = MAKELPARAM(clickPoint.x, clickPoint.y);

    field->SetSelectionRange(0u, field->GetText().size());
    window.Host().SyncTextInput(field);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, clickLp));
    static_cast<void>(SendMessageW(window.Hwnd(), WM_LBUTTONUP, 0, clickLp));
    static_cast<void>(SendMessageW(window.Hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, clickLp));
    static_cast<void>(SendMessageW(window.Hwnd(), WM_LBUTTONUP, 0, clickLp));

    RequireNativeTextSelection(
        window.Host(), *field, expectedStart, expectedEnd, "native repeated clicks synthesize double-click word selection on host classes without CS_DBLCLKS");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_CHAR, L'X', 0));

    NativeTextInputState state{};
    Require(window.Host().TryReadNativeTextInputState(field, state), "native repeated-click replacement keeps session state readable");
    Require(field->GetText() == L"Contact alpha@example-X.com now", "native repeated-click selected word is replaced by typed text");
    Require(state.text == field->GetText(), "native repeated-click replacement syncs retained text into native state");
}

void TestNativeTextInputBackendSingleLineThirdClickSelectsAllOnHostHwnd()
{
    using namespace DxUi;

    constexpr std::wstring_view kText = L"alpha beta";
    const size_t targetIndex          = kText.find(L"beta");
    Require(targetIndex != std::wstring_view::npos, "native third-click select-all test locates target word");

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(std::wstring(kText));
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 28.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    Require(FindTextInputBridgeEdit(window.Hwnd()) == nullptr, "native third-click select-all test does not create a hidden bridge child");
    Require(window.Host().GetTextInputHwnd() == window.Hwnd(), "native third-click select-all test keeps input on the host hwnd");

    const POINT clickPoint =
        GetNativeTextClientPointForCaretIndex(window, *field, targetIndex + 1u, "native third-click select-all test can locate the target caret");
    const LPARAM clickLp = MAKELPARAM(clickPoint.x, clickPoint.y);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, clickLp));
    static_cast<void>(SendMessageW(window.Hwnd(), WM_LBUTTONUP, 0, clickLp));
    static_cast<void>(SendMessageW(window.Hwnd(), WM_LBUTTONDBLCLK, MK_LBUTTON, clickLp));
    static_cast<void>(SendMessageW(window.Hwnd(), WM_LBUTTONUP, 0, clickLp));
    static_cast<void>(SendMessageW(window.Hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, clickLp));
    static_cast<void>(SendMessageW(window.Hwnd(), WM_LBUTTONUP, 0, clickLp));

    RequireNativeTextSelection(window.Host(), *field, 0u, field->GetText().size(), "native host-HWND third click selects the full text");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_CHAR, L'Q', 0));

    NativeTextInputState state{};
    Require(window.Host().TryReadNativeTextInputState(field, state), "native third-click replacement keeps session state readable");
    Require(field->GetText() == L"Q", "native third-click selected all text is replaced by typed text");
    Require(state.text == L"Q" && state.caretIndex == 1u && ! state.selectionAnchorIndex.has_value(),
            "native third-click replacement syncs collapsed caret state");
}

void TestNativeTextInputBackendSingleLineDragSelectionReplacesRangeOnHostHwnd()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta");
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 28.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    Require(FindTextInputBridgeEdit(window.Hwnd()) == nullptr, "native drag-selection test does not create a hidden bridge child");
    Require(window.Host().GetTextInputHwnd() == window.Hwnd(), "native drag-selection test keeps input on the host hwnd");

    POINT startPoint = GetNativeTextClientPointForCaretIndex(window, *field, 0u, "native drag-selection test can locate the start caret");
    POINT endPoint   = GetNativeTextClientPointForCaretIndex(window, *field, field->GetText().size(), "native drag-selection test can locate the end caret");
    startPoint.x -= 4;
    endPoint.x += 4;

    const LPARAM startLp = MAKELPARAM(startPoint.x, startPoint.y);
    const LPARAM endLp   = MAKELPARAM(endPoint.x, endPoint.y);
    static_cast<void>(SendMessageW(window.Hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, startLp));
    static_cast<void>(SendMessageW(window.Hwnd(), WM_MOUSEMOVE, MK_LBUTTON, endLp));
    static_cast<void>(SendMessageW(window.Hwnd(), WM_LBUTTONUP, 0, endLp));

    RequireNativeTextSelection(window.Host(), *field, 0u, field->GetText().size(), "native host-HWND drag selects the full text range");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_CHAR, L'Z', 0));

    NativeTextInputState state{};
    Require(window.Host().TryReadNativeTextInputState(field, state), "native drag-selection replacement keeps session state readable");
    Require(field->GetText() == L"Z", "native dragged selection is replaced by typed text");
    Require(state.text == L"Z" && state.caretIndex == 1u && ! state.selectionAnchorIndex.has_value(),
            "native drag-selection replacement syncs collapsed caret state");
}

void TestNativeTextInputBackendMixedBiDiDragSelectionCopiesLogicalOrderOnHostHwnd()
{
    using namespace DxUi;

    const auto verifyScenario = [](FlowDirection flowDirection, bool logicalStartIsVisuallyBeforeLogicalEnd)
    {
        constexpr std::wstring_view mixedBiDiText = L"abc \x05D0\x05D1\x05D2";

        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root = std::make_unique<Panel>();
        root->SetFlowDirection(flowDirection);
        auto* field = root->AddChild<TextField>(std::wstring(mixedBiDiText));
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 28.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        Require(FindTextInputBridgeEdit(window.Hwnd()) == nullptr, "native mixed BiDi drag keeps the hidden bridge child absent");
        Require(window.Host().GetTextInputHwnd() == window.Hwnd(), "native mixed BiDi drag keeps input on the host hwnd");

        POINT logicalStartPoint = GetNativeTextClientPointForCaretIndex(window, *field, 0u, "native mixed BiDi drag locates the logical start caret");
        POINT logicalEndPoint =
            GetNativeTextClientPointForCaretIndex(window, *field, field->GetText().size(), "native mixed BiDi drag locates the cross-script target caret");
        if (logicalStartIsVisuallyBeforeLogicalEnd)
        {
            Require(logicalStartPoint.x < logicalEndPoint.x, "native mixed BiDi ltr drag uses left-to-right visual caret order");
        }
        else
        {
            Require(logicalStartPoint.x > logicalEndPoint.x, "native mixed BiDi rtl drag uses right-to-left visual caret order");
        }

        TextFieldDebugSingleLinePaintState paint{};
        Require(field->DebugGetSingleLinePaintState(window.Host(), paint), "native mixed BiDi drag exposes the single-line text rectangle");
        const auto pointFromDip = [&window](float xDip, float yDip)
        { return POINT{static_cast<LONG>(std::lround(window.Host().DipsToPixels(xDip))), static_cast<LONG>(std::lround(window.Host().DipsToPixels(yDip)))}; };
        const float yDip = (paint.textRect.top + paint.textRect.bottom) * 0.5f;
        POINT dragStart =
            logicalStartIsVisuallyBeforeLogicalEnd ? pointFromDip(paint.textRect.left + 1.0f, yDip) : pointFromDip(paint.textRect.right - 1.0f, yDip);
        POINT dragEnd =
            logicalStartIsVisuallyBeforeLogicalEnd ? pointFromDip(paint.textRect.right - 1.0f, yDip) : pointFromDip(paint.textRect.left + 1.0f, yDip);

        const LPARAM startLp = MAKELPARAM(dragStart.x, dragStart.y);
        const LPARAM endLp   = MAKELPARAM(dragEnd.x, dragEnd.y);
        static_cast<void>(SendMessageW(window.Hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, startLp));
        static_cast<void>(SendMessageW(window.Hwnd(), WM_MOUSEMOVE, MK_LBUTTON, endLp));
        static_cast<void>(SendMessageW(window.Hwnd(), WM_LBUTTONUP, 0, endLp));

        const std::optional<std::pair<size_t, size_t>> selection = field->GetSelectionRange();
        Require(selection.has_value(), "native mixed BiDi drag produces a retained selection");
        Require(selection.value().first < 4u, "native mixed BiDi drag starts before the rtl script run");
        Require(selection.value().second > 4u, "native mixed BiDi drag crosses into the rtl script run");
        Require(selection.value().second <= field->GetText().size(), "native mixed BiDi drag keeps selection within logical text");
        const std::wstring expectedSelectedText(mixedBiDiText.substr(selection.value().first, selection.value().second - selection.value().first));
        RequireNativeTextSelection(
            window.Host(), *field, selection.value().first, selection.value().second, "native mixed BiDi drag syncs cross-script selection to state");
        Require(SetClipboardUnicodeTextForTest(window.Hwnd(), L"sentinel"), "clipboard initialized before native mixed BiDi drag copy");
        static_cast<void>(SendMessageW(window.Hwnd(), WM_COPY, 0, 0));

        const std::optional<std::wstring> clipboardText = ReadClipboardUnicodeTextForTest(window.Hwnd());
        Require(clipboardText.has_value(), "native mixed BiDi drag copy writes readable clipboard text");
        Require(clipboardText.value() != L"sentinel", "native mixed BiDi drag copy routes WM_COPY to the focused text field");
        Require(clipboardText.value().size() == expectedSelectedText.size(), "native mixed BiDi drag copy keeps logical text length");
        Require(clipboardText.value() == expectedSelectedText, "native mixed BiDi drag copy keeps logical UTF-16 order");
        return true;
    };

    Require(RetryClipboardSensitiveAction([&] { return verifyScenario(FlowDirection::LeftToRight, true); }),
            "native mixed BiDi ltr drag selection copies logical UTF-16 order");
    Require(RetryClipboardSensitiveAction([&] { return verifyScenario(FlowDirection::RightToLeft, false); }),
            "native mixed BiDi rtl drag selection copies logical UTF-16 order");
}

void TestNativeTextInputBackendMixedBiDiPointerHitTestMatchesDirectWriteVisualOrderOnHostHwnd()
{
    using namespace DxUi;

    constexpr std::wstring_view mixedBiDiText = L"abc \x05D0\x05D1\x05D2 123";
    constexpr std::array<DirectWritePointerSpan, 3u> spans{
        DirectWritePointerSpan{0u, 1u}, DirectWritePointerSpan{5u, 6u}, DirectWritePointerSpan{mixedBiDiText.size() - 1u, mixedBiDiText.size()}};

    VerifyNativeTextInputPointerScenarioMatchesDirectWrite(
        mixedBiDiText, FlowDirection::LeftToRight, spans, "native mixed BiDi ltr pointer hit-test matches DirectWrite logical index");
    VerifyNativeTextInputPointerScenarioMatchesDirectWrite(
        mixedBiDiText, FlowDirection::RightToLeft, spans, "native mixed BiDi rtl pointer hit-test matches DirectWrite logical index");
}

void TestNativeTextInputBackendBiDiPointerScenarioMatrixMatchesDirectWriteOnHostHwnd()
{
    using namespace DxUi;

    VerifyNativeTextInputPointerScenarioMatchesDirectWrite(
        L"abc 123 xyz",
        FlowDirection::LeftToRight,
        std::array<DirectWritePointerSpan, 3u>{DirectWritePointerSpan{0u, 1u}, DirectWritePointerSpan{4u, 5u}, DirectWritePointerSpan{10u, 11u}},
        "native ltr text pointer matrix matches DirectWrite");
    VerifyNativeTextInputPointerScenarioMatchesDirectWrite(
        L"\x05D0\x05D1\x05D2 \x05D3\x05D4\x05D5",
        FlowDirection::RightToLeft,
        std::array<DirectWritePointerSpan, 3u>{DirectWritePointerSpan{0u, 1u}, DirectWritePointerSpan{4u, 5u}, DirectWritePointerSpan{6u, 7u}},
        "native rtl text pointer matrix matches DirectWrite");
    VerifyNativeTextInputPointerScenarioMatchesDirectWrite(
        L"\x0627\x0628\x062C 123 abc",
        FlowDirection::RightToLeft,
        std::array<DirectWritePointerSpan, 3u>{DirectWritePointerSpan{0u, 1u}, DirectWritePointerSpan{5u, 6u}, DirectWritePointerSpan{10u, 11u}},
        "native arabic digits pointer matrix matches DirectWrite");

    std::wstring rtlWithSurrogate = L"\x05D0\x05D1 ";
    rtlWithSurrogate += MakeGrinningFaceTextElement();
    rtlWithSurrogate += L" \x05D2\x05D3";
    VerifyNativeTextInputPointerScenarioMatchesDirectWrite(
        rtlWithSurrogate,
        FlowDirection::RightToLeft,
        std::array<DirectWritePointerSpan, 3u>{DirectWritePointerSpan{0u, 1u}, DirectWritePointerSpan{3u, 5u}, DirectWritePointerSpan{7u, 8u}},
        "native rtl surrogate pointer matrix matches DirectWrite");

    const std::wstring pathLikeRtl = L"C:\\src\\\x05D0\x05D1\x05D2\\file.txt";
    VerifyNativeTextInputPointerScenarioMatchesDirectWrite(
        pathLikeRtl,
        FlowDirection::RightToLeft,
        std::array<DirectWritePointerSpan, 3u>{
            DirectWritePointerSpan{0u, 1u}, DirectWritePointerSpan{7u, 8u}, DirectWritePointerSpan{pathLikeRtl.size() - 1u, pathLikeRtl.size()}},
        "native rtl path-like pointer matrix matches DirectWrite");
}

void TestNativeTextInputBackendBiDiKeyboardLogicalBoundaryCommandsSyncState()
{
    using namespace DxUi;

    constexpr std::wstring_view originalText = L"ab \x05D0\x05D1 cd";

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root = std::make_unique<Panel>();
    root->SetFlowDirection(FlowDirection::RightToLeft);
    auto* field = root->AddChild<TextField>(std::wstring(originalText));
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 28.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    Require(FindTextInputBridgeEdit(window.Hwnd()) == nullptr, "native BiDi keyboard test keeps the hidden bridge child absent");
    Require(window.Host().GetTextInputHwnd() == window.Hwnd(), "native BiDi keyboard test keeps input on the host hwnd");

    auto resetTextAndCaret = [&](size_t caretIndex)
    {
        field->SetText(std::wstring(originalText));
        field->SetSelectionRange(caretIndex, caretIndex);
        window.Host().SyncTextInput(field);
    };
    auto requireCollapsedState = [&](size_t expectedCaret, const char* context)
    {
        NativeTextInputState state{};
        Require(window.Host().TryReadNativeTextInputState(field, state), context);
        Require(state.flowDirection == FlowDirection::RightToLeft, context);
        Require(state.text == field->GetText(), context);
        Require(state.caretIndex == expectedCaret, context);
        Require(! state.selectionAnchorIndex.has_value(), context);
    };

    resetTextAndCaret(4u);
    SendNativeKey(window.Hwnd(), VK_HOME);
    requireCollapsedState(0u, "native BiDi keyboard Home moves to the logical start");

    resetTextAndCaret(4u);
    SendNativeCtrlKey(window.Hwnd(), VK_END);
    requireCollapsedState(originalText.size(), "native BiDi keyboard Ctrl+End moves to the logical end");

    resetTextAndCaret(originalText.size());
    SendNativeShiftKey(window.Hwnd(), VK_HOME);
    RequireNativeTextSelection(window.Host(), *field, 0u, originalText.size(), "native BiDi keyboard Shift+Home selects to logical start");

    SendNativeKey(window.Hwnd(), VK_RIGHT);
    requireCollapsedState(originalText.size(), "native BiDi keyboard right arrow collapses the full selection to the logical end");

    resetTextAndCaret(0u);
    SendNativeShiftKey(window.Hwnd(), VK_END);
    RequireNativeTextSelection(window.Host(), *field, 0u, originalText.size(), "native BiDi keyboard Shift+End selects to logical end");

    resetTextAndCaret(4u);
    SendNativeKey(window.Hwnd(), VK_LEFT);
    requireCollapsedState(3u, "native BiDi keyboard left arrow keeps current logical-order semantics");
    SendNativeKey(window.Hwnd(), VK_RIGHT);
    requireCollapsedState(4u, "native BiDi keyboard right arrow keeps current logical-order semantics");

    resetTextAndCaret(4u);
    SendNativeKey(window.Hwnd(), VK_BACK);
    requireCollapsedState(3u, "native BiDi keyboard Backspace syncs state after deleting before the script boundary");
    Require(field->GetText() == L"ab \x05D1 cd", "native BiDi keyboard Backspace deletes the previous logical Hebrew code unit");

    resetTextAndCaret(4u);
    SendNativeKey(window.Hwnd(), VK_DELETE);
    requireCollapsedState(4u, "native BiDi keyboard Delete syncs state after deleting at the script boundary");
    Require(field->GetText() == L"ab \x05D0 cd", "native BiDi keyboard Delete deletes the next logical Hebrew code unit");
}

void TestNativeTextInputBackendMixedBiDiEditTransactionsPreserveLogicalOrder()
{
    using namespace DxUi;

    const bool edited = RetryClipboardSensitiveAction([]()
    {
        constexpr std::wstring_view originalText          = L"ab \x05D0\x05D1 cd/ef 123";
        constexpr std::wstring_view selectedHebrewText    = L"\x05D0\x05D1";
        constexpr std::wstring_view replacementHebrewText = L"\x05D2\x05D3";
        constexpr size_t hebrewStart                      = 3u;
        constexpr size_t hebrewEnd                        = 5u;

        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root = std::make_unique<Panel>();
        root->SetFlowDirection(FlowDirection::RightToLeft);
        auto* field = root->AddChild<TextField>(std::wstring(originalText));
        field->SetBounds(D2D1::RectF(16.0f, 16.0f, 300.0f, 48.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        Require(FindTextInputBridgeEdit(window.Hwnd()) == nullptr, "native mixed-BiDi transaction test keeps the hidden bridge child absent");
        Require(window.Host().GetTextInputHwnd() == window.Hwnd(), "native mixed-BiDi transaction test keeps input on the host hwnd");

        field->SetSelectionRange(hebrewStart, hebrewEnd);
        window.Host().SyncTextInput(field);
        RequireNativeTextSelection(window.Host(), *field, hebrewStart, hebrewEnd, "native mixed-BiDi transaction starts with logical selection");

        Require(SetClipboardUnicodeTextForTest(window.Hwnd(), L"sentinel"), "clipboard initialized before native mixed-BiDi copy");
        SendNativeCtrlKey(window.Hwnd(), 'C');
        std::optional<std::wstring> clipboardText = ReadClipboardUnicodeTextForTest(window.Hwnd());
        if (! clipboardText.has_value() || clipboardText.value() != selectedHebrewText)
        {
            return false;
        }

        SendNativeCtrlKey(window.Hwnd(), 'X');
        clipboardText = ReadClipboardUnicodeTextForTest(window.Hwnd());
        NativeTextInputState state{};
        if (! clipboardText.has_value() || clipboardText.value() != selectedHebrewText || field->GetText() != L"ab  cd/ef 123" ||
            ! window.Host().TryReadNativeTextInputState(field, state) || state.text != field->GetText() || state.caretIndex != hebrewStart ||
            state.selectionAnchorIndex.has_value())
        {
            return false;
        }

        SendNativeCtrlKey(window.Hwnd(), 'Z');
        if (field->GetText() != originalText)
        {
            return false;
        }
        RequireNativeTextSelection(window.Host(), *field, hebrewStart, hebrewEnd, "native mixed-BiDi undo restores logical selection after cut");

        Require(SetClipboardUnicodeTextForTest(window.Hwnd(), replacementHebrewText), "clipboard initialized before native mixed-BiDi paste");
        SendNativeCtrlKey(window.Hwnd(), 'V');
        if (field->GetText() != L"ab \x05D2\x05D3 cd/ef 123" || ! window.Host().TryReadNativeTextInputState(field, state) || state.text != field->GetText() ||
            state.caretIndex != hebrewEnd || state.selectionAnchorIndex.has_value())
        {
            return false;
        }

        SendNativeCtrlKey(window.Hwnd(), 'Z');
        if (field->GetText() != originalText)
        {
            return false;
        }
        RequireNativeTextSelection(window.Host(), *field, hebrewStart, hebrewEnd, "native mixed-BiDi undo restores logical selection after paste");

        SendNativeCtrlKey(window.Hwnd(), 'Y');
        if (field->GetText() != L"ab \x05D2\x05D3 cd/ef 123" || ! window.Host().TryReadNativeTextInputState(field, state) || state.text != field->GetText() ||
            state.caretIndex != hebrewEnd || state.selectionAnchorIndex.has_value())
        {
            return false;
        }

        field->SetText(std::wstring(originalText));
        field->SetSelectionRange(hebrewEnd, hebrewEnd);
        window.Host().SyncTextInput(field);
        SendNativeCtrlKey(window.Hwnd(), VK_BACK);
        if (field->GetText() != L"ab  cd/ef 123" || ! window.Host().TryReadNativeTextInputState(field, state) || state.text != field->GetText() ||
            state.caretIndex != hebrewStart || state.selectionAnchorIndex.has_value())
        {
            return false;
        }

        field->SetText(std::wstring(originalText));
        field->SetSelectionRange(6u, 6u);
        window.Host().SyncTextInput(field);
        SendNativeCtrlKey(window.Hwnd(), VK_DELETE);
        return field->GetText() == L"ab \x05D0\x05D1 /ef 123" && window.Host().TryReadNativeTextInputState(field, state) && state.text == field->GetText() &&
               state.caretIndex == 6u && ! state.selectionAnchorIndex.has_value();
    });

    Require(edited, "native mixed-BiDi edit transactions preserve logical order and state across copy/cut/paste/undo/redo/word delete");
}

void TestNativeTextInputBackendPointerHitTestDoesNotSplitEmojiTextElements()
{
    using namespace DxUi;

    const auto verifyPointerInsertion = [](const std::wstring& textElement, const char* message)
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        std::wstring text = L"A";
        text += textElement;
        text.push_back(L'B');

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(text);
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 360.0f, 32.0f));
        field->SetClearButtonEnabled(false);

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        SendNativeKey(window.Hwnd(), VK_HOME);
        SendNativeKey(window.Hwnd(), VK_RIGHT);
        D2D1_RECT_F elementStartRect{};
        RECT elementStartScreenRect{};
        Require(window.Host().DebugGetNativeTextInputCaretRect(elementStartRect, elementStartScreenRect),
                "native emoji pointer test can measure the element start caret");

        SendNativeKey(window.Hwnd(), VK_RIGHT);
        D2D1_RECT_F elementEndRect{};
        RECT elementEndScreenRect{};
        Require(window.Host().DebugGetNativeTextInputCaretRect(elementEndRect, elementEndScreenRect),
                "native emoji pointer test can measure the element end caret");

        const float clickX = (elementStartRect.left + elementEndRect.left) * 0.5f;
        const float clickY = (elementStartRect.top + elementStartRect.bottom) * 0.5f;
        SendNativeClick(window.Hwnd(), POINT{static_cast<LONG>(std::lround(clickX)), static_cast<LONG>(std::lround(clickY))});
        static_cast<void>(SendMessageW(window.Hwnd(), WM_CHAR, L'X', 0));

        std::wstring beforeElement = L"AX";
        beforeElement += textElement;
        beforeElement.push_back(L'B');
        std::wstring afterElement = L"A";
        afterElement += textElement;
        afterElement.append(L"XB");
        Require(field->GetText() == beforeElement || field->GetText() == afterElement, message);

        NativeTextInputState state;
        Require(window.Host().TryReadNativeTextInputState(field, state), "native session state is readable after emoji pointer insertion");
        const size_t insertionIndex = field->GetText().find(L'X');
        Require(insertionIndex != std::wstring::npos, "native emoji pointer insertion writes the test character");
        Require(state.text == field->GetText(), "native session state mirrors emoji pointer insertion text");
        Require(state.caretIndex == insertionIndex + 1u, "native session state mirrors emoji pointer insertion caret");
    };

    verifyPointerInsertion(MakeWomanTechnologistTextElement(), "native pointer hit-test does not split a ZWJ emoji text element");
    verifyPointerInsertion(MakeHeartVariationTextElement(), "native pointer hit-test does not split a variation-selector emoji text element");
    verifyPointerInsertion(MakeThumbsUpMediumSkinToneTextElement(), "native pointer hit-test does not split a skin-tone emoji text element");
    verifyPointerInsertion(MakeUsFlagTextElement(), "native pointer hit-test does not split a regional-indicator flag text element");
}

void TestNativeTextInputBackendEditableComboPointerHitTestDoesNotSplitEmojiTextElement()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    const std::wstring textElement = MakeUsFlagTextElement();
    std::wstring text              = L"A";
    text += textElement;
    text.push_back(L'B');

    auto root   = std::make_unique<Panel>();
    auto* combo = root->AddChild<ComboBox>();
    combo->SetEditable(true);
    combo->SetBounds(D2D1::RectF(0.0f, 0.0f, 360.0f, 32.0f));
    combo->SetText(text);

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(combo);

    SendNativeKey(window.Hwnd(), VK_HOME);
    SendNativeKey(window.Hwnd(), VK_RIGHT);
    D2D1_RECT_F elementStartRect{};
    RECT elementStartScreenRect{};
    Require(window.Host().DebugGetNativeTextInputCaretRect(elementStartRect, elementStartScreenRect),
            "native editable combo emoji pointer test can measure the element start caret");

    SendNativeKey(window.Hwnd(), VK_RIGHT);
    D2D1_RECT_F elementEndRect{};
    RECT elementEndScreenRect{};
    Require(window.Host().DebugGetNativeTextInputCaretRect(elementEndRect, elementEndScreenRect),
            "native editable combo emoji pointer test can measure the element end caret");

    const float clickX = (elementStartRect.left + elementEndRect.left) * 0.5f;
    const float clickY = (elementStartRect.top + elementStartRect.bottom) * 0.5f;
    SendNativeClick(window.Hwnd(), POINT{static_cast<LONG>(std::lround(clickX)), static_cast<LONG>(std::lround(clickY))});
    static_cast<void>(SendMessageW(window.Hwnd(), WM_CHAR, L'X', 0));

    std::wstring beforeElement = L"AX";
    beforeElement += textElement;
    beforeElement.push_back(L'B');
    std::wstring afterElement = L"A";
    afterElement += textElement;
    afterElement.append(L"XB");
    Require(combo->GetText() == beforeElement || combo->GetText() == afterElement,
            "native editable combo pointer hit-test does not split a regional-indicator flag text element");

    NativeTextInputState state;
    Require(window.Host().TryReadNativeTextInputState(combo, state), "native editable combo session state is readable after emoji pointer insertion");
    const size_t insertionIndex = combo->GetText().find(L'X');
    Require(insertionIndex != std::wstring::npos, "native editable combo emoji pointer insertion writes the test character");
    Require(state.text == combo->GetText(), "native editable combo session state mirrors emoji pointer insertion text");
    Require(state.caretIndex == insertionIndex + 1u, "native editable combo session state mirrors emoji pointer insertion caret");
}

void TestNativeTextInputBackendNoSelectionCopyLeavesClipboardUnchanged()
{
    using namespace DxUi;

    const bool copied = RetryClipboardSensitiveAction([]()
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(L"alpha");
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);
        Require(SetClipboardUnicodeTextForTest(window.Hwnd(), L"sentinel"), "clipboard initialized before native no-selection ctrl+c");

        SendNativeCtrlKey(window.Hwnd(), 'C');

        const std::optional<std::wstring> clipboardText = ReadClipboardUnicodeTextForTest(window.Hwnd());
        return clipboardText.has_value() && clipboardText.value() == L"sentinel" && field->GetText() == L"alpha" && ! field->GetSelectionRange().has_value();
    });
    Require(copied, "native ctrl+c without selection leaves clipboard and text unchanged");
}

void TestNativeTextInputBackendCtrlCopyCutPasteSyncsState()
{
    using namespace DxUi;

    const bool edited = RetryClipboardSensitiveAction([]()
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(L"alpha beta");
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 28.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);
        Require(SetClipboardUnicodeTextForTest(window.Hwnd(), L"stale"), "clipboard initialized before native ctrl+c");

        SendNativeCtrlKey(window.Hwnd(), 'A');
        const std::optional<std::pair<size_t, size_t>> selectedAll = field->GetSelectionRange();
        if (! selectedAll || selectedAll.value().first != 0u || selectedAll.value().second != field->GetText().size())
        {
            return false;
        }

        SendNativeCtrlKey(window.Hwnd(), 'C');
        std::optional<std::wstring> clipboardText = ReadClipboardUnicodeTextForTest(window.Hwnd());
        if (! clipboardText || clipboardText.value() != L"alpha beta")
        {
            return false;
        }

        SendNativeCtrlKey(window.Hwnd(), 'X');
        clipboardText = ReadClipboardUnicodeTextForTest(window.Hwnd());
        if (! clipboardText || clipboardText.value() != L"alpha beta" || ! field->GetText().empty())
        {
            return false;
        }

        NativeTextInputState state;
        if (! window.Host().TryReadNativeTextInputState(field, state) || ! state.text.empty() || state.caretIndex != 0u ||
            state.selectionAnchorIndex.has_value())
        {
            return false;
        }

        Require(SetClipboardUnicodeTextForTest(window.Hwnd(), L"omega\r\npsi\tzeta"), "clipboard initialized before native ctrl+v");
        SendNativeCtrlKey(window.Hwnd(), 'V');

        if (field->GetText() != L"omegapsizeta")
        {
            return false;
        }
        if (! window.Host().TryReadNativeTextInputState(field, state))
        {
            return false;
        }
        return state.text == L"omegapsizeta" && state.caretIndex == field->GetText().size() && ! state.selectionAnchorIndex.has_value();
    });
    Require(edited, "native ctrl+a/c/x/v copies, cuts, strips single-line paste control characters, and syncs session state");
}

void TestNativeTextInputBackendUndoRedoAndRedoClear()
{
    using namespace DxUi;

    const bool edited = RetryClipboardSensitiveAction([]()
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(L"alpha");
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        SendNativeCtrlKey(window.Hwnd(), 'A');
        Require(SetClipboardUnicodeTextForTest(window.Hwnd(), L"beta"), "clipboard initialized before native replacement paste");
        SendNativeCtrlKey(window.Hwnd(), 'V');
        if (field->GetText() != L"beta")
        {
            return false;
        }

        SendNativeCtrlKey(window.Hwnd(), 'Z');
        NativeTextInputState state;
        if (field->GetText() != L"alpha" || ! window.Host().TryReadNativeTextInputState(field, state) || state.text != L"alpha")
        {
            return false;
        }
        const std::optional<std::pair<size_t, size_t>> restoredSelection = field->GetSelectionRange();
        if (! restoredSelection || restoredSelection.value().first != 0u || restoredSelection.value().second != field->GetText().size())
        {
            return false;
        }

        SendNativeCtrlKey(window.Hwnd(), 'Y');
        if (field->GetText() != L"beta" || ! window.Host().TryReadNativeTextInputState(field, state) || state.text != L"beta")
        {
            return false;
        }

        SendNativeCtrlKey(window.Hwnd(), 'Z');
        static_cast<void>(SendMessageW(window.Hwnd(), WM_CHAR, L'Z', 0));
        if (field->GetText() != L"Z")
        {
            return false;
        }

        SendNativeCtrlKey(window.Hwnd(), 'Y');
        if (field->GetText() != L"Z" || ! window.Host().TryReadNativeTextInputState(field, state))
        {
            return false;
        }
        return state.text == L"Z" && state.caretIndex == 1u && ! state.selectionAnchorIndex.has_value();
    });
    Require(edited, "native ctrl+z/y restores edit transactions and fresh edits clear redo history");
}

void TestNativeTextInputBackendEditTransactionsNotifyOnceAndIgnoreNoOps()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha");
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));

    uint32_t changeCount = 0u;
    std::wstring lastChangedText;
    field->SetOnTextChanged([&](std::wstring_view text)
    {
        ++changeCount;
        lastChangedText.assign(text);
    });

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_DELETE, 0));
    Require(changeCount == 0u && field->GetText() == L"alpha", "native no-op delete at end does not notify or mutate");

    SendNativeCtrlKey(window.Hwnd(), 'Z');
    Require(changeCount == 0u && field->GetText() == L"alpha", "native no-op delete does not create an undo transaction");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_CHAR, L'Z', 0));
    NativeTextInputState state;
    Require(changeCount == 1u && lastChangedText == L"alphaZ", "native character edit notifies exactly once");
    Require(window.Host().TryReadNativeTextInputState(field, state), "native edit transaction test reads state after char");
    Require(state.text == L"alphaZ" && state.caretIndex == 6u && ! state.selectionAnchorIndex.has_value(),
            "native character edit preserves collapsed caret after mutation");

    SendNativeCtrlKey(window.Hwnd(), 'Z');
    Require(changeCount == 2u && lastChangedText == L"alpha", "native undo notifies exactly once");
    Require(window.Host().TryReadNativeTextInputState(field, state), "native edit transaction test reads state after undo");
    Require(state.text == L"alpha" && state.caretIndex == 5u && ! state.selectionAnchorIndex.has_value(), "native undo restores text and collapsed caret");

    SendNativeCtrlKey(window.Hwnd(), 'Y');
    Require(changeCount == 3u && lastChangedText == L"alphaZ", "native redo notifies exactly once");
    Require(window.Host().TryReadNativeTextInputState(field, state), "native edit transaction test reads state after redo");
    Require(state.text == L"alphaZ" && state.caretIndex == 6u && ! state.selectionAnchorIndex.has_value(), "native redo restores text and collapsed caret");
}

void TestNativeTextInputBackendEmojiClipboardReplacementUndoRedo()
{
    using namespace DxUi;

    const std::wstring emojiText    = MakeGrinningFaceTextElement() + MakeWomanTechnologistTextElement() + MakeRainbowFlagTextElement() +
                                      MakeThumbsUpMediumSkinToneTextElement() + MakeUsFlagTextElement();
    const std::wstring originalText = L"left " + emojiText + L" right";
    const std::wstring cutText      = L"left  right";
    const std::wstring replacement  = MakeRainbowFlagTextElement() + MakeGrinningFaceTextElement();
    const std::wstring replacedText = L"left " + replacement + L" right";

    const bool edited = RetryClipboardSensitiveAction([&]()
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(originalText);
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 28.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        const size_t emojiStart = std::wstring_view(L"left ").size();
        const size_t emojiEnd   = emojiStart + emojiText.size();
        field->SetSelectionRange(emojiStart, emojiEnd);
        window.Host().SyncTextInput(field);

        Require(SetClipboardUnicodeTextForTest(window.Hwnd(), L"sentinel"), "clipboard initialized before native emoji copy");
        SendNativeCtrlKey(window.Hwnd(), 'C');
        std::optional<std::wstring> clipboardText = ReadClipboardUnicodeTextForTest(window.Hwnd());
        if (! clipboardText.has_value() || clipboardText.value() != emojiText)
        {
            return false;
        }

        SendNativeCtrlKey(window.Hwnd(), 'X');
        clipboardText = ReadClipboardUnicodeTextForTest(window.Hwnd());
        if (! clipboardText.has_value() || clipboardText.value() != emojiText || field->GetText() != cutText)
        {
            return false;
        }

        SendNativeCtrlKey(window.Hwnd(), 'Z');
        const std::optional<std::pair<size_t, size_t>> restoredSelection = field->GetSelectionRange();
        if (field->GetText() != originalText || ! restoredSelection.has_value() || restoredSelection.value().first != emojiStart ||
            restoredSelection.value().second != emojiEnd)
        {
            return false;
        }

        Require(SetClipboardUnicodeTextForTest(window.Hwnd(), replacement), "clipboard initialized before native emoji replacement paste");
        SendNativeCtrlKey(window.Hwnd(), 'V');
        if (field->GetText() != replacedText)
        {
            return false;
        }

        SendNativeCtrlKey(window.Hwnd(), 'Z');
        if (field->GetText() != originalText)
        {
            return false;
        }

        SendNativeCtrlKey(window.Hwnd(), 'Y');
        NativeTextInputState state;
        if (field->GetText() != replacedText || ! window.Host().TryReadNativeTextInputState(field, state))
        {
            return false;
        }
        if (state.text != replacedText || state.caretIndex != (emojiStart + replacement.size()) || state.selectionAnchorIndex.has_value())
        {
            return false;
        }
        return true;
    });
    Require(edited, "native emoji edit transactions copy/cut/paste, replace selections, round-trip clipboard text, and undo/redo");
}

void TestNativeTextInputBackendMaskedHiddenSuppressesCopyAndCut()
{
    using namespace DxUi;

    const bool suppressed = RetryClipboardSensitiveAction([]()
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(L"secret");
        field->SetMasked(true);
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);
        SendNativeCtrlKey(window.Hwnd(), 'A');

        NativeTextInputState state;
        if (! window.Host().TryReadNativeTextInputState(field, state) || ! state.masked)
        {
            return false;
        }

        Require(SetClipboardUnicodeTextForTest(window.Hwnd(), L"sentinel"), "clipboard initialized before native masked copy");
        SendNativeCtrlKey(window.Hwnd(), 'C');
        std::optional<std::wstring> clipboardText = ReadClipboardUnicodeTextForTest(window.Hwnd());
        if (! clipboardText || clipboardText.value() != L"sentinel")
        {
            return false;
        }

        SendNativeCtrlKey(window.Hwnd(), 'X');
        clipboardText = ReadClipboardUnicodeTextForTest(window.Hwnd());
        if (! clipboardText || clipboardText.value() != L"sentinel" || field->GetText() != L"secret")
        {
            return false;
        }

        const std::optional<std::pair<size_t, size_t>> selection = field->GetSelectionRange();
        return selection.has_value() && selection.value().first == 0u && selection.value().second == field->GetText().size();
    });
    Require(suppressed, "native hidden masked text suppresses copy and cut without disclosing or mutating the secret");
}

void TestNativeTextInputBackendMaskedExactPolicyCountsTextElements()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    std::wstring secret = L"A";
    secret.append(MakeWomanTechnologistTextElement());
    secret.append(MakeThumbsUpMediumSkinToneTextElement());
    secret.append(MakeUsFlagTextElement());

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(secret);
    field->SetMasked(true);
    field->SetPasswordMaskLengthPolicy(PasswordMaskLengthPolicy::Exact);
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 28.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    NativeTextInputState state;
    Require(window.Host().TryReadNativeTextInputState(field, state), "native masked exact policy exposes readable state");
    Require(state.masked, "native masked exact policy keeps the field masked");
    Require(state.maskLengthPolicy == PasswordMaskLengthPolicy::Exact, "native masked exact policy records exact masking");
    Require(state.secretVisibleDotCount == 4u, "native masked exact policy displays one dot per user-perceived text element");
}

void TestNativeTextInputBackendMaskedConcealedPolicyUsesStableBuckets()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"abc");
    field->SetMasked(true);
    field->SetPasswordMaskLengthPolicy(PasswordMaskLengthPolicy::Concealed);
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 28.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    NativeTextInputState state;
    Require(window.Host().TryReadNativeTextInputState(field, state), "native masked concealed policy exposes readable state");
    Require(state.maskLengthPolicy == PasswordMaskLengthPolicy::Concealed, "native masked concealed policy records concealed masking");
    const size_t firstBucketDots = state.secretVisibleDotCount;
    Require(firstBucketDots >= 4u && firstBucketDots <= 7u, "native masked concealed policy buckets a three-character secret into the first display range");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_CHAR, L'd', 0));
    Require(window.Host().TryReadNativeTextInputState(field, state), "native masked concealed policy syncs after same-bucket edit");
    Require(field->GetText() == L"abcd", "native masked concealed policy accepts character input into retained secret text");
    Require(state.secretVisibleDotCount == firstBucketDots, "native masked concealed policy stays stable inside the same length bucket");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_CHAR, L'e', 0));
    Require(window.Host().TryReadNativeTextInputState(field, state), "native masked concealed policy syncs after bucket-crossing edit");
    Require(field->GetText() == L"abcde", "native masked concealed policy keeps accepted character input masked in retained state");
    Require(state.secretVisibleDotCount >= 8u && state.secretVisibleDotCount <= 11u,
            "native masked concealed policy updates visible dots into the next display range only at a bucket boundary");
}

void TestNativeTextInputBackendMaskedConcealedPolicyRegeneratesEpochs()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"ab");
    field->SetMasked(true);
    field->SetPasswordMaskLengthPolicy(PasswordMaskLengthPolicy::Concealed);
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 28.0f));

    auto* focusTarget = root->AddChild<Button>(L"next");
    focusTarget->SetBounds(D2D1::RectF(0.0f, 40.0f, 80.0f, 68.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    NativeTextInputState state;
    Require(window.Host().TryReadNativeTextInputState(field, state), "native concealed epoch test reads initial state");
    const size_t firstEpochDots = state.secretVisibleDotCount;
    Require(firstEpochDots >= 4u && firstEpochDots <= 7u, "native concealed epoch dots stay inside the first privacy bucket display range");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_CHAR, L'c', 0));
    Require(window.Host().TryReadNativeTextInputState(field, state), "native concealed epoch test reads same-bucket edit state");
    Require(state.secretVisibleDotCount == firstEpochDots, "native concealed dot count stays stable during same-bucket typing");

    field->SetText(L"xy");
    window.Host().SyncTextInput(field);
    Require(window.Host().TryReadNativeTextInputState(field, state), "native concealed epoch test reads full-reset state");
    const size_t resetEpochDots = state.secretVisibleDotCount;
    Require(resetEpochDots >= 4u && resetEpochDots <= 7u, "native concealed reset dots stay inside the first privacy bucket display range");
    Require(resetEpochDots != firstEpochDots, "native concealed dot count regenerates after an explicit full reset");

    window.Host().SetFocusControl(focusTarget);
    window.Host().SetFocusControl(field);
    Require(window.Host().TryReadNativeTextInputState(field, state), "native concealed epoch test reads refocused state");
    const size_t refocusEpochDots = state.secretVisibleDotCount;
    Require(refocusEpochDots >= 4u && refocusEpochDots <= 7u, "native concealed refocus dots stay inside the first privacy bucket display range");
    Require(refocusEpochDots != resetEpochDots, "native concealed dot count regenerates on a new focus epoch");
}

void TestNativeTextInputBackendConcealedEditingAffordancesAndPointerPolicy()
{
    using namespace DxUi;

    const bool edited = RetryClipboardSensitiveAction([]()
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(L"secret");
        field->SetMasked(true);
        field->SetPasswordMaskLengthPolicy(PasswordMaskLengthPolicy::Concealed);
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 28.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        NativeTextInputState state;
        if (! window.Host().TryReadNativeTextInputState(field, state) || state.secretVisibleDotCount < 8u || state.secretVisibleDotCount > 11u)
        {
            return false;
        }

        SendNativeClick(window.Hwnd(), POINT{12, 14});
        if (! window.Host().TryReadNativeTextInputState(field, state) || state.caretIndex != field->GetText().size() || state.selectionAnchorIndex.has_value())
        {
            return false;
        }

        SendNativeKey(window.Hwnd(), VK_BACK);
        if (field->GetText() != L"secre")
        {
            return false;
        }

        static_cast<void>(SendMessageW(window.Hwnd(), WM_CHAR, L'X', 0));
        if (field->GetText() != L"secreX")
        {
            return false;
        }

        SendNativeCtrlKey(window.Hwnd(), 'A');
        static_cast<void>(SendMessageW(window.Hwnd(), WM_CHAR, L'Z', 0));
        if (field->GetText() != L"Z")
        {
            return false;
        }

        SendNativeCtrlKey(window.Hwnd(), 'Z');
        if (field->GetText() != L"secreX")
        {
            return false;
        }

        SendNativeCtrlKey(window.Hwnd(), 'Y');
        if (field->GetText() != L"Z")
        {
            return false;
        }

        Require(SetClipboardUnicodeTextForTest(window.Hwnd(), L"paste"), "clipboard initialized before concealed paste");
        SendNativeCtrlKey(window.Hwnd(), 'A');
        SendNativeCtrlKey(window.Hwnd(), 'V');
        return field->GetText() == L"paste" && window.Host().TryReadNativeTextInputState(field, state) &&
               state.passwordRevealState == PasswordRevealState::Hidden && state.secretVisibleDotCount >= 8u && state.secretVisibleDotCount <= 11u;
    });
    Require(edited, "native concealed mode supports keyboard edits while pointer placement snaps to the logical end");
}

void TestNativeTextInputBackendRevealedMaskedFieldAllowsCopyAndCut()
{
    using namespace DxUi;

    const bool revealedCut = RetryClipboardSensitiveAction([]()
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(L"secret");
        field->SetMasked(true);
        field->SetPasswordRevealState(PasswordRevealState::Visible);
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);
        SendNativeCtrlKey(window.Hwnd(), 'A');

        NativeTextInputState state;
        if (! window.Host().TryReadNativeTextInputState(field, state) || ! state.masked || state.passwordRevealState != PasswordRevealState::Visible ||
            state.secretVisibleDotCount != 0u)
        {
            return false;
        }

        Require(SetClipboardUnicodeTextForTest(window.Hwnd(), L"sentinel"), "clipboard initialized before native revealed masked copy");
        SendNativeCtrlKey(window.Hwnd(), 'C');
        std::optional<std::wstring> clipboardText = ReadClipboardUnicodeTextForTest(window.Hwnd());
        if (! clipboardText || clipboardText.value() != L"secret")
        {
            return false;
        }

        SendNativeCtrlKey(window.Hwnd(), 'X');
        clipboardText = ReadClipboardUnicodeTextForTest(window.Hwnd());
        return clipboardText.has_value() && clipboardText.value() == L"secret" && field->GetText().empty() &&
               window.Host().TryReadNativeTextInputState(field, state) && state.text.empty() && state.passwordRevealState == PasswordRevealState::Visible;
    });
    Require(revealedCut, "native revealed masked text allows copy and cut while preserving revealed state until remask");
}

void TestNativeTextInputBackendRevealedMaskedFieldRemasksOnBlurReadOnlyAndDisable()
{
    using namespace DxUi;

    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(L"secret");
        field->SetMasked(true);
        field->SetPasswordRevealState(PasswordRevealState::Visible);
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);
        Require(field->GetSecretVisibleDotCount() == 0u, "visible masked field exposes plaintext without dots before blur");

        window.Host().SetFocusControl(nullptr);
        Require(field->GetPasswordRevealState() == PasswordRevealState::Hidden, "blur remasks a visible masked field");
        Require(field->GetSecretVisibleDotCount() == 6u, "blur restores exact masked dot count");
    }

    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(L"secret");
        field->SetMasked(true);
        field->SetPasswordRevealState(PasswordRevealState::Visible);
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        field->SetReadOnly(true);
        Require(field->GetPasswordRevealState() == PasswordRevealState::Hidden, "read-only transition remasks a visible masked field");
        Require(field->GetSecretVisibleDotCount() == 6u, "read-only transition restores exact masked dot count");
    }

    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(L"secret");
        field->SetMasked(true);
        field->SetPasswordRevealState(PasswordRevealState::Visible);
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        field->SetEnabled(false);
        Require(field->GetPasswordRevealState() == PasswordRevealState::Hidden, "disabled transition remasks a visible masked field");
        Require(field->GetSecretVisibleDotCount() == 6u, "disabled transition restores exact masked dot count");
    }
}

void TestNativeTextInputBackendImeCompositionClearsOnWindowDeactivate()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha");
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    field->SetSelectionRange(5u, 5u);
    window.Host().SyncTextInput(field);
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));

    NativeTextInputImePayload previewPayload;
    previewPayload.hasCompositionString = true;
    previewPayload.compositionString    = L"-preview";
    window.Host().DebugSetNativeTextInputImePayloadForTest(previewPayload);
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_COMPSTR));

    NativeTextInputState state{};
    Require(field->GetText() == L"alpha-preview", "native ime deactivation test applies preview text before window deactivation");
    Require(window.Host().TryReadNativeTextInputState(field, state) && state.compositionStartIndex.has_value(),
            "native ime deactivation test starts with an active composition");

    bool handled = false;
    static_cast<void>(window.Host().HandleMessage(window.Hwnd(), WM_ACTIVATE, MAKEWPARAM(WA_INACTIVE, 0), 0, handled));

    Require(handled, "native ime composition handles window deactivation");
    Require(window.Host().GetFocusControl() == field, "native ime window deactivation keeps retained logical focus");
    Require(! field->HasFocus(), "native ime window deactivation clears active focus visuals");
    Require(! window.Host().DebugHasActiveNativeTextInputSession(), "native ime window deactivation clears the native session");
    Require(! window.Host().TryReadNativeTextInputState(field, state), "native ime window deactivation clears readable session state");
    Require(field->GetText() == L"alpha", "native ime window deactivation restores the pre-composition text");
    Require(field->GetCaretIndex() == 5u, "native ime window deactivation restores the pre-composition caret");

    window.Host().SetFocusControl(field);
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));
    previewPayload.compositionString = L"-again";
    window.Host().DebugSetNativeTextInputImePayloadForTest(previewPayload);
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_COMPSTR));
    Require(field->GetText() == L"alpha-again", "native ime deactivation test applies preview text before app deactivation");
    Require(window.Host().TryReadNativeTextInputState(field, state) && state.compositionStartIndex.has_value(),
            "native ime deactivation test restarts composition before app deactivation");

    handled = false;
    static_cast<void>(window.Host().HandleMessage(window.Hwnd(), WM_ACTIVATEAPP, FALSE, 0, handled));

    Require(handled, "native ime composition handles app deactivation");
    Require(window.Host().GetFocusControl() == field, "native ime app deactivation keeps retained logical focus");
    Require(! field->HasFocus(), "native ime app deactivation clears active focus visuals");
    Require(! window.Host().DebugHasActiveNativeTextInputSession(), "native ime app deactivation clears the native session");
    Require(! window.Host().TryReadNativeTextInputState(field, state), "native ime app deactivation clears readable session state");
    Require(field->GetText() == L"alpha", "native ime app deactivation restores the pre-composition text");
    Require(field->GetCaretIndex() == 5u, "native ime app deactivation restores the pre-composition caret");
}

void TestNativeTextInputBackendRevealedMaskedFieldRemasksOnWindowDeactivate()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"secret");
    field->SetMasked(true);
    field->SetPasswordRevealState(PasswordRevealState::Visible);
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    bool handled = false;
    static_cast<void>(window.Host().HandleMessage(window.Hwnd(), WM_ACTIVATE, MAKEWPARAM(WA_INACTIVE, 0), 0, handled));

    Require(handled, "native masked field handles window deactivation");
    Require(field->GetPasswordRevealState() == PasswordRevealState::Hidden, "window deactivation remasks a visible masked field");

    NativeTextInputState state{};
    Require(! window.Host().TryReadNativeTextInputState(field, state), "window deactivation clears the native text input session");
    Require(field->GetSecretVisibleDotCount() == 6u, "window deactivation restores exact masked dot count");

    field->SetPasswordRevealState(PasswordRevealState::Visible);
    window.Host().SetFocusControl(field);
    Require(window.Host().TryReadNativeTextInputState(field, state), "native masked field reactivates before app deactivation");

    handled = false;
    static_cast<void>(window.Host().HandleMessage(window.Hwnd(), WM_ACTIVATEAPP, FALSE, 0, handled));

    Require(handled, "native masked field handles app deactivation");
    Require(field->GetPasswordRevealState() == PasswordRevealState::Hidden, "app deactivation remasks a visible masked field");
    Require(! window.Host().TryReadNativeTextInputState(field, state), "app deactivation clears the native text input session");
    Require(field->GetSecretVisibleDotCount() == 6u, "app deactivation restores exact masked dot count");
}

void TestNativeTextInputBackendMaskedRevealButtonRemasksOnCaptureLoss()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"secret");
    field->SetMasked(true);
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    const LPARAM revealButtonPoint = MAKELPARAM(170, 14);
    static_cast<void>(SendMessageW(window.Hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, revealButtonPoint));

    NativeTextInputState state{};
    Require(window.Host().TryReadNativeTextInputState(field, state), "native masked reveal capture-loss test reads state after press");
    Require(state.passwordRevealState == PasswordRevealState::Visible && state.secretVisibleDotCount == 0u,
            "masked reveal button press exposes plaintext before capture loss");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_CAPTURECHANGED, 0, 0));

    Require(field->GetPasswordRevealState() == PasswordRevealState::Hidden, "capture loss remasks a pressed reveal button");
    Require(window.Host().TryReadNativeTextInputState(field, state), "native masked reveal capture-loss test reads state after capture loss");
    Require(state.passwordRevealState == PasswordRevealState::Hidden && state.secretVisibleDotCount == 6u, "capture loss syncs hidden masked state");
}

void TestNativeTextInputBackendMaskedRevealButtonPeeksWithoutClearingSecret()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"secret");
    field->SetMasked(true);
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    NativeTextInputState state;
    Require(window.Host().TryReadNativeTextInputState(field, state), "native masked reveal button test starts with readable state");
    Require(state.passwordRevealState == PasswordRevealState::Hidden && state.secretVisibleDotCount == 6u, "native masked reveal button test starts hidden");

    const D2D1_POINT_2F revealButtonPoint = D2D1::Point2F(170.0f, 14.0f);
    Require(field->OnMouseDown(window.Host(), revealButtonPoint, false, 0), "masked reveal button press is handled");
    Require(field->GetText() == L"secret", "masked reveal button press does not clear the secret");
    Require(window.Host().TryReadNativeTextInputState(field, state), "native masked reveal button press syncs state");
    Require(state.passwordRevealState == PasswordRevealState::Visible && state.secretVisibleDotCount == 0u, "masked reveal button press peeks plaintext");

    Require(field->OnMouseUp(window.Host(), revealButtonPoint, false, 0), "masked reveal button release is handled");
    Require(field->GetText() == L"secret", "masked reveal button release preserves the secret");
    Require(window.Host().TryReadNativeTextInputState(field, state), "native masked reveal button release syncs state");
    Require(state.passwordRevealState == PasswordRevealState::Hidden && state.secretVisibleDotCount == 6u, "masked reveal button release remasks plaintext");
}

void TestNativeTextInputBackendMaskedRevealButtonSupportsKeyboardPeek()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"secret");
    field->SetMasked(true);
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));

    auto* next = root->AddChild<Button>(L"next");
    next->SetBounds(D2D1::RectF(0.0f, 40.0f, 80.0f, 68.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_TAB, 0));
    Require(window.Host().GetFocusControl() == field, "tab reaches the masked reveal affordance before leaving the field");

    NativeTextInputState state;
    Require(window.Host().TryReadNativeTextInputState(field, state), "native masked keyboard reveal test starts with readable state");
    Require(state.passwordRevealState == PasswordRevealState::Hidden && state.secretVisibleDotCount == 6u,
            "tab focus on reveal affordance does not disclose the secret");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_SPACE, 0));
    Require(window.Host().TryReadNativeTextInputState(field, state), "space press syncs native masked keyboard reveal state");
    Require(state.passwordRevealState == PasswordRevealState::Visible && state.secretVisibleDotCount == 0u,
            "space press peeks the keyboard-focused reveal affordance");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYUP, VK_SPACE, 0));
    Require(window.Host().TryReadNativeTextInputState(field, state), "space release syncs native masked keyboard reveal state");
    Require(state.passwordRevealState == PasswordRevealState::Hidden && state.secretVisibleDotCount == 6u,
            "space release remasks the keyboard-focused reveal affordance");

    static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_RETURN, 0));
    Require(window.Host().TryReadNativeTextInputState(field, state), "enter press syncs native masked keyboard reveal state");
    Require(state.passwordRevealState == PasswordRevealState::Visible && state.secretVisibleDotCount == 0u,
            "enter press peeks the keyboard-focused reveal affordance");

    window.Host().SetFocusControl(next);
    Require(field->GetPasswordRevealState() == PasswordRevealState::Hidden, "blur remasks a keyboard-held reveal affordance");
    window.Host().SetFocusControl(field);
    static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_TAB, 0));
    static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_TAB, 0));
    Require(window.Host().GetFocusControl() == next, "second tab leaves the reveal affordance for the next control");
}

void TestNativeTextInputBackendPasswordRevealModesControlAffordanceAndVisibility()
{
    using namespace DxUi;

    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(L"secret");
        field->SetMasked(true);
        field->SetPasswordRevealMode(PasswordRevealMode::Hidden);
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));

        auto* next = root->AddChild<Button>(L"next");
        next->SetBounds(D2D1::RectF(0.0f, 40.0f, 80.0f, 68.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        NativeTextInputState state;
        Require(window.Host().TryReadNativeTextInputState(field, state), "hidden reveal mode exposes initial native state");
        Require(state.passwordRevealState == PasswordRevealState::Hidden && state.secretVisibleDotCount == 6u, "hidden reveal mode starts masked");

        const D2D1_POINT_2F rightEdgePoint = D2D1::Point2F(170.0f, 14.0f);
        Require(field->OnMouseDown(window.Host(), rightEdgePoint, false, 0), "hidden reveal mode still handles a text-field click");
        Require(window.Host().TryReadNativeTextInputState(field, state), "hidden reveal mode syncs after right-edge click");
        Require(state.passwordRevealState == PasswordRevealState::Hidden && state.secretVisibleDotCount == 6u,
                "hidden reveal mode does not expose a pointer reveal affordance");

        static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_TAB, 0));
        Require(window.Host().GetFocusControl() == next, "hidden reveal mode skips reveal affordance keyboard focus");
    }

    const bool visibleModeCopied = RetryClipboardSensitiveAction([]()
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(L"secret");
        field->SetMasked(true);
        field->SetPasswordRevealMode(PasswordRevealMode::Visible);
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));

        auto* next = root->AddChild<Button>(L"next");
        next->SetBounds(D2D1::RectF(0.0f, 40.0f, 80.0f, 68.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        NativeTextInputState state;
        if (field->GetPasswordRevealMode() != PasswordRevealMode::Visible || field->GetPasswordRevealState() != PasswordRevealState::Visible ||
            field->GetSecretVisibleDotCount() != 0u || ! window.Host().TryReadNativeTextInputState(field, state) ||
            state.passwordRevealState != PasswordRevealState::Visible || state.secretVisibleDotCount != 0u)
        {
            return false;
        }

        SendNativeCtrlKey(window.Hwnd(), 'A');
        Require(SetClipboardUnicodeTextForTest(window.Hwnd(), L"sentinel"), "clipboard initialized before visible reveal mode copy");
        SendNativeCtrlKey(window.Hwnd(), 'C');
        const std::optional<std::wstring> clipboardText = ReadClipboardUnicodeTextForTest(window.Hwnd());
        if (! clipboardText.has_value() || clipboardText.value() != L"secret")
        {
            return false;
        }

        window.Host().SetFocusControl(next);
        if (field->GetPasswordRevealState() != PasswordRevealState::Visible || field->GetSecretVisibleDotCount() != 0u)
        {
            return false;
        }

        field->SetReadOnly(true);
        field->SetEnabled(false);
        return field->GetPasswordRevealState() == PasswordRevealState::Visible && field->GetSecretVisibleDotCount() == 0u;
    });
    Require(visibleModeCopied, "visible reveal mode keeps plaintext visible and copy-enabled across blur/read-only/disabled transitions");
}

void TestNativeTextInputBackendReadOnlyAllowsCopyAndSuppressesMutation()
{
    using namespace DxUi;

    const bool suppressed = RetryClipboardSensitiveAction([]()
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(L"alpha");
        field->SetReadOnly(true);
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);
        SendNativeCtrlKey(window.Hwnd(), 'A');

        NativeTextInputState state;
        if (! window.Host().TryReadNativeTextInputState(field, state) || ! state.readOnly)
        {
            return false;
        }

        Require(SetClipboardUnicodeTextForTest(window.Hwnd(), L"sentinel"), "clipboard initialized before native read-only copy");
        SendNativeCtrlKey(window.Hwnd(), 'C');
        std::optional<std::wstring> clipboardText = ReadClipboardUnicodeTextForTest(window.Hwnd());
        if (! clipboardText || clipboardText.value() != L"alpha")
        {
            return false;
        }

        Require(SetClipboardUnicodeTextForTest(window.Hwnd(), L"replacement"), "clipboard initialized before native read-only mutation attempts");
        SendNativeCtrlKey(window.Hwnd(), 'V');
        SendNativeCtrlKey(window.Hwnd(), 'X');
        SendNativeShiftKey(window.Hwnd(), VK_DELETE);
        SendNativeKey(window.Hwnd(), VK_BACK);
        SendNativeKey(window.Hwnd(), VK_DELETE);
        static_cast<void>(SendMessageW(window.Hwnd(), WM_CHAR, L'Z', 0));

        clipboardText = ReadClipboardUnicodeTextForTest(window.Hwnd());
        if (! clipboardText || clipboardText.value() != L"replacement" || field->GetText() != L"alpha")
        {
            return false;
        }

        if (! window.Host().TryReadNativeTextInputState(field, state))
        {
            return false;
        }
        const std::optional<std::pair<size_t, size_t>> selection = field->GetSelectionRange();
        return state.text == L"alpha" && state.readOnly && selection.has_value() && selection.value().first == 0u &&
               selection.value().second == field->GetText().size();
    });
    Require(suppressed, "native read-only text allows copy and suppresses paste, cut, delete, and character mutation");
}

void TestNativeTextInputBackendMultilineCtrlCopyPastePreservesLogicalNewlines()
{
    using namespace DxUi;

    const bool edited = RetryClipboardSensitiveAction([]()
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(L"alpha\nbeta");
        field->SetMultiline(true);
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 120.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        SendNativeCtrlKey(window.Hwnd(), 'A');
        SendNativeCtrlKey(window.Hwnd(), 'C');
        std::optional<std::wstring> clipboardText = ReadClipboardUnicodeTextForTest(window.Hwnd());
        if (! clipboardText || clipboardText.value() != L"alpha\nbeta")
        {
            return false;
        }

        field->SetSelectionRange(5u, 5u);
        window.Host().SyncTextInput(field);
        Require(SetClipboardUnicodeTextForTest(window.Hwnd(), L"ONE\r\nTWO"), "clipboard initialized before native multiline ctrl+v");
        SendNativeCtrlKey(window.Hwnd(), 'V');

        NativeTextInputState state;
        if (! window.Host().TryReadNativeTextInputState(field, state))
        {
            return false;
        }
        return field->GetText() == L"alphaONE\nTWO\nbeta" && state.text == field->GetText() && state.caretIndex == 12u &&
               ! state.selectionAnchorIndex.has_value();
    });
    Require(edited, "native multiline ctrl+c/ctrl+v preserves logical LF text and normalizes pasted CRLF to LF");
}

void TestNativeTextInputBackendMultilineCharAndReturnReplacementSyncState()
{
    using namespace DxUi;

    const auto runCase = [](bool wrapped)
    {
        const std::wstring initialText = wrapped ? std::wstring(kWrappedMultilineClipboardTextForTest) : std::wstring(kLogicalNewlineClipboardTextForTest);
        const size_t selectionStart    = wrapped ? kWrappedMultilineClipboardSelectionStartForTest : kLogicalNewlineClipboardSelectionStartForTest;
        const size_t selectionEnd      = wrapped ? kWrappedMultilineClipboardSelectionEndForTest : kLogicalNewlineClipboardSelectionEndForTest;

        const std::wstring charExpected   = initialText.substr(0u, selectionStart) + L"Z" + initialText.substr(selectionEnd);
        const std::wstring returnExpected = initialText.substr(0u, selectionStart) + L"\n" + initialText.substr(selectionEnd);

        {
            AttachedHostWindow window;
            static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
            window.Host().SetTextInputBackend(TextInputBackend::Native);

            auto root   = std::make_unique<Panel>();
            auto* field = root->AddChild<TextField>(initialText);
            field->SetMultiline(true);
            field->SetBounds(wrapped ? D2D1::RectF(0.0f, 0.0f, 120.0f, 96.0f) : D2D1::RectF(0.0f, 0.0f, 240.0f, 120.0f));

            window.Host().SetRoot(std::move(root));
            window.Host().SetFocusControl(field);
            field->SetSelectionRange(selectionStart, selectionEnd);
            window.Host().SyncTextInput(field);

            static_cast<void>(SendMessageW(window.Hwnd(), WM_CHAR, static_cast<WPARAM>(L'Z'), 0));

            NativeTextInputState state{};
            Require(field->GetText() == charExpected,
                    wrapped ? "native wrapped multiline wm_char replaces the selected visible range"
                            : "native multiline wm_char replaces the selected logical newline-spanning range");
            Require(window.Host().TryReadNativeTextInputState(field, state),
                    wrapped ? "native wrapped multiline wm_char replacement syncs state" : "native multiline wm_char replacement syncs state");
            Require(state.text == field->GetText(),
                    wrapped ? "native wrapped multiline wm_char replacement keeps session text in sync"
                            : "native multiline wm_char replacement keeps session text in sync");
            Require(state.caretIndex == selectionStart + 1u && ! state.selectionAnchorIndex.has_value(),
                    wrapped ? "native wrapped multiline wm_char replacement leaves a collapsed caret after the inserted text"
                            : "native multiline wm_char replacement leaves a collapsed caret after the inserted text");
        }

        {
            AttachedHostWindow window;
            static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
            window.Host().SetTextInputBackend(TextInputBackend::Native);

            auto root    = std::make_unique<Panel>();
            auto* field  = root->AddChild<TextField>(initialText);
            auto* button = root->AddChild<Button>(L"Apply");
            field->SetMultiline(true);
            field->SetBounds(wrapped ? D2D1::RectF(0.0f, 0.0f, 120.0f, 96.0f) : D2D1::RectF(0.0f, 0.0f, 240.0f, 120.0f));
            button->SetBounds(wrapped ? D2D1::RectF(0.0f, 112.0f, 120.0f, 140.0f) : D2D1::RectF(0.0f, 132.0f, 120.0f, 160.0f));

            size_t invokeCount = 0u;
            button->SetOnClick([&invokeCount] { ++invokeCount; });

            window.Host().SetRoot(std::move(root));
            window.Host().SetDefaultButton(button);
            window.Host().SetFocusControl(field);

            field->SetSelectionRange(initialText.size(), initialText.size());
            window.Host().SyncTextInput(field);
            static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_RETURN, 0));
            Require(invokeCount == 0u,
                    wrapped ? "native wrapped multiline return does not invoke the default button"
                            : "native multiline return does not invoke the default button");
            static_cast<void>(SendMessageW(window.Hwnd(), WM_CHAR, static_cast<WPARAM>(L'\r'), 0));
            Require(field->GetText() == initialText + L"\n",
                    wrapped ? "native wrapped multiline return inserts a logical newline at a collapsed caret"
                            : "native multiline return inserts a logical newline at a collapsed caret");

            field->SetText(initialText);
            field->SetSelectionRange(selectionStart, selectionEnd);
            window.Host().SyncTextInput(field);
            static_cast<void>(SendMessageW(window.Hwnd(), WM_KEYDOWN, VK_RETURN, 0));
            Require(invokeCount == 0u,
                    wrapped ? "native wrapped multiline return replacement does not invoke the default button"
                            : "native multiline return replacement does not invoke the default button");
            static_cast<void>(SendMessageW(window.Hwnd(), WM_CHAR, static_cast<WPARAM>(L'\r'), 0));

            NativeTextInputState state{};
            Require(field->GetText() == returnExpected,
                    wrapped ? "native wrapped multiline return replaces the selected visible range with LF"
                            : "native multiline return replaces the selected logical newline-spanning range with LF");
            Require(window.Host().TryReadNativeTextInputState(field, state),
                    wrapped ? "native wrapped multiline return replacement syncs state" : "native multiline return replacement syncs state");
            Require(state.text == field->GetText() && state.caretIndex == selectionStart + 1u && ! state.selectionAnchorIndex.has_value(),
                    wrapped ? "native wrapped multiline return replacement leaves a collapsed caret after LF"
                            : "native multiline return replacement leaves a collapsed caret after LF");
        }
    };

    runCase(false);
    runCase(true);
}

void TestNativeTextInputBackendEditMessagesCopyPasteCutClearSelection()
{
    using namespace DxUi;

    const bool edited = RetryClipboardSensitiveAction([]()
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(L"alpha\nbeta\ncharlie");
        field->SetMultiline(true);
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 140.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        field->SetSelectionRange(0u, 10u);
        window.Host().SyncTextInput(field);
        Require(SetClipboardUnicodeTextForTest(window.Hwnd(), L"sentinel"), "clipboard initialized before native wm_copy");
        static_cast<void>(SendMessageW(window.Hwnd(), WM_COPY, 0, 0));
        std::optional<std::wstring> clipboardText = ReadClipboardUnicodeTextForTest(window.Hwnd());
        if (! clipboardText || clipboardText.value() != L"alpha\nbeta")
        {
            return false;
        }

        field->SetSelectionRange(5u, 10u);
        window.Host().SyncTextInput(field);
        static_cast<void>(SendMessageW(window.Hwnd(), WM_CLEAR, 0, 0));
        NativeTextInputState state;
        if (field->GetText() != L"alpha\ncharlie" || ! window.Host().TryReadNativeTextInputState(field, state) || state.text != field->GetText() ||
            state.caretIndex != 5u || state.selectionAnchorIndex.has_value())
        {
            return false;
        }

        Require(SetClipboardUnicodeTextForTest(window.Hwnd(), L"ONE\r\nTWO"), "clipboard initialized before native wm_paste");
        static_cast<void>(SendMessageW(window.Hwnd(), WM_PASTE, 0, 0));
        if (field->GetText() != L"alphaONE\nTWO\ncharlie")
        {
            return false;
        }

        field->SetSelectionRange(0u, 5u);
        window.Host().SyncTextInput(field);
        Require(SetClipboardUnicodeTextForTest(window.Hwnd(), L"sentinel"), "clipboard initialized before native wm_cut");
        static_cast<void>(SendMessageW(window.Hwnd(), WM_CUT, 0, 0));
        clipboardText = ReadClipboardUnicodeTextForTest(window.Hwnd());
        if (! clipboardText || clipboardText.value() != L"alpha" || field->GetText() != L"ONE\nTWO\ncharlie")
        {
            return false;
        }

        static_cast<void>(SendMessageW(window.Hwnd(), WM_UNDO, 0, 0));
        return field->GetText() == L"alphaONE\nTWO\ncharlie" && window.Host().TryReadNativeTextInputState(field, state) && state.text == field->GetText();
    });
    Require(edited, "native edit messages copy, paste, cut, clear selection, and undo through the host-owned text session");
}

void TestNativeTextInputBackendEditMessagesRejectIneligibleReplaceBeforeReadingPointer()
{
    using namespace DxUi;

    const auto verifyRejectedReplacement = [](bool masked)
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);
        auto root              = std::make_unique<Panel>();
        auto* field            = root->AddChild<TextField>(L"alpha");
        unsigned notifications = 0u;
        field->SetOnTextChanged([&](std::wstring_view) { ++notifications; });
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 44.0f));
        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);
        if (masked)
            field->SetMasked(true);
        else
            field->SetReadOnly(true);
        field->SetSelectionRange(1u, 4u);
        window.Host().SyncTextInput(field);

        bool handled         = false;
        const LRESULT result = window.Host().HandleMessage(window.Hwnd(), EM_REPLACESEL, TRUE, static_cast<LPARAM>(1), handled);
        Require(handled && result == FALSE, "EM_REPLACESEL rejects an ineligible editor before inspecting its replacement pointer");
        Require(field->GetText() == L"alpha" && notifications == 0u, "rejected EM_REPLACESEL leaves masked/read-only text and notification history unchanged");
        return true;
    };

    Require(verifyRejectedReplacement(false), "native EM_REPLACESEL cannot mutate a read-only field");
    Require(verifyRejectedReplacement(true), "native EM_REPLACESEL cannot mutate a masked field");
}

void TestNativeTextInputBackendEditMessagesRoundTripWin32Protocol()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha\nbeta \xD83D\xDE00");
    field->SetMultiline(true);
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 280.0f, 140.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    field->SetTextAndNotify(L"one\ntwo \xD83D\xDE00");
    Require(field->GetText() == L"one\ntwo \xD83D\xDE00", "public text setter replaces the logical multiline text");

    DWORD selectionStart = 0;
    DWORD selectionEnd   = 0;
    static_cast<void>(SendMessageW(window.Hwnd(), EM_GETSEL, reinterpret_cast<WPARAM>(&selectionStart), reinterpret_cast<LPARAM>(&selectionEnd)));
    Require(selectionStart == 11u && selectionEnd == 11u, "public text setter leaves Win32 selection collapsed at the logical end");

    Require(SendMessageW(window.Hwnd(), EM_SETSEL, 0, 3) != 0, "native em_setsel returns nonzero on success");
    Require(SendMessageW(window.Hwnd(), EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L"ONE\r\nTWO")) == TRUE, "native em_replacesel reports success");
    Require(field->GetText() == L"ONE\nTWO\ntwo \xD83D\xDE00", "native em_replacesel normalizes CRLF replacement text");

    Require(SendMessageW(window.Hwnd(), EM_SETSEL, static_cast<WPARAM>(static_cast<UINT>(-1)), static_cast<LPARAM>(-1)) != 0,
            "native em_setsel accepts the 32-bit Win32 select-to-end sentinel");
    selectionStart = 0;
    selectionEnd   = 0;
    static_cast<void>(SendMessageW(window.Hwnd(), EM_GETSEL, reinterpret_cast<WPARAM>(&selectionStart), reinterpret_cast<LPARAM>(&selectionEnd)));
    Require(selectionStart == selectionEnd && selectionEnd == 16u, "native em_setsel(-1, -1) collapses the Win32 selection at the end");
}

void TestNativeTextInputPublicSetTextClearsComposition()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha");
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 44.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));
    NativeTextInputState state{};
    Require(window.Host().TryReadNativeTextInputState(field, state) && state.compositionStartIndex.has_value(),
            "native public-set-text test starts with an active composition");

    field->SetTextAndNotify(L"omega\npsi");
    Require(window.Host().TryReadNativeTextInputState(field, state), "public SetText during composition leaves readable state");
    Require(field->GetText() == L"omega\npsi", "public SetText during composition writes replacement text");
    Require(state.text == field->GetText(), "public SetText immediately synchronizes replacement text into native state");
    Require(! state.compositionStartIndex.has_value() && ! state.compositionEndIndex.has_value(),
            "public SetText during composition clears the active composition range immediately");
    const size_t replacementCaret = field->GetCaretIndex();
    NativeTextInputImePayload late{};
    late.hasCompositionString = true;
    late.compositionString    = L"late preview";
    window.Host().DebugSetNativeTextInputImePayloadForTest(late);
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_COMPSTR));
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_ENDCOMPOSITION, 0, 0));
    Require(field->GetText() == L"omega\npsi" && field->GetCaretIndex() == replacementCaret,
            "late preview and end messages preserve the application's replacement and insertion point");
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_STARTCOMPOSITION, 0, 0));
    late.compositionString = L"new";
    window.Host().DebugSetNativeTextInputImePayloadForTest(late);
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_COMPOSITION, 0, GCS_COMPSTR));
    Require(field->GetText() == L"omeganew\npsi", "a fresh START admits another preview at the retained replacement caret");
    static_cast<void>(SendMessageW(window.Hwnd(), WM_IME_ENDCOMPOSITION, 0, 0));
    Require(field->GetText() == L"omega\npsi", "the fresh composition cancels to the application replacement");
}

void TestNativeTextInputBackendEditMessagesFallBackWithoutTextInput()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    Require(SetWindowTextW(window.Hwnd(), L"fallback-title") != FALSE, "native edit-message fallback test sets a host window title");

    bool handled         = true;
    const LRESULT result = window.Host().HandleMessage(window.Hwnd(), EM_GETSEL, 0, 0, handled);
    Require(handled, "native edit-message shim dispatches default handling without a focused native text input");
    Require(result == DefWindowProcW(window.Hwnd(), EM_GETSEL, 0, 0),
            "native edit-message shim returns the default window-proc value when it declines an edit message");

    handled = true;
    Require(window.Host().HandleMessage(window.Hwnd(), WM_GETTEXTLENGTH, 0, 0, handled) == 0 && ! handled,
            "caption messages remain available to the application's window procedure without an editor");
    Require(SendMessageW(window.Hwnd(), WM_GETTEXTLENGTH, 0, 0) == 14, "default caption handling reads the HWND title through the application route");
}

void TestNativeTextInputBackendClearWithoutSelectionLeavesTextAndClipboardUnchanged()
{
    using namespace DxUi;

    const bool unchanged = RetryClipboardSensitiveAction([]()
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(L"alpha\nbeta");
        field->SetMultiline(true);
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 140.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);
        field->SetSelectionRange(5u, 5u);
        window.Host().SyncTextInput(field);
        Require(SetClipboardUnicodeTextForTest(window.Hwnd(), L"sentinel"), "clipboard initialized before native wm_clear no-selection");

        static_cast<void>(SendMessageW(window.Hwnd(), WM_CLEAR, 0, 0));

        NativeTextInputState state;
        const std::optional<std::wstring> clipboardText = ReadClipboardUnicodeTextForTest(window.Hwnd());
        return field->GetText() == L"alpha\nbeta" && clipboardText.has_value() && clipboardText.value() == L"sentinel" &&
               window.Host().TryReadNativeTextInputState(field, state) && state.text == field->GetText() && state.caretIndex == 5u &&
               ! state.selectionAnchorIndex.has_value();
    });
    Require(unchanged, "native wm_clear without selection leaves text and clipboard unchanged");
}

void TestNativeRichTextStoreCountedNul()
{
    using namespace DxUi;
    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    Require(IsWindowVisible(window.Hwnd()) != FALSE, "counted-NUL fixture has a visible owned host before native text activation");
    window.Host().SetTextInputBackend(TextInputBackend::Native);
    auto root    = std::make_unique<Panel>();
    auto* editor = root->AddChild<RichTextEditor>(std::wstring(L"A\0B", 3u));
    editor->SetBounds(D2D1::RectF(12.0f, 16.0f, 260.0f, 80.0f));
    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(editor);
    window.Host().SyncTextInput(editor);
    NativeTextStoreTestSink sink;
    wil::com_ptr_nothrow<ITextStoreACP> store;
    store.attach(window.Host().DebugCreateNativeTextInputTextStoreForTest());
    Require(store != nullptr, "counted-NUL RichText store exists");
    RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_TEXT_CHANGE | TS_AS_SEL_CHANGE), "attach counted-NUL sink");
    std::wstring observed;
    sink.onLockGranted = [&](DWORD) noexcept
    {
        wchar_t buffer[8]{};
        ULONG count{}, runs{};
        LONG next{};
        HRESULT result = store->GetText(0, -1, buffer, 8u, &count, nullptr, 0u, &runs, &next);
        if (FAILED(result))
            return result;
        observed.assign(buffer, count);
        const wchar_t replacement[] = {L'x', L'\0', L'y'};
        TS_TEXTCHANGE change{};
        return store->SetText(0u, 0, -1, replacement, 3u, &change);
    };
    HRESULT session = E_FAIL;
    RequireSucceeded(store->RequestLock(TS_LF_READWRITE | TS_LF_SYNC, &session), "counted-NUL TSF lock request");
    RequireSucceeded(session, "counted-NUL TSF read and write succeed");
    Require(observed == std::wstring(L"A\0B", 3u) && editor->GetText() == std::wstring(L"x\0y", 3u) && editor->Undo() &&
                editor->GetText() == std::wstring(L"A\0B", 3u),
            "TSF uses explicit counts for read, write, and undo across NUL");
    RequireSucceeded(store->UnadviseSink(&sink), "detach counted-NUL sink");
}

void TestNativeTextInputTextStoreRequiresLockAndExposesTextSelectionGeometry()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta");
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 260.0f, 44.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    field->SetSelectionRange(0u, 5u);
    window.Host().SyncTextInput(field);

    NativeTextStoreTestSink sink;
    wil::com_ptr_nothrow<ITextStoreACP> store;
    store.attach(window.Host().DebugCreateNativeTextInputTextStoreForTest());
    Require(store != nullptr, "native text store is created for focused native text input");

    LONG endOutsideLock = 0;
    Require(store->GetEndACP(&endOutsideLock) == TS_E_NOLOCK, "native text store rejects GetEndACP without a document lock");

    RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_TEXT_CHANGE | TS_AS_SEL_CHANGE | TS_AS_LAYOUT_CHANGE),
                     "native text store accepts a sink");

    LONG endAcp = -1;
    TS_SELECTION_ACP selection{};
    ULONG fetchedSelection = 0u;
    std::wstring readText;
    ULONG fetchedChars      = 0u;
    ULONG fetchedRuns       = 0u;
    LONG nextAcp            = -1;
    TsViewCookie activeView = 0u;
    HWND textStoreHwnd      = nullptr;
    RECT screenExt{};
    RECT textExt{};
    BOOL textExtClipped = TRUE;
    LONG pointAcp       = -1;
    HRESULT callbackHr  = E_UNEXPECTED;

    sink.onLockGranted = [&](DWORD /*lockFlags*/) noexcept
    {
        callbackHr = store->GetEndACP(&endAcp);
        if (FAILED(callbackHr))
        {
            return callbackHr;
        }

        callbackHr = store->GetSelection(TS_DEFAULT_SELECTION, 1u, &selection, &fetchedSelection);
        if (FAILED(callbackHr))
        {
            return callbackHr;
        }

        wchar_t buffer[32]{};
        TS_RUNINFO runInfo{};
        callbackHr = store->GetText(0, -1, buffer, static_cast<ULONG>(std::size(buffer)), &fetchedChars, &runInfo, 1u, &fetchedRuns, &nextAcp);
        if (FAILED(callbackHr))
        {
            return callbackHr;
        }
        readText.assign(buffer, fetchedChars);

        callbackHr = store->GetActiveView(&activeView);
        if (FAILED(callbackHr))
        {
            return callbackHr;
        }
        callbackHr = store->GetWnd(activeView, &textStoreHwnd);
        if (FAILED(callbackHr))
        {
            return callbackHr;
        }
        callbackHr = store->GetScreenExt(activeView, &screenExt);
        if (FAILED(callbackHr))
        {
            return callbackHr;
        }
        callbackHr = store->GetTextExt(activeView, 0, 5, &textExt, &textExtClipped);
        if (FAILED(callbackHr))
        {
            return callbackHr;
        }

        POINT queryPoint{screenExt.left + 2, (screenExt.top + screenExt.bottom) / 2};
        callbackHr = store->GetACPFromPoint(activeView, &queryPoint, GXFPF_ROUND_NEAREST | GXFPF_NEAREST, &pointAcp);
        return callbackHr;
    };

    HRESULT sessionHr = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READ, &sessionHr), "native text store read lock request dispatches to sink");
    RequireSucceeded(sessionHr, "native text store read lock callback succeeds");
    RequireSucceeded(callbackHr, "native text store read callback completed all queries");
    Require(sink.lastLockFlags == TS_LF_READ, "native text store grants a read lock");
    Require(endAcp == 10, "native text store reports the focused text end ACP");
    Require(fetchedSelection == 1u && selection.acpStart == 0 && selection.acpEnd == 5, "native text store exposes the retained selection range");
    Require(readText == L"alpha beta" && fetchedChars == 10u && fetchedRuns == 1u && nextAcp == 10, "native text store returns plain text and run info");
    Require(textStoreHwnd == window.Hwnd(), "native text store exposes the host HWND");
    Require(screenExt.right > screenExt.left && screenExt.bottom > screenExt.top, "native text store exposes a non-empty screen extent");
    Require(textExt.right > textExt.left && textExt.bottom > textExt.top && textExtClipped == FALSE, "native text store exposes a text extent");
    Require(pointAcp >= 0 && pointAcp <= endAcp, "native text store maps a screen point to an ACP");

    RequireSucceeded(store->UnadviseSink(&sink), "native text store unadvises the sink");
}

void TestNativeTextInputTextStoreRejectsDestroyedControlDuringTeardown()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta");
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 260.0f, 44.0f));
    window.Host().SetRoot(std::move(root));

    wil::com_ptr_nothrow<ITextStoreACP> store;
    store.attach(CreateNativeTextInputTextStore(window.Host(), *field));
    Require(store != nullptr, "destroy-during-teardown test creates an independent native text store");

    TsViewCookie view = 0u;
    RequireSucceeded(store->GetActiveView(&view), "destroy-during-teardown test resolves the text-store view");
    RECT bounds{};
    RequireSucceeded(store->GetScreenExt(view, &bounds), "destroy-during-teardown test reads live control geometry");

    window.Host().SetRoot(std::make_unique<Panel>());

    Require(store->GetScreenExt(view, &bounds) == TS_E_INVALIDPOS,
            "native text store rejects a control destroyed during teardown instead of dereferencing stale state");
}

void TestNativeTextInputTextStoreExposesOwnerCompositionSink()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta");
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 28.0f));
    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    wil::com_ptr_nothrow<ITextStoreACP> store;
    store.attach(window.Host().DebugCreateNativeTextInputTextStoreForTest());
    Require(store != nullptr, "native text store composition sink test creates the text store");

    wil::com_ptr_nothrow<ITfContextOwnerCompositionSink> compositionSink;
    RequireSucceeded(store.query_to(compositionSink.put()), "native text store exposes ITfContextOwnerCompositionSink");

    BOOL compositionAccepted = FALSE;
    RequireSucceeded(compositionSink->OnStartComposition(nullptr, &compositionAccepted),
                     "native text store owner composition sink accepts composition start callbacks");
    Require(compositionAccepted == TRUE, "native text store owner composition sink allows TSF composition");
    RequireSucceeded(compositionSink->OnUpdateComposition(nullptr, nullptr), "native text store owner composition sink accepts composition update callbacks");
    RequireSucceeded(compositionSink->OnEndComposition(nullptr), "native text store owner composition sink accepts composition end callbacks");
}

void TestNativeTextInputTextStoreCompositionCommitsOnceAndDisconnectCancels()
{
    using namespace DxUi;

    const auto makeStore = [](AttachedHostWindow& window, TextField*& field, unsigned& changes)
    {
        auto root = std::make_unique<Panel>();
        field     = root->AddChild<TextField>();
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 32.0f));
        field->SetOnTextChanged([&changes](std::wstring_view) { ++changes; });
        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);
        bool handled = false;
        static_cast<void>(window.Host().HandleMessage(window.Hwnd(), WM_CHAR, L'a', 0, handled));
        Require(handled && field->GetText() == L"a", "native TSF composition fixture types and synchronizes its preceding edit");
        changes = 0u;
        wil::com_ptr_nothrow<ITextStoreACP> store;
        store.attach(window.Host().DebugCreateNativeTextInputTextStoreForTest());
        Require(store != nullptr, "native TSF composition fixture creates a focused text store");
        return store;
    };

    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);
        TextField* field = nullptr;
        unsigned changes = 0u;
        NativeTextStoreTestSink sink;
        auto store = makeStore(window, field, changes);
        wil::com_ptr_nothrow<ITfContextOwnerCompositionSink> compositionSink;
        RequireSucceeded(store.query_to(compositionSink.put()), "native TSF composition fixture queries the owner sink");
        BOOL accepted = FALSE;
        RequireSucceeded(compositionSink->OnStartComposition(nullptr, &accepted), "native TSF composition starts");
        Require(accepted == TRUE, "native TSF composition is accepted for an unmasked editable field");

        RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_TEXT_CHANGE), "native TSF composition fixture advises a sink");
        sink.onLockGranted = [&](DWORD) noexcept
        {
            TS_TEXTCHANGE change{};
            const HRESULT edit = store->SetText(0u, 1, 1, L"BC", 2u, &change);
            return edit;
        };
        HRESULT session = E_UNEXPECTED;
        RequireSucceeded(store->RequestLock(TS_LF_READWRITE | TS_LF_SYNC, &session), "native TSF composition preview obtains a write lock");
        RequireSucceeded(session, "native TSF composition preview is staged successfully");
        Require(field->GetText() == L"aBC" && changes == 0u, "native TSF preview is visible without a model-change notification");

        RequireSucceeded(compositionSink->OnEndComposition(nullptr), "native TSF composition ends and commits");
        Require(field->GetText() == L"aBC" && changes == 1u, "native TSF composition publishes exactly one commit notification");
        Require(field->OnKeyDown(window.Host(), 'Z', MK_CONTROL), "native TSF composition result is undoable");
        Require(field->GetText() == L"a", "one undo removes the complete TSF composition and preserves prior text");
        Require(field->OnKeyDown(window.Host(), 'Z', MK_CONTROL), "the edit preceding TSF composition remains undoable");
        Require(field->GetText().empty(), "the second undo removes only the preceding typed edit");
    }

    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);
        TextField* field = nullptr;
        unsigned changes = 0u;
        NativeTextStoreTestSink sink;
        auto store = makeStore(window, field, changes);
        wil::com_ptr_nothrow<ITfContextOwnerCompositionSink> compositionSink;
        RequireSucceeded(store.query_to(compositionSink.put()), "native TSF cancellation fixture queries the owner sink");
        BOOL accepted = FALSE;
        RequireSucceeded(compositionSink->OnStartComposition(nullptr, &accepted), "native TSF cancellation fixture starts composition");
        Require(accepted == TRUE, "native TSF cancellation fixture composition is accepted");
        RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_TEXT_CHANGE), "native TSF cancellation fixture advises a sink");
        sink.onLockGranted = [&](DWORD) noexcept
        {
            TS_TEXTCHANGE change{};
            return store->SetText(0u, 1, 1, L"discard", 7u, &change);
        };
        HRESULT session = E_UNEXPECTED;
        RequireSucceeded(store->RequestLock(TS_LF_READWRITE | TS_LF_SYNC, &session), "native TSF cancellation preview obtains a write lock");
        RequireSucceeded(session, "native TSF cancellation preview is staged successfully");
        Require(field->GetText() == L"adiscard" && changes == 0u, "native TSF cancellation preview remains uncommitted");

        DisconnectNativeTextInputTextStore(store.get());
        Require(field->GetText() == L"a", "disconnect cancels TSF preview and restores the pre-composition text");
        Require(field->OnKeyDown(window.Host(), 'Z', MK_CONTROL), "cancelling TSF preview preserves earlier undo history");
        Require(field->GetText().empty(), "undo after TSF cancellation removes the earlier edit without exposing preview history");
    }
}

void TestNativeTextStoreCookieRejectsRetiredPreviewButBlurRollsBack()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);
    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"base");
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 36.0f));
    window.Host().SetRoot(std::move(root));

    NativeTextStoreTestSink sink;
    wil::com_ptr_nothrow<ITextStoreACP> retiredStore;
    wil::com_ptr_nothrow<ITfContextOwnerCompositionSink> retiredCompositionSink;
    wil::com_ptr_nothrow<ITextStoreACP> blurStore;
    wil::com_ptr_nothrow<ITfContextOwnerCompositionSink> blurCompositionSink;
    bool setupActive                 = false;
    bool retiredPreviewStaged        = false;
    bool staleLockRejected           = false;
    bool sameControlPreviewPreserved = false;
    bool blurPreviewStaged           = false;
    bool normalBlurRestored          = false;
    const auto run                   = [&]
    {
        sink.onLockGranted = {};
        DisconnectNativeTextInputTextStore(retiredStore.get());
        DisconnectNativeTextInputTextStore(blurStore.get());
        retiredCompositionSink.reset();
        retiredStore.reset();
        blurCompositionSink.reset();
        blurStore.reset();
        setupActive = retiredPreviewStaged = staleLockRejected = false;
        sameControlPreviewPreserved = blurPreviewStaged = normalBlurRestored = false;
        window.Host().SetFocusControl(nullptr);
        field->SetText(L"base");
        window.Host().SetFocusControl(field);
        setupActive = window.Host().DebugHasActiveNativeTextInputTsfDocument();
        if (! setupActive)
            return;

        retiredStore.attach(CreateNativeTextInputTextStore(window.Host(), *field, true));
        if (! retiredStore || FAILED(retiredStore.query_to(retiredCompositionSink.put())) ||
            FAILED(retiredStore->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_TEXT_CHANGE)))
            return;
        BOOL accepted = FALSE;
        if (FAILED(retiredCompositionSink->OnStartComposition(nullptr, &accepted)) || accepted != TRUE)
            return;
        sink.onLockGranted = [&](DWORD) noexcept
        {
            TS_TEXTCHANGE change{};
            return retiredStore->SetText(0u, 0, 4, L"first preview", 13u, &change);
        };
        HRESULT session = E_UNEXPECTED;
        if (SUCCEEDED(retiredStore->RequestLock(TS_LF_READWRITE | TS_LF_SYNC, &session)) && SUCCEEDED(session))
            retiredPreviewStaged = field->GetText() == L"first preview";
        if (! retiredPreviewStaged)
            return;

        window.Host().SetFocusControl(nullptr);
        window.Host().SetFocusControl(field);
        session = E_UNEXPECTED;
        static_cast<void>(retiredStore->RequestLock(TS_LF_READWRITE | TS_LF_SYNC, &session));
        staleLockRejected = session == TS_E_INVALIDPOS;
        DisconnectNativeTextInputTextStore(retiredStore.get());
        sameControlPreviewPreserved = field->GetText() == L"first preview";
        retiredCompositionSink.reset();
        retiredStore.reset();

        blurStore.attach(CreateNativeTextInputTextStore(window.Host(), *field, true));
        if (! blurStore || FAILED(blurStore.query_to(blurCompositionSink.put())) ||
            FAILED(blurStore->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_TEXT_CHANGE)))
            return;
        accepted = FALSE;
        if (FAILED(blurCompositionSink->OnStartComposition(nullptr, &accepted)) || accepted != TRUE)
            return;
        sink.onLockGranted = [&](DWORD) noexcept
        {
            TS_TEXTCHANGE change{};
            return blurStore->SetText(0u, 0, static_cast<LONG>(field->GetText().size()), L"blur preview", 12u, &change);
        };
        session = E_UNEXPECTED;
        if (SUCCEEDED(blurStore->RequestLock(TS_LF_READWRITE | TS_LF_SYNC, &session)) && SUCCEEDED(session))
            blurPreviewStaged = field->GetText() == L"blur preview";
        if (! blurPreviewStaged)
            return;

        window.Host().SetFocusControl(nullptr);
        DisconnectNativeTextInputTextStore(blurStore.get());
        normalBlurRestored = field->GetText() == L"first preview";
        blurCompositionSink.reset();
        blurStore.reset();
    };

    if (! ForegroundHeldOrSkip(RunWhileForegroundHeld(window, run), "native TSF retired-session rollback assertions"))
        return;

    Require(setupActive && retiredPreviewStaged, "a production-cookie store can stage an owned composition preview");
    Require(staleLockRejected, "a retired production store cannot start another same-control edit after reactivation");
    Require(sameControlPreviewPreserved, "disconnecting an old same-control store cannot restore over its replacement session");
    Require(blurPreviewStaged && normalBlurRestored, "ordinary blur disconnect still rolls back the old control's owned preview");
}

void TestNativeTextStoreExternalTextWinsCompositionEndAndDisconnect()
{
    using namespace DxUi;

    const auto verifyReplacement = [](bool disconnect, bool makeReadOnly, bool makeMasked)
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);
        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(L"alpha");
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 32.0f));
        unsigned changes = 0u;
        field->SetOnTextChanged([&changes](std::wstring_view) { ++changes; });
        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        NativeTextStoreTestSink sink;
        wil::com_ptr_nothrow<ITextStoreACP> store;
        store.attach(window.Host().DebugCreateNativeTextInputTextStoreForTest());
        Require(store != nullptr, "external-text composition fixture creates a focused TSF store");
        wil::com_ptr_nothrow<ITfContextOwnerCompositionSink> compositionSink;
        RequireSucceeded(store.query_to(compositionSink.put()), "external-text composition fixture queries the owner sink");
        BOOL accepted = FALSE;
        RequireSucceeded(compositionSink->OnStartComposition(nullptr, &accepted), "external-text fixture starts a TSF composition");
        Require(accepted == TRUE, "external-text fixture composition is accepted");

        RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_TEXT_CHANGE), "external-text composition fixture advises its sink");
        sink.onLockGranted = [&](DWORD) noexcept
        {
            TS_TEXTCHANGE change{};
            return store->SetText(0u, 1, 5, L"preview", 7u, &change);
        };
        HRESULT session = E_UNEXPECTED;
        RequireSucceeded(store->RequestLock(TS_LF_READWRITE | TS_LF_SYNC, &session), "external-text TSF preview obtains a write lock");
        RequireSucceeded(session, "external-text TSF preview is staged");
        Require(field->GetText() == L"apreview" && changes == 0u, "TSF preview is imported without notifying the application model");

        field->SetTextAndNotify(L"application replacement");
        Require(field->GetText() == L"application replacement" && changes == 1u,
                "application replacement becomes current while the TSF composition remains active");
        if (makeReadOnly)
            field->SetReadOnly(true);
        if (makeMasked)
            field->SetMasked(true);

        if (disconnect)
            DisconnectNativeTextInputTextStore(store.get());
        else
            RequireSucceeded(compositionSink->OnEndComposition(nullptr), "late TSF composition end is accepted after an application replacement");

        Require(field->GetText() == L"application replacement", "TSF cancellation cannot restore its older base over application text");
        Require(changes == 1u, "discarded TSF preview emits no second model-change notification");
        Require(field->IsReadOnly() == makeReadOnly, "TSF cancellation preserves the current read-only policy");
        Require(field->IsMasked() == makeMasked, "TSF cancellation preserves the current masked policy");
        return true;
    };

    Require(verifyReplacement(false, false, false), "TSF end preserves a newer application replacement");
    Require(verifyReplacement(true, false, false), "TSF store disconnect preserves a newer application replacement");
    Require(verifyReplacement(false, true, false), "TSF end preserves a newer replacement and read-only policy");
    Require(verifyReplacement(false, false, true), "TSF disconnect preserves a newer replacement and masked policy");
}

void TestNativeTextInputTextStoreRejectsDirectLocksAfterFieldIsHidden()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);
    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha");
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 36.0f));
    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    NativeTextStoreTestSink sink;
    wil::com_ptr_nothrow<ITextStoreACP> store;
    store.attach(window.Host().DebugCreateNativeTextInputTextStoreForTest());
    Require(store != nullptr, "hidden-field TSF fixture creates a focused store");
    unsigned lockCallbacks = 0u;
    sink.onLockGranted     = [&](DWORD) noexcept
    {
        ++lockCallbacks;
        return S_OK;
    };
    RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_TEXT_CHANGE), "hidden-field TSF fixture advises its sink");

    field->SetVisible(false);
    HRESULT session = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READWRITE | TS_LF_SYNC, &session),
                     "retained TSF store reports hidden-target lock rejection through the session result");
    Require(session == TS_E_INVALIDPOS && lockCallbacks == 0u, "a retained direct TSF lock cannot read or edit a field after it is hidden");
}

void TestNativeTextStoreRejectsLocksUnderDisabledAncestorAndRecovers()
{
    using namespace DxUi;

    // A headless host exercises logical focus and effective interactivity without depending on desktop activation.
    ControlHost host;
    host.SetTextInputBackend(TextInputBackend::Native);
    auto root      = std::make_unique<Panel>();
    auto* ancestor = root->AddChild<Panel>();
    Require(ancestor != nullptr, "disabled-ancestor fixture creates the intermediate panel");
    auto* field = ancestor->AddChild<TextField>(L"alpha");
    Require(field != nullptr, "disabled-ancestor fixture creates its nested text field");
    host.SetRoot(std::move(root));
    host.SetFocusControl(field, false);

    NativeTextStoreTestSink sink;
    wil::com_ptr_nothrow<ITextStoreACP> store;
    store.attach(host.DebugCreateNativeTextInputTextStoreForTest());
    Require(store != nullptr, "disabled-ancestor fixture creates a focused headless TSF store");

    unsigned textNotifications = 0u;
    field->SetOnTextChanged([&](std::wstring_view) { ++textNotifications; });
    unsigned lockCallbacks = 0u;
    TS_TEXTCHANGE lastChange{};
    sink.onLockGranted = [&](DWORD) noexcept
    {
        ++lockCallbacks;
        const LONG end = static_cast<LONG>(field->GetText().size());
        return store->SetText(0u, end, end, L"!", 1u, &lastChange);
    };
    RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_TEXT_CHANGE), "disabled-ancestor fixture advises the TSF sink");

    HRESULT session = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READWRITE | TS_LF_SYNC, &session), "initial eligible TSF lock is dispatched");
    RequireSucceeded(session, "initial eligible TSF lock is granted");
    Require(field->GetText() == L"alpha!" && field->GetCaretIndex() == 6u && textNotifications == 1u && lockCallbacks == 1u && sink.textChangeCount == 0u &&
                lastChange.acpStart == 5 && lastChange.acpOldEnd == 5 && lastChange.acpNewEnd == 6,
            "initial focused child edit establishes the recovery baseline");

    ancestor->SetEnabled(false);
    const std::wstring disabledText(field->GetText());
    const size_t disabledCaret             = field->GetCaretIndex();
    const unsigned disabledNotifications   = textNotifications;
    const uint32_t disabledSinkTextChanges = sink.textChangeCount;
    session                                = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READWRITE | TS_LF_SYNC, &session),
                     "retained TSF store reports disabled-ancestor rejection through the lock session result");
    Require(session == TS_E_INVALIDPOS, "a TSF lock cannot target a focused child below a disabled ancestor");
    Require(lockCallbacks == 1u && field->GetText() == disabledText && field->GetCaretIndex() == disabledCaret && textNotifications == disabledNotifications &&
                sink.textChangeCount == disabledSinkTextChanges,
            "rejected descendant lock invokes no sink edit and changes no text, caret, or notifications");

    ancestor->SetEnabled(true);
    host.SetFocusControl(field, false);
    session = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READWRITE | TS_LF_SYNC, &session), "a fresh TSF lock is dispatched after the ancestor is re-enabled");
    RequireSucceeded(session, "the focused child TSF lock recovers after ancestor re-enablement");
    Require(field->GetText() == L"alpha!!" && field->GetCaretIndex() == 7u && textNotifications == disabledNotifications + 1u &&
                sink.textChangeCount == disabledSinkTextChanges && lockCallbacks == 2u && lastChange.acpStart == 6 && lastChange.acpOldEnd == 6 &&
                lastChange.acpNewEnd == 7,
            "one fresh descendant edit reports its ACP delta and one application change after recovery, without echoing a TSF self-edit");
}

void TestNativeTextStoreCompositionRangeUsesStagedTextAfterInsert()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);
    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"ab");
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 32.0f));
    field->SetSelectionRange(1u, 1u);
    unsigned changes = 0u;
    field->SetOnTextChanged([&changes](std::wstring_view) { ++changes; });
    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    NativeTextStoreTestSink sink;
    wil::com_ptr_nothrow<ITextStoreACP> store;
    store.attach(window.Host().DebugCreateNativeTextInputTextStoreForTest());
    Require(store != nullptr, "native TSF staged-range test creates a focused text store");
    wil::com_ptr_nothrow<ITfContextOwnerCompositionSink> compositionSink;
    RequireSucceeded(store.query_to(compositionSink.put()), "native TSF staged-range test queries the owner sink");
    RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_TEXT_CHANGE), "native TSF staged-range test advises a sink");

    ClientComposition composition;
    composition.range.start  = 1;
    composition.range.length = 4;
    ClientComposition duplicateComposition;
    duplicateComposition.range.start  = 0;
    duplicateComposition.range.length = 1;
    sink.onLockGranted                = [&](DWORD) noexcept
    {
        LONG first = -1;
        LONG last  = -1;
        TS_TEXTCHANGE change{};
        const HRESULT inserted = store->InsertTextAtSelection(0u, L"\u6771\u4eac\U0001f600", 4u, &first, &last, &change);
        if (FAILED(inserted))
        {
            return inserted;
        }
        if (first != 1 || last != 5)
        {
            return E_UNEXPECTED;
        }
        BOOL accepted         = FALSE;
        const HRESULT started = compositionSink->OnStartComposition(&composition, &accepted);
        if (FAILED(started))
        {
            return started;
        }
        if (accepted != TRUE)
        {
            return E_UNEXPECTED;
        }
        BOOL duplicateAccepted       = TRUE;
        const HRESULT duplicateStart = compositionSink->OnStartComposition(&duplicateComposition, &duplicateAccepted);
        if (FAILED(duplicateStart) || duplicateAccepted != FALSE)
        {
            return E_UNEXPECTED;
        }
        return S_OK;
    };

    HRESULT session = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READWRITE | TS_LF_SYNC, &session), "native TSF staged-range edit obtains a write lock");
    RequireSucceeded(session, "native TSF stages insertion before composition start");
    Require(field->GetText() == L"a\u6771\u4eac\U0001f600b" && changes == 0u,
            "same-lock insertion is visible as an uncommitted preview while retaining the prior document");

    NativeTextInputState nativeState{};
    Require(window.Host().TryReadNativeTextInputState(field, nativeState), "native TSF staged-range state remains readable");
    Require(nativeState.compositionStartIndex == std::optional<size_t>{1u} && nativeState.compositionEndIndex == std::optional<size_t>{5u},
            "composition markers use the inserted staged document even when its end exceeds the lock-entry document length");
    Require(nativeState.compositionStartIndex != std::optional<size_t>{0u},
            "a second live composition in the same lock is rejected without replacing the active range");
    Require(nativeState.compositionEndIndex.value() > 2u, "staged composition end lies beyond the original two-ACP document");

    RequireSucceeded(compositionSink->OnEndComposition(&composition), "native TSF staged-range composition ends");
    Require(field->GetText() == L"a\u6771\u4eac\U0001f600b" && changes == 1u, "the inserted composition publishes one committed text notification");
    Require(field->OnKeyDown(window.Host(), 'Z', MK_CONTROL), "staged native TSF composition is one undoable edit");
    Require(field->GetText() == L"ab", "one undo restores the lock-entry text after same-lock insertion and composition");
}

void TestNativeTextStoreSequentialCompositionsInOneLockHaveSeparateUndoUnits()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);
    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"base");
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 36.0f));
    unsigned notifications = 0u;
    field->SetOnTextChanged([&](std::wstring_view) { ++notifications; });
    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);

    NativeTextStoreTestSink sink;
    wil::com_ptr_nothrow<ITextStoreACP> store;
    store.attach(window.Host().DebugCreateNativeTextInputTextStoreForTest());
    Require(store != nullptr, "sequential-composition fixture creates a focused TSF store");
    wil::com_ptr_nothrow<ITfContextOwnerCompositionSink> compositionSink;
    RequireSucceeded(store.query_to(compositionSink.put()), "sequential-composition fixture queries the owner sink");
    RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_TEXT_CHANGE), "sequential-composition fixture advises the sink");

    ClientComposition firstComposition;
    firstComposition.range.start  = 4;
    firstComposition.range.length = 0;
    ClientComposition secondComposition;
    secondComposition.range.start  = 5;
    secondComposition.range.length = 0;
    sink.onLockGranted             = [&](DWORD) noexcept
    {
        const auto insert = [&](const wchar_t* text) noexcept
        {
            LONG first = -1;
            LONG last  = -1;
            TS_TEXTCHANGE change{};
            const HRESULT hr = store->InsertTextAtSelection(0u, text, 1u, &first, &last, &change);
            if (FAILED(hr) || last != first + 1)
                return FAILED(hr) ? hr : E_UNEXPECTED;
            return S_OK;
        };

        BOOL firstAccepted = FALSE;
        HRESULT hr         = compositionSink->OnStartComposition(&firstComposition, &firstAccepted);
        if (FAILED(hr) || firstAccepted != TRUE)
            return FAILED(hr) ? hr : E_UNEXPECTED;
        if (FAILED(hr = insert(L"A")))
            return hr;
        if (FAILED(hr = compositionSink->OnEndComposition(&firstComposition)))
            return hr;

        BOOL secondAccepted = FALSE;
        hr                  = compositionSink->OnStartComposition(&secondComposition, &secondAccepted);
        if (FAILED(hr) || secondAccepted != TRUE)
            return FAILED(hr) ? hr : E_UNEXPECTED;
        if (FAILED(hr = insert(L"B")))
            return hr;
        return compositionSink->OnEndComposition(&secondComposition);
    };

    HRESULT session = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READWRITE | TS_LF_SYNC, &session), "same-lock sequential compositions acquire a TSF write lock");
    RequireSucceeded(session, "same-lock sequential composition edits complete");
    Require(field->GetText() == L"baseAB" && notifications == 2u, "each sequential composition commits once even when both finish in the same TSF lock");
    Require(field->OnKeyDown(window.Host(), 'Z', MK_CONTROL), "the second sequential composition is independently undoable");
    Require(field->GetText() == L"baseA", "one undo removes only the second same-lock composition");
    Require(field->OnKeyDown(window.Host(), 'Z', MK_CONTROL), "the first sequential composition has its own undo record");
    Require(field->GetText() == L"base", "the next undo removes the first same-lock composition only");
}

void TestNativeTextStoreStaleSameLockCompositionCannotReplaceExternalText()
{
    using namespace DxUi;

    const auto verifyStalePath = [](bool attemptStaleWrite)
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);
        auto root   = std::make_unique<Panel>();
        auto* field = root->AddChild<TextField>(L"base");
        field->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 36.0f));
        unsigned notifications = 0u;
        field->SetOnTextChanged([&notifications](std::wstring_view) { ++notifications; });
        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);

        NativeTextStoreTestSink sink;
        wil::com_ptr_nothrow<ITextStoreACP> store;
        store.attach(window.Host().DebugCreateNativeTextInputTextStoreForTest());
        Require(store != nullptr, "stale same-lock composition fixture creates a TSF store");
        wil::com_ptr_nothrow<ITfContextOwnerCompositionSink> compositionSink;
        RequireSucceeded(store.query_to(compositionSink.put()), "stale same-lock composition fixture queries the owner sink");
        RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_TEXT_CHANGE), "stale same-lock composition fixture advises its sink");

        ClientComposition firstComposition;
        firstComposition.range.start  = 4;
        firstComposition.range.length = 0;
        ClientComposition nextComposition;
        nextComposition.range.start  = 5;
        nextComposition.range.length = 0;
        HRESULT staleWrite           = S_OK;
        sink.onLockGranted           = [&](DWORD)
        {
            BOOL firstAccepted = FALSE;
            HRESULT hr         = compositionSink->OnStartComposition(&firstComposition, &firstAccepted);
            if (FAILED(hr) || firstAccepted != TRUE)
                return FAILED(hr) ? hr : E_UNEXPECTED;

            TS_TEXTCHANGE change{};
            if (FAILED(hr = store->SetText(0u, 4, 4, L"A", 1u, &change)))
                return hr;

            // This direct application edit replaces the live backing document while
            // the first TSF preview exists only in the current write-lock staging.
            field->SetTextAndNotify(L"fresh");
            if (attemptStaleWrite)
            {
                TS_TEXTCHANGE ignoredChange{};
                staleWrite = store->SetText(0u, 0, 1, L"!", 1u, &ignoredChange);
            }

            if (FAILED(hr = compositionSink->OnEndComposition(&firstComposition)))
                return hr;
            BOOL nextAccepted = FALSE;
            hr                = compositionSink->OnStartComposition(&nextComposition, &nextAccepted);
            if (FAILED(hr) || nextAccepted != TRUE)
                return FAILED(hr) ? hr : E_UNEXPECTED;
            if (FAILED(hr = store->SetText(0u, 5, 5, L"B", 1u, &change)))
                return hr;
            return compositionSink->OnEndComposition(&nextComposition);
        };

        HRESULT session = E_UNEXPECTED;
        RequireSucceeded(store->RequestLock(TS_LF_READWRITE | TS_LF_SYNC, &session), "stale same-lock composition sequence obtains a write lock");
        RequireSucceeded(session, "stale first composition is abandoned and the following one commits");
        if (attemptStaleWrite)
            Require(staleWrite == E_FAIL, "TSF cannot apply another staged edit after the application replaced the document");
        Require(field->GetText() == L"freshB" && notifications == 2u,
                "the second same-lock composition commits against fresh application text without publishing the stale preview");
        Require(field->OnKeyDown(window.Host(), 'Z', MK_CONTROL), "the fresh same-lock composition has one undo unit");
        Require(field->GetText() == L"fresh", "undo of the new composition restores the application's replacement text");
        return true;
    };

    Require(verifyStalePath(false), "stale EndComposition followed by a new composition refreshes staged state");
    Require(verifyStalePath(true), "a rejected stale ApplyState does not poison the next same-lock composition");
}

void TestNativeTextInputTextStoreExposesAcp2Surface()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta");
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 260.0f, 44.0f));
    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    field->SetSelectionRange(6u, 10u);
    window.Host().SyncTextInput(field);

    NativeTextStoreTestSink sink;
    wil::com_ptr_nothrow<ITextStoreACP> store;
    store.attach(window.Host().DebugCreateNativeTextInputTextStoreForTest());
    Require(store != nullptr, "native ACP2 text store test creates the text store");

    wil::com_ptr_nothrow<ITextStoreACP2> store2;
    RequireSucceeded(store.query_to(store2.put()), "native text store exposes ITextStoreACP2");

    RequireSucceeded(store2->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_TEXT_CHANGE | TS_AS_SEL_CHANGE | TS_AS_LAYOUT_CHANGE),
                     "native ACP2 text store accepts a sink");

    LONG endAcp = -1;
    TS_SELECTION_ACP selection{};
    ULONG fetchedSelection = 0u;
    std::wstring readText;
    ULONG fetchedChars      = 0u;
    ULONG fetchedRuns       = 0u;
    LONG nextAcp            = -1;
    TsViewCookie activeView = 0u;
    RECT screenExt{};
    RECT textExt{};
    BOOL textExtClipped = TRUE;
    LONG pointAcp       = -1;
    HRESULT callbackHr  = E_UNEXPECTED;

    sink.onLockGranted = [&](DWORD /*lockFlags*/) noexcept
    {
        callbackHr = store2->GetEndACP(&endAcp);
        if (FAILED(callbackHr))
        {
            return callbackHr;
        }

        callbackHr = store2->GetSelection(TS_DEFAULT_SELECTION, 1u, &selection, &fetchedSelection);
        if (FAILED(callbackHr))
        {
            return callbackHr;
        }

        wchar_t buffer[32]{};
        TS_RUNINFO runInfo{};
        callbackHr = store2->GetText(0, -1, buffer, static_cast<ULONG>(std::size(buffer)), &fetchedChars, &runInfo, 1u, &fetchedRuns, &nextAcp);
        if (FAILED(callbackHr))
        {
            return callbackHr;
        }
        readText.assign(buffer, fetchedChars);

        callbackHr = store2->GetActiveView(&activeView);
        if (FAILED(callbackHr))
        {
            return callbackHr;
        }
        callbackHr = store2->GetScreenExt(activeView, &screenExt);
        if (FAILED(callbackHr))
        {
            return callbackHr;
        }
        callbackHr = store2->GetTextExt(activeView, 6, 10, &textExt, &textExtClipped);
        if (FAILED(callbackHr))
        {
            return callbackHr;
        }

        POINT queryPoint{screenExt.left + 2, (screenExt.top + screenExt.bottom) / 2};
        callbackHr = store2->GetACPFromPoint(activeView, &queryPoint, GXFPF_ROUND_NEAREST | GXFPF_NEAREST, &pointAcp);
        return callbackHr;
    };

    HRESULT sessionHr = E_UNEXPECTED;
    RequireSucceeded(store2->RequestLock(TS_LF_READ, &sessionHr), "native ACP2 text store read lock request dispatches to sink");
    RequireSucceeded(sessionHr, "native ACP2 text store read lock callback succeeds");
    RequireSucceeded(callbackHr, "native ACP2 text store read callback completed all queries");
    Require(endAcp == 10, "native ACP2 text store reports the focused text end ACP");
    Require(fetchedSelection == 1u && selection.acpStart == 6 && selection.acpEnd == 10, "native ACP2 text store exposes the retained selection range");
    Require(readText == L"alpha beta" && fetchedChars == 10u && fetchedRuns == 1u && nextAcp == 10, "native ACP2 text store returns plain text and run info");
    Require(screenExt.right > screenExt.left && screenExt.bottom > screenExt.top, "native ACP2 text store exposes a non-empty screen extent");
    Require(textExt.right > textExt.left && textExt.bottom > textExt.top && textExtClipped == FALSE, "native ACP2 text store exposes a text extent");
    Require(pointAcp >= 0 && pointAcp <= endAcp, "native ACP2 text store maps a screen point to an ACP");

    RequireSucceeded(store2->UnadviseSink(&sink), "native ACP2 text store unadvises the sink");
}

void TestNativeTextFieldFontRoleUpdatesSingleAndMultilineGeometry()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root       = std::make_unique<Panel>();
    auto* single    = root->AddChild<TextField>(L"iiiiiiiiiiii");
    auto* multiline = root->AddChild<TextField>(L"iiiiiiiiiiiiiiiiiiiiiiii\nnext line");
    single->SetBounds(D2D1::RectF(12.0f, 12.0f, 340.0f, 52.0f));
    multiline->SetMultiline(true);
    multiline->SetBounds(D2D1::RectF(12.0f, 64.0f, 140.0f, 180.0f));
    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(single);

    single->SetSelectionRange(2u, 6u);
    const auto singleSelection = single->GetSelectionRange();
    D2D1_RECT_F bodyCaret2{};
    D2D1_RECT_F bodyCaret4{};
    Require(single->DebugGetCaretRect(window.Host(), 2u, bodyCaret2) && single->DebugGetCaretRect(window.Host(), 4u, bodyCaret4),
            "single-line Body role prepares native caret geometry");
    const float probeX = (bodyCaret2.left + bodyCaret4.left) * 0.5f;
    const float probeY = (bodyCaret2.top + bodyCaret2.bottom) * 0.5f;
    const auto bodyHit = single->TryHitTestTextInputPoint(window.Host(), D2D1::Point2F(probeX, probeY));
    NativeTextInputState beforeState{};
    Require(window.Host().DebugGetNativeTextInputState(beforeState), "single-line native input state is available before role change");
    const auto singleMeasureRevision = single->GetMeasureRevision();

    single->SetFontRole(FontRole::Monospace);
    Require(single->GetFontRole() == FontRole::Monospace && single->GetMeasureRevision() != singleMeasureRevision,
            "single-line font role updates intrinsic measurement revision");
    D2D1_RECT_F monoCaret2{};
    D2D1_RECT_F monoCaret4{};
    Require(single->DebugGetCaretRect(window.Host(), 2u, monoCaret2) && single->DebugGetCaretRect(window.Host(), 4u, monoCaret4),
            "single-line Monospace role rebuilds caret geometry from the new text format");
    const auto monoHit = single->TryHitTestTextInputPoint(window.Host(), D2D1::Point2F(probeX, probeY));
    Require(std::abs((monoCaret4.left - monoCaret2.left) - (bodyCaret4.left - bodyCaret2.left)) > 4.0f,
            "single-line glyph advances change with the selected host font role");
    Require(bodyHit.has_value() && monoHit.has_value() && monoHit.value() < bodyHit.value(),
            "single-line native hit testing uses the same updated role as caret geometry");
    NativeTextInputState afterState{};
    Require(window.Host().DebugGetNativeTextInputState(afterState) && afterState.text == beforeState.text && afterState.caretIndex == beforeState.caretIndex &&
                afterState.selectionAnchorIndex == beforeState.selectionAnchorIndex && single->GetSelectionRange() == singleSelection,
            "font role changes preserve native text and the current selection");
    const auto monoMeasureRevision = single->GetMeasureRevision();
    single->SetFontRole(FontRole::Monospace);
    Require(single->GetMeasureRevision() == monoMeasureRevision, "setting the current font role is idempotent");
    single->SetFontRole(static_cast<FontRole>(255u));
    Require(single->GetFontRole() == FontRole::Monospace && single->GetMeasureRevision() == monoMeasureRevision,
            "invalid font roles leave rendering and measure state unchanged");

    single->SetSelectionRange(2u, 4u);
    Require(single->OnChar(window.Host(), L'Z', 0u), "font-role history fixture creates a replacement edit");
    single->SetFontRole(FontRole::BodyStrong);
    Require(single->OnKeyDown(window.Host(), 'Z', MK_CONTROL) && single->GetText() == L"iiiiiiiiiiii",
            "changing font role preserves the existing undo history");

    window.Host().SetFocusControl(multiline);
    multiline->SetSelectionRange(4u, 7u);
    DesiredSize bodySize{};
    RequireSucceeded(multiline->Measure({window.Host()}, {.maximumWidthDip = 120.0f}, bodySize), "measure multiline Body role");
    D2D1_RECT_F multilineBodyCaret{};
    Require(multiline->DebugGetCaretRect(window.Host(), 18u, multilineBodyCaret), "multiline Body role prepares wrapped caret geometry");
    TextFieldDebugMultilineState cachedBefore{};
    Require(multiline->DebugGetMultilineState(window.Host(), cachedBefore), "multiline layout cache is inspectable before role change");
    Require(cachedBefore.cachedLayoutPresent && ! cachedBefore.layoutDirty, "caret query has populated the multiline shaped-layout cache");
    const auto multilineMeasureRevision = multiline->GetMeasureRevision();
    multiline->SetFontRole(FontRole::Monospace);
    Require(multiline->GetMeasureRevision() != multilineMeasureRevision, "multiline font role invalidates intrinsic measurement");
    TextFieldDebugMultilineState invalidated{};
    Require(multiline->DebugGetMultilineState(window.Host(), invalidated) && (invalidated.cachedLayoutPresent != invalidated.layoutDirty),
            "multiline font role leaves either an empty dirty cache or a synchronously rebuilt clean cache");
    DesiredSize monoSize{};
    RequireSucceeded(multiline->Measure({window.Host()}, {.maximumWidthDip = 120.0f}, monoSize), "measure multiline Monospace role");
    D2D1_RECT_F multilineMonoCaret{};
    Require(multiline->DebugGetCaretRect(window.Host(), 18u, multilineMonoCaret), "multiline Monospace role prepares new wrapped caret geometry");
    Require(multilineMonoCaret.top > multilineBodyCaret.top + 4.0f && monoSize.sizeDip.height > bodySize.sizeDip.height,
            "multiline wrapping, measurement and caret placement all use the selected font role");
    Require(multiline->GetSelectionRange() == std::make_optional(std::pair<size_t, size_t>{4u, 7u}),
            "multiline font role change preserves its selected source range");
}

void TestNativeTextInputTextStoreMixedBiDiGeometryUsesTextViewport()
{
    using namespace DxUi;

    constexpr std::wstring_view mixedBiDiText = L"abc \x05D0\x05D1\x05D2 123";
    constexpr std::array<DirectWritePointerSpan, 3u> spans{
        DirectWritePointerSpan{0u, 1u}, DirectWritePointerSpan{5u, 6u}, DirectWritePointerSpan{mixedBiDiText.size() - 1u, mixedBiDiText.size()}};

    for (const FlowDirection flowDirection : {FlowDirection::LeftToRight, FlowDirection::RightToLeft})
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root = std::make_unique<Panel>();
        root->SetFlowDirection(flowDirection);
        auto* field = root->AddChild<TextField>(std::wstring(mixedBiDiText));
        field->SetBounds(D2D1::RectF(20.0f, 18.0f, 380.0f, 50.0f));

        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field);
        field->SetSelectionRange(4u, 7u);
        window.Host().SyncTextInput(field);

        Require(FindTextInputBridgeEdit(window.Hwnd()) == nullptr, "native text store mixed-BiDi geometry keeps the hidden bridge child absent");
        Require(window.Host().GetTextInputHwnd() == window.Hwnd(), "native text store mixed-BiDi geometry keeps input on the host hwnd");

        TextFieldDebugSingleLinePaintState paint{};
        Require(field->DebugGetSingleLinePaintState(window.Host(), paint), "native text store mixed-BiDi geometry exposes the text viewport");
        const RECT expectedScreenExt = DipRectToScreenRect(window, paint.textRect);

        std::array<DirectWritePointerProbe, 3u> probes{
            CreateDirectWritePointerProbeForTextSpan(
                window.Host(), mixedBiDiText, paint.textRect, flowDirection, spans[0].first, spans[0].second, "native text store mixed-BiDi first span probe"),
            CreateDirectWritePointerProbeForTextSpan(
                window.Host(), mixedBiDiText, paint.textRect, flowDirection, spans[1].first, spans[1].second, "native text store mixed-BiDi script span probe"),
            CreateDirectWritePointerProbeForTextSpan(window.Host(),
                                                     mixedBiDiText,
                                                     paint.textRect,
                                                     flowDirection,
                                                     spans[2].first,
                                                     spans[2].second,
                                                     "native text store mixed-BiDi trailing span probe")};

        NativeTextStoreTestSink sink;
        wil::com_ptr_nothrow<ITextStoreACP> store;
        store.attach(window.Host().DebugCreateNativeTextInputTextStoreForTest());
        Require(store != nullptr, "native text store mixed-BiDi geometry creates the text store");

        RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_LAYOUT_CHANGE), "native text store mixed-BiDi geometry accepts a sink");

        TsViewCookie activeView = 0u;
        RECT screenExt{};
        std::array<RECT, spans.size()> textExts{};
        std::array<BOOL, spans.size()> clipped{};
        std::array<LONG, spans.size()> pointAcps{};
        HRESULT callbackHr = E_UNEXPECTED;

        sink.onLockGranted = [&](DWORD /*lockFlags*/) noexcept
        {
            callbackHr = store->GetActiveView(&activeView);
            if (FAILED(callbackHr))
            {
                return callbackHr;
            }

            callbackHr = store->GetScreenExt(activeView, &screenExt);
            if (FAILED(callbackHr))
            {
                return callbackHr;
            }

            for (size_t index = 0u; index < spans.size(); ++index)
            {
                callbackHr = store->GetTextExt(
                    activeView, static_cast<LONG>(spans[index].first), static_cast<LONG>(spans[index].second), &textExts[index], &clipped[index]);
                if (FAILED(callbackHr))
                {
                    return callbackHr;
                }

                const POINT queryPoint = DipPointToScreenPoint(window, probes[index].pointDip);
                callbackHr             = store->GetACPFromPoint(activeView, &queryPoint, GXFPF_ROUND_NEAREST | GXFPF_NEAREST, &pointAcps[index]);
                if (FAILED(callbackHr))
                {
                    return callbackHr;
                }
            }

            return S_OK;
        };

        HRESULT sessionHr = E_UNEXPECTED;
        RequireSucceeded(store->RequestLock(TS_LF_READ, &sessionHr), "native text store mixed-BiDi geometry dispatches a read lock");
        RequireSucceeded(sessionHr, "native text store mixed-BiDi geometry lock callback succeeds");
        RequireSucceeded(callbackHr, "native text store mixed-BiDi geometry callback completed all queries");
        RequireRectNear(screenExt, expectedScreenExt, "native text store mixed-BiDi screen extent follows the visible text viewport");

        for (size_t index = 0u; index < spans.size(); ++index)
        {
            Require(clipped[index] == FALSE, "native text store mixed-BiDi text extent is not clipped");
            Require(textExts[index].right > textExts[index].left && textExts[index].bottom > textExts[index].top,
                    "native text store mixed-BiDi text extent has area");
            Require(pointAcps[index] == static_cast<LONG>(probes[index].expectedCaretIndex),
                    "native text store mixed-BiDi point maps to the DirectWrite logical ACP");
        }

        RequireSucceeded(store->UnadviseSink(&sink), "native text store mixed-BiDi geometry unadvises the sink");
    }
}

void TestNativeTextInputTextStoreMultilineTextExtUsesCaretLineGeometry()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"one\ntwo three\nfour");
    field->SetMultiline(true);
    field->SetBounds(D2D1::RectF(20.0f, 18.0f, 280.0f, 112.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    window.Host().SyncTextInput(field);

    D2D1_RECT_F expectedStartRect{};
    D2D1_RECT_F expectedEndRect{};
    Require(field->DebugGetCaretRect(window.Host(), 4u, expectedStartRect), "native text store multiline geometry can measure range start");
    Require(field->DebugGetCaretRect(window.Host(), 13u, expectedEndRect), "native text store multiline geometry can measure range end");
    const D2D1_RECT_F expectedDip = D2D1::RectF((std::min)(expectedStartRect.left, expectedEndRect.left),
                                                (std::min)(expectedStartRect.top, expectedEndRect.top),
                                                (std::max)(expectedStartRect.right, expectedEndRect.right),
                                                (std::max)(expectedStartRect.bottom, expectedEndRect.bottom));
    const RECT expectedScreen     = DipRectToScreenRect(window, expectedDip);

    NativeTextStoreTestSink sink;
    wil::com_ptr_nothrow<ITextStoreACP> store;
    store.attach(window.Host().DebugCreateNativeTextInputTextStoreForTest());
    Require(store != nullptr, "native text store multiline geometry creates the text store");

    RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_LAYOUT_CHANGE), "native text store multiline geometry accepts a sink");

    TsViewCookie activeView = 0u;
    RECT textExt{};
    BOOL textExtClipped = TRUE;
    HRESULT callbackHr  = E_UNEXPECTED;
    sink.onLockGranted  = [&](DWORD /*lockFlags*/) noexcept
    {
        callbackHr = store->GetActiveView(&activeView);
        if (FAILED(callbackHr))
        {
            return callbackHr;
        }

        callbackHr = store->GetTextExt(activeView, 4, 13, &textExt, &textExtClipped);
        return callbackHr;
    };

    HRESULT sessionHr = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READ, &sessionHr), "native text store multiline geometry dispatches a read lock");
    RequireSucceeded(sessionHr, "native text store multiline geometry lock callback succeeds");
    RequireSucceeded(callbackHr, "native text store multiline geometry GetTextExt succeeds");
    Require(textExtClipped == FALSE, "native text store multiline text extent is not clipped");
    RequireRectNear(textExt, expectedScreen, "native text store multiline text extent follows line-level caret geometry");

    RequireSucceeded(store->UnadviseSink(&sink), "native text store multiline geometry unadvises the sink");
}

void TestNativeTextInputTextStoreWrappedTextExtSpansVisualLineGeometry()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta gamma delta epsilon zeta");
    field->SetMultiline(true);
    field->SetBounds(D2D1::RectF(20.0f, 18.0f, 128.0f, 112.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    window.Host().SyncTextInput(field);

    D2D1_RECT_F firstCaretRect{};
    Require(field->DebugGetCaretRect(window.Host(), 0u, firstCaretRect), "native text store wrapped extent measures the first caret");

    std::optional<size_t> wrappedLineStart;
    D2D1_RECT_F previousLineCaretRect{};
    for (size_t index = 1u; index <= field->GetText().size(); ++index)
    {
        D2D1_RECT_F candidateRect{};
        Require(field->DebugGetCaretRect(window.Host(), index, candidateRect), "native text store wrapped extent measures candidate carets");
        if (candidateRect.top > firstCaretRect.top + 1.0f)
        {
            Require(index > 1u, "native text store wrapped extent found a non-empty first visual line");
            wrappedLineStart = index;
            Require(field->DebugGetCaretRect(window.Host(), index - 1u, previousLineCaretRect),
                    "native text store wrapped extent measures the previous visual-line caret");
            break;
        }
    }
    Require(wrappedLineStart.has_value(), "native text store wrapped extent found a caret on a wrapped visual line");

    const RECT expectedFirstLineScreen = DipRectToScreenRect(window,
                                                             D2D1::RectF((std::min)(firstCaretRect.left, previousLineCaretRect.left),
                                                                         (std::min)(firstCaretRect.top, previousLineCaretRect.top),
                                                                         (std::max)(firstCaretRect.right, previousLineCaretRect.right),
                                                                         (std::max)(firstCaretRect.bottom, previousLineCaretRect.bottom)));
    const LONG expectedMinimumWidth    = expectedFirstLineScreen.right - expectedFirstLineScreen.left;

    NativeTextStoreTestSink sink;
    wil::com_ptr_nothrow<ITextStoreACP> store;
    store.attach(window.Host().DebugCreateNativeTextInputTextStoreForTest());
    Require(store != nullptr, "native text store wrapped extent creates the text store");

    RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_LAYOUT_CHANGE), "native text store wrapped extent accepts a sink");

    TsViewCookie activeView = 0u;
    RECT textExt{};
    BOOL textExtClipped = TRUE;
    HRESULT callbackHr  = E_UNEXPECTED;
    sink.onLockGranted  = [&](DWORD /*lockFlags*/) noexcept
    {
        callbackHr = store->GetActiveView(&activeView);
        if (FAILED(callbackHr))
        {
            return callbackHr;
        }

        callbackHr = store->GetTextExt(activeView, 0, static_cast<LONG>(wrappedLineStart.value()), &textExt, &textExtClipped);
        return callbackHr;
    };

    HRESULT sessionHr = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READ, &sessionHr), "native text store wrapped extent dispatches a read lock");
    RequireSucceeded(sessionHr, "native text store wrapped extent lock callback succeeds");
    RequireSucceeded(callbackHr, "native text store wrapped extent GetTextExt succeeds");
    Require(textExtClipped == FALSE, "native text store wrapped extent is not clipped");
    Require(textExt.left <= expectedFirstLineScreen.left + 1, "native text store wrapped extent starts at the first visual-line caret");
    Require(textExt.right - textExt.left >= expectedMinimumWidth - 1, "native text store wrapped extent spans the selected first visual line");

    RequireSucceeded(store->UnadviseSink(&sink), "native text store wrapped extent unadvises the sink");
}

void TestNativeTextInputTextStoreMultilinePointMapsToLineCaretAcp()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"one\ntwo three\nfour");
    field->SetMultiline(true);
    field->SetBounds(D2D1::RectF(20.0f, 18.0f, 280.0f, 112.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    window.Host().SyncTextInput(field);

    D2D1_RECT_F caretRect{};
    Require(field->DebugGetCaretRect(window.Host(), 8u, caretRect), "native text store multiline point can measure the target caret");
    const POINT queryPoint = DipPointToScreenPoint(window, D2D1::Point2F(caretRect.left, (caretRect.top + caretRect.bottom) * 0.5f));

    NativeTextStoreTestSink sink;
    wil::com_ptr_nothrow<ITextStoreACP> store;
    store.attach(window.Host().DebugCreateNativeTextInputTextStoreForTest());
    Require(store != nullptr, "native text store multiline point creates the text store");

    RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_LAYOUT_CHANGE), "native text store multiline point accepts a sink");

    TsViewCookie activeView = 0u;
    LONG pointAcp           = -1;
    HRESULT callbackHr      = E_UNEXPECTED;
    sink.onLockGranted      = [&](DWORD /*lockFlags*/) noexcept
    {
        callbackHr = store->GetActiveView(&activeView);
        if (FAILED(callbackHr))
        {
            return callbackHr;
        }

        callbackHr = store->GetACPFromPoint(activeView, &queryPoint, GXFPF_ROUND_NEAREST | GXFPF_NEAREST, &pointAcp);
        return callbackHr;
    };

    HRESULT sessionHr = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READ, &sessionHr), "native text store multiline point dispatches a read lock");
    RequireSucceeded(sessionHr, "native text store multiline point lock callback succeeds");
    RequireSucceeded(callbackHr, "native text store multiline point GetACPFromPoint succeeds");
    Require(pointAcp == 8, "native text store multiline point maps to the line-level logical ACP");

    RequireSucceeded(store->UnadviseSink(&sink), "native text store multiline point unadvises the sink");
}

// W5.3: the text service asks "which character is at this screen point" about the field as shown, the same space its extents
// answer in. The centre of the extent of character k, handed back, must answer k under a translation and under a scale.
void TestNativeTextInputTextStorePointQueryFollowsRenderTransform()
{
    using namespace DxUi;

    // The third case: no transform, the field inside a ScrollPanel scrolled by 25 (the mapping of the extents includes the scroll).
    const D2D1_MATRIX_3X2_F transforms[] = {D2D1::Matrix3x2F::Translation(40.0f, 30.0f), D2D1::Matrix3x2F::Scale(0.5f, 0.5f), D2D1::Matrix3x2F::Identity()};
    const char* const names[]            = {"translated by (40, 30)", "scaled by 0.5 about its centre", "inside a ScrollPanel scrolled by 25"};
    for (size_t variant = 0u; variant < std::size(transforms); ++variant)
    {
        AttachedHostWindow window;
        static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
        window.Host().SetTextInputBackend(TextInputBackend::Native);

        auto root = std::make_unique<Panel>();
        TextField* field{};
        ScrollPanel* scroll{};
        if (variant == 2u)
        {
            scroll = root->AddChild<ScrollPanel>();
            scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 120.0f));
            scroll->SetContentHeight(600.0f);
            field = scroll->AddChild<TextField>(L"MWOHNK");
            field->SetBounds(D2D1::RectF(20.0f, 58.0f, 220.0f, 90.0f));
        }
        else
        {
            field = root->AddChild<TextField>(L"MWOHNK");
            field->SetBounds(D2D1::RectF(20.0f, 18.0f, 220.0f, 50.0f));
        }

        window.Host().SetRoot(std::move(root));
        if (scroll)
        {
            scroll->SetScrollOffset(25.0f);
            Require(scroll->GetScrollOffset() == 25.0f, "native text store scrolled point scrolls its panel");
        }
        window.Host().SetFocusControl(field);
        window.Host().SyncTextInput(field);
        if (variant != 2u)
            field->SetRenderTransform(transforms[variant]);

        NativeTextStoreTestSink sink;
        wil::com_ptr_nothrow<ITextStoreACP> store;
        store.attach(window.Host().DebugCreateNativeTextInputTextStoreForTest());
        Require(store != nullptr, "native text store transformed point creates the text store");
        RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_LAYOUT_CHANGE), "native text store transformed point accepts a sink");

        const LONG characters = static_cast<LONG>(field->GetText().size());
        std::vector<LONG> answers(static_cast<size_t>(characters), -1);
        std::vector<HRESULT> results(static_cast<size_t>(characters), E_UNEXPECTED);
        HRESULT callbackHr = E_UNEXPECTED;
        sink.onLockGranted = [&](DWORD /*lockFlags*/) noexcept
        {
            TsViewCookie activeView = 0u;
            callbackHr              = store->GetActiveView(&activeView);
            if (FAILED(callbackHr))
                return callbackHr;
            for (LONG k = 0; k < characters; ++k)
            {
                RECT extent{};
                BOOL clipped = FALSE;
                callbackHr   = store->GetTextExt(activeView, k, k + 1, &extent, &clipped);
                if (FAILED(callbackHr))
                    return callbackHr;
                const POINT centre{(extent.left + extent.right) / 2, (extent.top + extent.bottom) / 2};
                results[static_cast<size_t>(k)] = store->GetACPFromPoint(activeView, &centre, 0u, &answers[static_cast<size_t>(k)]);
            }
            return S_OK;
        };

        HRESULT sessionHr = E_UNEXPECTED;
        RequireSucceeded(store->RequestLock(TS_LF_READ, &sessionHr), "native text store transformed point dispatches a read lock");
        RequireSucceeded(sessionHr, "native text store transformed point lock callback succeeds");
        RequireSucceeded(callbackHr, "native text store transformed point measures every character");
        for (LONG k = 0; k < characters; ++k)
        {
            RequireSucceeded(results[static_cast<size_t>(k)], names[variant]);
            if (answers[static_cast<size_t>(k)] != k)
                std::cerr << "    [W5.3] " << names[variant] << ": the centre of character " << k << " answers " << answers[static_cast<size_t>(k)] << '\n';
            Require(answers[static_cast<size_t>(k)] == k, "native text store point query answers the character at its shown position under a render transform");
        }

        RequireSucceeded(store->UnadviseSink(&sink), "native text store transformed point unadvises the sink");
    }
}

void TestNativeTextInputTextStoreWrappedPointMapsToVisualLineCaretAcp()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta gamma delta epsilon");
    field->SetMultiline(true);
    field->SetBounds(D2D1::RectF(20.0f, 18.0f, 120.0f, 112.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    window.Host().SyncTextInput(field);

    D2D1_RECT_F firstRect{};
    Require(field->DebugGetCaretRect(window.Host(), 0u, firstRect), "native text store wrapped point can measure the first caret");

    std::optional<size_t> wrappedCaretIndex;
    D2D1_RECT_F wrappedCaretRect{};
    for (size_t index = 1u; index < field->GetText().size(); ++index)
    {
        D2D1_RECT_F candidateRect{};
        Require(field->DebugGetCaretRect(window.Host(), index, candidateRect), "native text store wrapped point can measure candidate carets");
        if (candidateRect.top > firstRect.top + 1.0f)
        {
            wrappedCaretIndex = index;
            wrappedCaretRect  = candidateRect;
            break;
        }
    }
    Require(wrappedCaretIndex.has_value(), "native text store wrapped point found a caret on a wrapped visual line");

    const POINT queryPoint = DipPointToScreenPoint(window, D2D1::Point2F(wrappedCaretRect.left, (wrappedCaretRect.top + wrappedCaretRect.bottom) * 0.5f));

    NativeTextStoreTestSink sink;
    wil::com_ptr_nothrow<ITextStoreACP> store;
    store.attach(window.Host().DebugCreateNativeTextInputTextStoreForTest());
    Require(store != nullptr, "native text store wrapped point creates the text store");

    RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_LAYOUT_CHANGE), "native text store wrapped point accepts a sink");

    TsViewCookie activeView = 0u;
    LONG pointAcp           = -1;
    HRESULT callbackHr      = E_UNEXPECTED;
    sink.onLockGranted      = [&](DWORD /*lockFlags*/) noexcept
    {
        callbackHr = store->GetActiveView(&activeView);
        if (FAILED(callbackHr))
        {
            return callbackHr;
        }

        callbackHr = store->GetACPFromPoint(activeView, &queryPoint, GXFPF_ROUND_NEAREST | GXFPF_NEAREST, &pointAcp);
        return callbackHr;
    };

    HRESULT sessionHr = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READ, &sessionHr), "native text store wrapped point dispatches a read lock");
    RequireSucceeded(sessionHr, "native text store wrapped point lock callback succeeds");
    RequireSucceeded(callbackHr, "native text store wrapped point GetACPFromPoint succeeds");
    Require(pointAcp == static_cast<LONG>(wrappedCaretIndex.value()), "native text store wrapped point maps to the visual-line logical ACP");

    RequireSucceeded(store->UnadviseSink(&sink), "native text store wrapped point unadvises the sink");
}

void TestNativeTextInputTextStoreReportsNoLayoutForEmptyBounds()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta");
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 32.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    window.Host().SyncTextInput(field);
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 0.0f, 0.0f));

    NativeTextStoreTestSink sink;
    wil::com_ptr_nothrow<ITextStoreACP> store;
    store.attach(window.Host().DebugCreateNativeTextInputTextStoreForTest());
    Require(store != nullptr, "native text store no-layout test creates a store");

    RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_TEXT_CHANGE | TS_AS_SEL_CHANGE | TS_AS_LAYOUT_CHANGE),
                     "native text store no-layout test advises a sink");

    HRESULT textExtHr   = E_UNEXPECTED;
    HRESULT screenExtHr = E_UNEXPECTED;
    HRESULT pointHr     = E_UNEXPECTED;
    sink.onLockGranted  = [&](DWORD /*lockFlags*/) noexcept
    {
        TsViewCookie activeView{};
        HRESULT callbackHr = store->GetActiveView(&activeView);
        if (FAILED(callbackHr))
        {
            return callbackHr;
        }

        RECT textExt{1, 2, 3, 4};
        BOOL textExtClipped = FALSE;
        textExtHr           = store->GetTextExt(activeView, 0, 5, &textExt, &textExtClipped);

        RECT screenExt{1, 2, 3, 4};
        screenExtHr = store->GetScreenExt(activeView, &screenExt);

        POINT queryPoint{0, 0};
        LONG pointAcp = -1;
        pointHr       = store->GetACPFromPoint(activeView, &queryPoint, 0u, &pointAcp);
        return S_OK;
    };

    HRESULT sessionHr = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READ, &sessionHr), "native text store no-layout read lock request dispatches to sink");
    RequireSucceeded(sessionHr, "native text store no-layout read lock callback succeeds");
    Require(textExtHr == TS_E_NOLAYOUT, "native text store reports no text layout for empty bounds");
    Require(screenExtHr == TS_E_NOLAYOUT, "native text store reports no screen layout for empty bounds");
    Require(pointHr == TS_E_NOLAYOUT, "native text store reports no point mapping for empty bounds");

    RequireSucceeded(store->UnadviseSink(&sink), "native text store no-layout test unadvises the sink");
}

void TestNativeTextInputTextStoreInsertAtSelectionMutatesRetainedTextWithoutEcho()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta");
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 32.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    field->SetSelectionRange(6u, 10u);
    window.Host().SyncTextInput(field);

    NativeTextStoreTestSink sink;
    wil::com_ptr_nothrow<ITextStoreACP> store;
    store.attach(window.Host().DebugCreateNativeTextInputTextStoreForTest());
    Require(store != nullptr, "native text store mutation test creates a store");

    RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_TEXT_CHANGE | TS_AS_SEL_CHANGE | TS_AS_LAYOUT_CHANGE),
                     "native text store mutation test advises a sink");

    LONG queryStart = -1;
    LONG queryEnd   = -1;
    TS_TEXTCHANGE queryChange{};
    LONG insertStart = -1;
    LONG insertEnd   = -1;
    TS_TEXTCHANGE change{};
    HRESULT callbackHr = E_UNEXPECTED;
    sink.onLockGranted = [&](DWORD /*lockFlags*/) noexcept
    {
        callbackHr = store->InsertTextAtSelection(TS_IAS_QUERYONLY, L"delta", 5u, &queryStart, &queryEnd, &queryChange);
        if (FAILED(callbackHr))
        {
            return callbackHr;
        }

        callbackHr = store->InsertTextAtSelection(0u, L"gamma", 5u, &insertStart, &insertEnd, &change);
        return callbackHr;
    };

    HRESULT sessionHr = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READWRITE, &sessionHr), "native text store read-write lock request dispatches to sink");
    RequireSucceeded(sessionHr, "native text store read-write lock callback succeeds");
    RequireSucceeded(callbackHr, "native text store insert-at-selection succeeds");

    NativeTextInputState state;
    Require(field->GetText() == L"alpha gamma", "native text store mutation updates retained TextField text");
    Require(window.Host().TryReadNativeTextInputState(field, state), "native text store mutation syncs native session state");
    Require(state.text == field->GetText() && state.caretIndex == 11u && ! state.selectionAnchorIndex.has_value(),
            "native text store mutation collapses native selection after inserted text");
    Require(queryStart == 6 && queryEnd == 11, "native text store query-only insert returns projected inserted ACP bounds");
    Require(queryChange.acpStart == 6 && queryChange.acpOldEnd == 10 && queryChange.acpNewEnd == 11,
            "native text store query-only insert reports the projected TS_TEXTCHANGE span");
    Require(insertStart == 6 && insertEnd == 11, "native text store insert-at-selection returns inserted ACP bounds");
    Require(change.acpStart == 6 && change.acpOldEnd == 10 && change.acpNewEnd == 11, "native text store reports the TS_TEXTCHANGE span");
    Require(sink.textChangeCount == 0u && sink.selectionChangeCount == 0u && sink.layoutChangeCount == 0u,
            "native text store does not echo its own TSF edits back through sink notifications");

    RequireSucceeded(store->UnadviseSink(&sink), "native text store mutation test unadvises the sink");
}

void TestNativeTextInputTextStoreEmojiRangeUsesLogicalUtf16Acp()
{
    using namespace DxUi;

    const std::wstring emojiTextElement = MakeWomanTechnologistTextElement();
    const std::wstring replacement      = MakeUsFlagTextElement();
    const std::wstring originalText     = std::wstring(L"A") + emojiTextElement + L"Z";
    const size_t emojiStart             = 1u;
    const size_t emojiEnd               = emojiStart + emojiTextElement.size();
    const size_t replacementEnd         = emojiStart + replacement.size();

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(originalText);
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 32.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    field->SetSelectionRange(0u, 0u);
    window.Host().SyncTextInput(field);

    NativeTextStoreTestSink sink;
    wil::com_ptr_nothrow<ITextStoreACP> store;
    store.attach(window.Host().DebugCreateNativeTextInputTextStoreForTest());
    Require(store != nullptr, "native text store emoji range test creates a store");

    RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_TEXT_CHANGE | TS_AS_SEL_CHANGE | TS_AS_LAYOUT_CHANGE),
                     "native text store emoji range test advises a sink");

    LONG endAcp = -1;
    std::wstring readText;
    ULONG fetchedChars = 0u;
    TS_SELECTION_ACP emojiSelectionAfterSet{};
    ULONG fetchedSelection = 0u;
    LONG insertStart       = -1;
    LONG insertEnd         = -1;
    TS_TEXTCHANGE change{};
    HRESULT callbackHr = E_UNEXPECTED;
    sink.onLockGranted = [&](DWORD /*lockFlags*/) noexcept
    {
        callbackHr = store->GetEndACP(&endAcp);
        if (FAILED(callbackHr))
        {
            return callbackHr;
        }

        wchar_t buffer[32]{};
        TS_RUNINFO runInfo{};
        ULONG fetchedRuns = 0u;
        LONG nextAcp      = -1;
        callbackHr        = store->GetText(0, -1, buffer, static_cast<ULONG>(std::size(buffer)), &fetchedChars, &runInfo, 1u, &fetchedRuns, &nextAcp);
        if (FAILED(callbackHr))
        {
            return callbackHr;
        }
        readText.assign(buffer, fetchedChars);

        TS_SELECTION_ACP emojiSelection{};
        emojiSelection.acpStart           = static_cast<LONG>(emojiStart);
        emojiSelection.acpEnd             = static_cast<LONG>(emojiEnd);
        emojiSelection.style.ase          = TS_AE_END;
        emojiSelection.style.fInterimChar = FALSE;
        callbackHr                        = store->SetSelection(1u, &emojiSelection);
        if (FAILED(callbackHr))
        {
            return callbackHr;
        }

        callbackHr = store->GetSelection(TS_DEFAULT_SELECTION, 1u, &emojiSelectionAfterSet, &fetchedSelection);
        if (FAILED(callbackHr))
        {
            return callbackHr;
        }

        callbackHr = store->InsertTextAtSelection(0u, replacement.data(), static_cast<ULONG>(replacement.size()), &insertStart, &insertEnd, &change);
        return callbackHr;
    };

    HRESULT sessionHr = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READWRITE, &sessionHr), "native text store emoji range read-write lock dispatches to sink");
    RequireSucceeded(sessionHr, "native text store emoji range callback succeeds");
    RequireSucceeded(callbackHr, "native text store emoji range replacement succeeds");

    const std::wstring expectedText = std::wstring(L"A") + replacement + L"Z";
    NativeTextInputState state;
    Require(endAcp == static_cast<LONG>(originalText.size()), "native text store emoji range reports logical UTF-16 end ACP");
    Require(readText == originalText && fetchedChars == originalText.size(), "native text store emoji range returns logical UTF-16 text");
    Require(fetchedSelection == 1u && emojiSelectionAfterSet.acpStart == static_cast<LONG>(emojiStart) &&
                emojiSelectionAfterSet.acpEnd == static_cast<LONG>(emojiEnd),
            "native text store emoji range selects the full emoji text element by ACP");
    Require(field->GetText() == expectedText, "native text store emoji range replacement updates retained TextField text");
    Require(window.Host().TryReadNativeTextInputState(field, state), "native text store emoji range replacement syncs native session state");
    Require(state.text == expectedText && state.caretIndex == replacementEnd && ! state.selectionAnchorIndex.has_value(),
            "native text store emoji range replacement collapses native selection after the inserted emoji");
    Require(insertStart == static_cast<LONG>(emojiStart) && insertEnd == static_cast<LONG>(replacementEnd),
            "native text store emoji range replacement returns inserted ACP bounds");
    Require(change.acpStart == static_cast<LONG>(emojiStart) && change.acpOldEnd == static_cast<LONG>(emojiEnd) &&
                change.acpNewEnd == static_cast<LONG>(replacementEnd),
            "native text store emoji range replacement reports logical UTF-16 TS_TEXTCHANGE bounds");
    Require(sink.textChangeCount == 0u && sink.selectionChangeCount == 0u && sink.layoutChangeCount == 0u,
            "native text store emoji replacement does not echo TSF-originated edits to its sink");

    RequireSucceeded(store->UnadviseSink(&sink), "native text store emoji range test unadvises the sink");
}

void TestNativeTextInputTextStoreSetTextReplacesRangeWithoutEcho()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta");
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 32.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    field->SetSelectionRange(6u, 10u);
    window.Host().SyncTextInput(field);

    NativeTextStoreTestSink sink;
    wil::com_ptr_nothrow<ITextStoreACP> store;
    store.attach(window.Host().DebugCreateNativeTextInputTextStoreForTest());
    Require(store != nullptr, "native text store creates a store for SetText replacement");

    RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_TEXT_CHANGE | TS_AS_SEL_CHANGE | TS_AS_LAYOUT_CHANGE),
                     "native text store SetText test advises a sink");

    TS_TEXTCHANGE change{};
    TS_SELECTION_ACP selectionAfter{};
    ULONG fetchedSelection = 0u;
    HRESULT callbackHr     = E_UNEXPECTED;
    sink.onLockGranted     = [&](DWORD /*lockFlags*/) noexcept
    {
        callbackHr = store->SetText(0u, 6, 10, L"delta", 5u, &change);
        if (FAILED(callbackHr))
        {
            return callbackHr;
        }

        return store->GetSelection(TS_DEFAULT_SELECTION, 1u, &selectionAfter, &fetchedSelection);
    };

    HRESULT sessionHr = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READWRITE, &sessionHr), "native text store SetText read-write lock dispatches to sink");
    RequireSucceeded(sessionHr, "native text store SetText callback succeeds");
    RequireSucceeded(callbackHr, "native text store SetText mutation succeeds");

    NativeTextInputState state;
    Require(field->GetText() == L"alpha delta", "native text store SetText updates retained TextField text");
    Require(! field->GetSelectionRange().has_value(), "native text store SetText collapses retained TextField selection");
    Require(window.Host().TryReadNativeTextInputState(field, state), "native text store SetText syncs native session state");
    Require(state.text == field->GetText() && state.caretIndex == 11u && ! state.selectionAnchorIndex.has_value(),
            "native text store SetText collapses native selection after replacement");
    Require(fetchedSelection == 1u && selectionAfter.acpStart == 11 && selectionAfter.acpEnd == 11,
            "native text store SetText exposes the collapsed post-replacement selection");
    Require(change.acpStart == 6 && change.acpOldEnd == 10 && change.acpNewEnd == 11, "native text store SetText reports the replacement TS_TEXTCHANGE span");
    Require(sink.textChangeCount == 0u && sink.selectionChangeCount == 0u && sink.layoutChangeCount == 0u,
            "native text store SetText does not echo its own TSF edit back through sink notifications");

    RequireSucceeded(store->UnadviseSink(&sink), "native text store SetText test unadvises the sink");
}

void TestNativeTextInputTextStoreCallbackInvalidation()
{
    using namespace DxUi;
    Require(DxUiFailureTests::ExpectFatalChild(L"native-text-store-field-callback"), "text field callback failure is fatal in its child");
    Require(DxUiFailureTests::ExpectFatalChild(L"native-text-store-combo-callback"), "combo callback failure is fatal in its child");
    for (const bool editableCombo : {false, true})
    {
        // Checked reentry: destroy, change focus or replace text during the callback.
        // Unexpected throws use the separate no-activation child fixture below.
        for (unsigned scenario = 0; scenario != 3; ++scenario)
        {
            AttachedHostWindow window;
            static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
            window.Host().SetTextInputBackend(TextInputBackend::Native);
            auto root        = std::make_unique<Panel>();
            TextField* field = nullptr;
            ComboBox* combo  = nullptr;
            Control* control = nullptr;
            if (editableCombo)
            {
                combo = root->AddChild<ComboBox>();
                combo->SetEditable(true);
                combo->SetText(L"before");
                control = combo;
            }
            else
                control = field = root->AddChild<TextField>(L"before");
            control->SetBounds(D2D1::RectF(0, 0, 260, 48));
            window.Host().SetRoot(std::move(root));
            window.Host().SetFocusControl(control);
            window.Host().SyncTextInput(control);
            NativeTextStoreTestSink sink;
            wil::com_ptr_nothrow<ITextStoreACP> store;
            store.attach(window.Host().DebugCreateNativeTextInputTextStoreForTest());
            Require(store != nullptr, "callback invalidation fixture creates text store");
            unsigned calls        = 0;
            bool snapshotSurvived = false;
            const auto changed    = [&](std::wstring_view text)
            {
                ++calls;
                if (scenario == 0)
                    window.Host().SetRoot(std::make_unique<Panel>());
                else if (scenario == 1)
                    window.Host().SetFocusControl(nullptr);
                else if (scenario == 2)
                {
                    if (combo)
                    {
                        combo->SetText(L"external");
                        combo->SetEditableSelectionRange(1, 3);
                    }
                    else
                    {
                        field->SetText(L"external");
                        field->SetSelectionRange(1, 3);
                    }
                }
                snapshotSurvived = text == L"after";
            };
            if (combo)
                combo->SetOnTextChanged(changed);
            else
                field->SetOnTextChanged(changed);
            RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_TEXT_CHANGE | TS_AS_SEL_CHANGE | TS_AS_LAYOUT_CHANGE),
                             "callback invalidation advises sink");
            sink.onLockGranted = [&](DWORD) noexcept
            {
                TS_TEXTCHANGE change{};
                return store->SetText(0, 0, 6, L"after", 5, &change);
            };
            HRESULT session = S_OK;
            RequireSucceeded(store->RequestLock(TS_LF_READWRITE, &session), "invalidated callback lock returns normally");
            Require(FAILED(session) && calls == 1, "invalidated callback rejects stale continuation without repeat notification");
            Require(snapshotSurvived, "callback retains text argument even when control is destroyed or changed");
            Require(sink.textChangeCount == 0 && sink.selectionChangeCount == 0 && sink.layoutChangeCount == 0,
                    "TSF-originated SetText does not echo notifications before the invalidated continuation is rejected");
            if (scenario == 2)
            {
                NotifyTextStoreChanged(store.get());
                Require(sink.textChangeCount == 1 && sink.selectionChangeCount == 1 && sink.layoutChangeCount == 1,
                        "callback replacement is reported once as an external edit after the failed lock has unwound");
                Require(sink.lastTextChange.acpStart == 0 && sink.lastTextChange.acpOldEnd == 6 && sink.lastTextChange.acpNewEnd == 8,
                        "out-of-lock external notification describes the callback's newer document");
            }
            Require(sink.editTransactionStartCount == 1 && sink.editTransactionEndCount == 1 && sink.editTransactionDepth == 0,
                    "callback failure still balances text-store edit transaction");
            if (scenario == 0)
                Require(window.Host().GetRoot()->GetLogicalChildCount() == 0, "callback replacement tree survives");
            else if (scenario == 1)
                Require(window.Host().GetFocusControl() == nullptr, "callback focus loss is preserved");
            else if (scenario == 2)
            {
                Require((combo ? combo->GetText() : field->GetText()) == L"external", "newer callback text survives");
                const auto selection = combo ? combo->GetEditableSelectionRange() : field->GetSelectionRange();
                Require(selection == std::optional(std::pair<size_t, size_t>{1, 3}), "newer callback selection survives");
            }
            RequireSucceeded(store->UnadviseSink(&sink), "callback invalidation releases sink");
        }
    }
}

void TestNativeTextInputTextStoreExternalRetainedChangesNotifySink()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta");
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 32.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    field->SetSelectionRange(0u, 5u);
    window.Host().SyncTextInput(field);

    NativeTextStoreTestSink sink;
    wil::com_ptr_nothrow<ITextStoreACP> store;
    store.attach(window.Host().DebugCreateNativeTextInputTextStoreForTest());
    Require(store != nullptr, "native text store creates a store for external retained-change notification");

    RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_TEXT_CHANGE | TS_AS_SEL_CHANGE | TS_AS_LAYOUT_CHANGE),
                     "native text store external-change test advises a sink");

    sink.onLockGranted = [](DWORD /*lockFlags*/) noexcept { return S_OK; };
    HRESULT sessionHr  = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READ, &sessionHr), "native text store external-change baseline lock dispatches to sink");
    RequireSucceeded(sessionHr, "native text store external-change baseline lock succeeds");
    Require(sink.textChangeCount == 0u && sink.selectionChangeCount == 0u && sink.layoutChangeCount == 0u,
            "native text store baseline lock does not fabricate external changes");

    field->SetTextAndNotify(L"alpha gamma");
    field->SetSelectionRange(6u, 11u);
    window.Host().SyncTextInput(field);
    NotifyTextStoreChanged(store.get());
    sessionHr = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READ, &sessionHr), "native text store observes an external retained text change");
    RequireSucceeded(sessionHr, "native text store external retained text lock succeeds");
    Require(sink.textChangeCount == 1u && sink.selectionChangeCount == 1u && sink.layoutChangeCount == 1u,
            "native text store notifies text, selection, and layout sinks after external retained text change");
    Require(sink.lastTextChange.acpStart == 6 && sink.lastTextChange.acpOldEnd == 9 && sink.lastTextChange.acpNewEnd == 10,
            "native text store external retained text change reports only the changed middle: alpha beta to alpha gamma replaces bet with gamm at 6");

    const uint32_t textChangesAfterText      = sink.textChangeCount;
    const uint32_t selectionChangesAfterText = sink.selectionChangeCount;
    const uint32_t layoutChangesAfterText    = sink.layoutChangeCount;
    field->SetSelectionRange(0u, 5u);
    window.Host().SyncTextInput(field);
    NotifyTextStoreChanged(store.get());
    sessionHr = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READ, &sessionHr), "native text store observes an external retained selection change");
    RequireSucceeded(sessionHr, "native text store external retained selection lock succeeds");
    Require(sink.textChangeCount == textChangesAfterText && sink.selectionChangeCount == selectionChangesAfterText + 1u &&
                sink.layoutChangeCount == layoutChangesAfterText + 1u,
            "native text store notifies selection and layout sinks after external retained selection change");

    const uint32_t textChangesAfterSelection      = sink.textChangeCount;
    const uint32_t selectionChangesAfterSelection = sink.selectionChangeCount;
    const uint32_t layoutChangesAfterSelection    = sink.layoutChangeCount;
    field->SetBounds(D2D1::RectF(8.0f, 4.0f, 280.0f, 44.0f));
    window.Host().SyncTextInput(field);
    NotifyTextStoreChanged(store.get());
    sessionHr = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READ, &sessionHr), "native text store observes an external retained layout change");
    RequireSucceeded(sessionHr, "native text store external retained layout lock succeeds");
    Require(sink.textChangeCount == textChangesAfterSelection && sink.selectionChangeCount == selectionChangesAfterSelection &&
                sink.layoutChangeCount == layoutChangesAfterSelection + 1u,
            "native text store notifies only the layout sink after external retained layout change");

    window.Host().DebugSetTextStoreLayoutObserverForTest(store.get());
    auto layoutBefore = sink.layoutChangeCount;
    field->SetBounds(D2D1::RectF(9.0f, 5.0f, 282.0f, 46.0f));
    Require(sink.layoutChangeCount > layoutBefore, "retained bounds changes notify the active text store layout sink");
    layoutBefore = sink.layoutChangeCount;
    field->SetFontRole(FontRole::Title);
    Require(sink.layoutChangeCount > layoutBefore, "text typography changes notify the active text store layout sink");
    layoutBefore = sink.layoutChangeCount;
    bool handled = false;
    window.Host().HandleMessage(window.Hwnd(), WM_MOVE, 0u, 0, handled);
    Require(sink.layoutChangeCount > layoutBefore, "window moves notify the active text store layout sink");
    window.Host().DebugSetTextStoreLayoutObserverForTest(nullptr);
    HRESULT layoutUnadviseResult = E_UNEXPECTED;
    bool layoutCallbackCompleted = false;
    sink.onLayoutChange          = [&](TsLayoutCode, TsViewCookie) noexcept
    {
        layoutUnadviseResult = store->UnadviseSink(&sink);
        store.reset();
        layoutCallbackCompleted = true;
        return S_OK;
    };
    NotifyTextStoreLayoutChanged(store.get());
    Require(layoutCallbackCompleted && SUCCEEDED(layoutUnadviseResult) && ! store,
            "prepared-layout notification retains its sink and store while the callback unadvises and releases both");
}

void TestNativeTextInputDeferredStoreWorkRejectsRetiredSessionCookie()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);
    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"cookie");
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 36.0f));
    window.Host().SetRoot(std::move(root));
    bool activated                 = false;
    bool oldWorkPosted             = false;
    bool retired                   = false;
    bool replacementActive         = false;
    bool replacementWorkPosted     = false;
    bool staleMessageHandled       = false;
    bool staleMessagePreservedWork = false;
    bool currentMessageHandled     = false;
    bool currentMessageDrainedWork = false;
    const auto run                 = [&]
    {
        activated = oldWorkPosted = retired = replacementActive = replacementWorkPosted = false;
        staleMessageHandled = staleMessagePreservedWork = currentMessageHandled = currentMessageDrainedWork = false;
        window.Host().SetFocusControl(nullptr);
        window.Host().SetFocusControl(field);
        activated = window.Host().DebugHasActiveNativeTextInputTsfDocument();
        if (! activated)
            return;

        const UINT_PTR retiredCookie = window.Host().DebugGetNativeTextStoreDispatchCookieForTest();
        oldWorkPosted                = window.Host().DebugPostActiveNativeTextStoreWorkForTest() && window.Host().DebugHasPostedNativeTextStoreWorkForTest();
        window.Host().SetFocusControl(nullptr);
        retired = ! window.Host().DebugHasPostedNativeTextStoreWorkForTest() && window.Host().DebugGetNativeTextStoreDispatchCookieForTest() != retiredCookie;
        window.Host().SetFocusControl(field);
        replacementActive = window.Host().DebugHasActiveNativeTextInputTsfDocument();
        if (! replacementActive)
            return;
        const UINT_PTR currentCookie = window.Host().DebugGetNativeTextStoreDispatchCookieForTest();
        replacementWorkPosted        = currentCookie != retiredCookie && window.Host().DebugPostActiveNativeTextStoreWorkForTest() &&
                                       window.Host().DebugHasPostedNativeTextStoreWorkForTest();

        const auto message = WndMsg::NativeTextStoreDeferredWork();
        if (! message)
            return;
        bool handled = false;
        static_cast<void>(window.Host().HandleMessage(window.Hwnd(), message.value, static_cast<WPARAM>(retiredCookie), 0, handled));
        staleMessageHandled       = handled;
        staleMessagePreservedWork = window.Host().DebugHasPostedNativeTextStoreWorkForTest();
        handled                   = false;
        static_cast<void>(window.Host().HandleMessage(window.Hwnd(), message.value, static_cast<WPARAM>(currentCookie), 0, handled));
        currentMessageHandled     = handled;
        currentMessageDrainedWork = ! window.Host().DebugHasPostedNativeTextStoreWorkForTest();
        window.PumpMessages(); // Consume the actual queued PostMessage records; the retired one must stay inert.
    };
    if (! ForegroundHeldOrSkip(RunWhileForegroundHeld(window, run), "native TSF cookie generation assertions"))
        return;

    Require(activated && oldWorkPosted, "cookie test activates the production TSF text store and posts work through its host cookie");
    Require(retired, "deactivation retires queued work from the old text-store session");
    Require(replacementActive && replacementWorkPosted, "replacement session queues deferred work under a fresh cookie");
    Require(staleMessageHandled && staleMessagePreservedWork, "a late message from the retired session cannot consume replacement-session work");
    Require(currentMessageHandled && currentMessageDrainedWork, "the current session cookie drains its own posted work");
}

void TestNativeTextInputTextStoreExternalChangeNotificationHandlesSinkRequestedLock()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta");
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 32.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    field->SetSelectionRange(0u, 5u);
    window.Host().SyncTextInput(field);

    NativeTextStoreTestSink sink;
    wil::com_ptr_nothrow<ITextStoreACP> store;
    store.attach(window.Host().DebugCreateNativeTextInputTextStoreForTest());
    Require(store != nullptr, "native text store creates a store for reentrant external-change notification");

    RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_TEXT_CHANGE | TS_AS_SEL_CHANGE | TS_AS_LAYOUT_CHANGE),
                     "native text store reentrant external-change test advises a sink");

    sink.onLockGranted = [](DWORD /*lockFlags*/) noexcept { return S_OK; };
    HRESULT sessionHr  = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READ, &sessionHr), "native text store reentrant external-change baseline lock dispatches to sink");
    RequireSucceeded(sessionHr, "native text store reentrant external-change baseline lock succeeds");
    Require(sink.textChangeCount == 0u && sink.selectionChangeCount == 0u && sink.layoutChangeCount == 0u,
            "native text store reentrant external-change baseline lock does not fabricate notifications");

    bool requestedNestedLock = false;
    HRESULT innerRequestHr   = E_UNEXPECTED;
    HRESULT innerSessionHr   = E_UNEXPECTED;
    sink.onTextChange        = [&](const TS_TEXTCHANGE* /*change*/) noexcept
    {
        if (! requestedNestedLock)
        {
            requestedNestedLock = true;
            innerRequestHr      = store->RequestLock(TS_LF_READ, &innerSessionHr);
        }
        return S_OK;
    };

    field->SetTextAndNotify(L"alpha gamma");
    field->SetSelectionRange(6u, 11u);
    window.Host().SyncTextInput(field);
    NotifyTextStoreChanged(store.get());

    sessionHr = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READ, &sessionHr), "native text store observes a reentrant external retained text change");
    RequireSucceeded(sessionHr, "native text store reentrant external retained text lock succeeds");
    Require(requestedNestedLock, "native text store sink requested a nested lock from the external text-change notification");
    RequireSucceeded(innerRequestHr, "native text store accepts a nested sink-requested read lock during external notification");
    RequireSucceeded(innerSessionHr, "native text store nested sink-requested read lock succeeds during external notification");
    Require(sink.textChangeCount == 1u && sink.selectionChangeCount == 1u && sink.layoutChangeCount == 1u,
            "native text store emits each external retained-change notification once when the sink requests a lock");
    Require(sink.lastTextChange.acpStart == 6 && sink.lastTextChange.acpOldEnd == 9 && sink.lastTextChange.acpNewEnd == 10,
            "native text store reentrant external retained text change reports only the changed middle: alpha beta to alpha gamma replaces bet with gamm at 6");

    RequireSucceeded(store->UnadviseSink(&sink), "native text store reentrant external-change test unadvises the sink");
}

void TestNativeTextInputTextStoreRepeatedEmojiExternalChangesStayBounded()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"seed");
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 32.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    field->SetSelectionRange(field->GetText().size(), field->GetText().size());
    window.Host().SyncTextInput(field);

    NativeTextStoreTestSink sink;
    wil::com_ptr_nothrow<ITextStoreACP> store;
    store.attach(window.Host().DebugCreateNativeTextInputTextStoreForTest());
    Require(store != nullptr, "native text store creates a store for repeated emoji external-change soak");

    RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_TEXT_CHANGE | TS_AS_SEL_CHANGE | TS_AS_LAYOUT_CHANGE),
                     "native text store repeated emoji external-change soak advises a sink");

    sink.onLockGranted = [](DWORD /*lockFlags*/) noexcept { return S_OK; };
    HRESULT sessionHr  = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READ, &sessionHr), "native text store repeated emoji soak captures the baseline state");
    RequireSucceeded(sessionHr, "native text store repeated emoji soak baseline lock succeeds");
    Require(sink.textChangeCount == 0u && sink.selectionChangeCount == 0u && sink.layoutChangeCount == 0u,
            "native text store repeated emoji soak baseline does not fabricate notifications");

    uint32_t nestedLockCount = 0u;
    HRESULT innerRequestHr   = S_OK;
    HRESULT innerSessionHr   = S_OK;
    sink.onTextChange        = [&](const TS_TEXTCHANGE* /*change*/) noexcept
    {
        ++nestedLockCount;
        innerSessionHr = E_UNEXPECTED;
        innerRequestHr = store->RequestLock(TS_LF_READ, &innerSessionHr);
        return S_OK;
    };

    const std::wstring emojiChanges[] = {MakeGrinningFaceTextElement(),
                                         MakeWomanTechnologistTextElement(),
                                         MakeRainbowFlagTextElement(),
                                         MakeThumbsUpMediumSkinToneTextElement(),
                                         MakeHeartVariationTextElement()};
    std::wstring previousText(field->GetText());
    uint32_t expectedChangeCount = 0u;
    wchar_t suffix               = L'A';
    for (const std::wstring& emoji : emojiChanges)
    {
        std::wstring nextText = L"prefix ";
        nextText.append(emoji);
        nextText.append(L" suffix ");
        nextText.push_back(suffix);
        ++suffix;

        field->SetTextAndNotify(nextText);
        field->SetSelectionRange(nextText.size(), nextText.size());
        window.Host().SyncTextInput(field);
        NotifyTextStoreChanged(store.get());

        sessionHr = E_UNEXPECTED;
        RequireSucceeded(store->RequestLock(TS_LF_READ, &sessionHr), "native text store repeated emoji soak observes the external change");
        RequireSucceeded(sessionHr, "native text store repeated emoji soak external-change lock succeeds");
        RequireSucceeded(innerRequestHr, "native text store repeated emoji soak nested sink-requested lock is accepted");
        RequireSucceeded(innerSessionHr, "native text store repeated emoji soak nested sink-requested lock succeeds");

        ++expectedChangeCount;
        Require(nestedLockCount == expectedChangeCount, "native text store repeated emoji soak grants one nested lock per text change");
        Require(sink.textChangeCount == expectedChangeCount && sink.selectionChangeCount == expectedChangeCount &&
                    sink.layoutChangeCount == expectedChangeCount,
                "native text store repeated emoji soak emits each notification family once per external change");
        const TS_TEXTCHANGE expectedChange = ComputeTextStoreTextChange(previousText, nextText);
        Require(sink.lastTextChange.acpStart == expectedChange.acpStart && sink.lastTextChange.acpOldEnd == expectedChange.acpOldEnd &&
                    sink.lastTextChange.acpNewEnd == expectedChange.acpNewEnd,
                "native text store repeated emoji soak reports the changed middle without the common prefix and suffix");

        previousText = std::move(nextText);
    }

    sessionHr = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READ, &sessionHr), "native text store repeated emoji soak accepts a final no-change lock");
    RequireSucceeded(sessionHr, "native text store repeated emoji soak final no-change lock succeeds");
    Require(sink.textChangeCount == expectedChangeCount && sink.selectionChangeCount == expectedChangeCount && sink.layoutChangeCount == expectedChangeCount &&
                nestedLockCount == expectedChangeCount,
            "native text store repeated emoji soak does not emit extra notifications after the final no-change lock");

    RequireSucceeded(store->UnadviseSink(&sink), "native text store repeated emoji external-change soak unadvises the sink");
}

void TestNativeTextInputTextStoreUnadviseRequiresAdvisedSink()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta");
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 32.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    window.Host().SyncTextInput(field);

    NativeTextStoreTestSink advisedSink;
    NativeTextStoreTestSink unrelatedSink;
    wil::com_ptr_nothrow<ITextStoreACP> store;
    store.attach(window.Host().DebugCreateNativeTextInputTextStoreForTest());
    Require(store != nullptr, "native text store creates a store for UnadviseSink identity validation");

    RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &advisedSink, TS_AS_TEXT_CHANGE | TS_AS_SEL_CHANGE | TS_AS_LAYOUT_CHANGE),
                     "native text store UnadviseSink test advises the primary sink");
    Require(FAILED(store->UnadviseSink(&unrelatedSink)), "native text store rejects UnadviseSink for an unrelated sink");

    advisedSink.onLockGranted = [](DWORD /*lockFlags*/) noexcept { return S_OK; };
    field->SetTextAndNotify(L"alpha gamma");
    window.Host().SyncTextInput(field);
    NotifyTextStoreChanged(store.get());

    HRESULT sessionHr = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READ, &sessionHr), "native text store mismatched UnadviseSink keeps the advised sink connected");
    RequireSucceeded(sessionHr, "native text store mismatched UnadviseSink follow-up lock succeeds");
    Require(advisedSink.textChangeCount == 1u && unrelatedSink.textChangeCount == 0u,
            "native text store sends notifications only to the still-advised sink after mismatched UnadviseSink");

    RequireSucceeded(store->UnadviseSink(&advisedSink), "native text store UnadviseSink accepts the advised sink");
}

// CR-22 of the 10 October review: ITextStoreACP::AdviseSink lets the advised sink advise again to change its mask and
// refuses another sink with CONNECT_E_ADVISELIMIT. The store answered E_FAIL to both.
void TestNativeTextInputTextStoreReAdviseChangesTheSinksMask()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta");
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 32.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    window.Host().SyncTextInput(field);

    NativeTextStoreTestSink advisedSink;
    NativeTextStoreTestSink otherSink;
    wil::com_ptr_nothrow<ITextStoreACP> store;
    store.attach(window.Host().DebugCreateNativeTextInputTextStoreForTest());
    Require(store != nullptr, "native text store creates a store for re-advising");

    RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &advisedSink, TS_AS_TEXT_CHANGE | TS_AS_SEL_CHANGE | TS_AS_LAYOUT_CHANGE),
                     "native text store advises the first sink");
    Require(store->AdviseSink(__uuidof(ITextStoreACPSink), &otherSink, TS_AS_TEXT_CHANGE) == CONNECT_E_ADVISELIMIT,
            "native text store refuses a second sink with CONNECT_E_ADVISELIMIT");
    RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &advisedSink, TS_AS_SEL_CHANGE),
                     "native text store lets the advised sink advise again with a new mask");

    advisedSink.onLockGranted = [](DWORD /*lockFlags*/) noexcept { return S_OK; };
    field->SetTextAndNotify(L"alpha gamma");
    window.Host().SyncTextInput(field);
    NotifyTextStoreChanged(store.get());

    HRESULT sessionHr = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READ, &sessionHr), "native text store re-advised sink takes a lock");
    RequireSucceeded(sessionHr, "native text store re-advised lock succeeds");
    Require(advisedSink.textChangeCount == 0u && otherSink.textChangeCount == 0u, "the new mask leaves text changes out");

    RequireSucceeded(store->UnadviseSink(&advisedSink), "native text store unadvises the re-advised sink");
}

// CR-22 of the 10 October review: one TSF edit inserts at most 65,536 UTF-16 units, but a long document still takes
// small edits. The store refused every edit once a multiline field held more than 65,536 units, so IME, emoji and
// dictation stopped working there.
void TestNativeTextInputTextStoreEditsALongDocument()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    constexpr size_t kLength = 70'000u;
    auto root                = std::make_unique<Panel>();
    auto* field              = root->AddChild<TextField>(std::wstring(kLength, L'x'));
    field->SetMultiline(true);
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 120.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    field->SetSelectionRange(kLength, kLength);
    window.Host().SyncTextInput(field);

    NativeTextStoreTestSink sink;
    wil::com_ptr_nothrow<ITextStoreACP> store;
    store.attach(window.Host().DebugCreateNativeTextInputTextStoreForTest());
    Require(store != nullptr, "native text store creates a store for a long document");
    RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_TEXT_CHANGE | TS_AS_SEL_CHANGE | TS_AS_LAYOUT_CHANGE),
                     "native text store long-document test advises a sink");

    const std::wstring oversized(65'537u, L'z');
    HRESULT smallEdit  = E_UNEXPECTED;
    HRESULT largeEdit  = E_UNEXPECTED;
    sink.onLockGranted = [&](DWORD /*lockFlags*/) noexcept
    {
        LONG start = -1;
        LONG end   = -1;
        TS_TEXTCHANGE change{};
        smallEdit = store->InsertTextAtSelection(0u, L"y", 1u, &start, &end, &change);
        largeEdit = store->InsertTextAtSelection(0u, oversized.data(), static_cast<ULONG>(oversized.size()), &start, &end, &change);
        return S_OK;
    };
    HRESULT sessionHr = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READWRITE, &sessionHr), "native text store long-document read-write lock dispatches");
    RequireSucceeded(sessionHr, "native text store long-document lock succeeds");
    RequireSucceeded(smallEdit, "a one-character TSF edit lands in a document longer than 65,536 units");
    Require(largeEdit == HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW), "one TSF edit longer than 65,536 units is refused");
    Require(field->GetText().size() == kLength + 1u && field->GetText().back() == L'y', "the field holds the small edit only");

    RequireSucceeded(store->UnadviseSink(&sink), "native text store long-document test unadvises the sink");
}

void TestNativeTextInputTextStoreReadWriteLockBracketsEditTransactionAndRejectsReentrantLock()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha beta");
    field->SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 32.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(field);
    window.Host().SyncTextInput(field);

    NativeTextStoreTestSink sink;
    wil::com_ptr_nothrow<ITextStoreACP> store;
    store.attach(window.Host().DebugCreateNativeTextInputTextStoreForTest());
    Require(store != nullptr, "native text store creates a store for read-write lock transaction coverage");

    RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_TEXT_CHANGE | TS_AS_SEL_CHANGE | TS_AS_LAYOUT_CHANGE),
                     "native text store transaction test advises a sink");

    HRESULT callbackHr     = E_UNEXPECTED;
    HRESULT innerRequestHr = E_UNEXPECTED;
    HRESULT innerSessionHr = E_UNEXPECTED;
    LONG endAcp            = -1;
    sink.onLockGranted     = [&](DWORD dwLockFlags) noexcept
    {
        if (dwLockFlags != TS_LF_READWRITE || sink.editTransactionDepth != 1u || sink.editTransactionStartCount != 1u || sink.editTransactionEndCount != 0u)
        {
            callbackHr = E_UNEXPECTED;
            return callbackHr;
        }

        innerRequestHr = store->RequestLock(TS_LF_READ, &innerSessionHr);
        if (FAILED(innerRequestHr) || innerSessionHr != TS_E_SYNCHRONOUS)
        {
            callbackHr = E_FAIL;
            return callbackHr;
        }

        callbackHr = store->GetEndACP(&endAcp);
        return callbackHr;
    };

    HRESULT sessionHr = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READWRITE, &sessionHr), "native text store read-write lock dispatches to sink for transaction coverage");
    RequireSucceeded(sessionHr, "native text store read-write lock callback succeeds inside an edit transaction");
    RequireSucceeded(callbackHr, "native text store read-write transaction callback completed");
    Require(innerRequestHr == S_OK && innerSessionHr == TS_E_SYNCHRONOUS, "native text store rejects reentrant lock requests synchronously");
    Require(endAcp == 10, "native text store keeps the outer read-write lock usable after a rejected reentrant lock");
    Require(sink.editTransactionStartCount == 1u && sink.editTransactionEndCount == 1u && sink.editTransactionDepth == 0u,
            "native text store brackets read-write locks with a balanced edit transaction");

    TS_TEXTCHANGE change{};
    Require(store->SetText(0u, 0, 5, L"omega", 5u, &change) == TS_E_NOLOCK, "native text store releases the read-write lock after the callback returns");

    RequireSucceeded(store->UnadviseSink(&sink), "native text store transaction test unadvises the sink");
}

void TestNativeTextInputTextStoreEditableComboBoxSelectionAndMutation()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* combo = root->AddChild<ComboBox>();
    combo->SetEditable(true);
    combo->SetText(L"alpha beta");
    combo->SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 32.0f));

    window.Host().SetRoot(std::move(root));
    window.Host().SetFocusControl(combo);
    combo->SetEditableSelectionRange(6u, 10u);
    window.Host().SyncTextInput(combo);

    NativeTextStoreTestSink sink;
    wil::com_ptr_nothrow<ITextStoreACP> store;
    store.attach(window.Host().DebugCreateNativeTextInputTextStoreForTest());
    Require(store != nullptr, "native text store creates a store for focused editable ComboBox");

    RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_TEXT_CHANGE | TS_AS_SEL_CHANGE | TS_AS_LAYOUT_CHANGE),
                     "native editable combo text store advises a sink");

    TS_SELECTION_ACP initialSelection{};
    ULONG fetchedSelection = 0u;
    LONG insertStart       = -1;
    LONG insertEnd         = -1;
    TS_TEXTCHANGE change{};
    HRESULT callbackHr = E_UNEXPECTED;
    sink.onLockGranted = [&](DWORD /*lockFlags*/) noexcept
    {
        callbackHr = store->GetSelection(TS_DEFAULT_SELECTION, 1u, &initialSelection, &fetchedSelection);
        if (FAILED(callbackHr))
        {
            return callbackHr;
        }

        TS_SELECTION_ACP alphaSelection{};
        alphaSelection.acpStart           = 0;
        alphaSelection.acpEnd             = 5;
        alphaSelection.style.ase          = TS_AE_END;
        alphaSelection.style.fInterimChar = FALSE;
        callbackHr                        = store->SetSelection(1u, &alphaSelection);
        if (FAILED(callbackHr))
        {
            return callbackHr;
        }

        callbackHr = store->InsertTextAtSelection(0u, L"omega", 5u, &insertStart, &insertEnd, &change);
        return callbackHr;
    };

    HRESULT sessionHr = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READWRITE, &sessionHr), "native editable combo text store read-write lock dispatches to sink");
    RequireSucceeded(sessionHr, "native editable combo text store read-write callback succeeds");
    RequireSucceeded(callbackHr, "native editable combo text store selection and mutation callback succeeds");

    NativeTextInputState state;
    Require(fetchedSelection == 1u && initialSelection.acpStart == 6 && initialSelection.acpEnd == 10,
            "native editable combo text store exposes the retained selection range");
    Require(combo->GetText() == L"omega beta", "native editable combo text store mutation updates retained ComboBox text");
    Require(! combo->GetEditableSelectionRange().has_value(), "native editable combo text store mutation collapses retained ComboBox selection");
    Require(window.Host().TryReadNativeTextInputState(combo, state), "native editable combo text store mutation syncs native session state");
    Require(state.text == combo->GetText() && state.caretIndex == 5u && ! state.selectionAnchorIndex.has_value(),
            "native editable combo text store mutation collapses native selection after inserted text");
    Require(insertStart == 0 && insertEnd == 5, "native editable combo text store insert-at-selection returns inserted ACP bounds");
    Require(change.acpStart == 0 && change.acpOldEnd == 5 && change.acpNewEnd == 5, "native editable combo text store reports the TS_TEXTCHANGE span");
    Require(sink.textChangeCount == 0u && sink.selectionChangeCount == 0u && sink.layoutChangeCount == 0u,
            "native editable ComboBox store does not echo its own TSF selection and text edits");

    RequireSucceeded(store->UnadviseSink(&sink), "native editable combo text store mutation test unadvises the sink");
}

void TestNativeTextInputBackendKeyToPaintMetricScenario()
{
    using namespace DxUi;

    AttachedHostWindow window;
    static_cast<void>(ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE));
    window.Host().SetTextInputBackend(TextInputBackend::Native);

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha");
    field->SetBounds(D2D1::RectF(12.0f, 16.0f, 240.0f, 44.0f));

    window.Host().SetRoot(std::move(root));
    // Another application taking the foreground while the window pumps releases the native session the key needs: repeat
    // until none does, each repeat from the text the field began with.
    NativeTextInputState state;
    bool stateRead     = false;
    auto typeIntoField = [&, repeated = false]() mutable
    {
        if (std::exchange(repeated, true))
            field->SetText(L"alpha");
        window.Host().SetFocusControl(field);
        ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
        window.PumpMessages();

        static_cast<void>(SendMessageW(window.Hwnd(), WM_CHAR, L'Z', 0));
        stateRead = window.Host().TryReadNativeTextInputState(field, state);
    };
    if (! ForegroundHeldOrSkip(RunWhileForegroundHeld(window, typeIntoField), "native key-to-paint scenario"))
        return;

    Require(stateRead, "native key-to-paint scenario reads focused native state after key input");
    Require(state.text == L"alphaZ", "native key-to-paint scenario mutates retained text before paint");

    RedrawWindow(window.Hwnd(), nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    window.PumpMessages();

    WindowHostBitmapCapture capture;
    Require(window.Host().DebugCaptureBitmap(capture), "native key-to-paint scenario captures a rendered frame");
    Require(capture.widthPx > 0u && capture.heightPx > 0u && ! capture.bgraPixels.empty(), "native key-to-paint scenario has rendered pixels");
}

void NativeTextStoreCallbackFatalChild(bool editableCombo)
{
    using namespace DxUi;
    // Fatal children cannot activate an HWND. A null-HWND host retains logical
    // focus and exercises the real text-store mutation and notification path.
    // The healthy reentry cases above retain their attached foreground window.
    WindowHost host;
    host.SetTextInputBackend(TextInputBackend::Native);
    auto root        = std::make_unique<Panel>();
    Control* control = nullptr;
    TextField* field = nullptr;
    ComboBox* combo  = nullptr;
    if (editableCombo)
    {
        combo = root->AddChild<ComboBox>();
        combo->SetEditable(true);
        combo->SetText(L"before");
        control = combo;
    }
    else
        control = field = root->AddChild<TextField>(L"before");
    control->SetBounds(D2D1::RectF(0, 0, 260, 48));
    host.SetRoot(std::move(root));
    host.SetFocusControl(control, false);
    host.SyncTextInput(control);
    NativeTextInputState initial;
    Require(host.GetFocusControl() == control && host.TryReadNativeTextInputState(control, initial) && initial.text == L"before",
            "headless fatal callback fixture has its logical native text target");
    NativeTextStoreTestSink sink;
    wil::com_ptr_nothrow<ITextStoreACP> store;
    store.attach(host.DebugCreateNativeTextInputTextStoreForTest());
    Require(store != nullptr, "headless fatal callback fixture creates its real text store");
    unsigned calls{};
    const auto changed = [&](std::wstring_view text)
    {
        ++calls;
        Require(text == L"after", "fatal callback receives the real text-store edit");
        std::fputs("Native text-store fatal callback entered.\n", stderr);
        std::fflush(stderr);
        RaiseNativeTextCallbackFailure();
    };
    if (combo)
        combo->SetOnTextChanged(changed);
    else
        field->SetOnTextChanged(changed);
    RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_TEXT_CHANGE | TS_AS_SEL_CHANGE | TS_AS_LAYOUT_CHANGE),
                     "headless fatal callback fixture advises its sink");
    HRESULT edit       = E_PENDING;
    sink.onLockGranted = [&](DWORD) noexcept
    {
        TS_TEXTCHANGE change{};
        edit = store->SetText(0, 0, 6, L"after", 5, &change);
        return edit;
    };
    HRESULT session    = E_PENDING;
    const HRESULT lock = store->RequestLock(TS_LF_READWRITE, &session);
    std::fprintf(stderr,
                 "Fatal text-store callback returned: lock=%08lx session=%08lx edit=%08lx calls=%u\n",
                 static_cast<unsigned long>(lock),
                 static_cast<unsigned long>(session),
                 static_cast<unsigned long>(edit),
                 calls);
    std::fflush(stderr);
    Require(false, "fatal text-store callback must terminate before returning");
}

template <unsigned Case> void NativeTextFatalChild()
{
    nativeTextFatalCase = Case;
    if constexpr (Case <= 2u)
    {
        DxUi::WindowHost host;
        host.SetTextInputBackend(DxUi::TextInputBackend::Native);
        auto root   = std::make_unique<DxUi::Panel>();
        auto* panel = root.get();
        auto* field = root->AddChild<DxUi::TextField>(L"removed editor cache");
        host.SetRoot(std::move(root));
        [[maybe_unused]] std::unique_ptr<DxUi::Control> removed;
        host.SetOnFocusChanged([&](DxUi::Control* notified)
        {
            if (notified != field)
                return;
            if constexpr (Case == 2u)
                removed = panel->TakeChild(0u);
            else
                panel->ClearChildren();
            RaiseNativeTextCallbackFailure();
        });
        host.SetFocusControl(field, false);
    }
    else if constexpr (Case <= 5u)
    {
        DxUi::WindowHost host;
        host.SetTextInputBackend(DxUi::TextInputBackend::Native);
        auto root                    = std::make_unique<DxUi::Panel>();
        auto* field                  = root->AddChild<ReentrantExportTextField>(L"alpha");
        [[maybe_unused]] auto* other = root->AddChild<DxUi::TextField>(L"other");
        host.SetRoot(std::move(root));
        host.SetFocusControl(field, false);
        host.SyncTextInput(field);
        bool handled{};
        static_cast<void>(host.HandleMessage(nullptr, WM_IME_STARTCOMPOSITION, 0, 0, handled));
        DxUi::NativeTextInputImePayload preview{};
        preview.hasCompositionString = true;
        preview.compositionString    = L"draft";
        host.DebugSetNativeTextInputImePayloadForTest(std::move(preview));
        static_cast<void>(host.HandleMessage(nullptr, WM_IME_COMPOSITION, 0, GCS_COMPSTR, handled));
        Require(field->GetText() == L"alphadraft", "unattached native IME fixture starts from a composition preview");
        field->onExport = [&]
        {
            if constexpr (Case != 3u)
                host.SetFocusControl(other, false);
            if constexpr (Case == 5u)
                NativeTextAllocationFailureOrigin();
            else
                RaiseNativeTextCallbackFailure();
        };
        static_cast<void>(host.HandleMessage(nullptr, WM_IME_ENDCOMPOSITION, 0, 0, handled));
    }
    else
        NativeTextStoreCallbackFatalChild(Case == 7u);
}
[[maybe_unused]] const bool registeredNativeTextFatalCases =
    DxUiFailureTests::RegisterFatalChildCase({L"native-focus-destroy-callback", "NativeTextCallbackFailureOrigin", NativeTextFatalChild<1u>}) &&
    DxUiFailureTests::RegisterFatalChildCase({L"native-focus-retain-callback", "NativeTextCallbackFailureOrigin", NativeTextFatalChild<2u>}) &&
    DxUiFailureTests::RegisterFatalChildCase({L"native-ime-export-callback", "NativeTextCallbackFailureOrigin", NativeTextFatalChild<3u>}) &&
    DxUiFailureTests::RegisterFatalChildCase({L"native-ime-replace-callback", "NativeTextCallbackFailureOrigin", NativeTextFatalChild<4u>}) &&
    DxUiFailureTests::RegisterFatalChildCase({L"native-ime-replace-allocation", "NativeTextAllocationFailureOrigin", NativeTextFatalChild<5u>}) &&
    DxUiFailureTests::RegisterFatalChildCase({L"native-text-store-field-callback", "NativeTextCallbackFailureOrigin", NativeTextFatalChild<6u>}) &&
    DxUiFailureTests::RegisterFatalChildCase({L"native-text-store-combo-callback", "NativeTextCallbackFailureOrigin", NativeTextFatalChild<7u>});
} // namespace

void TestRichCommandStateDuringNativeComposition()
{
    using namespace DxUi;
    using namespace DxUi::RichText;
    GraphicsFixture graphics;
    RequireSucceeded(graphics.Create(), "native composition fixture WARP device");
    std::shared_ptr<GraphicsDevice> pool;
    RequireSucceeded(GraphicsDevice::Create(graphics.device.get(), pool), "native composition fixture graphics pool");
    EmbeddedHost view;
    RequireSucceeded(view.Attach(pool, StoppedTestClock()), "native composition fixture headless host");
    auto& host  = view.Controls();
    auto editor = std::make_unique<RichTextEditor>(L"**a**");
    auto* raw   = editor.get();
    raw->SetMarkdownAnalysisProfile(MarkdownProfile::Gfm029);
    raw->SetMarkdownRenderingEnabled(true);
    host.SetRoot(std::move(editor));
    host.SetFocusControl(raw, false);
    raw->SetSelection({3u, 3u});
    RequireSucceeded(PrepareEmbeddedContentForTests(view, 480u, 240u), "prepare semantic command state for native composition");
    NativeTextStoreTestSink sink;
    wil::com_ptr_nothrow<ITextStoreACP> store;
    store.attach(host.DebugCreateNativeTextInputTextStoreForTest());
    Require(store != nullptr, "rich command state has a native ACP store");
    RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_TEXT_CHANGE | TS_AS_SEL_CHANGE), "advise composition state sink");
    wil::com_ptr_nothrow<ITfContextOwnerCompositionSink> compositions;
    RequireSucceeded(store.query_to(compositions.put()), "query composition state sink");
    MarkdownCommandRequest request;
    request.command = MarkdownCommand::ToggleStyle;
    request.style   = MarkdownTextStyle::Strong;
    Require(raw->PrepareMarkdownCommandState(request), "prepare command state before native composition");
    const auto originalRevision     = raw->Revision();
    const auto originalSelection    = raw->GetSelection();
    unsigned selectionNotifications = 0u;
    raw->SetOnSelectionChanged([&] { ++selectionNotifications; });
    const auto beforeComposition = raw->QueryMarkdownCommandState(request);
    Require(beforeComposition && beforeComposition->available == std::optional<bool>{true}, "prepared command is initially available");
    ClientComposition composition;
    composition.range.start  = 3;
    composition.range.length = 0;
    BOOL accepted            = FALSE;
    sink.onLockGranted       = [&](DWORD) noexcept { return compositions->OnStartComposition(&composition, &accepted); };
    HRESULT session          = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READWRITE | TS_LF_SYNC, &session), "start composition state lock");
    RequireSucceeded(session, "start composition state session");
    Require(accepted != FALSE, "native composition started");
    const auto state = raw->QueryMarkdownCommandState(request);
    Require(state && state->active && state->available == std::optional<bool>{false} &&
                raw->ExecuteMarkdownCommand(request) == MarkdownCommandStatus::Unavailable && raw->GetText() == L"**a**",
            "active native composition blocks unresolved commands while retaining style state");
    sink.onLockGranted = [&](DWORD) noexcept { return compositions->OnEndComposition(&composition); };
    RequireSucceeded(store->RequestLock(TS_LF_READWRITE | TS_LF_SYNC, &session), "end composition state lock");
    RequireSucceeded(session, "end composition state session");
    const auto afterComposition = raw->QueryMarkdownCommandState(request);
    Require(afterComposition && afterComposition->available == std::optional<bool>{true} && raw->Revision() == originalRevision &&
                raw->GetSelection() == originalSelection && ! raw->CanUndo() && selectionNotifications == 0u,
            "unchanged source, selection and policy restore the prepared result after composition ends");
    RequireSucceeded(store->UnadviseSink(&sink), "unadvise composition state sink");
}

void TestRichTextNativeTsfCompositionAndDisconnection()
{
    using namespace DxUi;
    ControlHost host;
    auto editor = std::make_unique<RichTextEditor>(L"**a**");
    auto* raw   = editor.get();
    host.SetRoot(std::move(editor));
    host.SetFocusControl(raw, false);
    raw->SetSelection({3, 3});
    size_t notices = 0;
    raw->SetOnTextChanged([&] { ++notices; });
    NativeTextStoreTestSink sink;
    wil::com_ptr_nothrow<ITextStoreACP> store;
    store.attach(host.DebugCreateNativeTextInputTextStoreForTest());
    Require(store != nullptr, "rich editor creates the shared native ACP store");
    RequireSucceeded(store->AdviseSink(__uuidof(ITextStoreACPSink), &sink, TS_AS_TEXT_CHANGE | TS_AS_SEL_CHANGE | TS_AS_STATUS_CHANGE), "advise rich ACP sink");
    wil::com_ptr_nothrow<ITfContextOwnerCompositionSink> compositions;
    RequireSucceeded(store.query_to(compositions.put()), "rich ACP store composition sink");
    ClientComposition composition;
    composition.range.start  = 3;
    composition.range.length = 0;
    BOOL accepted            = FALSE;
    sink.onLockGranted       = [&](DWORD) noexcept
    {
        RETURN_IF_FAILED(compositions->OnStartComposition(&composition, &accepted));
        TS_TEXTCHANGE change{};
        return store->SetText(0, 3, 3, L"\u4eee", 1, &change);
    };
    HRESULT session = E_UNEXPECTED;
    RequireSucceeded(store->RequestLock(TS_LF_READWRITE | TS_LF_SYNC, &session), "rich ACP write lock");
    RequireSucceeded(session, "rich ACP preview transaction");
    Require(accepted && raw->GetText() == L"**a\u4eee**" && notices == 0 && ! raw->CanUndo(), "TSF preview is silent and history-free");
    composition.range.length = 1;
    sink.onLockGranted       = [&](DWORD) noexcept
    {
        RETURN_IF_FAILED(compositions->OnUpdateComposition(&composition, &composition.range));
        return compositions->OnEndComposition(&composition);
    };
    RequireSucceeded(store->RequestLock(TS_LF_READWRITE | TS_LF_SYNC, &session), "rich ACP commit lock");
    RequireSucceeded(session, "rich ACP composition commit");
    Require(notices == 1 && raw->Undo() && raw->GetText() == L"**a**" && ! raw->CanUndo(), "TSF composition creates exactly one undo entry");
    TS_STATUS status{};
    RequireSucceeded(store->GetStatus(&status), "rich ACP exposes current status");
    Require((status.dwStaticFlags & TS_SS_MULTILINE) != 0u && (status.dwDynamicFlags & TS_SD_READONLY) == 0u, "rich ACP is multiline and editable");
    raw->SetReadOnly(true);
    NotifyTextStoreChanged(store.get());
    RequireSucceeded(store->GetStatus(&status), "read-only ACP status remains available");
    Require((status.dwDynamicFlags & TS_SD_READONLY) != 0u && sink.statusChangeCount == 1u && sink.lastStatusFlags == TS_SD_READONLY,
            "read-only transition reports dynamic status and a status-only notification");
    LONG rejectedFirst{}, rejectedLast{};
    Require(store->QueryInsert(0, 0, 1u, &rejectedFirst, &rejectedLast) == TS_E_READONLY, "read-only insert admission uses the TSF read-only result");
    raw->SetReadOnly(false);
    NotifyTextStoreChanged(store.get());
    RequireSucceeded(store->GetStatus(&status), "editable ACP status is restored");
    Require((status.dwDynamicFlags & TS_SD_READONLY) == 0u && sink.statusChangeCount == 2u && sink.lastStatusFlags == 0u,
            "returning to editable publishes the complete cleared dynamic status");
    raw->SetText(std::wstring(RichText::Document::MaximumUnits - 1u, L'x'));
    const auto end = raw->Snapshot().Length();
    raw->SetSelection({end, end});
    Require(store->QueryInsert(static_cast<LONG>(end), static_cast<LONG>(end), 2u, &rejectedFirst, &rejectedLast) == HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW),
            "native TSF rejects a replacement beyond the rich document ceiling before staging");
    HRESULT oversizedResult = E_UNEXPECTED, exactResult = E_UNEXPECTED;
    sink.onLockGranted = [&](DWORD) noexcept
    {
        TS_TEXTCHANGE change{};
        LONG first{}, last{};
        oversizedResult = store->InsertTextAtSelection(0u, L"yz", 2u, &first, &last, &change);
        exactResult     = store->InsertTextAtSelection(0u, L"z", 1u, &first, &last, &change);
        return exactResult;
    };
    RequireSucceeded(store->RequestLock(TS_LF_READWRITE | TS_LF_SYNC, &session), "capacity-bound rich ACP lock");
    RequireSucceeded(session, "the exact-boundary replacement remains committable after an oversized refusal");
    Require(oversizedResult == HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW) && exactResult == S_OK &&
                raw->Snapshot().Length() == RichText::Document::MaximumUnits && raw->GetText().back() == L'z',
            "capacity refusal preserves staged content and accepts exactly one remaining UTF16 unit");
    RequireSucceeded(store->UnadviseSink(&sink), "unadvise retained rich ACP sink");
    host.SetRoot(std::make_unique<Label>(L"replacement"));
    LONG first = 0, last = 0;
    Require(FAILED(store->QueryInsert(0, 0, 1, &first, &last)), "retained rich ACP store disconnects after owner replacement");
    static_cast<void>(compositions->OnEndComposition(&composition)); // An already-ended composition may acknowledge an idempotent end.
    Require(dynamic_cast<Label*>(host.GetRoot()) && static_cast<Label*>(host.GetRoot())->GetText() == L"replacement",
            "late composition end cannot edit replacement");
}

void RunRichTextStoreTests()
{
    DXUI_RUN_TEST(TestRichCommandStateDuringNativeComposition);
    DXUI_RUN_TEST(TestRichTextNativeTsfCompositionAndDisconnection);
}

void RunNativeTextInputTests()
{
    DXUI_RUN_TEST(TestNativeClipboardTransportBenchmark);
    DXUI_RUN_TEST(TestNativeClipboardLargeSelections);
    DXUI_RUN_TEST(TestNativeClipboardFailuresPreserveText);
    DXUI_RUN_TEST(TestEmbeddedClipboardRejectsLargeNativePayload);
    DXUI_RUN_TEST(TestApplicationTextStoreInsertionAndLayout);
    DXUI_RUN_TEST(TestApplicationTextStoreTransactions);
    DXUI_RUN_TEST(TestApplicationTextStoreDefersExternalNotificationUntilLockUnwinds);
    DXUI_RUN_TEST(TestApplicationTextStoreDeferredLocks);
    DXUI_RUN_TEST(TestApplicationCompositionCancelAfterFocusReplacement);
    DXUI_RUN_TEST(TestApplicationTextStoreFailuresAndGeometry);
    DXUI_RUN_TEST(TestApplicationTextServiceLifecycle);
    DXUI_RUN_TEST(TestApplicationTextServiceReadReentrancyPreservesNewClient);
    DXUI_RUN_TEST(TestApplicationTextServiceCancelReentrancyPreservesNewClient);
    DXUI_RUN_TEST(TestApplicationTextServiceSameClientReattachmentSurvivesReadCallbacks);
    DXUI_RUN_TEST(TestApplicationTextServiceRetirementReadReentrancyPreservesSameClientSuccessor);
    DXUI_RUN_TEST(TestApplicationTextServiceDetachRejectsReentrantReattach);
    DXUI_RUN_TEST(TestApplicationTextServiceRetirementPreservesForeignFocusAndReentrantWinner);
    DXUI_RUN_TEST(TestApplicationClipboardCommands);
    DXUI_RUN_TEST(TestBoundedClipboardDecode);
    DXUI_RUN_TEST(TestWindowHostDefaultsToNativeTextInputBackend);
    DXUI_RUN_TEST(TestNativeTextInputBackendFocusesHostWithoutBridgeChild);
    DXUI_RUN_TEST(TestNativeTextInputBackendActivatesTsfDocumentOnFocus);
    DXUI_RUN_TEST(TestNativeTextInputHostFocusTransferPreservesNestedTsfActivation);
    DXUI_RUN_TEST(TestNativeTextInputInactiveResetAndRootReplacementPreserveKeyboardFocus);
    DXUI_RUN_TEST(TestNativeTextInputNonTextFocusHiddenAndZeroSizePreservesForegroundOwner);
    DXUI_RUN_TEST(TestNativeTextInputFocusNotificationRemovalRetiresEditorImmediately);
    DXUI_RUN_TEST(TestNativeTextInputTsfCallbacksPreserveReentrantSameControlSession);
    DXUI_RUN_TEST(TestNativeTextInputTsfReconciliationExcludesFollowingQueuedGeometry);
    DXUI_RUN_TEST(TestNativeTextInputTsfWholeQueueCounterfactualIncludesSeparateLayout);
    DXUI_RUN_TEST(TestNativeTextInputProcessExitPopCannotResurrectDetachedEditor);
    DXUI_RUN_TEST(TestNativeTextInputTsfSequenceRepeatsAfterTheForegroundIsTaken);
    DXUI_RUN_TEST(TestForegroundHoldGivesUpAfterTheMaximumRunsAndNamesWhoTookIt);
    DXUI_RUN_TEST(TestNativeTextInputBackendOwnsSystemCaretOnHostHwnd);
    DXUI_RUN_TEST(TestNativeTextInputBackendMovesSystemCaretAfterKeyInput);
    DXUI_RUN_TEST(TestNativeTextInputBackendClearsSessionWhenRootResets);
    DXUI_RUN_TEST(TestNativeTextInputBackendClearsSessionWhenFocusedControlBecomesStale);
    DXUI_RUN_TEST(TestNativeTextInputBackendUpdatesCaretWhenFocusedFieldMoves);
    DXUI_RUN_TEST(TestNativeTextInputBackendHostFocusLossControlsNativeSession);
    DXUI_RUN_TEST(TestNativeTextInputBackendTabMovesFocusToNextControl);
    DXUI_RUN_TEST(TestNativeTextInputBackendMultilineDialogKeysStayHostOwned);
    DXUI_RUN_TEST(TestNativeTextInputBackendEnterInvokesDefaultButton);
    DXUI_RUN_TEST(TestNativeTextInputBackendEscapeInvokesCancelButton);
    DXUI_RUN_TEST(TestNativeTextInputBackendRevealedMaskedFieldRemasksBeforeEscapeCancel);
    DXUI_RUN_TEST(TestNativeTextInputBackendMenuKeyInvokesContextMenu);
    DXUI_RUN_TEST(TestNativeTextInputBackendMultilineContextMenuKeysStayOnHostHwnd);
    DXUI_RUN_TEST(TestNativeTextInputBackendSyncsPrintableCharIntoSessionState);
    DXUI_RUN_TEST(TestNativeTextInputBackendSingleLineTabCharAndPasteReplacementSyncState);
    DXUI_RUN_TEST(TestNativeTextInputBackendStateMirrorsInheritedFlowDirection);
    DXUI_RUN_TEST(TestNativeTextInputBackendSyncsFocusedInheritedFlowDirectionChanges);
    DXUI_RUN_TEST(TestNativeTextInputBackendEditableComboSyncsTextAndFlowDirection);
    DXUI_RUN_TEST(TestNativeTextInputBackendEditableComboCommandsAndPopupSyncState);
    DXUI_RUN_TEST(TestNativeTextInputBackendEditableComboExactMatchCommandsSyncSelection);
    DXUI_RUN_TEST(TestNativeTextInputBackendEditableComboDeleteKeysAndPathWordDeleteSyncState);
    DXUI_RUN_TEST(TestNativeTextInputBackendLeavesASystemCharacterToTheSystem);
    DXUI_RUN_TEST(TestNativeRichTextStoreCountedNul);
    DXUI_RUN_TEST(TestNativeTextInputTextStoreRequiresLockAndExposesTextSelectionGeometry);
    DXUI_RUN_TEST(TestNativeTextInputTextStoreRejectsDestroyedControlDuringTeardown);
    DXUI_RUN_TEST(TestNativeTextInputTextStoreExposesOwnerCompositionSink);
    DXUI_RUN_TEST(TestNativeTextInputTextStoreCompositionCommitsOnceAndDisconnectCancels);
    DXUI_RUN_TEST(TestNativeTextStoreCookieRejectsRetiredPreviewButBlurRollsBack);
    DXUI_RUN_TEST(TestNativeTextInputTextStoreRejectsDirectLocksAfterFieldIsHidden);
    DXUI_RUN_TEST(TestNativeTextStoreRejectsLocksUnderDisabledAncestorAndRecovers);
    DXUI_RUN_TEST(TestNativeTextStoreCompositionRangeUsesStagedTextAfterInsert);
    DXUI_RUN_TEST(TestNativeTextStoreSequentialCompositionsInOneLockHaveSeparateUndoUnits);
    DXUI_RUN_TEST(TestNativeTextStoreStaleSameLockCompositionCannotReplaceExternalText);
    DXUI_RUN_TEST(TestNativeTextInputTextStoreExposesAcp2Surface);
    DXUI_RUN_TEST(TestNativeTextInputTextStoreMixedBiDiGeometryUsesTextViewport);
    DXUI_RUN_TEST(TestNativeTextFieldFontRoleUpdatesSingleAndMultilineGeometry);
    DXUI_RUN_TEST(TestNativeTextInputTextStoreMultilineTextExtUsesCaretLineGeometry);
    DXUI_RUN_TEST(TestNativeTextInputTextStoreWrappedTextExtSpansVisualLineGeometry);
    DXUI_RUN_TEST(TestNativeTextInputTextStoreMultilinePointMapsToLineCaretAcp);
    DXUI_RUN_TEST(TestNativeTextInputTextStorePointQueryFollowsRenderTransform);
    DXUI_RUN_TEST(TestNativeTextInputTextStoreWrappedPointMapsToVisualLineCaretAcp);
    DXUI_RUN_TEST(TestNativeTextInputTextStoreReportsNoLayoutForEmptyBounds);
    DXUI_RUN_TEST(TestNativeTextInputTextStoreInsertAtSelectionMutatesRetainedTextWithoutEcho);
    DXUI_RUN_TEST(TestNativeTextInputTextStoreEmojiRangeUsesLogicalUtf16Acp);
    DXUI_RUN_TEST(TestNativeTextInputTextStoreSetTextReplacesRangeWithoutEcho);
    DXUI_RUN_TEST(TestNativeTextInputTextStoreCallbackInvalidation);
    DXUI_RUN_TEST(TestNativeTextInputTextStoreExternalRetainedChangesNotifySink);
    DXUI_RUN_TEST(TestNativeTextInputDeferredStoreWorkRejectsRetiredSessionCookie);
    DXUI_RUN_TEST(TestNativeTextInputTextStoreExternalChangeNotificationHandlesSinkRequestedLock);
    DXUI_RUN_TEST(TestNativeTextInputTextStoreRepeatedEmojiExternalChangesStayBounded);
    DXUI_RUN_TEST(TestNativeTextInputTextStoreUnadviseRequiresAdvisedSink);
    DXUI_RUN_TEST(TestNativeTextInputTextStoreReAdviseChangesTheSinksMask);
    DXUI_RUN_TEST(TestNativeTextInputTextStoreEditsALongDocument);
    DXUI_RUN_TEST(TestNativeTextInputTextStoreReadWriteLockBracketsEditTransactionAndRejectsReentrantLock);
    DXUI_RUN_TEST(TestNativeTextStoreExternalTextWinsCompositionEndAndDisconnect);
    DXUI_RUN_TEST(TestNativeTextInputTextStoreEditableComboBoxSelectionAndMutation);
    DXUI_RUN_TEST(TestNativeTextInputBackendKeyToPaintMetricScenario);
    DXUI_RUN_TEST(TestNativeTextInputBackendImeStartEndUpdatesCompositionState);
    DXUI_RUN_TEST(TestNativeTextInputBackendReadOnlySuppressesImeComposition);
    DXUI_RUN_TEST(TestNativeTextInputImePreviewCancelsWhenFieldBecomesIneligible);
    DXUI_RUN_TEST(TestNativeTextInputEligibilitySequenceDiscardsLossBeforeAndAfterPreview);
    DXUI_RUN_TEST(TestNativeTextInputZeroSizeCancelsImeAndResumesOnlyWithRetainedFocus);
    DXUI_RUN_TEST(TestNativeTextInputHiddenHostRejectsLateImeAndDoesNotStealFocusOnShow);
    DXUI_RUN_TEST(TestNativeTextInputNewerApplicationTextWinsImmCancellation);
    DXUI_RUN_TEST(TestNativeTextInputBackendMaskedFieldRejectsTextServices);
    DXUI_RUN_TEST(TestNativeTextInputBackendImeStartTracksSelectedCompositionRange);
    DXUI_RUN_TEST(TestNativeTextInputBackendImeNoPayloadWithoutActiveCompositionDoesNotStartRange);
    DXUI_RUN_TEST(TestNativeTextInputImeNoGcsFlagsCancelsOwnedPreviewAndPreservesHistory);
    DXUI_RUN_TEST(TestNativeTextInputBackendImeWindowsTrackCaretRect);
    DXUI_RUN_TEST(TestNativeTextInputBackendMultilineImeWindowsTrackCaretAcrossLines);
    DXUI_RUN_TEST(TestNativeTextInputBackendImeWindowsUpdateWhenFocusedFieldMoves);
    DXUI_RUN_TEST(TestNativeTextInputBackendMultilineImeWindowsUpdateWhenFocusedFieldMoves);
    DXUI_RUN_TEST(TestNativeTextInputBackendImeWindowsUpdateWhenEditableComboMoves);
    DXUI_RUN_TEST(TestNativeTextInputBackendImeWindowsUpdateAfterProgrammaticTextFieldCaretMove);
    DXUI_RUN_TEST(TestNativeTextInputBackendImeWindowsUpdateAfterProgrammaticEditableComboCaretMove);
    DXUI_RUN_TEST(TestNativeTextInputBackendImeWindowsUpdateAfterFocusedTextFieldPaddingChange);
    DXUI_RUN_TEST(TestNativeTextInputBackendImeWindowsUpdateAfterFocusedEditableComboDensityChange);
    DXUI_RUN_TEST(TestNativeTextInputBackendImeWindowsUpdateAfterDpiChange);
    DXUI_RUN_TEST(TestNativeTextInputBackendImeWindowsUpdateAfterMultilineScroll);
    DXUI_RUN_TEST(TestNativeTextInputBackendImeResultPayloadCommitsSelectionReplacement);
    DXUI_RUN_TEST(TestNativeImeCommitOwnsOneUndoUnitAndLateResultPreservesApplicationText);
    DXUI_RUN_TEST(TestNativeImeUndoGroupingResetsDiscardedForegroundAttempt);
    DXUI_RUN_TEST(TestNativeImeUndoGroupingRetriesInitialActivationRefusal);
    DXUI_RUN_TEST(TestNativeImeResultCallbacksPreserveNewerTextAndComposition);
    DXUI_RUN_TEST(TestNativeImeCancellationCallbacksPreserveNewerState);
    DXUI_RUN_TEST(TestNativeTextInputProviderExposesImeTextEditRanges);
    DXUI_RUN_TEST(TestNativeTextInputRaisesTextAndTextEditEventCounters);
    DXUI_RUN_TEST(TestNativeTextInputBackendImeCompositionPayloadPreviewsAndCancelRestoresBase);
    DXUI_RUN_TEST(TestNativeTextInputBackendImeCompositionPaintExposesStyledInlineRanges);
    DXUI_RUN_TEST(TestNativeTextInputBackendImeCompositionPaintExposesEditableComboInlineRanges);
    DXUI_RUN_TEST(TestNativeTextInputBackendImeMultilineWrappedPreviewThenResultCommitsAtOriginalAnchor);
    DXUI_RUN_TEST(TestNativeTextInputBackendImeCompositionOwnsSpecialKeys);
    DXUI_RUN_TEST(TestNativeTextInputBackendImeCompositionLetsModifiedNavigationKeysRoute);
    DXUI_RUN_TEST(TestNativeTextInputBackendMultilineImeCompositionOwnsSpecialKeys);
    DXUI_RUN_TEST(TestNativeTextInputBackendImeResultOnlyResumesHostKeyRouting);
    DXUI_RUN_TEST(TestNativeTextInputBackendImeResultAndCompositionKeepsKeyOwnership);
    DXUI_RUN_TEST(TestNativeTextInputBackendSyncsKeySelectionIntoSessionState);
    DXUI_RUN_TEST(TestNativeTextInputBackendExposesBackendNeutralTextInputState);
    DXUI_RUN_TEST(TestNativeTextInputBackendSurrogatePairDeletionSyncsState);
    DXUI_RUN_TEST(TestNativeTextInputBackendEmojiZwJDeletionSyncsState);
    DXUI_RUN_TEST(TestNativeTextInputBackendRegionalIndicatorFlagDeletionSyncsState);
    DXUI_RUN_TEST(TestNativeTextInputBackendEmojiSuffixDeletionSyncsState);
    DXUI_RUN_TEST(TestNativeTextInputBackendEmojiShiftSelectionSyncsState);
    DXUI_RUN_TEST(TestNativeTextInputBackendCtrlWordDeletionSyncsState);
    DXUI_RUN_TEST(TestNativeTextInputBackendPointerCaretPlacementSyncsState);
    DXUI_RUN_TEST(TestNativeTextInputBackendSingleLineDoubleClickSelectsWordOnHostHwnd);
    DXUI_RUN_TEST(TestNativeTextInputBackendSingleLineRepeatedClicksWithoutClassDoubleClicksSelectWord);
    DXUI_RUN_TEST(TestNativeTextInputBackendSingleLineThirdClickSelectsAllOnHostHwnd);
    DXUI_RUN_TEST(TestNativeTextInputBackendSingleLineDragSelectionReplacesRangeOnHostHwnd);
    DXUI_RUN_TEST(TestNativeTextInputBackendMixedBiDiDragSelectionCopiesLogicalOrderOnHostHwnd);
    DXUI_RUN_TEST(TestNativeTextInputBackendMixedBiDiPointerHitTestMatchesDirectWriteVisualOrderOnHostHwnd);
    DXUI_RUN_TEST(TestNativeTextInputBackendBiDiPointerScenarioMatrixMatchesDirectWriteOnHostHwnd);
    DXUI_RUN_TEST(TestNativeTextInputBackendBiDiKeyboardLogicalBoundaryCommandsSyncState);
    DXUI_RUN_TEST(TestNativeTextInputBackendMixedBiDiEditTransactionsPreserveLogicalOrder);
    DXUI_RUN_TEST(TestNativeTextInputBackendPointerHitTestDoesNotSplitEmojiTextElements);
    DXUI_RUN_TEST(TestNativeTextInputBackendEditableComboPointerHitTestDoesNotSplitEmojiTextElement);
    DXUI_RUN_TEST(TestNativeTextInputBackendNoSelectionCopyLeavesClipboardUnchanged);
    DXUI_RUN_TEST(TestNativeTextInputBackendCtrlCopyCutPasteSyncsState);
    DXUI_RUN_TEST(TestNativeTextInputBackendUndoRedoAndRedoClear);
    DXUI_RUN_TEST(TestNativeTextInputBackendEditTransactionsNotifyOnceAndIgnoreNoOps);
    DXUI_RUN_TEST(TestNativeTextInputBackendEmojiClipboardReplacementUndoRedo);
    DXUI_RUN_TEST(TestNativeTextInputBackendMaskedHiddenSuppressesCopyAndCut);
    DXUI_RUN_TEST(TestNativeTextInputBackendMaskedExactPolicyCountsTextElements);
    DXUI_RUN_TEST(TestNativeTextInputBackendMaskedConcealedPolicyUsesStableBuckets);
    DXUI_RUN_TEST(TestNativeTextInputBackendMaskedConcealedPolicyRegeneratesEpochs);
    DXUI_RUN_TEST(TestNativeTextInputBackendConcealedEditingAffordancesAndPointerPolicy);
    DXUI_RUN_TEST(TestNativeTextInputBackendRevealedMaskedFieldAllowsCopyAndCut);
    DXUI_RUN_TEST(TestNativeTextInputBackendRevealedMaskedFieldRemasksOnBlurReadOnlyAndDisable);
    DXUI_RUN_TEST(TestNativeTextInputBackendImeCompositionClearsOnWindowDeactivate);
    DXUI_RUN_TEST(TestNativeTextInputBackendRevealedMaskedFieldRemasksOnWindowDeactivate);
    DXUI_RUN_TEST(TestNativeTextInputBackendMaskedRevealButtonRemasksOnCaptureLoss);
    DXUI_RUN_TEST(TestNativeTextInputBackendMaskedRevealButtonPeeksWithoutClearingSecret);
    DXUI_RUN_TEST(TestNativeTextInputBackendMaskedRevealButtonSupportsKeyboardPeek);
    DXUI_RUN_TEST(TestNativeTextInputBackendPasswordRevealModesControlAffordanceAndVisibility);
    DXUI_RUN_TEST(TestNativeTextInputBackendReadOnlyAllowsCopyAndSuppressesMutation);
    DXUI_RUN_TEST(TestNativeTextInputBackendMultilineCtrlCopyPastePreservesLogicalNewlines);
    DXUI_RUN_TEST(TestNativeTextInputBackendMultilineCharAndReturnReplacementSyncState);
    DXUI_RUN_TEST(TestNativeTextInputBackendEditMessagesCopyPasteCutClearSelection);
    DXUI_RUN_TEST(TestNativeTextInputBackendEditMessagesRoundTripWin32Protocol);
    DXUI_RUN_TEST(TestNativeTextInputBackendEditMessagesRejectIneligibleReplaceBeforeReadingPointer);
    DXUI_RUN_TEST(TestNativeTextInputPublicSetTextClearsComposition);
    DXUI_RUN_TEST(TestNativeTextInputBackendEditMessagesFallBackWithoutTextInput);
    DXUI_RUN_TEST(TestNativeTextInputBackendClearWithoutSelectionLeavesTextAndClipboardUnchanged);
}
