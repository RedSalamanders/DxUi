#include "DxUi.CompositionLayers.h"

#include "DxUi.Internal.h"
#include "Support/CountedCreation.h"
#include "Support/LiveResourceCount.h"
#include "Support/RetainedCaches.Tests.Hooks.h"
#include "Support/WorkCounters.h"

#include <d3d11.h>
#include <dcomp.h>
#include <dxgi1_2.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <new>
#include <utility>

// Compositor layers, slice 1 (W5.9; design .build/conductor/w5-9-DESIGN.md sections 2, 3 and 5). One layer per promoted
// subtree: a DirectComposition surface (B8G8R8A8, premultiplied) as the content of a child visual of the host's root visual,
// painted inside the main frame on a device context of the layers' own, with the host context's DPI, unit mode, antialiasing
// and text settings, under the main world shifted by the layer's origin; the main surface no longer paints the subtree.
namespace DxUi
{
namespace
{
#if DXUI_ENABLE_DIAGNOSTICS
// The switches only tests and measurements set (Detail::Debug...ForTest): compiled only under DXUI_ENABLE_DIAGNOSTICS, as the
// motion probe (DxUi.AnimatedAssignment.h), so a build without it reads no thread-local in a layer paint (review L5).
thread_local bool t_layersEnabled = true;
thread_local bool t_layerRecords  = false;
// How a promotion's commit is confirmed (round 2a). Round 2f: the product rule is variant (b), NextFrame: the subtree leaves the main
// surface at the next presented frame and the UI thread never waits for the compositor (the wait, variant a, blocked it 6.1 ms at the
// median and up to 13.5 to 17.2 ms at the 95th percentile per promotion, while no rule ever showed the subtree nowhere). Wait and the
// composed-frame variants stay selectable for tests and measurements only.
thread_local Detail::PromotionConfirmForTest t_promotionConfirm = Detail::PromotionConfirmForTest::NextFrame;
thread_local Detail::LayerPaintFailureForTest t_failNextPaint   = Detail::LayerPaintFailureForTest::None;
thread_local HRESULT t_failNextPaintHr                          = E_FAIL;
thread_local HRESULT t_failNextWaitHr                           = S_OK;
thread_local HRESULT t_failNextCommitHr                         = S_OK; // round 2g: the next commit of the layers reports it (once)
thread_local bool t_compositorIdle                              = false;
thread_local bool t_demotionInPresentFrame                      = false; // round 2e, measurement only
thread_local bool t_popupMaterialOnLayer                        = false; // round 2f, measurement only
std::atomic<uint64_t> g_releaseCommits{0u};
#endif

// Layers paint their subtrees (always, without DXUI_ENABLE_DIAGNOSTICS).
[[nodiscard]] bool LayersEnabled() noexcept
{
#if DXUI_ENABLE_DIAGNOSTICS
    return t_layersEnabled;
#else
    return true;
#endif
}

[[nodiscard]] int64_t Ticks() noexcept
{
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    return now.QuadPart;
}

#if DXUI_ENABLE_DIAGNOSTICS
// Round 2a (review finding 5): the compositor composes: its last frame is within four frame periods of now (DirectComposition's
// frame statistics, in their own time base). A compositor that is not composing (a locked or disconnected session, a display
// asleep) is not waited on.
[[nodiscard]] bool Composing(IDCompositionDevice2& device) noexcept
{
    if (t_compositorIdle)
        return false;
    DCOMPOSITION_FRAME_STATISTICS statistics{};
    if (FAILED(device.GetFrameStatistics(&statistics)) || statistics.timeFrequency.QuadPart <= 0 || statistics.lastFrameTime.QuadPart == 0)
        return false;
    const DXGI_RATIONAL rate = statistics.currentCompositionRate;
    const double period      = rate.Numerator != 0u && rate.Denominator != 0u
                                   ? static_cast<double>(statistics.timeFrequency.QuadPart) * rate.Denominator / rate.Numerator
                                   : static_cast<double>(statistics.timeFrequency.QuadPart) / 60.0;
    const auto since         = static_cast<double>(statistics.currentTime.QuadPart - statistics.lastFrameTime.QuadPart);
    return since <= 4.0 * period;
}

// Variant (c): how many composition frames that began after `ticks` (QueryPerformanceCounter) have completed, counted up to
// `wanted` (DCompositionGetFrameId and DCompositionGetStatistics, looked up at run time: they are not in every dcomp.dll). 0 when
// the statistics cannot be read.
[[nodiscard]] uint32_t ComposedFramesSince(int64_t ticks, uint32_t wanted) noexcept
{
    using GetFrameId    = HRESULT(WINAPI*)(COMPOSITION_FRAME_ID_TYPE, COMPOSITION_FRAME_ID*);
    using GetStatistics = HRESULT(WINAPI*)(COMPOSITION_FRAME_ID, COMPOSITION_FRAME_STATS*, UINT, COMPOSITION_TARGET_ID*, UINT*);
    struct Api final
    {
        GetFrameId frameId       = nullptr;
        GetStatistics statistics = nullptr;
    };
    static const Api api = []() noexcept
    {
        Api found;
        if (const HMODULE module = GetModuleHandleW(L"dcomp.dll"))
        {
            found.frameId    = reinterpret_cast<GetFrameId>(reinterpret_cast<void*>(GetProcAddress(module, "DCompositionGetFrameId")));
            found.statistics = reinterpret_cast<GetStatistics>(reinterpret_cast<void*>(GetProcAddress(module, "DCompositionGetStatistics")));
        }
        return found;
    }();
    COMPOSITION_FRAME_ID id = 0u;
    if (! api.frameId || ! api.statistics || FAILED(api.frameId(COMPOSITION_FRAME_ID_COMPLETED, &id)))
        return 0u;
    uint32_t count = 0u;
    for (; count < wanted && id != 0u; --id)
    {
        COMPOSITION_FRAME_STATS statistics{};
        if (FAILED(api.statistics(id, &statistics, 0u, nullptr, nullptr)) || statistics.startTime <= static_cast<uint64_t>(ticks))
            break;
        ++count;
    }
    return count;
}

[[nodiscard]] double TicksToMicroseconds(uint64_t ticks) noexcept
{
    LARGE_INTEGER frequency{};
    QueryPerformanceFrequency(&frequency);
    return frequency.QuadPart > 0 ? static_cast<double>(ticks) * 1'000'000.0 / static_cast<double>(frequency.QuadPart) : 0.0;
}
#endif

// The fewest device pixels (at most 31) whose length in DIPs is whole at `scale`: 1 at 100 %, 2 at 200 % (a pixel is half a DIP
// there), 3 at 150 %, 5 at 125 %, 7 at 175 % (review L6).
[[nodiscard]] float WholeDipPeriod(float scale) noexcept
{
    for (float pixels = 1.0f; pixels < 32.0f; pixels += 1.0f)
    {
        const float dip = pixels / scale;
        if (dip == std::round(dip) && dip * scale == pixels)
            return pixels;
    }
    return 1.0f;
}

// The layer's origin in the view, at or before `px` and at most `period - 1` pixels before it (as PageTransition's ExactOrigin,
// with the place DirectComposition gave the update in its surface): the paint's world is shifted by (offset - origin) / scale
// DIPs, a whole number where one exists, so every coordinate the paint rounds lands exactly offset - origin pixels from where
// the main surface puts it. DirectComposition may hand out any place in a shared texture (BeginDraw's offset); at 150 % an
// offset of 1 pixel is 2/3 DIP, which moved glyphs by a pixel before this.
[[nodiscard]] float ExactOrigin(float worldOffsetDip, float scale, float offsetPx, float px, float period) noexcept
{
    for (float candidate = px; candidate > px - period; candidate -= 1.0f)
    {
        const float shift = offsetPx - candidate;
        const float dip   = shift / scale;
        if (dip == std::round(dip) && dip * scale == shift)
            return candidate;
    }
    for (float candidate = px; candidate > px - period; candidate -= 1.0f)
    {
        const float shift = offsetPx - candidate;
        if ((worldOffsetDip + (shift / scale)) * scale == (worldOffsetDip * scale) + shift)
            return candidate;
    }
    return px;
}
} // namespace

// Where a layer is in design 3.4's protocol. Promoting: the layer is painted while the main surface still paints the subtree,
// until a presented frame's commit shows it. Promoted: the main surface no longer paints the subtree. Demoting: the main surface
// paints the subtree again; the visual goes once a later frame has presented that (never a frame with the subtree nowhere).
enum class LayerState : uint8_t
{
    Promoting,
    Promoted,
    Demoting,
};

// One promoted subtree. Slice 1 writes neither offset, opacity nor clip: the visual sits at the layer's origin, opacity 1.
struct CompositionLayer final
{
    CompositionLayer()                                   = default;
    ~CompositionLayer()                                  = default;
    CompositionLayer(const CompositionLayer&)            = delete;
    CompositionLayer& operator=(const CompositionLayer&) = delete;
    CompositionLayer(CompositionLayer&&)                 = delete;
    CompositionLayer& operator=(CompositionLayer&&)      = delete;
    const Control* owner                                 = nullptr;
    std::weak_ptr<int> ownerLifetime;
    wil::com_ptr_nothrow<IDCompositionVisual2> visual;
    wil::com_ptr_nothrow<IDCompositionSurface> content;
    SIZE sizePx{};
    POINT originPx{};
    POINT surfaceOffsetPx{};
    DXGI_SURFACE_DESC described{}; // the surface the last BeginDraw handed out (diagnostics)
    uint64_t bytes        = 0u;
    uint64_t paints       = 0u;
    uint64_t paintedFrame = 0u;
    uint64_t drawTicks    = 0u; // QueryPerformanceCounter ticks of the last paint, BeginDraw to EndDraw
    bool visualAdded      = false;
    bool undrawn          = false; // the surface's last update was not wholly drawn (from its BeginDraw to a whole paint)
    LayerState state      = LayerState::Promoting;
    uint64_t mainFrame    = 0u; // the last frame whose main surface painted the subtree (Promoting, Demoting)
    uint64_t divertFrame  = 0u; // the last frame whose main surface left the subtree to the layer (Promoted)
    uint64_t mainShown    = 0u; // Demoting: the presented frame that put the subtree back into the main surface
    uint64_t diverts      = 0u; // diagnostics: the main passes that left the subtree to the layer
    // Round 2a (review finding 4): the main surface holds the subtree's whole extent (a main pass painted it under a paint area
    // holding that extent, and none has left it to the layer since). A visual's removal waits for it.
    bool mainWhole = false;
    // A paint of the layer failed in this frame: the frame keeps the decision it began with (a Promoted layer stays out of the main
    // surface, so a region frame never paints part of it), and the frame's end demotes it through the protocol.
    bool retiring = false;
    // Round 3: sent back by a refusal whose picture the layer cannot show (a page transition, an open Direct2D layer, a popup
    // material or a backdrop pane): its visual keeps the picture it showed until it goes, never painted again (no mirror).
    bool keepsPicture = false;
    // Round 2a (review finding 5): Promoting, committed, its commit not yet confirmed; when the last commit returned; the frames
    // asked for its confirmation; the presented frames counted when it was first committed, and from there to the take-out frame.
    bool committed           = false; // a commit has shown its visual with painted content (review finding 8)
    bool confirmPending      = false;
    int64_t commitTicks      = 0;
    uint32_t confirmAsks     = 0u;
    uint64_t commitPresented = 0u;
    uint32_t promotionFrames = 0u;
    // The promotion's UI thread time (QueryPerformanceCounter ticks): the frame that painted the layer while the main surface held
    // the subtree, with its commit and wait, then the frame that took the subtree out of the main surface.
    uint64_t promotionTicks     = 0u;
    uint64_t promotionWaitTicks = 0u;
    bool removalPending         = false; // promoted; the frame that takes the subtree out of the main surface is still to come
    bool promotionMeasured      = false;
    // Round 2b: a main pass of this frame met the subtree where a layer cannot show what the main surface shows (Divert); the
    // frame's end sends the layer back to the main surface through the protocol.
    uint64_t refusedFrame = 0u;
    // The world and pixel scale the subtree was last met under (Panel::Paint's), so the end of a frame can ask whether its extent
    // still meets the view.
    D2D1_MATRIX_3X2_F world = D2D1::Matrix3x2F::Identity();
    D2D1_SIZE_F scale{1.0f, 1.0f};
    // Round 2d (diagnostics, Describe): the layer's part of the visual tree as made on the shared device (the content's size, the
    // offset, the visual in the tree) and as this host last committed it; a difference is what another host's commit publishes.
    SIZE deviceContentPx{};
    POINT deviceOffsetPx{};
    bool deviceInTree = false;
    SIZE committedContentPx{};
    POINT committedOffsetPx{};
    bool committedInTree = false;
    // Round 2d: the surface that is the visual's content on the device (ApplyTree), and the offset still to be made there.
    wil::com_ptr_nothrow<IDCompositionSurface> shown;
    D2D1_POINT_2F offsetPx{};
    bool offsetPending = false;
    Detail::LiveResourceCount live;
    WindowHostBitmapCapture record;
};

struct CompositionLayers final
{
    CompositionLayers()                                    = default;
    ~CompositionLayers()                                   = default;
    CompositionLayers(const CompositionLayers&)            = delete;
    CompositionLayers& operator=(const CompositionLayers&) = delete;
    CompositionLayers(CompositionLayers&&)                 = delete;
    CompositionLayers& operator=(CompositionLayers&&)      = delete;
    std::vector<std::unique_ptr<CompositionLayer>> layers;
    wil::com_ptr_nothrow<ID2D1DeviceContext> context; // the layers' own, on the host's Direct2D device
    uint64_t frame     = 1u;
    bool commitPending = false;
    // The host's frame between BeginFrame and EndFrame: its successful presents when it began, and when it began; the context it
    // paints its own target with (review M6), and whether it only captures (review L3).
    ID2D1DeviceContext* frameContext = nullptr;
    bool captureOnly                 = false;
    bool wholeFrame                  = false; // the frame paints the whole view (round 2a)
    bool quietFrame                  = false; // the frame repaints only what the last end of frame asked for (round 2a)
    bool asked                       = false; // askedRegion is what the next frame repaints if nothing else changes
    std::array<RECT, 8u> askedRects{};        // ControlHost::PaintRegion's rectangles (a private type: copied, sizes checked)
    uint8_t askedCount = 0u;
    bool askedFull     = false;
    // Review L3: the pixel bytes (width * height * 4) of the surfaces of visuals taken out or given new content whose change no
    // commit of this host has published yet: the device's committed tree holds them until then (HeldBytes).
    uint64_t pendingBytes                   = 0u;
    uint64_t peakBytes                      = 0u; // the most held at once (HeldBytes) since the host's first layers object (review L4: kept when idle)
    uint64_t askedEpoch                     = 0u; // the host's invalidation epoch then (W2.4): no invalidation since, the region is the asked one
    uint64_t presentedFrames                = 0u;
    bool frameBegun                         = false;
    uint64_t presentsAtBegin                = 0u;
    int64_t frameStartTicks                 = 0;
    uint64_t commits                        = 0u; // diagnostics: the layers' commits, and the visuals with painted content each left on screen
    size_t shownVisuals                     = 0u;
    uint64_t undrawnCommits                 = 0u;   // diagnostics: commits made while a visual in the tree held a surface not wholly drawn
    uint64_t failedCommits                  = 0u;   // diagnostics (round 2g): the layers' commits that reported a failure
    uint32_t commitRetries                  = 0u;   // round 2g: frames asked in a row to retry a failed commit (bounded)
    HRESULT lost                            = S_OK; // a device-loss result a layer paint met; Render's loss handling reads it (DeviceLoss)
    Detail::LayerRefusalForTest lastRefusal = Detail::LayerRefusalForTest::None; // diagnostics (Describe, round 2b)
    uint64_t backdropPanes                  = 0u;                                // round 2c: panes SurfaceBackdropAccess::Prepare met (NoteBackdropPane)
    uint64_t popupSurfaces                  = 0u;                                // round 2d: popup material surfaces painted (NotePopupMaterial)
    size_t removalsOnDevice                 = 0u; // round 2d (Describe): committed visuals taken out of the tree on the device, not yet committed
    // Round 2d: the visuals of dropped layers still in the tree, taken out right before this host's next commit (ApplyTree); its
    // capacity holds every layer (Promote reserves), so RemoveLayer never allocates.
    std::vector<wil::com_ptr_nothrow<IDCompositionVisual2>> removals;
};

namespace Detail
{
void CompositionLayersDeleter::operator()(CompositionLayers* layers) const noexcept
{
    delete layers;
}
} // namespace Detail

namespace
{
// Review L3: the pixel bytes of the surface the layer's visual shows on the device (ApplyTree).
[[nodiscard]] uint64_t ShownBytes(const CompositionLayer& layer) noexcept
{
    return layer.shown ? static_cast<uint64_t>(layer.deviceContentPx.cx) * static_cast<uint64_t>(layer.deviceContentPx.cy) * 4u : 0u;
}

// Review L3: the pixel bytes of every surface of the layers alive now: each layer's newest surface, the one its visual shows when
// that is another (until the commit that shows the newest), and those of visuals taken out or given new content until a commit
// publishes it (pendingBytes). The compositor may hold a surface a little longer, until it composes without it; the staging
// textures and records kept for tests (RecordLayer) are not counted.
[[nodiscard]] uint64_t HeldBytes(const CompositionLayers& layers) noexcept
{
    uint64_t held = layers.pendingBytes;
    for (const auto& layer : layers.layers)
        held += layer->bytes + (layer->shown != layer->content ? ShownBytes(*layer) : 0u);
    return held;
}

#if DXUI_ENABLE_DIAGNOSTICS
// Review L4: the diagnostics of a host's layers object freed idle (EndFrame), on the host's thread: Describe reads them while the
// host has no layers object, and the next one the host makes goes on from them; a release of the host's layers forgets them.
struct IdleFigures final
{
    const ControlHost* host                 = nullptr;
    uint64_t commits                        = 0u;
    uint64_t undrawnCommits                 = 0u;
    uint64_t failedCommits                  = 0u;
    uint64_t peakBytes                      = 0u;
    Detail::LayerRefusalForTest lastRefusal = Detail::LayerRefusalForTest::None;
};
thread_local IdleFigures t_idleFigures;
#endif

// Drops the layer; its visual, if in the tree, is taken out of the root visual right before this host's next commit (ApplyTree).
void RemoveLayer(CompositionLayers& layers, size_t index, IDCompositionVisual2* root) noexcept
{
    CompositionLayer& layer = *layers.layers[index];
    // Review L3: the surface the visual shows stays alive in the committed tree until the removal is committed.
    if (layer.visual && layer.visualAdded)
        layers.pendingBytes += ShownBytes(layer);
    if (layer.visual)
    {
        // Never allocates: Promote reserved room for every layer it made (a removal is never lost: at once otherwise).
        if (layer.visualAdded && layers.removals.size() < layers.removals.capacity())
            layers.removals.push_back(std::move(layer.visual));
        else if (layer.visualAdded && root)
        {
            static_cast<void>(root->RemoveVisual(layer.visual.get()));
            ++layers.removalsOnDevice;
        }
        layers.commitPending = true;
    }
    layers.layers.erase(layers.layers.begin() + static_cast<std::ptrdiff_t>(index));
}

// The surface a paint made and did not wholly draw never becomes the visual's content: it is dropped with its pending place, and
// the visual keeps what it showed (round 2d).
void DropUnshown(CompositionLayer& layer) noexcept
{
    if (layer.content != layer.shown)
    {
        layer.content = layer.shown;
        layer.sizePx  = layer.shown ? layer.deviceContentPx : SIZE{};
        layer.bytes   = static_cast<uint64_t>(layer.sizePx.cx) * static_cast<uint64_t>(layer.sizePx.cy) * 4u;
        layer.undrawn = false; // the shown surface was not drawn in this paint
    }
    if (layer.offsetPending && layer.deviceInTree)
    {
        layer.offsetPending = false;
        layer.originPx      = layer.deviceOffsetPx;
    }
}

// Round 2d: the changes of the layers' visual tree (a visual's content, its offset, its place in the root visual) are made on the
// shared composition device only here, right before this host's own commit, so that another host's commit on the device never
// publishes them first. A surface not wholly drawn is never set as content. A change that fails retires its layer (EndFrame).
// Accepted: a repaint of a surface that is already a shown visual's content (its BeginDraw and EndDraw, a failed one included) is
// published by whichever commit on the device comes first; it matters only while this host's own frame did not present. There is
// no second surface per layer.
void ApplyTree(CompositionLayers& layers, IDCompositionVisual2* root) noexcept
{
    for (auto& visual : layers.removals)
    {
        if (root)
            static_cast<void>(root->RemoveVisual(visual.get()));
        static_cast<void>(visual->SetContent(nullptr));
        ++layers.removalsOnDevice;
    }
    layers.removals.clear();
    for (const auto& entry : layers.layers)
    {
        CompositionLayer& layer = *entry;
        if (! layer.visual)
            continue;
        if (layer.content && layer.content != layer.shown && ! layer.undrawn)
        {
            if (FAILED(layer.visual->SetContent(layer.content.get())))
            {
                layer.retiring = true;
                continue;
            }
            // Review L3: the surface shown until now stays alive in the committed tree until this change is committed.
            if (layer.visualAdded)
                layers.pendingBytes += ShownBytes(layer);
            layer.shown           = layer.content;
            layer.deviceContentPx = layer.sizePx;
        }
        if (layer.offsetPending)
        {
            static_cast<void>(layer.visual->SetOffsetX(layer.offsetPx.x));
            static_cast<void>(layer.visual->SetOffsetY(layer.offsetPx.y));
            layer.offsetPending  = false;
            layer.deviceOffsetPx = POINT{static_cast<LONG>(layer.offsetPx.x), static_cast<LONG>(layer.offsetPx.y)};
        }
        if (! layer.visualAdded && layer.shown && root)
        {
            // Above the root visual's content and every sibling (FALSE, no reference visual).
            if (FAILED(root->AddVisual(layer.visual.get(), FALSE, nullptr)))
            {
                layer.retiring = true;
                continue;
            }
            layer.visualAdded  = true;
            layer.deviceInTree = true;
        }
    }
}

// The device's Commit, or the failure a test forced on it (DebugFailNextLayerCommitForTest: nothing is committed then).
[[nodiscard]] HRESULT CommitDevice(IDCompositionDevice2& device) noexcept
{
#if DXUI_ENABLE_DIAGNOSTICS
    if (const HRESULT forced = std::exchange(t_failNextCommitHr, S_OK); FAILED(forced))
        return forced;
#endif
    return device.Commit();
}

// Commits what the layers changed on the device (made there first, ApplyTree), and notes what the compositor then shows.
// Round 2g: a commit that fails shows nothing this host can count on and confirms nothing: no layer is marked committed, and what
// the layers changed on the device stays there, pending (the next commit on the device publishes it); the caller retires the layers.
[[nodiscard]] HRESULT CommitLayers(CompositionLayers& layers, IDCompositionDevice2& device, IDCompositionVisual2* root) noexcept
{
    ApplyTree(layers, root);
    if (const HRESULT failed = CommitDevice(device); FAILED(failed))
    {
        ++layers.failedCommits;
        return failed;
    }
    layers.commitPending = false;
    layers.commitRetries = 0u;
    ++layers.commits;
    layers.removalsOnDevice = 0u;
    layers.pendingBytes     = 0u; // review L3: the surfaces only the committed tree held are let go
    for (const auto& layer : layers.layers)
    {
        layer->committed          = layer->committed || (layer->visualAdded && layer->paints != 0u);
        layer->committedContentPx = layer->deviceContentPx;
        layer->committedOffsetPx  = layer->deviceOffsetPx;
        layer->committedInTree    = layer->deviceInTree;
    }
    layers.shownVisuals = static_cast<size_t>(
        std::count_if(layers.layers.begin(), layers.layers.end(), [](const auto& layer) noexcept { return layer->visualAdded && layer->paints != 0u; }));
    if (std::any_of(layers.layers.begin(), layers.layers.end(), [](const auto& layer) noexcept {
        return layer->visualAdded && layer->undrawn && layer->content == layer->shown;
    }))
        ++layers.undrawnCommits;
    return S_OK;
}

// Round 2g: the layers' commit failed (the composition device lost, memory short). Every layer leaves through the protocol: one that
// no commit has shown goes at once (the main surface has held its subtree all along; its visual, if made on the device, is taken out
// at the next commit), a shown one is demoted (the main surface paints the subtree from the next frame; its visual goes as the
// protocol says, after a later commit that succeeds). A device loss goes to Render's loss handling at the next frame (DeviceLoss),
// and nothing more is committed on that device (EndFrame, ReleasePromoted). A failure that is not a loss asks a frame to retry the
// commit a bounded number of times; what stays pending is published by the next commit that succeeds. The frame to ask for.
enum class AfterFailedCommit : uint8_t
{
    Nothing,
    WholeFrame,
    RetryFrame,
};
[[nodiscard]] AfterFailedCommit RetireAfterFailedCommit(CompositionLayers& layers, HRESULT failure, IDCompositionVisual2* root) noexcept
{
    const bool lost = IsDeviceLossHResult(failure);
    if (lost)
        layers.lost = failure;
    bool changed = false;
    for (size_t index = layers.layers.size(); index-- > 0u;)
    {
        CompositionLayer& layer = *layers.layers[index];
        if (! layer.committed)
        {
            RemoveLayer(layers, index, root);
            changed = true;
        }
        else if (layer.state != LayerState::Demoting)
        {
            layer.state          = LayerState::Demoting;
            layer.mainShown      = 0u;
            layer.confirmPending = false;
            layer.removalPending = false;
            changed              = true;
        }
    }
    constexpr uint32_t kCommitRetries = 8u;
    if (lost || changed)
        return AfterFailedCommit::WholeFrame; // the main surface paints every subtree whole again; a loss is handled in that frame
    return ++layers.commitRetries <= kCommitRetries ? AfterFailedCommit::RetryFrame : AfterFailedCommit::Nothing;
}

// The layer is `control`'s (review M1): same address AND the same live lifetime token, so a control made at a destroyed owner's
// address is never taken for it.
[[nodiscard]] bool OwnedBy(const CompositionLayer& layer, const Control& control) noexcept
{
    if (layer.owner != &control || layer.ownerLifetime.expired())
        return false;
    const std::weak_ptr<int> token = GetControlLifetimeToken(control);
    return ! layer.ownerLifetime.owner_before(token) && ! token.owner_before(layer.ownerLifetime);
}

// `control`'s layer, or nullptr.
[[nodiscard]] CompositionLayer* FindLayer(const CompositionLayers& layers, const Control& control) noexcept
{
    for (const auto& layer : layers.layers)
        if (OwnedBy(*layer, control))
            return layer.get();
    return nullptr;
}

// Drops the layers whose owner is gone, before any match (their visuals go at the next commit).
void DropExpired(CompositionLayers& layers, IDCompositionVisual2* root) noexcept
{
    for (size_t index = layers.layers.size(); index-- > 0u;)
        if (layers.layers[index]->ownerLifetime.expired())
            RemoveLayer(layers, index, root);
}

#if DXUI_ENABLE_DIAGNOSTICS
// Copies the update rectangle of the surface DirectComposition handed out, after Direct2D's EndDraw and before the surface's
// own EndDraw, into the layer's record (test programs only, DebugSetLayerRecordsForTest).
void RecordLayer(IDXGISurface& surface, POINT offset, CompositionLayer& layer) noexcept
try
{
    layer.record = {};
    wil::com_ptr_nothrow<ID3D11Texture2D> texture;
    UINT subresource = 0u;
    // The surface may be one slice of a texture DirectComposition shares: its resource and subresource index, where DXGI says.
    const auto surface2 = wil::try_com_query_nothrow<IDXGISurface2>(&surface);
    if (! surface2 || FAILED(surface2->GetResource(IID_PPV_ARGS(texture.put()), &subresource)) || ! texture)
    {
        texture     = wil::try_com_query_nothrow<ID3D11Texture2D>(&surface);
        subresource = 0u;
    }
    if (! texture)
        return;
    wil::com_ptr_nothrow<ID3D11Device> device;
    texture->GetDevice(device.put());
    wil::com_ptr_nothrow<ID3D11DeviceContext> immediate;
    device->GetImmediateContext(immediate.put());
    D3D11_TEXTURE2D_DESC desc{};
    texture->GetDesc(&desc);
    const auto width  = static_cast<UINT>(layer.sizePx.cx);
    const auto height = static_cast<UINT>(layer.sizePx.cy);
    D3D11_TEXTURE2D_DESC staging{};
    staging.Width            = width;
    staging.Height           = height;
    staging.MipLevels        = 1u;
    staging.ArraySize        = 1u;
    staging.Format           = desc.Format;
    staging.SampleDesc.Count = 1u;
    staging.Usage            = D3D11_USAGE_STAGING;
    staging.CPUAccessFlags   = D3D11_CPU_ACCESS_READ;
    wil::com_ptr_nothrow<ID3D11Texture2D> copy;
    if (FAILED(device->CreateTexture2D(&staging, nullptr, copy.put())) || ! copy)
        return;
    const D3D11_BOX box{
        static_cast<UINT>(offset.x), static_cast<UINT>(offset.y), 0u, static_cast<UINT>(offset.x) + width, static_cast<UINT>(offset.y) + height, 1u};
    immediate->CopySubresourceRegion(copy.get(), 0u, 0u, 0u, 0u, texture.get(), subresource, &box);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(immediate->Map(copy.get(), 0u, D3D11_MAP_READ, 0u, &mapped)))
        return;
    const auto unmap      = wil::scope_exit([&]() noexcept { immediate->Unmap(copy.get(), 0u); });
    layer.record.widthPx  = width;
    layer.record.heightPx = height;
    layer.record.bgraPixels.resize(static_cast<size_t>(width) * height * 4u);
    for (UINT row = 0u; row < height; ++row)
        std::copy_n(static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(row) * mapped.RowPitch,
                    static_cast<size_t>(width) * 4u,
                    layer.record.bgraPixels.data() + static_cast<size_t>(row) * width * 4u);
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

// The subtree's extent under `world` at `scale`, in device pixels of the view, clipped to the view; the whole view when the
// subtree declares no extent. False when nothing of it is in the view.
[[nodiscard]] bool ViewRectPx(
    ControlHost& host, const Control& child, const D2D1_MATRIX_3X2_F& world, D2D1_SIZE_F scale, D2D1_SIZE_F viewPx, D2D1_RECT_F& rect) noexcept
{
    const float viewW = viewPx.width;
    const float viewH = viewPx.height;
    rect              = D2D1::RectF(0.0f, 0.0f, viewW, viewH);
    D2D1_RECT_F extent{};
    if (PaintExtentAccess::Extent(host, child, extent))
    {
        const D2D1_POINT_2F corners[4] = {{extent.left, extent.top}, {extent.right, extent.top}, {extent.left, extent.bottom}, {extent.right, extent.bottom}};
        float minX = INFINITY, minY = INFINITY, maxX = -INFINITY, maxY = -INFINITY;
        for (const D2D1_POINT_2F& corner : corners)
        {
            const float x = ((corner.x * world._11) + (corner.y * world._21) + world._31) * scale.width;
            const float y = ((corner.x * world._12) + (corner.y * world._22) + world._32) * scale.height;
            minX          = (std::min)(minX, x);
            minY          = (std::min)(minY, y);
            maxX          = (std::max)(maxX, x);
            maxY          = (std::max)(maxY, y);
        }
        rect = D2D1::RectF(
            (std::max)(0.0f, std::floor(minX)), (std::max)(0.0f, std::floor(minY)), (std::min)(viewW, std::ceil(maxX)), (std::min)(viewH, std::ceil(maxY)));
    }
    return rect.right > rect.left && rect.bottom > rect.top && std::isfinite(rect.left) && std::isfinite(rect.top);
}

// Where a layer may be: its owner is a PopupLayer's child (slice 1).
[[nodiscard]] bool InLayerPlace(const Control& owner) noexcept
{
    return dynamic_cast<const PopupLayer*>(ControlModelQueryAccess::LogicalParent(owner)) != nullptr;
}

// Round 2b (review finding 1): an ancestor PageHost has a transition in flight. Its outgoing page is drawn from a snapshot (which
// holds the subtree) or live under the PageHost's fade layer or clip and a moving offset, its incoming page live the same way:
// none of which a layer above the main surface shows. The subtree is then not held by a layer.
[[nodiscard]] bool InPageTransition(const Control& owner) noexcept
{
    for (const Control* control = ControlModelQueryAccess::LogicalParent(owner); control != nullptr; control = ControlModelQueryAccess::LogicalParent(*control))
        if (const auto* const pages = dynamic_cast<const PageHost*>(control); pages != nullptr && pages->HasActiveTransition())
            return true;
    return false;
}

// Round 3 (review M4): the owner's own render effects as drawn now (a scale, rotation, render offset, opacity below 1 or clip).
// They are pushed inside the layer's paint (PaintingScope), after the world the other refusals read; carrying them on the
// visual is slice 2.
[[nodiscard]] bool HasOwnRenderEffects(const Control& owner) noexcept
{
    if (! RenderEffectsAccess::Has(owner))
        return false;
    const RenderEffectsAccess::Sample sample = RenderEffectsAccess::Current(owner);
    return sample.transformed || sample.opacity < 1.0f || sample.clip;
}

// Review L2, read on 21 December 2026: a layer's owner never glides. Its parent is a PopupLayer (InLayerPlace), which is final
// and has no layout transition; only StackPanel, FlexPanel and FormPanel begin a W5.5 glide, of their own children. A gliding
// ancestor of the PopupLayer pushes its glide on the context before the owner is reached, so Divert reads it in the world as any
// ancestor's translation (refused as AncestorTransform, or under W5.13's device-scale state, when it is more than that).

// What the tree does with the layer's owner (review H1, M5), read from the tree at the end of every frame, never from whether
// Divert was reached (a region frame that misses the layer, or a hidden ancestor, never reaches it). Gone: not visible through
// every ancestor up to this host's current root, or its extent misses the view (nothing shows it, the layer goes at once).
// Elsewhere: shown, but no longer where a layer may be (the main surface paints it; the layer leaves through the protocol).
enum class TreeShows : uint8_t
{
    Layer,
    Elsewhere,
    Gone,
};
[[nodiscard]] TreeShows ShownByTree(ControlHost& host, const Control* root, D2D1_SIZE_F viewPx, const CompositionLayer& layer) noexcept
{
    const Control& owner = *layer.owner;
    for (const Control* control = &owner;;)
    {
        if (! control->IsVisible())
            return TreeShows::Gone;
        const Control* const parent = ControlModelQueryAccess::LogicalParent(*control);
        if (parent == nullptr)
        {
            if (control != root)
                return TreeShows::Gone;
            break;
        }
        control = parent;
    }
    D2D1_RECT_F rect{};
    if (! ViewRectPx(host, owner, layer.world, layer.scale, viewPx, rect))
        return TreeShows::Gone;
    // Round 2b (review finding 1): a page in a PageHost transition is shown by the PageHost (from its snapshot, which holds the
    // subtree, or live under its fade, clip and offset), never by a layer at rest: the main surface paints it.
    return InLayerPlace(owner) && ! InPageTransition(owner) ? TreeShows::Layer : TreeShows::Elsewhere;
}
} // namespace

bool CompositionLayersAccess::DivertPromoted(ControlHost& host, const Control& child)
{
    CompositionLayers& layers = *host._compositionLayers;
    if (! LayersEnabled())
        return false;
    DropExpired(layers, host._dcompVisual.get());
    CompositionLayer* const found = FindLayer(layers, child);
    if (! found)
        return false;
    CompositionLayer& layer = *found;
    // Round 2a (review finding 4): an owner that is no longer where a layer may be paints in the main surface from this pass on; the
    // frame's end takes its layer out through the protocol.
    const bool inPlace = InLayerPlace(child);
    // A verifier's reference paint reads: it draws no layer, and paints the subtree where the main surface does.
    if (Detail::VerifierPaintDropsRequests())
        return inPlace && layer.state == LayerState::Promoted;
    // Review M6: only the host's own frame, on the context it began with, paints a layer; a paint on another context (a PageHost
    // snapshot, any swapped context) or outside a frame paints the subtree where it is asked and touches no layer.
    if (! layers.frameBegun || host._d2dContext.get() != layers.frameContext)
        return false;
    // Review L3: a capture-only frame paints the main surface as the screen has it and leaves the layers as they are.
    if (layers.captureOnly)
        return inPlace && layer.state == LayerState::Promoted;
    // Round 2b (review finding 1): reached on the frame's context inside a PageHost transition (a page painted live under the
    // PageHost's fade or clip and offset): the main surface paints the subtree from this pass on, and the frame's end sends the
    // layer back through the protocol (or drops it at once when no commit has shown it).
    // Round 2b (review finding 3): reached under W5.13's device-scale state (the frame's context at 96 DPI with the pixel scale in
    // the world): the state does not follow the paint onto the layers' context, so the subtree stays in the main surface.
    // Round 2c (point 2): a library layer open on the main target (today only a PageHost's fade reaches an owner so, refused above
    // as a transition); an ancestor's rotation or skew, whose antialiased edges the layer does not reproduce within K1.
    // Round 2d: an ancestor's scale too (any world that is not a translation at unit scale): a static scale of 1.25 was shown once,
    // but a scale animated from 1.0 to 1.25 and back showed single pixels up to 21 levels off in the layer's opaque pixels, in
    // frames that changed from run to run, at 96 and 144 DPI.
    const auto transformed = [&host]() noexcept
    {
        D2D1_MATRIX_3X2_F world{};
        host._d2dContext->GetTransform(&world);
        return world._12 != 0.0f || world._21 != 0.0f || world._11 != 1.0f || world._22 != 1.0f;
    };
    const Detail::LayerRefusalForTest refusal = InPageTransition(child)      ? Detail::LayerRefusalForTest::PageTransition
                                                : HasOwnRenderEffects(child) ? Detail::LayerRefusalForTest::OwnerEffects
                                                : host._deviceScaleContext != nullptr && host._deviceScaleContext == host._d2dContext.get()
                                                    ? Detail::LayerRefusalForTest::DeviceScale
                                                : host._paintLayersOpen != 0u       ? Detail::LayerRefusalForTest::OpenPaintLayer
                                                : host._d2dContext && transformed() ? Detail::LayerRefusalForTest::AncestorTransform
                                                                                    : Detail::LayerRefusalForTest::None;
    const bool refused                        = refusal != Detail::LayerRefusalForTest::None;
    if (refused)
    {
        layer.refusedFrame = layers.frame;
        layers.lastRefusal = refusal;
        // Round 3 (review M3): never mirrored where the picture is known to be wrong. Under a page transition the layer keeps the
        // page at rest, which the transition shows until the layer is gone (PageTransitionAccess::HoldForLayers); an open Direct2D
        // layer's opacity is not on the layers' context. A plain world change (an ancestor's transform, the device-scale state of
        // a translation, the owner's own effects, which the layer paint pushes) is mirrored.
        if (refusal == Detail::LayerRefusalForTest::PageTransition || refusal == Detail::LayerRefusalForTest::OpenPaintLayer)
            layer.keepsPicture = true;
    }
    const bool holdable = inPlace && ! refused;
    // Whether the main pass paints the subtree's whole extent: its paint area is unbounded or holds the extent (round 2a).
    const auto mainPaintsWhole = [&host, &child]() noexcept
    {
        if (! host._paintClipBounded)
            return true;
        ID2D1DeviceContext* const main = host._d2dContext.get();
        if (! main)
            return false;
        D2D1_MATRIX_3X2_F transform{};
        main->GetTransform(&transform);
        float x = 96.0f;
        float y = 96.0f;
        main->GetDpi(&x, &y);
        const D2D1_SIZE_F pixel = D2D1::SizeF(x / 96.0f, y / 96.0f);
        D2D1_RECT_F extent{};
        if (! ViewRectPx(
                host, child, transform, pixel, D2D1::SizeF(static_cast<float>(host._swapChainWidthPx), static_cast<float>(host._swapChainHeightPx)), extent))
            return true; // nothing of it in the view
        // Round 2b (review finding 3): the clip is in DIPs of the view, whatever DPI the context has (96 under W5.13's device-scale
        // state, the pixel scale then in the world): it is put in pixels with the host's own pixel scale.
        const D2D1_RECT_F clip = host._paintClipDip;
        const float real       = PaintExtentAccess::PixelScale(host);
        constexpr float kSlack = 0.01f; // the clip is whole pixels divided by the scale
        return clip.left * real <= extent.left + kSlack && clip.top * real <= extent.top + kSlack && clip.right * real >= extent.right - kSlack &&
               clip.bottom * real >= extent.bottom - kSlack;
    };
    // Whether the main surface leaves the subtree to the layer (Promoted) or paints it too (design 3.4: Promoting, Demoting); a
    // main pass that paints it whole is noted (round 2a: what a removal waits for).
    const auto leaveToLayer = [&layers, holdable, &mainPaintsWhole](CompositionLayer& entry) noexcept
    {
        if (entry.state == LayerState::Promoted && holdable)
        {
            entry.divertFrame = layers.frame;
            entry.mainWhole   = false;
            ++entry.diverts;
            return true;
        }
        entry.mainFrame = layers.frame;
        if (mainPaintsWhole())
            entry.mainWhole = true;
        return false;
    };
    // Round 2e: a layer whose committed visual still shows while the main surface paints the subtree (Demoting, or sent back by a
    // refusal in this pass) is painted too, once per frame and best effort (under the refused world, with a popup material or a
    // backdrop pane's Solid fill): until the visual goes the two hold the same picture, never the stale one above the new one.
    // Round 3: not a layer that keeps its picture (keepsPicture).
    const bool mirror = (layer.state == LayerState::Demoting || ! holdable) && layer.committed && layer.visualAdded && layer.paintedFrame != layers.frame &&
                        ! layer.keepsPicture;
    if (! mirror && (layer.state == LayerState::Demoting || ! holdable || layer.paintedFrame == layers.frame))
        return leaveToLayer(layer);
    // Round 2a: in a frame that repaints only what the layers asked for, a committed promotion awaiting its confirmation, or the
    // frame that takes the subtree out of the main surface (review finding 8), finds the layer current: it is not painted (or
    // committed) again, which would restart the confirmation or double the promotion's paint.
    if (layers.quietFrame && layer.paints != 0u && ! layer.undrawn &&
        ((layer.state == LayerState::Promoting && layer.confirmPending) || (layer.state == LayerState::Promoted && layer.removalPending)))
        return leaveToLayer(layer);
    ID2D1DeviceContext* const dc = host._d2dContext.get();
    if (! dc || ! host._dcompDevice || ! host._dcompVisual)
        return leaveToLayer(layer);

    // The layer's rectangle in device pixels of the view: the subtree's extent under the frame's world, or the whole view.
    D2D1_MATRIX_3X2_F world{};
    dc->GetTransform(&world);
    float dpiX = 96.0f;
    float dpiY = 96.0f;
    dc->GetDpi(&dpiX, &dpiY);
    const float sx = dpiX / 96.0f;
    const float sy = dpiY / 96.0f;
    layer.world    = world;
    layer.scale    = D2D1::SizeF(sx, sy);
    D2D1_RECT_F view{};
    // Nothing of it is in the view: nothing to paint here or in the main surface; the end of the frame demotes it (review M5).
    if (! ViewRectPx(
            host, child, world, layer.scale, D2D1::SizeF(static_cast<float>(host._swapChainWidthPx), static_cast<float>(host._swapChainHeightPx)), view))
        return leaveToLayer(layer);
    float left         = view.left;
    float top          = view.top;
    const float right  = view.right;
    const float bottom = view.bottom;
    // Room for the origin to move back up to a whole-DIP period from the extent (ExactOrigin, chosen once DirectComposition has
    // said where the update is): 0 at a whole scale, 2 pixels at 150 %.
    const float padX = WholeDipPeriod(sx) - 1.0f;
    const float padY = WholeDipPeriod(sy) - 1.0f;
    // The paint area of the frame (DIPs of the target) misses the layer: nothing in it changed (slice 1: an invalidation inside
    // the subtree adds its rectangle to the frame's region, which then meets the layer).
    // Round 2b (review finding 3): the layer's pixel edges are put in DIPs with the host's own pixel scale, not the context's DPI.
    if (host._paintClipBounded)
    {
        const D2D1_RECT_F clip = host._paintClipDip;
        const float real       = PaintExtentAccess::PixelScale(host);
        if (clip.right <= left / real || clip.left >= right / real || clip.bottom <= top / real || clip.top >= bottom / real)
            return leaveToLayer(layer);
    }
    const auto widthPx  = static_cast<UINT>(right - left + padX);
    const auto heightPx = static_cast<UINT>(bottom - top + padY);
    // Round 2a (review finding 4): a paint that cannot be made keeps the frame's decision (a Promoted layer stays out of the main
    // surface in this frame, whose region may hold only part of it; its visual shows what it last committed) and the frame's end
    // demotes the layer: its visual goes only once a presented frame has painted the subtree whole in the main surface.
    const auto demote = [&]() noexcept
    {
        DropUnshown(layer); // round 2d: the visual keeps what it showed
        layer.retiring     = true;
        layer.paintedFrame = layers.frame; // no second paint of it in this frame
        return leaveToLayer(layer);
    };

    // The surface and the visual, made or remade at a new size. Round 2d: the surface becomes the visual's content, and the visual
    // enters the root visual, only right before this host's own commit (ApplyTree), once the surface is wholly drawn.
    if (! layer.content || layer.sizePx.cx != static_cast<LONG>(widthPx) || layer.sizePx.cy != static_cast<LONG>(heightPx))
    {
        wil::com_ptr_nothrow<IDCompositionSurface> surface;
        if (FAILED(host._dcompDevice->CreateSurface(widthPx, heightPx, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_PREMULTIPLIED, surface.put())) || ! surface)
            return demote();
        if (! layer.visual)
        {
            if (FAILED(host._dcompDevice->CreateVisual(layer.visual.put())) || ! layer.visual)
                return demote();
        }
        layer.content = std::move(surface);
        layer.sizePx  = SIZE{static_cast<LONG>(widthPx), static_cast<LONG>(heightPx)};
        // Round 2a (review L6, finding 9): the bytes held now and their peak. Review L3: a replaced surface that the visual shows
        // stays alive (and counted, HeldBytes) until the commit that shows the new one; one never shown goes now.
        layer.bytes      = static_cast<uint64_t>(widthPx) * heightPx * 4u;
        layers.peakBytes = (std::max)(layers.peakBytes, HeldBytes(layers));
        if (layer.paints == 0u)
            layer.live = Detail::LiveResourceCount(Detail::LiveResource::CompositionLayer, 1u);
        // Review L3: a count of work, the bytes of the surfaces made (it only grows), not the bytes held (HeldBytes, Describe).
        Detail::Work().memory.compositionLayerBytes += layer.bytes;
        layers.commitPending = true;
    }

    // The device context of the layers, on the host's device.
    wil::com_ptr_nothrow<ID2D1Device> device;
    dc->GetDevice(device.put());
    if (layers.context)
    {
        wil::com_ptr_nothrow<ID2D1Device> own;
        layers.context->GetDevice(own.put());
        if (own.get() != device.get())
            layers.context.reset();
    }
    if (! device || (! layers.context && FAILED(CountedCreateDeviceContext(device, D2D1_DEVICE_CONTEXT_OPTIONS_NONE, layers.context.put()))))
    {
        layers.context.reset();
        return demote();
    }
    // Held here: a paint below may release the layers.
    wil::com_ptr_nothrow<ID2D1DeviceContext> context   = layers.context;
    wil::com_ptr_nothrow<IDCompositionSurface> content = layer.content;
    const std::weak_ptr<int> ownerLifetime             = layer.ownerLifetime;

    LARGE_INTEGER drawStarted{};
    QueryPerformanceCounter(&drawStarted);
    POINT offset{};
    wil::com_ptr_nothrow<IDXGISurface> drawSurface;
    if (FAILED(content->BeginDraw(nullptr, IID_PPV_ARGS(drawSurface.put()), &offset)) || ! drawSurface)
        return demote();
    // Review M4: a paint that fails from here (the bitmap over the surface, Direct2D's EndDraw) ends both draws first; the surface
    // then holds an update not wholly drawn, which no commit publishes while the visual is in the tree (EndFrame), and the layer
    // leaves through the protocol (round 2a, `demote`); a device-loss result goes to Render's loss handling (DeviceLoss).
    HRESULT failure   = S_OK;
    const auto failed = wil::scope_exit([&]() noexcept
    {
        if (SUCCEEDED(failure))
            return;
        if (host._compositionLayers.get() == &layers && IsDeviceLossHResult(failure))
            layers.lost = failure;
        host.Invalidate();
    });
    auto endSurface   = wil::scope_exit([&]() noexcept { static_cast<void>(content->EndDraw()); });
    layer.undrawn     = true; // until a whole paint ends without failure
#if DXUI_ENABLE_DIAGNOSTICS
    const Detail::LayerPaintFailureForTest forced = std::exchange(t_failNextPaint, Detail::LayerPaintFailureForTest::None);
#endif
    // The origin now that the update's place is known; the visual moves with it (committed with the surface's update).
    left = ExactOrigin(world._31, sx, static_cast<float>(offset.x), left, padX + 1.0f);
    top  = ExactOrigin(world._32, sy, static_cast<float>(offset.y), top, padY + 1.0f);
    const POINT origin{static_cast<LONG>(left), static_cast<LONG>(top)};
    if (origin.x != layer.originPx.x || origin.y != layer.originPx.y || layer.paints == 0u)
    {
        // Round 2d: made on the visual right before this host's own commit (ApplyTree).
        layer.offsetPx       = D2D1::Point2F(left, top);
        layer.offsetPending  = true;
        layer.originPx       = origin;
        layers.commitPending = true;
    }
    const D2D1_BITMAP_PROPERTIES1 properties = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), dpiX, dpiY);
    wil::com_ptr_nothrow<ID2D1Bitmap1> bitmap;
    // Never held by a test's lifetime tracker, as a swap chain's buffer: the surface is DirectComposition's, lent until EndDraw.
    const auto makeBitmap = [&]() noexcept
    {
#if DXUI_ENABLE_DIAGNOSTICS
        if (forced == Detail::LayerPaintFailureForTest::TargetBitmap)
            return t_failNextPaintHr;
#endif
        return CountedCreateSwapChainTargetBitmap(context, drawSurface.get(), &properties, bitmap.put());
    };
    const HRESULT made = makeBitmap();
    if (FAILED(made) || ! bitmap)
    {
        failure = FAILED(made) ? made : E_FAIL;
        return demote();
    }

    ID2D1DeviceContext& target = *context;
    target.SetTarget(bitmap.get());
    target.SetDpi(dpiX, dpiY);
    target.SetUnitMode(dc->GetUnitMode());
    target.SetAntialiasMode(dc->GetAntialiasMode());
    target.SetTextAntialiasMode(dc->GetTextAntialiasMode());
    target.SetPrimitiveBlend(dc->GetPrimitiveBlend());
    wil::com_ptr_nothrow<IDWriteRenderingParams> rendering;
    dc->GetTextRenderingParams(rendering.put());
    target.SetTextRenderingParams(rendering.get());
    HRESULT drawn   = E_FAIL;
    bool clipPushed = false;
    target.BeginDraw();
    auto endDraw = wil::scope_exit([&]() noexcept
    {
        if (clipPushed)
            target.PopAxisAlignedClip();
        drawn = target.EndDraw();
#if DXUI_ENABLE_DIAGNOSTICS
        if (forced == Detail::LayerPaintFailureForTest::EndDraw)
            drawn = t_failNextPaintHr;
#endif
        target.SetTarget(nullptr);
        target.SetTextRenderingParams(nullptr);
    });
    // Every pixel of the update rectangle is drawn (DirectComposition keeps nothing of it), and nothing outside it: the surface
    // may share its texture with others.
    target.SetTransform(D2D1::Matrix3x2F::Identity());
    target.PushAxisAlignedClip(D2D1::RectF(static_cast<float>(offset.x) / sx,
                                           static_cast<float>(offset.y) / sy,
                                           static_cast<float>(offset.x + static_cast<LONG>(widthPx)) / sx,
                                           static_cast<float>(offset.y + static_cast<LONG>(heightPx)) / sy),
                               D2D1_ANTIALIAS_MODE_ALIASED);
    clipPushed = true;
    target.Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
    target.SetTransform(*D2D1::Matrix3x2F::ReinterpretBaseType(&world) *
                        D2D1::Matrix3x2F::Translation((static_cast<float>(offset.x) - left) / sx, (static_cast<float>(offset.y) - top) / sy));
    // Round 2c: a pane met by this paint (it would read the main surface beneath the layer, which a layer cannot).
    const uint64_t panesBefore = layers.backdropPanes;
    // Round 2d: a popup material surface met by this paint (its translucent stack is not held within K1 on the layer).
    const uint64_t popupsBefore = layers.popupSurfaces;
    {
        // The subtree paints on the layers' context with an unbounded paint clip (the whole layer), as PageHost's snapshots do.
        std::swap(host._d2dContext, context);
        bool clipBounded = false;
        std::swap(host._paintClipBounded, clipBounded);
        const auto swapBack = wil::scope_exit([&]() noexcept
        {
            std::swap(host._d2dContext, context);
            std::swap(host._paintClipBounded, clipBounded);
        });
        {
            const PaintExtentAccess::PaintingScope painting(host, child);
            if (! painting.SkipsPaint())
            {
                ++Detail::Work().frame.paintExecutions;
                void* observerContext = nullptr;
                if (const Detail::PaintObserverForTest observer = Detail::GetPaintObserverForTest(observerContext)) [[unlikely]]
                    observer(child, observerContext);
                child.Paint(host);
            }
        }
        // Review M2: the subtree's overlay pass is the layer's, right after its paint, as Panel::PaintOverlay runs it (which skips
        // it in the main surface, DivertOverlay).
        if (! ownerLifetime.expired())
        {
            const PaintExtentAccess::OverlayScope overlay(host, child);
            child.PaintOverlay(host);
        }
    }
    endDraw.reset();
    // The paint may have released the layers (a device loss inside it), the owner, or demoted this layer (review L1): the layer is
    // found again by its owner's identity, never written through the reference held across the paint.
    if (ownerLifetime.expired())
        return true; // nothing left to paint
    if (host._compositionLayers.get() != &layers)
        return false; // the layers are gone: the main surface paints the subtree
    CompositionLayer* const painted = FindLayer(layers, child);
    if (painted != &layer)
        return false; // removed while it painted: the main surface paints the subtree
    if (FAILED(drawn))
    {
        failure = drawn;
        return demote();
    }
    // Round 2c: the subtree holds a blurred or acrylic pane, which the layer showed as its Solid fill: its surface is never
    // published (it stays undrawn, as after a failed paint), and the layer leaves through the protocol (a Promoting one at once).
    // Round 2d: a popup material surface is refused the same way (the backdrop pane, when both are met, is the one named).
    // Round 3 (review L1): a layer whose committed visual shows does not publish it either (round 2e did, best effort, and showed the
    // Solid fill above the material for 2 or more presented frames): its visual keeps the picture it showed until it goes. A shown
    // surface this paint drew stays undrawn, so no commit of this host publishes it before the visual's removal (EndFrame).
    if (layers.backdropPanes != panesBefore || layers.popupSurfaces != popupsBefore)
    {
        painted->refusedFrame = layers.frame;
        painted->keepsPicture = true;
        layers.lastRefusal    = layers.backdropPanes != panesBefore ? Detail::LayerRefusalForTest::BackdropPane : Detail::LayerRefusalForTest::PopupMaterial;
        return demote();
    }
#if DXUI_ENABLE_DIAGNOSTICS
    if (t_layerRecords)
        RecordLayer(*drawSurface, offset, *painted);
#endif
    if (FAILED(drawSurface->GetDesc(&painted->described)))
        painted->described = {};
    endSurface.reset();
    painted->undrawn = false;
    LARGE_INTEGER drawEnded{};
    QueryPerformanceCounter(&drawEnded);
    painted->drawTicks       = static_cast<uint64_t>(drawEnded.QuadPart - drawStarted.QuadPart);
    painted->surfaceOffsetPx = offset;
    painted->paintedFrame    = layers.frame;
    ++painted->paints;
    layers.commitPending = true;
    return leaveToLayer(*painted);
}

bool CompositionLayersAccess::DivertOverlayPromoted(const ControlHost& host, const Control& child) noexcept
{
    const CompositionLayers& layers = *host._compositionLayers;
    if (! LayersEnabled())
        return false;
    const CompositionLayer* const layer = FindLayer(layers, child);
    if (! layer)
        return false;
    // As Divert decided for the child's paint in this frame: the main surface skips what it left to the layer.
    if (Detail::VerifierPaintDropsRequests())
        return layer->state == LayerState::Promoted;
    if (! layers.frameBegun || host._d2dContext.get() != layers.frameContext)
        return false;
    return layer->state == LayerState::Promoted && (layers.captureOnly || layer->divertFrame == layers.frame);
}

HRESULT CompositionLayersAccess::LostPromoted(const ControlHost& host) noexcept
{
    return host._compositionLayers->lost;
}

void CompositionLayersAccess::NoteBackdropPanePromoted(const ControlHost& host) noexcept
{
    ++host._compositionLayers->backdropPanes;
}

void CompositionLayersAccess::NotePopupMaterialPromoted(const ControlHost& host) noexcept
{
#if DXUI_ENABLE_DIAGNOSTICS
    // Round 2f, measurement only (DebugSetPopupMaterialOnLayerForTest): the surface is not counted, so it stays on its layer.
    if (t_popupMaterialOnLayer)
        return;
#endif
    ++host._compositionLayers->popupSurfaces;
}

void CompositionLayersAccess::BeginFramePromoted(ControlHost& host, bool captureOnly, bool whole, const ControlHost::PaintRegion& region) noexcept
{
    CompositionLayers& layers = *host._compositionLayers;
    // Round 2a: the frame repaints exactly what the last end of frame asked for, nothing else having changed since: a layer's
    // content painted before is still current (Divert does not paint it again). A capture leaves the comparison to the next frame.
    if (! captureOnly)
    {
        const auto holds = [&region](const RECT& rect) noexcept
        {
            return std::any_of(region.rects.begin(), region.rects.begin() + region.count, [&rect](const RECT& other) noexcept {
                return other.left == rect.left && other.top == rect.top && other.right == rect.right && other.bottom == rect.bottom;
            });
        };
        // A frame asked with nothing in the region repaints one pixel (ControlHost::InvalidatePaintRegion).
        const bool onePixel = layers.askedCount == 0u && region.count == 1u && region.rects[0].left == 0 && region.rects[0].top == 0 &&
                              region.rects[0].right == 1 && region.rects[0].bottom == 1;
        // No host invalidation since the end of the last frame either: a region the layers' asks made whole (above half the view,
        // PaintExtentAccess::AddPx) is quiet only so.
        const bool sameRegion =
            (region.full && layers.askedFull) ||
            (! region.full && ! layers.askedFull &&
             (onePixel || (region.count == layers.askedCount && std::all_of(layers.askedRects.begin(), layers.askedRects.begin() + layers.askedCount, holds))));
        layers.quietFrame = std::exchange(layers.asked, false) && host._frameInvalidationEpoch == layers.askedEpoch && sameRegion;
    }
    layers.frameContext    = host._d2dContext.get();
    layers.captureOnly     = captureOnly;
    layers.wholeFrame      = whole;
    layers.frameBegun      = true;
    layers.presentsAtBegin = host._presentsSucceeded;
    layers.frameStartTicks = Ticks();
}

void CompositionLayersAccess::EndFramePromoted(ControlHost& host) noexcept
{
    CompositionLayers& layers = *host._compositionLayers;
    // Only a frame that presented changes what the screen shows (design 3.4: the layers commit after the main surface's present).
    const bool presented = std::exchange(layers.frameBegun, false) && host._presentsSucceeded != layers.presentsAtBegin;
    // Nothing is pending for the next frame yet but what this end of frame asks for (round 2a: the layers' content stays current).
    const bool quietBefore = ! host._paintRegion.full && host._paintRegion.count == 0u;
    const D2D1_SIZE_F viewPx{static_cast<float>(host._swapChainWidthPx), static_cast<float>(host._swapChainHeightPx)};
    bool invalidate = false;
    for (size_t index = layers.layers.size(); index-- > 0u;)
    {
        CompositionLayer& layer = *layers.layers[index];
        const TreeShows shows   = layer.ownerLifetime.expired() ? TreeShows::Gone : ShownByTree(host, host._root.get(), viewPx, layer);
        if (shows == TreeShows::Gone)
        {
            RemoveLayer(layers, index, host._dcompVisual.get());
            invalidate = true;
            continue;
        }
        // Round 2a (review finding 4): a layer whose paint failed, or whose owner left the PopupLayer, is demoted through the
        // protocol; the whole view is painted again, so the main surface holds the whole subtree before its visual goes.
        // Round 2b: a main pass of this frame refused it (Divert), or the tree shows it in a page transition.
        const bool inTransition = shows == TreeShows::Elsewhere && InPageTransition(*layer.owner);
        const bool refused      = layer.refusedFrame == layers.frame || inTransition;
        if (inTransition)
        {
            layers.lastRefusal = Detail::LayerRefusalForTest::PageTransition;
            layer.keepsPicture = true; // round 3: the transition shows its start until the layer is gone (HoldsPagePromoted)
        }
        if ((std::exchange(layer.retiring, false) || shows == TreeShows::Elsewhere || refused) && layer.state != LayerState::Demoting)
        {
            if (! layer.committed)
            {
                // Review finding 8: no commit has shown it (a Promoting layer: the main surface holds the subtree): it goes at once.
                RemoveLayer(layers, index, host._dcompVisual.get());
                invalidate = true;
                continue;
            }
            layer.state          = LayerState::Demoting;
            layer.mainShown      = 0u;
            layer.removalPending = false;
            invalidate           = true;
        }
        // A presented whole frame holds every subtree it did not leave to a layer (an owner a PageHost paints never asks Divert).
        if (presented && layers.wholeFrame && layer.divertFrame != layers.frame)
            layer.mainWhole = true;
        if (presented && layer.state == LayerState::Demoting && layer.mainShown != 0u && layer.mainShown < layers.frame)
            RemoveLayer(layers, index, host._dcompVisual.get()); // a later frame than the one that put the subtree back has presented
#if DXUI_ENABLE_DIAGNOSTICS
        else if (presented && layer.state == LayerState::Demoting && layer.mainShown == 0u && layer.mainWhole && t_demotionInPresentFrame)
            RemoveLayer(layers, index, host._dcompVisual.get()); // measurement (round 2e): in the commit right after this present
#endif
        else if (presented && layer.state == LayerState::Demoting && layer.mainShown == 0u && layer.mainWhole)
        {
            // The main surface holds the whole subtree from this present: the visual goes after the next presented frame, never in the
            // same commit as this present (their order is not documented).
            layer.mainShown = layers.frame;
            PaintExtentAccess::Invalidate(host, *layer.owner);
        }
    }
    // Round 2a: a surface update not wholly drawn (a failed paint) is never published: no commit while its visual is in the tree.
    // Round 2d: only a shown surface's (a new surface whose paint failed is dropped, DropUnshown).
    const bool undrawnShown = std::any_of(layers.layers.begin(), layers.layers.end(), [](const auto& layer) noexcept {
        return layer->visualAdded && layer->undrawn && layer->content == layer->shown;
    });
    if (presented)
        ++layers.presentedFrames;
    // Round 2g: nothing is committed on a device reported lost (the frame that reads it releases the layers).
    if (presented && layers.commitPending && host._dcompDevice && ! undrawnShown && SUCCEEDED(layers.lost))
    {
        if (const HRESULT failed = CommitLayers(layers, *host._dcompDevice, host._dcompVisual.get()); FAILED(failed))
        {
            // Round 2g: a failed commit confirms nothing (below: no layer is Promoting any more).
            switch (RetireAfterFailedCommit(layers, failed, host._dcompVisual.get()))
            {
                case AfterFailedCommit::WholeFrame: invalidate = true; break;
                case AfterFailedCommit::RetryFrame: host.RequestRegionFrame(); break;
                case AfterFailedCommit::Nothing: break;
            }
        }
        else
        {
            // Design 3.4, promotion: this frame painted the layer while the main surface still held the subtree; the subtree leaves the
            // main surface once this commit is confirmed (below). The time the commit returned is what the compositor's frames are
            // counted from (variant c); a later commit of a layer still promoting (its content changed) restarts the count.
            const int64_t committed = Ticks();
            for (const auto& entry : layers.layers)
            {
                CompositionLayer& layer = *entry;
                // Round 2d: a layer whose tree change failed right before the commit (ApplyTree) is not confirmed; it leaves next frame.
                if (layer.state != LayerState::Promoting || layer.paintedFrame != layers.frame || layer.retiring)
                    continue;
                if (! layer.confirmPending)
                {
                    layer.confirmPending     = true;
                    layer.confirmAsks        = 0u;
                    layer.promotionTicks     = 0u;
                    layer.promotionWaitTicks = 0u;
                    layer.commitPresented    = layers.presentedFrames;
                    layer.promotionMeasured  = false;
                }
                layer.commitTicks = committed;
            }
        }
    }
    // Round 2a (review finding 5): a committed promotion is confirmed before the next frame takes the subtree out of the main
    // surface. (b, the product rule since round 2f) none: the next presented frame takes it out, the UI thread never waiting.
    // Tests and measurements only: (a) WaitForCommitCompletion, entered only while the compositor composes (its last frame within
    // a few frame periods) and once per frame for all layers, its result checked; (c) no wait: the compositor's statistics show N
    // frames that began after the commit returned. Unconfirmed, the layer stays Promoting (the main surface keeps painting the
    // subtree) and tries again at the next presented frame, which it asks for a bounded number of times.
    if (presented && host._dcompDevice)
    {
#if DXUI_ENABLE_DIAGNOSTICS
        bool waited       = false;
        bool waitConfirms = false;
#endif
        int64_t waitTicks               = 0;
        bool askFrame                   = false;
        constexpr uint32_t kConfirmAsks = 8u;
        for (const auto& entry : layers.layers)
        {
            CompositionLayer& layer = *entry;
            if (layer.state != LayerState::Promoting || ! layer.confirmPending)
                continue;
            bool confirmed = true; // the product rule, NextFrame
#if DXUI_ENABLE_DIAGNOSTICS
            switch (t_promotionConfirm)
            {
                // Kept with its test although the product never selects it (review L6): the next-frame rule's order of commit and
                // present is not yet verified on screen, and this wait is the way back if it fails there (then out of this #if).
                case Detail::PromotionConfirmForTest::Wait:
                    if (! std::exchange(waited, true) && Composing(*host._dcompDevice))
                    {
                        const int64_t waitStarted = Ticks();
                        const HRESULT forced      = std::exchange(t_failNextWaitHr, S_OK);
                        waitConfirms              = (FAILED(forced) ? forced : host._dcompDevice->WaitForCommitCompletion()) == S_OK;
                        waitTicks                 = Ticks() - waitStarted;
                    }
                    confirmed = waitConfirms;
                    break;
                case Detail::PromotionConfirmForTest::NextFrame: confirmed = true; break;
                case Detail::PromotionConfirmForTest::ComposedFrames1: confirmed = ComposedFramesSince(layer.commitTicks, 1u) >= 1u; break;
                case Detail::PromotionConfirmForTest::ComposedFrames2: confirmed = ComposedFramesSince(layer.commitTicks, 2u) >= 2u; break;
            }
#endif
            layer.promotionWaitTicks += static_cast<uint64_t>(waitTicks);
            layer.promotionTicks += static_cast<uint64_t>(Ticks() - layers.frameStartTicks);
            if (confirmed)
            {
                layer.state          = LayerState::Promoted;
                layer.confirmPending = false;
                layer.removalPending = true;
                PaintExtentAccess::Invalidate(host, *layer.owner);
            }
            else if (++layer.confirmAsks <= kConfirmAsks)
                askFrame = true;
        }
        if (askFrame)
            host.RequestRegionFrame(); // a frame that repaints nothing of the layers (the content stays current, Divert)
    }
    // The frame that took the subtree out of the main surface completes the promotion's measurement.
    for (const auto& entry : layers.layers)
        if (presented && entry->removalPending && entry->divertFrame == layers.frame)
        {
            entry->promotionTicks += static_cast<uint64_t>(Ticks() - layers.frameStartTicks);
            entry->promotionFrames   = static_cast<uint32_t>(layers.presentedFrames - entry->commitPresented);
            entry->removalPending    = false;
            entry->promotionMeasured = true;
        }
    if (invalidate)
        host.Invalidate();
    // What the next frame will repaint if nothing else changes before it: only what the layers asked for (round 2a, Divert).
    static_assert(sizeof(host._paintRegion.rects) == sizeof(layers.askedRects));
    std::copy(host._paintRegion.rects.begin(), host._paintRegion.rects.end(), layers.askedRects.begin());
    layers.askedCount = host._paintRegion.count;
    layers.askedFull  = host._paintRegion.full;
    layers.askedEpoch = host._frameInvalidationEpoch;
    layers.asked      = quietBefore;
    ++layers.frame;
    // Review L4: no layer, no removal and no commit left waiting, and no device loss for the next frame's Render to read: the layers
    // object goes with its device context, and every Divert and DivertOverlay is back to the host's one null test (a promotion makes
    // it again). The last use of `layers`. EndFrame never runs inside a layer paint: Render returns before its frame begins while
    // a frame is in flight, so no layer paint is on the stack here. Its diagnostics stay readable (t_idleFigures, Describe).
    if (layers.layers.empty() && layers.removals.empty() && layers.removalsOnDevice == 0u && ! layers.commitPending && SUCCEEDED(layers.lost))
    {
#if DXUI_ENABLE_DIAGNOSTICS
        t_idleFigures = IdleFigures{.host           = &host,
                                    .commits        = layers.commits,
                                    .undrawnCommits = layers.undrawnCommits,
                                    .failedCommits  = layers.failedCommits,
                                    .peakBytes      = layers.peakBytes,
                                    .lastRefusal    = layers.lastRefusal};
#endif
        host._compositionLayers.reset();
    }
}

void CompositionLayersAccess::ForgetIdle([[maybe_unused]] const ControlHost& host) noexcept
{
#if DXUI_ENABLE_DIAGNOSTICS
    if (t_idleFigures.host == &host)
        t_idleFigures = IdleFigures{};
#endif
}

void CompositionLayersAccess::ReleasePromoted(ControlHost& host, bool commit) noexcept
{
    std::unique_ptr<CompositionLayers, Detail::CompositionLayersDeleter> layers = std::move(host._compositionLayers);
    bool removed                                                                = false;
    while (! layers->layers.empty())
    {
        removed = removed || layers->layers.back()->visual != nullptr;
        RemoveLayer(*layers, layers->layers.size() - 1u, host._dcompVisual.get());
    }
    // Round 2d: the visuals in the tree are taken out now (this release's own commit follows; without one, the next commit does).
    ApplyTree(*layers, host._dcompVisual.get());
    // Review L2: no commit on a device reported lost (by a layer paint or by the device itself).
    const bool lost = FAILED(layers->lost) || (host._d3dDevice && FAILED(host._d3dDevice->GetDeviceRemovedReason()));
    layers.reset();
    if (! removed)
        return;
    // Review L2: the subtrees are back in the main surface only after a whole frame, asked for here, not left to the caller.
    host.Invalidate();
    // Round 2g: a release whose commit fails leaves the compositor showing the visuals it last committed, their surfaces held by the
    // device's committed tree, until the next commit on the device. DiscardDeviceResources drops the host's target, root visual and
    // device right after, and the host's recovery (a new target and its first content commit, on the shared device or a new one)
    // publishes the removal made here; a lost device frees everything with itself. An unseen release commits here only without a
    // root visual, which no layer visual can then be in.
    [[maybe_unused]] const bool released = commit && ! lost && host._dcompDevice && SUCCEEDED(CommitDevice(*host._dcompDevice));
#if DXUI_ENABLE_DIAGNOSTICS
    if (released)
        g_releaseCommits.fetch_add(1u, std::memory_order_relaxed);
#endif
}

void CompositionLayersAccess::DemoteAllPromoted(ControlHost& host) noexcept
{
    CompositionLayers& layers = *host._compositionLayers;
    if (layers.layers.empty())
        return;
    for (const auto& entry : layers.layers)
    {
        CompositionLayer& layer = *entry;
        layer.state             = LayerState::Demoting;
        layer.mainShown         = 0u;
        layer.mainWhole         = false; // the buffers that held it are gone
        layer.removalPending    = false;
    }
    host.Invalidate();
}

bool CompositionLayersAccess::Promote(ControlHost& host, const Control& control) noexcept
try
{
    if (host._embedded || host._presentationMode != WindowHost::PresentationMode::CompositionSwapChain || ! host._dcompDevice || ! host._hwnd)
        return false;
    if (dynamic_cast<const PopupLayer*>(ControlModelQueryAccess::LogicalParent(control)) == nullptr)
        return false;
    if (! host._compositionLayers)
    {
        host._compositionLayers.reset(new (std::nothrow) CompositionLayers{});
        if (! host._compositionLayers)
            return false;
#if DXUI_ENABLE_DIAGNOSTICS
        // Review L4: a layers object freed idle before goes on with its diagnostics.
        if (t_idleFigures.host == &host)
        {
            CompositionLayers& made = *host._compositionLayers;
            made.commits            = t_idleFigures.commits;
            made.undrawnCommits     = t_idleFigures.undrawnCommits;
            made.failedCommits      = t_idleFigures.failedCommits;
            made.peakBytes          = t_idleFigures.peakBytes;
            made.lastRefusal        = t_idleFigures.lastRefusal;
            t_idleFigures           = IdleFigures{};
        }
#endif
    }
    CompositionLayers& layers = *host._compositionLayers;
    DropExpired(layers, host._dcompVisual.get());
    // Round 2b (review finding 1): refused while the control's page is in a PageHost transition; it stays in the main surface.
    if (InPageTransition(control))
    {
        layers.lastRefusal = Detail::LayerRefusalForTest::PageTransition;
        return false;
    }
    // Round 3 (review M4): refused while the control has render effects of its own (a promoted one leaves, Divert).
    if (HasOwnRenderEffects(control))
    {
        layers.lastRefusal = Detail::LayerRefusalForTest::OwnerEffects;
        return false;
    }
    if (CompositionLayer* const existing = FindLayer(layers, control))
    {
        // Round 2a (review finding 7): a promotion during a demotion returns the layer to Promoting: its visual stays, it is painted
        // again (its content may be stale) while the main surface still paints the subtree, committed and confirmed.
        if (existing->state == LayerState::Demoting)
        {
            existing->state          = LayerState::Promoting;
            existing->mainShown      = 0u;
            existing->confirmPending = false;
            existing->removalPending = false;
            existing->retiring       = false;
            existing->keepsPicture   = false;
            existing->paintedFrame   = 0u; // frames count from 1: the next frame that meets it paints it
            PaintExtentAccess::Invalidate(host, control);
        }
        return true;
    }
    auto layer           = std::make_unique<CompositionLayer>();
    layer->owner         = &control;
    layer->ownerLifetime = GetControlLifetimeToken(control);
    layers.removals.reserve(layers.removals.size() + layers.layers.size() + 1u); // round 2d: RemoveLayer never allocates
    layers.layers.push_back(std::move(layer));
    host.Invalidate();
    return true;
}
catch (const std::bad_alloc&)
{
    Failure::FailAllocation();
}
catch (const std::exception&)
{
    Failure::FailUnexpected();
}

bool CompositionLayersAccess::Demote(ControlHost& host, const Control& control) noexcept
{
    if (! host._compositionLayers)
        return false;
    CompositionLayers& layers     = *host._compositionLayers;
    CompositionLayer* const layer = FindLayer(layers, control);
    if (! layer)
        return false;
    // Review finding 8: a layer no commit has shown goes at once (a Promoting layer: the main surface has painted the subtree all
    // along); its removal needs no frame and shows nothing. Inside the layer's own paint, Divert finds it gone (review L1).
    if (! layer->committed)
    {
        for (size_t index = 0u; index < layers.layers.size(); ++index)
            if (layers.layers[index].get() == layer)
            {
                RemoveLayer(layers, index, host._dcompVisual.get());
                break;
            }
        return true;
    }
    // Design 3.4, demotion: the main surface paints the subtree from the next frame; the visual goes a presented frame later.
    if (layer->state != LayerState::Demoting)
    {
        layer->state          = LayerState::Demoting;
        layer->mainShown      = 0u;
        layer->removalPending = false;
        host.Invalidate();
    }
    return true;
}

bool CompositionLayersAccess::HoldsPagePromoted(const ControlHost& host, const Control& pages) noexcept
{
    // Round 3 (review M3): any layer whose owner is under `pages`, whatever its state: a committed one shows the page at rest until
    // its visual goes (it never mirrors a transition, keepsPicture), and one no commit has shown goes at the end of this frame.
    for (const auto& layer : host._compositionLayers->layers)
    {
        if (layer->ownerLifetime.expired())
            continue;
        for (const Control* control = ControlModelQueryAccess::LogicalParent(*layer->owner); control != nullptr;
             control                = ControlModelQueryAccess::LogicalParent(*control))
            if (control == &pages)
                return true;
    }
    return false;
}

#if DXUI_ENABLE_DIAGNOSTICS
Detail::CompositionLayersForTest CompositionLayersAccess::Describe(const ControlHost& host)
{
    Detail::CompositionLayersForTest described;
    described.layersObject = host._compositionLayers != nullptr;
    if (! host._compositionLayers)
    {
        // Review L4: the figures of the host's layers object freed idle (none shown, no bytes held).
        if (t_idleFigures.host == &host)
        {
            described.commits        = t_idleFigures.commits;
            described.undrawnCommits = t_idleFigures.undrawnCommits;
            described.failedCommits  = t_idleFigures.failedCommits;
            described.peakBytes      = t_idleFigures.peakBytes;
            described.lastRefusal    = t_idleFigures.lastRefusal;
        }
        return described;
    }
    described.commits        = host._compositionLayers->commits;
    described.shownVisuals   = host._compositionLayers->shownVisuals;
    described.undrawnCommits = host._compositionLayers->undrawnCommits;
    described.failedCommits  = host._compositionLayers->failedCommits;
    described.lastRefusal    = host._compositionLayers->lastRefusal;
    for (const auto& layer : host._compositionLayers->layers)
    {
        described.layers.push_back(
            Detail::CompositionLayerForTest{.owner            = layer->owner,
                                            .sizePx           = layer->sizePx,
                                            .originPx         = layer->originPx,
                                            .surfaceOffsetPx  = layer->surfaceOffsetPx,
                                            .describedPx      = SIZE{static_cast<LONG>(layer->described.Width), static_cast<LONG>(layer->described.Height)},
                                            .describedFormat  = static_cast<uint32_t>(layer->described.Format),
                                            .bytes            = layer->bytes,
                                            .paints           = layer->paints,
                                            .drawMicroseconds = TicksToMicroseconds(layer->drawTicks),
                                            .record           = layer->record,
                                            .promoted         = layer->state == LayerState::Promoted,
                                            .demoting         = layer->state == LayerState::Demoting,
                                            .diverts          = layer->diverts,
                                            .promotionMicroseconds     = layer->promotionMeasured ? TicksToMicroseconds(layer->promotionTicks) : 0.0,
                                            .promotionWaitMicroseconds = layer->promotionMeasured ? TicksToMicroseconds(layer->promotionWaitTicks) : 0.0,
                                            .promotionFrames           = layer->promotionMeasured ? layer->promotionFrames : 0u});
    }
    described.bytes     = HeldBytes(*host._compositionLayers);
    described.peakBytes = host._compositionLayers->peakBytes;
    // Round 2d: what of the layers' visual tree is on the shared device and not yet committed by this host.
    described.treeChangesOnDevice = host._compositionLayers->removalsOnDevice;
    for (const auto& layer : host._compositionLayers->layers)
        if (layer->deviceInTree != layer->committedInTree || layer->deviceContentPx.cx != layer->committedContentPx.cx ||
            layer->deviceContentPx.cy != layer->committedContentPx.cy || layer->deviceOffsetPx.x != layer->committedOffsetPx.x ||
            layer->deviceOffsetPx.y != layer->committedOffsetPx.y)
            ++described.treeChangesOnDevice;
    return described;
}

bool CompositionLayersAccess::CaptureComposed(ControlHost& host, WindowHostBitmapCapture& out)
{
    const bool records = std::exchange(t_layerRecords, true);
    const auto restore = wil::scope_exit([records]() noexcept { t_layerRecords = records; });
    if (! host.DebugCaptureBitmap(out))
        return false;
    if (! t_layersEnabled || ! host._compositionLayers)
        return true;
    // Premultiplied source-over in visual order: result = layer + main * (255 - layer alpha) / 255, rounded to nearest.
    for (const auto& layer : host._compositionLayers->layers)
    {
        const WindowHostBitmapCapture& record = layer->record;
        if (record.widthPx == 0u || record.bgraPixels.size() != static_cast<size_t>(record.widthPx) * record.heightPx * 4u)
            continue;
        for (UINT y = 0u; y < record.heightPx; ++y)
        {
            const LONG viewY = layer->originPx.y + static_cast<LONG>(y);
            if (viewY < 0 || viewY >= static_cast<LONG>(out.heightPx))
                continue;
            for (UINT x = 0u; x < record.widthPx; ++x)
            {
                const LONG viewX = layer->originPx.x + static_cast<LONG>(x);
                if (viewX < 0 || viewX >= static_cast<LONG>(out.widthPx))
                    continue;
                const uint8_t* source  = record.bgraPixels.data() + ((static_cast<size_t>(y) * record.widthPx) + x) * 4u;
                uint8_t* destination   = out.bgraPixels.data() + ((static_cast<size_t>(viewY) * out.widthPx) + static_cast<size_t>(viewX)) * 4u;
                const uint32_t inverse = 255u - source[3];
                for (size_t channel = 0u; channel < 4u; ++channel)
                    destination[channel] = static_cast<uint8_t>((std::min)(255u, source[channel] + ((destination[channel] * inverse) + 127u) / 255u));
            }
        }
    }
    return true;
}

double CompositionLayersAccess::WaitForCommit(ControlHost& host) noexcept
{
    if (! host._dcompDevice)
        return -1.0;
    LARGE_INTEGER started{};
    QueryPerformanceCounter(&started);
    static_cast<void>(host._dcompDevice->WaitForCommitCompletion());
    LARGE_INTEGER ended{};
    QueryPerformanceCounter(&ended);
    return TicksToMicroseconds(static_cast<uint64_t>(ended.QuadPart - started.QuadPart));
}

bool CompositionLayersAccess::PaintClip(const ControlHost& host, D2D1_RECT_F& clipDip) noexcept
{
    clipDip = host._paintClipDip;
    return host._paintClipBounded;
}

bool CompositionLayersAccess::PaintElsewhere(
    ControlHost& host, const Control& control, SIZE sizePx, const D2D1_MATRIX_3X2_F& world, WindowHostBitmapCapture& out)
{
    out = {};
    if (! host._d2dContext || sizePx.cx <= 0 || sizePx.cy <= 0)
        return false;
    wil::com_ptr_nothrow<ID2D1Device> device;
    host._d2dContext->GetDevice(device.put());
    wil::com_ptr_nothrow<ID2D1DeviceContext> context;
    if (! device || FAILED(CountedCreateDeviceContext(device, D2D1_DEVICE_CONTEXT_OPTIONS_NONE, context.put())) || ! context)
        return false;
    float dpiX = 96.0f;
    float dpiY = 96.0f;
    host._d2dContext->GetDpi(&dpiX, &dpiY);
    const D2D1_PIXEL_FORMAT format             = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
    const D2D1_SIZE_U size                     = D2D1::SizeU(static_cast<UINT32>(sizePx.cx), static_cast<UINT32>(sizePx.cy));
    const D2D1_BITMAP_PROPERTIES1 targetFormat = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, format, dpiX, dpiY);
    const D2D1_BITMAP_PROPERTIES1 readFormat   = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, format, dpiX, dpiY);
    wil::com_ptr_nothrow<ID2D1Bitmap1> target;
    wil::com_ptr_nothrow<ID2D1Bitmap1> readable;
    if (FAILED(CountedCreateBitmap(context, size, nullptr, 0u, &targetFormat, target.put())) ||
        FAILED(CountedCreateBitmap(context, size, nullptr, 0u, &readFormat, readable.put())))
        return false;
    context->SetTarget(target.get());
    context->SetDpi(dpiX, dpiY);
    context->BeginDraw();
    context->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
    context->SetTransform(world);
    {
        std::swap(host._d2dContext, context);
        bool clipBounded = false;
        std::swap(host._paintClipBounded, clipBounded);
        const auto swapBack = wil::scope_exit([&]() noexcept
        {
            std::swap(host._d2dContext, context);
            std::swap(host._paintClipBounded, clipBounded);
        });
        const PaintExtentAccess::PaintingScope painting(host, control);
        if (! painting.SkipsPaint())
        {
            control.Paint(host);
            control.PaintOverlay(host);
        }
    }
    const HRESULT drawn = context->EndDraw();
    context->SetTarget(nullptr);
    if (FAILED(drawn) || FAILED(readable->CopyFromBitmap(nullptr, target.get(), nullptr)))
        return false;
    D2D1_MAPPED_RECT mapped{};
    if (FAILED(readable->Map(D2D1_MAP_OPTIONS_READ, &mapped)))
        return false;
    const auto unmap = wil::scope_exit([&]() noexcept { static_cast<void>(readable->Unmap()); });
    out.widthPx      = size.width;
    out.heightPx     = size.height;
    out.bgraPixels.resize(static_cast<size_t>(size.width) * size.height * 4u);
    for (UINT32 row = 0u; row < size.height; ++row)
        std::copy_n(mapped.bits + static_cast<size_t>(row) * mapped.pitch,
                    static_cast<size_t>(size.width) * 4u,
                    out.bgraPixels.data() + static_cast<size_t>(row) * size.width * 4u);
    return true;
}

namespace Detail
{
bool DebugPaintOnAnotherTargetForTest(ControlHost& host, const Control& control, SIZE sizePx, const D2D1_MATRIX_3X2_F& world, WindowHostBitmapCapture& out)
{
    return CompositionLayersAccess::PaintElsewhere(host, control, sizePx, world, out);
}

double DebugWaitForLayerCommitForTest(ControlHost& host) noexcept
{
    return CompositionLayersAccess::WaitForCommit(host);
}

bool DebugPromoteForTest(ControlHost& host, const Control& control) noexcept
{
    return CompositionLayersAccess::Promote(host, control);
}

bool DebugDemoteForTest(ControlHost& host, const Control& control) noexcept
{
    return CompositionLayersAccess::Demote(host, control);
}

void DebugSetLayersEnabledForTest(bool enabled) noexcept
{
    t_layersEnabled = enabled;
}

void DebugSetLayerRecordsForTest(bool enabled) noexcept
{
    t_layerRecords = enabled;
}

void DebugSetPromotionConfirmForTest(PromotionConfirmForTest confirm) noexcept
{
    t_promotionConfirm = confirm;
}

void DebugSetDemotionInPresentFrameForTest(bool enabled) noexcept
{
    t_demotionInPresentFrame = enabled;
}

void DebugSetPopupMaterialOnLayerForTest(bool enabled) noexcept
{
    t_popupMaterialOnLayer = enabled;
}

CompositionLayersForTest DebugGetCompositionLayersForTest(const ControlHost& host)
{
    return CompositionLayersAccess::Describe(host);
}

bool DebugCaptureComposedForTest(ControlHost& host, WindowHostBitmapCapture& out)
{
    return CompositionLayersAccess::CaptureComposed(host, out);
}

size_t DebugLiveCompositionLayersForTest() noexcept
{
    return LiveResourceCount::Live(LiveResource::CompositionLayer);
}

void DebugFailNextLayerPaintForTest(LayerPaintFailureForTest failure, HRESULT hr) noexcept
{
    t_failNextPaint   = failure;
    t_failNextPaintHr = SUCCEEDED(hr) ? E_FAIL : hr;
}

void DebugFailNextLayerCommitWaitForTest(HRESULT hr) noexcept
{
    t_failNextWaitHr = hr;
}

void DebugFailNextLayerCommitForTest(HRESULT hr) noexcept
{
    t_failNextCommitHr = hr;
}

void DebugSetCompositorIdleForTest(bool idle) noexcept
{
    t_compositorIdle = idle;
}

bool DebugPaintClipForTest(const ControlHost& host, D2D1_RECT_F& clipDip) noexcept
{
    return CompositionLayersAccess::PaintClip(host, clipDip);
}

uint64_t DebugLayerReleaseCommitsForTest() noexcept
{
    return g_releaseCommits.load(std::memory_order_relaxed);
}
} // namespace Detail
#endif
} // namespace DxUi
