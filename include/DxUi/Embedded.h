#pragma once
#include "DxUi.h"
#include "EmbeddedAccessibility.h"

namespace DxUi
{
class EmbeddedHost;
// One caller-created pool per D3D11 device generation, shared by embedded views. All methods are UI-thread affine.
// The pool retains COM references; the application owns device creation, immediate-context scheduling and presentation.
class GraphicsDevice final
{
public:
    static HRESULT Create(ID3D11Device* device, std::shared_ptr<GraphicsDevice>& result) noexcept;
    ~GraphicsDevice();
    GraphicsDevice(const GraphicsDevice&)            = delete;
    GraphicsDevice& operator=(const GraphicsDevice&) = delete;
    [[nodiscard]] ID3D11Device* GetDevice() const noexcept;
    // A hint for an application that trims its own device (a minimized or hidden window, low memory): releases the cached
    // rendering resources of DxUi's own Direct2D device on this pool (ID2D1Device::ClearResources), so the application's
    // IDXGIDevice3::Trim that follows can return them. Never calls Trim, ClearState or Flush on the application's device or
    // context; the views keep their surfaces and caches, and the next preparation that needs a released resource recreates it.
    // RPC_E_WRONG_THREAD from another thread than the pool's.
    HRESULT ClearCachedResources() noexcept;

private:
    GraphicsDevice();
    struct State;
    std::unique_ptr<State> _state;
    friend class EmbeddedHost;
};

struct EmbeddedCallbacks
{
    void* context = nullptr;
    // Borrowed until detach; invoked on the UI thread and may retire or replace retained controls.
    // Mutating input coalesces wakes until the outermost entry finishes; direct setters may notify immediately.
    // The owning EmbeddedHost must remain alive throughout the callback.
    void (*requestPreparation)(void* context) noexcept = nullptr;
    // Required (API revision 6; Attach refuses a null clock with E_INVALIDARG): the application's current time in
    // milliseconds, on the same clock it passes to AdvanceAnimation. The view reads it, on the UI thread, only where it
    // takes a time stamp outside an advance (input, a setter, a caret restart, a tooltip delay) and when the application
    // reads its animation request, so a stamp is never older than the call that takes it. It must be cheap, must not call
    // into the view, and may return the same value repeatedly; a value below the last one the view saw changes nothing.
    uint64_t (*nowTickMs)(void* context) noexcept = nullptr;
};
// Header capability: EmbeddedCallbacks carries the required application clock (nowTickMs).
#define DXUI_HAS_EMBEDDED_APPLICATION_CLOCK 1
enum class PointerAction : uint8_t
{
    Move,
    Down,
    Up,
    Wheel,
    Leave,
    Cancel,
    MiddleDown,
    MiddleUp
};
struct PointerEvent
{
    PointerAction action = PointerAction::Move;
    float xPixels        = 0;
    float yPixels        = 0;
    UINT modifiers       = 0;
    float wheelDelta     = 0;
    // The pointer, as controls read it from ControlHost::GetPointerDetails (API revision 6; it replaced PointerDevice device,
    // which is now pointer.device). For a mouse message fill only pointer.device
    // (PointerDeviceFromMessageExtraInfo). For WM_POINTER input give each touch or pen contact its pointer id, so two contacts
    // down at once keep separate capture, and its pen pressure, tilt and barrel button; Cancel or Leave with that id ends that
    // contact only. Pointer id 0 names no contact: it is never tracked and acts as the mouse.
    PointerDetails pointer{};
};
// Header capability: PointerEvent carries PointerDetails (pointer identity, device, pen pressure and tilt; API revision 6).
#define DXUI_HAS_POINTER_DETAILS 1
// Owned snapshot for an application-side text service; never pass this C++ record across a plugin ABI.
// The revision belongs to this EmbeddedHost instance and is invalidated by any view change.
struct EmbeddedTextInputSnapshot
{
    uint64_t revision = 0;
    // Stable during edits to one focus session; changes even if focus leaves and returns between reads.
    uint64_t focusId = 0;
    NativeTextInputState state;
    std::optional<D2D1_RECT_F> caretBoundsDip;
    std::optional<D2D1_RECT_F> viewportBoundsDip;
};
// One-use correlation token for a translated WM_CHAR produced by a Return/Space keydown. Keep the token with that
// specific key event and pass it only to its corresponding character message. A key-up does not consume the token.
// If translation produces no character, keep or discard the token explicitly; standalone text input uses the
// uncorrelated DispatchCharacter overload and is never suppressed by a pending token. Nested key dispatches must use
// distinct receipt objects; overlapping reuse of one receipt invalidates that association when the outer dispatch ends.
class EmbeddedKeyDispatchReceipt final
{
public:
    EmbeddedKeyDispatchReceipt() noexcept                                    = default;
    EmbeddedKeyDispatchReceipt(const EmbeddedKeyDispatchReceipt&)            = delete;
    EmbeddedKeyDispatchReceipt& operator=(const EmbeddedKeyDispatchReceipt&) = delete;
    EmbeddedKeyDispatchReceipt(EmbeddedKeyDispatchReceipt&& other) noexcept;
    EmbeddedKeyDispatchReceipt& operator=(EmbeddedKeyDispatchReceipt&& other) noexcept;

private:
    void Reset() noexcept;
    friend class EmbeddedHost;
    const EmbeddedHost* _embeddedHost = nullptr;
    const ControlHost* _controlHost   = nullptr;
    Control* _owner                   = nullptr;
    Control* _root                    = nullptr;
    std::weak_ptr<int> _ownerLifetime;
    std::weak_ptr<int> _rootLifetime;
    uint64_t _attachmentRevision = 0u;
    uint64_t _focusOwnerEpoch    = 0u;
    uint64_t _sequence           = 0u;
    UINT _virtualKey             = 0u;
    bool _ownerSupportsTextInput = false;
    bool _allowCharacter         = false;
    bool _valid                  = false;
};
enum class EmbeddedTextInputAction : uint8_t
{
    Preview,
    Commit,
    Cancel
};
struct EmbeddedStatistics
{
    uint64_t preparations = 0;
    uint64_t composites   = 0;
    // Bytes of the cached surface. A hidden or zero-extent view holds no surface and reports 0.
    uint64_t surfaceBytes         = 0;
    uint64_t replacementPeakBytes = 0;
    uint64_t surfaceAllocations   = 0;
    // Current sizes of the bounded per-view caches (ControlHost::kSolidBrushCacheLimit and
    // kConfiguredTextFormatCacheLimit; brushes include those serving color transitions). At the next preparation start a
    // cache beyond its bound releases the entries neither of the last two preparations used.
    uint64_t cachedBrushes     = 0;
    uint64_t cachedTextFormats = 0;
    // Resources the view's controls and tooltip keep between preparations, counted by GetStatistics (never during
    // Composite). Covered: Label, Button and its derived controls, TextField, ComboBox, Grid, RichTextEditor images and
    // the tooltip; RichTextEditor text layouts are not yet counted. DirectWrite and Direct2D keep their objects' storage
    // privately, so layout bytes are not observable: the UTF-16 units the layouts shape are the size that drives it.
    uint64_t retainedTextLayouts     = 0;
    uint64_t retainedTextLayoutUnits = 0;
    // Single-line Grid cells drawn from the glyph runs captured from their layout, which they no longer hold (not counted
    // in retainedTextLayouts); their run storage is in retainedCacheBytes.
    uint64_t retainedGlyphRunCells = 0;
    // Retained Direct2D bitmaps and decoded images, the cached surface excluded, and their pixel bytes.
    uint64_t retainedBitmaps     = 0;
    uint64_t retainedBitmapBytes = 0;
    // Every registered retained cache of the view, its controls and its tooltip, summed, also counted by GetStatistics:
    // live entries, and resident bytes, which are the heap storage DxUi holds for those caches (container storage by
    // capacity, heap strings, bitmap pixels; never the private storage of DirectWrite and Direct2D objects, and nothing for
    // a RichTextEditor's prepared layout, which keeps no byte total). The surface is reported by surfaceBytes alone.
    uint64_t retainedCacheEntries = 0;
    uint64_t retainedCacheBytes   = 0;
    // Undo and redo history of the TextField or ComboBox that holds the most: entry storage by capacity plus the text
    // buffers its entries keep that the control's current text does not share. 0 without an editor.
    uint64_t largestTextHistoryBytes = 0;
    // Pixel bytes of the snapshots PageHost transitions hold (the outgoing page and the connected source, W5.6), a Tree's
    // collapse (W5.5), a TabControl's page change (W5.4) and its dragged tab (W5.9); also counted in retainedBitmaps and
    // retainedBitmapBytes. 0 when none of them holds one: a value above 0 does not say that a page transition runs. Last, so
    // the fields before it keep their places.
    uint64_t pageSnapshotBytes = 0;
};
// Header capability: EmbeddedStatistics reports retained text layouts and bitmaps.
#define DXUI_HAS_RETAINED_RESOURCE_STATISTICS 1
// Header capability: EmbeddedStatistics reports retained cache entries and bytes and the largest text history.
#define DXUI_HAS_RETAINED_CACHE_STATISTICS 1
// Header capability: EmbeddedStatistics reports the Grid cells drawn from captured glyph runs.
#define DXUI_HAS_RETAINED_GLYPH_RUN_STATISTICS 1
// Header capability: EmbeddedStatistics reports the bytes of PageHost transition snapshots (pageSnapshotBytes).
#define DXUI_HAS_PAGE_SNAPSHOT_STATISTICS 1

// When the view next needs the application's clock (API revision 6). DxUi owns no timer and no worker: the application
// reads the request, decides when to call AdvanceAnimation, and calls it then (docs/hosting.md, "Input, DPI and animation").
struct EmbeddedAnimationRequest
{
    enum class Kind : uint8_t
    {
        None,       // nothing is scheduled: advance nothing until a requestPreparation callback or a call into the view
        Continuous, // advance on every frame the application presents
        Deadline,   // advance once when the application's clock reaches dueTickMs; an advance before it ticks nothing
    };
    Kind kind = Kind::None;
    // Deadline only: milliseconds on the application's own clock, the one it passes to AdvanceAnimation. It may already have
    // passed (advance at once); it is 0 when the view needs its first advance after a pause, which only sets the baseline.
    // It is always reachable: a deadline beyond the end of the application's clock is reported as None.
    uint64_t dueTickMs = 0u;
};
// Header capability: EmbeddedHost::GetAnimationRequest and AdvanceAnimation(nowTickMs) return an EmbeddedAnimationRequest
// (API revision 6; NeedsAnimation was removed).
#define DXUI_HAS_EMBEDDED_ANIMATION_REQUEST 1

// One retained view and cached surface. Applications with two density variants create two views with one shared pool
// and bind both views to the same application model. No rendering HWND, swap chain, render worker, timer or device is created here.
// Optional accessibility notifications use one bounded event-driven delivery work item; preparation remains owner-driven.
class EmbeddedHost final
{
public:
    EmbeddedHost();
    ~EmbeddedHost();
    EmbeddedHost(const EmbeddedHost&)            = delete;
    EmbeddedHost& operator=(const EmbeddedHost&) = delete;
    HRESULT Attach(std::shared_ptr<GraphicsDevice> graphics, EmbeddedCallbacks callbacks = {}) noexcept;
    void Detach() noexcept;
    // Device replacement preserves the root/model; capture is canceled and all device resources are rebuilt.
    HRESULT ReplaceDevice(std::shared_ptr<GraphicsDevice> graphics) noexcept;
    [[nodiscard]] ControlHost& Controls() noexcept
    {
        return _host;
    }
    [[nodiscard]] const ControlHost& Controls() const noexcept
    {
        return _host;
    }
    // Hide, zero-size and device loss cancel composition and retire input tokens, while retaining a still-owned logical focus.
    // The next successful visible, sized Prepare creates a fresh text session for that focus.
    void SetVisible(bool visible) noexcept;
    void MarkDirty() noexcept;
    [[nodiscard]] bool NeedsPreparation() const noexcept;
    // What the view's frame schedule needs next, on the application's clock: None while hidden, zero-sized, detached, with
    // nothing scheduled, or with only a deadline the application's clock can no longer reach (it is at the end of its range).
    // The view remembers the request it reports here and from AdvanceAnimation, and calls requestPreparation whenever it then
    // needs the application sooner, so an application that sleeps until the last request it read is never left asleep.
    // Reading costs no tick and walks no tree. Inside an advance (from a callback that advance raises) use the request the
    // advance returns, not this one.
    [[nodiscard]] EmbeddedAnimationRequest GetAnimationRequest() const noexcept;
    // Application milliseconds, from any epoch, on the clock EmbeddedCallbacks::nowTickMs reads. The view's animation clock
    // (ControlHost::GetAnimationTickMs) advances by the difference between consecutive ticks, and between advances follows
    // nowTickMs where a stamp is taken; the first tick after a pause in ticking (nothing requested, hidden, zero-sized, a new
    // attachment) only sets the baseline, a tick that goes back adds nothing, and the clock saturates. Ticks only the controls
    // whose requests are due, and returns the next request. With nothing requested it does nothing.
    [[nodiscard]] EmbeddedAnimationRequest AdvanceAnimation(uint64_t nowTickMs) noexcept;
    // Physical pixel size and DPI. Text shaping and raster work happen only here, never in Composite.
    // Updating a surface mutates the borrowed immediate-context state, including PS SRV slot 0 and OM render targets.
    // Rebind application state after Prepare and before subsequent drawing; Prepare does not preserve those bindings.
    // S_FALSE means hidden, zero-sized, already prepared, or cooperative content preparation remains pending;
    // in the last case NeedsPreparation() stays true and the caller should prepare on a later owner turn, not spin.
    // A failed HRESULT disables interaction until preparation succeeds. A content failure preserves its HRESULT
    // (an unchanged content E_ABORT is reported as E_FAIL); it schedules no automatic retry.
    // E_ABORT means a callback superseded the frame (root or tree changed mid-pass). The view already requested
    // another preparation; prepare again when asked instead of presenting the retired frame.
    HRESULT Prepare(UINT widthPixels, UINT heightPixels, float dpi = 96.0f) noexcept;
    // After the caller finishes arranging live control bounds, acknowledge interaction changes without painting.
    // Only the last successfully painted extent/DPI is accepted. Initial/failed preparation, resize, hide and
    // device replacement still require Prepare. S_FALSE means unchanged or unavailable; dispatch stays disabled
    // when unavailable. Does not publish accessibility/text geometry or change surface/preparation statistics.
    HRESULT PrepareInteraction(UINT widthPixels, UINT heightPixels, float dpi = 96.0f) noexcept;
    // Optional: the monitor that shows this view. The next Prepare binds that monitor's DirectWrite rendering parameters
    // (IDWriteFactory::CreateMonitorRenderingParams) and repaints; text stays grayscale. Each call reads the parameters
    // again, so call it when the view moves to another monitor or the user's ClearType settings change, not per frame.
    // nullptr (the default) binds no parameters, as before this input existed. Call on the view's owner thread.
    HRESULT SetTextRenderingMonitor(HMONITOR monitor) noexcept;
    // Host binds its render target. This binds all other required pipeline state and issues one premultiplied-alpha draw.
    // Context must be the immediate context of the supplied device. No allocation, rasterization or readback occurs.
    HRESULT Composite(ID3D11DeviceContext* context, const D3D11_VIEWPORT& viewport) noexcept;
    // Prepare, or arrange and PrepareInteraction, before a gesture after interaction geometry changes. Captured continuation remains live
    // until geometry/tree/availability changes, which cancels capture and requires preparation.
    // Touch and pen contacts (pointer.id != 0): end every contact with its Up or Cancel. A contact whose end never comes stays
    // tracked (pressed as primary, it consumes the mouse); a Down or Cancel for that id, Detach, or a reset recovers the host.
    // A mouse Down a control handled, like a contact, must be ended by an Up (MiddleUp) or a Cancel: until then a touch or pen
    // pressed meanwhile is secondary.
    bool DispatchPointer(const PointerEvent& event) noexcept;
    // Application-converted view-local DIPs. No HWND or focus is acquired.
    [[nodiscard]] bool PreviewFileDrop(D2D1_POINT_2F point) noexcept;
    [[nodiscard]] bool CommitFileDrop(D2D1_POINT_2F point,
                                      IDataObject& dataObject,
                                      bool (*validate)(void*) noexcept = nullptr,
                                      void* context                    = nullptr) noexcept;
    bool DispatchKey(UINT virtualKey, bool down, UINT modifiers = 0) noexcept;
    bool DispatchCharacter(wchar_t character, UINT modifiers = 0) noexcept;
    // Correlate a Return/Space keydown with its exact translated character. Keep a separate receipt for each keydown
    // that may translate, including repeats; key-up uses the original overload. Only matching Return/Space characters
    // consume a receipt. Foreign or mismatched attempts return false without consuming it; stale matching characters
    // return true to consume without retargeting. The old overloads retain their independent-dispatch behavior.
    bool DispatchKey(UINT virtualKey, bool down, UINT modifiers, EmbeddedKeyDispatchReceipt& translatedCharacterReceipt) noexcept;
    bool DispatchCharacter(wchar_t character, UINT modifiers, EmbeddedKeyDispatchReceipt& translatedCharacterReceipt) noexcept;
    // Non-consuming permission query for raw message pumps: after DispatchKey(keydown, ..., receipt), translate the
    // OS message only when this returns true. The emitted WM_CHAR then uses the bare DispatchCharacter overload.
    [[nodiscard]] bool ShouldTranslateCharacter(const EmbeddedKeyDispatchReceipt& receipt) noexcept;
    // S_FALSE means no available focused text control. Bounds are view-local DIPs, not screen pixels.
    HRESULT ReadTextInput(EmbeddedTextInputSnapshot& snapshot) noexcept;
    // Optional application-side clipboard transform. Checks the current focus
    // session/revision; prepares source only and never commits or takes focus.
    HRESULT TransformClipboardPaste(uint64_t revision, uint64_t focusId, const TextClipboardContent& content, std::wstring& replacement) noexcept;
    HRESULT ApplyClipboardFilePaste(uint64_t revision, uint64_t focusId, const TextClipboardContent& content) noexcept;
    HRESULT ApplyClipboardCut(const EmbeddedTextInputSnapshot& snapshot) noexcept;
    HRESULT ApplyClipboardBitmapPaste(uint64_t revision, uint64_t focusId, const TextClipboardContent& content) noexcept;
    // Read a fresh snapshot after every accepted change. A stale revision returns ERROR_REVISION_MISMATCH.
    // Preview changes displayed text/composition without notifying the model. Commit notifies once relative
    // to the pre-composition text. Cancel restores that text without notification and ignores the supplied state.
    // Text is bounded to 65,536 UTF-16 units and clauses to 256. Ranges must fit; control policy is never imported.
    HRESULT ApplyTextInput(uint64_t revision, const NativeTextInputState& state, EmbeddedTextInputAction action) noexcept;
    // Revision-checked geometry in view-local DIPs. S_FALSE means hidden/unprepared layout; outputs clear.
    HRESULT HitTestTextInput(uint64_t revision, D2D1_POINT_2F point, size_t& index) noexcept;
    HRESULT GetTextInputRangeBounds(uint64_t revision, size_t start, size_t end, D2D1_RECT_F& bounds, bool& clipped) noexcept;
    // Cancel composition and release logical text focus on OS focus loss; no HWND/OS service is owned here.
    void CancelTextInput() noexcept;
    // Lazy UIA attachment on the caller's COM STA, after preparation. runtimeId is nonzero and process-unique
    // for this attachment. Uses the existing control patterns; no HWND, worker, timer or graphics work is created.
    HRESULT AttachAccessibility(std::shared_ptr<EmbeddedAccessibilitySite> site, uint64_t runtimeId, const EmbeddedAccessibilityPlacement& placement) noexcept;
    // S_FALSE means the update had no effect, including a nested update during the target's build or a superseded build.
    HRESULT UpdateAccessibility(const EmbeddedAccessibilityPlacement& placement) noexcept;
    HRESULT GetAccessibilityProvider(IRawElementProviderFragmentRoot** result) noexcept;
    // Required before unloading a provider's module. Detach, hide and device replacement call this automatically.
    // The application keeps that module mapped while any external provider references can survive.
    void DisconnectAccessibility() noexcept;
    [[nodiscard]] EmbeddedStatistics GetStatistics() const noexcept;
#if DXUI_ENABLE_DIAGNOSTICS
    // Tests only. Drops every registered retained cache of the view (DxUi.RetainedCaches.h), the cached surface included, and
    // marks it dirty: the next Prepare draws what a freshly attached view would (incremental-versus-fresh oracle).
    void DebugDropRetainedStateForTest() noexcept;
    // Tests only. Copies the prepared surface's premultiplied BGRA pixels through a staging texture on the view's device.
    // S_FALSE when the view holds no surface. Not for composition or any production path.
    [[nodiscard]] HRESULT DebugReadSurfaceForTest(WindowHostBitmapCapture& out) noexcept;
#endif

private:
    friend struct EmbeddedAccessibilityAccess;
    friend struct RetainedCacheAccess;
    struct State;
    class InputScope;
    std::unique_ptr<State> _state;
    ControlHost _host;
    bool _detaching       = false;
    bool _replacingDevice = false;
    // Attachment identity protects State lifetime; operation identity also rejects stale work after hide/device changes.
    uint64_t _attachmentRevision = 0u;
    uint64_t _operationRevision  = 0u;
    // The attachment epoch rejects reentrant detach/reattach while text revisions continue independently.
    // Ordinary invalidation adds no new hot-path work; detach advances the epoch before a new tree is attached.
    uint64_t _textInputRevision   = 1;
    uint64_t _keyDispatchSequence = 0u;
    static void InvalidateThunk(void* context) noexcept;
    bool DispatchKeyImpl(UINT virtualKey, bool down, UINT modifiers, EmbeddedKeyDispatchReceipt* receipt) noexcept;
    // traceFrameReason names why, for the trace provider (src/Support/Trace.h, FrameReason).
    void RequestPreparation(uint8_t traceFrameReason) noexcept;
    // allContacts false: a primary touch or pen contact's own Cancel, which leaves the other contacts' gestures alone (W5.8).
    void CancelPointer(bool clearPendingDoubleClick = true, bool allContacts = true) noexcept;
    // A drag may continue across a bounds revision while its control is still in the tree and it and every ancestor
    // are enabled and visible. Hiding or disabling it or an ancestor, removing it, or resizing the view still cancels.
    [[nodiscard]] bool CapturedDragContinues() const noexcept;
    // Drops the cached surface and its D2D target while hidden or zero-sized; the next sized visible
    // preparation allocates exactly one replacement.
    void ReleaseSurface() noexcept;
    [[nodiscard]] bool InputIsCoherent(bool allowDirty) noexcept;
    // InputIsCoherent(true) without its side effects: visible, coherent, and no interaction change since preparation.
    [[nodiscard]] bool PreparedGeometryIsCurrent() const noexcept;
    // The animation request the schedule implies now, on the application's clock, and the wake it reports (None when the
    // request is None); reads no clock and records nothing.
    [[nodiscard]] EmbeddedAnimationRequest RequestFromSchedule(ControlHost::FrameScheduleWake& reported) const noexcept;
    // GetStatistics().preparations without its retained-resource walk of the tree, for per-frame internal callers.
    [[nodiscard]] uint64_t PreparationCount() const noexcept;
    [[nodiscard]] bool TextInputIsAvailable() noexcept;
    // Keys and characters reach the focused control, which PruneStaleInteractionState keeps current.
    // They hit-test nothing, so geometry the next preparation will move cannot make them stale: a hidden, suspended or
    // never-prepared view, or one whose input a failed callback suspended until the next preparation, refuses them, a
    // changed interaction revision does not. Pending rich preparation retains TextInputIsAvailable's source-only
    // permission and revision checks. Snapshot export and text-service actions keep their stricter coherence boundary.
    [[nodiscard]] bool KeyboardInputIsAvailable() noexcept;
};
} // namespace DxUi
