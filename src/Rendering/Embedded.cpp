#include <DxUi/Failure.h>

#include "Controls/DxUi.Internal.h"
#include "Controls/DxUi.LayoutTransition.h"
#include "Controls/DxUi.PageTransition.h"
#include "Controls/DxUi.PointerContacts.h"
#include "Controls/DxUi.RetainedCaches.h"
#include "Controls/DxUi.ScrollMotion.h"
#include "Controls/DxUi.TextEditHistory.h"
#include "Support/Diagnostics.h"
#include "Support/NativeRendering.h"
#include "Support/RetainedCaches.Tests.Hooks.h"
#include "Support/Trace.h"
#include <DxUi/Embedded.h>
#include <DxUi/FrameRuntime.h>
#include <DxUi/TextInputServices.h>
#include <DxUiCompositePS.h>
#include <DxUiCompositeVS.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <format>
#include <limits>
#include <new>
#include <string>
#include <typeinfo>
#include <utility>
#include <vector>
#include <wil/result.h>

namespace DxUi
{
void EmbeddedKeyDispatchReceipt::Reset() noexcept
{
    _embeddedHost = nullptr;
    _controlHost  = nullptr;
    _owner        = nullptr;
    _root         = nullptr;
    _ownerLifetime.reset();
    _rootLifetime.reset();
    _attachmentRevision     = 0u;
    _focusOwnerEpoch        = 0u;
    _sequence               = 0u;
    _virtualKey             = 0u;
    _ownerSupportsTextInput = false;
    _allowCharacter         = false;
    _valid                  = false;
}
EmbeddedKeyDispatchReceipt::EmbeddedKeyDispatchReceipt(EmbeddedKeyDispatchReceipt&& other) noexcept
{
    *this = std::move(other);
}
EmbeddedKeyDispatchReceipt& EmbeddedKeyDispatchReceipt::operator=(EmbeddedKeyDispatchReceipt&& other) noexcept
{
    if (this == &other)
        return *this;
    Reset();
    _embeddedHost           = other._embeddedHost;
    _controlHost            = other._controlHost;
    _owner                  = other._owner;
    _root                   = other._root;
    _ownerLifetime          = std::move(other._ownerLifetime);
    _rootLifetime           = std::move(other._rootLifetime);
    _attachmentRevision     = other._attachmentRevision;
    _focusOwnerEpoch        = other._focusOwnerEpoch;
    _sequence               = other._sequence;
    _virtualKey             = other._virtualKey;
    _ownerSupportsTextInput = other._ownerSupportsTextInput;
    _allowCharacter         = other._allowCharacter;
    _valid                  = other._valid;
    other.Reset();
    return *this;
}
struct GraphicsDevice::State
{
    DWORD thread = GetCurrentThreadId();
    wil::com_ptr_nothrow<ID3D11Device> device;
    wil::com_ptr_nothrow<ID2D1Factory1> factory;
    wil::com_ptr_nothrow<ID2D1Device> d2d;
    wil::com_ptr_nothrow<IDWriteFactory> write;
    wil::com_ptr_nothrow<ID3D11VertexShader> vs;
    wil::com_ptr_nothrow<ID3D11PixelShader> ps;
    wil::com_ptr_nothrow<ID3D11BlendState> blend;
    wil::com_ptr_nothrow<ID3D11RasterizerState> raster;
    wil::com_ptr_nothrow<ID3D11DepthStencilState> depth;
    wil::com_ptr_nothrow<ID3D11SamplerState> sampler;
};
GraphicsDevice::GraphicsDevice() : _state(std::make_unique<State>())
{
}
GraphicsDevice::~GraphicsDevice() = default;
ID3D11Device* GraphicsDevice::GetDevice() const noexcept
{
    return _state->device.get();
}
HRESULT GraphicsDevice::ClearCachedResources() noexcept
{
    if (_state->thread != GetCurrentThreadId())
        return RPC_E_WRONG_THREAD;
    if (_state->d2d)
    {
        // W9.2: DxUi's own Direct2D device on the application's D3D device; nothing is called on that device or its context.
        _state->d2d->ClearResources(0u);
        ++Detail::Work().memory.direct2dClears;
    }
    return S_OK;
}
HRESULT GraphicsDevice::Create(ID3D11Device* device, std::shared_ptr<GraphicsDevice>& result) noexcept
{
    if (! device || ! (device->GetCreationFlags() & D3D11_CREATE_DEVICE_BGRA_SUPPORT))
        return E_INVALIDARG;
    try
    {
        std::shared_ptr<GraphicsDevice> created(new GraphicsDevice);
        auto& s  = *created->_state;
        s.device = device;
        D2D1_FACTORY_OPTIONS options{};
        RETURN_IF_FAILED(Detail::CreateHostD2DFactory(options, s.factory.put()));
        wil::com_ptr_nothrow<IDXGIDevice> dxgi;
        RETURN_IF_FAILED(device->QueryInterface(IID_PPV_ARGS(dxgi.put())));
        RETURN_IF_FAILED(s.factory->CreateDevice(dxgi.get(), s.d2d.put()));
        RETURN_IF_FAILED(Detail::CreateHostWriteFactory(s.write.put()));
        RETURN_IF_FAILED(device->CreateVertexShader(g_DxUiCompositeVS, sizeof(g_DxUiCompositeVS), nullptr, s.vs.put()));
        RETURN_IF_FAILED(device->CreatePixelShader(g_DxUiCompositePS, sizeof(g_DxUiCompositePS), nullptr, s.ps.put()));
        D3D11_BLEND_DESC blend{};
        auto& target                 = blend.RenderTarget[0];
        target.BlendEnable           = TRUE;
        target.SrcBlend              = D3D11_BLEND_ONE;
        target.DestBlend             = D3D11_BLEND_INV_SRC_ALPHA;
        target.BlendOp               = D3D11_BLEND_OP_ADD;
        target.SrcBlendAlpha         = D3D11_BLEND_ONE;
        target.DestBlendAlpha        = D3D11_BLEND_INV_SRC_ALPHA;
        target.BlendOpAlpha          = D3D11_BLEND_OP_ADD;
        target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        RETURN_IF_FAILED(device->CreateBlendState(&blend, s.blend.put()));
        D3D11_RASTERIZER_DESC raster{};
        raster.FillMode        = D3D11_FILL_SOLID;
        raster.CullMode        = D3D11_CULL_NONE;
        raster.DepthClipEnable = TRUE;
        RETURN_IF_FAILED(device->CreateRasterizerState(&raster, s.raster.put()));
        D3D11_DEPTH_STENCIL_DESC depth{};
        depth.DepthEnable   = FALSE;
        depth.StencilEnable = FALSE;
        RETURN_IF_FAILED(device->CreateDepthStencilState(&depth, s.depth.put()));
        D3D11_SAMPLER_DESC sampler{};
        sampler.Filter   = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sampler.MaxLOD                                         = D3D11_FLOAT32_MAX;
        RETURN_IF_FAILED(device->CreateSamplerState(&sampler, s.sampler.put()));
        result = std::move(created);
        return S_OK;
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
}
namespace
{
constexpr uint8_t kCapturePrimaryButton = 1u;
constexpr uint8_t kCaptureMiddleButton  = 2u;

// The trace provider's input kind of one dispatched pointer action.
[[nodiscard]] Detail::Trace::InputKind TracePointerInputKind(PointerAction action) noexcept
{
    using Detail::Trace::InputKind;
    switch (action)
    {
        case PointerAction::Down:
        case PointerAction::MiddleDown: return InputKind::PointerDown;
        case PointerAction::Up:
        case PointerAction::MiddleUp: return InputKind::PointerUp;
        case PointerAction::Wheel: return InputKind::Wheel;
        case PointerAction::Leave: return InputKind::PointerLeave;
        case PointerAction::Cancel: return InputKind::PointerCancel;
        case PointerAction::Move:
        default: return InputKind::PointerMove;
    }
}
} // namespace
struct EmbeddedHost::State
{
    std::shared_ptr<GraphicsDevice> graphics;
    DWORD sharedStackThreadId = 0u; // the thread whose shared native device stack this attachment keeps (W2.4)
    EmbeddedCallbacks callbacks{};
    wil::com_ptr_nothrow<ID3D11Texture2D> texture;
    wil::com_ptr_nothrow<ID3D11ShaderResourceView> view;
    wil::com_ptr_nothrow<ID2D1Bitmap1> bitmap;
    UINT width = 0, height = 0;
    float dpi = 96;
    enum class PrepareCallPhase : uint8_t
    {
        Idle,
        Active,
        Preparing,
    };

    enum class SurfaceReadiness : uint8_t
    {
        Empty,
        ContentPending,
        // W10.2: the last preparation withheld its frame only because a control waits for a borrowed scheduler's work
        // item. Everything a pending content preparation allows stays allowed; the view asks for no turn of its own.
        ContentWaiting,
        LayoutPreparedStale,
        Coherent,
    };

    enum class WakeSchedule : uint8_t
    {
        None,
        PreparationRequested,
        DeferredForInput,
        RecoveryPending,
    };

    [[nodiscard]] bool PrepareCallActive() const noexcept
    {
        return prepareCallPhase != PrepareCallPhase::Idle;
    }

    [[nodiscard]] bool Preparing() const noexcept
    {
        return prepareCallPhase == PrepareCallPhase::Preparing;
    }

    [[nodiscard]] bool IsCoherent() const noexcept
    {
        return readiness == SurfaceReadiness::Coherent;
    }

    [[nodiscard]] bool HasInteractionLayout() const noexcept
    {
        return readiness == SurfaceReadiness::Coherent || readiness == SurfaceReadiness::LayoutPreparedStale;
    }

    [[nodiscard]] bool IsContentPending() const noexcept
    {
        return readiness == SurfaceReadiness::ContentPending || readiness == SurfaceReadiness::ContentWaiting;
    }

    // W10.2: the view waits for a work item at the revision that withheld the frame. Until something else changes the view,
    // it needs no preparation: the item's completion wakes it.
    [[nodiscard]] bool IsWaitingForWorkItem() const noexcept
    {
        return readiness == SurfaceReadiness::ContentWaiting && waitingRevision == revision;
    }

    void ResetSurfaceReadiness() noexcept
    {
        readiness = SurfaceReadiness::Empty;
    }

    // A refused PrepareInteraction withdraws the interaction layout it could not acknowledge. Pending or waiting content keeps
    // its state: its text input stays open and a waiting view still asks for no turn of its own.
    void DropInteractionLayout() noexcept
    {
        if (HasInteractionLayout())
            readiness = SurfaceReadiness::Empty;
    }

    void InvalidateCoherence() noexcept
    {
        if (readiness == SurfaceReadiness::Coherent)
            readiness = SurfaceReadiness::LayoutPreparedStale;
    }

    bool visible = true, dirty = true, zeroSized = false;
    PrepareCallPhase prepareCallPhase    = PrepareCallPhase::Idle;
    SurfaceReadiness readiness           = SurfaceReadiness::Empty;
    WakeSchedule wakeSchedule            = WakeSchedule::PreparationRequested;
    uint64_t waitingRevision             = 0u; // W10.2: the revision at which readiness became ContentWaiting.
    uint8_t captureButtons               = 0u; // Buttons held in the captured gesture a primary press began.
    uint64_t contentInteractionRevision  = 0u;
    uint64_t revision                    = 0;
    uint64_t preparedInteractionRevision = 0;
    uint64_t preparedResourceGeneration  = 0; // the host's resource generation of the last coherent paint (W4.10)
    EmbeddedStatistics stats{};
};
// A stack node borrows its host only for one synchronous input call. The UI-thread
// stack spans detach/reattach without changing EmbeddedHost's public object layout.
// It owns no allocation, timer or queued callback; another view remains independent.
class EmbeddedHost::InputScope final
{
public:
    explicit InputScope(EmbeddedHost& owner) noexcept
        : _owner(owner),
          _previous(_current),
          _outerCaptureScope(std::exchange(owner._host._contactCaptureScope, ControlHost::ContactCaptureKey{})),
          _delivery(owner._host, 0u, false)
    {
        // W5.8: an input call resolves a control's capture calls to the host's own, even one an application makes from inside a
        // secondary contact's handler; only that handler's own calls act on its contact's slot.
        _current = this;
    }
    ~InputScope() noexcept
    {
        _current                          = _previous;
        _owner._host._contactCaptureScope = _outerCaptureScope;
        if (! Active(_owner) && _owner._state && _owner._state->wakeSchedule == EmbeddedHost::State::WakeSchedule::DeferredForInput)
        {
            _owner._state->wakeSchedule = EmbeddedHost::State::WakeSchedule::None;
            _owner.RequestPreparation(static_cast<uint8_t>(Detail::Trace::FrameReason::InputWake));
        }
    }
    InputScope(const InputScope&)            = delete;
    InputScope& operator=(const InputScope&) = delete;
    InputScope(InputScope&&)                 = delete;
    InputScope& operator=(InputScope&&)      = delete;

    [[nodiscard]] static bool Active(const EmbeddedHost& owner) noexcept
    {
        for (auto* scope = _current; scope; scope = scope->_previous)
            if (&scope->_owner == &owner)
                return true;
        return false;
    }
    // W5.8 review 5 M-a: this input call delivers contact `id`'s event (its end when `ending`), for a menu loop a handler runs.
    void DeliverContact(uint32_t id, bool ending) noexcept
    {
        _delivery.Retarget(id, ending);
    }

private:
    EmbeddedHost& _owner;
    InputScope* _previous;
    ControlHost::ContactCaptureKey _outerCaptureScope;
    // What this input call delivers (W5.8 review 5 M-a): no contact, unless DispatchPointer names one.
    Detail::ContactDelivery _delivery;
    inline static thread_local InputScope* _current = nullptr;
};
EmbeddedHost::EmbeddedHost() = default;
EmbeddedHost::~EmbeddedHost()
{
    Detach();
}
HRESULT EmbeddedHost::Attach(std::shared_ptr<GraphicsDevice> graphics, EmbeddedCallbacks callbacks) noexcept
{
    const Failure::Scope failureScope;
    // The application's clock is required (API revision 6): without it, stamps taken between advances would be stale.
    if (_detaching || ! graphics || graphics->_state->thread != GetCurrentThreadId() || ! callbacks.nowTickMs)
        return E_INVALIDARG;
    if (_state)
        return HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED);
    try
    {
        _state = std::make_unique<State>();
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    ++_attachmentRevision;
    _state->callbacks = callbacks;
    // A new attachment brings its own application clock: its first tick sets the baseline. The timeline continues from the
    // clock the host read before, so a transition stamped then neither waits for it nor jumps.
    _host._animationTimelineMs     = (std::max)(_host._animationTimelineMs, _host.GetAnimationTickMs());
    _host._animationTimelineRebase = true;
    _host._embedded                = true;
    PaintTreeAccess::AdvanceAttachmentEpoch(_host);
    _host._embeddedContext         = this;
    _host._embeddedInvalidate      = &InvalidateThunk;
    _host._embeddedNowTickMs       = callbacks.nowTickMs;
    _host._embeddedClockContext    = callbacks.context;
    _host._attachmentOwnerThreadId = GetCurrentThreadId();
    // W2.4: while attached, this thread keeps its native popups' shared device stack between menus (native-host state).
    NoteEmbeddedHostAttachedToThread(_host._attachmentOwnerThreadId);
    _state->sharedStackThreadId = _host._attachmentOwnerThreadId;
    const auto hr               = ReplaceDevice(std::move(graphics));
    if (FAILED(hr))
        Detach();
    else
        // Attach starts dirty: the caller supplies the first Prepare. Resource
        // replacement released its surface state, not an application wakeup.
        _state->wakeSchedule = State::WakeSchedule::PreparationRequested;
    return hr;
}
void EmbeddedHost::Detach() noexcept
{
    if (! _state || _detaching)
        return;
    _detaching                 = true;
    const auto finishDetach    = wil::scope_exit([this]() noexcept { _detaching = false; });
    State* const attachedState = _state.get();
    ++_attachmentRevision;
    ++_operationRevision;
    DisconnectAccessibility();
    CancelPointer();
    CancelTextInput();
    _host._embeddedInvalidate = nullptr;
    _host._embeddedContext    = nullptr;
    PaintTreeAccess::AdvanceAttachmentEpoch(_host);
    _host.Detach();
    _host._embedded                  = false;
    _host._embeddedViewHiddenOrEmpty = false;
    _host._embeddedPublishedWake     = {};
    _host._embeddedNowTickMs         = nullptr;
    _host._embeddedClockContext      = nullptr;
    _textInputRevision += attachedState->revision + 1;
    const DWORD sharedStackThreadId = attachedState->sharedStackThreadId;
    _state.reset();
    if (sharedStackThreadId != 0u)
        NoteEmbeddedHostDetachedFromThread(sharedStackThreadId);
}
HRESULT EmbeddedHost::ReplaceDevice(std::shared_ptr<GraphicsDevice> graphics) noexcept
{
    const Failure::Scope failureScope;
    if (! _state || _detaching || _replacingDevice || ! graphics || graphics->_state->thread != GetCurrentThreadId())
        return E_INVALIDARG;
    State* const attachedState        = _state.get();
    const uint64_t attachmentRevision = _attachmentRevision;
    const uint64_t operationRevision  = ++_operationRevision;
    _replacingDevice                  = true;
    const auto finishReplacement      = wil::scope_exit([this]() noexcept { _replacingDevice = false; });
    const auto attachmentIsCurrent    = [&]() noexcept { return _state.get() == attachedState && _attachmentRevision == attachmentRevision && ! _detaching; };
    const auto operationIsCurrent     = [&]() noexcept { return attachmentIsCurrent() && _operationRevision == operationRevision; };
    auto& g                           = *graphics->_state;
    wil::com_ptr_nothrow<ID2D1DeviceContext> context;
    RETURN_IF_FAILED(CountedCreateDeviceContext(g.d2d, D2D1_DEVICE_CONTEXT_OPTIONS_NONE, context.put()));
    ReleaseSurface();
    if (! operationIsCurrent())
        return E_ABORT;
    // ReleaseSurface already cancelled visual preparation. Content cancellation can retire this attachment as well.
    _host.CancelPreparedContent();
    if (! operationIsCurrent())
        return E_ABORT;
    _host.DiscardDeviceResources(false);
    auto& s              = *attachedState;
    _host._d3dDevice     = g.device.get();
    _host._d2dFactory    = g.factory.get();
    _host._d2dDevice     = g.d2d.get();
    _host._dwriteFactory = g.write.get();
    g.device->GetImmediateContext(_host._d3dContext.put());
    _host._d2dContext = std::move(context);
    _host.ResetTextRenderingBinding();
    _host._d2dContext->SetUnitMode(D2D1_UNIT_MODE_DIPS);
    _host._d2dContext->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    s.graphics = std::move(graphics);
    ++_host._typographyRevision;
    // Text measured through the old factory no longer counts: the next preparation lays the content out again, as a DPI
    // change does, instead of keeping the old geometry until some other change asks for layout.
    if (_host._root)
        ControlModelQueryAccess::RequestIntrinsicLayoutOfTree(*_host._root);
    if (! operationIsCurrent())
        return E_ABORT;
    if (! _host.EnsureDeviceIndependentResources())
        return E_FAIL;
    _host.RecreateBrushCache();
    if (s.PrepareCallActive())
    {
        // This frame belongs to the retired resource epoch. Queue one owner
        // wake for the replacement; the retiring frame must not retry it.
        s.wakeSchedule = State::WakeSchedule::RecoveryPending;
    }
    else
        s.wakeSchedule = State::WakeSchedule::None;
    return S_OK;
}
void EmbeddedHost::InvalidateThunk(void* context) noexcept
{
    // The host's invalidation: its paint region already says what to repaint (W4.10), so this marks no more than dirty.
    auto* const view = static_cast<EmbeddedHost*>(context);
    if (! view->_state)
        return;
    view->_state->dirty = true;
    ++view->_state->revision;
    view->RequestPreparation(static_cast<uint8_t>(Detail::Trace::FrameReason::Invalidate));
}
void EmbeddedHost::MarkDirty() noexcept
{
    if (! _state)
        return;
    auto& s = *_state;
    s.dirty = true;
    ++s.revision;
    // The application asks for a repaint without naming a control: the whole surface (W4.10).
    PaintExtentAccess::MarkFull(_host);
    RequestPreparation(static_cast<uint8_t>(Detail::Trace::FrameReason::Invalidate));
}
HRESULT EmbeddedHost::SetTextRenderingMonitor(HMONITOR monitor) noexcept
{
    if (_detaching || _replacingDevice)
        return E_UNEXPECTED;
    if (_state && _state->graphics && _state->graphics->_state->thread != GetCurrentThreadId())
        return RPC_E_WRONG_THREAD;
    // The parameters are read again at the next preparation, which repaints with them.
    _host._textRenderingMonitor     = monitor;
    _host._textRenderingParamsStale = true;
    MarkDirty();
    return S_OK;
}
void EmbeddedHost::RequestPreparation(uint8_t traceFrameReason) noexcept
{
    if (! _state || _detaching || _replacingDevice || ! _state->visible || _state->zeroSized || _state->Preparing() ||
        _state->wakeSchedule == State::WakeSchedule::PreparationRequested || ! _state->callbacks.requestPreparation)
        return;
    if (InputScope::Active(*this))
    {
        _state->wakeSchedule = State::WakeSchedule::DeferredForInput;
        return;
    }
    // Dirty pixels and an outstanding notification are different states. A
    // cooperative turn can consume a wakeup while the surface remains dirty.
    _state->wakeSchedule = State::WakeSchedule::PreparationRequested;
    if (Detail::Trace::Listening()) [[unlikely]]
        Detail::Trace::FrameRequested(_host._trace, static_cast<Detail::Trace::FrameReason>(traceFrameReason));
    _state->callbacks.requestPreparation(_state->callbacks.context);
}
void EmbeddedHost::ReleaseSurface() noexcept
{
    if (! _state)
        return;
    State* const attachedState        = _state.get();
    const uint64_t attachmentRevision = _attachmentRevision;
    const uint64_t operationRevision  = _operationRevision;
    const auto operationIsCurrent     = [&]() noexcept
    { return _state.get() == attachedState && _attachmentRevision == attachmentRevision && _operationRevision == operationRevision && ! _detaching; };
    // Hiding and surface loss end any pointer event: no hit result outlives the surface it was found on.
    _host.EndPointerHitEvent();
    if (HitRevisionSiteLive(HitRevisionSite::SurfaceLoss))
        _host.AdvanceHitRevision();
    DisconnectAccessibility();
    if (! operationIsCurrent())
        return;
    CancelPointer();
    if (! operationIsCurrent())
        return;
    // Surface loss retires composition and all issued input receipts, but the
    // still-owned logical focus is restored when a visible surface is prepared.
    ++_textInputRevision;
    _host.DeactivateTextInput();
    if (! operationIsCurrent())
        return;
    auto& s = *attachedState;
    // Drop the borrowed D2D target before the bitmap so no context reference keeps the texture alive.
    if (_host._d2dContext && _host._d2dContext.get() != _host._embeddedActivePaintContext)
        _host._d2dContext->SetTarget(nullptr);
    s.bitmap.reset();
    s.view.reset();
    s.texture.reset();
    s.width = s.height   = 0;
    s.stats.surfaceBytes = 0;
    s.ResetSurfaceReadiness();
    s.wakeSchedule = State::WakeSchedule::None;
    s.dirty        = true;
    // A view without a surface paints nothing, so it keeps no retained text layout either, nor a backdrop pyramid (W5.12).
    TextLayoutCacheAccess::Release(_host);
    SurfaceBackdropAccess::Release(_host);
    // This is deliberately the final operation: visual cancellation can invoke
    // arbitrary control callbacks, including detaching this EmbeddedHost.
    _host.CancelPreparedVisualContent();
}
void EmbeddedHost::SetVisible(bool visible) noexcept
{
    const Failure::Scope failureScope;
    if (! _state || _detaching || _state->visible == visible)
        return;
    State* const attachedState        = _state.get();
    const uint64_t attachmentRevision = _attachmentRevision;
    const uint64_t operationRevision  = ++_operationRevision;
    const auto attachmentIsCurrent    = [&]() noexcept { return _state.get() == attachedState && _attachmentRevision == attachmentRevision && ! _detaching; };
    const auto operationIsCurrent     = [&]() noexcept { return attachmentIsCurrent() && _operationRevision == operationRevision; };
    attachedState->visible            = visible;
    _host._embeddedViewHiddenOrEmpty  = ! visible || attachedState->zeroSized;
    if (! visible)
    {
        if (attachedState->wakeSchedule == State::WakeSchedule::RecoveryPending)
            attachedState->wakeSchedule = State::WakeSchedule::None;
        ReleaseSurface();
        if (! operationIsCurrent())
            return;
        // Nothing paints while the view is hidden, so its controls return what painting rebuilds (a Grid's text layouts).
        if (_host._root)
            _host._root->OnHidden();
        // The schedule is held while hidden: the request is None, and nothing is ticked. A tooltip still waiting to
        // show is dropped (its pointer is not known when the view returns); a shown tooltip's hide waits on the timeline.
        if (! operationIsCurrent())
            return;
        _host.DropPendingTooltipShowWhileHidden();
    }
    else
    {
        // The timeline does not count the hidden time: the next tick sets its baseline, so held deadlines keep their
        // place on it and fire when it reaches them.
        // A focused caret is shown at once and restarts its blink when the view returns.
        // The visibility wake below tells the application of the held schedule.
        _host.RearmCaret();
        _host._embeddedPublishedWake   = _host.GetFrameScheduleWake();
        _host._animationTimelineRebase = true;
        _state->dirty                  = true;
        if (_state->PrepareCallActive())
            _state->wakeSchedule = State::WakeSchedule::RecoveryPending;
        else
            RequestPreparation(static_cast<uint8_t>(Detail::Trace::FrameReason::Visibility));
    }
}
bool EmbeddedHost::NeedsPreparation() const noexcept
{
    // W10.2: a view whose only remaining work is a borrowed scheduler's item needs no preparation until that item completes.
    const bool waiting = _state && _state->IsWaitingForWorkItem();
    return _state && _state->visible && ! _state->zeroSized && ((_state->dirty && ! waiting) || _host._pendingStages.visual);
}
EmbeddedAnimationRequest EmbeddedHost::RequestFromSchedule(ControlHost::FrameScheduleWake& reported) const noexcept
{
    using Kind = EmbeddedAnimationRequest::Kind;
    reported   = {};
    if (! _state || ! _state->visible || _state->zeroSized)
        return {};
    // The schedule's next wake, read from the held requests (no tree walk), is on the view's timeline; the application's
    // clock runs beside it from the last supplied tick, so a deadline is that tick plus what the timeline still lacks.
    const ControlHost::FrameScheduleWake wake = _host.GetFrameScheduleWake();
    switch (wake.kind)
    {
        case ControlHost::FrameScheduleWake::Kind::None: return {};
        case ControlHost::FrameScheduleWake::Kind::Continuous: reported = wake; return {Kind::Continuous, 0u};
        case ControlHost::FrameScheduleWake::Kind::Deadline: break;
    }
    // After a pause the next tick only sets the baseline, and the application's clock is not known until it does: due now.
    if (_host._animationTimelineRebase)
    {
        reported = wake;
        return {Kind::Deadline, 0u};
    }
    const uint64_t timelineMs = _host._animationTimelineMs;
    const uint64_t suppliedMs = _host._lastSuppliedAnimationTickMs;
    if (wake.dueTickMs <= timelineMs)
    {
        reported = wake;
        return {Kind::Deadline, suppliedMs};
    }
    // A deadline the application's clock cannot reach (it would pass the end of the clock's range) is never due: reporting it
    // at UINT64_MAX would make a correct loop at the top of the clock advance with a zero sleep forever. It is None, and a
    // sooner need still calls requestPreparation.
    const uint64_t aheadMs = wake.dueTickMs - timelineMs;
    if (aheadMs >= UINT64_MAX - suppliedMs)
        return {};
    reported = wake;
    return {Kind::Deadline, suppliedMs + aheadMs};
}
EmbeddedAnimationRequest EmbeddedHost::GetAnimationRequest() const noexcept
{
    // Between advances the view's timeline follows the application's clock, so the deadline it reports is measured from now.
    // Inside an advance (a callback that advance raised) the due requests are being ticked: nothing is recorded, and the
    // advance's return value is the request to use.
    if (_host._tickWakeFrame)
    {
        ControlHost::FrameScheduleWake ignored;
        return RequestFromSchedule(ignored);
    }
    if (_state && _state->visible && ! _state->zeroSized)
        _host.FollowEmbeddedApplicationClock();
    ControlHost::FrameScheduleWake reported;
    const EmbeddedAnimationRequest request = RequestFromSchedule(reported);
    // The application now sleeps on this request: a later need sooner than it calls requestPreparation (review F2).
    _host._embeddedPublishedWake = reported;
    return request;
}
EmbeddedAnimationRequest EmbeddedHost::AdvanceAnimation(uint64_t tick) noexcept
{
    const Failure::Scope failureScope;
    if (ControlHost::FrameScheduleWake ignored; RequestFromSchedule(ignored).kind == EmbeddedAnimationRequest::Kind::None)
        return {};
    // The timeline counts the time between ticks the view asked for: the first tick after a pause sets the baseline,
    // and a tick that goes back adds nothing.
    if (! _host._animationTimelineRebase && tick > _host._lastSuppliedAnimationTickMs)
    {
        const uint64_t deltaMs     = tick - _host._lastSuppliedAnimationTickMs;
        const uint64_t remainingMs = (std::numeric_limits<uint64_t>::max)() - _host._animationTimelineMs;
        _host._animationTimelineMs = deltaMs > remainingMs ? (std::numeric_limits<uint64_t>::max)() : _host._animationTimelineMs + deltaMs;
    }
    _host._lastSuppliedAnimationTickMs = tick;
    _host._animationTimelineRebase     = false;
    const uint64_t nowTickMs           = _host._animationTimelineMs;
    // The request this advance returns is the one the application now sleeps on (review F2).
    const auto ReportRequest = [this]() noexcept
    {
        ControlHost::FrameScheduleWake reported;
        const EmbeddedAnimationRequest request = RequestFromSchedule(reported);
        _host._embeddedPublishedWake           = reported;
        return request;
    };
    ++Detail::Work().wakes.embeddedAdvance;
    if (Detail::Trace::Listening()) [[unlikely]]
        Detail::Trace::Wake(Detail::Trace::WakeSource::EmbeddedAdvance, Detail::Trace::HostIdOf(_host._trace));
    // An advance before the earliest deadline has nothing due: it runs no wake at all (no Tick, no supplemental-tooltip
    // target walk) and returns the same deadline.
    if (const ControlHost::FrameScheduleWake wake = _host.GetFrameScheduleWake();
        wake.kind == ControlHost::FrameScheduleWake::Kind::Deadline && wake.dueTickMs > nowTickMs)
    {
        return ReportRequest();
    }
    // Ticks dirty the view only through control invalidation; an idle tick leaves a clean surface clean. Only the due
    // requests are ticked.
    if (! _host.RunScheduledTicks(nowTickMs))
        return {};
    // A Tick may have hidden, detached or destroyed this view's tree: the request is read again from what is left.
    return ReportRequest();
}
#if DXUI_ENABLE_DIAGNOSTICS
namespace
{
// The frame verifier of paint regions and culling (W4.10): a test hook, dormant until a test program turns it on
// (RetainedCaches.Tests.Hooks.h). It owns nothing between preparations: its scratch surface is made and released per check.
std::atomic<bool> g_paintRegionVerification{false};
std::atomic<uint64_t> g_paintRegionVerified{0u};
std::atomic<uint64_t> g_paintRegionMismatches{0u};
std::atomic<Detail::PaintRegionMismatchObserver> g_paintRegionMismatchObserver{nullptr};
// Differences gone after one repaint, a failure counted apart (RetainedCaches.Tests.Hooks.h, SetPaintRegionTransientObserverForTest).
std::atomic<uint64_t> g_paintRegionTransients{0u};
std::atomic<Detail::PaintRegionMismatchObserver> g_paintRegionTransientObserver{nullptr};

[[nodiscard]] HRESULT ReadTexturePixels(ID3D11Device& device, ID3D11Texture2D& texture, std::vector<uint8_t>& pixels) noexcept
{
    try
    {
        D3D11_TEXTURE2D_DESC desc{};
        texture.GetDesc(&desc);
        desc.BindFlags      = 0u;
        desc.MiscFlags      = 0u;
        desc.Usage          = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        wil::com_ptr_nothrow<ID3D11Texture2D> staging;
        RETURN_IF_FAILED(device.CreateTexture2D(&desc, nullptr, staging.put()));
        wil::com_ptr_nothrow<ID3D11DeviceContext> context;
        device.GetImmediateContext(context.put());
        context->CopyResource(staging.get(), &texture);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        RETURN_IF_FAILED(context->Map(staging.get(), 0u, D3D11_MAP_READ, 0u, &mapped));
        const auto unmap = wil::scope_exit([&]() noexcept { context->Unmap(staging.get(), 0u); });
        pixels.resize(static_cast<size_t>(desc.Width) * desc.Height * 4u);
        for (UINT row = 0u; row < desc.Height; ++row)
            std::copy_n(static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(mapped.RowPitch) * row,
                        static_cast<size_t>(desc.Width) * 4u,
                        pixels.data() + static_cast<size_t>(row) * desc.Width * 4u);
        return S_OK;
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
}

} // namespace
std::string Detail::DescribeDifferenceGoneAfterRepaint(const std::string& firstDifference)
{
    return std::format("a difference gone after one repaint (a failure, counted apart from mismatches): {}. Its known causes: a Paint that "
                       "changes what the next paint draws (state a paint keeps, so the frame, its reference and the repaint each draw "
                       "something else), or a font face and size first used moments before, which Windows was once seen to rasterize "
                       "differently for a fraction of a second (paint that text once before verified frames draw it)",
                       firstDifference);
}
// The path of class names to the deepest visible control whose bounds hold `point` (DIPs of `parent`'s children's space),
// through scroll offsets: a mismatch report's hint at what drew the first differing pixel.
void Detail::DescribeControlAt(const Control& control, D2D1_POINT_2F point, std::string& path)
{
    const D2D1_RECT_F bounds = control.GetBounds();
    if (! control.IsVisible() || point.x < bounds.left || point.y < bounds.top || point.x >= bounds.right || point.y >= bounds.bottom)
        return;
    path += path.empty() ? "" : " > ";
    path += typeid(control).name();
    if (const auto* scroll = dynamic_cast<const ScrollPanel*>(&control))
        point.y += Detail::ScrollFeelAccess::DrawnScrollOffset(*scroll);
    for (size_t index = control.GetLogicalChildCount(); index-- > 0u;)
        if (const Control* child = control.GetLogicalChild(index))
        {
            const size_t before = path.size();
            DescribeControlAt(*child, point, path);
            if (path.size() != before)
                return;
        }
}
namespace
{

// Paints the scene again, whole, with regions and culling off, into a scratch surface of the same size and DPI, and compares
// it with the frame `surface` holds. `paintWhole` is the preparation's own paint of the whole view; `repaintFrame` paints the
// frame again as it was painted (its rectangles, or whole), into `target`, between BeginDraw and EndDraw. A frame that differs
// is painted again, into a copy of the frame, and checked once more: a difference gone then is reported as such, apart from a
// mismatch (RetainedCaches.Tests.Hooks.h).
template <typename Region, typename PaintWhole, typename RepaintFrame>
void VerifyPaintedFrame(ControlHost& host,
                        ID2D1DeviceContext& dc,
                        ID3D11Device& device,
                        ID3D11Texture2D* surface,
                        ID2D1Bitmap1* target,
                        float dpi,
                        const Region& region,
                        bool regionFrame,
                        const PaintWhole& paintWhole,
                        const RepaintFrame& repaintFrame) noexcept
{
    if (! surface || ! target)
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
        std::string firstDifference;
        for (int attempt = 0; attempt < 2; ++attempt)
        {
            std::vector<uint8_t> frame, reference;
            D3D11_TEXTURE2D_DESC desc{};
            surface->GetDesc(&desc);
            wil::com_ptr_nothrow<ID3D11Texture2D> repainted;
            if (attempt == 1)
            {
                // The frame once more, as it was painted (regions and culling on), with the run's state kept as the verification
                // scope keeps it and nothing asked of the run (Detail::VerifierPaintDropsRequests). It paints into a copy of the
                // frame, never into the view's surface: the verifier never changes what the view presents.
                const PaintExtentAccess::VerificationScope repainting(host);
                Detail::g_paintVerificationActive = false;
                Detail::g_verifierRepaintActive   = true;
                const auto restoreVerifying       = wil::scope_exit([]() noexcept
                {
                    Detail::g_verifierRepaintActive   = false;
                    Detail::g_paintVerificationActive = true;
                });
                if (FAILED(device.CreateTexture2D(&desc, nullptr, repainted.put())))
                    return;
                wil::com_ptr_nothrow<ID3D11DeviceContext> context;
                device.GetImmediateContext(context.put());
                context->CopyResource(repainted.get(), surface);
                wil::com_ptr_nothrow<IDXGISurface> repaintedSurface;
                if (FAILED(repainted->QueryInterface(IID_PPV_ARGS(repaintedSurface.put()))))
                    return;
                const auto properties = D2D1::BitmapProperties1(
                    D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, D2D1::PixelFormat(desc.Format, D2D1_ALPHA_MODE_PREMULTIPLIED), dpi, dpi);
                wil::com_ptr_nothrow<ID2D1Bitmap1> bitmap;
                if (FAILED(CountedCreateBitmapFromDxgiSurface(&dc, repaintedSurface.get(), &properties, bitmap.put())))
                    return;
                dc.SetTarget(bitmap.get());
                const auto restoreTarget = wil::scope_exit([&]() noexcept { dc.SetTarget(target); });
                dc.BeginDraw();
                dc.SetTransform(D2D1::Matrix3x2F::Identity());
                const bool painted = repaintFrame();
                if (FAILED(Detail::EndDrawNative(&dc)) || ! painted)
                    return;
            }
            {
                const PaintExtentAccess::VerificationScope verifying(host);
                wil::com_ptr_nothrow<ID3D11Texture2D> scratch;
                if (FAILED(device.CreateTexture2D(&desc, nullptr, scratch.put())))
                    return;
                wil::com_ptr_nothrow<IDXGISurface> scratchSurface;
                if (FAILED(scratch->QueryInterface(IID_PPV_ARGS(scratchSurface.put()))))
                    return;
                const auto properties = D2D1::BitmapProperties1(
                    D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, D2D1::PixelFormat(desc.Format, D2D1_ALPHA_MODE_PREMULTIPLIED), dpi, dpi);
                wil::com_ptr_nothrow<ID2D1Bitmap1> bitmap;
                if (FAILED(CountedCreateBitmapFromDxgiSurface(&dc, scratchSurface.get(), &properties, bitmap.put())))
                    return;
                dc.SetTarget(bitmap.get());
                const auto restoreTarget = wil::scope_exit([&]() noexcept { dc.SetTarget(target); });
                dc.BeginDraw();
                dc.SetTransform(D2D1::Matrix3x2F::Identity());
                const bool painted = paintWhole();
                if (FAILED(Detail::EndDrawNative(&dc)) || ! painted)
                    return;
                if (FAILED(ReadTexturePixels(device, repainted ? *repainted : *surface, frame)) || FAILED(ReadTexturePixels(device, *scratch, reference)))
                    return;
            }
            if (attempt == 0)
                g_paintRegionVerified.fetch_add(1u, std::memory_order_relaxed);
            if (frame.size() != reference.size())
                return;
            uint64_t differing = 0u;
            UINT left = desc.Width, top = desc.Height, right = 0u, bottom = 0u;
            size_t first = 0u;
            for (size_t offset = 0u; offset + 4u <= frame.size(); offset += 4u)
            {
                if (std::memcmp(&frame[offset], &reference[offset], 4u) == 0)
                    continue;
                const UINT x = static_cast<UINT>((offset / 4u) % desc.Width), y = static_cast<UINT>((offset / 4u) / desc.Width);
                if (differing++ == 0u)
                    first = offset;
                left   = (std::min)(left, x);
                top    = (std::min)(top, y);
                right  = (std::max)(right, x + 1u);
                bottom = (std::max)(bottom, y + 1u);
            }
            if (differing == 0u)
            {
                // Gone after the repaint: a failure of its own kind, counted and passed to its own observer, never a mismatch.
                if (attempt == 1)
                    Detail::NotePaintRegionTransientForTest(Detail::DescribeDifferenceGoneAfterRepaint(firstDifference).c_str());
                return;
            }
            std::string rects;
            if (regionFrame)
                for (size_t index = 0u; index < region.count; ++index)
                    rects +=
                        std::format(" [{},{},{},{})", region.rects[index].left, region.rects[index].top, region.rects[index].right, region.rects[index].bottom);
            const auto bgra = [](const std::vector<uint8_t>& pixels, size_t offset)
            { return std::format("{:02X}{:02X}{:02X}{:02X}", pixels[offset], pixels[offset + 1u], pixels[offset + 2u], pixels[offset + 3u]); };
            std::string under;
            if (const Control* root = host.GetRoot())
                Detail::DescribeControlAt(*root,
                                          D2D1::Point2F((static_cast<float>((first / 4u) % desc.Width) + 0.5f) * 96.0f / dpi,
                                                        (static_cast<float>((first / 4u) / desc.Width) + 0.5f) * 96.0f / dpi),
                                          under);
            const std::string description =
                std::format("W4.10 frame verifier: {} pixels differ inside [{},{},{},{}) of a {}x{} frame at {} DPI ({}{}); first ({},{}) frame {} whole {}, "
                            "under {}",
                            differing,
                            left,
                            top,
                            right,
                            bottom,
                            desc.Width,
                            desc.Height,
                            dpi,
                            regionFrame ? "region frame, rectangles" : "whole frame with culling",
                            rects,
                            (first / 4u) % desc.Width,
                            (first / 4u) / desc.Width,
                            bgra(frame, first),
                            bgra(reference, first),
                            under.empty() ? std::string("no control") : under);
            if (attempt == 0)
            {
                firstDifference = description;
                continue;
            }
            g_paintRegionMismatches.fetch_add(1u, std::memory_order_relaxed);
            if (const auto observer = g_paintRegionMismatchObserver.load(std::memory_order_acquire))
                observer(description.c_str());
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
} // namespace
namespace Detail
{
void SetPaintRegionVerificationForTest(bool verify) noexcept
{
    g_paintRegionVerification.store(verify, std::memory_order_release);
}
bool GetPaintRegionVerificationForTest() noexcept
{
    return g_paintRegionVerification.load(std::memory_order_acquire);
}
void GetPaintRegionVerificationTotalsForTest(uint64_t& verified, uint64_t& mismatches) noexcept
{
    verified   = g_paintRegionVerified.load(std::memory_order_relaxed);
    mismatches = g_paintRegionMismatches.load(std::memory_order_relaxed);
}
void SetPaintRegionMismatchObserverForTest(PaintRegionMismatchObserver observer) noexcept
{
    g_paintRegionMismatchObserver.store(observer, std::memory_order_release);
}
void NotePaintRegionVerificationForTest(const char* mismatch) noexcept
{
    if (! mismatch)
    {
        g_paintRegionVerified.fetch_add(1u, std::memory_order_relaxed);
        return;
    }
    g_paintRegionMismatches.fetch_add(1u, std::memory_order_relaxed);
    if (const auto observer = g_paintRegionMismatchObserver.load(std::memory_order_acquire))
        observer(mismatch);
}
void SetPaintRegionTransientObserverForTest(PaintRegionMismatchObserver observer) noexcept
{
    g_paintRegionTransientObserver.store(observer, std::memory_order_release);
}
uint64_t GetPaintRegionTransientsForTest() noexcept
{
    return g_paintRegionTransients.load(std::memory_order_relaxed);
}
void NotePaintRegionTransientForTest(const char* description) noexcept
{
    g_paintRegionTransients.fetch_add(1u, std::memory_order_relaxed);
    if (const auto observer = g_paintRegionTransientObserver.load(std::memory_order_acquire))
        observer(description);
}
} // namespace Detail
#endif
HRESULT EmbeddedHost::Prepare(UINT width, UINT height, float dpi) noexcept
{
    const Failure::Scope failureScope;
    if (! _state || ! _state->graphics || _detaching || _replacingDevice)
        return E_UNEXPECTED;
    State* const attachedState        = _state.get();
    const uint64_t attachmentRevision = _attachmentRevision;
    const uint64_t operationRevision  = _operationRevision;
    const auto attachmentIsCurrent    = [&]() noexcept { return _state.get() == attachedState && _attachmentRevision == attachmentRevision; };
    const auto preparationIsCurrent   = [&]() noexcept
    { return attachmentIsCurrent() && _operationRevision == operationRevision && ! _detaching && ! _replacingDevice; };
    auto& s                  = *attachedState;
    const auto graphicsOwner = s.graphics;
    if (! graphicsOwner)
        return E_UNEXPECTED;
    auto& g = *graphicsOwner->_state;
    if (g.thread != GetCurrentThreadId())
        return RPC_E_WRONG_THREAD;
    if (s.PrepareCallActive())
        return E_UNEXPECTED;
    s.prepareCallPhase = State::PrepareCallPhase::Preparing;
    // Keep the recursive-call guard set while the scheduling callback runs.
    // The callback may detach or replace this attachment, so only clear the
    // captured state when its attachment identity still matches on unwind.
    const auto finishPrepareCall = wil::scope_exit([&]() noexcept
    {
        if (_state.get() == attachedState && _attachmentRevision == attachmentRevision)
            attachedState->prepareCallPhase = State::PrepareCallPhase::Idle;
    });
    bool requestAfterPreparation = false;
    auto observedRevision        = s.revision;
    const auto finishPreparation = wil::scope_exit([&]
    {
        if (! attachmentIsCurrent())
            return;
        s.prepareCallPhase = State::PrepareCallPhase::Active;
        // Never invoke application scheduling while a control paint or layout
        // callback is still on the stack. A new reentrant request is distinct
        // from automatically retrying the same failed work.
        const bool recoveryWake = s.wakeSchedule == State::WakeSchedule::RecoveryPending;
        if (recoveryWake)
            s.wakeSchedule = State::WakeSchedule::None;
        const bool currentVisibleOperation = attachmentIsCurrent() && ! _detaching && ! _replacingDevice && s.visible && ! s.zeroSized;
        const bool request =
            currentVisibleOperation && (recoveryWake || (preparationIsCurrent() && (requestAfterPreparation || s.revision != observedRevision)));
        if (request)
            RequestPreparation(static_cast<uint8_t>(recoveryWake ? Detail::Trace::FrameReason::Recovery : Detail::Trace::FrameReason::Continuation));
    });
    if (s.wakeSchedule != State::WakeSchedule::RecoveryPending)
        s.wakeSchedule = State::WakeSchedule::None;
    // Leaves ContentPending and, since W10.2, ContentWaiting: this preparation decides again whether a control still waits.
    if (s.IsContentPending())
        s.ResetSurfaceReadiness();
    const bool wasZeroSized          = s.zeroSized;
    s.zeroSized                      = ! width || ! height;
    _host._embeddedViewHiddenOrEmpty = ! s.visible || s.zeroSized;
    if (s.zeroSized != wasZeroSized)
        _host._animationTimelineRebase = true;
    if (! s.visible || s.zeroSized)
    {
        // Neither state holds a surface; the next visible sized preparation allocates one.
        ReleaseSurface();
        if (! preparationIsCurrent())
            return E_ABORT;
        if (s.zeroSized && ! wasZeroSized && _host._root)
            _host._root->OnHidden();
        if (! preparationIsCurrent())
            return E_ABORT;
        // W5.4: a tooltip's fade in flight lands with the size, as when the view is hidden, and the schedule forgets the frames
        // it asked for. A tooltip still waiting to show is kept: the view is paused, and its delay goes on at the next size.
        if (s.zeroSized && ! wasZeroSized && _host._tooltipLayer.IsFading())
        {
            _host._tooltipLayer.LandFade();
            _host.OnTooltipScheduleChanged();
        }
        return S_FALSE;
    }
    if (! std::isfinite(dpi) || dpi < 48 || dpi > 768 || width > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION || height > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION)
    {
        s.ResetSurfaceReadiness();
        CancelPointer();
        return E_INVALIDARG;
    }
    const uint64_t bytes = uint64_t(width) * height * 4;
    if (bytes > 64ull * 1024 * 1024)
    {
        s.ResetSurfaceReadiness();
        CancelPointer();
        return E_OUTOFMEMORY;
    }
    const bool geometryChanged = s.preparedInteractionRevision != _host._interactionRevision;
    const bool targetChanged   = s.width && (width != s.width || height != s.height || dpi != s.dpi);
    // Sibling pane layout during a splitter drag changes the interaction revision. The captured control is still
    // the drag target, so that revision must not snap the drag back. A new view size, or a capture whose control
    // is gone, hidden or disabled, still cancels.
    if (targetChanged || (geometryChanged && ! CapturedDragContinues()))
    {
        CancelPointer();
        if (! preparationIsCurrent())
            return E_ABORT;
    }
    if (! s.dirty && ! _host._pendingStages.visual && s.IsCoherent() && width == s.width && height == s.height && dpi == s.dpi)
        return S_FALSE;
    // W4.10: a preparation may repaint only the host's paint region when the surface still holds the previous coherent frame
    // at the same size, scale and device. Anything else repaints the whole surface.
    const bool surfaceReusable = s.IsCoherent() && s.texture && width == s.width && height == s.height && dpi == s.dpi &&
                                 s.preparedResourceGeneration == _host._resourceGeneration && ! IsFreshPreparationForTest();
    s.ResetSurfaceReadiness();
    s.dirty = true;
    try
    {
        FrameStage preparationStage = FrameStage::Idle;
        FrameStageScope updateStage(preparationStage, FrameStage::Update);
        if (width != s.width || height != s.height || ! s.texture)
        {
            wil::com_ptr_nothrow<ID3D11Texture2D> texture;
            wil::com_ptr_nothrow<ID3D11ShaderResourceView> view;
            wil::com_ptr_nothrow<ID2D1Bitmap1> bitmap;
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width            = width;
            desc.Height           = height;
            desc.MipLevels        = 1;
            desc.ArraySize        = 1;
            desc.Format           = DXGI_FORMAT_B8G8R8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.Usage            = D3D11_USAGE_DEFAULT;
            desc.BindFlags        = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            RETURN_IF_FAILED(g.device->CreateTexture2D(&desc, nullptr, texture.put()));
            RETURN_IF_FAILED(g.device->CreateShaderResourceView(texture.get(), nullptr, view.put()));
            wil::com_ptr_nothrow<IDXGISurface> surface;
            RETURN_IF_FAILED(texture->QueryInterface(IID_PPV_ARGS(surface.put())));
            auto properties = D2D1::BitmapProperties1(
                D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, D2D1::PixelFormat(desc.Format, D2D1_ALPHA_MODE_PREMULTIPLIED), dpi, dpi);
            HRESULT hrBitmap = CountedCreateBitmapFromDxgiSurface(_host._d2dContext, surface.get(), &properties, bitmap.put());
#if DXUI_ENABLE_DIAGNOSTICS
            if (_host._debugSizeResourceFailureStage == 3u)
            {
                _host._debugSizeResourceFailureStage = 0u;
                hrBitmap                             = _host._debugSizeResourceFailure;
                bitmap.reset();
            }
#endif
            // A failed surface is reported to the caller, which owns the schedule: the view keeps no timer and retries
            // nothing by itself, and stays dirty for the caller's next Prepare.
            RETURN_IF_FAILED(hrBitmap);
            _host._d2dContext->SetTarget(nullptr);
            s.stats.replacementPeakBytes = std::max(s.stats.replacementPeakBytes, s.stats.surfaceBytes + bytes);
            s.texture                    = std::move(texture);
            s.view                       = std::move(view);
            s.bitmap                     = std::move(bitmap);
            s.stats.surfaceBytes         = bytes;
            ++s.stats.surfaceAllocations;
            s.width  = width;
            s.height = height;
        }
        const bool dpiChanged = s.dpi != dpi;
        s.dpi                 = dpi;
        _host._dpi            = static_cast<UINT>(dpi);
        _host._paintDpi       = dpi; // the region and the cull snap with the DPI the surface is painted at (W4.10)
        _host._widthPx        = width;
        _host._heightPx       = height;
        _host._d2dContext->SetDpi(dpi, dpi);
        _host._d2dContext->SetTarget(s.bitmap.get());
        if (_host._root)
        {
            if (dpiChanged)
            {
                _host._root->OnHostDpiChanged(_host);
                if (! preparationIsCurrent())
                    return E_ABORT;
            }
            if (_host._root)
            {
                _host._root->SetBounds(D2D1::RectF(0, 0, float(width) * 96 / dpi, float(height) * 96 / dpi));
                if (! preparationIsCurrent())
                    return E_ABORT;
            }
        }
        // A likely regional paint normally keeps the cache frame (W4.10). The caches age even on a regional frame when
        // they exceed their bounds. A frame that turns out whole after layout may skip one ordinary trim.
        _host.TrimCaches(! surfaceReusable || _host._paintRegion.full);
        if (! preparationIsCurrent())
            return E_ABORT;
        observedRevision       = s.revision;
        const bool layoutReady = _host.PreparePendingPageLayout();
        if (! preparationIsCurrent())
            return E_ABORT;
        if (! layoutReady)
        {
            // W10.2: a control waiting for a work item keeps the frame withheld, as a continuing preparation does, and text
            // input open; only pending work asks the application for another turn. Content left pending by the pass (a
            // completion delivered during the walk, after its control was visited) is pending, not waiting, even when the pass
            // ended incomplete. A view waits at the revision it saw before the walk: a change made during the walk is not seen.
            const bool waiting           = _host._contentPreparationWaiting && ! _host._contentPreparationContinues && ! _host._pendingStages.content;
            s.readiness                  = _host._contentPreparationContinues || (_host._contentPreparationWaiting && _host._pendingStages.content)
                                               ? State::SurfaceReadiness::ContentPending
                                           : waiting ? State::SurfaceReadiness::ContentWaiting
                                                     : State::SurfaceReadiness::Empty;
            s.contentInteractionRevision = _host._interactionRevision;
            if (s.IsContentPending())
            {
                requestAfterPreparation = ! waiting;
                s.waitingRevision       = observedRevision;
                return S_FALSE;
            }
            // Supersession is handled above. An unchanged deterministic content
            // failure is reported distinctly and stays dirty without a retry loop.
            return FAILED(_host._contentPreparationFailure) ? _host._contentPreparationFailure : E_ABORT;
        }
        // Unseen motion shown again (a scroll, a reselected page, the view shown) is ticked to the view's time before it paints:
        // preparing a frame may advance held library motion to the frame's time (W3.4). What it asks for next reaches the
        // application through this preparation's request, not through an invalidation that declares nothing.
        bool caughtUp      = false;
        const auto catchUp = MotionScheduleAccess::CatchUp(_host, &caughtUp);
        if (catchUp == MotionScheduleAccess::CatchUpResult::HostGone || ! preparationIsCurrent())
            return E_ABORT;
        if (caughtUp)
        {
            const ControlHost::FrameScheduleWake wake = _host.GetFrameScheduleWake();
            if (ControlHost::IsEarlierWake(wake, _host._embeddedPublishedWake))
            {
                // As ControlHost::OnFrameScheduleChanged: nothing ticked the view while it was idle, so its next tick sets the
                // baseline instead of counting the gap.
                if (_host._embeddedPublishedWake.kind == ControlHost::FrameScheduleWake::Kind::None)
                    _host._animationTimelineRebase = true;
                _host._embeddedPublishedWake = wake;
                requestAfterPreparation      = true;
            }
        }
        if (catchUp == MotionScheduleAccess::CatchUpResult::LayoutPending)
        {
            // The catch-up asks for another turn anyway, so content that waits for a work item is pending here: it keeps
            // its text input as in the first branch, and the turn is not withheld (W10.2).
            s.readiness                  = _host._contentPreparationContinues || _host._contentPreparationWaiting ? State::SurfaceReadiness::ContentPending
                                                                                                                  : State::SurfaceReadiness::Empty;
            s.contentInteractionRevision = _host._interactionRevision;
            requestAfterPreparation      = true;
            return s.IsContentPending() ? S_FALSE : E_ABORT;
        }
        ID3D11ShaderResourceView* empty = nullptr;
        _host._d3dContext->PSSetShaderResources(0, 1, &empty);
        _host._d3dContext->OMSetRenderTargets(0, nullptr, nullptr);
        observedRevision                                 = s.revision;
        const auto revision                              = s.revision;
        const auto interactionRevision                   = _host._interactionRevision;
        wil::com_ptr_nothrow<ID2D1DeviceContext> dcOwner = _host._d2dContext;
        auto* dc                                         = dcOwner.get();
        if (! dc)
            return E_UNEXPECTED;
        FrameStageScope renderStage(preparationStage, FrameStage::Render);
        // Every return from here on writes the matching prepare-end event, even if a session starts or stops in between.
        const bool tracedPrepare = Detail::Trace::Listening();
        HRESULT tracedResult     = E_ABORT;
        if (tracedPrepare) [[unlikely]]
            Detail::Trace::PrepareBegin(_host._trace);
        uint64_t pixelsPainted     = 0u;
        const auto tracePrepareEnd = wil::scope_exit([&]() noexcept
        {
            if (tracedPrepare) [[unlikely]]
                Detail::Trace::PrepareEnd(_host._trace, tracedResult, SUCCEEDED(tracedResult) ? pixelsPainted : 0u);
        });
        // Grayscale always; the application's monitor parameters only when it supplied a monitor. A changed one applies to the
        // whole surface.
        const bool textRenderingChanged = _host.ApplyTextRendering();
        // W4.10: the paint region this preparation repaints, taken now (after layout, whose moves joined it); invalidations from
        // here on belong to the next preparation. One that does not complete leaves the next one a whole repaint.
        // W4.9: a rectangle that meets a clip-dependent drawing (a shadow drawn for each paint) grows to it first.
#if defined(_DEBUG)
        PaintExtentAccess::RefreshPaintMarks(_host); // a mark that moved or went makes the region the whole view
#endif
        PaintExtentAccess::GrowRegionForClipDependentDraws(_host);
        ControlHost::PaintRegion region = _host._paintRegion;
        _host._paintRegion              = ControlHost::PaintRegion{.rects = {}, .count = 0u, .full = false};
        const bool partial              = Detail::PaintRegionsEnabled() && surfaceReusable && ! textRenderingChanged && ! region.full;
        auto regionLost                 = wil::scope_exit([&]() noexcept
        {
            if (attachmentIsCurrent())
                PaintExtentAccess::MarkFull(_host);
        });
        // One generation of the host's retained text layouts: a string new to them is laid out here, in preparation, never
        // in composition, which only composites the surface. A region alone starts none (W4.10), and ends one for the strings
        // inside it once it has painted all its rectangles (W9.5).
        TextLayoutPaintScope textLayoutPaint(_host, partial, std::span<const RECT>(region.rects.data(), region.count));
        const PaintTreeAccess::Scope paintTree(_host);
        const PaintExtentAccess::ClipScope paintClip(_host);
        // A callback may release this surface or replace the device. Keep the active target with the context until
        // the drawing scopes have popped their clips and ended the draw, then retire it on the original context.
        auto* const previousPaintContext = std::exchange(_host._embeddedActivePaintContext, dc);
        const auto retireLostTarget      = wil::scope_exit([&]() noexcept
        {
            _host._embeddedActivePaintContext = previousPaintContext;
            if (! preparationIsCurrent())
                dc->SetTarget(nullptr);
        });
        dc->BeginDraw();
        auto finish = wil::scope_exit([&] { (void)Detail::EndDrawNative(dc); });
        dc->SetTransform(D2D1::Matrix3x2F::Identity());
        Control* const paintRoot    = _host._root.get();
        const auto rootLifetime     = paintRoot ? GetControlLifetimeToken(*paintRoot) : std::weak_ptr<int>{};
        const auto treeStillCurrent = [&]() noexcept
        {
            return preparationIsCurrent() && (! paintRoot || ! rootLifetime.expired()) && _host._root.get() == paintRoot &&
                   _host._interactionRevision == interactionRevision && PaintTreeAccess::IsCurrent(_host);
        };
        // Clears `clipDip` (the whole surface when not clipped) and paints the tree, its overlays and the tooltip into it.
        const auto paintArea = [&](const D2D1_RECT_F& clipDip, bool clipped)
        {
            if (! treeStillCurrent())
                return false;
            if (clipped)
                dc->PushAxisAlignedClip(clipDip, D2D1_ANTIALIAS_MODE_ALIASED);
            auto popClip = wil::scope_exit([&]() noexcept
            {
                if (clipped)
                    dc->PopAxisAlignedClip();
            });
            dc->Clear(D2D1::ColorF(0, 0, 0, 0));
            PaintExtentAccess::SetClip(_host, clipDip);
            if (_host._root)
            {
                {
                    const PaintExtentAccess::PaintingScope painting(_host, *_host._root);
                    if (! painting.SkipsPaint()) // W5.3: a root at opacity 0 paints nothing, as any control
                    {
                        Detail::NotePaintDispatch();
                        _host._root->Paint(_host);
                    }
                }
                if (! treeStillCurrent())
                    return false;
                {
                    const PaintExtentAccess::OverlayScope overlay(_host, *_host._root);
                    _host._root->PaintOverlay(_host);
                }
                if (! treeStillCurrent())
                    return false;
            }
            // W5.4: while its picture shows: its state, or a fade out drawing the picture its hide kept.
            if (_host._tooltipLayer.HasPicture())
            {
                _host._tooltipLayer.Paint(_host);
                if (! treeStillCurrent())
                    return false;
            }
#if defined(_DEBUG)
            PaintExtentAccess::DrawPaintMarks(_host);
#endif
            return true;
        };
        const D2D1_RECT_F surfaceDip = D2D1::RectF(0.0f, 0.0f, float(width) * 96.0f / dpi, float(height) * 96.0f / dpi);
        _host._paintInkEscapedNew    = false;
        bool paintedWhole            = ! partial;
#if DXUI_ENABLE_DIAGNOSTICS
        // What the frame verifier needs to know of this paint (a test hook; RetainedCaches.Tests.Hooks.h).
        const uint64_t culledBefore       = Detail::Work().frame.paintCulled;
        const uint64_t clipsSkippedBefore = Detail::Work().frame.clipPushesSkipped;
#endif
        if (partial)
        {
            const float toDip            = 96.0f / dpi;
            _host._paintClipDependentCut = false;
            const auto unboundPaintArea  = wil::scope_exit([&]() noexcept { _host._paintAreaBounded = false; });
            for (size_t index = 0u; index < region.count; ++index)
            {
                const RECT& rect = region.rects[index];
                PaintExtentAccess::SetPaintArea(_host, &rect);
                if (! paintArea(D2D1::RectF(float(rect.left) * toDip, float(rect.top) * toDip, float(rect.right) * toDip, float(rect.bottom) * toDip), true))
                    return E_ABORT;
                pixelsPainted += uint64_t(rect.right - rect.left) * uint64_t(rect.bottom - rect.top);
                ++Detail::Work().frame.paintRegionRects;
                if (_host._paintInkEscapedNew || _host._paintClipDependentCut)
                    break;
#if defined(_DEBUG)
                if (PaintExtentAccess::PaintMarksChanged(_host))
                    break;
#endif
            }
            // Text that newly escaped its control's extent may reach outside the region, and a region rectangle may have cut a
            // clip-dependent drawing (W4.9): the surface repaints whole.
            paintedWhole = _host._paintInkEscapedNew || _host._paintClipDependentCut;
#if defined(_DEBUG)
            // The paint added, removed or moved a mark, which lies anywhere in the view.
            paintedWhole = paintedWhole || PaintExtentAccess::PaintMarksChanged(_host);
#endif
        }
        if (paintedWhole)
        {
            textLayoutPaint.PaintWhole();
            PaintExtentAccess::SetPaintArea(_host, nullptr);
            if (! paintArea(surfaceDip, false))
                return E_ABORT;
            pixelsPainted += uint64_t(width) * height;
            ++Detail::Work().frame.paintRegionFull;
#if defined(_DEBUG)
            PaintExtentAccess::PaintMarksShown(_host);
#endif
        }
        SurfaceBackdropAccess::EndFrame(_host); // W5.12: released once no blurred pane is left on the surface
        _host.EndTransitionBrushFrame(paintedWhole);
        finish.release();
        tracedResult = Detail::EndDrawNative(dc);
        RETURN_IF_FAILED(tracedResult);
        if (! preparationIsCurrent())
            return E_ABORT;
#if DXUI_ENABLE_DIAGNOSTICS
        // The frame verifier of a test program (W4.10): a frame that painted a region, culled a child or skipped a clip equals the
        // same scene painted whole with regions and culling off.
        if (g_paintRegionVerification.load(std::memory_order_acquire)) [[unlikely]]
        {
            const auto& frameWork = Detail::Work().frame;
            const bool culled     = frameWork.paintCulled != culledBefore || frameWork.clipPushesSkipped != clipsSkippedBefore;
            if ((partial && ! paintedWhole) || culled)
            {
                const bool regionFrame = partial && ! paintedWhole;
                const auto surface     = s.texture;
                const auto target      = s.bitmap;
                VerifyPaintedFrame(_host,
                                   *dc,
                                   *g.device,
                                   surface.get(),
                                   target.get(),
                                   dpi,
                                   region,
                                   regionFrame,
                                   [&]() { return paintArea(surfaceDip, false); },
                                   [&]()
                {
                    if (! regionFrame)
                        return paintArea(surfaceDip, false);
                    const float toDip         = 96.0f / dpi;
                    const auto clearPaintArea = wil::scope_exit([&]() noexcept { PaintExtentAccess::SetPaintArea(_host, nullptr); });
                    for (size_t index = 0u; index < region.count; ++index)
                    {
                        const RECT& rect = region.rects[index];
                        PaintExtentAccess::SetPaintArea(_host, &rect);
                        if (! paintArea(D2D1::RectF(float(rect.left) * toDip, float(rect.top) * toDip, float(rect.right) * toDip, float(rect.bottom) * toDip),
                                        true))
                            return false;
                    }
                    return true;
                });
                if (! preparationIsCurrent())
                    return E_ABORT;
            }
        }
#endif
        // W9.5: only a region frame that painted every rectangle and ended well (EndDraw succeeded, the preparation is still
        // current) counts the absences of the strings it did not draw; a frame that is never shown counts nothing.
        if (partial && ! paintedWhole)
            textLayoutPaint.RegionCompleted();
        regionLost.release();
        s.preparedResourceGeneration  = _host._resourceGeneration;
        s.preparedInteractionRevision = interactionRevision;
        s.readiness = (interactionRevision == _host._interactionRevision) ? State::SurfaceReadiness::Coherent : State::SurfaceReadiness::LayoutPreparedStale;
        s.dirty     = s.revision != revision;
        ++s.stats.preparations;
        ++Detail::Work().frame.preparations;
        Detail::Work().frame.pixelsPainted += pixelsPainted;
        _host.PublishPreparedContent();
        if (auto* focused = _host.GetFocusControl(); focused && focused != _host._nativeTextInputControl)
        {
            _host.ActivateTextInput(focused, false);
            if (! preparationIsCurrent())
                return E_ABORT;
        }
        if (! preparationIsCurrent())
            return E_ABORT;
        if (interactionRevision != _host._interactionRevision)
            s.InvalidateCoherence();
        s.dirty = s.revision != revision;
        // Optional visual continuation requests another owner turn while the
        // current coherent surface and content/input readiness remain usable.
        // Shown motion caught up above may need the application again too (W3.4).
        requestAfterPreparation = requestAfterPreparation || s.dirty || _host._pendingStages.visual;
        if (! s.IsCoherent())
            return E_ABORT;
        return S_OK;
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
HRESULT EmbeddedHost::PrepareInteraction(UINT width, UINT height, float dpi) noexcept
{
    const Failure::Scope failureScope;
    if (! _state || ! _state->graphics || _detaching || _replacingDevice)
        return E_UNEXPECTED;
    State* const attachedState        = _state.get();
    const uint64_t attachmentRevision = _attachmentRevision;
    const uint64_t operationRevision  = _operationRevision;
    const auto attachmentIsCurrent    = [&]() noexcept { return _state.get() == attachedState && _attachmentRevision == attachmentRevision; };
    const auto preparationIsCurrent   = [&]() noexcept
    { return attachmentIsCurrent() && _operationRevision == operationRevision && ! _detaching && ! _replacingDevice; };
    auto& s = *attachedState;
    if (s.graphics->_state->thread != GetCurrentThreadId())
        return RPC_E_WRONG_THREAD;
    if (! std::isfinite(dpi) || dpi < 48 || dpi > 768)
    {
        s.DropInteractionLayout();
        CancelPointer();
        return E_INVALIDARG;
    }
    // Layout may be acknowledged between frames, but never rehabilitate a failed paint, an unpainted device,
    // or geometry with a different pixel-to-DIP mapping. Those need the ordinary full preparation boundary.
    if (! s.visible || s.zeroSized || ! s.HasInteractionLayout() || ! s.bitmap || ! width || ! height || width != s.width || height != s.height || dpi != s.dpi)
    {
        s.DropInteractionLayout();
        CancelPointer();
        return S_FALSE;
    }
    if (s.IsCoherent() && s.preparedInteractionRevision == _host._interactionRevision)
        return S_FALSE;
    const auto revision = _host._interactionRevision;
    if (! CapturedDragContinues())
    {
        CancelPointer();
        if (! preparationIsCurrent())
            return E_ABORT;
    }
    // A cancellation callback may itself change the tree or bounds. The caller has not arranged that state yet.
    if (revision != _host._interactionRevision)
    {
        s.InvalidateCoherence();
        return HRESULT_FROM_WIN32(ERROR_RETRY);
    }
    s.preparedInteractionRevision = revision;
    s.readiness                   = State::SurfaceReadiness::Coherent;
    // The cached pixels/text geometry and accessibility snapshot still belong to the previous frame.
    // Do not clear dirty or publish either; the application's next frame must call Prepare.
    s.dirty = true;
    return S_OK;
}
HRESULT EmbeddedHost::Composite(ID3D11DeviceContext* context, const D3D11_VIEWPORT& viewport) noexcept
{
    if (! _state || ! context)
        return E_INVALIDARG;
    auto& s = *_state;
    if (! s.visible || ! s.IsCoherent())
        return S_FALSE;
    auto& g = *s.graphics->_state;
    if (g.thread != GetCurrentThreadId())
        return RPC_E_WRONG_THREAD;
    if (context->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE)
        return E_INVALIDARG;
    wil::com_ptr_nothrow<ID3D11Device> device;
    context->GetDevice(device.put());
    if (device.get() != g.device.get())
        return E_INVALIDARG;
    if (! std::isfinite(viewport.TopLeftX) || ! std::isfinite(viewport.TopLeftY) || ! std::isfinite(viewport.MinDepth) || ! std::isfinite(viewport.MaxDepth) ||
        viewport.MinDepth < 0 || viewport.MaxDepth > 1 || viewport.MinDepth > viewport.MaxDepth)
        return E_INVALIDARG;
    if (! std::isfinite(viewport.Width) || ! std::isfinite(viewport.Height) || viewport.Width <= 0 || viewport.Height <= 0)
        return E_INVALIDARG;
    context->RSSetViewports(1, &viewport);
    context->RSSetState(g.raster.get());
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(g.vs.get(), nullptr, 0);
    context->PSSetShader(g.ps.get(), nullptr, 0);
    context->GSSetShader(nullptr, nullptr, 0);
    context->HSSetShader(nullptr, nullptr, 0);
    context->DSSetShader(nullptr, nullptr, 0);
    context->OMSetDepthStencilState(g.depth.get(), 0);
    context->OMSetBlendState(g.blend.get(), nullptr, 0xffffffff);
    auto* view    = s.view.get();
    auto* sampler = g.sampler.get();
    context->PSSetShaderResources(0, 1, &view);
    context->PSSetSamplers(0, 1, &sampler);
    context->SetPredication(nullptr, FALSE);
    context->Draw(3, 0);
    view = nullptr;
    context->PSSetShaderResources(0, 1, &view);
    ++s.stats.composites;
    ++Detail::Work().frame.composites;
    if (Detail::Trace::Listening()) [[unlikely]]
        Detail::Trace::Presented(_host._trace, Detail::Trace::Event::Composite, false, S_OK);
    return S_OK;
}
bool EmbeddedHost::CapturedDragContinues() const noexcept
{
    const Control* const captured = _host._capturedControl;
    // Resolve the capture through the live tree before touching it: a removed control may already be destroyed.
    // Ancestors count as well, so hiding or disabling a containing panel cancels like the control itself.
    if (! IsControlEffectivelyInteractive(_host._root.get(), captured))
        return false;
    // A ScrollPanel holds host capture for its forwarded child. Preparation and input coherence must cancel
    // when that actual gesture owner becomes unavailable, just like native message-entry pruning.
    const Control* const gesture = ControlCaptureAccess::GestureOwner(_host);
    if (gesture != captured && ! IsControlEffectivelyInteractive(_host._root.get(), gesture))
        return false;
    const D2D1_RECT_F bounds     = captured->GetBounds();
    const D2D1_RECT_F capturedAt = _host._capturedBounds;
    return bounds.left == capturedAt.left && bounds.top == capturedAt.top && bounds.right == capturedAt.right && bounds.bottom == capturedAt.bottom;
}

void EmbeddedHost::CancelPointer(bool clearPendingDoubleClick, bool allContacts) noexcept
{
    const Failure::Scope failureScope;
    auto* captured         = _host._capturedControl;
    _host._capturedControl = nullptr;
    if (_state)
        _state->captureButtons = 0u;
    try
    {
        // Hidden/disabled controls still need their draft canceled before ordinary interaction pruning. Tree
        // membership is resolved without dereferencing a possibly removed captured pointer.
        if (captured && IsControlInTree(_host._root.get(), captured))
            captured->OnCaptureLost(_host);
        // Every touch and pen contact's own gesture ends too (W5.8), unless one contact canceled only itself.
        if (allContacts)
            _host.ResetPointerContacts(true);
        // A host commonly releases OS capture after every successful Up, which produces a Cancel notification even
        // though no press remains active. Keep that completed click as a candidate for the next double-click. A real
        // cancellation of an active press or an internal suspension/device-loss reset invalidates the candidate.
        if (clearPendingDoubleClick)
            _host.ClearPendingPointerDoubleClick();
        _host.PruneStaleInteractionState();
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
bool EmbeddedHost::InputIsCoherent(bool allowDirty) noexcept
{
    if (! _state || ! _state->visible || ! _state->IsCoherent())
        return false;
    if (_state->preparedInteractionRevision != _host._interactionRevision)
    {
        _state->InvalidateCoherence();
        CancelPointer();
        return false;
    }
    // Paint-dirty means the cached surface needs another Prepare before Composite.
    // Hit-testing still uses live control bounds; only a changed interaction revision
    // (bounds, tree, visibility, enabled) invalidates geometry. Pixel snapshots pass
    // allowDirty=false so they do not publish a stale surface.
    return allowDirty || ! _state->dirty;
}
bool EmbeddedHost::PreparedGeometryIsCurrent() const noexcept
{
    return _state && _state->visible && _state->IsCoherent() && _state->preparedInteractionRevision == _host._interactionRevision;
}
bool EmbeddedHost::PreviewFileDrop(D2D1_POINT_2F point) noexcept
{
    const Failure::Scope failureScope;
    const InputScope input(*this);
    return _state && _host._attachmentOwnerThreadId == GetCurrentThreadId() && ! _state->zeroSized && ! _state->IsContentPending() &&
           ! _host.GetCapturedControl() && InputIsCoherent(true) && _host.PreviewFileDrop(point);
}
bool EmbeddedHost::CommitFileDrop(D2D1_POINT_2F point, IDataObject& dataObject, bool (*validate)(void*) noexcept, void* context) noexcept
{
    const Failure::Scope failureScope;
    const InputScope input(*this);
    if (! PreviewFileDrop(point))
        return false;
    struct Validation
    {
        EmbeddedHost* host;
        D2D1_POINT_2F point;
        bool (*validate)(void*) noexcept;
        void* context;
    } validation{this, point, validate, context};
    return _host.CommitFileDropCore(point,
                                    dataObject,
                                    [](void* context) noexcept
    {
        const auto& current = *static_cast<Validation*>(context);
        return (! current.validate || current.validate(current.context)) && current.host->PreviewFileDrop(current.point);
    },
                                    &validation);
}
bool EmbeddedHost::TextInputIsAvailable() noexcept
{
    if (InputIsCoherent(true))
        return true;
    if (! _state || ! _state->visible || _state->zeroSized || ! _state->IsContentPending() || _state->contentInteractionRevision != _host._interactionRevision)
        return false;
    auto* target = _host.GetFocusControl();
    return target && IsControlInTree(_host._root.get(), target) && target->GetHost() == &_host && target->IsEnabled() && target->IsVisible() &&
           target->HasFocus() && target->AcceptsTextInputDuringPreparation();
}
bool EmbeddedHost::KeyboardInputIsAvailable() noexcept
{
    if (! _state || ! _state->visible || _state->zeroSized)
        return false;
    // Pending rich preparation keeps its source-only permission and revision checks.
    if (_state->IsContentPending())
        return TextInputIsAvailable();
    return _state->HasInteractionLayout();
}
bool EmbeddedHost::DispatchPointer(const PointerEvent& event) noexcept
{
    const Failure::Scope failureScope;
    InputScope input(*this);
    if (Detail::Trace::Listening()) [[unlikely]]
        Detail::Trace::InputReceived(_host._trace, TracePointerInputKind(event.action));
    // Pointer hit-testing is valid on a paint-dirty view. Requiring a clean surface
    // here dropped the Down that followed a hover/focus Invalidate, so a touch looked
    // like "first contact focuses, second contact activates."
    if (! InputIsCoherent(true))
        return false;
    // One pointer event: hover and dispatch share one hit result (UI_InputAndAccessibility.md, "Pointer hit result"); none
    // survives the event.
    _host.BeginPointerHitEvent(true);
    const auto endPointerHitEvent = wil::scope_exit([this]() noexcept { _host.EndPointerHitEvent(); });
    try
    {
        _host.PruneStaleInteractionState();
        if (! InputIsCoherent(true))
            return false;
        if (event.action == PointerAction::Down || event.action == PointerAction::Move || event.action == PointerAction::Up ||
            event.action == PointerAction::Wheel || event.action == PointerAction::MiddleDown || event.action == PointerAction::MiddleUp)
        {
            _host.SetInputModality(InputModality::Pointer);
            _host.SetPointerDetails(event.pointer);
        }
        const auto point = D2D1::Point2F(event.xPixels * 96 / _state->dpi, event.yPixels * 96 / _state->dpi);
        // W5.8 (UI_InputAndAccessibility.md, "Touch and pen contacts"): a touch or pen contact is tracked by its pointer id
        // from its Down. A contact down while no other contact is pressed as primary and no mouse press holds the capture takes
        // the host's own capture and hover (the primary path below, as the mouse); one down otherwise keeps a capture slot of
        // its own; a touch under a pen in range is rejected. Cancel and Leave with an id end that contact only. Pointer id 0
        // names no contact (the mouse, or a mouse message Windows promoted from a contact): never tracked.
        using Contact = ControlHost::PointerContacts::Contact;
        std::optional<ControlHost::ContactEvent> contactEvent;
        if (event.pointer.device != PointerDevice::Mouse && event.pointer.id != 0u)
        {
            switch (event.action)
            {
                case PointerAction::Down: contactEvent = ControlHost::ContactEvent::Down; break;
                case PointerAction::Move: contactEvent = ControlHost::ContactEvent::Move; break;
                case PointerAction::Up: contactEvent = ControlHost::ContactEvent::Up; break;
                case PointerAction::Cancel: contactEvent = ControlHost::ContactEvent::Cancel; break;
                case PointerAction::Leave: contactEvent = ControlHost::ContactEvent::Leave; break;
                case PointerAction::Wheel:
                case PointerAction::MiddleDown:
                case PointerAction::MiddleUp: break;
            }
        }
        if (contactEvent)
            input.DeliverContact(event.pointer.id, *contactEvent != ControlHost::ContactEvent::Down && *contactEvent != ControlHost::ContactEvent::Move);
        // W5.8: while a contact is pressed as primary the gesture is that contact's: the mouse's moves, presses and releases
        // are consumed (the wheel is not), and so is the rest of a mouse press that was consumed, until its release. An
        // application's mouse moves need not carry their buttons, so only a release ends a consumed press here.
        if (! contactEvent && (event.action == PointerAction::Down || event.action == PointerAction::MiddleDown || event.action == PointerAction::Move ||
                               event.action == PointerAction::Up || event.action == PointerAction::MiddleUp))
        {
            using MouseInput            = PointerContactAccess::MouseInput;
            const MouseInput mouseInput = event.action == PointerAction::Move                                                ? MouseInput::Move
                                          : event.action == PointerAction::Down || event.action == PointerAction::MiddleDown ? MouseInput::Down
                                                                                                                             : MouseInput::Up;
            const UINT buttonsHeld      = mouseInput == MouseInput::Move ? Detail::kMouseButtonKeys : event.modifiers;
            if (PointerContactAccess::ConsumeMouseInput(_host, mouseInput, buttonsHeld))
                return true;
        }
        // The mouse's Cancel (an application releasing its capture after the mouse's Up) is consumed the same way: the host's
        // capture belongs to the primary contact's gesture.
        if (! contactEvent && event.action == PointerAction::Cancel && PointerContactAccess::ConsumeMouseCancel(_host))
            return true;
        // W5.3: the mouse at rest over the view, for the hover a moved transform or clip effect resolves again in this host's
        // own tick (AdvanceAnimation) at the position the application last sent. A touch or pen contact, and a mouse message
        // promoted from one, leave no mouse at rest; an application's moves need not carry their buttons, so a press holds the
        // mouse until its release.
        {
            using RestingMouse = ControlHost::RestingMouse;
            if (event.pointer.device != PointerDevice::Mouse || event.action == PointerAction::Leave)
                _host._restingMouse = RestingMouse::Away;
            else if (event.action == PointerAction::Cancel)
            {
                // The press ends where the mouse was (a Cancel carries no position of its own).
                if (_host._restingMouse == RestingMouse::Held)
                    _host._restingMouse = RestingMouse::Free;
            }
            else
            {
                const bool wasHeld = _host._restingMouse == RestingMouse::Held;
                switch (event.action)
                {
                    case PointerAction::Down:
                    case PointerAction::MiddleDown: _host._restingMouse = RestingMouse::Held; break;
                    case PointerAction::Up:
                    case PointerAction::MiddleUp: _host._restingMouse = RestingMouse::Free; break;
                    case PointerAction::Move:
                    case PointerAction::Wheel:
                    case PointerAction::Leave:
                    case PointerAction::Cancel:
                    default: _host._restingMouse = wasHeld ? RestingMouse::Held : RestingMouse::Free; break;
                }
                _host._restingMousePointDip  = point;
                _host._restingMouseModifiers = event.modifiers;
            }
        }
        ControlHost::ContactRoute contactRoute{};
        bool contactInContact = event.action == PointerAction::Down;
        if (contactEvent)
        {
            if (event.action == PointerAction::Move)
            {
                // A contact the host does not track is in contact when its pen presses or holds a button: such a pen (one whose
                // Down never arrived) never starts hovering.
                const auto* contact = _host._pointerContacts ? _host._pointerContacts->Find(event.pointer.id) : nullptr;
                contactInContact =
                    contact ? contact->phase != Contact::Phase::InRange : event.pointer.pressure > 0.0f || (event.modifiers & (MK_LBUTTON | MK_RBUTTON)) != 0u;
            }
            // The application's pointer ids need not be Windows': the host cannot ask Windows whether a contact still exists.
            contactRoute = _host.TrackPointerContact(event.pointer, *contactEvent, contactInContact, point, false);
            if (! InputIsCoherent(true))
                return false;
        }
        ControlHost::PointerContacts* const contacts = _host._pointerContacts.get();
        Contact* const tracked =
            contactRoute.tracked && contacts ? contacts->Find(ControlHost::ContactCaptureKey{event.pointer.id, contactRoute.generation}) : nullptr;
        // After the contact's last event is dispatched: a pen that lifts hovers on, anything else is forgotten.
        const auto finishContact = wil::scope_exit([&]() noexcept
        {
            if (contactRoute.tracked && contactEvent &&
                (*contactEvent == ControlHost::ContactEvent::Up || *contactEvent == ControlHost::ContactEvent::Cancel ||
                 *contactEvent == ControlHost::ContactEvent::Leave))
                _host.FinishPointerContact(event.pointer.id, *contactEvent);
        });
        // The keys a control reads: for a contact, the application's modifier keys and the contact's own button (decided at its
        // press, kept to its release), the same for a primary and a secondary contact.
        const bool secondButton = tracked && tracked->secondButton;
        UINT modifiers          = event.modifiers;
        if (contactEvent)
            modifiers = Detail::ContactKeys(
                event.modifiers, (event.action == PointerAction::Down || event.action == PointerAction::Move) && contactInContact, secondButton);
        else if (event.pointer.id == 0u && contacts && event.action == PointerAction::Move)
            contacts->hoverOwnerId = 0u; // the mouse's own move: the hover is the mouse's again
        if (contactEvent && *contactEvent == ControlHost::ContactEvent::Leave)
        {
            // Only the contact that gave the host's hover turns its leave into the mouse's leave: a finished, secondary or
            // rejected contact's leave changes nothing for the others.
            if (! contacts || contacts->hoverOwnerId != event.pointer.id)
                return false;
            contacts->hoverOwnerId = 0u;
        }
        else if (contactEvent && (! tracked || contactRoute.role == ControlHost::ContactRole::Rejected))
        {
            // A rejected contact (a resting hand), one beyond the table's room and one the host does not track (no Down seen, or
            // ended by a reset while the finger is still down) reach no control, as in a native host: never the mouse path.
            return false;
        }
        else if (tracked && tracked->phase == Contact::Phase::InRange)
        {
            // A hovering pen gives the host's hover when no primary contact is pressed and no capture is held.
            if (*contactEvent != ControlHost::ContactEvent::Move || _host._capturedControl || contacts->PressedPrimary(event.pointer.id))
                return false;
            contacts->hoverOwnerId = event.pointer.id;
        }
        else if (tracked && contactRoute.role == ControlHost::ContactRole::Secondary)
        {
            if (event.action == PointerAction::Move && ! contactInContact)
                return false;
            return _host.DispatchSecondaryContact(event.pointer.id, *contactEvent, point, event.modifiers);
        }
        else if (tracked)
            contacts->hoverOwnerId = event.pointer.id; // the primary contact's events are the host's hover
        {
            UINT inspectionMessage = WM_MOUSEMOVE;
            switch (event.action)
            {
                case PointerAction::Down: inspectionMessage = WM_LBUTTONDOWN; break;
                case PointerAction::Up: inspectionMessage = WM_LBUTTONUP; break;
                case PointerAction::Wheel: inspectionMessage = WM_MOUSEWHEEL; break;
                case PointerAction::Cancel: inspectionMessage = WM_CAPTURECHANGED; break;
                case PointerAction::MiddleDown: inspectionMessage = WM_MBUTTONDOWN; break;
                case PointerAction::MiddleUp: inspectionMessage = WM_MBUTTONUP; break;
                case PointerAction::Leave: inspectionMessage = WM_MOUSELEAVE; break;
                case ::DxUi::PointerAction::Move:
                default: break;
            }
            if (_host.HandleTooltipInspectionPointer(inspectionMessage, point, event.wheelDelta))
            {
                return true;
            }
        }
        if (event.action == PointerAction::Cancel)
        {
            // The mouse's Cancel, one that names no contact (an application releasing its capture after every Up), and the
            // primary contact's own Cancel end the host's capture only: a live secondary contact's gesture goes on (W5.8).
            CancelPointer(_host._capturedControl != nullptr, false);
            return true;
        }
        if (event.action == PointerAction::Leave)
        {
            _host.UpdateHover(D2D1::Point2F(-1e6f, -1e6f), event.modifiers);
            return true;
        }
        // A captured control receives its event once through the dispatch below. A synthetic hover Move here
        // would advance the same draft twice and could mutate pane geometry before the actual captured event.
        // An uncaptured Move is delivered once, by the hover update, as a window host's WM_MOUSEMOVE is: the dispatch below
        // does not deliver it again, and DispatchPointer reports whether the hovered control handled it.
        std::optional<bool> hoverMoveHandled;
        if (! _host._capturedControl)
        {
            const bool handled = _host.UpdateHover(point, modifiers);
            if (event.action == PointerAction::Move)
                hoverMoveHandled = handled;
            if (! InputIsCoherent(true))
                return hoverMoveHandled.value_or(false); // a move delivered and handled is reported so
        }
        auto* target = _host._capturedControl ? _host._capturedControl : _host.HitTestControl(point);
        if (! InputIsCoherent(true) || ! target)
            return hoverMoveHandled.value_or(false);
        // One control serves one pointer at a time (W5.8): the mouse's or a new primary contact's press, move or release on a
        // control a contact's capture slot holds is consumed.
        if (! _host._capturedControl && _host.HoldsAnyPointerCapture(target) &&
            (event.action == PointerAction::Down || event.action == PointerAction::Move || event.action == PointerAction::Up ||
             event.action == PointerAction::MiddleDown || event.action == PointerAction::MiddleUp))
        {
            // The refused pointer stays refused until it ends (a contact: rejected; the mouse: until its release).
            if (event.action == PointerAction::Down || event.action == PointerAction::MiddleDown)
                PointerContactAccess::ConsumePress(_host, tracked ? event.pointer.id : 0u);
            return true;
        }
        // The primary contact's event names its contact while its control is called: a press whose contact lifted in a nested
        // loop the handler ran takes no capture (W5.8). The mouse's event names no contact, so a mouse press the application
        // dispatches inside a contact's handler is the mouse's own and takes its capture.
        ControlHost::PointerContacts* const dispatchTable = _host._pointerContacts.get();
        const ControlHost::ContactCaptureKey outerDispatched =
            dispatchTable
                ? std::exchange(dispatchTable->dispatched,
                                tracked ? ControlHost::ContactCaptureKey{event.pointer.id, contactRoute.generation} : ControlHost::ContactCaptureKey{})
                : ControlHost::ContactCaptureKey{};
        const auto restoreDispatched = wil::scope_exit([&]() noexcept
        {
            if (dispatchTable && _host._pointerContacts.get() == dispatchTable)
                dispatchTable->dispatched = outerDispatched;
        });
        // A capture that ended another way (a control's own release, a cancellation) holds no buttons.
        auto& captureButtons = _state->captureButtons;
        if (! _host._capturedControl)
            captureButtons = 0u;
        // W5.3: a position in the target's own coordinates (a singular transform on its way delivers nothing).
        const auto local = RenderEffectsAccess::PointFor(target, point);
        if (! local && event.action != PointerAction::Cancel && event.action != PointerAction::Leave)
            return hoverMoveHandled.value_or(false);
        switch (event.action)
        {
            case PointerAction::MiddleDown:
            {
                // A middle press the gesture's control accepts joins its primary gesture, which then lasts until both
                // buttons are up. A declined press leaves the gesture to its primary release.
                const bool inGesture = captureButtons != 0u;
                // W5.8 reviews 5 and 6: a handled mouse press holds the mouse, marked before its handler so a clear inside it
                // sticks; a press not handled, or whose control is gone, restores it.
                const auto lifetime   = target->GetLifetimeToken();
                const bool heldBefore = PointerContactAccess::MarkMouseHeld(_host);
                const bool handled    = target->OnMouseMiddleDown(_host, *local, event.modifiers);
                if (! handled || lifetime.expired())
                    PointerContactAccess::RestoreMouseHeld(_host, heldBefore);
                if (inGesture && handled && _state && _host._capturedControl)
                    _state->captureButtons |= kCaptureMiddleButton;
                return handled;
            }
            case PointerAction::MiddleUp:
            {
                const bool chorded                   = (captureButtons & kCaptureMiddleButton) != 0u;
                const bool captured                  = _host._capturedControl != nullptr;
                const uint64_t captureBeforeDispatch = _host._captureRequestRevision;
                captureButtons                       = static_cast<uint8_t>(captureButtons & ~kCaptureMiddleButton);
                const bool lastButtonUp              = chorded && captureButtons == 0u;
                const bool handled                   = target->OnMouseMiddleUp(_host, *local, event.modifiers);
                // The last button of a chord ends the gesture, unless a callback has already chosen a newer capture.
                if (lastButtonUp && _host._captureRequestRevision == captureBeforeDispatch)
                    _host.ReleaseMouseCapture();
                return handled || captured;
            }
            case PointerAction::Down:
            {
                const auto lifetime          = target->GetLifetimeToken();
                const bool sameClickSequence = _host.ShouldTreatPointerDownAsDoubleClick(target, point);
                const bool tripleClick       = sameClickSequence && _host._pendingPointerDoubleClick.doubleClick;
                const bool doubleClick       = sameClickSequence && ! tripleClick;
                // W5.8 reviews 5 and 6: a handled mouse press holds the mouse (never a contact's), marked before its handler so
                // a clear inside it sticks; a press that holds nothing restores it.
                const bool mouseHeldBefore = ! contactEvent && PointerContactAccess::MarkMouseHeld(_host);
                const bool handled         = tripleClick   ? target->OnMouseTripleClick(_host, *local, secondButton, modifiers)
                                             : doubleClick ? target->OnMouseDoubleClick(_host, *local, secondButton, modifiers)
                                                           : target->OnMouseDown(_host, *local, secondButton, modifiers);
                Control* const live        = (! lifetime.expired() && target->GetHost() == &_host) ? target : nullptr;
                // Like the native host, capture a handled press after the callback; the callback may remove its control.
                const std::optional<bool> contactPressed = PointerContactAccess::DispatchedContactPressed(_host);
                const bool holds                         = handled && live && ! _host.IsTooltipInspectionActive() && (! contactPressed || *contactPressed);
                if (! holds && ! contactEvent)
                    PointerContactAccess::RestoreMouseHeld(_host, mouseHeldBefore);
                if (holds)
                {
                    _host.CaptureMouse(live);
                    if (_state && _host._capturedControl)
                        _state->captureButtons |= kCapturePrimaryButton;
                    if (tripleClick)
                    {
                        _host.ClearPendingPointerDoubleClick();
                    }
                    else
                    {
                        _host.RememberPointerDownDip(live, point);
                        _host._pendingPointerDoubleClick.doubleClick = doubleClick;
                    }
                    _host.PruneStaleInteractionState();
                }
                else if (doubleClick || tripleClick)
                {
                    _host.ClearPendingPointerDoubleClick();
                }
                return handled;
            }
            case PointerAction::Move: return hoverMoveHandled ? *hoverMoveHandled : target->OnMouseMove(_host, *local, modifiers);
            case PointerAction::Up:
            {
                // The gesture ends with its last button: a middle button still held keeps the capture for its release.
                const bool middleHeld = (captureButtons & kCaptureMiddleButton) != 0u;
                captureButtons        = static_cast<uint8_t>(captureButtons & ~kCapturePrimaryButton);
                auto release          = wil::scope_exit([&]
                {
                    if (! middleHeld)
                        _host.ReleaseMouseCapture();
                });
                return target->OnMouseUp(_host, *local, secondButton, modifiers);
            }
            case PointerAction::Wheel:
                // An embedded host receives no WM_SETTINGCHANGE: each wheel event reads the user's lines per notch again.
                RefreshWheelScrollLines();
                return target->OnMouseWheel(_host, *local, event.wheelDelta, event.modifiers);
            case ::DxUi::PointerAction::Cancel:
            case ::DxUi::PointerAction::Leave:
            default: return false;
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
bool EmbeddedHost::DispatchKey(UINT key, bool down, UINT modifiers) noexcept
{
    const Failure::Scope failureScope;
    return DispatchKeyImpl(key, down, modifiers, nullptr);
}
bool EmbeddedHost::DispatchKey(UINT key, bool down, UINT modifiers, EmbeddedKeyDispatchReceipt& receipt) noexcept
{
    const Failure::Scope failureScope;
    receipt.Reset();
    return DispatchKeyImpl(key, down, modifiers, &receipt);
}
bool EmbeddedHost::DispatchKeyImpl(UINT key, bool down, UINT modifiers, EmbeddedKeyDispatchReceipt* receipt) noexcept
{
    const Failure::Scope failureScope;
    const InputScope input(*this);
    if (Detail::Trace::Listening()) [[unlikely]]
        Detail::Trace::InputReceived(_host._trace, down ? Detail::Trace::InputKind::KeyDown : Detail::Trace::InputKind::KeyUp);
    uint64_t issuedReceiptSequence = 0u;
    // Overlapping use of the same out-object cannot identify which caller's raw key should translate.
    // Invalidate it on every outer exit, including a callback failure; independent receipts stay valid.
    const auto invalidateOverlappedReceipt = wil::scope_exit([this, receipt, &issuedReceiptSequence]() noexcept
    {
        if (receipt && (receipt->_embeddedHost != this || receipt->_controlHost != &_host || receipt->_sequence != issuedReceiptSequence))
            receipt->Reset();
    });
    ControlHost::KeyCharacterDispatch keyDispatch{.previous = _host._keyCharacterDispatch, .virtualKey = key, .messageRoute = down};
    _host._keyCharacterDispatch = &keyDispatch;
    const auto restoreDispatch  = wil::scope_exit([this, &keyDispatch]() noexcept { _host._keyCharacterDispatch = keyDispatch.previous; });

    // Capture raw identities before pruning or input-modality callbacks. Only take a token from a control proven to
    // belong to the current tree, so stale focus pointers are never dereferenced while issuing the receipt.
    if (receipt && down && (key == VK_RETURN || key == VK_SPACE) && _state)
    {
        ++_keyDispatchSequence;
        if (_keyDispatchSequence == 0u)
            ++_keyDispatchSequence;
        issuedReceiptSequence            = _keyDispatchSequence;
        Control* const initialTarget     = _host.GetFocusControl();
        Control* const initialRoot       = _host._root.get();
        const bool ownerIsInTree         = initialTarget && IsControlInTree(initialRoot, initialTarget);
        receipt->_embeddedHost           = this;
        receipt->_controlHost            = &_host;
        receipt->_owner                  = ownerIsInTree ? initialTarget : nullptr;
        receipt->_root                   = initialRoot;
        receipt->_ownerLifetime          = ownerIsInTree ? initialTarget->GetLifetimeToken() : std::weak_ptr<int>{};
        receipt->_rootLifetime           = initialRoot ? initialRoot->GetLifetimeToken() : std::weak_ptr<int>{};
        receipt->_attachmentRevision     = _textInputRevision;
        receipt->_focusOwnerEpoch        = _host._keyboardOwnerEpoch;
        receipt->_sequence               = issuedReceiptSequence;
        receipt->_virtualKey             = key;
        receipt->_ownerSupportsTextInput = ownerIsInTree && initialTarget->SupportsTextInput();
        receipt->_valid                  = true;
    }

    if ((key == VK_CONTROL || key == VK_LCONTROL || key == VK_RCONTROL) && _host._hoveredControl)
    {
        _host._supplementalTooltipModifiers    = down ? modifiers | MK_CONTROL : modifiers & ~MK_CONTROL;
        _host._supplementalTooltipNeedsResolve = true;
        _host.OnTooltipScheduleChanged();
    }
    if (! KeyboardInputIsAvailable())
        return false;
    bool enteredControlCallback = false;
    try
    {
        _host.PruneStaleInteractionState();
        if (! KeyboardInputIsAvailable())
            return false;
        _host.SetInputModality(InputModality::Keyboard);
        auto* target = _host.GetFocusControl();
        if (down && _host.HandleTooltipInspectionKey(key))
        {
            return true;
        }
        if (down && key == VK_ESCAPE && _host._imeSession.composing)
            return ApplyTextInput(_textInputRevision + _state->revision, {}, EmbeddedTextInputAction::Cancel) == S_OK;
        if (down && key == VK_TAB)
        {
            // A semantic editor owns list/cell Tab before ordinary host focus
            // traversal, just as under WM_KEYDOWN. A declined callback may also
            // retire/rebind its owner: never traverse a successor in that frame.
            auto* tabTarget     = _host.GetFocusControl();
            const auto lifetime = tabTarget ? tabTarget->GetLifetimeToken() : std::weak_ptr<int>{};
            if (tabTarget)
            {
                enteredControlCallback = true;
                if (tabTarget->OnKeyDown(_host, key, modifiers))
                    return true;
            }
            if (tabTarget && (lifetime.expired() || _host.GetFocusControl() != tabTarget || tabTarget->GetHost() != &_host || ! tabTarget->IsEnabled() ||
                              ! tabTarget->IsVisible()))
                return true;
            return _host.HandleTabNavigation((modifiers & MK_SHIFT) != 0);
        }
        target = _host.GetFocusControl();
        if (! target)
            return false;

        enteredControlCallback = true;
        const bool handled     = down ? target->OnKeyDown(_host, key, modifiers) : target->OnKeyUp(_host, key, modifiers);
        if (receipt && issuedReceiptSequence != 0u && receipt->_valid && receipt->_embeddedHost == this && receipt->_controlHost == &_host &&
            receipt->_sequence == issuedReceiptSequence)
        {
            if (! handled && ! receipt->_ownerLifetime.expired() && target == _host.GetFocusControl() && target->GetHost() == &_host &&
                _host._keyboardOwnerEpoch == receipt->_focusOwnerEpoch && target->SupportsTextInput())
                keyDispatch.allowCharacter = true;
            receipt->_allowCharacter = keyDispatch.allowCharacter;
        }
        return handled;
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
bool EmbeddedHost::DispatchCharacter(wchar_t character, UINT modifiers) noexcept
{
    const Failure::Scope failureScope;
    const InputScope input(*this);
    if (Detail::Trace::Listening()) [[unlikely]]
        Detail::Trace::InputReceived(_host._trace, Detail::Trace::InputKind::Character);
    if (! KeyboardInputIsAvailable())
        return false;
    bool enteredControlCallback = false;
    try
    {
        _host.PruneStaleInteractionState();
        if (! KeyboardInputIsAvailable())
            return false;
        auto* target = _host.GetFocusControl();
        if (! target)
            return false;
        enteredControlCallback = true;
        return target->OnChar(_host, character, modifiers);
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
bool EmbeddedHost::ShouldTranslateCharacter(const EmbeddedKeyDispatchReceipt& receipt) noexcept
{
    if (! receipt._valid || receipt._embeddedHost != this || receipt._controlHost != &_host || ! receipt._allowCharacter || ! receipt._ownerSupportsTextInput ||
        ! _state || ! _state->visible || _state->zeroSized || receipt._attachmentRevision != _textInputRevision)
        return false;

    Control* const owner = receipt._owner;
    Control* const root  = receipt._root;
    if (! owner || receipt._ownerLifetime.expired() || ! root || receipt._rootLifetime.expired() || _host._root.get() != root ||
        _host._keyboardOwnerEpoch != receipt._focusOwnerEpoch || _host.GetFocusControl() != owner || owner->GetHost() != &_host || ! owner->HasFocus() ||
        ! owner->SupportsTextInput() || ! IsControlEffectivelyInteractive(root, owner))
        return false;
    if (_state->IsCoherent() && _state->preparedInteractionRevision == _host._interactionRevision)
        return true;
    return _state->IsContentPending() && _state->contentInteractionRevision == _host._interactionRevision && IsControlInTree(_host._root.get(), owner) &&
           owner->IsEnabled() && owner->IsVisible() && owner->HasFocus() && owner->AcceptsTextInputDuringPreparation();
}
bool EmbeddedHost::DispatchCharacter(wchar_t character, UINT modifiers, EmbeddedKeyDispatchReceipt& receipt) noexcept
{
    const Failure::Scope failureScope;
    const InputScope input(*this);
    if (Detail::Trace::Listening()) [[unlikely]]
        Detail::Trace::InputReceived(_host._trace, Detail::Trace::InputKind::Character);
    if (! receipt._valid)
        return false;

    const wchar_t expectedCharacter = receipt._virtualKey == VK_RETURN ? L'\r' : L' ';
    const bool receiptBelongsHere   = receipt._embeddedHost == this && receipt._controlHost == &_host;
    // A foreign view or an unrelated character does not consume the caller's token; it may still be delivered to
    // the correct view/message. A matching attempt below consumes it before any user callback can re-enter.
    if (! receiptBelongsHere || character != expectedCharacter)
        return false;

    const bool currentAttachment      = _state && receipt._attachmentRevision == _textInputRevision;
    const auto owner                  = receipt._owner;
    const auto ownerLifetime          = receipt._ownerLifetime;
    const auto root                   = receipt._root;
    const auto rootLifetime           = receipt._rootLifetime;
    const uint64_t ownerEpoch         = receipt._focusOwnerEpoch;
    const uint64_t attachmentRevision = receipt._attachmentRevision;
    const bool ownerSupportsTextInput = receipt._ownerSupportsTextInput;
    const bool allowCharacter         = receipt._allowCharacter;
    receipt.Reset();

    if (! currentAttachment)
        return true;

    // A matching character belongs to its key event even if that callback retired its owner, replaced the tree,
    // detached this view, or moved focus. Never retarget it to a successor editor.
    if (! _state || _textInputRevision != attachmentRevision || _host._root.get() != root || (root && rootLifetime.expired()) ||
        _host._keyboardOwnerEpoch != ownerEpoch)
        return true;
    if (! owner)
        return true;
    if (ownerLifetime.expired() || _host.GetFocusControl() != owner || owner->GetHost() != &_host)
        return true;

    if (! allowCharacter)
        return true;
    if (! ownerSupportsTextInput || ! TextInputIsAvailable())
        return true;

    try
    {
        _host.PruneStaleInteractionState();
        if (! _state || _textInputRevision != attachmentRevision || (root && rootLifetime.expired()) || _host._root.get() != root ||
            _host._keyboardOwnerEpoch != ownerEpoch || ownerLifetime.expired() || _host.GetFocusControl() != owner || owner->GetHost() != &_host ||
            ! owner->SupportsTextInput() || ! owner->HasFocus() || ! IsControlEffectivelyInteractive(root, owner))
            return true;
        return owner->OnChar(_host, character, modifiers);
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
namespace
{
bool ValidEmbeddedTextState(const NativeTextInputState& state, bool preview) noexcept
{
    const auto length = state.text.size();
    if (length > 65536 || state.compositionClauseBoundaries.size() > 256 || state.caretIndex > length || state.firstVisibleLine > length ||
        (state.selectionAnchorIndex && *state.selectionAnchorIndex > length))
        return false;
    const auto validRange = [length](std::optional<size_t> first, std::optional<size_t> last) noexcept
    { return first.has_value() == last.has_value() && (! first || (*first <= *last && *last <= length)); };
    if (! validRange(state.compositionStartIndex, state.compositionEndIndex) || ! validRange(state.conversionTargetStartIndex, state.conversionTargetEndIndex))
        return false;
    if (! preview)
        return ! state.compositionStartIndex && ! state.conversionTargetStartIndex && ! state.compositionCursorIndex &&
               state.compositionClauseBoundaries.empty();
    if (! state.compositionStartIndex)
        return false;
    const auto first = *state.compositionStartIndex, last = *state.compositionEndIndex;
    if ((state.conversionTargetStartIndex && (*state.conversionTargetStartIndex < first || *state.conversionTargetEndIndex > last)) ||
        (state.compositionCursorIndex && (*state.compositionCursorIndex < first || *state.compositionCursorIndex > last)))
        return false;
    size_t previous = first;
    for (const auto boundary : state.compositionClauseBoundaries)
    {
        if (boundary < previous || boundary > last)
            return false;
        previous = boundary;
    }
    return true;
}
} // namespace
HRESULT EmbeddedHost::ReadTextInput(EmbeddedTextInputSnapshot& snapshot) noexcept
{
    const Failure::Scope failureScope;
    snapshot = {};
    if (! _state || ! _state->graphics)
        return E_UNEXPECTED;
    if (_state->graphics->_state->thread != GetCurrentThreadId())
        return RPC_E_WRONG_THREAD;
    if (! TextInputIsAvailable())
        return S_FALSE;
    _host.PruneStaleInteractionState();
    auto* control = _host.GetFocusControl();
    if (! control || control != _host._nativeTextInputControl || ! control->SupportsTextInput())
        return S_FALSE;
    try
    {
        // SetText/selection changes may originate outside input dispatch. Read the control, not an old cache.
        TextInputState actual;
        if (! _host.TryReadTextInputState(control, actual))
            return S_FALSE;
        if (_host._imeSession.composing && actual.text != _host.GetNativeTextInputCacheText())
            _host.ClearNativeTextInputCompositionState();
        _host.SyncNativeTextInputSession(control);
        if (! _host.TryReadNativeTextInputState(control, snapshot.state))
            return S_FALSE;
        if (snapshot.state.text.size() > 65536)
        {
            snapshot = {};
            return HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW);
        }
        if (! _state->dirty)
        {
            snapshot.caretBoundsDip    = control->GetTextInputCaretRect(_host, snapshot.state.caretIndex);
            snapshot.viewportBoundsDip = control->GetTextInputViewportRect();
            // W5.3: view-local, where the control is shown (its and its ancestors' render effects and scroll offsets).
            if (snapshot.caretBoundsDip)
                snapshot.caretBoundsDip = RenderEffectsAccess::MapRectOut(*control, *snapshot.caretBoundsDip);
            if (snapshot.viewportBoundsDip)
                snapshot.viewportBoundsDip = RenderEffectsAccess::MapRectOut(*control, *snapshot.viewportBoundsDip);
        }
        snapshot.revision = _textInputRevision + _state->revision;
        snapshot.focusId  = _host._nativeTextInputFocusId;
        return S_OK;
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
}
HRESULT EmbeddedHost::ApplyClipboardCut(const EmbeddedTextInputSnapshot& snapshot) noexcept
{
    const Failure::Scope failureScope;
    const InputScope input(*this);
    try
    {
        EmbeddedTextInputSnapshot current;
        const HRESULT result = ReadTextInput(current);
        if (result != S_OK)
            return result;
        if (current.revision != snapshot.revision || current.focusId != snapshot.focusId || current.state.text != snapshot.state.text ||
            current.state.caretIndex != snapshot.state.caretIndex || current.state.selectionAnchorIndex != snapshot.state.selectionAnchorIndex)
            return HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH);
        if (current.state.readOnly)
            return E_ACCESSDENIED;
        if (current.state.compositionStartIndex || current.state.compositionEndIndex)
            return S_FALSE;
        auto* editor = dynamic_cast<RichTextEditor*>(_host.GetFocusControl());
        return editor ? (editor->Erase(_host, false, false) ? S_OK : S_FALSE) : E_NOTIMPL;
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
HRESULT EmbeddedHost::ApplyClipboardFilePaste(uint64_t revision, uint64_t focusId, const TextClipboardContent& content) noexcept
{
    const Failure::Scope failureScope;
    const InputScope input(*this);
    try
    {
        EmbeddedTextInputSnapshot current;
        const auto result = ReadTextInput(current);
        if (result != S_OK)
            return result;
        if (current.revision != revision || current.focusId != focusId)
            return HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH);
        if (current.state.readOnly)
            return E_ACCESSDENIED;
        if (current.state.compositionStartIndex || current.state.compositionEndIndex)
            return S_FALSE;
        auto* editor = dynamic_cast<RichTextEditor*>(_host.GetFocusControl());
        return editor && editor->ApplyClipboardFilePaste(content) ? S_OK : S_FALSE;
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::length_error&)
    {
        Failure::FailUnexpected();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}
HRESULT EmbeddedHost::ApplyClipboardBitmapPaste(uint64_t revision, uint64_t focusId, const TextClipboardContent& content) noexcept
{
    const Failure::Scope failureScope;
    const InputScope input(*this);
    try
    {
        EmbeddedTextInputSnapshot current;
        const auto result = ReadTextInput(current);
        if (result != S_OK)
            return result;
        if (current.revision != revision || current.focusId != focusId)
            return HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH);
        if (current.state.readOnly)
            return E_ACCESSDENIED;
        if (current.state.compositionStartIndex || current.state.compositionEndIndex)
            return S_FALSE;
        auto* editor = dynamic_cast<RichTextEditor*>(_host.GetFocusControl());
        return editor && editor->ApplyClipboardBitmapPaste(content) ? S_OK : S_FALSE;
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::length_error&)
    {
        Failure::FailUnexpected();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}
HRESULT EmbeddedHost::TransformClipboardPaste(uint64_t revision, uint64_t focusId, const TextClipboardContent& content, std::wstring& replacement) noexcept
{
    const Failure::Scope failureScope;
    const InputScope input(*this);
    try
    {
        EmbeddedTextInputSnapshot current;
        const auto result = ReadTextInput(current);
        if (result != S_OK)
            return result;
        if (current.revision != revision || current.focusId != focusId)
            return HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH);
        if (current.state.readOnly)
            return E_ACCESSDENIED;
        if (current.state.compositionStartIndex || current.state.compositionEndIndex)
            return S_FALSE;
        auto* editor = dynamic_cast<RichTextEditor*>(_host.GetFocusControl());
        if (! editor)
            return E_NOTIMPL;
        bool stale = false;
        if (editor->TryPrepareClipboardPaste(content, replacement, &stale))
            return S_OK;
        if (stale)
            return E_ABORT;
        if (! content.filePaths.empty() || (content.hasHtmlFragment && content.text.empty()))
            return S_FALSE;
        // Rich source paste preserves CR/LF spelling. Ordinary TextField clients retain service normalization.
        replacement = content.text;
        return S_OK;
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::length_error&)
    {
        Failure::FailUnexpected();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}
HRESULT EmbeddedHost::ApplyTextInput(uint64_t revision, const NativeTextInputState& state, EmbeddedTextInputAction action) noexcept
{
    const Failure::Scope failureScope;
    const InputScope input(*this);
    if (! _state || ! _state->graphics)
        return E_UNEXPECTED;
    if (_state->graphics->_state->thread != GetCurrentThreadId())
        return RPC_E_WRONG_THREAD;
    if (action != EmbeddedTextInputAction::Preview && action != EmbeddedTextInputAction::Commit && action != EmbeddedTextInputAction::Cancel)
        return E_INVALIDARG;
    if (! TextInputIsAvailable())
        return S_FALSE;
    _host.PruneStaleInteractionState();
    if (! revision || revision != _textInputRevision + _state->revision)
        return HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH);
    auto* control = _host.GetFocusControl();
    if (! control || control != _host._nativeTextInputControl || ! control->SupportsTextInput())
        return S_FALSE;
    const auto lifetime  = control->GetLifetimeToken();
    const auto stillLive = [&]() noexcept
    { return ! lifetime.expired() && control == _host.GetFocusControl() && control == _host._nativeTextInputControl && control->GetHost() == &_host; };
    try
    {
        TextInputState actual;
        if (! _host.TryReadTextInputState(control, actual))
            return S_FALSE;
        if (action != EmbeddedTextInputAction::Cancel && ! ValidEmbeddedTextState(state, action == EmbeddedTextInputAction::Preview))
            return E_INVALIDARG;
        if (action != EmbeddedTextInputAction::Cancel && actual.readOnly && (action == EmbeddedTextInputAction::Preview || actual.text != state.text))
            return E_ACCESSDENIED;
        if (_host._imeSession.composing && actual.text != _host.GetNativeTextInputCacheText())
            _host.ClearNativeTextInputCompositionState();
        const auto previous       = _host._nativeTextInputStateCache;
        const auto previousText   = _host._nativeTextInputCacheText;
        const auto previousSource = _host._nativeTextInputCacheSource;
        if (action == EmbeddedTextInputAction::Cancel)
        {
            if (! _host._imeSession.composing)
                return S_FALSE;
            const auto base = _host._imeSession.baseState;
            _host.ClearNativeTextInputCompositionState();
            if (base && ! control->ImportTextInputState(_host, *base, false))
                return stillLive() ? E_FAIL : S_OK;
        }
        else
        {
            TextInputState edit       = actual;
            edit.text                 = state.text;
            edit.selectionAnchorIndex = state.selectionAnchorIndex;
            edit.caretIndex           = state.caretIndex;
            edit.firstVisibleLine     = state.firstVisibleLine;
            if (action == EmbeddedTextInputAction::Preview)
            {
                // Allocate the ownership marker before importing the preview so cancellation can identify
                // exactly which text it owns even after the host's synchronized cache has changed.
                std::wstring previewText = edit.text;
                if (! _host._imeSession.composing)
                    _host._imeSession.baseState = actual;
                _host._imeSession.composing                   = true;
                _host._imeSession.compositionStartIndex       = state.compositionStartIndex;
                _host._imeSession.compositionEndIndex         = state.compositionEndIndex;
                _host._imeSession.conversionTargetStartIndex  = state.conversionTargetStartIndex;
                _host._imeSession.conversionTargetEndIndex    = state.conversionTargetEndIndex;
                _host._imeSession.compositionCursorIndex      = state.compositionCursorIndex;
                _host._imeSession.compositionClauseBoundaries = state.compositionClauseBoundaries;
                if (! control->ImportTextInputState(_host, edit, false))
                    return stillLive() ? E_FAIL : S_OK;
                if (! stillLive())
                    return S_OK;
                _host._imeSession.previewText = std::move(previewText);
            }
            else
            {
                // Compare/notify against the pre-composition value even when the final text equals its preview.
                const auto base = _host._imeSession.baseState;
                _host.ClearNativeTextInputCompositionState();
                if (base && ! control->ImportTextInputState(_host, *base, false))
                    return stillLive() ? E_FAIL : S_OK;
                if (! stillLive())
                    return S_OK;
                if (! control->ImportTextInputState(_host, edit, true))
                    return stillLive() ? E_FAIL : S_OK;
            }
        }
        ++_state->revision;
        // The composition preview the host keeps is painted state no control invalidates for (W4.10): the whole surface.
        PaintExtentAccess::MarkFull(_host);
        // An application callback may remove/replace the root or focus another control.
        if (stillLive())
        {
            _host.SyncNativeTextInputSession(control);
            _host.RaiseNativeTextInputAccessibilityEvents(previous, previousText, previousSource);
        }
        return S_OK;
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
HRESULT EmbeddedHost::HitTestTextInput(uint64_t revision, D2D1_POINT_2F point, size_t& index) noexcept
{
    const Failure::Scope failureScope;
    index = 0;
    if (! std::isfinite(point.x) || ! std::isfinite(point.y))
        return E_INVALIDARG;
    EmbeddedTextInputSnapshot snapshot;
    const HRESULT read = ReadTextInput(snapshot);
    if (read != S_OK)
        return read;
    if (! revision || revision != snapshot.revision)
        return HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH);
    if (! InputIsCoherent(false))
        return S_FALSE;
    Control* const focused = _host.GetFocusControl();
    // W5.3: a view-local point in the control's own coordinates.
    const auto hit = focused->TryHitTestTextInputPoint(_host, RenderEffectsAccess::MapPointIn(*focused, point));
    if (! hit || *hit > snapshot.state.text.size())
        return S_FALSE;
    index = *hit;
    return S_OK;
}
HRESULT EmbeddedHost::GetTextInputRangeBounds(uint64_t revision, size_t start, size_t end, D2D1_RECT_F& bounds, bool& clipped) noexcept
{
    const Failure::Scope failureScope;
    bounds  = {};
    clipped = true;
    EmbeddedTextInputSnapshot snapshot;
    const HRESULT read = ReadTextInput(snapshot);
    if (read != S_OK)
        return read;
    if (! revision || revision != snapshot.revision)
        return HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH);
    if (start > end || end > snapshot.state.text.size())
        return E_INVALIDARG;
    if (! InputIsCoherent(false) || ! snapshot.viewportBoundsDip)
        return S_FALSE;
    const auto viewport          = *snapshot.viewportBoundsDip;
    bool found                   = false;
    clipped                      = false;
    const Control* const focused = _host.GetFocusControl();
    const auto accumulate        = [&](const D2D1_RECT_F& own) noexcept
    {
        // W5.3: the snapshot's viewport is view-local as shown; so is each rectangle.
        const D2D1_RECT_F rect = RenderEffectsAccess::MapRectOut(*focused, own);
        const D2D1_RECT_F visible{(std::max)(rect.left, viewport.left),
                                  (std::max)(rect.top, viewport.top),
                                  (std::min)(rect.right, viewport.right),
                                  (std::min)(rect.bottom, viewport.bottom)};
        clipped = clipped || visible.left != rect.left || visible.top != rect.top || visible.right != rect.right || visible.bottom != rect.bottom;
        if (visible.left >= visible.right || visible.top >= visible.bottom)
            return;
        if (! found)
        {
            bounds = visible;
            found  = true;
        }
        else
        {
            bounds.left   = (std::min)(bounds.left, visible.left);
            bounds.top    = (std::min)(bounds.top, visible.top);
            bounds.right  = (std::max)(bounds.right, visible.right);
            bounds.bottom = (std::max)(bounds.bottom, visible.bottom);
        }
    };
    try
    {
        auto* control = _host.GetFocusControl();
        if (start == end)
        {
            const auto caret = control->TryGetTextInputCaretRect(_host, start);
            if (! caret)
            {
                clipped = true;
                return S_FALSE;
            }
            accumulate(*caret);
        }
        else
        {
            const auto rects = control->TryGetTextInputRangeRects(_host, start, end);
            if (! rects)
            {
                clipped = true;
                return S_FALSE;
            }
            for (const auto& rect : *rects)
                accumulate(rect);
        }
        if (! found)
            clipped = true;
        return S_OK;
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
void EmbeddedHost::CancelTextInput() noexcept
{
    const Failure::Scope failureScope;
    const InputScope input(*this);
    if (! _state || (_state->graphics && _state->graphics->_state->thread != GetCurrentThreadId()))
        return;
    ++_state->revision;
    PaintExtentAccess::MarkFull(_host); // the composition the host painted ends (W4.10)
    _host.DeactivateTextInput();
    _host.SetFocusControl(nullptr);
}
// Counts what controls keep between preparations, for GetStatistics only: a read-only walk of the logical tree that
// allocates nothing, so a query never changes the work or memory it reports.
struct RetainedResourceAccess final
{
    static void AddLayout(EmbeddedStatistics& stats, const IDWriteTextLayout* layout, size_t units) noexcept
    {
        if (layout)
        {
            ++stats.retainedTextLayouts;
            stats.retainedTextLayoutUnits += units;
        }
    }
    static void AddBitmap(EmbeddedStatistics& stats, ID2D1Bitmap1* bitmap) noexcept
    {
        if (! bitmap)
            return;
        const D2D1_SIZE_U size = bitmap->GetPixelSize();
        ++stats.retainedBitmaps;
        stats.retainedBitmapBytes += uint64_t(size.width) * size.height * 4u; // DxUi bitmaps are 32-bit BGRA.
    }
    static void AddGrid(EmbeddedStatistics& stats, const Grid& grid) noexcept
    {
        // An omitted multiline tail is one layout shared by the value entries showing the same visible text: count it
        // once, through the tail table, and skip the value entries that hold it.
        const auto sharedTail = [&](const IDWriteTextLayout* layout) noexcept
        {
            for (const auto& tail : grid._cellDisplayLayouts)
                if (tail.layout.get() == layout)
                    return true;
            return false;
        };
        for (const auto& tail : grid._cellDisplayLayouts)
            AddLayout(stats, tail.layout.get(), tail.text.size());
        for (const auto& entry : grid._cellTextLayouts)
        {
            if (entry.layout && ! (entry.truncated && sharedTail(entry.layout.get())))
                AddLayout(stats, entry.layout.get(), entry.text.size());
            if (entry.glyphRunsCaptured && entry.glyphRuns)
                ++stats.retainedGlyphRunCells;
        }
    }
    // An editor's undo and redo entries, their spans and the earlier text an open entry keeps beyond the current text: the
    // count the history's byte budget uses (TextEditHistory::Bytes).
    template <typename History> static uint64_t HistoryBytes(const History& undo, const History& redo, const std::wstring* current) noexcept
    {
        return TextEditHistory::Bytes(undo, redo, current);
    }
    static void AddHistory(EmbeddedStatistics& stats, uint64_t bytes) noexcept
    {
        stats.largestTextHistoryBytes = (std::max)(stats.largestTextHistoryBytes, bytes);
    }
    static void Add(EmbeddedStatistics& stats, const Control& control) noexcept
    {
        ++Detail::Work().frame.treeVisitsStatistics;
        RetainedCacheTotals caches{stats.retainedCacheEntries, stats.retainedCacheBytes};
        RetainedCacheAccess::AddControlTotals(control, caches);
        stats.retainedCacheEntries = caches.entries;
        stats.retainedCacheBytes   = caches.bytes;
        if (const auto* field = dynamic_cast<const TextField*>(&control))
            AddHistory(stats, HistoryBytes(field->_undoHistory, field->_redoHistory, field->_text.get()));
        else if (const auto* combo = dynamic_cast<const ComboBox*>(&control))
            AddHistory(stats, HistoryBytes(combo->_undoHistory, combo->_redoHistory, combo->_text.get()));
        if (const auto* label = dynamic_cast<const Label*>(&control))
            AddLayout(stats, label->_typographyLayout.get(), label->_text.size());
        else if (const auto* button = dynamic_cast<const Button*>(&control))
            AddLayout(stats, button->_preparedIconTextLayout.get(), button->_preparedIconTextLength);
        else if (const auto* field = dynamic_cast<const TextField*>(&control))
        {
            AddLayout(stats, field->_singleLineLayoutCache.layout.get(), field->_singleLineLayoutCache.text.size());
            AddLayout(stats, field->_cachedMultilineLayout.get(), field->_cachedLayoutTextLength);
        }
        else if (const auto* combo = dynamic_cast<const ComboBox*>(&control))
            AddLayout(stats, combo->_singleLineLayoutCache.layout.get(), combo->_singleLineLayoutCache.text.size());
        else if (const auto* grid = dynamic_cast<const Grid*>(&control))
            AddGrid(stats, *grid);
        else if (const auto* editor = dynamic_cast<const RichTextEditor*>(&control))
        {
            const RichText::RichImageResourceStatistics images = editor->GetImageResourceStatistics();
            stats.retainedBitmaps += images.readySources;
            stats.retainedBitmapBytes += images.decodedBytes;
        }
        else if (const auto* pageHost = dynamic_cast<const PageHost*>(&control)) // W5.6: the transition's snapshots
        {
            const uint64_t bytes = PageTransitionAccess::SnapshotBytes(*pageHost);
            stats.pageSnapshotBytes += bytes;
            stats.retainedBitmaps += PageTransitionAccess::SnapshotCount(*pageHost);
            stats.retainedBitmapBytes += bytes;
        }
        else if (const auto* tree = dynamic_cast<const Tree*>(&control)) // W5.5: a collapse's ghost, the same snapshot
        {
            const uint64_t bytes = TreeTransitionAccess::GhostBytes(*tree);
            stats.pageSnapshotBytes += bytes;
            stats.retainedBitmaps += bytes != 0u ? 1u : 0u;
            stats.retainedBitmapBytes += bytes;
        }
        else if (const auto* tabs = dynamic_cast<const TabControl*>(&control)) // the same snapshot, for two pictures
        {
            // W5.4: the page that leaves, while the page change fades. W5.9: a dragged tab. Both can be held at once.
            for (const uint64_t bytes : {PageTransitionAccess::TabPagePictureBytes(*tabs), PageTransitionAccess::TabLiftedPictureBytes(*tabs)})
            {
                stats.pageSnapshotBytes += bytes;
                stats.retainedBitmaps += bytes != 0u ? 1u : 0u;
                stats.retainedBitmapBytes += bytes;
            }
        }
        for (size_t index = 0u, count = control.GetLogicalChildCount(); index < count; ++index)
            if (const Control* child = control.GetLogicalChild(index))
                Add(stats, *child);
    }
    static void AddTooltip(EmbeddedStatistics& stats, const TooltipLayer& tooltip) noexcept
    {
        AddLayout(stats, tooltip._layoutCache.layout.get(), tooltip._text.size());
        // W5.4: a fade out's picture, held until the fade lands.
        size_t leavingTextLength = 0u;
        if (IDWriteTextLayout* const leaving = tooltip.LeavingLayout(leavingTextLength))
            AddLayout(stats, leaving, leavingTextLength);
    }
};
uint64_t EmbeddedHost::PreparationCount() const noexcept
{
    return _state ? _state->stats.preparations : 0u;
}
EmbeddedStatistics EmbeddedHost::GetStatistics() const noexcept
{
    if (! _state)
        return {};
    auto stats = _state->stats;
    // Brush objects: the keyed ones (a key only transitions drew holds a color, not a brush) and the transition brushes.
    stats.cachedBrushes =
        _host._transitionBrushes.size() +
        static_cast<uint64_t>(std::ranges::count_if(_host._brushCache, [](const auto& entry) noexcept { return entry.second.brush != nullptr; }));
    stats.cachedTextFormats = _host._configuredTextFormats.size();
    if (_host._root)
        RetainedResourceAccess::Add(stats, *_host._root);
    RetainedResourceAccess::AddTooltip(stats, _host._tooltipLayer);
    RetainedCacheTotals hostCaches{stats.retainedCacheEntries, stats.retainedCacheBytes};
    RetainedCacheAccess::AddHostTotals(_host, hostCaches);
    stats.retainedCacheEntries = hostCaches.entries;
    stats.retainedCacheBytes   = hostCaches.bytes;
    return stats;
}
void RetainedCacheAccess::Drop(EmbeddedHost& host) noexcept
{
    if (! host._state || host._state->Preparing() || host._detaching || host._replacingDevice)
        return;
    auto& s = *host._state;
    // The surface persists between preparations while its size is unchanged; a fresh view has none. The size is kept, so
    // the next Prepare allocates a replacement without treating the frame as a resize (which would cancel a capture).
    if (host._host._d2dContext)
        host._host._d2dContext->SetTarget(nullptr);
    s.bitmap.reset();
    s.view.reset();
    s.texture.reset();
    s.stats.surfaceBytes = 0u;
    s.ResetSurfaceReadiness();
    Drop(host._host);
    host.MarkDirty();
}
void RetainedCacheAccess::Count(EmbeddedHost& host, std::vector<RetainedCacheCount>& out)
{
    Count(host._host, out);
    out.push_back({"EmbeddedHost.State.texture", host._state && host._state->texture ? 1u : 0u, true, host._state ? host._state->stats.surfaceBytes : 0u});
}
#if DXUI_ENABLE_DIAGNOSTICS
void EmbeddedHost::DebugDropRetainedStateForTest() noexcept
{
    RetainedCacheAccess::Drop(*this);
}
HRESULT EmbeddedHost::DebugReadSurfaceForTest(WindowHostBitmapCapture& out) noexcept
{
    const Failure::Scope failureScope;
    out = {};
    if (! _state || ! _state->texture || ! _state->graphics)
        return S_FALSE;
    auto& g = *_state->graphics->_state;
    if (g.thread != GetCurrentThreadId())
        return RPC_E_WRONG_THREAD;
    D3D11_TEXTURE2D_DESC desc{};
    _state->texture->GetDesc(&desc);
    desc.BindFlags      = 0u;
    desc.MiscFlags      = 0u;
    desc.Usage          = D3D11_USAGE_STAGING;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    wil::com_ptr_nothrow<ID3D11Texture2D> staging;
    RETURN_IF_FAILED(g.device->CreateTexture2D(&desc, nullptr, staging.put()));
    wil::com_ptr_nothrow<ID3D11DeviceContext> context;
    g.device->GetImmediateContext(context.put());
    context->CopyResource(staging.get(), _state->texture.get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    RETURN_IF_FAILED(context->Map(staging.get(), 0u, D3D11_MAP_READ, 0u, &mapped));
    const auto unmap = wil::scope_exit([&]() noexcept { context->Unmap(staging.get(), 0u); });
    out.widthPx      = desc.Width;
    out.heightPx     = desc.Height;
    out.bgraPixels.resize(static_cast<size_t>(desc.Width) * desc.Height * 4u);
    for (UINT row = 0u; row < desc.Height; ++row)
        std::copy_n(static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(mapped.RowPitch) * row,
                    static_cast<size_t>(desc.Width) * 4u,
                    out.bgraPixels.data() + static_cast<size_t>(row) * desc.Width * 4u);
    return S_OK;
}
#endif
} // namespace DxUi
