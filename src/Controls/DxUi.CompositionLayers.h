#pragma once
// Compositor layers of a native host in composition presentation mode (performance and motion plan W5.9, slice 1).
// Library-internal: nothing here is public API. A promoted subtree is painted into a DirectComposition surface of its own, the
// content of a child visual of the host's root visual, and no longer into the main surface; the compositor draws the layer above
// the main surface. Slice 1: promotion only through DebugPromoteForTest, offset 0 and opacity 1, the whole layer painted again in
// every frame whose paint area meets it. An embedded host or a host in HwndSwapChain mode never makes the layers object, and
// without it Panel::Paint pays one null test.
#include <DxUi/DxUi.h>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace DxUi
{
namespace Detail
{
// Round 2b: why a subtree is not held by a layer although its promotion was asked (Describe). A layer cannot show what the main
// surface would show there, so the subtree stays in, or goes back to, the main surface.
enum class LayerRefusalForTest : uint8_t
{
    None,
    PageTransition, // an ancestor PageHost has a transition in flight (snapshot, fade, clip and offset; review finding 1)
    DeviceScale,    // the owner is painted under W5.13's device-scale state (96 DPI, the pixel scale in the world; finding 3)
    // Round 2c: a blurred or acrylic pane in the subtree (SurfaceBackdropAccess::Prepare): it reads the main surface beneath it,
    // which a layer cannot; on the layer's target it is the Solid fill.
    BackdropPane,
    // The world at the owner is not a translation at unit scale: an ancestor's rotation or skew, and since round 2d its scale (an
    // animated scale is not held within K1).
    AncestorTransform,
    OpenPaintLayer, // a Direct2D layer the library pushed is open on the main target when the owner is reached
    // Round 2d: a popup material surface in the subtree (PaintPopupMaterialSurface): its stack of translucent fills, gradients,
    // borders and shadow, drawn on the layer's transparent surface and then composed, lands up to 2 levels from the same stack
    // drawn over the main surface (8-bit premultiplied rounding at each step), beyond K1.
    PopupMaterial,
    // The owner's own render effects (a scale, rotation, opacity below 1, clip or render offset of its own): pushed inside the
    // layer's paint, after the world the other refusals read; carrying them on the visual is slice 2.
    OwnerEffects,
};
struct CompositionLayerForTest final
{
    const Control* owner = nullptr;
    SIZE sizePx{};
    POINT originPx{};        // the layer's place in the view, device pixels
    POINT surfaceOffsetPx{}; // where DirectComposition's last BeginDraw put the update in its surface
    // The DXGI description of the surface that BeginDraw handed out (it may be a texture DirectComposition shares, review L4).
    SIZE describedPx{};
    uint32_t describedFormat = 0u; // DXGI_FORMAT
    uint64_t bytes           = 0u;
    uint64_t paints          = 0u;
    double drawMicroseconds  = 0.0; // the last paint, from the surface's BeginDraw to its EndDraw
    WindowHostBitmapCapture record; // premultiplied BGRA of sizePx; empty unless records were on at its last paint
    bool promoted    = false;       // committed, and the main surface no longer paints the subtree (design 3.4)
    bool demoting    = false;       // the main surface paints the subtree again; the visual goes once that has been presented
    uint64_t diverts = 0u;          // the main passes of the host's own frames that left the subtree to the layer
    // The promotion, once complete: the UI thread time of the frame that painted the layer while the main surface still held the
    // subtree (with its commit and the wait) and of the frame that took the subtree out of the main surface; and the wait alone.
    double promotionMicroseconds     = 0.0;
    double promotionWaitMicroseconds = 0.0;
    // The presented frames from the commit's frame to the frame that took the subtree out (1: the next presented frame).
    uint32_t promotionFrames = 0u;
};
struct CompositionLayersForTest final
{
    // Review L4: the host has a layers object now. The object is freed at the end of a frame that leaves no layer, removal or commit
    // waiting; the figures below except `bytes` and `shownVisuals` then stay those of the freed object (a new one goes on from them).
    bool layersObject = false;
    std::vector<CompositionLayerForTest> layers;
    // Review L3: the bytes of every surface of the layers alive now: each layer's newest, the one its visual shows until the commit
    // that shows the newest, and those of visuals taken out until their removal is committed. Test records and their staging
    // textures are not counted.
    uint64_t bytes      = 0u;
    uint64_t peakBytes  = 0u; // the most held at once since the host's first layers object
    uint64_t commits    = 0u; // the layers' commits
    size_t shownVisuals = 0u; // layer visuals with painted content as of the layers' last commit (what the compositor shows)
    // Commits made while a visual in the tree held a surface whose last update was not wholly drawn (review M4: never).
    uint64_t undrawnCommits = 0u;
    // Round 2g: the layers' commits that reported a failure (a failed commit shows nothing new and confirms nothing).
    uint64_t failedCommits = 0u;
    // Round 2b: the last refusal (a promotion refused, or a layer sent back to the main surface), None if there was none.
    LayerRefusalForTest lastRefusal = LayerRefusalForTest::None;
    // Round 2d: the layers whose part of the visual tree (content, offset, the visual's place) is on the shared composition device
    // and not as this host last committed it, and the committed visuals taken out since: what another host's commit would publish.
    size_t treeChangesOnDevice = 0u;
};
// How a promotion's commit is confirmed before the next frame takes the subtree out of the main surface (DebugSetPromotionConfirmForTest).
// Round 2f: NextFrame is the product rule; the others are for tests and measurements only (the wait blocked the UI thread 6.1 ms at
// the median and 13.5 to 17.2 ms at the 95th percentile per promotion, and no rule ever showed the subtree nowhere).
enum class PromotionConfirmForTest : uint8_t
{
    Wait,            // (a, tests only) WaitForCommitCompletion, entered only while the compositor composes; its result checked
    NextFrame,       // (b, the default) no confirmation: the subtree leaves the main surface one presented frame later
    ComposedFrames1, // (c) no wait: the compositor's statistics show 1 frame begun after the commit returned, and completed
    ComposedFrames2, // (c) the same with 2 frames
};
// The failure the next layer paint is forced into (DebugFailNextLayerPaintForTest).
enum class LayerPaintFailureForTest : uint8_t
{
    None,
    TargetBitmap, // the bitmap over the DirectComposition surface cannot be made after the surface's BeginDraw
    EndDraw,      // Direct2D's EndDraw of the layer paint returns the given HRESULT
};
} // namespace Detail

struct CompositionLayersAccess final
{
    // Panel::Paint, before a child's paint: true when `child` owns a layer, which was painted (when the frame's paint area meets
    // it) instead of the main surface; false otherwise, the child then painted as always. One null test without a layers object.
    [[nodiscard]] static bool Divert(ControlHost& host, const Control& child)
    {
        return host._compositionLayers != nullptr && DivertPromoted(host, child);
    }
    // Panel::PaintOverlay, before a child's overlay pass: true when the child's layer holds that pass (painted in the layer right
    // after the child's Paint, review M2), the main surface then skipping it. One null test without a layers object.
    [[nodiscard]] static bool DivertOverlay(ControlHost& host, const Control& child) noexcept
    {
        return host._compositionLayers != nullptr && DivertOverlayPromoted(host, child);
    }
    // Render, just before the main surface's BeginDraw: the host's own frame begins (its present count and paint context are
    // noted); `captureOnly`: a frame that presents nothing (a capture), which paints no layer; `whole`: the frame paints the whole
    // view (its main surface then holds every subtree it does not leave to a layer, round 2a).
    static void BeginFrame(ControlHost& host, bool captureOnly, bool whole, const ControlHost::PaintRegion& region) noexcept
    {
        if (host._compositionLayers != nullptr)
            BeginFramePromoted(host, captureOnly, whole, region);
    }
    // The end of a native frame (Render, every path after its frame-in-flight check): a layer the tree no longer shows is demoted
    // and, when the frame presented, what it changed in the layers is committed once, after the present; a promotion painted in
    // this frame then leaves the subtree to the layer from the next presented frame, without waiting for the compositor (design
    // 3.4; round 2f).
    static void EndFrame(ControlHost& host) noexcept
    {
        if (host._compositionLayers != nullptr)
            EndFramePromoted(host);
    }
    // Render's device-loss check, after the present: a device-loss result a layer paint of the frame met (review M4), handled as
    // the main surface's own; S_OK otherwise (one null test without layers).
    [[nodiscard]] static HRESULT DeviceLoss(const ControlHost& host) noexcept
    {
        return host._compositionLayers != nullptr ? LostPromoted(host) : S_OK;
    }
    // Every layer released, and the layers object with its device context (design section 5): the subtrees paint in the main
    // surface again. `commit` commits the removal of the visuals; false when the caller commits itself (the unseen release).
    // Without a layers object, the figures of one freed idle are forgotten (review L4).
    static void ReleaseAll(ControlHost& host, bool commit) noexcept
    {
        if (host._compositionLayers != nullptr)
            ReleasePromoted(host, commit);
        else
            ForgetIdle(host);
    }
    // A resize, a DPI change or a discard of the chain that is not a device loss (round 2a, review finding 6): the main surface's
    // buffers lose what they held, so every layer leaves through the protocol: its visual stays (nothing is committed here) until a
    // presented frame has painted its subtree whole in the main surface again (the whole frame these paths ask for, or the first
    // of a new chain), and goes one presented frame later.
    static void DemoteAll(ControlHost& host) noexcept
    {
        if (host._compositionLayers != nullptr)
            DemoteAllPromoted(host);
    }
    // Round 2c: SurfaceBackdropAccess::Prepare, for a pane that would blur what is behind it: counted, so that a layer paint that
    // meets one is refused (a layer cannot read the main surface beneath it). One null test without a layers object.
    static void NoteBackdropPane(const ControlHost& host) noexcept
    {
        if (host._compositionLayers != nullptr)
            NoteBackdropPanePromoted(host);
    }
    // Round 2d: PaintPopupMaterialSurface: counted, so that a layer paint that meets a popup material surface is refused (its
    // translucent stack is not held within K1 on a layer). One null test without a layers object.
    static void NotePopupMaterial(const ControlHost& host) noexcept
    {
        if (host._compositionLayers != nullptr)
            NotePopupMaterialPromoted(host);
    }
    // Round 3 (review M3): a PageHost's transition, at its ticks and paints: true while a layer is left under `pages` (its visual
    // shows the page at rest), the transition then held at its start (PageTransitionAccess::HoldForLayers). One null test
    // without a layers object.
    [[nodiscard]] static bool HoldsPage(const ControlHost& host, const Control& pages) noexcept
    {
        return host._compositionLayers != nullptr && HoldsPagePromoted(host, pages);
    }
    // The test hooks' bodies (Detail::DebugPromoteForTest and the others below).
    [[nodiscard]] static bool Promote(ControlHost& host, const Control& control) noexcept;
    static bool Demote(ControlHost& host, const Control& control) noexcept;
#if DXUI_ENABLE_DIAGNOSTICS
    [[nodiscard]] static Detail::CompositionLayersForTest Describe(const ControlHost& host);
    [[nodiscard]] static bool CaptureComposed(ControlHost& host, WindowHostBitmapCapture& out);
    [[nodiscard]] static double WaitForCommit(ControlHost& host) noexcept;
    [[nodiscard]] static bool PaintClip(const ControlHost& host, D2D1_RECT_F& clipDip) noexcept;
    [[nodiscard]] static bool PaintElsewhere(
        ControlHost& host, const Control& control, SIZE sizePx, const D2D1_MATRIX_3X2_F& world, WindowHostBitmapCapture& out);
#endif

private:
    [[nodiscard]] static bool DivertPromoted(ControlHost& host, const Control& child);
    [[nodiscard]] static bool DivertOverlayPromoted(const ControlHost& host, const Control& child) noexcept;
    [[nodiscard]] static HRESULT LostPromoted(const ControlHost& host) noexcept;
    static void BeginFramePromoted(ControlHost& host, bool captureOnly, bool whole, const ControlHost::PaintRegion& region) noexcept;
    static void EndFramePromoted(ControlHost& host) noexcept;
    static void ReleasePromoted(ControlHost& host, bool commit) noexcept;
    static void ForgetIdle(const ControlHost& host) noexcept;
    static void DemoteAllPromoted(ControlHost& host) noexcept;
    static void NoteBackdropPanePromoted(const ControlHost& host) noexcept;
    static void NotePopupMaterialPromoted(const ControlHost& host) noexcept;
    [[nodiscard]] static bool HoldsPagePromoted(const ControlHost& host, const Control& pages) noexcept;
};

#if DXUI_ENABLE_DIAGNOSTICS
namespace Detail
{
// Test hooks, compiled only under DXUI_ENABLE_DIAGNOSTICS with the switches they set (review L5). Promotes `control`, a child of a PopupLayer, into a layer of
// `host`: false, and no layers object made, on an embedded host, a host in HwndSwapChain mode, a host without its composition device yet, or a control that is
// not a PopupLayer's child. The whole view is painted again at the next frame.
[[nodiscard]] bool DebugPromoteForTest(ControlHost& host, const Control& control) noexcept;
// Demotes `control`'s layer (its subtree paints in the main surface from the next frame); false when it has none.
bool DebugDemoteForTest(ControlHost& host, const Control& control) noexcept;
// Layers off (on by default, on the calling thread): no subtree is diverted, every one paints in the main surface; layers that
// exist are kept and not painted. The reference of the layer oracle.
void DebugSetLayersEnabledForTest(bool enabled) noexcept;
// Keep a CPU record of each layer's pixels at its paint (off by default, on the calling thread).
void DebugSetLayerRecordsForTest(bool enabled) noexcept;
// Measurement of the promotion's variants (on the calling thread; round 2a, review finding 5); NextFrame by default (round 2f).
void DebugSetPromotionConfirmForTest(PromotionConfirmForTest confirm) noexcept;
// Measurement (round 2e, on the calling thread; off by default): a demoting layer's visual is taken out in the commit that follows
// the present that put its subtree back whole into the main surface, not after a later presented frame.
void DebugSetDemotionInPresentFrameForTest(bool enabled) noexcept;
// Measurement (round 2f, on the calling thread; off by default): a popup material surface met by a layer paint stays on its layer
// instead of being refused (LayerRefusalForTest::PopupMaterial), so that its composed error can be measured. The product refuses it.
void DebugSetPopupMaterialOnLayerForTest(bool enabled) noexcept;
[[nodiscard]] CompositionLayersForTest DebugGetCompositionLayersForTest(const ControlHost& host);
// What the compositor shows, composed on the CPU: a whole frame of the main surface (DebugCaptureBitmap, with records on), then
// each layer's record drawn over it at its place, premultiplied source-over, in visual order. With layers off, the capture.
[[nodiscard]] bool DebugCaptureComposedForTest(ControlHost& host, WindowHostBitmapCapture& out);
// Measurement: IDCompositionDevice2::WaitForCommitCompletion on the host's composition device, in microseconds; a negative
// value when the host has none. Test-only: no path of the product calls it.
[[nodiscard]] double DebugWaitForLayerCommitForTest(ControlHost& host) noexcept;
// Layers alive in the process (LiveResource::CompositionLayer).
[[nodiscard]] size_t DebugLiveCompositionLayersForTest() noexcept;
// Forces the next wait for a promotion's commit on the calling thread (once) to report `hr` (round 2a, review finding 5). Only the
// Wait rule waits (round 2f: a test selects it).
void DebugFailNextLayerCommitWaitForTest(HRESULT hr) noexcept;
// Forces the next commit of the layers on the calling thread (once) to report `hr` without committing (round 2g): what the layers
// changed on the device stays there uncommitted, as after a commit that failed. S_OK disarms it.
void DebugFailNextLayerCommitForTest(HRESULT hr) noexcept;
// While true (on the calling thread), the compositor is taken as not composing (its last frame long past): no wait is entered (the
// Wait rule; the default rule enters none).
void DebugSetCompositorIdleForTest(bool idle) noexcept;
// Forces the next layer paint on the calling thread (once) into `failure`; `hr` is what it reports (E_FAIL when S_OK).
void DebugFailNextLayerPaintForTest(LayerPaintFailureForTest failure, HRESULT hr) noexcept;
// Paints `control` (its Paint, then its overlay pass) on a device context of its own over a transparent bitmap of `sizePx`
// under `world`, with the host's paint context swapped for it as PageHost's snapshots do, and reads the pixels into `out`.
// False when the host has no device context.
[[nodiscard]] bool DebugPaintOnAnotherTargetForTest(
    ControlHost& host, const Control& control, SIZE sizePx, const D2D1_MATRIX_3X2_F& world, WindowHostBitmapCapture& out);
// The paint clip of the paint running on `host` (DIPs of its target): true and the clip when the paint is bounded by one (a
// region frame's rectangle), false when it paints its whole target. For a test control's Paint (the screen model of the tests).
[[nodiscard]] bool DebugPaintClipForTest(const ControlHost& host, D2D1_RECT_F& clipDip) noexcept;
// The commits the layers' releases made, in the process (review L2: none on a device reported lost).
[[nodiscard]] uint64_t DebugLayerReleaseCommitsForTest() noexcept;
} // namespace Detail
#endif
} // namespace DxUi
